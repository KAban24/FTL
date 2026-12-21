#pragma once

// Ascon AEAD and hash/XOF:
//  - Ascon-AEAD128, Ascon-Hash256, Ascon-XOF128 (NIST SP 800-232)
//  - Ascon-128 v1.2 (classic submission, big-endian byte order)
// Ascon-AEAD128/Hash256/XOF128 (SP 800-232) и классический Ascon-128 v1.2.
// Internal keys and state are wiped on destruction and by Zeroize();
// caller-owned key buffers are not modified or wiped.

#include "crypto_detail.hpp"
#include "sha256.hpp"

namespace ftl::sf {

namespace detail {

// Full-word helpers compile to single unaligned loads/stores on x86.
inline u64 AsconLoadLE8(const u8* p) noexcept {
#if defined(__BYTE_ORDER__) && defined(__ORDER_LITTLE_ENDIAN__) && \
    __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__ && \
    (defined(__GNUC__) || defined(__clang__))
    u64 value;
    __builtin_memcpy(&value, p, sizeof(value));
    return value;
#else
    return CryptoLoadLE64(p);
#endif
}

inline void AsconStoreLE8(u8* p, u64 value) noexcept {
#if defined(__BYTE_ORDER__) && defined(__ORDER_LITTLE_ENDIAN__) && \
    __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__ && \
    (defined(__GNUC__) || defined(__clang__))
    __builtin_memcpy(p, &value, sizeof(value));
#else
    CryptoStoreLE64(p, value);
#endif
}

inline u64 AsconLoadBE8(const u8* p) noexcept {
#if defined(__BYTE_ORDER__) && defined(__ORDER_LITTLE_ENDIAN__) && \
    __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__ && \
    (defined(__GNUC__) || defined(__clang__))
    u64 value;
    __builtin_memcpy(&value, p, sizeof(value));
    return static_cast<u64>(__builtin_bswap64(value));
#else
    return CryptoLoadBE64(p);
#endif
}

inline void AsconStoreBE8(u8* p, u64 value) noexcept {
#if defined(__BYTE_ORDER__) && defined(__ORDER_LITTLE_ENDIAN__) && \
    __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__ && \
    (defined(__GNUC__) || defined(__clang__))
    const u64 swapped = static_cast<u64>(__builtin_bswap64(value));
    __builtin_memcpy(p, &swapped, sizeof(swapped));
#else
    CryptoStoreBE64(p, value);
#endif
}

#if defined(__GNUC__) || defined(__clang__)
#  define FTL_ASCON_ALWAYS_INLINE __attribute__((always_inline)) inline
#else
#  define FTL_ASCON_ALWAYS_INLINE inline
#endif

FTL_ASCON_ALWAYS_INLINE void AsconRound(u64 x[5], u8 roundConstant) noexcept {
    const u64 x0 = static_cast<u64>(x[0] ^ x[4]);
    const u64 x1 = static_cast<u64>(x[1]);
    const u64 x2 = static_cast<u64>(x[2] ^ x[1] ^ roundConstant);
    const u64 x3 = static_cast<u64>(x[3]);
    const u64 x4 = static_cast<u64>(x[4] ^ x[3]);
    const u64 t0 = static_cast<u64>(x0 ^ x2 ^ (x1 & x2));
    const u64 t1 = static_cast<u64>(x1 ^ x3 ^ (x2 & x3));
    const u64 t2 = static_cast<u64>(x2 ^ x4 ^ (x3 & x4));
    const u64 t3 = static_cast<u64>(x3 ^ x0 ^ (x4 & x0));
    const u64 t4 = static_cast<u64>(x4 ^ x1 ^ (x0 & x1));
    const u64 u0 = static_cast<u64>(t0 ^ t4);
    const u64 u1 = static_cast<u64>(t1 ^ t0);
    const u64 u2 = static_cast<u64>(~t2);
    const u64 u3 = static_cast<u64>(t3 ^ t2);
    x[0] = static_cast<u64>(u0 ^ CryptoRotr64(u0, 19) ^
                            CryptoRotr64(u0, 28));
    x[1] = static_cast<u64>(u1 ^ CryptoRotr64(u1, 61) ^
                            CryptoRotr64(u1, 39));
    x[2] = static_cast<u64>(u2 ^ CryptoRotr64(u2, 1) ^
                            CryptoRotr64(u2, 6));
    x[3] = static_cast<u64>(u3 ^ CryptoRotr64(u3, 10) ^
                            CryptoRotr64(u3, 17));
    x[4] = static_cast<u64>(t4 ^ CryptoRotr64(t4, 7) ^
                            CryptoRotr64(t4, 41));
}

// Unrolled permutation rounds keep constants and rotation immediates fixed.
FTL_ASCON_ALWAYS_INLINE void AsconP12(u64 x[5]) noexcept {
    AsconRound(x, static_cast<u8>(0xf0));
    AsconRound(x, static_cast<u8>(0xe1));
    AsconRound(x, static_cast<u8>(0xd2));
    AsconRound(x, static_cast<u8>(0xc3));
    AsconRound(x, static_cast<u8>(0xb4));
    AsconRound(x, static_cast<u8>(0xa5));
    AsconRound(x, static_cast<u8>(0x96));
    AsconRound(x, static_cast<u8>(0x87));
    AsconRound(x, static_cast<u8>(0x78));
    AsconRound(x, static_cast<u8>(0x69));
    AsconRound(x, static_cast<u8>(0x5a));
    AsconRound(x, static_cast<u8>(0x4b));
}

FTL_ASCON_ALWAYS_INLINE void AsconP8(u64 x[5]) noexcept {
    AsconRound(x, static_cast<u8>(0xb4));
    AsconRound(x, static_cast<u8>(0xa5));
    AsconRound(x, static_cast<u8>(0x96));
    AsconRound(x, static_cast<u8>(0x87));
    AsconRound(x, static_cast<u8>(0x78));
    AsconRound(x, static_cast<u8>(0x69));
    AsconRound(x, static_cast<u8>(0x5a));
    AsconRound(x, static_cast<u8>(0x4b));
}

FTL_ASCON_ALWAYS_INLINE void AsconP6(u64 x[5]) noexcept {
    AsconRound(x, static_cast<u8>(0x96));
    AsconRound(x, static_cast<u8>(0x87));
    AsconRound(x, static_cast<u8>(0x78));
    AsconRound(x, static_cast<u8>(0x69));
    AsconRound(x, static_cast<u8>(0x5a));
    AsconRound(x, static_cast<u8>(0x4b));
}

#undef FTL_ASCON_ALWAYS_INLINE

inline u64 AsconLoadLE(const u8* p, usize size) noexcept {
    if (size == 8) {
        return AsconLoadLE8(p);
    }
    u64 value = 0;
    for (usize i = 0; i < size; ++i) {
        value = static_cast<u64>(value | (static_cast<u64>(p[i]) << (i * 8u)));
    }
    return value;
}

inline void AsconStoreLE(u8* p, u64 value, usize size) noexcept {
    if (size == 8) {
        AsconStoreLE8(p, value);
        return;
    }
    for (usize i = 0; i < size; ++i) {
        p[i] = static_cast<u8>(value >> (i * 8u));
    }
}

inline u64 AsconPadLE(usize bytes) noexcept {
    return static_cast<u64>(0x01ull) << (bytes * 8u);
}

inline u64 AsconClearLE(u64 value, usize bytes) noexcept {
    for (usize i = 0; i < bytes; ++i) {
        value = static_cast<u64>(value & ~(0xffull << (i * 8u)));
    }
    return value;
}

inline u64 AsconLoadBE(const u8* p, usize size) noexcept {
    if (size == 8) {
        return AsconLoadBE8(p);
    }
    u64 value = 0;
    for (usize i = 0; i < size; ++i) {
        value = static_cast<u64>(value | (static_cast<u64>(p[i])
                                          << (56u - i * 8u)));
    }
    return value;
}

inline void AsconStoreBE(u8* p, u64 value, usize size) noexcept {
    if (size == 8) {
        AsconStoreBE8(p, value);
        return;
    }
    for (usize i = 0; i < size; ++i) {
        p[i] = static_cast<u8>(value >> (56u - i * 8u));
    }
}

inline u64 AsconPadBE(usize bytes) noexcept {
    return static_cast<u64>(0x80ull) << (56u - bytes * 8u);
}

inline u64 AsconClearBE(u64 value, usize bytes) noexcept {
    for (usize i = 0; i < bytes; ++i) {
        value = static_cast<u64>(value & ~(0xffull << (56u - i * 8u)));
    }
    return value;
}

inline constexpr u64 AsconAead128Iv =
    (static_cast<u64>(1) << 0) |
    (static_cast<u64>(12) << 16) |
    (static_cast<u64>(8) << 20) |
    (static_cast<u64>(16 * 8) << 24) |
    (static_cast<u64>(16) << 40);

inline constexpr u64 AsconHash256Iv =
    (static_cast<u64>(2) << 0) |
    (static_cast<u64>(12) << 16) |
    (static_cast<u64>(12) << 20) |
    (static_cast<u64>(32 * 8) << 24) |
    (static_cast<u64>(8) << 40);

inline constexpr u64 AsconXof128Iv =
    (static_cast<u64>(3) << 0) |
    (static_cast<u64>(12) << 16) |
    (static_cast<u64>(12) << 20) |
    (static_cast<u64>(8) << 40);

inline constexpr u64 Ascon128V12Iv = 0x80400c0600000000ull;

} // namespace detail

// NIST SP 800-232 Ascon-AEAD128 (128-bit key, 128-bit nonce, 128-bit tag).
class AsconAead128 {
public:
    static constexpr usize kKeySize = 16;
    static constexpr usize kNonceSize = 16;
    static constexpr usize kTagSize = 16;
    static constexpr usize kRate = 16;

