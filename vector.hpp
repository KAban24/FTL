#pragma once

// Vector<T> dynamic array backed by the SF allocator, plus lock-protected ftl::sf::mt::Vector.
// Vector<T> динамический массив на аллокаторе SF и потокобезопасный ftl::sf::mt::Vector.

#include "container_base.hpp"
#include "checks.hpp"
#include "config.hpp"
#include "diagnostics.hpp"
#include "mt.hpp"
#include "types.hpp"

#include "algorithms.hpp"
#include "core/span.hpp"
#include "placement.hpp"
#include "traits.hpp"
#include "utility.hpp"

#ifndef FTL_SORT_BASIC_RAW_DEFINED
#define FTL_SORT_BASIC_RAW_DEFINED
namespace ftl::sort {
template <typename T>
inline void basic(T* data, usize count) noexcept {
    ::ftl::Sort(data, count);
}

template <typename T>
inline void basic(ftl::span<T> values) noexcept {
    ::ftl::Sort(values.data(), values.size());
}
} // namespace ftl::sort
#endif

namespace ftl::sf {
template <typename T>
class Vector {
public:
    SF_STATIC_REQUIRE(!ftl::IsReference<T>::value && !ftl::IsVoid<T>::value,
        "CONT-01",
        "Vector value type must be an object type (no references/void).",
        "Тип значения Vector должен быть объектным (не ссылка и не void).");

    using ValueType = T;
    using SizeType = usize;
    using Iterator = T*;
    using ConstIterator = const T*;

    Vector() noexcept = default;

    explicit Vector(usize initialCapacity) noexcept {
        (void)reserve(initialCapacity);
    }

    Vector(const Vector& other) noexcept {
        other.DebugTouch("copy");
        (void)CopyFrom(other);
    }

    Vector(Vector&& other) noexcept
        : data_(other.data_), size_(other.size_), capacity_(other.capacity_) {
        other.data_ = nullptr;
        other.size_ = 0;
        other.capacity_ = 0;
        FTL_SF_DEBUG_TAKE(other);
    }

    ~Vector() noexcept {
        DebugTouch("destroy");
        Release();
    }

    Vector& operator=(const Vector& other) noexcept {
        DebugTouch("copy assign");
        if (this == &other) {
            return *this;
        }
        other.DebugTouch("copy assign");
        Vector copy;
        if (!copy.CopyFrom(other)) {
            return *this;
        }
        swap(copy);
        FTL_SF_DEBUG_TAKE(copy);
        FTL_SF_DEBUG_CLAIM();
        return *this;
    }

    Vector& operator=(Vector&& other) noexcept {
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

    T* data() noexcept { DebugTouch("data"); return data_; }
    const T* data() const noexcept { DebugTouch("data"); return data_; }

    void clear() noexcept {
        DebugTouch("clear");
        DestroyRange(0, size_);
        size_ = 0;
    }

    bool reserve(usize newCapacity) noexcept {
        DebugTouch("reserve");
        if (newCapacity <= capacity_) {
            return true;
        }
        if (newCapacity > kInvalidIndex / sizeof(T)) {
            FTL_SF_DETAIL_REPORT_OVERFLOW("CONT-03",
                "Vector reserve size overflow.",
                "Переполнение размера reserve у Vector.");
            return false;
        }
        T* newData = detail::AllocStorage<T>(newCapacity);
        if (newData == nullptr) {
            return false;
        }
        for (usize i = 0; i < size_; ++i) {
            ::new (ftl::Place, static_cast<void*>(newData + i))
                T(ftl::Move(data_[i]));
        }
        DestroyRange(0, size_);
        if (data_ != nullptr) {
            detail::PoisonMemory(data_, capacity_ * sizeof(T));
            FreeArray(data_);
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
            ::new (ftl::Place, static_cast<void*>(data_ + size_)) T(ftl::Move(temporary));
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
            ::new (ftl::Place, static_cast<void*>(data_ + size_)) T(ftl::Move(temporary));
            ++size_;
            return true;
        }
        ::new (ftl::Place, static_cast<void*>(data_ + size_)) T(ftl::Move(value));
        ++size_;
        return true;
    }

    template <typename... Args>
    bool emplace_back(Args&&... args) noexcept {
        DebugTouch("emplace_back");
        if (size_ == capacity_) {
            // Build the element before moving old storage so self-references
            // in args remain valid across reallocation.
            // Создаём элемент до переноса старого хранилища, чтобы ссылки на
            // собственные элементы в args не повисли при реаллокации.
            alignas(T) unsigned char temporary[sizeof(T)];
            T* staged = ::new (ftl::Place, static_cast<void*>(temporary))
                T(ftl::Forward<Args>(args)...);
            if (!GrowForOne()) {
                staged->~T();
                return false;
            }
            ::new (ftl::Place, static_cast<void*>(data_ + size_)) T(ftl::Move(*staged));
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
        DestroyAt(size_ - 1);
        --size_;
        return true;
    }

    bool resize(usize newSize) noexcept {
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
            for (usize i = size_; i < newSize; ++i) {
                ::new (ftl::Place, static_cast<void*>(data_ + i)) T();
                ++size_;
            }
        }
        return true;
    }

    bool resize(usize newSize, const T& value) noexcept {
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
            for (usize i = size_; i < newSize; ++i) {
                ::new (ftl::Place, static_cast<void*>(data_ + i)) T(temporary);
                ++size_;
            }
        }
        return true;
    }

