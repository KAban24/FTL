#pragma once

// Checked string/data conversions: formatting, parsing, hex codecs.
// Проверяемые преобразования строк и данных: форматирование, разбор, hex.

#include "core/string.hpp"
#include "cstr.hpp"
#include "fmt.hpp"
#include "limits.hpp"
#include "memory.hpp"
#include "mt.hpp"
#include "traits.hpp"
#include "types.hpp"
#include "utility.hpp"

#if defined(__GNUC__) || defined(__clang__)
#define FTL_CONV_NOINLINE __attribute__((noinline))
#else
#define FTL_CONV_NOINLINE
#endif

namespace ftl::conv {

struct IntFormat {
    int Base = 10;           // 2..36
    bool Uppercase = false;  // digits A-Z and prefix letter
    bool Prefix = false;     // 0b / 0o / 0x for bases 2 / 8 / 16
};

struct FloatFormat {
    int Precision = 15;  // significant digits; fractional digits when Fixed
    bool Fixed = false;  // fixed-point with Precision digits after the dot
};

template <typename T>
struct Result {
    bool Ok = false;
    T Value{};
};

namespace detail {

template <typename T>
inline constexpr bool kAlwaysFalse = false;

template <typename T>
inline constexpr bool kIsNumericInt =
    ftl::IsIntegralV<T> &&
    !ftl::IsSameV<ftl::RemoveCvT<T>, bool> &&
    !ftl::IsSameV<ftl::RemoveCvT<T>, char>;

template <typename T>
inline constexpr bool kIsSignedNumericInt =
    kIsNumericInt<T> && ftl::IsSignedV<ftl::RemoveCvT<T>>;

template <typename T>
inline constexpr bool kIsUnsignedNumericInt =
    kIsNumericInt<T> && !ftl::IsSignedV<ftl::RemoveCvT<T>>;

inline constexpr bool IsAsciiSpace(char value) noexcept {
    return value == ' ' || value == '\t' || value == '\n' ||
           value == '\r' || value == '\f' || value == '\v';
}

inline constexpr int DigitValue(char value) noexcept {
    if (value >= '0' && value <= '9') {
        return static_cast<int>(value - '0');
    }
    if (value >= 'a' && value <= 'z') {
        return static_cast<int>(value - 'a') + 10;
    }
    if (value >= 'A' && value <= 'Z') {
        return static_cast<int>(value - 'A') + 10;
    }
    return -1;
}

inline constexpr int HexNibble(char value) noexcept {
    if (value >= '0' && value <= '9') {
        return static_cast<int>(value - '0');
    }
    if (value >= 'a' && value <= 'f') {
        return static_cast<int>(value - 'a') + 10;
    }
    if (value >= 'A' && value <= 'F') {
        return static_cast<int>(value - 'A') + 10;
    }
    return -1;
}

inline constexpr char kDigitPairs[] =
    "00010203040506070809"
    "10111213141516171819"
    "20212223242526272829"
    "30313233343536373839"
    "40414243444546474849"
    "50515253545556575859"
    "60616263646566676869"
    "70717273747576777879"
    "80818283848586878889"
    "90919293949596979899";

inline constexpr Uint64 kDecimalPowers[] = {
    1ULL,
    10ULL,
    100ULL,
    1000ULL,
    10000ULL,
    100000ULL,
    1000000ULL,
    10000000ULL,
    100000000ULL,
    1000000000ULL,
    10000000000ULL,
    100000000000ULL,
    1000000000000ULL,
    10000000000000ULL,
    100000000000000ULL,
    1000000000000000ULL,
    10000000000000000ULL,
    100000000000000000ULL,
    1000000000000000000ULL,
    10000000000000000000ULL,
};

inline Size DecimalDigits(Uint64 value) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    const unsigned bits = 64u - static_cast<unsigned>(
        __builtin_clzll(static_cast<unsigned long long>(value)));
#else
    unsigned bits = 0;
    Uint64 probe = value;
    while (probe != 0) {
        ++bits;
        probe >>= 1;
    }
#endif
    Size digits = static_cast<Size>((bits * 1233u) >> 12u);
    if (value >= kDecimalPowers[digits]) {
        ++digits;
    }
    return digits;
}

inline bool CopyFormatted(char* out, Size capacity, const char* text,
                          Size length, Size* outLength) noexcept {
    if (outLength != nullptr) {
        *outLength = length;
    }
    if (length == SizeMax || out == nullptr || capacity < length + 1u) {
        return false;
    }
    if (length != 0) {
        ftl::mem::Copy(out, text, length);
    }
    out[length] = '\0';
    return true;
}

inline bool WriteInteger(char* out, Size capacity, Uint64 magnitude,
                         bool negative, int base, bool uppercase, bool prefix,
                         Size* outLength) noexcept {
    if (base < 2 || base > 36) {
        if (outLength != nullptr) {
            *outLength = 0;
        }
        return false;
    }
    if (base == 10 && magnitude < 10000ULL) {
        Size digitCount = 0;
        if (magnitude < 100ULL) {
            digitCount = magnitude < 10ULL ? 1u : 2u;
        } else {
            digitCount = magnitude < 1000ULL ? 3u : 4u;
        }
        const Size signLength = negative ? 1u : 0u;
        const Size required = signLength + digitCount;
        if (outLength != nullptr) {
            *outLength = required;
        }
        if (out == nullptr || capacity < required + 1u) {
            return false;
        }
        out[required] = '\0';
        char* digitsOut = out + signLength;
        if (magnitude < 100ULL) {
            if (magnitude < 10ULL) {
                digitsOut[0] = static_cast<char>(
                    '0' + static_cast<int>(magnitude));
            } else {
                const Size index = static_cast<Size>(magnitude) * 2u;
                digitsOut[0] = kDigitPairs[index];
                digitsOut[1] = kDigitPairs[index + 1u];
            }
        } else {
            const Uint64 quotient = magnitude / 100u;
            const Size lowIndex = static_cast<Size>(
                magnitude - quotient * 100u) * 2u;
            if (quotient < 10u) {
                digitsOut[0] = static_cast<char>(
                    '0' + static_cast<int>(quotient));
                digitsOut[1] = kDigitPairs[lowIndex];
                digitsOut[2] = kDigitPairs[lowIndex + 1u];
            } else {
                const Size highIndex = static_cast<Size>(quotient) * 2u;
                digitsOut[0] = kDigitPairs[highIndex];
                digitsOut[1] = kDigitPairs[highIndex + 1u];
                digitsOut[2] = kDigitPairs[lowIndex];
                digitsOut[3] = kDigitPairs[lowIndex + 1u];
            }
        }
        if (negative) {
            out[0] = '-';
        }
        return true;
    }
    if (base == 10) {
        const Size digitCount =
            magnitude == 0u ? 1u : DecimalDigits(magnitude);
        const Size required = (negative ? 1u : 0u) + digitCount;
        if (outLength != nullptr) {
            *outLength = required;
        }
        if (out == nullptr || capacity < required + 1u) {
            return false;
        }
        char* const end = out + required;
        *end = '\0';
        char* cursor = end;
        Uint64 remaining = magnitude;
        if (remaining == 0u) {
            *--cursor = '0';
        } else {
            while (remaining >= 100u) {
                const Uint64 quotient = remaining / 100u;
                const Size pairIndex = static_cast<Size>(
                    remaining - quotient * 100u) * 2u;
                cursor -= 2;
                cursor[0] = kDigitPairs[pairIndex];
                cursor[1] = kDigitPairs[pairIndex + 1u];
                remaining = quotient;
            }
            if (remaining < 10u) {
                *--cursor = static_cast<char>(
                    '0' + static_cast<int>(remaining));
            } else {
                const Size pairIndex = static_cast<Size>(remaining) * 2u;
                cursor -= 2;
                cursor[0] = kDigitPairs[pairIndex];
                cursor[1] = kDigitPairs[pairIndex + 1u];
            }
        }
        if (negative) {
            out[0] = '-';
        }
        return true;
    }
    const char* digits = uppercase ? "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"
                                   : "0123456789abcdefghijklmnopqrstuvwxyz";
    char reversed[64];
    Size digitCount = 0;
    Uint64 remaining = magnitude;
    if (remaining == 0u) {
        reversed[digitCount++] = '0';
    } else {
        const Uint64 radix = static_cast<Uint64>(base);
        while (remaining != 0u) {
            reversed[digitCount++] =
                digits[static_cast<Size>(remaining % radix)];
            remaining /= radix;
        }
    }
    char prefixChars[2] = {'0', 'x'};
    Size prefixLength = 0;
    if (prefix) {
        if (base == 2) {
            prefixChars[1] = uppercase ? 'B' : 'b';
            prefixLength = 2;
        } else if (base == 8) {
            prefixChars[1] = uppercase ? 'O' : 'o';
            prefixLength = 2;
        } else if (base == 16) {
            prefixChars[1] = uppercase ? 'X' : 'x';
            prefixLength = 2;
        }
    }
    const Size signLength = negative ? 1u : 0u;
    const Size required = signLength + prefixLength + digitCount;
    if (required == SizeMax) {
        if (outLength != nullptr) {
            *outLength = 0;
        }
        return false;
    }
    if (outLength != nullptr) {
        *outLength = required;
    }
    if (out == nullptr || capacity < required + 1u) {
        return false;
    }
    Size position = 0;
    if (negative) {
        out[position++] = '-';
    }
    if (prefixLength != 0) {
        out[position++] = prefixChars[0];
        out[position++] = prefixChars[1];
    }
    while (digitCount != 0) {
        out[position++] = reversed[--digitCount];
    }
    out[position] = '\0';
    return true;
}

template <typename T>
inline bool WriteIntegerTyped(char* out, Size capacity, T value,
                              const IntFormat& format,
                              Size* outLength) noexcept {
    using Clean = ftl::RemoveCvT<T>;
    bool negative = false;
    Uint64 magnitude = 0;
    if constexpr (ftl::IsSignedV<Clean>) {
        const Int64 extended = static_cast<Int64>(value);
        if (extended < 0) {
            negative = true;
            magnitude =
                static_cast<Uint64>(-(extended + 1)) + 1u;
        } else {
            magnitude = static_cast<Uint64>(extended);
        }
    } else {
        magnitude = static_cast<Uint64>(value);
    }
    return WriteInteger(out, capacity, magnitude, negative, format.Base,
                        format.Uppercase, format.Prefix, outLength);
}

inline bool FormatFixedFloat(char* out, Size capacity, long double value,
                             int precision, Size* outLength) noexcept {
    if (precision < 0) {
        precision = 0;
    }
    if (precision > 18) {
        precision = 18;
    }
    const bool negative = ftl::fmt::detail::IsSignBit(value);
    if (ftl::fmt::detail::IsNan(value)) {
        const char* text = negative ? "-nan" : "nan";
        return CopyFormatted(out, capacity, text, negative ? 4u : 3u,
                             outLength);
    }
    if (ftl::fmt::detail::IsInf(value)) {
        const char* text = negative ? "-inf" : "inf";
        return CopyFormatted(out, capacity, text, negative ? 4u : 3u,
                             outLength);
    }
    const long double magnitude = negative ? -value : value;
    constexpr long double kTwoPow64 = 18446744073709551616.0L;
    Uint64 scale = 1u;
    for (int i = 0; i < precision; ++i) {
        scale *= 10u;
    }
    const bool smallMagnitude = magnitude < kTwoPow64;
    Uint64 integerPart = 0;
    Uint64 fractionPart = 0;
    Size integerDigits = 1;
    if (smallMagnitude) {
        integerPart = static_cast<Uint64>(magnitude);
        const long double fraction =
            magnitude - static_cast<long double>(integerPart);
        const long double scaled =
            fraction * static_cast<long double>(scale);
        fractionPart = static_cast<Uint64>(scaled + 0.5L);
        if (fractionPart >= scale) {
            fractionPart -= scale;
            if (integerPart != 0xffffffffffffffffull) {
                ++integerPart;
            }
        }
        Uint64 probe = integerPart;
        integerDigits = 1;
        while (probe >= 10u) {
            probe /= 10u;
            ++integerDigits;
        }
    } else {
        long double probe = magnitude;
        integerDigits = 0;
        while (probe >= 1.0L) {
            probe /= 10.0L;
            ++integerDigits;
        }
        if (integerDigits == 0) {
            integerDigits = 1;
        }
        fractionPart = 0;
    }
    const Size signLength = negative ? 1u : 0u;
    const Size fractionLength =
        precision > 0
            ? 1u + static_cast<Size>(precision)
            : 0u;
    const Size required = signLength + integerDigits + fractionLength;
    if (required == SizeMax) {
        if (outLength != nullptr) {
            *outLength = 0;
        }
        return false;
    }
    if (outLength != nullptr) {
        *outLength = required;
    }
    if (out == nullptr || capacity < required + 1u) {
        return false;
    }
    Size position = 0;
    if (negative) {
        out[position++] = '-';
    }
    if (smallMagnitude) {
        Uint64 divisor = 1u;
        for (Size i = 1; i < integerDigits; ++i) {
            divisor *= 10u;
        }
        Uint64 remaining = integerPart;
        for (Size i = 0; i < integerDigits; ++i) {
            const Uint64 digit = remaining / divisor;
            out[position++] = static_cast<char>('0' + static_cast<int>(digit));
            remaining -= digit * divisor;
            if (divisor > 1u) {
                divisor /= 10u;
            }
        }
    } else {
        long double divisor = 1.0L;
        for (Size i = 1; i < integerDigits; ++i) {
            divisor *= 10.0L;
        }
        long double remaining = magnitude;
        for (Size i = 0; i < integerDigits; ++i) {
            int digit = static_cast<int>(remaining / divisor);
            if (digit < 0) {
                digit = 0;
            } else if (digit > 9) {
                digit = 9;
            }
            out[position++] = static_cast<char>('0' + digit);
            remaining -= static_cast<long double>(digit) * divisor;
            if (i + 1u < integerDigits) {
                divisor /= 10.0L;
            }
        }
    }
    if (precision > 0) {
        out[position++] = '.';
        char fractionDigits[18];
        Uint64 remaining = fractionPart;
        for (int i = precision - 1; i >= 0; --i) {
            fractionDigits[i] = static_cast<char>('0' +
                                                  static_cast<int>(remaining % 10u));
            remaining /= 10u;
        }
        for (int i = 0; i < precision; ++i) {
            out[position++] = fractionDigits[i];
        }
    }
    out[position] = '\0';
    return true;
}

inline bool FormatFloatValue(char* out, Size capacity, float value,
                             const FloatFormat& format,
                             Size* outLength) noexcept {
    if (format.Fixed) {
        return FormatFixedFloat(out, capacity,
                                static_cast<long double>(value),
                                format.Precision, outLength);
    }
    char temporary[128];
    const Size length = ftl::fmt::FormatDouble(
        temporary, sizeof(temporary), static_cast<double>(value),
        format.Precision);
    return CopyFormatted(out, capacity, temporary, length, outLength);
}

inline bool FormatFloatValue(char* out, Size capacity, double value,
                             const FloatFormat& format,
                             Size* outLength) noexcept {
    if (format.Fixed) {
        return FormatFixedFloat(out, capacity,
                                static_cast<long double>(value),
                                format.Precision, outLength);
    }
    char temporary[128];
    const Size length = ftl::fmt::FormatDouble(
        temporary, sizeof(temporary), value, format.Precision);
    return CopyFormatted(out, capacity, temporary, length, outLength);
}

inline bool FormatFloatValue(char* out, Size capacity, long double value,
                             const FloatFormat& format,
                             Size* outLength) noexcept {
    if (format.Fixed) {
        return FormatFixedFloat(out, capacity, value, format.Precision,
                                outLength);
    }
    char temporary[128];
    const Size length = ftl::fmt::FormatLongDouble(
        temporary, sizeof(temporary), value, format.Precision);
    return CopyFormatted(out, capacity, temporary, length, outLength);
}

template <typename Formatter>
inline ::ftl::string BuildString(Formatter&& formatter) noexcept {
    char local[128];
    Size length = 0;
    if (formatter(local, static_cast<Size>(sizeof(local)), &length)) {
        return ::ftl::string(local, length);
    }
    Size required = 0;
    (void)formatter(nullptr, static_cast<Size>(0), &required);
    if (required == 0 || required == SizeMax) {
        return ::ftl::string();
    }
    char* temporary = static_cast<char*>(
        ::ftl::mt::alloc(required + 1u));
    if (temporary == nullptr) {
        return ::ftl::string();
    }
    ::ftl::string result;
    if (formatter(temporary, required + 1u, &length)) {
        result = ::ftl::string(temporary, length);
    }
    ::ftl::mt::dealloc(temporary);
    return result;
}

inline bool MatchTokenNoCase(const char* text, const char* token,
                             Size length) noexcept {
    for (Size i = 0; i < length; ++i) {
        char left = text[i];
        if (left >= 'A' && left <= 'Z') {
            left = static_cast<char>(left - 'A' + 'a');
        }
        if (left != token[i]) {
            return false;
        }
    }
    return true;
}

inline bool ParseIntegerMagnitude(const char* text, bool allowNegative,
                                  Uint64 limitPositive, Uint64 limitNegative,
                                  int base, bool allowWhitespace,
                                  const char** endPtr, Uint64& magnitudeOut,
                                  bool& negativeOut) noexcept {
    if (endPtr != nullptr) {
        *endPtr = text;
    }
    if (text == nullptr) {
        return false;
    }
    if (base != 0 && (base < 2 || base > 36)) {
        return false;
    }
    const char* cursor = text;
    if (allowWhitespace) {
        while (IsAsciiSpace(*cursor)) {
            ++cursor;
        }
    }
    bool negative = false;
    if (*cursor == '+' || *cursor == '-') {
        negative = *cursor == '-';
        ++cursor;
    }
    if (negative && !allowNegative) {
        if (endPtr != nullptr) {
            *endPtr = cursor;
        }
        return false;
    }
    if (*cursor == '\0') {
        if (endPtr != nullptr) {
            *endPtr = cursor;
        }
        return false;
    }
    int effectiveBase = base;
    if (effectiveBase == 0) {
        if (cursor[0] == '0' &&
            (cursor[1] == 'x' || cursor[1] == 'X')) {
            effectiveBase = 16;
            cursor += 2;
        } else if (cursor[0] == '0' &&
                   (cursor[1] == 'b' || cursor[1] == 'B')) {
            effectiveBase = 2;
            cursor += 2;
        } else if (cursor[0] == '0' &&
                   (cursor[1] == 'o' || cursor[1] == 'O')) {
            effectiveBase = 8;
            cursor += 2;
        } else if (cursor[0] == '0') {
            effectiveBase = 8;
        } else {
            effectiveBase = 10;
        }
    } else if (effectiveBase == 16 && cursor[0] == '0' &&
               (cursor[1] == 'x' || cursor[1] == 'X')) {
        cursor += 2;
    } else if (effectiveBase == 2 && cursor[0] == '0' &&
               (cursor[1] == 'b' || cursor[1] == 'B')) {
        cursor += 2;
    } else if (effectiveBase == 8 && cursor[0] == '0' &&
               (cursor[1] == 'o' || cursor[1] == 'O')) {
        cursor += 2;
    }
    const Uint64 limit = negative ? limitNegative : limitPositive;
    const Uint64 radix = static_cast<Uint64>(effectiveBase);
    Uint64 accumulator = 0;
    bool sawDigit = false;
    for (;;) {
        const int digit = DigitValue(*cursor);
        if (digit < 0 || digit >= effectiveBase) {
            break;
        }
        sawDigit = true;
        const Uint64 digitValue = static_cast<Uint64>(digit);
        if (digitValue > limit ||
            accumulator > (limit - digitValue) / radix) {
            if (endPtr != nullptr) {
                *endPtr = cursor;
            }
            return false;
        }
        accumulator = accumulator * radix + digitValue;
        ++cursor;
    }
    if (!sawDigit) {
        if (endPtr != nullptr) {
            *endPtr = cursor;
        }
        return false;
    }
    if (allowWhitespace) {
        while (IsAsciiSpace(*cursor)) {
            ++cursor;
        }
    }
    if (*cursor != '\0') {
        if (endPtr != nullptr) {
            *endPtr = cursor;
        }
        return false;
    }
    if (endPtr != nullptr) {
        *endPtr = cursor;
    }
    magnitudeOut = accumulator;
    negativeOut = negative;
    return true;
}

template <typename Clean>
FTL_CONV_NOINLINE bool ParseDecimalTail(const char*& cursor,
                                        Uint64& accumulator, bool negative,
                                        Uint64 positiveMax,
                                        Uint64 negativeMax) noexcept {
    const Uint64 limit = negative ? negativeMax : positiveMax;
    const Uint64 cutoff = limit / 10u;
    const Uint64 cutLast = limit % 10u;
    for (;;) {
        const unsigned digit = static_cast<unsigned>(
            static_cast<unsigned char>(*cursor) -
            static_cast<unsigned char>('0'));
        if (digit > 9u) {
            break;
        }
        if (accumulator > cutoff ||
            (accumulator == cutoff && digit > cutLast)) {
            return false;
        }
        accumulator = accumulator * 10u + digit;
        ++cursor;
    }
    return true;
}

template <typename Clean>
inline bool ParseSignedDecimalStrict(const char* text, Clean* out) noexcept {
    if (text == nullptr) {
        return false;
    }
    const Uint64 positiveMax =
        static_cast<Uint64>(ftl::NumericLimits<Clean>::Max());
    const Uint64 negativeMax = positiveMax + 1u;
    const char* cursor = text;
    bool negative = false;
    if (*cursor == '+' || *cursor == '-') {
        negative = *cursor == '-';
        ++cursor;
    }
    if (*cursor < '0' || *cursor > '9') {
        return false;
    }
    while (*cursor == '0') {
        ++cursor;
    }
    Uint64 accumulator = 0;
    Size digits = 0;
    for (; digits < 18u; ++digits) {
        const unsigned digit = static_cast<unsigned>(
            static_cast<unsigned char>(*cursor) -
            static_cast<unsigned char>('0'));
        if (digit > 9u) {
            break;
        }
        accumulator = accumulator * 10u + digit;
        ++cursor;
    }
    if (digits == 18u) {
        const unsigned digit = static_cast<unsigned>(
            static_cast<unsigned char>(*cursor) -
            static_cast<unsigned char>('0'));
        if (digit <= 9u &&
            !ParseDecimalTail<Clean>(cursor, accumulator, negative,
                                     positiveMax, negativeMax)) {
            return false;
        }
    }
    const Uint64 limit = negative ? negativeMax : positiveMax;
    if (*cursor != '\0' || accumulator > limit) {
        return false;
    }
    Clean parsed = static_cast<Clean>(0);
    if (negative) {
        if (accumulator == negativeMax) {
            parsed = ftl::NumericLimits<Clean>::Min();
        } else {
            parsed = static_cast<Clean>(
                -static_cast<Clean>(accumulator));
        }
    } else {
        parsed = static_cast<Clean>(accumulator);
    }
    *out = parsed;
    return true;
}

template <typename T>
inline bool ParseFloatValue(const char* text, T* out, bool allowWhitespace,
                            const char** endPtr) noexcept {
    if (endPtr != nullptr) {
        *endPtr = text;
    }
    if (out == nullptr || text == nullptr) {
        return false;
    }
    const char* cursor = text;
    if (allowWhitespace) {
        while (IsAsciiSpace(*cursor)) {
            ++cursor;
        }
    } else if (IsAsciiSpace(*cursor)) {
        return false;
    }
    const char* parseStart = cursor;
    const ftl::fmt::FloatParseResult parsed =
        ftl::fmt::ParseFloat(parseStart);
    if (parsed.End == parseStart) {
        if (endPtr != nullptr) {
            *endPtr = parsed.End;
        }
        return false;
    }
    const char* after = parsed.End;
    if (allowWhitespace) {
        while (IsAsciiSpace(*after)) {
            ++after;
        }
    }
    if (*after != '\0') {
        if (endPtr != nullptr) {
            *endPtr = after;
        }
        return false;
    }
    if (parsed.Overflow || parsed.Underflow) {
        if (endPtr != nullptr) {
            *endPtr = after;
        }
        return false;
    }
    const long double parsedValue = parsed.Value;
    const bool parsedFinite =
        parsedValue == parsedValue &&
        parsedValue <= ftl::NumericLimits<long double>::Max() &&
        parsedValue >= ftl::NumericLimits<long double>::Lowest();
    if (!parsedFinite) {
        *out = static_cast<T>(parsedValue);
        if (endPtr != nullptr) {
            *endPtr = after;
        }
        return true;
    }
    const T converted = static_cast<T>(parsedValue);
    const bool convertedFinite =
        converted == converted &&
        converted <= ftl::NumericLimits<T>::Max() &&
        converted >= ftl::NumericLimits<T>::Lowest();
    if (!convertedFinite) {
        if (endPtr != nullptr) {
            *endPtr = after;
        }
        return false;
    }
    if (converted == static_cast<T>(0.0) && parsedValue != 0.0L) {
        if (endPtr != nullptr) {
            *endPtr = after;
        }
        return false;
    }
    *out = converted;
    if (endPtr != nullptr) {
        *endPtr = after;
    }
    return true;
}

} // namespace detail

