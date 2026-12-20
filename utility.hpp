#pragma once

// Minimal freestanding utility helpers.
// Минимальные freestanding-утилиты.

#include "traits.hpp"
#include "types.hpp"

namespace ftl {

template <typename T>
constexpr RemoveReferenceT<T>&& Move(T&& value) noexcept {
    return static_cast<RemoveReferenceT<T>&&>(value);
}

template <typename T>
constexpr T&& Forward(RemoveReferenceT<T>& value) noexcept {
    return static_cast<T&&>(value);
}

template <typename T>
constexpr T&& Forward(RemoveReferenceT<T>&& value) noexcept {
    return static_cast<T&&>(value);
}

template <typename T>
constexpr void Swap(T& lhs, T& rhs) noexcept {
    if (&lhs == &rhs) {
        return;
    }
    T temporary = Move(lhs);
    lhs = Move(rhs);
    rhs = Move(temporary);
}

template <typename T, typename U = T>
constexpr T Exchange(T& object, U&& newValue) noexcept {
    T old = Move(object);
    object = Forward<U>(newValue);
    return old;
}

template <typename T, typename U>
constexpr T MinValue(const T& lhs, const U& rhs) noexcept {
    return lhs < rhs ? lhs : static_cast<T>(rhs);
}

template <typename T, typename U>
constexpr T MaxValue(const T& lhs, const U& rhs) noexcept {
    return lhs > rhs ? lhs : static_cast<T>(rhs);
}

template <typename T, T... Values>
struct IntegerSequence {
    using ValueType = T;
    using Type = IntegerSequence;
    static constexpr Size Count = sizeof...(Values);
};

template <Size... Values>
using IndexSequence = IntegerSequence<Size, Values...>;

namespace detail {
template <Size Count, Size... Indices>
struct MakeIndexSequenceImpl
    : MakeIndexSequenceImpl<Count - 1, Count - 1, Indices...> {};
template <Size... Indices>
struct MakeIndexSequenceImpl<0, Indices...> {
    using Type = IndexSequence<Indices...>;
};
} // namespace detail

template <Size Count>
using MakeIndexSequence = typename detail::MakeIndexSequenceImpl<Count>::Type;

template <typename... Types>
using IndexSequenceFor = MakeIndexSequence<sizeof...(Types)>;

template <typename T>
constexpr T* Launder(T* pointer) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_launder(pointer);
#else
    return pointer;
#endif
}

} // namespace ftl
