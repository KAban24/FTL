#include "alloc.hpp"
#include "clock.hpp"
#include "config.hpp"
#include "diagnostics.hpp"
#include "types.hpp"

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace ftl::sf;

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

char gCaptured[8192];
usize gCapturedLength = 0;
int gSinkCalls = 0;

void CaptureSink(const char* text, usize length, void*) noexcept {
    ++gSinkCalls;
    if (text == nullptr || length == 0) {
        return;
    }
    const usize room = sizeof(gCaptured) - 1 - gCapturedLength;
    const usize copy = length < room ? length : room;
    std::memcpy(gCaptured + gCapturedLength, text, copy);
    gCapturedLength += copy;
    gCaptured[gCapturedLength] = '\0';
}

void ResetCapture() noexcept {
    gCaptured[0] = '\0';
    gCapturedLength = 0;
    gSinkCalls = 0;
}

[[maybe_unused]] bool Contains(const char* text, const char* needle) noexcept {
    return std::strstr(text, needle) != nullptr;
}

void TestTypesAndPolicy() {
    static_assert(sizeof(ftl::sf::u16) == 2, "u16 size");
    static_assert(sizeof(ftl::sf::u32) == 4, "u32 size");
    static_assert(sizeof(ftl::sf::u64) == 8, "u64 size");
    static_assert(sizeof(ftl::sf::usize) == sizeof(void*), "usize size");
    static_assert(ftl::sf::kSafetyLevel >= ftl::sf::SafetyLevel::Light &&
                      ftl::sf::kSafetyLevel <= ftl::sf::SafetyLevel::Hard,
                  "SF safety level in range");
#if defined(NDEBUG)
    static_assert(ftl::sf::kSoftContain && !ftl::sf::kFailFast &&
                      !ftl::sf::kDebugDiagnostics,
                  "Release build selects soft containment, no debug advice");
#else
    static_assert(ftl::sf::kFailFast && !ftl::sf::kSoftContain &&
                      ftl::sf::kDebugDiagnostics,
                  "Debug build selects fail-fast and debug diagnostics");
#endif
    static_assert(ftl::sf::kContractLogging,
                  "contract logging active at SF tiers in both builds");
    CHECK(std::strcmp(ftl::sf::SafetyLevelName(ftl::sf::SafetyLevel::Light), "Light") == 0);
    CHECK(std::strcmp(ftl::sf::SafetyLevelName(ftl::sf::SafetyLevel::Medium), "Medium") == 0);
    CHECK(std::strcmp(ftl::sf::SafetyLevelName(ftl::sf::SafetyLevel::Hard), "Hard") == 0);
    CHECK(ftl::sf::AtLeast(ftl::sf::kSafetyLevel));
    CHECK(ftl::sf::CurrentPolicy::basicMt);
    CHECK(ftl::sf::CurrentPolicy::boundsChecks);
    CHECK(ftl::sf::CurrentPolicy::heavyChecks ==
          (ftl::sf::kSafetyLevel >= ftl::sf::SafetyLevel::Hard));
    CHECK(ftl::sf::CurrentPolicy::concurrentChecks ==
          (ftl::sf::kSafetyLevel >= ftl::sf::SafetyLevel::Medium));
    CHECK(ftl::sf::CurrentPolicy::failFast == ftl::sf::kFailFast);
    CHECK(ftl::sf::CurrentPolicy::softContain == ftl::sf::kSoftContain);
    CHECK(ftl::sf::CurrentPolicy::contractLogging);
    CHECK(ftl::sf::kInvalidIndex == static_cast<ftl::sf::usize>(-1));
}