// ---------------------------------------------------------------------------
// Fixed-buffer formatting and generic string conversion
// ---------------------------------------------------------------------------

// Writes value as a NUL-terminated string. Success requires out != nullptr and
// capacity >= required + 1; *outLength receives the required char count
// (excluding NUL) even when capacity is too small, or 0 for invalid input.
// Пишет значение NUL-терминированной строкой; при нехватке capacity
// *outLength получает требуемую длину без NUL (0 при неверном входе).
template <typename T>
bool ToChars(char* out, Size capacity, T value,
             Size* outLength = nullptr) noexcept {
    using Clean = ftl::RemoveCvT<T>;
    if constexpr (ftl::IsSameV<Clean, bool>) {
        const char* text = value ? "true" : "false";
        return detail::CopyFormatted(out, capacity, text,
                                     value ? 4u : 5u, outLength);
    } else if constexpr (ftl::IsSameV<Clean, char>) {
        if (outLength != nullptr) {
            *outLength = 1u;
        }
        if (out == nullptr || capacity < 2u) {
            return false;
        }
        out[0] = value;
        out[1] = '\0';
        return true;
    } else if constexpr (ftl::IsSameV<Clean, const char*> ||
                         ftl::IsSameV<Clean, char*>) {
        if (value == nullptr) {
            if (outLength != nullptr) {
                *outLength = 0;
            }
            return false;
        }
        const Size length = ftl::cstr::Len(value);
        return detail::CopyFormatted(out, capacity, value, length,
                                     outLength);
    } else if constexpr (ftl::IsSameV<Clean, ::ftl::string>) {
        const Size length = value.size();
        if (outLength != nullptr) {
            *outLength = length;
        }
        if (length == SizeMax || out == nullptr ||
            capacity < length + 1u) {
            return false;
        }
        if (length != 0) {
            ftl::mem::Copy(out, value.data(), length);
        }
        out[length] = '\0';
        return true;
    } else if constexpr (detail::kIsNumericInt<Clean>) {
        return detail::WriteIntegerTyped(out, capacity, value,
                                         IntFormat{}, outLength);
    } else if constexpr (ftl::IsSameV<Clean, float>) {
        return detail::FormatFloatValue(out, capacity, value,
                                        FloatFormat{9, false}, outLength);
    } else if constexpr (ftl::IsSameV<Clean, double>) {
        return detail::FormatFloatValue(out, capacity, value,
                                        FloatFormat{15, false}, outLength);
    } else if constexpr (ftl::IsSameV<Clean, long double>) {
        return detail::FormatFloatValue(out, capacity, value,
                                        FloatFormat{18, false}, outLength);
    } else {
        static_assert(detail::kAlwaysFalse<Clean>,
                      "ToChars: unsupported type");
        return false;
    }
}

