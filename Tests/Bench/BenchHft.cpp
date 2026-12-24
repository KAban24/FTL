#include "ftl.hpp"

#include "BenchHarness.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <map>
#include <thread>
#include <unordered_map>
#include <vector>

#if defined(__x86_64__) || defined(__i386__)
#  include <x86intrin.h>
#endif

namespace ftlbench {
namespace {

// ---------------------------------------------------------------------------
// Shared timing instrumentation and tail summarization.
// ---------------------------------------------------------------------------

constexpr uint64_t kHftBookTicks = 1000000u;
constexpr uint64_t kHftCodecMessages = 500000u;
constexpr uint64_t kHftRingSpscCount = 5000000u;
constexpr uint64_t kHftRingMpscPerProducer = 2500000u;
constexpr uint64_t kHftRingMpscProducers = 2u;
constexpr uint64_t kHftRingMpscCount =
    kHftRingMpscPerProducer * kHftRingMpscProducers;
constexpr uint64_t kHftClockCalls = 1000000u;
constexpr uint64_t kHftCancelOps = 1000000u;

constexpr uint64_t kMissSalt = 0xD1B54A32D192ED03ULL;
constexpr uint64_t kCodecErrorSalt = 0xBADF00D5EED12345ULL;
constexpr uint64_t kCancelInsertBit = 1ULL << 63u;
constexpr uint64_t kCancelKeyMask = (1ULL << 17u) - 1u;
constexpr uint64_t kCancelMix = 0x9E3779B97F4A7C15ULL;

alignas(64) uint64_t gTailSamples[1000000];
volatile uint64_t gClockDeltaSink = 0u;

inline uint64_t ReadTsc() noexcept {
#if defined(__x86_64__) || defined(__i386__)
    return static_cast<uint64_t>(__rdtsc());
#else
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
#endif
}

inline void CompilerBarrier() noexcept {
#if defined(__GNUC__) || defined(__clang__)
    __asm__ __volatile__("" ::: "memory");
#endif
}

inline void SpinPause() noexcept {
#if defined(__x86_64__) || defined(__i386__)
    __asm__ __volatile__("pause" ::: "memory");
#endif
}

double TscNsPerTick() noexcept {
    static const double kValue = []() noexcept {
        const auto wallStart = std::chrono::steady_clock::now();
        const uint64_t tscStart = ReadTsc();
        double elapsedNs = 0.0;
        uint64_t tscEnd = tscStart;
        do {
            const auto wallNow = std::chrono::steady_clock::now();
            tscEnd = ReadTsc();
            elapsedNs = std::chrono::duration<double, std::nano>(
                            wallNow - wallStart)
                            .count();
        } while (elapsedNs < 5000000.0);
        const double ticks = static_cast<double>(tscEnd - tscStart);
        return ticks > 0.0 ? elapsedNs / ticks : 1.0;
    }();
    return kValue;
}

uint64_t SelectOrderStat(const uint64_t* values, size_t count, size_t rank,
                         uint64_t maxValue) noexcept {
    uint64_t probe = maxValue | 1ULL;
    unsigned topBit = 0u;
    while (probe > 1ULL) {
        probe >>= 1u;
        ++topBit;
    }
    unsigned shift = (topBit / 8u) * 8u;
    uint64_t prefix = 0u;
    size_t remainingRank = rank;
    for (;;) {
        uint32_t histogram[256] = {};
        const unsigned highShift = shift + 8u;
        const uint64_t highMask =
            highShift >= 64u ? 0ULL : (~0ULL << highShift);
        const uint64_t expected = prefix & highMask;
        for (size_t i = 0; i < count; ++i) {
            const uint64_t value = values[i];
            if ((value & highMask) == expected) {
                const unsigned bucket =
                    static_cast<unsigned>((value >> shift) & 0xFFULL);
                ++histogram[bucket];
            }
        }
        size_t position = remainingRank;
        unsigned chosen = 0u;
        for (unsigned bucket = 0u; bucket < 256u; ++bucket) {
            const size_t bucketCount =
                static_cast<size_t>(histogram[bucket]);
            if (position < bucketCount) {
                chosen = bucket;
                break;
            }
            position -= bucketCount;
        }
        prefix |= static_cast<uint64_t>(chosen) << shift;
        remainingRank = position;
        if (shift == 0u) {
            return prefix;
        }
        shift -= 8u;
    }
}

void FillTailMetrics(const uint64_t* samples, size_t count, uint64_t maxValue,
                     double scale, RunResult& out) noexcept {
    out.tailCount = static_cast<uint64_t>(count);
    if (count == 0u) {
        out.tailP50Ns = 0.0;
        out.tailP99Ns = 0.0;
        out.tailP999Ns = 0.0;
        out.tailMaxNs = 0.0;
        return;
    }
    const uint64_t n = static_cast<uint64_t>(count);
    const uint64_t rankP50 = (n * 50u + 99u) / 100u;
    const uint64_t rankP99 = (n * 99u + 99u) / 100u;
    const uint64_t rankP999 = (n * 999u + 999u) / 1000u;
    const size_t k50 = rankP50 > 0u ? static_cast<size_t>(rankP50 - 1u) : 0u;
    const size_t k99 = rankP99 > 0u ? static_cast<size_t>(rankP99 - 1u) : 0u;
    const size_t k999 =
        rankP999 > 0u ? static_cast<size_t>(rankP999 - 1u) : 0u;
    const uint64_t v50 = SelectOrderStat(samples, count, k50, maxValue);
    const uint64_t v99 = SelectOrderStat(samples, count, k99, maxValue);
    const uint64_t v999 = SelectOrderStat(samples, count, k999, maxValue);
    out.tailP50Ns = static_cast<double>(v50) * scale;
    out.tailP99Ns = static_cast<double>(v99) * scale;
    out.tailP999Ns = static_cast<double>(v999) * scale;
    out.tailMaxNs = static_cast<double>(maxValue) * scale;
}

inline void ClearTail(RunResult& out) noexcept {
    out.tailCount = 0u;
    out.tailP50Ns = 0.0;
    out.tailP99Ns = 0.0;
    out.tailP999Ns = 0.0;
    out.tailMaxNs = 0.0;
}

// ---------------------------------------------------------------------------
// Case 1: L2/L3 order book.
// ---------------------------------------------------------------------------

enum class BookOp : uint8_t { Add = 0, Modify = 1, Cancel = 2, Match = 3 };

struct BookTick {
    uint64_t id;
    uint32_t level;
    uint32_t qty;
    BookOp op;
};

const std::vector<BookTick>& GetBookTicks() {
    static const std::vector<BookTick> kTicks = []() {
        constexpr uint32_t kOrderPool = 32768u;
        std::vector<BookTick> ticks;
        ticks.reserve(static_cast<size_t>(kHftBookTicks));
        Rng64 rng(0x8F3F73B5CF1C9ADEULL);
        std::vector<uint32_t> orderLevel(kOrderPool, 0u);
        std::vector<uint32_t> orderQty(kOrderPool, 0u);
        std::vector<uint32_t> active;
        active.reserve(kOrderPool);
        std::vector<uint32_t> freeIds;
        freeIds.reserve(kOrderPool);
        for (uint32_t i = 0u; i < kOrderPool; ++i) {
            freeIds.push_back(kOrderPool - 1u - i);
        }
        for (uint64_t i = 0u; i < kHftBookTicks; ++i) {
            const uint64_t p = rng.range(0u, 99u);
            BookOp op;
            if (active.empty()) {
                op = BookOp::Add;
            } else if (p < 40u && !freeIds.empty()) {
                op = BookOp::Add;
            } else if (p < 55u) {
                op = BookOp::Modify;
            } else if (p < 85u) {
                op = BookOp::Cancel;
            } else {
                op = BookOp::Match;
            }
            if (op == BookOp::Add) {
                const uint32_t id = freeIds.back();
                freeIds.pop_back();
                const uint32_t side =
                    static_cast<uint32_t>(rng.range(0u, 1u));
                const uint32_t priceIndex =
                    static_cast<uint32_t>(rng.range(0u, 255u));
                const uint32_t level = side * 256u + priceIndex;
                const uint32_t qty =
                    static_cast<uint32_t>(rng.range(1u, 100u));
                orderLevel[id] = level;
                orderQty[id] = qty;
                active.push_back(id);
                ticks.push_back(BookTick{static_cast<uint64_t>(id), level,
                                         qty, op});
            } else if (op == BookOp::Modify) {
                const size_t pick = static_cast<size_t>(
                    rng.range(0u, static_cast<uint64_t>(active.size() - 1u)));
                const uint32_t id = active[pick];
                const uint32_t newQty =
                    static_cast<uint32_t>(rng.range(1u, 100u));
                orderQty[id] = newQty;
                ticks.push_back(BookTick{static_cast<uint64_t>(id),
                                         orderLevel[id], newQty, op});
            } else if (op == BookOp::Cancel) {
                const size_t pick = static_cast<size_t>(
                    rng.range(0u, static_cast<uint64_t>(active.size() - 1u)));
                const uint32_t id = active[pick];
                const uint32_t last = active.back();
                active[pick] = last;
                active.pop_back();
                freeIds.push_back(id);
                ticks.push_back(BookTick{static_cast<uint64_t>(id),
                                         orderLevel[id], 0u, op});
            } else {
                const size_t pick = static_cast<size_t>(
                    rng.range(0u, static_cast<uint64_t>(active.size() - 1u)));
                const uint32_t id = active[pick];
                const uint32_t want =
                    static_cast<uint32_t>(rng.range(1u, 50u));
                const uint32_t fill = want < orderQty[id] ? want : orderQty[id];
                orderQty[id] -= fill;
                if (orderQty[id] == 0u) {
                    const uint32_t last = active.back();
                    active[pick] = last;
                    active.pop_back();
                    freeIds.push_back(id);
                }
                ticks.push_back(BookTick{static_cast<uint64_t>(id),
                                         orderLevel[id], fill, op});
            }
        }
        return ticks;
    }();
    return kTicks;
}

struct FtlBookOrder {
    uint32_t level;
    uint32_t qty;
};

struct FtlBookLevel {
    uint64_t qty;
    uint32_t count;
    uint32_t pad;
};

struct StlBookOrder {
    uint32_t level;
    uint32_t qty;
};

struct StlBookLevel {
    uint64_t qty = 0u;
    uint32_t count = 0u;
};

constexpr size_t kBookLevelSlots = 512u;

void RunOrderbookFtl(RunResult& out) {
    const std::vector<BookTick>& ticks = GetBookTicks();
    const size_t tickCount = ticks.size();
    const BookTick* const data = ticks.data();
    uint64_t* const samples = gTailSamples;

    ftl::hashMap<uint64_t, FtlBookOrder> orders;
    (void)orders.reserve(65536u);
    ftl::vector<FtlBookLevel> levels;
    (void)levels.resize(kBookLevelSlots, FtlBookLevel{0u, 0u, 0u});

    uint64_t checksum = kChecksumSeed;
    uint64_t maxDelta = 0u;
    for (size_t i = 0u; i < tickCount; ++i) {
        const BookTick& tick = data[i];
        const uint64_t t0 = ReadTsc();
        CompilerBarrier();
        uint64_t result = 0u;
        switch (tick.op) {
            case BookOp::Add: {
                FtlBookLevel& level =
                    levels[static_cast<size_t>(tick.level)];
                level.qty += static_cast<uint64_t>(tick.qty);
                ++level.count;
                (void)orders.insert(tick.id,
                                    FtlBookOrder{tick.level, tick.qty});
                result = 0x0101010101010101ULL ^ level.qty ^
                         (tick.id << 16u) ^
                         (static_cast<uint64_t>(tick.level) << 40u) ^
                         (static_cast<uint64_t>(tick.qty) << 48u);
                break;
            }
            case BookOp::Modify: {
                FtlBookOrder* order = orders.find(tick.id);
                if (order != nullptr) {
                    FtlBookLevel& level =
                        levels[static_cast<size_t>(order->level)];
                    level.qty = level.qty -
                                static_cast<uint64_t>(order->qty) +
                                static_cast<uint64_t>(tick.qty);
                    order->qty = tick.qty;
                    result = 0x0202020202020202ULL ^ (level.qty << 1u) ^
                             (tick.id << 24u) ^
                             (static_cast<uint64_t>(order->level) << 48u) ^
                             static_cast<uint64_t>(tick.qty);
                } else {
                    result = kMissSalt ^ tick.id ^
                             (static_cast<uint64_t>(tick.level) << 32u) ^
                             static_cast<uint64_t>(tick.qty);
                }
                break;
            }
            case BookOp::Cancel: {
                FtlBookOrder* order = orders.find(tick.id);
                if (order != nullptr) {
                    const uint32_t orderQty = order->qty;
                    const uint32_t levelIndex = order->level;
                    (void)orders.erase(tick.id);
                    FtlBookLevel& level =
                        levels[static_cast<size_t>(levelIndex)];
                    level.qty -= static_cast<uint64_t>(orderQty);
                    --level.count;
                    result = 0x0303030303030303ULL ^ (level.qty << 2u) ^
                             (static_cast<uint64_t>(orderQty) << 32u) ^
                             (static_cast<uint64_t>(levelIndex) << 48u) ^
                             tick.id;
                } else {
                    result = kMissSalt ^ tick.id ^
                             (static_cast<uint64_t>(tick.level) << 32u);
                }
                break;
            }
            case BookOp::Match: {
                FtlBookOrder* order = orders.find(tick.id);
                if (order != nullptr) {
                    const uint32_t orderQty = order->qty;
                    const uint32_t fill =
                        tick.qty < orderQty ? tick.qty : orderQty;
                    const uint32_t remaining = orderQty - fill;
                    const uint32_t levelIndex = order->level;
                    FtlBookLevel& level =
                        levels[static_cast<size_t>(levelIndex)];
                    level.qty -= static_cast<uint64_t>(fill);
                    if (remaining == 0u) {
                        (void)orders.erase(tick.id);
                        --level.count;
                    } else {
                        order->qty = remaining;
                    }
                    result = 0x0404040404040404ULL ^ (level.qty << 3u) ^
                             (static_cast<uint64_t>(remaining) << 32u) ^
                             (static_cast<uint64_t>(fill) << 16u) ^
                             (static_cast<uint64_t>(levelIndex) << 48u) ^
                             tick.id;
                } else {
                    result = kMissSalt ^ tick.id ^
                             (static_cast<uint64_t>(tick.level) << 32u);
                }
                break;
            }
        }
        CompilerBarrier();
        const uint64_t t1 = ReadTsc();
        const uint64_t delta = t1 - t0;
        samples[i] = delta;
        if (delta > maxDelta) {
            maxDelta = delta;
        }
        checksum = MixHash(checksum, result);
    }

    uint64_t levelQtySum = 0u;
    uint64_t levelCountSum = 0u;
    for (size_t i = 0u; i < kBookLevelSlots; ++i) {
        levelQtySum += levels[i].qty;
        levelCountSum += static_cast<uint64_t>(levels[i].count);
    }
    checksum = MixHash(checksum, static_cast<uint64_t>(orders.size()));
    checksum = MixHash(checksum, levelQtySum);
    checksum = MixHash(checksum, levelCountSum);

    out.ops = static_cast<uint64_t>(tickCount);
    out.checksum = checksum;
    FillTailMetrics(samples, tickCount, maxDelta, TscNsPerTick(), out);
}

void RunOrderbookStl(RunResult& out) {
    const std::vector<BookTick>& ticks = GetBookTicks();
    const size_t tickCount = ticks.size();
    const BookTick* const data = ticks.data();
    uint64_t* const samples = gTailSamples;

    std::unordered_map<uint64_t, StlBookOrder> orders;
    orders.reserve(65536u);
    std::vector<StlBookLevel> levels(kBookLevelSlots);

    uint64_t checksum = kChecksumSeed;
    uint64_t maxDelta = 0u;
    for (size_t i = 0u; i < tickCount; ++i) {
        const BookTick& tick = data[i];
        const uint64_t t0 = ReadTsc();
        CompilerBarrier();
        uint64_t result = 0u;
        switch (tick.op) {
            case BookOp::Add: {
                StlBookLevel& level = levels[tick.level];
                level.qty += static_cast<uint64_t>(tick.qty);
                ++level.count;
                orders.insert_or_assign(tick.id,
                                        StlBookOrder{tick.level, tick.qty});
                result = 0x0101010101010101ULL ^ level.qty ^
                         (tick.id << 16u) ^
                         (static_cast<uint64_t>(tick.level) << 40u) ^
                         (static_cast<uint64_t>(tick.qty) << 48u);
                break;
            }
            case BookOp::Modify: {
                auto it = orders.find(tick.id);
                if (it != orders.end()) {
                    StlBookLevel& level = levels[it->second.level];
                    level.qty = level.qty -
                                static_cast<uint64_t>(it->second.qty) +
                                static_cast<uint64_t>(tick.qty);
                    it->second.qty = tick.qty;
                    result = 0x0202020202020202ULL ^ (level.qty << 1u) ^
                             (tick.id << 24u) ^
                             (static_cast<uint64_t>(it->second.level) << 48u) ^
                             static_cast<uint64_t>(tick.qty);
                } else {
                    result = kMissSalt ^ tick.id ^
                             (static_cast<uint64_t>(tick.level) << 32u) ^
                             static_cast<uint64_t>(tick.qty);
                }
                break;
            }
            case BookOp::Cancel: {
                auto it = orders.find(tick.id);
                if (it != orders.end()) {
                    const uint32_t orderQty = it->second.qty;
                    const uint32_t levelIndex = it->second.level;
                    orders.erase(it);
                    StlBookLevel& level = levels[levelIndex];
                    level.qty -= static_cast<uint64_t>(orderQty);
                    --level.count;
                    result = 0x0303030303030303ULL ^ (level.qty << 2u) ^
                             (static_cast<uint64_t>(orderQty) << 32u) ^
                             (static_cast<uint64_t>(levelIndex) << 48u) ^
                             tick.id;
                } else {
                    result = kMissSalt ^ tick.id ^
                             (static_cast<uint64_t>(tick.level) << 32u);
                }
                break;
            }
            case BookOp::Match: {
                auto it = orders.find(tick.id);
                if (it != orders.end()) {
                    const uint32_t orderQty = it->second.qty;
                    const uint32_t fill =
                        tick.qty < orderQty ? tick.qty : orderQty;
                    const uint32_t remaining = orderQty - fill;
                    const uint32_t levelIndex = it->second.level;
                    StlBookLevel& level = levels[levelIndex];
                    level.qty -= static_cast<uint64_t>(fill);
                    if (remaining == 0u) {
                        orders.erase(it);
                        --level.count;
                    } else {
                        it->second.qty = remaining;
                    }
                    result = 0x0404040404040404ULL ^ (level.qty << 3u) ^
                             (static_cast<uint64_t>(remaining) << 32u) ^
                             (static_cast<uint64_t>(fill) << 16u) ^
                             (static_cast<uint64_t>(levelIndex) << 48u) ^
                             tick.id;
                } else {
                    result = kMissSalt ^ tick.id ^
                             (static_cast<uint64_t>(tick.level) << 32u);
                }
                break;
            }
        }
        CompilerBarrier();
        const uint64_t t1 = ReadTsc();
        const uint64_t delta = t1 - t0;
        samples[i] = delta;
        if (delta > maxDelta) {
            maxDelta = delta;
        }
        checksum = MixHash(checksum, result);
    }

    uint64_t levelQtySum = 0u;
    uint64_t levelCountSum = 0u;
    for (const StlBookLevel& entry : levels) {
        levelQtySum += entry.qty;
        levelCountSum += static_cast<uint64_t>(entry.count);
    }
    checksum = MixHash(checksum, static_cast<uint64_t>(orders.size()));
    checksum = MixHash(checksum, levelQtySum);
    checksum = MixHash(checksum, levelCountSum);

    out.ops = static_cast<uint64_t>(tickCount);
    out.checksum = checksum;
    FillTailMetrics(samples, tickCount, maxDelta, TscNsPerTick(), out);
}

// ---------------------------------------------------------------------------
// Case 2: ITCH-style wire codec.
// ---------------------------------------------------------------------------

struct CodecMessage {
    uint64_t seq;
    uint64_t orderId;
    uint32_t price;
    uint32_t qty;
    uint16_t symbol;
    uint16_t type;
    uint8_t flags;
    uint8_t side;
    uint16_t extra;
};

constexpr size_t kCodecPayloadSize = 32u;
constexpr size_t kCodecFrameSize = 16u + kCodecPayloadSize;
constexpr uint32_t kCodecMagic = 0x53465241u;

const std::vector<CodecMessage>& GetCodecMessages() {
    static const std::vector<CodecMessage> kMessages = []() {
        std::vector<CodecMessage> messages;
        messages.resize(static_cast<size_t>(kHftCodecMessages));
        Rng64 rng(0x4954434853545245ULL);
        for (size_t i = 0u; i < messages.size(); ++i) {
            CodecMessage& msg = messages[i];
            msg.seq = static_cast<uint64_t>(i) + 1u;
            msg.orderId = rng.next();
            msg.price = static_cast<uint32_t>(rng.range(1u, 1000000u));
            msg.qty = static_cast<uint32_t>(rng.range(1u, 50000u));
            msg.symbol = static_cast<uint16_t>(rng.range(0u, 4095u));
            msg.type = static_cast<uint16_t>(rng.range(1u, 32u));
            msg.flags = static_cast<uint8_t>(rng.range(0u, 15u));
            msg.side = static_cast<uint8_t>(rng.range(0u, 1u));
            msg.extra = static_cast<uint16_t>(rng.range(0u, 65535u));
        }
        return messages;
    }();
    return kMessages;
}

inline void StoreBe16(uint8_t* p, uint16_t value) noexcept {
    p[0] = static_cast<uint8_t>(value >> 8u);
    p[1] = static_cast<uint8_t>(value & 0xFFu);
}

inline void StoreBe32(uint8_t* p, uint32_t value) noexcept {
    p[0] = static_cast<uint8_t>(value >> 24u);
    p[1] = static_cast<uint8_t>((value >> 16u) & 0xFFu);
    p[2] = static_cast<uint8_t>((value >> 8u) & 0xFFu);
    p[3] = static_cast<uint8_t>(value & 0xFFu);
}

inline void StoreBe64(uint8_t* p, uint64_t value) noexcept {
    p[0] = static_cast<uint8_t>(value >> 56u);
    p[1] = static_cast<uint8_t>((value >> 48u) & 0xFFu);
    p[2] = static_cast<uint8_t>((value >> 40u) & 0xFFu);
    p[3] = static_cast<uint8_t>((value >> 32u) & 0xFFu);
    p[4] = static_cast<uint8_t>((value >> 24u) & 0xFFu);
    p[5] = static_cast<uint8_t>((value >> 16u) & 0xFFu);
    p[6] = static_cast<uint8_t>((value >> 8u) & 0xFFu);
    p[7] = static_cast<uint8_t>(value & 0xFFu);
}

inline uint16_t LoadBe16(const uint8_t* p) noexcept {
    return static_cast<uint16_t>(
        (static_cast<uint16_t>(p[0]) << 8u) |
        static_cast<uint16_t>(p[1]));
}

inline uint32_t LoadBe32(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24u) |
           (static_cast<uint32_t>(p[1]) << 16u) |
           (static_cast<uint32_t>(p[2]) << 8u) |
           static_cast<uint32_t>(p[3]);
}

inline uint64_t LoadBe64(const uint8_t* p) noexcept {
    return (static_cast<uint64_t>(p[0]) << 56u) |
           (static_cast<uint64_t>(p[1]) << 48u) |
           (static_cast<uint64_t>(p[2]) << 40u) |
           (static_cast<uint64_t>(p[3]) << 32u) |
           (static_cast<uint64_t>(p[4]) << 24u) |
           (static_cast<uint64_t>(p[5]) << 16u) |
           (static_cast<uint64_t>(p[6]) << 8u) |
           static_cast<uint64_t>(p[7]);
}

struct Crc32SlicingTable {
    uint32_t entries[8][256];
    constexpr Crc32SlicingTable() : entries{} {
        for (uint32_t i = 0u; i < 256u; ++i) {
            uint32_t c = i;
            for (int bit = 0; bit < 8; ++bit) {
                c = ((c & 1u) != 0u) ? (0xEDB88320u ^ (c >> 1u)) : (c >> 1u);
            }
            entries[0][i] = c;
        }
        for (uint32_t slice = 1u; slice < 8u; ++slice) {
            for (uint32_t i = 0u; i < 256u; ++i) {
                const uint32_t previous = entries[slice - 1u][i];
                entries[slice][i] =
                    (previous >> 8u) ^ entries[0][previous & 0xFFu];
            }
        }
    }
};

inline constexpr Crc32SlicingTable kStlCrcTable{};

inline uint32_t StlCrc32(const uint8_t* data, size_t length,
                         uint32_t seed = 0u) noexcept {
    uint32_t crc = ~seed;
    size_t pos = 0u;
    while (pos + 8u <= length) {
        uint32_t lo = 0u;
        uint32_t hi = 0u;
        for (int b = 0; b < 4; ++b) {
            lo |= static_cast<uint32_t>(data[pos + static_cast<size_t>(b)]) << (static_cast<unsigned>(b) * 8u);
            hi |= static_cast<uint32_t>(data[pos + 4u + static_cast<size_t>(b)]) << (static_cast<unsigned>(b) * 8u);
        }
        lo ^= crc;
        crc = kStlCrcTable.entries[7][lo & 0xFFu] ^
              kStlCrcTable.entries[6][(lo >> 8u) & 0xFFu] ^
              kStlCrcTable.entries[5][(lo >> 16u) & 0xFFu] ^
              kStlCrcTable.entries[4][(lo >> 24u) & 0xFFu] ^
              kStlCrcTable.entries[3][hi & 0xFFu] ^
              kStlCrcTable.entries[2][(hi >> 8u) & 0xFFu] ^
              kStlCrcTable.entries[1][(hi >> 16u) & 0xFFu] ^
              kStlCrcTable.entries[0][(hi >> 24u) & 0xFFu];
        pos += 8u;
    }
    while (pos < length) {
        crc = (crc >> 8u) ^
              kStlCrcTable.entries[0][(crc ^ static_cast<uint32_t>(data[pos])) & 0xFFu];
        ++pos;
    }
    return ~crc;
}

bool EncodeFtlFrame(const CodecMessage& msg, uint8_t* frame) noexcept {
    StoreBe32(frame, kCodecMagic);
    frame[4] = 1u;
    frame[5] = msg.flags;
    StoreBe16(frame + 6u, msg.type);
    StoreBe32(frame + 8u, static_cast<uint32_t>(kCodecPayloadSize));
    uint8_t* const payload = frame + 16u;
    StoreBe64(payload, msg.seq);
    StoreBe64(payload + 8u, msg.orderId);
    StoreBe32(payload + 16u, msg.price);
    StoreBe32(payload + 20u, msg.qty);
    StoreBe16(payload + 24u, msg.symbol);
    StoreBe16(payload + 26u, msg.type);
    payload[28] = msg.flags;
    payload[29] = msg.side;
    StoreBe16(payload + 30u, msg.extra);
    const ftl::net::u32 headerCrc =
        ftl::net::Crc32(ftl::net::ByteSpan(frame, 12u));
    const ftl::net::u32 frameCrc = ftl::net::Crc32(
        ftl::net::ByteSpan(payload, kCodecPayloadSize), headerCrc);
    StoreBe32(frame + 12u, frameCrc);
    return true;
}

void EncodeStlFrame(const CodecMessage& msg, uint8_t* frame) noexcept {
    StoreBe32(frame, kCodecMagic);
    frame[4] = 1u;
    frame[5] = msg.flags;
    StoreBe16(frame + 6u, msg.type);
    StoreBe32(frame + 8u, static_cast<uint32_t>(kCodecPayloadSize));
    uint8_t* const payload = frame + 16u;
    StoreBe64(payload, msg.seq);
    StoreBe64(payload + 8u, msg.orderId);
    StoreBe32(payload + 16u, msg.price);
    StoreBe32(payload + 20u, msg.qty);
    StoreBe16(payload + 24u, msg.symbol);
    StoreBe16(payload + 26u, msg.type);
    payload[28] = msg.flags;
    payload[29] = msg.side;
    StoreBe16(payload + 30u, msg.extra);
    const uint32_t headerCrc = StlCrc32(frame, 12u, 0u);
    const uint32_t frameCrc =
        StlCrc32(payload, kCodecPayloadSize, headerCrc);
    StoreBe32(frame + 12u, frameCrc);
}

inline void FoldDecodedFrame(uint64_t& checksum, uint8_t version,
                             uint8_t headerFlags, uint16_t headerType,
                             uint32_t frameCrc, uint64_t seq,
                             uint64_t orderId, uint32_t price, uint32_t qty,
                             uint16_t symbol, uint16_t payloadType,
                             uint8_t payloadFlags, uint8_t side,
                             uint16_t extra) noexcept {
    checksum = MixHash(checksum, seq);
    checksum = MixHash(checksum, orderId);
    checksum = MixHash(checksum,
                       (static_cast<uint64_t>(price) << 32u) |
                           static_cast<uint64_t>(qty));
    checksum = MixHash(
        checksum,
        (static_cast<uint64_t>(symbol) << 48u) |
            (static_cast<uint64_t>(payloadType) << 32u) |
            (static_cast<uint64_t>(payloadFlags) << 24u) |
            (static_cast<uint64_t>(side) << 16u) |
            static_cast<uint64_t>(extra));
    checksum = MixHash(checksum, static_cast<uint64_t>(frameCrc));
    checksum = MixHash(checksum,
                       (static_cast<uint64_t>(version) << 24u) |
                           (static_cast<uint64_t>(headerFlags) << 16u) |
                           static_cast<uint64_t>(headerType));
}

void DecodeFtlStream(const uint8_t* stream, size_t length,
                     uint64_t& checksum) noexcept {
    size_t pos = 0u;
    while (pos < length) {
        if (length - pos < kCodecFrameSize) {
            checksum = MixHash(checksum, kCodecErrorSalt);
            return;
        }
        const uint8_t* const frame = stream + pos;
        const uint32_t magic = LoadBe32(frame);
        const uint8_t version = frame[4];
        const uint8_t headerFlags = frame[5];
        const uint16_t headerType = LoadBe16(frame + 6u);
        const uint32_t payloadLength = LoadBe32(frame + 8u);
        const uint32_t frameCrc = LoadBe32(frame + 12u);
        const uint8_t* const payload = frame + 16u;
        bool ok = magic == kCodecMagic && version == 1u &&
                  payloadLength == kCodecPayloadSize;
        if (ok) {
            const ftl::net::u32 headerCrc =
                ftl::net::Crc32(ftl::net::ByteSpan(frame, 12u));
            const ftl::net::u32 calc = ftl::net::Crc32(
                ftl::net::ByteSpan(payload, kCodecPayloadSize), headerCrc);
            ok = calc == frameCrc;
        }
        if (!ok) {
            checksum = MixHash(checksum, kCodecErrorSalt);
            return;
        }
        const uint64_t seq = LoadBe64(payload);
        const uint64_t orderId = LoadBe64(payload + 8u);
        const uint32_t price = LoadBe32(payload + 16u);
        const uint32_t qty = LoadBe32(payload + 20u);
        const uint16_t symbol = LoadBe16(payload + 24u);
        const uint16_t payloadType = LoadBe16(payload + 26u);
        const uint8_t payloadFlags = payload[28];
        const uint8_t side = payload[29];
        const uint16_t extra = LoadBe16(payload + 30u);
        FoldDecodedFrame(checksum, version, headerFlags, headerType,
                         frameCrc, seq, orderId, price, qty, symbol,
                         payloadType, payloadFlags, side, extra);
        pos += kCodecFrameSize;
    }
}

void DecodeStlStream(const uint8_t* stream, size_t length,
                     uint64_t& checksum) noexcept {
    size_t pos = 0u;
    while (pos < length) {
        if (length - pos < kCodecFrameSize) {
            checksum = MixHash(checksum, kCodecErrorSalt);
            return;
        }
        const uint8_t* const frame = stream + pos;
        const uint32_t magic = LoadBe32(frame);
        const uint8_t version = frame[4];
        const uint8_t headerFlags = frame[5];
        const uint16_t headerType = LoadBe16(frame + 6u);
        const uint32_t payloadLength = LoadBe32(frame + 8u);
        const uint32_t frameCrc = LoadBe32(frame + 12u);
        const uint8_t* const payload = frame + 16u;
        bool ok = magic == kCodecMagic && version == 1u &&
                  payloadLength == kCodecPayloadSize;
        if (ok) {
            const uint32_t headerCrc = StlCrc32(frame, 12u, 0u);
            const uint32_t calc =
                StlCrc32(payload, kCodecPayloadSize, headerCrc);
            ok = calc == frameCrc;
        }
        if (!ok) {
            checksum = MixHash(checksum, kCodecErrorSalt);
            return;
        }
        const uint64_t seq = LoadBe64(payload);
        const uint64_t orderId = LoadBe64(payload + 8u);
        const uint32_t price = LoadBe32(payload + 16u);
        const uint32_t qty = LoadBe32(payload + 20u);
        const uint16_t symbol = LoadBe16(payload + 24u);
        const uint16_t payloadType = LoadBe16(payload + 26u);
        const uint8_t payloadFlags = payload[28];
        const uint8_t side = payload[29];
        const uint16_t extra = LoadBe16(payload + 30u);
        FoldDecodedFrame(checksum, version, headerFlags, headerType,
                         frameCrc, seq, orderId, price, qty, symbol,
                         payloadType, payloadFlags, side, extra);
        pos += kCodecFrameSize;
    }
}

void RunCodecFtl(RunResult& out) {
    const std::vector<CodecMessage>& messages = GetCodecMessages();
    uint8_t stream[4096];
    size_t writePos = 0u;
    size_t framesInChunk = 0u;
    uint64_t checksum = kChecksumSeed;
    for (size_t i = 0u; i < messages.size(); ++i) {
        const CodecMessage& msg = messages[i];
        if (EncodeFtlFrame(msg, stream + writePos)) {
            writePos += kCodecFrameSize;
            ++framesInChunk;
        } else {
            checksum = MixHash(checksum, kCodecErrorSalt);
        }
        if (framesInChunk == 64u) {
            DecodeFtlStream(stream, writePos, checksum);
            writePos = 0u;
            framesInChunk = 0u;
        }
    }
    if (writePos != 0u) {
        DecodeFtlStream(stream, writePos, checksum);
    }
    out.ops = static_cast<uint64_t>(messages.size());
    out.checksum = checksum;
    ClearTail(out);
}

void RunCodecStl(RunResult& out) {
    const std::vector<CodecMessage>& messages = GetCodecMessages();
    std::array<uint8_t, 4096> stream{};
    size_t writePos = 0u;
    size_t framesInChunk = 0u;
    uint64_t checksum = kChecksumSeed;
    for (size_t i = 0u; i < messages.size(); ++i) {
        EncodeStlFrame(messages[i], stream.data() + writePos);
        writePos += kCodecFrameSize;
        ++framesInChunk;
        if (framesInChunk == 64u) {
            DecodeStlStream(stream.data(), writePos, checksum);
            writePos = 0u;
            framesInChunk = 0u;
        }
    }
    if (writePos != 0u) {
        DecodeStlStream(stream.data(), writePos, checksum);
    }
    out.ops = static_cast<uint64_t>(messages.size());
    out.checksum = checksum;
    ClearTail(out);
}

// ---------------------------------------------------------------------------
// Case 3: SPSC and MPSC lock-free rings.
// ---------------------------------------------------------------------------

struct RingInputs {
    std::vector<uint64_t> spsc;
    std::vector<uint64_t> mpsc;
};

const RingInputs& GetRingInputs() {
    static const RingInputs kInputs = []() {
        RingInputs inputs;
        inputs.spsc.resize(static_cast<size_t>(kHftRingSpscCount));
        Rng64 rngSpsc(0x5350534352494E47ULL);
        for (size_t i = 0u; i < inputs.spsc.size(); ++i) {
            inputs.spsc[i] = rngSpsc.next();
        }
        inputs.mpsc.resize(static_cast<size_t>(kHftRingMpscCount));
        Rng64 rngMpsc(0x4D50534352494E47ULL);
        for (size_t i = 0u; i < inputs.mpsc.size(); ++i) {
            inputs.mpsc[i] = rngMpsc.next();
        }
        return inputs;
    }();
    return kInputs;
}

constexpr size_t kRingCapacity = 1u << 16u;
constexpr uint64_t kRingMask = static_cast<uint64_t>(kRingCapacity - 1u);
constexpr uint64_t kRingChecksumMix = 0x9E3779B97F4A7C15ULL;

class FtlSpscRing {
public:
    bool TryPush(uint64_t value) noexcept {
        const uint64_t tail = tail_.Load(ftl::MemoryOrder::Relaxed);
        const uint64_t next = (tail + 1u) & kRingMask;
        if (next == head_.Load(ftl::MemoryOrder::Acquire)) {
            return false;
        }
        slots_[static_cast<size_t>(tail & kRingMask)] = value;
        tail_.Store(next, ftl::MemoryOrder::Release);
        return true;
    }

