#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE 1
#endif

#include "mt.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <new>
#include <shared_mutex>
#include <thread>
#include <type_traits>
#include <vector>

#if __cplusplus >= 202002L
#include <semaphore>
#endif

#if defined(__linux__)
#include <sched.h>
#endif

#if defined(__unix__) || defined(__APPLE__)
#include <cerrno>
#include <csignal>
#include <poll.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {

using ftl::Size;
using ftl::Uint64;
using Clock = std::chrono::steady_clock;
constexpr int kRounds = 5;

std::vector<int> gAllowedCpus;
bool gStlSharedDeadlocked = false;

void InitCpuList() {
#if defined(__linux__)
    cpu_set_t set;
    CPU_ZERO(&set);
    if (sched_getaffinity(0, sizeof(set), &set) == 0) {
        for (int cpu = 0; cpu < CPU_SETSIZE; ++cpu) {
            if (CPU_ISSET(cpu, &set)) {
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
    const int cpu = gAllowedCpus[static_cast<Size>(slot) % gAllowedCpus.size()];
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(cpu, &set);
    (void)sched_setaffinity(0, sizeof(set), &set);
#else
    (void)slot;
#endif
}

inline void CpuPause() {
#if defined(__x86_64__) || defined(__i386__)
    __builtin_ia32_pause();
#elif defined(__aarch64__)
    asm volatile("yield" ::: "memory");
#else
    asm volatile("" ::: "memory");
#endif
}

inline void Keep(void* pointer) {
#if defined(__GNUC__) || defined(__clang__)
    asm volatile("" : : "r"(pointer) : "memory");
#else
    static volatile void* sink = nullptr;
    sink = pointer;
#endif
}

inline void AbortNull(const char* what) {
    std::fprintf(stderr, "benchmark allocation failed: %s\n", what);
    std::fflush(stderr);
    std::abort();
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
double MeasureBest(int threadCount, Function&& function) {
    double best = 1e300;
    for (int round = 0; round < kRounds; ++round) {
        const double seconds =
            RunParallelOnce(threadCount, function);
        if (seconds < best) {
            best = seconds;
        }
    }
    return best;
}

// Runs a measurement in an isolated child on POSIX so a baseline that deadlocks
// (glibc std::shared_mutex mixed reader/writer stress) cannot hang the suite.
template <typename Function>
double MeasureBestIsolated(int threadCount, Function&& function,
                           int timeoutMs) {
#if defined(__unix__) || defined(__APPLE__)
    int fds[2] = {-1, -1};
    if (pipe(fds) != 0) {
        return MeasureBest(threadCount, function);
    }
    std::fflush(nullptr);
    const pid_t pid = fork();
    if (pid < 0) {
        close(fds[0]);
        close(fds[1]);
        return MeasureBest(threadCount, function);
    }
    if (pid == 0) {
        close(fds[0]);
        const double seconds = MeasureBest(threadCount, function);
        const char* data = reinterpret_cast<const char*>(&seconds);
        std::size_t remaining = sizeof(seconds);
        while (remaining > 0) {
            const ssize_t written = write(fds[1], data, remaining);
            if (written <= 0) {
                break;
            }
            data += written;
            remaining -= static_cast<std::size_t>(written);
        }
        close(fds[1]);
        _exit(0);
    }
    close(fds[1]);
    double seconds = -1.0;
    char* data = reinterpret_cast<char*>(&seconds);
    std::size_t remaining = sizeof(seconds);
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    bool timedOut = false;
    while (remaining > 0) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) {
            timedOut = true;
            break;
        }
        const auto waitMicros =
            std::chrono::duration_cast<std::chrono::microseconds>(deadline - now)
                .count();
        const int waitMs =
            waitMicros > 1000000 ? 1000 : static_cast<int>((waitMicros + 999) / 1000);
        struct pollfd pfd;
        pfd.fd = fds[0];
        pfd.events = POLLIN;
        pfd.revents = 0;
        const int ready = poll(&pfd, 1, waitMs);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            timedOut = true;
            break;
        }
        if (ready == 0) {
            continue;
        }
        const ssize_t got = read(fds[0], data, remaining);
        if (got <= 0) {
            break;
        }
        data += got;
        remaining -= static_cast<std::size_t>(got);
    }
    close(fds[0]);
    if (timedOut || remaining != 0) {
        (void)kill(pid, SIGKILL);
        int status = 0;
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
        }
        return -1.0;
    }
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        return -1.0;
    }
    return seconds;
#else
    (void)timeoutMs;
    return MeasureBest(threadCount, function);
#endif
}

