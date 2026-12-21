#pragma once

// BLAKE3 cryptographic hash: streaming/one-shot, XOF, keyed hash and
// derive_key modes. Portable scalar implementation with runtime AVX2 path.
// BLAKE3: потоковый/одноразовый хеш, XOF, ключевой режим и derive_key.
// Internal key material/state is wiped on destruction and by Zeroize();
// caller-owned key buffers are not modified or wiped.

#include "crypto_detail.hpp"
#include "crypto_simd.hpp"

namespace ftl::sf {

namespace detail {

inline constexpr u32 kBlake3Iv[8] = {
    0x6A09E667u, 0xBB67AE85u, 0x3C6EF372u, 0xA54FF53Au,
    0x510E527Fu, 0x9B05688Cu, 0x1F83D9ABu, 0x5BE0CD19u
};

inline constexpr u8 kBlake3Permutation[16] = {
    2, 6, 3, 10, 7, 0, 4, 13, 1, 11, 12, 5, 9, 14, 15, 8
};

// kBlake3Permutation raised to round index; used by unrolled SIMD rounds.
inline constexpr u8 kBlake3PermPow[7][16] = {
    {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15},
    {2, 6, 3, 10, 7, 0, 4, 13, 1, 11, 12, 5, 9, 14, 15, 8},
    {3, 4, 10, 12, 13, 2, 7, 14, 6, 5, 9, 0, 11, 15, 8, 1},
    {10, 7, 12, 9, 14, 3, 13, 15, 4, 0, 11, 2, 5, 8, 1, 6},
    {12, 13, 9, 11, 15, 10, 14, 8, 7, 2, 5, 3, 0, 1, 6, 4},
    {9, 14, 11, 5, 8, 12, 15, 1, 13, 3, 0, 10, 2, 6, 4, 7},
    {11, 15, 5, 0, 1, 9, 8, 6, 14, 10, 2, 12, 3, 4, 7, 13}
};

inline constexpr u32 kBlake3ChunkStart = 1u;
inline constexpr u32 kBlake3ChunkEnd = 2u;
inline constexpr u32 kBlake3Parent = 4u;
inline constexpr u32 kBlake3Root = 8u;
inline constexpr u32 kBlake3KeyedHash = 16u;
inline constexpr u32 kBlake3DeriveKeyContext = 32u;
inline constexpr u32 kBlake3DeriveKeyMaterial = 64u;
inline constexpr usize kBlake3ChunkBytes = 1024;

inline void Blake3G(u32& a, u32& b, u32& c, u32& d, u32 mx,
                    u32 my) noexcept {
    a = static_cast<u32>(a + b + mx);
    d = CryptoRotr32(static_cast<u32>(d ^ a), 16);
    c = static_cast<u32>(c + d);
    b = CryptoRotr32(static_cast<u32>(b ^ c), 12);
    a = static_cast<u32>(a + b + my);
    d = CryptoRotr32(static_cast<u32>(d ^ a), 8);
    c = static_cast<u32>(c + d);
    b = CryptoRotr32(static_cast<u32>(b ^ c), 7);
}

inline void Blake3Round(u32 state[16], const u32 m[16]) noexcept {
    Blake3G(state[0], state[4], state[8], state[12], m[0], m[1]);
    Blake3G(state[1], state[5], state[9], state[13], m[2], m[3]);
    Blake3G(state[2], state[6], state[10], state[14], m[4], m[5]);
    Blake3G(state[3], state[7], state[11], state[15], m[6], m[7]);
    Blake3G(state[0], state[5], state[10], state[15], m[8], m[9]);
    Blake3G(state[1], state[6], state[11], state[12], m[10], m[11]);
    Blake3G(state[2], state[7], state[8], state[13], m[12], m[13]);
    Blake3G(state[3], state[4], state[9], state[14], m[14], m[15]);
}

inline void Blake3PermuteMessage(u32 m[16]) noexcept {
    const u32 t0 = m[0];
    m[0] = m[2];
    m[2] = m[3];
    m[3] = m[10];
    m[10] = m[12];
    m[12] = m[9];
    m[9] = m[11];
    m[11] = m[5];
    m[5] = t0;
    const u32 t1 = m[1];
    m[1] = m[6];
    m[6] = m[4];
    m[4] = m[7];
    m[7] = m[13];
    m[13] = m[14];
    m[14] = m[15];
    m[15] = m[8];
    m[8] = t1;
}

// Post-round state words; callers derive the 8-word chaining value or the
// full 16-word extended output from cv and state.
inline void Blake3CompressWords(const u32 cv[8], const u8* block, u64 counter,
                                u32 blockLen, u32 flags,
                                u32 state[16]) noexcept {
    u32 m[16];
    for (usize i = 0; i < 16; ++i) {
        m[i] = CryptoLoadLE32(block + i * 4u);
    }
    for (usize i = 0; i < 8; ++i) {
        state[i] = cv[i];
        state[i + 8] = kBlake3Iv[i];
    }
    state[12] = static_cast<u32>(counter);
    state[13] = static_cast<u32>(counter >> 32);
    state[14] = blockLen;
    state[15] = flags;
    for (usize round = 0; round < 7; ++round) {
        Blake3Round(state, m);
        if (round != 6) {
            Blake3PermuteMessage(m);
        }
    }
}

inline void Blake3Compress(const u32 cv[8], const u8* block, u64 counter,
                           u32 blockLen, u32 flags, u32 out[16]) noexcept {
    u32 state[16];
    Blake3CompressWords(cv, block, counter, blockLen, flags, state);
    for (usize i = 0; i < 8; ++i) {
        out[i] = static_cast<u32>(state[i] ^ state[i + 8]);
    }
    for (usize i = 0; i < 8; ++i) {
        out[i + 8] = static_cast<u32>(state[i + 8] ^ cv[i]);
    }
}

#if FTL_CRYPTO_X86_SIMD

#define FTL_B3A_G(a, b, c, d, x, y)                                          \
    do {                                                                     \
        (a) = _mm_add_epi32(_mm_add_epi32((a), (b)), (x));                   \
        (d) = _mm_shuffle_epi8(_mm_xor_si128((d), (a)), rot16Mask);          \
        (c) = _mm_add_epi32((c), (d));                                       \
        (b) = _mm_or_si128(_mm_srli_epi32(_mm_xor_si128((b), (c)), 12),      \
                           _mm_slli_epi32(_mm_xor_si128((b), (c)), 20));     \
        (a) = _mm_add_epi32(_mm_add_epi32((a), (b)), (y));                   \
        (d) = _mm_shuffle_epi8(_mm_xor_si128((d), (a)), rot8Mask);           \
        (c) = _mm_add_epi32((c), (d));                                       \
        (b) = _mm_or_si128(_mm_srli_epi32(_mm_xor_si128((b), (c)), 7),       \
                           _mm_slli_epi32(_mm_xor_si128((b), (c)), 25));     \
    } while (false)

#define FTL_B3A_WORD(r, i)                                                   \
    static_cast<int>(CryptoLoadLE32(                                         \
        block + static_cast<usize>(kBlake3PermPow[(r)][(i)]) * 4u))
#define FTL_B3A_ROUND(r)                                                     \
    do {                                                                     \
        __m128i mx = _mm_setr_epi32(                                         \
            FTL_B3A_WORD(r, 0), FTL_B3A_WORD(r, 2), FTL_B3A_WORD(r, 4),      \
            FTL_B3A_WORD(r, 6));                                             \
        __m128i my = _mm_setr_epi32(                                         \
            FTL_B3A_WORD(r, 1), FTL_B3A_WORD(r, 3), FTL_B3A_WORD(r, 5),      \
            FTL_B3A_WORD(r, 7));                                             \
        FTL_B3A_G(row0, row1, row2, row3, mx, my);                           \
        row1 = _mm_shuffle_epi32(row1, _MM_SHUFFLE(0, 3, 2, 1));             \
        row2 = _mm_shuffle_epi32(row2, _MM_SHUFFLE(1, 0, 3, 2));             \
        row3 = _mm_shuffle_epi32(row3, _MM_SHUFFLE(2, 1, 0, 3));             \
        mx = _mm_setr_epi32(                                                 \
            FTL_B3A_WORD(r, 8), FTL_B3A_WORD(r, 10), FTL_B3A_WORD(r, 12),    \
            FTL_B3A_WORD(r, 14));                                            \
        my = _mm_setr_epi32(                                                 \
            FTL_B3A_WORD(r, 9), FTL_B3A_WORD(r, 11), FTL_B3A_WORD(r, 13),    \
            FTL_B3A_WORD(r, 15));                                            \
        FTL_B3A_G(row0, row1, row2, row3, mx, my);                           \
        row1 = _mm_shuffle_epi32(row1, _MM_SHUFFLE(2, 1, 0, 3));             \
        row2 = _mm_shuffle_epi32(row2, _MM_SHUFFLE(1, 0, 3, 2));             \
        row3 = _mm_shuffle_epi32(row3, _MM_SHUFFLE(0, 3, 2, 1));             \
    } while (false)

FTL_CRYPTO_TARGET_AVX2 __attribute__((noinline)) inline void
Blake3CompressAvx2(const u32 cv[8], const u8* block, u64 counter,
                   u32 blockLen, u32 flags, u32 out[16]) noexcept {
    const __m128i rot16Mask = _mm_setr_epi8(
        2, 3, 0, 1, 6, 7, 4, 5, 10, 11, 8, 9, 14, 15, 12, 13);
    const __m128i rot8Mask = _mm_setr_epi8(
        1, 2, 3, 0, 5, 6, 7, 4, 9, 10, 11, 8, 13, 14, 15, 12);

    __m128i row0;
    __m128i row1;
    __builtin_memcpy(&row0, cv, sizeof(row0));
    __builtin_memcpy(&row1, cv + 4, sizeof(row1));
    const __m128i cv0 = row0;
    const __m128i cv1 = row1;
    __m128i row2 = _mm_setr_epi32(
        static_cast<int>(kBlake3Iv[0]), static_cast<int>(kBlake3Iv[1]),
        static_cast<int>(kBlake3Iv[2]), static_cast<int>(kBlake3Iv[3]));
    __m128i row3 = _mm_setr_epi32(
        static_cast<int>(static_cast<u32>(counter)),
        static_cast<int>(static_cast<u32>(counter >> 32)),
        static_cast<int>(blockLen), static_cast<int>(flags));

    FTL_B3A_ROUND(0);
    FTL_B3A_ROUND(1);
    FTL_B3A_ROUND(2);
    FTL_B3A_ROUND(3);
    FTL_B3A_ROUND(4);
    FTL_B3A_ROUND(5);
    FTL_B3A_ROUND(6);

    const __m128i o0 = _mm_xor_si128(row0, row2);
    const __m128i o1 = _mm_xor_si128(row1, row3);
    const __m128i o2 = _mm_xor_si128(row2, cv0);
    const __m128i o3 = _mm_xor_si128(row3, cv1);
    __builtin_memcpy(out, &o0, sizeof(o0));
    __builtin_memcpy(out + 4, &o1, sizeof(o1));
    __builtin_memcpy(out + 8, &o2, sizeof(o2));
    __builtin_memcpy(out + 12, &o3, sizeof(o3));
}

#undef FTL_B3A_ROUND
#undef FTL_B3A_WORD
#undef FTL_B3A_G

#define FTL_B3V_G(a, b, c, d, x, y)                                          \
    do {                                                                     \
        (a) = _mm256_add_epi32(_mm256_add_epi32((a), (b)), (x));             \
        (d) = _mm256_shuffle_epi8(_mm256_xor_si256((d), (a)), rot16Mask);    \
        (c) = _mm256_add_epi32((c), (d));                                    \
        {                                                                    \
            const __m256i t = _mm256_xor_si256((b), (c));                    \
            (b) = _mm256_or_si256(_mm256_srli_epi32(t, 12),                  \
                                  _mm256_slli_epi32(t, 20));                 \
        }                                                                    \
        (a) = _mm256_add_epi32(_mm256_add_epi32((a), (b)), (y));             \
        (d) = _mm256_shuffle_epi8(_mm256_xor_si256((d), (a)), rot8Mask);     \
        (c) = _mm256_add_epi32((c), (d));                                    \
        {                                                                    \
            const __m256i t = _mm256_xor_si256((b), (c));                    \
            (b) = _mm256_or_si256(_mm256_srli_epi32(t, 7),                   \
                                  _mm256_slli_epi32(t, 25));                 \
        }                                                                    \
    } while (false)

#define FTL_B3V_ROUND(r)                                                     \
    do {                                                                     \
        FTL_B3V_G(v0, v4, v8, v12, m[kBlake3PermPow[(r)][0]],                \
                  m[kBlake3PermPow[(r)][1]]);                                \
        FTL_B3V_G(v1, v5, v9, v13, m[kBlake3PermPow[(r)][2]],                \
                  m[kBlake3PermPow[(r)][3]]);                                \
        FTL_B3V_G(v2, v6, v10, v14, m[kBlake3PermPow[(r)][4]],               \
                  m[kBlake3PermPow[(r)][5]]);                                \
        FTL_B3V_G(v3, v7, v11, v15, m[kBlake3PermPow[(r)][6]],               \
                  m[kBlake3PermPow[(r)][7]]);                                \
        FTL_B3V_G(v0, v5, v10, v15, m[kBlake3PermPow[(r)][8]],               \
                  m[kBlake3PermPow[(r)][9]]);                                \
        FTL_B3V_G(v1, v6, v11, v12, m[kBlake3PermPow[(r)][10]],              \
                  m[kBlake3PermPow[(r)][11]]);                               \
        FTL_B3V_G(v2, v7, v8, v13, m[kBlake3PermPow[(r)][12]],               \
                  m[kBlake3PermPow[(r)][13]]);                               \
        FTL_B3V_G(v3, v4, v9, v14, m[kBlake3PermPow[(r)][14]],               \
                  m[kBlake3PermPow[(r)][15]]);                               \
    } while (false)

#define FTL_B3V_LOAD_MSG(offset, base)                                       \
    do {                                                                     \
        __m256i r0;                                                          \
        __m256i r1;                                                          \
        __m256i r2;                                                          \
        __m256i r3;                                                          \
        __m256i r4;                                                          \
        __m256i r5;                                                          \
        __m256i r6;                                                          \
        __m256i r7;                                                          \
        __builtin_memcpy(&r0, ptrs[0] + blockOffset + (offset),              \
                         sizeof(r0));                                        \
        __builtin_memcpy(&r1, ptrs[1] + blockOffset + (offset),              \
                         sizeof(r1));                                        \
        __builtin_memcpy(&r2, ptrs[2] + blockOffset + (offset),              \
                         sizeof(r2));                                        \
        __builtin_memcpy(&r3, ptrs[3] + blockOffset + (offset),              \
                         sizeof(r3));                                        \
        __builtin_memcpy(&r4, ptrs[4] + blockOffset + (offset),              \
                         sizeof(r4));                                        \
        __builtin_memcpy(&r5, ptrs[5] + blockOffset + (offset),              \
                         sizeof(r5));                                        \
        __builtin_memcpy(&r6, ptrs[6] + blockOffset + (offset),              \
                         sizeof(r6));                                        \
        __builtin_memcpy(&r7, ptrs[7] + blockOffset + (offset),              \
                         sizeof(r7));                                        \
        const __m256i t0 = _mm256_unpacklo_epi32(r0, r1);                    \
        const __m256i t1 = _mm256_unpackhi_epi32(r0, r1);                    \
        const __m256i t2 = _mm256_unpacklo_epi32(r2, r3);                    \
        const __m256i t3 = _mm256_unpackhi_epi32(r2, r3);                    \
        const __m256i t4 = _mm256_unpacklo_epi32(r4, r5);                    \
        const __m256i t5 = _mm256_unpackhi_epi32(r4, r5);                    \
        const __m256i t6 = _mm256_unpacklo_epi32(r6, r7);                    \
        const __m256i t7 = _mm256_unpackhi_epi32(r6, r7);                    \
        const __m256i u0 = _mm256_unpacklo_epi64(t0, t2);                    \
        const __m256i u1 = _mm256_unpackhi_epi64(t0, t2);                    \
        const __m256i u2 = _mm256_unpacklo_epi64(t1, t3);                    \
        const __m256i u3 = _mm256_unpackhi_epi64(t1, t3);                    \
        const __m256i w0 = _mm256_unpacklo_epi64(t4, t6);                    \
        const __m256i w1 = _mm256_unpackhi_epi64(t4, t6);                    \
        const __m256i w2 = _mm256_unpacklo_epi64(t5, t7);                    \
        const __m256i w3 = _mm256_unpackhi_epi64(t5, t7);                    \
        m[(base) + 0] = _mm256_permute2x128_si256(u0, w0, 0x20);             \
        m[(base) + 1] = _mm256_permute2x128_si256(u1, w1, 0x20);             \
        m[(base) + 2] = _mm256_permute2x128_si256(u2, w2, 0x20);             \
        m[(base) + 3] = _mm256_permute2x128_si256(u3, w3, 0x20);             \
        m[(base) + 4] = _mm256_permute2x128_si256(u0, w0, 0x31);             \
        m[(base) + 5] = _mm256_permute2x128_si256(u1, w1, 0x31);             \
        m[(base) + 6] = _mm256_permute2x128_si256(u2, w2, 0x31);             \
        m[(base) + 7] = _mm256_permute2x128_si256(u3, w3, 0x31);             \
    } while (false)

// Hashes up to 8 full 1024-byte chunks in parallel across AVX2 lanes.
// Lanes >= count reuse lane 0; only count output CVs are written.
FTL_CRYPTO_TARGET_AVX2 __attribute__((noinline)) inline void
Blake3HashChunks8Avx2(const u32* keyWords, u32 modeFlags, const u8* base,
                      usize count, u64 firstCounter, u32* cvOut) noexcept {
    const __m256i rot16Mask = _mm256_setr_epi8(
        2, 3, 0, 1, 6, 7, 4, 5, 10, 11, 8, 9, 14, 15, 12, 13,
        2, 3, 0, 1, 6, 7, 4, 5, 10, 11, 8, 9, 14, 15, 12, 13);
    const __m256i rot8Mask = _mm256_setr_epi8(
        1, 2, 3, 0, 5, 6, 7, 4, 9, 10, 11, 8, 13, 14, 15, 12,
        1, 2, 3, 0, 5, 6, 7, 4, 9, 10, 11, 8, 13, 14, 15, 12);

    const u8* ptrs[8];
    for (usize lane = 0; lane < 8; ++lane) {
        const usize index = lane < count ? lane : 0;
        ptrs[lane] = base + index * kBlake3ChunkBytes;
    }

    alignas(32) u32 counterLow[8];
    alignas(32) u32 counterHigh[8];
    for (usize lane = 0; lane < 8; ++lane) {
        const u64 index = lane < count ? static_cast<u64>(lane) : 0ull;
        const u64 counter = static_cast<u64>(firstCounter + index);
        counterLow[lane] = static_cast<u32>(counter);
        counterHigh[lane] = static_cast<u32>(counter >> 32);
    }
    __m256i counterLo;
    __m256i counterHi;
    __builtin_memcpy(&counterLo, counterLow, sizeof(counterLo));
    __builtin_memcpy(&counterHi, counterHigh, sizeof(counterHi));

    const __m256i iv0 = _mm256_set1_epi32(static_cast<int>(kBlake3Iv[0]));
    const __m256i iv1 = _mm256_set1_epi32(static_cast<int>(kBlake3Iv[1]));
    const __m256i iv2 = _mm256_set1_epi32(static_cast<int>(kBlake3Iv[2]));
    const __m256i iv3 = _mm256_set1_epi32(static_cast<int>(kBlake3Iv[3]));
    const __m256i blockLenVec = _mm256_set1_epi32(64);
    const __m256i flagsStart = _mm256_set1_epi32(
        static_cast<int>(static_cast<u32>(modeFlags | kBlake3ChunkStart)));
    const __m256i flagsMid = _mm256_set1_epi32(
        static_cast<int>(static_cast<u32>(modeFlags)));
    const __m256i flagsEnd = _mm256_set1_epi32(
        static_cast<int>(static_cast<u32>(modeFlags | kBlake3ChunkEnd)));

    __m256i c0 = _mm256_set1_epi32(static_cast<int>(keyWords[0]));
    __m256i c1 = _mm256_set1_epi32(static_cast<int>(keyWords[1]));
    __m256i c2 = _mm256_set1_epi32(static_cast<int>(keyWords[2]));
    __m256i c3 = _mm256_set1_epi32(static_cast<int>(keyWords[3]));
    __m256i c4 = _mm256_set1_epi32(static_cast<int>(keyWords[4]));
    __m256i c5 = _mm256_set1_epi32(static_cast<int>(keyWords[5]));
    __m256i c6 = _mm256_set1_epi32(static_cast<int>(keyWords[6]));
    __m256i c7 = _mm256_set1_epi32(static_cast<int>(keyWords[7]));

    for (usize blockIndex = 0; blockIndex < 16; ++blockIndex) {
        const usize blockOffset = blockIndex * 64u;
        __m256i m[16];
        FTL_B3V_LOAD_MSG(0u, 0);
        FTL_B3V_LOAD_MSG(32u, 8);

        const __m256i flagsVec = blockIndex == 0 ? flagsStart
                                 : blockIndex == 15 ? flagsEnd
                                                    : flagsMid;
        __m256i v0 = c0;
        __m256i v1 = c1;
        __m256i v2 = c2;
        __m256i v3 = c3;
        __m256i v4 = c4;
        __m256i v5 = c5;
        __m256i v6 = c6;
        __m256i v7 = c7;
        __m256i v8 = iv0;
        __m256i v9 = iv1;
        __m256i v10 = iv2;
        __m256i v11 = iv3;
        __m256i v12 = counterLo;
        __m256i v13 = counterHi;
        __m256i v14 = blockLenVec;
        __m256i v15 = flagsVec;

        FTL_B3V_ROUND(0);
        FTL_B3V_ROUND(1);
        FTL_B3V_ROUND(2);
        FTL_B3V_ROUND(3);
        FTL_B3V_ROUND(4);
        FTL_B3V_ROUND(5);
        FTL_B3V_ROUND(6);

        c0 = _mm256_xor_si256(v0, v8);
        c1 = _mm256_xor_si256(v1, v9);
        c2 = _mm256_xor_si256(v2, v10);
        c3 = _mm256_xor_si256(v3, v11);
        c4 = _mm256_xor_si256(v4, v12);
        c5 = _mm256_xor_si256(v5, v13);
        c6 = _mm256_xor_si256(v6, v14);
        c7 = _mm256_xor_si256(v7, v15);
    }

#define FTL_B3V_STORE_CV(index, vec)                                         \
    do {                                                                     \
        alignas(32) u32 laneValues[8];                                       \
        __builtin_memcpy(laneValues, &(vec), sizeof(laneValues));            \
        for (usize lane = 0; lane < count; ++lane) {                         \
            cvOut[lane * 8u + (index)] = laneValues[lane];                   \
        }                                                                    \
    } while (false)
    FTL_B3V_STORE_CV(0, c0);
    FTL_B3V_STORE_CV(1, c1);
    FTL_B3V_STORE_CV(2, c2);
    FTL_B3V_STORE_CV(3, c3);
    FTL_B3V_STORE_CV(4, c4);
    FTL_B3V_STORE_CV(5, c5);
    FTL_B3V_STORE_CV(6, c6);
    FTL_B3V_STORE_CV(7, c7);
#undef FTL_B3V_STORE_CV
}

#undef FTL_B3V_LOAD_MSG
#undef FTL_B3V_ROUND
#undef FTL_B3V_G

#endif

inline void Blake3CompressDispatch(const u32 cv[8], const u8* block,
                                   u64 counter, u32 blockLen, u32 flags,
                                   u32 out[16]) noexcept {
#if FTL_CRYPTO_X86_SIMD
    if (CryptoHasAvx2()) {
        Blake3CompressAvx2(cv, block, counter, blockLen, flags, out);
        return;
    }
#endif
    Blake3Compress(cv, block, counter, blockLen, flags, out);
}

struct Blake3Output {
    u32 inputCv[8];
    u8 block[64];
    u64 counter;
    u32 blockLen;
    u32 flags;
};

inline void Blake3OutputCv(const Blake3Output& output, u32 cv[8]) noexcept {
    u32 words[16];
    Blake3CompressDispatch(output.inputCv, output.block, output.counter,
                           output.blockLen, output.flags, words);
    for (usize i = 0; i < 8; ++i) {
        cv[i] = words[i];
    }
}

inline void Blake3OutputRootBytes(const Blake3Output& output,
                                  u64 outputBlockCounter,
                                  u8 bytes[64]) noexcept {
    u32 words[16];
    Blake3CompressDispatch(output.inputCv, output.block, outputBlockCounter,
                           output.blockLen,
                           static_cast<u32>(output.flags | kBlake3Root),
                           words);
    for (usize i = 0; i < 16; ++i) {
        CryptoStoreLE32(bytes + i * 4u, words[i]);
    }
}

inline void Blake3ParentOutput(const u32 leftCv[8], const u32 rightCv[8],
                               const u32 keyWords[8], u32 modeFlags,
                               Blake3Output& output) noexcept {
    for (usize i = 0; i < 8; ++i) {
        output.inputCv[i] = keyWords[i];
    }
    for (usize i = 0; i < 8; ++i) {
        CryptoStoreLE32(output.block + i * 4u, leftCv[i]);
        CryptoStoreLE32(output.block + 32u + i * 4u, rightCv[i]);
    }
    output.counter = 0;
    output.blockLen = 64;
    output.flags = static_cast<u32>(modeFlags | kBlake3Parent);
}

} // namespace detail

class Blake3 {
public:
    static constexpr usize kDigestSize = 32;
    static constexpr usize kKeySize = 32;
    static constexpr usize kBlockSize = 64;
    static constexpr usize kChunkSize = 1024;
    static constexpr usize kContextMaxSize = 0xFFFFFFFFu;
    static constexpr usize kMaxDepth = 54;

