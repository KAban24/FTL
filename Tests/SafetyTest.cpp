// Tests for the FTL Safety Contract Engine (three tiers + Debug/Release mode).
// Тесты движка контрактов безопасности FTL (три уровня + режим Debug/Release).
//
// Matrix / Матрица (6 configs):
//   SF_SAFETY_LEVEL=SF_SAFETY_LEVEL_LIGHT / _MEDIUM / _HARD
//   x Debug (no NDEBUG: fail-fast + Trap) vs Release (-DNDEBUG: soft contain).
//   Матрица: три именованных уровня x Debug/Release; режим ошибки из NDEBUG.
// This test file uses POSIX fork/pipe/pthread and CRT; the library files
// contract.hpp/contract.cpp remain free of STL/CRT.
// Файл тестов использует POSIX fork/pipe/pthread и CRT; библиотечные файлы
// contract.hpp/contract.cpp остаются без STL/CRT.

#include "config.hpp"
#include "contract.hpp"

#include <cerrno>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <pthread.h>
#include <sys/wait.h>
#include <unistd.h>

FTL_STATIC_REQUIRE(sizeof(int) >= 2, "CONT-STATIC-01",
                   "int must be at least 2 bytes",
                   "int должен быть не меньше 2 байт");
FTL_STATIC_CONTRACT(sizeof(void*) >= 2, "CONT-STATIC-02",
                    "pointer must be at least 2 bytes",
                    "указатель должен быть не меньше 2 байт",
                    "use a platform with valid pointers",
                    "используй платформу с корректными указателями");

