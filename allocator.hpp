#pragma once

#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define FTL_ALLOC_ASAN_ACTIVE 1
#  endif
#elif defined(__SANITIZE_ADDRESS__)
#  define FTL_ALLOC_ASAN_ACTIVE 1
#endif

#if defined(FTL_ALLOC_ASAN_ACTIVE)
extern "C" void __asan_poison_memory_region(const void volatile* addr, unsigned long size);
extern "C" void __asan_unpoison_memory_region(const void volatile* addr, unsigned long size);
#  define FTL_ALLOC_POISON(addr, size) do { if ((addr) && (size) > 0) __asan_poison_memory_region((addr), (unsigned long)(size)); } while (0)
#  define FTL_ALLOC_UNPOISON(addr, size) do { if ((addr) && (size) > 0) __asan_unpoison_memory_region((addr), (unsigned long)(size)); } while (0)
#else
#  define FTL_ALLOC_POISON(addr, size) ((void)0)
#  define FTL_ALLOC_UNPOISON(addr, size) ((void)0)
#endif

// FTL allocator: size-class slabs for small blocks, reserved arena for slab
// storage, direct OS mappings for large blocks. Single-threaded by design:
// no locks, no atomics, no hidden thread-local state.
//
// Fast paths are inline. Slow paths (new arena, new segment, large mapping,
// debug checks) live in allocator.cpp.
//
// Error model: no exceptions. On OOM alloc/realloc return nullptr and the
// error hook runs. Debug-only corruption is reported through the same hook;
// the default hook aborts for fatal corruption and returns for OOM.
//
// Threading: one Heap instance is single-threaded. The global default heap is
// shared state; concurrent calls are a data race. Use one Heap per thread once
// the synchronization layer exists. A pointer must be freed by the Heap that
// allocated it; cross-Heap dealloc is invalid and is not detected in release.
//
// The global default heap is intentionally immortal: its destructor does not
// release arenas, so dealloc from later static destructors stays valid. The OS
// reclaims the mappings at process exit. Use a local Heap for deterministic
// release.
//
// Debug large-block double-free detection is best-effort: it remembers the
// recent 256 freed/moved addresses. An older pointer whose mapping is gone can
// still fault instead of reaching the error hook.
//
// Build: FTL_ALLOC_DEBUG changes the Heap layout. Every translation unit that
// includes this header and allocator.cpp must use the same value.
//
// Freestanding kernels: define FTL_ALLOC_FREESTANDING, install PlatformHooks,
// and use a Heap instance. The global helpers are omitted so no static
// constructor/destructor or CRT is referenced.
//
// Large blocks are cached after dealloc by default (64 MiB / 64 entries on
// 64-bit). Cached mappings keep user bytes; clear secrets before dealloc or
// set HeapConfig::LargeCache to false. owns/usable_size require a live pointer
// allocated by the same Heap.
//
// realloc(pointer, oldSize, newSize) trusts oldSize only as a copy length:
// it is clamped to the block capacity. Pass 0 when the old size is unknown.
// realloc(pointer, 0) frees and returns nullptr.

#include "types.hpp"
#include "bit.hpp"
#include "memory.hpp"

// Build-wide switch. Do not derive it from NDEBUG: the debug allocator has a
// different Heap layout, and mixed TUs are caught by a link-time symbol name below.
#ifndef FTL_ALLOC_DEBUG
#if defined(FTL_DEBUG) || defined(_DEBUG)
#define FTL_ALLOC_DEBUG 1
#else
#define FTL_ALLOC_DEBUG 0
#endif
#endif

