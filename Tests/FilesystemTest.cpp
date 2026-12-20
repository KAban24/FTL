#include "filesystem.hpp"
#include "mmap.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <utility>

#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

namespace {

using namespace ftl::fs;
using ftl::Int64;
using ftl::Size;
using ftl::Uint8;
using ftl::Uint32;
using ftl::Uint64;

int gChecks = 0;

#define CHECK(condition)                                                        \
    do {                                                                        \
        ++gChecks;                                                              \
        if (!(condition)) {                                                     \
            std::fprintf(stderr, "CHECK failed %s:%d: %s\n", __FILE__, __LINE__, \
                         #condition);                                           \
            std::abort();                                                       \
        }                                                                       \
    } while (false)

char gTempPaths[32][512];
int gTempCount = 0;

const char* NewTempPath(const char* tag) noexcept {
    if (gTempCount >= 32) {
        std::abort();
    }
    char* out = gTempPaths[gTempCount];
#if defined(_WIN32)
    const char* root = std::getenv("TEMP");
    if (root == nullptr || root[0] == '\0') {
        root = ".";
    }
    const long pid = static_cast<long>(::_getpid());
    static_cast<void>(std::snprintf(
        out, sizeof(gTempPaths[0]), "%s\\ftl_fs_%ld_%u_%s", root, pid,
        static_cast<unsigned>(gTempCount), tag));
#else
    const char* root = std::getenv("TMPDIR");
    if (root == nullptr || root[0] == '\0') {
        root = "/tmp";
    }
    const long pid = static_cast<long>(::getpid());
    static_cast<void>(std::snprintf(
        out, sizeof(gTempPaths[0]), "%s/ftl_fs_%ld_%u_%s", root, pid,
        static_cast<unsigned>(gTempCount), tag));
#endif
    ++gTempCount;
    return out;
}

void CleanupTemps() noexcept {
    FileSystem& fs = FileSystem::Default();
    for (int i = 0; i < gTempCount; ++i) {
        static_cast<void>(fs.Unlink(gTempPaths[i]));
        static_cast<void>(fs.RemoveDirectory(gTempPaths[i]));
    }
    gTempCount = 0;
}

void TestPaths() {
    Path empty;
    CHECK(empty.IsValid());
    CHECK(empty.Empty());
    CHECK(std::strcmp(empty.c_str(), "") == 0);
    CHECK(!empty.IsAbsolute());

    Path path("a/b/c.txt");
    CHECK(path.IsValid());
    CHECK(!path.Empty());
    CHECK(path.Length() == 9);
    CHECK(std::strcmp(path.Filename().c_str(), "c.txt") == 0);
    CHECK(std::strcmp(path.Stem().c_str(), "c") == 0);
    CHECK(std::strcmp(path.Extension().c_str(), ".txt") == 0);
    CHECK(std::strcmp(path.Parent().c_str(), "a/b") == 0);
    CHECK(path == Path("a/b/c.txt"));
    CHECK(path != Path("a/b/d.txt"));

    CHECK(std::strcmp(Parent("a/b/").c_str(), "a") == 0);
    CHECK(std::strcmp(Parent("a").c_str(), "") == 0);
    CHECK(std::strcmp(Parent("/a").c_str(), "/") == 0);
    CHECK(std::strcmp(Parent("/").c_str(), "/") == 0);
    CHECK(std::strcmp(Parent("C:/x/y").c_str(), "C:/x") == 0);
    CHECK(std::strcmp(Parent("C:/x").c_str(), "C:/") == 0);
    CHECK(std::strcmp(Parent("C:/").c_str(), "C:/") == 0);

    CHECK(std::strcmp(Filename("a/b/").c_str(), "b") == 0);
    CHECK(std::strcmp(Filename("/").c_str(), "") == 0);
    CHECK(std::strcmp(Filename("/a").c_str(), "a") == 0);
    CHECK(std::strcmp(Filename("a\\b\\c").c_str(), "c") == 0);
    CHECK(std::strcmp(Extension("archive.tar.gz").c_str(), ".gz") == 0);
    CHECK(std::strcmp(Stem("archive.tar.gz").c_str(), "archive.tar") == 0);
    CHECK(std::strcmp(Extension(".bashrc").c_str(), "") == 0);
    CHECK(std::strcmp(Stem(".bashrc").c_str(), ".bashrc") == 0);
    CHECK(std::strcmp(Extension("foo.").c_str(), ".") == 0);
    CHECK(std::strcmp(Stem("foo.").c_str(), "foo") == 0);
    CHECK(std::strcmp(Extension("..").c_str(), "") == 0);
    CHECK(std::strcmp(Filename("/a/b/").c_str(), "b") == 0);

    CHECK(Join(Path("a"), Path("b")) == Path("a/b"));
    CHECK(Join("a/", "b") == Path("a/b"));
    CHECK(Join("/", "a") == Path("/a"));
    CHECK(Join("a", "/b") == Path("/b"));
    CHECK(Join("", "a") == Path("a"));
    CHECK(Join("a", "") == Path("a"));
    CHECK(Join("C:/x", "D:/y") == Path("D:/y"));
    CHECK(Join("C:/x", "y") == Path("C:/x/y"));
    CHECK(Join("a\\", "b") == Path("a/b"));
    CHECK(Path("a").Join("b") == Path("a/b"));
    CHECK(Path("a").Join(Path("b/c")) == Path("a/b/c"));

    CHECK(Normalize("") == Path(""));
    CHECK(Normalize(".") == Path("."));
    CHECK(Normalize("./") == Path("."));
    CHECK(Normalize("a/./b") == Path("a/b"));
    CHECK(Normalize("a//b/") == Path("a/b"));
    CHECK(Normalize("a/b/../c") == Path("a/c"));
    CHECK(Normalize("a/../../b") == Path("../b"));
    CHECK(Normalize("/a/../../b") == Path("/b"));
    CHECK(Normalize("/") == Path("/"));
    CHECK(Normalize("///") == Path("/"));
    CHECK(Normalize("../../x") == Path("../../x"));
    CHECK(Normalize("a/..") == Path("."));
    CHECK(Normalize("a/b/..") == Path("a"));
    CHECK(Normalize("C:\\a\\..\\b") == Path("C:/b"));
    CHECK(Normalize("C:/a/../../b") == Path("C:/b"));
    CHECK(Normalize("//srv//share/../x") == Path("//srv/x"));
    CHECK(Normalize("..") == Path(".."));
    CHECK(Normalize("a/.../b") == Path("a/.../b"));

    CHECK(Path("/a").IsAbsolute());
    CHECK(Path("\\a").IsAbsolute());
    CHECK(Path("C:/a").IsAbsolute());
    CHECK(Path("C:\\a").IsAbsolute());
    CHECK(Path("//srv/share").IsAbsolute());
    CHECK(!Path("a/b").IsAbsolute());
    CHECK(!Path("C:foo").IsAbsolute());

    Path mutablePath;
    CHECK(mutablePath.Assign("abc"));
    CHECK(mutablePath == Path("abc"));
    CHECK(mutablePath.Length() == 3);
    mutablePath.Clear();
    CHECK(mutablePath.IsValid() && mutablePath.Empty());

    Path nullPath(nullptr);
    CHECK(!nullPath.IsValid());
    CHECK(!nullPath.IsAbsolute());
    CHECK(nullPath.Parent() == nullPath);
    CHECK(!Path(nullptr, 0).IsValid());

    char huge[Path::Capacity + 8];
    std::memset(huge, 'a', sizeof(huge));
    huge[sizeof(huge) - 1] = '\0';
    Path overlong(huge);
    CHECK(!overlong.IsValid());
    CHECK(overlong.Empty());
    CHECK(!Join(overlong, "x").IsValid());
    CHECK(!Normalize(overlong).IsValid());

    char base[3001];
    char child[2000];
    std::memset(base, 'b', sizeof(base) - 1);
    base[sizeof(base) - 1] = '\0';
    std::memset(child, 'c', sizeof(child) - 1);
    child[sizeof(child) - 1] = '\0';
    CHECK(Path(base).IsValid());
    CHECK(Path(child).IsValid());
    CHECK(!Join(base, child).IsValid());
    CHECK(!Path(base).Join(child).IsValid());

    CHECK(std::strcmp(ErrorName(Error::None), "None") == 0);
    CHECK(std::strcmp(ErrorName(Error::NotFound), "NotFound") == 0);
    CHECK(std::strcmp(ErrorName(Error::EmptyFile), "EmptyFile") == 0);
    CHECK(IsOk(Error::None));
    CHECK(!IsOk(Error::IoError));
}

void TestOsFiles() {
    const char* fileA = NewTempPath("a.bin");
    const char* fileB = NewTempPath("b.bin");
    const char* fileC = NewTempPath("c.bin");
    const char* missing = NewTempPath("missing.bin");
    const char* dir = NewTempPath("dir");
    const char* dirRenamed = NewTempPath("dir_renamed");

    File closed;
    CHECK(!closed.IsOpen());
    CHECK(!closed);
    CHECK(closed.NativeFd() == -1);
    char byte = 0;
    CHECK(closed.Read(&byte, 1) == Error::InvalidHandle);
    CHECK(closed.Write(&byte, 1) == Error::InvalidHandle);
    CHECK(closed.Seek(0) == Error::InvalidHandle);
    CHECK(closed.Close() == Error::None);

    File file;
    CHECK(file.Open(missing, OpenMode::Read) == Error::NotFound);
    CHECK(!file.IsOpen());
    CHECK(file.Open(nullptr) == Error::InvalidArgument);
    CHECK(file.Open(fileA, OpenMode::None) == Error::InvalidArgument);

    CHECK(file.Open(fileA, OpenMode::ReadWrite | OpenMode::Create |
                              OpenMode::Truncate) == Error::None);
    CHECK(file.IsOpen());
    CHECK(file.IsOsBacked());
    CHECK(file.NativeFd() >= 0);
    const char* helloWorld = "hello world";
    Size written = 0;
    CHECK(file.Write(helloWorld, 11, &written) == Error::None);
    CHECK(written == 11);
    CHECK(file.Flush() == Error::None);
    CHECK(file.Sync() == Error::None);
    Uint64 position = 0;
    CHECK(file.Tell(&position) == Error::None);
    CHECK(position == 11);
    CHECK(file.Seek(0, SeekOrigin::Begin, &position) == Error::None);
    CHECK(position == 0);

    char buffer[32] = {};
    Size got = 0;
    CHECK(file.Read(buffer, 5, &got) == Error::None);
    CHECK(got == 5);
    CHECK(std::memcmp(buffer, "hello", 5) == 0);
    CHECK(file.Read(buffer, sizeof(buffer), &got) == Error::None);
    CHECK(got == 6);
    CHECK(std::memcmp(buffer, " world", 6) == 0);
    CHECK(file.Read(buffer, 4, &got) == Error::None);
    CHECK(got == 0);
    CHECK(file.Seek(0, SeekOrigin::End, &position) == Error::None);
    CHECK(position == 11);
    CHECK(file.Seek(-5, SeekOrigin::End, &position) == Error::None);
    CHECK(position == 6);
    CHECK(file.Read(buffer, sizeof(buffer), &got) == Error::None);
    CHECK(got == 5 && std::memcmp(buffer, "world", 5) == 0);

    CHECK(file.Seek(3, SeekOrigin::Begin, &position) == Error::None);
    Uint64 size = 0;
    CHECK(file.Size(&size) == Error::None);
    CHECK(size == 11);
    CHECK(file.Tell(&position) == Error::None);
    CHECK(position == 3);

    CHECK(file.Truncate(5) == Error::None);
    CHECK(file.Size(&size) == Error::None);
    CHECK(size == 5);
    CHECK(file.Seek(0) == Error::None);
    CHECK(file.ReadExact(buffer, 5) == Error::None);
    CHECK(std::memcmp(buffer, "hello", 5) == 0);
    CHECK(file.ReadExact(buffer, 1) == Error::EndOfFile);
    CHECK(file.LastError() == Error::EndOfFile);
    CHECK(file.Read(buffer, 0, &got) == Error::None);
    CHECK(got == 0);
    CHECK(file.Write(nullptr, 1) == Error::InvalidArgument);
    CHECK(file.Close() == Error::None);
    CHECK(!file.IsOpen());
    CHECK(file.Close() == Error::None);

    // Append implies create/write and appends at EOF.
    CHECK(file.Open(fileA, OpenMode::WriteCreate) == Error::None);
    CHECK(file.Write("abc", 3) == Error::None);
    CHECK(file.Close() == Error::None);
    CHECK(file.Open(fileA, OpenMode::Append) == Error::None);
    CHECK(file.Write("def", 3) == Error::None);
    CHECK(file.Close() == Error::None);
    char all[16] = {};
    Size readBytes = 0;
    CHECK(ReadFile(fileA, all, sizeof(all), &readBytes) == Error::None);
    CHECK(readBytes == 6);
    CHECK(std::memcmp(all, "abcdef", 6) == 0);

    // Read-only writes fail.
    CHECK(file.Open(fileA, OpenMode::Read) == Error::None);
    CHECK(file.Write("x", 1) == Error::IoError || file.LastError() != Error::None);
    CHECK(file.Close() == Error::None);

    // Exclusive create.
    CHECK(file.Open(fileA, OpenMode::WriteCreateNew) == Error::AlreadyExists);

    // Helpers and stat.
    const char* payload = "payload";
    CHECK(WriteFile(fileB, payload, 7) == Error::None);
    char small[4] = {};
    Size smallRead = 0;
    CHECK(ReadFile(fileB, small, 3, &smallRead) == Error::BufferTooSmall);
    CHECK(smallRead == 3);
    char full[16] = {};
    Size fullRead = 0;
    CHECK(ReadFile(fileB, full, sizeof(full), &fullRead) == Error::None);
    CHECK(fullRead == 7 && std::memcmp(full, "payload", 7) == 0);
    CHECK(ReadFile(fileB, full, 7, &fullRead) == Error::None);
    CHECK(fullRead == 7);

    CHECK(WriteFile(fileC, nullptr, 0) == Error::None);
    Size emptyRead = 99;
    CHECK(ReadFile(fileC, nullptr, 0, &emptyRead) == Error::None);
    CHECK(emptyRead == 0);
    CHECK(ReadFile(fileC, full, sizeof(full), &emptyRead) == Error::None);
    CHECK(emptyRead == 0);
    CHECK(ReadFile(missing, full, sizeof(full)) == Error::NotFound);
    CHECK(ReadFile(nullptr, full, sizeof(full)) == Error::InvalidArgument);
    CHECK(ReadFile(fileB, nullptr, 4) == Error::InvalidArgument);
    CHECK(WriteFile(nullptr, payload, 7) == Error::InvalidArgument);
    CHECK(WriteFile(fileB, nullptr, 1) == Error::InvalidArgument);

    CHECK(FileSystem::Default().Truncate(fileB, 3) == Error::None);
    FileStat stat{};
    CHECK(FileSystem::Default().Stat(fileB, &stat) == Error::None);
    CHECK(stat.Size == 3);
    CHECK(stat.IsRegular);
    CHECK(!stat.IsDirectory);
    CHECK(FileSystem::Default().Stat(fileB, nullptr) == Error::InvalidArgument);
    CHECK(FileSystem::Default().Stat(nullptr, &stat) == Error::InvalidArgument);
    CHECK(FileSystem::Default().Stat(missing, &stat) == Error::NotFound);

    // Moves preserve the open file.
    File movedFrom;
    CHECK(movedFrom.Open(fileB, OpenMode::Read) == Error::None);
    File movedTo(std::move(movedFrom));
    CHECK(!movedFrom.IsOpen());
    CHECK(movedTo.IsOpen());
    CHECK(movedTo.Read(full, sizeof(full), &got) == Error::None);
    CHECK(got == 3 && std::memcmp(full, "pay", 3) == 0);
    File assigned;
    assigned = std::move(movedTo);
    CHECK(!movedTo.IsOpen());
    CHECK(assigned.IsOpen());
    CHECK(assigned.Close() == Error::None);

    // Directories, rename, listing and cleanup through FileSystem.
    FileSystem& fs = FileSystem::Default();
    CHECK(fs.Stat(dir, &stat) == Error::NotFound);
    CHECK(fs.Mkdir(dir) == Error::None);
    CHECK(fs.Mkdir(dir) == Error::AlreadyExists);
    CHECK(fs.Stat(dir, &stat) == Error::None);
    CHECK(stat.IsDirectory && !stat.IsRegular);
    CHECK(fs.Mkdir(nullptr) == Error::InvalidArgument);

    Path dirPath(dir);
    Path childOne = Join(dirPath, "one.txt");
    Path childTwo = Join(dirPath, "two.txt");
    CHECK(childOne.IsValid() && childTwo.IsValid());
    CHECK(WriteFile(childOne.c_str(), "1", 1) == Error::None);
    CHECK(WriteFile(childTwo.c_str(), "22", 2) == Error::None);
    CHECK(fs.RemoveDirectory(dir) == Error::DirectoryNotEmpty);

    int visitorCount = 0;
    bool sawOne = false;
    bool sawTwo = false;
    const Error listError = fs.ListDirectory(
        dir, [&](const char* name, const FileStat& info) noexcept {
            ++visitorCount;
            if (std::strcmp(name, "one.txt") == 0 && info.Size == 1 &&
                info.IsRegular) {
                sawOne = true;
            }
            if (std::strcmp(name, "two.txt") == 0 && info.Size == 2 &&
                info.IsRegular) {
                sawTwo = true;
            }
            return true;
        });
    CHECK(listError == Error::None);
    CHECK(visitorCount == 2 && sawOne && sawTwo);

    int earlyCount = 0;
    CHECK(fs.ListDirectory(
              dir,
              [&](const char* name, const FileStat& info) noexcept {
                  static_cast<void>(name);
                  static_cast<void>(info);
                  ++earlyCount;
                  return false;
              }) == Error::None);
    CHECK(earlyCount == 1);

    CHECK(fs.Unlink(childOne.c_str()) == Error::None);
    CHECK(fs.Unlink(childTwo.c_str()) == Error::None);
    CHECK(fs.Unlink(fileB) == Error::None);
    CHECK(fs.Unlink(fileB) == Error::NotFound);
    CHECK(fs.Rename(fileA, fileB) == Error::None);
    CHECK(fs.Stat(fileA, &stat) == Error::NotFound);
    CHECK(fs.Stat(fileB, &stat) == Error::None);
    CHECK(fs.Rename(fileA, fileB) == Error::NotFound);
    CHECK(fs.Rename(nullptr, fileB) == Error::InvalidArgument);
    CHECK(fs.Rename(dir, dirRenamed) == Error::None);
    CHECK(fs.RemoveDirectory(dirRenamed) == Error::None);
    CHECK(fs.RemoveDirectory(dirRenamed) == Error::NotFound);
    CHECK(fs.Stat(dirRenamed, &stat) == Error::NotFound);

    CHECK(file.Open(dirRenamed, OpenMode::Read) == Error::NotFound);
    CHECK(fs.Stat(fileA, &stat) == Error::NotFound);
}

// ---------------------------------------------------------------------------
// In-memory backend used to exercise FileSystemOps, partial I/O and hooks.
// ---------------------------------------------------------------------------

constexpr int kMemEntries = 24;
constexpr Size kMemEntryPath = 192;
constexpr Size kMemFileCapacity = 8192;

struct MemEntry {
    bool Used;
    bool IsDirectory;
    char Path[kMemEntryPath];
    Uint8 Data[kMemFileCapacity];
    Size Length;
};

struct MemHandle {
    bool Open;
    bool Readable;
    bool Writable;
    bool Append;
    int EntryIndex;
    Uint64 Position;
};

struct MemFs {
    MemEntry Entries[kMemEntries];
    MemHandle Handles[kMemEntries];
    bool ForcePartial;
};

MemFs gMemFs;

void MemFsReset() noexcept {
    std::memset(&gMemFs, 0, sizeof(gMemFs));
}

int MemFind(const MemFs& mem, const char* path) noexcept {
    for (int i = 0; i < kMemEntries; ++i) {
        if (mem.Entries[i].Used &&
            std::strcmp(mem.Entries[i].Path, path) == 0) {
            return i;
        }
    }
    return -1;
}

int MemFindFreeEntry(const MemFs& mem) noexcept {
    for (int i = 0; i < kMemEntries; ++i) {
        if (!mem.Entries[i].Used) {
            return i;
        }
    }
    return -1;
}

int MemFindFreeHandle(const MemFs& mem) noexcept {
    for (int i = 0; i < kMemEntries; ++i) {
        if (!mem.Handles[i].Open) {
            return i;
        }
    }
    return -1;
}

MemHandle* MemGetHandle(void* handle) noexcept {
    if (handle == nullptr) {
        return nullptr;
    }
    return static_cast<MemHandle*>(handle);
}

Error MemOpen(void* backend, const char* path, OpenMode mode,
              void** outHandle) noexcept {
    if (backend == nullptr || path == nullptr || outHandle == nullptr) {
        return Error::InvalidArgument;
    }
    *outHandle = nullptr;
    MemFs& mem = *static_cast<MemFs*>(backend);
    bool readable = HasFlag(mode, OpenMode::Read);
    bool writable = HasFlag(mode, OpenMode::Write);
    const bool append = HasFlag(mode, OpenMode::Append);
    const bool create =
        HasFlag(mode, OpenMode::Create) || append || HasFlag(mode, OpenMode::Exclusive);
    const bool truncate = HasFlag(mode, OpenMode::Truncate);
    const bool exclusive = HasFlag(mode, OpenMode::Exclusive);
    if (append) {
        writable = true;
    }
    if (!readable && !writable) {
        return Error::InvalidArgument;
    }
    if (truncate && !writable) {
        return Error::InvalidArgument;
    }
    const Size pathLength = std::strlen(path);
    if (pathLength >= kMemEntryPath) {
        return Error::NameTooLong;
    }
    int index = MemFind(mem, path);
    if (index >= 0) {
        if (mem.Entries[index].IsDirectory) {
            return Error::IsDirectory;
        }
        if (exclusive) {
            return Error::AlreadyExists;
        }
        if (truncate) {
            mem.Entries[index].Length = 0;
        }
    } else {
        if (!create) {
            return Error::NotFound;
        }
        index = MemFindFreeEntry(mem);
        if (index < 0) {
            return Error::NoSpace;
        }
        MemEntry& entry = mem.Entries[index];
        std::memset(&entry, 0, sizeof(entry));
        entry.Used = true;
        entry.IsDirectory = false;
        std::memcpy(entry.Path, path, pathLength + 1);
    }
    const int handleIndex = MemFindFreeHandle(mem);
    if (handleIndex < 0) {
        return Error::TooManyOpenFiles;
    }
    MemHandle& handle = mem.Handles[handleIndex];
    handle.Open = true;
    handle.Readable = readable;
    handle.Writable = writable;
    handle.Append = append;
    handle.EntryIndex = index;
    handle.Position = append ? mem.Entries[index].Length : 0;
    *outHandle = &handle;
    return Error::None;
}

Error MemClose(void*, void* handle) noexcept {
    MemHandle* state = MemGetHandle(handle);
    if (state == nullptr || !state->Open) {
        return Error::InvalidHandle;
    }
    state->Open = false;
    return Error::None;
}

Error MemRead(void* backend, void* handle, void* buffer, Size capacity,
              Size* outRead) noexcept {
    if (backend == nullptr || outRead == nullptr) {
        return Error::InvalidArgument;
    }
    *outRead = 0;
    MemFs& mem = *static_cast<MemFs*>(backend);
    MemHandle* state = MemGetHandle(handle);
    if (state == nullptr || !state->Open) {
        return Error::InvalidHandle;
    }
    if (!state->Readable) {
        return Error::PermissionDenied;
    }
    if (capacity > 0 && buffer == nullptr) {
        return Error::InvalidArgument;
    }
    if (state->EntryIndex < 0 || state->EntryIndex >= kMemEntries) {
        return Error::InvalidHandle;
    }
    MemEntry& entry = mem.Entries[state->EntryIndex];
    if (!entry.Used) {
        return Error::InvalidHandle;
    }
    if (capacity == 0 || state->Position >= entry.Length) {
        return Error::None;
    }
    const Size position = static_cast<Size>(state->Position);
    const Size available = entry.Length - position;
    Size count = capacity < available ? capacity : available;
    if (mem.ForcePartial && count > 1) {
        count = 1;
    }
    std::memcpy(buffer, entry.Data + position, count);
    state->Position += count;
    *outRead = count;
    return Error::None;
}

Error MemWrite(void* backend, void* handle, const void* buffer, Size size,
               Size* outWritten) noexcept {
    if (backend == nullptr || outWritten == nullptr) {
        return Error::InvalidArgument;
    }
    *outWritten = 0;
    MemFs& mem = *static_cast<MemFs*>(backend);
    MemHandle* state = MemGetHandle(handle);
    if (state == nullptr || !state->Open) {
        return Error::InvalidHandle;
    }
    if (!state->Writable) {
        return Error::PermissionDenied;
    }
    if (size > 0 && buffer == nullptr) {
        return Error::InvalidArgument;
    }
    if (state->EntryIndex < 0 || state->EntryIndex >= kMemEntries) {
        return Error::InvalidHandle;
    }
    MemEntry& entry = mem.Entries[state->EntryIndex];
    if (!entry.Used) {
        return Error::InvalidHandle;
    }
    if (state->Append) {
        state->Position = entry.Length;
    }
    if (state->Position >= kMemFileCapacity) {
        return size == 0 ? Error::None : Error::NoSpace;
    }
    const Size position = static_cast<Size>(state->Position);
    const Size room = kMemFileCapacity - position;
    Size count = size < room ? size : room;
    if (mem.ForcePartial && count > 1) {
        count = 1;
    }
    if (count > 0) {
        std::memcpy(entry.Data + position, buffer, count);
        state->Position += count;
        if (state->Position > entry.Length) {
            entry.Length = static_cast<Size>(state->Position);
        }
    }
    *outWritten = count;
    return Error::None;
}

Error MemSeek(void* backend, void* handle, Int64 offset, SeekOrigin origin,
              Uint64* outPosition) noexcept {
    if (backend == nullptr || outPosition == nullptr) {
        return Error::InvalidArgument;
    }
    MemFs& mem = *static_cast<MemFs*>(backend);
    MemHandle* state = MemGetHandle(handle);
    if (state == nullptr || !state->Open || state->EntryIndex < 0 ||
        state->EntryIndex >= kMemEntries) {
        return Error::InvalidHandle;
    }
    MemEntry& entry = mem.Entries[state->EntryIndex];
    if (!entry.Used) {
        return Error::InvalidHandle;
    }
    Int64 target = 0;
    if (origin == SeekOrigin::Begin) {
        if (offset < 0) {
            return Error::InvalidArgument;
        }
        target = offset;
    } else {
        Int64 base = 0;
        if (origin == SeekOrigin::Current) {
            if (state->Position >
                static_cast<Uint64>(std::numeric_limits<Int64>::max())) {
                return Error::Overflow;
            }
            base = static_cast<Int64>(state->Position);
        } else if (origin == SeekOrigin::End) {
            base = static_cast<Int64>(entry.Length);
        } else {
            return Error::InvalidArgument;
        }
        if (offset < 0) {
            const Uint64 magnitude = static_cast<Uint64>(-(offset + 1)) + 1u;
            if (magnitude > static_cast<Uint64>(base)) {
                return Error::InvalidArgument;
            }
            target = base - static_cast<Int64>(magnitude);
        } else {
            if (offset > std::numeric_limits<Int64>::max() - base) {
                return Error::Overflow;
            }
            target = base + offset;
        }
    }
    if (target < 0 ||
        static_cast<Uint64>(target) > static_cast<Uint64>(kMemFileCapacity)) {
        return Error::OutOfRange;
    }
    state->Position = static_cast<Uint64>(target);
    *outPosition = state->Position;
    return Error::None;
}

Error MemStat(void* backend, const char* path, FileStat* outStat) noexcept {
    if (backend == nullptr || path == nullptr || outStat == nullptr) {
        return Error::InvalidArgument;
    }
    MemFs& mem = *static_cast<MemFs*>(backend);
    const int index = MemFind(mem, path);
    if (index < 0) {
        return Error::NotFound;
    }
    const MemEntry& entry = mem.Entries[index];
    *outStat = FileStat{};
    outStat->Size = entry.Length;
    outStat->IsDirectory = entry.IsDirectory;
    outStat->IsRegular = !entry.IsDirectory;
    outStat->IsSymlink = false;
    outStat->ReadOnly = false;
    return Error::None;
}

Error MemUnlink(void* backend, const char* path) noexcept {
    if (backend == nullptr || path == nullptr) {
        return Error::InvalidArgument;
    }
    MemFs& mem = *static_cast<MemFs*>(backend);
    const int index = MemFind(mem, path);
    if (index < 0) {
        return Error::NotFound;
    }
    if (mem.Entries[index].IsDirectory) {
        return Error::IsDirectory;
    }
    mem.Entries[index].Used = false;
    return Error::None;
}

Error MemRename(void* backend, const char* from, const char* to) noexcept {
    if (backend == nullptr || from == nullptr || to == nullptr) {
        return Error::InvalidArgument;
    }
    MemFs& mem = *static_cast<MemFs*>(backend);
    const Size toLength = std::strlen(to);
    if (toLength >= kMemEntryPath) {
        return Error::NameTooLong;
    }
    const int fromIndex = MemFind(mem, from);
    if (fromIndex < 0) {
        return Error::NotFound;
    }
    if (std::strcmp(from, to) == 0) {
        return Error::None;
    }
    if (MemFind(mem, to) >= 0) {
        return Error::AlreadyExists;
    }
    std::memcpy(mem.Entries[fromIndex].Path, to, toLength + 1);
    return Error::None;
}

Error MemMkdir(void* backend, const char* path) noexcept {
    if (backend == nullptr || path == nullptr) {
        return Error::InvalidArgument;
    }
    MemFs& mem = *static_cast<MemFs*>(backend);
    const Size pathLength = std::strlen(path);
    if (pathLength >= kMemEntryPath) {
        return Error::NameTooLong;
    }
    if (MemFind(mem, path) >= 0) {
        return Error::AlreadyExists;
    }
    const int index = MemFindFreeEntry(mem);
    if (index < 0) {
        return Error::NoSpace;
    }
    MemEntry& entry = mem.Entries[index];
    std::memset(&entry, 0, sizeof(entry));
    entry.Used = true;
    entry.IsDirectory = true;
    std::memcpy(entry.Path, path, pathLength + 1);
    return Error::None;
}

Error MemRmdir(void* backend, const char* path) noexcept {
    if (backend == nullptr || path == nullptr) {
        return Error::InvalidArgument;
    }
    MemFs& mem = *static_cast<MemFs*>(backend);
    const int index = MemFind(mem, path);
    if (index < 0) {
        return Error::NotFound;
    }
    if (!mem.Entries[index].IsDirectory) {
        return Error::NotDirectory;
    }
    const Size pathLength = std::strlen(path);
    for (int i = 0; i < kMemEntries; ++i) {
        if (i == index || !mem.Entries[i].Used) {
            continue;
        }
        const char* other = mem.Entries[i].Path;
        if (std::strncmp(other, path, pathLength) == 0 &&
            (other[pathLength] == '/' || other[pathLength] == '\\')) {
            return Error::DirectoryNotEmpty;
        }
    }
    mem.Entries[index].Used = false;
    return Error::None;
}

Error MemReaddir(void* backend, const char* path, ReaddirCallback callback,
                 void* user) noexcept {
    if (backend == nullptr || path == nullptr || callback == nullptr) {
        return Error::InvalidArgument;
    }
    MemFs& mem = *static_cast<MemFs*>(backend);
    const int dirIndex = MemFind(mem, path);
    if (dirIndex < 0) {
        return Error::NotFound;
    }
    if (!mem.Entries[dirIndex].IsDirectory) {
        return Error::NotDirectory;
    }
    const Size baseLength = std::strlen(path);
    for (int i = 0; i < kMemEntries; ++i) {
        if (i == dirIndex || !mem.Entries[i].Used) {
            continue;
        }
        const char* candidate = mem.Entries[i].Path;
        const Size candidateLength = std::strlen(candidate);
        if (candidateLength <= baseLength ||
            std::strncmp(candidate, path, baseLength) != 0 ||
            (candidate[baseLength] != '/' && candidate[baseLength] != '\\')) {
            continue;
        }
        Size nameStart = baseLength + 1;
        bool direct = true;
        for (Size j = nameStart; j < candidateLength; ++j) {
            if (candidate[j] == '/' || candidate[j] == '\\') {
                direct = false;
                break;
            }
        }
        if (!direct) {
            continue;
        }
        FileStat info{};
        const MemEntry& entry = mem.Entries[i];
        info.Size = entry.Length;
        info.IsDirectory = entry.IsDirectory;
        info.IsRegular = !entry.IsDirectory;
        info.IsSymlink = false;
        info.ReadOnly = false;
        if (!callback(candidate + nameStart, info, user)) {
            break;
        }
    }
    return Error::None;
}

Error MemFlush(void*, void* handle) noexcept {
    MemHandle* state = MemGetHandle(handle);
    return state != nullptr && state->Open ? Error::None
                                           : Error::InvalidHandle;
}

Error MemSync(void*, void* handle) noexcept {
    MemHandle* state = MemGetHandle(handle);
    return state != nullptr && state->Open ? Error::None
                                           : Error::InvalidHandle;
}

Error MemTruncate(void* backend, void* handle, Uint64 size) noexcept {
    if (backend == nullptr || size > static_cast<Uint64>(kMemFileCapacity)) {
        return Error::NoSpace;
    }
    MemFs& mem = *static_cast<MemFs*>(backend);
    MemHandle* state = MemGetHandle(handle);
    if (state == nullptr || !state->Open || state->EntryIndex < 0 ||
        state->EntryIndex >= kMemEntries) {
        return Error::InvalidHandle;
    }
    if (!state->Writable) {
        return Error::PermissionDenied;
    }
    MemEntry& entry = mem.Entries[state->EntryIndex];
    if (!entry.Used) {
        return Error::InvalidHandle;
    }
    const Size newLength = static_cast<Size>(size);
    if (newLength > entry.Length) {
        std::memset(entry.Data + entry.Length, 0, newLength - entry.Length);
    }
    entry.Length = newLength;
    return Error::None;
}

FileSystemOps MakeMemOps(MemFs& mem) noexcept {
    FileSystemOps ops{};
    ops.Backend = &mem;
    ops.open = &MemOpen;
    ops.close = &MemClose;
    ops.read = &MemRead;
    ops.write = &MemWrite;
    ops.seek = &MemSeek;
    ops.stat = &MemStat;
    ops.unlink = &MemUnlink;
    ops.rename = &MemRename;
    ops.mkdir = &MemMkdir;
    ops.readdir = &MemReaddir;
    ops.flush = &MemFlush;
    ops.sync = &MemSync;
    ops.truncate = &MemTruncate;
    ops.rmdir = &MemRmdir;
    return ops;
}

void TestCustomBackend() {
    MemFsReset();
    FileSystem::ResetDefault();
    FileSystem memFs(MakeMemOps(gMemFs));
    CHECK(!memFs.IsOsBacked());

    CHECK(memFs.WriteFile("memfile", "abcdef", 6) == Error::None);
    File file;
    CHECK(file.Open(memFs, "memfile", OpenMode::ReadWrite) == Error::None);
    CHECK(file.IsOpen());
    CHECK(!file.IsOsBacked());
    CHECK(file.NativeFd() == -1);

    gMemFs.ForcePartial = true;
    Uint64 position = 0;
    CHECK(file.Seek(0, SeekOrigin::End, &position) == Error::None);
    CHECK(position == 6);
    Size written = 0;
    CHECK(file.Write("XYZ", 3, &written) == Error::None);
    CHECK(written == 3);
    CHECK(file.Flush() == Error::None);
    CHECK(file.Sync() == Error::None);
    CHECK(file.Seek(0, SeekOrigin::Begin, &position) == Error::None);
    char buffer[32] = {};
    Size got = 0;
    CHECK(file.Read(buffer, 9, &got) == Error::None);
    CHECK(got == 9);
    CHECK(std::memcmp(buffer, "abcdefXYZ", 9) == 0);
    CHECK(file.Read(buffer, 4, &got) == Error::None);
    CHECK(got == 0);
    Uint64 size = 0;
    CHECK(file.Size(&size) == Error::None);
    CHECK(size == 9);
    CHECK(file.Truncate(4) == Error::None);
    CHECK(file.Size(&size) == Error::None);
    CHECK(size == 4);

    gMemFs.ForcePartial = false;
    CHECK(file.Seek(0) == Error::None);
    CHECK(file.ReadExact(buffer, 4) == Error::None);
    CHECK(std::memcmp(buffer, "abcd", 4) == 0);
    CHECK(file.ReadExact(buffer, 1) == Error::EndOfFile);
    CHECK(file.Close() == Error::None);

    // Error paths and directory operations.
    File invalid;
    CHECK(invalid.Open(memFs, "missing", OpenMode::Read) == Error::NotFound);
    CHECK(invalid.Open(memFs, "memfile", OpenMode::None) == Error::InvalidArgument);
    CHECK(invalid.Open(memFs, "memfile", OpenMode::WriteCreateNew) ==
          Error::AlreadyExists);
    CHECK(memFs.Mkdir("memdir") == Error::None);
    CHECK(memFs.Mkdir("memdir") == Error::AlreadyExists);
    CHECK(invalid.Open(memFs, "memdir", OpenMode::Read) == Error::IsDirectory);
    CHECK(memFs.WriteFile("memdir/x", "1", 1) == Error::None);
    CHECK(memFs.WriteFile("memdir/y", "22", 2) == Error::None);
    CHECK(memFs.RemoveDirectory("memdir") == Error::DirectoryNotEmpty);
    CHECK(memFs.Unlink("memdir") == Error::IsDirectory);

    bool sawX = false;
    bool sawY = false;
    int listed = 0;
    CHECK(memFs.ListDirectory(
              "memdir", [&](const char* name, const FileStat& info) noexcept {
                  ++listed;
                  if (std::strcmp(name, "x") == 0 && info.Size == 1 &&
                      info.IsRegular) {
                      sawX = true;
                  }
                  if (std::strcmp(name, "y") == 0 && info.Size == 2 &&
                      info.IsRegular) {
                      sawY = true;
                  }
                  return true;
              }) == Error::None);
    CHECK(listed == 2 && sawX && sawY);
    CHECK(memFs.Unlink("memdir/x") == Error::None);
    CHECK(memFs.Unlink("memdir/y") == Error::None);
    CHECK(memFs.RemoveDirectory("memdir") == Error::None);
    CHECK(memFs.RemoveDirectory("memdir") == Error::NotFound);

    CHECK(memFs.Rename("memfile", "memfile2") == Error::None);
    CHECK(memFs.Stat("memfile", nullptr) == Error::InvalidArgument);
    FileStat stat{};
    CHECK(memFs.Stat("memfile", &stat) == Error::NotFound);
    CHECK(memFs.Stat("memfile2", &stat) == Error::None);
    CHECK(stat.Size == 4 && stat.IsRegular);

    // Custom File objects cannot be mapped; custom FileSystem is unsupported.
    File customFile;
    CHECK(customFile.Open(memFs, "memfile2", OpenMode::Read) == Error::None);
    MappedFile unsupportedMap;
    CHECK(unsupportedMap.Map(customFile, MapMode::ReadOnly) == Error::Unsupported);
    CHECK(!unsupportedMap.IsMapped());
    CHECK(unsupportedMap.LastError() == Error::Unsupported);
    CHECK(unsupportedMap.Map(memFs, "memfile2", MapMode::ReadOnly) ==
          Error::Unsupported);
    CHECK(customFile.Close() == Error::None);

    // Install custom default backend for free helpers and File::Open.
    FileSystem::InstallDefault(MakeMemOps(gMemFs));
    CHECK(!FileSystem::Default().IsOsBacked());
    CHECK(WriteFile("global.txt", "hey", 3) == Error::None);
    char globalBuffer[8] = {};
    Size globalRead = 0;
    CHECK(ReadFile("global.txt", globalBuffer, sizeof(globalBuffer),
                   &globalRead) == Error::None);
    CHECK(globalRead == 3 && std::memcmp(globalBuffer, "hey", 3) == 0);
    File globalFile;
    CHECK(globalFile.Open("global.txt", OpenMode::Read) == Error::None);
    CHECK(!globalFile.IsOsBacked());
    CHECK(globalFile.Read(globalBuffer, sizeof(globalBuffer), &globalRead) ==
          Error::None);
    CHECK(globalRead == 3);
    CHECK(globalFile.Close() == Error::None);
    File openedByDefault = OpenFile("global.txt", OpenMode::Read);
    CHECK(openedByDefault.IsOpen());
    CHECK(openedByDefault.Close() == Error::None);
    MappedFile mappedDefault;
    CHECK(mappedDefault.Map("global.txt") == Error::Unsupported);
    CHECK(!mappedDefault.IsMapped());
    CHECK(mappedDefault.LastError() == Error::Unsupported);

    FileSystem::InstallDefault(FileSystemOps{});
    CHECK(FileSystem::Default().IsOsBacked());
    FileSystem::ResetDefault();
    CHECK(FileSystem::Default().IsOsBacked());
}

void TestOsBackedFilePathOps() {
    const char* path = NewTempPath("mmap.bin");
    CHECK(WriteFile(path, "ABCDEFGH", 8) == Error::None);

    MappedFile invalid;
    CHECK(!invalid.IsMapped());
    CHECK(!invalid);
    CHECK(invalid.Data() == nullptr);
    CHECK(invalid.Size() == 0);
    CHECK(invalid.Offset() == 0);
    CHECK(invalid.Mode() == MapMode::None);
    CHECK(!invalid.IsWritable());
    CHECK(invalid.LastError() == Error::None);
    CHECK(invalid.Span().Empty() && invalid.Span().Data == nullptr);
    CHECK(invalid.MutableSpan().Empty() && invalid.MutableSpan().Data == nullptr);
    CHECK(invalid.Unmap() == Error::None);
    CHECK(invalid.Flush() == Error::InvalidHandle);
    CHECK(invalid.Advise(MapAdvice::Normal) == Error::InvalidHandle);

    File readOnly;
    CHECK(readOnly.Open(path, OpenMode::Read) == Error::None);
    MappedFile map;
    CHECK(map.Map(readOnly, MapMode::ReadOnly) == Error::None);
    CHECK(map.IsMapped());
    CHECK(static_cast<bool>(map));
    CHECK(map.Size() == 8);
    CHECK(map.Offset() == 0);
    CHECK(!map.IsWritable());
    CHECK(HasFlag(map.Mode(), MapMode::ReadOnly));
    CHECK(HasFlag(map.Mode(), MapMode::Shared));
    CHECK(!HasFlag(map.Mode(), MapMode::Private));
    CHECK(std::memcmp(map.Data(), "ABCDEFGH", 8) == 0);
    const ConstByteSpan span = map.Span();
    CHECK(span.Data == map.Data());
    CHECK(span.Length == 8);
    CHECK(!span.Empty());
    CHECK(span.data() == map.Data());
    CHECK(span.size() == 8);
    CHECK(span.end() == span.begin() + 8);
    CHECK(map.ConstSpan().Length == 8);
    const MutableByteSpan mutableSpan = map.MutableSpan();
    CHECK(mutableSpan.Empty() && mutableSpan.Data == nullptr);
    CHECK(readOnly.Close() == Error::None);
    CHECK(std::memcmp(map.Data(), "ABCDEFGH", 8) == 0);
    CHECK(map.Unmap() == Error::None);
    CHECK(!map.IsMapped());
    CHECK(map.Data() == nullptr);
    CHECK(map.Size() == 0);
    CHECK(map.Span().Empty());
    CHECK(map.Unmap() == Error::None);

    FileSystem osFs;
    CHECK(osFs.IsOsBacked());
    MappedFile viaFs;
    CHECK(viaFs.Map(osFs, path, MapMode::ReadOnly) == Error::None);
    CHECK(viaFs.IsMapped() && viaFs.Size() == 8);
    CHECK(std::memcmp(viaFs.Data(), "ABCDEFGH", 8) == 0);
    CHECK(viaFs.Unmap() == Error::None);

    File closedFile;
    MappedFile invalidFileMap;
    CHECK(invalidFileMap.Map(closedFile, MapMode::ReadOnly) ==
          Error::InvalidHandle);
    CHECK(!invalidFileMap.IsMapped());
    CHECK(invalidFileMap.LastError() == Error::InvalidHandle);
    CHECK(invalidFileMap.Map(nullptr) == Error::InvalidArgument);
    CHECK(invalidFileMap.LastError() == Error::InvalidArgument);
}

void TestMmapModesAndRanges() {
    const char* path = NewTempPath("mmap_modes.bin");
    CHECK(WriteFile(path, "0123456789ABCDEF", 16) == Error::None);

    // Read-only shared mapping.
    MappedFile ro;
    CHECK(ro.Map(path, MapMode::ReadOnly) == Error::None);
    CHECK(ro.IsMapped() && ro.Size() == 16 && ro.Offset() == 0);
    CHECK(!ro.IsWritable());
    CHECK(std::memcmp(ro.Data(), "0123456789ABCDEF", 16) == 0);
    CHECK(ro.Advise(MapAdvice::Normal) == Error::None ||
          ro.LastError() == Error::Unsupported);
#if defined(_WIN32)
    CHECK(ro.Advise(MapAdvice::Sequential) == Error::Unsupported);
#else
    CHECK(ro.Advise(MapAdvice::Sequential) == Error::None);
    CHECK(ro.Advise(static_cast<MapAdvice>(99u)) == Error::InvalidArgument);
#endif
    CHECK(ro.Unmap() == Error::None);

    // Read-only private mapping.
    MappedFile roPrivate;
    CHECK(roPrivate.Map(path, MapMode::ReadOnly | MapMode::Private) ==
          Error::None);
    CHECK(roPrivate.IsMapped() && !roPrivate.IsWritable());
    CHECK(HasFlag(roPrivate.Mode(), MapMode::Private));
    CHECK(!HasFlag(roPrivate.Mode(), MapMode::Shared));
    CHECK(std::memcmp(roPrivate.Data(), "0123456789ABCDEF", 16) == 0);
    CHECK(roPrivate.MutableSpan().Empty());
    CHECK(roPrivate.Unmap() == Error::None);

    // Read-write shared mapping modifies the file.
    MappedFile rw;
    CHECK(rw.Map(path, MapMode::ReadWrite) == Error::None);
    CHECK(rw.IsMapped() && rw.IsWritable());
    CHECK(HasFlag(rw.Mode(), MapMode::ReadWrite));
    CHECK(HasFlag(rw.Mode(), MapMode::Shared));
    CHECK(rw.MutableSpan().Data == rw.Data());
    CHECK(rw.MutableSpan().Length == 16);
    rw.Data()[0] = static_cast<Uint8>('X');
    rw.Data()[15] = static_cast<Uint8>('Y');
    CHECK(std::memcmp(rw.Data(), "X123456789ABCDEY", 16) == 0);
    CHECK(rw.Flush() == Error::None);
    CHECK(rw.Flush(true) == Error::None || rw.LastError() == Error::Unsupported);
    CHECK(rw.Unmap() == Error::None);
    char check[32] = {};
    Size readBytes = 0;
    CHECK(ReadFile(path, check, sizeof(check), &readBytes) == Error::None);
    CHECK(readBytes == 16);
    CHECK(std::memcmp(check, "X123456789ABCDEY", 16) == 0);

    // Private writable mapping must not touch the file.
    CHECK(WriteFile(path, "ABCDEFGH", 8) == Error::None);
    MappedFile privateMap;
    CHECK(privateMap.Map(path, MapMode::ReadWrite | MapMode::Private) ==
          Error::None);
    CHECK(privateMap.IsMapped() && privateMap.IsWritable());
    CHECK(HasFlag(privateMap.Mode(), MapMode::Private));
    CHECK(std::memcmp(privateMap.Data(), "ABCDEFGH", 8) == 0);
    privateMap.Data()[0] = static_cast<Uint8>('z');
    privateMap.Data()[7] = static_cast<Uint8>('q');
    CHECK(std::memcmp(privateMap.Data(), "zBCDEFGq", 8) == 0);
    char beforeUnmap[16] = {};
    Size beforeLength = 0;
    CHECK(ReadFile(path, beforeUnmap, sizeof(beforeUnmap), &beforeLength) ==
          Error::None);
    CHECK(beforeLength == 8);
    CHECK(std::memcmp(beforeUnmap, "ABCDEFGH", 8) == 0);
    CHECK(privateMap.Unmap() == Error::None);
    CHECK(std::memcmp(beforeUnmap, "ABCDEFGH", 8) == 0);
    char afterUnmap[16] = {};
    Size afterLength = 0;
    CHECK(ReadFile(path, afterUnmap, sizeof(afterUnmap), &afterLength) ==
          Error::None);
    CHECK(afterLength == 8);
    CHECK(std::memcmp(afterUnmap, "ABCDEFGH", 8) == 0);

    // Offset and length subsets.
    MappedFile part;
    CHECK(part.Map(path, MapMode::ReadOnly, 4, 4) == Error::None);
    CHECK(part.IsMapped() && part.Size() == 4 && part.Offset() == 4);
    CHECK(std::memcmp(part.Data(), "EFGH", 4) == 0);
    CHECK(part.Unmap() == Error::None);

    CHECK(part.Map(path, MapMode::ReadOnly, 2) == Error::None);
    CHECK(part.Size() == 6 && part.Offset() == 2);
    CHECK(std::memcmp(part.Data(), "CDEFGH", 6) == 0);
    CHECK(part.Unmap() == Error::None);

    // Page/granularity-unaligned offsets in a larger file.
    const char* bigPath = NewTempPath("mmap_big.bin");
    static Uint8 bigData[10000];
    for (Size i = 0; i < sizeof(bigData); ++i) {
        bigData[i] = static_cast<Uint8>((i * 37u + 11u) & 0xFFu);
    }
    CHECK(WriteFile(bigPath, bigData, sizeof(bigData)) == Error::None);

    MappedFile bigPart;
    CHECK(bigPart.Map(bigPath, MapMode::ReadOnly, 5000, 3000) == Error::None);
    CHECK(bigPart.Size() == 3000 && bigPart.Offset() == 5000);
    CHECK(std::memcmp(bigPart.Data(), bigData + 5000, 3000) == 0);
    CHECK(bigPart.Data()[0] == bigData[5000]);
    CHECK(bigPart.Data()[2999] == bigData[7999]);
    CHECK(bigPart.Unmap() == Error::None);

    MappedFile bigTail;
    CHECK(bigTail.Map(bigPath, MapMode::ReadOnly, 9000) == Error::None);
    CHECK(bigTail.Size() == 1000 && bigTail.Offset() == 9000);
    CHECK(std::memcmp(bigTail.Data(), bigData + 9000, 1000) == 0);
    CHECK(bigTail.Unmap() == Error::None);

    MappedFile bigWhole;
    CHECK(bigWhole.Map(bigPath, MapMode::ReadOnly) == Error::None);
    CHECK(bigWhole.Size() == sizeof(bigData) && bigWhole.Offset() == 0);
    CHECK(std::memcmp(bigWhole.Data(), bigData, sizeof(bigData)) == 0);
    CHECK(bigWhole.Unmap() == Error::None);

    // Move construction and move assignment.
    MappedFile source;
    CHECK(source.Map(bigPath, MapMode::ReadOnly) == Error::None);
    MappedFile moved(std::move(source));
    CHECK(!source.IsMapped());
    CHECK(source.Data() == nullptr && source.Size() == 0);
    CHECK(moved.IsMapped() && moved.Size() == sizeof(bigData));
    CHECK(std::memcmp(moved.Data(), bigData, sizeof(bigData)) == 0);

    MappedFile target;
    CHECK(target.Map(path, MapMode::ReadOnly) == Error::None);
    CHECK(target.IsMapped() && target.Size() == 8);
    target = std::move(moved);
    CHECK(!moved.IsMapped());
    CHECK(moved.Data() == nullptr);
    CHECK(target.IsMapped() && target.Size() == sizeof(bigData));
    CHECK(std::memcmp(target.Data(), bigData, sizeof(bigData)) == 0);
    CHECK(target.Unmap() == Error::None);

    // Invalid modes, ranges, missing and empty files.
    MappedFile bad;
    CHECK(bad.Map(path, MapMode::ReadOnly | MapMode::ReadWrite) ==
          Error::InvalidArgument);
    CHECK(!bad.IsMapped() && bad.LastError() == Error::InvalidArgument);
    CHECK(bad.Map(path, MapMode::Shared | MapMode::Private) ==
          Error::InvalidArgument);
    CHECK(bad.Map(path, MapMode::None) == Error::InvalidArgument);
    CHECK(bad.Map(path, static_cast<MapMode>(0x40u)) == Error::InvalidArgument);
    CHECK(bad.Map(nullptr) == Error::InvalidArgument);

    const char* missing = NewTempPath("mmap_missing.bin");
    CHECK(bad.Map(missing) == Error::NotFound);
    CHECK(!bad.IsMapped() && bad.LastError() == Error::NotFound);

    CHECK(bad.Map(path, MapMode::ReadOnly, 100, 1) == Error::OutOfRange);
    CHECK(!bad.IsMapped() && bad.LastError() == Error::OutOfRange);
    CHECK(bad.Map(path, MapMode::ReadOnly, 8, 0) == Error::OutOfRange);
    CHECK(bad.Map(path, MapMode::ReadOnly, 7, 2) == Error::OutOfRange);
    CHECK(bad.Map(path, MapMode::ReadOnly, 0, 9) == Error::OutOfRange);
    CHECK(bad.Map(path, MapMode::ReadOnly, 4, 5) == Error::OutOfRange);

    MappedFile replace;
    CHECK(replace.Map(path, MapMode::ReadOnly) == Error::None);
    CHECK(replace.IsMapped());
    CHECK(replace.Map(path, MapMode::ReadOnly, 999, 1) == Error::OutOfRange);
    CHECK(!replace.IsMapped());
    CHECK(replace.LastError() == Error::OutOfRange);

    const char* emptyPath = NewTempPath("mmap_empty.bin");
    CHECK(WriteFile(emptyPath, nullptr, 0) == Error::None);
    CHECK(bad.Map(emptyPath) == Error::EmptyFile);
    CHECK(!bad.IsMapped() && bad.LastError() == Error::EmptyFile);
    CHECK(bad.Map(emptyPath, MapMode::ReadOnly, 0, 1) == Error::EmptyFile);
    CHECK(!bad.IsMapped());

    // A read-only descriptor cannot create a shared writable mapping.
    File readOnlyFile;
    CHECK(readOnlyFile.Open(path, OpenMode::Read) == Error::None);
    MappedFile denied;
    const Error deniedError = denied.Map(readOnlyFile, MapMode::ReadWrite);
    CHECK(deniedError != Error::None);
    CHECK(!denied.IsMapped());
    CHECK(denied.LastError() == deniedError);
    CHECK(readOnlyFile.Close() == Error::None);
}

} // namespace

int main() {
    TestPaths();
    TestOsFiles();
    TestCustomBackend();
    TestOsBackedFilePathOps();
    TestMmapModesAndRanges();
    CleanupTemps();
    std::printf("FilesystemTest: %d checks passed\n", gChecks);
    return 0;
}