    bool TryPop(uint64_t& out) noexcept {
        const uint64_t head = head_.Load(ftl::MemoryOrder::Relaxed);
        if (head == tail_.Load(ftl::MemoryOrder::Acquire)) {
            return false;
        }
        out = slots_[static_cast<size_t>(head & kRingMask)];
        head_.Store((head + 1u) & kRingMask, ftl::MemoryOrder::Release);
        return true;
    }

    size_t TryPushBatch(const uint64_t* values, size_t count,
                        size_t maxBatch) noexcept {
        const uint64_t tail = tail_.Load(ftl::MemoryOrder::Relaxed);
        if (cachedHead_ == tail) {
            cachedHead_ = head_.Load(ftl::MemoryOrder::Acquire);
        }
        const uint64_t used = (tail - cachedHead_) & kRingMask;
        const uint64_t freeSlots =
            static_cast<uint64_t>(kRingCapacity - 1u) - used;
        if (freeSlots == 0u) {
            cachedHead_ = head_.Load(ftl::MemoryOrder::Acquire);
            return 0u;
        }
        size_t pushCount = count < maxBatch ? count : maxBatch;
        if (static_cast<uint64_t>(pushCount) > freeSlots) {
            pushCount = static_cast<size_t>(freeSlots);
        }
        const size_t tailIdx = static_cast<size_t>(tail & kRingMask);
        const size_t firstChunk = pushCount < (kRingCapacity - tailIdx)
            ? pushCount
            : (kRingCapacity - tailIdx);
        __builtin_memcpy(slots_ + tailIdx, values, firstChunk * sizeof(uint64_t));
        if (pushCount > firstChunk) {
            __builtin_memcpy(slots_, values + firstChunk, (pushCount - firstChunk) * sizeof(uint64_t));
        }
        const uint64_t position = (tail + pushCount) & kRingMask;
        tail_.Store(position, ftl::MemoryOrder::Release);
        return pushCount;
    }

