#pragma once

// Release core dynamic array backed by ftl::mt allocator.
// Базовый динамический массив на аллокаторе ftl::mt.

#include "../types.hpp"
#include "../traits.hpp"
#include "../utility.hpp"
#include "../placement.hpp"
#include "container_detail.hpp"

namespace ftl {

template <typename T>
class vector {
public:
    static_assert(!ftl::IsReference<T>::value && !ftl::IsVoid<T>::value,
                  "vector value type must be an object type");

    using ValueType = T;
    using SizeType = Size;
    using Iterator = T*;
    using ConstIterator = const T*;

    vector() noexcept = default;

    explicit vector(Size initialCapacity) noexcept {
        (void)reserve(initialCapacity);
    }

    vector(const vector& other) noexcept {
        other.DebugTouch("copy");
        (void)CopyFrom(other);
    }

    vector(vector&& other) noexcept
        : data_(other.data_), size_(other.size_), capacity_(other.capacity_) {
        other.data_ = nullptr;
        other.size_ = 0;
        other.capacity_ = 0;
        FTL_CORE_DEBUG_TAKE(other);
    }

    ~vector() noexcept {
        DebugTouch("destroy");
        Release();
    }

    vector& operator=(const vector& other) noexcept {
        DebugTouch("copy assign");
        if (this == &other) {
            return *this;
        }
        other.DebugTouch("copy assign");
        vector copy;
        if (!copy.CopyFrom(other)) {
            return *this;
        }
        swap(copy);
        FTL_CORE_DEBUG_TAKE(copy);
        FTL_CORE_DEBUG_CLAIM();
        return *this;
    }

    vector& operator=(vector&& other) noexcept {
        DebugTouch("move assign");
        if (this == &other) {
            return *this;
        }
        Release();
        data_ = other.data_;
        size_ = other.size_;
        capacity_ = other.capacity_;
        other.data_ = nullptr;
        other.size_ = 0;
        other.capacity_ = 0;
        FTL_CORE_DEBUG_TAKE(other);
        FTL_CORE_DEBUG_CLAIM();
        return *this;
    }

#ifndef NDEBUG
    // Detaches debug owner tracking when wrapped by synchronized wrappers.
    // Отключает отслеживание владельца при обёртке в синхронизированные обёртки.
    void DebugDetachOwner() noexcept { FTL_CORE_DEBUG_FORGET(); }
#endif

    Size size() const noexcept { DebugTouch("size"); return size_; }
    Size capacity() const noexcept { DebugTouch("capacity"); return capacity_; }
    bool empty() const noexcept { DebugTouch("empty"); return size_ == 0; }

    T* data() noexcept { DebugTouch("data"); return data_; }
    const T* data() const noexcept { DebugTouch("data"); return data_; }

    void clear() noexcept {
        DebugTouch("clear");
        DestroyRange(0, size_);
        size_ = 0;
    }

    // Returns false without changing the vector on overflow or OOM.
    // Возвращает false без изменения вектора при переполнении или OOM.
    bool reserve(Size newCapacity) noexcept {
        DebugTouch("reserve");
        if (newCapacity <= capacity_) {
            return true;
        }
        if (newCapacity > kInvalidIndex / sizeof(T)) {
            return false;
        }
        T* newData = core_detail::AllocStorage<T>(newCapacity);
        if (newData == nullptr) {
            return false;
        }
        for (Size i = 0; i < size_; ++i) {
            ::new (ftl::Place, static_cast<void*>(newData + i))
                T(ftl::Move(data_[i]));
        }
        DestroyRange(0, size_);
        if (data_ != nullptr) {
            core_detail::FreeStorage(data_);
        }
        data_ = newData;
        capacity_ = newCapacity;
        return true;
    }

    bool push_back(const T& value) noexcept {
        DebugTouch("push_back");
        if (size_ == capacity_) {
            T temporary(value);
            if (!GrowForOne()) {
                return false;
            }
            ::new (ftl::Place, static_cast<void*>(data_ + size_))
                T(ftl::Move(temporary));
            ++size_;
            return true;
        }
        ::new (ftl::Place, static_cast<void*>(data_ + size_)) T(value);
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
            ::new (ftl::Place, static_cast<void*>(data_ + size_))
                T(ftl::Move(temporary));
            ++size_;
            return true;
        }
        ::new (ftl::Place, static_cast<void*>(data_ + size_))
            T(ftl::Move(value));
        ++size_;
        return true;
    }

    template <typename... Args>
    bool emplace_back(Args&&... args) noexcept {
        DebugTouch("emplace_back");
        if (size_ == capacity_) {
            // Stage first so references to owned elements survive reallocation.
            // Сначала создаём элемент, чтобы ссылки на свои элементы пережили рост.
            alignas(T) unsigned char temporary[sizeof(T)];
            T* staged = ::new (ftl::Place, static_cast<void*>(temporary))
                T(ftl::Forward<Args>(args)...);
            if (!GrowForOne()) {
                staged->~T();
                return false;
            }
            ::new (ftl::Place, static_cast<void*>(data_ + size_))
                T(ftl::Move(*staged));
            staged->~T();
            ++size_;
            return true;
        }
        ::new (ftl::Place, static_cast<void*>(data_ + size_))
            T(ftl::Forward<Args>(args)...);
        ++size_;
        return true;
    }

    bool pop_back() noexcept {
        DebugTouch("pop_back");
        if (size_ == 0) {
            return false;
        }
        data_[size_ - 1].~T();
        --size_;
        return true;
    }

