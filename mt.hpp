#pragma once

// ftl::mt — multithreading primitives and the synchronized allocator.
//
// Primitives mirror the STL surface (Atomics, Mutex, SharedMutex,
// ConditionVariable, Semaphore, Latch, Barrier, OnceFlag, RAII locks) but keep
// the fast paths inline and dispatch to OS wait primitives only on contention.
//
// The allocator (ftl::mt::alloc) is a thread-safe hybrid:
//   small blocks  -> per-thread caches over a shared slab arena;
//   large blocks  -> direct OS mappings with a per-thread reuse cache.
// Debug builds (FTL_ALLOC_DEBUG=1) route the allocator through a locked
// ftl::Heap so canaries, leak tracking and validation stay available.
//
// FTL_ALLOC_DEBUG is build-wide; allocator.hpp installs a link-time ABI anchor.

#include "allocator.hpp"

#include "atomic.hpp"
#include "placement.hpp"
#include "traits.hpp"
#include "utility.hpp"

#define FTL_MT_CONSTEXPR constexpr

#if defined(_MSC_VER)
#  include <intrin.h>
#endif

namespace ftl {
namespace mt {

// ---------------------------------------------------------------------------
// Memory ordering and atomic aliases
// ---------------------------------------------------------------------------
using MemoryOrder = ftl::MemoryOrder;
using ftl::Atomic;

namespace detail {

inline void CpuRelax() noexcept {
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
    _mm_pause();
#elif (defined(__GNUC__) || defined(__clang__)) && \
    (defined(__x86_64__) || defined(__i386__))
    __builtin_ia32_pause();
#elif (defined(__GNUC__) || defined(__clang__)) && \
    (defined(__aarch64__) || defined(__arm__))
    asm volatile("yield" ::: "memory");
#elif defined(__GNUC__) || defined(__clang__)
    asm volatile("" ::: "memory");
#endif
}

inline UintPtr CurrentThreadToken() noexcept {
    static thread_local unsigned char Token;
    return reinterpret_cast<UintPtr>(&Token);
}

} // namespace detail

static_assert(sizeof(Atomic<Uint32>) == sizeof(Uint32),
              "Atomic<Uint32> must be a plain 32-bit word for OS waits");

// Internal OS wait/wake on a 32-bit atomic word. Wait may return spuriously;
// callers always re-check their predicate.
void WaitAddress(const Atomic<Uint32>* address, Uint32 expected) noexcept;
void WakeAddress(Atomic<Uint32>* address, Uint32 count) noexcept;

// ---------------------------------------------------------------------------
// AtomicFlag
// ---------------------------------------------------------------------------
class AtomicFlag {
public:
    AtomicFlag() noexcept : State_(0) {}
    AtomicFlag(const AtomicFlag&) = delete;
    AtomicFlag& operator=(const AtomicFlag&) = delete;

    bool test_and_set(MemoryOrder order = MemoryOrder::SeqCst) noexcept {
        return State_.exchange(1, order) != 0;
    }
    void clear(MemoryOrder order = MemoryOrder::Release) noexcept {
        State_.store(0, order);
    }
    [[nodiscard]] bool test(MemoryOrder order = MemoryOrder::SeqCst) const noexcept {
        return State_.load(order) != 0;
    }
    void wait(bool old, MemoryOrder order = MemoryOrder::SeqCst) const noexcept {
        while (test(order) == old) {
            WaitAddress(&State_, old ? 1u : 0u);
        }
    }
    void notify_one() noexcept { WakeAddress(&State_, 1); }
    void notify_all() noexcept { WakeAddress(&State_, 0xFFFFFFFFu); }

private:
    Atomic<Uint32> State_;
};

// ---------------------------------------------------------------------------
// ThisThread
// ---------------------------------------------------------------------------
using ThreadId = UintPtr;

namespace ThisThread {
[[nodiscard]] ThreadId get_id() noexcept;
void yield() noexcept;
void sleep_for(Uint64 nanoseconds) noexcept;
[[nodiscard]] Uint32 hardware_concurrency() noexcept;
} // namespace ThisThread

// ---------------------------------------------------------------------------
// Mutex
// ---------------------------------------------------------------------------
class Mutex {
public:
    FTL_MT_CONSTEXPR Mutex() noexcept : State_(0) {}
    Mutex(const Mutex&) = delete;
    Mutex& operator=(const Mutex&) = delete;

