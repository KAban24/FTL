#pragma once

// FTL atomic primitives using compiler builtins and intrinsics.
// Атомарные примитивы FTL на встроенных средствах компилятора.

#include "traits.hpp"
#include "types.hpp"

#if defined(_MSC_VER)
#  include <intrin.h>
#endif

namespace ftl {

enum class MemoryOrder : Uint32 {
    Relaxed = 0,
    Consume = 1,
    Acquire = 2,
    Release = 3,
    AcqRel = 4,
    SeqCst = 5,
};

namespace detail {

constexpr int ToBuiltinOrder(MemoryOrder order) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    switch (order) {
        case MemoryOrder::Relaxed: return __ATOMIC_RELAXED;
        case MemoryOrder::Consume: return __ATOMIC_CONSUME;
        case MemoryOrder::Acquire: return __ATOMIC_ACQUIRE;
        case MemoryOrder::Release: return __ATOMIC_RELEASE;
        case MemoryOrder::AcqRel: return __ATOMIC_ACQ_REL;
        case MemoryOrder::SeqCst: return __ATOMIC_SEQ_CST;
    }
    return __ATOMIC_SEQ_CST;
#else
    return static_cast<int>(order);
#endif
}

constexpr MemoryOrder NormalizeFailureOrder(MemoryOrder success,
                                            MemoryOrder failure) noexcept {
    if (failure == MemoryOrder::Release) {
        failure = MemoryOrder::Relaxed;
    } else if (failure == MemoryOrder::AcqRel ||
               failure == MemoryOrder::Consume) {
        failure = MemoryOrder::Acquire;
    }
    switch (success) {
        case MemoryOrder::Relaxed:
            return MemoryOrder::Relaxed;
        case MemoryOrder::Consume:
            return failure == MemoryOrder::Relaxed ? MemoryOrder::Relaxed
                                                   : MemoryOrder::Consume;
        case MemoryOrder::Acquire:
            return failure == MemoryOrder::Relaxed ? MemoryOrder::Relaxed
                                                   : MemoryOrder::Acquire;
        case MemoryOrder::Release:
            return MemoryOrder::Relaxed;
        case MemoryOrder::AcqRel:
            return failure == MemoryOrder::Relaxed ? MemoryOrder::Relaxed
                                                   : MemoryOrder::Acquire;
        case MemoryOrder::SeqCst:
            return failure;
    }
    return MemoryOrder::SeqCst;
}

#if defined(_MSC_VER)
template <typename T>
inline bool MsvcCompareExchange(void* rawPointer, T* expected,
                                T desired) noexcept {
    volatile char* bytePointer = static_cast<volatile char*>(rawPointer);
    char* expectedByte = reinterpret_cast<char*>(expected);
    if constexpr (sizeof(T) == 1) {
        const char previous = _InterlockedCompareExchange8(
            bytePointer, static_cast<char>(desired), *expectedByte);
        if (previous == *expectedByte) {
            return true;
        }
        *expectedByte = previous;
        return false;
    } else if constexpr (sizeof(T) == 2) {
        volatile short* pointer16 = reinterpret_cast<volatile short*>(rawPointer);
        short* expected16 = reinterpret_cast<short*>(expected);
        const short previous = _InterlockedCompareExchange16(
            pointer16, static_cast<short>(desired), *expected16);
        if (previous == *expected16) {
            return true;
        }
        *expected16 = previous;
        return false;
    } else if constexpr (sizeof(T) == 4) {
        volatile long* pointer32 = reinterpret_cast<volatile long*>(rawPointer);
        long* expected32 = reinterpret_cast<long*>(expected);
        const long previous = _InterlockedCompareExchange(
            pointer32, static_cast<long>(desired), *expected32);
        if (previous == *expected32) {
            return true;
        }
        *expected32 = previous;
        return false;
    } else {
        volatile __int64* pointer64 =
            reinterpret_cast<volatile __int64*>(rawPointer);
        __int64* expected64 = reinterpret_cast<__int64*>(expected);
        const __int64 previous = _InterlockedCompareExchange64(
            pointer64, static_cast<__int64>(desired), *expected64);
        if (previous == *expected64) {
            return true;
        }
        *expected64 = previous;
        return false;
    }
}
#endif

template <typename T, bool = IsEnumV<T>>
struct AtomicStorage {
    using Type = T;
};
template <typename T>
struct AtomicStorage<T, true> {
    using Type = typename UnderlyingType<T>::Type;
};

} // namespace detail

