#pragma once

#include "types.hpp"

// AVX2 fast paths are enabled only for hosted GCC/Clang x86 builds.
// Freestanding GCC's <immintrin.h> pulls mm_malloc.h, which expects malloc/free.
#if !defined(FTL_MEM_DISABLE_AVX2) && \
    !defined(FTL_ALLOC_FREESTANDING) && \
    (!defined(__STDC_HOSTED__) || __STDC_HOSTED__ != 0) && \
    (defined(__x86_64__) || defined(__i386__)) && \
    (defined(__GNUC__) || defined(__clang__))
#  define FTL_MEM_INTERNAL_AVX2 1
#endif

#if defined(FTL_MEM_INTERNAL_AVX2)
#  include <cpuid.h>
#  include <immintrin.h>
#  define FTL_MEM_INTERNAL_TARGET_AVX2 __attribute__((target("avx2")))
#endif

#ifndef FTL_MEM_AVX2_THRESHOLD
#  define FTL_MEM_AVX2_THRESHOLD 256
#endif
#ifndef FTL_MEM_AVX2_SCAN_THRESHOLD
#  define FTL_MEM_AVX2_SCAN_THRESHOLD 64
#endif

// Keep scalar loops from being rewritten into libc memcpy/memset calls.
#if defined(__clang__)
#  if defined(__has_attribute) && __has_attribute(no_builtin)
#    define FTL_MEM_NO_BUILTIN \
        __attribute__((no_builtin("memcpy", "memmove", "memset")))
#  endif
#elif defined(__GNUC__)
#  define FTL_MEM_NO_BUILTIN \
    __attribute__((optimize("no-tree-loop-distribute-patterns")))
#endif
#ifndef FTL_MEM_NO_BUILTIN
#  define FTL_MEM_NO_BUILTIN
#endif

namespace ftl::mem {
namespace detail {

#if defined(__GNUC__) && !defined(__clang__)
#  pragma GCC diagnostic push
#  pragma GCC diagnostic ignored "-Warray-bounds"
#endif
inline Uint64 LoadU64Unaligned(const void* p) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    Uint64 value = 0;
    __builtin_memcpy(&value, p, sizeof(value));
    return value;
#else
    const Uint8* bytes = static_cast<const Uint8*>(p);
    return static_cast<Uint64>(bytes[0]) |
           (static_cast<Uint64>(bytes[1]) << 8) |
           (static_cast<Uint64>(bytes[2]) << 16) |
           (static_cast<Uint64>(bytes[3]) << 24) |
           (static_cast<Uint64>(bytes[4]) << 32) |
           (static_cast<Uint64>(bytes[5]) << 40) |
           (static_cast<Uint64>(bytes[6]) << 48) |
           (static_cast<Uint64>(bytes[7]) << 56);
#endif
}
#if defined(__GNUC__) && !defined(__clang__)
#  pragma GCC diagnostic pop
#endif

inline void StoreU64Unaligned(void* p, Uint64 value) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    __builtin_memcpy(p, &value, sizeof(value));
#else
    Uint8* bytes = static_cast<Uint8*>(p);
    bytes[0] = static_cast<Uint8>(value);
    bytes[1] = static_cast<Uint8>(value >> 8);
    bytes[2] = static_cast<Uint8>(value >> 16);
    bytes[3] = static_cast<Uint8>(value >> 24);
    bytes[4] = static_cast<Uint8>(value >> 32);
    bytes[5] = static_cast<Uint8>(value >> 40);
    bytes[6] = static_cast<Uint8>(value >> 48);
    bytes[7] = static_cast<Uint8>(value >> 56);
#endif
}

inline Uint32 LoadU32Unaligned(const void* p) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    Uint32 value = 0;
    __builtin_memcpy(&value, p, sizeof(value));
    return value;
#else
    const Uint8* bytes = static_cast<const Uint8*>(p);
    return static_cast<Uint32>(bytes[0]) |
           (static_cast<Uint32>(bytes[1]) << 8) |
           (static_cast<Uint32>(bytes[2]) << 16) |
           (static_cast<Uint32>(bytes[3]) << 24);
#endif
}

inline void StoreU32Unaligned(void* p, Uint32 value) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    __builtin_memcpy(p, &value, sizeof(value));
#else
    Uint8* bytes = static_cast<Uint8*>(p);
    bytes[0] = static_cast<Uint8>(value);
    bytes[1] = static_cast<Uint8>(value >> 8);
    bytes[2] = static_cast<Uint8>(value >> 16);
    bytes[3] = static_cast<Uint8>(value >> 24);
#endif
}

// Packed little-endian by contract (byte 0 in the low bits) on all targets.
inline Uint16 LoadU16Unaligned(const void* p) noexcept {
    const Uint8* bytes = static_cast<const Uint8*>(p);
    return static_cast<Uint16>(
        static_cast<Uint16>(bytes[0]) |
        static_cast<Uint16>(static_cast<Uint16>(bytes[1]) << 8));
}

inline void StoreU16Unaligned(void* p, Uint16 value) noexcept {
    Uint8* bytes = static_cast<Uint8*>(p);
    bytes[0] = static_cast<Uint8>(value);
    bytes[1] = static_cast<Uint8>(value >> 8);
}

// The byte helpers below are straight-line on purpose: loop forms get
// recognized by compilers and lowered into libc memset/memcpy calls.

// count must be less than 8.
inline void CopyBytesForward(Byte* dst, const Byte* src, Size count) noexcept {
    if ((count & 4u) != 0) {
        dst[0] = src[0];
        dst[1] = src[1];
        dst[2] = src[2];
        dst[3] = src[3];
        dst += 4;
        src += 4;
    }
    if ((count & 2u) != 0) {
        dst[0] = src[0];
        dst[1] = src[1];
        dst += 2;
        src += 2;
    }
    if ((count & 1u) != 0) {
        dst[0] = src[0];
    }
}

// count must be less than 8.
inline void CopyBytesBackward(Byte* dst, const Byte* src, Size count) noexcept {
    if ((count & 4u) != 0) {
        dst[count - 1] = src[count - 1];
        dst[count - 2] = src[count - 2];
        dst[count - 3] = src[count - 3];
        dst[count - 4] = src[count - 4];
        count -= 4;
    }
    if ((count & 2u) != 0) {
        dst[count - 1] = src[count - 1];
        dst[count - 2] = src[count - 2];
        count -= 2;
    }
    if ((count & 1u) != 0) {
        dst[0] = src[0];
    }
}

// count must be less than 8.
inline void FillBytes(Byte* dst, Uint8 value, Size count) noexcept {
    const Byte byteValue = static_cast<Byte>(value);
    if ((count & 4u) != 0) {
        dst[0] = byteValue;
        dst[1] = byteValue;
        dst[2] = byteValue;
        dst[3] = byteValue;
        dst += 4;
    }
    if ((count & 2u) != 0) {
        dst[0] = byteValue;
        dst[1] = byteValue;
        dst += 2;
    }
    if ((count & 1u) != 0) {
        dst[0] = byteValue;
    }
}

