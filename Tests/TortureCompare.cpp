#if defined(TORTURE_VARIANT_CORE)
#  include "core/hash_map.hpp"
#  include "core/string.hpp"
#  include "core/vector.hpp"
using BenchString = ftl::string;
template <typename T> using BenchVector = ftl::vector<T>;
template <typename K, typename V> using BenchMap = ftl::hashMap<K, V>;
#  define TORTURE_LABEL "FTL"
#elif defined(TORTURE_VARIANT_STL)
#  include <cstdint>
#  include <string>
#  include <unordered_map>
#  include <vector>
using BenchString = std::string;
template <typename T> using BenchVector = std::vector<T>;
template <typename K, typename V> using BenchMap = std::unordered_map<K, V>;
#  define TORTURE_LABEL "STL"
#else
#  error "Define TORTURE_VARIANT_CORE or TORTURE_VARIANT_STL"
#endif

#include <chrono>
#include <cstddef>
#include <cstdio>
#include <type_traits>
#include <cstdlib>

namespace {

constexpr uint64_t kChecksumInit = 0xCBF29CE484222325ULL;
constexpr uint64_t kNoIndex = 0xFFFFFFFFFFFFFFFFULL;

struct Rng {
    uint64_t State;

    explicit Rng(uint64_t seed) noexcept : State(seed) {}