void RowMops(const char* name, int threads, double ftlSeconds, double stlSeconds,
             double operations) {
    const double ftlMops = operations / ftlSeconds / 1e6;
    if (stlSeconds < 0.0) {
        std::printf("%-30s %2d  %10.2f %10s %9s\n", name, threads, ftlMops,
                    "n/a", "n/a");
        return;
    }
    const double stlMops = operations / stlSeconds / 1e6;
    const double speedup = stlSeconds / ftlSeconds;
    std::printf("%-30s %2d  %10.2f %10.2f %8.2fx\n", name, threads, ftlMops,
                stlMops, speedup);
}

void RowNs(const char* name, int threads, double ftlSeconds, double stlSeconds,
           double operations) {
    const double ftlNs = ftlSeconds * 1e9 / operations;
    if (stlSeconds < 0.0) {
        std::printf("%-30s %2d  %10.2f %10s %9s\n", name, threads, ftlNs, "n/a",
                    "n/a");
        return;
    }
    const double stlNs = stlSeconds * 1e9 / operations;
    const double speedup = stlSeconds > 0.0 ? stlNs / ftlNs : 0.0;
    std::printf("%-30s %2d  %10.2f %10.2f %8.2fx\n", name, threads, ftlNs,
                stlNs, speedup);
}

enum class AllocKind { Ftl, New, Malloc };

template <AllocKind Kind>
inline void* RawAlloc(Size size) {
    if constexpr (Kind == AllocKind::Ftl) {
        return ftl::mt::alloc(size);
    } else if constexpr (Kind == AllocKind::New) {
        return ::operator new(size);
    } else {
        return std::malloc(size);
    }
}

template <AllocKind Kind>
inline void RawDealloc(void* pointer) {
    if constexpr (Kind == AllocKind::Ftl) {
        ftl::mt::dealloc(pointer);
    } else if constexpr (Kind == AllocKind::New) {
        ::operator delete(pointer);
    } else {
        std::free(pointer);
    }
}

// Returns Mops/s * 1e6 operations normalized: operations / seconds.
double BenchHotPairRate(AllocKind kind, Size size, int threads, int iterations) {
    const double ops = static_cast<double>(threads) * iterations;
    if (kind == AllocKind::Ftl) {
        const double seconds = MeasureBest(threads, [=](int) {
            for (int i = 0; i < iterations; ++i) {
                void* pointer = RawAlloc<AllocKind::Ftl>(size);
                if (pointer == nullptr) {
                    AbortNull("hot pair ftl");
                }
                Keep(pointer);
                RawDealloc<AllocKind::Ftl>(pointer);
            }
        });
        return ops / seconds;
    }
    if (kind == AllocKind::New) {
        const double seconds = MeasureBest(threads, [=](int) {
            for (int i = 0; i < iterations; ++i) {
                void* pointer = RawAlloc<AllocKind::New>(size);
                Keep(pointer);
                RawDealloc<AllocKind::New>(pointer);
            }
        });
        return ops / seconds;
    }
    const double seconds = MeasureBest(threads, [=](int) {
        for (int i = 0; i < iterations; ++i) {
            void* pointer = RawAlloc<AllocKind::Malloc>(size);
            Keep(pointer);
            RawDealloc<AllocKind::Malloc>(pointer);
        }
    });
    return ops / seconds;
}

void BenchHotPair() {
    std::printf("\n== alloc+dealloc hot pair, best of %d rounds (Mops/s) ==\n",
                kRounds);
    std::printf("%-24s %2s  %10s %10s %10s  %8s %8s\n", "size", "T", "ftl",
                "new", "malloc", "vs new", "vs malloc");
    const Size sizes[] = {16, 64, 256, 1024, 4096};
    const int threadCounts[] = {1, 2, 4, 8, 12};
    const int iterations = 500000;
    for (Size size : sizes) {
        for (int threads : threadCounts) {
            const double ftlRate =
                BenchHotPairRate(AllocKind::Ftl, size, threads, iterations) / 1e6;
            const double newRate =
                BenchHotPairRate(AllocKind::New, size, threads, iterations) / 1e6;
            const double mallocRate =
                BenchHotPairRate(AllocKind::Malloc, size, threads, iterations) / 1e6;
            char label[64];
            std::snprintf(label, sizeof(label), "pair %zu", size);
            std::printf("%-24s %2d  %10.2f %10.2f %10.2f  %7.2fx %7.2fx\n",
                        label, threads, ftlRate, newRate, mallocRate,
                        ftlRate / newRate, ftlRate / mallocRate);
        }
    }
}

