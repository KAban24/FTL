#pragma once

#if defined(__linux__) && !defined(_GNU_SOURCE)
#  define _GNU_SOURCE
#endif

// Release core network layer: allocator-backed buffers, codecs, sockets and highload server.
// Сетевой слой ядра: буферы, кодеки, сокеты и высоконагруженный сервер.
//
// Layering / Слои:
//   ByteSpan/MutableByteSpan - non-owning checked views (zero-copy).
//   Buffer                   - owning bounded byte buffer from ftl::mt allocator.
//   BufferPool               - thread-safe bounded pool with backpressure.
//   ByteReader/ByteWriter    - bounds-checked endian-aware codecs.
//   Frame encoder/decoder    - length + CRC32 framing resistant to bad input.
//   TransportOps             - callback table adapter for BSD sockets/IOCP/etc.
//
// The network never trusts lengths or bytes from a peer: all decoders return
// NetError and never read outside the provided span.
// Сеть никогда не доверяет длинам и байтам от пира: декодеры возвращают
// NetError и не читают за пределами переданного диапазона.

#include "../memory.hpp"
#include "../mt.hpp"
#include "../types.hpp"
#include "../atomic.hpp"
#include "../placement.hpp"
#include "../sys.hpp"
#include "../limits.hpp"
#include "reactor.hpp"

#if !defined(_WIN32)
#  include <fcntl.h>
#  include <unistd.h>
#  if defined(FTL_SOCKET_LWIP)
#    if defined(LWIP_PROVIDE_ERRNO) && LWIP_PROVIDE_ERRNO
#      include <lwip/errno.h>
#    endif
#    if !defined(FTL_SOCKET_LWIP_PREINCLUDED)
#      include <lwip/tcp.h>
#    endif
#  else
#    include <netinet/tcp.h>
#    include <sys/select.h>
#    if !defined(__EMSCRIPTEN__)
#      include <poll.h>
#    endif
#  endif
#endif

// Socket platform headers / Платформенные заголовки сокетов
#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <winsock2.h>
#  include <ws2tcpip.h>
#elif defined(FTL_SOCKET_LWIP)
#  if !defined(FTL_SOCKET_LWIP_PREINCLUDED)
#    if defined(FTL_SOCKET_LWIP_HEADER)
#      include FTL_SOCKET_LWIP_HEADER
#    else
#      include <lwip/sockets.h>
#    endif
#  endif
#else
#  include <sys/types.h>
#  include <sys/socket.h>
#  include <netinet/in.h>
#endif

#ifndef FTL_SOCKET_HAS_IPV6
#  if defined(FTL_SOCKET_LWIP) && defined(LWIP_IPV6) && (LWIP_IPV6 == 0)
#    define FTL_SOCKET_HAS_IPV6 0
#  elif defined(_WIN32) && !defined(AF_INET6)
#    define FTL_SOCKET_HAS_IPV6 0
#  else
#    define FTL_SOCKET_HAS_IPV6 1
#  endif
#endif

#if defined(__GNUC__) || defined(__clang__)
#  define FTL_NET_ALWAYS_INLINE inline __attribute__((always_inline))
#else
#  define FTL_NET_ALWAYS_INLINE inline
#endif

namespace ftl::net {

enum class NetError : u32 {
    None = 0,
    InvalidArgument = 1,
    OutOfMemory = 2,
    BufferFull = 3,
    BufferEmpty = 4,
    NeedMoreData = 5,
    MessageTooLarge = 6,
    ChecksumMismatch = 7,
    BadMagic = 8,
    BadVersion = 9,
    BadFrame = 10,
    Overflow = 11,
    WouldBlock = 12,
    Closed = 13,
    Timeout = 14,
    PoolExhausted = 15
};

inline const char* NetErrorName(NetError error) noexcept {
    switch (error) {
        case NetError::None: return "None";
        case NetError::InvalidArgument: return "InvalidArgument";
        case NetError::OutOfMemory: return "OutOfMemory";
        case NetError::BufferFull: return "BufferFull";
        case NetError::BufferEmpty: return "BufferEmpty";
        case NetError::NeedMoreData: return "NeedMoreData";
        case NetError::MessageTooLarge: return "MessageTooLarge";
        case NetError::ChecksumMismatch: return "ChecksumMismatch";
        case NetError::BadMagic: return "BadMagic";
        case NetError::BadVersion: return "BadVersion";
        case NetError::BadFrame: return "BadFrame";
        case NetError::Overflow: return "Overflow";
        case NetError::WouldBlock: return "WouldBlock";
        case NetError::Closed: return "Closed";
        case NetError::Timeout: return "Timeout";
        case NetError::PoolExhausted: return "PoolExhausted";
    }
    return "Unknown";
}


struct ByteSpan {
    const u8* Data;
    usize Length;

    constexpr ByteSpan() noexcept : Data(nullptr), Length(0) {}
    constexpr ByteSpan(const u8* data, usize length) noexcept
        : Data(data), Length(length) {}
    constexpr ByteSpan(const void* data, usize length) noexcept
        : Data(static_cast<const u8*>(data)), Length(length) {}

    [[nodiscard]] constexpr bool Empty() const noexcept { return Length == 0; }
    [[nodiscard]] constexpr const u8* begin() const noexcept { return Data; }
    [[nodiscard]] constexpr const u8* end() const noexcept {
        return Data != nullptr ? Data + Length : nullptr;
    }
    [[nodiscard]] inline bool TrySlice(usize offset, usize length,
                                       ByteSpan* out) const noexcept {
        if (out == nullptr || offset > Length || length > Length - offset) {
            return false;
        }
        *out = ByteSpan(Data != nullptr ? Data + offset : nullptr, length);
        return true;
    }
};

struct MutableByteSpan {
    u8* Data;
    usize Length;

    constexpr MutableByteSpan() noexcept : Data(nullptr), Length(0) {}
    constexpr MutableByteSpan(u8* data, usize length) noexcept
        : Data(data), Length(length) {}
    constexpr MutableByteSpan(void* data, usize length) noexcept
        : Data(static_cast<u8*>(data)), Length(length) {}
    constexpr MutableByteSpan(u8* begin, u8* end) noexcept
        : Data(begin), Length(static_cast<usize>(end - begin)) {}

    [[nodiscard]] constexpr bool Empty() const noexcept { return Length == 0; }
    [[nodiscard]] constexpr u8* begin() const noexcept { return Data; }
    [[nodiscard]] constexpr u8* end() const noexcept {
        return Data != nullptr ? Data + Length : nullptr;
    }
    [[nodiscard]] constexpr ByteSpan ConstView() const noexcept {
        return ByteSpan(Data, Length);
    }
    [[nodiscard]] inline bool TrySlice(usize offset, usize length,
                                       MutableByteSpan* out) const noexcept {
        if (out == nullptr || offset > Length || length > Length - offset) {
            return false;
        }
        *out = MutableByteSpan(Data != nullptr ? Data + offset : nullptr, length);
        return true;
    }
};

namespace detail {

constexpr usize kFrameHeaderSize = 16;
constexpr u32 kFrameMagic = 0x53465241u;
constexpr u8 kFrameVersion = 1;
constexpr u32 kDefaultMaxPayload = 1u << 20;

inline void CopyBytes(void* dst, const void* src, usize count) noexcept {
    if (count != 0) {
        ftl::mem::Copy(dst, src, count);
    }
}

inline u16 LoadU16(const u8* p, bool bigEndian) noexcept {
    if (bigEndian) {
        return static_cast<u16>((static_cast<u16>(p[0]) << 8) |
                                static_cast<u16>(p[1]));
    }
    return static_cast<u16>((static_cast<u16>(p[1]) << 8) |
                            static_cast<u16>(p[0]));
}

inline u32 LoadU32(const u8* p, bool bigEndian) noexcept {
    if (bigEndian) {
        return (static_cast<u32>(p[0]) << 24) |
               (static_cast<u32>(p[1]) << 16) |
               (static_cast<u32>(p[2]) << 8) |
               static_cast<u32>(p[3]);
    }
    return (static_cast<u32>(p[3]) << 24) |
           (static_cast<u32>(p[2]) << 16) |
           (static_cast<u32>(p[1]) << 8) |
           static_cast<u32>(p[0]);
}

inline u64 LoadU64(const u8* p, bool bigEndian) noexcept {
    const u32 high = LoadU32(p, bigEndian);
    const u32 low = LoadU32(p + 4, bigEndian);
    return bigEndian ? (static_cast<u64>(high) << 32) | low
                     : (static_cast<u64>(low) << 32) | high;
}

inline void StoreU16(u8* p, u16 value, bool bigEndian) noexcept {
    if (bigEndian) {
        p[0] = static_cast<u8>(value >> 8);
        p[1] = static_cast<u8>(value);
    } else {
        p[0] = static_cast<u8>(value);
        p[1] = static_cast<u8>(value >> 8);
    }
}

inline void StoreU32(u8* p, u32 value, bool bigEndian) noexcept {
    if (bigEndian) {
        p[0] = static_cast<u8>(value >> 24);
        p[1] = static_cast<u8>(value >> 16);
        p[2] = static_cast<u8>(value >> 8);
        p[3] = static_cast<u8>(value);
    } else {
        p[0] = static_cast<u8>(value);
        p[1] = static_cast<u8>(value >> 8);
        p[2] = static_cast<u8>(value >> 16);
        p[3] = static_cast<u8>(value >> 24);
    }
}

inline void StoreU64(u8* p, u64 value, bool bigEndian) noexcept {
    if (bigEndian) {
        StoreU32(p, static_cast<u32>(value >> 32), true);
        StoreU32(p + 4, static_cast<u32>(value), true);
    } else {
        StoreU32(p, static_cast<u32>(value), false);
        StoreU32(p + 4, static_cast<u32>(value >> 32), false);
    }
}

} // namespace detail

class BufferPoolCore;
class BufferPool;

// ---------------------------------------------------------------------------
// Buffer: owning allocator-backed byte buffer. Move-only.
// A buffer acquired from BufferPool returns its block to that pool on
// destruction, so pool accounting stays balanced without an explicit Release.
// The pool state is refcounted, so buffers may outlive their BufferPool object.
// Буфер: владеющий буфер на аллокаторе, только перемещаемый.
// Буфер из BufferPool возвращает блок в пул при разрушении, даже без Release.
// Состояние пула подстчётное, поэтому буферы переживают объект BufferPool.
// ---------------------------------------------------------------------------
class Buffer {
public:
    Buffer() noexcept
        : Data_(nullptr), Size_(0), Capacity_(0), Owner_(nullptr) {}

    explicit Buffer(usize capacity) noexcept
        : Data_(nullptr), Size_(0), Capacity_(0), Owner_(nullptr) {
        if (capacity != 0) {
            Reserve(capacity);
        }
    }

    ~Buffer() noexcept {
        ReleaseStorage();
    }

    Buffer(const Buffer&) = delete;
    Buffer& operator=(const Buffer&) = delete;

    Buffer(Buffer&& other) noexcept
        : Data_(other.Data_), Size_(other.Size_), Capacity_(other.Capacity_),
          Owner_(other.Owner_) {
        other.Data_ = nullptr;
        other.Size_ = 0;
        other.Capacity_ = 0;
        other.Owner_ = nullptr;
    }

    Buffer& operator=(Buffer&& other) noexcept {
        if (this != &other) {
            ReleaseStorage();
            Data_ = other.Data_;
            Size_ = other.Size_;
            Capacity_ = other.Capacity_;
            Owner_ = other.Owner_;
            other.Data_ = nullptr;
            other.Size_ = 0;
            other.Capacity_ = 0;
            other.Owner_ = nullptr;
        }
        return *this;
    }

    [[nodiscard]] u8* Data() noexcept { return Data_; }
    [[nodiscard]] const u8* Data() const noexcept { return Data_; }
    [[nodiscard]] usize Size() const noexcept { return Size_; }
    [[nodiscard]] usize Capacity() const noexcept { return Capacity_; }
    [[nodiscard]] bool Empty() const noexcept { return Size_ == 0; }

    [[nodiscard]] ByteSpan View() const noexcept {
        return ByteSpan(Data_, Size_);
    }
    [[nodiscard]] MutableByteSpan MutableView() noexcept {
        return MutableByteSpan(Data_, Size_);
    }
    [[nodiscard]] MutableByteSpan WritableSpan() noexcept {
        return MutableByteSpan(Data_ != nullptr ? Data_ + Size_ : nullptr,
                               Capacity_ - Size_);
    }

    [[nodiscard]] bool Valid() const noexcept {
        return true;
    }

    bool Reserve(usize capacity) noexcept {
        if (capacity <= Capacity_) {
            return true;
        }
        u8* fresh = static_cast<u8*>(
            ftl::mt::alloc(capacity, ftl::mt::kAllocAlignment));
        if (fresh == nullptr) {
            return false;
        }
        const usize previousSize = Size_;
        if (previousSize != 0 && Data_ != nullptr) {
            detail::CopyBytes(fresh, Data_, previousSize);
        }
        ReleaseStorage();
        Data_ = fresh;
        Size_ = previousSize;
        Capacity_ = capacity;
        Owner_ = nullptr;
        return true;
    }

    bool Resize(usize size) noexcept {
        if (size > Capacity_ && !Reserve(size)) {
            return false;
        }
        if (size > Size_) {
            ftl::mem::Zero(Data_ + Size_, size - Size_);
        }
        Size_ = size;
        return true;
    }

    // Commits bytes already written through Data()/MutableView()/WritableSpan()
    // without zero-filling them; use Resize() when zero-initialization is needed.
    // Фиксирует уже записанные байты без зануления; Resize() нужен для нулей.
    bool Commit(usize size) noexcept {
        if (size > Capacity_) {
            return false;
        }
        Size_ = size;
        return true;
    }

    void Clear() noexcept {
        Size_ = 0;
    }

    bool Append(const void* data, usize size) noexcept {
        if (size == 0) {
            return true;
        }
        if (data == nullptr) {
            return false;
        }
        if (size > static_cast<usize>(-1) - Size_) {
            return false;
        }
        const uptr sourceAddress = reinterpret_cast<uptr>(data);
        const uptr dataAddress = reinterpret_cast<uptr>(Data_);
        usize sourceOffset = 0;
        bool aliased = false;
        if (Data_ != nullptr && sourceAddress >= dataAddress &&
            sourceAddress - dataAddress < Capacity_) {
            sourceOffset = static_cast<usize>(sourceAddress - dataAddress);
            if (sourceOffset > Size_ || size > Size_ - sourceOffset) {
                // Reallocation would invalidate a source outside committed data.
                return false;
            }
            aliased = true;
        }
        if (!EnsureWritable(size)) {
            return false;
        }
        const void* source = aliased
                                 ? static_cast<const void*>(Data_ + sourceOffset)
                                 : data;
        detail::CopyBytes(Data_ + Size_, source, size);
        Size_ += size;
        return true;
    }

    bool Append(ByteSpan span) noexcept {
        return Append(span.Data, span.Length);
    }

    bool Push(u8 value) noexcept {
        return Append(&value, 1);
    }

    bool Consume(usize count) noexcept {
        if (count > Size_) {
            return false;
        }
        if (count == 0) {
            return true;
        }
        if (count < Size_) {
            ftl::mem::Move(Data_, Data_ + count, Size_ - count);
        }
        Size_ -= count;
        return true;
    }

    [[nodiscard]] ByteSpan Slice(usize offset, usize length) const noexcept {
        ByteSpan out;
        (void)View().TrySlice(offset, length, &out);
        return out;
    }

private:
    friend class BufferPoolCore;
    friend class BufferPool;

    Buffer(u8* adoptedData, usize capacity) noexcept
        : Data_(adoptedData), Size_(0), Capacity_(capacity),
          Owner_(nullptr) {}

    bool EnsureWritable(usize extra) noexcept {
        if (extra <= Capacity_ - Size_) {
            return true;
        }
        if (extra > static_cast<usize>(-1) - Size_) {
            return false;
        }
        const usize required = Size_ + extra;
        usize grown = Capacity_ == 0 ? 64 : Capacity_;
        while (grown < required) {
            if (grown > static_cast<usize>(-1) / 2) {
                grown = required;
                break;
            }
            grown *= 2;
        }
        return Reserve(grown);
    }

    void ReleaseStorage() noexcept;

    u8* Data_;
    usize Size_;
    usize Capacity_;
    BufferPoolCore* Owner_;
};

// ---------------------------------------------------------------------------
// BufferPoolCore: refcounted pool state shared with acquired buffers.
// Keeps block ownership valid when buffers outlive the BufferPool object.
// Общее состояние пула с подсчётом ссылок: буферы переживают BufferPool.
// ---------------------------------------------------------------------------
class BufferPoolCore {
public:
    struct Stats {
        u64 Allocated;
        u64 Cached;
        u64 InUse;
        u64 Hits;
        u64 Misses;
        u64 Exhausted;
        u64 ForeignReleases;
    };

    BufferPoolCore(usize blockSize, usize blockCount) noexcept
        : BlockSize_(blockSize), MaxBlocks_(blockCount), Created_(0),
          FreeCount_(0), InUse_(0), Hits_(0), Misses_(0), Exhausted_(0),
          ForeignReleases_(0), FreeList_(nullptr), Shutdown_(false),
          RefCount_(1), Lock_() {
        static_assert(alignof(BufferPoolCore) <= ftl::mt::kAllocAlignment,
                      "BufferPoolCore alignment exceeds allocator alignment");
        if (BlockSize_ < 16 || MaxBlocks_ == 0) {
            MaxBlocks_ = 0;
            return;
        }
        FreeList_ = static_cast<u8**>(ftl::mt::alloc(sizeof(u8*) * MaxBlocks_, alignof(u8*)));
        if (FreeList_ == nullptr) {
            MaxBlocks_ = 0;
        }
    }

    ~BufferPoolCore() noexcept {
        if (FreeList_ != nullptr) {
            for (usize i = 0; i < FreeCount_; ++i) {
                ReleaseRaw(FreeList_[i]);
            }
            ftl::mt::dealloc(FreeList_);
            FreeList_ = nullptr;
        }
    }

    BufferPoolCore(const BufferPoolCore&) = delete;
    BufferPoolCore& operator=(const BufferPoolCore&) = delete;

    void Retain() noexcept {
        (void)RefCount_.fetch_add(1u, ftl::MemoryOrder::Relaxed);
    }

    void ReleaseRef() noexcept {
        if (RefCount_.fetch_sub(1u, ftl::MemoryOrder::AcqRel) == 1u) {
            this->~BufferPoolCore();
            ftl::mt::dealloc(this);
        }
    }

    [[nodiscard]] Buffer Acquire() noexcept {
        u8* raw = nullptr;
        bool allocatedNow = false;
        {
            ftl::mt::LockGuard<ftl::mt::Mutex> guard(Lock_);
            if (Shutdown_ || MaxBlocks_ == 0 || FreeList_ == nullptr) {
                return Buffer();
            }
            if (FreeCount_ != 0) {
                --FreeCount_;
                raw = FreeList_[FreeCount_];
                ++Hits_;
            } else if (Created_ < MaxBlocks_) {
                ++Created_;
                ++Misses_;
                allocatedNow = true;
            } else {
                ++Exhausted_;
                return Buffer();
            }
            ++InUse_;
        }
        if (allocatedNow) {
            raw = AllocateRaw(BlockSize_);
            if (raw == nullptr) {
                ftl::mt::LockGuard<ftl::mt::Mutex> guard(Lock_);
                if (Created_ > 0) {
                    --Created_;
                }
                if (InUse_ > 0) {
                    --InUse_;
                }
                if (Misses_ > 0) {
                    --Misses_;
                }
                return Buffer();
            }
        }
        Buffer buffer(raw, BlockSize_);
        buffer.Owner_ = this;
        Retain();
        return buffer;
    }

    void Release(Buffer&& buffer) noexcept {
        if (buffer.Owner_ == this) {
            RecycleFromBuffer(buffer);
            ReleaseRef();
            return;
        }
        if (buffer.Owner_ != nullptr) {
            BufferPoolCore* owner = buffer.Owner_;
            {
                ftl::mt::LockGuard<ftl::mt::Mutex> guard(Lock_);
                ++ForeignReleases_;
            }
            owner->RecycleFromBuffer(buffer);
            owner->ReleaseRef();
            return;
        }
        if (buffer.Data_ == nullptr && buffer.Capacity_ == 0) {
            return;
        }
        {
            ftl::mt::LockGuard<ftl::mt::Mutex> guard(Lock_);
            ++ForeignReleases_;
        }
        buffer.ReleaseStorage();
    }

    [[nodiscard]] Stats GetStats() const noexcept {
        ftl::mt::LockGuard<ftl::mt::Mutex> guard(Lock_);
        Stats stats{};
        stats.Allocated = static_cast<u64>(Created_);
        stats.Cached = static_cast<u64>(FreeCount_);
        stats.InUse = static_cast<u64>(InUse_);
        stats.Hits = Hits_;
        stats.Misses = Misses_;
        stats.Exhausted = Exhausted_;
        stats.ForeignReleases = ForeignReleases_;
        return stats;
    }

    [[nodiscard]] usize BlockSize() const noexcept { return BlockSize_; }

