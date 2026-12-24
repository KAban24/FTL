#if !defined(_WIN32) && !defined(_FILE_OFFSET_BITS)
#define _FILE_OFFSET_BITS 64
#endif

#include "filesystem.hpp"

#include "sys.hpp"
#include "fmt.hpp"
#include "cstr.hpp"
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
#include <direct.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <sys/stat.h>
#include <sys/types.h>
#else
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

#if !defined(_WIN32)
extern "C" int rename(const char* oldPath, const char* newPath) noexcept;
#endif

namespace ftl {
namespace fs {
namespace {

bool IsSep(char value) noexcept {
    return value == '/' || value == '\\';
}

bool IsAlpha(char value) noexcept {
    return (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z');
}

Size RootPrefixLength(const char* text, Size length) noexcept {
    if (text == nullptr || length == 0) {
        return 0;
    }
    if (IsSep(text[0])) {
        if (length >= 2 && IsSep(text[1]) &&
            (length == 2 || !IsSep(text[2]))) {
            return 2;
        }
        return 1;
    }
    if (length >= 2 && IsAlpha(text[0]) && text[1] == ':') {
        if (length == 2) {
            return 2;
        }
        if (IsSep(text[2])) {
            return 3;
        }
    }
    return 0;
}

bool IsAbsoluteText(const char* text, Size length) noexcept {
    if (text == nullptr || length == 0) {
        return false;
    }
    if (IsSep(text[0])) {
        return true;
    }
    return length >= 3 && IsAlpha(text[0]) && text[1] == ':' && IsSep(text[2]);
}

Path NormalizeText(const char* text, Size length) noexcept {
    if (text == nullptr) {
        return Path(nullptr);
    }
    if (length == 0) {
        return Path();
    }
    char out[Path::Capacity];
    Size outLength = 0;
    Size rootLength = 0;
    Size pos = 0;

    if (length >= 2 && IsSep(text[0]) && IsSep(text[1]) &&
        (length == 2 || !IsSep(text[2]))) {
        out[0] = '/';
        out[1] = '/';
        outLength = 2;
        rootLength = 2;
        pos = 2;
    } else if (IsSep(text[0])) {
        out[0] = '/';
        outLength = 1;
        rootLength = 1;
        pos = 1;
    } else if (length >= 3 && IsAlpha(text[0]) && text[1] == ':' &&
               IsSep(text[2])) {
        out[0] = text[0];
        out[1] = ':';
        out[2] = '/';
        outLength = 3;
        rootLength = 3;
        pos = 3;
    } else if (length == 2 && IsAlpha(text[0]) && text[1] == ':') {
        out[0] = text[0];
        out[1] = ':';
        outLength = 2;
        rootLength = 2;
        pos = 2;
    }

    while (pos < length) {
        while (pos < length && IsSep(text[pos])) {
            ++pos;
        }
        if (pos >= length) {
            break;
        }
        const Size start = pos;
        while (pos < length && !IsSep(text[pos])) {
            ++pos;
        }
        const Size segmentLength = pos - start;
        if (segmentLength == 1 && text[start] == '.') {
            continue;
        }
        const bool isDotDot =
            segmentLength == 2 && text[start] == '.' && text[start + 1] == '.';
        if (isDotDot) {
            bool popped = false;
            if (outLength > rootLength) {
                Size segmentStart = outLength;
                while (segmentStart > rootLength &&
                       out[segmentStart - 1] != '/') {
                    --segmentStart;
                }
                const Size previousLength = outLength - segmentStart;
                const bool previousIsDotDot =
                    previousLength == 2 && out[segmentStart] == '.' &&
                    out[segmentStart + 1] == '.';
                if (!previousIsDotDot) {
                    outLength = segmentStart > rootLength ? segmentStart - 1
                                                          : rootLength;
                    popped = true;
                }
            }
            if (popped) {
                continue;
            }
            if (rootLength > 0 && out[rootLength - 1] == '/') {
                continue;
            }
        }
        const bool addSeparator = outLength > rootLength;
        const Size needed = segmentLength + (addSeparator ? 1 : 0);
        if (outLength + needed >= Path::Capacity) {
            return Path(nullptr);
        }
        if (addSeparator) {
            out[outLength++] = '/';
        }
        ftl::mem::Copy(out + outLength, text + start, segmentLength);
        outLength += segmentLength;
    }

    if (outLength == 0) {
        return Path(".", 1);
    }
    out[outLength] = '\0';
    return Path(out, outLength);
}

Path ParentOf(const Path& path) noexcept {
    if (!path.IsValid()) {
        return Path(nullptr);
    }
    const char* data = path.Data();
    const Size length = path.Length();
    if (length == 0) {
        return Path();
    }
    const Size rootLength = RootPrefixLength(data, length);
    Size end = length;
    while (end > rootLength && IsSep(data[end - 1])) {
        --end;
    }
    if (end <= rootLength) {
        return rootLength == 0 ? Path() : Path(data, rootLength);
    }
    Size scan = end;
    Size lastSeparator = end;
    while (scan > rootLength) {
        --scan;
        if (IsSep(data[scan])) {
            lastSeparator = scan;
            break;
        }
    }
    if (lastSeparator == end) {
        return rootLength == 0 ? Path() : Path(data, rootLength);
    }
    Size parentEnd = lastSeparator;
    while (parentEnd > rootLength && IsSep(data[parentEnd - 1])) {
        --parentEnd;
    }
    return Path(data, parentEnd);
}

Path FilenameOf(const Path& path) noexcept {
    if (!path.IsValid()) {
        return Path(nullptr);
    }
    const char* data = path.Data();
    const Size length = path.Length();
    if (length == 0) {
        return Path();
    }
    const Size rootLength = RootPrefixLength(data, length);
    Size end = length;
    while (end > rootLength && IsSep(data[end - 1])) {
        --end;
    }
    if (end <= rootLength) {
        return Path();
    }
    Size start = end;
    while (start > rootLength && !IsSep(data[start - 1])) {
        --start;
    }
    return Path(data + start, end - start);
}

Path StemOf(const Path& path) noexcept {
    const Path name = FilenameOf(path);
    if (!name.IsValid() || name.Empty()) {
        return name;
    }
    const char* data = name.Data();
    const Size length = name.Length();
    if ((length == 1 && data[0] == '.') ||
        (length == 2 && data[0] == '.' && data[1] == '.')) {
        return name;
    }
    for (Size i = length; i > 1; --i) {
        if (data[i - 1] == '.') {
            if (i - 1 == 0) {
                return name;
            }
            return Path(data, i - 1);
        }
    }
    return name;
}

Path ExtensionOf(const Path& path) noexcept {
    const Path name = FilenameOf(path);
    if (!name.IsValid() || name.Empty()) {
        return name;
    }
    const char* data = name.Data();
    const Size length = name.Length();
    if ((length == 1 && data[0] == '.') ||
        (length == 2 && data[0] == '.' && data[1] == '.')) {
        return Path();
    }
    for (Size i = length; i > 1; --i) {
        if (data[i - 1] == '.') {
            return Path(data + (i - 1), length - (i - 1));
        }
    }
    return Path();
}

Path JoinPaths(const Path& base, const Path& child) noexcept {
    if (!base.IsValid() || !child.IsValid()) {
        return Path(nullptr);
    }
    if (child.Empty()) {
        return base;
    }
    if (base.Empty()) {
        return child;
    }
    if (IsAbsoluteText(child.Data(), child.Length())) {
        return child;
    }
    if (child.Length() >= 2 && IsAlpha(child.Data()[0]) &&
        child.Data()[1] == ':') {
        return child;
    }
    const Size baseLength = base.Length();
    const Size childLength = child.Length();
    if (baseLength + childLength + 1 >= Path::Capacity) {
        return Path(nullptr);
    }
    char out[Path::Capacity];
    ftl::mem::Copy(out, base.Data(), baseLength);
    Size length = baseLength;
    if (IsSep(out[length - 1])) {
        out[length - 1] = '/';
    } else if (!IsSep(child.Data()[0])) {
        out[length++] = '/';
    }
    ftl::mem::Copy(out + length, child.Data(), childLength);
    length += childLength;
    out[length] = '\0';
    return Path(out, length);
}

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
    if (error == ftl::sys::EBADF) {
        return Error::InvalidHandle;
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
    if (error == ftl::sys::ENOTEMPTY) {
        return Error::DirectoryNotEmpty;
    }
    if (error == ftl::sys::EDQUOT) {
        return Error::NoSpace;
    }
    if (error == ftl::sys::ENFILE) {
        return Error::TooManyOpenFiles;
    }
    if (error == ftl::sys::ETXTBSY) {
        return Error::Busy;
    }
    if (error == ftl::sys::ELOOP) {
        return Error::TooManyLinks;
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
    if (error == ftl::sys::EIO) {
        return Error::IoError;
    }
    return Error::IoError;
}

void* EncodeFd(int fd) noexcept {
    return reinterpret_cast<void*>(
        static_cast<UintPtr>(static_cast<IntPtr>(fd) + 1));
}

int DecodeFd(void* handle) noexcept {
    return static_cast<int>(
        static_cast<IntPtr>(reinterpret_cast<UintPtr>(handle)) - 1);
}

#if defined(_WIN32)
Error FromWin32Error(unsigned long code) noexcept {
    switch (code) {
        case ERROR_FILE_NOT_FOUND:
        case ERROR_PATH_NOT_FOUND:
            return Error::NotFound;
        case ERROR_FILE_EXISTS:
        case ERROR_ALREADY_EXISTS:
            return Error::AlreadyExists;
        case ERROR_ACCESS_DENIED:
        case ERROR_SHARING_VIOLATION:
        case ERROR_LOCK_VIOLATION:
            return Error::PermissionDenied;
        case ERROR_DIRECTORY:
            return Error::NotDirectory;
        case ERROR_DIR_NOT_EMPTY:
            return Error::DirectoryNotEmpty;
        case ERROR_DISK_FULL:
        case ERROR_HANDLE_DISK_FULL:
            return Error::NoSpace;
        case ERROR_WRITE_PROTECT:
            return Error::ReadOnly;
        case ERROR_NOT_ENOUGH_MEMORY:
        case ERROR_OUTOFMEMORY:
            return Error::NoMemory;
        case ERROR_INVALID_PARAMETER:
            return Error::InvalidArgument;
        case ERROR_FILENAME_EXCED_RANGE:
            return Error::NameTooLong;
        case ERROR_NOT_SUPPORTED:
        case ERROR_INVALID_FUNCTION:
            return Error::Unsupported;
        default:
            return Error::IoError;
    }
}
#endif

void FillStatFromMode(Uint64 size, bool readOnly, bool isDirectory,
                      bool isRegular, bool isSymlink, FileStat* out) noexcept {
    out->Size = size;
    out->IsDirectory = isDirectory;
    out->IsRegular = isRegular;
    out->IsSymlink = isSymlink;
    out->ReadOnly = readOnly;
}

#if defined(_WIN32)

Error OsOpen(void*, const char* path, OpenMode mode, void** outHandle) noexcept {
    if (path == nullptr || outHandle == nullptr) {
        return Error::InvalidArgument;
    }
    *outHandle = nullptr;
    bool read = HasFlag(mode, OpenMode::Read);
    bool write = HasFlag(mode, OpenMode::Write);
    const bool append = HasFlag(mode, OpenMode::Append);
    const bool create = HasFlag(mode, OpenMode::Create) || append;
    const bool truncate = HasFlag(mode, OpenMode::Truncate);
    const bool exclusive = HasFlag(mode, OpenMode::Exclusive);
    if (append) {
        write = true;
    }
    if (!read && !write) {
        return Error::InvalidArgument;
    }
    if (truncate && !write) {
        return Error::InvalidArgument;
    }
    int flags = _O_BINARY | _O_NOINHERIT;
    if (read && write) {
        flags |= _O_RDWR;
    } else if (write) {
        flags |= _O_WRONLY;
    } else {
        flags |= _O_RDONLY;
    }
    if (create || exclusive) {
        flags |= _O_CREAT;
    }
    if (truncate) {
        flags |= _O_TRUNC;
    }
    if (append) {
        flags |= _O_APPEND;
    }
    if (exclusive) {
        flags |= _O_EXCL;
    }
    const int fd = ::_open(path, flags,
                           static_cast<int>(_S_IREAD | _S_IWRITE));
    if (fd < 0) {
        return FromErrnoValue(ftl::sys::Errno());
    }
    *outHandle = EncodeFd(fd);
    return Error::None;
}

Error OsClose(void*, void* handle) noexcept {
    if (handle == nullptr) {
        return Error::InvalidHandle;
    }
    const int fd = DecodeFd(handle);
    if (fd < 0 || ::_close(fd) != 0) {
        return fd < 0 ? Error::InvalidHandle : FromErrnoValue(ftl::sys::Errno());
    }
    return Error::None;
}

Error OsRead(void*, void* handle, void* buffer, Size capacity,
             Size* outRead) noexcept {
    if (handle == nullptr || outRead == nullptr) {
        return Error::InvalidArgument;
    }
    *outRead = 0;
    if (capacity == 0) {
        return Error::None;
    }
    if (buffer == nullptr) {
        return Error::InvalidArgument;
    }
    const int fd = DecodeFd(handle);
    if (fd < 0) {
        return Error::InvalidHandle;
    }
    for (;;) {
        const unsigned int chunk =
            capacity > 0x7FFFFFFFu
                ? 0x7FFFFFFFu
                : static_cast<unsigned int>(capacity);
        const int got = ::_read(fd, buffer, chunk);
        if (got < 0) {
            if (ftl::sys::Errno() == ftl::sys::EINTR) {
                continue;
            }
            return FromErrnoValue(ftl::sys::Errno());
        }
        *outRead = static_cast<Size>(got);
        return Error::None;
    }
}

Error OsWrite(void*, void* handle, const void* buffer, Size size,
              Size* outWritten) noexcept {
    if (handle == nullptr || outWritten == nullptr) {
        return Error::InvalidArgument;
    }
    *outWritten = 0;
    if (size == 0) {
        return Error::None;
    }
    if (buffer == nullptr) {
        return Error::InvalidArgument;
    }
    const int fd = DecodeFd(handle);
    if (fd < 0) {
        return Error::InvalidHandle;
    }
    for (;;) {
        const unsigned int chunk =
            size > 0x7FFFFFFFu ? 0x7FFFFFFFu : static_cast<unsigned int>(size);
        const int written = ::_write(fd, buffer, chunk);
        if (written < 0) {
            if (ftl::sys::Errno() == ftl::sys::EINTR) {
                continue;
            }
            return FromErrnoValue(ftl::sys::Errno());
        }
        *outWritten = static_cast<Size>(written);
        return Error::None;
    }
}

Error OsSeek(void*, void* handle, Int64 offset, SeekOrigin origin,
             Uint64* outPosition) noexcept {
    if (handle == nullptr || outPosition == nullptr) {
        return Error::InvalidArgument;
    }
    int whence = 0;
    switch (origin) {
        case SeekOrigin::Begin:
            whence = SEEK_SET;
            break;
        case SeekOrigin::Current:
            whence = SEEK_CUR;
            break;
        case SeekOrigin::End:
            whence = SEEK_END;
            break;
        default:
            return Error::InvalidArgument;
    }
    const int fd = DecodeFd(handle);
    if (fd < 0) {
        return Error::InvalidHandle;
    }
    const long long result =
        ::_lseeki64(fd, static_cast<long long>(offset), whence);
    if (result < 0) {
        return FromErrnoValue(ftl::sys::Errno());
    }
    *outPosition = static_cast<Uint64>(result);
    return Error::None;
}

Error OsStat(void*, const char* path, FileStat* outStat) noexcept {
    if (path == nullptr || outStat == nullptr) {
        return Error::InvalidArgument;
    }
    struct _stat64 st {};
    if (::_stat64(path, &st) != 0) {
        return FromErrnoValue(ftl::sys::Errno());
    }
    const bool isDirectory = (st.st_mode & _S_IFDIR) != 0;
    const bool isRegular = (st.st_mode & _S_IFREG) != 0;
    const bool readOnly = (st.st_mode & _S_IWRITE) == 0;
    FillStatFromMode(st.st_size >= 0 ? static_cast<Uint64>(st.st_size) : 0,
                     readOnly, isDirectory, isRegular, false, outStat);
    return Error::None;
}

Error OsUnlink(void*, const char* path) noexcept {
    if (path == nullptr) {
        return Error::InvalidArgument;
    }
    if (::_unlink(path) != 0) {
        return FromErrnoValue(ftl::sys::Errno());
    }
    return Error::None;
}

Error OsRmdir(void*, const char* path) noexcept {
    if (path == nullptr) {
        return Error::InvalidArgument;
    }
    if (::_rmdir(path) != 0) {
        return FromErrnoValue(ftl::sys::Errno());
    }
    return Error::None;
}

Error OsRename(void*, const char* from, const char* to) noexcept {
    if (from == nullptr || to == nullptr) {
        return Error::InvalidArgument;
    }
    if (::MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING) == 0) {
        return FromWin32Error(::GetLastError());
    }
    return Error::None;
}

Error OsMkdir(void*, const char* path) noexcept {
    if (path == nullptr) {
        return Error::InvalidArgument;
    }
    if (::_mkdir(path) != 0) {
        return FromErrnoValue(ftl::sys::Errno());
    }
    return Error::None;
}

Error OsReaddir(void*, const char* path, ReaddirCallback callback,
                void* user) noexcept {
    if (path == nullptr || callback == nullptr) {
        return Error::InvalidArgument;
    }
    char pattern[Path::Capacity];
    const Size pathLength = ftl::cstr::Len(path);
    const bool addSeparator = pathLength > 0 && !IsSep(path[pathLength - 1]);
    if (pathLength + (addSeparator ? 1 : 0) + 2 >= Path::Capacity) {
        return Error::NameTooLong;
    }
    ftl::mem::Copy(pattern, path, pathLength);
    Size pos = pathLength;
    if (addSeparator) {
        pattern[pos++] = '\\';
    }
    pattern[pos++] = '*';
    pattern[pos] = '\0';
    WIN32_FIND_DATAA data{};
    HANDLE find = ::FindFirstFileA(pattern, &data);
    if (find == INVALID_HANDLE_VALUE) {
        const DWORD code = ::GetLastError();
        if (code == ERROR_FILE_NOT_FOUND) {
            return Error::NotFound;
        }
        return FromWin32Error(code);
    }
    Error result = Error::None;
    for (;;) {
        if (ftl::cstr::Cmp(data.cFileName, ".") != 0 &&
            ftl::cstr::Cmp(data.cFileName, "..") != 0) {
            FileStat info{};
            info.Size = (static_cast<Uint64>(data.nFileSizeHigh) << 32) |
                        static_cast<Uint64>(data.nFileSizeLow);
            info.IsDirectory = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            info.IsRegular = !info.IsDirectory;
            info.IsSymlink =
                (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
            info.ReadOnly = (data.dwFileAttributes & FILE_ATTRIBUTE_READONLY) != 0;
            if (!callback(data.cFileName, info, user)) {
                break;
            }
        }
        if (::FindNextFileA(find, &data) == 0) {
            const DWORD code = ::GetLastError();
            if (code != ERROR_NO_MORE_FILES) {
                result = FromWin32Error(code);
            }
            break;
        }
    }
    ::FindClose(find);
    return result;
}

Error OsFlush(void*, void* handle) noexcept {
    return handle == nullptr ? Error::InvalidHandle : Error::None;
}

Error OsSync(void*, void* handle) noexcept {
    if (handle == nullptr) {
        return Error::InvalidHandle;
    }
    const int fd = DecodeFd(handle);
    if (fd < 0) {
        return Error::InvalidHandle;
    }
    if (::_commit(fd) != 0) {
        return FromErrnoValue(ftl::sys::Errno());
    }
    return Error::None;
}

Error OsTruncate(void*, void* handle, Uint64 size) noexcept {
    if (handle == nullptr) {
        return Error::InvalidHandle;
    }
    if (size > static_cast<Uint64>(ftl::NumericLimits<long long>::max())) {
        return Error::Overflow;
    }
    const int fd = DecodeFd(handle);
    if (fd < 0) {
        return Error::InvalidHandle;
    }
    const int result = ::_chsize_s(fd, static_cast<long long>(size));
    if (result != 0) {
        return FromErrnoValue(result);
    }
    return Error::None;
}

#else

Error OsOpen(void*, const char* path, OpenMode mode, void** outHandle) noexcept {
    if (path == nullptr || outHandle == nullptr) {
        return Error::InvalidArgument;
    }
    *outHandle = nullptr;
    bool read = HasFlag(mode, OpenMode::Read);
    bool write = HasFlag(mode, OpenMode::Write);
    const bool append = HasFlag(mode, OpenMode::Append);
    const bool create = HasFlag(mode, OpenMode::Create) || append;
    const bool truncate = HasFlag(mode, OpenMode::Truncate);
    const bool exclusive = HasFlag(mode, OpenMode::Exclusive);
    if (append) {
        write = true;
    }
    if (!read && !write) {
        return Error::InvalidArgument;
    }
    if (truncate && !write) {
        return Error::InvalidArgument;
    }
    int flags = 0;
    if (read && write) {
        flags |= O_RDWR;
    } else if (write) {
        flags |= O_WRONLY;
    } else {
        flags |= O_RDONLY;
    }
    if (create || exclusive) {
        flags |= O_CREAT;
    }
    if (truncate) {
        flags |= O_TRUNC;
    }
    if (append) {
        flags |= O_APPEND;
    }
    if (exclusive) {
        flags |= O_EXCL;
    }
#if defined(O_CLOEXEC)
    flags |= O_CLOEXEC;
#endif
    int fd = -1;
    do {
        fd = ::open(path, flags, static_cast<mode_t>(0666));
    } while (fd < 0 && ftl::sys::Errno() == ftl::sys::EINTR);
    if (fd < 0) {
        return FromErrnoValue(ftl::sys::Errno());
    }
    *outHandle = EncodeFd(fd);
    return Error::None;
}

Error OsClose(void*, void* handle) noexcept {
    if (handle == nullptr) {
        return Error::InvalidHandle;
    }
    const int fd = DecodeFd(handle);
    if (fd < 0) {
        return Error::InvalidHandle;
    }
    if (::close(fd) != 0) {
        return FromErrnoValue(ftl::sys::Errno());
    }
    return Error::None;
}

Error OsRead(void*, void* handle, void* buffer, Size capacity,
             Size* outRead) noexcept {
    if (handle == nullptr || outRead == nullptr) {
        return Error::InvalidArgument;
    }
    *outRead = 0;
    if (capacity == 0) {
        return Error::None;
    }
    if (buffer == nullptr) {
        return Error::InvalidArgument;
    }
    const int fd = DecodeFd(handle);
    if (fd < 0) {
        return Error::InvalidHandle;
    }
    const Size count = capacity > static_cast<Size>(0x7FFFF000)
                           ? static_cast<Size>(0x7FFFF000)
                           : capacity;
    for (;;) {
        const ssize_t got = ::read(fd, buffer, count);
        if (got < 0) {
            if (ftl::sys::Errno() == ftl::sys::EINTR) {
                continue;
            }
            return FromErrnoValue(ftl::sys::Errno());
        }
        *outRead = static_cast<Size>(got);
        return Error::None;
    }
}

Error OsWrite(void*, void* handle, const void* buffer, Size size,
              Size* outWritten) noexcept {
    if (handle == nullptr || outWritten == nullptr) {
        return Error::InvalidArgument;
    }
    *outWritten = 0;
    if (size == 0) {
        return Error::None;
    }
    if (buffer == nullptr) {
        return Error::InvalidArgument;
    }
    const int fd = DecodeFd(handle);
    if (fd < 0) {
        return Error::InvalidHandle;
    }
    const Size count = size > static_cast<Size>(0x7FFFF000)
                           ? static_cast<Size>(0x7FFFF000)
                           : size;
    for (;;) {
        const ssize_t written = ::write(fd, buffer, count);
        if (written < 0) {
            if (ftl::sys::Errno() == ftl::sys::EINTR) {
                continue;
            }
            return FromErrnoValue(ftl::sys::Errno());
        }
        *outWritten = static_cast<Size>(written);
        return Error::None;
    }
}

Error OsSeek(void*, void* handle, Int64 offset, SeekOrigin origin,
             Uint64* outPosition) noexcept {
    if (handle == nullptr || outPosition == nullptr) {
        return Error::InvalidArgument;
    }
    int whence = SEEK_SET;
    switch (origin) {
        case SeekOrigin::Begin:
            whence = SEEK_SET;
            break;
        case SeekOrigin::Current:
            whence = SEEK_CUR;
            break;
        case SeekOrigin::End:
            whence = SEEK_END;
            break;
        default:
            return Error::InvalidArgument;
    }
    const int fd = DecodeFd(handle);
    if (fd < 0) {
        return Error::InvalidHandle;
    }
    const Int64 minOffset = static_cast<Int64>(ftl::NumericLimits<off_t>::min());
    const Int64 maxOffset = static_cast<Int64>(ftl::NumericLimits<off_t>::max());
    if (offset < minOffset || offset > maxOffset) {
        return Error::OutOfRange;
    }
    const off_t result = ::lseek(fd, static_cast<off_t>(offset), whence);
    if (result < 0) {
        return FromErrnoValue(ftl::sys::Errno());
    }
    *outPosition = static_cast<Uint64>(result);
    return Error::None;
}

void FillFromStat(const struct stat& st, FileStat* out) noexcept {
    const bool isDirectory = S_ISDIR(st.st_mode);
    const bool isRegular = S_ISREG(st.st_mode);
    const bool readOnly =
        (st.st_mode & static_cast<mode_t>(S_IWUSR | S_IWGRP | S_IWOTH)) == 0;
    FillStatFromMode(
        st.st_size >= 0 ? static_cast<Uint64>(st.st_size) : 0, readOnly,
        isDirectory, isRegular, false, out);
}

Error OsStat(void*, const char* path, FileStat* outStat) noexcept {
    if (path == nullptr || outStat == nullptr) {
        return Error::InvalidArgument;
    }
    struct stat st {};
    if (::stat(path, &st) != 0) {
        return FromErrnoValue(ftl::sys::Errno());
    }
    FillFromStat(st, outStat);
    return Error::None;
}

Error OsUnlink(void*, const char* path) noexcept {
    if (path == nullptr) {
        return Error::InvalidArgument;
    }
    if (::unlink(path) != 0) {
        return FromErrnoValue(ftl::sys::Errno());
    }
    return Error::None;
}

Error OsRmdir(void*, const char* path) noexcept {
    if (path == nullptr) {
        return Error::InvalidArgument;
    }
    if (::rmdir(path) != 0) {
        return FromErrnoValue(ftl::sys::Errno());
    }
    return Error::None;
}

Error OsRename(void*, const char* from, const char* to) noexcept {
    if (from == nullptr || to == nullptr) {
        return Error::InvalidArgument;
    }
    if (::rename(from, to) != 0) {
        return FromErrnoValue(ftl::sys::Errno());
    }
    return Error::None;
}

Error OsMkdir(void*, const char* path) noexcept {
    if (path == nullptr) {
        return Error::InvalidArgument;
    }
    if (::mkdir(path, static_cast<mode_t>(0755)) != 0) {
        return FromErrnoValue(ftl::sys::Errno());
    }
    return Error::None;
}

Error OsReaddir(void*, const char* path, ReaddirCallback callback,
                void* user) noexcept {
    if (path == nullptr || callback == nullptr) {
        return Error::InvalidArgument;
    }
    DIR* dir = ::opendir(path);
    if (dir == nullptr) {
        return FromErrnoValue(ftl::sys::Errno());
    }
    Error result = Error::None;
    for (;;) {
        ftl::sys::Errno() = 0;
        struct dirent* entry = ::readdir(dir);
        if (entry == nullptr) {
            if (ftl::sys::Errno() != 0) {
                result = FromErrnoValue(ftl::sys::Errno());
            }
            break;
        }
        const char* name = entry->d_name;
        if (ftl::cstr::Cmp(name, ".") == 0 || ftl::cstr::Cmp(name, "..") == 0) {
            continue;
        }
        char child[Path::Capacity];
        const Size baseLength = ftl::cstr::Len(path);
        const Size nameLength = ftl::cstr::Len(name);
        const bool addSeparator =
            baseLength > 0 && !IsSep(path[baseLength - 1]);
        if (baseLength + (addSeparator ? 1 : 0) + nameLength >=
            Path::Capacity) {
            result = Error::NameTooLong;
            break;
        }
        ftl::mem::Copy(child, path, baseLength);
        Size pos = baseLength;
        if (addSeparator) {
            child[pos++] = '/';
        }
        ftl::mem::Copy(child + pos, name, nameLength);
        pos += nameLength;
        child[pos] = '\0';
        FileStat info{};
        struct stat st {};
        if (::stat(child, &st) == 0) {
            FillFromStat(st, &info);
        }
        if (!callback(name, info, user)) {
            break;
        }
    }
    ::closedir(dir);
    return result;
}

Error OsFlush(void*, void* handle) noexcept {
    return handle == nullptr ? Error::InvalidHandle : Error::None;
}

Error OsSync(void*, void* handle) noexcept {
    if (handle == nullptr) {
        return Error::InvalidHandle;
    }
    const int fd = DecodeFd(handle);
    if (fd < 0) {
        return Error::InvalidHandle;
    }
    int result = 0;
    do {
        result = ::fsync(fd);
    } while (result != 0 && ftl::sys::Errno() == ftl::sys::EINTR);
    if (result != 0) {
        return FromErrnoValue(ftl::sys::Errno());
    }
    return Error::None;
}

Error OsTruncate(void*, void* handle, Uint64 size) noexcept {
    if (handle == nullptr) {
        return Error::InvalidHandle;
    }
    if (size > static_cast<Uint64>(ftl::NumericLimits<off_t>::max())) {
        return Error::Overflow;
    }
    const int fd = DecodeFd(handle);
    if (fd < 0) {
        return Error::InvalidHandle;
    }
    int result = 0;
    do {
        result = ::ftruncate(fd, static_cast<off_t>(size));
    } while (result != 0 && ftl::sys::Errno() == ftl::sys::EINTR);
    if (result != 0) {
        return FromErrnoValue(ftl::sys::Errno());
    }
    return Error::None;
}

#endif

FileSystemOps BuildOsOps() noexcept {
    FileSystemOps ops{};
    ops.Backend = nullptr;
    ops.open = &OsOpen;
    ops.close = &OsClose;
    ops.read = &OsRead;
    ops.write = &OsWrite;
    ops.seek = &OsSeek;
    ops.stat = &OsStat;
    ops.unlink = &OsUnlink;
    ops.rename = &OsRename;
    ops.mkdir = &OsMkdir;
    ops.readdir = &OsReaddir;
    ops.flush = &OsFlush;
    ops.sync = &OsSync;
    ops.truncate = &OsTruncate;
    ops.rmdir = &OsRmdir;
    return ops;
}

} // namespace

// ---------------------------------------------------------------------------
// Path
// ---------------------------------------------------------------------------

Path::Path() noexcept : Storage_{}, Length_(0), Valid_(true) {}

Path::Path(const char* text) noexcept : Storage_{}, Length_(0), Valid_(true) {
    if (text == nullptr) {
        Valid_ = false;
        return;
    }
    static_cast<void>(Assign(text, ftl::cstr::Len(text)));
}

Path::Path(const char* text, Size length) noexcept
    : Storage_{}, Length_(0), Valid_(true) {
    if (text == nullptr) {
        Valid_ = false;
        return;
    }
    static_cast<void>(Assign(text, length));
}

bool Path::Assign(const char* text) noexcept {
    if (text == nullptr) {
        Clear();
        Valid_ = false;
        return false;
    }
    return Assign(text, ftl::cstr::Len(text));
}

bool Path::Assign(const char* text, Size length) noexcept {
    if (text == nullptr || length >= Capacity) {
        Clear();
        Valid_ = false;
        return false;
    }
    if (length > 0) {
        ftl::mem::Move(Storage_, text, length);
    }
    Storage_[length] = '\0';
    Length_ = length;
    Valid_ = true;
    return true;
}

void Path::Clear() noexcept {
    Storage_[0] = '\0';
    Length_ = 0;
    Valid_ = true;
}

bool Path::IsAbsolute() const noexcept {
    return Valid_ && IsAbsoluteText(Storage_, Length_);
}

Path Path::Normalize() const noexcept {
    if (!Valid_) {
        return Path(nullptr);
    }
    return NormalizeText(Storage_, Length_);
}

Path Path::Parent() const noexcept {
    return ParentOf(*this);
}

Path Path::Filename() const noexcept {
    return FilenameOf(*this);
}

Path Path::Stem() const noexcept {
    return StemOf(*this);
}

Path Path::Extension() const noexcept {
    return ExtensionOf(*this);
}

Path Path::Join(const Path& child) const noexcept {
    return JoinPaths(*this, child);
}

Path Path::Join(const char* child) const noexcept {
    return JoinPaths(*this, Path(child));
}

bool Path::operator==(const Path& other) const noexcept {
    if (Valid_ != other.Valid_ || Length_ != other.Length_) {
        return false;
    }
    if (Length_ == 0) {
        return true;
    }
    return ftl::mem::Compare(Storage_, other.Storage_, Length_) == 0;
}

Path Normalize(const Path& path) noexcept {
    return path.Normalize();
}

Path Parent(const Path& path) noexcept {
    return path.Parent();
}

Path Filename(const Path& path) noexcept {
    return path.Filename();
}

Path Stem(const Path& path) noexcept {
    return path.Stem();
}

Path Extension(const Path& path) noexcept {
    return path.Extension();
}

Path Join(const Path& base, const Path& child) noexcept {
    return JoinPaths(base, child);
}

const char* ErrorName(Error error) noexcept {
    switch (error) {
        case Error::None:
            return "None";
        case Error::InvalidArgument:
            return "InvalidArgument";
        case Error::InvalidHandle:
            return "InvalidHandle";
        case Error::NotFound:
            return "NotFound";
        case Error::AlreadyExists:
            return "AlreadyExists";
        case Error::PermissionDenied:
            return "PermissionDenied";
        case Error::IsDirectory:
            return "IsDirectory";
        case Error::NotDirectory:
            return "NotDirectory";
        case Error::DirectoryNotEmpty:
            return "DirectoryNotEmpty";
        case Error::NoSpace:
            return "NoSpace";
        case Error::ReadOnly:
            return "ReadOnly";
        case Error::TooManyOpenFiles:
            return "TooManyOpenFiles";
        case Error::NameTooLong:
            return "NameTooLong";
        case Error::IoError:
            return "IoError";
        case Error::NoMemory:
            return "NoMemory";
        case Error::Busy:
            return "Busy";
        case Error::CrossDevice:
            return "CrossDevice";
        case Error::Unsupported:
            return "Unsupported";
        case Error::EndOfFile:
            return "EndOfFile";
        case Error::BufferTooSmall:
            return "BufferTooSmall";
        case Error::OutOfRange:
            return "OutOfRange";
        case Error::EmptyFile:
            return "EmptyFile";
        case Error::Overflow:
            return "Overflow";
        case Error::Interrupted:
            return "Interrupted";
        case Error::WouldBlock:
            return "WouldBlock";
        case Error::TooManyLinks:
            return "TooManyLinks";
    }
    return "Unknown";
}

const FileSystemOps& OsFileSystemOps() noexcept {
    static const FileSystemOps ops = BuildOsOps();
    return ops;
}

// ---------------------------------------------------------------------------
// File
// ---------------------------------------------------------------------------

File::File() noexcept
    : Ops_{},
      Handle_(nullptr),
      Open_(false),
      OsBacked_(false),
      LastError_(Error::None) {}

File::~File() noexcept {
    if (Open_) {
        static_cast<void>(Close());
    }
}

File::File(File&& other) noexcept
    : Ops_(other.Ops_),
      Handle_(other.Handle_),
      Open_(other.Open_),
      OsBacked_(other.OsBacked_),
      LastError_(other.LastError_) {
    other.ResetState();
}

File& File::operator=(File&& other) noexcept {
    if (this != &other) {
        if (Open_) {
            static_cast<void>(Close());
        }
        Ops_ = other.Ops_;
        Handle_ = other.Handle_;
        Open_ = other.Open_;
        OsBacked_ = other.OsBacked_;
        LastError_ = other.LastError_;
        other.ResetState();
    }
    return *this;
}

void File::ResetState() noexcept {
    Ops_ = FileSystemOps{};
    Handle_ = nullptr;
    Open_ = false;
    OsBacked_ = false;
    LastError_ = Error::None;
}

Error File::Open(const char* path, OpenMode mode) noexcept {
    return OpenWith(FileSystem::Default().Ops(), path, mode);
}

Error File::Open(const FileSystem& fs, const char* path, OpenMode mode) noexcept {
    return OpenWith(fs.Ops(), path, mode);
}

Error File::OpenWith(const FileSystemOps& ops, const char* path,
                     OpenMode mode) noexcept {
    if (Open_) {
        static_cast<void>(Close());
    }
    LastError_ = Error::None;
    if (path == nullptr || ops.open == nullptr) {
        LastError_ = Error::InvalidArgument;
        return LastError_;
    }
    void* handle = nullptr;
    const Error result = ops.open(ops.Backend, path, mode, &handle);
    if (result != Error::None) {
        LastError_ = result;
        Handle_ = nullptr;
        Open_ = false;
        OsBacked_ = false;
        Ops_ = FileSystemOps{};
        return result;
    }
    Ops_ = ops;
    Handle_ = handle;
    Open_ = true;
    const FileSystemOps& os = OsFileSystemOps();
    OsBacked_ = ops.open == os.open && ops.close == os.close &&
                ops.read == os.read && ops.write == os.write &&
                ops.seek == os.seek;
    LastError_ = Error::None;
    return Error::None;
}

Error File::Close() noexcept {
    if (!Open_) {
        LastError_ = Error::None;
        return Error::None;
    }
    Error result = Error::None;
    if (Ops_.close != nullptr) {
        result = Ops_.close(Ops_.Backend, Handle_);
    } else {
        result = Error::Unsupported;
    }
    Handle_ = nullptr;
    Open_ = false;
    OsBacked_ = false;
    Ops_ = FileSystemOps{};
    LastError_ = result;
    return result;
}

int File::NativeFd() const noexcept {
    if (!Open_ || !OsBacked_ || Handle_ == nullptr) {
        return -1;
    }
    const int fd = DecodeFd(Handle_);
    return fd >= 0 ? fd : -1;
}

Error File::ReadSome(void* buffer, ftl::Size capacity,
                     ftl::Size* outRead) noexcept {
    if (outRead != nullptr) {
        *outRead = 0;
    }
    if (!Open_) {
        LastError_ = Error::InvalidHandle;
        return LastError_;
    }
    if (Ops_.read == nullptr) {
        LastError_ = Error::Unsupported;
        return LastError_;
    }
    if (outRead == nullptr) {
        LastError_ = Error::InvalidArgument;
        return LastError_;
    }
    if (capacity > 0 && buffer == nullptr) {
        LastError_ = Error::InvalidArgument;
        return LastError_;
    }
    if (capacity == 0) {
        LastError_ = Error::None;
        return Error::None;
    }
    ftl::Size got = 0;
    const Error result =
        Ops_.read(Ops_.Backend, Handle_, buffer, capacity, &got);
    if (got > capacity) {
        got = capacity;
    }
    *outRead = got;
    LastError_ = result;
    return result;
}

Error File::Read(void* buffer, ftl::Size capacity,
                 ftl::Size* outRead) noexcept {
    if (outRead != nullptr) {
        *outRead = 0;
    }
    if (!Open_) {
        LastError_ = Error::InvalidHandle;
        return LastError_;
    }
    if (Ops_.read == nullptr) {
        LastError_ = Error::Unsupported;
        return LastError_;
    }
    if (capacity > 0 && buffer == nullptr) {
        LastError_ = Error::InvalidArgument;
        return LastError_;
    }
    ftl::Size total = 0;
    unsigned char* destination = static_cast<unsigned char*>(buffer);
    while (total < capacity) {
        ftl::Size got = 0;
        const Error result =
            ReadSome(destination + total, capacity - total, &got);
        total += got;
        if (result != Error::None) {
            if (outRead != nullptr) {
                *outRead = total;
            }
            return result;
        }
        if (got == 0) {
            break;
        }
    }
    if (outRead != nullptr) {
        *outRead = total;
    }
    LastError_ = Error::None;
    return Error::None;
}

Error File::ReadExact(void* buffer, ftl::Size size) noexcept {
    if (!Open_) {
        LastError_ = Error::InvalidHandle;
        return LastError_;
    }
    if (size == 0) {
        LastError_ = Error::None;
        return Error::None;
    }
    ftl::Size got = 0;
    const Error result = Read(buffer, size, &got);
    if (result != Error::None) {
        return result;
    }
    if (got != size) {
        LastError_ = Error::EndOfFile;
        return LastError_;
    }
    return Error::None;
}

Error File::Write(const void* buffer, ftl::Size size,
                  ftl::Size* outWritten) noexcept {
    if (outWritten != nullptr) {
        *outWritten = 0;
    }
    if (!Open_) {
        LastError_ = Error::InvalidHandle;
        return LastError_;
    }
    if (Ops_.write == nullptr) {
        LastError_ = Error::Unsupported;
        return LastError_;
    }
    if (size > 0 && buffer == nullptr) {
        LastError_ = Error::InvalidArgument;
        return LastError_;
    }
    const unsigned char* source = static_cast<const unsigned char*>(buffer);
    ftl::Size total = 0;
    while (total < size) {
        ftl::Size written = 0;
        const Error result = Ops_.write(Ops_.Backend, Handle_, source + total,
                                        size - total, &written);
        if (written > size - total) {
            written = size - total;
        }
        total += written;
        if (result != Error::None) {
            if (outWritten != nullptr) {
                *outWritten = total;
            }
            LastError_ = result;
            return result;
        }
        if (written == 0) {
            if (outWritten != nullptr) {
                *outWritten = total;
            }
            LastError_ = Error::IoError;
            return LastError_;
        }
    }
    if (outWritten != nullptr) {
        *outWritten = total;
    }
    LastError_ = Error::None;
    return Error::None;
}

Error File::Seek(Int64 offset, SeekOrigin origin, Uint64* outPosition) noexcept {
    if (!Open_) {
        LastError_ = Error::InvalidHandle;
        return LastError_;
    }
    if (Ops_.seek == nullptr) {
        LastError_ = Error::Unsupported;
        return LastError_;
    }
    if (origin == SeekOrigin::Begin && offset < 0) {
        LastError_ = Error::InvalidArgument;
        return LastError_;
    }
    Uint64 position = 0;
    const Error result =
        Ops_.seek(Ops_.Backend, Handle_, offset, origin, &position);
    if (result == Error::None && outPosition != nullptr) {
        *outPosition = position;
    }
    LastError_ = result;
    return result;
}

Error File::Tell(Uint64* outPosition) noexcept {
    if (outPosition == nullptr) {
        LastError_ = Error::InvalidArgument;
        return LastError_;
    }
    if (!Open_) {
        LastError_ = Error::InvalidHandle;
        return LastError_;
    }
    if (Ops_.seek == nullptr) {
        LastError_ = Error::Unsupported;
        return LastError_;
    }
    Uint64 position = 0;
    const Error result =
        Ops_.seek(Ops_.Backend, Handle_, 0, SeekOrigin::Current, &position);
    if (result == Error::None) {
        *outPosition = position;
    }
    LastError_ = result;
    return result;
}

Error File::Size(Uint64* outSize) noexcept {
    if (outSize == nullptr) {
        LastError_ = Error::InvalidArgument;
        return LastError_;
    }
    if (!Open_) {
        LastError_ = Error::InvalidHandle;
        return LastError_;
    }
    Uint64 current = 0;
    const Error tellResult = Tell(&current);
    if (tellResult != Error::None) {
        return tellResult;
    }
    Uint64 end = 0;
    const Error endResult = Seek(0, SeekOrigin::End, &end);
    if (endResult != Error::None) {
        return endResult;
    }
    if (current > static_cast<Uint64>(ftl::NumericLimits<Int64>::max())) {
        LastError_ = Error::Overflow;
        return LastError_;
    }
    const Error restoreResult =
        Seek(static_cast<Int64>(current), SeekOrigin::Begin);
    if (restoreResult != Error::None) {
        return restoreResult;
    }
    *outSize = end;
    LastError_ = Error::None;
    return Error::None;
}

Error File::Flush() noexcept {
    if (!Open_) {
        LastError_ = Error::InvalidHandle;
        return LastError_;
    }
    if (Ops_.flush == nullptr) {
        LastError_ = Error::None;
        return Error::None;
    }
    const Error result = Ops_.flush(Ops_.Backend, Handle_);
    LastError_ = result;
    return result;
}

Error File::Sync() noexcept {
    if (!Open_) {
        LastError_ = Error::InvalidHandle;
        return LastError_;
    }
    if (Ops_.sync == nullptr) {
        LastError_ = Error::None;
        return Error::None;
    }
    const Error result = Ops_.sync(Ops_.Backend, Handle_);
    LastError_ = result;
    return result;
}

Error File::Truncate(Uint64 size) noexcept {
    if (!Open_) {
        LastError_ = Error::InvalidHandle;
        return LastError_;
    }
    if (Ops_.truncate == nullptr) {
        LastError_ = Error::Unsupported;
        return LastError_;
    }
    const Error result = Ops_.truncate(Ops_.Backend, Handle_, size);
    LastError_ = result;
    return result;
}

// ---------------------------------------------------------------------------
// FileSystem
// ---------------------------------------------------------------------------

FileSystem::FileSystem() noexcept : Ops_(OsFileSystemOps()) {}

FileSystem::FileSystem(const FileSystemOps& ops) noexcept : Ops_(ops) {}

const FileSystemOps& FileSystem::OsOps() noexcept {
    return OsFileSystemOps();
}

FileSystem& FileSystem::Default() noexcept {
    static FileSystem instance;
    return instance;
}

void FileSystem::InstallDefault(const FileSystemOps& ops) noexcept {
    if (ops.open == nullptr) {
        Default().Install(OsFileSystemOps());
        return;
    }
    Default().Install(ops);
}

void FileSystem::ResetDefault() noexcept {
    Default().Install(OsFileSystemOps());
}

void FileSystem::Install(const FileSystemOps& ops) noexcept {
    Ops_ = ops;
}

bool FileSystem::IsOsBacked() const noexcept {
    const FileSystemOps& os = OsFileSystemOps();
    return Ops_.open == os.open && Ops_.close == os.close &&
           Ops_.read == os.read && Ops_.write == os.write &&
           Ops_.seek == os.seek;
}

File FileSystem::Open(const char* path, OpenMode mode) const noexcept {
    File file;
    static_cast<void>(OpenFile(path, mode, &file));
    return file;
}

Error FileSystem::OpenFile(const char* path, OpenMode mode,
                           File* outFile) const noexcept {
    if (outFile == nullptr) {
        return Error::InvalidArgument;
    }
    return outFile->Open(*this, path, mode);
}

Error FileSystem::Stat(const char* path, FileStat* outStat) const noexcept {
    if (path == nullptr || outStat == nullptr) {
        return Error::InvalidArgument;
    }
    if (Ops_.stat == nullptr) {
        return Error::Unsupported;
    }
    *outStat = FileStat{};
    return Ops_.stat(Ops_.Backend, path, outStat);
}

Error FileSystem::Unlink(const char* path) const noexcept {
    if (path == nullptr) {
        return Error::InvalidArgument;
    }
    if (Ops_.unlink == nullptr) {
        return Error::Unsupported;
    }
    return Ops_.unlink(Ops_.Backend, path);
}

#pragma push_macro("RemoveDirectory")
#undef RemoveDirectory
Error FileSystem::RemoveDirectory(const char* path) const noexcept {
    if (path == nullptr) {
        return Error::InvalidArgument;
    }
    if (Ops_.rmdir == nullptr) {
        return Error::Unsupported;
    }
    return Ops_.rmdir(Ops_.Backend, path);
}
#pragma pop_macro("RemoveDirectory")

Error FileSystem::Rename(const char* from, const char* to) const noexcept {
    if (from == nullptr || to == nullptr) {
        return Error::InvalidArgument;
    }
    if (Ops_.rename == nullptr) {
        return Error::Unsupported;
    }
    return Ops_.rename(Ops_.Backend, from, to);
}

Error FileSystem::Mkdir(const char* path) const noexcept {
    if (path == nullptr) {
        return Error::InvalidArgument;
    }
    if (Ops_.mkdir == nullptr) {
        return Error::Unsupported;
    }
    return Ops_.mkdir(Ops_.Backend, path);
}

Error FileSystem::ListDirectory(const char* path, ReaddirCallback callback,
                                void* user) const noexcept {
    if (path == nullptr || callback == nullptr) {
        return Error::InvalidArgument;
    }
    if (Ops_.readdir == nullptr) {
        return Error::Unsupported;
    }
    return Ops_.readdir(Ops_.Backend, path, callback, user);
}

Error FileSystem::ReadFile(const char* path, void* buffer, Size capacity,
                           Size* outRead) const noexcept {
    if (outRead != nullptr) {
        *outRead = 0;
    }
    if (path == nullptr || (capacity > 0 && buffer == nullptr)) {
        return Error::InvalidArgument;
    }
    File file;
    Error result = file.Open(*this, path, OpenMode::Read);
    if (result != Error::None) {
        return result;
    }
    Size total = 0;
    if (capacity > 0) {
        result = file.Read(buffer, capacity, &total);
        if (result != Error::None) {
            static_cast<void>(file.Close());
            if (outRead != nullptr) {
                *outRead = total;
            }
            return result;
        }
    }
    bool tooSmall = false;
    if (total == capacity) {
        unsigned char extra = 0;
        Size extraRead = 0;
        const Error extraError = file.Read(&extra, 1, &extraRead);
        if (extraError != Error::None) {
            static_cast<void>(file.Close());
            if (outRead != nullptr) {
                *outRead = total;
            }
            return extraError;
        }
        tooSmall = extraRead != 0;
    }
    const Error closeError = file.Close();
    if (outRead != nullptr) {
        *outRead = total;
    }
    if (tooSmall) {
        return Error::BufferTooSmall;
    }
    return closeError;
}

Error FileSystem::WriteFile(const char* path, const void* data,
                            Size size) const noexcept {
    if (path == nullptr || (size > 0 && data == nullptr)) {
        return Error::InvalidArgument;
    }
    File file;
    Error result = file.Open(*this, path, OpenMode::WriteCreate);
    if (result != Error::None) {
        return result;
    }
    if (size > 0) {
        Size written = 0;
        result = file.Write(data, size, &written);
    }
    const Error closeError = file.Close();
    return result != Error::None ? result : closeError;
}

Error FileSystem::Truncate(const char* path, Uint64 size) const noexcept {
    if (path == nullptr) {
        return Error::InvalidArgument;
    }
    File file;
    Error result = file.Open(*this, path, OpenMode::ReadWrite);
    if (result != Error::None) {
        return result;
    }
    result = file.Truncate(size);
    const Error closeError = file.Close();
    return result != Error::None ? result : closeError;
}

} // namespace fs
} // namespace ftl
