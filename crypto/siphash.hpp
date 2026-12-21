#pragma once

// SipHash-c-d keyed MAC: SipHash-2-4 and SipHash-1-3.
// SipHash-c-d: SipHash-2-4 и SipHash-1-3, потоковое и одноразовое API.
// Internal key/state material is wiped on destruction and by Zeroize();
// caller-owned key buffers are not modified or wiped.

#include "crypto_detail.hpp"
#include "sha256.hpp"

namespace ftl::sf {

namespace detail {

inline u64 SipHashRotl(u64 value, unsigned shift) noexcept {
    return static_cast<u64>((value << shift) | (value >> (64u - shift)));
}

inline void SipHashRound(u64& v0, u64& v1, u64& v2, u64& v3) noexcept {
    v0 = static_cast<u64>(v0 + v1);
    v1 = SipHashRotl(v1, 13);
    v1 = static_cast<u64>(v1 ^ v0);
    v0 = SipHashRotl(v0, 32);
    v2 = static_cast<u64>(v2 + v3);
    v3 = SipHashRotl(v3, 16);
    v3 = static_cast<u64>(v3 ^ v2);
    v0 = static_cast<u64>(v0 + v3);
    v3 = SipHashRotl(v3, 21);
    v3 = static_cast<u64>(v3 ^ v0);
    v2 = static_cast<u64>(v2 + v1);
    v1 = SipHashRotl(v1, 17);
    v1 = static_cast<u64>(v1 ^ v2);
    v2 = SipHashRotl(v2, 32);
}

} // namespace detail

template <unsigned C, unsigned D>
class SipHashT {
public:
    static_assert(C >= 1 && D >= 1, "SipHash needs at least one round per phase");
    static constexpr usize kKeySize = 16;
    static constexpr usize kTagSize = 8;
    static constexpr usize kBlockSize = 8;

    SipHashT() noexcept
        : k0_(0), k1_(0), v0_(0), v1_(0), v2_(0), v3_(0), totalLen_(0),
          buf_{}, bufLen_(0), initialized_(false), finalized_(false) {}
    ~SipHashT() noexcept { Zeroize(); }

    bool Init(const void* key, usize keyLen = kKeySize) noexcept {
        Zeroize();
        initialized_ = false;
        finalized_ = false;
        if (key == nullptr || keyLen != kKeySize) {
            return false;
        }
        const u8* k = static_cast<const u8*>(key);
        k0_ = detail::CryptoLoadLE64(k);
        k1_ = detail::CryptoLoadLE64(k + 8);
        SetupState();
        initialized_ = true;
        return true;
    }

    // Restores the state right after Init; keeps the key.
    void Reset() noexcept {
        if (!initialized_) {
            return;
        }
        totalLen_ = 0;
        bufLen_ = 0;
        detail::CryptoSecureZero(buf_, sizeof(buf_));
        finalized_ = false;
        SetupState();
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
        if (static_cast<u64>(size) > 0xFFFFFFFFFFFFFFFFull - totalLen_) {
            return false;
        }
        totalLen_ = static_cast<u64>(totalLen_ + static_cast<u64>(size));
        const u8* input = static_cast<const u8*>(data);
        if (bufLen_ != 0) {
            usize need = kBlockSize - bufLen_;
            usize take = size < need ? size : need;
            detail::CryptoCopy(buf_ + bufLen_, input, take);
            bufLen_ += take;
            input += take;
            size -= take;
            if (bufLen_ == kBlockSize) {
                ProcessBlock(detail::CryptoLoadLE64(buf_));
                bufLen_ = 0;
            }
        }
        while (size >= kBlockSize) {
            ProcessBlock(detail::CryptoLoadLE64(input));
            input += kBlockSize;
            size -= kBlockSize;
        }
        if (size != 0) {
            detail::CryptoCopy(buf_, input, size);
            bufLen_ = size;
        }
        return true;
    }