template <typename T>
ftl::EnableIfT<detail::kIsNumericInt<T>, bool>
ToChars(char* out, Size capacity, T value, const IntFormat& format,
        Size* outLength = nullptr) noexcept {
    return detail::WriteIntegerTyped(out, capacity, value, format,
                                     outLength);
}

template <typename T>
ftl::EnableIfT<ftl::IsFloatingPointV<T>, bool>
ToChars(char* out, Size capacity, T value, const FloatFormat& format,
        Size* outLength = nullptr) noexcept {
    return detail::FormatFloatValue(out, capacity, value, format,
                                    outLength);
}

// Generic ToString: bool, char, integers, floats, const char*, String.
// Общий ToString для bool, char, целых, float, const char*, String.
template <typename T>
::ftl::string ToString(T value) noexcept {
    return detail::BuildString(
        [value](char* buffer, Size capacity, Size* length) noexcept {
            return ToChars(buffer, capacity, value, length);
        });
}

template <typename T>
ftl::EnableIfT<detail::kIsNumericInt<T>, ::ftl::string>
ToString(T value, const IntFormat& format) noexcept {
    return detail::BuildString(
        [value, format](char* buffer, Size capacity,
                        Size* length) noexcept {
            return detail::WriteIntegerTyped(buffer, capacity, value, format,
                                             length);
        });
}

