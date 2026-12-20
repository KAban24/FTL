#pragma once

// Fixed-buffer formatting, float conversion and raw stderr/file output.
// Форматирование в буфер, преобразование float и вывод через дескрипторы.

#include "cstr.hpp"
#include "limits.hpp"
#include "memory.hpp"
#include "sys.hpp"
#include "types.hpp"

namespace ftl::fmt {

inline Size FormatDouble(char* out, Size capacity, double value,
                         int precision) noexcept;
inline Size FormatLongDouble(char* out, Size capacity, long double value,
                             int precision) noexcept;

inline bool WriteAllFd(int fd, const char* data, Size size) noexcept {
    if (data == nullptr || size == 0) {
        return true;
    }
    Size offset = 0;
    while (offset < size) {
        const long written =
            sys::WriteFd(fd, data + offset, size - offset);
        if (written < 0) {
            if (written == -ftl::sys::EINTR) {
                continue;
            }
            return false;
        }
        if (written == 0) {
            return false;
        }
        offset += static_cast<Size>(written);
    }
    return true;
}

inline bool WriteStderr(const char* data, Size size) noexcept {
    return WriteAllFd(2, data, size);
}

inline bool WriteStderrText(const char* text) noexcept {
    return WriteStderr(text, cstr::Len(text));
}

inline bool WriteStderrLine(const char* text) noexcept {
    const Size length = cstr::Len(text);
    if (!WriteStderr(text, length)) {
        return false;
    }
    return WriteStderr("\n", 1);
}

class TextBuilder {
public:
    TextBuilder(char* buffer, Size capacity) noexcept
        : Buffer_(buffer), Capacity_(capacity), Length_(0),
          Truncated_(capacity == 0 || buffer == nullptr) {
        if (Capacity_ != 0 && Buffer_ != nullptr) {
            Buffer_[0] = '\0';
        }
    }

    void AppendChar(char value) noexcept {
        if (Buffer_ == nullptr || Capacity_ == 0 ||
            Length_ + 1 >= Capacity_) {
            Truncated_ = true;
            return;
        }
        Buffer_[Length_++] = value;
        Buffer_[Length_] = '\0';
    }

    void Append(const char* text, Size size) noexcept {
        if (text == nullptr) {
            return;
        }
        for (Size i = 0; i < size; ++i) {
            AppendChar(text[i]);
        }
    }

    void Append(const char* text) noexcept {
        if (text != nullptr) {
            for (const char* cursor = text; *cursor != '\0'; ++cursor) {
                AppendChar(*cursor);
            }
        }
    }

    void AppendUint(Uint64 value) noexcept {
        char local[24];
        Size length = 0;
        if (value == 0) {
            local[length++] = '0';
        } else {
            char reversed[24];
            Size count = 0;
            while (value != 0) {
                reversed[count++] = static_cast<char>('0' + (value % 10));
                value /= 10;
            }
            while (count != 0) {
                local[length++] = reversed[--count];
            }
        }
        Append(local, length);
    }

    void AppendInt(Int64 value) noexcept {
        if (value < 0) {
            AppendChar('-');
            const Uint64 magnitude =
                static_cast<Uint64>(-(value + 1)) + 1u;
            AppendUint(magnitude);
        } else {
            AppendUint(static_cast<Uint64>(value));
        }
    }

    void AppendDouble(double value, int precision = 15) noexcept {
        char local[64];
        const Size length = FormatDouble(local, sizeof(local), value, precision);
        Append(local, length);
    }

    void AppendLongDouble(long double value, int precision = 18) noexcept {
        char local[96];
        const Size length =
            FormatLongDouble(local, sizeof(local), value, precision);
        Append(local, length);
    }

    [[nodiscard]] Size Length() const noexcept { return Length_; }
    [[nodiscard]] bool Truncated() const noexcept { return Truncated_; }
    [[nodiscard]] bool Ok() const noexcept { return !Truncated_; }
    [[nodiscard]] char* Data() noexcept { return Buffer_; }
    [[nodiscard]] const char* Data() const noexcept { return Buffer_; }
    [[nodiscard]] const char* CStr() const noexcept { return Buffer_; }

private:
    char* Buffer_;
    Size Capacity_;
    Size Length_;
    bool Truncated_;
};

namespace detail {

#if defined(__GNUC__) || defined(__clang__)
inline bool IsNan(long double value) noexcept { return __builtin_isnan(value); }
inline bool IsInf(long double value) noexcept { return __builtin_isinf(value); }
inline bool IsSignBit(long double value) noexcept {
    return __builtin_signbit(value) != 0;
}
#else
inline bool IsNan(long double value) noexcept { return value != value; }
inline bool IsInf(long double value) noexcept {
    return value > NumericLimits<long double>::Max() ||
           value < NumericLimits<long double>::Lowest();
}
inline bool IsSignBit(long double value) noexcept {
    return value < 0 || (value == 0 && (1.0L / value) < 0);
}
#endif

struct FloatWriter {
    char* Out;
    Size Capacity;
    Size Length;