    AsconAead128() noexcept : key_{}, initialized_(false) {}
    ~AsconAead128() noexcept { Zeroize(); }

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
        if (aadLen != 0 && aad == nullptr) {
            return false;
        }
        if (plaintextLen != 0 &&
            (plaintext == nullptr || ciphertext == nullptr)) {
            return false;
        }
        u64 s[5];
        u64 k0 = detail::AsconLoadLE8(key_);
        u64 k1 = detail::AsconLoadLE8(key_ + 8);
        s[0] = detail::AsconAead128Iv;
        s[1] = k0;
        s[2] = k1;
        s[3] = detail::AsconLoadLE8(nonce);
        s[4] = detail::AsconLoadLE8(nonce + 8);
        detail::AsconP12(s);
        s[3] = static_cast<u64>(s[3] ^ k0);
        s[4] = static_cast<u64>(s[4] ^ k1);
        AbsorbHeader(s, aad, aadLen);
        const u8* pt = plaintext;
        u8* ct = ciphertext;
        usize ptRemain = plaintextLen;
        while (ptRemain >= kRate) {
            s[0] = static_cast<u64>(s[0] ^ detail::AsconLoadLE8(pt));
            s[1] = static_cast<u64>(s[1] ^ detail::AsconLoadLE8(pt + 8));
            detail::AsconStoreLE8(ct, s[0]);
            detail::AsconStoreLE8(ct + 8, s[1]);
            detail::AsconP8(s);
            pt += kRate;
            ct += kRate;
            ptRemain -= kRate;
        }
        if (ptRemain >= 8) {
            s[0] = static_cast<u64>(s[0] ^ detail::AsconLoadLE8(pt));
            s[1] = static_cast<u64>(s[1] ^ detail::AsconLoadLE(pt + 8, ptRemain - 8));
            detail::AsconStoreLE8(ct, s[0]);
            detail::AsconStoreLE(ct + 8, s[1], ptRemain - 8);
            s[1] = static_cast<u64>(s[1] ^ detail::AsconPadLE(ptRemain - 8));
        } else {
            s[0] = static_cast<u64>(s[0] ^ detail::AsconLoadLE(pt, ptRemain));
            detail::AsconStoreLE(ct, s[0], ptRemain);
            s[0] = static_cast<u64>(s[0] ^ detail::AsconPadLE(ptRemain));
        }
        s[2] = static_cast<u64>(s[2] ^ k0);
        s[3] = static_cast<u64>(s[3] ^ k1);
        detail::AsconP12(s);
        s[3] = static_cast<u64>(s[3] ^ k0);
        s[4] = static_cast<u64>(s[4] ^ k1);
        detail::AsconStoreLE8(tag, s[3]);
        detail::AsconStoreLE8(tag + 8, s[4]);
        detail::CryptoSecureZero(s, sizeof(s));
        detail::CryptoSecureZero(&k0, sizeof(k0));
        detail::CryptoSecureZero(&k1, sizeof(k1));
        return true;
    }