    size_t TryPopBatch(uint64_t* out, size_t maxBatch) noexcept {
        const uint64_t head = head_.Load(ftl::MemoryOrder::Relaxed);
        if (cachedTail_ == head) {
            cachedTail_ = tail_.Load(ftl::MemoryOrder::Acquire);
        }
        uint64_t available = (cachedTail_ - head) & kRingMask;
        if (available == 0u) {
            cachedTail_ = tail_.Load(ftl::MemoryOrder::Acquire);
            available = (cachedTail_ - head) & kRingMask;
            if (available == 0u) {
                return 0u;
            }
        }
        if (available > maxBatch) {
            available = maxBatch;
        }
        const size_t popCount = static_cast<size_t>(available);
        const size_t headIdx = static_cast<size_t>(head & kRingMask);
        const size_t firstChunk = popCount < (kRingCapacity - headIdx)
            ? popCount
            : (kRingCapacity - headIdx);
        __builtin_memcpy(out, slots_ + headIdx, firstChunk * sizeof(uint64_t));
        if (popCount > firstChunk) {
            __builtin_memcpy(out + firstChunk, slots_, (popCount - firstChunk) * sizeof(uint64_t));
        }
        const uint64_t position = (head + popCount) & kRingMask;
        head_.Store(position, ftl::MemoryOrder::Release);
        return popCount;
    }

private:
    alignas(128) ftl::Atomic<uint64_t> head_{0u};
    uint64_t cachedTail_{0u};
    alignas(128) ftl::Atomic<uint64_t> tail_{0u};
    uint64_t cachedHead_{0u};
    alignas(128) uint64_t slots_[kRingCapacity]{};
};

class FtlMpscRing {
public:
    FtlMpscRing() noexcept {
        for (size_t i = 0u; i < kRingCapacity; ++i) {
            cells_[i].seq.Store(static_cast<uint64_t>(i),
                                ftl::MemoryOrder::Relaxed);
        }
    }

