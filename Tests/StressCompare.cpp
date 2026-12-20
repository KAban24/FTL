// Stress comparison benchmark harness.
// Select variant with exactly one of:
//   STRESS_VARIANT_CORE - FTL core (ftl.hpp, ftl_core)
//   STRESS_VARIANT_SF   - FTL SF wrappers (ftl_sf.hpp, ftl)
//   STRESS_VARIANT_STL  - std containers baseline / hardened builds
// The FTL workload paths use only FTL types; std is limited to the STL
// baseline and the timing/output harness.

#if defined(STRESS_VARIANT_STL)
#  include <charconv>
#  include <cstddef>
#  include <cstdint>
#  include <string>
#  include <unordered_map>
#  include <vector>
using U8 = std::uint8_t;
using U32 = std::uint32_t;
using U64 = std::uint64_t;
using I32 = std::int32_t;
using I64 = std::int64_t;
using Size = std::size_t;
using PtrDiff = std::ptrdiff_t;
using BenchString = std::string;
template <typename T> using BenchVector = std::vector<T>;
template <typename K, typename V> using BenchMap = std::unordered_map<K, V>;
#elif defined(STRESS_VARIANT_SF)
#  include "ftl_sf.hpp"
using U8 = ftl::Uint8;
using U32 = ftl::Uint32;
using U64 = ftl::Uint64;
using I32 = ftl::Int32;
using I64 = ftl::Int64;
using Size = ftl::Size;
using PtrDiff = ftl::PtrDiff;
using BenchString = ftl::sf::string;
template <typename T> using BenchVector = ftl::sf::vector<T>;
template <typename K, typename V> using BenchMap = ftl::sf::hashMap<K, V>;
#elif defined(STRESS_VARIANT_CORE)
#  include "ftl.hpp"
using U8 = ftl::Uint8;
using U32 = ftl::Uint32;
using U64 = ftl::Uint64;
using I32 = ftl::Int32;
using I64 = ftl::Int64;
using Size = ftl::Size;
using PtrDiff = ftl::PtrDiff;
using BenchString = ftl::string;
template <typename T> using BenchVector = ftl::vector<T>;
template <typename K, typename V> using BenchMap = ftl::hashMap<K, V>;
#else
#  error "Define STRESS_VARIANT_CORE, STRESS_VARIANT_SF or STRESS_VARIANT_STL"
#endif

// Timing and output harness.
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifndef STRESS_LABEL
#  define STRESS_LABEL "unlabeled"
#endif

namespace {

static volatile U64 gSink = 0;

struct Rng {
    U64 State;

    explicit Rng(U64 seed) noexcept
        : State(seed != 0 ? seed : static_cast<U64>(0x9E3779B97F4A7C15ULL)) {}