    bool Open(const u8* nonce, const u8* aad, usize aadLen,
              const u8* ciphertext, usize ciphertextLen, const u8* tag,
              u8* plaintext) const noexcept {
        if (!initialized_ || nonce == nullptr || tag == nullptr) {
            return false;
        }
        if (aadLen != 0 && aad == nullptr) {
            return false;
        }
        if (ciphertextLen != 0 &&
            (ciphertext == nullptr || plaintext == nullptr)) {
            return false;
        }
        u64 k0 = detail::AsconLoadLE8(key_);
        u64 k1 = detail::AsconLoadLE8(key_ + 8);
        u64 s[5];
        InitState(s, nonce, k0, k1);
        AbsorbHeader(s, aad, aadLen);
        const u8* ct = ciphertext;
        usize ctRemain = ciphertextLen;
        while (ctRemain >= kRate) {
            s[0] = detail::AsconLoadLE8(ct);
            s[1] = detail::AsconLoadLE8(ct + 8);
            detail::AsconP8(s);
            ct += kRate;
            ctRemain -= kRate;
        }
        if (ctRemain >= 8) {
            s[0] = detail::AsconLoadLE8(ct);
            s[1] = static_cast<u64>(
                detail::AsconClearLE(s[1], ctRemain - 8) |
                detail::AsconLoadLE(ct + 8, ctRemain - 8));
            s[1] = static_cast<u64>(s[1] ^ detail::AsconPadLE(ctRemain - 8));
        } else {
            s[0] = static_cast<u64>(
                detail::AsconClearLE(s[0], ctRemain) |
                detail::AsconLoadLE(ct, ctRemain));
            s[0] = static_cast<u64>(s[0] ^ detail::AsconPadLE(ctRemain));
        }
        s[2] = static_cast<u64>(s[2] ^ k0);
        s[3] = static_cast<u64>(s[3] ^ k1);
        detail::AsconP12(s);
        s[3] = static_cast<u64>(s[3] ^ k0);
        s[4] = static_cast<u64>(s[4] ^ k1);
        u8 expected[16];
        detail::AsconStoreLE8(expected, s[3]);
        detail::AsconStoreLE8(expected + 8, s[4]);
        bool valid = ConstantTimeEqual(expected, tag, kTagSize);
        detail::CryptoSecureZero(expected, sizeof(expected));
        detail::CryptoSecureZero(s, sizeof(s));
        if (!valid) {
            detail::CryptoSecureZero(&k0, sizeof(k0));
            detail::CryptoSecureZero(&k1, sizeof(k1));
            return false;
        }
        InitState(s, nonce, k0, k1);
        AbsorbHeader(s, aad, aadLen);
        ct = ciphertext;
        ctRemain = ciphertextLen;
        u8* pt = plaintext;
        while (ctRemain >= kRate) {
            u64 c0 = detail::AsconLoadLE8(ct);
            u64 c1 = detail::AsconLoadLE8(ct + 8);
            detail::AsconStoreLE8(pt, static_cast<u64>(s[0] ^ c0));
            detail::AsconStoreLE8(pt + 8, static_cast<u64>(s[1] ^ c1));
            s[0] = c0;
            s[1] = c1;
            detail::AsconP8(s);
            ct += kRate;
            pt += kRate;
            ctRemain -= kRate;
        }
        if (ctRemain >= 8) {
            u64 c0 = detail::AsconLoadLE8(ct);
            u64 c1 = detail::AsconLoadLE(ct + 8, ctRemain - 8);
            detail::AsconStoreLE8(pt, static_cast<u64>(s[0] ^ c0));
            detail::AsconStoreLE(pt + 8, static_cast<u64>(s[1] ^ c1),
                                 ctRemain - 8);
        } else {
            u64 c0 = detail::AsconLoadLE(ct, ctRemain);
            detail::AsconStoreLE(pt, static_cast<u64>(s[0] ^ c0), ctRemain);
        }
        detail::CryptoSecureZero(s, sizeof(s));
        detail::CryptoSecureZero(&k0, sizeof(k0));
        detail::CryptoSecureZero(&k1, sizeof(k1));
        return true;
    }

    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }

    static bool SealWithKey(const void* key, usize keyLen, const u8* nonce,
                            const u8* aad, usize aadLen, const u8* plaintext,
                            usize plaintextLen, u8* ciphertext,
                            u8* tag) noexcept {
        AsconAead128 aead;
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
        AsconAead128 aead;
        if (!aead.Init(key, keyLen)) {
            return false;
        }
        bool ok = aead.Open(nonce, aad, aadLen, ciphertext, ciphertextLen, tag,
                            plaintext);
        aead.Zeroize();
        return ok;
    }

