#include "core/concurrency.hpp"
#include "algorithms.hpp"
#include "core/string.hpp"
#include "core/vector.hpp"
#include "limits.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

namespace {


std::atomic<unsigned long> gChecks{0};

[[noreturn]] void FailCheck(const char* expression, const char* file, int line) {
    std::fprintf(stderr, "CHECK failed: %s (%s:%d)\n", expression, file, line);
    std::fflush(stderr);
    std::_Exit(1);
}

#define CHECK(expression) \
    do { \
        gChecks.fetch_add(1, std::memory_order_relaxed); \
        if (!(expression)) { \
            FailCheck(#expression, __FILE__, __LINE__); \
        } \
    } while (false)

struct LinearRandom {
    uint64_t state;

    explicit LinearRandom(uint64_t seed) noexcept : state(seed == 0u ? 1u : seed) {}

    uint32_t next() noexcept {
        state = state * 6364136223846793005ull + 1442695040888963407ull;
        return static_cast<uint32_t>(state >> 32u);
    }
};

void TestCounterAndFlag() {
    ftl::mt::Counter<uint64_t> counter(3u);
    CHECK(counter.get() == 3u);
    CHECK(counter.inc() == 4u);
    CHECK(counter.add(6u) == 10u);
    CHECK(counter.dec() == 9u);
    CHECK(counter.dec(4u) == 5u);
    CHECK(counter.sub(2u) == 3u);
    CHECK(!counter.try_set(4u, 9u));
    CHECK(counter.get() == 3u);
    CHECK(counter.try_set(3u, 9u));
    CHECK(counter.get() == 9u);
    CHECK(counter.exchange(2u) == 9u);
    CHECK(counter.get() == 2u);
    CHECK(counter.set(7u) == 7u);
    CHECK(counter.reset() == 0u);

    {
        std::atomic<int> winners{0};
        std::vector<std::thread> threads;
        for (int i = 0; i < 8; ++i) {
            threads.emplace_back([&counter, &winners]() {
                if (counter.try_set(0u, 1u)) {
                    winners.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }
        for (std::thread& thread : threads) {
            thread.join();
        }
        CHECK(winners.load() == 1);
        CHECK(counter.get() == 1u);
    }
    {
        constexpr int kThreads = 6;
        constexpr int kIters = 10000;
        counter.reset();
        std::vector<std::thread> threads;
        for (int t = 0; t < kThreads; ++t) {
            threads.emplace_back([&counter]() {
                for (int i = 0; i < kIters; ++i) {
                    (void)counter.inc();
                }
            });
        }
        for (std::thread& thread : threads) {
            thread.join();
        }
        CHECK(counter.get() ==
              static_cast<uint64_t>(kThreads) * static_cast<uint64_t>(kIters));
    }

    ftl::mt::Flag flag;
    CHECK(!flag.get());
    CHECK(!flag.test());
    CHECK(flag.set());
    CHECK(flag.get());
    CHECK(flag.test());
    CHECK(flag.set(true));
    CHECK(flag.clear() == false);
    CHECK(!flag.get());
    CHECK(flag.toggle() == true);
    CHECK(flag.get());
    CHECK(flag.toggle() == false);
    CHECK(!flag.get());
    flag.wait(false);
    flag.set(true);
    flag.wait(true);

    ftl::mt::Flag signal;
    std::atomic<int> woken{0};
    std::vector<std::thread> waiters;
    for (int i = 0; i < 4; ++i) {
        waiters.emplace_back([&signal, &woken]() {
            signal.wait(true);
            woken.fetch_add(1, std::memory_order_relaxed);
        });
    }
    ftl::mt::ThisThread::sleep_for(1000000ull);
    signal.set(true);
    for (std::thread& thread : waiters) {
        thread.join();
    }
    CHECK(woken.load() == 4);
}

void TestChannel() {
    {
        ftl::mt::Channel<int> channel;
        CHECK(channel.set.capacity(4u).capacity.value == 4u);
        CHECK(channel.capacity() == 4u);
        CHECK(channel.empty());
        CHECK(channel.open());
        CHECK(channel.try_send(1));
        CHECK(channel.try_send(2));
        CHECK(channel.size() == 2u);
        int value = 0;
        CHECK(channel.try_recv(value) && value == 1);
        CHECK(channel.recv(value) && value == 2);
        CHECK(!channel.try_recv(value));
        CHECK(channel.send(10));
        CHECK(channel.send(20));
        CHECK(channel.send(30));
        CHECK(channel.send(40));
        CHECK(channel.full());
        CHECK(!channel.try_send(50));
        CHECK(channel.receive(value) && value == 10);
        CHECK(channel.close());
        CHECK(channel.closed());
        CHECK(channel.close());
        CHECK(channel.recv(value) && value == 20);
        CHECK(channel.recv(value) && value == 30);
        CHECK(channel.recv(value) && value == 40);
        CHECK(!channel.recv(value));
        CHECK(!channel.send(1));
    }
    {
        ftl::mt::Channel<int> channel(8);
        constexpr int kProducers = 3;
        constexpr int kConsumers = 3;
        constexpr int kPerProducer = 3000;
        std::atomic<long long> total{0};
        std::atomic<int> consumed{0};
        std::vector<std::thread> producers;
        std::vector<std::thread> consumers;
        for (int p = 0; p < kProducers; ++p) {
            producers.emplace_back([&channel, p]() {
                for (int i = 0; i < kPerProducer; ++i) {
                    CHECK(channel.send(p * kPerProducer + i));
                }
            });
        }
        for (int c = 0; c < kConsumers; ++c) {
            consumers.emplace_back([&channel, &total, &consumed]() {
                int value = 0;
                while (channel.receive(value)) {
                    total.fetch_add(value, std::memory_order_relaxed);
                    consumed.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }
        for (std::thread& thread : producers) {
            thread.join();
        }
        CHECK(channel.close());
        for (std::thread& thread : consumers) {
            thread.join();
        }
        const long long count = kProducers * kPerProducer;
        CHECK(consumed.load() == static_cast<int>(count));
        CHECK(total.load() == count * (count - 1) / 2);
    }
    {
        ftl::mt::Channel<int> channel(1);
        std::atomic<bool> receiverResult{true};
        std::thread receiver([&channel, &receiverResult]() {
            int value = 0;
            receiverResult.store(channel.recv(value),
                                 std::memory_order_release);
        });
        ftl::mt::ThisThread::sleep_for(1000000ull);
        CHECK(channel.close());
        receiver.join();
        CHECK(!receiverResult.load(std::memory_order_acquire));
    }
}

void TestLockedVectorAndSortBasic() {
    ftl::mt::vector<int> values;
    CHECK(values.empty());
    CHECK(values.push_back(3));
    CHECK(values.push_back(1));
    CHECK(values.emplace_back(2));
    CHECK(values.size() == 3u);
    CHECK(values.capacity() >= 3u);
    int returned = 0;
    returned = values.edit([](auto& raw) noexcept {
        raw.push_back(4);
        return static_cast<int>(raw.size());
    });
    CHECK(returned == 4);
    const int viewed = values.view([](const auto& raw) noexcept {
        int sum = 0;
        for (size_t i = 0; i < raw.size(); ++i) {
            sum += raw[i];
        }
        return sum;
    });
    CHECK(viewed == 10);
    ftl::sort::basic(values);
    const bool sorted = values.view([](const auto& raw) noexcept {
        for (size_t i = 1; i < raw.size(); ++i) {
            if (raw[i - 1] > raw[i]) {
                return false;
            }
        }
        return true;
    });
    CHECK(sorted);
    CHECK(values.pop_back());
    CHECK(values.size() == 3u);
    values.clear();
    CHECK(values.empty());

    ftl::mt::vector<int> shared;
    CHECK(shared.reserve(64));
    for (int i = 0; i < 64; ++i) {
        CHECK(shared.push_back(0));
    }
    constexpr int kThreads = 4;
    constexpr int kIters = 2000;
    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&shared]() {
            for (int iter = 0; iter < kIters; ++iter) {
                shared.edit([](auto& raw) noexcept {
                    for (size_t i = 0; i < raw.size(); ++i) {
                        raw[i] = raw[i] + 1;
                    }
                });
            }
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    const int expected = kThreads * kIters;
    shared.view([expected](const auto& raw) noexcept {
        for (size_t i = 0; i < raw.size(); ++i) {
            CHECK(raw[i] == expected);
        }
    });

    ::ftl::vector<int> rawVector;
    CHECK(rawVector.push_back(5));
    CHECK(rawVector.push_back(2));
    CHECK(rawVector.push_back(9));
    ftl::sort::basic(rawVector);
    CHECK(rawVector[0] == 2 && rawVector[1] == 5 && rawVector[2] == 9);
    int rawArray[4] = {4, 1, 3, 2};
    ftl::sort::basic(rawArray, 4u);
    CHECK(rawArray[0] == 1 && rawArray[1] == 2 &&
          rawArray[2] == 3 && rawArray[3] == 4);
    ftl::span<int> rawSpan(rawArray, 4u);
    ftl::sort::basic(rawSpan);
    CHECK(rawArray[0] == 1 && rawArray[3] == 4);
    const ::ftl::vector<int> snapshot = shared.snapshot();
    CHECK(snapshot.size() == 64u);
    for (size_t i = 0; i < snapshot.size(); ++i) {
        CHECK(snapshot[i] == expected);
    }
}

void TestPool() {
    {
        std::atomic<int> calls{0};
        std::thread::id workerId{};
        ftl::mt::pool task([&calls, &workerId]() noexcept {
            workerId = std::this_thread::get_id();
            calls.fetch_add(1, std::memory_order_relaxed);
        });
        task.start();
        CHECK(task.wait());
        CHECK(calls.load() == 1);
        CHECK(workerId != std::this_thread::get_id());
    }
    {
        std::atomic<int> count{0};
        std::atomic<int> arrived{0};
        std::thread::id ids[4];
        ftl::mt::pool task([&count, &arrived, &ids](uint32_t index) noexcept {
            ids[index] = std::this_thread::get_id();
            arrived.fetch_add(1, std::memory_order_acq_rel);
            while (arrived.load(std::memory_order_acquire) < 4) {
                std::this_thread::yield();
            }
            count.fetch_add(1, std::memory_order_relaxed);
        });
        task.start(4u);
        CHECK(task.wait());
        CHECK(count.load() == 4);
        for (int i = 0; i < 4; ++i) {
            CHECK(ids[i] != std::this_thread::get_id());
            for (int j = i + 1; j < 4; ++j) {
                CHECK(ids[i] != ids[j]);
            }
        }
    }
    {
        std::atomic<int> sum{0};
        std::atomic<int> invocations{0};
        struct Accumulator {
            std::atomic<int>* sum;
            std::atomic<int>* invocations;
            void operator()(int a, int b, uint32_t index) const noexcept {
                CHECK(index < 4u);
                sum->fetch_add(a + b, std::memory_order_relaxed);
                invocations->fetch_add(1, std::memory_order_relaxed);
            }
        };
        ftl::mt::pool(Accumulator{&sum, &invocations}, 3, 4)
            .parallel(4u)
            .sync();
        CHECK(invocations.load() == 4);
        CHECK(sum.load() == 4 * 7);
    }
    {
        std::atomic<int> directCalls{0};
        std::thread::id seen{};
        ftl::mt::pool task([&directCalls, &seen](int a, int b) noexcept {
            seen = std::this_thread::get_id();
            directCalls.fetch_add(a + b, std::memory_order_relaxed);
        }, 10, 20);
        task.sync();
        CHECK(directCalls.load() == 30);
        CHECK(seen == std::this_thread::get_id());
        task.args(5, 6);
        task.sync();
        CHECK(directCalls.load() == 41);
        task.parallel(1u).sync();
        CHECK(directCalls.load() == 52);
    }
    {
        std::atomic<int> calls{0};
        std::atomic<int> value{0};
        std::thread::id asyncThread{};
        ftl::mt::pool task([&calls, &value, &asyncThread](int add) noexcept {
            asyncThread = std::this_thread::get_id();
            value.fetch_add(add, std::memory_order_relaxed);
            calls.fetch_add(1, std::memory_order_relaxed);
        }, 7);
        task.async();
        CHECK(task.wait());
        CHECK(calls.load() == 1);
        CHECK(value.load() == 7);
        CHECK(asyncThread != std::this_thread::get_id());

        std::vector<std::thread::id> threads;
        std::atomic<int> repeated{0};
        ftl::mt::pool repeatedTask([&threads, &repeated]() noexcept {
            threads.push_back(std::this_thread::get_id());
            repeated.fetch_add(1, std::memory_order_relaxed);
        });
        for (int i = 0; i < 12; ++i) {
            repeatedTask.async();
            CHECK(repeatedTask.wait());
        }
        CHECK(repeated.load() == 12);
        CHECK(threads.size() == 12u);
        for (size_t i = 0; i < threads.size(); ++i) {
            CHECK(threads[i] != std::this_thread::get_id());
            CHECK(threads[i] == threads[0]);
        }
        repeatedTask.stop();
        repeatedTask.stop();
    }
    {
        std::atomic<int> value{0};
        {
            ftl::mt::pool task([&value]() noexcept {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
                value.store(1, std::memory_order_release);
            });
            task.start();
        }
        CHECK(value.load(std::memory_order_acquire) == 1);
    }
    {
        struct WaitControl {
            std::atomic<bool> waitResult{true};
            std::atomic<bool> ran{false};
            void* poolPointer = nullptr;
        };
        struct WaitFunctor {
            WaitControl* control;
            bool (*waitFn)(void*);
            void operator()() const noexcept {
                control->ran.store(true, std::memory_order_release);
                control->waitResult.store(
                    waitFn(control->poolPointer),
                    std::memory_order_release);
            }
        };
        WaitControl control;
        auto waitFn = [](void* pointer) noexcept {
            return static_cast<ftl::mt::pool<WaitFunctor>*>(pointer)->wait();
        };
        WaitFunctor functor{&control, waitFn};
        ftl::mt::pool task(functor);
        control.poolPointer = &task;
        task.start();
        CHECK(task.wait());
        CHECK(control.ran.load(std::memory_order_acquire));
        CHECK(!control.waitResult.load(std::memory_order_acquire));
    }
    {
        std::atomic<int> count{0};
        ftl::mt::pool task([](int a, int b) noexcept {
            (void)a;
            (void)b;
        }, 1, 2);
        task.parallel(0u).sync();
        (void)count;
    }
    {
        struct LargeFunctor {
            int data[40];
            std::atomic<int>* out;
            void operator()() const noexcept {
                int total = 0;
                for (int i = 0; i < 40; ++i) {
                    total += data[i];
                }
                out->store(total, std::memory_order_relaxed);
            }
        };
        std::atomic<int> out{0};
        LargeFunctor functor{};
        for (int i = 0; i < 40; ++i) {
            functor.data[i] = i + 1;
        }
        functor.out = &out;
        ftl::mt::pool task(functor);
        task.sync();
        CHECK(out.load() == 40 * 41 / 2);
    }
    {
        std::atomic<int> parallelCount{0};
        ftl::mt::pool task([&parallelCount]() noexcept {
            parallelCount.fetch_add(1, std::memory_order_relaxed);
        });
        task.parallel(4u).sync();
        CHECK(parallelCount.load() == 4);
        task.parallel(3u).async();
        CHECK(task.wait());
        CHECK(parallelCount.load() == 7);
        task.start(2u);
        CHECK(task.wait());
        CHECK(parallelCount.load() == 9);
        task.start();
        CHECK(task.wait());
        CHECK(parallelCount.load() == 10);
    }
}

void TestSlice() {
    {
        int emptyData[1] = {7};
        ftl::mt::slice emptySlice(emptyData, 0u);
        int calls = 0;
        emptySlice.for_each([&calls](int& value) noexcept {
            (void)value;
            ++calls;
        });
        emptySlice.run([&calls](ftl::span<int> chunk) noexcept {
            (void)chunk;
            ++calls;
        });
        emptySlice.sort();
        CHECK(calls == 0);
        CHECK(emptySlice.reduce(42, [](int acc, const int& value) noexcept {
            return acc + value;
        }) == 42);
        CHECK(emptySlice.chunks(5u).reduce(9, [](int acc, const int& value) noexcept {
            return acc + value;
        }) == 9);
    }
    {
        int single[1] = {5};
        ftl::mt::slice one(single, 1u);
        int seen = 0;
        one.for_each([&seen](int& value) noexcept {
            value += 1;
            ++seen;
        });
        CHECK(seen == 1);
        CHECK(single[0] == 6);
        int chunkCalls = 0;
        one.chunks(7u).run([&chunkCalls](ftl::span<int> chunk) noexcept {
            ++chunkCalls;
            CHECK(chunk.size() == 1u);
            CHECK(chunk[0] == 6);
        });
        CHECK(chunkCalls == 1);
        one.chunks(3u).sort();
        CHECK(single[0] == 6);
        CHECK(one.reduce(0, [](int acc, const int& value) noexcept {
            return acc + value;
        }) == 6);
    }
    {
        int data[10];
        for (int i = 0; i < 10; ++i) {
            data[i] = i;
        }
        ftl::mt::slice values(data, 10u);
        std::mutex recordMutex;
        std::vector<int> begins;
        std::vector<int> sizes;
        values.chunks(3u).run([&](ftl::span<int> chunk) noexcept {
            std::lock_guard<std::mutex> lock(recordMutex);
            begins.push_back(static_cast<int>(chunk.data() - data));
            sizes.push_back(static_cast<int>(chunk.size()));
        });
        CHECK(begins.size() == 3u);
        int sizeFour = 0;
        int sizeThree = 0;
        int beginOne = 1000;
        int beginTwo = 1000;
        int beginZero = 0;
        for (size_t i = 0; i < sizes.size(); ++i) {
            if (sizes[i] == 4) {
                ++sizeFour;
                beginZero = begins[i];
            } else if (sizes[i] == 3) {
                ++sizeThree;
                if (begins[i] < beginOne) {
                    beginTwo = beginOne;
                    beginOne = begins[i];
                } else if (begins[i] < beginTwo) {
                    beginTwo = begins[i];
                }
            }
        }
        CHECK(sizeFour == 1);
        CHECK(sizeThree == 2);
        CHECK(beginZero == 0 && beginOne == 4 && beginTwo == 7);

        std::vector<int> pointerChunks;
        values.chunks(0u).run([&](int* begin, int* end) noexcept {
            std::lock_guard<std::mutex> lock(recordMutex);
            pointerChunks.push_back(static_cast<int>(end - begin));
        });
        CHECK(pointerChunks.size() >= 1u);
        int pointerTotal = 0;
        for (int size : pointerChunks) {
            pointerTotal += size;
        }
        CHECK(pointerTotal == 10);

        std::atomic<int> callbacks{0};
        values.chunks(20u).run([&](int* begin, int* end) noexcept {
            CHECK(end - begin == 1);
            callbacks.fetch_add(1, std::memory_order_relaxed);
        });
        CHECK(callbacks.load() == 10);

        values.chunks(4u).for_each([](int& value) noexcept {
            value = value * 2 + 1;
        });
        for (int i = 0; i < 10; ++i) {
            CHECK(data[i] == i * 2 + 1);
        }
        const ftl::mt::slice<const int> constValues(data, 10u);
        std::atomic<int> sum{0};
        constValues.chunks(3u).for_each([&sum](const int& value) noexcept {
            sum.fetch_add(value, std::memory_order_relaxed);
        });
        CHECK(sum.load() == 10 * 10);
        std::atomic<int> pointerCount{0};
        constValues.chunks(4u).run(
            [&pointerCount](const int* begin, const int* end) noexcept {
                pointerCount.fetch_add(static_cast<int>(end - begin),
                                       std::memory_order_relaxed);
            });
        CHECK(pointerCount.load() == 10);
        std::atomic<int> spanCount{0};
        constValues.run([&spanCount](ftl::span<const int> chunk) noexcept {
            spanCount.fetch_add(static_cast<int>(chunk.size()),
                                std::memory_order_relaxed);
        });
        CHECK(spanCount.load() == 10);
        CHECK(constValues.reduce(0, [](int acc, const int& value) noexcept {
            return acc + value;
        }) == 100);
    }
    {
        const ftl::vector<int> container = []() {
            ftl::vector<int> v;
            (void)v.push_back(9);
            (void)v.push_back(2);
            (void)v.push_back(5);
            return v;
        }();
        std::atomic<int> sum{0};
        ftl::mt::slice(container).for_each([&sum](const int& value) noexcept {
            sum.fetch_add(value, std::memory_order_relaxed);
        });
        CHECK(sum.load() == 16);
        ftl::vector<int> mutableContainer;
        CHECK(mutableContainer.push_back(4));
        CHECK(mutableContainer.push_back(1));
        CHECK(mutableContainer.push_back(3));
        CHECK(mutableContainer.push_back(2));
        ftl::mt::slice(mutableContainer).chunks(2u).sort();
        CHECK(mutableContainer[0] == 1 && mutableContainer[1] == 2 &&
              mutableContainer[2] == 3 && mutableContainer[3] == 4);
        const int cArray[4] = {4, 3, 2, 1};
        std::atomic<int> cArraySum{0};
        ftl::mt::slice(cArray).for_each([&cArraySum](const int& v) noexcept {
            cArraySum.fetch_add(v, std::memory_order_relaxed);
        });
        CHECK(cArraySum.load() == 10);
        int spanData[3] = {1, 2, 3};
        ftl::span<int> spanValues(spanData, 3u);
        ftl::mt::slice(spanValues).for_each([](int& value) noexcept {
            value += 1;
        });
        CHECK(spanData[0] == 2 && spanData[1] == 3 && spanData[2] == 4);

        ::ftl::string text("abcdef");
        std::atomic<size_t> textCount{0};
        ftl::mt::slice(text).for_each([&textCount](char& c) noexcept {
            (void)c;
            textCount.fetch_add(1u, std::memory_order_relaxed);
        });
        CHECK(textCount.load() == 6u);
    }
    {
        for (int round = 0; round < 8; ++round) {
            LinearRandom random(0x1234u + static_cast<uint64_t>(round) * 97u);
            const int sizes[] = {0, 1, 2, 3, 10, 17, 100, 513};
            for (int sizeIndex = 0; sizeIndex < 8; ++sizeIndex) {
                const int count = sizes[sizeIndex];
                std::vector<int> source(static_cast<size_t>(count), 0);
                for (int i = 0; i < count; ++i) {
                    source[static_cast<size_t>(i)] =
                        static_cast<int>(random.next() % 13u) - 6;
                }
                std::vector<int> expected = source;
                if (count > 1) {
                    ftl::Sort(expected.data(), static_cast<size_t>(count));
                }
                const size_t chunkOptions[] = {0u, 1u, 2u, 3u, 7u, 64u};
                for (size_t chunks : chunkOptions) {
                    std::vector<int> actual = source;
                    ftl::mt::slice(actual.data(),
                                   static_cast<size_t>(count))
                        .chunks(chunks)
                        .sort();
                    CHECK(actual.size() == expected.size());
                    for (int i = 0; i < count; ++i) {
                        CHECK(actual[static_cast<size_t>(i)] ==
                              expected[static_cast<size_t>(i)]);
                    }
                }
            }
        }
    }
    {
        std::vector<int> data = {5, 1, 4, 2, 3, 9, 7, 8, 6, 0};
        ftl::mt::slice values(data.data(), data.size());
        for (size_t chunks : {size_t(0), size_t(1), size_t(2), size_t(3), size_t(7)}) {
            CHECK(values.chunks(chunks).reduce(
                      0, [](int acc, const int& value) noexcept {
                          return acc + value;
                      }) == 45);
            CHECK(values.chunks(chunks).reduce(
                      5, [](int acc, const int& value) noexcept {
                          return acc + value;
                      }) == 50);
            CHECK(values.chunks(chunks).reduce(
                      -100, [](int acc, const int& value) noexcept {
                          return acc > value ? acc : value;
                      }) == 9);
            const long long wide = values.chunks(chunks).reduce(
                0LL, [](long long acc, const int& value) noexcept {
                    return acc + static_cast<long long>(value);
                });
            CHECK(wide == 45LL);
            const double scaled = values.chunks(chunks).reduce(
                0.0, [](double acc, const int& value) noexcept {
                    return acc + static_cast<double>(value) * 0.5;
                });
            CHECK(scaled == 22.5);
        }
        const std::vector<int> constData = data;
        ftl::mt::slice constSlice(constData.data(), constData.size());
        CHECK(constSlice.chunks(3u).reduce(
                  0, [](int acc, const int& value) noexcept {
                      return acc + value;
                  }) == 45);
    }
    {
        int data[10];
        for (int i = 0; i < 10; ++i) {
            data[i] = i + 1;
        }
        int sequentialSub = 100;
        int sequentialAffine = 5;
        int sequentialMix = 7;
        for (int i = 0; i < 10; ++i) {
            sequentialSub = sequentialSub - data[i];
            sequentialAffine = sequentialAffine * 2 + data[i];
            sequentialMix = sequentialMix * 3 - data[i];
        }
        for (ftl::Size chunks : {ftl::Size(0), ftl::Size(1), ftl::Size(2),
                                 ftl::Size(3), ftl::Size(7)}) {
            CHECK(ftl::mt::slice(data, 10u).chunks(chunks).reduce(
                      100, [](int acc, const int& value) noexcept {
                          return acc - value;
                      }) == sequentialSub);
            CHECK(ftl::mt::slice(data, 10u).chunks(chunks).reduce(
                      5, [](int acc, const int& value) noexcept {
                          return acc * 2 + value;
                      }) == sequentialAffine);
            CHECK(ftl::mt::slice(data, 10u).chunks(chunks).reduce(
                      7, [](int acc, const int& value) noexcept {
                          return acc * 3 - value;
                      }) == sequentialMix);
        }
    }
    {
        std::atomic<int> sum{0};
        int data[1000];
        for (int i = 0; i < 1000; ++i) {
            data[i] = i;
        }
        ftl::mt::pool task([&sum, &data]() noexcept {
            ftl::mt::slice(data, 1000u).chunks(4u).for_each(
                [&sum](int& value) noexcept {
                    sum.fetch_add(value, std::memory_order_relaxed);
                });
        });
        task.start();
        CHECK(task.wait());
        CHECK(sum.load() == 1000 * 999 / 2);
    }
}

void TestPoolConcurrentCalls() {
    {
        std::atomic<int> calls{0};
        ftl::mt::pool task([&calls]() noexcept {
            calls.fetch_add(1, std::memory_order_relaxed);
        });
        task.parallel(4u);
        constexpr int kThreads = 4;
        constexpr int kIters = 20000;
        std::atomic<int> ready{0};
        std::atomic<bool> go{false};
        std::vector<std::thread> threads;
        for (int t = 0; t < kThreads; ++t) {
            threads.emplace_back([&]() {
                ready.fetch_add(1, std::memory_order_acq_rel);
                while (!go.load(std::memory_order_acquire)) {
                    std::this_thread::yield();
                }
                for (int i = 0; i < kIters; ++i) {
                    task.sync();
                }
            });
        }
        while (ready.load(std::memory_order_acquire) != kThreads) {
            std::this_thread::yield();
        }
        go.store(true, std::memory_order_release);
        for (std::thread& thread : threads) {
            thread.join();
        }
        CHECK(calls.load() == kThreads * kIters * 4);
        task.stop();
    }
    {
        std::atomic<int> calls{0};
        ftl::mt::pool task([&calls]() noexcept {
            calls.fetch_add(1, std::memory_order_relaxed);
        });
        task.parallel(4u);
        constexpr int kThreads = 4;
        constexpr int kIters = 500;
        std::atomic<int> ready{0};
        std::atomic<bool> go{false};
        std::vector<std::thread> threads;
        for (int t = 0; t < kThreads; ++t) {
            threads.emplace_back([&]() {
                ready.fetch_add(1, std::memory_order_acq_rel);
                while (!go.load(std::memory_order_acquire)) {
                    std::this_thread::yield();
                }
                for (int i = 0; i < kIters; ++i) {
                    task.start(4u);
                }
            });
        }
        while (ready.load(std::memory_order_acquire) != kThreads) {
            std::this_thread::yield();
        }
        go.store(true, std::memory_order_release);
        for (std::thread& thread : threads) {
            thread.join();
        }
        CHECK(task.wait());
        CHECK(calls.load() == kThreads * kIters * 4);
        task.stop();
    }
}

void TestPoolFailureFallback() {
    {
        std::atomic<int> calls{0};
        ftl::mt::pool task([&calls](uint32_t index) noexcept {
            (void)index;
            calls.fetch_add(1, std::memory_order_relaxed);
        });
        task.start(1u);
        CHECK(task.wait());
        CHECK(calls.load() == 1);
        ftl::mt::pool_detail::gPoolThreadFailureBudget.store(
            1u, ftl::MemoryOrder::Relaxed);
        task.parallel(4u);
        task.sync();
        CHECK(calls.load() == 5);
        CHECK(task.wait());
        ftl::mt::pool_detail::gPoolThreadFailureBudget.store(
            0u, ftl::MemoryOrder::Relaxed);
        task.stop();
    }
    {
        std::atomic<int> calls{0};
        ftl::mt::pool task([&calls]() noexcept {
            calls.fetch_add(1, std::memory_order_relaxed);
        });
        ftl::mt::pool_detail::gPoolThreadFailureBudget.store(
            1u, ftl::MemoryOrder::Relaxed);
        task.start(3u);
        CHECK(task.wait());
        CHECK(calls.load() == 3);
        ftl::mt::pool_detail::gPoolThreadFailureBudget.store(
            0u, ftl::MemoryOrder::Relaxed);
        task.stop();
    }
    {
        std::atomic<int> calls{0};
        ftl::mt::pool task([&calls]() noexcept {
            calls.fetch_add(1, std::memory_order_relaxed);
        });
        task.parallel(3u);
        ftl::mt::pool_detail::gPoolThreadFailureBudget.store(
            1u, ftl::MemoryOrder::Relaxed);
        task.async();
        CHECK(task.wait());
        CHECK(calls.load() == 3);
        ftl::mt::pool_detail::gPoolThreadFailureBudget.store(
            0u, ftl::MemoryOrder::Relaxed);
        task.stop();
    }
}

void TestPoolInlineStorageAndCompletionLifetime() {
    struct Arg256 {
        unsigned char bytes[256];
    };
    static_assert(ftl::mt::pool_detail::ArgLayout<Arg256>::SizeValue == 256u,
                  "256-byte bound argument must fit");
    struct Arg257 {
        unsigned char bytes[257];
    };
    static_assert(ftl::mt::pool_detail::ArgLayout<Arg257>::SizeValue == 257u,
                  "257-byte bound argument must exceed inline storage");
    {
        int seen = 0;
        ftl::mt::pool task([&seen](Arg256& arg) noexcept {
            seen = static_cast<int>(arg.bytes[0]);
            arg.bytes[0] = static_cast<unsigned char>(arg.bytes[0] + 1u);
        }, Arg256{});
        task.sync();
        CHECK(seen == 0);
        task.sync();
        CHECK(seen == 1);
        task.stop();
    }
    {
        ftl::mt::ThreadPool pool;
        pool.set.workers(4).queue(2048);
        CHECK(pool.start());
        for (int iter = 0; iter < 1500; ++iter) {
            std::atomic<int> sum{0};
            CHECK(pool.parallelFor(2u, [&sum](ftl::Size index) noexcept {
                if (index == 1u) {
                    for (int y = 0; y < 2; ++y) {
                        std::this_thread::yield();
                    }
                }
                sum.fetch_add(static_cast<int>(index),
                              std::memory_order_relaxed);
            }, 1u));
            CHECK(sum.load() == 1);
            const int reduced = pool.parallelReduce<int>(
                2u, 0,
                [](ftl::Size index) noexcept {
                    return static_cast<int>(index);
                },
                [](int a, int b) noexcept { return a + b; }, 1u);
            CHECK(reduced == 1);
        }
        CHECK(pool.waitIdle());
        CHECK(pool.stop(true));
    }
}

void TestThreadPoolClosureStorage() {
    ftl::mt::ThreadPool pool;
    pool.set.workers(2).queue(32);
    CHECK(pool.start());
    {
        struct LargeClosure {
            unsigned char bytes[96];
            std::atomic<int>* out;
            void operator()() const noexcept {
                int total = 0;
                for (size_t i = 0; i < 96; ++i) {
                    total += static_cast<int>(bytes[i]);
                }
                out->store(total, std::memory_order_relaxed);
            }
        };
        static_assert(sizeof(LargeClosure) > 64u,
                      "large closure must use heap task storage");
        std::atomic<int> out{0};
        LargeClosure closure{};
        int expected = 0;
        for (size_t i = 0; i < 96; ++i) {
            closure.bytes[i] = static_cast<unsigned char>(i & 7u);
            expected += static_cast<int>(closure.bytes[i]);
        }
        closure.out = &out;
        CHECK(pool.submit(closure));
        CHECK(pool.waitIdle());
        CHECK(out.load() == expected);
    }
    {
        struct alignas(32) OverAlignedClosure {
            int value;
            std::atomic<int>* out;
            void operator()() const noexcept {
                out->store(value, std::memory_order_relaxed);
            }
        };
        static_assert(alignof(OverAlignedClosure) > 16u,
                      "over-aligned closure must use heap task storage");
        std::atomic<int> out{0};
        OverAlignedClosure closure{17, &out};
        CHECK(pool.submit(closure));
        CHECK(pool.waitIdle());
        CHECK(out.load() == 17);
    }
    CHECK(pool.stop(true));
}

} // namespace

int main() {
    TestCounterAndFlag();
    TestChannel();
    TestLockedVectorAndSortBasic();
    TestPool();
    TestPoolConcurrentCalls();
    TestPoolFailureFallback();
    TestPoolInlineStorageAndCompletionLifetime();
    TestThreadPoolClosureStorage();
    TestSlice();
    std::printf("[ OK ] ConcurrencyTest (%lu checks)\n",
                gChecks.load(std::memory_order_relaxed));
    return 0;
}
