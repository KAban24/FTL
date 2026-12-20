#include "process.hpp"

// Platform selection / Выбор платформы.
#if defined(__STDC_HOSTED__) && (__STDC_HOSTED__ == 0)
#ifndef FTL_OS_FREESTANDING
#define FTL_OS_FREESTANDING 1
#endif
#endif
#ifndef FTL_OS_FREESTANDING
#define FTL_OS_FREESTANDING 0
#endif

#if !FTL_OS_FREESTANDING && !defined(_WIN32) && !defined(__EMSCRIPTEN__)
// POSIX process backend headers / Заголовки POSIX-бэкенда процессов.
#include "sys.hpp"
#include "limits.hpp"
#include "cstr.hpp"
#include <fcntl.h>
#include "limits.hpp"
#include <poll.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <crt_externs.h>
#endif
#elif defined(_WIN32)
// Windows process backend headers / Заголовки Windows-бэкенда процессов.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#if !defined(_WIN32_WINNT)
#define _WIN32_WINNT 0x0601
#endif
#include <windows.h>
#include <tlhelp32.h>
#include "cstr.hpp"
#include "cstr.hpp"
#endif

#if !FTL_OS_FREESTANDING && !defined(_WIN32) && !defined(__EMSCRIPTEN__) && !defined(__APPLE__)
extern "C" char** environ;
#endif