namespace ftl {

// Default alignment for byte allocations.
inline constexpr Size kAllocAlignment = 16;

// Requests above this threshold are mapped directly from the OS.
inline constexpr Size kAllocMaxSmall = 8192;

// Slab segment size is chosen at runtime as max(64 KiB, page size).
inline constexpr Size kAllocMinSegmentSize = 64 * 1024;

enum class AllocErrorCode : Uint32 {
    None = 0,
    OutOfMemory = 1,
    BadArgument = 2,
    InvalidPointer = 3,
    DoubleFree = 4,
    BufferOverflow = 5,
    CorruptMetadata = 6,
    Leak = 7,
};

struct AllocErrorInfo {
    AllocErrorCode Code;
    const void* Pointer;
    Size Requested;
    Size Actual;
    const char* Message;
};

// The info object and message are valid only for the duration of the call.
using AllocErrorHook = void (*)(const AllocErrorInfo&);

// Global hook. Install it before allocations start; not synchronized.
void set_alloc_error_hook(AllocErrorHook hook) noexcept;

// Optional native platform backend. Install before the first allocation.
// Reserve must return page-aligned memory for at least Bytes bytes.
// Release receives the exact pointer and size that Reserve returned.
// Reserve and Release are required together; Commit/Decommit are optional.
struct PlatformHooks {
    void* (*Reserve)(Size bytes);
    bool (*Commit)(void* pointer, Size bytes);
    void (*Decommit)(void* pointer, Size bytes);
    void (*Release)(void* pointer, Size bytes);
    Size (*PageSize)();
    void (*WriteError)(const char* text, Size length);
};

void set_platform_hooks(const PlatformHooks* hooks) noexcept;

struct HeapConfig {
    // 0 selects the default: 4 GiB on 64-bit, 256 MiB on 32-bit.
    Size ArenaBytes = 0;
    // 0 selects the default growth reserve for large blocks.
    Size LargeSlackBytes = 0;
    // Cached free mappings keep large alloc/free cycles out of the OS.
    // 0 selects the default: 64 MiB on 64-bit, 16 MiB on 32-bit.
    Size LargeCacheBytes = 0;
    bool LargeCache = true;
};

// Counters are maintained in debug builds. A release build returns zeros.
struct AllocStats {
    Size LiveBlocks;
    Size LiveBytes;
    Size PeakLiveBytes;
    Size TotalAllocCalls;
    Size TotalFreeCalls;
    Size SmallSegments;
    Size Arenas;
    Size LargeBlocks;
    Size LargeReservedBytes;
};

namespace detail {

inline constexpr Uint32 kLargeClass = 0xFFFFFFFFu;
inline constexpr Size kClassStep = 16;
inline constexpr Size kClassTableCount = kAllocMaxSmall / kClassStep + 1;
inline constexpr Size kSegmentHeaderSize = 64;
inline constexpr Size kDebugHeaderSize = 64;
inline constexpr Size kDebugTail = 16;

inline constexpr Size kClassSizes[] = {
    16,   32,   48,   64,   80,   96,   112,  128,
    144,  160,  176,  192,  208,  224,  240,  256,
    288,  320,  352,  384,  416,  448,  480,  512,
    576,  640,  704,  768,  832,  896,  960,  1024,
    1152, 1280, 1408, 1536, 1664, 1792, 1920, 2048,
    2304, 2560, 2816, 3072, 3328, 3584, 3840, 4096,
    4608, 5120, 5632, 6144, 6656, 7168, 7680, 8192,
};

inline constexpr Size kNumClasses =
    sizeof(kClassSizes) / sizeof(kClassSizes[0]);

static_assert(kClassSizes[kNumClasses - 1] == kAllocMaxSmall,
              "last size class must cover kAllocMaxSmall");

struct ClassMap {
    Uint8 Values[kClassTableCount];
};

constexpr ClassMap BuildClassMap() {
    ClassMap map{};
    for (Size i = 0; i < kClassTableCount; ++i) {
        const Size bytes = i * kClassStep;
        Size selected = kNumClasses;
        for (Size j = 0; j < kNumClasses; ++j) {
            if (kClassSizes[j] >= bytes) {
                selected = j;
                break;
            }
        }
        map.Values[i] = static_cast<Uint8>(selected);
    }
    return map;
}

inline constexpr ClassMap kSizeClassMap = BuildClassMap();

inline Uint32 ClassForSize(Size size) noexcept {
    if (size > kAllocMaxSmall) {
        return kLargeClass;
    }
    const Size index = (size + (kClassStep - 1)) / kClassStep;
    const Uint32 cls = kSizeClassMap.Values[index];
    return cls >= kNumClasses ? kLargeClass : cls;
}

inline Uint32 ClassForAlignedSize(Size size, Size alignment) noexcept {
    if (size > kAllocMaxSmall || (alignment != 32 && alignment != 64)) {
        return kLargeClass;
    }
    const Size alignmentMask = alignment - 1;
    for (Size j = 0; j < kNumClasses; ++j) {
        if (kClassSizes[j] >= size &&
            (kClassSizes[j] & alignmentMask) == 0) {
            return static_cast<Uint32>(j);
        }
    }
    return kLargeClass;
}

inline bool DebugNeed(Size size, Size* out) noexcept {
    if (size > SizeMax - kDebugHeaderSize - kDebugTail) {
        return false;
    }
    *out = size + kDebugHeaderSize + kDebugTail;
    return true;
}

struct alignas(16) Segment {
    Uint32 Magic;
    Uint32 ClassIndex;
    Uint32 BlockSize;
    Uint32 Capacity;
    Segment* Next;
    Uint64 Pad[5];
};

static_assert(sizeof(Segment) <= 64, "segment header exceeds reserved space");

struct alignas(16) Arena {
    Byte* Base;
    Size Reserved;
    Size Used;
    Size Committed;
    void* RawBase;
    Size RawSize;
    Arena* Next;
};

static_assert(sizeof(Arena) <= 64, "arena header exceeds metadata space");

struct alignas(16) ClassState {
    void* FreeHead;
    Byte* Bump;
    Byte* BumpEnd;
    Segment* Current;
};

struct alignas(16) DebugHeader {
    Uint32 Magic;
    Uint32 ClassIndex;
    Size Requested;
    Size BlockSize;
    void* FreeNext;
    DebugHeader* LeakPrev;
    DebugHeader* LeakNext;
    Uint64 Guard;
    Uint64 Pad;
};

static_assert(sizeof(DebugHeader) <= 64, "debug header exceeds reserved space");

struct alignas(16) LargeHeader {
    UintPtr Base;
    Size Reserved;
    Size Live;
    Size Committed;
    Size CommitStart;
    Size Requested;
    Size Alignment;
    Uint32 Magic;
    Uint32 Flags;
    LargeHeader* Prev;
    LargeHeader* Next;
#if FTL_ALLOC_DEBUG
    Uint64 Guard;
#endif
};

static_assert(sizeof(LargeHeader) % 16 == 0,
              "large header must preserve alignment");

struct alignas(64) State {
    ClassState Classes[kNumClasses];
    UintPtr SmallBase;
    Size SmallExtent;
    Size SegmentSize;
    Size SegmentMask;
    Size PageSize;
    Arena* Arenas;
    Arena* FirstArena;
    Segment* Segments;
    LargeHeader* LiveLarge;
    LargeHeader* CachedLarge;
    Size CachedLargeBytes;
    Size CachedLargeCount;
    Size ArenaBytes;
    Size LargeSlack;
    Size LargeCacheLimit;
    bool LargeCacheDisabled;
#if FTL_ALLOC_DEBUG
    DebugHeader* LiveSmall;
    const void* RecentFreedLarge[256];
    Uint32 RecentFreedLargeNext;
    AllocStats Stats;
#endif
    bool Immortal;
    bool PlatformReady;
};

struct GlobalInit {
    constexpr GlobalInit() noexcept = default;
};

struct NoDestructInit {
    constexpr NoDestructInit() noexcept = default;
};

} // namespace detail

class Heap {
public:
    Heap() noexcept;
    constexpr explicit Heap(detail::GlobalInit) noexcept : State_{} {
        State_.Immortal = true;
    }
    constexpr explicit Heap(detail::NoDestructInit) noexcept : State_{} {}
    explicit Heap(const HeapConfig& config) noexcept;
    ~Heap() noexcept;

