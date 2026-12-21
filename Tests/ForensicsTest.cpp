// Unit tests for SF forensics, shadow allocation tracking, audit mode,
// deterministic correlation analysis and Release soft containment.
// Uses test-only CRT/POSIX facilities; library headers remain FTL-only.

#include "advice.hpp"
#include "alloc.hpp"
#include "config.hpp"
#include "containment.hpp"
#include "contract.hpp"
#include "diagnostics.hpp"
#include "forensics.hpp"
#include "array.hpp"
#include "span.hpp"
#include "list.hpp"
#include "optional.hpp"
#include "deque.hpp"
#include "vector.hpp"

#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {

int gFailures = 0;

void FailCheck(bool condition, const char* expression, const char* file,
               int line) noexcept {
    if (condition) {
        return;
    }
    ++gFailures;
    std::fprintf(stderr, "FAIL %s:%d: %s\n", file, line, expression);
}

#define CHECK(condition) \
    FailCheck(static_cast<bool>(condition), #condition, __FILE__, __LINE__)

#define CHECK_MSG(condition, label) \
    do { \
        FailCheck(static_cast<bool>(condition), (label), __FILE__, __LINE__); \
    } while (false)

bool Contains(const char* text, const char* needle) noexcept {
    return text != nullptr && needle != nullptr &&
           std::strstr(text, needle) != nullptr;
}

char gCaptured[32768];
ftl::sf::usize gCapturedLength = 0;
int gSinkCalls = 0;

void CaptureSink(const char* message, ftl::sf::usize length,
                 void*) noexcept {
    ++gSinkCalls;
    if (message == nullptr || length == 0) {
        return;
    }
    const std::size_t available =
        (sizeof(gCaptured) - 1) - static_cast<std::size_t>(gCapturedLength);
    const std::size_t count = static_cast<std::size_t>(length);
    const std::size_t copy = count < available ? count : available;
    if (copy > 0) {
        std::memcpy(gCaptured + gCapturedLength, message, copy);
        gCapturedLength += static_cast<ftl::sf::usize>(copy);
    }
    gCaptured[gCapturedLength] = '\0';
}

void ResetCapture() noexcept {
    gCaptured[0] = '\0';
    gCapturedLength = 0;
    gSinkCalls = 0;
}

std::atomic<unsigned> gDiagCount{0};

void QuietDiagSink(const char*, ftl::sf::usize, void*) noexcept {
    gDiagCount.fetch_add(1, std::memory_order_relaxed);
}

void UseCapture() noexcept {
    ftl::sf::contract::ResetContractHooks();
    ftl::sf::contract::SetContractSink(&CaptureSink, nullptr);
    ftl::sf::diag::SetSink(&QuietDiagSink, nullptr);
    ftl::sf::diag::SetEnabled(true);
    ftl::sf::diag::SetMinSeverity(ftl::sf::diag::Severity::Info);
    ResetCapture();
}

[[maybe_unused]] ftl::sf::forensics::Finding* FindKind(
    ftl::sf::forensics::Report& report,
    ftl::sf::forensics::BugClass kind) noexcept {
    for (ftl::sf::usize i = 0; i < report.Count; ++i) {
        if (report.Findings[i].Kind == kind) {
            return &report.Findings[i];
        }
    }
    return nullptr;
}

#ifndef NDEBUG

// Shadow tracker is bounded: filling beyond capacity must not crash or emit a
// false invalid-free event, and freeing all valid blocks must stay contained.
void TestShadowTrackerCapacity() {
    static void* blocks[5200];
    constexpr int kCount = 5200;
    UseCapture();
    ftl::sf::forensics::Reset();
    ftl::sf::forensics::SetAuditMode(true);
    for (int i = 0; i < kCount; ++i) {
        blocks[i] = ftl::sf::AllocBytes(16);
        CHECK(blocks[i] != nullptr);
    }
    const ftl::sf::forensics::ShadowStats stats =
        ftl::sf::forensics::GetShadowStats();
    CHECK(stats.Capacity == ftl::sf::forensics::kShadowCapacity);
    CHECK(stats.Overflowed || stats.Dropped > 0);
    CHECK(stats.Live <= stats.Capacity);
    for (int i = 0; i < kCount; ++i) {
        ftl::sf::FreeBytes(blocks[i]);
    }
    ftl::sf::forensics::Report report = ftl::sf::forensics::Analyze();
    CHECK_MSG(report.Count == 0, "capacity overflow produced no false event");
    CHECK(gCapturedLength == 0);
    ftl::sf::forensics::Reset();
    const ftl::sf::forensics::ShadowStats cleared =
        ftl::sf::forensics::GetShadowStats();
    CHECK(cleared.Live == 0 && cleared.Freed == 0 && !cleared.Overflowed);
    CHECK(cleared.Allocations == 0 && cleared.Dropped == 0);
}

struct RecordThreadArg {
    int index;
};

void* RecordThreadMain(void* raw) {
    RecordThreadArg* argument = static_cast<RecordThreadArg*>(raw);
    for (int i = 0; i < 120; ++i) {
        void* pointer = ftl::sf::AllocBytes(24);
        if (pointer != nullptr) {
            ftl::sf::FreeBytes(pointer);
        }
        ftl::sf::forensics::RecordOverflow(
            "thread overflow", "ForensicsTest.cpp",
            1900 + argument->index, "MT-OVERFLOW");
    }
    return nullptr;
}

void TestMultiThreadRecording() {
    UseCapture();
    ftl::sf::forensics::Reset();
    ftl::sf::forensics::SetEnabled(true);
    ftl::sf::forensics::SetAuditMode(false);
    RecordThreadArg first{0};
    RecordThreadArg second{1};
    pthread_t threads[2] = {pthread_t{}, pthread_t{}};
    CHECK(::pthread_create(&threads[0], nullptr, &RecordThreadMain, &first) == 0);
    CHECK(::pthread_create(&threads[1], nullptr, &RecordThreadMain, &second) == 0);
    CHECK(::pthread_join(threads[0], nullptr) == 0);
    CHECK(::pthread_join(threads[1], nullptr) == 0);
    ftl::sf::forensics::Report report = ftl::sf::forensics::Analyze();
    unsigned overflowTotal = 0;
    for (ftl::sf::usize i = 0; i < report.Count; ++i) {
        if (report.Findings[i].Kind ==
            ftl::sf::forensics::BugClass::Overflow) {
            overflowTotal += report.Findings[i].Count;
        }
    }
    CHECK(overflowTotal == 240);
    ftl::sf::forensics::Finding* overflow =
        FindKind(report, ftl::sf::forensics::BugClass::Overflow);
    CHECK(overflow != nullptr);
    if (overflow != nullptr) {
        CHECK(overflow->Confidence >= 85);
    }
    const ftl::sf::forensics::ShadowStats shadow =
        ftl::sf::forensics::GetShadowStats();
    CHECK(shadow.Allocations >= 240);
    CHECK(shadow.Frees >= 240);
    CHECK(shadow.Live == 0);
    ftl::sf::forensics::Reset();
}

struct RaceArg {
    ftl::sf::Vector<int>* vector;
};

void* RaceWorker(void* raw) {
    RaceArg* argument = static_cast<RaceArg*>(raw);
    (void)argument->vector->size();
    return nullptr;
}

void TestAuditHunt() {
    UseCapture();
    ftl::sf::forensics::Reset();
    ftl::sf::containment::ResetStats();
    ftl::sf::forensics::SetEnabled(true);
    ftl::sf::forensics::SetAuditMode(true);
    CHECK(ftl::sf::forensics::AuditMode());

    // 1. SF vector out-of-bounds access returns the sink in audit mode.
    int boundsSinkOk = 0;
    {
        ftl::sf::Vector<int> vector;
        CHECK(vector.push_back(11));
        ResetCapture();
        int& sink = vector[5];
        sink = 77;
        CHECK(&sink == &ftl::sf::detail::OutOfBoundsSink<int>());
        CHECK(vector.size() == 1 && vector[0] == 11);
        CHECK(gCapturedLength > 0);
        CHECK(Contains(gCaptured, "[FTL-CONT-"));
        boundsSinkOk = 1;
    }
    CHECK(boundsSinkOk == 1);

    // 2. Raw shadow double free is recorded and safely ignored.
    void* doublePointer = ftl::sf::AllocBytes(64);
    CHECK(doublePointer != nullptr);
    ftl::sf::FreeBytes(doublePointer);
    ResetCapture();
    ftl::sf::FreeBytes(doublePointer);
    CHECK(gCapturedLength > 0);
    CHECK(Contains(gCaptured, "double free"));

    // 3. Raw shadow invalid free (stack pointer) is recorded and rejected.
    int stackValue = 0;
    ResetCapture();
    ftl::sf::FreeBytes(&stackValue);
    CHECK(gCapturedLength > 0);
    CHECK(Contains(gCaptured, "unknown SF pointer"));

    // 4. Use-after-free through CheckRead/CheckWrite on a freed pointer.
    void* freedPointer = ftl::sf::AllocBytes(32);
    CHECK(freedPointer != nullptr);
    ftl::sf::FreeBytes(freedPointer);
    const bool readOk = ftl::sf::forensics::CheckRead(
        freedPointer, 0, 4, "ForensicsTest.cpp", 4242, "FORENSIC-UAF-TEST");
    const bool writeOk = ftl::sf::forensics::CheckWrite(
        freedPointer, 0, 4, "ForensicsTest.cpp", 4242, "FORENSIC-UAF-TEST");
    CHECK(!readOk && !writeOk);

    // 5. Deliberate leak (never freed, reported at FinalizeLeaks).
    void* leakedPointer = ftl::sf::AllocBytes(48);
    CHECK(leakedPointer != nullptr);

    // 6. Numeric overflow through a contract check (audit contains false).
    ResetCapture();
    const ftl::sf::usize huge = static_cast<ftl::sf::usize>(-1);
    const bool overflowOk = FTL_REQUIRE_MUL_OVERFLOW(huge, 2);
    CHECK(!overflowOk);
    CHECK(gCapturedLength > 0);
    CHECK(Contains(gCaptured, "[FTL-CONT-"));

    // 7. Real cross-thread SF vector access hook -> race event.
    {
        ftl::sf::advice::InstallHooks();
        ftl::sf::Vector<int> shared;
        CHECK(shared.push_back(7));
        RaceArg argument{&shared};
        pthread_t worker = pthread_t{};
        CHECK(::pthread_create(&worker, nullptr, &RaceWorker, &argument) == 0);
        CHECK(::pthread_join(worker, nullptr) == 0);
    }

    ftl::sf::forensics::FinalizeLeaks();
    ftl::sf::forensics::Report report = ftl::sf::forensics::Analyze();

    ftl::sf::forensics::Finding* bounds =
        FindKind(report, ftl::sf::forensics::BugClass::BoundsWrite);
    CHECK(bounds != nullptr);
    if (bounds != nullptr) {
        CHECK(bounds->Count == 1);
        CHECK(bounds->Confidence >= 90);
    }
    ftl::sf::forensics::Finding* doubleFree =
        FindKind(report, ftl::sf::forensics::BugClass::DoubleFree);
    CHECK(doubleFree != nullptr);
    if (doubleFree != nullptr) {
        CHECK(doubleFree->Count == 1);
        CHECK(doubleFree->Confidence >= 95);
    }
    ftl::sf::forensics::Finding* invalidFree =
        FindKind(report, ftl::sf::forensics::BugClass::InvalidFree);
    CHECK(invalidFree != nullptr);
    if (invalidFree != nullptr) {
        CHECK(invalidFree->Count == 1);
        CHECK(invalidFree->Confidence >= 95);
    }
    ftl::sf::forensics::Finding* uaf =
        FindKind(report, ftl::sf::forensics::BugClass::UseAfterFree);
    CHECK(uaf != nullptr);
    if (uaf != nullptr) {
        CHECK(uaf->Count == 2);
        CHECK(uaf->Confidence >= 95);
        CHECK(uaf->HasChain);
        CHECK(uaf->CauseFile != nullptr);
        CHECK(uaf->ChainRuleId != nullptr);
    }
    ftl::sf::forensics::Finding* leak =
        FindKind(report, ftl::sf::forensics::BugClass::Leak);
    CHECK(leak != nullptr);
    if (leak != nullptr) {
        CHECK(leak->Count == 1);
        CHECK(leak->Confidence >= 80);
    }
    ftl::sf::forensics::Finding* overflow =
        FindKind(report, ftl::sf::forensics::BugClass::Overflow);
    CHECK(overflow != nullptr);
    if (overflow != nullptr) {
        CHECK(overflow->Count == 1);
        CHECK(overflow->Confidence >= 85);
    }
    ftl::sf::forensics::Finding* race =
        FindKind(report, ftl::sf::forensics::BugClass::DataRace);
    CHECK(race != nullptr);
    if (race != nullptr) {
        CHECK(race->Count == 1);
        CHECK(race->Confidence >= 85);
    }
    CHECK(report.Count == 7);
    CHECK(ftl::sf::forensics::RootCause(report) ==
          ftl::sf::forensics::BugClass::UseAfterFree);
    CHECK(std::strcmp(ftl::sf::forensics::RootCauseCode(report),
                      "FORENSIC-UAF-TEST") == 0);

    char first[16384];
    char second[16384];
    const ftl::sf::usize firstLength = ftl::sf::forensics::FormatReport(
        report, first, sizeof(first));
    const ftl::sf::forensics::Report reportAgain =
        ftl::sf::forensics::Analyze();
    const ftl::sf::usize secondLength = ftl::sf::forensics::FormatReport(
        reportAgain, second, sizeof(second));
    CHECK(firstLength == secondLength);
    CHECK(std::strcmp(first, second) == 0);
    CHECK(Contains(first, "[FTL-FORENSIC]"));
    CHECK(Contains(first, " EN: "));
    CHECK(Contains(first, " | RU: "));
    CHECK(Contains(first, "FIX: EN: "));
    CHECK(Contains(first, " | RU: "));
    CHECK(Contains(first, "FORENSIC-HEUR-"));
    CHECK(Contains(first, "BoundsWrite"));
    CHECK(Contains(first, "UseAfterFree"));
    CHECK(Contains(first, "DoubleFree"));
    CHECK(Contains(first, "InvalidFree"));
    CHECK(Contains(first, "Leak"));
    CHECK(Contains(first, "Overflow"));
    CHECK(Contains(first, "DataRace"));
    CHECK(Contains(first, "chain: Free@"));

    UseCapture();
    ftl::sf::forensics::EmitReport(report);
    CHECK(gSinkCalls > 0);
    CHECK(Contains(gCaptured, "[FTL-FORENSIC]"));
    CHECK(Contains(gCaptured, "FORENSIC-HEUR-"));

    // Reset and reuse audit mode and RAII scope.
    ftl::sf::forensics::Reset();
    CHECK(!ftl::sf::forensics::AuditMode());
    CHECK(ftl::sf::forensics::Analyze().Count == 0);
    {
        ftl::sf::forensics::AuditScope scope;
        CHECK(ftl::sf::forensics::AuditMode());
        ftl::sf::forensics::RecordOverflow("scope overflow",
                                           "ForensicsTest.cpp", 5000,
                                           "SCOPE-OVERFLOW");
    }
    CHECK(!ftl::sf::forensics::AuditMode());
    ftl::sf::forensics::Report scopeReport = ftl::sf::forensics::Analyze();
    CHECK(FindKind(scopeReport, ftl::sf::forensics::BugClass::Overflow) !=
          nullptr);
    const ftl::sf::containment::Stats containmentStats =
        ftl::sf::containment::GetStats();
    CHECK(containmentStats.Total > 0);
    CHECK(containmentStats.Contained > 0);
    ftl::sf::forensics::Reset();
    ftl::sf::containment::ResetStats();
}

struct ConcurrentFreeArg {
    void* pointer;
    std::atomic<int>* ready;
};

void* ConcurrentFreeWorker(void* raw) {
    ConcurrentFreeArg* argument = static_cast<ConcurrentFreeArg*>(raw);
    while (argument->ready->load(std::memory_order_acquire) == 0) {
        sched_yield();
    }
    ftl::sf::FreeBytes(argument->pointer);
    return nullptr;
}

void TestForensicsRegressions() {
    UseCapture();
    // Const vector operator[] out-of-bounds is classified as a read, not a write.
    ftl::sf::forensics::Reset();
    ftl::sf::forensics::SetAuditMode(true);
    {
        ftl::sf::Vector<int> vector;
        CHECK(vector.push_back(7));
        const ftl::sf::Vector<int>& constVector = vector;
        const int& sink = constVector[3];
        CHECK(&sink == &ftl::sf::detail::OutOfBoundsConstSink<int>());
        ftl::sf::forensics::Report boundsReport =
            ftl::sf::forensics::Analyze();
        CHECK(FindKind(boundsReport, ftl::sf::forensics::BugClass::BoundsRead) !=
              nullptr);
        CHECK(FindKind(boundsReport,
                       ftl::sf::forensics::BugClass::BoundsWrite) == nullptr);
    }
    ftl::sf::forensics::Reset();

    const auto analyzeReadOnly = []() {
        ftl::sf::forensics::Report report =
            ftl::sf::forensics::Analyze();
        return FindKind(report, ftl::sf::forensics::BugClass::BoundsRead) !=
                   nullptr &&
               FindKind(report, ftl::sf::forensics::BugClass::BoundsWrite) ==
                   nullptr;
    };
    const auto analyzeWriteOnly = []() {
        ftl::sf::forensics::Report report =
            ftl::sf::forensics::Analyze();
        return FindKind(report, ftl::sf::forensics::BugClass::BoundsWrite) !=
                   nullptr &&
               FindKind(report, ftl::sf::forensics::BugClass::BoundsRead) ==
                   nullptr;
    };

    const char* const readCodes[] = {
        "CONT-06R", "CONT-07", "CONT-15R", "CONT-16", "CONT-19R",
        "CONT-20R", "CONT-32R", "CONT-33", "CONT-35R", "CONT-36",
        "CONT-38R", "CONT-39R"};
    for (const char* code : readCodes) {
        ftl::sf::forensics::Reset();
        ftl::sf::forensics::SetAuditMode(true);
        (void)FTL_CONTRACT_FAIL(code, "read", "чтение", "fix", "фикс");
        CHECK(analyzeReadOnly());
    }
    ftl::sf::forensics::Reset();

    const char* const writeCodes[] = {
        "CONT-06", "CONT-15", "CONT-19", "CONT-20", "CONT-32",
        "CONT-35", "CONT-38", "CONT-39"};
    for (const char* code : writeCodes) {
        ftl::sf::forensics::Reset();
        ftl::sf::forensics::SetAuditMode(true);
        (void)FTL_CONTRACT_FAIL(code, "write", "запись", "fix", "фикс");
        CHECK(analyzeWriteOnly());
    }
    ftl::sf::forensics::Reset();

    ftl::sf::forensics::SetAuditMode(true);
    {
        ftl::sf::Array<int, 2> array;
        const ftl::sf::Array<int, 2>& constArray = array;
        const int& sink = constArray[5];
        CHECK(&sink == &ftl::sf::detail::OutOfBoundsConstSink<int>());
        CHECK(analyzeReadOnly());
        CHECK(constArray.at(5) == nullptr);
        CHECK(analyzeReadOnly());
    }
    ftl::sf::forensics::Reset();
    ftl::sf::forensics::SetAuditMode(true);
    {
        int data[2] = {0, 0};
        ftl::sf::Span<int> span(data, 2);
        span[5] = 42;
        CHECK(analyzeWriteOnly());
    }
    ftl::sf::forensics::Reset();
    ftl::sf::forensics::SetAuditMode(true);
    {
        int data[2] = {0, 0};
        ftl::sf::Span<const int> constSpan(data, 2);
        const int& sink = constSpan[5];
        CHECK(&sink == &ftl::sf::detail::OutOfBoundsConstSink<const int>());
        CHECK(analyzeReadOnly());
        CHECK(constSpan.at(5) == nullptr);
        CHECK(analyzeReadOnly());
    }
    ftl::sf::forensics::Reset();
    ftl::sf::forensics::SetAuditMode(true);
    {
        ftl::sf::List<int> list;
        const ftl::sf::List<int>& constList = list;
        const int& frontSink = constList.front();
        const int& backSink = constList.back();
        CHECK(&frontSink == &ftl::sf::detail::OutOfBoundsConstSink<int>());
        CHECK(&backSink == &ftl::sf::detail::OutOfBoundsConstSink<int>());
        CHECK(analyzeReadOnly());
    }
    ftl::sf::forensics::Reset();
    ftl::sf::forensics::SetAuditMode(true);
    {
        ftl::sf::Optional<int> optional;
        const ftl::sf::Optional<int>& constOptional = optional;
        const int& sink = constOptional.value();
        CHECK(&sink == &ftl::sf::detail::OutOfBoundsConstSink<int>());
        CHECK(analyzeReadOnly());
    }
    ftl::sf::forensics::Reset();
    ftl::sf::forensics::SetAuditMode(true);
    {
        ftl::sf::Deque<int> deque;
        const ftl::sf::Deque<int>& constDeque = deque;
        const int& sink = constDeque[0];
        CHECK(&sink == &ftl::sf::detail::OutOfBoundsConstSink<int>());
        CHECK(analyzeReadOnly());
        CHECK(constDeque.at(0) == nullptr);
        CHECK(analyzeReadOnly());
    }
    ftl::sf::forensics::Reset();
    // Disabled tracking must not turn a valid SF allocation into a false
    // invalid-free when tracking is re-enabled before release.
    ftl::sf::forensics::Reset();
    ftl::sf::forensics::SetEnabled(false);
    void* hidden = ftl::sf::AllocBytes(32);
    CHECK(hidden != nullptr);
    ftl::sf::forensics::SetEnabled(true);
    ResetCapture();
    ftl::sf::FreeBytes(hidden);
    CHECK(gCapturedLength == 0);
    CHECK(ftl::sf::forensics::Analyze().Count == 0);

    // Leak marker is cleared when a shadow slot is reused for a new block.
    ftl::sf::forensics::Reset();
    ftl::sf::forensics::SetAuditMode(true);
    void* leaked = ftl::sf::AllocBytes(16);
    CHECK(leaked != nullptr);
    ftl::sf::forensics::FinalizeLeaks();
    ftl::sf::FreeBytes(leaked);
    void* reused = ftl::sf::AllocBytes(16);
    CHECK(reused != nullptr);
    ftl::sf::forensics::FinalizeLeaks();
    ftl::sf::forensics::Report leakReport =
        ftl::sf::forensics::Analyze();
    const ftl::sf::forensics::Finding* leakFinding =
        FindKind(leakReport, ftl::sf::forensics::BugClass::Leak);
    CHECK(leakFinding != nullptr && leakFinding->Count >= 2);
    ftl::sf::FreeBytes(reused);

    // Two threads freeing the same SF block: exactly one deallocates it and
    // the other is contained as a double-free instead of corrupting the heap.
    ftl::sf::forensics::Reset();
    ftl::sf::forensics::SetAuditMode(true);
    void* racePointer = ftl::sf::AllocBytes(64);
    CHECK(racePointer != nullptr);
    std::atomic<int> ready{0};
    ConcurrentFreeArg arg{racePointer, &ready};
    pthread_t first = pthread_t{};
    pthread_t second = pthread_t{};
    CHECK(::pthread_create(&first, nullptr, &ConcurrentFreeWorker, &arg) == 0);
    CHECK(::pthread_create(&second, nullptr, &ConcurrentFreeWorker, &arg) == 0);
    ready.store(1, std::memory_order_release);
    CHECK(::pthread_join(first, nullptr) == 0);
    CHECK(::pthread_join(second, nullptr) == 0);
    ftl::sf::forensics::Report raceReport =
        ftl::sf::forensics::Analyze();
    CHECK(FindKind(raceReport, ftl::sf::forensics::BugClass::DoubleFree) !=
          nullptr);

    // Overlapping audit scopes keep audit mode active until the last exits.
    ftl::sf::forensics::Reset();
    std::atomic<int> entered{0};
    std::atomic<int> release{0};
    struct ScopeThreadArg {
        std::atomic<int>* entered;
        std::atomic<int>* release;
    };
    ScopeThreadArg scopeArg{&entered, &release};
    const auto scopeWorker = [](void* raw) -> void* {
        ScopeThreadArg* value = static_cast<ScopeThreadArg*>(raw);
        {
            ftl::sf::forensics::AuditScope scope;
            value->entered->fetch_add(1, std::memory_order_release);
            while (value->release->load(std::memory_order_acquire) == 0) {
                sched_yield();
            }
            if (!ftl::sf::forensics::AuditMode()) {
                value->entered->store(-1, std::memory_order_release);
            }
        }
        return nullptr;
    };
    pthread_t scopeA = pthread_t{};
    CHECK(::pthread_create(&scopeA, nullptr, scopeWorker, &scopeArg) == 0);
    while (entered.load(std::memory_order_acquire) != 1) {
        sched_yield();
    }
    {
        ftl::sf::forensics::AuditScope outer;
        release.store(1, std::memory_order_release);
        CHECK(::pthread_join(scopeA, nullptr) == 0);
        CHECK(ftl::sf::forensics::AuditMode());
        CHECK(entered.load(std::memory_order_acquire) == 1);
    }
    CHECK(!ftl::sf::forensics::AuditMode());
    ftl::sf::forensics::Reset();
    ftl::sf::containment::ResetStats();
}

void TestCausalChainsAndClasses() {
    UseCapture();
    ftl::sf::forensics::Reset();
    ftl::sf::forensics::SetAuditMode(true);

    ftl::sf::forensics::RecordBoundsWrite(
        nullptr, 0, 8, "ForensicsTest.cpp", 6001, "BOUNDS-SEED");
    ftl::sf::forensics::RecordCorruption(
        nullptr, 0, "tail canary", "ForensicsTest.cpp", 6002, "CANARY-SEED");
    ftl::sf::forensics::Report report = ftl::sf::forensics::Analyze();
    ftl::sf::forensics::Finding* corruption =
        FindKind(report, ftl::sf::forensics::BugClass::Corruption);
    CHECK(corruption != nullptr);
    if (corruption != nullptr) {
        CHECK(corruption->HasChain);
        CHECK(corruption->ChainFrom ==
              ftl::sf::forensics::BugClass::BoundsWrite);
        CHECK(Contains(corruption->ChainRuleId, "CHAIN-OOB-CORRUPTION"));
        CHECK(corruption->Confidence >= 95);
    }
    CHECK(ftl::sf::forensics::RootCause(report) ==
          ftl::sf::forensics::BugClass::BoundsWrite);
    char text[8192];
    (void)ftl::sf::forensics::FormatReport(report, text, sizeof(text));
    CHECK(Contains(text, "chain: BoundsWrite -> Corruption"));
    CHECK(Contains(text, "FORENSIC-HEUR-CHAIN-OOB-CORRUPTION"));

    ftl::sf::forensics::Reset();
    ftl::sf::forensics::SetAuditMode(true);
    ftl::sf::forensics::RecordRace(
        nullptr, "cross-thread size", "ForensicsTest.cpp", 6010);
    ftl::sf::forensics::RecordCorruption(
        nullptr, 0, "metadata", "ForensicsTest.cpp", 6011, "META-SEED");
    report = ftl::sf::forensics::Analyze();
    corruption = FindKind(report, ftl::sf::forensics::BugClass::Corruption);
    CHECK(corruption != nullptr);
    if (corruption != nullptr) {
        CHECK(corruption->HasChain);
        CHECK(corruption->ChainFrom ==
              ftl::sf::forensics::BugClass::DataRace);
        CHECK(Contains(corruption->ChainRuleId, "CHAIN-RACE-CORRUPTION"));
    }
    CHECK(ftl::sf::forensics::RootCause(report) ==
          ftl::sf::forensics::BugClass::DataRace);

    ftl::sf::forensics::Reset();
    ftl::sf::forensics::SetAuditMode(true);
    ftl::sf::forensics::RecordBoundsRead(
        nullptr, 0, 1, "ForensicsTest.cpp", 6020, "READ-SEED");
    ftl::sf::forensics::RecordUninitializedRead(
        nullptr, 0, 1, "ForensicsTest.cpp", 6021, "UNINIT-SEED");
    ftl::sf::forensics::RecordNullAccess(
        nullptr, "ForensicsTest.cpp", 6022, "NULL-SEED");
    ftl::sf::forensics::RecordAliasing(
        nullptr, reinterpret_cast<const void*>(16), "ForensicsTest.cpp",
        6023, "ALIAS-SEED");
    report = ftl::sf::forensics::Analyze();
    CHECK(FindKind(report, ftl::sf::forensics::BugClass::BoundsRead) != nullptr);
    CHECK(FindKind(report, ftl::sf::forensics::BugClass::UninitializedRead) !=
          nullptr);
    CHECK(FindKind(report, ftl::sf::forensics::BugClass::NullAccess) != nullptr);
    CHECK(FindKind(report, ftl::sf::forensics::BugClass::Aliasing) != nullptr);
    CHECK(report.Count == 4);
    ftl::sf::forensics::Reset();
}

int gChildPipeFd = -1;

void ChildPipeSink(const char* message, ftl::sf::usize length,
                   void*) noexcept {
    if (message == nullptr || length == 0) {
        return;
    }
    const char* cursor = message;
    ftl::sf::usize remaining = length;
    while (remaining > 0) {
        const ssize_t written = ::write(gChildPipeFd, cursor,
                                        static_cast<std::size_t>(remaining));
        if (written <= 0) {
            break;
        }
        const ftl::sf::usize step = static_cast<ftl::sf::usize>(written);
        cursor += step;
        remaining -= step;
    }
}

struct ChildResult {
    bool signaled;
    int termSignal;
    bool exited;
    int exitCode;
    char output[4096];
    std::size_t length;
};

ChildResult RunDefaultFailFastChild() {
    ChildResult result{};
    int pipeEnds[2] = {-1, -1};
    if (::pipe(pipeEnds) != 0) {
        CHECK_MSG(false, "pipe failed");
        return result;
    }
    ftl::sf::forensics::Reset();
    const pid_t pid = ::fork();
    if (pid < 0) {
        ::close(pipeEnds[0]);
        ::close(pipeEnds[1]);
        CHECK_MSG(false, "fork failed");
        return result;
    }
    if (pid == 0) {
        struct rlimit coreLimit{0, 0};
        (void)::setrlimit(RLIMIT_CORE, &coreLimit);
        ::close(pipeEnds[0]);
        gChildPipeFd = pipeEnds[1];
        ftl::sf::contract::ResetContractHooks();
        ftl::sf::contract::SetContractSink(&ChildPipeSink, nullptr);
        ftl::sf::diag::SetEnabled(false);
        ftl::sf::Vector<int> vector;
        if (vector.push_back(1)) {
            int& sink = vector[5];
            sink = 9;
        }
        ::_exit(0);
    }
    ::close(pipeEnds[1]);
    char chunk[512];
    for (;;) {
        const ssize_t count =
            ::read(pipeEnds[0], chunk, sizeof(chunk));
        if (count > 0) {
            const std::size_t step = static_cast<std::size_t>(count);
            const std::size_t room = sizeof(result.output) - 1 - result.length;
            const std::size_t copy = step < room ? step : room;
            if (copy > 0) {
                std::memcpy(result.output + result.length, chunk, copy);
                result.length += copy;
            }
            result.output[result.length] = '\0';
        } else if (count < 0 && errno == EINTR) {
            continue;
        } else {
            break;
        }
    }
    ::close(pipeEnds[0]);
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    result.signaled = WIFSIGNALED(status) != 0;
    result.termSignal = result.signaled ? WTERMSIG(status) : 0;
    result.exited = WIFEXITED(status) != 0;
    result.exitCode = result.exited ? WEXITSTATUS(status) : -1;
    return result;
}

void TestDefaultFailFast() {
    const ChildResult child = RunDefaultFailFastChild();
    CHECK_MSG(child.signaled, "default Debug fail-fast traps");
    if (child.signaled) {
        CHECK_MSG(child.termSignal == SIGILL || child.termSignal == SIGTRAP,
                  "Debug trap signal");
    }
    CHECK(child.length > 0 && Contains(child.output, "[FTL-CONT-"));
    CHECK(Contains(child.output, " EN: "));
    CHECK(Contains(child.output, " | RU: "));
    CHECK(Contains(child.output, " | FIX: EN: "));
}

#endif // !NDEBUG

#ifdef NDEBUG

void TestReleaseContainment() {
    UseCapture();
    ftl::sf::containment::ResetStats();

    ftl::sf::Vector<int> vector;
    CHECK(vector.push_back(10));
    CHECK(vector.push_back(20));
    ResetCapture();
    const ftl::sf::containment::Stats before =
        ftl::sf::containment::GetStats();
    int& sink = vector[5];
    sink = 999;
    const ftl::sf::containment::Stats after =
        ftl::sf::containment::GetStats();
    CHECK(&sink == &ftl::sf::detail::OutOfBoundsSink<int>());
    CHECK(vector.size() == 2 && vector[0] == 10 && vector[1] == 20);
    CHECK(after.Total == before.Total + 1);
    CHECK(after.ByKind[static_cast<ftl::sf::usize>(
              ftl::sf::containment::BugKind::Bounds)] >= 1);
    CHECK(after.ByAction[static_cast<ftl::sf::usize>(
              ftl::sf::containment::Action::UseSink)] >= 1);
    CHECK(after.Logged >= 1);
    CHECK(gSinkCalls >= 1);
    CHECK(Contains(gCaptured, "[FTL-CONT-"));
    CHECK(Contains(gCaptured, " EN: "));
    CHECK(Contains(gCaptured, " | RU: "));
    CHECK(Contains(gCaptured, " | FIX: EN: "));
    CHECK(Contains(gCaptured, " | RU: "));
    CHECK(Contains(gCaptured, "Vector index out of range"));
    CHECK(Contains(gCaptured, "Индекс Vector вне диапазона"));

    if constexpr (ftl::sf::kHeavyChecks) {
        UseCapture();
        ftl::sf::containment::ResetStats();
        void* pointer = ftl::sf::AllocBytes(64);
        CHECK(pointer != nullptr);
        ftl::sf::FreeBytes(pointer);
        ResetCapture();
        const ftl::sf::containment::Stats beforeDouble =
            ftl::sf::containment::GetStats();
        ftl::sf::FreeBytes(pointer);
        const ftl::sf::containment::Stats afterDouble =
            ftl::sf::containment::GetStats();
        CHECK(afterDouble.Total == beforeDouble.Total + 1);
        CHECK(afterDouble.ByKind[static_cast<ftl::sf::usize>(
                  ftl::sf::containment::BugKind::Lifetime)] >= 1);
        CHECK(gSinkCalls > 0);
        CHECK(Contains(gCaptured, "double free"));
        CHECK(Contains(gCaptured, "повторное освобождение (double free)"));
    }

    UseCapture();
    ftl::sf::containment::ResetStats();
    const ftl::sf::usize huge = static_cast<ftl::sf::usize>(-1);
    const bool overflowOk = FTL_REQUIRE_MUL_OVERFLOW(huge, 2);
    const ftl::sf::containment::Stats overflowStats =
        ftl::sf::containment::GetStats();
    CHECK(!overflowOk);
    CHECK(overflowStats.Total == 1);
    CHECK(overflowStats.ByKind[static_cast<ftl::sf::usize>(
              ftl::sf::containment::BugKind::Overflow)] == 1);
    CHECK(gSinkCalls >= 1);
    CHECK(Contains(gCaptured, " EN: "));
    CHECK(Contains(gCaptured, " | RU: "));

    ResetCapture();
    const ftl::sf::usize checked =
        FTL_CHECKED_INDEX(5, 3);
    CHECK(checked == ftl::sf::contract::kInvalidContractIndex);
    CHECK(Contains(gCaptured, "[FTL-CONT-"));

    ftl::sf::containment::ResetStats();
    ResetCapture();
    const ftl::sf::contract::Failure repeated =
        ftl::sf::contract::MakeFailure(
            "ForensicsTest.cpp", 7000, 0,
            ftl::sf::contract::Kind::Overflow, "RATE-TEST", "expr",
            "rate en", "rate ru", "rate fix en", "rate fix ru", false);
    for (int i = 0; i < 6000; ++i) {
        ftl::sf::contract::LogFailure(repeated);
    }
    const ftl::sf::containment::Stats rateStats =
        ftl::sf::containment::GetStats();
    CHECK(rateStats.Total == 6000);
    CHECK(rateStats.Suppressed > 0);
    CHECK(rateStats.Logged < rateStats.Total);
    CHECK(gSinkCalls > 0 && gSinkCalls < 6000);

    ftl::sf::contract::ResetContractHooks();
    ftl::sf::containment::ResetStats();
}

#endif // NDEBUG

} // namespace

int main() {
#ifndef NDEBUG
    TestShadowTrackerCapacity();
    TestMultiThreadRecording();
    TestAuditHunt();
    TestCausalChainsAndClasses();
    TestForensicsRegressions();
    TestDefaultFailFast();
    ftl::sf::forensics::Reset();
#else
    TestReleaseContainment();
#endif
    if (gFailures != 0) {
        std::fprintf(stderr, "ForensicsTest: %d failure(s)\n", gFailures);
        return 1;
    }
    std::printf("ForensicsTest: PASS\n");
    return 0;
}