void TestDiagnostics() {
    ftl::sf::diag::SetSink(&CaptureSink, nullptr);
    ftl::sf::diag::SetEnabled(true);
    ftl::sf::diag::SetLanguage(ftl::sf::diag::Language::Both);
    ftl::sf::diag::SetMinSeverity(ftl::sf::diag::Severity::Info);
    ftl::sf::diag::ResetStats();
    ResetCapture();

    // Contract logging is active in both Debug and Release (SF tiers 1-3).
    ftl::sf::diag::Report(ftl::sf::diag::Severity::Warning, "SF-TEST-01",
                     "English debug text.", "Русский отладочный текст.",
                     "Use the right container.", "Используй правильный контейнер.");
    CHECK(gSinkCalls > 0);
    CHECK(Contains(gCaptured, "SF-TEST-01"));
    CHECK(Contains(gCaptured, "English debug text."));
    CHECK(Contains(gCaptured, "Русский отладочный текст."));
    CHECK(Contains(gCaptured, "Use the right container."));
    CHECK(Contains(gCaptured, "Используй правильный контейнер."));
    const ftl::sf::diag::Stats stats = ftl::sf::diag::GetStats();
    CHECK(stats.Messages == 1);
    CHECK(stats.Warnings == 1);

    // Diagnostics are always bilingual EN/RU regardless of Language selector.
    ResetCapture();
    ftl::sf::diag::SetLanguage(ftl::sf::diag::Language::English);
    ftl::sf::diag::Report(ftl::sf::diag::Severity::Info, "SF-TEST-02",
                     "English only.", "Только русский.");
    CHECK(Contains(gCaptured, "English only."));
    CHECK(Contains(gCaptured, "Только русский."));
    ResetCapture();
    ftl::sf::diag::SetLanguage(ftl::sf::diag::Language::Russian);
    ftl::sf::diag::Report(ftl::sf::diag::Severity::Info, "SF-TEST-03",
                     "English hidden.", "Только русский.");
    CHECK(Contains(gCaptured, "English hidden."));
    CHECK(Contains(gCaptured, "Только русский."));

    // Severity filtering.
    ftl::sf::diag::SetLanguage(ftl::sf::diag::Language::Both);
    ftl::sf::diag::SetMinSeverity(ftl::sf::diag::Severity::Error);
    const ftl::sf::diag::Stats before = ftl::sf::diag::GetStats();
    ftl::sf::diag::Report(ftl::sf::diag::Severity::Info, "SF-TEST-04", "Hidden", "Скрыто");
    const ftl::sf::diag::Stats after = ftl::sf::diag::GetStats();
    CHECK(after.Messages == before.Messages);
    CHECK(after.Suppressed == before.Suppressed + 1);

    ftl::sf::diag::SetMinSeverity(ftl::sf::diag::Severity::Info);
    ftl::sf::diag::SetEnabled(false);
    ftl::sf::diag::Report(ftl::sf::diag::Severity::Error, "SF-TEST-05", "Off", "Выкл");
    CHECK(!ftl::sf::diag::IsEnabled());
    ftl::sf::diag::SetEnabled(true);
    CHECK(ftl::sf::diag::IsEnabled() == ftl::sf::kContractLogging);
    CHECK(ftl::sf::diag::IsCompiledIn());

    ResetCapture();
    ftl::sf::diag::Explain("all");
    CHECK(Contains(gCaptured, "SF quick guide"));
    CHECK(Contains(gCaptured, "ftl::sf::HwClock"));
    CHECK(Contains(gCaptured, "ftl::sf::mt::Vector"));
    CHECK(Contains(gCaptured, "ftl::sf::Scheduler"));
    CHECK(Contains(gCaptured, "ftl::sf::net"));
    ResetCapture();
    ftl::sf::diag::Explain("net");
    CHECK(Contains(gCaptured, "ftl::sf::net"));
    CHECK(Contains(gCaptured, "backpressure"));
    ResetCapture();
    ftl::sf::diag::Explain("safety-level");
    CHECK(Contains(gCaptured, "SF_SAFETY_LEVEL_LIGHT"));
    CHECK(Contains(gCaptured, "fail-fast"));
    CHECK(Contains(gCaptured, "soft containment"));
    CHECK(!Contains(gCaptured, "CORE"));

    ftl::sf::diag::SetSink(nullptr, nullptr);
    ftl::sf::diag::SetEnabled(true);
    ftl::sf::diag::SetLanguage(ftl::sf::diag::Language::Both);
    ftl::sf::diag::ResetStats();
}

