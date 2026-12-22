#pragma once

// ChaCha20, Poly1305 and ChaCha20-Poly1305 AEAD (RFC 8439).
// ChaCha20, Poly1305 и AEAD ChaCha20-Poly1305 по RFC 8439.

#include "crypto_detail.hpp"
#include "crypto_simd.hpp"
#include "sha256.hpp"

namespace ftl::sf {

namespace detail {

inline void ChaChaQuarterRound(u32& a, u32& b, u32& c, u32& d) noexcept {
    a = static_cast<u32>(a + b);
    d = CryptoRotl32(static_cast<u32>(d ^ a), 16);
    c = static_cast<u32>(c + d);
    b = CryptoRotl32(static_cast<u32>(b ^ c), 12);
    a = static_cast<u32>(a + b);
    d = CryptoRotl32(static_cast<u32>(d ^ a), 8);
    c = static_cast<u32>(c + d);
    b = CryptoRotl32(static_cast<u32>(b ^ c), 7);
}

inline void Poly1305MulAdd(u32& h0, u32& h1, u32& h2, u32& h3, u32& h4,
                           u32 m0, u32 m1, u32 m2, u32 m3, u32 m4,
                           u32 r0, u32 r1, u32 r2, u32 r3, u32 r4,
                           u32 s1, u32 s2, u32 s3, u32 s4) noexcept {
    const u32 mask26 = 0x3ffffffu;
    const u64 a0 = static_cast<u64>(h0 + m0);
    const u64 a1 = static_cast<u64>(h1 + m1);
    const u64 a2 = static_cast<u64>(h2 + m2);
    const u64 a3 = static_cast<u64>(h3 + m3);
    const u64 a4 = static_cast<u64>(h4 + m4);
    const u64 d0 = a0 * r0 + a1 * s4 + a2 * s3 + a3 * s2 + a4 * s1;
    const u64 d1 = a0 * r1 + a1 * r0 + a2 * s4 + a3 * s3 + a4 * s2;
    const u64 d2 = a0 * r2 + a1 * r1 + a2 * r0 + a3 * s4 + a4 * s3;
    const u64 d3 = a0 * r3 + a1 * r2 + a2 * r1 + a3 * r0 + a4 * s4;
    const u64 d4 = a0 * r4 + a1 * r3 + a2 * r2 + a3 * r1 + a4 * r0;
    u64 c = d0 >> 26;
    u64 w0 = d0 & mask26;
    u64 w1 = (d1 + c) & mask26;
    c = (d1 + c) >> 26;
    u64 w2 = (d2 + c) & mask26;
    c = (d2 + c) >> 26;
    u64 w3 = (d3 + c) & mask26;
    c = (d3 + c) >> 26;
    u64 w4 = (d4 + c) & mask26;
    c = (d4 + c) >> 26;
    w0 += c * 5u;
    c = w0 >> 26;
    w0 &= mask26;
    w1 += c;
    h0 = static_cast<u32>(w0);
    h1 = static_cast<u32>(w1);
    h2 = static_cast<u32>(w2);
    h3 = static_cast<u32>(w3);
    h4 = static_cast<u32>(w4);
}

inline void Poly1305Mul26(u32 out[5], const u32 a[5], const u32 b[5]) noexcept {
    u32 h0 = 0;
    u32 h1 = 0;
    u32 h2 = 0;
    u32 h3 = 0;
    u32 h4 = 0;
    Poly1305MulAdd(h0, h1, h2, h3, h4, a[0], a[1], a[2], a[3], a[4],
                   b[0], b[1], b[2], b[3], b[4],
                   static_cast<u32>(b[1] * 5u), static_cast<u32>(b[2] * 5u),
                   static_cast<u32>(b[3] * 5u), static_cast<u32>(b[4] * 5u));
    out[0] = h0;
    out[1] = h1;
    out[2] = h2;
    out[3] = h3;
    out[4] = h4;
}

inline void Poly1305Block(u32 h[5], const u32 r[5], const u8* block,
                          u32 hibit) noexcept {
    const u32 mask26 = 0x3ffffffu;
    const u32 m0 = static_cast<u32>(CryptoLoadLE32(block) & mask26);
    const u32 m1 = static_cast<u32>(
        (CryptoLoadLE32(block + 3) >> 2) & mask26);
    const u32 m2 = static_cast<u32>(
        (CryptoLoadLE32(block + 6) >> 4) & mask26);
    const u32 m3 = static_cast<u32>(
        (CryptoLoadLE32(block + 9) >> 6) & mask26);
    const u32 m4 = static_cast<u32>(
        (CryptoLoadLE32(block + 12) >> 8) | hibit);
    Poly1305MulAdd(h[0], h[1], h[2], h[3], h[4], m0, m1, m2, m3, m4,
                   r[0], r[1], r[2], r[3], r[4],
                   static_cast<u32>(r[1] * 5u), static_cast<u32>(r[2] * 5u),
                   static_cast<u32>(r[3] * 5u), static_cast<u32>(r[4] * 5u));
}

#if FTL_CRYPTO_X86_AVX2

#define FTL_CHACHA_AVX2_QR(a, b, c, d)                                       \
    do {                                                                     \
        (a) = _mm256_add_epi32((a), (b));                                    \
        (d) = _mm256_xor_si256((d), (a));                                    \
        (d) = _mm256_shuffle_epi8((d), rot16Mask);                           \
        (c) = _mm256_add_epi32((c), (d));                                    \
        (b) = _mm256_xor_si256((b), (c));                                    \
        (b) = _mm256_or_si256(_mm256_slli_epi32((b), 12),                    \
                              _mm256_srli_epi32((b), 20));                   \
        (a) = _mm256_add_epi32((a), (b));                                    \
        (d) = _mm256_xor_si256((d), (a));                                    \
        (d) = _mm256_shuffle_epi8((d), rot8Mask);                            \
        (c) = _mm256_add_epi32((c), (d));                                    \
        (b) = _mm256_xor_si256((b), (c));                                    \
        (b) = _mm256_or_si256(_mm256_slli_epi32((b), 7),                     \
                              _mm256_srli_epi32((b), 25));                   \
    } while (0)

#define FTL_CHACHA_AVX2_TRANSPOSE8(r0, r1, r2, r3, r4, r5, r6, r7,           \
                                   o0, o1, o2, o3, o4, o5, o6, o7)           \
    do {                                                                     \
        __m256i t0 = _mm256_unpacklo_epi32((r0), (r1));                      \
        __m256i t1 = _mm256_unpackhi_epi32((r0), (r1));                      \
        __m256i t2 = _mm256_unpacklo_epi32((r2), (r3));                      \
        __m256i t3 = _mm256_unpackhi_epi32((r2), (r3));                      \
        __m256i t4 = _mm256_unpacklo_epi32((r4), (r5));                      \
        __m256i t5 = _mm256_unpackhi_epi32((r4), (r5));                      \
        __m256i t6 = _mm256_unpacklo_epi32((r6), (r7));                      \
        __m256i t7 = _mm256_unpackhi_epi32((r6), (r7));                      \
        __m256i u0 = _mm256_unpacklo_epi64(t0, t2);                          \
        __m256i u1 = _mm256_unpackhi_epi64(t0, t2);                          \
        __m256i u2 = _mm256_unpacklo_epi64(t1, t3);                          \
        __m256i u3 = _mm256_unpackhi_epi64(t1, t3);                          \
        __m256i u4 = _mm256_unpacklo_epi64(t4, t6);                          \
        __m256i u5 = _mm256_unpackhi_epi64(t4, t6);                          \
        __m256i u6 = _mm256_unpacklo_epi64(t5, t7);                          \
        __m256i u7 = _mm256_unpackhi_epi64(t5, t7);                          \
        (o0) = _mm256_permute2x128_si256(u0, u4, 0x20);                      \
        (o4) = _mm256_permute2x128_si256(u0, u4, 0x31);                      \
        (o1) = _mm256_permute2x128_si256(u1, u5, 0x20);                      \
        (o5) = _mm256_permute2x128_si256(u1, u5, 0x31);                      \
        (o2) = _mm256_permute2x128_si256(u2, u6, 0x20);                      \
        (o6) = _mm256_permute2x128_si256(u2, u6, 0x31);                      \
        (o3) = _mm256_permute2x128_si256(u3, u7, 0x20);                      \
        (o7) = _mm256_permute2x128_si256(u3, u7, 0x31);                      \
    } while (0)

#define FTL_CHACHA_AVX2_XOR_STORE(dst, src, vec)                             \
    do {                                                                     \
        __m256i tmp;                                                         \
        __builtin_memcpy(&tmp, (src), sizeof(tmp));                          \
        tmp = _mm256_xor_si256(tmp, (vec));                                  \
        __builtin_memcpy((dst), &tmp, sizeof(tmp));                          \
    } while (0)

FTL_CRYPTO_TARGET_AVX2 __attribute__((noinline)) inline void
ChaCha20Avx2Xor512(const u8* key, u32 counter, const u8* nonce,
                   const u8* in, u8* out) noexcept {
    const __m256i rot16Mask = _mm256_setr_epi8(
        2, 3, 0, 1, 6, 7, 4, 5, 10, 11, 8, 9, 14, 15, 12, 13,
        2, 3, 0, 1, 6, 7, 4, 5, 10, 11, 8, 9, 14, 15, 12, 13);
    const __m256i rot8Mask = _mm256_setr_epi8(
        3, 0, 1, 2, 7, 4, 5, 6, 11, 8, 9, 10, 15, 12, 13, 14,
        3, 0, 1, 2, 7, 4, 5, 6, 11, 8, 9, 10, 15, 12, 13, 14);
    const __m256i ctrBase = _mm256_add_epi32(
        _mm256_set1_epi32(static_cast<int>(counter)),
        _mm256_setr_epi32(0, 1, 2, 3, 4, 5, 6, 7));

    __m256i x0 = _mm256_set1_epi32(0x61707865);
    __m256i x1 = _mm256_set1_epi32(0x3320646e);
    __m256i x2 = _mm256_set1_epi32(0x79622d32);
    __m256i x3 = _mm256_set1_epi32(0x6b206574);
    __m256i x4 = _mm256_set1_epi32(
        static_cast<int>(CryptoLoadLE32(key + 0)));
    __m256i x5 = _mm256_set1_epi32(
        static_cast<int>(CryptoLoadLE32(key + 4)));
    __m256i x6 = _mm256_set1_epi32(
        static_cast<int>(CryptoLoadLE32(key + 8)));
    __m256i x7 = _mm256_set1_epi32(
        static_cast<int>(CryptoLoadLE32(key + 12)));
    __m256i x8 = _mm256_set1_epi32(
        static_cast<int>(CryptoLoadLE32(key + 16)));
    __m256i x9 = _mm256_set1_epi32(
        static_cast<int>(CryptoLoadLE32(key + 20)));
    __m256i x10 = _mm256_set1_epi32(
        static_cast<int>(CryptoLoadLE32(key + 24)));
    __m256i x11 = _mm256_set1_epi32(
        static_cast<int>(CryptoLoadLE32(key + 28)));
    __m256i x12 = ctrBase;
    __m256i x13 = _mm256_set1_epi32(
        static_cast<int>(CryptoLoadLE32(nonce + 0)));
    __m256i x14 = _mm256_set1_epi32(
        static_cast<int>(CryptoLoadLE32(nonce + 4)));
    __m256i x15 = _mm256_set1_epi32(
        static_cast<int>(CryptoLoadLE32(nonce + 8)));

    for (u32 round = 0; round < 10; ++round) {
        FTL_CHACHA_AVX2_QR(x0, x4, x8, x12);
        FTL_CHACHA_AVX2_QR(x1, x5, x9, x13);
        FTL_CHACHA_AVX2_QR(x2, x6, x10, x14);
        FTL_CHACHA_AVX2_QR(x3, x7, x11, x15);
        FTL_CHACHA_AVX2_QR(x0, x5, x10, x15);
        FTL_CHACHA_AVX2_QR(x1, x6, x11, x12);
        FTL_CHACHA_AVX2_QR(x2, x7, x8, x13);
        FTL_CHACHA_AVX2_QR(x3, x4, x9, x14);
    }

    x0 = _mm256_add_epi32(x0, _mm256_set1_epi32(0x61707865));
    x1 = _mm256_add_epi32(x1, _mm256_set1_epi32(0x3320646e));
    x2 = _mm256_add_epi32(x2, _mm256_set1_epi32(0x79622d32));
    x3 = _mm256_add_epi32(x3, _mm256_set1_epi32(0x6b206574));
    x4 = _mm256_add_epi32(
        x4, _mm256_set1_epi32(static_cast<int>(CryptoLoadLE32(key + 0))));
    x5 = _mm256_add_epi32(
        x5, _mm256_set1_epi32(static_cast<int>(CryptoLoadLE32(key + 4))));
    x6 = _mm256_add_epi32(
        x6, _mm256_set1_epi32(static_cast<int>(CryptoLoadLE32(key + 8))));
    x7 = _mm256_add_epi32(
        x7, _mm256_set1_epi32(static_cast<int>(CryptoLoadLE32(key + 12))));
    x8 = _mm256_add_epi32(
        x8, _mm256_set1_epi32(static_cast<int>(CryptoLoadLE32(key + 16))));
    x9 = _mm256_add_epi32(
        x9, _mm256_set1_epi32(static_cast<int>(CryptoLoadLE32(key + 20))));
    x10 = _mm256_add_epi32(
        x10, _mm256_set1_epi32(static_cast<int>(CryptoLoadLE32(key + 24))));
    x11 = _mm256_add_epi32(
        x11, _mm256_set1_epi32(static_cast<int>(CryptoLoadLE32(key + 28))));
    x12 = _mm256_add_epi32(x12, ctrBase);
    x13 = _mm256_add_epi32(
        x13, _mm256_set1_epi32(static_cast<int>(CryptoLoadLE32(nonce + 0))));
    x14 = _mm256_add_epi32(
        x14, _mm256_set1_epi32(static_cast<int>(CryptoLoadLE32(nonce + 4))));
    x15 = _mm256_add_epi32(
        x15, _mm256_set1_epi32(static_cast<int>(CryptoLoadLE32(nonce + 8))));

    __m256i c0;
    __m256i c1;
    __m256i c2;
    __m256i c3;
    __m256i c4;
    __m256i c5;
    __m256i c6;
    __m256i c7;
    FTL_CHACHA_AVX2_TRANSPOSE8(x0, x1, x2, x3, x4, x5, x6, x7,
                               c0, c1, c2, c3, c4, c5, c6, c7);
    FTL_CHACHA_AVX2_XOR_STORE(out + 0, in + 0, c0);
    FTL_CHACHA_AVX2_XOR_STORE(out + 64, in + 64, c1);
    FTL_CHACHA_AVX2_XOR_STORE(out + 128, in + 128, c2);
    FTL_CHACHA_AVX2_XOR_STORE(out + 192, in + 192, c3);
    FTL_CHACHA_AVX2_XOR_STORE(out + 256, in + 256, c4);
    FTL_CHACHA_AVX2_XOR_STORE(out + 320, in + 320, c5);
    FTL_CHACHA_AVX2_XOR_STORE(out + 384, in + 384, c6);
    FTL_CHACHA_AVX2_XOR_STORE(out + 448, in + 448, c7);

    FTL_CHACHA_AVX2_TRANSPOSE8(x8, x9, x10, x11, x12, x13, x14, x15,
                               c0, c1, c2, c3, c4, c5, c6, c7);
    FTL_CHACHA_AVX2_XOR_STORE(out + 32, in + 32, c0);
    FTL_CHACHA_AVX2_XOR_STORE(out + 96, in + 96, c1);
    FTL_CHACHA_AVX2_XOR_STORE(out + 160, in + 160, c2);
    FTL_CHACHA_AVX2_XOR_STORE(out + 224, in + 224, c3);
    FTL_CHACHA_AVX2_XOR_STORE(out + 288, in + 288, c4);
    FTL_CHACHA_AVX2_XOR_STORE(out + 352, in + 352, c5);
    FTL_CHACHA_AVX2_XOR_STORE(out + 416, in + 416, c6);
    FTL_CHACHA_AVX2_XOR_STORE(out + 480, in + 480, c7);
}

FTL_CRYPTO_TARGET_AVX2 __attribute__((noinline)) inline void
ChaCha20XorAvx2(const u8* key, u32 counter, const u8* nonce,
                const u8* in, u8* out, usize len) noexcept {
    usize offset = 0;
    u32 ctr = counter;
    while (len - offset >= 512u) {
        ChaCha20Avx2Xor512(key, ctr, nonce, in + offset, out + offset);
        offset += 512u;
        ctr = static_cast<u32>(ctr + 8u);
    }
}

#undef FTL_CHACHA_AVX2_XOR_STORE
#undef FTL_CHACHA_AVX2_TRANSPOSE8
#undef FTL_CHACHA_AVX2_QR

#define FTL_POLY1305_AVX2_HSUM(vec, out)                                     \
    do {                                                                     \
        __m128i lo_ = _mm256_castsi256_si128((vec));                         \
        __m128i hi_ = _mm256_extracti128_si256((vec), 1);                    \
        __m128i sum_ = _mm_add_epi64(lo_, hi_);                              \
        sum_ = _mm_add_epi64(sum_, _mm_shuffle_epi32(sum_, 0x4E));           \
        (out) = static_cast<u64>(_mm_cvtsi128_si64(sum_));                   \
    } while (0)

FTL_CRYPTO_TARGET_AVX2 __attribute__((noinline)) inline void
Poly1305UpdateAvx2(const u8* input, usize groups, u32 h[5],
                   const u32 scaled[5], const u32 r[5], const u32 r2[5],
                   const u32 r3[5], const u32 r4[5]) noexcept {
    const __m256i mask26v = _mm256_set1_epi64x(0x3ffffff);
    const __m256i hibitv = _mm256_set1_epi64x(1ll << 24);
    const __m256i mr0 = _mm256_set1_epi64x(static_cast<long long>(r4[0]));
    const __m256i mr1 = _mm256_set1_epi64x(static_cast<long long>(r4[1]));
    const __m256i mr2 = _mm256_set1_epi64x(static_cast<long long>(r4[2]));
    const __m256i mr3 = _mm256_set1_epi64x(static_cast<long long>(r4[3]));
    const __m256i mr4 = _mm256_set1_epi64x(static_cast<long long>(r4[4]));
    const __m256i ms1 =
        _mm256_set1_epi64x(static_cast<long long>(r4[1] * 5u));
    const __m256i ms2 =
        _mm256_set1_epi64x(static_cast<long long>(r4[2] * 5u));
    const __m256i ms3 =
        _mm256_set1_epi64x(static_cast<long long>(r4[3] * 5u));
    const __m256i ms4 =
        _mm256_set1_epi64x(static_cast<long long>(r4[4] * 5u));

    __m256i a0 = _mm256_setzero_si256();
    __m256i a1 = _mm256_setzero_si256();
    __m256i a2 = _mm256_setzero_si256();
    __m256i a3 = _mm256_setzero_si256();
    __m256i a4 = _mm256_setzero_si256();
    while (groups != 0) {
        __m256i blk01;
        __m256i blk23;
        __builtin_memcpy(&blk01, input, sizeof(blk01));
        __builtin_memcpy(&blk23, input + 32, sizeof(blk23));
        input += 64;
        --groups;
        const __m256i pa = _mm256_permute4x64_epi64(blk01, 0xD8);
        const __m256i pb = _mm256_permute4x64_epi64(blk23, 0xD8);
        const __m256i t0 = _mm256_permute2x128_si256(pa, pb, 0x20);
        const __m256i t1 = _mm256_permute2x128_si256(pa, pb, 0x31);
        const __m256i v0 = _mm256_and_si256(t0, mask26v);
        const __m256i v1 =
            _mm256_and_si256(_mm256_srli_epi64(t0, 26), mask26v);
        const __m256i v2 = _mm256_and_si256(
            _mm256_or_si256(_mm256_srli_epi64(t0, 52),
                            _mm256_slli_epi64(t1, 12)),
            mask26v);
        const __m256i v3 =
            _mm256_and_si256(_mm256_srli_epi64(t1, 14), mask26v);
        const __m256i v4 =
            _mm256_or_si256(_mm256_srli_epi64(t1, 40), hibitv);

        __m256i d0 = _mm256_mul_epu32(a0, mr0);
        d0 = _mm256_add_epi64(d0, _mm256_mul_epu32(a1, ms4));
        d0 = _mm256_add_epi64(d0, _mm256_mul_epu32(a2, ms3));
        d0 = _mm256_add_epi64(d0, _mm256_mul_epu32(a3, ms2));
        d0 = _mm256_add_epi64(d0, _mm256_mul_epu32(a4, ms1));
        __m256i d1 = _mm256_mul_epu32(a0, mr1);
        d1 = _mm256_add_epi64(d1, _mm256_mul_epu32(a1, mr0));
        d1 = _mm256_add_epi64(d1, _mm256_mul_epu32(a2, ms4));
        d1 = _mm256_add_epi64(d1, _mm256_mul_epu32(a3, ms3));
        d1 = _mm256_add_epi64(d1, _mm256_mul_epu32(a4, ms2));
        __m256i d2 = _mm256_mul_epu32(a0, mr2);
        d2 = _mm256_add_epi64(d2, _mm256_mul_epu32(a1, mr1));
        d2 = _mm256_add_epi64(d2, _mm256_mul_epu32(a2, mr0));
        d2 = _mm256_add_epi64(d2, _mm256_mul_epu32(a3, ms4));
        d2 = _mm256_add_epi64(d2, _mm256_mul_epu32(a4, ms3));
        __m256i d3 = _mm256_mul_epu32(a0, mr3);
        d3 = _mm256_add_epi64(d3, _mm256_mul_epu32(a1, mr2));
        d3 = _mm256_add_epi64(d3, _mm256_mul_epu32(a2, mr1));
        d3 = _mm256_add_epi64(d3, _mm256_mul_epu32(a3, mr0));
        d3 = _mm256_add_epi64(d3, _mm256_mul_epu32(a4, ms4));
        __m256i d4 = _mm256_mul_epu32(a0, mr4);
        d4 = _mm256_add_epi64(d4, _mm256_mul_epu32(a1, mr3));
        d4 = _mm256_add_epi64(d4, _mm256_mul_epu32(a2, mr2));
        d4 = _mm256_add_epi64(d4, _mm256_mul_epu32(a3, mr1));
        d4 = _mm256_add_epi64(d4, _mm256_mul_epu32(a4, mr0));

        __m256i c = _mm256_srli_epi64(d0, 26);
        a0 = _mm256_and_si256(d0, mask26v);
        d1 = _mm256_add_epi64(d1, c);
        c = _mm256_srli_epi64(d1, 26);
        a1 = _mm256_and_si256(d1, mask26v);
        d2 = _mm256_add_epi64(d2, c);
        c = _mm256_srli_epi64(d2, 26);
        a2 = _mm256_and_si256(d2, mask26v);
        d3 = _mm256_add_epi64(d3, c);
        c = _mm256_srli_epi64(d3, 26);
        a3 = _mm256_and_si256(d3, mask26v);
        d4 = _mm256_add_epi64(d4, c);
        c = _mm256_srli_epi64(d4, 26);
        a4 = _mm256_and_si256(d4, mask26v);
        a0 = _mm256_add_epi64(a0, _mm256_add_epi64(c, _mm256_slli_epi64(c, 2)));
        c = _mm256_srli_epi64(a0, 26);
        a0 = _mm256_and_si256(a0, mask26v);
        a1 = _mm256_add_epi64(a1, c);
        a0 = _mm256_add_epi64(a0, v0);
        a1 = _mm256_add_epi64(a1, v1);
        a2 = _mm256_add_epi64(a2, v2);
        a3 = _mm256_add_epi64(a3, v3);
        a4 = _mm256_add_epi64(a4, v4);
    }

    const __m256i fw0 = _mm256_setr_epi64x(
        static_cast<long long>(r4[0]), static_cast<long long>(r3[0]),
        static_cast<long long>(r2[0]), static_cast<long long>(r[0]));
    const __m256i fw1 = _mm256_setr_epi64x(
        static_cast<long long>(r4[1]), static_cast<long long>(r3[1]),
        static_cast<long long>(r2[1]), static_cast<long long>(r[1]));
    const __m256i fw2 = _mm256_setr_epi64x(
        static_cast<long long>(r4[2]), static_cast<long long>(r3[2]),
        static_cast<long long>(r2[2]), static_cast<long long>(r[2]));
    const __m256i fw3 = _mm256_setr_epi64x(
        static_cast<long long>(r4[3]), static_cast<long long>(r3[3]),
        static_cast<long long>(r2[3]), static_cast<long long>(r[3]));
    const __m256i fw4 = _mm256_setr_epi64x(
        static_cast<long long>(r4[4]), static_cast<long long>(r3[4]),
        static_cast<long long>(r2[4]), static_cast<long long>(r[4]));
    const __m256i fs1 = _mm256_setr_epi64x(
        static_cast<long long>(r4[1] * 5u),
        static_cast<long long>(r3[1] * 5u),
        static_cast<long long>(r2[1] * 5u),
        static_cast<long long>(r[1] * 5u));
    const __m256i fs2 = _mm256_setr_epi64x(
        static_cast<long long>(r4[2] * 5u),
        static_cast<long long>(r3[2] * 5u),
        static_cast<long long>(r2[2] * 5u),
        static_cast<long long>(r[2] * 5u));
    const __m256i fs3 = _mm256_setr_epi64x(
        static_cast<long long>(r4[3] * 5u),
        static_cast<long long>(r3[3] * 5u),
        static_cast<long long>(r2[3] * 5u),
        static_cast<long long>(r[3] * 5u));
    const __m256i fs4 = _mm256_setr_epi64x(
        static_cast<long long>(r4[4] * 5u),
        static_cast<long long>(r3[4] * 5u),
        static_cast<long long>(r2[4] * 5u),
        static_cast<long long>(r[4] * 5u));

    __m256i d0 = _mm256_mul_epu32(a0, fw0);
    d0 = _mm256_add_epi64(d0, _mm256_mul_epu32(a1, fs4));
    d0 = _mm256_add_epi64(d0, _mm256_mul_epu32(a2, fs3));
    d0 = _mm256_add_epi64(d0, _mm256_mul_epu32(a3, fs2));
    d0 = _mm256_add_epi64(d0, _mm256_mul_epu32(a4, fs1));
    __m256i d1 = _mm256_mul_epu32(a0, fw1);
    d1 = _mm256_add_epi64(d1, _mm256_mul_epu32(a1, fw0));
    d1 = _mm256_add_epi64(d1, _mm256_mul_epu32(a2, fs4));
    d1 = _mm256_add_epi64(d1, _mm256_mul_epu32(a3, fs3));
    d1 = _mm256_add_epi64(d1, _mm256_mul_epu32(a4, fs2));
    __m256i d2 = _mm256_mul_epu32(a0, fw2);
    d2 = _mm256_add_epi64(d2, _mm256_mul_epu32(a1, fw1));
    d2 = _mm256_add_epi64(d2, _mm256_mul_epu32(a2, fw0));
    d2 = _mm256_add_epi64(d2, _mm256_mul_epu32(a3, fs4));
    d2 = _mm256_add_epi64(d2, _mm256_mul_epu32(a4, fs3));
    __m256i d3 = _mm256_mul_epu32(a0, fw3);
    d3 = _mm256_add_epi64(d3, _mm256_mul_epu32(a1, fw2));
    d3 = _mm256_add_epi64(d3, _mm256_mul_epu32(a2, fw1));
    d3 = _mm256_add_epi64(d3, _mm256_mul_epu32(a3, fw0));
    d3 = _mm256_add_epi64(d3, _mm256_mul_epu32(a4, fs4));
    __m256i d4 = _mm256_mul_epu32(a0, fw4);
    d4 = _mm256_add_epi64(d4, _mm256_mul_epu32(a1, fw3));
    d4 = _mm256_add_epi64(d4, _mm256_mul_epu32(a2, fw2));
    d4 = _mm256_add_epi64(d4, _mm256_mul_epu32(a3, fw1));
    d4 = _mm256_add_epi64(d4, _mm256_mul_epu32(a4, fw0));
    u64 e0;
    u64 e1;
    u64 e2;
    u64 e3;
    u64 e4;
    FTL_POLY1305_AVX2_HSUM(d0, e0);
    FTL_POLY1305_AVX2_HSUM(d1, e1);
    FTL_POLY1305_AVX2_HSUM(d2, e2);
    FTL_POLY1305_AVX2_HSUM(d3, e3);
    FTL_POLY1305_AVX2_HSUM(d4, e4);
    const u64 mask26 = 0x3ffffffu;
    u64 c = e0 >> 26;
    u64 h0 = e0 & mask26;
    e1 += c;
    c = e1 >> 26;
    u64 h1 = e1 & mask26;
    e2 += c;
    c = e2 >> 26;
    u64 h2 = e2 & mask26;
    e3 += c;
    c = e3 >> 26;
    u64 h3 = e3 & mask26;
    e4 += c;
    c = e4 >> 26;
    u64 h4 = e4 & mask26;
    h0 += c * 5u;
    c = h0 >> 26;
    h0 &= mask26;
    h1 += c;
    u64 v0 = h0 + scaled[0];
    u64 v1 = h1 + scaled[1];
    u64 v2 = h2 + scaled[2];
    u64 v3 = h3 + scaled[3];
    u64 v4 = h4 + scaled[4];
    for (int pass = 0; pass < 2; ++pass) {
        c = v0 >> 26;
        v0 &= mask26;
        v1 += c;
        c = v1 >> 26;
        v1 &= mask26;
        v2 += c;
        c = v2 >> 26;
        v2 &= mask26;
        v3 += c;
        c = v3 >> 26;
        v3 &= mask26;
        v4 += c;
        c = v4 >> 26;
        v4 &= mask26;
        v0 += c * 5u;
    }
    c = v0 >> 26;
    v0 &= mask26;
    v1 += c;
    h[0] = static_cast<u32>(v0);
    h[1] = static_cast<u32>(v1);
    h[2] = static_cast<u32>(v2);
    h[3] = static_cast<u32>(v3);
    h[4] = static_cast<u32>(v4);
}

#undef FTL_POLY1305_AVX2_HSUM

#endif

} // namespace detail