template <AllocKind Kind>
double BenchBatchKind(Size size, int threads, int batches, int batchSize) {
    const double ops = static_cast<double>(threads) * batches * batchSize;
    const double seconds = MeasureBest(threads, [=](int) {
        void* pointers[512];
        for (int b = 0; b < batches; ++b) {
            for (int i = 0; i < batchSize; ++i) {
                void* pointer = RawAlloc<Kind>(size);
                if constexpr (Kind == AllocKind::Ftl) {
                    if (pointer == nullptr) {
                        AbortNull("batch ftl");
                    }
                }
                Keep(pointer);
                pointers[i] = pointer;
            }
            for (int i = 0; i < batchSize; ++i) {
                Keep(pointers[i]);
                RawDealloc<Kind>(pointers[i]);
            }
        }
    });
    return ops / seconds;
}

void BenchBatch() {
    std::printf("\n== batch alloc N then free N (N=512), best of %d rounds (Mops/s) ==\n",
                kRounds);
    std::printf("%-24s %2s  %10s %10s %10s  %8s %8s\n", "size", "T", "ftl",
                "new", "malloc", "vs new", "vs malloc");
    const Size sizes[] = {64, 1024};
    const int threadCounts[] = {1, 2, 4, 8, 12};
    const int batches = 800;
    const int batchSize = 512;
    for (Size size : sizes) {
        for (int threads : threadCounts) {
            const double ftlRate =
                BenchBatchKind<AllocKind::Ftl>(size, threads, batches, batchSize) / 1e6;
            const double newRate =
                BenchBatchKind<AllocKind::New>(size, threads, batches, batchSize) / 1e6;
            const double mallocRate =
                BenchBatchKind<AllocKind::Malloc>(size, threads, batches, batchSize) / 1e6;
            char label[64];
            std::snprintf(label, sizeof(label), "batch %zu", size);
            std::printf("%-24s %2d  %10.2f %10.2f %10.2f  %7.2fx %7.2fx\n",
                        label, threads, ftlRate, newRate, mallocRate,
                        ftlRate / newRate, ftlRate / mallocRate);
        }
    }
}

struct BatchRing {
    static constexpr uint32_t kSlots = 64;
    static constexpr int kBatch = 32;
    void* Slots[kSlots][kBatch];
    alignas(64) std::atomic<uint64_t> Head{0};
    alignas(64) std::atomic<uint64_t> Tail{0};
};

template <AllocKind Kind>
double BenchCrossKind(int threads, Size allocSize, bool reverse,
                           int batchesPerPair, int batchSize) {
    const int pairs = threads / 2;
    const double ops =
        static_cast<double>(pairs) * batchesPerPair * batchSize;
    double best = 1e300;
    for (int round = 0; round < kRounds; ++round) {
        std::vector<BatchRing> rings(static_cast<Size>(pairs));
        const double seconds = RunParallelOnce(threads, [&](int tid) {
            const int pair = tid / 2;
            const int role = tid % 2;
            const bool allocator = reverse ? (role == 1) : (role == 0);
            BatchRing& ring = rings[static_cast<Size>(pair)];
            if (allocator) {
                uint64_t tail = 0;
                for (int b = 0; b < batchesPerPair; ++b) {
                    uint64_t head = ring.Head.load(std::memory_order_acquire);
                    while (tail - head >= BatchRing::kSlots) {
                        CpuPause();
                        head = ring.Head.load(std::memory_order_acquire);
                    }
                    const uint32_t slotIndex =
                        static_cast<uint32_t>(tail % BatchRing::kSlots);
                    for (int i = 0; i < batchSize; ++i) {
                        void* pointer = RawAlloc<Kind>(allocSize);
                        if constexpr (Kind == AllocKind::Ftl) {
                            if (pointer == nullptr) {
                                AbortNull("cross ftl");
                            }
                        }
                        if (allocSize >= (Size{1} << 20)) {
                            *static_cast<volatile unsigned char*>(pointer) =
                                static_cast<unsigned char>(b + i);
                        }
                        Keep(pointer);
                        ring.Slots[slotIndex][i] = pointer;
                    }
                    ++tail;
                    ring.Tail.store(tail, std::memory_order_release);
                }
            } else {
                uint64_t head = 0;
                int idle = 0;
                for (int b = 0; b < batchesPerPair; ++b) {
                    while (ring.Tail.load(std::memory_order_acquire) == head) {
                        CpuPause();
                        if ((++idle & 4095) == 0) {
                            std::this_thread::yield();
                        }
                    }
                    const uint32_t slotIndex =
                        static_cast<uint32_t>(head % BatchRing::kSlots);
                    for (int i = 0; i < batchSize; ++i) {
                        void* pointer = ring.Slots[slotIndex][i];
                        if (allocSize >= (Size{1} << 20)) {
                            volatile unsigned char value =
                                *static_cast<volatile unsigned char*>(pointer);
                            (void)value;
                        }
                        Keep(pointer);
                        RawDealloc<Kind>(pointer);
                    }
                    ++head;
                    ring.Head.store(head, std::memory_order_release);
                }
            }
        });
        if (seconds < best) {
            best = seconds;
        }
    }
    return ops / best;
}

