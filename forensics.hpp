#pragma once

// FTL SF runtime forensics: shadow allocation tracker, bug event ring,
// deterministic correlation analyzer and single-run audit containment.
// Криминалистика SF: теневой трекер выделений, кольцо событий ошибок,
// детерминированный корреляционный анализ и аудит-удержание за один запуск.
//
// Debug builds keep a bounded, allocation-free shadow tracker for all tiers,
// record structured bug events, and can run in audit mode where active
// contract/container/allocator failures are recorded and safely contained
// instead of trapping. Default Debug behavior stays fail-fast on first bug.
// Release builds compile the tracker/recorder out completely; containment and
// bilingual logging stay active through contract.cpp.
// Debug-сборки держат ограниченный теневой трекер без выделений на всех
// уровнях, пишут структурированные события ошибок и поддерживают аудит-режим,
// где ошибки контрактов/контейнеров/аллокатора записываются и безопасно
// удерживаются вместо trap. Обычный Debug по-прежнему падает на первой ошибке.
// Release полностью вырезает трекер/запись; удержание и логи остаются в contract.cpp.
//
// The analyzer is a documented deterministic heuristic rule engine
// (FORENSIC-HEUR-* rules): grouping/dedup by bug class/site, confidence,
// severity, causal chain heuristics (Free -> UAF, OOB write -> corruption,
// race -> corruption, overflow -> corruption), root-cause ranking and
// recommended containment action. No fake ML and no dynamic allocation.

#include "config.hpp"
#include "types.hpp"
#include "containment.hpp"
#include "contract.hpp"
#include "diagnostics.hpp"
#include "fmt.hpp"