    Blake3() noexcept
        : keyWords_{}, modeFlags_(0), cvStack_{}, stackLen_(0),
          chunk_{}, chunkLen_(0), chunkCounter_(0), initialized_(false),
          finalized_(false) {
        Init();
    }
    ~Blake3() noexcept { Zeroize(); }

    bool Init() noexcept {
        Invalidate();
        u32 keyWords[8];
        for (usize i = 0; i < 8; ++i) {
            keyWords[i] = detail::kBlake3Iv[i];
        }
        bool ok = InitWithKeyWords(keyWords, 0);
        detail::CryptoSecureZero(keyWords, sizeof(keyWords));
        if (!ok) {
            Invalidate();
        }
        return ok;
    }

    bool InitKeyed(const void* key, usize keyLen = kKeySize) noexcept {
        Invalidate();
        if (key == nullptr || keyLen != kKeySize) {
            return false;
        }
        const u8* k = static_cast<const u8*>(key);
        u32 keyWords[8];
        for (usize i = 0; i < 8; ++i) {
            keyWords[i] = detail::CryptoLoadLE32(k + i * 4u);
        }
        bool ok = InitWithKeyWords(keyWords, detail::kBlake3KeyedHash);
        detail::CryptoSecureZero(keyWords, sizeof(keyWords));
        if (!ok) {
            Invalidate();
        }
        return ok;
    }