    bool insert(usize index, const T& value) noexcept {
        DebugTouch("insert");
        if (index > size_) {
            FTL_SF_DETAIL_REPORT_OUT_OF_RANGE("CONT-04", "insert index <= size()",
                "Vector insert index out of range.",
                "Индекс insert у Vector вне диапазона.",
                "Check insert index against size() before inserting.",
                "Проверь индекс insert относительно size() перед вставкой.");
            return false;
        }
        T temporary(value);
        return InsertStaged(index, ftl::Move(temporary));
    }

    bool insert(usize index, T&& value) noexcept {
        DebugTouch("insert");
        if (index > size_) {
            FTL_SF_DETAIL_REPORT_OUT_OF_RANGE("CONT-04", "insert index <= size()",
                "Vector insert index out of range.",
                "Индекс insert у Vector вне диапазона.",
                "Check insert index against size() before inserting.",
                "Проверь индекс insert относительно size() перед вставкой.");
            return false;
        }
        T temporary(ftl::Move(value));
        return InsertStaged(index, ftl::Move(temporary));
    }

    bool erase(usize index) noexcept {
        DebugTouch("erase");
        if (index >= size_) {
            FTL_SF_DETAIL_REPORT_OUT_OF_RANGE("CONT-05", "erase index < size()",
                "Vector erase index out of range.",
                "Индекс erase у Vector вне диапазона.",
                "Check erase index against size() before erasing.",
                "Проверь индекс erase относительно size() перед удалением.");
            return false;
        }
        for (usize i = index; i + 1 < size_; ++i) {
            data_[i] = ftl::Move(data_[i + 1]);
        }
        DestroyAt(size_ - 1);
        --size_;
        return true;
    }

    T& operator[](usize index) noexcept {
        DebugTouch("operator[]");
        if constexpr (kBoundsChecks) {
            if (index >= size_) {
                FTL_SF_DETAIL_BOUNDS_FAILURE("CONT-06",
                    "Vector index out of range.", "Индекс Vector вне диапазона.");
                return detail::OutOfBoundsSink<T>();
            }
        }
        return data_[index];
    }

    const T& operator[](usize index) const noexcept {
        DebugTouch("operator[]");
        if constexpr (kBoundsChecks) {
            if (index >= size_) {
                FTL_SF_DETAIL_BOUNDS_FAILURE("CONT-06R",
                    "Vector index out of range.", "Индекс Vector вне диапазона.");
                return detail::OutOfBoundsConstSink<T>();
            }
        }
        return data_[index];
    }

    T* at(usize index) noexcept {
        DebugTouch("at");
        if (index >= size_) {
            FTL_SF_DETAIL_REPORT_OUT_OF_RANGE("CONT-07", "at() bounds",
                "Vector index out of range; returning nullptr.",
                "Индекс Vector вне диапазона; возвращён nullptr.",
                "Check at() result for nullptr; bounds are [0, size()).",
                "Проверь результат at() на nullptr; границы [0, size()).");
            return nullptr;
        }
        return data_ + index;
    }

    const T* at(usize index) const noexcept {
        DebugTouch("at");
        if (index >= size_) {
            FTL_SF_DETAIL_REPORT_OUT_OF_RANGE("CONT-07", "at() bounds",
                "Vector index out of range; returning nullptr.",
                "Индекс Vector вне диапазона; возвращён nullptr.",
                "Check at() result for nullptr; bounds are [0, size()).",
                "Проверь результат at() на nullptr; границы [0, size()).");
            return nullptr;
        }
        return data_ + index;
    }

    T& front() noexcept { return (*this)[0]; }
    const T& front() const noexcept { return (*this)[0]; }
    T& back() noexcept { return (*this)[size_ - 1]; }
    const T& back() const noexcept { return (*this)[size_ - 1]; }

    T* begin() noexcept { DebugTouch("begin"); return data_; }
    const T* begin() const noexcept { DebugTouch("begin"); return data_; }
    T* end() noexcept { DebugTouch("end"); return size_ == 0 ? data_ : data_ + size_; }
    const T* end() const noexcept { DebugTouch("end"); return size_ == 0 ? data_ : data_ + size_; }

