#pragma once

// NumericLimits<T> without standard <limits>.
// NumericLimits<T> без стандартного <limits>.

#include "traits.hpp"
#include "types.hpp"

namespace ftl {

template <typename T, bool = IsIntegralV<T>>
struct NumericLimitsIntegral {
    static constexpr bool is_specialized = false;
    static constexpr bool is_integer = false;
    static constexpr bool is_signed = false;
    static constexpr bool is_exact = false;
    static constexpr int digits = 0;
    static constexpr T Min() noexcept { return T(); }
    static constexpr T Max() noexcept { return T(); }
    static constexpr T Lowest() noexcept { return T(); }
};

template <typename T>
struct NumericLimitsIntegral<T, true> {
    static constexpr Size Bits = sizeof(T) * 8;
    static constexpr bool is_specialized = true;
    static constexpr bool is_integer = true;
    static constexpr bool is_signed = IsSignedV<T>;
    static constexpr bool is_exact = true;
    static constexpr int digits = static_cast<int>(Bits) - (is_signed ? 1 : 0);
    static constexpr T Max() noexcept {
        if constexpr (IsSignedV<T>) {
            return static_cast<T>((~0ull) >> (64u - Bits + 1u));
        } else {
            return static_cast<T>(~0ull);
        }
    }
    static constexpr T Min() noexcept {
        if constexpr (IsSignedV<T>) {
            return static_cast<T>(-Max() - 1);
        } else {
            return T(0);
        }
    }
    static constexpr T Lowest() noexcept { return Min(); }
};

template <>
struct NumericLimitsIntegral<bool, true> {
    static constexpr bool is_specialized = true;
    static constexpr bool is_integer = true;
    static constexpr bool is_signed = false;
    static constexpr bool is_exact = true;
    static constexpr int digits = 1;
    static constexpr bool Min() noexcept { return false; }
    static constexpr bool Max() noexcept { return true; }
    static constexpr bool Lowest() noexcept { return false; }
};

template <typename T, bool = IsFloatingPointV<T>>
struct NumericLimitsFloating {
    static constexpr bool is_specialized = false;
    static constexpr bool is_integer = false;
    static constexpr bool is_signed = false;
    static constexpr int digits = 0;
    static constexpr T Min() noexcept { return T(); }
    static constexpr T Max() noexcept { return T(); }
    static constexpr T Lowest() noexcept { return T(); }
    static constexpr T Epsilon() noexcept { return T(); }
    static constexpr T Infinity() noexcept { return T(); }
    static constexpr T QuietNaN() noexcept { return T(); }
};

template <>
struct NumericLimitsFloating<float, true> {
    static constexpr bool is_specialized = true;
    static constexpr bool is_integer = false;
    static constexpr bool is_signed = true;
    static constexpr int digits = __FLT_MANT_DIG__;
    static constexpr float Min() noexcept { return __FLT_MIN__; }
    static constexpr float Max() noexcept { return __FLT_MAX__; }
    static constexpr float Lowest() noexcept { return -__FLT_MAX__; }
    static constexpr float Epsilon() noexcept { return __FLT_EPSILON__; }
    static constexpr float Infinity() noexcept { return __builtin_huge_valf(); }
    static constexpr float QuietNaN() noexcept { return __builtin_nanf(""); }
};

template <>
struct NumericLimitsFloating<double, true> {
    static constexpr bool is_specialized = true;
    static constexpr bool is_integer = false;
    static constexpr bool is_signed = true;
    static constexpr int digits = __DBL_MANT_DIG__;
    static constexpr double Min() noexcept { return __DBL_MIN__; }
    static constexpr double Max() noexcept { return __DBL_MAX__; }
    static constexpr double Lowest() noexcept { return -__DBL_MAX__; }
    static constexpr double Epsilon() noexcept { return __DBL_EPSILON__; }
    static constexpr double Infinity() noexcept { return __builtin_huge_val(); }
    static constexpr double QuietNaN() noexcept { return __builtin_nan(""); }
};

template <>
struct NumericLimitsFloating<long double, true> {
    static constexpr bool is_specialized = true;
    static constexpr bool is_integer = false;
    static constexpr bool is_signed = true;
    static constexpr int digits = __LDBL_MANT_DIG__;
    static constexpr long double Min() noexcept { return __LDBL_MIN__; }
    static constexpr long double Max() noexcept { return __LDBL_MAX__; }
    static constexpr long double Lowest() noexcept { return -__LDBL_MAX__; }
    static constexpr long double Epsilon() noexcept { return __LDBL_EPSILON__; }
    static constexpr long double Infinity() noexcept {
        return __builtin_huge_vall();
    }
    static constexpr long double QuietNaN() noexcept {
        return __builtin_nanl("");
    }
};

template <typename T>
struct NumericLimits
    : ConditionalT<IsIntegralV<T>, NumericLimitsIntegral<T>,
                   NumericLimitsFloating<T>> {
    using Type = T;
    static constexpr T min() noexcept { return NumericLimits::Min(); }
    static constexpr T max() noexcept { return NumericLimits::Max(); }
    static constexpr T lowest() noexcept { return NumericLimits::Lowest(); }
    static constexpr T epsilon() noexcept { return NumericLimits::Epsilon(); }
    static constexpr T infinity() noexcept { return NumericLimits::Infinity(); }
    static constexpr T quiet_NaN() noexcept { return NumericLimits::QuietNaN(); }
};

template <typename T>
struct NumericLimits<const T> : NumericLimits<T> {};
template <typename T>
struct NumericLimits<volatile T> : NumericLimits<T> {};
template <typename T>
struct NumericLimits<const volatile T> : NumericLimits<T> {};

// Provides integer/floating member names only for matching traits.
template <typename T>
constexpr T NumericMax() noexcept { return NumericLimits<T>::Max(); }
template <typename T>
constexpr T NumericMin() noexcept { return NumericLimits<T>::Min(); }
template <typename T>
constexpr T NumericLowest() noexcept { return NumericLimits<T>::Lowest(); }

} // namespace ftl
