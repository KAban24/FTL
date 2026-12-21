#if defined(FTL_BENCH_SF)
#  include "ftl_sf.hpp"
#else
#  include "ftl.hpp"
#endif

#include "BenchHarness.hpp"

#include <algorithm>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace ftlbench {
namespace {

#if defined(FTL_BENCH_SF)
using FtlVec = ftl::sf::vector<uint64_t>;
using FtlMap = ftl::sf::hashMap<uint64_t, uint64_t>;
using FtlStr = ftl::sf::String;
#else
using FtlVec = ftl::vector<uint64_t>;
using FtlMap = ftl::hashMap<uint64_t, uint64_t>;
using FtlStr = ftl::string;
#endif

using StlVec = std::vector<uint64_t>;
using StlMap = std::unordered_map<uint64_t, uint64_t>;
using StlStr = std::string;

template <typename Vec>
uint64_t RunVectorWork(Vec& values) {
    uint64_t checksum = kChecksumSeed;
    for (uint64_t i = 0u; i < 100000u; ++i) {
        const uint64_t value = i * 0x9E3779B97F4A7C15ULL + (i >> 3u);
        if constexpr (std::is_same_v<Vec, StlVec>) {
            values.push_back(value);
        } else if (!values.push_back(value)) {
            checksum = MixHash(checksum, 0xBADULL);
            break;
        }
    }
    for (size_t i = 0u; i < values.size(); i += 7u) {
        checksum = MixHash(checksum, values[i]);
    }
    while (!values.empty()) {
        checksum = MixHash(checksum, values[values.size() - 1u]);
        values.pop_back();
    }
    return checksum;
}

template <typename Map>
uint64_t RunMapWork(Map& map, bool stl) {
    (void)stl;
    uint64_t checksum = kChecksumSeed;
    for (uint64_t i = 0u; i < 50000u; ++i) {
        const uint64_t key = (i * 2654435761ULL) & 0xFFFFu;
        if constexpr (std::is_same_v<Map, StlMap>) {
            map.insert_or_assign(key, i * 3u + 1u);
        } else {
            (void)map.insert(key, i * 3u + 1u);
        }
    }
    for (uint64_t i = 0u; i < 100000u; ++i) {
        const uint64_t key = (i * 40503u) & 0xFFFFu;
        if constexpr (std::is_same_v<Map, StlMap>) {
            auto it = map.find(key);
            checksum = MixHash(checksum,
                               it != map.end() ? it->second : 0x55ULL);
        } else {
            const uint64_t* found = map.find(key);
            checksum = MixHash(checksum, found != nullptr ? *found : 0x55ULL);
        }
    }
    for (uint64_t i = 0u; i < 25000u; ++i) {
        const uint64_t key = (i * 17u) & 0xFFFFu;
        if constexpr (std::is_same_v<Map, StlMap>) {
            checksum = MixHash(checksum, map.erase(key) != 0u ? 1u : 0u);
        } else {
            checksum = MixHash(checksum, map.erase(key) ? 1u : 0u);
        }
    }
    checksum = MixHash(checksum, static_cast<uint64_t>(map.size()));
    return checksum;
}

template <typename Str>
uint64_t RunStringWork() {
    uint64_t checksum = kChecksumSeed;
    for (uint64_t i = 0u; i < 100000u; ++i) {
        const char fill = static_cast<char>('a' + static_cast<int>(i % 26u));
        char raw[16] = {'f', 't', 'l', '-', 's', 'f', '-', '0', '1', '-',
                        fill, fill, fill, fill, fill, '\0'};
        Str text(raw);
        const Str copied = text;
        Str moved = static_cast<Str&&>(Str(copied));
        const uint64_t found = static_cast<uint64_t>(text.find(fill));
        Str slice = text.substr(4u, 8u);
        checksum = MixHash(checksum, found);
        checksum = MixHash(checksum, static_cast<uint64_t>(slice.size()));
        checksum = MixHash(checksum, static_cast<uint64_t>(
            static_cast<unsigned char>(slice.data()[0])));
        checksum = MixHash(checksum, static_cast<uint64_t>(moved.size()));
        if ((i & 63u) == 0u) {
            checksum = MixHash(checksum,
                               HashBytes(text.data(),
                                         static_cast<size_t>(text.size())));
        }
    }
    return checksum;
}

template <typename Vec>
uint64_t RunSortWork(Vec& values) {
    uint64_t checksum = kChecksumSeed;
    ftl::Sort(values.data(), values.size());
    for (size_t i = 0u; i < values.size(); i += 17u) {
        checksum = MixHash(checksum, values[i]);
    }
    return checksum;
}

template <typename Vec, bool IsStl>
uint64_t RunSortInput() {
    Rng64 rng(0x5F4D415452495853ULL);
    Vec values;
    if constexpr (IsStl) {
        values.resize(200000u);
    } else {
        (void)values.resize(200000u);
    }
    for (size_t i = 0u; i < 200000u; ++i) {
        values[i] = rng.next();
    }
    if constexpr (IsStl) {
        std::sort(values.begin(), values.end());
        uint64_t checksum = kChecksumSeed;
        for (size_t i = 0u; i < values.size(); i += 17u) {
            checksum = MixHash(checksum, values[i]);
        }
        return checksum;
    } else {
        return RunSortWork(values);
    }
}

uint64_t RunFtlWork() {
    uint64_t checksum = kChecksumSeed;
    {
        FtlVec values;
        checksum = MixHash(checksum, RunVectorWork(values));
    }
    {
        FtlMap map;
        checksum = MixHash(checksum, RunMapWork(map, false));
    }
    checksum = MixHash(checksum, RunStringWork<FtlStr>());
    checksum = MixHash(checksum, RunSortInput<FtlVec, false>());
    for (uint64_t i = 0u; i < 20000u; ++i) {
        const size_t bytes = 64u + static_cast<size_t>(i & 15u) * 8u;
#if defined(FTL_BENCH_SF)
        unsigned char* block = static_cast<unsigned char*>(
            ftl::sf::AllocBytes(bytes, 16u));
        if (block == nullptr) {
            checksum = MixHash(checksum, 0xDEADULL);
            continue;
        }
        block[0] = static_cast<unsigned char>(i);
        block[bytes - 1u] = static_cast<unsigned char>(i >> 8u);
        checksum = MixHash(checksum, static_cast<uint64_t>(block[0]));
        checksum = MixHash(checksum, static_cast<uint64_t>(block[bytes - 1u]));
        ftl::sf::FreeBytes(block);
#else
        unsigned char* block =
            static_cast<unsigned char*>(ftl::mt::alloc(bytes, 16u));
        if (block == nullptr) {
            checksum = MixHash(checksum, 0xDEADULL);
            continue;
        }
        block[0] = static_cast<unsigned char>(i);
        block[bytes - 1u] = static_cast<unsigned char>(i >> 8u);
        checksum = MixHash(checksum, static_cast<uint64_t>(block[0]));
        checksum = MixHash(checksum, static_cast<uint64_t>(block[bytes - 1u]));
        ftl::mt::dealloc(block);
#endif
    }
    return checksum;
}

uint64_t RunStlWork() {
    uint64_t checksum = kChecksumSeed;
    {
        StlVec values;
        checksum = MixHash(checksum, RunVectorWork(values));
    }
    {
        StlMap map;
        checksum = MixHash(checksum, RunMapWork(map, true));
    }
    checksum = MixHash(checksum, RunStringWork<StlStr>());
    checksum = MixHash(checksum, RunSortInput<StlVec, true>());
    for (uint64_t i = 0u; i < 20000u; ++i) {
        const size_t bytes = 64u + static_cast<size_t>(i & 15u) * 8u;
        unsigned char* block = new unsigned char[bytes];
        block[0] = static_cast<unsigned char>(i);
        block[bytes - 1u] = static_cast<unsigned char>(i >> 8u);
        checksum = MixHash(checksum, static_cast<uint64_t>(block[0]));
        checksum = MixHash(checksum, static_cast<uint64_t>(block[bytes - 1u]));
        delete[] block;
    }
    return checksum;
}

void RunFtl(RunResult& out) {
    out.checksum = RunFtlWork();
    out.ops = 100000u + 50000u + 100000u + 25000u + 100000u + 200000u + 20000u;
    out.tailCount = 0u;
}

void RunStl(RunResult& out) {
    out.checksum = RunStlWork();
    out.ops = 100000u + 50000u + 100000u + 25000u + 100000u + 200000u + 20000u;
    out.tailCount = 0u;
}

} // namespace

void RegisterSfCases(std::vector<BenchCase>& cases) {
    cases.push_back(BenchCase{"torture", "torture_sf_matrix", "op", &RunFtl,
                              &RunStl});
}

} // namespace ftlbench
