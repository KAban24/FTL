#pragma once

// FTL Safety Contract Engine (namespace ftl::sf::contract).
// Движок контрактов безопасности FTL (пространство имён ftl::sf::contract).
//
// Automatic four-tier policy / Автоматическая четырёхуровневая политика:
//   Build configuration comes ONLY from standard NDEBUG (no SF_* knobs).
//   Debug (!defined(NDEBUG)) selects tier Hard (3): all SF checks active,
//     failure = bilingual EN/RU diagnostic + ftl::Trap() fail-fast.
//   Release (defined(NDEBUG)) selects tier Medium (2): Light+Medium checks
//     active, failure = bilingual EN/RU log + soft containment (no crash:
//     check macros return false, FTL_CHECKED_INDEX returns sentinel,
//     operator[] integration returns thread_local OutOfBoundsSink<T>(),
//     double-free logged+ignored, numeric violations clamp/false/ignore).
//   Конфигурация берётся только из NDEBUG: Debug (!NDEBUG) — уровень Hard (3),
//   все проверки и fail-fast (двуязычный отчёт + ftl::Trap()); Release (NDEBUG)
//   — уровень Medium (2), проверки Light+Medium и мягкая обработка без падения
//   (false/сентинел/thread_local sink/игнор double-free). Логи контрактов в
//   Release активны и не вырезаются.
//
//   Tiers selectable via named SF_SAFETY_LEVEL_LIGHT/MEDIUM/HARD and available
//   in Policy<Level> for explicit compile-time reasoning:
//   Light (1, basic: bounds/null/overflow/failed allocation), Medium (2, adds
//   double-free, alignment, poisoning, invariants, numeric guards NaN/Inf/
//   domain/range/overlap), Hard (3, adds heavy variants, threading/ownership/
//   canaries, liveness). ftl:: core without ftl::sf simply uses no SF.
//   Уровни выбираются именованными SF_SAFETY_LEVEL_LIGHT/MEDIUM/HARD и доступны
//   в Policy<Level> для static_assert: Light (1), Medium (2), Hard (3); ядро
//   ftl:: без ftl::sf просто не использует SF.
//
// Diagnostic message format / Формат диагностики:
//   file:line:column: error: [FTL-CONT-XX] EN: ... | RU: ... | expr: ... |
//   FIX: EN: ... | RU: ...
//   A code starting with "FTL-" is used as-is; otherwise "FTL-" is prepended
//   ("CONT-07" -> "[FTL-CONT-07]"). Empty/null code -> "[FTL-CONT-00]".
//   Код с префиксом "FTL-" не дублируется; пустой код -> "[FTL-CONT-00]".
//   Source location uses __builtin_FILE/__builtin_LINE/__builtin_COLUMN (no
//   <source_location>); GCC lacks __builtin_COLUMN, so column is 0 there.
//   Позиция — из __builtin_FILE/__builtin_LINE/__builtin_COLUMN; в GCC колонка 0.
//
// Hooks / Хуки:
//   SetContractSink/SetContractHandler install a logging function pointer plus
//   opaque user pointer (default: raw stderr write, Linux x86_64 SYS_write with
//   POSIX fallback). SetContractRateHook installs an optional filter returning
//   false to suppress a diagnostic (rate limiting for module integration).
//   Hooks are read on the cold failure path only (tiny atomic spin lock, no
//   allocation); successful checks never touch them.
//   SetContractSink/SetContractHandler задают приёмник логов; по умолчанию —
//   сырой stderr. SetContractRateHook — необязательный фильтр частоты логов
//   (false = подавить). Хуки читаются только на холодном пути ошибки; успешные
//   проверки их не трогают.
//
// Integration notes / Интеграция:
//   * Push/Reserve/Insert returning bool:
//       if (!FTL_REQUIRE_...(...)) return false;   // soft logs+false, or traps
//     or FTL_CONTRACT_OR_RETURN(cond, ...); (returns false from enclosing bool
//     function).
//   * operator[] bounds: if index is invalid, log with FTL_REQUIRE_BOUNDS and
//     return detail::OutOfBoundsSink<T>() (T&) / OutOfBoundsConstSink<T>()
//     (const T&); thread_local per thread, never a shared static dummy. For
//     non-default-constructible T (HasOutOfBoundsSinkV<T> == false) no sink is
//     possible: document/guard with FTL_CONTRACT_OR_TRAP or trap fallback.
//   * double-free: keep a freed flag; before freeing check
//       if (!FTL_REQUIRE_NOT_FREED(freed)) return;  // log + ignore (soft)
//     In fail-fast/debug the second free logs and traps.
//   * allocation failure: check the returned pointer with
//       FTL_REQUIRE_ALLOCATION(ptr)  (Light+).
//   * Hard threading/canary/liveness tokens: FTL_REQUIRE_THREAD_OWNER,
//     FTL_REQUIRE_CANARY, FTL_REQUIRE_LIVE; heavy variants FTL_HEAVY_REQUIRE_*.
//   * FTL_SOFT_FAIL always logs and returns false (explicit soft path even in
//     fail-fast); FTL_CONTRACT_FAIL is policy-aware (soft false / fail-fast
//     trap). FTL_CONTRACT_OR_TRAP always logs + traps when a tier check is
//     active (for APIs that cannot safely continue).
//   * push/reserve/insert: возвращайте false при soft-нарушении; operator[]
//     возвращайте thread_local OutOfBoundsSink<T>(); double-free логируйте и
//     игнорируйте через FTL_REQUIRE_NOT_FREED; для T без конструктора по
//     умолчанию (HasOutOfBoundsSinkV<T> == false) используйте trap fallback.

#include "config.hpp"

// Tier activation flags usable in #if and if constexpr.
// Флаги активных уровней: пригодны в #if и if constexpr.
#define FTL_CONTRACT_ENABLED 1
#define FTL_BASIC_CONTRACT_ENABLED 1
#define FTL_MEDIUM_CONTRACT_ENABLED (FTL_SF_TIER >= FTL_SF_TIER_MEDIUM)
#define FTL_HEAVY_CONTRACT_ENABLED (FTL_SF_TIER >= FTL_SF_TIER_HARD)
#define FTL_CONTRACT_FAIL_FAST_ENABLED (FTL_BUILD_FAIL_FAST != 0)

// Source-location builtins / Встроенные функции позиции в исходнике.
#if defined(__clang__) || defined(__GNUC__)
#  define FTL_CONTRACT_FILE __builtin_FILE()
#  define FTL_CONTRACT_LINE __builtin_LINE()
#else
#  define FTL_CONTRACT_FILE __FILE__
#  define FTL_CONTRACT_LINE __LINE__
#endif

#if defined(__has_builtin)
#  if __has_builtin(__builtin_COLUMN)
#    define FTL_CONTRACT_COLUMN __builtin_COLUMN()
#  else
#    define FTL_CONTRACT_COLUMN 0
#  endif
#else
#  define FTL_CONTRACT_COLUMN 0
#endif

namespace ftl {

// Deterministic stop without CRT exceptions/virtual calls. __builtin_trap on
// GCC/Clang (SIGILL on x86), __debugbreak on MSVC, infinite loop fallback.
// Детерминированная остановка без CRT/исключений: __builtin_trap в
// GCC/Clang (SIGILL на x86), __debugbreak в MSVC, бесконечный цикл иначе.
[[noreturn]] inline void Trap() noexcept {
#if defined(__GNUC__) || defined(__clang__)
    __builtin_trap();
#elif defined(_MSC_VER)
    __debugbreak();
    __assume(0);
#else
    for (;;) {
    }
#endif
}

} // namespace ftl

