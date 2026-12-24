#pragma once

// Thin OS ABI layer over raw Linux syscalls with POSIX/Win32 fallbacks.
// Тонкий слой ABI ОС поверх сырых системных вызовов Linux.

#include "types.hpp"

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN 1
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX 1
#  endif
#  include <windows.h>
#endif

#if defined(__SANITIZE_THREAD__)
#  define FTL_SYS_TSAN 1
#elif defined(__has_feature)
#  if __has_feature(thread_sanitizer)
#    define FTL_SYS_TSAN 1
#  else
#    define FTL_SYS_TSAN 0
#  endif
#else
#  define FTL_SYS_TSAN 0
#endif

namespace ftl::sys {

#if defined(__linux__) && defined(__x86_64__)
#define FTL_SYS_RAW_LINUX 1
inline constexpr bool kRawLinux = true;
inline constexpr long kSysRead = 0;
inline constexpr long kSysWrite = 1;
inline constexpr long kSysClose = 3;
inline constexpr long kSysExitGroup = 231;
inline constexpr long kSysMmap = 9;
inline constexpr long kSysMprotect = 10;
inline constexpr long kSysMunmap = 11;
inline constexpr long kSysIoctl = 16;
inline constexpr long kSysSchedYield = 24;
inline constexpr long kSysMadvise = 28;
inline constexpr long kSysNanosleep = 35;
inline constexpr long kSysGetpid = 39;
inline constexpr long kSysGettid = 186;
inline constexpr long kSysFutex = 202;
inline constexpr long kSysClockGettime = 228;
inline constexpr long kSysOpenat = 257;
inline constexpr long kSysGetrandom = 318;
#elif defined(__linux__) && defined(__aarch64__)
#define FTL_SYS_RAW_LINUX 1
inline constexpr bool kRawLinux = true;
inline constexpr long kSysRead = 63;
inline constexpr long kSysWrite = 64;
inline constexpr long kSysClose = 57;
inline constexpr long kSysExitGroup = 94;
inline constexpr long kSysMmap = 222;
inline constexpr long kSysMprotect = 226;
inline constexpr long kSysMunmap = 215;
inline constexpr long kSysIoctl = 29;
inline constexpr long kSysSchedYield = 124;
inline constexpr long kSysMadvise = 233;
inline constexpr long kSysNanosleep = 101;
inline constexpr long kSysGetpid = 172;
inline constexpr long kSysGettid = 178;
inline constexpr long kSysFutex = 98;
inline constexpr long kSysClockGettime = 113;
inline constexpr long kSysOpenat = 56;
inline constexpr long kSysGetrandom = 278;
#else
#define FTL_SYS_RAW_LINUX 0
inline constexpr bool kRawLinux = false;
#endif

struct Timespec {
    Int64 Seconds;
    Int64 Nanoseconds;
};

#if defined(FTL_SYS_FREESTANDING)
inline long RawSyscall(long, long = 0, long = 0, long = 0, long = 0,
                       long = 0, long = 0) noexcept {
    return -38;
}
#elif defined(__linux__) && defined(__x86_64__)
inline long RawSyscall(long number, long a0 = 0, long a1 = 0, long a2 = 0,
                       long a3 = 0, long a4 = 0, long a5 = 0) noexcept {
    long result = 0;
    register long r10 __asm__("r10") = a3;
    register long r8 __asm__("r8") = a4;
    register long r9 __asm__("r9") = a5;
    __asm__ volatile("syscall"
                     : "=a"(result)
                     : "a"(number), "D"(a0), "S"(a1), "d"(a2), "r"(r10),
                       "r"(r8), "r"(r9)
                     : "rcx", "r11", "memory");
    return result;
}
#elif defined(__linux__) && defined(__aarch64__)
inline long RawSyscall(long number, long a0 = 0, long a1 = 0, long a2 = 0,
                       long a3 = 0, long a4 = 0, long a5 = 0) noexcept {
    register long x8 __asm__("x8") = number;
    register long x0 __asm__("x0") = a0;
    register long x1 __asm__("x1") = a1;
    register long x2 __asm__("x2") = a2;
    register long x3 __asm__("x3") = a3;
    register long x4 __asm__("x4") = a4;
    register long x5 __asm__("x5") = a5;
    __asm__ volatile("svc #0"
                     : "+r"(x0)
                     : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5)
                     : "memory", "cc");
    return x0;
}
#elif !defined(_WIN32)
extern "C" long syscall(long number, ...) noexcept;
inline long RawSyscall(long number, long a0 = 0, long a1 = 0, long a2 = 0,
                       long a3 = 0, long a4 = 0, long a5 = 0) noexcept {
    return syscall(number, a0, a1, a2, a3, a4, a5);
}
#else
inline long RawSyscall(long, long = 0, long = 0, long = 0,
                       long = 0, long = 0, long = 0) noexcept {
    return -40;
}
#endif