    Heap(const Heap&) = delete;
    Heap& operator=(const Heap&) = delete;
    Heap(Heap&&) = delete;
    Heap& operator=(Heap&&) = delete;

    [[nodiscard]] void* alloc(Size size) noexcept {
#if FTL_ALLOC_DEBUG
        return AllocDebug(size, kAllocAlignment);
#else
        const Uint32 cls = detail::ClassForSize(size);
        if (cls == detail::kLargeClass) {
            return AllocLarge(size, kAllocAlignment);
        }
        return AllocSmall(cls);
#endif
    }

    [[nodiscard]] void* alloc(Size size, Size alignment) noexcept {
#if FTL_ALLOC_DEBUG
        return AllocDebug(size, alignment);
#else
        if (alignment == 0 || !bits::IsPowerOfTwo(alignment)) {
            return AllocLarge(size, alignment);
        }
        if (alignment <= kAllocAlignment) {
            return alloc(size);
        }
        const Uint32 cls = detail::ClassForAlignedSize(size, alignment);
        if (cls != detail::kLargeClass) {
            return AllocSmall(cls);
        }
        return AllocLarge(size, alignment);
#endif
    }

    [[nodiscard]] void* alloc_zeroed(Size size) noexcept {
        void* pointer = alloc(size);
        if (pointer != nullptr) {
            mem::Zero(pointer, size);
        }
        return pointer;
    }

