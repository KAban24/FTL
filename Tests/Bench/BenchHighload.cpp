#include "BenchHarness.hpp"

#include "atomic.hpp"
#include "core/hash_map.hpp"
#include "core/span.hpp"
#include "core/string.hpp"
#include "core/vector.hpp"
#include "memory.hpp"
#include "mt.hpp"

#include <atomic>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(__GNUC__) || defined(__clang__)
#  define HL_FORCE_INLINE inline __attribute__((always_inline))
#else
#  define HL_FORCE_INLINE inline
#endif

namespace ftlbench {

struct HlByteSlice {
    const char* data;
    std::size_t length;
};

HL_FORCE_INLINE bool operator==(const HlByteSlice& lhs,
                                const HlByteSlice& rhs) noexcept {
    if (lhs.length != rhs.length) {
        return false;
    }
    if (lhs.length == 0u) {
        return true;
    }
    return __builtin_memcmp(lhs.data, rhs.data, lhs.length) == 0;
}

HL_FORCE_INLINE std::uint64_t HlFieldHash(const char* data, std::size_t length) noexcept {
    std::uint64_t hash = 0x9E3779B97F4A7C15ULL ^
                         static_cast<std::uint64_t>(length);
    const char* cursor = data;
    std::size_t remaining = length;
    while (remaining >= 8u) {
        std::uint64_t word = 0;
        __builtin_memcpy(&word, cursor, sizeof(word));
        hash ^= word;
        hash *= 0xBF58476D1CE4E5B9ULL;
        hash ^= hash >> 29u;
        cursor += 8;
        remaining -= 8u;
    }
    if (remaining >= 4u) {
        std::uint32_t word = 0;
        __builtin_memcpy(&word, cursor, sizeof(word));
        hash ^= static_cast<std::uint64_t>(word);
        hash *= 0x94D049BB133111EBULL;
        cursor += 4;
        remaining -= 4u;
    }
    if (remaining >= 2u) {
        std::uint16_t word = 0;
        __builtin_memcpy(&word, cursor, sizeof(word));
        hash ^= static_cast<std::uint64_t>(word);
        hash *= 0xC2B2AE3D27D4EB4FULL;
        cursor += 2;
        remaining -= 2u;
    }
    if (remaining != 0u) {
        hash ^= static_cast<std::uint64_t>(
            static_cast<unsigned char>(*cursor));
        hash *= 0x9E3779B185EBCA87ULL;
    }
    hash ^= hash >> 31u;
    hash *= 0xBF58476D1CE4E5B9ULL;
    hash ^= hash >> 32u;
    return hash;
}

HL_FORCE_INLINE std::uint64_t HlStormMix(std::uint64_t hash,
                                          std::uint64_t value) noexcept {
    return (hash ^ value) * 0x100000001B3ULL;
}

HL_FORCE_INLINE std::uint64_t HlChecksumBytes(const char* data,
                                            std::size_t length) noexcept {
    std::uint64_t hash = 0x9E3779B97F4A7C15ULL ^
                         static_cast<std::uint64_t>(length);
    const char* cursor = data;
    std::size_t remaining = length;
    while (remaining >= 8u) {
        std::uint64_t word = 0;
        __builtin_memcpy(&word, cursor, sizeof(word));
        hash ^= word;
        hash = (hash << 27u) | (hash >> 37u);
        cursor += 8;
        remaining -= 8u;
    }
    if (remaining >= 4u) {
        std::uint32_t word = 0;
        __builtin_memcpy(&word, cursor, sizeof(word));
        hash ^= static_cast<std::uint64_t>(word);
        hash = (hash << 23u) | (hash >> 41u);
        cursor += 4;
        remaining -= 4u;
    }
    if (remaining >= 2u) {
        std::uint16_t word = 0;
        __builtin_memcpy(&word, cursor, sizeof(word));
        hash ^= static_cast<std::uint64_t>(word);
        hash = (hash << 17u) | (hash >> 47u);
        cursor += 2;
        remaining -= 2u;
    }
    if (remaining != 0u) {
        hash ^= static_cast<std::uint64_t>(static_cast<unsigned char>(*cursor));
    }
    hash ^= hash >> 33u;
    return hash;
}

HL_FORCE_INLINE std::size_t HlSpanLen(const char* begin, const char* end) noexcept {
    return static_cast<std::size_t>(end - begin);
}

HL_FORCE_INLINE const char* HlFindChar(const char* begin, const char* end,
                              char value) noexcept {
    if (begin >= end) {
        return nullptr;
    }
    const void* found = ftl::mem::FindByte(
        begin, static_cast<int>(static_cast<unsigned char>(value)),
        static_cast<ftl::Size>(HlSpanLen(begin, end)));
    return static_cast<const char*>(found);
}

HL_FORCE_INLINE void HlDigestEntry(std::uint64_t& sum, std::uint64_t& xr,
                          std::uint64_t key, std::uint64_t value) noexcept {
    sum += MixHash(MixHash(kChecksumSeed, key), value);
    xr ^= MixHash(key, value);
}

HL_FORCE_INLINE std::uint64_t HlDigestFinish(std::uint64_t sum, std::uint64_t xr,
                                    std::uint64_t count) noexcept {
    return MixHash(MixHash(sum, xr), count);
}

template <std::size_t N>
inline HlByteSlice HlLiteral(const char (&text)[N]) noexcept {
    return HlByteSlice{text, N - static_cast<std::size_t>(1u)};
}

} // namespace ftlbench

namespace ftl {

template <>
struct hash<ftlbench::HlByteSlice> {
    Size operator()(const ftlbench::HlByteSlice& slice) const noexcept {
        return static_cast<Size>(
            ftlbench::HlFieldHash(slice.data, slice.length));
    }
};

} // namespace ftl

