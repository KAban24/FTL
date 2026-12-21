// SF safety matrix: core vs SF tiers x Debug/Release workloads, hidden-bug
// audit hunt in Debug SF and soft-containment smoke in Release SF.
// FTL-only library includes; test uses chrono/cstdio and POSIX fork only.

#ifdef SF_MATRIX_CORE
#include "ftl.hpp"
#else
#include "ftl_sf.hpp"
#include "containment.hpp"
#include "forensics.hpp"
#endif

#include <chrono>
#include <cstdio>

#if !defined(SF_MATRIX_CORE) && !defined(NDEBUG)
#include <signal.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {

#ifdef SF_MATRIX_CORE
constexpr const char* kTierName = "CORE";
using MatrixVec = ftl::vector<ftl::Uint64>;
using MatrixMap = ftl::hashMap<ftl::Uint64, ftl::Uint32>;
using MatrixString = ftl::string;

inline void* MatrixAlloc(ftl::Size bytes) noexcept {
    return ftl::mt::alloc(bytes, ftl::mt::kAllocAlignment);
}

inline void MatrixFree(void* pointer) noexcept {
    ftl::mt::dealloc(pointer);
}
#else
constexpr const char* kTierName =
    ftl::sf::SafetyLevelName(ftl::sf::kSafetyLevel);
using MatrixVec = ftl::sf::Vector<ftl::Uint64>;
using MatrixMap = ftl::sf::HashMap<ftl::Uint64, ftl::Uint32>;
using MatrixString = ftl::sf::String;

inline void* MatrixAlloc(ftl::Size bytes) noexcept {
    return ftl::sf::AllocBytes(bytes);
}

inline void MatrixFree(void* pointer) noexcept {
    ftl::sf::FreeBytes(pointer);
}
#endif

#ifdef NDEBUG
constexpr const char* kBuildName = "Release";
#else
constexpr const char* kBuildName = "Debug";
#endif

inline ftl::Uint64 Mix(ftl::Uint64 hash, ftl::Uint64 value) noexcept {
    hash ^= value + 0x9e3779b97f4a7c15ull + (hash << 6) + (hash >> 2);
    return hash;
}

[[maybe_unused]] inline bool TextContains(const char* text,
                                          const char* needle) noexcept {
    if (text == nullptr || needle == nullptr) {
        return false;
    }
    if (needle[0] == '\0') {
        return true;
    }
    for (const char* start = text; *start != '\0'; ++start) {
        const char* left = start;
        const char* right = needle;
        while (*left != '\0' && *right != '\0' && *left == *right) {
            ++left;
            ++right;
        }
        if (*right == '\0') {
            return true;
        }
    }
    return false;
}

struct WorkResult {
    bool ok;
    ftl::Uint64 checksum;
    ftl::Size ops;
};

WorkResult WorkVector() {
    constexpr ftl::Size kCount = 100000;
    MatrixVec values;
    ftl::Uint64 checksum = 14695981039346656037ull;
    for (ftl::Size i = 0; i < kCount; ++i) {
        const ftl::Uint64 value = static_cast<ftl::Uint64>(i) * 3u + 1u;
        if (!values.push_back(value)) {
            return WorkResult{false, checksum, kCount};
        }
        checksum = Mix(checksum, value);
    }
    ftl::Uint64 sum = 0;
    for (ftl::Size i = 0; i < values.size(); ++i) {
        sum += values[i];
        checksum = Mix(checksum, values[i] ^ static_cast<ftl::Uint64>(i));
    }
    checksum = Mix(checksum, sum);
    checksum = Mix(checksum, static_cast<ftl::Uint64>(values.size()));
    return WorkResult{true, checksum, kCount * 2u};
}

