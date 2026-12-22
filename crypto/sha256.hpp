#pragma once

// SHA-256, HMAC-SHA256, HKDF-SHA256, PBKDF2-HMAC-SHA256 (RFC 6234/4231/5869/8018).
// SHA-256, HMAC, HKDF, PBKDF2 — потоковые и одноразовые API.

#include "crypto_detail.hpp"
#include "crypto_simd.hpp"

namespace ftl::sf {

namespace detail {

inline constexpr u32 kSha256K[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u,
    0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
    0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
    0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
    0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
    0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u,
    0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u,
    0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
    0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

inline constexpr u32 kSha256Iv[8] = {
    0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
    0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
};

inline void Sha256ProcessBlock(u32 state[8], const u8* block) noexcept {
    u32 w[64];
    for (usize i = 0; i < 16; ++i) {
        w[i] = CryptoLoadBE32(block + i * 4);
    }
    for (usize i = 16; i < 64; ++i) {
        u32 s0 = static_cast<u32>(CryptoRotr32(w[i - 15], 7) ^
                                  CryptoRotr32(w[i - 15], 18) ^
                                  (w[i - 15] >> 3));
        u32 s1 = static_cast<u32>(CryptoRotr32(w[i - 2], 17) ^
                                  CryptoRotr32(w[i - 2], 19) ^
                                  (w[i - 2] >> 10));
        w[i] = static_cast<u32>(w[i - 16] + s0 + w[i - 7] + s1);
    }
    u32 a = state[0];
    u32 b = state[1];
    u32 c = state[2];
    u32 d = state[3];
    u32 e = state[4];
    u32 f = state[5];
    u32 g = state[6];
    u32 h = state[7];
    for (usize i = 0; i < 64; ++i) {
        u32 s1 = static_cast<u32>(CryptoRotr32(e, 6) ^
                                  CryptoRotr32(e, 11) ^
                                  CryptoRotr32(e, 25));
        u32 ch = static_cast<u32>((e & f) ^ ((~e) & g));
        u32 temp1 = static_cast<u32>(h + s1 + ch + kSha256K[i] + w[i]);
        u32 s0 = static_cast<u32>(CryptoRotr32(a, 2) ^
                                  CryptoRotr32(a, 13) ^
                                  CryptoRotr32(a, 22));
        u32 maj = static_cast<u32>((a & b) ^ (a & c) ^ (b & c));
        u32 temp2 = static_cast<u32>(s0 + maj);
        h = g;
        g = f;
        f = e;
        e = static_cast<u32>(d + temp1);
        d = c;
        c = b;
        b = a;
        a = static_cast<u32>(temp1 + temp2);
    }
    state[0] = static_cast<u32>(state[0] + a);
    state[1] = static_cast<u32>(state[1] + b);
    state[2] = static_cast<u32>(state[2] + c);
    state[3] = static_cast<u32>(state[3] + d);
    state[4] = static_cast<u32>(state[4] + e);
    state[5] = static_cast<u32>(state[5] + f);
    state[6] = static_cast<u32>(state[6] + g);
    state[7] = static_cast<u32>(state[7] + h);
    detail::CryptoSecureZero(w, sizeof(w));
}

#if FTL_CRYPTO_X86_SIMD
// SHA-NI temporaries live in XMM registers and stack spills are not scrubbed;
// only the owning object state is wiped by Sha256::Zeroize().
inline __m128i ShaNiLoad128(const u8* src) noexcept {
    __m128i value;
    __builtin_memcpy(&value, src, sizeof(value));
    return value;
}

inline void ShaNiStore128(u8* dst, __m128i value) noexcept {
    __builtin_memcpy(dst, &value, sizeof(value));
}

FTL_CRYPTO_TARGET_SHA inline __m128i ShaNiLoadBe32x4(const u8* src) noexcept {
    const __m128i mask =
        _mm_set_epi64x(0x0c0d0e0f08090a0bll, 0x0405060700010203ll);
    return _mm_shuffle_epi8(ShaNiLoad128(src), mask);
}

FTL_CRYPTO_TARGET_SHA inline __m128i ShaNiLoadK(usize index) noexcept {
    __m128i value;
    __builtin_memcpy(&value, kSha256K + index, sizeof(value));
    return value;
}

#define FTL_SHA256_NI_RNDS4(state0, state1, message, kindex)                   \
    do {                                                                       \
        __m128i keyed = _mm_add_epi32((message), ShaNiLoadK(kindex));          \
        (state1) = _mm_sha256rnds2_epu32((state1), (state0), keyed);           \
        keyed = _mm_shuffle_epi32(keyed, 0x0e);                                \
        (state0) = _mm_sha256rnds2_epu32((state0), (state1), keyed);           \
    } while (false)

FTL_CRYPTO_TARGET_SHA __attribute__((noinline)) inline void
Sha256ProcessBlocksSha(u32 state[8], const u8* data, usize blocks) noexcept {
    __m128i tmp = ShaNiLoad128(reinterpret_cast<const u8*>(state));
    __m128i state1 = ShaNiLoad128(reinterpret_cast<const u8*>(state) + 16);
    tmp = _mm_shuffle_epi32(tmp, 0xb1);
    state1 = _mm_shuffle_epi32(state1, 0x1b);
    __m128i state0 = _mm_alignr_epi8(tmp, state1, 8);
    state1 = _mm_blend_epi16(state1, tmp, 0xf0);

    while (blocks != 0) {
        const __m128i abefSave = state0;
        const __m128i cdghSave = state1;

        __m128i msg0 = ShaNiLoadBe32x4(data);
        FTL_SHA256_NI_RNDS4(state0, state1, msg0, 0);
        __m128i msg1 = ShaNiLoadBe32x4(data + 16);
        FTL_SHA256_NI_RNDS4(state0, state1, msg1, 4);
        msg0 = _mm_sha256msg1_epu32(msg0, msg1);
        __m128i msg2 = ShaNiLoadBe32x4(data + 32);
        FTL_SHA256_NI_RNDS4(state0, state1, msg2, 8);
        msg1 = _mm_sha256msg1_epu32(msg1, msg2);
        __m128i msg3 = ShaNiLoadBe32x4(data + 48);
        FTL_SHA256_NI_RNDS4(state0, state1, msg3, 12);
        msg0 = _mm_add_epi32(msg0, _mm_alignr_epi8(msg3, msg2, 4));
        msg0 = _mm_sha256msg2_epu32(msg0, msg3);
        msg2 = _mm_sha256msg1_epu32(msg2, msg3);

        FTL_SHA256_NI_RNDS4(state0, state1, msg0, 16);
        msg1 = _mm_add_epi32(msg1, _mm_alignr_epi8(msg0, msg3, 4));
        msg1 = _mm_sha256msg2_epu32(msg1, msg0);
        msg3 = _mm_sha256msg1_epu32(msg3, msg0);

        FTL_SHA256_NI_RNDS4(state0, state1, msg1, 20);
        msg2 = _mm_add_epi32(msg2, _mm_alignr_epi8(msg1, msg0, 4));
        msg2 = _mm_sha256msg2_epu32(msg2, msg1);
        msg0 = _mm_sha256msg1_epu32(msg0, msg1);

        FTL_SHA256_NI_RNDS4(state0, state1, msg2, 24);
        msg3 = _mm_add_epi32(msg3, _mm_alignr_epi8(msg2, msg1, 4));
        msg3 = _mm_sha256msg2_epu32(msg3, msg2);
        msg1 = _mm_sha256msg1_epu32(msg1, msg2);

        FTL_SHA256_NI_RNDS4(state0, state1, msg3, 28);
        msg0 = _mm_add_epi32(msg0, _mm_alignr_epi8(msg3, msg2, 4));
        msg0 = _mm_sha256msg2_epu32(msg0, msg3);
        msg2 = _mm_sha256msg1_epu32(msg2, msg3);

        FTL_SHA256_NI_RNDS4(state0, state1, msg0, 32);
        msg1 = _mm_add_epi32(msg1, _mm_alignr_epi8(msg0, msg3, 4));
        msg1 = _mm_sha256msg2_epu32(msg1, msg0);
        msg3 = _mm_sha256msg1_epu32(msg3, msg0);

        FTL_SHA256_NI_RNDS4(state0, state1, msg1, 36);
        msg2 = _mm_add_epi32(msg2, _mm_alignr_epi8(msg1, msg0, 4));
        msg2 = _mm_sha256msg2_epu32(msg2, msg1);
        msg0 = _mm_sha256msg1_epu32(msg0, msg1);

        FTL_SHA256_NI_RNDS4(state0, state1, msg2, 40);
        msg3 = _mm_add_epi32(msg3, _mm_alignr_epi8(msg2, msg1, 4));
        msg3 = _mm_sha256msg2_epu32(msg3, msg2);
        msg1 = _mm_sha256msg1_epu32(msg1, msg2);

        FTL_SHA256_NI_RNDS4(state0, state1, msg3, 44);
        msg0 = _mm_add_epi32(msg0, _mm_alignr_epi8(msg3, msg2, 4));
        msg0 = _mm_sha256msg2_epu32(msg0, msg3);
        msg2 = _mm_sha256msg1_epu32(msg2, msg3);

        FTL_SHA256_NI_RNDS4(state0, state1, msg0, 48);
        msg1 = _mm_add_epi32(msg1, _mm_alignr_epi8(msg0, msg3, 4));
        msg1 = _mm_sha256msg2_epu32(msg1, msg0);
        msg3 = _mm_sha256msg1_epu32(msg3, msg0);

        FTL_SHA256_NI_RNDS4(state0, state1, msg1, 52);
        msg2 = _mm_add_epi32(msg2, _mm_alignr_epi8(msg1, msg0, 4));
        msg2 = _mm_sha256msg2_epu32(msg2, msg1);
        msg0 = _mm_sha256msg1_epu32(msg0, msg1);

        FTL_SHA256_NI_RNDS4(state0, state1, msg2, 56);
        msg3 = _mm_add_epi32(msg3, _mm_alignr_epi8(msg2, msg1, 4));
        msg3 = _mm_sha256msg2_epu32(msg3, msg2);

        FTL_SHA256_NI_RNDS4(state0, state1, msg3, 60);

        state0 = _mm_add_epi32(state0, abefSave);
        state1 = _mm_add_epi32(state1, cdghSave);
        data += 64;
        --blocks;
    }

    tmp = _mm_shuffle_epi32(state0, 0x1b);
    state1 = _mm_shuffle_epi32(state1, 0xb1);
    state0 = _mm_blend_epi16(tmp, state1, 0xf0);
    state1 = _mm_alignr_epi8(state1, tmp, 8);
    u8* out = reinterpret_cast<u8*>(state);
    ShaNiStore128(out, state0);
    ShaNiStore128(out + 16, state1);
}

#undef FTL_SHA256_NI_RNDS4
#endif

inline void Sha256ProcessBlockRuntime(u32 state[8], const u8* block,
                                      bool useHardware) noexcept {
#if FTL_CRYPTO_X86_SIMD
    if (useHardware) {
        Sha256ProcessBlocksSha(state, block, 1);
        return;
    }
#else
    (void)useHardware;
#endif
    Sha256ProcessBlock(state, block);
}

} // namespace detail

class Sha256 {
public:
    static constexpr usize kDigestSize = 32;
    static constexpr usize kBlockSize = 64;
    static constexpr usize kHexSize = 65;

