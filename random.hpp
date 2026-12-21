#pragma once

// Fast deterministic PRNG plus cryptographic token helpers.
// Быстрый детерминированный ГПСЧ и криптографические токены.

#include "atomic.hpp"
#include "core/crypto.hpp"
#include "core/span.hpp"
#include "core/string.hpp"
#include "cstr.hpp"
#include "limits.hpp"
#include "memory.hpp"
#include "traits.hpp"
#include "types.hpp"
#include "utility.hpp"

namespace ftl::rng {

namespace detail {

inline constexpr Uint64 kGoldenGamma = 0x9e3779b97f4a7c15ull;
inline constexpr Uint64 kDefaultStream = 0xda3e39cb94b95bdbull;
inline constexpr double kTwoPi = 6.283185307179586476925286766559;

inline Uint64 DoubleBits(double value) noexcept {
    return __builtin_bit_cast(Uint64, value);
}

inline double DoubleFromBits(Uint64 bits) noexcept {
    return __builtin_bit_cast(double, bits);
}

inline bool IsFiniteDouble(double value) noexcept {
    return (DoubleBits(value) & 0x7ff0000000000000ull) !=
           0x7ff0000000000000ull;
}

inline bool IsFiniteFloat(float value) noexcept {
    const Uint32 bits = __builtin_bit_cast(Uint32, value);
    return (bits & 0x7f800000u) != 0x7f800000u;
}

inline float PreviousFloat(float value) noexcept {
    Uint32 bits = __builtin_bit_cast(Uint32, value);
    if ((bits & 0x7fffffffu) == 0u) {
        bits = 0x80000001u;
    } else if ((bits & 0x80000000u) == 0u) {
        --bits;
    } else {
        ++bits;
    }
    return __builtin_bit_cast(float, bits);
}

inline double PreviousDouble(double value) noexcept {
    Uint64 bits = __builtin_bit_cast(Uint64, value);
    if ((bits & 0x7fffffffffffffffull) == 0u) {
        bits = 0x8000000000000001ull;
    } else if ((bits & 0x8000000000000000ull) == 0u) {
        --bits;
    } else {
        ++bits;
    }
    return __builtin_bit_cast(double, bits);
}

inline Uint64 SplitMix64Next(Uint64& state) noexcept {
    state += kGoldenGamma;
    Uint64 z = state;
    z = (z ^ (z >> 30u)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27u)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31u);
}

inline double SqrtDouble(double value) noexcept {
    if (value <= 0.0) {
        return 0.0;
    }
    const Uint64 bits = DoubleBits(value);
    const Uint64 guessBits = (bits >> 1u) + 0x1ff8000000000000ull;
    double y = DoubleFromBits(guessBits);
    for (int i = 0; i < 6; ++i) {
        y = 0.5 * (y + value / y);
    }
    return y;
}

inline double LogDouble(double value) noexcept {
    Uint64 bits = DoubleBits(value);
    int exponent = static_cast<int>((bits >> 52u) & 0x7ffu) - 1023;
    if (exponent == -1023) {
        value *= 9007199254740992.0;
        bits = DoubleBits(value);
        exponent = static_cast<int>((bits >> 52u) & 0x7ffu) - 1023 - 53;
    }
    const Uint64 mantissa = bits & 0x000fffffffffffffull;
    double m = DoubleFromBits(mantissa | 0x3ff0000000000000ull);
    if (m > 1.41421356237309504880) {
        m *= 0.5;
        ++exponent;
    } else if (m < 0.70710678118654752440) {
        m *= 2.0;
        --exponent;
    }
    const double t = (m - 1.0) / (m + 1.0);
    const double u = t * t;
    double p = 1.0 / 25.0;
    p = p * u + 1.0 / 23.0;
    p = p * u + 1.0 / 21.0;
    p = p * u + 1.0 / 19.0;
    p = p * u + 1.0 / 17.0;
    p = p * u + 1.0 / 15.0;
    p = p * u + 1.0 / 13.0;
    p = p * u + 1.0 / 11.0;
    p = p * u + 1.0 / 9.0;
    p = p * u + 1.0 / 7.0;
    p = p * u + 1.0 / 5.0;
    p = p * u + 1.0 / 3.0;
    p = p * u + 1.0;
    const double lnM = 2.0 * t * p;
    return static_cast<double>(exponent) *
               0.693147180559945309417232121458176568 +
           lnM;
}

inline void SinCosDouble(double angle, double& sinOut,
                         double& cosOut) noexcept {
    const double kHalfPi = 1.570796326794896619231321691639751442;
    const double kHalfPiLow = 6.12323399573676603587e-17;
    int quadrant = static_cast<int>(angle / kHalfPi);
    if (quadrant < 0) {
        quadrant = 0;
    } else if (quadrant > 3) {
        quadrant = 3;
    }
    const double q = static_cast<double>(quadrant);
    const double r = (angle - q * kHalfPi) - q * kHalfPiLow;
    const double r2 = r * r;
    double sinPoly = 1.0 / 355687428096000.0;
    sinPoly = sinPoly * r2 - 1.0 / 1307674368000.0;
    sinPoly = sinPoly * r2 + 1.0 / 6227020800.0;
    sinPoly = sinPoly * r2 - 1.0 / 39916800.0;
    sinPoly = sinPoly * r2 + 1.0 / 362880.0;
    sinPoly = sinPoly * r2 - 1.0 / 5040.0;
    sinPoly = sinPoly * r2 + 1.0 / 120.0;
    sinPoly = sinPoly * r2 - 1.0 / 6.0;
    sinPoly = sinPoly * r2 + 1.0;
    const double s = r * sinPoly;
    double cosPoly = 1.0 / 20922789888000.0;
    cosPoly = cosPoly * r2 - 1.0 / 87178291200.0;
    cosPoly = cosPoly * r2 + 1.0 / 479001600.0;
    cosPoly = cosPoly * r2 - 1.0 / 3628800.0;
    cosPoly = cosPoly * r2 + 1.0 / 40320.0;
    cosPoly = cosPoly * r2 - 1.0 / 720.0;
    cosPoly = cosPoly * r2 + 1.0 / 24.0;
    cosPoly = cosPoly * r2 - 0.5;
    cosPoly = cosPoly * r2 + 1.0;
    const double c = cosPoly;
    switch (quadrant & 3) {
        case 0:
            sinOut = s;
            cosOut = c;
            break;
        case 1:
            sinOut = c;
            cosOut = -s;
            break;
        case 2:
            sinOut = -s;
            cosOut = -c;
            break;
        default:
            sinOut = -c;
            cosOut = s;
            break;
    }
}

inline constexpr char kLowerHex[] = "0123456789abcdef";
inline constexpr char kUpperHex[] = "0123456789ABCDEF";
inline constexpr char kDefaultTokenAlphabet[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";

inline bool AppendRandomChars(::ftl::string& out, const char* alphabet,
                              Uint32 alphabetLength, Size count,
                              bool cryptoSecure) noexcept;

} // namespace detail

// Small OS-backed cryptographic random adapter with method names matching
// Random where practical. Every operation reports failure explicitly.
// Небольшой адаптер криптослучайности ОС с методами в стиле Random.
struct SecureRandomAdapter {
    bool Fill(void* buffer, Size size) const noexcept {
        return ::ftl::crypto::SecureRandom::Fill(buffer, size);
    }

