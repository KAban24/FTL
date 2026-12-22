// 3-tier comparative benchmark: junior / standard / optimized for BOTH FTL and STL.
// Includes cross-tier torture matrix: FTL:junior vs STL:optimized, J vs J, S vs S, O vs O.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "core/vector.hpp"
#include "core/hash_map.hpp"
#include "core/string.hpp"
#include "algorithms.hpp"

namespace {

enum class Tier : int { Junior = 0, Standard = 1, Optimized = 2 };

const char* TierName(Tier t) {
    switch (t) {
        case Tier::Junior: return "junior";
        case Tier::Standard: return "standard";
        case Tier::Optimized: return "optimized";
    }
    return "?";
}

struct Result {
    std::uint64_t checksum = 0;
    std::uint64_t ops = 0;
    double elapsedNs = 0.0;
};

using Clock = std::chrono::steady_clock;

inline double NowDiffNs(Clock::time_point a, Clock::time_point b) {
    return std::chrono::duration<double, std::nano>(b - a).count();
}

struct Rng64 {
    std::uint64_t s;
    explicit Rng64(std::uint64_t seed) : s(seed) {}
    std::uint64_t next() {
        std::uint64_t x = s;
        x ^= x >> 12;
        x ^= x << 25;
        x ^= x >> 27;
        s = x;
        return x * 2685821657736338717ULL;
    }
};

inline std::uint64_t Mix(std::uint64_t h, std::uint64_t v) {
    h ^= v + 0x9E3779B97F4A7C15ULL + (h << 6) + (h >> 2);
    return h;
}

struct BenchCase {
    const char* name;
    Result (*ftl[3])();
    Result (*stl[3])();
};

// ---------------- 1. Vector push/scan ----------------
constexpr std::size_t kVecN = 200000;

Result VecFtlJunior() {
    auto t0 = Clock::now();
    ftl::vector<std::uint64_t> v;
    for (std::size_t i = 0; i < kVecN; ++i) {
        const std::uint64_t val = static_cast<std::uint64_t>(i * 3 + 7);
        (void)v.push_back(val);
    }
    std::uint64_t sum = 0;
    for (std::size_t i = 0; i < v.size(); ++i) sum += v[i];
    auto t1 = Clock::now();
    return {sum, kVecN, NowDiffNs(t0, t1)};
}

Result VecFtlStandard() {
    auto t0 = Clock::now();
    ftl::vector<std::uint64_t> v;
    (void)v.reserve(kVecN);
    for (std::size_t i = 0; i < kVecN; ++i) {
        (void)v.push_back(static_cast<std::uint64_t>(i * 3 + 7));
    }
    std::uint64_t sum = 0;
    for (std::uint64_t x : v) sum += x;
    auto t1 = Clock::now();
    return {sum, kVecN, NowDiffNs(t0, t1)};
}

Result VecFtlOptimized() {
    auto t0 = Clock::now();
    ftl::vector<std::uint64_t> v;
    (void)v.resize(kVecN);
    std::uint64_t* __restrict p = v.data();
    for (std::size_t i = 0; i < kVecN; ++i) {
        p[i] = static_cast<std::uint64_t>(i * 3 + 7);
    }
    std::uint64_t sum = 0;
    for (std::size_t i = 0; i < kVecN; ++i) sum += p[i];
    auto t1 = Clock::now();
    return {sum, kVecN, NowDiffNs(t0, t1)};
}

Result VecStlJunior() {
    auto t0 = Clock::now();
    std::vector<std::uint64_t> v;
    for (std::size_t i = 0; i < kVecN; ++i) {
        const std::uint64_t val = static_cast<std::uint64_t>(i * 3 + 7);
        v.push_back(val);
    }
    std::uint64_t sum = 0;
    for (std::size_t i = 0; i < v.size(); ++i) sum += v[i];
    auto t1 = Clock::now();
    return {sum, kVecN, NowDiffNs(t0, t1)};
}

Result VecStlStandard() {
    auto t0 = Clock::now();
    std::vector<std::uint64_t> v;
    v.reserve(kVecN);
    for (std::size_t i = 0; i < kVecN; ++i) {
        v.push_back(static_cast<std::uint64_t>(i * 3 + 7));
    }
    std::uint64_t sum = 0;
    for (std::uint64_t x : v) sum += x;
    auto t1 = Clock::now();
    return {sum, kVecN, NowDiffNs(t0, t1)};
}

Result VecStlOptimized() {
    auto t0 = Clock::now();
    std::vector<std::uint64_t> v(kVecN);
    std::uint64_t* __restrict p = v.data();
    for (std::size_t i = 0; i < kVecN; ++i) {
        p[i] = static_cast<std::uint64_t>(i * 3 + 7);
    }
    std::uint64_t sum = 0;
    for (std::size_t i = 0; i < kVecN; ++i) sum += p[i];
    auto t1 = Clock::now();
    return {sum, kVecN, NowDiffNs(t0, t1)};
}

// ---------------- 2. Nested 2D vector (cache locality showcase!) ----------------
constexpr std::size_t kRows = 512;
constexpr std::size_t kCols = 512;

Result Vec2DFtlJunior() {
    auto t0 = Clock::now();
    ftl::vector<ftl::vector<int>> g;
    for (std::size_t r = 0; r < kRows; ++r) {
        (void)g.push_back();
        for (std::size_t c = 0; c < kCols; ++c) {
            (void)g[r].push_back(static_cast<int>((r * 31 + c * 17) & 0xFFFF));
        }
    }
    std::uint64_t sum = 0;
    for (std::size_t r = 0; r < kRows; ++r) {
        for (std::size_t c = 0; c < kCols; ++c) {
            sum += static_cast<std::uint64_t>(g[r][c]);
        }
    }
    auto t1 = Clock::now();
    return {sum, kRows * kCols, NowDiffNs(t0, t1)};
}

Result Vec2DFtlStandard() {
    auto t0 = Clock::now();
    ftl::vector<ftl::vector<int>> g(kRows, kCols);
    for (std::size_t r = 0; r < kRows; ++r) {
        for (std::size_t c = 0; c < kCols; ++c) {
            g[r][c] = static_cast<int>((r * 31 + c * 17) & 0xFFFF);
        }
    }
    std::uint64_t sum = 0;
    for (std::size_t r = 0; r < kRows; ++r) {
        for (std::size_t c = 0; c < kCols; ++c) {
            sum += static_cast<std::uint64_t>(g(r, c));
        }
    }
    auto t1 = Clock::now();
    return {sum, kRows * kCols, NowDiffNs(t0, t1)};
}

Result Vec2DFtlOptimized() {
    auto t0 = Clock::now();
    ftl::vector<ftl::vector<int>> g(kRows, kCols);
    int* p = g.linearData();
    for (std::size_t r = 0; r < kRows; ++r) {
        int* row = p + r * kCols;
        for (std::size_t c = 0; c < kCols; ++c) {
            row[c] = static_cast<int>((r * 31 + c * 17) & 0xFFFF);
        }
    }
    std::uint64_t sum = 0;
    const std::size_t total = g.linearSize();
    for (std::size_t i = 0; i < total; ++i) {
        sum += static_cast<std::uint64_t>(p[i]);
    }
    auto t1 = Clock::now();
    return {sum, kRows * kCols, NowDiffNs(t0, t1)};
}

Result Vec2DStlJunior() {
    auto t0 = Clock::now();
    std::vector<std::vector<int>> g;
    for (std::size_t r = 0; r < kRows; ++r) {
        g.emplace_back();
        for (std::size_t c = 0; c < kCols; ++c) {
            g[r].push_back(static_cast<int>((r * 31 + c * 17) & 0xFFFF));
        }
    }
    std::uint64_t sum = 0;
    for (std::size_t r = 0; r < kRows; ++r) {
        for (std::size_t c = 0; c < kCols; ++c) {
            sum += static_cast<std::uint64_t>(g[r][c]);
        }
    }
    auto t1 = Clock::now();
    return {sum, kRows * kCols, NowDiffNs(t0, t1)};
}

Result Vec2DStlStandard() {
    auto t0 = Clock::now();
    std::vector<std::vector<int>> g(kRows, std::vector<int>(kCols));
    for (std::size_t r = 0; r < kRows; ++r) {
        for (std::size_t c = 0; c < kCols; ++c) {
            g[r][c] = static_cast<int>((r * 31 + c * 17) & 0xFFFF);
        }
    }
    std::uint64_t sum = 0;
    for (std::size_t r = 0; r < kRows; ++r) {
        const auto& row = g[r];
        for (std::size_t c = 0; c < kCols; ++c) {
            sum += static_cast<std::uint64_t>(row[c]);
        }
    }
    auto t1 = Clock::now();
    return {sum, kRows * kCols, NowDiffNs(t0, t1)};
}

Result Vec2DStlOptimized() {
    auto t0 = Clock::now();
    std::vector<int> g(kRows * kCols);
    int* __restrict p = g.data();
    for (std::size_t r = 0; r < kRows; ++r) {
        int* row = p + r * kCols;
        for (std::size_t c = 0; c < kCols; ++c) {
            row[c] = static_cast<int>((r * 31 + c * 17) & 0xFFFF);
        }
    }
    std::uint64_t sum = 0;
    for (std::size_t i = 0; i < kRows * kCols; ++i) {
        sum += static_cast<std::uint64_t>(p[i]);
    }
    auto t1 = Clock::now();
    return {sum, kRows * kCols, NowDiffNs(t0, t1)};
}

// ---------------- 3. Nested 3D vector ----------------
constexpr std::size_t kD = 32, kY = 64, kX = 64;

Result Vec3DFtlJunior() {
    auto t0 = Clock::now();
    // 3D ftl::vector specialization does not expose 1-arg resize(d) or
    // planeProxy::resize(r), so junior code uses the sized constructor.
    ftl::vector<ftl::vector<ftl::vector<int>>> c(kD, kY, kX);
    for (std::size_t z = 0; z < kD; ++z)
        for (std::size_t y = 0; y < kY; ++y)
            for (std::size_t x = 0; x < kX; ++x)
                c[z][y][x] = static_cast<int>((z * 131 + y * 31 + x) & 0xFFFF);
    std::uint64_t sum = 0;
    for (std::size_t z = 0; z < kD; ++z)
        for (std::size_t y = 0; y < kY; ++y)
            for (std::size_t x = 0; x < kX; ++x)
                sum += static_cast<std::uint64_t>(c[z][y][x]);
    auto t1 = Clock::now();
    return {sum, kD * kY * kX, NowDiffNs(t0, t1)};
}

Result Vec3DFtlStandard() {
    auto t0 = Clock::now();
    ftl::vector<ftl::vector<ftl::vector<int>>> c(kD, kY, kX);
    for (std::size_t z = 0; z < kD; ++z)
        for (std::size_t y = 0; y < kY; ++y)
            for (std::size_t x = 0; x < kX; ++x)
                c(z, y, x) = static_cast<int>((z * 131 + y * 31 + x) & 0xFFFF);
    std::uint64_t sum = 0;
    for (std::size_t z = 0; z < kD; ++z)
        for (std::size_t y = 0; y < kY; ++y)
            for (std::size_t x = 0; x < kX; ++x)
                sum += static_cast<std::uint64_t>(c(z, y, x));
    auto t1 = Clock::now();
    return {sum, kD * kY * kX, NowDiffNs(t0, t1)};
}

Result Vec3DFtlOptimized() {
    auto t0 = Clock::now();
    ftl::vector<ftl::vector<ftl::vector<int>>> c(kD, kY, kX);
    int* p = c.linearData();
    for (std::size_t z = 0; z < kD; ++z)
        for (std::size_t y = 0; y < kY; ++y) {
            int* row = p + (z * kY + y) * kX;
            for (std::size_t x = 0; x < kX; ++x)
                row[x] = static_cast<int>((z * 131 + y * 31 + x) & 0xFFFF);
        }
    std::uint64_t sum = 0;
    for (std::size_t i = 0; i < kD * kY * kX; ++i)
        sum += static_cast<std::uint64_t>(p[i]);
    auto t1 = Clock::now();
    return {sum, kD * kY * kX, NowDiffNs(t0, t1)};
}

Result Vec3DStlJunior() {
    auto t0 = Clock::now();
    std::vector<std::vector<std::vector<int>>> c;
    c.resize(kD);
    for (std::size_t z = 0; z < kD; ++z) {
        c[z].resize(kY);
        for (std::size_t y = 0; y < kY; ++y) {
            for (std::size_t x = 0; x < kX; ++x) {
                c[z][y].push_back(static_cast<int>((z * 131 + y * 31 + x) & 0xFFFF));
            }
        }
    }
    std::uint64_t sum = 0;
    for (std::size_t z = 0; z < kD; ++z)
        for (std::size_t y = 0; y < kY; ++y)
            for (std::size_t x = 0; x < kX; ++x)
                sum += static_cast<std::uint64_t>(c[z][y][x]);
    auto t1 = Clock::now();
    return {sum, kD * kY * kX, NowDiffNs(t0, t1)};
}

Result Vec3DStlStandard() {
    auto t0 = Clock::now();
    std::vector<std::vector<std::vector<int>>> c(
        kD, std::vector<std::vector<int>>(kY, std::vector<int>(kX)));
    for (std::size_t z = 0; z < kD; ++z)
        for (std::size_t y = 0; y < kY; ++y)
            for (std::size_t x = 0; x < kX; ++x)
                c[z][y][x] = static_cast<int>((z * 131 + y * 31 + x) & 0xFFFF);
    std::uint64_t sum = 0;
    for (std::size_t z = 0; z < kD; ++z)
        for (std::size_t y = 0; y < kY; ++y)
            for (std::size_t x = 0; x < kX; ++x)
                sum += static_cast<std::uint64_t>(c[z][y][x]);
    auto t1 = Clock::now();
    return {sum, kD * kY * kX, NowDiffNs(t0, t1)};
}

Result Vec3DStlOptimized() {
    auto t0 = Clock::now();
    std::vector<int> c(kD * kY * kX);
    int* __restrict p = c.data();
    for (std::size_t z = 0; z < kD; ++z)
        for (std::size_t y = 0; y < kY; ++y) {
            int* row = p + (z * kY + y) * kX;
            for (std::size_t x = 0; x < kX; ++x)
                row[x] = static_cast<int>((z * 131 + y * 31 + x) & 0xFFFF);
        }
    std::uint64_t sum = 0;
    for (std::size_t i = 0; i < kD * kY * kX; ++i)
        sum += static_cast<std::uint64_t>(p[i]);
    auto t1 = Clock::now();
    return {sum, kD * kY * kX, NowDiffNs(t0, t1)};
}

// ---------------- 4. HashMap insert/find/erase churn ----------------
constexpr std::size_t kMapOps = 200000;
constexpr std::uint64_t kMapSpace = 32768;

struct FastU64Hash {
    std::size_t operator()(std::uint64_t k) const noexcept {
        k ^= k >> 33;
        k *= 0xff51afd7ed558ccdULL;
        k ^= k >> 33;
        return static_cast<std::size_t>(k);
    }
};

Result MapFtlJunior() {
    Rng64 rng(0x12345678ULL);
    auto t0 = Clock::now();
    ftl::hashMap<std::uint64_t, std::uint64_t> m;
    std::uint64_t cs = 0;
    for (std::size_t i = 0; i < kMapOps; ++i) {
        const std::uint64_t k = rng.next() & (kMapSpace - 1);
        const std::uint64_t op = rng.next() & 3ULL;
        if (op == 0) {
            (void)m.insert(k, k ^ i);
        } else if (op == 1) {
            (void)m.erase(k);
        } else {
            if (const auto* v = m.find(k)) cs = Mix(cs, *v);
        }
    }
    cs = Mix(cs, m.size());
    auto t1 = Clock::now();
    return {cs, kMapOps, NowDiffNs(t0, t1)};
}

Result MapFtlStandard() {
    Rng64 rng(0x12345678ULL);
    auto t0 = Clock::now();
    ftl::hashMap<std::uint64_t, std::uint64_t> m;
    (void)m.reserve(kMapSpace);
    std::uint64_t cs = 0;
    for (std::size_t i = 0; i < kMapOps; ++i) {
        const std::uint64_t k = rng.next() & (kMapSpace - 1);
        const std::uint64_t op = rng.next() & 3ULL;
        if (op == 0) {
            (void)m.insert(k, k ^ i);
        } else if (op == 1) {
            (void)m.erase(k);
        } else {
            if (const auto* v = m.find(k)) cs = Mix(cs, *v);
        }
    }
    cs = Mix(cs, m.size());
    auto t1 = Clock::now();
    return {cs, kMapOps, NowDiffNs(t0, t1)};
}

Result MapFtlOptimized() {
    Rng64 rng(0x12345678ULL);
    auto t0 = Clock::now();
    ftl::hashMap<std::uint64_t, std::uint64_t> m;
    (void)m.reserve(kMapSpace * 2);
    std::uint64_t cs = 0;
    for (std::size_t i = 0; i < kMapOps; ++i) {
        const std::uint64_t k = rng.next() & (kMapSpace - 1);
        const std::uint64_t op = rng.next() & 3ULL;
        if (op == 0) {
            (void)m.insert(k, k ^ i);
        } else if (op == 1) {
            (void)m.erase(k);
        } else {
            if (const auto* v = m.find(k)) cs = Mix(cs, *v);
        }
    }
    cs = Mix(cs, m.size());
    auto t1 = Clock::now();
    return {cs, kMapOps, NowDiffNs(t0, t1)};
}

Result MapStlJunior() {
    Rng64 rng(0x12345678ULL);
    auto t0 = Clock::now();
    std::unordered_map<std::uint64_t, std::uint64_t> m;
    std::uint64_t cs = 0;
    for (std::size_t i = 0; i < kMapOps; ++i) {
        const std::uint64_t k = rng.next() & (kMapSpace - 1);
        const std::uint64_t op = rng.next() & 3ULL;
        if (op == 0) {
            m[k] = k ^ i;
        } else if (op == 1) {
            m.erase(k);
        } else {
            auto it = m.find(k);
            if (it != m.end()) cs = Mix(cs, it->second);
        }
    }
    cs = Mix(cs, m.size());
    auto t1 = Clock::now();
    return {cs, kMapOps, NowDiffNs(t0, t1)};
}

Result MapStlStandard() {
    Rng64 rng(0x12345678ULL);
    auto t0 = Clock::now();
    std::unordered_map<std::uint64_t, std::uint64_t> m;
    m.reserve(kMapSpace);
    std::uint64_t cs = 0;
    for (std::size_t i = 0; i < kMapOps; ++i) {
        const std::uint64_t k = rng.next() & (kMapSpace - 1);
        const std::uint64_t op = rng.next() & 3ULL;
        if (op == 0) {
            m.insert_or_assign(k, k ^ i);
        } else if (op == 1) {
            m.erase(k);
        } else {
            auto it = m.find(k);
            if (it != m.end()) cs = Mix(cs, it->second);
        }
    }
    cs = Mix(cs, m.size());
    auto t1 = Clock::now();
    return {cs, kMapOps, NowDiffNs(t0, t1)};
}

Result MapStlOptimized() {
    Rng64 rng(0x12345678ULL);
    auto t0 = Clock::now();
    std::unordered_map<std::uint64_t, std::uint64_t, FastU64Hash> m;
    m.max_load_factor(0.5f);
    m.reserve(kMapSpace);
    std::uint64_t cs = 0;
    for (std::size_t i = 0; i < kMapOps; ++i) {
        const std::uint64_t k = rng.next() & (kMapSpace - 1);
        const std::uint64_t op = rng.next() & 3ULL;
        if (op == 0) {
            m.insert_or_assign(k, k ^ i);
        } else if (op == 1) {
            m.erase(k);
        } else {
            auto it = m.find(k);
            if (it != m.end()) cs = Mix(cs, it->second);
        }
    }
    cs = Mix(cs, m.size());
    auto t1 = Clock::now();
    return {cs, kMapOps, NowDiffNs(t0, t1)};
}

// ---------------- 5. Sort (integral 200k) ----------------
constexpr std::size_t kSortN = 200000;

std::vector<std::uint64_t> MakeSortPattern() {
    std::vector<std::uint64_t> v(kSortN);
    Rng64 rng(0xCAFEBABEULL);
    for (std::size_t i = 0; i < kSortN; ++i) v[i] = rng.next();
    return v;
}

const std::vector<std::uint64_t>& SortPattern() {
    static const std::vector<std::uint64_t> pat = MakeSortPattern();
    return pat;
}

Result SortFtlJunior() {
    const auto& pat = SortPattern();
    auto t0 = Clock::now();
    ftl::vector<std::uint64_t> v;
    for (std::uint64_t x : pat) (void)v.push_back(x);
    ftl::IntroSort(v.data(), v.size());
    auto t1 = Clock::now();
    return {Mix(v[0], v[kSortN / 2] ^ v[kSortN - 1]), kSortN, NowDiffNs(t0, t1)};
}

Result SortFtlStandard() {
    const auto& pat = SortPattern();
    auto t0 = Clock::now();
    ftl::vector<std::uint64_t> v;
    (void)v.resize(kSortN);
    std::memcpy(v.data(), pat.data(), kSortN * sizeof(std::uint64_t));
    ftl::IntroSort(v.data(), v.size());
    auto t1 = Clock::now();
    return {Mix(v[0], v[kSortN / 2] ^ v[kSortN - 1]), kSortN, NowDiffNs(t0, t1)};
}

Result SortFtlOptimized() {
    const auto& pat = SortPattern();
    auto t0 = Clock::now();
    ftl::vector<std::uint64_t> v;
    (void)v.resize(kSortN);
    std::memcpy(v.data(), pat.data(), kSortN * sizeof(std::uint64_t));
    ftl::vector<std::uint64_t> tmp;
    (void)tmp.resize(kSortN);
    ftl::RadixSortLsd(v.data(), v.size(), tmp.data(), tmp.size());
    auto t1 = Clock::now();
    return {Mix(v[0], v[kSortN / 2] ^ v[kSortN - 1]), kSortN, NowDiffNs(t0, t1)};
}

Result SortStlJunior() {
    const auto& pat = SortPattern();
    auto t0 = Clock::now();
    std::vector<std::uint64_t> v;
    for (std::uint64_t x : pat) v.push_back(x);
    std::sort(v.begin(), v.end());
    auto t1 = Clock::now();
    return {Mix(v[0], v[kSortN / 2] ^ v[kSortN - 1]), kSortN, NowDiffNs(t0, t1)};
}

Result SortStlStandard() {
    const auto& pat = SortPattern();
    auto t0 = Clock::now();
    std::vector<std::uint64_t> v = pat;
    std::sort(v.begin(), v.end());
    auto t1 = Clock::now();
    return {Mix(v[0], v[kSortN / 2] ^ v[kSortN - 1]), kSortN, NowDiffNs(t0, t1)};
}

Result SortStlOptimized() {
    const auto& pat = SortPattern();
    auto t0 = Clock::now();
    std::vector<std::uint64_t> v(kSortN);
    std::memcpy(v.data(), pat.data(), kSortN * sizeof(std::uint64_t));
    // Optimized 8-bit LSD radix sort in pure STL baseline.
    std::vector<std::uint64_t> tmp(kSortN);
    std::uint64_t* src = v.data();
    std::uint64_t* dst = tmp.data();
    for (unsigned shift = 0; shift < 64; shift += 8) {
        std::size_t count[256] = {};
        for (std::size_t i = 0; i < kSortN; ++i) {
            ++count[(src[i] >> shift) & 0xFFu];
        }
        std::size_t sum = 0;
        for (std::size_t b = 0; b < 256; ++b) {
            const std::size_t c = count[b];
            count[b] = sum;
            sum += c;
        }
        for (std::size_t i = 0; i < kSortN; ++i) {
            dst[count[(src[i] >> shift) & 0xFFu]++] = src[i];
        }
        std::swap(src, dst);
    }
    auto t1 = Clock::now();
    return {Mix(v[0], v[kSortN / 2] ^ v[kSortN - 1]), kSortN, NowDiffNs(t0, t1)};
}

// ---------------- 6. String SSO/Heap mix ----------------
constexpr std::size_t kStrOps = 100000;
#if defined(_MSC_VER)
__declspec(noinline) const char* RuntimeNeedle() {
#else
__attribute__((noinline)) const char* RuntimeNeedle() {
#endif
    static const char kNeedle[] = "pay";
    return kNeedle;
}

Result StrFtlJunior() {
    const char* needle = RuntimeNeedle();
    auto t0 = Clock::now();
    std::uint64_t cs = 0;
    for (std::size_t i = 0; i < kStrOps; ++i) {
        ftl::string s("hello_world!");
        (void)s.append("_extra_payload_bytes");
        const std::size_t pos = s.find(needle);
        cs = Mix(cs, pos);
    }
    auto t1 = Clock::now();
    return {cs, kStrOps, NowDiffNs(t0, t1)};
}

Result StrFtlStandard() {
    const char* needle = RuntimeNeedle();
    auto t0 = Clock::now();
    std::uint64_t cs = 0;
    ftl::string s;
    (void)s.reserve(64);
    for (std::size_t i = 0; i < kStrOps; ++i) {
        s.clear();
        (void)s.append("hello_world!_extra_payload_bytes");
        const std::size_t pos = s.find(needle);
        cs = Mix(cs, pos);
    }
    auto t1 = Clock::now();
    return {cs, kStrOps, NowDiffNs(t0, t1)};
}

Result StrFtlOptimized() {
    auto t0 = Clock::now();
    std::uint64_t cs = 0;
    ftl::string s("hello_world!_extra_payload_bytes");
    for (std::size_t i = 0; i < kStrOps; ++i) {
        const std::size_t pos = s.find('p');
        cs = Mix(cs, pos);
    }
    auto t1 = Clock::now();
    return {cs, kStrOps, NowDiffNs(t0, t1)};
}

Result StrStlJunior() {
    const char* needle = RuntimeNeedle();
    auto t0 = Clock::now();
    std::uint64_t cs = 0;
    for (std::size_t i = 0; i < kStrOps; ++i) {
        std::string s("hello_world!");
        s.append("_extra_payload_bytes");
        const std::size_t pos = s.find(needle);
        cs = Mix(cs, pos);
    }
    auto t1 = Clock::now();
    return {cs, kStrOps, NowDiffNs(t0, t1)};
}

Result StrStlStandard() {
    const char* needle = RuntimeNeedle();
    auto t0 = Clock::now();
    std::uint64_t cs = 0;
    std::string s;
    s.reserve(64);
    for (std::size_t i = 0; i < kStrOps; ++i) {
        s.clear();
        s.append("hello_world!_extra_payload_bytes");
        const std::size_t pos = s.find(needle);
        cs = Mix(cs, pos);
    }
    auto t1 = Clock::now();
    return {cs, kStrOps, NowDiffNs(t0, t1)};
}

Result StrStlOptimized() {
    auto t0 = Clock::now();
    std::uint64_t cs = 0;
    std::string s("hello_world!_extra_payload_bytes");
    for (std::size_t i = 0; i < kStrOps; ++i) {
        const void* hit = std::memchr(s.data(), 'p', s.size());
        const std::size_t pos =
            hit ? static_cast<std::size_t>(static_cast<const char*>(hit) - s.data())
                : std::string::npos;
        cs = Mix(cs, pos);
    }
    auto t1 = Clock::now();
    return {cs, kStrOps, NowDiffNs(t0, t1)};
}

const BenchCase kCases[] = {
    {"vector_push_scan",
     {VecFtlJunior, VecFtlStandard, VecFtlOptimized},
     {VecStlJunior, VecStlStandard, VecStlOptimized}},
    {"vector_2d_512x512",
     {Vec2DFtlJunior, Vec2DFtlStandard, Vec2DFtlOptimized},
     {Vec2DStlJunior, Vec2DStlStandard, Vec2DStlOptimized}},
    {"vector_3d_32x64x64",
     {Vec3DFtlJunior, Vec3DFtlStandard, Vec3DFtlOptimized},
     {Vec3DStlJunior, Vec3DStlStandard, Vec3DStlOptimized}},
    {"hashmap_churn_200k",
     {MapFtlJunior, MapFtlStandard, MapFtlOptimized},
     {MapStlJunior, MapStlStandard, MapStlOptimized}},
    {"sort_u64_200k",
     {SortFtlJunior, SortFtlStandard, SortFtlOptimized},
     {SortStlJunior, SortStlStandard, SortStlOptimized}},
    {"string_heap_find",
     {StrFtlJunior, StrFtlStandard, StrFtlOptimized},
     {StrStlJunior, StrStlStandard, StrStlOptimized}},
};

double Median(std::vector<double>& v) {
    std::sort(v.begin(), v.end());
    const std::size_t n = v.size();
    return (n & 1) ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]);
}

