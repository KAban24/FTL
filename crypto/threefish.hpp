#pragma once

// Threefish-256 and Threefish-512 tweakable block ciphers (Skein 1.3).
// Threefish-256 и Threefish-512: твикабельные блочные шифры (Skein 1.3).
// Internal key/tweak schedule and state are wiped on destruction and by
// Zeroize(); caller-owned key/tweak buffers are not modified or wiped.

#include "crypto_detail.hpp"

namespace ftl::sf {

namespace detail {

template <usize N>
struct ThreefishTraits;

template <>
struct ThreefishTraits<4> {
    static constexpr usize kRounds = 72;
    static constexpr usize kSubkeys = 19;
    static constexpr usize kPairs = 2;
    static constexpr u8 kRotation[8][kPairs] = {
        {14, 16}, {52, 57}, {23, 40}, {5, 37},
        {25, 33}, {46, 12}, {58, 22}, {32, 32}
    };
    static constexpr usize kPermutation[4] = {0, 3, 2, 1};
};

template <>
struct ThreefishTraits<8> {
    static constexpr usize kRounds = 72;
    static constexpr usize kSubkeys = 19;
    static constexpr usize kPairs = 4;
    static constexpr u8 kRotation[8][kPairs] = {
        {46, 36, 19, 37}, {33, 27, 14, 42}, {17, 49, 36, 39},
        {44, 9, 54, 56}, {39, 30, 34, 24}, {13, 50, 10, 17},
        {25, 29, 39, 43}, {8, 35, 56, 22}
    };
    static constexpr usize kPermutation[8] = {2, 1, 4, 7, 6, 5, 0, 3};
};

inline constexpr u64 kThreefishC240 = 0x1BD11BDAA9FC1A22ull;

inline u64 ThreefishRotl(u64 value, unsigned shift) noexcept {
    return static_cast<u64>((value << shift) | (value >> (64u - shift)));
}

inline u64 ThreefishRotr(u64 value, unsigned shift) noexcept {
    return static_cast<u64>((value >> shift) | (value << (64u - shift)));
}

} // namespace detail

template <usize N>
class ThreefishT {
public:
    using Traits = detail::ThreefishTraits<N>;
    static_assert(N == 4 || N == 8, "Threefish supports 256-bit and 512-bit blocks");
    static constexpr usize kBlockSize = N * 8;
    static constexpr usize kKeySize = N * 8;
    static constexpr usize kTweakSize = 16;
    static constexpr usize kRounds = Traits::kRounds;
    static constexpr usize kSubkeys = Traits::kSubkeys;

    ThreefishT() noexcept : subkeys_{}, initialized_(false) {}
    ~ThreefishT() noexcept { Zeroize(); }

    bool Init(const void* key, usize keyLen = kKeySize) noexcept {
        static constexpr u8 kZeroTweak[16] = {0};
        return InitSchedule(key, keyLen, kZeroTweak, kTweakSize);
    }

    bool Init(const void* key, usize keyLen, const void* tweak,
              usize tweakLen = kTweakSize) noexcept {
        return InitSchedule(key, keyLen, tweak, tweakLen);
    }

    bool IsInitialized() const noexcept { return initialized_; }

    bool EncryptBlock(const void* in, void* out) const noexcept {
        if (!initialized_ || in == nullptr || out == nullptr) {
            return false;
        }
        const u8* input = static_cast<const u8*>(in);
        u8* output = static_cast<u8*>(out);
        u64 x[N];
        for (usize i = 0; i < N; ++i) {
            x[i] = detail::CryptoLoadLE64(input + i * 8);
        }
        AddSubkey(x, 0);
        for (usize round = 0; round < kRounds; ++round) {
            MixRound(x, round % 8);
            Permute(x);
            if ((round % 4) == 3) {
                AddSubkey(x, round / 4 + 1);
            }
        }
        for (usize i = 0; i < N; ++i) {
            detail::CryptoStoreLE64(output + i * 8, x[i]);
        }
        detail::CryptoSecureZero(x, sizeof(x));
        return true;
    }

