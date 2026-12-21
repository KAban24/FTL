#pragma once

// AES-SIV deterministic authenticated encryption (RFC 5297): AES-CMAC/S2V
// plus AES-CTR, nonce-misuse resistant. Supports 256-, 384- and 512-bit keys.
// AES-SIV (RFC 5297): детерминированное AEAD на AES-CMAC/S2V и AES-CTR.
// Internal keys and state are wiped on destruction and by Zeroize();
// caller-owned key buffers are not modified or wiped.

#include "aes.hpp"
#include "sha256.hpp"

namespace ftl::sf {

struct AesSivAd {
    const u8* data;
    usize length;
};

namespace detail {

#if FTL_CRYPTO_X86_SIMD
FTL_CRYPTO_TARGET_AESNI __attribute__((noinline)) inline void AesSivCmacAbsorbHw(
    const u8* roundKeys, u32 rounds, const u8* blocks, usize blockCount,
    u8 state[16]) noexcept {
    __m128i current = AesNiLoad128(state);
    for (usize i = 0; i < blockCount; ++i) {
        __m128i block = AesNiLoad128(blocks + i * 16u);
        current = AesNiEncryptVec(roundKeys, rounds,
                                  _mm_xor_si128(current, block));
    }
    AesNiStore128(state, current);
}
#endif

// AES block for 128/192/256-bit keys (RFC 5297 allows all three).
class AesSivAes {
public:
    AesSivAes() noexcept : roundKeys_{}, rounds_(0), initialized_(false) {}
    ~AesSivAes() noexcept { Zeroize(); }

