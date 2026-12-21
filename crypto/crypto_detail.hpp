#pragma once

// Internal helpers shared by the crypto headers.
// Внутренние помощники криптографических заголовков.

#include "../types.hpp"

#if defined(_MSC_VER)
extern "C" void _ReadWriteBarrier(void);
#  pragma intrinsic(_ReadWriteBarrier)
#endif

namespace ftl::sf {

namespace detail {

inline u16 CryptoLoadLE16(const u8* p) noexcept {
    return static_cast<u16>(static_cast<u16>(p[0]) |
                            static_cast<u16>(static_cast<u16>(p[1]) << 8));
}

inline u32 CryptoLoadLE32(const u8* p) noexcept {
    return static_cast<u32>(static_cast<u32>(p[0]) |
                            (static_cast<u32>(p[1]) << 8) |
                            (static_cast<u32>(p[2]) << 16) |
                            (static_cast<u32>(p[3]) << 24));
}

inline u32 CryptoLoadBE32(const u8* p) noexcept {
    return static_cast<u32>((static_cast<u32>(p[0]) << 24) |
                            (static_cast<u32>(p[1]) << 16) |
                            (static_cast<u32>(p[2]) << 8) |
                            static_cast<u32>(p[3]));
}

inline u64 CryptoLoadLE64(const u8* p) noexcept {
    return static_cast<u64>(static_cast<u64>(p[0]) |
                            (static_cast<u64>(p[1]) << 8) |
                            (static_cast<u64>(p[2]) << 16) |
                            (static_cast<u64>(p[3]) << 24) |
                            (static_cast<u64>(p[4]) << 32) |
                            (static_cast<u64>(p[5]) << 40) |
                            (static_cast<u64>(p[6]) << 48) |
                            (static_cast<u64>(p[7]) << 56));
}

inline u64 CryptoLoadBE64(const u8* p) noexcept {
    return static_cast<u64>((static_cast<u64>(p[0]) << 56) |
                            (static_cast<u64>(p[1]) << 48) |
                            (static_cast<u64>(p[2]) << 40) |
                            (static_cast<u64>(p[3]) << 32) |
                            (static_cast<u64>(p[4]) << 24) |
                            (static_cast<u64>(p[5]) << 16) |
                            (static_cast<u64>(p[6]) << 8) |
                            static_cast<u64>(p[7]));
}

inline void CryptoStoreLE32(u8* p, u32 v) noexcept {
    p[0] = static_cast<u8>(v);
    p[1] = static_cast<u8>(v >> 8);
    p[2] = static_cast<u8>(v >> 16);
    p[3] = static_cast<u8>(v >> 24);
}

inline void CryptoStoreBE32(u8* p, u32 v) noexcept {
    p[0] = static_cast<u8>(v >> 24);
    p[1] = static_cast<u8>(v >> 16);
    p[2] = static_cast<u8>(v >> 8);
    p[3] = static_cast<u8>(v);
}

inline void CryptoStoreLE64(u8* p, u64 v) noexcept {
    p[0] = static_cast<u8>(v);
    p[1] = static_cast<u8>(v >> 8);
    p[2] = static_cast<u8>(v >> 16);
    p[3] = static_cast<u8>(v >> 24);
    p[4] = static_cast<u8>(v >> 32);
    p[5] = static_cast<u8>(v >> 40);
    p[6] = static_cast<u8>(v >> 48);
    p[7] = static_cast<u8>(v >> 56);
}

inline void CryptoStoreBE64(u8* p, u64 v) noexcept {
    p[0] = static_cast<u8>(v >> 56);
    p[1] = static_cast<u8>(v >> 48);
    p[2] = static_cast<u8>(v >> 40);
    p[3] = static_cast<u8>(v >> 32);
    p[4] = static_cast<u8>(v >> 24);
    p[5] = static_cast<u8>(v >> 16);
    p[6] = static_cast<u8>(v >> 8);
    p[7] = static_cast<u8>(v);
}

inline u8 CryptoRotl8(u8 v, unsigned n) noexcept {
    n &= 7u;
    u32 value = static_cast<u32>(v);
    return static_cast<u8>((value << n) | (value >> ((8u - n) & 7u)));
}

inline u32 CryptoRotl32(u32 v, unsigned n) noexcept {
    n &= 31u;
    return static_cast<u32>((v << n) | (v >> ((32u - n) & 31u)));
}

inline u32 CryptoRotr32(u32 v, unsigned n) noexcept {
    n &= 31u;
    return static_cast<u32>((v >> n) | (v << ((32u - n) & 31u)));
}

inline u64 CryptoRotr64(u64 v, unsigned n) noexcept {
    n &= 63u;
    return static_cast<u64>((v >> n) | (v << ((64u - n) & 63u)));
}

inline void CryptoCopy(u8* dst, const u8* src, usize size) noexcept {
    for (usize i = 0; i < size; ++i) {
        dst[i] = src[i];
    }
}

inline void CryptoZero(u8* dst, usize size) noexcept {
    for (usize i = 0; i < size; ++i) {
        dst[i] = 0;
    }
}

// Compiler-only barrier; prevents reordering/elimination of memory operations.
inline void CryptoOptimizationBarrier() noexcept {
#if defined(__GNUC__) || defined(__clang__)
    __asm__ __volatile__("" : : : "memory");
#elif defined(_MSC_VER)
    _ReadWriteBarrier();
#endif
}

// Clears secret memory without a CRT memset call. x86 uses a volatile
// string-store so the write cannot be eliminated; other targets use volatile
// byte stores. The barrier keeps the writes ordered and observable.
inline void CryptoSecureZero(void* dst, usize size) noexcept {
    if (dst == nullptr || size == 0) {
        return;
    }
#if (defined(__x86_64__) || defined(__i386__)) && \
    (defined(__GNUC__) || defined(__clang__))
    void* cursor = dst;
    usize count = size;
    __asm__ __volatile__("cld; rep stosb"
                         : "+D"(cursor), "+c"(count)
                         : "a"(static_cast<unsigned char>(0))
                         : "memory");
#else
    volatile u8* p = static_cast<volatile u8*>(dst);
    for (usize i = 0; i < size; ++i) {
        p[i] = 0;
    }
    CryptoOptimizationBarrier();
#endif
}

// Streaming accumulator for secret comparisons; poll all bytes, compare once.
inline u8 CryptoConstantTimeDiffAccumulate(u8 diff, const u8* a, const u8* b,
                                           usize size) noexcept {
    for (usize i = 0; i < size; ++i) {
        diff = static_cast<u8>(diff | static_cast<u8>(a[i] ^ b[i]));
    }
    return diff;
}

inline bool CryptoConstantTimeDiffIsZero(u8 diff) noexcept {
    CryptoOptimizationBarrier();
    return diff == 0;
}

} // namespace detail

// Constant-time comparison; size 0 is equal, null with non-zero size is not.
inline bool ConstantTimeEqual(const void* a, const void* b, usize size) noexcept {
    if (size == 0) {
        return true;
    }
    if (a == nullptr || b == nullptr) {
        return false;
    }
    const volatile u8* pa = static_cast<const volatile u8*>(a);
    const volatile u8* pb = static_cast<const volatile u8*>(b);
    u8 diff = 0;
    for (usize i = 0; i < size; ++i) {
        diff = static_cast<u8>(diff | static_cast<u8>(pa[i] ^ pb[i]));
    }
    detail::CryptoOptimizationBarrier();
    return diff == 0;
}

inline bool ConstantTimeIsZero(const void* data, usize size) noexcept {
    if (size == 0) {
        return true;
    }
    if (data == nullptr) {
        return false;
    }
    const volatile u8* p = static_cast<const volatile u8*>(data);
    u8 acc = 0;
    for (usize i = 0; i < size; ++i) {
        acc = static_cast<u8>(acc | p[i]);
    }
    detail::CryptoOptimizationBarrier();
    return acc == 0;
}

} // namespace ftl::sf
