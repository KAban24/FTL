#pragma once

// Keccak-f[1600], SHA3-224/256/384/512, SHAKE128/256 XOF and HMAC-SHA3 (FIPS 202).
// Keccak-f[1600], SHA3, SHAKE и HMAC-SHA3; потоковые и одноразовые вызовы.
// HMAC key material/state is wiped on destruction and by Zeroize();
// caller-owned key buffers are not modified or wiped.

#include "crypto_detail.hpp"

namespace ftl::sf {

namespace detail {

inline constexpr u64 kKeccakRoundConstants[24] = {
    0x0000000000000001ull, 0x0000000000008082ull,
    0x800000000000808Aull, 0x8000000080008000ull,
    0x000000000000808Bull, 0x0000000080000001ull,
    0x8000000080008081ull, 0x8000000000008009ull,
    0x000000000000008Aull, 0x0000000000000088ull,
    0x0000000080008009ull, 0x000000008000000Aull,
    0x000000008000808Bull, 0x800000000000008Bull,
    0x8000000000008089ull, 0x8000000000008003ull,
    0x8000000000008002ull, 0x8000000000000080ull,
    0x000000000000800Aull, 0x800000008000000Aull,
    0x8000000080008081ull, 0x8000000000008080ull,
    0x0000000080000001ull, 0x8000000080008008ull
};

// rho offsets indexed by x + 5 * y.
inline constexpr unsigned kKeccakRho[25] = {
    0, 1, 62, 28, 27,
    36, 44, 6, 55, 20,
    3, 10, 43, 25, 39,
    41, 45, 15, 21, 8,
    18, 2, 61, 56, 14
};

inline u64 KeccakRotl64(u64 value, unsigned shift) noexcept {
    if (shift == 0) {
        return value;
    }
    return static_cast<u64>((value << shift) | (value >> (64u - shift)));
}

// Scalar round temporaries live in locals and compiler-managed spills and are
// not explicitly scrubbed; the sponge state is wiped by Zeroize/destructor.
inline void KeccakF1600(u64 state[25]) noexcept {
    u64 b[25];
    u64 c[5];
    for (usize round = 0; round < 24; ++round) {
        c[0] = static_cast<u64>(state[0] ^ state[5] ^ state[10] ^
                                state[15] ^ state[20]);
        c[1] = static_cast<u64>(state[1] ^ state[6] ^ state[11] ^
                                state[16] ^ state[21]);
        c[2] = static_cast<u64>(state[2] ^ state[7] ^ state[12] ^
                                state[17] ^ state[22]);
        c[3] = static_cast<u64>(state[3] ^ state[8] ^ state[13] ^
                                state[18] ^ state[23]);
        c[4] = static_cast<u64>(state[4] ^ state[9] ^ state[14] ^
                                state[19] ^ state[24]);
        const u64 d0 = static_cast<u64>(c[4] ^ KeccakRotl64(c[1], 1));
        const u64 d1 = static_cast<u64>(c[0] ^ KeccakRotl64(c[2], 1));
        const u64 d2 = static_cast<u64>(c[1] ^ KeccakRotl64(c[3], 1));
        const u64 d3 = static_cast<u64>(c[2] ^ KeccakRotl64(c[4], 1));
        const u64 d4 = static_cast<u64>(c[3] ^ KeccakRotl64(c[0], 1));

        b[0] = static_cast<u64>(state[0] ^ d0);
        b[10] = KeccakRotl64(static_cast<u64>(state[1] ^ d1), 1);
        b[20] = KeccakRotl64(static_cast<u64>(state[2] ^ d2), 62);
        b[5] = KeccakRotl64(static_cast<u64>(state[3] ^ d3), 28);
        b[15] = KeccakRotl64(static_cast<u64>(state[4] ^ d4), 27);
        b[16] = KeccakRotl64(static_cast<u64>(state[5] ^ d0), 36);
        b[1] = KeccakRotl64(static_cast<u64>(state[6] ^ d1), 44);
        b[11] = KeccakRotl64(static_cast<u64>(state[7] ^ d2), 6);
        b[21] = KeccakRotl64(static_cast<u64>(state[8] ^ d3), 55);
        b[6] = KeccakRotl64(static_cast<u64>(state[9] ^ d4), 20);
        b[7] = KeccakRotl64(static_cast<u64>(state[10] ^ d0), 3);
        b[17] = KeccakRotl64(static_cast<u64>(state[11] ^ d1), 10);
        b[2] = KeccakRotl64(static_cast<u64>(state[12] ^ d2), 43);
        b[12] = KeccakRotl64(static_cast<u64>(state[13] ^ d3), 25);
        b[22] = KeccakRotl64(static_cast<u64>(state[14] ^ d4), 39);
        b[23] = KeccakRotl64(static_cast<u64>(state[15] ^ d0), 41);
        b[8] = KeccakRotl64(static_cast<u64>(state[16] ^ d1), 45);
        b[18] = KeccakRotl64(static_cast<u64>(state[17] ^ d2), 15);
        b[3] = KeccakRotl64(static_cast<u64>(state[18] ^ d3), 21);
        b[13] = KeccakRotl64(static_cast<u64>(state[19] ^ d4), 8);
        b[14] = KeccakRotl64(static_cast<u64>(state[20] ^ d0), 18);
        b[24] = KeccakRotl64(static_cast<u64>(state[21] ^ d1), 2);
        b[9] = KeccakRotl64(static_cast<u64>(state[22] ^ d2), 61);
        b[19] = KeccakRotl64(static_cast<u64>(state[23] ^ d3), 56);
        b[4] = KeccakRotl64(static_cast<u64>(state[24] ^ d4), 14);

        state[0] = static_cast<u64>(b[0] ^ ((~b[1]) & b[2]));
        state[1] = static_cast<u64>(b[1] ^ ((~b[2]) & b[3]));
        state[2] = static_cast<u64>(b[2] ^ ((~b[3]) & b[4]));
        state[3] = static_cast<u64>(b[3] ^ ((~b[4]) & b[0]));
        state[4] = static_cast<u64>(b[4] ^ ((~b[0]) & b[1]));
        state[5] = static_cast<u64>(b[5] ^ ((~b[6]) & b[7]));
        state[6] = static_cast<u64>(b[6] ^ ((~b[7]) & b[8]));
        state[7] = static_cast<u64>(b[7] ^ ((~b[8]) & b[9]));
        state[8] = static_cast<u64>(b[8] ^ ((~b[9]) & b[5]));
        state[9] = static_cast<u64>(b[9] ^ ((~b[5]) & b[6]));
        state[10] = static_cast<u64>(b[10] ^ ((~b[11]) & b[12]));
        state[11] = static_cast<u64>(b[11] ^ ((~b[12]) & b[13]));
        state[12] = static_cast<u64>(b[12] ^ ((~b[13]) & b[14]));
        state[13] = static_cast<u64>(b[13] ^ ((~b[14]) & b[10]));
        state[14] = static_cast<u64>(b[14] ^ ((~b[10]) & b[11]));
        state[15] = static_cast<u64>(b[15] ^ ((~b[16]) & b[17]));
        state[16] = static_cast<u64>(b[16] ^ ((~b[17]) & b[18]));
        state[17] = static_cast<u64>(b[17] ^ ((~b[18]) & b[19]));
        state[18] = static_cast<u64>(b[18] ^ ((~b[19]) & b[15]));
        state[19] = static_cast<u64>(b[19] ^ ((~b[15]) & b[16]));
        state[20] = static_cast<u64>(b[20] ^ ((~b[21]) & b[22]));
        state[21] = static_cast<u64>(b[21] ^ ((~b[22]) & b[23]));
        state[22] = static_cast<u64>(b[22] ^ ((~b[23]) & b[24]));
        state[23] = static_cast<u64>(b[23] ^ ((~b[24]) & b[20]));
        state[24] = static_cast<u64>(b[24] ^ ((~b[20]) & b[21]));
        state[0] = static_cast<u64>(state[0] ^ kKeccakRoundConstants[round]);
    }
}

inline void KeccakAbsorbBytes(u64 state[25], usize pos, const u8* input,
                              usize size) noexcept {
    usize offset = 0;
    while (offset < size && ((pos + offset) & 7u) != 0) {
        usize index = pos + offset;
        state[index >> 3] ^= static_cast<u64>(input[offset])
                             << static_cast<unsigned>((index & 7u) * 8u);
        ++offset;
    }
    while (size - offset >= 8) {
        usize index = pos + offset;
        state[index >> 3] ^= CryptoLoadLE64(input + offset);
        offset += 8;
    }
    while (offset < size) {
        usize index = pos + offset;
        state[index >> 3] ^= static_cast<u64>(input[offset])
                             << static_cast<unsigned>((index & 7u) * 8u);
        ++offset;
    }
}

inline u64 KeccakLoadLane(const u8* block, usize lane) noexcept {
    return CryptoLoadLE64(block + lane * 8);
}

} // namespace detail

// Sponge with Rate-byte block and Domain separation byte (0x06 SHA3, 0x1F SHAKE).
template <usize Rate, u8 Domain>
class KeccakSponge {
public:
    static constexpr usize kRate = Rate;
    static constexpr usize kBlockSize = Rate;
    static constexpr usize kStateSize = 200;
    static_assert(Rate > 0 && Rate <= 200 && (Rate % 8) == 0,
                  "invalid Keccak rate");