    Sha256() noexcept { Init(); }
    ~Sha256() noexcept { Zeroize(); }

    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }

    void Init() noexcept {
        for (usize i = 0; i < 8; ++i) {
            state_[i] = detail::kSha256Iv[i];
        }
        detail::CryptoSecureZero(block_, sizeof(block_));
        detail::CryptoSecureZero(digest_, sizeof(digest_));
        blockLen_ = 0;
        totalBytes_ = 0;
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
        const u64 addBytes = static_cast<u64>(size);
        if (addBytes > (0xFFFFFFFFFFFFFFFFull >> 3) - totalBytes_) {
            return false;
        }
        totalBytes_ = static_cast<u64>(totalBytes_ + addBytes);
        const bool useHardware = detail::CryptoHasShaNi();
        if (blockLen_ != 0) {
            usize need = kBlockSize - blockLen_;
            usize take = size < need ? size : need;
            detail::CryptoCopy(block_ + blockLen_, input, take);
            blockLen_ += take;
            input += take;
            size -= take;
            if (blockLen_ == kBlockSize) {
                detail::Sha256ProcessBlockRuntime(state_, block_, useHardware);
                blockLen_ = 0;
            }
        }
#if FTL_CRYPTO_X86_SIMD
        if (useHardware && size >= kBlockSize) {
            const usize blocks = size / kBlockSize;
            detail::Sha256ProcessBlocksSha(state_, input, blocks);
            input += blocks * kBlockSize;
            size -= blocks * kBlockSize;
        }
#else
        (void)useHardware;
#endif
        while (size >= kBlockSize) {
            detail::Sha256ProcessBlock(state_, input);
            input += kBlockSize;
            size -= kBlockSize;
        }
        if (size != 0) {
            detail::CryptoCopy(block_, input, size);
            blockLen_ = size;
        }
        return true;
    }

