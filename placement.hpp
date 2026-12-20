#pragma once

// Placement construction support without including standard <new>.
// Поддержка placement new без подключения стандартного <new>.

#include "types.hpp"

namespace ftl {

struct PlacementTag {};
inline constexpr PlacementTag Place{};

} // namespace ftl

inline void* operator new(ftl::Size, ftl::PlacementTag, void* pointer) noexcept {
    return pointer;
}

inline void operator delete(void*, ftl::Size, ftl::PlacementTag, void*) noexcept {}