namespace ftl::sf::contract {

using usize = __SIZE_TYPE__;
using uptr = __UINTPTR_TYPE__;

// Contract categories used for diagnostics and policy reports.
// Категории контрактов для диагностики и отчётов.
enum class ContractKind : int {
    Precondition = 0,
    Postcondition = 1,
    Invariant = 2,
    Bounds = 3,
    Overflow = 4,
    Null = 5,
    Alignment = 6,
    Aliasing = 7,
    Numeric = 8,
    Lifetime = 9,
    Threading = 10,
    Custom = 11
};

using Kind = ContractKind;

// English/Russian names for logs and diagnostics.
// Английские/русские имена категорий для логов и диагностики.
inline constexpr const char* KindName(ContractKind kind) noexcept {
    switch (kind) {
        case ContractKind::Precondition: return "Precondition";
        case ContractKind::Postcondition: return "Postcondition";
        case ContractKind::Invariant: return "Invariant";
        case ContractKind::Bounds: return "Bounds";
        case ContractKind::Overflow: return "Overflow";
        case ContractKind::Null: return "Null";
        case ContractKind::Alignment: return "Alignment";
        case ContractKind::Aliasing: return "Aliasing";
        case ContractKind::Numeric: return "Numeric";
        case ContractKind::Lifetime: return "Lifetime";
        case ContractKind::Threading: return "Threading";
        case ContractKind::Custom: return "Custom";
    }
    return "Unknown";
}

inline constexpr const char* KindNameRu(ContractKind kind) noexcept {
    switch (kind) {
        case ContractKind::Precondition: return "Предусловие";
        case ContractKind::Postcondition: return "Постусловие";
        case ContractKind::Invariant: return "Инвариант";
        case ContractKind::Bounds: return "Границы";
        case ContractKind::Overflow: return "Переполнение";
        case ContractKind::Null: return "Null";
        case ContractKind::Alignment: return "Выравнивание";
        case ContractKind::Aliasing: return "Алиасинг";
        case ContractKind::Numeric: return "Числовая проверка";
        case ContractKind::Lifetime: return "Время жизни";
        case ContractKind::Threading: return "Потоки";
        case ContractKind::Custom: return "Пользовательский контракт";
    }
    return "Неизвестно";
}

// Source location as plain data (no <source_location>).
// Позиция в исходнике обычными данными (без <source_location>).
struct SourceLocation {
    const char* file;
    int line;
    int column;
};

inline constexpr SourceLocation MakeLocation(const char* file, int line,
                                             int column) noexcept {
    return SourceLocation{file, line, column};
}
#define FTL_CURRENT_LOCATION \
    (::ftl::sf::contract::MakeLocation(FTL_CONTRACT_FILE, FTL_CONTRACT_LINE, \
                                       FTL_CONTRACT_COLUMN))

// Complete description of a contract violation. String fields are static
// literals supplied by the call site; nullptr is treated as empty.
// Полное описание нарушения контракта; nullptr считается пустой строкой.
struct Failure {
    const char* file;
    int line;
    int column;
    ContractKind kind;
    const char* code;
    const char* expression;
    const char* en;
    const char* ru;
    const char* fixEn;
    const char* fixRu;
    bool heavy;
};

inline constexpr Failure MakeFailure(const char* file, int line, int column,
                                     ContractKind kind, const char* code,
                                     const char* expression, const char* en,
                                     const char* ru, const char* fixEn,
                                     const char* fixRu,
                                     bool heavy = false) noexcept {
    return Failure{file, line, column, kind, code, expression,
                   en,   ru,   fixEn, fixRu, heavy};
}

// Maximum size of one formatted failure message on the stack.
// Максимальный размер одного отформатированного сообщения на стеке.
inline constexpr usize kContractMessageCapacity = 4096;

// Log sink: receives the NUL-terminated formatted message and its length
// (excluding NUL). Called only on a failure path; must be noexcept.
// Приёмник логов: получает NUL-терминированное сообщение и длину без NUL.
// Вызывается только на пути ошибки; должен быть noexcept.
using ContractSink = void (*)(const char* message, usize length,
                              void* user) noexcept;
using ContractHandler = ContractSink;

// Optional rate hook: return false to suppress this diagnostic (for example
// rate limiting repeated failures). Called only on the failure path.
// Необязательный фильтр частоты: false подавляет данный лог.
using ContractRateHook = bool (*)(void* user) noexcept;

void SetContractSink(ContractSink sink, void* user) noexcept;
inline void SetContractHandler(ContractHandler handler, void* user) noexcept {
    SetContractSink(handler, user);
}
ContractSink GetContractSink(void** user = nullptr) noexcept;
void SetContractRateHook(ContractRateHook hook, void* user) noexcept;
ContractRateHook GetContractRateHook(void** user = nullptr) noexcept;
// Restore default stderr output and clear both hooks.
// Вернуть stderr по умолчанию и очистить оба хука.
void ResetContractHooks() noexcept;

// Format and log a bilingual diagnostic through the configured sink/rate hook.
// Does not trap or alter control flow; never allocates.
// Форматирует и логирует двуязычную диагностику через приёмник/фильтр. Не
// делает trap и не меняет поток управления; без выделений.
void LogFailure(const Failure& failure) noexcept;

// Policy-aware active failure handler:
//   kFailFast     -> log then ftl::Trap() (never returns);
//   soft contain  -> log then return (caller returns false/ignores/clamps).
// Политический обработчик: fail-fast -> лог + trap; soft -> лог и возврат.
void HandleFailure(const Failure& failure) noexcept;

// Always fatal: log diagnostic (if logging active) then ftl::Trap().
// Всегда фатально: лог (если логирование активно) и ftl::Trap().
[[noreturn]] void FatalFailure(const Failure& failure) noexcept;

// Always soft: log diagnostic and return false (never traps). Used by
// FTL_SOFT_FAIL for explicit containment paths.
// Всегда мягко: лог и возврат false (без trap). Для FTL_SOFT_FAIL.
bool SoftFailure(const Failure& failure) noexcept;

// Stop execution without returning / Остановка без возврата.
[[noreturn]] inline void Trap() noexcept { ::ftl::Trap(); }

// ---------------------------------------------------------------------------
// Runtime predicates / Предикаты проверок (allocation-free, constexpr where
// practical). Direct helpers are always available; the FTL_REQUIRE_* macros
// apply tier policy (Light/Medium/Hard) and failure mode (soft/fail-fast).
// Предикаты без выделений; прямые помощники всегда доступны, а макросы
// FTL_REQUIRE_* применяют политику уровня и режим ошибки.
// ---------------------------------------------------------------------------

namespace detail {

template <typename T>
struct RemoveCv {
    using Type = T;
};
template <typename T>
struct RemoveCv<const T> {
    using Type = T;
};
template <typename T>
struct RemoveCv<volatile T> {
    using Type = T;
};
template <typename T>
struct RemoveCv<const volatile T> {
    using Type = T;
};

template <typename A, typename B>
struct IsSame {
    static constexpr bool value = false;
};
template <typename A>
struct IsSame<A, A> {
    static constexpr bool value = true;
};

template <typename T>
struct IsSignedImpl {
    static constexpr bool value = false;
};
template <>
struct IsSignedImpl<signed char> {
    static constexpr bool value = true;
};
template <>
struct IsSignedImpl<short> {
    static constexpr bool value = true;
};
template <>
struct IsSignedImpl<int> {
    static constexpr bool value = true;
};
template <>
struct IsSignedImpl<long> {
    static constexpr bool value = true;
};
template <>
struct IsSignedImpl<long long> {
    static constexpr bool value = true;
};
template <>
struct IsSignedImpl<char> {
    static constexpr bool value =
        static_cast<char>(-1) < static_cast<char>(0);
};

template <typename T>
inline constexpr bool IsSignedType =
    IsSignedImpl<typename RemoveCv<T>::Type>::value;

template <typename T>
inline constexpr bool IsFloatType =
    IsSame<typename RemoveCv<T>::Type, float>::value ||
    IsSame<typename RemoveCv<T>::Type, double>::value;

template <typename...>
using VoidT = void;

// Default-constructibility detection for the thread_local OOB sink helper.
// Проверка конструктора по умолчанию для thread_local OOB-приёмника.
template <typename T, typename = void>
struct HasOutOfBoundsSink {
    static constexpr bool value = false;
};
template <typename T>
struct HasOutOfBoundsSink<T, VoidT<decltype(T{})>> {
    static constexpr bool value = true;
};
template <typename T>
inline constexpr bool HasOutOfBoundsSinkV = HasOutOfBoundsSink<T>::value;

template <typename T, bool = HasOutOfBoundsSinkV<T>>
struct OutOfBoundsSinkStorage;

template <typename T>
struct OutOfBoundsSinkStorage<T, true> {
    static T& Get() noexcept {
        static thread_local T value{};
        return value;
    }
};

template <typename T>
struct OutOfBoundsSinkStorage<T, false> {
    static T& Get() noexcept {
        // Non-default-constructible T: no thread_local sink can be built.
        // Trap fallback (documented); guard with HasOutOfBoundsSinkV<T> and
        // use FTL_CONTRACT_OR_TRAP / fail-fast handling instead.
        // T без конструктора по умолчанию: sink невозможен, trap fallback.
        ::ftl::Trap();
    }
};

} // namespace detail

// Thread-local out-of-bounds sink used by operator[] soft containment.
// Returns a per-thread T value (never a shared static dummy, so concurrent
// OOB writes do not race). For non-default-constructible T (check
// detail::HasOutOfBoundsSinkV<T>) it deterministically traps.
// Thread_local приёмник для operator[] при мягкой обработке: своё значение на
// поток (не общий static dummy, гонок нет). Для T без конструктора по
// умолчанию (см. HasOutOfBoundsSinkV<T>) детерминированно делает trap.
template <typename T>
inline T& OutOfBoundsSink() noexcept {
    return detail::OutOfBoundsSinkStorage<T>::Get();
}

template <typename T>
inline const T& OutOfBoundsConstSink() noexcept {
    return detail::OutOfBoundsSinkStorage<T>::Get();
}

// Bounds: true iff 0 <= index < count. Negative indices/counts fail; mixed
// signed/unsigned comparisons are handled without overflow or wrap.
// Границы: 0 <= index < count; отрицательные значения и смешанные типы
// обрабатываются без переполнения.
template <typename Index, typename Count>
inline constexpr bool BoundsOk(Index index, Count count) noexcept {
    if constexpr (detail::IsSignedType<Index>) {
        if (index < 0) {
            return false;
        }
    }
    if constexpr (detail::IsSignedType<Count>) {
        if (count <= 0) {
            return false;
        }
    }
    using Compare = decltype(static_cast<Index>(0) + static_cast<usize>(0));
    return static_cast<Compare>(index) < static_cast<Compare>(count);
}

// Inclusive range: true iff min <= value <= max (false if min > max).
// Включительный диапазон: min <= value <= max (false если min > max).
template <typename Value, typename Min, typename Max>
inline constexpr bool InRangeValue(Value value, Min minValue,
                                   Max maxValue) noexcept {
    return value >= minValue && value <= maxValue;
}

// Pointer alignment: address must be divisible by alignment and alignment
// must be a nonzero power of two. Null is aligned; pair with NONNULL.
// Выравнивание: адрес делится на ненулевую степень двойки; null выровнен.
template <typename Ptr, typename Align>
inline constexpr bool IsAligned(Ptr ptr, Align alignment) noexcept {
    if constexpr (detail::IsSignedType<Align>) {
        if (alignment <= 0) {
            return false;
        }
    }
    const usize a = static_cast<usize>(alignment);
    if (a == 0 || (a & (a - 1)) != 0) {
        return false;
    }
    const uptr address = reinterpret_cast<uptr>(static_cast<const void*>(ptr));
    return (address & static_cast<uptr>(a - 1)) == 0;
}

// Disjoint half-open byte ranges [a, a+aLength) and [b, b+bLength).
// Zero length never overlaps; negative lengths fail; address+length wrap is
// avoided by comparing address differences.
// Непересекающиеся полуоткрытые байтовые диапазоны; нулевая длина не
// перекрывается, отрицательная — нарушение; разность адресов без переноса.
template <typename APtr, typename ALen, typename BPtr, typename BLen>
inline constexpr bool NoOverlap(APtr a, ALen aLength, BPtr b,
                                BLen bLength) noexcept {
    if constexpr (detail::IsSignedType<ALen>) {
        if (aLength < 0) {
            return false;
        }
    }
    if constexpr (detail::IsSignedType<BLen>) {
        if (bLength < 0) {
            return false;
        }
    }
    const usize la = static_cast<usize>(aLength);
    const usize lb = static_cast<usize>(bLength);
    if (la == 0 || lb == 0) {
        return true;
    }
    const uptr pa = reinterpret_cast<uptr>(static_cast<const void*>(a));
    const uptr pb = reinterpret_cast<uptr>(static_cast<const void*>(b));
    if (pa <= pb) {
        return static_cast<usize>(pb - pa) >= la;
    }
    return static_cast<usize>(pa - pb) >= lb;
}

// Float/double finiteness: rejects NaN and +/-Inf via exponent bits.
// Конечность float/double: отвергает NaN и +/-Inf по битам экспоненты.
#if defined(__has_builtin)
#  if __has_builtin(__builtin_bit_cast)
#    define FTL_DETAIL_CONTRACT_BIT_CAST 1
#  endif
#endif
#ifndef FTL_DETAIL_CONTRACT_BIT_CAST
#  define FTL_DETAIL_CONTRACT_BIT_CAST 0
#endif

#if FTL_DETAIL_CONTRACT_BIT_CAST
template <typename T>
inline constexpr bool IsFinite(T value) noexcept {
    static_assert(detail::IsFloatType<T>,
                  "FTL-CONT-01: IsFinite expects float or double");
    if constexpr (sizeof(T) == 4) {
        static_assert(sizeof(float) == 4, "FTL-CONT-02: float is 4 bytes");
        const unsigned int bits =
            __builtin_bit_cast(unsigned int, static_cast<float>(value));
        return (bits & 0x7F800000u) != 0x7F800000u;
    } else {
        static_assert(sizeof(double) == 8, "FTL-CONT-03: double is 8 bytes");
        const unsigned long long bits =
            __builtin_bit_cast(unsigned long long, static_cast<double>(value));
        return (bits & 0x7FF0000000000000ull) != 0x7FF0000000000000ull;
    }
}
#else
template <typename T>
inline bool IsFinite(T value) noexcept {
    static_assert(detail::IsFloatType<T>,
                  "FTL-CONT-01: IsFinite expects float or double");
    if constexpr (sizeof(T) == 4) {
        unsigned int bits = 0;
        const float narrowed = static_cast<float>(value);
        __builtin_memcpy(&bits, &narrowed, sizeof(bits));
        return (bits & 0x7F800000u) != 0x7F800000u;
    } else {
        unsigned long long bits = 0;
        const double narrowed = static_cast<double>(value);
        __builtin_memcpy(&bits, &narrowed, sizeof(bits));
        return (bits & 0x7FF0000000000000ull) != 0x7FF0000000000000ull;
    }
}
#endif

// Nonzero divisor predicate for integral and floating-point values.
// Предикат ненулевого делителя для целых и чисел с плавающей точкой.
template <typename T>
inline constexpr bool IsNonZeroDivisor(T value) noexcept {
    return value != static_cast<T>(0);
}

// Checked integer arithmetic via compiler overflow builtins. CheckedAdd and
// CheckedMul return true and store result when no overflow; false otherwise.
// Проверяемая арифметика: true и результат без переполнения, иначе false.
template <typename A, typename B, typename Result>
inline constexpr bool CheckedAdd(A a, B b, Result& result) noexcept {
    return !__builtin_add_overflow(a, b, &result);
}

template <typename A, typename B, typename Result>
inline constexpr bool CheckedMul(A a, B b, Result& result) noexcept {
    return !__builtin_mul_overflow(a, b, &result);
}

template <typename A, typename B>
inline constexpr bool AddOverflows(A a, B b) noexcept {
    using Result = decltype(a + b);
    Result result{};
    return __builtin_add_overflow(a, b, &result);
}

template <typename A, typename B>
inline constexpr bool MulOverflows(A a, B b) noexcept {
    using Result = decltype(a + b);
    Result result{};
    return __builtin_mul_overflow(a, b, &result);
}

// Quaternion normalized predicate: finite components and
// |x^2+y^2+z^2+w^2 - 1| <= tolerance (default 1e-3).
// Нормализованный кватернион: конечные компоненты и отклонение нормы <= 1e-3.
inline constexpr double kQuaternionTolerance = 1e-3;

template <typename X, typename Y, typename Z, typename W>
inline constexpr bool IsQuaternionNormalized(
    X x, Y y, Z z, W w, double tolerance = kQuaternionTolerance) noexcept {
    if (!(tolerance >= 0.0) || !IsFinite(x) || !IsFinite(y) || !IsFinite(z) ||
        !IsFinite(w)) {
        return false;
    }
    const double dx = static_cast<double>(x);
    const double dy = static_cast<double>(y);
    const double dz = static_cast<double>(z);
    const double dw = static_cast<double>(w);
    const double normSquared = dx * dx + dy * dy + dz * dz + dw * dw;
    return normSquared >= 1.0 - tolerance && normSquared <= 1.0 + tolerance;
}

// Sentinel returned by FTL_CHECKED_INDEX on soft bounds failure.
// Сентинел, который FTL_CHECKED_INDEX возвращает при мягком нарушении границ.
inline constexpr usize kInvalidContractIndex = static_cast<usize>(-1);

// Checked index helper: returns index as usize when in [0, count), otherwise
// logs via policy (soft: sentinel; fail-fast: trap). Evaluates arguments once.
// Помощник индекса: валидный индекс как usize, иначе политика (soft —
// сентинел, fail-fast — trap). Аргументы вычисляются один раз.
template <typename Index, typename Count>
inline usize CheckedIndex(Index index, Count count, const char* code,
                          const char* expression, const char* en,
                          const char* ru, const char* fixEn,
                          const char* fixRu, const char* file, int line,
                          int column, bool heavy = false) noexcept {
    if (BoundsOk(index, count)) {
        return static_cast<usize>(index);
    }
    HandleFailure(MakeFailure(file, line, column, Kind::Bounds, code, expression,
                              en, ru, fixEn, fixRu, heavy));
    return kInvalidContractIndex;
}

// Runtime invariant scope guard (non-virtual RAII, no allocation).
// Runs check(context) in the destructor at tier Medium+ (invariants); false
// reports an Invariant failure at construction location. If the predicate is
// null nothing is checked. In soft mode the destructor logs and returns; in
// fail-fast mode it logs and traps. Prefer FTL_INVARIANT_GUARD, which compiles
// out completely below Medium.
// RAII-сторож инварианта без виртуальных вызовов и выделений. Проверяет
// предикат в деструкторе на уровне Medium+; false даёт Invariant-ошибку в
// месте создания. В soft-режиме логирует и возвращает, в fail-fast — trap.
// Предпочитай FTL_INVARIANT_GUARD, который полностью вырезается ниже Medium/0.
class ContractGuard {
public:
    using Check = bool (*)(const void* context) noexcept;