    bool Bytes(void* buffer, Size size) const noexcept {
        return Fill(buffer, size);
    }

    bool U32(Uint32* out) const noexcept {
        return ::ftl::crypto::SecureRandom::U32(out);
    }

    bool U64(Uint64* out) const noexcept {
        return ::ftl::crypto::SecureRandom::U64(out);
    }
};

// xoshiro256** wrapper with unbiased range sampling, distributions, shuffling
// and string/token helpers. Fast, non-cryptographic; use SecureRandom or
// Token/TokenString/UUIDv4 for secrets.
// Обёртка xoshiro256** с равномерными диапазонами, распределениями и токенами.
class Random {
public:
    // Auto-seeds from the OS CSPRNG; falls back to a mixed counter only if the
    // OS source is unavailable so the object remains usable.
    // Авто-сид из CSPRNG ОС; при отказе ОС используется смешанный счётчик.
    Random() noexcept {
        if (!SeedFromOS()) {
            static ::ftl::Atomic<Uint64> fallbackCounter{0x243f6a8885a308d3ull};
            const Uint64 sequence = fallbackCounter.fetch_add(
                1u, ::ftl::MemoryOrder::Relaxed);
            const UintPtr address = reinterpret_cast<UintPtr>(this);
            Seed(static_cast<Uint64>(address) ^ sequence,
                 detail::kDefaultStream);
        }
    }

    explicit Random(Uint64 seed) noexcept {
        Seed(seed, detail::kDefaultStream);
    }

    Random(Uint64 seed, Uint64 stream) noexcept {
        Seed(seed, stream);
    }

    static Random Seeded(Uint64 seed, Uint64 stream = detail::kDefaultStream) noexcept {
        return Random(seed, stream);
    }

    // Expands seed and stream through SplitMix64 into four non-zero state
    // words. Same seed+stream always yields the same sequence.
    // Разворачивает seed и stream через SplitMix64 в четыре ненулевых слова.
    void Seed(Uint64 seed, Uint64 stream = detail::kDefaultStream) noexcept {
        Uint64 mixer = seed ^ (stream * 0x9e3779b97f4a7c15ull);
        if (mixer == 0u) {
            mixer = 0x6a09e667f3bcc909ull;
        }
        for (int i = 0; i < 4; ++i) {
            State_[i] = detail::SplitMix64Next(mixer);
        }
        if ((State_[0] | State_[1] | State_[2] | State_[3]) == 0u) {
            State_[0] = 0x910a2dec89025cc1ull;
            State_[1] = 0xbeeb8da1658eec67ull;
            State_[2] = 0xf893a2eefb32555eull;
            State_[3] = 0x71c18690ee42c90bull;
        }
        ClearNormalCache();
    }

    void SeedStream(Uint64 seed, Uint64 stream) noexcept {
        Seed(seed, stream);
    }

