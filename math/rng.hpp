#pragma once

// FTL math random generators: deterministic PCG32, xoshiro256**, uniform
// adapters and normally distributed sampling (Box-Muller). No global state.
// FTL math ГПСЧ: детерминированные PCG32, xoshiro256**, равномерные адаптеры
// и нормальное распределение (Бокс-Мюллер). Без глобального состояния.

#include "../types.hpp"
#include "core.hpp"

namespace ftl::ma::rng {

namespace detail {

// SplitMix64 mixing step used to expand seeds into xoshiro state words.
inline constexpr Uint64 SplitMix64Next(Uint64& state) noexcept {
    state += 0x9e3779b97f4a7c15ull;
    Uint64 z = state;
    z = (z ^ (z >> 30u)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27u)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31u);
}

} // namespace detail

// PCG32 (O'Neill): XSH-RR output, 64-bit LCG state, odd increment.
// Default Seed() uses the standard pcg32 demo constants.
struct Pcg32 {
private:
    Uint64 State_ = 0u;
    Uint64 Inc_ = 1u;

public:
    constexpr Pcg32() noexcept {
        InitState(0x853c49e6748fea9bull, 0xda3e39cb94b95bdbull);
    }
    explicit constexpr Pcg32(Uint64 seed) noexcept {
        InitState(seed, 0xda3e39cb94b95bdbull);
    }
    constexpr Pcg32(Uint64 seed, Uint64 stream) noexcept {
        InitState(seed, stream);
    }

    // Matches pcg32_srandom_r: state = 0, inc = (seq << 1) | 1, advance,
    // add initstate, advance once more.
    constexpr void InitState(Uint64 initState, Uint64 initSeq) noexcept {
        State_ = 0u;
        Inc_ = (initSeq << 1u) | 1u;
        (void)NextU32();
        State_ += initState;
        (void)NextU32();
    }

    constexpr void Seed(Uint64 seed = 0x853c49e6748fea9bull,
                        Uint64 stream = 0xda3e39cb94b95bdbull) noexcept {
        InitState(seed, stream);
    }

    constexpr Uint32 NextU32() noexcept {
        const Uint64 oldState = State_;
        State_ = oldState * 6364136223846793005ull + Inc_;
        const Uint32 xorshifted = static_cast<Uint32>(((oldState >> 18u) ^ oldState) >> 27u);
        const Uint32 rot = static_cast<Uint32>(oldState >> 59u);
        return (xorshifted >> rot) | (xorshifted << ((0u - rot) & 31u));
    }

    constexpr Uint32 Next() noexcept {
        return NextU32();
    }

    constexpr Uint64 NextU64() noexcept {
        const Uint32 low = NextU32();
        const Uint32 high = NextU32();
        return (static_cast<Uint64>(high) << 32u) | static_cast<Uint64>(low);
    }

    // [0, 1) with 24 bits of precision.
    constexpr float NextFloat() noexcept {
        return static_cast<float>(NextU32() >> 8u) * (1.0f / 16777216.0f);
    }

    // [0, 1) with 53 bits of precision.
    constexpr double NextDouble() noexcept {
        const Uint64 high = static_cast<Uint64>(NextU32()) << 32u;
        const Uint64 bits = high | static_cast<Uint64>(NextU32());
        return static_cast<double>(bits >> 11u) * (1.0 / 9007199254740992.0);
    }

    // Unbiased bounded integer in [0, bound) via rejection sampling.
    constexpr Uint32 BoundedU32(Uint32 bound) noexcept {
        if (bound == 0u) {
            FTL_MA_WARN_AT("FTL-MA-11",
                           "Pcg32::BoundedU32 received zero bound; returning 0",
                           "Pcg32::BoundedU32 получил нулевую границу; возвращён 0");
            return 0u;
        }
        const Uint32 threshold = static_cast<Uint32>(0u - bound) % bound;
        for (;;) {
            const Uint32 value = NextU32();
            if (value >= threshold) {
                return value % bound;
            }
        }
    }

    // Unbiased bounded integer in [0, bound) for 64-bit range.
    constexpr Uint64 Bounded(Uint64 bound) noexcept {
        if (bound == 0u) {
            FTL_MA_WARN_AT("FTL-MA-11",
                           "Pcg32::Bounded received zero bound; returning 0",
                           "Pcg32::Bounded получил нулевую границу; возвращён 0");
            return 0u;
        }
        const Uint64 threshold = (0ull - bound) % bound;
        for (;;) {
            const Uint64 value = NextU64();
            if (value >= threshold) {
                return value % bound;
            }
        }
    }

    constexpr Uint64 State() const noexcept { return State_; }
    constexpr Uint64 Inc() const noexcept { return Inc_; }
};

