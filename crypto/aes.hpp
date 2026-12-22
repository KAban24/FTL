#pragma once

// AES-128/AES-256 block cipher, CTR mode and AES-GCM AEAD (FIPS 197, SP 800-38D).
// AES-128/AES-256, CTR и AES-GCM.
//
// Table-free software path uses exponentiation in GF(2^8) instead of S-box
// tables (no formal side-channel audit is claimed). On x86/x86_64 AES-NI and
// PCLMULQDQ paths are selected at runtime; define
// SF_CRYPTO_FORCE_SOFTWARE_AES=1 or SF_CRYPTO_DISABLE_SIMD to force software.
// Hardware vector temporaries are not register-scrub guaranteed; only the key
// schedule held in memory is wiped by the owning object.

#include "crypto_detail.hpp"
#include "crypto_simd.hpp"
#include "sha256.hpp"

namespace ftl::sf {

namespace detail {

inline u8 AesXtime(u8 value) noexcept {
    u32 x = static_cast<u32>(value);
    u32 mask = 0u - (x >> 7);
    return static_cast<u8>(((x << 1) & 0xFFu) ^ (mask & 0x1Bu));
}

inline u8 AesGfMul(u8 a, u8 b) noexcept {
    u32 aa = static_cast<u32>(a);
    u32 bb = static_cast<u32>(b);
    u32 acc = 0;
    for (int i = 0; i < 8; ++i) {
        u32 mask = 0u - (bb & 1u);
        acc ^= aa & mask;
        aa = static_cast<u32>(AesXtime(static_cast<u8>(aa)));
        bb >>= 1;
    }
    return static_cast<u8>(acc & 0xFFu);
}

// a^254 in GF(2^8); zero maps to zero.
inline u8 AesGfInv(u8 value) noexcept {
    u8 acc = 1;
    u8 p = value;
    for (int i = 0; i < 7; ++i) {
        p = AesGfMul(p, p);
        acc = AesGfMul(acc, p);
    }
    return acc;
}

inline u8 AesSubByte(u8 value) noexcept {
    u8 a = AesGfInv(value);
    return static_cast<u8>(a ^ CryptoRotl8(a, 1) ^ CryptoRotl8(a, 2) ^
                           CryptoRotl8(a, 3) ^ CryptoRotl8(a, 4) ^ 0x63u);
}

inline u8 AesInvSubByte(u8 value) noexcept {
    u8 a = static_cast<u8>(CryptoRotl8(value, 1) ^ CryptoRotl8(value, 3) ^
                           CryptoRotl8(value, 6) ^ 0x05u);
    return AesGfInv(a);
}

inline u32 AesSubWord(u32 word) noexcept {
    u32 b0 = static_cast<u32>(AesSubByte(static_cast<u8>(word >> 24)));
    u32 b1 = static_cast<u32>(AesSubByte(static_cast<u8>(word >> 16)));
    u32 b2 = static_cast<u32>(AesSubByte(static_cast<u8>(word >> 8)));
    u32 b3 = static_cast<u32>(AesSubByte(static_cast<u8>(word)));
    return static_cast<u32>((b0 << 24) | (b1 << 16) | (b2 << 8) | b3);
}

inline void AesExpandKey(const u8* key, usize keyLen, u8* roundKeys,
                         u32& roundsOut) noexcept {
    u32 nk = static_cast<u32>(keyLen / 4);
    u32 rounds = static_cast<u32>(nk + 6u);
    roundsOut = rounds;
    u32 totalWords = static_cast<u32>(4u * (rounds + 1u));
    u32 words[60];
    for (u32 i = 0; i < nk; ++i) {
        words[i] = CryptoLoadBE32(key + static_cast<usize>(i) * 4u);
    }
    static constexpr u8 kRcon[11] = {0x00u, 0x01u, 0x02u, 0x04u, 0x08u,
                                     0x10u, 0x20u, 0x40u, 0x80u, 0x1Bu,
                                     0x36u};
    for (u32 i = nk; i < totalWords; ++i) {
        u32 temp = words[i - 1u];
        if (i % nk == 0u) {
            temp = static_cast<u32>((temp << 8) | (temp >> 24));
            temp = AesSubWord(temp);
            temp = static_cast<u32>(
                temp ^ (static_cast<u32>(kRcon[i / nk]) << 24));
        } else if (nk > 6u && (i % nk) == 4u) {
            temp = AesSubWord(temp);
        }
        words[i] = static_cast<u32>(words[i - nk] ^ temp);
    }
    for (u32 i = 0; i < totalWords; ++i) {
        CryptoStoreBE32(roundKeys + static_cast<usize>(i) * 4u, words[i]);
    }
    CryptoSecureZero(words, sizeof(words));
}

inline void AesSubBytes(u8 state[16]) noexcept {
    for (usize i = 0; i < 16; ++i) {
        state[i] = AesSubByte(state[i]);
    }
}

inline void AesInvSubBytes(u8 state[16]) noexcept {
    for (usize i = 0; i < 16; ++i) {
        state[i] = AesInvSubByte(state[i]);
    }
}

inline void AesShiftRows(u8 state[16]) noexcept {
    u8 tmp[16];
    for (usize col = 0; col < 4; ++col) {
        for (usize row = 0; row < 4; ++row) {
            tmp[col * 4 + row] = state[((col + row) % 4) * 4 + row];
        }
    }
    CryptoCopy(state, tmp, 16);
}

inline void AesInvShiftRows(u8 state[16]) noexcept {
    u8 tmp[16];
    for (usize col = 0; col < 4; ++col) {
        for (usize row = 0; row < 4; ++row) {
            tmp[col * 4 + row] = state[((col + 4 - row) % 4) * 4 + row];
        }
    }
    CryptoCopy(state, tmp, 16);
}

inline void AesMixColumns(u8 state[16]) noexcept {
    for (usize col = 0; col < 4; ++col) {
        u8* c = state + col * 4;
        u8 a0 = c[0];
        u8 a1 = c[1];
        u8 a2 = c[2];
        u8 a3 = c[3];
        u8 x0 = AesXtime(a0);
        u8 x1 = AesXtime(a1);
        u8 x2 = AesXtime(a2);
        u8 x3 = AesXtime(a3);
        c[0] = static_cast<u8>(x0 ^ x1 ^ a1 ^ a2 ^ a3);
        c[1] = static_cast<u8>(a0 ^ x1 ^ x2 ^ a2 ^ a3);
        c[2] = static_cast<u8>(a0 ^ a1 ^ x2 ^ x3 ^ a3);
        c[3] = static_cast<u8>(x0 ^ a0 ^ a1 ^ a2 ^ x3);
    }
}

inline void AesInvMixColumns(u8 state[16]) noexcept {
    for (usize col = 0; col < 4; ++col) {
        u8* c = state + col * 4;
        u8 a0 = c[0];
        u8 a1 = c[1];
        u8 a2 = c[2];
        u8 a3 = c[3];
        u8 a0_2 = AesXtime(a0);
        u8 a0_4 = AesXtime(a0_2);
        u8 a0_8 = AesXtime(a0_4);
        u8 a1_2 = AesXtime(a1);
        u8 a1_4 = AesXtime(a1_2);
        u8 a1_8 = AesXtime(a1_4);
        u8 a2_2 = AesXtime(a2);
        u8 a2_4 = AesXtime(a2_2);
        u8 a2_8 = AesXtime(a2_4);
        u8 a3_2 = AesXtime(a3);
        u8 a3_4 = AesXtime(a3_2);
        u8 a3_8 = AesXtime(a3_4);
        u8 a0_9 = static_cast<u8>(a0_8 ^ a0);
        u8 a0_b = static_cast<u8>(a0_8 ^ a0_2 ^ a0);
        u8 a0_d = static_cast<u8>(a0_8 ^ a0_4 ^ a0);
        u8 a0_e = static_cast<u8>(a0_8 ^ a0_4 ^ a0_2);
        u8 a1_9 = static_cast<u8>(a1_8 ^ a1);
        u8 a1_b = static_cast<u8>(a1_8 ^ a1_2 ^ a1);
        u8 a1_d = static_cast<u8>(a1_8 ^ a1_4 ^ a1);
        u8 a1_e = static_cast<u8>(a1_8 ^ a1_4 ^ a1_2);
        u8 a2_9 = static_cast<u8>(a2_8 ^ a2);
        u8 a2_b = static_cast<u8>(a2_8 ^ a2_2 ^ a2);
        u8 a2_d = static_cast<u8>(a2_8 ^ a2_4 ^ a2);
        u8 a2_e = static_cast<u8>(a2_8 ^ a2_4 ^ a2_2);
        u8 a3_9 = static_cast<u8>(a3_8 ^ a3);
        u8 a3_b = static_cast<u8>(a3_8 ^ a3_2 ^ a3);
        u8 a3_d = static_cast<u8>(a3_8 ^ a3_4 ^ a3);
        u8 a3_e = static_cast<u8>(a3_8 ^ a3_4 ^ a3_2);
        c[0] = static_cast<u8>(a0_e ^ a1_b ^ a2_d ^ a3_9);
        c[1] = static_cast<u8>(a0_9 ^ a1_e ^ a2_b ^ a3_d);
        c[2] = static_cast<u8>(a0_d ^ a1_9 ^ a2_e ^ a3_b);
        c[3] = static_cast<u8>(a0_b ^ a1_d ^ a2_9 ^ a3_e);
    }
}

inline void AesEncryptBlockSw(const u8* roundKeys, u32 rounds, const u8* in,
                              u8* out) noexcept {
    u8 state[16];
    CryptoCopy(state, in, 16);
    for (usize i = 0; i < 16; ++i) {
        state[i] = static_cast<u8>(state[i] ^ roundKeys[i]);
    }
    for (u32 round = 1; round < rounds; ++round) {
        AesSubBytes(state);
        AesShiftRows(state);
        AesMixColumns(state);
        const u8* rk = roundKeys + static_cast<usize>(round) * 16u;
        for (usize i = 0; i < 16; ++i) {
            state[i] = static_cast<u8>(state[i] ^ rk[i]);
        }
    }
    AesSubBytes(state);
    AesShiftRows(state);
    const u8* lastRk = roundKeys + static_cast<usize>(rounds) * 16u;
    for (usize i = 0; i < 16; ++i) {
        state[i] = static_cast<u8>(state[i] ^ lastRk[i]);
    }
    CryptoCopy(out, state, 16);
    CryptoSecureZero(state, sizeof(state));
}

inline void AesDecryptBlockSw(const u8* roundKeys, u32 rounds, const u8* in,
                              u8* out) noexcept {
    u8 state[16];
    CryptoCopy(state, in, 16);
    const u8* lastRk = roundKeys + static_cast<usize>(rounds) * 16u;
    for (usize i = 0; i < 16; ++i) {
        state[i] = static_cast<u8>(state[i] ^ lastRk[i]);
    }
    for (u32 round = rounds - 1; round >= 1; --round) {
        AesInvShiftRows(state);
        AesInvSubBytes(state);
        const u8* rk = roundKeys + static_cast<usize>(round) * 16u;
        for (usize i = 0; i < 16; ++i) {
            state[i] = static_cast<u8>(state[i] ^ rk[i]);
        }
        AesInvMixColumns(state);
    }
    AesInvShiftRows(state);
    AesInvSubBytes(state);
    for (usize i = 0; i < 16; ++i) {
        state[i] = static_cast<u8>(state[i] ^ roundKeys[i]);
    }
    CryptoCopy(out, state, 16);
    CryptoSecureZero(state, sizeof(state));
}

#if FTL_CRYPTO_X86_SIMD
// Local __m128i temporaries are not scrubbed: assignments of zero are dead
// stores optimized out and no architectural register-clear is assumed.
inline __m128i AesNiLoad128(const u8* src) noexcept {
    __m128i value;
    __builtin_memcpy(&value, src, 16);
    return value;
}

inline void AesNiStore128(u8* dst, __m128i value) noexcept {
    __builtin_memcpy(dst, &value, 16);
}

FTL_CRYPTO_TARGET_AESNI inline __m128i AesNiEncryptVec(
    const u8* roundKeys, u32 rounds, __m128i block) noexcept {
    block = _mm_xor_si128(block, AesNiLoad128(roundKeys));
    for (u32 round = 1; round < rounds; ++round) {
        __m128i key = AesNiLoad128(roundKeys + static_cast<usize>(round) * 16u);
        block = _mm_aesenc_si128(block, key);
    }
    __m128i lastKey =
        AesNiLoad128(roundKeys + static_cast<usize>(rounds) * 16u);
    return _mm_aesenclast_si128(block, lastKey);
}

FTL_CRYPTO_TARGET_AESNI __attribute__((noinline)) inline void AesNiEncryptBlock(
    const u8* roundKeys, u32 rounds, const u8* in, u8* out) noexcept {
    __m128i block = AesNiLoad128(in);
    block = AesNiEncryptVec(roundKeys, rounds, block);
    AesNiStore128(out, block);
}

FTL_CRYPTO_TARGET_AESNI __attribute__((noinline)) inline void AesNiDecryptBlock(
    const u8* roundKeys, u32 rounds, const u8* in, u8* out) noexcept {
    __m128i block = AesNiLoad128(in);
    __m128i key =
        AesNiLoad128(roundKeys + static_cast<usize>(rounds) * 16u);
    block = _mm_xor_si128(block, key);
    for (u32 round = rounds - 1; round >= 1; --round) {
        key = AesNiLoad128(roundKeys + static_cast<usize>(round) * 16u);
        key = _mm_aesimc_si128(key);
        block = _mm_aesdec_si128(block, key);
    }
    key = AesNiLoad128(roundKeys);
    block = _mm_aesdeclast_si128(block, key);
    AesNiStore128(out, block);
}

FTL_CRYPTO_TARGET_AESNI inline __m128i AesNiMakeCounter(
    u64 high, u64 low) noexcept {
    return _mm_set_epi64x(
        static_cast<long long>(__builtin_bswap64(low)),
        static_cast<long long>(__builtin_bswap64(high)));
}

inline void AesNiIncrementCounter(u64& high, u64& low) noexcept {
    ++low;
    if (low == 0) {
        ++high;
    }
}
#endif

template <typename AesType>
inline bool AesCtrXorImpl(const AesType& aes, const u8* counterBlock,
                          const u8* in, u8* out, usize len) noexcept;

class AesCore {
public:
    AesCore() noexcept : roundKeys_{}, rounds_(0), initialized_(false) {}
    ~AesCore() noexcept { Zeroize(); }