    bool TryPush(uint64_t value) noexcept {
        uint64_t pos = enqueuePos_.Load(ftl::MemoryOrder::Relaxed);
        for (;;) {
            Cell& cell = cells_[static_cast<size_t>(pos & kRingMask)];
            const uint64_t seq =
                cell.seq.Load(ftl::MemoryOrder::Acquire);
            const int64_t diff =
                static_cast<int64_t>(seq) - static_cast<int64_t>(pos);
            if (diff == 0) {
                uint64_t expected = pos;
                if (enqueuePos_.CompareExchangeWeak(
                        expected, pos + 1u, ftl::MemoryOrder::Relaxed,
                        ftl::MemoryOrder::Relaxed)) {
                    cell.data = value;
                    cell.seq.Store(pos + 1u, ftl::MemoryOrder::Release);
                    return true;
                }
                pos = expected;
            } else if (diff < 0) {
                return false;
            } else {
                pos = enqueuePos_.Load(ftl::MemoryOrder::Relaxed);
            }
        }
    }

    bool TryPop(uint64_t& out) noexcept {
        const uint64_t pos = dequeuePos_.Load(ftl::MemoryOrder::Relaxed);
        Cell& cell = cells_[static_cast<size_t>(pos & kRingMask)];
        const uint64_t seq = cell.seq.Load(ftl::MemoryOrder::Acquire);
        if (seq != pos + 1u) {
            return false;
        }
        out = cell.data;
        cell.seq.Store(pos + static_cast<uint64_t>(kRingCapacity),
                       ftl::MemoryOrder::Release);
        dequeuePos_.Store(pos + 1u, ftl::MemoryOrder::Relaxed);
        return true;
    }

private:
    struct alignas(64) Cell {
        ftl::Atomic<uint64_t> seq{0u};
        uint64_t data = 0u;
    };