    ContractGuard(Check check, const void* context, ContractKind kind,
                  const char* code, const char* en, const char* ru,
                  const char* fixEn, const char* fixRu, const char* expression,
                  const char* file, int line, int column) noexcept
        : check_(check),
          context_(context),
          kind_(kind),
          code_(code),
          en_(en),
          ru_(ru),
          fixEn_(fixEn),
          fixRu_(fixRu),
          expression_(expression),
          file_(file),
          line_(line),
          column_(column) {}

    ~ContractGuard() noexcept {
        if constexpr (::ftl::sf::kInvariantChecks) {
            if (check_ != nullptr && !check_(context_)) {
                HandleFailure(MakeFailure(file_, line_, column_, kind_, code_,
                                          expression_, en_, ru_, fixEn_, fixRu_,
                                          false));
            }
        }
    }

    ContractGuard(const ContractGuard&) = delete;
    ContractGuard& operator=(const ContractGuard&) = delete;
    ContractGuard(ContractGuard&&) = delete;
    ContractGuard& operator=(ContractGuard&&) = delete;

private:
    Check check_;
    const void* context_;
    ContractKind kind_;
    const char* code_;
    const char* en_;
    const char* ru_;
    const char* fixEn_;
    const char* fixRu_;
    const char* expression_;
    const char* file_;
    int line_;
    int column_;
};

} // namespace ftl::sf::contract

namespace ftl::sf {

using contract::ContractGuard;
using contract::ContractHandler;
using contract::ContractKind;
using contract::ContractRateHook;
using contract::ContractSink;
using contract::GetContractRateHook;
using contract::GetContractSink;
using contract::ResetContractHooks;
using contract::SetContractHandler;
using contract::SetContractRateHook;
using contract::SetContractSink;

// Public integration aliases under ftl::sf::detail.
// Публичные псевдонимы для интеграции в ftl::sf::detail.
namespace detail {
using contract::OutOfBoundsConstSink;
using contract::OutOfBoundsSink;
template <typename T>
inline constexpr bool HasOutOfBoundsSinkV =
    ::ftl::sf::contract::detail::HasOutOfBoundsSinkV<T>;
} // namespace detail

} // namespace ftl::sf

// ---------------------------------------------------------------------------
// Compile-time contracts (always active at SF tiers).
// Контракты времени компиляции (всегда активны на уровнях SF).
// Rule is a suffix such as "CONT-01"; diagnostics print "FTL-" + rule.
// Правило — суффикс вида "CONT-01"; в сообщении печатается "FTL-" + правило.
// ---------------------------------------------------------------------------
#define FTL_STATIC_REQUIRE(condition, rule, en, ru) \
    static_assert((condition), "FTL-" rule ". EN: " en " | RU: " ru)
#define FTL_STATIC_CONTRACT(condition, rule, en, ru, fixEn, fixRu) \
    static_assert((condition), \
                  "FTL-" rule ". EN: " en " | RU: " ru " | FIX: EN: " fixEn \
                  " | RU: " fixRu)
