#pragma once

// Freestanding synchronization, SMP multithreading primitives, MMIO, and port I/O.
// Zero syscalls, zero CRT, zero futex/POSIX dependencies.

#include "../types.hpp"
#include "config.hpp"

namespace ftl::osdev {

inline void cpuRelax() noexcept {
#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__)
#if defined(__GNUC__) || defined(__clang__)
    __asm__ __volatile__("pause" ::: "memory");
#endif
#elif defined(__aarch64__)
#if defined(__GNUC__) || defined(__clang__)
    __asm__ __volatile__("yield" ::: "memory");
#endif
#endif
}

// Memory ordering enum matching C++20 without <atomic>.
enum class memOrder : int {
    relaxed = __ATOMIC_RELAXED,
    acquire = __ATOMIC_ACQUIRE,
    release = __ATOMIC_RELEASE,
    acqRel = __ATOMIC_ACQ_REL,
    seqCst = __ATOMIC_SEQ_CST
};

// Minimal freestanding atomic<T> wrapper built directly on compiler builtins.
template <typename T>
class atomic {
public:
    constexpr atomic() noexcept = default;
    constexpr explicit atomic(T initial) noexcept : value_(initial) {}
    atomic(const atomic&) = delete;
    atomic& operator=(const atomic&) = delete;

    T load(memOrder order = memOrder::seqCst) const noexcept {
        return __atomic_load_n(&value_, static_cast<int>(order));
    }

    void store(T val, memOrder order = memOrder::seqCst) noexcept {
        __atomic_store_n(&value_, val, static_cast<int>(order));
    }

    T exchange(T val, memOrder order = memOrder::acqRel) noexcept {
        return __atomic_exchange_n(&value_, val, static_cast<int>(order));
    }

    bool compareExchangeWeak(T& expected, T desired,
                             memOrder success = memOrder::acqRel,
                             memOrder failure = memOrder::acquire) noexcept {
        return __atomic_compare_exchange_n(
            &value_, &expected, desired, true, static_cast<int>(success),
            static_cast<int>(failure));
    }

    bool compareExchangeStrong(T& expected, T desired,
                               memOrder success = memOrder::acqRel,
                               memOrder failure = memOrder::acquire) noexcept {
        return __atomic_compare_exchange_n(
            &value_, &expected, desired, false, static_cast<int>(success),
            static_cast<int>(failure));
    }

    T fetchAdd(T delta, memOrder order = memOrder::acqRel) noexcept {
        return __atomic_fetch_add(&value_, delta, static_cast<int>(order));
    }

    T fetchSub(T delta, memOrder order = memOrder::acqRel) noexcept {
        return __atomic_fetch_sub(&value_, delta, static_cast<int>(order));
    }

    T fetchOr(T mask, memOrder order = memOrder::acqRel) noexcept {
        return __atomic_fetch_or(&value_, mask, static_cast<int>(order));
    }

    T fetchAnd(T mask, memOrder order = memOrder::acqRel) noexcept {
        return __atomic_fetch_and(&value_, mask, static_cast<int>(order));
    }

    T fetchXor(T mask, memOrder order = memOrder::acqRel) noexcept {
        return __atomic_fetch_xor(&value_, mask, static_cast<int>(order));
    }

private:
    T value_{};
};

// Test-and-test-and-set spinlock (low cache-line bouncing).
class spinlock {
public:
    constexpr spinlock() noexcept = default;
    spinlock(const spinlock&) = delete;
    spinlock& operator=(const spinlock&) = delete;

    bool tryLock() noexcept {
#if defined(__GNUC__) || defined(__clang__)
        return !__atomic_test_and_set(&locked_, __ATOMIC_ACQUIRE);
#else
        if (locked_) {
            return false;
        }
        locked_ = true;
        return true;
#endif
    }

    void lock() noexcept {
        while (!tryLock()) {
            while (isLocked()) {
                cpuRelax();
            }
        }
    }

