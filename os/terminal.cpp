#if !defined(_WIN32) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE 1
#endif

#include "os/terminal.hpp"

#include "sys.hpp"
#include "sys.hpp"
#include "cstr.hpp"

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
#include <io.h>
#include <windows.h>
#elif !defined(__EMSCRIPTEN__)
#include <fcntl.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>
#endif

namespace ftl {
namespace os {
namespace {

#if defined(_WIN32)
Error MapWin32TerminalError(unsigned long code) noexcept {
    switch (code) {
        case ERROR_INVALID_HANDLE:
            return Error::NotSupported;
        case ERROR_ACCESS_DENIED:
            return Error::PermissionDenied;
        case ERROR_NOT_ENOUGH_MEMORY:
        case ERROR_OUTOFMEMORY:
            return Error::OutOfMemory;
        case ERROR_INVALID_PARAMETER:
            return Error::InvalidArgument;
        case ERROR_OPERATION_ABORTED:
            return Error::Interrupted;
        default:
            return Error::IoError;
    }
}

bool FdToWindowsHandle(int fd, void** outHandle) noexcept {
    if (fd < 0 || outHandle == nullptr) {
        return false;
    }
    const IntPtr raw = static_cast<IntPtr>(::_get_osfhandle(fd));
    if (raw == -1 || raw == -2) {
        return false;
    }
    *outHandle = reinterpret_cast<void*>(raw);
    return true;
}
#elif !defined(__EMSCRIPTEN__)
Error MapTerminalErrno(int error) noexcept {
    if (error == ftl::sys::EBADF) {
        return Error::InvalidArgument;
    }
    if (error == ftl::sys::ENOTTY || error == ftl::sys::ENODEV || error == ftl::sys::ENOSYS ||
        error == ftl::sys::EINVAL) {
        return Error::NotSupported;
    }
    if (error == ftl::sys::EINTR) {
        return Error::Interrupted;
    }
    if (error == ftl::sys::EACCES || error == ftl::sys::EPERM) {
        return Error::PermissionDenied;
    }
#if 1
    if (error == ftl::sys::EOPNOTSUPP) {
        return Error::NotSupported;
    }
#endif
    return Error::IoError;
}

constexpr const char* kColorCapableTermHints[] = {
    "color", "xterm", "screen", "tmux", "rxvt",   "linux",  "vt",
    "ansi",  "cygwin", "kitty", "alacritty", "wezterm", "foot", "ghostty",
    "konsole", "iterm", "vte",
};

bool TermNameSuggestsColor(const char* term) noexcept {
    if (term == nullptr) {
        return false;
    }
    for (const char* hint : kColorCapableTermHints) {
        if (ftl::cstr::FindStr(term, hint) != nullptr) {
            return true;
        }
    }
    return false;
}

void MakeRawTermios(struct termios* state) noexcept {
    const tcflag_t ifClear = static_cast<tcflag_t>(
        IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL | IXON);
    state->c_iflag &= static_cast<tcflag_t>(~ifClear);
    state->c_oflag &= static_cast<tcflag_t>(
        ~static_cast<tcflag_t>(OPOST));
    const tcflag_t lClear = static_cast<tcflag_t>(
        ECHO | ECHONL | ICANON | ISIG | IEXTEN);
    state->c_lflag &= static_cast<tcflag_t>(~lClear);
    const tcflag_t cClear = static_cast<tcflag_t>(CSIZE | PARENB);
    state->c_cflag &= static_cast<tcflag_t>(~cClear);
    state->c_cflag |= static_cast<tcflag_t>(CS8);
    state->c_cc[VMIN] = static_cast<cc_t>(1);
    state->c_cc[VTIME] = static_cast<cc_t>(0);
}

void MakeCookedTermios(struct termios* state) noexcept {
    state->c_iflag |= static_cast<tcflag_t>(ICRNL | IXON);
    state->c_oflag |= static_cast<tcflag_t>(OPOST);
    state->c_lflag |= static_cast<tcflag_t>(
        ICANON | ECHO | ECHOE | ECHOK | ISIG | IEXTEN);
    state->c_lflag &= static_cast<tcflag_t>(
        ~static_cast<tcflag_t>(ECHONL));
    state->c_cc[VMIN] = static_cast<cc_t>(1);
    state->c_cc[VTIME] = static_cast<cc_t>(0);
}

Error EnableRawModeCaptured(int fd, void* outSavedState) noexcept {
    struct termios original {};
    if (::tcgetattr(fd, &original) != 0) {
        return MapTerminalErrno(ftl::sys::Errno());
    }
    struct termios raw = original;
    MakeRawTermios(&raw);
    if (::tcsetattr(fd, TCSANOW, &raw) != 0) {
        return MapTerminalErrno(ftl::sys::Errno());
    }
    ftl::mem::Copy(outSavedState, &original, sizeof(original));
    return Error::None;
}

Error RestoreRawModeState(int fd, const void* savedState) noexcept {
    struct termios original {};
    ftl::mem::Copy(&original, savedState, sizeof(original));
    if (::tcsetattr(fd, TCSANOW, &original) != 0) {
        return MapTerminalErrno(ftl::sys::Errno());
    }
    return Error::None;
}

Error ApplyStandaloneTerminalMode(int fd, bool enabled) noexcept {
    struct termios state {};
    if (::tcgetattr(fd, &state) != 0) {
        return MapTerminalErrno(ftl::sys::Errno());
    }
    if (enabled) {
        MakeRawTermios(&state);
    } else {
        MakeCookedTermios(&state);
    }
    if (::tcsetattr(fd, TCSANOW, &state) != 0) {
        return MapTerminalErrno(ftl::sys::Errno());
    }
    return Error::None;
}
#endif

} // namespace

bool IsTerminal(int fd) noexcept {
    if (fd < 0) {
        return false;
    }
#if defined(_WIN32)
    void* rawHandle = nullptr;
    if (!FdToWindowsHandle(fd, &rawHandle)) {
        return false;
    }
    DWORD mode = 0;
    return GetConsoleMode(static_cast<HANDLE>(rawHandle), &mode) != 0;
#elif defined(__EMSCRIPTEN__)
    static_cast<void>(fd);
    return false;
#else
    return ::isatty(fd) == 1;
#endif
}

bool SupportsColor(int fd) noexcept {
    if (!IsTerminal(fd)) {
        return false;
    }
#if defined(_WIN32)
    char noColor[2] = {0, 0};
    const DWORD noColorLength = GetEnvironmentVariableA(
        "NO_COLOR", noColor, static_cast<DWORD>(sizeof(noColor)));
    if (noColorLength > 0) {
        return false;
    }
    void* rawHandle = nullptr;
    if (!FdToWindowsHandle(fd, &rawHandle)) {
        return false;
    }
    HANDLE handle = static_cast<HANDLE>(rawHandle);
    DWORD mode = 0;
    if (GetConsoleMode(handle, &mode) == 0) {
        return false;
    }
#if defined(ENABLE_VIRTUAL_TERMINAL_PROCESSING)
    const DWORD vtFlag =
        static_cast<DWORD>(ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    if ((mode & vtFlag) != 0) {
        return true;
    }
    if (SetConsoleMode(handle, mode | vtFlag) == 0) {
        return false;
    }
    static_cast<void>(SetConsoleMode(handle, mode));
    return true;
#else
    static_cast<void>(mode);
    return false;
#endif
#elif defined(__EMSCRIPTEN__)
    return false;
#else
    const char* noColor = ftl::sys::Getenv("NO_COLOR");
    if (noColor != nullptr && noColor[0] != '\0') {
        return false;
    }
    const char* term = ftl::sys::Getenv("TERM");
    if (term == nullptr || term[0] == '\0' ||
        ftl::cstr::Cmp(term, "dumb") == 0) {
        return false;
    }
    const char* colorTerm = ftl::sys::Getenv("COLORTERM");
    if (colorTerm != nullptr && colorTerm[0] != '\0') {
        return true;
    }
    return TermNameSuggestsColor(term);
#endif
}

Error GetSize(int fd, Uint32* outRows, Uint32* outColumns) noexcept {
    if (outRows == nullptr || outColumns == nullptr) {
        return Error::InvalidArgument;
    }
    *outRows = 0;
    *outColumns = 0;
    if (fd < 0) {
        return Error::InvalidArgument;
    }
#if defined(_WIN32)
    void* rawHandle = nullptr;
    if (!FdToWindowsHandle(fd, &rawHandle)) {
        return Error::InvalidArgument;
    }
    CONSOLE_SCREEN_BUFFER_INFO info {};
    if (GetConsoleScreenBufferInfo(static_cast<HANDLE>(rawHandle), &info) ==
        0) {
        return MapWin32TerminalError(GetLastError());
    }
    const int rows = static_cast<int>(info.srWindow.Bottom) -
                     static_cast<int>(info.srWindow.Top) + 1;
    const int columns = static_cast<int>(info.srWindow.Right) -
                        static_cast<int>(info.srWindow.Left) + 1;
    if (rows <= 0 || columns <= 0) {
        return Error::NotSupported;
    }
    *outRows = static_cast<Uint32>(rows);
    *outColumns = static_cast<Uint32>(columns);
    return Error::None;
#elif defined(__EMSCRIPTEN__)
    return Error::NotSupported;
#else
    struct winsize dimensions {};
    if (::ioctl(fd, TIOCGWINSZ, &dimensions) != 0) {
        return MapTerminalErrno(ftl::sys::Errno());
    }
    if (dimensions.ws_row == 0 || dimensions.ws_col == 0) {
        return Error::NotSupported;
    }
    *outRows = static_cast<Uint32>(dimensions.ws_row);
    *outColumns = static_cast<Uint32>(dimensions.ws_col);
    return Error::None;
#endif
}

TerminalDimensions GetSizeOrDefault(int fd, Uint32 fallbackRows,
                                    Uint32 fallbackColumns) noexcept {
    Uint32 rows = 0;
    Uint32 columns = 0;
    if (GetSize(fd, &rows, &columns) == Error::None) {
        return TerminalDimensions{rows, columns};
    }
    TerminalDimensions fallback;
    fallback.Rows = fallbackRows != 0 ? fallbackRows : DefaultTerminalRows;
    fallback.Columns =
        fallbackColumns != 0 ? fallbackColumns : DefaultTerminalColumns;
    return fallback;
}

Error EnableAnsi(int fd) noexcept {
    if (fd < 0) {
        return Error::InvalidArgument;
    }
#if defined(_WIN32)
    void* rawHandle = nullptr;
    if (!FdToWindowsHandle(fd, &rawHandle)) {
        return Error::InvalidArgument;
    }
    HANDLE handle = static_cast<HANDLE>(rawHandle);
    DWORD mode = 0;
    if (GetConsoleMode(handle, &mode) == 0) {
        const DWORD code = GetLastError();
        if (code == ERROR_INVALID_HANDLE) {
            return Error::NotSupported;
        }
        return MapWin32TerminalError(code);
    }
#if defined(ENABLE_VIRTUAL_TERMINAL_PROCESSING)
    const DWORD vtFlag =
        static_cast<DWORD>(ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    if ((mode & vtFlag) != 0) {
        return Error::None;
    }
    if (SetConsoleMode(handle, mode | vtFlag) == 0) {
        const DWORD code = GetLastError();
        if (code == ERROR_INVALID_PARAMETER ||
            code == ERROR_INVALID_HANDLE ||
            code == ERROR_NOT_SUPPORTED) {
            return Error::NotSupported;
        }
        return MapWin32TerminalError(code);
    }
    return Error::None;
#else
    static_cast<void>(mode);
    return Error::NotSupported;
#endif
#elif defined(__EMSCRIPTEN__)
    return Error::NotSupported;
#else
    ftl::sys::Errno() = 0;
    if (::fcntl(fd, F_GETFD) < 0) {
        const int code = ftl::sys::Errno();
        if (code == ftl::sys::EBADF) {
            return Error::InvalidArgument;
        }
        return MapTerminalErrno(code);
    }
    if (!IsTerminal(fd)) {
        return Error::NotSupported;
    }
    return Error::None;
#endif
}

Error SetRawMode(int fd, bool enabled) noexcept {
    if (fd < 0) {
        return Error::InvalidArgument;
    }
#if defined(_WIN32)
    void* rawHandle = nullptr;
    if (!FdToWindowsHandle(fd, &rawHandle)) {
        return Error::InvalidArgument;
    }
    HANDLE handle = static_cast<HANDLE>(rawHandle);
    DWORD mode = 0;
    if (GetConsoleMode(handle, &mode) == 0) {
        const DWORD code = GetLastError();
        if (code == ERROR_INVALID_HANDLE) {
            return Error::NotSupported;
        }
        return MapWin32TerminalError(code);
    }
    const DWORD lineFlags = static_cast<DWORD>(
        ENABLE_ECHO_INPUT | ENABLE_LINE_INPUT | ENABLE_PROCESSED_INPUT);
    if (enabled) {
        mode &= ~lineFlags;
    } else {
        mode |= lineFlags;
    }
    if (SetConsoleMode(handle, mode) == 0) {
        const DWORD code = GetLastError();
        if (code == ERROR_INVALID_HANDLE) {
            return Error::NotSupported;
        }
        return MapWin32TerminalError(code);
    }
    return Error::None;
#elif defined(__EMSCRIPTEN__)
    static_cast<void>(enabled);
    return Error::NotSupported;
#else
    return ApplyStandaloneTerminalMode(fd, enabled);
#endif
}

RawModeGuard::RawModeGuard() noexcept = default;

RawModeGuard::RawModeGuard(int fd) noexcept {
    static_cast<void>(Enable(fd));
}

RawModeGuard::~RawModeGuard() noexcept {
    if (active_) {
        static_cast<void>(Disable());
    }
}

RawModeGuard::RawModeGuard(RawModeGuard&& other) noexcept
    : savedState_(other.savedState_),
      fd_(other.fd_),
      active_(other.active_),
      lastError_(other.lastError_) {
    other.savedState_ = Storage{};
    other.fd_ = -1;
    other.active_ = false;
    other.lastError_ = Error::None;
}

RawModeGuard& RawModeGuard::operator=(RawModeGuard&& other) noexcept {
    if (this != &other) {
        if (active_) {
            static_cast<void>(Disable());
        }
        savedState_ = other.savedState_;
        fd_ = other.fd_;
        active_ = other.active_;
        lastError_ = other.lastError_;
        other.savedState_ = Storage{};
        other.fd_ = -1;
        other.active_ = false;
        other.lastError_ = Error::None;
    }
    return *this;
}

Error RawModeGuard::Enable(int fd) noexcept {
    if (active_) {
        return Record(Error::Busy);
    }
    if (fd < 0) {
        return Record(Error::InvalidArgument);
    }
#if defined(_WIN32)
    void* rawHandle = nullptr;
    if (!FdToWindowsHandle(fd, &rawHandle)) {
        return Record(Error::InvalidArgument);
    }
    HANDLE handle = static_cast<HANDLE>(rawHandle);
    DWORD mode = 0;
    if (GetConsoleMode(handle, &mode) == 0) {
        const DWORD code = GetLastError();
        if (code == ERROR_INVALID_HANDLE) {
            return Record(Error::NotSupported);
        }
        return Record(MapWin32TerminalError(code));
    }
    const DWORD lineFlags = static_cast<DWORD>(
        ENABLE_ECHO_INPUT | ENABLE_LINE_INPUT | ENABLE_PROCESSED_INPUT);
    const DWORD rawMode = mode & ~lineFlags;
    if (SetConsoleMode(handle, rawMode) == 0) {
        const DWORD code = GetLastError();
        if (code == ERROR_INVALID_HANDLE) {
            return Record(Error::NotSupported);
        }
        return Record(MapWin32TerminalError(code));
    }
    savedState_.Words[0] = static_cast<Uint64>(mode);
    fd_ = fd;
    active_ = true;
    lastError_ = Error::None;
    return Error::None;
#elif defined(__EMSCRIPTEN__)
    return Record(Error::NotSupported);
#else
    static_assert(sizeof(Storage) >= sizeof(struct termios),
                  "RawModeGuard storage is too small for termios");
    static_assert(alignof(Storage) >= alignof(struct termios),
                  "RawModeGuard storage alignment is insufficient for termios");
    const Error error = EnableRawModeCaptured(fd, &savedState_);
    if (error != Error::None) {
        return Record(error);
    }
    fd_ = fd;
    active_ = true;
    lastError_ = Error::None;
    return Error::None;
#endif
}

Error RawModeGuard::Disable() noexcept {
    if (!active_) {
        return Record(Error::None);
    }
#if defined(_WIN32)
    void* rawHandle = nullptr;
    Error error = Error::None;
    if (!FdToWindowsHandle(fd_, &rawHandle)) {
        error = Error::InvalidArgument;
    } else if (SetConsoleMode(
                   static_cast<HANDLE>(rawHandle),
                   static_cast<DWORD>(savedState_.Words[0])) == 0) {
        const DWORD code = GetLastError();
        if (code == ERROR_INVALID_HANDLE) {
            error = Error::NotSupported;
        } else {
            error = MapWin32TerminalError(code);
        }
    }
    savedState_ = Storage{};
    fd_ = -1;
    active_ = false;
    return Record(error);
#elif defined(__EMSCRIPTEN__)
    savedState_ = Storage{};
    fd_ = -1;
    active_ = false;
    return Record(Error::NotSupported);
#else
    static_assert(sizeof(Storage) >= sizeof(struct termios),
                  "RawModeGuard storage is too small for termios");
    static_assert(alignof(Storage) >= alignof(struct termios),
                  "RawModeGuard storage alignment is insufficient for termios");
    const Error error = RestoreRawModeState(fd_, &savedState_);
    savedState_ = Storage{};
    fd_ = -1;
    active_ = false;
    return Record(error);
#endif
}

} // namespace os
} // namespace ftl
