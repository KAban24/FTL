// SF performance sanity benchmark: hardware clock, allocator, containers,
#include <utility>
// smart pointers, scheduler and network framing compared with STL baselines.
// Бенчмарк SF: аппаратные часы, аллокатор, контейнеры, умные указатели,
// планировщик и сетевой framing в сравнении со STL.

#include "containers.hpp"
#include "clock.hpp"
#include "diagnostics.hpp"
#include "network.hpp"
#include "ptr.hpp"
#include "scheduler.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

volatile std::uint64_t gSink = 0;

template <typename Fn>
double MeasureNsPerOp(std::size_t ops, Fn&& fn, int rounds = 5) {
    double best = 1e300;
    for (int r = 0; r < rounds; ++r) {
        const auto start = Clock::now();
        fn();
        const auto end = Clock::now();
        const double seconds =
            std::chrono::duration<double>(end - start).count();
        const double ns = seconds * 1.0e9 / static_cast<double>(ops);
        if (ns < best) {
            best = ns;
        }
    }
    return best;
}

template <typename Fn>
double MeasureMops(std::size_t ops, Fn&& fn, int rounds = 5) {
    const double ns = MeasureNsPerOp(ops, std::forward<Fn>(fn), rounds);
    return ns > 0.0 ? 1000.0 / ns : 0.0;
}

void BenchClock() {
    ftl::sf::HwClock& clock = ftl::sf::HwClock::Instance();
    const ftl::sf::HwClock::Calibration info = clock.Info();
    const std::size_t ops = 2000000;
    const double sfNs = MeasureNsPerOp(ops, [&]() {
        ftl::sf::u64 sum = 0;
        for (std::size_t i = 0; i < ops; ++i) {
            sum += clock.NowTicks();
        }
        gSink = sum;
    }, 3);
    const double stlNs = MeasureNsPerOp(ops, [&]() {
        std::uint64_t sum = 0;
        for (std::size_t i = 0; i < ops; ++i) {
            sum += static_cast<std::uint64_t>(
                Clock::now().time_since_epoch().count());
        }
        gSink = sum;
    }, 3);
    std::printf("clock: hw=%d stable=%d freq=%.3f GHz overhead=%llu ci cycles "
                "spread=%llu ppm calibrate=%llu us\n",
                static_cast<int>(info.hardware), static_cast<int>(info.stable),
                static_cast<double>(info.frequencyHz) / 1.0e9,
                static_cast<unsigned long long>(info.overheadTicks),
                static_cast<unsigned long long>(info.spreadPpm),
                static_cast<unsigned long long>(info.calibrationNs / 1000ull));
    std::printf("clock NowTicks=%.2f ns/op steady_clock=%.2f ns/op speedup=%.2fx\n",
                sfNs, stlNs, stlNs / sfNs);
}

void BenchAllocator() {
    const std::size_t ops = 1000000;
    const double sfNs = MeasureNsPerOp(ops, [&]() {
        for (std::size_t i = 0; i < ops; ++i) {
            void* p = ftl::sf::AllocBytes(64);
            if (p == nullptr) {
                std::abort();
            }
            ftl::sf::FreeBytes(p);
        }
    }, 5);
    const double newNs = MeasureNsPerOp(ops, [&]() {
        for (std::size_t i = 0; i < ops; ++i) {
            void* p = ::operator new(64);
            ::operator delete(p);
        }
    }, 5);
    std::printf("alloc 64B pair: sf=%.2f ns/op new/delete=%.2f ns/op speedup=%.2fx\n",
                sfNs, newNs, newNs / sfNs);
}

