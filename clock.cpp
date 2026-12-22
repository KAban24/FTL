#include "clock.hpp"

#include "sys.hpp"
#include "fmt.hpp"
#include "cstr.hpp"

#if defined(_MSC_VER)
#  include <intrin.h>
#endif

namespace ftl::sf {
namespace {

u64 SteadyNowNs() noexcept {
    const Int64 nanoseconds = ftl::sys::MonotonicNs();
    return nanoseconds > 0 ? static_cast<u64>(nanoseconds) : 0;
}

bool CompileTimeHardwareCounter() noexcept {
#if defined(__x86_64__) || defined(__i386__) || defined(_M_X64) || defined(_M_IX86) || \
    defined(__aarch64__) || defined(__arm64__)
    return true;
#else
    return false;
#endif
}

u64 ReadHardwareSerialized() noexcept {
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
    _ReadWriteBarrier();
    const u64 value = static_cast<u64>(__rdtsc());
    _ReadWriteBarrier();
    return value;
#elif (defined(__GNUC__) || defined(__clang__)) && \
    (defined(__x86_64__) || defined(__i386__))
    u32 lo = 0;
    u32 hi = 0;
    __asm__ __volatile__("lfence\n\trdtsc\n\tlfence"
                         : "=a"(lo), "=d"(hi)
                         :
                         : "memory");
    return (static_cast<u64>(hi) << 32) | static_cast<u64>(lo);
#elif (defined(__GNUC__) || defined(__clang__)) && \
    (defined(__aarch64__) || defined(__arm64__))
    u64 value = 0;
    __asm__ __volatile__("isb\n\tmrs %0, cntvct_el0" : "=r"(value) :: "memory");
    return value;
#else
    return 0;
#endif
}

void BusyWaitUntilSteadyNs(u64 targetNs) noexcept {
    while (SteadyNowNs() < targetNs) {
#if (defined(__GNUC__) || defined(__clang__)) && \
    (defined(__x86_64__) || defined(__i386__))
        __builtin_ia32_pause();
#endif
    }
}

u64 ReadHardwareFast() noexcept {
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
    return static_cast<u64>(__rdtsc());
#elif (defined(__GNUC__) || defined(__clang__)) && \
    (defined(__x86_64__) || defined(__i386__))
    u32 lo = 0;
    u32 hi = 0;
    __asm__ __volatile__("rdtsc" : "=a"(lo), "=d"(hi) :: "memory");
    return (static_cast<u64>(hi) << 32) | static_cast<u64>(lo);
#elif (defined(__GNUC__) || defined(__clang__)) && \
    (defined(__aarch64__) || defined(__arm64__))
    u64 value = 0;
    __asm__ __volatile__("mrs %0, cntvct_el0" : "=r"(value) :: "memory");
    return value;
#else
    return ReadHardwareSerialized();
#endif
}

constexpr u32 kClockScaleShift = 40u;

u64 ComputeScale(u64 frequencyHz) noexcept {
    if (frequencyHz < 1000u || frequencyHz > 1000000000000ull) {
        return 0u;
    }
#if defined(__SIZEOF_INT128__)
    __extension__ typedef unsigned __int128 U128;
    const U128 numerator =
        static_cast<U128>(1000000000ull) << kClockScaleShift;
    const U128 scale = numerator / static_cast<U128>(frequencyHz);
    if (scale == 0u || scale > static_cast<U128>(~static_cast<u64>(0))) {
        return 0u;
    }
    return static_cast<u64>(scale);
#else
    return 0u;
#endif
}

u64 MulDivU64(u64 value, u64 numerator, u64 denominator) noexcept {
    if (denominator == 0) {
        return 0;
    }
#if defined(__SIZEOF_INT128__)
    __extension__ typedef unsigned __int128 U128;
    return static_cast<u64>((static_cast<U128>(value) * numerator) / denominator);
#else
    const u64 quotient = value / denominator;
    const u64 remainder = value % denominator;
    return quotient * numerator +
           static_cast<u64>((static_cast<double>(remainder) * numerator) /
                            static_cast<double>(denominator));
#endif
}

u64 TicksToNsScaled(u64 ticks, u64 scale, u64 frequencyHz) noexcept {
#if defined(__SIZEOF_INT128__)
    if (scale != 0u) {
        __extension__ typedef unsigned __int128 U128;
        return static_cast<u64>(
            (static_cast<U128>(ticks) * scale) >> kClockScaleShift);
    }
#else
    (void)scale;
#endif
    return MulDivU64(ticks, 1000000000ull, frequencyHz);
}

constexpr u32 kFlagCalibrated = 1u << 0;
constexpr u32 kFlagHardware = 1u << 1;
constexpr u32 kFlagStable = 1u << 2;
constexpr u32 kMaxSamples = 32u;

void SortRates(double* rates, u32 count) noexcept {
    for (u32 i = 1; i < count; ++i) {
        const double value = rates[i];
        u32 j = i;
        while (j > 0 && rates[j - 1] > value) {
            rates[j] = rates[j - 1];
            --j;
        }
        rates[j] = value;
    }
}

} // namespace

HwClock::HwClock() noexcept
    : Lock_(),
      FrequencyHz_(0),
      Scale_(0),
      OverheadTicks_(0),
      CalibrationNs_(0),
      SpreadPpm_(0),
      SampleCount_(0),
      Flags_(0) {}

HwClock& HwClock::Instance() noexcept {
    static HwClock instance;
    return instance;
}

bool HwClock::CalibrateLocked(u32 rounds, u32 intervalMicros) const noexcept {
    const u64 startSteadyNs = SteadyNowNs();
    const bool hasHardware = CompileTimeHardwareCounter();
    if (!hasHardware) {
        const u64 endSteadyNs = SteadyNowNs();
        const u64 fallbackElapsedNs =
            endSteadyNs > startSteadyNs ? endSteadyNs - startSteadyNs : 0;
        const u64 fallbackNs = fallbackElapsedNs > 0 ? fallbackElapsedNs : 1ull;
        FrequencyHz_.store(1000000000ull, ftl::mt::MemoryOrder::Relaxed);
        OverheadTicks_.store(0, ftl::mt::MemoryOrder::Relaxed);
        CalibrationNs_.store(fallbackNs, ftl::mt::MemoryOrder::Relaxed);
        SpreadPpm_.store(0, ftl::mt::MemoryOrder::Relaxed);
        SampleCount_.store(1, ftl::mt::MemoryOrder::Relaxed);
        Flags_.store(kFlagCalibrated | kFlagStable, ftl::mt::MemoryOrder::Release);
        if constexpr (kDebugDiagnostics) {
            diag::Report(diag::Severity::Tip, "SF-CLOCK-01",
                         "No hardware cycle counter on this target; using steady_clock nanosecond ticks.",
                         "На этой цели нет аппаратного счётчика циклов; используются наносекунды steady_clock.",
                         "HwClock API keeps working; only frequency differs.",
                         "API HwClock продолжает работать; отличается только источник частоты.");
        }
        return true;
    }

    if (rounds == 0) {
        rounds = 1;
    }
    if (rounds > kMaxSamples) {
        rounds = kMaxSamples;
    }
    if (intervalMicros == 0) {
        intervalMicros = 1;
    }

    // Measure serialized read overhead first. The minimum is the closest
    // estimate of the fence + counter cost without preemption noise.
    // Сначала измеряем стоимость сериализованного чтения; минимум — оценка
    // без шума вытеснения.
    u64 overhead = static_cast<u64>(-1);
    for (u32 i = 0; i < 16; ++i) {
        const u64 a = ReadHardwareSerialized();
        const u64 b = ReadHardwareSerialized();
        const u64 delta = b > a ? b - a : 0;
        if (delta < overhead) {
            overhead = delta;
        }
    }
    if (overhead == static_cast<u64>(-1)) {
        overhead = 0;
    }

    const u64 intervalNs = static_cast<u64>(intervalMicros) * 1000ull;
    double rates[kMaxSamples];
    u32 count = 0;
    for (u32 i = 0; i < rounds; ++i) {
        const u64 startNs = SteadyNowNs();
        const u64 c0 = ReadHardwareSerialized();
        BusyWaitUntilSteadyNs(startNs + intervalNs);
        const u64 c1 = ReadHardwareSerialized();
        const u64 endNs = SteadyNowNs();
        const u64 deltaCycles = c1 > c0 ? c1 - c0 : 0;
        const u64 elapsedNs = endNs > startNs ? endNs - startNs : 0;
        if (deltaCycles > overhead && elapsedNs > 0) {
            const double rate =
                static_cast<double>(deltaCycles) * 1.0e9 /
                static_cast<double>(elapsedNs);
            if (rate > 1000.0 && rate < 1.0e12) {
                rates[count++] = rate;
            }
        }
    }

    const u64 endCalibrationNs = SteadyNowNs();
    const u64 calibrationElapsedNs =
        endCalibrationNs > startSteadyNs ? endCalibrationNs - startSteadyNs : 0;

    u64 frequency = 0;
    u64 spreadPpm = 0;
    bool stable = false;
    if (count != 0) {
        SortRates(rates, count);
        const double median = rates[count / 2];
        frequency = median >= 1.0 && median < 1.0e13
                        ? static_cast<u64>(median + 0.5)
                        : 0;
        if (count >= 3 && rates[0] > 0.0) {
            const double spread = (rates[count - 1] - rates[0]) / rates[0];
            spreadPpm = spread > 0.0 ? static_cast<u64>(spread * 1.0e6 + 0.5) : 0;
            stable = spread <= 0.02; // within 2 percent across samples
        } else {
            stable = frequency != 0;
        }
    }

    if (frequency == 0) {
        // Calibration failed; fall back to steady_clock nanoseconds so the
        // timer API remains safe and monotonic.
        // Калибровка не удалась: переходим на наносекунды steady_clock.
        FrequencyHz_.store(1000000000ull, ftl::mt::MemoryOrder::Relaxed);
        OverheadTicks_.store(overhead, ftl::mt::MemoryOrder::Relaxed);
        CalibrationNs_.store(calibrationElapsedNs, ftl::mt::MemoryOrder::Relaxed);
        SpreadPpm_.store(spreadPpm, ftl::mt::MemoryOrder::Relaxed);
        SampleCount_.store(count, ftl::mt::MemoryOrder::Relaxed);
        Flags_.store(kFlagCalibrated | kFlagStable, ftl::mt::MemoryOrder::Release);
        if constexpr (kDebugDiagnostics) {
            diag::Report(diag::Severity::Warning, "SF-CLOCK-02",
                         "Hardware counter calibration failed; using steady_clock fallback.",
                         "Калибровка аппаратного счётчика не удалась; используется fallback на steady_clock.",
                         "Check CPU counter access or environment restrictions.",
                         "Проверь доступ к счётчику CPU и ограничения окружения.");
        }
        return false;
    }

    FrequencyHz_.store(frequency, ftl::mt::MemoryOrder::Relaxed);
    Scale_.store(ComputeScale(frequency), ftl::mt::MemoryOrder::Relaxed);
    OverheadTicks_.store(overhead, ftl::mt::MemoryOrder::Relaxed);
    CalibrationNs_.store(calibrationElapsedNs, ftl::mt::MemoryOrder::Relaxed);
    SpreadPpm_.store(spreadPpm, ftl::mt::MemoryOrder::Relaxed);
    SampleCount_.store(count, ftl::mt::MemoryOrder::Relaxed);
    Flags_.store(kFlagCalibrated | kFlagHardware | (stable ? kFlagStable : 0u),
                 ftl::mt::MemoryOrder::Release);
    if constexpr (kDebugDiagnostics) {
        if (!stable) {
            diag::Report(diag::Severity::Tip, "SF-CLOCK-03",
                         "Hardware counter calibration is noisy; rerun on a less loaded host.",
                         "Калибровка аппаратного счётчика шумная; повтори на менее загруженном хосте.",
                         "Use the median frequency from several rounds or pin the benchmark thread.",
                         "Используй медианную частоту из нескольких раундов или закрепи поток бенчмарка.");
        }
    }
    return true;
}

bool HwClock::Calibrate(u32 rounds, u32 intervalMicros) noexcept {
    ftl::mt::LockGuard<ftl::mt::Mutex> guard(Lock_);
    return CalibrateLocked(rounds, intervalMicros);
}

void HwClock::EnsureCalibrated() const noexcept {
    if ((Flags_.load(ftl::mt::MemoryOrder::Acquire) & kFlagCalibrated) != 0) {
        return;
    }
    ftl::mt::LockGuard<ftl::mt::Mutex> guard(Lock_);
    if ((Flags_.load(ftl::mt::MemoryOrder::Relaxed) & kFlagCalibrated) == 0) {
        (void)CalibrateLocked(5, 1000);
    }
}

bool HwClock::IsCalibrated() const noexcept {
    return (Flags_.load(ftl::mt::MemoryOrder::Acquire) & kFlagCalibrated) != 0;
}

bool HwClock::HasHardwareCounter() const noexcept {
    EnsureCalibrated();
    return (Flags_.load(ftl::mt::MemoryOrder::Acquire) & kFlagHardware) != 0;
}

u64 HwClock::FrequencyHz() const noexcept {
    EnsureCalibrated();
    return FrequencyHz_.load(ftl::mt::MemoryOrder::Acquire);
}

u64 HwClock::OverheadTicks() const noexcept {
    EnsureCalibrated();
    return OverheadTicks_.load(ftl::mt::MemoryOrder::Acquire);
}

HwClock::Calibration HwClock::Info() const noexcept {
    EnsureCalibrated();
    const u32 flags = Flags_.load(ftl::mt::MemoryOrder::Acquire);
    Calibration result{};
    result.hardware = (flags & kFlagHardware) != 0;
    result.stable = (flags & kFlagStable) != 0;
    result.frequencyHz = FrequencyHz_.load(ftl::mt::MemoryOrder::Acquire);
    result.overheadTicks = OverheadTicks_.load(ftl::mt::MemoryOrder::Acquire);
    result.sampleCount = SampleCount_.load(ftl::mt::MemoryOrder::Acquire);
    result.spreadPpm = SpreadPpm_.load(ftl::mt::MemoryOrder::Acquire);
    result.calibrationNs = CalibrationNs_.load(ftl::mt::MemoryOrder::Acquire);
    return result;
}

u64 HwClock::NowTicks() const noexcept {
    if ((Flags_.load(ftl::mt::MemoryOrder::Acquire) & kFlagCalibrated) == 0) {
        EnsureCalibrated();
    }
    const u32 flags = Flags_.load(ftl::mt::MemoryOrder::Acquire);
    if ((flags & kFlagHardware) != 0) {
        return ReadHardwareSerialized();
    }
    return SteadyNowNs();
}

u64 HwClock::NowNs() const noexcept {
    if ((Flags_.load(ftl::mt::MemoryOrder::Acquire) & kFlagCalibrated) == 0) {
        EnsureCalibrated();
    }
    const u32 flags = Flags_.load(ftl::mt::MemoryOrder::Acquire);
    if ((flags & kFlagHardware) != 0) {
        const u64 scale = Scale_.load(ftl::mt::MemoryOrder::Relaxed);
        const u64 ticks = ReadHardwareFast();
        if (scale != 0u) {
            return TicksToNsScaled(ticks, scale, 0u);
        }
        return TicksToNsScaled(ticks, 0u,
                               FrequencyHz_.load(ftl::mt::MemoryOrder::Relaxed));
    }
    return SteadyNowNs();
}

u64 HwClock::TicksToNs(u64 ticks) const noexcept {
    EnsureCalibrated();
    if ((Flags_.load(ftl::mt::MemoryOrder::Acquire) & kFlagHardware) != 0) {
        return TicksToNsScaled(ticks,
                               Scale_.load(ftl::mt::MemoryOrder::Relaxed),
                               FrequencyHz_.load(ftl::mt::MemoryOrder::Relaxed));
    }
    return ticks;
}

u64 HwClock::NsToTicks(u64 ns) const noexcept {
    EnsureCalibrated();
    if ((Flags_.load(ftl::mt::MemoryOrder::Acquire) & kFlagHardware) != 0) {
        return MulDivU64(ns, FrequencyHz_.load(ftl::mt::MemoryOrder::Relaxed),
                         1000000000ull);
    }
    return ns;
}

double HwClock::TicksToSeconds(u64 ticks) const noexcept {
    EnsureCalibrated();
    if ((Flags_.load(ftl::mt::MemoryOrder::Acquire) & kFlagHardware) != 0) {
        const u64 frequency = FrequencyHz_.load(ftl::mt::MemoryOrder::Relaxed);
        if (frequency == 0) {
            return 0.0;
        }
        return static_cast<double>(ticks) / static_cast<double>(frequency);
    }
    return static_cast<double>(ticks) / 1.0e9;
}

u64 HwClock::NsSince(u64 startTicks) const noexcept {
    const u64 now = NowTicks();
    if (now >= startTicks) {
        return TicksToNs(now - startTicks);
    }
    return TicksToNs(static_cast<u64>(-1) - startTicks + 1 + now);
}

double HwClock::SecondsSince(u64 startTicks) const noexcept {
    const u64 now = NowTicks();
    const u64 delta = now >= startTicks ? now - startTicks
                                        : static_cast<u64>(-1) - startTicks + 1 + now;
    return TicksToSeconds(delta);
}

Stopwatch::Stopwatch() noexcept
    : Stopwatch(true) {}

Stopwatch::Stopwatch(bool startRunning) noexcept
    : StartTicks_(0), AccumulatedTicks_(0), Running_(false) {
    if (startRunning) {
        Start();
    }
}

void Stopwatch::Start() noexcept {
    if (Running_) {
        return;
    }
    StartTicks_ = HwClock::Instance().NowTicks();
    Running_ = true;
}

void Stopwatch::Stop() noexcept {
    if (!Running_) {
        return;
    }
    const u64 now = HwClock::Instance().NowTicks();
    AccumulatedTicks_ += now >= StartTicks_ ? now - StartTicks_
                                            : static_cast<u64>(-1) - StartTicks_ + 1 + now;
    Running_ = false;
}

void Stopwatch::Restart() noexcept {
    AccumulatedTicks_ = 0;
    StartTicks_ = HwClock::Instance().NowTicks();
    Running_ = true;
}

void Stopwatch::Reset() noexcept {
    AccumulatedTicks_ = 0;
    if (Running_) {
        StartTicks_ = HwClock::Instance().NowTicks();
    }
}

bool Stopwatch::IsRunning() const noexcept {
    return Running_;
}

u64 Stopwatch::ElapsedTicks() const noexcept {
    if (!Running_) {
        return AccumulatedTicks_;
    }
    const u64 now = HwClock::Instance().NowTicks();
    const u64 active = now >= StartTicks_ ? now - StartTicks_
                                          : static_cast<u64>(-1) - StartTicks_ + 1 + now;
    return AccumulatedTicks_ + active;
}

u64 Stopwatch::ElapsedNs() const noexcept {
    return HwClock::Instance().TicksToNs(ElapsedTicks());
}

u64 Stopwatch::ElapsedUs() const noexcept {
    return ElapsedNs() / 1000ull;
}

double Stopwatch::ElapsedSeconds() const noexcept {
    return HwClock::Instance().TicksToSeconds(ElapsedTicks());
}

ScopedTimer::ScopedTimer(const char* name, diag::Severity severity) noexcept
    : Name_(name != nullptr ? name : "scope"),
      Severity_(severity),
      StartTicks_(kDebugDiagnostics ? HwClock::Instance().NowTicks() : 0) {}

ScopedTimer::~ScopedTimer() noexcept {
    if constexpr (!kDebugDiagnostics) {
        return;
    }
    const u64 elapsedNs = HwClock::Instance().NsSince(StartTicks_);
    char english[256];
    char russian[256];
    ftl::fmt::TextBuilder englishBuilder(english, sizeof(english));
    englishBuilder.Append("Timer '");
    englishBuilder.Append(Name_);
    englishBuilder.Append("' completed in ");
    englishBuilder.AppendUint(elapsedNs);
    englishBuilder.Append(" ns.");
    ftl::fmt::TextBuilder russianBuilder(russian, sizeof(russian));
    russianBuilder.Append("Таймер '");
    russianBuilder.Append(Name_);
    russianBuilder.Append("' завершился за ");
    russianBuilder.AppendUint(elapsedNs);
    russianBuilder.Append(" нс.");
    diag::Report(Severity_, "SF-TIMER", english, russian);
}

} // namespace ftl::sf