    bool Validate() const noexcept {
        DebugTouch("Validate");
        if (size_ > capacity_) {
            return false;
        }
        if (capacity_ != 0 && data_ == nullptr) {
            return false;
        }
        return data_ != nullptr || size_ == 0;
    }

    void swap(Vector& other) noexcept {
        DebugTouch("swap");
        other.DebugTouch("swap");
        T* temporaryData = data_;
        data_ = other.data_;
        other.data_ = temporaryData;
        usize temporary = size_;
        size_ = other.size_;
        other.size_ = temporary;
        temporary = capacity_;
        capacity_ = other.capacity_;
        other.capacity_ = temporary;
        FTL_SF_DEBUG_SWAP(other);
    }

private:
    void DebugTouch(const char* operation) const noexcept {
        FTL_SF_DEBUG_TOUCH(Vector, operation);
    }

    bool InsertStaged(usize index, T&& temporary) noexcept {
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
        for (usize i = size_ - 1; i > index; --i) {
            data_[i] = ftl::Move(data_[i - 1]);
        }
        data_[index] = ftl::Move(temporary);
        ++size_;
        return true;
    }

    bool CopyFrom(const Vector& other) noexcept {
        clear();
        if (other.size_ == 0) {
            return true;
        }
        if (capacity_ < other.size_ && !reserve(other.size_)) {
            return false;
        }
        for (usize i = 0; i < other.size_; ++i) {
            ::new (ftl::Place, static_cast<void*>(data_ + i)) T(other.data_[i]);
            ++size_;
        }
        return true;
    }

    bool GrowForOne() noexcept {
        usize newCapacity = 4;
        if (capacity_ != 0) {
            if (capacity_ > kInvalidIndex / 2) {
                FTL_SF_DETAIL_REPORT_OVERFLOW("CONT-08",
                    "Vector growth capacity overflow.",
                    "Переполнение ёмкости при росте Vector.");
                return false;
            }
            newCapacity = capacity_ * 2;
        }
        if (newCapacity <= size_) {
            newCapacity = size_ + 1;
        }
        return reserve(newCapacity);
    }

    void DestroyAt(usize index) noexcept {
        data_[index].~T();
        detail::PoisonMemory(data_ + index, sizeof(T));
    }

    void DestroyRange(usize beginIndex, usize endIndex) noexcept {
        for (usize i = endIndex; i > beginIndex; --i) {
            DestroyAt(i - 1);
        }
    }

    void Release() noexcept {
        DestroyRange(0, size_);
        size_ = 0;
        if (data_ != nullptr) {
            detail::PoisonMemory(data_, capacity_ * sizeof(T));
            FreeArray(data_);
        }
        data_ = nullptr;
        capacity_ = 0;
    }

    T* data_ = nullptr;
    usize size_ = 0;
    usize capacity_ = 0;
    FTL_SF_DEBUG_OWNER_FIELD
};

template <typename T>
bool operator==(const Vector<T>& lhs, const Vector<T>& rhs) noexcept {
    if (lhs.size() != rhs.size()) {
        return false;
    }
    for (usize i = 0; i < lhs.size(); ++i) {
        if (!(lhs[i] == rhs[i])) {
            return false;
        }
    }
    return true;
}

template <typename T>
bool operator!=(const Vector<T>& lhs, const Vector<T>& rhs) noexcept {
    return !(lhs == rhs);
}
template <typename T>
struct IsSfContainer<Vector<T>> : ftl::TrueType {};

namespace mt {
template <typename T>
class Vector {
public:
    SF_STATIC_REQUIRE(!ftl::IsReference<T>::value && !ftl::IsVoid<T>::value,
        "CONT-21",
        "Use ftl::sf::mt::Vector in MT code for vectors shared between threads.",
        "Используй ftl::sf::mt::Vector в многопоточном коде для общих векторов.");

    Vector() noexcept {
#ifndef NDEBUG
        data_.DebugDetachOwner();
#endif
    }

    explicit Vector(usize initialCapacity) noexcept : data_(initialCapacity) {
#ifndef NDEBUG
        data_.DebugDetachOwner();
#endif
    }

    Vector(const Vector&) = delete;
    Vector& operator=(const Vector&) = delete;
    Vector(Vector&&) = delete;
    Vector& operator=(Vector&&) = delete;

    bool push_back(const T& value) noexcept {
        FTL_SF_DEBUG_BYPASS();
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(mutex_);
        const bool ok = data_.push_back(value);
        CheckInvariant();
        return ok;
    }