    [[nodiscard]] void* alloc_zeroed(Size size, Size alignment) noexcept {
        void* pointer = alloc(size, alignment);
        if (pointer != nullptr) {
            mem::Zero(pointer, size);
        }
        return pointer;
    }

    [[nodiscard]] void* realloc(void* pointer, Size newSize) noexcept {
#if FTL_ALLOC_DEBUG
        return ReallocDebug(pointer, 0, newSize);
#else
        if (pointer == nullptr) {
            return alloc(newSize);
        }
        if (newSize == 0) {
            dealloc(pointer);
            return nullptr;
        }
        const UintPtr address = reinterpret_cast<UintPtr>(pointer);
        if (address - State_.SmallBase < State_.SmallExtent) {
            const detail::Segment* segment = reinterpret_cast<const detail::Segment*>(
                address & ~State_.SegmentMask);
            if (newSize <= static_cast<Size>(segment->BlockSize)) {
                return pointer;
            }
        }
        return ReallocSlow(pointer, 0, newSize);
#endif
    }

    [[nodiscard]] void* realloc(void* pointer, Size oldSize,
                                Size newSize) noexcept {
#if FTL_ALLOC_DEBUG
        return ReallocDebug(pointer, oldSize, newSize);
#else
        if (pointer == nullptr) {
            return alloc(newSize);
        }
        if (newSize == 0) {
            dealloc(pointer);
            return nullptr;
        }
        const UintPtr address = reinterpret_cast<UintPtr>(pointer);
        if (address - State_.SmallBase < State_.SmallExtent) {
            const detail::Segment* segment = reinterpret_cast<const detail::Segment*>(
                address & ~State_.SegmentMask);
            if (newSize <= static_cast<Size>(segment->BlockSize)) {
                return pointer;
            }
        }
        return ReallocSlow(pointer, oldSize, newSize);
#endif
    }