template <typename T>
ftl::EnableIfT<detail::kIsNumericInt<T>, ::ftl::string>
ToString(T value, int base, bool uppercase = false,
         bool prefix = false) noexcept {
    return ToString(value, IntFormat{base, uppercase, prefix});
}

template <typename T>
ftl::EnableIfT<ftl::IsFloatingPointV<T>, ::ftl::string>
ToString(T value, const FloatFormat& format) noexcept {
    return detail::BuildString(
        [value, format](char* buffer, Size capacity,
                        Size* length) noexcept {
            return detail::FormatFloatValue(buffer, capacity, value, format,
                                            length);
        });
}

template <typename T>
ftl::EnableIfT<ftl::IsFloatingPointV<T>, ::ftl::string>
ToString(T value, int precision, bool fixed = false) noexcept {
    return ToString(value, FloatFormat{precision, fixed});
}

// Appends formatted value to out; false on null/OOM/unsupported input.
// Дописывает значение в out; false при null/OOM/неверном входе.
template <typename T>
bool Append(::ftl::string& out, T value) noexcept {
    using Clean = ftl::RemoveCvT<T>;
    if constexpr (ftl::IsSameV<Clean, const char*> ||
                  ftl::IsSameV<Clean, char*>) {
        if (value == nullptr) {
            return false;
        }
        return out.append(value);
    } else if constexpr (ftl::IsSameV<Clean, ::ftl::string>) {
        return out.append(value);
    } else if constexpr (ftl::IsSameV<Clean, char>) {
        return out.push_back(value);
    } else {
        const ::ftl::string text = ToString(value);
        if (text.empty()) {
            return false;
        }
        return out.append(text);
    }
}

