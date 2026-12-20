#if !defined(_WIN32) && !defined(__EMSCRIPTEN__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE 1
#endif

#include "os/virtual_memory.hpp"

#include "sys.hpp"
#include "limits.hpp"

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
#elif !defined(__EMSCRIPTEN__)
#include <sys/mman.h>
#include <unistd.h>
#if !defined(MAP_ANONYMOUS) && defined(MAP_ANON)
#define MAP_ANONYMOUS MAP_ANON
#endif
#endif

namespace ftl {
namespace os {
namespace {

Error ValidateReserveBytes(Uint64 bytes, Uint64 pageSize,
                           Uint64* outRounded) noexcept {
    if (outRounded == nullptr || pageSize == 0) {
        return Error::InvalidArgument;
    }
    if (bytes == 0) {
        return Error::InvalidArgument;
    }
    const Uint64 maxValue = (ftl::NumericLimits<Uint64>::max)();
    if (bytes > maxValue - (pageSize - 1)) {
        return Error::Overflow;
    }
    const Uint64 rounded = ((bytes + (pageSize - 1)) / pageSize) * pageSize;
    if (rounded > static_cast<Uint64>((ftl::NumericLimits<Size>::max)())) {
        return Error::Overflow;
    }
    *outRounded = rounded;
    return Error::None;
}

Error ValidateRange(Uint64 reservedSize, Uint64 offset, Uint64 bytes,
                    Uint64 pageSize, Uint64* outRounded) noexcept {
    if (outRounded == nullptr || pageSize == 0) {
        return Error::InvalidArgument;
    }
    if ((offset % pageSize) != 0) {
        return Error::InvalidArgument;
    }
    if (bytes == 0) {
        return Error::InvalidArgument;
    }
    const Uint64 maxValue = (ftl::NumericLimits<Uint64>::max)();
    if (bytes > maxValue - (pageSize - 1)) {
        return Error::Overflow;
    }
    const Uint64 rounded = ((bytes + (pageSize - 1)) / pageSize) * pageSize;
    if (offset >= reservedSize || rounded > reservedSize - offset) {
        return Error::InvalidArgument;
    }
    *outRounded = rounded;
    return Error::None;
}

bool IsValidProtection(MemoryProtection protection) noexcept {
    switch (protection) {
        case MemoryProtection::NoAccess:
        case MemoryProtection::ReadOnly:
        case MemoryProtection::ReadWrite:
            return true;
        default:
            return false;
    }
}

#if defined(_WIN32)
Error MapWin32VmError(unsigned long code) noexcept {
    switch (code) {
        case ERROR_NOT_ENOUGH_MEMORY:
        case ERROR_OUTOFMEMORY:
        case ERROR_COMMITMENT_LIMIT:
            return Error::OutOfMemory;
        case ERROR_INVALID_PARAMETER:
        case ERROR_INVALID_ADDRESS:
            return Error::InvalidArgument;
        case ERROR_ACCESS_DENIED:
            return Error::PermissionDenied;
        case ERROR_NOT_SUPPORTED:
            return Error::NotSupported;
        default:
            return Error::IoError;
    }
}

DWORD ToWinProtect(MemoryProtection protection) noexcept {
    switch (protection) {
        case MemoryProtection::NoAccess:
            return PAGE_NOACCESS;
        case MemoryProtection::ReadOnly:
            return PAGE_READONLY;
        case MemoryProtection::ReadWrite:
            return PAGE_READWRITE;
        default:
            return PAGE_NOACCESS;
    }
}
#elif !defined(__EMSCRIPTEN__)
Error MapVmErrno(int error) noexcept {
    if (error == ftl::sys::EINVAL) {
        return Error::InvalidArgument;
    }
    if (error == ftl::sys::ENOMEM) {
        return Error::OutOfMemory;
    }
    if (error == ftl::sys::EOVERFLOW) {
        return Error::Overflow;
    }
    if (error == ftl::sys::EAGAIN) {
        return Error::Busy;
    }
    if (error == ftl::sys::EACCES || error == ftl::sys::EPERM) {
        return Error::PermissionDenied;
    }
    if (error == ftl::sys::EBUSY) {
        return Error::Busy;
    }
    return Error::IoError;
}

Error MapAdviseErrno(int error) noexcept {
    if (error == ftl::sys::EINVAL) {
        return Error::InvalidArgument;
    }
    if (error == ftl::sys::ENOMEM) {
        return Error::OutOfMemory;
    }
    if (error == ftl::sys::EAGAIN) {
        return Error::Busy;
    }
    if (error == ftl::sys::EACCES || error == ftl::sys::EPERM) {
        return Error::PermissionDenied;
    }
    return Error::IoError;
}

int ToPosixProtect(MemoryProtection protection) noexcept {
    switch (protection) {
        case MemoryProtection::NoAccess:
            return PROT_NONE;
        case MemoryProtection::ReadOnly:
            return PROT_READ;
        case MemoryProtection::ReadWrite:
            return PROT_READ | PROT_WRITE;
        default:
            return PROT_NONE;
    }
}

bool ToPosixAdvice(MemoryAdvice advice, int* outAdvice) noexcept {
    if (outAdvice == nullptr) {
        return false;
    }
    switch (advice) {
        case MemoryAdvice::Normal:
#if defined(MADV_NORMAL)
            *outAdvice = MADV_NORMAL;
            return true;
#else
            return false;
#endif
        case MemoryAdvice::Sequential:
#if defined(MADV_SEQUENTIAL)
            *outAdvice = MADV_SEQUENTIAL;
            return true;
#else
            return false;
#endif
        case MemoryAdvice::Random:
#if defined(MADV_RANDOM)
            *outAdvice = MADV_RANDOM;
            return true;
#else
            return false;
#endif
        case MemoryAdvice::WillNeed:
#if defined(MADV_WILLNEED)
            *outAdvice = MADV_WILLNEED;
            return true;
#else
            return false;
#endif
        case MemoryAdvice::DontNeed:
#if defined(MADV_DONTNEED)
            *outAdvice = MADV_DONTNEED;
            return true;
#else
            return false;
#endif
        default:
            return false;
    }
}
#endif

} // namespace

Uint64 VirtualMemory::PageSize() noexcept {
#if defined(_WIN32)
    SYSTEM_INFO info {};
    GetSystemInfo(&info);
    return info.dwPageSize != 0 ? static_cast<Uint64>(info.dwPageSize)
                                : static_cast<Uint64>(4096u);
#elif defined(__EMSCRIPTEN__)
    return static_cast<Uint64>(65536u);
#else
    const long value = ::sysconf(_SC_PAGESIZE);
    return value > 0 ? static_cast<Uint64>(value)
                     : static_cast<Uint64>(4096u);
#endif
}

Uint64 VirtualMemory::Granularity() noexcept {
#if defined(_WIN32)
    SYSTEM_INFO info {};
    GetSystemInfo(&info);
    return info.dwAllocationGranularity != 0
               ? static_cast<Uint64>(info.dwAllocationGranularity)
               : static_cast<Uint64>(65536u);
#elif defined(__EMSCRIPTEN__)
    return static_cast<Uint64>(65536u);
#else
    return PageSize();
#endif
}

Result<MemoryRegion> VirtualMemory::Reserve(Uint64 bytes) noexcept {
    MemoryRegion region;
    const Error error = Reserve(bytes, &region);
    return Result<MemoryRegion>(static_cast<MemoryRegion&&>(region), error);
}

Error VirtualMemory::Reserve(Uint64 bytes,
                             MemoryRegion* outRegion) noexcept {
    if (outRegion == nullptr) {
        return Error::InvalidArgument;
    }
    if (outRegion->valid_) {
        static_cast<void>(outRegion->Release());
    }
    outRegion->ResetState();

    const Uint64 page = PageSize();
    Uint64 rounded = 0;
    const Error validation = ValidateReserveBytes(bytes, page, &rounded);
    if (validation != Error::None) {
        return outRegion->Record(validation);
    }

    void* base = nullptr;
#if defined(_WIN32)
    base = VirtualAlloc(nullptr, static_cast<ftl::Size>(rounded), MEM_RESERVE,
                        PAGE_NOACCESS);
    if (base == nullptr) {
        return outRegion->Record(MapWin32VmError(GetLastError()));
    }
#elif defined(__EMSCRIPTEN__)
    static_cast<void>(rounded);
    return outRegion->Record(Error::NotSupported);
#else
    base = ::mmap(nullptr, static_cast<ftl::Size>(rounded), PROT_NONE,
                  MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (base == MAP_FAILED) {
        return outRegion->Record(MapVmErrno(ftl::sys::Errno()));
    }
#endif
    outRegion->base_ = base;
    outRegion->requestedSize_ = bytes;
    outRegion->reservedSize_ = rounded;
    outRegion->valid_ = true;
    outRegion->lastError_ = Error::None;
    return Error::None;
}

MemoryRegion::MemoryRegion() noexcept = default;

MemoryRegion::~MemoryRegion() noexcept {
    if (valid_) {
        static_cast<void>(Release());
    }
}

MemoryRegion::MemoryRegion(MemoryRegion&& other) noexcept
    : base_(other.base_),
      requestedSize_(other.requestedSize_),
      reservedSize_(other.reservedSize_),
      valid_(other.valid_),
      lastError_(other.lastError_) {
    other.ResetState();
}

MemoryRegion& MemoryRegion::operator=(MemoryRegion&& other) noexcept {
    if (this != &other) {
        if (valid_) {
            static_cast<void>(Release());
        }
        base_ = other.base_;
        requestedSize_ = other.requestedSize_;
        reservedSize_ = other.reservedSize_;
        valid_ = other.valid_;
        lastError_ = other.lastError_;
        other.ResetState();
    }
    return *this;
}

void MemoryRegion::ResetState() noexcept {
    base_ = nullptr;
    requestedSize_ = 0;
    reservedSize_ = 0;
    valid_ = false;
    lastError_ = Error::None;
}

Error MemoryRegion::Release() noexcept {
    if (!valid_) {
        lastError_ = Error::None;
        return Error::None;
    }
    Error result = Error::None;
#if defined(_WIN32)
    if (VirtualFree(base_, 0, MEM_RELEASE) == 0) {
        result = MapWin32VmError(GetLastError());
    }
#elif defined(__EMSCRIPTEN__)
    result = Error::NotSupported;
#else
    if (::munmap(base_, static_cast<ftl::Size>(reservedSize_)) != 0) {
        result = MapVmErrno(ftl::sys::Errno());
    }
#endif
    ResetState();
    lastError_ = result;
    return result;
}

Error MemoryRegion::Commit(Uint64 offset, Uint64 bytes,
                           MemoryProtection protection) noexcept {
    if (!valid_) {
        return Record(Error::Closed);
    }
    if (!IsValidProtection(protection)) {
        return Record(Error::InvalidArgument);
    }
    const Uint64 page = VirtualMemory::PageSize();
    Uint64 rounded = 0;
    const Error validation =
        ValidateRange(reservedSize_, offset, bytes, page, &rounded);
    if (validation != Error::None) {
        return Record(validation);
    }
    Uint8* base = static_cast<Uint8*>(base_);
    void* target = base + static_cast<ftl::Size>(offset);
#if defined(_WIN32)
    void* committed = VirtualAlloc(target, static_cast<ftl::Size>(rounded),
                                   MEM_COMMIT, ToWinProtect(protection));
    if (committed == nullptr) {
        return Record(MapWin32VmError(GetLastError()));
    }
    if (committed != target) {
        return Record(Error::IoError);
    }
    return Record(Error::None);
#elif defined(__EMSCRIPTEN__)
    static_cast<void>(target);
    static_cast<void>(rounded);
    return Record(Error::NotSupported);
#else
    void* mapped = ::mmap(target, static_cast<ftl::Size>(rounded),
                          ToPosixProtect(protection),
                          MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    if (mapped == MAP_FAILED) {
        return Record(MapVmErrno(ftl::sys::Errno()));
    }
    if (mapped != target) {
        static_cast<void>(::munmap(mapped, static_cast<ftl::Size>(rounded)));
        return Record(Error::IoError);
    }
    return Record(Error::None);
#endif
}

Error MemoryRegion::CommitAll(MemoryProtection protection) noexcept {
    return Commit(0, reservedSize_, protection);
}

Error MemoryRegion::Decommit(Uint64 offset, Uint64 bytes) noexcept {
    if (!valid_) {
        return Record(Error::Closed);
    }
    const Uint64 page = VirtualMemory::PageSize();
    Uint64 rounded = 0;
    const Error validation =
        ValidateRange(reservedSize_, offset, bytes, page, &rounded);
    if (validation != Error::None) {
        return Record(validation);
    }
    Uint8* base = static_cast<Uint8*>(base_);
    void* target = base + static_cast<ftl::Size>(offset);
#if defined(_WIN32)
    if (VirtualFree(target, static_cast<ftl::Size>(rounded), MEM_DECOMMIT) == 0) {
        return Record(MapWin32VmError(GetLastError()));
    }
    return Record(Error::None);
#elif defined(__EMSCRIPTEN__)
    static_cast<void>(target);
    static_cast<void>(rounded);
    return Record(Error::NotSupported);
#else
    void* mapped = ::mmap(target, static_cast<ftl::Size>(rounded), PROT_NONE,
                          MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    if (mapped == MAP_FAILED) {
        return Record(MapVmErrno(ftl::sys::Errno()));
    }
    if (mapped != target) {
        static_cast<void>(::munmap(mapped, static_cast<ftl::Size>(rounded)));
        return Record(Error::IoError);
    }
    return Record(Error::None);
#endif
}

Error MemoryRegion::Protect(Uint64 offset, Uint64 bytes,
                            MemoryProtection protection) noexcept {
    if (!valid_) {
        return Record(Error::Closed);
    }
    if (!IsValidProtection(protection)) {
        return Record(Error::InvalidArgument);
    }
    const Uint64 page = VirtualMemory::PageSize();
    Uint64 rounded = 0;
    const Error validation =
        ValidateRange(reservedSize_, offset, bytes, page, &rounded);
    if (validation != Error::None) {
        return Record(validation);
    }
    Uint8* base = static_cast<Uint8*>(base_);
    void* target = base + static_cast<ftl::Size>(offset);
#if defined(_WIN32)
    DWORD oldProtect = 0;
    if (VirtualProtect(target, static_cast<ftl::Size>(rounded),
                       ToWinProtect(protection), &oldProtect) == 0) {
        return Record(MapWin32VmError(GetLastError()));
    }
    static_cast<void>(oldProtect);
    return Record(Error::None);
#elif defined(__EMSCRIPTEN__)
    static_cast<void>(target);
    static_cast<void>(rounded);
    return Record(Error::NotSupported);
#else
    if (::mprotect(target, static_cast<ftl::Size>(rounded),
                   ToPosixProtect(protection)) != 0) {
        return Record(MapVmErrno(ftl::sys::Errno()));
    }
    return Record(Error::None);
#endif
}

Error MemoryRegion::Advise(MemoryAdvice advice, Uint64 offset,
                           Uint64 bytes) noexcept {
    if (!valid_) {
        return Record(Error::Closed);
    }
    switch (advice) {
        case MemoryAdvice::Normal:
        case MemoryAdvice::Sequential:
        case MemoryAdvice::Random:
        case MemoryAdvice::WillNeed:
        case MemoryAdvice::DontNeed:
            break;
        default:
            return Record(Error::InvalidArgument);
    }
    const Uint64 page = VirtualMemory::PageSize();
    Uint64 effectiveBytes = bytes;
    if (effectiveBytes == 0) {
        if ((offset % page) != 0 || offset >= reservedSize_) {
            return Record(Error::InvalidArgument);
        }
        effectiveBytes = reservedSize_ - offset;
    }
    Uint64 rounded = 0;
    const Error validation = ValidateRange(reservedSize_, offset,
                                           effectiveBytes, page, &rounded);
    if (validation != Error::None) {
        return Record(validation);
    }
#if defined(_WIN32) || defined(__EMSCRIPTEN__)
    static_cast<void>(rounded);
    return Record(Error::NotSupported);
#else
    int nativeAdvice = 0;
    if (!ToPosixAdvice(advice, &nativeAdvice)) {
        return Record(Error::NotSupported);
    }
    Uint8* base = static_cast<Uint8*>(base_);
    void* target = base + static_cast<ftl::Size>(offset);
    if (::madvise(target, static_cast<ftl::Size>(rounded), nativeAdvice) != 0) {
        return Record(MapAdviseErrno(ftl::sys::Errno()));
    }
    return Record(Error::None);
#endif
}

} // namespace os
} // namespace ftl
