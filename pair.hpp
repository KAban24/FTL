#pragma once

// Pair<A, B> and MakePair.
// Pair<A, B> и MakePair.

#include "traits.hpp"
#include "utility.hpp"

namespace ftl::sf {
template <typename A, typename B>
struct Pair {
    A first;
    B second;

    Pair() noexcept = default;

    template <typename A2, typename B2,
              typename = typename ftl::EnableIf<
                  ftl::IsConstructible<A, A2&&>::value &&
                  ftl::IsConstructible<B, B2&&>::value>::type>
    constexpr Pair(A2&& a, B2&& b) noexcept
        : first(ftl::Forward<A2>(a)), second(ftl::Forward<B2>(b)) {}

    Pair(const Pair&) noexcept = default;
    Pair(Pair&&) noexcept = default;
    Pair& operator=(const Pair&) noexcept = default;
    Pair& operator=(Pair&&) noexcept = default;
    ~Pair() noexcept = default;

    void swap(Pair& other) noexcept {
        if (this == &other) {
            return;
        }
        A tempFirst(ftl::Move(first));
        first = ftl::Move(other.first);
        other.first = ftl::Move(tempFirst);
        B tempSecond(ftl::Move(second));
        second = ftl::Move(other.second);
        other.second = ftl::Move(tempSecond);
    }
};

template <typename A, typename B>
constexpr Pair<typename ftl::Decay<A>::type, typename ftl::Decay<B>::type>
MakePair(A&& a, B&& b) noexcept {
    return Pair<typename ftl::Decay<A>::type, typename ftl::Decay<B>::type>(
        ftl::Forward<A>(a), ftl::Forward<B>(b));
}

template <typename A, typename B>
bool operator==(const Pair<A, B>& lhs, const Pair<A, B>& rhs) noexcept {
    return lhs.first == rhs.first && lhs.second == rhs.second;
}

template <typename A, typename B>
bool operator!=(const Pair<A, B>& lhs, const Pair<A, B>& rhs) noexcept {
    return !(lhs == rhs);
}
} // namespace ftl::sf
