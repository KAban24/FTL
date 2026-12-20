#include "mt.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace mt = ftl::mt;
using ftl::Size;
using ftl::Uint16;
using ftl::Uint32;
using ftl::Uint64;
using ftl::Uint8;
using ftl::UintPtr;

namespace {

[[noreturn]] void FailCheck(const char* expression, const char* file, int line) {
    std::fprintf(stderr, "CHECK failed: %s (%s:%d)\n", expression, file, line);
    std::fflush(stderr);
    std::abort();
}

#define CHECK(expression) \
    ((expression) ? static_cast<void>(0) : FailCheck(#expression, __FILE__, __LINE__))

void FillPattern(unsigned char* pointer, Size size, unsigned char seed) {
    for (Size i = 0; i < size; ++i) {
        pointer[i] = static_cast<unsigned char>(
            static_cast<unsigned int>(seed) +
            static_cast<unsigned int>(i) * 29u +
            (static_cast<unsigned int>(i) >> 8));
    }
}

bool CheckPattern(const unsigned char* pointer, Size size, unsigned char seed) {
    for (Size i = 0; i < size; ++i) {
        const unsigned char expected = static_cast<unsigned char>(
            static_cast<unsigned int>(seed) +
            static_cast<unsigned int>(i) * 29u +
            (static_cast<unsigned int>(i) >> 8));
        if (pointer[i] != expected) {
            return false;
        }
    }
    return true;
}

template <typename Function>
void RunTest(const char* name, int timeoutMs, Function&& function) {
    struct Watchdog {
        std::mutex Mutex;
        std::condition_variable Cv;
        bool Done = false;
    } watchdog;
    std::thread watcher([&watchdog, name, timeoutMs] {
        std::unique_lock<std::mutex> lock(watchdog.Mutex);
        if (!watchdog.Cv.wait_for(lock, std::chrono::milliseconds(timeoutMs),
                                  [&watchdog] { return watchdog.Done; })) {
            std::fprintf(stderr, "TIMEOUT: %s (%d ms)\n", name, timeoutMs);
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

struct StartGate {
    std::atomic<int> Ready{0};
    std::atomic<bool> Go{false};

    void ArriveAndWait() {
        Ready.fetch_add(1, std::memory_order_release);
        while (!Go.load(std::memory_order_acquire)) {
            std::this_thread::yield();
        }
    }
    void WaitReady(int count) {
        while (Ready.load(std::memory_order_acquire) < count) {
            std::this_thread::yield();
        }
    }
    void Release() { Go.store(true, std::memory_order_release); }
};

// ---------------------------------------------------------------------------
// Atomics
// ---------------------------------------------------------------------------
void TestAtomic() {
    mt::Atomic<Uint32> value;
    CHECK(value.load() == 0);
    CHECK(static_cast<Uint32>(value) == 0);
    value.store(7, mt::MemoryOrder::Release);
    CHECK(value.load(mt::MemoryOrder::Acquire) == 7);
    const Uint32 assigned = (value = 11);
    CHECK(assigned == 11);
    CHECK(value.load() == 11);
    CHECK(value.exchange(19, mt::MemoryOrder::AcqRel) == 11);
    CHECK(value.load() == 19);

    const mt::MemoryOrder storeOrders[] = {
        mt::MemoryOrder::Relaxed, mt::MemoryOrder::Release,
        mt::MemoryOrder::SeqCst,
    };
    for (mt::MemoryOrder order : storeOrders) {
        value.store(23, order);
        CHECK(value.load() == 23);
    }
    const mt::MemoryOrder loadOrders[] = {
        mt::MemoryOrder::Relaxed, mt::MemoryOrder::Consume,
        mt::MemoryOrder::Acquire, mt::MemoryOrder::SeqCst,
    };
    value.store(29, mt::MemoryOrder::Release);
    for (mt::MemoryOrder order : loadOrders) {
        CHECK(value.load(order) == 29);
    }
    const mt::MemoryOrder rmwOrders[] = {
        mt::MemoryOrder::Relaxed, mt::MemoryOrder::Acquire,
        mt::MemoryOrder::Release, mt::MemoryOrder::AcqRel,
        mt::MemoryOrder::SeqCst,
    };
    for (mt::MemoryOrder order : rmwOrders) {
        value.store(31, mt::MemoryOrder::Relaxed);
        const Uint32 previous = value.exchange(33, order);
        CHECK(previous == 31);
        CHECK(value.load() == 33);
        Uint32 expected = 33;
        CHECK(value.compare_exchange_strong(expected, 35, order,
                                            mt::MemoryOrder::Relaxed));
        CHECK(expected == 33);
        CHECK(value.load() == 35);
    }

    // Invalid failure orderings must be normalized rather than UB.
    value.store(1);
    Uint32 expected = 0;
    CHECK(!value.compare_exchange_strong(expected, 5, mt::MemoryOrder::Acquire,
                                         mt::MemoryOrder::Release));
    CHECK(expected == 1);
    CHECK(value.load() == 1);
    expected = 1;
    CHECK(value.compare_exchange_strong(expected, 5, mt::MemoryOrder::Release,
                                        mt::MemoryOrder::SeqCst));
    CHECK(value.load() == 5);
    expected = 4;
    CHECK(!value.compare_exchange_weak(expected, 7, mt::MemoryOrder::Relaxed,
                                       mt::MemoryOrder::Acquire));
    CHECK(expected == 5);
    expected = 5;
    CHECK(value.compare_exchange_strong(expected, 9, mt::MemoryOrder::AcqRel,
                                        mt::MemoryOrder::AcqRel));
    CHECK(value.load() == 9);
    expected = 0;
    CHECK(!value.compare_exchange_weak(expected, 10, mt::MemoryOrder::Release,
                                       mt::MemoryOrder::Release));
    CHECK(expected == 9);
    expected = 9;
    CHECK(value.compare_exchange_strong(expected, 12, mt::MemoryOrder::Consume,
                                        mt::MemoryOrder::SeqCst));
    CHECK(value.load() == 12);

    // Weak CAS increment loop.
    mt::Atomic<Uint32> weak{0};
    Uint32 weakExpected = 0;
    int attempts = 0;
    while (!weak.compare_exchange_weak(weakExpected, weakExpected + 1,
                                       mt::MemoryOrder::AcqRel,
                                       mt::MemoryOrder::Acquire)) {
        CHECK(++attempts < 100000);
    }
    CHECK(weak.load() == 1);

    mt::Atomic<Uint32> ops{0x0F0Fu};
    CHECK(ops.fetch_add(0x10u, mt::MemoryOrder::Relaxed) == 0x0F0Fu);
    CHECK(ops.load() == 0x0F1Fu);
    CHECK(ops.fetch_sub(0x0Fu) == 0x0F1Fu);
    CHECK(ops.load() == 0x0F10u);
    CHECK(ops.fetch_and(0x0F00u) == 0x0F10u);
    CHECK(ops.load() == 0x0F00u);
    CHECK(ops.fetch_or(0x00A5u) == 0x0F00u);
    CHECK(ops.load() == 0x0FA5u);
    CHECK(ops.fetch_xor(0x000Fu) == 0x0FA5u);
    CHECK(ops.load() == 0x0FAAu);

    mt::Atomic<Uint8> small8{250};
    CHECK(small8.fetch_add(10, mt::MemoryOrder::SeqCst) == 250);
    CHECK(small8.load() == 4);
    CHECK(small8.fetch_sub(10) == 4);
    CHECK(small8.load() == 250);
    CHECK(small8.fetch_or(0x05) == 250);
    CHECK(small8.fetch_and(0xF0) == 255);
    CHECK(small8.load() == 0xF0);

    mt::Atomic<Uint16> small16{0x1234};
    CHECK(small16.fetch_add(0x0011) == 0x1234);
    CHECK(small16.load() == 0x1245);
    CHECK(small16.fetch_xor(0x00FF) == 0x1245);
    CHECK(small16.load() == 0x12BA);

    mt::Atomic<Uint64> big{0x100000000ull};
    CHECK(big.fetch_add(5) == 0x100000000ull);
    CHECK(big.load() == 0x100000005ull);
    CHECK(big.fetch_sub(5) == 0x100000005ull);
    CHECK(big.load() == 0x100000000ull);

    mt::Atomic<ftl::Int32> signedValue{-5};
    CHECK(signedValue.fetch_add(3) == -5);
    CHECK(signedValue.load() == -2);
    CHECK(signedValue.fetch_and(-1) == -2);
    CHECK(signedValue.load() == -2);

    mt::Atomic<bool> boolean{false};
    CHECK(!boolean.load());
    boolean.store(true, mt::MemoryOrder::Release);
    CHECK(boolean.exchange(false, mt::MemoryOrder::AcqRel));
    CHECK(!boolean.load());

    mt::Atomic<Uint32> raw{0xABCDu};
    CHECK(raw.RawAddress() != nullptr);
    CHECK(*raw.RawAddress() == 0xABCDu);
    const mt::Atomic<Uint32>& constRaw = raw;
    CHECK(*constRaw.RawAddress() == 0xABCDu);
    CHECK(mt::Atomic<Uint32>::is_always_lock_free == raw.is_lock_free());

    mt::Atomic<Uint64> total{0};
    mt::Atomic<Uint32> casTotal{0};
    const int threadCount = 4;
    const int perThread = 20000;
    std::vector<std::thread> threads;
    for (int t = 0; t < threadCount; ++t) {
        threads.emplace_back([&] {
            for (int i = 0; i < perThread; ++i) {
                total.fetch_add(1, mt::MemoryOrder::Relaxed);
                Uint32 casExpected = casTotal.load(mt::MemoryOrder::Acquire);
                while (!casTotal.compare_exchange_weak(
                    casExpected, casExpected + 1, mt::MemoryOrder::AcqRel,
                    mt::MemoryOrder::Acquire)) {
                }
            }
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    CHECK(total.load() == static_cast<Uint64>(threadCount * perThread));
    CHECK(casTotal.load() == static_cast<Uint32>(threadCount * perThread));
}

void TestAtomicPointerArithmetic() {
    int array[16] = {};
    mt::Atomic<int*> pointer{&array[0]};
    CHECK(pointer.load() == &array[0]);
    int* oldPointer = pointer.fetch_add(3, mt::MemoryOrder::AcqRel);
    CHECK(oldPointer == &array[0]);
    CHECK(pointer.load() == &array[3]);
    oldPointer = pointer.fetch_sub(2, mt::MemoryOrder::AcqRel);
    CHECK(oldPointer == &array[3]);
    CHECK(pointer.load() == &array[1]);

}

void TestAtomicFlag() {
    mt::AtomicFlag flag;
    CHECK(!flag.test());
    CHECK(!flag.test_and_set());
    CHECK(flag.test());
    CHECK(flag.test_and_set());
    flag.clear();
    CHECK(!flag.test());

    flag.clear(mt::MemoryOrder::Release);
    flag.wait(true, mt::MemoryOrder::Acquire);
    CHECK(!flag.test());

    CHECK(!flag.test_and_set(mt::MemoryOrder::AcqRel));
    flag.wait(false, mt::MemoryOrder::Relaxed);
    CHECK(flag.test());
    flag.clear();

    const int threadCount = 8;
    std::atomic<int> winners{0};
    {
        StartGate gate;
        std::vector<std::thread> threads;
        for (int t = 0; t < threadCount; ++t) {
            threads.emplace_back([&] {
                gate.ArriveAndWait();
                if (!flag.test_and_set(mt::MemoryOrder::AcqRel)) {
                    winners.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }
        gate.WaitReady(threadCount);
        gate.Release();
        for (std::thread& thread : threads) {
            thread.join();
        }
    }
    CHECK(winners.load() == 1);
    flag.clear();
    CHECK(!flag.test());

    CHECK(!flag.test_and_set());
    for (int iteration = 0; iteration < 16; ++iteration) {
        std::atomic<int> ready{0};
        std::atomic<int> done{0};
        std::vector<std::thread> waiters;
        for (int t = 0; t < 4; ++t) {
            waiters.emplace_back([&] {
                ready.fetch_add(1, std::memory_order_release);
                flag.wait(true, mt::MemoryOrder::Acquire);
                done.fetch_add(1, std::memory_order_release);
            });
        }
        while (ready.load(std::memory_order_acquire) < 4) {
            std::this_thread::yield();
        }
        flag.clear(mt::MemoryOrder::Release);
        flag.notify_all();
        for (std::thread& thread : waiters) {
            thread.join();
        }
        CHECK(done.load() == 4);
        CHECK(!flag.test());
        CHECK(!flag.test_and_set());
    }
    flag.clear();

    // Single waiter is woken by notify_one.
    for (int iteration = 0; iteration < 16; ++iteration) {
        CHECK(!flag.test_and_set());
        std::atomic<int> ready{0};
        std::atomic<int> done{0};
        std::thread waiter([&] {
            ready.store(1, std::memory_order_release);
            flag.wait(true, mt::MemoryOrder::Acquire);
            done.store(1, std::memory_order_release);
        });
        while (ready.load(std::memory_order_acquire) == 0) {
            std::this_thread::yield();
        }
        flag.clear(mt::MemoryOrder::Release);
        flag.notify_one();
        waiter.join();
        CHECK(done.load() == 1);
    }
}

// ---------------------------------------------------------------------------
// Mutexes and RAII locks
// ---------------------------------------------------------------------------
void TestMutex() {
    mt::Mutex mutex;
    mutex.lock();
    CHECK(!mutex.try_lock());
    bool otherTry = true;
    std::thread tryThread([&] {
        otherTry = mutex.try_lock();
        if (otherTry) {
            mutex.unlock();
        }
    });
    tryThread.join();
    CHECK(!otherTry);
    mutex.unlock();
    CHECK(mutex.try_lock());
    mutex.unlock();

    struct SharedState {
        int Inside = 0;
        long Counter = 0;
    } shared;
    const int threadCount = 4;
    const int iterations = 12000;
    {
        StartGate gate;
        std::vector<std::thread> threads;
        for (int t = 0; t < threadCount; ++t) {
            threads.emplace_back([&] {
                gate.ArriveAndWait();
                for (int i = 0; i < iterations; ++i) {
                    mutex.lock();
                    CHECK(shared.Inside == 0);
                    shared.Inside = 1;
                    ++shared.Counter;
                    CHECK(shared.Inside == 1);
                    shared.Inside = 0;
                    mutex.unlock();
                }
            });
        }
        gate.WaitReady(threadCount);
        gate.Release();
        for (std::thread& thread : threads) {
            thread.join();
        }
    }
    CHECK(shared.Counter == static_cast<long>(threadCount * iterations));
    CHECK(shared.Inside == 0);

    long tryCounter = 0;
    const int tryIterations = FTL_ALLOC_DEBUG ? 1500 : 4000;
    {
        StartGate gate;
        std::vector<std::thread> threads;
        for (int t = 0; t < 3; ++t) {
            threads.emplace_back([&] {
                gate.ArriveAndWait();
                for (int i = 0; i < tryIterations; ++i) {
                    while (!mutex.try_lock()) {
                        mt::ThisThread::yield();
                    }
                    ++tryCounter;
                    mutex.unlock();
                }
            });
        }
        gate.WaitReady(3);
        gate.Release();
        for (std::thread& thread : threads) {
            thread.join();
        }
    }
    CHECK(tryCounter == static_cast<long>(3 * tryIterations));

    // LockGuard and adopt_lock.
    bool guardLocked = false;
    {
        mt::LockGuard<mt::Mutex> guard(mutex);
        std::thread checker([&] {
            guardLocked = mutex.try_lock();
            if (guardLocked) {
                mutex.unlock();
            }
        });
        checker.join();
        CHECK(!guardLocked);
    }
    CHECK(mutex.try_lock());
    {
        mt::LockGuard<mt::Mutex> adopted(mutex, mt::adopt_lock);
        bool duringAdopt = true;
        std::thread checker([&] {
            duringAdopt = mutex.try_lock();
            if (duringAdopt) {
                mutex.unlock();
            }
        });
        checker.join();
        CHECK(!duringAdopt);
    }
    CHECK(mutex.try_lock());
    mutex.unlock();
}

void TestSpinMutex() {
    mt::SpinMutex mutex;
    mutex.lock();
    CHECK(!mutex.try_lock());
    bool otherTry = true;
    std::thread tryThread([&] {
        otherTry = mutex.try_lock();
        if (otherTry) {
            mutex.unlock();
        }
    });
    tryThread.join();
    CHECK(!otherTry);
    mutex.unlock();
    CHECK(mutex.try_lock());
    mutex.unlock();

    // Force the yield path with a held lock.
    {
        std::atomic<bool> started{false};
        std::atomic<bool> acquired{false};
        mutex.lock();
        std::thread contender([&] {
            started.store(true, std::memory_order_release);
            mutex.lock();
            acquired.store(true, std::memory_order_release);
            mutex.unlock();
        });
        while (!started.load(std::memory_order_acquire)) {
            std::this_thread::yield();
        }
        mt::ThisThread::sleep_for(1000000ull);
        CHECK(!acquired.load(std::memory_order_acquire));
        mutex.unlock();
        contender.join();
        CHECK(acquired.load(std::memory_order_acquire));
    }

    struct SharedState {
        int Inside = 0;
        long Counter = 0;
    } shared;
    const int threadCount = 4;
    const int iterations = FTL_ALLOC_DEBUG ? 4000 : 12000;
    {
        StartGate gate;
        std::vector<std::thread> threads;
        for (int t = 0; t < threadCount; ++t) {
            threads.emplace_back([&] {
                gate.ArriveAndWait();
                for (int i = 0; i < iterations; ++i) {
                    mutex.lock();
                    CHECK(shared.Inside == 0);
                    shared.Inside = 1;
                    ++shared.Counter;
                    shared.Inside = 0;
                    mutex.unlock();
                }
            });
        }
        gate.WaitReady(threadCount);
        gate.Release();
        for (std::thread& thread : threads) {
            thread.join();
        }
    }
    CHECK(shared.Counter == static_cast<long>(threadCount * iterations));
}

void TestRecursiveMutex() {
    mt::RecursiveMutex mutex;
    mutex.lock();              // depth 1
    CHECK(mutex.try_lock());   // depth 2
    mutex.lock();              // depth 3
    CHECK(mutex.try_lock());   // depth 4
    bool otherTry = true;
    std::thread tryThread([&] {
        otherTry = mutex.try_lock();
        if (otherTry) {
            mutex.unlock();
        }
    });
    tryThread.join();
    CHECK(!otherTry);
    mutex.unlock();
    mutex.unlock();
    mutex.unlock();
    mutex.unlock();

    // Another thread acquires only after all recursive levels are released.
    mutex.lock();
    mutex.lock();
    std::atomic<bool> ready{false};
    std::atomic<bool> acquired{false};
    std::thread contender([&] {
        ready.store(true, std::memory_order_release);
        mutex.lock();
        acquired.store(true, std::memory_order_release);
        mutex.unlock();
    });
    while (!ready.load(std::memory_order_acquire)) {
        std::this_thread::yield();
    }
    std::this_thread::yield();
    CHECK(!acquired.load(std::memory_order_acquire));
    mutex.unlock();
    std::this_thread::yield();
    CHECK(!acquired.load(std::memory_order_acquire));
    mutex.unlock();
    contender.join();
    CHECK(acquired.load(std::memory_order_acquire));

    long counter = 0;
    const int threadCount = 4;
    const int iterations = FTL_ALLOC_DEBUG ? 1000 : 4000;
    {
        StartGate gate;
        std::vector<std::thread> threads;
        for (int t = 0; t < threadCount; ++t) {
            threads.emplace_back([&] {
                gate.ArriveAndWait();
                for (int i = 0; i < iterations; ++i) {
                    mutex.lock();
                    mutex.lock();
                    ++counter;
                    mutex.unlock();
                    mutex.unlock();
                }
            });
        }
        gate.WaitReady(threadCount);
        gate.Release();
        for (std::thread& thread : threads) {
            thread.join();
        }
    }
    CHECK(counter == static_cast<long>(threadCount * iterations));
}

void TestSharedMutex() {
    mt::SharedMutex mutex;
    mutex.lock_shared();
    bool writerTry = true;
    bool readerTry = false;
    std::thread writerThread([&] {
        writerTry = mutex.try_lock();
        if (writerTry) {
            mutex.unlock();
        }
    });
    writerThread.join();
    CHECK(!writerTry);
    std::thread readerThread([&] {
        readerTry = mutex.try_lock_shared();
        if (readerTry) {
            mutex.unlock_shared();
        }
    });
    readerThread.join();
    CHECK(readerTry);
    mutex.unlock_shared();

    mutex.lock();
    writerTry = false;
    readerTry = true;
    std::thread blockedWriter([&] {
        writerTry = mutex.try_lock();
        if (writerTry) {
            mutex.unlock();
        }
    });
    blockedWriter.join();
    CHECK(!writerTry);
    std::thread blockedReader([&] {
        readerTry = mutex.try_lock_shared();
        if (readerTry) {
            mutex.unlock_shared();
        }
    });
    blockedReader.join();
    CHECK(!readerTry);
    mutex.unlock();

    {
        struct SharedData {
            int Writers = 0;
            Uint64 First = 0;
            Uint64 Second = 0;
            int Readers = 0;
        } data;
        std::atomic<int> activeReaders{0};
        std::atomic<int> writerActive{0};
        const int threadCount = 6;
        const int iterations = FTL_ALLOC_DEBUG ? 1000 : 4000;
        StartGate gate;
        std::vector<std::thread> threads;
        for (int t = 0; t < threadCount; ++t) {
            const bool isWriter = (t % 3) == 0;
            threads.emplace_back([&, isWriter] {
                gate.ArriveAndWait();
                for (int i = 0; i < iterations; ++i) {
                    if (isWriter) {
                        mutex.lock();
                        CHECK(data.Writers == 0);
                        CHECK(activeReaders.load(std::memory_order_acquire) == 0);
                        data.Writers = 1;
                        writerActive.store(1, std::memory_order_release);
                        CHECK(data.First == data.Second);
                        ++data.First;
                        ++data.Second;
                        CHECK(data.First == data.Second);
                        writerActive.store(0, std::memory_order_release);
                        data.Writers = 0;
                        mutex.unlock();
                    } else {
                        mutex.lock_shared();
                        CHECK(writerActive.load(std::memory_order_acquire) == 0);
                        activeReaders.fetch_add(1, std::memory_order_acq_rel);
                        CHECK(data.First == data.Second);
                        const Uint64 snapshot = data.First;
                        CHECK(data.First == snapshot);
                        activeReaders.fetch_sub(1, std::memory_order_acq_rel);
                        mutex.unlock_shared();
                    }
                }
            });
        }
        gate.WaitReady(threadCount);
        gate.Release();
        for (std::thread& thread : threads) {
            thread.join();
        }
        CHECK(activeReaders.load() == 0);
        CHECK(writerActive.load() == 0);
        CHECK(data.First == data.Second);
    }

    // Tight writer/reader handoff stress: a waiter must never go to sleep
    // on a state whose waiters bit was already cleared by an unlock.
    {
        const int rounds = FTL_ALLOC_DEBUG ? 32 : 64;
        const int operations = 100000;
        for (int round = 0; round < rounds; ++round) {
            mt::SharedMutex tight;
            Uint64 sharedValue = 0;
            StartGate gate;
            std::thread writer([&] {
                gate.ArriveAndWait();
                for (int i = 0; i < operations; ++i) {
                    tight.lock();
                    ++sharedValue;
                    tight.unlock();
                }
            });
            std::thread reader([&] {
                gate.ArriveAndWait();
                for (int i = 0; i < operations; ++i) {
                    tight.lock_shared();
                    volatile Uint64 observed = sharedValue;
                    (void)observed;
                    tight.unlock_shared();
                }
            });
            gate.WaitReady(2);
            gate.Release();
            writer.join();
            reader.join();
            CHECK(sharedValue == static_cast<Uint64>(operations));
        }
    }

    // Writer-preferring behavior: a waiting writer blocks new try_lock_shared.
    {
        mutex.lock_shared();
        std::atomic<bool> writerStarted{false};
        std::atomic<bool> writerAcquired{false};
        std::thread writer([&] {
            writerStarted.store(true, std::memory_order_release);
            mutex.lock();
            writerAcquired.store(true, std::memory_order_release);
            mutex.unlock();
        });
        while (!writerStarted.load(std::memory_order_acquire)) {
            std::this_thread::yield();
        }
        bool writerBlockedNewReader = false;
        for (int spin = 0; spin < 2000000; ++spin) {
            if (mutex.try_lock_shared()) {
                mutex.unlock_shared();
                mt::ThisThread::yield();
            } else {
                writerBlockedNewReader = true;
                break;
            }
        }
        CHECK(writerBlockedNewReader);
        mutex.unlock_shared();
        writer.join();
        CHECK(writerAcquired.load(std::memory_order_acquire));
    }
}

void TestUniqueLock() {
    mt::Mutex mutex;
    {
        mt::UniqueLock<mt::Mutex> empty;
        CHECK(!empty.owns_lock());
        CHECK(empty.mutex() == nullptr);
        CHECK(!empty.try_lock());
        empty.unlock();
        empty.lock();
        CHECK(!empty.owns_lock());
    }

    {
        mt::UniqueLock<mt::Mutex> lock(mutex);
        CHECK(lock.owns_lock());
        CHECK(static_cast<bool>(lock));
        CHECK(lock.mutex() == &mutex);
        CHECK(!lock.try_lock());
        lock.unlock();
        CHECK(!lock.owns_lock());
        CHECK(lock.try_lock());
        CHECK(lock.owns_lock());
        lock.unlock();
        lock.lock();
        CHECK(lock.owns_lock());
    }
    CHECK(mutex.try_lock());
    mutex.unlock();

    {
        mt::UniqueLock<mt::Mutex> deferred(mutex, mt::defer_lock);
        CHECK(!deferred.owns_lock());
        bool otherGot = false;
        std::thread other([&] {
            otherGot = mutex.try_lock();
            if (otherGot) {
                mutex.unlock();
            }
        });
        other.join();
        CHECK(otherGot);
        deferred.lock();
        CHECK(deferred.owns_lock());
        bool during = true;
        std::thread blocked([&] {
            during = mutex.try_lock();
            if (during) {
                mutex.unlock();
            }
        });
        blocked.join();
        CHECK(!during);
    }
    CHECK(mutex.try_lock());
    mutex.unlock();

    {
        mt::UniqueLock<mt::Mutex> tryLock(mutex, mt::try_to_lock);
        CHECK(tryLock.owns_lock());
        mt::UniqueLock<mt::Mutex> second(mutex, mt::try_to_lock);
        CHECK(!second.owns_lock());
        CHECK(second.mutex() == &mutex);
        tryLock.unlock();
        mt::UniqueLock<mt::Mutex> third(mutex, mt::try_to_lock);
        CHECK(third.owns_lock());
    }
    CHECK(mutex.try_lock());
    mutex.unlock();

    {
        mutex.lock();
        {
            mt::UniqueLock<mt::Mutex> adopted(mutex, mt::adopt_lock);
            CHECK(adopted.owns_lock());
        }
        CHECK(mutex.try_lock());
        mutex.unlock();
    }

    {
        mt::UniqueLock<mt::Mutex> source(mutex);
        const mt::Mutex* address = source.mutex();
        mt::UniqueLock<mt::Mutex> moved(std::move(source));
        CHECK(!source.owns_lock());
        CHECK(source.mutex() == nullptr);
        CHECK(moved.owns_lock());
        CHECK(moved.mutex() == address);

        mt::Mutex secondMutex;
        mt::UniqueLock<mt::Mutex> other(secondMutex);
        // Move assignment must unlock the previously owned mutex.
        CHECK(!secondMutex.try_lock()); // fails while owned by other
        other = std::move(moved);
        CHECK(other.owns_lock());
        CHECK(other.mutex() == address);
        CHECK(!moved.owns_lock());
        CHECK(other.owns_lock());
        bool secondFree = false;
        std::thread checker([&] {
            secondFree = secondMutex.try_lock();
            if (secondFree) {
                secondMutex.unlock();
            }
        });
        checker.join();
        CHECK(secondFree);

        mt::Mutex* released = other.release();
        CHECK(released == &mutex);
        CHECK(!other.owns_lock());
        CHECK(other.mutex() == nullptr);
        mutex.unlock();
    }
    CHECK(mutex.try_lock());
    mutex.unlock();

    // SharedLock behavior with two readers and a blocked writer.
    mt::SharedMutex shared;
    {
        mt::SharedLock<mt::SharedMutex> readerOne(shared);
        bool otherReader = false;
        bool blockedWriter = true;
        std::thread readerThread([&] {
            otherReader = shared.try_lock_shared();
            if (otherReader) {
                shared.unlock_shared();
            }
        });
        readerThread.join();
        CHECK(otherReader);
        std::thread writerThread([&] {
            blockedWriter = shared.try_lock();
            if (blockedWriter) {
                shared.unlock();
            }
        });
        writerThread.join();
        CHECK(!blockedWriter);
    }
    shared.lock_shared();
    shared.unlock_shared();
    CHECK(shared.try_lock());
    shared.unlock();

    // LockGuard scope release check.
    {
        bool lockedInside = true;
        {
            mt::LockGuard<mt::Mutex> guard(mutex);
            lockedInside = mutex.try_lock();
        }
        CHECK(!lockedInside);
        CHECK(mutex.try_lock());
        mutex.unlock();
    }
}

// ---------------------------------------------------------------------------
// ConditionVariable / Semaphore / Latch / Barrier / call_once
// ---------------------------------------------------------------------------
void TestConditionVariable() {
    // Ping-pong with raw wait(Mutex&) and notify_one.
    {
        mt::Mutex mutex;
        mt::ConditionVariable cv;
        int turn = 0;
        int count0 = 0;
        int count1 = 0;
        const int rounds = FTL_ALLOC_DEBUG ? 1000 : 4000;
        std::thread first([&] {
            for (int i = 0; i < rounds; ++i) {
                mutex.lock();
                while (turn != 0) {
                    cv.wait(mutex);
                }
                turn = 1;
                ++count0;
                mutex.unlock();
                cv.notify_one();
            }
        });
        std::thread second([&] {
            for (int i = 0; i < rounds; ++i) {
                mutex.lock();
                while (turn != 1) {
                    cv.wait(mutex);
                }
                turn = 0;
                ++count1;
                mutex.unlock();
                cv.notify_one();
            }
        });
        first.join();
        second.join();
        CHECK(count0 == rounds);
        CHECK(count1 == rounds);
    }

    // Multi-producer / multi-consumer bounded queue.
    {
        mt::Mutex mutex;
        mt::ConditionVariable notEmpty;
        mt::ConditionVariable notFull;
        std::deque<int> queue;
        const int capacity = 4;
        const int producerCount = 3;
        const int consumerCount = 3;
        const int perProducer = FTL_ALLOC_DEBUG ? 180 : 500;
        const int total = producerCount * perProducer;
        int consumed = 0;

        std::vector<std::vector<int>> received(consumerCount);
        StartGate gate;
        std::vector<std::thread> producers;
        for (int p = 0; p < producerCount; ++p) {
            producers.emplace_back([&, p] {
                gate.ArriveAndWait();
                for (int i = 0; i < perProducer; ++i) {
                    const int value = p * perProducer + i;
                    mt::UniqueLock<mt::Mutex> lock(mutex);
                    notFull.wait(lock, [&] {
                        return static_cast<int>(queue.size()) < capacity;
                    });
                    queue.push_back(value);
                    lock.unlock();
                    notEmpty.notify_one();
                }
            });
        }
        std::vector<std::thread> consumers;
        for (int c = 0; c < consumerCount; ++c) {
            consumers.emplace_back([&, c] {
                gate.ArriveAndWait();
                for (;;) {
                    int value = -1;
                    bool finished = false;
                    {
                        mt::UniqueLock<mt::Mutex> lock(mutex);
                        notEmpty.wait(lock, [&] {
                            return !queue.empty() || consumed >= total;
                        });
                        if (queue.empty()) {
                            break;
                        }
                        value = queue.front();
                        queue.pop_front();
                        ++consumed;
                        finished = consumed >= total;
                        lock.unlock();
                    }
                    received[static_cast<Size>(c)].push_back(value);
                    notFull.notify_one();
                    if (finished) {
                        notEmpty.notify_all();
                    }
                }
            });
        }
        gate.WaitReady(producerCount + consumerCount);
        gate.Release();
        for (std::thread& thread : producers) {
            thread.join();
        }
        for (std::thread& thread : consumers) {
            thread.join();
        }
        CHECK(consumed == total);
        std::vector<int> all;
        all.reserve(static_cast<Size>(total));
        for (std::vector<int>& part : received) {
            all.insert(all.end(), part.begin(), part.end());
        }
        CHECK(static_cast<int>(all.size()) == total);
        std::sort(all.begin(), all.end());
        for (int i = 0; i < total; ++i) {
            CHECK(all[static_cast<Size>(i)] == i);
        }
    }

    // notify_all wakes every waiter and predicate wait re-checks.
    {
        mt::Mutex mutex;
        mt::ConditionVariable cv;
        const int waiterCount = 4;
        int generation = 0;
        int ready = 0;
        int completed = 0;
        std::vector<std::thread> waiters;
        for (int w = 0; w < waiterCount; ++w) {
            waiters.emplace_back([&] {
                mt::UniqueLock<mt::Mutex> lock(mutex);
                ++ready;
                cv.notify_all();
                while (generation == 0) {
                    cv.wait(lock);
                }
                ++completed;
                cv.notify_all();
            });
        }
        {
            mt::UniqueLock<mt::Mutex> lock(mutex);
            cv.wait(lock, [&] { return ready == waiterCount; });
            generation = 1;
        }
        cv.notify_all();
        {
            mt::UniqueLock<mt::Mutex> lock(mutex);
            cv.wait(lock, [&] { return completed == waiterCount; });
        }
        for (std::thread& thread : waiters) {
            thread.join();
        }
        CHECK(completed == waiterCount);
    }
}

void TestSemaphore() {
    {
        mt::Semaphore semaphore;
        CHECK(!semaphore.try_acquire());
        semaphore.release(0);
        CHECK(!semaphore.try_acquire());
        semaphore.release(3);
        CHECK(semaphore.try_acquire());
        CHECK(semaphore.try_acquire());
        CHECK(semaphore.try_acquire());
        CHECK(!semaphore.try_acquire());
        semaphore.release();
        semaphore.acquire();
        CHECK(!semaphore.try_acquire());
    }

    // release(N) wakes N waiters.
    {
        mt::Semaphore semaphore;
        std::atomic<int> ready{0};
        std::atomic<int> done{0};
        std::vector<std::thread> waiters;
        for (int i = 0; i < 4; ++i) {
            waiters.emplace_back([&] {
                ready.fetch_add(1, std::memory_order_release);
                semaphore.acquire();
                done.fetch_add(1, std::memory_order_release);
            });
        }
        while (ready.load(std::memory_order_acquire) < 4) {
            std::this_thread::yield();
        }
        semaphore.release(4);
        for (std::thread& thread : waiters) {
            thread.join();
        }
        CHECK(done.load() == 4);
    }

    // try_acquire races: exactly the available number succeed.
    {
        const int threadCount = 8;
        mt::Semaphore semaphore;
        semaphore.release(threadCount);
        std::atomic<int> successes{0};
        StartGate gate;
        std::vector<std::thread> threads;
        for (int i = 0; i < threadCount; ++i) {
            threads.emplace_back([&] {
                gate.ArriveAndWait();
                if (semaphore.try_acquire()) {
                    successes.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }
        gate.WaitReady(threadCount);
        gate.Release();
        for (std::thread& thread : threads) {
            thread.join();
        }
        CHECK(successes.load() == threadCount);
        CHECK(!semaphore.try_acquire());
    }
    {
        const int threadCount = 8;
        mt::Semaphore semaphore(1);
        std::atomic<int> successes{0};
        StartGate gate;
        std::vector<std::thread> threads;
        for (int i = 0; i < threadCount; ++i) {
            threads.emplace_back([&] {
                gate.ArriveAndWait();
                if (semaphore.try_acquire()) {
                    successes.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }
        gate.WaitReady(threadCount);
        gate.Release();
        for (std::thread& thread : threads) {
            thread.join();
        }
        CHECK(successes.load() == 1);
    }

    // Contended permit invariant with one and two permits.
    for (int permits = 1; permits <= 2; ++permits) {
        mt::Semaphore semaphore(static_cast<Uint32>(permits));
        std::atomic<int> active{0};
        std::atomic<long> critical{0};
        const int threadCount = 4;
        const int iterations = FTL_ALLOC_DEBUG ? 500 : 2000;
        StartGate gate;
        std::vector<std::thread> threads;
        for (int t = 0; t < threadCount; ++t) {
            threads.emplace_back([&] {
                gate.ArriveAndWait();
                for (int i = 0; i < iterations; ++i) {
                    semaphore.acquire();
                    const int now = active.fetch_add(1, std::memory_order_acq_rel) + 1;
                    CHECK(now <= permits);
                    critical.fetch_add(1, std::memory_order_relaxed);
                    active.fetch_sub(1, std::memory_order_acq_rel);
                    semaphore.release();
                    if ((i & 15) == 0) {
                        mt::ThisThread::yield();
                    }
                }
            });
        }
        gate.WaitReady(threadCount);
        gate.Release();
        for (std::thread& thread : threads) {
            thread.join();
        }
        CHECK(critical.load() == static_cast<long>(threadCount * iterations));
        CHECK(active.load() == 0);
        for (int p = 0; p < permits; ++p) {
            CHECK(semaphore.try_acquire());
        }
        CHECK(!semaphore.try_acquire());
    }

    // release(update) must saturate instead of wrapping the permit counter.
    {
        mt::Semaphore full(0xFFFFFFFFu);
        full.release();
        CHECK(full.try_acquire());
        CHECK(full.try_acquire());

        mt::Semaphore nearFull(0xFFFFFFFEu);
        nearFull.release(5);
        for (int i = 0; i < 5; ++i) {
            CHECK(nearFull.try_acquire());
        }
    }
}

void TestLatch() {
    {
        mt::Latch latch(3);
        CHECK(!latch.try_wait());
        latch.count_down(0);
        CHECK(!latch.try_wait());
        latch.count_down();
        CHECK(!latch.try_wait());
        latch.count_down(5);
        CHECK(latch.try_wait());
        latch.count_down();
        latch.count_down(2);
        CHECK(latch.try_wait());
        latch.wait();
        latch.arrive_and_wait();
        CHECK(latch.try_wait());
    }

    {
        const int threadCount = 4;
        mt::Latch latch(static_cast<Uint32>(threadCount));
        std::atomic<int> passed{0};
        StartGate gate;
        std::vector<std::thread> threads;
        for (int t = 0; t < threadCount; ++t) {
            threads.emplace_back([&] {
                gate.ArriveAndWait();
                latch.arrive_and_wait();
                passed.fetch_add(1, std::memory_order_release);
            });
        }
        gate.WaitReady(threadCount);
        gate.Release();
        for (std::thread& thread : threads) {
            thread.join();
        }
        CHECK(passed.load() == threadCount);
        CHECK(latch.try_wait());
    }

    {
        mt::Latch latch(2);
        std::atomic<int> ready{0};
        std::atomic<int> done{0};
        std::vector<std::thread> waiters;
        for (int t = 0; t < 3; ++t) {
            waiters.emplace_back([&] {
                ready.fetch_add(1, std::memory_order_release);
                latch.wait();
                done.fetch_add(1, std::memory_order_release);
            });
        }
        while (ready.load(std::memory_order_acquire) < 3) {
            std::this_thread::yield();
        }
        latch.count_down();
        for (int spin = 0; spin < 1000; ++spin) {
            std::this_thread::yield();
        }
        CHECK(done.load(std::memory_order_acquire) == 0);
        latch.count_down();
        for (std::thread& thread : waiters) {
            thread.join();
        }
        CHECK(done.load() == 3);
    }

    {
        mt::Latch latch(4);
        std::atomic<int> done{0};
        std::thread a([&] {
            latch.arrive_and_wait(2);
            done.fetch_add(1, std::memory_order_release);
        });
        std::thread b([&] {
            latch.arrive_and_wait(2);
            done.fetch_add(1, std::memory_order_release);
        });
        a.join();
        b.join();
        CHECK(done.load() == 2);
        CHECK(latch.try_wait());
    }

    // arrive_and_wait(0) must wait for the latch to open, like count_down(0)
    // followed by wait().
    {
        mt::Latch latch(1);
        std::atomic<int> entered{0};
        std::atomic<int> done{0};
        std::thread waiter([&] {
            entered.store(1, std::memory_order_release);
            latch.arrive_and_wait(0);
            done.store(1, std::memory_order_release);
        });
        while (entered.load(std::memory_order_acquire) == 0) {
            mt::ThisThread::yield();
        }
        mt::ThisThread::sleep_for(1000000ull);
        CHECK(done.load(std::memory_order_acquire) == 0);
        CHECK(!latch.try_wait());
        latch.count_down();
        waiter.join();
        CHECK(done.load(std::memory_order_acquire) == 1);
        CHECK(latch.try_wait());
    }
}

void TestBarrier() {
    {
        mt::Barrier single(1);
        single.arrive_and_wait();
        mt::Barrier clamped(0);
        clamped.arrive_and_wait();
    }
    {
        const int threadCount = 4;
        const int generations = FTL_ALLOC_DEBUG ? 200 : 800;
        mt::Barrier barrier(static_cast<Uint32>(threadCount));
        std::vector<int> slots(static_cast<Size>(threadCount), -1);
        StartGate gate;
        std::vector<std::thread> threads;
        for (int t = 0; t < threadCount; ++t) {
            threads.emplace_back([&, t] {
                gate.ArriveAndWait();
                for (int generation = 1; generation <= generations; ++generation) {
                    slots[static_cast<Size>(t)] = generation;
                    barrier.arrive_and_wait();
                    for (int i = 0; i < threadCount; ++i) {
                        CHECK(slots[static_cast<Size>(i)] == generation);
                    }
                    barrier.arrive_and_wait();
                }
            });
        }
        gate.WaitReady(threadCount);
        gate.Release();
        for (std::thread& thread : threads) {
            thread.join();
        }
        for (int i = 0; i < threadCount; ++i) {
            CHECK(slots[static_cast<Size>(i)] == generations);
        }
    }
}

void TestCallOnce() {
    {
        mt::OnceFlag flag;
        int calls = 0;
        mt::call_once(flag, [&] { ++calls; });
        mt::call_once(flag, [&] { ++calls; });
        CHECK(calls == 1);

        mt::OnceFlag flagWithArgs;
        int value = 0;
        mt::call_once(flagWithArgs, [](int* pointer) { *pointer = 42; }, &value);
        CHECK(value == 42);
        mt::call_once(flagWithArgs, [](int* pointer) { *pointer = 7; }, &value);
        CHECK(value == 42);
    }

    const int threadCount = 6;
    const int rounds = FTL_ALLOC_DEBUG ? 8 : 40;
    for (int round = 0; round < rounds; ++round) {
        mt::OnceFlag flag;
        std::atomic<int> functionCalls{0};
        std::atomic<int> functionDone{0};
        std::atomic<int> returned{0};
        StartGate gate;
        std::vector<std::thread> threads;
        for (int t = 0; t < threadCount; ++t) {
            threads.emplace_back([&] {
                gate.ArriveAndWait();
                mt::call_once(flag, [&] {
                    functionCalls.fetch_add(1, std::memory_order_relaxed);
                    mt::ThisThread::yield();
                    functionDone.store(1, std::memory_order_release);
                });
                CHECK(functionDone.load(std::memory_order_acquire) == 1);
                CHECK(functionCalls.load(std::memory_order_relaxed) == 1);
                returned.fetch_add(1, std::memory_order_release);
            });
        }
        gate.WaitReady(threadCount);
        gate.Release();
        for (std::thread& thread : threads) {
            thread.join();
        }
        CHECK(functionCalls.load() == 1);
        CHECK(returned.load() == threadCount);
    }
}

// ---------------------------------------------------------------------------
// Thread / ThisThread
// ---------------------------------------------------------------------------
void TestThread() {
    const mt::ThreadId mainId = mt::ThisThread::get_id();
    CHECK(mainId != 0);
    CHECK(mt::ThisThread::get_id() == mainId);
    CHECK(mt::ThisThread::hardware_concurrency() >= 1);
    CHECK(mt::Thread::hardware_concurrency() == mt::ThisThread::hardware_concurrency());
    mt::ThisThread::yield();
    const auto sleepStart = std::chrono::steady_clock::now();
    mt::ThisThread::sleep_for(1000000ull);
    const auto sleepEnd = std::chrono::steady_clock::now();
    CHECK(std::chrono::duration_cast<std::chrono::microseconds>(sleepEnd - sleepStart)
              .count() >= 500);

    {
        std::atomic<mt::ThreadId> observed{0};
        std::atomic<bool> done{false};
        mt::Thread thread([&] {
            observed.store(mt::ThisThread::get_id(), std::memory_order_release);
            done.store(true, std::memory_order_release);
        });
        CHECK(thread.joinable());
        const mt::ThreadId threadId = thread.get_id();
        CHECK(threadId != 0);
        CHECK(threadId != mainId);
        thread.join();
        CHECK(!thread.joinable());
        CHECK(thread.get_id() == 0);
        CHECK(done.load(std::memory_order_acquire));
        CHECK(observed.load(std::memory_order_acquire) == threadId);
        thread.join();
        CHECK(!thread.joinable());
    }

    {
        mt::Thread empty;
        CHECK(!empty.joinable());
        CHECK(empty.get_id() == 0);
        empty.join();
        empty.detach();
        CHECK(!empty.joinable());
    }

    {
        std::atomic<int> counter{0};
        mt::Thread first([&] { counter.fetch_add(1, std::memory_order_relaxed); });
        const mt::ThreadId firstId = first.get_id();
        mt::Thread moved(std::move(first));
        CHECK(!first.joinable());
        CHECK(first.get_id() == 0);
        CHECK(moved.joinable());
        CHECK(moved.get_id() == firstId);
        moved.join();
        CHECK(counter.load() == 1);

        std::atomic<bool> allowReplacement{false};
        mt::Thread target([&] { counter.fetch_add(10, std::memory_order_relaxed); });
        const mt::ThreadId targetOldId = target.get_id();
        CHECK(targetOldId != 0);
        mt::Thread replacement([&] {
            while (!allowReplacement.load(std::memory_order_acquire)) {
                mt::ThisThread::yield();
            }
            counter.fetch_add(100, std::memory_order_relaxed);
        });
        const mt::ThreadId replacementId = replacement.get_id();
        target = std::move(replacement);
        CHECK(counter.load() == 11);
        allowReplacement.store(true, std::memory_order_release);
        CHECK(target.joinable());
        CHECK(target.get_id() == replacementId);
        CHECK(!replacement.joinable());
        CHECK(replacement.get_id() == 0);
        target.join();
        CHECK(counter.load() == 111);
    }

    {
        std::atomic<int> done{0};
        {
            mt::Thread scoped([&] { done.store(1, std::memory_order_release); });
        }
        CHECK(done.load(std::memory_order_acquire) == 1);
    }

    {
        std::atomic<int> done{0};
        mt::Thread detached([&] {
            mt::ThisThread::sleep_for(200000ull);
            done.store(1, std::memory_order_release);
        });
        CHECK(detached.joinable());
        detached.detach();
        CHECK(!detached.joinable());
        CHECK(detached.get_id() == 0);
        while (done.load(std::memory_order_acquire) == 0) {
            std::this_thread::yield();
        }
        mt::ThisThread::sleep_for(1000000ull);
    }

    {
        std::atomic<mt::ThreadId> stdId{0};
        std::thread stdThread([&] {
            stdId.store(mt::ThisThread::get_id(), std::memory_order_release);
        });
        stdThread.join();
        CHECK(stdId.load() != 0);
        CHECK(stdId.load(std::memory_order_acquire) != mainId);
    }

    {
        const int count = FTL_ALLOC_DEBUG ? 16 : 80;
        std::atomic<Uint64> sum{0};
        mt::Thread worker;
        for (int i = 1; i <= count; ++i) {
            worker = mt::Thread([&, i] {
                sum.fetch_add(static_cast<Uint64>(i), std::memory_order_relaxed);
            });
        }
        worker.join();
        const Uint64 expected =
            static_cast<Uint64>(count) * static_cast<Uint64>(count + 1) / 2;
        CHECK(sum.load() == expected);
    }

    // A worker may inspect/join/detach its own Thread object, and destroying
    // it from inside the worker must detach instead of self-deadlocking.
    {
        std::atomic<mt::Thread*> slot{nullptr};
        std::atomic<bool> done{false};
        std::atomic<mt::ThreadId> observed{0};
        mt::Thread* raw = new mt::Thread([&] {
            while (slot.load(std::memory_order_acquire) == nullptr) {
                mt::ThisThread::yield();
            }
            mt::Thread* self = slot.load(std::memory_order_acquire);
            observed.store(mt::ThisThread::get_id(), std::memory_order_release);
            CHECK(self->joinable());
            self->join();
            CHECK(self->joinable());
            self->detach();
            CHECK(!self->joinable());
            CHECK(self->get_id() == 0);
            done.store(true, std::memory_order_release);
        });
        slot.store(raw, std::memory_order_release);
        while (!done.load(std::memory_order_acquire)) {
            mt::ThisThread::yield();
        }
        CHECK(observed.load(std::memory_order_acquire) != 0);
        delete raw;
    }
    {
        std::atomic<mt::Thread*> slot{nullptr};
        std::atomic<bool> done{false};
        mt::Thread* raw = new mt::Thread([&] {
            while (slot.load(std::memory_order_acquire) == nullptr) {
                mt::ThisThread::yield();
            }
            mt::Thread* self = slot.load(std::memory_order_acquire);
            delete self;
            done.store(true, std::memory_order_release);
        });
        slot.store(raw, std::memory_order_release);
        while (!done.load(std::memory_order_acquire)) {
            mt::ThisThread::yield();
        }
    }
}

// ---------------------------------------------------------------------------
// Allocator
// ---------------------------------------------------------------------------
struct ErrorCapture {
    std::atomic<int> Calls{0};
    std::atomic<int> LastCode{0};
    std::atomic<Size> LastRequested{0};
    std::atomic<int> LeakCalls{0};
    std::atomic<bool> SawLeak64{false};
    std::atomic<bool> SawLeak1M{false};

    void Reset() {
        Calls.store(0, std::memory_order_relaxed);
        LastCode.store(0, std::memory_order_relaxed);
        LastRequested.store(0, std::memory_order_relaxed);
        LeakCalls.store(0, std::memory_order_relaxed);
        SawLeak64.store(false, std::memory_order_relaxed);
        SawLeak1M.store(false, std::memory_order_relaxed);
    }
};

ErrorCapture gError;

void CaptureErrorHook(const ftl::AllocErrorInfo& info) {
    gError.Calls.fetch_add(1, std::memory_order_relaxed);
    gError.LastCode.store(static_cast<int>(info.Code), std::memory_order_relaxed);
    gError.LastRequested.store(info.Requested, std::memory_order_relaxed);
    if (info.Code == ftl::AllocErrorCode::Leak) {
        gError.LeakCalls.fetch_add(1, std::memory_order_relaxed);
        if (info.Requested == 64) {
            gError.SawLeak64.store(true, std::memory_order_relaxed);
        }
        if (info.Requested == (Size{1} << 20)) {
            gError.SawLeak1M.store(true, std::memory_order_relaxed);
        }
    }
}

void InstallCaptureHook() {
    gError.Reset();
    mt::set_alloc_error_hook(&CaptureErrorHook);
}

void TestAllocBasics() {
    CHECK(mt::usable_size(nullptr) == 0);
    CHECK(!mt::owns(nullptr));
    mt::dealloc(nullptr);

    void* zero = mt::alloc(0);
    CHECK(zero != nullptr);
    CHECK(mt::owns(zero));
    CHECK((reinterpret_cast<UintPtr>(zero) % mt::kAllocAlignment) == 0);
    mt::dealloc(zero);

    void* zeroZeroed = mt::alloc_zeroed(0);
    CHECK(zeroZeroed != nullptr);
    mt::dealloc(zeroZeroed);

    void* small = mt::alloc(100);
    CHECK(small != nullptr);
    CHECK(mt::owns(small));
    CHECK(mt::usable_size(small) >= 100);
    CHECK((reinterpret_cast<UintPtr>(small) % mt::kAllocAlignment) == 0);
    std::memset(small, 0x5A, 100);
    void* noOldSize = mt::realloc(small, 300);
    CHECK(noOldSize != nullptr);
    CHECK(mt::usable_size(noOldSize) >= 300);
    for (int i = 0; i < 100; ++i) {
        CHECK(static_cast<unsigned char*>(noOldSize)[i] == 0x5A);
    }
    void* shrunk = mt::realloc(noOldSize, 300, 50);
    CHECK(shrunk != nullptr);
    CHECK(mt::usable_size(shrunk) >= 50);
    for (int i = 0; i < 50; ++i) {
        CHECK(static_cast<unsigned char*>(shrunk)[i] == 0x5A);
    }
    CHECK(mt::realloc(shrunk, 50, 0) == nullptr);
    void* nullReallocGrow = mt::realloc(nullptr, 64);
    CHECK(nullReallocGrow != nullptr);
    mt::dealloc(nullReallocGrow);
    void* nullReallocZero = mt::realloc(nullptr, 0);
    CHECK(nullReallocZero != nullptr);
    mt::dealloc(nullReallocZero);
    void* inPlaceFromNull = mt::realloc_in_place(nullptr, 48);
    CHECK(inPlaceFromNull != nullptr);
    CHECK(mt::realloc_in_place(inPlaceFromNull, 0) == nullptr);
    CHECK(mt::realloc_in_place(nullptr, 0) == nullptr);

    // Every small size class boundary and every size up to kAllocMaxSmall.
    for (Size size = 0; size <= mt::kAllocMaxSmall + 17; ++size) {
        void* pointer = mt::alloc(size);
        CHECK(pointer != nullptr);
        CHECK(mt::owns(pointer));
        CHECK(mt::usable_size(pointer) >= size);
        CHECK((reinterpret_cast<UintPtr>(pointer) % mt::kAllocAlignment) == 0);
        if (size != 0) {
            FillPattern(static_cast<unsigned char*>(pointer), size,
                        static_cast<unsigned char>(size * 37u + 11u));
            CHECK(CheckPattern(static_cast<unsigned char*>(pointer), size,
                               static_cast<unsigned char>(size * 37u + 11u)));
        }
        mt::dealloc(pointer);
    }

    const Size largeSizes[] = {8193, 9000, 16384, 65535, 65536, 65537, 131072};
    for (Size size : largeSizes) {
        void* pointer = mt::alloc(size);
        CHECK(pointer != nullptr);
        CHECK(mt::owns(pointer));
        CHECK(mt::usable_size(pointer) >= size);
        CHECK((reinterpret_cast<UintPtr>(pointer) % mt::kAllocAlignment) == 0);
        FillPattern(static_cast<unsigned char*>(pointer), size, 0x7D);
        CHECK(CheckPattern(static_cast<unsigned char*>(pointer), size, 0x7D));
        mt::dealloc(pointer);
    }

#if !FTL_ALLOC_DEBUG
    // Invalid, interior and foreign pointers must not be dereferenced by
    // owns/usable_size (and invalid release frees become safe no-ops).
    {
        int stackValue = 0;
        CHECK(!mt::owns(&stackValue));
        CHECK(mt::usable_size(&stackValue) == 0);
        void* foreign = std::malloc(64);
        CHECK(foreign != nullptr);
        CHECK(!mt::owns(foreign));
        CHECK(mt::usable_size(foreign) == 0);
        std::free(foreign);

        unsigned char* valid = static_cast<unsigned char*>(mt::alloc(256));
        CHECK(valid != nullptr);
        CHECK(mt::owns(valid));
        CHECK(!mt::owns(valid + 1));
        CHECK(!mt::owns(valid + 16));
        CHECK(mt::usable_size(valid + 1) == 0);
        CHECK(mt::usable_size(valid + 16) == 0);
        void* uncarved = reinterpret_cast<void*>(
            reinterpret_cast<UintPtr>(valid) + (Size{1} << 30));
        CHECK(!mt::owns(uncarved));
        CHECK(mt::usable_size(uncarved) == 0);
        mt::dealloc(valid);
    }
    {
        const Size largeSize = Size{1} << 20;
        unsigned char* large =
            static_cast<unsigned char*>(mt::alloc(largeSize));
        CHECK(large != nullptr);
        CHECK(mt::owns(large));
        CHECK(mt::usable_size(large) >= largeSize);
        CHECK(!mt::owns(large + 16));
        CHECK(mt::usable_size(large + 16) == 0);
        CHECK(mt::realloc(large + 16, 1024) == nullptr);
        CHECK(mt::realloc_in_place(large + 16, 1024) == nullptr);
        mt::dealloc(large + 16);
        CHECK(mt::owns(large));
        mt::dealloc(large);
        CHECK(mt::validate());
    }
#endif

    // Zeroed allocations must clear reused dirty memory.
    const Size zeroedSizes[] = {1, 16, 17, 100, 4096, 8192, 9000, Size{1} << 20};
    for (Size size : zeroedSizes) {
        void* dirty = mt::alloc(size);
        CHECK(dirty != nullptr);
        std::memset(dirty, 0xA5, size);
        mt::dealloc(dirty);
        unsigned char* pointer = static_cast<unsigned char*>(mt::alloc_zeroed(size));
        CHECK(pointer != nullptr);
        CHECK(mt::owns(pointer));
        CHECK(mt::usable_size(pointer) >= size);
        for (Size i = 0; i < size; ++i) {
            if (pointer[i] != 0) {
                CHECK(pointer[i] == 0);
            }
        }
        mt::dealloc(pointer);
    }

    CHECK(mt::validate());
}

void TestAllocAligned() {
    const Size alignments[] = {
        1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2048,
        4096, 8192, 16384, 32768, 65536,
    };
    const Size sizes[] = {0, 1, 7, 16, 17, 64, 100, 1000, 4096, 8192, 8193, 70000};
    for (Size alignment : alignments) {
        for (Size size : sizes) {
            void* pointer = mt::alloc(size, alignment);
            CHECK(pointer != nullptr);
            CHECK((reinterpret_cast<UintPtr>(pointer) & (alignment - 1)) == 0);
            CHECK(mt::owns(pointer));
            CHECK(mt::usable_size(pointer) >= size);
            if (size != 0) {
                unsigned char seed = static_cast<unsigned char>(alignment + size);
                FillPattern(static_cast<unsigned char*>(pointer), size, seed);
                CHECK(CheckPattern(static_cast<unsigned char*>(pointer), size, seed));
            }
            mt::dealloc(pointer);
        }
        unsigned char* zeroed =
            static_cast<unsigned char*>(mt::alloc_zeroed(33, alignment));
        CHECK(zeroed != nullptr);
        CHECK((reinterpret_cast<UintPtr>(zeroed) & (alignment - 1)) == 0);
        for (Size i = 0; i < 33; ++i) {
            CHECK(zeroed[i] == 0);
        }
        mt::dealloc(zeroed);
    }
    CHECK(mt::validate());
}

void TestAllocReallocInPlace() {
    void* alignedZero = mt::alloc_zeroed(65, 64);
    CHECK(alignedZero != nullptr);
    CHECK((reinterpret_cast<UintPtr>(alignedZero) & 63) == 0);
    for (Size i = 0; i < 65; ++i) {
        CHECK(static_cast<unsigned char*>(alignedZero)[i] == 0);
    }
    mt::dealloc(alignedZero);

    const Size sizes[] = {1, 16, 17, 64, 100, 1000, 4096, 8192, 8193, Size{1} << 20};
    for (Size size : sizes) {
        unsigned char* original = static_cast<unsigned char*>(mt::alloc(size));
        CHECK(original != nullptr);
        CHECK(mt::usable_size(original) >= size);
        FillPattern(original, size, 0x31);
        const Size grownSize = size < 4096 ? size * 2 + 13 : size + (size / 2);
        unsigned char* grown =
            static_cast<unsigned char*>(mt::realloc(original, size, grownSize));
        CHECK(grown != nullptr);
        CHECK(mt::usable_size(grown) >= grownSize);
        CHECK(mt::owns(grown));
        CHECK((reinterpret_cast<UintPtr>(grown) % mt::kAllocAlignment) == 0);
        CHECK(CheckPattern(grown, size, 0x31));
        FillPattern(grown, grownSize, 0x62);
        const Size shrunkSize = grownSize > 32 ? grownSize / 3 : 1;
        unsigned char* shrunk =
            static_cast<unsigned char*>(mt::realloc(grown, grownSize, shrunkSize));
        CHECK(shrunk != nullptr);
        CHECK(mt::usable_size(shrunk) >= shrunkSize);
        CHECK(CheckPattern(shrunk, shrunkSize, 0x62));
        FillPattern(shrunk, shrunkSize, 0x93);
        CHECK(CheckPattern(shrunk, shrunkSize, 0x93));
        mt::dealloc(shrunk);
    }

    // Aligned small allocation keeps alignment across realloc.
    {
        unsigned char* pointer =
            static_cast<unsigned char*>(mt::alloc(100, 64));
        CHECK(pointer != nullptr);
        CHECK((reinterpret_cast<UintPtr>(pointer) & 63) == 0);
        FillPattern(pointer, 100, 0x17);
        unsigned char* grown =
            static_cast<unsigned char*>(mt::realloc(pointer, 100, 5000));
        CHECK(grown != nullptr);
        CHECK((reinterpret_cast<UintPtr>(grown) & 63) == 0);
        CHECK(CheckPattern(grown, 100, 0x17));
        mt::dealloc(grown);
    }

    // Large allocation grows via mremap (or fallback) and preserves data.
    {
        const Size oldSize = Size{1} << 20;
        unsigned char* pointer = static_cast<unsigned char*>(mt::alloc(oldSize));
        CHECK(pointer != nullptr);
        FillPattern(pointer, oldSize, 0x41);
        const Size hugeSize = Size{8} << 20;
        unsigned char* grown =
            static_cast<unsigned char*>(mt::realloc(pointer, oldSize, hugeSize));
        CHECK(grown != nullptr);
        CHECK(mt::usable_size(grown) >= hugeSize);
        CHECK(mt::owns(grown));
        CHECK(CheckPattern(grown, oldSize, 0x41));
        FillPattern(grown, 65536, 0xC4);
        CHECK(CheckPattern(grown, 65536, 0xC4));
        mt::dealloc(grown);
    }

    // Aligned large allocation also preserves alignment and data.
    {
        const Size alignment = 65536;
        const Size oldSize = 200000;
        unsigned char* pointer =
            static_cast<unsigned char*>(mt::alloc(oldSize, alignment));
        CHECK(pointer != nullptr);
        CHECK((reinterpret_cast<UintPtr>(pointer) & (alignment - 1)) == 0);
        FillPattern(pointer, oldSize, 0x59);
        const Size newSize = Size{4} << 20;
        unsigned char* grown = static_cast<unsigned char*>(
            mt::realloc(pointer, oldSize, newSize));
        CHECK(grown != nullptr);
        CHECK((reinterpret_cast<UintPtr>(grown) & (alignment - 1)) == 0);
        CHECK(mt::usable_size(grown) >= newSize);
        CHECK(CheckPattern(grown, oldSize, 0x59));
        mt::dealloc(grown);
    }

    // realloc_in_place: small shrink/same capacity, refuse grow beyond block.
    {
        unsigned char* small = static_cast<unsigned char*>(mt::alloc(64));
        CHECK(small != nullptr);
        FillPattern(small, 64, 0x2A);
        CHECK(mt::realloc_in_place(small, 64) == small);
        CHECK(mt::realloc_in_place(small, 32) == small);
        CHECK(CheckPattern(small, 32, 0x2A));
        CHECK(mt::realloc_in_place(small, 64) == small);
        CHECK(CheckPattern(small, 32, 0x2A));
        CHECK(mt::realloc_in_place(small, 128) == nullptr);
        CHECK(CheckPattern(small, 32, 0x2A));
        mt::dealloc(small);
    }

    // realloc_in_place: large within reserved region, and optional growth.
    {
        const Size size = Size{1} << 20;
        unsigned char* pointer = static_cast<unsigned char*>(mt::alloc(size));
        CHECK(pointer != nullptr);
        FillPattern(pointer, size, 0x37);
        CHECK(mt::realloc_in_place(pointer, size) == pointer);
        CHECK(mt::realloc_in_place(pointer, size / 2) == pointer);
        CHECK(CheckPattern(pointer, size / 2, 0x37));
        CHECK(mt::usable_size(pointer) >= size / 2);
        unsigned char* grownInPlace =
            static_cast<unsigned char*>(mt::realloc_in_place(pointer, size + 4096));
        CHECK(grownInPlace == pointer);
        CHECK(mt::usable_size(grownInPlace) >= size + 4096);
        CHECK(CheckPattern(grownInPlace, size / 2, 0x37));
        FillPattern(grownInPlace, size + 4096, 0x48);
        CHECK(CheckPattern(grownInPlace, size + 4096, 0x48));

        const Size oversize = Size{16} << 20;
        unsigned char* result = static_cast<unsigned char*>(
            mt::realloc_in_place(grownInPlace, oversize));
        if (result != nullptr) {
            CHECK(result == grownInPlace);
            CHECK(mt::usable_size(result) >= oversize);
            CHECK(CheckPattern(result, size + 4096, 0x48));
            mt::dealloc(result);
        } else {
            CHECK(CheckPattern(grownInPlace, size + 4096, 0x48));
            mt::dealloc(grownInPlace);
        }
    }

    CHECK(mt::validate());
}

void TestAllocLarge() {
    const Size sizes[] = {
        8193, 16384, 131072, Size{1} << 20, Size{2} << 20,
        Size{3} << 20, Size{4} << 20,
    };
    for (Size size : sizes) {
        unsigned char* pointer = static_cast<unsigned char*>(mt::alloc(size));
        CHECK(pointer != nullptr);
        CHECK(mt::owns(pointer));
        CHECK(mt::usable_size(pointer) >= size);
        CHECK((reinterpret_cast<UintPtr>(pointer) % mt::kAllocAlignment) == 0);
        const unsigned char seed = static_cast<unsigned char>(size >> 10);
        FillPattern(pointer, size, seed);
        CHECK(CheckPattern(pointer, size, seed));
        mt::dealloc(pointer);
    }

    // Several large blocks live at once, freed out of order.
    const Size blockSize = Size{1} << 20;
    const int blockCount = 4;
    void* blocks[blockCount];
    for (int i = 0; i < blockCount; ++i) {
        blocks[i] = mt::alloc(blockSize);
        CHECK(blocks[i] != nullptr);
        FillPattern(static_cast<unsigned char*>(blocks[i]), blockSize,
                    static_cast<unsigned char>(0x10 + i));
    }
    for (int i = 0; i < blockCount; ++i) {
        CHECK(CheckPattern(static_cast<unsigned char*>(blocks[i]), blockSize,
                           static_cast<unsigned char>(0x10 + i)));
    }
    for (int i = blockCount - 1; i >= 0; --i) {
        mt::dealloc(blocks[i]);
    }

    // Reuse of large mappings must not expose stale contents.
    unsigned char* first = static_cast<unsigned char*>(mt::alloc(blockSize));
    CHECK(first != nullptr);
    FillPattern(first, blockSize, 0xAA);
    mt::dealloc(first);
    unsigned char* second = static_cast<unsigned char*>(mt::alloc(blockSize));
    CHECK(second != nullptr);
    FillPattern(second, blockSize, 0x55);
    CHECK(CheckPattern(second, blockSize, 0x55));
    mt::dealloc(second);

    CHECK(mt::validate());
}

void TestAllocHooksAndOOM() {
    InstallCaptureHook();

    CHECK(mt::alloc(64, 3) == nullptr);
    CHECK(gError.Calls.load() >= 1);
    CHECK(gError.LastCode.load() == static_cast<int>(ftl::AllocErrorCode::BadArgument));
    gError.Reset();

    CHECK(mt::alloc(64, 0) == nullptr);
    CHECK(gError.Calls.load() >= 1);
    CHECK(gError.LastCode.load() == static_cast<int>(ftl::AllocErrorCode::BadArgument));
    gError.Reset();

    CHECK(mt::alloc_zeroed(64, 3) == nullptr);
    CHECK(gError.Calls.load() >= 1);
    CHECK(gError.LastCode.load() == static_cast<int>(ftl::AllocErrorCode::BadArgument));
    gError.Reset();

    CHECK(mt::alloc(ftl::SizeMax) == nullptr);
    CHECK(gError.Calls.load() >= 1);
    CHECK(gError.LastCode.load() == static_cast<int>(ftl::AllocErrorCode::OutOfMemory));
    gError.Reset();

    CHECK(mt::alloc(ftl::SizeMax - 1) == nullptr);
    CHECK(gError.Calls.load() >= 1);
    CHECK(gError.LastCode.load() == static_cast<int>(ftl::AllocErrorCode::OutOfMemory));
    gError.Reset();

    CHECK(mt::alloc_zeroed(ftl::SizeMax) == nullptr);
    CHECK(gError.Calls.load() >= 1);
    CHECK(gError.LastCode.load() == static_cast<int>(ftl::AllocErrorCode::OutOfMemory));
    gError.Reset();

    CHECK(mt::realloc(nullptr, ftl::SizeMax) == nullptr);
    CHECK(gError.Calls.load() >= 1);
    CHECK(gError.LastCode.load() == static_cast<int>(ftl::AllocErrorCode::OutOfMemory));
    gError.Reset();

    unsigned char* small = static_cast<unsigned char*>(mt::alloc(128));
    CHECK(small != nullptr);
    FillPattern(small, 128, 0x19);
    gError.Reset();
    CHECK(mt::realloc(small, 128, ftl::SizeMax) == nullptr);
    CHECK(gError.Calls.load() >= 1);
    CHECK(gError.LastCode.load() == static_cast<int>(ftl::AllocErrorCode::OutOfMemory));
    CHECK(CheckPattern(small, 128, 0x19));
    gError.Reset();
    CHECK(mt::realloc_in_place(small, ftl::SizeMax) == nullptr);
    CHECK(CheckPattern(small, 128, 0x19));
    mt::dealloc(small);

    const Size largeSize = Size{1} << 20;
    unsigned char* large = static_cast<unsigned char*>(mt::alloc(largeSize));
    CHECK(large != nullptr);
    FillPattern(large, 4096, 0x77);
    gError.Reset();
    CHECK(mt::realloc(large, largeSize, ftl::SizeMax) == nullptr);
    CHECK(gError.Calls.load() >= 1);
    CHECK(gError.LastCode.load() == static_cast<int>(ftl::AllocErrorCode::OutOfMemory));
    CHECK(CheckPattern(large, 4096, 0x77));
    gError.Reset();
    CHECK(mt::realloc_in_place(large, ftl::SizeMax) == nullptr);
    CHECK(gError.Calls.load() >= 1);
    CHECK(gError.LastCode.load() == static_cast<int>(ftl::AllocErrorCode::OutOfMemory));
    CHECK(CheckPattern(large, 4096, 0x77));
    mt::dealloc(large);

    // OOM from a worker thread also reaches the hook.
    {
        gError.Reset();
        std::atomic<int> result{-1};
        std::thread worker([&] {
            result.store(mt::alloc(ftl::SizeMax) == nullptr ? 1 : 0,
                         std::memory_order_release);
        });
        worker.join();
        CHECK(result.load(std::memory_order_acquire) == 1);
        CHECK(gError.Calls.load() >= 1);
        CHECK(gError.LastCode.load() ==
              static_cast<int>(ftl::AllocErrorCode::OutOfMemory));
    }

    mt::set_alloc_error_hook(nullptr);
    CHECK(mt::validate());
}

void TestAllocCrossThread() {
    struct Item {
        void* Pointer;
        Size Bytes;
        Size Alignment;
        unsigned char Seed;
    };

    const Size sizes[] = {1, 16, 64, 100, 1000, 4096, 8192, 8193, 70000,
                          Size{1} << 20};
    const Size alignments[] = {16, 16, 16, 16, 64, 16, 16, 64, 16, 16};

    // Main allocates, worker verifies and frees.
    {
        std::vector<Item> items;
        for (Size i = 0; i < 10; ++i) {
            void* pointer = mt::alloc(sizes[i], alignments[i]);
            CHECK(pointer != nullptr);
            CHECK((reinterpret_cast<UintPtr>(pointer) & (alignments[i] - 1)) == 0);
            const unsigned char seed = static_cast<unsigned char>(0x20 + i * 7);
            if (i < 8) {
                FillPattern(static_cast<unsigned char*>(pointer), sizes[i], seed);
            } else {
                unsigned char* bytes = static_cast<unsigned char*>(pointer);
                for (Size j = 0; j < 256; ++j) {
                    bytes[j] = static_cast<unsigned char>(seed + j);
                    bytes[sizes[i] - 256 + j] =
                        static_cast<unsigned char>(seed + j * 3u);
                }
            }
            items.push_back(Item{pointer, sizes[i], alignments[i], seed});
        }
        std::atomic<int> workerOk{0};
        std::thread worker([&] {
            for (Size i = 0; i < items.size(); ++i) {
                Item& item = items[i];
                CHECK(mt::owns(item.Pointer));
                CHECK(mt::usable_size(item.Pointer) >= item.Bytes);
                CHECK((reinterpret_cast<UintPtr>(item.Pointer) &
                       (item.Alignment - 1)) == 0);
                if (i < 8) {
                    CHECK(CheckPattern(static_cast<unsigned char*>(item.Pointer),
                                       item.Bytes, item.Seed));
                } else {
                    unsigned char* bytes = static_cast<unsigned char*>(item.Pointer);
                    for (Size j = 0; j < 256; ++j) {
                        CHECK(bytes[j] ==
                              static_cast<unsigned char>(item.Seed + j));
                        CHECK(bytes[item.Bytes - 256 + j] ==
                              static_cast<unsigned char>(item.Seed + j * 3u));
                    }
                }
                mt::dealloc(item.Pointer);
            }
            workerOk.store(1, std::memory_order_release);
        });
        worker.join();
        CHECK(workerOk.load() == 1);
    }

    // Worker allocates, main verifies and frees.
    {
        std::vector<Item> items(10);
        std::thread worker([&] {
            for (Size i = 0; i < 10; ++i) {
                void* pointer = mt::alloc(sizes[i], alignments[i]);
                CHECK(pointer != nullptr);
                CHECK((reinterpret_cast<UintPtr>(pointer) &
                       (alignments[i] - 1)) == 0);
                const unsigned char seed =
                    static_cast<unsigned char>(0x61 + i * 5);
                if (i < 8) {
                    FillPattern(static_cast<unsigned char*>(pointer), sizes[i], seed);
                } else {
                    unsigned char* bytes = static_cast<unsigned char*>(pointer);
                    for (Size j = 0; j < 256; ++j) {
                        bytes[j] = static_cast<unsigned char>(seed + j);
                        bytes[sizes[i] - 256 + j] =
                            static_cast<unsigned char>(seed + j * 3u);
                    }
                }
                items[i] = Item{pointer, sizes[i], alignments[i], seed};
            }
        });
        worker.join();
        for (Size i = 0; i < items.size(); ++i) {
            const Item& item = items[i];
            CHECK(mt::owns(item.Pointer));
            CHECK(mt::usable_size(item.Pointer) >= item.Bytes);
            CHECK((reinterpret_cast<UintPtr>(item.Pointer) &
                   (item.Alignment - 1)) == 0);
            if (i < 8) {
                CHECK(CheckPattern(static_cast<unsigned char*>(item.Pointer),
                                   item.Bytes, item.Seed));
            } else {
                unsigned char* bytes = static_cast<unsigned char*>(item.Pointer);
                for (Size j = 0; j < 256; ++j) {
                    CHECK(bytes[j] == static_cast<unsigned char>(item.Seed + j));
                    CHECK(bytes[item.Bytes - 256 + j] ==
                          static_cast<unsigned char>(item.Seed + j * 3u));
                }
            }
            mt::dealloc(item.Pointer);
        }
    }

    CHECK(mt::validate());
}

void TestAllocThreadExit() {
#if FTL_ALLOC_DEBUG
    const int threadCount = 8;
    const int iterations = 12;
    const int leaveBlocks = 8;
#else
    const int threadCount = 128;
    const int iterations = 150;
    const int leaveBlocks = 128;
#endif
    std::atomic<int> ready{0};
    std::atomic<int> completed{0};
    std::vector<std::thread> threads;
    threads.reserve(static_cast<Size>(threadCount));
    for (int t = 0; t < threadCount; ++t) {
        threads.emplace_back([&, t] {
            ready.fetch_add(1, std::memory_order_release);
            unsigned state = static_cast<unsigned>(t * 2654435761u + 17u);
            auto next = [&state]() {
                state = state * 1664525u + 1013904223u;
                return state;
            };
            for (int i = 0; i < iterations; ++i) {
                Size size;
                const unsigned pick = next() % 100;
                if (pick < 55) {
                    size = next() % 256;
                } else if (pick < 85) {
                    size = 257 + next() % 4096;
                } else if (pick < 98) {
                    size = 4097 + next() % 30000;
                } else {
                    size = 65536;
                }
                unsigned char* pointer = static_cast<unsigned char*>(mt::alloc(size));
                CHECK(pointer != nullptr);
                const unsigned char seed = static_cast<unsigned char>(next());
                FillPattern(pointer, size, seed);
                CHECK(CheckPattern(pointer, size, seed));
                mt::dealloc(pointer);
            }
            // Leave freed blocks in the thread cache so exit flushes them.
            void* kept[leaveBlocks];
            for (int i = 0; i < leaveBlocks; ++i) {
                kept[i] = mt::alloc(64);
                CHECK(kept[i] != nullptr);
                FillPattern(static_cast<unsigned char*>(kept[i]), 64,
                            static_cast<unsigned char>(0x33 + i));
            }
            for (int i = 0; i < leaveBlocks; ++i) {
                CHECK(CheckPattern(static_cast<unsigned char*>(kept[i]), 64,
                                   static_cast<unsigned char>(0x33 + i)));
                mt::dealloc(kept[i]);
            }
            // Leave a cached large mapping for thread exit as well.
            void* large = mt::alloc(65536);
            CHECK(large != nullptr);
            std::memset(large, 0x44, 64);
            mt::dealloc(large);
            completed.fetch_add(1, std::memory_order_release);
        });
    }
    while (ready.load(std::memory_order_acquire) < threadCount) {
        std::this_thread::yield();
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    CHECK(completed.load() == threadCount);

    // Allocator still works after many cache flushes.
    for (Size size = 0; size <= 8192; size += 61) {
        unsigned char* pointer = static_cast<unsigned char*>(mt::alloc(size));
        CHECK(pointer != nullptr);
        CHECK(mt::owns(pointer));
        if (size != 0) {
            FillPattern(pointer, size, 0x66);
            CHECK(CheckPattern(pointer, size, 0x66));
        }
        mt::dealloc(pointer);
    }
    CHECK(mt::validate());
}

void TestAllocStress() {
#if FTL_ALLOC_DEBUG
    const int threadCount = 4;
    const int iterations = 1200;
#else
    const int threadCount = 6;
    const int iterations = 20000;
#endif
    struct Item {
        unsigned char* Pointer;
        Size Bytes;
        unsigned char Seed;
    };
    std::atomic<int> failures{0};
    StartGate gate;
    std::vector<std::thread> threads;
    for (int t = 0; t < threadCount; ++t) {
        threads.emplace_back([&, t] {
            unsigned state = static_cast<unsigned>(t * 0x9E3779B9u + 0x12345u);
            auto next = [&state]() {
                state = state * 1664525u + 1013904223u;
                return state;
            };
            std::vector<Item> items;
            items.reserve(48);
            gate.ArriveAndWait();
            for (int i = 0; i < iterations; ++i) {
                const unsigned operation = next() % 100;
                if (operation < 45 || items.empty()) {
                    const unsigned pick = next() % 100;
                    Size size;
                    if (pick < 60) {
                        size = next() % 257;
                    } else if (pick < 88) {
                        size = 257 + next() % 7936;
                    } else {
                        size = 8193 + next() % 24576;
                    }
                    unsigned char* pointer =
                        static_cast<unsigned char*>(mt::alloc(size));
                    CHECK(pointer != nullptr);
                    const unsigned char seed = static_cast<unsigned char>(next());
                    FillPattern(pointer, size, seed);
                    if (items.size() < 48) {
                        items.push_back(Item{pointer, size, seed});
                    } else {
                        CHECK(mt::owns(pointer));
                        mt::dealloc(pointer);
                    }
                } else if (operation < 70) {
                    const Size index = next() % items.size();
                    Item item = items[static_cast<Size>(index)];
                    CHECK(CheckPattern(item.Pointer, item.Bytes, item.Seed));
                    CHECK(mt::owns(item.Pointer));
                    mt::dealloc(item.Pointer);
                    items[static_cast<Size>(index)] = items.back();
                    items.pop_back();
                } else if (operation < 95) {
                    const Size index = next() % items.size();
                    Item& item = items[static_cast<Size>(index)];
                    CHECK(CheckPattern(item.Pointer, item.Bytes, item.Seed));
                    Size newSize;
                    const unsigned pick = next() % 100;
                    if (pick < 55) {
                        newSize = 1 + next() % 300;
                    } else if (pick < 90) {
                        newSize = 1 + next() % 9000;
                    } else {
                        newSize = 8193 + next() % 20000;
                    }
                    unsigned char* resized = static_cast<unsigned char*>(
                        mt::realloc(item.Pointer, item.Bytes, newSize));
                    CHECK(resized != nullptr);
                    const Size preserved =
                        item.Bytes < newSize ? item.Bytes : newSize;
                    CHECK(CheckPattern(resized, preserved, item.Seed));
                    CHECK(mt::owns(resized));
                    item.Pointer = resized;
                    item.Bytes = newSize;
                    item.Seed = static_cast<unsigned char>(next());
                    FillPattern(item.Pointer, item.Bytes, item.Seed);
                } else {
                    const Size index = next() % items.size();
                    Item& item = items[static_cast<Size>(index)];
                    CHECK(CheckPattern(item.Pointer, item.Bytes, item.Seed));
                    const Size newSize = next() % 9000;
                    if (newSize == 0) {
                        continue;
                    }
                    unsigned char* resized = static_cast<unsigned char*>(
                        mt::realloc_in_place(item.Pointer, newSize));
                    if (resized != nullptr) {
                        CHECK(resized == item.Pointer);
                        const Size preserved =
                            item.Bytes < newSize ? item.Bytes : newSize;
                        CHECK(CheckPattern(resized, preserved, item.Seed));
                        item.Bytes = newSize;
                        item.Seed = static_cast<unsigned char>(next());
                        FillPattern(item.Pointer, item.Bytes, item.Seed);
                    }
                }
            }
            for (const Item& item : items) {
                CHECK(CheckPattern(item.Pointer, item.Bytes, item.Seed));
                mt::dealloc(item.Pointer);
            }
            CHECK(mt::validate());
        });
    }
    gate.WaitReady(threadCount);
    gate.Release();
    for (std::thread& thread : threads) {
        thread.join();
    }
    CHECK(failures.load() == 0);
    CHECK(mt::validate());
}

void TestAllocCrossThreadStress() {
#if FTL_ALLOC_DEBUG
    const int producerCount = 2;
    const int consumerCount = 2;
    const int perProducer = 250;
#else
    const int producerCount = 2;
    const int consumerCount = 2;
    const int perProducer = 3000;
#endif
    struct Queued {
        unsigned char* Pointer;
        Size Bytes;
        unsigned char Seed;
    };
    std::mutex mutex;
    std::condition_variable cv;
    std::deque<Queued> queue;
    bool productionDone = false;
    std::atomic<int> consumed{0};
    StartGate gate;
    std::vector<std::thread> producers;
    for (int p = 0; p < producerCount; ++p) {
        producers.emplace_back([&, p] {
            unsigned state = static_cast<unsigned>(p * 7919u + 0x4321u);
            auto next = [&state]() {
                state = state * 1664525u + 1013904223u;
                return state;
            };
            gate.ArriveAndWait();
            for (int i = 0; i < perProducer; ++i) {
                Size size;
                const unsigned pick = next() % 100;
                if (pick < 65) {
                    size = next() % 256;
                } else if (pick < 92) {
                    size = 257 + next() % 8000;
                } else {
                    size = 8193 + next() % 50000;
                }
                unsigned char* pointer =
                    static_cast<unsigned char*>(mt::alloc(size));
                CHECK(pointer != nullptr);
                const unsigned char seed = static_cast<unsigned char>(next());
                FillPattern(pointer, size, seed);
                {
                    std::lock_guard<std::mutex> lock(mutex);
                    queue.push_back(Queued{pointer, size, seed});
                }
                cv.notify_one();
            }
        });
    }
    std::vector<std::thread> consumers;
    const int total = producerCount * perProducer;
    for (int c = 0; c < consumerCount; ++c) {
        consumers.emplace_back([&] {
            gate.ArriveAndWait();
            for (;;) {
                Queued item{};
                {
                    std::unique_lock<std::mutex> lock(mutex);
                    cv.wait(lock, [&] { return !queue.empty() || productionDone; });
                    if (queue.empty()) {
                        break;
                    }
                    item = queue.front();
                    queue.pop_front();
                }
                CHECK(mt::owns(item.Pointer));
                CHECK(CheckPattern(item.Pointer, item.Bytes, item.Seed));
                mt::dealloc(item.Pointer);
                consumed.fetch_add(1, std::memory_order_release);
            }
        });
    }
    gate.WaitReady(producerCount + consumerCount);
    gate.Release();
    for (std::thread& thread : producers) {
        thread.join();
    }
    {
        std::lock_guard<std::mutex> lock(mutex);
        productionDone = true;
    }
    cv.notify_all();
    for (std::thread& thread : consumers) {
        thread.join();
    }
    CHECK(consumed.load() == total);
    CHECK(queue.empty());
    CHECK(mt::validate());
}

void TestAllocLargeThreads() {
#if FTL_ALLOC_DEBUG
    const int threadCount = 2;
    const int iterations = 6;
#else
    const int threadCount = 4;
    const int iterations = 48;
#endif
    const Size sizes[] = {Size{1} << 20, Size{2} << 20, Size{3} << 20,
                          Size{4} << 20};
    StartGate gate;
    std::vector<std::thread> threads;
    for (int t = 0; t < threadCount; ++t) {
        threads.emplace_back([&, t] {
            gate.ArriveAndWait();
            for (int i = 0; i < iterations; ++i) {
                const Size size = sizes[(t + i) % 4];
                unsigned char* pointer = static_cast<unsigned char*>(mt::alloc(size));
                CHECK(pointer != nullptr);
                CHECK(mt::owns(pointer));
                CHECK(mt::usable_size(pointer) >= size);
                const unsigned char seed =
                    static_cast<unsigned char>(0x11 + t * 13 + i * 7);
                FillPattern(pointer, 128, seed);
                FillPattern(pointer + size / 2, 128,
                            static_cast<unsigned char>(seed + 1));
                FillPattern(pointer + size - 128, 128,
                            static_cast<unsigned char>(seed + 2));
                CHECK(CheckPattern(pointer, 128, seed));
                CHECK(CheckPattern(pointer + size / 2, 128,
                                   static_cast<unsigned char>(seed + 1)));
                CHECK(CheckPattern(pointer + size - 128, 128,
                                   static_cast<unsigned char>(seed + 2)));
                mt::dealloc(pointer);
            }
        });
    }
    gate.WaitReady(threadCount);
    gate.Release();
    for (std::thread& thread : threads) {
        thread.join();
    }

    // Cross-thread large allocations in both directions.
    const Size largeSize = Size{2} << 20;
    unsigned char* producerBlock =
        static_cast<unsigned char*>(mt::alloc(largeSize));
    CHECK(producerBlock != nullptr);
    FillPattern(producerBlock, 256, 0x71);
    FillPattern(producerBlock + largeSize - 256, 256, 0x72);
    std::thread consumer([&] {
        CHECK(CheckPattern(producerBlock, 256, 0x71));
        CHECK(CheckPattern(producerBlock + largeSize - 256, 256, 0x72));
        mt::dealloc(producerBlock);
    });
    consumer.join();

    unsigned char* workerBlock = nullptr;
    std::thread producer([&] {
        workerBlock = static_cast<unsigned char*>(mt::alloc(largeSize));
        CHECK(workerBlock != nullptr);
        FillPattern(workerBlock, 256, 0x81);
        FillPattern(workerBlock + largeSize - 256, 256, 0x82);
    });
    producer.join();
    CHECK(CheckPattern(workerBlock, 256, 0x81));
    CHECK(CheckPattern(workerBlock + largeSize - 256, 256, 0x82));
    mt::dealloc(workerBlock);

    CHECK(mt::validate());
}

void TestLateTlsAllocatorDestruction() {
    struct LateTlsUser {
        std::atomic<int>* Ran;
        ~LateTlsUser() noexcept {
            unsigned char* small = static_cast<unsigned char*>(mt::alloc(256));
            if (small != nullptr) {
                small[0] = 0x5A;
                mt::dealloc(small);
            }
            unsigned char* large = static_cast<unsigned char*>(mt::alloc(Size{1} << 20));
            if (large != nullptr) {
                large[0] = 0xA5;
                mt::dealloc(large);
            }
            Ran->fetch_add(1, std::memory_order_release);
        }
    };
    std::atomic<int> ran{0};
    const int threadCount = 4;
    StartGate gate;
    std::vector<std::thread> workers;
    for (int t = 0; t < threadCount; ++t) {
        workers.emplace_back([&] {
            static thread_local LateTlsUser user{&ran};
            (void)&user;
            gate.ArriveAndWait();
            void* touched = mt::alloc(128);
            CHECK(touched != nullptr);
            mt::dealloc(touched);
        });
    }
    gate.WaitReady(threadCount);
    gate.Release();
    for (std::thread& worker : workers) {
        worker.join();
    }
    CHECK(ran.load(std::memory_order_acquire) == threadCount);
    CHECK(mt::validate());
}

#if FTL_ALLOC_DEBUG
void TestDebugDiagnostics() {
    InstallCaptureHook();

    // Small double free.
    {
        void* pointer = mt::alloc(32);
        CHECK(pointer != nullptr);
        mt::dealloc(pointer);
        gError.Reset();
        mt::dealloc(pointer);
        CHECK(gError.Calls.load() >= 1);
        CHECK(gError.LastCode.load() == static_cast<int>(ftl::AllocErrorCode::DoubleFree));
        CHECK(mt::validate());
    }

    // Large double free (within recent freed-address memory).
    {
        void* pointer = mt::alloc(Size{1} << 20);
        CHECK(pointer != nullptr);
        mt::dealloc(pointer);
        gError.Reset();
        mt::dealloc(pointer);
        CHECK(gError.Calls.load() >= 1);
        CHECK(gError.LastCode.load() == static_cast<int>(ftl::AllocErrorCode::DoubleFree));
        CHECK(mt::validate());
    }

    // Small canary corruption detected by validate and dealloc.
    {
        unsigned char* pointer = static_cast<unsigned char*>(mt::alloc(32));
        CHECK(pointer != nullptr);
        pointer[32] = 0xAB;
        gError.Reset();
        CHECK(!mt::validate());
        CHECK(gError.Calls.load() >= 1);
        CHECK(gError.LastCode.load() ==
              static_cast<int>(ftl::AllocErrorCode::BufferOverflow));
        gError.Reset();
        mt::dealloc(pointer);
        CHECK(gError.Calls.load() >= 1);
        CHECK(gError.LastCode.load() ==
              static_cast<int>(ftl::AllocErrorCode::BufferOverflow));
        CHECK(mt::validate());
    }

    // Large canary corruption detected by validate and dealloc.
    {
        const Size size = Size{1} << 20;
        unsigned char* pointer = static_cast<unsigned char*>(mt::alloc(size));
        CHECK(pointer != nullptr);
        pointer[size] = 0xCD;
        gError.Reset();
        CHECK(!mt::validate());
        CHECK(gError.Calls.load() >= 1);
        CHECK(gError.LastCode.load() ==
              static_cast<int>(ftl::AllocErrorCode::BufferOverflow));
        gError.Reset();
        mt::dealloc(pointer);
        CHECK(gError.Calls.load() >= 1);
        CHECK(gError.LastCode.load() ==
              static_cast<int>(ftl::AllocErrorCode::BufferOverflow));
        CHECK(mt::validate());
    }

    // Leak reporting.
    {
        void* smallLeak = mt::alloc(64);
        void* largeLeak = mt::alloc(Size{1} << 20);
        CHECK(smallLeak != nullptr);
        CHECK(largeLeak != nullptr);
        gError.Reset();
        mt::report_leaks();
        CHECK(gError.LeakCalls.load() >= 2);
        CHECK(gError.SawLeak64.load());
        CHECK(gError.SawLeak1M.load());
        mt::dealloc(smallLeak);
        mt::dealloc(largeLeak);
        gError.Reset();
        mt::report_leaks();
        CHECK(gError.LeakCalls.load() == 0);
        CHECK(mt::validate());
    }

    mt::set_alloc_error_hook(nullptr);
    CHECK(mt::validate());
}
#else
void TestReleaseDiagnostics() {
    void* pointer = mt::alloc(256);
    CHECK(pointer != nullptr);
    CHECK(mt::validate());
    mt::report_leaks();
    CHECK(mt::validate());
    mt::dealloc(pointer);
    CHECK(mt::validate());
}
#endif

} // namespace

int main() {
    std::printf("ftl::mt tests (FTL_ALLOC_DEBUG=%d)\n", FTL_ALLOC_DEBUG);
    RunTest("atomic", 20000, TestAtomic);
    RunTest("atomic_flag", 20000, TestAtomicFlag);
    RunTest("mutex", 30000, TestMutex);
    RunTest("spin_mutex", 30000, TestSpinMutex);
    RunTest("recursive_mutex", 30000, TestRecursiveMutex);
    RunTest("shared_mutex", 30000, TestSharedMutex);
    RunTest("unique_lock_shared_lock_guard", 20000, TestUniqueLock);
    RunTest("condition_variable", 30000, TestConditionVariable);
    RunTest("semaphore", 30000, TestSemaphore);
    RunTest("latch", 20000, TestLatch);
    RunTest("barrier", 30000, TestBarrier);
    RunTest("call_once", 30000, TestCallOnce);
    RunTest("thread", 30000, TestThread);
    RunTest("alloc_basics", 60000, TestAllocBasics);
    RunTest("alloc_aligned", 60000, TestAllocAligned);
    RunTest("alloc_realloc_in_place", 60000, TestAllocReallocInPlace);
    RunTest("alloc_large", 60000, TestAllocLarge);
    RunTest("alloc_hooks_oom", 30000, TestAllocHooksAndOOM);
    RunTest("alloc_cross_thread", 30000, TestAllocCrossThread);
    RunTest("alloc_thread_exit", 60000, TestAllocThreadExit);
    RunTest("alloc_stress", 90000, TestAllocStress);
    RunTest("alloc_cross_thread_stress", 60000, TestAllocCrossThreadStress);
    RunTest("alloc_large_threads", 60000, TestAllocLargeThreads);
    RunTest("alloc_late_tls_destruction", 30000, TestLateTlsAllocatorDestruction);
#if FTL_ALLOC_DEBUG
    RunTest("debug_diagnostics", 30000, TestDebugDiagnostics);
#else
    RunTest("release_diagnostics", 20000, TestReleaseDiagnostics);
#endif
    RunTest("atomic_pointer_arithmetic", 20000, TestAtomicPointerArithmetic);
    std::printf("all mt tests passed\n");
    return 0;
}
