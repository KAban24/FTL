#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE 1
#endif

#include "mt.hpp"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>

#if defined(__unix__) || defined(__APPLE__)
#include <sys/mman.h>
#endif

namespace {

[[noreturn]] void FailCheck(const char* expression, const char* file, int line) {
    std::fprintf(stderr, "CHECK failed: %s (%s:%d)\n", expression, file, line);
    std::fflush(stderr);
    std::abort();
}

#define CHECK(expression) \
    ((expression) ? static_cast<void>(0) : FailCheck(#expression, __FILE__, __LINE__))

#if defined(__unix__) || defined(__APPLE__)

std::atomic<int> gReserveCalls{0};
std::atomic<int> gCommitCalls{0};
std::atomic<int> gReleaseCalls{0};
std::atomic<int> gDecommitCalls{0};
std::atomic<int> gFailCommit{0};
std::atomic<int> gErrorCalls{0};
std::atomic<int> gLastErrorCode{0};

void HookError(const ftl::AllocErrorInfo& info) noexcept {
    gErrorCalls.fetch_add(1, std::memory_order_relaxed);
    gLastErrorCode.store(static_cast<int>(info.Code), std::memory_order_relaxed);
}

void* HookReserve(ftl::Size bytes) noexcept {
    int flags = MAP_PRIVATE;
#if defined(MAP_ANONYMOUS)
    flags |= MAP_ANONYMOUS;
#elif defined(MAP_ANON)
    flags |= MAP_ANON;
#endif
#if defined(MAP_NORESERVE)
    flags |= MAP_NORESERVE;
#endif
    void* pointer = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, flags, -1, 0);
    if (pointer == MAP_FAILED) {
        return nullptr;
    }
    gReserveCalls.fetch_add(1, std::memory_order_relaxed);
    return pointer;
}

bool HookCommit(void* pointer, ftl::Size bytes) noexcept {
    (void)pointer;
    (void)bytes;
    gCommitCalls.fetch_add(1, std::memory_order_relaxed);
    return gFailCommit.load(std::memory_order_relaxed) == 0;
}

void HookDecommit(void* pointer, ftl::Size bytes) noexcept {
    (void)pointer;
    (void)bytes;
    gDecommitCalls.fetch_add(1, std::memory_order_relaxed);
}

void HookRelease(void* pointer, ftl::Size bytes) noexcept {
    if (pointer != nullptr) {
        gReleaseCalls.fetch_add(1, std::memory_order_relaxed);
        munmap(pointer, bytes);
    }
}

ftl::Size HookPageSize() noexcept {
    return 4096;
}

void HookWrite(const char* text, ftl::Size length) noexcept {
    (void)text;
    (void)length;
}

#endif

} // namespace

int main() {
#if defined(__unix__) || defined(__APPLE__)
    ftl::set_alloc_error_hook(&HookError);
    ftl::PlatformHooks hooks{
        &HookReserve, &HookCommit, &HookDecommit, &HookRelease,
        &HookPageSize, &HookWrite,
    };
    ftl::set_platform_hooks(&hooks);

#if FTL_ALLOC_DEBUG
    unsigned char* small = static_cast<unsigned char*>(ftl::mt::alloc(256));
    CHECK(small != nullptr);
    small[0] = 0x11;
    small[255] = 0x22;
    ftl::mt::dealloc(small);
    unsigned char* large = static_cast<unsigned char*>(ftl::mt::alloc(ftl::Size{1} << 20));
    CHECK(large != nullptr);
    large[0] = 0x33;
    large[(ftl::Size{1} << 20) - 1] = 0x44;
    ftl::mt::dealloc(large);
    CHECK(gReserveCalls.load() > 0);
    CHECK(gCommitCalls.load() > 0);
    CHECK(gErrorCalls.load() == 0);
    std::printf("mt hooks tests passed (debug=1, reserve=%d, commit=%d)\n",
                gReserveCalls.load(), gCommitCalls.load());
#else
    // Concurrent first large allocations must all observe the platform config
    // and commit their mappings.
    {
        const int threadCount = 8;
        std::atomic<int> ready{0};
        std::atomic<bool> go{false};
        std::vector<std::thread> threads;
        for (int t = 0; t < threadCount; ++t) {
            threads.emplace_back([&] {
                ready.fetch_add(1, std::memory_order_release);
                while (!go.load(std::memory_order_acquire)) {
                    std::this_thread::yield();
                }
                unsigned char* p = static_cast<unsigned char*>(
                    ftl::mt::alloc(ftl::Size{1} << 20, 128));
                CHECK(p != nullptr);
                p[0] = 0x7B;
                p[(ftl::Size{1} << 20) - 1] = 0xC4;
                CHECK(p[0] == 0x7B);
                CHECK(p[(ftl::Size{1} << 20) - 1] == 0xC4);
                ftl::mt::dealloc(p);
            });
        }
        while (ready.load(std::memory_order_acquire) < threadCount) {
            std::this_thread::yield();
        }
        go.store(true, std::memory_order_release);
        for (std::thread& thread : threads) {
            thread.join();
        }
        CHECK(gErrorCalls.load() == 0);
        CHECK(gCommitCalls.load() > 0);
    }

    // Small allocation initializes the arena and commits the first segment.
    {
        const int commitBefore = gCommitCalls.load();
        unsigned char* small = static_cast<unsigned char*>(ftl::mt::alloc(128));
        CHECK(small != nullptr);
        std::memset(small, 0x33, 128);
        CHECK(small[127] == 0x33);
        ftl::mt::dealloc(small);
        CHECK(gCommitCalls.load() > commitBefore);
    }

    // Cached large reuse commits a larger live tail; forced failure reports
    // OOM and releases the mapping through the hook.
    {
        const unsigned char* p =
            static_cast<unsigned char*>(ftl::mt::alloc(ftl::Size{64} << 10));
        CHECK(p != nullptr);
        for (int i = 0; i < 1024; ++i) {
            const_cast<unsigned char*>(p)[i] = static_cast<unsigned char>(i);
        }
        const int reserveBefore = gReserveCalls.load();
        const int commitBefore = gCommitCalls.load();
        ftl::mt::dealloc(const_cast<unsigned char*>(p));
        unsigned char* q =
            static_cast<unsigned char*>(ftl::mt::alloc(ftl::Size{80} << 10));
        CHECK(q != nullptr);
        for (int i = 0; i < 1024; ++i) {
            CHECK(q[i] == static_cast<unsigned char>(i));
        }
        CHECK(gReserveCalls.load() == reserveBefore);
        CHECK(gCommitCalls.load() == commitBefore + 1);
        ftl::mt::dealloc(q);

        gFailCommit.store(1, std::memory_order_relaxed);
        const int errorsBefore = gErrorCalls.load();
        const int releaseBefore = gReleaseCalls.load();
        void* failed = ftl::mt::alloc(ftl::Size{95} << 10);
        CHECK(failed == nullptr);
        CHECK(gErrorCalls.load() == errorsBefore + 1);
        CHECK(gLastErrorCode.load() == static_cast<int>(ftl::AllocErrorCode::OutOfMemory));
        CHECK(gReleaseCalls.load() == releaseBefore + 1);
        gFailCommit.store(0, std::memory_order_relaxed);
    }

    // Hook-backed mappings must grow via allocate/copy rather than mremap,
    // and realloc_in_place must leave the original block intact on failure.
    {
        const ftl::Size oneMiB = ftl::Size{1} << 20;
        const ftl::Size big = ftl::Size{64} << 20;
        unsigned char* grow =
            static_cast<unsigned char*>(ftl::mt::alloc(oneMiB));
        CHECK(grow != nullptr);
        for (int i = 0; i < 4096; ++i) {
            grow[i] = static_cast<unsigned char>(i * 13 + 7);
            grow[oneMiB - 4096 + i] = static_cast<unsigned char>(i * 29 + 3);
        }
        CHECK(ftl::mt::realloc_in_place(grow, big) == nullptr);
        for (int i = 0; i < 4096; ++i) {
            CHECK(grow[i] == static_cast<unsigned char>(i * 13 + 7));
            CHECK(grow[oneMiB - 4096 + i] ==
                  static_cast<unsigned char>(i * 29 + 3));
        }
        const int commitBefore = gCommitCalls.load();
        unsigned char* grown = static_cast<unsigned char*>(
            ftl::mt::realloc(grow, oneMiB, big));
        CHECK(grown != nullptr);
        CHECK(ftl::mt::owns(grown));
        CHECK(ftl::mt::usable_size(grown) >= big);
        for (int i = 0; i < 4096; ++i) {
            CHECK(grown[i] == static_cast<unsigned char>(i * 13 + 7));
            CHECK(grown[oneMiB - 4096 + i] ==
                  static_cast<unsigned char>(i * 29 + 3));
        }
        CHECK(gCommitCalls.load() > commitBefore);
        grown[big - 1] = 0x77;
        CHECK(grown[big - 1] == 0x77);
        ftl::mt::dealloc(grown);
    }

    // A mapping freed on thread exit must reach the global cache and be
    // reusable by the main thread without another Reserve call.
    {
        const int reserveBefore = gReserveCalls.load();
        std::thread producer([] {
            unsigned char* p = static_cast<unsigned char*>(
                ftl::mt::alloc(ftl::Size{1} << 20, 64));
            CHECK(p != nullptr);
            p[0] = 0x42;
            ftl::mt::dealloc(p);
        });
        producer.join();
        const int reserveAfterThread = gReserveCalls.load();
        CHECK(reserveAfterThread == reserveBefore + 1);
        unsigned char* reused = static_cast<unsigned char*>(
            ftl::mt::alloc(ftl::Size{1} << 20, 64));
        CHECK(reused != nullptr);
        CHECK(reused[0] == 0x42);
        reused[0] = 0x43;
        CHECK(gReserveCalls.load() == reserveAfterThread);
        ftl::mt::dealloc(reused);
    }

    CHECK(gErrorCalls.load() == 1);
    CHECK(ftl::mt::validate());
    std::printf("mt hooks tests passed (debug=0, reserve=%d, commit=%d, release=%d, decommit=%d)\n",
                gReserveCalls.load(), gCommitCalls.load(), gReleaseCalls.load(),
                gDecommitCalls.load());
#endif
    return 0;
#else
    std::printf("mt hooks tests skipped (platform hooks require POSIX mmap)\n");
    return 0;
#endif
}
