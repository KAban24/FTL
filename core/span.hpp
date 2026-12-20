#pragma once

// Release core non-owning span with raw unchecked indexing.
// Базовый невладеющий span с неотмеченной индексацией.

#include "../types.hpp"
#include "../traits.hpp"

namespace ftl {

template <typename T>
class span {
public:
    static_assert(!ftl::IsReference<T>::value &&
                      !ftl::IsVoid<typename ftl::RemoveConst<T>::Type>::value,
                  "span element type must be a non-void object type");

    using ElementType = T;
    using ValueType = typename ftl::RemoveConst<T>::Type;
    using Iterator = T*;
    using ConstIterator = const T*;

    constexpr span() noexcept : data_(nullptr), size_(0) {}
    constexpr span(T* data, Size size) noexcept : data_(data), size_(size) {}

    constexpr T* data() const noexcept { return data_; }
    constexpr Size size() const noexcept { return size_; }
    constexpr bool empty() const noexcept { return size_ == 0; }

    T& operator[](Size index) const noexcept { return data_[index]; }

    T* at(Size index) const noexcept {
        return index >= size_ ? nullptr : data_ + index;
    }

    T& front() const noexcept { return (*this)[0]; }
    T& back() const noexcept { return (*this)[size_ - 1]; }

    T* begin() const noexcept { return data_; }
    T* end() const noexcept {
        return size_ == 0 ? data_ : data_ + size_;
    }

    span<T> subspan(Size offset, Size count = static_cast<Size>(-1)) const noexcept {
        if (offset > size_) {
            return span<T>();
        }
        const Size available = size_ - offset;
        const Size actual = count < available ? count : available;
        if (actual == 0) {
            return span<T>();
        }
        return span<T>(data_ + offset, actual);
    }

private:
    T* data_;
    Size size_;
};

template <typename T>
using constSpan = span<const T>;

} // namespace ftl
