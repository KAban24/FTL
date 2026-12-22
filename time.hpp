#pragma once

// Monotonic time helpers and accurate/economical hybrid sleeps.
// Монотонные часы и точный экономный гибридный сон.

#include "core/clock.hpp"
#include "sys.hpp"
#include "types.hpp"

#if defined(_WIN32)
#include "mt.hpp"
#endif

namespace ftl::time {

inline constexpr Uint64 SaturatingAdd(Uint64 left, Uint64 right) noexcept {
    const Uint64 maximum = ~static_cast<Uint64>(0);
    return right > maximum - left ? maximum : left + right;
}

inline constexpr Uint64 SaturatingMultiply(Uint64 value,
                                           Uint64 factor) noexcept {
    const Uint64 maximum = ~static_cast<Uint64>(0);
    if (value == 0u || factor == 0u) {
        return 0u;
    }
    return value > maximum / factor ? maximum : value * factor;
}

inline constexpr Uint64 MicrosToNanos(Uint64 microseconds) noexcept {
    return SaturatingMultiply(microseconds, 1000ull);
}

inline constexpr Uint64 MillisToNanos(Uint64 milliseconds) noexcept {
    return SaturatingMultiply(milliseconds, 1000000ull);
}

inline constexpr Uint64 SecondsToNanos(Uint64 seconds) noexcept {
    return SaturatingMultiply(seconds, 1000000000ull);
}

// Tuning for HybridSleep: kernel waits until the final SpinMarginNs window,
// then user-space spinning. Within that window, while remaining time exceeds
// YieldAfterNs the thread yields (sched_yield) between pauses; the tail spins
// with CPU pause only (tiny sleeps never yield). CoarseMarginNs adds extra lead
// before the spin window.
// Настройка гибридного сна: ядро ждёт до последнего окна SpinMarginNs, затем
// вращение. Пока остаток больше YieldAfterNs — yield между pause; хвост — pause.
// CoarseMarginNs — дополнительный запас до окна вращения.
struct SleepParams {
    Uint64 SpinMarginNs = 65000ull;
    Uint64 YieldAfterNs = 20000ull;
    Uint64 CoarseMarginNs = 0ull;
};

inline constexpr SleepParams DefaultSleepParams() noexcept {
    return SleepParams{};
}

struct SleepReport {
    Uint64 RequestedNs = 0;
    Uint64 ActualNs = 0;
    Uint64 OvershootNs = 0;
    bool Completed = false;
};

namespace detail {

inline void CpuRelax() noexcept {
#if (defined(__GNUC__) || defined(__clang__)) && \
    (defined(__x86_64__) || defined(__i386__))
    __asm__ __volatile__("pause" ::: "memory");
#elif (defined(__GNUC__) || defined(__clang__)) && \
    (defined(__aarch64__) || defined(__arm__))
    __asm__ __volatile__("yield" ::: "memory");
#elif defined(__GNUC__) || defined(__clang__)
    __asm__ __volatile__("" ::: "memory");
#endif
}

// Monotonic raw clock in nanoseconds, immune to wall-clock changes.
// Сырые монотонные часы в наносекундах, не зависящие от системного времени.
inline Uint64 MonotonicNowNs() noexcept {
    return ::ftl::time::MonotonicNowNs();
}

inline bool SleepRelativeUntil(Uint64 targetNs) noexcept {
#if defined(_WIN32)
    for (;;) {
        const Uint64 now = MonotonicNowNs();
        if (now >= targetNs) {
            return true;
        }
        ftl::mt::ThisThread::sleep_for(targetNs - now);
        if (MonotonicNowNs() >= targetNs) {
            return true;
        }
    }
#else
    for (;;) {
        const Uint64 now = MonotonicNowNs();
        if (now >= targetNs) {
            return true;
        }
        const Uint64 remaining = targetNs - now;
        ftl::sys::Timespec request{};
        request.Seconds = static_cast<Int64>(remaining / 1000000000ull);
        request.Nanoseconds = static_cast<Int64>(remaining % 1000000000ull);
        const long result = ftl::sys::NanosleepRaw(&request, nullptr);
        if (result == 0) {
            continue;
        }
        if (result == -ftl::sys::EINTR) {
            continue;
        }
        return false;
    }
#endif
}

// Absolute clock_nanosleep on Linux x86_64/aarch64 with EINTR retry; falls
// back to relative nanosleep where the raw absolute syscall is unavailable.
// Абсолютный clock_nanosleep с повтором при EINTR и относительный фолбэк.
inline bool SleepAbsoluteUntil(Uint64 targetNs) noexcept {
#if defined(_WIN32)
    return SleepRelativeUntil(targetNs);
#elif defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
    constexpr long kTimerAbstime = 1;
    for (;;) {
        if (MonotonicNowNs() >= targetNs) {
            return true;
        }
        ftl::sys::Timespec request{};
        request.Seconds = static_cast<Int64>(targetNs / 1000000000ull);
        request.Nanoseconds = static_cast<Int64>(targetNs % 1000000000ull);
#if defined(__x86_64__)
        const long raw = ftl::sys::RawSyscall(
            230, ftl::sys::ClockMonotonic, kTimerAbstime,
            static_cast<long>(reinterpret_cast<IntPtr>(&request)), 0);
#else
        const long raw = ftl::sys::RawSyscall(
            115, ftl::sys::ClockMonotonic, kTimerAbstime,
            static_cast<long>(reinterpret_cast<IntPtr>(&request)), 0);
#endif
        if (raw == 0) {
            if (MonotonicNowNs() >= targetNs) {
                return true;
            }
            continue;
        }
        if (raw == -ftl::sys::EINTR) {
            continue;
        }
        return SleepRelativeUntil(targetNs);
    }
#else
    return SleepRelativeUntil(targetNs);
#endif
}

inline constexpr Uint64 kTinyYieldFloorNs = 5000ull;

// Fast calibrated monotonic clock (TSC/rdtsc on x86_64) used for spin loops.
// Its epoch differs from CLOCK_MONOTONIC; only relative durations are mapped.
// Быстрые калиброванные монотонные часы (TSC/rdtsc) для циклов ожидания;
// эпоха отличается от CLOCK_MONOTONIC, переносятся только интервалы.
inline Uint64 FastNowNs() noexcept {
    return ::ftl::time::FastNowNs();
}

// Spins without OS clock syscalls until fastDeadlineNs. Yields only in the
// middle band when remaining time exceeds both YieldAfterNs and a tiny floor,
// so 100 ns-style sleeps just execute CPU pause.
// Вращение без системных вызовов часов; yield только при заметном остатке.
inline void SpinUntilFast(Uint64 fastDeadlineNs,
                          const SleepParams& params) noexcept {
    Uint64 freq = 0u;
    const Uint64 scale = ::ftl::time::Clock::Instance().RawTickScale(freq);
    if (scale != 0u && freq != 0u) {
        const Uint64 fastNow = FastNowNs();
        if (fastNow >= fastDeadlineNs) {
            return;
        }
        const Uint64 remNs = fastDeadlineNs - fastNow;
        const Uint64 remTicks =
            ClockMulDivU64(remNs, freq, 1000000000ull);
        const Uint64 startTick = ::ftl::time::Clock::ReadFastTicks();
        const Uint64 endTick = SaturatingAdd(startTick, remTicks);
        const Uint64 yieldFloorNs =
            params.YieldAfterNs > kTinyYieldFloorNs
                ? params.YieldAfterNs
                : kTinyYieldFloorNs;
        const Uint64 yieldFloorTicks =
            ClockMulDivU64(yieldFloorNs, freq, 1000000000ull);
        for (;;) {
            const Uint64 tick = ::ftl::time::Clock::ReadFastTicks();
            if (tick >= endTick) {
                return;
            }
            if (endTick - tick > yieldFloorTicks) {
                CpuRelax();
                ftl::sys::YieldThread();
            } else {
                CpuRelax();
            }
        }
    }
    for (;;) {
        const Uint64 now = FastNowNs();
        if (now >= fastDeadlineNs) {
            return;
        }
        const Uint64 remaining = fastDeadlineNs - now;
        if (remaining > params.YieldAfterNs &&
            remaining > kTinyYieldFloorNs) {
            CpuRelax();
            ftl::sys::YieldThread();
        } else {
            CpuRelax();
        }
    }
}

} // namespace detail

// Current monotonic clock value in nanoseconds. Uses the calibrated hardware
// counter mapped to the monotonic epoch when available, with raw OS clock fallback.
// Текущее значение монотонных часов в наносекундах.
namespace now {
inline Uint64 nano() noexcept {
    return detail::MonotonicNowNs();
}
} // namespace now

inline Uint64 now_ns() noexcept {
    return now::nano();
}

inline SleepReport HybridSleepForReport(
    Uint64 nanoseconds,
    const SleepParams& params = DefaultSleepParams()) noexcept {
    SleepReport report{};
    report.RequestedNs = nanoseconds;
    if (nanoseconds == 0u) {
        report.Completed = true;
        return report;
    }
    const Uint64 spinMargin = params.SpinMarginNs;
    const Uint64 guard =
        SaturatingAdd(spinMargin, params.CoarseMarginNs);
    if (spinMargin != 0u && nanoseconds <= guard) {
        // Short relative sleep: pure fast-clock spin, no OS clock syscalls.
        // Короткий сон: вращение по быстрым часам без вызовов часов ОС.
        const Uint64 fastStart = detail::FastNowNs();
        const Uint64 fastDeadline = SaturatingAdd(fastStart, nanoseconds);
        detail::SpinUntilFast(fastDeadline, params);
        const Uint64 fastEnd = detail::FastNowNs();
        report.ActualNs =
            fastEnd >= fastStart ? fastEnd - fastStart : 0u;
        report.OvershootNs =
            fastEnd > fastDeadline ? fastEnd - fastDeadline : 0u;
        report.Completed = fastEnd >= fastDeadline;
        return report;
    }
    const Uint64 rawStart = detail::MonotonicNowNs();
    const Uint64 rawDeadline = SaturatingAdd(rawStart, nanoseconds);
    if (spinMargin == 0u) {
        (void)detail::SleepAbsoluteUntil(rawDeadline);
    } else {
        const Uint64 coarseTarget = rawDeadline - guard;
        if (coarseTarget > rawStart) {
            (void)detail::SleepAbsoluteUntil(coarseTarget);
        }
        // Re-anchor a fresh relative spin deadline after the raw clock read;
        // reading the fast clock afterwards cannot end before rawDeadline.
        // Свежая привязка интервала вращения после чтения сырых часов.
        const Uint64 rawNow = detail::MonotonicNowNs();
        if (rawNow < rawDeadline) {
            const Uint64 fastNow = detail::FastNowNs();
            detail::SpinUntilFast(
                SaturatingAdd(fastNow, rawDeadline - rawNow), params);
        }
    }
    Uint64 rawEnd = detail::MonotonicNowNs();
    while (rawEnd < rawDeadline) {
        detail::CpuRelax();
        rawEnd = detail::MonotonicNowNs();
    }
    report.Completed = true;
    report.ActualNs = rawEnd >= rawStart ? rawEnd - rawStart : 0u;
    report.OvershootNs =
        rawEnd > rawDeadline ? rawEnd - rawDeadline : 0u;
    return report;
}

inline SleepReport HybridSleepUntilReport(
    Uint64 deadlineNs,
    const SleepParams& params = DefaultSleepParams()) noexcept {
    SleepReport report{};
    const Uint64 rawStart = detail::MonotonicNowNs();
    if (deadlineNs <= rawStart) {
        report.Completed = true;
        return report;
    }
    const Uint64 requested = deadlineNs - rawStart;
    report.RequestedNs = requested;
    const Uint64 spinMargin = params.SpinMarginNs;
    const Uint64 guard =
        SaturatingAdd(spinMargin, params.CoarseMarginNs);
    if (spinMargin == 0u) {
        (void)detail::SleepAbsoluteUntil(deadlineNs);
    } else if (requested > guard) {
        const Uint64 coarseTarget = deadlineNs - guard;
        if (coarseTarget > rawStart) {
            (void)detail::SleepAbsoluteUntil(coarseTarget);
        }
        const Uint64 rawNow = detail::MonotonicNowNs();
        if (rawNow < deadlineNs) {
            const Uint64 fastNow = detail::FastNowNs();
            detail::SpinUntilFast(
                SaturatingAdd(fastNow, deadlineNs - rawNow), params);
        }
    } else {
        const Uint64 fastNow = detail::FastNowNs();
        detail::SpinUntilFast(SaturatingAdd(fastNow, requested), params);
    }
    Uint64 rawEnd = detail::MonotonicNowNs();
    while (rawEnd < deadlineNs) {
        detail::CpuRelax();
        rawEnd = detail::MonotonicNowNs();
    }
    report.Completed = true;
    report.ActualNs = rawEnd >= rawStart ? rawEnd - rawStart : 0u;
    report.OvershootNs = rawEnd > deadlineNs ? rawEnd - deadlineNs : 0u;
    return report;
}

inline bool HybridSleepFor(
    Uint64 nanoseconds,
    const SleepParams& params = DefaultSleepParams()) noexcept {
    return HybridSleepForReport(nanoseconds, params).Completed;
}

inline bool HybridSleepUntil(
    Uint64 deadlineNs,
    const SleepParams& params = DefaultSleepParams()) noexcept {
    return HybridSleepUntilReport(deadlineNs, params).Completed;
}

namespace sleep {

using ::ftl::time::DefaultSleepParams;
using ::ftl::time::HybridSleepFor;
using ::ftl::time::HybridSleepForReport;
using ::ftl::time::HybridSleepUntil;
using ::ftl::time::HybridSleepUntilReport;
using ::ftl::time::SleepParams;
using ::ftl::time::SleepReport;

// Adaptive hybrid sleep: coarse absolute wait plus precise spin tail. Tiny
// durations spin; zero is an immediate no-op.
// Адаптивный гибридный сон; ноль — немедленный no-op.
inline void nano(Uint64 nanoseconds) noexcept {
    if (nanoseconds == 0u) {
        return;
    }
    (void)HybridSleepForReport(nanoseconds, DefaultSleepParams());
}

inline void micro(Uint64 microseconds) noexcept {
    if (microseconds == 0u) {
        return;
    }
    nano(MicrosToNanos(microseconds));
}

inline void milli(Uint64 milliseconds) noexcept {
    if (milliseconds == 0u) {
        return;
    }
    nano(MillisToNanos(milliseconds));
}

inline void seconds(Uint64 wholeSeconds) noexcept {
    if (wholeSeconds == 0u) {
        return;
    }
    nano(SecondsToNanos(wholeSeconds));
}

inline void zero() noexcept {}

// Absolute monotonic deadline (not a relative duration).
// Абсолютный монотонный дедлайн (не относительная длительность).
inline void until(Uint64 monotonicDeadlineNs) noexcept {
    (void)HybridSleepUntilReport(monotonicDeadlineNs, DefaultSleepParams());
}

inline void until_deadline(Uint64 monotonicDeadlineNs) noexcept {
    until(monotonicDeadlineNs);
}

// Pure OS sleep without busy-waiting (zero user CPU beyond syscalls).
// Чистый сон ОС без busy-wait (без пользовательского CPU кроме вызовов ОС).
inline bool pure_until(Uint64 deadlineNs) noexcept {
    if (deadlineNs <= detail::MonotonicNowNs()) {
        return true;
    }
    return detail::SleepAbsoluteUntil(deadlineNs);
}

inline bool pure_for(Uint64 nanoseconds) noexcept {
    if (nanoseconds == 0u) {
        return true;
    }
    const Uint64 deadlineNs =
        SaturatingAdd(detail::MonotonicNowNs(), nanoseconds);
    return detail::SleepAbsoluteUntil(deadlineNs);
}

inline void pure(Uint64 nanoseconds) noexcept {
    (void)pure_for(nanoseconds);
}

inline void coarse(Uint64 nanoseconds) noexcept {
    pure(nanoseconds);
}

// Hybrid sleep returning the requested/actual/overshoot report.
// Гибридный сон с отчётом requested/actual/overshoot.
inline SleepReport hybrid(
    Uint64 nanoseconds,
    const SleepParams& params = DefaultSleepParams()) noexcept {
    return HybridSleepForReport(nanoseconds, params);
}

inline SleepReport hybrid_until(
    Uint64 deadlineNs,
    const SleepParams& params = DefaultSleepParams()) noexcept {
    return HybridSleepUntilReport(deadlineNs, params);
}

} // namespace sleep
} // namespace ftl::time
