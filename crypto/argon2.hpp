#pragma once

// Argon2d, Argon2i and Argon2id (RFC 9106, version 0x13).
// Argon2d, Argon2i и Argon2id по RFC 9106 (версия 0x13).
// Explicit workspace API: the caller supplies a raw byte buffer of at least
// Argon2RequiredMemoryBytes(); no heap allocation is performed. Required size
// includes up to alignof(u64)-1 bytes of internal start-alignment padding.
// Matrix words are accessed bytewise as little-endian
// (CryptoLoadLE64/CryptoStoreLE64), so the caller never needs to construct or
// alias u64 objects in the buffer. The used workspace region is securely
// cleared before returning. Password, salt, secret and associated data are not
// modified or wiped.

#include "blake2.hpp"
#include "crypto_simd.hpp"

namespace ftl::sf {

enum class Argon2Type : u32 {
    D = 0,
    I = 1,
    ID = 2
};

struct Argon2Params {
    Argon2Type type = Argon2Type::ID;
    const u8* password = nullptr;
    usize passwordLen = 0;
    const u8* salt = nullptr;
    usize saltLen = 0;
    const u8* secret = nullptr;
    usize secretLen = 0;
    const u8* associatedData = nullptr;
    usize associatedDataLen = 0;
    u32 timeCost = 1;
    u32 memoryKiB = 0;
    u32 lanes = 1;
    u32 tagLength = 32;
};

struct Argon2Workspace {
    void* data;
    usize size;
};

namespace detail {

inline constexpr u32 kArgon2Version = 0x13;
inline constexpr u32 kArgon2BlockBytes = 1024;
inline constexpr usize kArgon2BlockWords = 128;
inline constexpr u32 kArgon2SyncPoints = 4;
inline constexpr u32 kArgon2AddressesInBlock = 128;
inline constexpr u32 kArgon2MaxLanes = 0xFFFFFFu;

inline bool Argon2UpdateLe32(Blake2b& hash, u32 value) noexcept {
    u8 bytes[4];
    CryptoStoreLE32(bytes, value);
    return hash.Update(bytes, sizeof(bytes));
}

inline bool Argon2Blake2b64(const u8* input, usize inputLen,
                            u8 out[64]) noexcept {
    Blake2b hash;
    if (!hash.Init(64, nullptr, 0)) {
        return false;
    }
    if (!hash.Update(input, inputLen)) {
        return false;
    }
    return hash.Final(out);
}

inline void Argon2HPrimeEmit(u8* out, const u8* compare, bool comparing,
                             u8& compareDiff, usize offset, const u8* data,
                             usize length) noexcept {
    if (comparing) {
        compareDiff = CryptoConstantTimeDiffAccumulate(
            compareDiff, compare + offset, data, length);
    } else {
        CryptoCopy(out + offset, data, length);
    }
}

// H'^outLen(input) per RFC 9106 section 3.3.
// When compare != nullptr the output is compared in constant time instead
// of being written to out; result is stored in *equal (initialized true).
inline bool Argon2HPrimeInternal(const u8* input, usize inputLen,
                                 u32 outLen, u8* out, const u8* compare,
                                 bool* equalResult) noexcept {
    if (outLen == 0 || inputLen > 0xFFFFFFFFu ||
        (inputLen != 0 && input == nullptr)) {
        return false;
    }
    bool comparing = compare != nullptr;
    bool equal = true;
    if (!comparing && out == nullptr) {
        return false;
    }
    u32 lengthBytes = outLen;
    u8 lengthLe[4];
    CryptoStoreLE32(lengthLe, lengthBytes);
    if (outLen <= 64) {
        Blake2b hash;
        if (!hash.Init(outLen, nullptr, 0)) {
            return false;
        }
        if (!hash.Update(lengthLe, sizeof(lengthLe)) ||
            !hash.Update(input, inputLen)) {
            return false;
        }
        u8 digest[64];
        if (!hash.Final(digest)) {
            return false;
        }
        if (comparing) {
            equal = ConstantTimeEqual(digest, compare, outLen);
        } else {
            CryptoCopy(out, digest, outLen);
        }
        CryptoSecureZero(digest, sizeof(digest));
        if (equalResult != nullptr) {
            *equalResult = equal;
        }
        return true;
    }
    Blake2b hash;
    if (!hash.Init(64, nullptr, 0)) {
        return false;
    }
    if (!hash.Update(lengthLe, sizeof(lengthLe)) ||
        !hash.Update(input, inputLen)) {
        return false;
    }
    u8 v[64];
    if (!hash.Final(v)) {
        return false;
    }
    u32 remaining = outLen;
    usize offset = 0;
    u8 compareDiff = 0;
    while (remaining > 64) {
        Argon2HPrimeEmit(out, compare, comparing, compareDiff, offset, v, 32);
        offset += 32;
        remaining -= 32;
        if (remaining > 64) {
            u8 next[64];
            if (!Argon2Blake2b64(v, sizeof(v), next)) {
                CryptoSecureZero(v, sizeof(v));
                CryptoSecureZero(next, sizeof(next));
                return false;
            }
            CryptoCopy(v, next, sizeof(v));
            CryptoSecureZero(next, sizeof(next));
        }
    }
    u8 last[64];
    Blake2b finalHash;
    if (!finalHash.Init(remaining, nullptr, 0)) {
        CryptoSecureZero(v, sizeof(v));
        CryptoSecureZero(last, sizeof(last));
        return false;
    }
    if (!finalHash.Update(v, sizeof(v)) || !finalHash.Final(last)) {
        CryptoSecureZero(v, sizeof(v));
        CryptoSecureZero(last, sizeof(last));
        return false;
    }
    Argon2HPrimeEmit(out, compare, comparing, compareDiff, offset, last,
                     remaining);
    CryptoSecureZero(v, sizeof(v));
    CryptoSecureZero(last, sizeof(last));
    if (comparing) {
        equal = CryptoConstantTimeDiffIsZero(compareDiff);
    }
    if (equalResult != nullptr) {
        *equalResult = equal;
    }
    return true;
}

inline bool Argon2HPrime(const u8* input, usize inputLen, u8* out,
                         u32 outLen) noexcept {
    return Argon2HPrimeInternal(input, inputLen, outLen, out, nullptr,
                                nullptr);
}

inline bool Argon2HPrimeEquals(const u8* input, usize inputLen, u32 outLen,
                               const u8* expected, bool* equal) noexcept {
    return Argon2HPrimeInternal(input, inputLen, outLen, nullptr, expected,
                                equal);
}

inline u64 Argon2Blamka(u64 x, u64 y) noexcept {
    u64 low = static_cast<u64>((x & 0xFFFFFFFFull) * (y & 0xFFFFFFFFull));
    return static_cast<u64>(x + y + 2u * low);
}

inline void Argon2Gb(u64& a, u64& b, u64& c, u64& d) noexcept {
    a = Argon2Blamka(a, b);
    d = CryptoRotr64(static_cast<u64>(d ^ a), 32);
    c = Argon2Blamka(c, d);
    b = CryptoRotr64(static_cast<u64>(b ^ c), 24);
    a = Argon2Blamka(a, b);
    d = CryptoRotr64(static_cast<u64>(d ^ a), 16);
    c = Argon2Blamka(c, d);
    b = CryptoRotr64(static_cast<u64>(b ^ c), 63);
}

inline void Argon2P(u64 v[16]) noexcept {
    Argon2Gb(v[0], v[4], v[8], v[12]);
    Argon2Gb(v[1], v[5], v[9], v[13]);
    Argon2Gb(v[2], v[6], v[10], v[14]);
    Argon2Gb(v[3], v[7], v[11], v[15]);
    Argon2Gb(v[0], v[5], v[10], v[15]);
    Argon2Gb(v[1], v[6], v[11], v[12]);
    Argon2Gb(v[2], v[7], v[8], v[13]);
    Argon2Gb(v[3], v[4], v[9], v[14]);
}

inline void Argon2FillBlockScalar(const u8* prev, const u8* ref, u8* next,
                                  bool withXor) noexcept {
    u64 r[128];
    u64 tmp[128];
    for (usize i = 0; i < kArgon2BlockWords; ++i) {
        const usize wordOffset = i * 8u;
        const u64 prevWord = CryptoLoadLE64(prev + wordOffset);
        const u64 refWord = CryptoLoadLE64(ref + wordOffset);
        r[i] = static_cast<u64>(prevWord ^ refWord);
        tmp[i] = withXor
                     ? static_cast<u64>(r[i] ^ CryptoLoadLE64(next + wordOffset))
                     : r[i];
    }
    for (usize i = 0; i < 8; ++i) {
        Argon2P(&r[16 * i]);
    }
    for (usize i = 0; i < 8; ++i) {
        u64 column[16];
        for (usize j = 0; j < 8; ++j) {
            column[2 * j] = r[2 * i + 16 * j];
            column[2 * j + 1] = r[2 * i + 16 * j + 1];
        }
        Argon2P(column);
        for (usize j = 0; j < 8; ++j) {
            r[2 * i + 16 * j] = column[2 * j];
            r[2 * i + 16 * j + 1] = column[2 * j + 1];
        }
        CryptoSecureZero(column, sizeof(column));
    }
    for (usize i = 0; i < kArgon2BlockWords; ++i) {
        CryptoStoreLE64(next + i * 8u, static_cast<u64>(tmp[i] ^ r[i]));
    }
    CryptoSecureZero(r, sizeof(r));
    CryptoSecureZero(tmp, sizeof(tmp));
}

#if FTL_CRYPTO_X86_AVX2

FTL_CRYPTO_TARGET_AVX2 inline __m256i Argon2Blamka256(__m256i x,
                                                      __m256i y) noexcept {
    const __m256i low = _mm256_mul_epu32(x, y);
    return _mm256_add_epi64(_mm256_add_epi64(x, y),
                            _mm256_slli_epi64(low, 1));
}

#define FTL_ARGON2_AVX2_ROR32(x)                                             \
    _mm256_shuffle_epi32((x), _MM_SHUFFLE(2, 3, 0, 1))
#define FTL_ARGON2_AVX2_ROR24(x) _mm256_shuffle_epi8((x), rot24)
#define FTL_ARGON2_AVX2_ROR16(x) _mm256_shuffle_epi8((x), rot16)
#define FTL_ARGON2_AVX2_ROR63(x)                                             \
    _mm256_or_si256(_mm256_srli_epi64((x), 63), _mm256_slli_epi64((x), 1))

// Four independent Gb columns in four 64-bit lanes.
FTL_CRYPTO_TARGET_AVX2 inline void Argon2Gb256(
    __m256i& a, __m256i& b, __m256i& c, __m256i& d,
    __m256i rot24, __m256i rot16) noexcept {
    a = Argon2Blamka256(a, b);
    d = FTL_ARGON2_AVX2_ROR32(_mm256_xor_si256(d, a));
    c = Argon2Blamka256(c, d);
    b = FTL_ARGON2_AVX2_ROR24(_mm256_xor_si256(b, c));
    a = Argon2Blamka256(a, b);
    d = FTL_ARGON2_AVX2_ROR16(_mm256_xor_si256(d, a));
    c = Argon2Blamka256(c, d);
    b = FTL_ARGON2_AVX2_ROR63(_mm256_xor_si256(b, c));
}

FTL_CRYPTO_TARGET_AVX2 inline void Argon2P256Avx2(
    __m256i& a, __m256i& b, __m256i& c, __m256i& d) noexcept {
    const __m256i rot24 = _mm256_setr_epi8(
        3, 4, 5, 6, 7, 0, 1, 2, 11, 12, 13, 14, 15, 8, 9, 10,
        3, 4, 5, 6, 7, 0, 1, 2, 11, 12, 13, 14, 15, 8, 9, 10);
    const __m256i rot16 = _mm256_setr_epi8(
        2, 3, 4, 5, 6, 7, 0, 1, 10, 11, 12, 13, 14, 15, 8, 9,
        2, 3, 4, 5, 6, 7, 0, 1, 10, 11, 12, 13, 14, 15, 8, 9);
    Argon2Gb256(a, b, c, d, rot24, rot16);
    b = _mm256_permute4x64_epi64(b, _MM_SHUFFLE(0, 3, 2, 1));
    c = _mm256_permute4x64_epi64(c, _MM_SHUFFLE(1, 0, 3, 2));
    d = _mm256_permute4x64_epi64(d, _MM_SHUFFLE(2, 1, 0, 3));
    Argon2Gb256(a, b, c, d, rot24, rot16);
    b = _mm256_permute4x64_epi64(b, _MM_SHUFFLE(2, 1, 0, 3));
    c = _mm256_permute4x64_epi64(c, _MM_SHUFFLE(1, 0, 3, 2));
    d = _mm256_permute4x64_epi64(d, _MM_SHUFFLE(0, 3, 2, 1));
}

#undef FTL_ARGON2_AVX2_ROR63
#undef FTL_ARGON2_AVX2_ROR32
#undef FTL_ARGON2_AVX2_ROR24
#undef FTL_ARGON2_AVX2_ROR16

FTL_CRYPTO_TARGET_AVX2 inline __m256i Argon2Join128(
    __m128i low, __m128i high) noexcept {
    return _mm256_inserti128_si256(_mm256_castsi128_si256(low), high, 1);
}

FTL_CRYPTO_TARGET_AVX2 __attribute__((noinline)) inline void
Argon2FillBlockAvx2(const u8* prev, const u8* ref, u8* next,
                    bool withXor) noexcept {
    alignas(32) __m256i r[32];
    alignas(32) __m256i tmp[32];
    for (usize i = 0; i < 32; ++i) {
        __m256i prevVec;
        __m256i refVec;
        __builtin_memcpy(&prevVec, prev + i * 32u, sizeof(prevVec));
        __builtin_memcpy(&refVec, ref + i * 32u, sizeof(refVec));
        const __m256i rv = _mm256_xor_si256(prevVec, refVec);
        r[i] = rv;
        if (withXor) {
            __m256i nextVec;
            __builtin_memcpy(&nextVec, next + i * 32u, sizeof(nextVec));
            tmp[i] = _mm256_xor_si256(rv, nextVec);
        } else {
            tmp[i] = rv;
        }
    }
    for (usize row = 0; row < 8; ++row) {
        const usize base = row * 4u;
        Argon2P256Avx2(r[base], r[base + 1], r[base + 2], r[base + 3]);
    }
    for (usize k = 0; k < 4; ++k) {
        __m256i eA = Argon2Join128(
            _mm256_castsi256_si128(r[0 * 4 + k]),
            _mm256_castsi256_si128(r[1 * 4 + k]));
        __m256i eB = Argon2Join128(
            _mm256_castsi256_si128(r[2 * 4 + k]),
            _mm256_castsi256_si128(r[3 * 4 + k]));
        __m256i eC = Argon2Join128(
            _mm256_castsi256_si128(r[4 * 4 + k]),
            _mm256_castsi256_si128(r[5 * 4 + k]));
        __m256i eD = Argon2Join128(
            _mm256_castsi256_si128(r[6 * 4 + k]),
            _mm256_castsi256_si128(r[7 * 4 + k]));
        Argon2P256Avx2(eA, eB, eC, eD);

        __m256i oA = Argon2Join128(
            _mm256_extracti128_si256(r[0 * 4 + k], 1),
            _mm256_extracti128_si256(r[1 * 4 + k], 1));
        __m256i oB = Argon2Join128(
            _mm256_extracti128_si256(r[2 * 4 + k], 1),
            _mm256_extracti128_si256(r[3 * 4 + k], 1));
        __m256i oC = Argon2Join128(
            _mm256_extracti128_si256(r[4 * 4 + k], 1),
            _mm256_extracti128_si256(r[5 * 4 + k], 1));
        __m256i oD = Argon2Join128(
            _mm256_extracti128_si256(r[6 * 4 + k], 1),
            _mm256_extracti128_si256(r[7 * 4 + k], 1));
        Argon2P256Avx2(oA, oB, oC, oD);

        r[0 * 4 + k] = Argon2Join128(_mm256_castsi256_si128(eA),
                                     _mm256_castsi256_si128(oA));
        r[1 * 4 + k] = Argon2Join128(_mm256_extracti128_si256(eA, 1),
                                     _mm256_extracti128_si256(oA, 1));
        r[2 * 4 + k] = Argon2Join128(_mm256_castsi256_si128(eB),
                                     _mm256_castsi256_si128(oB));
        r[3 * 4 + k] = Argon2Join128(_mm256_extracti128_si256(eB, 1),
                                     _mm256_extracti128_si256(oB, 1));
        r[4 * 4 + k] = Argon2Join128(_mm256_castsi256_si128(eC),
                                     _mm256_castsi256_si128(oC));
        r[5 * 4 + k] = Argon2Join128(_mm256_extracti128_si256(eC, 1),
                                     _mm256_extracti128_si256(oC, 1));
        r[6 * 4 + k] = Argon2Join128(_mm256_castsi256_si128(eD),
                                     _mm256_castsi256_si128(oD));
        r[7 * 4 + k] = Argon2Join128(_mm256_extracti128_si256(eD, 1),
                                     _mm256_extracti128_si256(oD, 1));
    }
    for (usize i = 0; i < 32; ++i) {
        const __m256i out = _mm256_xor_si256(tmp[i], r[i]);
        __builtin_memcpy(next + i * 32u, &out, sizeof(out));
    }
    CryptoSecureZero(r, sizeof(r));
    CryptoSecureZero(tmp, sizeof(tmp));
}

#endif

inline void Argon2FillBlock(const u8* prev, const u8* ref, u8* next,
                            bool withXor) noexcept {
#if FTL_CRYPTO_X86_AVX2
    if (CryptoHasAvx2()) {
        Argon2FillBlockAvx2(prev, ref, next, withXor);
        return;
    }
#endif
    Argon2FillBlockScalar(prev, ref, next, withXor);
}

inline void Argon2NextAddresses(u8 addressBlock[1024],
                                u8 inputBlock[1024],
                                const u8 zeroBlock[1024]) noexcept {
    const u64 counter = CryptoLoadLE64(inputBlock + 6u * 8u);
    CryptoStoreLE64(inputBlock + 6u * 8u, static_cast<u64>(counter + 1u));
    Argon2FillBlock(zeroBlock, inputBlock, addressBlock, false);
    Argon2FillBlock(zeroBlock, addressBlock, addressBlock, false);
}

inline u32 Argon2IndexAlpha(u32 pass, u32 slice, u32 index,
                            u32 laneLength, u32 segmentLength,
                            u32 pseudoRand, bool sameLane) noexcept {
    u32 referenceAreaSize;
    if (pass == 0) {
        if (slice == 0) {
            referenceAreaSize = static_cast<u32>(index - 1);
        } else if (sameLane) {
            referenceAreaSize = static_cast<u32>(
                slice * segmentLength + index - 1);
        } else {
            referenceAreaSize = static_cast<u32>(
                slice * segmentLength + (index == 0 ? 0xFFFFFFFFu : 0u));
        }
    } else {
        if (sameLane) {
            referenceAreaSize = static_cast<u32>(
                laneLength - segmentLength + index - 1);
        } else {
            referenceAreaSize = static_cast<u32>(
                laneLength - segmentLength +
                (index == 0 ? 0xFFFFFFFFu : 0u));
        }
    }
    u64 relative = pseudoRand;
    relative = (relative * relative) >> 32;
    relative = static_cast<u64>(
        referenceAreaSize - 1u -
        static_cast<u32>((static_cast<u64>(referenceAreaSize) * relative) >>
                         32));
    u32 startPosition = 0;
    if (pass != 0) {
        startPosition = (slice == kArgon2SyncPoints - 1)
                            ? 0
                            : (slice + 1) * segmentLength;
    }
    return static_cast<u32>((static_cast<u64>(startPosition) + relative) %
                            laneLength);
}

inline bool Argon2Validate(const Argon2Params& params) noexcept {
    u32 typeValue = static_cast<u32>(params.type);
    if (typeValue > 2) {
        return false;
    }
    if (params.lanes == 0 || params.lanes > kArgon2MaxLanes) {
        return false;
    }
    if (params.timeCost == 0) {
        return false;
    }
    if (params.tagLength < 4) {
        return false;
    }
    u64 minMemory = static_cast<u64>(params.lanes) * 8u;
    if (static_cast<u64>(params.memoryKiB) < minMemory) {
        return false;
    }
    if (static_cast<u64>(params.passwordLen) > 0xFFFFFFFFull ||
        static_cast<u64>(params.saltLen) > 0xFFFFFFFFull ||
        static_cast<u64>(params.secretLen) > 0xFFFFFFFFull ||
        static_cast<u64>(params.associatedDataLen) > 0xFFFFFFFFull) {
        return false;
    }
    if ((params.passwordLen != 0 && params.password == nullptr) ||
        (params.saltLen != 0 && params.salt == nullptr) ||
        (params.secretLen != 0 && params.secret == nullptr) ||
        (params.associatedDataLen != 0 &&
         params.associatedData == nullptr)) {
        return false;
    }
    return true;
}

// Number of 1024-byte blocks after rounding m down to a multiple of 4*p.
inline bool Argon2BlockCount(const Argon2Params& params,
                             u32& blocksOut, u32& laneLengthOut,
                             u32& segmentLengthOut) noexcept {
    if (!Argon2Validate(params)) {
        return false;
    }
    u64 lanes = params.lanes;
    u64 multiple = 4u * lanes;
    u64 blocks = multiple * (static_cast<u64>(params.memoryKiB) / multiple);
    if (blocks > 0xFFFFFFFFull) {
        return false;
    }
    u64 laneLength = blocks / lanes;
    if (laneLength < 8 || (laneLength % 4u) != 0) {
        return false;
    }
    blocksOut = static_cast<u32>(blocks);
    laneLengthOut = static_cast<u32>(laneLength);
    segmentLengthOut = static_cast<u32>(laneLength / 4u);
    return true;
}

inline bool Argon2WorkspaceSize(const Argon2Params& params,
                                usize& sizeOut) noexcept {
    u32 blocks = 0;
    u32 laneLength = 0;
    u32 segmentLength = 0;
    if (!Argon2BlockCount(params, blocks, laneLength, segmentLength)) {
        return false;
    }
    u64 rawBytes = static_cast<u64>(blocks) * kArgon2BlockBytes;
    constexpr usize alignPad = alignof(u64) - 1u;
    if (rawBytes > static_cast<u64>(static_cast<usize>(-1)) - alignPad) {
        return false;
    }
    sizeOut = static_cast<usize>(rawBytes) + alignPad;
    return true;
}

inline bool Argon2InitialHash(const Argon2Params& params,
                              u8 h0[64]) noexcept {
    Blake2b hash;
    if (!hash.Init(64, nullptr, 0)) {
        return false;
    }
    bool ok = Argon2UpdateLe32(hash, params.lanes) &&
              Argon2UpdateLe32(hash, params.tagLength) &&
              Argon2UpdateLe32(hash, params.memoryKiB) &&
              Argon2UpdateLe32(hash, params.timeCost) &&
              Argon2UpdateLe32(hash, kArgon2Version) &&
              Argon2UpdateLe32(hash, static_cast<u32>(params.type)) &&
              Argon2UpdateLe32(hash, static_cast<u32>(params.passwordLen)) &&
              hash.Update(params.password, params.passwordLen) &&
              Argon2UpdateLe32(hash, static_cast<u32>(params.saltLen)) &&
              hash.Update(params.salt, params.saltLen) &&
              Argon2UpdateLe32(hash, static_cast<u32>(params.secretLen)) &&
              hash.Update(params.secret, params.secretLen) &&
              Argon2UpdateLe32(hash,
                               static_cast<u32>(params.associatedDataLen)) &&
              hash.Update(params.associatedData, params.associatedDataLen);
    if (!ok) {
        return false;
    }
    return hash.Final(h0);
}

inline bool Argon2Run(const Argon2Params& params, u8* tagOut,
                      const u8* tagCompare, void* workspace,
                      usize workspaceBytes) noexcept {
    u32 blocks = 0;
    u32 laneLength = 0;
    u32 segmentLength = 0;
    if (!Argon2BlockCount(params, blocks, laneLength, segmentLength)) {
        return false;
    }
    usize required = 0;
    if (!Argon2WorkspaceSize(params, required)) {
        return false;
    }
    if ((tagOut == nullptr && tagCompare == nullptr) ||
        workspace == nullptr || workspaceBytes < required) {
        return false;
    }
    const uptr base = reinterpret_cast<uptr>(workspace);
    const uptr alignMask = static_cast<uptr>(alignof(u64) - 1u);
    if (base > ~static_cast<uptr>(0) - alignMask) {
        return false;
    }
    const uptr alignedAddress = (base + alignMask) & ~alignMask;
    const usize alignOffset = static_cast<usize>(alignedAddress - base);
    u8* memory = static_cast<u8*>(workspace) + alignOffset;
    usize usedBytes = static_cast<usize>(blocks) * kArgon2BlockBytes;
    bool result = false;
    u8 h0[64];
    if (!Argon2InitialHash(params, h0)) {
        return false;
    }
    u32 lanes = params.lanes;
    for (u32 lane = 0; lane < lanes; ++lane) {
        u8 seed[72];
        CryptoCopy(seed, h0, 64);
        u8 blockBytes[1024];
        for (u32 index = 0; index < 2; ++index) {
            CryptoStoreLE32(seed + 64, index);
            CryptoStoreLE32(seed + 68, lane);
            if (!Argon2HPrime(seed, sizeof(seed), blockBytes, 1024)) {
                CryptoSecureZero(seed, sizeof(seed));
                CryptoSecureZero(blockBytes, sizeof(blockBytes));
                CryptoSecureZero(h0, sizeof(h0));
                CryptoSecureZero(memory, usedBytes);
                return false;
            }
            u8* block = memory +
                        (static_cast<usize>(lane) * laneLength + index) *
                            kArgon2BlockBytes;
            for (usize i = 0; i < kArgon2BlockWords; ++i) {
                CryptoStoreLE64(block + i * 8u, CryptoLoadLE64(blockBytes + i * 8u));
            }
        }
        CryptoSecureZero(seed, sizeof(seed));
        CryptoSecureZero(blockBytes, sizeof(blockBytes));
    }
    CryptoSecureZero(h0, sizeof(h0));
    u32 typeValue = static_cast<u32>(params.type);
    bool ok = true;
    for (u32 pass = 0; pass < params.timeCost && ok; ++pass) {
        for (u32 slice = 0; slice < kArgon2SyncPoints && ok; ++slice) {
            for (u32 lane = 0; lane < lanes && ok; ++lane) {
                bool dataIndependent =
                    (typeValue == static_cast<u32>(Argon2Type::I)) ||
                    (typeValue == static_cast<u32>(Argon2Type::ID) &&
                     pass == 0 && slice < 2);
                u8 addressBlock[1024];
                u8 inputBlock[1024];
                u8 zeroBlock[1024];
                if (dataIndependent) {
                    CryptoSecureZero(addressBlock, sizeof(addressBlock));
                    CryptoSecureZero(inputBlock, sizeof(inputBlock));
                    CryptoSecureZero(zeroBlock, sizeof(zeroBlock));
                    CryptoStoreLE64(inputBlock + 0u * 8u, static_cast<u64>(pass));
                    CryptoStoreLE64(inputBlock + 1u * 8u, static_cast<u64>(lane));
                    CryptoStoreLE64(inputBlock + 2u * 8u, static_cast<u64>(slice));
                    CryptoStoreLE64(inputBlock + 3u * 8u, static_cast<u64>(blocks));
                    CryptoStoreLE64(inputBlock + 4u * 8u,
                                    static_cast<u64>(params.timeCost));
                    CryptoStoreLE64(inputBlock + 5u * 8u,
                                    static_cast<u64>(typeValue));
                }
                u32 startingIndex = (pass == 0 && slice == 0) ? 2 : 0;
                if (dataIndependent && pass == 0 && slice == 0) {
                    Argon2NextAddresses(addressBlock, inputBlock, zeroBlock);
                }
                u32 currOffset = lane * laneLength + slice * segmentLength +
                                 startingIndex;
                u32 prevOffset = 0;
                if ((currOffset % laneLength) == 0) {
                    prevOffset = currOffset + laneLength - 1;
                } else {
                    prevOffset = currOffset - 1;
                }
                for (u32 index = startingIndex; index < segmentLength;
                     ++index, ++currOffset, ++prevOffset) {
                    if ((currOffset % laneLength) == 1) {
                        prevOffset = currOffset - 1;
                    }
                    u64 pseudoRand;
                    if (dataIndependent) {
                        if ((index % kArgon2AddressesInBlock) == 0) {
                            Argon2NextAddresses(addressBlock, inputBlock,
                                                zeroBlock);
                        }
                        pseudoRand = CryptoLoadLE64(
                            addressBlock +
                            (index % kArgon2AddressesInBlock) * 8u);
                    } else {
                        pseudoRand = CryptoLoadLE64(
                            memory + static_cast<usize>(prevOffset) *
                                         kArgon2BlockBytes);
                    }
                    u32 j1 = static_cast<u32>(pseudoRand);
                    u32 j2 = static_cast<u32>(pseudoRand >> 32);
                    u32 refLane = (pass == 0 && slice == 0)
                                      ? lane
                                      : static_cast<u32>(
                                            j2 % lanes);
                    u32 refIndex = Argon2IndexAlpha(
                        pass, slice, index, laneLength, segmentLength, j1,
                        refLane == lane);
                    const u8* prevBlock =
                        memory + static_cast<usize>(prevOffset) *
                                     kArgon2BlockBytes;
                    const u8* refBlock =
                        memory +
                        (static_cast<usize>(refLane) * laneLength + refIndex) *
                            kArgon2BlockBytes;
                    u8* currBlock = memory + static_cast<usize>(currOffset) *
                                                  kArgon2BlockBytes;
                    Argon2FillBlock(prevBlock, refBlock, currBlock, pass != 0);
                }
                if (dataIndependent) {
                    CryptoSecureZero(addressBlock, sizeof(addressBlock));
                    CryptoSecureZero(inputBlock, sizeof(inputBlock));
                    CryptoSecureZero(zeroBlock, sizeof(zeroBlock));
                }
            }
        }
    }
    if (ok) {
        u64 finalBlock[128];
        const u8* lastLaneBlock =
            memory + (static_cast<usize>(laneLength) - 1u) *
                         kArgon2BlockBytes;
        for (usize i = 0; i < kArgon2BlockWords; ++i) {
            finalBlock[i] = CryptoLoadLE64(lastLaneBlock + i * 8u);
        }
        for (u32 lane = 1; lane < lanes; ++lane) {
            const u8* block =
                memory + (static_cast<usize>(lane) * laneLength +
                          (laneLength - 1u)) * kArgon2BlockBytes;
            for (usize i = 0; i < kArgon2BlockWords; ++i) {
                finalBlock[i] = static_cast<u64>(
                    finalBlock[i] ^ CryptoLoadLE64(block + i * 8u));
            }
        }
        u8 finalBytes[1024];
        for (usize i = 0; i < kArgon2BlockWords; ++i) {
            CryptoStoreLE64(finalBytes + i * 8, finalBlock[i]);
        }
        if (tagCompare != nullptr) {
            bool equal = false;
            ok = Argon2HPrimeEquals(finalBytes, sizeof(finalBytes),
                                    params.tagLength, tagCompare, &equal);
            if (ok) {
                ok = equal;
            }
        } else {
            ok = Argon2HPrime(finalBytes, sizeof(finalBytes), tagOut,
                              params.tagLength);
        }
        CryptoSecureZero(finalBlock, sizeof(finalBlock));
        CryptoSecureZero(finalBytes, sizeof(finalBytes));
    }
    CryptoSecureZero(memory, usedBytes);
    result = ok;
    return result;
}

} // namespace detail

inline bool Argon2ValidateParams(const Argon2Params& params) noexcept {
    return detail::Argon2Validate(params);
}

inline bool Argon2RequiredMemoryBytes(const Argon2Params& params,
                                      usize& outBytes) noexcept {
    return detail::Argon2WorkspaceSize(params, outBytes);
}

inline usize Argon2RequiredMemoryBytes(const Argon2Params& params) noexcept {
    usize bytes = 0;
    if (!detail::Argon2WorkspaceSize(params, bytes)) {
        return 0;
    }
    return bytes;
}

inline usize Argon2RequiredMemoryBytes(u32 memoryKiB, u32 lanes) noexcept {
    Argon2Params params;
    params.memoryKiB = memoryKiB;
    params.lanes = lanes;
    return Argon2RequiredMemoryBytes(params);
}

inline bool Argon2Hash(const Argon2Params& params, u8* tag, void* workspace,
                       usize workspaceBytes) noexcept {
    if (tag == nullptr) {
        return false;
    }
    return detail::Argon2Run(params, tag, nullptr, workspace, workspaceBytes);
}

inline bool Argon2Hash(const Argon2Params& params, u8* tag,
                       Argon2Workspace workspace) noexcept {
    return Argon2Hash(params, tag, workspace.data, workspace.size);
}

inline bool Argon2Verify(const Argon2Params& params, const u8* expectedTag,
                         void* workspace, usize workspaceBytes) noexcept {
    if (expectedTag == nullptr) {
        return false;
    }
    return detail::Argon2Run(params, nullptr, expectedTag, workspace,
                             workspaceBytes);
}

inline bool Argon2Verify(const Argon2Params& params, const u8* expectedTag,
                         Argon2Workspace workspace) noexcept {
    return Argon2Verify(params, expectedTag, workspace.data, workspace.size);
}

} // namespace ftl::sf