#if defined(__GNUC__) || defined(__clang__)
#  define FTL_STATIC_WARN(condition, rule, en, ru, fixEn, fixRu) \
      do { \
          if constexpr (!(condition)) { \
              struct FtlStaticWarn { \
                  __attribute__((warning( \
                      "FTL-" rule ". EN: " en " | RU: " ru " | FIX: EN: " fixEn \
                      " | RU: " fixRu))) static void Trigger() noexcept {} \
              }; \
              FtlStaticWarn::Trigger(); \
          } \
      } while (false)
#else
#  define FTL_STATIC_WARN(condition, rule, en, ru, fixEn, fixRu) \
      do { \
      } while (false)
#endif
#define FTL_DEPRECATED_ADVICE(rule, en, ru, fixEn, fixRu) \
    [[deprecated("FTL-" rule ". EN: " en " | RU: " ru " | FIX: EN: " fixEn \
                 " | RU: " fixRu)]]
#define FTL_DEPRECATED(rule, en, ru) \
    [[deprecated("FTL-" rule ". EN: " en " | RU: " ru)]]

// ---------------------------------------------------------------------------
// Internal macro machinery / Внутренняя машинная часть макросов.
// ---------------------------------------------------------------------------
#define FTL_DETAIL_CONTRACT_CHECK(isHeavy, kind, condition, code, expression, \
                                  en, ru, fixEn, fixRu) \
    ((condition) ? true \
                 : (::ftl::sf::contract::HandleFailure( \
                        ::ftl::sf::contract::MakeFailure( \
                            FTL_CONTRACT_FILE, FTL_CONTRACT_LINE, \
                            FTL_CONTRACT_COLUMN, (kind), (code), (expression), \
                            (en), (ru), (fixEn), (fixRu), (isHeavy))), \
                    false))

#define FTL_DETAIL_PICK_2(_1, _2, NAME, ...) NAME
#define FTL_DETAIL_PICK_3(_1, _2, _3, NAME, ...) NAME
#define FTL_DETAIL_PICK_4(_1, _2, _3, _4, NAME, ...) NAME
#define FTL_DETAIL_PICK_5(_1, _2, _3, _4, _5, NAME, ...) NAME

// Built-in bilingual texts / Двуязычные тексты встроенных проверок.
#define FTL_DETAIL_EN_BOUNDS \
    "index is out of bounds: expected 0 <= index < count"
#define FTL_DETAIL_RU_BOUNDS \
    "индекс вне границ: ожидается 0 <= index < count"
#define FTL_DETAIL_FIX_EN_BOUNDS \
    "Validate the index and container size before indexing; fix off-by-one or add clamping."
#define FTL_DETAIL_FIX_RU_BOUNDS \
    "Проверь индекс и размер контейнера до доступа; исправь ошибку на единицу или добавь ограничение."

#define FTL_DETAIL_EN_NONNULL "pointer is null; expected a non-null pointer"
#define FTL_DETAIL_RU_NONNULL \
    "указатель равен null; ожидается ненулевой указатель"
#define FTL_DETAIL_FIX_EN_NONNULL \
    "Check allocation/lookup results and handle failure before dereferencing."
#define FTL_DETAIL_FIX_RU_NONNULL \
    "Проверь результат выделения/поиска и обработай отсутствие значения до разыменования."

#define FTL_DETAIL_EN_ALLOCATION "allocation failed: returned pointer is null"
#define FTL_DETAIL_RU_ALLOCATION \
    "выделение памяти не удалось: вернувшийся указатель равен null"
#define FTL_DETAIL_FIX_EN_ALLOCATION \
    "Check the allocation result, free partial resources, and return false or a safe fallback."
#define FTL_DETAIL_FIX_RU_ALLOCATION \
    "Проверь результат выделения, освободи частичные ресурсы и верни false или безопасный запасной вариант."

#define FTL_DETAIL_EN_ALIGNED \
    "pointer is not aligned: alignment must be a nonzero power of two and divide the address"
#define FTL_DETAIL_RU_ALIGNED \
    "указатель не выровнен: выравнивание должно быть ненулевой степенью двойки и делить адрес"
#define FTL_DETAIL_FIX_EN_ALIGNED \
    "Align the allocation/offset, use alignas, or pass the correct alignment."
#define FTL_DETAIL_FIX_RU_ALIGNED \
    "Выровняй выделение/смещение, используй alignas или передай правильное выравнивание."

#define FTL_DETAIL_EN_RANGE "value is outside the inclusive range [min, max]"
#define FTL_DETAIL_RU_RANGE "значение вне включительного диапазона [min, max]"
#define FTL_DETAIL_FIX_EN_RANGE \
    "Validate or clamp the input and ensure min <= max before the check."
#define FTL_DETAIL_FIX_RU_RANGE \
    "Проверь или ограничь вход и убедись, что min <= max, до проверки."

#define FTL_DETAIL_EN_OVERLAP \
    "memory ranges overlap; expected disjoint ranges"
#define FTL_DETAIL_RU_OVERLAP \
    "области памяти перекрываются; ожидаются непересекающиеся диапазоны"
#define FTL_DETAIL_FIX_EN_OVERLAP \
    "Use a separate buffer, adjust offsets/lengths, or copy through a temporary; aliasing is not allowed here."
#define FTL_DETAIL_FIX_RU_OVERLAP \
    "Используй отдельный буфер, поправь смещения/длины или копируй через временный буфер; алиасинг здесь запрещён."

#define FTL_DETAIL_EN_ADD_OVERFLOW \
    "integer addition would overflow the result type"
#define FTL_DETAIL_RU_ADD_OVERFLOW \
    "целочисленное сложение переполнит результирующий тип"
#define FTL_DETAIL_FIX_EN_ADD_OVERFLOW \
    "Validate operand magnitudes before adding, use a wider type, or handle overflow explicitly."
#define FTL_DETAIL_FIX_RU_ADD_OVERFLOW \
    "Проверь величины операндов до сложения, используй более широкий тип или обработай переполнение явно."

#define FTL_DETAIL_EN_MUL_OVERFLOW \
    "integer multiplication would overflow the result type"
#define FTL_DETAIL_RU_MUL_OVERFLOW \
    "целочисленное умножение переполнит результирующий тип"
#define FTL_DETAIL_FIX_EN_MUL_OVERFLOW \
    "Validate sizes/operands before multiplying, reject values over the limit, or use wider checked math."
#define FTL_DETAIL_FIX_RU_MUL_OVERFLOW \
    "Проверь размеры/операнды до умножения, отклони значения сверх лимита или используй более широкую проверяемую арифметику."

#define FTL_DETAIL_EN_FINITE \
    "floating-point value is not finite (NaN or +/-Inf)"
#define FTL_DETAIL_RU_FINITE \
    "значение с плавающей точкой не конечно (NaN или +/-Inf)"
#define FTL_DETAIL_FIX_EN_FINITE \
    "Validate inputs/divisors, clamp results, and guard operations that can produce NaN/Inf."
#define FTL_DETAIL_FIX_RU_FINITE \
    "Проверь входы/делители, ограничь результаты и защити операции, порождающие NaN/Inf."

#define FTL_DETAIL_EN_DIVISOR "divisor is zero"
#define FTL_DETAIL_RU_DIVISOR "делитель равен нулю"
#define FTL_DETAIL_FIX_EN_DIVISOR \
    "Check the divisor before division/modulo and handle zero explicitly."
#define FTL_DETAIL_FIX_RU_DIVISOR \
    "Проверь делитель до деления/остатка и обработай ноль явно."

#define FTL_DETAIL_EN_QUATERNION \
    "quaternion is not finite or not normalized (length squared differs from 1 beyond tolerance)"
#define FTL_DETAIL_RU_QUATERNION \
    "кватернион не конечен или не нормализован (квадрат длины отличается от 1 сильнее допуска)"
#define FTL_DETAIL_FIX_EN_QUATERNION \
    "Reject non-finite inputs, normalize non-zero quaternions, and renormalize after integration."
#define FTL_DETAIL_FIX_RU_QUATERNION \
    "Отклони неконечные входы, нормализуй ненулевые кватернионы и перенормируй после интегрирования."

#define FTL_DETAIL_EN_DOUBLE_FREE \
    "object was already freed; double-free logged and ignored"
#define FTL_DETAIL_RU_DOUBLE_FREE \
    "объект уже освобождён; повторное освобождение залогировано и проигнорировано"
#define FTL_DETAIL_FIX_EN_DOUBLE_FREE \
    "Clear ownership after free, null the pointer, and guard the freed flag before releasing storage again."
#define FTL_DETAIL_FIX_RU_DOUBLE_FREE \
    "Сбрасывай владение после free, обнуляй указатель и проверяй флаг освобождения до повторного возврата памяти."

#define FTL_DETAIL_EN_THREAD_OWNER \
    "thread ownership/affinity invariant violated"
#define FTL_DETAIL_RU_THREAD_OWNER \
    "нарушен инвариант владения/привязки к потоку"
#define FTL_DETAIL_FIX_EN_THREAD_OWNER \
    "Access the object only from its owning thread or synchronize access explicitly."
#define FTL_DETAIL_FIX_RU_THREAD_OWNER \
    "Обращайся к объекту только из потока-владельца или синхронизируй доступ явно."

#define FTL_DETAIL_EN_CANARY \
    "memory canary mismatch: corruption or out-of-bounds overwrite detected"
#define FTL_DETAIL_RU_CANARY \
    "несовпадение канарейки памяти: обнаружена порча или выход за границы"
#define FTL_DETAIL_FIX_EN_CANARY \
    "Find and fix the out-of-bounds write or use-after-free; rebuild with Hard/ASan before trusting memory."
#define FTL_DETAIL_FIX_RU_CANARY \
    "Найди и исправь выход за границы или use-after-free; пересобери с Hard/ASan до доверия памяти."