    [[nodiscard]] usize Capacity() const noexcept {
        ftl::mt::LockGuard<ftl::mt::Mutex> guard(Lock_);
        return MaxBlocks_;
    }

    // Detaches the pool object: frees cached blocks immediately and makes
    // later buffer releases free their blocks directly. Live buffers keep the
    // core alive through their own references.
    void Shutdown() noexcept {
        u8** list = nullptr;
        usize count = 0;
        {
            ftl::mt::LockGuard<ftl::mt::Mutex> guard(Lock_);
            if (Shutdown_) {
                return;
            }
            Shutdown_ = true;
            list = FreeList_;
            count = FreeCount_;
            FreeList_ = nullptr;
            FreeCount_ = 0;
            MaxBlocks_ = 0;
        }
        if (list != nullptr) {
            for (usize i = 0; i < count; ++i) {
                ReleaseRaw(list[i]);
            }
            ftl::mt::dealloc(list);
        }
    }

private:
    friend class Buffer;
    friend class BufferPool;

    // Returns an owned block to the free list and balances InUse_. Called by
    // Release() and by Buffer destruction; clears the buffer either way.
    void RecycleFromBuffer(Buffer& buffer) noexcept {
        if (buffer.Owner_ == this) {
            buffer.Owner_ = nullptr;
        }
        if (buffer.Data_ == nullptr && buffer.Capacity_ == 0) {
            return;
        }
        const bool pooledShape =
            buffer.Data_ != nullptr && buffer.Capacity_ == BlockSize_;
        if (!pooledShape) {
            u8* raw = buffer.Data_;
            buffer.Data_ = nullptr;
            buffer.Size_ = 0;
            buffer.Capacity_ = 0;
            buffer.Owner_ = nullptr;
            if (raw != nullptr) {
                ftl::mt::dealloc(raw);
            }
            ftl::mt::LockGuard<ftl::mt::Mutex> guard(Lock_);
            if (InUse_ > 0) {
                --InUse_;
            }
            if (Created_ > 0) {
                --Created_;
            }
            return;
        }
        u8* raw = buffer.Data_;
        buffer.Data_ = nullptr;
        buffer.Size_ = 0;
        buffer.Capacity_ = 0;
        buffer.Owner_ = nullptr;
        bool cache = false;
        {
            ftl::mt::LockGuard<ftl::mt::Mutex> guard(Lock_);
            if (!Shutdown_ && MaxBlocks_ != 0 && FreeList_ != nullptr &&
                FreeCount_ < MaxBlocks_) {
                FreeList_[FreeCount_] = raw;
                ++FreeCount_;
                cache = true;
            }
            if (InUse_ > 0) {
                --InUse_;
            }
        }
        if (!cache) {
            ReleaseRaw(raw);
        }
    }

    static u8* AllocateRaw(usize capacity) noexcept {
        return static_cast<u8*>(
            ftl::mt::alloc(capacity, ftl::mt::kAllocAlignment));
    }

    static void ReleaseRaw(u8* raw) noexcept {
        if (raw != nullptr) {
            ftl::mt::dealloc(raw);
        }
    }

    usize BlockSize_;
    usize MaxBlocks_;
    usize Created_;
    usize FreeCount_;
    usize InUse_;
    u64 Hits_;
    u64 Misses_;
    u64 Exhausted_;
    u64 ForeignReleases_;
    u8** FreeList_;
    bool Shutdown_;
    ftl::Atomic<u32> RefCount_;
    mutable ftl::mt::Mutex Lock_;
};

// ---------------------------------------------------------------------------
// BufferPool: bounded thread-safe pool of fixed-capacity buffers.
// The pool object is a non-movable handle to refcounted state; buffers may
// safely outlive it and are then freed directly on destruction.
// Пул буферов: потокобезопасный ограниченный пул буферов фиксированной ёмкости.
// Объект пула — подсчётная обёртка; буферы могут переживать её уничтожение.
// ---------------------------------------------------------------------------
class BufferPool {
public:
    using Stats = BufferPoolCore::Stats;

    BufferPool(usize blockSize, usize blockCount) noexcept : Core_(nullptr) {
        void* raw = ftl::mt::alloc(sizeof(BufferPoolCore), ftl::mt::kAllocAlignment);
        if (raw == nullptr) {
            return;
        }
        Core_ = ::new (ftl::Place, raw) BufferPoolCore(blockSize, blockCount);
    }

    ~BufferPool() noexcept {
        if (Core_ != nullptr) {
            Core_->Shutdown();
            Core_->ReleaseRef();
            Core_ = nullptr;
        }
    }

    BufferPool(const BufferPool&) = delete;
    BufferPool& operator=(const BufferPool&) = delete;

    [[nodiscard]] Buffer Acquire() noexcept {
        if (Core_ == nullptr) {
            return Buffer();
        }
        return Core_->Acquire();
    }

    void Release(Buffer&& buffer) noexcept {
        if (Core_ != nullptr) {
            Core_->Release(static_cast<Buffer&&>(buffer));
            return;
        }
        buffer.ReleaseStorage();
    }

    [[nodiscard]] Stats GetStats() const noexcept {
        Stats stats{};
        if (Core_ == nullptr) {
            return stats;
        }
        return Core_->GetStats();
    }

    [[nodiscard]] usize BlockSize() const noexcept {
        return Core_ != nullptr ? Core_->BlockSize() : 0;
    }

    [[nodiscard]] usize Capacity() const noexcept {
        return Core_ != nullptr ? Core_->Capacity() : 0;
    }

private:
    BufferPoolCore* Core_;
};

inline void Buffer::ReleaseStorage() noexcept {
    if (Owner_ != nullptr) {
        BufferPoolCore* owner = Owner_;
        Owner_ = nullptr;
        owner->RecycleFromBuffer(*this);
        owner->ReleaseRef();
        return;
    }
    if (Data_ != nullptr) {
        ftl::mt::dealloc(Data_);
    }
    Data_ = nullptr;
    Size_ = 0;
    Capacity_ = 0;
    Owner_ = nullptr;
}

// ---------------------------------------------------------------------------
// Endian-aware bounds-checked codecs.
// Кодеки с проверкой границ и порядком байт.
// ---------------------------------------------------------------------------
enum class Endian : u8 { Little = 0, Big = 1 };

class ByteReader {
public:
    explicit ByteReader(ByteSpan view, Endian endian = Endian::Big) noexcept
        : View_(view), Offset_(0), BigEndian_(endian == Endian::Big),
          LastError_(NetError::None) {}

    [[nodiscard]] usize Position() const noexcept { return Offset_; }
    [[nodiscard]] usize Remaining() const noexcept { return View_.Length - Offset_; }
    [[nodiscard]] bool Empty() const noexcept { return Remaining() == 0; }
    [[nodiscard]] NetError LastError() const noexcept { return LastError_; }
    void Reset() noexcept { Offset_ = 0; LastError_ = NetError::None; }

    bool Skip(usize count) noexcept {
        if (count != 0 && (View_.Data == nullptr || count > Remaining())) {
            LastError_ = View_.Data == nullptr ? NetError::InvalidArgument
                                               : NetError::BufferEmpty;
            return false;
        }
        Offset_ += count;
        return true;
    }

    bool ReadU8(u8* out) noexcept {
        if (out == nullptr) {
            LastError_ = NetError::InvalidArgument;
            return false;
        }
        return ReadBytes(out, 1);
    }
    bool ReadU16(u16* out) noexcept {
        if (out == nullptr) {
            LastError_ = NetError::InvalidArgument;
            return false;
        }
        u8 bytes[2];
        if (!ReadBytes(bytes, 2)) {
            return false;
        }
        *out = detail::LoadU16(bytes, BigEndian_);
        return true;
    }
    bool ReadU32(u32* out) noexcept {
        if (out == nullptr) {
            LastError_ = NetError::InvalidArgument;
            return false;
        }
        u8 bytes[4];
        if (!ReadBytes(bytes, 4)) {
            return false;
        }
        *out = detail::LoadU32(bytes, BigEndian_);
        return true;
    }
    bool ReadU64(u64* out) noexcept {
        if (out == nullptr) {
            LastError_ = NetError::InvalidArgument;
            return false;
        }
        u8 bytes[8];
        if (!ReadBytes(bytes, 8)) {
            return false;
        }
        *out = detail::LoadU64(bytes, BigEndian_);
        return true;
    }
    bool ReadI16(i16* out) noexcept {
        if (out == nullptr) {
            LastError_ = NetError::InvalidArgument;
            return false;
        }
        u16 value = 0;
        if (!ReadU16(&value)) {
            return false;
        }
        *out = static_cast<i16>(value);
        return true;
    }
    bool ReadI32(i32* out) noexcept {
        if (out == nullptr) {
            LastError_ = NetError::InvalidArgument;
            return false;
        }
        u32 value = 0;
        if (!ReadU32(&value)) {
            return false;
        }
        *out = static_cast<i32>(value);
        return true;
    }
    bool ReadI64(i64* out) noexcept {
        if (out == nullptr) {
            LastError_ = NetError::InvalidArgument;
            return false;
        }
        u64 value = 0;
        if (!ReadU64(&value)) {
            return false;
        }
        *out = static_cast<i64>(value);
        return true;
    }

    FTL_NET_ALWAYS_INLINE bool ReadVarU64(u64* out) noexcept {
        if (out == nullptr) {
            LastError_ = NetError::InvalidArgument;
            return false;
        }
        const usize initialOffset = Offset_;
        u64 result = 0;
        u32 shift = 0;
        for (u32 i = 0; i < 10; ++i) {
            u8 byte = 0;
            if (!ReadU8(&byte)) {
                Offset_ = initialOffset;
                return false;
            }
            if (i == 9 && (byte & 0xFEu) != 0) {
                Offset_ = initialOffset;
                LastError_ = NetError::Overflow;
                return false;
            }
            result |= static_cast<u64>(byte & 0x7Fu) << shift;
            if ((byte & 0x80u) == 0) {
                *out = result;
                return true;
            }
            shift += 7;
        }
        Offset_ = initialOffset;
        LastError_ = NetError::Overflow;
        return false;
    }

    FTL_NET_ALWAYS_INLINE bool ReadBytes(void* dst, usize count) noexcept {
        if (count == 0) {
            return true;
        }
        if (dst == nullptr || View_.Data == nullptr) {
            LastError_ = NetError::InvalidArgument;
            return false;
        }
        if (count > Remaining()) {
            LastError_ = NetError::BufferEmpty;
            return false;
        }
        detail::CopyBytes(dst, View_.Data + Offset_, count);
        Offset_ += count;
        return true;
    }

    bool ReadSpan(usize count, ByteSpan* out) noexcept {
        if (out == nullptr) {
            LastError_ = NetError::InvalidArgument;
            return false;
        }
        if (count != 0 && View_.Data == nullptr) {
            LastError_ = NetError::InvalidArgument;
            return false;
        }
        if (count > Remaining()) {
            LastError_ = NetError::BufferEmpty;
            return false;
        }
        *out = ByteSpan(View_.Data != nullptr ? View_.Data + Offset_ : nullptr,
                        count);
        Offset_ += count;
        return true;
    }

    bool ReadLengthPrefixedSpan(usize maxLength, ByteSpan* out) noexcept {
        if (out == nullptr) {
            LastError_ = NetError::InvalidArgument;
            return false;
        }
        u32 length = 0;
        if (!ReadU32(&length)) {
            return false;
        }
        if (static_cast<usize>(length) > maxLength) {
            LastError_ = NetError::MessageTooLarge;
            return false;
        }
        return ReadSpan(static_cast<usize>(length), out);
    }

private:
    ByteSpan View_;
    usize Offset_;
    bool BigEndian_;
    NetError LastError_;
};

class ByteWriter {
public:
    explicit ByteWriter(MutableByteSpan view,
                        Endian endian = Endian::Big) noexcept
        : View_(view), Offset_(0), BigEndian_(endian == Endian::Big),
          LastError_(NetError::None) {}

    [[nodiscard]] usize Written() const noexcept { return Offset_; }
    [[nodiscard]] usize Remaining() const noexcept { return View_.Length - Offset_; }
    [[nodiscard]] NetError LastError() const noexcept { return LastError_; }

    bool WriteU8(u8 value) noexcept {
        return WriteBytes(&value, 1);
    }
    bool WriteU16(u16 value) noexcept {
        u8 bytes[2];
        detail::StoreU16(bytes, value, BigEndian_);
        return WriteBytes(bytes, 2);
    }
    bool WriteU32(u32 value) noexcept {
        u8 bytes[4];
        detail::StoreU32(bytes, value, BigEndian_);
        return WriteBytes(bytes, 4);
    }
    bool WriteU64(u64 value) noexcept {
        u8 bytes[8];
        detail::StoreU64(bytes, value, BigEndian_);
        return WriteBytes(bytes, 8);
    }
    bool WriteI16(i16 value) noexcept {
        return WriteU16(static_cast<u16>(value));
    }
    bool WriteI32(i32 value) noexcept {
        return WriteU32(static_cast<u32>(value));
    }
    bool WriteI64(i64 value) noexcept {
        return WriteU64(static_cast<u64>(value));
    }

    FTL_NET_ALWAYS_INLINE bool WriteVarU64(u64 value) noexcept {
        u8 bytes[10];
        usize count = 0;
        do {
            u8 byte = static_cast<u8>(value & 0x7Fu);
            value >>= 7;
            if (value != 0) {
                byte |= 0x80u;
            }
            bytes[count++] = byte;
        } while (value != 0);
        return WriteBytes(bytes, count);
    }

    FTL_NET_ALWAYS_INLINE bool WriteBytes(const void* src, usize count) noexcept {
        if (count == 0) {
            return true;
        }
        if (src == nullptr || View_.Data == nullptr) {
            LastError_ = NetError::InvalidArgument;
            return false;
        }
        if (count > Remaining()) {
            LastError_ = NetError::BufferFull;
            return false;
        }
        detail::CopyBytes(View_.Data + Offset_, src, count);
        Offset_ += count;
        return true;
    }

    bool WriteLengthPrefixed(ByteSpan span, usize maxLength = detail::kDefaultMaxPayload) noexcept {
        if (span.Length != 0 && span.Data == nullptr) {
            LastError_ = NetError::InvalidArgument;
            return false;
        }
        if (span.Length > maxLength || span.Length > 0xFFFFFFFFu) {
            LastError_ = NetError::MessageTooLarge;
            return false;
        }
        if (!WriteU32(static_cast<u32>(span.Length))) {
            return false;
        }
        return WriteBytes(span.Data, span.Length);
    }

private:
    MutableByteSpan View_;
    usize Offset_;
    bool BigEndian_;
    NetError LastError_;
};

// ---------------------------------------------------------------------------
// CRC32 and framed messages with bounded length and checksum validation.
// CRC32 и кадры сообщений с ограниченной длиной и проверкой контрольной суммы.
// ---------------------------------------------------------------------------
namespace crc_detail {

struct Crc32Tables {
    u32 T[8][256];
};

constexpr Crc32Tables MakeCrc32Tables() noexcept {
    Crc32Tables tables{};
    for (u32 i = 0; i < 256u; ++i) {
        u32 value = i;
        for (u32 bit = 0; bit < 8u; ++bit) {
            value = (value & 1u) != 0u
                        ? (value >> 1u) ^ 0xEDB88320u
                        : value >> 1u;
        }
        tables.T[0][i] = value;
    }
    for (u32 slice = 1; slice < 8u; ++slice) {
        for (u32 i = 0; i < 256u; ++i) {
            const u32 previous = tables.T[slice - 1u][i];
            tables.T[slice][i] =
                (previous >> 8u) ^ tables.T[0][previous & 0xFFu];
        }
    }
    return tables;
}


} // namespace crc_detail

inline u32 Crc32(ByteSpan data, u32 seed = 0) noexcept {
    if (data.Data == nullptr) {
        return data.Length == 0 ? seed : 0;
    }
    static constexpr crc_detail::Crc32Tables kTables =
        crc_detail::MakeCrc32Tables();
    const auto& table = kTables.T;
    u32 crc = ~seed;
    const u8* bytes = data.Data;
    usize remaining = data.Length;
    while (remaining >= 8u) {
        u32 low = 0u;
        u32 high = 0u;
        for (u32 b = 0u; b < 4u; ++b) {
            low |= static_cast<u32>(bytes[b]) << (b * 8u);
            high |= static_cast<u32>(bytes[4u + b]) << (b * 8u);
        }
        low ^= crc;
        crc = table[7][low & 0xFFu] ^
              table[6][(low >> 8u) & 0xFFu] ^
              table[5][(low >> 16u) & 0xFFu] ^
              table[4][(low >> 24u) & 0xFFu] ^
              table[3][high & 0xFFu] ^
              table[2][(high >> 8u) & 0xFFu] ^
              table[1][(high >> 16u) & 0xFFu] ^
              table[0][(high >> 24u) & 0xFFu];
        bytes += 8;
        remaining -= 8u;
    }
    while (remaining != 0u) {
        crc = (crc >> 8u) ^ table[0][(crc ^ static_cast<u32>(*bytes)) & 0xFFu];
        ++bytes;
        --remaining;
    }
    return ~crc;
}

struct FrameView {
    u8 Version;
    u8 Flags;
    u16 Type;
    u32 Checksum;
    ByteSpan Payload;
};

inline NetError EncodeFrame(u16 type, u8 flags, ByteSpan payload,
                            MutableByteSpan output, usize* written,
                            u32 maxPayload = detail::kDefaultMaxPayload) noexcept {
    if (written == nullptr) {
        return NetError::InvalidArgument;
    }
    *written = 0;
    if (payload.Length > maxPayload || payload.Length > 0xFFFFFFFFu) {
        return NetError::MessageTooLarge;
    }
    if (payload.Length != 0 && payload.Data == nullptr) {
        return NetError::InvalidArgument;
    }
    if (output.Data == nullptr || output.Length < detail::kFrameHeaderSize ||
        payload.Length > output.Length - detail::kFrameHeaderSize) {
        return NetError::BufferFull;
    }
    u8* p = output.Data;
    detail::StoreU32(p, detail::kFrameMagic, true);
    p[4] = detail::kFrameVersion;
    p[5] = flags;
    detail::StoreU16(p + 6, type, true);
    detail::StoreU32(p + 8, static_cast<u32>(payload.Length), true);
    // Checksum authenticates magic/version/flags/type/length and payload.
    // Контрольная сумма покрывает magic/version/flags/type/length и payload.
    const u32 checksum = Crc32(payload, Crc32(ByteSpan(p, 12)));
    detail::StoreU32(p + 12, checksum, true);
    if (payload.Length != 0) {
        detail::CopyBytes(p + detail::kFrameHeaderSize, payload.Data, payload.Length);
    }
    *written = detail::kFrameHeaderSize + payload.Length;
    return NetError::None;
}

inline NetError TryDecodeFrame(ByteSpan input, FrameView* out, usize* consumed,
                               u32 maxPayload = detail::kDefaultMaxPayload,
                               bool verifyChecksum = true) noexcept {
    if (out == nullptr || consumed == nullptr) {
        return NetError::InvalidArgument;
    }
    *consumed = 0;
    if (input.Data == nullptr || input.Length < detail::kFrameHeaderSize) {
        return NetError::NeedMoreData;
    }
    const u8* p = input.Data;
    const u32 magic = detail::LoadU32(p, true);
    if (magic != detail::kFrameMagic) {
        return NetError::BadMagic;
    }
    if (p[4] != detail::kFrameVersion) {
        return NetError::BadVersion;
    }
    const u8 flags = p[5];
    const u16 type = detail::LoadU16(p + 6, true);
    const u32 length = detail::LoadU32(p + 8, true);
    const u32 checksum = detail::LoadU32(p + 12, true);
    if (length > maxPayload) {
        return NetError::MessageTooLarge;
    }
    if (input.Length < detail::kFrameHeaderSize ||
        static_cast<usize>(length) > input.Length - detail::kFrameHeaderSize) {
        return NetError::NeedMoreData;
    }
    const usize total = detail::kFrameHeaderSize + static_cast<usize>(length);
    const ByteSpan payload(p + detail::kFrameHeaderSize, length);
    if (verifyChecksum &&
        Crc32(payload, Crc32(ByteSpan(p, 12))) != checksum) {
        return NetError::ChecksumMismatch;
    }
    out->Version = p[4];
    out->Flags = flags;
    out->Type = type;
    out->Checksum = checksum;
    out->Payload = payload;
    *consumed = total;
    return NetError::None;
}

// Streaming decoder for fragmented input. Returned views remain valid until
// the next Append/Reset call; consume them before appending more data.
// Потоковый декодер для фрагментированного ввода. Возвращённые view валидны
// до следующего Append/Reset; обрабатывай их до добавления новых данных.
class FrameDecoder {
public:
    explicit FrameDecoder(u32 maxPayload = detail::kDefaultMaxPayload) noexcept
        : Storage_(), MaxPayload_(maxPayload), ReadOffset_(0),
          LastError_(NetError::None), ExternalData_(nullptr),
          ExternalCapacity_(0), ExternalLength_(0) {}