    // ctx is an application/version context string; contextLen is in bytes.
    bool InitDeriveKey(const void* context, usize contextLen) noexcept {
        Invalidate();
        if (contextLen != 0 && context == nullptr) {
            return false;
        }
#if (defined(__SIZEOF_SIZE_T__) && __SIZEOF_SIZE_T__ > 4) || defined(_WIN64)
        if (static_cast<u64>(contextLen) > 0xFFFFFFFFull) {
            return false;
        }
#endif
        bool ok = false;
        u8 contextKey[32];
        u32 keyWords[8];
        detail::CryptoSecureZero(keyWords, sizeof(keyWords));
        Blake3 contextHasher;
        if (contextHasher.InitWithKeyWords(detail::kBlake3Iv,
                                            detail::kBlake3DeriveKeyContext) &&
            contextHasher.Update(context, contextLen) &&
            contextHasher.Final(contextKey, sizeof(contextKey))) {
            for (usize i = 0; i < 8; ++i) {
                keyWords[i] = detail::CryptoLoadLE32(contextKey + i * 4u);
            }
            ok = InitWithKeyWords(keyWords, detail::kBlake3DeriveKeyMaterial);
        }
        contextHasher.Zeroize();
        detail::CryptoSecureZero(contextKey, sizeof(contextKey));
        detail::CryptoSecureZero(keyWords, sizeof(keyWords));
        if (!ok) {
            Invalidate();
        }
        return ok;
    }