#define FTL_DETAIL_EN_LIVE \
    "liveness generation mismatch: object is stale or no longer registered"
#define FTL_DETAIL_RU_LIVE \
    "несовпадение поколения liveness: объект устарел или снят с учёта"
#define FTL_DETAIL_FIX_EN_LIVE \
    "Check the registry/generation before use and reject expired handles instead of reusing stale memory."
#define FTL_DETAIL_FIX_RU_LIVE \
    "Проверь реестр/поколение до использования и отклоняй просроченные дескрипторы вместо повторного использования памяти."

// Internal check implementations (runtime tier).
// Внутренние реализации проверок (runtime-уровень).
#define FTL_DETAIL_BOUNDS_CODE(index, count, code) \
    FTL_DETAIL_CONTRACT_CHECK(false, ::ftl::sf::contract::Kind::Bounds, \
        ::ftl::sf::contract::BoundsOk((index), (count)), (code), \
        #index " < " #count, FTL_DETAIL_EN_BOUNDS, FTL_DETAIL_RU_BOUNDS, \
        FTL_DETAIL_FIX_EN_BOUNDS, FTL_DETAIL_FIX_RU_BOUNDS)
#define FTL_DETAIL_BOUNDS_DEFAULT(index, count) \
    FTL_DETAIL_BOUNDS_CODE(index, count, "CONT-BOUNDS")

#define FTL_DETAIL_NONNULL_CODE(ptr, code) \
    FTL_DETAIL_CONTRACT_CHECK(false, ::ftl::sf::contract::Kind::Null, \
        ((ptr) != nullptr), (code), #ptr " != nullptr", \
        FTL_DETAIL_EN_NONNULL, FTL_DETAIL_RU_NONNULL, \
        FTL_DETAIL_FIX_EN_NONNULL, FTL_DETAIL_FIX_RU_NONNULL)
#define FTL_DETAIL_NONNULL_DEFAULT(ptr) \
    FTL_DETAIL_NONNULL_CODE(ptr, "CONT-NULL")

#define FTL_DETAIL_ALLOCATION_CODE(ptr, code) \
    FTL_DETAIL_CONTRACT_CHECK(false, ::ftl::sf::contract::Kind::Null, \
        ((ptr) != nullptr), (code), #ptr " != nullptr", \
        FTL_DETAIL_EN_ALLOCATION, FTL_DETAIL_RU_ALLOCATION, \
        FTL_DETAIL_FIX_EN_ALLOCATION, FTL_DETAIL_FIX_RU_ALLOCATION)
#define FTL_DETAIL_ALLOCATION_DEFAULT(ptr) \
    FTL_DETAIL_ALLOCATION_CODE(ptr, "CONT-ALLOC")

#define FTL_DETAIL_ADD_OVERFLOW_CODE(a, b, code) \
    FTL_DETAIL_CONTRACT_CHECK(false, ::ftl::sf::contract::Kind::Overflow, \
        !::ftl::sf::contract::AddOverflows((a), (b)), (code), \
        #a " + " #b " does not overflow", FTL_DETAIL_EN_ADD_OVERFLOW, \
        FTL_DETAIL_RU_ADD_OVERFLOW, FTL_DETAIL_FIX_EN_ADD_OVERFLOW, \
        FTL_DETAIL_FIX_RU_ADD_OVERFLOW)
#define FTL_DETAIL_ADD_OVERFLOW_DEFAULT(a, b) \
    FTL_DETAIL_ADD_OVERFLOW_CODE(a, b, "CONT-ADD-OVERFLOW")

#define FTL_DETAIL_MUL_OVERFLOW_CODE(a, b, code) \
    FTL_DETAIL_CONTRACT_CHECK(false, ::ftl::sf::contract::Kind::Overflow, \
        !::ftl::sf::contract::MulOverflows((a), (b)), (code), \
        #a " * " #b " does not overflow", FTL_DETAIL_EN_MUL_OVERFLOW, \
        FTL_DETAIL_RU_MUL_OVERFLOW, FTL_DETAIL_FIX_EN_MUL_OVERFLOW, \
        FTL_DETAIL_FIX_RU_MUL_OVERFLOW)
#define FTL_DETAIL_MUL_OVERFLOW_DEFAULT(a, b) \
    FTL_DETAIL_MUL_OVERFLOW_CODE(a, b, "CONT-MUL-OVERFLOW")

#define FTL_DETAIL_ALIGNED_CODE(ptr, alignment, code) \
    FTL_DETAIL_CONTRACT_CHECK(false, ::ftl::sf::contract::Kind::Alignment, \
        ::ftl::sf::contract::IsAligned((ptr), (alignment)), (code), \
        #ptr " aligned to " #alignment, FTL_DETAIL_EN_ALIGNED, \
        FTL_DETAIL_RU_ALIGNED, FTL_DETAIL_FIX_EN_ALIGNED, \
        FTL_DETAIL_FIX_RU_ALIGNED)
#define FTL_DETAIL_ALIGNED_DEFAULT(ptr, alignment) \
    FTL_DETAIL_ALIGNED_CODE(ptr, alignment, "CONT-ALIGN")

#define FTL_DETAIL_RANGE_CODE(value, minValue, maxValue, code) \
    FTL_DETAIL_CONTRACT_CHECK(false, ::ftl::sf::contract::Kind::Numeric, \
        ::ftl::sf::contract::InRangeValue((value), (minValue), (maxValue)), \
        (code), #value " in [" #minValue ", " #maxValue "]", \
        FTL_DETAIL_EN_RANGE, FTL_DETAIL_RU_RANGE, FTL_DETAIL_FIX_EN_RANGE, \
        FTL_DETAIL_FIX_RU_RANGE)
#define FTL_DETAIL_RANGE_DEFAULT(value, minValue, maxValue) \
    FTL_DETAIL_RANGE_CODE(value, minValue, maxValue, "CONT-RANGE")

#define FTL_DETAIL_NO_OVERLAP_CODE(a, aLength, b, bLength, code) \
    FTL_DETAIL_CONTRACT_CHECK(false, ::ftl::sf::contract::Kind::Aliasing, \
        ::ftl::sf::contract::NoOverlap((a), (aLength), (b), (bLength)), \
        (code), #a " + " #aLength " vs " #b " + " #bLength, \
        FTL_DETAIL_EN_OVERLAP, FTL_DETAIL_RU_OVERLAP, \
        FTL_DETAIL_FIX_EN_OVERLAP, FTL_DETAIL_FIX_RU_OVERLAP)
#define FTL_DETAIL_NO_OVERLAP_DEFAULT(a, aLength, b, bLength) \
    FTL_DETAIL_NO_OVERLAP_CODE(a, aLength, b, bLength, "CONT-OVERLAP")

#define FTL_DETAIL_FINITE_CODE(value, code) \
    FTL_DETAIL_CONTRACT_CHECK(false, ::ftl::sf::contract::Kind::Numeric, \
        ::ftl::sf::contract::IsFinite((value)), (code), #value " is finite", \
        FTL_DETAIL_EN_FINITE, FTL_DETAIL_RU_FINITE, \
        FTL_DETAIL_FIX_EN_FINITE, FTL_DETAIL_FIX_RU_FINITE)
#define FTL_DETAIL_FINITE_DEFAULT(value) \
    FTL_DETAIL_FINITE_CODE(value, "CONT-FINITE")

#define FTL_DETAIL_DIVISOR_CODE(value, code) \
    FTL_DETAIL_CONTRACT_CHECK(false, ::ftl::sf::contract::Kind::Numeric, \
        ::ftl::sf::contract::IsNonZeroDivisor((value)), (code), \
        #value " != 0", FTL_DETAIL_EN_DIVISOR, FTL_DETAIL_RU_DIVISOR, \
        FTL_DETAIL_FIX_EN_DIVISOR, FTL_DETAIL_FIX_RU_DIVISOR)
#define FTL_DETAIL_DIVISOR_DEFAULT(value) \
    FTL_DETAIL_DIVISOR_CODE(value, "CONT-DIVISOR")

#define FTL_DETAIL_QUATERNION_CODE(x, y, z, w, code) \
    FTL_DETAIL_CONTRACT_CHECK(false, ::ftl::sf::contract::Kind::Numeric, \
        ::ftl::sf::contract::IsQuaternionNormalized((x), (y), (z), (w)), \
        (code), "quaternion(" #x ", " #y ", " #z ", " #w ") normalized", \
        FTL_DETAIL_EN_QUATERNION, FTL_DETAIL_RU_QUATERNION, \
        FTL_DETAIL_FIX_EN_QUATERNION, FTL_DETAIL_FIX_RU_QUATERNION)
#define FTL_DETAIL_QUATERNION_DEFAULT(x, y, z, w) \
    FTL_DETAIL_QUATERNION_CODE(x, y, z, w, "CONT-QUAT-NORMALIZED")

#define FTL_DETAIL_NOT_FREED_CODE(alreadyFreed, code) \
    FTL_DETAIL_CONTRACT_CHECK(false, ::ftl::sf::contract::Kind::Lifetime, \
        !static_cast<bool>(alreadyFreed), (code), \
        #alreadyFreed " is false (not already freed)", \
        FTL_DETAIL_EN_DOUBLE_FREE, FTL_DETAIL_RU_DOUBLE_FREE, \
        FTL_DETAIL_FIX_EN_DOUBLE_FREE, FTL_DETAIL_FIX_RU_DOUBLE_FREE)
#define FTL_DETAIL_NOT_FREED_DEFAULT(alreadyFreed) \
    FTL_DETAIL_NOT_FREED_CODE(alreadyFreed, "CONT-DOUBLE-FREE")

#define FTL_DETAIL_THREAD_OWNER_CODE(owner, current, code) \
    FTL_DETAIL_CONTRACT_CHECK(false, ::ftl::sf::contract::Kind::Threading, \
        ((owner) == (current)), (code), #owner " == " #current, \
        FTL_DETAIL_EN_THREAD_OWNER, FTL_DETAIL_RU_THREAD_OWNER, \
        FTL_DETAIL_FIX_EN_THREAD_OWNER, FTL_DETAIL_FIX_RU_THREAD_OWNER)
