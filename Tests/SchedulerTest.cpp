#include "scheduler.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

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
        if (!watchdog.Cv.wait_for(lock, std::chrono::seconds(60),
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

template <typename Predicate>
void WaitUntil(Predicate predicate) {
    while (!predicate()) {
        ftl::mt::ThisThread::yield();
    }
}

// Spin gate keeps blocking tasks deterministic without sleeps.
// Спин-ворота детерминированно удерживают задачи без sleep.
struct SpinGate {
    std::atomic<bool> Go{false};

    void Wait() const noexcept {
        while (!Go.load(std::memory_order_acquire)) {
            ftl::mt::ThisThread::yield();
        }
    }
    void Release() noexcept {
        Go.store(true, std::memory_order_release);
    }
};

struct GateContext {
    SpinGate* Gate;
    std::atomic<int>* Started;
};

void BlockOnGate(void* raw) {
    GateContext* context = static_cast<GateContext*>(raw);
    context->Started->fetch_add(1, std::memory_order_release);
    context->Gate->Wait();
}

struct CounterContext {
    std::atomic<int>* Counter;
    int Increment;
};

void AddToCounter(void* raw) {
    CounterContext* context = static_cast<CounterContext*>(raw);
    context->Counter->fetch_add(context->Increment, std::memory_order_relaxed);
}

// Move-only lifetime token tracks exactly-once closure destruction.
// Move-only токен отслеживает ровно однократное уничтожение замыкания.
struct LifetimeToken {
    std::atomic<int>* Destroyed;

    explicit LifetimeToken(std::atomic<int>& destroyed) noexcept
        : Destroyed(&destroyed) {}
    LifetimeToken(LifetimeToken&& other) noexcept
        : Destroyed(other.Destroyed) {
        other.Destroyed = nullptr;
    }
    LifetimeToken& operator=(LifetimeToken&& other) noexcept {
        if (this != &other) {
            if (Destroyed != nullptr) {
                Destroyed->fetch_add(1, std::memory_order_relaxed);
            }
            Destroyed = other.Destroyed;
            other.Destroyed = nullptr;
        }
        return *this;
    }
    LifetimeToken(const LifetimeToken&) = delete;
    LifetimeToken& operator=(const LifetimeToken&) = delete;
    ~LifetimeToken() {
        if (Destroyed != nullptr) {
            Destroyed->fetch_add(1, std::memory_order_relaxed);
        }
    }
};

bool AllExactlyOnce(const std::vector<unsigned>& hits) {
    for (unsigned value : hits) {
        if (value != 1u) {
            return false;
        }
    }
    return true;
}

void ResetHits(std::vector<unsigned>& hits) {
    std::fill(hits.begin(), hits.end(), 0u);
}

// Raw task path, idempotent Start/Stop, Shutdown alias and restart.
// Сырые задачи, идемпотентные Start/Stop, алиас Shutdown и перезапуск.
void TestRawTasksAndLifecycle() {
    ftl::sf::Scheduler scheduler(2, 256);
    CHECK(!scheduler.IsRunning());
    CHECK(scheduler.WorkerCount() == 2);
    CHECK(scheduler.QueueCapacity() == 256);

    std::atomic<int> counter{0};
    CounterContext context{&counter, 1};
    const ftl::sf::Scheduler::Task task{&AddToCounter, &context};
    CHECK(!scheduler.Submit(task));
    CHECK(scheduler.GetStats().Rejected == 1);

    CHECK(scheduler.Start());
    CHECK(scheduler.Start());
    CHECK(scheduler.IsRunning());

    const int taskCount = 200;
    for (int i = 0; i < taskCount; ++i) {
        CHECK(scheduler.Submit(task));
    }
    CHECK(scheduler.WaitIdle());
    CHECK(counter.load(std::memory_order_relaxed) == taskCount);

    const ftl::sf::Scheduler::Stats stats = scheduler.GetStats();
    CHECK(stats.Submitted == 200);
    CHECK(stats.Executed == 200);
    CHECK(stats.Active == 0);
    CHECK(stats.QueueDepth == 0);
    CHECK(stats.QueueCapacity == 256);
    CHECK(stats.Workers == 2);

    CHECK(scheduler.Stop(true));
    CHECK(!scheduler.IsRunning());
    CHECK(scheduler.Stop(false));
    CHECK(!scheduler.Submit(task));

    CHECK(scheduler.Start());
    CHECK(scheduler.IsRunning());
    CHECK(scheduler.Shutdown(true));
    CHECK(!scheduler.IsRunning());
    CHECK(scheduler.Shutdown());
}

void TestDefaultConfiguration() {
    ftl::sf::Scheduler scheduler;
    CHECK(!scheduler.IsRunning());
    CHECK(scheduler.WorkerCount() >= 1);
    CHECK(scheduler.WorkerCount() <= ftl::sf::Scheduler::kMaxWorkers);
    CHECK(scheduler.QueueCapacity() >= 1024);
    CHECK(scheduler.QueueCapacity() <= ftl::sf::Scheduler::kMaxDefaultQueueCapacity);
    CHECK(scheduler.Start());
    std::atomic<int> executed{0};
    CounterContext context{&executed, 3};
    CHECK(scheduler.Submit(ftl::sf::Scheduler::Task{&AddToCounter, &context}));
    CHECK(scheduler.WaitIdle());
    CHECK(executed.load(std::memory_order_relaxed) == 3);
    CHECK(scheduler.Stop());
}

// Closures must execute and destruct exactly once on drain.
// Замыкания выполняются и уничтожаются ровно один раз при drain.
void TestClosureDrain() {
    std::atomic<int> executed{0};
    std::atomic<int> destroyed{0};
    {
        ftl::sf::Scheduler scheduler(2, 64);
        CHECK(scheduler.Start());
        const int count = 64;
        for (int i = 0; i < count; ++i) {
            CHECK(scheduler.Submit(
                [token = LifetimeToken(destroyed), &executed]() {
                    (void)token;
                    executed.fetch_add(1, std::memory_order_relaxed);
                }));
        }
        CHECK(scheduler.WaitIdle());
        CHECK(executed.load(std::memory_order_relaxed) == count);
        CHECK(destroyed.load(std::memory_order_relaxed) == count);
        CHECK(scheduler.Stop(true));
    }
    CHECK(destroyed.load(std::memory_order_relaxed) == 64);
}

// Bounded queue rejects when both workers are blocked and queue is full.
// Ограниченная очередь отклоняет задачи при занятых потоках и полной очереди.
void TestBackpressure() {
    ftl::sf::Scheduler scheduler(2, 4);
    CHECK(scheduler.Start());
    SpinGate gate;
    std::atomic<int> started{0};
    GateContext gateContext{&gate, &started};
    const ftl::sf::Scheduler::Task blocker{&BlockOnGate, &gateContext};
    CHECK(scheduler.Submit(blocker));
    CHECK(scheduler.Submit(blocker));
    WaitUntil([&started] {
        return started.load(std::memory_order_acquire) == 2;
    });

    std::atomic<int> executed{0};
    std::atomic<int> destroyed{0};
    int accepted = 0;
    int rejected = 0;
    for (int i = 0; i < 20; ++i) {
        const bool ok = scheduler.Submit(
            [token = LifetimeToken(destroyed), &executed]() {
                (void)token;
                executed.fetch_add(1, std::memory_order_relaxed);
            });
        if (ok) {
            ++accepted;
        } else {
            ++rejected;
        }
    }
    CHECK(accepted == 4);
    CHECK(rejected == 16);
    CHECK(destroyed.load(std::memory_order_relaxed) == rejected);

    const ftl::sf::Scheduler::Stats blockedStats = scheduler.GetStats();
    CHECK(blockedStats.QueueDepth == 4);
    CHECK(blockedStats.Active == 2);
    CHECK(blockedStats.Rejected >= 16);

    gate.Release();
    CHECK(scheduler.WaitIdle());
    CHECK(executed.load(std::memory_order_relaxed) == accepted);
    CHECK(destroyed.load(std::memory_order_relaxed) == 20);
    const ftl::sf::Scheduler::Stats drainedStats = scheduler.GetStats();
    CHECK(drainedStats.QueueDepth == 0);
    CHECK(drainedStats.Active == 0);
    CHECK(scheduler.Stop(true));
}

void TestCapacityOne() {
    ftl::sf::Scheduler scheduler(1, 1);
    CHECK(scheduler.WorkerCount() == 1);
    CHECK(scheduler.QueueCapacity() == 1);
    CHECK(scheduler.Start());
    SpinGate gate;
    std::atomic<int> started{0};
    GateContext gateContext{&gate, &started};
    CHECK(scheduler.Submit(ftl::sf::Scheduler::Task{&BlockOnGate, &gateContext}));
    WaitUntil([&started] {
        return started.load(std::memory_order_acquire) == 1;
    });

    std::atomic<int> executed{0};
    CounterContext counterContext{&executed, 1};
    const ftl::sf::Scheduler::Task task{&AddToCounter, &counterContext};
    CHECK(scheduler.Submit(task));
    CHECK(!scheduler.Submit(task));
    const ftl::sf::Scheduler::Stats fullStats = scheduler.GetStats();
    CHECK(fullStats.QueueDepth == 1);
    CHECK(fullStats.Active == 1);
    CHECK(fullStats.Rejected == 1);

    gate.Release();
    CHECK(scheduler.WaitIdle());
    CHECK(executed.load(std::memory_order_relaxed) == 1);
    CHECK(scheduler.Stop(true));
}

// Stop(true) drains queued work; Stop(false) drops queued closures and frees them.
// Stop(true) выполняет очередь; Stop(false) отбрасывает замыкания с освобождением.
void TestStopDrainAndDrop() {
    std::atomic<int> drainExecuted{0};
    std::atomic<int> drainDestroyed{0};
    {
        ftl::sf::Scheduler scheduler(1, 8);
        CHECK(scheduler.Start());
        SpinGate gate;
        std::atomic<int> started{0};
        GateContext gateContext{&gate, &started};
        CHECK(scheduler.Submit(ftl::sf::Scheduler::Task{&BlockOnGate, &gateContext}));
        WaitUntil([&started] {
            return started.load(std::memory_order_acquire) == 1;
        });
        const int queued = 5;
        for (int i = 0; i < queued; ++i) {
            CHECK(scheduler.Submit(
                [token = LifetimeToken(drainDestroyed), &drainExecuted]() {
                    (void)token;
                    drainExecuted.fetch_add(1, std::memory_order_relaxed);
                }));
        }
        CHECK(scheduler.GetStats().QueueDepth == 5);
        std::thread releaser([&gate] {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            gate.Release();
        });
        CHECK(scheduler.Stop(true));
        releaser.join();
        CHECK(drainExecuted.load(std::memory_order_relaxed) == queued);
        CHECK(drainDestroyed.load(std::memory_order_relaxed) == queued);
        CHECK(!scheduler.IsRunning());
    }
    CHECK(drainDestroyed.load(std::memory_order_relaxed) == 5);

    std::atomic<int> dropExecuted{0};
    std::atomic<int> dropDestroyed{0};
    {
        ftl::sf::Scheduler scheduler(1, 8);
        CHECK(scheduler.Start());
        SpinGate gate;
        std::atomic<int> started{0};
        GateContext gateContext{&gate, &started};
        CHECK(scheduler.Submit(ftl::sf::Scheduler::Task{&BlockOnGate, &gateContext}));
        WaitUntil([&started] {
            return started.load(std::memory_order_acquire) == 1;
        });
        const int queued = 5;
        for (int i = 0; i < queued; ++i) {
            CHECK(scheduler.Submit(
                [token = LifetimeToken(dropDestroyed), &dropExecuted]() {
                    (void)token;
                    dropExecuted.fetch_add(1, std::memory_order_relaxed);
                }));
        }
        CHECK(scheduler.GetStats().QueueDepth == 5);

        std::thread releaser([&] {
            while (dropDestroyed.load(std::memory_order_acquire) < queued) {
                ftl::mt::ThisThread::yield();
            }
            gate.Release();
        });
        CHECK(scheduler.Stop(false));
        releaser.join();
        CHECK(dropExecuted.load(std::memory_order_relaxed) == 0);
        CHECK(dropDestroyed.load(std::memory_order_relaxed) == queued);
        const ftl::sf::Scheduler::Stats stats = scheduler.GetStats();
        CHECK(stats.QueueDepth == 0);
        CHECK(stats.Active == 0);
        CHECK(stats.Dropped == 5);
        CHECK(!scheduler.IsRunning());
        CHECK(!scheduler.Submit(ftl::sf::Scheduler::Task{&BlockOnGate, &gateContext}));
    }
    CHECK(dropDestroyed.load(std::memory_order_relaxed) == 5);
}

// ParallelFor index/range callbacks, chunking, fallbacks and nested worker call.
// ParallelFor: index/range колбэки, чанки, fallback и вложенный вызов из потока.
void TestParallelFor() {
    const ftl::sf::usize count = 50000;
    std::vector<unsigned> hits(count, 0u);
    ftl::sf::Scheduler scheduler(4, 2048);
    CHECK(scheduler.Start());

    bool ok = scheduler.ParallelFor(count, static_cast<ftl::sf::usize>(137),
                                    [&hits](ftl::sf::usize index) {
                                        hits[index] = hits[index] + 1u;
                                    });
    CHECK(ok);
    CHECK(AllExactlyOnce(hits));

    ResetHits(hits);
    ok = scheduler.ParallelFor(count, static_cast<ftl::sf::usize>(513),
                               [&hits](ftl::sf::usize begin, ftl::sf::usize end) {
                                   for (ftl::sf::usize i = begin; i < end; ++i) {
                                       hits[i] = hits[i] + 1u;
                                   }
                               });
    CHECK(ok);
    CHECK(AllExactlyOnce(hits));

    ResetHits(hits);
    ok = scheduler.ParallelFor(count, [&hits](ftl::sf::usize index) {
        hits[index] = hits[index] + 1u;
    });
    CHECK(ok);
    CHECK(AllExactlyOnce(hits));

    ResetHits(hits);
    ok = scheduler.ParallelFor(static_cast<ftl::sf::usize>(5000),
                               static_cast<ftl::sf::usize>(1),
                               [&hits](ftl::sf::usize index) {
                                   hits[index] = hits[index] + 1u;
                               });
    CHECK(ok);
    for (ftl::sf::usize i = 0; i < 5000; ++i) {
        CHECK(hits[i] == 1u);
    }

    ResetHits(hits);
    ok = scheduler.ParallelFor(static_cast<ftl::sf::usize>(1000),
                               static_cast<ftl::sf::usize>(100000),
                               [&hits](ftl::sf::usize index) {
                                   hits[index] = hits[index] + 1u;
                               });
    CHECK(ok);
    for (ftl::sf::usize i = 0; i < 1000; ++i) {
        CHECK(hits[i] == 1u);
    }

    std::atomic<int> emptyCalls{0};
    CHECK(scheduler.ParallelFor(static_cast<ftl::sf::usize>(0),
                                static_cast<ftl::sf::usize>(4),
                                [&emptyCalls](ftl::sf::usize) {
                                    emptyCalls.fetch_add(1, std::memory_order_relaxed);
                                }));
    CHECK(emptyCalls.load(std::memory_order_relaxed) == 0);

    std::vector<unsigned> smallHits(4, 0u);
    CHECK(!scheduler.ParallelFor(static_cast<ftl::sf::usize>(4),
                                 static_cast<ftl::sf::usize>(2),
                                 [&smallHits](ftl::sf::usize index) {
                                     smallHits[index] = smallHits[index] + 1u;
                                 }));
    for (unsigned value : smallHits) {
        CHECK(value == 1u);
    }

    CHECK(scheduler.Stop(true));

    ResetHits(hits);
    CHECK(!scheduler.ParallelFor(count, static_cast<ftl::sf::usize>(1000),
                                 [&hits](ftl::sf::usize index) {
                                     hits[index] = hits[index] + 1u;
                                 }));
    CHECK(AllExactlyOnce(hits));

    std::vector<unsigned> stoppedSmall(5, 0u);
    CHECK(!scheduler.ParallelFor(static_cast<ftl::sf::usize>(5),
                                 [&stoppedSmall](ftl::sf::usize index) {
                                     stoppedSmall[index] = stoppedSmall[index] + 1u;
                                 }));
    for (unsigned value : stoppedSmall) {
        CHECK(value == 1u);
    }
    std::atomic<int> rangeChunks{0};
    CHECK(!scheduler.ParallelFor(static_cast<ftl::sf::usize>(25),
                                 static_cast<ftl::sf::usize>(10),
                                 [&rangeChunks](ftl::sf::usize begin, ftl::sf::usize end) {
                                     (void)begin;
                                     (void)end;
                                     rangeChunks.fetch_add(1, std::memory_order_relaxed);
                                 }));
    CHECK(rangeChunks.load(std::memory_order_relaxed) == 3);

    CHECK(scheduler.Start());
    std::atomic<int> nestedDone{0};
    std::atomic<int> nestedResult{-1};
    std::atomic<int> nestedSum{0};
    CHECK(scheduler.Submit([&scheduler, &nestedDone, &nestedResult,
                            &nestedSum]() {
        const bool parallel = scheduler.ParallelFor(
            static_cast<ftl::sf::usize>(1000), static_cast<ftl::sf::usize>(16),
            [&nestedSum](ftl::sf::usize index) {
                nestedSum.fetch_add(static_cast<int>(index),
                                    std::memory_order_relaxed);
            });
        nestedResult.store(parallel ? 1 : 0, std::memory_order_release);
        nestedDone.store(1, std::memory_order_release);
    }));
    CHECK(scheduler.WaitIdle());
    CHECK(nestedDone.load(std::memory_order_acquire) == 1);
    CHECK(nestedResult.load(std::memory_order_acquire) == 0);
    CHECK(nestedSum.load(std::memory_order_relaxed) == 499500);
    CHECK(scheduler.Stop(true));
}

// Several producers submit thousands of closures with backpressure retries.
// Несколько производителей шлют тысячи замыканий с повторами при backpressure.
void TestConcurrentProducers() {
    ftl::sf::Scheduler scheduler(4, 128);
    CHECK(scheduler.Start());
    const int producerCount = 4;
    const int tasksPerProducer = 750;
    std::atomic<int> executed{0};
    std::atomic<int> destroyed{0};
    std::atomic<int> attempts{0};
    std::atomic<int> acceptedTotal{0};
    std::atomic<int> ready{0};
    std::atomic<bool> go{false};

    std::vector<std::thread> producers;
    producers.reserve(static_cast<std::size_t>(producerCount));
    for (int producer = 0; producer < producerCount; ++producer) {
        producers.emplace_back([&] {
            ready.fetch_add(1, std::memory_order_release);
            while (!go.load(std::memory_order_acquire)) {
                ftl::mt::ThisThread::yield();
            }
            int localAccepted = 0;
            for (int i = 0; i < tasksPerProducer; ++i) {
                for (;;) {
                    attempts.fetch_add(1, std::memory_order_relaxed);
                    const bool ok = scheduler.Submit(
                        [token = LifetimeToken(destroyed), &executed]() {
                            (void)token;
                            executed.fetch_add(1, std::memory_order_relaxed);
                        });
                    if (ok) {
                        ++localAccepted;
                        break;
                    }
                    ftl::mt::ThisThread::yield();
                }
            }
            acceptedTotal.fetch_add(localAccepted, std::memory_order_release);
        });
    }
    WaitUntil([&ready] {
        return ready.load(std::memory_order_acquire) == 4;
    });
    go.store(true, std::memory_order_release);
    for (std::thread& producer : producers) {
        producer.join();
    }

    const int expected = producerCount * tasksPerProducer;
    CHECK(acceptedTotal.load(std::memory_order_acquire) == expected);
    CHECK(scheduler.WaitIdle());
    CHECK(executed.load(std::memory_order_relaxed) == expected);
    CHECK(destroyed.load(std::memory_order_relaxed) ==
          attempts.load(std::memory_order_relaxed));
    const ftl::sf::Scheduler::Stats stats = scheduler.GetStats();
    CHECK(stats.Submitted == static_cast<ftl::sf::u64>(expected));
    CHECK(stats.QueueDepth == 0);
    CHECK(stats.Active == 0);
    CHECK(scheduler.Stop(true));
}

// Oversubscribed pool and destructor draining with pending closures.
// Переподписанный пул и деструктор, завершающий очередь с замыканиями.
void TestManyWorkersAndDestructor() {
    std::atomic<int> executed{0};
    std::atomic<int> destroyed{0};
    std::atomic<int> attempts{0};
    {
        ftl::sf::Scheduler scheduler(32, 128);
        CHECK(scheduler.WorkerCount() == 32);
        CHECK(scheduler.Start());
        for (int i = 0; i < 600; ++i) {
            attempts.fetch_add(1, std::memory_order_relaxed);
            const bool ok = scheduler.Submit(
                [token = LifetimeToken(destroyed), &executed]() {
                    (void)token;
                    executed.fetch_add(1, std::memory_order_relaxed);
                    ftl::mt::ThisThread::yield();
                });
            (void)ok;
        }
    }
    CHECK(executed.load(std::memory_order_relaxed) > 0);
    CHECK(destroyed.load(std::memory_order_relaxed) ==
          attempts.load(std::memory_order_relaxed));

    std::atomic<int> smallExecuted{0};
    CounterContext counterContext{&smallExecuted, 1};
    {
        ftl::sf::Scheduler small(1, 1);
        CHECK(small.WorkerCount() == 1);
        CHECK(small.QueueCapacity() == 1);
        CHECK(small.Start());
        const ftl::sf::Scheduler::Task task{&AddToCounter, &counterContext};
        for (int i = 0; i < 20; ++i) {
            for (;;) {
                if (small.Submit(task)) {
                    break;
                }
                ftl::mt::ThisThread::yield();
            }
        }
    }
    CHECK(smallExecuted.load(std::memory_order_relaxed) == 20);
}

// WaitIdle timeout, worker self-wait refusal and worker self-stop refusal.
// Таймаут WaitIdle, отказ self-wait и self-stop из рабочего потока.
void TestWaitIdleAndTimeout() {
    ftl::sf::Scheduler scheduler(1, 16);
    CHECK(scheduler.Start());
    SpinGate gate;
    std::atomic<int> started{0};
    GateContext gateContext{&gate, &started};
    CHECK(scheduler.Submit(ftl::sf::Scheduler::Task{&BlockOnGate, &gateContext}));
    WaitUntil([&started] {
        return started.load(std::memory_order_acquire) == 1;
    });
    CHECK(!scheduler.WaitIdleFor(static_cast<ftl::sf::u64>(500000)));
    CHECK(!scheduler.WaitIdleFor(0));
    CHECK(scheduler.GetStats().Active == 1);

    std::thread releaser([&gate] {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        gate.Release();
    });
    CHECK(scheduler.WaitIdle());
    releaser.join();
    CHECK(scheduler.WaitIdle());
    CHECK(scheduler.WaitIdleFor(0));
    CHECK(scheduler.WaitIdleFor(static_cast<ftl::sf::u64>(1000000)));

    std::atomic<int> idleResult{-1};
    std::atomic<int> idleForResult{-1};
    std::atomic<int> stopResult{-1};
    CHECK(scheduler.Submit([&scheduler, &idleResult, &idleForResult,
                            &stopResult]() {
        idleResult.store(scheduler.WaitIdle() ? 1 : 0, std::memory_order_release);
        idleForResult.store(scheduler.WaitIdleFor(static_cast<ftl::sf::u64>(1000000)) ? 1 : 0,
                            std::memory_order_release);
        stopResult.store(scheduler.Stop(false) ? 1 : 0, std::memory_order_release);
    }));
    CHECK(scheduler.WaitIdle());
    CHECK(idleResult.load(std::memory_order_acquire) == 0);
    CHECK(idleForResult.load(std::memory_order_acquire) == 0);
    CHECK(stopResult.load(std::memory_order_acquire) == 0);
    CHECK(scheduler.IsRunning());
    CHECK(scheduler.Stop(true));
}

// Worker task self-submission and shutdown racing with a producer.
// Самодобавление задачи из потока и остановка параллельно с производителем.
void TestSelfSubmitAndStopRace() {
    {
        ftl::sf::Scheduler scheduler(1, 8);
        CHECK(scheduler.Start());
        std::atomic<int> stage{0};
        CHECK(scheduler.Submit([&scheduler, &stage]() {
            stage.store(1, std::memory_order_release);
            CHECK(scheduler.Submit([&stage]() {
                stage.store(2, std::memory_order_release);
            }));
        }));
        CHECK(scheduler.WaitIdle());
        CHECK(stage.load(std::memory_order_acquire) == 2);
        CHECK(scheduler.Stop(true));
    }

    {
        ftl::sf::Scheduler scheduler(2, 16);
        CHECK(scheduler.Start());
        std::atomic<int> executed{0};
        std::atomic<int> accepted{0};
        std::atomic<bool> ready{false};
        std::atomic<bool> stopProducer{false};
        CounterContext executedContext{&executed, 1};
        std::thread producer([&] {
            ready.store(true, std::memory_order_release);
            while (!stopProducer.load(std::memory_order_acquire)) {
                if (scheduler.Submit(ftl::sf::Scheduler::Task{&AddToCounter, &executedContext})) {
                    accepted.fetch_add(1, std::memory_order_relaxed);
                } else {
                    ftl::mt::ThisThread::yield();
                }
            }
        });
        WaitUntil([&ready] {
            return ready.load(std::memory_order_acquire);
        });
        for (int i = 0; i < 50; ++i) {
            ftl::mt::ThisThread::yield();
        }
        CHECK(scheduler.Stop(true));
        stopProducer.store(true, std::memory_order_release);
        producer.join();
        CHECK(!scheduler.IsRunning());
        CHECK(executed.load(std::memory_order_relaxed) ==
              accepted.load(std::memory_order_relaxed));
        CHECK(accepted.load(std::memory_order_relaxed) > 0);
        const ftl::sf::Scheduler::Stats stats = scheduler.GetStats();
        CHECK(stats.QueueDepth == 0);
        CHECK(stats.Active == 0);
    }
}

} // namespace

int main() {
    RunTest("raw tasks + lifecycle", TestRawTasksAndLifecycle);
    RunTest("default config", TestDefaultConfiguration);
    RunTest("closure destroy on drain", TestClosureDrain);
    RunTest("bounded backpressure", TestBackpressure);
    RunTest("queue capacity one", TestCapacityOne);
    RunTest("stop drain and drop", TestStopDrainAndDrop);
    RunTest("parallel for", TestParallelFor);
    RunTest("concurrent producers", TestConcurrentProducers);
    RunTest("many workers + destructor", TestManyWorkersAndDestructor);
    RunTest("wait idle + self refusal", TestWaitIdleAndTimeout);
    RunTest("self submit + stop race", TestSelfSubmitAndStopRace);
    std::printf("sf scheduler tests passed\n");
    std::fflush(stdout);
    return 0;
}
