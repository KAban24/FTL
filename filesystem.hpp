#pragma once

// Bounds-safe paths, files, and pluggable filesystem backends.
// Безопасные пути, файлы и подключаемые бэкенды файловой системы.

#include "types.hpp"

#include "types.hpp"
#include "traits.hpp"

namespace ftl {
namespace fs {

inline constexpr Size kMaxPathLength = 4096;

// Fixed-capacity, always NUL-terminated path value.
// Путь фиксированной ёмкости, всегда с завершающим NUL.
class Path {
public:
    static constexpr Size Capacity = kMaxPathLength;

    Path() noexcept;
    Path(const char* text) noexcept;
    Path(const char* text, Size length) noexcept;

    [[nodiscard]] const char* Data() const noexcept { return Storage_; }
    [[nodiscard]] const char* c_str() const noexcept { return Storage_; }
    [[nodiscard]] Size Length() const noexcept { return Length_; }
    [[nodiscard]] bool Empty() const noexcept { return Length_ == 0; }
    [[nodiscard]] bool IsValid() const noexcept { return Valid_; }
    [[nodiscard]] bool IsAbsolute() const noexcept;
    explicit operator bool() const noexcept { return Valid_ && Length_ != 0; }

    void Clear() noexcept;
    bool Assign(const char* text) noexcept;
    bool Assign(const char* text, Size length) noexcept;

    [[nodiscard]] Path Normalize() const noexcept;
    [[nodiscard]] Path Parent() const noexcept;
    [[nodiscard]] Path Filename() const noexcept;
    [[nodiscard]] Path Stem() const noexcept;
    [[nodiscard]] Path Extension() const noexcept;
    [[nodiscard]] Path Join(const Path& child) const noexcept;
    [[nodiscard]] Path Join(const char* child) const noexcept;

    bool operator==(const Path& other) const noexcept;
    bool operator!=(const Path& other) const noexcept {
        return !(*this == other);
    }

private:
    char Storage_[kMaxPathLength];
    Size Length_;
    bool Valid_;
};

[[nodiscard]] Path Normalize(const Path& path) noexcept;
[[nodiscard]] Path Parent(const Path& path) noexcept;
[[nodiscard]] Path Filename(const Path& path) noexcept;
[[nodiscard]] Path Stem(const Path& path) noexcept;
[[nodiscard]] Path Extension(const Path& path) noexcept;
[[nodiscard]] Path Join(const Path& base, const Path& child) noexcept;

// Short aliases for call sites that prefer filesystem-style names.
// Короткие псевдонимы в стиле ftl::fs.
[[nodiscard]] inline Path normalize(const Path& path) noexcept {
    return Normalize(path);
}
[[nodiscard]] inline Path parent(const Path& path) noexcept {
    return Parent(path);
}
[[nodiscard]] inline Path filename(const Path& path) noexcept {
    return Filename(path);
}
[[nodiscard]] inline Path stem(const Path& path) noexcept {
    return Stem(path);
}
[[nodiscard]] inline Path extension(const Path& path) noexcept {
    return Extension(path);
}
[[nodiscard]] inline Path join(const Path& base, const Path& child) noexcept {
    return Join(base, child);
}

enum class Error : Uint32 {
    None = 0,
    InvalidArgument,
    InvalidHandle,
    NotFound,
    AlreadyExists,
    PermissionDenied,
    IsDirectory,
    NotDirectory,
    DirectoryNotEmpty,
    NoSpace,
    ReadOnly,
    TooManyOpenFiles,
    NameTooLong,
    IoError,
    NoMemory,
    Busy,
    CrossDevice,
    Unsupported,
    EndOfFile,
    BufferTooSmall,
    OutOfRange,
    EmptyFile,
    Overflow,
    Interrupted,
    WouldBlock,
    TooManyLinks,
};

using FileError = Error;
using FsError = Error;

[[nodiscard]] const char* ErrorName(Error error) noexcept;

[[nodiscard]] inline constexpr bool IsOk(Error error) noexcept {
    return error == Error::None;
}

// Flag set for opening files. Append implies write and create.
// Набор флагов открытия. Append подразумевает запись и создание.
enum class OpenMode : Uint32 {
    None = 0,
    Read = 1u << 0,
    Write = 1u << 1,
    Create = 1u << 2,
    Truncate = 1u << 3,
    Append = 1u << 4,
    Exclusive = 1u << 5,
    ReadWrite = (1u << 0) | (1u << 1),
    WriteCreate = (1u << 1) | (1u << 2) | (1u << 3),
    WriteCreateNew = (1u << 1) | (1u << 2) | (1u << 5),
    AppendOnly = (1u << 1) | (1u << 2) | (1u << 4),
};

[[nodiscard]] inline constexpr OpenMode operator|(OpenMode lhs,
                                                  OpenMode rhs) noexcept {
    return static_cast<OpenMode>(static_cast<Uint32>(lhs) |
                                 static_cast<Uint32>(rhs));
}

[[nodiscard]] inline constexpr OpenMode operator&(OpenMode lhs,
                                                  OpenMode rhs) noexcept {
    return static_cast<OpenMode>(static_cast<Uint32>(lhs) &
                                 static_cast<Uint32>(rhs));
}

[[nodiscard]] inline constexpr bool HasFlag(OpenMode value,
                                              OpenMode flag) noexcept {
    const Uint32 raw = static_cast<Uint32>(value);
    const Uint32 mask = static_cast<Uint32>(flag);
    return (raw & mask) == mask;
}

enum class SeekOrigin : Uint8 {
    Begin = 0,
    Current = 1,
    End = 2,
};

struct FileStat {
    Uint64 Size;
    bool IsDirectory;
    bool IsRegular;
    bool IsSymlink;
    bool ReadOnly;
};

// Return true to continue listing, false to stop early.
// Верни true, чтобы продолжить обход, false — чтобы остановиться.
using ReaddirCallback = bool (*)(const char* name, const FileStat& info,
                                 void* user) noexcept;

// Function-pointer backend table. Optional entries may be null.
// Таблица указателей функций бэкенда. Необязательные поля могут быть null.
struct FileSystemOps {
    void* Backend;