    bool resize(Size newSize) noexcept {
        DebugTouch("resize");
        if (newSize < size_) {
            DestroyRange(newSize, size_);
            size_ = newSize;
            return true;
        }
        if (newSize > size_) {
            if (!reserve(newSize)) {
                return false;
            }
            for (Size i = size_; i < newSize; ++i) {
                ::new (ftl::Place, static_cast<void*>(data_ + i)) T();
                ++size_;
            }
        }
        return true;
    }

    bool resize(Size newSize, const T& value) noexcept {
        DebugTouch("resize");
        if (newSize < size_) {
            DestroyRange(newSize, size_);
            size_ = newSize;
            return true;
        }
        if (newSize > size_) {
            T temporary(value);
            if (!reserve(newSize)) {
                return false;
            }
            for (Size i = size_; i < newSize; ++i) {
                ::new (ftl::Place, static_cast<void*>(data_ + i)) T(temporary);
                ++size_;
            }
        }
        return true;
    }

    bool insert(Size index, const T& value) noexcept {
        DebugTouch("insert");
        if (index > size_) {
            return false;
        }
        T temporary(value);
        return InsertStaged(index, ftl::Move(temporary));
    }

    bool insert(Size index, T&& value) noexcept {
        DebugTouch("insert");
        if (index > size_) {
            return false;
        }
        T temporary(ftl::Move(value));
        return InsertStaged(index, ftl::Move(temporary));
    }

    bool erase(Size index) noexcept {
        DebugTouch("erase");
        if (index >= size_) {
            return false;
        }
        for (Size i = index; i + 1 < size_; ++i) {
            data_[i] = ftl::Move(data_[i + 1]);
        }
        data_[size_ - 1].~T();
        --size_;
        return true;
    }

    T& operator[](Size index) noexcept {
        DebugTouch("operator[]");
        return data_[index];
    }
    const T& operator[](Size index) const noexcept {
        DebugTouch("operator[]");
        return data_[index];
    }

    T* at(Size index) noexcept {
        DebugTouch("at");
        return index >= size_ ? nullptr : data_ + index;
    }

    const T* at(Size index) const noexcept {
        DebugTouch("at");
        return index >= size_ ? nullptr : data_ + index;
    }

    T& front() noexcept { return (*this)[0]; }
    const T& front() const noexcept { return (*this)[0]; }
    T& back() noexcept { return (*this)[size_ - 1]; }
    const T& back() const noexcept { return (*this)[size_ - 1]; }

    T* begin() noexcept { DebugTouch("begin"); return data_; }
    const T* begin() const noexcept { DebugTouch("begin"); return data_; }
    T* end() noexcept { DebugTouch("end"); return size_ == 0 ? data_ : data_ + size_; }
    const T* end() const noexcept { DebugTouch("end"); return size_ == 0 ? data_ : data_ + size_; }

    void swap(vector& other) noexcept {
        DebugTouch("swap");
        other.DebugTouch("swap");
        T* temporaryData = data_;
        data_ = other.data_;
        other.data_ = temporaryData;
        Size temporary = size_;
        size_ = other.size_;
        other.size_ = temporary;
        temporary = capacity_;
        capacity_ = other.capacity_;
        other.capacity_ = temporary;
        FTL_CORE_DEBUG_SWAP(other);
    }

private:
    void DebugTouch(const char* operation) const noexcept {
        FTL_CORE_DEBUG_TOUCH(Vector, operation);
    }

    bool InsertStaged(Size index, T&& temporary) noexcept {
        if (size_ == capacity_ && !GrowForOne()) {
            return false;
        }
        if (index == size_) {
            ::new (ftl::Place, static_cast<void*>(data_ + size_))
                T(ftl::Move(temporary));
            ++size_;
            return true;
        }
        ::new (ftl::Place, static_cast<void*>(data_ + size_))
            T(ftl::Move(data_[size_ - 1]));
        for (Size i = size_ - 1; i > index; --i) {
            data_[i] = ftl::Move(data_[i - 1]);
        }
        data_[index] = ftl::Move(temporary);
        ++size_;
        return true;
    }

    bool CopyFrom(const vector& other) noexcept {
        clear();
        if (other.size_ == 0) {
            return true;
        }
        if (capacity_ < other.size_ && !reserve(other.size_)) {
            return false;
        }
        for (Size i = 0; i < other.size_; ++i) {
            ::new (ftl::Place, static_cast<void*>(data_ + i)) T(other.data_[i]);
            ++size_;
        }
        return true;
    }

    bool GrowForOne() noexcept {
        Size newCapacity = 4;
        if (capacity_ != 0) {
            if (capacity_ > kInvalidIndex / 2) {
                return false;
            }
            newCapacity = capacity_ * 2;
        }
        if (newCapacity <= size_) {
            newCapacity = size_ + 1;
        }
        return reserve(newCapacity);
    }

    void DestroyRange(Size beginIndex, Size endIndex) noexcept {
        for (Size i = endIndex; i > beginIndex; --i) {
            data_[i - 1].~T();
        }
    }

    void Release() noexcept {
        DestroyRange(0, size_);
        size_ = 0;
        if (data_ != nullptr) {
            core_detail::FreeStorage(data_);
        }
        data_ = nullptr;
        capacity_ = 0;
    }

    T* data_ = nullptr;
    Size size_ = 0;
    Size capacity_ = 0;
    FTL_CORE_DEBUG_OWNER_FIELD
};

template <typename T>
bool operator==(const vector<T>& lhs, const vector<T>& rhs) noexcept {
    if (lhs.size() != rhs.size()) {
        return false;
    }
    for (Size i = 0; i < lhs.size(); ++i) {
        if (!(lhs[i] == rhs[i])) {
            return false;
        }
    }
    return true;
}

template <typename T>
bool operator!=(const vector<T>& lhs, const vector<T>& rhs) noexcept {
    return !(lhs == rhs);
}

} // namespace ftl