namespace ftl {
namespace os {

// ---------------------------------------------------------------------------
// Common Process methods / Общие методы Process
// ---------------------------------------------------------------------------

Process::~Process() noexcept {
    Close();
}

Process::Process(Process&& other) noexcept
    : id_(other.id_),
      status_(other.status_),
      reaped_(other.reaped_),
      owned_(other.owned_),
      nativeProcess_(other.nativeProcess_),
      stdoutHandle_(other.stdoutHandle_),
      stderrHandle_(other.stderrHandle_),
      stdoutFd_(other.stdoutFd_),
      stderrFd_(other.stderrFd_) {
    other.id_ = kInvalidProcessId;
    other.status_ = ProcessStatus{};
    other.reaped_ = false;
    other.owned_ = false;
    other.nativeProcess_ = nullptr;
    other.stdoutHandle_ = nullptr;
    other.stderrHandle_ = nullptr;
    other.stdoutFd_ = -1;
    other.stderrFd_ = -1;
}

Process& Process::operator=(Process&& other) noexcept {
    if (this != &other) {
        Close();
        id_ = other.id_;
        status_ = other.status_;
        reaped_ = other.reaped_;
        owned_ = other.owned_;
        nativeProcess_ = other.nativeProcess_;
        stdoutHandle_ = other.stdoutHandle_;
        stderrHandle_ = other.stderrHandle_;
        stdoutFd_ = other.stdoutFd_;
        stderrFd_ = other.stderrFd_;

        other.id_ = kInvalidProcessId;
        other.status_ = ProcessStatus{};
        other.reaped_ = false;
        other.owned_ = false;
        other.nativeProcess_ = nullptr;
        other.stdoutHandle_ = nullptr;
        other.stderrHandle_ = nullptr;
        other.stdoutFd_ = -1;
        other.stderrFd_ = -1;
    }
    return *this;
}

ProcessId Process::Id() const noexcept {
    return id_;
}

bool Process::IsValid() const noexcept {
    return id_ != kInvalidProcessId;
}

Result<Process> Process::Spawn(const SpawnOptions& options) noexcept {
    return ::ftl::os::Spawn(options);
}

// ---------------------------------------------------------------------------
// Freestanding / Emscripten stubs / Заглушки freestanding и Emscripten
// ---------------------------------------------------------------------------
#if FTL_OS_FREESTANDING || defined(__EMSCRIPTEN__)

ProcessId CurrentProcessId() noexcept {
#if defined(__EMSCRIPTEN__)
    // Browsers expose a single virtual process context.
    // Браузерное окружение предоставляет один виртуальный процесс.
    return 1;
#else
    return kInvalidProcessId;
#endif
}

ProcessId ParentProcessId() noexcept {
    return kInvalidProcessId;
}

bool ProcessExists(ProcessId processId) noexcept {
#if defined(__EMSCRIPTEN__)
    return processId == 1;
#else
    (void)processId;
    return false;
#endif
}

Process Process::Current() noexcept {
    Process current;
    const ProcessId pid = CurrentProcessId();
    if (pid != kInvalidProcessId) {
        current.id_ = pid;
        current.owned_ = false;
    }
    return current;
}

void Process::Close() noexcept {
    id_ = kInvalidProcessId;
    status_ = ProcessStatus{};
    reaped_ = false;
    owned_ = false;
    nativeProcess_ = nullptr;
    stdoutHandle_ = nullptr;
    stderrHandle_ = nullptr;
    stdoutFd_ = -1;
    stderrFd_ = -1;
}

Result<ProcessStatus> Process::Wait() noexcept {
    if (id_ == kInvalidProcessId) {
        return Result<ProcessStatus>(Error::Closed);
    }
    if (!owned_) {
        return Result<ProcessStatus>(Error::InvalidArgument);
    }
    return Result<ProcessStatus>(Error::NotSupported);
}

Result<ProcessStatus> Process::TryWait() noexcept {
    if (id_ == kInvalidProcessId) {
        return Result<ProcessStatus>(Error::Closed);
    }
    if (!owned_) {
        return Result<ProcessStatus>(Error::InvalidArgument);
    }
    return Result<ProcessStatus>(Error::NotSupported);
}

Error Process::Kill() noexcept {
    if (id_ == kInvalidProcessId) {
        return Error::Closed;
    }
    if (!owned_) {
        return Error::InvalidArgument;
    }
    return Error::NotSupported;
}

Error Process::Terminate() noexcept {
    return Kill();
}

bool Process::IsRunning() noexcept {
    if (id_ == kInvalidProcessId) {
        return false;
    }
    if (!owned_) {
        return ProcessExists(id_);
    }
    return false;
}

Result<Size> Process::ReadStdout(char* buffer, Size capacity) noexcept {
    (void)buffer;
    (void)capacity;
    if (id_ == kInvalidProcessId || !owned_) {
        return Result<Size>(Error::Closed);
    }
    return Result<Size>(Error::NotSupported);
}

Result<Size> Process::ReadStderr(char* buffer, Size capacity) noexcept {
    (void)buffer;
    (void)capacity;
    if (id_ == kInvalidProcessId || !owned_) {
        return Result<Size>(Error::Closed);
    }
    return Result<Size>(Error::NotSupported);
}

Result<Process> Spawn(const SpawnOptions& options) noexcept {
    (void)options;
    return Result<Process>(Error::NotSupported);
}

Result<RunCaptureResult> RunCapture(const char* executable, const char* const* argv,
                                    char* stdoutBuffer, Size stdoutCapacity,
                                    char* stderrBuffer, Size stderrCapacity,
                                    Uint32 timeoutMilliseconds) noexcept {
    (void)executable;
    (void)argv;
    (void)stdoutBuffer;
    (void)stdoutCapacity;
    (void)stderrBuffer;
    (void)stderrCapacity;
    (void)timeoutMilliseconds;
    return Result<RunCaptureResult>(Error::NotSupported);
}

Result<RunCaptureResult> RunCapture(const SpawnOptions& options,
                                    char* stdoutBuffer, Size stdoutCapacity,
                                    char* stderrBuffer, Size stderrCapacity,
                                    Uint32 timeoutMilliseconds) noexcept {
    (void)options;
    (void)stdoutBuffer;
    (void)stdoutCapacity;
    (void)stderrBuffer;
    (void)stderrCapacity;
    (void)timeoutMilliseconds;
    return Result<RunCaptureResult>(Error::NotSupported);
}

// ---------------------------------------------------------------------------
// Windows backend / Бэкенд Windows
// ---------------------------------------------------------------------------
#elif defined(_WIN32)

namespace {

/// Map Win32 error codes to the stable `ftl::os::Error` enum.
/// Отобразить коды ошибок Win32 в стабильное перечисление `ftl::os::Error`.
Error MapWin32Error(DWORD code) noexcept {
    switch (code) {
        case ERROR_SUCCESS:
            return Error::None;
        case ERROR_FILE_NOT_FOUND:
        case ERROR_PATH_NOT_FOUND:
        case ERROR_INVALID_NAME:
        case ERROR_BAD_PATHNAME:
        case ERROR_DIRECTORY:
            return Error::NotFound;
        case ERROR_ACCESS_DENIED:
        case ERROR_PRIVILEGE_NOT_HELD:
            return Error::PermissionDenied;
        case ERROR_NOT_ENOUGH_MEMORY:
        case ERROR_OUTOFMEMORY:
            return Error::OutOfMemory;
        case ERROR_INVALID_PARAMETER:
        case ERROR_BAD_ARGUMENTS:
            return Error::InvalidArgument;
        case ERROR_ALREADY_EXISTS:
        case ERROR_FILE_EXISTS:
            return Error::AlreadyExists;
        case ERROR_BUSY:
        case ERROR_PIPE_BUSY:
        case ERROR_SHARING_VIOLATION:
        case ERROR_LOCK_VIOLATION:
            return Error::Busy;
        case ERROR_BROKEN_PIPE:
        case ERROR_NO_DATA:
            return Error::BrokenPipe;
        case ERROR_TIMEOUT:
            return Error::TimedOut;
        case ERROR_OPERATION_ABORTED:
            return Error::Interrupted;
        case ERROR_NO_MORE_ITEMS:
            return Error::WouldBlock;
        case ERROR_NOT_SUPPORTED:
        case ERROR_CALL_NOT_IMPLEMENTED:
            return Error::NotSupported;
        case ERROR_INSUFFICIENT_BUFFER:
        case ERROR_BUFFER_OVERFLOW:
            return Error::Overflow;
        case ERROR_INVALID_HANDLE:
            return Error::Closed;
        default:
            return Error::IoError;
    }
}

bool IsValidStdioMode(StdioMode mode) noexcept {
    return mode == StdioMode::Inherit || mode == StdioMode::Pipe || mode == StdioMode::Null;
}

Error ValidateArgvWindows(const char* const* argv) noexcept {
    if (argv == nullptr) {
        return Error::None;
    }
    constexpr Size kMaxEntries = 65536;
    for (Size i = 0; argv[i] != nullptr; ++i) {
        if (i >= kMaxEntries) {
            return Error::Overflow;
        }
    }
    return Error::None;
}

Error ValidateEnvWindows(const char* const* envp) noexcept {
    if (envp == nullptr) {
        return Error::None;
    }
    constexpr Size kMaxEntries = 65536;
    for (Size i = 0; envp[i] != nullptr; ++i) {
        if (i >= kMaxEntries) {
            return Error::Overflow;
        }
        const char* entry = envp[i];
        if (entry[0] == '=' || entry[0] == '\0') {
            return Error::InvalidArgument;
        }
        bool hasEquals = false;
        for (Size j = 0; entry[j] != '\0'; ++j) {
            if (entry[j] == '=') {
                hasEquals = true;
                break;
            }
        }
        if (!hasEquals) {
            return Error::InvalidArgument;
        }
    }
    return Error::None;
}

/// Convert UTF-8 to UTF-16 into a fixed stack buffer (includes the NUL).
/// Преобразовать UTF-8 в UTF-16 в фиксированный стековый буфер (включая NUL).
bool Utf8ToWide(const char* text, wchar_t* out, Size capacity, Error& error) noexcept {
    if (text == nullptr) {
        error = Error::InvalidArgument;
        return false;
    }
    if (capacity == 0) {
        error = Error::Overflow;
        return false;
    }
    if (text[0] == '\0') {
        out[0] = L'\0';
        return true;
    }
    if (capacity > static_cast<Size>(0x7FFFFFFFu)) {
        capacity = static_cast<Size>(0x7FFFFFFFu);
    }
    const int result = ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1,
                                              out, static_cast<int>(capacity));
    if (result == 0) {
        const DWORD code = ::GetLastError();
        error = (code == ERROR_INSUFFICIENT_BUFFER) ? Error::Overflow : Error::InvalidArgument;
        return false;
    }
    return true;
}

/// Append one UTF-16 character to a fixed command-line buffer.
/// Дописать один UTF-16 символ в фиксированный буфер командной строки.
bool AppendWideChar(wchar_t* out, Size capacity, Size& used, wchar_t value, Error& error) noexcept {
    if (used + 1 >= capacity) {
        error = Error::Overflow;
        return false;
    }
    out[used] = value;
    ++used;
    out[used] = L'\0';
    return true;
}

/// Append one quoted/escaped UTF-8 argument using MSVCRT quoting rules.
/// Дописать один аргумент UTF-8 с кавычками/экранированием по правилам MSVCRT.
bool AppendQuotedArgument(const char* argument, wchar_t* out, Size capacity,
                          Size& used, Error& error) noexcept {
    wchar_t token[4096];
    if (!Utf8ToWide(argument, token, sizeof(token) / sizeof(token[0]), error)) {
        return false;
    }
    const Size tokenLength = ftl::cstr::WLen(token);
    bool needsQuotes = tokenLength == 0;
    for (Size i = 0; i < tokenLength; ++i) {
        if (token[i] == L' ' || token[i] == L'\t' || token[i] == L'"') {
            needsQuotes = true;
            break;
        }
    }
    if (!needsQuotes) {
        for (Size i = 0; i < tokenLength; ++i) {
            if (!AppendWideChar(out, capacity, used, token[i], error)) {
                return false;
            }
        }
        return true;
    }
    if (!AppendWideChar(out, capacity, used, L'"', error)) {
        return false;
    }
    Size backslashes = 0;
    for (Size i = 0; i < tokenLength; ++i) {
        const wchar_t ch = token[i];
        if (ch == L'\\') {
            ++backslashes;
        } else if (ch == L'"') {
            for (Size k = 0; k < backslashes * 2 + 1; ++k) {
                if (!AppendWideChar(out, capacity, used, L'\\', error)) {
                    return false;
                }
            }
            backslashes = 0;
            if (!AppendWideChar(out, capacity, used, L'"', error)) {
                return false;
            }
        } else {
            for (Size k = 0; k < backslashes; ++k) {
                if (!AppendWideChar(out, capacity, used, L'\\', error)) {
                    return false;
                }
            }
            backslashes = 0;
            if (!AppendWideChar(out, capacity, used, ch, error)) {
                return false;
            }
        }
    }
    for (Size k = 0; k < backslashes * 2; ++k) {
        if (!AppendWideChar(out, capacity, used, L'\\', error)) {
            return false;
        }
    }
    return AppendWideChar(out, capacity, used, L'"', error);
}

/// Build a null-terminated UTF-16 command line from a null-terminated argv.
/// Построить NUL-терминированную UTF-16 командную строку из argv.
bool BuildCommandLine(const char* const* argv, wchar_t* out, Size capacity,
                      Error& error) noexcept {
    Size used = 0;
    out[0] = L'\0';
    bool first = true;
    for (Size i = 0; argv[i] != nullptr; ++i) {
        if (!first) {
            if (!AppendWideChar(out, capacity, used, L' ', error)) {
                return false;
            }
        }
        first = false;
        if (!AppendQuotedArgument(argv[i], out, capacity, used, error)) {
            return false;
        }
    }
    return true;
}

/// Encode an explicit null-terminated "NAME=VALUE" list as a UTF-16 block.
/// Закодировать явный null-терминированный список "NAME=VALUE" как UTF-16 блок.
bool BuildEnvironmentBlock(const char* const* envp, wchar_t* block, Size capacity,
                           Error& error) noexcept {
    Size used = 0;
    for (Size i = 0; envp[i] != nullptr; ++i) {
        const Size remaining = capacity - used;
        if (remaining < 2) {
            error = Error::Overflow;
            return false;
        }
        // Reserve one wchar_t for the final block terminator.
        // Оставляем один wchar_t под финальный терминатор блока.
        const Size convertCapacity = remaining - 1;
        const int result = ::MultiByteToWideChar(
            CP_UTF8, MB_ERR_INVALID_CHARS, envp[i], -1, block + used,
            static_cast<int>(convertCapacity > static_cast<Size>(0x7FFFFFFFu)
                                 ? static_cast<Size>(0x7FFFFFFFu)
                                 : convertCapacity));
        if (result == 0) {
            const DWORD code = ::GetLastError();
            error = (code == ERROR_INSUFFICIENT_BUFFER) ? Error::Overflow : Error::InvalidArgument;
            return false;
        }
        used += static_cast<Size>(result);
    }
    if (used == 0) {
        // Empty environment: two NULs terminate an empty Unicode block.
        // Пустое окружение: два NUL завершают пустой Unicode-блок.
        block[0] = L'\0';
        block[1] = L'\0';
    } else {
        block[used] = L'\0';
    }
    return true;
}

void CloseWinHandle(HANDLE& handle) noexcept {
    if (handle != nullptr && handle != INVALID_HANDLE_VALUE) {
        (void)::CloseHandle(handle);
    }
    handle = nullptr;
}

} // namespace

ProcessId CurrentProcessId() noexcept {
    return static_cast<ProcessId>(::GetCurrentProcessId());
}

ProcessId ParentProcessId() noexcept {
    const HANDLE snapshot = ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return kInvalidProcessId;
    }
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    const DWORD self = ::GetCurrentProcessId();
    ProcessId parent = kInvalidProcessId;
    if (::Process32FirstW(snapshot, &entry) != FALSE) {
        do {
            if (entry.th32ProcessID == self) {
                parent = static_cast<ProcessId>(entry.th32ParentProcessID);
                break;
            }
        } while (::Process32NextW(snapshot, &entry) != FALSE);
    }
    (void)::CloseHandle(snapshot);
    return parent;
}

bool ProcessExists(ProcessId processId) noexcept {
    if (processId == kInvalidProcessId ||
        processId > static_cast<ProcessId>(0xFFFFFFFFu)) {
        return false;
    }
#if defined(PROCESS_QUERY_LIMITED_INFORMATION)
    const DWORD access = PROCESS_QUERY_LIMITED_INFORMATION;
#else
    const DWORD access = PROCESS_QUERY_INFORMATION;
#endif
    const HANDLE handle =
        ::OpenProcess(access, FALSE, static_cast<DWORD>(processId));
    if (handle == nullptr) {
        return ::GetLastError() == ERROR_ACCESS_DENIED;
    }
    const DWORD wait = ::WaitForSingleObject(handle, 0);
    (void)::CloseHandle(handle);
    return wait == WAIT_TIMEOUT;
}