#if defined(__GNUC__) && !defined(__clang__)
#  pragma GCC diagnostic push
#  pragma GCC diagnostic ignored "-Warray-bounds"
#endif
// 0 <= count <= 16. All source loads precede stores for overlap safety.
inline void CopySmall(Byte* dst, const Byte* src, Size count) noexcept {
    if (count == 0) {
        return;
    }
    if (count >= 8) {
        const Uint64 low = LoadU64Unaligned(src);
        const Uint64 high = LoadU64Unaligned(src + count - 8);
        StoreU64Unaligned(dst, low);
        StoreU64Unaligned(dst + count - 8, high);
    } else if (count >= 4) {
        const Uint32 low = LoadU32Unaligned(src);
        const Uint32 high = LoadU32Unaligned(src + count - 4);
        StoreU32Unaligned(dst, low);
        StoreU32Unaligned(dst + count - 4, high);
    } else if (count >= 2) {
        const Uint16 low = LoadU16Unaligned(src);
        const Uint16 high = LoadU16Unaligned(src + count - 2);
        StoreU16Unaligned(dst, low);
        StoreU16Unaligned(dst + count - 2, high);
    } else {
        dst[0] = src[0];
    }
}

// 0 <= count <= 32. All source loads precede stores for overlap safety.
inline void CopyUpTo32(Byte* dst, const Byte* src, Size count) noexcept {
    if (count <= 16) {
        CopySmall(dst, src, count);
        return;
    }
    const Uint64 v0 = LoadU64Unaligned(src);
    const Uint64 v1 = LoadU64Unaligned(src + 8);
    const Uint64 v2 = LoadU64Unaligned(src + count - 16);
    const Uint64 v3 = LoadU64Unaligned(src + count - 8);
    StoreU64Unaligned(dst, v0);
    StoreU64Unaligned(dst + 8, v1);
    StoreU64Unaligned(dst + count - 16, v2);
    StoreU64Unaligned(dst + count - 8, v3);
}

#if defined(__GNUC__) && !defined(__clang__)
#  pragma GCC diagnostic pop
#endif

// Fixed 32-byte copy; all loads precede stores for overlap safety.
inline void CopyChunk32(Byte* dst, const Byte* src) noexcept {
    const Uint64 v0 = LoadU64Unaligned(src);
    const Uint64 v1 = LoadU64Unaligned(src + 8);
    const Uint64 v2 = LoadU64Unaligned(src + 16);
    const Uint64 v3 = LoadU64Unaligned(src + 24);
    StoreU64Unaligned(dst, v0);
    StoreU64Unaligned(dst + 8, v1);
    StoreU64Unaligned(dst + 16, v2);
    StoreU64Unaligned(dst + 24, v3);
}

// Fixed 64-byte copy; all loads precede stores for overlap safety.
inline void CopyChunk64(Byte* dst, const Byte* src) noexcept {
    const Uint64 v0 = LoadU64Unaligned(src);
    const Uint64 v1 = LoadU64Unaligned(src + 8);
    const Uint64 v2 = LoadU64Unaligned(src + 16);
    const Uint64 v3 = LoadU64Unaligned(src + 24);
    const Uint64 v4 = LoadU64Unaligned(src + 32);
    const Uint64 v5 = LoadU64Unaligned(src + 40);
    const Uint64 v6 = LoadU64Unaligned(src + 48);
    const Uint64 v7 = LoadU64Unaligned(src + 56);
    StoreU64Unaligned(dst, v0);
    StoreU64Unaligned(dst + 8, v1);
    StoreU64Unaligned(dst + 16, v2);
    StoreU64Unaligned(dst + 24, v3);
    StoreU64Unaligned(dst + 32, v4);
    StoreU64Unaligned(dst + 40, v5);
    StoreU64Unaligned(dst + 48, v6);
    StoreU64Unaligned(dst + 56, v7);
}

// 0 <= count <= 32.
inline void FillPatternSmall(Byte* dst, Uint64 pattern, Size count) noexcept {
    if (count == 0) {
        return;
    }
    if (count >= 16) {
        StoreU64Unaligned(dst, pattern);
        StoreU64Unaligned(dst + 8, pattern);
        StoreU64Unaligned(dst + count - 16, pattern);
        StoreU64Unaligned(dst + count - 8, pattern);
    } else if (count >= 8) {
        StoreU64Unaligned(dst, pattern);
        StoreU64Unaligned(dst + count - 8, pattern);
    } else if (count >= 4) {
        const Uint32 pattern32 = static_cast<Uint32>(pattern);
        StoreU32Unaligned(dst, pattern32);
        StoreU32Unaligned(dst + count - 4, pattern32);
    } else if (count >= 2) {
        const Uint16 pattern16 = static_cast<Uint16>(pattern);
        StoreU16Unaligned(dst, pattern16);
        StoreU16Unaligned(dst + count - 2, pattern16);
    } else {
        dst[0] = static_cast<Byte>(static_cast<Uint8>(pattern & 0xFFu));
    }
}