void BenchCrossSmall() {
    std::printf("\n== cross-thread alloc -> free, best of %d rounds (Mops/s) ==\n",
                kRounds);
    std::printf("%-30s %2s  %10s %10s %10s  %8s %8s\n", "case", "T", "ftl",
                "new", "malloc", "vs new", "vs malloc");
    const Size sizes[] = {64, 1024};
    const int threadCounts[] = {2, 4, 8, 12};
    for (Size size : sizes) {
        for (int reverse = 0; reverse <= 1; ++reverse) {
            for (int threads : threadCounts) {
                const int batchesPerPair = 800;
                const int batchSize = BatchRing::kBatch;
                const double ftlRate =
                    BenchCrossKind<AllocKind::Ftl>(threads, size, reverse != 0,
                                                   batchesPerPair, batchSize) / 1e6;
                const double newRate =
                    BenchCrossKind<AllocKind::New>(threads, size, reverse != 0,
                                                   batchesPerPair, batchSize) / 1e6;
                const double mallocRate =
                    BenchCrossKind<AllocKind::Malloc>(threads, size, reverse != 0,
                                                      batchesPerPair, batchSize) / 1e6;
                char label[96];
                std::snprintf(label, sizeof(label), "xthread %zu %s", size,
                              reverse ? "rev" : "fwd");
                std::printf("%-30s %2d  %10.2f %10.2f %10.2f  %7.2fx %7.2fx\n",
                            label, threads, ftlRate, newRate, mallocRate,
                            ftlRate / newRate, ftlRate / mallocRate);
            }
        }
    }
}

template <AllocKind Kind>
double BenchLargePairKind(int threads, int iterations) {
    const Size size = Size{1} << 20;
    const double ops = static_cast<double>(threads) * iterations;
    const double seconds = MeasureBest(threads, [=](int) {
        for (int i = 0; i < iterations; ++i) {
            void* pointer = RawAlloc<Kind>(size);
            if constexpr (Kind == AllocKind::Ftl) {
                if (pointer == nullptr) {
                    AbortNull("large ftl");
                }
            }
            *static_cast<volatile unsigned char*>(pointer) =
                static_cast<unsigned char>(i);
            Keep(pointer);
            RawDealloc<Kind>(pointer);
        }
    });
    return ops / seconds;
}

void BenchLarge() {
    std::printf("\n== large 1 MiB alloc+dealloc per thread, best of %d rounds (Mops/s) ==\n",
                kRounds);
    std::printf("%-24s %2s  %10s %10s %10s  %8s %8s\n", "size", "T", "ftl",
                "new", "malloc", "vs new", "vs malloc");
    const int threadCounts[] = {1, 2, 4, 8, 12};
    const int iterations = 1024;
    for (int threads : threadCounts) {
        const double ftlRate =
            BenchLargePairKind<AllocKind::Ftl>(threads, iterations) / 1e6;
        const double newRate =
            BenchLargePairKind<AllocKind::New>(threads, iterations) / 1e6;
        const double mallocRate =
            BenchLargePairKind<AllocKind::Malloc>(threads, iterations) / 1e6;
        std::printf("%-24s %2d  %10.2f %10.2f %10.2f  %7.2fx %7.2fx\n",
                    "large 1MiB", threads, ftlRate, newRate, mallocRate,
                    ftlRate / newRate, ftlRate / mallocRate);
    }

    std::printf("\n== large 1 MiB cross-thread alloc/free, best of %d rounds (Mops/s) ==\n",
                kRounds);
    std::printf("%-30s %2s  %10s %10s %10s  %8s %8s\n", "case", "T", "ftl",
                "new", "malloc", "vs new", "vs malloc");
    const Size size = Size{1} << 20;
    const int threadCountsCross[] = {2, 4, 8, 12};
    const int batchesPerPair = 256;
    const int batchSize = 2;
    for (int reverse = 0; reverse <= 1; ++reverse) {
        for (int threads : threadCountsCross) {
            const double ftlRate =
                BenchCrossKind<AllocKind::Ftl>(threads, size, reverse != 0,
                                               batchesPerPair, batchSize) / 1e6;
            const double newRate =
                BenchCrossKind<AllocKind::New>(threads, size, reverse != 0,
                                               batchesPerPair, batchSize) / 1e6;
            const double mallocRate =
                BenchCrossKind<AllocKind::Malloc>(threads, size, reverse != 0,
                                                  batchesPerPair, batchSize) / 1e6;
            char label[96];
            std::snprintf(label, sizeof(label), "large xthread %s",
                          reverse ? "rev" : "fwd");
            std::printf("%-30s %2d  %10.2f %10.2f %10.2f  %7.2fx %7.2fx\n",
                        label, threads, ftlRate, newRate, mallocRate,
                        ftlRate / newRate, ftlRate / mallocRate);
        }
    }
}