private:
    void InitState(u64 s[5], const u8* nonce, u64 k0, u64 k1) const noexcept {
        s[0] = detail::AsconAead128Iv;
        s[1] = k0;
        s[2] = k1;
        s[3] = detail::AsconLoadLE8(nonce);
        s[4] = detail::AsconLoadLE8(nonce + 8);
        detail::AsconP12(s);
        s[3] = static_cast<u64>(s[3] ^ k0);
        s[4] = static_cast<u64>(s[4] ^ k1);
    }

    void AbsorbHeader(u64 s[5], const u8* aad, usize aadLen) const noexcept {
        if (aadLen != 0) {
            const u8* ad = aad;
            usize adRemain = aadLen;
            while (adRemain >= kRate) {
                s[0] = static_cast<u64>(s[0] ^ detail::AsconLoadLE8(ad));
                s[1] = static_cast<u64>(s[1] ^ detail::AsconLoadLE8(ad + 8));
                detail::AsconP8(s);
                ad += kRate;
                adRemain -= kRate;
            }
            if (adRemain >= 8) {
                s[0] = static_cast<u64>(s[0] ^ detail::AsconLoadLE8(ad));
                s[1] = static_cast<u64>(
                    s[1] ^ detail::AsconLoadLE(ad + 8, adRemain - 8) ^
                    detail::AsconPadLE(adRemain - 8));
            } else {
                s[0] = static_cast<u64>(
                    s[0] ^ detail::AsconLoadLE(ad, adRemain) ^
                    detail::AsconPadLE(adRemain));
            }
            detail::AsconP8(s);
        }
        s[4] = static_cast<u64>(s[4] ^ 0x8000000000000000ull);
    }

    u8 key_[kKeySize];
    bool initialized_;
};

