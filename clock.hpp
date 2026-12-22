#pragma once

// Hardware cycle counter, calibration and ready-to-use timers.
// Аппаратный счётчик циклов, калибровка и готовые таймеры.

#include "mt.hpp"
#include "config.hpp"
#include "diagnostics.hpp"
#include "types.hpp"

namespace ftl::sf {

// Singleton calibrated clock. On x86/x86-64 it uses a serialized TSC read;
// on AArch64 it uses the virtual counter; elsewhere it falls back to a
// steady_clock-backed nanosecond tick source.
// Одноэкземплярные калиброванные часы: на x86/x86-64 — сериализованный TSC,
// на AArch64 — виртуальный счётчик, иначе — steady_clock в наносекундах.
class HwClock {
public:
    struct Calibration {
        bool hardware;
        bool stable;
        u64 frequencyHz;
        u64 overheadTicks;
        u64 sampleCount;
        u64 spreadPpm;
        u64 calibrationNs;
    };

    static HwClock& Instance() noexcept;

    // Calibrates against steady_clock. Calling explicitly is optional: the
    // first NowTicks/NowNs call triggers lazy calibration.
    // Калибрует по steady_clock; явный вызов необязателен: первый
    // NowTicks/NowNs запускает ленивую калибровку.
    bool Calibrate(u32 rounds = 5, u32 intervalMicros = 1000) noexcept;
    void EnsureCalibrated() const noexcept;

    [[nodiscard]] bool IsCalibrated() const noexcept;
    [[nodiscard]] bool HasHardwareCounter() const noexcept;
    [[nodiscard]] u64 FrequencyHz() const noexcept;
    [[nodiscard]] u64 OverheadTicks() const noexcept;
    [[nodiscard]] Calibration Info() const noexcept;

    // Raw monotonically increasing ticks. With a hardware counter these are
    // CPU cycles; in the fallback path these are nanoseconds.
    // Сырые монотонные тики: циклы CPU или наносекунды в fallback-пути.
    [[nodiscard]] u64 NowTicks() const noexcept;
    [[nodiscard]] u64 NowNs() const noexcept;
    [[nodiscard]] u64 TicksToNs(u64 ticks) const noexcept;
    [[nodiscard]] u64 NsToTicks(u64 ns) const noexcept;
    [[nodiscard]] double TicksToSeconds(u64 ticks) const noexcept;
    [[nodiscard]] u64 NsSince(u64 startTicks) const noexcept;
    [[nodiscard]] double SecondsSince(u64 startTicks) const noexcept;

private:
    HwClock() noexcept;
    bool CalibrateLocked(u32 rounds, u32 intervalMicros) const noexcept;

    mutable ftl::mt::Mutex Lock_;
    mutable ftl::mt::Atomic<u64> FrequencyHz_;
    mutable ftl::mt::Atomic<u64> Scale_;
    mutable ftl::mt::Atomic<u64> OverheadTicks_;
    mutable ftl::mt::Atomic<u64> CalibrationNs_;
    mutable ftl::mt::Atomic<u64> SpreadPpm_;
    mutable ftl::mt::Atomic<u32> SampleCount_;
    // bit 0: calibrated, bit 1: hardware counter, bit 2: stable calibration
    mutable ftl::mt::Atomic<u32> Flags_;
};

[[nodiscard]] inline HwClock& hwclock() noexcept {
    return HwClock::Instance();
}

inline void EnsureHardwareClock() noexcept {
    HwClock::Instance().EnsureCalibrated();
}

// Restartable stopwatch based on HwClock.
// Перезапускаемый секундомер на основе HwClock.
class Stopwatch {
public:
    Stopwatch() noexcept;
    explicit Stopwatch(bool startRunning) noexcept;

    void Start() noexcept;
    void Stop() noexcept;
    void Restart() noexcept;
    void Reset() noexcept;
    [[nodiscard]] bool IsRunning() const noexcept;
    [[nodiscard]] u64 ElapsedTicks() const noexcept;
    [[nodiscard]] u64 ElapsedNs() const noexcept;
    [[nodiscard]] u64 ElapsedUs() const noexcept;
    [[nodiscard]] double ElapsedSeconds() const noexcept;

private:
    u64 StartTicks_;
    u64 AccumulatedTicks_;
    bool Running_;
};

// RAII timer that reports elapsed time through SF diagnostics in debug builds.
// RAII-таймер, печатающий длительность через диагностику SF в debug-сборке.
class ScopedTimer {
public:
    explicit ScopedTimer(const char* name,
                         diag::Severity severity = diag::Severity::Info) noexcept;
    ~ScopedTimer() noexcept;
    ScopedTimer(const ScopedTimer&) = delete;
    ScopedTimer& operator=(const ScopedTimer&) = delete;

private:
    const char* Name_;
    diag::Severity Severity_;
    u64 StartTicks_;
};

// Short aliases for call sites that do not need the full class name.
// Короткие псевдонимы для мест вызова.
using Timer = Stopwatch;
using Clock = HwClock;

namespace time {
[[nodiscard]] inline u64 NowNs() noexcept {
    return HwClock::Instance().NowNs();
}
[[nodiscard]] inline u64 NowTicks() noexcept {
    return HwClock::Instance().NowTicks();
}
inline void Calibrate() noexcept {
    HwClock::Instance().EnsureCalibrated();
}
} // namespace time

} // namespace ftl::sf
