#pragma once

// AES-128/AES-256 block cipher, CTR mode and AES-GCM AEAD (FIPS 197, SP 800-38D).
// AES-128/AES-256, CTR и AES-GCM.
//
// Table-free software path uses exponentiation in GF(2^8) instead of S-box
// tables (no formal side-channel audit is claimed). On x86/x86_64 with AES-NI
// the hardware path is selected at runtime; define
// SF_CRYPTO_FORCE_SOFTWARE_AES=1 to force the software path. AES-NI local
// vector temporaries are not register-scrub guaranteed; only the key schedule
// held in memory is wiped by the owning object.

#include "crypto_detail.hpp"
#include "sha256.hpp"

#if !defined(SF_CRYPTO_FORCE_SOFTWARE_AES) && \
    (defined(__x86_64__) || defined(__i386__)) && \
    (defined(__GNUC__) || defined(__clang__))
#  define SF_CRYPTO_HAVE_AESNI 1
#  include <emmintrin.h>
#  include <wmmintrin.h>
#endif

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

#if defined(SF_CRYPTO_HAVE_AESNI)
// Local __m128i temporaries are not scrubbed: assignments of zero are dead
// stores optimized out and no architectural register-clear is assumed.
__attribute__((target("aes,sse2")))
inline void AesNiEncryptBlock(const u8* roundKeys, u32 rounds, const u8* in,
                              u8* out) noexcept {
    __m128i m;
    __builtin_memcpy(&m, in, 16);
    __m128i k;
    __builtin_memcpy(&k, roundKeys, 16);
    m = _mm_xor_si128(m, k);
    for (u32 round = 1; round < rounds; ++round) {
        __builtin_memcpy(&k, roundKeys + static_cast<usize>(round) * 16u, 16);
        m = _mm_aesenc_si128(m, k);
    }
    __builtin_memcpy(&k, roundKeys + static_cast<usize>(rounds) * 16u, 16);
    m = _mm_aesenclast_si128(m, k);
    __builtin_memcpy(out, &m, 16);
}

__attribute__((target("aes,sse2")))
inline void AesNiDecryptBlock(const u8* roundKeys, u32 rounds, const u8* in,
                              u8* out) noexcept {
    __m128i m;
    __builtin_memcpy(&m, in, 16);
    __m128i k;
    __builtin_memcpy(&k, roundKeys + static_cast<usize>(rounds) * 16u, 16);
    m = _mm_xor_si128(m, k);
    for (u32 round = rounds - 1; round >= 1; --round) {
        __builtin_memcpy(&k, roundKeys + static_cast<usize>(round) * 16u, 16);
        k = _mm_aesimc_si128(k);
        m = _mm_aesdec_si128(m, k);
    }
    __builtin_memcpy(&k, roundKeys, 16);
    m = _mm_aesdeclast_si128(m, k);
    __builtin_memcpy(out, &m, 16);
}
#endif

inline bool AesNiAvailable() noexcept {
#if defined(SF_CRYPTO_HAVE_AESNI)
    return __builtin_cpu_supports("aes") != 0;
#else
    return false;
#endif
}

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

    bool EncryptBlock(const u8* in, u8* out) const noexcept {
        if (!initialized_ || in == nullptr || out == nullptr) {
            return false;
        }
#if defined(SF_CRYPTO_HAVE_AESNI)
        if (AesNiAvailable()) {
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
#if defined(SF_CRYPTO_HAVE_AESNI)
        if (AesNiAvailable()) {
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
    detail::AesCore core_;
};

namespace detail {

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
    u8 counter[16];
    CryptoCopy(counter, counterBlock, 16);
    u8 keystream[16];
    usize offset = 0;
    while (offset < len) {
        if (!aes.EncryptBlock(counter, keystream)) {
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
    u8 h[16];
    u8 j0[16];
    bool ok = AesGcmPrepare(core, nonce, nonceLen, h, j0);
    if (ok && plaintextLen != 0) {
        ok = AesGcmCrypt(core, j0, plaintext, ciphertext, plaintextLen);
    }
    if (ok) {
        ok = AesGcmTag(core, h, j0, aad, aadLen, ciphertext, plaintextLen,
                       tag);
    }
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

#if defined(SF_CRYPTO_HAVE_AESNI)
#  undef SF_CRYPTO_HAVE_AESNI
#endif