namespace ftlbench {
namespace {

HL_FORCE_INLINE bool HlBytesEqual(const char* lhs, const char* rhs,
                         std::size_t length) noexcept {
    for (std::size_t i = 0; i < length; ++i) {
        if (lhs[i] != rhs[i]) {
            return false;
        }
    }
    return true;
}

HL_FORCE_INLINE bool HlStartsWith(const HlByteSlice& slice,
                         const HlByteSlice& prefix) noexcept {
    return slice.length >= prefix.length && slice.data != nullptr &&
           HlBytesEqual(slice.data, prefix.data, prefix.length);
}

HL_FORCE_INLINE bool HlParseUint(const char* data, std::size_t length,
                        std::uint64_t& out) noexcept {
    if (data == nullptr || length == 0u) {
        return false;
    }
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < length; ++i) {
        const unsigned char digit = static_cast<unsigned char>(data[i]);
        if (digit < static_cast<unsigned char>('0') ||
            digit > static_cast<unsigned char>('9')) {
            return false;
        }
        value = value * 10u +
                static_cast<std::uint64_t>(digit - static_cast<unsigned char>('0'));
    }
    out = value;
    return true;
}

// Generic map/vector adapters used by the template matching engine.
template <typename K, typename V>
inline V* HlMapFind(ftl::hashMap<K, V>& map, const K& key) noexcept {
    return map.find(key);
}

template <typename K, typename V>
inline V* HlMapFind(std::unordered_map<K, V>& map, const K& key) noexcept {
    auto it = map.find(key);
    return it == map.end() ? nullptr : &it->second;
}

template <typename K, typename V>
inline void HlMapPut(ftl::hashMap<K, V>& map, const K& key,
                     const V& value) noexcept {
    (void)map.insert(key, value);
}

template <typename K, typename V>
inline void HlMapPut(std::unordered_map<K, V>& map, const K& key,
                     const V& value) noexcept {
    (void)map.insert_or_assign(key, value);
}

template <typename K, typename V>
inline bool HlMapErase(ftl::hashMap<K, V>& map, const K& key) noexcept {
    return map.erase(key);
}

template <typename K, typename V>
inline bool HlMapErase(std::unordered_map<K, V>& map, const K& key) noexcept {
    return map.erase(key) != 0u;
}

template <typename K, typename V>
inline bool HlMapTryInsert(ftl::hashMap<K, V>& map, const K& key,
                           const V& value) noexcept {
    const std::size_t before = map.size();
    (void)map.insert(key, value);
    return map.size() != before;
}

template <typename K, typename V>
inline bool HlMapTryInsert(std::unordered_map<K, V>& map, const K& key,
                           const V& value) noexcept {
    return map.emplace(key, value).second;
}

template <typename K, typename V>
inline void HlMapReserve(ftl::hashMap<K, V>& map, std::size_t count) noexcept {
    (void)map.reserve(count);
}

template <typename K, typename V>
inline void HlMapReserve(std::unordered_map<K, V>& map, std::size_t count) {
    map.reserve(count);
}

template <typename K, typename V, typename Fn>
inline void HlForEach(ftl::hashMap<K, V>& map, Fn fn) {
    for (auto it = map.begin(); it != map.end(); ++it) {
        fn(it->key, it->value);
    }
}

template <typename K, typename V, typename Fn>
inline void HlForEach(std::unordered_map<K, V>& map, Fn fn) {
    for (const auto& entry : map) {
        fn(entry.first, entry.second);
    }
}

// ---------------------------------------------------------------------------
// 1. Sharded sessions with TTL
// ---------------------------------------------------------------------------

constexpr std::uint32_t kSessionKeysPerThread = 512u;
constexpr std::uint32_t kSessionThreads[2] = {8u, 8u};
constexpr std::uint32_t kSessionShards[2] = {8u, 16u};
constexpr std::uint32_t kSessionOpsPerThread[2] = {62500u, 62500u};
constexpr std::uint32_t kSessionConfigOps =
    kSessionThreads[0] * kSessionOpsPerThread[0];
constexpr std::uint32_t kSessionTotalOps = kSessionConfigOps * 2u;

struct HlSessionOp {
    std::uint32_t key;
    std::uint32_t value;
    std::uint32_t expiry;
    std::uint8_t kind;
    std::uint8_t pad[3];
};

struct HlSessionCorpus {
    std::vector<HlSessionOp> ops;
};

const HlSessionCorpus& GetSessionCorpus() {
    static const HlSessionCorpus corpus = []() {
        HlSessionCorpus built;
        built.ops.reserve(kSessionTotalOps);
        for (std::uint32_t cfg = 0; cfg < 2u; ++cfg) {
            const std::uint32_t threads = kSessionThreads[cfg];
            const std::uint32_t perThread = kSessionOpsPerThread[cfg];
            for (std::uint32_t tid = 0; tid < threads; ++tid) {
                Rng64 rng(0x51A7E5A012345678ULL ^
                          (static_cast<std::uint64_t>(cfg) << 40u) ^
                          (static_cast<std::uint64_t>(tid) *
                           0x9E3779B97F4A7C15ULL));
                for (std::uint32_t i = 0; i < perThread; ++i) {
                    const std::uint64_t r = rng.next();
                    const std::uint32_t index =
                        static_cast<std::uint32_t>(r % kSessionKeysPerThread);
                    const std::uint32_t roll =
                        static_cast<std::uint32_t>((r >> 32u) % 100u);
                    std::uint8_t kind = 0;
                    if (roll < 40u) {
                        kind = 0;
                    } else if (roll < 70u) {
                        kind = 1;
                    } else if (roll < 85u) {
                        kind = 2;
                    } else {
                        kind = 3;
                    }
                    const std::uint32_t value =
                        static_cast<std::uint32_t>(r >> 16u) | 1u;
                    const std::uint32_t ttl =
                        48u + static_cast<std::uint32_t>((r >> 48u) & 63u);
                    HlSessionOp op{};
                    op.key = tid * kSessionKeysPerThread + index;
                    op.value = value;
                    op.expiry = i + ttl;
                    op.kind = kind;
                    built.ops.push_back(op);
                }
            }
        }
        return built;
    }();
    return corpus;
}

struct alignas(64) FtlSessionShard {
    ftl::mt::Mutex mutex;
    ftl::hashMap<std::uint32_t, std::uint64_t> table;
};

struct alignas(64) StlSessionShard {
    std::mutex mutex;
    std::unordered_map<std::uint32_t, std::uint64_t> table;
};

void RunFtlSessionsTtl(RunResult& result) {
    const HlSessionOp* const ops = GetSessionCorpus().ops.data();
    constexpr std::size_t kShardMax = 16u;
    FtlSessionShard shards[kShardMax];
    std::uint64_t threadChecksums[kShardMax] = {};
    std::uint32_t cfgOffset = 0;
    std::uint64_t checksum = kChecksumSeed;

    for (std::uint32_t cfg = 0; cfg < 2u; ++cfg) {
        const std::uint32_t threadCount = kSessionThreads[cfg];
        const std::uint32_t shardCount = kSessionShards[cfg];
        const std::uint32_t perThread = kSessionOpsPerThread[cfg];
        for (std::uint32_t s = 0; s < shardCount; ++s) {
            (void)shards[s].table.reserve(512u);
        }
        ftl::mt::Thread threads[kShardMax];
        for (std::uint32_t tid = 0; tid < threadCount; ++tid) {
            const HlSessionOp* chunk =
                ops + cfgOffset + static_cast<std::size_t>(tid) * perThread;
            threads[tid] = ftl::mt::Thread([&, tid, chunk, perThread,
                                           shardCount]() noexcept {
                std::uint64_t local = kChecksumSeed;
                for (std::uint32_t i = 0; i < perThread; ++i) {
                    const HlSessionOp& op = chunk[i];
                    const std::size_t shardIndex =
                        static_cast<std::size_t>(op.key & (shardCount - 1u));
                    FtlSessionShard& shard = shards[shardIndex];
                    std::uint64_t resultValue = 0;
                    {
                        ftl::mt::LockGuard<ftl::mt::Mutex> guard(shard.mutex);
                        if (op.kind == 0u) {
                            const std::uint64_t* entry = shard.table.find(op.key);
                            resultValue = 0x5555555555555555ULL;
                            if (entry != nullptr &&
                                static_cast<std::uint32_t>(*entry >> 32u) > i) {
                                resultValue = *entry & 0xFFFFFFFFULL;
                            }
                        } else if (op.kind == 1u) {
                            const std::uint64_t packed =
                                static_cast<std::uint64_t>(op.value) |
                                (static_cast<std::uint64_t>(op.expiry) << 32u);
                            (void)shard.table.insert(op.key, packed);
                            resultValue = static_cast<std::uint64_t>(op.key);
                        } else if (op.kind == 2u) {
                            std::uint64_t* entry = shard.table.find(op.key);
                            if (entry != nullptr) {
                                const std::uint64_t value =
                                    static_cast<std::uint64_t>(op.value) ^
                                    0xA5A5A5A5ULL;
                                *entry = value |
                                         (static_cast<std::uint64_t>(op.expiry) << 32u);
                                resultValue = value;
                            } else {
                                resultValue = 0x7777777777777777ULL;
                            }
                        } else {
                            const std::uint64_t* entry = shard.table.find(op.key);
                            bool erased = false;
                            if (entry != nullptr &&
                                static_cast<std::uint32_t>(*entry >> 32u) <= i) {
                                erased = shard.table.erase(op.key);
                            }
                            resultValue = erased ? 1ULL : 0ULL;
                        }
                    }
                    local = MixHash(local, resultValue);
                }
                threadChecksums[tid] = local;
            });
        }
        for (std::uint32_t tid = 0; tid < threadCount; ++tid) {
            threads[tid].join();
        }
        for (std::uint32_t tid = 0; tid < threadCount; ++tid) {
            checksum = MixHash(checksum, threadChecksums[tid]);
        }
        for (std::uint32_t s = 0; s < shardCount; ++s) {
            std::uint64_t sum = 0;
            std::uint64_t xr = 0;
            HlForEach(shards[s].table,
                      [&sum, &xr](std::uint32_t key,
                                  const std::uint64_t& packed) {
                          HlDigestEntry(sum, xr, key, packed);
                      });
            const std::uint64_t size =
                static_cast<std::uint64_t>(shards[s].table.size());
            checksum = MixHash(checksum, HlDigestFinish(sum, xr, size));
            shards[s].table.clear();
        }
        cfgOffset += threadCount * perThread;
    }
    checksum = MixHash(checksum, kSessionTotalOps);
    result.checksum = checksum;
    result.ops = kSessionTotalOps;
}

void RunStlSessionsTtl(RunResult& result) {
    const HlSessionOp* const ops = GetSessionCorpus().ops.data();
    constexpr std::size_t kShardMax = 16u;
    StlSessionShard shards[kShardMax];
    std::uint64_t threadChecksums[kShardMax] = {};
    std::uint32_t cfgOffset = 0;
    std::uint64_t checksum = kChecksumSeed;

    for (std::uint32_t cfg = 0; cfg < 2u; ++cfg) {
        const std::uint32_t threadCount = kSessionThreads[cfg];
        const std::uint32_t shardCount = kSessionShards[cfg];
        const std::uint32_t perThread = kSessionOpsPerThread[cfg];
        for (std::uint32_t s = 0; s < shardCount; ++s) {
            shards[s].table.reserve(512u);
        }
        std::thread threads[kShardMax];
        for (std::uint32_t tid = 0; tid < threadCount; ++tid) {
            const HlSessionOp* chunk =
                ops + cfgOffset + static_cast<std::size_t>(tid) * perThread;
            threads[tid] = std::thread([&, tid, chunk, perThread,
                                        shardCount]() {
                std::uint64_t local = kChecksumSeed;
                for (std::uint32_t i = 0; i < perThread; ++i) {
                    const HlSessionOp& op = chunk[i];
                    const std::size_t shardIndex =
                        static_cast<std::size_t>(op.key & (shardCount - 1u));
                    StlSessionShard& shard = shards[shardIndex];
                    std::uint64_t resultValue = 0;
                    {
                        std::lock_guard<std::mutex> guard(shard.mutex);
                        if (op.kind == 0u) {
                            const auto it = shard.table.find(op.key);
                            resultValue = 0x5555555555555555ULL;
                            if (it != shard.table.end() &&
                                static_cast<std::uint32_t>(it->second >> 32u) > i) {
                                resultValue = it->second & 0xFFFFFFFFULL;
                            }
                        } else if (op.kind == 1u) {
                            const std::uint64_t packed =
                                static_cast<std::uint64_t>(op.value) |
                                (static_cast<std::uint64_t>(op.expiry) << 32u);
                            shard.table.insert_or_assign(op.key, packed);
                            resultValue = static_cast<std::uint64_t>(op.key);
                        } else if (op.kind == 2u) {
                            const auto it = shard.table.find(op.key);
                            if (it != shard.table.end()) {
                                const std::uint64_t value =
                                    static_cast<std::uint64_t>(op.value) ^
                                    0xA5A5A5A5ULL;
                                it->second = value |
                                             (static_cast<std::uint64_t>(op.expiry) << 32u);
                                resultValue = value;
                            } else {
                                resultValue = 0x7777777777777777ULL;
                            }
                        } else {
                            const auto it = shard.table.find(op.key);
                            bool erased = false;
                            if (it != shard.table.end() &&
                                static_cast<std::uint32_t>(it->second >> 32u) <= i) {
                                erased = shard.table.erase(op.key) != 0u;
                            }
                            resultValue = erased ? 1ULL : 0ULL;
                        }
                    }
                    local = MixHash(local, resultValue);
                }
                threadChecksums[tid] = local;
            });
        }
        for (std::uint32_t tid = 0; tid < threadCount; ++tid) {
            threads[tid].join();
        }
        for (std::uint32_t tid = 0; tid < threadCount; ++tid) {
            checksum = MixHash(checksum, threadChecksums[tid]);
        }
        for (std::uint32_t s = 0; s < shardCount; ++s) {
            std::uint64_t sum = 0;
            std::uint64_t xr = 0;
            HlForEach(shards[s].table,
                      [&sum, &xr](std::uint32_t key,
                                  const std::uint64_t& packed) {
                          HlDigestEntry(sum, xr, key, packed);
                      });
            const std::uint64_t size =
                static_cast<std::uint64_t>(shards[s].table.size());
            checksum = MixHash(checksum, HlDigestFinish(sum, xr, size));
            shards[s].table.clear();
        }
        cfgOffset += threadCount * perThread;
    }
    checksum = MixHash(checksum, kSessionTotalOps);
    result.checksum = checksum;
    result.ops = kSessionTotalOps;
}

// ---------------------------------------------------------------------------
// 2. Sliding / token bucket rate limiter
// ---------------------------------------------------------------------------

constexpr std::uint32_t kRateThreads = 8u;
constexpr std::uint32_t kRateShards = 8u;
constexpr std::uint32_t kRateChecksPerThread = 250000u;
constexpr std::uint32_t kRateTotalChecks = kRateThreads * kRateChecksPerThread;
constexpr std::uint32_t kRateKeysPerThread = 16u;

struct HlRateCorpus {
    std::vector<std::uint8_t> keys;
};

const HlRateCorpus& GetRateCorpus() {
    static const HlRateCorpus corpus = []() {
        HlRateCorpus built;
        built.keys.reserve(kRateTotalChecks);
        for (std::uint32_t tid = 0; tid < kRateThreads; ++tid) {
            Rng64 rng(0x9A7B0C1D2E3F4455ULL ^
                      (static_cast<std::uint64_t>(tid) *
                       0xD1B54A32D192ED03ULL));
            for (std::uint32_t i = 0; i < kRateChecksPerThread; ++i) {
                const std::uint32_t idx =
                    static_cast<std::uint32_t>(rng.next() % kRateKeysPerThread);
                built.keys.push_back(
                    static_cast<std::uint8_t>(tid * kRateKeysPerThread + idx));
            }
        }
        return built;
    }();
    return corpus;
}

struct HlBucket {
    std::uint32_t tokens;
    std::uint32_t lastTick;
};

struct alignas(64) FtlRateShard {
    ftl::mt::Mutex mutex;
    ftl::hashMap<std::uint32_t, HlBucket> buckets;
    ftl::hashMap<std::uint32_t, HlBucket> groups;
};

struct alignas(64) StlRateShard {
    std::mutex mutex;
    std::unordered_map<std::uint32_t, HlBucket> buckets;
    std::unordered_map<std::uint32_t, HlBucket> groups;
};

void RunFtlRateLimiter(RunResult& result) {
    const std::uint8_t* const keys = GetRateCorpus().keys.data();
    FtlRateShard shards[kRateShards];
    for (std::uint32_t s = 0; s < kRateShards; ++s) {
        (void)shards[s].buckets.reserve(32u);
        (void)shards[s].groups.reserve(16u);
    }
    ftl::Atomic<std::uint64_t> allowedTotal{0u};
    std::uint64_t threadChecksums[kRateThreads] = {};
    ftl::mt::Thread threads[kRateThreads];
    for (std::uint32_t tid = 0; tid < kRateThreads; ++tid) {
        const std::uint8_t* chunk =
            keys + static_cast<std::size_t>(tid) * kRateChecksPerThread;
        threads[tid] = ftl::mt::Thread([&, tid, chunk]() noexcept {
            std::uint64_t local = kChecksumSeed;
            std::uint64_t localAllowed = 0;
            for (std::uint32_t tick = 0; tick < kRateChecksPerThread; ++tick) {
                const std::uint32_t key = chunk[tick];
                FtlRateShard& shard =
                    shards[static_cast<std::size_t>(key & (kRateShards - 1u))];
                bool allowed = false;
                {
                    ftl::mt::LockGuard<ftl::mt::Mutex> guard(shard.mutex);
                    const std::uint32_t groupKey = key & ~8u;
                    HlBucket* bucket = shard.buckets.find(key);
                    if (bucket == nullptr) {
                        HlBucket fresh{};
                        fresh.tokens = 8u;
                        fresh.lastTick = tick;
                        (void)shard.buckets.insert(key, fresh);
                        bucket = shard.buckets.find(key);
                    } else {
                        const std::uint32_t elapsed = tick - bucket->lastTick;
                        const std::uint32_t add = elapsed / 16u;
                        if (add != 0u) {
                            std::uint32_t total = bucket->tokens + add;
                            if (total > 8u) {
                                total = 8u;
                            }
                            bucket->tokens = total;
                            bucket->lastTick += add * 16u;
                        }
                    }
                    HlBucket* group = shard.groups.find(groupKey);
                    if (group == nullptr) {
                        HlBucket freshGroup{};
                        freshGroup.tokens = 8u;
                        freshGroup.lastTick = tick;
                        (void)shard.groups.insert(groupKey, freshGroup);
                        group = shard.groups.find(groupKey);
                    } else {
                        const std::uint32_t elapsed = tick - group->lastTick;
                        const std::uint32_t add = elapsed / 16u;
                        if (add != 0u) {
                            std::uint32_t total = group->tokens + add;
                            if (total > 8u) {
                                total = 8u;
                            }
                            group->tokens = total;
                            group->lastTick += add * 16u;
                        }
                    }
                    if (bucket != nullptr && group != nullptr &&
                        bucket->tokens != 0u && group->tokens != 0u) {
                        --bucket->tokens;
                        --group->tokens;
                        allowed = true;
                        ++localAllowed;
                    }
                }
                local = MixHash(local, allowed ? 1ULL : 0ULL);
            }
            (void)allowedTotal.fetch_add(localAllowed,
                                         ftl::MemoryOrder::Relaxed);
            threadChecksums[tid] = local;
        });
    }
    for (std::uint32_t tid = 0; tid < kRateThreads; ++tid) {
        threads[tid].join();
    }
    std::uint64_t checksum = kChecksumSeed;
    for (std::uint32_t tid = 0; tid < kRateThreads; ++tid) {
        checksum = MixHash(checksum, threadChecksums[tid]);
    }
    checksum = MixHash(checksum, allowedTotal.load(ftl::MemoryOrder::Acquire));
    for (std::uint32_t s = 0; s < kRateShards; ++s) {
        std::uint64_t sum = 0;
        std::uint64_t xr = 0;
        HlForEach(shards[s].buckets,
                  [&sum, &xr](std::uint32_t key, const HlBucket& bucket) {
                      const std::uint64_t packed =
                          (static_cast<std::uint64_t>(bucket.tokens) << 32u) |
                          static_cast<std::uint64_t>(bucket.lastTick);
                      HlDigestEntry(sum, xr, key, packed);
                  });
        checksum = MixHash(
            checksum,
            HlDigestFinish(sum, xr,
                           static_cast<std::uint64_t>(shards[s].buckets.size())));
        std::uint64_t groupSum = 0;
        std::uint64_t groupXr = 0;
        HlForEach(shards[s].groups,
                  [&groupSum, &groupXr](std::uint32_t key,
                                        const HlBucket& bucket) {
                      const std::uint64_t packed =
                          (static_cast<std::uint64_t>(bucket.tokens) << 32u) |
                          static_cast<std::uint64_t>(bucket.lastTick);
                      HlDigestEntry(groupSum, groupXr, key, packed);
                  });
        checksum = MixHash(
            checksum,
            HlDigestFinish(
                groupSum, groupXr,
                static_cast<std::uint64_t>(shards[s].groups.size())));
    }
    checksum = MixHash(checksum, kRateTotalChecks);
    result.checksum = checksum;
    result.ops = kRateTotalChecks;
}

void RunStlRateLimiter(RunResult& result) {
    const std::uint8_t* const keys = GetRateCorpus().keys.data();
    StlRateShard shards[kRateShards];
    for (std::uint32_t s = 0; s < kRateShards; ++s) {
        shards[s].buckets.reserve(32u);
        shards[s].groups.reserve(16u);
    }
    std::atomic<std::uint64_t> allowedTotal{0u};
    std::uint64_t threadChecksums[kRateThreads] = {};
    std::thread threads[kRateThreads];
    for (std::uint32_t tid = 0; tid < kRateThreads; ++tid) {
        const std::uint8_t* chunk =
            keys + static_cast<std::size_t>(tid) * kRateChecksPerThread;
        threads[tid] = std::thread([&, tid, chunk]() {
            std::uint64_t local = kChecksumSeed;
            std::uint64_t localAllowed = 0;
            for (std::uint32_t tick = 0; tick < kRateChecksPerThread; ++tick) {
                const std::uint32_t key = chunk[tick];
                StlRateShard& shard =
                    shards[static_cast<std::size_t>(key & (kRateShards - 1u))];
                bool allowed = false;
                {
                    std::lock_guard<std::mutex> guard(shard.mutex);
                    const std::uint32_t groupKey = key & ~8u;
                    auto it = shard.buckets.find(key);
                    if (it == shard.buckets.end()) {
                        HlBucket fresh{};
                        fresh.tokens = 8u;
                        fresh.lastTick = tick;
                        it = shard.buckets.emplace(key, fresh).first;
                    } else {
                        HlBucket& bucket = it->second;
                        const std::uint32_t elapsed = tick - bucket.lastTick;
                        const std::uint32_t add = elapsed / 16u;
                        if (add != 0u) {
                            std::uint32_t total = bucket.tokens + add;
                            if (total > 8u) {
                                total = 8u;
                            }
                            bucket.tokens = total;
                            bucket.lastTick += add * 16u;
                        }
                    }
                    auto git = shard.groups.find(groupKey);
                    if (git == shard.groups.end()) {
                        HlBucket freshGroup{};
                        freshGroup.tokens = 8u;
                        freshGroup.lastTick = tick;
                        git = shard.groups.emplace(groupKey, freshGroup).first;
                    } else {
                        HlBucket& group = git->second;
                        const std::uint32_t elapsed = tick - group.lastTick;
                        const std::uint32_t add = elapsed / 16u;
                        if (add != 0u) {
                            std::uint32_t total = group.tokens + add;
                            if (total > 8u) {
                                total = 8u;
                            }
                            group.tokens = total;
                            group.lastTick += add * 16u;
                        }
                    }
                    if (it->second.tokens != 0u && git->second.tokens != 0u) {
                        --it->second.tokens;
                        --git->second.tokens;
                        allowed = true;
                        ++localAllowed;
                    }
                }
                local = MixHash(local, allowed ? 1ULL : 0ULL);
            }
            allowedTotal.fetch_add(localAllowed, std::memory_order_relaxed);
            threadChecksums[tid] = local;
        });
    }
    for (std::uint32_t tid = 0; tid < kRateThreads; ++tid) {
        threads[tid].join();
    }
    std::uint64_t checksum = kChecksumSeed;
    for (std::uint32_t tid = 0; tid < kRateThreads; ++tid) {
        checksum = MixHash(checksum, threadChecksums[tid]);
    }
    checksum = MixHash(checksum, allowedTotal.load(std::memory_order_acquire));
    for (std::uint32_t s = 0; s < kRateShards; ++s) {
        std::uint64_t sum = 0;
        std::uint64_t xr = 0;
        HlForEach(shards[s].buckets,
                  [&sum, &xr](std::uint32_t key, const HlBucket& bucket) {
                      const std::uint64_t packed =
                          (static_cast<std::uint64_t>(bucket.tokens) << 32u) |
                          static_cast<std::uint64_t>(bucket.lastTick);
                      HlDigestEntry(sum, xr, key, packed);
                  });
        checksum = MixHash(
            checksum,
            HlDigestFinish(sum, xr,
                           static_cast<std::uint64_t>(shards[s].buckets.size())));
        std::uint64_t groupSum = 0;
        std::uint64_t groupXr = 0;
        HlForEach(shards[s].groups,
                  [&groupSum, &groupXr](std::uint32_t key,
                                        const HlBucket& bucket) {
                      const std::uint64_t packed =
                          (static_cast<std::uint64_t>(bucket.tokens) << 32u) |
                          static_cast<std::uint64_t>(bucket.lastTick);
                      HlDigestEntry(groupSum, groupXr, key, packed);
                  });
        checksum = MixHash(
            checksum,
            HlDigestFinish(
                groupSum, groupXr,
                static_cast<std::uint64_t>(shards[s].groups.size())));
    }
    checksum = MixHash(checksum, kRateTotalChecks);
    result.checksum = checksum;
    result.ops = kRateTotalChecks;
}

// ---------------------------------------------------------------------------
// 3. HTTP/1.1 zero-copy router and parser
// ---------------------------------------------------------------------------

constexpr std::uint32_t kHttpRequestCount = 100000u;

struct HlHttpCorpus {
    std::vector<char> bytes;
    std::vector<std::uint32_t> offsets;
};

void HlAppendUint(std::string& out, std::uint64_t value) {
    char buffer[32];
    std::size_t count = 0;
    do {
        buffer[count++] =
            static_cast<char>('0' + static_cast<int>(value % 10u));
        value /= 10u;
    } while (value != 0u);
    while (count != 0u) {
        --count;
        out.push_back(buffer[count]);
    }
}

const HlHttpCorpus& GetHttpCorpus() {
    static const HlHttpCorpus corpus = []() {
        HlHttpCorpus built;
        built.bytes.reserve(static_cast<std::size_t>(kHttpRequestCount) * 180u);
        built.offsets.reserve(static_cast<std::size_t>(kHttpRequestCount) + 1u);
        Rng64 rng(0x48545450434F5250ULL);
        const char* methods[4] = {"GET", "POST", "PUT", "DELETE"};
        const char* staticPaths[8] = {
            "/api/v1/users", "/api/v1/users", "/api/v1/orders",
            "/api/v1/orders", "/api/v1/products", "/api/v1/payments",
            "/api/v1/cart", "/health"};
        const std::uint32_t staticMethods[8] = {0u, 1u, 0u, 1u,
                                                0u, 1u, 2u, 0u};
        const char* queryKeys[8] = {"page", "limit", "sort", "filter",
                                    "debug", "q", "trace", "fields"};
        std::string line;
        line.reserve(256);
        for (std::uint32_t i = 0; i < kHttpRequestCount; ++i) {
            built.offsets.push_back(
                static_cast<std::uint32_t>(built.bytes.size()));
            line.clear();
            const std::uint64_t r = rng.next();
            const std::uint32_t kind = static_cast<std::uint32_t>(r % 100u);
            std::uint32_t method = static_cast<std::uint32_t>(rng.next() % 4u);
            line += methods[method];
            line.push_back(' ');
            std::uint64_t param = 0;
            if (kind < 65u) {
                const std::uint32_t route =
                    static_cast<std::uint32_t>(rng.next() % 8u);
                method = staticMethods[route];
                line += staticPaths[route];
            } else if (kind < 92u) {
                method = (kind < 85u) ? 0u : 3u;
                if (method == 0u) {
                    line += "/api/v1/users/";
                } else {
                    line += "/api/v1/orders/";
                    method = 3u;
                }
                param = 100u + static_cast<std::uint32_t>(rng.next() % 90000u);
                HlAppendUint(line, param);
            } else {
                line += "/api/v1/unknown/";
                HlAppendUint(line, rng.next() % 1000u);
            }
            const std::uint32_t queryCount =
                static_cast<std::uint32_t>(rng.next() % 7u);
            if (queryCount != 0u) {
                line.push_back('?');
                const std::uint32_t qBase =
                    static_cast<std::uint32_t>(rng.next() % 8u);
                for (std::uint32_t q = 0; q < queryCount; ++q) {
                    if (q != 0u) {
                        line.push_back('&');
                    }
                    const std::uint32_t qk = (qBase + q) % 8u;
                    line += queryKeys[qk];
                    line.push_back('=');
                    if (qk == 0u || qk == 1u) {
                        HlAppendUint(line, 1u + rng.next() % 500u);
                    } else if (qk == 2u) {
                        line += ((rng.next() & 1u) != 0u) ? "asc" : "desc";
                    } else {
                        HlAppendUint(line, rng.next() % 100000u);
                    }
                }
            }
            line += " HTTP/1.1\r\n";
            line += "host: api.example.com\r\n";
            line += "user-agent: ftl-bench/1.0\r\n";
            line += "accept: application/json\r\n";
            line += "accept-encoding: gzip, deflate\r\n";
            line += "accept-language: en-US,en;q=0.9\r\n";
            line += "connection: keep-alive\r\n";
            line += "cache-control: no-cache\r\n";
            line += "authorization: bearer tok_";
            HlAppendUint(line, rng.next() % 1000000000u);
            line += "\r\n";
            line += "x-request-id: req-";
            HlAppendUint(line, rng.next() % 1000000u);
            line += "\r\n";
            line += "x-trace-id: trace-";
            HlAppendUint(line, rng.next());
            line += "\r\n";
            line += "x-api-version: 2026-12-21\r\n";
            if (method != 0u || (i & 3u) == 0u) {
                line += "content-length: ";
                HlAppendUint(line, rng.next() % 4096u);
                line += "\r\n";
            }
            if (method == 1u || method == 2u) {
                line += "content-type: application/json\r\n";
            }
            if ((i & 1u) == 0u) {
                line += "x-forwarded-for: 10.0.";
                HlAppendUint(line, rng.next() % 250u);
                line.push_back('.');
                HlAppendUint(line, 1u + rng.next() % 250u);
                line += "\r\n";
            }
            if ((i % 3u) == 0u) {
                line += "origin: https://console.example.com\r\n";
            }
            if ((i % 5u) == 0u) {
                line += "referer: https://console.example.com/app\r\n";
            }
            line += "\r\n";
            built.bytes.insert(built.bytes.end(), line.begin(), line.end());
        }
        built.offsets.push_back(static_cast<std::uint32_t>(built.bytes.size()));
        return built;
    }();
    return corpus;
}

HL_FORCE_INLINE std::uint32_t HlMethodIndex(const char* data, std::size_t length) noexcept {
    if (length == 3u && data[0] == 'G' && data[1] == 'E' && data[2] == 'T') {
        return 0u;
    }
    if (length == 4u && data[0] == 'P' && data[1] == 'O' && data[2] == 'S' &&
        data[3] == 'T') {
        return 1u;
    }
    if (length == 3u && data[0] == 'P' && data[1] == 'U' && data[2] == 'T') {
        return 2u;
    }
    if (length == 6u && data[0] == 'D' && data[1] == 'E' && data[2] == 'L' &&
        data[3] == 'E' && data[4] == 'T' && data[5] == 'E') {
        return 3u;
    }
    return 4u;
}

HL_FORCE_INLINE bool HlParseRequestId(const char* data, std::size_t length,
                             std::uint64_t& out) noexcept {
    if (data == nullptr || length <= 4u) {
        return false;
    }
    if (data[0] != 'r' || data[1] != 'e' || data[2] != 'q' || data[3] != '-') {
        return false;
    }
    return HlParseUint(data + 4, length - 4u, out);
}

struct HlRequestFields {
    std::uint32_t routeId;
    std::uint32_t methodIndex;
    std::uint64_t param;
    std::uint64_t hostHash;
    std::uint64_t authHash;
    std::uint64_t requestId;
    std::uint64_t page;
    std::uint64_t limit;
    std::uint64_t sortHash;
    std::uint64_t headerDigest;
    std::uint64_t queryDigest;
};

HL_FORCE_INLINE std::uint64_t HlHashRequest(const HlRequestFields& fields) noexcept {
    std::uint64_t hash = kChecksumSeed;
    hash = MixHash(hash, fields.routeId);
    hash = MixHash(hash, fields.methodIndex);
    hash = MixHash(hash, fields.param);
    hash = MixHash(hash, fields.hostHash);
    hash = MixHash(hash, fields.authHash);
    hash = MixHash(hash, fields.requestId);
    hash = MixHash(hash, fields.page);
    hash = MixHash(hash, fields.limit);
    hash = MixHash(hash, fields.sortHash);
    hash = MixHash(hash, fields.headerDigest);
    hash = MixHash(hash, fields.queryDigest);
    return hash;
}

struct HlRoute {
    std::uint32_t ids[4];
};

struct FtlHttpParser {
    ftl::hashMap<HlByteSlice, HlRoute> routes;
    ftl::hashMap<HlByteSlice, HlByteSlice> headers;
    ftl::hashMap<HlByteSlice, HlByteSlice> query;

