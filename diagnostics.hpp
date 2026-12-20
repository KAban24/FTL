#pragma once

// SF diagnostics and bilingual advice / Диагностика SF и двуязычные подсказки.
//
// Build configuration is automatic from NDEBUG: Debug selects tier Hard with
// fail-fast; Release selects tier Medium with soft containment. Contract
// logging is active at SF tiers 1-3 in BOTH Debug and Release (release logs
// are never compiled out); kDebugDiagnostics gates only verbose debug-only
// advice/banner. All diagnostics are always bilingual EN/RU.
// Конфигурация автоматическая из NDEBUG: Debug — Hard/fail-fast, Release —
// Medium/мягкая обработка. Логи контрактов активны на уровнях SF 1-3 и в Debug,
// и в Release (логи release не вырезаются); kDebugDiagnostics управляет только
// подробными debug-советами/баннером. Вся диагностика всегда двуязычная EN/RU.

#include "config.hpp"
#include "types.hpp"

namespace ftl::sf {
namespace diag {

enum class Severity : int {
    Trace = 0,
    Info = 1,
    Tip = 2,
    Warning = 3,
    Error = 4
};

// Language selector retained for source compatibility. Diagnostics are
// always bilingual EN/RU; SetLanguage does not filter output.
// Селектор языка оставлен для совместимости; диагностика всегда EN/RU.
enum class Language : int {
    Both = 0,
    English = 1,
    Russian = 2
};

struct Stats {
    u64 Messages;
    u64 Suppressed;
    u64 Info;
    u64 Tips;
    u64 Warnings;
    u64 Errors;
};

using Sink = void (*)(const char* text, usize length, void* user) noexcept;

// True whenever contract diagnostics are compiled in (active SF tiers 1-3,
// i.e. both automatic Debug and Release builds), not debug-only.
// Истинно, когда диагностика контрактов активна (уровни 1-3, и Debug, и Release).
constexpr bool IsCompiledIn() noexcept { return ::ftl::sf::kContractLogging; }

void SetEnabled(bool enabled) noexcept;
[[nodiscard]] bool IsEnabled() noexcept;
void SetLanguage(Language language) noexcept;
[[nodiscard]] Language GetLanguage() noexcept;
void SetMinSeverity(Severity severity) noexcept;
[[nodiscard]] Severity GetMinSeverity() noexcept;
void SetSink(Sink sink, void* user) noexcept;
[[nodiscard]] Stats GetStats() noexcept;
void ResetStats() noexcept;

// Thread-safe. Formats one bilingual EN/RU message and forwards it to sink.
// Потокобезопасно: форматирует двуязычное сообщение EN/RU и передаёт в sink.
void Report(Severity severity, const char* id, const char* en, const char* ru,
            const char* adviceEn = nullptr, const char* adviceRu = nullptr) noexcept;

// Prints a bilingual explanation for a topic: "safety-level", "allocator",
// "containers", "ptr", "scheduler", "net", "clock", "all".
// Печатает двуязычное объяснение по теме.
void Explain(const char* topic) noexcept;

// Prints the active build configuration once (Debug/Release, tier, mode).
// Однократно печатает активную конфигурацию (Debug/Release, уровень, режим).
void PrintBanner() noexcept;
void ResetBanner() noexcept;

inline void Info(const char* id, const char* en, const char* ru) noexcept {
    Report(Severity::Info, id, en, ru);
}
inline void Tip(const char* id, const char* en, const char* ru,
                const char* adviceEn = nullptr, const char* adviceRu = nullptr) noexcept {
    Report(Severity::Tip, id, en, ru, adviceEn, adviceRu);
}
inline void Warn(const char* id, const char* en, const char* ru,
                 const char* adviceEn = nullptr, const char* adviceRu = nullptr) noexcept {
    Report(Severity::Warning, id, en, ru, adviceEn, adviceRu);
}
inline void Error(const char* id, const char* en, const char* ru,
                  const char* adviceEn = nullptr, const char* adviceRu = nullptr) noexcept {
    Report(Severity::Error, id, en, ru, adviceEn, adviceRu);
}

} // namespace diag
} // namespace ftl::sf

// Compile-time rule text visible in compiler/IDE diagnostics.
#define SF_RULE_TEXT(rule, en, ru) "SF-" rule ". EN: " en " | RU: " ru
#define SF_STATIC_REQUIRE(condition, rule, en, ru) \
    static_assert((condition), SF_RULE_TEXT(rule, en, ru))
#define SF_DEPRECATED_ADVICE(rule, en, ru) \
    [[deprecated("SF-" rule ". EN: " en " | RU: " ru)]]

// Verbose debug-only advice: gated by kDebugDiagnostics (Debug build).
// Подробные debug-советы: только при kDebugDiagnostics (Debug-сборка).
#define SF_DEBUG_REPORT(severity, id, en, ru) \
    do { \
        if constexpr (::ftl::sf::kDebugDiagnostics) { \
            ::ftl::sf::diag::Report(severity, id, en, ru); \
        } \
    } while (false)

#define SF_DEBUG_REPORT_ADVICE(severity, id, en, ru, adviceEn, adviceRu) \
    do { \
        if constexpr (::ftl::sf::kDebugDiagnostics) { \
            ::ftl::sf::diag::Report(severity, id, en, ru, adviceEn, adviceRu); \
        } \
    } while (false)