inline Size FirstDifferingByte(Uint64 bits) noexcept {
#if defined(__GNUC__) || defined(__clang__)
#  if defined(__BYTE_ORDER__) && defined(__ORDER_BIG_ENDIAN__) && \
      (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
    return static_cast<Size>(
               __builtin_clzll(static_cast<unsigned long long>(bits))) >> 3;
#  else
    return static_cast<Size>(
               __builtin_ctzll(static_cast<unsigned long long>(bits))) >> 3;
#  endif
#else
    (void)bits;
    return 0;
#endif
}

inline Size FirstDifferingByte32(Uint32 bits) noexcept {
#if defined(__GNUC__) || defined(__clang__)
#  if defined(__BYTE_ORDER__) && defined(__ORDER_BIG_ENDIAN__) && \
      (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
    return static_cast<Size>(__builtin_clz(static_cast<unsigned int>(bits))) >> 3;
#  else
    return static_cast<Size>(__builtin_ctz(static_cast<unsigned int>(bits))) >> 3;
#  endif
#else
    (void)bits;
    return 0;
#endif
}

inline Size FirstDifferingByte16(Uint16 bits) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    return static_cast<Size>(__builtin_ctz(static_cast<unsigned int>(bits))) >> 3;
#else
    (void)bits;
    return 0;
#endif
}

// 0 <= count <= 32.
inline bool EqualUpTo16(const Byte* a, const Byte* b, Size count) noexcept {
    if (count >= 8) {
        if (LoadU64Unaligned(a) != LoadU64Unaligned(b)) {
            return false;
        }
        if (count == 8) {
            return true;
        }
        return LoadU64Unaligned(a + count - 8) ==
               LoadU64Unaligned(b + count - 8);
    }
    if (count >= 4) {
        if (LoadU32Unaligned(a) != LoadU32Unaligned(b)) {
            return false;
        }
        if (count == 4) {
            return true;
        }
        return LoadU32Unaligned(a + count - 4) ==
               LoadU32Unaligned(b + count - 4);
    }
    if (count >= 2) {
        if (LoadU16Unaligned(a) != LoadU16Unaligned(b)) {
            return false;
        }
        if (count == 2) {
            return true;
        }
        return LoadU16Unaligned(a + count - 2) ==
               LoadU16Unaligned(b + count - 2);
    }
    if (count == 0) {
        return true;
    }
    return a[0] == b[0];
}

// 0 <= count <= 32.
inline bool EqualUpTo32(const Byte* a, const Byte* b, Size count) noexcept {
    if (count <= 16) {
        return EqualUpTo16(a, b, count);
    }
    const Uint64 d0 = LoadU64Unaligned(a) ^ LoadU64Unaligned(b);
    const Uint64 d1 = LoadU64Unaligned(a + 8) ^ LoadU64Unaligned(b + 8);
    const Uint64 d2 =
        LoadU64Unaligned(a + count - 16) ^ LoadU64Unaligned(b + count - 16);
    const Uint64 d3 =
        LoadU64Unaligned(a + count - 8) ^ LoadU64Unaligned(b + count - 8);
    return (d0 | d1 | d2 | d3) == 0;
}

// 0 <= count <= 16. No out-of-bounds reads.
inline int CompareSmall(const Byte* left, const Byte* right, Size count) noexcept {
    if (count == 0) {
        return 0;
    }
#if defined(__GNUC__) || defined(__clang__)
    if (count >= 8) {
        const Uint64 head = LoadU64Unaligned(left) ^ LoadU64Unaligned(right);
        if (head != 0) {
            const Size offset = FirstDifferingByte(head);
            const unsigned char lb = static_cast<unsigned char>(left[offset]);
            const unsigned char rb = static_cast<unsigned char>(right[offset]);
            return lb < rb ? -1 : 1;
        }
        if (count == 8) {
            return 0;
        }
        const Size tailStart = count - 8;
        const Uint64 tail = LoadU64Unaligned(left + tailStart) ^
                            LoadU64Unaligned(right + tailStart);
        if (tail != 0) {
            const Size offset = tailStart + FirstDifferingByte(tail);
            const unsigned char lb = static_cast<unsigned char>(left[offset]);
            const unsigned char rb = static_cast<unsigned char>(right[offset]);
            return lb < rb ? -1 : 1;
        }
        return 0;
    }
    if (count >= 4) {
        const Uint32 head = LoadU32Unaligned(left) ^ LoadU32Unaligned(right);
        if (head != 0) {
            const Size offset = FirstDifferingByte32(head);
            const unsigned char lb = static_cast<unsigned char>(left[offset]);
            const unsigned char rb = static_cast<unsigned char>(right[offset]);
            return lb < rb ? -1 : 1;
        }
        if (count == 4) {
            return 0;
        }
        const Size tailStart = count - 4;
        const Uint32 tail = LoadU32Unaligned(left + tailStart) ^
                            LoadU32Unaligned(right + tailStart);
        if (tail != 0) {
            const Size offset = tailStart + FirstDifferingByte32(tail);
            const unsigned char lb = static_cast<unsigned char>(left[offset]);
            const unsigned char rb = static_cast<unsigned char>(right[offset]);
            return lb < rb ? -1 : 1;
        }
        return 0;
    }
    if (count >= 2) {
        const Uint16 head = LoadU16Unaligned(left) ^ LoadU16Unaligned(right);
        if (head != 0) {
            const Size offset = FirstDifferingByte16(head);
            const unsigned char lb = static_cast<unsigned char>(left[offset]);
            const unsigned char rb = static_cast<unsigned char>(right[offset]);
            return lb < rb ? -1 : 1;
        }
        if (count == 2) {
            return 0;
        }
        const Size tailStart = count - 2;
        const Uint16 tail = LoadU16Unaligned(left + tailStart) ^
                            LoadU16Unaligned(right + tailStart);
        if (tail != 0) {
            const Size offset = tailStart + FirstDifferingByte16(tail);
            const unsigned char lb = static_cast<unsigned char>(left[offset]);
            const unsigned char rb = static_cast<unsigned char>(right[offset]);
            return lb < rb ? -1 : 1;
        }
        return 0;
    }
    const unsigned char lb = static_cast<unsigned char>(left[0]);
    const unsigned char rb = static_cast<unsigned char>(right[0]);
    return lb < rb ? -1 : (lb > rb ? 1 : 0);
#else
    for (Size i = 0; i < count; ++i) {
        const unsigned char lb = static_cast<unsigned char>(left[i]);
        const unsigned char rb = static_cast<unsigned char>(right[i]);
        if (lb != rb) {
            return lb < rb ? -1 : 1;
        }
    }
    return 0;
#endif
}

// 0 <= count <= 16.
inline const Byte* FindByteSmall(const Byte* bytes, Uint8 target, Size count) noexcept {
#if (defined(__GNUC__) || defined(__clang__)) && \
    defined(__BYTE_ORDER__) && defined(__ORDER_LITTLE_ENDIAN__) && \
    (__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__)
    if (count >= 8) {
        const Uint64 pattern =
            static_cast<Uint64>(target) * static_cast<Uint64>(0x0101010101010101ULL);
        const Uint64 value = LoadU64Unaligned(bytes) ^ pattern;
        const Uint64 match =
            (value - static_cast<Uint64>(0x0101010101010101ULL)) & ~value &
            static_cast<Uint64>(0x8080808080808080ULL);
        if (match != 0) {
            return bytes + FirstDifferingByte(match);
        }
        if (count == 8) {
            return nullptr;
        }
        const Size tailStart = count - 8;
        const Uint64 tailValue = LoadU64Unaligned(bytes + tailStart) ^ pattern;
        const Uint64 tailMatch =
            (tailValue - static_cast<Uint64>(0x0101010101010101ULL)) &
            ~tailValue & static_cast<Uint64>(0x8080808080808080ULL);
        if (tailMatch != 0) {
            return bytes + tailStart + FirstDifferingByte(tailMatch);
        }
        return nullptr;
    }
#endif
    for (Size i = 0; i < count; ++i) {
        if (bytes[i] == target) {
            return bytes + i;
        }
    }
    return nullptr;
}

FTL_MEM_NO_BUILTIN
inline void CopyScalar(Byte* dst, const Byte* src, Size count) noexcept {
    if (count <= 16) {
        CopySmall(dst, src, count);
        return;
    }
    if (count <= 32) {
        CopyUpTo32(dst, src, count);
        return;
    }
    if (count <= 64) {
        const Uint64 a0 = LoadU64Unaligned(src);
        const Uint64 a1 = LoadU64Unaligned(src + 8);
        const Uint64 a2 = LoadU64Unaligned(src + 16);
        const Uint64 a3 = LoadU64Unaligned(src + 24);
        const Uint64 b0 = LoadU64Unaligned(src + count - 32);
        const Uint64 b1 = LoadU64Unaligned(src + count - 24);
        const Uint64 b2 = LoadU64Unaligned(src + count - 16);
        const Uint64 b3 = LoadU64Unaligned(src + count - 8);
        StoreU64Unaligned(dst, a0);
        StoreU64Unaligned(dst + 8, a1);
        StoreU64Unaligned(dst + 16, a2);
        StoreU64Unaligned(dst + 24, a3);
        StoreU64Unaligned(dst + count - 32, b0);
        StoreU64Unaligned(dst + count - 24, b1);
        StoreU64Unaligned(dst + count - 16, b2);
        StoreU64Unaligned(dst + count - 8, b3);
        return;
    }
    Size i = 0;
    for (; i + 128 <= count; i += 128) {
        CopyChunk64(dst + i, src + i);
        CopyChunk64(dst + i + 64, src + i + 64);
    }
    if (i + 64 <= count) {
        CopyChunk64(dst + i, src + i);
        i += 64;
    }
    if (i < count) {
        CopyChunk64(dst + count - 64, src + count - 64);
    }
}

// Forward copy for overlapping ranges with dst < src.
FTL_MEM_NO_BUILTIN
inline void CopyForwardOverlapScalar(Byte* dst, const Byte* src, Size count) noexcept {
    if (count <= 32) {
        CopyUpTo32(dst, src, count);
        return;
    }
    Size i = 0;
    for (; i + 64 <= count; i += 64) {
        CopyChunk64(dst + i, src + i);
    }
    for (; i + 8 <= count; i += 8) {
        const Uint64 v = LoadU64Unaligned(src + i);
        StoreU64Unaligned(dst + i, v);
    }
    if (i < count) {
        CopyBytesForward(dst + i, src + i, count - i);
    }
}

// Backward copy for overlapping ranges with dst > src.
FTL_MEM_NO_BUILTIN
inline void CopyBackwardScalar(Byte* dst, const Byte* src, Size count) noexcept {
    if (count <= 32) {
        CopyUpTo32(dst, src, count);
        return;
    }
    Size i = count;
    for (; i >= 64; i -= 64) {
        CopyChunk64(dst + i - 64, src + i - 64);
    }
    for (; i >= 8; i -= 8) {
        const Uint64 v = LoadU64Unaligned(src + i - 8);
        StoreU64Unaligned(dst + i - 8, v);
    }
    if (i > 0) {
        CopyBytesBackward(dst, src, i);
    }
}

FTL_MEM_NO_BUILTIN
inline void FillPatternScalar(Byte* dst, Uint64 pattern, Size count) noexcept {
    if (count <= 32) {
        FillPatternSmall(dst, pattern, count);
        return;
    }
    Size i = 0;
    for (; i + 64 <= count; i += 64) {
        StoreU64Unaligned(dst + i, pattern);
        StoreU64Unaligned(dst + i + 8, pattern);
        StoreU64Unaligned(dst + i + 16, pattern);
        StoreU64Unaligned(dst + i + 24, pattern);
        StoreU64Unaligned(dst + i + 32, pattern);
        StoreU64Unaligned(dst + i + 40, pattern);
        StoreU64Unaligned(dst + i + 48, pattern);
        StoreU64Unaligned(dst + i + 56, pattern);
    }
    for (; i + 8 <= count; i += 8) {
        StoreU64Unaligned(dst + i, pattern);
    }
    if (i < count) {
        StoreU64Unaligned(dst + count - 8, pattern);
    }
}

FTL_MEM_NO_BUILTIN
inline void FillScalar(Byte* dst, Uint8 value, Size count) noexcept {
    const Uint64 pattern =
        static_cast<Uint64>(value) * static_cast<Uint64>(0x0101010101010101ULL);
    FillPatternScalar(dst, pattern, count);
}

FTL_MEM_NO_BUILTIN
inline void ZeroScalar(Byte* dst, Size count) noexcept {
    FillPatternScalar(dst, 0, count);
}

FTL_MEM_NO_BUILTIN
inline bool EqualScalar(const Byte* a, const Byte* b, Size count) noexcept {
    if (count <= 32) {
        return EqualUpTo32(a, b, count);
    }
    Size i = 0;
    for (; i + 32 <= count; i += 32) {
        const Uint64 d0 = LoadU64Unaligned(a + i) ^ LoadU64Unaligned(b + i);
        const Uint64 d1 =
            LoadU64Unaligned(a + i + 8) ^ LoadU64Unaligned(b + i + 8);
        const Uint64 d2 =
            LoadU64Unaligned(a + i + 16) ^ LoadU64Unaligned(b + i + 16);
        const Uint64 d3 =
            LoadU64Unaligned(a + i + 24) ^ LoadU64Unaligned(b + i + 24);
        if ((d0 | d1 | d2 | d3) != 0) {
            return false;
        }
    }
    for (; i + 8 <= count; i += 8) {
        if (LoadU64Unaligned(a + i) != LoadU64Unaligned(b + i)) {
            return false;
        }
    }
    if (i < count) {
        return LoadU64Unaligned(a + count - 8) ==
               LoadU64Unaligned(b + count - 8);
    }
    return true;
}

FTL_MEM_NO_BUILTIN
inline int CompareScalar(const Byte* left, const Byte* right, Size count) noexcept {
    if (count <= 16) {
        return CompareSmall(left, right, count);
    }
    Size i = 0;
#if defined(__GNUC__) || defined(__clang__)
    for (; i + 8 <= count; i += 8) {
        const Uint64 l = LoadU64Unaligned(left + i);
        const Uint64 r = LoadU64Unaligned(right + i);
        const Uint64 diff = l ^ r;
        if (diff != 0) {
            const Size offset = i + FirstDifferingByte(diff);
            const unsigned char lb = static_cast<unsigned char>(left[offset]);
            const unsigned char rb = static_cast<unsigned char>(right[offset]);
            return lb < rb ? -1 : 1;
        }
    }
#endif
    for (; i < count; ++i) {
        const unsigned char l = static_cast<unsigned char>(left[i]);
        const unsigned char r = static_cast<unsigned char>(right[i]);
        if (l != r) {
            return l < r ? -1 : 1;
        }
    }
    return 0;
}

FTL_MEM_NO_BUILTIN
inline const Byte* FindByteScalar(const Byte* bytes, Uint8 target, Size count) noexcept {
    if (count <= 16) {
        return FindByteSmall(bytes, target, count);
    }
#if (defined(__GNUC__) || defined(__clang__)) && \
    defined(__BYTE_ORDER__) && defined(__ORDER_LITTLE_ENDIAN__) && \
    (__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__)
    const Uint64 pattern =
        static_cast<Uint64>(target) * static_cast<Uint64>(0x0101010101010101ULL);
    const Uint64 ones = static_cast<Uint64>(0x0101010101010101ULL);
    const Uint64 highs = static_cast<Uint64>(0x8080808080808080ULL);
    Size i = 0;
    for (; i + 8 <= count; i += 8) {
        const Uint64 value = LoadU64Unaligned(bytes + i) ^ pattern;
        const Uint64 match = (value - ones) & ~value & highs;
        if (match != 0) {
            return bytes + i + FirstDifferingByte(match);
        }
    }
    for (; i < count; ++i) {
        if (bytes[i] == target) {
            return bytes + i;
        }
    }
#else
    Size i = 0;
    for (; i < count; ++i) {
        if (bytes[i] == target) {
            return bytes + i;
        }
    }
#endif
    return nullptr;
}

#if defined(FTL_MEM_INTERNAL_AVX2)

inline Uint64 ReadXcr0() noexcept {
    Uint32 low = 0;
    Uint32 high = 0;
    __asm__ __volatile__("xgetbv" : "=a"(low), "=d"(high) : "c"(0));
    return (static_cast<Uint64>(high) << 32) | low;
}

// Requires CPUID AVX, OSXSAVE and XCR0[2:1] set by the OS.
// Kept out of line so the hot dispatch check stays a single state load.
inline __attribute__((noinline)) bool DetectAvx2() noexcept {
    if (__get_cpuid_max(0, nullptr) < 7) {
        return false;
    }
    unsigned int eax = 0;
    unsigned int ebx = 0;
    unsigned int ecx = 0;
    unsigned int edx = 0;
    if (__get_cpuid(1, &eax, &ebx, &ecx, &edx) == 0) {
        return false;
    }
    const bool osxsave = (ecx & (1u << 27)) != 0;
    const bool avx = (ecx & (1u << 28)) != 0;
    if (!osxsave || !avx) {
        return false;
    }
    if ((ReadXcr0() & 0x6u) != 0x6u) {
        return false;
    }
    __cpuid_count(7, 0, eax, ebx, ecx, edx);
    return (ebx & (1u << 5)) != 0;
}

// 0 = unresolved, 1 = AVX2 enabled, 2 = AVX2 disabled. Resolved lazily on
// first use so headers do not add one constructor entry per translation unit.
inline int gAvx2State = 0;

inline __attribute__((noinline)) int InitAvx2StateOnce() noexcept {
    const int state = DetectAvx2() ? 1 : 2;
    __atomic_store_n(&gAvx2State, state, __ATOMIC_RELEASE);
    return state;
}

inline bool Avx2Supported() noexcept {
    int state = __atomic_load_n(&gAvx2State, __ATOMIC_ACQUIRE);
    if (state == 0) [[unlikely]] {
        state = InitAvx2StateOnce();
    }
    return state == 1;
}

inline constexpr Size Avx2Threshold = static_cast<Size>(FTL_MEM_AVX2_THRESHOLD);
inline constexpr Size Avx2ScanThreshold =
    static_cast<Size>(FTL_MEM_AVX2_SCAN_THRESHOLD);

FTL_MEM_INTERNAL_TARGET_AVX2
__attribute__((noinline))
inline void CopyAvx2(Byte* dst, const Byte* src, Size count) noexcept {
    if (count == 0) {
        return;
    }
    Size i = 0;
    const Size head = static_cast<Size>(
        (static_cast<UintPtr>(0) - reinterpret_cast<UintPtr>(dst)) & 31u);
    if (head >= count) {
        CopyUpTo32(dst, src, count);
        return;
    }
    if (head != 0) {
        CopyUpTo32(dst, src, head);
        i = head;
    }
    for (; i + 128 <= count; i += 128) {
        const __m256i v0 = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(src + i));
        const __m256i v1 = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(src + i + 32));
        const __m256i v2 = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(src + i + 64));
        const __m256i v3 = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(src + i + 96));
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i), v0);
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 32), v1);
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 64), v2);
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 96), v3);
    }
    for (; i + 32 <= count; i += 32) {
        const __m256i v = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(src + i));
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i), v);
    }
    if (i < count) {
        CopyUpTo32(dst + i, src + i, count - i);
    }
    _mm256_zeroupper();
}