WorkResult WorkHashMap() {
    constexpr ftl::Size kCount = 100000;
    MatrixMap map;
    ftl::Uint64 checksum = 14695981039346656037ull;
    for (ftl::Size i = 0; i < kCount; ++i) {
        const ftl::Uint64 key = static_cast<ftl::Uint64>(i) * 5u + 11u;
        const ftl::Uint32 value =
            static_cast<ftl::Uint32>((i * 7u + 3u) & 0xffffu);
        if (!map.insert(key, value)) {
            return WorkResult{false, checksum, kCount};
        }
    }
    for (ftl::Size i = 0; i < kCount; ++i) {
        const ftl::Uint64 key = static_cast<ftl::Uint64>(i) * 5u + 11u;
        const ftl::Uint32* found = map.find(key);
        const ftl::Uint32 expected =
            static_cast<ftl::Uint32>((i * 7u + 3u) & 0xffffu);
        if (found == nullptr || *found != expected) {
            return WorkResult{false, checksum, kCount * 2u};
        }
        checksum = Mix(checksum, *found);
    }
    for (ftl::Size i = 0; i < kCount; ++i) {
        const ftl::Uint64 key = static_cast<ftl::Uint64>(i) * 5u + 11u;
        if (!map.erase(key)) {
            return WorkResult{false, checksum, kCount * 2u + i};
        }
    }
    if (!map.empty()) {
        return WorkResult{false, checksum, kCount * 3u};
    }
    return WorkResult{true, checksum, kCount * 3u};
}

WorkResult WorkString() {
    constexpr ftl::Size kCount = 100000;
    MatrixString text;
    ftl::Uint64 checksum = 14695981039346656037ull;
    for (ftl::Size i = 0; i < kCount; ++i) {
        const char value = static_cast<char>('a' + (i % 26u));
        if (!text.push_back(value)) {
            return WorkResult{false, checksum, kCount};
        }
        checksum = Mix(checksum, static_cast<ftl::Uint64>(
                                     static_cast<unsigned char>(value)));
    }
    const ftl::Size found = text.find('z');
    const ftl::Size missing = text.find('@');
    MatrixString sub = text.substr(10, 64);
    if (sub.size() != 64 || text.size() != kCount ||
        found == static_cast<ftl::Size>(-1) ||
        missing != static_cast<ftl::Size>(-1)) {
        return WorkResult{false, checksum, kCount + 4u};
    }
    checksum = Mix(checksum, static_cast<ftl::Uint64>(found));
    checksum = Mix(checksum, static_cast<ftl::Uint64>(sub.data()[0]));
    checksum = Mix(checksum, static_cast<ftl::Uint64>(text.size()));
    return WorkResult{true, checksum, kCount + 4u};
}

WorkResult WorkAllocChurn() {
    constexpr ftl::Size kCount = 100000;
    ftl::Uint64 checksum = 14695981039346656037ull;
    for (ftl::Size i = 0; i < kCount; ++i) {
        const ftl::Size bytes = 16u + (i % 48u);
        void* block = MatrixAlloc(bytes);
        if (block == nullptr) {
            return WorkResult{false, checksum, i};
        }
        ftl::Uint8* bytesPtr = static_cast<ftl::Uint8*>(block);
        bytesPtr[0] = static_cast<ftl::Uint8>((i * 13u + 7u) & 0xffu);
        bytesPtr[bytes - 1] = static_cast<ftl::Uint8>(i & 0xffu);
        checksum = Mix(checksum, static_cast<ftl::Uint64>(bytesPtr[0]));
        checksum = Mix(checksum, static_cast<ftl::Uint64>(bytesPtr[bytes - 1]));
        MatrixFree(block);
    }
    return WorkResult{true, checksum, kCount};
}

struct TimedWork {
    WorkResult result;
    double nsPerOp;
};