    // Bind caller-owned fixed/pooled storage: Append/Commit/WritableSpan/NextFrame
    // then operate without any internal heap allocation or extra copy.
    // Привязать фиксированное/пуловое хранилище вызывающего: без heap и копий.
    [[nodiscard]] bool BindExternal(
        MutableByteSpan storage,
        u32 maxPayload = detail::kDefaultMaxPayload) noexcept {
        Storage_.Clear();
        ReadOffset_ = 0;
        LastError_ = NetError::None;
        ExternalData_ = storage.Data;
        ExternalCapacity_ = storage.Data != nullptr ? storage.Length : 0;
        ExternalLength_ = 0;
        MaxPayload_ = maxPayload;
        return storage.Data != nullptr || storage.Length == 0;
    }

    [[nodiscard]] bool IsExternal() const noexcept {
        return ExternalData_ != nullptr;
    }

    // Recv directly into the returned span, then call Commit(written).
    // Принимать данные прямо в возвращённый span, затем вызвать Commit.
    [[nodiscard]] MutableByteSpan WritableSpan() noexcept {
        if (ExternalData_ == nullptr) {
            return Storage_.WritableSpan();
        }
        if (ReadOffset_ != 0) {
            CompactConsumed();
        }
        if (ExternalLength_ >= ExternalCapacity_) {
            return MutableByteSpan();
        }
        return MutableByteSpan(ExternalData_ + ExternalLength_,
                               ExternalCapacity_ - ExternalLength_);
    }

    [[nodiscard]] NetError Commit(usize length) noexcept {
        if (ExternalData_ == nullptr) {
            const usize current = Storage_.Size();
            if (length > Storage_.Capacity() - current) {
                LastError_ = NetError::BufferFull;
                return LastError_;
            }
            if (!Storage_.Commit(current + length)) {
                LastError_ = NetError::BufferFull;
                return LastError_;
            }
            return NetError::None;
        }
        if (length > ExternalCapacity_ - ExternalLength_) {
            LastError_ = NetError::BufferFull;
            return LastError_;
        }
        ExternalLength_ += length;
        return NetError::None;
    }

    [[nodiscard]] NetError Append(const void* data, usize length) noexcept {
        if (length == 0) {
            return NetError::None;
        }
        if (data == nullptr) {
            return NetError::InvalidArgument;
        }
        const usize payloadLimit = static_cast<usize>(MaxPayload_);
        const usize maximum =
            payloadLimit > static_cast<usize>(-1) - detail::kFrameHeaderSize
                ? static_cast<usize>(-1)
                : detail::kFrameHeaderSize + payloadLimit;
        const usize size = DataSize();
        const usize buffered = size >= ReadOffset_ ? size - ReadOffset_ : 0;
        if (length > maximum || buffered > maximum - length) {
            LastError_ = NetError::MessageTooLarge;
            return LastError_;
        }
        if (ReadOffset_ != 0) {
            CompactConsumed();
        }
        const usize current = DataSize();
        if (ExternalData_ != nullptr) {
            if (length > ExternalCapacity_ - current) {
                LastError_ = NetError::BufferFull;
                return LastError_;
            }
            detail::CopyBytes(ExternalData_ + current, data, length);
            ExternalLength_ = current + length;
            return NetError::None;
        }
        if (!Storage_.Append(data, length)) {
            LastError_ = NetError::OutOfMemory;
            return LastError_;
        }
        return NetError::None;
    }

    [[nodiscard]] bool NextFrame(FrameView* out, NetError* error = nullptr) noexcept {
        if (out == nullptr) {
            if (error != nullptr) {
                *error = NetError::InvalidArgument;
            }
            return false;
        }
        usize consumed = 0;
        const usize size = DataSize();
        ByteSpan pending;
        if (DataPtr() != nullptr && ReadOffset_ < size) {
            pending = ByteSpan(DataPtr() + ReadOffset_, size - ReadOffset_);
        }
        const NetError result = TryDecodeFrame(
            pending, out, &consumed, MaxPayload_, true);
        if (result == NetError::None) {
            ReadOffset_ += consumed;
            if (error != nullptr) {
                *error = NetError::None;
            }
            return true;
        }
        if (result == NetError::NeedMoreData) {
            if (error != nullptr) {
                *error = NetError::NeedMoreData;
            }
            return false;
        }
        LastError_ = result;
        if (error != nullptr) {
            *error = result;
        }
        return false;
    }

    void Reset() noexcept {
        Storage_.Clear();
        ExternalLength_ = 0;
        ReadOffset_ = 0;
        LastError_ = NetError::None;
    }

    [[nodiscard]] usize Buffered() const noexcept {
        const usize size = DataSize();
        return size >= ReadOffset_ ? size - ReadOffset_ : 0;
    }
    [[nodiscard]] NetError LastError() const noexcept { return LastError_; }
    [[nodiscard]] u32 MaxPayload() const noexcept { return MaxPayload_; }

private:
    u8* DataPtr() noexcept {
        return ExternalData_ != nullptr ? ExternalData_ : Storage_.Data();
    }
    const u8* DataPtr() const noexcept {
        return ExternalData_ != nullptr ? ExternalData_ : Storage_.Data();
    }
    usize DataSize() const noexcept {
        return ExternalData_ != nullptr ? ExternalLength_ : Storage_.Size();
    }
    void SetDataSize(usize size) noexcept {
        if (ExternalData_ != nullptr) {
            ExternalLength_ = size <= ExternalCapacity_ ? size : ExternalCapacity_;
        } else {
            (void)Storage_.Resize(size);
        }
    }
    void CompactConsumed() noexcept {
        const usize size = DataSize();
        if (ReadOffset_ >= size) {
            SetDataSize(0);
            ReadOffset_ = 0;
            return;
        }
        if (ReadOffset_ == 0) {
            return;
        }
        const usize remaining = size - ReadOffset_;
        ftl::mem::Move(DataPtr(), DataPtr() + ReadOffset_, remaining);
        SetDataSize(remaining);
        ReadOffset_ = 0;
    }

    Buffer Storage_;
    u32 MaxPayload_;
    usize ReadOffset_;
    NetError LastError_;
    u8* ExternalData_;
    usize ExternalCapacity_;
    usize ExternalLength_;
};

// ---------------------------------------------------------------------------
// Zero-cost transport adapter table (no virtual calls, no RTTI).
// Таблица адаптера транспорта без виртуальных вызовов и RTTI.
// ---------------------------------------------------------------------------
struct IoResult {
    NetError Error;
    usize Bytes;
};

using IoReadFn = IoResult (*)(void* context, MutableByteSpan output) noexcept;
using IoWriteFn = IoResult (*)(void* context, ByteSpan input) noexcept;
using IoCloseFn = void (*)(void* context) noexcept;

struct TransportOps {
    void* Context;
    IoReadFn Read;
    IoWriteFn Write;
    IoCloseFn Close;

    [[nodiscard]] bool Valid() const noexcept {
        return Read != nullptr && Write != nullptr;
    }
};

// Packet metadata convenience wrapper around an allocator-backed payload.
// Удобная обёртка метаданных пакета вокруг payload на аллокаторе.
struct Packet {
    Buffer Payload;
    u32 StreamId = 0;
    u16 Type = 0;
    u16 Flags = 0;
    u64 TimestampTicks = 0;
};

// ===========================================================================
// Cross-platform socket layer / Кроссплатформенный сокетный слой
// ===========================================================================
// Cross-platform socket layer.
// Кроссплатформенный сокетный слой.
//
// Backends / Бэкенды:
//   - POSIX (Linux, macOS, BSD, Android, iOS): full implementation.
//   - Windows Winsock2 (_WIN32): link with ws2_32; unverified on Linux host.
//   - Emscripten (__EMSCRIPTEN__): POSIX socket emulation; blocking calls can
//     block the browser main thread, use a worker/pthread or Asyncify.
//   - lwIP/FreeRTOS (FTL_SOCKET_LWIP): includes <lwip/sockets.h> by default;
//     override with FTL_SOCKET_LWIP_HEADER or define FTL_SOCKET_LWIP_PREINCLUDED
//     if lwIP headers are included before this header. Polling uses select().
//     IPv6 requires LWIP_IPV6=1; IPv4-only builds set FTL_SOCKET_HAS_IPV6=0.
//   - Custom kernel/RTOS transports: install SocketBackendHooks with
//     InstallSocketBackendHooks() before opening sockets.
//
// All functions are noexcept and report failures through SocketError,
// SocketResult or SocketIoResult. No exceptions, no RTTI, no virtual calls.
// Address parsing/formatting never allocates.

#if defined(_WIN32)
using NativeSocket = SOCKET;
using SocketLength = int;
inline constexpr NativeSocket kInvalidSocket =
    static_cast<NativeSocket>(~static_cast<NativeSocket>(0));
#else
using NativeSocket = int;
using SocketLength = socklen_t;
inline constexpr NativeSocket kInvalidSocket = static_cast<NativeSocket>(-1);
#endif

inline constexpr i32 kTimeoutInfinite = -1;
inline constexpr i32 kTimeoutImmediate = 0;

// ---------------------------------------------------------------------------
// Errors and results / Ошибки и результаты
// ---------------------------------------------------------------------------
enum class SocketError : u32 {
    None = 0,
    InvalidArgument,
    WouldBlock,
    Timeout,
    Closed,
    ConnectionRefused,
    ConnectionReset,
    AddressInUse,
    AddressNotAvailable,
    NotConnected,
    AlreadyConnected,
    InProgress,
    PermissionDenied,
    NotSupported,
    NetworkUnreachable,
    HostUnreachable,
    MessageTooLarge,
    BrokenPipe,
    System
};

const char* SocketErrorName(SocketError error) noexcept;

struct SocketResult {
    SocketError Error = SocketError::None;
    i32 SystemError = 0;
    usize Bytes = 0;

    [[nodiscard]] bool Ok() const noexcept { return Error == SocketError::None; }
    explicit operator bool() const noexcept { return Ok(); }

    static SocketResult Success() noexcept { return SocketResult{}; }
    static SocketResult SuccessBytes(usize bytes) noexcept {
        SocketResult result;
        result.Bytes = bytes;
        return result;
    }
    static SocketResult Failure(SocketError error, i32 systemError = 0,
                                usize bytes = 0) noexcept {
        SocketResult result;
        result.Error = error;
        result.SystemError = systemError;
        result.Bytes = bytes;
        return result;
    }
};

struct SocketIoResult {
    SocketError Error = SocketError::None;
    usize Bytes = 0;
    i32 SystemError = 0;

    [[nodiscard]] bool Ok() const noexcept { return Error == SocketError::None; }
    explicit operator bool() const noexcept { return Ok(); }
    [[nodiscard]] bool WouldBlock() const noexcept {
        return Error == SocketError::WouldBlock;
    }

    static SocketIoResult Success(usize bytes = 0) noexcept {
        SocketIoResult result;
        result.Bytes = bytes;
        return result;
    }
    static SocketIoResult Failure(SocketError error, i32 systemError = 0,
                            usize bytes = 0) noexcept {
        SocketIoResult result;
        result.Error = error;
        result.Bytes = bytes;
        result.SystemError = systemError;
        return result;
    }
};

// ---------------------------------------------------------------------------
// Address / Адрес
// ---------------------------------------------------------------------------
enum class AddressFamily : u8 {
    Unspecified = 0,
    Ipv4 = 4,
    Ipv6 = 6
};

struct AddressString {
    char Data[64] = {};
    usize Length = 0;
    [[nodiscard]] const char* CStr() const noexcept { return Data; }
};

// Value-type endpoint: 16-byte address storage, no heap, no platform layout
// dependency. Bytes are stored in network order.
// Значимый тип адреса: 16 байт, без кучи и без зависимости от раскладки ОС.
class Address {
public:
    Address() noexcept = default;

    static Address AnyIpv4(u16 port = 0) noexcept;
    static Address AnyIpv6(u16 port = 0) noexcept;
    static Address LoopbackIpv4(u16 port = 0) noexcept;
    static Address LoopbackIpv6(u16 port = 0) noexcept;
    static Address Any(AddressFamily family, u16 port = 0) noexcept;
    static Address Loopback(AddressFamily family, u16 port = 0) noexcept;

    static bool FromIpv4Bytes(const u8 bytes[4], u16 port,
                              Address* out) noexcept;
    static bool FromIpv6Bytes(const u8 bytes[16], u16 port, u32 scopeId,
                              Address* out) noexcept;

    [[nodiscard]] bool Valid() const noexcept {
        return Family_ != AddressFamily::Unspecified;
    }
    [[nodiscard]] AddressFamily Family() const noexcept { return Family_; }
    [[nodiscard]] int NativeFamily() const noexcept;
    [[nodiscard]] u16 Port() const noexcept { return Port_; }
    bool SetPort(u16 port) noexcept;
    [[nodiscard]] u32 ScopeId() const noexcept { return ScopeId_; }
    bool SetScopeId(u32 scopeId) noexcept;

    [[nodiscard]] bool IsIpv4() const noexcept {
        return Family_ == AddressFamily::Ipv4;
    }
    [[nodiscard]] bool IsIpv6() const noexcept {
        return Family_ == AddressFamily::Ipv6;
    }
    [[nodiscard]] bool IsAny() const noexcept;
    [[nodiscard]] bool IsLoopback() const noexcept;

    [[nodiscard]] const u8* AddressBytes() const noexcept { return Bytes_; }
    [[nodiscard]] usize AddressSize() const noexcept;
    [[nodiscard]] SocketLength NativeSize() const noexcept;

    bool ToSockaddr(sockaddr_storage* out,
                    SocketLength* outLength = nullptr) const noexcept;
    bool ToSockaddr(sockaddr* out, SocketLength capacity,
                    SocketLength* outLength = nullptr) const noexcept;
    static bool FromSockaddr(const sockaddr* address, SocketLength length,
                             Address* out) noexcept;

    // Format / Формат: "ip:port" or "[ipv6]:port", always NUL-terminated.
    bool Format(char* out, usize capacity) const noexcept;
    bool FormatIp(char* out, usize capacity) const noexcept;
    AddressString ToString() const noexcept;

    bool operator==(const Address& other) const noexcept;
    bool operator!=(const Address& other) const noexcept {
        return !(*this == other);
    }

private:
    AddressFamily Family_ = AddressFamily::Unspecified;
    u16 Port_ = 0;
    u32 ScopeId_ = 0;
    u8 Bytes_[16] = {};
};

bool ParseIpv4(const char* text, Address* out, u16 port = 0) noexcept;
bool ParseIpv6(const char* text, Address* out, u16 port = 0) noexcept;
// Generic form / Общий разбор: "ip", "ip:port", "[ipv6]", "[ipv6]:port".
bool ParseAddress(const char* text, Address* out,
                  u16 defaultPort = 0) noexcept;

// ---------------------------------------------------------------------------
// Poll / Опрос готовности
// ---------------------------------------------------------------------------
enum class PollEvent : u32 {
    None = 0,
    Readable = 1u << 0,
    Writable = 1u << 1,
    Error = 1u << 2,
    HangUp = 1u << 3,
    Invalid = 1u << 4
};

inline constexpr PollEvent operator|(PollEvent a, PollEvent b) noexcept {
    return static_cast<PollEvent>(static_cast<u32>(a) |
                                  static_cast<u32>(b));
}
inline constexpr PollEvent operator&(PollEvent a, PollEvent b) noexcept {
    return static_cast<PollEvent>(static_cast<u32>(a) &
                                  static_cast<u32>(b));
}
inline PollEvent& operator|=(PollEvent& a, PollEvent b) noexcept {
    a = a | b;
    return a;
}
inline constexpr bool HasEvent(PollEvent set, PollEvent flag) noexcept {
    return (static_cast<u32>(set) & static_cast<u32>(flag)) != 0;
}

struct PollFd {
    NativeSocket Handle = kInvalidSocket;
    PollEvent Events = PollEvent::None;
    PollEvent Revents = PollEvent::None;
};

// timeoutMs: <0 infinite, 0 immediate, >0 milliseconds.
SocketResult Poll(PollFd* fds, usize count, i32 timeoutMs = kTimeoutInfinite,
                  i32* outReady = nullptr) noexcept;

// ---------------------------------------------------------------------------
// Shutdown and backend hooks / Завершение и хуки бэкенда
// ---------------------------------------------------------------------------
enum class ShutdownMode : u8 {
    Receive = 0,
    Send = 1,
    Both = 2
};

enum class BackendKind : u32 {
    Os = 0,
    Winsock = 1,
    Emscripten = 2,
    Lwip = 3,
    Custom = 4
};

// Function-pointer transport table. Required hooks must be non-null; optional
// hooks may be null (operation returns NotSupported). Hooks report the native
// error through outSystem when it is non-null.
// Таблица указателей функций; обязательные хуки не могут быть null.
struct SocketBackendHooks {
    const char* Name = nullptr;

    SocketError (*Open)(int family, int type, int protocol,
                        NativeSocket* outHandle, i32* outSystem) noexcept = nullptr;
    SocketError (*Close)(NativeSocket handle) noexcept = nullptr;
    SocketError (*Bind)(NativeSocket handle, const sockaddr* address,
                        SocketLength length, i32* outSystem) noexcept = nullptr;
    SocketError (*Listen)(NativeSocket handle, int backlog,
                          i32* outSystem) noexcept = nullptr;
    SocketError (*Accept)(NativeSocket handle, sockaddr* address,
                          SocketLength* length, NativeSocket* outHandle,
                          i32* outSystem) noexcept = nullptr;
    SocketError (*Connect)(NativeSocket handle, const sockaddr* address,
                           SocketLength length, i32* outSystem) noexcept = nullptr;
    SocketError (*Send)(NativeSocket handle, const void* data, usize size,
                        int flags, usize* outSent, i32* outSystem) noexcept = nullptr;
    SocketError (*Recv)(NativeSocket handle, void* data, usize size,
                        int flags, usize* outReceived,
                        i32* outSystem) noexcept = nullptr;
    SocketError (*Poll)(PollFd* fds, usize count, int timeoutMs,
                        i32* outReady, i32* outSystem) noexcept = nullptr;
    SocketError (*Shutdown)(NativeSocket handle, ShutdownMode mode,
                            i32* outSystem) noexcept = nullptr;
    SocketError (*SetNonBlocking)(NativeSocket handle, bool enabled,
                                  i32* outSystem) noexcept = nullptr;

    // Optional extensions / Необязательные расширения.
    SocketError (*GetLocalAddress)(NativeSocket handle, Address* out,
                                   i32* outSystem) noexcept = nullptr;
    SocketError (*GetPeerAddress)(NativeSocket handle, Address* out,
                                  i32* outSystem) noexcept = nullptr;
    SocketError (*SetNoDelay)(NativeSocket handle, bool enabled,
                              i32* outSystem) noexcept = nullptr;
    SocketError (*SetReuseAddress)(NativeSocket handle, bool enabled,
                                   i32* outSystem) noexcept = nullptr;
    SocketError (*SetBroadcast)(NativeSocket handle, bool enabled,
                                i32* outSystem) noexcept = nullptr;
    SocketError (*GetSocketError)(NativeSocket handle, i32* outSystem) noexcept = nullptr;
    SocketError (*SendTo)(NativeSocket handle, const void* data, usize size,
                          int flags, const sockaddr* destination,
                          SocketLength destinationLength, usize* outSent,
                          i32* outSystem) noexcept = nullptr;
    SocketError (*RecvFrom)(NativeSocket handle, void* data, usize size,
                            int flags, sockaddr* sender,
                            SocketLength* senderLength, usize* outReceived,
                            i32* outSystem) noexcept = nullptr;
};

// Installs custom hooks (copied) or resets to the OS backend when hooks is
// null. Returns false if a required hook is null. Install before opening
// sockets or while no sockets are in use; swapping hooks concurrently with
// active socket operations is not synchronized.
bool InstallSocketBackendHooks(const SocketBackendHooks* hooks) noexcept;
inline bool set_socket_backend_hooks(const SocketBackendHooks* hooks) noexcept {
    return InstallSocketBackendHooks(hooks);
}
BackendKind GetBackendKind() noexcept;
const char* GetBackendName(BackendKind kind) noexcept;
const char* GetBackendName() noexcept;

// ---------------------------------------------------------------------------
// RAII socket handle / RAII-дескриптор сокета
// ---------------------------------------------------------------------------
class Socket {
public:
    Socket() noexcept = default;
    ~Socket() noexcept;
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;
    Socket(Socket&& other) noexcept;
    Socket& operator=(Socket&& other) noexcept;

    [[nodiscard]] bool IsOpen() const noexcept {
        return Handle_ != kInvalidSocket;
    }
    [[nodiscard]] bool IsNonBlocking() const noexcept { return NonBlocking_; }
    [[nodiscard]] NativeSocket Native() const noexcept { return Handle_; }

    SocketResult Open(AddressFamily family, int type,
                      int protocol = 0) noexcept;
    SocketResult OpenIpv4(int type, int protocol = 0) noexcept;
    SocketResult OpenIpv6(int type, int protocol = 0) noexcept;
    SocketResult Adopt(NativeSocket handle) noexcept;
    NativeSocket Release() noexcept;