FTL_MEM_INTERNAL_TARGET_AVX2
inline void CopyForwardOverlapAvx2(Byte* dst, const Byte* src, Size count) noexcept {
    if (count == 0) {
        return;
    }
    const Size head = static_cast<Size>(
        (static_cast<UintPtr>(0) - reinterpret_cast<UintPtr>(dst)) & 31u);
    if (head >= count) {
        CopyUpTo32(dst, src, count);
        return;
    }
    Size i = 0;
    if (head != 0) {
        CopyUpTo32(dst, src, head);
        i = head;
    }
    for (; i + 256 <= count; i += 256) {
        const __m256i v0 = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(src + i));
        const __m256i v1 = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(src + i + 32));
        const __m256i v2 = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(src + i + 64));
        const __m256i v3 = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(src + i + 96));
        const __m256i v4 = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(src + i + 128));
        const __m256i v5 = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(src + i + 160));
        const __m256i v6 = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(src + i + 192));
        const __m256i v7 = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(src + i + 224));
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i), v0);
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 32), v1);
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 64), v2);
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 96), v3);
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 128), v4);
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 160), v5);
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 192), v6);
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 224), v7);
    }
    for (; i + 32 <= count; i += 32) {
        const __m256i v = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(src + i));
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i), v);
    }
    if (i < count) {
        CopyUpTo32(dst + i, src + i, count - i);
    }
    _mm256_zeroupper();
}