template <typename T>
ftl::EnableIfT<detail::kIsNumericInt<T>, bool>
Append(::ftl::string& out, T value, const IntFormat& format) noexcept {
    const ::ftl::string text = ToString(value, format);
    if (text.empty()) {
        return false;
    }
    return out.append(text);
}

template <typename T>
ftl::EnableIfT<ftl::IsFloatingPointV<T>, bool>
Append(::ftl::string& out, T value, const FloatFormat& format) noexcept {
    const ::ftl::string text = ToString(value, format);
    if (text.empty()) {
        return false;
    }
    return out.append(text);
}

// ---------------------------------------------------------------------------
// Boolean, character and numeric parsing
// ---------------------------------------------------------------------------

// Strict bool parser: true/false/1/0/yes/no/on/off case-insensitive. Optional
// ASCII whitespace trims; *end receives the first unprocessed character.
// Строгий разбор bool (true/false/1/0/yes/no/on/off без учёта регистра).
inline bool TryParseBool(const char* text, bool* out,
                          bool allowWhitespace = false,
                          const char** end = nullptr) noexcept {
    if (end != nullptr) {
        *end = text;
    }
    if (text == nullptr || out == nullptr) {
        return false;
    }
    const char* cursor = text;
    if (allowWhitespace) {
        while (detail::IsAsciiSpace(*cursor)) {
            ++cursor;
        }
    }
    struct BoolToken {
        const char* Text;
        Size Length;
        bool Value;
    };
    static constexpr BoolToken kTokens[] = {
        {"true", 4u, true},  {"false", 5u, false},
        {"yes", 3u, true},   {"no", 2u, false},
        {"on", 2u, true},    {"off", 3u, false},
        {"1", 1u, true},     {"0", 1u, false},
    };
    for (const BoolToken& token : kTokens) {
        if (!detail::MatchTokenNoCase(cursor, token.Text, token.Length)) {
            continue;
        }
        const char* after = cursor + token.Length;
        if (allowWhitespace) {
            while (detail::IsAsciiSpace(*after)) {
                ++after;
            }
        }
        if (*after == '\0') {
            *out = token.Value;
            if (end != nullptr) {
                *end = after;
            }
            return true;
        }
        if (end != nullptr) {
            *end = after;
        }
        return false;
    }
    if (end != nullptr) {
        *end = cursor;
    }
    return false;
}

