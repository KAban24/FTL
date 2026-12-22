#pragma once

// Experimental freestanding non-crypto PRNG (xoshiro256**) with entropy mixing.
// Not suitable for cryptographic keys or secrets.

#include "../types.hpp"
#include "timer.hpp"

namespace ftl::osdev {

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
        Uint64 z = entropy ^ readCycles();
        state_[0] ^= splitMix64(z);
        state_[1] ^= splitMix64(z);
        state_[2] ^= splitMix64(z);
        state_[3] ^= splitMix64(z);
        if ((state_[0] | state_[1] | state_[2] | state_[3]) == 0) {
            state_[0] = 1;
        }
    }

    Uint64 nextU64() noexcept {
        const Uint64 result = rotl(state_[1] * 5ULL, 7u) * 9ULL;
        const Uint64 t = state_[1] << 17u;
        state_[2] ^= state_[0];
        state_[3] ^= state_[1];
        state_[1] ^= state_[2];
        state_[0] ^= state_[3];
        state_[2] ^= t;
        state_[3] = rotl(state_[3], 45u);
        return result;
    }

    Uint32 nextU32() noexcept {
        return static_cast<Uint32>(nextU64() >> 32u);
    }

    Uint64 range(Uint64 low, Uint64 high) noexcept {
        if (high <= low) {
            return low;
        }
        return low + (nextU64() % (high - low + 1ULL));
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
    static Uint64 rotl(Uint64 x, unsigned k) noexcept {
        return (x << k) | (x >> (64u - k));
    }

    static Uint64 splitMix64(Uint64& state) noexcept {
        state += 0x9E3779B97F4A7C15ULL;
        Uint64 z = state;
        z = (z ^ (z >> 30u)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27u)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31u);
    }

    Uint64 state_[4]{1, 2, 3, 4};
};

} // namespace ftl::osdev