    bool Init(const u8* key, usize keyLen) noexcept {
        Zeroize();
        initialized_ = false;
        if (key == nullptr || (keyLen != 16 && keyLen != 24 && keyLen != 32)) {
            return false;
        }
        AesExpandKey(key, keyLen, roundKeys_, rounds_);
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

    // Absorbs full 16-byte blocks into a CBC chain: state = AES(state ^ block).
    bool CmacAbsorb(const u8* blocks, usize blockCount,
                    u8 state[16]) const noexcept {
        if (!initialized_ || state == nullptr ||
            (blockCount != 0 && blocks == nullptr)) {
            return false;
        }
        if (blockCount == 0) {
            return true;
        }
#if FTL_CRYPTO_X86_SIMD
        if (CryptoHasAesNi()) {
            AesSivCmacAbsorbHw(roundKeys_, rounds_, blocks, blockCount, state);
            return true;
        }
#endif
        for (usize i = 0; i < blockCount; ++i) {
            const u8* block = blocks + i * 16u;
            for (usize j = 0; j < 16; ++j) {
                state[j] = static_cast<u8>(state[j] ^ block[j]);
            }
            u8 encrypted[16];
            AesEncryptBlockSw(roundKeys_, rounds_, state, encrypted);
            CryptoCopy(state, encrypted, 16);
            CryptoSecureZero(encrypted, sizeof(encrypted));
        }
        return true;
    }

    void Zeroize() noexcept { CryptoSecureZero(this, sizeof(*this)); }

private:
    alignas(16) u8 roundKeys_[240];
    u32 rounds_;
    bool initialized_;
};

inline void AesSivDbl(u8 block[16]) noexcept {
    u8 carry = static_cast<u8>(block[0] >> 7);
    for (usize i = 0; i < 15; ++i) {
        block[i] = static_cast<u8>((block[i] << 1) |
                                   static_cast<u8>(block[i + 1] >> 7));
    }
    block[15] = static_cast<u8>(block[15] << 1);
    if (carry != 0) {
        block[15] = static_cast<u8>(block[15] ^ 0x87u);
    }
}

struct AesSivCmacKeys {
    u8 k1[16];
    u8 k2[16];
};

inline bool AesSivCmacSetup(const AesSivAes& aes,
                            AesSivCmacKeys& keys) noexcept {
    static constexpr u8 kZero[16] = {0};
    u8 l[16];
    if (!aes.EncryptBlock(kZero, l)) {
        return false;
    }
    CryptoCopy(keys.k1, l, 16);
    AesSivDbl(keys.k1);
    CryptoCopy(keys.k2, keys.k1, 16);
    AesSivDbl(keys.k2);
    CryptoSecureZero(l, sizeof(l));
    return true;
}

inline bool AesSivCmac(const AesSivAes& aes, const AesSivCmacKeys& keys,
                       const u8* message, usize length,
                       u8 output[16]) noexcept {
    if (length != 0 && message == nullptr) {
        return false;
    }
    usize blocks = length / 16u + ((length % 16u) != 0 ? 1u : 0u);
    if (blocks == 0) {
        blocks = 1;
    }
    u8 state[16];
    CryptoZero(state, sizeof(state));
    usize preBlocks = blocks - 1u;
    if (preBlocks != 0 && !aes.CmacAbsorb(message, preBlocks, state)) {
        CryptoSecureZero(state, sizeof(state));
        return false;
    }
    u8 last[16];
    usize lastOffset = (blocks - 1) * 16u;
    usize remaining = length - lastOffset;
    bool complete = (length != 0) && ((length % 16u) == 0);
    if (complete) {
        CryptoCopy(last, message + lastOffset, 16);
        for (usize i = 0; i < 16; ++i) {
            last[i] = static_cast<u8>(last[i] ^ keys.k1[i]);
        }
    } else {
        CryptoZero(last, sizeof(last));
        if (remaining != 0) {
            CryptoCopy(last, message + lastOffset, remaining);
        }
        last[remaining] = 0x80u;
        for (usize i = 0; i < 16; ++i) {
            last[i] = static_cast<u8>(last[i] ^ keys.k2[i]);
        }
    }
    for (usize i = 0; i < 16; ++i) {
        state[i] = static_cast<u8>(state[i] ^ last[i]);
    }
    u8 encrypted[16];
    if (!aes.EncryptBlock(state, encrypted)) {
        CryptoSecureZero(state, sizeof(state));
        CryptoSecureZero(last, sizeof(last));
        CryptoSecureZero(encrypted, sizeof(encrypted));
        return false;
    }
    CryptoCopy(output, encrypted, 16);
    CryptoSecureZero(state, sizeof(state));
    CryptoSecureZero(last, sizeof(last));
    CryptoSecureZero(encrypted, sizeof(encrypted));
    return true;
}

// CMAC over T = last xorend D, where |last| >= 16 bytes.
inline bool AesSivCmacXorend(const AesSivAes& aes,
                             const AesSivCmacKeys& keys, const u8* lastData,
                             usize lastLen, const u8 d[16],
                             u8 output[16]) noexcept {
    usize blocks = lastLen / 16u + ((lastLen % 16u) != 0 ? 1u : 0u);
    u8 state[16];
    CryptoZero(state, sizeof(state));
    usize startBlock = 0;
    if (lastLen >= 16u) {
        startBlock = (lastLen - 16u) / 16u;
        if (startBlock != 0 &&
            !aes.CmacAbsorb(lastData, startBlock, state)) {
            CryptoSecureZero(state, sizeof(state));
            return false;
        }
    }
    for (usize blockIndex = startBlock; blockIndex < blocks; ++blockIndex) {
        u8 block[16];
        CryptoZero(block, sizeof(block));
        usize offset = blockIndex * 16u;
        usize chunk = lastLen - offset;
        if (chunk > 16) {
            chunk = 16;
        }
        CryptoCopy(block, lastData + offset, chunk);
        // XOR D into the final 16 bytes of the message, possibly spanning
        // the previous and current blocks.
        for (usize j = 0; j < chunk; ++j) {
            usize absolute = offset + j;
            if (absolute + 16u >= lastLen) {
                block[j] = static_cast<u8>(
                    block[j] ^ d[absolute - (lastLen - 16u)]);
            }
        }
        bool isLast = (blockIndex + 1 == blocks);
        if (isLast) {
            if ((lastLen % 16u) == 0) {
                for (usize i = 0; i < 16; ++i) {
                    block[i] = static_cast<u8>(block[i] ^ keys.k1[i]);
                }
            } else {
                block[chunk] = 0x80u;
                for (usize i = 0; i < 16; ++i) {
                    block[i] = static_cast<u8>(block[i] ^ keys.k2[i]);
                }
            }
        }
        for (usize i = 0; i < 16; ++i) {
            state[i] = static_cast<u8>(state[i] ^ block[i]);
        }
        u8 encrypted[16];
        if (!aes.EncryptBlock(state, encrypted)) {
            CryptoSecureZero(state, sizeof(state));
            CryptoSecureZero(block, sizeof(block));
            CryptoSecureZero(encrypted, sizeof(encrypted));
            return false;
        }
        CryptoCopy(state, encrypted, 16);
        CryptoSecureZero(block, sizeof(block));
        CryptoSecureZero(encrypted, sizeof(encrypted));
    }
    CryptoCopy(output, state, 16);
    CryptoSecureZero(state, sizeof(state));
    return true;
}

inline bool AesSivS2V(const AesSivAes& aes, const AesSivCmacKeys& keys,
                      const AesSivAd* ad, usize adCount, const u8* nonce,
                      usize nonceLen, bool hasNonce, const u8* plaintext,
                      usize plaintextLen, u8 tag[16]) noexcept {
    if (adCount > 126 || (adCount != 0 && ad == nullptr)) {
        return false;
    }
    if (hasNonce && nonceLen != 0 && nonce == nullptr) {
        return false;
    }
    if (plaintextLen != 0 && plaintext == nullptr) {
        return false;
    }
    static constexpr u8 kZero[16] = {0};
    u8 d[16];
    if (!AesSivCmac(aes, keys, kZero, 16, d)) {
        return false;
    }
    u8 componentTag[16];
    for (usize i = 0; i < adCount; ++i) {
        if (ad[i].length != 0 && ad[i].data == nullptr) {
            CryptoSecureZero(d, sizeof(d));
            CryptoSecureZero(componentTag, sizeof(componentTag));
            return false;
        }
        if (!AesSivCmac(aes, keys, ad[i].data, ad[i].length, componentTag)) {
            CryptoSecureZero(d, sizeof(d));
            CryptoSecureZero(componentTag, sizeof(componentTag));
            return false;
        }
        AesSivDbl(d);
        for (usize j = 0; j < 16; ++j) {
            d[j] = static_cast<u8>(d[j] ^ componentTag[j]);
        }
    }
    if (hasNonce) {
        if (!AesSivCmac(aes, keys, nonce, nonceLen, componentTag)) {
            CryptoSecureZero(d, sizeof(d));
            CryptoSecureZero(componentTag, sizeof(componentTag));
            return false;
        }
        AesSivDbl(d);
        for (usize j = 0; j < 16; ++j) {
            d[j] = static_cast<u8>(d[j] ^ componentTag[j]);
        }
    }
    bool ok;
    if (plaintextLen >= 16) {
        ok = AesSivCmacXorend(aes, keys, plaintext, plaintextLen, d, tag);
    } else {
        u8 t[16];
        CryptoZero(t, sizeof(t));
        if (plaintextLen != 0) {
            CryptoCopy(t, plaintext, plaintextLen);
        }
        t[plaintextLen] = 0x80u;
        AesSivDbl(d);
        for (usize j = 0; j < 16; ++j) {
            t[j] = static_cast<u8>(t[j] ^ d[j] ^ keys.k1[j]);
            // CMAC of the single 16-byte block T uses K1 below.
        }
        u8 state[16];
        CryptoZero(state, sizeof(state));
        for (usize j = 0; j < 16; ++j) {
            state[j] = static_cast<u8>(state[j] ^ t[j]);
        }
        ok = aes.EncryptBlock(state, tag);
        CryptoSecureZero(t, sizeof(t));
        CryptoSecureZero(state, sizeof(state));
    }
    CryptoSecureZero(d, sizeof(d));
    CryptoSecureZero(componentTag, sizeof(componentTag));
    return ok;
}

} // namespace detail

class AesSiv {
public:
    static constexpr usize kTagSize = 16;
    static constexpr usize kKeySize128 = 32;
    static constexpr usize kKeySize192 = 48;
    static constexpr usize kKeySize256 = 64;

