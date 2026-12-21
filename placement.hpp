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

namespace ftl {

// Placement new with a non-null precondition, so the compiler does not emit a
// null-result guard at every construction site.
template <typename T, typename... Args>
inline T* ConstructAt(void* pointer, Args&&... args) noexcept {
    if (pointer == nullptr) {
#if defined(__GNUC__) || defined(__clang__)
        __builtin_unreachable();
#else
        return nullptr;
#endif
    }
    return ::new (Place, pointer) T(static_cast<Args&&>(args)...);
}

} // namespace ftl
