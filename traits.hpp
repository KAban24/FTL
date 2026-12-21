#pragma once

// Minimal freestanding type traits implemented with compiler builtins.
// Минимальные type traits без STL на встроенных средствах компилятора.

#include "types.hpp"

namespace ftl {

template <typename T, T Value>
struct IntegralConstant {
    static constexpr T value = Value;
    using ValueType = T;
    using Type = IntegralConstant;
    using type = IntegralConstant;
    constexpr operator ValueType() const noexcept { return value; }
    constexpr ValueType operator()() const noexcept { return value; }
};

using TrueType = IntegralConstant<bool, true>;
using FalseType = IntegralConstant<bool, false>;

template <bool Value>
using BoolConstant = IntegralConstant<bool, Value>;

template <bool Condition, typename Then, typename Else>
struct Conditional {
    using Type = Then;
    using type = Then;
};
template <typename Then, typename Else>
struct Conditional<false, Then, Else> {
    using Type = Else;
    using type = Else;
};
template <bool Condition, typename Then, typename Else>
using ConditionalT = typename Conditional<Condition, Then, Else>::Type;

template <bool Condition, typename T = void>
struct EnableIf {};
template <typename T>
struct EnableIf<true, T> {
    using Type = T;
    using type = T;
};
template <bool Condition, typename T = void>
using EnableIfT = typename EnableIf<Condition, T>::Type;

template <bool Condition, typename T = void>
using RequireIf = EnableIfT<Condition, T>;

template <typename...>
using VoidT = void;

template <typename T>
struct RemoveConst {
    using Type = T;
    using type = Type;
};
template <typename T>
struct RemoveConst<const T> {
    using Type = T;
    using type = Type;
};

template <typename T>
struct RemoveVolatile {
    using Type = T;
    using type = Type;
};
template <typename T>
struct RemoveVolatile<volatile T> {
    using Type = T;
    using type = Type;
};

template <typename T>
struct RemoveCV {
    using Type = typename RemoveConst<typename RemoveVolatile<T>::Type>::Type;
    using type = Type;
};
template <typename T>
using RemoveCvT = typename RemoveCV<T>::Type;
template <typename T>
using RemoveCVT = typename RemoveCV<T>::Type;

template <typename T>
struct RemoveReference {
    using Type = T;
    using type = Type;
};
template <typename T>
struct RemoveReference<T&> {
    using Type = T;
    using type = Type;
};
template <typename T>
struct RemoveReference<T&&> {
    using Type = T;
    using type = Type;
};
template <typename T>
using RemoveReferenceT = typename RemoveReference<T>::Type;

template <typename T>
struct AddLValueReference {
    using Type = T&;
    using type = Type;
};
template <typename T>
struct AddLValueReference<T&> {
    using Type = T&;
    using type = Type;
};
template <typename T>
using AddLValueReferenceT = typename AddLValueReference<T>::Type;

template <typename T>
struct AddRValueReference {
    using Type = T&&;
    using type = Type;
};
template <typename T>
struct AddRValueReference<T&> {
    using Type = T&;
    using type = Type;
};
template <typename T>
using AddRValueReferenceT = typename AddRValueReference<T>::Type;

// Unevaluated declval; declared early for SFINAE trait probes.
// Невычисляемый declval; объявлен раньше для SFINAE-проверок трейтов.
template <typename T>
AddRValueReferenceT<T> DeclVal() noexcept;

template <typename T>
struct RemovePointer {
    using Type = T;
    using type = Type;
};
template <typename T>
struct RemovePointer<T*> {
    using Type = T;
    using type = Type;
};
template <typename T>
struct RemovePointer<T* const> {
    using Type = T;
    using type = Type;
};
template <typename T>
struct RemovePointer<T* volatile> {
    using Type = T;
    using type = Type;
};
template <typename T>
struct RemovePointer<T* const volatile> {
    using Type = T;
    using type = Type;
};
template <typename T>
using RemovePointerT = typename RemovePointer<T>::Type;

template <typename T>
struct RemoveExtent {
    using Type = T;
    using type = Type;
};
template <typename T>
struct RemoveExtent<T[]> {
    using Type = T;
    using type = Type;
};
template <typename T, Size N>
struct RemoveExtent<T[N]> {
    using Type = T;
    using type = Type;
};
template <typename T>
using RemoveExtentT = typename RemoveExtent<T>::Type;

template <typename T>
struct RemoveAllExtents {
    using Type = T;
    using type = Type;
};
template <typename T>
struct RemoveAllExtents<T[]> {
    using Type = typename RemoveAllExtents<T>::Type;
    using type = Type;
};
template <typename T, Size N>
struct RemoveAllExtents<T[N]> {
    using Type = typename RemoveAllExtents<T>::Type;
    using type = Type;
};

template <typename T>
struct DecayImpl {
    using Type = RemoveCvT<T>;
    using type = Type;
};
template <typename T, Size N>
struct DecayImpl<T[N]> {
    using Type = T*;
    using type = Type;
};
template <typename T>
struct DecayImpl<T[]> {
    using Type = T*;
    using type = Type;
};
template <typename R, typename... Args>
struct DecayImpl<R(Args...)> {
    using Type = R (*)(Args...);
    using type = Type;
};
template <typename R, typename... Args>
struct DecayImpl<R(Args...) noexcept> {
    using Type = R (*)(Args...) noexcept;
    using type = Type;
};

template <typename T>
struct Decay {
    using Type = typename DecayImpl<RemoveReferenceT<T>>::Type;
    using type = Type;
};
template <typename T>
using DecayT = typename Decay<T>::Type;

template <typename T, typename U>
struct IsSame : FalseType {};
template <typename T>
struct IsSame<T, T> : TrueType {};
template <typename T, typename U>
inline constexpr bool IsSameV = IsSame<T, U>::value;

template <typename T>
struct IsVoid : FalseType {};
template <>
struct IsVoid<void> : TrueType {};
template <>
struct IsVoid<const void> : TrueType {};
template <>
struct IsVoid<volatile void> : TrueType {};
template <>
struct IsVoid<const volatile void> : TrueType {};
template <typename T>
inline constexpr bool IsVoidV = IsVoid<T>::value;

template <typename T>
struct IsIntegralImpl : FalseType {};
#define FTL_DETAIL_INTEGRAL(T) \
    template <> struct IsIntegralImpl<T> : TrueType {}
FTL_DETAIL_INTEGRAL(bool);
FTL_DETAIL_INTEGRAL(char);
FTL_DETAIL_INTEGRAL(signed char);
FTL_DETAIL_INTEGRAL(unsigned char);
FTL_DETAIL_INTEGRAL(wchar_t);
FTL_DETAIL_INTEGRAL(char8_t);
FTL_DETAIL_INTEGRAL(char16_t);
FTL_DETAIL_INTEGRAL(char32_t);
FTL_DETAIL_INTEGRAL(short);
FTL_DETAIL_INTEGRAL(unsigned short);
FTL_DETAIL_INTEGRAL(int);
FTL_DETAIL_INTEGRAL(unsigned int);
FTL_DETAIL_INTEGRAL(long);
FTL_DETAIL_INTEGRAL(unsigned long);
FTL_DETAIL_INTEGRAL(long long);
FTL_DETAIL_INTEGRAL(unsigned long long);
#undef FTL_DETAIL_INTEGRAL

template <typename T>
struct IsIntegral : IsIntegralImpl<RemoveCvT<T>> {};
template <typename T>
inline constexpr bool IsIntegralV = IsIntegral<T>::value;

template <typename T>
struct IsFloatingPointImpl : FalseType {};
template <>
struct IsFloatingPointImpl<float> : TrueType {};
template <>
struct IsFloatingPointImpl<double> : TrueType {};
template <>
struct IsFloatingPointImpl<long double> : TrueType {};

template <typename T>
struct IsFloatingPoint : IsFloatingPointImpl<RemoveCvT<T>> {};
template <typename T>
inline constexpr bool IsFloatingPointV = IsFloatingPoint<T>::value;

template <typename T>
struct IsArithmetic
    : BoolConstant<IsIntegralV<T> || IsFloatingPointV<T>> {};
template <typename T>
inline constexpr bool IsArithmeticV = IsArithmetic<T>::value;

template <typename T>
struct IsPointerImpl : FalseType {};
template <typename T>
struct IsPointerImpl<T*> : TrueType {};
template <typename T>
struct IsPointer : IsPointerImpl<RemoveCvT<T>> {};
template <typename T>
inline constexpr bool IsPointerV = IsPointer<T>::value;

template <typename T>
struct IsLValueReference : FalseType {};
template <typename T>
struct IsLValueReference<T&> : TrueType {};
template <typename T>
inline constexpr bool IsLValueReferenceV = IsLValueReference<T>::value;

template <typename T>
struct IsRValueReference : FalseType {};
template <typename T>
struct IsRValueReference<T&&> : TrueType {};
template <typename T>
inline constexpr bool IsRValueReferenceV = IsRValueReference<T>::value;

template <typename T>
struct IsReference
    : BoolConstant<IsLValueReferenceV<T> || IsRValueReferenceV<T>> {};
template <typename T>
inline constexpr bool IsReferenceV = IsReference<T>::value;

template <typename T>
struct IsArray : FalseType {};
template <typename T>
struct IsArray<T[]> : TrueType {};
template <typename T, Size N>
struct IsArray<T[N]> : TrueType {};
template <typename T>
inline constexpr bool IsArrayV = IsArray<T>::value;

template <typename T>
struct IsEnum : BoolConstant<__is_enum(T)> {};
template <typename T>
inline constexpr bool IsEnumV = IsEnum<T>::value;

template <typename T>
struct IsClass : BoolConstant<__is_class(T)> {};
template <typename T>
inline constexpr bool IsClassV = IsClass<T>::value;

template <typename T>
struct IsUnion : BoolConstant<__is_union(T)> {};
template <typename T>
inline constexpr bool IsUnionV = IsUnion<T>::value;

template <typename T>
struct IsFunction : FalseType {};
template <typename R, typename... Args>
struct IsFunction<R(Args...)> : TrueType {};
template <typename R, typename... Args>
struct IsFunction<R(Args...) noexcept> : TrueType {};
template <typename R, typename... Args>
struct IsFunction<R(Args..., ...)> : TrueType {};
template <typename R, typename... Args>
struct IsFunction<R(Args..., ...) noexcept> : TrueType {};
template <typename T>
inline constexpr bool IsFunctionV = IsFunction<T>::value;

template <typename T>
struct IsObject
    : BoolConstant<!IsVoidV<T> && !IsReferenceV<T> && !IsFunctionV<T>> {};
template <typename T>
inline constexpr bool IsObjectV = IsObject<T>::value;

template <typename T>
struct IsTriviallyCopyable
    : BoolConstant<__is_trivially_copyable(T)> {};
template <typename T>
inline constexpr bool IsTriviallyCopyableV = IsTriviallyCopyable<T>::value;

template <typename T>
struct IsTriviallyDestructible
#if defined(__clang__)
    : BoolConstant<__is_trivially_destructible(T)> {};
#elif defined(__GNUC__)
    : BoolConstant<__has_trivial_destructor(T)> {};
#else
    : BoolConstant<IsTriviallyCopyableV<T>> {};
#endif
template <typename T>
inline constexpr bool IsTriviallyDestructibleV =
    IsTriviallyDestructible<T>::value;

template <typename T, typename... Args>
struct IsConstructible : BoolConstant<__is_constructible(T, Args...)> {};
template <typename T, typename... Args>
inline constexpr bool IsConstructibleV = IsConstructible<T, Args...>::value;

template <typename T>
struct IsDefaultConstructible : IsConstructible<T> {};
template <typename T>
inline constexpr bool IsDefaultConstructibleV =
    IsDefaultConstructible<T>::value;

template <typename T>
struct IsCopyConstructible : IsConstructible<T, const T&> {};
template <typename T>
inline constexpr bool IsCopyConstructibleV = IsCopyConstructible<T>::value;

template <typename T>
struct IsMoveConstructible : IsConstructible<T, T&&> {};
template <typename T>
inline constexpr bool IsMoveConstructibleV = IsMoveConstructible<T>::value;

namespace detail {
template <typename T, typename = void>
struct IsDestructibleProbe : FalseType {};
template <typename T>
struct IsDestructibleProbe<T, VoidT<decltype(DeclVal<T&>().~T())>>
    : TrueType {};
} // namespace detail

template <typename T>
struct IsDestructible : detail::IsDestructibleProbe<T> {};
template <typename T>
inline constexpr bool IsDestructibleV = IsDestructible<T>::value;

template <typename To, typename From>
struct IsAssignable : BoolConstant<__is_assignable(To, From)> {};
template <typename To, typename From>
inline constexpr bool IsAssignableV = IsAssignable<To, From>::value;

template <typename T>
struct IsCopyAssignable : IsAssignable<T&, const T&> {};
template <typename T>
inline constexpr bool IsCopyAssignableV = IsCopyAssignable<T>::value;

template <typename T>
struct IsMoveAssignable : IsAssignable<T&, T&&> {};
template <typename T>
inline constexpr bool IsMoveAssignableV = IsMoveAssignable<T>::value;

namespace detail {
template <typename To>
void ConvertibleTest(To) noexcept;
template <typename From, typename To>
auto ConvertibleProbe(int)
    -> decltype(ConvertibleTest<To>(DeclVal<From>()), TrueType{});
template <typename From, typename To>
FalseType ConvertibleProbe(...);
template <typename From, typename To,
          bool = IsVoidV<From> || IsVoidV<To>>
struct IsConvertibleProbe : FalseType {};
template <typename From, typename To>
struct IsConvertibleProbe<From, To, false>
    : decltype(ConvertibleProbe<From, To>(0)) {};
} // namespace detail

template <typename From, typename To>
struct IsConvertible : detail::IsConvertibleProbe<From, To> {};
template <typename From, typename To>
inline constexpr bool IsConvertibleV = IsConvertible<From, To>::value;

template <typename T, bool = IsArithmeticV<T>>
struct IsSignedImpl : FalseType {};
template <typename T>
struct IsSignedImpl<T, true>
    : BoolConstant<(static_cast<T>(-1) < static_cast<T>(0))> {};
template <typename T>
struct IsSigned : IsSignedImpl<T> {};
template <typename T>
inline constexpr bool IsSignedV = IsSigned<T>::value;

template <typename T>
struct IsUnsigned : BoolConstant<IsArithmeticV<T> && !IsSignedV<T>> {};
template <typename T>
inline constexpr bool IsUnsignedV = IsUnsigned<T>::value;

template <typename T>
struct UnderlyingType {
    using Type = __underlying_type(T);
    using type = Type;
};
template <typename T>
using UnderlyingTypeT = typename UnderlyingType<T>::Type;

namespace detail {

template <typename Fn, typename... Args>
auto InvocableProbe(int)
    -> decltype(DeclVal<Fn>()(DeclVal<Args>()...), TrueType{});
template <typename...>
FalseType InvocableProbe(...);

template <typename Fn, typename... Args>
auto NothrowInvocableProbe(int)
    -> decltype(DeclVal<Fn>()(DeclVal<Args>()...),
                BoolConstant<noexcept(DeclVal<Fn>()(DeclVal<Args>()...))>{});
template <typename...>
FalseType NothrowInvocableProbe(...);

} // namespace detail

template <typename Fn, typename... Args>
struct IsInvocable : decltype(detail::InvocableProbe<Fn, Args...>(0)) {};
template <typename Fn, typename... Args>
inline constexpr bool IsInvocableV = IsInvocable<Fn, Args...>::value;

template <typename Fn, typename... Args>
struct IsNothrowInvocable
    : decltype(detail::NothrowInvocableProbe<Fn, Args...>(0)) {};
template <typename Fn, typename... Args>
inline constexpr bool IsNothrowInvocableV =
    IsNothrowInvocable<Fn, Args...>::value;

template <typename Fn, typename... Args>
struct InvokeResult {
    using Type = decltype(DeclVal<Fn>()(DeclVal<Args>()...));
    using type = Type;
};
template <typename Fn, typename... Args>
using InvokeResultT = typename InvokeResult<Fn, Args...>::Type;

template <typename...>
struct Conjunction : TrueType {};
template <typename First>
struct Conjunction<First> : First {};
template <typename First, typename... Rest>
struct Conjunction<First, Rest...>
    : ConditionalT<First::value, Conjunction<Rest...>, First> {};

template <typename...>
struct Disjunction : FalseType {};
template <typename First>
struct Disjunction<First> : First {};
template <typename First, typename... Rest>
struct Disjunction<First, Rest...>
    : ConditionalT<First::value, First, Disjunction<Rest...>> {};

template <typename T>
struct Negation : BoolConstant<!T::value> {};

template <typename Fn, typename... Args>
struct IsNothrowConstructible
    : BoolConstant<__is_nothrow_constructible(Fn, Args...)> {};

} // namespace ftl