namespace {

int gFailures = 0;

void CheckImpl(bool condition, const char* expression, int line,
               const char* label) noexcept {
    if (!condition) {
        ++gFailures;
        std::fprintf(stderr, "FAIL line %d [%s]: %s\n", line,
                     label != nullptr ? label : "", expression);
    }
}

#define CHECK(condition) \
    CheckImpl(static_cast<bool>(condition), #condition, __LINE__, nullptr)
#define CHECK_MSG(condition, label) \
    CheckImpl(static_cast<bool>(condition), #condition, __LINE__, (label))

bool Contains(const char* text, const char* needle) noexcept {
    return text != nullptr && needle != nullptr &&
           std::strstr(text, needle) != nullptr;
}

bool HasFileLineColumn(const char* text) noexcept {
    const char* tag = "SafetyTest.cpp:";
    const char* cursor = std::strstr(text, tag);
    if (cursor == nullptr) {
        return false;
    }
    cursor += std::strlen(tag);
    if (*cursor < '0' || *cursor > '9') {
        return false;
    }
    while (*cursor >= '0' && *cursor <= '9') {
        ++cursor;
    }
    if (*cursor != ':') {
        return false;
    }
    ++cursor;
    if (*cursor < '0' || *cursor > '9') {
        return false;
    }
    while (*cursor >= '0' && *cursor <= '9') {
        ++cursor;
    }
    return *cursor == ':';
}

// ---------------------------------------------------------------------------
// Capture sink and rate hook / Приёмник и фильтр частоты.
// ---------------------------------------------------------------------------
char gCaptured[16384];
std::size_t gCapturedLength = 0;
int gSinkCalls = 0;

void CaptureSink(const char* message, ftl::sf::contract::usize length,
                 void*) noexcept {
    ++gSinkCalls;
    const std::size_t count = static_cast<std::size_t>(length);
    const std::size_t room = (sizeof(gCaptured) - 1) - gCapturedLength;
    const std::size_t copy = count < room ? count : room;
    if (copy > 0 && message != nullptr) {
        std::memcpy(gCaptured + gCapturedLength, message, copy);
        gCapturedLength += copy;
    }
    gCaptured[gCapturedLength] = '\0';
}

void ResetCapture() noexcept {
    gCaptured[0] = '\0';
    gCapturedLength = 0;
    gSinkCalls = 0;
}

int gRateCalls = 0;
bool gRateAllow = true;

bool TestRateHook(void*) noexcept {
    ++gRateCalls;
    return gRateAllow;
}

// Verify a failure diagnostic text (bilingual EN/RU, FIX, expr, location).
// Проверка текста диагностики (EN/RU, FIX, expr, позиция).
void CheckDiagnosticText(const char* text, const char* label,
                         const char* codeFragment) noexcept {
    CHECK_MSG(Contains(text, "error: [FTL-CONT-"), label);
    if (codeFragment != nullptr) {
        CHECK_MSG(Contains(text, codeFragment), label);
    }
    CHECK_MSG(Contains(text, " | expr: "), label);
    CHECK_MSG(Contains(text, " | FIX: "), label);
    CHECK_MSG(HasFileLineColumn(text), label);
    CHECK_MSG(Contains(text, " EN: "), label);
    CHECK_MSG(Contains(text, " | RU: "), label);
    CHECK_MSG(Contains(text, " | FIX: EN: "), label);
    CHECK_MSG(Contains(text, " | RU: "), label);
}

// ---------------------------------------------------------------------------
// Child process capture / Захват вывода дочернего процесса.
// ---------------------------------------------------------------------------
constexpr std::size_t kCaptureSize = 8192;

struct ChildResult {
    bool signaled = false;
    int termSignal = 0;
    bool exited = false;
    int exitCode = -1;
    int rawStatus = 0;
    std::size_t length = 0;
    char output[kCaptureSize] = {};
};

void ReadAllInto(int fileDescriptor, ChildResult& result) noexcept {
    for (;;) {
        char chunk[512];
        const ssize_t count = ::read(fileDescriptor, chunk, sizeof(chunk));
        if (count > 0) {
            const std::size_t received = static_cast<std::size_t>(count);
            const std::size_t room = (kCaptureSize - 1) - result.length;
            const std::size_t copy = received < room ? received : room;
            if (copy > 0) {
                std::memcpy(result.output + result.length, chunk, copy);
                result.length += copy;
            }
        } else if (count == 0) {
            break;
        } else if (errno != EINTR) {
            break;
        }
    }
}

template <typename Function>
ChildResult RunChild(Function function) noexcept {
    ChildResult result;
    int pipeEnds[2] = {-1, -1};
    if (::pipe(pipeEnds) != 0) {
        ++gFailures;
        std::fprintf(stderr, "FAIL: pipe() failed\n");
        return result;
    }
    std::fflush(nullptr);
    const pid_t pid = ::fork();
    if (pid < 0) {
        ++gFailures;
        std::fprintf(stderr, "FAIL: fork() failed\n");
        ::close(pipeEnds[0]);
        ::close(pipeEnds[1]);
        return result;
    }
    if (pid == 0) {
        ::close(pipeEnds[0]);
        if (::dup2(pipeEnds[1], STDERR_FILENO) < 0) {
            ::_exit(125);
        }
        ::close(pipeEnds[1]);
        function();
        ::_exit(0);
    }
    ::close(pipeEnds[1]);
    ReadAllInto(pipeEnds[0], result);
    ::close(pipeEnds[0]);
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            break;
        }
    }
    result.output[result.length] = '\0';
    result.rawStatus = status;
    result.signaled = WIFSIGNALED(status) != 0;
    result.termSignal = result.signaled ? WTERMSIG(status) : 0;
    result.exited = WIFEXITED(status) != 0;
    result.exitCode = result.exited ? WEXITSTATUS(status) : -1;
    return result;
}

// ---------------------------------------------------------------------------
// Policy matrix / Матрица политики.
// ---------------------------------------------------------------------------
void TestPolicyMatrix() {
    using ftl::sf::SafetyLevel;
#if defined(NDEBUG)
    constexpr bool debug = false;
#else
    constexpr bool debug = true;
#endif
    constexpr bool medium = SF_SAFETY_LEVEL >= SF_SAFETY_LEVEL_MEDIUM;
    constexpr bool hard = SF_SAFETY_LEVEL >= SF_SAFETY_LEVEL_HARD;

    static_assert(SF_SAFETY_LEVEL == SF_SAFETY_LEVEL_LIGHT ||
                      SF_SAFETY_LEVEL == SF_SAFETY_LEVEL_MEDIUM ||
                      SF_SAFETY_LEVEL == SF_SAFETY_LEVEL_HARD,
                  "SF_SAFETY_LEVEL must be a named LIGHT/MEDIUM/HARD constant");
    static_assert(SF_SAFETY_LEVEL_LIGHT == 1 &&
                      SF_SAFETY_LEVEL_MEDIUM == 2 &&
                      SF_SAFETY_LEVEL_HARD == 3,
                  "named tier constants are 1/2/3");
    static_assert(ftl::sf::kSafetyLevel == static_cast<SafetyLevel>(SF_SAFETY_LEVEL),
                  "kSafetyLevel must mirror SF_SAFETY_LEVEL");
    static_assert(ftl::sf::kRuntimeContracts, "all SF tiers active");
    static_assert(ftl::sf::kBasicChecks, "basic checks active for Light+");
    static_assert(ftl::sf::kBoundsChecks, "bounds active for Light+");
    static_assert(ftl::sf::kFailedAllocationChecks, "alloc checks active");
    static_assert(ftl::sf::kMediumChecks == medium, "medium tier");
    static_assert(ftl::sf::kDoubleFreeChecks == medium, "double-free tier");
    static_assert(ftl::sf::kAlignmentChecks == medium, "alignment tier");
    static_assert(ftl::sf::kPoisoningChecks == medium, "poisoning tier");
    static_assert(ftl::sf::kInvariantChecks == medium, "invariant tier");
    static_assert(ftl::sf::kNumericChecks == medium, "numeric tier");
    static_assert(ftl::sf::kAliasingChecks == medium, "aliasing tier");
    static_assert(ftl::sf::kHeavyChecks == hard, "heavy tier");
    static_assert(ftl::sf::kThreadingChecks == hard, "threading tier");
    static_assert(ftl::sf::kConcurrencyChecks == hard, "concurrency tier");
    static_assert(ftl::sf::kCanaryChecks == hard, "canary tier");
    static_assert(ftl::sf::kLivenessChecks == hard, "liveness tier");
    static_assert(ftl::sf::kRegistryChecks == hard, "registry tier");
    static_assert(ftl::sf::kCompileTimeContracts, "compile-time contracts");
    static_assert(ftl::sf::kContractDiagnostics, "contract diagnostics");
    static_assert(ftl::sf::kContractLogging, "contract logging active");
    static_assert(ftl::sf::kDebugDiagnostics == debug, "debug diagnostics");
    static_assert(ftl::sf::kVerboseContractDiagnostics == debug,
                  "verbose diagnostics");
    static_assert(ftl::sf::kFailFast == debug, "fail-fast follows Debug");
    static_assert(ftl::sf::kSoftContain == !debug,
                  "soft containment follows Release");
    static_assert(ftl::sf::kContractAbort == debug, "abort policy");
    static_assert(FTL_CONTRACT_ENABLED == 1, "FTL_CONTRACT_ENABLED");
    static_assert(FTL_BASIC_CONTRACT_ENABLED == 1, "basic enabled");
    static_assert(FTL_MEDIUM_CONTRACT_ENABLED == medium, "medium enabled");
    static_assert(FTL_HEAVY_CONTRACT_ENABLED == hard, "heavy enabled");
    static_assert(FTL_CONTRACT_FAIL_FAST_ENABLED == debug,
                  "fail-fast enabled");

    using LightPolicy = ftl::sf::Policy<SafetyLevel::Light>;
    using MediumPolicy = ftl::sf::Policy<SafetyLevel::Medium>;
    using HardPolicy = ftl::sf::Policy<SafetyLevel::Hard>;

    static_assert(LightPolicy::active && LightPolicy::basicMt, "light active");
    static_assert(LightPolicy::runtimeContracts, "light runtime");
    static_assert(LightPolicy::basicChecks && LightPolicy::boundsChecks &&
                      LightPolicy::failedAllocationChecks,
                  "light basic checks");
    static_assert(!LightPolicy::mediumChecks && !LightPolicy::alignmentChecks &&
                      !LightPolicy::numericChecks &&
                      !LightPolicy::invariantChecks &&
                      !LightPolicy::doubleFreeChecks,
                  "light no medium checks");
    static_assert(!LightPolicy::heavyChecks && !LightPolicy::threadingChecks &&
                      !LightPolicy::concurrentChecks &&
                      !LightPolicy::poisonOnRelease,
                  "light no hard/legacy checks");
    static_assert(LightPolicy::contractLogging, "light logs on");
    static_assert(LightPolicy::failFast == debug, "light fail-fast mode");
    static_assert(LightPolicy::softContain == !debug, "light soft mode");
    static_assert(LightPolicy::debugDiagnostics == debug, "light debug diag");

    static_assert(MediumPolicy::active && MediumPolicy::runtimeContracts &&
                      MediumPolicy::mediumChecks &&
                      MediumPolicy::alignmentChecks &&
                      MediumPolicy::doubleFreeChecks &&
                      MediumPolicy::invariantChecks &&
                      MediumPolicy::numericChecks &&
                      MediumPolicy::poisoningChecks,
                  "medium checks");
    static_assert(!MediumPolicy::heavyChecks &&
                      !MediumPolicy::threadingChecks &&
                      !MediumPolicy::canaryChecks &&
                      !MediumPolicy::livenessChecks,
                  "medium no hard checks");
    static_assert(MediumPolicy::concurrentChecks &&
                      MediumPolicy::poisonOnRelease &&
                      MediumPolicy::strictNetworkChecks,
                  "medium legacy flags");
    static_assert(MediumPolicy::failFast == debug, "medium build mode");
    static_assert(MediumPolicy::softContain == !debug, "medium soft mode");

    static_assert(HardPolicy::active && HardPolicy::runtimeContracts &&
                      HardPolicy::mediumChecks && HardPolicy::heavyChecks &&
                      HardPolicy::threadingChecks &&
                      HardPolicy::concurrencyChecks &&
                      HardPolicy::canaryChecks && HardPolicy::livenessChecks &&
                      HardPolicy::registryChecks && HardPolicy::poisonOnRelease,
                  "hard all checks");
    static_assert(HardPolicy::failFast == debug, "hard fail-fast mode");
    static_assert(HardPolicy::softContain == !debug, "hard soft mode");
    static_assert(HardPolicy::debugDiagnostics == debug, "hard debug diag");

    CHECK(ftl::sf::kRuntimeContracts);
    CHECK(ftl::sf::kFailFast == debug);
    CHECK(ftl::sf::kSoftContain == !debug);
    CHECK(ftl::sf::kContractLogging);
    CHECK(ftl::sf::kDebugDiagnostics == debug);
    CHECK(ftl::sf::kMediumChecks == medium);
    CHECK(ftl::sf::kHeavyChecks == hard);
    CHECK(ftl::sf::kThreadingChecks == hard);
    CHECK(ftl::sf::kConcurrentChecks == medium);
    CHECK(ftl::sf::kStrictNetworkChecks == (debug || medium));
    CHECK(ftl::sf::kPoisonOnRelease == medium);

    CHECK(std::strcmp(ftl::sf::SafetyLevelName(SafetyLevel::Light), "Light") == 0);
    CHECK(std::strcmp(ftl::sf::SafetyLevelName(SafetyLevel::Medium), "Medium") == 0);
    CHECK(std::strcmp(ftl::sf::SafetyLevelName(SafetyLevel::Hard), "Hard") == 0);
    CHECK(std::strcmp(ftl::sf::SafetyLevelNameRu(SafetyLevel::Light), "Лёгкий") == 0);
    CHECK(std::strcmp(ftl::sf::SafetyLevelNameRu(SafetyLevel::Medium), "Средний") == 0);
    CHECK(std::strcmp(ftl::sf::SafetyLevelNameRu(SafetyLevel::Hard), "Жёсткий") == 0);
    CHECK(ftl::sf::High == SafetyLevel::Hard);
    CHECK(ftl::sf::AtLeast(SafetyLevel::Light));
    CHECK(ftl::sf::AtLeast(SafetyLevel::Medium) == medium);
    CHECK(ftl::sf::AtLeast(SafetyLevel::Hard) == hard);
}

void TestStaticWarnQuiet() noexcept {
    FTL_STATIC_WARN(true, "CONT-WARN", "warn en", "warn ru", "fix warn",
                    "исправь предупреждение");
}

// ---------------------------------------------------------------------------
// Condition/operand evaluation policy / Политика вычисления условий.
// ---------------------------------------------------------------------------
int gSideEffects = 0;
int gCountEffects = 0;

[[maybe_unused]] bool BumpTrue() noexcept {
    ++gSideEffects;
    return true;
}

[[maybe_unused]] int BumpIndex() noexcept {
    ++gSideEffects;
    return 1;
}

[[maybe_unused]] int BumpCount() noexcept {
    ++gCountEffects;
    return 5;
}

[[maybe_unused]] double BumpFinite() noexcept {
    ++gSideEffects;
    return 1.0;
}

[[maybe_unused]] int BumpAlignment() noexcept {
    ++gSideEffects;
    return 16;
}

bool OrReturnBump() noexcept {
    FTL_CONTRACT_OR_RETURN(BumpTrue(), "CONT-ORBUMP", "orbump en",
                           "orbump ru", "fix orbump", "исправь orbump");
    return true;
}

void OrTrapBump() noexcept {
    FTL_CONTRACT_OR_TRAP(BumpTrue(), "CONT-OTBUMP", "otbump en", "otbump ru",
                         "fix otbump", "исправь otbump");
}

void TestConditionEvaluation() {
    const int runtimeCalls = ftl::sf::kRuntimeContracts ? 1 : 0;
    const int mediumCalls = ftl::sf::kNumericChecks ? 1 : 0;
    const int heavyCalls = ftl::sf::kHeavyChecks ? 1 : 0;
    const int boundsCalls = ftl::sf::kBoundsChecks ? 1 : 0;
    const int alignmentCalls = ftl::sf::kAlignmentChecks ? 1 : 0;
    const int invariantCalls = ftl::sf::kInvariantChecks ? 1 : 0;

    gSideEffects = 0;
    (void)FTL_CONTRACT(BumpTrue(), "CONT-EVAL", "eval en", "eval ru",
                       "fix eval", "исправь eval");
    CHECK(gSideEffects == runtimeCalls);

    gSideEffects = 0;
    (void)FTL_REQUIRE_BOUNDS(BumpIndex(), 10);
    CHECK(gSideEffects == boundsCalls);

    gSideEffects = 0;
    alignas(16) int alignedStorage[4] = {};
    (void)FTL_REQUIRE_ALIGNED(alignedStorage, BumpAlignment());
    CHECK(gSideEffects == alignmentCalls);

    gSideEffects = 0;
    (void)FTL_REQUIRE_FINITE(BumpFinite());
    CHECK(gSideEffects == mediumCalls);

    gSideEffects = 0;
    (void)FTL_INVARIANT(BumpTrue(), "CONT-EVAL-INV", "eval inv en",
                        "eval inv ru", "fix inv", "исправь инвариант");
    CHECK(gSideEffects == invariantCalls);

    gSideEffects = 0;
    (void)FTL_HEAVY_REQUIRE_BOUNDS(BumpIndex(), 10);
    CHECK(gSideEffects == heavyCalls);

    gSideEffects = 0;
    gCountEffects = 0;
    const ftl::sf::contract::usize checked =
        FTL_CHECKED_INDEX(BumpIndex(), BumpCount());
    CHECK(checked == static_cast<ftl::sf::contract::usize>(1));
    CHECK(gSideEffects == 1);
    CHECK(gCountEffects == boundsCalls);
    CHECK(gCountEffects == 1);

    gSideEffects = 0;
    CHECK(OrReturnBump());
    CHECK(gSideEffects == runtimeCalls);

    gSideEffects = 0;
    OrTrapBump();
    CHECK(gSideEffects == runtimeCalls);

    (void)alignedStorage;
}

// ---------------------------------------------------------------------------
// Valid checks and direct predicates / Валидные проверки и предикаты.
// ---------------------------------------------------------------------------
bool ValidContract() noexcept {
    return FTL_CONTRACT(1 + 1 == 2, "CONT-VALID", "valid en", "valid ru",
                        "keep valid", "сохраняй валидность");
}
bool ValidPrecondition() noexcept {
    return FTL_PRECONDITION(true, "CONT-PRE-VALID", "pre en", "pre ru",
                            "fix pre", "исправь pre");
}
bool ValidPostcondition() noexcept {
    return FTL_POSTCONDITION(true, "CONT-POST-VALID", "post en", "post ru",
                             "fix post", "исправь post");
}
bool ValidAssert() noexcept {
    return FTL_ASSERT(true, "CONT-ASSERT-VALID", "assert en", "assert ru",
                      "fix assert", "исправь assert");
}
bool ValidBounds() noexcept {
    return FTL_REQUIRE_BOUNDS(2, 5);
}
bool ValidNonNull() noexcept {
    [[maybe_unused]] int* pointer = &gSideEffects;
    return FTL_REQUIRE_NONNULL(pointer);
}
bool ValidAllocation() noexcept {
    [[maybe_unused]] int* pointer = &gSideEffects;
    return FTL_REQUIRE_ALLOCATION(pointer);
}
bool ValidAddOverflow() noexcept {
    return FTL_REQUIRE_ADD_OVERFLOW(1, 2);
}
bool ValidMulOverflow() noexcept {
    return FTL_REQUIRE_MUL_OVERFLOW(3, 4);
}
bool ValidAligned() noexcept {
    alignas(16) unsigned char storage[32] = {};
    [[maybe_unused]] const void* pointer = storage;
    return FTL_REQUIRE_ALIGNED(pointer, 16);
}
bool ValidRange() noexcept {
    return FTL_REQUIRE_RANGE(5, 1, 10);
}
bool ValidOverlap() noexcept {
    [[maybe_unused]] int first[4] = {};
    [[maybe_unused]] int second[4] = {};
    [[maybe_unused]] const std::size_t span = sizeof(int) * 4;
    return FTL_REQUIRE_NO_OVERLAP(first, span, second, span);
}
bool ValidFinite() noexcept {
    [[maybe_unused]] const float value = 1.5f;
    return FTL_REQUIRE_FINITE(value);
}
bool ValidDivisor() noexcept {
    [[maybe_unused]] const int value = 3;
    return FTL_REQUIRE_DIVISOR(value);
}
bool ValidQuaternion() noexcept {
    return FTL_REQUIRE_QUATERNION_NORMALIZED(0.0f, 0.0f, 0.0f, 1.0f);
}
bool ValidInvariant() noexcept {
    return FTL_INVARIANT(true, "CONT-INV-VALID", "inv en", "inv ru",
                         "fix inv", "исправь inv");
}
bool ValidNotFreed() noexcept {
    [[maybe_unused]] const bool freed = false;
    return FTL_REQUIRE_NOT_FREED(freed);
}
bool ValidHeavyContract() noexcept {
    return FTL_HEAVY_CONTRACT(true, "CONT-HEAVY-VALID", "heavy en", "heavy ru",
                              "fix heavy", "исправь heavy");
}
bool ValidHeavyBounds() noexcept {
    return FTL_HEAVY_REQUIRE_BOUNDS(2, 5);
}
bool ValidHeavyAligned() noexcept {
    alignas(16) unsigned char storage[32] = {};
    [[maybe_unused]] const void* pointer = storage;
    return FTL_HEAVY_REQUIRE_ALIGNED(pointer, 16);
}
bool ValidHeavyFinite() noexcept {
    [[maybe_unused]] const double value = 2.0;
    return FTL_HEAVY_REQUIRE_FINITE(value);
}
bool ValidHeavyNotFreed() noexcept {
    [[maybe_unused]] const bool freed = false;
    return FTL_HEAVY_REQUIRE_NOT_FREED(freed);
}
bool ValidThreadOwner() noexcept {
    return FTL_REQUIRE_THREAD_OWNER(7u, 7u);
}
bool ValidCanary() noexcept {
    return FTL_REQUIRE_CANARY(0xCAFEu, 0xCAFEu);
}
bool ValidLive() noexcept {
    return FTL_REQUIRE_LIVE(4u, 4u);
}
bool ValidOrReturn() noexcept {
    FTL_CONTRACT_OR_RETURN(true, "CONT-ORRET", "orret en", "orret ru",
                           "fix orret", "исправь orret");
    return true;
}
bool ValidOrTrap() noexcept {
    FTL_CONTRACT_OR_TRAP(true, "CONT-ORTRAP", "ortrap en", "ortrap ru",
                         "fix ortrap", "исправь ortrap");
    return true;
}

using CheckFn = bool (*)();

void RunValid(const char* label, CheckFn function) noexcept {
    ftl::sf::contract::ResetContractHooks();
    ftl::sf::contract::SetContractSink(&CaptureSink, nullptr);
    ResetCapture();
    const bool result = function();
    CHECK_MSG(result, label);
    CHECK_MSG(gCapturedLength == 0, label);
    ftl::sf::contract::ResetContractHooks();
}

void TestDirectPredicates() {
    static_assert(ftl::sf::contract::IsFinite(1.0), "finite constexpr double");
    static_assert(ftl::sf::contract::IsFinite(0.0f), "finite constexpr float");
    static_assert(ftl::sf::contract::BoundsOk(0, 1), "bounds constexpr");
    static_assert(!ftl::sf::contract::BoundsOk(1, 1), "bounds constexpr fail");

    CHECK(ftl::sf::contract::BoundsOk(0, 1));
    CHECK(ftl::sf::contract::BoundsOk(2, 3u));
    CHECK(ftl::sf::contract::BoundsOk(3u, 5));
    CHECK(!ftl::sf::contract::BoundsOk(1, 1));
    CHECK(!ftl::sf::contract::BoundsOk(0, 0));
    CHECK(!ftl::sf::contract::BoundsOk(5, 3));
    CHECK(!ftl::sf::contract::BoundsOk(-1, 5));
    CHECK(!ftl::sf::contract::BoundsOk(3u, -1));
    CHECK(!ftl::sf::contract::BoundsOk(100u, 5u));

    CHECK(ftl::sf::contract::InRangeValue(5, 1, 10));
    CHECK(ftl::sf::contract::InRangeValue(1, 1, 10));
    CHECK(ftl::sf::contract::InRangeValue(10, 1, 10));
    CHECK(!ftl::sf::contract::InRangeValue(0, 1, 10));
    CHECK(!ftl::sf::contract::InRangeValue(11, 1, 10));
    CHECK(!ftl::sf::contract::InRangeValue(5, 10, 1));
    CHECK(ftl::sf::contract::InRangeValue(-2.5, -5.0, 0.0));

    alignas(16) unsigned char alignedBytes[64] = {};
    const unsigned char* bytePointer = alignedBytes;
    CHECK(ftl::sf::contract::IsAligned(alignedBytes, 16));
    CHECK(ftl::sf::contract::IsAligned(bytePointer, 16));
    CHECK(ftl::sf::contract::IsAligned(bytePointer + 16, 16));
    CHECK(!ftl::sf::contract::IsAligned(bytePointer + 1, 16));
    CHECK(!ftl::sf::contract::IsAligned(alignedBytes, 0));
    CHECK(!ftl::sf::contract::IsAligned(alignedBytes, 3));
    CHECK(!ftl::sf::contract::IsAligned(alignedBytes, -16));
    CHECK(ftl::sf::contract::IsAligned(alignedBytes, 1));

    int values[4] = {};
    const std::size_t intSize = sizeof(int);
    CHECK(ftl::sf::contract::NoOverlap(&values[0], intSize, &values[1],
                                       intSize));
    CHECK(!ftl::sf::contract::NoOverlap(&values[0], intSize * 2, &values[1],
                                        intSize));
    CHECK(ftl::sf::contract::NoOverlap(&values[0], 0, &values[0],
                                       sizeof(values)));
    CHECK(!ftl::sf::contract::NoOverlap(&values[0], -1, &values[1], intSize));
    CHECK(!ftl::sf::contract::NoOverlap(&values[0], intSize * 2, &values[1],
                                        static_cast<std::size_t>(-1)));
    (void)bytePointer;

    int intResult = 0;
    CHECK(ftl::sf::contract::CheckedAdd(2, 3, intResult));
    CHECK(intResult == 5);
    CHECK(!ftl::sf::contract::CheckedAdd(__INT_MAX__, 1, intResult));
    CHECK(ftl::sf::contract::CheckedMul(6, 7, intResult));
    CHECK(intResult == 42);
    CHECK(!ftl::sf::contract::CheckedMul(__INT_MAX__, 2, intResult));
    long long longResult = 0;
    CHECK(ftl::sf::contract::CheckedMul(100000LL, 100000LL, longResult));
    CHECK(longResult == 10000000000LL);
    CHECK(ftl::sf::contract::AddOverflows(__INT_MAX__, 1));
    CHECK(!ftl::sf::contract::AddOverflows(2, 3));
    CHECK(ftl::sf::contract::MulOverflows(__INT_MAX__, 2));
    CHECK(!ftl::sf::contract::MulOverflows(6, 7));

    CHECK(ftl::sf::contract::IsFinite(1.0f));
    CHECK(ftl::sf::contract::IsFinite(-0.0));
    CHECK(!ftl::sf::contract::IsFinite(__builtin_nanf("")));
    CHECK(!ftl::sf::contract::IsFinite(__builtin_inff()));
    CHECK(!ftl::sf::contract::IsFinite(__builtin_nan("")));
    CHECK(!ftl::sf::contract::IsFinite(__builtin_inf()));
    CHECK(ftl::sf::contract::IsNonZeroDivisor(1));
    CHECK(ftl::sf::contract::IsNonZeroDivisor(-3));
    CHECK(!ftl::sf::contract::IsNonZeroDivisor(0));
    CHECK(ftl::sf::contract::IsNonZeroDivisor(0.5));
    CHECK(!ftl::sf::contract::IsNonZeroDivisor(0.0));
    CHECK(!ftl::sf::contract::IsNonZeroDivisor(-0.0));

    CHECK(ftl::sf::contract::IsQuaternionNormalized(0.0, 0.0, 0.0, 1.0));
    CHECK(ftl::sf::contract::IsQuaternionNormalized(0.5, 0.5, 0.5, 0.5));
    CHECK(ftl::sf::contract::IsQuaternionNormalized(0.0f, 0.0f, 0.0f, 1.0f));
    CHECK(!ftl::sf::contract::IsQuaternionNormalized(0.0, 0.0, 0.0, 0.0));
    CHECK(!ftl::sf::contract::IsQuaternionNormalized(1.0, 1.0, 0.0, 0.0));
    CHECK(!ftl::sf::contract::IsQuaternionNormalized(__builtin_nan(""), 0.0,
                                                    0.0, 1.0));
    CHECK(!ftl::sf::contract::IsQuaternionNormalized(0.0, 0.0, 0.0, 1.0,
                                                    -0.1));
    CHECK(!ftl::sf::contract::IsQuaternionNormalized(0.0, 0.0, 0.0, 1.0,
                                                    __builtin_nan("")));
}

void TestValidChecks() {
    RunValid("valid contract", &ValidContract);
    RunValid("valid precondition", &ValidPrecondition);
    RunValid("valid postcondition", &ValidPostcondition);
    RunValid("valid assert", &ValidAssert);
    RunValid("valid bounds", &ValidBounds);
    RunValid("valid nonnull", &ValidNonNull);
    RunValid("valid allocation", &ValidAllocation);
    RunValid("valid add overflow", &ValidAddOverflow);
    RunValid("valid mul overflow", &ValidMulOverflow);
    RunValid("valid aligned", &ValidAligned);
    RunValid("valid range", &ValidRange);
    RunValid("valid overlap", &ValidOverlap);
    RunValid("valid finite", &ValidFinite);
    RunValid("valid divisor", &ValidDivisor);
    RunValid("valid quaternion", &ValidQuaternion);
    RunValid("valid invariant", &ValidInvariant);
    RunValid("valid not freed", &ValidNotFreed);
    RunValid("valid heavy contract", &ValidHeavyContract);
    RunValid("valid heavy bounds", &ValidHeavyBounds);
    RunValid("valid heavy aligned", &ValidHeavyAligned);
    RunValid("valid heavy finite", &ValidHeavyFinite);
    RunValid("valid heavy not freed", &ValidHeavyNotFreed);
    RunValid("valid thread owner", &ValidThreadOwner);
    RunValid("valid canary", &ValidCanary);
    RunValid("valid live", &ValidLive);
    RunValid("valid or-return", &ValidOrReturn);
    RunValid("valid or-trap", &ValidOrTrap);
}

// ---------------------------------------------------------------------------
// Invalid checks: soft returns false + log; fail-fast traps; inactive true.
// Невалидные проверки: soft -> false + лог; fail-fast -> trap; неактивно -> true.
// ---------------------------------------------------------------------------
bool InvalidBounds() noexcept {
    return FTL_REQUIRE_BOUNDS(5, 3);
}
bool InvalidBoundsCustomCode() noexcept {
    return FTL_REQUIRE_BOUNDS(8, 4, "CONT-CUSTOM-42");
}
bool InvalidNonNull() noexcept {
    [[maybe_unused]] int* pointer = nullptr;
    return FTL_REQUIRE_NONNULL(pointer);
}
bool InvalidAllocation() noexcept {
    [[maybe_unused]] int* pointer = nullptr;
    return FTL_REQUIRE_ALLOCATION(pointer);
}
bool InvalidAddOverflow() noexcept {
    [[maybe_unused]] const int large = __INT_MAX__;
    return FTL_REQUIRE_ADD_OVERFLOW(large, 1);
}
bool InvalidMulOverflow() noexcept {
    [[maybe_unused]] const int large = __INT_MAX__;
    return FTL_REQUIRE_MUL_OVERFLOW(large, 2);
}
bool InvalidAligned() noexcept {
    alignas(16) unsigned char storage[32] = {};
    [[maybe_unused]] const void* pointer = storage + 1;
    return FTL_REQUIRE_ALIGNED(pointer, 16);
}
bool InvalidRange() noexcept {
    return FTL_REQUIRE_RANGE(11, 1, 10);
}
bool InvalidOverlap() noexcept {
    [[maybe_unused]] int values[8] = {};
    [[maybe_unused]] const std::size_t span = sizeof(int);
    return FTL_REQUIRE_NO_OVERLAP(&values[0], span * 2, &values[1], span * 2);
}
bool InvalidFiniteNan() noexcept {
    [[maybe_unused]] const float value = __builtin_nanf("");
    return FTL_REQUIRE_FINITE(value);
}
bool InvalidFiniteInf() noexcept {
    [[maybe_unused]] const double value = __builtin_inf();
    return FTL_REQUIRE_FINITE(value);
}
bool InvalidDivisor() noexcept {
    [[maybe_unused]] const int value = 0;
    return FTL_REQUIRE_DIVISOR(value);
}
bool InvalidQuaternion() noexcept {
    return FTL_REQUIRE_QUATERNION_NORMALIZED(0.0f, 0.0f, 0.0f, 2.0f);
}
bool InvalidInvariant() noexcept {
    return FTL_INVARIANT(false, "CONT-INV", "invariant failed",
                         "инвариант нарушен", "fix invariant",
                         "исправь инвариант");
}
bool InvalidNotFreed() noexcept {
    [[maybe_unused]] const bool freed = true;
    return FTL_REQUIRE_NOT_FREED(freed);
}
bool InvalidHeavyBounds() noexcept {
    return FTL_HEAVY_REQUIRE_BOUNDS(5, 3);
}
bool InvalidHeavyAligned() noexcept {
    alignas(16) unsigned char storage[32] = {};
    [[maybe_unused]] const void* pointer = storage + 1;
    return FTL_HEAVY_REQUIRE_ALIGNED(pointer, 16);
}
bool InvalidHeavyFinite() noexcept {
    [[maybe_unused]] const double value = __builtin_nan("");
    return FTL_HEAVY_REQUIRE_FINITE(value);
}
bool InvalidHeavyNotFreed() noexcept {
    [[maybe_unused]] const bool freed = true;
    return FTL_HEAVY_REQUIRE_NOT_FREED(freed);
}
bool InvalidThreadOwner() noexcept {
    return FTL_REQUIRE_THREAD_OWNER(11u, 22u);
}
bool InvalidCanary() noexcept {
    return FTL_REQUIRE_CANARY(0x1234u, 0x5678u);
}
bool InvalidLive() noexcept {
    return FTL_REQUIRE_LIVE(2u, 1u);
}
bool InvalidContract() noexcept {
    return FTL_CONTRACT(false, "CONT-GEN", "generic contract failed",
                        "общий контракт нарушен", "fix generic contract",
                        "исправь общий контракт");
}
bool InvalidPrecondition() noexcept {
    return FTL_PRECONDITION(false, "CONT-PRE", "precondition failed",
                            "предусловие нарушено", "fix precondition",
                            "исправь предусловие");
}
bool InvalidContractKind() noexcept {
    return FTL_CONTRACT_KIND(ftl::sf::contract::Kind::Postcondition, false,
                             "CONT-KIND", "postcondition failed",
                             "постусловие нарушено", "fix postcondition",
                             "исправь постусловие");
}
bool InvalidHeavyContract() noexcept {
    return FTL_HEAVY_CONTRACT(false, "CONT-HEAVY-GEN", "heavy contract failed",
                              "тяжёлый контракт нарушен", "fix heavy",
                              "исправь тяжёлый");
}
bool InvalidOrReturn() noexcept {
    FTL_CONTRACT_OR_RETURN(false, "CONT-ORRET", "or-return failed",
                           "or-return нарушен", "fix or-return",
                           "исправь or-return");
    return true;
}
bool InvalidContractFail() noexcept {
    return FTL_CONTRACT_FAIL("CONT-CFAIL", "contract fail en",
                             "contract fail ru", "fix cfail",
                             "исправь cfail");
}

void VerifyCheck(const char* label, CheckFn function, bool expectedActive,
                 const char* codeFragment, bool expectedInactive = true) noexcept {
    if (!expectedActive) {
        ftl::sf::contract::ResetContractHooks();
        ftl::sf::contract::SetContractSink(&CaptureSink, nullptr);
        ResetCapture();
        const bool result = function();
        CHECK_MSG(result == expectedInactive, label);
        CHECK_MSG(gCapturedLength == 0, label);
        ftl::sf::contract::ResetContractHooks();
        return;
    }
    if (ftl::sf::kFailFast) {
        ftl::sf::contract::ResetContractHooks();
        const ChildResult child = RunChild(function);
        CHECK_MSG(child.signaled, label);
        CHECK_MSG(child.termSignal != 0, label);
        CheckDiagnosticText(child.output, label, codeFragment);
        CHECK_MSG(child.length > 0 && child.output[child.length - 1] == '\n',
                  label);
    } else {
        CHECK(ftl::sf::kSoftContain);
        ftl::sf::contract::ResetContractHooks();
        ftl::sf::contract::SetContractSink(&CaptureSink, nullptr);
        ResetCapture();
        const bool result = function();
        CHECK_MSG(!result, label);
        CHECK_MSG(gCapturedLength > 0, label);
        CheckDiagnosticText(gCaptured, label, codeFragment);
        CHECK_MSG(gCaptured[gCapturedLength - 1] == '\n', label);
        ftl::sf::contract::ResetContractHooks();
    }
}

void TestInvalidChecks() {
    const bool basic = ftl::sf::kBoundsChecks;
    const bool hard = ftl::sf::kHeavyChecks;
    const bool threading = ftl::sf::kThreadingChecks;
    const bool canary = ftl::sf::kCanaryChecks;
    const bool liveness = ftl::sf::kLivenessChecks;

    VerifyCheck("invalid bounds", &InvalidBounds, basic,
                "[FTL-CONT-BOUNDS]");
    VerifyCheck("invalid bounds custom", &InvalidBoundsCustomCode, basic,
                "[FTL-CONT-CUSTOM-42]");
    VerifyCheck("invalid nonnull", &InvalidNonNull, basic, "[FTL-CONT-NULL]");
    VerifyCheck("invalid allocation", &InvalidAllocation, basic,
                "[FTL-CONT-ALLOC]");
    VerifyCheck("invalid add overflow", &InvalidAddOverflow, basic,
                "[FTL-CONT-ADD-OVERFLOW]");
    VerifyCheck("invalid mul overflow", &InvalidMulOverflow, basic,
                "[FTL-CONT-MUL-OVERFLOW]");
    VerifyCheck("invalid aligned", &InvalidAligned, ftl::sf::kAlignmentChecks,
                "[FTL-CONT-ALIGN]");
    VerifyCheck("invalid range", &InvalidRange, ftl::sf::kNumericChecks,
                "[FTL-CONT-RANGE]");
    VerifyCheck("invalid overlap", &InvalidOverlap, ftl::sf::kAliasingChecks,
                "[FTL-CONT-OVERLAP]");
    VerifyCheck("invalid finite nan", &InvalidFiniteNan,
                ftl::sf::kNumericChecks, "[FTL-CONT-FINITE]");
    VerifyCheck("invalid finite inf", &InvalidFiniteInf,
                ftl::sf::kNumericChecks, "[FTL-CONT-FINITE]");
    VerifyCheck("invalid divisor", &InvalidDivisor, ftl::sf::kNumericChecks,
                "[FTL-CONT-DIVISOR]");
    VerifyCheck("invalid quaternion", &InvalidQuaternion,
                ftl::sf::kNumericChecks, "[FTL-CONT-QUAT-NORMALIZED]");
    VerifyCheck("invalid invariant", &InvalidInvariant,
                ftl::sf::kInvariantChecks, "[FTL-CONT-INV]");
    VerifyCheck("invalid double-free", &InvalidNotFreed,
                ftl::sf::kDoubleFreeChecks, "[FTL-CONT-DOUBLE-FREE]");
    VerifyCheck("invalid heavy bounds", &InvalidHeavyBounds, hard,
                "[FTL-CONT-HEAVY-BOUNDS]");
    VerifyCheck("invalid heavy aligned", &InvalidHeavyAligned, hard,
                "[FTL-CONT-HEAVY-ALIGN]");
    VerifyCheck("invalid heavy finite", &InvalidHeavyFinite, hard,
                "[FTL-CONT-HEAVY-FINITE]");
    VerifyCheck("invalid heavy double-free", &InvalidHeavyNotFreed, hard,
                "[FTL-CONT-HEAVY-DOUBLE-FREE]");
    VerifyCheck("invalid thread owner", &InvalidThreadOwner, threading,
                "[FTL-CONT-THREAD-OWNER]");
    VerifyCheck("invalid canary", &InvalidCanary, canary, "[FTL-CONT-CANARY]");
    VerifyCheck("invalid live", &InvalidLive, liveness, "[FTL-CONT-LIVE]");
    VerifyCheck("invalid contract", &InvalidContract,
                ftl::sf::kRuntimeContracts, "[FTL-CONT-GEN]");
    VerifyCheck("invalid precondition", &InvalidPrecondition,
                ftl::sf::kRuntimeContracts, "[FTL-CONT-PRE]");
    VerifyCheck("invalid contract kind", &InvalidContractKind,
                ftl::sf::kRuntimeContracts, "[FTL-CONT-KIND]");
    VerifyCheck("invalid heavy contract", &InvalidHeavyContract, hard,
                "[FTL-CONT-HEAVY-GEN]");
    VerifyCheck("invalid or-return", &InvalidOrReturn,
                ftl::sf::kRuntimeContracts, "[FTL-CONT-ORRET]");
    VerifyCheck("invalid contract fail", &InvalidContractFail,
                ftl::sf::kRuntimeContracts, "[FTL-CONT-CFAIL]");
}

// ---------------------------------------------------------------------------
// Soft-fail helper / Явный soft-fail helper.
// ---------------------------------------------------------------------------
bool CheckSoftFail() noexcept {
    return FTL_SOFT_FAIL("CONT-SOFT", "soft fail en", "soft fail ru",
                         "soft fail fix en", "soft fail fix ru");
}

void TestSoftFailHelper() {
    ftl::sf::contract::ResetContractHooks();
    ftl::sf::contract::SetContractSink(&CaptureSink, nullptr);
    ResetCapture();
    const bool result = CheckSoftFail();
    CHECK(!result);
    CHECK(gCapturedLength > 0);
    CheckDiagnosticText(gCaptured, "soft fail helper", "[FTL-CONT-SOFT]");
    CHECK(gCaptured[gCapturedLength - 1] == '\n');
    ftl::sf::contract::ResetContractHooks();
}

// ---------------------------------------------------------------------------
// FTL_CONTRACT_OR_TRAP / FTL_CHECKED_INDEX / guards.
// ---------------------------------------------------------------------------
void ChildOrTrap() noexcept {
    FTL_CONTRACT_OR_TRAP(false, "CONT-ORTRAP", "or-trap en", "or-trap ru",
                         "or-trap fix en", "or-trap fix ru");
}

void TestOrTrap() {
    ftl::sf::contract::ResetContractHooks();
    ftl::sf::contract::SetContractSink(&CaptureSink, nullptr);
    ResetCapture();
    CHECK(ValidOrTrap());
    CHECK_MSG(gCapturedLength == 0, "or-trap valid quiet");
    ftl::sf::contract::ResetContractHooks();

    const ChildResult child = RunChild(ChildOrTrap);
    CHECK_MSG(child.signaled, "or-trap always fatal");
    CHECK_MSG(child.termSignal != 0, "or-trap signal");
    CheckDiagnosticText(child.output, "or-trap fatal", "[FTL-CONT-ORTRAP]");
    CHECK_MSG(child.length > 0 && child.output[child.length - 1] == '\n',
              "or-trap newline");
}

bool ChildCheckedIndexInvalid() noexcept {
    const ftl::sf::contract::usize index = FTL_CHECKED_INDEX(9, 5);
    return index == ftl::sf::contract::kInvalidContractIndex;
}

void TestCheckedIndex() {
    ftl::sf::contract::ResetContractHooks();
    ftl::sf::contract::SetContractSink(&CaptureSink, nullptr);
    ResetCapture();
    CHECK(FTL_CHECKED_INDEX(2, 5) == 2u);
    CHECK_MSG(gCapturedLength == 0, "checked index valid quiet");
    ftl::sf::contract::ResetContractHooks();

    if (ftl::sf::kFailFast) {
        ftl::sf::contract::ResetContractHooks();
        const ChildResult child = RunChild(ChildCheckedIndexInvalid);
        CHECK_MSG(child.signaled, "checked index fail-fast");
        CHECK_MSG(child.termSignal != 0, "checked index signal");
        CheckDiagnosticText(child.output, "checked index fatal",
                            "[FTL-CONT-BOUNDS]");
    } else {
        ftl::sf::contract::ResetContractHooks();
        ftl::sf::contract::SetContractSink(&CaptureSink, nullptr);
        ResetCapture();
        const ftl::sf::contract::usize index = FTL_CHECKED_INDEX(9, 5);
        CHECK(index == ftl::sf::contract::kInvalidContractIndex);
        CHECK_MSG(gCapturedLength > 0, "checked index soft logged");
        CheckDiagnosticText(gCaptured, "checked index soft",
                            "[FTL-CONT-BOUNDS]");

        ResetCapture();
        const ftl::sf::contract::usize custom =
            FTL_CHECKED_INDEX(9, 5, "CONT-IDX-CUSTOM");
        CHECK(custom == ftl::sf::contract::kInvalidContractIndex);
        CheckDiagnosticText(gCaptured, "checked index custom",
                            "[FTL-CONT-IDX-CUSTOM]");
        ftl::sf::contract::ResetContractHooks();

        ftl::sf::contract::ResetContractHooks();
        ftl::sf::contract::SetContractSink(&CaptureSink, nullptr);
        ResetCapture();
        CHECK(FTL_CHECKED_INDEX(1, 5) == 1u);
        CHECK_MSG(gCapturedLength == 0, "checked index valid quiet");
        ftl::sf::contract::ResetContractHooks();
    }
}

[[maybe_unused]] bool GuardAlwaysFalse(const void*) noexcept {
    return false;
}

int gGuardTrueCalls = 0;

[[maybe_unused]] bool GuardCountingTrue(const void* context) noexcept {
    int* counter = static_cast<int*>(const_cast<void*>(context));
    ++(*counter);
    return true;
}

void ChildGuardFailure() noexcept {
    FTL_INVARIANT_GUARD(GuardAlwaysFalse, nullptr, "CONT-GUARD",
                        "guard invariant failed", "инвариант сторожа нарушен",
                        "fix guard invariant", "исправь инвариант сторожа");
}

void TestInvariantGuard() {
    gGuardTrueCalls = 0;
    {
        FTL_INVARIANT_GUARD(GuardCountingTrue, &gGuardTrueCalls,
                            "CONT-GUARD-OK", "guard ok", "сторож ок",
                            "fix guard ok", "исправь сторож");
        CHECK(gGuardTrueCalls == 0);
    }
    CHECK(gGuardTrueCalls == (ftl::sf::kInvariantChecks ? 1 : 0));

    if (!ftl::sf::kInvariantChecks) {
        ftl::sf::contract::ResetContractHooks();
        ftl::sf::contract::SetContractSink(&CaptureSink, nullptr);
        ResetCapture();
        ChildGuardFailure();
        CHECK_MSG(gCapturedLength == 0, "guard inactive quiet");
        ftl::sf::contract::ResetContractHooks();
        return;
    }
    if (ftl::sf::kFailFast) {
        ftl::sf::contract::ResetContractHooks();
        const ChildResult child = RunChild(ChildGuardFailure);
        CHECK_MSG(child.signaled, "guard fail-fast");
        CHECK_MSG(child.termSignal != 0, "guard signal");
        CheckDiagnosticText(child.output, "guard fail-fast",
                            "[FTL-CONT-GUARD]");
        CHECK_MSG(child.length > 0 && child.output[child.length - 1] == '\n',
                  "guard newline");
    } else {
        ftl::sf::contract::ResetContractHooks();
        ftl::sf::contract::SetContractSink(&CaptureSink, nullptr);
        ResetCapture();
        ChildGuardFailure();
        CHECK_MSG(gCapturedLength > 0, "guard soft logged");
        CheckDiagnosticText(gCaptured, "guard soft", "[FTL-CONT-GUARD]");
        CHECK_MSG(gCaptured[gCapturedLength - 1] == '\n', "guard soft newline");
        ftl::sf::contract::ResetContractHooks();
    }
}

// ---------------------------------------------------------------------------
// operator[] OOB soft sink and double-free soft ignore.
// operator[] OOB мягкий sink и мягкое игнорирование double-free.
// ---------------------------------------------------------------------------
int gBackingValues[4] = {10, 20, 30, 40};

int& AccessChecked(int index) noexcept {
    if (!FTL_REQUIRE_BOUNDS(index, 4)) {
        return ftl::sf::detail::OutOfBoundsSink<int>();
    }
    return gBackingValues[index];
}

void ChildOobAccess() noexcept {
    int& sink = AccessChecked(9);
    (void)sink;
}

void TestOutOfBoundsSinkUsage() {
    if (ftl::sf::kFailFast) {
        ftl::sf::contract::ResetContractHooks();
        const ChildResult child = RunChild(ChildOobAccess);
        CHECK_MSG(child.signaled, "oob fail-fast");
        CHECK_MSG(child.termSignal != 0, "oob signal");
        CheckDiagnosticText(child.output, "oob fail-fast",
                            "[FTL-CONT-BOUNDS]");
    } else {
        ftl::sf::contract::ResetContractHooks();
        ftl::sf::contract::SetContractSink(&CaptureSink, nullptr);
        ResetCapture();
        int& sink = AccessChecked(9);
        CHECK(&sink == &ftl::sf::detail::OutOfBoundsSink<int>());
        sink = 777;
        CHECK(gBackingValues[0] == 10 && gBackingValues[1] == 20 &&
              gBackingValues[2] == 30 && gBackingValues[3] == 40);
        CHECK_MSG(gCapturedLength > 0, "oob soft logged");
        CheckDiagnosticText(gCaptured, "oob soft", "[FTL-CONT-BOUNDS]");
        ResetCapture();
        CHECK(AccessChecked(1) == 20);
        CHECK_MSG(gCapturedLength == 0, "oob valid quiet");
        ftl::sf::contract::ResetContractHooks();
    }
}

struct FakeResource {
    bool Freed;
    int Value;
};

void ReleaseFake(FakeResource& resource) noexcept {
    if (!FTL_REQUIRE_NOT_FREED(resource.Freed)) {
        return;
    }
    resource.Freed = true;
    resource.Value = 0;
}

void ChildDoubleFreeSim() noexcept {
    FakeResource resource{true, 55};
    ReleaseFake(resource);
}

void TestDoubleFreeSimulation() {
    if (!ftl::sf::kDoubleFreeChecks) {
        return;
    }
    if (ftl::sf::kFailFast) {
        ftl::sf::contract::ResetContractHooks();
        const ChildResult child = RunChild(ChildDoubleFreeSim);
        CHECK_MSG(child.signaled, "double-free fail-fast");
        CHECK_MSG(child.termSignal != 0, "double-free signal");
        CheckDiagnosticText(child.output, "double-free fail-fast",
                            "[FTL-CONT-DOUBLE-FREE]");
        CHECK_MSG(child.length > 0 && child.output[child.length - 1] == '\n',
                  "double-free newline");
    } else {
        ftl::sf::contract::ResetContractHooks();
        ftl::sf::contract::SetContractSink(&CaptureSink, nullptr);
        ResetCapture();
        FakeResource resource{true, 55};
        ReleaseFake(resource);
        CHECK(resource.Freed);
        CHECK(resource.Value == 55);
        CHECK_MSG(gCapturedLength > 0, "double-free soft logged");
        CheckDiagnosticText(gCaptured, "double-free soft",
                            "[FTL-CONT-DOUBLE-FREE]");
        CHECK_MSG(gCaptured[gCapturedLength - 1] == '\n',
                  "double-free soft newline");
        ftl::sf::contract::ResetContractHooks();
    }
}

// ---------------------------------------------------------------------------
// Logging hooks (sink, user pointer, rate filter).
// Приёмник логов (sink, пользовательский указатель, фильтр частоты).
// ---------------------------------------------------------------------------
void TestLoggingHooks() {
    ftl::sf::contract::ResetContractHooks();
    ResetCapture();
    void* marker = reinterpret_cast<void*>(
        static_cast<ftl::sf::contract::uptr>(0x1234u));
    ftl::sf::contract::SetContractHandler(&CaptureSink, marker);
    void* sinkUser = nullptr;
    CHECK(ftl::sf::contract::GetContractSink(&sinkUser) == &CaptureSink);
    CHECK(sinkUser == marker);
    ftl::sf::contract::SetContractSink(&CaptureSink, nullptr);

    const ftl::sf::contract::Failure failure = ftl::sf::contract::MakeFailure(
        FTL_CONTRACT_FILE, FTL_CONTRACT_LINE, FTL_CONTRACT_COLUMN,
        ftl::sf::contract::Kind::Custom, "CONT-LOGHOOK", "log expr",
        "log en", "log ru", "log fix en", "log fix ru", false);

    ResetCapture();
    ftl::sf::contract::LogFailure(failure);
    CHECK(gSinkCalls == 1);
    CHECK_MSG(gCapturedLength > 0, "log failure");
    CheckDiagnosticText(gCaptured, "log failure", "[FTL-CONT-LOGHOOK]");

    gRateCalls = 0;
    gRateAllow = false;
    ftl::sf::contract::SetContractRateHook(&TestRateHook, nullptr);
    void* rateUser = nullptr;
    CHECK(ftl::sf::contract::GetContractRateHook(&rateUser) == &TestRateHook);
    CHECK(rateUser == nullptr);
    ResetCapture();
    ftl::sf::contract::LogFailure(failure);
    CHECK(gRateCalls == 1);
    CHECK_MSG(gCapturedLength == 0, "rate suppressed");
    gRateAllow = true;
    ResetCapture();
    ftl::sf::contract::LogFailure(failure);
    CHECK(gRateCalls == 2);
    CHECK_MSG(gCapturedLength > 0, "rate allowed");
    ResetCapture();
    ftl::sf::contract::ResetContractHooks();
    CHECK(ftl::sf::contract::GetContractSink() == nullptr);
    CHECK(ftl::sf::contract::GetContractRateHook() == nullptr);
}

// ---------------------------------------------------------------------------
// Thread-local out-of-bounds sink / Потоковый OOB-приёмник.
// ---------------------------------------------------------------------------
struct NoDefaultConstruct {
    explicit NoDefaultConstruct(int initial) noexcept : value(initial) {}
    int value;
};
struct DefaultConstructible {
    int value;
};

static_assert(!ftl::sf::detail::HasOutOfBoundsSinkV<NoDefaultConstruct>,
              "non-default-constructible type has no OOB sink");
static_assert(ftl::sf::detail::HasOutOfBoundsSinkV<DefaultConstructible>,
              "default-constructible type has OOB sink");
static_assert(ftl::sf::detail::HasOutOfBoundsSinkV<int>,
              "int has OOB sink");

struct SinkThreadArg {
    int index;
};

ftl::sf::contract::uptr gSinkAddresses[2] = {0, 0};
int gSinkStartFlag = 0;

void* SinkWriterThread(void* raw) {
    SinkThreadArg* argument = static_cast<SinkThreadArg*>(raw);
    int& sink = ftl::sf::detail::OutOfBoundsSink<int>();
    gSinkAddresses[argument->index] =
        reinterpret_cast<ftl::sf::contract::uptr>(&sink);
    while (__atomic_load_n(&gSinkStartFlag, __ATOMIC_ACQUIRE) == 0) {
    }
    sink = argument->index + 1;
    for (int iteration = 0; iteration < 20000; ++iteration) {
        sink = sink + 1;
    }
    return nullptr;
}

void TestOutOfBoundsSinkThreads() {
    int& mainSink = ftl::sf::detail::OutOfBoundsSink<int>();
    mainSink = 7;
    CHECK(mainSink == 7);
    const int& constSink = ftl::sf::detail::OutOfBoundsConstSink<int>();
    CHECK(&constSink == &mainSink);

    gSinkAddresses[0] = 0;
    gSinkAddresses[1] = 0;
    __atomic_store_n(&gSinkStartFlag, 0, __ATOMIC_RELEASE);
    SinkThreadArg arguments[2] = {{0}, {1}};
    pthread_t first{};
    pthread_t second{};
    const int firstCreated =
        ::pthread_create(&first, nullptr, &SinkWriterThread, &arguments[0]);
    const int secondCreated =
        ::pthread_create(&second, nullptr, &SinkWriterThread, &arguments[1]);
    CHECK(firstCreated == 0);
    CHECK(secondCreated == 0);
    __atomic_store_n(&gSinkStartFlag, 1, __ATOMIC_RELEASE);
    if (firstCreated == 0) {
        CHECK(::pthread_join(first, nullptr) == 0);
    }
    if (secondCreated == 0) {
        CHECK(::pthread_join(second, nullptr) == 0);
    }
    if (firstCreated == 0 && secondCreated == 0) {
        const ftl::sf::contract::uptr mainAddress =
            reinterpret_cast<ftl::sf::contract::uptr>(&mainSink);
        CHECK(gSinkAddresses[0] != 0);
        CHECK(gSinkAddresses[1] != 0);
        CHECK(gSinkAddresses[0] != gSinkAddresses[1]);
        CHECK(gSinkAddresses[0] != mainAddress);
        CHECK(gSinkAddresses[1] != mainAddress);
    }
}

// ---------------------------------------------------------------------------
// Concurrent hook configuration / Конкурентная настройка хуков (TSan).
// ---------------------------------------------------------------------------
void* HookSetterThread(void*) {
    for (int iteration = 0; iteration < 500; ++iteration) {
        ftl::sf::contract::SetContractSink(nullptr, nullptr);
    }
    return nullptr;
}

void* HookGetterThread(void*) {
    for (int iteration = 0; iteration < 500; ++iteration) {
        void* user = nullptr;
        (void)ftl::sf::contract::GetContractRateHook(&user);
    }
    return nullptr;
}

void TestConcurrentHookConfiguration() {
    ftl::sf::contract::ResetContractHooks();
    pthread_t setter{};
    pthread_t getter{};
    const int setterCreated =
        ::pthread_create(&setter, nullptr, &HookSetterThread, nullptr);
    const int getterCreated =
        ::pthread_create(&getter, nullptr, &HookGetterThread, nullptr);
    CHECK(setterCreated == 0);
    CHECK(getterCreated == 0);
    if (setterCreated == 0) {
        CHECK(::pthread_join(setter, nullptr) == 0);
    }
    if (getterCreated == 0) {
        CHECK(::pthread_join(getter, nullptr) == 0);
    }
    ftl::sf::contract::ResetContractHooks();
}

} // namespace

