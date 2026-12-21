#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE 1
#endif

#include "mt.hpp"

#if defined(FTL_ALLOC_FREESTANDING)
#define FTL_MT_PLATFORM_NONE 1
#elif defined(_WIN32)
#define FTL_MT_PLATFORM_WINDOWS 1
#elif defined(__linux__)
#define FTL_MT_PLATFORM_LINUX 1
#elif defined(__unix__) || defined(__APPLE__)
#define FTL_MT_PLATFORM_POSIX 1
#else
#define FTL_MT_PLATFORM_NONE 1
#endif

#if defined(FTL_MT_PLATFORM_WINDOWS)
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
#elif defined(FTL_MT_PLATFORM_LINUX) || defined(FTL_MT_PLATFORM_POSIX)
#include "sys.hpp"
#include <pthread.h>
#include <unistd.h>
#if FTL_SYS_TSAN
#include <sys/mman.h>
#endif
#endif

#if defined(FTL_MT_PLATFORM_LINUX) && FTL_SYS_RAW_LINUX && \
    !defined(FTL_ALLOC_FREESTANDING)
#define FTL_MT_HAVE_MREMAP 1
#endif

// Platform hooks and error reporting live in allocator.cpp; mt.cpp uses the
// same backend so MT and single-thread allocations share OS/heap policies.
namespace ftl {
namespace detail {
void* PlatformReserve(Size bytes) noexcept;
bool PlatformCommit(void* pointer, Size bytes) noexcept;
void PlatformRelease(void* pointer, Size bytes) noexcept;
Size PlatformPageSize() noexcept;
bool PlatformNeedsCommit() noexcept;
bool PlatformUsesHooks() noexcept;
void ReportError(AllocErrorCode code, const void* pointer, Size requested,
                 Size actual, const char* message) noexcept;
} // namespace detail
} // namespace ftl

