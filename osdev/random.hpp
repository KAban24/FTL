#pragma once

// Freestanding OSDev RNG toolkit:
//   - hardwareEntropy() (x86_64 RDRAND / aarch64 RNDR when supported)
//   - rng (xoshiro256** non-crypto PRNG with unbiased Lemire range)
//   - chacha20Rng (RFC 8439 ChaCha20 CSPRNG for keys/ASLR/tokens)
// Zero CRT, zero syscalls, zero heap dependencies.

#include "../types.hpp"
#include "math.hpp"
#include "timer.hpp"

namespace ftl::osdev {

inline bool hardwareEntropy(Uint64& out) noexcept {
#if defined(__x86_64__) && defined(__RDRND__) && (defined(__GNUC__) || defined(__clang__))
    for (int attempt = 0; attempt < 10; ++attempt) {
        unsigned char ok = 0;
        Uint64 val = 0;
        __asm__ __volatile__("rdrand %0; setc %1" : "=r"(val), "=qm"(ok));
        if (ok != 0) {
            out = val;
            return true;
        }
    }
    out = 0;
    return false;
#elif defined(__aarch64__) && defined(__ARM_FEATURE_RNG) && (defined(__GNUC__) || defined(__clang__))
    Uint64 val = 0;
    unsigned int ok = 0;
    __asm__ __volatile__(
        "mrs %0, rndr\n"
        "cset %w1, ne"
        : "=r"(val), "=r"(ok));
    if (ok != 0) {
        out = val;
        return true;
    }
    out = 0;
    return false;
#else
    out = 0;
    return false;
#endif
}

class rng {
public:
    explicit rng(Uint64 seedValue = 0x9E3779B97F4A7C15ULL) noexcept {
        seed(seedValue);
    }

    void seed(Uint64 value) noexcept {
        Uint64 z = value;
        for (Size i = 0; i < 4; ++i) {
            state_[i] = splitMix64(z);
        }
        if ((state_[0] | state_[1] | state_[2] | state_[3]) == 0) {
            state_[0] = 1;
        }
    }

    void mixEntropy(Uint64 entropy) noexcept {
        Uint64 hw = 0;
        (void)hardwareEntropy(hw);
        Uint64 z = entropy ^ readCycles() ^ hw;
        state_[0] ^= splitMix64(z);
        state_[1] ^= splitMix64(z);
        state_[2] ^= splitMix64(z);
        state_[3] ^= splitMix64(z);
        if ((state_[0] | state_[1] | state_[2] | state_[3]) == 0) {
            state_[0] = 1;
        }
    }

    Uint64 nextU64() noexcept {
        const Uint64 result = math::rotl64(state_[1] * 5ULL, 7u) * 9ULL;
        const Uint64 t = state_[1] << 17u;
        state_[2] ^= state_[0];
        state_[3] ^= state_[1];
        state_[1] ^= state_[2];
        state_[0] ^= state_[3];
        state_[2] ^= t;
        state_[3] = math::rotl64(state_[3], 45u);
        return result;
    }

    Uint32 nextU32() noexcept {
        return static_cast<Uint32>(nextU64() >> 32u);
    }

    // Unbiased inclusive range [low, high] using Lemire's rejection method.
    Uint64 range(Uint64 low, Uint64 high) noexcept {
        if (high <= low) {
            return low;
        }
        const Uint64 span = high - low;
        if (span == 0xFFFFFFFFFFFFFFFFULL) {
            return nextU64();
        }
        const Uint64 bound = span + 1ULL;
        const Uint64 threshold = (0ULL - bound) % bound;
        for (;;) {
            const Uint64 x = nextU64();
#if defined(__SIZEOF_INT128__)
            const math::u128_t prod =
                static_cast<math::u128_t>(x) * static_cast<math::u128_t>(bound);
            const Uint64 lo = static_cast<Uint64>(prod);
            if (lo >= threshold) {
                return low + static_cast<Uint64>(prod >> 64u);
            }
#else
            const Uint64 hi = math::mulHighU64(x, bound);
            const Uint64 lo = x * bound;
            if (lo >= threshold) {
                return low + hi;
            }
#endif
        }
    }