    FtlHttpParser() {
        (void)routes.reserve(8u);
        (void)headers.reserve(16u);
        (void)query.reserve(8u);
        AddRoute(HlLiteral("/api/v1/users"), 0u, 1u);
        AddRoute(HlLiteral("/api/v1/users"), 1u, 2u);
        AddRoute(HlLiteral("/api/v1/orders"), 0u, 3u);
        AddRoute(HlLiteral("/api/v1/orders"), 1u, 4u);
        AddRoute(HlLiteral("/api/v1/products"), 0u, 5u);
        AddRoute(HlLiteral("/api/v1/payments"), 1u, 6u);
        AddRoute(HlLiteral("/api/v1/cart"), 2u, 7u);
        AddRoute(HlLiteral("/api/v1/cart"), 3u, 8u);
        AddRoute(HlLiteral("/health"), 0u, 9u);
    }

    void AddRoute(HlByteSlice path, std::uint32_t method,
                  std::uint32_t routeId) noexcept {
        HlRoute* existing = routes.find(path);
        if (existing == nullptr) {
            HlRoute route{};
            route.ids[0] = 0u;
            route.ids[1] = 0u;
            route.ids[2] = 0u;
            route.ids[3] = 0u;
            route.ids[method] = routeId;
            (void)routes.insert(path, route);
            return;
        }
        existing->ids[method] = routeId;
    }