    void lock() noexcept {
        Uint32 expected = 0;
        if (State_.compare_exchange_strong(expected, 1, MemoryOrder::Acquire,
                                           MemoryOrder::Relaxed)) {
            return;
        }
        LockSlow();
    }
    [[nodiscard]] bool try_lock() noexcept {
        Uint32 expected = 0;
        return State_.compare_exchange_strong(expected, 1, MemoryOrder::Acquire,
                                              MemoryOrder::Relaxed);
    }
    void unlock() noexcept {
        if (State_.exchange(0, MemoryOrder::Release) == 2) {
            WakeAddress(&State_, 1);
        }
    }

private:
    void LockSlow() noexcept;
    Atomic<Uint32> State_;
};

// ---------------------------------------------------------------------------
// SpinMutex
// ---------------------------------------------------------------------------
class SpinMutex {
public:
    FTL_MT_CONSTEXPR SpinMutex() noexcept : State_(0) {}
    SpinMutex(const SpinMutex&) = delete;
    SpinMutex& operator=(const SpinMutex&) = delete;

    void lock() noexcept {
        if (State_.exchange(1, MemoryOrder::Acquire) == 0) {
            return;
        }
        // Exponential pause backoff keeps polling off the lock cache line so
        // the owner can finish short critical sections without line ping-pong.
        Uint32 delay = 64;
        for (;;) {
            while (State_.load(MemoryOrder::Relaxed) != 0) {
                for (Uint32 i = 0; i < delay; ++i) {
                    detail::CpuRelax();
                }
                if (delay < 4096u) {
                    delay <<= 1;
                }
            }
            if (State_.exchange(1, MemoryOrder::Acquire) == 0) {
                return;
            }
        }
    }
    [[nodiscard]] bool try_lock() noexcept {
        return State_.exchange(1, MemoryOrder::Acquire) == 0;
    }
    void unlock() noexcept {
        State_.store(0, MemoryOrder::Release);
    }

private:
    Atomic<Uint32> State_;
};

// ---------------------------------------------------------------------------
// RecursiveMutex
// ---------------------------------------------------------------------------
class RecursiveMutex {
public:
    FTL_MT_CONSTEXPR RecursiveMutex() noexcept : Owner_(0), Depth_(0) {}
    RecursiveMutex(const RecursiveMutex&) = delete;
    RecursiveMutex& operator=(const RecursiveMutex&) = delete;

    void lock() noexcept {
        const UintPtr self = detail::CurrentThreadToken();
        if (Owner_.load(MemoryOrder::Relaxed) == self) {
            ++Depth_;
            return;
        }
        Mutex_.lock();
        Owner_.store(self, MemoryOrder::Relaxed);
        Depth_ = 1;
    }
    [[nodiscard]] bool try_lock() noexcept {
        const UintPtr self = detail::CurrentThreadToken();
        if (Owner_.load(MemoryOrder::Relaxed) == self) {
            ++Depth_;
            return true;
        }
        if (!Mutex_.try_lock()) {
            return false;
        }
        Owner_.store(self, MemoryOrder::Relaxed);
        Depth_ = 1;
        return true;
    }
    void unlock() noexcept {
        if (Depth_ > 1) {
            --Depth_;
            return;
        }
        Owner_.store(0, MemoryOrder::Relaxed);
        Mutex_.unlock();
    }

private:
    Mutex Mutex_;
    Atomic<UintPtr> Owner_;
    Uint32 Depth_;
};

// ---------------------------------------------------------------------------
// SharedMutex (writer-preferring readers/writer lock)
// ---------------------------------------------------------------------------
class SharedMutex {
public:
    FTL_MT_CONSTEXPR SharedMutex() noexcept : State_(0) {}
    SharedMutex(const SharedMutex&) = delete;
    SharedMutex& operator=(const SharedMutex&) = delete;

    void lock() noexcept {
        Uint32 expected = 0;
        if (State_.compare_exchange_strong(expected, kWriter, MemoryOrder::Acquire,
                                           MemoryOrder::Relaxed)) {
            return;
        }
        LockSlow();
    }
    [[nodiscard]] bool try_lock() noexcept {
        Uint32 expected = 0;
        return State_.compare_exchange_strong(expected, kWriter, MemoryOrder::Acquire,
                                              MemoryOrder::Relaxed);
    }
    void unlock() noexcept {
        const Uint32 old = State_.exchange(0, MemoryOrder::Release);
        if ((old & kWaiters) != 0) {
            WakeAddress(&State_, 0xFFFFFFFFu);
        }
    }

    void lock_shared() noexcept {
        Uint32 state = State_.load(MemoryOrder::Relaxed);
        for (;;) {
            if ((state & (kWriter | kWaiters)) != 0 ||
                (state & kReadersMask) == kReadersMask) {
                LockSharedSlow();
                return;
            }
            if (State_.compare_exchange_weak(state, state + 1, MemoryOrder::Acquire,
                                            MemoryOrder::Relaxed)) {
                return;
            }
        }
    }
    [[nodiscard]] bool try_lock_shared() noexcept {
        Uint32 state = State_.load(MemoryOrder::Relaxed);
        for (;;) {
            if ((state & (kWriter | kWaiters)) != 0 ||
                (state & kReadersMask) == kReadersMask) {
                return false;
            }
            if (State_.compare_exchange_weak(state, state + 1, MemoryOrder::Acquire,
                                            MemoryOrder::Relaxed)) {
                return true;
            }
        }
    }
    void unlock_shared() noexcept {
        const Uint32 old = State_.fetch_sub(1, MemoryOrder::Release);
        if ((old & kWaiters) != 0 && ((old - 1) & kReadersMask) == 0) {
            WakeAddress(&State_, 0xFFFFFFFFu);
        }
    }

private:
    static constexpr Uint32 kReadersMask = 0x3FFFFFFFu;
    static constexpr Uint32 kWriter = 0x40000000u;
    static constexpr Uint32 kWaiters = 0x80000000u;

