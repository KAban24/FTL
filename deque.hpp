#pragma once

// Deque<T> ring-buffer double-ended queue.
// Deque<T> кольцевой дек.

#include "container_base.hpp"
#include "checks.hpp"
#include "config.hpp"
#include "diagnostics.hpp"
#include "types.hpp"

#include "placement.hpp"
#include "traits.hpp"
#include "utility.hpp"

namespace ftl::sf {
template <typename T>
class Deque {
public:
    SF_STATIC_REQUIRE(!ftl::IsReference<T>::value && !ftl::IsVoid<T>::value,
        "CONT-13",
        "Deque value type must be an object type (no references/void).",
        "Тип значения Deque должен быть объектным (не ссылка и не void).");

    using ValueType = T;
    using SizeType = usize;

    Deque() noexcept = default;

    Deque(const Deque& other) noexcept {
        other.DebugTouch("copy");
        (void)CopyFrom(other);
    }

    Deque(Deque&& other) noexcept
        : data_(other.data_),
          capacity_(other.capacity_),
          head_(other.head_),
          size_(other.size_) {
        other.data_ = nullptr;
        other.capacity_ = 0;
        other.head_ = 0;
        other.size_ = 0;
        FTL_SF_DEBUG_TAKE(other);
    }

    ~Deque() noexcept {
        DebugTouch("destroy");
        Release();
    }

    Deque& operator=(const Deque& other) noexcept {
        DebugTouch("copy assign");
        if (this == &other) {
            return *this;
        }
        other.DebugTouch("copy assign");
        Deque copy;
        if (!copy.CopyFrom(other)) {
            return *this;
        }
        swap(copy);
        FTL_SF_DEBUG_TAKE(copy);
        FTL_SF_DEBUG_CLAIM();
        return *this;
    }

    Deque& operator=(Deque&& other) noexcept {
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
        FTL_SF_DEBUG_TAKE(other);
        FTL_SF_DEBUG_CLAIM();
        return *this;
    }

#ifndef NDEBUG
    void DebugDetachOwner() noexcept { FTL_SF_DEBUG_FORGET(); }
#endif

    usize size() const noexcept { DebugTouch("size"); return size_; }
    usize capacity() const noexcept { DebugTouch("capacity"); return capacity_; }
    bool empty() const noexcept { DebugTouch("empty"); return size_ == 0; }

    void clear() noexcept {
        DebugTouch("clear");
        for (usize i = 0; i < size_; ++i) {
            const usize slot = Physical(i);
            data_[slot].~T();
            detail::PoisonMemory(data_ + slot, sizeof(T));
        }
        head_ = 0;
        size_ = 0;
    }

    bool reserve(usize newCapacity) noexcept {
        DebugTouch("reserve");
        if (newCapacity <= capacity_) {
            return true;
        }
        usize rounded = detail::NextPowerOfTwo(newCapacity, 8);
        if (rounded == 0) {
            FTL_SF_DETAIL_REPORT_OVERFLOW("CONT-14",
                "Deque reserve size overflow.",
                "Переполнение размера reserve у Deque.");
            return false;
        }
        if (rounded > kInvalidIndex / sizeof(T)) {
            FTL_SF_DETAIL_REPORT_OVERFLOW("CONT-14",
                "Deque reserve size overflow.",
                "Переполнение размера reserve у Deque.");
            return false;
        }
        T* newData = detail::AllocStorage<T>(rounded);
        if (newData == nullptr) {
            return false;
        }
        const usize oldSize = size_;
        for (usize i = 0; i < oldSize; ++i) {
            ::new (ftl::Place, static_cast<void*>(newData + i))
                T(ftl::Move(data_[Physical(i)]));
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
        ::new (ftl::Place, static_cast<void*>(data_ + Physical(size_))) T(value);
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
        ::new (ftl::Place, static_cast<void*>(data_ + Physical(size_))) T(ftl::Move(value));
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
            const usize slot = capacity_ - 1;
            ::new (ftl::Place, static_cast<void*>(data_ + slot)) T(ftl::Move(temporary));
            head_ = slot;
            ++size_;
            return true;
        }
        const usize slot = head_ == 0 ? capacity_ - 1 : head_ - 1;
        ::new (ftl::Place, static_cast<void*>(data_ + slot)) T(value);
        head_ = slot;
        ++size_;
        return true;
    }