// Parses signed integer of any width. base 2..36 or 0 for auto
// (0x/0X hex, 0b/0B binary, 0o/0O/leading 0 octal). Overflow and '-' on
// unsigned types are rejected without UB; *out is unchanged on failure.
// Разбор знакового целого; base 2..36 или 0 (авто). Переполнение без UB.
template <typename T>
ftl::EnableIfT<detail::kIsSignedNumericInt<T>, bool>
TryParseSigned(const char* text, T* out, int base = 10,
               bool allowWhitespace = false,
               const char** end = nullptr) noexcept {
    if (out == nullptr) {
        return false;
    }
    using Clean = ftl::RemoveCvT<T>;
    if (base == 10 && !allowWhitespace && end == nullptr) {
        return detail::ParseSignedDecimalStrict<Clean>(text, out);
    }
    const Uint64 positiveMax =
        static_cast<Uint64>(ftl::NumericLimits<Clean>::Max());
    const Uint64 negativeMax = positiveMax + 1u;
    Uint64 magnitude = 0;
    bool negative = false;
    if (!detail::ParseIntegerMagnitude(
            text, true, positiveMax, negativeMax, base, allowWhitespace,
            end, magnitude, negative)) {
        return false;
    }
    Clean parsed = static_cast<Clean>(0);
    if (negative) {
        if (magnitude == negativeMax) {
            parsed = ftl::NumericLimits<Clean>::Min();
        } else {
            parsed = static_cast<Clean>(
                -static_cast<Clean>(magnitude));
        }
    } else {
        parsed = static_cast<Clean>(magnitude);
    }
    *out = parsed;
    return true;
}

