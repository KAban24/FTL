#pragma once

// BLAKE2b and BLAKE2s (RFC 7693), unkeyed and keyed.
// BLAKE2b и BLAKE2s по RFC 7693, с ключом и без.

#include "crypto_detail.hpp"
#include "crypto_simd.hpp"

namespace ftl::sf {

namespace detail {

inline constexpr u8 kBlake2Sigma[12][16] = {
    {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15},
    {14, 10, 4, 8, 9, 15, 13, 6, 1, 12, 0, 2, 11, 7, 5, 3},
    {11, 8, 12, 0, 5, 2, 15, 13, 10, 14, 3, 6, 7, 1, 9, 4},
    {7, 9, 3, 1, 13, 12, 11, 14, 2, 6, 5, 10, 4, 0, 15, 8},
    {9, 0, 5, 7, 2, 4, 10, 15, 14, 1, 11, 12, 6, 8, 3, 13},
    {2, 12, 6, 10, 0, 11, 8, 3, 4, 13, 7, 5, 15, 14, 1, 9},
    {12, 5, 1, 15, 14, 13, 4, 10, 0, 7, 6, 3, 9, 2, 8, 11},
    {13, 11, 7, 14, 12, 1, 3, 9, 5, 0, 15, 4, 8, 6, 2, 10},
    {6, 15, 14, 9, 11, 3, 0, 8, 12, 2, 13, 7, 1, 4, 10, 5},
    {10, 2, 8, 4, 7, 6, 1, 5, 15, 11, 9, 14, 3, 12, 13, 0},
    {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15},
    {14, 10, 4, 8, 9, 15, 13, 6, 1, 12, 0, 2, 11, 7, 5, 3}
};

inline constexpr u64 kBlake2bIv[8] = {
    0x6a09e667f3bcc908ull, 0xbb67ae8584caa73bull,
    0x3c6ef372fe94f82bull, 0xa54ff53a5f1d36f1ull,
    0x510e527fade682d1ull, 0x9b05688c2b3e6c1full,
    0x1f83d9abfb41bd6bull, 0x5be0cd19137e2179ull
};

inline constexpr u32 kBlake2sIv[8] = {
    0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
    0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
};

inline void Blake2bMix(u64& va, u64& vb, u64& vc, u64& vd, u64 x,
                       u64 y) noexcept {
    va = static_cast<u64>(va + vb + x);
    vd = CryptoRotr64(static_cast<u64>(vd ^ va), 32);
    vc = static_cast<u64>(vc + vd);
    vb = CryptoRotr64(static_cast<u64>(vb ^ vc), 24);
    va = static_cast<u64>(va + vb + y);
    vd = CryptoRotr64(static_cast<u64>(vd ^ va), 16);
    vc = static_cast<u64>(vc + vd);
    vb = CryptoRotr64(static_cast<u64>(vb ^ vc), 63);
}

inline void Blake2sMix(u32& va, u32& vb, u32& vc, u32& vd, u32 x,
                       u32 y) noexcept {
    va = static_cast<u32>(va + vb + x);
    vd = CryptoRotr32(static_cast<u32>(vd ^ va), 16);
    vc = static_cast<u32>(vc + vd);
    vb = CryptoRotr32(static_cast<u32>(vb ^ vc), 12);
    va = static_cast<u32>(va + vb + y);
    vd = CryptoRotr32(static_cast<u32>(vd ^ va), 8);
    vc = static_cast<u32>(vc + vd);
    vb = CryptoRotr32(static_cast<u32>(vb ^ vc), 7);
}

inline void Blake2bCompressScalar(const u8* block, u64* h, u64 t0, u64 t1,
                                  bool last) noexcept {
    u64 m[16];
    for (usize i = 0; i < 16; ++i) {
        m[i] = CryptoLoadLE64(block + i * 8u);
    }
    u64 v[16];
    for (usize i = 0; i < 8; ++i) {
        v[i] = h[i];
        v[i + 8] = kBlake2bIv[i];
    }
    v[12] = static_cast<u64>(v[12] ^ t0);
    v[13] = static_cast<u64>(v[13] ^ t1);
    if (last) {
        v[14] = static_cast<u64>(~v[14]);
    }
    for (usize round = 0; round < 12; ++round) {
        const u8* s = kBlake2Sigma[round];
        Blake2bMix(v[0], v[4], v[8], v[12], m[s[0]], m[s[1]]);
        Blake2bMix(v[1], v[5], v[9], v[13], m[s[2]], m[s[3]]);
        Blake2bMix(v[2], v[6], v[10], v[14], m[s[4]], m[s[5]]);
        Blake2bMix(v[3], v[7], v[11], v[15], m[s[6]], m[s[7]]);
        Blake2bMix(v[0], v[5], v[10], v[15], m[s[8]], m[s[9]]);
        Blake2bMix(v[1], v[6], v[11], v[12], m[s[10]], m[s[11]]);
        Blake2bMix(v[2], v[7], v[8], v[13], m[s[12]], m[s[13]]);
        Blake2bMix(v[3], v[4], v[9], v[14], m[s[14]], m[s[15]]);
    }
    for (usize i = 0; i < 8; ++i) {
        h[i] = static_cast<u64>(h[i] ^ v[i] ^ v[i + 8]);
    }
}

inline void Blake2sCompressScalar(const u8* block, u32* h, u32 t0, u32 t1,
                                  bool last) noexcept {
    u32 m[16];
    for (usize i = 0; i < 16; ++i) {
        m[i] = CryptoLoadLE32(block + i * 4u);
    }
    u32 v[16];
    for (usize i = 0; i < 8; ++i) {
        v[i] = h[i];
        v[i + 8] = kBlake2sIv[i];
    }
    v[12] = static_cast<u32>(v[12] ^ t0);
    v[13] = static_cast<u32>(v[13] ^ t1);
    if (last) {
        v[14] = static_cast<u32>(~v[14]);
    }
    for (usize round = 0; round < 10; ++round) {
        const u8* s = kBlake2Sigma[round];
        Blake2sMix(v[0], v[4], v[8], v[12], m[s[0]], m[s[1]]);
        Blake2sMix(v[1], v[5], v[9], v[13], m[s[2]], m[s[3]]);
        Blake2sMix(v[2], v[6], v[10], v[14], m[s[4]], m[s[5]]);
        Blake2sMix(v[3], v[7], v[11], v[15], m[s[6]], m[s[7]]);
        Blake2sMix(v[0], v[5], v[10], v[15], m[s[8]], m[s[9]]);
        Blake2sMix(v[1], v[6], v[11], v[12], m[s[10]], m[s[11]]);
        Blake2sMix(v[2], v[7], v[8], v[13], m[s[12]], m[s[13]]);
        Blake2sMix(v[3], v[4], v[9], v[14], m[s[14]], m[s[15]]);
    }
    for (usize i = 0; i < 8; ++i) {
        h[i] = static_cast<u32>(h[i] ^ v[i] ^ v[i + 8]);
    }
}

#if FTL_CRYPTO_X86_SIMD

FTL_CRYPTO_TARGET_AVX2 __attribute__((noinline)) inline void
Blake2bCompressAvx2(const u8* block, u64* h, u64 t0, u64 t1,
                    bool last) noexcept {
    const __m256i rot24 = _mm256_setr_epi8(
        3, 4, 5, 6, 7, 0, 1, 2, 11, 12, 13, 14, 15, 8, 9, 10,
        3, 4, 5, 6, 7, 0, 1, 2, 11, 12, 13, 14, 15, 8, 9, 10);
    const __m256i rot16 = _mm256_setr_epi8(
        2, 3, 4, 5, 6, 7, 0, 1, 10, 11, 12, 13, 14, 15, 8, 9,
        2, 3, 4, 5, 6, 7, 0, 1, 10, 11, 12, 13, 14, 15, 8, 9);

    __m256i hLow;
    __m256i hHigh;
    __builtin_memcpy(&hLow, h, sizeof(hLow));
    __builtin_memcpy(&hHigh, h + 4, sizeof(hHigh));

    __m256i row0 = hLow;
    __m256i row1 = hHigh;
    const __m256i ivLow = _mm256_setr_epi64x(
        static_cast<long long>(kBlake2bIv[0]),
        static_cast<long long>(kBlake2bIv[1]),
        static_cast<long long>(kBlake2bIv[2]),
        static_cast<long long>(kBlake2bIv[3]));
    __m256i row2 = ivLow;
    __m256i row3 = _mm256_setr_epi64x(
        static_cast<long long>(static_cast<u64>(kBlake2bIv[4] ^ t0)),
        static_cast<long long>(static_cast<u64>(kBlake2bIv[5] ^ t1)),
        static_cast<long long>(
            static_cast<u64>(kBlake2bIv[6] ^ (last ? ~0ull : 0ull))),
        static_cast<long long>(kBlake2bIv[7]));

#define FTL_B2B_ROR32(x) _mm256_shuffle_epi32((x), _MM_SHUFFLE(2, 3, 0, 1))
#define FTL_B2B_ROR24(x) _mm256_shuffle_epi8((x), rot24)
#define FTL_B2B_ROR16(x) _mm256_shuffle_epi8((x), rot16)
#define FTL_B2B_ROR63(x)                                                     \
    _mm256_or_si256(_mm256_srli_epi64((x), 63), _mm256_slli_epi64((x), 1))
#define FTL_B2B_MIX(a, b, c, d, x, y)                                        \
    do {                                                                     \
        (a) = _mm256_add_epi64(_mm256_add_epi64((a), (b)), (x));             \
        (d) = FTL_B2B_ROR32(_mm256_xor_si256((d), (a)));                     \
        (c) = _mm256_add_epi64((c), (d));                                    \
        (b) = FTL_B2B_ROR24(_mm256_xor_si256((b), (c)));                     \
        (a) = _mm256_add_epi64(_mm256_add_epi64((a), (b)), (y));             \
        (d) = FTL_B2B_ROR16(_mm256_xor_si256((d), (a)));                     \
        (c) = _mm256_add_epi64((c), (d));                                    \
        (b) = FTL_B2B_ROR63(_mm256_xor_si256((b), (c)));                     \
    } while (false)
#define FTL_B2B_WORD(s, i)                                                   \
    static_cast<long long>(                                                   \
        CryptoLoadLE64(block + static_cast<usize>((s)[i]) * 8u))
#define FTL_B2B_ROUND(r)                                                     \
    do {                                                                     \
        const u8* s = kBlake2Sigma[(r)];                                     \
        __m256i mx = _mm256_setr_epi64x(                                     \
            FTL_B2B_WORD(s, 0), FTL_B2B_WORD(s, 2), FTL_B2B_WORD(s, 4),      \
            FTL_B2B_WORD(s, 6));                                             \
        __m256i my = _mm256_setr_epi64x(                                     \
            FTL_B2B_WORD(s, 1), FTL_B2B_WORD(s, 3), FTL_B2B_WORD(s, 5),      \
            FTL_B2B_WORD(s, 7));                                             \
        FTL_B2B_MIX(row0, row1, row2, row3, mx, my);                         \
        row1 = _mm256_permute4x64_epi64(row1, _MM_SHUFFLE(0, 3, 2, 1));      \
        row2 = _mm256_permute4x64_epi64(row2, _MM_SHUFFLE(1, 0, 3, 2));      \
        row3 = _mm256_permute4x64_epi64(row3, _MM_SHUFFLE(2, 1, 0, 3));      \
        mx = _mm256_setr_epi64x(                                             \
            FTL_B2B_WORD(s, 8), FTL_B2B_WORD(s, 10), FTL_B2B_WORD(s, 12),    \
            FTL_B2B_WORD(s, 14));                                            \
        my = _mm256_setr_epi64x(                                             \
            FTL_B2B_WORD(s, 9), FTL_B2B_WORD(s, 11), FTL_B2B_WORD(s, 13),    \
            FTL_B2B_WORD(s, 15));                                            \
        FTL_B2B_MIX(row0, row1, row2, row3, mx, my);                         \
        row1 = _mm256_permute4x64_epi64(row1, _MM_SHUFFLE(2, 1, 0, 3));      \
        row2 = _mm256_permute4x64_epi64(row2, _MM_SHUFFLE(1, 0, 3, 2));      \
        row3 = _mm256_permute4x64_epi64(row3, _MM_SHUFFLE(0, 3, 2, 1));      \
    } while (false)

#define FTL_B2B_ALL_ROUNDS()                                                 \
    do {                                                                     \
        FTL_B2B_ROUND(0);                                                    \
        FTL_B2B_ROUND(1);                                                    \
        FTL_B2B_ROUND(2);                                                    \
        FTL_B2B_ROUND(3);                                                    \
        FTL_B2B_ROUND(4);                                                    \
        FTL_B2B_ROUND(5);                                                    \
        FTL_B2B_ROUND(6);                                                    \
        FTL_B2B_ROUND(7);                                                    \
        FTL_B2B_ROUND(8);                                                    \
        FTL_B2B_ROUND(9);                                                    \
        FTL_B2B_ROUND(10);                                                   \
        FTL_B2B_ROUND(11);                                                   \
    } while (false)

    FTL_B2B_ALL_ROUNDS();

    __m256i outLow = _mm256_xor_si256(
        hLow, _mm256_xor_si256(row0, row2));
    __m256i outHigh = _mm256_xor_si256(
        hHigh, _mm256_xor_si256(row1, row3));
    __builtin_memcpy(h, &outLow, sizeof(outLow));
    __builtin_memcpy(h + 4, &outHigh, sizeof(outHigh));
}

FTL_CRYPTO_TARGET_AVX2 __attribute__((noinline)) inline void
Blake2bCompressManyAvx2(const u8* data, usize blocks, u64* h, u64* t0Ptr,
                        u64* t1Ptr) noexcept {
    const __m256i rot24 = _mm256_setr_epi8(
        3, 4, 5, 6, 7, 0, 1, 2, 11, 12, 13, 14, 15, 8, 9, 10,
        3, 4, 5, 6, 7, 0, 1, 2, 11, 12, 13, 14, 15, 8, 9, 10);
    const __m256i rot16 = _mm256_setr_epi8(
        2, 3, 4, 5, 6, 7, 0, 1, 10, 11, 12, 13, 14, 15, 8, 9,
        2, 3, 4, 5, 6, 7, 0, 1, 10, 11, 12, 13, 14, 15, 8, 9);
    __m256i hLow;
    __m256i hHigh;
    __builtin_memcpy(&hLow, h, sizeof(hLow));
    __builtin_memcpy(&hHigh, h + 4, sizeof(hHigh));
    const __m256i ivLow = _mm256_setr_epi64x(
        static_cast<long long>(kBlake2bIv[0]),
        static_cast<long long>(kBlake2bIv[1]),
        static_cast<long long>(kBlake2bIv[2]),
        static_cast<long long>(kBlake2bIv[3]));
    const __m256i ivHigh = _mm256_setr_epi64x(
        static_cast<long long>(kBlake2bIv[4]),
        static_cast<long long>(kBlake2bIv[5]),
        static_cast<long long>(kBlake2bIv[6]),
        static_cast<long long>(kBlake2bIv[7]));
    u64 t0 = *t0Ptr;
    u64 t1 = *t1Ptr;
    for (usize blockIndex = 0; blockIndex < blocks; ++blockIndex) {
        const u64 previous = t0;
        t0 = static_cast<u64>(t0 + 128ull);
        if (t0 < previous) {
            ++t1;
        }
        const u8* block = data + blockIndex * 128u;
        __m256i row0 = hLow;
        __m256i row1 = hHigh;
        __m256i row2 = ivLow;
        __m256i row3 = _mm256_xor_si256(
            ivHigh,
            _mm256_setr_epi64x(static_cast<long long>(t0),
                               static_cast<long long>(t1), 0, 0));
        FTL_B2B_ALL_ROUNDS();
        hLow = _mm256_xor_si256(hLow, _mm256_xor_si256(row0, row2));
        hHigh = _mm256_xor_si256(hHigh, _mm256_xor_si256(row1, row3));
    }
    __builtin_memcpy(h, &hLow, sizeof(hLow));
    __builtin_memcpy(h + 4, &hHigh, sizeof(hHigh));
    *t0Ptr = t0;
    *t1Ptr = t1;
}

#undef FTL_B2B_ALL_ROUNDS
#undef FTL_B2B_ROUND
#undef FTL_B2B_WORD
#undef FTL_B2B_MIX
#undef FTL_B2B_ROR63
#undef FTL_B2B_ROR16
#undef FTL_B2B_ROR24
#undef FTL_B2B_ROR32

FTL_CRYPTO_TARGET_AVX2 __attribute__((noinline)) inline void
Blake2sCompressAvx2(const u8* block, u32* h, u32 t0, u32 t1,
                    bool last) noexcept {
    const __m128i rot16 = _mm_setr_epi8(
        2, 3, 0, 1, 6, 7, 4, 5, 10, 11, 8, 9, 14, 15, 12, 13);
    const __m128i rot8 = _mm_setr_epi8(
        1, 2, 3, 0, 5, 6, 7, 4, 9, 10, 11, 8, 13, 14, 15, 12);

    __m128i hLow;
    __m128i hHigh;
    __builtin_memcpy(&hLow, h, sizeof(hLow));
    __builtin_memcpy(&hHigh, h + 4, sizeof(hHigh));

    __m128i row0 = hLow;
    __m128i row1 = hHigh;
    __m128i row2 = _mm_setr_epi32(
        static_cast<int>(kBlake2sIv[0]), static_cast<int>(kBlake2sIv[1]),
        static_cast<int>(kBlake2sIv[2]), static_cast<int>(kBlake2sIv[3]));
    const u32 iv14 = last
        ? static_cast<u32>(~static_cast<u32>(kBlake2sIv[6]))
        : kBlake2sIv[6];
    __m128i row3 = _mm_setr_epi32(
        static_cast<int>(static_cast<u32>(kBlake2sIv[4] ^ t0)),
        static_cast<int>(static_cast<u32>(kBlake2sIv[5] ^ t1)),
        static_cast<int>(iv14),
        static_cast<int>(kBlake2sIv[7]));

#define FTL_B2S_ROR16(x) _mm_shuffle_epi8((x), rot16)
#define FTL_B2S_ROR8(x) _mm_shuffle_epi8((x), rot8)
#define FTL_B2S_ROR12(x)                                                     \
    _mm_or_si128(_mm_srli_epi32((x), 12), _mm_slli_epi32((x), 20))
#define FTL_B2S_ROR7(x)                                                      \
    _mm_or_si128(_mm_srli_epi32((x), 7), _mm_slli_epi32((x), 25))
#define FTL_B2S_MIX(a, b, c, d, x, y)                                        \
    do {                                                                     \
        (a) = _mm_add_epi32(_mm_add_epi32((a), (b)), (x));                   \
        (d) = FTL_B2S_ROR16(_mm_xor_si128((d), (a)));                        \
        (c) = _mm_add_epi32((c), (d));                                       \
        (b) = FTL_B2S_ROR12(_mm_xor_si128((b), (c)));                        \
        (a) = _mm_add_epi32(_mm_add_epi32((a), (b)), (y));                   \
        (d) = FTL_B2S_ROR8(_mm_xor_si128((d), (a)));                         \
        (c) = _mm_add_epi32((c), (d));                                       \
        (b) = FTL_B2S_ROR7(_mm_xor_si128((b), (c)));                         \
    } while (false)
#define FTL_B2S_WORD(s, i)                                                   \
    static_cast<int>(CryptoLoadLE32(block + static_cast<usize>((s)[i]) * 4u))
#define FTL_B2S_ROUND(r)                                                     \
    do {                                                                     \
        const u8* s = kBlake2Sigma[(r)];                                     \
        __m128i mx = _mm_setr_epi32(FTL_B2S_WORD(s, 0), FTL_B2S_WORD(s, 2),  \
                                    FTL_B2S_WORD(s, 4), FTL_B2S_WORD(s, 6)); \
        __m128i my = _mm_setr_epi32(FTL_B2S_WORD(s, 1), FTL_B2S_WORD(s, 3),  \
                                    FTL_B2S_WORD(s, 5), FTL_B2S_WORD(s, 7)); \
        FTL_B2S_MIX(row0, row1, row2, row3, mx, my);                         \
        row1 = _mm_shuffle_epi32(row1, _MM_SHUFFLE(0, 3, 2, 1));             \
        row2 = _mm_shuffle_epi32(row2, _MM_SHUFFLE(1, 0, 3, 2));             \
        row3 = _mm_shuffle_epi32(row3, _MM_SHUFFLE(2, 1, 0, 3));             \
        mx = _mm_setr_epi32(FTL_B2S_WORD(s, 8), FTL_B2S_WORD(s, 10),         \
                            FTL_B2S_WORD(s, 12), FTL_B2S_WORD(s, 14));       \
        my = _mm_setr_epi32(FTL_B2S_WORD(s, 9), FTL_B2S_WORD(s, 11),         \
                            FTL_B2S_WORD(s, 13), FTL_B2S_WORD(s, 15));       \
        FTL_B2S_MIX(row0, row1, row2, row3, mx, my);                         \
        row1 = _mm_shuffle_epi32(row1, _MM_SHUFFLE(2, 1, 0, 3));             \
        row2 = _mm_shuffle_epi32(row2, _MM_SHUFFLE(1, 0, 3, 2));             \
        row3 = _mm_shuffle_epi32(row3, _MM_SHUFFLE(0, 3, 2, 1));             \
    } while (false)

#define FTL_B2S_ALL_ROUNDS()                                                 \
    do {                                                                     \
        FTL_B2S_ROUND(0);                                                    \
        FTL_B2S_ROUND(1);                                                    \
        FTL_B2S_ROUND(2);                                                    \
        FTL_B2S_ROUND(3);                                                    \
        FTL_B2S_ROUND(4);                                                    \
        FTL_B2S_ROUND(5);                                                    \
        FTL_B2S_ROUND(6);                                                    \
        FTL_B2S_ROUND(7);                                                    \
        FTL_B2S_ROUND(8);                                                    \
        FTL_B2S_ROUND(9);                                                    \
    } while (false)

    FTL_B2S_ALL_ROUNDS();

    __m128i outLow = _mm_xor_si128(hLow, _mm_xor_si128(row0, row2));
    __m128i outHigh = _mm_xor_si128(hHigh, _mm_xor_si128(row1, row3));
    __builtin_memcpy(h, &outLow, sizeof(outLow));
    __builtin_memcpy(h + 4, &outHigh, sizeof(outHigh));
}

FTL_CRYPTO_TARGET_AVX2 __attribute__((noinline)) inline void
Blake2sCompressManyAvx2(const u8* data, usize blocks, u32* h, u32* t0Ptr,
                        u32* t1Ptr) noexcept {
    const __m128i rot16 = _mm_setr_epi8(
        2, 3, 0, 1, 6, 7, 4, 5, 10, 11, 8, 9, 14, 15, 12, 13);
    const __m128i rot8 = _mm_setr_epi8(
        1, 2, 3, 0, 5, 6, 7, 4, 9, 10, 11, 8, 13, 14, 15, 12);
    __m128i hLow;
    __m128i hHigh;
    __builtin_memcpy(&hLow, h, sizeof(hLow));
    __builtin_memcpy(&hHigh, h + 4, sizeof(hHigh));
    u32 t0 = *t0Ptr;
    u32 t1 = *t1Ptr;
    for (usize blockIndex = 0; blockIndex < blocks; ++blockIndex) {
        const u32 previous = t0;
        t0 = static_cast<u32>(t0 + 64u);
        if (t0 < previous) {
            ++t1;
        }
        const u8* block = data + blockIndex * 64u;
        __m128i row0 = hLow;
        __m128i row1 = hHigh;
        __m128i row2 = _mm_setr_epi32(
            static_cast<int>(kBlake2sIv[0]), static_cast<int>(kBlake2sIv[1]),
            static_cast<int>(kBlake2sIv[2]), static_cast<int>(kBlake2sIv[3]));
        __m128i row3 = _mm_setr_epi32(
            static_cast<int>(static_cast<u32>(kBlake2sIv[4] ^ t0)),
            static_cast<int>(static_cast<u32>(kBlake2sIv[5] ^ t1)),
            static_cast<int>(kBlake2sIv[6]),
            static_cast<int>(kBlake2sIv[7]));
        FTL_B2S_ALL_ROUNDS();
        hLow = _mm_xor_si128(hLow, _mm_xor_si128(row0, row2));
        hHigh = _mm_xor_si128(hHigh, _mm_xor_si128(row1, row3));
    }
    __builtin_memcpy(h, &hLow, sizeof(hLow));
    __builtin_memcpy(h + 4, &hHigh, sizeof(hHigh));
    *t0Ptr = t0;
    *t1Ptr = t1;
}

#undef FTL_B2S_ALL_ROUNDS
#undef FTL_B2S_ROUND
#undef FTL_B2S_WORD
#undef FTL_B2S_MIX
#undef FTL_B2S_ROR7
#undef FTL_B2S_ROR12
#undef FTL_B2S_ROR8
#undef FTL_B2S_ROR16

#endif

} // namespace detail

class Blake2b {
public:
    static constexpr usize kBlockSize = 128;
    static constexpr usize kMaxDigestSize = 64;
    static constexpr usize kMaxKeySize = 64;