inline bool ChaCha20Block(const u8* key, u32 counter, const u8* nonce,
                          u8* out) noexcept {
    if (key == nullptr || nonce == nullptr || out == nullptr) {
        return false;
    }
    u32 state[16];
    state[0] = 0x61707865u;
    state[1] = 0x3320646eu;
    state[2] = 0x79622d32u;
    state[3] = 0x6b206574u;
    for (usize i = 0; i < 8; ++i) {
        state[4 + i] = detail::CryptoLoadLE32(key + i * 4);
    }
    state[12] = counter;
    for (usize i = 0; i < 3; ++i) {
        state[13 + i] = detail::CryptoLoadLE32(nonce + i * 4);
    }
    u32 x[16];
    for (usize i = 0; i < 16; ++i) {
        x[i] = state[i];
    }
    for (usize round = 0; round < 10; ++round) {
        detail::ChaChaQuarterRound(x[0], x[4], x[8], x[12]);
        detail::ChaChaQuarterRound(x[1], x[5], x[9], x[13]);
        detail::ChaChaQuarterRound(x[2], x[6], x[10], x[14]);
        detail::ChaChaQuarterRound(x[3], x[7], x[11], x[15]);
        detail::ChaChaQuarterRound(x[0], x[5], x[10], x[15]);
        detail::ChaChaQuarterRound(x[1], x[6], x[11], x[12]);
        detail::ChaChaQuarterRound(x[2], x[7], x[8], x[13]);
        detail::ChaChaQuarterRound(x[3], x[4], x[9], x[14]);
    }
    for (usize i = 0; i < 16; ++i) {
        detail::CryptoStoreLE32(out + i * 4,
                                static_cast<u32>(x[i] + state[i]));
    }
    detail::CryptoSecureZero(state, sizeof(state));
    detail::CryptoSecureZero(x, sizeof(x));
    return true;
}