    void Zeroize() noexcept { CryptoSecureZero(this, sizeof(*this)); }

    void Reset() noexcept {
        Zeroize();
        initialized_ = false;
        rounds_ = 0;
    }

    bool Init(const void* key, usize keyLen) noexcept {
        Reset();
        if (key == nullptr || (keyLen != 16 && keyLen != 32)) {
            return false;
        }
        AesExpandKey(static_cast<const u8*>(key), keyLen, roundKeys_, rounds_);
        initialized_ = true;
        return true;
    }

    bool IsInitialized() const noexcept { return initialized_; }

    const u8* RoundKeysData() const noexcept { return roundKeys_; }
    u32 RoundCount() const noexcept { return rounds_; }

    bool EncryptBlock(const u8* in, u8* out) const noexcept {
        if (!initialized_ || in == nullptr || out == nullptr) {
            return false;
        }
#if FTL_CRYPTO_X86_SIMD
        if (CryptoHasAesNi()) {
            AesNiEncryptBlock(roundKeys_, rounds_, in, out);
            return true;
        }
#endif
        AesEncryptBlockSw(roundKeys_, rounds_, in, out);
        return true;
    }

    bool DecryptBlock(const u8* in, u8* out) const noexcept {
        if (!initialized_ || in == nullptr || out == nullptr) {
            return false;
        }
#if FTL_CRYPTO_X86_SIMD
        if (CryptoHasAesNi()) {
            AesNiDecryptBlock(roundKeys_, rounds_, in, out);
            return true;
        }
#endif
        AesDecryptBlockSw(roundKeys_, rounds_, in, out);
        return true;
    }

private:
    alignas(16) u8 roundKeys_[240];
    u32 rounds_;
    bool initialized_;
};

} // namespace detail

class Aes128 {
public:
    static constexpr usize kBlockSize = 16;
    static constexpr usize kKeySize = 16;
    static constexpr usize kRounds = 10;

    Aes128() noexcept : core_() {}
    ~Aes128() noexcept { Zeroize(); }
    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }

    bool Init(const void* key, usize keyLen) noexcept {
        if (keyLen != kKeySize) {
            core_.Reset();
            return false;
        }
        return core_.Init(key, keyLen);
    }

