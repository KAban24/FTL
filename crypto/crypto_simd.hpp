#pragma once

// Runtime ISA detection and target attributes shared by crypto fast paths.
// Общие проверки ISA и атрибуты target для ускоренных крипто-путей.
//
// SIMD width is capped at 256 bits (AVX2); 128-bit AES-NI/PCLMUL/SHA-NI are
// used where the instruction set defines them. Every caller keeps a scalar
// fallback selected at runtime when the CPU or OS lacks the extension.

#include "crypto_detail.hpp"

// Fast paths target x86-64 only; 32-bit x86 keeps the portable scalar code.
#if !defined(SF_CRYPTO_DISABLE_SIMD) && \
    !defined(FTL_ALLOC_FREESTANDING) && \
    (!defined(__STDC_HOSTED__) || __STDC_HOSTED__ != 0) && \
    defined(__x86_64__) && \
    (defined(__GNUC__) || defined(__clang__))
#  define FTL_CRYPTO_X86_SIMD 1
#  include <cpuid.h>
#  include <immintrin.h>
#  define FTL_CRYPTO_TARGET_AESNI __attribute__((target("aes,sse2")))
#  define FTL_CRYPTO_TARGET_PCLMUL \
    __attribute__((target("pclmul,sse2,ssse3,sse4.1")))
#  define FTL_CRYPTO_TARGET_AES_PCLMUL \
    __attribute__((target("aes,pclmul,sse2,ssse3,sse4.1")))
#  define FTL_CRYPTO_TARGET_SHA \
    __attribute__((target("sha,sse2,ssse3,sse4.1")))
#  define FTL_CRYPTO_TARGET_AVX2 __attribute__((target("avx2")))
#else
#  define FTL_CRYPTO_X86_SIMD 0
#endif

#if FTL_CRYPTO_X86_SIMD && !defined(FTL_CRYPTO_DISABLE_AVX2)
# define FTL_CRYPTO_X86_AVX2 1
#else
# define FTL_CRYPTO_X86_AVX2 0
#endif

