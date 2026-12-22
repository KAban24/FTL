#pragma once

// Freestanding integer, bit-manipulation, fixed-point, and IEEE-754 math for
// OSDev / bare-metal kernels. Zero libm, zero CRT, zero heap dependencies.

#include "../types.hpp"
#include "config.hpp"

namespace ftl::osdev::math {

// Fundamental constants (double precision).
inline constexpr double kPi = 3.14159265358979323846;
inline constexpr double kTwoPi = 6.28318530717958647692;
inline constexpr double kHalfPi = 1.57079632679489661923;
inline constexpr double kE = 2.71828182845904523536;
inline constexpr double kLn2 = 0.69314718055994530942;
inline constexpr double kSqrt2 = 1.41421356237309504880;

// Basic generic helpers.
template <typename T>
constexpr T absVal(T x) noexcept {
    return x < static_cast<T>(0) ? static_cast<T>(-x) : x;
}

template <typename T>
constexpr T minVal(T a, T b) noexcept {
    return a < b ? a : b;
}

template <typename T>
constexpr T maxVal(T a, T b) noexcept {
    return a > b ? a : b;
}

template <typename T>
constexpr T clampVal(T x, T lo, T hi) noexcept {
    return x < lo ? lo : (x > hi ? hi : x);
}

template <typename T>
constexpr int sign(T x) noexcept {
    return (x > static_cast<T>(0)) - (x < static_cast<T>(0));
}

constexpr Uint64 gcd(Uint64 a, Uint64 b) noexcept {
    while (b != 0) {
        const Uint64 t = a % b;
        a = b;
        b = t;
    }
    return a;
}

constexpr Uint64 lcm(Uint64 a, Uint64 b) noexcept {
    if (a == 0 || b == 0) {
        return 0;
    }
    return (a / gcd(a, b)) * b;
}

constexpr Uint64 divRoundUp(Uint64 value, Uint64 divisor) noexcept {
    if (divisor == 0) {
        return 0;
    }
    return (value / divisor) + ((value % divisor) != 0 ? 1ULL : 0ULL);
}

// Overflow-checked arithmetic.
constexpr bool addOverflow(Uint64 a, Uint64 b, Uint64& out) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_add_overflow(a, b, &out);
#else
    out = a + b;
    return out < a;
#endif
}

constexpr bool subOverflow(Uint64 a, Uint64 b, Uint64& out) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_sub_overflow(a, b, &out);
#else
    out = a - b;
    return a < b;
#endif
}

constexpr bool mulOverflow(Uint64 a, Uint64 b, Uint64& out) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_mul_overflow(a, b, &out);
#else
    out = a * b;
    return b != 0 && (out / b) != a;
#endif
}

#if defined(__SIZEOF_INT128__)
__extension__ using i128_t = __int128;
__extension__ using u128_t = unsigned __int128;
#endif

// 128-bit high multiply (used for fixed-point, timers, and unbiased RNG).
inline Uint64 mulHighU64(Uint64 a, Uint64 b) noexcept {
#if defined(__SIZEOF_INT128__)
    return static_cast<Uint64>(
        (static_cast<u128_t>(a) * static_cast<u128_t>(b)) >> 64u);
#else
    const Uint64 aLo = a & 0xFFFFFFFFULL;
    const Uint64 aHi = a >> 32u;
    const Uint64 bLo = b & 0xFFFFFFFFULL;
    const Uint64 bHi = b >> 32u;
    const Uint64 p0 = aLo * bLo;
    const Uint64 p1 = aLo * bHi;
    const Uint64 p2 = aHi * bLo;
    const Uint64 p3 = aHi * bHi;
    const Uint64 carry = ((p0 >> 32u) + (p1 & 0xFFFFFFFFULL) + (p2 & 0xFFFFFFFFULL)) >> 32u;
    return p3 + (p1 >> 32u) + (p2 >> 32u) + carry;
#endif
}

inline Uint64 mulDivU64(Uint64 a, Uint64 b, Uint64 d) noexcept {
    if (d == 0) {
        return 0;
    }
#if defined(__SIZEOF_INT128__)
    return static_cast<Uint64>(
        (static_cast<u128_t>(a) * static_cast<u128_t>(b)) /
        static_cast<u128_t>(d));
#else
    // Fallback without __int128: binary long division isn't needed for normal ratios.
    const Uint64 q = a / d;
    const Uint64 r = a % d;
    return q * b + (r * b) / d;
#endif
}