    // Fills state from the OS CSPRNG, rejecting an all-zero state. Returns
    // false and leaves the generator unchanged if the OS source fails.
    // Заполняет состояние из CSPRNG ОС, отвергая полностью нулевое состояние.
    bool SeedFromOS() noexcept {
        for (int attempt = 0; attempt < 16; ++attempt) {
            Uint64 candidate[4] = {0u, 0u, 0u, 0u};
            if (!::ftl::crypto::SecureRandom::Fill(candidate,
                                               sizeof(candidate))) {
                return false;
            }
            if ((candidate[0] | candidate[1] | candidate[2] |
                 candidate[3]) != 0u) {
                State_[0] = candidate[0];
                State_[1] = candidate[1];
                State_[2] = candidate[2];
                State_[3] = candidate[3];
                ClearNormalCache();
                return true;
            }
        }
        return false;
    }

    void ReseedFromOS() noexcept {
        (void)SeedFromOS();
    }

    Uint64 NextU64() noexcept {
        const Uint64 result =
            Rotl(State_[1] * 5u, 7) * 9u;
        const Uint64 t = State_[1] << 17u;
        State_[2] ^= State_[0];
        State_[3] ^= State_[1];
        State_[1] ^= State_[2];
        State_[0] ^= State_[3];
        State_[2] ^= t;
        State_[3] = Rotl(State_[3], 45);
        return result;
    }

    Uint32 NextU32() noexcept {
        return static_cast<Uint32>(NextU64() >> 32u);
    }