    bool Final(u8* tag) noexcept {
        if (!initialized_ || finalized_ || tag == nullptr) {
            return false;
        }
        u64 last = static_cast<u64>((totalLen_ & 0xFFu) << 56);
        if (bufLen_ != 0) {
            const unsigned bits = static_cast<unsigned>(bufLen_ * 8u);
            const u64 mask = static_cast<u64>((1ull << bits) - 1ull);
            last = static_cast<u64>(
                last | (detail::CryptoLoadLE64(buf_) & mask));
        }
        ProcessBlock(last);
        v2_ = static_cast<u64>(v2_ ^ 0xFFull);
        for (unsigned round = 0; round < D; ++round) {
            detail::SipHashRound(v0_, v1_, v2_, v3_);
        }
        u64 result = static_cast<u64>(v0_ ^ v1_ ^ v2_ ^ v3_);
        detail::CryptoStoreLE64(tag, result);
        finalized_ = true;
        return true;
    }

    // Clears key and state material held by this object.
    void Zeroize() noexcept {
        detail::CryptoSecureZero(this, sizeof(*this));
    }

    bool IsInitialized() const noexcept { return initialized_; }

    static bool Compute(const void* key, usize keyLen, const void* message,
                        usize messageLen, u8* tag) noexcept {
        SipHashT hash;
        if (!hash.Init(key, keyLen)) {
            return false;
        }
        if (!hash.Update(message, messageLen)) {
            return false;
        }
        return hash.Final(tag);
    }

private:
    void SetupState() noexcept {
        v0_ = static_cast<u64>(0x736f6d6570736575ull ^ k0_);
        v1_ = static_cast<u64>(0x646f72616e646f6dull ^ k1_);
        v2_ = static_cast<u64>(0x6c7967656e657261ull ^ k0_);
        v3_ = static_cast<u64>(0x7465646279746573ull ^ k1_);
    }

    void ProcessBlock(u64 message) noexcept {
        v3_ = static_cast<u64>(v3_ ^ message);
        for (unsigned round = 0; round < C; ++round) {
            detail::SipHashRound(v0_, v1_, v2_, v3_);
        }
        v0_ = static_cast<u64>(v0_ ^ message);
    }

    u64 k0_;
    u64 k1_;
    u64 v0_;
    u64 v1_;
    u64 v2_;
    u64 v3_;
    u64 totalLen_;
    u8 buf_[kBlockSize];
    usize bufLen_;
    bool initialized_;
    bool finalized_;
};

using SipHash24 = SipHashT<2, 4>;
using SipHash13 = SipHashT<1, 3>;

inline bool SipHash24Mac(const void* key, usize keyLen, const void* message,
                         usize messageLen, u8* tag) noexcept {
    return SipHash24::Compute(key, keyLen, message, messageLen, tag);
}

inline bool SipHash13Mac(const void* key, usize keyLen, const void* message,
                         usize messageLen, u8* tag) noexcept {
    return SipHash13::Compute(key, keyLen, message, messageLen, tag);
}

inline bool SipHashVerify(const u8* tag, const u8* expected,
                          usize tagLen = 8) noexcept {
    if (tag == nullptr || expected == nullptr || tagLen == 0) {
        return false;
    }
    return ConstantTimeEqual(tag, expected, tagLen);
}

inline bool SipHash24Verify(const void* key, usize keyLen, const void* message,
                            usize messageLen, const u8* tag) noexcept {
    if (tag == nullptr) {
        return false;
    }
    u8 computed[8];
    if (!SipHash24::Compute(key, keyLen, message, messageLen, computed)) {
        detail::CryptoSecureZero(computed, sizeof(computed));
        return false;
    }
    bool ok = ConstantTimeEqual(computed, tag, 8);
    detail::CryptoSecureZero(computed, sizeof(computed));
    return ok;
}

inline bool SipHash13Verify(const void* key, usize keyLen, const void* message,
                            usize messageLen, const u8* tag) noexcept {
    if (tag == nullptr) {
        return false;
    }
    u8 computed[8];
    if (!SipHash13::Compute(key, keyLen, message, messageLen, computed)) {
        detail::CryptoSecureZero(computed, sizeof(computed));
        return false;
    }
    bool ok = ConstantTimeEqual(computed, tag, 8);
    detail::CryptoSecureZero(computed, sizeof(computed));
    return ok;
}

} // namespace ftl::sf