    bool Final(u8* digest) noexcept {
        if (digest == nullptr) {
            return false;
        }
        if (finalized_) {
            detail::CryptoCopy(digest, digest_, kDigestSize);
            return true;
        }
        u64 bitLen = static_cast<u64>(totalBytes_ << 3);
        const bool useHardware = detail::CryptoHasShaNi();
        block_[blockLen_++] = 0x80u;
        if (blockLen_ > 56) {
            detail::CryptoZero(block_ + blockLen_, kBlockSize - blockLen_);
            detail::Sha256ProcessBlockRuntime(state_, block_, useHardware);
            blockLen_ = 0;
        }
        detail::CryptoZero(block_ + blockLen_, 56 - blockLen_);
        detail::CryptoStoreBE64(block_ + 56, bitLen);
        detail::Sha256ProcessBlockRuntime(state_, block_, useHardware);
        for (usize i = 0; i < 8; ++i) {
            detail::CryptoStoreBE32(digest_ + i * 4, state_[i]);
        }
        detail::CryptoCopy(digest, digest_, kDigestSize);
        detail::CryptoSecureZero(block_, sizeof(block_));
        detail::CryptoSecureZero(state_, sizeof(state_));
        finalized_ = true;
        return true;
    }

    bool IsFinalized() const noexcept { return finalized_; }

private:
    u32 state_[8];
    u8 block_[kBlockSize];
    u8 digest_[kDigestSize];
    usize blockLen_;
    u64 totalBytes_;
    bool finalized_;
};

inline bool Sha256Digest(const void* data, usize size, u8* digest) noexcept {
    if (digest == nullptr) {
        return false;
    }
    Sha256 hash;
    if (!hash.Update(data, size)) {
        return false;
    }
    return hash.Final(digest);
}

// Writes lowercase hex plus a terminating NUL; hexCap must be >= size*2 + 1.
inline bool Sha256ToHex(const u8* digest, usize digestSize, char* hex,
                        usize hexCap) noexcept {
    if (digest == nullptr || hex == nullptr ||
        digestSize > (static_cast<usize>(-1) - 1) / 2) {
        return false;
    }
    usize hexLen = digestSize * 2;
    if (hexCap < hexLen + 1) {
        return false;
    }
    static constexpr char kDigits[] = "0123456789abcdef";
    for (usize i = 0; i < digestSize; ++i) {
        hex[i * 2] = kDigits[digest[i] >> 4];
        hex[i * 2 + 1] = kDigits[digest[i] & 0x0Fu];
    }
    hex[hexLen] = '\0';
    return true;
}

inline bool Sha256DigestHex(const void* data, usize size, char* hex,
                            usize hexCap) noexcept {
    u8 digest[Sha256::kDigestSize];
    if (!Sha256Digest(data, size, digest)) {
        return false;
    }
    return Sha256ToHex(digest, Sha256::kDigestSize, hex, hexCap);
}

class HmacSha256 {
public:
    static constexpr usize kDigestSize = 32;
    static constexpr usize kBlockSize = 64;

