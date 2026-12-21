#pragma once

// FTL geometry: primitives, intersections, distances, SAT, frustum culling
// and AVX2 batch kernels with scalar tails.
// FTL геометрия: примитивы, пересечения, расстояния, SAT, frustum culling
// и AVX2 batch-ядра со скалярным хвостом.

#include "../types.hpp"

#if !defined(FTL_MA_DISABLE_AVX2) && !defined(FTL_MEM_DISABLE_AVX2) && \
    !defined(FTL_ALLOC_FREESTANDING) && \
    (!defined(__STDC_HOSTED__) || __STDC_HOSTED__ != 0) && \
    (defined(__x86_64__) || defined(__i386__)) && \
    (defined(__GNUC__) || defined(__clang__))
#  include <immintrin.h>
#  define FTL_MA_GEO_HAS_AVX2 1
#  define FTL_MA_GEO_TARGET_AVX2 __attribute__((target("avx2")))
#endif

#include "core.hpp"

namespace ftl::ma::geo {

using core::Abs;
using core::Clamp;
using core::Cross;
using core::Dot;
using core::IsFinite;
using core::IsZero;
using core::Length;
using core::LengthSq;
using core::Max;
using core::Min;
using core::NormalizeSafe;
using core::NormalizedOr;
using core::Quat;
using core::Sqrt;
using core::TransformPoint;
using core::Vec3;

enum class Containment : int {
    Outside = 0,
    Intersect = 1,
    Inside = 2
};

enum class FrustumPlane : int {
    Left = 0,
    Right = 1,
    Bottom = 2,
    Top = 3,
    Near = 4,
    Far = 5
};

struct RayInterval {
    bool hit = false;
    float tNear = 0.0f;
    float tFar = 0.0f;
};

struct RayTriangleHit {
    bool hit = false;
    float t = 0.0f;
    float u = 0.0f;
    float v = 0.0f;
};

struct SatResult {
    bool intersects = false;
    float penetration = 0.0f;
    Vec3 normal{0.0f, 0.0f, 1.0f};
};

// Centerline distance and penetration = radiusA + radiusB - distance
// (positive overlap, negative gap). / Расстояние между осевыми отрезками
// и проникновение = radiusA + radiusB - distance (положительно при перекрытии).
struct CapsuleCapsuleResult {
    bool intersects = false;
    float centerlineDistance = 0.0f;
    float penetration = 0.0f;
    Vec3 pointA{};
    Vec3 pointB{};
};

struct alignas(16) Ray {
    Vec3 origin;
    Vec3 direction;

    constexpr Ray() noexcept : origin{}, direction{0.0f, 0.0f, -1.0f} {}
    constexpr Ray(const Vec3& originIn, const Vec3& directionIn) noexcept
        : origin(originIn), direction(directionIn) {}
    constexpr Vec3 At(float t) const noexcept { return origin + direction * t; }
};

// Plane equation: dot(normal, p) + d = 0; positive side is dot(normal, p) + d > 0.
struct alignas(16) Plane {
    Vec3 normal;
    float d;

    constexpr Plane() noexcept : normal{0.0f, 0.0f, 1.0f}, d(0.0f) {}
    constexpr Plane(const Vec3& normalIn, float dIn) noexcept : normal(normalIn), d(dIn) {}

    constexpr float SignedDistance(const Vec3& point) const noexcept {
        return Dot(normal, point) + d;
    }
    Plane Normalized() const noexcept;
};

inline Plane NormalizePlane(const Plane& plane) noexcept;

inline Plane Plane::Normalized() const noexcept {
    return NormalizePlane(*this);
}

inline Plane PlaneFromPointNormal(const Vec3& point, const Vec3& normalIn) noexcept {
    if (!IsFinite(point) || !IsFinite(normalIn)) {
        FTL_MA_WARN_AT("FTL-MA-02",
                       "PlaneFromPointNormal received non-finite input",
                       "PlaneFromPointNormal получил не-конечные данные");
        return Plane{};
    }
    Vec3 n = normalIn;
    if (!NormalizeSafe(n)) {
        return Plane{};
    }
    return Plane{n, -Dot(n, point)};
}

inline Plane NormalizePlane(const Plane& plane) noexcept {
    if (!IsFinite(plane.normal) || !IsFinite(plane.d)) {
        FTL_MA_WARN_AT("FTL-MA-02",
                       "NormalizePlane received non-finite plane",
                       "NormalizePlane получил не-конечную плоскость");
        return Plane{};
    }
    const float len = Length(plane.normal);
    if (!(len > 1e-20f)) {
        FTL_MA_WARN_AT("FTL-MA-01",
                       "NormalizePlane received zero normal",
                       "NormalizePlane получил нулевую нормаль");
        return Plane{};
    }
    const float inv = 1.0f / len;
    return Plane{plane.normal * inv, plane.d * inv};
}

// AABB: min <= max component-wise / AABB: min <= max покомпонентно.
struct alignas(16) Aabb {
    Vec3 min;
    Vec3 max;

    constexpr Aabb() noexcept : min{}, max{} {}
    constexpr Aabb(const Vec3& minIn, const Vec3& maxIn) noexcept : min(minIn), max(maxIn) {}

    static constexpr Aabb FromCenterExtents(const Vec3& center, const Vec3& extents) noexcept {
        return Aabb{center - extents, center + extents};
    }
    constexpr Vec3 Center() const noexcept { return (min + max) * 0.5f; }
    // Half extents (max - min) * 0.5.
    constexpr Vec3 Extents() const noexcept { return (max - min) * 0.5f; }
    constexpr bool Contains(const Vec3& point) const noexcept {
        return point.x >= min.x && point.x <= max.x && point.y >= min.y &&
               point.y <= max.y && point.z >= min.z && point.z <= max.z;
    }
    constexpr Vec3 ClosestPoint(const Vec3& point) const noexcept {
        return Vec3{Clamp(point.x, min.x, max.x), Clamp(point.y, min.y, max.y),
                    Clamp(point.z, min.z, max.z)};
    }
    constexpr bool IsValid() const noexcept {
        return IsFinite(min) && IsFinite(max) && min.x <= max.x && min.y <= max.y &&
               min.z <= max.z;
    }
};

struct alignas(16) Sphere {
    Vec3 center;
    float radius;

    constexpr Sphere() noexcept : center{}, radius(1.0f) {}
    constexpr Sphere(const Vec3& centerIn, float radiusIn) noexcept
        : center(centerIn), radius(radiusIn) {}

    constexpr bool IsValid() const noexcept {
        return IsFinite(center) && IsFinite(radius) && radius >= 0.0f;
    }
};

// OBB axes are the columns of an orthonormal rotation matrix.
// Оси OBB — столбцы ортонормированной матрицы вращения.
struct alignas(16) Obb {
    Vec3 center;
    Vec3 halfExtents;
    core::Mat3 axes;

    constexpr Obb() noexcept : center{}, halfExtents{}, axes(core::Mat3::Identity()) {}
    constexpr Obb(const Vec3& centerIn, const Vec3& halfExtentsIn,
                  const core::Mat3& axesIn) noexcept
        : center(centerIn), halfExtents(halfExtentsIn), axes(axesIn) {}

    static constexpr Obb FromAabb(const Aabb& box) noexcept {
        return Obb{box.Center(), box.Extents(), core::Mat3::Identity()};
    }

    bool IsValid() const noexcept {
        if (!IsFinite(center) || !IsFinite(halfExtents) || halfExtents.x < 0.0f ||
            halfExtents.y < 0.0f || halfExtents.z < 0.0f) {
            return false;
        }
        for (int i = 0; i < 3; ++i) {
            if (!IsFinite(axes.c[i]) || Abs(Length(axes.c[i]) - 1.0f) > 1e-3f) {
                return false;
            }
            for (int j = i + 1; j < 3; ++j) {
                if (Abs(Dot(axes.c[i], axes.c[j])) > 1e-3f) {
                    return false;
                }
            }
        }
        return true;
    }
};

struct alignas(16) Capsule {
    Vec3 a;
    Vec3 b;
    float radius;

    constexpr Capsule() noexcept : a{}, b{}, radius(1.0f) {}
    constexpr Capsule(const Vec3& aIn, const Vec3& bIn, float radiusIn) noexcept
        : a(aIn), b(bIn), radius(radiusIn) {}

    constexpr bool IsValid() const noexcept {
        return IsFinite(a) && IsFinite(b) && IsFinite(radius) && radius >= 0.0f;
    }
};

struct alignas(16) Triangle {
    Vec3 a;
    Vec3 b;
    Vec3 c;