template <typename T>
ftl::EnableIfT<detail::kIsUnsignedNumericInt<T>, bool>
TryParseUnsigned(const char* text, T* out, int base = 10,
                 bool allowWhitespace = false,
                 const char** end = nullptr) noexcept {
    if (out == nullptr) {
        return false;
    }
    using Clean = ftl::RemoveCvT<T>;
    const Uint64 maximum =
        static_cast<Uint64>(ftl::NumericLimits<Clean>::Max());
    Uint64 magnitude = 0;
    bool negative = false;
    if (!detail::ParseIntegerMagnitude(
            text, false, maximum, maximum, base, allowWhitespace, end,
            magnitude, negative)) {
        return false;
    }
    *out = static_cast<Clean>(magnitude);
    return true;
}

// Parses float/double/long double. Explicit inf/infinity/nan literals succeed;
// numeric overflow, underflow-to-zero and trailing garbage fail. Subnormals
// that round to a non-zero value succeed; *out is unchanged on failure.
// Разбор float/double/long double: явные inf/nan допустимы, переполнение и
// антипереполнение в ноль отклоняются; субнормали сохраняются.
inline bool TryParseFloat(const char* text, float* out,
                          bool allowWhitespace = false,
                          const char** end = nullptr) noexcept {
    return detail::ParseFloatValue(text, out, allowWhitespace, end);
}

inline bool TryParseDouble(const char* text, double* out,
                           bool allowWhitespace = false,
                           const char** end = nullptr) noexcept {
    return detail::ParseFloatValue(text, out, allowWhitespace, end);
}

inline bool TryParseLongDouble(const char* text, long double* out,
                               bool allowWhitespace = false,
                               const char** end = nullptr) noexcept {
    return detail::ParseFloatValue(text, out, allowWhitespace, end);
}

// Generic strict TryParse for bool, char, integral, floating, const char*,
// String. char consumes exactly one character; String copies full text.
// Общий строгий TryParse; char берёт ровно один символ, String копирует текст.
template <typename T>
bool TryParse(const char* text, T* out) noexcept {
    using Clean = ftl::RemoveCvT<T>;
    if constexpr (ftl::IsSameV<Clean, bool>) {
        return TryParseBool(text, out, false, nullptr);
    } else if constexpr (ftl::IsSameV<Clean, char>) {
        if (text == nullptr || out == nullptr) {
            return false;
        }
        if (text[0] == '\0' || text[1] != '\0') {
            return false;
        }
        *out = text[0];
        return true;
    } else if constexpr (ftl::IsSameV<Clean, const char*>) {
        if (text == nullptr || out == nullptr) {
            return false;
        }
        *out = text;
        return true;
    } else if constexpr (ftl::IsSameV<Clean, ::ftl::string>) {
        if (text == nullptr || out == nullptr) {
            return false;
        }
        ::ftl::string parsed(text);
        if (parsed.size() == 0u && text[0] != '\0') {
            return false;
        }
        out->swap(parsed);
        return true;
    } else if constexpr (detail::kIsSignedNumericInt<Clean>) {
        return TryParseSigned(text, out, 10, false, nullptr);
    } else if constexpr (detail::kIsUnsignedNumericInt<Clean>) {
        return TryParseUnsigned(text, out, 10, false, nullptr);
    } else if constexpr (ftl::IsSameV<Clean, float>) {
        return TryParseFloat(text, out, false, nullptr);
    } else if constexpr (ftl::IsSameV<Clean, double>) {
        return TryParseDouble(text, out, false, nullptr);
    } else if constexpr (ftl::IsSameV<Clean, long double>) {
        return TryParseLongDouble(text, out, false, nullptr);
    } else {
        static_assert(detail::kAlwaysFalse<Clean>,
                      "TryParse: unsupported type");
        return false;
    }
}

