#pragma once

// Stack<T> LIFO over Vector.
// Stack<T> LIFO поверх Vector.

#include "vector.hpp"

namespace ftl::sf {
template <typename T>
class Stack {
public:
    SF_STATIC_REQUIRE(!ftl::IsReference<T>::value && !ftl::IsVoid<T>::value,
        "CONT-43",
        "Stack value type must be an object type (no references/void).",
        "Тип значения Stack должен быть объектным (не ссылка и не void).");

    Stack() noexcept = default;
    Stack(const Stack&) noexcept = default;
    Stack(Stack&&) noexcept = default;
    Stack& operator=(const Stack&) noexcept = default;
    Stack& operator=(Stack&&) noexcept = default;
    ~Stack() noexcept = default;

    usize size() const noexcept { return data_.size(); }
    usize capacity() const noexcept { return data_.capacity(); }
    bool empty() const noexcept { return data_.empty(); }

    bool push(const T& value) noexcept { return data_.push_back(value); }
    bool push(T&& value) noexcept {
        return data_.push_back(ftl::Move(value));
    }
    template <typename... Args>
    bool emplace(Args&&... args) noexcept {
        return data_.emplace_back(ftl::Forward<Args>(args)...);
    }
    bool pop() noexcept { return data_.pop_back(); }

    T& top() noexcept { return data_.back(); }
    const T& top() const noexcept { return data_.back(); }

    T* at(usize index) noexcept { return data_.at(index); }
    const T* at(usize index) const noexcept { return data_.at(index); }

    void clear() noexcept { data_.clear(); }
    bool reserve(usize capacity) noexcept { return data_.reserve(capacity); }

private:
    Vector<T> data_;
};
template <typename T>
struct IsSfContainer<Stack<T>> : ftl::TrueType {};

} // namespace ftl::sf