    constexpr Triangle() noexcept : a{}, b{}, c{} {}
    constexpr Triangle(const Vec3& aIn, const Vec3& bIn, const Vec3& cIn) noexcept
        : a(aIn), b(bIn), c(cIn) {}

    constexpr Vec3 Normal() const noexcept {
        const Vec3 n = Cross(b - a, c - a);
        const float lenSq = LengthSq(n);
        if (!(lenSq > 1e-20f)) {
            return Vec3{};
        }
        return n * (1.0f / Sqrt(lenSq));
    }
    constexpr float Area() const noexcept {
        return 0.5f * Length(Cross(b - a, c - a));
    }
    constexpr bool IsFiniteTriangle() const noexcept {
        return IsFinite(a) && IsFinite(b) && IsFinite(c);
    }
};

struct alignas(16) Frustum {
    Plane planes[6];

    static Frustum FromViewProj(const core::Mat4& viewProj, bool reverseZ = true) noexcept;
    const Plane& operator[](FrustumPlane plane) const noexcept {
        return planes[static_cast<int>(plane)];
    }
    Plane& operator[](FrustumPlane plane) noexcept {
        return planes[static_cast<int>(plane)];
    }
};

// Gribb-Hartmann plane extraction. Clip space follows the header convention:
// -w <= x,y <= w and, for reverseZ=true, 0 <= z <= w (near at z=w, far at z=0).
// For reverseZ=false the OpenGL range -w <= z <= w is used.
inline Plane ExtractPlane(const core::Vec4& coefficients) noexcept {
    const Vec3 rawNormal{coefficients.x, coefficients.y, coefficients.z};
    const float lenSq = LengthSq(rawNormal);
    if (!(lenSq > 1e-20f)) {
        // A zero normal encodes a constant clip expression (for example the far
        // plane of an infinite reverse-Z projection). Preserve d for culling.
        return Plane{Vec3{0.0f, 0.0f, 0.0f}, coefficients.w};
    }
    const float invLen = 1.0f / Sqrt(lenSq);
    return Plane{rawNormal * invLen, coefficients.w * invLen};
}

inline Frustum Frustum::FromViewProj(const core::Mat4& viewProj, bool reverseZ) noexcept {
    Frustum result;
    if (!IsFinite(viewProj.c[0]) || !IsFinite(viewProj.c[1]) || !IsFinite(viewProj.c[2]) ||
        !IsFinite(viewProj.c[3])) {
        FTL_MA_WARN_AT("FTL-MA-02",
                       "Frustum::FromViewProj received non-finite matrix",
                       "Frustum::FromViewProj получил не-конечную матрицу");
        return result;
    }
    const core::Vec4 r0{viewProj(0, 0), viewProj(0, 1), viewProj(0, 2), viewProj(0, 3)};
    const core::Vec4 r1{viewProj(1, 0), viewProj(1, 1), viewProj(1, 2), viewProj(1, 3)};
    const core::Vec4 r2{viewProj(2, 0), viewProj(2, 1), viewProj(2, 2), viewProj(2, 3)};
    const core::Vec4 r3{viewProj(3, 0), viewProj(3, 1), viewProj(3, 2), viewProj(3, 3)};
    result.planes[0] = ExtractPlane(r3 + r0);
    result.planes[1] = ExtractPlane(r3 - r0);
    result.planes[2] = ExtractPlane(r3 + r1);
    result.planes[3] = ExtractPlane(r3 - r1);
    if (reverseZ) {
        result.planes[4] = ExtractPlane(r3 - r2);
        result.planes[5] = ExtractPlane(r2);
    } else {
        result.planes[4] = ExtractPlane(r3 + r2);
        result.planes[5] = ExtractPlane(r3 - r2);
    }
    return result;
}

inline Frustum FrustumFromViewProj(const core::Mat4& viewProj, bool reverseZ = true) noexcept {
    return Frustum::FromViewProj(viewProj, reverseZ);
}

inline float RayTimeToFloat(double value) noexcept {
    constexpr double kFloatMaxD = 3.4028234663852886e38;
    if (value > kFloatMaxD) {
        return core::PositiveInfinity();
    }
    if (value < -kFloatMaxD) {
        return core::NegativeInfinity();
    }
    return static_cast<float>(value);
}

// Ray-AABB slabs (Kay-Kajiya). Slab division is done in double so tiny finite
// directions (reciprocal overflow in float) and zero deltas stay exact, e.g.
// origin on a face with tiny direction gives the closed interval [0, 0].
// Individual zero direction components are handled without division; all-zero
// direction or non-finite/invalid input misses.
inline RayInterval RayAabb(const Ray& ray, const Aabb& box) noexcept {
    RayInterval miss{false, 0.0f, 0.0f};
    if (!IsFinite(ray.origin) || !IsFinite(ray.direction)) {
        FTL_MA_WARN_AT("FTL-MA-05",
                       "RayAabb received non-finite origin or direction; returning miss",
                       "RayAabb получил не-конечные origin или direction; возвращён промах");
        return miss;
    }
    if (!box.IsValid()) {
        FTL_MA_WARN_AT("FTL-MA-09",
                       "RayAabb received invalid AABB (non-finite or min > max)",
                       "RayAabb получил некорректный AABB (не-конечный или min > max)");
        return miss;
    }
    if (IsZero(ray.direction)) {
        FTL_MA_WARN_AT("FTL-MA-05",
                       "RayAabb received zero-length direction; returning miss",
                       "RayAabb получил нулевое направление; возвращён промах");
        return miss;
    }
    const double infD = static_cast<double>(core::PositiveInfinity());
    double tMin = -infD;
    double tMax = infD;
    for (int axis = 0; axis < 3; ++axis) {
        const double origin = static_cast<double>(ray.origin[axis]);
        const double direction = static_cast<double>(ray.direction[axis]);
        const double boxMin = static_cast<double>(box.min[axis]);
        const double boxMax = static_cast<double>(box.max[axis]);
        if (direction == 0.0) {
            if (origin < boxMin || origin > boxMax) {
                return miss;
            }
            continue;
        }
        double t1 = (boxMin - origin) / direction;
        double t2 = (boxMax - origin) / direction;
        if (t1 > t2) {
            const double tmp = t1;
            t1 = t2;
            t2 = tmp;
        }
        if (t1 > tMin) {
            tMin = t1;
        }
        if (t2 < tMax) {
            tMax = t2;
        }
        if (tMin > tMax) {
            return miss;
        }
    }
    if (!(tMax >= 0.0)) {
        return miss;
    }
    const double nearD = tMin > 0.0 ? tMin : 0.0;
    return RayInterval{true, RayTimeToFloat(nearD), RayTimeToFloat(tMax)};
}

// Ray-sphere: nearest forward hit (t >= 0). Origin inside returns exit hit.
inline bool RaySphere(const Ray& ray, const Sphere& sphere, float& outT) noexcept {
    outT = 0.0f;
    if (!IsFinite(ray.origin) || !IsFinite(ray.direction) || !sphere.IsValid()) {
        FTL_MA_WARN_AT("FTL-MA-05",
                       "RaySphere received invalid ray or sphere; returning miss",
                       "RaySphere получил некорректные луч или сферу; возвращён промах");
        return false;
    }
    if (IsZero(ray.direction)) {
        FTL_MA_WARN_AT("FTL-MA-05",
                       "RaySphere received zero-length direction; returning miss",
                       "RaySphere получил нулевое направление; возвращён промах");
        return false;
    }
    const Vec3 oc = ray.origin - sphere.center;
    const float a = LengthSq(ray.direction);
    const float halfB = Dot(oc, ray.direction);
    const float c = LengthSq(oc) - sphere.radius * sphere.radius;
    const float disc = halfB * halfB - a * c;
    if (disc < 0.0f) {
        return false;
    }
    const float sqrtDisc = Sqrt(Max(0.0f, disc));
    const float t0 = (-halfB - sqrtDisc) / a;
    const float t1 = (-halfB + sqrtDisc) / a;
    if (t0 >= 0.0f) {
        outT = t0;
        return true;
    }
    if (t1 >= 0.0f) {
        outT = t1;
        return true;
    }
    return false;
}

// Ray-plane: forward ray t >= 0. Parallel/coplanar rays miss.
inline bool RayPlane(const Ray& ray, const Plane& plane, float& outT) noexcept {
    outT = 0.0f;
    if (!IsFinite(ray.origin) || !IsFinite(ray.direction) || !IsFinite(plane.normal) ||
        !IsFinite(plane.d)) {
        FTL_MA_WARN_AT("FTL-MA-05",
                       "RayPlane received non-finite input; returning miss",
                       "RayPlane получил не-конечные данные; возвращён промах");
        return false;
    }
    if (IsZero(ray.direction) || LengthSq(plane.normal) <= 1e-20f) {
        FTL_MA_WARN_AT("FTL-MA-05",
                       "RayPlane received zero direction or zero plane normal; returning miss",
                       "RayPlane получил нулевое направление или нулевую нормаль плоскости; возвращён промах");
        return false;
    }
    const float denominator = Dot(plane.normal, ray.direction);
    const float scale = Length(plane.normal) * Length(ray.direction);
    if (Abs(denominator) <= 1e-8f * scale) {
        FTL_MA_WARN_AT("FTL-MA-05",
                       "RayPlane is parallel to the plane; returning miss",
                       "RayPlane параллелен плоскости; возвращён промах");
        return false;
    }
    const float t = -(Dot(plane.normal, ray.origin) + plane.d) / denominator;
    if (t < 0.0f) {
        return false;
    }
    outT = t;
    return true;
}

// Moller-Trumbore in double. u weights vertex b, v weights vertex c, a = 1-u-v.
// cullBackface=true accepts only front faces (positive determinant).
// Degeneracy tolerance is relative and evaluated in double:
// |det| <= 1e-8 * sqrt(|e1|^2 * |e2|^2 * |dir|^2), avoiding overflow for large
// finite triangles/directions and underflow for tiny ones.
inline RayTriangleHit RayTriangle(const Ray& ray, const Triangle& triangle,
                                  bool cullBackface) noexcept {
    RayTriangleHit miss{false, 0.0f, 0.0f, 0.0f};
    if (!IsFinite(ray.origin) || !IsFinite(ray.direction) || !triangle.IsFiniteTriangle()) {
        FTL_MA_WARN_AT("FTL-MA-05",
                       "RayTriangle received non-finite input; returning miss",
                       "RayTriangle получил не-конечные данные; возвращён промах");
        return miss;
    }
    if (IsZero(ray.direction)) {
        FTL_MA_WARN_AT("FTL-MA-05",
                       "RayTriangle received zero-length direction; returning miss",
                       "RayTriangle получил нулевое направление; возвращён промах");
        return miss;
    }
    const double ax = static_cast<double>(triangle.a.x);
    const double ay = static_cast<double>(triangle.a.y);
    const double az = static_cast<double>(triangle.a.z);
    const double bx = static_cast<double>(triangle.b.x);
    const double by = static_cast<double>(triangle.b.y);
    const double bz = static_cast<double>(triangle.b.z);
    const double cx = static_cast<double>(triangle.c.x);
    const double cy = static_cast<double>(triangle.c.y);
    const double cz = static_cast<double>(triangle.c.z);
    const double ox = static_cast<double>(ray.origin.x);
    const double oy = static_cast<double>(ray.origin.y);
    const double oz = static_cast<double>(ray.origin.z);
    const double dx = static_cast<double>(ray.direction.x);
    const double dy = static_cast<double>(ray.direction.y);
    const double dz = static_cast<double>(ray.direction.z);
    const double e1x = bx - ax;
    const double e1y = by - ay;
    const double e1z = bz - az;
    const double e2x = cx - ax;
    const double e2y = cy - ay;
    const double e2z = cz - az;
    const double e1LenSq = (e1x * e1x + e1y * e1y) + e1z * e1z;
    const double e2LenSq = (e2x * e2x + e2y * e2y) + e2z * e2z;
    const double dirLenSq = (dx * dx + dy * dy) + dz * dz;
    const double detScale = core::SqrtDouble((e1LenSq * e2LenSq) * dirLenSq);
    constexpr double kDetRelativeEpsilon = 1e-8;
    const double detTolerance = kDetRelativeEpsilon * detScale;
    const double pvecX = dy * e2z - dz * e2y;
    const double pvecY = dz * e2x - dx * e2z;
    const double pvecZ = dx * e2y - dy * e2x;
    const double det = (e1x * pvecX + e1y * pvecY) + e1z * pvecZ;
    const double absDet = det < 0.0 ? -det : det;
    if (cullBackface) {
        if (!(det > detTolerance)) {
            if (absDet <= detTolerance) {
                FTL_MA_WARN_AT("FTL-MA-05",
                               "RayTriangle is degenerate or parallel (relative determinant near zero)",
                               "RayTriangle вырожден или параллелен (относительный определитель близок к нулю)");
            }
            return miss;
        }
    } else if (!(absDet > detTolerance)) {
        FTL_MA_WARN_AT("FTL-MA-05",
                       "RayTriangle is degenerate or parallel (relative determinant near zero)",
                       "RayTriangle вырожден или параллелен (относительный определитель близок к нулю)");
        return miss;
    }
    const double invDet = 1.0 / det;
    const double tvecX = ox - ax;
    const double tvecY = oy - ay;
    const double tvecZ = oz - az;
    const double u = ((tvecX * pvecX + tvecY * pvecY) + tvecZ * pvecZ) * invDet;
    if (!(u >= 0.0 && u <= 1.0)) {
        return miss;
    }
    const double qx = tvecY * e1z - tvecZ * e1y;
    const double qy = tvecZ * e1x - tvecX * e1z;
    const double qz = tvecX * e1y - tvecY * e1x;
    const double v = ((dx * qx + dy * qy) + dz * qz) * invDet;
    if (!(v >= 0.0 && u + v <= 1.0)) {
        return miss;
    }
    const double t = ((e2x * qx + e2y * qy) + e2z * qz) * invDet;
    constexpr double kFloatMaxD = 3.4028234663852886e38;
    if (!(t >= 0.0 && t <= kFloatMaxD)) {
        return miss;
    }
    return RayTriangleHit{true, static_cast<float>(t), static_cast<float>(u),
                          static_cast<float>(v)};
}
inline bool CapsuleCapsule(const Capsule& a, const Capsule& b,
                           CapsuleCapsuleResult* outResult = nullptr) noexcept;

// Closest points between two segments, robust for parallel and zero-length segments.
inline float DistanceSqSegmentSegment(const Vec3& p1, const Vec3& q1, const Vec3& p2,
                                      const Vec3& q2, Vec3* outPoint1 = nullptr,
                                      Vec3* outPoint2 = nullptr) noexcept {
    if (!IsFinite(p1) || !IsFinite(q1) || !IsFinite(p2) || !IsFinite(q2)) {
        FTL_MA_WARN_AT("FTL-MA-05",
                       "DistanceSqSegmentSegment received non-finite input",
                       "DistanceSqSegmentSegment получил не-конечные данные");
        if (outPoint1 != nullptr) {
            *outPoint1 = p1;
        }
        if (outPoint2 != nullptr) {
            *outPoint2 = p2;
        }
        return core::PositiveInfinity();
    }
    const Vec3 d1 = q1 - p1;
    const Vec3 d2 = q2 - p2;
    const Vec3 r = p1 - p2;
    const float a = Dot(d1, d1);
    const float e = Dot(d2, d2);
    const float f = Dot(d2, r);
    constexpr float kSegmentEps = 1e-20f;
    float s = 0.0f;
    float t = 0.0f;
    if (a <= kSegmentEps && e <= kSegmentEps) {
        s = 0.0f;
        t = 0.0f;
    } else if (a <= kSegmentEps) {
        s = 0.0f;
        t = Clamp(f / e, 0.0f, 1.0f);
    } else if (e <= kSegmentEps) {
        t = 0.0f;
        s = Clamp(-Dot(d1, r) / a, 0.0f, 1.0f);
    } else {
        const float c = Dot(d1, r);
        const float b = Dot(d1, d2);
        const float denom = a * e - b * b;
        if (denom > 1e-12f * a * e) {
            s = Clamp((b * f - c * e) / denom, 0.0f, 1.0f);
        } else {
            s = 0.0f;
        }
        t = (b * s + f) / e;
        if (t < 0.0f) {
            t = 0.0f;
            s = Clamp(-c / a, 0.0f, 1.0f);
        } else if (t > 1.0f) {
            t = 1.0f;
            s = Clamp((b - c) / a, 0.0f, 1.0f);
        }
    }
    const Vec3 closest1 = p1 + d1 * s;
    const Vec3 closest2 = p2 + d2 * t;
    if (outPoint1 != nullptr) {
        *outPoint1 = closest1;
    }
    if (outPoint2 != nullptr) {
        *outPoint2 = closest2;
    }
    return LengthSq(closest2 - closest1);
}

inline bool CapsuleCapsule(const Capsule& a, const Capsule& b,
                           CapsuleCapsuleResult* outResult) noexcept {
    CapsuleCapsuleResult result{false, 0.0f, 0.0f, a.a, b.a};
    if (!a.IsValid() || !b.IsValid()) {
        FTL_MA_WARN_AT("FTL-MA-09",
                       "CapsuleCapsule received invalid capsule (non-finite or negative radius)",
                       "CapsuleCapsule получил некорректную капсулу (не-конечные данные или отрицательный радиус)");
        if (outResult != nullptr) {
            *outResult = result;
        }
        return false;
    }
    Vec3 pointA{};
    Vec3 pointB{};
    const float distanceSq = DistanceSqSegmentSegment(a.a, a.b, b.a, b.b, &pointA, &pointB);
    const float distance = Sqrt(distanceSq);
    const float radiusSum = a.radius + b.radius;
    result.intersects = distance <= radiusSum;
    result.centerlineDistance = distance;
    result.penetration = radiusSum - distance;
    result.pointA = pointA;
    result.pointB = pointB;
    if (outResult != nullptr) {
        *outResult = result;
    }
    return result.intersects;
}

inline bool SphereAabb(const Sphere& sphere, const Aabb& box, Vec3* outClosest = nullptr) noexcept {
    if (!sphere.IsValid() || !box.IsValid()) {
        FTL_MA_WARN_AT("FTL-MA-09",
                       "SphereAabb received invalid sphere or AABB",
                       "SphereAabb получил некорректную сферу или AABB");
        if (outClosest != nullptr) {
            *outClosest = sphere.center;
        }
        return false;
    }
    const Vec3 closest = box.ClosestPoint(sphere.center);
    if (outClosest != nullptr) {
        *outClosest = closest;
    }
    return LengthSq(sphere.center - closest) <= sphere.radius * sphere.radius;
}

inline bool AabbSphere(const Aabb& box, const Sphere& sphere, Vec3* outClosest = nullptr) noexcept {
    return SphereAabb(sphere, box, outClosest);
}

inline bool AabbAabb(const Aabb& a, const Aabb& b) noexcept {
    if (!a.IsValid() || !b.IsValid()) {
        FTL_MA_WARN_AT("FTL-MA-09",
                       "AabbAabb received invalid AABB",
                       "AabbAabb получил некорректный AABB");
        return false;
    }
    return a.min.x <= b.max.x && a.max.x >= b.min.x && a.min.y <= b.max.y &&
           a.max.y >= b.min.y && a.min.z <= b.max.z && a.max.z >= b.min.z;
}

// Barycentric coordinates (u, v, w) with p ~= u*a + v*b + w*c.
// Degenerate or non-finite input returns (-1, -1, -1).
inline Vec3 Barycentric(const Vec3& p, const Vec3& a, const Vec3& b, const Vec3& c) noexcept {
    if (!IsFinite(p) || !IsFinite(a) || !IsFinite(b) || !IsFinite(c)) {
        FTL_MA_WARN_AT("FTL-MA-05",
                       "Barycentric received non-finite input",
                       "Barycentric получил не-конечные данные");
        return Vec3{-1.0f, -1.0f, -1.0f};
    }
    const double v0x = static_cast<double>(b.x) - static_cast<double>(a.x);
    const double v0y = static_cast<double>(b.y) - static_cast<double>(a.y);
    const double v0z = static_cast<double>(b.z) - static_cast<double>(a.z);
    const double v1x = static_cast<double>(c.x) - static_cast<double>(a.x);
    const double v1y = static_cast<double>(c.y) - static_cast<double>(a.y);
    const double v1z = static_cast<double>(c.z) - static_cast<double>(a.z);
    const double v2x = static_cast<double>(p.x) - static_cast<double>(a.x);
    const double v2y = static_cast<double>(p.y) - static_cast<double>(a.y);
    const double v2z = static_cast<double>(p.z) - static_cast<double>(a.z);
    const double d00 = v0x * v0x + v0y * v0y + v0z * v0z;
    const double d01 = v0x * v1x + v0y * v1y + v0z * v1z;
    const double d11 = v1x * v1x + v1y * v1y + v1z * v1z;
    const double d20 = v2x * v0x + v2y * v0y + v2z * v0z;
    const double d21 = v2x * v1x + v2y * v1y + v2z * v1z;
    const double denom = d00 * d11 - d01 * d01;
    if (!(d00 > 0.0) || !(d11 > 0.0) || !(denom > 1e-12 * d00 * d11)) {
        FTL_MA_WARN_AT("FTL-MA-05",
                       "Barycentric received degenerate triangle",
                       "Barycentric получил вырожденный треугольник");
        return Vec3{-1.0f, -1.0f, -1.0f};
    }
    const double invDenom = 1.0 / denom;
    const double v = (d11 * d20 - d01 * d21) * invDenom;
    const double w = (d00 * d21 - d01 * d20) * invDenom;
    return Vec3{static_cast<float>(1.0 - v - w), static_cast<float>(v),
                static_cast<float>(w)};
}

inline Vec3 ClosestPointOnSegment(const Vec3& point, const Vec3& a, const Vec3& b) noexcept {
    if (!IsFinite(point) || !IsFinite(a) || !IsFinite(b)) {
        FTL_MA_WARN_AT("FTL-MA-05",
                       "ClosestPointOnSegment received non-finite input",
                       "ClosestPointOnSegment получил не-конечные данные");
        return a;
    }
    const double abx = static_cast<double>(b.x) - static_cast<double>(a.x);
    const double aby = static_cast<double>(b.y) - static_cast<double>(a.y);
    const double abz = static_cast<double>(b.z) - static_cast<double>(a.z);
    const double denom = abx * abx + aby * aby + abz * abz;
    if (!(denom > 0.0)) {
        return a;
    }
    const double apx = static_cast<double>(point.x) - static_cast<double>(a.x);
    const double apy = static_cast<double>(point.y) - static_cast<double>(a.y);
    const double apz = static_cast<double>(point.z) - static_cast<double>(a.z);
    double t = (apx * abx + apy * aby + apz * abz) / denom;
    if (t < 0.0) {
        t = 0.0;
    } else if (t > 1.0) {
        t = 1.0;
    }
    return Vec3{static_cast<float>(static_cast<double>(a.x) + abx * t),
                static_cast<float>(static_cast<double>(a.y) + aby * t),
                static_cast<float>(static_cast<double>(a.z) + abz * t)};
}

inline Vec3 ClosestPointOnTriangle(const Vec3& point, const Vec3& a, const Vec3& b,
                                   const Vec3& c) noexcept {
    if (!IsFinite(point) || !IsFinite(a) || !IsFinite(b) || !IsFinite(c)) {
        FTL_MA_WARN_AT("FTL-MA-05",
                       "ClosestPointOnTriangle received non-finite input",
                       "ClosestPointOnTriangle получил не-конечные данные");
        return point;
    }
    const double px = static_cast<double>(point.x);
    const double py = static_cast<double>(point.y);
    const double pz = static_cast<double>(point.z);
    const double ax = static_cast<double>(a.x);
    const double ay = static_cast<double>(a.y);
    const double az = static_cast<double>(a.z);
    const double bx = static_cast<double>(b.x);
    const double by = static_cast<double>(b.y);
    const double bz = static_cast<double>(b.z);
    const double cx = static_cast<double>(c.x);
    const double cy = static_cast<double>(c.y);
    const double cz = static_cast<double>(c.z);
    const double abx = bx - ax;
    const double aby = by - ay;
    const double abz = bz - az;
    const double acx = cx - ax;
    const double acy = cy - ay;
    const double acz = cz - az;
    const double crx = aby * acz - abz * acy;
    const double cry = abz * acx - abx * acz;
    const double crz = abx * acy - aby * acx;
    const double areaSq = crx * crx + cry * cry + crz * crz;
    const double abLenSq = abx * abx + aby * aby + abz * abz;
    const double acLenSq = acx * acx + acy * acy + acz * acz;
    if (!(abLenSq > 0.0) || !(acLenSq > 0.0) ||
        !(areaSq > 1e-12 * abLenSq * acLenSq)) {
        FTL_MA_WARN_AT("FTL-MA-05",
                       "ClosestPointOnTriangle received degenerate triangle; using edges",
                       "ClosestPointOnTriangle получил вырожденный треугольник; используются рёбра");
        const Vec3 p1 = ClosestPointOnSegment(point, a, b);
        const Vec3 p2 = ClosestPointOnSegment(point, b, c);
        const Vec3 p3 = ClosestPointOnSegment(point, c, a);
        const double d1x = px - static_cast<double>(p1.x);
        const double d1y = py - static_cast<double>(p1.y);
        const double d1z = pz - static_cast<double>(p1.z);
        const double d2x = px - static_cast<double>(p2.x);
        const double d2y = py - static_cast<double>(p2.y);
        const double d2z = pz - static_cast<double>(p2.z);
        const double d3x = px - static_cast<double>(p3.x);
        const double d3y = py - static_cast<double>(p3.y);
        const double d3z = pz - static_cast<double>(p3.z);
        const double d1 = d1x * d1x + d1y * d1y + d1z * d1z;
        const double d2 = d2x * d2x + d2y * d2y + d2z * d2z;
        const double d3 = d3x * d3x + d3y * d3y + d3z * d3z;
        if (d1 <= d2 && d1 <= d3) {
            return p1;
        }
        if (d2 <= d3) {
            return p2;
        }
        return p3;
    }
    const double apx = px - ax;
    const double apy = py - ay;
    const double apz = pz - az;
    const double d1 = abx * apx + aby * apy + abz * apz;
    const double d2 = acx * apx + acy * apy + acz * apz;
    if (d1 <= 0.0 && d2 <= 0.0) {
        return a;
    }
    const double bpx = px - bx;
    const double bpy = py - by;
    const double bpz = pz - bz;
    const double d3 = abx * bpx + aby * bpy + abz * bpz;
    const double d4 = acx * bpx + acy * bpy + acz * bpz;
    if (d3 >= 0.0 && d4 <= d3) {
        return b;
    }
    const double vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0) {
        const double v = d1 / (d1 - d3);
        return Vec3{static_cast<float>(ax + abx * v), static_cast<float>(ay + aby * v),
                    static_cast<float>(az + abz * v)};
    }
    const double cpx = px - cx;
    const double cpy = py - cy;
    const double cpz = pz - cz;
    const double d5 = abx * cpx + aby * cpy + abz * cpz;
    const double d6 = acx * cpx + acy * cpy + acz * cpz;
    if (d6 >= 0.0 && d5 <= d6) {
        return c;
    }
    const double vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0) {
        const double w = d2 / (d2 - d6);
        return Vec3{static_cast<float>(ax + acx * w), static_cast<float>(ay + acy * w),
                    static_cast<float>(az + acz * w)};
    }
    const double va = d3 * d6 - d5 * d4;
    if (va <= 0.0 && (d4 - d3) >= 0.0 && (d5 - d6) >= 0.0) {
        const double w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        return Vec3{static_cast<float>(bx + (cx - bx) * w),
                    static_cast<float>(by + (cy - by) * w),
                    static_cast<float>(bz + (cz - bz) * w)};
    }
    const double denom = 1.0 / (va + vb + vc);
    const double v = vb * denom;
    const double w = vc * denom;
    return Vec3{static_cast<float>(ax + abx * v + acx * w),
                static_cast<float>(ay + aby * v + acy * w),
                static_cast<float>(az + abz * v + acz * w)};
}
// Frustum-AABB test with positive-vertex / negative-vertex plane tests.
inline Containment IntersectAabb(const Frustum& frustum, const Aabb& box) noexcept {
    if (!box.IsValid()) {
        FTL_MA_WARN_AT("FTL-MA-09",
                       "Frustum-AABB test received invalid AABB",
                       "Проверка Frustum-AABB получила некорректный AABB");
        return Containment::Outside;
    }
    bool intersects = false;
    for (int i = 0; i < 6; ++i) {
        const Plane& plane = frustum.planes[i];
        if (!IsFinite(plane.normal) || !IsFinite(plane.d)) {
            FTL_MA_WARN_AT("FTL-MA-02",
                           "Frustum contains a non-finite plane",
                           "Frustum содержит не-конечную плоскость");
            return Containment::Outside;
        }
        if (LengthSq(plane.normal) <= 1e-20f) {
            // Constant plane (infinite far plane): d >= 0 is always satisfied.
            if (plane.d < 0.0f) {
                return Containment::Outside;
            }
            continue;
        }
        const Vec3 positive{
            plane.normal.x >= 0.0f ? box.max.x : box.min.x,
            plane.normal.y >= 0.0f ? box.max.y : box.min.y,
            plane.normal.z >= 0.0f ? box.max.z : box.min.z};
        if (plane.SignedDistance(positive) < 0.0f) {
            return Containment::Outside;
        }
        const Vec3 negative{
            plane.normal.x >= 0.0f ? box.min.x : box.max.x,
            plane.normal.y >= 0.0f ? box.min.y : box.max.y,
            plane.normal.z >= 0.0f ? box.min.z : box.max.z};
        if (plane.SignedDistance(negative) < 0.0f) {
            intersects = true;
        }
    }
    return intersects ? Containment::Intersect : Containment::Inside;
}