    // Restores the initial hashing state of the configured mode and key.
    void Reset() noexcept {
        if (initialized_) {
            InitWithKeyWords(keyWords_, modeFlags_);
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
        if (chunkLen_ != 0) {
            const usize space = kChunkSize - chunkLen_;
            const usize take = size < space ? size : space;
            detail::CryptoCopy(chunk_ + chunkLen_, input, take);
            chunkLen_ += take;
            input += take;
            size -= take;
            if (size == 0) {
                return true;
            }
            if (!CompleteChunk()) {
                return false;
            }
        }
        const usize fullChunks = (size - 1) / kChunkSize;
        if (fullChunks != 0) {
            constexpr u64 kMaxCounter = 0xFFFFFFFFFFFFFFFFull;
            const u64 capacity = kMaxCounter - chunkCounter_;
            usize toProcess = fullChunks;
            bool overflow = false;
            if (static_cast<u64>(fullChunks) > capacity) {
                toProcess = static_cast<usize>(capacity);
                overflow = true;
            }
            const u8* cursor = input;
            usize remaining = toProcess;
            u32 cv[8];
#if FTL_CRYPTO_X86_SIMD
            const bool useAvx2 = detail::CryptoHasAvx2();
#endif
            while (remaining != 0) {
#if FTL_CRYPTO_X86_SIMD
                if (useAvx2 && remaining >= 3) {
                    const usize count = remaining < 8 ? remaining : 8;
                    u32 cvs[8][8];
                    detail::Blake3HashChunks8Avx2(
                        keyWords_, modeFlags_, cursor, count, chunkCounter_,
                        &cvs[0][0]);
                    for (usize lane = 0; lane < count; ++lane) {
                        if (!PushChunkCv(&cvs[lane][0], chunkCounter_ + 1)) {
                            return false;
                        }
                        ++chunkCounter_;
                    }
                    cursor += count * kChunkSize;
                    remaining -= count;
                    continue;
                }
#endif
                ComputeChunkCv(cursor, kChunkSize, chunkCounter_, cv);
                if (!PushChunkCv(cv, chunkCounter_ + 1)) {
                    return false;
                }
                ++chunkCounter_;
                cursor += kChunkSize;
                --remaining;
            }
            const usize processedBytes = toProcess * kChunkSize;
            input += processedBytes;
            size -= processedBytes;
            if (overflow) {
                detail::CryptoCopy(chunk_, input, kChunkSize);
                chunkLen_ = kChunkSize;
                return false;
            }
        }
        detail::CryptoCopy(chunk_, input, size);
        chunkLen_ = size;
        return true;
    }

    // Produces outLen bytes (default 32); outLen may be arbitrary for XOF use.
    bool Final(u8* out, usize outLen = kDigestSize) noexcept {
        if (!initialized_ || finalized_) {
            return false;
        }
        if (outLen != 0 && out == nullptr) {
            return false;
        }
        detail::Blake3Output root;
        FinalizeRoot(root);
        u64 blockCounter = 0;
        usize offset = 0;
        while (offset < outLen) {
            u8 blockBytes[64];
            detail::Blake3OutputRootBytes(root, blockCounter, blockBytes);
            usize remaining = outLen - offset;
            usize take = remaining < 64 ? remaining : 64;
            detail::CryptoCopy(out + offset, blockBytes, take);
            detail::CryptoSecureZero(blockBytes, sizeof(blockBytes));
            offset += take;
            ++blockCounter;
        }
        detail::CryptoSecureZero(&root, sizeof(root));
        finalized_ = true;
        return true;
    }

    // Wipes key material and buffered input of this object.
    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }

    bool IsInitialized() const noexcept { return initialized_; }

    static bool Hash(const void* data, usize size, u8* out,
                     usize outLen = kDigestSize) noexcept {
        Blake3 hasher;
        const bool ok = hasher.Update(data, size) && hasher.Final(out, outLen);
        hasher.Zeroize();
        return ok;
    }

    static bool HashKeyed(const void* key, usize keyLen, const void* data,
                          usize size, u8* out,
                          usize outLen = kDigestSize) noexcept {
        Blake3 hasher;
        const bool ok = hasher.InitKeyed(key, keyLen) &&
                        hasher.Update(data, size) && hasher.Final(out, outLen);
        hasher.Zeroize();
        return ok;
    }

    static bool HashDeriveKey(const void* context, usize contextLen,
                              const void* data, usize size, u8* out,
                              usize outLen = kDigestSize) noexcept {
        Blake3 hasher;
        const bool ok = hasher.InitDeriveKey(context, contextLen) &&
                        hasher.Update(data, size) && hasher.Final(out, outLen);
        hasher.Zeroize();
        return ok;
    }

private:
    void Invalidate() noexcept {
        detail::CryptoSecureZero(this, sizeof(*this));
        initialized_ = false;
        finalized_ = false;
    }

    bool InitWithKeyWords(const u32 keyWordsIn[8], u32 modeFlags) noexcept {
        u32 localKey[8];
        for (usize i = 0; i < 8; ++i) {
            localKey[i] = keyWordsIn[i];
        }
        for (usize i = 0; i < 8; ++i) {
            keyWords_[i] = localKey[i];
        }
        detail::CryptoSecureZero(localKey, sizeof(localKey));
        modeFlags_ = modeFlags;
        stackLen_ = 0;
        chunkLen_ = 0;
        chunkCounter_ = 0;
        detail::CryptoSecureZero(cvStack_, sizeof(cvStack_));
        detail::CryptoSecureZero(chunk_, sizeof(chunk_));
        finalized_ = false;
        initialized_ = true;
        return true;
    }