FTL_MEM_INTERNAL_TARGET_AVX2
inline void CopyBackwardAvx2(Byte* dst, const Byte* src, Size count) noexcept {
    if (count == 0) {
        return;
    }
    const UintPtr endAddress =
        reinterpret_cast<UintPtr>(dst) + static_cast<UintPtr>(count);
    Size head = static_cast<Size>(endAddress & 31u);
    if (head > count) {
        head = count;
    }
    Size i = count;
    if (head != 0) {
        CopyUpTo32(dst + count - head, src + count - head, head);
        i = count - head;
    }
    for (; i >= 128; i -= 128) {
        const __m256i v0 = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(src + i - 128));
        const __m256i v1 = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(src + i - 96));
        const __m256i v2 = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(src + i - 64));
        const __m256i v3 = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(src + i - 32));
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i - 128), v0);
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i - 96), v1);
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i - 64), v2);
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i - 32), v3);
    }
    for (; i >= 32; i -= 32) {
        const __m256i v = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(src + i - 32));
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i - 32), v);
    }
    if (i > 0) {
        CopyUpTo32(dst, src, i);
    }
    _mm256_zeroupper();
}

FTL_MEM_INTERNAL_TARGET_AVX2
inline void FillAvx2(Byte* dst, Uint8 value, Size count) noexcept {
    if (count == 0) {
        return;
    }
    const Uint64 pattern64 =
        static_cast<Uint64>(value) * static_cast<Uint64>(0x0101010101010101ULL);
    const __m256i pattern = _mm256_set1_epi8(static_cast<char>(value));
    const Size head = static_cast<Size>(
        (static_cast<UintPtr>(0) - reinterpret_cast<UintPtr>(dst)) & 31u);
    if (head >= count) {
        FillPatternSmall(dst, pattern64, count);
        return;
    }
    Size i = 0;
    if (head != 0) {
        FillPatternSmall(dst, pattern64, head);
        i = head;
    }
    for (; i + 256 <= count; i += 256) {
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i), pattern);
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 32), pattern);
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 64), pattern);
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 96), pattern);
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 128), pattern);
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 160), pattern);
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 192), pattern);
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 224), pattern);
    }
    for (; i + 32 <= count; i += 32) {
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i), pattern);
    }
    if (i < count) {
        FillPatternSmall(dst + i, pattern64, count - i);
    }
    _mm256_zeroupper();
}

