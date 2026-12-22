#pragma once

// Release core ring-buffer deque with raw unchecked indexing.
// Базовый кольцевой дек с неотмеченной индексацией.

#include "../types.hpp"
#include "../traits.hpp"
#include "../utility.hpp"
#include "../placement.hpp"
#include "container_detail.hpp"

namespace ftl {

template <typename T>
class deque {
public:
    static_assert(!ftl::IsReference<T>::value && !ftl::IsVoid<T>::value,
                  "deque value type must be an object type");

    using ValueType = T;
    using SizeType = Size;

    deque() noexcept = default;

    deque(const deque& other) noexcept {
        other.DebugTouch("copy");
        (void)CopyFrom(other);
    }

    deque(deque&& other) noexcept
        : data_(other.data_),
          capacity_(other.capacity_),
          head_(other.head_),
          size_(other.size_) {
        other.data_ = nullptr;
        other.capacity_ = 0;
        other.head_ = 0;
        other.size_ = 0;
        FTL_CORE_DEBUG_TAKE(other);
    }

    ~deque() noexcept {
        DebugTouch("destroy");
        Release();
    }

    deque& operator=(const deque& other) noexcept {
        DebugTouch("copy assign");
        if (this == &other) {
            return *this;
        }
        other.DebugTouch("copy assign");
        deque copy;
        if (!copy.CopyFrom(other)) {
            return *this;
        }
        swap(copy);
        FTL_CORE_DEBUG_TAKE(copy);
        FTL_CORE_DEBUG_CLAIM();
        return *this;
    }

    deque& operator=(deque&& other) noexcept {
        DebugTouch("move assign");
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
        FTL_CORE_DEBUG_TAKE(other);
        FTL_CORE_DEBUG_CLAIM();
        return *this;
    }

#ifndef NDEBUG
    void DebugDetachOwner() noexcept { FTL_CORE_DEBUG_FORGET(); }
#endif

    Size size() const noexcept { DebugTouch("size"); return size_; }
    Size capacity() const noexcept { DebugTouch("capacity"); return capacity_; }
    bool empty() const noexcept { DebugTouch("empty"); return size_ == 0; }

    void clear() noexcept {
        DebugTouch("clear");
        if constexpr (!ftl::IsTriviallyDestructibleV<T>) {
            for (Size i = 0; i < size_; ++i) {
                data_[Physical(i)].~T();
            }
        }
        head_ = 0;
        size_ = 0;
    }

    bool reserve(Size newCapacity) noexcept {
        DebugTouch("reserve");
        if (newCapacity <= capacity_) {
            return true;
        }
        const Size rounded = core_detail::NextPowerOfTwo(newCapacity, 8);
        if (rounded == 0 || rounded > kInvalidIndex / sizeof(T)) {
            return false;
        }
        T* newData = core_detail::AllocStorage<T>(rounded);
        if (newData == nullptr) {
            return false;
        }
        const Size oldSize = size_;
        if constexpr (ftl::IsTriviallyCopyableV<T>) {
            if (oldSize != 0) {
                const Size first = capacity_ - head_;
                const Size n1 = oldSize < first ? oldSize : first;
                ftl::mem::Copy(newData, data_ + head_, n1 * sizeof(T));
                if (oldSize > n1) {
                    ftl::mem::Copy(newData + n1, data_,
                                   (oldSize - n1) * sizeof(T));
                }
            }
        } else {
            for (Size i = 0; i < oldSize; ++i) {
                ::new (ftl::Place, static_cast<void*>(newData + i))
                    T(ftl::Move(data_[Physical(i)]));
            }
        }
        ClearAndFreeBuffer();
        data_ = newData;
        capacity_ = rounded;
        head_ = 0;
        size_ = oldSize;
        return true;
    }

    bool push_back(const T& value) noexcept {
        DebugTouch("push_back");
        if (size_ == capacity_) {
            T temporary(value);
            if (!GrowForOne()) {
                return false;
            }
            ::new (ftl::Place, static_cast<void*>(data_ + Physical(size_)))
                T(ftl::Move(temporary));
            ++size_;
            return true;
        }
        ::new (ftl::Place, static_cast<void*>(data_ + Physical(size_)))
            T(value);
        ++size_;
        return true;
    }

    bool push_back(T&& value) noexcept {
        DebugTouch("push_back");
        if (size_ == capacity_) {
            T temporary(ftl::Move(value));
            if (!GrowForOne()) {
                return false;
            }
            ::new (ftl::Place, static_cast<void*>(data_ + Physical(size_)))
                T(ftl::Move(temporary));
            ++size_;
            return true;
        }
        ::new (ftl::Place, static_cast<void*>(data_ + Physical(size_)))
            T(ftl::Move(value));
        ++size_;
        return true;
    }

    bool push_front(const T& value) noexcept {
        DebugTouch("push_front");
        if (size_ == capacity_) {
            T temporary(value);
            if (!GrowForOne()) {
                return false;
            }
            const Size slot = capacity_ - 1;
            ::new (ftl::Place, static_cast<void*>(data_ + slot))
                T(ftl::Move(temporary));
            head_ = slot;
            ++size_;
            return true;
        }
        const Size slot = head_ == 0 ? capacity_ - 1 : head_ - 1;
        ::new (ftl::Place, static_cast<void*>(data_ + slot)) T(value);
        head_ = slot;
        ++size_;
        return true;
    }