    bool push_back(T&& value) noexcept {
        FTL_SF_DEBUG_BYPASS();
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(mutex_);
        const bool ok = data_.push_back(ftl::Move(value));
        CheckInvariant();
        return ok;
    }

    template <typename... Args>
    bool emplace_back(Args&&... args) noexcept {
        FTL_SF_DEBUG_BYPASS();
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(mutex_);
        const bool ok = data_.emplace_back(ftl::Forward<Args>(args)...);
        CheckInvariant();
        return ok;
    }

    bool pop_back() noexcept {
        FTL_SF_DEBUG_BYPASS();
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(mutex_);
        const bool ok = data_.pop_back();
        CheckInvariant();
        return ok;
    }

    usize size() const noexcept {
        FTL_SF_DEBUG_BYPASS();
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(mutex_);
        return data_.size();
    }

    usize capacity() const noexcept {
        FTL_SF_DEBUG_BYPASS();
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(mutex_);
        return data_.capacity();
    }

    bool empty() const noexcept {
        FTL_SF_DEBUG_BYPASS();
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(mutex_);
        return data_.empty();
    }

    void clear() noexcept {
        FTL_SF_DEBUG_BYPASS();
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(mutex_);
        data_.clear();
    }

    bool reserve(usize capacity) noexcept {
        FTL_SF_DEBUG_BYPASS();
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(mutex_);
        return data_.reserve(capacity);
    }

    template <typename Fn>
    decltype(auto) WithLock(Fn&& fn) noexcept {
        FTL_SF_DEBUG_BYPASS();
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(mutex_);
        return ftl::Forward<Fn>(fn)(data_);
    }

    template <typename Fn>
    decltype(auto) WithLock(Fn&& fn) const noexcept {
        FTL_SF_DEBUG_BYPASS();
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(mutex_);
        return ftl::Forward<Fn>(fn)(data_);
    }

    template <typename Fn>
    decltype(auto) edit(Fn&& fn) noexcept {
        return WithLock(ftl::Forward<Fn>(fn));
    }

    template <typename Fn>
    decltype(auto) view(Fn&& fn) const noexcept {
        return WithLock(ftl::Forward<Fn>(fn));
    }

    template <typename Fn>
    bool TryWithLock(Fn&& fn) noexcept {
        FTL_SF_DEBUG_BYPASS();
        if (!mutex_.try_lock()) {
            return false;
        }
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(mutex_,
                                                    ::ftl::mt::adopt_lock);
        ftl::Forward<Fn>(fn)(data_);
        return true;
    }

    // Returns a consistent copy made under the lock; an empty result on OOM.
    // Возвращает согласованную копию под блокировкой; при OOM результат пуст.
    ::ftl::sf::Vector<T> Snapshot() const noexcept {
        FTL_SF_DEBUG_BYPASS();
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(mutex_);
        CheckInvariant();
        ::ftl::sf::Vector<T> snapshot = data_;
#ifndef NDEBUG
        snapshot.DebugDetachOwner();
#endif
        return snapshot;
    }

private:
    void CheckInvariant() const noexcept {
        if constexpr (::ftl::sf::kConcurrentChecks && ::ftl::sf::kInvariantChecks) {
            if (!data_.Validate()) {
                ::ftl::sf::contract::HandleFailure(
                    ::ftl::sf::contract::MakeFailure(
                        FTL_CONTRACT_FILE, FTL_CONTRACT_LINE,
                        FTL_CONTRACT_COLUMN,
                        ::ftl::sf::contract::Kind::Invariant, "CONT-MT-101",
                        "data_.Validate()",
                        "ftl::sf::mt::Vector invariant check failed; container metadata is corrupted.",
                        "Проверка инвариантов ftl::sf::mt::Vector не прошла; метаданные контейнера повреждены.",
                        "Run with Hard safety level and sanitizers; check for concurrent direct access.",
                        "Запусти с уровнем Hard и санитайзерами; проверь прямой доступ из потоков."));
            }
        }
    }
    mutable ::ftl::mt::Mutex mutex_;
    ::ftl::sf::Vector<T> data_;
};
} // namespace mt

template <typename T>
struct IsThreadSafeContainer<mt::Vector<T>> : ftl::TrueType {};
template <typename T>
struct IsMtSafeContainer<mt::Vector<T>> : ftl::TrueType {};

template <typename T>
using vector = Vector<T>;
namespace mt {
template <typename T>
using vector = Vector<T>;
}

} // namespace ftl::sf

namespace ftl::sort {
template <typename T>
inline void basic(::ftl::sf::mt::Vector<T>& values) noexcept {
    values.edit([](auto& raw) noexcept {
        ::ftl::Sort(raw.data(), raw.size());
    });
}
} // namespace ftl::sort