    U64 Next() noexcept {
        U64 x = State;
        x ^= x << 13U;
        x ^= x >> 7U;
        x ^= x << 17U;
        State = x;
        return x;
    }
};

inline U64 MixChecksum(U64 hash, U64 value) noexcept {
    hash ^= value + static_cast<U64>(0x9E3779B97F4A7C15ULL) +
            (hash << 6U) + (hash >> 2U);
    return hash;
}

template <typename Vector, typename T>
inline void VecPushBack(Vector& v, const T& value) {
    (void)v.push_back(value);
}

template <typename Vector>
inline void VecReserve(Vector& v, Size count) {
    (void)v.reserve(count);
}

template <typename Vector>
inline void VecErase(Vector& v, Size index) {
#if defined(STRESS_VARIANT_STL)
    v.erase(v.begin() + static_cast<PtrDiff>(index));
#else
    (void)v.erase(index);
#endif
}

template <typename Vector, typename T>
inline void VecInsert(Vector& v, Size index, const T& value) {
#if defined(STRESS_VARIANT_STL)
    v.insert(v.begin() + static_cast<PtrDiff>(index), value);
#else
    (void)v.insert(index, value);
#endif
}

template <typename Vector>
inline Size VecSize(const Vector& v) {
    return static_cast<Size>(v.size());
}

template <typename Map>
inline void MapReserve(Map& m, Size count) {
    (void)m.reserve(count);
}

struct StlFindTag {};
struct FtlFindTag {};

template <typename Map, typename Key>
inline typename Map::mapped_type* MapFindImpl(Map& m, const Key& key,
                                              StlFindTag) {
    auto it = m.find(key);
    return it == m.end() ? nullptr : &it->second;
}

template <typename Map, typename Key>
inline const typename Map::mapped_type* MapFindImpl(const Map& m,
                                                    const Key& key,
                                                    StlFindTag) {
    auto it = m.find(key);
    return it == m.end() ? nullptr : &it->second;
}

template <typename Map, typename Key>
inline typename Map::ValueType* MapFindImpl(Map& m, const Key& key,
                                            FtlFindTag) {
    return m.find(key);
}

template <typename Map, typename Key>
inline const typename Map::ValueType* MapFindImpl(const Map& m,
                                                  const Key& key,
                                                  FtlFindTag) {
    return m.find(key);
}

template <typename Map, typename Key>
inline auto MapFind(Map& m, const Key& key) {
#if defined(STRESS_VARIANT_STL)
    return MapFindImpl(m, key, StlFindTag{});
#else
    return MapFindImpl(m, key, FtlFindTag{});
#endif
}

template <typename Map, typename Key>
inline auto MapFind(const Map& m, const Key& key) {
#if defined(STRESS_VARIANT_STL)
    return MapFindImpl(m, key, StlFindTag{});
#else
    return MapFindImpl(m, key, FtlFindTag{});
#endif
}

template <typename Map, typename Key, typename Value>
inline void MapInsert(Map& m, const Key& key, const Value& value) {
#if defined(STRESS_VARIANT_STL)
    (void)m.emplace(key, value);
#else
    (void)m.insert(key, value);
#endif
}

template <typename Map, typename Key>
inline void MapErase(Map& m, const Key& key) {
    (void)m.erase(key);
}

template <typename Map>
inline Size MapSize(const Map& m) {
    return static_cast<Size>(m.size());
}

inline void AppendChars(BenchString& out, const char* text, Size count) {
    (void)out.append(text, count);
}

inline void AppendLiteral(BenchString& out, const char* text) {
    AppendChars(out, text, static_cast<Size>(std::strlen(text)));
}

inline void FormatInt(BenchString& out, I64 value) {
#if defined(STRESS_VARIANT_STL)
    char buffer[32];
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    AppendChars(out, buffer, static_cast<Size>(result.ptr - buffer));
#else
    char buffer[32];
    Size length = 0;
    (void)ftl::conv::ToChars(buffer, static_cast<Size>(sizeof(buffer)), value,
                             &length);
    AppendChars(out, buffer, length);
#endif
}

inline bool ParseInt(const BenchString& token, I64* out) {
#if defined(STRESS_VARIANT_STL)
    const char* first = token.data();
    const char* last = first + token.size();
    I64 value = 0;
    const auto result = std::from_chars(first, last, value);
    if (result.ec != std::errc{} || result.ptr != last) {
        return false;
    }
    *out = value;
    return true;
#else
    I64 value = 0;
    if (!ftl::conv::TryParse<I64>(token.c_str(), &value)) {
        return false;
    }
    *out = value;
    return true;
#endif
}

// ---------------------------------------------------------------------------
// Workload 1: entity simulation with spatial hash grid.
// ---------------------------------------------------------------------------
constexpr Size kEntityCount = 1024;
constexpr Size kEntityTicks = 2000;
constexpr I32 kWorld = 512;
constexpr I32 kCellShift = 4;
constexpr I32 kGridDim = 32;

struct Entity {
    I32 X;
    I32 Y;
    I32 Vx;
    I32 Vy;
    I32 Hp;
    I32 Score;
    U32 Team;
};

inline U64 CellKey(I32 cx, I32 cy) noexcept {
    return (static_cast<U64>(static_cast<U32>(cx)) << 32U) |
           static_cast<U64>(static_cast<U32>(cy));
}

U64 RunEntitySim() {
    using GridMap = BenchMap<U64, I32>;
    Rng rng(static_cast<U64>(0x1234ABCD9876FEDCULL));
    BenchVector<Entity> entities;
    VecReserve(entities, kEntityCount);
    for (Size i = 0; i < kEntityCount; ++i) {
        Entity e{};
        e.X = static_cast<I32>(rng.Next() % static_cast<U64>(kWorld));
        e.Y = static_cast<I32>(rng.Next() % static_cast<U64>(kWorld));
        e.Vx = static_cast<I32>(rng.Next() % 5U) - 2;
        e.Vy = static_cast<I32>(rng.Next() % 5U) - 2;
        if (e.Vx == 0) {
            e.Vx = 1;
        }
        if (e.Vy == 0) {
            e.Vy = -1;
        }
        e.Hp = 24;
        e.Score = 0;
        e.Team = static_cast<U32>(i & 3U);
        VecPushBack(entities, e);
    }

    GridMap grid;
    MapReserve(grid, static_cast<Size>(kGridDim * kGridDim));

    for (Size tick = 0; tick < kEntityTicks; ++tick) {
        grid.clear();
        for (Size i = 0; i < kEntityCount; ++i) {
            Entity& e = entities[i];
            e.X += e.Vx;
            if (e.X < 0) {
                e.X = -e.X;
                e.Vx = -e.Vx;
            } else if (e.X >= kWorld) {
                e.X = 2 * kWorld - 2 - e.X;
                e.Vx = -e.Vx;
            }
            e.Y += e.Vy;
            if (e.Y < 0) {
                e.Y = -e.Y;
                e.Vy = -e.Vy;
            } else if (e.Y >= kWorld) {
                e.Y = 2 * kWorld - 2 - e.Y;
                e.Vy = -e.Vy;
            }
            const I32 cx = e.X >> kCellShift;
            const I32 cy = e.Y >> kCellShift;
            const U64 key = CellKey(cx, cy);
            I32* count = MapFind(grid, key);
            if (count != nullptr) {
                *count += 1;
            } else {
                MapInsert(grid, key, 1);
            }
        }

        for (Size i = 0; i < kEntityCount; ++i) {
            Entity& e = entities[i];
            const I32 cx = e.X >> kCellShift;
            const I32 cy = e.Y >> kCellShift;
            I32 neighbours = 0;
            for (I32 dy = -1; dy <= 1; ++dy) {
                for (I32 dx = -1; dx <= 1; ++dx) {
                    const I32 nx = (cx + dx + kGridDim) & (kGridDim - 1);
                    const I32 ny = (cy + dy + kGridDim) & (kGridDim - 1);
                    const I32* found = MapFind(grid, CellKey(nx, ny));
                    if (found != nullptr) {
                        neighbours += *found;
                    }
                }
            }
            neighbours -= 1;
            if (neighbours > 0) {
                e.Score += neighbours * 3;
                const I32 damage = neighbours > 4 ? 4 : neighbours;
                e.Hp -= damage;
                if (e.Hp <= 0) {
                    e.Hp = 16;
                    e.Score += 10;
                    const U32 mix =
                        static_cast<U32>(i) * 2654435761U +
                        static_cast<U32>(tick) * 40503U;
                    const U32 mask = static_cast<U32>(kWorld - 1);
                    e.X = static_cast<I32>(mix & mask);
                    e.Y = static_cast<I32>((mix >> 9U) & mask);
                    e.Vx = (mix & 1U) != 0U ? 1 : -1;
                    e.Vy = (mix & 2U) != 0U ? 1 : -1;
                }
            }
        }
    }

    U64 checksum = static_cast<U64>(0xCBF29CE484222325ULL);
    for (Size i = 0; i < kEntityCount; ++i) {
        const Entity& e = entities[i];
        checksum = MixChecksum(checksum, static_cast<U64>(static_cast<U32>(e.X)));
        checksum = MixChecksum(checksum, static_cast<U64>(static_cast<U32>(e.Y)));
        checksum = MixChecksum(checksum, static_cast<U64>(static_cast<U32>(e.Vx + 8)));
        checksum = MixChecksum(checksum, static_cast<U64>(static_cast<U32>(e.Vy + 8)));
        checksum = MixChecksum(checksum, static_cast<U64>(static_cast<U32>(e.Hp)));
        checksum = MixChecksum(checksum, static_cast<U64>(static_cast<U32>(e.Score)));
        checksum = MixChecksum(checksum, static_cast<U64>(e.Team));
    }
    checksum = MixChecksum(checksum, static_cast<U64>(MapSize(grid)));
    return checksum;
}

// ---------------------------------------------------------------------------
// Workload 2: command line formatting, tokenizing and parsing pipeline.
// ---------------------------------------------------------------------------
constexpr Size kCommandCount = 200000;
constexpr U32 kKeySlots = 256;

U64 RunCommandPipeline() {
    using StateMap = BenchMap<BenchString, I32>;
    Rng rng(static_cast<U64>(0xA5A5C3C35A5A1234ULL));
    StateMap state;
    MapReserve(state, static_cast<Size>(kKeySlots));
    BenchVector<BenchString> tokens;
    VecReserve(tokens, 4);
    BenchString line;
    U64 checksum = static_cast<U64>(0xCBF29CE484222325ULL);

    for (Size n = 0; n < kCommandCount; ++n) {
        const U64 r = rng.Next();
        const U32 op = static_cast<U32>(r & 3U);
        const U32 keyId = static_cast<U32>((r >> 8U) & 255U);
        const I32 value = static_cast<I32>((r >> 16U) % 10000U) + 1;

        line.clear();
        if (op == 0U) {
            AppendLiteral(line, "SET ");
        } else if (op == 1U) {
            AppendLiteral(line, "ADD ");
        } else if (op == 2U) {
            AppendLiteral(line, "DEL ");
        } else {
            AppendLiteral(line, "GET ");
        }
        AppendLiteral(line, "k");
        FormatInt(line, static_cast<I64>(keyId));
        if (op <= 1U) {
            AppendLiteral(line, " ");
            FormatInt(line, static_cast<I64>(value));
        }

        tokens.clear();
        const Size lineSize = static_cast<Size>(line.size());
        Size tokenStart = 0;
        for (Size p = 0; p <= lineSize; ++p) {
            const bool end = p == lineSize;
            const char c = end ? ' ' : line.data()[p];
            if (end || c == ' ') {
                if (p > tokenStart) {
                    (void)tokens.push_back(line.substr(tokenStart, p - tokenStart));
                }
                tokenStart = p + 1;
            }
        }

        const BenchString& command = tokens[0];
        const BenchString& key = tokens[1];
        if (command == "SET") {
            I64 parsed = 0;
            if (ParseInt(tokens[2], &parsed)) {
                const I32 value32 = static_cast<I32>(parsed);
                I32* slot = MapFind(state, key);
                if (slot != nullptr) {
                    *slot = value32;
                } else {
                    MapInsert(state, key, value32);
                }
            }
        } else if (command == "ADD") {
            I64 parsed = 0;
            if (ParseInt(tokens[2], &parsed)) {
                const I32 value32 = static_cast<I32>(parsed);
                I32* slot = MapFind(state, key);
                if (slot != nullptr) {
                    *slot += value32;
                } else {
                    MapInsert(state, key, value32);
                }
            }
        } else if (command == "DEL") {
            MapErase(state, key);
        } else {
            const I32* found = MapFind(state, key);
            const U32 result = found != nullptr
                                   ? static_cast<U32>(*found)
                                   : 0U;
            checksum = MixChecksum(checksum, static_cast<U64>(result));
        }
    }

    for (U32 k = 0; k < kKeySlots; ++k) {
        BenchString key;
        AppendLiteral(key, "k");
        FormatInt(key, static_cast<I64>(k));
        const I32* found = MapFind(state, key);
        const U32 result = found != nullptr ? static_cast<U32>(*found) : 0U;
        checksum = MixChecksum(checksum, static_cast<U64>(result));
    }
    checksum = MixChecksum(checksum, static_cast<U64>(MapSize(state)));
    return checksum;
}

// ---------------------------------------------------------------------------
// Workload 3: vector push/insert/erase/grow churn.
// ---------------------------------------------------------------------------
constexpr Size kVectorRounds = 96;
constexpr Size kVectorSize = 8192;
constexpr Size kVectorShifts = 128;

U64 RunVectorChurn() {
    Rng rng(static_cast<U64>(0xDEADBEEFCAFEBABEULL));
    U64 checksum = static_cast<U64>(0xCBF29CE484222325ULL);
    for (Size round = 0; round < kVectorRounds; ++round) {
        BenchVector<I32> values;
        for (Size i = 0; i < kVectorSize; ++i) {
            const I32 value = static_cast<I32>((i * 131U + round * 17U) & 65535U);
            VecPushBack(values, value);
        }
        for (Size i = 0; i < kVectorShifts; ++i) {
            const Size pos = static_cast<Size>(rng.Next() % static_cast<U64>(values.size()));
            const I32 value = static_cast<I32>((i * 7U + round) & 255U);
            VecInsert(values, pos, value);
        }
        for (Size i = 0; i < kVectorShifts; ++i) {
            const Size pos = static_cast<Size>(rng.Next() % static_cast<U64>(values.size()));
            VecErase(values, pos);
        }
        I32 localSum = 0;
        const Size count = VecSize(values);
        for (Size i = 0; i < count; i += 17) {
            localSum = static_cast<I32>(localSum + values[i] * 3);
        }
        checksum = MixChecksum(checksum, static_cast<U64>(static_cast<U32>(localSum)));
        checksum = MixChecksum(checksum, static_cast<U64>(count));
    }
    return checksum;
}

// ---------------------------------------------------------------------------
// Workload 4: hash map insert/find/erase/reinsert/grow churn.
// ---------------------------------------------------------------------------
constexpr Size kMapRounds = 64;
constexpr Size kMapKeys = 4096;

U64 RunMapChurn() {
    using KeyMap = BenchMap<U64, I32>;
    Rng rng(static_cast<U64>(0x0F1E2D3C4B5A6978ULL));
    U64 checksum = static_cast<U64>(0xCBF29CE484222325ULL);
    for (Size round = 0; round < kMapRounds; ++round) {
        KeyMap map;
        for (Size i = 0; i < kMapKeys; ++i) {
            const U64 key = (static_cast<U64>(i) *
                             static_cast<U64>(0x9E3779B97F4A7C15ULL)) ^
                            (static_cast<U64>(round) *
                             static_cast<U64>(0xD1B54A32D192ED03ULL));
            MapInsert(map, key, static_cast<I32>(i + round));
        }
        for (Size i = 0; i < kMapKeys; ++i) {
            const U64 key = (static_cast<U64>(i) *
                             static_cast<U64>(0x9E3779B97F4A7C15ULL)) ^
                            (static_cast<U64>(round) *
                             static_cast<U64>(0xD1B54A32D192ED03ULL));
            I32* found = MapFind(map, key);
            if (found != nullptr) {
                *found += 1;
            }
        }
        for (Size i = 0; i < kMapKeys; i += 4) {
            const U64 key = (static_cast<U64>(i) *
                             static_cast<U64>(0x9E3779B97F4A7C15ULL)) ^
                            (static_cast<U64>(round) *
                             static_cast<U64>(0xD1B54A32D192ED03ULL));
            MapErase(map, key);
        }
        for (Size i = 0; i < kMapKeys; i += 4) {
            const U64 key = (static_cast<U64>(i) *
                             static_cast<U64>(0x9E3779B97F4A7C15ULL)) ^
                            (static_cast<U64>(round) *
                             static_cast<U64>(0xD1B54A32D192ED03ULL));
            MapInsert(map, key, static_cast<I32>(i * 2U + round));
        }
        for (Size i = 0; i < kMapKeys; i += 2) {
            const U64 key = (static_cast<U64>(i) *
                             static_cast<U64>(0x9E3779B97F4A7C15ULL)) ^
                            (static_cast<U64>(round) *
                             static_cast<U64>(0xD1B54A32D192ED03ULL));
            const I32* found = MapFind(map, key);
            const U32 value = found != nullptr
                                  ? static_cast<U32>(*found)
                                  : 0U;
            checksum = MixChecksum(checksum, static_cast<U64>(value));
        }
        checksum = MixChecksum(checksum, static_cast<U64>(MapSize(map)));
        (void)rng.Next();
    }
    return checksum;
}

using WorkloadFn = U64 (*)();

struct Workload {
    const char* Name;
    Size Ops;
    WorkloadFn Fn;
};

void RunBench(const Workload& workload, int trials) {
    gSink = workload.Fn();
    double samples[15] = {};
    U64 checksum = 0;
    for (int i = 0; i < trials; ++i) {
        const auto start = std::chrono::steady_clock::now();
        const U64 result = workload.Fn();
        const auto end = std::chrono::steady_clock::now();
        gSink = result;
        if (i == 0) {
            checksum = result;
        } else if (result != checksum) {
            std::printf("STRESS_BENCH_ERROR label=%s workload=%s checksum_mismatch\n",
                        STRESS_LABEL, workload.Name);
            std::fflush(stdout);
            std::exit(3);
        }
        samples[i] = std::chrono::duration<double, std::nano>(end - start).count();
    }
    for (int i = 1; i < trials; ++i) {
        const double key = samples[i];
        int j = i - 1;
        while (j >= 0 && samples[j] > key) {
            samples[j + 1] = samples[j];
            --j;
        }
        samples[j + 1] = key;
    }
    const double bestNs = samples[0];
    const double medianNs = samples[trials / 2];
    const double ops = static_cast<double>(workload.Ops);
    const double bestNsPerOp = bestNs / ops;
    const double medianNsPerOp = medianNs / ops;
    const double medianMops = medianNs > 0.0 ? ops / medianNs * 1000.0 : 0.0;
    std::printf(
        "STRESS_BENCH label=%s workload=%s ops=%llu trials=%d "
        "best_ns=%.3f median_ns=%.3f best_ns_op=%.4f median_ns_op=%.4f "
        "median_mops=%.3f checksum=0x%016llx\n",
        STRESS_LABEL, workload.Name,
        static_cast<unsigned long long>(workload.Ops), trials, bestNs,
        medianNs, bestNsPerOp, medianNsPerOp, medianMops,
        static_cast<unsigned long long>(checksum));
    std::fflush(stdout);
}

} // namespace

int main(int argc, char** argv) {
    int trials = 7;
    if (argc > 1) {
        trials = std::atoi(argv[1]);
    }
    if (trials < 1) {
        trials = 1;
    } else if (trials > 15) {
        trials = 15;
    }
    const Workload workloads[] = {
        {"entity_sim", static_cast<Size>(kEntityCount) * kEntityTicks, &RunEntitySim},
        {"command_parse", kCommandCount, &RunCommandPipeline},
        {"vector_churn", kVectorRounds * (kVectorSize + 2U * kVectorShifts), &RunVectorChurn},
        {"map_churn", kMapRounds * (kMapKeys + kMapKeys + 2U * (kMapKeys / 4U) + kMapKeys / 2U), &RunMapChurn},
    };
    std::printf("STRESS_BENCH_START label=%s trials=%d workloads=%llu\n",
                STRESS_LABEL, trials,
                static_cast<unsigned long long>(sizeof(workloads) / sizeof(workloads[0])));
    for (const Workload& workload : workloads) {
        RunBench(workload, trials);
    }
    return 0;
}