Process Process::Current() noexcept {
    Process current;
    const ProcessId pid = CurrentProcessId();
    if (pid != kInvalidProcessId) {
        current.id_ = pid;
        current.owned_ = false;
    }
    return current;
}

void Process::Close() noexcept {
    if (owned_ && nativeProcess_ != nullptr && !reaped_) {
        (void)Kill();
        (void)Wait();
    }
    HANDLE processHandle = static_cast<HANDLE>(nativeProcess_);
    HANDLE outHandle = static_cast<HANDLE>(stdoutHandle_);
    HANDLE errHandle = static_cast<HANDLE>(stderrHandle_);
    CloseWinHandle(processHandle);
    CloseWinHandle(outHandle);
    CloseWinHandle(errHandle);
    nativeProcess_ = nullptr;
    stdoutHandle_ = nullptr;
    stderrHandle_ = nullptr;
    stdoutFd_ = -1;
    stderrFd_ = -1;
    id_ = kInvalidProcessId;
    status_ = ProcessStatus{};
    reaped_ = false;
    owned_ = false;
}

Result<ProcessStatus> Process::Wait() noexcept {
    if (id_ == kInvalidProcessId) {
        return Result<ProcessStatus>(Error::Closed);
    }
    if (!owned_) {
        return Result<ProcessStatus>(Error::InvalidArgument);
    }
    if (reaped_) {
        ProcessStatus cached = status_;
        return Result<ProcessStatus>(static_cast<ProcessStatus&&>(cached));
    }
    if (nativeProcess_ == nullptr) {
        return Result<ProcessStatus>(Error::Closed);
    }
    const HANDLE handle = static_cast<HANDLE>(nativeProcess_);
    const DWORD wait = ::WaitForSingleObject(handle, INFINITE);
    if (wait != WAIT_OBJECT_0) {
        return Result<ProcessStatus>(wait == WAIT_FAILED
                                         ? MapWin32Error(::GetLastError())
                                         : Error::IoError);
    }
    DWORD exitCode = 0;
    if (::GetExitCodeProcess(handle, &exitCode) == FALSE) {
        return Result<ProcessStatus>(MapWin32Error(::GetLastError()));
    }
    status_ = ProcessStatus{};
    status_.state = ProcessState::Exited;
    status_.exitCode = static_cast<Int32>(static_cast<Uint32>(exitCode));
    status_.signal = 0;
    reaped_ = true;
    ProcessStatus cached = status_;
    return Result<ProcessStatus>(static_cast<ProcessStatus&&>(cached));
}

Result<ProcessStatus> Process::TryWait() noexcept {
    if (id_ == kInvalidProcessId) {
        return Result<ProcessStatus>(Error::Closed);
    }
    if (!owned_) {
        return Result<ProcessStatus>(Error::InvalidArgument);
    }
    if (reaped_) {
        ProcessStatus cached = status_;
        return Result<ProcessStatus>(static_cast<ProcessStatus&&>(cached));
    }
    if (nativeProcess_ == nullptr) {
        return Result<ProcessStatus>(Error::Closed);
    }
    const HANDLE handle = static_cast<HANDLE>(nativeProcess_);
    const DWORD wait = ::WaitForSingleObject(handle, 0);
    if (wait == WAIT_TIMEOUT) {
        return Result<ProcessStatus>(ProcessStatus{});
    }
    if (wait != WAIT_OBJECT_0) {
        return Result<ProcessStatus>(wait == WAIT_FAILED
                                         ? MapWin32Error(::GetLastError())
                                         : Error::IoError);
    }
    DWORD exitCode = 0;
    if (::GetExitCodeProcess(handle, &exitCode) == FALSE) {
        return Result<ProcessStatus>(MapWin32Error(::GetLastError()));
    }
    status_ = ProcessStatus{};
    status_.state = ProcessState::Exited;
    status_.exitCode = static_cast<Int32>(static_cast<Uint32>(exitCode));
    status_.signal = 0;
    reaped_ = true;
    ProcessStatus cached = status_;
    return Result<ProcessStatus>(static_cast<ProcessStatus&&>(cached));
}

Error Process::Kill() noexcept {
    if (id_ == kInvalidProcessId) {
        return Error::Closed;
    }
    if (!owned_) {
        return Error::InvalidArgument;
    }
    if (reaped_ || nativeProcess_ == nullptr) {
        return reaped_ ? Error::None : Error::Closed;
    }
    const HANDLE handle = static_cast<HANDLE>(nativeProcess_);
    const DWORD wait = ::WaitForSingleObject(handle, 0);
    if (wait == WAIT_OBJECT_0) {
        return Error::None;
    }
    if (wait == WAIT_FAILED) {
        return MapWin32Error(::GetLastError());
    }
    if (::TerminateProcess(handle, 137u) == FALSE) {
        return MapWin32Error(::GetLastError());
    }
    return Error::None;
}

Error Process::Terminate() noexcept {
    if (id_ == kInvalidProcessId) {
        return Error::Closed;
    }
    if (!owned_) {
        return Error::InvalidArgument;
    }
    if (reaped_ || nativeProcess_ == nullptr) {
        return reaped_ ? Error::None : Error::Closed;
    }
    const HANDLE handle = static_cast<HANDLE>(nativeProcess_);
    const DWORD wait = ::WaitForSingleObject(handle, 0);
    if (wait == WAIT_OBJECT_0) {
        return Error::None;
    }
    if (wait == WAIT_FAILED) {
        return MapWin32Error(::GetLastError());
    }
    if (::TerminateProcess(handle, 143u) == FALSE) {
        return MapWin32Error(::GetLastError());
    }
    return Error::None;
}

bool Process::IsRunning() noexcept {
    if (id_ == kInvalidProcessId) {
        return false;
    }
    if (!owned_) {
        return ProcessExists(id_);
    }
    if (reaped_) {
        return false;
    }
    Result<ProcessStatus> status = TryWait();
    if (!status) {
        return false;
    }
    return status.value.state == ProcessState::Running;
}

Result<Size> Process::ReadStdout(char* buffer, Size capacity) noexcept {
    if (id_ == kInvalidProcessId || !owned_) {
        return Result<Size>(Error::Closed);
    }
    if (stdoutHandle_ == nullptr || buffer == nullptr || capacity == 0) {
        return Result<Size>(Error::InvalidArgument);
    }
    const DWORD request = capacity > static_cast<Size>(0xFFFFFFFFu)
                              ? 0xFFFFFFFFu
                              : static_cast<DWORD>(capacity);
    DWORD read = 0;
    if (::ReadFile(static_cast<HANDLE>(stdoutHandle_), buffer, request, &read, nullptr) == FALSE) {
        const DWORD code = ::GetLastError();
        if (code == ERROR_BROKEN_PIPE) {
            return Result<Size>(static_cast<Size>(0));
        }
        return Result<Size>(MapWin32Error(code));
    }
    return Result<Size>(static_cast<Size>(read));
}

Result<Size> Process::ReadStderr(char* buffer, Size capacity) noexcept {
    if (id_ == kInvalidProcessId || !owned_) {
        return Result<Size>(Error::Closed);
    }
    if (stderrHandle_ == nullptr || buffer == nullptr || capacity == 0) {
        return Result<Size>(Error::InvalidArgument);
    }
    const DWORD request = capacity > static_cast<Size>(0xFFFFFFFFu)
                              ? 0xFFFFFFFFu
                              : static_cast<DWORD>(capacity);
    DWORD read = 0;
    if (::ReadFile(static_cast<HANDLE>(stderrHandle_), buffer, request, &read, nullptr) == FALSE) {
        const DWORD code = ::GetLastError();
        if (code == ERROR_BROKEN_PIPE) {
            return Result<Size>(static_cast<Size>(0));
        }
        return Result<Size>(MapWin32Error(code));
    }
    return Result<Size>(static_cast<Size>(read));
}