    void unlock() noexcept {
#if defined(__GNUC__) || defined(__clang__)
        __atomic_clear(&locked_, __ATOMIC_RELEASE);
#else
        locked_ = false;
#endif
    }

    bool isLocked() const noexcept {
#if defined(__GNUC__) || defined(__clang__)
        return __atomic_load_n(&locked_, __ATOMIC_RELAXED);
#else
        return locked_;
#endif
    }

private:
    bool locked_ = false;
};

class lockGuard {
public:
    explicit lockGuard(spinlock& target) noexcept : lock_(target) {
        lock_.lock();
    }
    ~lockGuard() noexcept { lock_.unlock(); }
    lockGuard(const lockGuard&) = delete;
    lockGuard& operator=(const lockGuard&) = delete;

private:
    spinlock& lock_;
};

// IRQ-safe spinlock: saves & disables local interrupts before acquiring.
class irqSpinlock {
public:
    constexpr irqSpinlock() noexcept = default;
    irqSpinlock(const irqSpinlock&) = delete;
    irqSpinlock& operator=(const irqSpinlock&) = delete;

    Uint64 lock() noexcept {
        const Uint64 flags = interruptsSaveAndDisable();
        lock_.lock();
        return flags;
    }

    void unlock(Uint64 savedFlags) noexcept {
        lock_.unlock();
        interruptsRestore(savedFlags);
    }

    bool isLocked() const noexcept { return lock_.isLocked(); }

private:
    spinlock lock_;
};

class irqLockGuard {
public:
    explicit irqLockGuard(irqSpinlock& target) noexcept
        : lock_(target), flags_(lock_.lock()) {}
    ~irqLockGuard() noexcept { lock_.unlock(flags_); }
    irqLockGuard(const irqLockGuard&) = delete;
    irqLockGuard& operator=(const irqLockGuard&) = delete;

private:
    irqSpinlock& lock_;
    Uint64 flags_;
};

// Fair FIFO ticket spinlock for SMP scalability.
class ticketLock {
public:
    constexpr ticketLock() noexcept = default;
    ticketLock(const ticketLock&) = delete;
    ticketLock& operator=(const ticketLock&) = delete;

    void lock() noexcept {
        const Uint32 myTicket = next_.fetchAdd(1u, memOrder::relaxed);
        while (serving_.load(memOrder::acquire) != myTicket) {
            cpuRelax();
        }
    }

    bool tryLock() noexcept {
        Uint32 expected = serving_.load(memOrder::relaxed);
        if (next_.load(memOrder::relaxed) != expected) {
            return false;
        }
        return next_.compareExchangeStrong(expected, expected + 1u,
                                           memOrder::acquire, memOrder::relaxed);
    }

    void unlock() noexcept {
        const Uint32 cur = serving_.load(memOrder::relaxed);
        serving_.store(cur + 1u, memOrder::release);
    }

private:
    atomic<Uint32> next_{0u};
    atomic<Uint32> serving_{0u};
};

// Compact readers-writer spinlock (bit 31 = writer active, bits 0..30 = readers).
class rwSpinlock {
public:
    constexpr rwSpinlock() noexcept = default;
    rwSpinlock(const rwSpinlock&) = delete;
    rwSpinlock& operator=(const rwSpinlock&) = delete;

    bool tryLockRead() noexcept {
        Uint32 cur = state_.load(memOrder::relaxed);
        if ((cur & kWriterBit) != 0) {
            return false;
        }
        return state_.compareExchangeWeak(cur, cur + 1u, memOrder::acquire,
                                          memOrder::relaxed);
    }

    void lockRead() noexcept {
        for (;;) {
            Uint32 cur = state_.load(memOrder::relaxed);
            if ((cur & kWriterBit) == 0 &&
                state_.compareExchangeWeak(cur, cur + 1u, memOrder::acquire,
                                           memOrder::relaxed)) {
                return;
            }
            cpuRelax();
        }
    }

    void unlockRead() noexcept { state_.fetchSub(1u, memOrder::release); }