    Error (*open)(void* backend, const char* path, OpenMode mode,
                  void** outHandle) noexcept;
    Error (*close)(void* backend, void* handle) noexcept;
    Error (*read)(void* backend, void* handle, void* buffer, Size capacity,
                  Size* outRead) noexcept;
    Error (*write)(void* backend, void* handle, const void* buffer, Size size,
                   Size* outWritten) noexcept;
    Error (*seek)(void* backend, void* handle, Int64 offset, SeekOrigin origin,
                  Uint64* outPosition) noexcept;
    Error (*stat)(void* backend, const char* path, FileStat* outStat) noexcept;
    Error (*unlink)(void* backend, const char* path) noexcept;
    Error (*rename)(void* backend, const char* from, const char* to) noexcept;
    Error (*mkdir)(void* backend, const char* path) noexcept;
    Error (*readdir)(void* backend, const char* path,
                     ReaddirCallback callback, void* user) noexcept;

    // Optional handle operations; null means harmless no-op for flush/sync
    // and Unsupported for truncate.
    // Необязательные операции; null — no-op для flush/sync и Unsupported
    // для truncate.
    Error (*flush)(void* backend, void* handle) noexcept;
    Error (*sync)(void* backend, void* handle) noexcept;
    Error (*truncate)(void* backend, void* handle, Uint64 size) noexcept;
    Error (*rmdir)(void* backend, const char* path) noexcept;
};

[[nodiscard]] const FileSystemOps& OsFileSystemOps() noexcept;

class FileSystem;

class File {
public:
    File() noexcept;
    ~File() noexcept;
    File(File&& other) noexcept;
    File& operator=(File&& other) noexcept;
    File(const File&) = delete;
    File& operator=(const File&) = delete;

    Error Open(const char* path,
               OpenMode mode = OpenMode::Read) noexcept;
    Error Open(const FileSystem& fs, const char* path,
               OpenMode mode = OpenMode::Read) noexcept;
    Error OpenWith(const FileSystemOps& ops, const char* path,
                   OpenMode mode = OpenMode::Read) noexcept;
    Error Close() noexcept;

    [[nodiscard]] bool IsOpen() const noexcept { return Open_; }
    explicit operator bool() const noexcept { return Open_; }
    [[nodiscard]] bool IsOsBacked() const noexcept { return OsBacked_; }
    [[nodiscard]] int NativeFd() const noexcept;
    [[nodiscard]] Error LastError() const noexcept { return LastError_; }
    [[nodiscard]] const FileSystemOps& Ops() const noexcept { return Ops_; }

    // Read fills up to capacity or stops at EOF; Write writes all bytes.
    // Чтение заполняет буфер до capacity или до EOF; запись пишет всё.
    Error Read(void* buffer, ftl::Size capacity,
               ftl::Size* outRead = nullptr) noexcept;
    Error ReadSome(void* buffer, ftl::Size capacity,
                   ftl::Size* outRead = nullptr) noexcept;
    Error ReadExact(void* buffer, ftl::Size size) noexcept;
    Error Write(const void* buffer, ftl::Size size,
                ftl::Size* outWritten = nullptr) noexcept;
    Error Seek(Int64 offset, SeekOrigin origin = SeekOrigin::Begin,
               Uint64* outPosition = nullptr) noexcept;
    Error Tell(Uint64* outPosition) noexcept;
    Error Size(Uint64* outSize) noexcept;
    Error Flush() noexcept;
    Error Sync() noexcept;
    Error Truncate(Uint64 size) noexcept;

private:
    friend class FileSystem;
    void ResetState() noexcept;

    FileSystemOps Ops_;
    void* Handle_;
    bool Open_;
    bool OsBacked_;
    Error LastError_;
};

namespace detail {

template <typename Fn>
bool ListDirectoryThunk(const char* name, const FileStat& info,
                        void* user) noexcept {
    Fn& function = *static_cast<Fn*>(user);
    if constexpr (ftl::IsVoidV<
                      ftl::InvokeResultT<Fn&, const char*, const FileStat&>>) {
        function(name, info);
        return true;
    } else {
        return static_cast<bool>(function(name, info));
    }
}

} // namespace detail

class FileSystem {
public:
    FileSystem() noexcept;
    explicit FileSystem(const FileSystemOps& ops) noexcept;
    FileSystem(const FileSystem&) noexcept = default;
    FileSystem& operator=(const FileSystem&) noexcept = default;