    void ParseQuery(const char* begin, const char* end,
                    std::uint64_t& sum, std::uint64_t& xr,
                    std::uint32_t& count) noexcept {
        const char* cursor = begin;
        while (cursor < end) {
            const char* amp = HlFindChar(cursor, end, '&');
            if (amp == nullptr) {
                amp = end;
            }
            if (amp > cursor) {
                const char* eq = HlFindChar(cursor, amp, '=');
                if (eq == nullptr) {
                    eq = amp;
                }
                const HlByteSlice key{cursor, HlSpanLen(cursor, eq)};
                const char* valStart = (eq < amp) ? (eq + 1) : eq;
                const HlByteSlice value{valStart, HlSpanLen(valStart, amp)};
                (void)query.insert(key, value);
                HlDigestEntry(sum, xr, HlChecksumBytes(key.data, key.length),
                              HlChecksumBytes(value.data, value.length));
                ++count;
            }
            cursor = (amp < end) ? (amp + 1) : end;
        }
    }

    std::uint64_t Parse(ftl::span<const char> request) noexcept {
        headers.clear();
        query.clear();
        const char* const data = request.data();
        const char* const end = data + request.size();
        const char* cursor = data;

        const char* lineEnd = HlFindChar(cursor, end, '\n');
        if (lineEnd == nullptr) {
            lineEnd = end;
        }
        const char* lineStop = lineEnd;
        if (lineStop > cursor && lineStop[-1] == '\r') {
            --lineStop;
        }
        const char* space = HlFindChar(cursor, lineStop, ' ');
        const char* token = (space != nullptr) ? space : lineStop;
        const std::uint32_t methodIndex = HlMethodIndex(cursor, HlSpanLen(cursor, token));
        if (space == nullptr) {
            token = lineStop;
        } else {
            token = space + 1;
        }
        const char* targetStart = token;
        const char* space2 = HlFindChar(token, lineStop, ' ');
        const char* const targetEnd = (space2 != nullptr) ? space2 : lineStop;
        const char* qmark = HlFindChar(targetStart, targetEnd, '?');
        if (qmark == nullptr) {
            qmark = targetEnd;
        }
        const HlByteSlice path{targetStart, HlSpanLen(targetStart, qmark)};
        std::uint64_t querySum = 0;
        std::uint64_t queryXr = 0;
        std::uint32_t queryCount = 0;
        if (qmark < targetEnd) {
            ParseQuery(qmark + 1, targetEnd, querySum, queryXr, queryCount);
        }
        cursor = (lineEnd < end) ? (lineEnd + 1) : end;

        std::uint64_t headerSum = 0;
        std::uint64_t headerXr = 0;
        std::uint32_t headerCount = 0;
        while (cursor < end) {
            const char* next = HlFindChar(cursor, end, '\n');
            if (next == nullptr) {
                next = end;
            }
            const char* headerStop = next;
            if (headerStop > cursor && headerStop[-1] == '\r') {
                --headerStop;
            }
            if (headerStop == cursor) {
                cursor = (next < end) ? (next + 1) : end;
                break;
            }
            const char* colon = HlFindChar(cursor, headerStop, ':');
            if (colon != nullptr && colon < headerStop) {
                const HlByteSlice key{cursor, HlSpanLen(cursor, colon)};
                const char* valueStart = colon + 1;
                while (valueStart < headerStop && *valueStart == ' ') {
                    ++valueStart;
                }
                const HlByteSlice value{valueStart,
                                        HlSpanLen(valueStart, headerStop)};
                (void)headers.insert(key, value);
                HlDigestEntry(headerSum, headerXr,
                              HlChecksumBytes(key.data, key.length),
                              HlChecksumBytes(value.data, value.length));
                ++headerCount;
            }
            cursor = (next < end) ? (next + 1) : end;
        }

        std::uint32_t routeId = 0;
        std::uint64_t param = 0;
        const HlRoute* route = routes.find(path);
        if (route != nullptr && methodIndex < 4u) {
            routeId = route->ids[methodIndex];
        }
        if (routeId == 0u) {
            const HlByteSlice userPrefix = HlLiteral("/api/v1/users/");
            const HlByteSlice orderPrefix = HlLiteral("/api/v1/orders/");
            if (methodIndex == 0u && HlStartsWith(path, userPrefix) &&
                path.length > userPrefix.length) {
                std::uint64_t id = 0;
                if (HlParseUint(path.data + userPrefix.length,
                                path.length - userPrefix.length, id)) {
                    routeId = 10u;
                    param = id;
                }
            } else if ((methodIndex == 0u || methodIndex == 3u) &&
                       HlStartsWith(path, orderPrefix) &&
                       path.length > orderPrefix.length) {
                std::uint64_t id = 0;
                if (HlParseUint(path.data + orderPrefix.length,
                                path.length - orderPrefix.length, id)) {
                    routeId = (methodIndex == 0u) ? 11u : 12u;
                    param = id;
                }
            }
        }

        const HlByteSlice* host = headers.find(HlLiteral("host"));
        const HlByteSlice* auth = headers.find(HlLiteral("authorization"));
        const HlByteSlice* reqId = headers.find(HlLiteral("x-request-id"));
        const HlByteSlice* pageSlice = query.find(HlLiteral("page"));
        const HlByteSlice* limitSlice = query.find(HlLiteral("limit"));
        const HlByteSlice* sortSlice = query.find(HlLiteral("sort"));

        HlRequestFields fields{};
        fields.routeId = routeId;
        fields.methodIndex = methodIndex;
        fields.param = param;
        fields.hostHash =
            (host != nullptr) ? HlChecksumBytes(host->data, host->length) : 0u;
        fields.authHash =
            (auth != nullptr) ? HlChecksumBytes(auth->data, auth->length) : 0u;
        fields.requestId = 0;
        if (reqId != nullptr) {
            std::uint64_t id = 0;
            if (HlParseRequestId(reqId->data, reqId->length, id)) {
                fields.requestId = id;
            }
        }
        fields.page = 0;
        if (pageSlice != nullptr) {
            std::uint64_t parsedPage = 0;
            if (HlParseUint(pageSlice->data, pageSlice->length, parsedPage)) {
                fields.page = parsedPage;
            }
        }
        fields.limit = 0;
        if (limitSlice != nullptr) {
            std::uint64_t parsedLimit = 0;
            if (HlParseUint(limitSlice->data, limitSlice->length, parsedLimit)) {
                fields.limit = parsedLimit;
            }
        }
        fields.sortHash =
            (sortSlice != nullptr)
                ? HlChecksumBytes(sortSlice->data, sortSlice->length)
                : 0u;
        fields.headerDigest =
            HlDigestFinish(headerSum, headerXr, headerCount);
        fields.queryDigest = HlDigestFinish(querySum, queryXr, queryCount);
        return HlHashRequest(fields);
    }
};

struct StlHttpParser {
    std::unordered_map<std::string_view, HlRoute> routes;
    std::unordered_map<std::string_view, std::string_view> headers;
    std::unordered_map<std::string_view, std::string_view> query;

    StlHttpParser() {
        routes.reserve(16u);
        headers.reserve(16u);
        query.reserve(8u);
        AddRoute("/api/v1/users", 0u, 1u);
        AddRoute("/api/v1/users", 1u, 2u);
        AddRoute("/api/v1/orders", 0u, 3u);
        AddRoute("/api/v1/orders", 1u, 4u);
        AddRoute("/api/v1/products", 0u, 5u);
        AddRoute("/api/v1/payments", 1u, 6u);
        AddRoute("/api/v1/cart", 2u, 7u);
        AddRoute("/api/v1/cart", 3u, 8u);
        AddRoute("/health", 0u, 9u);
    }

    void AddRoute(std::string_view path, std::uint32_t method,
                  std::uint32_t routeId) {
        auto it = routes.find(path);
        if (it == routes.end()) {
            HlRoute route{};
            route.ids[0] = 0u;
            route.ids[1] = 0u;
            route.ids[2] = 0u;
            route.ids[3] = 0u;
            route.ids[method] = routeId;
            routes.emplace(path, route);
            return;
        }
        it->second.ids[method] = routeId;
    }

