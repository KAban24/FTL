#include "types.hpp"
#include "bit.hpp"
#include "atomic.hpp"
#include "core/vector.hpp"
#include "core/network.hpp"

#include "BenchHarness.hpp"

#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <set>
#include <vector>

namespace ftlbench {
namespace {

// ---------------------------------------------------------------------------
// STL reference byte codecs and byte-at-a-time CRC table.
// ---------------------------------------------------------------------------

struct StlCrcSlicingTable {
    std::array<std::array<uint32_t, 256>, 8> entries{};
    constexpr StlCrcSlicingTable() {
        for (uint32_t i = 0u; i < 256u; ++i) {
            uint32_t value = i;
            for (unsigned bit = 0u; bit < 8u; ++bit) {
                value = (value & 1u) != 0u ? ((value >> 1u) ^ 0xEDB88320u)
                                           : (value >> 1u);
            }
            entries[0][i] = value;
        }
        for (unsigned slice = 1u; slice < 8u; ++slice) {
            for (uint32_t i = 0u; i < 256u; ++i) {
                const uint32_t previous = entries[slice - 1u][i];
                entries[slice][i] =
                    (previous >> 8u) ^ entries[0][previous & 0xFFu];
            }
        }
    }
};

inline constexpr StlCrcSlicingTable kStlCrcTable{};

inline uint32_t StlCrc32(const uint8_t* data, std::size_t length) noexcept {
    uint32_t crc = 0xFFFFFFFFu;
    std::size_t pos = 0u;
    while (pos + 8u <= length) {
        uint32_t lo = 0u;
        uint32_t hi = 0u;
        for (std::size_t b = 0u; b < 4u; ++b) {
            lo |= static_cast<uint32_t>(data[pos + b]) << (8u * b);
            hi |= static_cast<uint32_t>(data[pos + 4u + b]) << (8u * b);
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

struct StlByteWriter {
    uint8_t* data;
    std::size_t offset = 0u;

    explicit StlByteWriter(uint8_t* buffer) noexcept : data(buffer) {}

    void U8(uint8_t value) noexcept { data[offset++] = value; }

    void U16(uint16_t value) noexcept {
        data[offset++] = static_cast<uint8_t>(value >> 8u);
        data[offset++] = static_cast<uint8_t>(value & 0xFFu);
    }

    void U32(uint32_t value) noexcept {
        data[offset++] = static_cast<uint8_t>(value >> 24u);
        data[offset++] = static_cast<uint8_t>((value >> 16u) & 0xFFu);
        data[offset++] = static_cast<uint8_t>((value >> 8u) & 0xFFu);
        data[offset++] = static_cast<uint8_t>(value & 0xFFu);
    }

    void U64(uint64_t value) noexcept {
        U32(static_cast<uint32_t>(value >> 32u));
        U32(static_cast<uint32_t>(value & 0xFFFFFFFFULL));
    }

    void VarU64(uint64_t value) noexcept {
        do {
            uint8_t byte = static_cast<uint8_t>(value & 0x7FULL);
            value >>= 7u;
            if (value != 0u) {
                byte |= 0x80u;
            }
            U8(byte);
        } while (value != 0u);
    }
};

struct StlByteReader {
    const uint8_t* data;
    std::size_t length;
    std::size_t offset = 0u;

    StlByteReader(const uint8_t* buffer, std::size_t size) noexcept
        : data(buffer), length(size) {}

    bool U8(uint8_t* out) noexcept {
        if (out == nullptr || offset >= length) {
            return false;
        }
        *out = data[offset++];
        return true;
    }

    bool U16(uint16_t* out) noexcept {
        if (out == nullptr || length - offset < 2u) {
            return false;
        }
        *out = static_cast<uint16_t>(
            (static_cast<uint32_t>(data[offset]) << 8u) |
            static_cast<uint32_t>(data[offset + 1u]));
        offset += 2u;
        return true;
    }

    bool U32(uint32_t* out) noexcept {
        if (out == nullptr || length - offset < 4u) {
            return false;
        }
        *out = (static_cast<uint32_t>(data[offset]) << 24u) |
               (static_cast<uint32_t>(data[offset + 1u]) << 16u) |
               (static_cast<uint32_t>(data[offset + 2u]) << 8u) |
               static_cast<uint32_t>(data[offset + 3u]);
        offset += 4u;
        return true;
    }

    bool U64(uint64_t* out) noexcept {
        uint32_t high = 0u;
        uint32_t low = 0u;
        if (out == nullptr || length - offset < 8u) {
            return false;
        }
        const bool highOk = U32(&high);
        const bool lowOk = U32(&low);
        *out = (static_cast<uint64_t>(high) << 32u) |
               static_cast<uint64_t>(low);
        return highOk && lowOk;
    }

    bool VarU64(uint64_t* out) noexcept {
        if (out == nullptr) {
            return false;
        }
        uint64_t result = 0u;
        uint32_t shift = 0u;
        for (uint32_t i = 0u; i < 10u; ++i) {
            uint8_t byte = 0u;
            if (!U8(&byte)) {
                return false;
            }
            if (i == 9u && (byte & 0xFEu) != 0u) {
                return false;
            }
            result |= static_cast<uint64_t>(byte & 0x7Fu) << shift;
            if ((byte & 0x80u) == 0u) {
                *out = result;
                return true;
            }
            shift += 7u;
        }
        return false;
    }

    std::size_t Remaining() const noexcept { return length - offset; }
};

template <typename T>
inline T MinValue(T a, T b) noexcept {
    return a < b ? a : b;
}

inline uint64_t MixFrameDigest(uint64_t checksum, uint32_t magic,
                               uint32_t seq, uint32_t type, uint32_t flags,
                               uint32_t tag, uint64_t counter,
                               uint32_t payloadLength, uint32_t crcCalculated,
                               uint32_t crcStored, bool ok,
                               uint64_t payloadFold) noexcept {
    checksum = MixHash(checksum, static_cast<uint64_t>(magic));
    checksum = MixHash(checksum, static_cast<uint64_t>(seq));
    checksum = MixHash(checksum, static_cast<uint64_t>(type));
    checksum = MixHash(checksum, static_cast<uint64_t>(flags));
    checksum = MixHash(checksum, static_cast<uint64_t>(tag));
    checksum = MixHash(checksum, counter);
    checksum = MixHash(checksum, static_cast<uint64_t>(payloadLength));
    checksum = MixHash(checksum, static_cast<uint64_t>(crcCalculated));
    checksum = MixHash(checksum, static_cast<uint64_t>(crcStored));
    checksum = MixHash(checksum, ok ? 1u : 0u);
    checksum = MixHash(checksum, payloadFold);
    return checksum;
}

// ---------------------------------------------------------------------------
// Case 1: bitmap page allocator with ordered first-fit policy.
// ---------------------------------------------------------------------------

constexpr uint32_t kPageCount = 4096u;
constexpr uint32_t kPageWords = kPageCount / 64u;
constexpr uint32_t kPageOps = 2000000u;
constexpr uint32_t kNoPage = 0xFFFFFFFFu;

void RunBitmapPageAllocFtl(RunResult& out) {
    alignas(128) uint64_t freeWords[kPageWords];
    for (uint32_t i = 0u; i < kPageWords; ++i) {
        freeWords[i] = ~uint64_t{0};
    }
    uint64_t freeSummary = ~uint64_t{0};
    alignas(128) uint32_t live[kPageCount];
    uint32_t liveCount = 0u;
    Rng64 rng(0x50414745414C4C4FULL);
    uint64_t checksum = kChecksumSeed;
    for (uint32_t i = 0u; i < kPageOps; ++i) {
        const uint64_t r = rng.next();
        if ((r & 1u) == 0u) {
            uint32_t page = kNoPage;
            if (freeSummary != 0u) {
                const uint32_t wordIndex = static_cast<uint32_t>(__builtin_ctzll(freeSummary));
                const uint64_t word = freeWords[wordIndex];
                const uint32_t bit =
                    static_cast<uint32_t>(__builtin_ctzll(word));
                const uint64_t next = word & (word - 1u);
                freeWords[wordIndex] = next;
                if (next == 0u) {
                    freeSummary &= ~(uint64_t{1} << wordIndex);
                }
                page = (wordIndex << 6u) | bit;
                live[liveCount++] = page;
            }
            checksum = MixHash(
                checksum,
                page == kNoPage ? 0xDEAD0000DEAD0000ULL
                                : static_cast<uint64_t>(page) + 1u);
        } else if (liveCount != 0u) {
            const std::size_t index = static_cast<std::size_t>(
                rng.range(0u, static_cast<uint64_t>(liveCount - 1u)));
            const uint32_t page = live[index];
            live[index] = live[liveCount - 1u];
            --liveCount;
            const uint32_t wordIndex = page >> 6u;
            const uint64_t mask =
                uint64_t{1} << static_cast<uint32_t>(page & 63u);
            if (freeWords[wordIndex] == 0u) {
                freeSummary |= uint64_t{1} << wordIndex;
            }
            freeWords[wordIndex] |= mask;
            checksum = MixHash(checksum,
                               static_cast<uint64_t>(page) + 0x10000ULL);
        } else {
            checksum = MixHash(checksum, 0xBEEFBEEFBEEFBEEFULL);
        }
    }
    uint64_t sum = 0u;
    uint64_t xors = 0u;
    for (uint32_t i = 0u; i < liveCount; ++i) {
        const uint32_t page = live[i];
        sum += static_cast<uint64_t>(page);
        xors ^= MixHash(static_cast<uint64_t>(page), 0xA5A5A5A5ULL);
    }
    checksum = MixHash(checksum, sum);
    checksum = MixHash(checksum, xors);
    checksum = MixHash(checksum, static_cast<uint64_t>(liveCount));
    out.ops = kPageOps;
    out.checksum = checksum;
    out.tailCount = 0u;
    out.tailP50Ns = 0.0;
    out.tailP99Ns = 0.0;
    out.tailP999Ns = 0.0;
    out.tailMaxNs = 0.0;
}

void RunBitmapPageAllocStl(RunResult& out) {
    alignas(128) std::array<uint64_t, kPageWords> freeWords{};
    for (uint32_t i = 0u; i < kPageWords; ++i) {
        freeWords[i] = ~uint64_t{0};
    }
    uint64_t freeSummary = ~uint64_t{0};
    alignas(128) uint32_t live[kPageCount];
    uint32_t liveCount = 0u;
    Rng64 rng(0x50414745414C4C4FULL);
    uint64_t checksum = kChecksumSeed;
    for (uint32_t i = 0u; i < kPageOps; ++i) {
        const uint64_t r = rng.next();
        if ((r & 1u) == 0u) {
            uint32_t page = kNoPage;
            if (freeSummary != 0u) {
                const uint32_t wordIndex =
                    static_cast<uint32_t>(__builtin_ctzll(freeSummary));
                const uint64_t word = freeWords[wordIndex];
                const uint32_t bit =
                    static_cast<uint32_t>(__builtin_ctzll(word));
                const uint64_t next = word & (word - 1u);
                freeWords[wordIndex] = next;
                if (next == 0u) {
                    freeSummary &= ~(uint64_t{1} << wordIndex);
                }
                page = (wordIndex << 6u) | bit;
                live[liveCount++] = page;
            }
            checksum = MixHash(
                checksum,
                page == kNoPage ? 0xDEAD0000DEAD0000ULL
                                : static_cast<uint64_t>(page) + 1u);
        } else if (liveCount != 0u) {
            const std::size_t index = static_cast<std::size_t>(
                rng.range(0u, static_cast<uint64_t>(liveCount - 1u)));
            const uint32_t page = live[index];
            live[index] = live[liveCount - 1u];
            --liveCount;
            const uint32_t wordIndex = page >> 6u;
            const uint64_t mask =
                uint64_t{1} << static_cast<uint32_t>(page & 63u);
            if (freeWords[wordIndex] == 0u) {
                freeSummary |= uint64_t{1} << wordIndex;
            }
            freeWords[wordIndex] |= mask;
            checksum = MixHash(checksum,
                               static_cast<uint64_t>(page) + 0x10000ULL);
        } else {
            checksum = MixHash(checksum, 0xBEEFBEEFBEEFBEEFULL);
        }
    }
    uint64_t sum = 0u;
    uint64_t xors = 0u;
    for (uint32_t i = 0u; i < liveCount; ++i) {
        const uint32_t page = live[i];
        sum += static_cast<uint64_t>(page);
        xors ^= MixHash(static_cast<uint64_t>(page), 0xA5A5A5A5ULL);
    }
    checksum = MixHash(checksum, sum);
    checksum = MixHash(checksum, xors);
    checksum = MixHash(checksum, static_cast<uint64_t>(liveCount));
    out.ops = kPageOps;
    out.checksum = checksum;
    out.tailCount = 0u;
    out.tailP50Ns = 0.0;
    out.tailP99Ns = 0.0;
    out.tailP999Ns = 0.0;
    out.tailMaxNs = 0.0;
}

// ---------------------------------------------------------------------------
// Case 2: DMA descriptor ring with framed encode/parse and CRC32.
// ---------------------------------------------------------------------------

constexpr uint32_t kDmaBatch = 256u;
constexpr uint32_t kDmaTotalFrames = 1000000u;
constexpr uint32_t kDmaStride = 192u;
constexpr uint32_t kDmaPayloadValues = 16u;
constexpr uint32_t kDmaMagic = 0x46544C44u;

struct DmaDesc {
    uint32_t offset;
    uint32_t length;
    uint32_t seq;
    uint32_t flags;
};

inline uint64_t DmaPayloadValue(uint32_t seq, uint32_t index) noexcept {
    return (static_cast<uint64_t>(seq) * 0x9E3779B97F4A7C15ULL) ^
           (static_cast<uint64_t>(index + 1u) * 0xD1B54A32D192ED03ULL) ^
           0xA5A5A5A5A5A5A5A5ULL;
}

inline uint16_t DmaType(uint32_t seq) noexcept {
    return static_cast<uint16_t>((static_cast<uint64_t>(seq) * 7u + 1u) &
                                 0xFFFFu);
}

inline uint8_t DmaFlags(uint32_t seq) noexcept {
    return static_cast<uint8_t>((seq ^ 0x5Au) & 0xFFu);
}

inline uint8_t DmaTag(uint32_t seq) noexcept {
    return static_cast<uint8_t>((seq >> 8u) & 0xFFu);
}

inline uint64_t DmaCounter(uint32_t seq) noexcept {
    return static_cast<uint64_t>(seq) * 32u + 7u;
}

uint32_t EncodeDmaFtl(uint8_t* buffer, uint32_t seq) noexcept {
    ftl::net::ByteWriter writer(
        ftl::net::MutableByteSpan(buffer, static_cast<ftl::usize>(kDmaStride)));
    (void)writer.WriteU32(kDmaMagic);
    (void)writer.WriteU32(seq);
    (void)writer.WriteU16(DmaType(seq));
    (void)writer.WriteU8(DmaFlags(seq));
    (void)writer.WriteU8(DmaTag(seq));
    (void)writer.WriteVarU64(DmaCounter(seq));
    (void)writer.WriteU16(
        static_cast<uint16_t>(kDmaPayloadValues * 8u));
    for (uint32_t k = 0u; k < kDmaPayloadValues; ++k) {
        (void)writer.WriteU64(DmaPayloadValue(seq, k));
    }
    const uint32_t crc = ftl::net::Crc32(ftl::net::ByteSpan(
        buffer, writer.Written()));
    (void)writer.WriteU32(crc);
    return static_cast<uint32_t>(writer.Written());
}

uint64_t DecodeDmaFtl(const uint8_t* buffer, uint32_t length,
                      uint64_t checksum) noexcept {
    ftl::net::ByteReader reader(
        ftl::net::ByteSpan(buffer, static_cast<ftl::usize>(length)));
    uint32_t magic = 0u;
    uint32_t seq = 0u;
    uint16_t type = 0u;
    uint16_t payloadLength = 0u;
    uint8_t flags = 0u;
    uint8_t tag = 0u;
    uint64_t counter = 0u;
    uint64_t values[kDmaPayloadValues];
    for (uint32_t k = 0u; k < kDmaPayloadValues; ++k) {
        values[k] = 0u;
    }
    bool ok = true;
    ok = reader.ReadU32(&magic) && ok;
    ok = reader.ReadU32(&seq) && ok;
    ok = reader.ReadU16(&type) && ok;
    ok = reader.ReadU8(&flags) && ok;
    ok = reader.ReadU8(&tag) && ok;
    ok = reader.ReadVarU64(&counter) && ok;
    ok = reader.ReadU16(&payloadLength) && ok;
    for (uint32_t k = 0u; k < kDmaPayloadValues; ++k) {
        ok = reader.ReadU64(&values[k]) && ok;
    }
    uint32_t crcStored = 0u;
    ok = reader.ReadU32(&crcStored) && ok;
    const uint32_t crcCalculated = ftl::net::Crc32(ftl::net::ByteSpan(
        buffer, static_cast<ftl::usize>(length - 4u)));
    ok = ok && reader.Remaining() == 0u;
    uint64_t fold = 0u;
    for (uint32_t k = 0u; k < kDmaPayloadValues; ++k) {
        fold = MixHash(fold, values[k]);
    }
    return MixFrameDigest(checksum, magic, seq,
                          static_cast<uint32_t>(type),
                          static_cast<uint32_t>(flags),
                          static_cast<uint32_t>(tag), counter,
                          static_cast<uint32_t>(payloadLength), crcCalculated,
                          crcStored,
                          ok && magic == kDmaMagic &&
                              crcCalculated == crcStored &&
                              payloadLength == kDmaPayloadValues * 8u,
                          fold);
}

uint32_t EncodeDmaStl(uint8_t* buffer, uint32_t seq) noexcept {
    StlByteWriter writer(buffer);
    writer.U32(kDmaMagic);
    writer.U32(seq);
    writer.U16(DmaType(seq));
    writer.U8(DmaFlags(seq));
    writer.U8(DmaTag(seq));
    writer.VarU64(DmaCounter(seq));
    writer.U16(static_cast<uint16_t>(kDmaPayloadValues * 8u));
    for (uint32_t k = 0u; k < kDmaPayloadValues; ++k) {
        writer.U64(DmaPayloadValue(seq, k));
    }
    const uint32_t crc =
        StlCrc32(buffer, static_cast<std::size_t>(writer.offset));
    writer.U32(crc);
    return static_cast<uint32_t>(writer.offset);
}

uint64_t DecodeDmaStl(const uint8_t* buffer, uint32_t length,
                      uint64_t checksum) noexcept {
    StlByteReader reader(buffer, static_cast<std::size_t>(length));
    uint32_t magic = 0u;
    uint32_t seq = 0u;
    uint16_t type = 0u;
    uint16_t payloadLength = 0u;
    uint8_t flags = 0u;
    uint8_t tag = 0u;
    uint64_t counter = 0u;
    uint64_t values[kDmaPayloadValues];
    for (uint32_t k = 0u; k < kDmaPayloadValues; ++k) {
        values[k] = 0u;
    }
    bool ok = true;
    ok = reader.U32(&magic) && ok;
    ok = reader.U32(&seq) && ok;
    ok = reader.U16(&type) && ok;
    ok = reader.U8(&flags) && ok;
    ok = reader.U8(&tag) && ok;
    ok = reader.VarU64(&counter) && ok;
    ok = reader.U16(&payloadLength) && ok;
    for (uint32_t k = 0u; k < kDmaPayloadValues; ++k) {
        ok = reader.U64(&values[k]) && ok;
    }
    uint32_t crcStored = 0u;
    ok = reader.U32(&crcStored) && ok;
    const uint32_t crcCalculated =
        StlCrc32(buffer, static_cast<std::size_t>(length - 4u));
    ok = ok && reader.Remaining() == 0u;
    uint64_t fold = 0u;
    for (uint32_t k = 0u; k < kDmaPayloadValues; ++k) {
        fold = MixHash(fold, values[k]);
    }
    return MixFrameDigest(checksum, magic, seq,
                          static_cast<uint32_t>(type),
                          static_cast<uint32_t>(flags),
                          static_cast<uint32_t>(tag), counter,
                          static_cast<uint32_t>(payloadLength), crcCalculated,
                          crcStored,
                          ok && magic == kDmaMagic &&
                              crcCalculated == crcStored &&
                              payloadLength == kDmaPayloadValues * 8u,
                          fold);
}

void RunDmaDescRingFtl(RunResult& out) {
    ftl::vector<uint8_t> pool;
    (void)pool.resize(static_cast<ftl::Size>(kDmaBatch) * kDmaStride);
    ftl::vector<DmaDesc> ring;
    (void)ring.resize(kDmaBatch);
    uint32_t head = 0u;
    uint32_t tail = 0u;
    uint32_t count = 0u;
    uint64_t checksum = kChecksumSeed;
    uint32_t base = 0u;
    while (base < kDmaTotalFrames) {
        const uint32_t batch =
            MinValue<uint32_t>(kDmaBatch, kDmaTotalFrames - base);
        for (uint32_t j = 0u; j < batch; ++j) {
            const uint32_t seq = base + j;
            const uint32_t slot = tail;
            const uint32_t offset = slot * kDmaStride;
            const uint32_t length = EncodeDmaFtl(
                pool.data() + static_cast<ftl::Size>(offset), seq);
            ring[slot] = DmaDesc{offset, length, seq, 0u};
            tail = (tail + 1u) & (kDmaBatch - 1u);
            ++count;
        }
        for (uint32_t j = 0u; j < batch; ++j) {
            const DmaDesc desc = ring[head];
            head = (head + 1u) & (kDmaBatch - 1u);
            --count;
            checksum = DecodeDmaFtl(
                pool.data() + static_cast<ftl::Size>(desc.offset),
                desc.length, checksum);
        }
        base += batch;
    }
    checksum = MixHash(checksum, static_cast<uint64_t>(head));
    checksum = MixHash(checksum, static_cast<uint64_t>(tail));
    checksum = MixHash(checksum, static_cast<uint64_t>(count));
    out.ops = kDmaTotalFrames;
    out.checksum = checksum;
    out.tailCount = 0u;
    out.tailP50Ns = 0.0;
    out.tailP99Ns = 0.0;
    out.tailP999Ns = 0.0;
    out.tailMaxNs = 0.0;
}

void RunDmaDescRingStl(RunResult& out) {
    std::vector<uint8_t> pool(
        static_cast<std::size_t>(kDmaBatch) * kDmaStride);
    std::vector<DmaDesc> ring(kDmaBatch);
    uint32_t head = 0u;
    uint32_t tail = 0u;
    uint32_t count = 0u;
    uint64_t checksum = kChecksumSeed;
    uint32_t base = 0u;
    while (base < kDmaTotalFrames) {
        const uint32_t batch =
            MinValue<uint32_t>(kDmaBatch, kDmaTotalFrames - base);
        for (uint32_t j = 0u; j < batch; ++j) {
            const uint32_t seq = base + j;
            const uint32_t slot = tail;
            const uint32_t offset = slot * kDmaStride;
            const uint32_t length = EncodeDmaStl(
                pool.data() + static_cast<std::size_t>(offset), seq);
            ring[slot] = DmaDesc{offset, length, seq, 0u};
            tail = (tail + 1u) & (kDmaBatch - 1u);
            ++count;
        }
        for (uint32_t j = 0u; j < batch; ++j) {
            const DmaDesc desc = ring[head];
            head = (head + 1u) & (kDmaBatch - 1u);
            --count;
            checksum = DecodeDmaStl(
                pool.data() + static_cast<std::size_t>(desc.offset),
                desc.length, checksum);
        }
        base += batch;
    }
    checksum = MixHash(checksum, static_cast<uint64_t>(head));
    checksum = MixHash(checksum, static_cast<uint64_t>(tail));
    checksum = MixHash(checksum, static_cast<uint64_t>(count));
    out.ops = kDmaTotalFrames;
    out.checksum = checksum;
    out.tailCount = 0u;
    out.tailP50Ns = 0.0;
    out.tailP99Ns = 0.0;
    out.tailP999Ns = 0.0;
    out.tailMaxNs = 0.0;
}

// ---------------------------------------------------------------------------
// Case 3: IRQ-safe SPSC lock-free log ring.
// ---------------------------------------------------------------------------

constexpr uint32_t kIrqCapacity = 256u;
constexpr uint32_t kIrqMask = kIrqCapacity - 1u;
constexpr uint64_t kIrqMessages = 1000000u;

struct IrqMsg {
    uint64_t value;
};

inline IrqMsg MakeIrqMsg(uint64_t seq) noexcept {
    IrqMsg msg;
    msg.value = (seq * 0x9E3779B97F4A7C15ULL) ^ (seq >> 17u) ^
                ((seq * 7u + 3u) << 32u) ^ 0xA5A5A5A5A5A5A5A5ULL;
    return msg;
}

struct alignas(128) FtlIrqRing {
    alignas(128) IrqMsg slots[kIrqCapacity];
    alignas(128) ftl::Atomic<uint32_t> head;
    alignas(128) ftl::Atomic<uint32_t> tail;

    FtlIrqRing() noexcept : head(0u), tail(0u) {}
};

struct StlIrqRing {
    std::array<IrqMsg, kIrqCapacity> slots;
    alignas(128) std::atomic<uint32_t> head{0u};
    alignas(128) std::atomic<uint32_t> tail{0u};
};

void RunIrqSafeLogFtl(RunResult& out) {
    FtlIrqRing ring;
    uint32_t head = 0u;
    uint32_t tail = 0u;
    uint64_t checksum = kChecksumSeed;
    uint64_t produced = 0u;
    while (produced < kIrqMessages) {
        const uint32_t batch = static_cast<uint32_t>(MinValue<uint64_t>(
            static_cast<uint64_t>(kIrqCapacity), kIrqMessages - produced));
        for (uint32_t j = 0u; j < batch; ++j) {
            const IrqMsg msg =
                MakeIrqMsg(produced + static_cast<uint64_t>(j));
            ring.slots[tail] = msg;
            tail = (tail + 1u) & kIrqMask;
            ring.tail.Store(tail, ftl::MemoryOrder::Release);
        }
        for (uint32_t j = 0u; j < batch; ++j) {
            const uint32_t observed =
                ring.tail.Load(ftl::MemoryOrder::Acquire);
            if (head != observed) {
                const uint64_t folded = ring.slots[head].value;
                checksum = (checksum ^ folded) * 1099511628211ULL;
                head = (head + 1u) & kIrqMask;
                ring.head.Store(head, ftl::MemoryOrder::Release);
            } else {
                checksum = (checksum ^ 0xBAD0BAD0BAD0BAD0ULL) *
                           1099511628211ULL;
            }
        }
        produced += static_cast<uint64_t>(batch);
    }
    checksum = MixHash(checksum, static_cast<uint64_t>(head));
    checksum = MixHash(checksum, static_cast<uint64_t>(tail));
    checksum = MixHash(checksum, produced);
    out.ops = kIrqMessages;
    out.checksum = checksum;
    out.tailCount = 0u;
    out.tailP50Ns = 0.0;
    out.tailP99Ns = 0.0;
    out.tailP999Ns = 0.0;
    out.tailMaxNs = 0.0;
}

void RunIrqSafeLogStl(RunResult& out) {
    StlIrqRing ring;
    uint32_t head = 0u;
    uint32_t tail = 0u;
    uint64_t checksum = kChecksumSeed;
    uint64_t produced = 0u;
    while (produced < kIrqMessages) {
        const uint32_t batch = static_cast<uint32_t>(MinValue<uint64_t>(
            static_cast<uint64_t>(kIrqCapacity), kIrqMessages - produced));
        for (uint32_t j = 0u; j < batch; ++j) {
            const IrqMsg msg =
                MakeIrqMsg(produced + static_cast<uint64_t>(j));
            ring.slots[tail] = msg;
            tail = (tail + 1u) & kIrqMask;
            ring.tail.store(tail, std::memory_order_release);
        }
        for (uint32_t j = 0u; j < batch; ++j) {
            const uint32_t observed = ring.tail.load(std::memory_order_acquire);
            if (head != observed) {
                const uint64_t folded = ring.slots[head].value;
                checksum = (checksum ^ folded) * 1099511628211ULL;
                head = (head + 1u) & kIrqMask;
                ring.head.store(head, std::memory_order_release);
            } else {
                checksum = (checksum ^ 0xBAD0BAD0BAD0BAD0ULL) *
                           1099511628211ULL;
            }
        }
        produced += static_cast<uint64_t>(batch);
    }
    checksum = MixHash(checksum, static_cast<uint64_t>(head));
    checksum = MixHash(checksum, static_cast<uint64_t>(tail));
    checksum = MixHash(checksum, produced);
    out.ops = kIrqMessages;
    out.checksum = checksum;
    out.tailCount = 0u;
    out.tailP50Ns = 0.0;
    out.tailP99Ns = 0.0;
    out.tailP999Ns = 0.0;
    out.tailMaxNs = 0.0;
}

// ---------------------------------------------------------------------------
// Case 4: strict/freestanding no-allocation core workload.
// ---------------------------------------------------------------------------

constexpr uint32_t kStrictEvents = 200000u;
constexpr uint32_t kStrictPayloadValues = 4u;
constexpr uint32_t kStrictMagic = 0x53464652u;
constexpr uint32_t kStrictRingSize = 32u;
constexpr uint32_t kStrictRingMask = kStrictRingSize - 1u;

inline uint64_t StrictPayloadValue(uint32_t seq, uint32_t index) noexcept {
    return (static_cast<uint64_t>(seq) * 0x9E3779B97F4A7C15ULL) ^
           (static_cast<uint64_t>(index + 1u) * 0xBF58476D1CE4E5B9ULL) ^
           0x1122334455667788ULL;
}

uint32_t EncodeStrictFtl(uint8_t* buffer, uint32_t seq) noexcept {
    ftl::net::ByteWriter writer(ftl::net::MutableByteSpan(
        buffer, static_cast<ftl::usize>(64u)));
    (void)writer.WriteU32(kStrictMagic);
    (void)writer.WriteU32(seq);
    (void)writer.WriteU16(static_cast<uint16_t>(
        (static_cast<uint64_t>(seq) * 13u + 5u) & 0xFFFFu));
    (void)writer.WriteU8(static_cast<uint8_t>((seq ^ 0xA5u) & 0xFFu));
    (void)writer.WriteU8(static_cast<uint8_t>((seq >> 4u) & 0xFFu));
    (void)writer.WriteVarU64(static_cast<uint64_t>(seq) * 64u + 11u);
    (void)writer.WriteU16(
        static_cast<uint16_t>(kStrictPayloadValues * 8u));
    for (uint32_t k = 0u; k < kStrictPayloadValues; ++k) {
        (void)writer.WriteU64(StrictPayloadValue(seq, k));
    }
    const uint32_t crc = ftl::net::Crc32(ftl::net::ByteSpan(
        buffer, writer.Written()));
    (void)writer.WriteU32(crc);
    return static_cast<uint32_t>(writer.Written());
}

uint64_t DecodeStrictFtl(const uint8_t* buffer, uint32_t length) noexcept {
    ftl::net::ByteReader reader(
        ftl::net::ByteSpan(buffer, static_cast<ftl::usize>(length)));
    uint32_t magic = 0u;
    uint32_t seq = 0u;
    uint16_t type = 0u;
    uint16_t payloadLength = 0u;
    uint8_t flags = 0u;
    uint8_t tag = 0u;
    uint64_t counter = 0u;
    uint64_t values[kStrictPayloadValues];
    for (uint32_t k = 0u; k < kStrictPayloadValues; ++k) {
        values[k] = 0u;
    }
    bool ok = true;
    ok = reader.ReadU32(&magic) && ok;
    ok = reader.ReadU32(&seq) && ok;
    ok = reader.ReadU16(&type) && ok;
    ok = reader.ReadU8(&flags) && ok;
    ok = reader.ReadU8(&tag) && ok;
    ok = reader.ReadVarU64(&counter) && ok;
    ok = reader.ReadU16(&payloadLength) && ok;
    for (uint32_t k = 0u; k < kStrictPayloadValues; ++k) {
        ok = reader.ReadU64(&values[k]) && ok;
    }
    uint32_t crcStored = 0u;
    ok = reader.ReadU32(&crcStored) && ok;
    const uint32_t crcCalculated = ftl::net::Crc32(ftl::net::ByteSpan(
        buffer, static_cast<ftl::usize>(length - 4u)));
    ok = ok && reader.Remaining() == 0u;
    uint64_t fold = 0u;
    for (uint32_t k = 0u; k < kStrictPayloadValues; ++k) {
        fold = MixHash(fold, values[k]);
    }
    uint64_t digest = kChecksumSeed;
    digest = MixFrameDigest(digest, magic, seq,
                            static_cast<uint32_t>(type),
                            static_cast<uint32_t>(flags),
                            static_cast<uint32_t>(tag), counter,
                            static_cast<uint32_t>(payloadLength),
                            crcCalculated, crcStored,
                            ok && magic == kStrictMagic &&
                                crcCalculated == crcStored,
                            fold);
    return digest;
}

uint32_t EncodeStrictStl(uint8_t* buffer, uint32_t seq) noexcept {
    StlByteWriter writer(buffer);
    writer.U32(kStrictMagic);
    writer.U32(seq);
    writer.U16(static_cast<uint16_t>(
        (static_cast<uint64_t>(seq) * 13u + 5u) & 0xFFFFu));
    writer.U8(static_cast<uint8_t>((seq ^ 0xA5u) & 0xFFu));
    writer.U8(static_cast<uint8_t>((seq >> 4u) & 0xFFu));
    writer.VarU64(static_cast<uint64_t>(seq) * 64u + 11u);
    writer.U16(static_cast<uint16_t>(kStrictPayloadValues * 8u));
    for (uint32_t k = 0u; k < kStrictPayloadValues; ++k) {
        writer.U64(StrictPayloadValue(seq, k));
    }
    const uint32_t crc =
        StlCrc32(buffer, static_cast<std::size_t>(writer.offset));
    writer.U32(crc);
    return static_cast<uint32_t>(writer.offset);
}

uint64_t DecodeStrictStl(const uint8_t* buffer, uint32_t length) noexcept {
    StlByteReader reader(buffer, static_cast<std::size_t>(length));
    uint32_t magic = 0u;
    uint32_t seq = 0u;
    uint16_t type = 0u;
    uint16_t payloadLength = 0u;
    uint8_t flags = 0u;
    uint8_t tag = 0u;
    uint64_t counter = 0u;
    uint64_t values[kStrictPayloadValues];
    for (uint32_t k = 0u; k < kStrictPayloadValues; ++k) {
        values[k] = 0u;
    }
    bool ok = true;
    ok = reader.U32(&magic) && ok;
    ok = reader.U32(&seq) && ok;
    ok = reader.U16(&type) && ok;
    ok = reader.U8(&flags) && ok;
    ok = reader.U8(&tag) && ok;
    ok = reader.VarU64(&counter) && ok;
    ok = reader.U16(&payloadLength) && ok;
    for (uint32_t k = 0u; k < kStrictPayloadValues; ++k) {
        ok = reader.U64(&values[k]) && ok;
    }
    uint32_t crcStored = 0u;
    ok = reader.U32(&crcStored) && ok;
    const uint32_t crcCalculated =
        StlCrc32(buffer, static_cast<std::size_t>(length - 4u));
    ok = ok && reader.Remaining() == 0u;
    uint64_t fold = 0u;
    for (uint32_t k = 0u; k < kStrictPayloadValues; ++k) {
        fold = MixHash(fold, values[k]);
    }
    uint64_t digest = kChecksumSeed;
    digest = MixFrameDigest(digest, magic, seq,
                            static_cast<uint32_t>(type),
                            static_cast<uint32_t>(flags),
                            static_cast<uint32_t>(tag), counter,
                            static_cast<uint32_t>(payloadLength),
                            crcCalculated, crcStored,
                            ok && magic == kStrictMagic &&
                                crcCalculated == crcStored,
                            fold);
    return digest;
}

void RunStrictFreestandingFtl(RunResult& out) {
    uint8_t buffer[128];
    uint64_t freeMask = ~uint64_t{0};
    uint32_t pageQueue[8];
    uint32_t queueHead = 0u;
    uint32_t queueTail = 0u;
    uint32_t queueCount = 0u;
    uint32_t ring[kStrictRingSize];
    uint32_t ringHead = 0u;
    uint32_t ringTail = 0u;
    uint64_t checksum = kChecksumSeed;
    for (uint32_t seq = 0u; seq < kStrictEvents; ++seq) {
        const uint32_t length = EncodeStrictFtl(buffer, seq);
        const uint64_t digest = DecodeStrictFtl(buffer, length);
        uint32_t page = 0u;
        if ((seq & 3u) != 3u && freeMask != 0u) {
            page = static_cast<uint32_t>(ftl::bits::Ctz(freeMask));
            freeMask &= ~(uint64_t{1} << page);
            pageQueue[queueTail] =
                static_cast<uint32_t>(page & (8u - 1u));
            queueTail = (queueTail + 1u) & (8u - 1u);
            ++queueCount;
        } else if (queueCount != 0u) {
            page = pageQueue[queueHead];
            queueHead = (queueHead + 1u) & (8u - 1u);
            --queueCount;
            freeMask |= uint64_t{1} << page;
        }
        ring[ringTail] = static_cast<uint32_t>(digest ^ (digest >> 32u)) ^ page;
        ringTail = (ringTail + 1u) & kStrictRingMask;
        const uint32_t popped = ring[ringHead];
        ringHead = (ringHead + 1u) & kStrictRingMask;
        checksum = MixHash(checksum, digest);
        checksum = MixHash(checksum, static_cast<uint64_t>(popped) ^
                                        (static_cast<uint64_t>(page) << 32u));
    }
    checksum = MixHash(checksum, freeMask);
    checksum = MixHash(checksum, static_cast<uint64_t>(ringHead));
    checksum = MixHash(checksum, static_cast<uint64_t>(ringTail));
    out.ops = kStrictEvents;
    out.checksum = checksum;
    out.tailCount = 0u;
    out.tailP50Ns = 0.0;
    out.tailP99Ns = 0.0;
    out.tailP999Ns = 0.0;
    out.tailMaxNs = 0.0;
}

void RunStrictFreestandingStl(RunResult& out) {
    uint8_t buffer[128];
    uint64_t freeMask = ~uint64_t{0};
    uint32_t pageQueue[8];
    uint32_t queueHead = 0u;
    uint32_t queueTail = 0u;
    uint32_t queueCount = 0u;
    uint32_t ring[kStrictRingSize];
    uint32_t ringHead = 0u;
    uint32_t ringTail = 0u;
    uint64_t checksum = kChecksumSeed;
    for (uint32_t seq = 0u; seq < kStrictEvents; ++seq) {
        const uint32_t length = EncodeStrictStl(buffer, seq);
        const uint64_t digest = DecodeStrictStl(buffer, length);
        uint32_t page = 0u;
        if ((seq & 3u) != 3u && freeMask != 0u) {
            page = static_cast<uint32_t>(std::countr_zero(freeMask));
            freeMask &= ~(uint64_t{1} << page);
            pageQueue[queueTail] =
                static_cast<uint32_t>(page & (8u - 1u));
            queueTail = (queueTail + 1u) & (8u - 1u);
            ++queueCount;
        } else if (queueCount != 0u) {
            page = pageQueue[queueHead];
            queueHead = (queueHead + 1u) & (8u - 1u);
            --queueCount;
            freeMask |= uint64_t{1} << page;
        }
        ring[ringTail] = static_cast<uint32_t>(digest ^ (digest >> 32u)) ^ page;
        ringTail = (ringTail + 1u) & kStrictRingMask;
        const uint32_t popped = ring[ringHead];
        ringHead = (ringHead + 1u) & kStrictRingMask;
        checksum = MixHash(checksum, digest);
        checksum = MixHash(checksum, static_cast<uint64_t>(popped) ^
                                        (static_cast<uint64_t>(page) << 32u));
    }
    checksum = MixHash(checksum, freeMask);
    checksum = MixHash(checksum, static_cast<uint64_t>(ringHead));
    checksum = MixHash(checksum, static_cast<uint64_t>(ringTail));
    out.ops = kStrictEvents;
    out.checksum = checksum;
    out.tailCount = 0u;
    out.tailP50Ns = 0.0;
    out.tailP99Ns = 0.0;
    out.tailP999Ns = 0.0;
    out.tailMaxNs = 0.0;
}

} // namespace

void RegisterDriverCases(std::vector<BenchCase>& cases) {
    cases.push_back(BenchCase{"drivers", "drv_bitmap_page_alloc", "page_op",
                              &RunBitmapPageAllocFtl,
                              &RunBitmapPageAllocStl});
    cases.push_back(BenchCase{"drivers", "drv_dma_desc_ring", "frame",
                              &RunDmaDescRingFtl, &RunDmaDescRingStl});
    cases.push_back(BenchCase{"drivers", "drv_irq_safe_log", "message",
                              &RunIrqSafeLogFtl, &RunIrqSafeLogStl});
    cases.push_back(BenchCase{"drivers", "drv_strict_freestanding", "event",
                              &RunStrictFreestandingFtl,
                              &RunStrictFreestandingStl});
}

} // namespace ftlbench
