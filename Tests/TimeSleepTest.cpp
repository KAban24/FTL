#if !defined(_GNU_SOURCE)
#define _GNU_SOURCE 1
#endif

#include "time.hpp"

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>

#if defined(__linux__) || defined(__unix__) || defined(__APPLE__)
#include <pthread.h>
#include <signal.h>
#include <sys/resource.h>
#endif

namespace {

using ftl::Int64;
using ftl::Uint64;
using ftl::time::SleepParams;
using ftl::time::SleepReport;
namespace sleep = ftl::time::sleep;

std::atomic<unsigned long> gChecks{0};

[[noreturn]] void FailCheck(const char* expression, const char* file, int line) {
    std::fprintf(stderr, "CHECK failed: %s (%s:%d)\n", expression, file, line);
    std::fflush(stderr);
    std::abort();
}

#define CHECK(expression) \
    do { \
        gChecks.fetch_add(1, std::memory_order_relaxed); \
        if (!(expression)) { \
            FailCheck(#expression, __FILE__, __LINE__); \
        } \
    } while (false)

Uint64 NowNs() {
    return ftl::time::now::nano();
}

Uint64 ThreadCpuNs() {
#if defined(__linux__) || defined(__unix__) || defined(__APPLE__)
    struct rusage usage;
    std::memset(&usage, 0, sizeof(usage));
    if (getrusage(RUSAGE_THREAD, &usage) != 0) {
        return 0;
    }
    const Uint64 userNs =
        static_cast<Uint64>(usage.ru_utime.tv_sec) * 1000000000ull +
        static_cast<Uint64>(usage.ru_utime.tv_usec) * 1000ull;
    const Uint64 sysNs =
        static_cast<Uint64>(usage.ru_stime.tv_sec) * 1000000000ull +
        static_cast<Uint64>(usage.ru_stime.tv_usec) * 1000ull;
    return userNs + sysNs;
#else
    return 0;
#endif
}

void TestArithmeticAndZero() {
    CHECK(ftl::time::MicrosToNanos(0u) == 0u);
    CHECK(ftl::time::MicrosToNanos(1u) == 1000u);
    CHECK(ftl::time::MillisToNanos(1u) == 1000000u);
    CHECK(ftl::time::MillisToNanos(1000u) == 1000000000u);
    CHECK(ftl::time::SecondsToNanos(1u) == 1000000000u);
    const Uint64 max = ~static_cast<Uint64>(0);
    CHECK(ftl::time::MicrosToNanos(max) == max);
    CHECK(ftl::time::MillisToNanos(max) == max);
    CHECK(ftl::time::SecondsToNanos(max) == max);
    CHECK(ftl::time::SaturatingAdd(max, 1u) == max);
    CHECK(ftl::time::SaturatingAdd(max - 5u, 3u) == max - 2u);
    CHECK(ftl::time::SaturatingMultiply(max, 0u) == 0u);
    CHECK(ftl::time::SaturatingMultiply(max, 1u) == max);
    CHECK(ftl::time::SaturatingMultiply(max, 2u) == max);

    const Uint64 beforeZero = NowNs();
    sleep::nano(0u);
    sleep::zero();
    sleep::micro(0u);
    sleep::milli(0u);
    sleep::seconds(0u);
    const Uint64 afterZero = NowNs();
    CHECK(afterZero >= beforeZero);
    CHECK(afterZero - beforeZero < 100000000ull);

    const SleepReport zeroReport = sleep::hybrid(0u);
    CHECK(zeroReport.Completed);
    CHECK(zeroReport.RequestedNs == 0u);
    CHECK(zeroReport.ActualNs == 0u);
    CHECK(zeroReport.OvershootNs == 0u);
    const SleepReport pastReport = ftl::time::HybridSleepUntilReport(
        beforeZero > 1000u ? beforeZero - 1000u : 0u);
    CHECK(pastReport.Completed);

    const Uint64 now = NowNs();
    CHECK(ftl::time::now_ns() >= now);
    sleep::until(now > 0u ? now - 1u : 0u);
    sleep::until_deadline(now > 0u ? now - 1u : 0u);
}

void TestFastClockAndTinyNano() {
    ftl::time::Clock& hardwareClock = ftl::time::Clock::Instance();
    hardwareClock.EnsureCalibrated();
    CHECK(hardwareClock.IsCalibrated());
    CHECK(ftl::time::Clock::Instance().Info().FrequencyHz > 0u);
    const Uint64 ticksBefore = hardwareClock.NowTicks();
    const Uint64 ticksAfter = hardwareClock.NowTicks();
    CHECK(ticksAfter >= ticksBefore);

    // Verify the calibrated fast clock advances at the monotonic clock rate.
    const Uint64 fastStart = hardwareClock.NowNs();
    const Uint64 rawStart = NowNs();
    sleep::nano(2000000ull);
    const Uint64 fastEnd = hardwareClock.NowNs();
    const Uint64 rawEnd = NowNs();
    CHECK(fastEnd >= fastStart);
    CHECK(rawEnd >= rawStart);
    const Uint64 fastDelta = fastEnd - fastStart;
    const Uint64 rawDelta = rawEnd - rawStart;
    const Uint64 tolerance = rawDelta / 20u + 200000ull;
    CHECK(fastDelta + tolerance >= rawDelta);
    CHECK(rawDelta + tolerance >= fastDelta);

    // Repeated 100 ns calls measured with the fast source (no harness
    // clock_gettime overhead distorting the tiny sleep itself).
    constexpr int kTinySamples = 101;
    Uint64 tinyWall[kTinySamples];
    Uint64 tinySum = 0;
    for (int i = 0; i < kTinySamples; ++i) {
        const Uint64 start = hardwareClock.NowNs();
        sleep::nano(100u);
        const Uint64 end = hardwareClock.NowNs();
        const Uint64 duration = end >= start ? end - start : 0u;
        CHECK(duration >= 100u);
        tinyWall[i] = duration;
        tinySum += duration;
    }
    for (int i = 1; i < kTinySamples; ++i) {
        const Uint64 value = tinyWall[i];
        int j = i - 1;
        while (j >= 0 && tinyWall[j] > value) {
            tinyWall[j + 1] = tinyWall[j];
            --j;
        }
        tinyWall[j + 1] = value;
    }
    const Uint64 tinyMedian = tinyWall[kTinySamples / 2];
    const Uint64 tinyP90 = tinyWall[(kTinySamples * 9) / 10];
    const Uint64 tinyMax = tinyWall[kTinySamples - 1];
    const Uint64 tinyMin = tinyWall[0];
    const Uint64 tinyMean = tinySum / static_cast<Uint64>(kTinySamples);
    std::printf("[TIME] nano(100ns) x%d fast: min=%llu mean=%llu median=%llu p90=%llu max=%llu ns (median overshoot=%llu ns)\n",
                kTinySamples,
                static_cast<unsigned long long>(tinyMin),
                static_cast<unsigned long long>(tinyMean),
                static_cast<unsigned long long>(tinyMedian),
                static_cast<unsigned long long>(tinyP90),
                static_cast<unsigned long long>(tinyMax),
                static_cast<unsigned long long>(tinyMedian - 100u));
    CHECK(tinyMedian < 5000ull);
    CHECK(tinyP90 < 5000ull);

    // Repeated raw-clock wall check (includes two harness clock_gettime
    // syscalls around the call) with a conservative upper bound.
    constexpr int kRawSamples = 31;
    Uint64 rawWall[kRawSamples];
    for (int i = 0; i < kRawSamples; ++i) {
        const Uint64 start = NowNs();
        sleep::nano(100u);
        const Uint64 end = NowNs();
        CHECK(end >= start);
        rawWall[i] = end - start;
        CHECK(rawWall[i] >= 100u);
    }
    for (int i = 1; i < kRawSamples; ++i) {
        const Uint64 value = rawWall[i];
        int j = i - 1;
        while (j >= 0 && rawWall[j] > value) {
            rawWall[j + 1] = rawWall[j];
            --j;
        }
        rawWall[j + 1] = value;
    }
    const Uint64 rawMedian = rawWall[kRawSamples / 2];
    std::printf("[TIME] nano(100ns) x%d raw-wall median=%llu ns\n",
                kRawSamples,
                static_cast<unsigned long long>(rawMedian));
    CHECK(rawMedian < 5000ull);

    // YieldAfterNs = 0 must not push tiny sleeps into sched_yield overhead.
    const SleepParams noYield{50000ull, 0ull, 0ull};
    Uint64 noYieldSamples[31];
    for (int i = 0; i < 31; ++i) {
        const Uint64 start = hardwareClock.NowNs();
        (void)sleep::hybrid(100u, noYield);
        const Uint64 end = hardwareClock.NowNs();
        noYieldSamples[i] = end >= start ? end - start : 0u;
        CHECK(noYieldSamples[i] >= 100u);
    }
    for (int i = 1; i < 31; ++i) {
        const Uint64 value = noYieldSamples[i];
        int j = i - 1;
        while (j >= 0 && noYieldSamples[j] > value) {
            noYieldSamples[j + 1] = noYieldSamples[j];
            --j;
        }
        noYieldSamples[j + 1] = value;
    }
    CHECK(noYieldSamples[15] < 5000ull);

    // Tiny absolute deadline goes through the fast spin branch and still
    // observes the monotonic deadline.
    const Uint64 smallDeadline = NowNs() + 15000ull;
    sleep::until(smallDeadline);
    CHECK(NowNs() >= smallDeadline);
}

void TestRequestedSleeps() {
    // Explicit 100 ns call required by the public API contract.
    const Uint64 tinyStart = NowNs();
    sleep::nano(100u);
    const Uint64 tinyElapsed = NowNs() - tinyStart;
    CHECK(tinyElapsed >= 100u);

    const Uint64 microStart = NowNs();
    sleep::micro(250u);
    const Uint64 microElapsed = NowNs() - microStart;
    CHECK(microElapsed >= 250000ull);

    struct Case {
        const char* Name;
        Uint64 RequestedNs;
        Uint64 BoundNs;
    };
    const Case cases[] = {
        {"100ns", 100u, 50000000ull},
        {"1ms", 1000000ull, 50000000ull},
        {"20ms", 20000000ull, 50000000ull},
        {"100ms", 100000000ull, 50000000ull},
    };
    for (const Case& item : cases) {
        const Uint64 cpuStart = ThreadCpuNs();
        const Uint64 wallStart = NowNs();
        sleep::nano(item.RequestedNs);
        const Uint64 wallEnd = NowNs();
        const Uint64 cpuEnd = ThreadCpuNs();
        const Uint64 wallNs = wallEnd - wallStart;
        const Uint64 cpuNs = cpuEnd >= cpuStart ? cpuEnd - cpuStart : 0u;
        const Uint64 overshoot = wallNs - item.RequestedNs;
        CHECK(wallNs >= item.RequestedNs);
        CHECK(overshoot < item.BoundNs);
        CHECK(cpuNs < 5000000ull);
        std::printf("[TIME] nano %-5s wall=%llu ns overshoot=%llu ns cpu=%llu ns\n",
                    item.Name,
                    static_cast<unsigned long long>(wallNs),
                    static_cast<unsigned long long>(overshoot),
                    static_cast<unsigned long long>(cpuNs));
    }

    const SleepReport report = sleep::hybrid(1000000ull);
    CHECK(report.Completed);
    CHECK(report.RequestedNs == 1000000ull);
    CHECK(report.ActualNs >= 1000000ull);
    CHECK(report.OvershootNs == report.ActualNs - report.RequestedNs);
    CHECK(report.OvershootNs < 50000000ull);

    const Uint64 milliStart = NowNs();
    sleep::milli(1u);
    CHECK(NowNs() - milliStart >= 1000000ull);

    const Uint64 untilDeadline = NowNs() + 3000000ull;
    sleep::until(untilDeadline);
    const Uint64 afterUntil = NowNs();
    CHECK(afterUntil >= untilDeadline);
    CHECK(afterUntil - untilDeadline < 50000000ull);

    const Uint64 until2Deadline = NowNs() + 1000000ull;
    sleep::until_deadline(until2Deadline);
    CHECK(NowNs() >= until2Deadline);

    const SleepReport oneshot = ftl::time::HybridSleepForReport(1000000ull);
    CHECK(oneshot.Completed && oneshot.RequestedNs == 1000000ull);
    CHECK(oneshot.ActualNs >= 1000000ull);
    CHECK(oneshot.OvershootNs == oneshot.ActualNs - oneshot.RequestedNs);
    CHECK(ftl::time::HybridSleepFor(500000ull));
    const Uint64 absolute = NowNs() + 500000ull;
    CHECK(ftl::time::HybridSleepUntil(absolute));
    CHECK(NowNs() >= absolute);
}

void TestPureAndHybridComparison() {
    const Uint64 pureStart = NowNs();
    sleep::pure(2000000ull);
    const Uint64 pureElapsed = NowNs() - pureStart;
    CHECK(pureElapsed >= 2000000ull);

    const Uint64 coarseStart = NowNs();
    sleep::coarse(1000000ull);
    CHECK(NowNs() - coarseStart >= 1000000ull);

    const Uint64 pureForStart = NowNs();
    CHECK(sleep::pure_for(1000000ull));
    CHECK(NowNs() - pureForStart >= 1000000ull);
    const Uint64 pureUntilDeadline = NowNs() + 1000000ull;
    CHECK(sleep::pure_until(pureUntilDeadline));
    CHECK(NowNs() >= pureUntilDeadline);

    const SleepParams pureParams{0u, 0u, 0u};
    const SleepParams hybridParams = sleep::DefaultSleepParams();
    CHECK(hybridParams.SpinMarginNs > 0u);
    CHECK(hybridParams.YieldAfterNs > 0u);

    constexpr int kSamples = 15;
    Uint64 hybridOvershoot[kSamples];
    Uint64 pureOvershoot[kSamples];
    for (int i = 0; i < kSamples; ++i) {
        const SleepReport hybridReport =
            sleep::hybrid(1000000ull, hybridParams);
        CHECK(hybridReport.Completed);
        CHECK(hybridReport.ActualNs >= 1000000ull);
        hybridOvershoot[i] = hybridReport.OvershootNs;

        const SleepReport pureReport = sleep::hybrid(1000000ull, pureParams);
        CHECK(pureReport.Completed);
        CHECK(pureReport.ActualNs >= 1000000ull);
        pureOvershoot[i] = pureReport.OvershootNs;
    }
    for (int i = 1; i < kSamples; ++i) {
        const Uint64 hv = hybridOvershoot[i];
        int j = i - 1;
        while (j >= 0 && hybridOvershoot[j] > hv) {
            hybridOvershoot[j + 1] = hybridOvershoot[j];
            --j;
        }
        hybridOvershoot[j + 1] = hv;
    }
    for (int i = 1; i < kSamples; ++i) {
        const Uint64 pv = pureOvershoot[i];
        int j = i - 1;
        while (j >= 0 && pureOvershoot[j] > pv) {
            pureOvershoot[j + 1] = pureOvershoot[j];
            --j;
        }
        pureOvershoot[j + 1] = pv;
    }
    const Uint64 hybridMedian = hybridOvershoot[kSamples / 2];
    const Uint64 pureMedian = pureOvershoot[kSamples / 2];
    std::printf("[TIME] median overshoot 1ms: hybrid=%llu ns pure=%llu ns\n",
                static_cast<unsigned long long>(hybridMedian),
                static_cast<unsigned long long>(pureMedian));
    constexpr Uint64 kSleepOvershootLimitNs = 50000000ull;
    CHECK(hybridMedian <= pureMedian + 5000000ull);
    CHECK(hybridMedian < kSleepOvershootLimitNs);
    CHECK(pureOvershoot[kSamples - 1] < kSleepOvershootLimitNs);

    // CPU economy: 50ms pure vs 50ms hybrid.
    constexpr Uint64 kLongSleepNs = 50000000ull;
    const Uint64 pureCpuBefore = ThreadCpuNs();
    const Uint64 pureWallBefore = NowNs();
    sleep::pure(kLongSleepNs);
    const Uint64 pureWallAfter = NowNs();
    const Uint64 pureCpuAfter = ThreadCpuNs();
    const Uint64 pureCpuNs = pureCpuAfter >= pureCpuBefore
                                 ? pureCpuAfter - pureCpuBefore
                                 : 0u;
    const Uint64 pureWallNs = pureWallAfter - pureWallBefore;
    CHECK(pureWallNs >= kLongSleepNs);

    const Uint64 hybridCpuBefore = ThreadCpuNs();
    const Uint64 hybridWallBefore = NowNs();
    sleep::nano(kLongSleepNs);
    const Uint64 hybridWallAfter = NowNs();
    const Uint64 hybridCpuAfter = ThreadCpuNs();
    const Uint64 hybridCpuNs = hybridCpuAfter >= hybridCpuBefore
                                   ? hybridCpuAfter - hybridCpuBefore
                                   : 0u;
    const Uint64 hybridWallNs = hybridWallAfter - hybridWallBefore;
    CHECK(hybridWallNs >= kLongSleepNs);
    CHECK(pureCpuNs < 20000000ull);
    CHECK(hybridCpuNs < 20000000ull);
    CHECK(pureCpuNs < pureWallNs / 2u);
    CHECK(hybridCpuNs < hybridWallNs / 2u);
    std::printf("[TIME] 50ms cpu: pure=%llu ns hybrid=%llu ns\n",
                static_cast<unsigned long long>(pureCpuNs),
                static_cast<unsigned long long>(hybridCpuNs));

    // Custom params and spin-only path.
    const SleepParams spinOnly{100000u, 0u, 0u};
    const SleepReport spinReport = sleep::hybrid(200000ull, spinOnly);
    CHECK(spinReport.Completed && spinReport.ActualNs >= 200000ull);
    const SleepParams coarseHeavy{10000u, 5000u, 5000u};
    const SleepReport heavyReport = sleep::hybrid(1500000ull, coarseHeavy);
    CHECK(heavyReport.Completed && heavyReport.ActualNs >= 1500000ull);
}

#if defined(__linux__) || defined(__unix__) || defined(__APPLE__)
volatile std::sig_atomic_t gSignalCount = 0;

void TestSignalHandler(int) {
    gSignalCount = static_cast<std::sig_atomic_t>(gSignalCount + 1);
}

void TestMainThreadSignalRetry() {
    struct sigaction action;
    struct sigaction oldAction;
    std::memset(&action, 0, sizeof(action));
    action.sa_handler = TestSignalHandler;
    sigemptyset(&action.sa_mask);
    action.sa_flags = 0;
    if (sigaction(SIGUSR1, &action, &oldAction) != 0) {
        return;
    }
    gSignalCount = 0;
    const pthread_t mainThread = pthread_self();
    std::atomic<bool> begin{false};
    std::thread sender([&begin, mainThread]() {
        while (!begin.load(std::memory_order_acquire)) {
            std::this_thread::yield();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        (void)pthread_kill(mainThread, SIGUSR1);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        (void)pthread_kill(mainThread, SIGUSR1);
    });
    begin.store(true, std::memory_order_release);
    const Uint64 start = NowNs();
    sleep::pure(15000000ull);
    const Uint64 elapsed = NowNs() - start;
    sender.join();
    CHECK(elapsed >= 15000000ull);
    CHECK(elapsed < 500000000ull);
    CHECK(gSignalCount >= 1);
    sigaction(SIGUSR1, &oldAction, nullptr);
}
#endif

void TestMultiThread() {
    constexpr int kThreads = 4;
    Uint64 elapsed[kThreads] = {};
    std::vector<std::thread> threads;
    threads.reserve(kThreads);
    const Uint64 totalStart = NowNs();
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([t, &elapsed]() {
            const Uint64 start = NowNs();
            switch (t % 4) {
                case 0:
                    sleep::nano(2000000ull);
                    break;
                case 1:
                    sleep::milli(2u);
                    break;
                case 2:
                    sleep::pure(2000000ull);
                    break;
                default: {
                    const Uint64 deadline = NowNs() + 2000000ull;
                    sleep::until(deadline);
                    break;
                }
            }
            elapsed[t] = NowNs() - start;
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    const Uint64 totalElapsed = NowNs() - totalStart;
    for (int t = 0; t < kThreads; ++t) {
        CHECK(elapsed[t] >= 2000000ull);
    }
    CHECK(totalElapsed < 500000000ull);
    std::printf("[TIME] 4 concurrent sleeps total=%llu ns\n",
                static_cast<unsigned long long>(totalElapsed));
}

} // namespace

int main() {
    TestArithmeticAndZero();
    TestFastClockAndTinyNano();
    TestRequestedSleeps();
    TestPureAndHybridComparison();
#if defined(__linux__) || defined(__unix__) || defined(__APPLE__)
    TestMainThreadSignalRetry();
#endif
    TestMultiThread();
    std::printf("[ OK ] TimeSleepTest (%lu checks)\n",
                gChecks.load(std::memory_order_relaxed));
    return 0;
}