    void ParseQuery(std::string_view text, std::uint64_t& sum,
                    std::uint64_t& xr, std::uint32_t& count) {
        std::size_t cursor = 0;
        const std::size_t end = text.size();
        while (cursor < end) {
            std::size_t amp = text.find('&', cursor);
            if (amp == std::string_view::npos) {
                amp = end;
            }
            if (amp > cursor) {
                const std::string_view item = text.substr(cursor, amp - cursor);
                const std::size_t eq = item.find('=');
                std::string_view key = item;
                std::string_view value;
                if (eq != std::string_view::npos) {
                    key = item.substr(0, eq);
                    value = item.substr(eq + 1);
                }
                query.insert_or_assign(key, value);
                HlDigestEntry(sum, xr, HlChecksumBytes(key.data(), key.size()),
                              HlChecksumBytes(value.data(), value.size()));
                ++count;
            }
            cursor = (amp < end) ? (amp + 1) : end;
        }
    }

    std::uint64_t Parse(const char* data, std::size_t length) {
        headers.clear();
        query.clear();
        const std::string_view request(data, length);
        const std::size_t lineEnd = request.find("\r\n");
        const std::string_view line =
            (lineEnd == std::string_view::npos)
                ? request
                : request.substr(0, lineEnd);
        const std::size_t space1 = line.find(' ');
        const std::string_view method =
            (space1 == std::string_view::npos) ? line : line.substr(0, space1);
        const std::uint32_t methodIndex =
            HlMethodIndex(method.data(), method.size());
        const std::size_t targetStartPos =
            (space1 == std::string_view::npos) ? line.size() : (space1 + 1);
        const std::size_t space2 = line.find(' ', targetStartPos);
        const std::string_view target =
            (space2 == std::string_view::npos)
                ? line.substr(targetStartPos)
                : line.substr(targetStartPos, space2 - targetStartPos);
        const std::size_t qmark = target.find('?');
        const std::string_view path =
            (qmark == std::string_view::npos) ? target : target.substr(0, qmark);
        std::uint64_t querySum = 0;
        std::uint64_t queryXr = 0;
        std::uint32_t queryCount = 0;
        if (qmark != std::string_view::npos) {
            ParseQuery(target.substr(qmark + 1), querySum, queryXr, queryCount);
        }
        std::size_t cursor =
            (lineEnd == std::string_view::npos) ? length : (lineEnd + 2);
        std::uint64_t headerSum = 0;
        std::uint64_t headerXr = 0;
        std::uint32_t headerCount = 0;
        while (cursor < length) {
            std::size_t next = request.find("\r\n", cursor);
            if (next == std::string_view::npos) {
                next = length;
            }
            if (next == cursor) {
                cursor = (next < length) ? (next + 2) : length;
                break;
            }
            const std::string_view headerLine =
                request.substr(cursor, next - cursor);
            const std::size_t colon = headerLine.find(':');
            if (colon != std::string_view::npos) {
                std::string_view key = headerLine.substr(0, colon);
                std::string_view value = headerLine.substr(colon + 1);
                while (!value.empty() && value.front() == ' ') {
                    value.remove_prefix(1);
                }
                headers.insert_or_assign(key, value);
                HlDigestEntry(headerSum, headerXr,
                              HlChecksumBytes(key.data(), key.size()),
                              HlChecksumBytes(value.data(), value.size()));
                ++headerCount;
            }
            cursor = (next < length) ? (next + 2) : length;
        }

        std::uint32_t routeId = 0;
        std::uint64_t param = 0;
        const auto routeIt = routes.find(path);
        if (routeIt != routes.end() && methodIndex < 4u) {
            routeId = routeIt->second.ids[methodIndex];
        }
        if (routeId == 0u) {
            constexpr std::string_view userPrefix = "/api/v1/users/";
            constexpr std::string_view orderPrefix = "/api/v1/orders/";
            if (methodIndex == 0u && path.size() > userPrefix.size() &&
                path.substr(0, userPrefix.size()) == userPrefix) {
                std::uint64_t id = 0;
                if (HlParseUint(path.data() + userPrefix.size(),
                                path.size() - userPrefix.size(), id)) {
                    routeId = 10u;
                    param = id;
                }
            } else if ((methodIndex == 0u || methodIndex == 3u) &&
                       path.size() > orderPrefix.size() &&
                       path.substr(0, orderPrefix.size()) == orderPrefix) {
                std::uint64_t id = 0;
                if (HlParseUint(path.data() + orderPrefix.size(),
                                path.size() - orderPrefix.size(), id)) {
                    routeId = (methodIndex == 0u) ? 11u : 12u;
                    param = id;
                }
            }
        }

        const auto hostIt = headers.find("host");
        const auto authIt = headers.find("authorization");
        const auto reqIdIt = headers.find("x-request-id");
        const auto pageIt = query.find("page");
        const auto limitIt = query.find("limit");
        const auto sortIt = query.find("sort");

        HlRequestFields fields{};
        fields.routeId = routeId;
        fields.methodIndex = methodIndex;
        fields.param = param;
        if (hostIt != headers.end()) {
            fields.hostHash =
                HlChecksumBytes(hostIt->second.data(), hostIt->second.size());
        }
        if (authIt != headers.end()) {
            fields.authHash =
                HlChecksumBytes(authIt->second.data(), authIt->second.size());
        }
        fields.requestId = 0;
        if (reqIdIt != headers.end()) {
            std::uint64_t id = 0;
            if (HlParseRequestId(reqIdIt->second.data(),
                                 reqIdIt->second.size(), id)) {
                fields.requestId = id;
            }
        }
        fields.page = 0;
        if (pageIt != query.end()) {
            std::uint64_t parsedPage = 0;
            if (HlParseUint(pageIt->second.data(), pageIt->second.size(),
                            parsedPage)) {
                fields.page = parsedPage;
            }
        }
        fields.limit = 0;
        if (limitIt != query.end()) {
            std::uint64_t parsedLimit = 0;
            if (HlParseUint(limitIt->second.data(), limitIt->second.size(),
                            parsedLimit)) {
                fields.limit = parsedLimit;
            }
        }
        if (sortIt != query.end()) {
            fields.sortHash =
                HlChecksumBytes(sortIt->second.data(), sortIt->second.size());
        }
        fields.headerDigest =
            HlDigestFinish(headerSum, headerXr, headerCount);
        fields.queryDigest = HlDigestFinish(querySum, queryXr, queryCount);
        return HlHashRequest(fields);
    }
};

void RunFtlHttpRouter(RunResult& result) {
    const HlHttpCorpus& corpus = GetHttpCorpus();
    const char* const bytes = corpus.bytes.data();
    const std::uint32_t* const offsets = corpus.offsets.data();
    FtlHttpParser parser;
    std::uint64_t checksum = kChecksumSeed;
    for (std::uint32_t i = 0; i < kHttpRequestCount; ++i) {
        const std::uint32_t start = offsets[i];
        const std::uint32_t finish = offsets[i + 1u];
        ftl::span<const char> request(bytes + start,
                                      static_cast<std::size_t>(finish - start));
        checksum = MixHash(checksum, parser.Parse(request));
    }
    checksum = MixHash(checksum, static_cast<std::uint64_t>(kHttpRequestCount));
    result.checksum = checksum;
    result.ops = kHttpRequestCount;
}

void RunStlHttpRouter(RunResult& result) {
    const HlHttpCorpus& corpus = GetHttpCorpus();
    const char* const bytes = corpus.bytes.data();
    const std::uint32_t* const offsets = corpus.offsets.data();
    StlHttpParser parser;
    std::uint64_t checksum = kChecksumSeed;
    for (std::uint32_t i = 0; i < kHttpRequestCount; ++i) {
        const std::uint32_t start = offsets[i];
        const std::uint32_t finish = offsets[i + 1u];
        checksum = MixHash(
            checksum,
            parser.Parse(bytes + start,
                         static_cast<std::size_t>(finish - start)));
    }
    checksum = MixHash(checksum, static_cast<std::uint64_t>(kHttpRequestCount));
    result.checksum = checksum;
    result.ops = kHttpRequestCount;
}

// ---------------------------------------------------------------------------
// 4. JSON KV log ingest
// ---------------------------------------------------------------------------

constexpr std::uint32_t kJsonMessageCount = 500000u;

struct HlJsonCorpus {
    std::vector<char> bytes;
    std::vector<std::uint32_t> offsets;
};

const HlJsonCorpus& GetJsonCorpus() {
    static const HlJsonCorpus corpus = []() {
        HlJsonCorpus built;
        built.bytes.reserve(static_cast<std::size_t>(kJsonMessageCount) * 112u);
        built.offsets.reserve(static_cast<std::size_t>(kJsonMessageCount) + 1u);
        Rng64 rng(0x4A534F4E4C4F4731ULL);
        const char* levels[4] = {"INFO", "WARN", "ERROR", "DEBUG"};
        const char* services[8] = {"auth", "billing", "orders", "search",
                                   "cart", "pay", "ship", "mail"};
        const char* tenants[16] = {
            "acme-corp", "globex", "initech", "umbrella",
            "stark-ind", "wayne-ent", "cyberdyne", "tyrell",
            "weyland", "aperture", "blackmesa", "osscorp",
            "virtucon", "dunder-mif", "pied-piper", "hooli-inc"};
        const char* messages[5] = {"request completed ok", "cache miss",
                                   "db timeout", "retrying upstream",
                                   "token refreshed"};
        std::string line;
        line.reserve(180);
        for (std::uint32_t i = 0; i < kJsonMessageCount; ++i) {
            built.offsets.push_back(
                static_cast<std::uint32_t>(built.bytes.size()));
            line.clear();
            const std::uint64_t r = rng.next();
            const std::uint32_t levelIndex =
                static_cast<std::uint32_t>(r % 12u);
            std::uint32_t level = 0;
            if (levelIndex < 6u) {
                level = 0;
            } else if (levelIndex < 9u) {
                level = 1;
            } else if (levelIndex < 11u) {
                level = 2;
            } else {
                level = 3;
            }
            const std::uint32_t service =
                static_cast<std::uint32_t>(rng.next() % 8u);
            const std::uint32_t uid =
                static_cast<std::uint32_t>(rng.next() % 100000u);
            const std::uint32_t lat =
                static_cast<std::uint32_t>(rng.next() % 400u);
            const std::uint32_t message =
                static_cast<std::uint32_t>(rng.next() % 5u);
            const std::uint32_t tenant =
                static_cast<std::uint32_t>(rng.next() % 16u);
            line += "{\"ts\":";
            HlAppendUint(line, 1700000000ULL + static_cast<std::uint64_t>(i / 3u));
            line += ",\"lvl\":\"";
            line += levels[level];
            line += "\",\"svc\":\"";
            line += services[service];
            line += "\",\"tenant\":\"";
            line += tenants[tenant];
            line += "\",\"uid\":";
            HlAppendUint(line, uid);
            line += ",\"lat\":";
            HlAppendUint(line, lat);
            line += ",\"msg\":\"";
            line += messages[message];
            line += "\"}";
            built.bytes.insert(built.bytes.end(), line.begin(), line.end());
        }
        built.offsets.push_back(static_cast<std::uint32_t>(built.bytes.size()));
        return built;
    }();
    return corpus;
}

struct HlJsonParsed {
    HlByteSlice ts;
    HlByteSlice lvl;
    HlByteSlice svc;
    HlByteSlice tenant;
    HlByteSlice uid;
    HlByteSlice lat;
    HlByteSlice msg;
};

struct HlJsonInfo {
    std::uint64_t ts;
    std::uint64_t uid;
    std::uint64_t lat;
    std::uint32_t level;
    std::uint64_t eventHash;
    HlByteSlice svc;
    HlByteSlice tenant;
    HlByteSlice msg;
    bool matched;
};

HL_FORCE_INLINE void HlJsonSetField(const HlByteSlice& key,
                                    const HlByteSlice& value,
                                    HlJsonParsed& fields) noexcept {
    const char* text = key.data;
    if (key.length == 2u) {
        if (text[0] == 't' && text[1] == 's') {
            fields.ts = value;
        }
        return;
    }
    if (key.length == 3u) {
        if (text[0] == 'l' && text[1] == 'v' && text[2] == 'l') {
            fields.lvl = value;
        } else if (text[0] == 's' && text[1] == 'v' && text[2] == 'c') {
            fields.svc = value;
        } else if (text[0] == 'u' && text[1] == 'i' && text[2] == 'd') {
            fields.uid = value;
        } else if (text[0] == 'l' && text[1] == 'a' && text[2] == 't') {
            fields.lat = value;
        } else if (text[0] == 'm' && text[1] == 's' && text[2] == 'g') {
            fields.msg = value;
        }
        return;
    }
    if (key.length == 6u && text[0] == 't' && text[1] == 'e' &&
        text[2] == 'n' && text[3] == 'a' && text[4] == 'n' &&
        text[5] == 't') {
        fields.tenant = value;
    }
}

HL_FORCE_INLINE bool HlDecodeLevel(const HlByteSlice& lvl,
                                   std::uint32_t& level) noexcept {
    if (lvl.length == 4u && lvl.data != nullptr) {
        const char* text = lvl.data;
        if (text[0] == 'I' && text[1] == 'N' && text[2] == 'F' &&
            text[3] == 'O') {
            level = 0u;
            return true;
        }
        if (text[0] == 'W' && text[1] == 'A' && text[2] == 'R' &&
            text[3] == 'N') {
            level = 1u;
            return true;
        }
        return false;
    }
    if (lvl.length == 5u && lvl.data != nullptr) {
        const char* text = lvl.data;
        if (text[0] == 'E' && text[1] == 'R' && text[2] == 'R' &&
            text[3] == 'O' && text[4] == 'R') {
            level = 2u;
            return true;
        }
        if (text[0] == 'D' && text[1] == 'E' && text[2] == 'B' &&
            text[3] == 'U' && text[4] == 'G') {
            level = 3u;
            return true;
        }
        return false;
    }
    return false;
}

HL_FORCE_INLINE void HlJsonFinalize(HlJsonInfo& info) noexcept {
    info.matched = (info.level == 2u) || (info.lat >= 250u);
    info.eventHash = 0;
    if (info.matched) {
        std::uint64_t hash = kChecksumSeed;
        hash = MixHash(hash, info.ts);
        hash = MixHash(hash, info.uid);
        hash = MixHash(hash, info.lat);
        hash = MixHash(hash, static_cast<std::uint64_t>(info.level));
        hash = MixHash(hash, HlChecksumBytes(info.svc.data, info.svc.length));
        hash = MixHash(hash,
                       HlChecksumBytes(info.tenant.data, info.tenant.length));
        hash = MixHash(hash, HlChecksumBytes(info.msg.data, info.msg.length));
        info.eventHash = hash;
    }
}

HL_FORCE_INLINE bool HlJsonDecode(const HlJsonParsed& parsed,
                                  HlJsonInfo& info) noexcept {
    std::uint64_t ts = 0;
    std::uint64_t uid = 0;
    std::uint64_t lat = 0;
    if (!HlParseUint(parsed.ts.data, parsed.ts.length, ts) ||
        !HlParseUint(parsed.uid.data, parsed.uid.length, uid) ||
        !HlParseUint(parsed.lat.data, parsed.lat.length, lat)) {
        return false;
    }
    std::uint32_t level = 0;
    if (!HlDecodeLevel(parsed.lvl, level)) {
        return false;
    }
    if (parsed.svc.data == nullptr || parsed.svc.length == 0u ||
        parsed.tenant.data == nullptr || parsed.tenant.length == 0u ||
        parsed.msg.data == nullptr || parsed.msg.length == 0u) {
        return false;
    }
    info.ts = ts;
    info.uid = uid;
    info.lat = lat;
    info.level = level;
    info.svc = parsed.svc;
    info.tenant = parsed.tenant;
    info.msg = parsed.msg;
    HlJsonFinalize(info);
    return true;
}

inline bool HlParseJsonGeneric(const char* data, std::size_t length,
                               HlJsonParsed& fields) noexcept {
    const char* p = data;
    const char* const end = p + length;
    while (p < end && *p == ' ') {
        ++p;
    }
    if (p >= end || *p != '{') {
        return false;
    }
    ++p;
    for (;;) {
        if (p >= end) {
            return false;
        }
        if (*p == '}') {
            ++p;
            break;
        }
        if (*p != '"') {
            return false;
        }
        ++p;
        const char* keyStart = p;
        const char* keyEnd = p;
        while (keyEnd < end && *keyEnd != '"') {
            ++keyEnd;
        }
        if (keyEnd >= end) {
            return false;
        }
        const HlByteSlice key{keyStart, HlSpanLen(keyStart, keyEnd)};
        p = keyEnd + 1;
        if (p < end && *p == ' ') {
            do {
                ++p;
            } while (p < end && *p == ' ');
        }
        if (p >= end || *p != ':') {
            return false;
        }
        ++p;
        if (p < end && *p == ' ') {
            do {
                ++p;
            } while (p < end && *p == ' ');
        }
        if (p >= end) {
            return false;
        }
        const char* valStart = p;
        const char* valEnd = p;
        if (*p == '"') {
            ++p;
            valStart = p;
            const char* quote = p;
            while (quote < end && *quote != '"') {
                ++quote;
            }
            if (quote >= end) {
                return false;
            }
            valEnd = quote;
            p = quote + 1;
        } else {
            while (p < end && *p != ',' && *p != '}') {
                ++p;
            }
            valEnd = p;
            while (valEnd > valStart && valEnd[-1] == ' ') {
                --valEnd;
            }
        }
        const HlByteSlice value{valStart, HlSpanLen(valStart, valEnd)};
        HlJsonSetField(key, value, fields);
        if (p < end && *p == ' ') {
            do {
                ++p;
            } while (p < end && *p == ' ');
        }
        if (p >= end) {
            return false;
        }
        if (*p == ',') {
            ++p;
            continue;
        }
        if (*p == '}') {
            ++p;
            break;
        }
        return false;
    }
    return true;
}

inline bool HlParseJsonFtl(ftl::span<const char> input,
                           HlJsonParsed& fields) noexcept {
    return HlParseJsonGeneric(input.data(), input.size(), fields);
}

inline bool HlParseJsonStl(std::string_view input,
                           HlJsonParsed& fields) noexcept {
    return HlParseJsonGeneric(input.data(), input.size(), fields);
}

struct HlSvcStats {
    std::uint64_t count;
    std::uint64_t latSum;
};

inline void HlFtlAddStat(ftl::hashMap<HlByteSlice, HlSvcStats>& map,
                         HlByteSlice key, std::uint64_t lat) noexcept {
    HlSvcStats* it = map.find(key);
    if (it == nullptr) {
        HlSvcStats value{1u, lat};
        (void)map.insert(key, value);
        return;
    }
    it->count += 1u;
    it->latSum += lat;
}

inline void HlStlAddStat(
    std::unordered_map<std::string_view, HlSvcStats>& map,
    HlByteSlice key, std::uint64_t lat) noexcept {
    const std::string_view view(key.data, key.length);
    auto it = map.find(view);
    if (it == map.end()) {
        map.emplace(view, HlSvcStats{1u, lat});
        return;
    }
    it->second.count += 1u;
    it->second.latSum += lat;
}

void RunFtlJsonIngest(RunResult& result) {
    const HlJsonCorpus& corpus = GetJsonCorpus();
    const char* const bytes = corpus.bytes.data();
    const std::uint32_t* const offsets = corpus.offsets.data();
    ftl::hashMap<HlByteSlice, HlSvcStats> stats;
    ftl::hashMap<HlByteSlice, HlSvcStats> tenantStats;
    ftl::hashMap<HlByteSlice, HlSvcStats> msgStats;
    (void)stats.reserve(16u);
    (void)tenantStats.reserve(16u);
    (void)msgStats.reserve(8u);
    std::uint64_t filteredChecksum = kChecksumSeed;
    std::uint64_t filteredCount = 0;
    std::uint64_t parsedCount = 0;
    for (std::uint32_t i = 0; i < kJsonMessageCount; ++i) {
        const std::uint32_t start = offsets[i];
        const std::uint32_t finish = offsets[i + 1u];
        ftl::span<const char> message(
            bytes + start, static_cast<std::size_t>(finish - start));
        HlJsonParsed parsed{};
        if (!HlParseJsonFtl(message, parsed)) {
            continue;
        }
        HlJsonInfo info{};
        if (!HlJsonDecode(parsed, info)) {
            continue;
        }
        ++parsedCount;
        HlFtlAddStat(stats, info.svc, info.lat);
        HlFtlAddStat(tenantStats, info.tenant, info.lat);
        HlFtlAddStat(msgStats, info.msg, info.lat);
        if (info.matched) {
            ++filteredCount;
            filteredChecksum = MixHash(filteredChecksum, info.eventHash);
        }
    }
    std::uint64_t sum = 0;
    std::uint64_t xr = 0;
    HlForEach(stats, [&sum, &xr](const HlByteSlice& key,
                                 const HlSvcStats& value) {
        const std::uint64_t packed = MixHash(value.count, value.latSum);
        HlDigestEntry(sum, xr, HlChecksumBytes(key.data, key.length), packed);
    });
    std::uint64_t tenantSum = 0;
    std::uint64_t tenantXr = 0;
    HlForEach(tenantStats, [&tenantSum, &tenantXr](const HlByteSlice& key,
                                                   const HlSvcStats& value) {
        const std::uint64_t packed = MixHash(value.count, value.latSum);
        HlDigestEntry(tenantSum, tenantXr, HlChecksumBytes(key.data, key.length),
                      packed);
    });
    std::uint64_t msgSum = 0;
    std::uint64_t msgXr = 0;
    HlForEach(msgStats, [&msgSum, &msgXr](const HlByteSlice& key,
                                          const HlSvcStats& value) {
        const std::uint64_t packed = MixHash(value.count, value.latSum);
        HlDigestEntry(msgSum, msgXr, HlChecksumBytes(key.data, key.length),
                      packed);
    });
    std::uint64_t checksum = MixHash(filteredChecksum, filteredCount);
    checksum = MixHash(checksum,
                       HlDigestFinish(sum, xr,
                                      static_cast<std::uint64_t>(stats.size())));
    checksum = MixHash(
        checksum,
        HlDigestFinish(tenantSum, tenantXr,
                       static_cast<std::uint64_t>(tenantStats.size())));
    checksum = MixHash(
        checksum,
        HlDigestFinish(msgSum, msgXr,
                       static_cast<std::uint64_t>(msgStats.size())));
    checksum = MixHash(checksum, parsedCount);
    checksum = MixHash(checksum, static_cast<std::uint64_t>(kJsonMessageCount));
    result.checksum = checksum;
    result.ops = kJsonMessageCount;
}

void RunStlJsonIngest(RunResult& result) {
    const HlJsonCorpus& corpus = GetJsonCorpus();
    const char* const bytes = corpus.bytes.data();
    const std::uint32_t* const offsets = corpus.offsets.data();
    std::unordered_map<std::string_view, HlSvcStats> stats;
    std::unordered_map<std::string_view, HlSvcStats> tenantStats;
    std::unordered_map<std::string_view, HlSvcStats> msgStats;
    stats.reserve(16u);
    tenantStats.reserve(16u);
    msgStats.reserve(8u);
    std::uint64_t filteredChecksum = kChecksumSeed;
    std::uint64_t filteredCount = 0;
    std::uint64_t parsedCount = 0;
    for (std::uint32_t i = 0; i < kJsonMessageCount; ++i) {
        const std::uint32_t start = offsets[i];
        const std::uint32_t finish = offsets[i + 1u];
        const std::string_view message(bytes + start,
                                       static_cast<std::size_t>(finish - start));
        HlJsonParsed parsed{};
        if (!HlParseJsonStl(message, parsed)) {
            continue;
        }
        HlJsonInfo info{};
        if (!HlJsonDecode(parsed, info)) {
            continue;
        }
        ++parsedCount;
        HlStlAddStat(stats, info.svc, info.lat);
        HlStlAddStat(tenantStats, info.tenant, info.lat);
        HlStlAddStat(msgStats, info.msg, info.lat);
        if (info.matched) {
            ++filteredCount;
            filteredChecksum = MixHash(filteredChecksum, info.eventHash);
        }
    }
    std::uint64_t sum = 0;
    std::uint64_t xr = 0;
    for (const auto& entry : stats) {
        const std::uint64_t packed = MixHash(entry.second.count, entry.second.latSum);
        HlDigestEntry(sum, xr,
                      HlChecksumBytes(entry.first.data(), entry.first.size()), packed);
    }
    std::uint64_t tenantSum = 0;
    std::uint64_t tenantXr = 0;
    for (const auto& entry : tenantStats) {
        const std::uint64_t packed = MixHash(entry.second.count, entry.second.latSum);
        HlDigestEntry(tenantSum, tenantXr,
                      HlChecksumBytes(entry.first.data(), entry.first.size()), packed);
    }
    std::uint64_t msgSum = 0;
    std::uint64_t msgXr = 0;
    for (const auto& entry : msgStats) {
        const std::uint64_t packed = MixHash(entry.second.count, entry.second.latSum);
        HlDigestEntry(msgSum, msgXr,
                      HlChecksumBytes(entry.first.data(), entry.first.size()), packed);
    }
    std::uint64_t checksum = MixHash(filteredChecksum, filteredCount);
    checksum = MixHash(checksum,
                       HlDigestFinish(sum, xr,
                                      static_cast<std::uint64_t>(stats.size())));
    checksum = MixHash(
        checksum,
        HlDigestFinish(tenantSum, tenantXr,
                       static_cast<std::uint64_t>(tenantStats.size())));
    checksum = MixHash(
        checksum,
        HlDigestFinish(msgSum, msgXr,
                       static_cast<std::uint64_t>(msgStats.size())));
    checksum = MixHash(checksum, parsedCount);
    checksum = MixHash(checksum, static_cast<std::uint64_t>(kJsonMessageCount));
    result.checksum = checksum;
    result.ops = kJsonMessageCount;
}

// ---------------------------------------------------------------------------
// 5. Economy order book with ledger and tx deduplication
// ---------------------------------------------------------------------------

constexpr std::size_t kEcoTxCount = 300000u;
constexpr std::uint32_t kEcoAccounts = 512u;
constexpr std::uint32_t kEcoPriceMin = 100u;
constexpr std::uint32_t kEcoLevels = 64u;

enum : std::uint32_t {
    kEcoKindDeposit = 0u,
    kEcoKindPlace = 1u,
    kEcoKindCancel = 2u,
    kEcoKindTransfer = 3u,
};

struct HlEcoTx {
    std::uint32_t txId;
    std::uint32_t target;
    std::uint32_t account;
    std::uint32_t kind;
    std::uint32_t side;
    std::uint32_t price;
    std::uint32_t qty;
};

struct HlEcoCorpus {
    std::vector<HlEcoTx> txs;
};

const HlEcoCorpus& GetEcoCorpus() {
    static const HlEcoCorpus corpus = []() {
        HlEcoCorpus built;
        built.txs.reserve(kEcoTxCount);
        Rng64 rng(0xE0C0B00C12345678ULL);
        std::uint32_t recentTx[16] = {};
        std::uint32_t placed[256] = {};
        std::uint32_t recentCount = 0;
        std::uint32_t placedCount = 0;
        std::uint32_t nextTx = 1u;
        for (std::size_t i = 0; i < kEcoTxCount; ++i) {
            HlEcoTx tx{};
            const bool duplicate = (i > 0u) && ((i % 13u) == 7u);
            if (duplicate && recentCount > 0u) {
                tx.txId = recentTx[(i * 5u + 3u) % recentCount];
            } else {
                tx.txId = (nextTx * 2654435761u) ^ 0x9E3779B9u;
                ++nextTx;
            }
            const std::uint64_t roll = rng.next() % 100u;
            std::uint32_t kind = kEcoKindDeposit;
            if (roll < 30u) {
                kind = kEcoKindPlace;
            } else if (roll < 55u) {
                kind = kEcoKindCancel;
            } else if (roll < 78u) {
                kind = kEcoKindDeposit;
            } else {
                kind = kEcoKindTransfer;
            }
            const std::uint32_t account =
                static_cast<std::uint32_t>(rng.next() % kEcoAccounts);
            const std::uint32_t side = static_cast<std::uint32_t>(rng.next() & 1u);
            const std::uint32_t price =
                kEcoPriceMin + 8u + static_cast<std::uint32_t>(rng.next() % 17u);
            const std::uint32_t qty =
                1u + static_cast<std::uint32_t>(rng.next() % 8u);
            tx.account = account;
            tx.kind = kind;
            tx.side = side;
            tx.price = price;
            tx.qty = qty;
            tx.target = 0;
            if (kind == kEcoKindDeposit) {
                tx.qty = 1u + static_cast<std::uint32_t>(rng.next() % 10u);
                tx.side = 0u;
                tx.price = 0u;
            } else if (kind == kEcoKindTransfer) {
                tx.target = static_cast<std::uint32_t>(rng.next() % kEcoAccounts);
                tx.qty = 1u + static_cast<std::uint32_t>(rng.next() % 5u);
                tx.side = 0u;
                tx.price = 0u;
            } else if (kind == kEcoKindCancel) {
                if (placedCount > 0u) {
                    const std::uint32_t slots =
                        (placedCount < 256u) ? placedCount : 256u;
                    tx.target =
                        placed[static_cast<std::size_t>(rng.next() % slots)];
                }
                tx.side = 0u;
                tx.price = 0u;
                tx.qty = 0u;
            } else if (!duplicate) {
                placed[placedCount % 256u] = tx.txId;
                ++placedCount;
            }
            recentTx[i % 16u] = tx.txId;
            if (recentCount < 16u) {
                ++recentCount;
            }
            built.txs.push_back(tx);
        }
        return built;
    }();
    return corpus;
}

struct HlEcoAccount {
    std::int64_t cash;
    std::int64_t shares;
};

struct HlEcoActive {
    std::int64_t remaining;
    std::uint32_t account;
    std::uint32_t meta;
};

struct HlEcoLedger {
    std::int64_t qty;
    std::uint32_t txId;
    std::uint32_t a;
    std::uint32_t b;
    std::uint32_t packed;
};

template <template <typename, typename> class Map,
          template <typename> class Vec>
class HlEcoEngine {
public:
    using AccountMap = Map<std::uint32_t, HlEcoAccount>;
    using SeenMap = Map<std::uint32_t, std::uint8_t>;
    using ActiveMap = Map<std::uint32_t, HlEcoActive>;
    using LedgerVec = Vec<HlEcoLedger>;
    using IdVec = Vec<std::uint32_t>;