void BenchMutex() {
    std::printf("\n== mutex uncontended lock/unlock, single thread, best of %d (ns/op, lower better) ==\n",
                kRounds);
    std::printf("%-30s %2s  %10s %10s %8s\n", "benchmark", "T", "ftl ns", "stl ns",
                "speedup");
    const int iters = 3000000;
    {
        ftl::mt::Mutex mutex;
        const double ftlSeconds = MeasureBest(1, [&](int) {
            for (int i = 0; i < iters; ++i) {
                mutex.lock();
                mutex.unlock();
            }
        });
        std::mutex stdMutex;
        const double stlSeconds = MeasureBest(1, [&](int) {
            for (int i = 0; i < iters; ++i) {
                stdMutex.lock();
                stdMutex.unlock();
            }
        });
        RowNs("mutex uncontended", 1, ftlSeconds, stlSeconds, iters);
    }
    {
        ftl::mt::SpinMutex mutex;
        const double ftlSeconds = MeasureBest(1, [&](int) {
            for (int i = 0; i < iters; ++i) {
                mutex.lock();
                mutex.unlock();
            }
        });
        std::mutex stdMutex;
        const double stlSeconds = MeasureBest(1, [&](int) {
            for (int i = 0; i < iters; ++i) {
                stdMutex.lock();
                stdMutex.unlock();
            }
        });
        RowNs("spin_mutex uncontended", 1, ftlSeconds, stlSeconds, iters);
    }

    std::printf("\n== mutex contended short critical section, best of %d (Mops/s) ==\n",
                kRounds);
    std::printf("%-30s %2s  %10s %10s %8s\n", "benchmark", "T", "ftl", "stl",
                "speedup");
    const int threadCounts[] = {2, 4, 8, 12};
    for (int threads : threadCounts) {
        int perThread = 400000 / threads;
        if (perThread < 2000) {
            perThread = 2000;
        }
        const double ops = static_cast<double>(threads) * perThread;
        {
            ftl::mt::Mutex mutex;
            std::atomic<Uint64> counter{0};
            const double ftlSeconds = MeasureBest(threads, [&](int) {
                for (int i = 0; i < perThread; ++i) {
                    mutex.lock();
                    const Uint64 value = counter.load(std::memory_order_relaxed);
                    counter.store(value + 1, std::memory_order_relaxed);
                    mutex.unlock();
                }
            });
            std::mutex stdMutex;
            std::atomic<Uint64> stdCounter{0};
            const double stlSeconds = MeasureBest(threads, [&](int) {
                for (int i = 0; i < perThread; ++i) {
                    stdMutex.lock();
                    const Uint64 value = stdCounter.load(std::memory_order_relaxed);
                    stdCounter.store(value + 1, std::memory_order_relaxed);
                    stdMutex.unlock();
                }
            });
            RowMops("mutex contended", threads, ftlSeconds, stlSeconds, ops);
        }
        {
            ftl::mt::SpinMutex mutex;
            std::atomic<Uint64> counter{0};
            const double ftlSeconds = MeasureBest(threads, [&](int) {
                for (int i = 0; i < perThread; ++i) {
                    mutex.lock();
                    const Uint64 value = counter.load(std::memory_order_relaxed);
                    counter.store(value + 1, std::memory_order_relaxed);
                    mutex.unlock();
                }
            });
            std::mutex stdMutex;
            std::atomic<Uint64> stdCounter{0};
            const double stlSeconds = MeasureBest(threads, [&](int) {
                for (int i = 0; i < perThread; ++i) {
                    stdMutex.lock();
                    const Uint64 value = stdCounter.load(std::memory_order_relaxed);
                    stdCounter.store(value + 1, std::memory_order_relaxed);
                    stdMutex.unlock();
                }
            });
            RowMops("spin_mutex contended", threads, ftlSeconds, stlSeconds, ops);
        }
    }
}