Result<Process> Spawn(const SpawnOptions& options) noexcept {
    if (options.executable == nullptr || options.executable[0] == '\0') {
        return Result<Process>(Error::InvalidArgument);
    }
    if (options.workingDirectory != nullptr && options.workingDirectory[0] == '\0') {
        return Result<Process>(Error::InvalidArgument);
    }
    if (!IsValidStdioMode(options.stdoutMode) || !IsValidStdioMode(options.stderrMode)) {
        return Result<Process>(Error::InvalidArgument);
    }
    Error error = ValidateArgvWindows(options.argv);
    if (error != Error::None) {
        return Result<Process>(error);
    }
    error = ValidateEnvWindows(options.envp);
    if (error != Error::None) {
        return Result<Process>(error);
    }

    const char* defaultArgv[2] = {options.executable, nullptr};
    const char* const* selectedArgv = options.argv;
    if (selectedArgv == nullptr || selectedArgv[0] == nullptr) {
        selectedArgv = defaultArgv;
    }

    wchar_t executableWide[4096];
    if (!Utf8ToWide(options.executable, executableWide,
                    sizeof(executableWide) / sizeof(executableWide[0]), error)) {
        return Result<Process>(error);
    }
    wchar_t commandLine[32768];
    if (!BuildCommandLine(selectedArgv, commandLine,
                          sizeof(commandLine) / sizeof(commandLine[0]), error)) {
        return Result<Process>(error);
    }
    wchar_t workingDirectoryWide[4096];
    if (options.workingDirectory != nullptr &&
        !Utf8ToWide(options.workingDirectory, workingDirectoryWide,
                    sizeof(workingDirectoryWide) / sizeof(workingDirectoryWide[0]), error)) {
        return Result<Process>(error);
    }
    wchar_t environmentBlock[32768];
    const bool explicitEnvironment = options.envp != nullptr;
    if (explicitEnvironment &&
        !BuildEnvironmentBlock(options.envp, environmentBlock,
                               sizeof(environmentBlock) / sizeof(environmentBlock[0]), error)) {
        return Result<Process>(error);
    }

    SECURITY_ATTRIBUTES security{};
    security.nLength = sizeof(security);
    security.bInheritHandle = TRUE;

    HANDLE outRead = nullptr;
    HANDLE outWrite = nullptr;
    HANDLE errRead = nullptr;
    HANDLE errWrite = nullptr;
    HANDLE outNull = nullptr;
    HANDLE errNull = nullptr;

    auto cleanupHandles = [&]() noexcept {
        CloseWinHandle(outRead);
        CloseWinHandle(outWrite);
        CloseWinHandle(errRead);
        CloseWinHandle(errWrite);
        CloseWinHandle(outNull);
        CloseWinHandle(errNull);
    };

    HANDLE outSource = nullptr;
    HANDLE errSource = nullptr;
    if (options.stdoutMode == StdioMode::Pipe) {
        if (::CreatePipe(&outRead, &outWrite, &security, 0) == FALSE) {
            const DWORD code = ::GetLastError();
            cleanupHandles();
            return Result<Process>(MapWin32Error(code));
        }
        if (::SetHandleInformation(outRead, HANDLE_FLAG_INHERIT, 0) == FALSE) {
            const DWORD code = ::GetLastError();
            cleanupHandles();
            return Result<Process>(MapWin32Error(code));
        }
        outSource = outWrite;
    } else if (options.stdoutMode == StdioMode::Null) {
        outNull = ::CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                &security, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (outNull == INVALID_HANDLE_VALUE) {
            const DWORD code = ::GetLastError();
            outNull = nullptr;
            cleanupHandles();
            return Result<Process>(MapWin32Error(code));
        }
        outSource = outNull;
    } else {
        outSource = ::GetStdHandle(STD_OUTPUT_HANDLE);
        if (outSource == INVALID_HANDLE_VALUE) {
            outSource = nullptr;
        }
    }

    if (options.stderrMode == StdioMode::Pipe) {
        if (::CreatePipe(&errRead, &errWrite, &security, 0) == FALSE) {
            const DWORD code = ::GetLastError();
            cleanupHandles();
            return Result<Process>(MapWin32Error(code));
        }
        if (::SetHandleInformation(errRead, HANDLE_FLAG_INHERIT, 0) == FALSE) {
            const DWORD code = ::GetLastError();
            cleanupHandles();
            return Result<Process>(MapWin32Error(code));
        }
        errSource = errWrite;
    } else if (options.stderrMode == StdioMode::Null) {
        errNull = ::CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                &security, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (errNull == INVALID_HANDLE_VALUE) {
            const DWORD code = ::GetLastError();
            errNull = nullptr;
            cleanupHandles();
            return Result<Process>(MapWin32Error(code));
        }
        errSource = errNull;
    } else {
        errSource = ::GetStdHandle(STD_ERROR_HANDLE);
        if (errSource == INVALID_HANDLE_VALUE) {
            errSource = nullptr;
        }
    }

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = ::GetStdHandle(STD_INPUT_HANDLE);
    startup.hStdOutput = outSource;
    startup.hStdError = errSource;

    PROCESS_INFORMATION processInfo{};
    DWORD flags = 0;
    if (explicitEnvironment) {
        flags |= CREATE_UNICODE_ENVIRONMENT;
    }
    const BOOL created = ::CreateProcessW(
        executableWide, commandLine, nullptr, nullptr, TRUE, flags,
        explicitEnvironment ? static_cast<LPVOID>(environmentBlock) : nullptr,
        options.workingDirectory != nullptr ? workingDirectoryWide : nullptr,
        &startup, &processInfo);
    if (created == FALSE) {
        const DWORD code = ::GetLastError();
        cleanupHandles();
        return Result<Process>(MapWin32Error(code));
    }

    // Parent no longer needs the child-side write ends / null handles.
    // Родителю больше не нужны пишущие концы и дескрипторы NUL потомка.
    if (outWrite != nullptr) {
        CloseWinHandle(outWrite);
    }
    if (errWrite != nullptr) {
        CloseWinHandle(errWrite);
    }
    if (outNull != nullptr) {
        CloseWinHandle(outNull);
    }
    if (errNull != nullptr) {
        CloseWinHandle(errNull);
    }
    CloseWinHandle(processInfo.hThread);

    Process child;
    child.id_ = static_cast<ProcessId>(processInfo.dwProcessId);
    child.status_ = ProcessStatus{};
    child.reaped_ = false;
    child.owned_ = true;
    child.nativeProcess_ = processInfo.hProcess;
    child.stdoutHandle_ = outRead;
    child.stderrHandle_ = errRead;
    child.stdoutFd_ = -1;
    child.stderrFd_ = -1;
    return Result<Process>(static_cast<Process&&>(child));
}

Result<RunCaptureResult> RunCapture(const char* executable, const char* const* argv,
                                    char* stdoutBuffer, Size stdoutCapacity,
                                    char* stderrBuffer, Size stderrCapacity,
                                    Uint32 timeoutMilliseconds) noexcept {
    SpawnOptions options;
    options.executable = executable;
    options.argv = argv;
    options.stdoutMode = StdioMode::Pipe;
    options.stderrMode = StdioMode::Pipe;
    return RunCapture(options, stdoutBuffer, stdoutCapacity,
                      stderrBuffer, stderrCapacity, timeoutMilliseconds);
}

Result<RunCaptureResult> RunCapture(const SpawnOptions& options,
                                    char* stdoutBuffer, Size stdoutCapacity,
                                    char* stderrBuffer, Size stderrCapacity,
                                    Uint32 timeoutMilliseconds) noexcept {
    if (stdoutBuffer == nullptr && stdoutCapacity != 0) {
        return Result<RunCaptureResult>(Error::InvalidArgument);
    }
    if (stderrBuffer == nullptr && stderrCapacity != 0) {
        return Result<RunCaptureResult>(Error::InvalidArgument);
    }
    SpawnOptions effective = options;
    effective.stdoutMode = StdioMode::Pipe;
    effective.stderrMode = StdioMode::Pipe;
    Result<Process> spawned = Spawn(effective);
    if (!spawned) {
        return Result<RunCaptureResult>(spawned.error);
    }
    Process child = static_cast<Process&&>(spawned.value);
    if (child.nativeProcess_ == nullptr || child.stdoutHandle_ == nullptr ||
        child.stderrHandle_ == nullptr) {
        child.Close();
        return Result<RunCaptureResult>(Error::IoError);
    }

    struct PipeReader {
        HANDLE handle = nullptr;
        char* buffer = nullptr;
        Size capacity = 0;
        Size length = 0;
        bool truncated = false;
        bool eof = false;
    };
    PipeReader readers[2];
    readers[0].handle = static_cast<HANDLE>(child.stdoutHandle_);
    readers[0].buffer = stdoutBuffer;
    readers[0].capacity = stdoutCapacity;
    readers[1].handle = static_cast<HANDLE>(child.stderrHandle_);
    readers[1].buffer = stderrBuffer;
    readers[1].capacity = stderrCapacity;

    const Uint64 start = static_cast<Uint64>(::GetTickCount64());
    const Uint64 deadline = timeoutMilliseconds == 0
                                ? 0
                                : start + static_cast<Uint64>(timeoutMilliseconds);
    const HANDLE processHandle = static_cast<HANDLE>(child.nativeProcess_);
    char scratch[512];
    for (;;) {
        if (readers[0].eof && readers[1].eof) {
            break;
        }
        const bool processExited = ::WaitForSingleObject(processHandle, 0) == WAIT_OBJECT_0;
        bool madeProgress = false;
        for (Size i = 0; i < 2; ++i) {
            PipeReader& reader = readers[i];
            if (reader.eof) {
                continue;
            }
            DWORD available = 0;
            if (::PeekNamedPipe(reader.handle, nullptr, 0, nullptr, &available, nullptr) == FALSE) {
                const DWORD code = ::GetLastError();
                if (code == ERROR_BROKEN_PIPE) {
                    reader.eof = true;
                    continue;
                }
                const Error mapped = MapWin32Error(code);
                child.Close();
                return Result<RunCaptureResult>(mapped);
            }
            if (available == 0) {
                if (processExited) {
                    reader.eof = true;
                }
                continue;
            }
            for (;;) {
                const Size room = reader.length < reader.capacity
                                      ? reader.capacity - reader.length
                                      : 0;
                char* const destination = room > 0 ? reader.buffer + reader.length : scratch;
                const Size want = room > 0 ? room : sizeof(scratch);
                const Size bounded = available < want
                                         ? static_cast<Size>(available)
                                         : want;
                const DWORD request = bounded > static_cast<Size>(0xFFFFFFFFu)
                                          ? 0xFFFFFFFFu
                                          : static_cast<DWORD>(bounded);
                DWORD got = 0;
                if (::ReadFile(reader.handle, destination, request, &got, nullptr) == FALSE) {
                    const DWORD code = ::GetLastError();
                    if (code == ERROR_BROKEN_PIPE) {
                        reader.eof = true;
                        break;
                    }
                    const Error mapped = MapWin32Error(code);
                    child.Close();
                    return Result<RunCaptureResult>(mapped);
                }
                if (got == 0) {
                    break;
                }
                madeProgress = true;
                if (room > 0) {
                    reader.length += static_cast<Size>(got);
                } else {
                    reader.truncated = true;
                }
                available -= got;
                if (available == 0) {
                    break;
                }
            }
        }
        if (timeoutMilliseconds != 0 &&
            static_cast<Uint64>(::GetTickCount64()) >= deadline) {
            (void)child.Kill();
            (void)child.Wait();
            return Result<RunCaptureResult>(Error::TimedOut);
        }
        if (!madeProgress && !processExited) {
            ::Sleep(1);
        }
    }

    Result<ProcessStatus> status = child.Wait();
    if (!status) {
        const Error error = status.error;
        child.Close();
        return Result<RunCaptureResult>(error);
    }
    RunCaptureResult result;
    result.status = status.value;
    result.stdoutLength = readers[0].length;
    result.stderrLength = readers[1].length;
    result.stdoutTruncated = readers[0].truncated;
    result.stderrTruncated = readers[1].truncated;
    return Result<RunCaptureResult>(static_cast<RunCaptureResult&&>(result));
}