#if defined(__linux__)
inline constexpr int EPERM = 1;
inline constexpr int ENOENT = 2;
inline constexpr int ESRCH = 3;
inline constexpr int EINTR = 4;
inline constexpr int EIO = 5;
inline constexpr int ENXIO = 6;
inline constexpr int E2BIG = 7;
inline constexpr int ENOEXEC = 8;
inline constexpr int EBADF = 9;
inline constexpr int ECHILD = 10;
inline constexpr int EAGAIN = 11;
inline constexpr int EWOULDBLOCK = 11;
inline constexpr int ENOMEM = 12;
inline constexpr int EACCES = 13;
inline constexpr int EFAULT = 14;
inline constexpr int EBUSY = 16;
inline constexpr int EEXIST = 17;
inline constexpr int EXDEV = 18;
inline constexpr int ENODEV = 19;
inline constexpr int ENOTDIR = 20;
inline constexpr int EISDIR = 21;
inline constexpr int EINVAL = 22;
inline constexpr int ENFILE = 23;
inline constexpr int EMFILE = 24;
inline constexpr int ENOTTY = 25;
inline constexpr int ETXTBSY = 26;
inline constexpr int EFBIG = 27;
inline constexpr int ENOSPC = 28;
inline constexpr int ESPIPE = 29;
inline constexpr int EROFS = 30;
inline constexpr int EMLINK = 31;
inline constexpr int EPIPE = 32;
inline constexpr int EDOM = 33;
inline constexpr int ERANGE = 34;
inline constexpr int EDEADLK = 35;
inline constexpr int ENAMETOOLONG = 36;
inline constexpr int ENOLCK = 37;
inline constexpr int ENOSYS = 38;
inline constexpr int ENOTEMPTY = 39;
inline constexpr int ELOOP = 40;
inline constexpr int ENOMSG = 42;
inline constexpr int ENODATA = 61;
inline constexpr int ETIME = 62;
inline constexpr int EBADMSG = 74;
inline constexpr int EOVERFLOW = 75;
inline constexpr int EILSEQ = 84;
inline constexpr int ENOTSOCK = 88;
inline constexpr int EDESTADDRREQ = 89;
inline constexpr int EMSGSIZE = 90;
inline constexpr int EPROTOTYPE = 91;
inline constexpr int ENOPROTOOPT = 92;
inline constexpr int EPROTONOSUPPORT = 93;
inline constexpr int ESOCKTNOSUPPORT = 94;
inline constexpr int EOPNOTSUPP = 95;
inline constexpr int EPFNOSUPPORT = 96;
inline constexpr int EAFNOSUPPORT = 97;
inline constexpr int EADDRINUSE = 98;
inline constexpr int EADDRNOTAVAIL = 99;
inline constexpr int ENETDOWN = 100;
inline constexpr int ENETUNREACH = 101;
inline constexpr int ENETRESET = 102;
inline constexpr int ECONNABORTED = 103;
inline constexpr int ECONNRESET = 104;
inline constexpr int ENOBUFS = 105;
inline constexpr int EISCONN = 106;
inline constexpr int ENOTCONN = 107;
inline constexpr int ESHUTDOWN = 108;
inline constexpr int ETOOMANYREFS = 109;
inline constexpr int ETIMEDOUT = 110;
inline constexpr int ECONNREFUSED = 111;
inline constexpr int EHOSTDOWN = 112;
inline constexpr int EHOSTUNREACH = 113;
inline constexpr int EALREADY = 114;
inline constexpr int EINPROGRESS = 115;
inline constexpr int ESTALE = 116;
inline constexpr int ECANCELED = 125;
inline constexpr int ENOTSUP = ftl::sys::EOPNOTSUPP;
inline constexpr int EDEADLOCK = ftl::sys::EDEADLK;
inline constexpr int EDQUOT = 122;
inline constexpr int EOWNERDEAD = 130;
inline constexpr int ENOTRECOVERABLE = 131;
#elif !defined(_WIN32)
inline constexpr int EPERM = 1;
inline constexpr int ENOENT = 2;
inline constexpr int ESRCH = 3;
inline constexpr int EINTR = 4;
inline constexpr int EIO = 5;
inline constexpr int ENXIO = 6;
inline constexpr int E2BIG = 7;
inline constexpr int ENOEXEC = 8;
inline constexpr int EBADF = 9;
inline constexpr int ECHILD = 10;
inline constexpr int EAGAIN = 11;
inline constexpr int EWOULDBLOCK = 11;
inline constexpr int ENOMEM = 12;
inline constexpr int EACCES = 13;
inline constexpr int EFAULT = 14;
inline constexpr int EBUSY = 16;
inline constexpr int EEXIST = 17;
inline constexpr int EXDEV = 18;
inline constexpr int ENODEV = 19;
inline constexpr int ENOTDIR = 20;
inline constexpr int EISDIR = 21;
inline constexpr int EINVAL = 22;
inline constexpr int ENFILE = 23;
inline constexpr int EMFILE = 24;
inline constexpr int ENOTTY = 25;
inline constexpr int ETXTBSY = 26;
inline constexpr int EFBIG = 27;
inline constexpr int ENOSPC = 28;
inline constexpr int ESPIPE = 29;
inline constexpr int EROFS = 30;
inline constexpr int EMLINK = 31;
inline constexpr int EPIPE = 32;
inline constexpr int EDOM = 33;
inline constexpr int ERANGE = 34;
inline constexpr int EDEADLK = 35;
inline constexpr int ENAMETOOLONG = 36;
inline constexpr int ENOLCK = 37;
inline constexpr int ENOSYS = 38;
inline constexpr int ENOTEMPTY = 39;
inline constexpr int ELOOP = 40;
inline constexpr int ENOMSG = 42;
inline constexpr int ENODATA = 61;
inline constexpr int ETIME = 62;
inline constexpr int EBADMSG = 74;
inline constexpr int EOVERFLOW = 75;
inline constexpr int EILSEQ = 84;
inline constexpr int ENOTSOCK = 88;
inline constexpr int EDESTADDRREQ = 89;
inline constexpr int EMSGSIZE = 90;
inline constexpr int EPROTOTYPE = 91;
inline constexpr int ENOPROTOOPT = 92;
inline constexpr int EPROTONOSUPPORT = 93;
inline constexpr int ESOCKTNOSUPPORT = 94;
inline constexpr int EOPNOTSUPP = 95;
inline constexpr int EPFNOSUPPORT = 96;
inline constexpr int EAFNOSUPPORT = 97;
inline constexpr int EADDRINUSE = 98;
inline constexpr int EADDRNOTAVAIL = 99;
inline constexpr int ENETDOWN = 100;
inline constexpr int ENETUNREACH = 101;
inline constexpr int ENETRESET = 102;
inline constexpr int ECONNABORTED = 103;
inline constexpr int ECONNRESET = 104;
inline constexpr int ENOBUFS = 105;
inline constexpr int EISCONN = 106;
inline constexpr int ENOTCONN = 107;
inline constexpr int ESHUTDOWN = 108;
inline constexpr int ETOOMANYREFS = 109;
inline constexpr int ETIMEDOUT = 110;
inline constexpr int ECONNREFUSED = 111;
inline constexpr int EHOSTDOWN = 112;
inline constexpr int EHOSTUNREACH = 113;
inline constexpr int EALREADY = 114;
inline constexpr int EINPROGRESS = 115;
inline constexpr int ESTALE = 116;
inline constexpr int ECANCELED = 125;
inline constexpr int ENOTSUP = ftl::sys::EOPNOTSUPP;
inline constexpr int EDEADLOCK = ftl::sys::EDEADLK;
inline constexpr int EDQUOT = 122;
inline constexpr int EOWNERDEAD = 130;
inline constexpr int ENOTRECOVERABLE = 131;
#endif

