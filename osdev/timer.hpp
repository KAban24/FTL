#pragma once

// Freestanding monotonic tick timer, serialized cycle counter, fixed-point
// clockSource (zero-SSE tick->ns scaling), and SMP-safe monotonicClock.
// Zero syscalls, zero CRT.

#include "../types.hpp"
#include "math.hpp"
#include "sync.hpp"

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
#elif defined(__riscv) && (__riscv_xlen == 64) && (defined(__GNUC__) || defined(__clang__))
    Uint64 value = 0;
    __asm__ __volatile__("rdtime %0" : "=r"(value));
    return value;
#else
    return 0;
#endif
}

inline Uint64 readCyclesSerialized() noexcept {
#if defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
    Uint32 lo = 0;
    Uint32 hi = 0;
    __asm__ __volatile__("lfence; rdtsc; lfence" : "=a"(lo), "=d"(hi)::"memory");
    return (static_cast<Uint64>(hi) << 32u) | static_cast<Uint64>(lo);
#elif defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__))
    Uint64 value = 0;
    __asm__ __volatile__("isb; mrs %0, cntvct_el0" : "=r"(value)::"memory");
    return value;
#else
    return readCycles();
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

// Fixed-point tick <-> nanosecond converter (safe without SSE/FPU).
class clockSource {
public:
    static constexpr Uint64 kNsPerSec = 1000000000ULL;
    static constexpr unsigned kShift = 32u;

    constexpr clockSource() noexcept = default;

    void calibrate(Uint64 freqHz) noexcept {
        if (freqHz == 0) {
            freqHz_ = 0;
            nsScale_ = 0;
            tickScale_ = 0;
            return;
        }
        freqHz_ = freqHz;
        nsScale_ = math::mulDivU64(kNsPerSec, 1ULL << kShift, freqHz);
        tickScale_ = math::mulDivU64(freqHz, 1ULL << kShift, kNsPerSec);
    }

    Uint64 freqHz() const noexcept { return freqHz_; }
    bool isCalibrated() const noexcept { return freqHz_ != 0; }

    Uint64 ticksToNs(Uint64 ticks) const noexcept {
        if (nsScale_ == 0) {
            return 0;
        }
#if defined(__SIZEOF_INT128__)
        return static_cast<Uint64>(
            (static_cast<math::u128_t>(ticks) * nsScale_) >> kShift);
#else
        return math::mulDivU64(ticks, kNsPerSec, freqHz_);
#endif
    }

    Uint64 nsToTicks(Uint64 ns) const noexcept {
        if (tickScale_ == 0) {
            return 0;
        }
#if defined(__SIZEOF_INT128__)
        return static_cast<Uint64>(
            (static_cast<math::u128_t>(ns) * tickScale_) >> kShift);
#else
        return math::mulDivU64(ns, freqHz_, kNsPerSec);
#endif
    }

    Uint64 nowNs() const noexcept { return ticksToNs(readCycles()); }

    void spinTicks(Uint64 deltaTicks) const noexcept {
        const Uint64 target = readCycles() + deltaTicks;
        while (static_cast<Int64>(readCycles() - target) < 0) {
            cpuRelax();
        }
    }

    void spinNs(Uint64 ns) const noexcept { spinTicks(nsToTicks(ns)); }

private:
    Uint64 freqHz_ = 0;
    Uint64 nsScale_ = 0;
    Uint64 tickScale_ = 0;
};

// SMP-safe seqlock-backed monotonic uptime clock (zero locks on read path).
class monotonicClock {
public:
    constexpr monotonicClock() noexcept = default;

    void init(Uint64 freqHz, Uint64 baseTicks = 0, Uint64 baseNs = 0) noexcept {
        seq_.writeBegin();
        source_.calibrate(freqHz);
        baseTicks_ = baseTicks;
        baseNs_ = baseNs;
        seq_.writeEnd();
    }

    void advanceTo(Uint64 currentTicks) noexcept {
        seq_.writeBegin();
        if (currentTicks >= baseTicks_) {
            baseNs_ += source_.ticksToNs(currentTicks - baseTicks_);
        }
        baseTicks_ = currentTicks;
        seq_.writeEnd();
    }

    Uint64 nowNs(Uint64 currentTicks) const noexcept {
        Uint64 bTicks = 0;
        Uint64 bNs = 0;
        Uint64 s = 0;
        do {
            s = seq_.readBegin();
            bTicks = baseTicks_;
            bNs = baseNs_;
        } while (seq_.readRetry(s));
        if (currentTicks <= bTicks) {
            return bNs;
        }
        return bNs + source_.ticksToNs(currentTicks - bTicks);
    }

    Uint64 nowNs() const noexcept { return nowNs(readCycles()); }
    Uint64 uptimeMs() const noexcept { return nowNs() / 1000000ULL; }
    Uint64 uptimeSec() const noexcept { return nowNs() / 1000000000ULL; }
    const clockSource& source() const noexcept { return source_; }

private:
    seqlock seq_{};
    clockSource source_{};
    Uint64 baseTicks_ = 0;
    Uint64 baseNs_ = 0;
};

} // namespace ftl::osdev
