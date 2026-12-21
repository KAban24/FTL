#pragma once

// SHA-512 / SHA-384 and HMAC-SHA512 (FIPS 180-4, RFC 4231).
// SHA-512 / SHA-384 и HMAC-SHA512.

#include "crypto_detail.hpp"

namespace ftl::sf {

namespace detail {

inline constexpr u64 kSha512K[80] = {
    0x428a2f98d728ae22ull, 0x7137449123ef65cdull,
    0xb5c0fbcfec4d3b2full, 0xe9b5dba58189dbbcull,
    0x3956c25bf348b538ull, 0x59f111f1b605d019ull,
    0x923f82a4af194f9bull, 0xab1c5ed5da6d8118ull,
    0xd807aa98a3030242ull, 0x12835b0145706fbeull,
    0x243185be4ee4b28cull, 0x550c7dc3d5ffb4e2ull,
    0x72be5d74f27b896full, 0x80deb1fe3b1696b1ull,
    0x9bdc06a725c71235ull, 0xc19bf174cf692694ull,
    0xe49b69c19ef14ad2ull, 0xefbe4786384f25e3ull,
    0x0fc19dc68b8cd5b5ull, 0x240ca1cc77ac9c65ull,
    0x2de92c6f592b0275ull, 0x4a7484aa6ea6e483ull,
    0x5cb0a9dcbd41fbd4ull, 0x76f988da831153b5ull,
    0x983e5152ee66dfabull, 0xa831c66d2db43210ull,
    0xb00327c898fb213full, 0xbf597fc7beef0ee4ull,
    0xc6e00bf33da88fc2ull, 0xd5a79147930aa725ull,
    0x06ca6351e003826full, 0x142929670a0e6e70ull,
    0x27b70a8546d22ffcull, 0x2e1b21385c26c926ull,
    0x4d2c6dfc5ac42aedull, 0x53380d139d95b3dfull,
    0x650a73548baf63deull, 0x766a0abb3c77b2a8ull,
    0x81c2c92e47edaee6ull, 0x92722c851482353bull,
    0xa2bfe8a14cf10364ull, 0xa81a664bbc423001ull,
    0xc24b8b70d0f89791ull, 0xc76c51a30654be30ull,
    0xd192e819d6ef5218ull, 0xd69906245565a910ull,
    0xf40e35855771202aull, 0x106aa07032bbd1b8ull,
    0x19a4c116b8d2d0c8ull, 0x1e376c085141ab53ull,
    0x2748774cdf8eeb99ull, 0x34b0bcb5e19b48a8ull,
    0x391c0cb3c5c95a63ull, 0x4ed8aa4ae3418acbull,
    0x5b9cca4f7763e373ull, 0x682e6ff3d6b2b8a3ull,
    0x748f82ee5defb2fcull, 0x78a5636f43172f60ull,
    0x84c87814a1f0ab72ull, 0x8cc702081a6439ecull,
    0x90befffa23631e28ull, 0xa4506cebde82bde9ull,
    0xbef9a3f7b2c67915ull, 0xc67178f2e372532bull,
    0xca273eceea26619cull, 0xd186b8c721c0c207ull,
    0xeada7dd6cde0eb1eull, 0xf57d4f7fee6ed178ull,
    0x06f067aa72176fbaull, 0x0a637dc5a2c898a6ull,
    0x113f9804bef90daeull, 0x1b710b35131c471bull,
    0x28db77f523047d84ull, 0x32caab7b40c72493ull,
    0x3c9ebe0a15c9bebcull, 0x431d67c49c100d4cull,
    0x4cc5d4becb3e42b6ull, 0x597f299cfc657e2aull,
    0x5fcb6fab3ad6faecull, 0x6c44198c4a475817ull
};

inline constexpr u64 kSha512Iv[8] = {
    0x6a09e667f3bcc908ull, 0xbb67ae8584caa73bull,
    0x3c6ef372fe94f82bull, 0xa54ff53a5f1d36f1ull,
    0x510e527fade682d1ull, 0x9b05688c2b3e6c1full,
    0x1f83d9abfb41bd6bull, 0x5be0cd19137e2179ull
};

inline constexpr u64 kSha384Iv[8] = {
    0xcbbb9d5dc1059ed8ull, 0x629a292a367cd507ull,
    0x9159015a3070dd17ull, 0x152fecd8f70e5939ull,
    0x67332667ffc00b31ull, 0x8eb44a8768581511ull,
    0xdb0c2e0d64f98fa7ull, 0x47b5481dbefa4fa4ull
};

#define FTL_SHA512_ROUND(a, b, c, d, e, f, g, h, message, kindex)              \
    do {                                                                       \
        u64 roundBase = static_cast<u64>((h) + (message) + kSha512K[(kindex)]); \
        u64 sigmaE = static_cast<u64>(CryptoRotr64((e), 14) ^                  \
                                      CryptoRotr64((e), 18) ^                  \
                                      CryptoRotr64((e), 41));                  \
        u64 choose = static_cast<u64>((g) ^ ((e) & ((f) ^ (g))));              \
        u64 tempA = static_cast<u64>((sigmaE + choose) + roundBase);           \
        u64 sigmaA = static_cast<u64>(CryptoRotr64((a), 28) ^                  \
                                      CryptoRotr64((a), 34) ^                  \
                                      CryptoRotr64((a), 39));                  \
        u64 majority = static_cast<u64>(((a) & (b)) ^                          \
                                        (((a) ^ (b)) & (c)));                  \
        (d) = static_cast<u64>((d) + tempA);                                   \
        (h) = static_cast<u64>(tempA + (sigmaA + majority));                   \
    } while (false)

#define FTL_SHA512_SCHED_ROUND(a, b, c, d, e, f, g, h, slot, kbase)            \
    do {                                                                       \
        u64 nextWord = static_cast<u64>(                                       \
            w[(slot)] +                                                        \
            (CryptoRotr64(w[((slot) + 1) & 15], 1) ^                           \
             CryptoRotr64(w[((slot) + 1) & 15], 8) ^                           \
             (w[((slot) + 1) & 15] >> 7)) +                                    \
            w[((slot) + 9) & 15] +                                             \
            (CryptoRotr64(w[((slot) + 14) & 15], 19) ^                         \
             CryptoRotr64(w[((slot) + 14) & 15], 61) ^                         \
             (w[((slot) + 14) & 15] >> 6)));                                   \
        w[(slot)] = nextWord;                                                  \
        FTL_SHA512_ROUND((a), (b), (c), (d), (e), (f), (g), (h), nextWord,     \
                         (kbase) + (slot));                                    \
    } while (false)

inline void Sha512ProcessBlock(u64 state[8], const u8* block) noexcept {
    u64 w[16];
    for (usize i = 0; i < 16; ++i) {
        w[i] = CryptoLoadBE64(block + i * 8);
    }
    u64 a = state[0];
    u64 b = state[1];
    u64 c = state[2];
    u64 d = state[3];
    u64 e = state[4];
    u64 f = state[5];
    u64 g = state[6];
    u64 h = state[7];

    FTL_SHA512_ROUND(a, b, c, d, e, f, g, h, w[0], 0);
    FTL_SHA512_ROUND(h, a, b, c, d, e, f, g, w[1], 1);
    FTL_SHA512_ROUND(g, h, a, b, c, d, e, f, w[2], 2);
    FTL_SHA512_ROUND(f, g, h, a, b, c, d, e, w[3], 3);
    FTL_SHA512_ROUND(e, f, g, h, a, b, c, d, w[4], 4);
    FTL_SHA512_ROUND(d, e, f, g, h, a, b, c, w[5], 5);
    FTL_SHA512_ROUND(c, d, e, f, g, h, a, b, w[6], 6);
    FTL_SHA512_ROUND(b, c, d, e, f, g, h, a, w[7], 7);
    FTL_SHA512_ROUND(a, b, c, d, e, f, g, h, w[8], 8);
    FTL_SHA512_ROUND(h, a, b, c, d, e, f, g, w[9], 9);
    FTL_SHA512_ROUND(g, h, a, b, c, d, e, f, w[10], 10);
    FTL_SHA512_ROUND(f, g, h, a, b, c, d, e, w[11], 11);
    FTL_SHA512_ROUND(e, f, g, h, a, b, c, d, w[12], 12);
    FTL_SHA512_ROUND(d, e, f, g, h, a, b, c, w[13], 13);
    FTL_SHA512_ROUND(c, d, e, f, g, h, a, b, w[14], 14);
    FTL_SHA512_ROUND(b, c, d, e, f, g, h, a, w[15], 15);

    for (usize base = 16; base < 80; base += 16) {
        FTL_SHA512_SCHED_ROUND(a, b, c, d, e, f, g, h, 0, base);
        FTL_SHA512_SCHED_ROUND(h, a, b, c, d, e, f, g, 1, base);
        FTL_SHA512_SCHED_ROUND(g, h, a, b, c, d, e, f, 2, base);
        FTL_SHA512_SCHED_ROUND(f, g, h, a, b, c, d, e, 3, base);
        FTL_SHA512_SCHED_ROUND(e, f, g, h, a, b, c, d, 4, base);
        FTL_SHA512_SCHED_ROUND(d, e, f, g, h, a, b, c, 5, base);
        FTL_SHA512_SCHED_ROUND(c, d, e, f, g, h, a, b, 6, base);
        FTL_SHA512_SCHED_ROUND(b, c, d, e, f, g, h, a, 7, base);
        FTL_SHA512_SCHED_ROUND(a, b, c, d, e, f, g, h, 8, base);
        FTL_SHA512_SCHED_ROUND(h, a, b, c, d, e, f, g, 9, base);
        FTL_SHA512_SCHED_ROUND(g, h, a, b, c, d, e, f, 10, base);
        FTL_SHA512_SCHED_ROUND(f, g, h, a, b, c, d, e, 11, base);
        FTL_SHA512_SCHED_ROUND(e, f, g, h, a, b, c, d, 12, base);
        FTL_SHA512_SCHED_ROUND(d, e, f, g, h, a, b, c, 13, base);
        FTL_SHA512_SCHED_ROUND(c, d, e, f, g, h, a, b, 14, base);
        FTL_SHA512_SCHED_ROUND(b, c, d, e, f, g, h, a, 15, base);
    }

    state[0] = static_cast<u64>(state[0] + a);
    state[1] = static_cast<u64>(state[1] + b);
    state[2] = static_cast<u64>(state[2] + c);
    state[3] = static_cast<u64>(state[3] + d);
    state[4] = static_cast<u64>(state[4] + e);
    state[5] = static_cast<u64>(state[5] + f);
    state[6] = static_cast<u64>(state[6] + g);
    state[7] = static_cast<u64>(state[7] + h);
    CryptoSecureZero(w, sizeof(w));
}

#undef FTL_SHA512_SCHED_ROUND
#undef FTL_SHA512_ROUND

class Sha512Engine {
public:
    static constexpr usize kBlockSize = 128;