// Classic Ascon-128 v1.2 (128-bit key, 128-bit nonce, 128-bit tag, rate 8).
class Ascon128 {
public:
    static constexpr usize kKeySize = 16;
    static constexpr usize kNonceSize = 16;
    static constexpr usize kTagSize = 16;
    static constexpr usize kRate = 8;

    Ascon128() noexcept : key_{}, initialized_(false) {}
    ~Ascon128() noexcept { Zeroize(); }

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
        if (aadLen != 0 && aad == nullptr) {
            return false;
        }
        if (plaintextLen != 0 &&
            (plaintext == nullptr || ciphertext == nullptr)) {
            return false;
        }
        u64 s[5];
        u64 k0 = detail::AsconLoadBE8(key_);
        u64 k1 = detail::AsconLoadBE8(key_ + 8);
        InitState(s, nonce, k0, k1);
        AbsorbHeader(s, aad, aadLen);
        const u8* pt = plaintext;
        u8* ct = ciphertext;
        usize ptRemain = plaintextLen;
        while (ptRemain >= kRate) {
            s[0] = static_cast<u64>(s[0] ^ detail::AsconLoadBE8(pt));
            detail::AsconStoreBE8(ct, s[0]);
            detail::AsconP6(s);
            pt += kRate;
            ct += kRate;
            ptRemain -= kRate;
        }
        s[0] = static_cast<u64>(s[0] ^ detail::AsconLoadBE(pt, ptRemain));
        detail::AsconStoreBE(ct, s[0], ptRemain);
        s[0] = static_cast<u64>(s[0] ^ detail::AsconPadBE(ptRemain));
        s[1] = static_cast<u64>(s[1] ^ k0);
        s[2] = static_cast<u64>(s[2] ^ k1);
        detail::AsconP12(s);
        s[3] = static_cast<u64>(s[3] ^ k0);
        s[4] = static_cast<u64>(s[4] ^ k1);
        detail::AsconStoreBE8(tag, s[3]);
        detail::AsconStoreBE8(tag + 8, s[4]);
        detail::CryptoSecureZero(s, sizeof(s));
        detail::CryptoSecureZero(&k0, sizeof(k0));
        detail::CryptoSecureZero(&k1, sizeof(k1));
        return true;
    }

    bool Open(const u8* nonce, const u8* aad, usize aadLen,
              const u8* ciphertext, usize ciphertextLen, const u8* tag,
              u8* plaintext) const noexcept {
        if (!initialized_ || nonce == nullptr || tag == nullptr) {
            return false;
        }
        if (aadLen != 0 && aad == nullptr) {
            return false;
        }
        if (ciphertextLen != 0 &&
            (ciphertext == nullptr || plaintext == nullptr)) {
            return false;
        }
        u64 k0 = detail::AsconLoadBE8(key_);
        u64 k1 = detail::AsconLoadBE8(key_ + 8);
        u64 s[5];
        InitState(s, nonce, k0, k1);
        AbsorbHeader(s, aad, aadLen);
        const u8* ct = ciphertext;
        usize ctRemain = ciphertextLen;
        while (ctRemain >= kRate) {
            s[0] = detail::AsconLoadBE8(ct);
            detail::AsconP6(s);
            ct += kRate;
            ctRemain -= kRate;
        }
        s[0] = static_cast<u64>(
            detail::AsconClearBE(s[0], ctRemain) |
            detail::AsconLoadBE(ct, ctRemain));
        s[0] = static_cast<u64>(s[0] ^ detail::AsconPadBE(ctRemain));
        s[1] = static_cast<u64>(s[1] ^ k0);
        s[2] = static_cast<u64>(s[2] ^ k1);
        detail::AsconP12(s);
        s[3] = static_cast<u64>(s[3] ^ k0);
        s[4] = static_cast<u64>(s[4] ^ k1);
        u8 expected[16];
        detail::AsconStoreBE8(expected, s[3]);
        detail::AsconStoreBE8(expected + 8, s[4]);
        bool valid = ConstantTimeEqual(expected, tag, kTagSize);
        detail::CryptoSecureZero(expected, sizeof(expected));
        detail::CryptoSecureZero(s, sizeof(s));
        if (!valid) {
            detail::CryptoSecureZero(&k0, sizeof(k0));
            detail::CryptoSecureZero(&k1, sizeof(k1));
            return false;
        }
        InitState(s, nonce, k0, k1);
        AbsorbHeader(s, aad, aadLen);
        ct = ciphertext;
        ctRemain = ciphertextLen;
        u8* pt = plaintext;
        while (ctRemain >= kRate) {
            u64 c0 = detail::AsconLoadBE8(ct);
            detail::AsconStoreBE8(pt, static_cast<u64>(s[0] ^ c0));
            s[0] = c0;
            detail::AsconP6(s);
            ct += kRate;
            pt += kRate;
            ctRemain -= kRate;
        }
        u64 c0 = detail::AsconLoadBE(ct, ctRemain);
        detail::AsconStoreBE(pt, static_cast<u64>(s[0] ^ c0), ctRemain);
        detail::CryptoSecureZero(s, sizeof(s));
        detail::CryptoSecureZero(&k0, sizeof(k0));
        detail::CryptoSecureZero(&k1, sizeof(k1));
        return true;
    }

    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }

    static bool SealWithKey(const void* key, usize keyLen, const u8* nonce,
                            const u8* aad, usize aadLen, const u8* plaintext,
                            usize plaintextLen, u8* ciphertext,
                            u8* tag) noexcept {
        Ascon128 aead;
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
        Ascon128 aead;
        if (!aead.Init(key, keyLen)) {
            return false;
        }
        bool ok = aead.Open(nonce, aad, aadLen, ciphertext, ciphertextLen, tag,
                            plaintext);
        aead.Zeroize();
        return ok;
    }

