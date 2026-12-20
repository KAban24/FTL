// Benchmark: FTL algorithms vs STL and forced-vectorized sum vs scalar loop.
// Бенчмарк: алгоритмы FTL против STL и векторизованная сумма против скалярной.

#include "algorithms.hpp"
#include "vectorize.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

volatile std::uint64_t gSink = 0;

constexpr std::size_t kSumElements = 65536;
constexpr int kSumRepeats = 256;

alignas(32) std::uint32_t gSumData[kSumElements];

double ElapsedNs(Clock::time_point start, Clock::time_point end) {
    return std::chrono::duration<double, std::nano>(end - start).count();
}

std::uint32_t NextRandom(std::uint32_t& state) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

FTL_VECTORIZE_ZONE_BEGIN

FTL_TARGET_AVX2
static std::uint32_t VectorizedSum(const std::uint32_t* FTL_RESTRICT data,
                                   std::size_t count) noexcept {
    const std::uint32_t* aligned = FTL_ASSUME_ALIGNED(data, 32);
    std::uint32_t sum = 0;
    FTL_VECTORIZE_LOOP_BEGIN
    for (std::size_t i = 0; i < count; ++i) {
        sum += aligned[i];
    }
    FTL_VECTORIZE_LOOP_END
    return sum;
}

FTL_VECTORIZE_ZONE_END

#if defined(__GNUC__) && !defined(__clang__)
#  pragma GCC push_options
#  pragma GCC optimize("no-tree-vectorize")
#endif

static FTL_TARGET_SCALAR std::uint32_t PlainSum(const std::uint32_t* data,
                                                std::size_t count) noexcept {
    std::uint32_t sum = 0;
#if defined(__clang__)
#  pragma clang loop vectorize(disable) interleave(disable)
#endif
    for (std::size_t i = 0; i < count; ++i) {
        sum += data[i];
    }
    return sum;
}

#if defined(__GNUC__) && !defined(__clang__)
#  pragma GCC pop_options
#endif

bool CpuHasAvx2() {
#if (defined(__x86_64__) || defined(__i386__)) && \
    (defined(__GNUC__) || defined(__clang__))
    __builtin_cpu_init();
    return __builtin_cpu_supports("avx2") != 0;
#else
    return false;
#endif
}

template <typename Fn>
double MeasureBestNsPerElement(std::size_t elements, Fn&& fn, int rounds = 9) {
    fn();
    double best = 1.0e300;
    for (int round = 0; round < rounds; ++round) {
        const Clock::time_point start = Clock::now();
        fn();
        const Clock::time_point end = Clock::now();
        const double nsPerElement = ElapsedNs(start, end) / static_cast<double>(elements);
        if (nsPerElement < best) {
            best = nsPerElement;
        }
    }
    return best;
}

void BenchSort() {
    const std::size_t sizes[] = {1000, 10000, 100000};
    for (std::size_t size : sizes) {
        std::vector<int> original(size);
        std::uint32_t state = 0x13579bdfu;
        for (std::size_t i = 0; i < size; ++i) {
            original[i] = static_cast<int>(NextRandom(state) % 1000000u);
        }
        const int rounds = 9;
        double bestFtl = 1.0e300;
        double bestStd = 1.0e300;
        for (int round = 0; round < rounds + 1; ++round) {
            std::vector<int> work = original;
            Clock::time_point start = Clock::now();
            ftl::Sort(work.data(), work.size());
            Clock::time_point end = Clock::now();
            if (!std::is_sorted(work.begin(), work.end())) {
                std::printf("sort correctness failure\n");
                return;
            }
            if (round > 0) {
                const double ns =
                    ElapsedNs(start, end) / static_cast<double>(size);
                if (ns < bestFtl) {
                    bestFtl = ns;
                }
            }
            gSink ^= static_cast<std::uint64_t>(work[size / 2]);

            work = original;
            start = Clock::now();
            std::sort(work.begin(), work.end());
            end = Clock::now();
            if (round > 0) {
                const double ns =
                    ElapsedNs(start, end) / static_cast<double>(size);
                if (ns < bestStd) {
                    bestStd = ns;
                }
            }
            gSink ^= static_cast<std::uint64_t>(work[size / 2]);
        }
        const double speedup = bestFtl > 0.0 ? bestStd / bestFtl : 0.0;
        std::printf("sort n=%6zu: ftl=%7.2f ns/elem std=%7.2f ns/elem "
                    "speedup(std/ftl)=%.2fx\n",
                    size, bestFtl, bestStd, speedup);
    }
}

void BenchSum() {
    for (std::size_t i = 0; i < kSumElements; ++i) {
        gSumData[i] = static_cast<std::uint32_t>((i * 2654435761u) >> 16);
    }
    std::uint32_t reference = 0;
    for (std::size_t i = 0; i < kSumElements; ++i) {
        reference += gSumData[i];
    }
    if (PlainSum(gSumData, kSumElements) != reference) {
        std::printf("plain sum correctness failure\n");
        return;
    }
    const bool hasAvx2 = CpuHasAvx2();
    if (hasAvx2 && VectorizedSum(gSumData, kSumElements) != reference) {
        std::printf("vectorized sum correctness failure\n");
        return;
    }

    using SumFn = std::uint32_t (*)(const std::uint32_t*, std::size_t) noexcept;
    volatile SumFn plainPtr = &PlainSum;
    for (int repeat = 0; repeat < 2; ++repeat) {
        gSink ^= plainPtr(gSumData, kSumElements);
    }
    double bestPlain = 1.0e300;
    const int rounds = 9;
    const std::size_t workElements = kSumElements * static_cast<std::size_t>(kSumRepeats);
    for (int round = 0; round < rounds; ++round) {
        const Clock::time_point start = Clock::now();
        for (int repeat = 0; repeat < kSumRepeats; ++repeat) {
            gSink ^= plainPtr(gSumData, kSumElements);
        }
        const Clock::time_point end = Clock::now();
        const double ns = ElapsedNs(start, end) / static_cast<double>(workElements);
        if (ns < bestPlain) {
            bestPlain = ns;
        }
    }

    double bestVector = 0.0;
    double speedup = 0.0;
    if (hasAvx2) {
        volatile SumFn vectorPtr = &VectorizedSum;
        for (int repeat = 0; repeat < 2; ++repeat) {
            gSink ^= vectorPtr(gSumData, kSumElements);
        }
        bestVector = 1.0e300;
        for (int round = 0; round < rounds; ++round) {
            const Clock::time_point start = Clock::now();
            for (int repeat = 0; repeat < kSumRepeats; ++repeat) {
                gSink ^= vectorPtr(gSumData, kSumElements);
            }
            const Clock::time_point end = Clock::now();
            const double ns = ElapsedNs(start, end) / static_cast<double>(workElements);
            if (ns < bestVector) {
                bestVector = ns;
            }
        }
        speedup = bestVector > 0.0 ? bestPlain / bestVector : 0.0;
        std::printf("sum n=%zu (AVX2): vectorized=%.4f ns/elem plain=%.4f ns/elem "
                    "speedup(plain/vec)=%.2fx\n",
                    kSumElements, bestVector, bestPlain, speedup);
    } else {
        std::printf("sum n=%zu: AVX2 unavailable, plain=%.4f ns/elem\n",
                    kSumElements, bestPlain);
    }
}

} // namespace

int main() {
    BenchSort();
    BenchSum();
    return 0;
}