    struct Level {
        IdVec ids;
        std::uint32_t head;
        std::uint32_t active;
    };

    AccountMap accounts;
    SeenMap seen;
    ActiveMap active;
    LedgerVec ledger;
    Level bids[kEcoLevels];
    Level asks[kEcoLevels];
    std::int32_t bestBid;
    std::int32_t bestAsk;
    std::uint64_t tradeCount;
    std::uint64_t duplicateCount;

    HlEcoEngine()
        : bestBid(-1), bestAsk(static_cast<std::int32_t>(kEcoLevels)),
          tradeCount(0), duplicateCount(0) {
        for (std::uint32_t i = 0; i < kEcoLevels; ++i) {
            bids[i].head = 0u;
            bids[i].active = 0u;
            asks[i].head = 0u;
            asks[i].active = 0u;
            (void)bids[i].ids.reserve(64u);
            (void)asks[i].ids.reserve(64u);
        }
        HlMapReserve(accounts, static_cast<std::size_t>(kEcoAccounts) * 2u);
        HlMapReserve(seen, kEcoTxCount);
        HlMapReserve(active, 4096u);
        (void)ledger.reserve(kEcoTxCount);
        for (std::uint32_t id = 0; id < kEcoAccounts; ++id) {
            HlEcoAccount account{};
            account.cash = 100000000;
            account.shares = 1000000;
            HlMapPut(accounts, id, account);
        }
    }

