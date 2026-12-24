#include "system.hpp"

// Platform selection / Выбор платформы.
#if defined(__STDC_HOSTED__) && (__STDC_HOSTED__ == 0)
#ifndef FTL_OS_FREESTANDING
#define FTL_OS_FREESTANDING 1
#endif
#endif
#ifndef FTL_OS_FREESTANDING
#define FTL_OS_FREESTANDING 0
#endif

#if !FTL_OS_FREESTANDING
#if defined(_WIN32)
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
#include "fmt.hpp"
#else
#include "sys.hpp"
#include "sys.hpp"
#include "cstr.hpp"
#include <unistd.h>
#include <pwd.h>
#include <sys/types.h>
#include <sys/utsname.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#include <sys/sysctl.h>
#endif
#if defined(__FreeBSD__) || defined(__DragonFly__)
#include <sys/sysctl.h>
#endif
#if defined(__linux__) || defined(__ANDROID__)
#include <fcntl.h>
#include <sys/sysinfo.h>
#endif
#endif
#endif

namespace ftl {
namespace os {

namespace {

#if FTL_OS_FREESTANDING
// Freestanding builds have no host OS services; public functions below return
// conservative defaults or Error::NotSupported.
// У freestanding-сборок нет служб ОС; публичные функции ниже возвращают
// консервативные значения по умолчанию или Error::NotSupported.
#elif defined(_WIN32)
// ---------------------------------------------------------------------------
// Windows helpers / Вспомогательные функции Windows
// ---------------------------------------------------------------------------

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
        case ERROR_WRITE_PROTECT:
            return Error::PermissionDenied;
        case ERROR_NOT_ENOUGH_MEMORY:
        case ERROR_OUTOFMEMORY:
            return Error::OutOfMemory;
        case ERROR_INVALID_PARAMETER:
        case ERROR_BAD_ARGUMENTS:
        case ERROR_INVALID_FLAGS:
            return Error::InvalidArgument;
        case ERROR_ALREADY_EXISTS:
        case ERROR_FILE_EXISTS:
            return Error::AlreadyExists;
        case ERROR_SHARING_VIOLATION:
        case ERROR_LOCK_VIOLATION:
        case ERROR_BUSY:
        case ERROR_PIPE_BUSY:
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

template <typename StringType>
Result<StringType> MakeTextResult(const char* text) noexcept {
    StringType out;
    const Error err = out.Assign(text);
    if (err != Error::None) {
        return Result<StringType>(err);
    }
    return Result<StringType>(static_cast<StringType&&>(out));
}

template <typename StringType>
bool ReadEnvNonEmpty(const char* name, StringType& out) noexcept {
    char* const buffer = out.MutableData();
    const DWORD capacity = static_cast<DWORD>(StringType::Capacity());
    const DWORD length = ::GetEnvironmentVariableA(name, buffer, capacity);
    if (length == 0 || length >= capacity) {
        out.Clear();
        return false;
    }
    buffer[length] = '\0';
    if (out.SetLength(static_cast<Size>(length)) != Error::None || out.Empty()) {
        out.Clear();
        return false;
    }
    return true;
}

Error JoinPathWin(PathString& out, const char* base, const char* suffix) noexcept {
    Error err = out.Assign(base);
    if (err != Error::None) {
        return err;
    }
    err = out.AppendChar('\\');
    if (err != Error::None) {
        return err;
    }
    return out.Append(suffix);
}

Error AppendUnsignedDecimal(OsString& out, DWORD value) noexcept {
    char digits[16];
    Size count = 0;
    if (value == 0) {
        digits[count++] = '0';
    } else {
        while (value != 0 && count < sizeof(digits)) {
            digits[count++] = static_cast<char>('0' + static_cast<char>(value % 10u));
            value /= 10u;
        }
    }
    while (count > 0) {
        --count;
        const Error err = out.AppendChar(digits[count]);
        if (err != Error::None) {
            return err;
        }
    }
    return Error::None;
}

Result<OsString> WindowsVersionString() noexcept {
    using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
    HMODULE module = ::GetModuleHandleW(L"ntdll.dll");
    if (module == nullptr) {
        return Result<OsString>(Error::IoError);
    }
    FARPROC proc = ::GetProcAddress(module, "RtlGetVersion");
    if (proc == nullptr) {
        return Result<OsString>(Error::IoError);
    }
    RtlGetVersionFn getVersion = nullptr;
    void* rawProc = reinterpret_cast<void*>(proc);
    __builtin_memcpy(&getVersion, &rawProc, sizeof(getVersion));
    OSVERSIONINFOW version{};
    version.dwOSVersionInfoSize = sizeof(version);
    if (getVersion(&version) != 0) {
        return Result<OsString>(Error::IoError);
    }
    OsString out;
    Error err = AppendUnsignedDecimal(out, version.dwMajorVersion);
    if (err == Error::None) {
        err = out.AppendChar('.');
    }
    if (err == Error::None) {
        err = AppendUnsignedDecimal(out, version.dwMinorVersion);
    }
    if (err == Error::None) {
        err = out.AppendChar('.');
    }
    if (err == Error::None) {
        err = AppendUnsignedDecimal(out, version.dwBuildNumber);
    }
    if (err != Error::None) {
        return Result<OsString>(err);
    }
    return Result<OsString>(static_cast<OsString&&>(out));
}

#else
// ---------------------------------------------------------------------------
// POSIX helpers / Вспомогательные функции POSIX
// ---------------------------------------------------------------------------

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

template <typename StringType>
Result<StringType> MakeTextResult(const char* text) noexcept {
    StringType out;
    const Error err = out.Assign(text);
    if (err != Error::None) {
        return Result<StringType>(err);
    }
    return Result<StringType>(static_cast<StringType&&>(out));
}

template <typename StringType>
bool ReadEnvNonEmpty(const char* name, StringType& out) noexcept {
    const char* const value = ftl::sys::Getenv(name);
    if (value == nullptr || value[0] == '\0') {
        out.Clear();
        return false;
    }
    if (out.Assign(value) != Error::None) {
        out.Clear();
        return false;
    }
    return true;
}

bool MultiplyUint64(Uint64 lhs, Uint64 rhs, Uint64& out) noexcept {
    const Uint64 maxValue = static_cast<Uint64>(-1);
    if (lhs != 0 && rhs > maxValue / lhs) {
        return false;
    }
    out = lhs * rhs;
    return true;
}

#if defined(__linux__) || defined(__ANDROID__)
bool ParseUnsignedDecimal(const char*& cursor, const char* end, Uint64& out) noexcept {
    Uint64 value = 0;
    bool anyDigit = false;
    while (cursor < end && *cursor >= '0' && *cursor <= '9') {
        const Uint64 digit = static_cast<Uint64>(*cursor - '0');
        const Uint64 maxValue = static_cast<Uint64>(-1);
        if (value > (maxValue - digit) / 10u) {
            return false;
        }
        value = value * 10u + digit;
        anyDigit = true;
        ++cursor;
    }
    if (!anyDigit) {
        return false;
    }
    out = value;
    return true;
}

// Read /proc/meminfo directly into a fixed stack buffer. Only the first few
// kilobytes are needed because MemTotal/MemAvailable/MemFree appear at the top.
// Читаем /proc/meminfo напрямую в фиксированный стековый буфер. Достаточно
// первых килобайт: MemTotal/MemAvailable/MemFree находятся в начале файла.
bool ReadProcMeminfo(MemoryInfo& info) noexcept {
    const int fd = ::open("/proc/meminfo", O_RDONLY);
    if (fd < 0) {
        return false;
    }
    char buffer[4096];
    Size used = 0;
    while (used < sizeof(buffer) - 1) {
        ssize_t count = 0;
        do {
            count = ::read(fd, buffer + used, sizeof(buffer) - 1 - used);
        } while (count < 0 && ftl::sys::Errno() == ftl::sys::EINTR);
        if (count < 0) {
            (void)::close(fd);
            return false;
        }
        if (count == 0) {
            break;
        }
        used += static_cast<Size>(count);
    }
    (void)::close(fd);
    buffer[used] = '\0';

    bool haveTotal = false;
    bool haveAvailable = false;
    bool haveFree = false;
    const char* line = buffer;
    const char* const end = buffer + used;
    while (line < end) {
        const char* lineEnd = line;
        while (lineEnd < end && *lineEnd != '\n') {
            ++lineEnd;
        }
        const char* cursor = line;
        if ((lineEnd - line) > 9 && ftl::mem::Compare(cursor, "MemTotal:", 9) == 0) {
            cursor += 9;
            while (cursor < lineEnd && *cursor == ' ') {
                ++cursor;
            }
            Uint64 value = 0;
            Uint64 bytes = 0;
            if (ParseUnsignedDecimal(cursor, lineEnd, value) &&
                MultiplyUint64(value, 1024u, bytes)) {
                info.totalBytes = bytes;
                haveTotal = true;
            }
        } else if ((lineEnd - line) > 13 && ftl::mem::Compare(cursor, "MemAvailable:", 13) == 0) {
            cursor += 13;
            while (cursor < lineEnd && *cursor == ' ') {
                ++cursor;
            }
            Uint64 value = 0;
            Uint64 bytes = 0;
            if (ParseUnsignedDecimal(cursor, lineEnd, value) &&
                MultiplyUint64(value, 1024u, bytes)) {
                info.availableBytes = bytes;
                haveAvailable = true;
            }
        } else if ((lineEnd - line) > 8 && ftl::mem::Compare(cursor, "MemFree:", 8) == 0) {
            cursor += 8;
            while (cursor < lineEnd && *cursor == ' ') {
                ++cursor;
            }
            Uint64 value = 0;
            Uint64 bytes = 0;
            if (ParseUnsignedDecimal(cursor, lineEnd, value) &&
                MultiplyUint64(value, 1024u, bytes)) {
                info.freeBytes = bytes;
                haveFree = true;
            }
        }
        if (lineEnd >= end) {
            break;
        }
        line = lineEnd + 1;
    }

    if (!haveTotal || info.totalBytes == 0) {
        return false;
    }
    if (!haveAvailable) {
        info.availableBytes = haveFree ? info.freeBytes : 0;
    }
    if (!haveFree) {
        info.freeBytes = info.availableBytes;
    }
    return true;
}
#endif

#if defined(__APPLE__)
bool ReadAppleMeminfo(MemoryInfo& info) noexcept {
    unsigned long long total = 0;
    size_t totalSize = sizeof(total);
    if (::sysctlbyname("hw.memsize", &total, &totalSize, nullptr, 0) == 0 && total > 0) {
        info.totalBytes = static_cast<Uint64>(total);
    }
    unsigned long long freePages = 0;
    size_t freeSize = sizeof(freePages);
    if (::sysctlbyname("vm.page_free_count", &freePages, &freeSize, nullptr, 0) == 0) {
        const long page = ::sysconf(_SC_PAGESIZE);
        if (page > 0) {
            Uint64 freeBytes = 0;
            if (MultiplyUint64(static_cast<Uint64>(freePages),
                               static_cast<Uint64>(page), freeBytes)) {
                info.freeBytes = freeBytes;
                info.availableBytes = freeBytes;
            }
        }
    }
    return info.totalBytes > 0;
}
#endif

#if !defined(__APPLE__) && !defined(__FreeBSD__) && !defined(__DragonFly__) && \
    !defined(__EMSCRIPTEN__)
Result<PathString> ReadLinkToPath(const char* path) noexcept {
    PathString out;
    const ssize_t count = ::readlink(path, out.MutableData(), out.MaxLength());
    if (count < 0) {
        return Result<PathString>(MapErrno(ftl::sys::Errno()));
    }
    const Error err = out.SetLength(static_cast<Size>(count));
    if (err != Error::None) {
        return Result<PathString>(err);
    }
    if (out.Empty()) {
        return Result<PathString>(Error::NotFound);
    }
    return Result<PathString>(static_cast<PathString&&>(out));
}
#endif

#endif

} // namespace

// ---------------------------------------------------------------------------
// Public API: freestanding / Публичный API: freestanding
// ---------------------------------------------------------------------------
#if FTL_OS_FREESTANDING

Uint32 CpuCount() noexcept {
    return 1;
}

Size CacheLineSize() noexcept {
    return 0;
}

Size PageSize() noexcept {
    return 4096;
}

Result<OsString> Hostname() noexcept {
    return Result<OsString>(Error::NotSupported);
}

Result<OsString> OsName() noexcept {
    return Result<OsString>(Error::NotSupported);
}

Result<OsString> OsVersion() noexcept {
    return Result<OsString>(Error::NotSupported);
}

Result<Uint64> UptimeNanoseconds() noexcept {
    return Result<Uint64>(Error::NotSupported);
}

Result<Uint64> UptimeMilliseconds() noexcept {
    return Result<Uint64>(Error::NotSupported);
}

Result<MemoryInfo> GetMemoryInfo() noexcept {
    return Result<MemoryInfo>(Error::NotSupported);
}

Result<OsString> UserName() noexcept {
    return Result<OsString>(Error::NotSupported);
}

Result<UserInfo> CurrentUser() noexcept {
    return Result<UserInfo>(Error::NotSupported);
}

Result<PathString> HomeDirectory() noexcept {
    return Result<PathString>(Error::NotSupported);
}

Result<PathString> ConfigDirectory() noexcept {
    return Result<PathString>(Error::NotSupported);
}

Result<PathString> CacheDirectory() noexcept {
    return Result<PathString>(Error::NotSupported);
}

Result<PathString> TempDirectory() noexcept {
    return Result<PathString>(Error::NotSupported);
}

Result<PathString> ExecutablePath() noexcept {
    return Result<PathString>(Error::NotSupported);
}

Result<PathString> CurrentDirectory() noexcept {
    return Result<PathString>(Error::NotSupported);
}

// ---------------------------------------------------------------------------
// Public API: Windows / Публичный API: Windows
// ---------------------------------------------------------------------------
#elif defined(_WIN32)

Uint32 CpuCount() noexcept {
#if defined(_WIN32_WINNT) && (_WIN32_WINNT >= 0x0601)
    const DWORD active = ::GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    if (active > 0) {
        return static_cast<Uint32>(active);
    }
#endif
    SYSTEM_INFO info{};
    ::GetSystemInfo(&info);
    if (info.dwNumberOfProcessors > 0) {
        return static_cast<Uint32>(info.dwNumberOfProcessors);
    }
    return 1;
}

Size CacheLineSize() noexcept {
#if defined(_WIN32_WINNT) && (_WIN32_WINNT >= 0x0501)
    SYSTEM_LOGICAL_PROCESSOR_INFORMATION entries[64];
    DWORD bytes = static_cast<DWORD>(sizeof(entries));
    if (::GetLogicalProcessorInformation(entries, &bytes) == FALSE) {
        return 0;
    }
    const Size count = static_cast<Size>(bytes) / sizeof(entries[0]);
    Size fallback = 0;
    for (Size i = 0; i < count; ++i) {
        if (entries[i].Relationship != RelationCache) {
            continue;
        }
        const DWORD lineSize = entries[i].Cache.LineSize;
        if (lineSize == 0) {
            continue;
        }
        if (entries[i].Cache.Level == 1) {
            return static_cast<Size>(lineSize);
        }
        if (fallback == 0) {
            fallback = static_cast<Size>(lineSize);
        }
    }
    return fallback;
#else
    return 0;
#endif
}

Size PageSize() noexcept {
    SYSTEM_INFO info{};
    ::GetSystemInfo(&info);
    if (info.dwPageSize > 0) {
        return static_cast<Size>(info.dwPageSize);
    }
    return 4096;
}

Result<OsString> Hostname() noexcept {
    char buffer[256];
    buffer[0] = '\0';
    DWORD size = static_cast<DWORD>(sizeof(buffer));
    if (::GetComputerNameA(buffer, &size) == FALSE) {
        return Result<OsString>(MapWin32Error(::GetLastError()));
    }
    if (size >= static_cast<DWORD>(sizeof(buffer))) {
        return Result<OsString>(Error::Overflow);
    }
    buffer[size] = '\0';
    return MakeTextResult<OsString>(buffer);
}

Result<OsString> OsName() noexcept {
    return MakeTextResult<OsString>("Windows");
}

Result<OsString> OsVersion() noexcept {
    return WindowsVersionString();
}

Result<Uint64> UptimeNanoseconds() noexcept {
    const Uint64 milliseconds = static_cast<Uint64>(::GetTickCount64());
    const Uint64 maxValue = static_cast<Uint64>(-1);
    if (milliseconds > maxValue / 1000000u) {
        return Result<Uint64>(Error::Overflow);
    }
    return Result<Uint64>(milliseconds * 1000000u);
}

Result<Uint64> UptimeMilliseconds() noexcept {
    return Result<Uint64>(static_cast<Uint64>(::GetTickCount64()));
}

Result<MemoryInfo> GetMemoryInfo() noexcept {
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    if (::GlobalMemoryStatusEx(&status) == FALSE) {
        return Result<MemoryInfo>(MapWin32Error(::GetLastError()));
    }
    MemoryInfo info;
    info.totalBytes = static_cast<Uint64>(status.ullTotalPhys);
    info.availableBytes = static_cast<Uint64>(status.ullAvailPhys);
    info.freeBytes = static_cast<Uint64>(status.ullAvailPhys);
    return Result<MemoryInfo>(static_cast<MemoryInfo&&>(info));
}

Result<OsString> UserName() noexcept {
    char buffer[257];
    buffer[0] = '\0';
    DWORD size = static_cast<DWORD>(sizeof(buffer));
    if (::GetUserNameA(buffer, &size) == FALSE) {
        return Result<OsString>(MapWin32Error(::GetLastError()));
    }
    buffer[sizeof(buffer) - 1] = '\0';
    if (buffer[0] == '\0') {
        return Result<OsString>(Error::NotFound);
    }
    return MakeTextResult<OsString>(buffer);
}

Result<UserInfo> CurrentUser() noexcept {
    Result<OsString> name = UserName();
    if (!name) {
        return Result<UserInfo>(name.error);
    }
    UserInfo info;
    info.userName = name.value;
    Result<PathString> home = HomeDirectory();
    if (home) {
        info.homeDirectory = home.value;
    }
    info.userId = 0;
    info.groupId = 0;
    return Result<UserInfo>(static_cast<UserInfo&&>(info));
}

Result<PathString> HomeDirectory() noexcept {
    PathString home;
    if (ReadEnvNonEmpty("USERPROFILE", home)) {
        return Result<PathString>(static_cast<PathString&&>(home));
    }
    PathString drive;
    PathString homePath;
    if (ReadEnvNonEmpty("HOMEDRIVE", drive) && ReadEnvNonEmpty("HOMEPATH", homePath)) {
        Error err = home.Assign(drive.Data());
        if (err == Error::None) {
            err = home.Append(homePath.Data());
        }
        if (err != Error::None) {
            return Result<PathString>(err);
        }
        return Result<PathString>(static_cast<PathString&&>(home));
    }
    return Result<PathString>(Error::NotFound);
}

Result<PathString> ConfigDirectory() noexcept {
    PathString configured;
    if (ReadEnvNonEmpty("APPDATA", configured)) {
        return Result<PathString>(static_cast<PathString&&>(configured));
    }
    Result<PathString> home = HomeDirectory();
    if (!home) {
        return Result<PathString>(home.error);
    }
    PathString out;
    const Error err = JoinPathWin(out, home.value.Data(), "AppData\\Roaming");
    if (err != Error::None) {
        return Result<PathString>(err);
    }
    return Result<PathString>(static_cast<PathString&&>(out));
}

Result<PathString> CacheDirectory() noexcept {
    PathString local;
    if (ReadEnvNonEmpty("LOCALAPPDATA", local)) {
        return Result<PathString>(static_cast<PathString&&>(local));
    }
    Result<PathString> home = HomeDirectory();
    if (!home) {
        return Result<PathString>(home.error);
    }
    PathString out;
    const Error err = JoinPathWin(out, home.value.Data(), "AppData\\Local");
    if (err != Error::None) {
        return Result<PathString>(err);
    }
    return Result<PathString>(static_cast<PathString&&>(out));
}

Result<PathString> TempDirectory() noexcept {
    PathString out;
    const DWORD length =
        ::GetTempPathA(static_cast<DWORD>(PathString::Capacity()), out.MutableData());
    if (length == 0) {
        return Result<PathString>(MapWin32Error(::GetLastError()));
    }
    if (length >= static_cast<DWORD>(PathString::Capacity())) {
        return Result<PathString>(Error::Overflow);
    }
    const Error err = out.SetLength(static_cast<Size>(length));
    if (err != Error::None) {
        return Result<PathString>(err);
    }
    return Result<PathString>(static_cast<PathString&&>(out));
}

Result<PathString> ExecutablePath() noexcept {
    PathString out;
    const DWORD length = ::GetModuleFileNameA(
        nullptr, out.MutableData(), static_cast<DWORD>(PathString::Capacity()));
    if (length == 0) {
        return Result<PathString>(MapWin32Error(::GetLastError()));
    }
    if (length >= static_cast<DWORD>(PathString::Capacity())) {
        return Result<PathString>(Error::Overflow);
    }
    const Error err = out.SetLength(static_cast<Size>(length));
    if (err != Error::None) {
        return Result<PathString>(err);
    }
    if (out.Empty()) {
        return Result<PathString>(Error::NotFound);
    }
    return Result<PathString>(static_cast<PathString&&>(out));
}

Result<PathString> CurrentDirectory() noexcept {
    PathString out;
    const DWORD length = ::GetCurrentDirectoryA(
        static_cast<DWORD>(PathString::Capacity()), out.MutableData());
    if (length == 0) {
        return Result<PathString>(MapWin32Error(::GetLastError()));
    }
    if (length >= static_cast<DWORD>(PathString::Capacity())) {
        return Result<PathString>(Error::Overflow);
    }
    const Error err = out.SetLength(static_cast<Size>(length));
    if (err != Error::None) {
        return Result<PathString>(err);
    }
    return Result<PathString>(static_cast<PathString&&>(out));
}

// ---------------------------------------------------------------------------
// Public API: POSIX / Публичный API: POSIX
// ---------------------------------------------------------------------------
#else

Uint32 CpuCount() noexcept {
    long count = ::sysconf(_SC_NPROCESSORS_ONLN);
    if (count <= 0) {
        count = ::sysconf(_SC_NPROCESSORS_CONF);
    }
    if (count <= 0) {
        return 1;
    }
    if (static_cast<Uint64>(count) > static_cast<Uint64>(0xFFFFFFFFu)) {
        return 0xFFFFFFFFu;
    }
    return static_cast<Uint32>(count);
}

Size CacheLineSize() noexcept {
#if defined(__APPLE__)
    unsigned long long lineSize = 0;
    size_t length = sizeof(lineSize);
    if (::sysctlbyname("hw.cachelinesize", &lineSize, &length, nullptr, 0) == 0 &&
        lineSize > 0) {
        return static_cast<Size>(lineSize);
    }
    return 0;
#else
#if defined(_SC_LEVEL1_DCACHE_LINESIZE)
    const long lineSize = ::sysconf(_SC_LEVEL1_DCACHE_LINESIZE);
    if (lineSize > 0) {
        return static_cast<Size>(lineSize);
    }
#endif
    return 0;
#endif
}

Size PageSize() noexcept {
    const long pageSize = ::sysconf(_SC_PAGESIZE);
    if (pageSize > 0) {
        return static_cast<Size>(pageSize);
    }
    return 4096;
}

Result<OsString> Hostname() noexcept {
    struct utsname name {};
    if (::uname(&name) == 0 && name.nodename[0] != '\0') {
        return MakeTextResult<OsString>(name.nodename);
    }
    OsString out;
    out.MutableData()[OsString::Capacity() - 1] = '\0';
    if (::gethostname(out.MutableData(), OsString::Capacity()) != 0) {
        return Result<OsString>(MapErrno(ftl::sys::Errno()));
    }
    out.MutableData()[OsString::Capacity() - 1] = '\0';
    const Error err = out.SetLength(ftl::cstr::Len(out.Data()));
    if (err != Error::None) {
        return Result<OsString>(err);
    }
    if (out.Empty()) {
        return Result<OsString>(Error::NotFound);
    }
    return Result<OsString>(static_cast<OsString&&>(out));
}

Result<OsString> OsName() noexcept {
    struct utsname name {};
    if (::uname(&name) != 0) {
        return Result<OsString>(MapErrno(ftl::sys::Errno()));
    }
    if (name.sysname[0] == '\0') {
        return Result<OsString>(Error::NotFound);
    }
    return MakeTextResult<OsString>(name.sysname);
}

Result<OsString> OsVersion() noexcept {
    struct utsname name {};
    if (::uname(&name) != 0) {
        return Result<OsString>(MapErrno(ftl::sys::Errno()));
    }
    if (name.release[0] == '\0') {
        return Result<OsString>(Error::NotFound);
    }
    return MakeTextResult<OsString>(name.release);
}

Result<Uint64> UptimeNanoseconds() noexcept {
    ftl::sys::Timespec ts{};
    const int clockId = ftl::sys::ClockBootTime;
    if (ftl::sys::ClockGettimeRaw(clockId, &ts) < 0) {
        return Result<Uint64>(Error::NotSupported);
    }
    if (ts.Seconds < 0 || ts.Nanoseconds < 0) {
        return Result<Uint64>(Error::IoError);
    }
    const Uint64 seconds = static_cast<Uint64>(ts.Seconds);
    const Uint64 nanoseconds = static_cast<Uint64>(ts.Nanoseconds);
    const Uint64 maxValue = static_cast<Uint64>(-1);
    if (seconds > (maxValue - nanoseconds) / 1000000000u) {
        return Result<Uint64>(Error::Overflow);
    }
    return Result<Uint64>(seconds * 1000000000u + nanoseconds);
}

Result<Uint64> UptimeMilliseconds() noexcept {
    Result<Uint64> nanoseconds = UptimeNanoseconds();
    if (!nanoseconds) {
        return Result<Uint64>(nanoseconds.error);
    }
    return Result<Uint64>(nanoseconds.value / 1000000u);
}

Result<MemoryInfo> GetMemoryInfo() noexcept {
    MemoryInfo info;
#if defined(__linux__) || defined(__ANDROID__)
    if (ReadProcMeminfo(info)) {
        return Result<MemoryInfo>(static_cast<MemoryInfo&&>(info));
    }
    struct sysinfo sys {};
    if (::sysinfo(&sys) == 0 && sys.totalram != 0) {
        const Uint64 unit = sys.mem_unit == 0 ? 1u : static_cast<Uint64>(sys.mem_unit);
        Uint64 total = 0;
        Uint64 freeBytes = 0;
        if (MultiplyUint64(static_cast<Uint64>(sys.totalram), unit, total) &&
            MultiplyUint64(static_cast<Uint64>(sys.freeram), unit, freeBytes)) {
            info.totalBytes = total;
            info.freeBytes = freeBytes;
            info.availableBytes = freeBytes;
            return Result<MemoryInfo>(static_cast<MemoryInfo&&>(info));
        }
    }
#endif
#if defined(__APPLE__)
    if (ReadAppleMeminfo(info)) {
        return Result<MemoryInfo>(static_cast<MemoryInfo&&>(info));
    }
#endif
    const long pageSize = ::sysconf(_SC_PAGESIZE);
    const long physicalPages = ::sysconf(_SC_PHYS_PAGES);
    const long availablePages = ::sysconf(_SC_AVPHYS_PAGES);
    if (pageSize > 0 && physicalPages > 0) {
        Uint64 totalBytes = 0;
        if (!MultiplyUint64(static_cast<Uint64>(physicalPages),
                            static_cast<Uint64>(pageSize), totalBytes)) {
            return Result<MemoryInfo>(Error::Overflow);
        }
        Uint64 availableBytes = 0;
        if (availablePages > 0) {
            if (!MultiplyUint64(static_cast<Uint64>(availablePages),
                                static_cast<Uint64>(pageSize), availableBytes)) {
                availableBytes = 0;
            }
        }
        info.totalBytes = totalBytes;
        info.availableBytes = availableBytes;
        info.freeBytes = availableBytes;
        return Result<MemoryInfo>(static_cast<MemoryInfo&&>(info));
    }
    return Result<MemoryInfo>(Error::NotSupported);
}

Result<OsString> UserName() noexcept {
    Result<UserInfo> user = CurrentUser();
    if (user && !user.value.userName.Empty()) {
        OsString name = user.value.userName;
        return Result<OsString>(static_cast<OsString&&>(name));
    }
    OsString fallback;
    if (ReadEnvNonEmpty("USER", fallback) || ReadEnvNonEmpty("LOGNAME", fallback)) {
        return Result<OsString>(static_cast<OsString&&>(fallback));
    }
    if (!user) {
        return Result<OsString>(user.error);
    }
    return Result<OsString>(Error::NotFound);
}

Result<UserInfo> CurrentUser() noexcept {
    UserInfo info;
    struct passwd entry {};
    struct passwd* result = nullptr;
    char buffer[8192];
    const uid_t uid = ::geteuid();
    const int status = ::getpwuid_r(uid, &entry, buffer, sizeof(buffer), &result);
    if (status != 0) {
        return Result<UserInfo>(MapErrno(status));
    }
    if (result == nullptr) {
        return Result<UserInfo>(Error::NotFound);
    }
    if (entry.pw_name == nullptr || entry.pw_name[0] == '\0') {
        return Result<UserInfo>(Error::NotFound);
    }
    Error err = info.userName.Assign(entry.pw_name);
    if (err != Error::None) {
        return Result<UserInfo>(err);
    }
    if (entry.pw_dir != nullptr) {
        err = info.homeDirectory.Assign(entry.pw_dir);
        if (err != Error::None) {
            return Result<UserInfo>(err);
        }
    }
    info.userId = static_cast<Uint32>(entry.pw_uid);
    info.groupId = static_cast<Uint32>(entry.pw_gid);
    return Result<UserInfo>(static_cast<UserInfo&&>(info));
}

Result<PathString> HomeDirectory() noexcept {
    PathString home;
    if (ReadEnvNonEmpty("HOME", home)) {
        return Result<PathString>(static_cast<PathString&&>(home));
    }
    Result<UserInfo> user = CurrentUser();
    if (!user) {
        return Result<PathString>(user.error);
    }
    if (user.value.homeDirectory.Empty()) {
        return Result<PathString>(Error::NotFound);
    }
    PathString result = user.value.homeDirectory;
    return Result<PathString>(static_cast<PathString&&>(result));
}

Result<PathString> ConfigDirectory() noexcept {
    PathString configured;
    if (ReadEnvNonEmpty("XDG_CONFIG_HOME", configured) && configured.Data()[0] == '/') {
        return Result<PathString>(static_cast<PathString&&>(configured));
    }
    Result<PathString> home = HomeDirectory();
    if (!home) {
        return Result<PathString>(home.error);
    }
    PathString out = home.value;
#if defined(__APPLE__)
    const char* const suffix = "/Library/Application Support";
#else
    const char* const suffix = "/.config";
#endif
    const Error err = out.Append(suffix);
    if (err != Error::None) {
        return Result<PathString>(err);
    }
    return Result<PathString>(static_cast<PathString&&>(out));
}

Result<PathString> CacheDirectory() noexcept {
    PathString configured;
    if (ReadEnvNonEmpty("XDG_CACHE_HOME", configured) && configured.Data()[0] == '/') {
        return Result<PathString>(static_cast<PathString&&>(configured));
    }
    Result<PathString> home = HomeDirectory();
    if (!home) {
        return Result<PathString>(home.error);
    }
    PathString out = home.value;
#if defined(__APPLE__)
    const char* const suffix = "/Library/Caches";
#else
    const char* const suffix = "/.cache";
#endif
    const Error err = out.Append(suffix);
    if (err != Error::None) {
        return Result<PathString>(err);
    }
    return Result<PathString>(static_cast<PathString&&>(out));
}

Result<PathString> TempDirectory() noexcept {
    PathString out;
    if (ReadEnvNonEmpty("TMPDIR", out)) {
        return Result<PathString>(static_cast<PathString&&>(out));
    }
    const Error err = out.Assign("/tmp");
    if (err != Error::None) {
        return Result<PathString>(err);
    }
    return Result<PathString>(static_cast<PathString&&>(out));
}

Result<PathString> ExecutablePath() noexcept {
#if defined(__APPLE__)
    PathString out;
    uint32_t size = static_cast<uint32_t>(PathString::Capacity());
    if (::_NSGetExecutablePath(out.MutableData(), &size) != 0) {
        return Result<PathString>(Error::Overflow);
    }
    out.MutableData()[PathString::Capacity() - 1] = '\0';
    const Error err = out.SetLength(ftl::cstr::Len(out.Data()));
    if (err != Error::None) {
        return Result<PathString>(err);
    }
    if (out.Empty()) {
        return Result<PathString>(Error::NotFound);
    }
    return Result<PathString>(static_cast<PathString&&>(out));
#elif defined(__FreeBSD__) || defined(__DragonFly__)
    PathString out;
    int mib[4];
    mib[0] = CTL_KERN;
    mib[1] = KERN_PROC;
    mib[2] = KERN_PROC_PATHNAME;
    mib[3] = -1;
    size_t length = out.MaxLength();
    if (::sysctl(mib, 4, out.MutableData(), &length, nullptr, 0) != 0) {
        if (ftl::sys::Errno() == ftl::sys::ENOMEM) {
            return Result<PathString>(Error::Overflow);
        }
        return Result<PathString>(MapErrno(ftl::sys::Errno()));
    }
    if (length > out.MaxLength()) {
        return Result<PathString>(Error::Overflow);
    }
    Size stored = static_cast<Size>(length);
    if (stored > 0 && out.MutableData()[stored - 1] == '\0') {
        --stored;
    }
    const Error err = out.SetLength(stored);
    if (err != Error::None) {
        return Result<PathString>(err);
    }
    if (out.Empty()) {
        return Result<PathString>(Error::NotFound);
    }
    return Result<PathString>(static_cast<PathString&&>(out));
#elif defined(__linux__) || defined(__ANDROID__)
    return ReadLinkToPath("/proc/self/exe");
#elif defined(__EMSCRIPTEN__)
    return Result<PathString>(Error::NotSupported);
#else
    Result<PathString> first = ReadLinkToPath("/proc/curproc/file");
    if (first || first.error != Error::NotFound) {
        return first;
    }
    Result<PathString> second = ReadLinkToPath("/proc/curproc/exe");
    if (second || second.error != Error::NotFound) {
        return second;
    }
    return Result<PathString>(Error::NotSupported);
#endif
}

Result<PathString> CurrentDirectory() noexcept {
    PathString out;
    char* const result = ::getcwd(out.MutableData(), out.Capacity());
    if (result == nullptr) {
        const int code = ftl::sys::Errno();
        if (code == ftl::sys::ERANGE) {
            return Result<PathString>(Error::Overflow);
        }
        return Result<PathString>(MapErrno(code));
    }
    const Error err = out.SetLength(ftl::cstr::Len(out.Data()));
    if (err != Error::None) {
        return Result<PathString>(err);
    }
    return Result<PathString>(static_cast<PathString&&>(out));
}

#endif

// ---------------------------------------------------------------------------
// Common aggregation / Общая агрегация
// ---------------------------------------------------------------------------
SystemInfo QuerySystemInfo() noexcept {
    SystemInfo info;
    info.cpuCount = CpuCount();
    info.cacheLineSize = CacheLineSize();
    info.pageSize = PageSize();

    Result<OsString> host = Hostname();
    if (host) {
        info.hostname = host.value;
    }
    Result<OsString> name = OsName();
    if (name) {
        info.osName = name.value;
    }
    Result<OsString> version = OsVersion();
    if (version) {
        info.osVersion = version.value;
    }
    Result<MemoryInfo> memory = GetMemoryInfo();
    if (memory) {
        info.memory = memory.value;
    }
    Result<Uint64> uptime = UptimeNanoseconds();
    if (uptime) {
        info.uptimeNanoseconds = uptime.value;
        info.uptimeMilliseconds = uptime.value / 1000000u;
    } else {
        Result<Uint64> uptimeMs = UptimeMilliseconds();
        if (uptimeMs) {
            info.uptimeMilliseconds = uptimeMs.value;
        }
    }
    return info;
}

} // namespace os
} // namespace ftl
