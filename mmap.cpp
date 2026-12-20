#if !defined(_WIN32) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE 1
#endif
#if !defined(_WIN32) && !defined(_FILE_OFFSET_BITS)
#define _FILE_OFFSET_BITS 64
#endif

#include "mmap.hpp"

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
#include <io.h>
#include <sys/stat.h>
#include <sys/types.h>
#else
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace ftl {
namespace fs {
namespace {

Error FromErrnoValue(int error) noexcept {
    if (error == 0) {
        return Error::None;
    }
    if (error == ftl::sys::ENOENT) {
        return Error::NotFound;
    }
    if (error == ftl::sys::EEXIST) {
        return Error::AlreadyExists;
    }
    if (error == ftl::sys::EACCES || error == ftl::sys::EPERM) {
        return Error::PermissionDenied;
    }
    if (error == ftl::sys::EISDIR) {
        return Error::IsDirectory;
    }
    if (error == ftl::sys::ENOTDIR) {
        return Error::NotDirectory;
    }
    if (error == ftl::sys::ENOSPC) {
        return Error::NoSpace;
    }
    if (error == ftl::sys::EMFILE) {
        return Error::TooManyOpenFiles;
    }
    if (error == ftl::sys::ENAMETOOLONG) {
        return Error::NameTooLong;
    }
    if (error == ftl::sys::EINVAL) {
        return Error::InvalidArgument;
    }
    if (error == ftl::sys::EROFS) {
        return Error::ReadOnly;
    }
    if (error == ftl::sys::EBUSY) {
        return Error::Busy;
    }
    if (error == ftl::sys::EXDEV) {
        return Error::CrossDevice;
    }
    if (error == ftl::sys::ENOMEM) {
        return Error::NoMemory;
    }
    if (error == ftl::sys::EAGAIN) {
        return Error::WouldBlock;
    }
    if (error == ftl::sys::EINTR) {
        return Error::Interrupted;
    }
#if !defined(_WIN32)
    if (error == ftl::sys::EDQUOT) {
        return Error::NoSpace;
    }
    if (error == ftl::sys::ENFILE) {
        return Error::TooManyOpenFiles;
    }
    if (error == ftl::sys::EOVERFLOW || error == ftl::sys::EFBIG) {
        return Error::Overflow;
    }
#if 1
    if (error == ftl::sys::EOPNOTSUPP) {
        return Error::Unsupported;
    }
#endif
#endif
    return Error::IoError;
}

#if defined(_WIN32)
Error FromWin32Error(unsigned long code) noexcept {
    switch (code) {
        case ERROR_FILE_NOT_FOUND:
        case ERROR_PATH_NOT_FOUND:
            return Error::NotFound;
        case ERROR_ACCESS_DENIED:
            return Error::PermissionDenied;
        case ERROR_SHARING_VIOLATION:
        case ERROR_LOCK_VIOLATION:
            return Error::Busy;
        case ERROR_NOT_ENOUGH_MEMORY:
        case ERROR_OUTOFMEMORY:
            return Error::NoMemory;
        case ERROR_INVALID_PARAMETER:
            return Error::InvalidArgument;
        case ERROR_NOT_SUPPORTED:
        case ERROR_INVALID_FUNCTION:
            return Error::Unsupported;
        default:
            return Error::IoError;
    }
}
#endif

Error NormalizeMapMode(MapMode mode, MapMode* outMode) noexcept {
    const Uint32 raw = static_cast<Uint32>(mode);
    constexpr Uint32 kKnown = (1u << 0) | (1u << 1) | (1u << 2) | (1u << 3);
    if (raw == 0 || (raw & ~kKnown) != 0) {
        return Error::InvalidArgument;
    }
    const bool readOnly =
        (raw & static_cast<Uint32>(MapMode::ReadOnly)) != 0;
    const bool readWrite =
        (raw & static_cast<Uint32>(MapMode::ReadWrite)) != 0;
    const bool shared = (raw & static_cast<Uint32>(MapMode::Shared)) != 0;
    const bool isPrivate = (raw & static_cast<Uint32>(MapMode::Private)) != 0;
    if (readOnly && readWrite) {
        return Error::InvalidArgument;
    }
    if (shared && isPrivate) {
        return Error::InvalidArgument;
    }
    Uint32 result = 0;
    result |= readWrite ? static_cast<Uint32>(MapMode::ReadWrite)
                        : static_cast<Uint32>(MapMode::ReadOnly);
    result |= isPrivate ? static_cast<Uint32>(MapMode::Private)
                        : static_cast<Uint32>(MapMode::Shared);
    *outMode = static_cast<MapMode>(result);
    return Error::None;
}

Size MappingGranularity() noexcept {
#if defined(_WIN32)
    SYSTEM_INFO info{};
    ::GetSystemInfo(&info);
    const Size value = static_cast<Size>(info.dwAllocationGranularity);
    if (value == 0 || (value & (value - 1)) != 0) {
        return 65536;
    }
    return value;
#else
    const long value = ::sysconf(_SC_PAGESIZE);
    if (value <= 0) {
        return 4096;
    }
    const Size page = static_cast<Size>(value);
    if (page == 0 || (page & (page - 1)) != 0) {
        return 4096;
    }
    return page;
#endif
}

Error DescriptorSize(int fd, Uint64* outSize) noexcept {
#if defined(_WIN32)
    struct _stat64 st {};
    if (::_fstat64(fd, &st) != 0) {
        return FromErrnoValue(ftl::sys::Errno());
    }
#else
    struct stat st {};
    if (::fstat(fd, &st) != 0) {
        return FromErrnoValue(ftl::sys::Errno());
    }
#endif
    if (st.st_size < 0) {
        return Error::IoError;
    }
    *outSize = static_cast<Uint64>(st.st_size);
    return Error::None;
}

} // namespace

MappedFile::MappedFile() noexcept
    : ViewBase_(nullptr),
      Data_(nullptr),
      ViewLength_(0),
      Length_(0),
      FileOffset_(0),
      Mode_(MapMode::None),
      LastError_(Error::None),
      Mapped_(false) {}

MappedFile::~MappedFile() noexcept {
    if (Mapped_) {
        static_cast<void>(Unmap());
    }
}

MappedFile::MappedFile(MappedFile&& other) noexcept
    : ViewBase_(other.ViewBase_),
      Data_(other.Data_),
      ViewLength_(other.ViewLength_),
      Length_(other.Length_),
      FileOffset_(other.FileOffset_),
      Mode_(other.Mode_),
      LastError_(other.LastError_),
      Mapped_(other.Mapped_) {
    other.ResetMapping();
    other.LastError_ = Error::None;
}

MappedFile& MappedFile::operator=(MappedFile&& other) noexcept {
    if (this != &other) {
        if (Mapped_) {
            static_cast<void>(Unmap());
        }
        ViewBase_ = other.ViewBase_;
        Data_ = other.Data_;
        ViewLength_ = other.ViewLength_;
        Length_ = other.Length_;
        FileOffset_ = other.FileOffset_;
        Mode_ = other.Mode_;
        LastError_ = other.LastError_;
        Mapped_ = other.Mapped_;
        other.ResetMapping();
        other.LastError_ = Error::None;
    }
    return *this;
}

void MappedFile::ResetMapping() noexcept {
    ViewBase_ = nullptr;
    Data_ = nullptr;
    ViewLength_ = 0;
    Length_ = 0;
    FileOffset_ = 0;
    Mode_ = MapMode::None;
    Mapped_ = false;
}

Error MappedFile::FailMap(Error error) noexcept {
    ResetMapping();
    LastError_ = error;
    return error;
}

Error MappedFile::Map(const char* path, MapMode mode, Uint64 offset,
                      ftl::Size length) noexcept {
    return Map(FileSystem::Default(), path, mode, offset, length);
}

Error MappedFile::Map(const FileSystem& fs, const char* path, MapMode mode,
                      Uint64 offset, ftl::Size length) noexcept {
    static_cast<void>(Unmap());
    if (path == nullptr) {
        return FailMap(Error::InvalidArgument);
    }
    if (!fs.IsOsBacked()) {
        return FailMap(Error::Unsupported);
    }
    MapMode normalized = MapMode::None;
    const Error normError = NormalizeMapMode(mode, &normalized);
    if (normError != Error::None) {
        return FailMap(normError);
    }
    const OpenMode openMode =
        HasFlag(normalized, MapMode::ReadWrite) ? OpenMode::ReadWrite
                                                : OpenMode::Read;
    File file;
    const Error openError = file.Open(fs, path, openMode);
    if (openError != Error::None) {
        return FailMap(openError);
    }
    return Map(file, mode, offset, length);
}

Error MappedFile::Map(const File& file, MapMode mode, Uint64 offset,
                      ftl::Size length) noexcept {
    static_cast<void>(Unmap());
    MapMode normalized = MapMode::None;
    const Error normError = NormalizeMapMode(mode, &normalized);
    if (normError != Error::None) {
        return FailMap(normError);
    }
    if (!file.IsOpen()) {
        return FailMap(Error::InvalidHandle);
    }
    if (!file.IsOsBacked()) {
        return FailMap(Error::Unsupported);
    }
    const int fd = file.NativeFd();
    if (fd < 0) {
        return FailMap(Error::InvalidHandle);
    }
    Uint64 fileSize = 0;
    const Error sizeError = DescriptorSize(fd, &fileSize);
    if (sizeError != Error::None) {
        return FailMap(sizeError);
    }
    if (fileSize == 0) {
        return FailMap(Error::EmptyFile);
    }
    if (offset >= fileSize) {
        return FailMap(Error::OutOfRange);
    }
    ftl::Size bytes = length;
    if (bytes == 0) {
        const Uint64 remaining = fileSize - offset;
        if (remaining > static_cast<Uint64>(SizeMax)) {
            return FailMap(Error::Overflow);
        }
        bytes = static_cast<ftl::Size>(remaining);
    } else if (static_cast<Uint64>(bytes) > fileSize - offset) {
        return FailMap(Error::OutOfRange);
    }
    if (bytes == 0) {
        return FailMap(Error::EmptyFile);
    }

    const ftl::Size granularity = MappingGranularity();
    const Uint64 alignmentMask = static_cast<Uint64>(granularity) - 1u;
    const Uint64 alignedOffset = offset & ~alignmentMask;
    const Uint64 extra64 = offset - alignedOffset;
    if (extra64 > static_cast<Uint64>(SizeMax)) {
        return FailMap(Error::Overflow);
    }
    const ftl::Size extra = static_cast<ftl::Size>(extra64);
    if (bytes > SizeMax - extra) {
        return FailMap(Error::Overflow);
    }
    const ftl::Size viewLength = bytes + extra;

#if defined(_WIN32)
    const HANDLE fileHandle =
        reinterpret_cast<HANDLE>(static_cast<intptr_t>(::_get_osfhandle(fd)));
    if (fileHandle == INVALID_HANDLE_VALUE) {
        return FailMap(Error::InvalidHandle);
    }
    const bool writable = HasFlag(normalized, MapMode::ReadWrite);
    const bool isPrivate = HasFlag(normalized, MapMode::Private);
    DWORD pageProtection = PAGE_READONLY;
    DWORD viewAccess = FILE_MAP_READ;
    if (writable) {
        if (isPrivate) {
            pageProtection = PAGE_WRITECOPY;
            viewAccess = FILE_MAP_COPY;
        } else {
            pageProtection = PAGE_READWRITE;
            viewAccess = FILE_MAP_READ | FILE_MAP_WRITE;
        }
    }
    const HANDLE mapping = ::CreateFileMappingA(fileHandle, nullptr,
                                                pageProtection, 0, 0, nullptr);
    if (mapping == nullptr) {
        return FailMap(FromWin32Error(::GetLastError()));
    }
    const DWORD offsetHigh = static_cast<DWORD>(alignedOffset >> 32);
    const DWORD offsetLow = static_cast<DWORD>(alignedOffset & 0xFFFFFFFFu);
    void* base = ::MapViewOfFile(mapping, viewAccess, offsetHigh, offsetLow,
                                 static_cast<SIZE_T>(viewLength));
    const DWORD mapError = base == nullptr ? ::GetLastError() : 0u;
    static_cast<void>(::CloseHandle(mapping));
    if (base == nullptr) {
        return FailMap(FromWin32Error(mapError));
    }
#else
    if (alignedOffset >
        static_cast<Uint64>(ftl::NumericLimits<off_t>::max())) {
        return FailMap(Error::Overflow);
    }
    int protection = PROT_READ;
    if (HasFlag(normalized, MapMode::ReadWrite)) {
        protection |= PROT_WRITE;
    }
    const int sharing = HasFlag(normalized, MapMode::Private) ? MAP_PRIVATE
                                                               : MAP_SHARED;
    void* base = ::mmap(nullptr, viewLength, protection, sharing, fd,
                        static_cast<off_t>(alignedOffset));
    if (base == MAP_FAILED) {
        return FailMap(FromErrnoValue(ftl::sys::Errno()));
    }
#endif

    ViewBase_ = base;
    Data_ = static_cast<Uint8*>(base) + extra;
    ViewLength_ = viewLength;
    Length_ = bytes;
    FileOffset_ = offset;
    Mode_ = normalized;
    LastError_ = Error::None;
    Mapped_ = true;
    return Error::None;
}

Error MappedFile::Unmap() noexcept {
    if (!Mapped_) {
        return Error::None;
    }
#if defined(_WIN32)
    if (::UnmapViewOfFile(ViewBase_) == 0) {
        LastError_ = FromWin32Error(::GetLastError());
        return LastError_;
    }
#else
    if (::munmap(ViewBase_, ViewLength_) != 0) {
        LastError_ = FromErrnoValue(ftl::sys::Errno());
        return LastError_;
    }
#endif
    ResetMapping();
    LastError_ = Error::None;
    return Error::None;
}

Error MappedFile::Flush(bool async) noexcept {
    if (!Mapped_) {
        LastError_ = Error::InvalidHandle;
        return LastError_;
    }
#if defined(_WIN32)
    static_cast<void>(async);
    if (::FlushViewOfFile(ViewBase_, ViewLength_) == 0) {
        LastError_ = FromWin32Error(::GetLastError());
        return LastError_;
    }
#else
    const int flags = async ? MS_ASYNC : MS_SYNC;
    int result = 0;
    do {
        result = ::msync(ViewBase_, ViewLength_, flags);
    } while (result != 0 && ftl::sys::Errno() == ftl::sys::EINTR);
    if (result != 0) {
        LastError_ = FromErrnoValue(ftl::sys::Errno());
        return LastError_;
    }
#endif
    LastError_ = Error::None;
    return Error::None;
}

Error MappedFile::Advise(MapAdvice advice) noexcept {
    if (!Mapped_) {
        LastError_ = Error::InvalidHandle;
        return LastError_;
    }
#if defined(_WIN32)
    static_cast<void>(advice);
    LastError_ = Error::Unsupported;
    return LastError_;
#else
    int native = MADV_NORMAL;
    switch (advice) {
        case MapAdvice::Normal:
            native = MADV_NORMAL;
            break;
        case MapAdvice::Sequential:
            native = MADV_SEQUENTIAL;
            break;
        case MapAdvice::Random:
            native = MADV_RANDOM;
            break;
        case MapAdvice::WillNeed:
            native = MADV_WILLNEED;
            break;
        case MapAdvice::DontNeed:
            native = MADV_DONTNEED;
            break;
        default:
            LastError_ = Error::InvalidArgument;
            return LastError_;
    }
    if (::madvise(ViewBase_, ViewLength_, native) != 0) {
        LastError_ = FromErrnoValue(ftl::sys::Errno());
        return LastError_;
    }
    LastError_ = Error::None;
    return Error::None;
#endif
}

ConstByteSpan MappedFile::Span() const noexcept {
    if (!Mapped_) {
        return ConstByteSpan{nullptr, 0};
    }
    return ConstByteSpan{Data_, Length_};
}

MutableByteSpan MappedFile::MutableSpan() noexcept {
    if (!IsWritable()) {
        return MutableByteSpan{nullptr, 0};
    }
    return MutableByteSpan{Data_, Length_};
}

} // namespace fs
} // namespace ftl