// xoshiro256** (Blackman & Vigna). State must not be all zero.
struct Xoshiro256ss {
private:
    Uint64 State_[4] = {0x910a2dec89025cc1ull, 0xbeeb8da1658eec67ull,
                        0xf893a2eefb32555eull, 0x71c18690ee42c90bull};

    static constexpr Uint64 Rotl(Uint64 value, int shift) noexcept {
        return (value << shift) | (value >> (64 - shift));
    }

public:
    constexpr Xoshiro256ss() noexcept {
        Seed(1u);
    }
    explicit constexpr Xoshiro256ss(Uint64 seed) noexcept {
        Seed(seed);
    }

    // Expands seed with SplitMix64 into the four state words.
    constexpr void Seed(Uint64 seed) noexcept {
        Uint64 sm = seed;
        for (int i = 0; i < 4; ++i) {
            State_[i] = detail::SplitMix64Next(sm);
        }
    }

    constexpr void Seed4(Uint64 s0, Uint64 s1, Uint64 s2, Uint64 s3) noexcept {
        State_[0] = s0;
        State_[1] = s1;
        State_[2] = s2;
        State_[3] = s3;
        if ((s0 | s1 | s2 | s3) == 0u) {
            Seed(1u);
        }
    }

    constexpr Uint64 NextU64() noexcept {
        const Uint64 result = Rotl(State_[1] * 5u, 7) * 9u;
        const Uint64 t = State_[1] << 17u;
        State_[2] ^= State_[0];
        State_[3] ^= State_[1];
        State_[1] ^= State_[2];
        State_[0] ^= State_[3];
        State_[2] ^= t;
        State_[3] = Rotl(State_[3], 45);
        return result;
    }

    constexpr Uint64 Next() noexcept {
        return NextU64();
    }

    constexpr Uint32 NextU32() noexcept {
        return static_cast<Uint32>(NextU64() >> 32u);
    }

    constexpr float NextFloat() noexcept {
        return static_cast<float>(NextU64() >> 40u) * (1.0f / 16777216.0f);
    }

    constexpr double NextDouble() noexcept {
        return static_cast<double>(NextU64() >> 11u) * (1.0 / 9007199254740992.0);
    }

    constexpr Uint32 BoundedU32(Uint32 bound) noexcept {
        if (bound == 0u) {
            FTL_MA_WARN_AT("FTL-MA-11",
                           "Xoshiro256ss::BoundedU32 received zero bound; returning 0",
                           "Xoshiro256ss::BoundedU32 получил нулевую границу; возвращён 0");
            return 0u;
        }
        const Uint32 threshold = static_cast<Uint32>(0u - bound) % bound;
        for (;;) {
            const Uint32 value = NextU32();
            if (value >= threshold) {
                return value % bound;
            }
        }
    }

    constexpr Uint64 Bounded(Uint64 bound) noexcept {
        if (bound == 0u) {
            FTL_MA_WARN_AT("FTL-MA-11",
                           "Xoshiro256ss::Bounded received zero bound; returning 0",
                           "Xoshiro256ss::Bounded получил нулевую границу; возвращён 0");
            return 0u;
        }
        const Uint64 threshold = (0ull - bound) % bound;
        for (;;) {
            const Uint64 value = NextU64();
            if (value >= threshold) {
                return value % bound;
            }
        }
    }

    // Jumps 2^128 generator steps (standard xoshiro256** jump constants).
    constexpr void Jump() noexcept {
        const Uint64 kJump[4] = {
            0x180ec6d33cfd0abaull, 0xd5a61266f0c9392cull,
            0xa9582618e03fc9aaull, 0x39abdc4529b1661cull};
        Uint64 jumped[4] = {0u, 0u, 0u, 0u};
        for (int j = 0; j < 4; ++j) {
            for (int bit = 0; bit < 64; ++bit) {
                if (((kJump[j] >> bit) & 1u) != 0u) {
                    for (int i = 0; i < 4; ++i) {
                        jumped[i] ^= State_[i];
                    }
                }
                (void)NextU64();
            }
        }
        for (int i = 0; i < 4; ++i) {
            State_[i] = jumped[i];
        }
    }

    constexpr Uint64 State(int index) const noexcept {
        return State_[index & 3];
    }
};

// Maps a generator producing NextU64() to [0, 1).
template <typename Generator>
struct Uniform01 {
    Generator* Gen = nullptr;

    Uniform01() noexcept = default;
    explicit Uniform01(Generator& generator) noexcept : Gen(&generator) {}