    SocketResult Close() noexcept;
    SocketResult Bind(const Address& address) noexcept;
    SocketResult Listen(int backlog = 128) noexcept;
    SocketResult Accept(Address* peer, Socket* outSocket) noexcept;
    SocketResult Connect(const Address& address) noexcept;
    SocketResult Shutdown(ShutdownMode mode) noexcept;

    SocketResult SetNonBlocking(bool enabled) noexcept;
    SocketResult SetNoDelay(bool enabled) noexcept;
    SocketResult SetReuseAddress(bool enabled) noexcept;
    SocketResult SetBroadcast(bool enabled) noexcept;

    SocketResult GetLocalAddress(Address* out) const noexcept;
    SocketResult GetPeerAddress(Address* out) const noexcept;

    SocketIoResult Send(const void* data, usize size, int flags = 0) noexcept;
    SocketIoResult Recv(void* data, usize size, int flags = 0) noexcept;
    SocketIoResult SendTo(const void* data, usize size,
                          const Address& destination,
                          int flags = 0) noexcept;
    SocketIoResult RecvFrom(void* data, usize size,
                            Address* sender = nullptr,
                            int flags = 0) noexcept;

    [[nodiscard]] SocketError GetSocketError(i32* outSystem = nullptr) const noexcept;

private:
    explicit Socket(NativeSocket handle) noexcept : Handle_(handle) {}
    NativeSocket Handle_ = kInvalidSocket;
    bool NonBlocking_ = false;
    friend class TcpListener;
    friend class TcpStream;
    friend class UdpSocket;
};

// ---------------------------------------------------------------------------
// TCP listener / TCP-слушатель
// ---------------------------------------------------------------------------
class TcpStream;

class TcpListener {
public:
    TcpListener() noexcept = default;
    ~TcpListener() noexcept = default;
    TcpListener(const TcpListener&) = delete;
    TcpListener& operator=(const TcpListener&) = delete;
    TcpListener(TcpListener&&) noexcept = default;
    TcpListener& operator=(TcpListener&&) noexcept = default;

    SocketResult Open(AddressFamily family = AddressFamily::Ipv4) noexcept;
    SocketResult OpenIpv4() noexcept;
    SocketResult OpenIpv6() noexcept;
    SocketResult SetReuseAddress(bool enabled) noexcept;
    SocketResult SetNonBlocking(bool enabled) noexcept;
    SocketResult Bind(const Address& local, bool reuseAddress = true) noexcept;
    SocketResult Listen(int backlog = 128) noexcept;
    SocketResult BindAndListen(const Address& local, int backlog = 128,
                               bool reuseAddress = true) noexcept;
    SocketResult LocalAddress(Address* out) const noexcept;
    SocketResult LocalPort(u16* outPort) const noexcept;
    SocketResult Accept(Address* peer, TcpStream* out,
                        i32 timeoutMs = kTimeoutInfinite) noexcept;
    SocketResult Close() noexcept;

    [[nodiscard]] bool IsOpen() const noexcept { return Socket_.IsOpen(); }
    [[nodiscard]] NativeSocket Native() const noexcept { return Socket_.Native(); }
    [[nodiscard]] Socket& Handle() noexcept { return Socket_; }
    [[nodiscard]] const Socket& Handle() const noexcept { return Socket_; }

private:
    Socket Socket_;
};

// ---------------------------------------------------------------------------
// TCP stream / TCP-поток
// ---------------------------------------------------------------------------
class TcpStream {
public:
    TcpStream() noexcept = default;
    explicit TcpStream(Socket&& socket) noexcept;
    ~TcpStream() noexcept = default;
    TcpStream(const TcpStream&) = delete;
    TcpStream& operator=(const TcpStream&) = delete;
    TcpStream(TcpStream&&) noexcept = default;
    TcpStream& operator=(TcpStream&&) noexcept = default;

    // Non-blocking connect handshake with poll; timeoutMs applies to connect.
    // Leaves socket blocking unless keepNonBlocking is true.
    // Неблокирующий connect с poll; по умолчанию оставляет сокет блокирующим.
    static SocketResult Connect(const Address& address, TcpStream* out,
                                i32 timeoutMs = kTimeoutInfinite,
                                bool keepNonBlocking = false) noexcept;

    SocketResult Close() noexcept;
    SocketResult Shutdown(ShutdownMode mode) noexcept;
    SocketResult ShutdownSend() noexcept;
    SocketResult ShutdownReceive() noexcept;
    SocketResult SetNoDelay(bool enabled) noexcept;
    SocketResult SetNonBlocking(bool enabled) noexcept;
    SocketResult LocalAddress(Address* out) const noexcept;
    SocketResult PeerAddress(Address* out) const noexcept;

    SocketResult SetSendTimeoutMs(i32 timeoutMs) noexcept;
    SocketResult SetRecvTimeoutMs(i32 timeoutMs) noexcept;
    [[nodiscard]] i32 SendTimeoutMs() const noexcept { return SendTimeoutMs_; }
    [[nodiscard]] i32 RecvTimeoutMs() const noexcept { return RecvTimeoutMs_; }

    SocketResult SendAll(const void* data, usize size) noexcept;
    SocketResult SendAll(const void* data, usize size, i32 timeoutMs) noexcept;
    SocketIoResult RecvSome(void* data, usize size) noexcept;
    SocketIoResult RecvSome(void* data, usize size, i32 timeoutMs) noexcept;
    SocketResult RecvExact(void* data, usize size) noexcept;
    SocketResult RecvExact(void* data, usize size, i32 timeoutMs) noexcept;

    [[nodiscard]] bool IsOpen() const noexcept { return Socket_.IsOpen(); }
    [[nodiscard]] NativeSocket Native() const noexcept { return Socket_.Native(); }
    [[nodiscard]] Socket& Handle() noexcept { return Socket_; }
    [[nodiscard]] const Socket& Handle() const noexcept { return Socket_; }

private:
    Socket Socket_;
    i32 SendTimeoutMs_ = kTimeoutInfinite;
    i32 RecvTimeoutMs_ = kTimeoutInfinite;
};

using TcpClient = TcpStream;

// ---------------------------------------------------------------------------
// UDP socket / UDP-сокет
// ---------------------------------------------------------------------------
class UdpSocket {
public:
    UdpSocket() noexcept = default;
    ~UdpSocket() noexcept = default;
    UdpSocket(const UdpSocket&) = delete;
    UdpSocket& operator=(const UdpSocket&) = delete;
    UdpSocket(UdpSocket&&) noexcept = default;
    UdpSocket& operator=(UdpSocket&&) noexcept = default;

    SocketResult Open(AddressFamily family = AddressFamily::Ipv4) noexcept;
    SocketResult OpenIpv4() noexcept;
    SocketResult OpenIpv6() noexcept;
    SocketResult Bind(const Address& local, bool reuseAddress = false) noexcept;
    SocketResult Connect(const Address& remote) noexcept;
    SocketResult SetReuseAddress(bool enabled) noexcept;
    SocketResult SetBroadcast(bool enabled) noexcept;
    SocketResult SetNonBlocking(bool enabled) noexcept;
    SocketResult LocalAddress(Address* out) const noexcept;
    SocketResult PeerAddress(Address* out) const noexcept;

    SocketIoResult SendTo(const void* data, usize size,
                          const Address& destination,
                          i32 timeoutMs = kTimeoutInfinite) noexcept;
    SocketIoResult Send(const void* data, usize size,
                        i32 timeoutMs = kTimeoutInfinite) noexcept;
    SocketIoResult RecvFrom(void* data, usize size,
                            Address* sender = nullptr,
                            i32 timeoutMs = kTimeoutInfinite) noexcept;
    SocketIoResult Recv(void* data, usize size,
                        i32 timeoutMs = kTimeoutInfinite) noexcept;

    SocketResult Close() noexcept;
    [[nodiscard]] bool IsOpen() const noexcept { return Socket_.IsOpen(); }
    [[nodiscard]] NativeSocket Native() const noexcept { return Socket_.Native(); }
    [[nodiscard]] Socket& Handle() noexcept { return Socket_; }
    [[nodiscard]] const Socket& Handle() const noexcept { return Socket_; }

private:
    Socket Socket_;
};

// ---------------------------------------------------------------------------
// Highload reactor server facade / Фасад высоконагруженного сервера
// ---------------------------------------------------------------------------

enum class ReactorBackendKind : u32 {
    None = 0,
    IoUring = 1,
    Epoll = 2,
    Kqueue = 3,
    Poll = 4,
    Select = 5
};

inline const char* ReactorBackendKindName(ReactorBackendKind kind) noexcept {
    switch (kind) {
        case ReactorBackendKind::None: return "none";
        case ReactorBackendKind::IoUring: return "io_uring";
        case ReactorBackendKind::Epoll: return "epoll";
        case ReactorBackendKind::Kqueue: return "kqueue";
        case ReactorBackendKind::Poll: return "poll";
        case ReactorBackendKind::Select: return "select";
    }
    return "unknown";
}

inline ReactorBackendKind DetectBestBackend() noexcept {
#if FTL_REACTOR_RAW_LINUX
    {
        IoUringBackend<2> probe;
        const ReactorError error = probe.Init();
        const bool native =
            error == ReactorError::None && probe.IsValid() && !probe.UsingFallback();
        (void)probe.Close();
        if (native) {
            return ReactorBackendKind::IoUring;
        }
    }
    {
        EpollBackend probe;
        const ReactorError error = probe.Init();
        const bool native =
            error == ReactorError::None && probe.IsValid() && !probe.UsingFallback();
        (void)probe.Close();
        if (native) {
            return ReactorBackendKind::Epoll;
        }
    }
#endif
#if FTL_REACTOR_BSD
    {
        KqueueBackend probe;
        const ReactorError error = probe.Init();
        const bool ok = error == ReactorError::None && probe.IsValid();
        (void)probe.Close();
        if (ok) {
            return ReactorBackendKind::Kqueue;
        }
    }
#endif
    {
        PollBackend<2> probe;
        const ReactorError error = probe.Init();
        const bool ok = error == ReactorError::None && probe.IsValid();
        (void)probe.Close();
        if (ok) {
            return ReactorBackendKind::Poll;
        }
    }
    {
        SelectBackend<2> probe;
        const ReactorError error = probe.Init();
        const bool ok = error == ReactorError::None && probe.IsValid();
        (void)probe.Close();
        if (ok) {
            return ReactorBackendKind::Select;
        }
    }
    return ReactorBackendKind::None;
}

inline constexpr usize kHighloadReactorCapacity = 16384;

#if FTL_REACTOR_RAW_LINUX
using BestReactorBackend = IoUringBackend<kHighloadReactorCapacity>;
#elif FTL_REACTOR_BSD
using BestReactorBackend = KqueueBackend;
#else
using BestReactorBackend = PollBackend<kHighloadReactorCapacity>;
#endif

using SelectedReactorBackend = BestReactorBackend;
using BestReactor = Reactor<BestReactorBackend>;
using SelectedReactor = Reactor<SelectedReactorBackend>;
using DefaultHighloadBackend = BestReactorBackend;

enum class ConnectionPhase : u8 {
    Header = 0,
    Body = 1,
    Processing = 2,
    Idle = 3,
    Read = 4
};

enum class CloseReason : u8 {
    None = 0,
    PeerClosed,
    LocalClose,
    Error,
    ServerStop,
    HeaderTimeout,
    BodyTimeout,
    ReadTimeout,
    ProcessingTimeout,
    IdleTimeout,
    WriteTimeout,
    SlowlorisTimeout,
    TooManyConnections,
    InputOverflow,
    OutputBackpressure,
    PoolExhausted,
    FrameError
};

inline bool IsTimeoutCloseReason(CloseReason reason) noexcept {
    switch (reason) {
        case CloseReason::HeaderTimeout:
        case CloseReason::BodyTimeout:
        case CloseReason::ReadTimeout:
        case CloseReason::ProcessingTimeout:
        case CloseReason::IdleTimeout:
        case CloseReason::WriteTimeout:
        case CloseReason::SlowlorisTimeout:
            return true;
        default:
            return false;
    }
}

inline const char* CloseReasonName(CloseReason reason) noexcept {
    switch (reason) {
        case CloseReason::None: return "none";
        case CloseReason::PeerClosed: return "peer_closed";
        case CloseReason::LocalClose: return "local_close";
        case CloseReason::Error: return "error";
        case CloseReason::ServerStop: return "server_stop";
        case CloseReason::HeaderTimeout: return "header_timeout";
        case CloseReason::BodyTimeout: return "body_timeout";
        case CloseReason::ReadTimeout: return "read_timeout";
        case CloseReason::ProcessingTimeout: return "processing_timeout";
        case CloseReason::IdleTimeout: return "idle_timeout";
        case CloseReason::WriteTimeout: return "write_timeout";
        case CloseReason::SlowlorisTimeout: return "slowloris_timeout";
        case CloseReason::TooManyConnections: return "too_many_connections";
        case CloseReason::InputOverflow: return "input_overflow";
        case CloseReason::OutputBackpressure: return "output_backpressure";
        case CloseReason::PoolExhausted: return "pool_exhausted";
        case CloseReason::FrameError: return "frame_error";
    }
    return "unknown";
}

struct ServerConfig {
    Address BindAddress{};
    u16 Port = 0;
    u32 Workers = 0;
    int Backlog = 4096;
    usize MaxConnectionsPerWorker = 1024;
    usize BufferBlockSize = 4096;
    usize BufferPoolBlocks = 0;
    usize MaxInputBytes = 0;
    usize MaxOutputBytes = 0;
    u64 HeaderTimeoutMs = 0;
    u64 BodyTimeoutMs = 0;
    u64 ReadTimeoutMs = 0;
    u64 WriteTimeoutMs = 0;
    u64 ProcessingTimeoutMs = 0;
    u64 IdleTimeoutMs = 0;
    u64 SlowlorisTimeoutMs = 0;
    u32 KeepAliveMaxRequests = 0;
    bool ReusePort = true;
    bool TcpNoDelay = true;
    bool EnableFrameCodec = false;
    u32 MaxFramePayload = detail::kDefaultMaxPayload;
    void* Context = nullptr;
    bool AddressInvalid_ = false;

    ServerConfig& address(const Address& value) noexcept {
        BindAddress = value;
        AddressInvalid_ = false;
        return *this;
    }
    ServerConfig& port(u16 value) noexcept {
        Port = value;
        if (BindAddress.Valid()) {
            (void)BindAddress.SetPort(value);
        }
        return *this;
    }
    ServerConfig& workers(u32 value) noexcept {
        Workers = value;
        return *this;
    }
    ServerConfig& backlog(int value) noexcept {
        Backlog = value;
        return *this;
    }
    ServerConfig& maxConnections(usize perWorker) noexcept {
        MaxConnectionsPerWorker = perWorker;
        return *this;
    }
    ServerConfig& bufferBlockSize(usize value) noexcept {
        BufferBlockSize = value;
        return *this;
    }
    ServerConfig& bufferBlocks(usize value) noexcept {
        BufferPoolBlocks = value;
        return *this;
    }
    ServerConfig& buffer(usize blockSize, usize blocks) noexcept {
        BufferBlockSize = blockSize;
        BufferPoolBlocks = blocks;
        return *this;
    }
    ServerConfig& maxInput(usize value) noexcept {
        MaxInputBytes = value;
        return *this;
    }
    ServerConfig& maxOutput(usize value) noexcept {
        MaxOutputBytes = value;
        return *this;
    }
    ServerConfig& headerTimeoutMs(u64 value) noexcept {
        HeaderTimeoutMs = value;
        return *this;
    }
    ServerConfig& bodyTimeoutMs(u64 value) noexcept {
        BodyTimeoutMs = value;
        return *this;
    }
    ServerConfig& readTimeoutMs(u64 value) noexcept {
        ReadTimeoutMs = value;
        return *this;
    }
    ServerConfig& writeTimeoutMs(u64 value) noexcept {
        WriteTimeoutMs = value;
        return *this;
    }
    ServerConfig& processingTimeoutMs(u64 value) noexcept {
        ProcessingTimeoutMs = value;
        return *this;
    }
    ServerConfig& idleTimeoutMs(u64 value) noexcept {
        IdleTimeoutMs = value;
        return *this;
    }
    ServerConfig& slowlorisTimeoutMs(u64 value) noexcept {
        SlowlorisTimeoutMs = value;
        return *this;
    }
    ServerConfig& keepAlive(u32 maxRequests) noexcept {
        KeepAliveMaxRequests = maxRequests;
        return *this;
    }
    ServerConfig& reusePort(bool value) noexcept {
        ReusePort = value;
        return *this;
    }
    ServerConfig& tcpNoDelay(bool value) noexcept {
        TcpNoDelay = value;
        return *this;
    }
    ServerConfig& frameCodec(bool enable, u32 maxFramePayload = 0) noexcept {
        EnableFrameCodec = enable;
        if (maxFramePayload != 0) {
            MaxFramePayload = maxFramePayload;
        }
        return *this;
    }
    ServerConfig& maxFramePayload(u32 value) noexcept {
        MaxFramePayload = value;
        return *this;
    }
    ServerConfig& context(void* value) noexcept {
        Context = value;
        return *this;
    }
    ServerConfig& listenIpv4(const char* ip, u16 listenPort) noexcept {
        Address parsed;
        if (ip != nullptr && ParseIpv4(ip, &parsed, listenPort)) {
            BindAddress = parsed;
            Port = listenPort;
            AddressInvalid_ = false;
        } else {
            AddressInvalid_ = true;
        }
        return *this;
    }
    ServerConfig& listenIpv6(const char* ip, u16 listenPort) noexcept {
        Address parsed;
        if (ip != nullptr && ParseIpv6(ip, &parsed, listenPort)) {
            BindAddress = parsed;
            Port = listenPort;
            AddressInvalid_ = false;
        } else {
            AddressInvalid_ = true;
        }
        return *this;
    }
    ServerConfig& apply(const ServerConfig& other) noexcept {
        if (this != &other) {
            *this = other;
        }
        return *this;
    }
    ServerConfig& reset() noexcept {
        *this = ServerConfig{};
        return *this;
    }
    [[nodiscard]] bool valid() const noexcept {
        if (AddressInvalid_) {
            return false;
        }
        if (Workers > 256u || Backlog <= 0 ||
            MaxConnectionsPerWorker == 0 ||
            MaxConnectionsPerWorker > (1u << 20) ||
            BufferBlockSize < 16) {
            return false;
        }
        if (EnableFrameCodec &&
            BufferBlockSize <= detail::kFrameHeaderSize) {
            return false;
        }
        usize blocks = BufferPoolBlocks;
        if (blocks == 0) {
            const usize base = MaxConnectionsPerWorker;
            if (base > (static_cast<usize>(-1) - 32u) / 2u) {
                return false;
            }
            blocks = base * 2u + 32u;
        }
        if (blocks > 0x7FFFFFFFu ||
            BufferBlockSize > static_cast<usize>(-1) / blocks) {
            return false;
        }
        return true;
    }
};

// Fluent proxy over a ServerConfig owned by a server. The referenced config
// must outlive the proxy; changes take effect on the next Start().
class ServerSettings {
public:
    ServerSettings() = delete;
    explicit ServerSettings(ServerConfig& config) noexcept
        : Config_(&config) {}
    ServerSettings(const ServerSettings&) = delete;
    ServerSettings& operator=(const ServerSettings&) = delete;

