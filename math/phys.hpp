#pragma once

// FTL math physics: integrators, inertia tensors (Steiner theorem), rigid body
// integration, contact impulses with Coulomb friction, Baumgarte and XPBD
// contact corrections, springs, drag and buoyancy.
// FTL math физика: интеграторы, тензоры инерции (теорема Штейнера), интеграция
// твёрдого тела, контактные импульсы с трением Кулона, коррекции Баумгарте и
// XPBD, пружины, сопротивление среды и Архимедова сила.

#include "../types.hpp"
#include "core.hpp"

namespace ftl::ma::phys {

using core::Cross;
using core::Dot;
using core::IsFinite;
using core::LengthSq;
using core::Mat3;
using core::NormalizeSafe;
using core::Quat;
using core::Vec3;

inline constexpr float kGravityEarth = 9.80665f;

namespace detail {

inline bool FiniteStep(float dt) noexcept {
    if (!IsFinite(dt) || dt < 0.0f) {
        FTL_MA_WARN_AT("FTL-MA-07",
                       "Integrator received non-finite or negative time step; step skipped",
                       "Интегратор получил не-конечный или отрицательный шаг; шаг пропущен");
        return false;
    }
    return true;
}

inline bool FiniteVector(const Vec3& v) noexcept {
    return IsFinite(v.x) && IsFinite(v.y) && IsFinite(v.z);
}

inline Mat3 DiagonalMatrix(const Vec3& d) noexcept {
    return Mat3{Vec3{d.x, 0.0f, 0.0f}, Vec3{0.0f, d.y, 0.0f}, Vec3{0.0f, 0.0f, d.z}};
}

inline bool FiniteDouble(double value) noexcept {
    return (core::DoubleBits(value) & 0x7ff0000000000000ull) != 0x7ff0000000000000ull;
}

// XPBD lambda evaluation in double: alphaTilde = compliance / dt^2 stays
// finite for all finite float inputs (double exponent range covers
// compliance up to FLT_MAX divided by the square of the smallest subnormal).
// Returns false without writing outputs when any intermediate is non-finite.
inline bool ComputeXpbdLambda(float constraint, float compliance, float dt,
                              float effectiveInverseMass, float lambda, double& outDelta,
                              double& outNewLambda) noexcept {
    const double dtD = static_cast<double>(dt);
    const double alphaTilde = static_cast<double>(compliance) / (dtD * dtD);
    if (!FiniteDouble(alphaTilde)) {
        return false;
    }
    const double denominator = static_cast<double>(effectiveInverseMass) + alphaTilde;
    if (!FiniteDouble(denominator) || !(denominator > 0.0)) {
        return false;
    }
    const double numerator =
        -static_cast<double>(constraint) - alphaTilde * static_cast<double>(lambda);
    if (!FiniteDouble(numerator)) {
        return false;
    }
    const double delta = numerator / denominator;
    if (!FiniteDouble(delta)) {
        return false;
    }
    const double newLambda = static_cast<double>(lambda) + delta;
    if (!FiniteDouble(newLambda)) {
        return false;
    }
    outDelta = delta;
    outNewLambda = newLambda;
    return true;
}

} // namespace detail

// ---------------------------------------------------------------------------
// Integrators
// ---------------------------------------------------------------------------

// Semi-implicit (symplectic) Euler: v += a dt; x += v dt.
inline void SemiImplicitEuler(Vec3& position, Vec3& velocity, const Vec3& acceleration,
                              float dt) noexcept {
    if (!detail::FiniteStep(dt) || !detail::FiniteVector(position) ||
        !detail::FiniteVector(velocity) || !detail::FiniteVector(acceleration)) {
        FTL_MA_WARN_AT("FTL-MA-02",
                       "SemiImplicitEuler received non-finite state; step skipped",
                       "SemiImplicitEuler получил не-конечное состояние; шаг пропущен");
        return;
    }
    velocity += acceleration * dt;
    position += velocity * dt;
}

inline void SemiImplicitEuler(float& position, float& velocity, float acceleration,
                              float dt) noexcept {
    if (!detail::FiniteStep(dt) || !IsFinite(position) || !IsFinite(velocity) ||
        !IsFinite(acceleration)) {
        FTL_MA_WARN_AT("FTL-MA-02",
                       "SemiImplicitEuler(scalar) received non-finite state; step skipped",
                       "SemiImplicitEuler(scalar) получил не-конечное состояние; шаг пропущен");
        return;
    }
    velocity += acceleration * dt;
    position += velocity * dt;
}

// Velocity Verlet for constant acceleration:
// x' = x + v dt + 0.5 a dt^2; v' = v + a dt.
inline void VelocityVerlet(Vec3& position, Vec3& velocity, const Vec3& acceleration,
                           float dt) noexcept {
    if (!detail::FiniteStep(dt) || !detail::FiniteVector(position) ||
        !detail::FiniteVector(velocity) || !detail::FiniteVector(acceleration)) {
        FTL_MA_WARN_AT("FTL-MA-02",
                       "VelocityVerlet received non-finite state; step skipped",
                       "VelocityVerlet получил не-конечное состояние; шаг пропущен");
        return;
    }
    position += velocity * dt + acceleration * (0.5f * dt * dt);
    velocity += acceleration * dt;
}

// Velocity Verlet with callable acceleration accel(position, velocity) -> Vec3.
template <typename AccelFn>
inline void VelocityVerletCallable(Vec3& position, Vec3& velocity, AccelFn&& accel,
                                   float dt) noexcept {
    if (!detail::FiniteStep(dt) || !detail::FiniteVector(position) ||
        !detail::FiniteVector(velocity)) {
        FTL_MA_WARN_AT("FTL-MA-02",
                       "VelocityVerletCallable received non-finite state; step skipped",
                       "VelocityVerletCallable получил не-конечное состояние; шаг пропущен");
        return;
    }
    const Vec3 a0 = accel(position, velocity);
    const Vec3 halfV = velocity + a0 * (0.5f * dt);
    const Vec3 nextPosition = position + halfV * dt;
    const Vec3 a1 = accel(nextPosition, halfV + a0 * (0.5f * dt));
    const Vec3 nextVelocity = halfV + a1 * (0.5f * dt);
    position = nextPosition;
    velocity = nextVelocity;
}

// Classical RK4 on a fixed-size state array. deriv(in, out) writes d(state)/dt.
template <Size N, typename DerivFn>
inline void Rk4Step(float (&state)[N], float dt, DerivFn&& deriv) noexcept {
    static_assert(N > 0u, "Rk4Step requires a non-empty state");
    if (!detail::FiniteStep(dt)) {
        return;
    }
    float k1[N];
    float k2[N];
    float k3[N];
    float k4[N];
    float temp[N];
    deriv(state, k1);
    for (Size i = 0; i < N; ++i) {
        temp[i] = state[i] + 0.5f * dt * k1[i];
    }
    deriv(temp, k2);
    for (Size i = 0; i < N; ++i) {
        temp[i] = state[i] + 0.5f * dt * k2[i];
    }
    deriv(temp, k3);
    for (Size i = 0; i < N; ++i) {
        temp[i] = state[i] + dt * k3[i];
    }
    deriv(temp, k4);
    const float dtSixth = dt / 6.0f;
    for (Size i = 0; i < N; ++i) {
        state[i] += dtSixth * (k1[i] + 2.0f * k2[i] + 2.0f * k3[i] + k4[i]);
    }
}

// RK4 for position/velocity with callable accel(position, velocity) -> Vec3.
template <typename AccelFn>
inline void Rk4PosVel(Vec3& position, Vec3& velocity, AccelFn&& accel, float dt) noexcept {
    if (!detail::FiniteStep(dt) || !detail::FiniteVector(position) ||
        !detail::FiniteVector(velocity)) {
        FTL_MA_WARN_AT("FTL-MA-02",
                       "Rk4PosVel received non-finite state; step skipped",
                       "Rk4PosVel получил не-конечное состояние; шаг пропущен");
        return;
    }
    const Vec3 k1p = velocity;
    const Vec3 k1v = accel(position, velocity);
    const Vec3 p2 = position + k1p * (0.5f * dt);
    const Vec3 v2 = velocity + k1v * (0.5f * dt);
    const Vec3 k2p = v2;
    const Vec3 k2v = accel(p2, v2);
    const Vec3 p3 = position + k2p * (0.5f * dt);
    const Vec3 v3 = velocity + k2v * (0.5f * dt);
    const Vec3 k3p = v3;
    const Vec3 k3v = accel(p3, v3);
    const Vec3 p4 = position + k3p * dt;
    const Vec3 v4 = velocity + k3v * dt;
    const Vec3 k4p = v4;
    const Vec3 k4v = accel(p4, v4);
    const float dtSixth = dt / 6.0f;
    position += (k1p + k2p * 2.0f + k3p * 2.0f + k4p) * dtSixth;
    velocity += (k1v + k2v * 2.0f + k3v * 2.0f + k4v) * dtSixth;
}

// ---------------------------------------------------------------------------
// Inertia tensors (principal moments in body space)
// ---------------------------------------------------------------------------

// Solid sphere: I = 2/5 m r^2 about every axis.
inline Vec3 InertiaSphere(float mass, float radius) noexcept {
    if (!IsFinite(mass) || !IsFinite(radius) || !(mass > 0.0f) || !(radius > 0.0f)) {
        FTL_MA_WARN_AT("FTL-MA-09",
                       "InertiaSphere received invalid mass or radius; returning zero",
                       "InertiaSphere получил некорректные массу или радиус; возвращён ноль");
        return Vec3{};
    }
    const float moment = 0.4f * mass * radius * radius;
    return Vec3{moment, moment, moment};
}

// Solid box with full side lengths sizeX, sizeY, sizeZ:
// Ix = m/12 (sy^2 + sz^2), Iy = m/12 (sx^2 + sz^2), Iz = m/12 (sx^2 + sy^2).
inline Vec3 InertiaBox(float mass, float sizeX, float sizeY, float sizeZ) noexcept {
    if (!IsFinite(mass) || !IsFinite(sizeX) || !IsFinite(sizeY) || !IsFinite(sizeZ) ||
        !(mass > 0.0f) || !(sizeX > 0.0f) || !(sizeY > 0.0f) || !(sizeZ > 0.0f)) {
        FTL_MA_WARN_AT("FTL-MA-09",
                       "InertiaBox received invalid mass or size; returning zero",
                       "InertiaBox получил некорректные массу или размеры; возвращён ноль");
        return Vec3{};
    }
    const float k = mass / 12.0f;
    return Vec3{k * (sizeY * sizeY + sizeZ * sizeZ),
                k * (sizeX * sizeX + sizeZ * sizeZ),
                k * (sizeX * sizeX + sizeY * sizeY)};
}

// Solid cylinder with symmetry axis along Y:
// Iy = 1/2 m r^2, Ix = Iz = m (3 r^2 + h^2) / 12.
inline Vec3 InertiaCylinder(float mass, float radius, float height) noexcept {
    if (!IsFinite(mass) || !IsFinite(radius) || !IsFinite(height) || !(mass > 0.0f) ||
        !(radius > 0.0f) || !(height > 0.0f)) {
        FTL_MA_WARN_AT("FTL-MA-09",
                       "InertiaCylinder received invalid mass, radius or height; returning zero",
                       "InertiaCylinder получил некорректные массу, радиус или высоту; возвращён ноль");
        return Vec3{};
    }
    const float radial = mass * (3.0f * radius * radius + height * height) / 12.0f;
    const float axial = 0.5f * mass * radius * radius;
    return Vec3{radial, axial, radial};
}

// Solid capsule along Y: cylinder of height cylinderHeight and radius r capped
// by two hemispheres (total height = cylinderHeight + 2 r), uniform density.
// Axial: 1/2 m_c r^2 + 2/5 m_s r^2.
// Radial: m_c (3 r^2 + h^2)/12 + (83/320) m_s r^2 + m_s d^2,
// where 83/320 m_h r^2 is the hemisphere moment about its own COM and
// d = h/2 + 3r/8 is the hemisphere COM offset from the capsule center (Steiner).
// For h = 0 the terms collapse to the solid-sphere value 2/5 m r^2.
inline Vec3 InertiaCapsule(float mass, float radius, float cylinderHeight) noexcept {
    if (!IsFinite(mass) || !IsFinite(radius) || !IsFinite(cylinderHeight) || !(mass > 0.0f) ||
        !(radius > 0.0f) || !(cylinderHeight >= 0.0f)) {
        FTL_MA_WARN_AT("FTL-MA-09",
                       "InertiaCapsule received invalid mass, radius or cylinder height; returning zero",
                       "InertiaCapsule получил некорректные массу, радиус или высоту цилиндра; возвращён ноль");
        return Vec3{};
    }
    const float pi = core::kPi;
    const float volumeCylinder = pi * radius * radius * cylinderHeight;
    const float volumeSphere = (4.0f / 3.0f) * pi * radius * radius * radius;
    const float totalVolume = volumeCylinder + volumeSphere;
    const float massCylinder = mass * (volumeCylinder / totalVolume);
    const float massSphere = mass * (volumeSphere / totalVolume);
    const float axial = 0.5f * massCylinder * radius * radius +
                        (2.0f / 5.0f) * massSphere * radius * radius;
    const float offset = 0.5f * cylinderHeight + 0.375f * radius;
    const float radial = massCylinder * (3.0f * radius * radius + cylinderHeight * cylinderHeight) /
                             12.0f +
                         (83.0f / 320.0f) * massSphere * radius * radius +
                         massSphere * offset * offset;
    return Vec3{radial, axial, radial};
}

// Parallel-axis theorem (Steiner): I' = I + m ((d.d) E - d (x) d) for a
// translation d of the reference point relative to the center of mass.
inline Mat3 ParallelAxis(const Mat3& inertia, float mass, const Vec3& offset) noexcept {
    if (!IsFinite(mass) || !(mass >= 0.0f) || !detail::FiniteVector(offset) ||
        !IsFinite(inertia.c[0]) || !IsFinite(inertia.c[1]) || !IsFinite(inertia.c[2])) {
        FTL_MA_WARN_AT("FTL-MA-09",
                       "ParallelAxis received non-finite or negative-mass input; returning zero",
                       "ParallelAxis получил не-конечные данные или отрицательную массу; возвращён ноль");
        return Mat3::Zero();
    }
    const float d2 = Dot(offset, offset);
    Mat3 shift = detail::DiagonalMatrix(Vec3{d2, d2, d2});
    const Vec3 col0{offset.x * offset.x, offset.x * offset.y, offset.x * offset.z};
    const Vec3 col1{offset.y * offset.x, offset.y * offset.y, offset.y * offset.z};
    const Vec3 col2{offset.z * offset.x, offset.z * offset.y, offset.z * offset.z};
    shift.c[0] = shift.c[0] - col0;
    shift.c[1] = shift.c[1] - col1;
    shift.c[2] = shift.c[2] - col2;
    Mat3 result = inertia;
    result.c[0] += shift.c[0] * mass;
    result.c[1] += shift.c[1] * mass;
    result.c[2] += shift.c[2] * mass;
    return result;
}

// Inverse local inertia matrix from principal moments (<= 0 locks the axis).
inline Mat3 InverseInertiaMatrix(const Vec3& principalInertia) noexcept {
    if (!detail::FiniteVector(principalInertia) || principalInertia.x < 0.0f ||
        principalInertia.y < 0.0f || principalInertia.z < 0.0f) {
        FTL_MA_WARN_AT("FTL-MA-09",
                       "InverseInertiaMatrix received invalid principal moments; returning zero",
                       "InverseInertiaMatrix получил некорректные главные моменты; возвращён ноль");
        return Mat3::Zero();
    }
    const float invX = principalInertia.x > 1e-12f ? 1.0f / principalInertia.x : 0.0f;
    const float invY = principalInertia.y > 1e-12f ? 1.0f / principalInertia.y : 0.0f;
    const float invZ = principalInertia.z > 1e-12f ? 1.0f / principalInertia.z : 0.0f;
    return detail::DiagonalMatrix(Vec3{invX, invY, invZ});
}

// World-space inverse inertia: R diag(1/I) R^T for orientation R.
inline Mat3 WorldInverseInertia(const Vec3& principalInertia, const Quat& orientation) noexcept {
    const Mat3 localInv = InverseInertiaMatrix(principalInertia);
    if (!IsFinite(orientation.x) || !IsFinite(orientation.y) || !IsFinite(orientation.z) ||
        !IsFinite(orientation.w)) {
        FTL_MA_WARN_AT("FTL-MA-02",
                       "WorldInverseInertia received non-finite quaternion; returning zero",
                       "WorldInverseInertia получил не-конечный кватернион; возвращён ноль");
        return Mat3::Zero();
    }
    Quat unit = orientation;
    if (!NormalizeSafe(unit)) {
        return Mat3::Zero();
    }
    const Mat3 rotation = core::FromQuat(unit);
    Mat3 scaled = localInv;
    scaled.c[0] = rotation.c[0] * localInv(0, 0);
    scaled.c[1] = rotation.c[1] * localInv(1, 1);
    scaled.c[2] = rotation.c[2] * localInv(2, 2);
    return scaled * core::Transpose(rotation);
}

// Rotate local inertia matrix into world space: R I R^T.
inline Mat3 RotateInertia(const Mat3& localInertia, const Quat& orientation) noexcept {
    if (!IsFinite(orientation.x) || !IsFinite(orientation.y) || !IsFinite(orientation.z) ||
        !IsFinite(orientation.w) || !IsFinite(localInertia.c[0]) ||
        !IsFinite(localInertia.c[1]) || !IsFinite(localInertia.c[2])) {
        FTL_MA_WARN_AT("FTL-MA-02",
                       "RotateInertia received non-finite input; returning zero",
                       "RotateInertia получил не-конечные данные; возвращён ноль");
        return Mat3::Zero();
    }
    Quat unit = orientation;
    if (!NormalizeSafe(unit)) {
        return Mat3::Zero();
    }
    const Mat3 rotation = core::FromQuat(unit);
    return rotation * localInertia * core::Transpose(rotation);
}

// ---------------------------------------------------------------------------
// Quaternion integration: qdot = 0.5 * (omega, 0) * q, omega in world space
// ---------------------------------------------------------------------------

inline Quat QuatDerivative(const Quat& q, const Vec3& angularVelocity) noexcept {
    const Quat omega{angularVelocity.x, angularVelocity.y, angularVelocity.z, 0.0f};
    return core::Hamilton(omega, q) * 0.5f;
}

// First-order exponential step with renormalization. q is assumed near unit.
inline bool IntegrateOrientation(Quat& q, const Vec3& angularVelocity, float dt) noexcept {
    if (!IsFinite(q.x) || !IsFinite(q.y) || !IsFinite(q.z) || !IsFinite(q.w) ||
        !detail::FiniteVector(angularVelocity) || !detail::FiniteStep(dt)) {
        FTL_MA_WARN_AT("FTL-MA-02",
                       "IntegrateOrientation received non-finite input; state unchanged",
                       "IntegrateOrientation получил не-конечные данные; состояние не изменено");
        return false;
    }
    if (dt == 0.0f) {
        return true;
    }
    if (!NormalizeSafe(q)) {
        return false;
    }
    if (LengthSq(angularVelocity) == 0.0f) {
        return true;
    }
    const Quat delta = QuatDerivative(q, angularVelocity) * dt;
    Quat next{q.x + delta.x, q.y + delta.y, q.z + delta.z, q.w + delta.w};
    if (!NormalizeSafe(next)) {
        FTL_MA_WARN_AT("FTL-MA-01",
                       "IntegrateOrientation produced a degenerate quaternion; reset to identity",
                       "IntegrateOrientation получил вырожденный кватернион; сброс в identity");
        q = Quat{};
        return false;
    }
    q = next;
    return true;
}

// ---------------------------------------------------------------------------
// Rigid body
// ---------------------------------------------------------------------------

struct RigidBody {
    Vec3 Position{};
    Vec3 Velocity{};
    Quat Orientation{};
    Vec3 AngularVelocity{};
    Vec3 Force{};
    Vec3 Torque{};
    float InverseMass = 1.0f;
    Vec3 InverseInertiaLocal{1.0f, 1.0f, 1.0f};

