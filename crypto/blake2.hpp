#pragma once

// BLAKE2b and BLAKE2s (RFC 7693), unkeyed and keyed.
// BLAKE2b и BLAKE2s по RFC 7693, с ключом и без.

#include "crypto_detail.hpp"

namespace ftl::sf {

namespace detail {

inline constexpr u8 kBlake2Sigma[12][16] = {
    {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15},
    {14, 10, 4, 8, 9, 15, 13, 6, 1, 12, 0, 2, 11, 7, 5, 3},
    {11, 8, 12, 0, 5, 2, 15, 13, 10, 14, 3, 6, 7, 1, 9, 4},
    {7, 9, 3, 1, 13, 12, 11, 14, 2, 6, 5, 10, 4, 0, 15, 8},
    {9, 0, 5, 7, 2, 4, 10, 15, 14, 1, 11, 12, 6, 8, 3, 13},
    {2, 12, 6, 10, 0, 11, 8, 3, 4, 13, 7, 5, 15, 14, 1, 9},
    {12, 5, 1, 15, 14, 13, 4, 10, 0, 7, 6, 3, 9, 2, 8, 11},
    {13, 11, 7, 14, 12, 1, 3, 9, 5, 0, 15, 4, 8, 6, 2, 10},
    {6, 15, 14, 9, 11, 3, 0, 8, 12, 2, 13, 7, 1, 4, 10, 5},
    {10, 2, 8, 4, 7, 6, 1, 5, 15, 11, 9, 14, 3, 12, 13, 0},
    {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15},
    {14, 10, 4, 8, 9, 15, 13, 6, 1, 12, 0, 2, 11, 7, 5, 3}
};

inline constexpr u64 kBlake2bIv[8] = {
    0x6a09e667f3bcc908ull, 0xbb67ae8584caa73bull,
    0x3c6ef372fe94f82bull, 0xa54ff53a5f1d36f1ull,
    0x510e527fade682d1ull, 0x9b05688c2b3e6c1full,
    0x1f83d9abfb41bd6bull, 0x5be0cd19137e2179ull
};

inline constexpr u32 kBlake2sIv[8] = {
    0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
    0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
};

inline void Blake2bMix(u64& va, u64& vb, u64& vc, u64& vd, u64 x,
                       u64 y) noexcept {
    va = static_cast<u64>(va + vb + x);
    vd = CryptoRotr64(static_cast<u64>(vd ^ va), 32);
    vc = static_cast<u64>(vc + vd);
    vb = CryptoRotr64(static_cast<u64>(vb ^ vc), 24);
    va = static_cast<u64>(va + vb + y);
    vd = CryptoRotr64(static_cast<u64>(vd ^ va), 16);
    vc = static_cast<u64>(vc + vd);
    vb = CryptoRotr64(static_cast<u64>(vb ^ vc), 63);
}

inline void Blake2sMix(u32& va, u32& vb, u32& vc, u32& vd, u32 x,
                       u32 y) noexcept {
    va = static_cast<u32>(va + vb + x);
    vd = CryptoRotr32(static_cast<u32>(vd ^ va), 16);
    vc = static_cast<u32>(vc + vd);
    vb = CryptoRotr32(static_cast<u32>(vb ^ vc), 12);
    va = static_cast<u32>(va + vb + y);
    vd = CryptoRotr32(static_cast<u32>(vd ^ va), 8);
    vc = static_cast<u32>(vc + vd);
    vb = CryptoRotr32(static_cast<u32>(vb ^ vc), 7);
}

} // namespace detail

class Blake2b {
public:
    static constexpr usize kBlockSize = 128;
    static constexpr usize kMaxDigestSize = 64;
    static constexpr usize kMaxKeySize = 64;

    Blake2b() noexcept
        : h_{}, t0_(0), t1_(0), buf_{}, key_{}, bufLen_(0), outLen_(0),
          keyLen_(0), initialized_(false), finalized_(false) {
        Init(kMaxDigestSize, nullptr, 0);
    }
    ~Blake2b() noexcept { Zeroize(); }

    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }

    bool Init(usize outLen = kMaxDigestSize, const void* key = nullptr,
              usize keyLen = 0) noexcept {
        Zeroize();
        initialized_ = false;
        finalized_ = false;
        if (outLen == 0 || outLen > kMaxDigestSize || keyLen > kMaxKeySize) {
            return false;
        }
        if (keyLen != 0 && key == nullptr) {
            return false;
        }
        outLen_ = outLen;
        keyLen_ = keyLen;
        detail::CryptoSecureZero(key_, sizeof(key_));
        if (keyLen != 0) {
            detail::CryptoCopy(key_, static_cast<const u8*>(key), keyLen);
        }
        Setup();
        return true;
    }

    void Reset() noexcept {
        if (initialized_) {
            Setup();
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
        while (size != 0) {
            if (bufLen_ == kBlockSize) {
                IncrementCounter(kBlockSize);
                Compress(buf_, false);
                bufLen_ = 0;
            }
            usize space = kBlockSize - bufLen_;
            usize take = size < space ? size : space;
            detail::CryptoCopy(buf_ + bufLen_, input, take);
            bufLen_ += take;
            input += take;
            size -= take;
        }
        return true;
    }

    bool Final(u8* out) noexcept {
        if (!initialized_ || finalized_ || out == nullptr) {
            return false;
        }
        IncrementCounter(static_cast<u64>(bufLen_));
        detail::CryptoZero(buf_ + bufLen_, kBlockSize - bufLen_);
        Compress(buf_, true);
        for (usize i = 0; i < outLen_; ++i) {
            unsigned shift = static_cast<unsigned>((i & 7u) * 8u);
            out[i] = static_cast<u8>(h_[i >> 3] >> shift);
        }
        detail::CryptoSecureZero(h_, sizeof(h_));
        detail::CryptoSecureZero(buf_, sizeof(buf_));
        finalized_ = true;
        return true;
    }

    usize DigestSize() const noexcept { return outLen_; }

private:
    void Setup() noexcept {
        for (usize i = 0; i < 8; ++i) {
            h_[i] = detail::kBlake2bIv[i];
        }
        h_[0] = static_cast<u64>(h_[0] ^ 0x01010000ull ^
                                 (static_cast<u64>(keyLen_) << 8) ^
                                 static_cast<u64>(outLen_));
        t0_ = 0;
        t1_ = 0;
        detail::CryptoSecureZero(buf_, sizeof(buf_));
        bufLen_ = 0;
        if (keyLen_ != 0) {
            detail::CryptoCopy(buf_, key_, keyLen_);
            bufLen_ = kBlockSize;
        }
        finalized_ = false;
        initialized_ = true;
    }

    void IncrementCounter(u64 inc) noexcept {
        t0_ = static_cast<u64>(t0_ + inc);
        if (t0_ < inc) {
            ++t1_;
        }
    }

    void Compress(const u8* block, bool last) noexcept {
        u64 m[16];
        for (usize i = 0; i < 16; ++i) {
            m[i] = detail::CryptoLoadLE64(block + i * 8);
        }
        u64 v[16];
        for (usize i = 0; i < 8; ++i) {
            v[i] = h_[i];
            v[i + 8] = detail::kBlake2bIv[i];
        }
        v[12] = static_cast<u64>(v[12] ^ t0_);
        v[13] = static_cast<u64>(v[13] ^ t1_);
        if (last) {
            v[14] = static_cast<u64>(~v[14]);
        }
        for (usize round = 0; round < 12; ++round) {
            const u8* s = detail::kBlake2Sigma[round];
            detail::Blake2bMix(v[0], v[4], v[8], v[12], m[s[0]], m[s[1]]);
            detail::Blake2bMix(v[1], v[5], v[9], v[13], m[s[2]], m[s[3]]);
            detail::Blake2bMix(v[2], v[6], v[10], v[14], m[s[4]], m[s[5]]);
            detail::Blake2bMix(v[3], v[7], v[11], v[15], m[s[6]], m[s[7]]);
            detail::Blake2bMix(v[0], v[5], v[10], v[15], m[s[8]], m[s[9]]);
            detail::Blake2bMix(v[1], v[6], v[11], v[12], m[s[10]], m[s[11]]);
            detail::Blake2bMix(v[2], v[7], v[8], v[13], m[s[12]], m[s[13]]);
            detail::Blake2bMix(v[3], v[4], v[9], v[14], m[s[14]], m[s[15]]);
        }
        for (usize i = 0; i < 8; ++i) {
            h_[i] = static_cast<u64>(h_[i] ^ v[i] ^ v[i + 8]);
        }
        detail::CryptoSecureZero(m, sizeof(m));
        detail::CryptoSecureZero(v, sizeof(v));
    }

    u64 h_[8];
    u64 t0_;
    u64 t1_;
    u8 buf_[kBlockSize];
    u8 key_[kMaxKeySize];
    usize bufLen_;
    usize outLen_;
    usize keyLen_;
    bool initialized_;
    bool finalized_;
};

inline bool Blake2bDigest(const void* data, usize size, u8* out,
                          usize outLen) noexcept {
    if (out == nullptr) {
        return false;
    }
    Blake2b hash;
    if (!hash.Init(outLen, nullptr, 0)) {
        return false;
    }
    if (!hash.Update(data, size)) {
        return false;
    }
    return hash.Final(out);
}

inline bool Blake2bKeyedDigest(const void* key, usize keyLen, const void* data,
                               usize size, u8* out, usize outLen) noexcept {
    if (out == nullptr) {
        return false;
    }
    Blake2b hash;
    if (!hash.Init(outLen, key, keyLen)) {
        return false;
    }
    if (!hash.Update(data, size)) {
        return false;
    }
    return hash.Final(out);
}

class Blake2s {
public:
    static constexpr usize kBlockSize = 64;
    static constexpr usize kMaxDigestSize = 32;
    static constexpr usize kMaxKeySize = 32;