private:
    void InitState(u64 s[5], const u8* nonce, u64 k0, u64 k1) const noexcept {
        s[0] = detail::Ascon128V12Iv;
        s[1] = k0;
        s[2] = k1;
        s[3] = detail::AsconLoadBE8(nonce);
        s[4] = detail::AsconLoadBE8(nonce + 8);
        detail::AsconP12(s);
        s[3] = static_cast<u64>(s[3] ^ k0);
        s[4] = static_cast<u64>(s[4] ^ k1);
    }

    void AbsorbHeader(u64 s[5], const u8* aad, usize aadLen) const noexcept {
        if (aadLen != 0) {
            const u8* ad = aad;
            usize adRemain = aadLen;
            while (adRemain >= kRate) {
                s[0] = static_cast<u64>(s[0] ^ detail::AsconLoadBE8(ad));
                detail::AsconP6(s);
                ad += kRate;
                adRemain -= kRate;
            }
            s[0] = static_cast<u64>(
                s[0] ^ detail::AsconLoadBE(ad, adRemain) ^
                detail::AsconPadBE(adRemain));
            detail::AsconP6(s);
        }
        s[4] = static_cast<u64>(s[4] ^ 1ull);
    }

    u8 key_[kKeySize];
    bool initialized_;
};

// Ascon-Hash256 (SP 800-232), 256-bit digest, streaming absorb/squeeze.
class AsconHash256 {
public:
    static constexpr usize kDigestSize = 32;
    static constexpr usize kRate = 8;