    bool SetMass(float mass) noexcept {
        if (!IsFinite(mass)) {
            FTL_MA_WARN_AT("FTL-MA-02", "RigidBody::SetMass received non-finite mass",
                           "RigidBody::SetMass получил не-конечную массу");
            return false;
        }
        if (mass <= 0.0f) {
            InverseMass = 0.0f;
            return true;
        }
        InverseMass = 1.0f / mass;
        return true;
    }

    bool SetInertiaTensor(const Vec3& principalInertia) noexcept {
        if (!detail::FiniteVector(principalInertia) || principalInertia.x < 0.0f ||
            principalInertia.y < 0.0f || principalInertia.z < 0.0f) {
            FTL_MA_WARN_AT("FTL-MA-09",
                           "RigidBody::SetInertiaTensor received invalid moments",
                           "RigidBody::SetInertiaTensor получил некорректные моменты");
            return false;
        }
        InverseInertiaLocal = Vec3{
            principalInertia.x > 1e-12f ? 1.0f / principalInertia.x : 0.0f,
            principalInertia.y > 1e-12f ? 1.0f / principalInertia.y : 0.0f,
            principalInertia.z > 1e-12f ? 1.0f / principalInertia.z : 0.0f};
        return true;
    }

    void SetStatic() noexcept {
        InverseMass = 0.0f;
        InverseInertiaLocal = Vec3{};
        Velocity = Vec3{};
        AngularVelocity = Vec3{};
        Force = Vec3{};
        Torque = Vec3{};
    }

