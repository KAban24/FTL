#pragma once

// Experimental freestanding monotonic tick timer and cycle counter helpers.
// Zero syscalls, zero CRT.

#include "../types.hpp"

namespace ftl::osdev {

inline Uint64 readCycles() noexcept {
#if defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
    Uint32 lo = 0;
    Uint32 hi = 0;
    __asm__ __volatile__("rdtsc" : "=a"(lo), "=d"(hi));
    return (static_cast<Uint64>(hi) << 32u) | static_cast<Uint64>(lo);
#elif defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__))
    Uint64 value = 0;
    __asm__ __volatile__("mrs %0, cntvct_el0" : "=r"(value));
    return value;
#else
    return 0;
#endif
}

class tickTimer {
public:
    constexpr tickTimer() noexcept = default;

    void reset(Uint64 startTicks = 0) noexcept { ticks_ = startTicks; }
    void advance(Uint64 delta = 1) noexcept { ticks_ += delta; }
    Uint64 now() const noexcept { return ticks_; }

    Uint64 deadline(Uint64 delta) const noexcept { return ticks_ + delta; }

    bool expired(Uint64 targetDeadline) const noexcept {
        return static_cast<Int64>(ticks_ - targetDeadline) >= 0;
    }

    Uint64 elapsed(Uint64 startTicks) const noexcept {
        return ticks_ - startTicks;
    }

private:
    Uint64 ticks_ = 0;
};

} // namespace ftl::osdev