    [[nodiscard]] void* realloc_in_place(void* pointer, Size newSize) noexcept {
#if FTL_ALLOC_DEBUG
        return ReallocInPlaceDebug(pointer, newSize);
#else
        if (pointer == nullptr) {
            return newSize != 0 ? alloc(newSize) : nullptr;
        }
        if (newSize == 0) {
            dealloc(pointer);
            return nullptr;
        }
        const UintPtr address = reinterpret_cast<UintPtr>(pointer);
        if (address - State_.SmallBase < State_.SmallExtent) {
            const detail::Segment* segment = reinterpret_cast<const detail::Segment*>(
                address & ~State_.SegmentMask);
            if (newSize <= static_cast<Size>(segment->BlockSize)) {
                return pointer;
            }
        }
        return ReallocInPlaceSlow(pointer, newSize);
#endif
    }

    void dealloc(void* pointer) noexcept {
#if FTL_ALLOC_DEBUG
        DeallocDebug(pointer);
#else
        if (pointer == nullptr) {
            return;
        }
        const UintPtr address = reinterpret_cast<UintPtr>(pointer);
        if (address - State_.SmallBase < State_.SmallExtent) {
            FreeSmall(pointer);
            return;
        }
        if (IsSmallSlow(pointer)) {
            FreeSmall(pointer);
            return;
        }
        DeallocLarge(pointer);
#endif
    }

    [[nodiscard]] Size usable_size(const void* pointer) const noexcept {
#if FTL_ALLOC_DEBUG
        return UsableSizeDebug(pointer);
#else
        if (pointer == nullptr) {
            return 0;
        }
        const UintPtr address = reinterpret_cast<UintPtr>(pointer);
        if (address - State_.SmallBase < State_.SmallExtent) {
            const detail::Segment* segment = reinterpret_cast<const detail::Segment*>(
                address & ~State_.SegmentMask);
            return static_cast<Size>(segment->BlockSize);
        }
        if (IsSmallSlow(pointer)) {
            const detail::Segment* segment = reinterpret_cast<const detail::Segment*>(
                address & ~State_.SegmentMask);
            return static_cast<Size>(segment->BlockSize);
        }
        return LargeUsableSize(pointer);
#endif
    }

    [[nodiscard]] bool owns(const void* pointer) const noexcept {
        if (pointer == nullptr) {
            return false;
        }
        if (IsSmallSlow(pointer)) {
            return true;
        }
        return LargeOwns(pointer);
    }

    [[nodiscard]] AllocStats stats() const noexcept {
#if FTL_ALLOC_DEBUG
        return State_.Stats;
#else
        return AllocStats{};
#endif
    }

    // Full metadata/free-list/live-list walk. Debug only; release returns true.
    [[nodiscard]] bool validate() const noexcept {
#if FTL_ALLOC_DEBUG
        return ValidateDebug();
#else
        return true;
#endif
    }

    // Reports live blocks through the error hook. Debug only; release no-op.
    void report_leaks() const noexcept {
#if FTL_ALLOC_DEBUG
        ReportLeaksDebug();
#endif
    }

private:
    void* AllocSmall(Uint32 cls) noexcept {
        detail::ClassState& state = State_.Classes[cls];
        void* block = state.FreeHead;
        if (block != nullptr) {
            state.FreeHead = *static_cast<void**>(block);
            return block;
        }
        return Refill(cls);
    }

    void FreeSmall(void* pointer) noexcept {
        const UintPtr address = reinterpret_cast<UintPtr>(pointer);
        detail::Segment* segment = reinterpret_cast<detail::Segment*>(
            address & ~State_.SegmentMask);
        const Uint32 cls = segment->ClassIndex;
        void* head = State_.Classes[cls].FreeHead;
        *static_cast<void**>(pointer) = head;
        State_.Classes[cls].FreeHead = pointer;
    }