    bool CompleteChunk() noexcept {
        if (chunkCounter_ == 0xFFFFFFFFFFFFFFFFull) {
            return false;
        }
        u32 cv[8];
        ComputeChunkCv(chunk_, kChunkSize, chunkCounter_, cv);
        if (!PushChunkCv(cv, chunkCounter_ + 1)) {
            return false;
        }
        ++chunkCounter_;
        chunkLen_ = 0;
        return true;
    }

    void ComputeChunkOutput(const u8* data, usize len, u64 chunkCounter,
                            detail::Blake3Output& output) const noexcept {
        u32 cv[8];
        for (usize i = 0; i < 8; ++i) {
            cv[i] = keyWords_[i];
        }
        const usize blocks =
            (len == 0) ? 1 : (len + kBlockSize - 1) / kBlockSize;
        u32 words[16];
        for (usize blockIndex = 0; blockIndex + 1 < blocks; ++blockIndex) {
            u32 flags = modeFlags_;
            if (blockIndex == 0) {
                flags = static_cast<u32>(flags | detail::kBlake3ChunkStart);
            }
            detail::Blake3CompressDispatch(cv, data + blockIndex * kBlockSize,
                                           chunkCounter, 64, flags, words);
            for (usize i = 0; i < 8; ++i) {
                cv[i] = words[i];
            }
        }
        const usize lastIndex = blocks - 1;
        const usize lastOffset = lastIndex * kBlockSize;
        const usize lastLen = len > lastOffset ? len - lastOffset : 0;
        for (usize i = 0; i < 8; ++i) {
            output.inputCv[i] = cv[i];
        }
        if (lastLen != 0) {
            detail::CryptoCopy(output.block, data + lastOffset, lastLen);
        }
        detail::CryptoZero(output.block + lastLen, kBlockSize - lastLen);
        output.counter = chunkCounter;
        output.blockLen = static_cast<u32>(lastLen);
        u32 flags = modeFlags_;
        if (lastIndex == 0) {
            flags = static_cast<u32>(flags | detail::kBlake3ChunkStart);
        }
        output.flags = static_cast<u32>(flags | detail::kBlake3ChunkEnd);
    }