    void AdvanceBid() noexcept {
        while (bestBid >= 0 &&
               bids[static_cast<std::size_t>(bestBid)].active == 0u) {
            --bestBid;
        }
    }

    void AdvanceAsk() noexcept {
        while (bestAsk < static_cast<std::int32_t>(kEcoLevels) &&
               asks[static_cast<std::size_t>(bestAsk)].active == 0u) {
            ++bestAsk;
        }
    }

    void AddResting(std::uint32_t orderId, std::uint32_t account, bool sell,
                    std::uint32_t price, std::int64_t quantity) noexcept {
        const std::uint32_t levelIdx = price - kEcoPriceMin;
        Level& level =
            sell ? asks[static_cast<std::size_t>(levelIdx)]
                 : bids[static_cast<std::size_t>(levelIdx)];
        level.ids.push_back(orderId);
        ++level.active;
        HlEcoActive order{};
        order.remaining = quantity;
        order.account = account;
        order.meta = levelIdx | (sell ? 0x100u : 0u);
        HlMapPut(active, orderId, order);
        if (sell) {
            if (static_cast<std::int32_t>(levelIdx) < bestAsk) {
                bestAsk = static_cast<std::int32_t>(levelIdx);
            }
        } else if (static_cast<std::int32_t>(levelIdx) > bestBid) {
            bestBid = static_cast<std::int32_t>(levelIdx);
        }
    }

    void MatchOrder(const HlEcoTx& tx, bool sell) noexcept {
        HlEcoAccount* const taker = HlMapFind(accounts, tx.account);
        if (taker == nullptr) {
            return;
        }
        std::int64_t remaining = static_cast<std::int64_t>(tx.qty);
        const std::int64_t limit = static_cast<std::int64_t>(tx.price);
        while (remaining > 0) {
            if (!sell) {
                AdvanceAsk();
                if (bestAsk >= static_cast<std::int32_t>(kEcoLevels) ||
                    (static_cast<std::int64_t>(kEcoPriceMin) + bestAsk) >
                        limit) {
                    break;
                }
            } else {
                AdvanceBid();
                if (bestBid < 0 ||
                    (static_cast<std::int64_t>(kEcoPriceMin) + bestBid) <
                        limit) {
                    break;
                }
            }
            const std::int32_t levelIdx = sell ? bestBid : bestAsk;
            Level& level =
                sell ? bids[static_cast<std::size_t>(levelIdx)]
                     : asks[static_cast<std::size_t>(levelIdx)];
            while (level.head < level.ids.size() &&
                   HlMapFind(active, level.ids[level.head]) == nullptr) {
                ++level.head;
            }
            if (level.head >= level.ids.size()) {
                level.ids.clear();
                level.head = 0u;
                if (level.active == 0u) {
                    if (sell) {
                        --bestBid;
                    } else {
                        ++bestAsk;
                    }
                    continue;
                }
                break;
            }
            const std::uint32_t makerId = level.ids[level.head];
            HlEcoActive* const maker = HlMapFind(active, makerId);
            if (maker == nullptr) {
                ++level.head;
                continue;
            }
            const std::uint32_t makerAccount = maker->account;
            const std::int64_t makerRemaining = maker->remaining;
            const std::int64_t execPrice =
                static_cast<std::int64_t>(kEcoPriceMin) + levelIdx;
            const std::int64_t tradeQty =
                (remaining < makerRemaining) ? remaining : makerRemaining;
            const std::int64_t cost = tradeQty * execPrice;
            HlEcoAccount* const makerAcc =
                HlMapFind(accounts, static_cast<std::uint32_t>(makerAccount));
            if (makerAcc == nullptr) {
                break;
            }
            HlEcoAccount* buyerAcc = nullptr;
            HlEcoAccount* sellerAcc = nullptr;
            std::uint32_t buyerId = 0;
            std::uint32_t sellerId = 0;
            if (!sell) {
                buyerAcc = taker;
                sellerAcc = makerAcc;
                buyerId = tx.account;
                sellerId = makerAccount;
            } else {
                buyerAcc = makerAcc;
                sellerAcc = taker;
                buyerId = makerAccount;
                sellerId = tx.account;
            }
            buyerAcc->cash -= cost;
            sellerAcc->cash += cost;
            buyerAcc->shares += tradeQty;
            sellerAcc->shares -= tradeQty;
            HlEcoLedger entry{};
            entry.qty = tradeQty;
            entry.txId = tx.txId;
            entry.a = buyerId;
            entry.b = sellerId;
            entry.packed = static_cast<std::uint32_t>(execPrice) | (2u << 16u);
            ledger.push_back(entry);
            ++tradeCount;
            remaining -= tradeQty;
            maker->remaining -= tradeQty;
            if (maker->remaining <= 0) {
                (void)HlMapErase(active, makerId);
                ++level.head;
                if (level.active > 0u) {
                    --level.active;
                }
                if (level.active == 0u) {
                    level.ids.clear();
                    level.head = 0u;
                }
            }
        }
        if (remaining > 0) {
            AddResting(tx.txId, tx.account, sell, tx.price, remaining);
        }
    }

    void CancelOrder(std::uint32_t orderId) noexcept {
        HlEcoActive* const order = HlMapFind(active, orderId);
        if (order == nullptr) {
            return;
        }
        const std::uint32_t levelIdx = order->meta & 0xFFu;
        const bool sell = (order->meta & 0x100u) != 0u;
        (void)HlMapErase(active, orderId);
        Level& level =
            sell ? asks[static_cast<std::size_t>(levelIdx)]
                 : bids[static_cast<std::size_t>(levelIdx)];
        if (level.active > 0u) {
            --level.active;
        }
        if (level.active == 0u) {
            level.ids.clear();
            level.head = 0u;
        }
    }

