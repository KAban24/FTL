#pragma once

// FTL math core: scalar float vectors, matrices, quaternions, dual quaternions,
// scalar approximations and AoS/SoA batch storage.
// FTL math core: скалярные float-векторы, матрицы, кватернионы, дуальные
// кватернионы, скалярные приближения и AoS/SoA batch-хранилища.
//
// Matrix convention / соглашения матриц:
//   - Column-major storage c[col], column vectors, v' = M * v.
//   - Composition (A * B) * v applies B first, then A.
//   - Affine translation is column 3, row 0..2; bottom row is (0, 0, 0, 1).
//   - m(row, col) == c[col][row].
//   - Right-handed cameras look down -Z. Reverse-Z projections map near to
//     NDC z = 1 and far (or infinity) to NDC z = 0; clip condition is
//     -w <= x,y <= w and 0 <= z <= w.
//   - Матрицы хранятся по столбцам, векторы-столбцы, v' = M * v.
//     Композиция A * B применяет сначала B. Камеры правые, смотрят вдоль -Z.
//     Reverse-Z: near -> NDC z = 1, far -> 0; clip: 0 <= z <= w.

#include "../types.hpp"

namespace ftl::ma {

namespace detail {

// Math diagnostics follow the build mode: compiled in for Debug builds, off by
// default in Release. Define FTL_MA_DISABLE_DIAGNOSTICS to opt out of Debug
// diagnostics, or FTL_MA_DIAGNOSTICS_ALWAYS to keep them in Release builds.
// Диагностика математики включена в Debug и выключена в Release по умолчанию.
#if !defined(FTL_MA_DISABLE_DIAGNOSTICS) && \
    (!defined(NDEBUG) || defined(FTL_MA_DIAGNOSTICS_ALWAYS))
inline constexpr bool kDiagEnabled = true;
#else
inline constexpr bool kDiagEnabled = false;
#endif

using DiagSink = void (*)(const char* text, Size length, void* user) noexcept;

struct DiagStats {
    Uint64 Messages;
    Uint64 Warnings;
    Uint64 Suppressed;
};

struct DiagState {
    DiagSink Sink;
    void* User;
    bool Enabled;
    DiagStats Stats;
};

inline DiagState& GetDiagState() noexcept {
    static DiagState state{nullptr, nullptr, true, {0, 0, 0}};
    return state;
}

inline void AppendChar(char* buffer, Size capacity, Size& used, char value) noexcept {
    if (used + 1 < capacity) {
        buffer[used] = value;
        ++used;
    }
}

inline void AppendText(char* buffer, Size capacity, Size& used, const char* text) noexcept {
    if (text == nullptr) {
        return;
    }
    for (Size i = 0; text[i] != '\0'; ++i) {
        AppendChar(buffer, capacity, used, text[i]);
    }
}

inline void AppendUnsigned(char* buffer, Size capacity, Size& used, Uint64 value) noexcept {
    char digits[24];
    Size count = 0;
    do {
        digits[count] = static_cast<char>('0' + static_cast<char>(value % 10u));
        ++count;
        value /= 10u;
    } while (value != 0u);
    while (count > 0) {
        --count;
        AppendChar(buffer, capacity, used, digits[count]);
    }
}

inline void AppendSigned(char* buffer, Size capacity, Size& used, int value) noexcept {
    if (value < 0) {
        AppendChar(buffer, capacity, used, '-');
        const Uint64 magnitude = static_cast<Uint64>(-(value + 1)) + 1u;
        AppendUnsigned(buffer, capacity, used, magnitude);
    } else {
        AppendUnsigned(buffer, capacity, used, static_cast<Uint64>(value));
    }
}

// Formats: file:line:col: warning: [ID] EN: ... | RU: ...
inline void EmitWarning(const char* file, int line, int column, const char* id,
                        const char* english, const char* russian) noexcept {
    if constexpr (!kDiagEnabled) {
        (void)file;
        (void)line;
        (void)column;
        (void)id;
        (void)english;
        (void)russian;
        return;
    } else {
        DiagState& state = GetDiagState();
        if (!state.Enabled) {
            ++state.Stats.Suppressed;
            return;
        }
        char buffer[1024];
        Size used = 0;
        AppendText(buffer, sizeof(buffer), used, file != nullptr ? file : "<unknown>");
        AppendChar(buffer, sizeof(buffer), used, ':');
        AppendSigned(buffer, sizeof(buffer), used, line);
        AppendChar(buffer, sizeof(buffer), used, ':');
        AppendSigned(buffer, sizeof(buffer), used, column);
        AppendText(buffer, sizeof(buffer), used, ": warning: [");
        AppendText(buffer, sizeof(buffer), used, id != nullptr ? id : "FTL-MA-00");
        AppendText(buffer, sizeof(buffer), used, "] EN: ");
        AppendText(buffer, sizeof(buffer), used, english != nullptr ? english : "");
        AppendText(buffer, sizeof(buffer), used, " | RU: ");
        AppendText(buffer, sizeof(buffer), used, russian != nullptr ? russian : "");
        if (used >= sizeof(buffer)) {
            used = sizeof(buffer) - 1;
        }
        buffer[used] = '\0';
        ++state.Stats.Messages;
        ++state.Stats.Warnings;
        if (state.Sink != nullptr) {
            state.Sink(buffer, used, state.User);
        }
    }
}

} // namespace detail

namespace diag {

using Sink = detail::DiagSink;
using Stats = detail::DiagStats;

inline void SetSink(Sink sink, void* user = nullptr) noexcept {
    detail::DiagState& state = detail::GetDiagState();
    state.Sink = sink;
    state.User = user;
}

inline void SetEnabled(bool enabled) noexcept {
    detail::GetDiagState().Enabled = enabled;
}

inline bool IsEnabled() noexcept {
    return detail::kDiagEnabled && detail::GetDiagState().Enabled;
}

inline constexpr bool IsCompiledIn() noexcept {
    return detail::kDiagEnabled;
}

inline Stats GetStats() noexcept {
    return detail::GetDiagState().Stats;
}

inline void ResetStats() noexcept {
    detail::GetDiagState().Stats = {0, 0, 0};
}

} // namespace diag

#if defined(__clang__)
#  define FTL_MA_COLUMN __builtin_COLUMN()
#else
#  define FTL_MA_COLUMN 1
#endif

// Diagnostic IDs:
//   FTL-MA-01 zero/degenerate vector or quaternion
//   FTL-MA-02 non-finite input
//   FTL-MA-03 singular matrix / failed inverse
//   FTL-MA-04 quaternion blend or basis degeneracy
//   FTL-MA-05 degenerate geometry, ray or triangle
//   FTL-MA-06 denormal input
//   FTL-MA-07 math domain clamp / invalid domain
//   FTL-MA-08 TRS decomposition rejected (shear/perspective/zero scale)
//   FTL-MA-09 invalid primitive parameters
//   FTL-MA-10 batch count/argument warning
#define FTL_MA_WARN_AT(id, english, russian)                                      \
    do {                                                                          \
        if constexpr (::ftl::ma::detail::kDiagEnabled) {                          \
            ::ftl::ma::detail::EmitWarning(__FILE__, __LINE__, FTL_MA_COLUMN, id, \
                                           english, russian);                     \
        }                                                                         \
    } while (false)

namespace core {

#if defined(__GNUC__) || defined(__clang__)
inline constexpr Uint32 FloatBits(float value) noexcept {
    return __builtin_bit_cast(Uint32, value);
}
inline constexpr float FloatFromBits(Uint32 bits) noexcept {
    return __builtin_bit_cast(float, bits);
}
inline constexpr Uint64 DoubleBits(double value) noexcept {
    return __builtin_bit_cast(Uint64, value);
}
inline constexpr double DoubleFromBits(Uint64 bits) noexcept {
    return __builtin_bit_cast(double, bits);
}
#else
inline Uint32 FloatBits(float value) noexcept {
    union { float f; Uint32 u; } cast;
    cast.f = value;
    return cast.u;
}
inline float FloatFromBits(Uint32 bits) noexcept {
    union { float f; Uint32 u; } cast;
    cast.u = bits;
    return cast.f;
}
inline Uint64 DoubleBits(double value) noexcept {
    union { double d; Uint64 u; } cast;
    cast.d = value;
    return cast.u;
}
inline double DoubleFromBits(Uint64 bits) noexcept {
    union { double d; Uint64 u; } cast;
    cast.u = bits;
    return cast.d;
}
#endif

inline constexpr float kPi = 3.14159265358979323846f;
inline constexpr float kTwoPi = 6.28318530717958647693f;
inline constexpr float kHalfPi = 1.57079632679489661923f;
inline constexpr float kQuarterPi = 0.78539816339744830962f;
inline constexpr float kInvPi = 0.31830988618379067154f;
inline constexpr float kTwoOverPi = 0.63661977236758134308f;
inline constexpr float kLn2 = 0.69314718055994530942f;
inline constexpr float kInvLn2 = 1.44269504088896340736f;
inline constexpr float kSqrt2 = 1.41421356237309504880f;
inline constexpr float kSqrtHalf = 0.70710678118654752440f;
inline constexpr float kDegToRad = 0.01745329251994329577f;
inline constexpr float kRadToDeg = 57.29577951308232087680f;
inline constexpr float kFloatEpsilon = 1.1920928955078125e-7f;
inline constexpr float kNormalizeEpsilon = 1e-20f;
inline constexpr float kPiOver8Tan = 0.41421356237309504880f;

inline constexpr float PositiveInfinity() noexcept {
    return FloatFromBits(0x7f800000u);
}
inline constexpr float NegativeInfinity() noexcept {
    return FloatFromBits(0xff800000u);
}
inline constexpr float QuietNaN() noexcept {
    return FloatFromBits(0x7fc00000u);
}

inline constexpr bool SignBit(float value) noexcept {
    return (FloatBits(value) >> 31u) != 0u;
}
inline constexpr bool IsNan(float value) noexcept {
    const Uint32 bits = FloatBits(value) & 0x7fffffffu;
    return bits > 0x7f800000u;
}
inline constexpr bool IsInf(float value) noexcept {
    return (FloatBits(value) & 0x7fffffffu) == 0x7f800000u;
}
inline constexpr bool IsFinite(float value) noexcept {
    return (FloatBits(value) & 0x7f800000u) != 0x7f800000u;
}
inline constexpr bool IsDenormal(float value) noexcept {
    const Uint32 bits = FloatBits(value) & 0x7fffffffu;
    return (bits & 0x7f800000u) == 0u && (bits & 0x007fffffu) != 0u;
}
inline constexpr float Abs(float value) noexcept {
    return FloatFromBits(FloatBits(value) & 0x7fffffffu);
}
inline constexpr float CopySign(float magnitude, float sign) noexcept {
    return FloatFromBits((FloatBits(magnitude) & 0x7fffffffu) |
                         (FloatBits(sign) & 0x80000000u));
}
inline constexpr float Min(float a, float b) noexcept {
    return a < b ? a : b;
}
inline constexpr float Max(float a, float b) noexcept {
    return a > b ? a : b;
}
inline constexpr float Clamp(float value, float low, float high) noexcept {
    return Min(Max(value, low), high);
}
inline constexpr float Lerp(float a, float b, float t) noexcept {
    return a + (b - a) * t;
}

inline constexpr bool IsConstantEvaluated() noexcept {
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_is_constant_evaluated();
#else
    return false;
#endif
}

// Pure software sqrt (constexpr, no CRT). Newton in double from a bit-guess.
inline constexpr double SqrtDouble(double value) noexcept {
    const Uint64 bits0 = DoubleBits(value);
    const Uint64 absBits = bits0 & 0x7fffffffffffffffull;
    if (absBits == 0u) {
        return value;
    }
    if (absBits > 0x7ff0000000000000ull) {
        return value + value;
    }
    if (absBits == 0x7ff0000000000000ull) {
        return (bits0 >> 63u) != 0u ? DoubleFromBits(0x7ff8000000000000ull) : value;
    }
    if ((bits0 >> 63u) != 0u) {
        return DoubleFromBits(0x7ff8000000000000ull);
    }
    const Uint64 guessBits = (bits0 >> 1u) + 0x1ff8000000000000ull;
    double y = DoubleFromBits(guessBits);
    for (int i = 0; i < 5; ++i) {
        y = 0.5 * (y + value / y);
    }
    return y;
}

// Accurate float sqrt. Negative finite -> NaN; Inf/NaN propagate; -0 -> -0.
// Documented bound: max relative error <= 1.5e-7 (~1 ULP; measured <= 6e-8).
inline constexpr float Sqrt(float value) noexcept {
    const Uint32 bits = FloatBits(value);
    const Uint32 exponent = (bits >> 23u) & 0xffu;
    if (exponent == 0xffu) {
        return value;
    }
    if ((bits & 0x80000000u) != 0u) {
        if ((bits & 0x7fffffffu) == 0u) {
            return value;
        }
        if (!IsConstantEvaluated()) {
            FTL_MA_WARN_AT("FTL-MA-07",
                           "Sqrt received a negative input; returning NaN",
                           "Sqrt получил отрицательный аргумент; возвращён NaN");
        }
        return QuietNaN();
    }
    if (value == 0.0f) {
        return value;
    }
    const double result = SqrtDouble(static_cast<double>(value));
    return static_cast<float>(result);
}

// Reciprocal square root: bit guess plus three Newton iterations.
// Domain: x > 0; x == 0 -> +Inf; x < 0 -> NaN; +Inf -> 0; NaN -> NaN.
// Subnormal inputs are scaled and supported. Documented bound: max relative
// error <= 3.0e-7 (about 2.5 ULP; measured <= ~1.8e-7 in stress tests).
inline float Rsqrt(float value) noexcept {
    if (IsNan(value)) {
        return value;
    }
    if (value == 0.0f) {
        return PositiveInfinity();
    }
    if (value < 0.0f) {
        FTL_MA_WARN_AT("FTL-MA-07",
                       "Rsqrt received a negative input; returning NaN",
                       "Rsqrt получил отрицательный аргумент; возвращён NaN");
        return QuietNaN();
    }
    if (IsInf(value)) {
        return 0.0f;
    }
    float x = value;
    float scaleOut = 1.0f;
    if (IsDenormal(x)) {
        // Scale subnormals into normal range; multiply result by 2^12.
        FTL_MA_WARN_AT("FTL-MA-06",
                       "Rsqrt normalized a denormal input via power-of-two scaling",
                       "Rsqrt нормализовал денормальный аргумент масштабированием на степень двойки");
        x *= 16777216.0f;
        scaleOut = 4096.0f;
    }
    const Uint32 bits = FloatBits(x);
    Uint32 guessBits = 0x5f375a86u - (bits >> 1u);
    float y = FloatFromBits(guessBits);
    const float half = 0.5f * x;
    for (int i = 0; i < 3; ++i) {
        y = y * (1.5f - half * y * y);
    }
    return y * scaleOut;
}

namespace consts {
inline constexpr double kPiD = 3.141592653589793238462643383279502884;
inline constexpr double kHalfPiD = 1.570796326794896619231321691639751442;
inline constexpr double kTwoOverPiD = 0.636619772367581343075535053490057448;
inline constexpr double kInvLn2D = 1.442695040888963407359924681001892137;
inline constexpr double kLn2D = 0.693147180559945309417232121458176568;
inline constexpr double kPio2_1D = 1.57079632673412561417;
inline constexpr double kPio2_1tD = 6.07710050650619224932e-11;
inline constexpr double kLn2HiD = 0.693147180369123816490;
inline constexpr double kLn2LoD = 1.90821492927058770002e-10;
} // namespace consts

struct TrigReduction {
    int Quadrant;
    double R;
};

inline int ExtractBits32(const Uint32* limbs, int startBit) noexcept {
    const int word = startBit / 32;
    const int shift = startBit % 32;
    if (word < 0 || word >= 7) {
        return 0;
    }
    Uint64 low = limbs[word];
    Uint64 high = (word + 1 < 7) ? static_cast<Uint64>(limbs[word + 1]) : 0ull;
    const Uint64 combined = low | (high << 32u);
    return static_cast<int>((combined >> static_cast<unsigned>(shift)) & 0xffffffffull);
}

// Payne-Hanek style reduction for |x| >= 2^20 using 192 bits of 2/pi.
inline TrigReduction ReduceTrigLarge(Uint32 absBits, bool negative) noexcept {
    static constexpr Uint32 kTwoOverPiWords[6] = {
        0x3c439041u, 0xdb629599u, 0xf534ddc0u,
        0xfc2757d1u, 0x4e441529u, 0xa2f9836eu};
    const Uint32 expField = (absBits >> 23u) & 0xffu;
    const Uint32 mantissa = (absBits & 0x007fffffu) | 0x00800000u;
    const int e = static_cast<int>(expField) - 150;
    Uint32 product[7] = {0u, 0u, 0u, 0u, 0u, 0u, 0u};
    Uint64 carry = 0u;
    for (int i = 0; i < 6; ++i) {
        const Uint64 acc = static_cast<Uint64>(kTwoOverPiWords[i]) *
                               static_cast<Uint64>(mantissa) +
                           carry;
        product[i] = static_cast<Uint32>(acc);
        carry = acc >> 32u;
    }
    product[6] = static_cast<Uint32>(carry);
    const int pos = 192 - e;
    int quadrant = ExtractBits32(product, pos) & 3;
    const int lowWord = ExtractBits32(product, pos - 64);
    const int highWord = ExtractBits32(product, pos - 32);
    const Uint64 fracBits = static_cast<Uint64>(static_cast<Uint32>(lowWord)) |
                            (static_cast<Uint64>(static_cast<Uint32>(highWord)) << 32u);
    double frac = static_cast<double>(fracBits) * 0x1p-64;
    if (frac >= 0.5) {
        frac -= 1.0;
        quadrant = (quadrant + 1) & 3;
    }
    double r = frac * consts::kHalfPiD;
    if (negative) {
        r = -r;
        quadrant = (-quadrant) & 3;
    }
    return {quadrant, r};
}

// Reduces x to r in [-pi/4, pi/4] with x ~= r + quadrant * (pi/2).
inline TrigReduction ReduceTrig(float x) noexcept {
    const Uint32 bits = FloatBits(x);
    const bool negative = (bits & 0x80000000u) != 0u;
    const Uint32 absBits = bits & 0x7fffffffu;
    const Uint32 expField = (absBits >> 23u) & 0xffu;
    if (expField >= 147u) {
        return ReduceTrigLarge(absBits, negative);
    }
    const double xd = static_cast<double>(x);
    const double q = xd * consts::kTwoOverPiD;
    const double rounded = q >= 0.0 ? static_cast<double>(static_cast<long long>(q + 0.5))
                                    : static_cast<double>(static_cast<long long>(q - 0.5));
    const long long k = static_cast<long long>(rounded);
    double r = xd - rounded * consts::kPio2_1D;
    r -= rounded * consts::kPio2_1tD;
    const long long kMod = ((k % 4) + 4) % 4;
    return {static_cast<int>(kMod), r};
}

inline void SinCosReducedDouble(double r, double& sinOut, double& cosOut) noexcept {
    const double r2 = r * r;
    double sinPoly = 1.0 / 355687428096000.0;
    sinPoly = sinPoly * r2 - 1.0 / 1307674368000.0;
    sinPoly = sinPoly * r2 + 1.0 / 6227020800.0;
    sinPoly = sinPoly * r2 - 1.0 / 39916800.0;
    sinPoly = sinPoly * r2 + 1.0 / 362880.0;
    sinPoly = sinPoly * r2 - 1.0 / 5040.0;
    sinPoly = sinPoly * r2 + 1.0 / 120.0;
    sinPoly = sinPoly * r2 - 1.0 / 6.0;
    sinPoly = sinPoly * r2 + 1.0;
    sinOut = r * sinPoly;

    double cosPoly = 1.0 / 20922789888000.0;
    cosPoly = cosPoly * r2 - 1.0 / 87178291200.0;
    cosPoly = cosPoly * r2 + 1.0 / 479001600.0;
    cosPoly = cosPoly * r2 - 1.0 / 3628800.0;
    cosPoly = cosPoly * r2 + 1.0 / 40320.0;
    cosPoly = cosPoly * r2 - 1.0 / 720.0;
    cosPoly = cosPoly * r2 + 1.0 / 24.0;
    cosPoly = cosPoly * r2 - 0.5;
    cosPoly = cosPoly * r2 + 1.0;
    cosOut = cosPoly;
}

inline void RotateByQuadrant(int quadrant, double& sinValue, double& cosValue) noexcept {
    double s = sinValue;
    double c = cosValue;
    switch (quadrant & 3) {
        case 0: break;
        case 1:
            sinValue = c;
            cosValue = -s;
            break;
        case 2:
            sinValue = -s;
            cosValue = -c;
            break;
        default:
            sinValue = -c;
            cosValue = s;
            break;
    }
}

inline void RotateByQuadrantFloat(int quadrant, float& sinValue, float& cosValue) noexcept {
    const float s = sinValue;
    const float c = cosValue;
    switch (quadrant & 3) {
        case 0: break;
        case 1:
            sinValue = c;
            cosValue = -s;
            break;
        case 2:
            sinValue = -s;
            cosValue = -c;
            break;
        default:
            sinValue = -c;
            cosValue = s;
            break;
    }
}

// Accurate reference wrappers (double internal polynomials, float result).
// NaN/Inf inputs return NaN. Documented bound: max abs error <= 2.0e-7;
// measured ~3e-8. Supports all finite float magnitudes via Payne-Hanek.
inline float Sin(float x) noexcept {
    if (!IsFinite(x)) {
        return QuietNaN();
    }
    const TrigReduction red = ReduceTrig(x);
    double s = 0.0;
    double c = 0.0;
    SinCosReducedDouble(red.R, s, c);
    RotateByQuadrant(red.Quadrant, s, c);
    return static_cast<float>(s);
}

inline float Cos(float x) noexcept {
    if (!IsFinite(x)) {
        return QuietNaN();
    }
    const TrigReduction red = ReduceTrig(x);
    double s = 0.0;
    double c = 0.0;
    SinCosReducedDouble(red.R, s, c);
    RotateByQuadrant(red.Quadrant, s, c);
    return static_cast<float>(c);
}

inline void SinCos(float x, float& sinOut, float& cosOut) noexcept {
    if (!IsFinite(x)) {
        sinOut = QuietNaN();
        cosOut = QuietNaN();
        return;
    }
    const TrigReduction red = ReduceTrig(x);
    double s = 0.0;
    double c = 0.0;
    SinCosReducedDouble(red.R, s, c);
    RotateByQuadrant(red.Quadrant, s, c);
    sinOut = static_cast<float>(s);
    cosOut = static_cast<float>(c);
}

// Fast float-polynomial sin/cos on the reduced interval. Argument reduction
// is shared with Sin/Cos and handles all finite float magnitudes accurately.
// Documented bound: max abs error <= 5.0e-7 against double reference
// (measured <= ~1.2e-7 across the test sweep, including huge arguments).
inline void FastSinCos(float x, float& sinOut, float& cosOut) noexcept {
    if (!IsFinite(x)) {
        sinOut = QuietNaN();
        cosOut = QuietNaN();
        return;
    }
    const TrigReduction red = ReduceTrig(x);
    const float r = static_cast<float>(red.R);
    const float u = r * r;
    float sp = 2.71734939e-06f;
    sp = sp * u - 0.000198392023f;
    sp = sp * u + 0.00833332911f;
    sp = sp * u - 0.166666672f;
    sp = sp * u + 1.0f;
    float cp = -2.71734791e-07f;
    cp = cp * u + 2.47989301e-05f;
    cp = cp * u - 0.00138888799f;
    cp = cp * u + 0.0416666679f;
    cp = cp * u - 0.5f;
    cp = cp * u + 1.0f;
    float s = r * sp;
    float c = cp;
    RotateByQuadrantFloat(red.Quadrant, s, c);
    sinOut = s;
    cosOut = c;
}

inline float FastSin(float x) noexcept {
    float s = 0.0f;
    float c = 0.0f;
    FastSinCos(x, s, c);
    return s;
}

inline float FastCos(float x) noexcept {
    float s = 0.0f;
    float c = 0.0f;
    FastSinCos(x, s, c);
    return c;
}

inline double ScalePowerOfTwoDouble(int exponent) noexcept {
    if (exponent > 1023) {
        return DoubleFromBits(0x7ff0000000000000ull);
    }
    if (exponent < -1022) {
        return 0.0;
    }
    return DoubleFromBits(static_cast<Uint64>(exponent + 1023) << 52u);
}

inline double ExpDouble(double x) noexcept {
    const double q = x * consts::kInvLn2D;
    const long long n = q >= 0.0 ? static_cast<long long>(q + 0.5)
                                 : static_cast<long long>(q - 0.5);
    const double nd = static_cast<double>(n);
    const double r = (x - nd * consts::kLn2HiD) - nd * consts::kLn2LoD;
    double p = 1.0 / 479001600.0;
    p = p * r + 1.0 / 39916800.0;
    p = p * r + 1.0 / 3628800.0;
    p = p * r + 1.0 / 362880.0;
    p = p * r + 1.0 / 40320.0;
    p = p * r + 1.0 / 5040.0;
    p = p * r + 1.0 / 720.0;
    p = p * r + 1.0 / 120.0;
    p = p * r + 1.0 / 24.0;
    p = p * r + 1.0 / 6.0;
    p = p * r + 0.5;
    p = p * r + 1.0;
    p = p * r + 1.0;
    return p * ScalePowerOfTwoDouble(static_cast<int>(n));
}

// Accurate exp wrapper; full finite float domain, overflow -> +Inf,
// underflow -> 0 (subnormal results rounded). Bound: max relative error <= 2e-7.
inline float Exp(float x) noexcept {
    if (IsNan(x)) {
        return x;
    }
    if (x == PositiveInfinity()) {
        return PositiveInfinity();
    }
    if (x == NegativeInfinity()) {
        return 0.0f;
    }
    if (x > 88.72284f) {
        return PositiveInfinity();
    }
    if (x < -104.0f) {
        return 0.0f;
    }
    return static_cast<float>(ExpDouble(static_cast<double>(x)));
}

// FastExp: domain clamp overflow -> +Inf, x < -87.33654 -> +0 (subnormal
// outputs are flushed to zero). NaN propagates. Documented bound: max relative
// error <= 5.0e-7 on [-87.33654, 88.72284] (measured <= ~1.2e-7).
inline float FastExp(float x) noexcept {
    if (IsNan(x)) {
        return x;
    }
    if (x == PositiveInfinity()) {
        return PositiveInfinity();
    }
    if (x == NegativeInfinity()) {
        return 0.0f;
    }
    if (x > 88.72284f) {
        return PositiveInfinity();
    }
    if (x < -87.33654f) {
        return 0.0f;
    }
    const float q = x * kInvLn2;
    const int n = q >= 0.0f ? static_cast<int>(q + 0.5f) : static_cast<int>(q - 0.5f);
    if (n <= -127) {
        return 0.0f;
    }
    const float nf = static_cast<float>(n);
    const float r = (x - nf * 0.693145751953125f) - nf * 1.428606765330187e-6f;
    float p = 0.00139485812f;
    p = p * r + 0.00837512873f;
    p = p * r + 0.0416662171f;
    p = p * r + 0.166664153f;
    p = p * r + 0.5f;
    p = p * r + 1.0f;
    p = p * r + 1.0f;
    float result = 0.0f;
    if (n == 128) {
        // Split 2^128 as 2^127 * 2 to avoid constructing an Inf scale too early.
        const float scale = FloatFromBits(static_cast<Uint32>(127 + 127) << 23u);
        result = (p * scale) * 2.0f;
    } else {
        const float scale = FloatFromBits(static_cast<Uint32>(n + 127) << 23u);
        result = p * scale;
    }
    if (Abs(result) < 1.1754943508222875e-38f) {
        return 0.0f;
    }
    return result;
}

// Accurate natural log via double decomposition and odd-power series.
// Domain x > 0; 0 -> -Inf; negative -> NaN (debug warning); subnormals handled.
// Documented bounds: max abs error <= 5e-6 (float ULP near |log|~90),
// max relative error <= 5e-7 for |log(x)| >= 0.25, near x=1 abs <= 2e-7.
inline float Log(float x) noexcept {
    if (IsNan(x)) {
        return x;
    }
    if (x == 0.0f) {
        return NegativeInfinity();
    }
    if (x < 0.0f) {
        FTL_MA_WARN_AT("FTL-MA-07",
                       "Log received a negative input; returning NaN",
                       "Log получил отрицательный аргумент; возвращён NaN");
        return QuietNaN();
    }
    if (x == PositiveInfinity()) {
        return PositiveInfinity();
    }
    const Uint32 bits = FloatBits(x);
    int exponent = static_cast<int>((bits >> 23u) & 0xffu) - 127;
    Uint32 mantBits = bits & 0x007fffffu;
    if (exponent == -127) {
        const float scaled = x * 16777216.0f;
        const Uint32 sbits = FloatBits(scaled);
        exponent = static_cast<int>((sbits >> 23u) & 0xffu) - 127 - 24;
        mantBits = sbits & 0x007fffffu;
    }
    double m = static_cast<double>(FloatFromBits(mantBits | 0x3f800000u));
    if (m > 1.4142135623730950488) {
        m *= 0.5;
        ++exponent;
    } else if (m < 0.70710678118654752440) {
        m *= 2.0;
        --exponent;
    }
    const double t = (m - 1.0) / (m + 1.0);
    const double u = t * t;
    double p = 1.0 / 19.0;
    p = p * u + 1.0 / 17.0;
    p = p * u + 1.0 / 15.0;
    p = p * u + 1.0 / 13.0;
    p = p * u + 1.0 / 11.0;
    p = p * u + 1.0 / 9.0;
    p = p * u + 1.0 / 7.0;
    p = p * u + 1.0 / 5.0;
    p = p * u + 1.0 / 3.0;
    p = p * u + 1.0;
    const double lnM = 2.0 * t * p;
    const double result = static_cast<double>(exponent) * consts::kLn2D + lnM;
    return static_cast<float>(result);
}

// FastLog: domain x > 0; x == 0 -> -Inf; x < 0 -> NaN (debug warning);
// +Inf -> +Inf. Supports subnormal inputs by exact power-of-two scaling.
// Documented bounds: max abs error <= 5e-6 for normal inputs and <= 8e-6
// for subnormal inputs; max relative error <= 5e-7 for |log(x)| >= 0.25;
// near x=1 abs error <= 2e-7.
inline float FastLog(float x) noexcept {
    if (IsNan(x)) {
        return x;
    }
    if (x == 0.0f) {
        return NegativeInfinity();
    }
    if (x < 0.0f) {
        FTL_MA_WARN_AT("FTL-MA-07",
                       "FastLog received a negative input; returning NaN",
                       "FastLog получил отрицательный аргумент; возвращён NaN");
        return QuietNaN();
    }
    if (x == PositiveInfinity()) {
        return PositiveInfinity();
    }
    const Uint32 bits = FloatBits(x);
    int exponent = static_cast<int>((bits >> 23u) & 0xffu) - 127;
    Uint32 mantBits = bits & 0x007fffffu;
    if (exponent == -127) {
        const float scaled = x * 16777216.0f;
        const Uint32 sbits = FloatBits(scaled);
        exponent = static_cast<int>((sbits >> 23u) & 0xffu) - 127 - 24;
        mantBits = sbits & 0x007fffffu;
    }
    float m = FloatFromBits(mantBits | 0x3f800000u);
    if (m > kSqrt2) {
        m *= 0.5f;
        ++exponent;
    } else if (m < kSqrtHalf) {
        m *= 2.0f;
        --exponent;
    }
    const float t = (m - 1.0f) / (m + 1.0f);
    const float u = t * t;
    float p = 0.11808636f;
    p = p * u + 0.142674983f;
    p = p * u + 0.200001925f;
    p = p * u + 0.333333313f;
    p = p * u + 1.0f;
    const float lnM = 2.0f * t * p;
    const float ef = static_cast<float>(exponent);
    return (ef * 0.693145751953125f) + (ef * 1.428606765330187e-6f + lnM);
}

// Double-precision atan on [0, +Inf), using range reduction to |s| <= tan(pi/8).
inline double AtanPositiveDouble(double a) noexcept {
    if (a > 1.0) {
        return consts::kHalfPiD - AtanPositiveDouble(1.0 / a);
    }
    double s = a;
    double offset = 0.0;
    if (a > 0.41421356237309504880) {
        s = (a - 1.0) / (a + 1.0);
        offset = 0.785398163397448309615660845819875721;
    }
    const double u = s * s;
    double p = 0.020867788329891102;
    p = p * u - 0.043254879348647191;
    p = p * u + 0.056802283658749522;
    p = p * u - 0.066386063823490687;
    p = p * u + 0.076897548140640468;
    p = p * u - 0.090907579032159333;
    p = p * u + 0.11111105465193925;
    p = p * u - 0.14285714161257121;
    p = p * u + 0.1999999999857347;
    p = p * u - 0.33333333333326887;
    p = p * u + 0.99999999999999989;
    return offset + s * p;
}

inline double Atan2FiniteDouble(double y, double x) noexcept {
    const bool yNegative = (DoubleBits(y) >> 63u) != 0u;
    if (x > 0.0) {
        if (y == 0.0) {
            return y;
        }
        return y < 0.0 ? -AtanPositiveDouble(-y / x) : AtanPositiveDouble(y / x);
    }
    if (x < 0.0) {
        if (y > 0.0) {
            return consts::kPiD - AtanPositiveDouble(y / -x);
        }
        if (y < 0.0) {
            return -(consts::kPiD - AtanPositiveDouble(-y / -x));
        }
        return yNegative ? -consts::kPiD : consts::kPiD;
    }
    if (y > 0.0) {
        return consts::kHalfPiD;
    }
    if (y < 0.0) {
        return -consts::kHalfPiD;
    }
    return 0.0;
}

// Accurate atan2 wrapper. Special cases follow IEEE: NaN propagates, finite
// non-zero/Inf combinations handled, atan2(0,0) -> signed zero.
// Documented bound: max abs error <= 3.0e-7 (measured <= ~1.2e-7).
inline float Atan2(float y, float x) noexcept {
    if (IsNan(y) || IsNan(x)) {
        return QuietNaN();
    }
    if (IsInf(x)) {
        if (IsInf(y)) {
            const float base = SignBit(y) ? -kQuarterPi : kQuarterPi;
            return SignBit(x) ? (SignBit(y) ? -(kPi - kQuarterPi) : (kPi - kQuarterPi)) : base;
        }
        if (SignBit(x)) {
            return SignBit(y) ? -kPi : kPi;
        }
        return SignBit(y) ? -0.0f : 0.0f;
    }
    if (IsInf(y)) {
        return SignBit(y) ? -kHalfPi : kHalfPi;
    }
    const double yd = static_cast<double>(y);
    const double xd = static_cast<double>(x);
    if (xd == 0.0 && yd == 0.0) {
        return SignBit(y) ? -0.0f : 0.0f;
    }
    const double result = Atan2FiniteDouble(yd, xd);
    return static_cast<float>(result);
}

inline float Atan(float x) noexcept {
    if (IsNan(x)) {
        return x;
    }
    if (IsInf(x)) {
        return SignBit(x) ? -kHalfPi : kHalfPi;
    }
    const double xd = static_cast<double>(x);
    const double result = xd < 0.0 ? -AtanPositiveDouble(-xd) : AtanPositiveDouble(xd);
    return static_cast<float>(result);
}

inline float FastAtanPositive(float t) noexcept {
    if (t > kPiOver8Tan) {
        const float s = (t - 1.0f) / (t + 1.0f);
        const float u = s * s;
        float p = -0.0603324175f;
        p = p * u + 0.105728142f;
        p = p * u - 0.142399833f;
        p = p * u + 0.199982107f;
        p = p * u - 0.333333075f;
        p = p * u + 1.0f;
        return kQuarterPi + s * p;
    }
    const float u = t * t;
    float p = -0.0603324175f;
    p = p * u + 0.105728142f;
    p = p * u - 0.142399833f;
    p = p * u + 0.199982107f;
    p = p * u - 0.333333075f;
    p = p * u + 1.0f;
    return t * p;
}

// FastAtan2: same special-value handling as Atan2. Documented bound:
// max abs error <= 1.0e-6 rad (measured <= ~3e-7).
inline float FastAtan2(float y, float x) noexcept {
    if (IsNan(y) || IsNan(x)) {
        return QuietNaN();
    }
    if (IsInf(x)) {
        if (IsInf(y)) {
            if (SignBit(x)) {
                return SignBit(y) ? -(kPi - kQuarterPi) : (kPi - kQuarterPi);
            }
            return SignBit(y) ? -kQuarterPi : kQuarterPi;
        }
        if (SignBit(x)) {
            return SignBit(y) ? -kPi : kPi;
        }
        return SignBit(y) ? -0.0f : 0.0f;
    }
    if (IsInf(y)) {
        return SignBit(y) ? -kHalfPi : kHalfPi;
    }
    if (x == 0.0f && y == 0.0f) {
        return SignBit(y) ? -0.0f : 0.0f;
    }
    const float ax = Abs(x);
    const float ay = Abs(y);
    const bool yNegative = SignBit(y);
    float angle = 0.0f;
    if (ay > ax) {
        angle = kHalfPi - FastAtanPositive(ax / ay);
    } else {
        angle = FastAtanPositive(ay / ax);
    }
    if (SignBit(x)) {
        angle = yNegative ? angle - kPi : kPi - angle;
    } else if (yNegative) {
        angle = -angle;
    }
    return angle;
}

// Clamps x to [-1, 1] with a debug warning when outside the domain.
// Documented bound: max abs error <= 3.0e-7.
inline float Asin(float x) noexcept {
    if (IsNan(x)) {
        return x;
    }
    if (x > 1.0f || x < -1.0f) {
        FTL_MA_WARN_AT("FTL-MA-07",
                       "Asin input clamped to [-1, 1]",
                       "Аргумент Asin ограничен диапазоном [-1, 1]");
        x = Clamp(x, -1.0f, 1.0f);
    }
    const double xd = static_cast<double>(x);
    const double under = 1.0 - xd * xd;
    const double root = SqrtDouble(under > 0.0 ? under : 0.0);
    const double result = Atan2FiniteDouble(xd, root);
    return static_cast<float>(result);
}

// Clamps x to [-1, 1] with a debug warning when outside the domain.
// Documented bound: max abs error <= 3.0e-7.
inline float Acos(float x) noexcept {
    if (IsNan(x)) {
        return x;
    }
    if (x > 1.0f || x < -1.0f) {
        FTL_MA_WARN_AT("FTL-MA-07",
                       "Acos input clamped to [-1, 1]",
                       "Аргумент Acos ограничен диапазоном [-1, 1]");
        x = Clamp(x, -1.0f, 1.0f);
    }
    const double xd = static_cast<double>(x);
    const double under = 1.0 - xd * xd;
    const double root = SqrtDouble(under > 0.0 ? under : 0.0);
    const double result = Atan2FiniteDouble(root, xd);
    return static_cast<float>(result);
}

// Domain clamp to [-1, 1] with debug warning. Documented bound: max abs
// error <= 2.0e-6 rad.
inline float FastAsin(float x) noexcept {
    if (IsNan(x)) {
        return x;
    }
    if (x > 1.0f || x < -1.0f) {
        FTL_MA_WARN_AT("FTL-MA-07",
                       "FastAsin input clamped to [-1, 1]",
                       "Аргумент FastAsin ограничен диапазоном [-1, 1]");
        x = Clamp(x, -1.0f, 1.0f);
    }
    const float under = Max(0.0f, 1.0f - x * x);
    const float root = Sqrt(under);
    return FastAtan2(x, root);
}

// Domain clamp to [-1, 1] with debug warning. Documented bound: max abs
// error <= 2.0e-6 rad.
inline float FastAcos(float x) noexcept {
    if (IsNan(x)) {
        return x;
    }
    if (x > 1.0f || x < -1.0f) {
        FTL_MA_WARN_AT("FTL-MA-07",
                       "FastAcos input clamped to [-1, 1]",
                       "Аргумент FastAcos ограничен диапазоном [-1, 1]");
        x = Clamp(x, -1.0f, 1.0f);
    }
    const float under = Max(0.0f, 1.0f - x * x);
    const float root = Sqrt(under);
    return FastAtan2(root, x);
}

struct alignas(8) Vec2 {
    float x;
    float y;
    constexpr Vec2() noexcept : x(0.0f), y(0.0f) {}
    constexpr Vec2(float xIn, float yIn) noexcept : x(xIn), y(yIn) {}
    constexpr float& operator[](int index) noexcept {
        return index == 0 ? x : y;
    }
    constexpr const float& operator[](int index) const noexcept {
        return index == 0 ? x : y;
    }
};

struct alignas(16) Vec3 {
    float x;
    float y;
    float z;
    constexpr Vec3() noexcept : x(0.0f), y(0.0f), z(0.0f) {}
    constexpr Vec3(float xIn, float yIn, float zIn) noexcept : x(xIn), y(yIn), z(zIn) {}
    constexpr float& operator[](int index) noexcept {
        if (index == 0) {
            return x;
        }
        if (index == 1) {
            return y;
        }
        return z;
    }
    constexpr const float& operator[](int index) const noexcept {
        if (index == 0) {
            return x;
        }
        if (index == 1) {
            return y;
        }
        return z;
    }
};

struct alignas(16) Vec4 {
    float x;
    float y;
    float z;
    float w;
    constexpr Vec4() noexcept : x(0.0f), y(0.0f), z(0.0f), w(0.0f) {}
    constexpr Vec4(float xIn, float yIn, float zIn, float wIn) noexcept
        : x(xIn), y(yIn), z(zIn), w(wIn) {}
    constexpr Vec4(const Vec3& xyz, float wIn) noexcept : x(xyz.x), y(xyz.y), z(xyz.z), w(wIn) {}
    constexpr float& operator[](int index) noexcept {
        if (index == 0) {
            return x;
        }
        if (index == 1) {
            return y;
        }
        if (index == 2) {
            return z;
        }
        return w;
    }
    constexpr const float& operator[](int index) const noexcept {
        if (index == 0) {
            return x;
        }
        if (index == 1) {
            return y;
        }
        if (index == 2) {
            return z;
        }
        return w;
    }
};


inline constexpr Vec2 operator+(const Vec2& a, const Vec2& b) noexcept {
    return {a.x + b.x, a.y + b.y};
}
inline constexpr Vec2 operator-(const Vec2& a, const Vec2& b) noexcept {
    return {a.x - b.x, a.y - b.y};
}
inline constexpr Vec2 operator-(const Vec2& a) noexcept {
    return {-a.x, -a.y};
}
inline constexpr Vec2 operator*(const Vec2& a, float s) noexcept {
    return {a.x * s, a.y * s};
}
inline constexpr Vec2 operator*(float s, const Vec2& a) noexcept {
    return a * s;
}
inline constexpr Vec2 operator/(const Vec2& a, float s) noexcept {
    return {a.x / s, a.y / s};
}
inline constexpr Vec2& operator+=(Vec2& a, const Vec2& b) noexcept {
    a.x += b.x;
    a.y += b.y;
    return a;
}
inline constexpr Vec2& operator-=(Vec2& a, const Vec2& b) noexcept {
    a.x -= b.x;
    a.y -= b.y;
    return a;
}
inline constexpr bool operator==(const Vec2& a, const Vec2& b) noexcept {
    return a.x == b.x && a.y == b.y;
}
inline constexpr bool operator!=(const Vec2& a, const Vec2& b) noexcept {
    return !(a == b);
}
inline constexpr float Dot(const Vec2& a, const Vec2& b) noexcept {
    return a.x * b.x + a.y * b.y;
}
inline constexpr float LengthSq(const Vec2& a) noexcept {
    return Dot(a, a);
}
inline constexpr float Cross(const Vec2& a, const Vec2& b) noexcept {
    return a.x * b.y - a.y * b.x;
}
inline constexpr bool IsFinite(const Vec2& v) noexcept {
    return IsFinite(v.x) && IsFinite(v.y);
}
inline constexpr float Length(const Vec2& a) noexcept {
    return Sqrt(LengthSq(a));
}
inline bool NormalizeSafe(Vec2& v, float lengthSqEpsilon = kNormalizeEpsilon) noexcept {
    if (!IsFinite(v)) {
        FTL_MA_WARN_AT("FTL-MA-02",
                       "NormalizeSafe(Vec2) received non-finite components; returning zero",
                       "NormalizeSafe(Vec2) получил не-конечные компоненты; возвращён ноль");
        v = Vec2{0.0f, 0.0f};
        return false;
    }
    const float rawLenSq = LengthSq(v);
    const float maxAbs = Max(Abs(v.x), Abs(v.y));
    if (!(maxAbs > 0.0f) || (IsFinite(rawLenSq) && rawLenSq <= lengthSqEpsilon)) {
        FTL_MA_WARN_AT("FTL-MA-01",
                       "NormalizeSafe(Vec2) received zero or tiny vector; returning zero",
                       "NormalizeSafe(Vec2) получил нулевой или слишком малый вектор; возвращён ноль");
        v = Vec2{0.0f, 0.0f};
        return false;
    }
    if (!IsFinite(rawLenSq)) {
        const Vec2 scaled{v.x / maxAbs, v.y / maxAbs};
        v = scaled * (1.0f / Sqrt(LengthSq(scaled)));
        return true;
    }
    v = v * (1.0f / Sqrt(rawLenSq));
    return true;
}

inline constexpr Vec3 operator+(const Vec3& a, const Vec3& b) noexcept {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
inline constexpr Vec3 operator-(const Vec3& a, const Vec3& b) noexcept {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
inline constexpr Vec3 operator-(const Vec3& a) noexcept {
    return {-a.x, -a.y, -a.z};
}
inline constexpr Vec3 operator*(const Vec3& a, float s) noexcept {
    return {a.x * s, a.y * s, a.z * s};
}
inline constexpr Vec3 operator*(float s, const Vec3& a) noexcept {
    return a * s;
}
inline constexpr Vec3 operator/(const Vec3& a, float s) noexcept {
    return {a.x / s, a.y / s, a.z / s};
}
inline constexpr Vec3& operator+=(Vec3& a, const Vec3& b) noexcept {
    a.x += b.x;
    a.y += b.y;
    a.z += b.z;
    return a;
}
inline constexpr Vec3& operator-=(Vec3& a, const Vec3& b) noexcept {
    a.x -= b.x;
    a.y -= b.y;
    a.z -= b.z;
    return a;
}
inline constexpr Vec3& operator*=(Vec3& a, float s) noexcept {
    a.x *= s;
    a.y *= s;
    a.z *= s;
    return a;
}
inline constexpr bool operator==(const Vec3& a, const Vec3& b) noexcept {
    return a.x == b.x && a.y == b.y && a.z == b.z;
}
inline constexpr bool operator!=(const Vec3& a, const Vec3& b) noexcept {
    return !(a == b);
}
inline constexpr float Dot(const Vec3& a, const Vec3& b) noexcept {
    return (a.x * b.x + a.y * b.y) + a.z * b.z;
}
inline constexpr Vec3 Cross(const Vec3& a, const Vec3& b) noexcept {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline constexpr float LengthSq(const Vec3& a) noexcept {
    return Dot(a, a);
}
inline constexpr float Length(const Vec3& a) noexcept {
    return Sqrt(LengthSq(a));
}
inline constexpr Vec3 Mul(const Vec3& a, const Vec3& b) noexcept {
    return {a.x * b.x, a.y * b.y, a.z * b.z};
}
inline constexpr Vec3 Div(const Vec3& a, const Vec3& b) noexcept {
    return {a.x / b.x, a.y / b.y, a.z / b.z};
}
inline constexpr Vec3 Min(const Vec3& a, const Vec3& b) noexcept {
    return {Min(a.x, b.x), Min(a.y, b.y), Min(a.z, b.z)};
}
inline constexpr Vec3 Max(const Vec3& a, const Vec3& b) noexcept {
    return {Max(a.x, b.x), Max(a.y, b.y), Max(a.z, b.z)};
}
inline constexpr Vec3 Abs(const Vec3& a) noexcept {
    return {Abs(a.x), Abs(a.y), Abs(a.z)};
}
inline constexpr bool IsFinite(const Vec3& v) noexcept {
    return IsFinite(v.x) && IsFinite(v.y) && IsFinite(v.z);
}
inline constexpr bool IsZero(const Vec3& v) noexcept {
    return v.x == 0.0f && v.y == 0.0f && v.z == 0.0f;
}
inline constexpr bool ApproxEqual(const Vec3& a, const Vec3& b, float epsilon = 1e-5f) noexcept {
    return Abs(a.x - b.x) <= epsilon && Abs(a.y - b.y) <= epsilon && Abs(a.z - b.z) <= epsilon;
}

// Normalizes v in place. Returns false and writes zero for zero/tiny/non-finite.
inline bool NormalizeSafe(Vec3& v, float lengthSqEpsilon = kNormalizeEpsilon) noexcept {
    if (!IsFinite(v)) {
        FTL_MA_WARN_AT("FTL-MA-02",
                       "NormalizeSafe detected a non-finite vector; returning zero",
                       "NormalizeSafe обнаружил не-конечный вектор; возвращён ноль");
        v = Vec3{0.0f, 0.0f, 0.0f};
        return false;
    }
    const float rawLenSq = LengthSq(v);
    const float maxAbs = Max(Max(Abs(v.x), Abs(v.y)), Abs(v.z));
    if (!(maxAbs > 0.0f) || (IsFinite(rawLenSq) && rawLenSq <= lengthSqEpsilon)) {
        FTL_MA_WARN_AT("FTL-MA-01",
                       "NormalizeSafe detected a zero or tiny vector; returning zero",
                       "NormalizeSafe обнаружил нулевой или слишком малый вектор; возвращён ноль");
        v = Vec3{0.0f, 0.0f, 0.0f};
        return false;
    }
    if (!IsFinite(rawLenSq)) {
        const Vec3 scaled{v.x / maxAbs, v.y / maxAbs, v.z / maxAbs};
        v = scaled * (1.0f / Sqrt(LengthSq(scaled)));
        return true;
    }
    v = v * (1.0f / Sqrt(rawLenSq));
    return true;
}

inline Vec3 NormalizedOr(const Vec3& v, const Vec3& fallback = Vec3{0.0f, 0.0f, 0.0f}) noexcept {
    Vec3 result = v;
    if (!NormalizeSafe(result)) {
        return fallback;
    }
    return result;
}

// Reflection: i - 2*dot(n, i)*n. Normal n is expected unit length.
inline constexpr Vec3 Reflect(const Vec3& incident, const Vec3& normal) noexcept {
    return incident - normal * (2.0f * Dot(normal, incident));
}

// Snell refraction. Formula: t = eta*i + (eta*cos_i - sqrt(1 - eta^2*sin^2))*n,
// where cos_i = -dot(n, i) and n faces against incident i.
// Evaluated in double via tangent/normal decomposition
// t = eta * (i - dot(n,i)*n) - cos_t * n, avoiding eta^2 overflow and
// cancellation for large finite eta. Returns false on total internal
// reflection (out = reflected i) or invalid/non-finite domain (out = i/reflect).
inline bool Refract(const Vec3& incident, const Vec3& normal, float eta, Vec3& out) noexcept {
    if (!IsFinite(incident) || !IsFinite(normal) || !IsFinite(eta) || eta <= 0.0f) {
        FTL_MA_WARN_AT("FTL-MA-07",
                       "Refract received non-finite input or non-positive eta; returning incident",
                       "Refract получил не-конечные данные или eta <= 0; возвращён падающий луч");
        out = incident;
        return false;
    }
    const Vec3 i = NormalizedOr(incident);
    const Vec3 n = NormalizedOr(normal);
    if (IsZero(i) || IsZero(n)) {
        FTL_MA_WARN_AT("FTL-MA-01",
                       "Refract received zero incident or normal; returning incident",
                       "Refract получил нулевой луч или нормаль; возвращён падающий луч");
        out = incident;
        return false;
    }
    const double ix = static_cast<double>(i.x);
    const double iy = static_cast<double>(i.y);
    const double iz = static_cast<double>(i.z);
    const double nx = static_cast<double>(n.x);
    const double ny = static_cast<double>(n.y);
    const double nz = static_cast<double>(n.z);
    const double etaD = static_cast<double>(eta);
    // sin^2(theta_i) from |i x n|^2 avoids cancellation near normal incidence.
    const double cx = iy * nz - iz * ny;
    const double cy = iz * nx - ix * nz;
    const double cz = ix * ny - iy * nx;
    double sin2 = cx * cx + cy * cy + cz * cz;
    if (sin2 > 1.0) {
        sin2 = 1.0;
    }
    const double k = 1.0 - etaD * etaD * sin2;
    if (k < 0.0) {
        out = Reflect(i, n);
        return false;
    }
    const double cosT = SqrtDouble(k > 1.0 ? 1.0 : k);
    const double dotIN = ix * nx + iy * ny + iz * nz;
    const double tx = (ix - nx * dotIN) * etaD - nx * cosT;
    const double ty = (iy - ny * dotIN) * etaD - ny * cosT;
    const double tz = (iz - nz * dotIN) * etaD - nz * cosT;
    out = Vec3{static_cast<float>(tx), static_cast<float>(ty), static_cast<float>(tz)};
    if (!IsFinite(out)) {
        FTL_MA_WARN_AT("FTL-MA-07",
                       "Refract produced a non-finite result for extreme eta; returning reflection",
                       "Refract получил не-конечный результат при экстремальном eta; возвращено отражение");
        out = Reflect(i, n);
        return false;
    }
    return true;
}

inline constexpr Vec4 operator+(const Vec4& a, const Vec4& b) noexcept {
    return {a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w};
}
inline constexpr Vec4 operator-(const Vec4& a, const Vec4& b) noexcept {
    return {a.x - b.x, a.y - b.y, a.z - b.z, a.w - b.w};
}
inline constexpr Vec4 operator-(const Vec4& a) noexcept {
    return {-a.x, -a.y, -a.z, -a.w};
}
inline constexpr Vec4 operator*(const Vec4& a, float s) noexcept {
    return {a.x * s, a.y * s, a.z * s, a.w * s};
}
inline constexpr Vec4 operator*(float s, const Vec4& a) noexcept {
    return a * s;
}
inline constexpr Vec4 operator/(const Vec4& a, float s) noexcept {
    return {a.x / s, a.y / s, a.z / s, a.w / s};
}
inline constexpr Vec4& operator+=(Vec4& a, const Vec4& b) noexcept {
    a.x += b.x;
    a.y += b.y;
    a.z += b.z;
    a.w += b.w;
    return a;
}
inline constexpr bool operator==(const Vec4& a, const Vec4& b) noexcept {
    return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w;
}
inline constexpr bool operator!=(const Vec4& a, const Vec4& b) noexcept {
    return !(a == b);
}
inline constexpr float Dot(const Vec4& a, const Vec4& b) noexcept {
    return ((a.x * b.x + a.y * b.y) + a.z * b.z) + a.w * b.w;
}
inline constexpr float LengthSq(const Vec4& a) noexcept {
    return Dot(a, a);
}
inline constexpr float Length(const Vec4& a) noexcept {
    return Sqrt(LengthSq(a));
}
inline constexpr bool IsFinite(const Vec4& v) noexcept {
    return IsFinite(v.x) && IsFinite(v.y) && IsFinite(v.z) && IsFinite(v.w);
}
inline bool NormalizeSafe(Vec4& v, float lengthSqEpsilon = kNormalizeEpsilon) noexcept {
    if (!IsFinite(v)) {
        FTL_MA_WARN_AT("FTL-MA-02",
                       "NormalizeSafe(Vec4) received non-finite components; returning zero",
                       "NormalizeSafe(Vec4) получил не-конечные компоненты; возвращён ноль");
        v = Vec4{0.0f, 0.0f, 0.0f, 0.0f};
        return false;
    }
    const float rawLenSq = LengthSq(v);
    const float maxAbs = Max(Max(Abs(v.x), Abs(v.y)), Max(Abs(v.z), Abs(v.w)));
    if (!(maxAbs > 0.0f) || (IsFinite(rawLenSq) && rawLenSq <= lengthSqEpsilon)) {
        FTL_MA_WARN_AT("FTL-MA-01",
                       "NormalizeSafe(Vec4) received zero or tiny vector; returning zero",
                       "NormalizeSafe(Vec4) получил нулевой или слишком малый вектор; возвращён ноль");
        v = Vec4{0.0f, 0.0f, 0.0f, 0.0f};
        return false;
    }
    if (!IsFinite(rawLenSq)) {
        const Vec4 scaled{v.x / maxAbs, v.y / maxAbs, v.z / maxAbs, v.w / maxAbs};
        v = scaled * (1.0f / Sqrt(LengthSq(scaled)));
        return true;
    }
    v = v * (1.0f / Sqrt(rawLenSq));
    return true;
}
inline constexpr bool ApproxEqual(const Vec4& a, const Vec4& b, float epsilon = 1e-5f) noexcept {
    return Abs(a.x - b.x) <= epsilon && Abs(a.y - b.y) <= epsilon &&
           Abs(a.z - b.z) <= epsilon && Abs(a.w - b.w) <= epsilon;
}

struct Mat4;

// Batch SoA storage (8 lanes, 32-byte aligned) / SoA-хранилища (8 полос).
struct alignas(32) Vec3Batch {
    float x[8];
    float y[8];
    float z[8];

    constexpr void Set(Size lane, const Vec3& value) noexcept {
        x[lane & 7u] = value.x;
        y[lane & 7u] = value.y;
        z[lane & 7u] = value.z;
    }
    constexpr Vec3 Get(Size lane) const noexcept {
        return {x[lane & 7u], y[lane & 7u], z[lane & 7u]};
    }
};

struct alignas(32) Mat4Batch {
    // m[col * 4 + row][lane], column-major per lane.
    float m[16][8];

    constexpr void Set(Size lane, const Mat4& matrix) noexcept;
    constexpr Mat4 Get(Size lane) const noexcept;
};

struct alignas(32) RayBatch {
    float ox[8];
    float oy[8];
    float oz[8];
    float dx[8];
    float dy[8];
    float dz[8];

    constexpr void Set(Size lane, const Vec3& origin, const Vec3& direction) noexcept {
        const Size index = lane & 7u;
        ox[index] = origin.x;
        oy[index] = origin.y;
        oz[index] = origin.z;
        dx[index] = direction.x;
        dy[index] = direction.y;
        dz[index] = direction.z;
    }
    constexpr Vec3 GetOrigin(Size lane) const noexcept {
        const Size index = lane & 7u;
        return {ox[index], oy[index], oz[index]};
    }
    constexpr Vec3 GetDirection(Size lane) const noexcept {
        const Size index = lane & 7u;
        return {dx[index], dy[index], dz[index]};
    }
};

// Quaternion: q = (x, y, z, w), Hamilton product, rotates column vectors.
// Кватернион: q = (x, y, z, w), произведение Гамильтона, вращает векторы-столбцы.
struct alignas(16) Quat {
    float x;
    float y;
    float z;
    float w;

    constexpr Quat() noexcept : x(0.0f), y(0.0f), z(0.0f), w(1.0f) {}
    constexpr Quat(float xIn, float yIn, float zIn, float wIn) noexcept
        : x(xIn), y(yIn), z(zIn), w(wIn) {}
    constexpr Vec3 Xyz() const noexcept { return {x, y, z}; }
};

inline constexpr Vec3 QuatVec(const Quat& q) noexcept {
    return {q.x, q.y, q.z};
}
inline constexpr float Dot(const Quat& a, const Quat& b) noexcept {
    return ((a.x * b.x + a.y * b.y) + a.z * b.z) + a.w * b.w;
}
inline constexpr float LengthSq(const Quat& q) noexcept {
    return Dot(q, q);
}
inline constexpr float Length(const Quat& q) noexcept {
    return Sqrt(LengthSq(q));
}
inline constexpr Quat Conjugate(const Quat& q) noexcept {
    return {-q.x, -q.y, -q.z, q.w};
}
inline constexpr Quat Hamilton(const Quat& a, const Quat& b) noexcept {
    return {
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
inline constexpr Quat operator*(const Quat& a, const Quat& b) noexcept {
    return Hamilton(a, b);
}
inline constexpr Quat operator-(const Quat& q) noexcept {
    return {-q.x, -q.y, -q.z, -q.w};
}
inline constexpr Quat operator+(const Quat& a, const Quat& b) noexcept {
    return {a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w};
}
inline constexpr Quat operator-(const Quat& a, const Quat& b) noexcept {
    return {a.x - b.x, a.y - b.y, a.z - b.z, a.w - b.w};
}
inline constexpr Quat operator*(const Quat& q, float s) noexcept {
    return {q.x * s, q.y * s, q.z * s, q.w * s};
}
inline constexpr Quat operator*(float s, const Quat& q) noexcept {
    return q * s;
}
inline constexpr Quat& operator+=(Quat& a, const Quat& b) noexcept {
    a.x += b.x;
    a.y += b.y;
    a.z += b.z;
    a.w += b.w;
    return a;
}
inline bool NormalizeSafe(Quat& q, float lengthSqEpsilon = kNormalizeEpsilon) noexcept {
    if (!IsFinite(q.x) || !IsFinite(q.y) || !IsFinite(q.z) || !IsFinite(q.w)) {
        FTL_MA_WARN_AT("FTL-MA-02",
                       "NormalizeSafe(Quat) detected non-finite components; returning identity",
                       "NormalizeSafe(Quat) обнаружил не-конечные компоненты; возвращён identity");
        q = Quat{};
        return false;
    }
    const float rawLenSq = LengthSq(q);
    const float maxAbs = Max(Max(Abs(q.x), Abs(q.y)), Max(Abs(q.z), Abs(q.w)));
    if (!(maxAbs > 0.0f) || (IsFinite(rawLenSq) && rawLenSq <= lengthSqEpsilon)) {
        FTL_MA_WARN_AT("FTL-MA-01",
                       "NormalizeSafe(Quat) detected zero norm; returning identity",
                       "NormalizeSafe(Quat) обнаружил нулевую норму; возвращён identity");
        q = Quat{};
        return false;
    }
    if (!IsFinite(rawLenSq)) {
        const Quat scaled{q.x / maxAbs, q.y / maxAbs, q.z / maxAbs, q.w / maxAbs};
        const float invLen = 1.0f / Sqrt(LengthSq(scaled));
        q.x = scaled.x * invLen;
        q.y = scaled.y * invLen;
        q.z = scaled.z * invLen;
        q.w = scaled.w * invLen;
        return true;
    }
    const float invLen = 1.0f / Sqrt(rawLenSq);
    q.x *= invLen;
    q.y *= invLen;
    q.z *= invLen;
    q.w *= invLen;
    return true;
}

inline Quat Inverse(const Quat& q) noexcept {
    if (!IsFinite(q.x) || !IsFinite(q.y) || !IsFinite(q.z) || !IsFinite(q.w)) {
        FTL_MA_WARN_AT("FTL-MA-01",
                       "Inverse(Quat) received non-finite quaternion; returning identity",
                       "Inverse(Quat) получил не-конечный кватернион; возвращён identity");
        return Quat{};
    }
    const double x = static_cast<double>(q.x);
    const double y = static_cast<double>(q.y);
    const double z = static_cast<double>(q.z);
    const double w = static_cast<double>(q.w);
    const double normSq = ((x * x + y * y) + z * z) + w * w;
    if (!(normSq > 0.0)) {
        FTL_MA_WARN_AT("FTL-MA-01",
                       "Inverse(Quat) received zero quaternion; returning identity",
                       "Inverse(Quat) получил нулевой кватернион; возвращён identity");
        return Quat{};
    }
    const double invNormSq = 1.0 / normSq;
    const double ox = -x * invNormSq;
    const double oy = -y * invNormSq;
    const double oz = -z * invNormSq;
    const double ow = w * invNormSq;
    constexpr double kFloatMaxD = 3.4028234663852886e38;
    if (!(ox >= -kFloatMaxD && ox <= kFloatMaxD) ||
        !(oy >= -kFloatMaxD && oy <= kFloatMaxD) ||
        !(oz >= -kFloatMaxD && oz <= kFloatMaxD) ||
        !(ow >= -kFloatMaxD && ow <= kFloatMaxD)) {
        FTL_MA_WARN_AT("FTL-MA-02",
                       "Inverse(Quat) result is not representable in float; returning identity",
                       "Результат Inverse(Quat) не представим во float; возвращён identity");
        return Quat{};
    }
    return Quat{static_cast<float>(ox), static_cast<float>(oy), static_cast<float>(oz),
                static_cast<float>(ow)};
}

// Optimized rotation: v + 2 * qv x (qv x v + w * v).
inline constexpr Vec3 RotateVector(const Quat& q, const Vec3& v) noexcept {
    const Vec3 qv = QuatVec(q);
    const Vec3 t = Cross(qv, v) + v * q.w;
    return v + Cross(qv, t) * 2.0f;
}

inline Quat FromAxisAngle(const Vec3& axis, float angleRadians) noexcept {
    Vec3 unit = axis;
    if (!NormalizeSafe(unit)) {
        return Quat{};
    }
    const float half = angleRadians * 0.5f;
    const float s = Sin(half);
    const float c = Cos(half);
    return {unit.x * s, unit.y * s, unit.z * s, c};
}

// Euler convention: R = Rz(z) * Ry(y) * Rx(x), radians, applied X then Y then Z.
inline Quat FromEulerXYZ(float x, float y, float z) noexcept {
    const float hx = x * 0.5f;
    const float hy = y * 0.5f;
    const float hz = z * 0.5f;
    float sxs = 0.0f;
    float cxs = 0.0f;
    float sys = 0.0f;
    float cys = 0.0f;
    float szs = 0.0f;
    float czs = 0.0f;
    SinCos(hx, sxs, cxs);
    SinCos(hy, sys, cys);
    SinCos(hz, szs, czs);
    return {
        sxs * cys * czs - cxs * sys * szs,
        cxs * sys * czs + sxs * cys * szs,
        cxs * cys * szs - sxs * sys * czs,
        cxs * cys * czs + sxs * sys * szs};
}

// Inverse of FromEulerXYZ. At gimbal lock |R20| ~= 1, z is set to 0.
inline bool ToEulerXYZ(const Quat& qIn, float& x, float& y, float& z) noexcept {
    Quat q = qIn;
    if (!NormalizeSafe(q)) {
        x = 0.0f;
        y = 0.0f;
        z = 0.0f;
        return false;
    }
    const float xx = q.x * q.x;
    const float yy = q.y * q.y;
    const float zz = q.z * q.z;
    const float xy = q.x * q.y;
    const float xz = q.x * q.z;
    const float yz = q.y * q.z;
    const float wx = q.w * q.x;
    const float wy = q.w * q.y;
    const float wz = q.w * q.z;
    const float r00 = 1.0f - 2.0f * (yy + zz);
    const float r01 = 2.0f * (xy - wz);
    const float r10 = 2.0f * (xy + wz);
    const float r11 = 1.0f - 2.0f * (xx + zz);
    const float r20 = 2.0f * (xz - wy);
    const float r21 = 2.0f * (yz + wx);
    const float r22 = 1.0f - 2.0f * (xx + yy);
    const float sinY = Clamp(-r20, -1.0f, 1.0f);
    y = Asin(sinY);
    if (Abs(r20) >= 0.999999f) {
        z = 0.0f;
        if (r20 < 0.0f) {
            x = Atan2(r01, r11);
        } else {
            x = Atan2(-r01, r11);
        }
        return true;
    }
    x = Atan2(r21, r22);
    z = Atan2(r10, r00);
    return true;
}

inline Quat FromEuler(float x, float y, float z) noexcept {
    return FromEulerXYZ(x, y, z);
}
inline bool ToEuler(const Quat& q, float& x, float& y, float& z) noexcept {
    return ToEulerXYZ(q, x, y, z);
}

// Normalized linear interpolation, shortest arc (b negated when dot < 0).
inline Quat Nlerp(const Quat& a, const Quat& b, float t) noexcept {
    Quat qa = a;
    Quat qb = b;
    if (Dot(qa, qb) < 0.0f) {
        qb = -qb;
    }
    Quat result{qa.x + (qb.x - qa.x) * t, qa.y + (qb.y - qa.y) * t,
                qa.z + (qb.z - qa.z) * t, qa.w + (qb.w - qa.w) * t};
    if (!NormalizeSafe(result)) {
        return Quat{};
    }
    return result;
}

// Spherical linear interpolation, shortest arc. Falls back to NLERP when
// cos(theta) > 0.9995 or degenerate.
inline Quat Slerp(const Quat& aIn, const Quat& bIn, float t) noexcept {
    Quat a = aIn;
    Quat b = bIn;
    if (!NormalizeSafe(a) || !NormalizeSafe(b)) {
        return Quat{};
    }
    float cosTheta = Dot(a, b);
    if (cosTheta < 0.0f) {
        b = -b;
        cosTheta = -cosTheta;
    }
    if (cosTheta > 0.9995f) {
        return Nlerp(a, b, t);
    }
    const float theta = Acos(Clamp(cosTheta, -1.0f, 1.0f));
    const float sinTheta = Sin(theta);
    if (Abs(sinTheta) < 1e-8f) {
        FTL_MA_WARN_AT("FTL-MA-04",
                       "Slerp sine denominator is degenerate; using Nlerp",
                       "Знаменатель Slerp вырожден; используется Nlerp");
        return Nlerp(a, b, t);
    }
    const float wa = Sin((1.0f - t) * theta) / sinTheta;
    const float wb = Sin(t * theta) / sinTheta;
    Quat result{a.x * wa + b.x * wb, a.y * wa + b.y * wb, a.z * wa + b.z * wb,
                a.w * wa + b.w * wb};
    if (!NormalizeSafe(result)) {
        return Nlerp(a, b, t);
    }
    return result;
}

// 3x3 matrix (column-major) / матрица 3x3 (по столбцам).
struct alignas(16) Mat3 {
    Vec3 c[3];

    constexpr Mat3() noexcept : c{Vec3{}, Vec3{}, Vec3{}} {}
    constexpr Mat3(const Vec3& c0, const Vec3& c1, const Vec3& c2) noexcept : c{c0, c1, c2} {}

    constexpr Vec3& Col(int index) noexcept { return c[index]; }
    constexpr const Vec3& Col(int index) const noexcept { return c[index]; }
    constexpr float& operator()(int row, int col) noexcept { return c[col][row]; }
    constexpr float operator()(int row, int col) const noexcept { return c[col][row]; }
    constexpr Vec3& operator[](int col) noexcept { return c[col]; }
    constexpr const Vec3& operator[](int col) const noexcept { return c[col]; }

    static constexpr Mat3 Zero() noexcept { return Mat3{}; }
    static constexpr Mat3 Identity() noexcept {
        return Mat3{{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}};
    }
    static constexpr Mat3 Make(const Vec3& c0, const Vec3& c1, const Vec3& c2) noexcept {
        return Mat3{c0, c1, c2};
    }
};

inline constexpr Mat3 Transpose(const Mat3& m) noexcept {
    return Mat3{
        {m(0, 0), m(0, 1), m(0, 2)},
        {m(1, 0), m(1, 1), m(1, 2)},
        {m(2, 0), m(2, 1), m(2, 2)}};
}

inline constexpr Vec3 TransformVector(const Mat3& m, const Vec3& v) noexcept {
    return m.c[0] * v.x + m.c[1] * v.y + m.c[2] * v.z;
}

inline constexpr Vec3 operator*(const Mat3& m, const Vec3& v) noexcept {
    return TransformVector(m, v);
}

inline constexpr Mat3 operator*(const Mat3& a, const Mat3& b) noexcept {
    return Mat3{
        a * b.c[0],
        a * b.c[1],
        a * b.c[2]};
}

inline constexpr Mat3 Multiply(const Mat3& a, const Mat3& b) noexcept {
    return a * b;
}

inline constexpr float Determinant(const Mat3& m) noexcept {
    return Dot(m.c[0], Cross(m.c[1], m.c[2]));
}

inline constexpr Mat3 FromQuat(const Quat& q) noexcept {
    const float xx = q.x * q.x;
    const float yy = q.y * q.y;
    const float zz = q.z * q.z;
    const float xy = q.x * q.y;
    const float xz = q.x * q.z;
    const float yz = q.y * q.z;
    const float wx = q.w * q.x;
    const float wy = q.w * q.y;
    const float wz = q.w * q.z;
    return Mat3{
        {1.0f - 2.0f * (yy + zz), 2.0f * (xy + wz), 2.0f * (xz - wy)},
        {2.0f * (xy - wz), 1.0f - 2.0f * (xx + zz), 2.0f * (yz + wx)},
        {2.0f * (xz + wy), 2.0f * (yz - wx), 1.0f - 2.0f * (xx + yy)}};
}

inline Mat3 RodriguesMatrix(const Vec3& axis, float angleRadians) noexcept {
    Vec3 k = axis;
    if (!NormalizeSafe(k)) {
        return Mat3::Identity();
    }
    float s = 0.0f;
    float c = 0.0f;
    SinCos(angleRadians, s, c);
    const float omc = 1.0f - c;
    const float kx = k.x;
    const float ky = k.y;
    const float kz = k.z;
    return Mat3{
        {c + kx * kx * omc, ky * kx * omc + kz * s, kz * kx * omc - ky * s},
        {kx * ky * omc - kz * s, c + ky * ky * omc, kz * ky * omc + kx * s},
        {kx * kz * omc + ky * s, ky * kz * omc - kx * s, c + kz * kz * omc}};
}

inline Quat QuatFromMat3(const Mat3& m) noexcept {
    const float m00 = m(0, 0);
    const float m11 = m(1, 1);
    const float m22 = m(2, 2);
    const float trace = m00 + m11 + m22;
    Quat q;
    if (trace > 0.0f) {
        const float s = Sqrt(trace + 1.0f) * 2.0f;
        q.w = 0.25f * s;
        q.x = (m(2, 1) - m(1, 2)) / s;
        q.y = (m(0, 2) - m(2, 0)) / s;
        q.z = (m(1, 0) - m(0, 1)) / s;
    } else if (m00 > m11 && m00 > m22) {
        const float s = Sqrt(Max(0.0f, 1.0f + m00 - m11 - m22)) * 2.0f;
        q.w = (m(2, 1) - m(1, 2)) / s;
        q.x = 0.25f * s;
        q.y = (m(0, 1) + m(1, 0)) / s;
        q.z = (m(0, 2) + m(2, 0)) / s;
    } else if (m11 > m22) {
        const float s = Sqrt(Max(0.0f, 1.0f + m11 - m00 - m22)) * 2.0f;
        q.w = (m(0, 2) - m(2, 0)) / s;
        q.x = (m(0, 1) + m(1, 0)) / s;
        q.y = 0.25f * s;
        q.z = (m(1, 2) + m(2, 1)) / s;
    } else {
        const float s = Sqrt(Max(0.0f, 1.0f + m22 - m00 - m11)) * 2.0f;
        q.w = (m(1, 0) - m(0, 1)) / s;
        q.x = (m(0, 2) + m(2, 0)) / s;
        q.y = (m(1, 2) + m(2, 1)) / s;
        q.z = 0.25f * s;
    }
    if (!NormalizeSafe(q)) {
        return Quat{};
    }
    return q;
}

inline bool Inverse(const Mat3& m, Mat3& out, float determinantEpsilon = 1e-12f) noexcept {
    const double a00 = static_cast<double>(m(0, 0));
    const double a01 = static_cast<double>(m(0, 1));
    const double a02 = static_cast<double>(m(0, 2));
    const double a10 = static_cast<double>(m(1, 0));
    const double a11 = static_cast<double>(m(1, 1));
    const double a12 = static_cast<double>(m(1, 2));
    const double a20 = static_cast<double>(m(2, 0));
    const double a21 = static_cast<double>(m(2, 1));
    const double a22 = static_cast<double>(m(2, 2));
    const double c00 = a11 * a22 - a12 * a21;
    const double c01 = -(a10 * a22 - a12 * a20);
    const double c02 = a10 * a21 - a11 * a20;
    const double det = a00 * c00 + a01 * c01 + a02 * c02;
    if (Abs(static_cast<float>(det)) < determinantEpsilon) {
        FTL_MA_WARN_AT("FTL-MA-03",
                       "Mat3 inverse failed: determinant near zero; output unchanged",
                       "Обращение Mat3 невозможно: определитель близок к нулю; выход не изменён");
        return false;
    }
    const double invDet = 1.0 / det;
    out.c[0] = Vec3{static_cast<float>((a11 * a22 - a12 * a21) * invDet),
                    static_cast<float>((a12 * a20 - a10 * a22) * invDet),
                    static_cast<float>((a10 * a21 - a11 * a20) * invDet)};
    out.c[1] = Vec3{static_cast<float>((a02 * a21 - a01 * a22) * invDet),
                    static_cast<float>((a00 * a22 - a02 * a20) * invDet),
                    static_cast<float>((a01 * a20 - a00 * a21) * invDet)};
    out.c[2] = Vec3{static_cast<float>((a01 * a12 - a02 * a11) * invDet),
                    static_cast<float>((a02 * a10 - a00 * a12) * invDet),
                    static_cast<float>((a00 * a11 - a01 * a10) * invDet)};
    return true;
}

// Rodrigues rotation formula: v*cos + (axis x v)*sin + axis*(axis.v)*(1-cos).
inline Vec3 Rodrigues(const Vec3& v, const Vec3& axis, float angleRadians) noexcept {
    Vec3 k = axis;
    if (!NormalizeSafe(k)) {
        return v;
    }
    float s = 0.0f;
    float c = 0.0f;
    SinCos(angleRadians, s, c);
    return v * c + Cross(k, v) * s + k * (Dot(k, v) * (1.0f - c));
}

inline bool GramSchmidt(const Vec3& v0, const Vec3& v1, const Vec3& v2,
                        Vec3& out0, Vec3& out1, Vec3& out2) noexcept {
    if (!IsFinite(v0) || !IsFinite(v1) || !IsFinite(v2)) {
        FTL_MA_WARN_AT("FTL-MA-02",
                       "GramSchmidt received non-finite input; returning zero basis",
                       "GramSchmidt получил не-конечные данные; возвращён нулевой базис");
        out0 = Vec3{};
        out1 = Vec3{};
        out2 = Vec3{};
        return false;
    }
    Vec3 u0 = v0;
    if (!NormalizeSafe(u0)) {
        out0 = Vec3{};
        out1 = Vec3{};
        out2 = Vec3{};
        return false;
    }
    Vec3 u1 = v1 - u0 * Dot(v1, u0);
    if (!NormalizeSafe(u1)) {
        FTL_MA_WARN_AT("FTL-MA-04",
                       "GramSchmidt input vectors are collinear; returning zero basis",
                       "Входные векторы GramSchmidt коллинеарны; возвращён нулевой базис");
        out0 = Vec3{};
        out1 = Vec3{};
        out2 = Vec3{};
        return false;
    }
    Vec3 u2 = v2 - u0 * Dot(v2, u0) - u1 * Dot(v2, u1);
    if (!NormalizeSafe(u2)) {
        FTL_MA_WARN_AT("FTL-MA-04",
                       "GramSchmidt third vector is coplanar; returning zero basis",
                       "Третий вектор GramSchmidt компланарен; возвращён нулевой базис");
        out0 = Vec3{};
        out1 = Vec3{};
        out2 = Vec3{};
        return false;
    }
    out0 = u0;
    out1 = u1;
    out2 = u2;
    return true;
}

// 4x4 matrix (column-major, 32-byte aligned) / матрица 4x4 (по столбцам).
struct alignas(32) Mat4 {
    Vec4 c[4];

    constexpr Mat4() noexcept : c{Vec4{}, Vec4{}, Vec4{}, Vec4{}} {}
    constexpr Mat4(const Vec4& c0, const Vec4& c1, const Vec4& c2, const Vec4& c3) noexcept
        : c{c0, c1, c2, c3} {}

    constexpr Vec4& Col(int index) noexcept { return c[index]; }
    constexpr const Vec4& Col(int index) const noexcept { return c[index]; }
    constexpr float& operator()(int row, int col) noexcept { return c[col][row]; }
    constexpr float operator()(int row, int col) const noexcept { return c[col][row]; }
    constexpr Vec4& operator[](int col) noexcept { return c[col]; }
    constexpr const Vec4& operator[](int col) const noexcept { return c[col]; }

    static constexpr Mat4 Zero() noexcept { return Mat4{}; }
    static constexpr Mat4 Identity() noexcept {
        return Mat4{{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f},
                    {0.0f, 0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
    }
    static constexpr Mat4 Make(const Vec4& c0, const Vec4& c1, const Vec4& c2,
                               const Vec4& c3) noexcept {
        return Mat4{c0, c1, c2, c3};
    }
    static constexpr Mat4 Translate(const Vec3& t) noexcept {
        return Mat4{{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f},
                    {0.0f, 0.0f, 1.0f, 0.0f}, {t.x, t.y, t.z, 1.0f}};
    }
    static constexpr Mat4 Scale(const Vec3& s) noexcept {
        return Mat4{{s.x, 0.0f, 0.0f, 0.0f}, {0.0f, s.y, 0.0f, 0.0f},
                    {0.0f, 0.0f, s.z, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
    }
    static Mat4 Rotate(const Quat& q) noexcept {
        const Mat3 r = core::FromQuat(q);
        return Mat4{{r.c[0].x, r.c[0].y, r.c[0].z, 0.0f},
                    {r.c[1].x, r.c[1].y, r.c[1].z, 0.0f},
                    {r.c[2].x, r.c[2].y, r.c[2].z, 0.0f},
                    {0.0f, 0.0f, 0.0f, 1.0f}};
    }
};

inline constexpr Mat4 Mat4Make(const Vec4& c0, const Vec4& c1, const Vec4& c2,
                               const Vec4& c3) noexcept {
    return Mat4{c0, c1, c2, c3};
}

inline constexpr Mat4 operator*(const Mat4& a, const Mat4& b) noexcept {
    Mat4 result;
    for (int col = 0; col < 4; ++col) {
        const Vec4 bc = b.c[col];
        Vec4 out;
        for (int row = 0; row < 4; ++row) {
            const float t0 = a(row, 0) * bc.x;
            const float t1 = a(row, 1) * bc.y;
            const float t2 = a(row, 2) * bc.z;
            const float t3 = a(row, 3) * bc.w;
            out[row] = ((t0 + t1) + t2) + t3;
        }
        result.c[col] = out;
    }
    return result;
}

inline constexpr Mat4 Multiply(const Mat4& a, const Mat4& b) noexcept {
    return a * b;
}

inline constexpr Vec4 Transform(const Mat4& m, const Vec4& v) noexcept {
    Vec4 out;
    for (int row = 0; row < 4; ++row) {
        out[row] = ((m(row, 0) * v.x + m(row, 1) * v.y) + m(row, 2) * v.z) + m(row, 3) * v.w;
    }
    return out;
}

inline constexpr Vec3 TransformPoint(const Mat4& m, const Vec3& p) noexcept {
    Vec3 out;
    for (int row = 0; row < 3; ++row) {
        out[row] = ((m(row, 0) * p.x + m(row, 1) * p.y) + m(row, 2) * p.z) + m(row, 3);
    }
    return out;
}

inline constexpr Vec3 TransformVector(const Mat4& m, const Vec3& v) noexcept {
    Vec3 out;
    for (int row = 0; row < 3; ++row) {
        out[row] = (m(row, 0) * v.x + m(row, 1) * v.y) + m(row, 2) * v.z;
    }
    return out;
}

inline constexpr Mat4 Transpose(const Mat4& m) noexcept {
    return Mat4{
        {m(0, 0), m(0, 1), m(0, 2), m(0, 3)},
        {m(1, 0), m(1, 1), m(1, 2), m(1, 3)},
        {m(2, 0), m(2, 1), m(2, 2), m(2, 3)},
        {m(3, 0), m(3, 1), m(3, 2), m(3, 3)}};
}

inline constexpr float Determinant(const Mat4& m) noexcept {
    const double a00 = static_cast<double>(m(0, 0));
    const double a01 = static_cast<double>(m(1, 0));
    const double a02 = static_cast<double>(m(2, 0));
    const double a03 = static_cast<double>(m(3, 0));
    const double a10 = static_cast<double>(m(0, 1));
    const double a11 = static_cast<double>(m(1, 1));
    const double a12 = static_cast<double>(m(2, 1));
    const double a13 = static_cast<double>(m(3, 1));
    const double a20 = static_cast<double>(m(0, 2));
    const double a21 = static_cast<double>(m(1, 2));
    const double a22 = static_cast<double>(m(2, 2));
    const double a23 = static_cast<double>(m(3, 2));
    const double a30 = static_cast<double>(m(0, 3));
    const double a31 = static_cast<double>(m(1, 3));
    const double a32 = static_cast<double>(m(2, 3));
    const double a33 = static_cast<double>(m(3, 3));
    const double d0 = a11 * (a22 * a33 - a23 * a32) - a12 * (a21 * a33 - a23 * a31) +
                      a13 * (a21 * a32 - a22 * a31);
    const double d1 = a10 * (a22 * a33 - a23 * a32) - a12 * (a20 * a33 - a23 * a30) +
                      a13 * (a20 * a32 - a22 * a30);
    const double d2 = a10 * (a21 * a33 - a23 * a31) - a11 * (a20 * a33 - a23 * a30) +
                      a13 * (a20 * a31 - a21 * a30);
    const double d3 = a10 * (a21 * a32 - a22 * a31) - a11 * (a20 * a32 - a22 * a30) +
                      a12 * (a20 * a31 - a21 * a30);
    return static_cast<float>(a00 * d0 - a01 * d1 + a02 * d2 - a03 * d3);
}

// General inverse via cofactors/adjugate in double. Returns false if |det| < eps.
inline bool Inverse(const Mat4& m, Mat4& out, float determinantEpsilon = 1e-12f) noexcept {
    if (!IsFinite(m.c[0]) || !IsFinite(m.c[1]) || !IsFinite(m.c[2]) || !IsFinite(m.c[3])) {
        FTL_MA_WARN_AT("FTL-MA-02",
                       "Mat4 inverse received non-finite matrix; output unchanged",
                       "Обращение Mat4 получило не-конечную матрицу; выход не изменён");
        return false;
    }
    double a[4][4];
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            a[row][col] = static_cast<double>(m(row, col));
        }
    }
    double cof[4][4];
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            double minor[3][3];
            int mi = 0;
            for (int rr = 0; rr < 4; ++rr) {
                if (rr == row) {
                    continue;
                }
                int mj = 0;
                for (int cc = 0; cc < 4; ++cc) {
                    if (cc == col) {
                        continue;
                    }
                    minor[mi][mj] = a[rr][cc];
                    ++mj;
                }
                ++mi;
            }
            const double det3 =
                minor[0][0] * (minor[1][1] * minor[2][2] - minor[1][2] * minor[2][1]) -
                minor[0][1] * (minor[1][0] * minor[2][2] - minor[1][2] * minor[2][0]) +
                minor[0][2] * (minor[1][0] * minor[2][1] - minor[1][1] * minor[2][0]);
            cof[row][col] = ((row + col) & 1) != 0 ? -det3 : det3;
        }
    }
    double det = 0.0;
    for (int col = 0; col < 4; ++col) {
        det += a[0][col] * cof[0][col];
    }
    if (Abs(static_cast<float>(det)) < determinantEpsilon) {
        FTL_MA_WARN_AT("FTL-MA-03",
                       "Mat4 inverse failed: determinant near zero; output unchanged",
                       "Обращение Mat4 невозможно: определитель близок к нулю; выход не изменён");
        return false;
    }
    const double invDet = 1.0 / det;
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            out.c[col][row] = static_cast<float>(cof[col][row] * invDet);
        }
    }
    return true;
}

inline Mat4 LookAt(const Vec3& eye, const Vec3& target, const Vec3& up) noexcept {
    if (!IsFinite(eye) || !IsFinite(target) || !IsFinite(up)) {
        FTL_MA_WARN_AT("FTL-MA-02",
                       "LookAt received non-finite input; returning identity",
                       "LookAt получил не-конечные данные; возвращён identity");
        return Mat4::Identity();
    }
    Vec3 forward = target - eye;
    if (!NormalizeSafe(forward)) {
        FTL_MA_WARN_AT("FTL-MA-01",
                       "LookAt eye and target coincide; returning identity",
                       "LookAt: глаз и цель совпадают; возвращён identity");
        return Mat4::Identity();
    }
    Vec3 right = Cross(forward, up);
    if (!NormalizeSafe(right)) {
        const Vec3 altUp = Abs(forward.z) < 0.9f ? Vec3{0.0f, 0.0f, 1.0f} : Vec3{0.0f, 1.0f, 0.0f};
        right = Cross(forward, altUp);
        if (!NormalizeSafe(right)) {
            FTL_MA_WARN_AT("FTL-MA-04",
                           "LookAt up vector is parallel to view direction; returning identity",
                           "Вектор up в LookAt параллелен направлению взгляда; возвращён identity");
            return Mat4::Identity();
        }
    }
    Vec3 trueUp = Cross(right, forward);
    if (!NormalizeSafe(trueUp)) {
        FTL_MA_WARN_AT("FTL-MA-04",
                       "LookAt basis degenerated; returning identity",
                       "Базис LookAt вырожден; возвращён identity");
        return Mat4::Identity();
    }
    return Mat4{
        {right.x, trueUp.x, -forward.x, 0.0f},
        {right.y, trueUp.y, -forward.y, 0.0f},
        {right.z, trueUp.z, -forward.z, 0.0f},
        {-Dot(right, eye), -Dot(trueUp, eye), Dot(forward, eye), 1.0f}};
}

// Finite reverse-Z perspective: near -> NDC z = 1, far -> NDC z = 0.
inline Mat4 PerspectiveReverseZ(float fovYRadians, float aspect, float nearPlane,
                                float farPlane) noexcept {
    if (!IsFinite(fovYRadians) || !IsFinite(aspect) || !IsFinite(nearPlane) ||
        !IsFinite(farPlane) || fovYRadians <= 0.0f || fovYRadians >= kPi || aspect <= 0.0f ||
        nearPlane <= 0.0f || farPlane <= nearPlane) {
        FTL_MA_WARN_AT("FTL-MA-09",
                       "PerspectiveReverseZ received invalid parameters; returning identity",
                       "PerspectiveReverseZ получил некорректные параметры; возвращён identity");
        return Mat4::Identity();
    }
    const float f = 1.0f / (Sin(fovYRadians * 0.5f) / Cos(fovYRadians * 0.5f));
    Mat4 m{};
    m(0, 0) = f / aspect;
    m(1, 1) = f;
    m(2, 2) = nearPlane / (farPlane - nearPlane);
    m(2, 3) = (nearPlane * farPlane) / (farPlane - nearPlane);
    m(3, 2) = -1.0f;
    m(3, 3) = 0.0f;
    return m;
}

// Infinite reverse-Z perspective: near -> NDC z = 1, z -> -inf maps to 0.
inline Mat4 PerspectiveReverseZInfinite(float fovYRadians, float aspect,
                                        float nearPlane) noexcept {
    if (!IsFinite(fovYRadians) || !IsFinite(aspect) || !IsFinite(nearPlane) ||
        fovYRadians <= 0.0f || fovYRadians >= kPi || aspect <= 0.0f || nearPlane <= 0.0f) {
        FTL_MA_WARN_AT("FTL-MA-09",
                       "PerspectiveReverseZInfinite received invalid parameters; returning identity",
                       "PerspectiveReverseZInfinite получил некорректные параметры; возвращён identity");
        return Mat4::Identity();
    }
    const float f = 1.0f / (Sin(fovYRadians * 0.5f) / Cos(fovYRadians * 0.5f));
    Mat4 m{};
    m(0, 0) = f / aspect;
    m(1, 1) = f;
    m(2, 2) = 0.0f;
    m(2, 3) = nearPlane;
    m(3, 2) = -1.0f;
    m(3, 3) = 0.0f;
    return m;
}

// Convenience overload for an infinite far plane.
inline Mat4 PerspectiveReverseZ(float fovYRadians, float aspect, float nearPlane) noexcept {
    return PerspectiveReverseZInfinite(fovYRadians, aspect, nearPlane);
}

// Orthographic reverse-Z: z_view = -near -> 1, z_view = -far -> 0.
inline Mat4 Ortho(float left, float right, float bottom, float top, float nearZ,
                  float farZ) noexcept {
    if (!IsFinite(left) || !IsFinite(right) || !IsFinite(bottom) || !IsFinite(top) ||
        !IsFinite(nearZ) || !IsFinite(farZ) || right <= left || top <= bottom ||
        nearZ >= farZ) {
        FTL_MA_WARN_AT("FTL-MA-09",
                       "Ortho received invalid parameters; returning identity",
                       "Ortho получил некорректные параметры; возвращён identity");
        return Mat4::Identity();
    }
    const float invW = 1.0f / (right - left);
    const float invH = 1.0f / (top - bottom);
    const float invD = 1.0f / (farZ - nearZ);
    return Mat4{
        {2.0f * invW, 0.0f, 0.0f, 0.0f},
        {0.0f, 2.0f * invH, 0.0f, 0.0f},
        {0.0f, 0.0f, invD, 0.0f},
        {-(right + left) * invW, -(top + bottom) * invH, farZ * invD, 1.0f}};
}

// TRS decomposition: M = T * R * S with column vectors. No shear policy:
// returns false on shear, perspective, zero scale or non-finite input.
// Negative determinant is assigned to scale.x.
inline bool DecomposeTRS(const Mat4& m, Vec3& translation, Quat& rotation, Vec3& scale,
                         float shearTolerance = 1e-4f) noexcept {
    if (!IsFinite(m.c[0]) || !IsFinite(m.c[1]) || !IsFinite(m.c[2]) || !IsFinite(m.c[3])) {
        FTL_MA_WARN_AT("FTL-MA-02",
                       "DecomposeTRS received non-finite matrix",
                       "DecomposeTRS получил не-конечную матрицу");
        return false;
    }
    if (Abs(m(3, 0)) > 1e-5f || Abs(m(3, 1)) > 1e-5f || Abs(m(3, 2)) > 1e-5f ||
        Abs(m(3, 3) - 1.0f) > 1e-5f) {
        FTL_MA_WARN_AT("FTL-MA-08",
                       "DecomposeTRS rejected non-affine/perspective matrix",
                       "DecomposeTRS отклонил не-аффинную/перспективную матрицу");
        return false;
    }
    Vec3 c0{m(0, 0), m(1, 0), m(2, 0)};
    Vec3 c1{m(0, 1), m(1, 1), m(2, 1)};
    Vec3 c2{m(0, 2), m(1, 2), m(2, 2)};
    float sx = Length(c0);
    float sy = Length(c1);
    float sz = Length(c2);
    if (!(sx > 1e-12f) || !(sy > 1e-12f) || !(sz > 1e-12f)) {
        FTL_MA_WARN_AT("FTL-MA-08",
                       "DecomposeTRS rejected zero-scale matrix",
                       "DecomposeTRS отклонил матрицу с нулевым масштабом");
        return false;
    }
    const float det3 = Dot(c0, Cross(c1, c2));
    if (det3 < 0.0f) {
        sx = -sx;
    }
    Vec3 r0 = c0 / sx;
    Vec3 r1 = c1 / sy;
    Vec3 r2 = c2 / sz;
    if (Abs(Dot(r0, r1)) > shearTolerance || Abs(Dot(r0, r2)) > shearTolerance ||
        Abs(Dot(r1, r2)) > shearTolerance) {
        FTL_MA_WARN_AT("FTL-MA-08",
                       "DecomposeTRS rejected matrix with shear",
                       "DecomposeTRS отклонил матрицу со сдвигом (shear)");
        return false;
    }
    const Mat3 rot = Mat3::Make(r0, r1, r2);
    translation = Vec3{m(0, 3), m(1, 3), m(2, 3)};
    rotation = QuatFromMat3(rot);
    scale = Vec3{sx, sy, sz};
    return true;
}

inline constexpr void Mat4Batch::Set(Size lane, const Mat4& matrix) noexcept {
    const Size index = lane & 7u;
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            m[col * 4 + row][index] = matrix(row, col);
        }
    }
}

inline constexpr Mat4 Mat4Batch::Get(Size lane) const noexcept {
    const Size index = lane & 7u;
    Mat4 matrix;
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            matrix(row, col) = m[col * 4 + row][index];
        }
    }
    return matrix;
}

using core::Mat4Batch;

// Dual quaternion: real + epsilon * dual. Unit real => rigid transform.
// Transform composition (A * B) applies B first, then A.
// Convention: dual = 0.5 * (t, 0) * real; point transform is
// RotateVector(real, p) + 2 * (dual * conjugate(real)).xyz.
// Дуальный кватернион: real + epsilon * dual; композиция (A*B) применяет B,
// затем A; dual = 0.5 * (t,0) * real; точка: поворот + перенос.
struct alignas(16) DualQuat {
    Quat Real;
    Quat Dual;