template <typename Fn>
TimedWork RunTimed(Fn function, const char* name) {
    const auto start = std::chrono::steady_clock::now();
    const WorkResult result = function();
    const auto end = std::chrono::steady_clock::now();
    const double elapsed =
        std::chrono::duration<double, std::nano>(end - start).count();
    const double perOp =
        result.ops == 0
            ? 0.0
            : elapsed / static_cast<double>(result.ops);
    std::printf(
        "SF_MATRIX tier=%s build=%s workload=%s checksum=0x%016llx "
        "ns_per_op=%.3f\n",
        kTierName, kBuildName, name,
        static_cast<unsigned long long>(result.checksum), perOp);
    return TimedWork{result, perOp};
}

#ifndef SF_MATRIX_CORE
[[maybe_unused]] int gSilentDiagSink = 0;

void SilentDiagSink(const char*, ftl::sf::usize, void*) noexcept {
    ++gSilentDiagSink;
}

[[maybe_unused]] void SilentContractSink(const char*, ftl::sf::usize,
                                         void*) noexcept {
    ++gSilentDiagSink;
}
#endif

#if !defined(SF_MATRIX_CORE) && !defined(NDEBUG)

struct HiddenCounts {
    int seeded;
    int detected;
    const char* rootCode;
};

HiddenCounts SeedHiddenBugs() {
    HiddenCounts counts{0, 0, "NONE"};
    ftl::sf::forensics::Reset();
    ftl::sf::forensics::SetEnabled(true);
    ftl::sf::forensics::SetAuditMode(true);
    ftl::sf::contract::ResetContractHooks();
    ftl::sf::contract::SetContractSink(&SilentContractSink, nullptr);
    ftl::sf::diag::SetSink(&SilentDiagSink, nullptr);
    ftl::sf::diag::SetEnabled(false);

    {
        ftl::sf::Vector<int> vector;
        if (!vector.push_back(1)) {
            return counts;
        }
        int& sink = vector[5];
        if (&sink != &ftl::sf::detail::OutOfBoundsSink<int>()) {
            return counts;
        }
        ++counts.seeded;
    }

    void* doublePointer = ftl::sf::AllocBytes(32);
    if (doublePointer == nullptr) {
        return counts;
    }
    ftl::sf::FreeBytes(doublePointer);
    ftl::sf::FreeBytes(doublePointer);
    ++counts.seeded;

    int stackValue = 0;
    ftl::sf::FreeBytes(&stackValue);
    ++counts.seeded;

    void* freedPointer = ftl::sf::AllocBytes(24);
    if (freedPointer == nullptr) {
        return counts;
    }
    ftl::sf::FreeBytes(freedPointer);
    const bool readOk = ftl::sf::forensics::CheckRead(
        freedPointer, 0, 4, "SfMatrix.cpp", 0, "MATRIX-UAF");
    const bool writeOk = ftl::sf::forensics::CheckWrite(
        freedPointer, 0, 4, "SfMatrix.cpp", 0, "MATRIX-UAF");
    if (readOk || writeOk) {
        return counts;
    }
    ++counts.seeded;

    void* leakedPointer = ftl::sf::AllocBytes(48);
    if (leakedPointer == nullptr) {
        return counts;
    }
    ++counts.seeded;

    const ftl::Size huge = static_cast<ftl::Size>(-1);
    const bool overflowOk = FTL_REQUIRE_MUL_OVERFLOW(huge, 2);
    if (overflowOk) {
        return counts;
    }
    ++counts.seeded;

    {
        ftl::sf::advice::InstallHooks();
        ftl::sf::Vector<int> shared;
        if (!shared.push_back(5)) {
            return counts;
        }
        struct RaceArg {
            ftl::sf::Vector<int>* vector;
        } argument{&shared};
        ftl::mt::Thread worker([&argument]() noexcept {
            (void)argument.vector->size();
        });
        if (!worker.joinable()) {
            return counts;
        }
        worker.join();
        ++counts.seeded;
    }

    ftl::sf::forensics::FinalizeLeaks();
    ftl::sf::forensics::Report report = ftl::sf::forensics::Analyze();
    const ftl::sf::forensics::BugClass expected[] = {
        ftl::sf::forensics::BugClass::BoundsWrite,
        ftl::sf::forensics::BugClass::DoubleFree,
        ftl::sf::forensics::BugClass::InvalidFree,
        ftl::sf::forensics::BugClass::UseAfterFree,
        ftl::sf::forensics::BugClass::Leak,
        ftl::sf::forensics::BugClass::Overflow,
        ftl::sf::forensics::BugClass::DataRace
    };
    for (ftl::sf::usize i = 0; i < report.Count; ++i) {
        for (ftl::sf::usize j = 0; j < 7; ++j) {
            if (report.Findings[i].Kind == expected[j] &&
                report.Findings[i].Count > 0) {
                ++counts.detected;
            }
        }
    }
    counts.rootCode = ftl::sf::forensics::RootCauseCode(report);
    if (report.RootCause == ftl::sf::forensics::BugClass::None ||
        counts.rootCode == nullptr || counts.rootCode[0] == '\0') {
        counts.rootCode = "NONE";
    }
    return counts;
}