    Blake2b() noexcept
        : h_{}, t0_(0), t1_(0), buf_{}, key_{}, bufLen_(0), outLen_(0),
          keyLen_(0), initialized_(false), finalized_(false) {
        Init(kMaxDigestSize, nullptr, 0);
    }
    ~Blake2b() noexcept { Zeroize(); }

    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }

    bool Init(usize outLen = kMaxDigestSize, const void* key = nullptr,
              usize keyLen = 0) noexcept {
        Zeroize();
        initialized_ = false;
        finalized_ = false;
        if (outLen == 0 || outLen > kMaxDigestSize || keyLen > kMaxKeySize) {
            return false;
        }
        if (keyLen != 0 && key == nullptr) {
            return false;
        }
        outLen_ = outLen;
        keyLen_ = keyLen;
        detail::CryptoSecureZero(key_, sizeof(key_));
        if (keyLen != 0) {
            detail::CryptoCopy(key_, static_cast<const u8*>(key), keyLen);
        }
        Setup();
        return true;
    }

    void Reset() noexcept {
        if (initialized_) {
            Setup();
        }
    }

    bool Update(const void* data, usize size) noexcept {
        if (!initialized_ || finalized_) {
            return false;
        }
        if (size == 0) {
            return true;
        }
        if (data == nullptr) {
            return false;
        }
        const u8* input = static_cast<const u8*>(data);
        if (bufLen_ == kBlockSize) {
            IncrementCounter(kBlockSize);
            Compress(buf_, false);
            bufLen_ = 0;
        }
        if (bufLen_ != 0) {
            usize space = kBlockSize - bufLen_;
            usize take = size < space ? size : space;
            detail::CryptoCopy(buf_ + bufLen_, input, take);
            bufLen_ += take;
            input += take;
            size -= take;
            if (size == 0) {
                return true;
            }
            IncrementCounter(kBlockSize);
            Compress(buf_, false);
            bufLen_ = 0;
        }
        const usize directBlocks = (size - 1) / kBlockSize;
        if (directBlocks != 0) {
#if FTL_CRYPTO_X86_SIMD
            if (detail::CryptoHasAvx2()) {
                detail::Blake2bCompressManyAvx2(input, directBlocks, h_, &t0_,
                                                &t1_);
            } else
#endif
            {
                for (usize i = 0; i < directBlocks; ++i) {
                    IncrementCounter(kBlockSize);
                    detail::Blake2bCompressScalar(input + i * kBlockSize, h_,
                                                  t0_, t1_, false);
                }
            }
            const usize consumed = directBlocks * kBlockSize;
            input += consumed;
            size -= consumed;
        }
        detail::CryptoCopy(buf_, input, size);
        bufLen_ = size;
        return true;
    }