    void Put(char value) noexcept {
        if (Out != nullptr && Capacity != 0 && Length + 1 < Capacity) {
            Out[Length] = value;
            ++Length;
            Out[Length] = '\0';
        }
    }

    void PutCase(char value) noexcept {
        if (value >= 'A' && value <= 'Z') {
            value = static_cast<char>(value - 'A' + 'a');
        }
        Put(value);
    }

    void PutText(const char* text) noexcept {
        if (text == nullptr) {
            return;
        }
        for (const char* cursor = text; *cursor != '\0'; ++cursor) {
            Put(*cursor);
        }
    }

    void PutUnsigned(Uint64 value, int minimumDigits) noexcept {
        char reversed[24];
        Size count = 0;
        if (value == 0) {
            reversed[count++] = '0';
        } else {
            while (value != 0) {
                reversed[count++] = static_cast<char>('0' + (value % 10));
                value /= 10;
            }
        }
        while (static_cast<int>(count) < minimumDigits) {
            reversed[count++] = '0';
        }
        while (count != 0) {
            Put(reversed[--count]);
        }
    }
};

} // namespace detail

inline Size FormatFloatCore(char* out, Size capacity, long double value,
                            int precision) noexcept {
    detail::FloatWriter writer{out, capacity, 0};
    if (out == nullptr || capacity == 0) {
        return 0;
    }
    out[0] = '\0';
    int digitsPrecision = precision;
    if (digitsPrecision < 1) {
        digitsPrecision = 1;
    }
    if (digitsPrecision > 18) {
        digitsPrecision = 18;
    }
    const bool negative = detail::IsSignBit(value);
    if (detail::IsNan(value)) {
        if (negative) {
            writer.Put('-');
        }
        writer.PutText("nan");
        return writer.Length;
    }
    if (detail::IsInf(value)) {
        if (negative) {
            writer.Put('-');
        }
        writer.PutText("inf");
        return writer.Length;
    }
    long double magnitude = negative ? -value : value;
    if (magnitude == 0.0L) {
        if (negative) {
            writer.Put('-');
        }
        writer.Put('0');
        return writer.Length;
    }
    int exponent = 0;
    while (magnitude >= 10.0L) {
        magnitude /= 10.0L;
        ++exponent;
    }
    while (magnitude < 1.0L) {
        magnitude *= 10.0L;
        --exponent;
    }
    long double scaled = magnitude;
    for (int i = 1; i < digitsPrecision; ++i) {
        scaled *= 10.0L;
    }
    Uint64 rounded = static_cast<Uint64>(scaled + 0.5L);
    Uint64 limit = 1;
    for (int i = 0; i < digitsPrecision; ++i) {
        limit *= 10u;
    }
    if (rounded >= limit) {
        rounded /= 10u;
        ++exponent;
    }
    char significant[20];
    for (int i = digitsPrecision - 1; i >= 0; --i) {
        significant[i] = static_cast<char>('0' + (rounded % 10u));
        rounded /= 10u;
    }
    int significantCount = digitsPrecision;
    while (significantCount > 1 &&
           significant[significantCount - 1] == '0') {
        --significantCount;
    }
    if (negative) {
        writer.Put('-');
    }
    const bool useExponent =
        exponent < -4 || exponent >= digitsPrecision;
    if (useExponent) {
        writer.Put(significant[0]);
        if (significantCount > 1) {
            writer.Put('.');
            for (int i = 1; i < significantCount; ++i) {
                writer.Put(significant[i]);
            }
        }
        writer.Put('e');
        if (exponent < 0) {
            writer.Put('-');
            writer.PutUnsigned(static_cast<Uint64>(-exponent), 2);
        } else {
            writer.Put('+');
            writer.PutUnsigned(static_cast<Uint64>(exponent), 2);
        }
        return writer.Length;
    }
    if (exponent >= 0) {
        const int integerDigits = exponent + 1;
        if (significantCount <= integerDigits) {
            for (int i = 0; i < significantCount; ++i) {
                writer.Put(significant[i]);
            }
            for (int i = significantCount; i < integerDigits; ++i) {
                writer.Put('0');
            }
        } else {
            for (int i = 0; i < integerDigits; ++i) {
                writer.Put(significant[i]);
            }
            writer.Put('.');
            for (int i = integerDigits; i < significantCount; ++i) {
                writer.Put(significant[i]);
            }
        }
        return writer.Length;
    }
    writer.PutText("0.");
    for (int i = 0; i < -exponent - 1; ++i) {
        writer.Put('0');
    }
    for (int i = 0; i < significantCount; ++i) {
        writer.Put(significant[i]);
    }
    return writer.Length;
}

inline Size FormatDouble(char* out, Size capacity, double value,
                         int precision) noexcept {
    return FormatFloatCore(out, capacity, static_cast<long double>(value),
                           precision);
}

inline Size FormatLongDouble(char* out, Size capacity, long double value,
                             int precision) noexcept {
    return FormatFloatCore(out, capacity, value, precision);
}

inline Size FormatUint(char* out, Size capacity, Uint64 value,
                       int base = 10) noexcept {
    if (out == nullptr || capacity == 0) {
        return 0;
    }
    static constexpr char kDigits[] = "0123456789abcdef";
    char reversed[65];
    Size count = 0;
    if (value == 0) {
        reversed[count++] = '0';
    } else {
        const Uint64 divisor = static_cast<Uint64>(base);
        while (value != 0) {
            reversed[count++] = kDigits[value % divisor];
            value /= divisor;
        }
    }
    Size written = 0;
    while (count != 0 && written + 1 < capacity) {
        out[written++] = reversed[--count];
    }
    out[written] = '\0';
    return written;
}

struct FloatParseResult {
    long double Value;
    const char* End;
    bool Overflow;
    bool Underflow;
};

inline bool MatchNoCase(const char* text, const char* pattern) noexcept {
    while (*pattern != '\0') {
        char left = *text;
        char right = *pattern;
        if (left >= 'A' && left <= 'Z') {
            left = static_cast<char>(left - 'A' + 'a');
        }
        if (right >= 'A' && right <= 'Z') {
            right = static_cast<char>(right - 'A' + 'a');
        }
        if (left != right) {
            return false;
        }
        ++text;
        ++pattern;
    }
    return true;
}

inline FloatParseResult ParseFloat(const char* text) noexcept {
    FloatParseResult result{0.0L, text, false, false};
    if (text == nullptr) {
        return result;
    }
    const char* cursor = text;
    while (*cursor == ' ' || *cursor == '\t' || *cursor == '\n' ||
           *cursor == '\r' || *cursor == '\f' || *cursor == '\v') {
        ++cursor;
    }
    bool negative = false;
    if (*cursor == '+' || *cursor == '-') {
        negative = *cursor == '-';
        ++cursor;
    }
    const char* numberStart = cursor;
    if (MatchNoCase(cursor, "inf")) {
        cursor += 3;
        if (MatchNoCase(cursor, "inity")) {
            cursor += 5;
        }
        result.Value = negative ? -NumericLimits<long double>::Infinity()
                                : NumericLimits<long double>::Infinity();
        result.End = cursor;
        return result;
    }
    if (MatchNoCase(cursor, "nan")) {
        cursor += 3;
        result.Value = NumericLimits<long double>::QuietNaN();
        if (negative) {
            result.Value = -result.Value;
        }
        result.End = cursor;
        return result;
    }
    Uint64 mantissa = 0;
    int significant = 0;
    int exponent = 0;
    bool sawDigit = false;
    bool afterDot = false;
    for (;;) {
        const char c = *cursor;
        if (c == '.' && !afterDot) {
            afterDot = true;
            ++cursor;
            continue;
        }
        if (c < '0' || c > '9') {
            break;
        }
        sawDigit = true;
        const int digit = c - '0';
        if (mantissa == 0 && digit == 0) {
            if (afterDot) {
                --exponent;
            }
            ++cursor;
            continue;
        }
        if (significant < 19) {
            mantissa = mantissa * 10u + static_cast<Uint64>(digit);
            ++significant;
            if (afterDot) {
                --exponent;
            }
        } else if (!afterDot) {
            ++exponent;
        }
        ++cursor;
    }
    if (!sawDigit) {
        result.End = text;
        return result;
    }
    int explicitExponent = 0;
    bool exponentOverflow = false;
    if (*cursor == 'e' || *cursor == 'E') {
        const char* exponentStart = cursor;
        ++cursor;
        bool exponentNegative = false;
        if (*cursor == '+' || *cursor == '-') {
            exponentNegative = *cursor == '-';
            ++cursor;
        }
        if (*cursor >= '0' && *cursor <= '9') {
            int value = 0;
            while (*cursor >= '0' && *cursor <= '9') {
                const int digit = *cursor - '0';
                if (value < 100000) {
                    value = value * 10 + digit;
                } else {
                    exponentOverflow = true;
                }
                ++cursor;
            }
            explicitExponent = exponentNegative ? -value : value;
        } else {
            cursor = exponentStart;
        }
    }
    (void)numberStart;
    long long finalExponent =
        static_cast<long long>(exponent) + explicitExponent;
    if (exponentOverflow) {
        finalExponent = explicitExponent < 0 ? -1000000ll : 1000000ll;
    }
    long double value = 0.0L;
    if (mantissa != 0) {
        if (finalExponent > 4932) {
            result.Overflow = true;
            value = NumericLimits<long double>::Infinity();
        } else if (finalExponent < -4950) {
            result.Underflow = true;
            value = 0.0L;
        } else {
            value = static_cast<long double>(mantissa);
            if (finalExponent > 0) {
                for (long long i = 0; i < finalExponent; ++i) {
                    value *= 10.0L;
                    if (value > NumericLimits<long double>::Max()) {
                        value = NumericLimits<long double>::Infinity();
                        result.Overflow = true;
                        break;
                    }
                }
            } else if (finalExponent < 0) {
                for (long long i = 0; i < -finalExponent; ++i) {
                    value /= 10.0L;
                }
                if (value == 0.0L) {
                    result.Underflow = true;
                }
            }
        }
    }
    if (negative) {
        value = -value;
    }
    result.Value = value;
    result.End = cursor;
    return result;
}

} // namespace ftl::fmt