    HmacSha256() noexcept
        : innerMid_{}, outerMid_{}, initialized_(false), finalized_(false) {}

    ~HmacSha256() noexcept { Zeroize(); }

    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }

    bool Init(const void* key, usize keyLen) noexcept {
        Zeroize();
        initialized_ = false;
        finalized_ = false;
        if (key == nullptr && keyLen != 0) {
            return false;
        }
        u8 keyBlock[kBlockSize];
        detail::CryptoSecureZero(keyBlock, kBlockSize);
        if (keyLen > kBlockSize) {
            u8 hashed[Sha256::kDigestSize];
            if (!Sha256Digest(key, keyLen, hashed)) {
                detail::CryptoSecureZero(hashed, sizeof(hashed));
                detail::CryptoSecureZero(keyBlock, sizeof(keyBlock));
                return false;
            }
            detail::CryptoCopy(keyBlock, hashed, Sha256::kDigestSize);
            detail::CryptoSecureZero(hashed, sizeof(hashed));
        } else if (keyLen != 0) {
            detail::CryptoCopy(keyBlock, static_cast<const u8*>(key), keyLen);
        }
        u8 pad[kBlockSize];
        for (usize i = 0; i < kBlockSize; ++i) {
            pad[i] = static_cast<u8>(keyBlock[i] ^ 0x36u);
        }
        innerMid_.Init();
        const bool innerOk = innerMid_.Update(pad, kBlockSize);
        for (usize i = 0; i < kBlockSize; ++i) {
            pad[i] = static_cast<u8>(keyBlock[i] ^ 0x5cu);
        }
        outerMid_.Init();
        const bool outerOk = outerMid_.Update(pad, kBlockSize);
        detail::CryptoSecureZero(pad, sizeof(pad));
        detail::CryptoSecureZero(keyBlock, sizeof(keyBlock));
        if (!innerOk || !outerOk) {
            Zeroize();
            return false;
        }
        initialized_ = true;
        Reset();
        return true;
    }