    // Free helpers use the installed default backend. InstallDefault with a
    // null open hook restores the OS backend; swapping backends is not
    // thread-safe while other threads use the default instance.
    // Свободные функции используют установленный по умолчанию бэкенд.
    // InstallDefault с null open возвращает OS-бэкенд; подмена не
    // потокобезопасна при одновременном использовании другими потоками.
    [[nodiscard]] static const FileSystemOps& OsOps() noexcept;
    [[nodiscard]] static FileSystem& Default() noexcept;
    static void InstallDefault(const FileSystemOps& ops) noexcept;
    static void ResetDefault() noexcept;

    void Install(const FileSystemOps& ops) noexcept;
    [[nodiscard]] const FileSystemOps& Ops() const noexcept { return Ops_; }
    [[nodiscard]] bool IsOsBacked() const noexcept;

    [[nodiscard]] File Open(const char* path,
                            OpenMode mode = OpenMode::Read) const noexcept;
    Error Open(const char* path, OpenMode mode, File* outFile) const noexcept {
        return OpenFile(path, mode, outFile);
    }
    Error OpenFile(const char* path, OpenMode mode,
                   File* outFile) const noexcept;

    Error Stat(const char* path, FileStat* outStat) const noexcept;
    Error Unlink(const char* path) const noexcept;
    Error Remove(const char* path) const noexcept { return Unlink(path); }
    Error RemoveDirectory(const char* path) const noexcept;
    Error Rename(const char* from, const char* to) const noexcept;
    Error Mkdir(const char* path) const noexcept;
    Error ListDirectory(const char* path, ReaddirCallback callback,
                        void* user) const noexcept;
    Error Readdir(const char* path, ReaddirCallback callback,
                  void* user) const noexcept {
        return ListDirectory(path, callback, user);
    }

    template <typename Visitor>
    Error ListDirectory(const char* path, Visitor&& visitor) const noexcept {
        using Fn = ftl::RemoveCvT<ftl::RemoveReferenceT<Visitor>>;
        Fn* function = const_cast<Fn*>(&visitor);
        return ListDirectory(path, &detail::ListDirectoryThunk<Fn>,
                             static_cast<void*>(function));
    }

    Error ReadFile(const char* path, void* buffer, Size capacity,
                   Size* outRead = nullptr) const noexcept;
    Error WriteFile(const char* path, const void* data,
                    Size size) const noexcept;
    Error Truncate(const char* path, Uint64 size) const noexcept;

private:
    FileSystemOps Ops_;
};

[[nodiscard]] inline File OpenFile(const char* path,
                                   OpenMode mode = OpenMode::Read) noexcept {
    return FileSystem::Default().Open(path, mode);
}

[[nodiscard]] inline Error ReadFile(const char* path, void* buffer,
                                    Size capacity,
                                    Size* outRead = nullptr) noexcept {
    return FileSystem::Default().ReadFile(path, buffer, capacity, outRead);
}

[[nodiscard]] inline Error WriteFile(const char* path, const void* data,
                                     Size size) noexcept {
    return FileSystem::Default().WriteFile(path, data, size);
}

[[nodiscard]] inline Error Stat(const char* path, FileStat* outStat) noexcept {
    return FileSystem::Default().Stat(path, outStat);
}

[[nodiscard]] inline Error Unlink(const char* path) noexcept {
    return FileSystem::Default().Unlink(path);
}

[[nodiscard]] inline Error Remove(const char* path) noexcept {
    return FileSystem::Default().Unlink(path);
}

[[nodiscard]] inline Error RemoveDirectory(const char* path) noexcept {
    return FileSystem::Default().RemoveDirectory(path);
}

[[nodiscard]] inline Error Rename(const char* from, const char* to) noexcept {
    return FileSystem::Default().Rename(from, to);
}

[[nodiscard]] inline Error Mkdir(const char* path) noexcept {
    return FileSystem::Default().Mkdir(path);
}

[[nodiscard]] inline Error ListDirectory(const char* path,
                                         ReaddirCallback callback,
                                         void* user) noexcept {
    return FileSystem::Default().ListDirectory(path, callback, user);
}

template <typename Visitor>
[[nodiscard]] inline Error ListDirectory(const char* path,
                                         Visitor&& visitor) noexcept {
    return FileSystem::Default().ListDirectory(
        path, static_cast<Visitor&&>(visitor));
}

[[nodiscard]] inline Error read_file(const char* path, void* buffer,
                                     Size capacity,
                                     Size* outRead = nullptr) noexcept {
    return ReadFile(path, buffer, capacity, outRead);
}

[[nodiscard]] inline Error write_file(const char* path, const void* data,
                                      Size size) noexcept {
    return WriteFile(path, data, size);
}

} // namespace fs
} // namespace ftl
