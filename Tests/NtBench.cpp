#if !defined(_WIN32) && !defined(__EMSCRIPTEN__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE 1
#endif

#include "mt.hpp"
#include "nt.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <mutex>
#include <thread>
#include <vector>

#if defined(__linux__)
#include <sched.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#endif

namespace {

using ftl::IntPtr;
using ftl::Size;
using ftl::Uint32;
using ftl::Uint64;
using ftl::Uint8;
using Clock = std::chrono::steady_clock;
namespace nt = ftl::nt;

constexpr int kRounds = 5;

volatile Uint64 gBenchSink = 0;
std::vector<int> gAllowedCpus;

void InitCpuList() {
#if defined(__linux__)
    cpu_set_t set;
    CPU_ZERO(&set);
    if (sched_getaffinity(0, sizeof(set), &set) == 0) {
        for (int cpu = 0; cpu < CPU_SETSIZE; ++cpu) {
            if (CPU_ISSET(static_cast<Size>(cpu), &set)) {
                gAllowedCpus.push_back(cpu);
            }
        }
    }
#endif
}

void PinToSlot(int slot) {
#if defined(__linux__)
    if (gAllowedCpus.empty()) {
        return;
    }
    const int cpu =
        gAllowedCpus[static_cast<Size>(slot) % gAllowedCpus.size()];
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(static_cast<Size>(cpu), &set);
    (void)sched_setaffinity(0, sizeof(set), &set);
#else
    (void)slot;
#endif
}

inline void CpuPause() {
#if (defined(__GNUC__) || defined(__clang__)) && \
    (defined(__x86_64__) || defined(__i386__))
    __builtin_ia32_pause();
#elif (defined(__GNUC__) || defined(__clang__)) && \
    (defined(__aarch64__) || defined(__arm__))
    __asm__ volatile("yield" ::: "memory");
#else
    std::atomic_signal_fence(std::memory_order_seq_cst);
#endif
}

template <typename Value>
inline void KeepValue(Value value) {
#if defined(__GNUC__) || defined(__clang__)
    __asm__ volatile("" : : "r"(value) : "memory");
#else
    (void)value;
#endif
}

inline void KeepPointer(const void* pointer) {
#if defined(__GNUC__) || defined(__clang__)
    __asm__ volatile("" : : "r"(pointer) : "memory");
#else
    (void)pointer;
#endif
}

[[noreturn]] void AbortBench(const char* what) {
    std::fprintf(stderr, "NtBench fatal: %s\n", what);
    std::fflush(stderr);
    std::abort();
}

template <typename Function>
double BestSeconds(Function&& function, int rounds = kRounds) {
    function();
    double best = (std::numeric_limits<double>::max)();
    for (int round = 0; round < rounds; ++round) {
        const auto start = Clock::now();
        function();
        const auto end = Clock::now();
        const double seconds =
            std::chrono::duration<double>(end - start).count();
        if (seconds < best) {
            best = seconds;
        }
    }
    return best;
}

template <typename Function>
double BestNsPerOp(Uint64 operations, Function&& function) {
    return BestSeconds(function) * 1e9 / static_cast<double>(operations);
}

template <typename Function>
double RunParallelOnce(int threadCount, Function&& function) {
    std::atomic<int> ready{0};
    std::atomic<bool> go{false};
    std::vector<std::thread> threads;
    threads.reserve(static_cast<Size>(threadCount));
    for (int t = 0; t < threadCount; ++t) {
        threads.emplace_back([&, t] {
            PinToSlot(t);
            ready.fetch_add(1, std::memory_order_release);
            while (!go.load(std::memory_order_acquire)) {
                CpuPause();
                std::this_thread::yield();
            }
            function(t);
        });
    }
    while (ready.load(std::memory_order_acquire) < threadCount) {
        std::this_thread::yield();
    }
    const auto start = Clock::now();
    go.store(true, std::memory_order_release);
    for (std::thread& thread : threads) {
        thread.join();
    }
    const auto end = Clock::now();
    return std::chrono::duration<double>(end - start).count();
}

template <typename Function>
double BestParallelSeconds(int threadCount, Function&& function,
                           int rounds = kRounds) {
    double best = (std::numeric_limits<double>::max)();
    for (int round = 0; round <= rounds; ++round) {
        const double seconds = RunParallelOnce(threadCount, function);
        if (round > 0 && seconds < best) {
            best = seconds;
        }
    }
    return best;
}

void PrintWinnerRatio(const char* label, double libcNs, double rawNs) {
    const double ratio = libcNs > 0.0 ? rawNs / libcNs : 0.0;
    std::printf("%-34s %10.2f %10.2f %9.2fx %s\n", label, libcNs, rawNs,
                ratio, rawNs < libcNs ? "raw faster" : "libc faster");
}

// ---------------------------------------------------------------------------
// Raw syscall vs libc wrapper / Сырой вызов против обёртки libc
// ---------------------------------------------------------------------------
#if FTL_NT_LINUX

void* RawMap(Size size) {
    const long raw = nt::linux_sys::RawMmap(
        nullptr, size, nt::linux_sys::ProtRead | nt::linux_sys::ProtWrite,
        nt::linux_sys::MapPrivate | nt::linux_sys::MapAnonymousFlag, -1, 0);
    if (nt::linux_sys::IsSyscallError(raw)) {
        return nullptr;
    }
    return reinterpret_cast<void*>(static_cast<IntPtr>(raw));
}

long RawUnmap(void* pointer, Size size) {
    return nt::linux_sys::RawMunmap(pointer, size);
}

void* LibcMap(Size size) {
    void* const pointer = ::mmap(nullptr, size, PROT_READ | PROT_WRITE,
                                 MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return pointer == MAP_FAILED ? nullptr : pointer;
}

int LibcUnmap(void* pointer, Size size) {
    return ::munmap(pointer, size);
}

struct SyscallPairResult {
    double libcNs = 0.0;
    double rawNs = 0.0;
};

struct SyscallBenchResults {
    SyscallPairResult mmap4k;
    SyscallPairResult mmap64k;
    SyscallPairResult mmap1m;
    SyscallPairResult gettidGlibc;
    SyscallPairResult gettidLibcSyscall;
    SyscallPairResult clockGettime;
    double futexWakeNs = 0.0;
};

SyscallPairResult BenchMmapPair(Size size, Uint64 rawOps, Uint64 libcOps) {
    SyscallPairResult result;
    result.rawNs = BestNsPerOp(rawOps, [size, rawOps] {
        for (Uint64 i = 0; i < rawOps; ++i) {
            void* pointer = RawMap(size);
            if (pointer == nullptr) {
                AbortBench("raw mmap failed");
            }
            *static_cast<volatile Uint8*>(pointer) = 1;
            const long unmapped = RawUnmap(pointer, size);
            if (unmapped != 0) {
                AbortBench("raw munmap failed");
            }
        }
    });
    result.libcNs = BestNsPerOp(libcOps, [size, libcOps] {
        for (Uint64 i = 0; i < libcOps; ++i) {
            void* pointer = LibcMap(size);
            if (pointer == nullptr) {
                AbortBench("libc mmap failed");
            }
            *static_cast<volatile Uint8*>(pointer) = 1;
            const int unmapped = LibcUnmap(pointer, size);
            if (unmapped != 0) {
                AbortBench("libc munmap failed");
            }
        }
    });
    return result;
}

void BenchSyscalls(SyscallBenchResults& results) {
    std::printf(
        "\n== raw Linux syscall vs libc wrapper (best of %d, warmup included) ==\n",
        kRounds);
    std::printf("%-34s %10s %10s %10s  %s\n", "operation", "libc ns", "raw ns",
                "raw/libc", "winner");

    results.mmap4k = BenchMmapPair(4096, 12000, 12000);
    PrintWinnerRatio("mmap+munmap 4KiB", results.mmap4k.libcNs,
                     results.mmap4k.rawNs);
    results.mmap64k = BenchMmapPair(65536, 8000, 8000);
    PrintWinnerRatio("mmap+munmap 64KiB", results.mmap64k.libcNs,
                     results.mmap64k.rawNs);
    results.mmap1m = BenchMmapPair(1024 * 1024, 2500, 2500);
    PrintWinnerRatio("mmap+munmap 1MiB", results.mmap1m.libcNs,
                     results.mmap1m.rawNs);

    constexpr Uint64 gettidOps = 200000;
    results.gettidGlibc.libcNs = BestNsPerOp(gettidOps, [] {
        long sum = 0;
        for (Uint64 i = 0; i < gettidOps; ++i) {
            sum += static_cast<long>(::gettid());
        }
        KeepValue(sum);
    });
    results.gettidGlibc.rawNs = BestNsPerOp(gettidOps, [] {
        long sum = 0;
        for (Uint64 i = 0; i < gettidOps; ++i) {
            sum += nt::linux_sys::RawGettid();
        }
        KeepValue(sum);
    });
    PrintWinnerRatio("gettid (glibc gettid vs raw)",
                     results.gettidGlibc.libcNs,
                     results.gettidGlibc.rawNs);

    results.gettidLibcSyscall.libcNs = BestNsPerOp(gettidOps, [] {
        long sum = 0;
        for (Uint64 i = 0; i < gettidOps; ++i) {
            sum += ::syscall(SYS_gettid);
        }
        KeepValue(sum);
    });
    results.gettidLibcSyscall.rawNs = results.gettidGlibc.rawNs;
    PrintWinnerRatio("gettid (libc syscall() vs raw)",
                     results.gettidLibcSyscall.libcNs,
                     results.gettidLibcSyscall.rawNs);

    constexpr Uint64 clockOps = 1200000;
    results.clockGettime.libcNs = BestNsPerOp(clockOps, [] {
        struct timespec timestamp {};
        for (Uint64 i = 0; i < clockOps; ++i) {
            if (::clock_gettime(CLOCK_MONOTONIC, &timestamp) != 0) {
                AbortBench("libc clock_gettime failed");
            }
        }
        gBenchSink = static_cast<Uint64>(timestamp.tv_nsec);
    });
    results.clockGettime.rawNs = BestNsPerOp(clockOps, [] {
        nt::Timespec timestamp;
        for (Uint64 i = 0; i < clockOps; ++i) {
            const long raw = nt::linux_sys::RawClockGettime(
                nt::linux_sys::ClockMonotonic, &timestamp);
            if (raw != 0) {
                AbortBench("raw clock_gettime failed");
            }
        }
        gBenchSink = static_cast<Uint64>(timestamp.nanoseconds);
    });
    PrintWinnerRatio("clock_gettime monotonic (vDSO)",
                     results.clockGettime.libcNs, results.clockGettime.rawNs);

    constexpr Uint64 futexWakeOps = 300000;
    alignas(64) std::atomic<Uint32> futexWord{0};
    Uint32* const word = reinterpret_cast<Uint32*>(&futexWord);
    const double wakeNs = BestNsPerOp(futexWakeOps, [word] {
        long sum = 0;
        for (Uint64 i = 0; i < futexWakeOps; ++i) {
            sum += nt::linux_sys::RawFutex(
                word, nt::linux_sys::FutexWakePrivateOp, 1, nullptr, nullptr, 0);
        }
        KeepValue(sum);
    });
    results.futexWakeNs = wakeNs;
    std::printf("%-34s %10s %10.2f %10s  %s\n",
                "futex wake private (no waiters)", "n/a", wakeNs, "n/a",
                "raw syscall only");
}

#endif // FTL_NT_LINUX

// ---------------------------------------------------------------------------
// Mutex benchmarks / Замеры мьютексов
// ---------------------------------------------------------------------------

template <typename Lock>
double BenchUncontendedNs(Uint64 operations) {
    Lock lock;
    return BestNsPerOp(operations, [&lock, operations] {
        for (Uint64 i = 0; i < operations; ++i) {
            lock.lock();
            lock.unlock();
        }
        KeepPointer(&lock);
    });
}

template <typename Lock>
double BenchContendedMops(int threadCount, int perThread) {
    Lock lock;
    volatile Uint64 counter = 0;
    const Uint64 totalOperations =
        static_cast<Uint64>(threadCount) * static_cast<Uint64>(perThread);
    const double bestSeconds =
        BestParallelSeconds(threadCount, [&lock, &counter, perThread](int) {
            for (int i = 0; i < perThread; ++i) {
                lock.lock();
                counter = counter + 1;
                lock.unlock();
            }
        });
    gBenchSink = counter;
    if (bestSeconds <= 0.0) {
        return 0.0;
    }
    return static_cast<double>(totalOperations) / bestSeconds / 1e6;
}

struct MutexBenchResults {
    double ntUncontendedNs = 0.0;
    double ftlUncontendedNs = 0.0;
    double stdUncontendedNs = 0.0;
    double ntContendedMops[3] = {};
    double ftlContendedMops[3] = {};
    double stdContendedMops[3] = {};
};

void BenchMutexes(MutexBenchResults& results) {
    std::printf(
        "\n== mutex uncontended lock/unlock, single thread, best of %d (ns/op) ==\n",
        kRounds);
    const Uint64 uncontendedOps = 400000;
    results.ntUncontendedNs =
        BenchUncontendedNs<nt::Mutex>(uncontendedOps);
    results.ftlUncontendedNs =
        BenchUncontendedNs<ftl::mt::Mutex>(uncontendedOps);
    results.stdUncontendedNs =
        BenchUncontendedNs<std::mutex>(uncontendedOps);
    std::printf("%-30s %12s\n", "variant", "ns/op");
    std::printf("%-30s %12.2f\n", "ftl::nt::Mutex (raw futex)",
                results.ntUncontendedNs);
    std::printf("%-30s %12.2f\n", "ftl::mt::Mutex (libc syscall futex)",
                results.ftlUncontendedNs);
    std::printf("%-30s %12.2f\n", "std::mutex", results.stdUncontendedNs);

    std::printf(
        "\n== mutex contended short critical section, best of %d (Mops/s) ==\n",
        kRounds);
    const int threadCounts[3] = {2, 4, 8};
    const int perThreadBase = 200000;
    std::printf("%-8s %14s %14s %14s  %s\n", "threads", "nt::Mutex",
                "ftl::mt::Mutex", "std::mutex", "best");
    for (int index = 0; index < 3; ++index) {
        const int threads = threadCounts[index];
        int perThread = perThreadBase / threads;
        if (perThread < 2000) {
            perThread = 2000;
        }
        results.ntContendedMops[index] =
            BenchContendedMops<nt::Mutex>(threads, perThread);
        results.ftlContendedMops[index] =
            BenchContendedMops<ftl::mt::Mutex>(threads, perThread);
        results.stdContendedMops[index] =
            BenchContendedMops<std::mutex>(threads, perThread);
        const double ntValue = results.ntContendedMops[index];
        const double ftlValue = results.ftlContendedMops[index];
        const double stdValue = results.stdContendedMops[index];
        const char* best = "nt::Mutex";
        double bestValue = ntValue;
        if (ftlValue > bestValue) {
            best = "ftl::mt::Mutex";
            bestValue = ftlValue;
        }
        if (stdValue > bestValue) {
            best = "std::mutex";
            bestValue = stdValue;
        }
        std::printf("%-8d %14.2f %14.2f %14.2f  %s\n", threads, ntValue,
                    ftlValue, stdValue, best);
    }
}

// ---------------------------------------------------------------------------
// Allocator benchmarks / Замеры аллокаторов
// ---------------------------------------------------------------------------

double BenchAllocPairSingle(int kind, Size size, Uint64 operations) {
    if (kind == 0) {
        nt::NativeAllocator allocator;
        return BestNsPerOp(operations, [&allocator, size, operations] {
            for (Uint64 i = 0; i < operations; ++i) {
                Uint8* pointer = static_cast<Uint8*>(
                    allocator.Allocate(size));
                if (pointer == nullptr) {
                    AbortBench("NativeAllocator allocate failed");
                }
                *static_cast<volatile Uint8*>(pointer) = 1;
                KeepPointer(pointer);
                allocator.Deallocate(pointer);
            }
        });
    }
    if (kind == 1) {
        return BestNsPerOp(operations, [size, operations] {
            for (Uint64 i = 0; i < operations; ++i) {
                Uint8* pointer =
                    static_cast<Uint8*>(ftl::mt::alloc(size));
                if (pointer == nullptr) {
                    AbortBench("ftl::mt::alloc failed");
                }
                *static_cast<volatile Uint8*>(pointer) = 1;
                KeepPointer(pointer);
                ftl::mt::dealloc(pointer);
            }
        });
    }
    if (kind == 2) {
        return BestNsPerOp(operations, [size, operations] {
            for (Uint64 i = 0; i < operations; ++i) {
                Uint8* pointer = static_cast<Uint8*>(std::malloc(size));
                if (pointer == nullptr) {
                    AbortBench("std::malloc failed");
                }
                *static_cast<volatile Uint8*>(pointer) = 1;
                KeepPointer(pointer);
                std::free(pointer);
            }
        });
    }
#if FTL_NT_LINUX
    return BestNsPerOp(operations, [size, operations] {
        for (Uint64 i = 0; i < operations; ++i) {
            void* pointer = RawMap(size);
            if (pointer == nullptr) {
                AbortBench("raw mmap failed");
            }
            *static_cast<volatile Uint8*>(pointer) = 1;
            KeepPointer(pointer);
            if (RawUnmap(pointer, size) != 0) {
                AbortBench("raw munmap failed");
            }
        }
    });
#else
    (void)size;
    return 0.0;
#endif
}

struct AllocPairRow {
    Size size = 0;
    double ntNs = 0.0;
    double ftlNs = 0.0;
    double mallocNs = 0.0;
    double mmapNs = 0.0;
};

struct AllocBenchResults {
    AllocPairRow rows[7] = {};
    double ntThreadedMops[2] = {};
    double ftlThreadedMops[2] = {};
    double mallocThreadedMops[2] = {};
};

double BenchAllocPairParallel(int kind, Size size, int threadCount,
                              int perThread) {
    const Uint64 totalOperations =
        static_cast<Uint64>(threadCount) * static_cast<Uint64>(perThread);
    nt::NativeAllocator allocator;
    const double bestSeconds = BestParallelSeconds(
        threadCount, [kind, &allocator, size, perThread](int) {
            for (int i = 0; i < perThread; ++i) {
                void* pointer = nullptr;
                if (kind == 0) {
                    pointer = allocator.Allocate(size);
                } else if (kind == 1) {
                    pointer = ftl::mt::alloc(size);
                } else {
                    pointer = std::malloc(size);
                }
                if (pointer == nullptr) {
                    AbortBench("parallel allocator allocate failed");
                }
                *static_cast<volatile Uint8*>(pointer) = 1;
                KeepPointer(pointer);
                if (kind == 0) {
                    allocator.Deallocate(pointer);
                } else if (kind == 1) {
                    ftl::mt::dealloc(pointer);
                } else {
                    std::free(pointer);
                }
            }
        });
    if (bestSeconds <= 0.0) {
        return 0.0;
    }
    return static_cast<double>(totalOperations) / bestSeconds / 1e6;
}

void BenchAllocators(AllocBenchResults& results) {
    std::printf(
        "\n== alloc+dealloc hot pair, single thread, best of %d (ns/op) ==\n",
        kRounds);
    std::printf("%-10s %12s %14s %12s %12s  %s\n", "size", "NativeAlloc",
                "ftl::mt::alloc", "malloc", "raw mmap", "best");
    const Size sizes[7] = {16, 64, 256, 1024, 4096, 65536, 1024 * 1024};
    const Uint64 ops[7] = {300000, 300000, 250000, 200000, 120000, 30000,
                           5000};
    const Uint64 mmapOps[7] = {12000, 10000, 8000, 6000, 5000, 4000, 2000};
    for (int index = 0; index < 7; ++index) {
        const Size size = sizes[index];
        AllocPairRow& row = results.rows[index];
        row.size = size;
        row.ntNs = BenchAllocPairSingle(0, size, ops[index]);
        row.ftlNs = BenchAllocPairSingle(1, size, ops[index]);
        row.mallocNs = BenchAllocPairSingle(2, size, ops[index]);
        row.mmapNs = BenchAllocPairSingle(3, size, mmapOps[index]);
        const char* best = "NativeAllocator";
        double bestValue = row.ntNs;
        if (row.ftlNs > 0.0 && row.ftlNs < bestValue) {
            best = "ftl::mt::alloc";
            bestValue = row.ftlNs;
        }
        if (row.mallocNs > 0.0 && row.mallocNs < bestValue) {
            best = "malloc";
            bestValue = row.mallocNs;
        }
        if (row.mmapNs > 0.0 && row.mmapNs < bestValue) {
            best = "raw mmap";
            bestValue = row.mmapNs;
        }
        char label[32];
        if (size >= 1024 * 1024) {
            std::snprintf(label, sizeof(label), "%zu MiB",
                          static_cast<size_t>(size / (1024 * 1024)));
        } else if (size >= 1024) {
            std::snprintf(label, sizeof(label), "%zu KiB",
                          static_cast<size_t>(size / 1024));
        } else {
            std::snprintf(label, sizeof(label), "%zu B",
                          static_cast<size_t>(size));
        }
        std::printf("%-10s %12.2f %14.2f %12.2f %12.2f  %s\n", label,
                    row.ntNs, row.ftlNs, row.mallocNs, row.mmapNs, best);
        (void)bestValue;
    }

    std::printf(
        "\n== alloc+dealloc hot pair, 4 threads, best of %d (Mops/s) ==\n",
        kRounds);
    std::printf("%-10s %14s %14s %12s  %s\n", "size", "NativeAlloc",
                "ftl::mt::alloc", "malloc", "best");
    const Size threadedSizes[2] = {64, 1024};
    const int threadCount = 4;
    const int perThread = 40000;
    for (int index = 0; index < 2; ++index) {
        const Size size = threadedSizes[index];
        results.ntThreadedMops[index] =
            BenchAllocPairParallel(0, size, threadCount, perThread);
        results.ftlThreadedMops[index] =
            BenchAllocPairParallel(1, size, threadCount, perThread);
        results.mallocThreadedMops[index] =
            BenchAllocPairParallel(2, size, threadCount, perThread);
        const char* best = "NativeAllocator";
        double bestValue = results.ntThreadedMops[index];
        if (results.ftlThreadedMops[index] > bestValue) {
            best = "ftl::mt::alloc";
            bestValue = results.ftlThreadedMops[index];
        }
        if (results.mallocThreadedMops[index] > bestValue) {
            best = "malloc";
            bestValue = results.mallocThreadedMops[index];
        }
        char label[32];
        std::snprintf(label, sizeof(label), "%zu B",
                      static_cast<size_t>(size));
        std::printf("%-10s %14.2f %14.2f %12.2f  %s\n", label,
                    results.ntThreadedMops[index],
                    results.ftlThreadedMops[index],
                    results.mallocThreadedMops[index], best);
    }
}

} // namespace

int main() {
    InitCpuList();
    PinToSlot(0);
    std::printf("NtBench: platform=%s backend=%s page=%llu granularity=%llu\n",
                nt::PlatformName(nt::CurrentPlatform()), nt::BackendName(),
                static_cast<unsigned long long>(nt::PageSize()),
                static_cast<unsigned long long>(nt::Granularity()));
    if (!gAllowedCpus.empty()) {
        std::printf("NtBench: pinned to CPU %d of %zu allowed CPUs\n",
                    gAllowedCpus[0], gAllowedCpus.size());
    } else {
        std::printf("NtBench: CPU affinity unavailable; running unpinned\n");
    }

    SyscallBenchResults syscallResults;
#if FTL_NT_LINUX
    BenchSyscalls(syscallResults);
#else
    (void)syscallResults;
    std::printf(
        "\n== raw Linux syscall comparison skipped on this platform ==\n");
#endif

    MutexBenchResults mutexResults;
    BenchMutexes(mutexResults);

    AllocBenchResults allocResults;
    BenchAllocators(allocResults);

    std::printf("\n== machine-readable summary ==\n");
    std::printf("SUMMARY backend=%s platform=%s rounds=%d\n", nt::BackendName(),
                nt::PlatformName(nt::CurrentPlatform()), kRounds);
#if FTL_NT_LINUX
    auto printSyscallSummary = [](const char* name,
                                  const SyscallPairResult& pair) {
        const double ratio = pair.libcNs > 0.0 ? pair.rawNs / pair.libcNs : 0.0;
        std::printf(
            "RESULT kind=syscall name=%s libc_ns=%.2f raw_ns=%.2f "
            "raw_over_libc=%.3f faster=%s\n",
            name, pair.libcNs, pair.rawNs, ratio,
            pair.rawNs < pair.libcNs ? "raw" : "libc");
    };
    printSyscallSummary("mmap_munmap_4KiB", syscallResults.mmap4k);
    printSyscallSummary("mmap_munmap_64KiB", syscallResults.mmap64k);
    printSyscallSummary("mmap_munmap_1MiB", syscallResults.mmap1m);
    printSyscallSummary("gettid_glibc", syscallResults.gettidGlibc);
    printSyscallSummary("gettid_libc_syscall",
                        syscallResults.gettidLibcSyscall);
    printSyscallSummary("clock_gettime_monotonic",
                        syscallResults.clockGettime);
    std::printf(
        "RESULT kind=futex_wake name=futex_wake_private_no_waiters raw_ns=%.2f\n",
        syscallResults.futexWakeNs);
#endif
    std::printf(
        "RESULT kind=mutex_uncontended ns nt=%.2f ftl_mt=%.2f std=%.2f "
        "fastest=%s\n",
        mutexResults.ntUncontendedNs, mutexResults.ftlUncontendedNs,
        mutexResults.stdUncontendedNs,
        mutexResults.ntUncontendedNs <= mutexResults.ftlUncontendedNs &&
                mutexResults.ntUncontendedNs <= mutexResults.stdUncontendedNs
            ? "nt"
            : (mutexResults.ftlUncontendedNs <= mutexResults.stdUncontendedNs
                   ? "ftl_mt"
                   : "std"));
    const int threadCounts[3] = {2, 4, 8};
    for (int index = 0; index < 3; ++index) {
        std::printf(
            "RESULT kind=mutex_contended threads=%d mops nt=%.2f ftl_mt=%.2f "
            "std=%.2f\n",
            threadCounts[index], mutexResults.ntContendedMops[index],
            mutexResults.ftlContendedMops[index],
            mutexResults.stdContendedMops[index]);
    }
    for (int index = 0; index < 7; ++index) {
        const AllocPairRow& row = allocResults.rows[index];
        std::printf(
            "RESULT kind=alloc_pair size=%zu ns nt=%.2f ftl_mt=%.2f "
            "malloc=%.2f raw_mmap=%.2f\n",
            static_cast<size_t>(row.size), row.ntNs, row.ftlNs, row.mallocNs,
            row.mmapNs);
    }
    const Size threadedSizes[2] = {64, 1024};
    for (int index = 0; index < 2; ++index) {
        std::printf(
            "RESULT kind=alloc_pair_4t size=%zu mops nt=%.2f ftl_mt=%.2f "
            "malloc=%.2f\n",
            static_cast<size_t>(threadedSizes[index]),
            allocResults.ntThreadedMops[index],
            allocResults.ftlThreadedMops[index],
            allocResults.mallocThreadedMops[index]);
    }
    return 0;
}
