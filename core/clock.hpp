#pragma once

// Release core calibrated monotonic clock: serialized hardware counter fast
// path (x86_64/x86 rdtsc, AArch64 cntvct) with an OS monotonic fallback.
// Базовые калиброванные монотонные часы ядра: быстрый путь по аппаратному
// счётчику и фолбэк на системные монотонные часы.

#include "../atomic.hpp"
#include "../sys.hpp"
#include "../types.hpp"

namespace ftl::time {

struct ClockCalibration {
    bool Hardware = false;
    bool Stable = false;
    Uint64 FrequencyHz = 0;
    Uint64 OverheadTicks = 0;
    Uint64 SampleCount = 0;
    Uint64 SpreadPpm = 0;
    Uint64 CalibrationNs = 0;
};

namespace detail {

inline constexpr Uint32 kClockFlagCalibrated = 1u << 0;
inline constexpr Uint32 kClockFlagHardware = 1u << 1;
inline constexpr Uint32 kClockFlagStable = 1u << 2;
inline constexpr Uint32 kClockMaxSamples = 32u;
inline constexpr Uint32 kClockScaleShift = 40u;

inline void ClockCpuRelax() noexcept {
#if (defined(__GNUC__) || defined(__clang__)) && \
    (defined(__x86_64__) || defined(__i386__))
    __asm__ __volatile__("pause" ::: "memory");
#elif (defined(__GNUC__) || defined(__clang__)) && \
    (defined(__aarch64__) || defined(__arm64__))
    __asm__ __volatile__("yield" ::: "memory");
#elif defined(__GNUC__) || defined(__clang__)
    __asm__ __volatile__("" ::: "memory");
#endif
}

inline Uint64 ClockMulDivU64(Uint64 value, Uint64 numerator,
                             Uint64 denominator) noexcept {
    if (denominator == 0u) {
        return 0u;
    }
#if defined(__SIZEOF_INT128__)
    __extension__ typedef unsigned __int128 U128;
    return static_cast<Uint64>((static_cast<U128>(value) * numerator) /
                               denominator);
#else
    const Uint64 quotient = value / denominator;
    const Uint64 remainder = value % denominator;
    return quotient * numerator +
           static_cast<Uint64>(
               (static_cast<double>(remainder) * static_cast<double>(numerator)) /
               static_cast<double>(denominator));
#endif
}

inline Uint64 ClockRawMonotonicNs() noexcept {
#if defined(_WIN32)
    LARGE_INTEGER counter{};
    LARGE_INTEGER frequency{};
    if (::QueryPerformanceFrequency(&frequency) == 0 ||
        frequency.QuadPart <= 0 ||
        ::QueryPerformanceCounter(&counter) == 0) {
        return 0u;
    }
    const Uint64 frequencyHz = static_cast<Uint64>(frequency.QuadPart);
    const Uint64 count = static_cast<Uint64>(counter.QuadPart);
    return ClockMulDivU64(count, 1000000000ull, frequencyHz);
#else
    ftl::sys::Timespec timestamp{};
    const long result =
        ftl::sys::ClockGettimeRaw(ftl::sys::ClockMonotonic, &timestamp);
    if (result >= 0 && timestamp.Seconds >= 0 &&
        timestamp.Nanoseconds >= 0) {
        const Uint64 seconds = static_cast<Uint64>(timestamp.Seconds);
        const Uint64 nanos = static_cast<Uint64>(timestamp.Nanoseconds);
        const Uint64 maximum = ~static_cast<Uint64>(0);
        if (seconds > (maximum - nanos) / 1000000000ull) {
            return maximum;
        }
        return seconds * 1000000000ull + nanos;
    }
    const Int64 fallback = ftl::sys::MonotonicNs();
    return fallback > 0 ? static_cast<Uint64>(fallback) : 0u;
#endif
}

inline bool CompileTimeHardwareCounter() noexcept {
#if defined(FTL_SYS_FREESTANDING)
    return false;
#elif (defined(__GNUC__) || defined(__clang__)) && \
    (defined(__x86_64__) || defined(__i386__) || \
     defined(__aarch64__) || defined(__arm64__))
    return true;
#else
    return false;
#endif
}

inline Uint64 ReadHardwareSerialized() noexcept {
#if (defined(__GNUC__) || defined(__clang__)) && \
    (defined(__x86_64__) || defined(__i386__))
    Uint32 lo = 0;
    Uint32 hi = 0;
    __asm__ __volatile__("lfence\n\trdtsc\n\tlfence"
                         : "=a"(lo), "=d"(hi)
                         :
                         : "memory");
    return (static_cast<Uint64>(hi) << 32u) | static_cast<Uint64>(lo);
#elif (defined(__GNUC__) || defined(__clang__)) && \
    (defined(__aarch64__) || defined(__arm64__))
    Uint64 value = 0;
    __asm__ __volatile__("isb\n\tmrs %0, cntvct_el0"
                         : "=r"(value)
                         :
                         : "memory");
    return value;
#else
    return 0u;
#endif
}

inline Uint64 ReadHardwareFast() noexcept {
#if (defined(__GNUC__) || defined(__clang__)) && \
    (defined(__x86_64__) || defined(__i386__))
    Uint32 lo = 0;
    Uint32 hi = 0;
    __asm__ __volatile__("rdtsc" : "=a"(lo), "=d"(hi) :: "memory");
    return (static_cast<Uint64>(hi) << 32u) | static_cast<Uint64>(lo);
#elif (defined(__GNUC__) || defined(__clang__)) && \
    (defined(__aarch64__) || defined(__arm64__))
    Uint64 value = 0;
    __asm__ __volatile__("mrs %0, cntvct_el0"
                         : "=r"(value)
                         :
                         : "memory");
    return value;
#else
    return ReadHardwareSerialized();
#endif
}

inline void BusyWaitUntilSteadyNs(Uint64 targetNs) noexcept {
    while (ClockRawMonotonicNs() < targetNs) {
        ClockCpuRelax();
    }
}

inline void SortRates(double* rates, Uint32 count) noexcept {
    for (Uint32 i = 1u; i < count; ++i) {
        const double value = rates[i];
        Uint32 j = i;
        while (j > 0u && rates[j - 1u] > value) {
            rates[j] = rates[j - 1u];
            --j;
        }
        rates[j] = value;
    }
}

inline Uint64 ComputeScale(Uint64 frequencyHz) noexcept {
    if (frequencyHz < 1000u || frequencyHz > 1000000000000ull) {
        return 0u;
    }
#if defined(__SIZEOF_INT128__)
    __extension__ typedef unsigned __int128 U128;
    const U128 numerator =
        static_cast<U128>(1000000000ull) << kClockScaleShift;
    const U128 scale = numerator / static_cast<U128>(frequencyHz);
    const Uint64 maximum = ~static_cast<Uint64>(0);
    if (scale == 0u || scale > static_cast<U128>(maximum)) {
        return 0u;
    }
    return static_cast<Uint64>(scale);
#else
    return 0u;
#endif
}

inline Uint64 TicksToNsScaled(Uint64 ticks, Uint64 scale,
                              Uint64 frequencyHz) noexcept {
#if defined(__SIZEOF_INT128__)
    if (scale != 0u) {
        __extension__ typedef unsigned __int128 U128;
        return static_cast<Uint64>(
            (static_cast<U128>(ticks) * scale) >> kClockScaleShift);
    }
#else
    (void)scale;
#endif
    return ClockMulDivU64(ticks, 1000000000ull, frequencyHz);
}

} // namespace detail

// Lazy calibrated monotonic clock. The hardware counter epoch differs from
// CLOCK_MONOTONIC; only relative durations are mapped. Until calibration
// completes, every read uses the OS monotonic fallback.
// Лениво калибруемые монотонные часы; переносятся только интервалы.
class Clock {
public:
    static Clock& Instance() noexcept {
        static Clock instance;
        return instance;
    }