inline bool Intersects(const Frustum& frustum, const Aabb& box) noexcept {
    return IntersectAabb(frustum, box) != Containment::Outside;
}

// SAT OBB-OBB, 15 axes, MTV normal points from A toward B; translating B by
// normal * penetration separates the boxes (touching counts as intersection).
inline SatResult ObbObb(const Obb& a, const Obb& b) noexcept {
    SatResult miss{false, 0.0f, Vec3{0.0f, 0.0f, 1.0f}};
    if (!a.IsValid() || !b.IsValid()) {
        FTL_MA_WARN_AT("FTL-MA-09",
                       "ObbObb received invalid OBB (bad extents or non-orthonormal axes)",
                       "ObbObb получил некорректный OBB (плохие размеры или неортонормированные оси)");
        return miss;
    }
    const Vec3 delta = b.center - a.center;
    const Vec3 axesA[3] = {a.axes.c[0], a.axes.c[1], a.axes.c[2]};
    const Vec3 axesB[3] = {b.axes.c[0], b.axes.c[1], b.axes.c[2]};
    constexpr float kAxisEpsilon = 1e-12f;
    constexpr float kSeparatingEpsilon = 1e-6f;
    float bestPenetration = core::PositiveInfinity();
    Vec3 bestAxis{0.0f, 0.0f, 1.0f};
    bool separated = false;

    const auto testAxis = [&](const Vec3& rawAxis) {
        if (separated) {
            return;
        }
        const float lenSq = LengthSq(rawAxis);
        if (lenSq <= kAxisEpsilon) {
            return;
        }
        const Vec3 axis = rawAxis * (1.0f / Sqrt(lenSq));
        const float distance = Abs(Dot(delta, axis));
        const float radiusA = Abs(Dot(axesA[0], axis)) * a.halfExtents.x +
                              Abs(Dot(axesA[1], axis)) * a.halfExtents.y +
                              Abs(Dot(axesA[2], axis)) * a.halfExtents.z;
        const float radiusB = Abs(Dot(axesB[0], axis)) * b.halfExtents.x +
                              Abs(Dot(axesB[1], axis)) * b.halfExtents.y +
                              Abs(Dot(axesB[2], axis)) * b.halfExtents.z;
        const float overlap = radiusA + radiusB - distance;
        if (overlap < -kSeparatingEpsilon) {
            separated = true;
            return;
        }
        if (overlap < bestPenetration) {
            bestPenetration = overlap;
            bestAxis = axis;
        }
    };

    for (int i = 0; i < 3; ++i) {
        testAxis(axesA[i]);
    }
    for (int i = 0; i < 3; ++i) {
        testAxis(axesB[i]);
    }
    for (int i = 0; i < 3 && !separated; ++i) {
        for (int j = 0; j < 3 && !separated; ++j) {
            testAxis(Cross(axesA[i], axesB[j]));
        }
    }
    if (separated) {
        return miss;
    }
    if (Dot(bestAxis, delta) < 0.0f) {
        bestAxis = -bestAxis;
    }
    const float penetration = Max(0.0f, bestPenetration);
    return SatResult{true, penetration, bestAxis};
}