    ServerSettings& address(const Address& value) noexcept {
        Config_->address(value);
        return *this;
    }
    ServerSettings& port(u16 value) noexcept {
        Config_->port(value);
        return *this;
    }
    ServerSettings& workers(u32 value) noexcept {
        Config_->workers(value);
        return *this;
    }
    ServerSettings& backlog(int value) noexcept {
        Config_->backlog(value);
        return *this;
    }
    ServerSettings& maxConnections(usize perWorker) noexcept {
        Config_->maxConnections(perWorker);
        return *this;
    }
    ServerSettings& bufferBlockSize(usize value) noexcept {
        Config_->bufferBlockSize(value);
        return *this;
    }
    ServerSettings& bufferBlocks(usize value) noexcept {
        Config_->bufferBlocks(value);
        return *this;
    }
    ServerSettings& buffer(usize blockSize, usize blocks) noexcept {
        Config_->buffer(blockSize, blocks);
        return *this;
    }
    ServerSettings& maxInput(usize value) noexcept {
        Config_->maxInput(value);
        return *this;
    }
    ServerSettings& maxOutput(usize value) noexcept {
        Config_->maxOutput(value);
        return *this;
    }
    ServerSettings& headerTimeoutMs(u64 value) noexcept {
        Config_->headerTimeoutMs(value);
        return *this;
    }
    ServerSettings& bodyTimeoutMs(u64 value) noexcept {
        Config_->bodyTimeoutMs(value);
        return *this;
    }
    ServerSettings& readTimeoutMs(u64 value) noexcept {
        Config_->readTimeoutMs(value);
        return *this;
    }
    ServerSettings& writeTimeoutMs(u64 value) noexcept {
        Config_->writeTimeoutMs(value);
        return *this;
    }
    ServerSettings& processingTimeoutMs(u64 value) noexcept {
        Config_->processingTimeoutMs(value);
        return *this;
    }
    ServerSettings& idleTimeoutMs(u64 value) noexcept {
        Config_->idleTimeoutMs(value);
        return *this;
    }
    ServerSettings& slowlorisTimeoutMs(u64 value) noexcept {
        Config_->slowlorisTimeoutMs(value);
        return *this;
    }
    ServerSettings& keepAlive(u32 maxRequests) noexcept {
        Config_->keepAlive(maxRequests);
        return *this;
    }
    ServerSettings& reusePort(bool value) noexcept {
        Config_->reusePort(value);
        return *this;
    }
    ServerSettings& tcpNoDelay(bool value) noexcept {
        Config_->tcpNoDelay(value);
        return *this;
    }
    ServerSettings& frameCodec(bool enable, u32 maxFramePayload = 0) noexcept {
        Config_->frameCodec(enable, maxFramePayload);
        return *this;
    }
    ServerSettings& maxFramePayload(u32 value) noexcept {
        Config_->maxFramePayload(value);
        return *this;
    }
    ServerSettings& context(void* value) noexcept {
        Config_->context(value);
        return *this;
    }
    ServerSettings& listenIpv4(const char* ip, u16 listenPort) noexcept {
        Config_->listenIpv4(ip, listenPort);
        return *this;
    }
    ServerSettings& listenIpv6(const char* ip, u16 listenPort) noexcept {
        Config_->listenIpv6(ip, listenPort);
        return *this;
    }
    ServerSettings& apply(const ServerConfig& other) noexcept {
        Config_->apply(other);
        return *this;
    }
    ServerSettings& reset() noexcept {
        Config_->reset();
        return *this;
    }
    [[nodiscard]] ServerConfig& value() noexcept { return *Config_; }
    [[nodiscard]] const ServerConfig& value() const noexcept {
        return *Config_;
    }
    [[nodiscard]] bool valid() const noexcept { return Config_->valid(); }

private:
    ServerConfig* Config_;
};

struct WorkerStats {
    u64 Accepted = 0;
    u64 Closed = 0;
    u64 Requests = 0;
    u64 BytesRead = 0;
    u64 BytesWritten = 0;
    u64 Dropped = 0;
    u64 Timeouts = 0;
    u64 BackpressureHits = 0;
    u64 PoolExhausted = 0;
    u64 Active = 0;
};

struct ServerStats {
    u64 Accepted = 0;
    u64 Closed = 0;
    u64 Requests = 0;
    u64 BytesRead = 0;
    u64 BytesWritten = 0;
    u64 Dropped = 0;
    u64 Timeouts = 0;
    u64 BackpressureHits = 0;
    u64 PoolExhausted = 0;
    u64 Active = 0;
    u32 Workers = 0;
};

SocketResult SetReusePort(Socket& socket, bool enabled) noexcept;

namespace detail {

struct BufferBlock {
    u8* Data = nullptr;
    usize Capacity = 0;
    usize Offset = 0;
    usize Length = 0;
    BufferBlock* Next = nullptr;
    u32 Index = 0;
    bool InUse = false;
};

class BufferPool {
public:
    BufferPool() noexcept = default;
    ~BufferPool() noexcept { Release(); }
    BufferPool(const BufferPool&) = delete;
    BufferPool& operator=(const BufferPool&) = delete;

    bool Init(usize blockSize, usize blockCount) noexcept {
        Release();
        if (blockSize < 16 || blockCount == 0 ||
            blockSize > static_cast<usize>(-1) / blockCount ||
            blockCount > 0x7FFFFFFFu) {
            return false;
        }
        Memory_ = static_cast<u8*>(
            ftl::mt::alloc(blockSize * blockCount, ftl::mt::kAllocAlignment));
        Blocks_ = static_cast<BufferBlock*>(
            ftl::mt::alloc(sizeof(BufferBlock) * blockCount,
                           alignof(BufferBlock)));
        FreeStack_ = static_cast<u32*>(
            ftl::mt::alloc(sizeof(u32) * blockCount, alignof(u32)));
        if (Memory_ == nullptr || Blocks_ == nullptr || FreeStack_ == nullptr) {
            Release();
            return false;
        }
        for (usize i = 0; i < blockCount; ++i) {
            ::new (ftl::Place, Blocks_ + i) BufferBlock();
            Blocks_[i].Data = Memory_ + i * blockSize;
            Blocks_[i].Capacity = blockSize;
            Blocks_[i].Index = static_cast<u32>(i);
            Blocks_[i].InUse = false;
            FreeStack_[i] = static_cast<u32>(i);
        }
        BlockSize_ = blockSize;
        BlockCount_ = blockCount;
        FreeCount_ = blockCount;
        Hits_ = 0;
        Misses_ = 0;
        Exhausted_ = 0;
        return true;
    }

    void Release() noexcept {
        if (Blocks_ != nullptr) {
            for (usize i = 0; i < BlockCount_; ++i) {
                Blocks_[i].~BufferBlock();
            }
        }
        if (Memory_ != nullptr) {
            ftl::mt::dealloc(Memory_);
            Memory_ = nullptr;
        }
        if (Blocks_ != nullptr) {
            ftl::mt::dealloc(Blocks_);
            Blocks_ = nullptr;
        }
        if (FreeStack_ != nullptr) {
            ftl::mt::dealloc(FreeStack_);
            FreeStack_ = nullptr;
        }
        BlockSize_ = 0;
        BlockCount_ = 0;
        FreeCount_ = 0;
    }

    BufferBlock* Acquire() noexcept {
        if (FreeCount_ == 0 || FreeStack_ == nullptr) {
            ++Exhausted_;
            return nullptr;
        }
        --FreeCount_;
        BufferBlock* block = &Blocks_[FreeStack_[FreeCount_]];
        block->Offset = 0;
        block->Length = 0;
        block->Next = nullptr;
        block->InUse = true;
        ++Hits_;
        return block;
    }

    void ReleaseBlock(BufferBlock* block) noexcept {
        if (block == nullptr || FreeStack_ == nullptr ||
            static_cast<usize>(block->Index) >= BlockCount_ ||
            FreeCount_ >= BlockCount_ || !block->InUse) {
            return;
        }
        block->InUse = false;
        block->Offset = 0;
        block->Length = 0;
        block->Next = nullptr;
        FreeStack_[FreeCount_] = block->Index;
        ++FreeCount_;
    }

    usize BlockSize() const noexcept { return BlockSize_; }
    usize BlockCount() const noexcept { return BlockCount_; }
    usize FreeCount() const noexcept { return FreeCount_; }

private:
    u8* Memory_ = nullptr;
    BufferBlock* Blocks_ = nullptr;
    u32* FreeStack_ = nullptr;
    usize BlockSize_ = 0;
    usize BlockCount_ = 0;
    usize FreeCount_ = 0;
    u64 Hits_ = 0;
    u64 Misses_ = 0;
    u64 Exhausted_ = 0;
};

struct WorkerCounters {
    ftl::Atomic<u64> Accepted{0};
    ftl::Atomic<u64> Closed{0};
    ftl::Atomic<u64> Requests{0};
    ftl::Atomic<u64> BytesRead{0};
    ftl::Atomic<u64> BytesWritten{0};
    ftl::Atomic<u64> Dropped{0};
    ftl::Atomic<u64> Timeouts{0};
    ftl::Atomic<u64> BackpressureHits{0};
    ftl::Atomic<u64> PoolExhausted{0};
    ftl::Atomic<u64> Active{0};

    void Add(ftl::Atomic<u64>& counter, u64 amount = 1) noexcept {
        counter.fetch_add(amount, ftl::MemoryOrder::Relaxed);
    }
    void Sub(ftl::Atomic<u64>& counter, u64 amount = 1) noexcept {
        u64 current = counter.Load(ftl::MemoryOrder::Relaxed);
        for (;;) {
            const u64 next = current >= amount ? current - amount : 0;
            if (counter.CompareExchangeWeak(current, next,
                                            ftl::MemoryOrder::Relaxed,
                                            ftl::MemoryOrder::Relaxed)) {
                return;
            }
        }
    }
    void AcceptedOne() noexcept { Add(Accepted); }
    void ClosedOne() noexcept { Add(Closed); }
    void RequestOne() noexcept { Add(Requests); }
    void Read(usize bytes) noexcept { Add(BytesRead, static_cast<u64>(bytes)); }
    void Written(usize bytes) noexcept { Add(BytesWritten, static_cast<u64>(bytes)); }
    void DroppedOne() noexcept { Add(Dropped); }
    void TimeoutOne() noexcept { Add(Timeouts); }
    void Backpressure() noexcept { Add(BackpressureHits); }
    void PoolExhaustedOne() noexcept { Add(PoolExhausted); }
    void ActiveOne() noexcept { Add(Active); }
    void ActiveMinusOne() noexcept { Sub(Active); }

    WorkerStats Snapshot() const noexcept {
        WorkerStats stats;
        stats.Accepted = Accepted.Load(ftl::MemoryOrder::Relaxed);
        stats.Closed = Closed.Load(ftl::MemoryOrder::Relaxed);
        stats.Requests = Requests.Load(ftl::MemoryOrder::Relaxed);
        stats.BytesRead = BytesRead.Load(ftl::MemoryOrder::Relaxed);
        stats.BytesWritten = BytesWritten.Load(ftl::MemoryOrder::Relaxed);
        stats.Dropped = Dropped.Load(ftl::MemoryOrder::Relaxed);
        stats.Timeouts = Timeouts.Load(ftl::MemoryOrder::Relaxed);
        stats.BackpressureHits =
            BackpressureHits.Load(ftl::MemoryOrder::Relaxed);
        stats.PoolExhausted = PoolExhausted.Load(ftl::MemoryOrder::Relaxed);
        stats.Active = Active.Load(ftl::MemoryOrder::Relaxed);
        return stats;
    }
};

struct WakeProxy {
    ftl::mt::Mutex Lock;
    void* Context = nullptr;
    ReactorError (*Function)(void*) noexcept = nullptr;
    bool Enabled = false;

    void Enable(void* context,
                ReactorError (*function)(void*) noexcept) noexcept {
        ftl::mt::LockGuard<ftl::mt::Mutex> guard(Lock);
        Context = context;
        Function = function;
        Enabled = true;
    }

    void Disable() noexcept {
        ftl::mt::LockGuard<ftl::mt::Mutex> guard(Lock);
        Enabled = false;
        Context = nullptr;
        Function = nullptr;
    }

    ReactorError Wake() noexcept {
        ftl::mt::LockGuard<ftl::mt::Mutex> guard(Lock);
        if (!Enabled || Function == nullptr) {
            return ReactorError::Closed;
        }
        return Function(Context);
    }
};

struct StartCoordinator {
    ftl::mt::Mutex Lock;
    ftl::mt::ConditionVariable Cv;
    u32 ReadyCount = 0;
    bool Failed = false;
    ReactorError Error = ReactorError::None;
    bool PortResolved = false;
    u16 BoundPort = 0;
    const char* ActiveBackendName = nullptr;
    bool UsingFallback = false;

    void Reset() noexcept {
        ftl::mt::LockGuard<ftl::mt::Mutex> guard(Lock);
        ReadyCount = 0;
        Failed = false;
        Error = ReactorError::None;
        PortResolved = false;
        BoundPort = 0;
        ActiveBackendName = nullptr;
        UsingFallback = false;
    }

    void MarkReady() noexcept {
        ftl::mt::LockGuard<ftl::mt::Mutex> guard(Lock);
        ++ReadyCount;
        Cv.notify_all();
    }

    void Fail(ReactorError error) noexcept {
        ftl::mt::LockGuard<ftl::mt::Mutex> guard(Lock);
        if (!Failed) {
            Failed = true;
            Error = error;
        }
        Cv.notify_all();
    }

    bool IsFailed() noexcept {
        ftl::mt::LockGuard<ftl::mt::Mutex> guard(Lock);
        return Failed;
    }
};

inline ReactorError FromSocketError(SocketError error) noexcept {
    switch (error) {
        case SocketError::None: return ReactorError::None;
        case SocketError::InvalidArgument: return ReactorError::InvalidArgument;
        case SocketError::WouldBlock: return ReactorError::WouldBlock;
        case SocketError::Timeout: return ReactorError::TimedOut;
        case SocketError::Closed: return ReactorError::Closed;
        case SocketError::PermissionDenied: return ReactorError::PermissionDenied;
        case SocketError::NotSupported: return ReactorError::NotSupported;
        case SocketError::AddressInUse: return ReactorError::AlreadyExists;
        case SocketError::MessageTooLarge: return ReactorError::Overflow;
        case SocketError::BrokenPipe: return ReactorError::BrokenPipe;
        default: return ReactorError::IoError;
    }
}

enum class FlushResult : u8 {
    Flushed = 0,
    Pending = 1,
    Failed = 2
};

template <typename T>
struct ReactorBackendSelector {
    using Type = T;
};
template <typename Backend>
struct ReactorBackendSelector<Reactor<Backend>> {
    using Type = Backend;
};
template <typename T>
using ReactorBackendT = typename ReactorBackendSelector<T>::Type;

class WorkerCore;
template <typename Handler, typename BackendSpec>
class HighloadWorker;

} // namespace detail

class Connection {
public:
    Connection() noexcept = default;
    ~Connection() noexcept = default;
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;

    [[nodiscard]] bool IsOpen() const noexcept;
    [[nodiscard]] u32 WorkerId() const noexcept;
    [[nodiscard]] u32 Index() const noexcept { return Slot_; }
    [[nodiscard]] u64 Id() const noexcept;
    [[nodiscard]] ReactorToken Token() const noexcept;
    [[nodiscard]] const Address& PeerAddress() const noexcept { return Peer_; }
    [[nodiscard]] const ServerConfig& Config() const noexcept;
    [[nodiscard]] usize OutputPending() const noexcept { return OutBytes_; }
    [[nodiscard]] usize InputPending() const noexcept { return InputLen_; }
    [[nodiscard]] ConnectionPhase Phase() const noexcept { return Phase_; }
    [[nodiscard]] u64 UserData() const noexcept { return UserData_; }
    void SetUserData(u64 value) noexcept { UserData_ = value; }

    bool Send(ByteSpan data) noexcept;
    bool Send(const void* data, usize size) noexcept {
        return Send(ByteSpan(data, size));
    }
    bool SendFrame(u16 type, u8 flags, ByteSpan payload = ByteSpan()) noexcept;
    [[nodiscard]] MutableByteSpan AcquireOutput(usize length) noexcept;
    bool CommitOutput(usize usedBytes) noexcept;

    void Close() noexcept;
    void CloseAfterWrite(CloseReason reason) noexcept;
    void CloseNow(CloseReason reason = CloseReason::LocalClose) noexcept;
    void SetPhase(ConnectionPhase phase) noexcept;
    void MarkRequestComplete() noexcept;

    bool send(ByteSpan data) noexcept { return Send(data); }
    bool send(const void* data, usize size) noexcept {
        return Send(ByteSpan(data, size));
    }
    bool sendFrame(u16 type, u8 flags,
                   ByteSpan payload = ByteSpan()) noexcept {
        return SendFrame(type, flags, payload);
    }
    void close() noexcept { Close(); }
    void closeAfterWrite(CloseReason reason) noexcept {
        CloseAfterWrite(reason);
    }
    void closeNow(CloseReason reason = CloseReason::LocalClose) noexcept {
        CloseNow(reason);
    }
    [[nodiscard]] u64 id() const noexcept { return Id(); }
    [[nodiscard]] bool open() const noexcept { return IsOpen(); }
    [[nodiscard]] bool isOpen() const noexcept { return IsOpen(); }
    [[nodiscard]] u32 workerId() const noexcept { return WorkerId(); }

private:
    friend class detail::WorkerCore;
    template <typename Handler, typename BackendSpec>
    friend class detail::HighloadWorker;

    detail::WorkerCore* Owner_ = nullptr;
    u32 Slot_ = 0;
    Socket Socket_;
    FrameDecoder Decoder_;
    bool Active_ = false;
    bool Opened_ = false;
    bool CloseAfterWrite_ = false;
    bool CloseNowRequested_ = false;
    CloseReason PendingReason_ = CloseReason::LocalClose;
    CloseReason CloseReasonHint_ = CloseReason::LocalClose;
    u64 Generation_ = 0;
    Interest CurrentInterest_ = Interest::None;
    Address Peer_{};
    detail::BufferBlock* Input_ = nullptr;
    usize InputLen_ = 0;
    detail::BufferBlock* OutHead_ = nullptr;
    detail::BufferBlock* OutTail_ = nullptr;
    detail::BufferBlock* ReservedOut_ = nullptr;
    usize ReservedOutSize_ = 0;
    usize OutBytes_ = 0;
    ConnectionPhase Phase_ = ConnectionPhase::Header;
    u64 PhaseStartMs_ = 0;
    u64 LastActiveMs_ = 0;
    u64 RequestWindowStartMs_ = 0;
    u64 OutputStartMs_ = 0;
    u64 DeadlineMs_ = 0;
    u32 HeapIndex_ = 0xFFFFFFFFu;
    u32 RequestsDone_ = 0;
    u64 UserData_ = 0;
};

class WorkerContext {
public:
    WorkerContext() noexcept = default;
    explicit WorkerContext(detail::WorkerCore* core) noexcept : Core_(core) {}

    [[nodiscard]] u32 Id() const noexcept;
    [[nodiscard]] u32 WorkerId() const noexcept { return Id(); }
    [[nodiscard]] const ServerConfig& Config() const noexcept;
    [[nodiscard]] usize MaxConnections() const noexcept;
    [[nodiscard]] WorkerStats Stats() const noexcept;
    [[nodiscard]] u64 NowMs() const noexcept;
    [[nodiscard]] ReactorError Wake() const noexcept;

private:
    detail::WorkerCore* Core_ = nullptr;
};

namespace detail {

class WorkerCore {
public:
    static constexpr u32 kNoTimer = 0xFFFFFFFFu;

    WorkerCore() noexcept = default;
    ~WorkerCore() noexcept = default;

    ReactorError InitStorage(u32 workerId, const ServerConfig& config,
                             WorkerCounters* counters,
                             WakeProxy* wakeProxy) noexcept {
        WorkerId_ = workerId;
        Config_ = config;
        Counters_ = counters;
        WakeProxy_ = wakeProxy;
        const usize maxConnections = Config_.MaxConnectionsPerWorker;
        if (maxConnections == 0 || maxConnections > 0x7FFFFFFFu) {
            return ReactorError::InvalidArgument;
        }
        const usize blockSize = Config_.BufferBlockSize;
        InputLimit_ = Config_.MaxInputBytes == 0 ||
                              Config_.MaxInputBytes > blockSize
                          ? blockSize
                          : Config_.MaxInputBytes;
        if (InputLimit_ == 0) {
            return ReactorError::InvalidArgument;
        }
        if (!Pool_.Init(blockSize, Config_.BufferPoolBlocks)) {
            return ReactorError::OutOfMemory;
        }
        ConnsRaw_ = ftl::mt::alloc(sizeof(Connection) * maxConnections,
                                   alignof(Connection));
        FreeSlots_ = static_cast<u32*>(ftl::mt::alloc(
            sizeof(u32) * maxConnections, alignof(u32)));
        TimerHeap_ = static_cast<TimerNode*>(ftl::mt::alloc(
            sizeof(TimerNode) * maxConnections, alignof(TimerNode)));
        if (ConnsRaw_ == nullptr || FreeSlots_ == nullptr ||
            TimerHeap_ == nullptr) {
            ReleaseStorage();
            return ReactorError::OutOfMemory;
        }
        Conns_ = static_cast<Connection*>(ConnsRaw_);
        MaxConnections_ = static_cast<u32>(maxConnections);
        for (usize i = 0; i < maxConnections; ++i) {
            ::new (ftl::Place, Conns_ + i) Connection();
            FreeSlots_[i] = static_cast<u32>(i);
        }
        FreeCount_ = maxConnections;
        TimerCount_ = 0;
        return ReactorError::None;
    }

    void ReleaseStorage() noexcept {
        if (Conns_ != nullptr) {
            for (usize i = 0; i < MaxConnections_; ++i) {
                Conns_[i].~Connection();
            }
            Conns_ = nullptr;
        }
        if (ConnsRaw_ != nullptr) {
            ftl::mt::dealloc(ConnsRaw_);
            ConnsRaw_ = nullptr;
        }
        if (FreeSlots_ != nullptr) {
            ftl::mt::dealloc(FreeSlots_);
            FreeSlots_ = nullptr;
        }
        if (TimerHeap_ != nullptr) {
            ftl::mt::dealloc(TimerHeap_);
            TimerHeap_ = nullptr;
        }
        Pool_.Release();
        FreeCount_ = 0;
        MaxConnections_ = 0;
        TimerCount_ = 0;
    }

    static u64 NowNs() noexcept {
        const ftl::Int64 now = ftl::sys::MonotonicNs();
        return now > 0 ? static_cast<u64>(now) : 0;
    }
    static u64 NowMs() noexcept {
        return NowNs() / static_cast<u64>(1000000);
    }