    bool Final(u8* out) noexcept {
        if (!initialized_ || finalized_ || out == nullptr) {
            return false;
        }
        IncrementCounter(static_cast<u64>(bufLen_));
        detail::CryptoZero(buf_ + bufLen_, kBlockSize - bufLen_);
        Compress(buf_, true);
        for (usize i = 0; i < outLen_; ++i) {
            unsigned shift = static_cast<unsigned>((i & 7u) * 8u);
            out[i] = static_cast<u8>(h_[i >> 3] >> shift);
        }
        detail::CryptoSecureZero(h_, sizeof(h_));
        detail::CryptoSecureZero(buf_, sizeof(buf_));
        finalized_ = true;
        return true;
    }

    usize DigestSize() const noexcept { return outLen_; }

private:
    void Setup() noexcept {
        for (usize i = 0; i < 8; ++i) {
            h_[i] = detail::kBlake2bIv[i];
        }
        h_[0] = static_cast<u64>(h_[0] ^ 0x01010000ull ^
                                 (static_cast<u64>(keyLen_) << 8) ^
                                 static_cast<u64>(outLen_));
        t0_ = 0;
        t1_ = 0;
        detail::CryptoSecureZero(buf_, sizeof(buf_));
        bufLen_ = 0;
        if (keyLen_ != 0) {
            detail::CryptoCopy(buf_, key_, keyLen_);
            bufLen_ = kBlockSize;
        }
        finalized_ = false;
        initialized_ = true;
    }

