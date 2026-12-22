#pragma once

// Experimental freestanding synchronization, MMIO, and x86_64 port I/O helpers.
// Zero syscalls, zero CRT, zero futex/POSIX dependencies.

#include "../types.hpp"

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

} // namespace portIo

} // namespace ftl::osdev