// ---------------------------------------------------------------------------
// POSIX backend / Бэкенд POSIX
// ---------------------------------------------------------------------------
#else

namespace {

/// Map POSIX errno values to the stable `ftl::os::Error` enum.
/// Отобразить значения POSIX errno в стабильное перечисление `ftl::os::Error`.
Error MapErrno(int errorNumber) noexcept {
    switch (errorNumber) {
        case 0:
            return Error::None;
        case ftl::sys::EINTR:
            return Error::Interrupted;
        case ftl::sys::EAGAIN:
#if 0
        case ftl::sys::EWOULDBLOCK:
#endif
            return Error::WouldBlock;
        case ftl::sys::ENOENT:
        case ftl::sys::ESRCH:
        case ftl::sys::ECHILD:
            return Error::NotFound;
        case ftl::sys::EACCES:
        case ftl::sys::EPERM:
            return Error::PermissionDenied;
        case ftl::sys::EEXIST:
            return Error::AlreadyExists;
        case ftl::sys::ENOMEM:
            return Error::OutOfMemory;
        case ftl::sys::EINVAL:
        case ftl::sys::EFAULT:
            return Error::InvalidArgument;
        case ftl::sys::EBUSY:
        case ftl::sys::ETXTBSY:
            return Error::Busy;
        case ftl::sys::EPIPE:
            return Error::BrokenPipe;
        case ftl::sys::ETIMEDOUT:
            return Error::TimedOut;
        case ftl::sys::EOVERFLOW:
        case ftl::sys::ERANGE:
        case ftl::sys::E2BIG:
        case ftl::sys::ENAMETOOLONG:
            return Error::Overflow;
        case ftl::sys::ENOSYS:
#if 1
        case ftl::sys::ENOTSUP:
#endif
#if 0
        case ftl::sys::EOPNOTSUPP:
#endif
            return Error::NotSupported;
        case ftl::sys::EIO:
            return Error::IoError;
        default:
            return Error::Unknown;
    }
}

char* const* GetPosixEnvironment() noexcept {
#if defined(__APPLE__)
    return *_NSGetEnviron();
#else
    return environ;
#endif
}

void CloseFdPair(int fds[2]) noexcept {
    if (fds[0] >= 0) {
        (void)::close(fds[0]);
        fds[0] = -1;
    }
    if (fds[1] >= 0) {
        (void)::close(fds[1]);
        fds[1] = -1;
    }
}

bool SetCloexec(int fd) noexcept {
    const int flags = ::fcntl(fd, F_GETFD);
    if (flags < 0) {
        return false;
    }
    return ::fcntl(fd, F_SETFD, flags | FD_CLOEXEC) == 0;
}

/// Create a pipe with FD_CLOEXEC on both ends and move both fds above 2.
/// Создать pipe с FD_CLOEXEC на обоих концах и перенести дескрипторы выше 2.
///
/// Moving descriptors above the standard streams guarantees that later `dup2`
/// redirections in the child cannot clobber the exec error pipe or a sibling
/// pipe, even if the parent had closed stdin/stdout/stderr before spawning.
/// Перенос дескрипторов выше стандартных потоков гарантирует, что последующие
/// `dup2` в потомке не перезапишут pipe ошибок exec или соседний pipe, даже
/// если родитель закрыл stdin/stdout/stderr до запуска.
bool CreateCloexecPipe(int fds[2], int& errorOut) noexcept {
    fds[0] = -1;
    fds[1] = -1;
    int raw[2] = {-1, -1};
    if (::pipe(raw) != 0) {
        errorOut = ftl::sys::Errno();
        return false;
    }
    if (!SetCloexec(raw[0]) || !SetCloexec(raw[1])) {
        errorOut = ftl::sys::Errno();
        (void)::close(raw[0]);
        (void)::close(raw[1]);
        return false;
    }
    for (int i = 0; i < 2; ++i) {
        if (raw[i] <= 2) {
            const int moved = ::fcntl(raw[i], F_DUPFD, 3);
            if (moved < 0) {
                errorOut = ftl::sys::Errno();
                (void)::close(raw[0]);
                (void)::close(raw[1]);
                return false;
            }
            if (!SetCloexec(moved)) {
                errorOut = ftl::sys::Errno();
                (void)::close(moved);
                (void)::close(raw[0]);
                (void)::close(raw[1]);
                return false;
            }
            (void)::close(raw[i]);
            raw[i] = moved;
        }
    }
    fds[0] = raw[0];
    fds[1] = raw[1];
    return true;
}

/// Validate a null-terminated argv pointer array without dereferencing entries.
/// Проверить null-терминированный массив argv без разыменования элементов.
Error ValidateArgv(const char* const* argv) noexcept {
    if (argv == nullptr) {
        return Error::None;
    }
    constexpr Size kMaxEntries = 65536;
    for (Size i = 0; argv[i] != nullptr; ++i) {
        if (i >= kMaxEntries) {
            return Error::Overflow;
        }
    }
    return Error::None;
}

/// Validate an explicit environment array (non-empty NAME before first '=').
/// Проверить явный массив окружения (непустое ИМЯ до первого '=').
Error ValidateEnv(const char* const* envp) noexcept {
    if (envp == nullptr) {
        return Error::None;
    }
    constexpr Size kMaxEntries = 65536;
    for (Size i = 0; envp[i] != nullptr; ++i) {
        if (i >= kMaxEntries) {
            return Error::Overflow;
        }
        const char* entry = envp[i];
        if (entry[0] == '=' || entry[0] == '\0') {
            return Error::InvalidArgument;
        }
        bool hasEquals = false;
        for (Size j = 0; entry[j] != '\0'; ++j) {
            if (entry[j] == '=') {
                hasEquals = true;
                break;
            }
        }
        if (!hasEquals) {
            return Error::InvalidArgument;
        }
    }
    return Error::None;
}

bool IsValidStdioMode(StdioMode mode) noexcept {
    return mode == StdioMode::Inherit || mode == StdioMode::Pipe || mode == StdioMode::Null;
}

Size TextLength(const char* text) noexcept {
    Size length = 0;
    while (text[length] != '\0') {
        ++length;
    }
    return length;
}

bool ContainsSlash(const char* text) noexcept {
    for (Size i = 0; text[i] != '\0'; ++i) {
        if (text[i] == '/') {
            return true;
        }
    }
    return false;
}

bool HasPathPrefix(const char* entry) noexcept {
    return entry[0] == 'P' && entry[1] == 'A' && entry[2] == 'T' && entry[3] == 'H' &&
           entry[4] == '=';
}

const char* FindPathInEnvironment(char* const* env) noexcept {
    if (env == nullptr) {
        return nullptr;
    }
    for (Size i = 0; env[i] != nullptr; ++i) {
        const char* entry = env[i];
        if (HasPathPrefix(entry)) {
            return entry + 5;
        }
    }
    return nullptr;
}

char* const* ToNativeArgv(const char* const* argv) noexcept {
    return const_cast<char* const*>(argv);
}

/// Write the errno value to the exec error pipe using only async-signal-safe I/O.
/// Записать errno в pipe ошибок exec с использованием только async-signal-safe I/O.
void WriteChildError(int fd, int errorNumber) noexcept {
    const char* cursor = reinterpret_cast<const char*>(&errorNumber);
    Size remaining = sizeof(errorNumber);
    while (remaining > 0) {
        const ssize_t written = ::write(fd, cursor, remaining);
        if (written < 0) {
            if (ftl::sys::Errno() == ftl::sys::EINTR) {
                continue;
            }
            break;
        }
        if (written == 0) {
            break;
        }
        cursor += written;
        remaining -= static_cast<Size>(written);
    }
}

/// Report a child setup failure to the parent and terminate without stdio.
/// Сообщить родителю об ошибке настройки потомка и завершиться без stdio.
[[noreturn]] void ChildFail(int errorFd, int errorNumber) noexcept {
    WriteChildError(errorFd, errorNumber);
    if (errorFd > STDERR_FILENO) {
        (void)::close(errorFd);
    }
    // Close standard streams explicitly so a failed exec leaves no descriptors
    // for descriptor-tracking tools; the kernel would close them at _exit anyway.
    // Явно закрываем стандартные потоки, чтобы неудачный exec не оставлял
    // дескрипторов для трекеров; ядро всё равно закроет их при _exit.
    (void)::close(STDIN_FILENO);
    (void)::close(STDOUT_FILENO);
    (void)::close(STDERR_FILENO);
    ::_exit(127);
}

/// Connect one standard descriptor to a pipe, null device, or leave inherited.
/// Подключить стандартный дескриптор к pipe, null-устройству или оставить унаследованным.
///
/// Runs in the forked child and uses only async-signal-safe system calls.
/// Выполняется в порождённом потомке и использует только async-signal-safe вызовы.
void ChildSetupStdio(StdioMode mode, int pipeWriteFd, int targetFd, int errorFd) noexcept {
    if (mode == StdioMode::Inherit) {
        return;
    }
    if (mode == StdioMode::Null) {
        const int nullFd = ::open("/dev/null", O_WRONLY);
        if (nullFd < 0) {
            ChildFail(errorFd, ftl::sys::Errno());
        }
        if (nullFd != targetFd) {
            if (::dup2(nullFd, targetFd) < 0) {
                ChildFail(errorFd, ftl::sys::Errno());
            }
            (void)::close(nullFd);
        }
        return;
    }
    if (pipeWriteFd < 0) {
        ChildFail(errorFd, ftl::sys::EBADF);
    }
    if (pipeWriteFd != targetFd) {
        if (::dup2(pipeWriteFd, targetFd) < 0) {
            ChildFail(errorFd, ftl::sys::Errno());
        }
        (void)::close(pipeWriteFd);
    }
}

/// Resolve the executable via PATH and call execve directly (no shell fallback).
/// Найти исполняемый файл в PATH и вызвать execve напрямую (без оболочки).
///
/// Returns an errno value on failure; only returns if execve failed for every
/// candidate. Backslashes/quotes/shell metacharacters are never interpreted.
/// Возвращает errno при ошибке; возвращается только если execve не удался для
/// всех кандидатов. Метасимволы оболочки никогда не интерпретируются.
int ExecWithPathSearch(const char* executable, char* const* argv, char* const* env) noexcept {
    if (ContainsSlash(executable)) {
        (void)::execve(executable, argv, env);
        return ftl::sys::Errno();
    }
    const char* pathValue = FindPathInEnvironment(env);
    if (pathValue == nullptr) {
        pathValue = "/bin:/usr/bin";
    }
    const Size executableLength = TextLength(executable);
    constexpr Size kCandidateCapacity = 4096;
    char candidateBuffer[kCandidateCapacity];
    const char* cursor = pathValue;
    int savedError = 0;
    for (;;) {
        const char* colon = nullptr;
        for (const char* scan = cursor; *scan != '\0'; ++scan) {
            if (*scan == ':') {
                colon = scan;
                break;
            }
        }
        const Size segmentLength =
            colon != nullptr ? static_cast<Size>(colon - cursor) : TextLength(cursor);
        const char* candidate = nullptr;
        if (segmentLength == 0) {
            // Empty PATH segment means the current working directory.
            // Пустой сегмент PATH означает текущий рабочий каталог.
            candidate = executable;
        } else if (segmentLength + 1u + executableLength + 1u > kCandidateCapacity) {
            if (savedError == 0) {
                savedError = ftl::sys::ENAMETOOLONG;
            }
        } else {
            Size pos = 0;
            for (Size i = 0; i < segmentLength; ++i) {
                candidateBuffer[pos] = cursor[i];
                ++pos;
            }
            candidateBuffer[pos] = '/';
            ++pos;
            for (Size i = 0; i < executableLength; ++i) {
                candidateBuffer[pos] = executable[i];
                ++pos;
            }
            candidateBuffer[pos] = '\0';
            candidate = candidateBuffer;
        }
        if (candidate != nullptr) {
            (void)::execve(candidate, argv, env);
            const int code = ftl::sys::Errno();
            if (code == ftl::sys::ENOENT || code == ftl::sys::ENOTDIR) {
                // Try the next PATH entry.
                // Пробуем следующую запись PATH.
            } else if (code == ftl::sys::EACCES) {
                // Remember EACCES and keep searching: a later directory may work.
                // Запоминаем EACCES и ищем дальше: следующий каталог может подойти.
                savedError = ftl::sys::EACCES;
            } else if (code == ftl::sys::ENAMETOOLONG) {
                if (savedError == 0) {
                    savedError = ftl::sys::ENAMETOOLONG;
                }
            } else {
                return code;
            }
        }
        if (colon == nullptr) {
            break;
        }
        cursor = colon + 1;
    }
    return savedError != 0 ? savedError : ftl::sys::ENOENT;
}

/// Decode a raw POSIX wait status into the portable `ProcessStatus` shape.
/// Расшифровать сырой статус ожидания POSIX в переносимую форму `ProcessStatus`.
void DecodeWaitStatus(int rawStatus, ProcessStatus& status) noexcept {
    status = ProcessStatus{};
    if (WIFEXITED(rawStatus)) {
        status.state = ProcessState::Exited;
        status.exitCode = static_cast<Int32>(WEXITSTATUS(rawStatus));
    } else if (WIFSIGNALED(rawStatus)) {
        status.state = ProcessState::Signaled;
        status.signal = static_cast<Int32>(WTERMSIG(rawStatus));
    } else {
        // waitpid is called without WUNTRACED/WCONTINUED, so this is unexpected.
        // waitpid вызывается без WUNTRACED/WCONTINUED, поэтому это неожиданно.
        status.state = ProcessState::Running;
    }
}

/// Read monotonic milliseconds for RunCapture timeout deadlines.
/// Прочитать монотонные миллисекунды для дедлайнов таймаута RunCapture.
bool NowMonotonicMilliseconds(Uint64& out) noexcept {
    ftl::sys::Timespec ts{};
    if (ftl::sys::ClockGettimeRaw(ftl::sys::ClockMonotonic, &ts) < 0) {
        return false;
    }
    if (ts.Seconds < 0 || ts.Nanoseconds < 0) {
        return false;
    }
    out = static_cast<Uint64>(ts.Seconds) * 1000u +
          static_cast<Uint64>(ts.Nanoseconds) / 1000000u;
    return true;
}

struct PipeDrain {
    int fd = -1;
    char* buffer = nullptr;
    Size capacity = 0;
    Size length = 0;
    bool truncated = false;
    bool eof = false;
};

/// Drain one readable chunk from a pipe without ever overflowing the destination.
/// Вычитать один доступный кусок из pipe без переполнения буфера назначения.
Error DrainPipeOnce(PipeDrain& pipe) noexcept {
    char scratch[512];
    const Size room = pipe.length < pipe.capacity ? pipe.capacity - pipe.length : 0;
    char* destination = scratch;
    Size want = sizeof(scratch);
    if (room > 0) {
        destination = pipe.buffer + pipe.length;
        want = room;
    }
    for (;;) {
        const ssize_t count = ::read(pipe.fd, destination, want);
        if (count < 0) {
            if (ftl::sys::Errno() == ftl::sys::EINTR) {
                continue;
            }
            if (ftl::sys::Errno() == ftl::sys::EAGAIN || ftl::sys::Errno() == ftl::sys::EWOULDBLOCK) {
                return Error::None;
            }
            return MapErrno(ftl::sys::Errno());
        }
        if (count == 0) {
            pipe.eof = true;
            return Error::None;
        }
        const Size got = static_cast<Size>(count);
        if (room > 0) {
            pipe.length += got;
        } else {
            pipe.truncated = true;
        }
        return Error::None;
    }
}

} // namespace

