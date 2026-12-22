#pragma once

// Release core dynamic array backed by ftl::mt allocator.
// Базовый динамический массив на аллокаторе ftl::mt.

#include "../types.hpp"
#include "../traits.hpp"
#include "../utility.hpp"
#include "../placement.hpp"
#include "../memory.hpp"
#include "container_detail.hpp"

#if defined(__GNUC__) || defined(__clang__)
#  define FTL_CORE_VECTOR_ALWAYS_INLINE inline __attribute__((always_inline))
#  define FTL_CORE_VECTOR_NOINLINE __attribute__((noinline))
#elif defined(_MSC_VER)
#  define FTL_CORE_VECTOR_ALWAYS_INLINE __forceinline
#  define FTL_CORE_VECTOR_NOINLINE __declspec(noinline)
#else
#  define FTL_CORE_VECTOR_ALWAYS_INLINE inline
#  define FTL_CORE_VECTOR_NOINLINE
#endif

#if defined(__has_builtin)
#  if __has_builtin(__is_implicit_lifetime)
#    define FTL_VECTOR_IMPLICIT_LIFETIME(T) __is_implicit_lifetime(T)
#    define FTL_VECTOR_IMPLICIT_LIFETIME_AVAILABLE 1
#  endif
#endif

#ifndef FTL_VECTOR_IMPLICIT_LIFETIME_AVAILABLE
#  if defined(__GNUC__) || defined(__clang__)
#    define FTL_VECTOR_IMPLICIT_LIFETIME(T) \
        ((!__is_class(T) && !__is_union(T)) || \
         (ftl::IsTriviallyDestructibleV<T> && \
          (__is_aggregate(T) || \
           __is_trivially_constructible(T, const T&) || \
           __is_trivially_constructible(T, T&&))))
#  elif defined(_MSC_VER)
#    define FTL_VECTOR_IMPLICIT_LIFETIME(T) \
        (ftl::IsTriviallyCopyableV<T> && ftl::IsTriviallyDestructibleV<T>)
#  else
#    define FTL_VECTOR_IMPLICIT_LIFETIME(T) false
#  endif
#endif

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
        : begin_(other.begin_), end_(other.end_), capEnd_(other.capEnd_) {
        other.begin_ = nullptr;
        other.end_ = nullptr;
        other.capEnd_ = nullptr;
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
        begin_ = other.begin_;
        end_ = other.end_;
        capEnd_ = other.capEnd_;
        other.begin_ = nullptr;
        other.end_ = nullptr;
        other.capEnd_ = nullptr;
        FTL_CORE_DEBUG_TAKE(other);
        FTL_CORE_DEBUG_CLAIM();
        return *this;
    }

#ifndef NDEBUG
    // Detaches debug owner tracking when wrapped by synchronized wrappers.
    // Отключает отслеживание владельца при обёртке в синхронизированные обёртки.
    void DebugDetachOwner() noexcept { FTL_CORE_DEBUG_FORGET(); }