    alignas(128) ftl::Atomic<uint64_t> enqueuePos_{0u};
    alignas(128) ftl::Atomic<uint64_t> dequeuePos_{0u};
    alignas(64) Cell cells_[kRingCapacity];
};

class StlSpscRing {
public:
    StlSpscRing() : slots_(kRingCapacity, 0u) {}

    bool TryPush(uint64_t value) noexcept {
        const uint64_t tail = tail_.load(std::memory_order_relaxed);
        const uint64_t next = (tail + 1u) & kRingMask;
        if (next == head_.load(std::memory_order_acquire)) {
            return false;
        }
        slots_[static_cast<size_t>(tail & kRingMask)] = value;
        tail_.store(next, std::memory_order_release);
        return true;
    }

    bool TryPop(uint64_t& out) noexcept {
        const uint64_t head = head_.load(std::memory_order_relaxed);
        if (head == tail_.load(std::memory_order_acquire)) {
            return false;
        }
        out = slots_[static_cast<size_t>(head & kRingMask)];
        head_.store((head + 1u) & kRingMask, std::memory_order_release);
        return true;
    }

    size_t TryPushBatch(const uint64_t* values, size_t count,
                        size_t maxBatch) noexcept {
        const uint64_t tail = tail_.load(std::memory_order_relaxed);
        const uint64_t head = head_.load(std::memory_order_acquire);
        const uint64_t used = (tail - head) & kRingMask;
        const uint64_t freeSlots =
            static_cast<uint64_t>(kRingCapacity - 1u) - used;
        if (freeSlots == 0u) {
            return 0u;
        }
        size_t pushCount = count < maxBatch ? count : maxBatch;
        if (static_cast<uint64_t>(pushCount) > freeSlots) {
            pushCount = static_cast<size_t>(freeSlots);
        }
        uint64_t position = tail;
        for (size_t i = 0u; i < pushCount; ++i) {
            slots_[static_cast<size_t>(position & kRingMask)] = values[i];
            position = (position + 1u) & kRingMask;
        }
        tail_.store(position, std::memory_order_release);
        return pushCount;
    }

