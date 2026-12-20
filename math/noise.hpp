#pragma once

// FTL math noise: deterministic hash-based value, Perlin gradient and Simplex
// noise (2D/3D), fBm and divergence-free curl noise. No global tables or state.
// FTL math шум: детерминированные value, градиентный Перлин и Симплекс
// (2D/3D), fBm и бездивергентный curl-шум. Без глобальных таблиц и состояния.

#include "../types.hpp"
#include "core.hpp"

namespace ftl::ma::noise {

using core::Vec2;
using core::Vec3;

namespace detail {

// 32-bit integer hash mixer (lowbias32 constants, Chris Wellons).
inline constexpr Uint32 HashMix(Uint32 value) noexcept {
    value ^= value >> 16u;
    value *= 0x7feb352du;
    value ^= value >> 15u;
    value *= 0x846ca68bu;
    value ^= value >> 16u;
    return value;
}

inline constexpr Uint32 Hash2(Int32 x, Int32 y, Uint32 seed) noexcept {
    Uint32 h = static_cast<Uint32>(x) * 0x9e3779b1u;
    h ^= static_cast<Uint32>(y) * 0x85ebca6bu;
    h ^= seed * 0xc2b2ae35u;
    return HashMix(h);
}

inline constexpr Uint32 Hash3(Int32 x, Int32 y, Int32 z, Uint32 seed) noexcept {
    Uint32 h = static_cast<Uint32>(x) * 0x9e3779b1u;
    h ^= static_cast<Uint32>(y) * 0x85ebca6bu;
    h ^= static_cast<Uint32>(z) * 0x27d4eb2du;
    h ^= seed * 0xc2b2ae35u;
    return HashMix(h);
}

inline constexpr float HashToUnit(Uint32 hash) noexcept {
    return static_cast<float>(hash >> 8u) * (1.0f / 16777216.0f);
}

inline constexpr float HashToSigned(Uint32 hash) noexcept {
    return HashToUnit(hash) * 2.0f - 1.0f;
}

// Safe floor to int32; inputs are folded into [-2^20, 2^20] by
// FoldCoordinate before reaching this function.
inline int FloorToInt(float value) noexcept {
    if (!(value > -2147483520.0f)) {
        return -2147483520;
    }
    if (!(value < 2147483520.0f)) {
        return 2147483520;
    }
    int truncated = static_cast<int>(value);
    if (static_cast<float>(truncated) > value) {
        --truncated;
    }
    return truncated;
}

// Folds huge finite coordinates periodically into [0, 1024) so the lattice
// index fits Int32 and the fractional part stays in [0, 1]. Values in
// [-2^20, 2^20] pass through unchanged. Non-finite inputs map to 0.
inline float FoldCoordinate(float value) noexcept {
    if (!core::IsFinite(value)) {
        return 0.0f;
    }
    constexpr float kNormalLimit = 1048576.0f;
    if (value >= -kNormalLimit && value <= kNormalLimit) {
        return value;
    }
    const double dx = static_cast<double>(value);
    // |value| >= 2^52 has float spacing >= 2^29, always a multiple of 1024.
    if (dx >= 4503599627370496.0 || dx <= -4503599627370496.0) {
        return 0.0f;
    }
    Int64 truncated = static_cast<Int64>(dx);
    double fraction = dx - static_cast<double>(truncated);
    if (fraction < 0.0) {
        fraction += 1.0;
        --truncated;
    }
    Int64 cell = truncated % 1024;
    if (cell < 0) {
        cell += 1024;
    }
    return static_cast<float>(static_cast<double>(cell) + fraction);
}

inline constexpr float Fade(float t) noexcept {
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

// Eight unit gradients on a 2D ring: diagonals (+-1,+-1)/sqrt(2), axes.
inline constexpr Vec2 Gradient2(Uint32 hash) noexcept {
    switch (hash & 7u) {
        case 0u: return Vec2{core::kSqrtHalf, core::kSqrtHalf};
        case 1u: return Vec2{-core::kSqrtHalf, core::kSqrtHalf};
        case 2u: return Vec2{core::kSqrtHalf, -core::kSqrtHalf};
        case 3u: return Vec2{-core::kSqrtHalf, -core::kSqrtHalf};
        case 4u: return Vec2{1.0f, 0.0f};
        case 5u: return Vec2{-1.0f, 0.0f};
        case 6u: return Vec2{0.0f, 1.0f};
        default: return Vec2{0.0f, -1.0f};
    }
}

// Twelve classic Perlin edge gradients of length sqrt(2):
// (+-1,+-1,0), (+-1,0,+-1), (0,+-1,+-1).
inline constexpr Vec3 Gradient3(Uint32 hash) noexcept {
    switch (hash % 12u) {
        case 0u: return Vec3{1.0f, 1.0f, 0.0f};
        case 1u: return Vec3{-1.0f, 1.0f, 0.0f};
        case 2u: return Vec3{1.0f, -1.0f, 0.0f};
        case 3u: return Vec3{-1.0f, -1.0f, 0.0f};
        case 4u: return Vec3{1.0f, 0.0f, 1.0f};
        case 5u: return Vec3{-1.0f, 0.0f, 1.0f};
        case 6u: return Vec3{1.0f, 0.0f, -1.0f};
        case 7u: return Vec3{-1.0f, 0.0f, -1.0f};
        case 8u: return Vec3{0.0f, 1.0f, 1.0f};
        case 9u: return Vec3{0.0f, -1.0f, 1.0f};
        case 10u: return Vec3{0.0f, 1.0f, -1.0f};
        default: return Vec3{0.0f, -1.0f, -1.0f};
    }
}

inline float Value2DImpl(float xIn, float yIn, Uint32 seed) noexcept {
    const float x = FoldCoordinate(xIn);
    const float y = FoldCoordinate(yIn);
    const int xi = FloorToInt(x);
    const int yi = FloorToInt(y);
    const float fx = x - static_cast<float>(xi);
    const float fy = y - static_cast<float>(yi);
    const float u = Fade(fx);
    const float v = Fade(fy);
    const float v00 = HashToSigned(Hash2(xi, yi, seed));
    const float v10 = HashToSigned(Hash2(xi + 1, yi, seed));
    const float v01 = HashToSigned(Hash2(xi, yi + 1, seed));
    const float v11 = HashToSigned(Hash2(xi + 1, yi + 1, seed));
    const float bottom = v00 + (v10 - v00) * u;
    const float top = v01 + (v11 - v01) * u;
    return bottom + (top - bottom) * v;
}

inline float Value3DImpl(float xIn, float yIn, float zIn, Uint32 seed) noexcept {
    const float x = FoldCoordinate(xIn);
    const float y = FoldCoordinate(yIn);
    const float z = FoldCoordinate(zIn);
    const int xi = FloorToInt(x);
    const int yi = FloorToInt(y);
    const int zi = FloorToInt(z);
    const float fx = x - static_cast<float>(xi);
    const float fy = y - static_cast<float>(yi);
    const float fz = z - static_cast<float>(zi);
    const float u = Fade(fx);
    const float v = Fade(fy);
    const float w = Fade(fz);
    float result = 0.0f;
    for (int corner = 0; corner < 8; ++corner) {
        const int cx = xi + (corner & 1);
        const int cy = yi + ((corner >> 1) & 1);
        const int cz = zi + ((corner >> 2) & 1);
        const float tx = (corner & 1) != 0 ? u : 1.0f - u;
        const float ty = ((corner >> 1) & 1) != 0 ? v : 1.0f - v;
        const float tz = ((corner >> 2) & 1) != 0 ? w : 1.0f - w;
        result += tx * ty * tz * HashToSigned(Hash3(cx, cy, cz, seed));
    }
    return result;
}

inline float Perlin2DImpl(float xIn, float yIn, Uint32 seed) noexcept {
    const float x = FoldCoordinate(xIn);
    const float y = FoldCoordinate(yIn);
    const int xi = FloorToInt(x);
    const int yi = FloorToInt(y);
    const float fx = x - static_cast<float>(xi);
    const float fy = y - static_cast<float>(yi);
    const float u = Fade(fx);
    const float v = Fade(fy);
    const Vec2 g00 = Gradient2(Hash2(xi, yi, seed));
    const Vec2 g10 = Gradient2(Hash2(xi + 1, yi, seed));
    const Vec2 g01 = Gradient2(Hash2(xi, yi + 1, seed));
    const Vec2 g11 = Gradient2(Hash2(xi + 1, yi + 1, seed));
    const float n00 = g00.x * fx + g00.y * fy;
    const float n10 = g10.x * (fx - 1.0f) + g10.y * fy;
    const float n01 = g01.x * fx + g01.y * (fy - 1.0f);
    const float n11 = g11.x * (fx - 1.0f) + g11.y * (fy - 1.0f);
    const float bottom = n00 + (n10 - n00) * u;
    const float top = n01 + (n11 - n01) * u;
    // 1.41421356 compensates the 8-direction ring peak to approx [-1, 1].
    return (bottom + (top - bottom) * v) * 1.41421356f;
}

inline float Perlin3DImpl(float xIn, float yIn, float zIn, Uint32 seed) noexcept {
    const float x = FoldCoordinate(xIn);
    const float y = FoldCoordinate(yIn);
    const float z = FoldCoordinate(zIn);
    const int xi = FloorToInt(x);
    const int yi = FloorToInt(y);
    const int zi = FloorToInt(z);
    const float fx = x - static_cast<float>(xi);
    const float fy = y - static_cast<float>(yi);
    const float fz = z - static_cast<float>(zi);
    const float u = Fade(fx);
    const float v = Fade(fy);
    const float w = Fade(fz);
    float result = 0.0f;
    for (int corner = 0; corner < 8; ++corner) {
        const int cx = xi + (corner & 1);
        const int cy = yi + ((corner >> 1) & 1);
        const int cz = zi + ((corner >> 2) & 1);
        const float dx = fx - static_cast<float>(corner & 1);
        const float dy = fy - static_cast<float>((corner >> 1) & 1);
        const float dz = fz - static_cast<float>((corner >> 2) & 1);
        const float tx = (corner & 1) != 0 ? u : 1.0f - u;
        const float ty = ((corner >> 1) & 1) != 0 ? v : 1.0f - v;
        const float tz = ((corner >> 2) & 1) != 0 ? w : 1.0f - w;
        const Vec3 grad = Gradient3(Hash3(cx, cy, cz, seed));
        result += tx * ty * tz * (grad.x * dx + grad.y * dy + grad.z * dz);
    }
    // Gradients have length sqrt(2); peak magnitude is approx 0.8 (within [-1, 1]).
    return result;
}

inline float SimplexCorner2(Uint32 hash, float x, float y) noexcept {
    const float n = 0.5f - x * x - y * y;
    if (n <= 0.0f) {
        return 0.0f;
    }
    const Vec2 grad = Gradient2(hash);
    const float n2 = n * n;
    return n2 * n2 * (grad.x * x + grad.y * y);
}

// 2D Simplex skew/unskew constants (Gustavson):
// F2 = (sqrt(3) - 1) / 2 = 0.36602540378, G2 = (3 - sqrt(3)) / 6 = 0.2113248654.
// Output scale 99.2 maps the peak to approx [-1, 1] for unit gradients.
inline constexpr float kSimplex2F = 0.3660254037844386f;
inline constexpr float kSimplex2G = 0.21132486540518713f;
inline constexpr float kSimplex2Scale = 99.2f;

inline float Simplex2DImpl(float xIn, float yIn, Uint32 seed) noexcept {
    const float x = FoldCoordinate(xIn);
    const float y = FoldCoordinate(yIn);
    const float skew = (x + y) * kSimplex2F;
    const int i = FloorToInt(x + skew);
    const int j = FloorToInt(y + skew);
    const float unskew = static_cast<float>(i + j) * kSimplex2G;
    const float x0 = x - (static_cast<float>(i) - unskew);
    const float y0 = y - (static_cast<float>(j) - unskew);
    int i1 = 0;
    int j1 = 0;
    if (x0 > y0) {
        i1 = 1;
    } else {
        j1 = 1;
    }
    const float x1 = x0 - static_cast<float>(i1) + kSimplex2G;
    const float y1 = y0 - static_cast<float>(j1) + kSimplex2G;
    const float x2 = x0 - 1.0f + 2.0f * kSimplex2G;
    const float y2 = y0 - 1.0f + 2.0f * kSimplex2G;
    const float n0 = SimplexCorner2(Hash2(i, j, seed), x0, y0);
    const float n1 = SimplexCorner2(Hash2(i + i1, j + j1, seed), x1, y1);
    const float n2 = SimplexCorner2(Hash2(i + 1, j + 1, seed), x2, y2);
    return (n0 + n1 + n2) * kSimplex2Scale;
}

inline float SimplexCorner3(Uint32 hash, float x, float y, float z) noexcept {
    const float n = 0.6f - x * x - y * y - z * z;
    if (n <= 0.0f) {
        return 0.0f;
    }
    const Vec3 grad = Gradient3(hash);
    const float n2 = n * n;
    return n2 * n2 * (grad.x * x + grad.y * y + grad.z * z);
}

// 3D Simplex constants (Gustavson): F3 = 1/3, G3 = 1/6.
// Corner radius is 0.6 and output scale 32 for sqrt(2)-length gradients.
inline constexpr float kSimplex3F = 1.0f / 3.0f;
inline constexpr float kSimplex3G = 1.0f / 6.0f;
inline constexpr float kSimplex3Scale = 32.0f;

inline float Simplex3DImpl(float xIn, float yIn, float zIn, Uint32 seed) noexcept {
    const float x = FoldCoordinate(xIn);
    const float y = FoldCoordinate(yIn);
    const float z = FoldCoordinate(zIn);
    const float skew = (x + y + z) * kSimplex3F;
    const int i = FloorToInt(x + skew);
    const int j = FloorToInt(y + skew);
    const int k = FloorToInt(z + skew);
    const float unskew = static_cast<float>(i + j + k) * kSimplex3G;
    const float x0 = x - (static_cast<float>(i) - unskew);
    const float y0 = y - (static_cast<float>(j) - unskew);
    const float z0 = z - (static_cast<float>(k) - unskew);
    int i1 = 0;
    int j1 = 0;
    int k1 = 0;
    int i2 = 0;
    int j2 = 0;
    int k2 = 0;
    if (x0 >= y0) {
        if (y0 >= z0) {
            i1 = 1; i2 = 1; j2 = 1;
        } else if (x0 >= z0) {
            i1 = 1; i2 = 1; k2 = 1;
        } else {
            k1 = 1; i2 = 1; k2 = 1;
        }
    } else {
        if (y0 < z0) {
            k1 = 1; j2 = 1; k2 = 1;
        } else if (x0 < z0) {
            j1 = 1; j2 = 1; k2 = 1;
        } else {
            j1 = 1; i2 = 1; j2 = 1;
        }
    }
    const float x1 = x0 - static_cast<float>(i1) + kSimplex3G;
    const float y1 = y0 - static_cast<float>(j1) + kSimplex3G;
    const float z1 = z0 - static_cast<float>(k1) + kSimplex3G;
    const float x2 = x0 - static_cast<float>(i2) + 2.0f * kSimplex3G;
    const float y2 = y0 - static_cast<float>(j2) + 2.0f * kSimplex3G;
    const float z2 = z0 - static_cast<float>(k2) + 2.0f * kSimplex3G;
    const float x3 = x0 - 0.5f;
    const float y3 = y0 - 0.5f;
    const float z3 = z0 - 0.5f;
    const float n0 = SimplexCorner3(Hash3(i, j, k, seed), x0, y0, z0);
    const float n1 = SimplexCorner3(Hash3(i + i1, j + j1, k + k1, seed), x1, y1, z1);
    const float n2 = SimplexCorner3(Hash3(i + i2, j + j2, k + k2, seed), x2, y2, z2);
    const float n3 = SimplexCorner3(Hash3(i + 1, j + 1, k + 1, seed), x3, y3, z3);
    return (n0 + n1 + n2 + n3) * kSimplex3Scale;
}

inline bool ValidateOctaves(int octaves) noexcept {
    if (octaves <= 0) {
        FTL_MA_WARN_AT("FTL-MA-12",
                       "fBm received non-positive octave count; returning 0",
                       "fBm получил неположительное число октав; возвращён 0");
        return false;
    }
    if (octaves > 32) {
        FTL_MA_WARN_AT("FTL-MA-12",
                       "fBm octave count exceeds 32; clamped to 32",
                       "Число октав fBm больше 32; ограничено до 32");
    }
    return true;
}

inline float Fbm2DImpl(float x, float y, int octaves, float lacunarity, float gain,
                       Uint32 seed) noexcept {
    float sum = 0.0f;
    float amplitude = 1.0f;
    float frequency = 1.0f;
    for (int octave = 0; octave < octaves; ++octave) {
        const Uint32 octaveSeed = seed + static_cast<Uint32>(octave) * 0x9e3779b9u;
        sum += amplitude * Perlin2DImpl(x * frequency, y * frequency, octaveSeed);
        amplitude *= gain;
        frequency *= lacunarity;
    }
    return sum;
}

inline float Fbm3DImpl(float x, float y, float z, int octaves, float lacunarity, float gain,
                       Uint32 seed) noexcept {
    float sum = 0.0f;
    float amplitude = 1.0f;
    float frequency = 1.0f;
    for (int octave = 0; octave < octaves; ++octave) {
        const Uint32 octaveSeed = seed + static_cast<Uint32>(octave) * 0x9e3779b9u;
        sum += amplitude * Perlin3DImpl(x * frequency, y * frequency, z * frequency, octaveSeed);
        amplitude *= gain;
        frequency *= lacunarity;
    }
    return sum;
}

} // namespace detail

inline float Value2D(float x, float y, Uint32 seed = 0u) noexcept {
    if (!core::IsFinite(x) || !core::IsFinite(y)) {
        FTL_MA_WARN_AT("FTL-MA-02", "Value2D received non-finite coordinates; returning 0",
                       "Value2D получил не-конечные координаты; возвращён 0");
        return 0.0f;
    }
    return detail::Value2DImpl(x, y, seed);
}

inline float Value3D(float x, float y, float z, Uint32 seed = 0u) noexcept {
    if (!core::IsFinite(x) || !core::IsFinite(y) || !core::IsFinite(z)) {
        FTL_MA_WARN_AT("FTL-MA-02", "Value3D received non-finite coordinates; returning 0",
                       "Value3D получил не-конечные координаты; возвращён 0");
        return 0.0f;
    }
    return detail::Value3DImpl(x, y, z, seed);
}

inline float Perlin2D(float x, float y, Uint32 seed = 0u) noexcept {
    if (!core::IsFinite(x) || !core::IsFinite(y)) {
        FTL_MA_WARN_AT("FTL-MA-02", "Perlin2D received non-finite coordinates; returning 0",
                       "Perlin2D получил не-конечные координаты; возвращён 0");
        return 0.0f;
    }
    return detail::Perlin2DImpl(x, y, seed);
}

inline float Perlin3D(float x, float y, float z, Uint32 seed = 0u) noexcept {
    if (!core::IsFinite(x) || !core::IsFinite(y) || !core::IsFinite(z)) {
        FTL_MA_WARN_AT("FTL-MA-02", "Perlin3D received non-finite coordinates; returning 0",
                       "Perlin3D получил не-конечные координаты; возвращён 0");
        return 0.0f;
    }
    return detail::Perlin3DImpl(x, y, z, seed);
}

inline float Simplex2D(float x, float y, Uint32 seed = 0u) noexcept {
    if (!core::IsFinite(x) || !core::IsFinite(y)) {
        FTL_MA_WARN_AT("FTL-MA-02", "Simplex2D received non-finite coordinates; returning 0",
                       "Simplex2D получил не-конечные координаты; возвращён 0");
        return 0.0f;
    }
    return detail::Simplex2DImpl(x, y, seed);
}

inline float Simplex3D(float x, float y, float z, Uint32 seed = 0u) noexcept {
    if (!core::IsFinite(x) || !core::IsFinite(y) || !core::IsFinite(z)) {
        FTL_MA_WARN_AT("FTL-MA-02", "Simplex3D received non-finite coordinates; returning 0",
                       "Simplex3D получил не-конечные координаты; возвращён 0");
        return 0.0f;
    }
    return detail::Simplex3DImpl(x, y, z, seed);
}

// fBm over Perlin noise: sum of octaves with amplitude *= gain and
// frequency *= lacunarity; seed is shifted per octave. Returns the raw sum
// (bounds ~ (1 - gain^octaves) / (1 - gain) for gain < 1).
inline float Fbm2D(float x, float y, int octaves, float lacunarity = 2.0f,
                   float gain = 0.5f, Uint32 seed = 0u) noexcept {
    if (!core::IsFinite(x) || !core::IsFinite(y) || !core::IsFinite(lacunarity) ||
        !core::IsFinite(gain)) {
        FTL_MA_WARN_AT("FTL-MA-02", "Fbm2D received non-finite input; returning 0",
                       "Fbm2D получил не-конечные данные; возвращён 0");
        return 0.0f;
    }
    if (!detail::ValidateOctaves(octaves)) {
        return 0.0f;
    }
    const int count = octaves > 32 ? 32 : octaves;
    return detail::Fbm2DImpl(x, y, count, lacunarity, gain, seed);
}

inline float Fbm3D(float x, float y, float z, int octaves, float lacunarity = 2.0f,
                   float gain = 0.5f, Uint32 seed = 0u) noexcept {
    if (!core::IsFinite(x) || !core::IsFinite(y) || !core::IsFinite(z) ||
        !core::IsFinite(lacunarity) || !core::IsFinite(gain)) {
        FTL_MA_WARN_AT("FTL-MA-02", "Fbm3D received non-finite input; returning 0",
                       "Fbm3D получил не-конечные данные; возвращён 0");
        return 0.0f;
    }
    if (!detail::ValidateOctaves(octaves)) {
        return 0.0f;
    }
    const int count = octaves > 32 ? 32 : octaves;
    return detail::Fbm3DImpl(x, y, z, count, lacunarity, gain, seed);
}

// Normalized fBm: divides by sum of amplitudes, range approx [-1, 1].
inline float Fbm2DNormalized(float x, float y, int octaves, float lacunarity = 2.0f,
                             float gain = 0.5f, Uint32 seed = 0u) noexcept {
    if (!core::IsFinite(x) || !core::IsFinite(y) || !core::IsFinite(lacunarity) ||
        !core::IsFinite(gain)) {
        FTL_MA_WARN_AT("FTL-MA-02", "Fbm2DNormalized received non-finite input; returning 0",
                       "Fbm2DNormalized получил не-конечные данные; возвращён 0");
        return 0.0f;
    }
    if (!detail::ValidateOctaves(octaves)) {
        return 0.0f;
    }
    const int count = octaves > 32 ? 32 : octaves;
    float amplitude = 1.0f;
    float normalize = 0.0f;
    for (int octave = 0; octave < count; ++octave) {
        normalize += core::Abs(amplitude);
        amplitude *= gain;
    }
    if (!(normalize > 1e-20f)) {
        return 0.0f;
    }
    return detail::Fbm2DImpl(x, y, count, lacunarity, gain, seed) / normalize;
}

inline float Fbm3DNormalized(float x, float y, float z, int octaves, float lacunarity = 2.0f,
                             float gain = 0.5f, Uint32 seed = 0u) noexcept {
    if (!core::IsFinite(x) || !core::IsFinite(y) || !core::IsFinite(z) ||
        !core::IsFinite(lacunarity) || !core::IsFinite(gain)) {
        FTL_MA_WARN_AT("FTL-MA-02", "Fbm3DNormalized received non-finite input; returning 0",
                       "Fbm3DNormalized получил не-конечные данные; возвращён 0");
        return 0.0f;
    }
    if (!detail::ValidateOctaves(octaves)) {
        return 0.0f;
    }
    const int count = octaves > 32 ? 32 : octaves;
    float amplitude = 1.0f;
    float normalize = 0.0f;
    for (int octave = 0; octave < count; ++octave) {
        normalize += core::Abs(amplitude);
        amplitude *= gain;
    }
    if (!(normalize > 1e-20f)) {
        return 0.0f;
    }
    return detail::Fbm3DImpl(x, y, z, count, lacunarity, gain, seed) / normalize;
}

// 2D curl noise from scalar potential psi = Perlin2D(x, y, seed):
//   v = (d psi / dy, -d psi / dx)
// Central finite differences make div v = psi_xy - psi_yx ~= 0.
inline Vec2 Curl2D(float x, float y, float epsilon = 1e-3f, Uint32 seed = 0u) noexcept {
    if (!core::IsFinite(x) || !core::IsFinite(y) || !core::IsFinite(epsilon) || epsilon <= 0.0f) {
        FTL_MA_WARN_AT("FTL-MA-07",
                       "Curl2D received non-finite input or non-positive epsilon; returning zero",
                       "Curl2D получил не-конечные данные или epsilon <= 0; возвращён ноль");
        return Vec2{};
    }
    const float invTwoEps = 0.5f / epsilon;
    const float dpsiDy =
        (detail::Perlin2DImpl(x, y + epsilon, seed) -
         detail::Perlin2DImpl(x, y - epsilon, seed)) * invTwoEps;
    const float dpsiDx =
        (detail::Perlin2DImpl(x + epsilon, y, seed) -
         detail::Perlin2DImpl(x - epsilon, y, seed)) * invTwoEps;
    return Vec2{dpsiDy, -dpsiDx};
}

// 3D curl noise from vector potential (psi_x, psi_y, psi_z), each component a
// Perlin3D field with an independent seed offset. Curl computed by central
// finite differences; div curl(P) ~= 0.
inline Vec3 Curl3D(float x, float y, float z, float epsilon = 1e-3f, Uint32 seed = 0u) noexcept {
    if (!core::IsFinite(x) || !core::IsFinite(y) || !core::IsFinite(z) ||
        !core::IsFinite(epsilon) || epsilon <= 0.0f) {
        FTL_MA_WARN_AT("FTL-MA-07",
                       "Curl3D received non-finite input or non-positive epsilon; returning zero",
                       "Curl3D получил не-конечные данные или epsilon <= 0; возвращён ноль");
        return Vec3{};
    }
    const float invTwoEps = 0.5f / epsilon;
    const Uint32 seedX = seed + 0x68bc21ebu;
    const Uint32 seedY = seed + 0x02e5be93u;
    const Uint32 seedZ = seed + 0x967a889bu;
    const float dPsiZdy =
        (detail::Perlin3DImpl(x, y + epsilon, z, seedZ) -
         detail::Perlin3DImpl(x, y - epsilon, z, seedZ)) * invTwoEps;
    const float dPsiYdz =
        (detail::Perlin3DImpl(x, y, z + epsilon, seedY) -
         detail::Perlin3DImpl(x, y, z - epsilon, seedY)) * invTwoEps;
    const float dPsiXdz =
        (detail::Perlin3DImpl(x, y, z + epsilon, seedX) -
         detail::Perlin3DImpl(x, y, z - epsilon, seedX)) * invTwoEps;
    const float dPsiZdx =
        (detail::Perlin3DImpl(x + epsilon, y, z, seedZ) -
         detail::Perlin3DImpl(x - epsilon, y, z, seedZ)) * invTwoEps;
    const float dPsiYdx =
        (detail::Perlin3DImpl(x + epsilon, y, z, seedY) -
         detail::Perlin3DImpl(x - epsilon, y, z, seedY)) * invTwoEps;
    const float dPsiXdy =
        (detail::Perlin3DImpl(x, y + epsilon, z, seedX) -
         detail::Perlin3DImpl(x, y - epsilon, z, seedX)) * invTwoEps;
    return Vec3{dPsiZdy - dPsiYdz, dPsiXdz - dPsiZdx, dPsiYdx - dPsiXdy};
}

// Batch (SoA) entry points: arrays of coordinates and outputs. Count may be 0.
inline void Perlin2DBatch(const float* x, const float* y, float* out, Size count,
                          Uint32 seed = 0u) noexcept {
    if ((x == nullptr || y == nullptr || out == nullptr) && count != 0u) {
        FTL_MA_WARN_AT("FTL-MA-10",
                       "Perlin2DBatch received null pointer with non-zero count",
                       "Perlin2DBatch получил нулевой указатель при ненулевом count");
        return;
    }
    for (Size i = 0; i < count; ++i) {
        out[i] = Perlin2D(x[i], y[i], seed);
    }
}

inline void Perlin3DBatch(const float* x, const float* y, const float* z, float* out, Size count,
                          Uint32 seed = 0u) noexcept {
    if ((x == nullptr || y == nullptr || z == nullptr || out == nullptr) && count != 0u) {
        FTL_MA_WARN_AT("FTL-MA-10",
                       "Perlin3DBatch received null pointer with non-zero count",
                       "Perlin3DBatch получил нулевой указатель при ненулевом count");
        return;
    }
    for (Size i = 0; i < count; ++i) {
        out[i] = Perlin3D(x[i], y[i], z[i], seed);
    }
}

inline void Fbm2DBatch(const float* x, const float* y, float* out, Size count, int octaves,
                       float lacunarity = 2.0f, float gain = 0.5f, Uint32 seed = 0u) noexcept {
    if ((x == nullptr || y == nullptr || out == nullptr) && count != 0u) {
        FTL_MA_WARN_AT("FTL-MA-10",
                       "Fbm2DBatch received null pointer with non-zero count",
                       "Fbm2DBatch получил нулевой указатель при ненулевом count");
        return;
    }
    for (Size i = 0; i < count; ++i) {
        out[i] = Fbm2D(x[i], y[i], octaves, lacunarity, gain, seed);
    }
}

inline void Fbm3DBatch(const float* x, const float* y, const float* z, float* out, Size count,
                       int octaves, float lacunarity = 2.0f, float gain = 0.5f,
                       Uint32 seed = 0u) noexcept {
    if ((x == nullptr || y == nullptr || z == nullptr || out == nullptr) && count != 0u) {
        FTL_MA_WARN_AT("FTL-MA-10",
                       "Fbm3DBatch received null pointer with non-zero count",
                       "Fbm3DBatch получил нулевой указатель при ненулевом count");
        return;
    }
    for (Size i = 0; i < count; ++i) {
        out[i] = Fbm3D(x[i], y[i], z[i], octaves, lacunarity, gain, seed);
    }
}

inline void Curl2DBatch(const float* x, const float* y, Vec2* out, Size count,
                        float epsilon = 1e-3f, Uint32 seed = 0u) noexcept {
    if ((x == nullptr || y == nullptr || out == nullptr) && count != 0u) {
        FTL_MA_WARN_AT("FTL-MA-10",
                       "Curl2DBatch received null pointer with non-zero count",
                       "Curl2DBatch получил нулевой указатель при ненулевом count");
        return;
    }
    for (Size i = 0; i < count; ++i) {
        out[i] = Curl2D(x[i], y[i], epsilon, seed);
    }
}

inline void Curl3DBatch(const float* x, const float* y, const float* z, Vec3* out, Size count,
                        float epsilon = 1e-3f, Uint32 seed = 0u) noexcept {
    if ((x == nullptr || y == nullptr || z == nullptr || out == nullptr) && count != 0u) {
        FTL_MA_WARN_AT("FTL-MA-10",
                       "Curl3DBatch received null pointer with non-zero count",
                       "Curl3DBatch получил нулевой указатель при ненулевом count");
        return;
    }
    for (Size i = 0; i < count; ++i) {
        out[i] = Curl3D(x[i], y[i], z[i], epsilon, seed);
    }
}

} // namespace ftl::ma::noise