    constexpr DualQuat() noexcept : Real{}, Dual{0.0f, 0.0f, 0.0f, 0.0f} {}
    constexpr DualQuat(const Quat& realIn, const Quat& dualIn) noexcept
        : Real(realIn), Dual(dualIn) {}
};

inline constexpr float Dot(const DualQuat& a, const DualQuat& b) noexcept {
    return Dot(a.Real, b.Real);
}

inline DualQuat FromRigidTransform(const Quat& rotationIn, const Vec3& translation) noexcept {
    Quat rotation = rotationIn;
    if (!NormalizeSafe(rotation)) {
        return DualQuat{};
    }
    const Quat tQuat{translation.x, translation.y, translation.z, 0.0f};
    Quat dual = Hamilton(tQuat, rotation);
    dual = dual * 0.5f;
    return DualQuat{rotation, dual};
}

inline constexpr DualQuat operator*(const DualQuat& a, const DualQuat& b) noexcept {
    return DualQuat{
        Hamilton(a.Real, b.Real),
        Hamilton(a.Real, b.Dual) + Hamilton(a.Dual, b.Real)};
}

inline bool NormalizeSafe(DualQuat& dq, float lengthSqEpsilon = kNormalizeEpsilon) noexcept {
    const float rawNormSq = Dot(dq.Real, dq.Real);
    const bool finiteReal = IsFinite(dq.Real.x) && IsFinite(dq.Real.y) &&
                            IsFinite(dq.Real.z) && IsFinite(dq.Real.w);
    const bool finiteDual = IsFinite(dq.Dual.x) && IsFinite(dq.Dual.y) &&
                            IsFinite(dq.Dual.z) && IsFinite(dq.Dual.w);
    const float maxAbs = Max(Max(Abs(dq.Real.x), Abs(dq.Real.y)),
                             Max(Abs(dq.Real.z), Abs(dq.Real.w)));
    if (!finiteReal || !finiteDual || !(maxAbs > 0.0f) ||
        (IsFinite(rawNormSq) && rawNormSq <= lengthSqEpsilon)) {
        FTL_MA_WARN_AT("FTL-MA-01",
                       "NormalizeSafe(DualQuat) received zero, tiny or non-finite value; returning identity",
                       "NormalizeSafe(DualQuat) получил нулевое, малое или не-конечное значение; возвращён identity");
        dq = DualQuat{};
        return false;
    }
    Quat real{};
    Quat dual{};
    if (!IsFinite(rawNormSq)) {
        const Quat scaledReal{dq.Real.x / maxAbs, dq.Real.y / maxAbs, dq.Real.z / maxAbs,
                              dq.Real.w / maxAbs};
        const Quat scaledDual{dq.Dual.x / maxAbs, dq.Dual.y / maxAbs, dq.Dual.z / maxAbs,
                              dq.Dual.w / maxAbs};
        const float invNorm = 1.0f / Sqrt(Dot(scaledReal, scaledReal));
        real = scaledReal * invNorm;
        dual = scaledDual * invNorm;
    } else {
        const float invNorm = 1.0f / Sqrt(rawNormSq);
        real = dq.Real * invNorm;
        dual = dq.Dual * invNorm;
    }
    if (!IsFinite(real.x) || !IsFinite(real.y) || !IsFinite(real.z) || !IsFinite(real.w) ||
        !IsFinite(dual.x) || !IsFinite(dual.y) || !IsFinite(dual.z) || !IsFinite(dual.w)) {
        FTL_MA_WARN_AT("FTL-MA-02",
                       "NormalizeSafe(DualQuat) overflowed during normalization; returning identity",
                       "NormalizeSafe(DualQuat) переполнился при нормализации; возвращён identity");
        dq = DualQuat{};
        return false;
    }
    // Orthogonalize dual part against real part in double: real . dual == 0.
    // Double projection/orthogonalization avoids float overflow for huge duals.
    const double rx = static_cast<double>(real.x);
    const double ry = static_cast<double>(real.y);
    const double rz = static_cast<double>(real.z);
    const double rw = static_cast<double>(real.w);
    const double dx = static_cast<double>(dual.x);
    const double dy = static_cast<double>(dual.y);
    const double dz = static_cast<double>(dual.z);
    const double dw = static_cast<double>(dual.w);
    const double projection = ((rx * dx + ry * dy) + rz * dz) + rw * dw;
    const double ox = dx - rx * projection;
    const double oy = dy - ry * projection;
    const double oz = dz - rz * projection;
    const double ow = dw - rw * projection;
    constexpr double kFloatMaxD = 3.4028234663852886e38;
    if (!(ox >= -kFloatMaxD && ox <= kFloatMaxD) ||
        !(oy >= -kFloatMaxD && oy <= kFloatMaxD) ||
        !(oz >= -kFloatMaxD && oz <= kFloatMaxD) ||
        !(ow >= -kFloatMaxD && ow <= kFloatMaxD)) {
        FTL_MA_WARN_AT("FTL-MA-02",
                       "NormalizeSafe(DualQuat) dual orthogonalization overflowed float; returning identity",
                       "Ортогонализация dual в NormalizeSafe(DualQuat) переполнила float; возвращён identity");
        dq = DualQuat{};
        return false;
    }
    const Quat orthoDual{static_cast<float>(ox), static_cast<float>(oy),
                         static_cast<float>(oz), static_cast<float>(ow)};
    if (!IsFinite(orthoDual.x) || !IsFinite(orthoDual.y) || !IsFinite(orthoDual.z) ||
        !IsFinite(orthoDual.w)) {
        FTL_MA_WARN_AT("FTL-MA-02",
                       "NormalizeSafe(DualQuat) produced a non-finite dual; returning identity",
                       "NormalizeSafe(DualQuat) получил не-конечный dual; возвращён identity");
        dq = DualQuat{};
        return false;
    }
    dq.Real = real;
    dq.Dual = orthoDual;
    return true;
}

inline constexpr Vec3 Translation(const DualQuat& dq) noexcept {
    const Quat qInv = Conjugate(dq.Real);
    const Quat t = Hamilton(dq.Dual, qInv);
    return {2.0f * t.x, 2.0f * t.y, 2.0f * t.z};
}

inline Vec3 TransformPoint(const DualQuat& dq, const Vec3& point) noexcept {
    return RotateVector(dq.Real, point) + Translation(dq);
}

// Dual-quaternion linear blend (DLB) with antipodality handling.
// Weights are normalized to sum 1; real parts are sign-aligned to the pivot
// (largest weight) before blending, then the sum is renormalized. The result
// is rigid (unit real, orthogonal dual) and preserves volume/distance.
// Линейное смешивание дуальных кватернионов: веса нормируются, знаки
// выравниваются по опорному элементу, результат снова нормализуется и
// сохраняет жёсткость/объём (без масштабного схлопывания, как у DLB матриц).
inline DualQuat BlendDualQuat(const DualQuat* transforms, const float* weights,
                              Size count) noexcept {
    if (transforms == nullptr || weights == nullptr || count == 0) {
        FTL_MA_WARN_AT("FTL-MA-10",
                       "BlendDualQuat received empty input; returning identity",
                       "BlendDualQuat получил пустой ввод; возвращён identity");
        return DualQuat{};
    }
    Uint64 bestIndex = 0;
    float bestWeight = -1.0f;
    float totalWeight = 0.0f;
    for (Size i = 0; i < count; ++i) {
        if (weights[i] > bestWeight) {
            bestWeight = weights[i];
            bestIndex = static_cast<Uint64>(i);
        }
        totalWeight += weights[i];
    }
    if (!(totalWeight > 0.0f)) {
        FTL_MA_WARN_AT("FTL-MA-01",
                       "BlendDualQuat weights sum to zero or negative; returning identity",
                       "Сумма весов BlendDualQuat нулевая или отрицательная; возвращён identity");
        return DualQuat{};
    }
    const DualQuat pivot = transforms[static_cast<Size>(bestIndex)];
    float rx = 0.0f;
    float ry = 0.0f;
    float rz = 0.0f;
    float rw = 0.0f;
    float dx = 0.0f;
    float dy = 0.0f;
    float dz = 0.0f;
    float dw = 0.0f;
    for (Size i = 0; i < count; ++i) {
        DualQuat current = transforms[i];
        if (Dot(current.Real, pivot.Real) < 0.0f) {
            current.Real = -current.Real;
            current.Dual = -current.Dual;
        }
        const float w = weights[i];
        rx += current.Real.x * w;
        ry += current.Real.y * w;
        rz += current.Real.z * w;
        rw += current.Real.w * w;
        dx += current.Dual.x * w;
        dy += current.Dual.y * w;
        dz += current.Dual.z * w;
        dw += current.Dual.w * w;
    }
    const float invTotal = 1.0f / totalWeight;
    DualQuat result{Quat{rx * invTotal, ry * invTotal, rz * invTotal, rw * invTotal},
                    Quat{dx * invTotal, dy * invTotal, dz * invTotal, dw * invTotal}};
    if (!NormalizeSafe(result)) {
        return DualQuat{};
    }
    return result;
}

inline DualQuat BlendTwoDualQuat(const DualQuat& a, const DualQuat& b, float weightA,
                                 float weightB) noexcept {
    const DualQuat values[2] = {a, b};
    const float weights[2] = {weightA, weightB};
    return BlendDualQuat(values, weights, 2);
}


} // namespace core