inline constexpr int ProtNone = 0;
inline constexpr int ProtRead = 1;
inline constexpr int ProtWrite = 2;
inline constexpr int ProtExec = 4;
inline constexpr int MapShared = 1;
inline constexpr int MapPrivate = 2;
inline constexpr int MapFixed = 0x10;
inline constexpr int MapAnonymous = 0x20;
inline constexpr int MapNoReserve = 0x4000;
inline constexpr int MapPopulate = 0x8000;
inline constexpr int AdvNormal = 0;
inline constexpr int AdvRandom = 1;
inline constexpr int AdvSequential = 2;
inline constexpr int AdvWillNeed = 3;
inline constexpr int AdvDontNeed = 4;
inline constexpr int AdvFree = 8;
inline constexpr int FutexWait = 0;
inline constexpr int FutexWake = 1;
inline constexpr int FutexWaitPrivate = 128;
inline constexpr int FutexWakePrivate = 129;
inline constexpr int FutexPrivateFlag = 128;
inline constexpr int ClockRealtime = 0;
#if defined(__APPLE__)
inline constexpr int ClockMonotonic = 6;
#elif defined(__FreeBSD__) || defined(__DragonFly__)
inline constexpr int ClockMonotonic = 4;
#elif defined(__NetBSD__) || defined(__OpenBSD__)
inline constexpr int ClockMonotonic = 3;
#else
inline constexpr int ClockMonotonic = 1;
#endif
inline constexpr int ClockBootTime = 7;
inline constexpr int OpenReadOnly = 0;
inline constexpr int OpenWriteOnly = 1;
inline constexpr int OpenReadWrite = 2;
inline constexpr int OpenCreate = 0x40;
inline constexpr int OpenTruncate = 0x200;
inline constexpr int OpenAppend = 0x400;
inline constexpr int OpenCloseOnExec = 0x80000;
inline constexpr int AtFdcwd = -100;
#if defined(_WIN32)
#  ifdef EPERM
#    undef EPERM
#  endif
#  ifdef ENOENT
#    undef ENOENT
#  endif
#  ifdef EINTR
#    undef EINTR
#  endif
#  ifdef EIO
#    undef EIO
#  endif
#  ifdef EACCES
#    undef EACCES
#  endif
#  ifdef EEXIST
#    undef EEXIST
#  endif
#  ifdef ENOMEM
#    undef ENOMEM
#  endif
#  ifdef EINVAL
#    undef EINVAL
#  endif
#  ifdef EBADF
#    undef EBADF
#  endif
#  ifdef EBUSY
#    undef EBUSY
#  endif
#  ifdef EPIPE
#    undef EPIPE
#  endif
#  ifdef ERANGE
#    undef ERANGE
#  endif
#  ifdef ENOSYS
#    undef ENOSYS
#  endif
#  ifdef EISDIR
#    undef EISDIR
#  endif
#  ifdef ENOTDIR
#    undef ENOTDIR
#  endif
#  ifdef ENOSPC
#    undef ENOSPC
#  endif
#  ifdef EMFILE
#    undef EMFILE
#  endif
#  ifdef ENAMETOOLONG
#    undef ENAMETOOLONG
#  endif
#  ifdef EROFS
#    undef EROFS
#  endif
#  ifdef EXDEV
#    undef EXDEV
#  endif
#  ifdef EAGAIN
#    undef EAGAIN
#  endif
#  ifdef ETIMEDOUT
#    undef ETIMEDOUT
#  endif
#  ifdef EOVERFLOW
#    undef EOVERFLOW
#  endif
inline constexpr int EPERM = 1;
inline constexpr int ENOENT = 2;
inline constexpr int EINTR = 4;
inline constexpr int EIO = 5;
inline constexpr int EACCES = 13;
inline constexpr int EEXIST = 17;
inline constexpr int ENOMEM = 12;
inline constexpr int EINVAL = 22;
inline constexpr int EBADF = 9;
inline constexpr int EBUSY = 16;
inline constexpr int EPIPE = 32;
inline constexpr int ERANGE = 34;
inline constexpr int ENOSYS = 40;
inline constexpr int EISDIR = 21;
inline constexpr int ENOTDIR = 20;
inline constexpr int ENOSPC = 28;
inline constexpr int EMFILE = 24;
inline constexpr int ENAMETOOLONG = 38;
inline constexpr int EROFS = 30;
inline constexpr int EXDEV = 18;
inline constexpr int EAGAIN = 11;
inline constexpr int ETIMEDOUT = 138;
inline constexpr int EOVERFLOW = 132;
#endif
inline constexpr int ErrRange = ftl::sys::ERANGE;