    KeccakSponge() noexcept { Init(); }
    ~KeccakSponge() noexcept { Zeroize(); }

    void Init() noexcept {
        for (usize i = 0; i < 25; ++i) {
            state_[i] = 0;
        }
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
        if (pos_ == Rate) {
            detail::KeccakF1600(state_);
            pos_ = 0;
        }
        if (pos_ != 0) {
            usize space = Rate - pos_;
            usize take = size < space ? size : space;
            detail::KeccakAbsorbBytes(state_, pos_, input, take);
            pos_ += take;
            input += take;
            size -= take;
            if (pos_ == Rate && size != 0) {
                detail::KeccakF1600(state_);
                pos_ = 0;
            }
        }
        if (pos_ == 0 && size >= Rate) {
            while (size >= Rate) {
                for (usize lane = 0; lane < Rate / 8; ++lane) {
                    state_[lane] ^= detail::CryptoLoadLE64(input + lane * 8);
                }
                input += Rate;
                size -= Rate;
                pos_ = Rate;
                if (size != 0) {
                    detail::KeccakF1600(state_);
                    pos_ = 0;
                }
            }
        }
        if (size != 0) {
            detail::KeccakAbsorbBytes(state_, pos_, input, size);
            pos_ += size;
        }
        return true;
    }