    Connection& Conn(u32 slot) noexcept { return Conns_[slot]; }
    const Connection& Conn(u32 slot) const noexcept { return Conns_[slot]; }
    bool HasConnections() const noexcept { return Conns_ != nullptr; }
    u32 MaxConnections() const noexcept { return MaxConnections_; }
    usize InputLimit() const noexcept { return InputLimit_; }
    bool HasTimeouts() const noexcept {
        return Config_.HeaderTimeoutMs != 0 || Config_.BodyTimeoutMs != 0 ||
               Config_.ReadTimeoutMs != 0 || Config_.WriteTimeoutMs != 0 ||
               Config_.ProcessingTimeoutMs != 0 ||
               Config_.IdleTimeoutMs != 0 ||
               Config_.SlowlorisTimeoutMs != 0;
    }

    u32 TakeFreeSlot() noexcept {
        if (FreeCount_ != 0) {
            --FreeCount_;
            return FreeSlots_[FreeCount_];
        }
        return kNoTimer;
    }

    bool HasFreeSlot() const noexcept { return FreeCount_ != 0; }
    void PushFreeSlot(u32 slot) noexcept {
        if (FreeCount_ >= static_cast<usize>(MaxConnections_)) {
            return;
        }
        FreeSlots_[FreeCount_] = slot;
        ++FreeCount_;
    }

    void ConsumeInput(Connection& conn, usize bytes) noexcept {
        if (bytes == 0) {
            return;
        }
        if (bytes >= conn.InputLen_) {
            conn.InputLen_ = 0;
            return;
        }
        const usize remaining = conn.InputLen_ - bytes;
        ftl::mem::Move(conn.Input_->Data, conn.Input_->Data + bytes, remaining);
        conn.InputLen_ = remaining;
    }

    void ReleaseConnectionBuffers(Connection& conn) noexcept {
        if (conn.ReservedOut_ != nullptr) {
            Pool_.ReleaseBlock(conn.ReservedOut_);
            conn.ReservedOut_ = nullptr;
            conn.ReservedOutSize_ = 0;
        }
        while (conn.OutHead_ != nullptr) {
            BufferBlock* block = conn.OutHead_;
            conn.OutHead_ = block->Next;
            block->Next = nullptr;
            Pool_.ReleaseBlock(block);
        }
        conn.OutTail_ = nullptr;
        conn.OutBytes_ = 0;
        conn.OutputStartMs_ = 0;
        conn.OutHead_ = nullptr;
        if (conn.Input_ != nullptr) {
            Pool_.ReleaseBlock(conn.Input_);
            conn.Input_ = nullptr;
        }
        conn.InputLen_ = 0;
        if (conn.Decoder_.IsExternal()) {
            (void)conn.Decoder_.BindExternal(MutableByteSpan(),
                                             conn.Decoder_.MaxPayload());
        } else {
            conn.Decoder_.Reset();
        }
    }

    bool OutputBudgetAllows(const Connection& conn,
                            usize additional) const noexcept {
        const usize limit = Config_.MaxOutputBytes;
        if (limit == 0) {
            return true;
        }
        const usize used = conn.OutBytes_ +
                           (conn.ReservedOut_ != nullptr
                                ? conn.ReservedOutSize_
                                : 0)
        ;
        if (used > limit) {
            return false;
        }
        return additional <= limit - used;
    }

    void FailBackpressure(Connection& conn, CloseReason reason) noexcept {
        Counters_->Backpressure();
        conn.CloseNowRequested_ = true;
        conn.PendingReason_ = reason;
    }

    bool QueueOutput(Connection& conn, const u8* data, usize size) noexcept {
        if (!conn.Active_) {
            return false;
        }
        if (size == 0) {
            return true;
        }
        if (data == nullptr) {
            return false;
        }
        if (!OutputBudgetAllows(conn, size)) {
            FailBackpressure(conn, CloseReason::OutputBackpressure);
            return false;
        }
        const bool wasEmpty = conn.OutBytes_ == 0;
        usize offset = 0;
        while (offset < size) {
            BufferBlock* tail = conn.OutTail_;
            if (tail == nullptr || tail->Length >= tail->Capacity) {
                tail = Pool_.Acquire();
                if (tail == nullptr) {
                    Counters_->PoolExhaustedOne();
                    FailBackpressure(conn, CloseReason::PoolExhausted);
                    return false;
                }
                tail->Offset = 0;
                tail->Length = 0;
                tail->Next = nullptr;
                if (conn.OutTail_ != nullptr) {
                    conn.OutTail_->Next = tail;
                } else {
                    conn.OutHead_ = tail;
                }
                conn.OutTail_ = tail;
            }
            const usize room = tail->Capacity - tail->Length;
            const usize chunk = size - offset < room ? size - offset : room;
            ftl::mem::Copy(tail->Data + tail->Length, data + offset, chunk);
            tail->Length += chunk;
            conn.OutBytes_ += chunk;
            offset += chunk;
        }
        if (wasEmpty && conn.OutputStartMs_ == 0) {
            conn.OutputStartMs_ = NowMs();
        }
        return true;
    }

    bool QueueFrame(Connection& conn, u16 type, u8 flags,
                    ByteSpan payload) noexcept {
        if (!conn.Active_) {
            return false;
        }
        if (payload.Length > static_cast<usize>(Config_.MaxFramePayload)) {
            conn.CloseNowRequested_ = true;
            conn.PendingReason_ = CloseReason::FrameError;
            return false;
        }
        const usize total = detail::kFrameHeaderSize + payload.Length;
        if (total > Pool_.BlockSize()) {
            FailBackpressure(conn, CloseReason::OutputBackpressure);
            return false;
        }
        if (!OutputBudgetAllows(conn, total)) {
            FailBackpressure(conn, CloseReason::OutputBackpressure);
            return false;
        }
        BufferBlock* tail = conn.OutTail_;
        bool fresh = false;
        if (tail == nullptr || tail->Length + total > tail->Capacity) {
            tail = Pool_.Acquire();
            if (tail == nullptr) {
                Counters_->PoolExhaustedOne();
                FailBackpressure(conn, CloseReason::PoolExhausted);
                return false;
            }
            tail->Offset = 0;
            tail->Length = 0;
            tail->Next = nullptr;
            fresh = true;
        }
        usize written = 0;
        const NetError encodeError = EncodeFrame(
            type, flags, payload,
            MutableByteSpan(tail->Data + tail->Length, total), &written,
            Config_.MaxFramePayload);
        if (encodeError != NetError::None || written != total) {
            if (fresh) {
                Pool_.ReleaseBlock(tail);
            }
            conn.CloseNowRequested_ = true;
            conn.PendingReason_ = CloseReason::FrameError;
            return false;
        }
        const bool wasEmpty = conn.OutBytes_ == 0;
        if (fresh) {
            if (conn.OutTail_ != nullptr) {
                conn.OutTail_->Next = tail;
            } else {
                conn.OutHead_ = tail;
            }
            conn.OutTail_ = tail;
        }
        tail->Length += total;
        conn.OutBytes_ += total;
        if (wasEmpty) {
            conn.OutputStartMs_ = NowMs();
        }
        return true;
    }

    MutableByteSpan AcquireOutput(Connection& conn, usize length) noexcept {
        if (!conn.Active_ || conn.ReservedOut_ != nullptr || length == 0 ||
            length > Pool_.BlockSize()) {
            return MutableByteSpan();
        }
        if (!OutputBudgetAllows(conn, length)) {
            FailBackpressure(conn, CloseReason::OutputBackpressure);
            return MutableByteSpan();
        }
        BufferBlock* block = Pool_.Acquire();
        if (block == nullptr) {
            Counters_->PoolExhaustedOne();
            FailBackpressure(conn, CloseReason::PoolExhausted);
            return MutableByteSpan();
        }
        block->Offset = 0;
        block->Length = 0;
        block->Next = nullptr;
        conn.ReservedOut_ = block;
        conn.ReservedOutSize_ = length;
        return MutableByteSpan(block->Data, length);
    }

    bool CommitOutput(Connection& conn, usize usedBytes) noexcept {
        if (!conn.Active_) {
            return false;
        }
        if (conn.ReservedOut_ == nullptr) {
            return false;
        }
        BufferBlock* block = conn.ReservedOut_;
        const usize reserved = conn.ReservedOutSize_;
        conn.ReservedOut_ = nullptr;
        conn.ReservedOutSize_ = 0;
        if (usedBytes == 0) {
            Pool_.ReleaseBlock(block);
            return true;
        }
        if (usedBytes > reserved) {
            Pool_.ReleaseBlock(block);
            FailBackpressure(conn, CloseReason::OutputBackpressure);
            return false;
        }
        block->Offset = 0;
        block->Length = usedBytes;
        block->Next = nullptr;
        const bool wasEmpty = conn.OutBytes_ == 0;
        if (conn.OutTail_ != nullptr) {
            conn.OutTail_->Next = block;
        } else {
            conn.OutHead_ = block;
        }
        conn.OutTail_ = block;
        conn.OutBytes_ += usedBytes;
        if (wasEmpty) {
            conn.OutputStartMs_ = NowMs();
        }
        return true;
    }

    FlushResult FlushOutput(Connection& conn) noexcept {
        while (conn.OutHead_ != nullptr) {
            BufferBlock* block = conn.OutHead_;
            if (block->Offset >= block->Length) {
                BufferBlock* next = block->Next;
                conn.OutHead_ = next;
                if (next == nullptr) {
                    conn.OutTail_ = nullptr;
                }
                block->Next = nullptr;
                Pool_.ReleaseBlock(block);
                continue;
            }
            const usize remaining = block->Length - block->Offset;
            const SocketIoResult result =
                conn.Socket_.Send(block->Data + block->Offset, remaining);
            if (result.Bytes > 0) {
                block->Offset += result.Bytes;
                if (conn.OutBytes_ >= result.Bytes) {
                    conn.OutBytes_ -= result.Bytes;
                } else {
                    conn.OutBytes_ = 0;
                }
                Counters_->Written(result.Bytes);
                conn.LastActiveMs_ = NowMs();
                if (result.Error == SocketError::WouldBlock) {
                    return FlushResult::Pending;
                }
                if (result.Error == SocketError::None) {
                    if (block->Offset >= block->Length) {
                        BufferBlock* next = block->Next;
                        conn.OutHead_ = next;
                        if (next == nullptr) {
                            conn.OutTail_ = nullptr;
                        }
                        block->Next = nullptr;
                        Pool_.ReleaseBlock(block);
                    }
                    continue;
                }
                return FlushResult::Failed;
            }
            if (result.Error == SocketError::WouldBlock) {
                return FlushResult::Pending;
            }
            return FlushResult::Failed;
        }
        conn.OutHead_ = nullptr;
        conn.OutTail_ = nullptr;
        conn.OutBytes_ = 0;
        conn.OutputStartMs_ = 0;
        return FlushResult::Flushed;
    }

    u64 PhaseTimeoutValue(ConnectionPhase phase) const noexcept {
        switch (phase) {
            case ConnectionPhase::Header: return Config_.HeaderTimeoutMs;
            case ConnectionPhase::Body: return Config_.BodyTimeoutMs;
            case ConnectionPhase::Processing: return Config_.ProcessingTimeoutMs;
            case ConnectionPhase::Idle: return Config_.IdleTimeoutMs;
            case ConnectionPhase::Read: return Config_.ReadTimeoutMs;
        }
        return 0;
    }

    void RefreshDeadline(Connection& conn, u64 now) noexcept {
        (void)now;
        if (!HasTimeouts()) {
            RemoveTimer(conn);
            return;
        }
        u64 deadline = 0;
        if (conn.OutBytes_ == 0) {
            const u64 timeout = PhaseTimeoutValue(conn.Phase_);
            if (timeout != 0) {
                deadline = conn.PhaseStartMs_ + timeout;
            }
        }
        if (Config_.SlowlorisTimeoutMs != 0) {
            const u64 candidate =
                conn.RequestWindowStartMs_ + Config_.SlowlorisTimeoutMs;
            if (deadline == 0 || candidate < deadline) {
                deadline = candidate;
            }
        }
        if (conn.OutBytes_ != 0 && Config_.WriteTimeoutMs != 0) {
            const u64 candidate =
                conn.OutputStartMs_ + Config_.WriteTimeoutMs;
            if (deadline == 0 || candidate < deadline) {
                deadline = candidate;
            }
        }
        conn.DeadlineMs_ = deadline;
        HeapSet(conn, deadline);
    }

    void RemoveTimer(Connection& conn) noexcept {
        if (conn.HeapIndex_ != kNoTimer) {
            RemoveHeapIndex(conn.HeapIndex_);
            conn.HeapIndex_ = kNoTimer;
        }
        conn.DeadlineMs_ = 0;
    }

    bool TimeoutReason(const Connection& conn, u64 now,
                       CloseReason* reason) const noexcept {
        if (conn.OutBytes_ != 0 && Config_.WriteTimeoutMs != 0 &&
            now >= conn.OutputStartMs_ + Config_.WriteTimeoutMs) {
            if (reason != nullptr) {
                *reason = CloseReason::WriteTimeout;
            }
            return true;
        }
        if (Config_.SlowlorisTimeoutMs != 0 &&
            now >= conn.RequestWindowStartMs_ + Config_.SlowlorisTimeoutMs) {
            if (reason != nullptr) {
                *reason = CloseReason::SlowlorisTimeout;
            }
            return true;
        }
        if (conn.OutBytes_ == 0) {
            const u64 timeout = PhaseTimeoutValue(conn.Phase_);
            if (timeout != 0 && now >= conn.PhaseStartMs_ + timeout) {
                if (reason != nullptr) {
                    switch (conn.Phase_) {
                        case ConnectionPhase::Header:
                            *reason = CloseReason::HeaderTimeout;
                            break;
                        case ConnectionPhase::Body:
                            *reason = CloseReason::BodyTimeout;
                            break;
                        case ConnectionPhase::Processing:
                            *reason = CloseReason::ProcessingTimeout;
                            break;
                        case ConnectionPhase::Idle:
                            *reason = CloseReason::IdleTimeout;
                            break;
                        case ConnectionPhase::Read:
                            *reason = CloseReason::ReadTimeout;
                            break;
                    }
                }
                return true;
            }
        }
        return false;
    }

    bool PeekTimer(u64* deadline) const noexcept {
        if (TimerCount_ == 0 || TimerHeap_ == nullptr) {
            return false;
        }
        if (deadline != nullptr) {
            *deadline = TimerHeap_[0].DeadlineMs;
        }
        return true;
    }

    u32 PopTimer() noexcept {
        if (TimerCount_ == 0) {
            return kNoTimer;
        }
        const u32 slot = TimerHeap_[0].Slot;
        Connection& conn = Conns_[slot];
        conn.HeapIndex_ = kNoTimer;
        conn.DeadlineMs_ = 0;
        RemoveHeapIndex(0);
        return slot;
    }

    void FreeConnectionSlot(u32 slot) noexcept {
        PushFreeSlot(slot);
    }

    // Public detail storage fields used by the templated worker facade.
    u32 WorkerId_ = 0;
    ServerConfig Config_{};
    WorkerCounters* Counters_ = nullptr;
    WakeProxy* WakeProxy_ = nullptr;
    u32 MaxConnections_ = 0;
    usize InputLimit_ = 0;
    bool ListenerOpen_ = false;
    BufferPool Pool_{};
    Connection* Conns_ = nullptr;
    void* ConnsRaw_ = nullptr;
    u32* FreeSlots_ = nullptr;
    usize FreeCount_ = 0;

private:
    struct TimerNode {
        u64 DeadlineMs = 0;
        u32 Slot = 0;
    };

    u32 SiftUp(u32 index) noexcept {
        const TimerNode node = TimerHeap_[index];
        while (index > 0) {
            const u32 parent = (index - 1u) / 2u;
            if (TimerHeap_[parent].DeadlineMs <= node.DeadlineMs) {
                break;
            }
            TimerHeap_[index] = TimerHeap_[parent];
            Conns_[TimerHeap_[index].Slot].HeapIndex_ = index;
            index = parent;
        }
        TimerHeap_[index] = node;
        Conns_[node.Slot].HeapIndex_ = index;
        return index;
    }

    u32 SiftDown(u32 index) noexcept {
        const TimerNode node = TimerHeap_[index];
        const u32 count = TimerCount_;
        for (;;) {
            const u32 left = index * 2u + 1u;
            if (left >= count) {
                break;
            }
            const u32 right = left + 1u;
            u32 best = left;
            if (right < count &&
                TimerHeap_[right].DeadlineMs < TimerHeap_[left].DeadlineMs) {
                best = right;
            }
            if (TimerHeap_[best].DeadlineMs >= node.DeadlineMs) {
                break;
            }
            TimerHeap_[index] = TimerHeap_[best];
            Conns_[TimerHeap_[index].Slot].HeapIndex_ = index;
            index = best;
        }
        TimerHeap_[index] = node;
        Conns_[node.Slot].HeapIndex_ = index;
        return index;
    }

    void RemoveHeapIndex(u32 index) noexcept {
        if (index >= TimerCount_) {
            return;
        }
        --TimerCount_;
        if (index != TimerCount_) {
            TimerHeap_[index] = TimerHeap_[TimerCount_];
            Connection& moved = Conns_[TimerHeap_[index].Slot];
            moved.HeapIndex_ = index;
            const u32 afterUp = SiftUp(index);
            (void)SiftDown(afterUp);
        }
    }

    void HeapSet(Connection& conn, u64 deadline) noexcept {
        if (deadline == 0) {
            RemoveTimer(conn);
            return;
        }
        if (conn.HeapIndex_ == kNoTimer) {
            const u32 index = TimerCount_;
            TimerCount_ = static_cast<u32>(TimerCount_ + 1u);
            TimerHeap_[index].DeadlineMs = deadline;
            TimerHeap_[index].Slot = conn.Slot_;
            conn.HeapIndex_ = index;
            (void)SiftUp(index);
            return;
        }
        const u32 index = conn.HeapIndex_;
        TimerHeap_[index].DeadlineMs = deadline;
        const u32 afterUp = SiftUp(index);
        (void)SiftDown(afterUp);
    }

    TimerNode* TimerHeap_ = nullptr;
    u32 TimerCount_ = 0;
};

} // namespace detail

// ---------------------------------------------------------------------------
// Connection / WorkerContext inline method bodies
// ---------------------------------------------------------------------------
inline bool Connection::IsOpen() const noexcept {
    return Active_ && Owner_ != nullptr;
}

inline u32 Connection::WorkerId() const noexcept {
    return Owner_ != nullptr ? Owner_->WorkerId_ : 0;
}

inline u64 Connection::Id() const noexcept {
    return (static_cast<u64>(WorkerId()) << 32) |
           static_cast<u64>(Slot_);
}

inline ReactorToken Connection::Token() const noexcept {
    return ReactorToken((static_cast<u64>(Generation_) << 32) |
                        static_cast<u64>(Slot_ + 1u));
}

inline const ServerConfig& Connection::Config() const noexcept {
    return Owner_->Config_;
}

inline bool Connection::Send(ByteSpan data) noexcept {
    if (!Active_ || Owner_ == nullptr) {
        return false;
    }
    return Owner_->QueueOutput(*this, data.Data, data.Length);
}

inline bool Connection::SendFrame(u16 type, u8 flags,
                                  ByteSpan payload) noexcept {
    if (!Active_ || Owner_ == nullptr) {
        return false;
    }
    return Owner_->QueueFrame(*this, type, flags, payload);
}

inline MutableByteSpan Connection::AcquireOutput(usize length) noexcept {
    if (!Active_ || Owner_ == nullptr) {
        return MutableByteSpan();
    }
    return Owner_->AcquireOutput(*this, length);
}

inline bool Connection::CommitOutput(usize usedBytes) noexcept {
    if (!Active_ || Owner_ == nullptr) {
        return false;
    }
    return Owner_->CommitOutput(*this, usedBytes);
}

inline void Connection::Close() noexcept {
    CloseAfterWrite(CloseReason::LocalClose);
}

inline void Connection::CloseAfterWrite(CloseReason reason) noexcept {
    if (Active_) {
        CloseAfterWrite_ = true;
        CloseReasonHint_ = reason;
    }
}

inline void Connection::CloseNow(CloseReason reason) noexcept {
    if (Active_) {
        CloseNowRequested_ = true;
        PendingReason_ = reason;
        CloseAfterWrite_ = false;
    }
}

inline void Connection::SetPhase(ConnectionPhase phase) noexcept {
    Phase_ = phase;
    if (Owner_ != nullptr) {
        PhaseStartMs_ = detail::WorkerCore::NowMs();
    }
}

inline void Connection::MarkRequestComplete() noexcept {
    if (Owner_ == nullptr) {
        return;
    }
    if (Owner_->Counters_ != nullptr) {
        Owner_->Counters_->RequestOne();
    }
    ++RequestsDone_;
    RequestWindowStartMs_ = detail::WorkerCore::NowMs();
    const ServerConfig& config = Owner_->Config_;
    if (config.KeepAliveMaxRequests != 0 &&
        RequestsDone_ >= config.KeepAliveMaxRequests) {
        CloseAfterWrite_ = true;
    }
}

inline u32 WorkerContext::Id() const noexcept {
    return Core_ != nullptr ? Core_->WorkerId_ : 0;
}

inline const ServerConfig& WorkerContext::Config() const noexcept {
    return Core_->Config_;
}

inline usize WorkerContext::MaxConnections() const noexcept {
    return Core_ != nullptr ? static_cast<usize>(Core_->MaxConnections_) : 0;
}

inline WorkerStats WorkerContext::Stats() const noexcept {
    return Core_ != nullptr && Core_->Counters_ != nullptr
               ? Core_->Counters_->Snapshot()
               : WorkerStats{};
}

inline u64 WorkerContext::NowMs() const noexcept {
    return detail::WorkerCore::NowMs();
}

inline ReactorError WorkerContext::Wake() const noexcept {
    return Core_ != nullptr && Core_->WakeProxy_ != nullptr
               ? Core_->WakeProxy_->Wake()
               : ReactorError::Closed;
}

// ---------------------------------------------------------------------------
// Per-worker reactor loop / Рабочий цикл на ядро
// ---------------------------------------------------------------------------
namespace detail {

template <typename Handler, typename Backend>
class HighloadWorker {
public:
    using ReactorType = Reactor<Backend>;
    static constexpr usize kEventBatch = 512;

