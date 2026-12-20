#pragma once

// Buffered console output and line-based input without iostreams.
// Буферизованный вывод и построчный ввод в консоль без iostream.
//
// Output is protected by a mutex and buffered in a fixed 4 KiB buffer.
// Newlines and explicit flush/endl manipulators flush completed lines.
// `clear` flushes pending text, then writes ANSI clear+home on a terminal;
// on a non-terminal it only flushes and increments the clear counter.
// `hex`/`bin`/`dec` and `boolalpha`/`noboolalpha` affect subsequent values.
// `print(...)` formats space-separated values atomically and appends '\n'.
//
// Вывод защищён мьютексом и буферизуется в фиксированном буфере 4 КиБ.
// Переводы строк и явные flush/endl сбрасывают завершённые строки.
// `clear` сбрасывает буфер, затем на терминале шлёт ANSI очистку и курсор
// домой; не на терминале — только сбрасывает буфер и считает вызов.
// `print(...)` атомарно печатает значения через пробел и добавляет '\n'.

#include "types.hpp"

#include "types.hpp"
#include "limits.hpp"
#include "traits.hpp"
#include "utility.hpp"

namespace ftl {
namespace console {

inline constexpr Size OutputBufferSize = 4096;

enum class InputError : Uint32 {
    None = 0,
    EndOfFile,
    InvalidValue,
    InvalidArgument,
    IoError,
};

enum class Manipulator : Uint8 {
    Clear,
    Flush,
    Endl,
    Hex,
    Dec,
    Bin,
    BoolAlpha,
    NoBoolAlpha,
};

struct Stats {
    Uint64 BytesWritten;
    Uint64 WriteCalls;
    Uint64 Flushes;
    Uint64 Clears;
    Size Buffered;
};

// Sink returns true when the whole chunk was accepted.
// Sink возвращает true, если весь блок принят.
using OutputSink = bool (*)(const char* data, Size size, void* user) noexcept;

// Source returns bytes read, 0 on end of input.
// Источник возвращает число прочитанных байт, 0 — конец ввода.
using InputReadFn = Size (*)(char* buffer, Size capacity, void* user) noexcept;

// Output hooks. SetOutputSink(nullptr, nullptr) restores stdout.
// Хуки вывода. SetOutputSink(nullptr, nullptr) возвращает stdout.
void SetOutputFd(int fd) noexcept;
void SetOutputSink(OutputSink sink, void* user, bool terminal = false) noexcept;
void ResetOutput() noexcept;

// Input hooks. SetInputText does not copy: text must outlive its use.
// Хуки ввода. SetInputText не копирует: текст должен жить до конца чтения.
void SetInputText(const char* text) noexcept;
void SetInputText(const char* text, Size length) noexcept;
void SetInputFd(int fd) noexcept;
void SetInputSource(InputReadFn source, void* user) noexcept;
void ResetInput() noexcept;
void Reset() noexcept;

bool Flush() noexcept;
bool Clear() noexcept;
bool Prompt(const char* text) noexcept;
Stats GetStats() noexcept;

// Reads one line without CR/LF. Returns false only on end of input.
// Fixed-size buffers receive a truncated, NUL-terminated line; the rest of
// an overlong line is drained.
// Читает строку без CR/LF. Возвращает false только в конце ввода.
// Буфер получает усечённую строку с NUL; остаток длинной строки сбрасывается.
bool ReadLine(char* buffer, Size capacity, Size* outLength = nullptr) noexcept;
bool InputOk() noexcept;
bool InputFailed() noexcept;
InputError LastInputError() noexcept;
void ClearInputError() noexcept;

namespace detail {

class LineWriter {
public:
    LineWriter() noexcept;
    ~LineWriter() noexcept;
    LineWriter(const LineWriter&) = delete;
    LineWriter& operator=(const LineWriter&) = delete;