void BenchSharedMutex() {
    std::printf("\n== shared_mutex read-heavy (writers=N/4), best of %d (Mops/s) ==\n",
                kRounds);
    std::printf("%-30s %2s  %10s %10s %8s\n", "benchmark", "T", "ftl", "stl",
                "speedup");
    const int threadCounts[] = {1, 2, 4, 8, 12};
    for (int threads : threadCounts) {
        const int writers =
            threads == 1 ? 0 : (threads <= 4 ? 1 : threads / 4);
        int perThread = 300000 / threads;
        if (perThread < 2000) {
            perThread = 2000;
        }
        const double ops = static_cast<double>(threads) * perThread;
        {
            ftl::mt::SharedMutex mutex;
            Uint64 sharedValue = 0;
            const double ftlSeconds = MeasureBest(threads, [&](int tid) {
                if (tid < writers) {
                    for (int i = 0; i < perThread; ++i) {
                        mutex.lock();
                        ++sharedValue;
                        mutex.unlock();
                    }
                } else {
                    for (int i = 0; i < perThread; ++i) {
                        mutex.lock_shared();
                        volatile Uint64 value = sharedValue;
                        (void)value;
                        mutex.unlock_shared();
                    }
                }
            });
            double stlSeconds = -1.0;
            if (!gStlSharedDeadlocked) {
                std::shared_mutex stdMutex;
                Uint64 stdValue = 0;
                stlSeconds = MeasureBestIsolated(
                    threads,
                    [&](int tid) {
                        if (tid < writers) {
                            for (int i = 0; i < perThread; ++i) {
                                stdMutex.lock();
                                ++stdValue;
                                stdMutex.unlock();
                            }
                        } else {
                            for (int i = 0; i < perThread; ++i) {
                                stdMutex.lock_shared();
                                volatile Uint64 value = stdValue;
                                (void)value;
                                stdMutex.unlock_shared();
                            }
                        }
                    },
                    3000);
                if (stlSeconds < 0.0) {
                    gStlSharedDeadlocked = true;
                    std::printf("  note: std::shared_mutex timed out at T=%d "
                                "(baseline deadlock); remaining rows skipped\n",
                                threads);
                }
            }
            if (stlSeconds < 0.0) {
                const double ftlMops = ops / ftlSeconds / 1e6;
                std::printf("%-30s %2d  %10.2f %10s %8s\n",
                            "shared_mutex read-heavy", threads, ftlMops,
                            "deadlock", "n/a");
            } else {
                RowMops("shared_mutex read-heavy", threads, ftlSeconds,
                        stlSeconds, ops);
            }
        }
    }
}

void BenchAtomics() {
    std::printf("\n== Atomic<Uint64> fetch_add vs std::atomic, best of %d (Mops/s) ==\n",
                kRounds);
    std::printf("%-30s %2s  %10s %10s %8s\n", "benchmark", "T", "ftl", "stl",
                "speedup");
    const int threadCounts[] = {1, 2, 4, 8, 12};
    for (int threads : threadCounts) {
        int perThread = 5000000 / threads;
        if (perThread < 2000) {
            perThread = 2000;
        }
        const double ops = static_cast<double>(threads) * perThread;
        {
            ftl::mt::Atomic<Uint64> counter{0};
            std::atomic<Uint64> stdCounter{0};
            auto runFtl = [&] {
                return RunParallelOnce(threads, [&](int) {
                    for (int i = 0; i < perThread; ++i) {
                        (void)counter.fetch_add(
                            1, ftl::mt::MemoryOrder::Relaxed);
                    }
                });
            };
            auto runStl = [&] {
                return RunParallelOnce(threads, [&](int) {
                    for (int i = 0; i < perThread; ++i) {
                        (void)stdCounter.fetch_add(
                            1, std::memory_order_relaxed);
                    }
                });
            };
            double ftlSeconds = 1e300;
            double stlSeconds = 1e300;
            for (int round = 0; round < kRounds; ++round) {
                double f = 0.0;
                double s = 0.0;
                if ((round & 1) == 0) {
                    f = runFtl();
                    s = runStl();
                } else {
                    s = runStl();
                    f = runFtl();
                }
                if (f < ftlSeconds) {
                    ftlSeconds = f;
                }
                if (s < stlSeconds) {
                    stlSeconds = s;
                }
            }
            RowMops("atomic fetch_add", threads, ftlSeconds, stlSeconds, ops);
        }
    }
}