    bool tryLockWrite() noexcept {
        Uint32 expected = 0u;
        return state_.compareExchangeStrong(expected, kWriterBit,
                                            memOrder::acquire, memOrder::relaxed);
    }

    void lockWrite() noexcept {
        for (;;) {
            Uint32 expected = 0u;
            if (state_.compareExchangeWeak(expected, kWriterBit,
                                           memOrder::acquire, memOrder::relaxed)) {
                return;
            }
            cpuRelax();
        }
    }

    void unlockWrite() noexcept { state_.store(0u, memOrder::release); }

private:
    static constexpr Uint32 kWriterBit = 0x80000000u;
    atomic<Uint32> state_{0u};
};

// Lock-free single-writer, multi-reader seqlock (perfect for kernel clocks/stats).
class seqlock {
public:
    constexpr seqlock() noexcept = default;
    seqlock(const seqlock&) = delete;
    seqlock& operator=(const seqlock&) = delete;

    void writeBegin() noexcept {
        const Uint64 s = seq_.load(memOrder::relaxed);
        seq_.store(s + 1u, memOrder::release);
        acquireBarrier();
    }

    void writeEnd() noexcept {
        const Uint64 s = seq_.load(memOrder::relaxed);
        seq_.store(s + 1u, memOrder::release);
    }

    Uint64 readBegin() const noexcept {
        for (;;) {
            const Uint64 s = seq_.load(memOrder::acquire);
            if ((s & 1u) == 0) {
                return s;
            }
            cpuRelax();
        }
    }

    bool readRetry(Uint64 startSeq) const noexcept {
        acquireBarrier();
        return seq_.load(memOrder::relaxed) != startSeq;
    }

private:
    atomic<Uint64> seq_{0u};
};

// Freestanding callOnce without CRT / __cxa_guard.
class onceFlag {
public:
    constexpr onceFlag() noexcept = default;
    onceFlag(const onceFlag&) = delete;
    onceFlag& operator=(const onceFlag&) = delete;

    template <typename Fn>
    void call(Fn&& fn) noexcept {
        if (state_.load(memOrder::acquire) == 2u) {
            return;
        }
        Uint32 expected = 0u;
        if (state_.compareExchangeStrong(expected, 1u, memOrder::acquire,
                                         memOrder::relaxed)) {
            fn();
            state_.store(2u, memOrder::release);
            return;
        }
        while (state_.load(memOrder::acquire) != 2u) {
            cpuRelax();
        }
    }

private:
    atomic<Uint32> state_{0u};
};

// SMP spinning barrier for bringing up AP cores / synchronized phases.
class barrier {
public:
    constexpr barrier() noexcept = default;
    explicit barrier(Uint32 count) noexcept : threshold_(count) {}

    void init(Uint32 count) noexcept {
        threshold_ = count;
        arrived_.store(0u, memOrder::relaxed);
        generation_.store(0u, memOrder::relaxed);
    }

    void wait() noexcept {
        if (threshold_ <= 1u) {
            return;
        }
        const Uint32 gen = generation_.load(memOrder::acquire);
        const Uint32 pos = arrived_.fetchAdd(1u, memOrder::acqRel) + 1u;
        if (pos == threshold_) {
            arrived_.store(0u, memOrder::relaxed);
            generation_.store(gen + 1u, memOrder::release);
        } else {
            while (generation_.load(memOrder::acquire) == gen) {
                cpuRelax();
            }
        }
    }

private:
    Uint32 threshold_ = 1u;
    atomic<Uint32> arrived_{0u};
    atomic<Uint32> generation_{0u};
};

// Lock-free Single-Producer Single-Consumer ring buffer (IRQ-safe IPC queue).
template <typename T, Size CapacityPow2>
class spscRing {
public:
    static_assert(CapacityPow2 >= 2 && isPowerOf2(CapacityPow2),
                  "spscRing capacity must be a power of 2 >= 2");

    constexpr spscRing() noexcept = default;