FTL_MEM_INTERNAL_TARGET_AVX2
inline void ZeroAvx2(Byte* dst, Size count) noexcept {
    if (count == 0) {
        return;
    }
    const __m256i zero = _mm256_setzero_si256();
    const Size head = static_cast<Size>(
        (static_cast<UintPtr>(0) - reinterpret_cast<UintPtr>(dst)) & 31u);
    if (head >= count) {
        FillPatternSmall(dst, 0, count);
        return;
    }
    Size i = 0;
    if (head != 0) {
        FillPatternSmall(dst, 0, head);
        i = head;
    }
    for (; i + 256 <= count; i += 256) {
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i), zero);
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 32), zero);
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 64), zero);
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 96), zero);
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 128), zero);
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 160), zero);
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 192), zero);
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i + 224), zero);
    }
    for (; i + 32 <= count; i += 32) {
        _mm256_store_si256(reinterpret_cast<__m256i*>(dst + i), zero);
    }
    if (i < count) {
        FillPatternSmall(dst + i, 0, count - i);
    }
    _mm256_zeroupper();
}

FTL_MEM_INTERNAL_TARGET_AVX2
inline bool EqualAvx2(const Byte* a, const Byte* b, Size count) noexcept {
    if (count < 32) {
        return EqualUpTo32(a, b, count);
    }
    Size i = 0;
    __m256i diff = _mm256_setzero_si256();
    for (; i + 64 <= count; i += 64) {
        const __m256i d0 = _mm256_xor_si256(
            _mm256_loadu_si256(reinterpret_cast<const __m256i*>(a + i)),
            _mm256_loadu_si256(reinterpret_cast<const __m256i*>(b + i)));
        const __m256i d1 = _mm256_xor_si256(
            _mm256_loadu_si256(reinterpret_cast<const __m256i*>(a + i + 32)),
            _mm256_loadu_si256(reinterpret_cast<const __m256i*>(b + i + 32)));
        diff = _mm256_or_si256(diff, _mm256_or_si256(d0, d1));
    }
    if (i + 32 <= count) {
        const __m256i d = _mm256_xor_si256(
            _mm256_loadu_si256(reinterpret_cast<const __m256i*>(a + i)),
            _mm256_loadu_si256(reinterpret_cast<const __m256i*>(b + i)));
        diff = _mm256_or_si256(diff, d);
        i += 32;
    }
    if (i < count) {
        const __m256i d = _mm256_xor_si256(
            _mm256_loadu_si256(
                reinterpret_cast<const __m256i*>(a + count - 32)),
            _mm256_loadu_si256(
                reinterpret_cast<const __m256i*>(b + count - 32)));
        diff = _mm256_or_si256(diff, d);
    }
    const bool equal = _mm256_testz_si256(diff, diff) != 0;
    _mm256_zeroupper();
    return equal;
}

FTL_MEM_INTERNAL_TARGET_AVX2
inline int CompareAvx2(const Byte* left, const Byte* right, Size count) noexcept {
    Size i = 0;
    for (; i + 32 <= count; i += 32) {
        const __m256i l = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(left + i));
        const __m256i r = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(right + i));
        const __m256i equal = _mm256_cmpeq_epi8(l, r);
        const unsigned mask =
            ~static_cast<unsigned>(_mm256_movemask_epi8(equal));
        if (mask != 0u) {
            const Size offset = static_cast<Size>(__builtin_ctz(mask));
            const unsigned char lb =
                static_cast<unsigned char>(left[i + offset]);
            const unsigned char rb =
                static_cast<unsigned char>(right[i + offset]);
            _mm256_zeroupper();
            return lb < rb ? -1 : 1;
        }
    }
    _mm256_zeroupper();
    return CompareScalar(left + i, right + i, count - i);
}

FTL_MEM_INTERNAL_TARGET_AVX2
inline const Byte* FindByteAvx2(const Byte* bytes, Uint8 target, Size count) noexcept {
    if (count < 32) {
        if (count <= 16) {
            return FindByteSmall(bytes, target, count);
        }
        const __m128i needle = _mm_set1_epi8(static_cast<char>(target));
        const __m128i head = _mm_loadu_si128(
            reinterpret_cast<const __m128i*>(bytes));
        unsigned match = static_cast<unsigned>(_mm_movemask_epi8(
            _mm_cmpeq_epi8(head, needle)));
        if (match != 0u) {
            return bytes + __builtin_ctz(match);
        }
        const Size tailStart = count - 16;
        const __m128i tail = _mm_loadu_si128(
            reinterpret_cast<const __m128i*>(bytes + tailStart));
        match = static_cast<unsigned>(_mm_movemask_epi8(
            _mm_cmpeq_epi8(tail, needle)));
        if (match != 0u) {
            return bytes + tailStart + __builtin_ctz(match);
        }
        return nullptr;
    }
    const __m256i needle = _mm256_set1_epi8(static_cast<char>(target));
    Size i = 0;
    for (; i + 64 <= count; i += 64) {
        const __m256i v0 = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(bytes + i));
        const __m256i v1 = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(bytes + i + 32));
        const unsigned m0 = static_cast<unsigned>(_mm256_movemask_epi8(
            _mm256_cmpeq_epi8(v0, needle)));
        const unsigned m1 = static_cast<unsigned>(_mm256_movemask_epi8(
            _mm256_cmpeq_epi8(v1, needle)));
        if ((m0 | m1) != 0u) {
            const Size base = i + (m0 != 0u ? 0u : 32u);
            const unsigned mask = m0 != 0u ? m0 : m1;
            _mm256_zeroupper();
            return bytes + base + __builtin_ctz(mask);
        }
    }
    if (i + 32 <= count) {
        const __m256i v = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(bytes + i));
        const unsigned m = static_cast<unsigned>(_mm256_movemask_epi8(
            _mm256_cmpeq_epi8(v, needle)));
        if (m != 0u) {
            _mm256_zeroupper();
            return bytes + i + __builtin_ctz(m);
        }
        i += 32;
    }
    if (i < count) {
        const Size tailStart = count - 32;
        const __m256i v = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(bytes + tailStart));
        const unsigned m = static_cast<unsigned>(_mm256_movemask_epi8(
            _mm256_cmpeq_epi8(v, needle)));
        if (m != 0u) {
            _mm256_zeroupper();
            return bytes + tailStart + __builtin_ctz(m);
        }
    }
    _mm256_zeroupper();
    return nullptr;
}

