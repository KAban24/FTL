#pragma once

// FTL Safety Framework (SF) configuration — three named tiers + automatic mode.
// Конфигурация FTL Safety Framework (SF) — три именованных уровня + режим.
//
// Tier selection / Выбор уровня (named constants only, no bare numbers):
//   SF_SAFETY_LEVEL = SF_SAFETY_LEVEL_LIGHT  (1): basic checks — bounds, null,
//       overflow, failed allocation. / базовые — границы, null, переполнение,
//       сбой выделения памяти.
//   SF_SAFETY_LEVEL = SF_SAFETY_LEVEL_MEDIUM (2, default): Light + double-free,
//       alignment, poisoning, invariants, numeric guards (NaN/Inf/domain/
//       range/overlap/overflow). / Light + double-free, выравнивание,
//       poisoning, инварианты, числовые проверки.
//   SF_SAFETY_LEVEL = SF_SAFETY_LEVEL_HARD   (3): Medium + multithreading/
//       races/lock-order/concurrency checks, canaries, liveness/registry full
//       checks. / Medium + потоки/гонки/порядок блокировок/конкурентность,
//       канарейки, liveness/реестр.
//   Users/build set the macro to the named constant, e.g.
//   -DSF_SAFETY_LEVEL=SF_SAFETY_LEVEL_MEDIUM (default MEDIUM).
//   Invalid values (numbers or unknown names) are compile errors.
//   Уровень задаётся только именованной константой, например
//   -DSF_SAFETY_LEVEL=SF_SAFETY_LEVEL_MEDIUM (по умолчанию MEDIUM).
//   Недопустимые значения — ошибка компиляции.
//   ftl:: core without ftl::sf simply uses no SF headers/checks/code; there is
//   no SF core/zero tier. / Ядро ftl:: без ftl::sf просто не использует SF;
//   нулевого уровня SF нет.
//
// Failure behavior comes ONLY from standard build configuration (NDEBUG):
// Поведение при ошибке зависит ТОЛЬКО от стандартной конфигурации (NDEBUG):
//   Debug   (!defined(NDEBUG)): active tier checks fail-fast — bilingual
//       EN/RU diagnostic + ftl::Trap(); verbose debug advice enabled.
//       Debug (!NDEBUG): проверки выбранного уровня — fail-fast, двуязычный
//       отчёт EN/RU + ftl::Trap(); подробные debug-советы включены.
//   Release (defined(NDEBUG)): active tier checks stay active with soft
//       containment — bilingual EN/RU log (NEVER compiled out), no crash:
//       bool ops false, FTL_CHECKED_INDEX sentinel, operator[] thread_local
//       sink, double-free logged+ignored, numeric clamp/false/ignore.
//       Release (NDEBUG): проверки активны, мягкая обработка — двуязычный лог
//       EN/RU (НЕ вырезается), без падения: bool -> false, FTL_CHECKED_INDEX ->
//       сентинел, operator[] -> thread_local sink, double-free логируется и
//       игнорируется, числа clamp/false/ignore.
//
// There are NO user macros for debug/fail-fast/diagnostic language: failure
// mode is derived from NDEBUG, diagnostics are always bilingual EN/RU.
// Нет пользовательских макросов для debug/fail-fast/языка диагностики: режим
// выводится из NDEBUG, диагностика всегда двуязычная EN/RU.
//
// Policy<Level> for explicit compile-time reasoning:
//   Tiers 1-3 are active; failure mode follows Debug (failFast=true,
//   softContain=false, debugDiagnostics=true) or Release (failFast=false,
//   softContain=true, debugDiagnostics=false). Tier check groups are derived
//   from Level itself. Light exists as an explicit Policy<Light> for static
//   assertions and as a selectable named SF_SAFETY_LEVEL_LIGHT tier.
//   Policy<Level> для static_assert: уровни 1-3 активны; режим ошибки следует
//   Debug/Release; группы проверок зависят от Level.
//
// Legacy-compatible fields / Совместимые поля:
//   basicMt, concurrentChecks (legacy containers, Medium+), boundsChecks
//   (Light+), heavyChecks (Hard), strictNetworkChecks, poisonOnRelease
//   (Medium+) keep their names for existing containers/network/allocator code.
//   Старые имена сохранены для существующих контейнеров/сети/аллокатора.

#define SF_SAFETY_LEVEL_LIGHT 1
#define SF_SAFETY_LEVEL_MEDIUM 2
#define SF_SAFETY_LEVEL_HARD 3