    // Jumps 2^128 steps (standard xoshiro256** jump constants).
    void Jump() noexcept {
        static constexpr Uint64 kJump[4] = {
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
        ClearNormalCache();
    }

    // Returns true with probability probability (clamped to [0, 1]).
    // Возвращает true с вероятностью probability (ограничена [0, 1]).
    bool Bool(double probability = 0.5) noexcept {
        if (!(probability > 0.0)) {
            return false;
        }
        if (probability >= 1.0) {
            return true;
        }
        return Double() < probability;
    }

    // Inclusive unbiased integer range [low, high]. low >= high returns low.
    // Включающий равномерный диапазон [low, high]; при low >= high — low.
    Uint32 RangeU32(Uint32 low, Uint32 high) noexcept {
        if (low >= high) {
            return low;
        }
        const Uint32 span = high - low;
        if (span == 0xFFFFFFFFu) {
            return NextU32();
        }
        const Uint32 count = span + 1u;
        const Uint32 threshold =
            static_cast<Uint32>(0u - count) % count;
        for (;;) {
            const Uint32 value = NextU32();
            if (value >= threshold) {
                return static_cast<Uint32>(
                    low + static_cast<Uint32>(value % count));
            }
        }
    }

    // Inclusive unbiased integer range [low, high]. low >= high returns low.
    // Включающий равномерный диапазон [low, high]; при low >= high — low.
    Uint64 RangeU64(Uint64 low, Uint64 high) noexcept {
        if (low >= high) {
            return low;
        }
        const Uint64 span = high - low;
        if (span == 0xffffffffffffffffull) {
            return NextU64();
        }
        const Uint64 count = span + 1u;
        const Uint64 threshold =
            static_cast<Uint64>(0u - count) % count;
        for (;;) {
            const Uint64 value = NextU64();
            if (value >= threshold) {
                return static_cast<Uint64>(
                    low + static_cast<Uint64>(value % count));
            }
        }
    }

    // Unbiased integer in [0, bound); bound == 0 safely returns 0.
    // Равномерное целое в [0, bound); при bound == 0 безопасно возвращает 0.
    Uint32 BoundedU32(Uint32 bound) noexcept {
        if (bound == 0u) {
            return 0u;
        }
        return RangeU32(0u, bound - 1u);
    }

    Uint64 BoundedU64(Uint64 bound) noexcept {
        if (bound == 0u) {
            return 0u;
        }
        return RangeU64(0u, bound - 1u);
    }

    Uint64 Bounded(Uint64 bound) noexcept {
        return BoundedU64(bound);
    }

    Int32 Range(Int32 low, Int32 high) noexcept {
        if (low >= high) {
            return low;
        }
        const Uint64 offset = static_cast<Uint64>(RangeU32(
            static_cast<Uint32>(0),
            static_cast<Uint32>(static_cast<Uint64>(high) -
                                static_cast<Uint64>(low))));
        return static_cast<Int32>(
            static_cast<Uint32>(static_cast<Uint64>(low) + offset));
    }

    Int64 Range(Int64 low, Int64 high) noexcept {
        if (low >= high) {
            return low;
        }
        const Uint64 span = static_cast<Uint64>(high) -
                            static_cast<Uint64>(low);
        const Uint64 offset = RangeU64(0u, span);
        return static_cast<Int64>(
            static_cast<Uint64>(low) + offset);
    }

    // Uniform float in [0, 1).
    float Float() noexcept {
        return static_cast<float>(NextU64() >> 40u) *
               (1.0f / 16777216.0f);
    }

    // Uniform double in [0, 1) with 53 bits of precision.
    double Double() noexcept {
        return static_cast<double>(NextU64() >> 11u) *
               (1.0 / 9007199254740992.0);
    }

    // Uniform float in [low, high). Non-finite/reversed bounds return low (or
    // 0 for non-finite low). Finite low < high never returns high.
    // Равномерный float в [low, high); некорректные границы дают low/0.
    float FloatRange(float low, float high) noexcept {
        if (!detail::IsFiniteFloat(low) ||
            !detail::IsFiniteFloat(high) || high < low) {
            return detail::IsFiniteFloat(low) ? low : 0.0f;
        }
        if (low == high) {
            return low;
        }
        const double unit = Double();
        const double lowD = static_cast<double>(low);
        const double highD = static_cast<double>(high);
        double value = lowD + (highD - lowD) * unit;
        if (!(value >= lowD)) {
            value = lowD;
        } else if (value > highD) {
            value = highD;
        }
        float result = static_cast<float>(value);
        if (!detail::IsFiniteFloat(result) || !(result < high)) {
            result = detail::PreviousFloat(high);
        }
        if (!(result >= low)) {
            result = low;
        }
        return result;
    }

    // Uniform double in [low, high). Non-finite/reversed bounds return low (or
    // 0 for non-finite low). Finite low < high never returns high.
    // Равномерный double в [low, high); некорректные границы дают low/0.
    double DoubleRange(double low, double high) noexcept {
        if (!detail::IsFiniteDouble(low) ||
            !detail::IsFiniteDouble(high) || high < low) {
            return detail::IsFiniteDouble(low) ? low : 0.0;
        }
        if (low == high) {
            return low;
        }
        const double unit = Double();
        const double difference = high - low;
        double value = 0.0;
        if (detail::IsFiniteDouble(difference)) {
            value = low + difference * unit;
        } else {
            value = low * (1.0 - unit) + high * unit;
        }
        if (!detail::IsFiniteDouble(value) || !(value >= low)) {
            value = low;
        }
        if (!(value < high)) {
            value = detail::PreviousDouble(high);
        }
        if (!(value >= low)) {
            value = low;
        }
        return value;
    }

    // Box-Muller normal sample with cached spare. Non-finite parameters return
    // 0 (or mean if finite); negative sigma is clamped to 0.
    // Нормальная выборка Бокса-Мюллера с кэшем второй величины.
    double Normal(double mean = 0.0, double stddev = 1.0) noexcept {
        if (!detail::IsFiniteDouble(mean) ||
            !detail::IsFiniteDouble(stddev)) {
            return detail::IsFiniteDouble(mean) ? mean : 0.0;
        }
        if (stddev < 0.0) {
            stddev = 0.0;
        }
        if (stddev == 0.0) {
            return mean;
        }
        double z = 0.0;
        if (HasSpareNormal_) {
            HasSpareNormal_ = false;
            z = SpareNormal_;
        } else {
            double u1 = 0.0;
            do {
                u1 = Double();
            } while (u1 <= 0.0);
            const double u2 = Double();
            const double radius =
                detail::SqrtDouble(-2.0 * detail::LogDouble(u1));
            double sinPart = 0.0;
            double cosPart = 1.0;
            detail::SinCosDouble(detail::kTwoPi * u2, sinPart, cosPart);
            z = radius * cosPart;
            SpareNormal_ = radius * sinPart;
            HasSpareNormal_ = true;
        }
        return mean + stddev * z;
    }

    // Fills buffer with PRNG bytes. Returns false only for null with size > 0.
    // Заполняет буфер байтами ГПСЧ; false только для null при size > 0.
    bool Fill(void* buffer, Size size) noexcept {
        if (size == 0) {
            return true;
        }
        if (buffer == nullptr) {
            return false;
        }
        Uint8* out = static_cast<Uint8*>(buffer);
        Size offset = 0;
        while (size - offset >= 8u) {
            ::ftl::mem::StoreU64(out + offset, NextU64());
            offset += 8u;
        }
        if (offset < size) {
            Uint64 tail = NextU64();
            while (offset < size) {
                out[offset] = static_cast<Uint8>(tail & 0xFFu);
                tail >>= 8u;
                ++offset;
            }
        }
        return true;
    }

    bool Bytes(void* buffer, Size size) noexcept {
        return Fill(buffer, size);
    }

    // Fisher-Yates shuffle; unbiased for every count.
    // Перемешивание Фишера-Йетса без смещения.
    template <typename T>
    void Shuffle(T* data, Size count) noexcept {
        if (data == nullptr || count < 2) {
            return;
        }
        for (Size i = count - 1; i > 0; --i) {
            const Size j = static_cast<Size>(
                RangeU64(0u, static_cast<Uint64>(i)));
            if (j != i) {
                ::ftl::Swap(data[i], data[j]);
            }
        }
    }

    template <typename T>
    void Shuffle(::ftl::span<T> span) noexcept {
        Shuffle(span.data(), span.size());
    }

    // Uniformly selects an element; returns nullptr for empty/null input.
    // Равномерно выбирает элемент; nullptr для пустого/null входа.
    template <typename T>
    T* Choice(T* data, Size count) noexcept {
        if (data == nullptr || count == 0) {
            return nullptr;
        }
        const Size index = static_cast<Size>(
            RangeU64(0u, static_cast<Uint64>(count - 1u)));
        return data + index;
    }

    template <typename T>
    T* Choice(::ftl::span<T> span) noexcept {
        return Choice(span.data(), span.size());
    }

    // Builds a string of length characters drawn uniformly from alphabet
    // (alphabetLength explicit may include any bytes).
    // Строит строку длины length из символов алфавита без смещения.
    ::ftl::string String(const char* alphabet, Size length) noexcept {
        if (alphabet == nullptr) {
            return ::ftl::string();
        }
        return String(alphabet, ::ftl::cstr::Len(alphabet), length);
    }

    ::ftl::string String(const char* alphabet, Size alphabetLength,
                             Size length) noexcept {
        if (length == 0) {
            return ::ftl::string();
        }
        if (alphabet == nullptr || alphabetLength == 0 ||
            alphabetLength > 0xFFFFFFFFull) {
            return ::ftl::string();
        }
        ::ftl::string result;
        if (!result.reserve(length)) {
            return ::ftl::string();
        }
        if (!detail::AppendRandomChars(result, alphabet,
                                       static_cast<Uint32>(alphabetLength),
                                       length, false)) {
            return ::ftl::string();
        }
        return result;
    }

    // Writes exactly length characters without NUL terminator. Requires
    // capacity >= length and non-null alphabet/out.
    // Пишет ровно length символов без завершающего NUL.
    bool String(char* out, Size capacity, const char* alphabet,
                Size alphabetLength, Size length) noexcept {
        if (length == 0) {
            return true;
        }
        if (out == nullptr || alphabet == nullptr || alphabetLength == 0 ||
            alphabetLength > 0xFFFFFFFFull || length > capacity) {
            return false;
        }
        for (Size i = 0; i < length; ++i) {
            const Size index = static_cast<Size>(
                RangeU64(0u, static_cast<Uint64>(alphabetLength - 1u)));
            out[i] = alphabet[index];
        }
        return true;
    }

    // Lowercase (or uppercase) hexadecimal string of raw CSPRNG bytes; length
    // is 2 * byteCount. Empty on CSPRNG failure or OOM.
    // Hex-строка из сырых криптослучайных байт; длина 2 * byteCount.
    static ::ftl::string HexString(Size byteCount,
                                        bool uppercase = false) noexcept {
        if (byteCount > SizeMax / 2u) {
            return ::ftl::string();
        }
        const Size chars = byteCount * 2u;
        ::ftl::string result;
        if (!result.reserve(chars)) {
            return ::ftl::string();
        }
        if (byteCount == 0) {
            return result;
        }
        const char* digits = uppercase ? detail::kUpperHex
                                       : detail::kLowerHex;
        Size remaining = byteCount;
        Uint8 chunk[64];
        while (remaining > 0) {
            const Size take = remaining > sizeof(chunk)
                                    ? sizeof(chunk)
                                    : remaining;
            if (!::ftl::crypto::SecureRandom::Fill(chunk, take)) {
                return ::ftl::string();
            }
            for (Size i = 0; i < take; ++i) {
                const char pair[2] = {
                    digits[static_cast<Size>(chunk[i] >> 4u)],
                    digits[static_cast<Size>(chunk[i] & 0x0Fu)]};
                if (!result.append(pair, 2u)) {
                    return ::ftl::string();
                }
            }
            remaining -= take;
        }
        return result;
    }

    static ::ftl::string Hex(Size byteCount,
                                 bool uppercase = false) noexcept {
        return HexString(byteCount, uppercase);
    }

    // Raw cryptographic token bytes from the OS CSPRNG.
    // Сырые криптотокен-байты из CSPRNG ОС.
    static bool TokenBytes(void* out, Size byteCount) noexcept {
        if (byteCount == 0) {
            return true;
        }
        if (out == nullptr) {
            return false;
        }
        if (!::ftl::crypto::SecureRandom::Fill(out, byteCount)) {
            return false;
        }
        return true;
    }

    // Cryptographic hex token: 2 * byteCount lowercase hex chars.
    // Криптографический hex-токен: 2 * byteCount символов.
    static ::ftl::string Token(Size byteCount) noexcept {
        return HexString(byteCount, false);
    }

    // Cryptographic token string of chars symbols selected uniformly from
    // the default 62-char alphanumeric alphabet via rejection sampling.
    // Криптостойкая строка из chars символов alphanumeric-алфавита.
    static ::ftl::string TokenString(Size chars) noexcept {
        return TokenString(chars, detail::kDefaultTokenAlphabet,
                           sizeof(detail::kDefaultTokenAlphabet) - 1u);
    }

    static ::ftl::string TokenString(Size chars, const char* alphabet,
                                         Size alphabetLength) noexcept {
        if (chars == 0) {
            return ::ftl::string();
        }
        if (alphabet == nullptr || alphabetLength == 0 ||
            alphabetLength > 0xFFFFFFFFull) {
            return ::ftl::string();
        }
        ::ftl::string result;
        if (!result.reserve(chars)) {
            return ::ftl::string();
        }
        if (!detail::AppendRandomChars(result, alphabet,
                                       static_cast<Uint32>(alphabetLength),
                                       chars, true)) {
            return ::ftl::string();
        }
        return result;
    }

    // RFC 4122 UUID version 4 string (36 lowercase hex/hyphen chars).
    // Строка UUID v4 по RFC 4122 (36 символов).
    static ::ftl::string UUIDv4() noexcept {
        Uint8 bytes[16];
        if (!::ftl::crypto::SecureRandom::Fill(bytes, sizeof(bytes))) {
            return ::ftl::string();
        }
        bytes[6] = static_cast<Uint8>((bytes[6] & 0x0Fu) | 0x40u);
        bytes[8] = static_cast<Uint8>((bytes[8] & 0x3Fu) | 0x80u);
        char formatted[36];
        Size position = 0;
        for (Size i = 0; i < 16; ++i) {
            if (i == 4 || i == 6 || i == 8 || i == 10) {
                formatted[position++] = '-';
            }
            formatted[position++] =
                detail::kLowerHex[static_cast<Size>(bytes[i] >> 4u)];
            formatted[position++] =
                detail::kLowerHex[static_cast<Size>(bytes[i] & 0x0Fu)];
        }
        return ::ftl::string(formatted, position);
    }

    static bool UUIDv4(char* out, Size capacity) noexcept {
        if (out == nullptr || capacity < 37u) {
            return false;
        }
        const ::ftl::string text = UUIDv4();
        if (text.size() != 36u) {
            return false;
        }
        ::ftl::mem::Copy(out, text.data(), 36u);
        out[36] = '\0';
        return true;
    }

    Uint64 State(Size index) const noexcept {
        return State_[index & 3u];
    }

private:
    void ClearNormalCache() noexcept {
        HasSpareNormal_ = false;
        SpareNormal_ = 0.0;
    }

    static Uint64 Rotl(Uint64 value, int shift) noexcept {
        const unsigned int amount = static_cast<unsigned int>(shift) & 63u;
        return (value << amount) | (value >> ((64u - amount) & 63u));
    }

    Uint64 State_[4] = {0x910a2d5384a00a29ull, 0xbeeb8da1658eec67ull,
                        0xf893a2eefb32555eull, 0x71c18690ee42c90bull};
    bool HasSpareNormal_ = false;
    double SpareNormal_ = 0.0;
};

// Thread-local lazily seeded generator; no cross-thread contention.
// Потоколокальный лениво засеянный генератор без межпоточного соперничества.
inline Random& ThreadRandom() noexcept;

namespace detail {

// Shared string fill using either the fast PRNG or the OS CSPRNG. The caller
// owns capacity checks and reserves result.capacity() >= count.
inline bool AppendRandomChars(::ftl::string& out, const char* alphabet,
                              Uint32 alphabetLength, Size count,
                              bool cryptoSecure) noexcept {
    if (count == 0) {
        return true;
    }
    if (alphabet == nullptr || alphabetLength == 0) {
        return false;
    }
    if (cryptoSecure) {
        if (alphabetLength <= 256u) {
            const Uint32 threshold = 256u % alphabetLength;
            Uint8 chunk[256];
            Uint32 available = 0;
            Uint32 position = 0;
            for (Size i = 0; i < count; ++i) {
                Uint32 index = 0;
                for (;;) {
                    if (position >= available) {
                        if (!::ftl::crypto::SecureRandom::Fill(
                                chunk, sizeof(chunk))) {
                            return false;
                        }
                        available = static_cast<Uint32>(sizeof(chunk));
                        position = 0;
                    }
                    const Uint32 byteValue =
                        static_cast<Uint32>(chunk[position++]);
                    if (byteValue >= threshold) {
                        index = byteValue % alphabetLength;
                        break;
                    }
                }
                if (!out.append(alphabet + index, 1u)) {
                    return false;
                }
            }
            return true;
        }
        const Uint64 limit =
            (static_cast<Uint64>(0x100000000ull) /
             static_cast<Uint64>(alphabetLength)) *
            static_cast<Uint64>(alphabetLength);
        for (Size i = 0; i < count; ++i) {
            Uint32 raw = 0;
            do {
                if (!::ftl::crypto::SecureRandom::U32(&raw)) {
                    return false;
                }
            } while (static_cast<Uint64>(raw) >= limit);
            const Uint64 index =
                static_cast<Uint64>(raw) % static_cast<Uint64>(alphabetLength);
            if (!out.append(alphabet + static_cast<Size>(index), 1u)) {
                return false;
            }
        }
        return true;
    }
    Random& generator = ThreadRandom();
    for (Size i = 0; i < count; ++i) {
        const Size index = static_cast<Size>(generator.RangeU64(
            0u, static_cast<Uint64>(alphabetLength - 1u)));
        if (!out.append(alphabet + index, 1u)) {
            return false;
        }
    }
    return true;
}

} // namespace detail

inline Random& ThreadRandom() noexcept {
    static thread_local Random generator;
    return generator;
}

// Fills buffer from the thread-local fast PRNG.
// Заполняет буфер из потоколокального быстрого ГПСЧ.
inline bool FillRandom(void* buffer, Size size) noexcept {
    return ThreadRandom().Fill(buffer, size);
}

// Fills buffer from the OS CSPRNG (cryptographically secure).
// Заполняет буфер из CSPRNG ОС (криптостойко).
inline bool SecureBytes(void* buffer, Size size) noexcept {
    return ::ftl::crypto::SecureRandom::Fill(buffer, size);
}

inline ::ftl::string HexString(Size byteCount,
                                    bool uppercase = false) noexcept {
    return Random::HexString(byteCount, uppercase);
}

inline ::ftl::string Hex(Size byteCount,
                             bool uppercase = false) noexcept {
    return Random::Hex(byteCount, uppercase);
}

inline ::ftl::string Token(Size byteCount) noexcept {
    return Random::Token(byteCount);
}

inline ::ftl::string TokenString(Size chars) noexcept {
    return Random::TokenString(chars);
}

inline ::ftl::string UUIDv4() noexcept {
    return Random::UUIDv4();
}

} // namespace ftl::rng

namespace ftl {

// Typed deterministic randomizer with a compact fluent surface.
// Typed deterministic PRNG with unbiased integer ranges, floating ranges,
// distributions, shuffling and cryptographic token helpers.
template <typename T>
class random {
    static_assert(::ftl::IsArithmeticV<T>,
                  "ftl::random<T> requires an arithmetic type");

public:
    using ValueType = T;
    inline static constexpr const char* kDefaultAlphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";

