#pragma once

// FTL OSDev Configuration, Defines, Architecture Detection & CPU Hooks.
// 100% freestanding: zero CRT, zero syscalls, zero exceptions, zero RTTI.

#include "../types.hpp"

// Core freestanding / kernel defines.
#ifndef FTL_OSDEV
#define FTL_OSDEV 1
#endif

#ifndef FTL_FREESTANDING
#define FTL_FREESTANDING 1
#endif

#ifndef FTL_KERNEL_MODE
#define FTL_KERNEL_MODE 1
#endif

#ifndef FTL_NO_TLS
#define FTL_NO_TLS 1
#endif

#ifndef FTL_NO_CRT
#define FTL_NO_CRT 1
#endif

#ifndef FTL_NO_EXCEPTIONS
#define FTL_NO_EXCEPTIONS 1
#endif

#ifndef FTL_NO_RTTI
#define FTL_NO_RTTI 1
#endif

// Architecture detection.
#if defined(__x86_64__) || defined(_M_X64)
#define FTL_OSDEV_ARCH_X86_64 1
#define FTL_OSDEV_ARCH_NAME "x86_64"
#elif defined(__i386__) || defined(_M_IX86)
#define FTL_OSDEV_ARCH_I386 1
#define FTL_OSDEV_ARCH_NAME "i386"
#elif defined(__aarch64__) || defined(_M_ARM64)
#define FTL_OSDEV_ARCH_AARCH64 1
#define FTL_OSDEV_ARCH_NAME "aarch64"
#elif defined(__riscv) && (__riscv_xlen == 64)
#define FTL_OSDEV_ARCH_RISCV64 1
#define FTL_OSDEV_ARCH_NAME "riscv64"
#else
#define FTL_OSDEV_ARCH_UNKNOWN 1
#define FTL_OSDEV_ARCH_NAME "unknown"
#endif

// Compiler detection & attributes.
#if defined(__GNUC__) || defined(__clang__)
#define FTL_OSDEV_ALWAYS_INLINE inline __attribute__((always_inline))
#define FTL_OSDEV_NOINLINE __attribute__((noinline))
#define FTL_OSDEV_LIKELY(x) __builtin_expect(!!(x), 1)
#define FTL_OSDEV_UNLIKELY(x) __builtin_expect(!!(x), 0)
#define FTL_OSDEV_PACKED __attribute__((packed))
#define FTL_OSDEV_ALIGN(n) __attribute__((aligned(n)))
#define FTL_OSDEV_SECTION(name) __attribute__((section(name)))
#define FTL_OSDEV_USED __attribute__((used))
#define FTL_OSDEV_NORETURN __attribute__((noreturn))
#define FTL_OSDEV_WEAK __attribute__((weak))
#else
#define FTL_OSDEV_ALWAYS_INLINE inline
#define FTL_OSDEV_NOINLINE
#define FTL_OSDEV_LIKELY(x) (x)
#define FTL_OSDEV_UNLIKELY(x) (x)
#define FTL_OSDEV_PACKED
#define FTL_OSDEV_ALIGN(n) alignas(n)
#define FTL_OSDEV_SECTION(name)
#define FTL_OSDEV_USED
#define FTL_OSDEV_NORETURN [[noreturn]]
#define FTL_OSDEV_WEAK
#endif

#ifndef FTL_OSDEV_CACHELINE_SIZE
#define FTL_OSDEV_CACHELINE_SIZE 64u
#endif

// Compile-time safety flag: set FTL_OSDEV_ALLOW_PRIVILEGED_OPS=0 when running
// unit tests in usermode so CLI/STI/HLT are safely no-ops.
#ifndef FTL_OSDEV_ALLOW_PRIVILEGED_OPS
#if defined(__STDC_HOSTED__) && (__STDC_HOSTED__ == 1)
#define FTL_OSDEV_ALLOW_PRIVILEGED_OPS 0
#else
#define FTL_OSDEV_ALLOW_PRIVILEGED_OPS 1
#endif
#endif

