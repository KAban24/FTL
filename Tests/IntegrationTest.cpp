#include "checks.hpp"
#include "clock.hpp"
#include "containers.hpp"
#include "config.hpp"
#include "diagnostics.hpp"
#include "network.hpp"
#include "ptr.hpp"
#include "scheduler.hpp"
#include "types.hpp"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace ftl::sf;
using namespace ftl::sf::net;

namespace {

int gChecks = 0;

#define CHECK(condition)                                                        \
    do {                                                                        \
        ++gChecks;                                                              \
        if (!(condition)) {                                                     \
            std::fprintf(stderr, "CHECK failed %s:%d: %s\n", __FILE__, __LINE__, \
                         #condition);                                           \
            std::abort();                                                       \
        }                                                                       \
    } while (false)

struct AtomicCounter {
    std::atomic<int> Value{0};
    std::atomic<int> Destroyed{0};
    ~AtomicCounter() { Destroyed.fetch_add(1, std::memory_order_relaxed); }
    void Add(int amount) { Value.fetch_add(amount, std::memory_order_relaxed); }
};

void TestClockAndPolicy() {
    ftl::sf::HwClock& clock = ftl::sf::HwClock::Instance();
    clock.EnsureCalibrated();
    CHECK(clock.Info().frequencyHz > 0);
    CHECK(ftl::sf::time::NowNs() > 0);
    ftl::sf::Stopwatch watch;
    ftl::sf::u64 spin = 0;
    for (int i = 0; i < 50000; ++i) {
        spin += ftl::sf::time::NowTicks();
    }
    CHECK(spin > 0);
    watch.Stop();
    CHECK(watch.ElapsedTicks() > 0);
    CHECK(watch.ElapsedNs() > 0);
    CHECK(watch.ElapsedUs() < 10000000ull);
}

void TestSharedPtrAndScheduler() {
    Scheduler scheduler(4, 1024);
    CHECK(scheduler.Start());
    SharedPtr<AtomicCounter> counter = make_shared<AtomicCounter>();
    CHECK(counter);
    CHECK(counter->Value.load() == 0);
    WeakPtr<AtomicCounter> weak(counter);
    CHECK(!weak.expired());

    constexpr int kTasks = 256;
    std::atomic<int> accepted{0};
    for (int i = 0; i < kTasks; ++i) {
        SharedPtr<AtomicCounter> captured = counter;
        const bool ok = scheduler.Submit([captured]() noexcept {
            captured->Add(1);
        });
        if (ok) {
            accepted.fetch_add(1, std::memory_order_relaxed);
        }
    }
    CHECK(scheduler.WaitIdle());
    CHECK(counter->Value.load() == accepted.load());
    CHECK(counter.use_count() == 1);

    // ParallelFor covers every index exactly once even when concurrently busy.
    std::atomic<u64> sum{0};
    struct RangeState {
        std::atomic<u64>* Sum;
    } state{&sum};
    const bool parallel = scheduler.ParallelFor(
        static_cast<usize>(10000), static_cast<usize>(13),
        [&state](usize index) noexcept {
            state.Sum->fetch_add(static_cast<u64>(index),
                                 std::memory_order_relaxed);
        });
    CHECK(parallel);
    const u64 expected = 9999ull * 10000ull / 2ull;
    CHECK(sum.load() == expected);

    // Closure destruction on rejection/drop.
    std::atomic<int> alive{0};
    struct Token {
        std::atomic<int>* Alive;
        explicit Token(std::atomic<int>* alivePtr) : Alive(alivePtr) {
            Alive->fetch_add(1, std::memory_order_relaxed);
        }
        Token(const Token& other) : Alive(other.Alive) {
            Alive->fetch_add(1, std::memory_order_relaxed);
        }
        Token(Token&& other) noexcept : Alive(other.Alive) {
            other.Alive = nullptr;
        }
        ~Token() {
            if (Alive != nullptr) {
                Alive->fetch_sub(1, std::memory_order_relaxed);
            }
        }
    };
    for (int i = 0; i < 32; ++i) {
        Token token(&alive);
        (void)scheduler.Submit([token]() noexcept { (void)token; });
    }
    CHECK(scheduler.WaitIdle());
    CHECK(alive.load() == 0);

    counter.reset();
    CHECK(weak.expired());
    SharedPtr<AtomicCounter> locked = weak.lock();
    CHECK(!locked);
    CHECK(scheduler.Stop(true));
}

void TestNetWithScheduler() {
    BufferPool pool(256, 64);
    FrameDecoder decoder(1024);
    std::atomic<int> decoded{0};
    std::atomic<int> bad{0};

    for (int i = 0; i < 100; ++i) {
        Buffer buffer = pool.Acquire();
        CHECK(buffer.Capacity() == 256);
        usize written = 0;
        const ByteSpan payload(reinterpret_cast<const u8*>("hello"), 5);
        CHECK(EncodeFrame(7, 0, payload,
                          MutableByteSpan(buffer.Data(), buffer.Capacity()),
                          &written) == NetError::None);
        CHECK(written == 21);
        // Feed in two fragments through the decoder, then decode next frame.
        CHECK(decoder.Append(buffer.Data(), 7) == NetError::None);
        CHECK(decoder.Append(buffer.Data() + 7, written - 7) == NetError::None);
        FrameView view{};
        NetError error = NetError::None;
        if (decoder.NextFrame(&view, &error)) {
            if (view.Type == 7 && view.Payload.Length == 5 &&
                std::memcmp(view.Payload.Data, "hello", 5) == 0) {
                decoded.fetch_add(1, std::memory_order_relaxed);
            } else {
                bad.fetch_add(1, std::memory_order_relaxed);
            }
        } else {
            bad.fetch_add(1, std::memory_order_relaxed);
        }
        pool.Release(static_cast<Buffer&&>(buffer));
    }
    CHECK(decoded.load() == 100);
    CHECK(bad.load() == 0);

    Scheduler scheduler(2, 64);
    CHECK(scheduler.Start());
    for (int i = 0; i < 50; ++i) {
        Buffer buffer = pool.Acquire();
        CHECK(buffer.Capacity() == 256);
        usize written = 0;
        const ByteSpan payload(reinterpret_cast<const u8*>("hello"), 5);
        CHECK(EncodeFrame(7, 0, payload,
                          MutableByteSpan(buffer.Data(), buffer.Capacity()),
                          &written) == NetError::None);
        CHECK(written == 21);
        CHECK(buffer.Commit(written));
        const bool accepted = scheduler.Submit(
            [frame = static_cast<Buffer&&>(buffer), &pool, &decoded,
             &bad]() mutable noexcept {
                FrameDecoder local(1024);
                if (local.Append(frame.Data(), frame.Size()) != NetError::None) {
                    bad.fetch_add(1, std::memory_order_relaxed);
                    pool.Release(static_cast<Buffer&&>(frame));
                    return;
                }
                FrameView view{};
                NetError error = NetError::None;
                if (local.NextFrame(&view, &error) && view.Type == 7 &&
                    view.Payload.Length == 5 &&
                    std::memcmp(view.Payload.Data, "hello", 5) == 0) {
                    decoded.fetch_add(1, std::memory_order_relaxed);
                } else {
                    bad.fetch_add(1, std::memory_order_relaxed);
                }
                pool.Release(static_cast<Buffer&&>(frame));
            });
        CHECK(accepted);
    }
    CHECK(scheduler.WaitIdle());
    CHECK(decoded.load() == 150);
    CHECK(bad.load() == 0);
    CHECK(scheduler.Stop(true));
}

void TestCompileTimeHelpers() {
    struct NoThrow {
        void operator()() noexcept {}
    };
    ftl::sf::RequireNoexceptCallable<NoThrow>();
    SF_REQUIRE_MT_CONTAINER(ftl::sf::mt::Vector<int>);
    SF_REQUIRE_MT_CONTAINER(ftl::sf::mt::HashMap<int, int>);
    SF_REQUIRE_SF_CONTAINER(ftl::sf::Vector<int>);
    SF_REQUIRE_SF_CONTAINER(ftl::sf::String);
    ftl::sf::RequireMtContainer<ftl::sf::mt::Vector<int>>();
    ftl::sf::RequireMtContainer<ftl::sf::mt::HashMap<int, int>>();
}

} // namespace

int main() {
    TestClockAndPolicy();
    TestSharedPtrAndScheduler();
    TestNetWithScheduler();
    TestCompileTimeHelpers();
    std::printf("sf integration tests passed (%d checks)\n", gChecks);
    return 0;
}