template <typename T>
class Atomic {
    static_assert(IsTriviallyCopyableV<T>,
                  "Atomic<T> requires a trivially copyable type");
    static_assert(IsIntegralV<T> || IsEnumV<T> || IsPointerV<T>,
                  "Atomic<T> requires an integral, enum or pointer type");
    static_assert(sizeof(T) == 1 || sizeof(T) == 2 || sizeof(T) == 4 ||
                      sizeof(T) == 8,
                  "Atomic<T> supports 1, 2, 4 and 8 byte types");

public:
    using ValueType = T;
    using Storage = typename detail::AtomicStorage<T>::Type;

    static constexpr bool is_always_lock_free =
#if defined(_MSC_VER)
        true;
#else
        __atomic_always_lock_free(sizeof(T), nullptr);
#endif

    constexpr Atomic() noexcept : Value_{} {}
    constexpr explicit Atomic(T value) noexcept : Value_(value) {}
    Atomic(const Atomic&) = delete;
    Atomic& operator=(const Atomic&) = delete;

    [[nodiscard]] T Load(MemoryOrder order = MemoryOrder::SeqCst) const noexcept {
#if defined(_MSC_VER)
        T expected{};
        (void)detail::MsvcCompareExchange<T>(
            const_cast<T*>(&Value_), &expected, T{});
        (void)order;
        return expected;
#else
        Storage* raw = reinterpret_cast<Storage*>(const_cast<T*>(&Value_));
        const Storage loaded = __atomic_load_n(raw, detail::ToBuiltinOrder(order));
        if constexpr (IsEnumV<T>) {
            return static_cast<T>(loaded);
        } else {
            return loaded;
        }
#endif
    }

    [[nodiscard]] T load(MemoryOrder order = MemoryOrder::SeqCst) const noexcept {
        return Load(order);
    }

    void Store(T value, MemoryOrder order = MemoryOrder::SeqCst) noexcept {
#if defined(_MSC_VER)
        (void)order;
        for (;;) {
            T expected = Load(MemoryOrder::Relaxed);
            if (detail::MsvcCompareExchange<T>(&Value_, &expected, value)) {
                return;
            }
        }
#else
        Storage* raw = reinterpret_cast<Storage*>(&Value_);
        __atomic_store_n(raw, static_cast<Storage>(value),
                         detail::ToBuiltinOrder(order));
#endif
    }

    void store(T value, MemoryOrder order = MemoryOrder::SeqCst) noexcept {
        Store(value, order);
    }

    T Exchange(T value, MemoryOrder order = MemoryOrder::SeqCst) noexcept {
#if defined(_MSC_VER)
        (void)order;
        T expected = Load(MemoryOrder::Relaxed);
        for (;;) {
            const T previous = expected;
            if (detail::MsvcCompareExchange<T>(&Value_, &expected, value)) {
                return previous;
            }
        }
#else
        Storage* raw = reinterpret_cast<Storage*>(&Value_);
        const Storage previous = __atomic_exchange_n(
            raw, static_cast<Storage>(value), detail::ToBuiltinOrder(order));
        if constexpr (IsEnumV<T>) {
            return static_cast<T>(previous);
        } else {
            return previous;
        }
#endif
    }

    T exchange(T value, MemoryOrder order = MemoryOrder::SeqCst) noexcept {
        return Exchange(value, order);
    }