// Bit manipulation.
constexpr Uint32 rotl32(Uint32 x, unsigned k) noexcept {
    const unsigned s = k & 31u;
    return s == 0 ? x : ((x << s) | (x >> (32u - s)));
}

constexpr Uint32 rotr32(Uint32 x, unsigned k) noexcept {
    const unsigned s = k & 31u;
    return s == 0 ? x : ((x >> s) | (x << (32u - s)));
}

constexpr Uint64 rotl64(Uint64 x, unsigned k) noexcept {
    const unsigned s = k & 63u;
    return s == 0 ? x : ((x << s) | (x >> (64u - s)));
}

constexpr Uint64 rotr64(Uint64 x, unsigned k) noexcept {
    const unsigned s = k & 63u;
    return s == 0 ? x : ((x >> s) | (x << (64u - s)));
}

constexpr unsigned popcount64(Uint64 x) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    return static_cast<unsigned>(__builtin_popcountll(x));
#else
    unsigned c = 0;
    while (x != 0) {
        x &= (x - 1u);
        ++c;
    }
    return c;
#endif
}

constexpr unsigned clz64(Uint64 x) noexcept {
    if (x == 0) {
        return 64u;
    }
#if defined(__GNUC__) || defined(__clang__)
    return static_cast<unsigned>(__builtin_clzll(x));
#else
    unsigned n = 0;
    while ((x & (1ULL << 63u)) == 0) {
        x <<= 1u;
        ++n;
    }
    return n;
#endif
}

constexpr unsigned ctz64(Uint64 x) noexcept {
    if (x == 0) {
        return 64u;
    }
#if defined(__GNUC__) || defined(__clang__)
    return static_cast<unsigned>(__builtin_ctzll(x));
#else
    unsigned n = 0;
    while ((x & 1ULL) == 0) {
        x >>= 1u;
        ++n;
    }
    return n;
#endif
}

constexpr unsigned log2Floor(Uint64 x) noexcept {
    return x == 0 ? 0u : (63u - clz64(x));
}

constexpr unsigned log2Ceil(Uint64 x) noexcept {
    if (x <= 1u) {
        return 0u;
    }
    return 64u - clz64(x - 1u);
}

constexpr bool isPow2(Uint64 x) noexcept {
    return x != 0 && (x & (x - 1u)) == 0;
}

constexpr Uint64 nextPow2(Uint64 x) noexcept {
    if (x <= 1u) {
        return 1u;
    }
    const unsigned shift = 64u - clz64(x - 1u);
    return shift >= 64u ? 0ULL : (1ULL << shift);
}

constexpr Uint64 prevPow2(Uint64 x) noexcept {
    return x == 0 ? 0ULL : (1ULL << log2Floor(x));
}

// Fixed-point math (safe even with -mno-sse / -msoft-float in ring 0!).
template <unsigned FracBits>
struct fixedQ {
    static_assert(FracBits > 0 && FracBits < 62, "FracBits out of range");
    Int64 raw = 0;

    static constexpr Int64 kScale = static_cast<Int64>(1) << FracBits;

    constexpr fixedQ() noexcept = default;
    constexpr explicit fixedQ(Int64 rawVal, bool /*tag*/) noexcept : raw(rawVal) {}
    static constexpr fixedQ fromRaw(Int64 r) noexcept { return fixedQ(r, true); }
    static constexpr fixedQ fromInt(Int64 v) noexcept { return fixedQ(v * kScale, true); }
    constexpr Int64 toInt() const noexcept { return raw >> FracBits; }