    AesSiv() noexcept : cmacCore_(), ctrCore_(), initialized_(false) {}
    ~AesSiv() noexcept { Zeroize(); }

    bool Init(const void* key, usize keyLen) noexcept {
        Zeroize();
        initialized_ = false;
        if (key == nullptr || (keyLen != 32 && keyLen != 48 && keyLen != 64)) {
            return false;
        }
        const u8* k = static_cast<const u8*>(key);
        usize half = keyLen / 2;
        bool ok = cmacCore_.Init(k, half) && ctrCore_.Init(k + half, half);
        if (!ok) {
            Zeroize();
        }
        initialized_ = ok;
        return ok;
    }

    bool IsInitialized() const noexcept { return initialized_; }

    bool Seal(const AesSivAd* ad, usize adCount, const u8* plaintext,
              usize plaintextLen, u8 tagOut[kTagSize],
              u8* ciphertextOut) const noexcept {
        return SealInternal(ad, adCount, nullptr, 0, false, plaintext,
                            plaintextLen, tagOut, ciphertextOut);
    }

    bool Open(const AesSivAd* ad, usize adCount, const u8* ciphertext,
              usize ciphertextLen, const u8* tag, u8* plaintextOut) const noexcept {
        return OpenInternal(ad, adCount, nullptr, 0, false, ciphertext,
                            ciphertextLen, tag, plaintextOut);
    }

