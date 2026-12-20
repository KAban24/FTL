#pragma once

// C++20 concepts implemented without the standard <concepts> header.
// Концепции C++20 без стандартного заголовка <concepts>.

#include "traits.hpp"
#include "types.hpp"
#include "utility.hpp"

namespace ftl {

template <typename From, typename To>
concept ConvertibleTo = IsConvertibleV<From, To>;

template <typename T, typename U>
concept SameAs = IsSameV<T, U>;

template <typename T>
concept DefaultInitializable = IsDefaultConstructibleV<T>;

template <typename T, typename... Args>
concept ConstructibleFrom = IsConstructibleV<T, Args...>;

template <typename Fn, typename... Args>
concept Invocable = IsInvocableV<Fn, Args...>;

} // namespace ftl
