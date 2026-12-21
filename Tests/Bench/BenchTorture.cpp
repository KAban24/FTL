#include "ftl.hpp"
#include "BenchHarness.hpp"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ftlbench {
namespace {

constexpr std::size_t kNoFind = static_cast<std::size_t>(-1);

class Pause {
public:
    static void spin() noexcept {
#if defined(__x86_64__) || defined(__i386__)
        __asm__ __volatile__("pause" ::: "memory");
#endif
    }
};

// ---------------------------------------------------------------------------
// Hash torture: collision / tombstone and random churn.
// ---------------------------------------------------------------------------

template <typename Map>
inline void MapAssign(Map& map, std::uint64_t key, std::uint64_t value,
                      bool isStl) noexcept {
    (void)isStl;
    if constexpr (std::is_same_v<Map, std::unordered_map<std::uint64_t,
                                                         std::uint64_t>>) {
        map.insert_or_assign(key, value);
    } else {
        (void)map.insert(key, value);
    }
}

template <typename Map>
inline const std::uint64_t* MapFind(const Map& map, std::uint64_t key,
                                    bool isStl) noexcept {
    (void)isStl;
    if constexpr (std::is_same_v<Map, std::unordered_map<std::uint64_t,
                                                         std::uint64_t>>) {
        auto it = map.find(key);
        return it == map.end() ? nullptr : &it->second;
    } else {
        return map.find(key);
    }
}

template <typename Map>
inline bool MapErase(Map& map, std::uint64_t key, bool isStl) noexcept {
    (void)isStl;
    if constexpr (std::is_same_v<Map, std::unordered_map<std::uint64_t,
                                                         std::uint64_t>>) {
        return map.erase(key) != 0u;
    } else {
        return map.erase(key);
    }
}

template <typename Map>
std::uint64_t MapDigest(const Map& map) noexcept {
    std::uint64_t sum = 0u;
    std::uint64_t xors = 0u;
    if constexpr (std::is_same_v<Map, std::unordered_map<std::uint64_t,
                                                         std::uint64_t>>) {
        for (const auto& entry : map) {
            sum += MixHash(entry.first, entry.second);
            xors ^= MixHash(entry.second, entry.first);
        }
    } else {
        for (auto it = map.begin(); it != map.end(); ++it) {
            sum += MixHash(it->key, it->value);
            xors ^= MixHash(it->value, it->key);
        }
    }
    return MixHash(MixHash(sum, xors), static_cast<std::uint64_t>(map.size()));
}

constexpr std::size_t kCollisionKeys = 120000u;
constexpr std::size_t kCollisionErases = 90000u;
constexpr std::size_t kCollisionSearches = 240000u;
constexpr std::uint64_t kCollisionStep = 65536u;
constexpr std::uint64_t kCollisionOps =
    kCollisionKeys + kCollisionErases + kCollisionKeys + kCollisionSearches;

template <typename Map>
std::uint64_t RunCollisionImpl(bool isStl) {
    Map map;
    for (std::size_t i = 0u; i < kCollisionKeys; ++i) {
        const std::uint64_t key =
            static_cast<std::uint64_t>(i) * kCollisionStep;
        MapAssign(map, key, static_cast<std::uint64_t>(i) * 3u + 1u, isStl);
    }
    for (std::size_t i = 0u; i < kCollisionErases; ++i) {
        const std::uint64_t key =
            static_cast<std::uint64_t>(i) * kCollisionStep;
        (void)MapErase(map, key, isStl);
    }
    for (std::size_t i = 0u; i < kCollisionKeys; ++i) {
        const std::uint64_t key =
            static_cast<std::uint64_t>(i) * kCollisionStep;
        MapAssign(map, key, static_cast<std::uint64_t>(i) * 5u + 7u, isStl);
    }
    std::uint64_t checksum = kChecksumSeed;
    for (std::size_t i = 0u; i < kCollisionSearches; ++i) {
        const std::size_t keyIndex = i % kCollisionKeys;
        const std::uint64_t key =
            static_cast<std::uint64_t>(keyIndex) * kCollisionStep;
        const std::uint64_t* found = MapFind(map, key, isStl);
        checksum = MixHash(checksum, found != nullptr ? *found : 0u);
    }
    checksum = MixHash(checksum, static_cast<std::uint64_t>(map.size()));
    checksum = MixHash(checksum, MapDigest(map));
    return checksum;
}

constexpr std::size_t kChurnOperations = 500000u;
constexpr std::uint64_t kChurnKeyMask = 65535u;

template <typename Map>
std::uint64_t RunChurnImpl(bool isStl) {
    Rng64 rng(0x243F6A8885A308D3ULL);
    Map map;
    std::uint64_t checksum = kChecksumSeed;
    for (std::size_t i = 0u; i < kChurnOperations; ++i) {
        const std::uint64_t random = rng.next();
        const std::uint64_t key = random & kChurnKeyMask;
        const std::uint64_t value = (random >> 16u) | 1u;
        const std::uint64_t operation = (random >> 32u) % 3u;
        if (operation == 0u) {
            MapAssign(map, key, value, isStl);
        } else if (operation == 1u) {
            const std::uint64_t* found = MapFind(map, key, isStl);
            checksum = MixHash(
                checksum, found != nullptr ? *found : 0x5555555555555555ULL);
        } else {
            const bool erased = MapErase(map, key, isStl);
            checksum = MixHash(checksum, erased ? 1u : 0u);
        }
    }
    checksum = MixHash(checksum, static_cast<std::uint64_t>(map.size()));
    checksum = MixHash(checksum, MapDigest(map));
    return checksum;
}

void RunHashCollisionFtl(RunResult& out) {
    out.checksum = RunCollisionImpl<ftl::hashMap<std::uint64_t, std::uint64_t>>(false);
    out.ops = kCollisionOps;
    out.tailCount = 0u;
}

void RunHashCollisionStl(RunResult& out) {
    out.checksum = RunCollisionImpl<std::unordered_map<std::uint64_t, std::uint64_t>>(true);
    out.ops = kCollisionOps;
    out.tailCount = 0u;
}

void RunHashChurnFtl(RunResult& out) {
    out.checksum = RunChurnImpl<ftl::hashMap<std::uint64_t, std::uint64_t>>(false);
    out.ops = kChurnOperations;
    out.tailCount = 0u;
}

void RunHashChurnStl(RunResult& out) {
    out.checksum = RunChurnImpl<std::unordered_map<std::uint64_t, std::uint64_t>>(true);
    out.ops = kChurnOperations;
    out.tailCount = 0u;
}

// ---------------------------------------------------------------------------
// Non-trivial vector churn without reserve.
// ---------------------------------------------------------------------------

struct Object48 {
    std::uint64_t payload[6];