void BenchSemaphore() {
    std::printf("\n== Semaphore uncontended acquire/release pair, best of %d (ns/op, lower better) ==\n",
                kRounds);
    std::printf("%-30s %2s  %10s %10s %8s\n", "benchmark", "T", "ftl ns", "stl ns",
                "speedup");
    const int iters = 1000000;
    {
        ftl::mt::Semaphore semaphore(1);
        const double ftlSeconds = MeasureBest(1, [&](int) {
            for (int i = 0; i < iters; ++i) {
                semaphore.acquire();
                semaphore.release();
            }
        });
        double stlSeconds = -1.0;
#if __cplusplus >= 202002L
        std::counting_semaphore<1000000> stdSemaphore(1);
        stlSeconds = MeasureBest(1, [&](int) {
            for (int i = 0; i < iters; ++i) {
                stdSemaphore.acquire();
                stdSemaphore.release();
            }
        });
#endif
        RowNs("semaphore uncontended", 1, ftlSeconds, stlSeconds, iters);
    }

    std::printf("\n== Semaphore contended (1 permit), best of %d (Mops/s) ==\n",
                kRounds);
    std::printf("%-30s %2s  %10s %10s %8s\n", "benchmark", "T", "ftl", "stl",
                "speedup");
    const int threadCounts[] = {2, 4, 8, 12};
    for (int threads : threadCounts) {
        int perThread = 40000 / threads;
        if (perThread < 500) {
            perThread = 500;
        }
        const double ops = static_cast<double>(threads) * perThread;
        {
            ftl::mt::Semaphore semaphore(1);
            std::atomic<Uint64> counter{0};
            const double ftlSeconds = MeasureBest(threads, [&](int) {
                for (int i = 0; i < perThread; ++i) {
                    semaphore.acquire();
                    const Uint64 value = counter.load(std::memory_order_relaxed);
                    counter.store(value + 1, std::memory_order_relaxed);
                    semaphore.release();
                }
            });
            double stlSeconds = -1.0;
#if __cplusplus >= 202002L
            std::counting_semaphore<1000000> stdSemaphore(1);
            std::atomic<Uint64> stdCounter{0};
            stlSeconds = MeasureBest(threads, [&](int) {
                for (int i = 0; i < perThread; ++i) {
                    stdSemaphore.acquire();
                    const Uint64 value =
                        stdCounter.load(std::memory_order_relaxed);
                    stdCounter.store(value + 1, std::memory_order_relaxed);
                    stdSemaphore.release();
                }
            });
#endif
            RowMops("semaphore contended", threads, ftlSeconds, stlSeconds, ops);
        }
    }
}

template <typename MutexType, typename CvType>
double BenchCvPingPong(int rounds) {
    double best = 1e300;
    for (int sample = 0; sample < kRounds; ++sample) {
        MutexType mutex;
        CvType cv;
        int turn = 0;
        const double seconds = RunParallelOnce(2, [&](int tid) {
            for (int r = 0; r < rounds; ++r) {
                mutex.lock();
                while (turn != tid) {
                    if constexpr (std::is_same<MutexType, std::mutex>::value) {
                        std::unique_lock<std::mutex> lock(mutex, std::adopt_lock);
                        cv.wait(lock);
                        lock.release();
                    } else {
                        cv.wait(mutex);
                    }
                }
                turn ^= 1;
                mutex.unlock();
                cv.notify_one();
            }
        });
        if (seconds < best) {
            best = seconds;
        }
    }
    return best;
}

template <typename MutexType, typename CvType>
double BenchCvNotifyAll(int waiters, int rounds) {
    const int threads = waiters + 1;
    double best = 1e300;
    for (int sample = 0; sample < kRounds; ++sample) {
        MutexType mutex;
        CvType cv;
        int generation = 0;
        int completed = 0;
        const double seconds = RunParallelOnce(threads, [&](int tid) {
            if constexpr (std::is_same<MutexType, std::mutex>::value) {
                std::unique_lock<std::mutex> lock(mutex);
                if (tid == 0) {
                    for (int r = 0; r < rounds; ++r) {
                        ++generation;
                        lock.unlock();
                        cv.notify_all();
                        lock.lock();
                        const int target = (r + 1) * waiters;
                        cv.wait(lock, [&] { return completed >= target; });
                    }
                } else {
                    int seen = 0;
                    for (int r = 0; r < rounds; ++r) {
                        cv.wait(lock, [&] { return generation != seen; });
                        seen = generation;
                        ++completed;
                        lock.unlock();
                        cv.notify_all();
                        lock.lock();
                    }
                }
            } else {
                if (tid == 0) {
                    mutex.lock();
                    for (int r = 0; r < rounds; ++r) {
                        ++generation;
                        mutex.unlock();
                        cv.notify_all();
                        mutex.lock();
                        const int target = (r + 1) * waiters;
                        while (completed < target) {
                            cv.wait(mutex);
                        }
                    }
                    mutex.unlock();
                } else {
                    mutex.lock();
                    int seen = 0;
                    for (int r = 0; r < rounds; ++r) {
                        while (generation == seen) {
                            cv.wait(mutex);
                        }
                        seen = generation;
                        ++completed;
                        mutex.unlock();
                        cv.notify_all();
                        mutex.lock();
                    }
                    mutex.unlock();
                }
            }
        });
        if (seconds < best) {
            best = seconds;
        }
    }
    return best;
}