#define FTL_DETAIL_THREAD_OWNER_DEFAULT(owner, current) \
    FTL_DETAIL_THREAD_OWNER_CODE(owner, current, "CONT-THREAD-OWNER")

#define FTL_DETAIL_CANARY_CODE(expected, actual, code) \
    FTL_DETAIL_CONTRACT_CHECK(false, ::ftl::sf::contract::Kind::Lifetime, \
        ((expected) == (actual)), (code), #expected " == " #actual, \
        FTL_DETAIL_EN_CANARY, FTL_DETAIL_RU_CANARY, \
        FTL_DETAIL_FIX_EN_CANARY, FTL_DETAIL_FIX_RU_CANARY)
#define FTL_DETAIL_CANARY_DEFAULT(expected, actual) \
    FTL_DETAIL_CANARY_CODE(expected, actual, "CONT-CANARY")

#define FTL_DETAIL_LIVE_CODE(generation, expected, code) \
    FTL_DETAIL_CONTRACT_CHECK(false, ::ftl::sf::contract::Kind::Lifetime, \
        ((generation) == (expected)), (code), #generation " == " #expected, \
        FTL_DETAIL_EN_LIVE, FTL_DETAIL_RU_LIVE, FTL_DETAIL_FIX_EN_LIVE, \
        FTL_DETAIL_FIX_RU_LIVE)
#define FTL_DETAIL_LIVE_DEFAULT(generation, expected) \
    FTL_DETAIL_LIVE_CODE(generation, expected, "CONT-LIVE")

// Heavy-tier implementations (Hard only) / Тяжёлые проверки (только Hard).
#define FTL_DETAIL_HEAVY_BOUNDS_CODE(index, count, code) \
    FTL_DETAIL_CONTRACT_CHECK(true, ::ftl::sf::contract::Kind::Bounds, \
        ::ftl::sf::contract::BoundsOk((index), (count)), (code), \
        #index " < " #count, FTL_DETAIL_EN_BOUNDS, FTL_DETAIL_RU_BOUNDS, \
        FTL_DETAIL_FIX_EN_BOUNDS, FTL_DETAIL_FIX_RU_BOUNDS)
#define FTL_DETAIL_HEAVY_BOUNDS_DEFAULT(index, count) \
    FTL_DETAIL_HEAVY_BOUNDS_CODE(index, count, "CONT-HEAVY-BOUNDS")

#define FTL_DETAIL_HEAVY_NONNULL_CODE(ptr, code) \
    FTL_DETAIL_CONTRACT_CHECK(true, ::ftl::sf::contract::Kind::Null, \
        ((ptr) != nullptr), (code), #ptr " != nullptr", \
        FTL_DETAIL_EN_NONNULL, FTL_DETAIL_RU_NONNULL, \
        FTL_DETAIL_FIX_EN_NONNULL, FTL_DETAIL_FIX_RU_NONNULL)
#define FTL_DETAIL_HEAVY_NONNULL_DEFAULT(ptr) \
    FTL_DETAIL_HEAVY_NONNULL_CODE(ptr, "CONT-HEAVY-NULL")

#define FTL_DETAIL_HEAVY_ALLOCATION_CODE(ptr, code) \
    FTL_DETAIL_CONTRACT_CHECK(true, ::ftl::sf::contract::Kind::Null, \
        ((ptr) != nullptr), (code), #ptr " != nullptr", \
        FTL_DETAIL_EN_ALLOCATION, FTL_DETAIL_RU_ALLOCATION, \
        FTL_DETAIL_FIX_EN_ALLOCATION, FTL_DETAIL_FIX_RU_ALLOCATION)
#define FTL_DETAIL_HEAVY_ALLOCATION_DEFAULT(ptr) \
    FTL_DETAIL_HEAVY_ALLOCATION_CODE(ptr, "CONT-HEAVY-ALLOC")

#define FTL_DETAIL_HEAVY_ADD_OVERFLOW_CODE(a, b, code) \
    FTL_DETAIL_CONTRACT_CHECK(true, ::ftl::sf::contract::Kind::Overflow, \
        !::ftl::sf::contract::AddOverflows((a), (b)), (code), \
        #a " + " #b " does not overflow", FTL_DETAIL_EN_ADD_OVERFLOW, \
        FTL_DETAIL_RU_ADD_OVERFLOW, FTL_DETAIL_FIX_EN_ADD_OVERFLOW, \
        FTL_DETAIL_FIX_RU_ADD_OVERFLOW)
#define FTL_DETAIL_HEAVY_ADD_OVERFLOW_DEFAULT(a, b) \
    FTL_DETAIL_HEAVY_ADD_OVERFLOW_CODE(a, b, "CONT-HEAVY-ADD-OVERFLOW")

#define FTL_DETAIL_HEAVY_MUL_OVERFLOW_CODE(a, b, code) \
    FTL_DETAIL_CONTRACT_CHECK(true, ::ftl::sf::contract::Kind::Overflow, \
        !::ftl::sf::contract::MulOverflows((a), (b)), (code), \
        #a " * " #b " does not overflow", FTL_DETAIL_EN_MUL_OVERFLOW, \
        FTL_DETAIL_RU_MUL_OVERFLOW, FTL_DETAIL_FIX_EN_MUL_OVERFLOW, \
        FTL_DETAIL_FIX_RU_MUL_OVERFLOW)
#define FTL_DETAIL_HEAVY_MUL_OVERFLOW_DEFAULT(a, b) \
    FTL_DETAIL_HEAVY_MUL_OVERFLOW_CODE(a, b, "CONT-HEAVY-MUL-OVERFLOW")

#define FTL_DETAIL_HEAVY_ALIGNED_CODE(ptr, alignment, code) \
    FTL_DETAIL_CONTRACT_CHECK(true, ::ftl::sf::contract::Kind::Alignment, \
        ::ftl::sf::contract::IsAligned((ptr), (alignment)), (code), \
        #ptr " aligned to " #alignment, FTL_DETAIL_EN_ALIGNED, \
        FTL_DETAIL_RU_ALIGNED, FTL_DETAIL_FIX_EN_ALIGNED, \
        FTL_DETAIL_FIX_RU_ALIGNED)
#define FTL_DETAIL_HEAVY_ALIGNED_DEFAULT(ptr, alignment) \
    FTL_DETAIL_HEAVY_ALIGNED_CODE(ptr, alignment, "CONT-HEAVY-ALIGN")

#define FTL_DETAIL_HEAVY_RANGE_CODE(value, minValue, maxValue, code) \
    FTL_DETAIL_CONTRACT_CHECK(true, ::ftl::sf::contract::Kind::Numeric, \
        ::ftl::sf::contract::InRangeValue((value), (minValue), (maxValue)), \
        (code), #value " in [" #minValue ", " #maxValue "]", \
        FTL_DETAIL_EN_RANGE, FTL_DETAIL_RU_RANGE, FTL_DETAIL_FIX_EN_RANGE, \
        FTL_DETAIL_FIX_RU_RANGE)
#define FTL_DETAIL_HEAVY_RANGE_DEFAULT(value, minValue, maxValue) \
    FTL_DETAIL_HEAVY_RANGE_CODE(value, minValue, maxValue, \
                                "CONT-HEAVY-RANGE")

#define FTL_DETAIL_HEAVY_NO_OVERLAP_CODE(a, aLength, b, bLength, code) \
    FTL_DETAIL_CONTRACT_CHECK(true, ::ftl::sf::contract::Kind::Aliasing, \
        ::ftl::sf::contract::NoOverlap((a), (aLength), (b), (bLength)), \
        (code), #a " + " #aLength " vs " #b " + " #bLength, \
        FTL_DETAIL_EN_OVERLAP, FTL_DETAIL_RU_OVERLAP, \
        FTL_DETAIL_FIX_EN_OVERLAP, FTL_DETAIL_FIX_RU_OVERLAP)
#define FTL_DETAIL_HEAVY_NO_OVERLAP_DEFAULT(a, aLength, b, bLength) \
    FTL_DETAIL_HEAVY_NO_OVERLAP_CODE(a, aLength, b, bLength, \
                                     "CONT-HEAVY-OVERLAP")

#define FTL_DETAIL_HEAVY_FINITE_CODE(value, code) \
    FTL_DETAIL_CONTRACT_CHECK(true, ::ftl::sf::contract::Kind::Numeric, \
        ::ftl::sf::contract::IsFinite((value)), (code), #value " is finite", \
        FTL_DETAIL_EN_FINITE, FTL_DETAIL_RU_FINITE, \
        FTL_DETAIL_FIX_EN_FINITE, FTL_DETAIL_FIX_RU_FINITE)
#define FTL_DETAIL_HEAVY_FINITE_DEFAULT(value) \
    FTL_DETAIL_HEAVY_FINITE_CODE(value, "CONT-HEAVY-FINITE")

#define FTL_DETAIL_HEAVY_DIVISOR_CODE(value, code) \
    FTL_DETAIL_CONTRACT_CHECK(true, ::ftl::sf::contract::Kind::Numeric, \
        ::ftl::sf::contract::IsNonZeroDivisor((value)), (code), \
        #value " != 0", FTL_DETAIL_EN_DIVISOR, FTL_DETAIL_RU_DIVISOR, \
        FTL_DETAIL_FIX_EN_DIVISOR, FTL_DETAIL_FIX_RU_DIVISOR)
#define FTL_DETAIL_HEAVY_DIVISOR_DEFAULT(value) \
    FTL_DETAIL_HEAVY_DIVISOR_CODE(value, "CONT-HEAVY-DIVISOR")

