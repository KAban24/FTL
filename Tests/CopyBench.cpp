// Copy/move throughput benchmark: FTL memory, containers and strings vs C/C++ STL.
// Measures raw memory primitives, overlapping moves, vector/string copy and shifts.

#include "ftl.hpp"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

using namespace ftl;
using Clock = std::chrono::steady_clock;

constexpr Size kMaxBytes = 1u << 20;

volatile Uint64 gSink = 0;
alignas(64) Uint8 gSource[kMaxBytes + 128];
alignas(64) Uint8 gDest[kMaxBytes + 128];
alignas(64) Uint8 gDest2[kMaxBytes + 128];
alignas(64) Uint8 gScanA[kMaxBytes];
alignas(64) Uint8 gScanB[kMaxBytes];

double SecondsSince(Clock::time_point start) {
    return std::chrono::duration<double>(Clock::now() - start).count();
}

inline void CompilerBarrier() noexcept {
#if defined(__GNUC__) || defined(__clang__)
    __asm__ __volatile__("" ::: "memory");
#endif
}

template <typename FtlFn, typename StdFn>
void BenchPair(const char* kind, const char* name, Size bytes, FtlFn&& ftlFn,
               StdFn&& stdFn) {
    constexpr double kTargetSeconds = 0.08;
    auto measure = [&](auto& fn) -> double {
        fn();
        fn();
        double elapsed = 0.0;
        int batch = 1;
        for (;;) {
            const Clock::time_point start = Clock::now();
            Uint64 acc = 0;
            for (int i = 0; i < batch; ++i) {
                CompilerBarrier();
                acc ^= static_cast<Uint64>(fn());
                CompilerBarrier();
            }
            elapsed = SecondsSince(start);
            gSink ^= acc;
            if (elapsed >= kTargetSeconds || batch >= (1 << 22)) {
                break;
            }
            if (elapsed < kTargetSeconds / 4.0) {
                batch *= 4;
            } else {
                batch *= 2;
            }
        }
        return elapsed / static_cast<double>(batch);
    };
    const double ftlSec = measure(ftlFn);
    const double stdSec = measure(stdFn);
    const double ftlGbs = static_cast<double>(bytes) / ftlSec / 1.0e9;
    const double stdGbs = static_cast<double>(bytes) / stdSec / 1.0e9;
    std::printf("COPY_BENCH kind=%-10s name=%-18s size=%8zu ftl_gbps=%7.3f "
                "std_gbps=%7.3f ftl_speedup=%6.2fx\n",
                kind, name, bytes, ftlGbs, stdGbs, ftlGbs / stdGbs);
}

void BenchMemory() {
    const Size sizes[] = {16u, 64u, 256u, 4096u, 65536u, 1048576u};
    for (Size size : sizes) {
        BenchPair("memcpy", "mem::Copy", size, [&]() -> Uint8 {
            (void)mem::Copy(gDest, gSource, size);
            return gDest[size / 2];
        }, [&]() -> Uint8 {
            (void)std::memcpy(gDest2, gSource, size);
            return gDest2[size / 2];
        });
        BenchPair("memmove", "mem::Move", size, [&]() -> Uint8 {
            (void)mem::Move(gSource + 37, gSource, size);
            return gSource[size / 2];
        }, [&]() -> Uint8 {
            (void)std::memmove(gSource + 37, gSource, size);
            return gSource[size / 2];
        });
        BenchPair("fill", "mem::Fill", size, [&]() -> Uint8 {
            (void)mem::Fill(gDest, 0x5A, size);
            return gDest[size / 2];
        }, [&]() -> Uint8 {
            (void)std::memset(gDest2, 0x5A, size);
            return gDest2[size / 2];
        });
        BenchPair("zero", "mem::Zero", size, [&]() -> Uint8 {
            (void)mem::Zero(gDest, size);
            return gDest[size / 2];
        }, [&]() -> Uint8 {
            (void)std::memset(gDest2, 0, size);
            return gDest2[size / 2];
        });
        BenchPair("equal", "mem::Equal", size, [&]() -> Uint8 {
            return static_cast<Uint8>(mem::Equal(gScanA, gScanB, size));
        }, [&]() -> Uint8 {
            return static_cast<Uint8>(std::memcmp(gScanA, gScanB, size) == 0);
        });
        BenchPair("findbyte", "mem::FindByte", size, [&]() -> Uint8 {
            return mem::FindByte(gScanA, 0x00, size) != nullptr ? 1u : 0u;
        }, [&]() -> Uint8 {
            return std::memchr(gScanA, 0x00, size) != nullptr ? 1u : 0u;
        });
    }
}