    HighloadWorker(const ftl::Atomic<u32>* stopFlag, StartCoordinator* coord,
                   const ServerConfig* config, u32 workerId,
                   WakeProxy* wakeProxy, WorkerCounters* counters) noexcept
        : StopFlag_(stopFlag), Coord_(coord), ConfigSource_(config),
          WakeProxy_(wakeProxy), Counters_(counters), WorkerId_(workerId),
          Core_(), Context_(&Core_), Reactor_(), Handler_(), Listener_() {}

    ~HighloadWorker() noexcept {
        if (WakeProxy_ != nullptr) {
            WakeProxy_->Disable();
        }
        CloseAllConnections(CloseReason::ServerStop);
        if (HandlerStarted_) {
            if constexpr (requires { Handler_.OnWorkerStop(Context_); }) {
                Handler_.OnWorkerStop(Context_);
            }
            HandlerStarted_ = false;
        }
        if (Core_.ListenerOpen_) {
            if (Listener_.IsOpen()) {
                (void)Reactor_.Remove(Listener_.Native());
                (void)Listener_.Close();
            }
            Core_.ListenerOpen_ = false;
        }
        Core_.ReleaseStorage();
    }

    HighloadWorker(const HighloadWorker&) = delete;
    HighloadWorker& operator=(const HighloadWorker&) = delete;

    [[nodiscard]] ReactorError Initialize() noexcept {
        WakeProxy_->Enable(&Reactor_, &WakeThunk);
        if (StopRequested()) {
            return ReactorError::Closed;
        }
        if (Coord_->IsFailed()) {
            return ReactorError::Closed;
        }
        if (!Reactor_.IsValid()) {
            return Reactor_.LastError();
        }
        const ReactorError storageError =
            Core_.InitStorage(WorkerId_, *ConfigSource_, Counters_, WakeProxy_);
        if (storageError != ReactorError::None) {
            return storageError;
        }
        const ReactorError listenerError = OpenListener();
        if (listenerError != ReactorError::None) {
            return listenerError;
        }
        const char* activeBackendName = Backend::Name();
        bool usingFallback = false;
        if constexpr (requires(Backend& backend) {
                          backend.ActiveBackendName();
                      }) {
            activeBackendName = Reactor_.GetBackend().ActiveBackendName();
        }
        if constexpr (requires(Backend& backend) {
                          backend.UsingFallback();
                      }) {
            usingFallback = Reactor_.GetBackend().UsingFallback();
        }
        if (WorkerId_ == 0) {
            ftl::mt::LockGuard<ftl::mt::Mutex> guard(Coord_->Lock);
            Coord_->ActiveBackendName = activeBackendName;
            Coord_->UsingFallback = usingFallback;
        }
        if constexpr (requires { Handler_.OnWorkerStart(Context_); }) {
            Handler_.OnWorkerStart(Context_);
        }
        HandlerStarted_ = true;
        Coord_->MarkReady();
        return ReactorError::None;
    }

    void Run() noexcept {
        while (!StopRequested()) {
            ExpireTimers();
            if (StopRequested()) {
                break;
            }
            const i32 timeoutMs = ComputeWaitTimeoutMs();
            const Result<ReadyEvents> ready = Reactor_.Wait(
                ftl::span<Event>(EventScratch_, kEventBatch), timeoutMs);
            if (!ready) {
                if (ready.error == ReactorError::Interrupted) {
                    continue;
                }
                if (ready.error == ReactorError::Busy ||
                    ready.error == ReactorError::WouldBlock) {
                    ftl::mt::ThisThread::yield();
                    continue;
                }
                ftl::sys::SleepNs(1000000);
                continue;
            }
            if (StopRequested()) {
                break;
            }
            if (ListenerFailed_) {
                break;
            }
            for (usize i = 0; i < ready.value.Count; ++i) {
                if (!HandleEvent(ready.value.Buffer[i])) {
                    break;
                }
                if (StopRequested()) {
                    break;
                }
            }
        }
    }

private:
    static ReactorError WakeThunk(void* context) noexcept {
        return static_cast<ReactorType*>(context)->Wake();
    }

    bool StopRequested() const noexcept {
        return StopFlag_ != nullptr &&
               StopFlag_->Load(ftl::MemoryOrder::Acquire) != 0;
    }

    ReactorError OpenListener() noexcept {
        Address bindAddress = Core_.Config_.BindAddress;
        u16 port = bindAddress.Port();
        if (port == 0 && WorkerId_ != 0) {
            ftl::mt::LockGuard<ftl::mt::Mutex> guard(Coord_->Lock);
            while (!Coord_->PortResolved && !Coord_->Failed &&
                   !StopRequested()) {
                Coord_->Cv.wait(Coord_->Lock);
            }
            if (Coord_->Failed || StopRequested() || !Coord_->PortResolved) {
                return ReactorError::Closed;
            }
            port = Coord_->BoundPort;
        }
        if (port != 0) {
            (void)bindAddress.SetPort(port);
        }
        Socket listener;
        SocketResult result = listener.Open(bindAddress.Family(), SOCK_STREAM, 0);
        if (!result.Ok()) {
            return detail::FromSocketError(result.Error);
        }
        if (Core_.Config_.ReusePort) {
            const SocketResult reuseResult = SetReusePort(listener, true);
            if (!reuseResult.Ok()) {
                if (!(Core_.Config_.Workers == 1 &&
                      reuseResult.Error == SocketError::NotSupported)) {
                    return detail::FromSocketError(reuseResult.Error);
                }
            }
        }
        result = listener.SetReuseAddress(true);
        if (!result.Ok()) {
            return detail::FromSocketError(result.Error);
        }
        result = listener.Bind(bindAddress);
        if (!result.Ok()) {
            return detail::FromSocketError(result.Error);
        }
        result = listener.Listen(Core_.Config_.Backlog);
        if (!result.Ok()) {
            return detail::FromSocketError(result.Error);
        }
        result = listener.SetNonBlocking(true);
        if (!result.Ok()) {
            return detail::FromSocketError(result.Error);
        }
        u16 actualPort = bindAddress.Port();
        if (actualPort == 0) {
            Address local;
            result = listener.GetLocalAddress(&local);
            if (!result.Ok()) {
                return detail::FromSocketError(result.Error);
            }
            actualPort = local.Port();
        }
        if (WorkerId_ == 0) {
            ftl::mt::LockGuard<ftl::mt::Mutex> guard(Coord_->Lock);
            Coord_->BoundPort = actualPort;
            Coord_->PortResolved = true;
            Coord_->Cv.notify_all();
        }
        const ReactorError addError =
            Reactor_.Add(listener.Native(), Interest::Readable, ReactorToken(0));
        if (addError != ReactorError::None) {
            return addError;
        }
        Listener_ = static_cast<Socket&&>(listener);
        Core_.ListenerOpen_ = true;
        return ReactorError::None;
    }

    void ExpireTimers() noexcept {
        u64 deadline = 0;
        while (Core_.PeekTimer(&deadline)) {
            const u64 now = WorkerCore::NowMs();
            if (deadline > now) {
                break;
            }
            const u32 slot = Core_.PopTimer();
            if (slot == WorkerCore::kNoTimer ||
                slot >= Core_.MaxConnections()) {
                continue;
            }
            Connection& conn = Core_.Conn(slot);
            if (!conn.Active_) {
                continue;
            }
            CloseReason reason = CloseReason::None;
            if (Core_.TimeoutReason(conn, now, &reason)) {
                CloseConnection(slot, reason);
            } else {
                Core_.RefreshDeadline(conn, now);
            }
        }
    }

    i32 ComputeWaitTimeoutMs() noexcept {
        u64 deadline = 0;
        if (!Core_.PeekTimer(&deadline)) {
            return -1;
        }
        const u64 now = WorkerCore::NowMs();
        if (deadline <= now) {
            return 0;
        }
        const u64 difference = deadline - now;
        if (difference > 0x7FFFFFFFull) {
            return 0x7FFFFFFF;
        }
        return static_cast<i32>(difference);
    }

    void SetInterest(Connection& conn, Interest interest) noexcept {
        if (conn.CurrentInterest_ == interest) {
            return;
        }
        if (Reactor_.Modify(conn.Socket_.Native(), interest, conn.Token()) ==
            ReactorError::None) {
            conn.CurrentInterest_ = interest;
        }
    }

    void ResetPhaseTimerForOutputDrain(Connection& conn, u64 now) noexcept {
        conn.PhaseStartMs_ = now;
        conn.LastActiveMs_ = now;
    }

    bool FlushConnection(u32 slot) noexcept {
        Connection& conn = Core_.Conn(slot);
        const bool hadOutput = conn.OutBytes_ > 0;
        const FlushResult status = Core_.FlushOutput(conn);
        if (status == FlushResult::Failed) {
            CloseConnection(slot, CloseReason::Error);
            return false;
        }
        if (status == FlushResult::Pending) {
            SetInterest(conn, Interest::Writable);
            Core_.RefreshDeadline(conn, WorkerCore::NowMs());
            return true;
        }
        if (hadOutput) {
            ResetPhaseTimerForOutputDrain(conn, WorkerCore::NowMs());
        }
        if (conn.CloseNowRequested_) {
            CloseConnection(slot, conn.PendingReason_);
            return false;
        }
        if (conn.CloseAfterWrite_) {
            CloseConnection(slot, conn.CloseReasonHint_);
            return false;
        }
        SetInterest(conn, Interest::Readable);
        Core_.RefreshDeadline(conn, WorkerCore::NowMs());
        return true;
    }

    u64 NextGeneration() noexcept {
        ++NextGeneration_;
        if (NextGeneration_ == 0) {
            NextGeneration_ = 1;
        }
        return NextGeneration_;
    }

    bool HandleEvent(const Event& event) noexcept {
        const u64 token = event.Token.UserData;
        if (token == 0) {
            if (HasEvent(event.Ready, EventMask::Error) ||
                HasEvent(event.Ready, EventMask::Invalid)) {
                ListenerFailed_ = true;
                return false;
            }
            if (HasEvent(event.Ready, EventMask::Readable)) {
                AcceptLoop();
            }
            return true;
        }
        const u32 slotPlus = static_cast<u32>(token & 0xFFFFFFFFu);
        if (slotPlus == 0) {
            return true;
        }
        const u32 slot = slotPlus - 1u;
        const u32 generation = static_cast<u32>(token >> 32);
        if (static_cast<usize>(slot) >= Core_.MaxConnections()) {
            return true;
        }
        Connection& conn = Core_.Conn(slot);
        if (!conn.Active_ || static_cast<u32>(conn.Generation_) != generation) {
            return true;
        }
        if (HasEvent(event.Ready, EventMask::Error) ||
            HasEvent(event.Ready, EventMask::Invalid)) {
            CloseConnection(slot, CloseReason::Error);
            return true;
        }
        if (HasEvent(event.Ready, EventMask::Writable) &&
            conn.OutBytes_ > 0) {
            if (!FlushConnection(slot)) {
                return true;
            }
            if (conn.OutBytes_ > 0) {
                return true;
            }
        }
        if (HasEvent(event.Ready, EventMask::Readable) &&
            !conn.CloseNowRequested_ && !conn.CloseAfterWrite_ &&
            conn.OutBytes_ == 0) {
            if (Core_.Config_.EnableFrameCodec) {
                HandleFrameReadable(slot);
            } else {
                HandleStreamReadable(slot);
            }
        } else if (HasEvent(event.Ready, EventMask::HangUp) &&
                   !conn.CloseNowRequested_ && !conn.CloseAfterWrite_ &&
                   conn.OutBytes_ == 0) {
            CloseConnection(slot, CloseReason::PeerClosed);
        }
        return true;
    }

    void AcceptLoop() noexcept {
        static constexpr u32 kMaxAcceptBatch = 256u;
        for (u32 acceptedCount = 0; acceptedCount < kMaxAcceptBatch; ++acceptedCount) {
            Socket child;
            Address peer;
            const SocketResult accepted =
                Listener_.Accept(&peer, &child);
            if (!accepted.Ok()) {
                break;
            }
            (void)child.SetNonBlocking(true);
            if (Core_.Config_.TcpNoDelay) {
                (void)child.SetNoDelay(true);
            }
            if (!Core_.HasFreeSlot()) {
                Counters_->Backpressure();
                Counters_->DroppedOne();
                RejectSocket(child);
                continue;
            }
            BufferBlock* input = Core_.Pool_.Acquire();
            if (input == nullptr) {
                Counters_->PoolExhaustedOne();
                Counters_->Backpressure();
                Counters_->DroppedOne();
                RejectSocket(child);
                continue;
            }
            const u32 slot = Core_.TakeFreeSlot();
            Connection& conn = Core_.Conn(slot);
            conn.Owner_ = &Core_;
            conn.Slot_ = slot;
            conn.Active_ = true;
            conn.Opened_ = false;
            conn.CloseAfterWrite_ = false;
            conn.CloseNowRequested_ = false;
            conn.PendingReason_ = CloseReason::LocalClose;
            conn.CloseReasonHint_ = CloseReason::LocalClose;
            conn.Generation_ = NextGeneration();
            conn.CurrentInterest_ = Interest::Readable;
            conn.Socket_ = static_cast<Socket&&>(child);
            conn.Peer_ = peer;
            conn.Input_ = input;
            input->Offset = 0;
            input->Length = 0;
            input->Next = nullptr;
            conn.InputLen_ = 0;
            conn.OutHead_ = nullptr;
            conn.OutTail_ = nullptr;
            conn.ReservedOut_ = nullptr;
            conn.ReservedOutSize_ = 0;
            conn.OutBytes_ = 0;
            conn.Phase_ = ConnectionPhase::Header;
            const u64 now = WorkerCore::NowMs();
            conn.PhaseStartMs_ = now;
            conn.LastActiveMs_ = now;
            conn.RequestWindowStartMs_ = now;
            conn.OutputStartMs_ = 0;
            conn.DeadlineMs_ = 0;
            conn.HeapIndex_ = WorkerCore::kNoTimer;
            conn.RequestsDone_ = 0;
            conn.UserData_ = 0;
            if (Core_.Config_.EnableFrameCodec) {
                const u32 maxPayload =
                    Core_.Config_.MaxFramePayload == 0
                        ? detail::kDefaultMaxPayload
                        : Core_.Config_.MaxFramePayload;
                (void)conn.Decoder_.BindExternal(
                    MutableByteSpan(input->Data, input->Capacity), maxPayload);
            } else {
                conn.Decoder_.Reset();
            }
            const ReactorError addError = Reactor_.Add(
                conn.Socket_.Native(), Interest::Readable, conn.Token());
            if (addError != ReactorError::None) {
                Counters_->DroppedOne();
                Core_.ReleaseConnectionBuffers(conn);
                conn.Active_ = false;
                conn.Socket_.Close();
                conn.Owner_ = nullptr;
                Core_.FreeConnectionSlot(slot);
                continue;
            }
            Counters_->AcceptedOne();
            Counters_->ActiveOne();
            conn.Opened_ = true;
            if constexpr (requires { Handler_.OnOpen(Context_, conn); }) {
                Handler_.OnOpen(Context_, conn);
            }
            if (conn.CloseNowRequested_) {
                CloseConnection(slot, conn.PendingReason_);
                continue;
            }
            if (conn.OutBytes_ > 0) {
                if (!FlushConnection(slot)) {
                    continue;
                }
            }
            if (!conn.Active_) {
                continue;
            }
            if (conn.OutBytes_ > 0) {
                continue;
            }
            if (conn.CloseAfterWrite_) {
                CloseConnection(slot, conn.CloseReasonHint_);
                continue;
            }
            SetInterest(conn, Interest::Readable);
            Core_.RefreshDeadline(conn, WorkerCore::NowMs());
        }
    }

    void RejectSocket(Socket& socket) noexcept {
        if constexpr (requires { Handler_.OnReject(Context_, socket); }) {
            Handler_.OnReject(Context_, socket);
        }
        (void)socket.Close();
    }

    usize InvokeOnData(Connection& conn) noexcept {
        const ByteSpan data(conn.Input_->Data, conn.InputLen_);
        if constexpr (requires { Handler_.OnData(Context_, conn, data); }) {
            if constexpr (ftl::IsVoidV<
                              decltype(Handler_.OnData(Context_, conn, data))>) {
                Handler_.OnData(Context_, conn, data);
                return data.Length;
            } else {
                const auto value = Handler_.OnData(Context_, conn, data);
                usize consumed = static_cast<usize>(value);
                return consumed > data.Length ? data.Length : consumed;
            }
        } else {
            return data.Length;
        }
    }

    template <typename FrameType>
    void InvokeOnFrame(Connection& conn, const FrameType& frame) noexcept {
        if constexpr (requires { Handler_.OnFrame(Context_, conn, frame); }) {
            Handler_.OnFrame(Context_, conn, frame);
        } else if constexpr (requires {
                                 Handler_.OnData(Context_, conn, frame.Payload);
                             }) {
            (void)Handler_.OnData(Context_, conn, frame.Payload);
        }
    }

    void HandleStreamReadable(u32 slot) noexcept {
        Connection& conn = Core_.Conn(slot);
        const usize limit = Core_.InputLimit();
        for (;;) {
            if (!conn.Active_) {
                return;
            }
            if (conn.CloseNowRequested_) {
                CloseConnection(slot, conn.PendingReason_);
                return;
            }
            if (conn.CloseAfterWrite_) {
                break;
            }
            bool peerEof = false;
            bool readError = false;
            bool inputFull = false;
            for (;;) {
                const usize room = limit - conn.InputLen_;
                if (room == 0) {
                    inputFull = true;
                    break;
                }
                const SocketIoResult received =
                    conn.Socket_.Recv(conn.Input_->Data + conn.InputLen_, room);
                if (received.Error == SocketError::WouldBlock) {
                    break;
                }
                if (received.Error == SocketError::Closed ||
                    (received.Error == SocketError::None &&
                     received.Bytes == 0)) {
                    peerEof = true;
                    break;
                }
                if (received.Error != SocketError::None) {
                    readError = true;
                    break;
                }
                if (received.Bytes == 0) {
                    peerEof = true;
                    break;
                }
                conn.InputLen_ += received.Bytes;
                Counters_->Read(received.Bytes);
                conn.LastActiveMs_ = WorkerCore::NowMs();
                if (conn.InputLen_ < limit) {
                    continue;
                }
                inputFull = true;
                break;
            }
            if (readError) {
                CloseConnection(slot, CloseReason::Error);
                return;
            }
            bool madeProgress = false;
            while (conn.InputLen_ > 0) {
                const usize before = conn.InputLen_;
                usize consumed = InvokeOnData(conn);
                if (!conn.Active_) {
                    return;
                }
                if (conn.CloseNowRequested_) {
                    CloseConnection(slot, conn.PendingReason_);
                    return;
                }
                if (consumed > before) {
                    consumed = before;
                }
                if (consumed > 0) {
                    Core_.ConsumeInput(conn, consumed);
                    madeProgress = true;
                }
                if (conn.CloseAfterWrite_) {
                    break;
                }
                if (consumed == 0) {
                    break;
                }
            }
            if (!conn.Active_) {
                return;
            }
            if (conn.CloseAfterWrite_) {
                break;
            }
            if (inputFull && !madeProgress) {
                CloseConnection(slot, CloseReason::InputOverflow);
                return;
            }
            if (peerEof) {
                if (!conn.CloseAfterWrite_) {
                    conn.CloseReasonHint_ = CloseReason::PeerClosed;
                }
                conn.CloseAfterWrite_ = true;
                break;
            }
            if (conn.OutBytes_ > 0) {
                break;
            }
            if (!inputFull) {
                break;
            }
        }
        if (!conn.Active_) {
            return;
        }
        if (conn.CloseNowRequested_) {
            CloseConnection(slot, conn.PendingReason_);
            return;
        }
        if (conn.CloseAfterWrite_) {
            if (conn.OutBytes_ > 0) {
                (void)FlushConnection(slot);
                return;
            }
            CloseConnection(slot, conn.CloseReasonHint_);
            return;
        }
        if (conn.OutBytes_ > 0) {
            if (!FlushConnection(slot)) {
                return;
            }
            if (!conn.Active_ || conn.OutBytes_ > 0) {
                return;
            }
        }
        SetInterest(conn, Interest::Readable);
        Core_.RefreshDeadline(conn, WorkerCore::NowMs());
    }