void TestClock() {
    ftl::sf::HwClock& clock = ftl::sf::HwClock::Instance();
    CHECK(!clock.IsCalibrated());
    const ftl::sf::u64 tick0 = clock.NowTicks();
    const ftl::sf::u64 ns0 = clock.NowNs();
    CHECK(clock.IsCalibrated());
    const ftl::sf::HwClock::Calibration info = clock.Info();
    CHECK(info.frequencyHz > 0);
    CHECK(info.calibrationNs > 0);
    CHECK(info.sampleCount > 0 || !info.hardware);
    CHECK(info.stable || info.spreadPpm > 0);
#if defined(__x86_64__) || defined(__i386__)
    CHECK(info.hardware);
#else
    CHECK(!info.hardware || info.frequencyHz > 0);
#endif
    CHECK(tick0 > 0 || ns0 > 0);

    ftl::sf::u64 lastNs = ns0;
    for (int i = 0; i < 1000; ++i) {
        const ftl::sf::u64 nowNs = clock.NowNs();
        CHECK(nowNs >= lastNs);
        lastNs = nowNs;
    }
    const ftl::sf::u64 elapsedNs = clock.NsSince(tick0);
    CHECK(elapsedNs > 0);
    CHECK(clock.SecondsSince(tick0) >= 0.0);

    const ftl::sf::u64 start = clock.NowTicks();
    ftl::sf::u64 spin = 0;
    for (int i = 0; i < 200000; ++i) {
        spin += static_cast<ftl::sf::u64>(i);
    }
    CHECK(spin > 0);
    const ftl::sf::u64 deltaTicks = clock.NowTicks() - start;
    CHECK(deltaTicks > 0);
    const ftl::sf::u64 deltaNs = clock.TicksToNs(deltaTicks);
    CHECK(deltaNs > 0);

    // Calibration roundtrip within a small tolerance.
    const ftl::sf::u64 ticks = clock.NsToTicks(1000000ull);
    CHECK(ticks > 0);
    const ftl::sf::u64 backNs = clock.TicksToNs(ticks);
    const ftl::sf::u64 freq = clock.FrequencyHz();
    const ftl::sf::u64 tolerance = freq >= 1000000000ull ? 64ull : 64ull;
    CHECK(backNs + tolerance >= 1000000ull);
    CHECK(backNs <= 1000000ull + tolerance);

    // Explicit recalibration remains stable and safe.
    CHECK(clock.Calibrate(3, 200));
    CHECK(clock.IsCalibrated());

    // Stopwatch start/stop/restart.
    ftl::sf::Stopwatch watch(false);
    CHECK(!watch.IsRunning());
    CHECK(watch.ElapsedTicks() == 0);
    watch.Start();
    CHECK(watch.IsRunning());
    ftl::sf::u64 work = 0;
    for (int i = 0; i < 100000; ++i) {
        work += clock.NowTicks();
    }
    CHECK(work > 0);
    watch.Stop();
    CHECK(!watch.IsRunning());
    const ftl::sf::u64 stoppedTicks = watch.ElapsedTicks();
    const ftl::sf::u64 stoppedNs = watch.ElapsedNs();
    CHECK(stoppedTicks > 0);
    CHECK(stoppedNs > 0);
    CHECK(watch.ElapsedTicks() == stoppedTicks);
    watch.Restart();
    CHECK(watch.IsRunning());
    const ftl::sf::u64 restarted = watch.ElapsedTicks();
    (void)restarted;
    watch.Reset();
    CHECK(watch.ElapsedTicks() < static_cast<ftl::sf::u64>(-1));

    // Concurrent NowNs/Stopwatch usage must be race-free.
    std::atomic<bool> failed{false};
    const auto worker = [&]() {
        for (int i = 0; i < 20000; ++i) {
            const ftl::sf::u64 a = clock.NowNs();
            const ftl::sf::u64 b = clock.NowNs();
            if (b < a) {
                failed.store(true);
                return;
            }
        }
    };
    ftl::mt::Thread t1(worker);
    ftl::mt::Thread t2(worker);
    t1.join();
    t2.join();
    CHECK(!failed.load());

    // ScopedTimer emits bilingual diagnostics only in debug builds.
    ResetCapture();
    ftl::sf::diag::SetSink(&CaptureSink, nullptr);
    ftl::sf::diag::SetEnabled(true);
    ftl::sf::diag::SetMinSeverity(ftl::sf::diag::Severity::Info);
    {
        ftl::sf::ScopedTimer timer("core-test-scope");
    }
    if constexpr (ftl::sf::kDebugDiagnostics) {
        CHECK(Contains(gCaptured, "core-test-scope"));
        CHECK(Contains(gCaptured, "Timer"));
        CHECK(Contains(gCaptured, "Таймер"));
    }
    ftl::sf::diag::SetSink(nullptr, nullptr);
    ftl::sf::diag::ResetStats();
}