    void IncrementCounter(u64 inc) noexcept {
        t0_ = static_cast<u64>(t0_ + inc);
        if (t0_ < inc) {
            ++t1_;
        }
    }

    void Compress(const u8* block, bool last) noexcept {
#if FTL_CRYPTO_X86_SIMD
        if (detail::CryptoHasAvx2()) {
            detail::Blake2bCompressAvx2(block, h_, t0_, t1_, last);
            return;
        }
#endif
        detail::Blake2bCompressScalar(block, h_, t0_, t1_, last);
    }

    u64 h_[8];
    u64 t0_;
    u64 t1_;
    u8 buf_[kBlockSize];
    u8 key_[kMaxKeySize];
    usize bufLen_;
    usize outLen_;
    usize keyLen_;
    bool initialized_;
    bool finalized_;
};

inline bool Blake2bDigest(const void* data, usize size, u8* out,
                          usize outLen) noexcept {
    if (out == nullptr) {
        return false;
    }
    Blake2b hash;
    if (!hash.Init(outLen, nullptr, 0)) {
        return false;
    }
    if (!hash.Update(data, size)) {
        return false;
    }
    return hash.Final(out);
}

inline bool Blake2bKeyedDigest(const void* key, usize keyLen, const void* data,
                               usize size, u8* out, usize outLen) noexcept {
    if (out == nullptr) {
        return false;
    }
    Blake2b hash;
    if (!hash.Init(outLen, key, keyLen)) {
        return false;
    }
    if (!hash.Update(data, size)) {
        return false;
    }
    return hash.Final(out);
}