    Blake2s() noexcept
        : h_{}, t0_(0), t1_(0), buf_{}, key_{}, bufLen_(0), outLen_(0),
          keyLen_(0), initialized_(false), finalized_(false) {
        Init(kMaxDigestSize, nullptr, 0);
    }
    ~Blake2s() noexcept { Zeroize(); }

    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }

    bool Init(usize outLen = kMaxDigestSize, const void* key = nullptr,
              usize keyLen = 0) noexcept {
        Zeroize();
        initialized_ = false;
        finalized_ = false;
        if (outLen == 0 || outLen > kMaxDigestSize || keyLen > kMaxKeySize) {
            return false;
        }
        if (keyLen != 0 && key == nullptr) {
            return false;
        }
        outLen_ = outLen;
        keyLen_ = keyLen;
        detail::CryptoSecureZero(key_, sizeof(key_));
        if (keyLen != 0) {
            detail::CryptoCopy(key_, static_cast<const u8*>(key), keyLen);
        }
        Setup();
        return true;
    }

    void Reset() noexcept {
        if (initialized_) {
            Setup();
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
        while (size != 0) {
            if (bufLen_ == kBlockSize) {
                IncrementCounter(static_cast<u32>(kBlockSize));
                Compress(buf_, false);
                bufLen_ = 0;
            }
            usize space = kBlockSize - bufLen_;
            usize take = size < space ? size : space;
            detail::CryptoCopy(buf_ + bufLen_, input, take);
            bufLen_ += take;
            input += take;
            size -= take;
        }
        return true;
    }

    bool Final(u8* out) noexcept {
        if (!initialized_ || finalized_ || out == nullptr) {
            return false;
        }
        IncrementCounter(static_cast<u32>(bufLen_));
        detail::CryptoZero(buf_ + bufLen_, kBlockSize - bufLen_);
        Compress(buf_, true);
        for (usize i = 0; i < outLen_; ++i) {
            unsigned shift = static_cast<unsigned>((i & 3u) * 8u);
            out[i] = static_cast<u8>(h_[i >> 2] >> shift);
        }
        detail::CryptoSecureZero(h_, sizeof(h_));
        detail::CryptoSecureZero(buf_, sizeof(buf_));
        finalized_ = true;
        return true;
    }

    usize DigestSize() const noexcept { return outLen_; }

private:
    void Setup() noexcept {
        for (usize i = 0; i < 8; ++i) {
            h_[i] = detail::kBlake2sIv[i];
        }
        h_[0] = static_cast<u32>(h_[0] ^ 0x01010000u ^
                                 (static_cast<u32>(keyLen_) << 8) ^
                                 static_cast<u32>(outLen_));
        t0_ = 0;
        t1_ = 0;
        detail::CryptoSecureZero(buf_, sizeof(buf_));
        bufLen_ = 0;
        if (keyLen_ != 0) {
            detail::CryptoCopy(buf_, key_, keyLen_);
            bufLen_ = kBlockSize;
        }
        finalized_ = false;
        initialized_ = true;
    }

    void IncrementCounter(u32 inc) noexcept {
        u32 previous = t0_;
        t0_ = static_cast<u32>(t0_ + inc);
        if (t0_ < previous) {
            ++t1_;
        }
    }

    void Compress(const u8* block, bool last) noexcept {
        u32 m[16];
        for (usize i = 0; i < 16; ++i) {
            m[i] = detail::CryptoLoadLE32(block + i * 4);
        }
        u32 v[16];
        for (usize i = 0; i < 8; ++i) {
            v[i] = h_[i];
            v[i + 8] = detail::kBlake2sIv[i];
        }
        v[12] = static_cast<u32>(v[12] ^ t0_);
        v[13] = static_cast<u32>(v[13] ^ t1_);
        if (last) {
            v[14] = static_cast<u32>(~v[14]);
        }
        for (usize round = 0; round < 10; ++round) {
            const u8* s = detail::kBlake2Sigma[round];
            detail::Blake2sMix(v[0], v[4], v[8], v[12], m[s[0]], m[s[1]]);
            detail::Blake2sMix(v[1], v[5], v[9], v[13], m[s[2]], m[s[3]]);
            detail::Blake2sMix(v[2], v[6], v[10], v[14], m[s[4]], m[s[5]]);
            detail::Blake2sMix(v[3], v[7], v[11], v[15], m[s[6]], m[s[7]]);
            detail::Blake2sMix(v[0], v[5], v[10], v[15], m[s[8]], m[s[9]]);
            detail::Blake2sMix(v[1], v[6], v[11], v[12], m[s[10]], m[s[11]]);
            detail::Blake2sMix(v[2], v[7], v[8], v[13], m[s[12]], m[s[13]]);
            detail::Blake2sMix(v[3], v[4], v[9], v[14], m[s[14]], m[s[15]]);
        }
        for (usize i = 0; i < 8; ++i) {
            h_[i] = static_cast<u32>(h_[i] ^ v[i] ^ v[i + 8]);
        }
        detail::CryptoSecureZero(m, sizeof(m));
        detail::CryptoSecureZero(v, sizeof(v));
    }

    u32 h_[8];
    u32 t0_;
    u32 t1_;
    u8 buf_[kBlockSize];
    u8 key_[kMaxKeySize];
    usize bufLen_;
    usize outLen_;
    usize keyLen_;
    bool initialized_;
    bool finalized_;
};

inline bool Blake2sDigest(const void* data, usize size, u8* out,
                          usize outLen) noexcept {
    if (out == nullptr) {
        return false;
    }
    Blake2s hash;
    if (!hash.Init(outLen, nullptr, 0)) {
        return false;
    }
    if (!hash.Update(data, size)) {
        return false;
    }
    return hash.Final(out);
}

inline bool Blake2sKeyedDigest(const void* key, usize keyLen, const void* data,
                               usize size, u8* out, usize outLen) noexcept {
    if (out == nullptr) {
        return false;
    }
    Blake2s hash;
    if (!hash.Init(outLen, key, keyLen)) {
        return false;
    }
    if (!hash.Update(data, size)) {
        return false;
    }
    return hash.Final(out);
}

} // namespace ftl::sf