void BenchConditionVariable() {
    std::printf("\n== ConditionVariable wake latency, best of %d (ns/op, lower better) ==\n",
                kRounds);
    std::printf("%-30s %2s  %10s %10s %8s\n", "benchmark", "T", "ftl ns", "stl ns",
                "speedup");
    const int rounds = 2000;
    {
        const double ftlSeconds =
            BenchCvPingPong<ftl::mt::Mutex, ftl::mt::ConditionVariable>(rounds);
        const double stlSeconds =
            BenchCvPingPong<std::mutex, std::condition_variable>(rounds);
        RowNs("cv ping-pong", 2, ftlSeconds, stlSeconds, rounds);
    }
    const int waiters = 3;
    const int notifyRounds = 1500;
    {
        const double ftlSeconds = BenchCvNotifyAll<ftl::mt::Mutex,
                                                   ftl::mt::ConditionVariable>(
            waiters, notifyRounds);
        const double stlSeconds =
            BenchCvNotifyAll<std::mutex, std::condition_variable>(waiters,
                                                                  notifyRounds);
        RowNs("cv notify_all (3 waiters)", waiters + 1, ftlSeconds, stlSeconds,
              notifyRounds);
    }
}

void BenchCallOnceAll() {
    std::printf("\n== call_once hot path, best of %d (Mops/s) ==\n", kRounds);
    std::printf("%-30s %2s  %10s %10s %8s\n", "benchmark", "T", "ftl", "stl",
                "speedup");
    const int threadCounts[] = {1, 2, 4, 8, 12};
    const int iters = 2000000;
    for (int threads : threadCounts) {
        ftl::mt::OnceFlag ftlFlag;
        ftl::mt::call_once(ftlFlag, [] {});
        const double ftlSeconds = MeasureBest(threads, [&](int) {
            for (int i = 0; i < iters; ++i) {
                ftl::mt::call_once(ftlFlag, [] {});
            }
        });
        std::once_flag stdFlag;
        std::call_once(stdFlag, [] {});
        const double stlSeconds = MeasureBest(threads, [&](int) {
            for (int i = 0; i < iters; ++i) {
                std::call_once(stdFlag, [] {});
            }
        });
        const double ops = static_cast<double>(threads) * iters;
        RowMops("call_once hot", threads, ftlSeconds, stlSeconds, ops);
    }
}

void BenchThreadCreation() {
    std::printf("\n== thread create+join, single creator, best of %d (ns/thread, lower better) ==\n",
                kRounds);
    std::printf("%-30s %2s  %10s %10s %8s\n", "benchmark", "T", "ftl ns", "stl ns",
                "speedup");
    const int count = 500;
    std::atomic<int> ftlCount{0};
    std::atomic<int> ftlFailed{0};
    const double ftlSeconds = MeasureBest(1, [&](int) {
        for (int i = 0; i < count; ++i) {
            ftl::mt::Thread thread([&] {
                ftlCount.fetch_add(1, std::memory_order_relaxed);
            });
            if (!thread.joinable()) {
                ftlFailed.fetch_add(1, std::memory_order_relaxed);
            }
        }
    });
    std::atomic<int> stdCount{0};
    std::atomic<int> stdFailed{0};
    const double stlSeconds = MeasureBest(1, [&](int) {
        for (int i = 0; i < count; ++i) {
            std::thread thread([&] {
                stdCount.fetch_add(1, std::memory_order_relaxed);
            });
            if (!thread.joinable()) {
                stdFailed.fetch_add(1, std::memory_order_relaxed);
            }
            thread.join();
        }
    });
    const int expected = count * kRounds;
    if (ftlFailed.load() != 0 || stdFailed.load() != 0 ||
        ftlCount.load() != expected || stdCount.load() != expected) {
        std::fprintf(stderr, "benchmark thread creation failed\n");
        std::fflush(stderr);
        std::_Exit(2);
    }
    RowNs("thread create+join", 1, ftlSeconds, stlSeconds, count);
}

} // namespace

int main() {
    setvbuf(stdout, nullptr, _IOLBF, 0);
    InitCpuList();
    {
        void* warmupFtl = ftl::mt::alloc(64);
        if (warmupFtl != nullptr) {
            ftl::mt::dealloc(warmupFtl);
        }
        void* warmupMalloc = std::malloc(64);
        std::free(warmupMalloc);
    }

    std::printf("ftl::mt benchmark (rounds=%d, allowed CPUs=%zu)\n", kRounds,
                gAllowedCpus.size());
    BenchHotPair();
    BenchBatch();
    BenchCrossSmall();
    BenchLarge();
    BenchMutex();
    BenchSharedMutex();
    BenchAtomics();
    BenchSemaphore();
    BenchConditionVariable();
    BenchCallOnceAll();
    BenchThreadCreation();
    std::printf("\nbenchmark complete\n");
    return 0;
}