#else

inline bool Avx2Supported() noexcept {
    return false;
}

#endif

inline void CopyOverlapForward(Byte* dst, const Byte* src, Size count) noexcept {
#if defined(FTL_MEM_INTERNAL_AVX2)
    if (count >= Avx2Threshold && Avx2Supported()) {
        CopyForwardOverlapAvx2(dst, src, count);
        return;
    }
#endif
    CopyForwardOverlapScalar(dst, src, count);
}

inline void CopyOverlapBackward(Byte* dst, const Byte* src, Size count) noexcept {
#if defined(FTL_MEM_INTERNAL_AVX2)
    if (count >= Avx2Threshold && Avx2Supported()) {
        CopyBackwardAvx2(dst, src, count);
        return;
    }
#endif
    CopyBackwardScalar(dst, src, count);
}

} // namespace detail

inline Uint64 LoadU64(const void* p) noexcept {
    return detail::LoadU64Unaligned(p);
}

inline void StoreU64(void* p, Uint64 value) noexcept {
    detail::StoreU64Unaligned(p, value);
}

inline void* Copy(void* dst, const void* src, Size count) noexcept {
    if (count == 0) {
        return dst;
    }
    Byte* d = static_cast<Byte*>(dst);
    const Byte* s = static_cast<const Byte*>(src);
    if (count <= 32) {
        detail::CopyUpTo32(d, s, count);
        return dst;
    }
#if defined(FTL_MEM_INTERNAL_AVX2)
    if (count >= detail::Avx2Threshold && detail::Avx2Supported()) {
        detail::CopyAvx2(d, s, count);
        return dst;
    }
#endif
    detail::CopyScalar(d, s, count);
    return dst;
}

inline void* Move(void* dst, const void* src, Size count) noexcept {
    if (count == 0) {
        return dst;
    }
    Byte* d = static_cast<Byte*>(dst);
    const Byte* s = static_cast<const Byte*>(src);
    if (count <= 32) {
        detail::CopyUpTo32(d, s, count);
        return dst;
    }
    const UintPtr destination = reinterpret_cast<UintPtr>(d);
    const UintPtr source = reinterpret_cast<UintPtr>(s);
    if (destination == source) {
        return dst;
    }
    if (destination > source) {
        if (static_cast<Size>(destination - source) < count) {
            detail::CopyOverlapBackward(d, s, count);
            return dst;
        }
        return Copy(dst, src, count);
    }
    if (static_cast<Size>(source - destination) < count) {
        detail::CopyOverlapForward(d, s, count);
        return dst;
    }
    return Copy(dst, src, count);
}

inline void* Fill(void* dst, int value, Size count) noexcept {
    if (count == 0) {
        return dst;
    }
    Byte* d = static_cast<Byte*>(dst);
    const Uint8 byteValue = static_cast<Uint8>(value & 0xFF);
    if (count <= 64) {
        const Uint64 pattern =
            static_cast<Uint64>(byteValue) *
            static_cast<Uint64>(0x0101010101010101ULL);
        if (count <= 32) {
            detail::FillPatternSmall(d, pattern, count);
        } else {
            const Uint64 v0 = pattern;
            const Size tail = count - 32;
            detail::StoreU64Unaligned(d, v0);
            detail::StoreU64Unaligned(d + 8, v0);
            detail::StoreU64Unaligned(d + 16, v0);
            detail::StoreU64Unaligned(d + 24, v0);
            detail::StoreU64Unaligned(d + tail, v0);
            detail::StoreU64Unaligned(d + tail + 8, v0);
            detail::StoreU64Unaligned(d + tail + 16, v0);
            detail::StoreU64Unaligned(d + tail + 24, v0);
        }
        return dst;
    }
#if defined(FTL_MEM_INTERNAL_AVX2)
    if (count >= detail::Avx2Threshold && detail::Avx2Supported()) {
        detail::FillAvx2(d, byteValue, count);
        return dst;
    }
#endif
    detail::FillScalar(d, byteValue, count);
    return dst;
}

inline void* Zero(void* dst, Size count) noexcept {
    if (count == 0) {
        return dst;
    }
    Byte* d = static_cast<Byte*>(dst);
    if (count <= 64) {
        if (count <= 32) {
            detail::FillPatternSmall(d, 0, count);
        } else {
            const Size tail = count - 32;
            detail::StoreU64Unaligned(d, 0);
            detail::StoreU64Unaligned(d + 8, 0);
            detail::StoreU64Unaligned(d + 16, 0);
            detail::StoreU64Unaligned(d + 24, 0);
            detail::StoreU64Unaligned(d + tail, 0);
            detail::StoreU64Unaligned(d + tail + 8, 0);
            detail::StoreU64Unaligned(d + tail + 16, 0);
            detail::StoreU64Unaligned(d + tail + 24, 0);
        }
        return dst;
    }
#if defined(FTL_MEM_INTERNAL_AVX2)
    if (count >= detail::Avx2Threshold && detail::Avx2Supported()) {
        detail::ZeroAvx2(d, count);
        return dst;
    }
#endif
    detail::ZeroScalar(d, count);
    return dst;
}

inline bool Equal(const void* a, const void* b, Size count) noexcept {
    const Byte* pa = static_cast<const Byte*>(a);
    const Byte* pb = static_cast<const Byte*>(b);
    if (count <= 32) {
        return detail::EqualUpTo32(pa, pb, count);
    }
#if defined(FTL_MEM_INTERNAL_AVX2)
    if (count >= detail::Avx2ScanThreshold && detail::Avx2Supported()) {
        return detail::EqualAvx2(pa, pb, count);
    }
#endif
    return detail::EqualScalar(pa, pb, count);
}

inline int Compare(const void* lhs, const void* rhs, Size count) noexcept {
    const Byte* left = static_cast<const Byte*>(lhs);
    const Byte* right = static_cast<const Byte*>(rhs);
    if (count <= 16) {
        return detail::CompareSmall(left, right, count);
    }
#if defined(FTL_MEM_INTERNAL_AVX2)
    if (count >= detail::Avx2ScanThreshold && detail::Avx2Supported()) {
        return detail::CompareAvx2(left, right, count);
    }
#endif
    return detail::CompareScalar(left, right, count);
}