    size_t TryPopBatch(uint64_t* out, size_t maxBatch) noexcept {
        const uint64_t head = head_.load(std::memory_order_relaxed);
        const uint64_t tail = tail_.load(std::memory_order_acquire);
        uint64_t available = (tail - head) & kRingMask;
        if (available == 0u) {
            return 0u;
        }
        if (available > maxBatch) {
            available = maxBatch;
        }
        uint64_t position = head;
        for (uint64_t i = 0u; i < available; ++i) {
            out[i] = slots_[static_cast<size_t>(position & kRingMask)];
            position = (position + 1u) & kRingMask;
        }
        head_.store(position, std::memory_order_release);
        return static_cast<size_t>(available);
    }

private:
    alignas(64) std::atomic<uint64_t> head_{0u};
    alignas(64) std::atomic<uint64_t> tail_{0u};
    alignas(64) std::vector<uint64_t> slots_;
};

class StlMpscRing {
public:
    StlMpscRing() : cells_(kRingCapacity) {
        for (size_t i = 0u; i < kRingCapacity; ++i) {
            cells_[i].seq.store(static_cast<uint64_t>(i),
                                std::memory_order_relaxed);
        }
    }

    bool TryPush(uint64_t value) noexcept {
        uint64_t pos = enqueuePos_.load(std::memory_order_relaxed);
        for (;;) {
            Cell& cell = cells_[static_cast<size_t>(pos & kRingMask)];
            const uint64_t seq = cell.seq.load(std::memory_order_acquire);
            const int64_t diff =
                static_cast<int64_t>(seq) - static_cast<int64_t>(pos);
            if (diff == 0) {
                if (enqueuePos_.compare_exchange_weak(
                        pos, pos + 1u, std::memory_order_relaxed,
                        std::memory_order_relaxed)) {
                    cell.data = value;
                    cell.seq.store(pos + 1u, std::memory_order_release);
                    return true;
                }
            } else if (diff < 0) {
                return false;
            } else {
                pos = enqueuePos_.load(std::memory_order_relaxed);
            }
        }
    }