    bool Finalize() noexcept {
        if (finalized_) {
            return false;
        }
        // A message whose length is a multiple of Rate leaves pos_ == Rate
        // because Update defers the final permutation until more input arrives.
        if (pos_ == Rate) {
            detail::KeccakF1600(state_);
            pos_ = 0;
        }
        usize padIndex = pos_;
        state_[padIndex >> 3] ^= static_cast<u64>(Domain)
                                << static_cast<unsigned>((padIndex & 7u) * 8u);
        usize lastIndex = Rate - 1;
        state_[lastIndex >> 3] ^= 0x80ull
                                  << static_cast<unsigned>((lastIndex & 7u) * 8u);
        detail::KeccakF1600(state_);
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
        usize produced = 0;
        while (produced < outLen) {
            if (pos_ == Rate) {
                detail::KeccakF1600(state_);
                pos_ = 0;
            }
            usize space = Rate - pos_;
            usize remaining = outLen - produced;
            usize take = remaining < space ? remaining : space;
            usize offset = 0;
            while (offset < take && ((pos_ + offset) & 7u) != 0) {
                usize index = pos_ + offset;
                out[produced + offset] =
                    static_cast<u8>(state_[index >> 3] >>
                                    static_cast<unsigned>((index & 7u) * 8u));
                ++offset;
            }
            while (take - offset >= 8) {
                usize index = pos_ + offset;
                detail::CryptoStoreLE64(out + produced + offset,
                                        state_[index >> 3]);
                offset += 8;
            }
            while (offset < take) {
                usize index = pos_ + offset;
                out[produced + offset] =
                    static_cast<u8>(state_[index >> 3] >>
                                    static_cast<unsigned>((index & 7u) * 8u));
                ++offset;
            }
            pos_ += take;
            produced += take;
        }
        return true;
    }

    bool Final(u8* out, usize outLen) noexcept {
        return Finalize() && Squeeze(out, outLen);
    }

    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }

private:
    u64 state_[25];
    usize pos_;
    bool finalized_;
};

template <usize OutLen, usize Rate, u8 Domain>
class Sha3Core {
public:
    static constexpr usize kDigestSize = OutLen;
    static constexpr usize kBlockSize = Rate;

    Sha3Core() noexcept { Init(); }
    ~Sha3Core() noexcept { Zeroize(); }

    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }
    void Init() noexcept { sponge_.Init(); }
    void Reset() noexcept { sponge_.Reset(); }

    bool Update(const void* data, usize size) noexcept {
        return sponge_.Update(data, size);
    }

    bool Final(u8* out) noexcept {
        if (out == nullptr) {
            return false;
        }
        return sponge_.Final(out, OutLen);
    }

    static bool Compute(const void* data, usize size, u8* out) noexcept {
        if (out == nullptr) {
            return false;
        }
        Sha3Core hash;
        if (!hash.Update(data, size)) {
            return false;
        }
        return hash.Final(out);
    }

