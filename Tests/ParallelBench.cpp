#include "parallel.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>

#if defined(__linux__)
#  include <sched.h>
#endif

using ftl::Size;
using namespace ftl::mt;

namespace {

using Clock = std::chrono::steady_clock;

volatile ftl::Uint64 gBenchSink = 0;

double SecondsBetween(Clock::time_point begin, Clock::time_point end) {
    return std::chrono::duration<double>(end - begin).count();
}

template <typename Function>
std::vector<double> MeasureSamples(Function&& function, int warmups,
                                   int rounds) {
    for (int i = 0; i < warmups; ++i) {
        function();
    }
    std::vector<double> samples;
    samples.reserve(static_cast<Size>(rounds));
    for (int i = 0; i < rounds; ++i) {
        const auto begin = Clock::now();
        function();
        const auto end = Clock::now();
        samples.push_back(SecondsBetween(begin, end));
    }
    std::sort(samples.begin(), samples.end());
    return samples;
}

double Percentile(const std::vector<double>& sorted, double fraction) {
    if (sorted.empty()) {
        return 0.0;
    }
    Size index = static_cast<Size>(
        fraction * static_cast<double>(sorted.size() - 1));
    if (index >= sorted.size()) {
        index = sorted.size() - 1;
    }
    return sorted[index];
}

void PrintRow(const char* name, Size count, double baselineP50,
              const std::vector<double>& samples) {
    const double p50 = Percentile(samples, 0.50);
    const double p99 = Percentile(samples, 0.99);
    const double speedup = p50 > 0.0 ? baselineP50 / p50 : 0.0;
    const double nsPerElement =
        count != 0 ? p50 * 1.0e9 / static_cast<double>(count) : 0.0;
    std::printf("%-34s %10.3f %10.3f %9.2f %9.2f %10.2f\n", name,
                p50 * 1.0e3, p99 * 1.0e3, speedup, nsPerElement,
                count != 0 ? static_cast<double>(count) / 1.0e6 : 0.0);
}

unsigned LightWork(unsigned value) {
    return value * 5u + 7u;
}

unsigned HeavyWork(unsigned value) {
    unsigned mixed = value ^ 0x9E3779B9u;
    for (unsigned round = 0; round < 24; ++round) {
        mixed = (mixed * 1664525u + 1013904223u) ^ (mixed >> 13);
        mixed += round * 2654435761u;
    }
    return mixed;
}

void BenchParallelFor(Executor& executor, Size count, bool heavy,
                      const char* label) {
    std::vector<unsigned> data(count);
    for (Size i = 0; i < count; ++i) {
        data[i] = static_cast<unsigned>(i % 1009u) + 1u;
    }
    const auto work = [&data, heavy](Size begin, Size end) noexcept {
        if (heavy) {
            for (Size i = begin; i < end; ++i) {
                data[i] = HeavyWork(data[i]);
            }
        } else {
            for (Size i = begin; i < end; ++i) {
                data[i] = LightWork(data[i]);
            }
        }
    };
    const auto baseline = [&data, heavy]() noexcept {
        if (heavy) {
            for (Size i = 0; i < data.size(); ++i) {
                data[i] = HeavyWork(data[i]);
            }
        } else {
            for (Size i = 0; i < data.size(); ++i) {
                data[i] = LightWork(data[i]);
            }
        }
    };
    const auto singleSamples =
        MeasureSamples(baseline, 1, heavy ? 5 : 9);
    const double singleP50 = Percentile(singleSamples, 0.50);
    std::printf("\nParallelFor %s count=%zu (workers=%u)\n", label,
                static_cast<size_t>(count), executor.WorkerCount());
    std::printf("%-34s %10s %10s %9s %9s %10s\n", "mode",
                "p50 ms", "p99 ms", "speedup", "ns/elem", "M elems");
    std::printf("%-34s %10.3f %10.3f %9.2f %9.2f %10.2f\n", "single loop",
                singleP50 * 1.0e3, Percentile(singleSamples, 0.99) * 1.0e3,
                1.0,
                singleP50 * 1.0e9 / static_cast<double>(count),
                static_cast<double>(count) / 1.0e6);
    const ExecMode modes[3] = {ExecMode::Static, ExecMode::Dynamic,
                               ExecMode::Guided};
    const char* modeNames[3] = {"Static", "Dynamic", "Guided"};
    for (int m = 0; m < 3; ++m) {
        ParallelOptions options;
        options.mode = modes[m];
        const auto samples = MeasureSamples(
            [&]() noexcept {
                (void)ParallelFor(
                    executor, ftl::sf::Span<unsigned>(data.data(), data.size()),
                    [&work](Size begin, Size end) noexcept {
                        work(begin, end);
                    },
                    options);
            },
            2, heavy ? 5 : 9);
        PrintRow(modeNames[m], count, singleP50, samples);
    }
    ftl::Uint64 checksum = 0;
    for (Size i = 0; i < count; i += 1024u) {
        checksum += data[i];
    }
    gBenchSink = checksum;
}

void BenchParallelReduce(Executor& executor, Size count) {
    std::vector<unsigned> values(count);
    for (Size i = 0; i < count; ++i) {
        values[i] = static_cast<unsigned>((i * 2654435761u) & 0xFFFFu);
    }
    const auto baseline = [&values]() noexcept {
        unsigned sum = 0;
        for (Size i = 0; i < values.size(); ++i) {
            sum += values[i];
        }
        gBenchSink = static_cast<ftl::Uint64>(sum);
    };
    const auto singleSamples = MeasureSamples(baseline, 2, 9);
    const double singleP50 = Percentile(singleSamples, 0.50);
    std::printf("\nParallelReduce count=%zu (workers=%u)\n",
                static_cast<size_t>(count), executor.WorkerCount());
    std::printf("%-34s %10s %10s %9s %9s %10s\n", "method",
                "p50 ms", "p99 ms", "speedup", "ns/elem", "M elems");
    std::printf("%-34s %10.3f %10.3f %9.2f %9.2f %10.2f\n", "manual loop",
                singleP50 * 1.0e3, Percentile(singleSamples, 0.99) * 1.0e3,
                1.0,
                singleP50 * 1.0e9 / static_cast<double>(count),
                static_cast<double>(count) / 1.0e6);
    const auto reduceSamples = MeasureSamples(
        [&]() noexcept {
            unsigned sum = 0;
            (void)ParallelSum(executor, values.data(), values.size(), sum);
            gBenchSink = static_cast<ftl::Uint64>(sum);
        },
        2, 9);
    PrintRow("ParallelSum", count, singleP50, reduceSamples);
}

void BenchStartupAndSmall(Executor& executor) {
    std::printf("\nStartup and small-array overhead\n");
    const int rounds = 15;
    std::vector<double> startSamples;
    startSamples.reserve(static_cast<Size>(rounds));
    for (int i = 0; i < rounds; ++i) {
        const auto begin = Clock::now();
        Executor local(4, 1024);
        const bool started = local.Start();
        if (!started) {
            std::abort();
        }
        const bool stopped = local.Stop(true);
        if (!stopped) {
            std::abort();
        }
        const auto end = Clock::now();
        startSamples.push_back(SecondsBetween(begin, end));
    }
    std::sort(startSamples.begin(), startSamples.end());
    std::printf("%-34s p50=%.3f ms p99=%.3f ms\n", "Executor start+stop (4w)",
                Percentile(startSamples, 0.50) * 1.0e3,
                Percentile(startSamples, 0.99) * 1.0e3);

    const Size sizes[5] = {1, 16, 64, 1024, 10000};
    std::printf("%-34s %10s %10s %9s\n", "small array", "loop p50 ns",
                "par p50 ns", "ratio");
    for (Size count : sizes) {
        std::vector<unsigned> data(count);
        for (Size i = 0; i < count; ++i) {
            data[i] = static_cast<unsigned>(i + 1u);
        }
        const auto baseline = [&data]() noexcept {
            for (Size i = 0; i < data.size(); ++i) {
                data[i] = LightWork(data[i]);
            }
        };
        const auto parallel = [&data, &executor]() noexcept {
            (void)ParallelFor(
                executor, ftl::sf::Span<unsigned>(data.data(), data.size()),
                [&data](Size begin, Size end) noexcept {
                    for (Size i = begin; i < end; ++i) {
                        data[i] = LightWork(data[i]);
                    }
                });
        };
        const auto loopSamples = MeasureSamples(baseline, 50, 200);
        const auto parSamples = MeasureSamples(parallel, 20, 100);
        const double loopP50 = Percentile(loopSamples, 0.50) * 1.0e9;
        const double parP50 = Percentile(parSamples, 0.50) * 1.0e9;
        char label[64];
        std::snprintf(label, sizeof(label), "count=%zu",
                      static_cast<size_t>(count));
        std::printf("%-34s %10.1f %10.1f %9.2f\n", label, loopP50, parP50,
                    loopP50 > 0.0 ? parP50 / loopP50 : 0.0);
        gBenchSink = data.empty() ? 0u : data[0];
    }
}

void PrintAffinity() {
#if defined(__linux__)
    cpu_set_t set;
    CPU_ZERO(&set);
    if (sched_getaffinity(0, sizeof(set), &set) == 0) {
        const int cpus = CPU_COUNT(&set);
        std::printf("affinity: %d CPU(s) allowed; per-worker pinning unavailable "
                    "(unpinned)\n", cpus);
        return;
    }
#endif
    std::printf("affinity: unavailable (unpinned)\n");
}

} // namespace

int main() {
    std::printf("FTL parallel benchmark (release recommended; host load noisy)\n");
    PrintAffinity();
    const unsigned hardware = Executor::HardwareThreadCount();
    std::printf("hardware_concurrency=%u\n", hardware);
    Executor executor(0, 16384);
    const bool started = executor.Start();
    if (!started) {
        std::fprintf(stderr, "executor start failed\n");
        return 1;
    }
    std::printf("executor workers=%u\n", executor.WorkerCount());

    const Size tenMillion = 10000000;
    const Size hundredMillion = 100000000;
    BenchParallelFor(executor, tenMillion, false, "light");
    BenchParallelFor(executor, tenMillion, true, "heavy");
    BenchParallelFor(executor, hundredMillion, false, "light");
    BenchParallelReduce(executor, tenMillion);
    BenchParallelReduce(executor, hundredMillion);
    BenchStartupAndSmall(executor);

    const bool stopped = executor.Stop(true);
    if (!stopped) {
        std::fprintf(stderr, "executor stop failed\n");
        return 1;
    }
    std::printf("\nbenchmark complete, sink=%llu\n",
                static_cast<unsigned long long>(gBenchSink));
    return 0;
}