    void LockSlow() noexcept;
    void LockSharedSlow() noexcept;
    Atomic<Uint32> State_;
};

// ---------------------------------------------------------------------------
// RAII locks
// ---------------------------------------------------------------------------
struct AdoptLockTag {};
struct DeferLockTag {};
struct TryToLockTag {};

inline constexpr AdoptLockTag adopt_lock{};
inline constexpr DeferLockTag defer_lock{};
inline constexpr TryToLockTag try_to_lock{};

template <typename Lock>
class LockGuard {
public:
    explicit LockGuard(Lock& lock) noexcept : Lock_(&lock) { Lock_->lock(); }
    LockGuard(Lock& lock, AdoptLockTag) noexcept : Lock_(&lock) {}
    ~LockGuard() noexcept {
        if (Lock_ != nullptr) {
            Lock_->unlock();
        }
    }
    LockGuard(const LockGuard&) = delete;
    LockGuard& operator=(const LockGuard&) = delete;

private:
    Lock* Lock_;
};

template <typename Lock>
class UniqueLock {
public:
    constexpr UniqueLock() noexcept : Lock_(nullptr), Owns_(false) {}
    explicit UniqueLock(Lock& lock) noexcept : Lock_(&lock), Owns_(false) {
        Lock_->lock();
        Owns_ = true;
    }
    UniqueLock(Lock& lock, DeferLockTag) noexcept
        : Lock_(&lock), Owns_(false) {}
    UniqueLock(Lock& lock, AdoptLockTag) noexcept
        : Lock_(&lock), Owns_(true) {}
    UniqueLock(Lock& lock, TryToLockTag) noexcept
        : Lock_(&lock), Owns_(lock.try_lock()) {}
    ~UniqueLock() noexcept {
        if (Owns_) {
            Lock_->unlock();
        }
    }
    UniqueLock(const UniqueLock&) = delete;
    UniqueLock& operator=(const UniqueLock&) = delete;
    UniqueLock(UniqueLock&& other) noexcept
        : Lock_(other.Lock_), Owns_(other.Owns_) {
        other.Lock_ = nullptr;
        other.Owns_ = false;
    }
    UniqueLock& operator=(UniqueLock&& other) noexcept {
        if (this != &other) {
            if (Owns_) {
                Lock_->unlock();
            }
            Lock_ = other.Lock_;
            Owns_ = other.Owns_;
            other.Lock_ = nullptr;
            other.Owns_ = false;
        }
        return *this;
    }

    void lock() noexcept {
        if (!Owns_ && Lock_ != nullptr) {
            Lock_->lock();
            Owns_ = true;
        }
    }
    void unlock() noexcept {
        if (Owns_) {
            Lock_->unlock();
            Owns_ = false;
        }
    }
    [[nodiscard]] bool try_lock() noexcept {
        if (Owns_ || Lock_ == nullptr) {
            return false;
        }
        Owns_ = Lock_->try_lock();
        return Owns_;
    }
    [[nodiscard]] bool owns_lock() const noexcept { return Owns_; }
    explicit operator bool() const noexcept { return Owns_; }
    [[nodiscard]] Lock* mutex() const noexcept { return Lock_; }
    [[nodiscard]] Lock* release() noexcept {
        Lock* lock = Lock_;
        Lock_ = nullptr;
        Owns_ = false;
        return lock;
    }

private:
    Lock* Lock_;
    bool Owns_;
};

template <typename Lock>
class SharedLock {
public:
    explicit SharedLock(Lock& lock) noexcept : Lock_(&lock) {
        Lock_->lock_shared();
    }
    ~SharedLock() noexcept {
        if (Lock_ != nullptr) {
            Lock_->unlock_shared();
        }
    }
    SharedLock(const SharedLock&) = delete;
    SharedLock& operator=(const SharedLock&) = delete;

private:
    Lock* Lock_;
};

// ---------------------------------------------------------------------------
// ConditionVariable
// ---------------------------------------------------------------------------
class ConditionVariable {
public:
    FTL_MT_CONSTEXPR ConditionVariable() noexcept
        : Sequence_(0), Waiters_(0) {}
    ConditionVariable(const ConditionVariable&) = delete;
    ConditionVariable& operator=(const ConditionVariable&) = delete;