    bool CompareExchangeWeak(T& expected, T desired,
                             MemoryOrder success = MemoryOrder::SeqCst,
                             MemoryOrder failure = MemoryOrder::SeqCst) noexcept {
        const MemoryOrder normalized =
            detail::NormalizeFailureOrder(success, failure);
#if defined(_MSC_VER)
        (void)normalized;
        (void)success;
        return detail::MsvcCompareExchange<T>(&Value_, &expected, desired);
#else
        Storage* raw = reinterpret_cast<Storage*>(&Value_);
        if constexpr (IsEnumV<T>) {
            Storage expectedStorage = static_cast<Storage>(expected);
            const bool exchanged = __atomic_compare_exchange_n(
                raw, &expectedStorage, static_cast<Storage>(desired), true,
                detail::ToBuiltinOrder(success),
                detail::ToBuiltinOrder(normalized));
            expected = static_cast<T>(expectedStorage);
            return exchanged;
        } else {
            return __atomic_compare_exchange_n(
                raw, &expected, desired, true,
                detail::ToBuiltinOrder(success),
                detail::ToBuiltinOrder(normalized));
        }
#endif
    }

    bool compare_exchange_weak(T& expected, T desired,
                               MemoryOrder success = MemoryOrder::SeqCst,
                               MemoryOrder failure = MemoryOrder::SeqCst) noexcept {
        return CompareExchangeWeak(expected, desired, success, failure);
    }

    bool CompareExchangeStrong(T& expected, T desired,
                               MemoryOrder success = MemoryOrder::SeqCst,
                               MemoryOrder failure = MemoryOrder::SeqCst) noexcept {
        const MemoryOrder normalized =
            detail::NormalizeFailureOrder(success, failure);
#if defined(_MSC_VER)
        (void)normalized;
        (void)success;
        return detail::MsvcCompareExchange<T>(&Value_, &expected, desired);
#else
        Storage* raw = reinterpret_cast<Storage*>(&Value_);
        if constexpr (IsEnumV<T>) {
            Storage expectedStorage = static_cast<Storage>(expected);
            const bool exchanged = __atomic_compare_exchange_n(
                raw, &expectedStorage, static_cast<Storage>(desired), false,
                detail::ToBuiltinOrder(success),
                detail::ToBuiltinOrder(normalized));
            expected = static_cast<T>(expectedStorage);
            return exchanged;
        } else {
            return __atomic_compare_exchange_n(
                raw, &expected, desired, false,
                detail::ToBuiltinOrder(success),
                detail::ToBuiltinOrder(normalized));
        }
#endif
    }

    bool compare_exchange_strong(T& expected, T desired,
                                 MemoryOrder success = MemoryOrder::SeqCst,
                                 MemoryOrder failure = MemoryOrder::SeqCst) noexcept {
        return CompareExchangeStrong(expected, desired, success, failure);
    }

    template <typename U = T,
              EnableIfT<IsIntegralV<U> && !IsSameV<U, bool>, int> = 0>
    T fetch_add(T value, MemoryOrder order = MemoryOrder::SeqCst) noexcept {
#if defined(_MSC_VER)
        (void)order;
        T expected = Load(MemoryOrder::Relaxed);
        for (;;) {
            const T previous = expected;
            if (detail::MsvcCompareExchange<T>(&Value_, &expected,
                                               static_cast<T>(previous + value))) {
                return previous;
            }
        }
#else
        return __atomic_fetch_add(&Value_, value,
                                  detail::ToBuiltinOrder(order));
#endif
    }

    template <typename U = T,
              EnableIfT<IsPointerV<U> &&
                            IsObjectV<RemovePointerT<U>>, int> = 0>
    T fetch_add(PtrDiff value,
                MemoryOrder order = MemoryOrder::SeqCst) noexcept {
        (void)order;
        T expected = Load(MemoryOrder::Relaxed);
        for (;;) {
            const T previous = expected;
            if (CompareExchangeWeak(expected,
                                    static_cast<T>(previous + value),
                                    order, MemoryOrder::Relaxed)) {
                return previous;
            }
        }
    }