    Sha512Engine() noexcept { Init(kSha512Iv); }
    ~Sha512Engine() noexcept { Zeroize(); }

    void Zeroize() noexcept { CryptoSecureZero(this, sizeof(*this)); }

    void Init(const u64 iv[8]) noexcept {
        for (usize i = 0; i < 8; ++i) {
            state_[i] = iv[i];
        }
        CryptoSecureZero(block_, sizeof(block_));
        CryptoSecureZero(digest_, sizeof(digest_));
        blockLen_ = 0;
        totalBytes_ = 0;
        finalized_ = false;
    }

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
        if (addBytes > 0xFFFFFFFFFFFFFFFFull - totalBytes_) {
            return false;
        }
        totalBytes_ = static_cast<u64>(totalBytes_ + addBytes);
        if (blockLen_ != 0) {
            usize need = kBlockSize - blockLen_;
            usize take = size < need ? size : need;
            CryptoCopy(block_ + blockLen_, input, take);
            blockLen_ += take;
            input += take;
            size -= take;
            if (blockLen_ == kBlockSize) {
                Sha512ProcessBlock(state_, block_);
                blockLen_ = 0;
            }
        }
        while (size >= kBlockSize) {
            Sha512ProcessBlock(state_, input);
            input += kBlockSize;
            size -= kBlockSize;
        }
        if (size != 0) {
            CryptoCopy(block_, input, size);
            blockLen_ = size;
        }
        return true;
    }