namespace ftl {
namespace mt {

// ---------------------------------------------------------------------------
// OS wait/wake primitive
// ---------------------------------------------------------------------------
void WaitAddress(const Atomic<Uint32>* address, Uint32 expected) noexcept {
#if defined(FTL_MT_PLATFORM_LINUX)
    Uint32* word = const_cast<Uint32*>(address->RawAddress());
    (void)ftl::sys::FutexRaw(word, ftl::sys::FutexWaitPrivate, expected,
                             nullptr, nullptr, 0);
#elif defined(FTL_MT_PLATFORM_POSIX)
    Uint32 spins = 0;
    while (address->load(MemoryOrder::Acquire) == expected) {
        detail::CpuRelax();
        if ((++spins & 255u) == 0) {
            ThisThread::yield();
            if ((spins & 4095u) == 0) {
                ThisThread::sleep_for(1000000ull);
            }
        }
    }
#elif defined(FTL_MT_PLATFORM_WINDOWS)
    Uint32 compare = expected;
    WaitOnAddress(const_cast<Uint32*>(address->RawAddress()), &compare,
                  sizeof(compare), INFINITE);
#else
    Uint32 spins = 0;
    while (address->load(MemoryOrder::Acquire) == expected) {
        detail::CpuRelax();
        if ((++spins & 255u) == 0) {
            ThisThread::yield();
            if ((spins & 4095u) == 0) {
                ThisThread::sleep_for(1000000ull);
            }
        }
    }
#endif
}

void WakeAddress(Atomic<Uint32>* address, Uint32 count) noexcept {
#if defined(FTL_MT_PLATFORM_LINUX)
    if (count == 0) {
        return;
    }
    const Uint32 wakeCount =
        count > 0x7FFFFFFFu ? 0x7FFFFFFFu : count;
    Uint32* word = address->RawAddress();
    (void)ftl::sys::FutexRaw(word, ftl::sys::FutexWakePrivate, wakeCount,
                             nullptr, nullptr, 0);
#elif defined(FTL_MT_PLATFORM_WINDOWS)
    if (count == 0) {
        return;
    }
    if (count == 1) {
        WakeByAddressSingle(address->RawAddress());
    } else {
        WakeByAddressAll(address->RawAddress());
    }
#else
    (void)address;
    (void)count;
#endif
}

// ---------------------------------------------------------------------------
// ThisThread
// ---------------------------------------------------------------------------
void ThisThread::yield() noexcept {
#if defined(FTL_MT_PLATFORM_WINDOWS)
    SwitchToThread();
#elif defined(FTL_MT_PLATFORM_LINUX) || defined(FTL_MT_PLATFORM_POSIX)
    ftl::sys::YieldThread();
#else
    detail::CpuRelax();
#endif
}

void ThisThread::sleep_for(Uint64 nanoseconds) noexcept {
#if defined(FTL_MT_PLATFORM_WINDOWS)
    Uint64 milliseconds = (nanoseconds + 999999ull) / 1000000ull;
    if (milliseconds > 0xFFFFFFFFull) {
        milliseconds = 0xFFFFFFFFull;
    }
    Sleep(static_cast<DWORD>(milliseconds));
#elif defined(FTL_MT_PLATFORM_LINUX) || defined(FTL_MT_PLATFORM_POSIX)
    ftl::sys::SleepNs(static_cast<Int64>(nanoseconds));
#else
    (void)nanoseconds;
#endif
}

Uint32 ThisThread::hardware_concurrency() noexcept {
#if defined(FTL_MT_PLATFORM_WINDOWS)
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    return info.dwNumberOfProcessors != 0 ? info.dwNumberOfProcessors : 1u;
#elif defined(FTL_MT_PLATFORM_LINUX) || defined(FTL_MT_PLATFORM_POSIX)
    const long count = sysconf(_SC_NPROCESSORS_ONLN);
    return count > 0 ? static_cast<Uint32>(count) : 1u;
#else
    return 1u;
#endif
}

// ---------------------------------------------------------------------------
// Mutex / SharedMutex / ConditionVariable / Semaphore slow paths
// ---------------------------------------------------------------------------
void Mutex::LockSlow() noexcept {
    for (;;) {
        if (State_.exchange(2, MemoryOrder::Acquire) == 0) {
            return;
        }
        WaitAddress(&State_, 2);
    }
}

void SharedMutex::LockSlow() noexcept {
    for (;;) {
        Uint32 state = State_.load(MemoryOrder::Relaxed);
        if ((state & (kWriter | kReadersMask)) == 0) {
            const Uint32 next = kWriter | (state & kWaiters);
            if (State_.compare_exchange_weak(state, next, MemoryOrder::Acquire,
                                             MemoryOrder::Relaxed)) {
                return;
            }
            continue;
        }
        if ((state & kWaiters) == 0) {
            if (State_.compare_exchange_weak(state, state | kWaiters,
                                             MemoryOrder::Relaxed,
                                             MemoryOrder::Relaxed)) {
                state |= kWaiters;
            } else {
                continue;
            }
        }
        state = State_.load(MemoryOrder::Relaxed);
        if ((state & (kWriter | kReadersMask)) == 0 ||
            (state & kWaiters) == 0) {
            continue;
        }
        WaitAddress(&State_, state);
    }
}

void SharedMutex::LockSharedSlow() noexcept {
    for (;;) {
        Uint32 state = State_.load(MemoryOrder::Relaxed);
        if ((state & (kWriter | kWaiters)) == 0) {
            if ((state & kReadersMask) == kReadersMask) {
                detail::CpuRelax();
                continue;
            }
            if (State_.compare_exchange_weak(state, state + 1, MemoryOrder::Acquire,
                                            MemoryOrder::Relaxed)) {
                return;
            }
            continue;
        }
        if ((state & kWriter) != 0 && (state & kWaiters) == 0) {
            if (!State_.compare_exchange_weak(state, state | kWaiters,
                                              MemoryOrder::Relaxed,
                                              MemoryOrder::Relaxed)) {
                continue;
            }
            state |= kWaiters;
        }
        state = State_.load(MemoryOrder::Relaxed);
        if ((state & (kWriter | kWaiters)) == 0 ||
            (state & kWaiters) == 0) {
            continue;
        }
        WaitAddress(&State_, state);
    }
}

void ConditionVariable::wait(Mutex& mutex) noexcept {
    const Uint32 sequence = Sequence_.load(MemoryOrder::Relaxed);
    Waiters_.fetch_add(1, MemoryOrder::Relaxed);
    mutex.unlock();
    while (Sequence_.load(MemoryOrder::Acquire) == sequence) {
        WaitAddress(&Sequence_, sequence);
    }
    Waiters_.fetch_sub(1, MemoryOrder::Relaxed);
    mutex.lock();
}

void Semaphore::AcquireSlow() noexcept {
    // Spin briefly before sleeping so short releases need neither waiter
    // registration nor a futex wake syscall on the release side.
    Uint32 delay = 64;
    for (Uint32 round = 0; round < 6; ++round) {
        Uint32 count = Count_.load(MemoryOrder::SeqCst);
        if (count != 0 &&
            Count_.compare_exchange_weak(count, count - 1, MemoryOrder::SeqCst,
                                         MemoryOrder::SeqCst)) {
            return;
        }
        if (round == 5) {
            break;
        }
        for (Uint32 i = 0; i < delay; ++i) {
            detail::CpuRelax();
        }
        delay <<= 1;
    }
    Waiters_.fetch_add(1, MemoryOrder::SeqCst);
    for (;;) {
        Uint32 count = Count_.load(MemoryOrder::SeqCst);
        if (count != 0 &&
            Count_.compare_exchange_weak(count, count - 1, MemoryOrder::SeqCst,
                                         MemoryOrder::SeqCst)) {
            Waiters_.fetch_sub(1, MemoryOrder::SeqCst);
            return;
        }
        if (count == 0) {
            WaitAddress(&Count_, 0);
        }
    }
}

// ---------------------------------------------------------------------------
// MT allocator
// ---------------------------------------------------------------------------
namespace detail {

#if FTL_ALLOC_DEBUG

namespace {
Mutex gMtDebugMutex;
Heap gMtDebugHeap(ftl::detail::GlobalInit{});
}

void* MtDebugAlloc(Size size, Size alignment) noexcept {
    LockGuard<Mutex> guard(gMtDebugMutex);
    return gMtDebugHeap.alloc(size, alignment);
}

void MtDebugDealloc(void* pointer) noexcept {
    LockGuard<Mutex> guard(gMtDebugMutex);
    gMtDebugHeap.dealloc(pointer);
}

void* MtDebugRealloc(void* pointer, Size old_size, Size new_size) noexcept {
    LockGuard<Mutex> guard(gMtDebugMutex);
    return gMtDebugHeap.realloc(pointer, old_size, new_size);
}

void* MtDebugReallocInPlace(void* pointer, Size new_size) noexcept {
    LockGuard<Mutex> guard(gMtDebugMutex);
    return gMtDebugHeap.realloc_in_place(pointer, new_size);
}

Size MtDebugUsableSize(const void* pointer) noexcept {
    LockGuard<Mutex> guard(gMtDebugMutex);
    return gMtDebugHeap.usable_size(pointer);
}

bool MtDebugOwns(const void* pointer) noexcept {
    LockGuard<Mutex> guard(gMtDebugMutex);
    return gMtDebugHeap.owns(pointer);
}

bool MtDebugValidate() noexcept {
    LockGuard<Mutex> guard(gMtDebugMutex);
    return gMtDebugHeap.validate();
}

void MtDebugReportLeaks() noexcept {
    LockGuard<Mutex> guard(gMtDebugMutex);
    gMtDebugHeap.report_leaks();
}

#else

// The 128-byte header places large user data at a different page offset than
// the 64-byte small-segment header, avoiding 4K-aliasing stalls in relocation
// loops that copy between small and large blocks.
struct alignas(64) MtLargeHeader {
    UintPtr Base;
    Size Reserved;
    Size Live;
    Size Committed;
    Size CommitStart;
    Size Requested;
    Size Alignment;
    Uint32 Magic;
    Uint32 Flags;
    MtLargeHeader* RegistryNext;
    Uint8 Padding[128 - (sizeof(UintPtr) + 6 * sizeof(Size) +
                         2 * sizeof(Uint32) + sizeof(MtLargeHeader*))];
};
static_assert(sizeof(MtLargeHeader) == 128,
              "MtLargeHeader must preserve the 128-byte large-block offset");

namespace {

constexpr Uint32 kLargeMagic = 0x4D544C47u;
constexpr Uint32 kLargeCachedMagic = 0x4D544C43u;

struct MtClassCentral {
    MtFreeNode* FreeHead;
    Byte* Bump;
    Byte* BumpEnd;
};

struct alignas(64) MtClassShard {
    Mutex Lock;
    MtClassCentral Central;
};

MtClassShard gMtShards[kMtNumClasses] = {};
Mutex gMtArenaMutex;
OnceFlag gMtPlatformOnce;
OnceFlag gMtArenaOnce;
Atomic<Size> gMtPageSize{0};
Atomic<Uint32> gMtArenaOk{0};
Atomic<Uint32> gMtNeedsCommit{0};
UintPtr gMtArenaBase = 0;
Size gMtArenaReserved = 0;
Size gMtArenaUsed = 0;

} // namespace

Atomic<UintPtr> gMtSmallBase{0};
Atomic<Size> gMtSmallExtent{0};
thread_local ThreadCache* gThreadCachePtr = nullptr;

namespace {
constexpr ThreadCache MakeRetiredThreadCache() noexcept {
    ThreadCache cache{};
    for (Size i = 0; i < kMtNumClasses; ++i) {
        cache.Classes[i].Count = kMtLocalMax;
    }
    return cache;
}
} // namespace

ThreadCache gMtRetiredCache = MakeRetiredThreadCache();

namespace {
struct ThreadCacheHolder {
    ThreadCache Cache;
    ~ThreadCacheHolder() noexcept {
        Cache.Flush();
        gThreadCachePtr = &gMtRetiredCache;
    }
};
} // namespace

ThreadCache* InitThreadCache() noexcept {
    if (gThreadCachePtr == &gMtRetiredCache) {
        return &gMtRetiredCache;
    }
    static thread_local ThreadCacheHolder holder;
    gThreadCachePtr = &holder.Cache;
    return &holder.Cache;
}

Size DefaultLargeSlack(Size total, Size page) noexcept {
    Size slack = total / 2;
    if (slack < page) {
        slack = page;
    }
    const Size maxSlack = Size{64} << 20;
    if (slack > maxSlack) {
        slack = maxSlack;
    }
    return slack;
}

void EnsurePlatform() noexcept {
    call_once(gMtPlatformOnce, []() noexcept {
        Size page = ftl::detail::PlatformPageSize();
        if (page == 0 || !bits::IsPowerOfTwo(page)) {
            page = 4096;
        }
        const Uint32 needsCommit =
            ftl::detail::PlatformNeedsCommit() ? 1u : 0u;
        // Readers use gMtPageSize as the initialization gate, so its release
        // store must be published after gMtNeedsCommit.
        gMtNeedsCommit.store(needsCommit, MemoryOrder::Release);
        gMtPageSize.store(page, MemoryOrder::Release);
    });
}

void EnsureArena() noexcept {
    EnsurePlatform();
    call_once(gMtArenaOnce, []() noexcept {
        const Size page = gMtPageSize.load(MemoryOrder::Acquire);
        const Size segment = kMtSegmentSize;
#if defined(__LP64__) || defined(_WIN64) || defined(__aarch64__)
        Size desired = Size{1} << 40; // 1 TiB virtual, lazily backed
#else
        Size desired = Size{256} << 20;
#endif
        const Size minimum = segment * 4;
        if (desired < minimum) {
            desired = minimum;
        }
        while (desired >= minimum) {
            if (desired > SizeMax - segment) {
                break;
            }
            const Size rawSize = bits::AlignUp(desired + segment, page);
            if (rawSize < desired + segment || (rawSize % page) != 0) {
                break;
            }
            void* raw = ftl::detail::PlatformReserve(rawSize);
            if (raw != nullptr) {
                const UintPtr rawAddress = reinterpret_cast<UintPtr>(raw);
                if (rawAddress > SizeMax - segment) {
                    ftl::detail::PlatformRelease(raw, rawSize);
                    desired >>= 1;
                    continue;
                }
                const UintPtr baseAddress =
                    bits::AlignUp(rawAddress, segment);
                if (baseAddress < rawAddress ||
                    baseAddress > rawAddress + rawSize ||
                    baseAddress > rawAddress + rawSize - desired) {
                    ftl::detail::PlatformRelease(raw, rawSize);
                    desired >>= 1;
                    continue;
                }
                gMtArenaBase = baseAddress;
                gMtArenaReserved = desired;
                gMtArenaUsed = 0;
                gMtSmallBase.store(baseAddress, MemoryOrder::Release);
                gMtSmallExtent.store(0, MemoryOrder::Relaxed);
                gMtArenaOk.store(1, MemoryOrder::Release);
                return;
            }
            desired >>= 1;
        }
        gMtArenaOk.store(0, MemoryOrder::Release);
    });
}

MtSegment* CarveSegment(Uint32 cls) noexcept {
    if (gMtArenaOk.load(MemoryOrder::Acquire) == 0) {
        return nullptr;
    }
    LockGuard<Mutex> guard(gMtArenaMutex);
    const Size segmentSize = kMtSegmentSize;
    if (gMtArenaUsed > gMtArenaReserved ||
        segmentSize > gMtArenaReserved - gMtArenaUsed) {
        return nullptr;
    }
    Byte* base = reinterpret_cast<Byte*>(gMtArenaBase + gMtArenaUsed);
    if (gMtNeedsCommit.load(MemoryOrder::Acquire) != 0 &&
        !ftl::detail::PlatformCommit(base, segmentSize)) {
        return nullptr;
    }
    MtSegment* segment = reinterpret_cast<MtSegment*>(base);
    const Size blockSize = ftl::detail::kClassSizes[cls];
    segment->Magic = kMtSegmentMagic;
    segment->ClassIndex = cls;
    segment->BlockSize = static_cast<Uint32>(blockSize);
    segment->Capacity = static_cast<Uint32>(
        (segmentSize - kMtSegmentHeaderSize) / blockSize);
    gMtArenaUsed += segmentSize;
    gMtSmallExtent.store(gMtArenaUsed, MemoryOrder::Release);
    return segment;
}

namespace {
constexpr Uint32 kMtLargeRegistryShards = 64;

struct alignas(64) MtLargeRegistryShard {
    SpinMutex Lock;
    MtLargeHeader* Head;
};
static_assert(sizeof(MtLargeRegistryShard) == 64,
              "large registry shard must stay cache-line aligned");
MtLargeRegistryShard gMtLargeRegistry[kMtLargeRegistryShards] = {};

inline Uint32 LargeRegistryShard(UintPtr address) noexcept {
    const UintPtr mixed = (address >> 6) ^ (address >> 18) ^ (address >> 30);
    return static_cast<Uint32>(mixed & (kMtLargeRegistryShards - 1));
}

void RegisterLargeHeader(MtLargeHeader* header) noexcept {
    const Uint32 shard =
        LargeRegistryShard(reinterpret_cast<UintPtr>(header));
    MtLargeRegistryShard& bucket = gMtLargeRegistry[shard];
    LockGuard<SpinMutex> guard(bucket.Lock);
    header->RegistryNext = bucket.Head;
    bucket.Head = header;
}

#if defined(FTL_MT_HAVE_MREMAP)
bool RemoveLargeHeader(MtLargeHeader* header) noexcept {
    const UintPtr address = reinterpret_cast<UintPtr>(header);
    const Uint32 shard = LargeRegistryShard(address);
    MtLargeRegistryShard& bucket = gMtLargeRegistry[shard];
    LockGuard<SpinMutex> guard(bucket.Lock);
    MtLargeHeader* previous = nullptr;
    MtLargeHeader* current = bucket.Head;
    while (current != nullptr) {
        if (current == header) {
            if (previous != nullptr) {
                previous->RegistryNext = current->RegistryNext;
            } else {
                bucket.Head = current->RegistryNext;
            }
            current->RegistryNext = nullptr;
            return true;
        }
        previous = current;
        current = current->RegistryNext;
    }
    return false;
}
#endif

bool FindLargeHeader(const void* pointer, MtLargeHeader** outHeader) noexcept {
    *outHeader = nullptr;
    if (pointer == nullptr) {
        return false;
    }
    const UintPtr address = reinterpret_cast<UintPtr>(pointer);
    if (address < sizeof(MtLargeHeader)) {
        return false;
    }
    const UintPtr headerAddress = address - sizeof(MtLargeHeader);
    const Uint32 shard = LargeRegistryShard(headerAddress);
    MtLargeRegistryShard& bucket = gMtLargeRegistry[shard];
    LockGuard<SpinMutex> guard(bucket.Lock);
    MtLargeHeader* current = bucket.Head;
    while (current != nullptr) {
        if (reinterpret_cast<UintPtr>(current) == headerAddress) {
            *outHeader = current;
            return true;
        }
        current = current->RegistryNext;
    }
    return false;
}

bool TakeLargeHeader(const void* pointer, MtLargeHeader** outHeader) noexcept {
    *outHeader = nullptr;
    if (pointer == nullptr) {
        return false;
    }
    const UintPtr address = reinterpret_cast<UintPtr>(pointer);
    if (address < sizeof(MtLargeHeader)) {
        return false;
    }
    const UintPtr headerAddress = address - sizeof(MtLargeHeader);
    const Uint32 shard = LargeRegistryShard(headerAddress);
    MtLargeRegistryShard& bucket = gMtLargeRegistry[shard];
    LockGuard<SpinMutex> guard(bucket.Lock);
    MtLargeHeader* previous = nullptr;
    MtLargeHeader* current = bucket.Head;
    while (current != nullptr) {
        if (reinterpret_cast<UintPtr>(current) == headerAddress) {
            if (previous != nullptr) {
                previous->RegistryNext = current->RegistryNext;
            } else {
                bucket.Head = current->RegistryNext;
            }
            current->RegistryNext = nullptr;
            *outHeader = current;
            return true;
        }
        previous = current;
        current = current->RegistryNext;
    }
    return false;
}
} // namespace

bool CommitLarge(MtLargeHeader* header, Size newLive) noexcept {
    const Size page = gMtPageSize.load(MemoryOrder::Acquire);
    Size target = bits::AlignUp(newLive, page);
    if (target < newLive || target > header->Reserved) {
        return false;
    }
    if (target <= header->Committed) {
        return true;
    }
    if (gMtNeedsCommit.load(MemoryOrder::Acquire) != 0 &&
        !ftl::detail::PlatformCommit(
            reinterpret_cast<void*>(header->Base + header->Committed),
            target - header->Committed)) {
        return false;
    }
    header->Committed = target;
    return true;
}

void* GrowLarge(MtLargeHeader* header, Size newLive, bool allowMove) noexcept {
#if defined(FTL_MT_HAVE_MREMAP)
    EnsurePlatform();
    if (ftl::detail::PlatformUsesHooks() ||
        gMtNeedsCommit.load(MemoryOrder::Acquire) != 0) {
        return nullptr;
    }
    const UintPtr oldBase = header->Base;
    const Size oldReserved = header->Reserved;
    const Size oldCommitStart = header->CommitStart;
    const Size alignment = header->Alignment;
    const UintPtr oldUser = reinterpret_cast<UintPtr>(header) +
                            static_cast<UintPtr>(sizeof(MtLargeHeader));
    const Size delta = static_cast<Size>(oldUser - oldBase);
    const Size page = gMtPageSize.load(MemoryOrder::Acquire);
    Size slack = DefaultLargeSlack(newLive, page);
    Size newReserved = 0;
    if (newLive <= SizeMax - slack) {
        newReserved = bits::AlignUp(newLive + slack, page);
    }
    if (newReserved < newLive) {
        newReserved = bits::AlignUp(newLive, page);
    }
    if (newReserved < newLive || (newReserved % page) != 0) {
        return nullptr;
    }
    if (newReserved <= oldReserved) {
        newReserved = bits::AlignUp(newLive, page);
    }
    if (newReserved < newLive || (newReserved % page) != 0) {
        return nullptr;
    }
    const int flags = (allowMove && alignment <= page) ? 1 : 0;
    (void)RemoveLargeHeader(header);
#if FTL_SYS_TSAN
    void* newBase = mremap(reinterpret_cast<void*>(oldBase), oldReserved,
                           newReserved, flags != 0 ? MREMAP_MAYMOVE : 0);
    if (newBase == MAP_FAILED) {
        RegisterLargeHeader(header);
        return nullptr;
    }
#else
    const long rawMoved = ftl::sys::RawSyscall(
        25, static_cast<long>(oldBase),
        static_cast<long>(oldReserved), static_cast<long>(newReserved),
        static_cast<long>(flags));
    if (rawMoved < 0) {
        RegisterLargeHeader(header);
        return nullptr;
    }
    void* newBase = reinterpret_cast<void*>(rawMoved);
#endif
    const UintPtr newBaseAddress = reinterpret_cast<UintPtr>(newBase);
    MtLargeHeader* newHeader = reinterpret_cast<MtLargeHeader*>(
        newBaseAddress + delta - static_cast<UintPtr>(sizeof(MtLargeHeader)));
    newHeader->Base = newBaseAddress;
    newHeader->Reserved = newReserved;
    newHeader->Live = newLive;
    newHeader->Committed = bits::AlignUp(newLive, page);
    newHeader->CommitStart = oldCommitStart;
    RegisterLargeHeader(newHeader);
    return reinterpret_cast<void*>(newBaseAddress + delta);
#else
    (void)header;
    (void)newLive;
    (void)allowMove;
    return nullptr;
#endif
}

void ReleaseLargeHeader(MtLargeHeader* header) noexcept {
    ftl::detail::PlatformRelease(reinterpret_cast<void*>(header->Base),
                                 header->Reserved);
}

static_assert(sizeof(Size) >= sizeof(UintPtr),
              "large block cache link requires pointer-sized Size");

constexpr Uint32 kMtGlobalLargeCacheMax = 64;
constexpr Size kMtGlobalLargeCacheBytes = Size{64} << 20;

Mutex gMtLargeCacheMutex;
MtLargeHeader* gMtLargeCacheHead = nullptr;
Uint32 gMtLargeCacheCount = 0;
Size gMtLargeCacheBytes = 0;

inline MtLargeHeader* LargeCacheNext(const MtLargeHeader* header) noexcept {
    return reinterpret_cast<MtLargeHeader*>(
        static_cast<UintPtr>(header->Live));
}

inline void SetLargeCacheNext(MtLargeHeader* header,
                              MtLargeHeader* next) noexcept {
    header->Live = static_cast<Size>(reinterpret_cast<UintPtr>(next));
}

bool LargeReusable(const MtLargeHeader* header, Size size, Size alignment,
                   Size page, UintPtr* outUser, Size* outDelta,
                   Size* outCommitStart, Size* outTarget) noexcept {
    if (header->Magic != kLargeCachedMagic ||
        header->Alignment != alignment || header->Reserved == 0 ||
        header->Committed > header->Reserved ||
        header->CommitStart > header->Committed) {
        return false;
    }
    const Size headerBytes = sizeof(MtLargeHeader);
    const UintPtr base = header->Base;
    if (base > SizeMax - headerBytes) {
        return false;
    }
    const UintPtr user = bits::AlignUp(base + headerBytes, alignment);
    if (user < base + headerBytes) {
        return false;
    }
    const Size delta = static_cast<Size>(user - base);
    if (delta < headerBytes || size > SizeMax - delta) {
        return false;
    }
    const Size live = delta + size;
    if (live > header->Reserved) {
        return false;
    }
    const Size commitStart = bits::AlignDown(delta - headerBytes, page);
    if (commitStart != header->CommitStart) {
        return false;
    }
    const Size target = bits::AlignUp(live, page);
    if (target < live || target > header->Reserved ||
        target < commitStart) {
        return false;
    }
    *outUser = user;
    *outDelta = delta;
    *outCommitStart = commitStart;
    *outTarget = target;
    return true;
}

void* ActivateCachedLarge(MtLargeHeader* header, Size size, Size alignment,
                          Size page, UintPtr user, Size delta,
                          Size commitStart, Size target) noexcept {
    (void)page;
    const UintPtr base = header->Base;
    const Size reserved = header->Reserved;
    Size committed = header->Committed;
    if (gMtNeedsCommit.load(MemoryOrder::Acquire) != 0 &&
        target > committed) {
        if (!ftl::detail::PlatformCommit(
                reinterpret_cast<void*>(base + committed),
                target - committed)) {
            ReleaseLargeHeader(header);
            ftl::detail::ReportError(ftl::AllocErrorCode::OutOfMemory, nullptr,
                                     size, 0,
                                     "large allocation commit failed");
            return nullptr;
        }
        committed = target;
    }
    MtLargeHeader* fresh = reinterpret_cast<MtLargeHeader*>(
        user - static_cast<UintPtr>(sizeof(MtLargeHeader)));
    fresh->Base = base;
    fresh->Reserved = reserved;
    fresh->Live = delta + size;
    fresh->Committed = committed;
    fresh->CommitStart = commitStart;
    fresh->Requested = size;
    fresh->Alignment = alignment;
    fresh->Magic = kLargeMagic;
    fresh->Flags = 0;
    RegisterLargeHeader(fresh);
    return reinterpret_cast<void*>(user);
}

bool PushGlobalLarge(MtLargeHeader* header) noexcept {
    const Size reserved = header->Reserved;
    if (reserved == 0 || reserved > kMtLargeCacheBytes) {
        return false;
    }
    LockGuard<Mutex> guard(gMtLargeCacheMutex);
    if (gMtLargeCacheCount >= kMtGlobalLargeCacheMax ||
        gMtLargeCacheBytes > kMtGlobalLargeCacheBytes - reserved) {
        return false;
    }
    header->Magic = kLargeCachedMagic;
    SetLargeCacheNext(header, gMtLargeCacheHead);
    gMtLargeCacheHead = header;
    ++gMtLargeCacheCount;
    gMtLargeCacheBytes += reserved;
    return true;
}

bool PopGlobalLarge(Size size, Size alignment, Size page,
                    MtLargeHeader** outHeader, UintPtr* outUser,
                    Size* outDelta, Size* outCommitStart,
                    Size* outTarget) noexcept {
    LockGuard<Mutex> guard(gMtLargeCacheMutex);
    MtLargeHeader* previous = nullptr;
    MtLargeHeader* current = gMtLargeCacheHead;
    while (current != nullptr) {
        MtLargeHeader* next = LargeCacheNext(current);
        if (LargeReusable(current, size, alignment, page, outUser, outDelta,
                          outCommitStart, outTarget)) {
            if (previous != nullptr) {
                SetLargeCacheNext(previous, next);
            } else {
                gMtLargeCacheHead = next;
            }
            --gMtLargeCacheCount;
            const Size reserved = current->Reserved;
            if (gMtLargeCacheBytes >= reserved) {
                gMtLargeCacheBytes -= reserved;
            } else {
                gMtLargeCacheBytes = 0;
            }
            *outHeader = current;
            return true;
        }
        previous = current;
        current = next;
    }
    return false;
}

void* AllocLargeInternal(Size size, Size alignment) noexcept {
    Size page = gMtPageSize.load(MemoryOrder::Acquire);
    if (page == 0) {
        EnsurePlatform();
        page = gMtPageSize.load(MemoryOrder::Acquire);
    }
    if (alignment == 0 || !bits::IsPowerOfTwo(alignment)) {
        ftl::detail::ReportError(ftl::AllocErrorCode::BadArgument, nullptr, size,
                                 alignment,
                                 "alignment must be a nonzero power of two");
        return nullptr;
    }
    if (alignment < kAllocAlignment) {
        alignment = kAllocAlignment;
    }
    const Size headerBytes = sizeof(MtLargeHeader);
    if (alignment > SizeMax - headerBytes) {
        ftl::detail::ReportError(ftl::AllocErrorCode::OutOfMemory, nullptr, size,
                                 0, "allocation size overflow");
        return nullptr;
    }
    const Size overhead = headerBytes + alignment;
    if (overhead > SizeMax || size > SizeMax - overhead) {
        ftl::detail::ReportError(ftl::AllocErrorCode::OutOfMemory, nullptr, size,
                                 0, "allocation size overflow");
        return nullptr;
    }
    const Size maxTotal = overhead + size;

    ThreadCache& cache = *GetThreadCache();
    for (Uint32 i = 0; i < cache.LargeCount; ++i) {
        MtLargeHeader* header = cache.LargeCache[i];
        UintPtr user = 0;
        Size delta = 0;
        Size commitStart = 0;
        Size target = 0;
        if (!LargeReusable(header, size, alignment, page, &user, &delta,
                           &commitStart, &target)) {
            continue;
        }
        const Size reserved = header->Reserved;
        cache.LargeCache[i] = cache.LargeCache[cache.LargeCount - 1];
        --cache.LargeCount;
        if (cache.LargeBytes >= reserved) {
            cache.LargeBytes -= reserved;
        } else {
            cache.LargeBytes = 0;
        }
        return ActivateCachedLarge(header, size, alignment, page, user, delta,
                                   commitStart, target);
    }
    {
        MtLargeHeader* header = nullptr;
        UintPtr user = 0;
        Size delta = 0;
        Size commitStart = 0;
        Size target = 0;
        if (PopGlobalLarge(size, alignment, page, &header, &user, &delta,
                           &commitStart, &target)) {
            return ActivateCachedLarge(header, size, alignment, page, user,
                                       delta, commitStart, target);
        }
    }

    Size slack = DefaultLargeSlack(maxTotal, page);
    Size reserveSize = 0;
    if (maxTotal <= SizeMax - slack) {
        reserveSize = bits::AlignUp(maxTotal + slack, page);
    }
    if (reserveSize < maxTotal || (reserveSize % page) != 0) {
        reserveSize = bits::AlignUp(maxTotal, page);
    }
    if (reserveSize < maxTotal || (reserveSize % page) != 0) {
        ftl::detail::ReportError(ftl::AllocErrorCode::OutOfMemory, nullptr, size,
                                 0, "allocation size overflow");
        return nullptr;
    }
    void* raw = ftl::detail::PlatformReserve(reserveSize);
    if (raw == nullptr) {
        reserveSize = bits::AlignUp(maxTotal, page);
        if (reserveSize < maxTotal || (reserveSize % page) != 0) {
            ftl::detail::ReportError(ftl::AllocErrorCode::OutOfMemory, nullptr,
                                     size, 0, "allocation size overflow");
            return nullptr;
        }
        raw = ftl::detail::PlatformReserve(reserveSize);
    }
    if (raw == nullptr) {
        ftl::detail::ReportError(ftl::AllocErrorCode::OutOfMemory, nullptr, size,
                                 0, "large allocation failed");
        return nullptr;
    }
    const UintPtr base = reinterpret_cast<UintPtr>(raw);
    if (base > SizeMax - headerBytes) {
        ftl::detail::PlatformRelease(raw, reserveSize);
        ftl::detail::ReportError(ftl::AllocErrorCode::OutOfMemory, nullptr, size,
                                 0, "allocation address overflow");
        return nullptr;
    }
    const UintPtr user = bits::AlignUp(base + headerBytes, alignment);
    if (user < base + headerBytes) {
        ftl::detail::PlatformRelease(raw, reserveSize);
        ftl::detail::ReportError(ftl::AllocErrorCode::OutOfMemory, nullptr, size,
                                 0, "allocation address overflow");
        return nullptr;
    }
    const Size delta = static_cast<Size>(user - base);
    if (delta > SizeMax - size) {
        ftl::detail::PlatformRelease(raw, reserveSize);
        ftl::detail::ReportError(ftl::AllocErrorCode::OutOfMemory, nullptr, size,
                                 0, "allocation size overflow");
        return nullptr;
    }
    const Size live = delta + size;
    if (live > reserveSize) {
        ftl::detail::PlatformRelease(raw, reserveSize);
        ftl::detail::ReportError(ftl::AllocErrorCode::OutOfMemory, nullptr, size,
                                 0, "allocation exceeds reserved mapping");
        return nullptr;
    }
    const Size commitStart = bits::AlignDown(delta - headerBytes, page);
    Size target = bits::AlignUp(live, page);
    if (target < live || target > reserveSize || target < commitStart) {
        ftl::detail::PlatformRelease(raw, reserveSize);
        ftl::detail::ReportError(ftl::AllocErrorCode::OutOfMemory, nullptr, size,
                                 0, "large allocation commit range invalid");
        return nullptr;
    }
    if (gMtNeedsCommit.load(MemoryOrder::Acquire) != 0 &&
        !ftl::detail::PlatformCommit(reinterpret_cast<Byte*>(raw) + commitStart,
                                     target - commitStart)) {
        ftl::detail::PlatformRelease(raw, reserveSize);
        ftl::detail::ReportError(ftl::AllocErrorCode::OutOfMemory, nullptr, size,
                                 0, "large allocation commit failed");
        return nullptr;
    }
    MtLargeHeader* header = reinterpret_cast<MtLargeHeader*>(
        user - static_cast<UintPtr>(headerBytes));
    header->Base = base;
    header->Reserved = reserveSize;
    header->Live = live;
    header->Committed = target;
    header->CommitStart = commitStart;
    header->Requested = size;
    header->Alignment = alignment;
    header->Magic = kLargeMagic;
    header->Flags = 0;
    RegisterLargeHeader(header);
    return reinterpret_cast<void*>(user);
}

void* MtAllocSlow(Uint32 cls) noexcept {
    EnsureArena();
    if (gMtArenaOk.load(MemoryOrder::Acquire) == 0) {
        ftl::detail::ReportError(ftl::AllocErrorCode::OutOfMemory, nullptr,
                                 gMtArenaReserved, 0,
                                 "unable to reserve mt allocator arena");
        return nullptr;
    }
    ThreadCache* cachePtr = GetThreadCache();
    ThreadCache& cache = *cachePtr;
    ThreadCache::ClassSlot& slot = cache.Classes[cls];
    const Uint32 batch =
        cachePtr == &gMtRetiredCache ? 1u : kMtRefillBatch;
    MtFreeNode* first = nullptr;
    const Size blockSize = ftl::detail::kClassSizes[cls];
    {
        LockGuard<Mutex> guard(gMtShards[cls].Lock);
        MtClassCentral& central = gMtShards[cls].Central;
        for (Uint32 i = 0; i < batch; ++i) {
            MtFreeNode* node = nullptr;
            if (central.FreeHead != nullptr) {
                node = central.FreeHead;
                central.FreeHead = node->Next;
            } else if (central.Bump != central.BumpEnd) {
                node = reinterpret_cast<MtFreeNode*>(central.Bump);
                central.Bump += blockSize;
            } else {
                MtSegment* segment = CarveSegment(cls);
                if (segment == nullptr) {
                    break;
                }
                Byte* firstBlock =
                    reinterpret_cast<Byte*>(segment) + kMtSegmentHeaderSize;
                central.Bump = firstBlock + blockSize;
                central.BumpEnd =
                    firstBlock + static_cast<Size>(segment->Capacity) * blockSize;
                node = reinterpret_cast<MtFreeNode*>(firstBlock);
            }
            if (node == nullptr) {
                break;
            }
            if (first == nullptr) {
                first = node;
            } else {
                node->Next = slot.Head;
                slot.Head = node;
                ++slot.Count;
            }
        }
    }
    if (first == nullptr) {
        ftl::detail::ReportError(ftl::AllocErrorCode::OutOfMemory, nullptr,
                                 blockSize, 0, "mt small allocation failed");
    }
    return first;
}

void MtFreeOverflow(void* pointer, Uint32 cls) noexcept {
    ThreadCache& cache = *GetThreadCache();
    if (&cache == &gMtRetiredCache) {
        MtFreeNode* node = static_cast<MtFreeNode*>(pointer);
        LockGuard<Mutex> guard(gMtShards[cls].Lock);
        node->Next = gMtShards[cls].Central.FreeHead;
        gMtShards[cls].Central.FreeHead = node;
        return;
    }
    ThreadCache::ClassSlot& slot = cache.Classes[cls];
    const Uint32 flush = slot.Count / 2;
    if (flush != 0) {
        MtFreeNode* list = slot.Head;
        MtFreeNode* tail = list;
        for (Uint32 i = 1; i < flush; ++i) {
            tail = tail->Next;
        }
        MtFreeNode* rest = tail->Next;
        tail->Next = nullptr;
        slot.Head = rest;
        slot.Count -= flush;
        {
            LockGuard<Mutex> guard(gMtShards[cls].Lock);
            tail->Next = gMtShards[cls].Central.FreeHead;
            gMtShards[cls].Central.FreeHead = list;
        }
    }
    MtFreeNode* node = static_cast<MtFreeNode*>(pointer);
    node->Next = slot.Head;
    slot.Head = node;
    ++slot.Count;
}

void* MtAllocLarge(Size size, Size alignment) noexcept {
    return AllocLargeInternal(size, alignment);
}

void* MtAllocAligned(Size size, Size alignment) noexcept {
    if (alignment == 0 || !bits::IsPowerOfTwo(alignment)) {
        ftl::detail::ReportError(ftl::AllocErrorCode::BadArgument, nullptr, size,
                                 alignment,
                                 "alignment must be a nonzero power of two");
        return nullptr;
    }
    if (alignment <= kAllocAlignment) {
        return ftl::mt::alloc(size);
    }
    return AllocLargeInternal(size, alignment);
}

void MtDeallocLarge(void* pointer) noexcept {
    MtLargeHeader* header = nullptr;
    if (!TakeLargeHeader(pointer, &header)) {
        return;
    }
    const Size reserved = header->Reserved;
    if (reserved != 0 && reserved <= kMtLargeCacheBytes) {
        ThreadCache& cache = *GetThreadCache();
        if (&cache != &gMtRetiredCache &&
            cache.LargeCount < kMtLargeCacheMax &&
            cache.LargeBytes <= kMtLargeCacheBytes - reserved) {
            header->Magic = detail::kLargeCachedMagic;
            cache.LargeCache[cache.LargeCount++] = header;
            cache.LargeBytes += reserved;
            return;
        }
        if (PushGlobalLarge(header)) {
            return;
        }
    }
    ReleaseLargeHeader(header);
}

void* MtReallocSlow(void* pointer, Size old_size, Size new_size) noexcept {
    const detail::MtSegment* segment = nullptr;
    if (SmallSegment(pointer, &segment)) {
        const Size blockSize = static_cast<Size>(segment->BlockSize);
        if (new_size <= blockSize) {
            return pointer;
        }
        Size copyLength = old_size;
        if (copyLength == 0 || copyLength > blockSize) {
            copyLength = blockSize;
        }
        if (copyLength > new_size) {
            copyLength = new_size;
        }
        Size alignment = kAllocAlignment;
        const UintPtr address = reinterpret_cast<UintPtr>(pointer);
        if ((address & 31) == 0) {
            alignment = 32;
        }
        if ((address & 63) == 0) {
            alignment = 64;
        }
        void* replacement = ftl::mt::alloc(new_size, alignment);
        if (replacement == nullptr) {
            return nullptr;
        }
        ftl::mem::Copy(replacement, pointer, copyLength);
        ftl::mt::dealloc(pointer);
        return replacement;
    }
    MtLargeHeader* header = nullptr;
    if (!FindLargeHeader(pointer, &header)) {
        return nullptr;
    }
    const UintPtr address = reinterpret_cast<UintPtr>(pointer);
    if (address < header->Base) {
        return nullptr;
    }
    const Size delta = static_cast<Size>(address - header->Base);
    const Size capacity =
        header->Live > delta ? header->Live - delta : 0;
    if (new_size <= capacity) {
        if (new_size < capacity) {
            header->Live = delta + new_size;
            header->Requested = new_size;
        } else {
            header->Requested = new_size;
        }
        return pointer;
    }
    if (new_size > SizeMax - delta) {
        ftl::detail::ReportError(ftl::AllocErrorCode::OutOfMemory, pointer,
                                 new_size, 0, "reallocation size overflow");
        return nullptr;
    }
    const Size newLive = delta + new_size;
    if (newLive <= header->Reserved) {
        if (!CommitLarge(header, newLive)) {
            ftl::detail::ReportError(ftl::AllocErrorCode::OutOfMemory, pointer,
                                     new_size, 0,
                                     "large reallocation commit failed");
            return nullptr;
        }
        header->Live = newLive;
        header->Requested = new_size;
        return pointer;
    }
    void* moved = GrowLarge(header, newLive, true);
    if (moved != nullptr) {
        MtLargeHeader* newHeader =
            reinterpret_cast<MtLargeHeader*>(
                reinterpret_cast<Byte*>(moved) -
                sizeof(MtLargeHeader));
        newHeader->Requested = new_size;
        return moved;
    }
    Size copyLength = old_size;
    if (copyLength == 0 || copyLength > capacity) {
        copyLength = capacity;
    }
    if (copyLength > new_size) {
        copyLength = new_size;
    }
    void* replacement =
        ftl::mt::alloc(new_size, static_cast<Size>(header->Alignment));
    if (replacement == nullptr) {
        return nullptr;
    }
    ftl::mem::Copy(replacement, pointer, copyLength);
    MtDeallocLarge(pointer);
    return replacement;
}

void* MtReallocInPlaceSlow(void* pointer, Size new_size) noexcept {
    const detail::MtSegment* segment = nullptr;
    if (SmallSegment(pointer, &segment)) {
        return new_size <= static_cast<Size>(segment->BlockSize) ? pointer
                                                                 : nullptr;
    }
    MtLargeHeader* header = nullptr;
    if (!FindLargeHeader(pointer, &header)) {
        return nullptr;
    }
    const UintPtr address = reinterpret_cast<UintPtr>(pointer);
    if (address < header->Base) {
        return nullptr;
    }
    const Size delta = static_cast<Size>(address - header->Base);
    const Size capacity =
        header->Live > delta ? header->Live - delta : 0;
    if (new_size <= capacity) {
        if (new_size < capacity) {
            header->Live = delta + new_size;
            header->Requested = new_size;
        } else {
            header->Requested = new_size;
        }
        return pointer;
    }
    if (new_size > SizeMax - delta) {
        ftl::detail::ReportError(ftl::AllocErrorCode::OutOfMemory, pointer,
                                 new_size, 0, "reallocation size overflow");
        return nullptr;
    }
    const Size newLive = delta + new_size;
    if (newLive <= header->Reserved) {
        if (!CommitLarge(header, newLive)) {
            ftl::detail::ReportError(ftl::AllocErrorCode::OutOfMemory, pointer,
                                     new_size, 0,
                                     "large in-place reallocation commit failed");
            return nullptr;
        }
        header->Live = newLive;
        header->Requested = new_size;
        return pointer;
    }
    void* moved = GrowLarge(header, newLive, false);
    if (moved == nullptr) {
        return nullptr;
    }
    MtLargeHeader* newHeader = reinterpret_cast<MtLargeHeader*>(
        reinterpret_cast<Byte*>(moved) - sizeof(MtLargeHeader));
    newHeader->Requested = new_size;
    return moved;
}

Size MtUsableSize(const void* pointer) noexcept {
    if (pointer == nullptr) {
        return 0;
    }
    const detail::MtSegment* segment = nullptr;
    if (SmallSegment(pointer, &segment)) {
        return static_cast<Size>(segment->BlockSize);
    }
    MtLargeHeader* header = nullptr;
    if (!FindLargeHeader(pointer, &header)) {
        return 0;
    }
    return header->Requested;
}

bool MtOwns(const void* pointer) noexcept {
    if (pointer == nullptr) {
        return false;
    }
    const detail::MtSegment* segment = nullptr;
    if (SmallSegment(pointer, &segment)) {
        return true;
    }
    MtLargeHeader* header = nullptr;
    return FindLargeHeader(pointer, &header);
}

void ThreadCache::Flush() noexcept {
    for (Uint32 cls = 0; cls < kMtNumClasses; ++cls) {
        MtFreeNode* list = Classes[cls].Head;
        if (list == nullptr) {
            continue;
        }
        MtFreeNode* tail = list;
        while (tail->Next != nullptr) {
            tail = tail->Next;
        }
        {
            LockGuard<Mutex> guard(gMtShards[cls].Lock);
            tail->Next = gMtShards[cls].Central.FreeHead;
            gMtShards[cls].Central.FreeHead = list;
        }
        Classes[cls].Head = nullptr;
        Classes[cls].Count = 0;
    }
    for (Uint32 i = 0; i < LargeCount; ++i) {
        MtLargeHeader* header = LargeCache[i];
        if (!PushGlobalLarge(header)) {
            ReleaseLargeHeader(header);
        }
    }
    LargeCount = 0;
    LargeBytes = 0;
    SmallBase = 0;
}

#endif // FTL_ALLOC_DEBUG

} // namespace detail

// ---------------------------------------------------------------------------
// Thread
// ---------------------------------------------------------------------------
namespace {
thread_local UintPtr gCurrentThreadId = 0;
}

ThreadId ThisThread::get_id() noexcept {
    if (gCurrentThreadId != 0) {
        return gCurrentThreadId;
    }
    return detail::CurrentThreadToken();
}

namespace detail {
namespace {
Atomic<UintPtr> gNextThreadId{0};
}

UintPtr AllocateThreadId() noexcept {
    for (;;) {
        const UintPtr id = gNextThreadId.fetch_add(1, MemoryOrder::Relaxed) + 1;
        if (id != 0) {
            return id;
        }
    }
}
} // namespace detail

#if defined(FTL_MT_PLATFORM_WINDOWS)

namespace {
DWORD WINAPI ThreadEntry(LPVOID raw) {
    detail::ThreadStartup* startup =
        static_cast<detail::ThreadStartup*>(raw);
    gCurrentThreadId = startup->Id;
    startup->Run(startup->Fn);
    startup->Destroy(startup->Fn);
    ftl::mt::dealloc(raw);
    return 0;
}
}

bool Thread::Start(detail::ThreadStartup* startup) noexcept {
    const HANDLE handle =
        CreateThread(nullptr, 0, &ThreadEntry, startup, 0, nullptr);
    if (handle == nullptr) {
        return false;
    }
    Native_ = reinterpret_cast<UintPtr>(handle);
    Joinable_ = true;
    return true;
}

void Thread::join() noexcept {
    if (!Joinable_ || ThisThread::get_id() == Id_) {
        return;
    }
    const HANDLE handle = reinterpret_cast<HANDLE>(Native_);
    if (handle == nullptr ||
        WaitForSingleObject(handle, INFINITE) != WAIT_OBJECT_0) {
        return;
    }
    (void)CloseHandle(handle);
    Native_ = 0;
    Id_ = 0;
    Joinable_ = false;
}

void Thread::detach() noexcept {
    if (!Joinable_) {
        return;
    }
    const HANDLE handle = reinterpret_cast<HANDLE>(Native_);
    if (handle == nullptr || !CloseHandle(handle)) {
        return;
    }
    Native_ = 0;
    Id_ = 0;
    Joinable_ = false;
}

#elif defined(FTL_MT_PLATFORM_POSIX) || defined(FTL_MT_PLATFORM_LINUX)

static_assert(sizeof(pthread_t) <= sizeof(UintPtr),
              "pthread_t must fit into UintPtr storage");

namespace {
void* ThreadEntry(void* raw) {
    detail::ThreadStartup* startup =
        static_cast<detail::ThreadStartup*>(raw);
    gCurrentThreadId = startup->Id;
    startup->Run(startup->Fn);
    startup->Destroy(startup->Fn);
    ftl::mt::dealloc(raw);
    return nullptr;
}
}

bool Thread::Start(detail::ThreadStartup* startup) noexcept {
    pthread_t handle{};
    if (pthread_create(&handle, nullptr, &ThreadEntry, startup) != 0) {
        return false;
    }
    Native_ = 0;
    ftl::mem::Copy(&Native_, &handle, sizeof(handle));
    Joinable_ = true;
    return true;
}

void Thread::join() noexcept {
    if (!Joinable_ || ThisThread::get_id() == Id_) {
        return;
    }
    pthread_t handle{};
    ftl::mem::Copy(&handle, &Native_, sizeof(handle));
    if (pthread_join(handle, nullptr) != 0) {
        return;
    }
    Native_ = 0;
    Id_ = 0;
    Joinable_ = false;
}

void Thread::detach() noexcept {
    if (!Joinable_) {
        return;
    }
    pthread_t handle{};
    ftl::mem::Copy(&handle, &Native_, sizeof(handle));
    if (pthread_detach(handle) != 0) {
        return;
    }
    Native_ = 0;
    Id_ = 0;
    Joinable_ = false;
}

#else

bool Thread::Start(detail::ThreadStartup*) noexcept { return false; }

void Thread::join() noexcept {
    Native_ = 0;
    Id_ = 0;
    Joinable_ = false;
}

void Thread::detach() noexcept {
    Native_ = 0;
    Id_ = 0;
    Joinable_ = false;
}

#endif

} // namespace mt
} // namespace ftl