    void notify_one() noexcept {
        if (Waiters_.load(MemoryOrder::Relaxed) == 0) {
            return;
        }
        Sequence_.fetch_add(1, MemoryOrder::Release);
        WakeAddress(&Sequence_, 1);
    }
    void notify_all() noexcept {
        if (Waiters_.load(MemoryOrder::Relaxed) == 0) {
            return;
        }
        Sequence_.fetch_add(1, MemoryOrder::Release);
        WakeAddress(&Sequence_, 0xFFFFFFFFu);
    }

    void wait(Mutex& mutex) noexcept;
    void wait(UniqueLock<Mutex>& lock) noexcept {
        if (lock.mutex() != nullptr) {
            wait(*lock.mutex());
        }
    }
    template <typename Predicate>
    void wait(Mutex& mutex, Predicate&& predicate) noexcept(
        noexcept(predicate())) {
        while (!predicate()) {
            wait(mutex);
        }
    }
    template <typename Predicate>
    void wait(UniqueLock<Mutex>& lock, Predicate&& predicate) noexcept(
        noexcept(predicate())) {
        while (!predicate()) {
            wait(lock);
        }
    }

private:
    Atomic<Uint32> Sequence_;
    Atomic<Uint32> Waiters_;
};

// ---------------------------------------------------------------------------
// Semaphore
// ---------------------------------------------------------------------------
class Semaphore {
public:
    explicit Semaphore(Uint32 initial = 0) noexcept
        : Count_(initial), Waiters_(0) {}
    Semaphore(const Semaphore&) = delete;
    Semaphore& operator=(const Semaphore&) = delete;

    void acquire() noexcept {
        Uint32 count = Count_.load(MemoryOrder::SeqCst);
        for (;;) {
            if (count == 0) {
                AcquireSlow();
                return;
            }
            if (Count_.compare_exchange_weak(count, count - 1, MemoryOrder::SeqCst,
                                             MemoryOrder::SeqCst)) {
                return;
            }
        }
    }
    [[nodiscard]] bool try_acquire() noexcept {
        Uint32 count = Count_.load(MemoryOrder::Relaxed);
        while (count != 0) {
            if (Count_.compare_exchange_weak(count, count - 1, MemoryOrder::SeqCst,
                                             MemoryOrder::SeqCst)) {
                return true;
            }
        }
        return false;
    }
    void release(Uint32 update = 1) noexcept {
        if (update == 0) {
            return;
        }
        Uint32 old = Count_.load(MemoryOrder::SeqCst);
        Uint32 added = 0;
        for (;;) {
            const Uint32 room = 0xFFFFFFFFu - old;
            added = update < room ? update : room;
            if (added == 0) {
                return;
            }
            if (Count_.compare_exchange_weak(old, old + added,
                                             MemoryOrder::SeqCst,
                                             MemoryOrder::SeqCst)) {
                break;
            }
        }
        if (Waiters_.load(MemoryOrder::SeqCst) != 0) {
            WakeAddress(&Count_, added);
        }
    }

private:
    void AcquireSlow() noexcept;
    Atomic<Uint32> Count_;
    Atomic<Uint32> Waiters_;
};

// ---------------------------------------------------------------------------
// Latch
// ---------------------------------------------------------------------------
class Latch {
public:
    explicit Latch(Uint32 expected) noexcept : Remaining_(expected) {}
    Latch(const Latch&) = delete;
    Latch& operator=(const Latch&) = delete;

    void count_down(Uint32 update = 1) noexcept {
        if (update == 0) {
            return;
        }
        Uint32 old = Remaining_.load(MemoryOrder::Relaxed);
        for (;;) {
            if (old == 0) {
                return;
            }
            const Uint32 dec = update < old ? update : old;
            if (Remaining_.compare_exchange_weak(old, old - dec, MemoryOrder::AcqRel,
                                                 MemoryOrder::Relaxed)) {
                if (old == dec) {
                    WakeAddress(&Remaining_, 0xFFFFFFFFu);
                }
                return;
            }
        }
    }
    void arrive_and_wait(Uint32 update = 1) noexcept {
        if (update != 0) {
            Uint32 old = Remaining_.load(MemoryOrder::Relaxed);
            bool completed = false;
            while (old != 0) {
                const Uint32 dec = update < old ? update : old;
                if (Remaining_.compare_exchange_weak(old, old - dec,
                                                     MemoryOrder::AcqRel,
                                                     MemoryOrder::Relaxed)) {
                    completed = (old == dec);
                    if (completed) {
                        WakeAddress(&Remaining_, 0xFFFFFFFFu);
                    }
                    break;
                }
            }
            if (completed) {
                return;
            }
        }
        for (;;) {
            const Uint32 remaining = Remaining_.load(MemoryOrder::Acquire);
            if (remaining == 0) {
                return;
            }
            WaitAddress(&Remaining_, remaining);
        }
    }
    void wait() const noexcept {
        for (;;) {
            const Uint32 remaining = Remaining_.load(MemoryOrder::Acquire);
            if (remaining == 0) {
                return;
            }
            WaitAddress(&Remaining_, remaining);
        }
    }
    [[nodiscard]] bool try_wait() const noexcept {
        return Remaining_.load(MemoryOrder::Acquire) == 0;
    }

private:
    Atomic<Uint32> Remaining_;
};

// ---------------------------------------------------------------------------
// Barrier
// ---------------------------------------------------------------------------
class Barrier {
public:
    explicit Barrier(Uint32 expected) noexcept
        : Capacity_(expected == 0 ? 1 : expected), Count_(0), Generation_(0) {}
    Barrier(const Barrier&) = delete;
    Barrier& operator=(const Barrier&) = delete;