    random() noexcept = default;

    explicit random(Uint64 seedValue) noexcept : Engine_(seedValue) {}

    random(Uint64 seedValue, Uint64 stream) noexcept
        : Engine_(seedValue, stream) {}

    random& seed(Uint64 seedValue,
                 Uint64 stream = ::ftl::rng::detail::kDefaultStream) noexcept {
        Engine_.Seed(seedValue, stream);
        return *this;
    }

    random& reseedFromOS() noexcept {
        Engine_.ReseedFromOS();
        return *this;
    }

    random& jump() noexcept {
        Engine_.Jump();
        return *this;
    }

    T gen() noexcept {
        if constexpr (IsFloatingPointV<T>) {
            return gen(static_cast<T>(0), static_cast<T>(1));
        } else if constexpr (IsSignedV<T>) {
            return gen(NumericLimits<T>::Min(), NumericLimits<T>::Max());
        } else {
            return gen(static_cast<T>(0), NumericLimits<T>::Max());
        }
    }

    template <typename Low, typename High>
    T gen(Low lowValue, High highValue) noexcept {
        static_assert(IsArithmeticV<Low> && IsArithmeticV<High>,
                      "ftl::random<T>::gen bounds must be arithmetic types");
        if constexpr (IsFloatingPointV<T>) {
            const T low = ConvertBound<T>(lowValue);
            const T high = ConvertBound<T>(highValue);
            return UniformFloat(low, high);
        } else {
            const T low = ConvertBound<T>(lowValue);
            const T high = ConvertBound<T>(highValue);
            if (low >= high) {
                return low;
            }
            using U = typename UnsignedSameSize<T>::Type;
            const U lowBits = static_cast<U>(low);
            const U highBits = static_cast<U>(high);
            const U span = static_cast<U>(highBits - lowBits);
            const Uint64 offset = Engine_.RangeU64(
                0u, static_cast<Uint64>(span));
            const U result = static_cast<U>(
                lowBits + static_cast<U>(offset));
            if constexpr (IsSameV<T, bool>) {
                return result != static_cast<U>(0);
            } else if constexpr (IsSignedV<T>) {
                return __builtin_bit_cast(T, result);
            } else {
                return static_cast<T>(result);
            }
        }
    }