    void EnsurePlatform() noexcept;
    void* Refill(Uint32 cls) noexcept;
    detail::Segment* CarveSegment(Uint32 cls) noexcept;
    bool AddArena() noexcept;
    void* AllocLarge(Size size, Size alignment) noexcept;
    void DeallocLarge(void* pointer) noexcept;
    void* ReallocSlow(void* pointer, Size oldSize, Size newSize) noexcept;
    void* ReallocInPlaceSlow(void* pointer, Size newSize) noexcept;
    [[nodiscard]] bool IsSmallSlow(const void* pointer) const noexcept;
    [[nodiscard]] Size LargeUsableSize(const void* pointer) const noexcept;
    [[nodiscard]] bool LargeOwns(const void* pointer) const noexcept;
    void ReleaseAll() noexcept;

#if FTL_ALLOC_DEBUG
    void* AllocDebug(Size size, Size alignment) noexcept;
    void* PrepareDebug(void* block, Uint32 cls, Size requested) noexcept;
    void DeallocDebug(void* pointer) noexcept;
    void* ReallocDebug(void* pointer, Size oldSize, Size newSize) noexcept;
    void* ReallocInPlaceDebug(void* pointer, Size newSize) noexcept;
    [[nodiscard]] Size UsableSizeDebug(const void* pointer) const noexcept;
    [[nodiscard]] bool ValidateDebug() const noexcept;
    void ReportLeaksDebug() const noexcept;
#endif

    detail::State State_;
};

#if !defined(FTL_ALLOC_FREESTANDING)
namespace detail {
union DefaultHeapBox {
    Heap HeapValue;
    constexpr DefaultHeapBox() noexcept
        : HeapValue(NoDestructInit{}) {}
    ~DefaultHeapBox() noexcept {}
};

// Namespace names differ by FTL_ALLOC_DEBUG so mixing debug and release
// allocator objects fails at link time instead of corrupting the heap.
#if FTL_ALLOC_DEBUG
namespace alloc_abi_debug {
#else
namespace alloc_abi_release {
#endif
extern DefaultHeapBox gDefaultHeapBox;
}

inline Heap& DefaultHeap() noexcept {
#if FTL_ALLOC_DEBUG
    return alloc_abi_debug::gDefaultHeapBox.HeapValue;
#else
    return alloc_abi_release::gDefaultHeapBox.HeapValue;
#endif
}
}

[[nodiscard]] inline void* alloc(Size size) noexcept {
    return detail::DefaultHeap().alloc(size);
}

[[nodiscard]] inline void* alloc(Size size, Size alignment) noexcept {
    return detail::DefaultHeap().alloc(size, alignment);
}

[[nodiscard]] inline void* alloc_zeroed(Size size) noexcept {
    return detail::DefaultHeap().alloc_zeroed(size);
}

[[nodiscard]] inline void* alloc_zeroed(Size size, Size alignment) noexcept {
    return detail::DefaultHeap().alloc_zeroed(size, alignment);
}

[[nodiscard]] inline void* realloc(void* pointer, Size newSize) noexcept {
    return detail::DefaultHeap().realloc(pointer, newSize);
}

[[nodiscard]] inline void* realloc(void* pointer, Size oldSize,
                                  Size newSize) noexcept {
    return detail::DefaultHeap().realloc(pointer, oldSize, newSize);
}

[[nodiscard]] inline void* realloc_in_place(void* pointer,
                                            Size newSize) noexcept {
    return detail::DefaultHeap().realloc_in_place(pointer, newSize);
}

inline void dealloc(void* pointer) noexcept {
    detail::DefaultHeap().dealloc(pointer);
}

[[nodiscard]] inline Size usable_size(const void* pointer) noexcept {
    return detail::DefaultHeap().usable_size(pointer);
}

[[nodiscard]] inline bool owns(const void* pointer) noexcept {
    return detail::DefaultHeap().owns(pointer);
}

[[nodiscard]] inline AllocStats alloc_stats() noexcept {
    return detail::DefaultHeap().stats();
}

[[nodiscard]] inline bool alloc_validate() noexcept {
    return detail::DefaultHeap().validate();
}

inline void alloc_report_leaks() noexcept {
    detail::DefaultHeap().report_leaks();
}
#endif // !FTL_ALLOC_FREESTANDING

} // namespace ftl