ProcessId CurrentProcessId() noexcept {
    const pid_t pid = ::getpid();
    if (pid <= 0) {
        return kInvalidProcessId;
    }
    return static_cast<ProcessId>(pid);
}

ProcessId ParentProcessId() noexcept {
    const pid_t pid = ::getppid();
    if (pid <= 0) {
        return kInvalidProcessId;
    }
    return static_cast<ProcessId>(pid);
}

bool ProcessExists(ProcessId processId) noexcept {
    if (processId == kInvalidProcessId) {
        return false;
    }
    if (processId > static_cast<ProcessId>(ftl::NumericLimits<pid_t>::max())) {
        return false;
    }
    const pid_t pid = static_cast<pid_t>(processId);
    for (;;) {
        if (::kill(pid, 0) == 0) {
            return true;
        }
        if (ftl::sys::Errno() == ftl::sys::EPERM) {
            return true;
        }
        if (ftl::sys::Errno() == ftl::sys::EINTR) {
            continue;
        }
        return false;
    }
}

Process Process::Current() noexcept {
    Process current;
    const ProcessId pid = CurrentProcessId();
    if (pid != kInvalidProcessId) {
        current.id_ = pid;
        current.owned_ = false;
    }
    return current;
}

void Process::Close() noexcept {
    if (owned_ && id_ != kInvalidProcessId && !reaped_) {
        (void)Kill();
        (void)Wait();
    }
    if (stdoutFd_ >= 0) {
        (void)::close(stdoutFd_);
    }
    if (stderrFd_ >= 0) {
        (void)::close(stderrFd_);
    }
    id_ = kInvalidProcessId;
    status_ = ProcessStatus{};
    reaped_ = false;
    owned_ = false;
    nativeProcess_ = nullptr;
    stdoutHandle_ = nullptr;
    stderrHandle_ = nullptr;
    stdoutFd_ = -1;
    stderrFd_ = -1;
}

