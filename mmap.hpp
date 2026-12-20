#pragma once

// Read-only/read-write shared/private memory-mapped files.
// Отображаемые в память файлы: чтение/запись, shared/private.

#include "filesystem.hpp"
#include "types.hpp"

namespace ftl {
namespace fs {

// Access and sharing flags. Missing access defaults to ReadOnly; missing
// sharing defaults to Shared. Supplying both access or both sharing flags
// is InvalidArgument.
// Флаги доступа и совместного использования. Без доступа — ReadOnly, без
// режима — Shared. Оба доступа или оба режима сразу — InvalidArgument.
enum class MapMode : Uint32 {
    None = 0,
    ReadOnly = 1u << 0,
    ReadWrite = 1u << 1,
    Shared = 1u << 2,
    Private = 1u << 3,
    ReadOnlyShared = (1u << 0) | (1u << 2),
    ReadOnlyPrivate = (1u << 0) | (1u << 3),
    ReadWriteShared = (1u << 1) | (1u << 2),
    ReadWritePrivate = (1u << 1) | (1u << 3),
};

[[nodiscard]] inline constexpr MapMode operator|(MapMode lhs,
                                                MapMode rhs) noexcept {
    return static_cast<MapMode>(static_cast<Uint32>(lhs) |
                                static_cast<Uint32>(rhs));
}

[[nodiscard]] inline constexpr MapMode operator&(MapMode lhs,
                                                MapMode rhs) noexcept {
    return static_cast<MapMode>(static_cast<Uint32>(lhs) &
                                static_cast<Uint32>(rhs));
}

[[nodiscard]] inline constexpr bool HasFlag(MapMode value,
                                            MapMode flag) noexcept {
    const Uint32 raw = static_cast<Uint32>(value);
    const Uint32 mask = static_cast<Uint32>(flag);
    return (raw & mask) == mask;
}

enum class MapAdvice : Uint32 {
    Normal = 0,
    Sequential,
    Random,
    WillNeed,
    DontNeed,
};

struct ConstByteSpan {
    const Uint8* Data;
    Size Length;

    [[nodiscard]] constexpr bool Empty() const noexcept { return Length == 0; }
    [[nodiscard]] constexpr const Uint8* begin() const noexcept { return Data; }
    [[nodiscard]] constexpr const Uint8* end() const noexcept {
        return Data != nullptr ? Data + Length : nullptr;
    }
    [[nodiscard]] constexpr const Uint8* data() const noexcept { return Data; }
    [[nodiscard]] constexpr Size size() const noexcept { return Length; }
};

struct MutableByteSpan {
    Uint8* Data;
    Size Length;

    [[nodiscard]] constexpr bool Empty() const noexcept { return Length == 0; }
    [[nodiscard]] constexpr Uint8* begin() const noexcept { return Data; }
    [[nodiscard]] constexpr Uint8* end() const noexcept {
        return Data != nullptr ? Data + Length : nullptr;
    }
    [[nodiscard]] constexpr Uint8* data() const noexcept { return Data; }
    [[nodiscard]] constexpr Size size() const noexcept { return Length; }
};

class MappedFile {
public:
    MappedFile() noexcept;
    ~MappedFile() noexcept;
    MappedFile(MappedFile&& other) noexcept;
    MappedFile& operator=(MappedFile&& other) noexcept;
    MappedFile(const MappedFile&) = delete;
    MappedFile& operator=(const MappedFile&) = delete;

    // Offset 0 and length 0 (default) maps the whole file. Explicit offset
    // must be inside the file; length must fit the remainder. Empty files
    // fail with EmptyFile. Any Map call first unmaps an existing mapping.
    // Map(path) uses FileSystem::Default() and Map(fs, ...) requires an
    // OS-backed backend; custom backends return Unsupported.
    // offset 0 и length 0 — весь файл. offset должен быть внутри файла,
    // length — помещаться в остаток. Пустой файл даёт EmptyFile. Map сначала
    // снимает предыдущее отображение. Map(path) использует
    // FileSystem::Default(); пользовательский бэкенд даёт Unsupported.
    Error Map(const char* path, MapMode mode = MapMode::ReadOnly,
              Uint64 offset = 0, ftl::Size length = 0) noexcept;
    Error Map(const File& file, MapMode mode = MapMode::ReadOnly,
              Uint64 offset = 0, ftl::Size length = 0) noexcept;
    Error Map(const FileSystem& fs, const char* path,
              MapMode mode = MapMode::ReadOnly, Uint64 offset = 0,
              ftl::Size length = 0) noexcept;

    Error Unmap() noexcept;
    Error Flush(bool async = false) noexcept;
    Error Advise(MapAdvice advice) noexcept;

    [[nodiscard]] bool IsMapped() const noexcept { return Mapped_; }
    explicit operator bool() const noexcept { return Mapped_; }
    [[nodiscard]] const Uint8* Data() const noexcept { return Data_; }
    [[nodiscard]] Uint8* Data() noexcept { return Data_; }
    [[nodiscard]] ftl::Size Size() const noexcept { return Length_; }
    [[nodiscard]] Uint64 Offset() const noexcept { return FileOffset_; }
    [[nodiscard]] Uint64 FileOffset() const noexcept { return FileOffset_; }
    [[nodiscard]] MapMode Mode() const noexcept { return Mode_; }
    [[nodiscard]] bool IsWritable() const noexcept {
        return Mapped_ && HasFlag(Mode_, MapMode::ReadWrite);
    }
    [[nodiscard]] Error LastError() const noexcept { return LastError_; }

    [[nodiscard]] ConstByteSpan Span() const noexcept;
    [[nodiscard]] ConstByteSpan ConstSpan() const noexcept { return Span(); }
    [[nodiscard]] MutableByteSpan MutableSpan() noexcept;

private:
    void ResetMapping() noexcept;
    Error FailMap(Error error) noexcept;

    void* ViewBase_;
    Uint8* Data_;
    ftl::Size ViewLength_;
    ftl::Size Length_;
    Uint64 FileOffset_;
    MapMode Mode_;
    Error LastError_;
    bool Mapped_;
};

} // namespace fs
} // namespace ftl
