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

FTL_MEM_NO_BUILTIN
inline void CopyScalar(Byte* dst, const Byte* src, Size count) noexcept {
    Size i = 0;
    for (; i + 32 <= count; i += 32) {
        const Uint64 v0 = LoadU64Unaligned(src + i);
        const Uint64 v1 = LoadU64Unaligned(src + i + 8);
        const Uint64 v2 = LoadU64Unaligned(src + i + 16);
        const Uint64 v3 = LoadU64Unaligned(src + i + 24);
        StoreU64Unaligned(dst + i, v0);
        StoreU64Unaligned(dst + i + 8, v1);
        StoreU64Unaligned(dst + i + 16, v2);
        StoreU64Unaligned(dst + i + 24, v3);
    }
    for (; i + 8 <= count; i += 8) {
        StoreU64Unaligned(dst + i, LoadU64Unaligned(src + i));
    }
    if (i < count) {
        CopyBytesForward(dst + i, src + i, count - i);
    }
}

// Backward copy for overlapping ranges with dst > src.
FTL_MEM_NO_BUILTIN
inline void CopyBackwardScalar(Byte* dst, const Byte* src, Size count) noexcept {
    Size i = count;
    for (; i >= 32; i -= 32) {
        const Uint64 v0 = LoadU64Unaligned(src + i - 32);
        const Uint64 v1 = LoadU64Unaligned(src + i - 24);
        const Uint64 v2 = LoadU64Unaligned(src + i - 16);
        const Uint64 v3 = LoadU64Unaligned(src + i - 8);
        StoreU64Unaligned(dst + i - 32, v0);
        StoreU64Unaligned(dst + i - 24, v1);
        StoreU64Unaligned(dst + i - 16, v2);
        StoreU64Unaligned(dst + i - 8, v3);
    }
    for (; i >= 8; i -= 8) {
        StoreU64Unaligned(dst + i - 8, LoadU64Unaligned(src + i - 8));
    }
    if (i > 0) {
        CopyBytesBackward(dst, src, i);
    }
}

FTL_MEM_NO_BUILTIN
inline void FillScalar(Byte* dst, Uint8 value, Size count) noexcept {
    const Uint64 pattern = static_cast<Uint64>(value) * 0x0101010101010101ull;
    Size i = 0;
    for (; i + 8 <= count; i += 8) {
        StoreU64Unaligned(dst + i, pattern);
    }
    if (i < count) {
        FillBytes(dst + i, value, count - i);
    }
}

FTL_MEM_NO_BUILTIN
inline void ZeroScalar(Byte* dst, Size count) noexcept {
    Size i = 0;
    for (; i + 8 <= count; i += 8) {
        StoreU64Unaligned(dst + i, 0);
    }
    if (i < count) {
        FillBytes(dst + i, 0, count - i);
    }
}

#if defined(FTL_MEM_INTERNAL_AVX2)

inline Uint64 ReadXcr0() noexcept {
    Uint32 low = 0;
    Uint32 high = 0;
    __asm__ __volatile__("xgetbv" : "=a"(low), "=d"(high) : "c"(0));
    return (static_cast<Uint64>(high) << 32) | low;
}

// Requires CPUID AVX, OSXSAVE and XCR0[2:1] set by the OS.
inline bool DetectAvx2() noexcept {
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

inline int gAvx2State = -1;

inline bool Avx2Supported() noexcept {
    int state = __atomic_load_n(&gAvx2State, __ATOMIC_RELAXED);
    if (state < 0) {
        state = DetectAvx2() ? 1 : 0;
        __atomic_store_n(&gAvx2State, state, __ATOMIC_RELAXED);
    }
    return state != 0;
}

inline constexpr Size Avx2Threshold = static_cast<Size>(FTL_MEM_AVX2_THRESHOLD);

FTL_MEM_INTERNAL_TARGET_AVX2
inline void CopyAvx2(Byte* dst, const Byte* src, Size count) noexcept {
    Size i = 0;
    for (; i + 128 <= count; i += 128) {
        const __m256i v0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i));
        const __m256i v1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i + 32));
        const __m256i v2 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i + 64));
        const __m256i v3 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i + 96));
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i), v0);
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i + 32), v1);
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i + 64), v2);
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i + 96), v3);
    }
    for (; i + 32 <= count; i += 32) {
        const __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i));
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i), v);
    }
    if (i < count) {
        CopyScalar(dst + i, src + i, count - i);
    }
    _mm256_zeroupper();
}

FTL_MEM_INTERNAL_TARGET_AVX2
inline void FillAvx2(Byte* dst, Uint8 value, Size count) noexcept {
    const __m256i pattern = _mm256_set1_epi8(static_cast<char>(value));
    Size i = 0;
    for (; i + 128 <= count; i += 128) {
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i), pattern);
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i + 32), pattern);
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i + 64), pattern);
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i + 96), pattern);
    }
    for (; i + 32 <= count; i += 32) {
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i), pattern);
    }
    if (i < count) {
        FillScalar(dst + i, value, count - i);
    }
    _mm256_zeroupper();
}