    bool Init(const void* key) noexcept { return Init(key, kKeySize); }
    bool IsInitialized() const noexcept { return core_.IsInitialized(); }
    bool EncryptBlock(const void* in, void* out) const noexcept {
        return core_.EncryptBlock(static_cast<const u8*>(in),
                                  static_cast<u8*>(out));
    }
    bool DecryptBlock(const void* in, void* out) const noexcept {
        return core_.DecryptBlock(static_cast<const u8*>(in),
                                  static_cast<u8*>(out));
    }

private:
    template <typename AesType>
    friend bool detail::AesCtrXorImpl(const AesType& aes,
                                      const u8* counterBlock, const u8* in,
                                      u8* out, usize len) noexcept;

    const u8* RoundKeysData() const noexcept { return core_.RoundKeysData(); }
    u32 RoundCount() const noexcept { return core_.RoundCount(); }

    detail::AesCore core_;
};

class Aes256 {
public:
    static constexpr usize kBlockSize = 16;
    static constexpr usize kKeySize = 32;
    static constexpr usize kRounds = 14;

    Aes256() noexcept : core_() {}
    ~Aes256() noexcept { Zeroize(); }
    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }

    bool Init(const void* key, usize keyLen) noexcept {
        if (keyLen != kKeySize) {
            core_.Reset();
            return false;
        }
        return core_.Init(key, keyLen);
    }

    bool Init(const void* key) noexcept { return Init(key, kKeySize); }
    bool IsInitialized() const noexcept { return core_.IsInitialized(); }
    bool EncryptBlock(const void* in, void* out) const noexcept {
        return core_.EncryptBlock(static_cast<const u8*>(in),
                                  static_cast<u8*>(out));
    }
    bool DecryptBlock(const void* in, void* out) const noexcept {
        return core_.DecryptBlock(static_cast<const u8*>(in),
                                  static_cast<u8*>(out));
    }

private:
    template <typename AesType>
    friend bool detail::AesCtrXorImpl(const AesType& aes,
                                      const u8* counterBlock, const u8* in,
                                      u8* out, usize len) noexcept;

    const u8* RoundKeysData() const noexcept { return core_.RoundKeysData(); }
    u32 RoundCount() const noexcept { return core_.RoundCount(); }

    detail::AesCore core_;
};