    void HandleFrameReadable(u32 slot) noexcept {
        Connection& conn = Core_.Conn(slot);
        bool peerEof = false;
        for (;;) {
            if (!conn.Active_) {
                return;
            }
            if (conn.CloseNowRequested_) {
                CloseConnection(slot, conn.PendingReason_);
                return;
            }
            if (conn.CloseAfterWrite_) {
                break;
            }
            const MutableByteSpan writable = conn.Decoder_.WritableSpan();
            if (writable.Data == nullptr || writable.Length == 0) {
                CloseConnection(slot, CloseReason::InputOverflow);
                return;
            }
            const SocketIoResult received =
                conn.Socket_.Recv(writable.Data, writable.Length);
            if (received.Error == SocketError::WouldBlock) {
                break;
            }
            if (received.Error == SocketError::Closed ||
                (received.Error == SocketError::None &&
                 received.Bytes == 0)) {
                peerEof = true;
                break;
            }
            if (received.Error != SocketError::None) {
                CloseConnection(slot, CloseReason::Error);
                return;
            }
            if (received.Bytes == 0) {
                peerEof = true;
                break;
            }
            if (conn.Decoder_.Commit(received.Bytes) != NetError::None) {
                CloseConnection(slot, CloseReason::FrameError);
                return;
            }
            Counters_->Read(received.Bytes);
            conn.LastActiveMs_ = WorkerCore::NowMs();
            for (;;) {
                FrameView view{};
                NetError frameError = NetError::NeedMoreData;
                if (!conn.Decoder_.NextFrame(&view, &frameError)) {
                    if (frameError == NetError::NeedMoreData) {
                        break;
                    }
                    CloseConnection(slot, CloseReason::FrameError);
                    return;
                }
                conn.MarkRequestComplete();
                InvokeOnFrame(conn, view);
                if (!conn.Active_) {
                    return;
                }
                if (conn.CloseNowRequested_) {
                    CloseConnection(slot, conn.PendingReason_);
                    return;
                }
                if (conn.CloseAfterWrite_) {
                    break;
                }
            }
            if (conn.CloseNowRequested_) {
                CloseConnection(slot, conn.PendingReason_);
                return;
            }
            if (conn.CloseAfterWrite_) {
                break;
            }
            if (conn.OutBytes_ > 0) {
                if (!FlushConnection(slot)) {
                    return;
                }
                if (!conn.Active_ || conn.OutBytes_ > 0) {
                    return;
                }
            }
        }
        if (!conn.Active_) {
            return;
        }
        if (conn.CloseNowRequested_) {
            CloseConnection(slot, conn.PendingReason_);
            return;
        }
        if (peerEof) {
            if (!conn.CloseAfterWrite_) {
                conn.CloseReasonHint_ = CloseReason::PeerClosed;
            }
            conn.CloseAfterWrite_ = true;
        }
        if (conn.CloseAfterWrite_) {
            if (conn.OutBytes_ > 0) {
                (void)FlushConnection(slot);
                return;
            }
            CloseConnection(slot, conn.CloseReasonHint_);
            return;
        }
        if (conn.OutBytes_ > 0) {
            if (!FlushConnection(slot)) {
                return;
            }
            if (!conn.Active_ || conn.OutBytes_ > 0) {
                return;
            }
        }
        SetInterest(conn, Interest::Readable);
        Core_.RefreshDeadline(conn, WorkerCore::NowMs());
    }

    void CloseConnection(u32 slot, CloseReason reason) noexcept {
        Connection& conn = Core_.Conn(slot);
        if (!conn.Active_) {
            return;
        }
        conn.Active_ = false;
        if (conn.Socket_.IsOpen()) {
            (void)Reactor_.Remove(conn.Socket_.Native());
            (void)conn.Socket_.Close();
        }
        Core_.RemoveTimer(conn);
        Core_.ReleaseConnectionBuffers(conn);
        Counters_->ClosedOne();
        if (IsTimeoutCloseReason(reason)) {
            Counters_->TimeoutOne();
        }
        Counters_->ActiveMinusOne();
        const bool opened = conn.Opened_;
        conn.Opened_ = false;
        if (opened) {
            if constexpr (requires(WorkerContext& w, Connection& c,
                                   CloseReason r) {
                              Handler_.OnClose(w, c, r);
                          }) {
                Handler_.OnClose(Context_, conn, reason);
            }
        }
        conn.Owner_ = nullptr;
        conn.Socket_ = Socket();
        conn.OutHead_ = nullptr;
        conn.OutTail_ = nullptr;
        Core_.FreeConnectionSlot(slot);
    }

    void CloseAllConnections(CloseReason reason) noexcept {
        if (!Core_.HasConnections()) {
            return;
        }
        for (u32 slot = 0; slot < Core_.MaxConnections(); ++slot) {
            if (Core_.Conn(slot).Active_) {
                CloseConnection(slot, reason);
            }
        }
    }

    const ftl::Atomic<u32>* StopFlag_ = nullptr;
    StartCoordinator* Coord_ = nullptr;
    const ServerConfig* ConfigSource_ = nullptr;
    WakeProxy* WakeProxy_ = nullptr;
    WorkerCounters* Counters_ = nullptr;
    u32 WorkerId_ = 0;
    WorkerCore Core_;
    WorkerContext Context_;
    ReactorType Reactor_;
    Handler Handler_;
    Socket Listener_;
    bool HandlerStarted_ = false;
    bool ListenerFailed_ = false;
    u64 NextGeneration_ = 0;
    Event EventScratch_[kEventBatch];
};

} // namespace detail

template <typename Handler>
concept HighloadHandler = requires(Handler& handler, WorkerContext& worker,
                                   Connection& conn) {
    requires (requires { handler.OnOpen(worker, conn); } ||
              requires { handler.OnClose(worker, conn, CloseReason::None); } ||
              requires { handler.OnData(worker, conn, ByteSpan()); } ||
              requires { handler.OnFrame(worker, conn, FrameView{}); });
};

namespace detail {

template <typename Handler, typename Backend>
struct WorkerStorage {
    alignas(64) u8 Raw[sizeof(HighloadWorker<Handler, Backend>)];
    ftl::mt::Thread Thread;
    WakeProxy Wake;
    WorkerCounters Counters;

    WorkerStorage() noexcept : Thread(), Wake(), Counters() {}
    ~WorkerStorage() noexcept = default;
    WorkerStorage(const WorkerStorage&) = delete;
    WorkerStorage& operator=(const WorkerStorage&) = delete;

    HighloadWorker<Handler, Backend>* WorkerObject() noexcept {
        return reinterpret_cast<HighloadWorker<Handler, Backend>*>(Raw);
    }
};

} // namespace detail

template <typename Handler, typename BackendSpec = BestReactorBackend>
class HighloadServer {
public:
    using Backend = detail::ReactorBackendT<BackendSpec>;
    using ReactorType = Reactor<Backend>;
    static constexpr u32 kMaxWorkers = 256;

    explicit HighloadServer(const ServerConfig& config = ServerConfig()) noexcept
        : BaseConfig_(config), set(BaseConfig_), Config_(config),
          StorageRaw_(nullptr), BoundPort_(0), ActiveBackendName_("unknown"),
          BackendUsingFallback_(false),
          Running_(0), StopRequested_(0) {
        workers_ = ResolveWorkerCount(config.Workers);
        LastStats_ = ServerStats{};
    }

    ~HighloadServer() noexcept { (void)Stop(); }

    HighloadServer(const HighloadServer&) = delete;
    HighloadServer& operator=(const HighloadServer&) = delete;

    ReactorError Start() noexcept {
        ftl::mt::LockGuard<ftl::mt::Mutex> lifecycleGuard(LifecycleLock_);
        if (StorageRaw_ != nullptr) {
            return ReactorError::Busy;
        }
        Config_ = BaseConfig_;
        const ReactorError validation = ValidateAndNormalize();
        if (validation != ReactorError::None) {
            return validation;
        }
        StartCoord_.Reset();
        StopRequested_.Store(0, ftl::MemoryOrder::Release);
        Running_.Store(0, ftl::MemoryOrder::Release);
        BoundPort_ = 0;
        ActiveBackendName_ = "unknown";
        BackendUsingFallback_ = false;
        LastStats_ = ServerStats{};
        using Storage = detail::WorkerStorage<Handler, Backend>;
        const usize storageCount = static_cast<usize>(workers_);
        StorageRaw_ = ftl::mt::alloc(sizeof(Storage) * storageCount,
                                     alignof(Storage));
        if (StorageRaw_ == nullptr) {
            return ReactorError::OutOfMemory;
        }
        Storage* storages = static_cast<Storage*>(StorageRaw_);
        for (usize i = 0; i < storageCount; ++i) {
            ::new (ftl::Place, storages + i) Storage();
        }
        u32 spawned = 0;
        for (u32 i = 0; i < workers_; ++i) {
            Storage* storage = storages + i;
            storage->Thread = ftl::mt::Thread(
                [this, storages, i]() noexcept {
                    WorkerMain(storages, i);
                });
            if (!storage->Thread.joinable()) {
                StartCoord_.Fail(ReactorError::Busy);
                break;
            }
            ++spawned;
        }
        {
            ftl::mt::LockGuard<ftl::mt::Mutex> guard(StartCoord_.Lock);
            while (!StartCoord_.Failed &&
                   StartCoord_.ReadyCount < spawned) {
                StartCoord_.Cv.wait(StartCoord_.Lock);
            }
        }
        if (StartCoord_.Failed || spawned != workers_) {
            ReactorError failure = ReactorError::Busy;
            {
                ftl::mt::LockGuard<ftl::mt::Mutex> guard(StartCoord_.Lock);
                failure = StartCoord_.Failed ? StartCoord_.Error
                                             : ReactorError::Busy;
            }
            CleanupFailedStart(storages, workers_);
            return failure != ReactorError::None ? failure
                                                 : ReactorError::IoError;
        }
        {
            ftl::mt::LockGuard<ftl::mt::Mutex> guard(StartCoord_.Lock);
            BoundPort_ = StartCoord_.BoundPort;
            ActiveBackendName_ = StartCoord_.ActiveBackendName != nullptr
                                     ? StartCoord_.ActiveBackendName
                                     : Backend::Name();
            BackendUsingFallback_ = StartCoord_.UsingFallback;
        }
        Running_.Store(1, ftl::MemoryOrder::Release);
        return ReactorError::None;
    }

    ReactorError Stop() noexcept {
        ftl::mt::LockGuard<ftl::mt::Mutex> lifecycleGuard(LifecycleLock_);
        Running_.Store(0, ftl::MemoryOrder::Release);
        if (StorageRaw_ == nullptr) {
            return ReactorError::None;
        }
        StopRequested_.Store(1, ftl::MemoryOrder::Release);
        using Storage = detail::WorkerStorage<Handler, Backend>;
        Storage* storages = static_cast<Storage*>(StorageRaw_);
        const usize storageCount = static_cast<usize>(workers_);
        for (usize i = 0; i < storageCount; ++i) {
            (void)storages[i].Wake.Wake();
        }
        for (usize i = 0; i < storageCount; ++i) {
            if (storages[i].Thread.joinable()) {
                storages[i].Thread.join();
            }
        }
        LastStats_ = Aggregate(storages, storageCount);
        for (usize i = 0; i < storageCount; ++i) {
            storages[i].~Storage();
        }
        ftl::mt::dealloc(StorageRaw_);
        StorageRaw_ = nullptr;
        return ReactorError::None;
    }

    ReactorError Shutdown() noexcept { return Stop(); }

    [[nodiscard]] bool IsRunning() const noexcept {
        return StorageRaw_ != nullptr &&
               Running_.Load(ftl::MemoryOrder::Acquire) != 0;
    }

    [[nodiscard]] u16 Port() const noexcept { return BoundPort_; }
    [[nodiscard]] u32 WorkerCount() const noexcept { return workers_; }
    [[nodiscard]] const ServerConfig& Config() const noexcept { return Config_; }
    [[nodiscard]] const char* ActiveBackendName() const noexcept {
        return ActiveBackendName_;
    }
    [[nodiscard]] bool BackendUsingFallback() const noexcept {
        return BackendUsingFallback_;
    }

    [[nodiscard]] ServerStats Stats() const noexcept {
        if (StorageRaw_ == nullptr) {
            ServerStats copy = LastStats_;
            copy.Workers = workers_;
            return copy;
        }
        using Storage = detail::WorkerStorage<Handler, Backend>;
        const Storage* storages = static_cast<const Storage*>(StorageRaw_);
        ServerStats stats = Aggregate(storages,
                                      static_cast<usize>(workers_));
        stats.Workers = workers_;
        return stats;
    }

    [[nodiscard]] WorkerStats WorkerStatsFor(u32 workerId) const noexcept {
        if (StorageRaw_ == nullptr ||
            workerId >= static_cast<u32>(workers_)) {
            return WorkerStats{};
        }
        using Storage = detail::WorkerStorage<Handler, Backend>;
        const Storage* storages = static_cast<const Storage*>(StorageRaw_);
        return storages[workerId].Counters.Snapshot();
    }

    [[nodiscard]] ReactorError WakeWorker(u32 workerId) noexcept {
        if (StorageRaw_ == nullptr ||
            workerId >= static_cast<u32>(workers_)) {
            return ReactorError::InvalidArgument;
        }
        using Storage = detail::WorkerStorage<Handler, Backend>;
        Storage* storages = static_cast<Storage*>(StorageRaw_);
        return storages[workerId].Wake.Wake();
    }

    [[nodiscard]] ReactorError WakeAll() noexcept {
        if (StorageRaw_ == nullptr) {
            return ReactorError::Closed;
        }
        using Storage = detail::WorkerStorage<Handler, Backend>;
        Storage* storages = static_cast<Storage*>(StorageRaw_);
        ReactorError result = ReactorError::None;
        for (usize i = 0; i < static_cast<usize>(workers_); ++i) {
            const ReactorError error = storages[i].Wake.Wake();
            if (error != ReactorError::None && result == ReactorError::None) {
                result = error;
            }
        }
        return result;
    }

    static constexpr const char* BackendName() noexcept {
        return Backend::Name();
    }

    ReactorError start() noexcept { return Start(); }
    ReactorError stop() noexcept { return Stop(); }
    ReactorError shutdown() noexcept { return Shutdown(); }
    [[nodiscard]] bool running() const noexcept { return IsRunning(); }
    [[nodiscard]] u16 port() const noexcept { return Port(); }
    [[nodiscard]] u32 workerCount() const noexcept { return WorkerCount(); }
    [[nodiscard]] u32 workers() const noexcept { return WorkerCount(); }
    [[nodiscard]] const ServerConfig& config() const noexcept {
        return Config();
    }
    [[nodiscard]] ServerStats stats() const noexcept { return Stats(); }
    [[nodiscard]] const char* backendName() const noexcept {
        return ActiveBackendName();
    }
    [[nodiscard]] ReactorError wakeWorker(u32 workerId) noexcept {
        return WakeWorker(workerId);
    }
    [[nodiscard]] ReactorError wakeAll() noexcept { return WakeAll(); }

private:
    static u32 ResolveWorkerCount(u32 requested) noexcept {
        if (requested != 0) {
            return requested;
        }
        u32 hardware = ftl::mt::Thread::hardware_concurrency();
        if (hardware == 0) {
            hardware = 1;
        }
        return hardware > kMaxWorkers ? kMaxWorkers : hardware;
    }

    ReactorError ValidateAndNormalize() noexcept {
        if (BaseConfig_.Workers > kMaxWorkers) {
            return ReactorError::InvalidArgument;
        }
        workers_ = ResolveWorkerCount(BaseConfig_.Workers);
        if (workers_ == 0 || workers_ > kMaxWorkers) {
            return ReactorError::InvalidArgument;
        }
        if (Config_.Backlog <= 0) {
            return ReactorError::InvalidArgument;
        }
        if (Config_.MaxConnectionsPerWorker == 0 ||
            Config_.MaxConnectionsPerWorker > (1u << 20)) {
            return ReactorError::InvalidArgument;
        }
        if (Config_.BufferBlockSize < 16) {
            return ReactorError::InvalidArgument;
        }
        if (Config_.BufferPoolBlocks == 0) {
            const usize base = Config_.MaxConnectionsPerWorker;
            if (base > (static_cast<usize>(-1) - 32) / 2) {
                return ReactorError::InvalidArgument;
            }
            Config_.BufferPoolBlocks = base * 2u + 32u;
        }
        if (Config_.BufferPoolBlocks > 0x7FFFFFFFu ||
            Config_.BufferBlockSize >
                static_cast<usize>(-1) / Config_.BufferPoolBlocks) {
            return ReactorError::InvalidArgument;
        }
        if (Config_.MaxOutputBytes == 0) {
            Config_.MaxOutputBytes =
                Config_.BufferPoolBlocks * Config_.BufferBlockSize;
        }
        if (Config_.EnableFrameCodec) {
            if (Config_.BufferBlockSize <= detail::kFrameHeaderSize) {
                return ReactorError::InvalidArgument;
            }
            const u32 maxFit = static_cast<u32>(
                Config_.BufferBlockSize - detail::kFrameHeaderSize);
            if (Config_.MaxFramePayload == 0 ||
                Config_.MaxFramePayload > maxFit) {
                Config_.MaxFramePayload = maxFit;
            }
        } else if (Config_.MaxFramePayload == 0) {
            Config_.MaxFramePayload = detail::kDefaultMaxPayload;
        }
        Address bind = Config_.BindAddress;
        if (!bind.Valid()) {
            bind = Address::AnyIpv4(Config_.Port);
        } else if (Config_.Port != 0) {
            if (!bind.SetPort(Config_.Port)) {
                return ReactorError::InvalidArgument;
            }
        }
        if (!bind.Valid()) {
            return ReactorError::InvalidArgument;
        }
        Config_.BindAddress = bind;
        Config_.Port = bind.Port();
        Config_.Workers = workers_;
        return ReactorError::None;
    }

    void WorkerMain(detail::WorkerStorage<Handler, Backend>* storages,
                    u32 id) noexcept {
        using Storage = detail::WorkerStorage<Handler, Backend>;
        Storage* storage = storages + id;
        auto* worker = ::new (ftl::Place, storage->Raw)
            detail::HighloadWorker<Handler, Backend>(
                &StopRequested_, &StartCoord_, &Config_, id, &storage->Wake,
                &storage->Counters);
        const ReactorError error = worker->Initialize();
        if (error != ReactorError::None) {
            StartCoord_.Fail(error);
            worker->~HighloadWorker();
            return;
        }
        worker->Run();
        worker->~HighloadWorker();
    }

    void CleanupFailedStart(detail::WorkerStorage<Handler, Backend>* storages,
                            usize count) noexcept {
        StopRequested_.Store(1, ftl::MemoryOrder::Release);
        for (usize i = 0; i < count; ++i) {
            (void)storages[i].Wake.Wake();
        }
        for (usize i = 0; i < count; ++i) {
            if (storages[i].Thread.joinable()) {
                storages[i].Thread.join();
            }
        }
        for (usize i = 0; i < count; ++i) {
            storages[i].~WorkerStorage();
        }
        ftl::mt::dealloc(StorageRaw_);
        StorageRaw_ = nullptr;
        Running_.Store(0, ftl::MemoryOrder::Release);
    }

    static ServerStats Aggregate(
        const detail::WorkerStorage<Handler, Backend>* storages,
        usize count) noexcept {
        ServerStats total{};
        for (usize i = 0; i < count; ++i) {
            const WorkerStats stats = storages[i].Counters.Snapshot();
            total.Accepted += stats.Accepted;
            total.Closed += stats.Closed;
            total.Requests += stats.Requests;
            total.BytesRead += stats.BytesRead;
            total.BytesWritten += stats.BytesWritten;
            total.Dropped += stats.Dropped;
            total.Timeouts += stats.Timeouts;
            total.BackpressureHits += stats.BackpressureHits;
            total.PoolExhausted += stats.PoolExhausted;
            total.Active += stats.Active;
        }
        return total;
    }

    ServerConfig BaseConfig_{};

public:
    // Fluent settings bound to BaseConfig_; changes apply on the next Start().
    ServerSettings set;

private:
    ServerConfig Config_{};
    void* StorageRaw_ = nullptr;
    u32 workers_ = 1;
    u16 BoundPort_ = 0;
    const char* ActiveBackendName_ = "unknown";
    bool BackendUsingFallback_ = false;
    ftl::Atomic<u32> Running_{0};
    ftl::Atomic<u32> StopRequested_{0};
    detail::StartCoordinator StartCoord_{};
    ftl::mt::Mutex LifecycleLock_{};
    ServerStats LastStats_{};
};

template <typename Backend, typename Handler>
using ReactorServer = HighloadServer<Handler, Backend>;

template <typename Handler, typename BackendSpec = BestReactorBackend>
using Server = HighloadServer<Handler, BackendSpec>;

template <typename Handler>
inline HighloadServer<Handler> makeServer() noexcept {
    return HighloadServer<Handler>();
}

} // namespace ftl::net

#include "network_sockets_impl.hpp"