#define FTL_DETAIL_HEAVY_QUATERNION_CODE(x, y, z, w, code) \
    FTL_DETAIL_CONTRACT_CHECK(true, ::ftl::sf::contract::Kind::Numeric, \
        ::ftl::sf::contract::IsQuaternionNormalized((x), (y), (z), (w)), \
        (code), "quaternion(" #x ", " #y ", " #z ", " #w ") normalized", \
        FTL_DETAIL_EN_QUATERNION, FTL_DETAIL_RU_QUATERNION, \
        FTL_DETAIL_FIX_EN_QUATERNION, FTL_DETAIL_FIX_RU_QUATERNION)
#define FTL_DETAIL_HEAVY_QUATERNION_DEFAULT(x, y, z, w) \
    FTL_DETAIL_HEAVY_QUATERNION_CODE(x, y, z, w, \
                                     "CONT-HEAVY-QUAT-NORMALIZED")

#define FTL_DETAIL_HEAVY_NOT_FREED_CODE(alreadyFreed, code) \
    FTL_DETAIL_CONTRACT_CHECK(true, ::ftl::sf::contract::Kind::Lifetime, \
        !static_cast<bool>(alreadyFreed), (code), \
        #alreadyFreed " is false (not already freed)", \
        FTL_DETAIL_EN_DOUBLE_FREE, FTL_DETAIL_RU_DOUBLE_FREE, \
        FTL_DETAIL_FIX_EN_DOUBLE_FREE, FTL_DETAIL_FIX_RU_DOUBLE_FREE)
#define FTL_DETAIL_HEAVY_NOT_FREED_DEFAULT(alreadyFreed) \
    FTL_DETAIL_HEAVY_NOT_FREED_CODE(alreadyFreed, "CONT-HEAVY-DOUBLE-FREE")

// ---------------------------------------------------------------------------
// Public macros — gated by tier / Публичные макросы по уровню политики.
// Inactive branches expand to constants and drop all arguments (zero code,
// zero strings, conditions/operands not evaluated).
// Неактивные ветки — константы без вычисления аргументов/строк.
// ---------------------------------------------------------------------------