    void AppendText(const char* text) noexcept;
    void AppendBytes(const char* data, Size size) noexcept;
    void AppendChar(char value) noexcept;
    void AppendBool(bool value) noexcept;
    void AppendSigned(Int64 value) noexcept;
    void AppendUnsigned(Uint64 value) noexcept;
    void AppendDouble(double value) noexcept;
    void AppendLongDouble(long double value) noexcept;
    void AppendPointer(const void* value) noexcept;
    void AppendNull() noexcept;
    void Apply(Manipulator manipulator) noexcept;
    void Newline() noexcept;

private:
    bool NewlineSeen_;
};

template <typename T>
struct AlwaysFalse : ftl::FalseType {};

// Optional string-like support through c_str() without a string header.
// Опциональная поддержка строковых типов через c_str() без string-заголовка.
template <typename T, typename = void>
struct HasCStr : ftl::FalseType {};
template <typename T>
struct HasCStr<T, ftl::VoidT<decltype(ftl::DeclVal<const T&>().c_str())>>
    : ftl::BoolConstant<ftl::IsConvertibleV<
          decltype(ftl::DeclVal<const T&>().c_str()), const char*>> {};

template <typename T>
struct IsPromptArg : ftl::FalseType {};
template <Size N>
struct IsPromptArg<const char[N]> : ftl::TrueType {};
template <>
struct IsPromptArg<const char*> : ftl::TrueType {};
template <>
struct IsPromptArg<const char* const> : ftl::TrueType {};
template <>
struct IsPromptArg<char*> : ftl::TrueType {};
template <>
struct IsPromptArg<char* const> : ftl::TrueType {};

bool ExtractBool(bool* out) noexcept;
bool ExtractChar(char* out) noexcept;
bool ExtractSigned(Int64 minValue, Int64 maxValue, Int64* out) noexcept;
bool ExtractUnsigned(Uint64 maxValue, Uint64* out) noexcept;
bool ExtractFloat(float* out) noexcept;
bool ExtractDouble(double* out) noexcept;
bool ExtractLongDouble(long double* out) noexcept;
bool ExtractString(char* buffer, Size capacity) noexcept;

template <typename T>
void AppendArgument(LineWriter& writer, const T& value) noexcept {
    using Decayed = ftl::DecayT<T>;
    if constexpr (ftl::IsSameV<Decayed, Manipulator>) {
        writer.Apply(value);
    } else if constexpr (ftl::IsArrayV<T>) {
        using Element = ftl::RemoveCvT<ftl::RemoveExtentT<T>>;
        if constexpr (ftl::IsSameV<Element, char>) {
            writer.AppendText(value);
        } else {
            static_assert(AlwaysFalse<T>::value,
                          "ftl::print: unsupported array type");
        }
    } else if constexpr (ftl::IsSameV<Decayed, ftl::NullptrType>) {
        writer.AppendNull();
    } else if constexpr (ftl::IsSameV<Decayed, bool>) {
        writer.AppendBool(value);
    } else if constexpr (ftl::IsSameV<Decayed, char>) {
        writer.AppendChar(value);
    } else if constexpr (ftl::IsIntegralV<Decayed>) {
        if constexpr (ftl::IsSignedV<Decayed>) {
            writer.AppendSigned(static_cast<Int64>(value));
        } else {
            writer.AppendUnsigned(static_cast<Uint64>(value));
        }
    } else if constexpr (ftl::IsFloatingPointV<Decayed>) {
        if constexpr (ftl::IsSameV<Decayed, long double>) {
            writer.AppendLongDouble(value);
        } else {
            writer.AppendDouble(static_cast<double>(value));
        }
    } else if constexpr (ftl::IsPointerV<Decayed>) {
        using Pointee = ftl::RemoveCvT<ftl::RemovePointerT<Decayed>>;
        if constexpr (ftl::IsSameV<Pointee, char>) {
            writer.AppendText(value);
        } else if constexpr (ftl::IsVoidV<Pointee> ||
                             ftl::IsObjectV<Pointee>) {
            writer.AppendPointer(static_cast<const void*>(value));
        } else {
            static_assert(AlwaysFalse<Decayed>::value,
                          "ftl::print: unsupported function pointer");
        }
    } else if constexpr (HasCStr<Decayed>::value) {
        writer.AppendText(value.c_str());
    } else {
        static_assert(AlwaysFalse<Decayed>::value,
                      "ftl::print: unsupported value type");
    }
}

template <typename T>
void AppendSeparated(LineWriter& writer, bool& first,
                     const T& value) noexcept {
    if constexpr (ftl::IsSameV<ftl::DecayT<T>, Manipulator>) {
        writer.Apply(value);
    } else {
        if (!first) {
            writer.AppendChar(' ');
        }
        first = false;
        AppendArgument(writer, value);
    }
}

template <typename T>
void ExtractValue(T& value) noexcept {
    using Decayed = ftl::RemoveCvT<T>;
    if constexpr (ftl::IsArrayV<T>) {
        using Element = ftl::RemoveCvT<ftl::RemoveExtentT<T>>;
        if constexpr (ftl::IsSameV<Element, char>) {
            static_cast<void>(ExtractString(value, sizeof(value)));
        } else {
            static_assert(AlwaysFalse<T>::value,
                          "ftl::input: only char arrays are supported");
        }
    } else if constexpr (ftl::IsSameV<Decayed, bool>) {
        bool parsed = false;
        if (ExtractBool(&parsed)) {
            value = parsed;
        }
    } else if constexpr (ftl::IsSameV<Decayed, char>) {
        char parsed = '\0';
        if (ExtractChar(&parsed)) {
            value = parsed;
        }
    } else if constexpr (ftl::IsIntegralV<Decayed>) {
        if constexpr (ftl::IsSignedV<Decayed>) {
            Int64 parsed = 0;
            const Int64 minValue =
                static_cast<Int64>(ftl::NumericLimits<Decayed>::min());
            const Int64 maxValue =
                static_cast<Int64>(ftl::NumericLimits<Decayed>::max());
            if (ExtractSigned(minValue, maxValue, &parsed)) {
                value = static_cast<Decayed>(parsed);
            }
        } else {
            Uint64 parsed = 0;
            const Uint64 maxValue =
                static_cast<Uint64>(ftl::NumericLimits<Decayed>::max());
            if (ExtractUnsigned(maxValue, &parsed)) {
                value = static_cast<Decayed>(parsed);
            }
        }
    } else if constexpr (ftl::IsSameV<Decayed, float>) {
        float parsed = 0.0f;
        if (ExtractFloat(&parsed)) {
            value = parsed;
        }
    } else if constexpr (ftl::IsSameV<Decayed, double>) {
        double parsed = 0.0;
        if (ExtractDouble(&parsed)) {
            value = parsed;
        }
    } else if constexpr (ftl::IsSameV<Decayed, long double>) {
        long double parsed = 0.0L;
        if (ExtractLongDouble(&parsed)) {
            value = parsed;
        }
    } else {
        static_assert(AlwaysFalse<Decayed>::value,
                      "ftl::input: unsupported value type");
    }
}

} // namespace detail

class PrintStream {
public:
    explicit constexpr PrintStream(bool autoNewline = false) noexcept
        : AutoNewline_(autoNewline) {}

