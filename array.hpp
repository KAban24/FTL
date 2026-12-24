#pragma once

// Array<T, N> fixed stack array with checked access.
// Array<T, N> фиксированный массив на стеке с проверкой доступа.

#include "container_base.hpp"
#include "checks.hpp"
#include "config.hpp"
#include "diagnostics.hpp"
#include "types.hpp"

namespace ftl::sf {
template <typename T, usize N>
class Array {
public:
    SF_STATIC_REQUIRE(!ftl::IsReference<T>::value && !ftl::IsVoid<T>::value,
        "CONT-30",
        "Array value type must be an object type (no references/void).",
        "Тип значения Array должен быть объектным (не ссылка и не void).");
    SF_STATIC_REQUIRE(N > 0, "CONT-31",
        "Array size N must be greater than zero.",
        "Размер Array N должен быть больше нуля.");

    using ValueType = T;
    using SizeType = usize;
    using Iterator = T*;
    using ConstIterator = const T*;

    Array() noexcept = default;
    Array(const Array&) noexcept = default;
    Array(Array&&) noexcept = default;
    Array& operator=(const Array&) noexcept = default;
    Array& operator=(Array&&) noexcept = default;
    ~Array() noexcept = default;

    static constexpr usize size() noexcept { return N; }
    static constexpr bool empty() noexcept { return false; }

    T* data() noexcept { return storage; }
    const T* data() const noexcept { return storage; }

    T& operator[](usize index) noexcept {
        if constexpr (kBoundsChecks) {
            if (index >= N) {
                FTL_SF_DETAIL_BOUNDS_FAILURE("CONT-32",
                    "Array index out of range.", "Индекс Array вне диапазона.");
                return detail::OutOfBoundsSink<T>();
            }
        }
        return storage[index];
    }

    const T& operator[](usize index) const noexcept {
        if constexpr (kBoundsChecks) {
            if (index >= N) {
                FTL_SF_DETAIL_BOUNDS_FAILURE("CONT-32R",
                    "Array index out of range.", "Индекс Array вне диапазона.");
                return detail::OutOfBoundsConstSink<T>();
            }
        }
        return storage[index];
    }

    T* at(usize index) noexcept {
        if (index >= N) {
            FTL_SF_DETAIL_REPORT_OUT_OF_RANGE("CONT-33", "at() bounds",
                "Array index out of range; returning nullptr.",
                "Индекс Array вне диапазона; возвращён nullptr.",
                "Check at() result for nullptr; bounds are [0, N).",
                "Проверь результат at() на nullptr; границы [0, N).");
            return nullptr;
        }
        return storage + index;
    }

    const T* at(usize index) const noexcept {
        if (index >= N) {
            FTL_SF_DETAIL_REPORT_OUT_OF_RANGE("CONT-33", "at() bounds",
                "Array index out of range; returning nullptr.",
                "Индекс Array вне диапазона; возвращён nullptr.",
                "Check at() result for nullptr; bounds are [0, N).",
                "Проверь результат at() на nullptr; границы [0, N).");
            return nullptr;
        }
        return storage + index;
    }

    T& front() noexcept { return (*this)[0]; }
    const T& front() const noexcept { return (*this)[0]; }
    T& back() noexcept { return (*this)[N - 1]; }
    const T& back() const noexcept { return (*this)[N - 1]; }

    T* begin() noexcept { return storage; }
    const T* begin() const noexcept { return storage; }
    T* end() noexcept { return storage + N; }
    const T* end() const noexcept { return storage + N; }

    void fill(const T& value) noexcept {
        for (usize i = 0; i < N; ++i) {
            storage[i] = value;
        }
    }

private:
    T storage[N];
};
template <typename T, usize N>
struct IsSfContainer<Array<T, N>> : ftl::TrueType {};

template <typename T, usize N>
using array = Array<T, N>;

} // namespace ftl::sf