// --- Light tier+ (basic checks) / Уровень Light+ (базовые проверки) ---
#  define FTL_CONTRACT(condition, code, en, ru, fixEn, fixRu) \
      FTL_DETAIL_CONTRACT_CHECK(false, ::ftl::sf::contract::Kind::Custom, \
          (condition), (code), #condition, (en), (ru), (fixEn), (fixRu))
#  define FTL_CONTRACT_KIND(kind, condition, code, en, ru, fixEn, fixRu) \
      FTL_DETAIL_CONTRACT_CHECK(false, (kind), (condition), (code), \
          #condition, (en), (ru), (fixEn), (fixRu))
#  define FTL_PRECONDITION(condition, code, en, ru, fixEn, fixRu) \
      FTL_DETAIL_CONTRACT_CHECK(false, \
          ::ftl::sf::contract::Kind::Precondition, (condition), (code), \
          #condition, (en), (ru), (fixEn), (fixRu))
#  define FTL_POSTCONDITION(condition, code, en, ru, fixEn, fixRu) \
      FTL_DETAIL_CONTRACT_CHECK(false, \
          ::ftl::sf::contract::Kind::Postcondition, (condition), (code), \
          #condition, (en), (ru), (fixEn), (fixRu))
#  define FTL_ASSERT(condition, code, en, ru, fixEn, fixRu) \
      FTL_CONTRACT(condition, code, en, ru, fixEn, fixRu)

#  define FTL_REQUIRE_BOUNDS(...) \
      FTL_DETAIL_PICK_3(__VA_ARGS__, FTL_DETAIL_BOUNDS_CODE, \
                        FTL_DETAIL_BOUNDS_DEFAULT, ftl_unused)(__VA_ARGS__)
#  define FTL_REQUIRE_NONNULL(...) \
      FTL_DETAIL_PICK_2(__VA_ARGS__, FTL_DETAIL_NONNULL_CODE, \
                        FTL_DETAIL_NONNULL_DEFAULT, ftl_unused)(__VA_ARGS__)
#  define FTL_REQUIRE_ALLOCATION(...) \
      FTL_DETAIL_PICK_2(__VA_ARGS__, FTL_DETAIL_ALLOCATION_CODE, \
                        FTL_DETAIL_ALLOCATION_DEFAULT, ftl_unused)(__VA_ARGS__)
#  define FTL_REQUIRE_ADD_OVERFLOW(...) \
      FTL_DETAIL_PICK_3(__VA_ARGS__, FTL_DETAIL_ADD_OVERFLOW_CODE, \
                        FTL_DETAIL_ADD_OVERFLOW_DEFAULT, ftl_unused)(__VA_ARGS__)
#  define FTL_REQUIRE_MUL_OVERFLOW(...) \
      FTL_DETAIL_PICK_3(__VA_ARGS__, FTL_DETAIL_MUL_OVERFLOW_CODE, \
                        FTL_DETAIL_MUL_OVERFLOW_DEFAULT, ftl_unused)(__VA_ARGS__)

#  define FTL_CONTRACT_OR_RETURN(condition, code, en, ru, fixEn, fixRu) \
      do { \
          if (!FTL_CONTRACT(condition, code, en, ru, fixEn, fixRu)) { \
              return false; \
          } \
      } while (false)

#  define FTL_CONTRACT_OR_TRAP(condition, code, en, ru, fixEn, fixRu) \
      do { \
          if (!(condition)) { \
              ::ftl::sf::contract::FatalFailure( \
                  ::ftl::sf::contract::MakeFailure( \
                      FTL_CONTRACT_FILE, FTL_CONTRACT_LINE, \
                      FTL_CONTRACT_COLUMN, \
                      ::ftl::sf::contract::Kind::Custom, (code), #condition, \
                      (en), (ru), (fixEn), (fixRu), false)); \
          } \
      } while (false)

#  define FTL_SOFT_FAIL(code, en, ru, fixEn, fixRu) \
      (::ftl::sf::contract::SoftFailure( \
          ::ftl::sf::contract::MakeFailure( \
              FTL_CONTRACT_FILE, FTL_CONTRACT_LINE, FTL_CONTRACT_COLUMN, \
              ::ftl::sf::contract::Kind::Custom, (code), \
              "explicit soft failure", (en), (ru), (fixEn), (fixRu), false)))

#  define FTL_CONTRACT_FAIL(code, en, ru, fixEn, fixRu) \
      (::ftl::sf::contract::HandleFailure( \
           ::ftl::sf::contract::MakeFailure( \
               FTL_CONTRACT_FILE, FTL_CONTRACT_LINE, FTL_CONTRACT_COLUMN, \
               ::ftl::sf::contract::Kind::Custom, (code), \
               "explicit contract failure", (en), (ru), (fixEn), (fixRu), \
               false)), \
       false)

// Checked index: valid index as usize, else soft sentinel / fail-fast trap.
#  define FTL_DETAIL_CHECKED_INDEX_CODE(index, count, code) \
      (::ftl::sf::contract::CheckedIndex((index), (count), (code), \
          #index " < " #count, FTL_DETAIL_EN_BOUNDS, FTL_DETAIL_RU_BOUNDS, \
          FTL_DETAIL_FIX_EN_BOUNDS, FTL_DETAIL_FIX_RU_BOUNDS, \
          FTL_CONTRACT_FILE, FTL_CONTRACT_LINE, FTL_CONTRACT_COLUMN, false))
#  define FTL_DETAIL_CHECKED_INDEX_DEFAULT(index, count) \
      FTL_DETAIL_CHECKED_INDEX_CODE(index, count, "CONT-BOUNDS")
#  define FTL_CHECKED_INDEX(...) \
      FTL_DETAIL_PICK_3(__VA_ARGS__, FTL_DETAIL_CHECKED_INDEX_CODE, \
                        FTL_DETAIL_CHECKED_INDEX_DEFAULT, \
                        ftl_unused)(__VA_ARGS__)

// --- Medium tier+ / Уровень Medium+ ---
#if FTL_SF_TIER >= FTL_SF_TIER_MEDIUM

#  define FTL_INVARIANT(condition, code, en, ru, fixEn, fixRu) \
      FTL_DETAIL_CONTRACT_CHECK(false, \
          ::ftl::sf::contract::Kind::Invariant, (condition), (code), \
          #condition, (en), (ru), (fixEn), (fixRu))
#  define FTL_REQUIRE_ALIGNED(...) \
      FTL_DETAIL_PICK_3(__VA_ARGS__, FTL_DETAIL_ALIGNED_CODE, \
                        FTL_DETAIL_ALIGNED_DEFAULT, ftl_unused)(__VA_ARGS__)
#  define FTL_REQUIRE_RANGE(...) \
      FTL_DETAIL_PICK_4(__VA_ARGS__, FTL_DETAIL_RANGE_CODE, \
                        FTL_DETAIL_RANGE_DEFAULT, ftl_unused)(__VA_ARGS__)
#  define FTL_REQUIRE_NO_OVERLAP(...) \
      FTL_DETAIL_PICK_5(__VA_ARGS__, FTL_DETAIL_NO_OVERLAP_CODE, \
                        FTL_DETAIL_NO_OVERLAP_DEFAULT, ftl_unused)(__VA_ARGS__)
#  define FTL_REQUIRE_FINITE(...) \
      FTL_DETAIL_PICK_2(__VA_ARGS__, FTL_DETAIL_FINITE_CODE, \
                        FTL_DETAIL_FINITE_DEFAULT, ftl_unused)(__VA_ARGS__)
#  define FTL_REQUIRE_DIVISOR(...) \
      FTL_DETAIL_PICK_2(__VA_ARGS__, FTL_DETAIL_DIVISOR_CODE, \
                        FTL_DETAIL_DIVISOR_DEFAULT, ftl_unused)(__VA_ARGS__)
#  define FTL_REQUIRE_QUATERNION_NORMALIZED(...) \
      FTL_DETAIL_PICK_5(__VA_ARGS__, FTL_DETAIL_QUATERNION_CODE, \
                        FTL_DETAIL_QUATERNION_DEFAULT, ftl_unused)(__VA_ARGS__)
#  define FTL_REQUIRE_NOT_FREED(...) \
      FTL_DETAIL_PICK_2(__VA_ARGS__, FTL_DETAIL_NOT_FREED_CODE, \
                        FTL_DETAIL_NOT_FREED_DEFAULT, ftl_unused)(__VA_ARGS__)

#  define FTL_DETAIL_CAT2(a, b) a##b
#  define FTL_DETAIL_CAT(a, b) FTL_DETAIL_CAT2(a, b)
#  define FTL_INVARIANT_GUARD(check, context, code, en, ru, fixEn, fixRu) \
      ::ftl::sf::ContractGuard FTL_DETAIL_CAT(ftlContractGuard_, __LINE__)( \
          (check), (context), ::ftl::sf::contract::Kind::Invariant, (code), \
          (en), (ru), (fixEn), (fixRu), #check, FTL_CONTRACT_FILE, \
          FTL_CONTRACT_LINE, FTL_CONTRACT_COLUMN)

#else

#  define FTL_INVARIANT(condition, code, en, ru, fixEn, fixRu) (true)
#  define FTL_REQUIRE_ALIGNED(...) (true)
#  define FTL_REQUIRE_RANGE(...) (true)
#  define FTL_REQUIRE_NO_OVERLAP(...) (true)
#  define FTL_REQUIRE_FINITE(...) (true)
#  define FTL_REQUIRE_DIVISOR(...) (true)
#  define FTL_REQUIRE_QUATERNION_NORMALIZED(...) (true)
#  define FTL_REQUIRE_NOT_FREED(...) (true)
#  define FTL_INVARIANT_GUARD(check, context, code, en, ru, fixEn, fixRu) \
      ((void)0)

#endif // FTL_SF_TIER >= FTL_SF_TIER_MEDIUM

// --- Hard tier only / Только уровень Hard ---
#if FTL_SF_TIER >= FTL_SF_TIER_HARD

#  define FTL_HEAVY_CONTRACT(condition, code, en, ru, fixEn, fixRu) \
      FTL_DETAIL_CONTRACT_CHECK(true, ::ftl::sf::contract::Kind::Custom, \
          (condition), (code), #condition, (en), (ru), (fixEn), (fixRu))
#  define FTL_HEAVY_CONTRACT_KIND(kind, condition, code, en, ru, fixEn, fixRu) \
      FTL_DETAIL_CONTRACT_CHECK(true, (kind), (condition), (code), \
          #condition, (en), (ru), (fixEn), (fixRu))
#  define FTL_HEAVY_REQUIRE_BOUNDS(...) \
      FTL_DETAIL_PICK_3(__VA_ARGS__, FTL_DETAIL_HEAVY_BOUNDS_CODE, \
                        FTL_DETAIL_HEAVY_BOUNDS_DEFAULT, \
                        ftl_unused)(__VA_ARGS__)
#  define FTL_HEAVY_REQUIRE_NONNULL(...) \
      FTL_DETAIL_PICK_2(__VA_ARGS__, FTL_DETAIL_HEAVY_NONNULL_CODE, \
                        FTL_DETAIL_HEAVY_NONNULL_DEFAULT, \
                        ftl_unused)(__VA_ARGS__)
#  define FTL_HEAVY_REQUIRE_ALLOCATION(...) \
      FTL_DETAIL_PICK_2(__VA_ARGS__, FTL_DETAIL_HEAVY_ALLOCATION_CODE, \
                        FTL_DETAIL_HEAVY_ALLOCATION_DEFAULT, \
                        ftl_unused)(__VA_ARGS__)
#  define FTL_HEAVY_REQUIRE_ADD_OVERFLOW(...) \
      FTL_DETAIL_PICK_3(__VA_ARGS__, FTL_DETAIL_HEAVY_ADD_OVERFLOW_CODE, \
                        FTL_DETAIL_HEAVY_ADD_OVERFLOW_DEFAULT, \
                        ftl_unused)(__VA_ARGS__)
#  define FTL_HEAVY_REQUIRE_MUL_OVERFLOW(...) \
      FTL_DETAIL_PICK_3(__VA_ARGS__, FTL_DETAIL_HEAVY_MUL_OVERFLOW_CODE, \
                        FTL_DETAIL_HEAVY_MUL_OVERFLOW_DEFAULT, \
                        ftl_unused)(__VA_ARGS__)
#  define FTL_HEAVY_REQUIRE_ALIGNED(...) \
      FTL_DETAIL_PICK_3(__VA_ARGS__, FTL_DETAIL_HEAVY_ALIGNED_CODE, \
                        FTL_DETAIL_HEAVY_ALIGNED_DEFAULT, \
                        ftl_unused)(__VA_ARGS__)
#  define FTL_HEAVY_REQUIRE_RANGE(...) \
      FTL_DETAIL_PICK_4(__VA_ARGS__, FTL_DETAIL_HEAVY_RANGE_CODE, \
                        FTL_DETAIL_HEAVY_RANGE_DEFAULT, \
                        ftl_unused)(__VA_ARGS__)
#  define FTL_HEAVY_REQUIRE_NO_OVERLAP(...) \
      FTL_DETAIL_PICK_5(__VA_ARGS__, FTL_DETAIL_HEAVY_NO_OVERLAP_CODE, \
                        FTL_DETAIL_HEAVY_NO_OVERLAP_DEFAULT, \
                        ftl_unused)(__VA_ARGS__)
#  define FTL_HEAVY_REQUIRE_FINITE(...) \
      FTL_DETAIL_PICK_2(__VA_ARGS__, FTL_DETAIL_HEAVY_FINITE_CODE, \
                        FTL_DETAIL_HEAVY_FINITE_DEFAULT, \
                        ftl_unused)(__VA_ARGS__)
#  define FTL_HEAVY_REQUIRE_DIVISOR(...) \
      FTL_DETAIL_PICK_2(__VA_ARGS__, FTL_DETAIL_HEAVY_DIVISOR_CODE, \
                        FTL_DETAIL_HEAVY_DIVISOR_DEFAULT, \
                        ftl_unused)(__VA_ARGS__)
#  define FTL_HEAVY_REQUIRE_QUATERNION_NORMALIZED(...) \
      FTL_DETAIL_PICK_5(__VA_ARGS__, FTL_DETAIL_HEAVY_QUATERNION_CODE, \
                        FTL_DETAIL_HEAVY_QUATERNION_DEFAULT, \
                        ftl_unused)(__VA_ARGS__)
#  define FTL_HEAVY_REQUIRE_NOT_FREED(...) \
      FTL_DETAIL_PICK_2(__VA_ARGS__, FTL_DETAIL_HEAVY_NOT_FREED_CODE, \
                        FTL_DETAIL_HEAVY_NOT_FREED_DEFAULT, \
                        ftl_unused)(__VA_ARGS__)

#  define FTL_REQUIRE_THREAD_OWNER(...) \
      FTL_DETAIL_PICK_3(__VA_ARGS__, FTL_DETAIL_THREAD_OWNER_CODE, \
                        FTL_DETAIL_THREAD_OWNER_DEFAULT, \
                        ftl_unused)(__VA_ARGS__)
#  define FTL_REQUIRE_CANARY(...) \
      FTL_DETAIL_PICK_3(__VA_ARGS__, FTL_DETAIL_CANARY_CODE, \
                        FTL_DETAIL_CANARY_DEFAULT, ftl_unused)(__VA_ARGS__)
#  define FTL_REQUIRE_LIVE(...) \
      FTL_DETAIL_PICK_3(__VA_ARGS__, FTL_DETAIL_LIVE_CODE, \
                        FTL_DETAIL_LIVE_DEFAULT, ftl_unused)(__VA_ARGS__)

#  define FTL_HEAVY_CONTRACT_OR_TRAP(condition, code, en, ru, fixEn, fixRu) \
      do { \
          if (!(condition)) { \
              ::ftl::sf::contract::FatalFailure( \
                  ::ftl::sf::contract::MakeFailure( \
                      FTL_CONTRACT_FILE, FTL_CONTRACT_LINE, \
                      FTL_CONTRACT_COLUMN, \
                      ::ftl::sf::contract::Kind::Custom, (code), #condition, \
                      (en), (ru), (fixEn), (fixRu), true)); \
          } \
      } while (false)

#else

#  define FTL_HEAVY_CONTRACT(condition, code, en, ru, fixEn, fixRu) (true)
#  define FTL_HEAVY_CONTRACT_KIND(kind, condition, code, en, ru, fixEn, fixRu) \
      (true)
#  define FTL_HEAVY_REQUIRE_BOUNDS(...) (true)
#  define FTL_HEAVY_REQUIRE_NONNULL(...) (true)
#  define FTL_HEAVY_REQUIRE_ALLOCATION(...) (true)
#  define FTL_HEAVY_REQUIRE_ADD_OVERFLOW(...) (true)
#  define FTL_HEAVY_REQUIRE_MUL_OVERFLOW(...) (true)
#  define FTL_HEAVY_REQUIRE_ALIGNED(...) (true)
#  define FTL_HEAVY_REQUIRE_RANGE(...) (true)
#  define FTL_HEAVY_REQUIRE_NO_OVERLAP(...) (true)
#  define FTL_HEAVY_REQUIRE_FINITE(...) (true)
#  define FTL_HEAVY_REQUIRE_DIVISOR(...) (true)
#  define FTL_HEAVY_REQUIRE_QUATERNION_NORMALIZED(...) (true)
#  define FTL_HEAVY_REQUIRE_NOT_FREED(...) (true)
#  define FTL_REQUIRE_THREAD_OWNER(...) (true)
#  define FTL_REQUIRE_CANARY(...) (true)
#  define FTL_REQUIRE_LIVE(...) (true)
#  define FTL_HEAVY_CONTRACT_OR_TRAP(condition, code, en, ru, fixEn, fixRu) \
      ((void)0)

#endif // FTL_SF_TIER >= FTL_SF_TIER_HARD