    bool TryPop(uint64_t& out) noexcept {
        const uint64_t pos = dequeuePos_.load(std::memory_order_relaxed);
        Cell& cell = cells_[static_cast<size_t>(pos & kRingMask)];
        const uint64_t seq = cell.seq.load(std::memory_order_acquire);
        if (seq != pos + 1u) {
            return false;
        }
        out = cell.data;
        cell.seq.store(pos + static_cast<uint64_t>(kRingCapacity),
                       std::memory_order_release);
        dequeuePos_.store(pos + 1u, std::memory_order_relaxed);
        return true;
    }

private:
    struct alignas(64) Cell {
        std::atomic<uint64_t> seq{0u};
        uint64_t data = 0u;
    };

    alignas(64) std::atomic<uint64_t> enqueuePos_{0u};
    alignas(64) std::atomic<uint64_t> dequeuePos_{0u};
    alignas(64) std::vector<Cell> cells_;
};

inline void AccumulateRingValue(uint64_t value, uint64_t& sum,
                                uint64_t& xorAcc) noexcept {
    sum += value;
    xorAcc ^= value * kRingChecksumMix;
}

void RunRingFtl(RunResult& out) {
    const RingInputs& inputs = GetRingInputs();
    const uint64_t* const spscMsgs = inputs.spsc.data();
    const uint64_t* const mpscMsgs = inputs.mpsc.data();
    uint64_t checksum = kChecksumSeed;

    {
        FtlSpscRing* ring = new FtlSpscRing();
        FtlSpscRing& queue = *ring;
        uint64_t sum = 0u;
        uint64_t xorAcc = 0u;
        uint64_t consumed = 0u;
        std::thread producer([&queue, spscMsgs]() noexcept {
            uint64_t produced = 0u;
            constexpr size_t kBatch = 32u;
            while (produced < kHftRingSpscCount) {
                const uint64_t remaining = kHftRingSpscCount - produced;
                const size_t count = remaining < kBatch
                    ? static_cast<size_t>(remaining) : kBatch;
                const size_t pushed = queue.TryPushBatch(
                    spscMsgs + static_cast<size_t>(produced), count, kBatch);
                if (pushed != 0u) {
                    produced += static_cast<uint64_t>(pushed);
                } else {
                    for (int spin = 0; spin < 64; ++spin) {
                        SpinPause();
                    }
                    std::this_thread::yield();
                }
            }
        });
        constexpr size_t kBatch = 32u;
        uint64_t poppedValues[kBatch];
        while (consumed < kHftRingSpscCount) {
            const size_t popped = queue.TryPopBatch(poppedValues, kBatch);
            if (popped != 0u) {
                for (size_t j = 0u; j < popped; ++j) {
                    AccumulateRingValue(poppedValues[j], sum, xorAcc);
                }
                consumed += static_cast<uint64_t>(popped);
            } else {
                for (int spin = 0; spin < 64; ++spin) {
                    SpinPause();
                }
                std::this_thread::yield();
            }
        }
        producer.join();
        delete ring;
        checksum = MixHash(checksum, sum);
        checksum = MixHash(checksum, xorAcc);
        checksum = MixHash(checksum, consumed);
    }

    {
        FtlMpscRing* ring = new FtlMpscRing();
        FtlMpscRing& queue = *ring;
        uint64_t sum = 0u;
        uint64_t xorAcc = 0u;
        uint64_t consumed = 0u;
        std::thread producerA([&queue, mpscMsgs]() noexcept {
            for (uint64_t i = 0u; i < kHftRingMpscPerProducer; ++i) {
                for (;;) {
                    if (queue.TryPush(mpscMsgs[static_cast<size_t>(i)])) {
                        break;
                    }
                    for (int spin = 0; spin < 64; ++spin) {
                        SpinPause();
                    }
                    std::this_thread::yield();
                }
            }
        });
        std::thread producerB([&queue, mpscMsgs]() noexcept {
            for (uint64_t i = 0u; i < kHftRingMpscPerProducer; ++i) {
                const uint64_t index = kHftRingMpscPerProducer + i;
                for (;;) {
                    if (queue.TryPush(mpscMsgs[static_cast<size_t>(index)])) {
                        break;
                    }
                    for (int spin = 0; spin < 64; ++spin) {
                        SpinPause();
                    }
                    std::this_thread::yield();
                }
            }
        });
        while (consumed < kHftRingMpscCount) {
            uint64_t value = 0u;
            if (queue.TryPop(value)) {
                AccumulateRingValue(value, sum, xorAcc);
                ++consumed;
            } else {
                for (int spin = 0; spin < 64; ++spin) {
                    SpinPause();
                }
                std::this_thread::yield();
            }
        }
        producerA.join();
        producerB.join();
        delete ring;
        checksum = MixHash(checksum, sum);
        checksum = MixHash(checksum, xorAcc);
        checksum = MixHash(checksum, consumed);
    }

    out.ops = kHftRingSpscCount + kHftRingMpscCount;
    out.checksum = checksum;
    ClearTail(out);
}

void RunRingStl(RunResult& out) {
    const RingInputs& inputs = GetRingInputs();
    const uint64_t* const spscMsgs = inputs.spsc.data();
    const uint64_t* const mpscMsgs = inputs.mpsc.data();
    uint64_t checksum = kChecksumSeed;

    {
        StlSpscRing* ring = new StlSpscRing();
        StlSpscRing& queue = *ring;
        uint64_t sum = 0u;
        uint64_t xorAcc = 0u;
        uint64_t consumed = 0u;
        std::thread producer([&queue, spscMsgs]() {
            uint64_t produced = 0u;
            constexpr size_t kBatch = 32u;
            while (produced < kHftRingSpscCount) {
                const uint64_t remaining = kHftRingSpscCount - produced;
                const size_t count = remaining < kBatch
                    ? static_cast<size_t>(remaining) : kBatch;
                const size_t pushed = queue.TryPushBatch(
                    spscMsgs + static_cast<size_t>(produced), count, kBatch);
                if (pushed != 0u) {
                    produced += static_cast<uint64_t>(pushed);
                } else {
                    for (int spin = 0; spin < 64; ++spin) {
                        SpinPause();
                    }
                    std::this_thread::yield();
                }
            }
        });
        constexpr size_t kBatch = 32u;
        uint64_t poppedValues[kBatch];
        while (consumed < kHftRingSpscCount) {
            const size_t popped = queue.TryPopBatch(poppedValues, kBatch);
            if (popped != 0u) {
                for (size_t j = 0u; j < popped; ++j) {
                    AccumulateRingValue(poppedValues[j], sum, xorAcc);
                }
                consumed += static_cast<uint64_t>(popped);
            } else {
                for (int spin = 0; spin < 64; ++spin) {
                    SpinPause();
                }
                std::this_thread::yield();
            }
        }
        producer.join();
        delete ring;
        checksum = MixHash(checksum, sum);
        checksum = MixHash(checksum, xorAcc);
        checksum = MixHash(checksum, consumed);
    }

    {
        StlMpscRing* ring = new StlMpscRing();
        StlMpscRing& queue = *ring;
        uint64_t sum = 0u;
        uint64_t xorAcc = 0u;
        uint64_t consumed = 0u;
        std::thread producerA([&queue, mpscMsgs]() {
            for (uint64_t i = 0u; i < kHftRingMpscPerProducer; ++i) {
                for (;;) {
                    if (queue.TryPush(mpscMsgs[static_cast<size_t>(i)])) {
                        break;
                    }
                    for (int spin = 0; spin < 64; ++spin) {
                        SpinPause();
                    }
                    std::this_thread::yield();
                }
            }
        });
        std::thread producerB([&queue, mpscMsgs]() {
            for (uint64_t i = 0u; i < kHftRingMpscPerProducer; ++i) {
                const uint64_t index = kHftRingMpscPerProducer + i;
                for (;;) {
                    if (queue.TryPush(mpscMsgs[static_cast<size_t>(index)])) {
                        break;
                    }
                    for (int spin = 0; spin < 64; ++spin) {
                        SpinPause();
                    }
                    std::this_thread::yield();
                }
            }
        });
        while (consumed < kHftRingMpscCount) {
            uint64_t value = 0u;
            if (queue.TryPop(value)) {
                AccumulateRingValue(value, sum, xorAcc);
                ++consumed;
            } else {
                for (int spin = 0; spin < 64; ++spin) {
                    SpinPause();
                }
                std::this_thread::yield();
            }
        }
        producerA.join();
        producerB.join();
        delete ring;
        checksum = MixHash(checksum, sum);
        checksum = MixHash(checksum, xorAcc);
        checksum = MixHash(checksum, consumed);
    }

    out.ops = kHftRingSpscCount + kHftRingMpscCount;
    out.checksum = checksum;
    ClearTail(out);
}

// ---------------------------------------------------------------------------
// Case 4: clock read latency.
// ---------------------------------------------------------------------------

void RunClockFtl(RunResult& out) {
    uint64_t* const samples = gTailSamples;
    uint64_t checksum = kChecksumSeed;
    uint64_t totalDelta = 0u;
    uint64_t maxDelta = 0u;
    uint64_t previous = static_cast<uint64_t>(ftl::time::now_ns());
    for (uint64_t i = 0u; i < kHftClockCalls; ++i) {
        const uint64_t now = static_cast<uint64_t>(ftl::time::now_ns());
        const uint64_t delta = now >= previous ? now - previous : 0u;
        previous = now;
        totalDelta += delta;
        samples[static_cast<size_t>(i)] = delta;
        if (delta > maxDelta) {
            maxDelta = delta;
        }
        checksum = MixHash(checksum, i ^ 0x51A7C10CC10C4B1DULL);
    }
    gClockDeltaSink = totalDelta;
    out.ops = kHftClockCalls;
    out.checksum = checksum;
    FillTailMetrics(samples, static_cast<size_t>(kHftClockCalls), maxDelta,
                    1.0, out);
}

inline uint64_t ReadStlClockNs() noexcept {
    const auto now = std::chrono::steady_clock::now();
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            now.time_since_epoch())
            .count());
}