    bool Calibrate(Uint32 rounds = 5u,
                   Uint32 intervalMicros = 1000u) noexcept {
        Lock();
        const bool result = CalibrateLocked(rounds, intervalMicros);
        Unlock();
        return result;
    }

    void EnsureCalibrated() const noexcept {
        if ((Flags_.Load(MemoryOrder::Acquire) &
             detail::kClockFlagCalibrated) != 0u) {
            return;
        }
        Lock();
        if ((Flags_.Load(MemoryOrder::Relaxed) &
             detail::kClockFlagCalibrated) == 0u) {
            (void)CalibrateLocked(5u, 1000u);
        }
        Unlock();
    }

    bool IsCalibrated() const noexcept {
        return (Flags_.Load(MemoryOrder::Acquire) &
                detail::kClockFlagCalibrated) != 0u;
    }

    bool HasHardwareCounter() const noexcept {
        EnsureCalibrated();
        return (Flags_.Load(MemoryOrder::Acquire) &
                detail::kClockFlagHardware) != 0u;
    }

    Uint64 FrequencyHz() const noexcept {
        EnsureCalibrated();
        return FrequencyHz_.Load(MemoryOrder::Acquire);
    }

    Uint64 OverheadTicks() const noexcept {
        EnsureCalibrated();
        return OverheadTicks_.Load(MemoryOrder::Acquire);
    }