struct ChildOutput {
    bool signaled = false;
    int termSignal = 0;
    bool exited = false;
    int exitCode = -1;
    ftl::sf::usize length = 0;
    char text[8192] = {};
};

[[maybe_unused]] void ReadAllInto(int fileDescriptor, ChildOutput& output) noexcept {
    for (;;) {
        char chunk[512];
        const ssize_t count = ::read(fileDescriptor, chunk, sizeof(chunk));
        if (count > 0) {
            const ftl::sf::usize received = static_cast<ftl::sf::usize>(count);
            const ftl::sf::usize room = sizeof(output.text) - 1 - output.length;
            const ftl::sf::usize copy = received < room ? received : room;
            std::memcpy(output.text + output.length, chunk, copy);
            output.length += copy;
        } else if (count == 0) {
            break;
        } else if (errno != EINTR) {
            break;
        }
    }
    output.text[output.length] = '\0';
}

template <typename Function>
ChildOutput RunChild(Function function) noexcept {
    ChildOutput output;
    int pipeEnds[2] = {-1, -1};
    if (::pipe(pipeEnds) != 0) {
        std::fprintf(stderr, "FAIL: pipe() failed\n");
        return output;
    }
    std::fflush(nullptr);
    const pid_t pid = ::fork();
    if (pid < 0) {
        std::fprintf(stderr, "FAIL: fork() failed\n");
        ::close(pipeEnds[0]);
        ::close(pipeEnds[1]);
        return output;
    }
    if (pid == 0) {
        const rlimit noCore = {0, 0};
        (void)::setrlimit(RLIMIT_CORE, &noCore);
        ::close(pipeEnds[0]);
        if (::dup2(pipeEnds[1], STDERR_FILENO) < 0) {
            ::_exit(125);
        }
        ::close(pipeEnds[1]);
        ::alarm(5);
        function();
        ::_exit(0);
    }
    ::close(pipeEnds[1]);
    ReadAllInto(pipeEnds[0], output);
    ::close(pipeEnds[0]);
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            break;
        }
    }
    output.signaled = WIFSIGNALED(status) != 0;
    output.termSignal = output.signaled ? WTERMSIG(status) : 0;
    output.exited = WIFEXITED(status) != 0;
    output.exitCode = output.exited ? WEXITSTATUS(status) : -1;
    return output;
}

[[maybe_unused]] void CheckContractText(const char* text, const char* en, const char* ru) noexcept {
    CHECK(Contains(text, "[FTL-CONT-"));
    CHECK(Contains(text, " EN: "));
    CHECK(Contains(text, " | RU: "));
    CHECK(Contains(text, " | FIX: EN: "));
    CHECK(Contains(text, en));
    CHECK(Contains(text, ru));
}

[[maybe_unused]] void ChildHeavyDoubleFree() noexcept {
    void* pointer = ftl::sf::AllocBytes(64);
    if (pointer == nullptr) {
        ::_exit(3);
    }
    ftl::sf::FreeBytes(pointer);
    ftl::sf::FreeBytes(pointer);
}

[[maybe_unused]] void ChildHeavyUnknownPointer() noexcept {
    int stackValue = 0;
    ftl::sf::FreeBytes(&stackValue);
}

[[maybe_unused]] void ChildHeavyCorruptCanary() noexcept {
    ftl::sf::u8* canary = static_cast<ftl::sf::u8*>(ftl::sf::AllocBytes(64));
    if (canary == nullptr) {
        ::_exit(3);
    }
    canary[64] = 0; // intentionally corrupt the Hard tail canary
    ftl::sf::FreeBytes(canary);
}