// ---------------------------------------------------------------------------
// Batch SoA structures for Ray-AABB and Ray-Triangle kernels.

struct alignas(32) AabbBatch {
    float minX[8];
    float minY[8];
    float minZ[8];
    float maxX[8];
    float maxY[8];
    float maxZ[8];

    void Set(Size lane, const Aabb& box) noexcept {
        const Size index = lane & 7u;
        minX[index] = box.min.x;
        minY[index] = box.min.y;
        minZ[index] = box.min.z;
        maxX[index] = box.max.x;
        maxY[index] = box.max.y;
        maxZ[index] = box.max.z;
    }
    Aabb Get(Size lane) const noexcept {
        const Size index = lane & 7u;
        return Aabb{Vec3{minX[index], minY[index], minZ[index]},
                    Vec3{maxX[index], maxY[index], maxZ[index]}};
    }
};

struct alignas(32) TriangleBatch {
    float ax[8];
    float ay[8];
    float az[8];
    float bx[8];
    float by[8];
    float bz[8];
    float cx[8];
    float cy[8];
    float cz[8];

    void Set(Size lane, const Triangle& tri) noexcept {
        const Size index = lane & 7u;
        ax[index] = tri.a.x;
        ay[index] = tri.a.y;
        az[index] = tri.a.z;
        bx[index] = tri.b.x;
        by[index] = tri.b.y;
        bz[index] = tri.b.z;
        cx[index] = tri.c.x;
        cy[index] = tri.c.y;
        cz[index] = tri.c.z;
    }
    Triangle Get(Size lane) const noexcept {
        const Size index = lane & 7u;
        return Triangle{Vec3{ax[index], ay[index], az[index]},
                        Vec3{bx[index], by[index], bz[index]},
                        Vec3{cx[index], cy[index], cz[index]}};
    }
};