void RunClockStl(RunResult& out) {
    uint64_t* const samples = gTailSamples;
    uint64_t checksum = kChecksumSeed;
    uint64_t totalDelta = 0u;
    uint64_t maxDelta = 0u;
    uint64_t previous = ReadStlClockNs();
    for (uint64_t i = 0u; i < kHftClockCalls; ++i) {
        const uint64_t now = ReadStlClockNs();
        const uint64_t delta = now >= previous ? now - previous : 0u;
        previous = now;
        totalDelta += delta;
        samples[static_cast<size_t>(i)] = delta;
        if (delta > maxDelta) {
            maxDelta = delta;
        }
        checksum = MixHash(checksum, i ^ 0x51A7C10CC10C4B1DULL);
    }
    gClockDeltaSink = totalDelta;
    out.ops = kHftClockCalls;
    out.checksum = checksum;
    FillTailMetrics(samples, static_cast<size_t>(kHftClockCalls), maxDelta,
                    1.0, out);
}

// ---------------------------------------------------------------------------
// Case 5: cancel storm.
// ---------------------------------------------------------------------------

struct CancelOp {
    uint64_t encodedKey;
    uint64_t value;
};

const std::vector<CancelOp>& GetCancelOps() {
    static const std::vector<CancelOp> kOps = []() {
        std::vector<CancelOp> ops;
        ops.resize(static_cast<size_t>(kHftCancelOps));
        Rng64 rng(0x43414E43454C5354ULL);
        for (size_t i = 0u; i < ops.size(); ++i) {
            const uint64_t key = rng.range(0u, kCancelKeyMask);
            const uint64_t value = rng.next();
            const bool isInsert = rng.range(0u, 99u) < 10u;
            const uint64_t encoded =
                isInsert ? (key | kCancelInsertBit) : key;
            ops[i] = CancelOp{encoded, value};
        }
        return ops;
    }();
    return kOps;
}

void RunCancelStormFtl(RunResult& out) {
    const std::vector<CancelOp>& ops = GetCancelOps();
    const CancelOp* const data = ops.data();
    ftl::hashMap<uint64_t, uint64_t> orders;
    (void)orders.reserve(32768u);
    uint64_t checksum = kChecksumSeed;
    for (size_t i = 0u; i < ops.size(); ++i) {
        const CancelOp& op = data[i];
        const uint64_t key = op.encodedKey & kCancelKeyMask;
        uint64_t result = 0u;
        if ((op.encodedKey & kCancelInsertBit) != 0u) {
            (void)orders.insert(key, op.value);
            result = op.value ^ (key * kCancelMix);
        } else {
            const bool erased = orders.erase(key);
            result = (erased ? 0x5A5A5A5A5A5A5A5AULL
                             : 0xA5A5A5A5A5A5A5A5ULL) ^
                     key;
        }
        checksum = MixHash(checksum, result);
    }
    uint64_t stateSum = 0u;
    uint64_t stateXor = 0u;
    for (auto it = orders.begin(); it != orders.end(); ++it) {
        stateSum += it->key ^ it->value;
        stateXor ^= MixHash(it->key, it->value);
    }
    checksum = MixHash(checksum, static_cast<uint64_t>(orders.size()));
    checksum = MixHash(checksum, stateSum);
    checksum = MixHash(checksum, stateXor);
    out.ops = static_cast<uint64_t>(ops.size());
    out.checksum = checksum;
    ClearTail(out);
}

void RunCancelStormStl(RunResult& out) {
    const std::vector<CancelOp>& ops = GetCancelOps();
    const CancelOp* const data = ops.data();
    std::unordered_map<uint64_t, uint64_t> orders;
    orders.reserve(32768u);
    uint64_t checksum = kChecksumSeed;
    for (size_t i = 0u; i < ops.size(); ++i) {
        const CancelOp& op = data[i];
        const uint64_t key = op.encodedKey & kCancelKeyMask;
        uint64_t result = 0u;
        if ((op.encodedKey & kCancelInsertBit) != 0u) {
            orders.insert_or_assign(key, op.value);
            result = op.value ^ (key * kCancelMix);
        } else {
            const bool erased = orders.erase(key) != 0u;
            result = (erased ? 0x5A5A5A5A5A5A5A5AULL
                             : 0xA5A5A5A5A5A5A5A5ULL) ^
                     key;
        }
        checksum = MixHash(checksum, result);
    }
    uint64_t stateSum = 0u;
    uint64_t stateXor = 0u;
    for (const auto& entry : orders) {
        stateSum += entry.first ^ entry.second;
        stateXor ^= MixHash(entry.first, entry.second);
    }
    checksum = MixHash(checksum, static_cast<uint64_t>(orders.size()));
    checksum = MixHash(checksum, stateSum);
    checksum = MixHash(checksum, stateXor);
    out.ops = static_cast<uint64_t>(ops.size());
    out.checksum = checksum;
    ClearTail(out);
}

} // namespace

void RegisterHftCases(std::vector<BenchCase>& cases) {
    cases.push_back(BenchCase{"hft", "hft_l2_l3_orderbook", "tick",
                              &RunOrderbookFtl, &RunOrderbookStl});
    cases.push_back(BenchCase{"hft", "hft_itch_wire_codec", "message",
                              &RunCodecFtl, &RunCodecStl});
    cases.push_back(BenchCase{"hft", "hft_spsc_mpsc_ring", "message",
                              &RunRingFtl, &RunRingStl});
    cases.push_back(BenchCase{"hft", "hft_clock_latency", "call",
                              &RunClockFtl, &RunClockStl});
    cases.push_back(BenchCase{"hft", "hft_cancel_storm", "order",
                              &RunCancelStormFtl, &RunCancelStormStl});
}

} // namespace ftlbench