inline bool ChaCha20Xor(const u8* key, u32 counter, const u8* nonce,
                        const u8* in, u8* out, usize len) noexcept {
    if (key == nullptr || nonce == nullptr) {
        return false;
    }
    if (len == 0) {
        return true;
    }
    if (in == nullptr || out == nullptr) {
        return false;
    }
    u64 blocks = static_cast<u64>(len / 64);
    if (len % 64 != 0) {
        ++blocks;
    }
    u64 capacity = static_cast<u64>(0xFFFFFFFFu) -
                   static_cast<u64>(counter) + 1u;
    if (blocks > capacity) {
        return false;
    }
    u8 block[64];
    usize offset = 0;
    u32 ctr = counter;
#if FTL_CRYPTO_X86_AVX2
    if (detail::CryptoHasAvx2() && len >= 512u) {
        usize bulk = (len / 512u) * 512u;
        detail::ChaCha20XorAvx2(key, ctr, nonce, in, out, bulk);
        offset = bulk;
        ctr = static_cast<u32>(static_cast<u64>(ctr) + bulk / 64u);
    }
#endif
    while (offset < len) {
        if (!ChaCha20Block(key, ctr, nonce, block)) {
            detail::CryptoSecureZero(block, sizeof(block));
            return false;
        }
        usize remaining = len - offset;
        usize take = remaining < 64 ? remaining : 64;
        for (usize i = 0; i < take; ++i) {
            out[offset + i] = static_cast<u8>(in[offset + i] ^ block[i]);
        }
        offset += take;
        ++ctr;
    }
    detail::CryptoSecureZero(block, sizeof(block));
    return true;
}