    bool IsDynamic() const noexcept {
        return InverseMass > 0.0f;
    }

    bool IsValid() const noexcept {
        return detail::FiniteVector(Position) && detail::FiniteVector(Velocity) &&
               detail::FiniteVector(AngularVelocity) && detail::FiniteVector(Force) &&
               detail::FiniteVector(Torque) && detail::FiniteVector(InverseInertiaLocal) &&
               IsFinite(Orientation.x) && IsFinite(Orientation.y) && IsFinite(Orientation.z) &&
               IsFinite(Orientation.w) && IsFinite(InverseMass) && InverseMass >= 0.0f &&
               InverseInertiaLocal.x >= 0.0f && InverseInertiaLocal.y >= 0.0f &&
               InverseInertiaLocal.z >= 0.0f && LengthSq(Orientation) > core::kNormalizeEpsilon;
    }

    Mat3 WorldInverseInertia() const noexcept {
        Vec3 principal{};
        principal.x = InverseInertiaLocal.x > 1e-12f ? 1.0f / InverseInertiaLocal.x : 0.0f;
        principal.y = InverseInertiaLocal.y > 1e-12f ? 1.0f / InverseInertiaLocal.y : 0.0f;
        principal.z = InverseInertiaLocal.z > 1e-12f ? 1.0f / InverseInertiaLocal.z : 0.0f;
        return ::ftl::ma::phys::WorldInverseInertia(principal, Orientation);
    }

