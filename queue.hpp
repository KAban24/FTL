#pragma once

// Queue<T> FIFO over Deque.
// Queue<T> FIFO поверх Deque.

#include "deque.hpp"

namespace ftl::sf {
template <typename T>
class Queue {
public:
    SF_STATIC_REQUIRE(!ftl::IsReference<T>::value && !ftl::IsVoid<T>::value,
        "CONT-42",
        "Queue value type must be an object type (no references/void).",
        "Тип значения Queue должен быть объектным (не ссылка и не void).");

    Queue() noexcept = default;
    Queue(const Queue&) noexcept = default;
    Queue(Queue&&) noexcept = default;
    Queue& operator=(const Queue&) noexcept = default;
    Queue& operator=(Queue&&) noexcept = default;
    ~Queue() noexcept = default;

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
    bool pop() noexcept { return data_.pop_front(); }

    T& front() noexcept { return data_.front(); }
    const T& front() const noexcept { return data_.front(); }
    T& back() noexcept { return data_.back(); }
    const T& back() const noexcept { return data_.back(); }

    T* at(usize index) noexcept { return data_.at(index); }
    const T* at(usize index) const noexcept { return data_.at(index); }

    void clear() noexcept { data_.clear(); }
    bool reserve(usize capacity) noexcept { return data_.reserve(capacity); }

private:
    Deque<T> data_;
};
template <typename T>
struct IsSfContainer<Queue<T>> : ftl::TrueType {};

} // namespace ftl::sf