    // Nonce-based SIV (RFC 5297 section 3): nonce is the final AD component.
    bool SealWithNonce(const u8* nonce, usize nonceLen, const AesSivAd* ad,
                       usize adCount, const u8* plaintext, usize plaintextLen,
                       u8 tagOut[kTagSize], u8* ciphertextOut) const noexcept {
        return SealInternal(ad, adCount, nonce, nonceLen, true, plaintext,
                            plaintextLen, tagOut, ciphertextOut);
    }

    bool OpenWithNonce(const u8* nonce, usize nonceLen, const AesSivAd* ad,
                       usize adCount, const u8* ciphertext,
                       usize ciphertextLen, const u8* tag,
                       u8* plaintextOut) const noexcept {
        return OpenInternal(ad, adCount, nonce, nonceLen, true, ciphertext,
                            ciphertextLen, tag, plaintextOut);
    }

    // Combined output format: tag || ciphertext.
    bool SealCombined(const AesSivAd* ad, usize adCount, const u8* plaintext,
                      usize plaintextLen, u8* out) const noexcept {
        if (out == nullptr || (plaintextLen != 0 && plaintext == nullptr)) {
            return false;
        }
        return SealInternal(ad, adCount, nullptr, 0, false, plaintext,
                            plaintextLen, out, out + kTagSize);
    }

    bool OpenCombined(const AesSivAd* ad, usize adCount, const u8* input,
                      usize inputLen, u8* plaintextOut) const noexcept {
        if (input == nullptr || inputLen < kTagSize) {
            return false;
        }
        if (inputLen == kTagSize && plaintextOut == nullptr) {
            // Empty plaintext is allowed with a null output pointer.
        } else if (plaintextOut == nullptr) {
            return false;
        }
        u8 tag[kTagSize];
        detail::CryptoCopy(tag, input, kTagSize);
        bool ok = OpenInternal(ad, adCount, nullptr, 0, false,
                               input + kTagSize, inputLen - kTagSize, tag,
                               plaintextOut);
        detail::CryptoSecureZero(tag, sizeof(tag));
        return ok;
    }

    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }

    static bool SealWithKey(const void* key, usize keyLen, const AesSivAd* ad,
                            usize adCount, const u8* plaintext,
                            usize plaintextLen, u8* tagOut,
                            u8* ciphertextOut) noexcept {
        AesSiv siv;
        if (!siv.Init(key, keyLen)) {
            return false;
        }
        bool ok = siv.Seal(ad, adCount, plaintext, plaintextLen, tagOut,
                           ciphertextOut);
        siv.Zeroize();
        return ok;
    }

    static bool OpenWithKey(const void* key, usize keyLen, const AesSivAd* ad,
                            usize adCount, const u8* ciphertext,
                            usize ciphertextLen, const u8* tag,
                            u8* plaintextOut) noexcept {
        AesSiv siv;
        if (!siv.Init(key, keyLen)) {
            return false;
        }
        bool ok = siv.Open(ad, adCount, ciphertext, ciphertextLen, tag,
                           plaintextOut);
        siv.Zeroize();
        return ok;
    }

private:
    bool SealInternal(const AesSivAd* ad, usize adCount, const u8* nonce,
                      usize nonceLen, bool hasNonce, const u8* plaintext,
                      usize plaintextLen, u8* tagOut,
                      u8* ciphertextOut) const noexcept {
        if (!initialized_ || tagOut == nullptr) {
            return false;
        }
        if (plaintextLen != 0 &&
            (plaintext == nullptr || ciphertextOut == nullptr)) {
            return false;
        }
        if (adCount != 0 && ad == nullptr) {
            return false;
        }
        detail::AesSivCmacKeys keys;
        if (!detail::AesSivCmacSetup(cmacCore_, keys)) {
            detail::CryptoSecureZero(keys.k1, sizeof(keys.k1));
            detail::CryptoSecureZero(keys.k2, sizeof(keys.k2));
            return false;
        }
        u8 v[16];
        bool ok = detail::AesSivS2V(cmacCore_, keys, ad, adCount, nonce,
                                    nonceLen, hasNonce, plaintext,
                                    plaintextLen, v);
        detail::CryptoSecureZero(keys.k1, sizeof(keys.k1));
        detail::CryptoSecureZero(keys.k2, sizeof(keys.k2));
        if (!ok) {
            detail::CryptoSecureZero(v, sizeof(v));
            return false;
        }
        u8 counter[16];
        detail::CryptoCopy(counter, v, 16);
        counter[8] = static_cast<u8>(counter[8] & 0x7Fu);
        counter[12] = static_cast<u8>(counter[12] & 0x7Fu);
        if (plaintextLen != 0) {
            ok = detail::AesCtrXorImpl(ctrCore_, counter, plaintext,
                                       ciphertextOut, plaintextLen);
        }
        detail::CryptoCopy(tagOut, v, 16);
        detail::CryptoSecureZero(v, sizeof(v));
        detail::CryptoSecureZero(counter, sizeof(counter));
        return ok;
    }