namespace detail {

#if FTL_CRYPTO_X86_SIMD
FTL_CRYPTO_TARGET_AESNI __attribute__((noinline)) inline void AesCtrXorHw(
    const u8* roundKeys, u32 rounds, const u8* counterBlock, const u8* in,
    u8* out, usize len) noexcept {
    u64 high = CryptoLoadBE64(counterBlock);
    u64 low = CryptoLoadBE64(counterBlock + 8);
    usize offset = 0;
    while (len - offset >= 128) {
        __m128i c0 = AesNiMakeCounter(high, low);
        AesNiIncrementCounter(high, low);
        __m128i c1 = AesNiMakeCounter(high, low);
        AesNiIncrementCounter(high, low);
        __m128i c2 = AesNiMakeCounter(high, low);
        AesNiIncrementCounter(high, low);
        __m128i c3 = AesNiMakeCounter(high, low);
        AesNiIncrementCounter(high, low);
        __m128i c4 = AesNiMakeCounter(high, low);
        AesNiIncrementCounter(high, low);
        __m128i c5 = AesNiMakeCounter(high, low);
        AesNiIncrementCounter(high, low);
        __m128i c6 = AesNiMakeCounter(high, low);
        AesNiIncrementCounter(high, low);
        __m128i c7 = AesNiMakeCounter(high, low);
        AesNiIncrementCounter(high, low);
        __m128i key = AesNiLoad128(roundKeys);
        __m128i b0 = _mm_xor_si128(c0, key);
        __m128i b1 = _mm_xor_si128(c1, key);
        __m128i b2 = _mm_xor_si128(c2, key);
        __m128i b3 = _mm_xor_si128(c3, key);
        __m128i b4 = _mm_xor_si128(c4, key);
        __m128i b5 = _mm_xor_si128(c5, key);
        __m128i b6 = _mm_xor_si128(c6, key);
        __m128i b7 = _mm_xor_si128(c7, key);
        for (u32 round = 1; round < rounds; ++round) {
            key = AesNiLoad128(roundKeys + static_cast<usize>(round) * 16u);
            b0 = _mm_aesenc_si128(b0, key);
            b1 = _mm_aesenc_si128(b1, key);
            b2 = _mm_aesenc_si128(b2, key);
            b3 = _mm_aesenc_si128(b3, key);
            b4 = _mm_aesenc_si128(b4, key);
            b5 = _mm_aesenc_si128(b5, key);
            b6 = _mm_aesenc_si128(b6, key);
            b7 = _mm_aesenc_si128(b7, key);
        }
        key = AesNiLoad128(roundKeys + static_cast<usize>(rounds) * 16u);
        b0 = _mm_aesenclast_si128(b0, key);
        b1 = _mm_aesenclast_si128(b1, key);
        b2 = _mm_aesenclast_si128(b2, key);
        b3 = _mm_aesenclast_si128(b3, key);
        b4 = _mm_aesenclast_si128(b4, key);
        b5 = _mm_aesenclast_si128(b5, key);
        b6 = _mm_aesenclast_si128(b6, key);
        b7 = _mm_aesenclast_si128(b7, key);
        AesNiStore128(out + offset,
                      _mm_xor_si128(AesNiLoad128(in + offset), b0));
        AesNiStore128(out + offset + 16u,
                      _mm_xor_si128(AesNiLoad128(in + offset + 16u), b1));
        AesNiStore128(out + offset + 32u,
                      _mm_xor_si128(AesNiLoad128(in + offset + 32u), b2));
        AesNiStore128(out + offset + 48u,
                      _mm_xor_si128(AesNiLoad128(in + offset + 48u), b3));
        AesNiStore128(out + offset + 64u,
                      _mm_xor_si128(AesNiLoad128(in + offset + 64u), b4));
        AesNiStore128(out + offset + 80u,
                      _mm_xor_si128(AesNiLoad128(in + offset + 80u), b5));
        AesNiStore128(out + offset + 96u,
                      _mm_xor_si128(AesNiLoad128(in + offset + 96u), b6));
        AesNiStore128(out + offset + 112u,
                      _mm_xor_si128(AesNiLoad128(in + offset + 112u), b7));
        offset += 128u;
    }
    while (len - offset >= 16) {
        __m128i counter = AesNiMakeCounter(high, low);
        AesNiIncrementCounter(high, low);
        __m128i stream = AesNiEncryptVec(roundKeys, rounds, counter);
        AesNiStore128(out + offset,
                      _mm_xor_si128(AesNiLoad128(in + offset), stream));
        offset += 16u;
    }
    if (offset < len) {
        usize take = len - offset;
        __m128i counter = AesNiMakeCounter(high, low);
        __m128i stream = AesNiEncryptVec(roundKeys, rounds, counter);
        u8 streamBytes[16];
        AesNiStore128(streamBytes, stream);
        for (usize i = 0; i < take; ++i) {
            out[offset + i] = static_cast<u8>(in[offset + i] ^ streamBytes[i]);
        }
        CryptoSecureZero(streamBytes, sizeof(streamBytes));
    }
}
#endif

template <typename AesType>
inline bool AesCtrXorImpl(const AesType& aes, const u8* counterBlock,
                          const u8* in, u8* out, usize len) noexcept {
    if (counterBlock == nullptr) {
        return false;
    }
    if (len == 0) {
        return true;
    }
    if (in == nullptr || out == nullptr) {
        return false;
    }
    u64 steps = (static_cast<u64>(len) - 1u) / 16u;
    u64 low = CryptoLoadBE64(counterBlock + 8);
    u64 sum = static_cast<u64>(low + steps);
    if (CryptoLoadBE64(counterBlock) == 0xFFFFFFFFFFFFFFFFull && sum < low) {
        return false;
    }
    if (!aes.IsInitialized()) {
        return false;
    }
    const u8* roundKeys = aes.RoundKeysData();
    u32 rounds = aes.RoundCount();
#if FTL_CRYPTO_X86_SIMD
    if (CryptoHasAesNi() && rounds >= 10u && rounds <= 14u) {
        AesCtrXorHw(roundKeys, rounds, counterBlock, in, out, len);
        return true;
    }
#endif
    u8 counter[16];
    CryptoCopy(counter, counterBlock, 16);
    u8 keystream[16];
    usize offset = 0;
    while (offset < len) {
        AesEncryptBlockSw(roundKeys, rounds, counter, keystream);
        usize remaining = len - offset;
        usize take = remaining < 16 ? remaining : 16;
        for (usize i = 0; i < take; ++i) {
            out[offset + i] = static_cast<u8>(in[offset + i] ^ keystream[i]);
        }
        offset += take;
        if (offset < len) {
            for (usize j = 16; j > 0; --j) {
                usize index = j - 1;
                counter[index] = static_cast<u8>(counter[index] + 1u);
                if (counter[index] != 0) {
                    break;
                }
            }
        }
    }
    CryptoSecureZero(counter, sizeof(counter));
    CryptoSecureZero(keystream, sizeof(keystream));
    return true;
}

inline bool Aes128CtrXor(const Aes128& aes, const u8* counterBlock,
                         const u8* in, u8* out, usize len) noexcept {
    return AesCtrXorImpl(aes, counterBlock, in, out, len);
}

inline bool Aes256CtrXor(const Aes256& aes, const u8* counterBlock,
                         const u8* in, u8* out, usize len) noexcept {
    return AesCtrXorImpl(aes, counterBlock, in, out, len);
}

// GHASH multiplication in GF(2^128), bit-serial and table-free.
inline void AesGhashMul(u8 x[16], const u8 h[16]) noexcept {
    u64 vh = CryptoLoadBE64(h);
    u64 vl = CryptoLoadBE64(h + 8);
    u64 zh = 0;
    u64 zl = 0;
    for (usize byteIndex = 0; byteIndex < 16; ++byteIndex) {
        u32 byte = static_cast<u32>(x[byteIndex]);
        for (int bit = 7; bit >= 0; --bit) {
            u64 mask = 0ull - static_cast<u64>((byte >> bit) & 1u);
            zh ^= vh & mask;
            zl ^= vl & mask;
            u64 lsb = vl & 1ull;
            vl = (vl >> 1) | (vh << 63);
            vh >>= 1;
            vh ^= (0ull - lsb) & 0xE100000000000000ull;
        }
    }
    CryptoStoreBE64(x, zh);
    CryptoStoreBE64(x + 8, zl);
}

inline void AesGhashFeed(u8 state[16], const u8 h[16], const u8* data,
                         usize len) noexcept {
    if (len == 0) {
        return;
    }
    usize offset = 0;
    while (len - offset >= 16) {
        for (usize i = 0; i < 16; ++i) {
            state[i] = static_cast<u8>(state[i] ^ data[offset + i]);
        }
        AesGhashMul(state, h);
        offset += 16;
    }
    usize remaining = len - offset;
    if (remaining != 0) {
        for (usize i = 0; i < remaining; ++i) {
            state[i] = static_cast<u8>(state[i] ^ data[offset + i]);
        }
        AesGhashMul(state, h);
    }
}

#if FTL_CRYPTO_X86_SIMD
// GHASH operates in the polynomial basis (bit p = coefficient of x^p), which
// matches PCLMULQDQ; AesGcmToPoly bit-reverses each byte into that basis.
FTL_CRYPTO_TARGET_PCLMUL inline __m128i AesGcmToPoly(__m128i value) noexcept {
    const __m128i lowMask = _mm_set1_epi8(static_cast<char>(0x0F));
    const __m128i lut = _mm_setr_epi8(
        static_cast<char>(0x0), static_cast<char>(0x8),
        static_cast<char>(0x4), static_cast<char>(0xC),
        static_cast<char>(0x2), static_cast<char>(0xA),
        static_cast<char>(0x6), static_cast<char>(0xE),
        static_cast<char>(0x1), static_cast<char>(0x9),
        static_cast<char>(0x5), static_cast<char>(0xD),
        static_cast<char>(0x3), static_cast<char>(0xB),
        static_cast<char>(0x7), static_cast<char>(0xF));
    __m128i lo = _mm_and_si128(value, lowMask);
    __m128i hi = _mm_and_si128(_mm_srli_epi16(value, 4), lowMask);
    __m128i loRev = _mm_shuffle_epi8(lut, lo);
    __m128i hiRev = _mm_shuffle_epi8(lut, hi);
    return _mm_or_si128(_mm_slli_epi16(loRev, 4), hiRev);
}

FTL_CRYPTO_TARGET_PCLMUL inline void AesGcmMulAdd(
    __m128i a, __m128i b, __m128i& accLo, __m128i& accHi) noexcept {
    __m128i p00 = _mm_clmulepi64_si128(a, b, 0x00);
    __m128i p11 = _mm_clmulepi64_si128(a, b, 0x11);
    __m128i aMix = _mm_xor_si128(a, _mm_srli_si128(a, 8));
    __m128i bMix = _mm_xor_si128(b, _mm_srli_si128(b, 8));
    __m128i pMix = _mm_clmulepi64_si128(aMix, bMix, 0x00);
    __m128i mid = _mm_xor_si128(_mm_xor_si128(pMix, p00), p11);
    accLo = _mm_xor_si128(accLo, _mm_xor_si128(p00, _mm_slli_si128(mid, 8)));
    accHi = _mm_xor_si128(accHi, _mm_xor_si128(p11, _mm_srli_si128(mid, 8)));
}

FTL_CRYPTO_TARGET_PCLMUL inline __m128i AesGcmReduce(
    __m128i lo, __m128i hi) noexcept {
    const __m128i poly = _mm_set1_epi64x(static_cast<long long>(0x87));
    __m128i lowFold = _mm_clmulepi64_si128(hi, poly, 0x00);
    __m128i highFold = _mm_clmulepi64_si128(hi, poly, 0x11);
    __m128i carry = _mm_srli_si128(highFold, 8);
    __m128i secondFold = _mm_clmulepi64_si128(carry, poly, 0x00);
    __m128i result = _mm_xor_si128(lo, lowFold);
    result = _mm_xor_si128(result, _mm_slli_si128(highFold, 8));
    result = _mm_xor_si128(result, secondFold);
    return result;
}

FTL_CRYPTO_TARGET_PCLMUL inline __m128i AesGcmMul(
    __m128i a, __m128i b) noexcept {
    __m128i lo = _mm_setzero_si128();
    __m128i hi = _mm_setzero_si128();
    AesGcmMulAdd(a, b, lo, hi);
    return AesGcmReduce(lo, hi);
}

struct AesGcmHashPowers {
    __m128i h1;
    __m128i h2;
    __m128i h3;
    __m128i h4;
    __m128i h5;
    __m128i h6;
    __m128i h7;
    __m128i h8;
};

FTL_CRYPTO_TARGET_PCLMUL inline __m128i AesGcmGhash4Bytes(
    __m128i state, const AesGcmHashPowers* powers,
    const u8* data) noexcept {
    __m128i x0 = AesGcmToPoly(AesNiLoad128(data));
    __m128i x1 = AesGcmToPoly(AesNiLoad128(data + 16u));
    __m128i x2 = AesGcmToPoly(AesNiLoad128(data + 32u));
    __m128i x3 = AesGcmToPoly(AesNiLoad128(data + 48u));
    __m128i lo = _mm_setzero_si128();
    __m128i hi = _mm_setzero_si128();
    AesGcmMulAdd(_mm_xor_si128(state, x0), powers->h4, lo, hi);
    AesGcmMulAdd(x1, powers->h3, lo, hi);
    AesGcmMulAdd(x2, powers->h2, lo, hi);
    AesGcmMulAdd(x3, powers->h1, lo, hi);
    return AesGcmReduce(lo, hi);
}

FTL_CRYPTO_TARGET_PCLMUL inline __m128i AesGcmGhash8Bytes(
    __m128i state, const AesGcmHashPowers* powers,
    const u8* data) noexcept {
    __m128i x0 = AesGcmToPoly(AesNiLoad128(data));
    __m128i x1 = AesGcmToPoly(AesNiLoad128(data + 16u));
    __m128i x2 = AesGcmToPoly(AesNiLoad128(data + 32u));
    __m128i x3 = AesGcmToPoly(AesNiLoad128(data + 48u));
    __m128i x4 = AesGcmToPoly(AesNiLoad128(data + 64u));
    __m128i x5 = AesGcmToPoly(AesNiLoad128(data + 80u));
    __m128i x6 = AesGcmToPoly(AesNiLoad128(data + 96u));
    __m128i x7 = AesGcmToPoly(AesNiLoad128(data + 112u));
    __m128i lo = _mm_setzero_si128();
    __m128i hi = _mm_setzero_si128();
    AesGcmMulAdd(_mm_xor_si128(state, x0), powers->h8, lo, hi);
    AesGcmMulAdd(x1, powers->h7, lo, hi);
    AesGcmMulAdd(x2, powers->h6, lo, hi);
    AesGcmMulAdd(x3, powers->h5, lo, hi);
    AesGcmMulAdd(x4, powers->h4, lo, hi);
    AesGcmMulAdd(x5, powers->h3, lo, hi);
    AesGcmMulAdd(x6, powers->h2, lo, hi);
    AesGcmMulAdd(x7, powers->h1, lo, hi);
    return AesGcmReduce(lo, hi);
}

FTL_CRYPTO_TARGET_PCLMUL inline __m128i AesGcmGhashBytes(
    __m128i state, const AesGcmHashPowers* powers, const u8* data,
    usize len) noexcept {
    if (len == 0) {
        return state;
    }
    usize offset = 0;
    while (len - offset >= 128u) {
        state = AesGcmGhash8Bytes(state, powers, data + offset);
        offset += 128u;
    }
    while (len - offset >= 64u) {
        state = AesGcmGhash4Bytes(state, powers, data + offset);
        offset += 64u;
    }
    while (len - offset >= 16u) {
        __m128i block = AesGcmToPoly(AesNiLoad128(data + offset));
        state = AesGcmMul(_mm_xor_si128(state, block), powers->h1);
        offset += 16u;
    }
    if (offset < len) {
        u8 last[16];
        CryptoZero(last, sizeof(last));
        usize remaining = len - offset;
        for (usize i = 0; i < remaining; ++i) {
            last[i] = data[offset + i];
        }
        __m128i block = AesGcmToPoly(AesNiLoad128(last));
        state = AesGcmMul(_mm_xor_si128(state, block), powers->h1);
        CryptoSecureZero(last, sizeof(last));
    }
    return state;
}

FTL_CRYPTO_TARGET_AES_PCLMUL inline bool AesGcmSetupHw(
    const u8* roundKeys, u32 rounds, const u8* nonce, usize nonceLen,
    AesGcmHashPowers* powers, u8 j0[16]) noexcept {
    __m128i zero = _mm_setzero_si128();
    __m128i hBytes = AesNiEncryptVec(roundKeys, rounds, zero);
    __m128i h = AesGcmToPoly(hBytes);
    powers->h1 = h;
    powers->h2 = AesGcmMul(h, h);
    powers->h3 = AesGcmMul(powers->h2, h);
    powers->h4 = AesGcmMul(powers->h2, powers->h2);
    powers->h5 = AesGcmMul(powers->h4, h);
    powers->h6 = AesGcmMul(powers->h4, powers->h2);
    powers->h7 = AesGcmMul(powers->h4, powers->h3);
    powers->h8 = AesGcmMul(powers->h4, powers->h4);
    if (nonceLen == 12) {
        CryptoCopy(j0, nonce, 12);
        j0[12] = 0;
        j0[13] = 0;
        j0[14] = 0;
        j0[15] = 1;
        return true;
    }
    if (static_cast<u64>(nonceLen) > (0xFFFFFFFFFFFFFFFFull >> 3)) {
        return false;
    }
    __m128i state = AesGcmGhashBytes(zero, powers, nonce, nonceLen);
    u8 lengthBlock[16];
    CryptoZero(lengthBlock, sizeof(lengthBlock));
    CryptoStoreBE64(lengthBlock + 8, static_cast<u64>(nonceLen) * 8u);
    __m128i lengthPoly = AesGcmToPoly(AesNiLoad128(lengthBlock));
    state = AesGcmMul(_mm_xor_si128(state, lengthPoly), h);
    AesNiStore128(j0, AesGcmToPoly(state));
    CryptoSecureZero(lengthBlock, sizeof(lengthBlock));
    return true;
}

FTL_CRYPTO_TARGET_AESNI __attribute__((noinline)) inline void AesGcmCtrHw(
    const u8* roundKeys, u32 rounds, const u8* j0, const u8* in, u8* out,
    usize len) noexcept {
    if (len == 0) {
        return;
    }
    u64 high = CryptoLoadBE64(j0);
    u64 lowBase = CryptoLoadBE64(j0 + 8) & 0xFFFFFFFF00000000ull;
    u32 ctr = static_cast<u32>(CryptoLoadBE32(j0 + 12) + 1u);
    usize offset = 0;
    while (len - offset >= 128u) {
        __m128i c0 = AesNiMakeCounter(high, lowBase | static_cast<u64>(ctr));
        ctr = static_cast<u32>(ctr + 1u);
        __m128i c1 = AesNiMakeCounter(high, lowBase | static_cast<u64>(ctr));
        ctr = static_cast<u32>(ctr + 1u);
        __m128i c2 = AesNiMakeCounter(high, lowBase | static_cast<u64>(ctr));
        ctr = static_cast<u32>(ctr + 1u);
        __m128i c3 = AesNiMakeCounter(high, lowBase | static_cast<u64>(ctr));
        ctr = static_cast<u32>(ctr + 1u);
        __m128i c4 = AesNiMakeCounter(high, lowBase | static_cast<u64>(ctr));
        ctr = static_cast<u32>(ctr + 1u);
        __m128i c5 = AesNiMakeCounter(high, lowBase | static_cast<u64>(ctr));
        ctr = static_cast<u32>(ctr + 1u);
        __m128i c6 = AesNiMakeCounter(high, lowBase | static_cast<u64>(ctr));
        ctr = static_cast<u32>(ctr + 1u);
        __m128i c7 = AesNiMakeCounter(high, lowBase | static_cast<u64>(ctr));
        ctr = static_cast<u32>(ctr + 1u);
        __m128i key = AesNiLoad128(roundKeys);
        __m128i b0 = _mm_xor_si128(c0, key);
        __m128i b1 = _mm_xor_si128(c1, key);
        __m128i b2 = _mm_xor_si128(c2, key);
        __m128i b3 = _mm_xor_si128(c3, key);
        __m128i b4 = _mm_xor_si128(c4, key);
        __m128i b5 = _mm_xor_si128(c5, key);
        __m128i b6 = _mm_xor_si128(c6, key);
        __m128i b7 = _mm_xor_si128(c7, key);
        for (u32 round = 1; round < rounds; ++round) {
            key = AesNiLoad128(roundKeys + static_cast<usize>(round) * 16u);
            b0 = _mm_aesenc_si128(b0, key);
            b1 = _mm_aesenc_si128(b1, key);
            b2 = _mm_aesenc_si128(b2, key);
            b3 = _mm_aesenc_si128(b3, key);
            b4 = _mm_aesenc_si128(b4, key);
            b5 = _mm_aesenc_si128(b5, key);
            b6 = _mm_aesenc_si128(b6, key);
            b7 = _mm_aesenc_si128(b7, key);
        }
        key = AesNiLoad128(roundKeys + static_cast<usize>(rounds) * 16u);
        b0 = _mm_aesenclast_si128(b0, key);
        b1 = _mm_aesenclast_si128(b1, key);
        b2 = _mm_aesenclast_si128(b2, key);
        b3 = _mm_aesenclast_si128(b3, key);
        b4 = _mm_aesenclast_si128(b4, key);
        b5 = _mm_aesenclast_si128(b5, key);
        b6 = _mm_aesenclast_si128(b6, key);
        b7 = _mm_aesenclast_si128(b7, key);
        AesNiStore128(out + offset,
                      _mm_xor_si128(AesNiLoad128(in + offset), b0));
        AesNiStore128(out + offset + 16u,
                      _mm_xor_si128(AesNiLoad128(in + offset + 16u), b1));
        AesNiStore128(out + offset + 32u,
                      _mm_xor_si128(AesNiLoad128(in + offset + 32u), b2));
        AesNiStore128(out + offset + 48u,
                      _mm_xor_si128(AesNiLoad128(in + offset + 48u), b3));
        AesNiStore128(out + offset + 64u,
                      _mm_xor_si128(AesNiLoad128(in + offset + 64u), b4));
        AesNiStore128(out + offset + 80u,
                      _mm_xor_si128(AesNiLoad128(in + offset + 80u), b5));
        AesNiStore128(out + offset + 96u,
                      _mm_xor_si128(AesNiLoad128(in + offset + 96u), b6));
        AesNiStore128(out + offset + 112u,
                      _mm_xor_si128(AesNiLoad128(in + offset + 112u), b7));
        offset += 128u;
    }
    while (len - offset >= 16u) {
        __m128i counter = AesNiMakeCounter(high, lowBase | static_cast<u64>(ctr));
        ctr = static_cast<u32>(ctr + 1u);
        __m128i stream = AesNiEncryptVec(roundKeys, rounds, counter);
        AesNiStore128(out + offset,
                      _mm_xor_si128(AesNiLoad128(in + offset), stream));
        offset += 16u;
    }
    if (offset < len) {
        usize take = len - offset;
        __m128i counter = AesNiMakeCounter(high, lowBase | static_cast<u64>(ctr));
        __m128i stream = AesNiEncryptVec(roundKeys, rounds, counter);
        u8 streamBytes[16];
        AesNiStore128(streamBytes, stream);
        for (usize i = 0; i < take; ++i) {
            out[offset + i] = static_cast<u8>(in[offset + i] ^ streamBytes[i]);
        }
        CryptoSecureZero(streamBytes, sizeof(streamBytes));
    }
}

FTL_CRYPTO_TARGET_AES_PCLMUL inline void AesGcmFinishTagHw(
    const u8* roundKeys, u32 rounds, const AesGcmHashPowers* powers,
    const u8 j0[16], __m128i state, usize aadLen, usize ctLen,
    u8 tag[16]) noexcept {
    u8 lengthBlock[16];
    CryptoStoreBE64(lengthBlock, static_cast<u64>(aadLen) * 8u);
    CryptoStoreBE64(lengthBlock + 8, static_cast<u64>(ctLen) * 8u);
    __m128i lengthPoly = AesGcmToPoly(AesNiLoad128(lengthBlock));
    state = AesGcmMul(_mm_xor_si128(state, lengthPoly), powers->h1);
    u8 tagState[16];
    AesNiStore128(tagState, AesGcmToPoly(state));
    __m128i mask = AesNiEncryptVec(roundKeys, rounds, AesNiLoad128(j0));
    u8 maskBytes[16];
    AesNiStore128(maskBytes, mask);
    for (usize i = 0; i < 16; ++i) {
        tag[i] = static_cast<u8>(tagState[i] ^ maskBytes[i]);
    }
    CryptoSecureZero(lengthBlock, sizeof(lengthBlock));
    CryptoSecureZero(tagState, sizeof(tagState));
    CryptoSecureZero(maskBytes, sizeof(maskBytes));
}

FTL_CRYPTO_TARGET_AES_PCLMUL inline void AesGcmTagHwInternal(
    const u8* roundKeys, u32 rounds, const AesGcmHashPowers* powers,
    const u8 j0[16], const u8* aad, usize aadLen, const u8* ciphertext,
    usize ctLen, u8 tag[16]) noexcept {
    __m128i state = _mm_setzero_si128();
    state = AesGcmGhashBytes(state, powers, aad, aadLen);
    state = AesGcmGhashBytes(state, powers, ciphertext, ctLen);
    AesGcmFinishTagHw(roundKeys, rounds, powers, j0, state, aadLen, ctLen,
                      tag);
}

FTL_CRYPTO_TARGET_AES_PCLMUL inline void AesGcmSealCryptHw(
    const u8* roundKeys, u32 rounds, const AesGcmHashPowers* powers,
    const u8* j0, const u8* in, u8* out, usize len,
    __m128i& state) noexcept {
    u64 high = CryptoLoadBE64(j0);
    u64 lowBase = CryptoLoadBE64(j0 + 8) & 0xFFFFFFFF00000000ull;
    u32 ctr = static_cast<u32>(CryptoLoadBE32(j0 + 12) + 1u);
    usize offset = 0;
    while (len - offset >= 128u) {
        __m128i c0 = AesNiMakeCounter(high, lowBase | static_cast<u64>(ctr));
        ctr = static_cast<u32>(ctr + 1u);
        __m128i c1 = AesNiMakeCounter(high, lowBase | static_cast<u64>(ctr));
        ctr = static_cast<u32>(ctr + 1u);
        __m128i c2 = AesNiMakeCounter(high, lowBase | static_cast<u64>(ctr));
        ctr = static_cast<u32>(ctr + 1u);
        __m128i c3 = AesNiMakeCounter(high, lowBase | static_cast<u64>(ctr));
        ctr = static_cast<u32>(ctr + 1u);
        __m128i c4 = AesNiMakeCounter(high, lowBase | static_cast<u64>(ctr));
        ctr = static_cast<u32>(ctr + 1u);
        __m128i c5 = AesNiMakeCounter(high, lowBase | static_cast<u64>(ctr));
        ctr = static_cast<u32>(ctr + 1u);
        __m128i c6 = AesNiMakeCounter(high, lowBase | static_cast<u64>(ctr));
        ctr = static_cast<u32>(ctr + 1u);
        __m128i c7 = AesNiMakeCounter(high, lowBase | static_cast<u64>(ctr));
        ctr = static_cast<u32>(ctr + 1u);
        __m128i key = AesNiLoad128(roundKeys);
        __m128i b0 = _mm_xor_si128(c0, key);
        __m128i b1 = _mm_xor_si128(c1, key);
        __m128i b2 = _mm_xor_si128(c2, key);
        __m128i b3 = _mm_xor_si128(c3, key);
        __m128i b4 = _mm_xor_si128(c4, key);
        __m128i b5 = _mm_xor_si128(c5, key);
        __m128i b6 = _mm_xor_si128(c6, key);
        __m128i b7 = _mm_xor_si128(c7, key);
        for (u32 round = 1; round < rounds; ++round) {
            key = AesNiLoad128(roundKeys + static_cast<usize>(round) * 16u);
            b0 = _mm_aesenc_si128(b0, key);
            b1 = _mm_aesenc_si128(b1, key);
            b2 = _mm_aesenc_si128(b2, key);
            b3 = _mm_aesenc_si128(b3, key);
            b4 = _mm_aesenc_si128(b4, key);
            b5 = _mm_aesenc_si128(b5, key);
            b6 = _mm_aesenc_si128(b6, key);
            b7 = _mm_aesenc_si128(b7, key);
        }
        key = AesNiLoad128(roundKeys + static_cast<usize>(rounds) * 16u);
        b0 = _mm_aesenclast_si128(b0, key);
        b1 = _mm_aesenclast_si128(b1, key);
        b2 = _mm_aesenclast_si128(b2, key);
        b3 = _mm_aesenclast_si128(b3, key);
        b4 = _mm_aesenclast_si128(b4, key);
        b5 = _mm_aesenclast_si128(b5, key);
        b6 = _mm_aesenclast_si128(b6, key);
        b7 = _mm_aesenclast_si128(b7, key);
        AesNiStore128(out + offset,
                      _mm_xor_si128(AesNiLoad128(in + offset), b0));
        AesNiStore128(out + offset + 16u,
                      _mm_xor_si128(AesNiLoad128(in + offset + 16u), b1));
        AesNiStore128(out + offset + 32u,
                      _mm_xor_si128(AesNiLoad128(in + offset + 32u), b2));
        AesNiStore128(out + offset + 48u,
                      _mm_xor_si128(AesNiLoad128(in + offset + 48u), b3));
        AesNiStore128(out + offset + 64u,
                      _mm_xor_si128(AesNiLoad128(in + offset + 64u), b4));
        AesNiStore128(out + offset + 80u,
                      _mm_xor_si128(AesNiLoad128(in + offset + 80u), b5));
        AesNiStore128(out + offset + 96u,
                      _mm_xor_si128(AesNiLoad128(in + offset + 96u), b6));
        AesNiStore128(out + offset + 112u,
                      _mm_xor_si128(AesNiLoad128(in + offset + 112u), b7));
        state = AesGcmGhash8Bytes(state, powers, out + offset);
        offset += 128u;
    }
    while (len - offset >= 16u) {
        __m128i counter =
            AesNiMakeCounter(high, lowBase | static_cast<u64>(ctr));
        ctr = static_cast<u32>(ctr + 1u);
        __m128i stream = AesNiEncryptVec(roundKeys, rounds, counter);
        __m128i cipher =
            _mm_xor_si128(AesNiLoad128(in + offset), stream);
        AesNiStore128(out + offset, cipher);
        __m128i cipherPoly = AesGcmToPoly(cipher);
        state = AesGcmMul(_mm_xor_si128(state, cipherPoly), powers->h1);
        offset += 16u;
    }
    if (offset < len) {
        usize take = len - offset;
        __m128i counter =
            AesNiMakeCounter(high, lowBase | static_cast<u64>(ctr));
        __m128i stream = AesNiEncryptVec(roundKeys, rounds, counter);
        u8 streamBytes[16];
        AesNiStore128(streamBytes, stream);
        for (usize i = 0; i < take; ++i) {
            out[offset + i] = static_cast<u8>(in[offset + i] ^ streamBytes[i]);
        }
        u8 last[16];
        CryptoZero(last, sizeof(last));
        for (usize i = 0; i < take; ++i) {
            last[i] = out[offset + i];
        }
        __m128i lastPoly = AesGcmToPoly(AesNiLoad128(last));
        state = AesGcmMul(_mm_xor_si128(state, lastPoly), powers->h1);
        CryptoSecureZero(streamBytes, sizeof(streamBytes));
        CryptoSecureZero(last, sizeof(last));
    }
}

FTL_CRYPTO_TARGET_AES_PCLMUL __attribute__((noinline)) inline bool AesGcmSealHw(
    const u8* roundKeys, u32 rounds, const u8* nonce, usize nonceLen,
    const u8* aad, usize aadLen, const u8* plaintext, usize plaintextLen,
    u8* ciphertext, u8* tag) noexcept {
    AesGcmHashPowers powers;
    u8 j0[16];
    if (!AesGcmSetupHw(roundKeys, rounds, nonce, nonceLen, &powers, j0)) {
        CryptoSecureZero(&powers, sizeof(powers));
        CryptoSecureZero(j0, sizeof(j0));
        return false;
    }
    __m128i state = AesGcmGhashBytes(_mm_setzero_si128(), &powers, aad, aadLen);
    if (plaintextLen != 0) {
        AesGcmSealCryptHw(roundKeys, rounds, &powers, j0, plaintext,
                          ciphertext, plaintextLen, state);
    }
    AesGcmFinishTagHw(roundKeys, rounds, &powers, j0, state, aadLen,
                      plaintextLen, tag);
    CryptoSecureZero(&powers, sizeof(powers));
    CryptoSecureZero(j0, sizeof(j0));
    return true;
}

FTL_CRYPTO_TARGET_AES_PCLMUL __attribute__((noinline)) inline bool AesGcmOpenHw(
    const u8* roundKeys, u32 rounds, const u8* nonce, usize nonceLen,
    const u8* aad, usize aadLen, const u8* ciphertext, usize ciphertextLen,
    const u8* tag, u8* plaintext) noexcept {
    AesGcmHashPowers powers;
    u8 j0[16];
    if (!AesGcmSetupHw(roundKeys, rounds, nonce, nonceLen, &powers, j0)) {
        CryptoSecureZero(&powers, sizeof(powers));
        CryptoSecureZero(j0, sizeof(j0));
        return false;
    }
    u8 expected[16];
    AesGcmTagHwInternal(roundKeys, rounds, &powers, j0, aad, aadLen,
                        ciphertext, ciphertextLen, expected);
    bool valid = ConstantTimeEqual(expected, tag, 16);
    CryptoSecureZero(expected, sizeof(expected));
    if (!valid) {
        CryptoSecureZero(&powers, sizeof(powers));
        CryptoSecureZero(j0, sizeof(j0));
        return false;
    }
    if (ciphertextLen != 0) {
        AesGcmCtrHw(roundKeys, rounds, j0, ciphertext, plaintext,
                    ciphertextLen);
    }
    CryptoSecureZero(&powers, sizeof(powers));
    CryptoSecureZero(j0, sizeof(j0));
    return true;
}
#endif

inline bool AesGcmPrepare(const AesCore& core, const u8* nonce, usize nonceLen,
                          u8 h[16], u8 j0[16]) noexcept {
    static constexpr u8 kZero[16] = {0};
    if (!core.EncryptBlock(kZero, h)) {
        return false;
    }
    if (nonceLen == 12) {
        CryptoCopy(j0, nonce, 12);
        j0[12] = 0;
        j0[13] = 0;
        j0[14] = 0;
        j0[15] = 1;
        return true;
    }
    if (static_cast<u64>(nonceLen) > (0xFFFFFFFFFFFFFFFFull >> 3)) {
        return false;
    }
    u8 state[16];
    CryptoZero(state, sizeof(state));
    AesGhashFeed(state, h, nonce, nonceLen);
    u8 lengthBlock[16];
    CryptoZero(lengthBlock, sizeof(lengthBlock));
    CryptoStoreBE64(lengthBlock + 8, static_cast<u64>(nonceLen) * 8u);
    for (usize i = 0; i < 16; ++i) {
        state[i] = static_cast<u8>(state[i] ^ lengthBlock[i]);
    }
    AesGhashMul(state, h);
    CryptoCopy(j0, state, 16);
    CryptoSecureZero(state, sizeof(state));
    CryptoSecureZero(lengthBlock, sizeof(lengthBlock));
    return true;
}

inline bool AesGcmCrypt(const AesCore& core, const u8 j0[16], const u8* in,
                        u8* out, usize len) noexcept {
    if (len == 0) {
        return true;
    }
    if (in == nullptr || out == nullptr) {
        return false;
    }
    u8 counter[16];
    CryptoCopy(counter, j0, 16);
    u32 ctr = CryptoLoadBE32(counter + 12);
    ctr = static_cast<u32>(ctr + 1u);
    CryptoStoreBE32(counter + 12, ctr);
    u8 keystream[16];
    usize offset = 0;
    while (offset < len) {
        if (!core.EncryptBlock(counter, keystream)) {
            CryptoSecureZero(counter, sizeof(counter));
            CryptoSecureZero(keystream, sizeof(keystream));
            return false;
        }
        usize remaining = len - offset;
        usize take = remaining < 16 ? remaining : 16;
        for (usize i = 0; i < take; ++i) {
            out[offset + i] = static_cast<u8>(in[offset + i] ^ keystream[i]);
        }
        offset += take;
        if (offset < len) {
            ctr = static_cast<u32>(ctr + 1u);
            CryptoStoreBE32(counter + 12, ctr);
        }
    }
    CryptoSecureZero(counter, sizeof(counter));
    CryptoSecureZero(keystream, sizeof(keystream));
    return true;
}

inline bool AesGcmTag(const AesCore& core, const u8 h[16], const u8 j0[16],
                      const u8* aad, usize aadLen, const u8* ciphertext,
                      usize ctLen, u8 tag[16]) noexcept {
    u8 state[16];
    CryptoZero(state, sizeof(state));
    AesGhashFeed(state, h, aad, aadLen);
    AesGhashFeed(state, h, ciphertext, ctLen);
    u8 lengthBlock[16];
    CryptoStoreBE64(lengthBlock, static_cast<u64>(aadLen) * 8u);
    CryptoStoreBE64(lengthBlock + 8, static_cast<u64>(ctLen) * 8u);
    for (usize i = 0; i < 16; ++i) {
        state[i] = static_cast<u8>(state[i] ^ lengthBlock[i]);
    }
    AesGhashMul(state, h);
    u8 mask[16];
    if (!core.EncryptBlock(j0, mask)) {
        CryptoSecureZero(state, sizeof(state));
        CryptoSecureZero(lengthBlock, sizeof(lengthBlock));
        CryptoSecureZero(mask, sizeof(mask));
        return false;
    }
    for (usize i = 0; i < 16; ++i) {
        tag[i] = static_cast<u8>(state[i] ^ mask[i]);
    }
    CryptoSecureZero(state, sizeof(state));
    CryptoSecureZero(lengthBlock, sizeof(lengthBlock));
    CryptoSecureZero(mask, sizeof(mask));
    return true;
}

inline bool AesGcmValidateLengths(usize aadLen, usize ctLen) noexcept {
    if (static_cast<u64>(aadLen) > (0xFFFFFFFFFFFFFFFFull >> 3) ||
        static_cast<u64>(ctLen) > (0xFFFFFFFFFFFFFFFFull >> 3)) {
        return false;
    }
    u64 blocks = static_cast<u64>(ctLen / 16);
    if (ctLen % 16 != 0) {
        ++blocks;
    }
    return blocks <= 0xFFFFFFFEull;
}

inline bool AesGcmSealImpl(const AesCore& core, const u8* nonce, usize nonceLen,
                           const u8* aad, usize aadLen, const u8* plaintext,
                           usize plaintextLen, u8* ciphertext,
                           u8* tag) noexcept {
    if (!core.IsInitialized() || nonce == nullptr || nonceLen == 0 ||
        tag == nullptr) {
        return false;
    }
    if ((aadLen != 0 && aad == nullptr) ||
        (plaintextLen != 0 &&
         (plaintext == nullptr || ciphertext == nullptr))) {
        return false;
    }
    if (!AesGcmValidateLengths(aadLen, plaintextLen)) {
        return false;
    }
#if FTL_CRYPTO_X86_SIMD
    if (CryptoHasAesPclmul()) {
        return AesGcmSealHw(core.RoundKeysData(), core.RoundCount(), nonce,
                            nonceLen, aad, aadLen, plaintext, plaintextLen,
                            ciphertext, tag);
    }
#endif
    u8 h[16];
    u8 j0[16];
    u8 state[16];
    u8 lengthBlock[16];
    u8 mask[16];
    CryptoZero(state, sizeof(state));
    CryptoZero(lengthBlock, sizeof(lengthBlock));
    CryptoZero(mask, sizeof(mask));
    bool ok = AesGcmPrepare(core, nonce, nonceLen, h, j0);
    if (ok) {
        AesGhashFeed(state, h, aad, aadLen);
    }
    if (ok && plaintextLen != 0) {
        ok = AesGcmCrypt(core, j0, plaintext, ciphertext, plaintextLen);
    }
    if (ok) {
        AesGhashFeed(state, h, ciphertext, plaintextLen);
        CryptoStoreBE64(lengthBlock, static_cast<u64>(aadLen) * 8u);
        CryptoStoreBE64(lengthBlock + 8, static_cast<u64>(plaintextLen) * 8u);
        for (usize i = 0; i < 16; ++i) {
            state[i] = static_cast<u8>(state[i] ^ lengthBlock[i]);
        }
        AesGhashMul(state, h);
        if (!core.EncryptBlock(j0, mask)) {
            ok = false;
        } else {
            for (usize i = 0; i < 16; ++i) {
                tag[i] = static_cast<u8>(state[i] ^ mask[i]);
            }
        }
    }
    CryptoSecureZero(state, sizeof(state));
    CryptoSecureZero(lengthBlock, sizeof(lengthBlock));
    CryptoSecureZero(mask, sizeof(mask));
    CryptoSecureZero(h, sizeof(h));
    CryptoSecureZero(j0, sizeof(j0));
    return ok;
}

inline bool AesGcmOpenImpl(const AesCore& core, const u8* nonce, usize nonceLen,
                           const u8* aad, usize aadLen, const u8* ciphertext,
                           usize ciphertextLen, const u8* tag,
                           u8* plaintext) noexcept {
    if (!core.IsInitialized() || nonce == nullptr || nonceLen == 0 ||
        tag == nullptr) {
        return false;
    }
    if ((aadLen != 0 && aad == nullptr) ||
        (ciphertextLen != 0 &&
         (ciphertext == nullptr || plaintext == nullptr))) {
        return false;
    }
    if (!AesGcmValidateLengths(aadLen, ciphertextLen)) {
        return false;
    }
#if FTL_CRYPTO_X86_SIMD
    if (CryptoHasAesPclmul()) {
        return AesGcmOpenHw(core.RoundKeysData(), core.RoundCount(), nonce,
                            nonceLen, aad, aadLen, ciphertext, ciphertextLen,
                            tag, plaintext);
    }
#endif
    u8 h[16];
    u8 j0[16];
    bool ok = AesGcmPrepare(core, nonce, nonceLen, h, j0);
    u8 expected[16];
    if (ok) {
        ok = AesGcmTag(core, h, j0, aad, aadLen, ciphertext, ciphertextLen,
                       expected);
    }
    bool valid = ok && ConstantTimeEqual(expected, tag, 16);
    CryptoSecureZero(expected, sizeof(expected));
    if (valid && ciphertextLen != 0) {
        ok = AesGcmCrypt(core, j0, ciphertext, plaintext, ciphertextLen);
    } else if (!valid) {
        ok = false;
    }
    CryptoSecureZero(h, sizeof(h));
    CryptoSecureZero(j0, sizeof(j0));
    return ok;
}

} // namespace detail