namespace ftl::sf {
namespace detail {

inline constexpr u32 kCryptoCpuSse2 = 1u << 0;
inline constexpr u32 kCryptoCpuSsse3 = 1u << 1;
inline constexpr u32 kCryptoCpuSse41 = 1u << 2;
inline constexpr u32 kCryptoCpuPclmul = 1u << 3;
inline constexpr u32 kCryptoCpuAes = 1u << 4;
inline constexpr u32 kCryptoCpuAvx2 = 1u << 5;
inline constexpr u32 kCryptoCpuSha = 1u << 6;

inline constexpr bool CryptoSimdCompiled() noexcept {
    return FTL_CRYPTO_X86_SIMD != 0;
}

inline constexpr bool CryptoSimdAvx2Compiled() noexcept {
    return FTL_CRYPTO_X86_AVX2 != 0;
}

#if FTL_CRYPTO_X86_SIMD

inline u64 CryptoCpuReadXcr0() noexcept {
    u32 low = 0;
    u32 high = 0;
    __asm__ __volatile__("xgetbv" : "=a"(low), "=d"(high) : "c"(0));
    return (static_cast<u64>(high) << 32) | static_cast<u64>(low);
}

inline u32 CryptoCpuDetectFeatures() noexcept {
    u32 features = 0;
    if (__get_cpuid_max(0, nullptr) < 1u) {
        return 0;
    }
    u32 eax = 0;
    u32 ebx = 0;
    u32 ecx = 0;
    u32 edx = 0;
    if (__get_cpuid(1, &eax, &ebx, &ecx, &edx) == 0) {
        return 0;
    }
    if ((edx & (1u << 26)) != 0) {
        features |= kCryptoCpuSse2;
    }
    if ((ecx & (1u << 9)) != 0) {
        features |= kCryptoCpuSsse3;
    }
    if ((ecx & (1u << 19)) != 0) {
        features |= kCryptoCpuSse41;
    }
    if ((ecx & (1u << 1)) != 0) {
        features |= kCryptoCpuPclmul;
    }
    if ((ecx & (1u << 25)) != 0) {
        features |= kCryptoCpuAes;
    }
    const bool osxsave = (ecx & (1u << 27)) != 0;
    const bool avx = (ecx & (1u << 28)) != 0;
    if (__get_cpuid_max(0, nullptr) >= 7u) {
        __cpuid_count(7, 0, eax, ebx, ecx, edx);
        if ((ebx & (1u << 29)) != 0) {
            features |= kCryptoCpuSha;
        }
        if (osxsave && avx && (ebx & (1u << 5)) != 0 &&
            (CryptoCpuReadXcr0() & 0x6u) == 0x6u) {
            features |= kCryptoCpuAvx2;
        }
    }
    return features;
}

// -1 = not probed, 0 = probed with no supported features, otherwise bitmask.
inline int gCryptoCpuFeatures = -1;

inline u32 CryptoCpuFeatures() noexcept {
    int cached = __atomic_load_n(&gCryptoCpuFeatures, __ATOMIC_RELAXED);
    if (cached < 0) {
        cached = static_cast<int>(CryptoCpuDetectFeatures());
        __atomic_store_n(&gCryptoCpuFeatures, cached, __ATOMIC_RELAXED);
    }
    return static_cast<u32>(cached);
}

inline bool CryptoCpuHasSse2() noexcept {
    return (CryptoCpuFeatures() & kCryptoCpuSse2) != 0;
}

inline bool CryptoCpuHasSsse3() noexcept {
    return (CryptoCpuFeatures() & kCryptoCpuSsse3) != 0;
}

inline bool CryptoCpuHasSse41() noexcept {
    return (CryptoCpuFeatures() & kCryptoCpuSse41) != 0;
}

inline bool CryptoCpuHasPclmul() noexcept {
    return (CryptoCpuFeatures() & kCryptoCpuPclmul) != 0;
}

inline bool CryptoCpuHasAes() noexcept {
    return (CryptoCpuFeatures() & kCryptoCpuAes) != 0;
}

inline bool CryptoCpuHasAvx2() noexcept {
    return (CryptoCpuFeatures() & kCryptoCpuAvx2) != 0;
}

inline bool CryptoCpuHasSha() noexcept {
    return (CryptoCpuFeatures() & kCryptoCpuSha) != 0;
}

inline bool CryptoHasAesNi() noexcept {
#if defined(SF_CRYPTO_FORCE_SOFTWARE_AES)
    return false;
#else
    return (CryptoCpuFeatures() & (kCryptoCpuSse2 | kCryptoCpuAes)) ==
           (kCryptoCpuSse2 | kCryptoCpuAes);
#endif
}

inline bool CryptoHasPclmul() noexcept {
    return (CryptoCpuFeatures() &
            (kCryptoCpuSse2 | kCryptoCpuSsse3 | kCryptoCpuSse41 |
             kCryptoCpuPclmul)) ==
           (kCryptoCpuSse2 | kCryptoCpuSsse3 | kCryptoCpuSse41 |
            kCryptoCpuPclmul);
}

inline bool CryptoHasAesPclmul() noexcept {
    return !CryptoHasAesNi() ? false : CryptoHasPclmul();
}

inline bool CryptoHasShaNi() noexcept {
    return (CryptoCpuFeatures() &
            (kCryptoCpuSse2 | kCryptoCpuSsse3 | kCryptoCpuSse41 |
             kCryptoCpuSha)) ==
           (kCryptoCpuSse2 | kCryptoCpuSsse3 | kCryptoCpuSse41 |
            kCryptoCpuSha);
}

inline bool CryptoHasAvx2() noexcept {
#if !FTL_CRYPTO_X86_AVX2
    return false;
#else
    return (CryptoCpuFeatures() &
            (kCryptoCpuSse2 | kCryptoCpuSsse3 | kCryptoCpuSse41 |
             kCryptoCpuAvx2)) ==
           (kCryptoCpuSse2 | kCryptoCpuSsse3 | kCryptoCpuSse41 |
            kCryptoCpuAvx2);
#endif
}

#else

inline constexpr bool CryptoCpuHasSse2() noexcept { return false; }
inline constexpr bool CryptoCpuHasSsse3() noexcept { return false; }
inline constexpr bool CryptoCpuHasSse41() noexcept { return false; }
inline constexpr bool CryptoCpuHasPclmul() noexcept { return false; }
inline constexpr bool CryptoCpuHasAes() noexcept { return false; }
inline constexpr bool CryptoCpuHasAvx2() noexcept { return false; }
inline constexpr bool CryptoCpuHasSha() noexcept { return false; }
inline constexpr bool CryptoHasPclmul() noexcept { return false; }
inline constexpr bool CryptoHasAesNi() noexcept { return false; }
inline constexpr bool CryptoHasAesPclmul() noexcept { return false; }
inline constexpr bool CryptoHasShaNi() noexcept { return false; }
inline constexpr bool CryptoHasAvx2() noexcept { return false; }

#endif

} // namespace detail
} // namespace ftl::sf