    bool push_front(T&& value) noexcept {
        DebugTouch("push_front");
        if (size_ == capacity_) {
            T temporary(ftl::Move(value));
            if (!GrowForOne()) {
                return false;
            }
            const Size slot = capacity_ - 1;
            ::new (ftl::Place, static_cast<void*>(data_ + slot))
                T(ftl::Move(temporary));
            head_ = slot;
            ++size_;
            return true;
        }
        const Size slot = head_ == 0 ? capacity_ - 1 : head_ - 1;
        ::new (ftl::Place, static_cast<void*>(data_ + slot))
            T(ftl::Move(value));
        head_ = slot;
        ++size_;
        return true;
    }

    template <typename... Args>
    bool emplace_back(Args&&... args) noexcept {
        DebugTouch("emplace_back");
        if (size_ == capacity_) {
            // Stage first so references to owned elements survive growth.
            // Сначала создаём элемент, чтобы ссылки на свои элементы пережили рост.
            alignas(T) unsigned char temporary[sizeof(T)];
            T* staged = ::new (ftl::Place, static_cast<void*>(temporary))
                T(ftl::Forward<Args>(args)...);
            if (!GrowForOne()) {
                staged->~T();
                return false;
            }
            ::new (ftl::Place, static_cast<void*>(data_ + Physical(size_)))
                T(ftl::Move(*staged));
            staged->~T();
            ++size_;
            return true;
        }
        ::new (ftl::Place, static_cast<void*>(data_ + Physical(size_)))
            T(ftl::Forward<Args>(args)...);
        ++size_;
        return true;
    }

    bool pop_back() noexcept {
        DebugTouch("pop_back");
        if (size_ == 0) {
            return false;
        }
        if constexpr (!ftl::IsTriviallyDestructibleV<T>) {
            data_[Physical(size_ - 1)].~T();
        }
        --size_;
        if (size_ == 0) {
            head_ = 0;
        }
        return true;
    }

    bool pop_front() noexcept {
        DebugTouch("pop_front");
        if (size_ == 0) {
            return false;
        }
        if constexpr (!ftl::IsTriviallyDestructibleV<T>) {
            data_[head_].~T();
        }
        head_ = (head_ + 1) & (capacity_ - 1);
        --size_;
        if (size_ == 0) {
            head_ = 0;
        }
        return true;
    }

    T& operator[](Size index) noexcept {
        DebugTouch("operator[]");
        return data_[Physical(index)];
    }
    const T& operator[](Size index) const noexcept {
        DebugTouch("operator[]");
        return data_[Physical(index)];
    }

    T* at(Size index) noexcept {
        DebugTouch("at");
        return index >= size_ ? nullptr : data_ + Physical(index);
    }

    const T* at(Size index) const noexcept {
        DebugTouch("at");
        return index >= size_ ? nullptr : data_ + Physical(index);
    }

    T& front() noexcept { return (*this)[0]; }
    const T& front() const noexcept { return (*this)[0]; }
    T& back() noexcept { return (*this)[size_ - 1]; }
    const T& back() const noexcept { return (*this)[size_ - 1]; }

    void swap(deque& other) noexcept {
        DebugTouch("swap");
        other.DebugTouch("swap");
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
        FTL_CORE_DEBUG_SWAP(other);
    }

private:
    void DebugTouch(const char* operation) const noexcept {
        FTL_CORE_DEBUG_TOUCH(Deque, operation);
    }

    Size Physical(Size logicalIndex) const noexcept {
        return (head_ + logicalIndex) & (capacity_ - 1);
    }

    bool CopyFrom(const deque& other) noexcept {
        clear();
        if (other.size_ == 0) {
            return true;
        }
        if (capacity_ < other.size_ && !reserve(other.size_)) {
            return false;
        }
        head_ = 0;
        if constexpr (ftl::IsTriviallyCopyableV<T>) {
            const Size first = other.capacity_ - other.head_;
            const Size n1 = other.size_ < first ? other.size_ : first;
            ftl::mem::Copy(data_, other.data_ + other.head_, n1 * sizeof(T));
            if (other.size_ > n1) {
                ftl::mem::Copy(data_ + n1, other.data_,
                               (other.size_ - n1) * sizeof(T));
            }
            size_ = other.size_;
        } else {
            for (Size i = 0; i < other.size_; ++i) {
                ::new (ftl::Place, static_cast<void*>(data_ + i)) T(other[i]);
                ++size_;
            }
        }
        return true;
    }

    bool GrowForOne() noexcept {
        if (capacity_ == 0) {
            return reserve(8);
        }
        if (capacity_ > kInvalidIndex / 2) {
            return false;
        }
        return reserve(capacity_ * 2);
    }

    void ClearAndFreeBuffer() noexcept {
        if constexpr (!ftl::IsTriviallyDestructibleV<T>) {
            for (Size i = 0; i < size_; ++i) {
                data_[Physical(i)].~T();
            }
        }
        if (data_ != nullptr) {
            core_detail::FreeStorage(data_);
        }
        data_ = nullptr;
        capacity_ = 0;
        head_ = 0;
        size_ = 0;
    }

    void Release() noexcept { ClearAndFreeBuffer(); }

    T* data_ = nullptr;
    Size capacity_ = 0;
    Size head_ = 0;
    Size size_ = 0;
    FTL_CORE_DEBUG_OWNER_FIELD
};

} // namespace ftl