inline bool Aes128CtrXor(const Aes128& aes, const u8* counterBlock,
                         const u8* in, u8* out, usize len) noexcept {
    return detail::AesCtrXorImpl(aes, counterBlock, in, out, len);
}

inline bool Aes256CtrXor(const Aes256& aes, const u8* counterBlock,
                         const u8* in, u8* out, usize len) noexcept {
    return detail::AesCtrXorImpl(aes, counterBlock, in, out, len);
}

inline bool Aes128Ctr(const Aes128& aes, const u8* counterBlock, const u8* in,
                      u8* out, usize len) noexcept {
    return Aes128CtrXor(aes, counterBlock, in, out, len);
}

inline bool Aes256Ctr(const Aes256& aes, const u8* counterBlock, const u8* in,
                      u8* out, usize len) noexcept {
    return Aes256CtrXor(aes, counterBlock, in, out, len);
}

// AES-GCM uses full 16-byte tags; Seal/Open support exact in-place buffers
// (in == out) or disjoint buffers, but not partial overlap.
class AesGcm {
public:
    static constexpr usize kBlockSize = 16;
    static constexpr usize kTagSize = 16;

    AesGcm() noexcept : core_() {}
    ~AesGcm() noexcept { Zeroize(); }
    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }

    bool Init(const void* key, usize keyLen) noexcept {
        return core_.Init(key, keyLen);
    }
    bool IsInitialized() const noexcept { return core_.IsInitialized(); }

    bool Seal(const u8* nonce, usize nonceLen, const u8* aad, usize aadLen,
              const u8* plaintext, usize plaintextLen, u8* ciphertext,
              u8* tag) const noexcept {
        return detail::AesGcmSealImpl(core_, nonce, nonceLen, aad, aadLen,
                                      plaintext, plaintextLen, ciphertext,
                                      tag);
    }

    bool Open(const u8* nonce, usize nonceLen, const u8* aad, usize aadLen,
              const u8* ciphertext, usize ciphertextLen, const u8* tag,
              u8* plaintext) const noexcept {
        return detail::AesGcmOpenImpl(core_, nonce, nonceLen, aad, aadLen,
                                      ciphertext, ciphertextLen, tag,
                                      plaintext);
    }