    void arrive_and_wait() noexcept {
        const Uint32 generation = Generation_.load(MemoryOrder::Acquire);
        const Uint32 old = Count_.fetch_add(1, MemoryOrder::AcqRel);
        if (old + 1 >= Capacity_) {
            Count_.store(0, MemoryOrder::Relaxed);
            Generation_.fetch_add(1, MemoryOrder::Release);
            WakeAddress(&Generation_, 0xFFFFFFFFu);
            return;
        }
        for (;;) {
            const Uint32 current = Generation_.load(MemoryOrder::Acquire);
            if (current != generation) {
                return;
            }
            WaitAddress(&Generation_, generation);
        }
    }

private:
    Uint32 Capacity_;
    Atomic<Uint32> Count_;
    Atomic<Uint32> Generation_;
};

// ---------------------------------------------------------------------------
// OnceFlag / call_once
// ---------------------------------------------------------------------------
class OnceFlag {
public:
    FTL_MT_CONSTEXPR OnceFlag() noexcept : State_(0) {}
    OnceFlag(const OnceFlag&) = delete;
    OnceFlag& operator=(const OnceFlag&) = delete;

private:
    template <typename Function, typename... Args>
    friend void call_once(OnceFlag&, Function&&, Args&&...);
    Atomic<Uint32> State_;
};

template <typename Function, typename... Args>
void call_once(OnceFlag& flag, Function&& function, Args&&... args) {
    for (;;) {
        const Uint32 state = flag.State_.load(MemoryOrder::Acquire);
        if (state == 2) {
            return;
        }
        if (state == 0) {
            Uint32 expected = 0;
            if (flag.State_.compare_exchange_strong(expected, 1, MemoryOrder::Acquire,
                                                    MemoryOrder::Acquire)) {
                function(ftl::Forward<Args>(args)...);
                flag.State_.store(2, MemoryOrder::Release);
                WakeAddress(&flag.State_, 0xFFFFFFFFu);
                return;
            }
        }
        WaitAddress(&flag.State_, 1);
    }
}

// ---------------------------------------------------------------------------
// Allocator surface
// ---------------------------------------------------------------------------
using AllocErrorCode = ftl::AllocErrorCode;
using AllocErrorInfo = ftl::AllocErrorInfo;
using AllocErrorHook = ftl::AllocErrorHook;
using PlatformHooks = ftl::PlatformHooks;

inline void set_alloc_error_hook(AllocErrorHook hook) noexcept {
    ftl::set_alloc_error_hook(hook);
}

inline void set_platform_hooks(const PlatformHooks* hooks) noexcept {
    ftl::set_platform_hooks(hooks);
}

inline constexpr Size kAllocAlignment = ftl::kAllocAlignment;
inline constexpr Size kAllocMaxSmall = ftl::kAllocMaxSmall;

namespace detail {

inline constexpr Size kMtNumClasses = ftl::detail::kNumClasses;
inline constexpr Uint32 kMtLargeClass = ftl::detail::kLargeClass;
inline constexpr Uint32 kMtLocalMax = 512;
inline constexpr Uint32 kMtRefillBatch = 32;
inline constexpr Uint32 kMtLargeCacheMax = 8;
inline constexpr Size kMtLargeCacheBytes = 16u << 20;
inline constexpr Uint32 kMtSegmentMagic = 0x4D545347u;
inline constexpr Size kMtSegmentHeaderSize = 64;
inline constexpr Size kMtSegmentSize = 64 * 1024;
inline constexpr Size kMtSegmentMask = kMtSegmentSize - 1;

struct alignas(16) MtSegment {
    Uint32 Magic;
    Uint32 ClassIndex;
    Uint32 BlockSize;
    Uint32 Capacity;
    Uint64 Pad[6];
};
static_assert(sizeof(MtSegment) == kMtSegmentHeaderSize,
              "MtSegment header layout changed");

struct MtFreeNode {
    MtFreeNode* Next;
};

struct MtLargeHeader;

struct alignas(64) ThreadCache {
    struct ClassSlot {
        MtFreeNode* Head;
        Uint32 Count;
    };
    ClassSlot Classes[kMtNumClasses];
    UintPtr SmallBase;
    MtLargeHeader* LargeCache[kMtLargeCacheMax];
    Uint32 LargeCount;
    Size LargeBytes;
    void Flush() noexcept;
};
static_assert(sizeof(ThreadCache::ClassSlot) <= 16,
              "thread cache slot layout changed");

#if FTL_ALLOC_DEBUG

void* MtDebugAlloc(Size size, Size alignment) noexcept;
void MtDebugDealloc(void* pointer) noexcept;
void* MtDebugRealloc(void* pointer, Size old_size, Size new_size) noexcept;
void* MtDebugReallocInPlace(void* pointer, Size new_size) noexcept;
Size MtDebugUsableSize(const void* pointer) noexcept;
bool MtDebugOwns(const void* pointer) noexcept;
bool MtDebugValidate() noexcept;
void MtDebugReportLeaks() noexcept;

#else

extern thread_local ThreadCache* gThreadCachePtr;
extern ThreadCache gMtRetiredCache;
ThreadCache* InitThreadCache() noexcept;
inline ThreadCache* GetThreadCache() noexcept {
    ThreadCache* cache = gThreadCachePtr;
    if (cache == nullptr) {
        cache = InitThreadCache();
    }
    return cache;
}

void* MtAllocSlow(Uint32 cls) noexcept;

inline void* AllocSmall(Uint32 cls) noexcept {
    ThreadCache::ClassSlot& slot = GetThreadCache()->Classes[cls];
    MtFreeNode* node = slot.Head;
    if (node != nullptr) {
        slot.Head = node->Next;
        --slot.Count;
        return node;
    }
    return MtAllocSlow(cls);
}

extern Atomic<UintPtr> gMtSmallBase;
extern Atomic<Size> gMtSmallExtent;

void* MtAllocSlow(Uint32 cls) noexcept;
void MtFreeOverflow(void* pointer, Uint32 cls) noexcept;
void* MtAllocLarge(Size size, Size alignment) noexcept;
void* MtAllocAligned(Size size, Size alignment) noexcept;
void MtDeallocLarge(void* pointer) noexcept;
void* MtReallocSlow(void* pointer, Size old_size, Size new_size) noexcept;
void* MtReallocInPlaceSlow(void* pointer, Size new_size) noexcept;
Size MtUsableSize(const void* pointer) noexcept;
bool MtOwns(const void* pointer) noexcept;

inline bool ValidateSmallPointer(const void* pointer, UintPtr base, Size extent,
                                 const MtSegment** outSegment,
                                 Uint32* outClass) noexcept {
    const UintPtr address = reinterpret_cast<UintPtr>(pointer);
    if (extent == 0 || address - base >= extent) {
        return false;
    }
    const MtSegment* segment = reinterpret_cast<const MtSegment*>(
        address & ~kMtSegmentMask);
    if (segment->Magic != kMtSegmentMagic) {
        return false;
    }
    const Uint32 cls = segment->ClassIndex;
    if (cls >= kMtNumClasses) {
        return false;
    }
    const Size blockSize = static_cast<Size>(segment->BlockSize);
    if (blockSize == 0 || blockSize != ftl::detail::kClassSizes[cls]) {
        return false;
    }
    const UintPtr segmentAddress = reinterpret_cast<UintPtr>(segment);
    if (address < segmentAddress + kMtSegmentHeaderSize) {
        return false;
    }
    const Size relative =
        static_cast<Size>(address - (segmentAddress + kMtSegmentHeaderSize));
    const Size capacity = static_cast<Size>(segment->Capacity);
    if (capacity == 0 || relative >= capacity * blockSize) {
        return false;
    }
    if ((blockSize & (blockSize - 1)) == 0) {
        if ((relative & (blockSize - 1)) != 0) {
            return false;
        }
    } else if ((relative % blockSize) != 0) {
        return false;
    }
    *outSegment = segment;
    *outClass = cls;
    return true;
}

inline bool ClassifySmall(const void* pointer, ThreadCache* cache,
                          Uint32* outClass) noexcept {
    const Size extent = gMtSmallExtent.load(MemoryOrder::Acquire);
    if (extent == 0) {
        return false;
    }
    UintPtr base = cache->SmallBase;
    if (base == 0) {
        base = gMtSmallBase.load(MemoryOrder::Relaxed);
        if (cache != &gMtRetiredCache) {
            cache->SmallBase = base;
        }
    }
    const MtSegment* segment = nullptr;
    return ValidateSmallPointer(pointer, base, extent, &segment, outClass);
}

inline bool SmallSegment(const void* pointer, const MtSegment** outSegment) noexcept {
    const Size extent = gMtSmallExtent.load(MemoryOrder::Acquire);
    if (extent == 0) {
        return false;
    }
    const UintPtr base = gMtSmallBase.load(MemoryOrder::Relaxed);
    Uint32 cls = 0;
    return ValidateSmallPointer(pointer, base, extent, outSegment, &cls);
}

#endif

} // namespace detail

[[nodiscard]] inline void* alloc(Size size) noexcept {
#if FTL_ALLOC_DEBUG
    return detail::MtDebugAlloc(size, kAllocAlignment);
#else
    const Uint32 cls = ftl::detail::ClassForSize(size);
    if (cls == ftl::detail::kLargeClass) {
        return detail::MtAllocLarge(size, kAllocAlignment);
    }
    return detail::AllocSmall(cls);
#endif
}

[[nodiscard]] inline void* alloc(Size size, Size alignment) noexcept {
#if FTL_ALLOC_DEBUG
    return detail::MtDebugAlloc(size, alignment);
#else
    if (alignment != 0 && bits::IsPowerOfTwo(alignment)) {
        if (alignment <= kAllocAlignment) {
            return alloc(size);
        }
        if (alignment == 32 || alignment == 64) {
            const Uint32 cls = ftl::detail::ClassForAlignedSize(size, alignment);
            if (cls != ftl::detail::kLargeClass) {
                return detail::AllocSmall(cls);
            }
        }
    }
    return detail::MtAllocAligned(size, alignment);
#endif
}

[[nodiscard]] inline void* alloc_zeroed(Size size) noexcept {
#if FTL_ALLOC_DEBUG
    void* pointer = detail::MtDebugAlloc(size, kAllocAlignment);
    if (pointer != nullptr) {
        mem::Zero(pointer, size);
    }
    return pointer;
#else
    void* pointer = alloc(size);
    if (pointer != nullptr) {
        mem::Zero(pointer, size);
    }
    return pointer;
#endif
}

[[nodiscard]] inline void* alloc_zeroed(Size size, Size alignment) noexcept {
#if FTL_ALLOC_DEBUG
    void* pointer = detail::MtDebugAlloc(size, alignment);
    if (pointer != nullptr) {
        mem::Zero(pointer, size);
    }
    return pointer;
#else
    void* pointer = alloc(size, alignment);
    if (pointer != nullptr) {
        mem::Zero(pointer, size);
    }
    return pointer;
#endif
}

inline void dealloc(void* pointer) noexcept {
#if FTL_ALLOC_DEBUG
    detail::MtDebugDealloc(pointer);
#else
    if (pointer == nullptr) {
        return;
    }
    detail::ThreadCache* cache = detail::GetThreadCache();
    Uint32 cls = 0;
    if (detail::ClassifySmall(pointer, cache, &cls)) {
        detail::ThreadCache::ClassSlot& slot = cache->Classes[cls];
        if (slot.Count < detail::kMtLocalMax) {
            detail::MtFreeNode* node = static_cast<detail::MtFreeNode*>(pointer);
            node->Next = slot.Head;
            slot.Head = node;
            ++slot.Count;
            return;
        }
        detail::MtFreeOverflow(pointer, cls);
        return;
    }
    detail::MtDeallocLarge(pointer);
#endif
}

[[nodiscard]] inline void* realloc(void* pointer, Size new_size) noexcept {
#if FTL_ALLOC_DEBUG
    return detail::MtDebugRealloc(pointer, 0, new_size);
#else
    if (pointer == nullptr) {
        return alloc(new_size);
    }
    if (new_size == 0) {
        dealloc(pointer);
        return nullptr;
    }
    const detail::MtSegment* segment = nullptr;
    if (detail::SmallSegment(pointer, &segment)) {
        if (new_size <= static_cast<Size>(segment->BlockSize)) {
            return pointer;
        }
    }
    return detail::MtReallocSlow(pointer, 0, new_size);
#endif
}

[[nodiscard]] inline void* realloc(void* pointer, Size old_size,
                                   Size new_size) noexcept {
#if FTL_ALLOC_DEBUG
    return detail::MtDebugRealloc(pointer, old_size, new_size);
#else
    if (pointer == nullptr) {
        return alloc(new_size);
    }
    if (new_size == 0) {
        dealloc(pointer);
        return nullptr;
    }
    const detail::MtSegment* segment = nullptr;
    if (detail::SmallSegment(pointer, &segment)) {
        if (new_size <= static_cast<Size>(segment->BlockSize)) {
            return pointer;
        }
    }
    return detail::MtReallocSlow(pointer, old_size, new_size);
#endif
}

[[nodiscard]] inline void* realloc_in_place(void* pointer, Size new_size) noexcept {
#if FTL_ALLOC_DEBUG
    return detail::MtDebugReallocInPlace(pointer, new_size);
#else
    if (pointer == nullptr) {
        return new_size != 0 ? alloc(new_size) : nullptr;
    }
    if (new_size == 0) {
        dealloc(pointer);
        return nullptr;
    }
    const detail::MtSegment* segment = nullptr;
    if (detail::SmallSegment(pointer, &segment)) {
        if (new_size <= static_cast<Size>(segment->BlockSize)) {
            return pointer;
        }
    }
    return detail::MtReallocInPlaceSlow(pointer, new_size);
#endif
}

// Live-pointer queries. Release builds reject structurally invalid pointers
// (foreign, interior, misaligned, uncarved) without dereferencing them, but
// free-slot/double-free liveness tracking is only guaranteed in debug builds.
[[nodiscard]] inline Size usable_size(const void* pointer) noexcept {
#if FTL_ALLOC_DEBUG
    return detail::MtDebugUsableSize(pointer);
#else
    return detail::MtUsableSize(pointer);
#endif
}

[[nodiscard]] inline bool owns(const void* pointer) noexcept {
#if FTL_ALLOC_DEBUG
    return detail::MtDebugOwns(pointer);
#else
    return detail::MtOwns(pointer);
#endif
}

[[nodiscard]] inline bool validate() noexcept {
#if FTL_ALLOC_DEBUG
    return detail::MtDebugValidate();
#else
    return true;
#endif
}

inline void report_leaks() noexcept {
#if FTL_ALLOC_DEBUG
    detail::MtDebugReportLeaks();
#endif
}

// ---------------------------------------------------------------------------
// Thread
// ---------------------------------------------------------------------------
namespace detail {

struct ThreadStartup {
    void (*Run)(void*) noexcept;
    void (*Destroy)(void*) noexcept;
    UintPtr Id;
    void* Fn;
};

template <typename Function>
struct ThreadCallable {
    static void Run(void* pointer) noexcept {
        (*static_cast<Function*>(pointer))();
    }
    static void Destroy(void* pointer) noexcept {
        if constexpr (ftl::IsClass<Function>::value ||
                      ftl::IsUnion<Function>::value) {
            static_cast<Function*>(pointer)->~Function();
        } else {
            (void)pointer;
        }
    }
};

UintPtr AllocateThreadId() noexcept;

} // namespace detail

class Thread {
public:
    Thread() noexcept : Native_(0), Id_(0), Joinable_(false) {}
    template <typename Function>
    explicit Thread(Function&& function) noexcept
        : Native_(0), Id_(0), Joinable_(false) {
        using Fn = typename ftl::Decay<Function>::type;
        constexpr Size kAlign =
            alignof(Fn) > alignof(detail::ThreadStartup)
                ? alignof(Fn)
                : alignof(detail::ThreadStartup);
        const Size size = sizeof(detail::ThreadStartup) + kAlign + sizeof(Fn);
        const Size alignment =
            kAlign > kAllocAlignment ? kAlign : kAllocAlignment;
        void* raw = ftl::mt::alloc(size, alignment);
        if (raw == nullptr) {
            return;
        }
        detail::ThreadStartup* startup =
            static_cast<detail::ThreadStartup*>(raw);
        void* fnAddress = reinterpret_cast<void*>(
            bits::AlignUp(reinterpret_cast<UintPtr>(raw) +
                              sizeof(detail::ThreadStartup),
                          alignof(Fn)));
        Fn* fn = ::new (ftl::Place, fnAddress) Fn(ftl::Forward<Function>(function));
        startup->Run = &detail::ThreadCallable<Fn>::Run;
        startup->Destroy = &detail::ThreadCallable<Fn>::Destroy;
        startup->Fn = fn;
        startup->Id = detail::AllocateThreadId();
        Id_ = startup->Id;
        if (!Start(startup)) {
            startup->Destroy(startup->Fn);
            ftl::mt::dealloc(raw);
            Id_ = 0;
            Joinable_ = false;
        }
    }
    ~Thread() noexcept {
        if (!Joinable_) {
            return;
        }
        if (ThisThread::get_id() == Id_) {
            detach();
        } else {
            join();
        }
    }
    Thread(const Thread&) = delete;
    Thread& operator=(const Thread&) = delete;
    Thread(Thread&& other) noexcept
        : Native_(other.Native_), Id_(other.Id_), Joinable_(other.Joinable_) {
        other.Native_ = 0;
        other.Id_ = 0;
        other.Joinable_ = false;
    }
    Thread& operator=(Thread&& other) noexcept {
        if (this != &other) {
            if (Joinable_) {
                join();
            }
            Native_ = other.Native_;
            Id_ = other.Id_;
            Joinable_ = other.Joinable_;
            other.Native_ = 0;
            other.Id_ = 0;
            other.Joinable_ = false;
        }
        return *this;
    }

    [[nodiscard]] bool joinable() const noexcept { return Joinable_; }
    [[nodiscard]] ThreadId get_id() const noexcept { return Id_; }
    void join() noexcept;
    void detach() noexcept;
    [[nodiscard]] static Uint32 hardware_concurrency() noexcept {
        return ThisThread::hardware_concurrency();
    }

private:
    bool Start(detail::ThreadStartup* startup) noexcept;
    UintPtr Native_;
    UintPtr Id_;
    bool Joinable_;
};

} // namespace mt
} // namespace ftl

#undef FTL_MT_CONSTEXPR