    AsconHash256() noexcept : state_{}, pos_(0), finalized_(false) { Init(); }
    ~AsconHash256() noexcept { Zeroize(); }

    void Init() noexcept {
        for (usize i = 0; i < 5; ++i) {
            state_[i] = 0;
        }
        state_[0] = detail::AsconHash256Iv;
        detail::AsconP12(state_);
        pos_ = 0;
        finalized_ = false;
    }

    void Reset() noexcept { Init(); }

    bool Update(const void* data, usize size) noexcept {
        if (finalized_) {
            return false;
        }
        if (size == 0) {
            return true;
        }
        if (data == nullptr) {
            return false;
        }
        const u8* input = static_cast<const u8*>(data);
        if (pos_ != 0) {
            while (size != 0 && pos_ != kRate) {
                state_[0] = static_cast<u64>(
                    state_[0] ^ (static_cast<u64>(*input) << (pos_ * 8u)));
                ++input;
                --size;
                ++pos_;
            }
            if (pos_ == kRate) {
                detail::AsconP12(state_);
                pos_ = 0;
            }
        }
        while (size >= kRate) {
            state_[0] = static_cast<u64>(
                state_[0] ^ detail::AsconLoadLE8(input));
            detail::AsconP12(state_);
            input += kRate;
            size -= kRate;
        }
        while (size != 0) {
            state_[0] = static_cast<u64>(
                state_[0] ^ (static_cast<u64>(*input) << (pos_ * 8u)));
            ++input;
            --size;
            ++pos_;
        }
        return true;
    }

    bool Finalize() noexcept {
        if (finalized_) {
            return false;
        }
        state_[0] = static_cast<u64>(state_[0] ^ detail::AsconPadLE(pos_));
        detail::AsconP12(state_);
        pos_ = 0;
        finalized_ = true;
        return true;
    }

    bool Squeeze(u8* out, usize outLen) noexcept {
        if (!finalized_) {
            return false;
        }
        if (outLen == 0) {
            return true;
        }
        if (out == nullptr) {
            return false;
        }
        u8* cursor = out;
        while (outLen >= kRate && (pos_ == 0 || pos_ == kRate)) {
            if (pos_ == kRate) {
                detail::AsconP12(state_);
                pos_ = 0;
            }
            detail::AsconStoreLE8(cursor, state_[0]);
            cursor += kRate;
            outLen -= kRate;
            pos_ = kRate;
        }
        while (outLen != 0) {
            if (pos_ == kRate) {
                detail::AsconP12(state_);
                pos_ = 0;
            }
            *cursor = static_cast<u8>(state_[0] >> (pos_ * 8u));
            ++cursor;
            ++pos_;
            --outLen;
        }
        return true;
    }

    bool Final(u8* out, usize outLen) noexcept {
        return Finalize() && Squeeze(out, outLen);
    }

    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }

    static bool Compute(const void* data, usize size, u8* out) noexcept {
        if (out == nullptr) {
            return false;
        }
        AsconHash256 hash;
        if (!hash.Update(data, size)) {
            return false;
        }
        return hash.Final(out, kDigestSize);
    }

private:
    u64 state_[5];
    usize pos_;
    bool finalized_;
};

// Ascon-XOF128 (SP 800-232), arbitrary output length.
class AsconXof128 {
public:
    static constexpr usize kRate = 8;

    AsconXof128() noexcept : state_{}, pos_(0), finalized_(false) { Init(); }
    ~AsconXof128() noexcept { Zeroize(); }

    void Init() noexcept {
        for (usize i = 0; i < 5; ++i) {
            state_[i] = 0;
        }
        state_[0] = detail::AsconXof128Iv;
        detail::AsconP12(state_);
        pos_ = 0;
        finalized_ = false;
    }

    void Reset() noexcept { Init(); }