    bool gen(T low, T high, T& out) noexcept {
        out = gen(low, high);
        return true;
    }

    T operator()(T low, T high) noexcept { return gen(low, high); }

    T operator()() noexcept { return gen(); }

    bool chance(double probability = 0.5) noexcept {
        return Engine_.Bool(probability);
    }

    double real(double low = 0.0, double high = 1.0) noexcept {
        return Engine_.DoubleRange(low, high);
    }

    double normal(double mean = 0.0, double stddev = 1.0) noexcept {
        return Engine_.Normal(mean, stddev);
    }

    bool fill(void* buffer, Size size) noexcept {
        return Engine_.Fill(buffer, size);
    }

    bool bytes(void* buffer, Size size) noexcept {
        return Engine_.Bytes(buffer, size);
    }

    template <typename U>
    void shuffle(U* data, Size count) noexcept {
        Engine_.Shuffle(data, count);
    }

    template <typename U>
    void shuffle(::ftl::span<U> values) noexcept {
        Engine_.Shuffle(values);
    }

    template <typename U>
    U* pick(U* data, Size count) noexcept {
        return Engine_.Choice(data, count);
    }

    template <typename U>
    U* pick(::ftl::span<U> values) noexcept {
        return Engine_.Choice(values);
    }

    ::ftl::string text(
        Size length, const char* alphabet = kDefaultAlphabet) noexcept {
        if (length == 0u) {
            return ::ftl::string();
        }
        if (alphabet == nullptr) {
            return ::ftl::string();
        }
        const Size alphabetLength = ::ftl::cstr::Len(alphabet);
        if (alphabetLength == 0u || alphabetLength > 0xFFFFFFFFull) {
            return ::ftl::string();
        }
        ::ftl::string result;
        if (!result.reserve(length)) {
            return ::ftl::string();
        }
        for (Size i = 0u; i < length; ++i) {
            const Size index = static_cast<Size>(Engine_.RangeU64(
                0u, static_cast<Uint64>(alphabetLength - 1u)));
            if (!result.append(alphabet + index, 1u)) {
                return ::ftl::string();
            }
        }
        return result;
    }