class Blake2s {
public:
    static constexpr usize kBlockSize = 64;
    static constexpr usize kMaxDigestSize = 32;
    static constexpr usize kMaxKeySize = 32;

    Blake2s() noexcept
        : h_{}, t0_(0), t1_(0), buf_{}, key_{}, bufLen_(0), outLen_(0),
          keyLen_(0), initialized_(false), finalized_(false) {
        Init(kMaxDigestSize, nullptr, 0);
    }
    ~Blake2s() noexcept { Zeroize(); }

    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }

    bool Init(usize outLen = kMaxDigestSize, const void* key = nullptr,
              usize keyLen = 0) noexcept {
        Zeroize();
        initialized_ = false;
        finalized_ = false;
        if (outLen == 0 || outLen > kMaxDigestSize || keyLen > kMaxKeySize) {
            return false;
        }
        if (keyLen != 0 && key == nullptr) {
            return false;
        }
        outLen_ = outLen;
        keyLen_ = keyLen;
        detail::CryptoSecureZero(key_, sizeof(key_));
        if (keyLen != 0) {
            detail::CryptoCopy(key_, static_cast<const u8*>(key), keyLen);
        }
        Setup();
        return true;
    }

    void Reset() noexcept {
        if (initialized_) {
            Setup();
        }
    }

    bool Update(const void* data, usize size) noexcept {
        if (!initialized_ || finalized_) {
            return false;
        }
        if (size == 0) {
            return true;
        }
        if (data == nullptr) {
            return false;
        }
        const u8* input = static_cast<const u8*>(data);
        if (bufLen_ == kBlockSize) {
            IncrementCounter(static_cast<u32>(kBlockSize));
            Compress(buf_, false);
            bufLen_ = 0;
        }
        if (bufLen_ != 0) {
            usize space = kBlockSize - bufLen_;
            usize take = size < space ? size : space;
            detail::CryptoCopy(buf_ + bufLen_, input, take);
            bufLen_ += take;
            input += take;
            size -= take;
            if (size == 0) {
                return true;
            }
            IncrementCounter(static_cast<u32>(kBlockSize));
            Compress(buf_, false);
            bufLen_ = 0;
        }
        const usize directBlocks = (size - 1) / kBlockSize;
        if (directBlocks != 0) {
#if FTL_CRYPTO_X86_SIMD
            if (detail::CryptoHasAvx2()) {
                detail::Blake2sCompressManyAvx2(input, directBlocks, h_, &t0_,
                                                &t1_);
            } else
#endif
            {
                for (usize i = 0; i < directBlocks; ++i) {
                    IncrementCounter(static_cast<u32>(kBlockSize));
                    detail::Blake2sCompressScalar(input + i * kBlockSize, h_,
                                                  t0_, t1_, false);
                }
            }
            const usize consumed = directBlocks * kBlockSize;
            input += consumed;
            size -= consumed;
        }
        detail::CryptoCopy(buf_, input, size);
        bufLen_ = size;
        return true;
    }

    bool Final(u8* out) noexcept {
        if (!initialized_ || finalized_ || out == nullptr) {
            return false;
        }
        IncrementCounter(static_cast<u32>(bufLen_));
        detail::CryptoZero(buf_ + bufLen_, kBlockSize - bufLen_);
        Compress(buf_, true);
        for (usize i = 0; i < outLen_; ++i) {
            unsigned shift = static_cast<unsigned>((i & 3u) * 8u);
            out[i] = static_cast<u8>(h_[i >> 2] >> shift);
        }
        detail::CryptoSecureZero(h_, sizeof(h_));
        detail::CryptoSecureZero(buf_, sizeof(buf_));
        finalized_ = true;
        return true;
    }

    usize DigestSize() const noexcept { return outLen_; }

