#pragma once

// FTL SF soft-containment policy engine for failure paths.
// Движок мягкой обработки ошибок SF для холодного пути отказа.
//
// Fast-path success never touches this engine. Failure paths decide a safe
// action, update bounded thread-safe statistics and rate-limit repeated logs
// without allocating or using CRT/STL calls.
// Успешный быстрый путь движок не трогает. На ошибке выбирается безопасное
// действие, обновляется потокобезопасная статистика и ограничивается частота
// повторных логов без выделений и вызовов CRT/STL.

#include "config.hpp"
#include "types.hpp"

namespace ftl::sf::containment {

enum class Action : u8 {
    Ignore = 0,
    ReturnFalse = 1,
    UseSink = 2,
    Clamp = 3,
    Rebuild = 4,
    Quarantine = 5,
    ClearCorrupted = 6,
    Fallback = 7,
    Count = 8
};

inline constexpr usize kActionCount = static_cast<usize>(Action::Count);

enum class BugKind : u8 {
    Bounds = 0,
    Allocation = 1,
    Overflow = 2,
    Null = 3,
    Alignment = 4,
    Aliasing = 5,
    Numeric = 6,
    Lifetime = 7,
    Threading = 8,
    Corruption = 9,
    Custom = 10,
    Count = 11
};

inline constexpr usize kBugKindCount = static_cast<usize>(BugKind::Count);

struct Stats {
    u64 Total;
    u64 Logged;
    u64 Suppressed;
    u64 Contained;
    u64 Recovered;
    u64 ByAction[kActionCount];
    u64 ByKind[kBugKindCount];
};

struct Decision {
    Action action;
    bool log;
    bool contained;
};

inline constexpr const char* ActionName(Action action) noexcept {
    switch (action) {
        case Action::Ignore: return "Ignore";
        case Action::ReturnFalse: return "ReturnFalse";
        case Action::UseSink: return "UseSink";
        case Action::Clamp: return "Clamp";
        case Action::Rebuild: return "Rebuild";
        case Action::Quarantine: return "Quarantine";
        case Action::ClearCorrupted: return "ClearCorrupted";
        case Action::Fallback: return "Fallback";
        case Action::Count: return "Count";
    }
    return "Unknown";
}

inline constexpr const char* ActionNameRu(Action action) noexcept {
    switch (action) {
        case Action::Ignore: return "Игнорировать";
        case Action::ReturnFalse: return "Вернуть false";
        case Action::UseSink: return "Приёмник";
        case Action::Clamp: return "Ограничить";
        case Action::Rebuild: return "Пересобрать";
        case Action::Quarantine: return "Карантин";
        case Action::ClearCorrupted: return "Очистить повреждённое";
        case Action::Fallback: return "Запасной путь";
        case Action::Count: return "Счётчик";
    }
    return "Неизвестно";
}

inline constexpr const char* BugKindName(BugKind kind) noexcept {
    switch (kind) {
        case BugKind::Bounds: return "Bounds";
        case BugKind::Allocation: return "Allocation";
        case BugKind::Overflow: return "Overflow";
        case BugKind::Null: return "Null";
        case BugKind::Alignment: return "Alignment";
        case BugKind::Aliasing: return "Aliasing";
        case BugKind::Numeric: return "Numeric";
        case BugKind::Lifetime: return "Lifetime";
        case BugKind::Threading: return "Threading";
        case BugKind::Corruption: return "Corruption";
        case BugKind::Custom: return "Custom";
        case BugKind::Count: return "Count";
    }
    return "Unknown";
}

namespace detail {

inline constexpr usize kLogBurst = 1024;
inline constexpr u32 kLogEvery = 256;
inline constexpr usize kRateBuckets = 128;

struct RateBucket {
    u64 Key;
    u32 Hits;
};

struct State {
    u32 Lock;
    Stats Counters;
    RateBucket Rate[kRateBuckets];
};

// Zero/constant initialized inline storage; no dynamic constructors.
inline State gState{};

inline void LockState() noexcept {
    while (__atomic_exchange_n(&gState.Lock, 1u, __ATOMIC_ACQUIRE) != 0u) {
        while (__atomic_load_n(&gState.Lock, __ATOMIC_RELAXED) != 0u) {
        }
    }
}

inline void UnlockState() noexcept {
    __atomic_store_n(&gState.Lock, 0u, __ATOMIC_RELEASE);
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

inline u64 HashRateKey(BugKind kind, const char* file, int line,
                       const char* code) noexcept {
    u64 hash = 14695981039346656037ull;
    hash ^= static_cast<u64>(static_cast<u32>(kind));
    hash *= 1099511628211ull;
    hash ^= static_cast<u64>(reinterpret_cast<uptr>(file));
    hash *= 1099511628211ull;
    hash ^= static_cast<u64>(static_cast<u32>(line));
    hash *= 1099511628211ull;
    if (code != nullptr) {
        for (const char* p = code; *p != '\0'; ++p) {
            hash ^= static_cast<u64>(static_cast<u8>(*p));
            hash *= 1099511628211ull;
        }
    }
    return hash;
}

inline Action ChooseAction(BugKind kind, bool heavy, const char* code) noexcept {
    switch (kind) {
        case BugKind::Bounds:
            return Action::UseSink;
        case BugKind::Allocation:
            return Action::ReturnFalse;
        case BugKind::Overflow:
            return Action::ReturnFalse;
        case BugKind::Null:
            return Action::Fallback;
        case BugKind::Alignment:
            return Action::Fallback;
        case BugKind::Aliasing:
            return Action::Rebuild;
        case BugKind::Numeric:
            return Action::Clamp;
        case BugKind::Lifetime:
            if (CodeContains(code, "DOUBLE") ||
                CodeContains(code, "UNKNOWN") ||
                CodeContains(code, "INVALID")) {
                return Action::Ignore;
            }
            if (heavy || CodeContains(code, "CANARY") ||
                CodeContains(code, "CORRUPT") ||
                CodeContains(code, "META")) {
                return Action::Quarantine;
            }
            return Action::Ignore;
        case BugKind::Threading:
            return Action::Quarantine;
        case BugKind::Corruption:
            return Action::ClearCorrupted;
        case BugKind::Custom:
            if (CodeContains(code, "DOUBLE") ||
                CodeContains(code, "UNKNOWN") ||
                CodeContains(code, "INVALID")) {
                return Action::Ignore;
            }
            if (CodeContains(code, "OVERFLOW")) {
                return Action::ReturnFalse;
            }
            if (CodeContains(code, "BOUNDS")) {
                return Action::UseSink;
            }
            if (CodeContains(code, "ALIAS") ||
                CodeContains(code, "OVERLAP")) {
                return Action::Rebuild;
            }
            if (CodeContains(code, "CANARY") ||
                CodeContains(code, "CORRUPT") ||
                CodeContains(code, "HARD")) {
                return Action::Quarantine;
            }
            if (CodeContains(code, "ALLOC")) {
                return Action::ReturnFalse;
            }
            return Action::Fallback;
        case BugKind::Count:
            return Action::Fallback;
    }
    return Action::Fallback;
}

} // namespace detail

// Policy decision for a bug kind without touching statistics.
// Решение политики для вида ошибки без изменения статистики.
inline Action RecommendedAction(BugKind kind, bool heavy = false,
                               const char* code = nullptr) noexcept {
    if (kind >= BugKind::Count) {
        return containment::Action::Fallback;
    }
    return detail::ChooseAction(kind, heavy, code);
}

// Failure hook: updates statistics and rate limits repeated logs.
// Хук отказа: обновляет статистику и ограничивает частоту повторных логов.
inline Decision OnFailure(BugKind kind, bool heavy, const char* file,
                          int line, const char* code) noexcept {
    if (kind >= BugKind::Count) {
        kind = BugKind::Custom;
    }
    const Action action = detail::ChooseAction(kind, heavy, code);
    const u64 key = detail::HashRateKey(kind, file, line, code);
    const usize bucketIndex =
        static_cast<usize>(key) & (detail::kRateBuckets - 1);

    detail::LockState();
    Stats& counters = detail::gState.Counters;
    ++counters.Total;
    ++counters.ByKind[static_cast<usize>(kind)];
    ++counters.ByAction[static_cast<usize>(action)];
    ++counters.Contained;
    if (action != Action::Ignore && action != Action::Quarantine) {
        ++counters.Recovered;
    }
    detail::RateBucket& bucket = detail::gState.Rate[bucketIndex];
    if (bucket.Key == key && bucket.Hits != 0u) {
        if (bucket.Hits != static_cast<u32>(-1)) {
            ++bucket.Hits;
        }
    } else {
        bucket.Key = key;
        bucket.Hits = 1u;
    }
    const u32 hits = bucket.Hits;
    const bool allowLog =
        hits <= static_cast<u32>(detail::kLogBurst) ||
        hits == static_cast<u32>(-1) ||
        (hits % detail::kLogEvery) == 0u;
    if (allowLog) {
        ++counters.Logged;
    } else {
        ++counters.Suppressed;
    }
    detail::UnlockState();
    return Decision{action, allowLog, true};
}

inline Stats GetStats() noexcept {
    detail::LockState();
    const Stats snapshot = detail::gState.Counters;
    detail::UnlockState();
    return snapshot;
}

inline void ResetStats() noexcept {
    detail::LockState();
    detail::gState.Counters = Stats{};
    for (usize i = 0; i < detail::kRateBuckets; ++i) {
        detail::gState.Rate[i].Key = 0;
        detail::gState.Rate[i].Hits = 0;
    }
    detail::UnlockState();
}

} // namespace ftl::sf::containment