int main() {
    TestPolicyMatrix();
    TestStaticWarnQuiet();
    TestConditionEvaluation();
    TestDirectPredicates();
    TestValidChecks();
    TestInvalidChecks();
    TestSoftFailHelper();
    TestOrTrap();
    TestCheckedIndex();
    TestInvariantGuard();
    TestOutOfBoundsSinkUsage();
    TestDoubleFreeSimulation();
    TestLoggingHooks();
    TestOutOfBoundsSinkThreads();
    TestConcurrentHookConfiguration();

    if (gFailures != 0) {
        std::fprintf(stderr, "SafetyTest: %d failure(s)\n", gFailures);
        return 1;
    }
    std::printf(
        "SafetyTest: PASS tier=%s debug=%d failfast=%d bounds=%d medium=%d "
        "heavy=%d mode=%s\n",
        ftl::sf::SafetyLevelName(ftl::sf::kSafetyLevel),
        ftl::sf::kDebugDiagnostics ? 1 : 0, ftl::sf::kFailFast ? 1 : 0,
        ftl::sf::kBoundsChecks ? 1 : 0, ftl::sf::kMediumChecks ? 1 : 0,
        ftl::sf::kHeavyChecks ? 1 : 0,
        ftl::sf::kFailFast ? "fail-fast"
                           : (ftl::sf::kSoftContain ? "soft" : "off"));
    return 0;
}