private:
    detail::AesCore core_;
};

class Aes128Gcm {
public:
    static constexpr usize kKeySize = 16;
    static constexpr usize kTagSize = 16;

    Aes128Gcm() noexcept : core_() {}
    ~Aes128Gcm() noexcept { Zeroize(); }
    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }

    bool Init(const void* key, usize keyLen) noexcept {
        if (keyLen != kKeySize) {
            core_.Reset();
            return false;
        }
        return core_.Init(key, keyLen);
    }
    bool Init(const void* key) noexcept { return Init(key, kKeySize); }
    bool IsInitialized() const noexcept { return core_.IsInitialized(); }

    bool Seal(const u8* nonce, usize nonceLen, const u8* aad, usize aadLen,
              const u8* plaintext, usize plaintextLen, u8* ciphertext,
              u8* tag) const noexcept {
        return detail::AesGcmSealImpl(core_, nonce, nonceLen, aad, aadLen,
                                      plaintext, plaintextLen, ciphertext,
                                      tag);
    }

    bool Open(const u8* nonce, usize nonceLen, const u8* aad, usize aadLen,
              const u8* ciphertext, usize ciphertextLen, const u8* tag,
              u8* plaintext) const noexcept {
        return detail::AesGcmOpenImpl(core_, nonce, nonceLen, aad, aadLen,
                                      ciphertext, ciphertextLen, tag,
                                      plaintext);
    }