struct alignas(32) RayAabbResultBatch {
    float tNear[8];
    float tFar[8];
    Uint32 hitMask;
};

struct alignas(32) RayTriangleResultBatch {
    float t[8];
    float u[8];
    float v[8];
    Uint32 hitMask;
};


namespace Simd {

namespace Scalar {

inline void RayAabb8(const core::RayBatch& rays, const AabbBatch& boxes,
                     RayAabbResultBatch& out) noexcept {
    Uint32 mask = 0u;
    for (int lane = 0; lane < 8; ++lane) {
        const Ray ray{Vec3{rays.ox[lane], rays.oy[lane], rays.oz[lane]},
                      Vec3{rays.dx[lane], rays.dy[lane], rays.dz[lane]}};
        const RayInterval result = RayAabb(ray, boxes.Get(static_cast<Size>(lane)));
        out.tNear[lane] = result.tNear;
        out.tFar[lane] = result.tFar;
        if (result.hit) {
            mask |= (1u << static_cast<unsigned>(lane));
        }
    }
    out.hitMask = mask;
}

inline void RayTriangle8(const core::RayBatch& rays, const TriangleBatch& triangles,
                         bool cullBackface, RayTriangleResultBatch& out) noexcept {
    Uint32 mask = 0u;
    for (int lane = 0; lane < 8; ++lane) {
        const Ray ray{Vec3{rays.ox[lane], rays.oy[lane], rays.oz[lane]},
                      Vec3{rays.dx[lane], rays.dy[lane], rays.dz[lane]}};
        const RayTriangleHit result =
            RayTriangle(ray, triangles.Get(static_cast<Size>(lane)), cullBackface);
        out.t[lane] = result.hit ? result.t : 0.0f;
        out.u[lane] = result.hit ? result.u : 0.0f;
        out.v[lane] = result.hit ? result.v : 0.0f;
        if (result.hit) {
            mask |= (1u << static_cast<unsigned>(lane));
        }
    }
    out.hitMask = mask;
}

} // namespace Scalar

namespace Avx2 {

#if defined(FTL_MA_GEO_HAS_AVX2)

inline bool Available() noexcept {
    return ::ftl::ma::Simd::HasAvx2();
}

FTL_MA_GEO_TARGET_AVX2
inline __m256 FiniteVectorMask(__m256 value) noexcept {
    const __m256 absValue = _mm256_andnot_ps(_mm256_set1_ps(-0.0f), value);
    return _mm256_cmp_ps(absValue, _mm256_set1_ps(3.402823466e38f), _CMP_LE_OQ);
}

FTL_MA_GEO_TARGET_AVX2
inline void RayAabb8(const core::RayBatch& rays, const AabbBatch& boxes,
                     RayAabbResultBatch& out) noexcept {
    const __m256 ox = _mm256_loadu_ps(rays.ox);
    const __m256 oy = _mm256_loadu_ps(rays.oy);
    const __m256 oz = _mm256_loadu_ps(rays.oz);
    const __m256 dx = _mm256_loadu_ps(rays.dx);
    const __m256 dy = _mm256_loadu_ps(rays.dy);
    const __m256 dz = _mm256_loadu_ps(rays.dz);
    const __m256 zero = _mm256_setzero_ps();
    const __m256 posInf = _mm256_set1_ps(core::PositiveInfinity());
    const __m256 negInf = _mm256_set1_ps(core::NegativeInfinity());
    const __m256 mins[3] = {_mm256_loadu_ps(boxes.minX), _mm256_loadu_ps(boxes.minY),
                            _mm256_loadu_ps(boxes.minZ)};
    const __m256 maxs[3] = {_mm256_loadu_ps(boxes.maxX), _mm256_loadu_ps(boxes.maxY),
                            _mm256_loadu_ps(boxes.maxZ)};
    __m256 valid = FiniteVectorMask(ox);
    valid = _mm256_and_ps(valid, FiniteVectorMask(oy));
    valid = _mm256_and_ps(valid, FiniteVectorMask(oz));
    valid = _mm256_and_ps(valid, FiniteVectorMask(dx));
    valid = _mm256_and_ps(valid, FiniteVectorMask(dy));
    valid = _mm256_and_ps(valid, FiniteVectorMask(dz));
    for (int axis = 0; axis < 3; ++axis) {
        valid = _mm256_and_ps(valid, FiniteVectorMask(mins[axis]));
        valid = _mm256_and_ps(valid, FiniteVectorMask(maxs[axis]));
        valid = _mm256_and_ps(valid, _mm256_cmp_ps(mins[axis], maxs[axis], _CMP_LE_OQ));
    }
    const __m256 zeroDir = _mm256_and_ps(
        _mm256_and_ps(_mm256_cmp_ps(dx, zero, _CMP_EQ_OQ), _mm256_cmp_ps(dy, zero, _CMP_EQ_OQ)),
        _mm256_cmp_ps(dz, zero, _CMP_EQ_OQ));
    valid = _mm256_andnot_ps(zeroDir, valid);
    if constexpr (::ftl::ma::detail::kDiagEnabled) {
        if (_mm256_movemask_ps(valid) != 0xff) {
            FTL_MA_WARN_AT("FTL-MA-05",
                           "avx2::RayAabb8 found an invalid or zero-direction lane; lane misses",
                           "avx2::RayAabb8 обнаружил некорректную полосу или нулевое направление; промах");
        }
    }

    __m256 tNear = negInf;
    __m256 tFar = posInf;
    const __m256 origins[3] = {ox, oy, oz};
    const __m256 directions[3] = {dx, dy, dz};
    for (int axis = 0; axis < 3; ++axis) {
        const __m256 origin = origins[axis];
        const __m256 direction = directions[axis];
        const __m256 boxMin = mins[axis];
        const __m256 boxMax = maxs[axis];
        const __m256 dirZero = _mm256_cmp_ps(direction, zero, _CMP_EQ_OQ);
        const __m256 outside = _mm256_or_ps(_mm256_cmp_ps(origin, boxMin, _CMP_LT_OQ),
                                            _mm256_cmp_ps(origin, boxMax, _CMP_GT_OQ));
        valid = _mm256_andnot_ps(_mm256_and_ps(dirZero, outside), valid);
        // Direct slab division avoids reciprocal overflow / 0*Inf NaN for tiny
        // finite directions while preserving exact closed face intervals.
        const __m256 a = _mm256_div_ps(_mm256_sub_ps(boxMin, origin), direction);
        const __m256 b = _mm256_div_ps(_mm256_sub_ps(boxMax, origin), direction);
        __m256 low = _mm256_min_ps(a, b);
        __m256 high = _mm256_max_ps(a, b);
        low = _mm256_blendv_ps(low, negInf, dirZero);
        high = _mm256_blendv_ps(high, posInf, dirZero);
        tNear = _mm256_max_ps(tNear, low);
        tFar = _mm256_min_ps(tFar, high);
        valid = _mm256_and_ps(valid, _mm256_cmp_ps(tNear, tFar, _CMP_LE_OQ));
    }
    valid = _mm256_and_ps(valid, _mm256_cmp_ps(tFar, zero, _CMP_GE_OQ));
    const __m256 hitNear = _mm256_max_ps(tNear, zero);
    const __m256 outNear = _mm256_and_ps(hitNear, valid);
    const __m256 outFar = _mm256_and_ps(tFar, valid);
    _mm256_storeu_ps(out.tNear, outNear);
    _mm256_storeu_ps(out.tFar, outFar);
    out.hitMask = static_cast<Uint32>(_mm256_movemask_ps(valid));
    _mm256_zeroupper();
}

struct RayTriangleMasks4 {
    Uint32 Hit;
    Uint32 NonDegenerate;
};

FTL_MA_GEO_TARGET_AVX2
inline __m256d Load4Double(const float* ptr) noexcept {
    return _mm256_cvtps_pd(_mm_loadu_ps(ptr));
}

FTL_MA_GEO_TARGET_AVX2
inline void Store4Float(float* ptr, __m256d value) noexcept {
    _mm_storeu_ps(ptr, _mm256_cvtpd_ps(value));
}

// Double-precision 4-lane Moller-Trumbore half: detScale/det/u/v/t are all
// evaluated in double, so large finite scales do not overflow the relative
// tolerance and tiny scales keep parity with scalar RayTriangle.
FTL_MA_GEO_TARGET_AVX2
inline RayTriangleMasks4 RayTriangle4Double(const core::RayBatch& rays,
                                            const TriangleBatch& triangles, int offset,
                                            bool cullBackface, float* outT, float* outU,
                                            float* outV) noexcept {
    const __m256d ax = Load4Double(triangles.ax + offset);
    const __m256d ay = Load4Double(triangles.ay + offset);
    const __m256d az = Load4Double(triangles.az + offset);
    const __m256d bx = Load4Double(triangles.bx + offset);
    const __m256d by = Load4Double(triangles.by + offset);
    const __m256d bz = Load4Double(triangles.bz + offset);
    const __m256d cx = Load4Double(triangles.cx + offset);
    const __m256d cy = Load4Double(triangles.cy + offset);
    const __m256d cz = Load4Double(triangles.cz + offset);
    const __m256d ox = Load4Double(rays.ox + offset);
    const __m256d oy = Load4Double(rays.oy + offset);
    const __m256d oz = Load4Double(rays.oz + offset);
    const __m256d dx = Load4Double(rays.dx + offset);
    const __m256d dy = Load4Double(rays.dy + offset);
    const __m256d dz = Load4Double(rays.dz + offset);
    const __m256d zero = _mm256_setzero_pd();
    const __m256d one = _mm256_set1_pd(1.0);
    const __m256d eps = _mm256_set1_pd(1e-8);
    const __m256d maxFloat = _mm256_set1_pd(3.4028234663852886e38);

    const __m256d e1x = _mm256_sub_pd(bx, ax);
    const __m256d e1y = _mm256_sub_pd(by, ay);
    const __m256d e1z = _mm256_sub_pd(bz, az);
    const __m256d e2x = _mm256_sub_pd(cx, ax);
    const __m256d e2y = _mm256_sub_pd(cy, ay);
    const __m256d e2z = _mm256_sub_pd(cz, az);
    __m256d e1LenSq = _mm256_add_pd(_mm256_mul_pd(e1x, e1x), _mm256_mul_pd(e1y, e1y));
    e1LenSq = _mm256_add_pd(e1LenSq, _mm256_mul_pd(e1z, e1z));
    __m256d e2LenSq = _mm256_add_pd(_mm256_mul_pd(e2x, e2x), _mm256_mul_pd(e2y, e2y));
    e2LenSq = _mm256_add_pd(e2LenSq, _mm256_mul_pd(e2z, e2z));
    __m256d dirLenSq = _mm256_add_pd(_mm256_mul_pd(dx, dx), _mm256_mul_pd(dy, dy));
    dirLenSq = _mm256_add_pd(dirLenSq, _mm256_mul_pd(dz, dz));
    const __m256d detScale = _mm256_sqrt_pd(
        _mm256_mul_pd(_mm256_mul_pd(e1LenSq, e2LenSq), dirLenSq));
    const __m256d detTolerance = _mm256_mul_pd(eps, detScale);
    const __m256d px = _mm256_sub_pd(_mm256_mul_pd(dy, e2z), _mm256_mul_pd(dz, e2y));
    const __m256d py = _mm256_sub_pd(_mm256_mul_pd(dz, e2x), _mm256_mul_pd(dx, e2z));
    const __m256d pz = _mm256_sub_pd(_mm256_mul_pd(dx, e2y), _mm256_mul_pd(dy, e2x));
    __m256d det = _mm256_add_pd(_mm256_mul_pd(e1x, px), _mm256_mul_pd(e1y, py));
    det = _mm256_add_pd(det, _mm256_mul_pd(e1z, pz));
    const __m256d absDet =
        _mm256_andnot_pd(_mm256_set1_pd(-0.0), det);
    const __m256d nonDegenerate = _mm256_cmp_pd(absDet, detTolerance, _CMP_GT_OQ);
    __m256d hitMask = cullBackface ? _mm256_cmp_pd(det, detTolerance, _CMP_GT_OQ)
                                   : nonDegenerate;
    const __m256d invDet = _mm256_div_pd(one, det);
    const __m256d tx = _mm256_sub_pd(ox, ax);
    const __m256d ty = _mm256_sub_pd(oy, ay);
    const __m256d tz = _mm256_sub_pd(oz, az);
    __m256d uDot = _mm256_add_pd(_mm256_mul_pd(tx, px), _mm256_mul_pd(ty, py));
    uDot = _mm256_add_pd(uDot, _mm256_mul_pd(tz, pz));
    const __m256d u = _mm256_mul_pd(uDot, invDet);
    hitMask = _mm256_and_pd(hitMask, _mm256_cmp_pd(u, zero, _CMP_GE_OQ));
    hitMask = _mm256_and_pd(hitMask, _mm256_cmp_pd(u, one, _CMP_LE_OQ));
    const __m256d qx = _mm256_sub_pd(_mm256_mul_pd(ty, e1z), _mm256_mul_pd(tz, e1y));
    const __m256d qy = _mm256_sub_pd(_mm256_mul_pd(tz, e1x), _mm256_mul_pd(tx, e1z));
    const __m256d qz = _mm256_sub_pd(_mm256_mul_pd(tx, e1y), _mm256_mul_pd(ty, e1x));
    __m256d vDot = _mm256_add_pd(_mm256_mul_pd(dx, qx), _mm256_mul_pd(dy, qy));
    vDot = _mm256_add_pd(vDot, _mm256_mul_pd(dz, qz));
    const __m256d v = _mm256_mul_pd(vDot, invDet);
    hitMask = _mm256_and_pd(hitMask, _mm256_cmp_pd(v, zero, _CMP_GE_OQ));
    hitMask = _mm256_and_pd(hitMask, _mm256_cmp_pd(_mm256_add_pd(u, v), one, _CMP_LE_OQ));
    __m256d tDot = _mm256_add_pd(_mm256_mul_pd(e2x, qx), _mm256_mul_pd(e2y, qy));
    tDot = _mm256_add_pd(tDot, _mm256_mul_pd(e2z, qz));
    const __m256d t = _mm256_mul_pd(tDot, invDet);
    hitMask = _mm256_and_pd(hitMask, _mm256_cmp_pd(t, zero, _CMP_GE_OQ));
    hitMask = _mm256_and_pd(hitMask, _mm256_cmp_pd(t, maxFloat, _CMP_LE_OQ));

    const int hitBits = _mm256_movemask_pd(hitMask);
    const int nonDegenerateBits = _mm256_movemask_pd(nonDegenerate);
    const long long b0 = -static_cast<long long>((hitBits >> 0) & 1);
    const long long b1 = -static_cast<long long>((hitBits >> 1) & 1);
    const long long b2 = -static_cast<long long>((hitBits >> 2) & 1);
    const long long b3 = -static_cast<long long>((hitBits >> 3) & 1);
    const __m256d hitMaskD =
        _mm256_castsi256_pd(_mm256_set_epi64x(b3, b2, b1, b0));
    Store4Float(outT + offset, _mm256_and_pd(t, hitMaskD));
    Store4Float(outU + offset, _mm256_and_pd(u, hitMaskD));
    Store4Float(outV + offset, _mm256_and_pd(v, hitMaskD));
    return RayTriangleMasks4{static_cast<Uint32>(hitBits),
                             static_cast<Uint32>(nonDegenerateBits)};
}

FTL_MA_GEO_TARGET_AVX2
inline void RayTriangle8(const core::RayBatch& rays, const TriangleBatch& triangles,
                         bool cullBackface, RayTriangleResultBatch& out) noexcept {
    const __m256 ox = _mm256_loadu_ps(rays.ox);
    const __m256 oy = _mm256_loadu_ps(rays.oy);
    const __m256 oz = _mm256_loadu_ps(rays.oz);
    const __m256 dx = _mm256_loadu_ps(rays.dx);
    const __m256 dy = _mm256_loadu_ps(rays.dy);
    const __m256 dz = _mm256_loadu_ps(rays.dz);
    const __m256 ax = _mm256_loadu_ps(triangles.ax);
    const __m256 ay = _mm256_loadu_ps(triangles.ay);
    const __m256 az = _mm256_loadu_ps(triangles.az);
    const __m256 bx = _mm256_loadu_ps(triangles.bx);
    const __m256 by = _mm256_loadu_ps(triangles.by);
    const __m256 bz = _mm256_loadu_ps(triangles.bz);
    const __m256 cx = _mm256_loadu_ps(triangles.cx);
    const __m256 cy = _mm256_loadu_ps(triangles.cy);
    const __m256 cz = _mm256_loadu_ps(triangles.cz);
    const __m256 zero = _mm256_setzero_ps();
    __m256 valid = FiniteVectorMask(ox);
    valid = _mm256_and_ps(valid, FiniteVectorMask(oy));
    valid = _mm256_and_ps(valid, FiniteVectorMask(oz));
    valid = _mm256_and_ps(valid, FiniteVectorMask(dx));
    valid = _mm256_and_ps(valid, FiniteVectorMask(dy));
    valid = _mm256_and_ps(valid, FiniteVectorMask(dz));
    valid = _mm256_and_ps(valid, FiniteVectorMask(ax));
    valid = _mm256_and_ps(valid, FiniteVectorMask(ay));
    valid = _mm256_and_ps(valid, FiniteVectorMask(az));
    valid = _mm256_and_ps(valid, FiniteVectorMask(bx));
    valid = _mm256_and_ps(valid, FiniteVectorMask(by));
    valid = _mm256_and_ps(valid, FiniteVectorMask(bz));
    valid = _mm256_and_ps(valid, FiniteVectorMask(cx));
    valid = _mm256_and_ps(valid, FiniteVectorMask(cy));
    valid = _mm256_and_ps(valid, FiniteVectorMask(cz));
    const __m256 zeroDir = _mm256_and_ps(
        _mm256_and_ps(_mm256_cmp_ps(dx, zero, _CMP_EQ_OQ), _mm256_cmp_ps(dy, zero, _CMP_EQ_OQ)),
        _mm256_cmp_ps(dz, zero, _CMP_EQ_OQ));
    valid = _mm256_andnot_ps(zeroDir, valid);
    const Uint32 inputValidMask = static_cast<Uint32>(_mm256_movemask_ps(valid));
    const RayTriangleMasks4 lo =
        RayTriangle4Double(rays, triangles, 0, cullBackface, out.t, out.u, out.v);
    const RayTriangleMasks4 hi =
        RayTriangle4Double(rays, triangles, 4, cullBackface, out.t, out.u, out.v);
    const Uint32 nonDegenerateMask =
        lo.NonDegenerate | (hi.NonDegenerate << 4u);
    const Uint32 hitMask = (lo.Hit | (hi.Hit << 4u)) & inputValidMask;
    if constexpr (::ftl::ma::detail::kDiagEnabled) {
        if ((inputValidMask & nonDegenerateMask) != 0xffu) {
            FTL_MA_WARN_AT("FTL-MA-05",
                           "avx2::RayTriangle8 found an invalid, parallel or degenerate lane",
                           "avx2::RayTriangle8 обнаружил некорректную, параллельную или вырожденную полосу");
        }
    }
    for (int lane = 0; lane < 8; ++lane) {
        if (((hitMask >> static_cast<unsigned>(lane)) & 1u) == 0u) {
            out.t[lane] = 0.0f;
            out.u[lane] = 0.0f;
            out.v[lane] = 0.0f;
        }
    }
    out.hitMask = hitMask;
    _mm256_zeroupper();
}

#else

inline bool Available() noexcept {
    return false;
}

inline void RayAabb8(const core::RayBatch& rays, const AabbBatch& boxes,
                     RayAabbResultBatch& out) noexcept {
    Scalar::RayAabb8(rays, boxes, out);
}

inline void RayTriangle8(const core::RayBatch& rays, const TriangleBatch& triangles,
                         bool cullBackface, RayTriangleResultBatch& out) noexcept {
    Scalar::RayTriangle8(rays, triangles, cullBackface, out);
}

#endif

} // namespace Avx2

inline bool HasAvx2() noexcept {
    return ::ftl::ma::Simd::HasAvx2();
}

inline void RayAabb8(const core::RayBatch& rays, const AabbBatch& boxes,
                     RayAabbResultBatch& out) noexcept {
    if (HasAvx2()) {
        Avx2::RayAabb8(rays, boxes, out);
    } else {
        Scalar::RayAabb8(rays, boxes, out);
    }
}

inline void RayTriangle8(const core::RayBatch& rays, const TriangleBatch& triangles,
                         bool cullBackface, RayTriangleResultBatch& out) noexcept {
    if (HasAvx2()) {
        Avx2::RayTriangle8(rays, triangles, cullBackface, out);
    } else {
        Scalar::RayTriangle8(rays, triangles, cullBackface, out);
    }
}

} // namespace Simd

