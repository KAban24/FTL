#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace ftlbench {

constexpr std::size_t kMinTrials = 7;

struct RunResult {
    std::uint64_t checksum = 0;
    std::uint64_t ops = 0;
    std::uint64_t tailCount = 0;
    double tailP50Ns = 0.0;
    double tailP99Ns = 0.0;
    double tailP999Ns = 0.0;
    double tailMaxNs = 0.0;
};

using RunFn = void (*)(RunResult&);

struct BenchCase {
    const char* suite;
    const char* name;
    const char* unit;
    RunFn ftl;
    RunFn stl;
};

struct Options {
    int trials = static_cast<int>(kMinTrials);
    bool allowFewTrials = false;
    bool list = false;
    bool quiet = false;
    bool verbose = false;
    const char* filterSuite = nullptr;
    const char* filterCase = nullptr;
    const char* jsonPath = nullptr;
    const char* mode = "CORE";
    double requireMin = 0.0;
    double requireMean = 0.0;
};

struct Distribution {
    double median = 0.0;
    double p50 = 0.0;
    double p99 = 0.0;
    double p999 = 0.0;
    double max = 0.0;
};

inline double PercentileSorted(const std::vector<double>& sorted, double p) {
    if (sorted.empty()) {
        return 0.0;
    }
    if (p <= 0.0) {
        return sorted.front();
    }
    if (p >= 1.0) {
        return sorted.back();
    }
    const double rank = p * static_cast<double>(sorted.size());
    std::size_t index = static_cast<std::size_t>(std::ceil(rank));
    if (index == 0) {
        index = 1;
    }
    if (index > sorted.size()) {
        index = sorted.size();
    }
    return sorted[index - 1];
}

inline Distribution Summarize(std::vector<double> samples) {
    Distribution out;
    if (samples.empty()) {
        return out;
    }
    std::sort(samples.begin(), samples.end());
    const std::size_t n = samples.size();
    out.median = (n & 1u) != 0u
                     ? samples[n / 2]
                     : (samples[n / 2 - 1] + samples[n / 2]) * 0.5;
    out.p50 = PercentileSorted(samples, 0.50);
    out.p99 = PercentileSorted(samples, 0.99);
    out.p999 = PercentileSorted(samples, 0.999);
    out.max = samples.back();
    return out;
}

inline void SummarizeTail(std::vector<std::uint64_t>& samples, RunResult& out) {
    out.tailCount = static_cast<std::uint64_t>(samples.size());
    if (samples.empty()) {
        out.tailP50Ns = 0.0;
        out.tailP99Ns = 0.0;
        out.tailP999Ns = 0.0;
        out.tailMaxNs = 0.0;
        return;
    }
    std::sort(samples.begin(), samples.end());
    const auto pick = [&samples](double p) -> double {
        std::size_t index = static_cast<std::size_t>(
            std::ceil(p * static_cast<double>(samples.size())));
        if (index == 0) {
            index = 1;
        }
        if (index > samples.size()) {
            index = samples.size();
        }
        return static_cast<double>(samples[index - 1]);
    };
    out.tailP50Ns = pick(0.50);
    out.tailP99Ns = pick(0.99);
    out.tailP999Ns = pick(0.999);
    out.tailMaxNs = static_cast<double>(samples.back());
}

struct Rng64 {
    std::uint64_t state;

    explicit Rng64(std::uint64_t seed) noexcept : state(seed) {}

    std::uint64_t next() noexcept {
        std::uint64_t x = state;
        x ^= x >> 12u;
        x ^= x << 25u;
        x ^= x >> 27u;
        state = x;
        return x * 2685821657736338717ULL;
    }

    std::uint64_t range(std::uint64_t low, std::uint64_t high) noexcept {
        if (high <= low) {
            return low;
        }
        return low + (next() % (high - low + 1ULL));
    }
};

inline constexpr std::uint64_t kChecksumSeed = 0xCBF29CE484222325ULL;

inline std::uint64_t MixHash(std::uint64_t hash, std::uint64_t value) noexcept {
    hash ^= value + 0x9E3779B97F4A7C15ULL + (hash << 6u) + (hash >> 2u);
    return hash;
}

inline std::uint64_t HashBytes(const void* data, std::size_t length,
                               std::uint64_t seed = kChecksumSeed) noexcept {
    const auto* bytes = static_cast<const unsigned char*>(data);
    std::uint64_t hash = seed;
    for (std::size_t i = 0; i < length; ++i) {
        hash ^= static_cast<std::uint64_t>(bytes[i]);
        hash *= 1099511628211ULL;
    }
    return hash;
}

inline double MedianOf(std::vector<double> samples) {
    if (samples.empty()) {
        return 0.0;
    }
    std::sort(samples.begin(), samples.end());
    const std::size_t n = samples.size();
    return (n & 1u) != 0u ? samples[n / 2]
                          : (samples[n / 2 - 1] + samples[n / 2]) * 0.5;
}

using Clock = std::chrono::steady_clock;

inline double ElapsedNs(const Clock::time_point& start,
                        const Clock::time_point& end) {
    return std::chrono::duration<double, std::nano>(end - start).count();
}

void RegisterHftCases(std::vector<BenchCase>& cases);
void RegisterHighloadCases(std::vector<BenchCase>& cases);
void RegisterGfxCases(std::vector<BenchCase>& cases);
void RegisterGuiCases(std::vector<BenchCase>& cases);
void RegisterDriverCases(std::vector<BenchCase>& cases);
void RegisterTortureCases(std::vector<BenchCase>& cases);
void RegisterSfCases(std::vector<BenchCase>& cases);

} // namespace ftlbench