    bool push(const T& item) noexcept {
        const Size h = head_.load(memOrder::relaxed);
        const Size next = (h + 1u) & kMask;
        if (next == tail_.load(memOrder::acquire)) {
            return false; // Full.
        }
        buf_[h] = item;
        head_.store(next, memOrder::release);
        return true;
    }

    bool pop(T& out) noexcept {
        const Size t = tail_.load(memOrder::relaxed);
        if (t == head_.load(memOrder::acquire)) {
            return false; // Empty.
        }
        out = buf_[t];
        tail_.store((t + 1u) & kMask, memOrder::release);
        return true;
    }

    bool empty() const noexcept {
        return tail_.load(memOrder::acquire) == head_.load(memOrder::acquire);
    }

    Size size() const noexcept {
        const Size h = head_.load(memOrder::acquire);
        const Size t = tail_.load(memOrder::acquire);
        return (h - t) & kMask;
    }

    static constexpr Size capacity() noexcept { return CapacityPow2 - 1u; }

private:
    static constexpr Size kMask = CapacityPow2 - 1u;
    T buf_[CapacityPow2]{};
    alignas(FTL_OSDEV_CACHELINE_SIZE) atomic<Size> head_{0u};
    alignas(FTL_OSDEV_CACHELINE_SIZE) atomic<Size> tail_{0u};
};

namespace mmio {

inline Uint8 read8(UintPtr addr) noexcept {
    return *reinterpret_cast<volatile const Uint8*>(addr);
}
inline Uint16 read16(UintPtr addr) noexcept {
    return *reinterpret_cast<volatile const Uint16*>(addr);
}
inline Uint32 read32(UintPtr addr) noexcept {
    return *reinterpret_cast<volatile const Uint32*>(addr);
}
inline Uint64 read64(UintPtr addr) noexcept {
    return *reinterpret_cast<volatile const Uint64*>(addr);
}

inline void write8(UintPtr addr, Uint8 value) noexcept {
    *reinterpret_cast<volatile Uint8*>(addr) = value;
}
inline void write16(UintPtr addr, Uint16 value) noexcept {
    *reinterpret_cast<volatile Uint16*>(addr) = value;
}
inline void write32(UintPtr addr, Uint32 value) noexcept {
    *reinterpret_cast<volatile Uint32*>(addr) = value;
}
inline void write64(UintPtr addr, Uint64 value) noexcept {
    *reinterpret_cast<volatile Uint64*>(addr) = value;
}

} // namespace mmio

namespace portIo {

inline void out8(Uint16 port, Uint8 value) noexcept {
#if defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
    __asm__ __volatile__("outb %0, %1" : : "a"(value), "Nd"(port));
#else
    (void)port;
    (void)value;
#endif
}

inline Uint8 in8(Uint16 port) noexcept {
#if defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
    Uint8 value = 0;
    __asm__ __volatile__("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
#else
    (void)port;
    return 0;
#endif
}

inline void out16(Uint16 port, Uint16 value) noexcept {
#if defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
    __asm__ __volatile__("outw %0, %1" : : "a"(value), "Nd"(port));
#else
    (void)port;
    (void)value;
#endif
}

inline Uint16 in16(Uint16 port) noexcept {
#if defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
    Uint16 value = 0;
    __asm__ __volatile__("inw %1, %0" : "=a"(value) : "Nd"(port));
    return value;
#else
    (void)port;
    return 0;
#endif
}

inline void out32(Uint16 port, Uint32 value) noexcept {
#if defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
    __asm__ __volatile__("outl %0, %1" : : "a"(value), "Nd"(port));
#else
    (void)port;
    (void)value;
#endif
}

inline Uint32 in32(Uint16 port) noexcept {
#if defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
    Uint32 value = 0;
    __asm__ __volatile__("inl %1, %0" : "=a"(value) : "Nd"(port));
    return value;
#else
    (void)port;
    return 0;
#endif
}

inline void ioWait() noexcept { out8(0x80u, 0u); }

} // namespace portIo

} // namespace ftl::osdev