    void ComputeChunkCv(const u8* data, usize len, u64 chunkCounter,
                        u32 cvOut[8]) const noexcept {
        u32 cv[8];
        for (usize i = 0; i < 8; ++i) {
            cv[i] = keyWords_[i];
        }
        const usize blocks =
            (len == 0) ? 1 : (len + kBlockSize - 1) / kBlockSize;
        u32 words[16];
        for (usize blockIndex = 0; blockIndex + 1 < blocks; ++blockIndex) {
            u32 flags = modeFlags_;
            if (blockIndex == 0) {
                flags = static_cast<u32>(flags | detail::kBlake3ChunkStart);
            }
            detail::Blake3CompressDispatch(cv, data + blockIndex * kBlockSize,
                                           chunkCounter, 64, flags, words);
            for (usize i = 0; i < 8; ++i) {
                cv[i] = words[i];
            }
        }
        const usize lastIndex = blocks - 1;
        const usize lastOffset = lastIndex * kBlockSize;
        const usize lastLen = len > lastOffset ? len - lastOffset : 0;
        u8 lastBlock[64];
        if (lastLen != 0) {
            detail::CryptoCopy(lastBlock, data + lastOffset, lastLen);
        }
        detail::CryptoZero(lastBlock + lastLen, kBlockSize - lastLen);
        u32 flags = modeFlags_;
        if (lastIndex == 0) {
            flags = static_cast<u32>(flags | detail::kBlake3ChunkStart);
        }
        flags = static_cast<u32>(flags | detail::kBlake3ChunkEnd);
        detail::Blake3CompressDispatch(cv, lastBlock, chunkCounter,
                                       static_cast<u32>(lastLen), flags,
                                       words);
        for (usize i = 0; i < 8; ++i) {
            cvOut[i] = words[i];
        }
    }

