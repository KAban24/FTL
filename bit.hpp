#pragma once

#include "types.hpp"

#if defined(_MSC_VER) && !defined(__clang__)
#  include <intrin.h>
#endif

namespace ftl::bits {

[[nodiscard]] inline Uint32 Ctz(Uint64 value) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    return value == 0 ? 64u : static_cast<Uint32>(__builtin_ctzll(value));
#elif defined(_MSC_VER)
    if (value == 0) {
        return 64;
    }
    unsigned long index = 0;
    const Uint32 low = static_cast<Uint32>(value);
    if (low != 0) {
        _BitScanForward(&index, static_cast<unsigned long>(low));
        return static_cast<Uint32>(index);
    }
    _BitScanForward(&index, static_cast<unsigned long>(value >> 32));
    return 32u + static_cast<Uint32>(index);
#else
    if (value == 0) {
        return 64;
    }
    Uint32 count = 0;
    while ((value & 1u) == 0) {
        value >>= 1;
        ++count;
    }
    return count;
#endif
}

[[nodiscard]] inline Uint32 Clz(Uint64 value) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    return value == 0 ? 64u : static_cast<Uint32>(__builtin_clzll(value));
#elif defined(_MSC_VER)
    if (value == 0) {
        return 64;
    }
    unsigned long index = 0;
    const Uint32 high = static_cast<Uint32>(value >> 32);
    if (high != 0) {
        _BitScanReverse(&index, static_cast<unsigned long>(high));
        return 31u - static_cast<Uint32>(index);
    }
    _BitScanReverse(&index, static_cast<unsigned long>(static_cast<Uint32>(value)));
    return 63u - static_cast<Uint32>(index);
#else
    if (value == 0) {
        return 64;
    }
    Uint32 count = 0;
    while ((value & (Uint64{1} << 63)) == 0) {
        value <<= 1;
        ++count;
    }
    return count;
#endif
}

[[nodiscard]] inline Uint32 PopCount(Uint64 value) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    return static_cast<Uint32>(__builtin_popcountll(value));
#else
    value -= (value >> 1) & 0x5555555555555555ull;
    value = (value & 0x3333333333333333ull) + ((value >> 2) & 0x3333333333333333ull);
    value = (value + (value >> 4)) & 0x0F0F0F0F0F0F0F0Full;
    return static_cast<Uint32>((value * 0x0101010101010101ull) >> 56);
#endif
}

[[nodiscard]] inline Uint32 BitWidth(Uint64 value) noexcept {
    return value == 0 ? 0u : 64u - Clz(value);
}

[[nodiscard]] inline bool IsPowerOfTwo(Uint64 value) noexcept {
    return value != 0 && (value & (value - 1)) == 0;
}

[[nodiscard]] inline Size AlignUp(Size value, Size align) noexcept {
    const Size mask = align - 1;
    const Size sum = value + mask;
    return sum < value ? value : (sum & ~mask);
}

[[nodiscard]] inline Size AlignDown(Size value, Size align) noexcept {
    return value & ~(align - 1);
}

[[nodiscard]] inline Uint64 NextPowerOfTwo(Uint64 value) noexcept {
    if (value <= 1) {
        return 1;
    }
    if (value > (Uint64{1} << 63)) {
        return 0;
    }
    --value;
    value |= value >> 1;
    value |= value >> 2;
    value |= value >> 4;
    value |= value >> 8;
    value |= value >> 16;
    value |= value >> 32;
    return value + 1;
}

} // namespace ftl::bits