#if defined(_WIN32)
#  if defined(_MSC_VER) && defined(_MT) && !defined(_DLL)
extern "C" int* _errno(void);
#  else
extern "C" __declspec(dllimport) int* _errno(void);
#  endif
inline int& Errno() noexcept { return *_errno(); }
#else
#  if defined(__APPLE__) || defined(__FreeBSD__) || defined(__NetBSD__) || \
      defined(__OpenBSD__) || defined(__DragonFly__)
extern "C" int* __error() noexcept;
inline int& Errno() noexcept { return *__error(); }
#  elif !defined(FTL_SYS_FREESTANDING)
extern "C" int* __errno_location() noexcept;
inline int& Errno() noexcept { return *__errno_location(); }
#  else
inline int& ErrnoStorage() noexcept {
    static int value = 0;
    return value;
}
inline int& Errno() noexcept { return ErrnoStorage(); }
#  endif
#endif

#if defined(FTL_SYS_FREESTANDING)
inline long WriteFd(int, const void*, Size) noexcept { return -ftl::sys::ENOSYS; }
inline long ReadFd(int, void*, Size) noexcept { return -ftl::sys::ENOSYS; }
inline long CloseFd(int) noexcept { return -ftl::sys::ENOSYS; }
inline long OpenAt(int, const char*, int, int = 0) noexcept { return -ftl::sys::ENOSYS; }
inline long ClockGettimeRaw(int, Timespec*) noexcept { return -ftl::sys::ENOSYS; }
inline long NanosleepRaw(const Timespec*, Timespec*) noexcept { return -ftl::sys::ENOSYS; }
inline long SchedYieldRaw() noexcept { return -ftl::sys::ENOSYS; }
inline long GetpidRaw() noexcept { return -ftl::sys::ENOSYS; }
inline long GettidRaw() noexcept { return -ftl::sys::ENOSYS; }
inline long IoctlRaw(int, unsigned long, void*) noexcept { return -ftl::sys::ENOSYS; }
inline long FutexRaw(Uint32*, int, Uint32, const Timespec* = nullptr,
                     Uint32* = nullptr, Uint32 = 0) noexcept {
    return -ftl::sys::ENOSYS;
}
inline long MmapRaw(void*, Size, int, int, int, Int64) noexcept { return -ftl::sys::ENOSYS; }
inline long MunmapRaw(void*, Size) noexcept { return -ftl::sys::ENOSYS; }
inline long MprotectRaw(void*, Size, int) noexcept { return -ftl::sys::ENOSYS; }
inline long MadviseRaw(void*, Size, int) noexcept { return -ftl::sys::ENOSYS; }
inline long GetrandomRaw(void*, Size, unsigned int = 0) noexcept { return -ftl::sys::ENOSYS; }
inline bool IsTtyFd(int) noexcept { return false; }
#elif defined(_WIN32)
inline long WriteFd(int fd, const void* data, Size size) noexcept {
    DWORD handleId = 0;
    if (fd == 1) {
        handleId = STD_OUTPUT_HANDLE;
    } else if (fd == 2) {
        handleId = STD_ERROR_HANDLE;
    } else {
        return -ftl::sys::EIO;
    }
    HANDLE handle = GetStdHandle(handleId);
    if (handle == nullptr || handle == INVALID_HANDLE_VALUE) {
        return -ftl::sys::EIO;
    }
    DWORD written = 0;
    const DWORD chunk = size > 0x7FFFFFFFu ? 0x7FFFFFFFu
                                           : static_cast<DWORD>(size);
    if (!WriteFile(handle, data, chunk, &written, nullptr)) {
        return -ftl::sys::EIO;
    }
    return static_cast<long>(written);
}
inline long ReadFd(int, void*, Size) noexcept { return -ftl::sys::ENOSYS; }
inline long CloseFd(int) noexcept { return -ftl::sys::ENOSYS; }
inline long OpenAt(int, const char*, int, int = 0) noexcept { return -ftl::sys::ENOSYS; }
inline long ClockGettimeRaw(int, Timespec*) noexcept { return -ftl::sys::ENOSYS; }
inline long NanosleepRaw(const Timespec*, Timespec*) noexcept { return -ftl::sys::ENOSYS; }
inline long SchedYieldRaw() noexcept { SwitchToThread(); return 0; }
inline long GetpidRaw() noexcept { return static_cast<long>(GetCurrentProcessId()); }
inline long GettidRaw() noexcept { return static_cast<long>(GetCurrentThreadId()); }
inline long IoctlRaw(int, unsigned long, void*) noexcept { return -ftl::sys::ENOSYS; }
inline long FutexRaw(Uint32*, int, Uint32, const Timespec* = nullptr,
                     Uint32* = nullptr, Uint32 = 0) noexcept {
    return -ftl::sys::ENOSYS;
}
inline long MmapRaw(void*, Size, int, int, int, Int64) noexcept { return -ftl::sys::ENOSYS; }
inline long MunmapRaw(void*, Size) noexcept { return -ftl::sys::ENOSYS; }
inline long MprotectRaw(void*, Size, int) noexcept { return -ftl::sys::ENOSYS; }
inline long MadviseRaw(void*, Size, int) noexcept { return -ftl::sys::ENOSYS; }
inline long GetrandomRaw(void*, Size, unsigned int = 0) noexcept { return -ftl::sys::ENOSYS; }
inline bool IsTtyFd(int) noexcept { return false; }
#elif defined(__linux__) && defined(__x86_64__) || \
      defined(__linux__) && defined(__aarch64__)