FTL_MEM_INTERNAL_TARGET_AVX2
inline void ZeroAvx2(Byte* dst, Size count) noexcept {
    const __m256i zero = _mm256_setzero_si256();
    Size i = 0;
    for (; i + 128 <= count; i += 128) {
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i), zero);
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i + 32), zero);
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i + 64), zero);
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i + 96), zero);
    }
    for (; i + 32 <= count; i += 32) {
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i), zero);
    }
    if (i < count) {
        ZeroScalar(dst + i, count - i);
    }
    _mm256_zeroupper();
}

#else

inline bool Avx2Supported() noexcept {
    return false;
}

#endif

} // namespace detail

inline Uint64 LoadU64(const void* p) noexcept {
    return detail::LoadU64Unaligned(p);
}

inline void StoreU64(void* p, Uint64 value) noexcept {
    detail::StoreU64Unaligned(p, value);
}

FTL_MEM_NO_BUILTIN
inline void* Copy(void* dst, const void* src, Size count) noexcept {
    Byte* d = static_cast<Byte*>(dst);
    const Byte* s = static_cast<const Byte*>(src);
#if defined(FTL_MEM_INTERNAL_AVX2)
    if (count >= detail::Avx2Threshold && detail::Avx2Supported()) {
        detail::CopyAvx2(d, s, count);
        return dst;
    }
#endif
    detail::CopyScalar(d, s, count);
    return dst;
}

FTL_MEM_NO_BUILTIN
inline void* Move(void* dst, const void* src, Size count) noexcept {
    if (count == 0) {
        return dst;
    }
    const UintPtr destination = reinterpret_cast<UintPtr>(dst);
    const UintPtr source = reinterpret_cast<UintPtr>(src);
    if (destination > source && (destination - source) < count) {
        detail::CopyBackwardScalar(static_cast<Byte*>(dst), static_cast<const Byte*>(src), count);
        return dst;
    }
    return Copy(dst, src, count);
}

FTL_MEM_NO_BUILTIN
inline void* Fill(void* dst, int value, Size count) noexcept {
    Byte* d = static_cast<Byte*>(dst);
    const Uint8 byteValue = static_cast<Uint8>(value & 0xFF);
#if defined(FTL_MEM_INTERNAL_AVX2)
    if (count >= detail::Avx2Threshold && detail::Avx2Supported()) {
        detail::FillAvx2(d, byteValue, count);
        return dst;
    }
#endif
    detail::FillScalar(d, byteValue, count);
    return dst;
}

FTL_MEM_NO_BUILTIN
inline void* Zero(void* dst, Size count) noexcept {
    Byte* d = static_cast<Byte*>(dst);
#if defined(FTL_MEM_INTERNAL_AVX2)
    if (count >= detail::Avx2Threshold && detail::Avx2Supported()) {
        detail::ZeroAvx2(d, count);
        return dst;
    }
#endif
    detail::ZeroScalar(d, count);
    return dst;
}

FTL_MEM_NO_BUILTIN
inline bool Equal(const void* a, const void* b, Size count) noexcept {
    const Byte* pa = static_cast<const Byte*>(a);
    const Byte* pb = static_cast<const Byte*>(b);
    Size i = 0;
    for (; i + 8 <= count; i += 8) {
        if (detail::LoadU64Unaligned(pa + i) != detail::LoadU64Unaligned(pb + i)) {
            return false;
        }
    }
    for (; i < count; ++i) {
        if (pa[i] != pb[i]) {
            return false;
        }
    }
    return true;
}

FTL_MEM_NO_BUILTIN
inline int Compare(const void* lhs, const void* rhs, Size count) noexcept {
    const Byte* left = static_cast<const Byte*>(lhs);
    const Byte* right = static_cast<const Byte*>(rhs);
    for (Size i = 0; i < count; ++i) {
        const unsigned char l = static_cast<unsigned char>(left[i]);
        const unsigned char r = static_cast<unsigned char>(right[i]);
        if (l != r) {
            return l < r ? -1 : 1;
        }
    }
    return 0;
}

inline const void* FindByte(const void* data, int value, Size count) noexcept {
    const Byte* bytes = static_cast<const Byte*>(data);
    for (Size i = 0; i < count; ++i) {
        if (static_cast<int>(bytes[i]) == (value & 0xFF)) {
            return bytes + i;
        }
    }
    return nullptr;
}

inline void* FindByte(void* data, int value, Size count) noexcept {
    return const_cast<void*>(
        FindByte(static_cast<const void*>(data), value, count));
}

} // namespace ftl::mem

#if defined(FTL_MEM_INTERNAL_TARGET_AVX2)
#  undef FTL_MEM_INTERNAL_TARGET_AVX2
#endif
#if defined(FTL_MEM_INTERNAL_AVX2)
#  undef FTL_MEM_INTERNAL_AVX2
#endif
#undef FTL_MEM_NO_BUILTIN