Result<ProcessStatus> Process::Wait() noexcept {
    if (id_ == kInvalidProcessId) {
        return Result<ProcessStatus>(Error::Closed);
    }
    if (!owned_) {
        return Result<ProcessStatus>(Error::InvalidArgument);
    }
    if (reaped_) {
        ProcessStatus cached = status_;
        return Result<ProcessStatus>(static_cast<ProcessStatus&&>(cached));
    }
    const pid_t pid = static_cast<pid_t>(id_);
    constexpr int kNoOptions = 0;
    for (;;) {
        int rawStatus = 0;
        const pid_t result = ::waitpid(pid, &rawStatus, kNoOptions);
        if (result == pid) {
            DecodeWaitStatus(rawStatus, status_);
            reaped_ = true;
            ProcessStatus cached = status_;
            return Result<ProcessStatus>(static_cast<ProcessStatus&&>(cached));
        }
        if (result < 0 && ftl::sys::Errno() == ftl::sys::EINTR) {
            continue;
        }
        if (result < 0) {
            return Result<ProcessStatus>(MapErrno(ftl::sys::Errno()));
        }
        return Result<ProcessStatus>(Error::Unknown);
    }
}

Result<ProcessStatus> Process::TryWait() noexcept {
    if (id_ == kInvalidProcessId) {
        return Result<ProcessStatus>(Error::Closed);
    }
    if (!owned_) {
        return Result<ProcessStatus>(Error::InvalidArgument);
    }
    if (reaped_) {
        ProcessStatus cached = status_;
        return Result<ProcessStatus>(static_cast<ProcessStatus&&>(cached));
    }
    const pid_t pid = static_cast<pid_t>(id_);
    for (;;) {
        int rawStatus = 0;
        const pid_t result = ::waitpid(pid, &rawStatus, WNOHANG);
        if (result == 0) {
            return Result<ProcessStatus>(ProcessStatus{});
        }
        if (result == pid) {
            DecodeWaitStatus(rawStatus, status_);
            reaped_ = true;
            ProcessStatus cached = status_;
            return Result<ProcessStatus>(static_cast<ProcessStatus&&>(cached));
        }
        if (result < 0 && ftl::sys::Errno() == ftl::sys::EINTR) {
            continue;
        }
        if (result < 0) {
            return Result<ProcessStatus>(MapErrno(ftl::sys::Errno()));
        }
        return Result<ProcessStatus>(Error::Unknown);
    }
}

Error Process::Kill() noexcept {
    if (id_ == kInvalidProcessId) {
        return Error::Closed;
    }
    if (!owned_) {
        return Error::InvalidArgument;
    }
    if (reaped_) {
        return Error::None;
    }
    const pid_t pid = static_cast<pid_t>(id_);
    for (;;) {
        if (::kill(pid, SIGKILL) == 0) {
            return Error::None;
        }
        if (ftl::sys::Errno() == ftl::sys::EINTR) {
            continue;
        }
        return MapErrno(ftl::sys::Errno());
    }
}

Error Process::Terminate() noexcept {
    if (id_ == kInvalidProcessId) {
        return Error::Closed;
    }
    if (!owned_) {
        return Error::InvalidArgument;
    }
    if (reaped_) {
        return Error::None;
    }
    const pid_t pid = static_cast<pid_t>(id_);
    for (;;) {
        if (::kill(pid, SIGTERM) == 0) {
            return Error::None;
        }
        if (ftl::sys::Errno() == ftl::sys::EINTR) {
            continue;
        }
        return MapErrno(ftl::sys::Errno());
    }
}

bool Process::IsRunning() noexcept {
    if (id_ == kInvalidProcessId) {
        return false;
    }
    if (!owned_) {
        return ProcessExists(id_);
    }
    if (reaped_) {
        return false;
    }
    Result<ProcessStatus> status = TryWait();
    if (!status) {
        return false;
    }
    return status.value.state == ProcessState::Running;
}

Result<Size> Process::ReadStdout(char* buffer, Size capacity) noexcept {
    if (id_ == kInvalidProcessId || !owned_) {
        return Result<Size>(Error::Closed);
    }
    if (stdoutFd_ < 0 || buffer == nullptr || capacity == 0) {
        return Result<Size>(Error::InvalidArgument);
    }
    for (;;) {
        const ssize_t count = ::read(stdoutFd_, buffer, capacity);
        if (count < 0) {
            if (ftl::sys::Errno() == ftl::sys::EINTR) {
                continue;
            }
            return Result<Size>(MapErrno(ftl::sys::Errno()));
        }
        return Result<Size>(static_cast<Size>(count));
    }
}

Result<Size> Process::ReadStderr(char* buffer, Size capacity) noexcept {
    if (id_ == kInvalidProcessId || !owned_) {
        return Result<Size>(Error::Closed);
    }
    if (stderrFd_ < 0 || buffer == nullptr || capacity == 0) {
        return Result<Size>(Error::InvalidArgument);
    }
    for (;;) {
        const ssize_t count = ::read(stderrFd_, buffer, capacity);
        if (count < 0) {
            if (ftl::sys::Errno() == ftl::sys::EINTR) {
                continue;
            }
            return Result<Size>(MapErrno(ftl::sys::Errno()));
        }
        return Result<Size>(static_cast<Size>(count));
    }
}