// Runtime-dispatched batch functions with scalar tails (count may be any).
inline void RayAabbBatch(const Ray* rays, const Aabb* boxes, RayInterval* out,
                         Size count) noexcept {
    if (rays == nullptr || boxes == nullptr || out == nullptr) {
        if (count != 0u) {
            FTL_MA_WARN_AT("FTL-MA-10",
                           "RayAabbBatch received null pointer with non-zero count",
                           "RayAabbBatch получил нулевой указатель при ненулевом count");
        }
        return;
    }
    Size base = 0;
    for (; base + 8u <= count; base += 8u) {
        core::RayBatch rayBlock{};
        AabbBatch boxBlock{};
        for (Size lane = 0; lane < 8u; ++lane) {
            rayBlock.Set(lane, rays[base + lane].origin, rays[base + lane].direction);
            boxBlock.Set(lane, boxes[base + lane]);
        }
        RayAabbResultBatch result{};
        Simd::RayAabb8(rayBlock, boxBlock, result);
        for (Size lane = 0; lane < 8u; ++lane) {
            const bool hit = ((result.hitMask >> static_cast<unsigned>(lane)) & 1u) != 0u;
            out[base + lane] = RayInterval{hit, result.tNear[lane], result.tFar[lane]};
        }
    }
    for (; base < count; ++base) {
        out[base] = RayAabb(rays[base], boxes[base]);
    }
}

