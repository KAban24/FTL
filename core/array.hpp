#pragma once

// Release core fixed-size array with raw unchecked indexing.
// Базовый массив фиксированного размера с неотмеченной индексацией.

#include "../types.hpp"
#include "../traits.hpp"

namespace ftl {

template <typename T, Size N>
class array {
public:
    static_assert(!ftl::IsReference<T>::value && !ftl::IsVoid<T>::value,
                  "array value type must be an object type");
    static_assert(N > 0, "array size N must be greater than zero");

    using ValueType = T;
    using SizeType = Size;
    using Iterator = T*;
    using ConstIterator = const T*;

    array() noexcept = default;
    array(const array&) noexcept = default;
    array(array&&) noexcept = default;
    array& operator=(const array&) noexcept = default;
    array& operator=(array&&) noexcept = default;
    ~array() noexcept = default;

    static constexpr Size size() noexcept { return N; }
    static constexpr bool empty() noexcept { return false; }

    T* data() noexcept { return data_; }
    const T* data() const noexcept { return data_; }

    T& operator[](Size index) noexcept { return data_[index]; }
    const T& operator[](Size index) const noexcept { return data_[index]; }

    T* at(Size index) noexcept {
        return index >= N ? nullptr : data_ + index;
    }

    const T* at(Size index) const noexcept {
        return index >= N ? nullptr : data_ + index;
    }

    T& front() noexcept { return (*this)[0]; }
    const T& front() const noexcept { return (*this)[0]; }
    T& back() noexcept { return (*this)[N - 1]; }
    const T& back() const noexcept { return (*this)[N - 1]; }

    T* begin() noexcept { return data_; }
    const T* begin() const noexcept { return data_; }
    T* end() noexcept { return data_ + N; }
    const T* end() const noexcept { return data_ + N; }

    void fill(const T& value) noexcept {
        for (Size i = 0; i < N; ++i) {
            data_[i] = value;
        }
    }

private:
    T data_[N];
};

} // namespace ftl