namespace ftl::osdev {

// Standard memory geometry constants.
inline constexpr Size kCacheLineSize = FTL_OSDEV_CACHELINE_SIZE;
inline constexpr Size kPageShift = 12u;
inline constexpr Size kPageSize = static_cast<Size>(1u) << kPageShift;
inline constexpr Size kPageMask = kPageSize - 1u;
inline constexpr Size kHugePage2M = static_cast<Size>(2u) * 1024u * 1024u;
inline constexpr Size kHugePage1G = static_cast<Size>(1024u) * 1024u * 1024u;

constexpr bool isPowerOf2(Size value) noexcept {
    return value != 0 && (value & (value - 1u)) == 0;
}

constexpr Size alignUp(Size value, Size alignment) noexcept {
    if (alignment <= 1u) {
        return value;
    }
    if (isPowerOf2(alignment)) {
        const Size mask = alignment - 1u;
        const Size rem = value & mask;
        return rem == 0 ? value : (value + (alignment - rem));
    }
    const Size rem = value % alignment;
    return rem == 0 ? value : (value + (alignment - rem));
}

constexpr Size alignDown(Size value, Size alignment) noexcept {
    if (alignment <= 1u) {
        return value;
    }
    if (isPowerOf2(alignment)) {
        return value & ~(alignment - 1u);
    }
    return value - (value % alignment);
}

constexpr bool isAligned(Size value, Size alignment) noexcept {
    if (alignment <= 1u) {
        return true;
    }
    return isPowerOf2(alignment) ? ((value & (alignment - 1u)) == 0)
                                 : ((value % alignment) == 0);
}

// Memory & compiler barriers (safe in both kernel and hosted usermode tests).
FTL_OSDEV_ALWAYS_INLINE void compilerBarrier() noexcept {
#if defined(__GNUC__) || defined(__clang__)
    __asm__ __volatile__("" ::: "memory");
#endif
}

FTL_OSDEV_ALWAYS_INLINE void memoryBarrier() noexcept {
#if defined(__GNUC__) || defined(__clang__)
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
#endif
}

FTL_OSDEV_ALWAYS_INLINE void acquireBarrier() noexcept {
#if defined(__GNUC__) || defined(__clang__)
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
#endif
}

FTL_OSDEV_ALWAYS_INLINE void releaseBarrier() noexcept {
#if defined(__GNUC__) || defined(__clang__)
    __atomic_thread_fence(__ATOMIC_RELEASE);
#endif
}

// Privileged CPU control helpers (auto no-op in hosted builds unless
// FTL_OSDEV_ALLOW_PRIVILEGED_OPS=1).
FTL_OSDEV_ALWAYS_INLINE void haltOnce() noexcept {
#if FTL_OSDEV_ALLOW_PRIVILEGED_OPS
#if defined(FTL_OSDEV_ARCH_X86_64) || defined(FTL_OSDEV_ARCH_I386)
    __asm__ __volatile__("hlt" ::: "memory");
#elif defined(FTL_OSDEV_ARCH_AARCH64) || defined(FTL_OSDEV_ARCH_RISCV64)
    __asm__ __volatile__("wfi" ::: "memory");
#endif
#else
    compilerBarrier();
#endif
}

FTL_OSDEV_ALWAYS_INLINE void interruptsDisable() noexcept {
#if FTL_OSDEV_ALLOW_PRIVILEGED_OPS
#if defined(FTL_OSDEV_ARCH_X86_64) || defined(FTL_OSDEV_ARCH_I386)
    __asm__ __volatile__("cli" ::: "memory");
#elif defined(FTL_OSDEV_ARCH_AARCH64)
    __asm__ __volatile__("msr daifset, #2" ::: "memory");
#elif defined(FTL_OSDEV_ARCH_RISCV64)
    __asm__ __volatile__("csrc sstatus, %0" ::"r"(static_cast<Uint64>(1u << 1u)) : "memory");
#endif
#endif
}

FTL_OSDEV_ALWAYS_INLINE void interruptsEnable() noexcept {
#if FTL_OSDEV_ALLOW_PRIVILEGED_OPS
#if defined(FTL_OSDEV_ARCH_X86_64) || defined(FTL_OSDEV_ARCH_I386)
    __asm__ __volatile__("sti" ::: "memory");
#elif defined(FTL_OSDEV_ARCH_AARCH64)
    __asm__ __volatile__("msr daifclr, #2" ::: "memory");
#elif defined(FTL_OSDEV_ARCH_RISCV64)
    __asm__ __volatile__("csrs sstatus, %0" ::"r"(static_cast<Uint64>(1u << 1u)) : "memory");
#endif
#endif
}

FTL_OSDEV_ALWAYS_INLINE Uint64 interruptsSaveAndDisable() noexcept {
#if FTL_OSDEV_ALLOW_PRIVILEGED_OPS
#if defined(FTL_OSDEV_ARCH_X86_64)
    Uint64 flags = 0;
    __asm__ __volatile__("pushfq; popq %0; cli" : "=r"(flags)::"memory");
    return flags;
#elif defined(FTL_OSDEV_ARCH_I386)
    Uint32 flags = 0;
    __asm__ __volatile__("pushfl; popl %0; cli" : "=r"(flags)::"memory");
    return flags;
#elif defined(FTL_OSDEV_ARCH_AARCH64)
    Uint64 flags = 0;
    __asm__ __volatile__("mrs %0, daif; msr daifset, #2" : "=r"(flags)::"memory");
    return flags;
#elif defined(FTL_OSDEV_ARCH_RISCV64)
    Uint64 flags = 0;
    __asm__ __volatile__("csrrci %0, sstatus, 2" : "=r"(flags)::"memory");
    return flags;
#else
    return 0;
#endif
#else
    return 0;
#endif
}

FTL_OSDEV_ALWAYS_INLINE void interruptsRestore(Uint64 flags) noexcept {
#if FTL_OSDEV_ALLOW_PRIVILEGED_OPS
#if defined(FTL_OSDEV_ARCH_X86_64)
    if ((flags & (1ULL << 9u)) != 0) {
        __asm__ __volatile__("sti" ::: "memory");
    }
#elif defined(FTL_OSDEV_ARCH_I386)
    if ((flags & (1ULL << 9u)) != 0) {
        __asm__ __volatile__("sti" ::: "memory");
    }
#elif defined(FTL_OSDEV_ARCH_AARCH64)
    __asm__ __volatile__("msr daif, %0" ::"r"(flags) : "memory");
#elif defined(FTL_OSDEV_ARCH_RISCV64)
    if ((flags & 2ULL) != 0) {
        __asm__ __volatile__("csrs sstatus, 2" ::: "memory");
    }
#else
    (void)flags;
#endif
#else
    (void)flags;
#endif
}

// Freestanding kernel panic hook.
using panicHandlerFn = void (*)(const char* message, const char* file,
                                Uint32 line) noexcept;

namespace detail {
inline panicHandlerFn& panicHandlerSlot() noexcept {
    static panicHandlerFn slot = nullptr;
    return slot;
}
} // namespace detail

inline void setPanicHandler(panicHandlerFn fn) noexcept {
    detail::panicHandlerSlot() = fn;
}

FTL_OSDEV_NORETURN inline void haltForever() noexcept {
    interruptsDisable();
    for (;;) {
        haltOnce();
    }
}

FTL_OSDEV_NORETURN inline void panic(const char* message,
                                     const char* file = "",
                                     Uint32 line = 0) noexcept {
    panicHandlerFn fn = detail::panicHandlerSlot();
    if (fn != nullptr) {
        fn(message, file, line);
    }
    haltForever();
}

} // namespace ftl::osdev

#ifndef FTL_OSDEV_PANIC
#define FTL_OSDEV_PANIC(msg) \
    ::ftl::osdev::panic((msg), __FILE__, static_cast<::ftl::Uint32>(__LINE__))
#endif

#ifndef FTL_OSDEV_ASSERT
#define FTL_OSDEV_ASSERT(cond, msg) \
    do {                            \
        if (FTL_OSDEV_UNLIKELY(!(cond))) { \
            FTL_OSDEV_PANIC(msg);   \
        }                           \
    } while (0)
#endif