    ::ftl::string string(
        Size length, const char* alphabet = kDefaultAlphabet) noexcept {
        return text(length, alphabet);
    }

    ::ftl::string hex(Size byteCount, bool uppercase = false) noexcept {
        return ::ftl::rng::Random::HexString(byteCount, uppercase);
    }

    ::ftl::string token(Size byteCount) noexcept {
        return ::ftl::rng::Random::Token(byteCount);
    }

    ::ftl::string tokenString(Size chars) noexcept {
        return ::ftl::rng::Random::TokenString(chars);
    }

    ::ftl::string uuid() noexcept {
        return ::ftl::rng::Random::UUIDv4();
    }

    bool tokenBytes(void* out, Size byteCount) noexcept {
        return ::ftl::rng::Random::TokenBytes(out, byteCount);
    }

private:
    template <typename U>
    struct UnsignedSameSize {
        using Type = ConditionalT<
            sizeof(U) == 1, Uint8,
            ConditionalT<sizeof(U) == 2, Uint16,
                         ConditionalT<sizeof(U) == 4, Uint32, Uint64>>>;
    };

    template <typename To, typename From>
    static constexpr To ConvertIntegralBound(From value) noexcept {
        if constexpr (IsSameV<To, From>) {
            return value;
        } else if constexpr (IsSignedV<From>) {
            if constexpr (IsSignedV<To>) {
                if constexpr (sizeof(From) <= sizeof(To)) {
                    return static_cast<To>(value);
                } else {
                    constexpr From toMin =
                        static_cast<From>(NumericLimits<To>::Min());
                    constexpr From toMax =
                        static_cast<From>(NumericLimits<To>::Max());
                    if (value < toMin) {
                        return NumericLimits<To>::Min();
                    }
                    if (value > toMax) {
                        return NumericLimits<To>::Max();
                    }
                    return static_cast<To>(value);
                }
            } else {
                if (value <= static_cast<From>(0)) {
                    return static_cast<To>(0);
                }
                if constexpr (sizeof(From) > sizeof(To)) {
                    constexpr From toMax =
                        static_cast<From>(NumericLimits<To>::Max());
                    if (value > toMax) {
                        return NumericLimits<To>::Max();
                    }
                }
                return static_cast<To>(value);
            }
        } else {
            if constexpr (IsSignedV<To>) {
                if constexpr (sizeof(From) >= sizeof(To)) {
                    constexpr From toMax =
                        static_cast<From>(NumericLimits<To>::Max());
                    if (value > toMax) {
                        return NumericLimits<To>::Max();
                    }
                }
                return static_cast<To>(value);
            } else {
                if constexpr (sizeof(From) > sizeof(To)) {
                    constexpr From toMax =
                        static_cast<From>(NumericLimits<To>::Max());
                    if (value > toMax) {
                        return NumericLimits<To>::Max();
                    }
                }
                return static_cast<To>(value);
            }
        }
    }

