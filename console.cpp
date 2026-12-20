#include "console.hpp"

#include "cstr.hpp"
#include "fmt.hpp"
#include "limits.hpp"
#include "mt.hpp"
#include "sys.hpp"
#include "traits.hpp"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX 1
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN 1
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#include <io.h>
#endif

namespace ftl {
namespace console {
namespace {

class ConsoleMutex {
public:
    ConsoleMutex() noexcept = default;
    ConsoleMutex(const ConsoleMutex&) = delete;
    ConsoleMutex& operator=(const ConsoleMutex&) = delete;

    void Lock() noexcept { Native_.lock(); }
    void Unlock() noexcept { Native_.unlock(); }

private:
    ftl::mt::Mutex Native_;
};

class StateLock {
public:
    explicit StateLock(ConsoleMutex& mutex) noexcept : Mutex_(mutex) {
        Mutex_.Lock();
    }
    ~StateLock() noexcept { Mutex_.Unlock(); }
    StateLock(const StateLock&) = delete;
    StateLock& operator=(const StateLock&) = delete;

private:
    ConsoleMutex& Mutex_;
};

bool IsTerminalFd(int fd) noexcept {
    if (fd < 0) {
        return false;
    }
#if defined(_WIN32)
    return ::_isatty(fd) != 0;
#else
    return ftl::sys::IsTtyFd(fd);
#endif
}

bool WriteAllToFd(int fd, const char* data, Size size) noexcept {
    if (fd < 0) {
        return false;
    }
#if defined(_WIN32)
    Size offset = 0;
    while (offset < size) {
        const Size remaining = size - offset;
        const unsigned int chunk =
            remaining > 0x40000000u
                ? 0x40000000u
                : static_cast<unsigned int>(remaining);
        const int written = ::_write(fd, data + offset, chunk);
        if (written < 0) {
            return false;
        }
        if (written == 0) {
            return false;
        }
        offset += static_cast<Size>(written);
    }
    return true;
#else
    return ftl::fmt::WriteAllFd(fd, data, size);
#endif
}

struct OutputState {
    ConsoleMutex Mutex;
    char Buffer[OutputBufferSize];
    Size Used;
    int Fd;
    bool UseSink;
    OutputSink Sink;
    void* SinkUser;
    bool Terminal;
    Uint32 NumberBase;
    bool BoolAlpha;
    Uint64 BytesWritten;
    Uint64 WriteCalls;
    Uint64 Flushes;
    Uint64 Clears;
    bool LastWriteOk;