void TestHeavyAllocatorDiagnostics() {
    ftl::sf::diag::SetSink(&CaptureSink, nullptr);
    ftl::sf::diag::SetEnabled(true);
    ftl::sf::diag::SetLanguage(ftl::sf::diag::Language::Both);
    ftl::sf::diag::SetMinSeverity(ftl::sf::diag::Severity::Info);

    // Alignment is honored at every safety level.
    void* aligned = ftl::sf::AllocBytes(96, 64);
    CHECK(aligned != nullptr);
    CHECK((reinterpret_cast<ftl::sf::uptr>(aligned) & 63u) == 0);
    ftl::sf::FreeBytes(aligned);
    ftl::sf::FreeBytes(nullptr);

    if constexpr (ftl::sf::kHeavyChecks) {
        if constexpr (ftl::sf::kSoftContain) {
            ftl::sf::contract::ResetContractHooks();
            ftl::sf::contract::SetContractSink(&CaptureSink, nullptr);
            ftl::sf::diag::SetSink(&CaptureSink, nullptr);

            void* pointer = ftl::sf::AllocBytes(64);
            CHECK(pointer != nullptr);
            ftl::sf::FreeBytes(pointer);
            ResetCapture();
            ftl::sf::FreeBytes(pointer);
            CheckContractText(gCaptured, "double free",
                              "повторное освобождение");

            ResetCapture();
            int stackValue = 0;
            ftl::sf::FreeBytes(&stackValue);
            CheckContractText(gCaptured, "unknown SF pointer",
                              "неизвестный указатель SF");

            ResetCapture();
            ftl::sf::u8* canary =
                static_cast<ftl::sf::u8*>(ftl::sf::AllocBytes(64));
            CHECK(canary != nullptr);
            canary[64] = 0; // intentionally corrupt the Hard tail canary
            ftl::sf::FreeBytes(canary);
            CheckContractText(gCaptured, "canary", "канарейк");
            ftl::sf::contract::ResetContractHooks();
        } else {
            ftl::sf::contract::ResetContractHooks();
            const ChildOutput doubleFree = RunChild(&ChildHeavyDoubleFree);
            CHECK(doubleFree.signaled || !doubleFree.exited ||
                  doubleFree.exitCode != 0);
            CheckContractText(doubleFree.text, "double free",
                              "повторное освобождение");

            const ChildOutput unknown = RunChild(&ChildHeavyUnknownPointer);
            CHECK(unknown.signaled || !unknown.exited ||
                  unknown.exitCode != 0);
            CheckContractText(unknown.text, "unknown SF pointer",
                              "неизвестный указатель SF");

            const ChildOutput canary = RunChild(&ChildHeavyCorruptCanary);
            CHECK(canary.signaled || !canary.exited || canary.exitCode != 0);
            CheckContractText(canary.text, "canary", "канарейк");
            ftl::sf::contract::ResetContractHooks();
        }
    }

    ftl::sf::diag::SetSink(nullptr, nullptr);
    ftl::sf::diag::ResetStats();
}

struct SinkSwapContext {
    std::atomic<ftl::sf::u64> Calls{0};
};

[[maybe_unused]] void ConcurrentSinkCallback(const char* text, ftl::sf::usize length,
                            void* user) noexcept {
    (void)text;
    (void)length;
    SinkSwapContext* context = static_cast<SinkSwapContext*>(user);
    context->Calls.fetch_add(1, std::memory_order_relaxed);
}

void TestConcurrentSinkSwap() {
    ftl::sf::diag::SetEnabled(true);
    ftl::sf::diag::SetMinSeverity(ftl::sf::diag::Severity::Info);
    ftl::sf::diag::SetLanguage(ftl::sf::diag::Language::Both);
    SinkSwapContext* current = new SinkSwapContext();
    ftl::sf::diag::SetSink(&ConcurrentSinkCallback, current);
    std::atomic<bool> stop{false};
    ftl::mt::Thread spammer([&]() {
        while (!stop.load(std::memory_order_relaxed)) {
            ftl::sf::diag::Report(ftl::sf::diag::Severity::Info, "SF-SINK-STRESS",
                             "Concurrent sink test message.",
                             "Сообщение теста конкурентного sink.");
        }
    });
    for (int i = 0; i < 200; ++i) {
        SinkSwapContext* next = new SinkSwapContext();
        ftl::sf::diag::SetSink(&ConcurrentSinkCallback, next);
        delete current;
        current = next;
    }
    stop.store(true, std::memory_order_relaxed);
    spammer.join();
    ftl::sf::diag::SetSink(nullptr, nullptr);
    delete current;
    ftl::sf::diag::ResetStats();
}

