#if !defined(_WIN32) && !defined(__EMSCRIPTEN__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE 1
#endif

#include "nt.hpp"
#include "sys.hpp"
#include "limits.hpp"

#if FTL_NT_LINUX
#include <sched.h>
#include <unistd.h>
#elif FTL_NT_POSIX
#include <fcntl.h>
#include <sched.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || \
    defined(__NetBSD__) || defined(__DragonFly__)
#include <stdlib.h>
#endif
#if !defined(MAP_ANONYMOUS) && defined(MAP_ANON)
#define MAP_ANONYMOUS MAP_ANON
#endif
#elif FTL_NT_WIN32
#if !defined(FTL_NT_WIN32_NO_BCRYPT)
#include <bcrypt.h>
#if defined(_MSC_VER)
#pragma comment(lib, "bcrypt.lib")
#endif
#endif
#endif

namespace ftl {
namespace nt {

namespace {

// ---------------------------------------------------------------------------
// Shared helpers / Общие помощники
// ---------------------------------------------------------------------------

Error RoundUpBytes(Size bytes, Uint64 pageSizeValue, Size* outRounded) noexcept {
    if (outRounded == nullptr || bytes == 0 || pageSizeValue == 0) {
        return Error::InvalidArgument;
    }
    if (pageSizeValue > static_cast<Uint64>(SizeMax)) {
        return Error::InvalidArgument;
    }
    const Size pageSize = static_cast<Size>(pageSizeValue);
    if (bytes > SizeMax - (pageSize - 1)) {
        return Error::Overflow;
    }
    *outRounded = ((bytes + (pageSize - 1)) / pageSize) * pageSize;
    return Error::None;
}

bool IsPageAligned(const void* address, Uint64 pageSizeValue) noexcept {
    if (address == nullptr || pageSizeValue == 0) {
        return false;
    }
    if (pageSizeValue > static_cast<Uint64>(static_cast<UintPtr>(-1))) {
        return false;
    }
    return (reinterpret_cast<UintPtr>(address) %
            static_cast<UintPtr>(pageSizeValue)) == 0;
}

bool IsValidProtection(MemoryProtection protection) noexcept {
    return protection == MemoryProtection::NoAccess ||
           protection == MemoryProtection::ReadOnly ||
           protection == MemoryProtection::ReadWrite;
}

bool IsValidAdvice(MemoryAdvice advice) noexcept {
    switch (advice) {
        case MemoryAdvice::Normal:
        case MemoryAdvice::Sequential:
        case MemoryAdvice::Random:
        case MemoryAdvice::WillNeed:
        case MemoryAdvice::DontNeed:
            return true;
    }
    return false;
}

[[maybe_unused]] Error MapErrnoCommon(int errorNumber) noexcept {
    constexpr int kIntr = ::ftl::sys::EINTR;
    constexpr int kAgain = ::ftl::sys::EAGAIN;
    constexpr int kNoEnt = ::ftl::sys::ENOENT;
    constexpr int kAcces = ::ftl::sys::EACCES;
    constexpr int kPerm = ::ftl::sys::EPERM;
    constexpr int kExist = ::ftl::sys::EEXIST;
    constexpr int kNoMem = ::ftl::sys::ENOMEM;
    constexpr int kInval = ::ftl::sys::EINVAL;
    constexpr int kBadf = ::ftl::sys::EBADF;
    constexpr int kBusy = ::ftl::sys::EBUSY;
    constexpr int kPipe = ::ftl::sys::EPIPE;
    constexpr int kTimedOut = ::ftl::sys::ETIMEDOUT;
    constexpr int kOverflow = ::ftl::sys::EOVERFLOW;
    constexpr int kRange = ::ftl::sys::ERANGE;
    constexpr int kNoSys = ::ftl::sys::ENOSYS;
    constexpr int kIo = ::ftl::sys::EIO;
#if !defined(_WIN32)
    constexpr int kSrch = ::ftl::sys::ESRCH;
    constexpr int kChild = ::ftl::sys::ECHILD;
    constexpr int kFault = ::ftl::sys::EFAULT;
    constexpr int kOpNotSupp = ::ftl::sys::EOPNOTSUPP;
#endif
    switch (errorNumber) {
        case 0:
            return Error::None;
        case kIntr:
            return Error::Interrupted;
        case kAgain:
            return Error::WouldBlock;
        case kNoEnt:
#if !defined(_WIN32)
        case kSrch:
        case kChild:
#endif
            return Error::NotFound;
        case kAcces:
        case kPerm:
            return Error::PermissionDenied;
        case kExist:
            return Error::AlreadyExists;
        case kNoMem:
            return Error::OutOfMemory;
        case kInval:
#if !defined(_WIN32)
        case kFault:
#endif
            return Error::InvalidArgument;
        case kBadf:
            return Error::Closed;
        case kBusy:
            return Error::Busy;
        case kPipe:
            return Error::BrokenPipe;
        case kTimedOut:
            return Error::TimedOut;
        case kOverflow:
        case kRange:
            return Error::Overflow;
        case kNoSys:
#if !defined(_WIN32)
        case kOpNotSupp:
#endif
            return Error::NotSupported;
        case kIo:
            return Error::IoError;
        default:
            return Error::Unknown;
    }
}

void CopyBytes(void* destination, const void* source, Size count) noexcept {
    Uint8* const out = static_cast<Uint8*>(destination);
    const Uint8* const in = static_cast<const Uint8*>(source);
    for (Size i = 0; i < count; ++i) {
        out[i] = in[i];
    }
}

void ZeroBytes(void* destination, Size count) noexcept {
    Uint8* const out = static_cast<Uint8*>(destination);
    for (Size i = 0; i < count; ++i) {
        out[i] = 0;
    }
}

#if FTL_NT_LINUX
int ToLinuxProtection(MemoryProtection protection) noexcept {
    switch (protection) {
        case MemoryProtection::NoAccess:
            return linux_sys::ProtNone;
        case MemoryProtection::ReadOnly:
            return linux_sys::ProtRead;
        case MemoryProtection::ReadWrite:
            return linux_sys::ProtRead | linux_sys::ProtWrite;
    }
    return linux_sys::ProtNone;
}

int ToLinuxAdvice(MemoryAdvice advice) noexcept {
    switch (advice) {
        case MemoryAdvice::Normal:
            return linux_sys::AdvNormal;
        case MemoryAdvice::Sequential:
            return linux_sys::AdvSequential;
        case MemoryAdvice::Random:
            return linux_sys::AdvRandom;
        case MemoryAdvice::WillNeed:
            return linux_sys::AdvWillNeed;
        case MemoryAdvice::DontNeed:
            return linux_sys::AdvDontNeed;
    }
    return linux_sys::AdvNormal;
}

Error BackendMapAnonymous(Size bytes, MemoryProtection protection,
                          void** outAddress) noexcept {
    if (outAddress == nullptr) {
        return Error::InvalidArgument;
    }
    *outAddress = nullptr;
    const long raw = linux_sys::RawMmap(
        nullptr, bytes, ToLinuxProtection(protection),
        linux_sys::MapPrivate | linux_sys::MapAnonymousFlag, -1, 0);
    if (linux_sys::IsSyscallError(raw)) {
        return linux_sys::MapErrno(linux_sys::SyscallErrno(raw));
    }
    *outAddress = reinterpret_cast<void*>(static_cast<IntPtr>(raw));
    return Error::None;
}

Error BackendReserve(Size bytes, void** outAddress) noexcept {
    if (outAddress == nullptr) {
        return Error::InvalidArgument;
    }
    *outAddress = nullptr;
    const long raw = linux_sys::RawMmap(
        nullptr, bytes, linux_sys::ProtNone,
        linux_sys::MapPrivate | linux_sys::MapAnonymousFlag |
            linux_sys::MapNoReserve,
        -1, 0);
    if (linux_sys::IsSyscallError(raw)) {
        return linux_sys::MapErrno(linux_sys::SyscallErrno(raw));
    }
    *outAddress = reinterpret_cast<void*>(static_cast<IntPtr>(raw));
    return Error::None;
}

Error BackendCommit(void* address, Size bytes,
                    MemoryProtection protection) noexcept {
    const long raw =
        linux_sys::RawMprotect(address, bytes, ToLinuxProtection(protection));
    if (linux_sys::IsSyscallError(raw)) {
        return linux_sys::MapErrno(linux_sys::SyscallErrno(raw));
    }
    return Error::None;
}

Error BackendDecommit(void* address, Size bytes) noexcept {
    const long adviseRaw =
        linux_sys::RawMadvise(address, bytes, linux_sys::AdvDontNeed);
    if (linux_sys::IsSyscallError(adviseRaw)) {
        return linux_sys::MapErrno(linux_sys::SyscallErrno(adviseRaw));
    }
    const long protectRaw =
        linux_sys::RawMprotect(address, bytes, linux_sys::ProtNone);
    if (linux_sys::IsSyscallError(protectRaw)) {
        return linux_sys::MapErrno(linux_sys::SyscallErrno(protectRaw));
    }
    return Error::None;
}

Error BackendProtect(void* address, Size bytes,
                     MemoryProtection protection) noexcept {
    return BackendCommit(address, bytes, protection);
}

Error BackendAdvise(void* address, Size bytes, MemoryAdvice advice) noexcept {
    const long raw =
        linux_sys::RawMadvise(address, bytes, ToLinuxAdvice(advice));
    if (linux_sys::IsSyscallError(raw)) {
        return linux_sys::MapErrno(linux_sys::SyscallErrno(raw));
    }
    return Error::None;
}

Error BackendRelease(void* address, Size bytes) noexcept {
    const long raw = linux_sys::RawMunmap(address, bytes);
    if (linux_sys::IsSyscallError(raw)) {
        return linux_sys::MapErrno(linux_sys::SyscallErrno(raw));
    }
    return Error::None;
}
#elif FTL_NT_POSIX
int ToPosixProtection(MemoryProtection protection) noexcept {
    switch (protection) {
        case MemoryProtection::NoAccess:
            return PROT_NONE;
        case MemoryProtection::ReadOnly:
            return PROT_READ;
        case MemoryProtection::ReadWrite:
            return PROT_READ | PROT_WRITE;
    }
    return PROT_NONE;
}

Error BackendMapAnonymous(Size bytes, MemoryProtection protection,
                          void** outAddress) noexcept {
    if (outAddress == nullptr) {
        return Error::InvalidArgument;
    }
    *outAddress = nullptr;
    const void* mapped = ::mmap(nullptr, bytes, ToPosixProtection(protection),
                                MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (mapped == MAP_FAILED) {
        return MapErrnoCommon(::ftl::sys::Errno());
    }
    *outAddress = const_cast<void*>(mapped);
    return Error::None;
}

Error BackendReserve(Size bytes, void** outAddress) noexcept {
    if (outAddress == nullptr) {
        return Error::InvalidArgument;
    }
    *outAddress = nullptr;
    int flags = MAP_PRIVATE | MAP_ANONYMOUS;
#if defined(MAP_NORESERVE)
    flags |= MAP_NORESERVE;
#endif
    const void* mapped = ::mmap(nullptr, bytes, PROT_NONE, flags, -1, 0);
    if (mapped == MAP_FAILED) {
        return MapErrnoCommon(::ftl::sys::Errno());
    }
    *outAddress = const_cast<void*>(mapped);
    return Error::None;
}

Error BackendCommit(void* address, Size bytes,
                    MemoryProtection protection) noexcept {
    if (::mprotect(address, bytes, ToPosixProtection(protection)) != 0) {
        return MapErrnoCommon(::ftl::sys::Errno());
    }
    return Error::None;
}

Error BackendDecommit(void* address, Size bytes) noexcept {
#if defined(MADV_DONTNEED)
    if (::madvise(address, bytes, MADV_DONTNEED) != 0 && ::ftl::sys::Errno() != ::ftl::sys::EINVAL) {
        return MapErrnoCommon(::ftl::sys::Errno());
    }
#else
    (void)address;
    (void)bytes;
#endif
    if (::mprotect(address, bytes, PROT_NONE) != 0) {
        return MapErrnoCommon(::ftl::sys::Errno());
    }
    return Error::None;
}

Error BackendProtect(void* address, Size bytes,
                     MemoryProtection protection) noexcept {
    return BackendCommit(address, bytes, protection);
}

Error BackendAdvise(void* address, Size bytes, MemoryAdvice advice) noexcept {
#if defined(MADV_NORMAL) && defined(MADV_SEQUENTIAL) && defined(MADV_RANDOM) && \
    defined(MADV_WILLNEED) && defined(MADV_DONTNEED)
    int nativeAdvice = MADV_NORMAL;
    switch (advice) {
        case MemoryAdvice::Normal:
            nativeAdvice = MADV_NORMAL;
            break;
        case MemoryAdvice::Sequential:
            nativeAdvice = MADV_SEQUENTIAL;
            break;
        case MemoryAdvice::Random:
            nativeAdvice = MADV_RANDOM;
            break;
        case MemoryAdvice::WillNeed:
            nativeAdvice = MADV_WILLNEED;
            break;
        case MemoryAdvice::DontNeed:
            nativeAdvice = MADV_DONTNEED;
            break;
    }
    if (::madvise(address, bytes, nativeAdvice) != 0) {
        return MapErrnoCommon(::ftl::sys::Errno());
    }
    return Error::None;
#else
    (void)address;
    (void)bytes;
    (void)advice;
    return Error::NotSupported;
#endif
}

Error BackendRelease(void* address, Size bytes) noexcept {
    if (::munmap(address, bytes) != 0) {
        return MapErrnoCommon(::ftl::sys::Errno());
    }
    return Error::None;
}
#elif FTL_NT_WIN32
DWORD ToWinProtection(MemoryProtection protection) noexcept {
    switch (protection) {
        case MemoryProtection::NoAccess:
            return PAGE_NOACCESS;
        case MemoryProtection::ReadOnly:
            return PAGE_READONLY;
        case MemoryProtection::ReadWrite:
            return PAGE_READWRITE;
    }
    return PAGE_NOACCESS;
}

Error BackendMapAnonymous(Size bytes, MemoryProtection protection,
                          void** outAddress) noexcept {
    if (outAddress == nullptr) {
        return Error::InvalidArgument;
    }
    *outAddress = nullptr;
    void* mapped = ::VirtualAlloc(nullptr, static_cast<SIZE_T>(bytes),
                                  MEM_RESERVE | MEM_COMMIT,
                                  ToWinProtection(protection));
    if (mapped == nullptr) {
        return win32::MapErrorCode(::GetLastError());
    }
    *outAddress = mapped;
    return Error::None;
}

Error BackendReserve(Size bytes, void** outAddress) noexcept {
    if (outAddress == nullptr) {
        return Error::InvalidArgument;
    }
    *outAddress = nullptr;
    void* mapped = ::VirtualAlloc(nullptr, static_cast<SIZE_T>(bytes),
                                  MEM_RESERVE, PAGE_NOACCESS);
    if (mapped == nullptr) {
        return win32::MapErrorCode(::GetLastError());
    }
    *outAddress = mapped;
    return Error::None;
}

Error BackendCommit(void* address, Size bytes,
                    MemoryProtection protection) noexcept {
    void* committed = ::VirtualAlloc(
        address, static_cast<SIZE_T>(bytes), MEM_COMMIT,
        ToWinProtection(protection));
    if (committed == nullptr) {
        return win32::MapErrorCode(::GetLastError());
    }
    return Error::None;
}

Error BackendDecommit(void* address, Size bytes) noexcept {
    if (::VirtualFree(address, static_cast<SIZE_T>(bytes), MEM_DECOMMIT) == 0) {
        return win32::MapErrorCode(::GetLastError());
    }
    return Error::None;
}

Error BackendProtect(void* address, Size bytes,
                     MemoryProtection protection) noexcept {
    DWORD oldProtect = 0;
    if (::VirtualProtect(address, static_cast<SIZE_T>(bytes),
                         ToWinProtection(protection), &oldProtect) == 0) {
        return win32::MapErrorCode(::GetLastError());
    }
    return Error::None;
}

Error BackendAdvise(void* address, Size bytes, MemoryAdvice advice) noexcept {
    (void)address;
    (void)bytes;
    (void)advice;
    return Error::NotSupported;
}

Error BackendRelease(void* address, Size bytes) noexcept {
    (void)bytes;
    if (::VirtualFree(address, 0, MEM_RELEASE) == 0) {
        return win32::MapErrorCode(::GetLastError());
    }
    return Error::None;
}
#else
Error BackendMapAnonymous(Size bytes, MemoryProtection protection,
                          void** outAddress) noexcept {
    (void)bytes;
    (void)protection;
    if (outAddress != nullptr) {
        *outAddress = nullptr;
    }
    return Error::NotSupported;
}

Error BackendReserve(Size bytes, void** outAddress) noexcept {
    (void)bytes;
    if (outAddress != nullptr) {
        *outAddress = nullptr;
    }
    return Error::NotSupported;
}

Error BackendCommit(void* address, Size bytes,
                    MemoryProtection protection) noexcept {
    (void)address;
    (void)bytes;
    (void)protection;
    return Error::NotSupported;
}

Error BackendDecommit(void* address, Size bytes) noexcept {
    (void)address;
    (void)bytes;
    return Error::NotSupported;
}

Error BackendProtect(void* address, Size bytes,
                     MemoryProtection protection) noexcept {
    (void)address;
    (void)bytes;
    (void)protection;
    return Error::NotSupported;
}

Error BackendAdvise(void* address, Size bytes, MemoryAdvice advice) noexcept {
    (void)address;
    (void)bytes;
    (void)advice;
    return Error::NotSupported;
}

Error BackendRelease(void* address, Size bytes) noexcept {
    (void)address;
    (void)bytes;
    return Error::NotSupported;
}
#endif

Uint64 BackendPageSize() noexcept {
#if FTL_NT_LINUX || FTL_NT_POSIX
    const long value = ::sysconf(_SC_PAGESIZE);
    return value > 0 ? static_cast<Uint64>(value) : static_cast<Uint64>(4096u);
#elif FTL_NT_WIN32
    return win32::PageSize();
#else
    return static_cast<Uint64>(65536u);
#endif
}

Uint64 BackendGranularity() noexcept {
#if FTL_NT_WIN32
    return win32::Granularity();
#elif FTL_NT_EMSCRIPTEN || FTL_NT_FREESTANDING
    return static_cast<Uint64>(65536u);
#elif FTL_NT_LINUX || FTL_NT_POSIX
    return BackendPageSize();
#else
    return static_cast<Uint64>(65536u);
#endif
}

[[maybe_unused]] inline void CpuRelax() noexcept {
#if (defined(__GNUC__) || defined(__clang__)) && \
    (defined(__x86_64__) || defined(__i386__))
    __builtin_ia32_pause();
#elif (defined(__GNUC__) || defined(__clang__)) && \
    (defined(__aarch64__) || defined(__arm__))
    __asm__ volatile("yield" ::: "memory");
#else
    #if defined(_MSC_VER)
    _ReadWriteBarrier();
#else
    __atomic_signal_fence(__ATOMIC_SEQ_CST);
#endif
#endif
}

} // namespace

// ---------------------------------------------------------------------------
// Platform names / Имена платформ
// ---------------------------------------------------------------------------

const char* PlatformName(Platform platform) noexcept {
    switch (platform) {
        case Platform::Linux:
            return "Linux";
        case Platform::MacOS:
            return "macOS";
        case Platform::FreeBSD:
            return "FreeBSD";
        case Platform::NetBSD:
            return "NetBSD";
        case Platform::OpenBSD:
            return "OpenBSD";
        case Platform::DragonFly:
            return "DragonFly";
        case Platform::Windows:
            return "Windows";
        case Platform::Emscripten:
            return "Emscripten";
        case Platform::Unsupported:
            return "Unsupported";
    }
    return "Unsupported";
}

const char* BackendName() noexcept {
#if FTL_NT_LINUX
#if FTL_NT_RAW_SYSCALL
    return "linux-raw-syscall";
#else
    return "linux-libc-syscall";
#endif
#elif FTL_NT_WIN32
    return "win32-api";
#elif FTL_NT_POSIX
    return "posix-libc";
#elif FTL_NT_EMSCRIPTEN
    return "unsupported";
#else
    return "unsupported";
#endif
}

// ---------------------------------------------------------------------------
// Portable memory facade / Переносимый фасад памяти
// ---------------------------------------------------------------------------

Uint64 PageSize() noexcept {
    return BackendPageSize();
}

Uint64 Granularity() noexcept {
    return BackendGranularity();
}

Result<void*> MapAnonymous(Size bytes, MemoryProtection protection) noexcept {
    if (!IsValidProtection(protection)) {
        return Result<void*>(Error::InvalidArgument);
    }
    Size rounded = 0;
    const Error roundError = RoundUpBytes(bytes, PageSize(), &rounded);
    if (roundError != Error::None) {
        return Result<void*>(roundError);
    }
    void* address = nullptr;
    const Error error = BackendMapAnonymous(rounded, protection, &address);
    if (error != Error::None) {
        return Result<void*>(error);
    }
    return Result<void*>(static_cast<void*>(address));
}

Result<void*> ReservePages(Size bytes) noexcept {
    Size rounded = 0;
    const Error roundError = RoundUpBytes(bytes, PageSize(), &rounded);
    if (roundError != Error::None) {
        return Result<void*>(roundError);
    }
    void* address = nullptr;
    const Error error = BackendReserve(rounded, &address);
    if (error != Error::None) {
        return Result<void*>(error);
    }
    return Result<void*>(static_cast<void*>(address));
}

Error CommitPages(void* address, Size bytes, MemoryProtection protection) noexcept {
    if (!IsValidProtection(protection)) {
        return Error::InvalidArgument;
    }
    const Uint64 pageSize = PageSize();
    if (!IsPageAligned(address, pageSize)) {
        return Error::InvalidArgument;
    }
    Size rounded = 0;
    const Error roundError = RoundUpBytes(bytes, pageSize, &rounded);
    if (roundError != Error::None) {
        return roundError;
    }
    return BackendCommit(address, rounded, protection);
}

Error DecommitPages(void* address, Size bytes) noexcept {
    const Uint64 pageSize = PageSize();
    if (!IsPageAligned(address, pageSize)) {
        return Error::InvalidArgument;
    }
    Size rounded = 0;
    const Error roundError = RoundUpBytes(bytes, pageSize, &rounded);
    if (roundError != Error::None) {
        return roundError;
    }
    return BackendDecommit(address, rounded);
}

Error ProtectPages(void* address, Size bytes, MemoryProtection protection) noexcept {
    if (!IsValidProtection(protection)) {
        return Error::InvalidArgument;
    }
    const Uint64 pageSize = PageSize();
    if (!IsPageAligned(address, pageSize)) {
        return Error::InvalidArgument;
    }
    Size rounded = 0;
    const Error roundError = RoundUpBytes(bytes, pageSize, &rounded);
    if (roundError != Error::None) {
        return roundError;
    }
    return BackendProtect(address, rounded, protection);
}

Error AdvisePages(void* address, Size bytes, MemoryAdvice advice) noexcept {
    if (!IsValidAdvice(advice)) {
        return Error::InvalidArgument;
    }
    const Uint64 pageSize = PageSize();
    if (!IsPageAligned(address, pageSize)) {
        return Error::InvalidArgument;
    }
    Size rounded = 0;
    const Error roundError = RoundUpBytes(bytes, pageSize, &rounded);
    if (roundError != Error::None) {
        return roundError;
    }
    return BackendAdvise(address, rounded, advice);
}

Error ReleasePages(void* address, Size bytes) noexcept {
    const Uint64 pageSize = PageSize();
    if (!IsPageAligned(address, pageSize)) {
        return Error::InvalidArgument;
    }
    Size rounded = 0;
    const Error roundError = RoundUpBytes(bytes, pageSize, &rounded);
    if (roundError != Error::None) {
        return roundError;
    }
    return BackendRelease(address, rounded);
}

// ---------------------------------------------------------------------------
// Mapping / Отображение
// ---------------------------------------------------------------------------

Mapping::Mapping() noexcept = default;

Mapping::~Mapping() noexcept {
    (void)Release();
}

Mapping::Mapping(Mapping&& other) noexcept
    : base_(other.base_),
      size_(other.size_),
      lastError_(other.lastError_),
      valid_(other.valid_) {
    other.base_ = nullptr;
    other.size_ = 0;
    other.lastError_ = Error::None;
    other.valid_ = false;
}

Mapping& Mapping::operator=(Mapping&& other) noexcept {
    if (this == &other) {
        return *this;
    }
    (void)Release();
    base_ = other.base_;
    size_ = other.size_;
    lastError_ = other.lastError_;
    valid_ = other.valid_;
    other.base_ = nullptr;
    other.size_ = 0;
    other.lastError_ = Error::None;
    other.valid_ = false;
    return *this;
}

Result<Mapping> Mapping::Create(Size bytes, MemoryProtection protection) noexcept {
    if (!IsValidProtection(protection)) {
        return Result<Mapping>(Error::InvalidArgument);
    }
    Size rounded = 0;
    const Error roundError = RoundUpBytes(bytes, PageSize(), &rounded);
    if (roundError != Error::None) {
        return Result<Mapping>(roundError);
    }
    void* address = nullptr;
    const Error error = BackendMapAnonymous(rounded, protection, &address);
    if (error != Error::None) {
        return Result<Mapping>(error);
    }
    Mapping mapping;
    mapping.base_ = address;
    mapping.size_ = rounded;
    mapping.lastError_ = Error::None;
    mapping.valid_ = true;
    return Result<Mapping>(static_cast<Mapping&&>(mapping));
}

Result<Mapping> Mapping::Reserve(Size bytes) noexcept {
    Size rounded = 0;
    const Error roundError = RoundUpBytes(bytes, PageSize(), &rounded);
    if (roundError != Error::None) {
        return Result<Mapping>(roundError);
    }
    void* address = nullptr;
    const Error error = BackendReserve(rounded, &address);
    if (error != Error::None) {
        return Result<Mapping>(error);
    }
    Mapping mapping;
    mapping.base_ = address;
    mapping.size_ = rounded;
    mapping.lastError_ = Error::None;
    mapping.valid_ = true;
    return Result<Mapping>(static_cast<Mapping&&>(mapping));
}

Error Mapping::Commit(Size offset, Size bytes, MemoryProtection protection) noexcept {
    if (!valid_) {
        lastError_ = Error::Closed;
        return lastError_;
    }
    if (!IsValidProtection(protection)) {
        lastError_ = Error::InvalidArgument;
        return lastError_;
    }
    const Uint64 pageSize = PageSize();
    if (pageSize == 0 || (static_cast<Uint64>(offset) % pageSize) != 0) {
        lastError_ = Error::InvalidArgument;
        return lastError_;
    }
    Size rounded = 0;
    const Error roundError = RoundUpBytes(bytes, pageSize, &rounded);
    if (roundError != Error::None) {
        lastError_ = roundError;
        return lastError_;
    }
    if (offset >= size_ || rounded > size_ - offset) {
        lastError_ = Error::InvalidArgument;
        return lastError_;
    }
    Uint8* const baseBytes = static_cast<Uint8*>(base_);
    lastError_ = BackendCommit(baseBytes + offset, rounded, protection);
    return lastError_;
}

Error Mapping::Decommit(Size offset, Size bytes) noexcept {
    if (!valid_) {
        lastError_ = Error::Closed;
        return lastError_;
    }
    const Uint64 pageSize = PageSize();
    if (pageSize == 0 || (static_cast<Uint64>(offset) % pageSize) != 0) {
        lastError_ = Error::InvalidArgument;
        return lastError_;
    }
    Size rounded = 0;
    const Error roundError = RoundUpBytes(bytes, pageSize, &rounded);
    if (roundError != Error::None) {
        lastError_ = roundError;
        return lastError_;
    }
    if (offset >= size_ || rounded > size_ - offset) {
        lastError_ = Error::InvalidArgument;
        return lastError_;
    }
    Uint8* const baseBytes = static_cast<Uint8*>(base_);
    lastError_ = BackendDecommit(baseBytes + offset, rounded);
    return lastError_;
}

Error Mapping::Protect(Size offset, Size bytes,
                       MemoryProtection protection) noexcept {
    if (!valid_) {
        lastError_ = Error::Closed;
        return lastError_;
    }
    if (!IsValidProtection(protection)) {
        lastError_ = Error::InvalidArgument;
        return lastError_;
    }
    const Uint64 pageSize = PageSize();
    if (pageSize == 0 || (static_cast<Uint64>(offset) % pageSize) != 0) {
        lastError_ = Error::InvalidArgument;
        return lastError_;
    }
    Size rounded = 0;
    const Error roundError = RoundUpBytes(bytes, pageSize, &rounded);
    if (roundError != Error::None) {
        lastError_ = roundError;
        return lastError_;
    }
    if (offset >= size_ || rounded > size_ - offset) {
        lastError_ = Error::InvalidArgument;
        return lastError_;
    }
    Uint8* const baseBytes = static_cast<Uint8*>(base_);
    lastError_ = BackendProtect(baseBytes + offset, rounded, protection);
    return lastError_;
}

Error Mapping::ProtectAll(MemoryProtection protection) noexcept {
    if (!valid_) {
        lastError_ = Error::Closed;
        return lastError_;
    }
    return Protect(0, size_, protection);
}

Error Mapping::Advise(MemoryAdvice advice, Size offset, Size bytes) noexcept {
    if (!valid_) {
        lastError_ = Error::Closed;
        return lastError_;
    }
    if (!IsValidAdvice(advice)) {
        lastError_ = Error::InvalidArgument;
        return lastError_;
    }
    const Uint64 pageSize = PageSize();
    if (pageSize == 0 || (static_cast<Uint64>(offset) % pageSize) != 0) {
        lastError_ = Error::InvalidArgument;
        return lastError_;
    }
    if (offset >= size_) {
        lastError_ = Error::InvalidArgument;
        return lastError_;
    }
    Size effectiveBytes = bytes;
    if (effectiveBytes == 0) {
        effectiveBytes = size_ - offset;
    }
    Size rounded = 0;
    const Error roundError = RoundUpBytes(effectiveBytes, pageSize, &rounded);
    if (roundError != Error::None) {
        lastError_ = roundError;
        return lastError_;
    }
    if (rounded > size_ - offset) {
        lastError_ = Error::InvalidArgument;
        return lastError_;
    }
    Uint8* const baseBytes = static_cast<Uint8*>(base_);
    lastError_ = BackendAdvise(baseBytes + offset, rounded, advice);
    return lastError_;
}

Error Mapping::Release() noexcept {
    if (!valid_) {
        lastError_ = Error::None;
        return Error::None;
    }
    void* const oldBase = base_;
    const Size oldSize = size_;
    base_ = nullptr;
    size_ = 0;
    valid_ = false;
    lastError_ = BackendRelease(oldBase, oldSize);
    return lastError_;
}

// ---------------------------------------------------------------------------
// Linux raw syscall helpers / Помощники сырых вызовов Linux
// ---------------------------------------------------------------------------
#if FTL_NT_LINUX

#if !FTL_NT_RAW_SYSCALL
long Syscall(long number, long a0, long a1, long a2, long a3, long a4,
             long a5) noexcept {
    ::ftl::sys::Errno() = 0;
    const long result = ::syscall(number, a0, a1, a2, a3, a4, a5);
    if (result == -1) {
        const int errorNumber = ::ftl::sys::Errno();
        return errorNumber != 0 ? -static_cast<long>(errorNumber) : -::ftl::sys::ENOSYS;
    }
    return result;
}
#endif

Error linux_sys::MapErrno(int errorNumber) noexcept {
    return MapErrnoCommon(errorNumber);
}

NativeStatus linux_sys::StatusFromRaw(long rawResult) noexcept {
    if (!IsSyscallError(rawResult)) {
        return NativeStatus{Error::None, static_cast<Int64>(rawResult)};
    }
    return NativeStatus{MapErrno(SyscallErrno(rawResult)),
                        static_cast<Int64>(rawResult)};
}

Result<void*> linux_sys::Mmap(void* hint, Size length, int protection, int flags,
                              int descriptor, Uint64 offset) noexcept {
    if (length == 0) {
        return Result<void*>(Error::InvalidArgument);
    }
    if (length > static_cast<Size>(::ftl::NumericLimits<long>::Max())) {
        return Result<void*>(Error::Overflow);
    }
    const long raw =
        RawMmap(hint, length, protection, flags, descriptor, offset);
    if (IsSyscallError(raw)) {
        return Result<void*>(MapErrno(SyscallErrno(raw)));
    }
    return Result<void*>(reinterpret_cast<void*>(static_cast<IntPtr>(raw)));
}

Error linux_sys::Munmap(void* address, Size length) noexcept {
    if (address == nullptr || length == 0) {
        return Error::InvalidArgument;
    }
    const long raw = RawMunmap(address, length);
    return raw == 0 ? Error::None : MapErrno(SyscallErrno(raw));
}

Error linux_sys::Mprotect(void* address, Size length, int protection) noexcept {
    if (address == nullptr || length == 0) {
        return Error::InvalidArgument;
    }
    const long raw = RawMprotect(address, length, protection);
    return raw == 0 ? Error::None : MapErrno(SyscallErrno(raw));
}

Error linux_sys::Madvise(void* address, Size length, int advice) noexcept {
    if (address == nullptr || length == 0) {
        return Error::InvalidArgument;
    }
    const long raw = RawMadvise(address, length, advice);
    return raw == 0 ? Error::None : MapErrno(SyscallErrno(raw));
}

Result<void*> linux_sys::MapAnonymous(Size length, int protection) noexcept {
    return Mmap(nullptr, length, protection,
                MapPrivate | MapAnonymousFlag, -1, 0);
}

Result<Uint64> linux_sys::Gettid() noexcept {
    const long raw = RawGettid();
    if (IsSyscallError(raw)) {
        return Result<Uint64>(MapErrno(SyscallErrno(raw)));
    }
    if (raw <= 0) {
        return Result<Uint64>(Error::IoError);
    }
    return Result<Uint64>(static_cast<Uint64>(raw));
}

Result<Uint64> linux_sys::Getpid() noexcept {
    const long raw = RawGetpid();
    if (IsSyscallError(raw)) {
        return Result<Uint64>(MapErrno(SyscallErrno(raw)));
    }
    if (raw <= 0) {
        return Result<Uint64>(Error::IoError);
    }
    return Result<Uint64>(static_cast<Uint64>(raw));
}

Error linux_sys::SchedYield() noexcept {
    const long raw = RawSchedYield();
    return raw == 0 ? Error::None : MapErrno(SyscallErrno(raw));
}

Error linux_sys::Nanosleep(const Timespec* request, Timespec* remaining) noexcept {
    if (request == nullptr) {
        return Error::InvalidArgument;
    }
    const long raw = RawNanosleep(request, remaining);
    return raw == 0 ? Error::None : MapErrno(SyscallErrno(raw));
}

Result<Timespec> linux_sys::ClockGettime(int clockId) noexcept {
    Timespec timestamp;
    const long raw = RawClockGettime(clockId, &timestamp);
    if (IsSyscallError(raw)) {
        return Result<Timespec>(MapErrno(SyscallErrno(raw)));
    }
    return Result<Timespec>(static_cast<Timespec&&>(timestamp));
}

Result<Uint64> linux_sys::ClockGettimeNanoseconds(int clockId) noexcept {
    Result<Timespec> timestamp = ClockGettime(clockId);
    if (timestamp.HasError()) {
        return Result<Uint64>(timestamp.error);
    }
    const Timespec& value = timestamp.value;
    if (value.seconds < 0 || value.nanoseconds < 0 ||
        value.nanoseconds >= static_cast<Int64>(1000000000)) {
        return Result<Uint64>(Error::InvalidArgument);
    }
    const Uint64 seconds = static_cast<Uint64>(value.seconds);
    const Uint64 maximum = ::ftl::NumericLimits<Uint64>::Max();
    if (seconds > maximum / static_cast<Uint64>(1000000000)) {
        return Result<Uint64>(Error::Overflow);
    }
    return Result<Uint64>(
        seconds * static_cast<Uint64>(1000000000) +
        static_cast<Uint64>(value.nanoseconds));
}

Result<Size> linux_sys::Getrandom(void* buffer, Size length,
                                  unsigned int flags) noexcept {
    if (length > 0 && buffer == nullptr) {
        return Result<Size>(Error::InvalidArgument);
    }
    if (length > static_cast<Size>(::ftl::NumericLimits<long>::Max())) {
        return Result<Size>(Error::Overflow);
    }
    const long raw = RawGetrandom(buffer, length, flags);
    if (IsSyscallError(raw)) {
        return Result<Size>(MapErrno(SyscallErrno(raw)));
    }
    return Result<Size>(static_cast<Size>(raw));
}

Result<int> linux_sys::Openat(int directoryFd, const char* path, int flags,
                              int mode) noexcept {
    if (path == nullptr) {
        return Result<int>(Error::InvalidArgument);
    }
    const long raw = RawOpenat(directoryFd, path, flags, mode);
    if (IsSyscallError(raw)) {
        return Result<int>(MapErrno(SyscallErrno(raw)));
    }
    return Result<int>(static_cast<int>(raw));
}

Error linux_sys::Close(int descriptor) noexcept {
    const long raw = RawClose(descriptor);
    return raw == 0 ? Error::None : MapErrno(SyscallErrno(raw));
}

Result<Size> linux_sys::Read(int descriptor, void* buffer, Size count) noexcept {
    if (count > 0 && buffer == nullptr) {
        return Result<Size>(Error::InvalidArgument);
    }
    if (count > static_cast<Size>(::ftl::NumericLimits<long>::Max())) {
        return Result<Size>(Error::Overflow);
    }
    const long raw = RawRead(descriptor, buffer, count);
    if (IsSyscallError(raw)) {
        return Result<Size>(MapErrno(SyscallErrno(raw)));
    }
    return Result<Size>(static_cast<Size>(raw));
}

Result<Size> linux_sys::Write(int descriptor, const void* buffer,
                              Size count) noexcept {
    if (count > 0 && buffer == nullptr) {
        return Result<Size>(Error::InvalidArgument);
    }
    if (count > static_cast<Size>(::ftl::NumericLimits<long>::Max())) {
        return Result<Size>(Error::Overflow);
    }
    const long raw = RawWrite(descriptor, buffer, count);
    if (IsSyscallError(raw)) {
        return Result<Size>(MapErrno(SyscallErrno(raw)));
    }
    return Result<Size>(static_cast<Size>(raw));
}

NativeStatus linux_sys::FutexWait(Uint32* address, Uint32 expected,
                                  const Timespec* timeout,
                                  bool isPrivate) noexcept {
    if (address == nullptr) {
        return NativeStatus{Error::InvalidArgument,
                            -static_cast<Int64>(::ftl::sys::EINVAL)};
    }
    const int operation =
        isPrivate ? FutexWaitPrivateOp : FutexWaitOp;
    const long raw = RawFutex(address, operation, expected, timeout, nullptr, 0);
    return StatusFromRaw(raw);
}

Result<Uint32> linux_sys::FutexWake(Uint32* address, Uint32 count,
                                    bool isPrivate) noexcept {
    if (address == nullptr) {
        return Result<Uint32>(Error::InvalidArgument);
    }
    const int operation =
        isPrivate ? FutexWakePrivateOp : FutexWakeOp;
    const long raw = RawFutex(address, operation, count, nullptr, nullptr, 0);
    if (IsSyscallError(raw)) {
        return Result<Uint32>(MapErrno(SyscallErrno(raw)));
    }
    return Result<Uint32>(static_cast<Uint32>(raw));
}

NativeStatus linux_sys::FutexCompareRequeue(
    Uint32* address, Uint32 wakeCount, Uint32 requeueCount,
    Uint32 compareValue, Uint32* newAddress, bool isPrivate) noexcept {
    if (address == nullptr || newAddress == nullptr) {
        return NativeStatus{Error::InvalidArgument,
                            -static_cast<Int64>(::ftl::sys::EINVAL)};
    }
    const int operation = isPrivate ? FutexCompareRequeuePrivateOp
                                    : FutexCompareRequeueOp;
    const long raw = Syscall(
        SYS_futex, static_cast<long>(reinterpret_cast<IntPtr>(address)),
        static_cast<long>(operation), static_cast<long>(wakeCount),
        static_cast<long>(requeueCount),
        static_cast<long>(reinterpret_cast<IntPtr>(newAddress)),
        static_cast<long>(compareValue));
    return StatusFromRaw(raw);
}

#endif // FTL_NT_LINUX

// ---------------------------------------------------------------------------
// POSIX fallback backend / POSIX-фолбэк
// ---------------------------------------------------------------------------
#if FTL_NT_POSIX

Error posix::MapErrnoToError(int errorNumber) noexcept {
    return MapErrnoCommon(errorNumber);
}

Uint64 posix::PageSize() noexcept {
    return BackendPageSize();
}

Result<void*> posix::MapAnonymous(Size length,
                                  MemoryProtection protection) noexcept {
    if (!IsValidProtection(protection)) {
        return Result<void*>(Error::InvalidArgument);
    }
    Size rounded = 0;
    const Error roundError = RoundUpBytes(length, PageSize(), &rounded);
    if (roundError != Error::None) {
        return Result<void*>(roundError);
    }
    void* address = nullptr;
    const Error error = BackendMapAnonymous(rounded, protection, &address);
    if (error != Error::None) {
        return Result<void*>(error);
    }
    return Result<void*>(static_cast<void*>(address));
}

Result<void*> posix::ReservePages(Size length) noexcept {
    Size rounded = 0;
    const Error roundError = RoundUpBytes(length, PageSize(), &rounded);
    if (roundError != Error::None) {
        return Result<void*>(roundError);
    }
    void* address = nullptr;
    const Error error = BackendReserve(rounded, &address);
    if (error != Error::None) {
        return Result<void*>(error);
    }
    return Result<void*>(static_cast<void*>(address));
}

Error posix::CommitPages(void* address, Size length,
                         MemoryProtection protection) noexcept {
    if (!IsValidProtection(protection) ||
        !IsPageAligned(address, PageSize())) {
        return Error::InvalidArgument;
    }
    Size rounded = 0;
    const Error roundError = RoundUpBytes(length, PageSize(), &rounded);
    if (roundError != Error::None) {
        return roundError;
    }
    return BackendCommit(address, rounded, protection);
}

Error posix::DecommitPages(void* address, Size length) noexcept {
    if (!IsPageAligned(address, PageSize())) {
        return Error::InvalidArgument;
    }
    Size rounded = 0;
    const Error roundError = RoundUpBytes(length, PageSize(), &rounded);
    if (roundError != Error::None) {
        return roundError;
    }
    return BackendDecommit(address, rounded);
}

Error posix::ProtectPages(void* address, Size length,
                          MemoryProtection protection) noexcept {
    if (!IsValidProtection(protection) ||
        !IsPageAligned(address, PageSize())) {
        return Error::InvalidArgument;
    }
    Size rounded = 0;
    const Error roundError = RoundUpBytes(length, PageSize(), &rounded);
    if (roundError != Error::None) {
        return roundError;
    }
    return BackendProtect(address, rounded, protection);
}

Error posix::AdvisePages(void* address, Size length,
                         MemoryAdvice advice) noexcept {
    if (!IsValidAdvice(advice) || !IsPageAligned(address, PageSize())) {
        return Error::InvalidArgument;
    }
    Size rounded = 0;
    const Error roundError = RoundUpBytes(length, PageSize(), &rounded);
    if (roundError != Error::None) {
        return roundError;
    }
    return BackendAdvise(address, rounded, advice);
}

Error posix::UnmapPages(void* address, Size length) noexcept {
    if (!IsPageAligned(address, PageSize())) {
        return Error::InvalidArgument;
    }
    Size rounded = 0;
    const Error roundError = RoundUpBytes(length, PageSize(), &rounded);
    if (roundError != Error::None) {
        return roundError;
    }
    return BackendRelease(address, rounded);
}

Result<void*> posix::RawMmap(void* hint, Size length, int protection, int flags,
                             int descriptor, Uint64 offset) noexcept {
    if (length == 0) {
        return Result<void*>(Error::InvalidArgument);
    }
    const void* mapped = ::mmap(hint, length, protection, flags, descriptor,
                                static_cast<off_t>(offset));
    if (mapped == MAP_FAILED) {
        return Result<void*>(MapErrnoCommon(::ftl::sys::Errno()));
    }
    return Result<void*>(const_cast<void*>(mapped));
}

Result<Uint64> posix::Gettid() noexcept {
#if defined(__APPLE__)
    Uint64 threadId = 0;
    if (::pthread_threadid_np(nullptr, &threadId) != 0 || threadId == 0) {
        return Result<Uint64>(Error::IoError);
    }
    return Result<Uint64>(static_cast<Uint64>(threadId));
#elif defined(__FreeBSD__) || defined(__DragonFly__)
    const long threadId = ::pthread_getthreadid_np();
    if (threadId <= 0) {
        return Result<Uint64>(Error::IoError);
    }
    return Result<Uint64>(static_cast<Uint64>(threadId));
#else
    const pthread_t self = ::pthread_self();
    const Uint64 token =
        static_cast<Uint64>(reinterpret_cast<UintPtr>(self));
    return Result<Uint64>(token != 0 ? token : static_cast<Uint64>(1));
#endif
}

Result<Uint64> posix::Getpid() noexcept {
    const pid_t identifier = ::getpid();
    if (identifier <= 0) {
        return Result<Uint64>(Error::IoError);
    }
    return Result<Uint64>(static_cast<Uint64>(identifier));
}

Error posix::SchedYield() noexcept {
    if (::sched_yield() != 0) {
        return MapErrnoCommon(::ftl::sys::Errno());
    }
    return Error::None;
}

Error posix::Nanosleep(const Timespec* request, Timespec* remaining) noexcept {
    if (request == nullptr) {
        return Error::InvalidArgument;
    }
    struct timespec nativeRequest {};
    nativeRequest.tv_sec = static_cast<time_t>(request->seconds);
    nativeRequest.tv_nsec = static_cast<long>(request->nanoseconds);
    struct timespec nativeRemaining {};
    const int result =
        ::nanosleep(&nativeRequest, remaining != nullptr ? &nativeRemaining
                                                         : nullptr);
    if (result != 0) {
        const int errorNumber = ::ftl::sys::Errno();
        if (remaining != nullptr) {
            remaining->seconds = static_cast<Int64>(nativeRemaining.tv_sec);
            remaining->nanoseconds =
                static_cast<Int64>(nativeRemaining.tv_nsec);
        }
        return MapErrnoCommon(errorNumber);
    }
    if (remaining != nullptr) {
        remaining->seconds = 0;
        remaining->nanoseconds = 0;
    }
    return Error::None;
}

Result<Timespec> posix::ClockGettime(ClockId clock) noexcept {
    clockid_t nativeClock = CLOCK_REALTIME;
    switch (clock) {
        case ClockId::Realtime:
            nativeClock = CLOCK_REALTIME;
            break;
        case ClockId::Monotonic:
            nativeClock = CLOCK_MONOTONIC;
            break;
        case ClockId::BootTime:
#if defined(CLOCK_BOOTTIME)
            nativeClock = CLOCK_BOOTTIME;
#else
            return Result<Timespec>(Error::NotSupported);
#endif
            break;
        default:
            return Result<Timespec>(Error::InvalidArgument);
    }
    struct timespec nativeTime {};
    if (::clock_gettime(nativeClock, &nativeTime) != 0) {
        return Result<Timespec>(MapErrnoCommon(::ftl::sys::Errno()));
    }
    Timespec result;
    result.seconds = static_cast<Int64>(nativeTime.tv_sec);
    result.nanoseconds = static_cast<Int64>(nativeTime.tv_nsec);
    return Result<Timespec>(static_cast<Timespec&&>(result));
}

Result<Size> posix::GetRandom(void* buffer, Size length) noexcept {
    if (length == 0) {
        return Result<Size>(static_cast<Size>(0));
    }
    if (buffer == nullptr) {
        return Result<Size>(Error::InvalidArgument);
    }
#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || \
    defined(__NetBSD__) || defined(__DragonFly__)
    ::arc4random_buf(buffer, length);
    return Result<Size>(static_cast<Size>(length));
#else
    const int descriptor = ::open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (descriptor < 0) {
        return Result<Size>(MapErrnoCommon(::ftl::sys::Errno()));
    }
    Uint8* const out = static_cast<Uint8*>(buffer);
    Size filled = 0;
    while (filled < length) {
        const ssize_t got = ::read(descriptor, out + filled, length - filled);
        if (got < 0) {
            if (::ftl::sys::Errno() == ::ftl::sys::EINTR) {
                continue;
            }
            const Error error = MapErrnoCommon(::ftl::sys::Errno());
            (void)::close(descriptor);
            return Result<Size>(error);
        }
        if (got == 0) {
            (void)::close(descriptor);
            return Result<Size>(Error::IoError);
        }
        filled += static_cast<Size>(got);
    }
    (void)::close(descriptor);
    return Result<Size>(static_cast<Size>(filled));
#endif
}

#endif // FTL_NT_POSIX

// ---------------------------------------------------------------------------
// Win32 backend / Бэкенд Win32
// ---------------------------------------------------------------------------
#if FTL_NT_WIN32

Error win32::MapErrorCode(DWORD code) noexcept {
    switch (code) {
        case ERROR_SUCCESS:
            return Error::None;
        case ERROR_NOT_ENOUGH_MEMORY:
        case ERROR_OUTOFMEMORY:
        case ERROR_COMMITMENT_LIMIT:
            return Error::OutOfMemory;
        case ERROR_INVALID_PARAMETER:
        case ERROR_INVALID_ADDRESS:
        case ERROR_BAD_ARGUMENTS:
        case ERROR_INVALID_FLAGS:
            return Error::InvalidArgument;
        case ERROR_ACCESS_DENIED:
        case ERROR_PRIVILEGE_NOT_HELD:
        case ERROR_WRITE_PROTECT:
            return Error::PermissionDenied;
        case ERROR_NOT_SUPPORTED:
        case ERROR_CALL_NOT_IMPLEMENTED:
            return Error::NotSupported;
        case ERROR_BUSY:
        case ERROR_LOCK_VIOLATION:
        case ERROR_SHARING_VIOLATION:
            return Error::Busy;
        case ERROR_TIMEOUT:
            return Error::TimedOut;
        case ERROR_OPERATION_ABORTED:
            return Error::Interrupted;
        case ERROR_INVALID_HANDLE:
            return Error::Closed;
        case ERROR_NOT_FOUND:
        case ERROR_FILE_NOT_FOUND:
        case ERROR_PATH_NOT_FOUND:
            return Error::NotFound;
        case ERROR_ALREADY_EXISTS:
        case ERROR_FILE_EXISTS:
            return Error::AlreadyExists;
        case ERROR_BROKEN_PIPE:
        case ERROR_NO_DATA:
            return Error::BrokenPipe;
        case ERROR_INSUFFICIENT_BUFFER:
        case ERROR_BUFFER_OVERFLOW:
            return Error::Overflow;
        default:
            return Error::IoError;
    }
}

NativeStatus win32::StatusFromErrorCode(DWORD code) noexcept {
    return NativeStatus{MapErrorCode(code), static_cast<Int64>(code)};
}

Result<void*> win32::VirtualReserve(Size bytes) noexcept {
    if (bytes == 0) {
        return Result<void*>(Error::InvalidArgument);
    }
    ::SetLastError(ERROR_SUCCESS);
    void* address = ::VirtualAlloc(nullptr, static_cast<SIZE_T>(bytes),
                                   MEM_RESERVE, PAGE_NOACCESS);
    if (address == nullptr) {
        return Result<void*>(MapErrorCode(::GetLastError()));
    }
    return Result<void*>(static_cast<void*>(address));
}

Result<void*> win32::VirtualCommit(void* address, Size bytes,
                                   MemoryProtection protection) noexcept {
    if (address == nullptr || bytes == 0 || !IsValidProtection(protection)) {
        return Result<void*>(Error::InvalidArgument);
    }
    ::SetLastError(ERROR_SUCCESS);
    void* committed = ::VirtualAlloc(address, static_cast<SIZE_T>(bytes),
                                     MEM_COMMIT, ToWinProtection(protection));
    if (committed == nullptr) {
        return Result<void*>(MapErrorCode(::GetLastError()));
    }
    return Result<void*>(static_cast<void*>(committed));
}

Error win32::VirtualDecommit(void* address, Size bytes) noexcept {
    if (address == nullptr || bytes == 0) {
        return Error::InvalidArgument;
    }
    ::SetLastError(ERROR_SUCCESS);
    if (::VirtualFree(address, static_cast<SIZE_T>(bytes), MEM_DECOMMIT) == 0) {
        return MapErrorCode(::GetLastError());
    }
    return Error::None;
}

Result<void*> win32::VirtualMap(Size bytes,
                                MemoryProtection protection) noexcept {
    if (bytes == 0 || !IsValidProtection(protection)) {
        return Result<void*>(Error::InvalidArgument);
    }
    ::SetLastError(ERROR_SUCCESS);
    void* address = ::VirtualAlloc(nullptr, static_cast<SIZE_T>(bytes),
                                   MEM_RESERVE | MEM_COMMIT,
                                   ToWinProtection(protection));
    if (address == nullptr) {
        return Result<void*>(MapErrorCode(::GetLastError()));
    }
    return Result<void*>(static_cast<void*>(address));
}

Error win32::VirtualProtectPages(void* address, Size bytes,
                                 MemoryProtection protection) noexcept {
    if (address == nullptr || bytes == 0 || !IsValidProtection(protection)) {
        return Error::InvalidArgument;
    }
    DWORD oldProtection = 0;
    ::SetLastError(ERROR_SUCCESS);
    if (::VirtualProtect(address, static_cast<SIZE_T>(bytes),
                         ToWinProtection(protection), &oldProtection) == 0) {
        return MapErrorCode(::GetLastError());
    }
    return Error::None;
}

Error win32::VirtualRelease(void* address) noexcept {
    if (address == nullptr) {
        return Error::InvalidArgument;
    }
    ::SetLastError(ERROR_SUCCESS);
    if (::VirtualFree(address, 0, MEM_RELEASE) == 0) {
        return MapErrorCode(::GetLastError());
    }
    return Error::None;
}

Uint64 win32::CurrentThreadId() noexcept {
    return static_cast<Uint64>(::GetCurrentThreadId());
}

Uint32 win32::CurrentProcessId() noexcept {
    return static_cast<Uint32>(::GetCurrentProcessId());
}

Uint64 win32::QueryPerformanceCounterValue() noexcept {
    LARGE_INTEGER counter {};
    if (::QueryPerformanceCounter(&counter) == 0) {
        return 0;
    }
    return static_cast<Uint64>(counter.QuadPart);
}

Uint64 win32::QueryPerformanceFrequencyValue() noexcept {
    LARGE_INTEGER frequency {};
    if (::QueryPerformanceFrequency(&frequency) == 0 ||
        frequency.QuadPart <= 0) {
        return 0;
    }
    return static_cast<Uint64>(frequency.QuadPart);
}

Result<Timespec> win32::ClockGettime(ClockId clock) noexcept {
    if (clock == ClockId::Realtime) {
        FILETIME fileTime {};
        ::GetSystemTimePreciseAsFileTime(&fileTime);
        ULARGE_INTEGER value {};
        value.LowPart = fileTime.dwLowDateTime;
        value.HighPart = fileTime.dwHighDateTime;
        constexpr Uint64 kWindowsEpochDelta = 116444736000000000ull;
        if (value.QuadPart < kWindowsEpochDelta) {
            Timespec epoch;
            return Result<Timespec>(static_cast<Timespec&&>(epoch));
        }
        const Uint64 hundredNanoseconds = value.QuadPart - kWindowsEpochDelta;
        Timespec result;
        result.seconds = static_cast<Int64>(hundredNanoseconds / 10000000ull);
        result.nanoseconds =
            static_cast<Int64>((hundredNanoseconds % 10000000ull) * 100ull);
        return Result<Timespec>(static_cast<Timespec&&>(result));
    }
    if (clock == ClockId::Monotonic || clock == ClockId::BootTime) {
        const Uint64 frequency = QueryPerformanceFrequencyValue();
        if (frequency == 0) {
            return Result<Timespec>(Error::NotSupported);
        }
        const Uint64 counter = QueryPerformanceCounterValue();
        const Uint64 wholeSeconds = counter / frequency;
        const Uint64 remainder = counter % frequency;
        // QPC frequency is a fixed power-of-two-friendly value in practice
        // (typically 10 MHz); guard the multiply for unusually large rates.
        Uint64 nanoseconds = 0;
        if (remainder <= ::ftl::NumericLimits<Uint64>::Max() / 1000000000ull) {
            nanoseconds = (remainder * 1000000000ull) / frequency;
        } else {
            const Uint64 quotient = remainder / frequency;
            const Uint64 rest = remainder % frequency;
            nanoseconds = quotient * 1000000000ull +
                          (rest * 1000000000ull) / frequency;
        }
        Timespec result;
        result.seconds = static_cast<Int64>(wholeSeconds);
        result.nanoseconds = static_cast<Int64>(nanoseconds % 1000000000ull);
        result.seconds += static_cast<Int64>(nanoseconds / 1000000000ull);
        return Result<Timespec>(static_cast<Timespec&&>(result));
    }
    return Result<Timespec>(Error::InvalidArgument);
}

Error win32::WaitOnAddressValue(const Uint32* address, Uint32 expected,
                                Uint64 timeoutNanoseconds,
                                bool infinite) noexcept {
    if (address == nullptr) {
        return Error::InvalidArgument;
    }
    DWORD timeoutMilliseconds = INFINITE;
    if (!infinite) {
        if (timeoutNanoseconds == 0) {
            timeoutMilliseconds = 0;
        } else {
            const Uint64 milliseconds =
                (timeoutNanoseconds + 999999ull) / 1000000ull;
            timeoutMilliseconds =
                milliseconds >= static_cast<Uint64>(INFINITE - 1)
                    ? static_cast<DWORD>(INFINITE - 1)
                    : static_cast<DWORD>(milliseconds);
        }
    }
    const BOOL result = ::WaitOnAddress(
        const_cast<Uint32*>(address), &expected, sizeof(expected),
        timeoutMilliseconds);
    if (result != 0) {
        return Error::None;
    }
    const DWORD lastError = ::GetLastError();
    if (lastError == ERROR_TIMEOUT) {
        return Error::TimedOut;
    }
    return MapErrorCode(lastError);
}

void win32::WakeOneAddress(const Uint32* address) noexcept {
    if (address != nullptr) {
        ::WakeByAddressSingle(const_cast<Uint32*>(address));
    }
}

void win32::WakeAllAddress(const Uint32* address) noexcept {
    if (address != nullptr) {
        ::WakeByAddressAll(const_cast<Uint32*>(address));
    }
}

NativeStatus win32::BCryptGenRandomBytes(void* buffer, Size length) noexcept {
    if (length == 0) {
        return NativeStatus{Error::None, 0};
    }
    if (buffer == nullptr) {
        return NativeStatus{Error::InvalidArgument, 0};
    }
    Uint8* const out = static_cast<Uint8*>(buffer);
    Size offset = 0;
    while (offset < length) {
        const Size remaining = length - offset;
        const Size chunk =
            remaining > static_cast<Size>(::ftl::NumericLimits<ULONG>::Max())
                ? static_cast<Size>(::ftl::NumericLimits<ULONG>::Max())
                : remaining;
#if defined(FTL_NT_WIN32_NO_BCRYPT)
        using RtlGenRandomFn = BOOLEAN(WINAPI*)(PVOID, ULONG);
        HMODULE module = ::GetModuleHandleW(L"advapi32.dll");
        if (module == nullptr) {
            module = ::LoadLibraryW(L"advapi32.dll");
        }
        if (module == nullptr) {
            return NativeStatus{Error::IoError,
                                static_cast<Int64>(::GetLastError())};
        }
        FARPROC proc = ::GetProcAddress(module, "SystemFunction036");
        if (proc == nullptr) {
            return NativeStatus{Error::NotSupported,
                                static_cast<Int64>(::GetLastError())};
        }
        RtlGenRandomFn generator = nullptr;
        void* rawProc = reinterpret_cast<void*>(proc);
        __builtin_memcpy(&generator, &rawProc, sizeof(generator));
        if (generator(out + offset, static_cast<ULONG>(chunk)) == 0) {
            return NativeStatus{Error::IoError,
                                static_cast<Int64>(::GetLastError())};
        }
#else
        const NTSTATUS status = ::BCryptGenRandom(
            nullptr, out + offset, static_cast<ULONG>(chunk),
            BCRYPT_USE_SYSTEM_PREFERRED_RNG);
        if (status < 0) {
            constexpr Uint32 kStatusInvalidParameter = 0xC000000Du;
            const Error error =
                (static_cast<Uint32>(status) & 0xFFFFFFFFu) ==
                        kStatusInvalidParameter
                    ? Error::InvalidArgument
                    : Error::IoError;
            return NativeStatus{error, static_cast<Int64>(status)};
        }
#endif
        offset += chunk;
    }
    return NativeStatus{Error::None, 0};
}

Error win32::SleepNanoseconds(Uint64 nanoseconds) noexcept {
    if (nanoseconds == 0) {
        return Error::None;
    }
    Uint64 milliseconds = (nanoseconds + 999999ull) / 1000000ull;
    const Uint64 maximumChunk =
        static_cast<Uint64>(::ftl::NumericLimits<DWORD>::Max()) - 1ull;
    while (milliseconds > 0) {
        const Uint64 chunk = milliseconds > maximumChunk ? maximumChunk
                                                         : milliseconds;
        ::Sleep(static_cast<DWORD>(chunk));
        milliseconds -= chunk;
    }
    return Error::None;
}

void win32::SwitchThread() noexcept {
    (void)::SwitchToThread();
}

Uint64 win32::PageSize() noexcept {
    SYSTEM_INFO info {};
    ::GetSystemInfo(&info);
    return info.dwPageSize != 0 ? static_cast<Uint64>(info.dwPageSize)
                                : static_cast<Uint64>(4096u);
}

Uint64 win32::Granularity() noexcept {
    SYSTEM_INFO info {};
    ::GetSystemInfo(&info);
    return info.dwAllocationGranularity != 0
               ? static_cast<Uint64>(info.dwAllocationGranularity)
               : static_cast<Uint64>(65536u);
}

#endif // FTL_NT_WIN32

// ---------------------------------------------------------------------------
// Portable thread, time and random helpers / Переносимые помощники потоков, времени и случайности
// ---------------------------------------------------------------------------

ThreadId CurrentThreadId() noexcept {
#if FTL_NT_LINUX
    const long raw = linux_sys::RawGettid();
    return raw > 0 ? static_cast<ThreadId>(raw) : static_cast<ThreadId>(0);
#elif FTL_NT_WIN32
    return win32::CurrentThreadId();
#elif FTL_NT_POSIX
    Result<Uint64> result = posix::Gettid();
    return result.HasError() ? static_cast<ThreadId>(1) : result.value;
#else
    return static_cast<ThreadId>(1);
#endif
}

Uint64 CurrentProcessId() noexcept {
#if FTL_NT_LINUX
    const long raw = linux_sys::RawGetpid();
    return raw > 0 ? static_cast<Uint64>(raw) : static_cast<Uint64>(0);
#elif FTL_NT_WIN32
    return static_cast<Uint64>(win32::CurrentProcessId());
#elif FTL_NT_POSIX
    Result<Uint64> result = posix::Getpid();
    return result.HasError() ? static_cast<Uint64>(1) : result.value;
#else
    return static_cast<Uint64>(1);
#endif
}

#pragma push_macro("Yield")
#undef Yield
void Yield() noexcept {
#if FTL_NT_LINUX
    (void)linux_sys::RawSchedYield();
#elif FTL_NT_WIN32
    win32::SwitchThread();
#elif FTL_NT_POSIX
    (void)posix::SchedYield();
#else
    #if defined(_MSC_VER)
    _ReadWriteBarrier();
#else
    __atomic_signal_fence(__ATOMIC_SEQ_CST);
#endif
#endif
}

Error SleepNs(Uint64 nanoseconds) noexcept {
#if FTL_NT_LINUX
    Timespec request;
    const Uint64 seconds = nanoseconds / 1000000000ull;
    if (seconds >
        static_cast<Uint64>(::ftl::NumericLimits<Int64>::Max())) {
        return Error::InvalidArgument;
    }
    request.seconds = static_cast<Int64>(seconds);
    request.nanoseconds =
        static_cast<Int64>(nanoseconds % 1000000000ull);
    for (;;) {
        Timespec remaining;
        const long raw = linux_sys::RawNanosleep(&request, &remaining);
        if (!linux_sys::IsSyscallError(raw)) {
            return Error::None;
        }
        const int errorNumber = linux_sys::SyscallErrno(raw);
        if (errorNumber == ::ftl::sys::EINTR) {
            if (remaining.seconds < 0 || remaining.nanoseconds < 0 ||
                remaining.nanoseconds >= static_cast<Int64>(1000000000)) {
                return Error::Interrupted;
            }
            request = remaining;
            continue;
        }
        return linux_sys::MapErrno(errorNumber);
    }
#elif FTL_NT_WIN32
    return win32::SleepNanoseconds(nanoseconds);
#elif FTL_NT_POSIX
    const Uint64 seconds = nanoseconds / 1000000000ull;
    if (seconds >
        static_cast<Uint64>(::ftl::NumericLimits<Int64>::Max())) {
        return Error::InvalidArgument;
    }
    Timespec request;
    request.seconds = static_cast<Int64>(seconds);
    request.nanoseconds =
        static_cast<Int64>(nanoseconds % 1000000000ull);
    for (;;) {
        Timespec remaining;
        const Error error = posix::Nanosleep(&request, &remaining);
        if (error == Error::None) {
            return Error::None;
        }
        if (error == Error::Interrupted) {
            request = remaining;
            continue;
        }
        return error;
    }
#else
    (void)nanoseconds;
    return Error::NotSupported;
#endif
}

Result<Timespec> ClockGettime(ClockId clock) noexcept {
#if FTL_NT_LINUX
    int nativeClock = 0;
    switch (clock) {
        case ClockId::Realtime:
            nativeClock = linux_sys::ClockRealtime;
            break;
        case ClockId::Monotonic:
            nativeClock = linux_sys::ClockMonotonic;
            break;
        case ClockId::BootTime:
            nativeClock = linux_sys::ClockBootTime;
            break;
        default:
            return Result<Timespec>(Error::InvalidArgument);
    }
    return linux_sys::ClockGettime(nativeClock);
#elif FTL_NT_WIN32
    return win32::ClockGettime(clock);
#elif FTL_NT_POSIX
    return posix::ClockGettime(clock);
#else
    switch (clock) {
        case ClockId::Realtime:
        case ClockId::Monotonic:
        case ClockId::BootTime:
            return Result<Timespec>(Error::NotSupported);
        default:
            return Result<Timespec>(Error::InvalidArgument);
    }
#endif
}

Result<Uint64> ClockGettimeNanoseconds(ClockId clock) noexcept {
    Result<Timespec> timestamp = ClockGettime(clock);
    if (timestamp.HasError()) {
        return Result<Uint64>(timestamp.error);
    }
    const Timespec& value = timestamp.value;
    if (value.seconds < 0 || value.nanoseconds < 0 ||
        value.nanoseconds >= static_cast<Int64>(1000000000)) {
        return Result<Uint64>(Error::InvalidArgument);
    }
    const Uint64 seconds = static_cast<Uint64>(value.seconds);
    const Uint64 maximum = ::ftl::NumericLimits<Uint64>::Max();
    if (seconds > maximum / static_cast<Uint64>(1000000000)) {
        return Result<Uint64>(Error::Overflow);
    }
    return Result<Uint64>(
        seconds * static_cast<Uint64>(1000000000) +
        static_cast<Uint64>(value.nanoseconds));
}

Result<Size> GetRandomBytes(void* buffer, Size bytes) noexcept {
    if (bytes == 0) {
        return Result<Size>(static_cast<Size>(0));
    }
    if (buffer == nullptr) {
        return Result<Size>(Error::InvalidArgument);
    }
#if FTL_NT_LINUX
    Uint8* const out = static_cast<Uint8*>(buffer);
    Size filled = 0;
    while (filled < bytes) {
        const Size remaining = bytes - filled;
        const Size chunk =
            remaining > (static_cast<Size>(1) << 30)
                ? (static_cast<Size>(1) << 30)
                : remaining;
        const long raw = linux_sys::RawGetrandom(out + filled, chunk, 0);
        if (linux_sys::IsSyscallError(raw)) {
            const int errorNumber = linux_sys::SyscallErrno(raw);
            if (errorNumber == ::ftl::sys::EINTR) {
                continue;
            }
            return Result<Size>(linux_sys::MapErrno(errorNumber));
        }
        if (raw <= 0) {
            return Result<Size>(Error::IoError);
        }
        filled += static_cast<Size>(raw);
    }
    return Result<Size>(static_cast<Size>(filled));
#elif FTL_NT_WIN32
    const NativeStatus status = win32::BCryptGenRandomBytes(buffer, bytes);
    if (!status.IsOk()) {
        return Result<Size>(status.error);
    }
    return Result<Size>(static_cast<Size&&>(bytes));
#elif FTL_NT_POSIX
    return posix::GetRandom(buffer, bytes);
#else
    return Result<Size>(Error::NotSupported);
#endif
}

// ---------------------------------------------------------------------------
// Portable futex wrappers / Переносимые обёртки futex
// ---------------------------------------------------------------------------

NativeStatus FutexWait(Uint32* address, Uint32 expected,
                       const Timespec* timeout, bool isPrivate) noexcept {
    if (address == nullptr) {
        return NativeStatus{Error::InvalidArgument, 0};
    }
#if FTL_NT_LINUX
    return linux_sys::FutexWait(address, expected, timeout, isPrivate);
#elif FTL_NT_WIN32
    (void)isPrivate;
    bool infinite = timeout == nullptr;
    Uint64 timeoutNanoseconds = 0;
    if (!infinite) {
        if (timeout->seconds < 0 || timeout->nanoseconds < 0 ||
            timeout->nanoseconds >= static_cast<Int64>(1000000000)) {
            return NativeStatus{Error::InvalidArgument, 0};
        }
        const Uint64 seconds = static_cast<Uint64>(timeout->seconds);
        const Uint64 maximum = ::ftl::NumericLimits<Uint64>::Max();
        if (seconds > maximum / static_cast<Uint64>(1000000000)) {
            return NativeStatus{Error::Overflow, 0};
        }
        timeoutNanoseconds =
            seconds * static_cast<Uint64>(1000000000) +
            static_cast<Uint64>(timeout->nanoseconds);
    }
    const Error error = win32::WaitOnAddressValue(
        address, expected, timeoutNanoseconds, infinite);
    return NativeStatus{error, 0};
#else
    (void)address;
    (void)expected;
    (void)timeout;
    (void)isPrivate;
    return NativeStatus{Error::NotSupported, 0};
#endif
}

Result<Uint32> FutexWake(Uint32* address, Uint32 count, bool isPrivate) noexcept {
    if (address == nullptr) {
        return Result<Uint32>(Error::InvalidArgument);
    }
#if FTL_NT_LINUX
    return linux_sys::FutexWake(address, count, isPrivate);
#elif FTL_NT_WIN32
    (void)isPrivate;
    if (count == 0) {
        return Result<Uint32>(static_cast<Uint32>(0));
    }
    if (count == 1) {
        win32::WakeOneAddress(address);
        return Result<Uint32>(static_cast<Uint32>(1));
    }
    win32::WakeAllAddress(address);
    return Result<Uint32>(static_cast<Uint32>(0xFFFFFFFFu));
#else
    (void)address;
    (void)count;
    (void)isPrivate;
    return Result<Uint32>(Error::NotSupported);
#endif
}

NativeStatus FutexRequeue(Uint32* address, Uint32 wakeCount, Uint32 requeueCount,
                          Uint32* newAddress, bool isPrivate) noexcept {
    if (address == nullptr || newAddress == nullptr) {
        return NativeStatus{Error::InvalidArgument, 0};
    }
#if FTL_NT_LINUX
    const int operation =
        isPrivate ? linux_sys::FutexRequeuePrivateOp : linux_sys::FutexRequeueOp;
    const long raw = linux_sys::Syscall(
        SYS_futex, static_cast<long>(reinterpret_cast<IntPtr>(address)),
        static_cast<long>(operation), static_cast<long>(wakeCount),
        static_cast<long>(requeueCount),
        static_cast<long>(reinterpret_cast<IntPtr>(newAddress)), 0);
    return linux_sys::StatusFromRaw(raw);
#else
    (void)address;
    (void)wakeCount;
    (void)requeueCount;
    (void)newAddress;
    (void)isPrivate;
    return NativeStatus{Error::NotSupported, 0};
#endif
}

NativeStatus FutexCompareRequeue(Uint32* address, Uint32 wakeCount,
                                 Uint32 requeueCount, Uint32 compareValue,
                                 Uint32* newAddress, bool isPrivate) noexcept {
    if (address == nullptr || newAddress == nullptr) {
        return NativeStatus{Error::InvalidArgument, 0};
    }
#if FTL_NT_LINUX
    return linux_sys::FutexCompareRequeue(address, wakeCount, requeueCount,
                                          compareValue, newAddress, isPrivate);
#else
    (void)address;
    (void)wakeCount;
    (void)requeueCount;
    (void)compareValue;
    (void)newAddress;
    (void)isPrivate;
    return NativeStatus{Error::NotSupported, 0};
#endif
}

// ---------------------------------------------------------------------------
// Futex class / Класс Futex
// ---------------------------------------------------------------------------
#if FTL_NT_POSIX

Futex::Futex() noexcept : word_(0) {
    (void)::pthread_mutex_init(&mutex_, nullptr);
    (void)::pthread_cond_init(&condition_, nullptr);
}

Futex::~Futex() noexcept {
    (void)::pthread_cond_destroy(&condition_);
    (void)::pthread_mutex_destroy(&mutex_);
}

Futex::Futex(Futex&& other) noexcept : word_(0) {
    (void)::pthread_mutex_init(&mutex_, nullptr);
    (void)::pthread_cond_init(&condition_, nullptr);
    (void)::pthread_mutex_lock(&other.mutex_);
    word_ = other.word_;
    other.word_ = 0;
    (void)::pthread_mutex_unlock(&other.mutex_);
}

Futex& Futex::operator=(Futex&& other) noexcept {
    if (this == &other) {
        return *this;
    }
    (void)::pthread_mutex_lock(&other.mutex_);
    (void)::pthread_mutex_lock(&mutex_);
    word_ = other.word_;
    other.word_ = 0;
    (void)::pthread_mutex_unlock(&mutex_);
    (void)::pthread_mutex_unlock(&other.mutex_);
    return *this;
}

Uint32 Futex::Value() const noexcept {
    (void)::pthread_mutex_lock(const_cast<pthread_mutex_t*>(&mutex_));
    const Uint32 value = word_;
    (void)::pthread_mutex_unlock(const_cast<pthread_mutex_t*>(&mutex_));
    return value;
}

void Futex::SetValue(Uint32 value) noexcept {
    (void)::pthread_mutex_lock(&mutex_);
    word_ = value;
    (void)::pthread_mutex_unlock(&mutex_);
}

Uint32 Futex::Exchange(Uint32 value) noexcept {
    (void)::pthread_mutex_lock(&mutex_);
    const Uint32 oldValue = word_;
    word_ = value;
    (void)::pthread_mutex_unlock(&mutex_);
    return oldValue;
}

bool Futex::CompareExchange(Uint32& expected, Uint32 desired) noexcept {
    (void)::pthread_mutex_lock(&mutex_);
    bool exchanged = false;
    if (word_ == expected) {
        word_ = desired;
        exchanged = true;
    } else {
        expected = word_;
    }
    (void)::pthread_mutex_unlock(&mutex_);
    return exchanged;
}

Uint32 Futex::FetchAdd(Uint32 value) noexcept {
    (void)::pthread_mutex_lock(&mutex_);
    const Uint32 oldValue = word_;
    word_ = static_cast<Uint32>(oldValue + value);
    (void)::pthread_mutex_unlock(&mutex_);
    return oldValue;
}

Error Futex::Wait(Uint32 expected) noexcept {
    (void)::pthread_mutex_lock(&mutex_);
    if (word_ != expected) {
        (void)::pthread_mutex_unlock(&mutex_);
        return Error::WouldBlock;
    }
    while (word_ == expected) {
        const int result = ::pthread_cond_wait(&condition_, &mutex_);
        if (result != 0) {
            (void)::pthread_mutex_unlock(&mutex_);
            return MapErrnoCommon(result);
        }
    }
    (void)::pthread_mutex_unlock(&mutex_);
    return Error::None;
}

Error Futex::WaitFor(Uint32 expected, Uint64 timeoutNanoseconds) noexcept {
    (void)::pthread_mutex_lock(&mutex_);
    if (word_ != expected) {
        (void)::pthread_mutex_unlock(&mutex_);
        return Error::WouldBlock;
    }
    if (timeoutNanoseconds == 0) {
        (void)::pthread_mutex_unlock(&mutex_);
        return Error::TimedOut;
    }
    struct timespec now {};
    if (::clock_gettime(CLOCK_REALTIME, &now) != 0) {
        const Error error = MapErrnoCommon(::ftl::sys::Errno());
        (void)::pthread_mutex_unlock(&mutex_);
        return error;
    }
    const Uint64 addSeconds = timeoutNanoseconds / 1000000000ull;
    const Uint64 addNanoseconds = timeoutNanoseconds % 1000000000ull;
    const Uint64 totalNanoseconds =
        static_cast<Uint64>(now.tv_nsec) + addNanoseconds;
    const Uint64 carry = totalNanoseconds / 1000000000ull;
    struct timespec deadline {};
    const Int64 maxSeconds = ::ftl::NumericLimits<Int64>::Max();
    if (static_cast<Uint64>(now.tv_sec) >
            static_cast<Uint64>(maxSeconds) - addSeconds - carry) {
        deadline.tv_sec = static_cast<time_t>(maxSeconds);
        deadline.tv_nsec = 999999999L;
    } else {
        deadline.tv_sec = static_cast<time_t>(
            static_cast<Uint64>(now.tv_sec) + addSeconds + carry);
        deadline.tv_nsec =
            static_cast<long>(totalNanoseconds % 1000000000ull);
    }
    while (word_ == expected) {
        const int result =
            ::pthread_cond_timedwait(&condition_, &mutex_, &deadline);
        if (result == ::ftl::sys::ETIMEDOUT) {
            (void)::pthread_mutex_unlock(&mutex_);
            return Error::TimedOut;
        }
        if (result != 0) {
            (void)::pthread_mutex_unlock(&mutex_);
            return MapErrnoCommon(result);
        }
    }
    (void)::pthread_mutex_unlock(&mutex_);
    return Error::None;
}

Uint32 Futex::WakeOne() noexcept {
    (void)::pthread_mutex_lock(&mutex_);
    (void)::pthread_cond_signal(&condition_);
    (void)::pthread_mutex_unlock(&mutex_);
    return static_cast<Uint32>(1);
}

Uint32 Futex::WakeAll() noexcept {
    (void)::pthread_mutex_lock(&mutex_);
    (void)::pthread_cond_broadcast(&condition_);
    (void)::pthread_mutex_unlock(&mutex_);
    return static_cast<Uint32>(0xFFFFFFFFu);
}

#else

Futex::Futex() noexcept : word_(0) {}
Futex::~Futex() noexcept = default;

Futex::Futex(Futex&& other) noexcept
    : word_(other.word_.exchange(0, ::ftl::MemoryOrder::AcqRel)) {}

Futex& Futex::operator=(Futex&& other) noexcept {
    if (this != &other) {
        word_.store(other.word_.exchange(0, ::ftl::MemoryOrder::AcqRel),
                    ::ftl::MemoryOrder::Relaxed);
    }
    return *this;
}

Uint32 Futex::Value() const noexcept {
    return word_.load(::ftl::MemoryOrder::Acquire);
}

void Futex::SetValue(Uint32 value) noexcept {
    word_.store(value, ::ftl::MemoryOrder::Release);
}

Uint32 Futex::Exchange(Uint32 value) noexcept {
    return word_.exchange(value, ::ftl::MemoryOrder::AcqRel);
}

bool Futex::CompareExchange(Uint32& expected, Uint32 desired) noexcept {
    return word_.compare_exchange_strong(expected, desired,
                                         ::ftl::MemoryOrder::AcqRel,
                                         ::ftl::MemoryOrder::Acquire);
}

Uint32 Futex::FetchAdd(Uint32 value) noexcept {
    return word_.fetch_add(value, ::ftl::MemoryOrder::AcqRel);
}

Error Futex::Wait(Uint32 expected) noexcept {
#if FTL_NT_LINUX
    const long raw = linux_sys::RawFutex(
        reinterpret_cast<Uint32*>(&word_), linux_sys::FutexWaitPrivateOp,
        expected, nullptr, nullptr, 0);
    if (raw == 0) {
        return Error::None;
    }
    if (raw == -static_cast<long>(::ftl::sys::EAGAIN)) {
        return Error::WouldBlock;
    }
    return linux_sys::MapErrno(linux_sys::SyscallErrno(raw));
#elif FTL_NT_WIN32
    return win32::WaitOnAddressValue(
        reinterpret_cast<const Uint32*>(&word_), expected, 0, true);
#else
    while (word_.load(::ftl::MemoryOrder::Acquire) == expected) {
        Yield();
    }
    return Error::None;
#endif
}

Error Futex::WaitFor(Uint32 expected, Uint64 timeoutNanoseconds) noexcept {
#if FTL_NT_LINUX
    if (word_.load(::ftl::MemoryOrder::Acquire) != expected) {
        return Error::WouldBlock;
    }
    Timespec timeout;
    const Uint64 seconds = timeoutNanoseconds / 1000000000ull;
    if (seconds > static_cast<Uint64>(::ftl::NumericLimits<Int64>::Max())) {
        return Error::InvalidArgument;
    }
    timeout.seconds = static_cast<Int64>(seconds);
    timeout.nanoseconds =
        static_cast<Int64>(timeoutNanoseconds % 1000000000ull);
    const long raw = linux_sys::RawFutex(
        reinterpret_cast<Uint32*>(&word_), linux_sys::FutexWaitPrivateOp,
        expected, &timeout, nullptr, 0);
    if (raw == 0) {
        return Error::None;
    }
    if (raw == -static_cast<long>(::ftl::sys::EAGAIN)) {
        return Error::WouldBlock;
    }
    if (raw == -static_cast<long>(::ftl::sys::ETIMEDOUT)) {
        return Error::TimedOut;
    }
    return linux_sys::MapErrno(linux_sys::SyscallErrno(raw));
#elif FTL_NT_WIN32
    if (word_.load(::ftl::MemoryOrder::Acquire) != expected) {
        return Error::WouldBlock;
    }
    return win32::WaitOnAddressValue(
        reinterpret_cast<const Uint32*>(&word_), expected, timeoutNanoseconds,
        false);
#else
    (void)timeoutNanoseconds;
    if (word_.load(::ftl::MemoryOrder::Acquire) != expected) {
        return Error::WouldBlock;
    }
    return Error::NotSupported;
#endif
}

Uint32 Futex::WakeOne() noexcept {
#if FTL_NT_LINUX
    const long raw = linux_sys::RawFutex(
        reinterpret_cast<Uint32*>(&word_), linux_sys::FutexWakePrivateOp, 1,
        nullptr, nullptr, 0);
    return raw > 0 ? static_cast<Uint32>(raw) : static_cast<Uint32>(0);
#elif FTL_NT_WIN32
    win32::WakeOneAddress(reinterpret_cast<const Uint32*>(&word_));
    return static_cast<Uint32>(1);
#else
    return static_cast<Uint32>(0);
#endif
}

Uint32 Futex::WakeAll() noexcept {
#if FTL_NT_LINUX
    const long raw = linux_sys::RawFutex(
        reinterpret_cast<Uint32*>(&word_), linux_sys::FutexWakePrivateOp,
        0x7FFFFFFFu, nullptr, nullptr, 0);
    return raw > 0 ? static_cast<Uint32>(raw) : static_cast<Uint32>(0);
#elif FTL_NT_WIN32
    win32::WakeAllAddress(reinterpret_cast<const Uint32*>(&word_));
    return static_cast<Uint32>(0xFFFFFFFFu);
#else
    return static_cast<Uint32>(0);
#endif
}

#endif // FTL_NT_POSIX

// ---------------------------------------------------------------------------
// Mutex class / Класс Mutex
// ---------------------------------------------------------------------------
#if FTL_NT_POSIX

Mutex::Mutex() noexcept {
    (void)::pthread_mutex_init(&mutex_, nullptr);
}

Mutex::~Mutex() noexcept {
    (void)::pthread_mutex_destroy(&mutex_);
}

Mutex::Mutex(Mutex&& other) noexcept {
    (void)::pthread_mutex_init(&mutex_, nullptr);
    (void)other;
}

Mutex& Mutex::operator=(Mutex&& other) noexcept {
    if (this != &other) {
        (void)::pthread_mutex_destroy(&mutex_);
        (void)::pthread_mutex_init(&mutex_, nullptr);
    }
    return *this;
}

void Mutex::lock() noexcept {
    (void)::pthread_mutex_lock(&mutex_);
}

bool Mutex::try_lock() noexcept {
    return ::pthread_mutex_trylock(&mutex_) == 0;
}

void Mutex::unlock() noexcept {
    (void)::pthread_mutex_unlock(&mutex_);
}

#else

Mutex::Mutex() noexcept : state_(0) {}
Mutex::~Mutex() noexcept = default;

Mutex::Mutex(Mutex&& other) noexcept
    : state_(other.state_.exchange(0, ::ftl::MemoryOrder::AcqRel)) {}

Mutex& Mutex::operator=(Mutex&& other) noexcept {
    if (this != &other) {
        state_.store(other.state_.exchange(0, ::ftl::MemoryOrder::AcqRel),
                     ::ftl::MemoryOrder::Relaxed);
    }
    return *this;
}

bool Mutex::try_lock() noexcept {
    Uint32 expected = 0;
    return state_.compare_exchange_strong(expected, 1,
                                          ::ftl::MemoryOrder::Acquire,
                                          ::ftl::MemoryOrder::Relaxed);
}

void Mutex::lock() noexcept {
    Uint32 expected = 0;
    if (state_.compare_exchange_strong(expected, 1,
                                       ::ftl::MemoryOrder::Acquire,
                                       ::ftl::MemoryOrder::Relaxed)) {
        return;
    }
    LockSlow();
}

void Mutex::LockSlow() noexcept {
    for (;;) {
        if (state_.exchange(2, ::ftl::MemoryOrder::Acquire) == 0) {
            return;
        }
#if FTL_NT_LINUX
        (void)linux_sys::RawFutex(reinterpret_cast<Uint32*>(&state_),
                                  linux_sys::FutexWaitPrivateOp, 2, nullptr,
                                  nullptr, 0);
#elif FTL_NT_WIN32
        (void)win32::WaitOnAddressValue(reinterpret_cast<const Uint32*>(&state_),
                                        2, 0, true);
#else
        Yield();
        CpuRelax();
#endif
    }
}

void Mutex::unlock() noexcept {
    if (state_.exchange(0, ::ftl::MemoryOrder::Release) == 2) {
#if FTL_NT_LINUX
        (void)linux_sys::RawFutex(reinterpret_cast<Uint32*>(&state_),
                                  linux_sys::FutexWakePrivateOp, 1, nullptr,
                                  nullptr, 0);
#elif FTL_NT_WIN32
        win32::WakeOneAddress(reinterpret_cast<const Uint32*>(&state_));
#else
        Yield();
#endif
    }
}

#endif // FTL_NT_POSIX

// ---------------------------------------------------------------------------
// ConditionVariable / Условная переменная
// ---------------------------------------------------------------------------

ConditionVariable::ConditionVariable() noexcept = default;
ConditionVariable::~ConditionVariable() noexcept = default;

ConditionVariable::ConditionVariable(ConditionVariable&& other) noexcept
    : sequence_(static_cast<Futex&&>(other.sequence_)) {}

ConditionVariable& ConditionVariable::operator=(ConditionVariable&& other) noexcept {
    if (this != &other) {
        sequence_ = static_cast<Futex&&>(other.sequence_);
    }
    return *this;
}

void ConditionVariable::NotifyOne() noexcept {
    (void)sequence_.FetchAdd(1);
    (void)sequence_.WakeOne();
}

void ConditionVariable::NotifyAll() noexcept {
    (void)sequence_.FetchAdd(1);
    (void)sequence_.WakeAll();
}

void ConditionVariable::Wait(Mutex& mutex) noexcept {
    const Uint32 sequence = sequence_.Value();
    mutex.unlock();
    (void)sequence_.Wait(sequence);
    mutex.lock();
}

Error ConditionVariable::WaitFor(Mutex& mutex, Uint64 timeoutNanoseconds) noexcept {
    if (timeoutNanoseconds == 0) {
        return Error::TimedOut;
    }
    Result<Uint64> now = ClockGettimeNanoseconds(ClockId::Monotonic);
    if (now.HasError()) {
        return now.error;
    }
    const Uint64 maximum = ::ftl::NumericLimits<Uint64>::Max();
    const Uint64 deadline =
        now.value > maximum - timeoutNanoseconds ? maximum
                                                 : now.value + timeoutNanoseconds;
    const Uint32 sequence = sequence_.Value();
    mutex.unlock();
    Error result = Error::None;
    for (;;) {
        Result<Uint64> current = ClockGettimeNanoseconds(ClockId::Monotonic);
        if (current.HasError()) {
            result = current.error;
            break;
        }
        if (current.value >= deadline) {
            result = Error::TimedOut;
            break;
        }
        const Uint64 remaining = deadline - current.value;
        const Error waitError = sequence_.WaitFor(sequence, remaining);
        if (waitError == Error::TimedOut) {
            result = Error::TimedOut;
            break;
        }
        if (waitError != Error::None && waitError != Error::WouldBlock &&
            waitError != Error::Interrupted) {
            result = waitError;
            break;
        }
        if (sequence_.Value() != sequence) {
            result = Error::None;
            break;
        }
    }
    mutex.lock();
    return result;
}

// ---------------------------------------------------------------------------
// NativeAllocator / Нативный аллокатор
// ---------------------------------------------------------------------------

namespace {

struct alignas(16) SmallBlockHeader {
    Uint32 magic;
    Uint16 classIndex;
    Uint16 flags;
    void* slab;
};
static_assert(sizeof(SmallBlockHeader) == 16, "SmallBlockHeader must be 16 bytes");
static_assert(alignof(SmallBlockHeader) == 16, "SmallBlockHeader must be 16-byte aligned");

constexpr Uint32 kNtSlabMagic = 0x534C4142u;
constexpr Uint32 kNtSmallLiveMagic = 0x534D4C56u;
constexpr Uint32 kNtSmallFreedMagic = 0x534D4652u;
constexpr Uint32 kNtLargeLiveMagic = 0x4C524754u;
constexpr Uint32 kNtLargeFreedMagic = 0x4C524746u;
constexpr Size kNtSlabSize = 64 * 1024;
constexpr Uint8 kNtSmallHeaderBytes = 16;
static_assert(sizeof(SmallBlockHeader) == kNtSmallHeaderBytes,
              "Small header byte count mismatch");

constexpr Size kNtClassUsable[NativeAllocator::kSizeClassCount] = {
    16, 32, 48, 64, 96, 128, 192, 256,
    384, 512, 768, 1024, 1536, 2048, 3072, 4096};

bool NormalizeAlignment(Size alignment, Size* outAlignment) noexcept {
    if (outAlignment == nullptr) {
        return false;
    }
    if (alignment == 0 || alignment < NativeAllocator::kDefaultAlignment) {
        *outAlignment = NativeAllocator::kDefaultAlignment;
        return true;
    }
    if ((alignment & (alignment - 1)) != 0 ||
        alignment > (SizeMax >> 1)) {
        return false;
    }
    *outAlignment = alignment;
    return true;
}

Size HashPointer(UintPtr address) noexcept {
    Uint64 mixed = static_cast<Uint64>(address);
    mixed >>= 4;
    mixed ^= mixed >> 12;
    mixed *= 0x9E3779B97F4A7C15ull;
    mixed ^= mixed >> 29;
    return static_cast<Size>(mixed);
}

} // namespace

struct alignas(64) NativeAllocator::SlabHeader {
    Uint32 magic;
    Uint16 classIndex;
    Uint16 flags;
    Uint32 blockSize;
    Uint32 blockCount;
    Uint32 liveCount;
    Uint32 reserved;
    SlabHeader* next;
    Uint64 reserved0;
    Uint64 reserved1;
    Uint64 reserved2;
    Uint64 reserved3;
};
struct alignas(16) NativeAllocator::LargeHeader {
    Uint32 magic;
    Uint16 classIndex;
    Uint16 flags;
    void* mappingBase;
    Size mappingLength;
    Size usableSize;
    LargeHeader* prev;
    LargeHeader* next;
    Uint64 reservedZero;
    Uint64 requestedSize;
};
Uint32 NativeAllocator::ClassifySize(Size bytes) noexcept {
    const Size effective = bytes == 0 ? static_cast<Size>(1) : bytes;
    for (Uint32 classIndex = 0; classIndex < kSizeClassCount; ++classIndex) {
        if (effective <=
            kNtClassUsable[static_cast<Size>(classIndex)]) {
            return classIndex;
        }
    }
    return kLargeClass;
}

Size NativeAllocator::UsableSizeForClass(Uint32 classIndex) noexcept {
    if (classIndex >= kSizeClassCount) {
        return 0;
    }
    return kNtClassUsable[static_cast<Size>(classIndex)];
}

NativeAllocator::NativeAllocator() noexcept {
    static_assert(sizeof(SlabHeader) == 64, "SlabHeader layout changed");
    static_assert(alignof(SlabHeader) == 64, "SlabHeader alignment changed");
    static_assert(sizeof(LargeHeader) == 64, "LargeHeader layout changed");
    static_assert(alignof(LargeHeader) == 16, "LargeHeader alignment changed");
    for (Size i = 0; i < kFreedLargeSlots; ++i) {
        freedLargeSlots_[i].store(0, ::ftl::MemoryOrder::Relaxed);
    }
}

NativeAllocator::~NativeAllocator() noexcept {
    ReleaseSlabs();
    ReleaseLargeList();
}

NativeAllocator::NativeAllocator(NativeAllocator&& other) noexcept {
    for (Size i = 0; i < kFreedLargeSlots; ++i) {
        freedLargeSlots_[i].store(0, ::ftl::MemoryOrder::Relaxed);
    }
    largeLock_ = static_cast<Mutex&&>(other.largeLock_);
    for (Uint32 classIndex = 0; classIndex < kSizeClassCount; ++classIndex) {
        classLocks_[classIndex] =
            static_cast<Mutex&&>(other.classLocks_[classIndex]);
        slabs_[classIndex] = other.slabs_[classIndex];
        freeLists_[classIndex] = other.freeLists_[classIndex];
        other.slabs_[classIndex] = nullptr;
        other.freeLists_[classIndex] = nullptr;
    }
    largeHead_ = other.largeHead_;
    other.largeHead_ = nullptr;
    for (Size i = 0; i < kFreedLargeSlots; ++i) {
        const UintPtr value =
            other.freedLargeSlots_[i].exchange(0, ::ftl::MemoryOrder::Relaxed);
        freedLargeSlots_[i].store(value, ::ftl::MemoryOrder::Relaxed);
    }
    auto transfer = [](Atomic<Uint64>& destination,
                       Atomic<Uint64>& source) noexcept {
        destination.store(source.exchange(0, ::ftl::MemoryOrder::Relaxed),
                          ::ftl::MemoryOrder::Relaxed);
    };
    transfer(counters_.allocations, other.counters_.allocations);
    transfer(counters_.deallocations, other.counters_.deallocations);
    transfer(counters_.failedAllocations, other.counters_.failedAllocations);
    transfer(counters_.doubleFrees, other.counters_.doubleFrees);
    transfer(counters_.liveSmallBlocks, other.counters_.liveSmallBlocks);
    transfer(counters_.liveLargeBlocks, other.counters_.liveLargeBlocks);
    transfer(counters_.liveSmallBytes, other.counters_.liveSmallBytes);
    transfer(counters_.liveLargeBytes, other.counters_.liveLargeBytes);
    transfer(counters_.slabCount, other.counters_.slabCount);
    transfer(counters_.mappedBytes, other.counters_.mappedBytes);
    transfer(counters_.freeSmallBlocks, other.counters_.freeSmallBlocks);
}

NativeAllocator& NativeAllocator::operator=(NativeAllocator&& other) noexcept {
    if (this == &other) {
        return *this;
    }
    ReleaseSlabs();
    ReleaseLargeList();
    largeLock_ = static_cast<Mutex&&>(other.largeLock_);
    for (Uint32 classIndex = 0; classIndex < kSizeClassCount; ++classIndex) {
        classLocks_[classIndex] =
            static_cast<Mutex&&>(other.classLocks_[classIndex]);
        slabs_[classIndex] = other.slabs_[classIndex];
        freeLists_[classIndex] = other.freeLists_[classIndex];
        other.slabs_[classIndex] = nullptr;
        other.freeLists_[classIndex] = nullptr;
    }
    largeHead_ = other.largeHead_;
    other.largeHead_ = nullptr;
    for (Size i = 0; i < kFreedLargeSlots; ++i) {
        const UintPtr value =
            other.freedLargeSlots_[i].exchange(0, ::ftl::MemoryOrder::Relaxed);
        freedLargeSlots_[i].store(value, ::ftl::MemoryOrder::Relaxed);
    }
    auto transfer = [](Atomic<Uint64>& destination,
                       Atomic<Uint64>& source) noexcept {
        destination.store(source.exchange(0, ::ftl::MemoryOrder::Relaxed),
                          ::ftl::MemoryOrder::Relaxed);
    };
    transfer(counters_.allocations, other.counters_.allocations);
    transfer(counters_.deallocations, other.counters_.deallocations);
    transfer(counters_.failedAllocations, other.counters_.failedAllocations);
    transfer(counters_.doubleFrees, other.counters_.doubleFrees);
    transfer(counters_.liveSmallBlocks, other.counters_.liveSmallBlocks);
    transfer(counters_.liveLargeBlocks, other.counters_.liveLargeBlocks);
    transfer(counters_.liveSmallBytes, other.counters_.liveSmallBytes);
    transfer(counters_.liveLargeBytes, other.counters_.liveLargeBytes);
    transfer(counters_.slabCount, other.counters_.slabCount);
    transfer(counters_.mappedBytes, other.counters_.mappedBytes);
    transfer(counters_.freeSmallBlocks, other.counters_.freeSmallBlocks);
    return *this;
}

void NativeAllocator::ReleaseSlabs() noexcept {
    for (Uint32 classIndex = 0; classIndex < kSizeClassCount; ++classIndex) {
        LockGuard guard(classLocks_[classIndex]);
        SlabHeader* slab = slabs_[classIndex];
        slabs_[classIndex] = nullptr;
        freeLists_[classIndex] = nullptr;
        while (slab != nullptr) {
            SlabHeader* const next = slab->next;
            (void)ftl::nt::ReleasePages(static_cast<void*>(slab), kNtSlabSize);
            slab = next;
        }
    }
}

void NativeAllocator::ReleaseLargeList() noexcept {
    LockGuard guard(largeLock_);
    LargeHeader* header = largeHead_;
    largeHead_ = nullptr;
    while (header != nullptr) {
        LargeHeader* const next = header->next;
        void* const base = header->mappingBase;
        const Size length = header->mappingLength;
        header->magic = kNtLargeFreedMagic;
        header->prev = nullptr;
        header->next = nullptr;
        (void)ftl::nt::ReleasePages(base, length);
        header = next;
    }
}

NativeAllocator::SlabHeader* NativeAllocator::CreateSlab(Uint32 classIndex) noexcept {
    // Serialize raw mmap against large unmapping so recycled virtual addresses
    // have a happens-before edge for tools (TSan) and for the quarantine scan.
    LockGuard largeGuard(largeLock_);
    Result<void*> mapped =
        ftl::nt::MapAnonymous(kNtSlabSize, MemoryProtection::ReadWrite);
    if (mapped.HasError()) {
        return nullptr;
    }
    void* const base = mapped.value;
    const Size usable = kNtClassUsable[static_cast<Size>(classIndex)];
    const Size blockSize = usable + sizeof(SmallBlockHeader);
    SlabHeader* const slab = reinterpret_cast<SlabHeader*>(base);
    slab->magic = kNtSlabMagic;
    slab->classIndex = static_cast<Uint16>(classIndex);
    slab->flags = 0;
    slab->blockSize = static_cast<Uint32>(blockSize);
    slab->blockCount = static_cast<Uint32>(
        (kNtSlabSize - sizeof(SlabHeader)) / blockSize);
    slab->liveCount = 0;
    slab->reserved = 0;
    slab->next = slabs_[classIndex];
    slab->reserved0 = 0;
    slab->reserved1 = 0;
    slab->reserved2 = 0;
    slab->reserved3 = 0;
    slabs_[classIndex] = slab;

    const UintPtr slabStart = reinterpret_cast<UintPtr>(base);
    const UintPtr slabEnd = slabStart + kNtSlabSize;
    for (Size i = 0; i < kFreedLargeSlots; ++i) {
        const UintPtr value =
            freedLargeSlots_[i].load(::ftl::MemoryOrder::Relaxed);
        if (value >= slabStart && value < slabEnd) {
            freedLargeSlots_[i].store(0, ::ftl::MemoryOrder::Release);
        }
    }

    Uint8* const blocksBase =
        static_cast<Uint8*>(base) + sizeof(SlabHeader);
    void* head = nullptr;
    const Size blockCount = static_cast<Size>(slab->blockCount);
    for (Size i = 0; i < blockCount; ++i) {
        Uint8* const block = blocksBase + i * blockSize;
        SmallBlockHeader* const header =
            reinterpret_cast<SmallBlockHeader*>(block);
        header->magic = kNtSmallFreedMagic;
        header->classIndex = static_cast<Uint16>(classIndex);
        header->flags = 0;
        header->slab = static_cast<void*>(slab);
        void* const next = head;
        CopyBytes(block + sizeof(SmallBlockHeader), &next, sizeof(next));
        head = block;
    }
    freeLists_[classIndex] = head;
    counters_.slabCount.fetch_add(1, ::ftl::MemoryOrder::Relaxed);
    counters_.mappedBytes.fetch_add(kNtSlabSize, ::ftl::MemoryOrder::Relaxed);
    counters_.freeSmallBlocks.fetch_add(blockCount, ::ftl::MemoryOrder::Relaxed);
    return slab;
}

void* NativeAllocator::AllocateSmall(Uint32 classIndex) noexcept {
    if (classIndex >= kSizeClassCount) {
        return nullptr;
    }
    LockGuard guard(classLocks_[classIndex]);
    void* block = freeLists_[classIndex];
    if (block == nullptr) {
        if (CreateSlab(classIndex) == nullptr) {
            counters_.failedAllocations.fetch_add(1, ::ftl::MemoryOrder::Relaxed);
            return nullptr;
        }
        block = freeLists_[classIndex];
        if (block == nullptr) {
            counters_.failedAllocations.fetch_add(1, ::ftl::MemoryOrder::Relaxed);
            return nullptr;
        }
    }
    void* next = nullptr;
    CopyBytes(&next, static_cast<Uint8*>(block) + sizeof(SmallBlockHeader),
              sizeof(next));
    freeLists_[classIndex] = next;
    SmallBlockHeader* const header =
        reinterpret_cast<SmallBlockHeader*>(block);
    header->magic = kNtSmallLiveMagic;
    SlabHeader* const slab = reinterpret_cast<SlabHeader*>(header->slab);
    if (slab != nullptr) {
        ++slab->liveCount;
    }
    counters_.allocations.fetch_add(1, ::ftl::MemoryOrder::Relaxed);
    counters_.liveSmallBlocks.fetch_add(1, ::ftl::MemoryOrder::Relaxed);
    counters_.liveSmallBytes.fetch_add(
        static_cast<Uint64>(kNtClassUsable[static_cast<Size>(classIndex)]),
        ::ftl::MemoryOrder::Relaxed);
    counters_.freeSmallBlocks.fetch_sub(1, ::ftl::MemoryOrder::Relaxed);
    return static_cast<void*>(static_cast<Uint8*>(block) +
                              sizeof(SmallBlockHeader));
}

void* NativeAllocator::AllocateLarge(Size bytes, Size alignment) noexcept {
    auto fail = [this]() noexcept -> void* {
        counters_.failedAllocations.fetch_add(1, ::ftl::MemoryOrder::Relaxed);
        return nullptr;
    };
    const Size effectiveBytes =
        bytes == 0 ? static_cast<Size>(1) : bytes;
    const Size headerSize = sizeof(LargeHeader);
    if (alignment > SizeMax - headerSize) {
        return fail();
    }
    const Size overhead = headerSize + alignment;
    if (effectiveBytes > SizeMax - overhead) {
        return fail();
    }
    const Size needed = effectiveBytes + overhead;
    Size mappingLength = 0;
    const Error roundError = RoundUpBytes(needed, PageSize(), &mappingLength);
    if (roundError != Error::None) {
        return fail();
    }
    LockGuard largeGuard(largeLock_);
    Result<void*> mapped =
        ftl::nt::MapAnonymous(mappingLength, MemoryProtection::ReadWrite);
    if (mapped.HasError()) {
        return fail();
    }
    void* const base = mapped.value;
    const UintPtr baseAddress = reinterpret_cast<UintPtr>(base);
    const UintPtr maximumAddress = ::ftl::NumericLimits<UintPtr>::Max();
    if (baseAddress > maximumAddress - static_cast<UintPtr>(headerSize)) {
        (void)ftl::nt::ReleasePages(base, mappingLength);
        return fail();
    }
    const UintPtr start =
        baseAddress + static_cast<UintPtr>(sizeof(LargeHeader));
    const UintPtr alignValue = static_cast<UintPtr>(alignment);
    if (alignValue == 0 || (alignValue & (alignValue - 1)) != 0 ||
        start > maximumAddress - (alignValue - 1)) {
        (void)ftl::nt::ReleasePages(base, mappingLength);
        return fail();
    }
    const UintPtr userAddress =
        (start + (alignValue - 1)) & ~(alignValue - 1);
    if (userAddress < baseAddress) {
        (void)ftl::nt::ReleasePages(base, mappingLength);
        return fail();
    }
    const UintPtr offset = userAddress - baseAddress;
    if (offset > static_cast<UintPtr>(mappingLength) ||
        effectiveBytes >
            mappingLength - static_cast<Size>(offset)) {
        (void)ftl::nt::ReleasePages(base, mappingLength);
        return fail();
    }
    LargeHeader* const header =
        reinterpret_cast<LargeHeader*>(userAddress - sizeof(LargeHeader));
    header->magic = kNtLargeLiveMagic;
    header->classIndex = static_cast<Uint16>(kLargeClass);
    header->flags = 0;
    header->mappingBase = base;
    header->mappingLength = mappingLength;
    header->usableSize = mappingLength - static_cast<Size>(offset);
    header->prev = nullptr;
    header->next = nullptr;
    header->reservedZero = 0;
    header->requestedSize = static_cast<Uint64>(bytes);

    const Size slot =
        HashPointer(userAddress) & (kFreedLargeSlots - 1);
    freedLargeSlots_[slot].store(0, ::ftl::MemoryOrder::Release);

    header->next = largeHead_;
    if (largeHead_ != nullptr) {
        largeHead_->prev = header;
    }
    largeHead_ = header;
    counters_.allocations.fetch_add(1, ::ftl::MemoryOrder::Relaxed);
    counters_.liveLargeBlocks.fetch_add(1, ::ftl::MemoryOrder::Relaxed);
    counters_.liveLargeBytes.fetch_add(
        static_cast<Uint64>(bytes), ::ftl::MemoryOrder::Relaxed);
    counters_.mappedBytes.fetch_add(
        static_cast<Uint64>(mappingLength), ::ftl::MemoryOrder::Relaxed);
    return reinterpret_cast<void*>(userAddress);
}

void* NativeAllocator::Allocate(Size bytes, Size alignment) noexcept {
    Size normalized = 0;
    if (!NormalizeAlignment(alignment, &normalized)) {
        counters_.failedAllocations.fetch_add(1, ::ftl::MemoryOrder::Relaxed);
        return nullptr;
    }
    if (normalized <= kDefaultAlignment) {
        const Uint32 classIndex = ClassifySize(bytes);
        if (classIndex < kSizeClassCount) {
            return AllocateSmall(classIndex);
        }
    }
    return AllocateLarge(bytes, normalized);
}

void* NativeAllocator::AllocateZeroed(Size bytes, Size alignment) noexcept {
    void* pointer = Allocate(bytes, alignment);
    if (pointer != nullptr && bytes > 0) {
        ZeroBytes(pointer, bytes);
    }
    return pointer;
}

void NativeAllocator::Deallocate(void* pointer) noexcept {
    if (pointer == nullptr) {
        return;
    }
    const UintPtr address = reinterpret_cast<UintPtr>(pointer);
    const Size slot = HashPointer(address) & (kFreedLargeSlots - 1);
    if (freedLargeSlots_[slot].load(::ftl::MemoryOrder::Acquire) == address) {
        counters_.doubleFrees.fetch_add(1, ::ftl::MemoryOrder::Relaxed);
        return;
    }
    Uint8* const bytes = static_cast<Uint8*>(pointer);
    Uint32 headMagic = 0;
    CopyBytes(&headMagic, bytes - sizeof(SmallBlockHeader), sizeof(headMagic));
    if (headMagic == kNtSmallLiveMagic ||
        headMagic == kNtSmallFreedMagic) {
        SmallBlockHeader* const header = reinterpret_cast<SmallBlockHeader*>(
            bytes - sizeof(SmallBlockHeader));
        if (headMagic != kNtSmallLiveMagic ||
            header->classIndex >= kSizeClassCount) {
            counters_.doubleFrees.fetch_add(1, ::ftl::MemoryOrder::Relaxed);
            return;
        }
        SlabHeader* const slab = reinterpret_cast<SlabHeader*>(header->slab);
        if (slab == nullptr || slab->magic != kNtSlabMagic ||
            slab->classIndex != header->classIndex) {
            counters_.doubleFrees.fetch_add(1, ::ftl::MemoryOrder::Relaxed);
            return;
        }
        const Uint32 classIndex = static_cast<Uint32>(header->classIndex);
        LockGuard guard(classLocks_[classIndex]);
        header->magic = kNtSmallFreedMagic;
        void* const oldHead = freeLists_[classIndex];
        CopyBytes(bytes, &oldHead, sizeof(oldHead));
        freeLists_[classIndex] = static_cast<void*>(
            bytes - sizeof(SmallBlockHeader));
        if (slab->liveCount > 0) {
            --slab->liveCount;
        }
        counters_.deallocations.fetch_add(1, ::ftl::MemoryOrder::Relaxed);
        counters_.liveSmallBlocks.fetch_sub(1, ::ftl::MemoryOrder::Relaxed);
        counters_.liveSmallBytes.fetch_sub(
            static_cast<Uint64>(kNtClassUsable[classIndex]),
            ::ftl::MemoryOrder::Relaxed);
        counters_.freeSmallBlocks.fetch_add(1, ::ftl::MemoryOrder::Relaxed);
        return;
    }

    LargeHeader* const header = reinterpret_cast<LargeHeader*>(
        bytes - sizeof(LargeHeader));
    LockGuard largeGuard(largeLock_);
    if (header->magic != kNtLargeLiveMagic ||
        header->classIndex != kLargeClass) {
        counters_.doubleFrees.fetch_add(1, ::ftl::MemoryOrder::Relaxed);
        return;
    }
    void* const mappingBase = header->mappingBase;
    const Size mappingLength = header->mappingLength;
    const Uint64 requestedBytes = header->requestedSize;
    bool linked = false;
    if (header->prev != nullptr) {
        linked = header->prev->next == header;
    } else {
        linked = largeHead_ == header;
    }
    if (!linked) {
        counters_.doubleFrees.fetch_add(1, ::ftl::MemoryOrder::Relaxed);
        return;
    }
    if (header->prev != nullptr) {
        header->prev->next = header->next;
    } else {
        largeHead_ = header->next;
    }
    if (header->next != nullptr) {
        header->next->prev = header->prev;
    }
    header->magic = kNtLargeFreedMagic;
    header->prev = nullptr;
    header->next = nullptr;
    freedLargeSlots_[slot].store(address, ::ftl::MemoryOrder::Release);
    (void)ftl::nt::ReleasePages(mappingBase, mappingLength);
    counters_.deallocations.fetch_add(1, ::ftl::MemoryOrder::Relaxed);
    counters_.liveLargeBlocks.fetch_sub(1, ::ftl::MemoryOrder::Relaxed);
    counters_.liveLargeBytes.fetch_sub(requestedBytes,
                                       ::ftl::MemoryOrder::Relaxed);
    counters_.mappedBytes.fetch_sub(static_cast<Uint64>(mappingLength),
                                    ::ftl::MemoryOrder::Relaxed);
}

void* NativeAllocator::Reallocate(void* pointer, Size newBytes,
                                  Size alignment) noexcept {
    Size normalized = 0;
    if (!NormalizeAlignment(alignment, &normalized)) {
        counters_.failedAllocations.fetch_add(1, ::ftl::MemoryOrder::Relaxed);
        return nullptr;
    }
    if (pointer == nullptr) {
        return Allocate(newBytes, normalized);
    }
    if (newBytes == 0) {
        Deallocate(pointer);
        return nullptr;
    }
    const UintPtr address = reinterpret_cast<UintPtr>(pointer);
    const Size slot = HashPointer(address) & (kFreedLargeSlots - 1);
    if (freedLargeSlots_[slot].load(::ftl::MemoryOrder::Acquire) == address) {
        counters_.doubleFrees.fetch_add(1, ::ftl::MemoryOrder::Relaxed);
        return nullptr;
    }
    Uint8* const bytes = static_cast<Uint8*>(pointer);
    Uint32 headMagic = 0;
    CopyBytes(&headMagic, bytes - sizeof(SmallBlockHeader), sizeof(headMagic));
    Size oldUsable = 0;
    if (headMagic == kNtSmallLiveMagic) {
        SmallBlockHeader* const header = reinterpret_cast<SmallBlockHeader*>(
            bytes - sizeof(SmallBlockHeader));
        if (header->classIndex >= kSizeClassCount) {
            counters_.doubleFrees.fetch_add(1, ::ftl::MemoryOrder::Relaxed);
            return nullptr;
        }
        SlabHeader* const slab = reinterpret_cast<SlabHeader*>(header->slab);
        if (slab == nullptr || slab->magic != kNtSlabMagic ||
            slab->classIndex != header->classIndex) {
            counters_.doubleFrees.fetch_add(1, ::ftl::MemoryOrder::Relaxed);
            return nullptr;
        }
        oldUsable = kNtClassUsable[static_cast<Size>(header->classIndex)];
        if (normalized <= kDefaultAlignment && newBytes <= oldUsable) {
            return pointer;
        }
    } else if (headMagic == kNtSmallFreedMagic) {
        counters_.doubleFrees.fetch_add(1, ::ftl::MemoryOrder::Relaxed);
        return nullptr;
    } else {
        LargeHeader* const header = reinterpret_cast<LargeHeader*>(
            bytes - sizeof(LargeHeader));
        if (header->magic != kNtLargeLiveMagic ||
            header->classIndex != kLargeClass) {
            counters_.doubleFrees.fetch_add(1, ::ftl::MemoryOrder::Relaxed);
            return nullptr;
        }
        oldUsable = header->usableSize;
        const UintPtr alignValue = static_cast<UintPtr>(normalized);
        if (newBytes <= oldUsable &&
            (address & (alignValue - 1)) == 0) {
            const Uint64 oldRequested = header->requestedSize;
            const Uint64 newRequested = static_cast<Uint64>(newBytes);
            if (newRequested > oldRequested) {
                counters_.liveLargeBytes.fetch_add(newRequested - oldRequested,
                                                   ::ftl::MemoryOrder::Relaxed);
            } else if (oldRequested > newRequested) {
                counters_.liveLargeBytes.fetch_sub(oldRequested - newRequested,
                                                   ::ftl::MemoryOrder::Relaxed);
            }
            header->requestedSize = newRequested;
            return pointer;
        }
    }
    void* const fresh = Allocate(newBytes, normalized);
    if (fresh == nullptr) {
        return nullptr;
    }
    const Size copyCount = newBytes < oldUsable ? newBytes : oldUsable;
    CopyBytes(fresh, pointer, copyCount);
    Deallocate(pointer);
    return fresh;
}

NativeAllocator::Stats NativeAllocator::GetStats() const noexcept {
    Stats stats;
    stats.allocations =
        counters_.allocations.load(::ftl::MemoryOrder::Relaxed);
    stats.deallocations =
        counters_.deallocations.load(::ftl::MemoryOrder::Relaxed);
    stats.failedAllocations =
        counters_.failedAllocations.load(::ftl::MemoryOrder::Relaxed);
    stats.doubleFrees =
        counters_.doubleFrees.load(::ftl::MemoryOrder::Relaxed);
    stats.liveSmallBlocks =
        counters_.liveSmallBlocks.load(::ftl::MemoryOrder::Relaxed);
    stats.liveLargeBlocks =
        counters_.liveLargeBlocks.load(::ftl::MemoryOrder::Relaxed);
    stats.liveSmallBytes =
        counters_.liveSmallBytes.load(::ftl::MemoryOrder::Relaxed);
    stats.liveLargeBytes =
        counters_.liveLargeBytes.load(::ftl::MemoryOrder::Relaxed);
    stats.slabCount = counters_.slabCount.load(::ftl::MemoryOrder::Relaxed);
    stats.mappedBytes =
        counters_.mappedBytes.load(::ftl::MemoryOrder::Relaxed);
    stats.freeSmallBlocks =
        counters_.freeSmallBlocks.load(::ftl::MemoryOrder::Relaxed);
    return stats;
}

Uint64 NativeAllocator::LiveBytes() const noexcept {
    return counters_.liveSmallBytes.load(::ftl::MemoryOrder::Relaxed) +
           counters_.liveLargeBytes.load(::ftl::MemoryOrder::Relaxed);
}

bool NativeAllocator::IsEmpty() const noexcept {
    return counters_.liveSmallBlocks.load(::ftl::MemoryOrder::Relaxed) == 0 &&
           counters_.liveLargeBlocks.load(::ftl::MemoryOrder::Relaxed) == 0;
}

Uint64 NativeAllocator::PageSize() noexcept {
    return ftl::nt::PageSize();
}

Result<void*> NativeAllocator::ReservePages(Size bytes) noexcept {
    return ftl::nt::ReservePages(bytes);
}

Error NativeAllocator::CommitPages(void* address, Size bytes,
                                   MemoryProtection protection) noexcept {
    return ftl::nt::CommitPages(address, bytes, protection);
}

Error NativeAllocator::DecommitPages(void* address, Size bytes) noexcept {
    return ftl::nt::DecommitPages(address, bytes);
}

Error NativeAllocator::ProtectPages(void* address, Size bytes,
                                    MemoryProtection protection) noexcept {
    return ftl::nt::ProtectPages(address, bytes, protection);
}

Error NativeAllocator::ReleasePages(void* address, Size bytes) noexcept {
    return ftl::nt::ReleasePages(address, bytes);
}

} // namespace nt
} // namespace ftl