    bool PushChunkCv(const u32 cv[8], u64 totalChunks) noexcept {
        u32 newCv[8];
        for (usize i = 0; i < 8; ++i) {
            newCv[i] = cv[i];
        }
        u64 total = totalChunks;
        while ((total & 1u) == 0) {
            if (stackLen_ == 0) {
                return false;
            }
            u32 leftCv[8];
            --stackLen_;
            for (usize i = 0; i < 8; ++i) {
                leftCv[i] = cvStack_[stackLen_][i];
            }
            detail::Blake3Output parent;
            detail::Blake3ParentOutput(leftCv, newCv, keyWords_, modeFlags_,
                                       parent);
            detail::Blake3OutputCv(parent, newCv);
            total >>= 1;
        }
        if (stackLen_ >= kMaxDepth) {
            return false;
        }
        for (usize i = 0; i < 8; ++i) {
            cvStack_[stackLen_][i] = newCv[i];
        }
        ++stackLen_;
        return true;
    }

    void FinalizeRoot(detail::Blake3Output& root) const noexcept {
        ComputeChunkOutput(chunk_, chunkLen_, chunkCounter_, root);
        for (usize level = stackLen_; level > 0; --level) {
            u32 rightCv[8];
            detail::Blake3OutputCv(root, rightCv);
            u32 leftCv[8];
            for (usize i = 0; i < 8; ++i) {
                leftCv[i] = cvStack_[level - 1][i];
            }
            detail::Blake3Output parent;
            detail::Blake3ParentOutput(leftCv, rightCv, keyWords_, modeFlags_,
                                       parent);
            root = parent;
            detail::CryptoSecureZero(rightCv, sizeof(rightCv));
            detail::CryptoSecureZero(leftCv, sizeof(leftCv));
            detail::CryptoSecureZero(&parent, sizeof(parent));
        }
    }

    u32 keyWords_[8];
    u32 modeFlags_;
    u32 cvStack_[kMaxDepth][8];
    usize stackLen_;
    u8 chunk_[kChunkSize];
    usize chunkLen_;
    u64 chunkCounter_;
    bool initialized_;
    bool finalized_;
};

inline bool Blake3Hash(const void* data, usize size, u8* out,
                       usize outLen = 32) noexcept {
    return Blake3::Hash(data, size, out, outLen);
}

inline bool Blake3KeyedHash(const void* key, usize keyLen, const void* data,
                            usize size, u8* out, usize outLen = 32) noexcept {
    return Blake3::HashKeyed(key, keyLen, data, size, out, outLen);
}

inline bool Blake3DeriveKey(const void* context, usize contextLen,
                            const void* data, usize size, u8* out,
                            usize outLen = 32) noexcept {
    return Blake3::HashDeriveKey(context, contextLen, data, size, out, outLen);
}

} // namespace ftl::sf