    explicit Object48(std::uint64_t seed = 0u) noexcept {
        for (std::size_t i = 0u; i < 6u; ++i) {
            payload[i] = seed + static_cast<std::uint64_t>(i) *
                                    0x9E3779B97F4A7C15ULL;
        }
    }
    Object48(const Object48& other) noexcept {
        std::memcpy(payload, other.payload, sizeof(payload));
    }
    Object48(Object48&& other) noexcept {
        std::memcpy(payload, other.payload, sizeof(payload));
        other.payload[0] = 0u;
    }
    Object48& operator=(const Object48& other) noexcept {
        if (this != &other) {
            std::memcpy(payload, other.payload, sizeof(payload));
        }
        return *this;
    }
    Object48& operator=(Object48&& other) noexcept {
        if (this != &other) {
            std::memcpy(payload, other.payload, sizeof(payload));
            other.payload[0] = 0u;
        }
        return *this;
    }
    ~Object48() noexcept {}
};
static_assert(sizeof(Object48) == 48u, "Object48 must be 48 bytes");
static_assert(!std::is_trivially_copyable_v<Object48>,
              "Object48 must be non-trivial");

template <typename Vector>
void PushObject(Vector& values, Object48&& object, bool isStl) {
    (void)isStl;
    if constexpr (std::is_same_v<Vector, std::vector<Object48>>) {
        values.push_back(std::move(object));
    } else {
        (void)values.push_back(std::move(object));
    }
}

template <typename Vector>
void PushObjectCopy(Vector& values, const Object48& object, bool isStl) {
    (void)isStl;
    if constexpr (std::is_same_v<Vector, std::vector<Object48>>) {
        values.push_back(object);
    } else {
        (void)values.push_back(object);
    }
}

constexpr std::size_t kVectorRounds = 2000u;
constexpr std::size_t kVectorInitial = 120u;
constexpr std::size_t kVectorPops = 40u;
constexpr std::size_t kVectorSecond = 60u;
constexpr std::size_t kVectorFinal = kVectorInitial - kVectorPops + kVectorSecond;
constexpr std::uint64_t kVectorOps =
    static_cast<std::uint64_t>(kVectorRounds) *
    static_cast<std::uint64_t>(kVectorInitial + kVectorPops + kVectorSecond +
                               kVectorFinal);

template <typename Vector>
std::uint64_t RunVectorImpl(bool isStl) {
    std::uint64_t checksum = kChecksumSeed;
    for (std::size_t round = 0u; round < kVectorRounds; ++round) {
        Vector values;
        for (std::size_t i = 0u; i < kVectorInitial; ++i) {
            const std::uint64_t seed =
                static_cast<std::uint64_t>(round) * 1315423911ULL +
                static_cast<std::uint64_t>(i) * 2654435761ULL;
            Object48 object(seed);
            PushObjectCopy(values, object, isStl);
        }
        for (std::size_t i = 0u; i < kVectorPops; ++i) {
            values.pop_back();
        }
        for (std::size_t i = 0u; i < kVectorSecond; ++i) {
            Object48 object(static_cast<std::uint64_t>(round) * 97ULL +
                            static_cast<std::uint64_t>(i) *
                                0x9E3779B97F4A7C15ULL + 11ULL);
            PushObject(values, std::move(object), isStl);
        }
        std::uint64_t roundHash = 0u;
        for (std::size_t i = 0u; i < values.size(); ++i) {
            std::uint64_t local = static_cast<std::uint64_t>(i);
            const Object48& object = values[i];
            for (std::size_t lane = 0u; lane < 6u; ++lane) {
                local = MixHash(local, object.payload[lane]);
            }
            roundHash ^= local;
        }
        checksum = MixHash(checksum, roundHash);
        checksum = MixHash(checksum, static_cast<std::uint64_t>(values.size()));
    }
    return checksum;
}

void RunVectorFtl(RunResult& out) {
    out.checksum = RunVectorImpl<ftl::vector<Object48>>(false);
    out.ops = kVectorOps;
    out.tailCount = 0u;
}

void RunVectorStl(RunResult& out) {
    out.checksum = RunVectorImpl<std::vector<Object48>>(true);
    out.ops = kVectorOps;
    out.tailCount = 0u;
}

// ---------------------------------------------------------------------------
// String SSO / boundary / heap mix.
// ---------------------------------------------------------------------------

inline void FillLetters(Rng64& rng, char* out, std::size_t length) noexcept {
    std::uint64_t bits = 0u;
    unsigned shift = 64u;
    for (std::size_t i = 0u; i < length; ++i) {
        if (shift == 64u) {
            bits = rng.next();
            shift = 0u;
        }
        const std::uint64_t byte = (bits >> shift) & 0xFFULL;
        out[i] = static_cast<char>('a' + static_cast<int>(byte % 26u));
        shift += 8u;
    }
}

template <typename Str>
std::uint64_t StrFindText(const Str& text, const char* needle,
                          std::size_t start) noexcept {
    if constexpr (std::is_same_v<Str, std::string>) {
        const std::size_t index = text.find(needle, start);
        return index == std::string::npos ? kNoFind : index;
    } else {
        const ftl::Size index = text.find(needle, start);
        return index == ftl::kInvalidIndex ? kNoFind : index;
    }
}

template <typename Str>
std::uint64_t StrFindChar(const Str& text, char value) noexcept {
    if constexpr (std::is_same_v<Str, std::string>) {
        const std::size_t index = text.find(value);
        return index == std::string::npos ? kNoFind : index;
    } else {
        const ftl::Size index = text.find(value);
        return index == ftl::kInvalidIndex ? kNoFind : index;
    }
}

template <typename Str>
std::uint64_t RunStringImpl() {
    Rng64 rng(0x13198A2E03707344ULL);
    std::uint64_t checksum = kChecksumSeed;
    char base[192];
    char token[40];

    for (std::size_t n = 0u; n < 200000u; ++n) {
        const std::uint64_t selector = rng.next();
        const unsigned mode = static_cast<unsigned>(selector % 8u);
        if (mode < 4u) {
            const std::size_t baseLength = 1u + static_cast<std::size_t>(selector % 15u);
            const std::size_t tokenLength = 1u + static_cast<std::size_t>((selector >> 8u) % 4u);
            FillLetters(rng, base, baseLength);
            FillLetters(rng, token, tokenLength);
            base[baseLength] = '\0';
            token[tokenLength] = '\0';
            Str text(base, baseLength);
            Str copied = text;
            Str moved = static_cast<Str&&>(Str(copied));
            for (int copyIndex = 0; copyIndex < 4; ++copyIndex) {
                Str extra = moved;
                moved = static_cast<Str&&>(extra);
                checksum = MixHash(checksum,
                                   HashBytes(moved.data(), moved.size()));
            }
            checksum = MixHash(checksum, HashBytes(copied.data(), copied.size()));
            checksum = MixHash(checksum, HashBytes(moved.data(), moved.size()));
            (void)text.append(token, tokenLength);
            const std::uint64_t foundText = StrFindText(text, token, 0u);
            const std::uint64_t foundChar = StrFindChar(text, token[0]);
            checksum = MixHash(checksum, foundText);
            checksum = MixHash(checksum, foundChar);
            checksum = MixHash(checksum, HashBytes(text.data(), text.size()));
            checksum = MixHash(checksum, static_cast<std::uint64_t>(text.size()));
        } else if (mode == 4u || mode == 5u) {
            const std::size_t baseLength = mode == 4u ? 15u : 16u;
            const std::size_t tokenLength = 1u + static_cast<std::size_t>((selector >> 16u) % 8u);
            FillLetters(rng, base, baseLength);
            FillLetters(rng, token, tokenLength);
            base[baseLength] = '\0';
            token[tokenLength] = '\0';
            Str text(base, baseLength);
            checksum = MixHash(checksum, HashBytes(text.data(), text.size()));
            (void)text.append(token, tokenLength);
            const std::uint64_t found = StrFindText(text, token, 0u);
            checksum = MixHash(checksum, found);
            checksum = MixHash(checksum, static_cast<std::uint64_t>(text.size()));
            checksum = MixHash(checksum, HashBytes(token, tokenLength));
        } else {
            const std::size_t baseLength = 48u + static_cast<std::size_t>(selector % 48u);
            const std::size_t tokenLength = 6u + static_cast<std::size_t>((selector >> 8u) % 10u);
            FillLetters(rng, base, baseLength);
            FillLetters(rng, token, tokenLength);
            base[baseLength] = '\0';
            token[tokenLength] = '\0';
            Str text(base, baseLength);
            (void)text.append(token, tokenLength);
            const std::size_t total = text.size();
            const std::size_t sliceLength = 8u + static_cast<std::size_t>(rng.next() % 12u);
            const std::size_t slicePos = static_cast<std::size_t>(
                rng.next() % static_cast<std::uint64_t>(total - sliceLength + 1u));
            const Str slice = text.substr(slicePos, sliceLength);
            checksum = MixHash(checksum, StrFindText(text, token, 0u));
            checksum = MixHash(checksum, StrFindChar(slice, base[0]));
            checksum = MixHash(checksum, StrFindText(slice, token, 0u));
            checksum = MixHash(checksum, HashBytes(slice.data(), slice.size()));
            checksum = MixHash(checksum, HashBytes(text.data(), text.size()));
            checksum = MixHash(checksum, static_cast<std::uint64_t>(slice.size()));
        }
    }
    return checksum;
}

void RunStringFtl(RunResult& out) {
    out.checksum = RunStringImpl<ftl::string>();
    out.ops = 200000u;
    out.tailCount = 0u;
}

void RunStringStl(RunResult& out) {
    out.checksum = RunStringImpl<std::string>();
    out.ops = 200000u;
    out.tailCount = 0u;
}

// ---------------------------------------------------------------------------
// Adversarial sorting.
// ---------------------------------------------------------------------------

constexpr std::size_t kSortElements = 500000u;
constexpr std::size_t kSortPatterns = 5u;
constexpr std::uint64_t kSortOps =
    static_cast<std::uint64_t>(kSortElements) * kSortPatterns;

struct SortInputs {
    std::vector<std::vector<std::uint64_t>> patterns;
};

const SortInputs& GetSortInputs() {
    static const SortInputs kInputs = []() {
        SortInputs inputs;
        inputs.patterns.resize(kSortPatterns);
        Rng64 rng(0x534F525441445645ULL);
        auto& random = inputs.patterns[0];
        random.resize(kSortElements);
        for (std::size_t i = 0u; i < kSortElements; ++i) {
            random[i] = rng.next();
        }
        auto& sorted = inputs.patterns[1];
        sorted.resize(kSortElements);
        for (std::size_t i = 0u; i < kSortElements; ++i) {
            sorted[i] = static_cast<std::uint64_t>(i) * 17u;
        }
        auto& reversed = inputs.patterns[2];
        reversed.resize(kSortElements);
        for (std::size_t i = 0u; i < kSortElements; ++i) {
            reversed[i] = static_cast<std::uint64_t>(kSortElements - i) * 17u;
        }
        auto& duplicates = inputs.patterns[3];
        duplicates.resize(kSortElements);
        for (std::size_t i = 0u; i < kSortElements; ++i) {
            duplicates[i] = static_cast<std::uint64_t>(rng.next() % 5u);
        }
        auto& organ = inputs.patterns[4];
        organ.resize(kSortElements);
        const std::size_t half = kSortElements / 2u;
        for (std::size_t i = 0u; i < half; ++i) {
            organ[i] = static_cast<std::uint64_t>(i) * 13u;
        }
        for (std::size_t i = half; i < kSortElements; ++i) {
            organ[i] = static_cast<std::uint64_t>(kSortElements - i) * 13u;
        }
        return inputs;
    }();
    return kInputs;
}

std::uint64_t HashSorted(const std::uint64_t* data, std::size_t count) noexcept {
    std::uint64_t hash = kChecksumSeed;
    for (std::size_t i = 0u; i < count; ++i) {
        hash = MixHash(hash, data[i]);
    }
    return hash;
}

void RunSortFtl(RunResult& out) {
    const SortInputs& inputs = GetSortInputs();
    std::uint64_t checksum = kChecksumSeed;
    for (const auto& pattern : inputs.patterns) {
        ftl::vector<std::uint64_t> values;
        (void)values.reserve(pattern.size());
        for (std::uint64_t value : pattern) {
            (void)values.push_back(value);
        }
        ftl::Sort(values.data(), values.size());
        checksum = MixHash(checksum,
                           HashSorted(values.data(), values.size()));
    }
    out.checksum = checksum;
    out.ops = kSortOps;
    out.tailCount = 0u;
}

void RunSortStl(RunResult& out) {
    const SortInputs& inputs = GetSortInputs();
    std::uint64_t checksum = kChecksumSeed;
    for (const auto& pattern : inputs.patterns) {
        std::vector<std::uint64_t> values = pattern;
        std::sort(values.begin(), values.end());
        checksum = MixHash(checksum,
                           HashSorted(values.data(), values.size()));
    }
    out.checksum = checksum;
    out.ops = kSortOps;
    out.tailCount = 0u;
}

// ---------------------------------------------------------------------------
// Cache murder: random permutation + dependent pointer-chasing jumps.
// ---------------------------------------------------------------------------

constexpr std::size_t kCacheElements = 1u << 20u;
constexpr std::size_t kCacheJumps = 3000000u;

template <typename Vector>
std::uint64_t RunCacheImpl() {
    Rng64 rng(0xCAC4E0BEEF123456ULL);
    Vector perm;
    (void)perm.resize(kCacheElements);
    std::uint32_t* const table = perm.data();
    for (std::size_t i = 0u; i < kCacheElements; ++i) {
        table[i] = static_cast<std::uint32_t>(i);
    }
    for (std::size_t i = kCacheElements - 1u; i > 0u; --i) {
        const std::size_t j = static_cast<std::size_t>(
            rng.next() % static_cast<std::uint64_t>(i + 1u));
        const std::uint32_t temporary = table[i];
        table[i] = table[j];
        table[j] = temporary;
    }
    std::uint64_t checksum = kChecksumSeed;
    std::uint32_t index = 0u;
    std::uint64_t accumulator = 0u;
    for (std::size_t i = 0u; i < kCacheJumps; ++i) {
        index = table[index];
        accumulator += static_cast<std::uint64_t>(index) + i;
        if ((i & 0x3FFu) == 0u) {
            checksum = MixHash(checksum, accumulator);
        }
    }
    checksum = MixHash(checksum, accumulator);
    checksum = MixHash(checksum, static_cast<std::uint64_t>(index));
    return checksum;
}

void RunCacheFtl(RunResult& out) {
    out.checksum = RunCacheImpl<ftl::vector<std::uint32_t>>();
    out.ops = kCacheElements + kCacheJumps;
    out.tailCount = 0u;
}

void RunCacheStl(RunResult& out) {
    out.checksum = RunCacheImpl<std::vector<std::uint32_t>>();
    out.ops = kCacheElements + kCacheJumps;
    out.tailCount = 0u;
}

// ---------------------------------------------------------------------------
// Mutex and atomic contention.
// ---------------------------------------------------------------------------

constexpr std::size_t kMutexThreadsA = 4u;
constexpr std::size_t kMutexThreadsB = 8u;
constexpr std::size_t kMutexIters = 150000u;
constexpr std::size_t kPingPongIterations = 300000u;
constexpr std::uint64_t kContentionOps =
    static_cast<std::uint64_t>(kMutexThreadsA + kMutexThreadsB) * kMutexIters +
    static_cast<std::uint64_t>(kPingPongIterations) * 2u;

template <typename Mutex, typename Thread>
std::uint64_t RunMutexImpl() {
    std::uint64_t checksum = kChecksumSeed;
    for (std::size_t threadCount : {kMutexThreadsA, kMutexThreadsB}) {
        Mutex mutex;
        std::uint64_t counter = 0u;
        std::vector<Thread> threads;
        threads.reserve(threadCount);
        for (std::size_t t = 0u; t < threadCount; ++t) {
            threads.emplace_back([&mutex, &counter, t]() noexcept {
                for (std::size_t i = 0u; i < kMutexIters; ++i) {
                    mutex.lock();
                    counter += static_cast<std::uint64_t>(t + 1u);
                    mutex.unlock();
                }
            });
        }
        for (Thread& thread : threads) {
            thread.join();
        }
        checksum = MixHash(checksum, counter);
        checksum = MixHash(checksum, static_cast<std::uint64_t>(threadCount));
    }
    return checksum;
}

template <typename Atomic>
inline std::uint32_t AtomicLoadAcquire(const Atomic& value) noexcept {
    if constexpr (std::is_same_v<Atomic, std::atomic<std::uint32_t>>) {
        return value.load(std::memory_order_acquire);
    } else {
        return value.Load(ftl::MemoryOrder::Acquire);
    }
}

template <typename Atomic>
inline void AtomicStoreRelease(Atomic& value, std::uint32_t next) noexcept {
    if constexpr (std::is_same_v<Atomic, std::atomic<std::uint32_t>>) {
        value.store(next, std::memory_order_release);
    } else {
        value.Store(next, ftl::MemoryOrder::Release);
    }
}

template <typename Thread>
inline void YieldContention() noexcept {
    if constexpr (std::is_same_v<Thread, ftl::mt::Thread>) {
        ftl::mt::ThisThread::yield();
    } else {
        std::this_thread::yield();
    }
}

template <typename Atomic, typename Thread>
std::uint64_t RunPingPongImpl() {
    Atomic turn{0u};
    std::uint64_t resultA = 0u;
    std::uint64_t resultB = 0u;
    Thread a([&turn, &resultA]() noexcept {
        for (std::size_t i = 0u; i < kPingPongIterations; ++i) {
            unsigned spins = 0u;
            while (AtomicLoadAcquire(turn) != 0u) {
                Pause::spin();
                if (++spins == 64u) {
                    YieldContention<Thread>();
                    spins = 0u;
                }
            }
            resultA += i + 1u;
            AtomicStoreRelease(turn, 1u);
        }
    });
    Thread b([&turn, &resultB]() noexcept {
        for (std::size_t i = 0u; i < kPingPongIterations; ++i) {
            unsigned spins = 0u;
            while (AtomicLoadAcquire(turn) != 1u) {
                Pause::spin();
                if (++spins == 64u) {
                    YieldContention<Thread>();
                    spins = 0u;
                }
            }
            resultB += i + 3u;
            AtomicStoreRelease(turn, 0u);
        }
    });
    a.join();
    b.join();
    return MixHash(MixHash(kChecksumSeed, resultA), resultB);
}

void RunMutexFtl(RunResult& out) {
    out.checksum = MixHash(RunMutexImpl<ftl::mt::Mutex, ftl::mt::Thread>(),
                           RunPingPongImpl<ftl::Atomic<std::uint32_t>,
                                           ftl::mt::Thread>());
    out.ops = kContentionOps;
    out.tailCount = 0u;
}

void RunMutexStl(RunResult& out) {
    out.checksum = MixHash(RunMutexImpl<std::mutex, std::thread>(),
                           RunPingPongImpl<std::atomic<std::uint32_t>,
                                           std::thread>());
    out.ops = kContentionOps;
    out.tailCount = 0u;
}

// ---------------------------------------------------------------------------
// Fragmentation allocator mix (16 B .. 64 KiB, FIFO/LIFO/random).
// ---------------------------------------------------------------------------

constexpr std::size_t kAllocOps = 1000000u;
constexpr std::size_t kAllocSlots = 256u;

inline std::size_t AllocSizeFor(std::uint64_t r) noexcept {
    if (((r >> 8u) & 63u) == 0u) {
        return ((r >> 14u) & 1u) != 0u ? 65536u : 16384u;
    }
    const std::uint64_t bucket = r % 32u;
    if (bucket < 6u) return 16u;
    if (bucket < 12u) return 32u;
    if (bucket < 17u) return 64u;
    if (bucket < 22u) return 128u;
    if (bucket < 26u) return 256u;
    if (bucket < 29u) return 1024u;
    return 4096u;
}

struct AllocSlot {
    unsigned char* pointer;
    std::size_t size;
    bool live;
};

struct FtlAllocatorOps {
    static unsigned char* Alloc(std::size_t bytes) noexcept {
        return static_cast<unsigned char*>(ftl::mt::alloc(bytes, 16u));
    }
    static void Free(unsigned char* pointer) noexcept {
        ftl::mt::dealloc(pointer);
    }
};

struct StlAllocatorOps {
    static unsigned char* Alloc(std::size_t bytes) noexcept {
        return new unsigned char[bytes];
    }
    static void Free(unsigned char* pointer) noexcept {
        delete[] pointer;
    }
};

template <typename Ops>
std::uint64_t RunAllocImpl() {
    Rng64 rng(0xA110C470F1FA6E77ULL);
    std::vector<AllocSlot> slots(kAllocSlots, AllocSlot{nullptr, 0u, false});
    std::size_t fifoHead = 0u;
    std::size_t lifoTop = 0u;
    std::uint64_t checksum = kChecksumSeed;
    std::size_t liveCount = 0u;
    for (std::size_t i = 0u; i < kAllocOps; ++i) {
        const std::uint64_t r = rng.next();
        const std::size_t slotsUsed = liveCount;
        std::size_t slotIndex = 0u;
        if ((r & 3u) == 0u) {
            slotIndex = fifoHead;
            if (++fifoHead == kAllocSlots) {
                fifoHead = 0u;
            }
        } else if ((r & 3u) == 1u) {
            lifoTop = lifoTop == 0u ? kAllocSlots - 1u : lifoTop - 1u;
            slotIndex = lifoTop;
        } else {
            slotIndex = static_cast<std::size_t>(
                (r >> 16u) % static_cast<std::uint64_t>(kAllocSlots));
        }
        AllocSlot& slot = slots[slotIndex];
        if (slot.live) {
            checksum = MixHash(checksum, slot.size + i);
            checksum = MixHash(checksum, slot.pointer[0]);
            checksum = MixHash(checksum, slot.pointer[slot.size - 1u]);
            Ops::Free(slot.pointer);
            slot.live = false;
            slot.pointer = nullptr;
            --liveCount;
        } else if (slotsUsed < kAllocSlots) {
            const std::size_t size = AllocSizeFor((r >> 8u) ^ (i >> 3u));
            unsigned char* pointer = Ops::Alloc(size);
            if (pointer != nullptr) {
                pointer[0] = static_cast<unsigned char>(i * 13u + 7u);
                pointer[size - 1u] = static_cast<unsigned char>(i * 37u + 3u);
                slot.pointer = pointer;
                slot.size = size;
                slot.live = true;
                ++liveCount;
            }
        }
        if (liveCount == kAllocSlots && (i & 127u) == 0u) {
            checksum = MixHash(checksum, liveCount);
        }
    }
    for (AllocSlot& slot : slots) {
        if (slot.live) {
            checksum = MixHash(checksum, slot.pointer[0]);
            checksum = MixHash(checksum, slot.pointer[slot.size - 1u]);
            Ops::Free(slot.pointer);
            slot.live = false;
        }
    }
    checksum = MixHash(checksum, static_cast<std::uint64_t>(fifoHead));
    checksum = MixHash(checksum, static_cast<std::uint64_t>(lifoTop));
    return checksum;
}

void RunAllocFtl(RunResult& out) {
    out.checksum = RunAllocImpl<FtlAllocatorOps>();
    out.ops = kAllocOps;
    out.tailCount = 0u;
}

void RunAllocStl(RunResult& out) {
    out.checksum = RunAllocImpl<StlAllocatorOps>();
    out.ops = kAllocOps;
    out.tailCount = 0u;
}

} // namespace

void RegisterTortureCases(std::vector<BenchCase>& cases) {
    cases.push_back(BenchCase{"torture", "torture_hash_collision_tombstone",
                              "op", &RunHashCollisionFtl, &RunHashCollisionStl});
    cases.push_back(BenchCase{"torture", "torture_hash_random_churn", "op",
                              &RunHashChurnFtl, &RunHashChurnStl});
    cases.push_back(BenchCase{"torture", "torture_vector_churn_nontrivial",
                              "op", &RunVectorFtl, &RunVectorStl});
    cases.push_back(BenchCase{"torture", "torture_string_sso_heap_mix", "op",
                              &RunStringFtl, &RunStringStl});
    cases.push_back(BenchCase{"torture", "torture_sort_adversarial", "elem",
                              &RunSortFtl, &RunSortStl});
    cases.push_back(BenchCase{"torture", "torture_cache_murder", "jump",
                              &RunCacheFtl, &RunCacheStl});
    cases.push_back(BenchCase{"torture", "torture_mutex_atomic_contention",
                              "op", &RunMutexFtl, &RunMutexStl});
    cases.push_back(BenchCase{"torture", "torture_alloc_fragmentation", "op",
                              &RunAllocFtl, &RunAllocStl});
}

} // namespace ftlbench