inline const void* FindByte(const void* data, int value, Size count) noexcept {
    const Byte* bytes = static_cast<const Byte*>(data);
    const Uint8 target = static_cast<Uint8>(value & 0xFF);
    if (count <= 16) {
        return detail::FindByteSmall(bytes, target, count);
    }
#if defined(FTL_MEM_INTERNAL_AVX2) && defined(__x86_64__) && \
    !defined(FTL_SIMD_DISABLE_SSE2)
    if (count <= 64) {
        const __m128i needle = _mm_set1_epi8(static_cast<char>(target));
        if (count <= 32) {
            const __m128i c0 = _mm_loadu_si128(
                reinterpret_cast<const __m128i*>(bytes));
            const __m128i c1 = _mm_loadu_si128(
                reinterpret_cast<const __m128i*>(bytes + count - 16));
            const unsigned m0 = static_cast<unsigned>(
                _mm_movemask_epi8(_mm_cmpeq_epi8(c0, needle)));
            const unsigned m1 = static_cast<unsigned>(
                _mm_movemask_epi8(_mm_cmpeq_epi8(c1, needle)));
            if (m0 != 0) {
                return bytes + static_cast<Size>(__builtin_ctz(m0));
            }
            if (m1 != 0) {
                return bytes + count - 16 + static_cast<Size>(__builtin_ctz(m1));
            }
            return nullptr;
        }
        const __m128i c0 = _mm_loadu_si128(
            reinterpret_cast<const __m128i*>(bytes));
        const unsigned m0 = static_cast<unsigned>(
            _mm_movemask_epi8(_mm_cmpeq_epi8(c0, needle)));
        if (m0 != 0) {
            return bytes + static_cast<Size>(__builtin_ctz(m0));
        }
        const __m128i c1 = _mm_loadu_si128(
            reinterpret_cast<const __m128i*>(bytes + 16));
        const unsigned m1 = static_cast<unsigned>(
            _mm_movemask_epi8(_mm_cmpeq_epi8(c1, needle)));
        if (m1 != 0) {
            return bytes + 16 + static_cast<Size>(__builtin_ctz(m1));
        }
        if (count <= 48) {
            const __m128i c2 = _mm_loadu_si128(
                reinterpret_cast<const __m128i*>(bytes + count - 16));
            const unsigned m2 = static_cast<unsigned>(
                _mm_movemask_epi8(_mm_cmpeq_epi8(c2, needle)));
            if (m2 != 0) {
                return bytes + count - 16 + static_cast<Size>(__builtin_ctz(m2));
            }
            return nullptr;
        }
        const __m128i c2 = _mm_loadu_si128(
            reinterpret_cast<const __m128i*>(bytes + 32));
        const unsigned m2 = static_cast<unsigned>(
            _mm_movemask_epi8(_mm_cmpeq_epi8(c2, needle)));
        if (m2 != 0) {
            return bytes + 32 + static_cast<Size>(__builtin_ctz(m2));
        }
        const __m128i c3 = _mm_loadu_si128(
            reinterpret_cast<const __m128i*>(bytes + count - 16));
        const unsigned m3 = static_cast<unsigned>(
            _mm_movemask_epi8(_mm_cmpeq_epi8(c3, needle)));
        if (m3 != 0) {
            return bytes + count - 16 + static_cast<Size>(__builtin_ctz(m3));
        }
        return nullptr;
    }
#endif
#if defined(FTL_MEM_INTERNAL_AVX2)
    if (detail::Avx2Supported()) {
        return detail::FindByteAvx2(bytes, target, count);
    }
#endif
    return detail::FindByteScalar(bytes, target, count);
}

inline void* FindByte(void* data, int value, Size count) noexcept {
    return const_cast<void*>(
        FindByte(static_cast<const void*>(data), value, count));
}

namespace detail {

inline const Byte* FindSubstringScalar(const Byte* bytes, Size size,
                                       const Byte* needle, Size needleSize,
                                       Size start) noexcept {
    const Size scanEnd = size - needleSize + 1;
    Size position = start;
    const Uint8 first = needle[0];
    while (position < scanEnd) {
        const Byte* candidate = FindByteScalar(
            bytes + position, first, scanEnd - position);
        if (candidate == nullptr) {
            return nullptr;
        }
        if (Equal(candidate + 1, needle + 1, needleSize - 1)) {
            return candidate;
        }
        position = static_cast<Size>(candidate - bytes) + 1;
    }
    return nullptr;
}

#if defined(FTL_MEM_INTERNAL_AVX2)

FTL_MEM_INTERNAL_TARGET_AVX2
inline const Byte* FindSubstringAvx2(const Byte* bytes, Size size,
                                     const Byte* needle, Size needleSize,
                                     Size start) noexcept {
    const Size scanEnd = size - needleSize + 1;
    const Uint8 first = needle[0];
    const __m256i firstVector = _mm256_set1_epi8(static_cast<char>(first));
    const __m256i secondVector =
        _mm256_set1_epi8(static_cast<char>(needle[1]));
    Size position = start;
    while (position + 32 <= scanEnd) {
        const __m256i data = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(bytes + position));
        const __m256i next = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(bytes + position + 1));
        unsigned mask = static_cast<unsigned>(_mm256_movemask_epi8(
            _mm256_and_si256(_mm256_cmpeq_epi8(data, firstVector),
                             _mm256_cmpeq_epi8(next, secondVector))));
        while (mask != 0u) {
            const unsigned offset =
                static_cast<unsigned>(__builtin_ctz(mask));
            const Byte* candidate = bytes + position + offset;
            if (Equal(candidate + 2, needle + 2, needleSize - 2)) {
                _mm256_zeroupper();
                return candidate;
            }
            mask &= mask - 1u;
        }
        position += 32u;
    }
    unsigned tailMask = 0u;
    Size tailStart = position;
    if (position < scanEnd) {
        tailStart = scanEnd - 32;
        const __m256i data = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(bytes + tailStart));
        const __m256i next = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(bytes + tailStart + 1));
        tailMask = static_cast<unsigned>(_mm256_movemask_epi8(
            _mm256_and_si256(_mm256_cmpeq_epi8(data, firstVector),
                             _mm256_cmpeq_epi8(next, secondVector))));
        const unsigned skip = static_cast<unsigned>(position - tailStart);
        tailMask &= (0xFFFFFFFFu << skip);
    }
    while (tailMask != 0u) {
        const unsigned offset = static_cast<unsigned>(__builtin_ctz(tailMask));
        const Byte* candidate = bytes + tailStart + offset;
        if (Equal(candidate + 2, needle + 2, needleSize - 2)) {
            _mm256_zeroupper();
            return candidate;
        }
        tailMask &= tailMask - 1u;
    }
    _mm256_zeroupper();
    return nullptr;
}

#endif

inline const Byte* FindSubstring(const Byte* bytes, Size size,
                                 const Byte* needle, Size needleSize,
                                 Size start) noexcept {
#if defined(FTL_MEM_INTERNAL_AVX2)
    const Size scanEnd = size - needleSize + 1;
    if (scanEnd - start >= 32 && Avx2Supported()) {
        return FindSubstringAvx2(bytes, size, needle, needleSize, start);
    }
#endif
    return FindSubstringScalar(bytes, size, needle, needleSize, start);
}

} // namespace detail

} // namespace ftl::mem

#if defined(FTL_MEM_INTERNAL_TARGET_AVX2)
#  undef FTL_MEM_INTERNAL_TARGET_AVX2
#endif
#if defined(FTL_MEM_INTERNAL_AVX2)
#  undef FTL_MEM_INTERNAL_AVX2
#endif
#undef FTL_MEM_NO_BUILTIN