    void fill(void* out, Size bytes) noexcept {
        Byte* dst = static_cast<Byte*>(out);
        Size i = 0;
        while (i + 8 <= bytes) {
            const Uint64 v = nextU64();
            const Byte* src = reinterpret_cast<const Byte*>(&v);
            for (Size k = 0; k < 8; ++k) {
                dst[i + k] = src[k];
            }
            i += 8;
        }
        if (i < bytes) {
            const Uint64 v = nextU64();
            const Byte* src = reinterpret_cast<const Byte*>(&v);
            for (Size k = 0; i < bytes; ++k, ++i) {
                dst[i] = src[k];
            }
        }
    }

private:
    static Uint64 splitMix64(Uint64& state) noexcept {
        state += 0x9E3779B97F4A7C15ULL;
        Uint64 z = state;
        z = (z ^ (z >> 30u)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27u)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31u);
    }

    Uint64 state_[4]{1, 2, 3, 4};
};

// Freestanding ChaCha20 CSPRNG (RFC 8439, 20 rounds).
class chacha20Rng {
public:
    constexpr chacha20Rng() noexcept = default;

    void seed(const Byte key[32], const Byte nonce[12],
              Uint32 counter = 0u) noexcept {
        // "expand 32-byte k"
        state_[0] = 0x61707865u;
        state_[1] = 0x3320646Eu;
        state_[2] = 0x79622D32u;
        state_[3] = 0x6B206574u;
        for (Size i = 0; i < 8; ++i) {
            state_[4 + i] = loadLe32(key + i * 4);
        }
        state_[12] = counter;
        state_[13] = loadLe32(nonce + 0);
        state_[14] = loadLe32(nonce + 4);
        state_[15] = loadLe32(nonce + 8);
        bufPos_ = 64u;
    }

    void reseed(const Byte entropy[32]) noexcept {
        for (Size i = 0; i < 8; ++i) {
            state_[4 + i] ^= loadLe32(entropy + i * 4);
        }
        bufPos_ = 64u;
    }

    void fill(void* out, Size bytes) noexcept {
        Byte* dst = static_cast<Byte*>(out);
        Size written = 0;
        while (written < bytes) {
            if (bufPos_ >= 64u) {
                refillBlock();
            }
            const Size avail = 64u - bufPos_;
            const Size take = (bytes - written) < avail ? (bytes - written) : avail;
            for (Size i = 0; i < take; ++i) {
                dst[written + i] = block_[bufPos_ + i];
            }
            bufPos_ += take;
            written += take;
        }
    }

    Uint64 nextU64() noexcept {
        Uint64 v = 0;
        fill(&v, sizeof(v));
        return v;
    }

    Uint32 nextU32() noexcept {
        Uint32 v = 0;
        fill(&v, sizeof(v));
        return v;
    }

private:
    static Uint32 loadLe32(const Byte* p) noexcept {
        return static_cast<Uint32>(p[0]) |
               (static_cast<Uint32>(p[1]) << 8u) |
               (static_cast<Uint32>(p[2]) << 16u) |
               (static_cast<Uint32>(p[3]) << 24u);
    }

    static void storeLe32(Byte* p, Uint32 v) noexcept {
        p[0] = static_cast<Byte>(v & 0xFFu);
        p[1] = static_cast<Byte>((v >> 8u) & 0xFFu);
        p[2] = static_cast<Byte>((v >> 16u) & 0xFFu);
        p[3] = static_cast<Byte>((v >> 24u) & 0xFFu);
    }

    static void quarterRound(Uint32& a, Uint32& b, Uint32& c, Uint32& d) noexcept {
        a += b; d ^= a; d = math::rotl32(d, 16u);
        c += d; b ^= c; b = math::rotl32(b, 12u);
        a += b; d ^= a; d = math::rotl32(d, 8u);
        c += d; b ^= c; b = math::rotl32(b, 7u);
    }

    void refillBlock() noexcept {
        Uint32 w[16]{};
        for (Size i = 0; i < 16; ++i) {
            w[i] = state_[i];
        }
        for (int r = 0; r < 10; ++r) {
            // Column rounds
            quarterRound(w[0], w[4], w[8], w[12]);
            quarterRound(w[1], w[5], w[9], w[13]);
            quarterRound(w[2], w[6], w[10], w[14]);
            quarterRound(w[3], w[7], w[11], w[15]);
            // Diagonal rounds
            quarterRound(w[0], w[5], w[10], w[15]);
            quarterRound(w[1], w[6], w[11], w[12]);
            quarterRound(w[2], w[7], w[8], w[13]);
            quarterRound(w[3], w[4], w[9], w[14]);
        }
        for (Size i = 0; i < 16; ++i) {
            storeLe32(block_ + i * 4, w[i] + state_[i]);
        }
        ++state_[12];
        bufPos_ = 0u;
    }

    Uint32 state_[16]{};
    Byte block_[64]{};
    Size bufPos_ = 64u;
};

} // namespace ftl::osdev