    constexpr fixedQ operator+(fixedQ o) const noexcept { return fromRaw(raw + o.raw); }
    constexpr fixedQ operator-(fixedQ o) const noexcept { return fromRaw(raw - o.raw); }
    constexpr fixedQ operator-() const noexcept { return fromRaw(-raw); }
    fixedQ operator*(fixedQ o) const noexcept {
#if defined(__SIZEOF_INT128__)
        return fromRaw(static_cast<Int64>(
            (static_cast<i128_t>(raw) * static_cast<i128_t>(o.raw)) >> FracBits));
#else
        return fromRaw((raw / kScale) * o.raw);
#endif
    }
    fixedQ operator/(fixedQ o) const noexcept {
        if (o.raw == 0) {
            return fromRaw(0);
        }
#if defined(__SIZEOF_INT128__)
        return fromRaw(static_cast<Int64>(
            (static_cast<i128_t>(raw) << FracBits) / static_cast<i128_t>(o.raw)));
#else
        return fromRaw((raw * kScale) / o.raw);
#endif
    }
    constexpr bool operator==(fixedQ o) const noexcept { return raw == o.raw; }
    constexpr bool operator!=(fixedQ o) const noexcept { return raw != o.raw; }
    constexpr bool operator<(fixedQ o) const noexcept { return raw < o.raw; }
    constexpr bool operator>(fixedQ o) const noexcept { return raw > o.raw; }
    constexpr bool operator<=(fixedQ o) const noexcept { return raw <= o.raw; }
    constexpr bool operator>=(fixedQ o) const noexcept { return raw >= o.raw; }
};

using q16_16 = fixedQ<16>;
using q32_32 = fixedQ<32>;

// Freestanding IEEE-754 double math (no <cmath> / libm required).
constexpr Uint64 doubleBits(double x) noexcept {
    return __builtin_bit_cast(Uint64, x);
}

constexpr double bitsToDouble(Uint64 b) noexcept {
    return __builtin_bit_cast(double, b);
}

constexpr bool isNan(double x) noexcept { return x != x; }

constexpr bool isInf(double x) noexcept {
    return (doubleBits(x) & 0x7FFFFFFFFFFFFFFFULL) == 0x7FF0000000000000ULL;
}

constexpr bool isFinite(double x) noexcept {
    return (doubleBits(x) & 0x7FF0000000000000ULL) != 0x7FF0000000000000ULL;
}

constexpr double fabs(double x) noexcept {
    return bitsToDouble(doubleBits(x) & 0x7FFFFFFFFFFFFFFFULL);
}

inline double trunc(double x) noexcept {
    if (!isFinite(x) || fabs(x) >= 4503599627370496.0) {
        return x;
    }
    return static_cast<double>(static_cast<Int64>(x));
}

inline double floor(double x) noexcept {
    const double t = trunc(x);
    return (x < t) ? (t - 1.0) : t;
}

inline double ceil(double x) noexcept {
    const double t = trunc(x);
    return (x > t) ? (t + 1.0) : t;
}

inline double round(double x) noexcept {
    return x >= 0.0 ? floor(x + 0.5) : ceil(x - 0.5);
}

inline double fmod(double x, double y) noexcept {
    if (y == 0.0 || !isFinite(x)) {
        return bitsToDouble(0x7FF8000000000000ULL); // NaN
    }
    return x - trunc(x / y) * y;
}

inline double sqrt(double x) noexcept {
    if (x < 0.0) {
        return bitsToDouble(0x7FF8000000000000ULL);
    }
    if (x == 0.0 || !isFinite(x)) {
        return x;
    }
    // Fast initial guess via IEEE-754 exponent halving + Newton-Raphson.
    const Uint64 bx = doubleBits(x);
    double g = bitsToDouble((bx >> 1u) + 0x1FF8000000000000ULL);
    for (int i = 0; i < 6; ++i) {
        g = 0.5 * (g + x / g);
    }
    return g;
}

inline double sin(double x) noexcept {
    if (!isFinite(x)) {
        return bitsToDouble(0x7FF8000000000000ULL);
    }
    x = fmod(x, kTwoPi);
    if (x > kPi) {
        x -= kTwoPi;
    } else if (x < -kPi) {
        x += kTwoPi;
    }
    // Reduce to [-pi/2, pi/2]
    if (x > kHalfPi) {
        x = kPi - x;
    } else if (x < -kHalfPi) {
        x = -kPi - x;
    }
    const double x2 = x * x;
    double term = x;
    double sum = x;
    for (int n = 1; n <= 9; ++n) {
        term *= -x2 / static_cast<double>((2 * n) * (2 * n + 1));
        sum += term;
    }
    return sum;
}

inline double cos(double x) noexcept { return sin(x + kHalfPi); }

inline double tan(double x) noexcept {
    const double c = cos(x);
    return fabs(c) < 1e-15 ? bitsToDouble(0x7FF8000000000000ULL) : (sin(x) / c);
}