namespace ftl::sf::forensics {

inline constexpr usize kEventCapacity = 512;
inline constexpr usize kMaxFindings = 32;
inline constexpr usize kShadowBuckets = 1024;
inline constexpr usize kShadowWays = 4;
inline constexpr usize kShadowCapacity = kShadowBuckets * kShadowWays;
inline constexpr usize kReportCapacity = 16384;

enum class BugClass : u8 {
    BoundsRead = 0,
    BoundsWrite = 1,
    UseAfterFree = 2,
    DoubleFree = 3,
    InvalidFree = 4,
    UninitializedRead = 5,
    Overflow = 6,
    Leak = 7,
    DataRace = 8,
    Corruption = 9,
    NullAccess = 10,
    Aliasing = 11,
    None = 12,
    Count = 13
};

inline constexpr usize kBugClassCount = static_cast<usize>(BugClass::Count);

enum class FindingSeverity : u8 {
    Info = 0,
    Low = 1,
    Medium = 2,
    High = 3,
    Critical = 4
};

enum class ShadowFreeState : u8 {
    Live = 0,
    DoubleFree = 1,
    InvalidFree = 2,
    Unknown = 3
};

struct ShadowStats {
    usize Capacity;
    usize Live;
    usize Freed;
    u64 Allocations;
    u64 Frees;
    u64 DoubleFrees;
    u64 InvalidFrees;
    u64 Dropped;
    u64 UafChecks;
    u64 BoundsViolations;
    bool Overflowed;
};

inline constexpr const char* BugClassName(BugClass kind) noexcept {
    switch (kind) {
        case BugClass::BoundsRead: return "BoundsRead";
        case BugClass::BoundsWrite: return "BoundsWrite";
        case BugClass::UseAfterFree: return "UseAfterFree";
        case BugClass::DoubleFree: return "DoubleFree";
        case BugClass::InvalidFree: return "InvalidFree";
        case BugClass::UninitializedRead: return "UninitializedRead";
        case BugClass::Overflow: return "Overflow";
        case BugClass::Leak: return "Leak";
        case BugClass::DataRace: return "DataRace";
        case BugClass::Corruption: return "Corruption";
        case BugClass::NullAccess: return "NullAccess";
        case BugClass::Aliasing: return "Aliasing";
        case BugClass::None: return "None";
        case BugClass::Count: return "Count";
    }
    return "Unknown";
}

inline constexpr const char* BugClassRuleId(BugClass kind) noexcept {
    switch (kind) {
        case BugClass::BoundsRead: return "FORENSIC-HEUR-BOUNDS-READ";
        case BugClass::BoundsWrite: return "FORENSIC-HEUR-BOUNDS-WRITE";
        case BugClass::UseAfterFree: return "FORENSIC-HEUR-UAF-SHADOW";
        case BugClass::DoubleFree: return "FORENSIC-HEUR-DOUBLE-FREE";
        case BugClass::InvalidFree: return "FORENSIC-HEUR-INVALID-FREE";
        case BugClass::UninitializedRead: return "FORENSIC-HEUR-UNINIT-READ";
        case BugClass::Overflow: return "FORENSIC-HEUR-OVERFLOW";
        case BugClass::Leak: return "FORENSIC-HEUR-LEAK";
        case BugClass::DataRace: return "FORENSIC-HEUR-RACE-HOOK";
        case BugClass::Corruption: return "FORENSIC-HEUR-CORRUPTION";
        case BugClass::NullAccess: return "FORENSIC-HEUR-NULL";
        case BugClass::Aliasing: return "FORENSIC-HEUR-ALIAS";
        case BugClass::None: return "FORENSIC-HEUR-NONE";
        case BugClass::Count: return "FORENSIC-HEUR-COUNT";
    }
    return "FORENSIC-HEUR-UNKNOWN";
}

inline constexpr FindingSeverity BugClassSeverity(BugClass kind) noexcept {
    switch (kind) {
        case BugClass::BoundsRead: return FindingSeverity::Medium;
        case BugClass::BoundsWrite: return FindingSeverity::High;
        case BugClass::UseAfterFree: return FindingSeverity::Critical;
        case BugClass::DoubleFree: return FindingSeverity::Critical;
        case BugClass::InvalidFree: return FindingSeverity::Critical;
        case BugClass::UninitializedRead: return FindingSeverity::Medium;
        case BugClass::Overflow: return FindingSeverity::Medium;
        case BugClass::Leak: return FindingSeverity::Low;
        case BugClass::DataRace: return FindingSeverity::High;
        case BugClass::Corruption: return FindingSeverity::Critical;
        case BugClass::NullAccess: return FindingSeverity::High;
        case BugClass::Aliasing: return FindingSeverity::High;
        case BugClass::None: return FindingSeverity::Info;
        case BugClass::Count: return FindingSeverity::Info;
    }
    return FindingSeverity::Info;
}

inline constexpr u8 BugClassBaseConfidence(BugClass kind) noexcept {
    switch (kind) {
        case BugClass::BoundsRead: return 84;
        case BugClass::BoundsWrite: return 90;
        case BugClass::UseAfterFree: return 99;
        case BugClass::DoubleFree: return 97;
        case BugClass::InvalidFree: return 95;
        case BugClass::UninitializedRead: return 76;
        case BugClass::Overflow: return 86;
        case BugClass::Leak: return 80;
        case BugClass::DataRace: return 88;
        case BugClass::Corruption: return 92;
        case BugClass::NullAccess: return 90;
        case BugClass::Aliasing: return 85;
        case BugClass::None: return 0;
        case BugClass::Count: return 0;
    }
    return 0;
}

inline constexpr const char* SeverityName(FindingSeverity severity) noexcept {
    switch (severity) {
        case FindingSeverity::Info: return "INFO";
        case FindingSeverity::Low: return "LOW";
        case FindingSeverity::Medium: return "MEDIUM";
        case FindingSeverity::High: return "HIGH";
        case FindingSeverity::Critical: return "CRITICAL";
    }
    return "INFO";
}

inline constexpr const char* BugClassExplanationEn(BugClass kind) noexcept {
    switch (kind) {
        case BugClass::BoundsRead:
            return "Bounds read past the tracked object/allocation; the access was contained safely.";
        case BugClass::BoundsWrite:
            return "Bounds write past the tracked object/allocation; the access was redirected/contained.";
        case BugClass::UseAfterFree:
            return "Use-after-free: memory was accessed after free; correlation links the free site to the use.";
        case BugClass::DoubleFree:
            return "Double free detected by the shadow tracker; the second free was ignored safely.";
        case BugClass::InvalidFree:
            return "Invalid free of an unknown SF pointer; the free was rejected safely.";
        case BugClass::UninitializedRead:
            return "Read from uninitialized or untracked memory; value is treated as suspect.";
        case BugClass::Overflow:
            return "Arithmetic/size overflow in a checked operation; the invalid result was rejected.";
        case BugClass::Leak:
            return "Live shadow allocation remained reachable at leak finalization.";
        case BugClass::DataRace:
            return "Cross-thread access to an owner-tracked container; hook correlated a data race risk.";
        case BugClass::Corruption:
            return "Allocation/container metadata or canary corruption; corrupted state is quarantined.";
        case BugClass::NullAccess:
            return "Null/invalid pointer or failed allocation dereferenced or returned as null.";
        case BugClass::Aliasing:
            return "Overlapping/aliased memory ranges violated the non-overlap contract.";
        case BugClass::None:
        case BugClass::Count:
            return "No active finding.";
    }
    return "No active finding.";
}

inline constexpr const char* BugClassExplanationRu(BugClass kind) noexcept {
    switch (kind) {
        case BugClass::BoundsRead:
            return "Чтение за границами отслеживаемого объекта/выделения; обращение безопасно удержано.";
        case BugClass::BoundsWrite:
            return "Запись за границами отслеживаемого объекта/выделения; обращение перенаправлено/удержано.";
        case BugClass::UseAfterFree:
            return "Использование после освобождения: память прочитана/записана после free; связь с местом free найдена.";
        case BugClass::DoubleFree:
            return "Теневой трекер обнаружил повторное освобождение; второе освобождение безопасно проигнорировано.";
        case BugClass::InvalidFree:
            return "Недействительное освобождение неизвестного указателя SF; освобождение безопасно отклонено.";
        case BugClass::UninitializedRead:
            return "Чтение неинициализированной или неотслеживаемой памяти; значение считается подозрительным.";
        case BugClass::Overflow:
            return "Переполнение арифметики/размера в проверяемой операции; неверный результат отклонён.";
        case BugClass::Leak:
            return "Живое теневое выделение осталось при финализации утечек.";
        case BugClass::DataRace:
            return "Межпоточный доступ к контейнеру с владельцем; хук зафиксировал риск гонки данных.";
        case BugClass::Corruption:
            return "Повреждение метаданных/канарейки выделения или контейнера; повреждённое состояние изолировано.";
        case BugClass::NullAccess:
            return "Разыменование null/неверного указателя или возврат null при сбое выделения.";
        case BugClass::Aliasing:
            return "Перекрывающиеся/алиасящие области памяти нарушили контракт непересечения.";
        case BugClass::None:
        case BugClass::Count:
            return "Активных находок нет.";
    }
    return "Активных находок нет.";
}

inline constexpr const char* BugClassFixEn(BugClass kind) noexcept {
    switch (kind) {
        case BugClass::BoundsRead:
        case BugClass::BoundsWrite:
            return "Validate index/offset and length against size()/capacity before access; fix off-by-one.";
        case BugClass::UseAfterFree:
            return "Null or replace owning pointers after free; use ftl::sf::mt ownership/locks and rerun.";
        case BugClass::DoubleFree:
        case BugClass::InvalidFree:
            return "Free only live pointers returned by SF allocation once and reset the owner afterwards.";
        case BugClass::UninitializedRead:
            return "Initialize the buffer/object before reading and keep reads inside tracked lifetimes.";
        case BugClass::Overflow:
            return "Check multiplication/addition before allocating or indexing; reject/clamp oversized requests.";
        case BugClass::Leak:
            return "Release the allocation on all paths (including error paths) and verify with FinalizeLeaks.";
        case BugClass::DataRace:
            return "Use ftl::sf::mt containers or explicit locks; never touch an owner-tracked container from another thread.";
        case BugClass::Corruption:
            return "Fix out-of-bounds/cross-thread writes before freeing; hard allocator quarantines the damaged block.";
        case BugClass::NullAccess:
            return "Check nullable/allocation results before dereference and handle out-of-memory paths.";
        case BugClass::Aliasing:
            return "Use disjoint buffers or copy through a temporary when ranges may overlap.";
        case BugClass::None:
        case BugClass::Count:
            return "No action needed.";
    }
    return "No action needed.";
}

inline constexpr const char* BugClassFixRu(BugClass kind) noexcept {
    switch (kind) {
        case BugClass::BoundsRead:
        case BugClass::BoundsWrite:
            return "Проверяй индекс/смещение и длину относительно size()/capacity до доступа; исправь ошибку на единицу.";
        case BugClass::UseAfterFree:
            return "Обнуляй/заменяй владеющие указатели после free; используй ftl::sf::mt и повтори проверку.";
        case BugClass::DoubleFree:
        case BugClass::InvalidFree:
            return "Освобождай только живые указатели SF один раз и сбрасывай владельца после free.";
        case BugClass::UninitializedRead:
            return "Инициализируй буфер/объект до чтения и не выходи за время жизни отслеживаемых объектов.";
        case BugClass::Overflow:
            return "Проверяй умножение/сложение до выделения или индексации; отклоняй/ограничивай огромные запросы.";
        case BugClass::Leak:
            return "Освобождай выделение на всех путях (включая ошибки) и проверяй через FinalizeLeaks.";
        case BugClass::DataRace:
            return "Используй контейнеры ftl::sf::mt или явные блокировки; не трогай контейнер с владельцем из другого потока.";
        case BugClass::Corruption:
            return "Исправь записи за границы/из других потоков до free; жёсткий аллокатор изолирует повреждённый блок.";
        case BugClass::NullAccess:
            return "Проверяй указатели и результат выделения до разыменования и обрабатывай нехватку памяти.";
        case BugClass::Aliasing:
            return "Используй непересекающиеся буферы или копируй через временный при возможном перекрытии.";
        case BugClass::None:
        case BugClass::Count:
            return "Действий не требуется.";
    }
    return "Действий не требуется.";
}

inline constexpr containment::Action BugClassAction(BugClass kind) noexcept {
    switch (kind) {
        case BugClass::BoundsRead:
        case BugClass::BoundsWrite:
            return containment::Action::UseSink;
        case BugClass::UseAfterFree:
            return containment::Action::Quarantine;
        case BugClass::DoubleFree:
        case BugClass::InvalidFree:
            return containment::Action::Ignore;
        case BugClass::UninitializedRead:
            return containment::Action::Fallback;
        case BugClass::Overflow:
            return containment::Action::Clamp;
        case BugClass::Leak:
            return containment::Action::Rebuild;
        case BugClass::DataRace:
            return containment::Action::Quarantine;
        case BugClass::Corruption:
            return containment::Action::ClearCorrupted;
        case BugClass::NullAccess:
            return containment::Action::Fallback;
        case BugClass::Aliasing:
            return containment::Action::Rebuild;
        case BugClass::None:
        case BugClass::Count:
            return containment::Action::Ignore;
    }
    return containment::Action::Ignore;
}

struct Event {
    u64 Seq;
    BugClass Kind;
    uptr Address;
    usize Size;
    isize Offset;
    const char* File;
    int Line;
    const char* Code;
    const char* Detail;
    const char* CauseFile;
    int CauseLine;
    uptr Thread;
};

struct Finding {
    BugClass Kind;
    FindingSeverity Severity;
    u8 Confidence;
    u32 Count;
    u64 FirstSeq;
    u64 LastSeq;
    uptr Address;
    const char* File;
    int Line;
    const char* Code;
    const char* RuleId;
    const char* ExplanationEn;
    const char* ExplanationRu;
    const char* FixEn;
    const char* FixRu;
    const char* CauseFile;
    int CauseLine;
    bool HasChain;
    BugClass ChainFrom;
    const char* ChainRuleId;
    containment::Action Action;
};

struct Report {
    usize Count;
    usize TotalEvents;
    u64 FirstSeq;
    u64 LastSeq;
    BugClass RootCause;
    usize RootIndex;
    const char* RootCode;
    containment::Action RootAction;
    Finding Findings[kMaxFindings];
};

#ifndef NDEBUG

namespace detail {

struct ShadowEntry {
    uptr Address;
    usize Size;
    const char* AllocFile;
    int AllocLine;
    const char* FreeFile;
    int FreeLine;
    u8 State;
    u8 Reserved[3];
    u32 Thread;
};

struct ShadowState {
    u32 Lock;
    ShadowEntry Entries[kShadowCapacity];
    usize LiveCount;
    usize FreedCount;
    u64 Allocations;
    u64 Frees;
    u64 DoubleFrees;
    u64 InvalidFrees;
    u64 Dropped;
    u64 UafChecks;
    u64 BoundsViolations;
    bool Overflowed;
};

struct EventState {
    u32 Lock;
    u64 NextSeq;
    u64 EventsTotal;
    usize EventCount;
    usize EventHead;
    u64 FirstSeq;
    u64 LastSeq;
    Event Events[kEventCapacity];
};

inline ShadowState gShadow{};
inline EventState gEvents{};
inline u32 gEnabledFlag = 1;
inline u32 gAuditFlag = 0;
inline u32 gAuditLock = 0;
inline u32 gAuditScopeCount = 0;
inline u32 gAuditBaseFlag = 0;

inline void LockField(u32& lock) noexcept {
    while (__atomic_exchange_n(&lock, 1u, __ATOMIC_ACQUIRE) != 0u) {
        while (__atomic_load_n(&lock, __ATOMIC_RELAXED) != 0u) {
        }
    }
}

inline void UnlockField(u32& lock) noexcept {
    __atomic_store_n(&lock, 0u, __ATOMIC_RELEASE);
}

inline u32& AutoSuppressDepth() noexcept {
    static thread_local u32 depth = 0;
    return depth;
}

inline uptr CurrentThreadTag() noexcept {
    static thread_local u8 tag = 0;
    return reinterpret_cast<uptr>(&tag);
}

inline bool StrEqual(const char* left, const char* right) noexcept {
    if (left == right) {
        return true;
    }
    if (left == nullptr || right == nullptr) {
        return false;
    }
    while (*left != '\0' && *left == *right) {
        ++left;
        ++right;
    }
    return *left == *right;
}

inline bool CodeContains(const char* text, const char* fragment) noexcept {
    if (text == nullptr || fragment == nullptr) {
        return false;
    }
    if (fragment[0] == '\0') {
        return true;
    }
    for (const char* start = text; *start != '\0'; ++start) {
        const char* left = start;
        const char* right = fragment;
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

inline usize ShadowBucketIndex(uptr address) noexcept {
    u64 value = static_cast<u64>(address);
    value ^= value >> 33;
    value *= 0xff51afd7ed558ccdull;
    value ^= value >> 33;
    return static_cast<usize>(value) & (kShadowBuckets - 1);
}

inline ShadowEntry* ShadowBucket(uptr address) noexcept {
    return &gShadow.Entries[ShadowBucketIndex(address) * kShadowWays];
}

inline void AppendEvent(BugClass kind, uptr address, usize size, isize offset,
                        const char* file, int line, const char* code,
                        const char* detail, const char* causeFile,
                        int causeLine) noexcept {
    if (kind == BugClass::None || kind >= BugClass::Count) {
        return;
    }
    if (__atomic_load_n(&gEnabledFlag, __ATOMIC_RELAXED) == 0u) {
        return;
    }
    const uptr threadTag = CurrentThreadTag();
    EventState& state = gEvents;
    LockField(state.Lock);
    ++state.NextSeq;
    const u64 seq = state.NextSeq;
    const usize index = state.EventHead & (kEventCapacity - 1);
    Event& event = state.Events[index];
    event.Seq = seq;
    event.Kind = kind;
    event.Address = address;
    event.Size = size;
    event.Offset = offset;
    event.File = file;
    event.Line = line;
    event.Code = code;
    event.Detail = detail;
    event.CauseFile = causeFile;
    event.CauseLine = causeLine;
    event.Thread = threadTag;
    state.EventHead = (index + 1) & (kEventCapacity - 1);
    if (state.EventCount < kEventCapacity) {
        ++state.EventCount;
    }
    if (state.EventsTotal == 0) {
        state.FirstSeq = seq;
    }
    state.LastSeq = seq;
    ++state.EventsTotal;
    UnlockField(state.Lock);
}

inline bool IsBoundsReadCode(const char* code) noexcept {
    return CodeContains(code, "CONT-07") ||
           CodeContains(code, "CONT-16") ||
           CodeContains(code, "CONT-33") ||
           CodeContains(code, "CONT-36") ||
           CodeContains(code, "CONT-06R") ||
           CodeContains(code, "CONT-15R") ||
           CodeContains(code, "CONT-19R") ||
           CodeContains(code, "CONT-20R") ||
           CodeContains(code, "CONT-32R") ||
           CodeContains(code, "CONT-35R") ||
           CodeContains(code, "CONT-38R") ||
           CodeContains(code, "CONT-39R");
}

inline bool IsBoundsWriteCode(const char* code) noexcept {
    return CodeContains(code, "CONT-06") ||
           CodeContains(code, "CONT-15") ||
           CodeContains(code, "CONT-19") ||
           CodeContains(code, "CONT-20") ||
           CodeContains(code, "CONT-32") ||
           CodeContains(code, "CONT-35") ||
           CodeContains(code, "CONT-38") ||
           CodeContains(code, "CONT-39");
}

inline BugClass ClassifyContractFailure(const char* code, int contractKind,
                                        bool heavy) noexcept {
    if (CodeContains(code, "DOUBLE")) {
        return BugClass::DoubleFree;
    }
    if (CodeContains(code, "INVALID") || CodeContains(code, "UNKNOWN")) {
        return BugClass::InvalidFree;
    }
    if (CodeContains(code, "CANARY") || CodeContains(code, "CORRUPT") ||
        CodeContains(code, "META")) {
        return BugClass::Corruption;
    }
    if (CodeContains(code, "UAF")) {
        return BugClass::UseAfterFree;
    }
    if (CodeContains(code, "LEAK")) {
        return BugClass::Leak;
    }
    if (CodeContains(code, "RACE")) {
        return BugClass::DataRace;
    }
    if (CodeContains(code, "UNINIT")) {
        return BugClass::UninitializedRead;
    }
    if (CodeContains(code, "OVERFLOW")) {
        return BugClass::Overflow;
    }
    switch (contractKind) {
        case 3: // Bounds
            if (IsBoundsReadCode(code)) {
                return BugClass::BoundsRead;
            }
            return BugClass::BoundsWrite;
        case 4: // Overflow
            return BugClass::Overflow;
        case 5: // Null
            return BugClass::NullAccess;
        case 6: // Alignment
            return BugClass::Corruption;
        case 7: // Aliasing
            return BugClass::Aliasing;
        case 8: // Numeric
            return BugClass::Overflow;
        case 9: // Lifetime
            if (heavy) {
                return BugClass::Corruption;
            }
            return BugClass::UseAfterFree;
        case 10: // Threading
            return BugClass::DataRace;
        case 2: // Invariant
            return BugClass::Corruption;
        case 11: // Custom
            if (IsBoundsReadCode(code)) {
                return BugClass::BoundsRead;
            }
            if (IsBoundsWriteCode(code) || CodeContains(code, "BOUNDS")) {
                return BugClass::BoundsWrite;
            }
            if (CodeContains(code, "STR-01") || CodeContains(code, "CONT-03") ||
                CodeContains(code, "CONT-08")) {
                return BugClass::Overflow;
            }
            if (CodeContains(code, "CONT-02") || CodeContains(code, "STR-02") ||
                CodeContains(code, "CONT-25") || CodeContains(code, "NULL") ||
                CodeContains(code, "ALLOC")) {
                return BugClass::NullAccess;
            }
            if (CodeContains(code, "ALIAS") || CodeContains(code, "OVERLAP")) {
                return BugClass::Aliasing;
            }
            return BugClass::Corruption;
        default:
            return BugClass::Corruption;
    }
}

inline void RecordLeakEvent(uptr address, usize size, const char* file,
                            int line) noexcept {
    AppendEvent(BugClass::Leak, address, size, 0, file, line, "FORENSIC-LEAK",
                nullptr, nullptr, 0);
}

inline void ResetStateLocked() noexcept {
    EventState& events = gEvents;
    events.NextSeq = 0;
    events.EventsTotal = 0;
    events.EventCount = 0;
    events.EventHead = 0;
    events.FirstSeq = 0;
    events.LastSeq = 0;
    ShadowState& shadow = gShadow;
    shadow.LiveCount = 0;
    shadow.FreedCount = 0;
    shadow.Allocations = 0;
    shadow.Frees = 0;
    shadow.DoubleFrees = 0;
    shadow.InvalidFrees = 0;
    shadow.Dropped = 0;
    shadow.UafChecks = 0;
    shadow.BoundsViolations = 0;
    shadow.Overflowed = false;
    for (usize i = 0; i < kShadowCapacity; ++i) {
        ShadowEntry& entry = shadow.Entries[i];
        if (entry.State == 1) {
            entry.State = 3;
        } else if (entry.State == 2) {
            entry.State = 0;
            entry.Address = 0;
        }
        entry.Size = 0;
        entry.AllocFile = nullptr;
        entry.AllocLine = 0;
        entry.FreeFile = nullptr;
        entry.FreeLine = 0;
        entry.Reserved[0] = 0;
        entry.Reserved[1] = 0;
        entry.Reserved[2] = 0;
        entry.Thread = 0;
    }
}

inline usize FindShadowEntryLocked(ShadowEntry* bucket, uptr address) noexcept {
    for (usize way = 0; way < kShadowWays; ++way) {
        const ShadowEntry& entry = bucket[way];
        if (entry.State != 0 && entry.Address == address) {
            return way;
        }
    }
    return kShadowWays;
}

} // namespace detail

inline bool Enabled() noexcept {
    return __atomic_load_n(&detail::gEnabledFlag, __ATOMIC_RELAXED) != 0u;
}

inline void SetEnabled(bool enabled) noexcept {
    __atomic_store_n(&detail::gEnabledFlag, enabled ? 1u : 0u,
                     __ATOMIC_RELEASE);
}

inline bool AuditMode() noexcept {
    return __atomic_load_n(&detail::gAuditFlag, __ATOMIC_RELAXED) != 0u;
}

inline void SetAuditMode(bool enabled) noexcept {
    detail::LockField(detail::gAuditLock);
    detail::gAuditBaseFlag = enabled ? 1u : 0u;
    const u32 effective =
        (detail::gAuditBaseFlag != 0u || detail::gAuditScopeCount != 0u)
            ? 1u : 0u;
    __atomic_store_n(&detail::gAuditFlag, effective, __ATOMIC_RELEASE);
    detail::UnlockField(detail::gAuditLock);
}

inline void BeginAudit() noexcept { SetAuditMode(true); }
inline void EndAudit() noexcept { SetAuditMode(false); }

namespace detail {
inline void EnterAuditScope() noexcept {
    LockField(gAuditLock);
    ++gAuditScopeCount;
    __atomic_store_n(&gAuditFlag, 1u, __ATOMIC_RELEASE);
    UnlockField(gAuditLock);
}
inline void LeaveAuditScope() noexcept {
    LockField(gAuditLock);
    if (gAuditScopeCount != 0u) {
        --gAuditScopeCount;
    }
    const u32 effective =
        (gAuditBaseFlag != 0u || gAuditScopeCount != 0u) ? 1u : 0u;
    __atomic_store_n(&gAuditFlag, effective, __ATOMIC_RELEASE);
    UnlockField(gAuditLock);
}
} // namespace detail

class AuditScope {
public:
    AuditScope() noexcept { detail::EnterAuditScope(); }
    ~AuditScope() noexcept { detail::LeaveAuditScope(); }
    AuditScope(const AuditScope&) = delete;
    AuditScope& operator=(const AuditScope&) = delete;
    AuditScope(AuditScope&&) = delete;
    AuditScope& operator=(AuditScope&&) = delete;
};

inline bool IsAutoRecordSuppressed() noexcept {
    return detail::AutoSuppressDepth() != 0u;
}

class AutoRecordSuppression {
public:
    AutoRecordSuppression() noexcept {
        ++detail::AutoSuppressDepth();
    }
    ~AutoRecordSuppression() noexcept {
        u32& depth = detail::AutoSuppressDepth();
        if (depth != 0u) {
            --depth;
        }
    }
    AutoRecordSuppression(const AutoRecordSuppression&) = delete;
    AutoRecordSuppression& operator=(const AutoRecordSuppression&) = delete;
};

inline void Reset() noexcept {
    detail::LockField(detail::gEvents.Lock);
    detail::LockField(detail::gShadow.Lock);
    detail::ResetStateLocked();
    detail::UnlockField(detail::gShadow.Lock);
    detail::UnlockField(detail::gEvents.Lock);
    detail::AutoSuppressDepth() = 0;
    __atomic_store_n(&detail::gEnabledFlag, 1u, __ATOMIC_RELEASE);
    detail::LockField(detail::gAuditLock);
    detail::gAuditBaseFlag = 0u;
    detail::gAuditScopeCount = 0u;
    __atomic_store_n(&detail::gAuditFlag, 0u, __ATOMIC_RELEASE);
    detail::UnlockField(detail::gAuditLock);
}

inline void ResetShadow() noexcept {
    detail::ShadowState& shadow = detail::gShadow;
    detail::LockField(shadow.Lock);
    shadow.LiveCount = 0;
    shadow.FreedCount = 0;
    shadow.Allocations = 0;
    shadow.Frees = 0;
    shadow.DoubleFrees = 0;
    shadow.InvalidFrees = 0;
    shadow.Dropped = 0;
    shadow.UafChecks = 0;
    shadow.BoundsViolations = 0;
    shadow.Overflowed = false;
    for (usize i = 0; i < kShadowCapacity; ++i) {
        detail::ShadowEntry& entry = shadow.Entries[i];
        if (entry.State == 1) {
            entry.State = 3;
        } else if (entry.State == 2) {
            entry.State = 0;
            entry.Address = 0;
        }
        entry.Size = 0;
        entry.AllocFile = nullptr;
        entry.AllocLine = 0;
        entry.FreeFile = nullptr;
        entry.FreeLine = 0;
        entry.Reserved[0] = 0;
        entry.Reserved[1] = 0;
        entry.Reserved[2] = 0;
        entry.Thread = 0;
    }
    detail::UnlockField(shadow.Lock);
}

inline void ShadowRecordAlloc(void* pointer, usize size, const char* file,
                              int line) noexcept {
    if (pointer == nullptr) {
        return;
    }
    const uptr address = reinterpret_cast<uptr>(pointer);
    detail::ShadowState& shadow = detail::gShadow;
    detail::LockField(shadow.Lock);
    detail::ShadowEntry* bucket = detail::ShadowBucket(address);
    usize way = detail::FindShadowEntryLocked(bucket, address);
    if (way < kShadowWays) {
        detail::ShadowEntry& entry = bucket[way];
        if (entry.State == 2) {
            --shadow.FreedCount;
        }
        if (entry.State != 1) {
            ++shadow.LiveCount;
        }
        entry.State = 1;
        entry.Size = size;
        entry.AllocFile = file;
        entry.AllocLine = line;
        entry.FreeFile = nullptr;
        entry.FreeLine = 0;
        entry.Reserved[0] = 0;
        entry.Reserved[1] = 0;
        entry.Reserved[2] = 0;
        entry.Thread = static_cast<u32>(detail::CurrentThreadTag());
        ++shadow.Allocations;
        detail::UnlockField(shadow.Lock);
        return;
    }
    usize emptyWay = kShadowWays;
    usize freedWay = kShadowWays;
    for (usize candidate = 0; candidate < kShadowWays; ++candidate) {
        const u8 state = bucket[candidate].State;
        if (state == 0 && emptyWay == kShadowWays) {
            emptyWay = candidate;
        } else if ((state == 2 || state == 3) && freedWay == kShadowWays) {
            freedWay = candidate;
        }
    }
    if (emptyWay >= kShadowWays && freedWay >= kShadowWays) {
        ++shadow.Dropped;
        shadow.Overflowed = true;
        detail::UnlockField(shadow.Lock);
        return;
    }
    const usize target = emptyWay < kShadowWays ? emptyWay : freedWay;
    if (target == freedWay && freedWay < kShadowWays) {
        if (bucket[target].State == 2) {
            --shadow.FreedCount;
        }
        shadow.Overflowed = true;
    }
    detail::ShadowEntry& entry = bucket[target];
    entry.Address = address;
    entry.Size = size;
    entry.AllocFile = file;
    entry.AllocLine = line;
    entry.FreeFile = nullptr;
    entry.FreeLine = 0;
    entry.State = 1;
    entry.Reserved[0] = 0;
    entry.Reserved[1] = 0;
    entry.Reserved[2] = 0;
    entry.Thread = static_cast<u32>(detail::CurrentThreadTag());
    ++shadow.LiveCount;
    ++shadow.Allocations;
    detail::UnlockField(shadow.Lock);
}

inline ShadowFreeState ShadowCheckFree(const void* pointer,
                                       const char* file,
                                       int line) noexcept {
    (void)file;
    (void)line;
    if (pointer == nullptr) {
        return ShadowFreeState::Unknown;
    }
    const uptr address = reinterpret_cast<uptr>(pointer);
    detail::ShadowState& shadow = detail::gShadow;
    detail::LockField(shadow.Lock);
    detail::ShadowEntry* bucket = detail::ShadowBucket(address);
    const usize way = detail::FindShadowEntryLocked(bucket, address);
    if (way < kShadowWays) {
        if (bucket[way].State == 3) {
            detail::UnlockField(shadow.Lock);
            return ShadowFreeState::Unknown;
        }
        const ShadowFreeState state =
            bucket[way].State == 1 ? ShadowFreeState::Live
                                   : ShadowFreeState::DoubleFree;
        if (state == ShadowFreeState::DoubleFree) {
            ++shadow.DoubleFrees;
        }
        detail::UnlockField(shadow.Lock);
        return state;
    }
    const bool overflowed = shadow.Overflowed;
    if (overflowed) {
        detail::UnlockField(shadow.Lock);
        return ShadowFreeState::Unknown;
    }
    ++shadow.InvalidFrees;
    detail::UnlockField(shadow.Lock);
    return ShadowFreeState::InvalidFree;
}

inline void ShadowMarkFreed(void* pointer, const char* file,
                            int line) noexcept {
    if (pointer == nullptr) {
        return;
    }
    const uptr address = reinterpret_cast<uptr>(pointer);
    detail::ShadowState& shadow = detail::gShadow;
    detail::LockField(shadow.Lock);
    detail::ShadowEntry* bucket = detail::ShadowBucket(address);
    const usize way = detail::FindShadowEntryLocked(bucket, address);
    if (way < kShadowWays && bucket[way].State == 1) {
        detail::ShadowEntry& entry = bucket[way];
        entry.State = 2;
        entry.FreeFile = file;
        entry.FreeLine = line;
        --shadow.LiveCount;
        ++shadow.FreedCount;
        ++shadow.Frees;
    }
    detail::UnlockField(shadow.Lock);
}

inline usize ShadowPoisonAndMarkFreed(void* pointer, const char* file,
                                      int line) noexcept {
    if (pointer == nullptr) {
        return 0;
    }
    const uptr address = reinterpret_cast<uptr>(pointer);
    detail::ShadowState& shadow = detail::gShadow;
    usize size = 0;
    bool found = false;
    detail::LockField(shadow.Lock);
    detail::ShadowEntry* bucket = detail::ShadowBucket(address);
    const usize way = detail::FindShadowEntryLocked(bucket, address);
    if (way < kShadowWays && bucket[way].State == 1) {
        detail::ShadowEntry& entry = bucket[way];
        size = entry.Size;
        entry.State = 2;
        entry.FreeFile = file;
        entry.FreeLine = line;
        --shadow.LiveCount;
        ++shadow.FreedCount;
        ++shadow.Frees;
        found = true;
    }
    detail::UnlockField(shadow.Lock);
    if (found && size != 0) {
        volatile u8* bytes = static_cast<volatile u8*>(pointer);
        for (usize i = 0; i < size; ++i) {
            bytes[i] = 0xDD;
        }
    }
    return found ? size : 0;
}

inline ShadowFreeState ShadowClaimFree(void* pointer, const char* file,
                                       int line) noexcept {
    if (pointer == nullptr) {
        return ShadowFreeState::Unknown;
    }
    const uptr address = reinterpret_cast<uptr>(pointer);
    detail::ShadowState& shadow = detail::gShadow;
    usize poisonBytes = 0u;
    ShadowFreeState result = ShadowFreeState::Unknown;
    detail::LockField(shadow.Lock);
    detail::ShadowEntry* bucket = detail::ShadowBucket(address);
    const usize way = detail::FindShadowEntryLocked(bucket, address);
    if (way < kShadowWays) {
        detail::ShadowEntry& entry = bucket[way];
        if (entry.State == 1) {
            poisonBytes = entry.Size;
            entry.State = 2;
            entry.FreeFile = file;
            entry.FreeLine = line;
            --shadow.LiveCount;
            ++shadow.FreedCount;
            ++shadow.Frees;
            result = ShadowFreeState::Live;
        } else if (entry.State == 2) {
            ++shadow.DoubleFrees;
            result = ShadowFreeState::DoubleFree;
        } else {
            result = ShadowFreeState::Unknown;
        }
    } else if (shadow.Overflowed) {
        result = ShadowFreeState::Unknown;
    } else {
        ++shadow.InvalidFrees;
        result = ShadowFreeState::InvalidFree;
    }
    detail::UnlockField(shadow.Lock);
    if (result == ShadowFreeState::Live && poisonBytes != 0u) {
        volatile u8* bytes = static_cast<volatile u8*>(pointer);
        for (usize i = 0; i < poisonBytes; ++i) {
            bytes[i] = 0xDD;
        }
    }
    return result;
}

inline ShadowStats GetShadowStats() noexcept {
    ShadowStats stats{};
    stats.Capacity = kShadowCapacity;
    detail::ShadowState& shadow = detail::gShadow;
    detail::LockField(shadow.Lock);
    stats.Live = shadow.LiveCount;
    stats.Freed = shadow.FreedCount;
    stats.Allocations = shadow.Allocations;
    stats.Frees = shadow.Frees;
    stats.DoubleFrees = shadow.DoubleFrees;
    stats.InvalidFrees = shadow.InvalidFrees;
    stats.Dropped = shadow.Dropped;
    stats.UafChecks = shadow.UafChecks;
    stats.BoundsViolations = shadow.BoundsViolations;
    stats.Overflowed = shadow.Overflowed;
    detail::UnlockField(shadow.Lock);
    return stats;
}

inline bool CheckRead(const void* pointer, usize offset, usize size,
                      const char* file = nullptr, int line = 0,
                      const char* code = nullptr) noexcept {
    if (pointer == nullptr || !Enabled()) {
        return true;
    }
    const uptr address = reinterpret_cast<uptr>(pointer);
    detail::ShadowState& shadow = detail::gShadow;
    bool found = false;
    bool freed = false;
    bool outOfBounds = false;
    usize entrySize = 0;
    const char* freeFile = nullptr;
    int freeLine = 0;
    detail::LockField(shadow.Lock);
    detail::ShadowEntry* bucket = detail::ShadowBucket(address);
    const usize way = detail::FindShadowEntryLocked(bucket, address);
    if (way < kShadowWays) {
        found = true;
        detail::ShadowEntry& entry = bucket[way];
        freed = entry.State == 2;
        entrySize = entry.Size;
        freeFile = entry.FreeFile;
        freeLine = entry.FreeLine;
        if (freed) {
            ++shadow.UafChecks;
        } else if (offset > entrySize || size > entrySize - offset) {
            outOfBounds = true;
            ++shadow.BoundsViolations;
        }
    }
    detail::UnlockField(shadow.Lock);
    if (!found) {
        return true;
    }
    if (freed) {
        detail::AppendEvent(BugClass::UseAfterFree, address, size,
                            static_cast<isize>(offset), file, line,
                            code != nullptr ? code : "FORENSIC-UAF", nullptr,
                            freeFile, freeLine);
        return false;
    }
    if (outOfBounds) {
        detail::AppendEvent(BugClass::BoundsRead, address, size,
                            static_cast<isize>(offset), file, line,
                            code != nullptr ? code : "FORENSIC-BOUNDS-READ",
                            nullptr, nullptr, 0);
        return false;
    }
    return true;
}

inline bool CheckWrite(const void* pointer, usize offset, usize size,
                       const char* file = nullptr, int line = 0,
                       const char* code = nullptr) noexcept {
    if (pointer == nullptr || !Enabled()) {
        return true;
    }
    const uptr address = reinterpret_cast<uptr>(pointer);
    detail::ShadowState& shadow = detail::gShadow;
    bool found = false;
    bool freed = false;
    bool outOfBounds = false;
    usize entrySize = 0;
    const char* freeFile = nullptr;
    int freeLine = 0;
    detail::LockField(shadow.Lock);
    detail::ShadowEntry* bucket = detail::ShadowBucket(address);
    const usize way = detail::FindShadowEntryLocked(bucket, address);
    if (way < kShadowWays) {
        found = true;
        detail::ShadowEntry& entry = bucket[way];
        freed = entry.State == 2;
        entrySize = entry.Size;
        freeFile = entry.FreeFile;
        freeLine = entry.FreeLine;
        if (freed) {
            ++shadow.UafChecks;
        } else if (offset > entrySize || size > entrySize - offset) {
            outOfBounds = true;
            ++shadow.BoundsViolations;
        }
    }
    detail::UnlockField(shadow.Lock);
    if (!found) {
        return true;
    }
    if (freed) {
        detail::AppendEvent(BugClass::UseAfterFree, address, size,
                            static_cast<isize>(offset), file, line,
                            code != nullptr ? code : "FORENSIC-UAF", nullptr,
                            freeFile, freeLine);
        return false;
    }
    if (outOfBounds) {
        detail::AppendEvent(BugClass::BoundsWrite, address, size,
                            static_cast<isize>(offset), file, line,
                            code != nullptr ? code : "FORENSIC-BOUNDS-WRITE",
                            nullptr, nullptr, 0);
        return false;
    }
    return true;
}

inline void RecordBoundsRead(const void* base, usize offset, usize size,
                             const char* file, int line,
                             const char* code = nullptr) noexcept {
    detail::AppendEvent(BugClass::BoundsRead, reinterpret_cast<uptr>(base),
                        size, static_cast<isize>(offset), file, line,
                        code != nullptr ? code : "FORENSIC-BOUNDS-READ",
                        nullptr, nullptr, 0);
}

inline void RecordBoundsWrite(const void* base, usize offset, usize size,
                              const char* file, int line,
                              const char* code = nullptr) noexcept {
    detail::AppendEvent(BugClass::BoundsWrite, reinterpret_cast<uptr>(base),
                        size, static_cast<isize>(offset), file, line,
                        code != nullptr ? code : "FORENSIC-BOUNDS-WRITE",
                        nullptr, nullptr, 0);
}

inline void RecordUseAfterFree(const void* pointer, usize offset, usize size,
                               const char* file, int line,
                               const char* code = nullptr,
                               const char* freeFile = nullptr,
                               int freeLine = 0) noexcept {
    detail::AppendEvent(BugClass::UseAfterFree,
                        reinterpret_cast<uptr>(pointer), size,
                        static_cast<isize>(offset), file, line,
                        code != nullptr ? code : "FORENSIC-UAF", nullptr,
                        freeFile, freeLine);
}

inline void RecordDoubleFree(void* pointer, const char* file, int line,
                             usize size = 0,
                             const char* code = nullptr) noexcept {
    detail::AppendEvent(BugClass::DoubleFree,
                        reinterpret_cast<uptr>(pointer), size, 0, file, line,
                        code != nullptr ? code : "FORENSIC-DOUBLE-FREE",
                        nullptr, nullptr, 0);
}

inline void RecordInvalidFree(void* pointer, const char* file, int line,
                              const char* code = nullptr) noexcept {
    detail::AppendEvent(BugClass::InvalidFree,
                        reinterpret_cast<uptr>(pointer), 0, 0, file, line,
                        code != nullptr ? code : "FORENSIC-INVALID-FREE",
                        nullptr, nullptr, 0);
}

inline void RecordUninitializedRead(const void* pointer, usize offset,
                                    usize size, const char* file, int line,
                                    const char* code = nullptr) noexcept {
    detail::AppendEvent(BugClass::UninitializedRead,
                        reinterpret_cast<uptr>(pointer), size,
                        static_cast<isize>(offset), file, line,
                        code != nullptr ? code : "FORENSIC-UNINIT-READ",
                        nullptr, nullptr, 0);
}

inline void RecordOverflow(const char* expression, const char* file,
                           int line, const char* code = nullptr) noexcept {
    detail::AppendEvent(BugClass::Overflow, 0, 0, 0, file, line,
                        code != nullptr ? code : "FORENSIC-OVERFLOW",
                        expression, nullptr, 0);
}

inline void RecordLeak(void* pointer, usize size, const char* file,
                       int line, const char* code = nullptr) noexcept {
    detail::AppendEvent(BugClass::Leak, reinterpret_cast<uptr>(pointer), size,
                        0, file, line,
                        code != nullptr ? code : "FORENSIC-LEAK", nullptr,
                        nullptr, 0);
}

inline void RecordCorruption(const void* pointer, usize offset,
                             const char* what, const char* file, int line,
                             const char* code = nullptr) noexcept {
    detail::AppendEvent(BugClass::Corruption, reinterpret_cast<uptr>(pointer),
                        0, static_cast<isize>(offset), file, line,
                        code != nullptr ? code : "FORENSIC-CORRUPTION", what,
                        nullptr, 0);
}

inline void RecordNullAccess(const void* pointer, const char* file,
                             int line, const char* code = nullptr) noexcept {
    detail::AppendEvent(BugClass::NullAccess,
                        reinterpret_cast<uptr>(pointer), 0, 0, file, line,
                        code != nullptr ? code : "FORENSIC-NULL", nullptr,
                        nullptr, 0);
}

inline void RecordAliasing(const void* left, const void* right,
                           const char* file, int line,
                           const char* code = nullptr) noexcept {
    const uptr leftAddress = reinterpret_cast<uptr>(left);
    const uptr rightAddress = reinterpret_cast<uptr>(right);
    const isize offset = static_cast<isize>(leftAddress - rightAddress);
    detail::AppendEvent(BugClass::Aliasing, leftAddress, 0, offset, file,
                        line, code != nullptr ? code : "FORENSIC-ALIAS",
                        nullptr, nullptr, 0);
}

inline void RecordRace(const void* object, const char* operation,
                       const char* file, int line) noexcept {
    detail::AppendEvent(BugClass::DataRace,
                        reinterpret_cast<uptr>(object), 0, 0, file, line,
                        "FORENSIC-RACE", operation, nullptr, 0);
}

inline void RecordContractFailure(const char* file, int line,
                                  const char* code, int contractKind,
                                  bool heavy) noexcept {
    if (IsAutoRecordSuppressed() || !Enabled()) {
        return;
    }
    const BugClass kind =
        detail::ClassifyContractFailure(code, contractKind, heavy);
    if (kind == BugClass::None || kind >= BugClass::Count) {
        return;
    }
    detail::AppendEvent(kind, 0, 0, 0, file, line, code, nullptr, nullptr, 0);
}

inline void FinalizeLeaks() noexcept {
    if (!Enabled()) {
        return;
    }
    detail::ShadowState& shadow = detail::gShadow;
    usize slot = 0;
    for (;;) {
        uptr address = 0;
        usize size = 0;
        const char* file = nullptr;
        int line = 0;
        bool found = false;
        detail::LockField(shadow.Lock);
        for (; slot < kShadowCapacity; ++slot) {
            detail::ShadowEntry& entry = shadow.Entries[slot];
            if (entry.State == 1 && entry.Reserved[0] == 0) {
                entry.Reserved[0] = 1;
                address = entry.Address;
                size = entry.Size;
                file = entry.AllocFile;
                line = entry.AllocLine;
                found = true;
                ++slot;
                break;
            }
        }
        detail::UnlockField(shadow.Lock);
        if (!found) {
            break;
        }
        if (address != 0) {
            detail::RecordLeakEvent(address, size, file, line);
        }
    }
}

inline void RecordCorruptionFailure(const char* file, int line,
                                    const char* code,
                                    const void* pointer,
                                    const char* what) noexcept {
    if (!Enabled()) {
        return;
    }
    detail::AppendEvent(BugClass::Corruption, reinterpret_cast<uptr>(pointer),
                        0, 0, file, line,
                        code != nullptr ? code : "FORENSIC-CORRUPTION", what,
                        nullptr, 0);
}

#else // NDEBUG

inline bool Enabled() noexcept { return false; }
inline void SetEnabled(bool) noexcept {}
inline bool AuditMode() noexcept { return false; }
inline void SetAuditMode(bool) noexcept {}
inline void BeginAudit() noexcept {}
inline void EndAudit() noexcept {}

class AuditScope {
public:
    AuditScope() noexcept = default;
    ~AuditScope() noexcept = default;
    AuditScope(const AuditScope&) = delete;
    AuditScope& operator=(const AuditScope&) = delete;
};

inline bool IsAutoRecordSuppressed() noexcept { return false; }

class AutoRecordSuppression {
public:
    AutoRecordSuppression() noexcept = default;
    ~AutoRecordSuppression() noexcept = default;
    AutoRecordSuppression(const AutoRecordSuppression&) = delete;
    AutoRecordSuppression& operator=(const AutoRecordSuppression&) = delete;
};

inline void Reset() noexcept {}
inline void ResetShadow() noexcept {}
inline void ShadowRecordAlloc(void*, usize, const char*, int) noexcept {}
inline ShadowFreeState ShadowCheckFree(const void*, const char*,
                                       int) noexcept {
    return ShadowFreeState::Unknown;
}
inline void ShadowMarkFreed(void*, const char*, int) noexcept {}
inline usize ShadowPoisonAndMarkFreed(void*, const char*, int) noexcept {
    return 0;
}
inline ShadowStats GetShadowStats() noexcept { return ShadowStats{}; }
inline bool CheckRead(const void*, usize, usize, const char* = nullptr,
                      int = 0, const char* = nullptr) noexcept {
    return true;
}
inline bool CheckWrite(const void*, usize, usize, const char* = nullptr,
                       int = 0, const char* = nullptr) noexcept {
    return true;
}
inline void RecordBoundsRead(const void*, usize, usize, const char*, int,
                             const char* = nullptr) noexcept {}
inline void RecordBoundsWrite(const void*, usize, usize, const char*, int,
                              const char* = nullptr) noexcept {}
inline void RecordUseAfterFree(const void*, usize, usize, const char*, int,
                               const char* = nullptr, const char* = nullptr,
                               int = 0) noexcept {}
inline void RecordDoubleFree(void*, const char*, int, usize = 0,
                             const char* = nullptr) noexcept {}
inline void RecordInvalidFree(void*, const char*, int,
                              const char* = nullptr) noexcept {}
inline void RecordUninitializedRead(const void*, usize, usize, const char*,
                                    int, const char* = nullptr) noexcept {}
inline void RecordOverflow(const char*, const char*, int,
                           const char* = nullptr) noexcept {}
inline void RecordLeak(void*, usize, const char*, int,
                       const char* = nullptr) noexcept {}
inline void RecordCorruption(const void*, usize, const char*, const char*,
                             int, const char* = nullptr) noexcept {}
inline void RecordNullAccess(const void*, const char*, int,
                             const char* = nullptr) noexcept {}
inline void RecordAliasing(const void*, const void*, const char*, int,
                           const char* = nullptr) noexcept {}
inline void RecordRace(const void*, const char*, const char*, int) noexcept {}
inline void RecordContractFailure(const char*, int, const char*, int,
                                  bool) noexcept {}
inline void FinalizeLeaks() noexcept {}
inline void RecordCorruptionFailure(const char*, int, const char*,
                                    const void*, const char*) noexcept {}

#endif // NDEBUG

struct ReportWriter {
    char* Data;
    usize Capacity;
    usize Length;
};

inline void WriterChar(ReportWriter& writer, char value) noexcept {
    if (writer.Length + 1 < writer.Capacity) {
        writer.Data[writer.Length] = value;
        ++writer.Length;
    }
}

inline void WriterText(ReportWriter& writer, const char* text) noexcept {
    if (text == nullptr) {
        return;
    }
    while (*text != '\0' && writer.Length + 1 < writer.Capacity) {
        writer.Data[writer.Length] = *text;
        ++writer.Length;
        ++text;
    }
}

inline void WriterUnsigned(ReportWriter& writer, u64 value) noexcept {
    char digits[24];
    int count = 0;
    do {
        digits[count] = static_cast<char>('0' + (value % 10ull));
        ++count;
        value /= 10ull;
    } while (value != 0ull && count < 24);
    while (count > 0) {
        --count;
        WriterChar(writer, digits[count]);
    }
}

inline void WriterInt(ReportWriter& writer, int value) noexcept {
    if (value < 0) {
        WriterChar(writer, '-');
        const long long widened = static_cast<long long>(value);
        WriterUnsigned(writer, static_cast<u64>(-widened));
    } else {
        WriterUnsigned(writer, static_cast<u64>(value));
    }
}

inline usize FormatReport(const Report& report, char* out,
                          usize capacity) noexcept {
    ReportWriter writer{out, capacity, 0};
    WriterText(writer, "[FTL-FORENSIC] events=");
    WriterUnsigned(writer, static_cast<u64>(report.TotalEvents));
    WriterText(writer, " findings=");
    WriterUnsigned(writer, static_cast<u64>(report.Count));
    WriterText(writer, " root=");
    WriterText(writer, BugClassName(report.RootCause));
    WriterText(writer, " root_code=");
    WriterText(writer, report.RootCode != nullptr ? report.RootCode : "NONE");
    WriterText(writer, " action=");
    WriterText(writer, containment::ActionName(report.RootAction));
    WriterText(writer, "\n");
    for (usize i = 0; i < report.Count && i < kMaxFindings; ++i) {
        const Finding& finding = report.Findings[i];
        WriterText(writer, "[FTL-FORENSIC][");
        WriterText(writer, finding.RuleId != nullptr ? finding.RuleId
                                                      : "FORENSIC-HEUR-UNKNOWN");
        WriterText(writer, "] #");
        WriterUnsigned(writer, static_cast<u64>(i + 1));
        WriterText(writer, " kind=");
        WriterText(writer, BugClassName(finding.Kind));
        WriterText(writer, " severity=");
        WriterText(writer, SeverityName(finding.Severity));
        WriterText(writer, " confidence=");
        WriterUnsigned(writer, static_cast<u64>(finding.Confidence));
        WriterText(writer, " count=");
        WriterUnsigned(writer, static_cast<u64>(finding.Count));
        WriterText(writer, " action=");
        WriterText(writer, containment::ActionName(finding.Action));
        WriterText(writer, " at ");
        WriterText(writer, finding.File != nullptr ? finding.File : "<unknown>");
        WriterChar(writer, ':');
        WriterInt(writer, finding.Line);
        WriterText(writer, " code=");
        WriterText(writer, finding.Code != nullptr ? finding.Code : "NONE");
        WriterText(writer, "\n");
        WriterText(writer, "  EN: ");
        WriterText(writer, finding.ExplanationEn);
        WriterText(writer, " | RU: ");
        WriterText(writer, finding.ExplanationRu);
        WriterText(writer, "\n");
        WriterText(writer, "  FIX: EN: ");
        WriterText(writer, finding.FixEn);
        WriterText(writer, " | RU: ");
        WriterText(writer, finding.FixRu);
        WriterText(writer, "\n");
        WriterText(writer, "  evidence: rule=");
        WriterText(writer, finding.RuleId != nullptr ? finding.RuleId
                                                      : "FORENSIC-HEUR-UNKNOWN");
        WriterText(writer, " seq=");
        WriterUnsigned(writer, finding.FirstSeq);
        WriterText(writer, "..");
        WriterUnsigned(writer, finding.LastSeq);
        WriterText(writer, " source=");
        WriterText(writer, finding.File != nullptr ? finding.File : "<unknown>");
        WriterChar(writer, ':');
        WriterInt(writer, finding.Line);
        WriterText(writer, "\n");
        if (finding.Kind == BugClass::UseAfterFree &&
            finding.CauseFile != nullptr) {
            WriterText(writer, "  chain: Free@");
            WriterText(writer, finding.CauseFile);
            WriterChar(writer, ':');
            WriterInt(writer, finding.CauseLine);
            WriterText(writer, " -> UseAfterFree [");
            WriterText(writer, finding.ChainRuleId != nullptr
                                   ? finding.ChainRuleId
                                   : "FORENSIC-HEUR-CHAIN-FREE-UAF");
            WriterText(writer, "]\n");
        } else if (finding.HasChain) {
            WriterText(writer, "  chain: ");
            WriterText(writer, BugClassName(finding.ChainFrom));
            WriterText(writer, " -> ");
            WriterText(writer, BugClassName(finding.Kind));
            WriterText(writer, " [");
            WriterText(writer, finding.ChainRuleId != nullptr
                                   ? finding.ChainRuleId
                                   : "FORENSIC-HEUR-CHAIN");
            WriterText(writer, "]\n");
        }
    }
    if (out != nullptr && capacity > 0) {
        out[writer.Length] = '\0';
    }
    return writer.Length;
}

inline bool FindingRankBefore(const Finding& left,
                              const Finding& right) noexcept {
    if (left.Severity != right.Severity) {
        return static_cast<u32>(left.Severity) >
               static_cast<u32>(right.Severity);
    }
    if (left.Confidence != right.Confidence) {
        return left.Confidence > right.Confidence;
    }
    if (left.Count != right.Count) {
        return left.Count > right.Count;
    }
    if (left.Kind != right.Kind) {
        return static_cast<u32>(left.Kind) < static_cast<u32>(right.Kind);
    }
    return left.FirstSeq < right.FirstSeq;
}

inline Report Analyze() noexcept {
    Report report{};
    report.RootCause = BugClass::None;
    report.RootCode = "NONE";
    report.RootAction = containment::Action::Ignore;
#ifndef NDEBUG
    detail::EventState& state = detail::gEvents;
    detail::LockField(state.Lock);
    report.TotalEvents = static_cast<usize>(state.EventsTotal);
    const usize stored = state.EventCount;
    const usize start =
        stored < kEventCapacity
            ? 0
            : (state.EventHead & (kEventCapacity - 1));
    for (usize i = 0; i < stored; ++i) {
        const usize index = (start + i) & (kEventCapacity - 1);
        const Event& event = state.Events[index];
        if (event.Kind == BugClass::None || event.Kind >= BugClass::Count) {
            continue;
        }
        if (report.Count == 0) {
            report.FirstSeq = event.Seq;
        }
        report.LastSeq = event.Seq;
        Finding* existing = nullptr;
        for (usize j = 0; j < report.Count; ++j) {
            Finding& candidate = report.Findings[j];
            if (candidate.Kind == event.Kind &&
                candidate.Line == event.Line &&
                detail::StrEqual(candidate.Code, event.Code) &&
                detail::StrEqual(candidate.File, event.File)) {
                existing = &candidate;
                break;
            }
        }
        if (existing == nullptr) {
            if (report.Count >= kMaxFindings) {
                continue;
            }
            existing = &report.Findings[report.Count];
            ++report.Count;
            existing->Kind = event.Kind;
            existing->Count = 0;
            existing->FirstSeq = event.Seq;
            existing->Address = event.Address;
            existing->File = event.File;
            existing->Line = event.Line;
            existing->Code = event.Code;
            existing->ChainFrom = BugClass::None;
        }
        ++existing->Count;
        existing->LastSeq = event.Seq;
        if (existing->Address == 0 && event.Address != 0) {
            existing->Address = event.Address;
        }
        if (existing->CauseFile == nullptr && event.CauseFile != nullptr) {
            existing->CauseFile = event.CauseFile;
            existing->CauseLine = event.CauseLine;
        }
    }
    detail::UnlockField(state.Lock);

    for (usize i = 0; i < report.Count; ++i) {
        Finding& finding = report.Findings[i];
        finding.Severity = BugClassSeverity(finding.Kind);
        finding.RuleId = BugClassRuleId(finding.Kind);
        finding.ExplanationEn = BugClassExplanationEn(finding.Kind);
        finding.ExplanationRu = BugClassExplanationRu(finding.Kind);
        finding.FixEn = BugClassFixEn(finding.Kind);
        finding.FixRu = BugClassFixRu(finding.Kind);
        finding.Action = BugClassAction(finding.Kind);
        u32 confidence = static_cast<u32>(BugClassBaseConfidence(finding.Kind));
        if (finding.Count > 1) {
            const u32 bonus = finding.Count > 5 ? 4u : finding.Count - 1u;
            confidence += bonus;
        }
        if (confidence > 99u) {
            confidence = 99u;
        }
        finding.Confidence = static_cast<u8>(confidence);
        if (finding.Kind == BugClass::UseAfterFree &&
            finding.CauseFile != nullptr) {
            finding.HasChain = true;
            finding.ChainFrom = BugClass::None;
            finding.ChainRuleId = "FORENSIC-HEUR-CHAIN-FREE-UAF";
        }
    }

    // Deterministic causal chain heuristics.
    usize corruptionIndex = report.Count;
    usize boundsWriteIndex = report.Count;
    usize dataRaceIndex = report.Count;
    usize overflowIndex = report.Count;
    usize doubleFreeIndex = report.Count;
    usize useAfterFreeIndex = report.Count;
    for (usize i = 0; i < report.Count; ++i) {
        const Finding& finding = report.Findings[i];
        if (finding.Kind == BugClass::Corruption && corruptionIndex == report.Count) {
            corruptionIndex = i;
        } else if (finding.Kind == BugClass::BoundsWrite &&
                   boundsWriteIndex == report.Count) {
            boundsWriteIndex = i;
        } else if (finding.Kind == BugClass::DataRace &&
                   dataRaceIndex == report.Count) {
            dataRaceIndex = i;
        } else if (finding.Kind == BugClass::Overflow &&
                   overflowIndex == report.Count) {
            overflowIndex = i;
        } else if (finding.Kind == BugClass::DoubleFree &&
                   doubleFreeIndex == report.Count) {
            doubleFreeIndex = i;
        } else if (finding.Kind == BugClass::UseAfterFree &&
                   useAfterFreeIndex == report.Count) {
            useAfterFreeIndex = i;
        }
    }
    if (corruptionIndex < report.Count) {
        Finding& corruption = report.Findings[corruptionIndex];
        u32 confidence = static_cast<u32>(corruption.Confidence);
        if (boundsWriteIndex < report.Count) {
            corruption.HasChain = true;
            corruption.ChainFrom = BugClass::BoundsWrite;
            corruption.ChainRuleId = "FORENSIC-HEUR-CHAIN-OOB-CORRUPTION";
            confidence += 4u;
        } else if (dataRaceIndex < report.Count) {
            corruption.HasChain = true;
            corruption.ChainFrom = BugClass::DataRace;
            corruption.ChainRuleId = "FORENSIC-HEUR-CHAIN-RACE-CORRUPTION";
            confidence += 3u;
        } else if (overflowIndex < report.Count) {
            corruption.HasChain = true;
            corruption.ChainFrom = BugClass::Overflow;
            corruption.ChainRuleId = "FORENSIC-HEUR-CHAIN-OVERFLOW-CORRUPTION";
            confidence += 3u;
        }
        if (confidence > 99u) {
            confidence = 99u;
        }
        corruption.Confidence = static_cast<u8>(confidence);
    }
    if (doubleFreeIndex < report.Count && useAfterFreeIndex < report.Count &&
        !report.Findings[useAfterFreeIndex].HasChain) {
        Finding& uaf = report.Findings[useAfterFreeIndex];
        uaf.HasChain = true;
        uaf.ChainFrom = BugClass::DoubleFree;
        uaf.ChainRuleId = "FORENSIC-HEUR-CHAIN-DOUBLEFREE-UAF";
    }

    // Deterministic insertion sort by severity/confidence/count/kind/seq.
    for (usize i = 1; i < report.Count; ++i) {
        const Finding pivot = report.Findings[i];
        usize j = i;
        while (j > 0 && FindingRankBefore(pivot, report.Findings[j - 1])) {
            report.Findings[j] = report.Findings[j - 1];
            --j;
        }
        report.Findings[j] = pivot;
    }

    if (report.Count > 0) {
        usize rootIndex = 0;
        bool rootFound = false;
        for (usize i = 0; i < report.Count && !rootFound; ++i) {
            bool upstream = false;
            for (usize j = 0; j < report.Count; ++j) {
                const Finding& downstream = report.Findings[j];
                if (downstream.HasChain &&
                    downstream.ChainFrom == report.Findings[i].Kind &&
                    downstream.Kind != report.Findings[i].Kind) {
                    upstream = true;
                    break;
                }
            }
            if (upstream) {
                rootIndex = i;
                rootFound = true;
            }
        }
        report.RootIndex = rootIndex;
        report.RootCause = report.Findings[rootIndex].Kind;
        report.RootCode = report.Findings[rootIndex].Code != nullptr
                              ? report.Findings[rootIndex].Code
                              : "NONE";
        report.RootAction = report.Findings[rootIndex].Action;
    }
#endif
    return report;
}

inline BugClass RootCause(const Report& report) noexcept {
    return report.RootCause;
}

inline const char* RootCauseCode(const Report& report) noexcept {
    return report.RootCode != nullptr ? report.RootCode : "NONE";
}

inline void EmitReport(const Report& report) noexcept {
    char buffer[kReportCapacity];
    const usize length = FormatReport(report, buffer, kReportCapacity);
    void* sinkUser = nullptr;
    contract::ContractSink sink = contract::GetContractSink(&sinkUser);
    if (sink != nullptr) {
        sink(buffer, length, sinkUser);
        return;
    }
    if (length != 0u) {
        (void)fmt::WriteStderr(buffer, length);
        if (buffer[length - 1u] != '\n') {
            (void)fmt::WriteStderr("\n", 1u);
        }
    }
}

inline void EmitReport() noexcept {
    const Report report = Analyze();
    EmitReport(report);
}

} // namespace ftl::sf::forensics