#ifndef SF_SAFETY_LEVEL
#define SF_SAFETY_LEVEL SF_SAFETY_LEVEL_MEDIUM
#endif

#if SF_SAFETY_LEVEL != SF_SAFETY_LEVEL_LIGHT && \
    SF_SAFETY_LEVEL != SF_SAFETY_LEVEL_MEDIUM && \
    SF_SAFETY_LEVEL != SF_SAFETY_LEVEL_HARD
#  error "SF_SAFETY_LEVEL must be SF_SAFETY_LEVEL_LIGHT, SF_SAFETY_LEVEL_MEDIUM or SF_SAFETY_LEVEL_HARD"
#endif

#if defined(FTL_SAFETY_COMPILE) && FTL_SAFETY_COMPILE && \
    SF_SAFETY_LEVEL != SF_SAFETY_LEVEL_HARD
#  error "FTL_SAFETY_COMPILE requires SF_SAFETY_LEVEL_HARD (compile-time safety profile)"
#endif

// Internal tier aliases / Внутренние псевдонимы уровней.
#define FTL_SF_TIER_LIGHT SF_SAFETY_LEVEL_LIGHT
#define FTL_SF_TIER_MEDIUM SF_SAFETY_LEVEL_MEDIUM
#define FTL_SF_TIER_HARD SF_SAFETY_LEVEL_HARD

#undef FTL_SF_TIER
#undef FTL_BUILD_DEBUG_DIAG
#undef FTL_BUILD_FAIL_FAST

#define FTL_SF_TIER SF_SAFETY_LEVEL

// Failure mode derives ONLY from standard NDEBUG (never user-settable).
// Режим ошибки выводится ТОЛЬКО из стандартного NDEBUG.
#if defined(NDEBUG)
#  define FTL_BUILD_DEBUG_DIAG 0
#  define FTL_BUILD_FAIL_FAST 0
#else
#  define FTL_BUILD_DEBUG_DIAG 1
#  define FTL_BUILD_FAIL_FAST 1
#endif

namespace ftl::sf {

enum class SafetyLevel : int {
    Light = SF_SAFETY_LEVEL_LIGHT,
    Medium = SF_SAFETY_LEVEL_MEDIUM,
    Hard = SF_SAFETY_LEVEL_HARD
};

// Aliases / Псевдонимы уровней.
inline constexpr SafetyLevel High = SafetyLevel::Hard;
inline constexpr SafetyLevel kSafetyLevel =
    static_cast<SafetyLevel>(SF_SAFETY_LEVEL);
inline constexpr bool kDebugDiagnostics = FTL_BUILD_DEBUG_DIAG != 0;

constexpr bool AtLeast(SafetyLevel level) noexcept {
    return static_cast<int>(kSafetyLevel) >= static_cast<int>(level);
}

constexpr const char* SafetyLevelName(SafetyLevel level) noexcept {
    switch (level) {
        case SafetyLevel::Light: return "Light";
        case SafetyLevel::Medium: return "Medium";
        case SafetyLevel::Hard: return "Hard";
    }
    return "Unknown";
}

constexpr const char* SafetyLevelNameRu(SafetyLevel level) noexcept {
    switch (level) {
        case SafetyLevel::Light: return "Лёгкий";
        case SafetyLevel::Medium: return "Средний";
        case SafetyLevel::Hard: return "Жёсткий";
    }
    return "Неизвестно";
}

// Compile-time policy table. Policy<Level> defines WHICH checks belong to a
// tier; failure mode follows standard build configuration:
//   Debug   (!NDEBUG): failFast=true,  softContain=false, debugDiagnostics=true
//   Release ( NDEBUG): failFast=false, softContain=true,  debugDiagnostics=false
// Contract checks/logging are active at all three tiers in both Debug and
// Release; release logs are never compiled out.
// Таблица политик: Policy<Level> задаёт проверки уровня; режим ошибки следует
// Debug/Release; проверки и логи активны на всех уровнях в обеих сборках.
template <SafetyLevel Level>
struct Policy {
    static constexpr SafetyLevel level = Level;
    static constexpr bool active = true;
    static constexpr bool debugBuild = FTL_BUILD_DEBUG_DIAG != 0;

