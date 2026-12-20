#include "allocator.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace ftl;
using Clock = std::chrono::steady_clock;

namespace {

inline void Keep(void* pointer) {
#if defined(__GNUC__) || defined(__clang__)
    asm volatile("" : : "r"(pointer) : "memory");
#else
    static volatile void* sink = nullptr;
    sink = pointer;
#endif
}

template <typename Function>
double Measure(Function&& function, int rounds) {
    double best = 1e100;
    for (int round = 0; round < rounds; ++round) {
        const auto start = Clock::now();
        function();
        const auto end = Clock::now();
        const double nanoseconds =
            std::chrono::duration<double, std::nano>(end - start).count();
        if (nanoseconds < best) {
            best = nanoseconds;
        }
    }
    return best;
}

void BenchPair(Size size, int iterations) {
    const double ftlNanoseconds = Measure([&] {
        for (int i = 0; i < iterations; ++i) {
            void* pointer = ftl::alloc(size);
            Keep(pointer);
            ftl::dealloc(pointer);
        }
    }, 7);
    const double mallocNanoseconds = Measure([&] {
        for (int i = 0; i < iterations; ++i) {
            void* pointer = std::malloc(size);
            Keep(pointer);
            std::free(pointer);
        }
    }, 7);
    std::printf("pair %6zu: ftl %7.2f ns  malloc %7.2f ns  speedup %5.2fx\n",
                size, ftlNanoseconds / iterations, mallocNanoseconds / iterations,
                mallocNanoseconds / ftlNanoseconds);
}

void BenchBatch(Size size, int count) {
    std::vector<void*> pointers(static_cast<size_t>(count));
    const double ftlNanoseconds = Measure([&] {
        for (int i = 0; i < count; ++i) {
            pointers[static_cast<size_t>(i)] = ftl::alloc(size);
            Keep(pointers[static_cast<size_t>(i)]);
        }
        for (int i = 0; i < count; ++i) {
            ftl::dealloc(pointers[static_cast<size_t>(i)]);
        }
    }, 7);
    const double mallocNanoseconds = Measure([&] {
        for (int i = 0; i < count; ++i) {
            pointers[static_cast<size_t>(i)] = std::malloc(size);
            Keep(pointers[static_cast<size_t>(i)]);
        }
        for (int i = 0; i < count; ++i) {
            std::free(pointers[static_cast<size_t>(i)]);
        }
    }, 7);
    std::printf("batch %5zu: ftl %7.2f ns  malloc %7.2f ns  speedup %5.2fx\n",
                size, ftlNanoseconds / count, mallocNanoseconds / count,
                mallocNanoseconds / ftlNanoseconds);
}

void BenchRealloc(int iterations) {
    const double ftlNanoseconds = Measure([&] {
        for (int i = 0; i < iterations; ++i) {
            Size size = 16;
            void* pointer = ftl::alloc(size);
            Keep(pointer);
            while (size < 8192) {
                const Size next = size * 2;
                pointer = ftl::realloc(pointer, size, next);
                Keep(pointer);
                size = next;
            }
            ftl::dealloc(pointer);
        }
    }, 7);
    const double mallocNanoseconds = Measure([&] {
        for (int i = 0; i < iterations; ++i) {
            Size size = 16;
            void* pointer = std::malloc(size);
            Keep(pointer);
            while (size < 8192) {
                const Size next = size * 2;
                pointer = std::realloc(pointer, next);
                Keep(pointer);
                size = next;
            }
            std::free(pointer);
        }
    }, 7);
    std::printf("realloc 16..8192: ftl %7.2f ns  malloc %7.2f ns  speedup %5.2fx\n",
                ftlNanoseconds / iterations, mallocNanoseconds / iterations,
                mallocNanoseconds / ftlNanoseconds);
}

void BenchLarge(int iterations) {
    const Size size = 1u << 20;
    const double ftlNanoseconds = Measure([&] {
        for (int i = 0; i < iterations; ++i) {
            void* pointer = ftl::alloc(size);
            Keep(pointer);
            ftl::dealloc(pointer);
        }
    }, 7);
    const double mallocNanoseconds = Measure([&] {
        for (int i = 0; i < iterations; ++i) {
            void* pointer = std::malloc(size);
            Keep(pointer);
            std::free(pointer);
        }
    }, 7);
    std::printf("large 1 MiB: ftl %7.2f ns  malloc %7.2f ns  speedup %5.2fx\n",
                ftlNanoseconds / iterations, mallocNanoseconds / iterations,
                mallocNanoseconds / ftlNanoseconds);
}

} // namespace

int main() {
    void* warmup = ftl::alloc(64);
    ftl::dealloc(warmup);
    const Size pairSizes[] = {8, 16, 32, 64, 128, 256, 512, 1024, 2048, 4096, 8192};
    for (Size size : pairSizes) {
        BenchPair(size, 2000000);
    }
    const Size batchSizes[] = {16, 64, 256, 1024, 4096};
    for (Size size : batchSizes) {
        BenchBatch(size, 200000);
    }
    BenchRealloc(500000);
    BenchLarge(20000);
    return 0;
}