class ChaCha20 {
public:
    static constexpr usize kKeySize = 32;
    static constexpr usize kNonceSize = 12;
    static constexpr usize kBlockSize = 64;

    ChaCha20() noexcept
        : key_{}, nonce_{}, stream_{}, counter_(0), used_(kBlockSize),
          exhausted_(false), initialized_(false) {}

    ~ChaCha20() noexcept { Zeroize(); }

    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }

    bool Init(const u8* key, const u8* nonce, u32 counter = 0) noexcept {
        Zeroize();
        initialized_ = false;
        if (key == nullptr || nonce == nullptr) {
            return false;
        }
        detail::CryptoCopy(key_, key, kKeySize);
        detail::CryptoCopy(nonce_, nonce, kNonceSize);
        counter_ = counter;
        used_ = kBlockSize;
        exhausted_ = false;
        detail::CryptoZero(stream_, sizeof(stream_));
        initialized_ = true;
        return true;
    }

    bool SetCounter(u32 counter) noexcept {
        if (!initialized_) {
            return false;
        }
        counter_ = counter;
        used_ = kBlockSize;
        exhausted_ = false;
        detail::CryptoSecureZero(stream_, sizeof(stream_));
        return true;
    }

    bool Seek(u64 blockIndex) noexcept {
        if (!initialized_ || blockIndex > 0xFFFFFFFFull) {
            return false;
        }
        return SetCounter(static_cast<u32>(blockIndex));
    }

    u32 Counter() const noexcept { return counter_; }

    // Generates one block at the current position and advances the counter.
    bool Block(u8* out) noexcept {
        if (!initialized_ || out == nullptr || exhausted_) {
            return false;
        }
        if (!ChaCha20Block(key_, counter_, nonce_, out)) {
            return false;
        }
        if (counter_ == 0xFFFFFFFFu) {
            exhausted_ = true;
        } else {
            ++counter_;
        }
        return true;
    }

    // XORs an arbitrary-length chunk; leftover keystream is kept for next call.
    bool Xor(const u8* in, u8* out, usize len) noexcept {
        if (!initialized_) {
            return false;
        }
        if (len == 0) {
            return true;
        }
        if (in == nullptr || out == nullptr) {
            return false;
        }
        u64 prefetched = used_ < kBlockSize ? kBlockSize - used_ : 0;
        if (static_cast<u64>(len) > prefetched) {
            u64 bytesAfter = static_cast<u64>(len) - prefetched;
            u64 blocksNeeded = bytesAfter / kBlockSize +
                               ((bytesAfter % kBlockSize) != 0 ? 1u : 0u);
            u64 available = exhausted_
                                ? 0u
                                : static_cast<u64>(0xFFFFFFFFu) -
                                      static_cast<u64>(counter_) + 1u;
            if (blocksNeeded > available) {
                return false;
            }
        }
        usize offset = 0;
        if (used_ < kBlockSize) {
            usize available = kBlockSize - used_;
            usize take = len < available ? len : available;
            for (usize i = 0; i < take; ++i) {
                out[i] = static_cast<u8>(in[i] ^ stream_[used_ + i]);
            }
            used_ += take;
            offset += take;
        }
        usize remaining = len - offset;
#if FTL_CRYPTO_X86_AVX2
        if (remaining >= 512u && detail::CryptoHasAvx2()) {
            usize bulk = (remaining / 512u) * 512u;
            detail::ChaCha20XorAvx2(key_, counter_, nonce_, in + offset,
                                    out + offset, bulk);
            u64 next = static_cast<u64>(counter_) +
                       static_cast<u64>(bulk / kBlockSize);
            if (next > 0xFFFFFFFFull) {
                counter_ = 0xFFFFFFFFu;
                exhausted_ = true;
            } else {
                counter_ = static_cast<u32>(next);
            }
            offset += bulk;
            remaining -= bulk;
            used_ = kBlockSize;
        }
#endif
        while (remaining >= kBlockSize) {
            if (!ChaCha20Block(key_, counter_, nonce_, stream_)) {
                detail::CryptoSecureZero(stream_, sizeof(stream_));
                return false;
            }
            if (counter_ == 0xFFFFFFFFu) {
                exhausted_ = true;
            } else {
                ++counter_;
            }
            for (usize i = 0; i < kBlockSize; ++i) {
                out[offset + i] =
                    static_cast<u8>(in[offset + i] ^ stream_[i]);
            }
            used_ = kBlockSize;
            offset += kBlockSize;
            remaining -= kBlockSize;
        }
        if (remaining != 0) {
            if (!ChaCha20Block(key_, counter_, nonce_, stream_)) {
                detail::CryptoSecureZero(stream_, sizeof(stream_));
                return false;
            }
            if (counter_ == 0xFFFFFFFFu) {
                exhausted_ = true;
            } else {
                ++counter_;
            }
            for (usize i = 0; i < remaining; ++i) {
                out[offset + i] =
                    static_cast<u8>(in[offset + i] ^ stream_[i]);
            }
            used_ = remaining;
        }
        return true;
    }