// Returns parsed value or fallbackValue; optionally reports success via *ok.
// Возвращает разобранное значение или fallbackValue; успех в *ok.
template <typename T>
T Parse(const char* text, T fallbackValue = T{},
        bool* ok = nullptr) noexcept {
    T value = fallbackValue;
    const bool parsed = TryParse(text, &value);
    if (ok != nullptr) {
        *ok = parsed;
    }
    return parsed ? value : fallbackValue;
}

template <typename T>
T FromString(const char* text, T fallbackValue = T{},
             bool* ok = nullptr) noexcept {
    return Parse(text, fallbackValue, ok);
}

template <typename T>
Result<T> TryParseResult(const char* text) noexcept {
    Result<T> result{};
    result.Ok = TryParse(text, &result.Value);
    return result;
}

// ---------------------------------------------------------------------------
// Hexadecimal codecs
// ---------------------------------------------------------------------------

// Raw bytes to NUL-terminated hex. Success requires capacity >= 2*size + 1;
// *outLength receives 2*size on success or capacity failure.
// Байты в hex-строку с NUL; требуется capacity >= 2*size + 1.
inline bool ToHex(const void* data, Size dataSize, char* out, Size capacity,
                  Size* outLength = nullptr,
                  bool uppercase = false) noexcept {
    if (outLength != nullptr) {
        *outLength = 0;
    }
    if (data == nullptr && dataSize != 0u) {
        return false;
    }
    if (dataSize > SizeMax / 2u) {
        return false;
    }
    const Size required = dataSize * 2u;
    if (outLength != nullptr) {
        *outLength = required;
    }
    if (required == SizeMax || out == nullptr ||
        capacity < required + 1u) {
        return false;
    }
    const char* digits =
        uppercase ? "0123456789ABCDEF" : "0123456789abcdef";
    const Uint8* bytes = static_cast<const Uint8*>(data);
    for (Size i = 0; i < dataSize; ++i) {
        out[i * 2u] = digits[static_cast<Size>(bytes[i] >> 4u)];
        out[i * 2u + 1u] = digits[static_cast<Size>(bytes[i] & 0x0Fu)];
    }
    out[required] = '\0';
    return true;
}

inline ::ftl::string ToHexString(const void* data, Size dataSize,
                                     bool uppercase = false) noexcept {
    if (data == nullptr && dataSize != 0u) {
        return ::ftl::string();
    }
    if (dataSize > SizeMax / 2u) {
        return ::ftl::string();
    }
    const Size chars = dataSize * 2u;
    ::ftl::string result;
    if (!result.reserve(chars)) {
        return ::ftl::string();
    }
    const char* digits =
        uppercase ? "0123456789ABCDEF" : "0123456789abcdef";
    const Uint8* bytes = static_cast<const Uint8*>(data);
    for (Size i = 0; i < dataSize; ++i) {
        const char pair[2] = {
            digits[static_cast<Size>(bytes[i] >> 4u)],
            digits[static_cast<Size>(bytes[i] & 0x0Fu)]};
        if (!result.append(pair, 2u)) {
            return ::ftl::string();
        }
    }
    return result;
}

inline bool AppendHex(::ftl::string& out, const void* data,
                      Size dataSize, bool uppercase = false) noexcept {
    if (data == nullptr && dataSize != 0u) {
        return false;
    }
    if (dataSize == 0u) {
        return true;
    }
    const char* digits =
        uppercase ? "0123456789ABCDEF" : "0123456789abcdef";
    const Uint8* bytes = static_cast<const Uint8*>(data);
    for (Size i = 0; i < dataSize; ++i) {
        const char pair[2] = {
            digits[static_cast<Size>(bytes[i] >> 4u)],
            digits[static_cast<Size>(bytes[i] & 0x0Fu)]};
        if (!out.append(pair, 2u)) {
            return false;
        }
    }
    return true;
}

// Strict hex decode (even length, valid digits, no whitespace). Empty input
// succeeds with length 0; insufficient capacity sets *outLength to needed bytes
// and writes nothing. Handles unaligned input/output safely.
// Строгий hex-декод; пустой вход даёт 0 байт; при нехватке capacity ничего не пишет.
inline bool FromHexBuffer(const char* hex, Size hexLength, void* out,
                          Size outCapacity,
                          Size* outLength = nullptr) noexcept {
    if (outLength != nullptr) {
        *outLength = 0;
    }
    if (hex == nullptr || (hexLength & 1u) != 0u) {
        return false;
    }
    const Size needed = hexLength / 2u;
    for (Size i = 0; i < hexLength; ++i) {
        if (detail::HexNibble(hex[i]) < 0) {
            return false;
        }
    }
    if (outLength != nullptr) {
        *outLength = needed;
    }
    if (needed == 0u) {
        return true;
    }
    if (out == nullptr || outCapacity < needed) {
        return false;
    }
    Uint8* destination = static_cast<Uint8*>(out);
    for (Size i = 0; i < needed; ++i) {
        const int high = detail::HexNibble(hex[i * 2u]);
        const int low = detail::HexNibble(hex[i * 2u + 1u]);
        destination[i] =
            static_cast<Uint8>((high << 4) | low);
    }
    return true;
}

inline bool FromHex(const char* hex, Size hexLength, void* out,
                    Size outCapacity,
                    Size* outLength = nullptr) noexcept {
    return FromHexBuffer(hex, hexLength, out, outCapacity, outLength);
}

inline bool FromHex(const char* hex, void* out, Size outCapacity,
                    Size* outLength = nullptr) noexcept {
    if (hex == nullptr) {
        if (outLength != nullptr) {
            *outLength = 0;
        }
        return false;
    }
    return FromHexBuffer(hex, ftl::cstr::Len(hex), out, outCapacity,
                         outLength);
}

} // namespace ftl::conv

#undef FTL_CONV_NOINLINE