    // Restores the precomputed inner midstate right after Init.
    void Reset() noexcept {
        if (!initialized_) {
            return;
        }
        inner_ = innerMid_;
        finalized_ = false;
    }

    bool Update(const void* data, usize size) noexcept {
        if (!initialized_ || finalized_) {
            return false;
        }
        return inner_.Update(data, size);
    }

    bool Final(u8* mac) noexcept {
        if (!initialized_ || finalized_ || mac == nullptr) {
            return false;
        }
        u8 innerDigest[Sha256::kDigestSize];
        if (!inner_.Final(innerDigest)) {
            detail::CryptoSecureZero(innerDigest, sizeof(innerDigest));
            return false;
        }
        Sha256 outer = outerMid_;
        if (!outer.Update(innerDigest, sizeof(innerDigest)) ||
            !outer.Final(mac)) {
            detail::CryptoSecureZero(innerDigest, sizeof(innerDigest));
            Zeroize();
            return false;
        }
        detail::CryptoSecureZero(innerDigest, sizeof(innerDigest));
        finalized_ = true;
        return true;
    }

    bool IsInitialized() const noexcept { return initialized_; }

    static bool Compute(const void* key, usize keyLen, const void* data,
                        usize dataLen, u8* mac) noexcept {
        HmacSha256 hmac;
        if (!hmac.Init(key, keyLen)) {
            return false;
        }
        if (!hmac.Update(data, dataLen)) {
            return false;
        }
        return hmac.Final(mac);
    }

private:
    Sha256 inner_;
    Sha256 innerMid_;
    Sha256 outerMid_;
    bool initialized_;
    bool finalized_;
};

inline bool HmacSha256Digest(const void* key, usize keyLen, const void* data,
                             usize dataLen, u8* mac) noexcept {
    return HmacSha256::Compute(key, keyLen, data, dataLen, mac);
}

// RFC 5869 extract: PRK = HMAC(salt, IKM). Empty salt means 32 zero bytes.
inline bool HkdfSha256Extract(const void* salt, usize saltLen, const void* ikm,
                              usize ikmLen, u8* prk) noexcept {
    if (prk == nullptr) {
        return false;
    }
    if (salt == nullptr && saltLen != 0) {
        return false;
    }
    if (ikm == nullptr && ikmLen != 0) {
        return false;
    }
    u8 zeroSalt[Sha256::kDigestSize];
    detail::CryptoZero(zeroSalt, sizeof(zeroSalt));
    const void* saltPtr = salt;
    if (saltLen == 0) {
        saltPtr = zeroSalt;
    }
    return HmacSha256::Compute(saltPtr, saltLen == 0 ? sizeof(zeroSalt) : saltLen,
                               ikm, ikmLen, prk);
}