    uint64_t Next() noexcept {
        uint64_t x = State;
        x ^= x >> 12U;
        x ^= x << 25U;
        x ^= x >> 27U;
        State = x;
        return x * 2685821657736338717ULL;
    }
};

inline uint64_t MixChecksum(uint64_t checksum, uint64_t value) noexcept {
    checksum ^= value + 0x9E3779B97F4A7C15ULL + (checksum << 6U) + (checksum >> 2U);
    return checksum;
}

inline uint64_t HashBytes(const char* data, size_t length) noexcept {
    uint64_t hash = kChecksumInit;
    for (size_t i = 0; i < length; ++i) {
        hash ^= static_cast<uint64_t>(static_cast<unsigned char>(data[i]));
        hash *= 1099511628211ULL;
    }
    return hash;
}

inline void FillAscii(Rng& rng, char* out, size_t length) noexcept {
    uint64_t bits = 0;
    unsigned shift = 64;
    for (size_t i = 0; i < length; ++i) {
        if (shift == 64U) {
            bits = rng.Next();
            shift = 0U;
        }
        const uint64_t byte = (bits >> shift) & 0xFFULL;
        out[i] = static_cast<char>('a' + static_cast<int>(byte % 26U));
        shift += 8U;
    }
}

#if defined(TORTURE_VARIANT_STL)
inline typename BenchMap<uint64_t, uint64_t>::mapped_type* MapFind(
    BenchMap<uint64_t, uint64_t>& map, uint64_t key) noexcept {
    auto it = map.find(key);
    return it == map.end() ? nullptr : &it->second;
}
inline void MapAssign(BenchMap<uint64_t, uint64_t>& map, uint64_t key,
                      uint64_t value) noexcept {
    (void)map.insert_or_assign(key, value);
}
inline bool MapErase(BenchMap<uint64_t, uint64_t>& map, uint64_t key) noexcept {
    return map.erase(key) != 0;
}
inline uint64_t StrFindChar(const BenchString& text, char value) noexcept {
    const size_t index = text.find(value);
    return index == BenchString::npos ? kNoIndex
                                      : static_cast<uint64_t>(index);
}
inline uint64_t StrFindText(const BenchString& text, const char* needle,
                            size_t start) noexcept {
    const size_t index = text.find(needle, start);
    return index == BenchString::npos ? kNoIndex
                                      : static_cast<uint64_t>(index);
}
#else
inline uint64_t* MapFind(BenchMap<uint64_t, uint64_t>& map,
                         uint64_t key) noexcept {
    return map.find(key);
}
inline void MapAssign(BenchMap<uint64_t, uint64_t>& map, uint64_t key,
                      uint64_t value) noexcept {
    (void)map.insert(key, value);
}
inline bool MapErase(BenchMap<uint64_t, uint64_t>& map, uint64_t key) noexcept {
    return map.erase(key);
}
inline uint64_t StrFindChar(const BenchString& text, char value) noexcept {
    const size_t index = text.find(value);
    return index == ftl::kInvalidIndex ? kNoIndex
                                       : static_cast<uint64_t>(index);
}
inline uint64_t StrFindText(const BenchString& text, const char* needle,
                            size_t start) noexcept {
    const size_t index = text.find(needle, start);
    return index == ftl::kInvalidIndex ? kNoIndex
                                       : static_cast<uint64_t>(index);
}
#endif

inline uint64_t MapDigest(const BenchMap<uint64_t, uint64_t>& map) noexcept {
    uint64_t sum = 0;
    uint64_t xors = 0;
#if defined(TORTURE_VARIANT_STL)
    for (const auto& entry : map) {
        const uint64_t key = entry.first;
        const uint64_t value = entry.second;
        sum += MixChecksum(key, value);
        xors ^= MixChecksum(value, key);
    }
#else
    for (auto it = map.begin(); it != map.end(); ++it) {
        const uint64_t key = it->key;
        const uint64_t value = it->value;
        sum += MixChecksum(key, value);
        xors ^= MixChecksum(value, key);
    }
#endif
    return MixChecksum(MixChecksum(sum, xors),
                       static_cast<uint64_t>(map.size()));
}

// Reinsert all keys: first 90000 restore erased entries, last 30000 overwrite.
// Denominator: 120k insert + 90k erase + 120k reinsert + 240k find = 570k ops.
constexpr size_t kCollisionKeys = 120000;
constexpr size_t kCollisionErases = 90000;
constexpr size_t kCollisionSearches = 240000;
constexpr uint64_t kCollisionStep = 65536;
constexpr uint64_t kCollisionOps =
    static_cast<uint64_t>(kCollisionKeys + kCollisionErases +
                          kCollisionKeys + kCollisionSearches);

uint64_t RunHashCollisionTombstone() {
    BenchMap<uint64_t, uint64_t> map;
    for (size_t i = 0; i < kCollisionKeys; ++i) {
        const uint64_t key = static_cast<uint64_t>(i) * kCollisionStep;
        MapAssign(map, key, static_cast<uint64_t>(i) * 3ULL + 1ULL);
    }
    for (size_t i = 0; i < kCollisionErases; ++i) {
        const uint64_t key = static_cast<uint64_t>(i) * kCollisionStep;
        (void)MapErase(map, key);
    }
    for (size_t i = 0; i < kCollisionKeys; ++i) {
        const uint64_t key = static_cast<uint64_t>(i) * kCollisionStep;
        MapAssign(map, key, static_cast<uint64_t>(i) * 5ULL + 7ULL);
    }

    uint64_t checksum = kChecksumInit;
    for (size_t i = 0; i < kCollisionSearches; ++i) {
        const size_t keyIndex = i % kCollisionKeys;
        const uint64_t key = static_cast<uint64_t>(keyIndex) * kCollisionStep;
        const uint64_t* found = MapFind(map, key);
        checksum = MixChecksum(checksum, found != nullptr ? *found : 0ULL);
    }
    checksum = MixChecksum(checksum, static_cast<uint64_t>(map.size()));
    checksum = MixChecksum(checksum, MapDigest(map));
    return checksum;
}

// xorshift64* seed 0x243F6A8885A308D3: key = low 16 bits, op = bits 32.. % 3.
// Denominator: one top-level operation per iteration.
constexpr size_t kChurnOperations = 250000;
constexpr uint64_t kChurnKeyMask = 65535;

uint64_t RunHashRandomChurn() {
    Rng rng(0x243F6A8885A308D3ULL);
    BenchMap<uint64_t, uint64_t> map;
    uint64_t checksum = kChecksumInit;

    for (size_t i = 0; i < kChurnOperations; ++i) {
        const uint64_t random = rng.Next();
        const uint64_t key = random & kChurnKeyMask;
        const uint64_t value = (random >> 16U) | 1ULL;
        const uint64_t operation = (random >> 32U) % 3U;
        if (operation == 0U) {
            MapAssign(map, key, value);
        } else if (operation == 1U) {
            const uint64_t* found = MapFind(map, key);
            checksum = MixChecksum(
                checksum, found != nullptr ? *found : 0x5555555555555555ULL);
        } else {
            const bool erased = MapErase(map, key);
            checksum = MixChecksum(checksum, erased ? 1ULL : 0ULL);
        }
    }
    checksum = MixChecksum(checksum, static_cast<uint64_t>(map.size()));
    checksum = MixChecksum(checksum, MapDigest(map));
    return checksum;
}

struct Object48 {
    uint64_t Payload[6];

    explicit Object48(uint64_t seed = 0) noexcept {
        for (size_t i = 0; i < 6; ++i) {
            Payload[i] = seed + static_cast<uint64_t>(i) * 0x9E3779B97F4A7C15ULL;
        }
    }

    Object48(const Object48& other) noexcept {
        for (size_t i = 0; i < 6; ++i) {
            Payload[i] = other.Payload[i];
        }
    }