struct ReentrantBarrierContext {
    std::atomic<int> Entered{0};
    std::atomic<u32> Swapped{0};
};

[[maybe_unused]] void ReentrantBarrierSink(const char* text, ftl::sf::usize length,
                          void* user) noexcept {
    (void)text;
    (void)length;
    ReentrantBarrierContext* context =
        static_cast<ReentrantBarrierContext*>(user);
    context->Entered.fetch_add(1, std::memory_order_acq_rel);
    while (context->Entered.load(std::memory_order_acquire) < 2) {
        ftl::mt::ThisThread::yield();
    }
    // Reentrant SetSink must return without waiting on the other callback.
    ftl::sf::diag::SetSink(nullptr, nullptr);
    context->Swapped.fetch_add(1, std::memory_order_relaxed);
}

[[maybe_unused]] void NoopSink(const char*, ftl::sf::usize, void*) noexcept {}

void TestReentrantSinkSet() {
    ftl::sf::diag::SetEnabled(true);
    ftl::sf::diag::SetMinSeverity(ftl::sf::diag::Severity::Info);
    ftl::sf::diag::SetLanguage(ftl::sf::diag::Language::Both);
    ftl::sf::diag::SetSink(&NoopSink, nullptr);
    ftl::sf::diag::ResetBanner();
    ftl::sf::diag::PrintBanner();
    ReentrantBarrierContext barrier;
    ftl::sf::diag::SetSink(&ReentrantBarrierSink, &barrier);
    ftl::mt::Thread first([&]() {
        ftl::sf::diag::Report(ftl::sf::diag::Severity::Info, "SF-SINK-R1",
                         "first reentrant callback", "первый callback");
    });
    ftl::mt::Thread second([&]() {
        ftl::sf::diag::Report(ftl::sf::diag::Severity::Info, "SF-SINK-R2",
                         "second reentrant callback", "второй callback");
    });
    first.join();
    second.join();
    CHECK(barrier.Entered.load() == 2);
    CHECK(barrier.Swapped.load() == 2);
    ftl::sf::diag::SetSink(nullptr, nullptr);
    ftl::sf::diag::ResetStats();
}

struct BannerSwapContext {
    SinkSwapContext* Next;
    std::atomic<int>* OldCalls;
};

[[maybe_unused]] void BannerSwapSink(const char* text, ftl::sf::usize length, void* user) noexcept {
    (void)text;
    (void)length;
    BannerSwapContext* context = static_cast<BannerSwapContext*>(user);
    context->OldCalls->fetch_add(1, std::memory_order_relaxed);
    SinkSwapContext* next = context->Next;
    // Replace sink from inside the banner callback, then free the old context.
    ftl::sf::diag::SetSink(&ConcurrentSinkCallback, next);
    delete context;
}

void TestBannerReentrantSinkSwap() {
    if constexpr (ftl::sf::kContractLogging) {
        ftl::sf::diag::SetEnabled(true);
        ftl::sf::diag::SetMinSeverity(ftl::sf::diag::Severity::Info);
        ftl::sf::diag::SetLanguage(ftl::sf::diag::Language::Both);
        SinkSwapContext* next = new SinkSwapContext();
        std::atomic<int> oldCalls{0};
        BannerSwapContext* context = new BannerSwapContext();
        context->Next = next;
        context->OldCalls = &oldCalls;
        ftl::sf::diag::ResetBanner();
        ftl::sf::diag::SetSink(&BannerSwapSink, context);
        ftl::sf::diag::Report(ftl::sf::diag::Severity::Info, "SF-BANNER-SWAP",
                         "banner then message", "баннер затем сообщение");
        CHECK(oldCalls.load() == 1);
        CHECK(next->Calls.load() == 1);
        ftl::sf::diag::SetSink(nullptr, nullptr);
        delete next;
        ftl::sf::diag::ResetStats();
    }
}

} // namespace

int main() {
    TestTypesAndPolicy();
    TestDiagnostics();
    TestClock();
    TestHeavyAllocatorDiagnostics();
    TestConcurrentSinkSwap();
    TestReentrantSinkSet();
    TestBannerReentrantSinkSwap();
    std::printf("sf core tests passed (%d checks)\n", gChecks);
    return 0;
}