    bool DecryptBlock(const void* in, void* out) const noexcept {
        if (!initialized_ || in == nullptr || out == nullptr) {
            return false;
        }
        const u8* input = static_cast<const u8*>(in);
        u8* output = static_cast<u8*>(out);
        u64 x[N];
        for (usize i = 0; i < N; ++i) {
            x[i] = detail::CryptoLoadLE64(input + i * 8);
        }
        SubtractSubkey(x, kSubkeys - 1);
        for (usize round = kRounds; round > 0; --round) {
            usize index = round - 1;
            InvPermute(x);
            InvMixRound(x, index % 8);
            if ((index % 4) == 0) {
                SubtractSubkey(x, index / 4);
            }
        }
        for (usize i = 0; i < N; ++i) {
            detail::CryptoStoreLE64(output + i * 8, x[i]);
        }
        detail::CryptoSecureZero(x, sizeof(x));
        return true;
    }

    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }

private:
    bool InitSchedule(const void* key, usize keyLen, const void* tweak,
                      usize tweakLen) noexcept {
        Zeroize();
        initialized_ = false;
        if (key == nullptr || tweak == nullptr || keyLen != kKeySize ||
            tweakLen != kTweakSize) {
            return false;
        }
        const u8* kBytes = static_cast<const u8*>(key);
        const u8* tBytes = static_cast<const u8*>(tweak);
        u64 k[N + 1];
        for (usize i = 0; i < N; ++i) {
            k[i] = detail::CryptoLoadLE64(kBytes + i * 8);
        }
        u64 parity = detail::kThreefishC240;
        for (usize i = 0; i < N; ++i) {
            parity = static_cast<u64>(parity ^ k[i]);
        }
        k[N] = parity;
        u64 t[3];
        t[0] = detail::CryptoLoadLE64(tBytes);
        t[1] = detail::CryptoLoadLE64(tBytes + 8);
        t[2] = static_cast<u64>(t[0] ^ t[1]);
        for (usize s = 0; s < kSubkeys; ++s) {
            for (usize i = 0; i < N; ++i) {
                u64 value = k[(s + i) % (N + 1)];
                if (i == N - 3) {
                    value = static_cast<u64>(value + t[s % 3]);
                } else if (i == N - 2) {
                    value = static_cast<u64>(value + t[(s + 1) % 3]);
                } else if (i == N - 1) {
                    value = static_cast<u64>(value + static_cast<u64>(s));
                }
                subkeys_[s][i] = value;
            }
        }
        detail::CryptoSecureZero(k, sizeof(k));
        detail::CryptoSecureZero(t, sizeof(t));
        initialized_ = true;
        return true;
    }

    void AddSubkey(u64 x[N], usize s) const noexcept {
        for (usize i = 0; i < N; ++i) {
            x[i] = static_cast<u64>(x[i] + subkeys_[s][i]);
        }
    }

    void SubtractSubkey(u64 x[N], usize s) const noexcept {
        for (usize i = 0; i < N; ++i) {
            x[i] = static_cast<u64>(x[i] - subkeys_[s][i]);
        }
    }

    void MixRound(u64 x[N], usize rotationIndex) const noexcept {
        for (usize pair = 0; pair < Traits::kPairs; ++pair) {
            usize a = pair * 2;
            usize b = a + 1;
            x[a] = static_cast<u64>(x[a] + x[b]);
            unsigned shift = Traits::kRotation[rotationIndex][pair];
            x[b] = static_cast<u64>(
                detail::ThreefishRotl(x[b], shift) ^ x[a]);
        }
    }

    void InvMixRound(u64 x[N], usize rotationIndex) const noexcept {
        for (usize pair = 0; pair < Traits::kPairs; ++pair) {
            usize a = pair * 2;
            usize b = a + 1;
            unsigned shift = Traits::kRotation[rotationIndex][pair];
            u64 bValue = detail::ThreefishRotr(
                static_cast<u64>(x[b] ^ x[a]), shift);
            x[a] = static_cast<u64>(x[a] - bValue);
            x[b] = bValue;
        }
    }

    void Permute(u64 x[N]) const noexcept {
        u64 tmp[N];
        for (usize i = 0; i < N; ++i) {
            tmp[i] = x[Traits::kPermutation[i]];
        }
        for (usize i = 0; i < N; ++i) {
            x[i] = tmp[i];
        }
        detail::CryptoSecureZero(tmp, sizeof(tmp));
    }

    void InvPermute(u64 x[N]) const noexcept {
        u64 tmp[N];
        for (usize i = 0; i < N; ++i) {
            tmp[Traits::kPermutation[i]] = x[i];
        }
        for (usize i = 0; i < N; ++i) {
            x[i] = tmp[i];
        }
        detail::CryptoSecureZero(tmp, sizeof(tmp));
    }

    u64 subkeys_[kSubkeys][N];
    bool initialized_;
};

using Threefish256 = ThreefishT<4>;
using Threefish512 = ThreefishT<8>;

} // namespace ftl::sf