private:
    u8 key_[kKeySize];
    u8 nonce_[kNonceSize];
    u8 stream_[kBlockSize];
    u32 counter_;
    usize used_;
    bool exhausted_;
    bool initialized_;
};

class Poly1305 {
public:
    static constexpr usize kKeySize = 32;
    static constexpr usize kTagSize = 16;
    static constexpr usize kBlockSize = 16;

    Poly1305() noexcept
        : r_{}, rp2_{}, rp3_{}, rp4_{}, h_{}, pad_{}, buffer_{},
          leftover_(0), initialized_(false), finalized_(false), hasData_(false) {}

    ~Poly1305() noexcept { Zeroize(); }

    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }

    bool Init(const void* key, usize keyLen = kKeySize) noexcept {
        Zeroize();
        initialized_ = false;
        finalized_ = false;
        if (key == nullptr || keyLen != kKeySize) {
            return false;
        }
        const u8* k = static_cast<const u8*>(key);
        const u32 t0 = detail::CryptoLoadLE32(k);
        const u32 t1 = detail::CryptoLoadLE32(k + 4);
        const u32 t2 = detail::CryptoLoadLE32(k + 8);
        const u32 t3 = detail::CryptoLoadLE32(k + 12);
        r_[0] = t0 & 0x3ffffffu;
        r_[1] = static_cast<u32>(((t0 >> 26) | (t1 << 6)) & 0x3ffff03u);
        r_[2] = static_cast<u32>(((t1 >> 20) | (t2 << 12)) & 0x3ffc0ffu);
        r_[3] = static_cast<u32>(((t2 >> 14) | (t3 << 18)) & 0x3f03fffu);
        r_[4] = static_cast<u32>((t3 >> 8) & 0x00fffffu);
        detail::Poly1305Mul26(rp2_, r_, r_);
        detail::Poly1305Mul26(rp3_, rp2_, r_);
        detail::Poly1305Mul26(rp4_, rp3_, r_);
        pad_[0] = detail::CryptoLoadLE32(k + 16);
        pad_[1] = detail::CryptoLoadLE32(k + 20);
        pad_[2] = detail::CryptoLoadLE32(k + 24);
        pad_[3] = detail::CryptoLoadLE32(k + 28);
        initialized_ = true;
        Reset();
        return true;
    }

    void Reset() noexcept {
        if (!initialized_) {
            return;
        }
        detail::CryptoSecureZero(h_, sizeof(h_));
        detail::CryptoSecureZero(buffer_, sizeof(buffer_));
        leftover_ = 0;
        finalized_ = false;
        hasData_ = false;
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
        if (leftover_ != 0) {
            usize need = kBlockSize - leftover_;
            usize take = size < need ? size : need;
            detail::CryptoCopy(buffer_ + leftover_, input, take);
            leftover_ += take;
            input += take;
            size -= take;
            if (leftover_ == kBlockSize) {
                detail::Poly1305Block(h_, r_, buffer_, 1u << 24);
                hasData_ = true;
                leftover_ = 0;
            }
        }
#if FTL_CRYPTO_X86_AVX2
        // Four SIMD lanes accumulate independent block streams; each step
        // multiplies by r^4 and the previous state is pre-scaled by r^(4*groups).
        if (size >= 256u && detail::CryptoHasAvx2()) {
            const usize groups = size / (kBlockSize * 4u);
            u32 scaled[5] = {0, 0, 0, 0, 0};
            if (hasData_) {
                u32 base[5];
                u32 acc[5];
                for (usize i = 0; i < 5; ++i) {
                    base[i] = rp4_[i];
                }
                acc[0] = 1;
                acc[1] = 0;
                acc[2] = 0;
                acc[3] = 0;
                acc[4] = 0;
                usize exp = groups;
                while (exp != 0) {
                    if ((exp & 1u) != 0) {
                        detail::Poly1305Mul26(acc, acc, base);
                    }
                    exp >>= 1u;
                    if (exp != 0) {
                        detail::Poly1305Mul26(base, base, base);
                    }
                }
                detail::Poly1305Mul26(scaled, h_, acc);
                detail::CryptoSecureZero(base, sizeof(base));
                detail::CryptoSecureZero(acc, sizeof(acc));
            }
            detail::Poly1305UpdateAvx2(input, groups, h_, scaled, r_, rp2_,
                                       rp3_, rp4_);
            detail::CryptoSecureZero(scaled, sizeof(scaled));
            hasData_ = true;
            const usize consumed = groups * (kBlockSize * 4u);
            input += consumed;
            size -= consumed;
        }
#endif
        if (size >= kBlockSize) {
            const u32 mask26 = 0x3ffffffu;
            u32 h0 = h_[0];
            u32 h1 = h_[1];
            u32 h2 = h_[2];
            u32 h3 = h_[3];
            u32 h4 = h_[4];
            const u32 r0 = r_[0];
            const u32 r1 = r_[1];
            const u32 r2 = r_[2];
            const u32 r3 = r_[3];
            const u32 r4 = r_[4];
            const u32 s1 = static_cast<u32>(r1 * 5u);
            const u32 s2 = static_cast<u32>(r2 * 5u);
            const u32 s3 = static_cast<u32>(r3 * 5u);
            const u32 s4 = static_cast<u32>(r4 * 5u);
            while (size >= kBlockSize) {
                const u32 m0 =
                    static_cast<u32>(detail::CryptoLoadLE32(input) & mask26);
                const u32 m1 = static_cast<u32>(
                    (detail::CryptoLoadLE32(input + 3) >> 2) & mask26);
                const u32 m2 = static_cast<u32>(
                    (detail::CryptoLoadLE32(input + 6) >> 4) & mask26);
                const u32 m3 = static_cast<u32>(
                    (detail::CryptoLoadLE32(input + 9) >> 6) & mask26);
                const u32 m4 = static_cast<u32>(
                    (detail::CryptoLoadLE32(input + 12) >> 8) |
                    (1u << 24));
                detail::Poly1305MulAdd(h0, h1, h2, h3, h4, m0, m1, m2, m3,
                                       m4, r0, r1, r2, r3, r4, s1, s2, s3, s4);
                input += kBlockSize;
                size -= kBlockSize;
            }
            h_[0] = h0;
            h_[1] = h1;
            h_[2] = h2;
            h_[3] = h3;
            h_[4] = h4;
            hasData_ = true;
        }
        if (size != 0) {
            detail::CryptoCopy(buffer_, input, size);
            leftover_ = size;
        }
        return true;
    }

    bool Final(u8* tag) noexcept {
        if (!initialized_ || finalized_ || tag == nullptr) {
            return false;
        }
        if (leftover_ != 0) {
            buffer_[leftover_] = 1u;
            detail::CryptoZero(buffer_ + leftover_ + 1,
                               kBlockSize - leftover_ - 1);
            detail::Poly1305Block(h_, r_, buffer_, 0);
            leftover_ = 0;
        }
        const u64 mask26 = 0x3ffffffu;
        u64 h0 = h_[0];
        u64 h1 = h_[1];
        u64 h2 = h_[2];
        u64 h3 = h_[3];
        u64 h4 = h_[4];
        u64 c = h0 >> 26;
        h0 &= mask26;
        h1 += c;
        c = h1 >> 26;
        h1 &= mask26;
        h2 += c;
        c = h2 >> 26;
        h2 &= mask26;
        h3 += c;
        c = h3 >> 26;
        h3 &= mask26;
        h4 += c;
        c = h4 >> 26;
        h4 &= mask26;
        h0 += c * 5u;
        c = h0 >> 26;
        h0 &= mask26;
        h1 += c;

        u64 g0 = h0 + 5u;
        c = g0 >> 26;
        g0 &= mask26;
        u64 g1 = h1 + c;
        c = g1 >> 26;
        g1 &= mask26;
        u64 g2 = h2 + c;
        c = g2 >> 26;
        g2 &= mask26;
        u64 g3 = h3 + c;
        c = g3 >> 26;
        g3 &= mask26;
        u64 g4 = h4 + c - (1ull << 26);
        const u64 selectMask = (g4 >> 63) - 1u;
        const u64 keepMask = ~selectMask;
        h0 = (h0 & keepMask) | (g0 & selectMask);
        h1 = (h1 & keepMask) | (g1 & selectMask);
        h2 = (h2 & keepMask) | (g2 & selectMask);
        h3 = (h3 & keepMask) | (g3 & selectMask);
        h4 = (h4 & keepMask) | (g4 & selectMask);

        const u64 word0 = (h0 | (h1 << 26)) & 0xFFFFFFFFull;
        const u64 word1 = ((h1 >> 6) | (h2 << 20)) & 0xFFFFFFFFull;
        const u64 word2 = ((h2 >> 12) | (h3 << 14)) & 0xFFFFFFFFull;
        const u64 word3 = ((h3 >> 18) | (h4 << 8)) & 0xFFFFFFFFull;

        u64 carry = word0 + static_cast<u64>(pad_[0]);
        const u32 out0 = static_cast<u32>(carry);
        carry = word1 + static_cast<u64>(pad_[1]) + (carry >> 32);
        const u32 out1 = static_cast<u32>(carry);
        carry = word2 + static_cast<u64>(pad_[2]) + (carry >> 32);
        const u32 out2 = static_cast<u32>(carry);
        carry = word3 + static_cast<u64>(pad_[3]) + (carry >> 32);
        const u32 out3 = static_cast<u32>(carry);
        detail::CryptoStoreLE32(tag, out0);
        detail::CryptoStoreLE32(tag + 4, out1);
        detail::CryptoStoreLE32(tag + 8, out2);
        detail::CryptoStoreLE32(tag + 12, out3);
        detail::CryptoSecureZero(h_, sizeof(h_));
        detail::CryptoSecureZero(buffer_, sizeof(buffer_));
        finalized_ = true;
        return true;
    }

    static bool Compute(const void* key, usize keyLen, const void* msg,
                        usize msgLen, u8* tag) noexcept {
        Poly1305 poly;
        if (!poly.Init(key, keyLen)) {
            return false;
        }
        if (!poly.Update(msg, msgLen)) {
            return false;
        }
        return poly.Final(tag);
    }