private:
    void Setup() noexcept {
        for (usize i = 0; i < 8; ++i) {
            h_[i] = detail::kBlake2sIv[i];
        }
        h_[0] = static_cast<u32>(h_[0] ^ 0x01010000u ^
                                 (static_cast<u32>(keyLen_) << 8) ^
                                 static_cast<u32>(outLen_));
        t0_ = 0;
        t1_ = 0;
        detail::CryptoSecureZero(buf_, sizeof(buf_));
        bufLen_ = 0;
        if (keyLen_ != 0) {
            detail::CryptoCopy(buf_, key_, keyLen_);
            bufLen_ = kBlockSize;
        }
        finalized_ = false;
        initialized_ = true;
    }

    void IncrementCounter(u32 inc) noexcept {
        u32 previous = t0_;
        t0_ = static_cast<u32>(t0_ + inc);
        if (t0_ < previous) {
            ++t1_;
        }
    }

    void Compress(const u8* block, bool last) noexcept {
#if FTL_CRYPTO_X86_SIMD
        if (detail::CryptoHasAvx2()) {
            detail::Blake2sCompressAvx2(block, h_, t0_, t1_, last);
            return;
        }
#endif
        detail::Blake2sCompressScalar(block, h_, t0_, t1_, last);
    }

    u32 h_[8];
    u32 t0_;
    u32 t1_;
    u8 buf_[kBlockSize];
    u8 key_[kMaxKeySize];
    usize bufLen_;
    usize outLen_;
    usize keyLen_;
    bool initialized_;
    bool finalized_;
};

inline bool Blake2sDigest(const void* data, usize size, u8* out,
                          usize outLen) noexcept {
    if (out == nullptr) {
        return false;
    }
    Blake2s hash;
    if (!hash.Init(outLen, nullptr, 0)) {
        return false;
    }
    if (!hash.Update(data, size)) {
        return false;
    }
    return hash.Final(out);
}

inline bool Blake2sKeyedDigest(const void* key, usize keyLen, const void* data,
                               usize size, u8* out, usize outLen) noexcept {
    if (out == nullptr) {
        return false;
    }
    Blake2s hash;
    if (!hash.Init(outLen, key, keyLen)) {
        return false;
    }
    if (!hash.Update(data, size)) {
        return false;
    }
    return hash.Final(out);
}

} // namespace ftl::sf