    void Process(const HlEcoTx& tx) noexcept {
        if (!HlMapTryInsert(seen, tx.txId, static_cast<std::uint8_t>(1u))) {
            ++duplicateCount;
            return;
        }
        if (tx.kind == kEcoKindPlace) {
            MatchOrder(tx, tx.side != 0u);
            return;
        }
        if (tx.kind == kEcoKindCancel) {
            CancelOrder(tx.target);
            return;
        }
        if (tx.kind == kEcoKindDeposit) {
            HlEcoAccount* const account = HlMapFind(accounts, tx.account);
            if (account != nullptr) {
                const std::int64_t amount =
                    static_cast<std::int64_t>(tx.qty) * 1000;
                account->cash += amount;
                HlEcoLedger entry{};
                entry.qty = amount;
                entry.txId = tx.txId;
                entry.a = tx.account;
                entry.b = 0u;
                entry.packed = 0u;
                ledger.push_back(entry);
            }
            return;
        }
        const std::uint32_t targetAccount =
            static_cast<std::uint32_t>(tx.target);
        if (targetAccount == tx.account) {
            return;
        }
        HlEcoAccount* const from = HlMapFind(accounts, tx.account);
        HlEcoAccount* const to = HlMapFind(accounts, targetAccount);
        if (from == nullptr || to == nullptr) {
            return;
        }
        const std::int64_t amount = static_cast<std::int64_t>(tx.qty) * 100;
        from->cash -= amount;
        to->cash += amount;
        HlEcoLedger entry{};
        entry.qty = amount;
        entry.txId = tx.txId;
        entry.a = tx.account;
        entry.b = targetAccount;
        entry.packed = (1u << 16u);
        ledger.push_back(entry);
    }

    std::uint64_t ComputeChecksum() noexcept {
        std::uint64_t checksum = kChecksumSeed;
        checksum = MixHash(checksum, duplicateCount);
        checksum = MixHash(checksum, tradeCount);
        checksum = MixHash(checksum, static_cast<std::uint64_t>(seen.size()));
        checksum = MixHash(checksum, static_cast<std::uint64_t>(active.size()));
        std::uint64_t ledgerChain = kChecksumSeed;
        for (std::size_t i = 0; i < ledger.size(); ++i) {
            const HlEcoLedger& entry = ledger[i];
            const std::uint64_t hash = HlChecksumBytes(
                reinterpret_cast<const char*>(&entry), sizeof(entry));
            ledgerChain = MixHash(ledgerChain, hash);
        }
        checksum = MixHash(checksum, ledgerChain);
        std::uint64_t accountSum = 0;
        std::uint64_t accountXr = 0;
        HlForEach(accounts, [&accountSum, &accountXr](
                                std::uint32_t id,
                                const HlEcoAccount& account) {
            const std::uint64_t packed =
                MixHash(static_cast<std::uint64_t>(account.cash),
                        static_cast<std::uint64_t>(account.shares));
            HlDigestEntry(accountSum, accountXr, id, packed);
        });
        checksum = MixHash(
            checksum,
            HlDigestFinish(accountSum, accountXr,
                           static_cast<std::uint64_t>(accounts.size())));
        std::uint64_t activeSum = 0;
        std::uint64_t activeXr = 0;
        HlForEach(active, [&activeSum, &activeXr](
                              std::uint32_t orderId,
                              const HlEcoActive& order) {
            std::uint64_t packed = MixHash(order.account,
                                           static_cast<std::uint64_t>(order.remaining));
            packed = MixHash(packed, order.meta);
            HlDigestEntry(activeSum, activeXr, orderId, packed);
        });
        checksum = MixHash(
            checksum,
            HlDigestFinish(activeSum, activeXr,
                           static_cast<std::uint64_t>(active.size())));
        return checksum;
    }
};

void RunFtlEconomy(RunResult& result) {
    const HlEcoCorpus& corpus = GetEcoCorpus();
    HlEcoEngine<ftl::hashMap, ftl::vector> engine;
    for (std::size_t i = 0; i < corpus.txs.size(); ++i) {
        engine.Process(corpus.txs[i]);
    }
    result.checksum = engine.ComputeChecksum();
    result.ops = static_cast<std::uint64_t>(kEcoTxCount);
}

void RunStlEconomy(RunResult& result) {
    const HlEcoCorpus& corpus = GetEcoCorpus();
    HlEcoEngine<std::unordered_map, std::vector> engine;
    for (std::size_t i = 0; i < corpus.txs.size(); ++i) {
        engine.Process(corpus.txs[i]);
    }
    result.checksum = engine.ComputeChecksum();
    result.ops = static_cast<std::uint64_t>(kEcoTxCount);
}

// ---------------------------------------------------------------------------
// 6. Session storm
// ---------------------------------------------------------------------------

constexpr std::uint32_t kStormKeyCount = 512u;
constexpr std::uint32_t kStormOpCount = 400000u;

struct HlStormOp {
    std::uint32_t keyIndex;
    std::uint32_t kind;
    std::uint64_t value;
};

struct HlStormCorpus {
    std::vector<char> keyBytes;
    std::vector<std::uint32_t> keyOffsets;
    std::vector<HlStormOp> ops;
};

const HlStormCorpus& GetStormCorpus() {
    static const HlStormCorpus corpus = []() {
        HlStormCorpus built;
        built.keyOffsets.reserve(kStormKeyCount + 1u);
        built.keyBytes.reserve(static_cast<std::size_t>(kStormKeyCount) * 4u);
        for (std::uint32_t k = 0; k < kStormKeyCount; ++k) {
            built.keyOffsets.push_back(
                static_cast<std::uint32_t>(built.keyBytes.size()));
            char digits[4];
            std::uint32_t length = 0;
            std::uint32_t value = k;
            do {
                const std::uint32_t digit = value % 36u;
                digits[length++] = static_cast<char>(
                    digit < 10u ? static_cast<int>('0') + static_cast<int>(digit)
                                : static_cast<int>('a') + static_cast<int>(digit - 10u));
                value /= 36u;
            } while (value != 0u);
            while (length > 0u) {
                --length;
                built.keyBytes.push_back(digits[length]);
            }
        }
        built.keyOffsets.push_back(
            static_cast<std::uint32_t>(built.keyBytes.size()));
        built.ops.reserve(kStormOpCount);
        Rng64 opRng(0x53746F726D4F7073ULL);
        for (std::uint32_t i = 0; i < kStormOpCount; ++i) {
            const std::uint64_t r = opRng.next();
            HlStormOp op{};
            op.keyIndex =
                static_cast<std::uint32_t>((r >> 16u) % kStormKeyCount);
            const std::uint32_t roll =
                static_cast<std::uint32_t>((r >> 48u) % 100u);
            if (roll < 40u) {
                op.kind = 0u;
            } else if (roll < 55u) {
                op.kind = 1u;
            } else if (roll < 70u) {
                op.kind = 2u;
            } else {
                op.kind = 3u;
            }
            op.value = r ^ 0xD6E8FEB86659FD93ULL;
            built.ops.push_back(op);
        }
        return built;
    }();
    return corpus;
}

void RunFtlSessionStorm(RunResult& result) {
    const HlStormCorpus& corpus = GetStormCorpus();
    ftl::vector<ftl::string> keys;
    (void)keys.reserve(kStormKeyCount);
    for (std::uint32_t i = 0; i < kStormKeyCount; ++i) {
        const std::uint32_t start = corpus.keyOffsets[i];
        const std::uint32_t finish = corpus.keyOffsets[i + 1u];
        const ftl::string key(corpus.keyBytes.data() + start,
                              static_cast<ftl::Size>(finish - start));
        keys.push_back(key);
    }
    ftl::hashMap<ftl::string, std::uint64_t> map;
    (void)map.reserve(1024u);
    std::uint64_t checksum = kChecksumSeed;
    for (std::uint32_t i = 0; i < kStormOpCount; ++i) {
        const HlStormOp& op = corpus.ops[i];
        const ftl::string& key = keys[op.keyIndex];
        if (op.kind == 0u) {
            (void)map.insert(key, op.value);
        } else if (op.kind == 1u) {
            const std::uint64_t* found = map.find(key);
            checksum = HlStormMix(
                checksum, found != nullptr ? *found : 0x5555555555555555ULL);
        } else if (op.kind == 2u) {
            std::uint64_t* found = map.find(key);
            if (found != nullptr) {
                *found = op.value ^ 0xA5A5A5A5ULL;
                checksum = HlStormMix(checksum, *found);
            } else {
                checksum = HlStormMix(checksum, 0x7777777777777777ULL);
            }
        } else {
            const bool erased = map.erase(key);
            checksum = HlStormMix(checksum, erased ? 1ULL : 0ULL);
        }
    }
    std::uint64_t sum = 0;
    std::uint64_t xr = 0;
    HlForEach(map, [&sum, &xr](const ftl::string& key,
                               const std::uint64_t& value) {
        const std::uint64_t keyHash =
            HlChecksumBytes(key.data(), key.size());
        HlDigestEntry(sum, xr, keyHash, value);
    });
    checksum = MixHash(
        checksum,
        HlDigestFinish(sum, xr, static_cast<std::uint64_t>(map.size())));
    checksum = MixHash(checksum, static_cast<std::uint64_t>(kStormOpCount));
    result.checksum = checksum;
    result.ops = kStormOpCount;
}

void RunStlSessionStorm(RunResult& result) {
    const HlStormCorpus& corpus = GetStormCorpus();
    std::vector<std::string> keys;
    keys.reserve(kStormKeyCount);
    for (std::uint32_t i = 0; i < kStormKeyCount; ++i) {
        const std::uint32_t start = corpus.keyOffsets[i];
        const std::uint32_t finish = corpus.keyOffsets[i + 1u];
        keys.emplace_back(corpus.keyBytes.data() + start,
                          static_cast<std::size_t>(finish - start));
    }
    std::unordered_map<std::string, std::uint64_t> map;
    map.reserve(1024u);
    std::uint64_t checksum = kChecksumSeed;
    for (std::uint32_t i = 0; i < kStormOpCount; ++i) {
        const HlStormOp& op = corpus.ops[i];
        const std::string& key = keys[op.keyIndex];
        if (op.kind == 0u) {
            map.insert_or_assign(key, op.value);
        } else if (op.kind == 1u) {
            const auto it = map.find(key);
            checksum = HlStormMix(
                checksum,
                it != map.end() ? it->second : 0x5555555555555555ULL);
        } else if (op.kind == 2u) {
            const auto it = map.find(key);
            if (it != map.end()) {
                it->second = op.value ^ 0xA5A5A5A5ULL;
                checksum = HlStormMix(checksum, it->second);
            } else {
                checksum = HlStormMix(checksum, 0x7777777777777777ULL);
            }
        } else {
            const bool erased = map.erase(key) != 0u;
            checksum = HlStormMix(checksum, erased ? 1ULL : 0ULL);
        }
    }
    std::uint64_t sum = 0;
    std::uint64_t xr = 0;
    for (const auto& entry : map) {
        const std::uint64_t keyHash =
            HlChecksumBytes(entry.first.data(), entry.first.size());
        HlDigestEntry(sum, xr, keyHash, entry.second);
    }
    checksum = MixHash(
        checksum,
        HlDigestFinish(sum, xr, static_cast<std::uint64_t>(map.size())));
    checksum = MixHash(checksum, static_cast<std::uint64_t>(kStormOpCount));
    result.checksum = checksum;
    result.ops = kStormOpCount;
}

} // namespace
} // namespace ftlbench

namespace ftlbench {

void RegisterHighloadCases(std::vector<BenchCase>& cases) {
    cases.push_back(BenchCase{"highload", "hl_sharded_sessions_ttl", "op",
                              &RunFtlSessionsTtl, &RunStlSessionsTtl});
    cases.push_back(BenchCase{"highload", "hl_rate_limiter_sliding", "op",
                              &RunFtlRateLimiter, &RunStlRateLimiter});
    cases.push_back(BenchCase{"highload", "hl_http_router_parser", "op",
                              &RunFtlHttpRouter, &RunStlHttpRouter});
    cases.push_back(BenchCase{"highload", "hl_json_kv_log_ingest", "op",
                              &RunFtlJsonIngest, &RunStlJsonIngest});
    cases.push_back(BenchCase{"highload", "hl_economy_orderbook", "op",
                              &RunFtlEconomy, &RunStlEconomy});
    cases.push_back(BenchCase{"highload", "hl_session_storm", "op",
                              &RunFtlSessionStorm, &RunStlSessionStorm});
}

} // namespace ftlbench