    bool FinalFull(u8* digest) noexcept {
        if (digest == nullptr) {
            return false;
        }
        if (finalized_) {
            CryptoCopy(digest, digest_, 64);
            return true;
        }
        u64 lowBits = static_cast<u64>(totalBytes_ << 3);
        u64 highBits = static_cast<u64>(totalBytes_ >> 61);
        block_[blockLen_++] = 0x80u;
        if (blockLen_ > 112) {
            CryptoZero(block_ + blockLen_, kBlockSize - blockLen_);
            Sha512ProcessBlock(state_, block_);
            blockLen_ = 0;
        }
        CryptoZero(block_ + blockLen_, 112 - blockLen_);
        CryptoStoreBE64(block_ + 112, highBits);
        CryptoStoreBE64(block_ + 120, lowBits);
        Sha512ProcessBlock(state_, block_);
        for (usize i = 0; i < 8; ++i) {
            CryptoStoreBE64(digest_ + i * 8, state_[i]);
        }
        CryptoCopy(digest, digest_, 64);
        CryptoSecureZero(block_, sizeof(block_));
        CryptoSecureZero(state_, sizeof(state_));
        finalized_ = true;
        return true;
    }

private:
    u64 state_[8];
    u8 block_[kBlockSize];
    u8 digest_[64];
    usize blockLen_;
    u64 totalBytes_;
    bool finalized_;
};

} // namespace detail

class Sha512 {
public:
    static constexpr usize kDigestSize = 64;
    static constexpr usize kBlockSize = 128;
    static constexpr usize kHexSize = 129;

