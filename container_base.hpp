#pragma once

// Internal helpers shared by allocator-backed containers.
// Внутренние помощники контейнеров на аллокаторе.

#include "alloc.hpp"
#include "checks.hpp"
#include "config.hpp"
#include "contract.hpp"
#include "diagnostics.hpp"
#include "types.hpp"

#include "sys.hpp"
#include "cstr.hpp"
#include "placement.hpp"
#include "traits.hpp"
#include "utility.hpp"

#define FTL_SF_DETAIL_BOUNDS_FAILURE(code, en, ru) \
    ::ftl::sf::detail::BoundsFailure(FTL_CONTRACT_FILE, FTL_CONTRACT_LINE, \
                                     FTL_CONTRACT_COLUMN, (code), (en), (ru))
#define FTL_SF_DETAIL_ALLOCATION_FAILURE(code, en, ru) \
    ::ftl::sf::detail::AllocationFailure(FTL_CONTRACT_FILE, FTL_CONTRACT_LINE, \
                                         FTL_CONTRACT_COLUMN, (code), (en), (ru))
#define FTL_SF_DETAIL_REPORT_OUT_OF_RANGE(code, expr, en, ru, fixEn, fixRu) \
    ::ftl::sf::detail::ReportOutOfRange( \
        FTL_CONTRACT_FILE, FTL_CONTRACT_LINE, FTL_CONTRACT_COLUMN, \
        (code), (expr), (en), (ru), (fixEn), (fixRu))
#define FTL_SF_DETAIL_REPORT_OVERFLOW(code, en, ru) \
    ::ftl::sf::detail::ReportOverflow(FTL_CONTRACT_FILE, FTL_CONTRACT_LINE, \
                                      FTL_CONTRACT_COLUMN, (code), (en), (ru))
#define FTL_SF_DETAIL_REPORT_ALLOCATION_FAILURE(code, en, ru) \
    ::ftl::sf::detail::ReportAllocationFailure( \
        FTL_CONTRACT_FILE, FTL_CONTRACT_LINE, FTL_CONTRACT_COLUMN, \
        (code), (en), (ru))

namespace ftl::sf {
namespace detail {

inline constexpr unsigned char kPoisonByte = 0xDD;

// Overwrites released storage only in Hard builds (kHeavyChecks/kPoisonOnRelease).
// Затирает освобождённую память только в Hard-сборках.
inline void PoisonMemory(void* pointer, usize bytes) noexcept {
    if constexpr (kHeavyChecks || kPoisonOnRelease) {
        volatile unsigned char* bytesPtr =
            static_cast<volatile unsigned char*>(pointer);
        for (usize i = 0; i < bytes; ++i) {
            bytesPtr[i] = kPoisonByte;
        }
    } else {
        (void)pointer;
        (void)bytes;
    }
}

// Bounds/empty access failure: fail-fast trap in Debug, log + continue in
// Release (callers return OutOfBoundsSink).
// Ошибка границ/пустого доступа: trap в Debug, лог и продолжение в Release.
inline void BoundsFailure(const char* file, int line, int column,
                          const char* code, const char* en,
                          const char* ru) noexcept {
    contract::HandleFailure(contract::MakeFailure(
        file, line, column, contract::Kind::Bounds, code, "bounds access",
        en, ru,
        "Check the index against size()/empty() before accessing the container.",
        "Проверь индекс относительно size()/empty() перед доступом к контейнеру.",
        false));
}

// Allocation failure for APIs that cannot return failure; returns in Release
// so the caller can fall back to the OOB sink.
// Отказ выделения для API без возврата ошибки; в Release возвращается.
inline void AllocationFailure(const char* file, int line, int column,
                              const char* code, const char* en,
                              const char* ru) noexcept {
    contract::HandleFailure(contract::MakeFailure(
        file, line, column, contract::Kind::Custom, code, "allocation",
        en, ru,
        "This API cannot return failure; use the bool/nullptr variant or reduce memory use.",
        "Этот API не может вернуть ошибку; используй вариант с bool/nullptr или уменьши память.",
        false));
}

inline void ReportOutOfRange(const char* file, int line, int column,
                             const char* code, const char* expression,
                             const char* en, const char* ru,
                             const char* fixEn, const char* fixRu) noexcept {
    (void)contract::SoftFailure(contract::MakeFailure(
        file, line, column, contract::Kind::Bounds, code, expression,
        en, ru, fixEn, fixRu, false));
    // Keep the legacy debug diagnostic sink fed for existing debug tests.
    // Дублируем в legacy diag-sink только в Debug для старых тестов.
    if constexpr (kDebugDiagnostics) {
        diag::Report(diag::Severity::Error, code, en, ru);
    }
}

inline void ReportOverflow(const char* file, int line, int column,
                           const char* code, const char* en,
                           const char* ru) noexcept {
    (void)contract::SoftFailure(contract::MakeFailure(
        file, line, column, contract::Kind::Overflow, code, "size overflow",
        en, ru,
        "Reduce the requested count; size multiplication overflowed.",
        "Уменьши запрошенный размер; умножение размера переполнено.", false));
    // Keep the legacy debug diagnostic sink fed for existing debug tests.
    // Дублируем в legacy diag-sink только в Debug для старых тестов.
    if constexpr (kDebugDiagnostics) {
        diag::Report(diag::Severity::Error, code, en, ru);
    }
}

inline void ReportAllocationFailure(const char* file, int line, int column,
                                    const char* code, const char* en,
                                    const char* ru) noexcept {
    (void)contract::SoftFailure(contract::MakeFailure(
        file, line, column, contract::Kind::Custom, code, "allocation",
        en, ru,
        "Handle false/nullptr from SF containers or reduce the requested size.",
        "Обработай false/nullptr от контейнеров SF или уменьши размер.", false));
}

inline bool IsPowerOfTwo(usize value) noexcept {
    return value != 0 && (value & (value - 1)) == 0;
}

// Returns the smallest power of two >= value and >= minimum, or 0 on overflow.
// Возвращает наименьшую степень двойки >= value и >= minimum, либо 0 при переполнении.
inline usize NextPowerOfTwo(usize value, usize minimum) noexcept {
    usize capacity = minimum;
    while (capacity < value) {
        if (capacity > (static_cast<usize>(-1) >> 1)) {
            return 0;
        }
        capacity <<= 1;
    }
    return capacity;
}

// Checked raw allocation through AllocArray; reports overflow/OOM in all tiers.
// Проверяемое выделение через AllocArray; сообщает о переполнении/OOM на всех уровнях.
template <typename T>
[[nodiscard]] inline T* AllocStorage(usize count) noexcept {
    if (count == 0) {
        return nullptr;
    }
    if (count > static_cast<usize>(-1) / sizeof(T)) {
        FTL_SF_DETAIL_REPORT_OVERFLOW("CONT-01",
            "Container storage size overflow; allocation refused.",
            "Переполнение размера хранилища контейнера; выделение отклонено.");
        return nullptr;
    }
    T* memory = AllocArray<T>(count);
    if (memory == nullptr) {
        FTL_SF_DETAIL_REPORT_ALLOCATION_FAILURE("CONT-02",
            "Container allocation failed (out of memory); operation returns false.",
            "Не удалось выделить память для контейнера (OOM); операция вернула false.");
    }
    return memory;
}

} // namespace detail

} // namespace ftl::sf
