#pragma once

// Span<T> non-owning view.
// Span<T> невладеющий взгляд на память.

#include "container_base.hpp"
#include "checks.hpp"
#include "config.hpp"
#include "diagnostics.hpp"
#include "types.hpp"

namespace ftl::sf {
template <typename T>
class Span {
public:
    SF_STATIC_REQUIRE(!ftl::IsReference<T>::value &&
                      !ftl::IsVoid<typename ftl::RemoveConst<T>::type>::value,
        "CONT-34",
        "Span element type must be a non-void object type (not a reference).",
        "Тип элемента Span должен быть объектным не-void типом (не ссылкой).");

    using ElementType = T;
    using ValueType = typename ftl::RemoveConst<T>::type;
    using Iterator = T*;
    using ConstIterator = const T*;

    constexpr Span() noexcept : data_(nullptr), size_(0) {}
    constexpr Span(T* data, usize size) noexcept : data_(data), size_(size) {}

    constexpr T* data() const noexcept { return data_; }
    constexpr usize size() const noexcept { return size_; }
    constexpr bool empty() const noexcept { return size_ == 0; }

    T& operator[](usize index) const noexcept {
        if constexpr (kBoundsChecks) {
            if (index >= size_) {
                if constexpr (ftl::IsSameV<T, typename ftl::RemoveConst<T>::type>) {
                    FTL_SF_DETAIL_BOUNDS_FAILURE("CONT-35",
                        "Span index out of range.", "Индекс Span вне диапазона.");
                    return detail::OutOfBoundsSink<T>();
                } else {
                    FTL_SF_DETAIL_BOUNDS_FAILURE("CONT-35R",
                        "Span index out of range.", "Индекс Span вне диапазона.");
                    return detail::OutOfBoundsConstSink<T>();
                }
            }
        }
        return data_[index];
    }

    T* at(usize index) const noexcept {
        if (index >= size_) {
            FTL_SF_DETAIL_REPORT_OUT_OF_RANGE("CONT-36", "at() bounds",
                "Span index out of range; returning nullptr.",
                "Индекс Span вне диапазона; возвращён nullptr.",
                "Check at() result for nullptr; bounds are [0, size()).",
                "Проверь результат at() на nullptr; границы [0, size()).");
            return nullptr;
        }
        return data_ + index;
    }

    T& front() const noexcept { return (*this)[0]; }
    T& back() const noexcept { return (*this)[size_ - 1]; }

    T* begin() const noexcept { return data_; }
    T* end() const noexcept {
        return size_ == 0 ? data_ : data_ + size_;
    }

    Span<T> subspan(usize offset, usize count = kInvalidIndex) const noexcept {
        if (offset > size_) {
            return Span<T>();
        }
        const usize available = size_ - offset;
        const usize actual = count < available ? count : available;
        if (actual == 0) {
            return Span<T>();
        }
        return Span<T>(data_ + offset, actual);
    }

private:
    T* data_;
    usize size_;
};

template <typename T>
using ConstSpan = Span<const T>;
template <typename T>
struct IsSfContainer<Span<T>> : ftl::TrueType {};

template <typename T>
using span = Span<T>;
template <typename T>
using constSpan = Span<const T>;

} // namespace ftl::sf