    ClockCalibration Info() const noexcept {
        EnsureCalibrated();
        const Uint32 flags = Flags_.Load(MemoryOrder::Acquire);
        ClockCalibration result{};
        result.Hardware = (flags & detail::kClockFlagHardware) != 0u;
        result.Stable = (flags & detail::kClockFlagStable) != 0u;
        result.FrequencyHz = FrequencyHz_.Load(MemoryOrder::Acquire);
        result.OverheadTicks = OverheadTicks_.Load(MemoryOrder::Acquire);
        result.SampleCount = SampleCount_.Load(MemoryOrder::Acquire);
        result.SpreadPpm = SpreadPpm_.Load(MemoryOrder::Acquire);
        result.CalibrationNs = CalibrationNs_.Load(MemoryOrder::Acquire);
        return result;
    }

    Uint64 NowTicks() const noexcept {
        Uint32 flags = Flags_.Load(MemoryOrder::Acquire);
        if ((flags & detail::kClockFlagCalibrated) == 0u) {
            EnsureCalibrated();
            flags = Flags_.Load(MemoryOrder::Acquire);
        }
        if ((flags & detail::kClockFlagHardware) != 0u) {
            return detail::ReadHardwareSerialized();
        }
        return detail::ClockRawMonotonicNs();
    }

    Uint64 NowNs() const noexcept {
        Uint32 flags = Flags_.Load(MemoryOrder::Acquire);
        if ((flags & detail::kClockFlagCalibrated) == 0u) {
            EnsureCalibrated();
            flags = Flags_.Load(MemoryOrder::Acquire);
        }
        if ((flags & detail::kClockFlagHardware) != 0u) {
            const Uint64 scale = Scale_.Load(MemoryOrder::Relaxed);
            const Uint64 ticks = detail::ReadHardwareSerialized();
            if (scale != 0u) {
                return detail::TicksToNsScaled(ticks, scale, 0u);
            }
            return detail::TicksToNsScaled(
                ticks, 0u, FrequencyHz_.Load(MemoryOrder::Relaxed));
        }
        return detail::ClockRawMonotonicNs();
    }

    Uint64 MappedNowNs() const noexcept {
        Uint64 scale = 0u;
        Uint64 offset = 0u;
        if (!ReadFastState(scale, offset)) [[unlikely]] {
            return MappedNowSlow();
        }
        const Uint64 ticks = detail::ReadHardwareFast();
        return detail::TicksToNsScaled(ticks, scale, 0u) + offset;
    }

    Uint64 TicksToNs(Uint64 ticks) const noexcept {
        EnsureCalibrated();
        const Uint32 flags = Flags_.Load(MemoryOrder::Acquire);
        if ((flags & detail::kClockFlagHardware) != 0u) {
            return detail::TicksToNsScaled(
                ticks, Scale_.Load(MemoryOrder::Relaxed),
                FrequencyHz_.Load(MemoryOrder::Relaxed));
        }
        return ticks;
    }

    Uint64 NsToTicks(Uint64 nanoseconds) const noexcept {
        EnsureCalibrated();
        const Uint32 flags = Flags_.Load(MemoryOrder::Acquire);
        if ((flags & detail::kClockFlagHardware) != 0u) {
            return detail::ClockMulDivU64(
                nanoseconds, FrequencyHz_.Load(MemoryOrder::Relaxed),
                1000000000ull);
        }
        return nanoseconds;
    }

    double TicksToSeconds(Uint64 ticks) const noexcept {
        EnsureCalibrated();
        const Uint32 flags = Flags_.Load(MemoryOrder::Acquire);
        if ((flags & detail::kClockFlagHardware) != 0u) {
            const Uint64 frequency =
                FrequencyHz_.Load(MemoryOrder::Relaxed);
            if (frequency == 0u) {
                return 0.0;
            }
            return static_cast<double>(ticks) /
                   static_cast<double>(frequency);
        }
        return static_cast<double>(ticks) / 1.0e9;
    }