    const PrintStream& operator<<(Manipulator manipulator) const noexcept {
        detail::LineWriter writer;
        writer.Apply(manipulator);
        return *this;
    }

    template <typename T,
              ftl::EnableIfT<
                  !ftl::IsSameV<ftl::DecayT<T>, Manipulator>, int> = 0>
    const PrintStream& operator<<(const T& value) const noexcept {
        detail::LineWriter writer;
        detail::AppendArgument(writer, value);
        if (AutoNewline_) {
            writer.Newline();
        }
        return *this;
    }

    template <typename... Args>
    const PrintStream& operator()(const Args&... args) const noexcept {
        detail::LineWriter writer;
        [[maybe_unused]] bool first = true;
        (detail::AppendSeparated(writer, first, args), ...);
        writer.Newline();
        return *this;
    }

    [[nodiscard]] constexpr bool AutoNewline() const noexcept {
        return AutoNewline_;
    }

private:
    bool AutoNewline_;
};

class InputProxy {
public:
    InputProxy() noexcept = default;

    InputProxy operator>>(const char* prompt) const noexcept {
        static_cast<void>(Prompt(prompt));
        return *this;
    }

    template <typename T,
              ftl::EnableIfT<!detail::IsPromptArg<T>::value, int> = 0>
    InputProxy operator>>(T& value) const noexcept {
        detail::ExtractValue(value);
        return *this;
    }

    [[nodiscard]] bool good() const noexcept { return InputOk(); }
    [[nodiscard]] bool fail() const noexcept { return InputFailed(); }
    [[nodiscard]] InputError error() const noexcept {
        return LastInputError();
    }
};

class ConsoleOutput {
public:
    InputProxy operator>>(const char* prompt) const noexcept {
        static_cast<void>(Prompt(prompt));
        return InputProxy{};
    }

    template <typename T,
              ftl::EnableIfT<!detail::IsPromptArg<T>::value, int> = 0>
    InputProxy operator>>(T& value) const noexcept {
        detail::ExtractValue(value);
        return InputProxy{};
    }
};

class ConsoleInput {
public:
    template <typename T>
    InputProxy operator>>(T& value) const noexcept {
        detail::ExtractValue(value);
        return InputProxy{};
    }

    [[nodiscard]] bool good() const noexcept { return InputOk(); }
    [[nodiscard]] bool fail() const noexcept { return InputFailed(); }
    [[nodiscard]] InputError error() const noexcept {
        return LastInputError();
    }
    void clear() const noexcept { ClearInputError(); }

    template <Size N>
    bool ReadLine(char (&buffer)[N]) const noexcept {
        return console::ReadLine(buffer, N);
    }
};

inline constexpr PrintStream print{false};
inline constexpr PrintStream println{true};

inline constexpr Manipulator clear = Manipulator::Clear;
inline constexpr Manipulator flush = Manipulator::Flush;
inline constexpr Manipulator endl = Manipulator::Endl;
inline constexpr Manipulator hex = Manipulator::Hex;
inline constexpr Manipulator dec = Manipulator::Dec;
inline constexpr Manipulator bin = Manipulator::Bin;
inline constexpr Manipulator boolalpha = Manipulator::BoolAlpha;
inline constexpr Manipulator noboolalpha = Manipulator::NoBoolAlpha;

inline constexpr ConsoleOutput output{};
inline constexpr ConsoleInput input{};

} // namespace console

using console::bin;
using console::boolalpha;
using console::clear;
using console::dec;
using console::endl;
using console::flush;
using console::hex;
using console::input;
using console::noboolalpha;
using console::output;
using console::print;
using console::println;

} // namespace ftl
