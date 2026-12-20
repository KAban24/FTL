#pragma once

// HChaCha20, XChaCha20 stream and XChaCha20-Poly1305 AEAD
// (draft-irtf-cfrg-xchacha, built on RFC 8439 ChaCha20-Poly1305).
// HChaCha20, XChaCha20 и XChaCha20-Poly1305; 192-битный nonce.
// Internal keys and state are wiped on destruction and by Zeroize();
// caller-owned key buffers are not modified or wiped.

#include "chacha20.hpp"

namespace ftl::sf {

inline bool HChaCha20(const void* key, const void* nonce16, u8* out32) noexcept {
    if (key == nullptr || nonce16 == nullptr || out32 == nullptr) {
        return false;
    }
    const u8* k = static_cast<const u8*>(key);
    const u8* n = static_cast<const u8*>(nonce16);
    u32 state[16];
    state[0] = 0x61707865u;
    state[1] = 0x3320646eu;
    state[2] = 0x79622d32u;
    state[3] = 0x6b206574u;
    for (usize i = 0; i < 8; ++i) {
        state[4 + i] = detail::CryptoLoadLE32(k + i * 4);
    }
    for (usize i = 0; i < 4; ++i) {
        state[12 + i] = detail::CryptoLoadLE32(n + i * 4);
    }
    for (usize round = 0; round < 10; ++round) {
        detail::ChaChaQuarterRound(state[0], state[4], state[8], state[12]);
        detail::ChaChaQuarterRound(state[1], state[5], state[9], state[13]);
        detail::ChaChaQuarterRound(state[2], state[6], state[10], state[14]);
        detail::ChaChaQuarterRound(state[3], state[7], state[11], state[15]);
        detail::ChaChaQuarterRound(state[0], state[5], state[10], state[15]);
        detail::ChaChaQuarterRound(state[1], state[6], state[11], state[12]);
        detail::ChaChaQuarterRound(state[2], state[7], state[8], state[13]);
        detail::ChaChaQuarterRound(state[3], state[4], state[9], state[14]);
    }
    for (usize i = 0; i < 4; ++i) {
        detail::CryptoStoreLE32(out32 + i * 4, state[i]);
        detail::CryptoStoreLE32(out32 + 16 + i * 4, state[12 + i]);
    }
    detail::CryptoSecureZero(state, sizeof(state));
    return true;
}

inline void XChaCha20DeriveNonce(const u8* nonce24, u8* nonce12) noexcept {
    nonce12[0] = 0;
    nonce12[1] = 0;
    nonce12[2] = 0;
    nonce12[3] = 0;
    detail::CryptoCopy(nonce12 + 4, nonce24 + 16, 8);
}

inline bool XChaCha20Block(const void* key, const void* nonce24, u32 counter,
                           u8* out64) noexcept {
    if (key == nullptr || nonce24 == nullptr || out64 == nullptr) {
        return false;
    }
    const u8* k = static_cast<const u8*>(key);
    const u8* n = static_cast<const u8*>(nonce24);
    u8 subkey[32];
    u8 nonce12[12];
    if (!HChaCha20(k, n, subkey)) {
        return false;
    }
    XChaCha20DeriveNonce(n, nonce12);
    bool ok = ChaCha20Block(subkey, counter, nonce12, out64);
    detail::CryptoSecureZero(subkey, sizeof(subkey));
    return ok;
}

inline bool XChaCha20Xor(const void* key, const void* nonce24, u32 counter,
                         const u8* in, u8* out, usize len) noexcept {
    if (key == nullptr || nonce24 == nullptr) {
        return false;
    }
    if (len == 0) {
        return true;
    }
    if (in == nullptr || out == nullptr) {
        return false;
    }
    const u8* k = static_cast<const u8*>(key);
    const u8* n = static_cast<const u8*>(nonce24);
    u8 subkey[32];
    u8 nonce12[12];
    if (!HChaCha20(k, n, subkey)) {
        return false;
    }
    XChaCha20DeriveNonce(n, nonce12);
    bool ok = ChaCha20Xor(subkey, counter, nonce12, in, out, len);
    detail::CryptoSecureZero(subkey, sizeof(subkey));
    return ok;
}

class XChaCha20 {
public:
    static constexpr usize kKeySize = 32;
    static constexpr usize kNonceSize = 24;
    static constexpr usize kBlockSize = 64;

    XChaCha20() noexcept : inner_(), initialized_(false) {}
    ~XChaCha20() noexcept { Zeroize(); }