    template <typename... Args>
    bool emplace_back(Args&&... args) noexcept {
        DebugTouch("emplace_back");
        if (size_ == capacity_) {
            // Stage before growth to keep self-references in args valid.
            // Создаём элемент до роста, чтобы ссылки на свои элементы были живы.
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

    bool push_front(T&& value) noexcept {
        DebugTouch("push_front");
        if (size_ == capacity_) {
            T temporary(ftl::Move(value));
            if (!GrowForOne()) {
                return false;
            }
            const usize slot = capacity_ - 1;
            ::new (ftl::Place, static_cast<void*>(data_ + slot)) T(ftl::Move(temporary));
            head_ = slot;
            ++size_;
            return true;
        }
        const usize slot = head_ == 0 ? capacity_ - 1 : head_ - 1;
        ::new (ftl::Place, static_cast<void*>(data_ + slot)) T(ftl::Move(value));
        head_ = slot;
        ++size_;
        return true;
    }

    bool pop_back() noexcept {
        DebugTouch("pop_back");
        if (size_ == 0) {
            return false;
        }
        const usize slot = Physical(size_ - 1);
        data_[slot].~T();
        detail::PoisonMemory(data_ + slot, sizeof(T));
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
        const usize slot = head_;
        data_[slot].~T();
        detail::PoisonMemory(data_ + slot, sizeof(T));
        head_ = (head_ + 1) & (capacity_ - 1);
        --size_;
        if (size_ == 0) {
            head_ = 0;
        }
        return true;
    }

    T& operator[](usize index) noexcept {
        DebugTouch("operator[]");
        if constexpr (kBoundsChecks) {
            if (index >= size_) {
                FTL_SF_DETAIL_BOUNDS_FAILURE("CONT-15",
                    "Deque index out of range.", "Индекс Deque вне диапазона.");
                return detail::OutOfBoundsSink<T>();
            }
        }
        return data_[Physical(index)];
    }

    const T& operator[](usize index) const noexcept {
        DebugTouch("operator[]");
        if constexpr (kBoundsChecks) {
            if (index >= size_) {
                FTL_SF_DETAIL_BOUNDS_FAILURE("CONT-15R",
                    "Deque index out of range.", "Индекс Deque вне диапазона.");
                return detail::OutOfBoundsConstSink<T>();
            }
        }
        return data_[Physical(index)];
    }

    T* at(usize index) noexcept {
        DebugTouch("at");
        if (index >= size_) {
            FTL_SF_DETAIL_REPORT_OUT_OF_RANGE("CONT-16", "at() bounds",
                "Deque index out of range; returning nullptr.",
                "Индекс Deque вне диапазона; возвращён nullptr.",
                "Check at() result for nullptr; bounds are [0, size()).",
                "Проверь результат at() на nullptr; границы [0, size()).");
            return nullptr;
        }
        return data_ + Physical(index);
    }

    const T* at(usize index) const noexcept {
        DebugTouch("at");
        if (index >= size_) {
            FTL_SF_DETAIL_REPORT_OUT_OF_RANGE("CONT-16", "at() bounds",
                "Deque index out of range; returning nullptr.",
                "Индекс Deque вне диапазона; возвращён nullptr.",
                "Check at() result for nullptr; bounds are [0, size()).",
                "Проверь результат at() на nullptr; границы [0, size()).");
            return nullptr;
        }
        return data_ + Physical(index);
    }

    T& front() noexcept { return (*this)[0]; }
    const T& front() const noexcept { return (*this)[0]; }
    T& back() noexcept { return (*this)[size_ - 1]; }
    const T& back() const noexcept { return (*this)[size_ - 1]; }

    bool Validate() const noexcept {
        DebugTouch("Validate");
        if (size_ > capacity_) {
            return false;
        }
        if (capacity_ == 0) {
            return data_ == nullptr && size_ == 0 && head_ == 0;
        }
        if (data_ == nullptr || (capacity_ & (capacity_ - 1)) != 0) {
            return false;
        }
        return head_ < capacity_;
    }

    void swap(Deque& other) noexcept {
        DebugTouch("swap");
        other.DebugTouch("swap");
        T* temporaryData = data_;
        data_ = other.data_;
        other.data_ = temporaryData;
        usize temporary = capacity_;
        capacity_ = other.capacity_;
        other.capacity_ = temporary;
        temporary = head_;
        head_ = other.head_;
        other.head_ = temporary;
        temporary = size_;
        size_ = other.size_;
        other.size_ = temporary;
        FTL_SF_DEBUG_SWAP(other);
    }

private:
    void DebugTouch(const char* operation) const noexcept {
        FTL_SF_DEBUG_TOUCH(Deque, operation);
    }

    usize Physical(usize logicalIndex) const noexcept {
        return (head_ + logicalIndex) & (capacity_ - 1);
    }

    bool CopyFrom(const Deque& other) noexcept {
        clear();
        if (other.size_ == 0) {
            return true;
        }
        if (capacity_ < other.size_ && !reserve(other.size_)) {
            return false;
        }
        head_ = 0;
        for (usize i = 0; i < other.size_; ++i) {
            ::new (ftl::Place, static_cast<void*>(data_ + i)) T(other[i]);
            ++size_;
        }
        return true;
    }

    bool GrowForOne() noexcept {
        if (capacity_ == 0) {
            return reserve(8);
        }
        if (capacity_ > kInvalidIndex / 2) {
            FTL_SF_DETAIL_REPORT_OVERFLOW("CONT-17",
                "Deque growth capacity overflow.",
                "Переполнение ёмкости при росте Deque.");
            return false;
        }
        return reserve(capacity_ * 2);
    }

    void ClearAndFreeBuffer() noexcept {
        for (usize i = 0; i < size_; ++i) {
            const usize slot = Physical(i);
            data_[slot].~T();
            detail::PoisonMemory(data_ + slot, sizeof(T));
        }
        if (data_ != nullptr) {
            detail::PoisonMemory(data_, capacity_ * sizeof(T));
            FreeArray(data_);
        }
        data_ = nullptr;
        capacity_ = 0;
        head_ = 0;
        size_ = 0;
    }

    void Release() noexcept { ClearAndFreeBuffer(); }

    T* data_ = nullptr;
    usize capacity_ = 0;
    usize head_ = 0;
    usize size_ = 0;
    FTL_SF_DEBUG_OWNER_FIELD
};
template <typename T>
struct IsSfContainer<Deque<T>> : ftl::TrueType {};

template <typename T>
using deque = Deque<T>;

} // namespace ftl::sf