Result<Process> Spawn(const SpawnOptions& options) noexcept {
    if (options.executable == nullptr || options.executable[0] == '\0') {
        return Result<Process>(Error::InvalidArgument);
    }
    if (options.workingDirectory != nullptr && options.workingDirectory[0] == '\0') {
        return Result<Process>(Error::InvalidArgument);
    }
    if (!IsValidStdioMode(options.stdoutMode) || !IsValidStdioMode(options.stderrMode)) {
        return Result<Process>(Error::InvalidArgument);
    }
    Error error = ValidateArgv(options.argv);
    if (error != Error::None) {
        return Result<Process>(error);
    }
    error = ValidateEnv(options.envp);
    if (error != Error::None) {
        return Result<Process>(error);
    }

    const char* defaultArgv[2] = {options.executable, nullptr};
    const char* const* selectedArgv = options.argv;
    if (selectedArgv == nullptr || selectedArgv[0] == nullptr) {
        selectedArgv = defaultArgv;
    }
    char* const* const nativeArgv = ToNativeArgv(selectedArgv);
    char* const* const nativeEnv =
        options.envp != nullptr ? ToNativeArgv(options.envp) : GetPosixEnvironment();

    int execErrPipe[2] = {-1, -1};
    int outPipe[2] = {-1, -1};
    int errPipe[2] = {-1, -1};
    int pipeError = 0;
    if (!CreateCloexecPipe(execErrPipe, pipeError)) {
        return Result<Process>(MapErrno(pipeError));
    }
    if (options.stdoutMode == StdioMode::Pipe) {
        if (!CreateCloexecPipe(outPipe, pipeError)) {
            CloseFdPair(execErrPipe);
            return Result<Process>(MapErrno(pipeError));
        }
    }
    if (options.stderrMode == StdioMode::Pipe) {
        if (!CreateCloexecPipe(errPipe, pipeError)) {
            CloseFdPair(execErrPipe);
            if (options.stdoutMode == StdioMode::Pipe) {
                CloseFdPair(outPipe);
            }
            return Result<Process>(MapErrno(pipeError));
        }
    }

    const pid_t pid = ::fork();
    if (pid < 0) {
        const int forkError = ftl::sys::Errno();
        CloseFdPair(execErrPipe);
        if (options.stdoutMode == StdioMode::Pipe) {
            CloseFdPair(outPipe);
        }
        if (options.stderrMode == StdioMode::Pipe) {
            CloseFdPair(errPipe);
        }
        return Result<Process>(MapErrno(forkError));
    }
    if (pid == 0) {
        // Child path: only async-signal-safe system calls and local loops.
        // Путь потомка: только async-signal-safe системные вызовы и локальные циклы.
        (void)::close(execErrPipe[0]);
        if (options.stdoutMode == StdioMode::Pipe) {
            (void)::close(outPipe[0]);
        }
        if (options.stderrMode == StdioMode::Pipe) {
            (void)::close(errPipe[0]);
        }
        ChildSetupStdio(options.stdoutMode, outPipe[1], STDOUT_FILENO, execErrPipe[1]);
        ChildSetupStdio(options.stderrMode, errPipe[1], STDERR_FILENO, execErrPipe[1]);
        if (options.workingDirectory != nullptr) {
            if (::chdir(options.workingDirectory) != 0) {
                ChildFail(execErrPipe[1], ftl::sys::Errno());
            }
        }
        const int execError =
            ExecWithPathSearch(options.executable, nativeArgv, nativeEnv);
        ChildFail(execErrPipe[1], execError);
    }

    // Parent path: close child-side ends and wait for exec completion/error.
    // Путь родителя: закрываем концы потомка и ждём завершения exec или ошибки.
    (void)::close(execErrPipe[1]);
    execErrPipe[1] = -1;
    if (options.stdoutMode == StdioMode::Pipe) {
        (void)::close(outPipe[1]);
        outPipe[1] = -1;
    }
    if (options.stderrMode == StdioMode::Pipe) {
        (void)::close(errPipe[1]);
        errPipe[1] = -1;
    }

    int childError = 0;
    ssize_t readCount = 0;
    for (;;) {
        readCount = ::read(execErrPipe[0], &childError, sizeof(childError));
        if (readCount < 0 && ftl::sys::Errno() == ftl::sys::EINTR) {
            continue;
        }
        break;
    }
    const int readError = readCount < 0 ? ftl::sys::Errno() : 0;
    (void)::close(execErrPipe[0]);
    execErrPipe[0] = -1;

    if (readCount == static_cast<ssize_t>(sizeof(childError))) {
        // The child failed before or during exec; reap it before reporting.
        // Потомок не смог выполнить exec; реапим его до возврата ошибки.
        int rawStatus = 0;
        for (;;) {
            const pid_t reaped = ::waitpid(pid, &rawStatus, 0);
            if (reaped == pid) {
                break;
            }
            if (reaped < 0 && ftl::sys::Errno() == ftl::sys::EINTR) {
                continue;
            }
            break;
        }
        if (options.stdoutMode == StdioMode::Pipe) {
            CloseFdPair(outPipe);
        }
        if (options.stderrMode == StdioMode::Pipe) {
            CloseFdPair(errPipe);
        }
        return Result<Process>(MapErrno(childError));
    }
    if (readCount != 0) {
        // Unexpected read failure/partial error record: never leak the child.
        // Неожиданный сбой чтения/частичная запись: не допускаем утечку потомка.
        (void)::kill(pid, SIGKILL);
        int rawStatus = 0;
        for (;;) {
            const pid_t reaped = ::waitpid(pid, &rawStatus, 0);
            if (reaped == pid) {
                break;
            }
            if (reaped < 0 && ftl::sys::Errno() == ftl::sys::EINTR) {
                continue;
            }
            break;
        }
        if (options.stdoutMode == StdioMode::Pipe) {
            CloseFdPair(outPipe);
        }
        if (options.stderrMode == StdioMode::Pipe) {
            CloseFdPair(errPipe);
        }
        return Result<Process>(readCount < 0 ? MapErrno(readError) : Error::IoError);
    }

    Process child;
    child.id_ = static_cast<ProcessId>(pid);
    child.status_ = ProcessStatus{};
    child.reaped_ = false;
    child.owned_ = true;
    child.nativeProcess_ = nullptr;
    child.stdoutHandle_ = nullptr;
    child.stderrHandle_ = nullptr;
    child.stdoutFd_ = options.stdoutMode == StdioMode::Pipe ? outPipe[0] : -1;
    child.stderrFd_ = options.stderrMode == StdioMode::Pipe ? errPipe[0] : -1;
    return Result<Process>(static_cast<Process&&>(child));
}

Result<RunCaptureResult> RunCapture(const char* executable, const char* const* argv,
                                    char* stdoutBuffer, Size stdoutCapacity,
                                    char* stderrBuffer, Size stderrCapacity,
                                    Uint32 timeoutMilliseconds) noexcept {
    SpawnOptions options;
    options.executable = executable;
    options.argv = argv;
    options.stdoutMode = StdioMode::Pipe;
    options.stderrMode = StdioMode::Pipe;
    return RunCapture(options, stdoutBuffer, stdoutCapacity,
                      stderrBuffer, stderrCapacity, timeoutMilliseconds);
}

Result<RunCaptureResult> RunCapture(const SpawnOptions& options,
                                    char* stdoutBuffer, Size stdoutCapacity,
                                    char* stderrBuffer, Size stderrCapacity,
                                    Uint32 timeoutMilliseconds) noexcept {
    if (stdoutBuffer == nullptr && stdoutCapacity != 0) {
        return Result<RunCaptureResult>(Error::InvalidArgument);
    }
    if (stderrBuffer == nullptr && stderrCapacity != 0) {
        return Result<RunCaptureResult>(Error::InvalidArgument);
    }
    SpawnOptions effective = options;
    effective.stdoutMode = StdioMode::Pipe;
    effective.stderrMode = StdioMode::Pipe;
    Result<Process> spawned = Spawn(effective);
    if (!spawned) {
        return Result<RunCaptureResult>(spawned.error);
    }
    Process child = static_cast<Process&&>(spawned.value);
    if (child.stdoutFd_ < 0 || child.stderrFd_ < 0) {
        child.Close();
        return Result<RunCaptureResult>(Error::IoError);
    }

    PipeDrain drains[2];
    drains[0].fd = child.stdoutFd_;
    drains[0].buffer = stdoutBuffer;
    drains[0].capacity = stdoutCapacity;
    drains[1].fd = child.stderrFd_;
    drains[1].buffer = stderrBuffer;
    drains[1].capacity = stderrCapacity;

    Uint64 deadline = 0;
    if (timeoutMilliseconds > 0) {
        Uint64 now = 0;
        if (!NowMonotonicMilliseconds(now)) {
            child.Close();
            return Result<RunCaptureResult>(Error::NotSupported);
        }
        const Uint64 maxValue = static_cast<Uint64>(-1);
        const Uint64 timeout = static_cast<Uint64>(timeoutMilliseconds);
        deadline = now > maxValue - timeout ? maxValue : now + timeout;
    }

    bool timedOut = false;
    for (;;) {
        if (drains[0].eof && drains[1].eof) {
            break;
        }
        struct pollfd pollSet[2];
        int drainIndices[2] = {0, 1};
        nfds_t pollCount = 0;
        for (int i = 0; i < 2; ++i) {
            if (!drains[i].eof) {
                pollSet[pollCount].fd = drains[i].fd;
                pollSet[pollCount].events = POLLIN;
                pollSet[pollCount].revents = 0;
                drainIndices[pollCount] = i;
                ++pollCount;
            }
        }
        int waitMilliseconds = -1;
        if (timeoutMilliseconds > 0) {
            Uint64 now = 0;
            if (!NowMonotonicMilliseconds(now)) {
                child.Close();
                return Result<RunCaptureResult>(Error::NotSupported);
            }
            if (now >= deadline) {
                timedOut = true;
                break;
            }
            const Uint64 remaining = deadline - now;
            waitMilliseconds = remaining > static_cast<Uint64>(0x7FFFFFFFu)
                                    ? (ftl::NumericLimits<int>::max)()
                                    : static_cast<int>(remaining);
        }
        const int ready = ::poll(pollSet, pollCount, waitMilliseconds);
        if (ready < 0) {
            if (ftl::sys::Errno() == ftl::sys::EINTR) {
                continue;
            }
            const Error pollError = MapErrno(ftl::sys::Errno());
            child.Close();
            return Result<RunCaptureResult>(pollError);
        }
        if (ready == 0) {
            if (timeoutMilliseconds > 0) {
                timedOut = true;
                break;
            }
            continue;
        }
        for (nfds_t k = 0; k < pollCount; ++k) {
            if (pollSet[k].revents == 0) {
                continue;
            }
            const Error drainError = DrainPipeOnce(drains[drainIndices[k]]);
            if (drainError != Error::None) {
                child.Close();
                return Result<RunCaptureResult>(drainError);
            }
        }
    }

    if (timedOut) {
        (void)child.Kill();
        (void)child.Wait();
        return Result<RunCaptureResult>(Error::TimedOut);
    }
    Result<ProcessStatus> status = child.Wait();
    if (!status) {
        const Error waitError = status.error;
        child.Close();
        return Result<RunCaptureResult>(waitError);
    }
    RunCaptureResult result;
    result.status = status.value;
    result.stdoutLength = drains[0].length;
    result.stderrLength = drains[1].length;
    result.stdoutTruncated = drains[0].truncated;
    result.stderrTruncated = drains[1].truncated;
    return Result<RunCaptureResult>(static_cast<RunCaptureResult&&>(result));
}

#endif

} // namespace os
} // namespace ftl