private:
    u32 r_[5];
    u32 rp2_[5];
    u32 rp3_[5];
    u32 rp4_[5];
    u32 h_[5];
    u32 pad_[4];
    u8 buffer_[kBlockSize];
    usize leftover_;
    bool initialized_;
    bool finalized_;
    bool hasData_;
};

inline bool Poly1305Mac(const void* key, usize keyLen, const void* msg,
                        usize msgLen, u8* tag) noexcept {
    return Poly1305::Compute(key, keyLen, msg, msgLen, tag);
}

namespace detail {

inline bool ChaCha20Poly1305Tag(const u8* key, const u8* nonce,
                                const u8* aad, usize aadLen,
                                const u8* ciphertext, usize ctLen,
                                u8* tag) noexcept {
    u8 block[64];
    if (!ChaCha20Block(key, 0, nonce, block)) {
        CryptoSecureZero(block, sizeof(block));
        return false;
    }
    Poly1305 poly;
    if (!poly.Init(block, 32)) {
        CryptoSecureZero(block, sizeof(block));
        return false;
    }
    CryptoSecureZero(block, sizeof(block));
    static constexpr u8 kZeros[16] = {0};
    bool ok = poly.Update(aad, aadLen);
    usize pad = (16u - (aadLen % 16u)) % 16u;
    if (ok && pad != 0) {
        ok = poly.Update(kZeros, pad);
    }
    if (ok) {
        ok = poly.Update(ciphertext, ctLen);
    }
    pad = (16u - (ctLen % 16u)) % 16u;
    if (ok && pad != 0) {
        ok = poly.Update(kZeros, pad);
    }
    // RFC 8439 encodes AAD/ciphertext lengths in bytes, not bits.
    u8 lengths[16];
    CryptoStoreLE64(lengths, static_cast<u64>(aadLen));
    CryptoStoreLE64(lengths + 8, static_cast<u64>(ctLen));
    if (ok) {
        ok = poly.Update(lengths, sizeof(lengths));
    }
    if (ok) {
        ok = poly.Final(tag);
    }
    return ok;
}

} // namespace detail