#endif

    FTL_CORE_VECTOR_ALWAYS_INLINE Size size() const noexcept {
        DebugTouch("size");
        return SizeValue();
    }
    FTL_CORE_VECTOR_ALWAYS_INLINE Size capacity() const noexcept {
        DebugTouch("capacity");
        return CapacityValue();
    }
    FTL_CORE_VECTOR_ALWAYS_INLINE bool empty() const noexcept {
        DebugTouch("empty");
        return end_ == begin_;
    }

    FTL_CORE_VECTOR_ALWAYS_INLINE T* data() noexcept {
        DebugTouch("data");
        return begin_;
    }
    FTL_CORE_VECTOR_ALWAYS_INLINE const T* data() const noexcept {
        DebugTouch("data");
        return begin_;
    }

    void clear() noexcept {
        DebugTouch("clear");
        DestroyRange(0, SizeValue());
        end_ = begin_;
    }

    // Returns false without changing the vector on overflow or OOM.
    // Возвращает false без изменения вектора при переполнении или OOM.
    // Kept out of line so hot insert/push loops stay small.
    FTL_CORE_VECTOR_NOINLINE bool reserve(Size newCapacity) noexcept {
        DebugTouch("reserve");
        if (newCapacity <= CapacityValue()) {
            return true;
        }
        return ReserveTo(newCapacity);
    }

    FTL_CORE_VECTOR_ALWAYS_INLINE bool push_back(const T& value) noexcept {
        DebugTouch("push_back");
        if (end_ == capEnd_) [[unlikely]] {
#if defined(__OPTIMIZE_SIZE__)
            return PushBackSlow(value);
#else
            if constexpr (ftl::IsTriviallyCopyableV<T>) {
                if constexpr (!ftl::IsCopyConstructibleV<T>) {
                    return false;
                }
            }
            const StorageState state = BeginPushGrow(begin_, end_, capEnd_);
            if (!state.Ok) {
                return false;
            }
            CopyConstructAt(state.End, value);
            RelocateAfterPush(begin_, end_, state.Begin);
            begin_ = state.Begin;
            end_ = state.End + 1;
            capEnd_ = state.CapEnd;
            return true;
#endif
        }
        CopyConstructAt(end_, value);
        ++end_;
        return true;
    }

    FTL_CORE_VECTOR_ALWAYS_INLINE bool push_back(T&& value) noexcept {
        DebugTouch("push_back");
        if (end_ == capEnd_) [[unlikely]] {
#if defined(__OPTIMIZE_SIZE__)
            return PushBackSlow(ftl::Move(value));
#else
            if constexpr (ftl::IsTriviallyCopyableV<T>) {
                if constexpr (!ftl::IsMoveConstructibleV<T> &&
                              !ftl::IsCopyConstructibleV<T>) {
                    return false;
                }
            }
            const StorageState state = BeginPushGrow(begin_, end_, capEnd_);
            if (!state.Ok) {
                return false;
            }
            MoveConstructAt(state.End, value);
            RelocateAfterPush(begin_, end_, state.Begin);
            begin_ = state.Begin;
            end_ = state.End + 1;
            capEnd_ = state.CapEnd;
            return true;
#endif
        }
        MoveConstructAt(end_, value);
        ++end_;
        return true;
    }

    template <typename... Args>
    FTL_CORE_VECTOR_ALWAYS_INLINE bool emplace_back(Args&&... args) noexcept {
        DebugTouch("emplace_back");
        if (end_ == capEnd_) [[unlikely]] {
#if defined(__OPTIMIZE_SIZE__)
            return EmplaceBackSlow(ftl::Forward<Args>(args)...);
#else
            const StorageState state = BeginPushGrow(begin_, end_, capEnd_);
            if (!state.Ok) {
                return false;
            }
            (void)ftl::ConstructAt<T>(static_cast<void*>(state.End),
                                      ftl::Forward<Args>(args)...);
            RelocateAfterPush(begin_, end_, state.Begin);
            begin_ = state.Begin;
            end_ = state.End + 1;
            capEnd_ = state.CapEnd;
            return true;
#endif
        }
        (void)ftl::ConstructAt<T>(static_cast<void*>(end_),
                                  ftl::Forward<Args>(args)...);
        ++end_;
        return true;
    }

    FTL_CORE_VECTOR_ALWAYS_INLINE bool pop_back() noexcept {
        DebugTouch("pop_back");
        if (end_ == begin_) {
            return false;
        }
        if constexpr (!kTriviallyDestructible) {
            (end_ - 1)->~T();
        }
        --end_;
        return true;
    }

    bool resize(Size newSize) noexcept {
        DebugTouch("resize");
        const Size currentSize = SizeValue();
        if (newSize < currentSize) {
            DestroyRange(newSize, currentSize);
            end_ = begin_ + newSize;
            return true;
        }
        if (newSize > currentSize) {
            if (!reserve(newSize)) {
                return false;
            }
            if constexpr (kImplicitLifetime &&
                          (ftl::IsArithmeticV<T> || ftl::IsEnumV<T> ||
                           ftl::IsPointerV<T>)) {
                ftl::mem::Zero(begin_ + currentSize,
                               (newSize - currentSize) * sizeof(T));
                end_ = begin_ + newSize;
            } else {
                T* const finish = begin_ + newSize;
                while (end_ != finish) {
                    (void)ftl::ConstructAt<T>(static_cast<void*>(end_));
                    ++end_;
                }
            }
        }
        return true;
    }

    bool resize(Size newSize, const T& value) noexcept {
        DebugTouch("resize");
        const Size currentSize = SizeValue();
        if (newSize < currentSize) {
            DestroyRange(newSize, currentSize);
            end_ = begin_ + newSize;
            return true;
        }
        if (newSize > currentSize) {
            T temporary(value);
            if (!reserve(newSize)) {
                return false;
            }
            if constexpr (sizeof(T) == 1 && kImplicitLifetime &&
                          (ftl::IsArithmeticV<T> || ftl::IsEnumV<T>)) {
                unsigned char fillByte = 0;
#if defined(__GNUC__) || defined(__clang__)
                __builtin_memcpy(&fillByte, &temporary, 1);
#else
                fillByte = *reinterpret_cast<const unsigned char*>(&temporary);
#endif
                ftl::mem::Fill(begin_ + currentSize, fillByte,
                               newSize - currentSize);
                end_ = begin_ + newSize;
            } else {
                T* const finish = begin_ + newSize;
                while (end_ != finish) {
                    CopyConstructAt(end_, temporary);
                    ++end_;
                }
            }
        }
        return true;
    }

    bool insert(Size index, const T& value) noexcept {
        DebugTouch("insert");
        if (index > SizeValue()) {
            return false;
        }
        if constexpr (ftl::IsTriviallyCopyableV<T> &&
                      ftl::IsCopyConstructibleV<T> &&
                      ftl::IsCopyAssignableV<T>) {
            T temporary(value);
            return InsertTrivialAssignable(index, temporary);
        } else if constexpr (ftl::IsTriviallyCopyableV<T>) {
            if constexpr (ftl::IsCopyConstructibleV<T>) {
                T temporary(value);
                return InsertTrivialReconstruct(index, ftl::Move(temporary));
            } else {
                return false;
            }
        } else {
            if (ReferencesOwnStorage(&value)) {
                T temporary(value);
                return InsertStaged(index, ftl::Move(temporary));
            }
            return InsertNoAlias(index, value);
        }
    }

    bool insert(Size index, T&& value) noexcept {
        DebugTouch("insert");
        if (index > SizeValue()) {
            return false;
        }
        if constexpr (ftl::IsTriviallyCopyableV<T> &&
                      ftl::IsCopyConstructibleV<T> &&
                      ftl::IsCopyAssignableV<T>) {
            T temporary(value);
            return InsertTrivialAssignable(index, temporary);
        } else if constexpr (ftl::IsTriviallyCopyableV<T>) {
            if constexpr (ftl::IsCopyConstructibleV<T>) {
                T temporary(value);
                return InsertTrivialReconstruct(index, ftl::Move(temporary));
            } else if constexpr (ftl::IsMoveConstructibleV<T>) {
                T temporary(ftl::Move(value));
                return InsertTrivialReconstruct(index, ftl::Move(temporary));
            } else {
                return false;
            }
        } else if (ReferencesOwnStorage(&value)) {
            T temporary(ftl::Move(value));
            return InsertStaged(index, ftl::Move(temporary));
        } else {
            return InsertStaged(index, ftl::Move(value));
        }
    }

    bool erase(Size index) noexcept {
        DebugTouch("erase");
        const Size currentSize = SizeValue();
        if (index >= currentSize) {
            return false;
        }
        if constexpr (ftl::IsTriviallyCopyableV<T> &&
                      (ftl::IsCopyAssignableV<T> ||
                       ftl::IsMoveAssignableV<T>)) {
            if (index + 1 < currentSize) {
                ftl::mem::detail::CopyOverlapForward(
                    reinterpret_cast<Byte*>(begin_ + index),
                    reinterpret_cast<const Byte*>(begin_ + index + 1),
                    (currentSize - index - 1) * sizeof(T));
            }
        } else if constexpr (ftl::IsTriviallyCopyableV<T>) {
            for (Size i = index; i + 1 < currentSize; ++i) {
                MoveConstructAt(begin_ + i, begin_[i + 1]);
            }
        } else {
            for (Size i = index; i + 1 < currentSize; ++i) {
                begin_[i] = ftl::Move(begin_[i + 1]);
            }
            if constexpr (!kTriviallyDestructible) {
                begin_[currentSize - 1].~T();
            }
        }
        --end_;
        return true;
    }

    FTL_CORE_VECTOR_ALWAYS_INLINE T& operator[](Size index) noexcept {
        DebugTouch("operator[]");
        return begin_[index];
    }

    FTL_CORE_VECTOR_ALWAYS_INLINE const T& operator[](Size index) const noexcept {
        DebugTouch("operator[]");
        return begin_[index];
    }

    FTL_CORE_VECTOR_ALWAYS_INLINE T* at(Size index) noexcept {
        DebugTouch("at");
        return index >= SizeValue() ? nullptr : begin_ + index;
    }

    FTL_CORE_VECTOR_ALWAYS_INLINE const T* at(Size index) const noexcept {
        DebugTouch("at");
        return index >= SizeValue() ? nullptr : begin_ + index;
    }

    FTL_CORE_VECTOR_ALWAYS_INLINE T& front() noexcept { return (*this)[0]; }
    FTL_CORE_VECTOR_ALWAYS_INLINE const T& front() const noexcept {
        return (*this)[0];
    }
    FTL_CORE_VECTOR_ALWAYS_INLINE T& back() noexcept {
        return (*this)[SizeValue() - 1];
    }
    FTL_CORE_VECTOR_ALWAYS_INLINE const T& back() const noexcept {
        return (*this)[SizeValue() - 1];
    }

    FTL_CORE_VECTOR_ALWAYS_INLINE T* begin() noexcept {
        DebugTouch("begin");
        return begin_;
    }
    FTL_CORE_VECTOR_ALWAYS_INLINE const T* begin() const noexcept {
        DebugTouch("begin");
        return begin_;
    }
    FTL_CORE_VECTOR_ALWAYS_INLINE T* end() noexcept {
        DebugTouch("end");
        return end_;
    }
    FTL_CORE_VECTOR_ALWAYS_INLINE const T* end() const noexcept {
        DebugTouch("end");
        return end_;
    }

    void swap(vector& other) noexcept {
        DebugTouch("swap");
        other.DebugTouch("swap");
        T* temporary = begin_;
        begin_ = other.begin_;
        other.begin_ = temporary;
        temporary = end_;
        end_ = other.end_;
        other.end_ = temporary;
        temporary = capEnd_;
        capEnd_ = other.capEnd_;
        other.capEnd_ = temporary;
        FTL_CORE_DEBUG_SWAP(other);
    }