    float Float() noexcept {
        if (Gen == nullptr) {
            FTL_MA_WARN_AT("FTL-MA-01",
                           "Uniform01 used without a bound generator; returning 0",
                           "Uniform01 использован без генератора; возвращён 0");
            return 0.0f;
        }
        return static_cast<float>(Gen->NextU64() >> 40u) * (1.0f / 16777216.0f);
    }
    double Double() noexcept {
        if (Gen == nullptr) {
            FTL_MA_WARN_AT("FTL-MA-01",
                           "Uniform01 used without a bound generator; returning 0",
                           "Uniform01 использован без генератора; возвращён 0");
            return 0.0;
        }
        return static_cast<double>(Gen->NextU64() >> 11u) * (1.0 / 9007199254740992.0);
    }
    float operator()() noexcept { return Float(); }
};

// Uniform float/double in [low, high]. Non-finite or reversed range is
// rejected by Reset()/constructor with a diagnostic; range becomes [0, 0].
template <typename Generator>
struct UniformRange {
    Generator* Gen = nullptr;
    float Low = 0.0f;
    float High = 0.0f;

    UniformRange() noexcept = default;
    UniformRange(Generator& generator, float low, float high) noexcept : Gen(&generator) {
        (void)Reset(low, high);
    }

    bool Reset(float low, float high) noexcept {
        if (!core::IsFinite(low) || !core::IsFinite(high) || high < low) {
            FTL_MA_WARN_AT("FTL-MA-07",
                           "UniformRange received non-finite or reversed bounds; using [0, 0]",
                           "UniformRange получил не-конечные или перевёрнутые границы; диапазон [0, 0]");
            Low = 0.0f;
            High = 0.0f;
            return false;
        }
        Low = low;
        High = high;
        return true;
    }

    float Float() noexcept {
        if (Gen == nullptr) {
            FTL_MA_WARN_AT("FTL-MA-01",
                           "UniformRange used without a bound generator; returning 0",
                           "UniformRange использован без генератора; возвращён 0");
            return 0.0f;
        }
        const double unit =
            static_cast<double>(Gen->NextU64() >> 40u) * (1.0 / 16777216.0);
        const double low = static_cast<double>(Low);
        const double high = static_cast<double>(High);
        double value = low + (high - low) * unit;
        if (!(value >= low)) {
            value = low;
        } else if (value > high) {
            value = high;
        }
        const float result = static_cast<float>(value);
        if (!core::IsFinite(result)) {
            return Low;
        }
        if (result < Low) {
            return Low;
        }
        if (result > High) {
            return High;
        }
        return result;
    }
    double Double() noexcept {
        if (Gen == nullptr) {
            FTL_MA_WARN_AT("FTL-MA-01",
                           "UniformRange used without a bound generator; returning 0",
                           "UniformRange использован без генератора; возвращён 0");
            return 0.0;
        }
        const double unit =
            static_cast<double>(Gen->NextU64() >> 11u) * (1.0 / 9007199254740992.0);
        const double low = static_cast<double>(Low);
        const double high = static_cast<double>(High);
        double value = low + (high - low) * unit;
        if (!(value >= low)) {
            value = low;
        } else if (value > high) {
            value = high;
        }
        return value;
    }
    float operator()() noexcept { return Float(); }
};

// Box-Muller transform: consumes two uniform draws and yields two independent
// standard normal samples. u1 is drawn from (0, 1] to keep log finite.
template <typename Generator>
inline void BoxMuller(Generator& generator, float& z0, float& z1) noexcept {
    Uniform01<Generator> uniform(generator);
    float u1 = 0.0f;
    do {
        u1 = uniform.Float();
    } while (!(u1 > 0.0f));
    const float u2 = uniform.Float();
    float sinValue = 0.0f;
    float cosValue = 0.0f;
    core::SinCos(core::kTwoPi * u2, sinValue, cosValue);
    const float radius = core::Sqrt(-2.0f * core::Log(u1));
    z0 = radius * cosValue;
    z1 = radius * sinValue;
}

// Stateful standard normal sampler caching the second Box-Muller sample.
template <typename Generator>
struct Normal {
    Generator* Gen = nullptr;
    bool HasSpare = false;
    float Spare = 0.0f;

    Normal() noexcept = default;
    explicit Normal(Generator& generator) noexcept : Gen(&generator) {}

    float Next() noexcept {
        if (Gen == nullptr) {
            FTL_MA_WARN_AT("FTL-MA-01",
                           "Normal used without a bound generator; returning 0",
                           "Normal использован без генератора; возвращён 0");
            return 0.0f;
        }
        if (HasSpare) {
            HasSpare = false;
            return Spare;
        }
        float z0 = 0.0f;
        float z1 = 0.0f;
        BoxMuller(*Gen, z0, z1);
        Spare = z1;
        HasSpare = true;
        return z0;
    }
    float operator()() noexcept { return Next(); }
};

} // namespace ftl::ma::rng