    Uint64 NsSince(Uint64 startTicks) const noexcept {
        const Uint64 now = NowTicks();
        if (now >= startTicks) {
            return TicksToNs(now - startTicks);
        }
        return TicksToNs(~static_cast<Uint64>(0) - startTicks + 1u + now);
    }

    double SecondsSince(Uint64 startTicks) const noexcept {
        const Uint64 now = NowTicks();
        const Uint64 delta =
            now >= startTicks
                ? now - startTicks
                : ~static_cast<Uint64>(0) - startTicks + 1u + now;
        return TicksToSeconds(delta);
    }

    Uint64 RawTickScale(Uint64& outFreq) const noexcept {
        for (Uint32 attempt = 0u; attempt < 64u; ++attempt) {
            const Uint64 generation = Generation_.Load(MemoryOrder::Acquire);
            if ((generation & 1u) != 0u) {
                detail::ClockCpuRelax();
                continue;
            }
            const Uint64 candidateScale = Scale_.Load(MemoryOrder::Relaxed);
            const Uint64 candidateFreq =
                FrequencyHz_.Load(MemoryOrder::Relaxed);
            if (Generation_.Load(MemoryOrder::Acquire) != generation) {
                continue;
            }
            if (candidateScale == 0u || candidateFreq == 0u) {
                return 0u;
            }
            outFreq = candidateFreq;
            return candidateScale;
        }
        return 0u;
    }

    static Uint64 ReadFastTicks() noexcept {
        return detail::ReadHardwareFast();
    }

private:
    Clock() noexcept = default;

    bool ReadFastState(Uint64& scale, Uint64& offset) const noexcept {
        for (Uint32 attempt = 0u; attempt < 64u; ++attempt) {
            const Uint64 generation = Generation_.Load(MemoryOrder::Acquire);
            if ((generation & 1u) != 0u) {
                detail::ClockCpuRelax();
                continue;
            }
            const Uint64 candidateScale = Scale_.Load(MemoryOrder::Relaxed);
            const Uint64 candidateOffset =
                EpochOffset_.Load(MemoryOrder::Relaxed);
            if (Generation_.Load(MemoryOrder::Acquire) != generation) {
                continue;
            }
            if (candidateScale == 0u) {
                return false;
            }
            scale = candidateScale;
            offset = candidateOffset;
            return true;
        }
        return false;
    }

#if defined(__GNUC__) || defined(__clang__)
    __attribute__((noinline))
#endif
    Uint64 MappedNowSlow() const noexcept {
        Uint32 flags = Flags_.Load(MemoryOrder::Acquire);
        if ((flags & detail::kClockFlagCalibrated) == 0u) {
            EnsureCalibrated();
            flags = Flags_.Load(MemoryOrder::Acquire);
        }
        if ((flags & (detail::kClockFlagHardware |
                      detail::kClockFlagStable)) ==
            (detail::kClockFlagHardware | detail::kClockFlagStable)) {
            Uint64 scale = 0u;
            Uint64 offset = 0u;
            if (ReadFastState(scale, offset)) {
                const Uint64 ticks = detail::ReadHardwareFast();
                return detail::TicksToNsScaled(ticks, scale, 0u) + offset;
            }
        }
        return detail::ClockRawMonotonicNs();
    }