private:
    static constexpr bool kTriviallyDestructible =
        ftl::IsTriviallyDestructibleV<T>;
    static constexpr bool kImplicitLifetime = FTL_VECTOR_IMPLICIT_LIFETIME(T);

    struct StorageState {
        T* Begin;
        T* End;
        T* CapEnd;
        bool Ok;
    };

    FTL_CORE_VECTOR_ALWAYS_INLINE static Size LengthBetween(
        const T* first, const T* last) noexcept {
        return first == nullptr ? 0 : static_cast<Size>(last - first);
    }

    FTL_CORE_VECTOR_ALWAYS_INLINE Size SizeValue() const noexcept {
        return LengthBetween(begin_, end_);
    }

    FTL_CORE_VECTOR_ALWAYS_INLINE Size CapacityValue() const noexcept {
        return LengthBetween(begin_, capEnd_);
    }

    FTL_CORE_VECTOR_ALWAYS_INLINE void DebugTouch(
        const char* operation) const noexcept {
        FTL_CORE_DEBUG_TOUCH(Vector, operation);
    }

    FTL_CORE_VECTOR_ALWAYS_INLINE static void CopyConstructAt(
        T* slot, const T& source) noexcept {
        if constexpr (kImplicitLifetime && ftl::IsTriviallyCopyableV<T> &&
                      ftl::IsCopyAssignableV<T>) {
            *slot = source;
        } else {
            (void)ftl::ConstructAt<T>(static_cast<void*>(slot), source);
        }
    }

    FTL_CORE_VECTOR_ALWAYS_INLINE static void MoveConstructAt(
        T* slot, T& source) noexcept {
        if constexpr (kImplicitLifetime && ftl::IsTriviallyCopyableV<T> &&
                      (ftl::IsMoveAssignableV<T> ||
                       ftl::IsCopyAssignableV<T>)) {
            *slot = source;
        } else if constexpr (ftl::IsMoveConstructibleV<T>) {
            (void)ftl::ConstructAt<T>(static_cast<void*>(slot),
                                      ftl::Move(source));
        } else {
            (void)ftl::ConstructAt<T>(static_cast<void*>(slot), source);
        }
    }

    FTL_CORE_VECTOR_NOINLINE bool PushBackSlow(const T& value) noexcept {
        if constexpr (ftl::IsTriviallyCopyableV<T>) {
            if constexpr (!ftl::IsCopyConstructibleV<T>) {
                return false;
            }
        }
        const StorageState state = BeginPushGrow(begin_, end_, capEnd_);
        if (!state.Ok) {
            return false;
        }
        CopyConstructAt(state.End, value);
        RelocateAfterPush(begin_, end_, state.Begin);
        begin_ = state.Begin;
        end_ = state.End + 1;
        capEnd_ = state.CapEnd;
        return true;
    }

    FTL_CORE_VECTOR_NOINLINE bool PushBackSlow(T&& value) noexcept {
        if constexpr (ftl::IsTriviallyCopyableV<T>) {
            if constexpr (!ftl::IsMoveConstructibleV<T> &&
                          !ftl::IsCopyConstructibleV<T>) {
                return false;
            }
        }
        const StorageState state = BeginPushGrow(begin_, end_, capEnd_);
        if (!state.Ok) {
            return false;
        }
        MoveConstructAt(state.End, value);
        RelocateAfterPush(begin_, end_, state.Begin);
        begin_ = state.Begin;
        end_ = state.End + 1;
        capEnd_ = state.CapEnd;
        return true;
    }

    template <typename... Args>
    FTL_CORE_VECTOR_NOINLINE bool EmplaceBackSlow(Args&&... args) noexcept {
        const StorageState state = BeginPushGrow(begin_, end_, capEnd_);
        if (!state.Ok) {
            return false;
        }
        (void)ftl::ConstructAt<T>(static_cast<void*>(state.End),
                                  ftl::Forward<Args>(args)...);
        RelocateAfterPush(begin_, end_, state.Begin);
        begin_ = state.Begin;
        end_ = state.End + 1;
        capEnd_ = state.CapEnd;
        return true;
    }

    bool ReferencesOwnStorage(const T* pointer) const noexcept {
        if (begin_ == nullptr || begin_ == end_) {
            return false;
        }
        const UintPtr address = reinterpret_cast<UintPtr>(pointer);
        const UintPtr first = reinterpret_cast<UintPtr>(begin_);
        const UintPtr last = reinterpret_cast<UintPtr>(end_);
        return address >= first && address < last;
    }

    // Shifts live elements right into constructed slots; requires trivial copy
    // assignment and a copy-constructible value staged in temporary.
    bool InsertTrivialAssignable(Size index, T& temporary) noexcept {
        if (end_ == capEnd_) [[unlikely]] {
            if (!GrowForOne()) {
                return false;
            }
        }
        const Size currentSize = SizeValue();
        if (index == currentSize) {
            MoveConstructAt(end_, temporary);
            ++end_;
            return true;
        }
        CopyConstructAt(end_, begin_[currentSize - 1]);
        if (currentSize - index > 1) {
            ftl::mem::detail::CopyOverlapBackward(
                reinterpret_cast<Byte*>(begin_ + index + 1),
                reinterpret_cast<const Byte*>(begin_ + index),
                (currentSize - index - 1) * sizeof(T));
        }
        begin_[index] = temporary;
        ++end_;
        return true;
    }

    // Reconstructs shifted slots for trivially copyable but non-assignable
    // types (for example aggregates with a const member).
    bool InsertTrivialReconstruct(Size index, T&& temporary) noexcept {
        if (end_ == capEnd_) [[unlikely]] {
            if (!GrowForOne()) {
                return false;
            }
        }
        const Size currentSize = SizeValue();
        if (index == currentSize) {
            MoveConstructAt(end_, temporary);
            ++end_;
            return true;
        }
        for (Size i = currentSize; i > index; --i) {
            MoveConstructAt(begin_ + i, begin_[i - 1]);
        }
        MoveConstructAt(begin_ + index, temporary);
        ++end_;
        return true;
    }

    bool InsertStaged(Size index, T&& temporary) noexcept {
        if constexpr (ftl::IsTriviallyCopyableV<T>) {
            return InsertTrivialReconstruct(index, ftl::Move(temporary));
        } else {
            if (end_ == capEnd_) [[unlikely]] {
                if (!GrowForOne()) {
                    return false;
                }
            }
            const Size currentSize = SizeValue();
            if (index == currentSize) {
                MoveConstructAt(end_, temporary);
                ++end_;
                return true;
            }
            MoveConstructAt(end_, begin_[currentSize - 1]);
            for (Size i = currentSize - 1; i > index; --i) {
                begin_[i] = ftl::Move(begin_[i - 1]);
            }
            begin_[index] = ftl::Move(temporary);
            ++end_;
            return true;
        }
    }

    bool InsertNoAlias(Size index, const T& value) noexcept {
        if (end_ == capEnd_) [[unlikely]] {
            if (!GrowForOne()) {
                return false;
            }
        }
        const Size currentSize = SizeValue();
        if (index == currentSize) {
            CopyConstructAt(end_, value);
            ++end_;
            return true;
        }
        MoveConstructAt(end_, begin_[currentSize - 1]);
        for (Size i = currentSize - 1; i > index; --i) {
            begin_[i] = ftl::Move(begin_[i - 1]);
        }
        begin_[index] = value;
        ++end_;
        return true;
    }

    bool CopyFrom(const vector& other) noexcept {
        clear();
        const Size otherSize = LengthBetween(other.begin_, other.end_);
        if (otherSize == 0) {
            return true;
        }
        if (CapacityValue() < otherSize && !reserve(otherSize)) {
            return false;
        }
        if constexpr (ftl::IsTriviallyCopyableV<T> && kImplicitLifetime) {
            ftl::mem::Copy(begin_, other.begin_, otherSize * sizeof(T));
            end_ = begin_ + otherSize;
        } else {
            for (Size i = 0; i < otherSize; ++i) {
                CopyConstructAt(begin_ + i, other.begin_[i]);
                ++end_;
            }
        }
        return true;
    }

    static Size NextGrowCapacity(T* oldBegin, T* oldEnd,
                                 T* oldCapEnd) noexcept {
        Size newCapacity = 4;
        const Size currentCapacity = LengthBetween(oldBegin, oldCapEnd);
        if (currentCapacity != 0) {
            if (currentCapacity > kInvalidIndex / 2) {
                return 0;
            }
            newCapacity = currentCapacity * 2;
        }
        // Keep the final growth step inside the allocator's fast small-class
        // range when the doubled capacity would spill just past it.
        if constexpr (core_detail::kAllocMaxSmallHint != 0 &&
                      sizeof(T) <= core_detail::kAllocMaxSmallHint &&
                      alignof(T) <= 16) {
            const Size smallCap = core_detail::kAllocMaxSmallHint / sizeof(T);
            if (newCapacity > smallCap && currentCapacity < smallCap) {
                newCapacity = smallCap;
            }
        }
        const Size currentSize = LengthBetween(oldBegin, oldEnd);
        if (newCapacity <= currentSize) {
            newCapacity = currentSize + 1;
        }
        return newCapacity;
    }

    bool GrowForOne() noexcept {
        const Size newCapacity = NextGrowCapacity(begin_, end_, capEnd_);
        if (newCapacity == 0) {
            return false;
        }
        DebugTouch("reserve");
        return ReserveTo(newCapacity);
    }

    // Allocates the grown buffer without touching old elements so the caller
    // can construct the appended element before relocating the old range.
    // Выделяет новый буфер без переноса старых элементов, чтобы вызывающий
    // мог создать добавляемый элемент до переноса старого диапазона.
    FTL_CORE_VECTOR_NOINLINE static StorageState BeginPushGrow(
        T* oldBegin, T* oldEnd, T* oldCapEnd) noexcept {
        const Size newCapacity = NextGrowCapacity(oldBegin, oldEnd, oldCapEnd);
        if (newCapacity == 0) {
            return StorageState{oldBegin, oldEnd, oldCapEnd, false};
        }
        if (newCapacity > kInvalidIndex / sizeof(T)) {
            return StorageState{oldBegin, oldEnd, oldCapEnd, false};
        }
        T* newBegin = core_detail::AllocStorage<T>(newCapacity);
        if (newBegin == nullptr) {
            return StorageState{oldBegin, oldEnd, oldCapEnd, false};
        }
        const Size currentSize = LengthBetween(oldBegin, oldEnd);
        return StorageState{newBegin, newBegin + currentSize,
                            newBegin + newCapacity, true};
    }

    FTL_CORE_VECTOR_NOINLINE static void RelocateAfterPush(
        T* oldBegin, T* oldEnd, T* newBegin) noexcept {
        const Size currentSize = LengthBetween(oldBegin, oldEnd);
        if constexpr (ftl::IsTriviallyCopyableV<T> && kImplicitLifetime) {
            if (currentSize != 0) {
                ftl::mem::Copy(newBegin, oldBegin, currentSize * sizeof(T));
            }
        } else {
            for (Size i = 0; i < currentSize; ++i) {
                MoveConstructAt(newBegin + i, oldBegin[i]);
            }
            DestroyRangeAt(oldBegin, 0, currentSize);
        }
        if (oldBegin != nullptr) {
            core_detail::FreeStorage(oldBegin);
        }
    }

    // Out-of-line growth that does not take the vector address, so inlined
    // push/pop loops can keep pointer fields in registers.
    // Вынесенный рост без передачи адреса вектора, чтобы инлайн-циклы
    // push/pop держали поля-указатели в регистрах.
    FTL_CORE_VECTOR_NOINLINE static StorageState ReserveStorage(
        T* oldBegin, T* oldEnd, T* oldCapEnd, Size newCapacity) noexcept {
        if (newCapacity <= LengthBetween(oldBegin, oldCapEnd)) {
            return StorageState{oldBegin, oldEnd, oldCapEnd, true};
        }
        if (newCapacity > kInvalidIndex / sizeof(T)) {
            return StorageState{oldBegin, oldEnd, oldCapEnd, false};
        }
        T* newBegin = core_detail::AllocStorage<T>(newCapacity);
        if (newBegin == nullptr) {
            return StorageState{oldBegin, oldEnd, oldCapEnd, false};
        }
        const Size currentSize = LengthBetween(oldBegin, oldEnd);
        if constexpr (ftl::IsTriviallyCopyableV<T> && kImplicitLifetime) {
            if (currentSize != 0) {
                ftl::mem::Copy(newBegin, oldBegin, currentSize * sizeof(T));
            }
        } else {
            for (Size i = 0; i < currentSize; ++i) {
                MoveConstructAt(newBegin + i, oldBegin[i]);
            }
            DestroyRangeAt(oldBegin, 0, currentSize);
        }
        if (oldBegin != nullptr) {
            core_detail::FreeStorage(oldBegin);
        }
        return StorageState{newBegin, newBegin + currentSize,
                            newBegin + newCapacity, true};
    }

    bool ReserveTo(Size newCapacity) noexcept {
        const StorageState state =
            ReserveStorage(begin_, end_, capEnd_, newCapacity);
        if (!state.Ok) {
            return false;
        }
        begin_ = state.Begin;
        end_ = state.End;
        capEnd_ = state.CapEnd;
        return true;
    }

    static void DestroyRangeAt(T* base, Size beginIndex,
                               Size endIndex) noexcept {
        (void)base;
        (void)beginIndex;
        (void)endIndex;
        if constexpr (!kTriviallyDestructible) {
            for (Size i = endIndex; i > beginIndex; --i) {
                base[i - 1].~T();
            }
        }
    }

    void DestroyRange(Size beginIndex, Size endIndex) noexcept {
        DestroyRangeAt(begin_, beginIndex, endIndex);
    }

    void Release() noexcept {
        DestroyRange(0, SizeValue());
        if (begin_ != nullptr) {
            core_detail::FreeStorage(begin_);
        }
        begin_ = nullptr;
        end_ = nullptr;
        capEnd_ = nullptr;
    }

    T* begin_ = nullptr;
    T* end_ = nullptr;
    T* capEnd_ = nullptr;
    FTL_CORE_DEBUG_OWNER_FIELD
};

template <typename T>
bool operator==(const vector<T>& lhs, const vector<T>& rhs) noexcept {
    const Size n = lhs.size();
    if (n != rhs.size()) {
        return false;
    }
    if constexpr (ftl::IsIntegralV<T> || ftl::IsEnumV<T> ||
                  ftl::IsPointerV<T>) {
        return n == 0 || ftl::mem::Equal(lhs.data(), rhs.data(), n * sizeof(T));
    }
    for (Size i = 0; i < n; ++i) {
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

#define FTL_CORE_LINEAR_INTERNAL_INCLUDE 1
#include "linear.hpp"
#undef FTL_CORE_LINEAR_INTERNAL_INCLUDE

#undef FTL_CORE_VECTOR_NOINLINE
#undef FTL_CORE_VECTOR_ALWAYS_INLINE
#undef FTL_VECTOR_IMPLICIT_LIFETIME
#ifdef FTL_VECTOR_IMPLICIT_LIFETIME_AVAILABLE
#  undef FTL_VECTOR_IMPLICIT_LIFETIME_AVAILABLE
#endif