    bool OpenInternal(const AesSivAd* ad, usize adCount, const u8* nonce,
                      usize nonceLen, bool hasNonce, const u8* ciphertext,
                      usize ciphertextLen, const u8* tag,
                      u8* plaintextOut) const noexcept {
        if (!initialized_ || tag == nullptr) {
            return false;
        }
        if (ciphertextLen != 0 &&
            (ciphertext == nullptr || plaintextOut == nullptr)) {
            return false;
        }
        if (adCount != 0 && ad == nullptr) {
            return false;
        }
        u8 tagCopy[16];
        detail::CryptoCopy(tagCopy, tag, 16);
        u8 counter[16];
        detail::CryptoCopy(counter, tagCopy, 16);
        counter[8] = static_cast<u8>(counter[8] & 0x7Fu);
        counter[12] = static_cast<u8>(counter[12] & 0x7Fu);
        bool ok = true;
        if (ciphertextLen != 0) {
            ok = detail::AesCtrXorImpl(ctrCore_, counter, ciphertext,
                                       plaintextOut, ciphertextLen);
        }
        detail::CryptoSecureZero(counter, sizeof(counter));
        if (!ok) {
            if (ciphertextLen != 0 && plaintextOut != nullptr) {
                detail::CryptoSecureZero(plaintextOut, ciphertextLen);
            }
            detail::CryptoSecureZero(tagCopy, sizeof(tagCopy));
            return false;
        }
        detail::AesSivCmacKeys keys;
        if (!detail::AesSivCmacSetup(cmacCore_, keys)) {
            detail::CryptoSecureZero(keys.k1, sizeof(keys.k1));
            detail::CryptoSecureZero(keys.k2, sizeof(keys.k2));
            if (ciphertextLen != 0 && plaintextOut != nullptr) {
                detail::CryptoSecureZero(plaintextOut, ciphertextLen);
            }
            detail::CryptoSecureZero(tagCopy, sizeof(tagCopy));
            return false;
        }
        u8 expected[16];
        ok = detail::AesSivS2V(cmacCore_, keys, ad, adCount, nonce, nonceLen,
                               hasNonce, plaintextOut, ciphertextLen, expected);
        detail::CryptoSecureZero(keys.k1, sizeof(keys.k1));
        detail::CryptoSecureZero(keys.k2, sizeof(keys.k2));
        bool valid = ok && ConstantTimeEqual(expected, tagCopy, 16);
        detail::CryptoSecureZero(expected, sizeof(expected));
        detail::CryptoSecureZero(tagCopy, sizeof(tagCopy));
        if (!valid) {
            if (ciphertextLen != 0 && plaintextOut != nullptr) {
                detail::CryptoSecureZero(plaintextOut, ciphertextLen);
            }
            return false;
        }
        return true;
    }

    detail::AesSivAes cmacCore_;
    detail::AesSivAes ctrCore_;
    bool initialized_;
};

inline bool AesSivSeal(const void* key, usize keyLen, const AesSivAd* ad,
                       usize adCount, const u8* plaintext,
                       usize plaintextLen, u8* tagOut,
                       u8* ciphertextOut) noexcept {
    return AesSiv::SealWithKey(key, keyLen, ad, adCount, plaintext,
                               plaintextLen, tagOut, ciphertextOut);
}

inline bool AesSivOpen(const void* key, usize keyLen, const AesSivAd* ad,
                       usize adCount, const u8* ciphertext,
                       usize ciphertextLen, const u8* tag,
                       u8* plaintextOut) noexcept {
    return AesSiv::OpenWithKey(key, keyLen, ad, adCount, ciphertext,
                               ciphertextLen, tag, plaintextOut);
}

} // namespace ftl::sf