    template <typename To, typename From>
    static constexpr To ConvertBound(From value) noexcept {
        static_assert(IsArithmeticV<From>,
                      "ftl::random<T>::gen bounds must be arithmetic types");
        if constexpr (IsFloatingPointV<To>) {
            return static_cast<To>(value);
        } else if constexpr (IsIntegralV<From>) {
            return ConvertIntegralBound<To>(value);
        } else {
            const long double extended =
                static_cast<long double>(value);
            if (!(extended == extended)) {
                return static_cast<To>(0);
            }
            if (extended <=
                static_cast<long double>(NumericLimits<To>::Min())) {
                return NumericLimits<To>::Min();
            }
            if (extended >=
                static_cast<long double>(NumericLimits<To>::Max())) {
                return NumericLimits<To>::Max();
            }
            return static_cast<To>(extended);
        }
    }

    template <typename F>
    static bool IsFiniteReal(F value) noexcept {
        const F limit = NumericLimits<F>::Max();
        return value >= -limit && value <= limit;
    }

    T UniformFloat(T low, T high) noexcept {
        if (!IsFiniteReal(low) || !IsFiniteReal(high)) {
            return IsFiniteReal(low) ? low : static_cast<T>(0);
        }
        if (!(high > low)) {
            return low;
        }
        if constexpr (IsSameV<T, float>) {
            return static_cast<float>(Engine_.FloatRange(low, high));
        } else if constexpr (IsSameV<T, double>) {
            return Engine_.DoubleRange(low, high);
        } else {
            const Uint64 bits = Engine_.NextU64() >> 11u;
            const long double unit =
                static_cast<long double>(bits) *
                (1.0L / 9007199254740992.0L);
            const long double lowValue = static_cast<long double>(low);
            const long double highValue = static_cast<long double>(high);
            const long double difference = highValue - lowValue;
            long double value = 0.0L;
            if (IsFiniteReal(difference)) {
                value = lowValue + difference * unit;
            } else {
                value = lowValue * (1.0L - unit) + highValue * unit;
            }
            if (!(value >= lowValue)) {
                value = lowValue;
            }
            if (!(value < highValue)) {
                value = lowValue;
            }
            return static_cast<T>(value);
        }
    }

    ::ftl::rng::Random Engine_;
};

} // namespace ftl