// Public convenience aliases in ftl::ma / публичные псевдонимы в ftl::ma.
using core::Abs;
using core::FloatBits;
using core::FloatFromBits;
using core::IsZero;
using core::NegativeInfinity;
using core::NormalizedOr;
using core::PositiveInfinity;
using core::QuietNaN;
using core::SignBit;
using core::Translation;
using core::kDegToRad;
using core::kFloatEpsilon;
using core::kHalfPi;
using core::kInvLn2;
using core::kInvPi;
using core::kLn2;
using core::kNormalizeEpsilon;
using core::kPi;
using core::kQuarterPi;
using core::kRadToDeg;
using core::kSqrt2;
using core::kSqrtHalf;
using core::kTwoOverPi;
using core::kTwoPi;
using core::Acos;
using core::ApproxEqual;
using core::Asin;
using core::Atan;
using core::Atan2;
using core::BlendDualQuat;
using core::BlendTwoDualQuat;
using core::Clamp;
using core::Conjugate;
using core::Cos;
using core::Cross;
using core::DecomposeTRS;
using core::Determinant;
using core::Div;
using core::Dot;
using core::DualQuat;
using core::Exp;
using core::FastAcos;
using core::FastAsin;
using core::FastAtan2;
using core::FastCos;
using core::FastExp;
using core::FastLog;
using core::FastSin;
using core::FastSinCos;
using core::FromAxisAngle;
using core::FromEulerXYZ;
using core::FromQuat;
using core::FromRigidTransform;
using core::ToEuler;
using core::FromEuler;
using core::GramSchmidt;
using core::Hamilton;
using core::Inverse;
using core::IsDenormal;
using core::IsFinite;
using core::IsInf;
using core::IsNan;
using core::Length;
using core::LengthSq;
using core::Lerp;
using core::Log;
using core::LookAt;
using core::Mat3;
using core::Mat4;
using core::Mat4Batch;
using core::Mat4Make;
using core::Max;
using core::Min;
using core::Mul;
using core::Multiply;
using core::Nlerp;
using core::NormalizeSafe;
using core::Ortho;
using core::PerspectiveReverseZ;
using core::PerspectiveReverseZInfinite;
using core::Quat;
using core::QuatFromMat3;
using core::RayBatch;
using core::Reflect;
using core::Refract;
using core::Rodrigues;
using core::RodriguesMatrix;
using core::RotateVector;
using core::Rsqrt;
using core::Sin;
using core::SinCos;
using core::Slerp;
using core::Sqrt;
using core::ToEulerXYZ;
using core::Transform;
using core::TransformPoint;
using core::TransformVector;
using core::Transpose;
using core::Vec2;
using core::Vec3;
using core::Vec3Batch;
using core::Vec4;

} // namespace ftl::ma

#include "simd.hpp"