inline void RayTriangleBatch(const Ray* rays, const Triangle* triangles,
                             RayTriangleHit* out, bool cullBackface, Size count) noexcept {
    if (rays == nullptr || triangles == nullptr || out == nullptr) {
        if (count != 0u) {
            FTL_MA_WARN_AT("FTL-MA-10",
                           "RayTriangleBatch received null pointer with non-zero count",
                           "RayTriangleBatch получил нулевой указатель при ненулевом count");
        }
        return;
    }
    Size base = 0;
    for (; base + 8u <= count; base += 8u) {
        core::RayBatch rayBlock{};
        TriangleBatch triBlock{};
        for (Size lane = 0; lane < 8u; ++lane) {
            rayBlock.Set(lane, rays[base + lane].origin, rays[base + lane].direction);
            triBlock.Set(lane, triangles[base + lane]);
        }
        RayTriangleResultBatch result{};
        Simd::RayTriangle8(rayBlock, triBlock, cullBackface, result);
        for (Size lane = 0; lane < 8u; ++lane) {
            const bool hit = ((result.hitMask >> static_cast<unsigned>(lane)) & 1u) != 0u;
            out[base + lane] =
                RayTriangleHit{hit, result.t[lane], result.u[lane], result.v[lane]};
        }
    }
    for (; base < count; ++base) {
        out[base] = RayTriangle(rays[base], triangles[base], cullBackface);
    }
}

} // namespace ftl::ma::geo