    bool CalibrateLocked(Uint32 rounds,
                         Uint32 intervalMicros) const noexcept {
        const Uint64 startSteadyNs = detail::ClockRawMonotonicNs();
        if (!detail::CompileTimeHardwareCounter()) {
            const Uint64 endSteadyNs = detail::ClockRawMonotonicNs();
            const Uint64 elapsedNs =
                endSteadyNs > startSteadyNs ? endSteadyNs - startSteadyNs
                                            : 0u;
            FrequencyHz_.Store(1000000000ull, MemoryOrder::Relaxed);
            OverheadTicks_.Store(0u, MemoryOrder::Relaxed);
            CalibrationNs_.Store(elapsedNs > 0u ? elapsedNs : 1u,
                                 MemoryOrder::Relaxed);
            SpreadPpm_.Store(0u, MemoryOrder::Relaxed);
            SampleCount_.Store(1u, MemoryOrder::Relaxed);
            Scale_.Store(0u, MemoryOrder::Relaxed);
            Flags_.Store(detail::kClockFlagCalibrated |
                             detail::kClockFlagStable,
                         MemoryOrder::Release);
            return true;
        }

        if (rounds == 0u) {
            rounds = 1u;
        }
        if (rounds > detail::kClockMaxSamples) {
            rounds = detail::kClockMaxSamples;
        }
        if (intervalMicros == 0u) {
            intervalMicros = 1u;
        }

        Uint64 overhead = ~static_cast<Uint64>(0);
        for (Uint32 i = 0u; i < 16u; ++i) {
            const Uint64 a = detail::ReadHardwareSerialized();
            const Uint64 b = detail::ReadHardwareSerialized();
            const Uint64 delta = b > a ? b - a : 0u;
            if (delta < overhead) {
                overhead = delta;
            }
        }
        if (overhead == ~static_cast<Uint64>(0)) {
            overhead = 0u;
        }

        const Uint64 intervalNs =
            static_cast<Uint64>(intervalMicros) * 1000ull;
        double rates[detail::kClockMaxSamples];
        Uint32 count = 0u;
        for (Uint32 i = 0u; i < rounds; ++i) {
            const Uint64 startRaw = detail::ClockRawMonotonicNs();
            const Uint64 c0 = detail::ReadHardwareSerialized();
            const Uint64 afterStart = detail::ClockRawMonotonicNs();
            detail::BusyWaitUntilSteadyNs(afterStart + intervalNs);
            const Uint64 beforeEnd = detail::ClockRawMonotonicNs();
            const Uint64 c1 = detail::ReadHardwareSerialized();
            const Uint64 endRaw = detail::ClockRawMonotonicNs();
            const Uint64 deltaCycles = c1 > c0 ? c1 - c0 : 0u;
            const Uint64 startMid =
                startRaw + (afterStart > startRaw ? (afterStart - startRaw) / 2u : 0u);
            const Uint64 endMid =
                beforeEnd + (endRaw > beforeEnd ? (endRaw - beforeEnd) / 2u : 0u);
            const Uint64 elapsedNs = endMid > startMid ? endMid - startMid : 0u;
            if (deltaCycles > overhead && elapsedNs > 0u) {
                const double rate =
                    static_cast<double>(deltaCycles) * 1.0e9 /
                    static_cast<double>(elapsedNs);
                if (rate > 1000.0 && rate < 1.0e12) {
                    rates[count++] = rate;
                }
            }
        }

        const Uint64 endCalibrationNs = detail::ClockRawMonotonicNs();
        const Uint64 calibrationElapsedNs =
            endCalibrationNs > startSteadyNs
                ? endCalibrationNs - startSteadyNs
                : 0u;

        Uint64 frequency = 0u;
        Uint64 spreadPpm = 0u;
        bool stable = false;
        if (count != 0u) {
            detail::SortRates(rates, count);
            const double median = rates[count / 2u];
            frequency = median >= 1.0 && median < 1.0e13
                            ? static_cast<Uint64>(median + 0.5)
                            : 0u;
            if (count >= 3u && rates[0] > 0.0) {
                const double spread =
                    (rates[count - 1u] - rates[0]) / rates[0];
                spreadPpm =
                    spread > 0.0
                        ? static_cast<Uint64>(spread * 1.0e6 + 0.5)
                        : 0u;
                stable = spread <= 0.02;
            } else {
                stable = frequency != 0u;
            }
        }

        if (frequency == 0u) {
            FrequencyHz_.Store(1000000000ull, MemoryOrder::Relaxed);
            OverheadTicks_.Store(overhead, MemoryOrder::Relaxed);
            CalibrationNs_.Store(calibrationElapsedNs,
                                 MemoryOrder::Relaxed);
            SpreadPpm_.Store(spreadPpm, MemoryOrder::Relaxed);
            SampleCount_.Store(count, MemoryOrder::Relaxed);
            const Uint64 failureGeneration =
                Generation_.Load(MemoryOrder::Relaxed);
            Generation_.Store(failureGeneration + 1u, MemoryOrder::Release);
            Scale_.Store(0u, MemoryOrder::Relaxed);
            Flags_.Store(detail::kClockFlagCalibrated |
                             detail::kClockFlagStable,
                         MemoryOrder::Release);
            Generation_.Store(failureGeneration + 2u, MemoryOrder::Release);
            return false;
        }

        const Uint64 frequencyScale = detail::ComputeScale(frequency);
        const Uint64 generation = Generation_.Load(MemoryOrder::Relaxed);
        Generation_.Store(generation + 1u, MemoryOrder::Release);
        FrequencyHz_.Store(frequency, MemoryOrder::Relaxed);
        OverheadTicks_.Store(overhead, MemoryOrder::Relaxed);
        CalibrationNs_.Store(calibrationElapsedNs, MemoryOrder::Relaxed);
        SpreadPpm_.Store(spreadPpm, MemoryOrder::Relaxed);
        SampleCount_.Store(count, MemoryOrder::Relaxed);
        if (frequencyScale != 0u && stable) {
            const Uint64 rawBefore = detail::ClockRawMonotonicNs();
            const Uint64 tickAnchor = detail::ReadHardwareSerialized();
            const Uint64 rawAfter = detail::ClockRawMonotonicNs();
            const Uint64 rawAnchor = rawBefore +
                (rawAfter > rawBefore ? (rawAfter - rawBefore) / 2u : 0u);
            const Uint64 fastAnchor = detail::TicksToNsScaled(
                tickAnchor, frequencyScale, frequency);
            Uint64 newOffset = rawAnchor - fastAnchor;
            const Uint64 oldScale = Scale_.Load(MemoryOrder::Relaxed);
            const Uint64 oldOffset = EpochOffset_.Load(MemoryOrder::Relaxed);
            if (oldScale != 0u) {
                const Uint64 oldMapped =
                    detail::TicksToNsScaled(tickAnchor, oldScale, 0u) +
                    oldOffset;
                const Uint64 desired =
                    oldMapped > rawAnchor ? oldMapped : rawAnchor;
                newOffset = desired - fastAnchor;
            }
            EpochOffset_.Store(newOffset, MemoryOrder::Relaxed);
            Scale_.Store(frequencyScale, MemoryOrder::Relaxed);
        } else {
            EpochOffset_.Store(0u, MemoryOrder::Relaxed);
            Scale_.Store(0u, MemoryOrder::Relaxed);
        }
        Flags_.Store(detail::kClockFlagCalibrated |
                         detail::kClockFlagHardware |
                         (stable ? detail::kClockFlagStable : 0u),
                     MemoryOrder::Release);
        Generation_.Store(generation + 2u, MemoryOrder::Release);
        return true;
    }

