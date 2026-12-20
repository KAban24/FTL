#pragma once

// FTL math interpolation: scalar/vector lerp, smoothstep, Hermite,
// Catmull-Rom, Bezier curves and critically damped springs.
// FTL math интерполяция: lerp, smoothstep, Эрмит, Катмулл-Ром, кривые Безье
// и критически демпфированные пружины.

#include "../types.hpp"
#include "core.hpp"

namespace ftl::ma::interp {

using core::Clamp;
using core::IsFinite;
using core::Vec2;
using core::Vec3;
using core::Vec4;

inline constexpr float Lerp(float a, float b, float t) noexcept {
    return a + (b - a) * t;
}

inline constexpr Vec2 Lerp(const Vec2& a, const Vec2& b, float t) noexcept {
    return Vec2{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
}

inline constexpr Vec3 Lerp(const Vec3& a, const Vec3& b, float t) noexcept {
    return Vec3{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
}

inline constexpr Vec4 Lerp(const Vec4& a, const Vec4& b, float t) noexcept {
    return Vec4{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t,
                a.w + (b.w - a.w) * t};
}

// Inverse lerp clamped to [0, 1]; equal edges return 0 (x < edge) or 1.
inline constexpr float InverseLerp(float a, float b, float value) noexcept {
    if (a == b) {
        return value >= a ? 1.0f : 0.0f;
    }
    return Clamp((value - a) / (b - a), 0.0f, 1.0f);
}

inline constexpr float Remap(float value, float inLow, float inHigh, float outLow,
                             float outHigh) noexcept {
    return Lerp(outLow, outHigh, InverseLerp(inLow, inHigh, value));
}

// Classic smoothstep 3t^2 - 2t^3 on clamped t = (x - edge0) / (edge1 - edge0).
inline constexpr float Smoothstep(float edge0, float edge1, float x) noexcept {
    if (edge0 == edge1) {
        return x >= edge0 ? 1.0f : 0.0f;
    }
    const float t = Clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Smootherstep 6t^5 - 15t^4 + 10t^3 (zero first and second derivatives at ends).
inline constexpr float Smootherstep(float edge0, float edge1, float x) noexcept {
    if (edge0 == edge1) {
        return x >= edge0 ? 1.0f : 0.0f;
    }
    const float t = Clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

// Cubic Hermite segment with explicit endpoint tangents m0, m1:
// h00 p0 + h10 m0 + h01 p1 + h11 m1, where
// h00 = 2t^3 - 3t^2 + 1, h10 = t^3 - 2t^2 + t,
// h01 = -2t^3 + 3t^2, h11 = t^3 - t^2.
inline constexpr float CubicHermite(float p0, float m0, float p1, float m1, float t) noexcept {
    const float t2 = t * t;
    const float t3 = t2 * t;
    const float h00 = 2.0f * t3 - 3.0f * t2 + 1.0f;
    const float h10 = t3 - 2.0f * t2 + t;
    const float h01 = -2.0f * t3 + 3.0f * t2;
    const float h11 = t3 - t2;
    return h00 * p0 + h10 * m0 + h01 * p1 + h11 * m1;
}

inline constexpr Vec3 CubicHermite(const Vec3& p0, const Vec3& m0, const Vec3& p1,
                                   const Vec3& m1, float t) noexcept {
    return Vec3{CubicHermite(p0.x, m0.x, p1.x, m1.x, t),
                CubicHermite(p0.y, m0.y, p1.y, m1.y, t),
                CubicHermite(p0.z, m0.z, p1.z, m1.z, t)};
}

// Uniform Catmull-Rom segment between p1 and p2 with neighbours p0 and p3.
// Basis: 0.5 * (2p1 + (-p0+p2)t + (2p0-5p1+4p2-p3)t^2 + (-p0+3p1-3p2+p3)t^3).
inline constexpr float CatmullRom(float p0, float p1, float p2, float p3, float t) noexcept {
    const float t2 = t * t;
    const float t3 = t2 * t;
    return 0.5f * ((2.0f * p1) + (-p0 + p2) * t +
                   (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2 +
                   (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
}

inline constexpr Vec2 CatmullRom(const Vec2& p0, const Vec2& p1, const Vec2& p2, const Vec2& p3,
                                 float t) noexcept {
    return Vec2{CatmullRom(p0.x, p1.x, p2.x, p3.x, t),
                CatmullRom(p0.y, p1.y, p2.y, p3.y, t)};
}

inline constexpr Vec3 CatmullRom(const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& p3,
                                 float t) noexcept {
    return Vec3{CatmullRom(p0.x, p1.x, p2.x, p3.x, t),
                CatmullRom(p0.y, p1.y, p2.y, p3.y, t),
                CatmullRom(p0.z, p1.z, p2.z, p3.z, t)};
}

inline constexpr Vec4 CatmullRom(const Vec4& p0, const Vec4& p1, const Vec4& p2, const Vec4& p3,
                                 float t) noexcept {
    return Vec4{CatmullRom(p0.x, p1.x, p2.x, p3.x, t),
                CatmullRom(p0.y, p1.y, p2.y, p3.y, t),
                CatmullRom(p0.z, p1.z, p2.z, p3.z, t),
                CatmullRom(p0.w, p1.w, p2.w, p3.w, t)};
}

// Global chain sampling with endpoint duplication (clamped neighbours).
// u is in [0, count - 1]; count == 1 returns values[0].
inline float CatmullRom(const float* values, Size count, float u) noexcept {
    if (values == nullptr || count == 0u || !IsFinite(u)) {
        FTL_MA_WARN_AT("FTL-MA-10",
                       "CatmullRom received invalid array or parameter; returning 0",
                       "CatmullRom получил некорректный массив или параметр; возвращён 0");
        return 0.0f;
    }
    if (count == 1u) {
        return values[0];
    }
    const float clamped = Clamp(u, 0.0f, static_cast<float>(count - 1u));
    Size index = static_cast<Size>(clamped);
    if (index >= count - 1u) {
        index = count - 2u;
    }
    const float t = clamped - static_cast<float>(index);
    const float p0 = values[index > 0u ? index - 1u : 0u];
    const float p1 = values[index];
    const float p2 = values[index + 1u];
    const float p3 = values[index + 2u < count ? index + 2u : count - 1u];
    return CatmullRom(p0, p1, p2, p3, t);
}

inline Vec3 CatmullRom(const Vec3* values, Size count, float u) noexcept {
    if (values == nullptr || count == 0u || !IsFinite(u)) {
        FTL_MA_WARN_AT("FTL-MA-10",
                       "CatmullRom(Vec3) received invalid array or parameter; returning zero",
                       "CatmullRom(Vec3) получил некорректный массив или параметр; возвращён ноль");
        return Vec3{};
    }
    if (count == 1u) {
        return values[0];
    }
    const float clamped = Clamp(u, 0.0f, static_cast<float>(count - 1u));
    Size index = static_cast<Size>(clamped);
    if (index >= count - 1u) {
        index = count - 2u;
    }
    const float t = clamped - static_cast<float>(index);
    const Vec3& p0 = values[index > 0u ? index - 1u : 0u];
    const Vec3& p1 = values[index];
    const Vec3& p2 = values[index + 1u];
    const Vec3& p3 = values[index + 2u < count ? index + 2u : count - 1u];
    return CatmullRom(p0, p1, p2, p3, t);
}

// Quadratic Bezier B(t) = (1-t)^2 p0 + 2(1-t)t p1 + t^2 p2.
inline constexpr float QuadraticBezier(float p0, float p1, float p2, float t) noexcept {
    const float u = 1.0f - t;
    return u * u * p0 + 2.0f * u * t * p1 + t * t * p2;
}

inline constexpr Vec2 QuadraticBezier(const Vec2& p0, const Vec2& p1, const Vec2& p2,
                                      float t) noexcept {
    const float u = 1.0f - t;
    return Vec2{u * u * p0.x + 2.0f * u * t * p1.x + t * t * p2.x,
                u * u * p0.y + 2.0f * u * t * p1.y + t * t * p2.y};
}

inline constexpr Vec3 QuadraticBezier(const Vec3& p0, const Vec3& p1, const Vec3& p2,
                                      float t) noexcept {
    const float u = 1.0f - t;
    return Vec3{u * u * p0.x + 2.0f * u * t * p1.x + t * t * p2.x,
                u * u * p0.y + 2.0f * u * t * p1.y + t * t * p2.y,
                u * u * p0.z + 2.0f * u * t * p1.z + t * t * p2.z};
}

// Quadratic Bezier derivative: 2(1-t)(p1 - p0) + 2t(p2 - p1).
inline constexpr float QuadraticBezierDerivative(float p0, float p1, float p2, float t) noexcept {
    return 2.0f * (1.0f - t) * (p1 - p0) + 2.0f * t * (p2 - p1);
}

inline constexpr Vec3 QuadraticBezierDerivative(const Vec3& p0, const Vec3& p1, const Vec3& p2,
                                                float t) noexcept {
    return Vec3{QuadraticBezierDerivative(p0.x, p1.x, p2.x, t),
                QuadraticBezierDerivative(p0.y, p1.y, p2.y, t),
                QuadraticBezierDerivative(p0.z, p1.z, p2.z, t)};
}

// Cubic Bezier B(t) = (1-t)^3 p0 + 3(1-t)^2 t p1 + 3(1-t) t^2 p2 + t^3 p3.
inline constexpr float CubicBezier(float p0, float p1, float p2, float p3, float t) noexcept {
    const float u = 1.0f - t;
    const float u2 = u * u;
    const float t2 = t * t;
    return u2 * u * p0 + 3.0f * u2 * t * p1 + 3.0f * u * t2 * p2 + t2 * t * p3;
}

inline constexpr Vec2 CubicBezier(const Vec2& p0, const Vec2& p1, const Vec2& p2, const Vec2& p3,
                                  float t) noexcept {
    const float u = 1.0f - t;
    const float u2 = u * u;
    const float t2 = t * t;
    return Vec2{u2 * u * p0.x + 3.0f * u2 * t * p1.x + 3.0f * u * t2 * p2.x + t2 * t * p3.x,
                u2 * u * p0.y + 3.0f * u2 * t * p1.y + 3.0f * u * t2 * p2.y + t2 * t * p3.y};
}

inline constexpr Vec3 CubicBezier(const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& p3,
                                  float t) noexcept {
    const float u = 1.0f - t;
    const float u2 = u * u;
    const float t2 = t * t;
    return Vec3{u2 * u * p0.x + 3.0f * u2 * t * p1.x + 3.0f * u * t2 * p2.x + t2 * t * p3.x,
                u2 * u * p0.y + 3.0f * u2 * t * p1.y + 3.0f * u * t2 * p2.y + t2 * t * p3.y,
                u2 * u * p0.z + 3.0f * u2 * t * p1.z + 3.0f * u * t2 * p2.z + t2 * t * p3.z};
}

inline constexpr Vec4 CubicBezier(const Vec4& p0, const Vec4& p1, const Vec4& p2, const Vec4& p3,
                                  float t) noexcept {
    return Vec4{CubicBezier(p0.x, p1.x, p2.x, p3.x, t),
                CubicBezier(p0.y, p1.y, p2.y, p3.y, t),
                CubicBezier(p0.z, p1.z, p2.z, p3.z, t),
                CubicBezier(p0.w, p1.w, p2.w, p3.w, t)};
}

// Cubic Bezier derivative: 3(1-t)^2(p1-p0) + 6(1-t)t(p2-p1) + 3t^2(p3-p2).
inline constexpr float CubicBezierDerivative(float p0, float p1, float p2, float p3,
                                             float t) noexcept {
    const float u = 1.0f - t;
    return 3.0f * u * u * (p1 - p0) + 6.0f * u * t * (p2 - p1) + 3.0f * t * t * (p3 - p2);
}

inline constexpr Vec3 CubicBezierDerivative(const Vec3& p0, const Vec3& p1, const Vec3& p2,
                                            const Vec3& p3, float t) noexcept {
    return Vec3{CubicBezierDerivative(p0.x, p1.x, p2.x, p3.x, t),
                CubicBezierDerivative(p0.y, p1.y, p2.y, p3.y, t),
                CubicBezierDerivative(p0.z, p1.z, p2.z, p3.z, t)};
}

// Analytic critically damped spring: x'' = -w^2 (x - target) - 2 w x', w = 2/smoothTime.
// Closed form with y = x - target:
//   y(t) = (y0 + (v0 + w y0) t) e^{-w t}
//   v(t) = (v0 - w (v0 + w y0) t) e^{-w t}
// Exact for any dt >= 0 and unconditionally stable for variable steps; the
// exponential factor lies in (0, 1]. Very large w*dt underflows e to 0.
// Validity: smoothTime > 0, deltaTime >= 0, finite inputs.
inline float SpringDamp(float current, float target, float& velocity, float smoothTime,
                        float deltaTime) noexcept {
    if (!IsFinite(current) || !IsFinite(target) || !IsFinite(velocity) ||
        !IsFinite(smoothTime) || !IsFinite(deltaTime)) {
        FTL_MA_WARN_AT("FTL-MA-02",
                       "SpringDamp received non-finite input; returning current with zero velocity",
                       "SpringDamp получил не-конечные данные; возвращено current с нулевой скоростью");
        if (!IsFinite(current) && IsFinite(target)) {
            velocity = 0.0f;
            return target;
        }
        velocity = 0.0f;
        return IsFinite(current) ? current : 0.0f;
    }
    if (deltaTime == 0.0f) {
        return current;
    }
    if (deltaTime < 0.0f || smoothTime <= 0.0f) {
        FTL_MA_WARN_AT("FTL-MA-07",
                       "SpringDamp received negative deltaTime or non-positive smoothTime; snapping",
                       "SpringDamp получил отрицательный deltaTime или smoothTime <= 0; мгновенный переход");
        if (smoothTime <= 0.0f && deltaTime >= 0.0f) {
            velocity = 0.0f;
            return target;
        }
        return current;
    }
    const float omega = 2.0f / smoothTime;
    const float decay = core::Exp(-omega * deltaTime);
    const float change = current - target;
    const float temp = (velocity + omega * change) * deltaTime;
    if (decay == 0.0f) {
        velocity = 0.0f;
        return target;
    }
    const float outPosition = target + (change + temp) * decay;
    const float outVelocity = (velocity - omega * temp) * decay;
    if (!IsFinite(outPosition) || !IsFinite(outVelocity)) {
        velocity = 0.0f;
        return target;
    }
    velocity = outVelocity;
    return outPosition;
}

inline Vec2 SpringDamp(const Vec2& current, const Vec2& target, Vec2& velocity, float smoothTime,
                       float deltaTime) noexcept {
    const float vx = velocity.x;
    const float vy = velocity.y;
    float outVx = vx;
    float outVy = vy;
    const float x = SpringDamp(current.x, target.x, outVx, smoothTime, deltaTime);
    const float y = SpringDamp(current.y, target.y, outVy, smoothTime, deltaTime);
    velocity = Vec2{outVx, outVy};
    return Vec2{x, y};
}

inline Vec3 SpringDamp(const Vec3& current, const Vec3& target, Vec3& velocity, float smoothTime,
                       float deltaTime) noexcept {
    float outVx = velocity.x;
    float outVy = velocity.y;
    float outVz = velocity.z;
    const float x = SpringDamp(current.x, target.x, outVx, smoothTime, deltaTime);
    const float y = SpringDamp(current.y, target.y, outVy, smoothTime, deltaTime);
    const float z = SpringDamp(current.z, target.z, outVz, smoothTime, deltaTime);
    velocity = Vec3{outVx, outVy, outVz};
    return Vec3{x, y, z};
}

inline Vec4 SpringDamp(const Vec4& current, const Vec4& target, Vec4& velocity, float smoothTime,
                       float deltaTime) noexcept {
    float outVx = velocity.x;
    float outVy = velocity.y;
    float outVz = velocity.z;
    float outVw = velocity.w;
    const float x = SpringDamp(current.x, target.x, outVx, smoothTime, deltaTime);
    const float y = SpringDamp(current.y, target.y, outVy, smoothTime, deltaTime);
    const float z = SpringDamp(current.z, target.z, outVz, smoothTime, deltaTime);
    const float w = SpringDamp(current.w, target.w, outVw, smoothTime, deltaTime);
    velocity = Vec4{outVx, outVy, outVz, outVw};
    return Vec4{x, y, z, w};
}

} // namespace ftl::ma::interp
