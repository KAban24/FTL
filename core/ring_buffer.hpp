#pragma once

// Release core fixed-capacity ring buffer.
// Базовый кольцевой буфер фиксированной ёмкости.

#include "../types.hpp"
#include "../traits.hpp"
#include "../utility.hpp"
#include "../placement.hpp"
#include "container_detail.hpp"

namespace ftl {

template <typename T>
class ringBuffer {
public:
    static_assert(!ftl::IsReference<T>::value && !ftl::IsVoid<T>::value,
                  "ringBuffer value type must be an object type");

    explicit ringBuffer(Size capacity = 0) noexcept {
        if (capacity != 0) {
            T* storage = core_detail::AllocStorage<T>(capacity);
            if (storage != nullptr) {
                data_ = storage;
                capacity_ = capacity;
            }
        }
    }

    ringBuffer(const ringBuffer& other) noexcept {
        (void)CopyFrom(other);
    }

    ringBuffer(ringBuffer&& other) noexcept
        : data_(other.data_),
          capacity_(other.capacity_),
          head_(other.head_),
          size_(other.size_) {
        other.data_ = nullptr;
        other.capacity_ = 0;
        other.head_ = 0;
        other.size_ = 0;
    }

    ~ringBuffer() noexcept { Release(); }

    ringBuffer& operator=(const ringBuffer& other) noexcept {
        if (this == &other) {
            return *this;
        }
        ringBuffer copy;
        if (!copy.CopyFrom(other)) {
            return *this;
        }
        swap(copy);
        return *this;
    }

    ringBuffer& operator=(ringBuffer&& other) noexcept {
        if (this == &other) {
            return *this;
        }
        Release();
        data_ = other.data_;
        capacity_ = other.capacity_;
        head_ = other.head_;
        size_ = other.size_;
        other.data_ = nullptr;
        other.capacity_ = 0;
        other.head_ = 0;
        other.size_ = 0;
        return *this;
    }

    Size size() const noexcept { return size_; }
    Size capacity() const noexcept { return capacity_; }
    bool empty() const noexcept { return size_ == 0; }
    bool full() const noexcept {
        return capacity_ != 0 && size_ == capacity_;
    }

    bool try_push(const T& value) noexcept {
        if (capacity_ == 0 || size_ == capacity_) {
            return false;
        }
        const Size slot = (head_ + size_) % capacity_;
        ::new (ftl::Place, static_cast<void*>(data_ + slot)) T(value);
        ++size_;
        return true;
    }

    bool try_push(T&& value) noexcept {
        if (capacity_ == 0 || size_ == capacity_) {
            return false;
        }
        const Size slot = (head_ + size_) % capacity_;
        ::new (ftl::Place, static_cast<void*>(data_ + slot))
            T(ftl::Move(value));
        ++size_;
        return true;
    }

    bool push_overwrite(const T& value) noexcept {
        if (capacity_ == 0) {
            return false;
        }
        if (size_ < capacity_) {
            return try_push(value);
        }
        T temporary(value);
        data_[head_].~T();
        ::new (ftl::Place, static_cast<void*>(data_ + head_))
            T(ftl::Move(temporary));
        head_ = (head_ + 1) % capacity_;
        return true;
    }

    bool push_overwrite(T&& value) noexcept {
        if (capacity_ == 0) {
            return false;
        }
        if (size_ < capacity_) {
            return try_push(ftl::Move(value));
        }
        T temporary(ftl::Move(value));
        data_[head_].~T();
        ::new (ftl::Place, static_cast<void*>(data_ + head_))
            T(ftl::Move(temporary));
        head_ = (head_ + 1) % capacity_;
        return true;
    }

    bool pop() noexcept {
        if (size_ == 0) {
            return false;
        }
        data_[head_].~T();
        head_ = (head_ + 1) % capacity_;
        --size_;
        if (size_ == 0) {
            head_ = 0;
        }
        return true;
    }

    bool try_pop(T& out) noexcept {
        if (size_ == 0) {
            return false;
        }
        out = ftl::Move(data_[head_]);
        data_[head_].~T();
        head_ = (head_ + 1) % capacity_;
        --size_;
        if (size_ == 0) {
            head_ = 0;
        }
        return true;
    }

    T* front() noexcept {
        return size_ == 0 ? nullptr : data_ + head_;
    }

    const T* front() const noexcept {
        return size_ == 0 ? nullptr : data_ + head_;
    }

    T* back() noexcept {
        if (size_ == 0) {
            return nullptr;
        }
        return data_ + ((head_ + size_ - 1) % capacity_);
    }

    const T* back() const noexcept {
        if (size_ == 0) {
            return nullptr;
        }
        return data_ + ((head_ + size_ - 1) % capacity_);
    }

    void clear() noexcept {
        for (Size i = 0; i < size_; ++i) {
            const Size slot = (head_ + i) % capacity_;
            data_[slot].~T();
        }
        head_ = 0;
        size_ = 0;
    }

    void swap(ringBuffer& other) noexcept {
        T* temporaryData = data_;
        data_ = other.data_;
        other.data_ = temporaryData;
        Size temporary = capacity_;
        capacity_ = other.capacity_;
        other.capacity_ = temporary;
        temporary = head_;
        head_ = other.head_;
        other.head_ = temporary;
        temporary = size_;
        size_ = other.size_;
        other.size_ = temporary;
    }

private:
    bool CopyFrom(const ringBuffer& other) noexcept {
        Release();
        if (other.capacity_ == 0) {
            return true;
        }
        T* storage = core_detail::AllocStorage<T>(other.capacity_);
        if (storage == nullptr) {
            return false;
        }
        data_ = storage;
        capacity_ = other.capacity_;
        head_ = 0;
        size_ = 0;
        for (Size i = 0; i < other.size_; ++i) {
            const Size sourceSlot = (other.head_ + i) % other.capacity_;
            ::new (ftl::Place, static_cast<void*>(data_ + i))
                T(other.data_[sourceSlot]);
            ++size_;
        }
        return true;
    }

    void Release() noexcept {
        if (data_ != nullptr) {
            for (Size i = 0; i < size_; ++i) {
                const Size slot = (head_ + i) % capacity_;
                data_[slot].~T();
            }
            core_detail::FreeStorage(data_);
        }
        data_ = nullptr;
        capacity_ = 0;
        head_ = 0;
        size_ = 0;
    }

    T* data_ = nullptr;
    Size capacity_ = 0;
    Size head_ = 0;
    Size size_ = 0;
};

} // namespace ftl
