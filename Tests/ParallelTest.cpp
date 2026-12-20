#include "parallel.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <mutex>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(__unix__) || defined(__linux__) || defined(__APPLE__)
#  include <unistd.h>
#  define FTL_TEST_HAS_STDERR_CAPTURE 1
#else
#  define FTL_TEST_HAS_STDERR_CAPTURE 0
#endif

// Bounds/overlap checks are active at every selectable SF tier (Light+).
// Проверки границ/пересечений активны на всех выбираемых уровнях SF.
#define FTL_TEST_CHECKS_ACTIVE 1

using ftl::Size;
using namespace ftl::mt;

namespace {

[[noreturn]] void FailCheck(const char* expression, const char* file, int line) {
    std::fprintf(stderr, "CHECK failed: %s (%s:%d)\n", expression, file, line);
    std::fflush(stderr);
    std::abort();
}

#define CHECK(expression) \
    ((expression) ? static_cast<void>(0) : FailCheck(#expression, __FILE__, __LINE__))

template <typename Function>
void RunTest(const char* name, Function&& function) {
    struct Watchdog {
        std::mutex Mutex;
        std::condition_variable Cv;
        bool Done = false;
    } watchdog;
    std::thread watcher([&watchdog, name] {
        std::unique_lock<std::mutex> lock(watchdog.Mutex);
        if (!watchdog.Cv.wait_for(lock, std::chrono::seconds(120),
                                  [&watchdog] { return watchdog.Done; })) {
            std::fprintf(stderr, "TIMEOUT: %s\n", name);
            std::fflush(stderr);
            std::_Exit(124);
        }
    });
    const auto start = std::chrono::steady_clock::now();
    function();
    const auto end = std::chrono::steady_clock::now();
    {
        std::lock_guard<std::mutex> lock(watchdog.Mutex);
        watchdog.Done = true;
    }
    watchdog.Cv.notify_one();
    watcher.join();
    const double milliseconds =
        std::chrono::duration<double, std::milli>(end - start).count();
    std::printf("[ OK ] %-34s %8.2f ms\n", name, milliseconds);
    std::fflush(stdout);
}

struct SpinGate {
    std::atomic<bool> Go{false};

    void Wait() const noexcept {
        while (!Go.load(std::memory_order_acquire)) {
            ftl::mt::ThisThread::yield();
        }
    }
    void Release() noexcept { Go.store(true, std::memory_order_release); }
    void Reset() noexcept { Go.store(false, std::memory_order_release); }
};

template <typename Predicate>
void WaitUntil(Predicate&& predicate) {
    while (!predicate()) {
        ftl::mt::ThisThread::yield();
    }
}

template <typename Predicate>
bool WaitUntilFor(Predicate&& predicate, int milliseconds) {
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
    while (!predicate()) {
        if (std::chrono::steady_clock::now() >= deadline) {
            return false;
        }
        ftl::mt::ThisThread::sleep_for(static_cast<ftl::Uint64>(100000));
    }
    return true;
}

class CustomExecutor {
public:
    explicit CustomExecutor(u32 actualWorkers, u32 reportedWorkers,
                            std::atomic<int>* workerQuerySignal = nullptr) noexcept
        : Scheduler_(actualWorkers, 512),
          ReportedWorkers_(reportedWorkers),
          WorkerQuerySignal_(workerQuerySignal) {}
    ~CustomExecutor() noexcept { (void)Scheduler_.Stop(true); }

    CustomExecutor(const CustomExecutor&) = delete;
    CustomExecutor& operator=(const CustomExecutor&) = delete;

    bool Start() noexcept { return Scheduler_.Start(); }
    bool Stop(bool drain = true) noexcept { return Scheduler_.Stop(drain); }
    bool WaitIdle() noexcept { return Scheduler_.WaitIdle(); }

    bool Submit(ftl::sf::Scheduler::Task task) noexcept {
        return Scheduler_.Submit(task);
    }

    template <typename Fn>
    bool Submit(Fn&& fn) noexcept {
        return Scheduler_.Submit(std::forward<Fn>(fn));
    }

    [[nodiscard]] bool IsRunning() const noexcept {
        return Scheduler_.IsRunning();
    }
    [[nodiscard]] bool IsWorkerThread() const noexcept {
        if (WorkerQuerySignal_ != nullptr) {
            WorkerQuerySignal_->store(1, std::memory_order_release);
        }
        return Scheduler_.IsWorkerThread();
    }
    [[nodiscard]] u32 WorkerCount() const noexcept {
        return ReportedWorkers_;
    }

private:
    ftl::sf::Scheduler Scheduler_;
    u32 ReportedWorkers_;
    std::atomic<int>* WorkerQuerySignal_;
};

static_assert(ParallelExecutor<CustomExecutor>,
              "CustomExecutor must satisfy ParallelExecutor");

struct GateContext {
    SpinGate* Gate;
    std::atomic<int>* Started;
};

void BlockTask(void* raw) {
    GateContext* context = static_cast<GateContext*>(raw);
    context->Started->fetch_add(1, std::memory_order_release);
    context->Gate->Wait();
}

void TestParallelForModes() {
    const Size count = 100003;
    const Size valuesTotal = count * (count - 1) / 2;
    Executor executor(4, 4096);
    CHECK(executor.Start());

    const ExecMode modes[3] = {ExecMode::Static, ExecMode::Dynamic,
                               ExecMode::Guided};
    for (ExecMode mode : modes) {
        std::vector<unsigned> hits(count, 0u);
        ParallelOptions options;
        options.mode = mode;
        options.elementBytes = static_cast<ftl::Uint32>(sizeof(unsigned));
        Status status = ParallelFor(
            executor, hits.data(), count,
            [&hits](Size index) noexcept { hits[index] += 1u; }, options);
        CHECK(status == Status::Ok);
        for (Size i = 0; i < count; ++i) {
            CHECK(hits[i] == 1u);
        }
        for (int repeat = 0; repeat < 6; ++repeat) {
            std::fill(hits.begin(), hits.end(), 0u);
            status = ParallelFor(
                executor, hits.data(), count,
                [&hits](Size index) noexcept { hits[index] += 1u; },
                options);
            CHECK(status == Status::Ok);
            for (Size i = 0; i < count; ++i) {
                CHECK(hits[i] == 1u);
            }
        }

        std::vector<unsigned> rangeHits(count, 0u);
        options.chunkSize = 256;
        status = ParallelFor(
            executor, ftl::sf::Span<unsigned>(rangeHits.data(), count),
            [&rangeHits](Size begin, Size end) noexcept {
                for (Size i = begin; i < end; ++i) {
                    rangeHits[i] += 1u;
                }
            },
            options);
        CHECK(status == Status::Ok);
        for (Size i = 0; i < count; ++i) {
            CHECK(rangeHits[i] == 1u);
        }
    }

    // Count-only overload, index callback, caller works too.
    {
        ParallelOptions options;
        options.mode = ExecMode::Static;
        std::atomic<Size> sum{0};
        const ftl::mt::ThreadId callerId = ThisThread::get_id();
        std::atomic<Size> callerHits{0};
        std::atomic<Size> workerHits{0};
        Status status = ParallelFor(
            executor, count,
            [&](Size index) noexcept {
                sum.fetch_add(index % 7u, std::memory_order_relaxed);
                if (ThisThread::get_id() == callerId) {
                    callerHits.fetch_add(1, std::memory_order_relaxed);
                } else {
                    workerHits.fetch_add(1, std::memory_order_relaxed);
                }
            },
            options);
        CHECK(status == Status::Ok);
        Size expected = 0;
        for (Size i = 0; i < count; ++i) {
            expected += i % 7u;
        }
        CHECK(sum.load(std::memory_order_relaxed) == expected);
        CHECK(callerHits.load(std::memory_order_relaxed) != 0);
        CHECK(workerHits.load(std::memory_order_relaxed) != 0);
        (void)valuesTotal;
    }

    // Small and N=1 paths run inline in the caller with no scheduler overhead.
    {
        const ftl::mt::ThreadId callerId = ThisThread::get_id();
        std::atomic<Size> calls{0};
        std::atomic<int> inlineFlag{0};
        ParallelOptions options;
        Status status = ParallelFor(
            executor, static_cast<Size>(1),
            [&](Size index) noexcept {
                CHECK(index == 0);
                calls.fetch_add(1, std::memory_order_relaxed);
                if (ThisThread::get_id() == callerId) {
                    inlineFlag.store(1, std::memory_order_relaxed);
                }
            },
            options);
        CHECK(status == Status::Ok);
        CHECK(calls.load(std::memory_order_relaxed) == 1);
        CHECK(inlineFlag.load(std::memory_order_relaxed) == 1);

        std::vector<unsigned> small(10, 0u);
        status = ParallelFor(
            executor, ftl::sf::Span<unsigned>(small.data(), small.size()),
            [&small](Size index) noexcept { small[index] += 1u; }, options);
        CHECK(status == Status::Ok);
        for (unsigned value : small) {
            CHECK(value == 1u);
        }
    }

    // Direct ftl::sf::Scheduler overload.
    {
        ftl::sf::Scheduler scheduler(3, 2048);
        CHECK(scheduler.Start());
        std::vector<unsigned> hits(50001, 0u);
        ParallelOptions options;
        options.mode = ExecMode::Guided;
        options.chunkSize = 512;
        Status status = ParallelFor(
            scheduler, ftl::sf::Span<unsigned>(hits.data(), hits.size()),
            [&hits](Size index) noexcept { hits[index] += 1u; }, options);
        CHECK(status == Status::Ok);
        for (unsigned value : hits) {
            CHECK(value == 1u);
        }
        CHECK(scheduler.Stop(true));
    }
}

void TestParallelForEdgeAndNested() {
    const Size count = 100003;
    Executor executor(7, 4096);
    CHECK(executor.Start());

    // Seven-thread pool over a non-divisible count.
    {
        std::vector<unsigned> hits(count, 0u);
        ParallelOptions options;
        options.mode = ExecMode::Guided;
        options.chunkSize = 137;
        Status status = ParallelFor(
            executor, hits.data(), count,
            [&hits](Size index) noexcept { hits[index] += 1u; }, options);
        CHECK(status == Status::Ok);
        for (unsigned value : hits) {
            CHECK(value == 1u);
        }
    }

    // Empty, null and overflow diagnostics statuses.
    {
        std::atomic<Size> calls{0};
        Status status = ParallelFor(executor, static_cast<Size>(0),
                                    [&calls](Size) noexcept {
                                        calls.fetch_add(
                                            1, std::memory_order_relaxed);
                                    });
        CHECK(status == Status::Empty);
        CHECK(calls.load(std::memory_order_relaxed) == 0);

        Status nullStatus = ParallelFor(
            executor, static_cast<int*>(nullptr), static_cast<Size>(10),
            [](Size) noexcept {});
        CHECK(nullStatus == Status::InvalidArgument);

        Status overflowStatus = ParallelFor(
            executor, std::numeric_limits<Size>::max(),
            [](Size) noexcept {});
        CHECK(overflowStatus == Status::InvalidArgument);

        int value = 0;
        Status pointerStatus = ParallelFor(
            executor, &value, std::numeric_limits<Size>::max(),
            [&value](Size) noexcept { value += 1; });
        CHECK(pointerStatus == Status::InvalidArgument);
    }

    // Stopped executor executes inline and returns Stopped.
    {
        Executor stopped(2, 32);
        std::atomic<Size> stoppedCalls{0};
        const Status status = ParallelFor(
            stopped, static_cast<Size>(1000), [&stoppedCalls](Size) noexcept {
                stoppedCalls.fetch_add(1, std::memory_order_relaxed);
            });
        CHECK(status == Status::Stopped);
        CHECK(stoppedCalls.load(std::memory_order_relaxed) == 1000);
    }

    // Nested call from a scheduler worker executes inline without deadlock.
    {
        std::vector<unsigned> hits(1000, 0u);
        std::atomic<int> nestedStatus{-1};
        CHECK(executor.Submit([&]() noexcept {
            const Status status = ParallelFor(
                executor, hits.data(), hits.size(),
                [&hits](Size index) noexcept { hits[index] += 1u; });
            nestedStatus.store(static_cast<int>(status),
                               std::memory_order_release);
        }));
        CHECK(executor.WaitIdle());
        CHECK(nestedStatus.load(std::memory_order_acquire) ==
              static_cast<int>(Status::NestedInline));
        for (unsigned value : hits) {
            CHECK(value == 1u);
        }
    }

    // Bounded queue backpressure: caller assists every chunk, no drops.
    {
        Executor low(2, 1);
        CHECK(low.Start());
        SpinGate gate;
        std::atomic<int> started{0};
        GateContext context{&gate, &started};
        CHECK(low.Submit(
            ftl::sf::Scheduler::Task{&BlockTask, static_cast<void*>(&context)}));
        WaitUntil([&started] {
            return started.load(std::memory_order_acquire) >= 1;
        });
        CHECK(low.Submit(
            ftl::sf::Scheduler::Task{&BlockTask, static_cast<void*>(&context)}));
        WaitUntil([&started] {
            return started.load(std::memory_order_acquire) >= 2;
        });
        CHECK(low.Submit(
            ftl::sf::Scheduler::Task{&BlockTask, static_cast<void*>(&context)}));
        CHECK(low.GetStats().QueueDepth >= 1);

        std::vector<unsigned> hits(10003, 0u);
        ParallelOptions options;
        options.mode = ExecMode::Dynamic;
        options.chunkSize = 256;
        const Status status = ParallelFor(
            low, hits.data(), hits.size(),
            [&hits](Size index) noexcept { hits[index] += 1u; }, options);
        CHECK(status == Status::Backpressure);
        for (unsigned value : hits) {
            CHECK(value == 1u);
        }
        gate.Release();
        CHECK(low.WaitIdle());
        CHECK(low.Stop(true));
        CHECK(started.load(std::memory_order_relaxed) >= 2);
    }

    // Oversubscribed 24-thread pool and explicit Start(threadCount).
    {
        Executor over(24, 4096);
        CHECK(over.Start());
        CHECK(over.WorkerCount() == 24u);
        std::vector<unsigned> hits(count, 0u);
        ParallelOptions options;
        options.mode = ExecMode::Static;
        const Status status = ParallelFor(
            over, hits.data(), hits.size(),
            [&hits](Size index) noexcept { hits[index] += 1u; }, options);
        CHECK(status == Status::Ok);
        for (unsigned value : hits) {
            CHECK(value == 1u);
        }
    }
    {
        Executor configured;
        CHECK(configured.Start(3));
        CHECK(configured.WorkerCount() == 3u);
        std::atomic<Size> calls{0};
        CHECK(ParallelFor(
                  configured, static_cast<Size>(500),
                  [&calls](Size) noexcept {
                      calls.fetch_add(1, std::memory_order_relaxed);
                  }) == Status::Ok);
        CHECK(calls.load(std::memory_order_relaxed) == 500);
        CHECK(configured.Start(2));
        CHECK(configured.WorkerCount() == 2u);
        CHECK(configured.Start(2));
    }
}

struct PodPair {
    ftl::Uint32 Low;
    ftl::Uint32 High;
};

static_assert(std::is_trivially_copyable_v<PodPair>,
              "PodPair must be trivially copyable");

void TestParallelReduce() {
    const Size count = 100003;
    std::vector<int> values(count);
    int expectedSum = 0;
    int expectedMin = std::numeric_limits<int>::max();
    int expectedMax = std::numeric_limits<int>::lowest();
    for (Size i = 0; i < count; ++i) {
        const int value = static_cast<int>(i % 97u) - 48;
        values[i] = value;
        expectedSum += value;
        if (value < expectedMin) {
            expectedMin = value;
        }
        if (value > expectedMax) {
            expectedMax = value;
        }
    }

    Executor executor(4, 4096);
    CHECK(executor.Start());

    for (ExecMode mode : {ExecMode::Static, ExecMode::Dynamic,
                          ExecMode::Guided}) {
        ParallelOptions options;
        options.mode = mode;
        int sum = 0;
        Status status = ParallelSum(executor, values.data(), count, sum,
                                    options);
        CHECK(status == Status::Ok);
        CHECK(sum == expectedSum);

        int minimum = 0;
        status = ParallelMin(executor, ftl::sf::Span<const int>(values.data(), count),
                             minimum, options);
        CHECK(status == Status::Ok);
        CHECK(minimum == expectedMin);

        int maximum = 0;
        status = ParallelMax(executor, values.data(), count, maximum,
                             options);
        CHECK(status == Status::Ok);
        CHECK(maximum == expectedMax);
    }

    // Repeatability of a custom non-commutative fold for fixed options.
    {
        ParallelOptions options;
        options.mode = ExecMode::Static;
        auto map = [&values](Size index) noexcept -> ftl::Uint32 {
            return static_cast<ftl::Uint32>(values[index] + 64);
        };
        auto combine = [](ftl::Uint32 left, ftl::Uint32 right) noexcept
            -> ftl::Uint32 { return left * 31u + right * 7u + 3u; };
        ftl::Uint32 first = 0;
        for (int run = 0; run < 4; ++run) {
            ftl::Uint32 result = 0;
            const Status status = ParallelReduce(
                executor, count, map, static_cast<ftl::Uint32>(0u), combine,
                result, options);
            CHECK(status == Status::Ok);
            if (run == 0) {
                first = result;
            } else {
                CHECK(result == first);
            }
        }
    }

    // Generic POD accumulator.
    {
        auto map = [](Size index) noexcept -> PodPair {
            return PodPair{static_cast<ftl::Uint32>(index),
                           static_cast<ftl::Uint32>(index * 3u)};
        };
        auto combine = [](PodPair left, PodPair right) noexcept -> PodPair {
            return PodPair{left.Low + right.Low, left.High + right.High};
        };
        PodPair result{0u, 0u};
        const Status status = ParallelReduce(
            executor, count, map, PodPair{0u, 0u}, combine, result);
        CHECK(status == Status::Ok);
        const Size pairs = count;
        const ftl::Uint32 expectedLow = static_cast<ftl::Uint32>(
            static_cast<ftl::Uint64>(pairs) * (pairs - 1) / 2u);
        const ftl::Uint32 expectedHigh =
            static_cast<ftl::Uint32>(expectedLow * 3u);
        CHECK(result.Low == expectedLow);
        CHECK(result.High == expectedHigh);
    }

    // Empty, single element and inline small paths.
    {
        int sum = 123;
        Status status = ParallelSum(executor, static_cast<const int*>(nullptr),
                                    static_cast<Size>(0), sum);
        CHECK(status == Status::Empty);
        CHECK(sum == 0);

        const int single = 42;
        status = ParallelSum(executor, &single, static_cast<Size>(1), sum);
        CHECK(status == Status::Ok);
        CHECK(sum == 42);

        std::vector<int> smallValues{3, 1, 4, 1, 5};
        status = ParallelSum(executor, smallValues.data(), smallValues.size(),
                             sum);
        CHECK(status == Status::Ok);
        CHECK(sum == 14);
        status = ParallelMin(executor, smallValues.data(), smallValues.size(),
                             sum);
        CHECK(status == Status::Ok);
        CHECK(sum == 1);
        status = ParallelMax(executor, smallValues.data(), smallValues.size(),
                             sum);
        CHECK(status == Status::Ok);
        CHECK(sum == 5);
    }

    // Stopped executor and nested worker calls compute inline.
    {
        Executor stopped(2, 16);
        int sum = 0;
        const Status status =
            ParallelSum(stopped, values.data(), count, sum);
        CHECK(status == Status::Stopped);
        CHECK(sum == expectedSum);
    }
    {
        std::atomic<int> nestedSum{0};
        std::atomic<int> nestedStatus{-1};
        CHECK(executor.Submit([&]() noexcept {
            int sum = 0;
            const Status status =
                ParallelSum(executor, values.data(), count, sum);
            nestedSum.store(sum, std::memory_order_release);
            nestedStatus.store(static_cast<int>(status),
                               std::memory_order_release);
        }));
        CHECK(executor.WaitIdle());
        CHECK(nestedSum.load(std::memory_order_acquire) == expectedSum);
        CHECK(nestedStatus.load(std::memory_order_acquire) ==
              static_cast<int>(Status::NestedInline));
    }

    // Backpressure still completes through caller assist.
    {
        Executor low(2, 1);
        CHECK(low.Start());
        SpinGate gate;
        std::atomic<int> started{0};
        GateContext context{&gate, &started};
        CHECK(low.Submit(
            ftl::sf::Scheduler::Task{&BlockTask, static_cast<void*>(&context)}));
        WaitUntil([&started] {
            return started.load(std::memory_order_acquire) >= 1;
        });
        CHECK(low.Submit(
            ftl::sf::Scheduler::Task{&BlockTask, static_cast<void*>(&context)}));
        WaitUntil([&started] {
            return started.load(std::memory_order_acquire) >= 2;
        });
        CHECK(low.Submit(
            ftl::sf::Scheduler::Task{&BlockTask, static_cast<void*>(&context)}));
        int sum = 0;
        const Status status = ParallelSum(low, values.data(), count, sum);
        CHECK(status == Status::Backpressure);
        CHECK(sum == expectedSum);
        gate.Release();
        CHECK(low.WaitIdle());
        CHECK(low.Stop(true));
    }
}

void TestParallelTransform() {
    const Size count = 100003;
    std::vector<int> input(count);
    for (Size i = 0; i < count; ++i) {
        input[i] = static_cast<int>((i % 251u) + 1u);
    }
    std::vector<int> output(count, -1);
    Executor executor(4, 4096);
    CHECK(executor.Start());

    ParallelOptions options;
    options.mode = ExecMode::Static;

    Status status = ParallelTransform(
        executor, ftl::sf::Span<const int>(input.data(), count),
        ftl::sf::Span<int>(output.data(), count),
        [](const int& value) noexcept -> int { return value * 2; }, options);
    CHECK(status == Status::Ok);
    for (Size i = 0; i < count; ++i) {
        CHECK(output[i] == input[i] * 2);
    }

    status = ParallelTransform(
        executor, input.data(), output.data(), count,
        [](Size index, const int& value) noexcept -> int {
            return value * 3 + static_cast<int>(index % 17u);
        },
        options);
    CHECK(status == Status::Ok);
    for (Size i = 0; i < count; ++i) {
        CHECK(output[i] == input[i] * 3 + static_cast<int>(i % 17u));
    }

    status = ParallelMap(executor, input.data(), output.data(), count,
                         [](const int& value) noexcept { return value + 7; });
    CHECK(status == Status::Ok);
    for (Size i = 0; i < count; ++i) {
        CHECK(output[i] == input[i] + 7);
    }

    // Null and empty handling.
    {
        int out = 0;
        status = ParallelTransform(executor, static_cast<const int*>(nullptr),
                                   &out, static_cast<Size>(1),
                                   [](const int& v) noexcept { return v; });
        CHECK(status == Status::InvalidArgument);
        int in = 0;
        status = ParallelTransform(executor, &in,
                                   static_cast<int*>(nullptr),
                                   static_cast<Size>(1),
                                   [](const int& v) noexcept { return v; });
        CHECK(status == Status::InvalidArgument);
        int emptyIn[1] = {1};
        int emptyOut[1] = {2};
        status = ParallelTransform(
            executor, ftl::sf::Span<const int>(emptyIn, 0),
            ftl::sf::Span<int>(emptyOut, 0),
            [](const int& v) noexcept { return v; });
        CHECK(status == Status::Empty);
    }

    // Small inline output.
    {
        int in[4] = {1, 2, 3, 4};
        int out[4] = {0, 0, 0, 0};
        status = ParallelMap(executor, in, out, static_cast<Size>(4),
                             [](const int& v) noexcept { return v * 5; });
        CHECK(status == Status::Ok);
        for (Size i = 0; i < 4; ++i) {
            CHECK(out[i] == in[i] * 5);
        }
    }

#if FTL_TEST_CHECKS_ACTIVE
    {
        std::vector<int> overlap(count, 5);
        status = ParallelTransform(
            executor, overlap.data(), overlap.data(), count,
            [](const int& v) noexcept { return v + 1; });
        CHECK(status == Status::InvalidArgument);
        CHECK(overlap[0] == 5);

        std::vector<int> partial(count, 7);
        status = ParallelTransform(
            executor, partial.data(), count, partial.data() + 1, count - 1,
            [](const int& v) noexcept { return v + 1; });
        CHECK(status == Status::InvalidArgument);

        status = ParallelTransform(
            executor, input.data(), count, output.data(), count - 10,
            [](const int& v) noexcept { return v; });
        CHECK(status == Status::InvalidArgument);
    }
#else
    {
        const int in[8] = {1, 2, 3, 4, 5, 6, 7, 8};
        int out[4] = {0, 0, 0, 0};
        status = ParallelTransform(
            executor, in, static_cast<Size>(8), out, static_cast<Size>(4),
            [](const int& v) noexcept { return v; });
        CHECK(status == Status::Ok);
        for (int i = 0; i < 4; ++i) {
            CHECK(out[i] == in[i]);
        }
    }
#endif

    // Stopped and nested paths.
    {
        Executor stopped(2, 16);
        int in[64];
        int out[64];
        for (int i = 0; i < 64; ++i) {
            in[i] = i;
            out[i] = 0;
        }
        status = ParallelMap(stopped, in, out, static_cast<Size>(64),
                             [](const int& v) noexcept { return v + 1; });
        CHECK(status == Status::Stopped);
        for (int i = 0; i < 64; ++i) {
            CHECK(out[i] == i + 1);
        }
    }
    {
        std::atomic<int> nestedStatus{-1};
        CHECK(executor.Submit([&]() noexcept {
            std::vector<int> localOut(512, 0);
            std::vector<int> localIn(512, 3);
            const Status localStatus = ParallelMap(
                executor, localIn.data(), localOut.data(), localIn.size(),
                [](const int& v) noexcept { return v + 1; });
            nestedStatus.store(static_cast<int>(localStatus),
                               std::memory_order_release);
        }));
        CHECK(executor.WaitIdle());
        CHECK(nestedStatus.load(std::memory_order_acquire) ==
              static_cast<int>(Status::NestedInline));
    }
}

struct DestroyToken {
    std::atomic<int>* Destroyed = nullptr;

    explicit DestroyToken(std::atomic<int>* counter) noexcept
        : Destroyed(counter) {}
    DestroyToken(const DestroyToken&) = delete;
    DestroyToken& operator=(const DestroyToken&) = delete;
    DestroyToken(DestroyToken&& other) noexcept
        : Destroyed(other.Destroyed) {
        other.Destroyed = nullptr;
    }
    DestroyToken& operator=(DestroyToken&& other) noexcept {
        if (this != &other) {
            if (Destroyed != nullptr) {
                Destroyed->fetch_add(1, std::memory_order_relaxed);
            }
            Destroyed = other.Destroyed;
            other.Destroyed = nullptr;
        }
        return *this;
    }
    ~DestroyToken() noexcept {
        if (Destroyed != nullptr) {
            Destroyed->fetch_add(1, std::memory_order_relaxed);
        }
    }
};

void TestTaskGroup() {
    Executor executor(4, 2048);
    CHECK(executor.Start());

    // Destructor drains accepted closures before locals are destroyed.
    {
        std::atomic<int> counter{0};
        {
            TaskGroup<Executor> group(executor);
            for (int i = 0; i < 200; ++i) {
                const Status status = group.Run([&counter]() noexcept {
                    ThisThread::yield();
                    counter.fetch_add(1, std::memory_order_relaxed);
                });
                CHECK(status == Status::Ok ||
                      status == Status::Backpressure);
                if (status == Status::Backpressure) {
                    CHECK(group.Wait() == Status::Ok);
                    --i;
                }
            }
        }
        CHECK(counter.load(std::memory_order_relaxed) == 200);
    }

    // Closure lifetime is exactly once through Wait and destructor.
    {
        std::atomic<int> destroyed{0};
        {
            TaskGroup<Executor> group(executor);
            CHECK(group.Run([token = DestroyToken(&destroyed)]() noexcept {
                      (void)token;
                  }) == Status::Ok);
            CHECK(group.Wait() == Status::Ok);
            CHECK(destroyed.load(std::memory_order_relaxed) == 1);
        }
        CHECK(destroyed.load(std::memory_order_relaxed) == 1);
    }
    {
        std::atomic<int> destroyed{0};
        {
            TaskGroup<Executor> group(executor);
            CHECK(group.Run([token = DestroyToken(&destroyed)]() noexcept {
                      (void)token;
                  }) == Status::Ok);
        }
        CHECK(destroyed.load(std::memory_order_relaxed) == 1);
    }

    // Group queue full returns Backpressure and rejects the closure.
    {
        Executor low(1, 8);
        CHECK(low.Start());
        SpinGate gate;
        std::atomic<int> started{0};
        GateContext context{&gate, &started};
        CHECK(low.Submit(
            ftl::sf::Scheduler::Task{&BlockTask, static_cast<void*>(&context)}));
        WaitUntil([&started] {
            return started.load(std::memory_order_acquire) == 1;
        });

        std::atomic<int> executed{0};
        std::atomic<int> rejectedDestroyed{0};
        TaskGroup<Executor> group(low, 2);
        CHECK(group.Run([&executed]() noexcept {
                  executed.fetch_add(1, std::memory_order_relaxed);
              }) == Status::Ok);
        CHECK(group.Run([&executed]() noexcept {
                  executed.fetch_add(1, std::memory_order_relaxed);
              }) == Status::Ok);
        CHECK(group.Run([&executed,
                         token = DestroyToken(&rejectedDestroyed)]() noexcept {
                  (void)token;
                  executed.fetch_add(1, std::memory_order_relaxed);
              }) == Status::Backpressure);
        CHECK(rejectedDestroyed.load(std::memory_order_relaxed) == 1);
        CHECK(group.Wait() == Status::Ok);
        CHECK(executed.load(std::memory_order_relaxed) == 2);
        gate.Release();
        CHECK(low.WaitIdle());
        CHECK(low.Stop(true));
    }

    // Scheduler queue rejection returns Backpressure; Wait caller-assists.
    {
        Executor low(1, 1);
        CHECK(low.Start());
        SpinGate gate;
        std::atomic<int> started{0};
        GateContext context{&gate, &started};
        CHECK(low.Submit(
            ftl::sf::Scheduler::Task{&BlockTask, static_cast<void*>(&context)}));
        WaitUntil([&started] {
            return started.load(std::memory_order_acquire) >= 1;
        });
        CHECK(low.Submit(
            ftl::sf::Scheduler::Task{&BlockTask, static_cast<void*>(&context)}));

        std::atomic<int> executed{0};
        TaskGroup<Executor> group(low, 4);
        const Status status = group.Run([&executed]() noexcept {
            executed.fetch_add(1, std::memory_order_release);
        });
        CHECK(status == Status::Backpressure);
        CHECK(group.Wait() == Status::Ok);
        CHECK(executed.load(std::memory_order_acquire) == 1);
        gate.Release();
        CHECK(low.WaitIdle());
        CHECK(low.Stop(true));
    }

    // Repeated stress: no lost or double closure completions.
    for (int round = 0; round < 6; ++round) {
        std::atomic<int> executed{0};
        std::atomic<int> destroyed{0};
        {
            TaskGroup<Executor> group(executor);
            for (int i = 0; i < 100; ++i) {
                const Status status = group.Run(
                    [&executed, token = DestroyToken(&destroyed)]() noexcept {
                        (void)token;
                        executed.fetch_add(1, std::memory_order_relaxed);
                    });
                CHECK(status == Status::Ok ||
                      status == Status::Backpressure);
                if (status == Status::Backpressure) {
                    CHECK(group.Wait() == Status::Ok);
                    --i;
                }
            }
            CHECK(group.Wait() == Status::Ok);
        }
        CHECK(executed.load(std::memory_order_relaxed) == 100);
        CHECK(destroyed.load(std::memory_order_relaxed) == 100);
    }

    // Use after Stop/inactive is rejected; existing work still drains.
    {
        TaskGroup<Executor> group(executor);
        std::atomic<int> executed{0};
        CHECK(group.Run([&executed]() noexcept {
                  executed.fetch_add(1, std::memory_order_relaxed);
              }) == Status::Ok);
        group.Stop();
        CHECK(!group.IsActive());
        CHECK(group.Run([&executed]() noexcept {
                  executed.fetch_add(1, std::memory_order_relaxed);
              }) == Status::Stopped);
        CHECK(group.Wait() == Status::Ok);
        CHECK(executed.load(std::memory_order_relaxed) == 1);
    }
    {
        Executor stopped(2, 16);
        TaskGroup<Executor> group(stopped);
        CHECK(group.Run([]() noexcept {}) == Status::Stopped);
        CHECK(group.Wait() == Status::Ok);
    }

    // Worker-thread Wait caller-assists group jobs without deadlock.
    {
        Executor single(1, 64);
        CHECK(single.Start());
        TaskGroup<Executor> group(single);
        std::atomic<int> jobs{0};
        std::atomic<int> waitStatus{-1};
        CHECK(single.Submit([&]() noexcept {
            for (int i = 0; i < 5; ++i) {
                const Status runStatus =
                    group.Run([&jobs]() noexcept {
                        jobs.fetch_add(1, std::memory_order_relaxed);
                    });
                if (runStatus != Status::Ok) {
                    waitStatus.store(999, std::memory_order_release);
                    return;
                }
            }
            waitStatus.store(static_cast<int>(group.Wait()),
                             std::memory_order_release);
        }));
        CHECK(single.WaitIdle());
        CHECK(waitStatus.load(std::memory_order_acquire) ==
              static_cast<int>(Status::Ok));
        CHECK(jobs.load(std::memory_order_relaxed) == 5);
    }

    // Waiting inside the same group task returns NestedWait, no deadlock.
    {
        TaskGroup<Executor> group(executor);
        std::atomic<int> nestedStatus{-1};
        CHECK(group.Run([&group, &nestedStatus]() noexcept {
            const Status status = group.Wait();
            nestedStatus.store(static_cast<int>(status),
                               std::memory_order_release);
        }) == Status::Ok);
        CHECK(group.Wait() == Status::Ok);
        CHECK(nestedStatus.load(std::memory_order_acquire) ==
              static_cast<int>(Status::NestedWait));
    }
}

void TestPipeline() {
    struct Item {
        int Id;
        int Value;
    };

    const int itemCount = 400;
    Executor executor(4, 4096);
    CHECK(executor.Start());

    // Three stages, deterministic order, all stages run on scheduler workers.
    {
        std::vector<int> results(static_cast<Size>(itemCount), -1);
        std::vector<int> order(static_cast<Size>(itemCount), -1);
        int completionIndex = 0;
        std::atomic<int> workerStages{0};
        std::atomic<int> nonWorkerStages{0};
        Pipeline<Item> pipeline(executor, 32);
        CHECK(pipeline.Stage([&](Item& item) noexcept {
                  if (executor.IsWorkerThread()) {
                      workerStages.fetch_add(1, std::memory_order_relaxed);
                  } else {
                      nonWorkerStages.fetch_add(1, std::memory_order_relaxed);
                  }
                  item.Value += 1;
              }) == Status::Ok);
        CHECK(pipeline.Stage([&](Item& item) noexcept {
                  if (executor.IsWorkerThread()) {
                      workerStages.fetch_add(1, std::memory_order_relaxed);
                  } else {
                      nonWorkerStages.fetch_add(1, std::memory_order_relaxed);
                  }
                  item.Value *= 2;
              }) == Status::Ok);
        CHECK(pipeline.Stage([&](Item& item) noexcept {
                  if (executor.IsWorkerThread()) {
                      workerStages.fetch_add(1, std::memory_order_relaxed);
                  } else {
                      nonWorkerStages.fetch_add(1, std::memory_order_relaxed);
                  }
                  item.Value += 3;
                  results[static_cast<Size>(item.Id)] = item.Value;
                  if (completionIndex >= 0 &&
                      completionIndex < itemCount) {
                      order[static_cast<Size>(completionIndex)] = item.Id;
                  }
                  ++completionIndex;
              }) == Status::Ok);
        CHECK(pipeline.StageCount() == 3u);
        CHECK(pipeline.Start() == Status::Ok);
        for (int i = 0; i < itemCount; ++i) {
            for (;;) {
                const Status status =
                    pipeline.Push(Item{i, i});
                if (status == Status::Ok) {
                    break;
                }
                CHECK(status == Status::Backpressure);
                ThisThread::yield();
            }
        }
        CHECK(pipeline.Wait() == Status::Ok);
        CHECK(pipeline.CompletedCount() ==
              static_cast<ftl::Uint64>(itemCount));
        CHECK(pipeline.PushedCount() == static_cast<ftl::Uint64>(itemCount));
        CHECK(pipeline.IsIdle());
        CHECK(workerStages.load(std::memory_order_relaxed) == itemCount * 3);
        CHECK(nonWorkerStages.load(std::memory_order_relaxed) == 0);
        for (int i = 0; i < itemCount; ++i) {
            CHECK(results[static_cast<Size>(i)] == i * 2 + 5);
            CHECK(order[static_cast<Size>(i)] == i);
        }
        CHECK(pipeline.Stop(true) == Status::Ok);
        CHECK(pipeline.Push(Item{1, 1}) == Status::Stopped);
        CHECK(!pipeline.IsAccepting());
    }

    // Bounded queue backpressure with a blocked stage.
    {
        Executor slow(1, 64);
        CHECK(slow.Start());
        std::vector<int> results(6, -1);
        SpinGate gate;
        std::atomic<bool> entered{false};
        Pipeline<Item> pipeline(slow, 4);
        CHECK(pipeline.Stage([&](Item& item) noexcept {
                  if (item.Id == 0) {
                      entered.store(true, std::memory_order_release);
                      gate.Wait();
                  }
                  item.Value += 10;
                  results[static_cast<Size>(item.Id)] = item.Value;
              }) == Status::Ok);
        CHECK(pipeline.Start() == Status::Ok);
        CHECK(pipeline.Push(Item{0, 0}) == Status::Ok);
        WaitUntil([&entered] {
            return entered.load(std::memory_order_acquire);
        });
        for (int i = 1; i <= 4; ++i) {
            CHECK(pipeline.Push(Item{i, 0}) == Status::Ok);
        }
        CHECK(pipeline.Push(Item{5, 0}) == Status::Backpressure);
        CHECK(pipeline.PushedCount() == 5u);
        gate.Release();
        CHECK(pipeline.Drain() == Status::Ok);
        CHECK(pipeline.CompletedCount() == 5u);
        for (int i = 0; i < 5; ++i) {
            CHECK(results[static_cast<Size>(i)] == 10);
        }
        CHECK(results[5] == -1);
        CHECK(slow.Stop(true));
    }

    // Stage validation, empty pipeline and Stop(false) drain semantics.
    {
        Pipeline<Item> empty(executor, 4);
        CHECK(empty.Start() == Status::InvalidArgument);

        Pipeline<Item> stopping(executor, 8);
        CHECK(stopping.Start() == Status::InvalidArgument);
        std::atomic<int> applied{0};
        CHECK(stopping.Stage([&applied](Item& item) noexcept {
                  item.Value += 1;
                  applied.fetch_add(1, std::memory_order_relaxed);
              }) == Status::Ok);
        CHECK(stopping.Start() == Status::Ok);
        CHECK(stopping.Stage([](Item&) noexcept {}) == Status::InvalidArgument);
        for (int i = 0; i < 8; ++i) {
            CHECK(stopping.Push(Item{i, i}) == Status::Ok);
        }
        CHECK(stopping.Stop(false) == Status::Ok);
        CHECK(stopping.Push(Item{9, 9}) == Status::Stopped);
        CHECK(stopping.Wait() == Status::Ok);
        CHECK(applied.load(std::memory_order_relaxed) == 8);
    }
}

struct CounterState {
    ftl::Uint32 Hits;
    ftl::Uint64 Sum;
};

struct ThreadLocalTaskContext {
    ThreadLocal<CounterState>* Local;
    SpinGate* Gate;
    std::atomic<int>* Started;
    std::atomic<int>* Next;
    std::atomic<ftl::UintPtr>* Addresses;
};

void ThreadLocalTask(void* raw) {
    ThreadLocalTaskContext* context =
        static_cast<ThreadLocalTaskContext*>(raw);
    CounterState& state = context->Local->Get();
    state.Hits += 1;
    const int index = context->Next->fetch_add(1, std::memory_order_relaxed);
    if (index >= 0 && index < 4) {
        context->Addresses[index].store(
            reinterpret_cast<ftl::UintPtr>(&state),
            std::memory_order_relaxed);
    }
    context->Started->fetch_add(1, std::memory_order_release);
    context->Gate->Wait();
}

void TestCustomExecutor() {
    {
        CustomExecutor custom(4, 4);
        CHECK(custom.Start());
        std::vector<unsigned> hits(10003, 0u);
        ParallelOptions options;
        options.mode = ExecMode::Dynamic;
        options.chunkSize = 256;
        const Status status = ParallelFor(
            custom, hits.data(), hits.size(),
            [&hits](Size index) noexcept { hits[index] += 1u; }, options);
        CHECK(status == Status::Ok);
        for (unsigned value : hits) {
            CHECK(value == 1u);
        }
        std::vector<int> values(10003);
        int expected = 0;
        for (Size i = 0; i < values.size(); ++i) {
            values[i] = static_cast<int>((i % 41u) + 1u);
            expected += values[i];
        }
        int sum = 0;
        CHECK(ParallelSum(custom, values.data(), values.size(), sum) ==
              Status::Ok);
        CHECK(sum == expected);
        CHECK(custom.Stop(true));
    }
    {
        // Reported worker count above the fixed slot arrays must clamp safely.
        CustomExecutor custom(4, 300);
        CHECK(custom.Start());
        std::vector<unsigned> hits(100003, 0u);
        ParallelOptions options;
        options.mode = ExecMode::Static;
        options.chunkSize = 256;
        const Status status = ParallelFor(
            custom, hits.data(), hits.size(),
            [&hits](Size index) noexcept { hits[index] += 1u; }, options);
        CHECK(status == Status::Ok || status == Status::Backpressure);
        for (unsigned value : hits) {
            CHECK(value == 1u);
        }
        std::vector<int> values(100003, 3);
        int sum = 0;
        const Status reduceStatus =
            ParallelSum(custom, values.data(), values.size(), sum);
        CHECK(reduceStatus == Status::Ok ||
              reduceStatus == Status::Backpressure);
        CHECK(sum == 300009);
        CHECK(custom.WaitIdle());
        CHECK(custom.Stop(true));
    }
}

void TestPipelineConcurrentDrain() {
    for (int round = 0; round < 4; ++round) {
        std::atomic<int> drainWorkerQuery{0};
        CustomExecutor executor(1, 1, &drainWorkerQuery);
        CHECK(executor.Start());
        SpinGate gate;
        std::atomic<int> started{0};
        GateContext gateContext{&gate, &started};
        CHECK(executor.Submit(ftl::sf::Scheduler::Task{
            &BlockTask, static_cast<void*>(&gateContext)}));
        WaitUntil([&started] {
            return started.load(std::memory_order_acquire) >= 1;
        });

        Pipeline<int>* pipeline = new Pipeline<int>(executor, 8);
        std::atomic<int> drainResult{-1};
        std::atomic<int> processed{0};
        CHECK(pipeline->Stage(
            [pipeline, &drainWorkerQuery, &processed](int& value) noexcept {
                if (value == 0) {
                    WaitUntil([&drainWorkerQuery] {
                        return drainWorkerQuery.load(
                                   std::memory_order_acquire) != 0;
                    });
                    Pipeline<int>* target = pipeline;
                    delete target;
                }
                ++value;
                processed.fetch_add(1, std::memory_order_relaxed);
            }) == Status::Ok);
        CHECK(pipeline->Start() == Status::Ok);
        CHECK(pipeline->Push(0) == Status::Ok);
        CHECK(pipeline->Push(1) == Status::Ok);
        gate.Release();

        std::thread drainer([&]() noexcept {
            const Status status = pipeline->Drain();
            drainResult.store(static_cast<int>(status),
                              std::memory_order_release);
        });
        CHECK(WaitUntilFor([&]() {
            return drainResult.load(std::memory_order_acquire) != -1;
        }, 5000));
        drainer.join();
        CHECK(drainResult.load(std::memory_order_acquire) ==
              static_cast<int>(Status::Ok));
        CHECK(executor.WaitIdle());
        CHECK(processed.load(std::memory_order_acquire) == 2);
        CHECK(executor.Stop(true));
    }
}

void TestThreadLocal() {
    {
        ThreadLocal<int> local(8);
        CHECK(local.IsValid());
        CHECK(local.Capacity() == 8u);
        int* first = &local.Get(0);
        int* second = &local.Get(1);
        CHECK((reinterpret_cast<ftl::UintPtr>(first) % FTL_CACHE_LINE) == 0u);
        CHECK((reinterpret_cast<ftl::UintPtr>(second) % FTL_CACHE_LINE) == 0u);
        const ftl::UintPtr distance =
            reinterpret_cast<ftl::UintPtr>(second) >
                    reinterpret_cast<ftl::UintPtr>(first)
                ? reinterpret_cast<ftl::UintPtr>(second) -
                      reinterpret_cast<ftl::UintPtr>(first)
                : reinterpret_cast<ftl::UintPtr>(first) -
                      reinterpret_cast<ftl::UintPtr>(second);
        CHECK(distance >= static_cast<ftl::UintPtr>(FTL_CACHE_LINE));
        local.ForEach([](int& value) noexcept { value = 5; });
        local.ForEachIndexed([](ftl::Uint32 index, int& value) noexcept {
            CHECK(value == 5);
            value = static_cast<int>(index);
        });
        for (ftl::Uint32 i = 0; i < 8; ++i) {
            CHECK(local.Get(i) == static_cast<int>(i));
        }
    }

    // Per-frame counters in ParallelFor without locks or false sharing.
    {
        Executor executor(4, 128);
        CHECK(executor.Start());
        ThreadLocal<CounterState> local(8);
        const Size count = 20000;
        ParallelOptions options;
        options.mode = ExecMode::Static;
        const Status status = ParallelFor(
            executor, count,
            [&local](Size index) noexcept {
                CounterState& state = local.Get();
                ++state.Hits;
                state.Sum += static_cast<ftl::Uint64>(index);
            },
            options);
        CHECK(status == Status::Ok);
        ftl::Uint64 totalHits = 0;
        ftl::Uint64 totalSum = 0;
        ftl::Uint32 usedSlots = 0;
        local.ForEachIndexed([&](ftl::Uint32, CounterState& state) noexcept {
            totalHits += state.Hits;
            totalSum += state.Sum;
            if (state.Hits != 0) {
                ++usedSlots;
            }
        });
        const ftl::Uint64 expectedSum =
            static_cast<ftl::Uint64>(count) *
            static_cast<ftl::Uint64>(count - 1) / 2u;
        CHECK(totalHits == count);
        CHECK(totalSum == expectedSum);
        CHECK(usedSlots >= 2u);

        // Cleanup through ForEach.
        local.ForEach([](CounterState& state) noexcept {
            state.Hits = 0;
            state.Sum = 0;
        });
        local.ForEach([](CounterState& state) noexcept {
            CHECK(state.Hits == 0);
            CHECK(state.Sum == 0);
        });

        // Distinct persistent worker slots, reused across waves.
        ThreadLocal<CounterState> waveLocal(8);
        std::atomic<ftl::UintPtr> firstWave[4] = {};
        std::atomic<ftl::UintPtr> secondWave[4] = {};
        for (int wave = 0; wave < 2; ++wave) {
            SpinGate gate;
            std::atomic<int> started{0};
            std::atomic<int> next{0};
            ThreadLocalTaskContext context{
                &waveLocal, &gate, &started, &next,
                wave == 0 ? firstWave : secondWave};
            for (int i = 0; i < 4; ++i) {
                CHECK(executor.Submit(ftl::sf::Scheduler::Task{
                    &ThreadLocalTask, static_cast<void*>(&context)}));
            }
            WaitUntil([&started] {
                return started.load(std::memory_order_acquire) == 4;
            });
            gate.Release();
            CHECK(executor.WaitIdle());
        }
        std::vector<ftl::UintPtr> firstSorted;
        std::vector<ftl::UintPtr> secondSorted;
        for (int i = 0; i < 4; ++i) {
            const ftl::UintPtr address =
                firstWave[i].load(std::memory_order_relaxed);
            CHECK(address != 0u);
            CHECK((address % FTL_CACHE_LINE) == 0u);
            firstSorted.push_back(address);
            secondSorted.push_back(
                secondWave[i].load(std::memory_order_relaxed));
        }
        for (int i = 0; i < 4; ++i) {
            for (int j = i + 1; j < 4; ++j) {
                CHECK(firstSorted[static_cast<Size>(i)] !=
                      firstSorted[static_cast<Size>(j)]);
            }
        }
        std::sort(firstSorted.begin(), firstSorted.end());
        std::sort(secondSorted.begin(), secondSorted.end());
        CHECK(firstSorted == secondSorted);
        ftl::Uint32 hits = 0;
        waveLocal.ForEach([&hits](CounterState& state) noexcept {
            hits += state.Hits;
        });
        CHECK(hits == 8u);
    }

    // Placement-new reuse at the same address must not collide cache keys.
    {
        alignas(ThreadLocal<int>) unsigned char storage[sizeof(ThreadLocal<int>)];
        ThreadLocal<int>* old =
            ::new (static_cast<void*>(storage)) ThreadLocal<int>(4);
        int* oldPointer = &old->Get();
        *oldPointer = 42;
        old->~ThreadLocal<int>();
        {
            ThreadLocal<int> thief(4);
            int* thiefPointer = &thief.Get();
            *thiefPointer = 99;
            ThreadLocal<int>* fresh =
                ::new (static_cast<void*>(storage)) ThreadLocal<int>(8);
            int* freshPointer = &fresh->Get();
            CHECK(freshPointer != oldPointer);
            CHECK(*freshPointer == 0);
            *freshPointer = 7;
            CHECK(*thiefPointer == 99);
            fresh->~ThreadLocal<int>();
        }
    }

    // Persistent per-thread mapping beyond the 64-entry TLS cache.
    {
        const int ownerCount = 80;
        std::vector<ThreadLocal<int>*> owners;
        owners.reserve(static_cast<Size>(ownerCount));
        for (int i = 0; i < ownerCount; ++i) {
            owners.push_back(new ThreadLocal<int>(2));
        }
        int* firstPointer = &owners[0]->Get();
        *firstPointer = 1234;
        for (int i = 1; i < ownerCount; ++i) {
            owners[static_cast<Size>(i)]->Get() = 1000 + i;
        }
        int* again = &owners[0]->Get();
        CHECK(again == firstPointer);
        CHECK(*again == 1234);
        for (int i = 1; i < ownerCount; ++i) {
            CHECK(owners[static_cast<Size>(i)]->Get() == 1000 + i);
        }
        for (ThreadLocal<int>* owner : owners) {
            delete owner;
        }
    }

    // Per-instance overflow isolation across two overflowing instances.
    {
        Executor overflowExecutor(1, 64);
        CHECK(overflowExecutor.Start());
        ThreadLocal<int> firstInstance(1);
        ThreadLocal<int> secondInstance(1);
        int* mainFirst = &firstInstance.Get();
        int* mainSecond = &secondInstance.Get();
        *mainFirst = 1;
        *mainSecond = 2;
        std::atomic<int*> workerFirst{nullptr};
        std::atomic<int*> workerSecond{nullptr};
        CHECK(overflowExecutor.Submit([&]() noexcept {
            int* first = &firstInstance.Get();
            int* second = &secondInstance.Get();
            *first = 11;
            *second = 22;
            workerFirst.store(first, std::memory_order_release);
            workerSecond.store(second, std::memory_order_release);
        }));
        CHECK(overflowExecutor.WaitIdle());
        int* workerFirstPtr = workerFirst.load(std::memory_order_acquire);
        int* workerSecondPtr = workerSecond.load(std::memory_order_acquire);
        CHECK(workerFirstPtr != nullptr);
        CHECK(workerSecondPtr != nullptr);
        CHECK(workerFirstPtr != mainFirst);
        CHECK(workerSecondPtr != mainSecond);
        CHECK(workerFirstPtr != workerSecondPtr);
        CHECK(*workerFirstPtr == 11);
        CHECK(*workerSecondPtr == 22);
        CHECK(*mainFirst == 1);
        CHECK(*mainSecond == 2);
        CHECK(overflowExecutor.Stop(true));
    }
}

void TestDroppedTasksComplete() {
    // ParallelFor: Stop(false) discards a queued guarded closure; caller covers
    // the dropped slot and returns Stopped without hanging.
    {
        Executor executor(2, 64);
        CHECK(executor.Start());
        SpinGate gate;
        std::atomic<int> started{0};
        GateContext context{&gate, &started};
        CHECK(executor.Submit(ftl::sf::Scheduler::Task{
            &BlockTask, static_cast<void*>(&context)}));
        WaitUntil([&started] {
            return started.load(std::memory_order_acquire) >= 1;
        });
        CHECK(executor.Submit(ftl::sf::Scheduler::Task{
            &BlockTask, static_cast<void*>(&context)}));
        WaitUntil([&started] {
            return started.load(std::memory_order_acquire) >= 2;
        });

        std::vector<unsigned> hits(10003, 0u);
        std::atomic<int> status{-1};
        ParallelOptions options;
        options.mode = ExecMode::Static;
        options.chunkSize = 256;
        std::thread worker([&]() noexcept {
            const Status result = ParallelFor(
                executor, hits.data(), hits.size(),
                [&hits](Size index) noexcept { hits[index] += 1u; },
                options);
            status.store(static_cast<int>(result), std::memory_order_release);
        });
        CHECK(WaitUntilFor([&]() {
            return executor.GetStats().QueueDepth >= 1u;
        }, 5000));
        std::thread stopper([&]() noexcept { (void)executor.Stop(false); });
        CHECK(WaitUntilFor([&]() {
            return status.load(std::memory_order_acquire) != -1;
        }, 5000));
        gate.Release();
        stopper.join();
        worker.join();
        CHECK(status.load(std::memory_order_acquire) ==
              static_cast<int>(Status::Stopped));
        for (unsigned value : hits) {
            CHECK(value == 1u);
        }
    }

    // ParallelReduce: same drop-aware accounting for a queued guarded closure.
    {
        Executor executor(2, 64);
        CHECK(executor.Start());
        SpinGate gate;
        std::atomic<int> started{0};
        GateContext context{&gate, &started};
        CHECK(executor.Submit(ftl::sf::Scheduler::Task{
            &BlockTask, static_cast<void*>(&context)}));
        WaitUntil([&started] {
            return started.load(std::memory_order_acquire) >= 1;
        });
        CHECK(executor.Submit(ftl::sf::Scheduler::Task{
            &BlockTask, static_cast<void*>(&context)}));
        WaitUntil([&started] {
            return started.load(std::memory_order_acquire) >= 2;
        });

        std::vector<int> values(10003, 0);
        int expected = 0;
        for (Size i = 0; i < values.size(); ++i) {
            values[i] = static_cast<int>((i % 29u) + 1u);
            expected += values[i];
        }
        std::atomic<int> status{-1};
        std::atomic<int> sum{-1};
        std::thread worker([&]() noexcept {
            int result = 0;
            const Status callStatus =
                ParallelSum(executor, values.data(), values.size(), result);
            sum.store(result, std::memory_order_release);
            status.store(static_cast<int>(callStatus),
                         std::memory_order_release);
        });
        CHECK(WaitUntilFor([&]() {
            return executor.GetStats().QueueDepth >= 1u;
        }, 5000));
        std::thread stopper([&]() noexcept { (void)executor.Stop(false); });
        CHECK(WaitUntilFor([&]() {
            return status.load(std::memory_order_acquire) != -1;
        }, 5000));
        gate.Release();
        stopper.join();
        worker.join();
        CHECK(status.load(std::memory_order_acquire) ==
              static_cast<int>(Status::Stopped));
        CHECK(sum.load(std::memory_order_acquire) == expected);
    }
}

void TestPipelineReentrant() {
    Executor executor(1, 64);
    CHECK(executor.Start());

    {
        SpinGate gate;
        std::atomic<int> started{0};
        GateContext gateContext{&gate, &started};
        CHECK(executor.Submit(ftl::sf::Scheduler::Task{
            &BlockTask, static_cast<void*>(&gateContext)}));
        WaitUntil([&started] {
            return started.load(std::memory_order_acquire) >= 1;
        });
        Pipeline<int> pipeline(executor, 8);
        std::atomic<int> drainStatus{-1};
        std::atomic<int> waitStatus{-1};
        std::atomic<int> stopStatus{-1};
        std::atomic<int> applied{0};
        CHECK(pipeline.Stage(
            [&](int& value) noexcept {
                if (value == 0) {
                    drainStatus.store(static_cast<int>(pipeline.Drain()),
                                      std::memory_order_release);
                    waitStatus.store(static_cast<int>(pipeline.Wait()),
                                     std::memory_order_release);
                    stopStatus.store(static_cast<int>(pipeline.Stop(true)),
                                     std::memory_order_release);
                }
                ++value;
                applied.fetch_add(1, std::memory_order_relaxed);
            }) == Status::Ok);
        CHECK(pipeline.Start() == Status::Ok);
        CHECK(pipeline.Push(0) == Status::Ok);
        CHECK(pipeline.Push(1) == Status::Ok);
        CHECK(pipeline.Push(2) == Status::Ok);
        gate.Release();
        CHECK(pipeline.Wait() == Status::Ok);
        CHECK(drainStatus.load(std::memory_order_acquire) ==
              static_cast<int>(Status::NestedWait));
        CHECK(waitStatus.load(std::memory_order_acquire) ==
              static_cast<int>(Status::NestedWait));
        CHECK(stopStatus.load(std::memory_order_acquire) ==
              static_cast<int>(Status::NestedWait));
        CHECK(applied.load(std::memory_order_acquire) == 3);
        CHECK(executor.WaitIdle());
    }

    {
        SpinGate gate;
        std::atomic<int> started{0};
        GateContext gateContext{&gate, &started};
        CHECK(executor.Submit(ftl::sf::Scheduler::Task{
            &BlockTask, static_cast<void*>(&gateContext)}));
        WaitUntil([&started] {
            return started.load(std::memory_order_acquire) >= 1;
        });
        std::atomic<int> applied{0};
        Pipeline<int>* pipeline = new Pipeline<int>(executor, 8);
        CHECK(pipeline->Stage([pipeline, &applied](int& value) noexcept {
                  ++value;
                  applied.fetch_add(1, std::memory_order_relaxed);
                  if (value == 1) {
                      Pipeline<int>* target = pipeline;
                      delete target;
                  }
              }) == Status::Ok);
        CHECK(pipeline->Start() == Status::Ok);
        for (int i = 0; i < 4; ++i) {
            CHECK(pipeline->Push(i) == Status::Ok);
        }
        gate.Release();
        CHECK(executor.WaitIdle());
        CHECK(applied.load(std::memory_order_acquire) == 4);
    }
    CHECK(executor.Stop(true));
}

struct ScopeToken {
    int Magic;
    explicit ScopeToken(int magic) noexcept : Magic(magic) {}
    ~ScopeToken() noexcept { Magic = 0; }
};

void TestTaskGroupOwnDestructor() {
    Executor executor(1, 64);
    CHECK(executor.Start());
    SpinGate initialGate;
    std::atomic<int> started{0};
    GateContext gateContext{&initialGate, &started};
    CHECK(executor.Submit(ftl::sf::Scheduler::Task{
        &BlockTask, static_cast<void*>(&gateContext)}));
    WaitUntil([&started] {
        return started.load(std::memory_order_acquire) >= 1;
    });

    SpinGate afterDeleteGate;
    std::atomic<int> deleted{0};
    std::atomic<int> secondMagic{0};
    {
        ScopeToken token(0x5A5A);
        TaskGroup<Executor>* group = new TaskGroup<Executor>(executor, 4);
        CHECK(group->Run([group, &deleted, &afterDeleteGate]() noexcept {
                  delete group;
                  deleted.store(1, std::memory_order_release);
                  afterDeleteGate.Wait();
              }) == Status::Ok);
        CHECK(group->Run([&token, &secondMagic]() noexcept {
                  secondMagic.store(token.Magic, std::memory_order_release);
              }) == Status::Ok);
        initialGate.Release();
        CHECK(WaitUntilFor([&]() {
            return deleted.load(std::memory_order_acquire) == 1;
        }, 5000));
        CHECK(secondMagic.load(std::memory_order_acquire) == 0x5A5A);
    }
    afterDeleteGate.Release();
    CHECK(executor.WaitIdle());
    CHECK(secondMagic.load(std::memory_order_acquire) == 0x5A5A);
    CHECK(executor.Stop(true));

    // Same deletion when an external Wait caller-assists the first closure.
    SpinGate externalGate;
    std::atomic<int> externalStarted{0};
    GateContext externalContext{&externalGate, &externalStarted};
    CHECK(executor.Start());
    CHECK(executor.Submit(ftl::sf::Scheduler::Task{
        &BlockTask, static_cast<void*>(&externalContext)}));
    WaitUntil([&externalStarted] {
        return externalStarted.load(std::memory_order_acquire) >= 1;
    });
    ScopeToken externalToken(0x3456);
    std::atomic<int> externalMagic{0};
    TaskGroup<Executor>* externalGroup =
        new TaskGroup<Executor>(executor, 4);
    CHECK(externalGroup->Run([externalGroup]() noexcept {
              delete externalGroup;
          }) == Status::Ok);
    CHECK(externalGroup->Run([&externalToken, &externalMagic]() noexcept {
              externalMagic.store(externalToken.Magic,
                                  std::memory_order_release);
          }) == Status::Ok);
    CHECK(externalGroup->Wait() == Status::Ok);
    CHECK(externalMagic.load(std::memory_order_acquire) == 0x3456);
    externalGate.Release();
    CHECK(executor.WaitIdle());
    CHECK(executor.Stop(true));
}

template <typename T>
void CheckAlignedStructChunks(Executor& executor, Size offsetBytes) {
    const Size stride = detail::CacheLineElements(sizeof(T));
    const Size count = stride * 8u + 3u;
    const Size chunk = stride * 2u;
    std::vector<unsigned char> raw(
        sizeof(T) * (count + 16u) + 2u * static_cast<Size>(FTL_CACHE_LINE));
    const ftl::UintPtr rawBase =
        (reinterpret_cast<ftl::UintPtr>(raw.data()) +
         static_cast<ftl::UintPtr>(FTL_CACHE_LINE - 1)) &
        ~static_cast<ftl::UintPtr>(FTL_CACHE_LINE - 1);
    T* data = reinterpret_cast<T*>(rawBase + offsetBytes);
    std::vector<unsigned> hits(count, 0u);
    std::atomic<bool> sawNonZeroAligned{false};
    const ExecMode modes[3] = {ExecMode::Static, ExecMode::Dynamic,
                               ExecMode::Guided};
    for (ExecMode mode : modes) {
        std::fill(hits.begin(), hits.end(), 0u);
        sawNonZeroAligned.store(false, std::memory_order_relaxed);
        ParallelOptions options;
        options.mode = mode;
        options.chunkSize = chunk;
        options.minParallelCount = 1;
        const Status status = ParallelFor(
            executor, data, count,
            [&](Size begin, Size end) noexcept {
                if (begin != 0) {
                    CHECK((reinterpret_cast<ftl::UintPtr>(data + begin) %
                           static_cast<ftl::UintPtr>(FTL_CACHE_LINE)) == 0);
                    sawNonZeroAligned.store(true, std::memory_order_relaxed);
                }
                if (end != count) {
                    CHECK((reinterpret_cast<ftl::UintPtr>(data + end) %
                           static_cast<ftl::UintPtr>(FTL_CACHE_LINE)) == 0);
                }
                for (Size i = begin; i < end; ++i) {
                    hits[i] += 1u;
                }
            },
            options);
        CHECK(status == Status::Ok);
        for (Size i = 0; i < count; ++i) {
            CHECK(hits[i] == 1u);
        }
        CHECK(sawNonZeroAligned.load(std::memory_order_relaxed));
    }
}

namespace {
struct alignas(4) Bytes12 {
    unsigned char Data[12];
};
struct alignas(8) Bytes24 {
    unsigned char Data[24];
};
struct alignas(16) Bytes48 {
    unsigned char Data[48];
};
struct alignas(8) Bytes72 {
    unsigned char Data[72];
};
static_assert(sizeof(Bytes12) == 12 && sizeof(Bytes24) == 24 &&
                  sizeof(Bytes48) == 48 && sizeof(Bytes72) == 72,
              "alignment test struct sizes changed");
} // namespace

void TestChunkAlignment() {
    Executor executor(4, 256);
    CHECK(executor.Start());
    CheckAlignedStructChunks<Bytes12>(executor, 0);
    CheckAlignedStructChunks<Bytes24>(executor, 0);
    CheckAlignedStructChunks<Bytes48>(executor, 0);
    CheckAlignedStructChunks<Bytes72>(executor, 0);
    CheckAlignedStructChunks<Bytes12>(executor, 4);
    CheckAlignedStructChunks<Bytes24>(executor, 8);
    CheckAlignedStructChunks<Bytes48>(executor, 16);
    CheckAlignedStructChunks<Bytes72>(executor, 8);
    CHECK(executor.Stop(true));
}

void TestAllocationBalance() {
    Executor executor(2, 256);
    CHECK(executor.Start());
    const ftl::mt::u64 baseline = detail::LiveParallelAllocations();
    for (int round = 0; round < 12; ++round) {
        {
            TaskGroup<Executor> group(executor, 8);
            for (int i = 0; i < 4; ++i) {
                CHECK(group.Run([]() noexcept {}) == Status::Ok);
            }
            CHECK(group.Wait() == Status::Ok);
        }
        {
            Pipeline<int> pipeline(executor, 8);
            CHECK(pipeline.Stage([](int& value) noexcept { ++value; }) ==
                  Status::Ok);
            CHECK(pipeline.Start() == Status::Ok);
            for (int i = 0; i < 4; ++i) {
                CHECK(pipeline.Push(i) == Status::Ok);
            }
            CHECK(pipeline.Drain() == Status::Ok);
            CHECK(pipeline.Stop(true) == Status::Ok);
        }
        {
            ThreadLocal<int> local(2);
            CHECK(local.Get() == 0);
            local.Get() = 5;
            local.Get(0) = 6;
        }
    }
    CHECK(executor.WaitIdle());
    CHECK(detail::LiveParallelAllocations() == baseline);
    CHECK(executor.Stop(true));
}

#if FTL_TEST_HAS_STDERR_CAPTURE
template <typename Function>
std::string CaptureStderr(Function&& function) {
    std::fflush(stderr);
    FILE* temporary = std::tmpfile();
    if (temporary == nullptr) {
        function();
        return std::string();
    }
    const int saved = ::dup(fileno(stderr));
    const int target = fileno(temporary);
    (void)::dup2(target, fileno(stderr));
    function();
    std::fflush(stderr);
    (void)::dup2(saved, fileno(stderr));
    ::close(saved);
    std::fseek(temporary, 0, SEEK_SET);
    std::string text;
    char buffer[512];
    for (;;) {
        const size_t read = std::fread(buffer, 1, sizeof(buffer), temporary);
        if (read == 0) {
            break;
        }
        text.append(buffer, read);
    }
    std::fclose(temporary);
    return text;
}
#endif

bool HasWarningFor(const std::string& text, const char* id) {
    const std::string needle = std::string("warning: [") + id + "] EN: ";
    const size_t position = text.find(needle);
    if (position == std::string::npos) {
        return false;
    }
    if (text.find(" | RU: ", position) == std::string::npos) {
        return false;
    }
    const size_t lineStart =
        position == 0 ? 0 : text.rfind('\n', position - 1) + 1;
    const std::string linePrefix = text.substr(lineStart, position - lineStart);
    return linePrefix.find("ParallelTest.cpp:") != std::string::npos &&
           linePrefix.find(':') != std::string::npos;
}

void TestDiagnostics() {
#if FTL_TEST_HAS_STDERR_CAPTURE && FTL_TEST_CHECKS_ACTIVE
    Executor executor(2, 64);
    CHECK(executor.Start());

    {
        const std::string text = CaptureStderr([&] {
            const Status status = ParallelFor(
                executor, static_cast<Size>(0), [](Size) noexcept {});
            CHECK(status == Status::Empty);
        });
        CHECK(HasWarningFor(text, "FTL-MT-01"));
    }
    {
        const std::string text = CaptureStderr([&] {
            ParallelOptions options;
            options.chunkSize = 0;
            const Status status = ParallelFor(
                executor, static_cast<Size>(128), [](Size) noexcept {},
                options);
            CHECK(status == Status::Ok);
        });
        CHECK(HasWarningFor(text, "FTL-MT-04"));
    }
    {
        const std::string text = CaptureStderr([&] {
            const Status status = ParallelFor(
                executor, static_cast<Size>(10), [](Size) noexcept {});
            CHECK(status == Status::Ok);
        });
        CHECK(HasWarningFor(text, "FTL-MT-06"));
        CHECK(text.find("plain loop") != std::string::npos);
    }
    {
        const std::string text = CaptureStderr([&] {
            int values[64];
            for (int i = 0; i < 64; ++i) {
                values[i] = i;
            }
            const Status status = ParallelTransform(
                executor, values, values, static_cast<Size>(64),
                [](const int& v) noexcept { return v + 1; });
            CHECK(status == Status::InvalidArgument);
        });
        CHECK(HasWarningFor(text, "FTL-MT-07"));
    }
    {
        const std::string text = CaptureStderr([&] {
            int input[64];
            int output[32];
            for (int i = 0; i < 64; ++i) {
                input[i] = i;
            }
            const Status status = ParallelTransform(
                executor, input, static_cast<Size>(64), output,
                static_cast<Size>(32),
                [](const int& v) noexcept { return v; });
            CHECK(status == Status::InvalidArgument);
        });
        CHECK(HasWarningFor(text, "FTL-MT-08"));
    }
    {
        const std::string text = CaptureStderr([&] {
            const Status status = ParallelFor(
                executor, 128, [](Size) noexcept {});
            ParallelOptions over;
            over.threadCount = ThisThread::hardware_concurrency() + 1u;
            const Status overStatus = ParallelFor(
                executor, 128, [](Size) noexcept {}, over);
            CHECK(status == Status::Ok);
            CHECK(overStatus == Status::Ok || overStatus == Status::Backpressure);
        });
        CHECK(HasWarningFor(text, "FTL-MT-03"));
    }
    {
        const std::string text = CaptureStderr([&] {
            Executor stopped(2, 16);
            const Status status = ParallelFor(
                stopped, 128, [](Size) noexcept {});
            CHECK(status == Status::Stopped);
        });
        CHECK(HasWarningFor(text, "FTL-MT-09"));
    }
    {
        const std::string text = CaptureStderr([&] {
            TaskGroup<Executor> group(executor);
            std::atomic<int> nestedStatus{-1};
            CHECK(group.Run([&group, &nestedStatus]() noexcept {
                      nestedStatus.store(static_cast<int>(group.Wait()),
                                         std::memory_order_release);
                  }) == Status::Ok);
            CHECK(group.Wait() == Status::Ok);
            CHECK(nestedStatus.load(std::memory_order_acquire) ==
                  static_cast<int>(Status::NestedWait));
        });
        CHECK(HasWarningFor(text, "FTL-MT-10"));
    }
    {
        const std::string text = CaptureStderr([&] {
            int value = 0;
            const Status status = ParallelFor(
                executor, &value, std::numeric_limits<Size>::max(),
                [&value](Size) noexcept { ++value; });
            CHECK(status == Status::InvalidArgument);
        });
        CHECK(HasWarningFor(text, "FTL-MT-05"));
    }
    {
        const std::string text = CaptureStderr([&] {
            Executor automatic;
            CHECK(automatic.Start(0));
            CHECK(automatic.Stop(true));
        });
        CHECK(HasWarningFor(text, "FTL-MT-02"));
    }
#else
    (void)HasWarningFor;
#endif
}

} // namespace

int main() {
    RunTest("parallel for modes", TestParallelForModes);
    RunTest("parallel for edges + nested", TestParallelForEdgeAndNested);
    RunTest("parallel reduce", TestParallelReduce);
    RunTest("parallel transform/map", TestParallelTransform);
    RunTest("task group / scope", TestTaskGroup);
    RunTest("pipeline", TestPipeline);
    RunTest("thread local", TestThreadLocal);
    RunTest("dropped guarded tasks", TestDroppedTasksComplete);
    RunTest("pipeline reentrant", TestPipelineReentrant);
    RunTest("task group own destructor", TestTaskGroupOwnDestructor);
    RunTest("chunk alignment", TestChunkAlignment);
    RunTest("allocation balance", TestAllocationBalance);
    RunTest("custom executor concept", TestCustomExecutor);
    RunTest("pipeline concurrent drain", TestPipelineConcurrentDrain);
    RunTest("safety diagnostics", TestDiagnostics);
    std::printf("ftl parallel tests passed\n");
    std::fflush(stdout);
    return 0;
}