    template <typename U = T,
              EnableIfT<IsIntegralV<U> && !IsSameV<U, bool>, int> = 0>
    T fetch_sub(T value, MemoryOrder order = MemoryOrder::SeqCst) noexcept {
#if defined(_MSC_VER)
        (void)order;
        T expected = Load(MemoryOrder::Relaxed);
        for (;;) {
            const T previous = expected;
            if (detail::MsvcCompareExchange<T>(&Value_, &expected,
                                               static_cast<T>(previous - value))) {
                return previous;
            }
        }
#else
        return __atomic_fetch_sub(&Value_, value,
                                  detail::ToBuiltinOrder(order));
#endif
    }

    template <typename U = T,
              EnableIfT<IsPointerV<U> &&
                            IsObjectV<RemovePointerT<U>>, int> = 0>
    T fetch_sub(PtrDiff value,
                MemoryOrder order = MemoryOrder::SeqCst) noexcept {
        (void)order;
        T expected = Load(MemoryOrder::Relaxed);
        for (;;) {
            const T previous = expected;
            if (CompareExchangeWeak(expected,
                                    static_cast<T>(previous - value),
                                    order, MemoryOrder::Relaxed)) {
                return previous;
            }
        }
    }

    template <typename U = T,
              EnableIfT<IsIntegralV<U> && !IsSameV<U, bool>, int> = 0>
    T fetch_and(T value, MemoryOrder order = MemoryOrder::SeqCst) noexcept {
#if defined(_MSC_VER)
        (void)order;
        T expected = Load(MemoryOrder::Relaxed);
        for (;;) {
            const T previous = expected;
            if (detail::MsvcCompareExchange<T>(&Value_, &expected,
                                               static_cast<T>(previous & value))) {
                return previous;
            }
        }
#else
        return __atomic_fetch_and(&Value_, value,
                                  detail::ToBuiltinOrder(order));
#endif
    }

    template <typename U = T,
              EnableIfT<IsIntegralV<U> && !IsSameV<U, bool>, int> = 0>
    T fetch_or(T value, MemoryOrder order = MemoryOrder::SeqCst) noexcept {
#if defined(_MSC_VER)
        (void)order;
        T expected = Load(MemoryOrder::Relaxed);
        for (;;) {
            const T previous = expected;
            if (detail::MsvcCompareExchange<T>(&Value_, &expected,
                                               static_cast<T>(previous | value))) {
                return previous;
            }
        }
#else
        return __atomic_fetch_or(&Value_, value,
                                 detail::ToBuiltinOrder(order));
#endif
    }

    template <typename U = T,
              EnableIfT<IsIntegralV<U> && !IsSameV<U, bool>, int> = 0>
    T fetch_xor(T value, MemoryOrder order = MemoryOrder::SeqCst) noexcept {
#if defined(_MSC_VER)
        (void)order;
        T expected = Load(MemoryOrder::Relaxed);
        for (;;) {
            const T previous = expected;
            if (detail::MsvcCompareExchange<T>(&Value_, &expected,
                                               static_cast<T>(previous ^ value))) {
                return previous;
            }
        }
#else
        return __atomic_fetch_xor(&Value_, value,
                                  detail::ToBuiltinOrder(order));
#endif
    }

    T operator=(T value) noexcept {
        Store(value);
        return value;
    }

    operator T() const noexcept { return Load(); }

    [[nodiscard]] static constexpr bool is_lock_free() noexcept {
        return is_always_lock_free;
    }

    [[nodiscard]] T* RawAddress() noexcept { return &Value_; }
    [[nodiscard]] const T* RawAddress() const noexcept { return &Value_; }

private:
    alignas(sizeof(T)) T Value_;
};

} // namespace ftl