    OutputState() noexcept
        : Buffer{},
          Used(0),
          Fd(1),
          UseSink(false),
          Sink(nullptr),
          SinkUser(nullptr),
          Terminal(IsTerminalFd(1)),
          NumberBase(10),
          BoolAlpha(false),
          BytesWritten(0),
          WriteCalls(0),
          Flushes(0),
          Clears(0),
          LastWriteOk(true) {}
};

OutputState& Output() noexcept {
    static OutputState state;
    return state;
}

bool EmitLocked(OutputState& state, const char* data, Size size) noexcept {
    if (size == 0) {
        return true;
    }
    bool ok = false;
    if (state.UseSink) {
        ok = state.Sink != nullptr && state.Sink(data, size, state.SinkUser);
    } else {
        ok = WriteAllToFd(state.Fd, data, size);
    }
    ++state.WriteCalls;
    if (ok) {
        state.BytesWritten += static_cast<Uint64>(size);
    }
    state.LastWriteOk = ok;
    return ok;
}

bool FlushLocked(OutputState& state) noexcept {
    if (state.Used == 0) {
        return true;
    }
    const bool ok = EmitLocked(state, state.Buffer, state.Used);
    state.Used = 0;
    if (ok) {
        ++state.Flushes;
    }
    return ok;
}

bool AppendBytesLocked(OutputState& state, const char* data, Size size) noexcept {
    if (size == 0) {
        return true;
    }
    if (data == nullptr) {
        return false;
    }
    if (size >= OutputBufferSize) {
        const bool flushed = FlushLocked(state);
        const bool emitted = EmitLocked(state, data, size);
        return flushed && emitted;
    }
    if (size > OutputBufferSize - state.Used) {
        if (!FlushLocked(state)) {
            return false;
        }
    }
    ftl::mem::Copy(state.Buffer + state.Used, data, size);
    state.Used += size;
    return true;
}

bool ClearTerminalLocked(OutputState& state) noexcept {
#if defined(_WIN32)
    if (!state.UseSink) {
        const intptr_t rawHandle = ::_get_osfhandle(state.Fd);
        HANDLE handle = reinterpret_cast<HANDLE>(rawHandle);
        DWORD mode = 0;
        if (handle != INVALID_HANDLE_VALUE &&
            ::GetConsoleMode(handle, &mode) != 0) {
            CONSOLE_SCREEN_BUFFER_INFO info{};
            if (::GetConsoleScreenBufferInfo(handle, &info) != 0) {
                const DWORD cells =
                    static_cast<DWORD>(info.dwSize.X) *
                    static_cast<DWORD>(info.dwSize.Y);
                const COORD home = {0, 0};
                DWORD written = 0;
                ::FillConsoleOutputCharacterA(handle, ' ', cells, home, &written);
                ::FillConsoleOutputAttribute(handle, info.wAttributes, cells, home,
                                             &written);
                ::SetConsoleCursorPosition(handle, home);
                return true;
            }
        }
    }
#endif
    static constexpr char kSequence[] = "\x1b[2J\x1b[H";
    return EmitLocked(state, kSequence, sizeof(kSequence) - 1);
}

Size FormatUnsignedDigits(char* out, Uint64 value, Uint32 base) noexcept {
    static constexpr char kHex[] = "0123456789abcdef";
    char reversed[64];
    Size count = 0;
    if (value == 0) {
        reversed[count++] = '0';
    } else {
        const Uint64 divisor = static_cast<Uint64>(base);
        while (value != 0) {
            const Size digit = static_cast<Size>(value % divisor);
            reversed[count++] = kHex[digit];
            value /= divisor;
        }
    }
    for (Size i = 0; i < count; ++i) {
        out[i] = reversed[count - 1 - i];
    }
    return count;
}

void AppendUnsignedBase(OutputState& state, Uint64 value) noexcept {
    char local[80];
    Size length = 0;
    const Uint32 base = state.NumberBase;
    length += FormatUnsignedDigits(local + length, value, base);
    static_cast<void>(AppendBytesLocked(state, local, length));
}

void AppendSignedBase(OutputState& state, Int64 value) noexcept {
    char local[80];
    Size length = 0;
    Uint64 magnitude = 0;
    if (value < 0) {
        local[length++] = '-';
        magnitude = static_cast<Uint64>(-(value + 1)) + 1u;
    } else {
        magnitude = static_cast<Uint64>(value);
    }
    length += FormatUnsignedDigits(local + length, magnitude, state.NumberBase);
    static_cast<void>(AppendBytesLocked(state, local, length));
}

enum class InputKind : Uint8 {
    Fd,
    Text,
    Callback,
};

struct InputState {
    ConsoleMutex Mutex;
    InputKind Kind;
    int Fd;
    const char* Text;
    Size TextLength;
    Size TextPos;
    InputReadFn Source;
    void* SourceUser;
    char Buffer[512];
    Size BufferPos;
    Size BufferLen;
    bool Eof;
    bool LastOk;
    InputError LastError;