void RunPair(const char* label, Tier ftlTier, Tier stlTier, int trials) {
    std::printf("\n=== MATRIX %s (FTL:%s vs STL:%s, trials=%d) ===\n",
                label, TierName(ftlTier), TierName(stlTier), trials);
    double logSum = 0.0;
    std::size_t wins = 0;
    std::size_t count = sizeof(kCases) / sizeof(kCases[0]);
    for (const auto& c : kCases) {
        auto fFn = c.ftl[static_cast<int>(ftlTier)];
        auto sFn = c.stl[static_cast<int>(stlTier)];
        Result wf = fFn();
        Result ws = sFn();
        if (wf.checksum != ws.checksum) {
            std::fprintf(stderr, "CHECKSUM MISMATCH %s [%s]: ftl=0x%llx stl=0x%llx\n",
                         c.name, label,
                         static_cast<unsigned long long>(wf.checksum),
                         static_cast<unsigned long long>(ws.checksum));
            std::exit(1);
        }
        std::vector<double> ft, st;
        ft.reserve(static_cast<std::size_t>(trials));
        st.reserve(static_cast<std::size_t>(trials));
        for (int t = 0; t < trials; ++t) {
            if ((t & 1) == 0) {
                Result rf = fFn();
                Result rs = sFn();
                ft.push_back(rf.elapsedNs / static_cast<double>(rf.ops));
                st.push_back(rs.elapsedNs / static_cast<double>(rs.ops));
            } else {
                Result rs = sFn();
                Result rf = fFn();
                ft.push_back(rf.elapsedNs / static_cast<double>(rf.ops));
                st.push_back(rs.elapsedNs / static_cast<double>(rs.ops));
            }
        }
        const double fm = Median(ft);
        const double sm = Median(st);
        const double spd = sm / fm;
        if (spd >= 1.0) ++wins;
        logSum += std::log(spd > 1e-9 ? spd : 1e-9);
        std::printf("  %-22s  ftl=%8.3f ns/op  stl=%8.3f ns/op  speedup=%6.3fx %s\n",
                    c.name, fm, sm, spd, spd >= 1.0 ? "WIN" : "LOSS");
    }
    const double geo = std::exp(logSum / static_cast<double>(count));
    std::printf("  SUMMARY %s: wins=%zu/%zu geomean=%.3fx\n",
                label, wins, count, geo);
}

} // namespace

int main(int argc, char** argv) {
    int trials = 7;
    if (argc > 1) {
        trials = std::max(3, std::atoi(argv[1]));
    }
    RunPair("J_vs_J", Tier::Junior, Tier::Junior, trials);
    RunPair("S_vs_S", Tier::Standard, Tier::Standard, trials);
    RunPair("O_vs_O", Tier::Optimized, Tier::Optimized, trials);
    RunPair("J_vs_O", Tier::Junior, Tier::Optimized, trials);
    return 0;
}