bool RunDebugFailFastForkCheck() {
    const pid_t pid = ::fork();
    if (pid < 0) {
        return false;
    }
    if (pid == 0) {
        struct rlimit coreLimit{0, 0};
        (void)::setrlimit(RLIMIT_CORE, &coreLimit);
        ftl::sf::forensics::Reset();
        ftl::sf::forensics::SetAuditMode(false);
        ftl::sf::contract::ResetContractHooks();
        ftl::sf::contract::SetContractSink(&SilentContractSink, nullptr);
        ftl::sf::diag::SetEnabled(false);
        ftl::sf::Vector<int> vector;
        if (vector.push_back(1)) {
            int& sink = vector[5];
            sink = 3;
        }
        ::_exit(0);
    }
    int status = 0;
    const pid_t waited = ::waitpid(pid, &status, 0);
    if (waited != pid) {
        return false;
    }
    if (!WIFSIGNALED(status)) {
        return false;
    }
    const int signal = WTERMSIG(status);
    return signal == SIGILL || signal == SIGTRAP;
}

#endif // SF debug

#if !defined(SF_MATRIX_CORE) && defined(NDEBUG)

char gCaptureBuffer[8192];
ftl::sf::usize gCaptureLength = 0;
int gCaptureCalls = 0;

void MatrixCaptureSink(const char* message, ftl::sf::usize length,
                       void*) noexcept {
    ++gCaptureCalls;
    if (message == nullptr || length == 0) {
        return;
    }
    ftl::sf::usize index = 0;
    while (index < length) {
        const ftl::sf::usize room =
            (sizeof(gCaptureBuffer) - 1) - gCaptureLength;
        if (room == 0) {
            break;
        }
        gCaptureBuffer[gCaptureLength] =
            message[index];
        ++gCaptureLength;
        ++index;
    }
    gCaptureBuffer[gCaptureLength] = '\0';
}

void ResetMatrixCapture() noexcept {
    gCaptureBuffer[0] = '\0';
    gCaptureLength = 0;
    gCaptureCalls = 0;
}