inline long WriteFd(int fd, const void* data, Size count) noexcept {
    return RawSyscall(kSysWrite, static_cast<long>(fd),
                      static_cast<long>(reinterpret_cast<IntPtr>(data)),
                      static_cast<long>(count));
}
inline long ReadFd(int fd, void* data, Size count) noexcept {
    return RawSyscall(kSysRead, static_cast<long>(fd),
                      static_cast<long>(reinterpret_cast<IntPtr>(data)),
                      static_cast<long>(count));
}
inline long CloseFd(int fd) noexcept {
    return RawSyscall(kSysClose, static_cast<long>(fd));
}
inline long OpenAt(int dirfd, const char* path, int flags, int mode = 0) noexcept {
    return RawSyscall(kSysOpenat, static_cast<long>(dirfd),
                      static_cast<long>(reinterpret_cast<IntPtr>(path)),
                      static_cast<long>(flags), static_cast<long>(mode));
}
inline long ClockGettimeRaw(int clockId, Timespec* timestamp) noexcept {
    return RawSyscall(kSysClockGettime, static_cast<long>(clockId),
                      static_cast<long>(reinterpret_cast<IntPtr>(timestamp)));
}
inline long NanosleepRaw(const Timespec* request, Timespec* remaining = nullptr) noexcept {
    return RawSyscall(kSysNanosleep,
                      static_cast<long>(reinterpret_cast<IntPtr>(request)),
                      static_cast<long>(reinterpret_cast<IntPtr>(remaining)));
}
inline long SchedYieldRaw() noexcept { return RawSyscall(kSysSchedYield); }
inline long GetpidRaw() noexcept { return RawSyscall(kSysGetpid); }
inline long GettidRaw() noexcept { return RawSyscall(kSysGettid); }
inline long IoctlRaw(int fd, unsigned long request, void* arg) noexcept {
    return RawSyscall(kSysIoctl, static_cast<long>(fd),
                      static_cast<long>(request),
                      static_cast<long>(reinterpret_cast<IntPtr>(arg)));
}
inline long FutexRaw(Uint32* address, int operation, Uint32 value,
                     const Timespec* timeout = nullptr,
                     Uint32* address2 = nullptr, Uint32 value3 = 0) noexcept {
    return RawSyscall(kSysFutex,
                      static_cast<long>(reinterpret_cast<IntPtr>(address)),
                      static_cast<long>(operation), static_cast<long>(value),
                      static_cast<long>(reinterpret_cast<IntPtr>(timeout)),
                      static_cast<long>(reinterpret_cast<IntPtr>(address2)),
                      static_cast<long>(value3));
}
inline long MmapRaw(void* address, Size length, int protection, int flags,
                    int fd, Int64 offset) noexcept {
    return RawSyscall(kSysMmap, static_cast<long>(reinterpret_cast<IntPtr>(address)),
                      static_cast<long>(length), static_cast<long>(protection),
                      static_cast<long>(flags), static_cast<long>(fd),
                      static_cast<long>(offset));
}
inline long MunmapRaw(void* address, Size length) noexcept {
    return RawSyscall(kSysMunmap,
                      static_cast<long>(reinterpret_cast<IntPtr>(address)),
                      static_cast<long>(length));
}
inline long MprotectRaw(void* address, Size length, int protection) noexcept {
    return RawSyscall(kSysMprotect,
                      static_cast<long>(reinterpret_cast<IntPtr>(address)),
                      static_cast<long>(length), static_cast<long>(protection));
}
inline long MadviseRaw(void* address, Size length, int advice) noexcept {
    return RawSyscall(kSysMadvise,
                      static_cast<long>(reinterpret_cast<IntPtr>(address)),
                      static_cast<long>(length), static_cast<long>(advice));
}
inline long GetrandomRaw(void* buffer, Size length, unsigned int flags = 0) noexcept {
    return RawSyscall(kSysGetrandom,
                      static_cast<long>(reinterpret_cast<IntPtr>(buffer)),
                      static_cast<long>(length), static_cast<long>(flags));
}
inline bool IsTtyFd(int fd) noexcept {
    unsigned char termiosBuffer[64] = {};
    return IoctlRaw(fd, 0x5401ul, termiosBuffer) == 0;
}
#else
extern "C" long read(int, void*, __SIZE_TYPE__) noexcept;
extern "C" long write(int, const void*, __SIZE_TYPE__) noexcept;
extern "C" int close(int) noexcept;
extern "C" void _exit(int) noexcept;
extern "C" int openat(int, const char*, int, ...) noexcept;
extern "C" int isatty(int) noexcept;
extern "C" long sysconf(int) noexcept;
extern "C" int clock_gettime(int, void*) noexcept;
extern "C" int nanosleep(const void*, void*) noexcept;
extern "C" int sched_yield(void) noexcept;
inline long WriteFd(int fd, const void* data, Size count) noexcept {
    const long result = write(fd, data, count);
    if (result < 0) {
        return -Errno();
    }
    return result;
}
inline long ReadFd(int fd, void* data, Size count) noexcept {
    const long result = read(fd, data, count);
    if (result < 0) {
        return -Errno();
    }
    return result;
}
inline long CloseFd(int fd) noexcept {
    const int result = close(fd);
    return result < 0 ? -Errno() : 0;
}
inline long OpenAt(int dirfd, const char* path, int flags, int mode = 0) noexcept {
    const int result = openat(dirfd, path, flags, mode);
    return result < 0 ? -Errno() : result;
}
inline long ClockGettimeRaw(int clockId, Timespec* timestamp) noexcept {
    const int result = clock_gettime(clockId, timestamp);
    return result < 0 ? -Errno() : 0;
}
inline long NanosleepRaw(const Timespec* request, Timespec* remaining = nullptr) noexcept {
    const int result = nanosleep(request, remaining);
    return result < 0 ? -Errno() : 0;
}
inline long SchedYieldRaw() noexcept {
    const int result = sched_yield();
    return result < 0 ? -Errno() : 0;
}
inline long GetpidRaw() noexcept { return -ftl::sys::ENOSYS; }
inline long GettidRaw() noexcept { return -ftl::sys::ENOSYS; }
inline long IoctlRaw(int, unsigned long, void*) noexcept { return -ftl::sys::ENOSYS; }
inline long FutexRaw(Uint32*, int, Uint32, const Timespec* = nullptr,
                     Uint32* = nullptr, Uint32 = 0) noexcept {
    return -ftl::sys::ENOSYS;
}
inline long MmapRaw(void*, Size, int, int, int, Int64) noexcept { return -ftl::sys::ENOSYS; }
inline long MunmapRaw(void*, Size) noexcept { return -ftl::sys::ENOSYS; }
inline long MprotectRaw(void*, Size, int) noexcept { return -ftl::sys::ENOSYS; }
inline long MadviseRaw(void*, Size, int) noexcept { return -ftl::sys::ENOSYS; }
inline long GetrandomRaw(void*, Size, unsigned int = 0) noexcept { return -ftl::sys::ENOSYS; }
inline bool IsTtyFd(int fd) noexcept { return isatty(fd) != 0; }
#endif