// RFC 8439 AEAD with a 96-bit nonce and 128-bit tag. Seal/Open support exact
// in-place buffers (in == out) or disjoint buffers, but not partial overlap.
class ChaCha20Poly1305 {
public:
    static constexpr usize kKeySize = 32;
    static constexpr usize kNonceSize = 12;
    static constexpr usize kTagSize = 16;

    ChaCha20Poly1305() noexcept : key_{}, initialized_(false) {}
    ~ChaCha20Poly1305() noexcept { Zeroize(); }

    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }

    bool Init(const void* key, usize keyLen = kKeySize) noexcept {
        Zeroize();
        initialized_ = false;
        if (key == nullptr || keyLen != kKeySize) {
            return false;
        }
        detail::CryptoCopy(key_, static_cast<const u8*>(key), kKeySize);
        initialized_ = true;
        return true;
    }

    bool IsInitialized() const noexcept { return initialized_; }

    bool Seal(const u8* nonce, const u8* aad, usize aadLen,
              const u8* plaintext, usize plaintextLen, u8* ciphertext,
              u8* tag) const noexcept {
        if (!initialized_) {
            return false;
        }
        if (nonce == nullptr || tag == nullptr) {
            return false;
        }
        if (aadLen != 0 && aad == nullptr) {
            return false;
        }
        if (plaintextLen != 0 &&
            (plaintext == nullptr || ciphertext == nullptr)) {
            return false;
        }
        if (ciphertext == nullptr && plaintextLen == 0) {
            // Empty plaintext: ChaCha20Xor does not touch the pointers.
        }
        if (plaintextLen != 0 &&
            !ChaCha20Xor(key_, 1u, nonce, plaintext, ciphertext,
                         plaintextLen)) {
            return false;
        }
        return detail::ChaCha20Poly1305Tag(key_, nonce, aad, aadLen,
                                           ciphertext, plaintextLen, tag);
    }

    bool Open(const u8* nonce, const u8* aad, usize aadLen,
              const u8* ciphertext, usize ciphertextLen, const u8* tag,
              u8* plaintext) const noexcept {
        if (!initialized_) {
            return false;
        }
        if (nonce == nullptr || tag == nullptr) {
            return false;
        }
        if (aadLen != 0 && aad == nullptr) {
            return false;
        }
        if (ciphertextLen != 0 &&
            (ciphertext == nullptr || plaintext == nullptr)) {
            return false;
        }
        u8 expected[kTagSize];
        if (!detail::ChaCha20Poly1305Tag(key_, nonce, aad, aadLen, ciphertext,
                                         ciphertextLen, expected)) {
            return false;
        }
        bool valid = ConstantTimeEqual(expected, tag, kTagSize);
        detail::CryptoSecureZero(expected, sizeof(expected));
        if (!valid) {
            return false;
        }
        if (ciphertextLen != 0 &&
            !ChaCha20Xor(key_, 1u, nonce, ciphertext, plaintext,
                         ciphertextLen)) {
            return false;
        }
        return true;
    }

    static bool SealWithKey(const void* key, usize keyLen, const u8* nonce,
                            const u8* aad, usize aadLen, const u8* plaintext,
                            usize plaintextLen, u8* ciphertext,
                            u8* tag) noexcept {
        ChaCha20Poly1305 aead;
        if (!aead.Init(key, keyLen)) {
            return false;
        }
        bool ok = aead.Seal(nonce, aad, aadLen, plaintext, plaintextLen,
                            ciphertext, tag);
        aead.Zeroize();
        return ok;
    }

    static bool OpenWithKey(const void* key, usize keyLen, const u8* nonce,
                            const u8* aad, usize aadLen,
                            const u8* ciphertext, usize ciphertextLen,
                            const u8* tag, u8* plaintext) noexcept {
        ChaCha20Poly1305 aead;
        if (!aead.Init(key, keyLen)) {
            return false;
        }
        bool ok = aead.Open(nonce, aad, aadLen, ciphertext, ciphertextLen, tag,
                            plaintext);
        aead.Zeroize();
        return ok;
    }

private:
    u8 key_[kKeySize];
    bool initialized_;
};

inline bool ChaCha20Poly1305Seal(const void* key, usize keyLen,
                                 const u8* nonce, const u8* aad, usize aadLen,
                                 const u8* plaintext, usize plaintextLen,
                                 u8* ciphertext, u8* tag) noexcept {
    return ChaCha20Poly1305::SealWithKey(key, keyLen, nonce, aad, aadLen,
                                         plaintext, plaintextLen, ciphertext,
                                         tag);
}

inline bool ChaCha20Poly1305Open(const void* key, usize keyLen,
                                 const u8* nonce, const u8* aad, usize aadLen,
                                 const u8* ciphertext, usize ciphertextLen,
                                 const u8* tag, u8* plaintext) noexcept {
    return ChaCha20Poly1305::OpenWithKey(key, keyLen, nonce, aad, aadLen,
                                         ciphertext, ciphertextLen, tag,
                                         plaintext);
}

} // namespace ftl::sf