private:
    detail::AesCore core_;
};

class Aes256Gcm {
public:
    static constexpr usize kKeySize = 32;
    static constexpr usize kTagSize = 16;

    Aes256Gcm() noexcept : core_() {}
    ~Aes256Gcm() noexcept { Zeroize(); }
    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }

    bool Init(const void* key, usize keyLen) noexcept {
        if (keyLen != kKeySize) {
            core_.Reset();
            return false;
        }
        return core_.Init(key, keyLen);
    }
    bool Init(const void* key) noexcept { return Init(key, kKeySize); }
    bool IsInitialized() const noexcept { return core_.IsInitialized(); }

    bool Seal(const u8* nonce, usize nonceLen, const u8* aad, usize aadLen,
              const u8* plaintext, usize plaintextLen, u8* ciphertext,
              u8* tag) const noexcept {
        return detail::AesGcmSealImpl(core_, nonce, nonceLen, aad, aadLen,
                                      plaintext, plaintextLen, ciphertext,
                                      tag);
    }

    bool Open(const u8* nonce, usize nonceLen, const u8* aad, usize aadLen,
              const u8* ciphertext, usize ciphertextLen, const u8* tag,
              u8* plaintext) const noexcept {
        return detail::AesGcmOpenImpl(core_, nonce, nonceLen, aad, aadLen,
                                      ciphertext, ciphertextLen, tag,
                                      plaintext);
    }

private:
    detail::AesCore core_;
};

} // namespace ftl::sf