private:
    KeccakSponge<Rate, Domain> sponge_;
};

using Sha3_224 = Sha3Core<28, 144, 0x06>;
using Sha3_256 = Sha3Core<32, 136, 0x06>;
using Sha3_384 = Sha3Core<48, 104, 0x06>;
using Sha3_512 = Sha3Core<64, 72, 0x06>;
using Shake128 = KeccakSponge<168, 0x1F>;
using Shake256 = KeccakSponge<136, 0x1F>;

inline bool Sha3_224Digest(const void* data, usize size, u8* out) noexcept {
    return Sha3_224::Compute(data, size, out);
}
inline bool Sha3_256Digest(const void* data, usize size, u8* out) noexcept {
    return Sha3_256::Compute(data, size, out);
}
inline bool Sha3_384Digest(const void* data, usize size, u8* out) noexcept {
    return Sha3_384::Compute(data, size, out);
}
inline bool Sha3_512Digest(const void* data, usize size, u8* out) noexcept {
    return Sha3_512::Compute(data, size, out);
}

inline bool Shake128Xof(const void* data, usize size, u8* out,
                        usize outLen) noexcept {
    if (out == nullptr && outLen != 0) {
        return false;
    }
    Shake128 shake;
    if (!shake.Update(data, size)) {
        return false;
    }
    return shake.Final(out, outLen);
}

inline bool Shake256Xof(const void* data, usize size, u8* out,
                        usize outLen) noexcept {
    if (out == nullptr && outLen != 0) {
        return false;
    }
    Shake256 shake;
    if (!shake.Update(data, size)) {
        return false;
    }
    return shake.Final(out, outLen);
}

template <typename Hash>
class HmacSha3 {
public:
    static constexpr usize kDigestSize = Hash::kDigestSize;
    static constexpr usize kBlockSize = Hash::kBlockSize;

    HmacSha3() noexcept : inner_(), ipad_{}, opad_{}, initialized_(false),
                          finalized_(false) {}

    ~HmacSha3() noexcept { Zeroize(); }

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
            u8 hashed[kDigestSize];
            if (!Hash::Compute(key, keyLen, hashed)) {
                detail::CryptoSecureZero(hashed, sizeof(hashed));
                detail::CryptoSecureZero(keyBlock, sizeof(keyBlock));
                return false;
            }
            detail::CryptoCopy(keyBlock, hashed, kDigestSize);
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
        u8 innerDigest[kDigestSize];
        if (!inner_.Final(innerDigest)) {
            detail::CryptoSecureZero(innerDigest, sizeof(innerDigest));
            return false;
        }
        Hash outer;
        bool ok = outer.Update(opad_, kBlockSize) &&
                  outer.Update(innerDigest, kDigestSize) &&
                  outer.Final(mac);
        detail::CryptoSecureZero(innerDigest, sizeof(innerDigest));
        if (!ok) {
            Zeroize();
        }
        finalized_ = ok;
        return ok;
    }

    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }

    bool IsInitialized() const noexcept { return initialized_; }

    static bool Compute(const void* key, usize keyLen, const void* data,
                        usize dataLen, u8* mac) noexcept {
        HmacSha3 hmac;
        if (!hmac.Init(key, keyLen)) {
            return false;
        }
        if (!hmac.Update(data, dataLen)) {
            return false;
        }
        bool ok = hmac.Final(mac);
        hmac.Zeroize();
        return ok;
    }

private:
    Hash inner_;
    u8 ipad_[kBlockSize];
    u8 opad_[kBlockSize];
    bool initialized_;
    bool finalized_;
};

using HmacSha3_224 = HmacSha3<Sha3_224>;
using HmacSha3_256 = HmacSha3<Sha3_256>;
using HmacSha3_384 = HmacSha3<Sha3_384>;
using HmacSha3_512 = HmacSha3<Sha3_512>;

inline bool HmacSha3_256Digest(const void* key, usize keyLen,
                               const void* data, usize dataLen,
                               u8* mac) noexcept {
    return HmacSha3_256::Compute(key, keyLen, data, dataLen, mac);
}

} // namespace ftl::sf