    Object48(Object48&& other) noexcept {
        for (size_t i = 0; i < 6; ++i) {
            Payload[i] = other.Payload[i];
        }
    }

    Object48& operator=(const Object48& other) noexcept {
        if (this != &other) {
            for (size_t i = 0; i < 6; ++i) {
                Payload[i] = other.Payload[i];
            }
        }
        return *this;
    }

    Object48& operator=(Object48&& other) noexcept {
        if (this != &other) {
            for (size_t i = 0; i < 6; ++i) {
                Payload[i] = other.Payload[i];
            }
        }
        return *this;
    }

    ~Object48() noexcept {}
};

static_assert(sizeof(Object48) == 48, "Object48 must be 48 bytes");
static_assert(!std::is_trivially_copyable<Object48>::value,
              "Object48 must be non-trivially copyable");
static_assert(!std::is_trivially_destructible<Object48>::value,
              "Object48 must have a non-trivial destructor");

template <typename Vector>
inline void VecPushBack(Vector& values, Object48& value) noexcept {
    (void)values.push_back(static_cast<Object48&&>(value));
}

template <typename Vector>
inline void VecPushBack(Vector& values, const Object48& value) noexcept {
    (void)values.push_back(value);
}

template <typename Vector>
inline void VecPopBack(Vector& values) noexcept {
    (void)values.pop_back();
}

// Denominator counts each element push, pop and traversal visit.
constexpr size_t kVectorRounds = 2000;
constexpr size_t kVectorInitialPush = 120;
constexpr size_t kVectorPops = 40;
constexpr size_t kVectorSecondPush = 60;
constexpr size_t kVectorFinalSize = kVectorInitialPush - kVectorPops +
                                    kVectorSecondPush;
constexpr uint64_t kVectorOps =
    static_cast<uint64_t>(kVectorRounds) *
    static_cast<uint64_t>(kVectorInitialPush + kVectorPops +
                          kVectorSecondPush + kVectorFinalSize);

uint64_t RunVectorChurn48B() {
    uint64_t checksum = kChecksumInit;
    for (size_t round = 0; round < kVectorRounds; ++round) {
        BenchVector<Object48> values;
        for (size_t i = 0; i < kVectorInitialPush; ++i) {
            const uint64_t seed =
                static_cast<uint64_t>(round) * 1315423911ULL +
                static_cast<uint64_t>(i) * 2654435761ULL;
            Object48 object(seed);
            VecPushBack(values, object);
        }
        for (size_t i = 0; i < kVectorPops; ++i) {
            VecPopBack(values);
        }
        for (size_t i = 0; i < kVectorSecondPush; ++i) {
            Object48 object(
                static_cast<uint64_t>(round) * 97ULL +
                static_cast<uint64_t>(i) * 0x9E3779B97F4A7C15ULL + 11ULL);
            VecPushBack(values, static_cast<Object48&&>(object));
        }
        uint64_t roundHash = 0;
        const size_t count = static_cast<size_t>(values.size());
        for (size_t i = 0; i < count; ++i) {
            const Object48& object = values[i];
            uint64_t local = static_cast<uint64_t>(i);
            for (size_t lane = 0; lane < 6; ++lane) {
                local = MixChecksum(local, object.Payload[lane]);
            }
            roundHash ^= local;
        }
        checksum = MixChecksum(checksum, roundHash);
        checksum = MixChecksum(checksum, static_cast<uint64_t>(count));
    }
    return checksum;
}

// xorshift64* seed 0x13198A2E03707344; every fourth iteration is heap path.
// Denominator: one top-level iteration.
constexpr size_t kStringOperations = 200000;

uint64_t RunSsoStringTorture() {
    Rng rng(0x13198A2E03707344ULL);
    uint64_t checksum = kChecksumInit;
    char base[160];
    char token[32];

    for (size_t n = 0; n < kStringOperations; ++n) {
        if ((n & 3U) != 3U) {
            const uint64_t random = rng.Next();
            const size_t baseLength = 3U + static_cast<size_t>(random % 8U);
            const size_t tokenLength =
                2U + static_cast<size_t>((random >> 8U) % 3U);
            FillAscii(rng, base, baseLength);
            FillAscii(rng, token, tokenLength);
            base[baseLength] = '\0';
            token[tokenLength] = '\0';

            BenchString text(base, baseLength);
            (void)text.append(token, tokenLength);
            const uint64_t foundText = StrFindText(text, token, 0);
            const uint64_t foundChar = StrFindChar(text, token[0]);
            const uint64_t hash = HashBytes(text.data(), static_cast<size_t>(text.size()));
            checksum = MixChecksum(checksum, foundText);
            checksum = MixChecksum(checksum, foundChar);
            checksum = MixChecksum(checksum, hash);
            checksum = MixChecksum(checksum, static_cast<uint64_t>(text.size()));
        } else {
            const uint64_t random = rng.Next();
            const size_t baseLength = 55U + static_cast<size_t>(random % 32U);
            const size_t tokenLength =
                8U + static_cast<size_t>((random >> 8U) % 10U);
            FillAscii(rng, base, baseLength);
            FillAscii(rng, token, tokenLength);
            base[baseLength] = '\0';
            token[tokenLength] = '\0';

            BenchString text(base, baseLength);
            (void)text.append(token, tokenLength);
            const size_t total = static_cast<size_t>(text.size());
            const size_t sliceLength = 8U + static_cast<size_t>(rng.Next() % 12U);
            const size_t slicePos =
                static_cast<size_t>(rng.Next() % static_cast<uint64_t>(total - sliceLength + 1U));
            const BenchString slice = text.substr(slicePos, sliceLength);
            const uint64_t foundToken = StrFindText(text, token, 0);
            const uint64_t foundChar = StrFindChar(slice, base[0]);
            const uint64_t foundSlice = StrFindText(slice, token, 0);
            const uint64_t sliceHash =
                HashBytes(slice.data(), static_cast<size_t>(slice.size()));
            const uint64_t textHash = HashBytes(text.data(), total);
            checksum = MixChecksum(checksum, foundToken);
            checksum = MixChecksum(checksum, foundChar);
            checksum = MixChecksum(checksum, foundSlice);
            checksum = MixChecksum(checksum, sliceHash);
            checksum = MixChecksum(checksum, textHash);
            checksum = MixChecksum(checksum, static_cast<uint64_t>(slice.size()));
        }
    }
    return checksum;
}

struct WorkloadResult {
    uint64_t Checksum;
    double MedianNsPerOp;
};

typedef uint64_t (*WorkloadFn)();

WorkloadResult RunTrials(const char* name, uint64_t operations, WorkloadFn fn,
                         size_t trials) {
    if (trials == 0 || trials > 32) {
        std::fprintf(stderr, "invalid trial count\n");
        std::abort();
    }
    double samples[32];
    uint64_t firstChecksum = fn();
    for (size_t trial = 0; trial < trials; ++trial) {
        const auto start = std::chrono::steady_clock::now();
        const uint64_t checksum = fn();
        const auto end = std::chrono::steady_clock::now();
        if (checksum != firstChecksum) {
            std::fprintf(stderr, "checksum mismatch in %s trial %zu\n", name, trial);
            std::abort();
        }
        const double elapsed =
            std::chrono::duration<double, std::nano>(end - start).count();
        samples[trial] = elapsed / static_cast<double>(operations);
        std::printf("%s %s trial=%zu checksum=0x%016llx ns_per_op=%.3f\n",
                    TORTURE_LABEL, name, trial,
                    static_cast<unsigned long long>(checksum), samples[trial]);
    }
    for (size_t i = 1; i < trials; ++i) {
        const double value = samples[i];
        size_t j = i;
        while (j > 0 && samples[j - 1] > value) {
            samples[j] = samples[j - 1];
            --j;
        }
        samples[j] = value;
    }
    double median = samples[trials / 2];
    if ((trials & 1U) == 0U) {
        median = (samples[trials / 2 - 1] + samples[trials / 2]) * 0.5;
    }
    std::printf("%s %s median_ns_per_op=%.3f checksum=0x%016llx ops=%llu\n",
                TORTURE_LABEL, name, median,
                static_cast<unsigned long long>(firstChecksum),
                static_cast<unsigned long long>(operations));
    return WorkloadResult{firstChecksum, median};
}

} // namespace

int main(int argc, char** argv) {
    size_t trials = 7;
    if (argc > 1) {
        const long parsed = std::strtol(argv[1], nullptr, 10);
        if (parsed > 0) {
            trials = static_cast<size_t>(parsed);
        }
    }
    (void)RunTrials("hash_collision_tombstone", kCollisionOps,
                    &RunHashCollisionTombstone, trials);
    (void)RunTrials("hash_random_churn", kChurnOperations,
                    &RunHashRandomChurn, trials);
    (void)RunTrials("vector_churn_48b", kVectorOps, &RunVectorChurn48B, trials);
    (void)RunTrials("sso_string_torture", kStringOperations,
                    &RunSsoStringTorture, trials);
    return 0;
}