    void Lock() const noexcept {
        Uint32 expected = 0u;
        if (Lock_.CompareExchangeWeak(expected, 1u, MemoryOrder::Acquire,
                                      MemoryOrder::Relaxed)) {
            return;
        }
        Uint32 delay = 64u;
        for (;;) {
            while (Lock_.Load(MemoryOrder::Relaxed) != 0u) {
                for (Uint32 i = 0u; i < delay; ++i) {
                    detail::ClockCpuRelax();
                }
                if (delay < 4096u) {
                    delay <<= 1u;
                }
            }
            expected = 0u;
            if (Lock_.CompareExchangeWeak(expected, 1u,
                                          MemoryOrder::Acquire,
                                          MemoryOrder::Relaxed)) {
                return;
            }
        }
    }

    void Unlock() const noexcept {
        Lock_.Store(0u, MemoryOrder::Release);
    }

    mutable ftl::Atomic<Uint32> Lock_{0u};
    mutable ftl::Atomic<Uint32> Flags_{0u};
    mutable ftl::Atomic<Uint64> FrequencyHz_{0u};
    mutable ftl::Atomic<Uint64> OverheadTicks_{0u};
    mutable ftl::Atomic<Uint64> CalibrationNs_{0u};
    mutable ftl::Atomic<Uint64> SpreadPpm_{0u};
    mutable ftl::Atomic<Uint64> Scale_{0u};
    mutable ftl::Atomic<Uint64> EpochOffset_{0u};
    mutable ftl::Atomic<Uint64> Generation_{0u};
    mutable ftl::Atomic<Uint32> SampleCount_{0u};
};

inline Uint64 MonotonicNowNs() noexcept {
    return Clock::Instance().MappedNowNs();
}

inline Clock& FastClock() noexcept {
    return Clock::Instance();
}

inline void EnsureFastClock() noexcept {
    Clock::Instance().EnsureCalibrated();
}

inline Uint64 FastNowTicks() noexcept {
    return Clock::Instance().NowTicks();
}

// Calibrated hardware clock mapped to the monotonic epoch via one anchor at
// calibration; falls back to the raw OS monotonic clock. Uses the lock-free
// seqlock + unserialized counter fast path (no syscall, no lfence stall).
// Калиброванные аппаратные часы, привязанные к эпохе monotonic одним якорем;
// быстрый путь — seqlock + rdtsc без syscall и без тормоза lfence.
inline Uint64 FastNowNs() noexcept {
    return Clock::Instance().MappedNowNs();
}

} // namespace ftl::time