void BenchVector() {
    constexpr std::size_t n = 300000;
    const double sfNs = MeasureNsPerOp(n, [&]() {
        ftl::sf::Vector<int> v;
        for (std::size_t i = 0; i < n; ++i) {
            if (!v.push_back(static_cast<int>(i))) {
                std::abort();
            }
        }
        gSink = v.size();
    }, 5);
    const double stlNs = MeasureNsPerOp(n, [&]() {
        std::vector<int> v;
        for (std::size_t i = 0; i < n; ++i) {
            v.push_back(static_cast<int>(i));
        }
        gSink = v.size();
    }, 5);
    std::printf("vector push_back %zu: sf=%.2f ns/elem std=%.2f ns/elem speedup=%.2fx\n",
                n, sfNs, stlNs, stlNs / sfNs);
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
std::uint64_t RoundTripSfShort(const char* text, std::size_t len) {
    ftl::sf::String a(text, len);
    ftl::sf::String b(a);
    ftl::sf::String c(std::move(b));
    return static_cast<std::uint64_t>(c.size()) +
           static_cast<unsigned char>(c.c_str()[0]);
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
std::uint64_t RoundTripStdShort(const char* text, std::size_t len) {
    std::string a(text, len);
    std::string b(a);
    std::string c(std::move(b));
    return static_cast<std::uint64_t>(c.size()) +
           static_cast<unsigned char>(c.c_str()[0]);
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
std::uint64_t RoundTripSfLong(const char* text) {
    ftl::sf::String a(text);
    return static_cast<std::uint64_t>(a.size()) +
           static_cast<unsigned char>(a.c_str()[0]);
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
std::uint64_t RoundTripStdLong(const char* text) {
    std::string a(text);
    return static_cast<std::uint64_t>(a.size()) +
           static_cast<unsigned char>(a.c_str()[0]);
}

void BenchString() {
    constexpr std::size_t ops = 500000;
    const char* shortText = "fifteen chars!!"; // 15 chars (SSO)
    const std::size_t len = std::strlen(shortText);
    const double sfShortNs = MeasureNsPerOp(ops, [&]() {
        std::uint64_t sum = 0;
        for (std::size_t i = 0; i < ops; ++i) {
            sum += RoundTripSfShort(shortText, len);
        }
        gSink = sum;
    }, 5);
    const double stlShortNs = MeasureNsPerOp(ops, [&]() {
        std::uint64_t sum = 0;
        for (std::size_t i = 0; i < ops; ++i) {
            sum += RoundTripStdShort(shortText, len);
        }
        gSink = sum;
    }, 5);
    char longText[256];
    std::memset(longText, 'x', sizeof(longText) - 1);
    longText[sizeof(longText) - 1] = '\0';
    const double sfLongNs = MeasureNsPerOp(ops, [&]() {
        std::uint64_t sum = 0;
        for (std::size_t i = 0; i < ops; ++i) {
            sum += RoundTripSfLong(longText);
        }
        gSink = sum;
    }, 5);
    const double stlLongNs = MeasureNsPerOp(ops, [&]() {
        std::uint64_t sum = 0;
        for (std::size_t i = 0; i < ops; ++i) {
            sum += RoundTripStdLong(longText);
        }
        gSink = sum;
    }, 5);
    std::printf("string SSO size=%zu (mt=%zu, std=%zu) short ctor+copy+move: "
                "sf=%.2f ns/op std=%.2f ns/op speedup=%.2fx\n",
                sizeof(ftl::sf::String), sizeof(ftl::sf::mt::String), sizeof(std::string),
                sfShortNs, stlShortNs, stlShortNs / sfShortNs);
    std::printf("string 255B ctor+destroy: sf=%.2f ns/op std=%.2f ns/op speedup=%.2fx\n",
                sfLongNs, stlLongNs, stlLongNs / sfLongNs);
}

void BenchHashMap() {
    constexpr std::size_t n = 100000;
    const double sfNs = MeasureNsPerOp(n, [&]() {
        ftl::sf::HashMap<int, int> map;
        if (!map.reserve(n)) {
            std::abort();
        }
        for (std::size_t i = 0; i < n; ++i) {
            if (!map.insert(static_cast<int>(i), static_cast<int>(i * 3u))) {
                std::abort();
            }
        }
        std::uint64_t sum = 0;
        for (std::size_t i = 0; i < n; ++i) {
            const int* value = map.find(static_cast<int>(i));
            if (value == nullptr) {
                std::abort();
            }
            sum += static_cast<std::uint64_t>(*value);
        }
        gSink = sum;
    }, 5);
    const double stlNs = MeasureNsPerOp(n, [&]() {
        std::unordered_map<int, int> map;
        map.reserve(n);
        for (std::size_t i = 0; i < n; ++i) {
            map.emplace(static_cast<int>(i), static_cast<int>(i * 3u));
        }
        std::uint64_t sum = 0;
        for (std::size_t i = 0; i < n; ++i) {
            const auto it = map.find(static_cast<int>(i));
            if (it == map.end()) {
                std::abort();
            }
            sum += static_cast<std::uint64_t>(it->second);
        }
        gSink = sum;
    }, 5);
    std::printf("hashmap %zu insert+find: sf=%.2f ns/elem unordered_map=%.2f ns/elem speedup=%.2fx\n",
                n, sfNs, stlNs, stlNs / sfNs);
}

void BenchSharedPtr() {
    const std::size_t ops = 3000000;
    ftl::sf::SharedPtr<ftl::sf::u64> sfOwner = ftl::sf::make_shared<ftl::sf::u64>(123);
    std::shared_ptr<std::uint64_t> stlOwner =
        std::make_shared<std::uint64_t>(123);
    const double sfNs = MeasureNsPerOp(ops, [&]() {
        for (std::size_t i = 0; i < ops; ++i) {
            ftl::sf::SharedPtr<ftl::sf::u64> copy(sfOwner);
            gSink += *copy;
        }
    }, 5);
    const double stlNs = MeasureNsPerOp(ops, [&]() {
        for (std::size_t i = 0; i < ops; ++i) {
            std::shared_ptr<std::uint64_t> copy(stlOwner);
            gSink += *copy;
        }
    }, 5);
    std::printf("shared_ptr copy+destroy: sf=%.2f ns/op std=%.2f ns/op speedup=%.2fx\n",
                sfNs, stlNs, stlNs / sfNs);
}

void BenchScheduler() {
    constexpr std::size_t tasks = 200000;
    struct TaskContext {
        std::atomic<std::uint64_t>* Counter;
    };
    auto increment = [](void* raw) noexcept {
        TaskContext* ctx = static_cast<TaskContext*>(raw);
        ctx->Counter->fetch_add(1, std::memory_order_relaxed);
    };
    std::atomic<std::uint64_t> executed{0};
    TaskContext context{&executed};
    ftl::sf::Scheduler scheduler(4, 8192);
    if (!scheduler.Start()) {
        std::abort();
    }
    const double ns = MeasureNsPerOp(tasks, [&]() {
        for (std::size_t i = 0; i < tasks; ++i) {
            while (!scheduler.Submit(ftl::sf::Scheduler::Task{increment, &context})) {
                ftl::sf::Scheduler::Stats stats = scheduler.GetStats();
                if (stats.QueueDepth == 0) {
                    std::abort();
                }
            }
        }
        if (!scheduler.WaitIdle()) {
            std::abort();
        }
    }, 3);
    scheduler.Stop(true);
    std::printf("scheduler raw tasks (4 workers): %.1f Mops/s, executed=%llu\n",
                1000.0 / ns,
                static_cast<unsigned long long>(executed.load()));
}

void BenchCrypto() {
    constexpr std::size_t size = 1u << 20;
    std::vector<ftl::sf::u8> input(size, 0x5Au);
    std::vector<ftl::sf::u8> output(size, 0);
    std::vector<ftl::sf::u8> restored(size, 0);
    std::vector<ftl::sf::u8> digest(64, 0);
    ftl::sf::u8 key32[32];
    ftl::sf::u8 nonce12[12];
    ftl::sf::u8 nonce16[16];
    ftl::sf::u8 tag16[16];
    std::memset(key32, 0x11, sizeof(key32));
    std::memset(nonce12, 0x22, sizeof(nonce12));
    std::memset(nonce16, 0x33, sizeof(nonce16));
    const double rounds = 3.0;
    const double mb = static_cast<double>(size) / 1.0e6;

    auto measure = [&](auto&& fn) {
        double best = 1e300;
        for (int r = 0; r < 5; ++r) {
            const auto start = Clock::now();
            for (int k = 0; k < 3; ++k) {
                if (!fn()) {
                    std::abort();
                }
            }
            const auto end = Clock::now();
            const double sec = std::chrono::duration<double>(end - start).count();
            if (sec < best) {
                best = sec;
            }
        }
        return mb * rounds / best; // MB/s
    };

    const double sha = measure([&]() {
        return ftl::sf::Sha256Digest(input.data(), input.size(), digest.data());
    });
    const double blake = measure([&]() {
        return ftl::sf::Blake2bDigest(input.data(), input.size(), digest.data(), 64);
    });
    ftl::sf::ChaCha20Poly1305 chacha;
    chacha.Init(key32, sizeof(key32));
    const double chachaSeal = measure([&]() {
        const bool ok = chacha.Seal(nonce12, nullptr, 0, input.data(), input.size(),
                                    output.data(), tag16);
        return ok;
    });
    const double chachaOpen = measure([&]() {
        return chacha.Open(nonce12, nullptr, 0, output.data(), output.size(),
                           tag16, restored.data());
    });
    ftl::sf::Aes256Gcm aes;
    aes.Init(key32, sizeof(key32));
    const double aesSeal = measure([&]() {
        return aes.Seal(nonce12, sizeof(nonce12), nullptr, 0, input.data(),
                        input.size(), output.data(), tag16);
    });
    const double aesOpen = measure([&]() {
        return aes.Open(nonce12, sizeof(nonce12), nullptr, 0, output.data(),
                        output.size(), tag16, restored.data());
    });
    std::printf("crypto 1MiB: SHA-256 %.0f MB/s, BLAKE2b-512 %.0f MB/s\n",
                sha, blake);
    std::printf("crypto 1MiB AEAD: ChaCha20-Poly1305 seal %.0f / open %.0f MB/s; "
                "AES-256-GCM seal %.0f / open %.0f MB/s\n",
                chachaSeal, chachaOpen, aesSeal, aesOpen);
}

void BenchNet() {
    constexpr std::size_t ops = 500000;
    ftl::sf::u8 payloadBytes[256];
    std::memset(payloadBytes, 0x5A, sizeof(payloadBytes));
    const ftl::sf::net::ByteSpan payload(payloadBytes, sizeof(payloadBytes));
    ftl::sf::u8 storage[512];
    const double ns = MeasureNsPerOp(ops, [&]() {
        std::uint64_t sum = 0;
        for (std::size_t i = 0; i < ops; ++i) {
            std::size_t written = 0;
            if (ftl::sf::net::EncodeFrame(7, 0, payload,
                                     ftl::sf::net::MutableByteSpan(storage, sizeof(storage)),
                                     &written) != ftl::sf::net::NetError::None) {
                std::abort();
            }
            ftl::sf::net::FrameView view{};
            std::size_t consumed = 0;
            if (ftl::sf::net::TryDecodeFrame(ftl::sf::net::ByteSpan(storage, written),
                                        &view, &consumed) != ftl::sf::net::NetError::None) {
                std::abort();
            }
            sum += view.Payload.Length + consumed;
        }
        gSink = sum;
    }, 5);
    const double mbps = 512.0 / ns; // 256 B payload + 16 B header per op, ns -> GB/s*1000
    std::printf("net encode+decode 256B frame: %.2f ns/op, %.2f GB/s payload+header\n",
                ns, mbps);
}

} // namespace

int main() {
    BenchClock();
    BenchAllocator();
    BenchVector();
    BenchString();
    BenchHashMap();
    BenchSharedPtr();
    BenchScheduler();
    BenchCrypto();
    BenchNet();
    return 0;
}