    InputState() noexcept
        : Mutex(),
          Kind(InputKind::Fd),
          Fd(0),
          Text(nullptr),
          TextLength(0),
          TextPos(0),
          Source(nullptr),
          SourceUser(nullptr),
          Buffer{},
          BufferPos(0),
          BufferLen(0),
          Eof(false),
          LastOk(true),
          LastError(InputError::None) {}
};

InputState& Input() noexcept {
    static InputState state;
    return state;
}

void ResetInputStateLocked(InputState& state) noexcept {
    state.Kind = InputKind::Fd;
    state.Fd = 0;
    state.Text = nullptr;
    state.TextLength = 0;
    state.TextPos = 0;
    state.Source = nullptr;
    state.SourceUser = nullptr;
    state.BufferPos = 0;
    state.BufferLen = 0;
    state.Eof = false;
    state.LastOk = true;
    state.LastError = InputError::None;
}

void ReadRawLocked(InputState& state, char* out, Size capacity,
                   Size* outRead) noexcept {
    *outRead = 0;
    if (capacity == 0 || state.Eof) {
        return;
    }
    if (state.Kind == InputKind::Fd) {
        for (;;) {
            if (state.Fd < 0) {
                state.Eof = true;
                return;
            }
#if defined(_WIN32)
            const unsigned int chunk =
                capacity > 0x7FFFFFFFu
                    ? 0x7FFFFFFFu
                    : static_cast<unsigned int>(capacity);
            const long got = static_cast<long>(::_read(state.Fd, out, chunk));
#else
            const long got = ftl::sys::ReadFd(state.Fd, out, capacity);
#endif
            if (got < 0) {
#if defined(_WIN32)
                state.LastError = InputError::IoError;
                state.LastOk = false;
                state.Eof = true;
                return;
#else
                if (got == -ftl::sys::EINTR) {
                    continue;
                }
                state.LastError = InputError::IoError;
                state.LastOk = false;
                state.Eof = true;
                return;
#endif
            }
            if (got == 0) {
                state.Eof = true;
                return;
            }
            *outRead = static_cast<Size>(got);
            return;
        }
    }
    if (state.Kind == InputKind::Text) {
        if (state.Text == nullptr || state.TextPos >= state.TextLength) {
            state.Eof = true;
            return;
        }
        const Size available = state.TextLength - state.TextPos;
        const Size count = available < capacity ? available : capacity;
        ftl::mem::Copy(out, state.Text + state.TextPos, count);
        state.TextPos += count;
        *outRead = count;
        if (state.TextPos >= state.TextLength) {
            state.Eof = true;
        }
        return;
    }
    if (state.Source == nullptr) {
        state.Eof = true;
        return;
    }
    Size got = state.Source(out, capacity, state.SourceUser);
    if (got > capacity) {
        got = capacity;
    }
    if (got == 0) {
        state.Eof = true;
        return;
    }
    *outRead = got;
}

bool FillInputBufferLocked(InputState& state) noexcept {
    if (state.BufferPos < state.BufferLen) {
        return true;
    }
    state.BufferPos = 0;
    state.BufferLen = 0;
    if (state.Eof) {
        return false;
    }
    Size got = 0;
    ReadRawLocked(state, state.Buffer, sizeof(state.Buffer), &got);
    if (got == 0) {
        state.Eof = true;
        return false;
    }
    state.BufferLen = got;
    return true;
}

bool ReadLineLocked(InputState& state, char* out, Size capacity,
                    bool* truncated, Size* outLength) noexcept {
    if (outLength != nullptr) {
        *outLength = 0;
    }
    if (truncated != nullptr) {
        *truncated = false;
    }
    if (out != nullptr && capacity > 0) {
        out[0] = '\0';
    }
    Size written = 0;
    bool sawAny = false;
    bool cut = false;
    for (;;) {
        if (state.BufferPos >= state.BufferLen) {
            if (!FillInputBufferLocked(state)) {
                break;
            }
        }
        const char value = state.Buffer[state.BufferPos++];
        sawAny = true;
        if (value == '\n') {
            break;
        }
        if (value == '\r') {
            if (state.BufferPos >= state.BufferLen && !state.Eof) {
                static_cast<void>(FillInputBufferLocked(state));
            }
            if (state.BufferPos < state.BufferLen &&
                state.Buffer[state.BufferPos] == '\n') {
                ++state.BufferPos;
            }
            break;
        }
        if (out != nullptr && capacity > 0 && written + 1 < capacity) {
            out[written++] = value;
        } else {
            cut = true;
        }
    }
    if (out != nullptr && capacity > 0) {
        out[written] = '\0';
    }
    if (outLength != nullptr) {
        *outLength = written;
    }
    if (truncated != nullptr) {
        *truncated = cut;
    }
    return sawAny;
}

bool ReadInputLine(InputState& state, char* line, Size capacity, Size* length,
                   bool* truncated) noexcept {
    state.LastError = InputError::None;
    const bool got = ReadLineLocked(state, line, capacity, truncated, length);
    if (!got) {
        state.LastOk = false;
        if (state.LastError == InputError::None) {
            state.LastError = InputError::EndOfFile;
        }
        return false;
    }
    return true;
}

bool FailInvalid(InputState& state, InputError error = InputError::InvalidValue) noexcept {
    state.LastOk = false;
    state.LastError = error;
    return false;
}

bool FinishInput(InputState& state, bool ok) noexcept {
    state.LastOk = ok;
    state.LastError = ok ? InputError::None : InputError::InvalidValue;
    return ok;
}

bool IsSpace(char value) noexcept {
    return value == ' ' || value == '\t' || value == '\r' || value == '\n' ||
           value == '\v' || value == '\f';
}

void Trim(const char* text, Size length, Size* begin, Size* end) noexcept {
    Size first = 0;
    while (first < length && IsSpace(text[first])) {
        ++first;
    }
    Size last = length;
    while (last > first && IsSpace(text[last - 1])) {
        --last;
    }
    *begin = first;
    *end = last;
}

char LowerAscii(char value) noexcept {
    if (value >= 'A' && value <= 'Z') {
        return static_cast<char>(value - 'A' + 'a');
    }
    return value;
}

bool EqualsIgnoreCase(const char* text, Size length, const char* word) noexcept {
    Size index = 0;
    while (index < length && word[index] != '\0') {
        if (LowerAscii(text[index]) != word[index]) {
            return false;
        }
        ++index;
    }
    return index == length && word[index] == '\0';
}

int DigitValue(char value) noexcept {
    if (value >= '0' && value <= '9') {
        return value - '0';
    }
    if (value >= 'a' && value <= 'f') {
        return value - 'a' + 10;
    }
    if (value >= 'A' && value <= 'F') {
        return value - 'A' + 10;
    }
    return -1;
}

bool ParseUnsignedMagnitude(const char* text, Size begin, Size end,
                            Uint64 limit, Uint64* outMagnitude) noexcept {
    Size pos = begin;
    Uint32 base = 10;
    if (pos + 2 <= end && text[pos] == '0' &&
        (text[pos + 1] == 'x' || text[pos + 1] == 'X')) {
        base = 16;
        pos += 2;
    } else if (pos + 2 <= end && text[pos] == '0' &&
               (text[pos + 1] == 'b' || text[pos + 1] == 'B')) {
        base = 2;
        pos += 2;
    }
    if (pos >= end) {
        return false;
    }
    const Uint64 divisor = static_cast<Uint64>(base);
    Uint64 magnitude = 0;
    for (; pos < end; ++pos) {
        const int rawDigit = DigitValue(text[pos]);
        if (rawDigit < 0) {
            return false;
        }
        const Uint64 digit = static_cast<Uint64>(rawDigit);
        if (digit >= divisor || digit > limit) {
            return false;
        }
        if (magnitude > (limit - digit) / divisor) {
            return false;
        }
        magnitude = magnitude * divisor + digit;
    }
    *outMagnitude = magnitude;
    return true;
}

template <typename T>
bool ParseFloatText(InputState& state, char* line, bool truncated, Size begin,
                    Size end, T* out) noexcept {
    if (truncated || begin >= end) {
        return FailInvalid(state);
    }
    line[end] = '\0';
    const char* start = line + begin;
    const ftl::fmt::FloatParseResult parsedResult =
        ftl::fmt::ParseFloat(start);
    if (parsedResult.End == start || parsedResult.End != line + end ||
        parsedResult.Overflow || parsedResult.Underflow) {
        return FailInvalid(state);
    }
    const long double maximum =
        static_cast<long double>(ftl::NumericLimits<T>::max());
    const long double minimum =
        static_cast<long double>(ftl::NumericLimits<T>::lowest());
    if (parsedResult.Value > maximum || parsedResult.Value < minimum) {
        return FailInvalid(state);
    }
    *out = static_cast<T>(parsedResult.Value);
    return FinishInput(state, true);
}

} // namespace

namespace detail {

LineWriter::LineWriter() noexcept : NewlineSeen_(false) {
    Output().Mutex.Lock();
}

LineWriter::~LineWriter() noexcept {
    OutputState& state = Output();
    if (NewlineSeen_) {
        static_cast<void>(FlushLocked(state));
    }
    state.Mutex.Unlock();
}

void LineWriter::AppendBytes(const char* data, Size size) noexcept {
    if (data == nullptr || size == 0) {
        return;
    }
    if (ftl::mem::FindByte(data, '\n', size) != nullptr) {
        NewlineSeen_ = true;
    }
    static_cast<void>(AppendBytesLocked(Output(), data, size));
}

void LineWriter::AppendText(const char* text) noexcept {
    if (text == nullptr) {
        AppendNull();
        return;
    }
    const Size length = ftl::cstr::Len(text);
    AppendBytes(text, length);
}

void LineWriter::AppendChar(char value) noexcept {
    AppendBytes(&value, 1);
}

void LineWriter::AppendBool(bool value) noexcept {
    OutputState& state = Output();
    if (state.BoolAlpha) {
        if (value) {
            AppendBytes("true", 4);
        } else {
            AppendBytes("false", 5);
        }
        return;
    }
    AppendBytes(value ? "1" : "0", 1);
}

void LineWriter::AppendSigned(Int64 value) noexcept {
    AppendSignedBase(Output(), value);
}

void LineWriter::AppendUnsigned(Uint64 value) noexcept {
    AppendUnsignedBase(Output(), value);
}

void LineWriter::AppendDouble(double value) noexcept {
    char local[64];
    const Size length =
        ftl::fmt::FormatDouble(local, sizeof(local), value, 15);
    if (length == 0) {
        AppendBytes("0", 1);
        return;
    }
    AppendBytes(local, length);
}

void LineWriter::AppendLongDouble(long double value) noexcept {
    char local[96];
    const Size length =
        ftl::fmt::FormatLongDouble(local, sizeof(local), value, 18);
    if (length == 0) {
        AppendBytes("0", 1);
        return;
    }
    AppendBytes(local, length);
}

void LineWriter::AppendPointer(const void* value) noexcept {
    OutputState& state = Output();
    char local[80];
    local[0] = '0';
    local[1] = 'x';
    const Uint64 raw = static_cast<Uint64>(reinterpret_cast<UintPtr>(value));
    const Size length = 2 + FormatUnsignedDigits(local + 2, raw, 16);
    static_cast<void>(AppendBytesLocked(state, local, length));
}

void LineWriter::AppendNull() noexcept {
    AppendBytes("(null)", 6);
}

void LineWriter::Apply(Manipulator manipulator) noexcept {
    OutputState& state = Output();
    switch (manipulator) {
        case Manipulator::Clear:
            static_cast<void>(FlushLocked(state));
            if (state.Terminal) {
                static_cast<void>(ClearTerminalLocked(state));
            }
            ++state.Clears;
            NewlineSeen_ = false;
            break;
        case Manipulator::Flush:
            static_cast<void>(FlushLocked(state));
            NewlineSeen_ = false;
            break;
        case Manipulator::Endl:
            AppendBytes("\n", 1);
            static_cast<void>(FlushLocked(state));
            NewlineSeen_ = false;
            break;
        case Manipulator::Hex:
            state.NumberBase = 16;
            break;
        case Manipulator::Dec:
            state.NumberBase = 10;
            break;
        case Manipulator::Bin:
            state.NumberBase = 2;
            break;
        case Manipulator::BoolAlpha:
            state.BoolAlpha = true;
            break;
        case Manipulator::NoBoolAlpha:
            state.BoolAlpha = false;
            break;
    }
}

void LineWriter::Newline() noexcept {
    AppendBytes("\n", 1);
}

bool ExtractBool(bool* out) noexcept {
    if (out == nullptr) {
        InputState& state = Input();
        StateLock lock(state.Mutex);
        return FailInvalid(state, InputError::InvalidArgument);
    }
    InputState& state = Input();
    StateLock lock(state.Mutex);
    char line[128];
    Size length = 0;
    bool truncated = false;
    if (!ReadInputLine(state, line, sizeof(line), &length, &truncated)) {
        return false;
    }
    if (truncated) {
        return FailInvalid(state);
    }
    Size begin = 0;
    Size end = 0;
    Trim(line, length, &begin, &end);
    const char* text = line + begin;
    const Size count = end - begin;
    bool value = false;
    if (EqualsIgnoreCase(text, count, "y") ||
        EqualsIgnoreCase(text, count, "yes") ||
        EqualsIgnoreCase(text, count, "true") ||
        EqualsIgnoreCase(text, count, "1")) {
        value = true;
    } else if (EqualsIgnoreCase(text, count, "n") ||
               EqualsIgnoreCase(text, count, "no") ||
               EqualsIgnoreCase(text, count, "false") ||
               EqualsIgnoreCase(text, count, "0")) {
        value = false;
    } else {
        return FailInvalid(state);
    }
    *out = value;
    return FinishInput(state, true);
}

bool ExtractChar(char* out) noexcept {
    if (out == nullptr) {
        InputState& state = Input();
        StateLock lock(state.Mutex);
        return FailInvalid(state, InputError::InvalidArgument);
    }
    InputState& state = Input();
    StateLock lock(state.Mutex);
    char line[128];
    Size length = 0;
    bool truncated = false;
    if (!ReadInputLine(state, line, sizeof(line), &length, &truncated)) {
        return false;
    }
    if (truncated) {
        return FailInvalid(state);
    }
    Size begin = 0;
    Size end = 0;
    Trim(line, length, &begin, &end);
    if (begin >= end) {
        return FailInvalid(state);
    }
    *out = line[begin];
    return FinishInput(state, true);
}

bool ExtractSigned(Int64 minValue, Int64 maxValue, Int64* out) noexcept {
    if (out == nullptr) {
        InputState& state = Input();
        StateLock lock(state.Mutex);
        return FailInvalid(state, InputError::InvalidArgument);
    }
    InputState& state = Input();
    StateLock lock(state.Mutex);
    if (minValue > maxValue || minValue > 0) {
        return FailInvalid(state, InputError::InvalidArgument);
    }
    char line[256];
    Size length = 0;
    bool truncated = false;
    if (!ReadInputLine(state, line, sizeof(line), &length, &truncated)) {
        return false;
    }
    if (truncated) {
        return FailInvalid(state);
    }
    Size begin = 0;
    Size end = 0;
    Trim(line, length, &begin, &end);
    if (begin >= end) {
        return FailInvalid(state);
    }
    Size pos = begin;
    bool negative = false;
    if (line[pos] == '+' || line[pos] == '-') {
        negative = line[pos] == '-';
        ++pos;
    }
    if (pos >= end) {
        return FailInvalid(state);
    }
    const Uint64 positiveLimit = static_cast<Uint64>(maxValue);
    const Uint64 negativeLimit =
        static_cast<Uint64>(-(minValue + 1)) + 1u;
    if (negative && minValue == 0) {
        return FailInvalid(state);
    }
    const Uint64 limit = negative ? negativeLimit : positiveLimit;
    Uint64 magnitude = 0;
    if (!ParseUnsignedMagnitude(line, pos, end, limit, &magnitude)) {
        return FailInvalid(state);
    }
    Int64 result = 0;
    if (negative) {
        if (magnitude == static_cast<Uint64>(ftl::NumericLimits<Int64>::max()) + 1u) {
            result = ftl::NumericLimits<Int64>::min();
        } else {
            result = -static_cast<Int64>(magnitude);
        }
    } else {
        result = static_cast<Int64>(magnitude);
    }
    *out = result;
    return FinishInput(state, true);
}

bool ExtractUnsigned(Uint64 maxValue, Uint64* out) noexcept {
    if (out == nullptr) {
        InputState& state = Input();
        StateLock lock(state.Mutex);
        return FailInvalid(state, InputError::InvalidArgument);
    }
    InputState& state = Input();
    StateLock lock(state.Mutex);
    char line[256];
    Size length = 0;
    bool truncated = false;
    if (!ReadInputLine(state, line, sizeof(line), &length, &truncated)) {
        return false;
    }
    if (truncated) {
        return FailInvalid(state);
    }
    Size begin = 0;
    Size end = 0;
    Trim(line, length, &begin, &end);
    if (begin >= end) {
        return FailInvalid(state);
    }
    Size pos = begin;
    if (line[pos] == '+') {
        ++pos;
    } else if (line[pos] == '-') {
        return FailInvalid(state);
    }
    if (pos >= end) {
        return FailInvalid(state);
    }
    Uint64 magnitude = 0;
    if (!ParseUnsignedMagnitude(line, pos, end, maxValue, &magnitude)) {
        return FailInvalid(state);
    }
    *out = magnitude;
    return FinishInput(state, true);
}

bool ExtractFloat(float* out) noexcept {
    if (out == nullptr) {
        InputState& state = Input();
        StateLock lock(state.Mutex);
        return FailInvalid(state, InputError::InvalidArgument);
    }
    InputState& state = Input();
    StateLock lock(state.Mutex);
    char line[256];
    Size length = 0;
    bool truncated = false;
    if (!ReadInputLine(state, line, sizeof(line), &length, &truncated)) {
        return false;
    }
    Size begin = 0;
    Size end = 0;
    Trim(line, length, &begin, &end);
    return ParseFloatText(state, line, truncated, begin, end, out);
}

bool ExtractDouble(double* out) noexcept {
    if (out == nullptr) {
        InputState& state = Input();
        StateLock lock(state.Mutex);
        return FailInvalid(state, InputError::InvalidArgument);
    }
    InputState& state = Input();
    StateLock lock(state.Mutex);
    char line[256];
    Size length = 0;
    bool truncated = false;
    if (!ReadInputLine(state, line, sizeof(line), &length, &truncated)) {
        return false;
    }
    Size begin = 0;
    Size end = 0;
    Trim(line, length, &begin, &end);
    return ParseFloatText(state, line, truncated, begin, end, out);
}

bool ExtractLongDouble(long double* out) noexcept {
    if (out == nullptr) {
        InputState& state = Input();
        StateLock lock(state.Mutex);
        return FailInvalid(state, InputError::InvalidArgument);
    }
    InputState& state = Input();
    StateLock lock(state.Mutex);
    char line[256];
    Size length = 0;
    bool truncated = false;
    if (!ReadInputLine(state, line, sizeof(line), &length, &truncated)) {
        return false;
    }
    Size begin = 0;
    Size end = 0;
    Trim(line, length, &begin, &end);
    return ParseFloatText(state, line, truncated, begin, end, out);
}

bool ExtractString(char* buffer, Size capacity) noexcept {
    if (capacity > 0 && buffer == nullptr) {
        InputState& state = Input();
        StateLock lock(state.Mutex);
        return FailInvalid(state, InputError::InvalidArgument);
    }
    InputState& state = Input();
    StateLock lock(state.Mutex);
    Size length = 0;
    bool truncated = false;
    if (!ReadInputLine(state, buffer, capacity, &length, &truncated)) {
        if (buffer != nullptr && capacity > 0) {
            buffer[0] = '\0';
        }
        return false;
    }
    static_cast<void>(truncated);
    state.LastOk = true;
    state.LastError = InputError::None;
    return true;
}

} // namespace detail

void SetOutputFd(int fd) noexcept {
    OutputState& state = Output();
    StateLock lock(state.Mutex);
    static_cast<void>(FlushLocked(state));
    state.UseSink = false;
    state.Sink = nullptr;
    state.SinkUser = nullptr;
    state.Fd = fd;
    state.Terminal = IsTerminalFd(fd);
    state.LastWriteOk = true;
}

void SetOutputSink(OutputSink sink, void* user, bool terminal) noexcept {
    OutputState& state = Output();
    StateLock lock(state.Mutex);
    static_cast<void>(FlushLocked(state));
    if (sink == nullptr) {
        state.UseSink = false;
        state.Sink = nullptr;
        state.SinkUser = nullptr;
        state.Fd = 1;
        state.Terminal = IsTerminalFd(1);
    } else {
        state.UseSink = true;
        state.Sink = sink;
        state.SinkUser = user;
        state.Terminal = terminal;
    }
    state.LastWriteOk = true;
}

void ResetOutput() noexcept {
    OutputState& state = Output();
    StateLock lock(state.Mutex);
    static_cast<void>(FlushLocked(state));
    state.Used = 0;
    state.UseSink = false;
    state.Sink = nullptr;
    state.SinkUser = nullptr;
    state.Fd = 1;
    state.Terminal = IsTerminalFd(1);
    state.NumberBase = 10;
    state.BoolAlpha = false;
    state.BytesWritten = 0;
    state.WriteCalls = 0;
    state.Flushes = 0;
    state.Clears = 0;
    state.LastWriteOk = true;
}

void SetInputText(const char* text) noexcept {
    SetInputText(text, text != nullptr ? ftl::cstr::Len(text) : 0);
}

void SetInputText(const char* text, Size length) noexcept {
    InputState& state = Input();
    StateLock lock(state.Mutex);
    ResetInputStateLocked(state);
    state.Kind = InputKind::Text;
    state.Text = text;
    state.TextLength = text != nullptr ? length : 0;
}

void SetInputFd(int fd) noexcept {
    InputState& state = Input();
    StateLock lock(state.Mutex);
    ResetInputStateLocked(state);
    state.Kind = InputKind::Fd;
    state.Fd = fd;
}

void SetInputSource(InputReadFn source, void* user) noexcept {
    InputState& state = Input();
    StateLock lock(state.Mutex);
    ResetInputStateLocked(state);
    state.Kind = InputKind::Callback;
    state.Source = source;
    state.SourceUser = user;
}

void ResetInput() noexcept {
    InputState& state = Input();
    StateLock lock(state.Mutex);
    ResetInputStateLocked(state);
}

void Reset() noexcept {
    ResetOutput();
    ResetInput();
}

bool Flush() noexcept {
    OutputState& state = Output();
    StateLock lock(state.Mutex);
    return FlushLocked(state);
}

bool Clear() noexcept {
    OutputState& state = Output();
    StateLock lock(state.Mutex);
    bool ok = FlushLocked(state);
    if (state.Terminal) {
        ok = ClearTerminalLocked(state) && ok;
    }
    ++state.Clears;
    return ok;
}

bool Prompt(const char* text) noexcept {
    OutputState& state = Output();
    StateLock lock(state.Mutex);
    bool appended = true;
    if (text != nullptr) {
        const Size length = ftl::cstr::Len(text);
        if (length > 0) {
            appended = AppendBytesLocked(state, text, length);
        }
    }
    const bool flushed = FlushLocked(state);
    return appended && flushed;
}

Stats GetStats() noexcept {
    OutputState& state = Output();
    StateLock lock(state.Mutex);
    Stats stats{};
    stats.BytesWritten = state.BytesWritten;
    stats.WriteCalls = state.WriteCalls;
    stats.Flushes = state.Flushes;
    stats.Clears = state.Clears;
    stats.Buffered = state.Used;
    return stats;
}

bool ReadLine(char* buffer, Size capacity, Size* outLength) noexcept {
    if (outLength != nullptr) {
        *outLength = 0;
    }
    InputState& state = Input();
    StateLock lock(state.Mutex);
    if (capacity > 0 && buffer == nullptr) {
        return FailInvalid(state, InputError::InvalidArgument);
    }
    Size length = 0;
    bool truncated = false;
    if (!ReadInputLine(state, buffer, capacity, &length, &truncated)) {
        return false;
    }
    state.LastOk = true;
    state.LastError = InputError::None;
    static_cast<void>(truncated);
    if (outLength != nullptr) {
        *outLength = length;
    }
    return true;
}

bool InputOk() noexcept {
    InputState& state = Input();
    StateLock lock(state.Mutex);
    return state.LastOk;
}

bool InputFailed() noexcept {
    InputState& state = Input();
    StateLock lock(state.Mutex);
    return !state.LastOk;
}

InputError LastInputError() noexcept {
    InputState& state = Input();
    StateLock lock(state.Mutex);
    return state.LastError;
}

void ClearInputError() noexcept {
    InputState& state = Input();
    StateLock lock(state.Mutex);
    state.LastOk = true;
    state.LastError = InputError::None;
}

} // namespace console
} // namespace ftl