    Sha512() noexcept { Init(); }
    ~Sha512() noexcept { Zeroize(); }
    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }
    void Init() noexcept { engine_.Init(detail::kSha512Iv); }
    void Reset() noexcept { Init(); }
    bool Update(const void* data, usize size) noexcept {
        return engine_.Update(data, size);
    }
    bool Final(u8* digest) noexcept { return engine_.FinalFull(digest); }

private:
    detail::Sha512Engine engine_;
};

class Sha384 {
public:
    static constexpr usize kDigestSize = 48;
    static constexpr usize kBlockSize = 128;

    Sha384() noexcept { Init(); }
    ~Sha384() noexcept { Zeroize(); }
    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }
    void Init() noexcept { engine_.Init(detail::kSha384Iv); }
    void Reset() noexcept { Init(); }
    bool Update(const void* data, usize size) noexcept {
        return engine_.Update(data, size);
    }
    bool Final(u8* digest) noexcept {
        if (digest == nullptr) {
            return false;
        }
        u8 full[Sha512::kDigestSize];
        if (!engine_.FinalFull(full)) {
            return false;
        }
        detail::CryptoCopy(digest, full, kDigestSize);
        detail::CryptoSecureZero(full, sizeof(full));
        return true;
    }

private:
    detail::Sha512Engine engine_;
};

inline bool Sha512Digest(const void* data, usize size, u8* digest) noexcept {
    if (digest == nullptr) {
        return false;
    }
    Sha512 hash;
    if (!hash.Update(data, size)) {
        return false;
    }
    return hash.Final(digest);
}

inline bool Sha384Digest(const void* data, usize size, u8* digest) noexcept {
    if (digest == nullptr) {
        return false;
    }
    Sha384 hash;
    if (!hash.Update(data, size)) {
        return false;
    }
    return hash.Final(digest);
}

class HmacSha512 {
public:
    static constexpr usize kDigestSize = 64;
    static constexpr usize kBlockSize = 128;

    HmacSha512() noexcept
        : ipad_{}, opad_{}, initialized_(false), finalized_(false) {}

    ~HmacSha512() noexcept { Zeroize(); }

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
            u8 hashed[Sha512::kDigestSize];
            if (!Sha512Digest(key, keyLen, hashed)) {
                detail::CryptoSecureZero(hashed, sizeof(hashed));
                detail::CryptoSecureZero(keyBlock, sizeof(keyBlock));
                return false;
            }
            detail::CryptoCopy(keyBlock, hashed, sizeof(hashed));
            detail::CryptoSecureZero(hashed, sizeof(hashed));
        } else if (keyLen != 0) {
            detail::CryptoCopy(keyBlock, static_cast<const u8*>(key), keyLen);
        }
        for (usize i = 0; i < kBlockSize; ++i) {
            ipad_[i] = static_cast<u8>(keyBlock[i] ^ 0x36u);
            opad_[i] = static_cast<u8>(keyBlock[i] ^ 0x5cu);
        }
        detail::CryptoSecureZero(keyBlock, sizeof(keyBlock));
        initialized_ = true;
        Reset();
        return true;
    }

    void Reset() noexcept {
        if (!initialized_) {
            return;
        }
        inner_.Init();
        if (!inner_.Update(ipad_, kBlockSize)) {
            initialized_ = false;
            Zeroize();
            return;
        }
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
        u8 innerDigest[Sha512::kDigestSize];
        if (!inner_.Final(innerDigest)) {
            detail::CryptoSecureZero(innerDigest, sizeof(innerDigest));
            return false;
        }
        Sha512 outer;
        if (!outer.Update(opad_, kBlockSize) ||
            !outer.Update(innerDigest, sizeof(innerDigest)) ||
            !outer.Final(mac)) {
            detail::CryptoSecureZero(innerDigest, sizeof(innerDigest));
            Zeroize();
            return false;
        }
        detail::CryptoSecureZero(innerDigest, sizeof(innerDigest));
        finalized_ = true;
        return true;
    }

    static bool Compute(const void* key, usize keyLen, const void* data,
                        usize dataLen, u8* mac) noexcept {
        HmacSha512 hmac;
        if (!hmac.Init(key, keyLen)) {
            return false;
        }
        if (!hmac.Update(data, dataLen)) {
            return false;
        }
        return hmac.Final(mac);
    }

private:
    Sha512 inner_;
    u8 ipad_[kBlockSize];
    u8 opad_[kBlockSize];
    bool initialized_;
    bool finalized_;
};

inline bool HmacSha512Digest(const void* key, usize keyLen, const void* data,
                             usize dataLen, u8* mac) noexcept {
    return HmacSha512::Compute(key, keyLen, data, dataLen, mac);
}

} // namespace ftl::sf