namespace ftl::ma {

using geo::Aabb;
using geo::AabbAabb;
using geo::AabbBatch;
using geo::AabbSphere;
using geo::Barycentric;
using geo::Capsule;
using geo::CapsuleCapsule;
using geo::CapsuleCapsuleResult;
using geo::ClosestPointOnSegment;
using geo::ClosestPointOnTriangle;
using geo::Containment;
using geo::DistanceSqSegmentSegment;
using geo::Frustum;
using geo::FrustumFromViewProj;
using geo::FrustumPlane;
using geo::IntersectAabb;
using geo::Intersects;
using geo::NormalizePlane;
using geo::Obb;
using geo::ObbObb;
using geo::Plane;
using geo::PlaneFromPointNormal;
using geo::Ray;
using geo::RayAabb;
using geo::RayAabbBatch;
using geo::RayAabbResultBatch;
using geo::RayInterval;
using geo::RayPlane;
using geo::RaySphere;
using geo::RayTriangle;
using geo::RayTriangleBatch;
using geo::RayTriangleHit;
using geo::RayTriangleResultBatch;
using geo::SatResult;
using geo::Sphere;
using geo::SphereAabb;
using geo::Triangle;
using geo::TriangleBatch;

} // namespace ftl::ma
#if defined(FTL_MA_GEO_TARGET_AVX2)
#  undef FTL_MA_GEO_TARGET_AVX2
#endif
#if defined(FTL_MA_GEO_HAS_AVX2)
#  undef FTL_MA_GEO_HAS_AVX2
#endif