bool RunContainmentSmoke() {
    ftl::sf::contract::ResetContractHooks();
    ftl::sf::contract::SetContractSink(&MatrixCaptureSink, nullptr);
    ftl::sf::diag::SetSink(&SilentDiagSink, nullptr);
    ftl::sf::diag::SetEnabled(false);
    ftl::sf::containment::ResetStats();
    bool ok = true;

    {
        ftl::sf::Vector<int> vector;
        ok = ok && vector.push_back(10);
        ok = ok && vector.push_back(20);
        ResetMatrixCapture();
        int& sink = vector[5];
        sink = 999;
        ok = ok && (&sink == &ftl::sf::detail::OutOfBoundsSink<int>());
        ok = ok && (vector.size() == 2 && vector[0] == 10 && vector[1] == 20);
        ok = ok && (gCaptureCalls > 0);
        ok = ok && TextContains(gCaptureBuffer, "[FTL-CONT-");
        ok = ok && TextContains(gCaptureBuffer, " EN: ");
        ok = ok && TextContains(gCaptureBuffer, " | RU: ");
        ok = ok && TextContains(gCaptureBuffer, " | FIX: EN: ");
        ok = ok && TextContains(gCaptureBuffer, "Vector index out of range");
        ok = ok && TextContains(gCaptureBuffer, "Индекс Vector вне диапазона");
    }

    if constexpr (ftl::sf::kHeavyChecks) {
        ftl::sf::containment::ResetStats();
        void* pointer = ftl::sf::AllocBytes(64);
        ok = ok && pointer != nullptr;
        if (pointer != nullptr) {
            ftl::sf::FreeBytes(pointer);
            ResetMatrixCapture();
            ftl::sf::FreeBytes(pointer);
            ok = ok && gCaptureCalls > 0;
            ok = ok && TextContains(gCaptureBuffer, "double free");
            ok = ok && TextContains(gCaptureBuffer,
                                    "повторное освобождение");
        }
    }

    const ftl::Size huge = static_cast<ftl::Size>(-1);
    const bool overflowOk = FTL_REQUIRE_MUL_OVERFLOW(huge, 2);
    ok = ok && !overflowOk;
    ok = ok && (FTL_CHECKED_INDEX(4, 2) ==
                ftl::sf::contract::kInvalidContractIndex);

    const ftl::sf::containment::Stats stats =
        ftl::sf::containment::GetStats();
    ok = ok && stats.Total > 0 && stats.Contained > 0 && stats.Logged > 0;
    const unsigned long long events =
        static_cast<unsigned long long>(stats.Total);
    std::printf("SF_MATRIX_CONTAIN tier=%s build=%s events=%llu status=%s\n",
                kTierName, kBuildName, events, ok ? "PASS" : "FAIL");
    ftl::sf::contract::ResetContractHooks();
    return ok;
}

#endif // SF release

} // namespace

int main() {
    bool ok = true;
    const TimedWork vectorWork = RunTimed(&WorkVector, "vector");
    const TimedWork mapWork = RunTimed(&WorkHashMap, "hashmap");
    const TimedWork stringWork = RunTimed(&WorkString, "string");
    const TimedWork allocWork = RunTimed(&WorkAllocChurn, "alloc");
    ok = ok && vectorWork.result.ok && mapWork.result.ok &&
         stringWork.result.ok && allocWork.result.ok;
    std::printf("SF_MATRIX_SUMMARY tier=%s build=%s workloads=4 status=%s\n",
                kTierName, kBuildName, ok ? "PASS" : "FAIL");

#ifdef SF_MATRIX_CORE
    std::printf("SF_MATRIX_HIDDEN tier=CORE build=%s seeded=0 detected=0 "
                "root=N/A status=N/A\n",
                kBuildName);
#elif !defined(NDEBUG)
    const HiddenCounts counts = SeedHiddenBugs();
    const bool forkOk = RunDebugFailFastForkCheck();
    const bool hiddenOk = counts.seeded == 7 && counts.detected == 7 &&
                          forkOk &&
                          counts.rootCode != nullptr &&
                          counts.rootCode[0] != '\0' &&
                          !TextContains(counts.rootCode, "N/A");
    std::printf("SF_MATRIX_HIDDEN tier=%s build=%s seeded=%d detected=%d "
                "root=%s status=%s\n",
                kTierName, kBuildName, counts.seeded, counts.detected,
                counts.rootCode != nullptr ? counts.rootCode : "NONE",
                hiddenOk ? "PASS" : "FAIL");
    ok = ok && hiddenOk;
#else
    const bool containOk = RunContainmentSmoke();
    ok = ok && containOk;
#endif
    return ok ? 0 : 1;
}