// RFC 5869 expand; PRK length must be at least HashLen (32 bytes).
inline bool HkdfSha256Expand(const u8* prk, usize prkLen, const void* info,
                             usize infoLen, u8* out, usize outLen) noexcept {
    if (prk == nullptr || prkLen < Sha256::kDigestSize) {
        return false;
    }
    if (info == nullptr && infoLen != 0) {
        return false;
    }
    if (outLen == 0) {
        return true;
    }
    if (out == nullptr || outLen > 255u * Sha256::kDigestSize) {
        return false;
    }
    u8 block[Sha256::kDigestSize];
    usize produced = 0;
    u32 counter = 1;
    bool ok = true;
    while (produced < outLen && ok) {
        HmacSha256 hmac;
        if (!hmac.Init(prk, prkLen)) {
            ok = false;
            break;
        }
        if (counter > 1 && !hmac.Update(block, sizeof(block))) {
            ok = false;
            break;
        }
        if (!hmac.Update(info, infoLen)) {
            ok = false;
            break;
        }
        u8 counterByte = static_cast<u8>(counter);
        if (!hmac.Update(&counterByte, 1) || !hmac.Final(block)) {
            ok = false;
            break;
        }
        usize remaining = outLen - produced;
        usize take = remaining < sizeof(block) ? remaining : sizeof(block);
        detail::CryptoCopy(out + produced, block, take);
        produced += take;
        ++counter;
    }
    detail::CryptoSecureZero(block, sizeof(block));
    return ok;
}

inline bool HkdfSha256(const void* salt, usize saltLen, const void* ikm,
                       usize ikmLen, const void* info, usize infoLen, u8* out,
                       usize outLen) noexcept {
    u8 prk[Sha256::kDigestSize];
    if (!HkdfSha256Extract(salt, saltLen, ikm, ikmLen, prk)) {
        detail::CryptoSecureZero(prk, sizeof(prk));
        return false;
    }
    bool ok = HkdfSha256Expand(prk, sizeof(prk), info, infoLen, out, outLen);
    detail::CryptoSecureZero(prk, sizeof(prk));
    return ok;
}

inline bool Pbkdf2HmacSha256(const void* password, usize passwordLen,
                             const void* salt, usize saltLen, u32 iterations,
                             u8* out, usize outLen) noexcept {
    if (iterations == 0) {
        return false;
    }
    if (outLen == 0) {
        return true;
    }
    if (out == nullptr) {
        return false;
    }
    if (password == nullptr && passwordLen != 0) {
        return false;
    }
    if (salt == nullptr && saltLen != 0) {
        return false;
    }
    u64 outLen64 = static_cast<u64>(outLen);
    if (outLen64 > 0xFFFFFFFFull * static_cast<u64>(Sha256::kDigestSize)) {
        return false;
    }
    usize produced = 0;
    u32 blockIndex = 1;
    u8 u[Sha256::kDigestSize];
    u8 next[Sha256::kDigestSize];
    u8 acc[Sha256::kDigestSize];
    HmacSha256 hmac;
    if (!hmac.Init(password, passwordLen)) {
        return false;
    }
    while (produced < outLen) {
        u8 indexBytes[4];
        detail::CryptoStoreBE32(indexBytes, blockIndex);
        hmac.Reset();
        if (!hmac.Update(salt, saltLen) ||
            !hmac.Update(indexBytes, sizeof(indexBytes)) || !hmac.Final(u)) {
            detail::CryptoSecureZero(u, sizeof(u));
            detail::CryptoSecureZero(next, sizeof(next));
            detail::CryptoSecureZero(acc, sizeof(acc));
            return false;
        }
        detail::CryptoCopy(acc, u, sizeof(acc));
        for (u32 iteration = 1; iteration < iterations; ++iteration) {
            hmac.Reset();
            if (!hmac.Update(u, sizeof(u)) || !hmac.Final(next)) {
                detail::CryptoSecureZero(u, sizeof(u));
                detail::CryptoSecureZero(next, sizeof(next));
                detail::CryptoSecureZero(acc, sizeof(acc));
                return false;
            }
            detail::CryptoCopy(u, next, sizeof(u));
            for (usize i = 0; i < sizeof(acc); ++i) {
                acc[i] = static_cast<u8>(acc[i] ^ next[i]);
            }
        }
        usize remaining = outLen - produced;
        usize take = remaining < sizeof(acc) ? remaining : sizeof(acc);
        detail::CryptoCopy(out + produced, acc, take);
        produced += take;
        ++blockIndex;
    }
    detail::CryptoSecureZero(u, sizeof(u));
    detail::CryptoSecureZero(next, sizeof(next));
    detail::CryptoSecureZero(acc, sizeof(acc));
    return true;
}

} // namespace ftl::sf