inline Int64 MonotonicNs() noexcept {
    Timespec timestamp{};
    if (ClockGettimeRaw(ClockMonotonic, &timestamp) < 0) {
        return 0;
    }
    return timestamp.Seconds * 1000000000ll + timestamp.Nanoseconds;
}

inline void SleepNs(Int64 nanoseconds) noexcept {
    if (nanoseconds <= 0) {
        return;
    }
    Timespec request{};
    request.Seconds = nanoseconds / 1000000000ll;
    request.Nanoseconds = nanoseconds % 1000000000ll;
    Timespec remaining{};
    for (;;) {
        const long result = NanosleepRaw(&request, &remaining);
        if (result == -ftl::sys::EINTR) {
            request = remaining;
            continue;
        }
        break;
    }
}

inline void YieldThread() noexcept {
    const long result = SchedYieldRaw();
    (void)result;
}

#if defined(FTL_SYS_FREESTANDING)
inline const char* Getenv(const char*) noexcept { return nullptr; }
#elif defined(_WIN32)
inline const char* Getenv(const char* name) noexcept {
    if (name == nullptr) {
        return nullptr;
    }
    static thread_local char value[4096];
    const DWORD length =
        GetEnvironmentVariableA(name, value, sizeof(value));
    if (length == 0 || length >= sizeof(value)) {
        return nullptr;
    }
    return value;
}
#elif defined(__APPLE__)
extern "C" char*** _NSGetEnviron() noexcept;
inline bool IsEnvNameMatch(const char* entry, const char* name,
                           const char* equals) noexcept {
    const char* cursor = entry;
    while (cursor < equals && *name != '\0' && *cursor == *name) {
        ++cursor;
        ++name;
    }
    return cursor == equals && *name == '\0';
}
inline const char* Getenv(const char* name) noexcept {
    if (name == nullptr) {
        return nullptr;
    }
    char** environment = *_NSGetEnviron();
    if (environment == nullptr) {
        return nullptr;
    }
    for (char** entry = environment; *entry != nullptr; ++entry) {
        const char* cursor = *entry;
        const char* equals = cursor;
        while (*equals != '\0' && *equals != '=') {
            ++equals;
        }
        if (IsEnvNameMatch(cursor, name, equals)) {
            return equals + 1;
        }
    }
    return nullptr;
}
#else
extern "C" char** environ;
inline bool IsEnvNameMatch(const char* entry, const char* name,
                           const char* equals) noexcept {
    const char* cursor = entry;
    while (cursor < equals && *name != '\0' && *cursor == *name) {
        ++cursor;
        ++name;
    }
    return cursor == equals && *name == '\0';
}
inline const char* Getenv(const char* name) noexcept {
    if (name == nullptr || environ == nullptr) {
        return nullptr;
    }
    for (char** entry = environ; *entry != nullptr; ++entry) {
        const char* cursor = *entry;
        const char* equals = cursor;
        while (*equals != '\0' && *equals != '=') {
            ++equals;
        }
        if (IsEnvNameMatch(cursor, name, equals)) {
            return equals + 1;
        }
    }
    return nullptr;
}
#endif

[[noreturn]] inline void AbortProcess() noexcept {
#if defined(__GNUC__) || defined(__clang__)
#if defined(_MSC_VER)
    __fastfail(1);
#else
    __builtin_trap();
#endif
#else
    for (;;) {
    }
#endif
}

[[noreturn]] inline void ExitProcess(int status) noexcept {
#if defined(FTL_SYS_FREESTANDING)
    (void)status;
    AbortProcess();
#elif FTL_SYS_RAW_LINUX
    (void)RawSyscall(kSysExitGroup, static_cast<long>(status));
    for (;;) {
    }
#elif defined(_WIN32)
    ::ExitProcess(static_cast<UINT>(status));
    for (;;) {
    }
#else
    _exit(status);
    for (;;) {
    }
#endif
}

} // namespace ftl::sys