    bool Init(const void* key, const void* nonce,
              u32 counter = 0) noexcept {
        Zeroize();
        initialized_ = false;
        if (key == nullptr || nonce == nullptr) {
            return false;
        }
        const u8* k = static_cast<const u8*>(key);
        const u8* n = static_cast<const u8*>(nonce);
        u8 subkey[32];
        u8 nonce12[12];
        if (!HChaCha20(k, n, subkey)) {
            return false;
        }
        XChaCha20DeriveNonce(n, nonce12);
        bool ok = inner_.Init(subkey, nonce12, counter);
        detail::CryptoSecureZero(subkey, sizeof(subkey));
        initialized_ = ok;
        return ok;
    }

    bool SetCounter(u32 counter) noexcept {
        return initialized_ && inner_.SetCounter(counter);
    }

    bool Seek(u64 blockIndex) noexcept {
        return initialized_ && inner_.Seek(blockIndex);
    }

    u32 Counter() const noexcept { return inner_.Counter(); }

    bool Block(u8* out) noexcept {
        return initialized_ && inner_.Block(out);
    }

    bool Xor(const u8* in, u8* out, usize len) noexcept {
        return initialized_ && inner_.Xor(in, out, len);
    }

    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }

    bool IsInitialized() const noexcept { return initialized_; }

private:
    ChaCha20 inner_;
    bool initialized_;
};

class XChaCha20Poly1305 {
public:
    static constexpr usize kKeySize = 32;
    static constexpr usize kNonceSize = 24;
    static constexpr usize kTagSize = 16;

    XChaCha20Poly1305() noexcept : key_{}, initialized_(false) {}
    ~XChaCha20Poly1305() noexcept { Zeroize(); }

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
        if (!initialized_ || nonce == nullptr || tag == nullptr) {
            return false;
        }
        u8 subkey[32];
        u8 nonce12[12];
        if (!HChaCha20(key_, nonce, subkey)) {
            return false;
        }
        XChaCha20DeriveNonce(nonce, nonce12);
        ChaCha20Poly1305 aead;
        bool ok = aead.Init(subkey, sizeof(subkey)) &&
                  aead.Seal(nonce12, aad, aadLen, plaintext, plaintextLen,
                            ciphertext, tag);
        aead.Zeroize();
        detail::CryptoSecureZero(subkey, sizeof(subkey));
        return ok;
    }

    bool Open(const u8* nonce, const u8* aad, usize aadLen,
              const u8* ciphertext, usize ciphertextLen, const u8* tag,
              u8* plaintext) const noexcept {
        if (!initialized_ || nonce == nullptr || tag == nullptr) {
            return false;
        }
        u8 subkey[32];
        u8 nonce12[12];
        if (!HChaCha20(key_, nonce, subkey)) {
            return false;
        }
        XChaCha20DeriveNonce(nonce, nonce12);
        ChaCha20Poly1305 aead;
        bool ok = aead.Init(subkey, sizeof(subkey)) &&
                  aead.Open(nonce12, aad, aadLen, ciphertext, ciphertextLen,
                            tag, plaintext);
        aead.Zeroize();
        detail::CryptoSecureZero(subkey, sizeof(subkey));
        return ok;
    }

    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }

    static bool SealWithKey(const void* key, usize keyLen, const u8* nonce,
                            const u8* aad, usize aadLen, const u8* plaintext,
                            usize plaintextLen, u8* ciphertext,
                            u8* tag) noexcept {
        XChaCha20Poly1305 aead;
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
        XChaCha20Poly1305 aead;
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

inline bool XChaCha20Poly1305Seal(const void* key, usize keyLen,
                                  const u8* nonce, const u8* aad, usize aadLen,
                                  const u8* plaintext, usize plaintextLen,
                                  u8* ciphertext, u8* tag) noexcept {
    return XChaCha20Poly1305::SealWithKey(key, keyLen, nonce, aad, aadLen,
                                          plaintext, plaintextLen, ciphertext,
                                          tag);
}

inline bool XChaCha20Poly1305Open(const void* key, usize keyLen,
                                  const u8* nonce, const u8* aad, usize aadLen,
                                  const u8* ciphertext, usize ciphertextLen,
                                  const u8* tag, u8* plaintext) noexcept {
    return XChaCha20Poly1305::OpenWithKey(key, keyLen, nonce, aad, aadLen,
                                          ciphertext, ciphertextLen, tag,
                                          plaintext);
}

} // namespace ftl::sf