void BenchVector() {
    constexpr Size count = 1u << 18;
    std::vector<int> stdSource(count);
    for (Size i = 0; i < count; ++i) {
        stdSource[i] = static_cast<int>(i * 2654435761u);
    }
    ftl::vector<int> ftlSource;
    (void)ftlSource.reserve(count);
    for (int value : stdSource) {
        (void)ftlSource.push_back(value);
    }
    const Size bytes = count * sizeof(int);
    BenchPair("vec_copy", "copy_ctor", bytes, [&]() -> Uint64 {
        ftl::vector<int> copy(ftlSource);
        return static_cast<Uint64>(static_cast<Uint32>(copy[count / 2]));
    }, [&]() -> Uint64 {
        std::vector<int> copy(stdSource);
        return static_cast<Uint64>(static_cast<std::uint32_t>(copy[count / 2]));
    });
    ftl::vector<int> ftlDest(count);
    std::vector<int> stdDest(count);
    BenchPair("vec_copy", "copy_assign", bytes, [&]() -> Uint64 {
        ftlDest = ftlSource;
        return static_cast<Uint64>(static_cast<Uint32>(ftlDest[count / 2]));
    }, [&]() -> Uint64 {
        stdDest = stdSource;
        return static_cast<Uint64>(static_cast<std::uint32_t>(stdDest[count / 2]));
    });

    constexpr Size shifts = 512;
    constexpr Size shiftCount = 65536;
    ftl::vector<int> ftlShift;
    (void)ftlShift.resize(shiftCount);
    std::vector<int> stdShift(shiftCount);
    for (Size i = 0; i < shiftCount; ++i) {
        ftlShift[i] = static_cast<int>(i);
        stdShift[i] = static_cast<int>(i);
    }
    BenchPair("vec_shift", "insert_front", shiftCount * shifts * sizeof(int),
              [&]() -> Uint64 {
                  (void)ftlShift.insert(0u, 7);
                  (void)ftlShift.erase(ftlShift.size() - 1u);
                  return static_cast<Uint64>(ftlShift[0]);
              }, [&]() -> Uint64 {
                  stdShift.insert(stdShift.begin(), 7);
                  stdShift.erase(stdShift.end() - 1);
                  return static_cast<std::uint64_t>(stdShift[0]);
              });
}

void BenchString() {
    const Size sizes[] = {15u, 16u, 64u, 4096u, 65536u};
    for (Size size : sizes) {
        std::string stdSource(size, 'x');
        for (Size i = 0; i < size; ++i) {
            stdSource[i] = static_cast<char>('a' + (i % 26u));
        }
        ftl::string ftlSource(stdSource.data(), size);
        BenchPair("str_copy", "copy_ctor", size, [&]() -> Uint8 {
            ftl::string copy(ftlSource);
            return static_cast<Uint8>(copy.data()[size / 2]);
        }, [&]() -> Uint8 {
            std::string copy(stdSource);
            return static_cast<Uint8>(copy[size / 2]);
        });
    }
    ftl::string ftlBuild;
    std::string stdBuild;
    BenchPair("str_append", "append_13B", 13u, [&]() -> Uint8 {
        ftlBuild.clear();
        (void)ftlBuild.append("SET k123 4567 ", 13u);
        return static_cast<Uint8>(ftlBuild.data()[3]);
    }, [&]() -> Uint8 {
        stdBuild.clear();
        stdBuild.append("SET k123 4567 ", 13u);
        return static_cast<Uint8>(stdBuild[3]);
    });
}

} // namespace

int main() {
    for (Size i = 0; i < sizeof(gSource); ++i) {
        gSource[i] = static_cast<Uint8>((i * 37u + 11u) & 0xFFu);
    }
    for (Size i = 0; i < sizeof(gDest); ++i) {
        gDest[i] = static_cast<Uint8>((i * 17u + 3u) & 0xFFu);
    }
    for (Size i = 0; i < kMaxBytes; ++i) {
        gScanA[i] = 0x5Au;
        gScanB[i] = 0x5Au;
    }
    BenchMemory();
    BenchVector();
    BenchString();
    return static_cast<int>(gSink & 1u);
}