    Mat3 WorldInertia() const noexcept {
        Vec3 principal{};
        principal.x = InverseInertiaLocal.x > 1e-12f ? 1.0f / InverseInertiaLocal.x : 0.0f;
        principal.y = InverseInertiaLocal.y > 1e-12f ? 1.0f / InverseInertiaLocal.y : 0.0f;
        principal.z = InverseInertiaLocal.z > 1e-12f ? 1.0f / InverseInertiaLocal.z : 0.0f;
        return RotateInertia(detail::DiagonalMatrix(principal), Orientation);
    }

    // Accumulates force applied at world offset from the center of mass.
    bool AddForce(const Vec3& force, const Vec3& offsetFromCom = Vec3{}) noexcept {
        if (!detail::FiniteVector(force) || !detail::FiniteVector(offsetFromCom)) {
            FTL_MA_WARN_AT("FTL-MA-02", "RigidBody::AddForce received non-finite input",
                           "RigidBody::AddForce получил не-конечные данные");
            return false;
        }
        Force += force;
        Torque += Cross(offsetFromCom, force);
        return true;
    }

    void ClearForces() noexcept {
        Force = Vec3{};
        Torque = Vec3{};
    }

    // Advances by dt using semi-implicit Euler with gyroscopic term
    // tau_gyro = -omega x (I_world omega). Clears accumulated forces.
    bool Integrate(float dt) noexcept {
        if (!IsValid()) {
            FTL_MA_WARN_AT("FTL-MA-01", "RigidBody::Integrate received invalid state",
                           "RigidBody::Integrate получил некорректное состояние");
            return false;
        }
        if (!detail::FiniteStep(dt)) {
            return false;
        }
        Quat unit = Orientation;
        if (!NormalizeSafe(unit)) {
            return false;
        }
        Orientation = unit;
        if (InverseMass <= 0.0f && InverseInertiaLocal.x <= 0.0f &&
            InverseInertiaLocal.y <= 0.0f && InverseInertiaLocal.z <= 0.0f) {
            ClearForces();
            return true;
        }
        const Mat3 worldInvInertia = WorldInverseInertia();
        const Vec3 linearAccel = Force * InverseMass;
        const Mat3 worldInertia = WorldInertia();
        const Vec3 angularMomentum = worldInertia * AngularVelocity;
        const Vec3 gyroTorque = Cross(AngularVelocity, angularMomentum);
        const Vec3 angularAccel = worldInvInertia * (Torque - gyroTorque);
        Velocity += linearAccel * dt;
        AngularVelocity += angularAccel * dt;
        Position += Velocity * dt;
        if (!IntegrateOrientation(Orientation, AngularVelocity, dt)) {
            return false;
        }
        ClearForces();
        if (!IsValid()) {
            FTL_MA_WARN_AT("FTL-MA-02", "RigidBody::Integrate produced non-finite state",
                           "RigidBody::Integrate получил не-конечное состояние");
            Velocity = Vec3{};
            AngularVelocity = Vec3{};
            return false;
        }
        return true;
    }
};

// Applies impulse at a world offset from the center of mass.
inline bool ApplyImpulse(RigidBody& body, const Vec3& impulse, const Vec3& offset) noexcept {
    if (!body.IsValid() || !detail::FiniteVector(impulse) || !detail::FiniteVector(offset)) {
        FTL_MA_WARN_AT("FTL-MA-02", "ApplyImpulse received invalid body or non-finite input",
                       "ApplyImpulse получил некорректное тело или не-конечные данные");
        return false;
    }
    body.Velocity += impulse * body.InverseMass;
    body.AngularVelocity += body.WorldInverseInertia() * Cross(offset, impulse);
    return body.IsValid();
}

// ---------------------------------------------------------------------------
// Contact impulses (normal with restitution, Coulomb friction)
// ---------------------------------------------------------------------------

struct ContactInput {
    Vec3 Position{};               // world-space contact point
    Vec3 Normal{0.0f, 1.0f, 0.0f}; // unit normal from A to B
    float Penetration = 0.0f;
    float Restitution = 0.0f;
    float Friction = 0.5f;
};

struct ContactImpulseResult {
    bool Valid = false;
    float NormalImpulse = 0.0f;
    float TangentImpulse = 0.0f;
    float ApproachSpeed = 0.0f;
    Vec3 Tangent{};
    Vec3 TotalImpulse{}; // impulse applied to B (A receives the opposite)
};

// Relative velocity of B with respect to A at world point:
// (vB + wB x rB) - (vA + wA x rA).
inline Vec3 RelativeVelocityAtPoint(const RigidBody& a, const RigidBody& b,
                                    const Vec3& point) noexcept {
    const Vec3 ra = point - a.Position;
    const Vec3 rb = point - b.Position;
    return (b.Velocity + Cross(b.AngularVelocity, rb)) -
           (a.Velocity + Cross(a.AngularVelocity, ra));
}

// Contact impulse denominator K = 1/m_eff for direction d:
// invMassA + invMassB + (rA x d) . IA^-1 (rA x d) + (rB x d) . IB^-1 (rB x d).
inline float ContactDenominator(const RigidBody& a, const RigidBody& b, const Vec3& ra,
                                const Vec3& rb, const Vec3& direction) noexcept {
    const Vec3 ta = Cross(ra, direction);
    const Vec3 tb = Cross(rb, direction);
    const Mat3 ia = a.WorldInverseInertia();
    const Mat3 ib = b.WorldInverseInertia();
    return a.InverseMass + b.InverseMass + Dot(ta, ia * ta) + Dot(tb, ib * tb);
}

inline float ContactEffectiveMass(const RigidBody& a, const RigidBody& b, const Vec3& ra,
                                  const Vec3& rb, const Vec3& direction) noexcept {
    const float denominator = ContactDenominator(a, b, ra, rb, direction);
    return denominator > 1e-20f ? 1.0f / denominator : 0.0f;
}

// Sequential impulse contact solver:
//   jn = -(1 + e) vn / K, vn = ((vB + wB x rB) - (vA + wA x rA)) . n, jn >= 0
//   jt = -vt / Kt, |jt| <= mu * jn
// Impulse jn n + jt t is applied to B, opposite to A.
inline ContactImpulseResult SolveContactImpulse(RigidBody& a, RigidBody& b,
                                                const ContactInput& contact) noexcept {
    ContactImpulseResult result;
    if (!a.IsValid() || !b.IsValid() || !detail::FiniteVector(contact.Position) ||
        !detail::FiniteVector(contact.Normal) || !IsFinite(contact.Penetration) ||
        !IsFinite(contact.Restitution) || !IsFinite(contact.Friction)) {
        FTL_MA_WARN_AT("FTL-MA-02",
                       "SolveContactImpulse received invalid body or non-finite contact data",
                       "SolveContactImpulse получил некорректное тело или не-конечные данные контакта");
        return result;
    }
    Vec3 normal = contact.Normal;
    if (!NormalizeSafe(normal)) {
        FTL_MA_WARN_AT("FTL-MA-01", "SolveContactImpulse received zero contact normal",
                       "SolveContactImpulse получил нулевую нормаль контакта");
        return result;
    }
    const float restitution = contact.Restitution < 0.0f
                                  ? 0.0f
                                  : (contact.Restitution > 1.0f ? 1.0f : contact.Restitution);
    const float friction = contact.Friction < 0.0f ? 0.0f : contact.Friction;
    if (contact.Restitution < 0.0f || contact.Restitution > 1.0f || contact.Friction < 0.0f) {
        FTL_MA_WARN_AT("FTL-MA-07",
                       "SolveContactImpulse clamped restitution to [0, 1] or friction to >= 0",
                       "SolveContactImpulse ограничил restitution [0, 1] или трение >= 0");
    }
    const Vec3 ra = contact.Position - a.Position;
    const Vec3 rb = contact.Position - b.Position;
    const Vec3 vrel = RelativeVelocityAtPoint(a, b, contact.Position);
    const float vn = Dot(vrel, normal);
    result.ApproachSpeed = -vn;
    result.Valid = true;
    if (vn >= 0.0f) {
        return result;
    }
    const float denominatorN = ContactDenominator(a, b, ra, rb, normal);
    if (!(denominatorN > 1e-12f)) {
        return result;
    }
    const float jnRaw = -(1.0f + restitution) * vn / denominatorN;
    const float jn = jnRaw > 0.0f ? jnRaw : 0.0f;
    result.NormalImpulse = jn;
    if (jn > 0.0f) {
        const Vec3 impulseN = normal * jn;
        (void)ApplyImpulse(b, impulseN, rb);
        (void)ApplyImpulse(a, -impulseN, ra);
    }
    const Vec3 vrelAfter = RelativeVelocityAtPoint(a, b, contact.Position);
    const float vnAfter = Dot(vrelAfter, normal);
    const Vec3 tangentVelocity = vrelAfter - normal * vnAfter;
    const float tangentSpeed = core::Length(tangentVelocity);
    if (tangentSpeed > 1e-8f && friction > 0.0f && jn > 0.0f) {
        const Vec3 tangent = tangentVelocity / tangentSpeed;
        const float denominatorT = ContactDenominator(a, b, ra, rb, tangent);
        float jt = denominatorT > 1e-12f ? -tangentSpeed / denominatorT : 0.0f;
        const float limit = friction * jn;
        if (jt < -limit) {
            jt = -limit;
        } else if (jt > limit) {
            jt = limit;
        }
        result.Tangent = tangent;
        result.TangentImpulse = jt;
        if (jt != 0.0f) {
            const Vec3 impulseT = tangent * jt;
            (void)ApplyImpulse(b, impulseT, rb);
            (void)ApplyImpulse(a, -impulseT, ra);
        }
    }
    result.TotalImpulse = normal * result.NormalImpulse + result.Tangent * result.TangentImpulse;
    if (!a.IsValid() || !b.IsValid() || !IsFinite(result.NormalImpulse) ||
        !IsFinite(result.TangentImpulse)) {
        FTL_MA_WARN_AT("FTL-MA-02", "SolveContactImpulse produced non-finite result",
                       "SolveContactImpulse получил не-конечный результат");
        result.Valid = false;
    }
    return result;
}

// ---------------------------------------------------------------------------
// Positional correction: Baumgarte and XPBD
// ---------------------------------------------------------------------------

// Baumgarte bias magnitude: beta * max(penetration - slop, 0).
inline float BaumgarteCorrection(float penetration, float beta = 0.2f, float slop = 0.005f) noexcept {
    if (!IsFinite(penetration) || !IsFinite(beta) || !IsFinite(slop) || beta < 0.0f) {
        FTL_MA_WARN_AT("FTL-MA-07",
                       "BaumgarteCorrection received invalid parameters; returning 0",
                       "BaumgarteCorrection получил некорректные параметры; возвращён 0");
        return 0.0f;
    }
    const float excess = penetration - slop;
    return excess > 0.0f ? excess * beta : 0.0f;
}

// Moves A and B apart along normal (A -> B) by the Baumgarte correction,
// split by inverse mass weights. Returns the applied correction distance.
inline float ApplyBaumgartePosition(RigidBody& a, RigidBody& b, const Vec3& normalIn,
                                    float penetration, float beta = 0.2f,
                                    float slop = 0.005f) noexcept {
    if (!a.IsValid() || !b.IsValid() || !detail::FiniteVector(normalIn)) {
        FTL_MA_WARN_AT("FTL-MA-02", "ApplyBaumgartePosition received invalid bodies or normal",
                       "ApplyBaumgartePosition получил некорректные тела или нормаль");
        return 0.0f;
    }
    Vec3 normal = normalIn;
    if (!NormalizeSafe(normal)) {
        FTL_MA_WARN_AT("FTL-MA-01", "ApplyBaumgartePosition received zero normal",
                       "ApplyBaumgartePosition получил нулевую нормаль");
        return 0.0f;
    }
    const float correction = BaumgarteCorrection(penetration, beta, slop);
    const float totalInverseMass = a.InverseMass + b.InverseMass;
    if (!(correction > 0.0f) || !(totalInverseMass > 1e-20f)) {
        return 0.0f;
    }
    const float invTotal = 1.0f / totalInverseMass;
    a.Position -= normal * (correction * a.InverseMass * invTotal);
    b.Position += normal * (correction * b.InverseMass * invTotal);
    return correction;
}

// XPBD lambda update with compliance:
//   alphaTilde = compliance / dt^2
//   deltaLambda = (-constraint - alphaTilde * lambda) / (effectiveInverseMass + alphaTilde)
//   lambda += deltaLambda
inline float XpbdLambdaUpdate(float constraint, float compliance, float dt,
                              float effectiveInverseMass, float& lambda) noexcept {
    if (!IsFinite(constraint) || !IsFinite(compliance) || !IsFinite(dt) ||
        !IsFinite(effectiveInverseMass) || !IsFinite(lambda) || !(dt > 0.0f) ||
        compliance < 0.0f || effectiveInverseMass < 0.0f) {
        FTL_MA_WARN_AT("FTL-MA-07",
                       "XpbdLambdaUpdate received invalid parameters; returning 0",
                       "XpbdLambdaUpdate получил некорректные параметры; возвращён 0");
        return 0.0f;
    }
    double deltaD = 0.0;
    double newLambdaD = 0.0;
    if (!detail::ComputeXpbdLambda(constraint, compliance, dt, effectiveInverseMass, lambda,
                                   deltaD, newLambdaD)) {
        FTL_MA_WARN_AT("FTL-MA-07",
                       "XpbdLambdaUpdate produced non-finite intermediate; lambda unchanged",
                       "XpbdLambdaUpdate получил не-конечное промежуточное значение; lambda не изменена");
        return 0.0f;
    }
    const float deltaLambda = static_cast<float>(deltaD);
    const float newLambda = static_cast<float>(newLambdaD);
    if (!IsFinite(deltaLambda) || !IsFinite(newLambda)) {
        FTL_MA_WARN_AT("FTL-MA-07",
                       "XpbdLambdaUpdate overflowed float range; lambda unchanged",
                       "XpbdLambdaUpdate переполнил диапазон float; lambda не изменена");
        return 0.0f;
    }
    lambda = newLambda;
    return deltaLambda;
}

// Generalized inverse mass for gradients gradA, gradB at offsets ra, rb:
// w = invMassA |gA|^2 + invMassB |gB|^2 + (rA x gA).IA^-1(rA x gA)
//     + (rB x gB).IB^-1(rB x gB).
inline float XpbdGradientMass(const RigidBody& a, const RigidBody& b, const Vec3& ra,
                              const Vec3& rb, const Vec3& gradA, const Vec3& gradB) noexcept {
    if (!a.IsValid() || !b.IsValid() || !detail::FiniteVector(ra) ||
        !detail::FiniteVector(rb) || !detail::FiniteVector(gradA) ||
        !detail::FiniteVector(gradB)) {
        FTL_MA_WARN_AT("FTL-MA-02", "XpbdGradientMass received invalid input",
                       "XpbdGradientMass получил некорректные данные");
        return 0.0f;
    }
    const Vec3 ta = Cross(ra, gradA);
    const Vec3 tb = Cross(rb, gradB);
    const Mat3 ia = a.WorldInverseInertia();
    const Mat3 ib = b.WorldInverseInertia();
    return a.InverseMass * Dot(gradA, gradA) + b.InverseMass * Dot(gradB, gradB) +
           Dot(ta, ia * ta) + Dot(tb, ib * tb);
}

// XPBD contact projection. Normal points from A to B; penetration > 0 means
// overlap. Constraint C = -penetration, gradA = -n, gradB = +n. Updates
// positions/orientations of dynamic bodies and accumulated lambda.
// Returns false only on invalid input.
inline bool XpbdContact(RigidBody& a, RigidBody& b, const Vec3& contactPoint,
                        const Vec3& normalIn, float penetration, float compliance, float dt,
                        float& lambda, float& outDeltaLambda) noexcept {
    outDeltaLambda = 0.0f;
    if (!a.IsValid() || !b.IsValid() || !detail::FiniteVector(contactPoint) ||
        !detail::FiniteVector(normalIn) || !IsFinite(penetration) || !IsFinite(compliance) ||
        !IsFinite(dt) || !IsFinite(lambda) || !(dt > 0.0f) || compliance < 0.0f) {
        FTL_MA_WARN_AT("FTL-MA-07", "XpbdContact received invalid input",
                       "XpbdContact получил некорректные данные");
        return false;
    }
    Vec3 normal = normalIn;
    if (!NormalizeSafe(normal)) {
        FTL_MA_WARN_AT("FTL-MA-01", "XpbdContact received zero normal",
                       "XpbdContact получил нулевую нормаль");
        return false;
    }
    const float constraint = -penetration;
    if (!(constraint < 0.0f)) {
        return true;
    }
    const Vec3 ra = contactPoint - a.Position;
    const Vec3 rb = contactPoint - b.Position;
    const Vec3 gradA = -normal;
    const Vec3 gradB = normal;
    const float gradientMass = XpbdGradientMass(a, b, ra, rb, gradA, gradB);
    if (!IsFinite(gradientMass) || gradientMass < 0.0f) {
        FTL_MA_WARN_AT("FTL-MA-02",
                       "XpbdContact produced non-finite gradient mass; state unchanged",
                       "XpbdContact получил не-конечную градиентную массу; состояние не изменено");
        return false;
    }
    if (gradientMass == 0.0f && compliance == 0.0f) {
        return true;
    }
    double deltaD = 0.0;
    double newLambdaD = 0.0;
    if (!detail::ComputeXpbdLambda(constraint, compliance, dt, gradientMass, lambda, deltaD,
                                   newLambdaD)) {
        FTL_MA_WARN_AT("FTL-MA-07",
                       "XpbdContact rejected non-finite XPBD intermediate; state unchanged",
                       "XpbdContact отклонил не-конечное промежуточное значение XPBD; состояние не изменено");
        return false;
    }
    const float deltaLambda = static_cast<float>(deltaD);
    const float newLambda = static_cast<float>(newLambdaD);
    if (!IsFinite(deltaLambda) || !IsFinite(newLambda)) {
        FTL_MA_WARN_AT("FTL-MA-07",
                       "XpbdContact overflowed float range; state unchanged",
                       "XpbdContact переполнил диапазон float; состояние не изменено");
        return false;
    }
    if (deltaLambda == 0.0f) {
        lambda = newLambda;
        return true;
    }
    const Vec3 correctionA = gradA * (a.InverseMass * deltaLambda);
    const Vec3 correctionB = gradB * (b.InverseMass * deltaLambda);
    const Vec3 rotA = (a.WorldInverseInertia() * Cross(ra, gradA)) * deltaLambda;
    const Vec3 rotB = (b.WorldInverseInertia() * Cross(rb, gradB)) * deltaLambda;
    const Vec3 newPositionA = a.Position + correctionA;
    const Vec3 newPositionB = b.Position + correctionB;
    if (!detail::FiniteVector(correctionA) || !detail::FiniteVector(correctionB) ||
        !detail::FiniteVector(rotA) || !detail::FiniteVector(rotB) ||
        !detail::FiniteVector(newPositionA) || !detail::FiniteVector(newPositionB)) {
        FTL_MA_WARN_AT("FTL-MA-02",
                       "XpbdContact produced non-finite position or rotation correction; state unchanged",
                       "XpbdContact получил не-конечную поправку позиции или поворота; состояние не изменено");
        return false;
    }
    Quat newOrientationA = a.Orientation;
    Quat newOrientationB = b.Orientation;
    if (LengthSq(rotA) > 0.0f && !IntegrateOrientation(newOrientationA, rotA, 1.0f)) {
        return false;
    }
    if (LengthSq(rotB) > 0.0f && !IntegrateOrientation(newOrientationB, rotB, 1.0f)) {
        return false;
    }
    a.Position = newPositionA;
    b.Position = newPositionB;
    a.Orientation = newOrientationA;
    b.Orientation = newOrientationB;
    lambda = newLambda;
    outDeltaLambda = deltaLambda;
    return true;
}

// ---------------------------------------------------------------------------
// Forces
// ---------------------------------------------------------------------------

// Hooke spring-damper: F = -k x - c v.
inline float SpringDamperForce(float displacement, float velocity, float stiffness,
                               float damping) noexcept {
    if (!IsFinite(displacement) || !IsFinite(velocity) || !IsFinite(stiffness) ||
        !IsFinite(damping) || stiffness < 0.0f || damping < 0.0f) {
        FTL_MA_WARN_AT("FTL-MA-09",
                       "SpringDamperForce received invalid parameters; returning 0",
                       "SpringDamperForce получил некорректные параметры; возвращён 0");
        return 0.0f;
    }
    return -stiffness * displacement - damping * velocity;
}

inline Vec3 SpringDamperForce(const Vec3& displacement, const Vec3& relativeVelocity,
                              float stiffness, float damping) noexcept {
    if (!detail::FiniteVector(displacement) || !detail::FiniteVector(relativeVelocity) ||
        !IsFinite(stiffness) || !IsFinite(damping) || stiffness < 0.0f || damping < 0.0f) {
        FTL_MA_WARN_AT("FTL-MA-09",
                       "SpringDamperForce(Vec3) received invalid parameters; returning zero",
                       "SpringDamperForce(Vec3) получил некорректные параметры; возвращён ноль");
        return Vec3{};
    }
    return displacement * (-stiffness) + relativeVelocity * (-damping);
}

// Aerodynamic drag: Fd = -0.5 * rho * Cd * A * |v| * v.
inline Vec3 AerodynamicDrag(const Vec3& velocity, float density, float dragCoefficient,
                            float area) noexcept {
    if (!detail::FiniteVector(velocity) || !IsFinite(density) || !IsFinite(dragCoefficient) ||
        !IsFinite(area) || density < 0.0f || dragCoefficient < 0.0f || area < 0.0f) {
        FTL_MA_WARN_AT("FTL-MA-09",
                       "AerodynamicDrag received invalid parameters; returning zero",
                       "AerodynamicDrag получил некорректные параметры; возвращён ноль");
        return Vec3{};
    }
    const float speed = core::Length(velocity);
    const float factor = -0.5f * density * dragCoefficient * area * speed;
    return velocity * factor;
}

// Buoyancy force vector: -rho * V * gravity (opposes gravity vector).
inline Vec3 BuoyancyForce(float fluidDensity, float displacedVolume, const Vec3& gravity) noexcept {
    if (!IsFinite(fluidDensity) || !IsFinite(displacedVolume) || !detail::FiniteVector(gravity) ||
        fluidDensity < 0.0f || displacedVolume < 0.0f) {
        FTL_MA_WARN_AT("FTL-MA-09",
                       "BuoyancyForce received invalid parameters; returning zero",
                       "BuoyancyForce получил некорректные параметры; возвращён ноль");
        return Vec3{};
    }
    return gravity * (-fluidDensity * displacedVolume);
}

// Upward buoyancy magnitude rho * V * g for scalar gravity g >= 0.
inline float BuoyancyForceMagnitude(float fluidDensity, float displacedVolume,
                                    float gravityMagnitude) noexcept {
    if (!IsFinite(fluidDensity) || !IsFinite(displacedVolume) || !IsFinite(gravityMagnitude) ||
        fluidDensity < 0.0f || displacedVolume < 0.0f || gravityMagnitude < 0.0f) {
        FTL_MA_WARN_AT("FTL-MA-09",
                       "BuoyancyForceMagnitude received invalid parameters; returning 0",
                       "BuoyancyForceMagnitude получил некорректные параметры; возвращён 0");
        return 0.0f;
    }
    return fluidDensity * displacedVolume * gravityMagnitude;
}

} // namespace ftl::ma::phys