    // Legacy-compatible fields / Совместимые старые поля.
    static constexpr bool basicMt = true;
    static constexpr bool concurrentChecks = Level >= SafetyLevel::Medium;
    static constexpr bool boundsChecks = true;
    static constexpr bool heavyChecks = Level >= SafetyLevel::Hard;
    static constexpr bool strictNetworkChecks =
        debugBuild || Level >= SafetyLevel::Medium;
    static constexpr bool poisonOnRelease = Level >= SafetyLevel::Medium;

    // Contract engine policy / Политика движка контрактов.
    static constexpr bool runtimeContracts = true;
    static constexpr bool compileTimeContracts = true;
    static constexpr bool contractDiagnostics = true;
    static constexpr bool contractLogging = true;
    static constexpr bool debugDiagnostics = debugBuild;
    static constexpr bool verboseContractDiagnostics = debugBuild;
    static constexpr bool failFast = FTL_BUILD_FAIL_FAST != 0;
    static constexpr bool softContain = FTL_BUILD_FAIL_FAST == 0;
    static constexpr bool contractAbort = failFast;

    // Tiered check groups / Группы проверок по уровням.
    static constexpr bool basicChecks = true;
    static constexpr bool failedAllocationChecks = true;
    static constexpr bool mediumChecks = Level >= SafetyLevel::Medium;
    static constexpr bool doubleFreeChecks = mediumChecks;
    static constexpr bool alignmentChecks = mediumChecks;
    static constexpr bool poisoningChecks = mediumChecks;
    static constexpr bool invariantChecks = mediumChecks;
    static constexpr bool numericChecks = mediumChecks;
    static constexpr bool aliasingChecks = mediumChecks;
    static constexpr bool threadingChecks = Level >= SafetyLevel::Hard;
    static constexpr bool concurrencyChecks = threadingChecks;
    static constexpr bool canaryChecks = threadingChecks;
    static constexpr bool livenessChecks = threadingChecks;
    static constexpr bool registryChecks = threadingChecks;
};

using CurrentPolicy = Policy<kSafetyLevel>;

// Legacy inline constants / Совместимые константы.
inline constexpr bool kConcurrentChecks = CurrentPolicy::concurrentChecks;
inline constexpr bool kBoundsChecks = CurrentPolicy::boundsChecks;
inline constexpr bool kHeavyChecks = CurrentPolicy::heavyChecks;
inline constexpr bool kStrictNetworkChecks = CurrentPolicy::strictNetworkChecks;
inline constexpr bool kPoisonOnRelease = CurrentPolicy::poisonOnRelease;

// Explicit policy constants / Явные константы политики.
inline constexpr bool kRuntimeContracts = CurrentPolicy::runtimeContracts;
inline constexpr bool kCompileTimeContracts =
    CurrentPolicy::compileTimeContracts;
inline constexpr bool kContractDiagnostics =
    CurrentPolicy::contractDiagnostics;
inline constexpr bool kContractLogging = CurrentPolicy::contractLogging;
inline constexpr bool kVerboseContractDiagnostics =
    CurrentPolicy::verboseContractDiagnostics;
inline constexpr bool kFailFast = CurrentPolicy::failFast;
inline constexpr bool kSoftContain = CurrentPolicy::softContain;
inline constexpr bool kContractAbort = CurrentPolicy::contractAbort;

inline constexpr bool kBasicChecks = CurrentPolicy::basicChecks;
inline constexpr bool kFailedAllocationChecks =
    CurrentPolicy::failedAllocationChecks;
inline constexpr bool kMediumChecks = CurrentPolicy::mediumChecks;
inline constexpr bool kDoubleFreeChecks = CurrentPolicy::doubleFreeChecks;
inline constexpr bool kAlignmentChecks = CurrentPolicy::alignmentChecks;
inline constexpr bool kPoisoningChecks = CurrentPolicy::poisoningChecks;
inline constexpr bool kInvariantChecks = CurrentPolicy::invariantChecks;
inline constexpr bool kNumericChecks = CurrentPolicy::numericChecks;
inline constexpr bool kAliasingChecks = CurrentPolicy::aliasingChecks;
inline constexpr bool kThreadingChecks = CurrentPolicy::threadingChecks;
inline constexpr bool kConcurrencyChecks = CurrentPolicy::concurrencyChecks;
inline constexpr bool kCanaryChecks = CurrentPolicy::canaryChecks;
inline constexpr bool kLivenessChecks = CurrentPolicy::livenessChecks;
inline constexpr bool kRegistryChecks = CurrentPolicy::registryChecks;

} // namespace ftl::sf