inline double atan(double x) noexcept {
    if (isNan(x)) {
        return x;
    }
    bool neg = false;
    bool inv = false;
    bool shift = false;
    if (x < 0.0) {
        neg = true;
        x = -x;
    }
    if (x > 1.0) {
        inv = true;
        x = 1.0 / x;
    }
    // Reduce to [0, tan(pi/12)] (~0.267949) for rapid convergence (< 1e-14 error).
    constexpr double kTanPi12 = 0.26794919243112270647;
    constexpr double kSqrt3 = 1.73205080756887729353;
    constexpr double kPi6 = 0.52359877559829887308;
    if (x > kTanPi12) {
        shift = true;
        x = (kSqrt3 * x - 1.0) / (kSqrt3 + x);
    }
    const double x2 = x * x;
    double term = x;
    double sum = x;
    for (int n = 1; n <= 12; ++n) {
        term *= -x2;
        sum += term / static_cast<double>(2 * n + 1);
    }
    if (shift) {
        sum += kPi6;
    }
    if (inv) {
        sum = kHalfPi - sum;
    }
    return neg ? -sum : sum;
}

inline double atan2(double y, double x) noexcept {
    if (x > 0.0) {
        return atan(y / x);
    }
    if (x < 0.0) {
        return y >= 0.0 ? (atan(y / x) + kPi) : (atan(y / x) - kPi);
    }
    if (y > 0.0) {
        return kHalfPi;
    }
    if (y < 0.0) {
        return -kHalfPi;
    }
    return 0.0;
}

inline double exp(double x) noexcept {
    if (isNan(x)) {
        return x;
    }
    if (x > 709.7) {
        return bitsToDouble(0x7FF0000000000000ULL);
    }
    if (x < -745.0) {
        return 0.0;
    }
    // Range reduction: exp(x) = 2^k * exp(r), |r| <= ln(2)/2
    const Int64 k = static_cast<Int64>(round(x / kLn2));
    const double r = x - static_cast<double>(k) * kLn2;
    double term = 1.0;
    double sum = 1.0;
    for (int n = 1; n <= 14; ++n) {
        term *= r / static_cast<double>(n);
        sum += term;
    }
    // Multiply by 2^k safely via exponent bits when in normal range.
    if (k >= -1022 && k <= 1023) {
        const Uint64 pow2kBits = static_cast<Uint64>(k + 1023) << 52u;
        return sum * bitsToDouble(pow2kBits);
    }
    double scale = 1.0;
    const Int64 steps = k < 0 ? -k : k;
    for (Int64 i = 0; i < steps; ++i) {
        scale *= (k < 0) ? 0.5 : 2.0;
    }
    return sum * scale;
}

inline double log(double x) noexcept {
    if (x < 0.0 || isNan(x)) {
        return bitsToDouble(0x7FF8000000000000ULL);
    }
    if (x == 0.0) {
        return bitsToDouble(0xFFF0000000000000ULL); // -Inf
    }
    if (isInf(x)) {
        return x;
    }
    // Extract binary exponent so m in [1, 2) (handles subnormals accurately).
    Uint64 bits = doubleBits(x);
    Int64 exp2 = static_cast<Int64>((bits >> 52u) & 0x7FFULL) - 1023;
    if (exp2 == -1023) {
        // Subnormal: normalize by shifting mantissa left until implicit bit appears.
        Uint64 mant = bits & 0x000FFFFFFFFFFFFFULL;
        while ((mant & (1ULL << 52u)) == 0) {
            mant <<= 1u;
            --exp2;
        }
        exp2 += 1; // Exponent bias for subnormals is -1022, not -1023.
        bits = (mant & 0x000FFFFFFFFFFFFFULL) | (1023ULL << 52u);
    } else {
        bits = (bits & 0x000FFFFFFFFFFFFFULL) | (1023ULL << 52u);
    }
    const double m = bitsToDouble(bits);
    const double t = (m - 1.0) / (m + 1.0);
    const double t2 = t * t;
    double term = t;
    double sum = t;
    for (int n = 1; n <= 14; ++n) {
        term *= t2;
        sum += term / static_cast<double>(2 * n + 1);
    }
    return 2.0 * sum + static_cast<double>(exp2) * kLn2;
}

} // namespace ftl::osdev::math