    bool Update(const void* data, usize size) noexcept {
        if (finalized_) {
            return false;
        }
        if (size == 0) {
            return true;
        }
        if (data == nullptr) {
            return false;
        }
        const u8* input = static_cast<const u8*>(data);
        if (pos_ != 0) {
            while (size != 0 && pos_ != kRate) {
                state_[0] = static_cast<u64>(
                    state_[0] ^ (static_cast<u64>(*input) << (pos_ * 8u)));
                ++input;
                --size;
                ++pos_;
            }
            if (pos_ == kRate) {
                detail::AsconP12(state_);
                pos_ = 0;
            }
        }
        while (size >= kRate) {
            state_[0] = static_cast<u64>(
                state_[0] ^ detail::AsconLoadLE8(input));
            detail::AsconP12(state_);
            input += kRate;
            size -= kRate;
        }
        while (size != 0) {
            state_[0] = static_cast<u64>(
                state_[0] ^ (static_cast<u64>(*input) << (pos_ * 8u)));
            ++input;
            --size;
            ++pos_;
        }
        return true;
    }

    bool Finalize() noexcept {
        if (finalized_) {
            return false;
        }
        state_[0] = static_cast<u64>(state_[0] ^ detail::AsconPadLE(pos_));
        detail::AsconP12(state_);
        pos_ = 0;
        finalized_ = true;
        return true;
    }

    bool Squeeze(u8* out, usize outLen) noexcept {
        if (!finalized_) {
            return false;
        }
        if (outLen == 0) {
            return true;
        }
        if (out == nullptr) {
            return false;
        }
        u8* cursor = out;
        while (outLen >= kRate && (pos_ == 0 || pos_ == kRate)) {
            if (pos_ == kRate) {
                detail::AsconP12(state_);
                pos_ = 0;
            }
            detail::AsconStoreLE8(cursor, state_[0]);
            cursor += kRate;
            outLen -= kRate;
            pos_ = kRate;
        }
        while (outLen != 0) {
            if (pos_ == kRate) {
                detail::AsconP12(state_);
                pos_ = 0;
            }
            *cursor = static_cast<u8>(state_[0] >> (pos_ * 8u));
            ++cursor;
            ++pos_;
            --outLen;
        }
        return true;
    }

    bool Final(u8* out, usize outLen) noexcept {
        return Finalize() && Squeeze(out, outLen);
    }

    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }

    static bool Compute(const void* data, usize size, u8* out,
                        usize outLen) noexcept {
        if (outLen != 0 && out == nullptr) {
            return false;
        }
        AsconXof128 xof;
        if (!xof.Update(data, size)) {
            return false;
        }
        return xof.Final(out, outLen);
    }

private:
    u64 state_[5];
    usize pos_;
    bool finalized_;
};

inline bool AsconAead128Seal(const void* key, usize keyLen, const u8* nonce,
                             const u8* aad, usize aadLen, const u8* plaintext,
                             usize plaintextLen, u8* ciphertext,
                             u8* tag) noexcept {
    return AsconAead128::SealWithKey(key, keyLen, nonce, aad, aadLen,
                                     plaintext, plaintextLen, ciphertext, tag);
}

inline bool AsconAead128Open(const void* key, usize keyLen, const u8* nonce,
                             const u8* aad, usize aadLen,
                             const u8* ciphertext, usize ciphertextLen,
                             const u8* tag, u8* plaintext) noexcept {
    return AsconAead128::OpenWithKey(key, keyLen, nonce, aad, aadLen,
                                     ciphertext, ciphertextLen, tag,
                                     plaintext);
}

inline bool Ascon128Seal(const void* key, usize keyLen, const u8* nonce,
                         const u8* aad, usize aadLen, const u8* plaintext,
                         usize plaintextLen, u8* ciphertext,
                         u8* tag) noexcept {
    return Ascon128::SealWithKey(key, keyLen, nonce, aad, aadLen, plaintext,
                                 plaintextLen, ciphertext, tag);
}

inline bool Ascon128Open(const void* key, usize keyLen, const u8* nonce,
                         const u8* aad, usize aadLen, const u8* ciphertext,
                         usize ciphertextLen, const u8* tag,
                         u8* plaintext) noexcept {
    return Ascon128::OpenWithKey(key, keyLen, nonce, aad, aadLen, ciphertext,
                                 ciphertextLen, tag, plaintext);
}

inline bool AsconHash256Digest(const void* data, usize size, u8* out) noexcept {
    return AsconHash256::Compute(data, size, out);
}

inline bool AsconXof128Xof(const void* data, usize size, u8* out,
                           usize outLen) noexcept {
    return AsconXof128::Compute(data, size, out, outLen);
}

} // namespace ftl::sf
