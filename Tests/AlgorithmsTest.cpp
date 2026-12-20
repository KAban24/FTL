// Correctness tests for FTL algorithms, vectorization helpers and entry macros.
// Тесты корректности алгоритмов FTL, хелперов векторизации и entry-макросов.

#include "algorithms.hpp"
#include "entry.hpp"
#include "vectorize.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <numeric>
#include <vector>

namespace {

int gChecks = 0;

#define CHECK(condition)                                                        \
    do {                                                                        \
        ++gChecks;                                                              \
        if (!(condition)) {                                                     \
            std::fprintf(stderr, "CHECK failed %s:%d: %s\n", __FILE__, __LINE__, \
                         #condition);                                           \
            std::abort();                                                       \
        }                                                                       \
    } while (false)

std::uint32_t NextRandom(std::uint32_t& state) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

enum class Pattern {
    Sorted,
    Reverse,
    Duplicates,
    AllEqual,
    FewUnique,
    Random,
};

std::vector<int> MakeData(std::size_t size, Pattern pattern, std::uint32_t seed) {
    std::vector<int> data(size);
    std::uint32_t state = seed == 0 ? 1u : seed;
    switch (pattern) {
    case Pattern::Sorted:
        for (std::size_t i = 0; i < size; ++i) {
            data[i] = static_cast<int>(i);
        }
        break;
    case Pattern::Reverse:
        for (std::size_t i = 0; i < size; ++i) {
            data[i] = static_cast<int>(size - i);
        }
        break;
    case Pattern::Duplicates:
        for (std::size_t i = 0; i < size; ++i) {
            data[i] = static_cast<int>((i % 5) * 3);
        }
        break;
    case Pattern::AllEqual:
        for (std::size_t i = 0; i < size; ++i) {
            data[i] = 42;
        }
        break;
    case Pattern::FewUnique:
        for (std::size_t i = 0; i < size; ++i) {
            data[i] = static_cast<int>(NextRandom(state) % 7) - 3;
        }
        break;
    case Pattern::Random:
        for (std::size_t i = 0; i < size; ++i) {
            data[i] = static_cast<int>(NextRandom(state) % 100000) - 50000;
        }
        break;
    }
    return data;
}

const std::size_t kSizes[] = {0, 1, 2, 3, 4, 15, 16, 17, 31, 33, 100, 257, 1000};
const Pattern kPatterns[] = {Pattern::Sorted,     Pattern::Reverse,
                             Pattern::Duplicates, Pattern::AllEqual,
                             Pattern::FewUnique,  Pattern::Random};

struct Greater {
    bool operator()(int a, int b) const { return a > b; }
};

template <typename SortDefault, typename SortCompare>
void CheckSorting(const char* name, SortDefault sortDefault, SortCompare sortCompare) {
    std::uint32_t seed = 0x12345678u;
    for (Pattern pattern : kPatterns) {
        for (std::size_t size : kSizes) {
            const std::vector<int> original = MakeData(size, pattern, seed);
            seed += 7919u;

            std::vector<int> expected = original;
            std::sort(expected.begin(), expected.end());
            std::vector<int> actual = original;
            sortDefault(actual.data(), actual.size());
            if (actual != expected) {
                std::fprintf(stderr, "sort mismatch %s size=%zu pattern=%d\n", name,
                             size, static_cast<int>(pattern));
                CHECK(false);
            }

            std::vector<int> expectedDesc = original;
            std::sort(expectedDesc.begin(), expectedDesc.end(), Greater{});
            std::vector<int> actualDesc = original;
            sortCompare(actualDesc.data(), actualDesc.size(), Greater{});
            if (actualDesc != expectedDesc) {
                std::fprintf(stderr, "sort desc mismatch %s size=%zu pattern=%d\n",
                             name, size, static_cast<int>(pattern));
                CHECK(false);
            }
        }
    }
}

void TestSorting() {
    CheckSorting(
        "Sort",
        [](int* data, std::size_t count) { ftl::Sort(data, count); },
        [](int* data, std::size_t count, Greater cmp) {
            ftl::Sort(data, count, cmp);
        });
    CheckSorting(
        "IntroSort",
        [](int* data, std::size_t count) { ftl::IntroSort(data, count); },
        [](int* data, std::size_t count, Greater cmp) {
            ftl::IntroSort(data, count, cmp);
        });
    CheckSorting(
        "QuickSort",
        [](int* data, std::size_t count) { ftl::QuickSort(data, count); },
        [](int* data, std::size_t count, Greater cmp) {
            ftl::QuickSort(data, count, cmp);
        });
    CheckSorting(
        "HeapSort",
        [](int* data, std::size_t count) { ftl::HeapSort(data, count); },
        [](int* data, std::size_t count, Greater cmp) {
            ftl::HeapSort(data, count, cmp);
        });
    CheckSorting(
        "InsertionSort",
        [](int* data, std::size_t count) { ftl::InsertionSort(data, count); },
        [](int* data, std::size_t count, Greater cmp) {
            ftl::InsertionSort(data, count, cmp);
        });
    CheckSorting(
        "StableSortScratch",
        [](int* data, std::size_t count) {
            std::vector<int> scratch(count);
            ftl::StableSort(data, count, scratch.data(), scratch.size());
        },
        [](int* data, std::size_t count, Greater cmp) {
            std::vector<int> scratch(count);
            ftl::StableSort(data, count, scratch.data(), scratch.size(), cmp);
        });
    CheckSorting(
        "StableSortInPlace",
        [](int* data, std::size_t count) { ftl::StableSort(data, count); },
        [](int* data, std::size_t count, Greater cmp) {
            ftl::StableSort(data, count, cmp);
        });

    // Stable sort must preserve relative order of equal keys.
    struct Item {
        int key;
        int order;
    };
    std::uint32_t state = 0xabcdef01u;
    for (std::size_t size = 0; size <= 300; size += 17) {
        std::vector<Item> items(size);
        for (std::size_t i = 0; i < size; ++i) {
            items[i] = Item{static_cast<int>(NextRandom(state) % 11), static_cast<int>(i)};
        }
        std::vector<Item> expected = items;
        std::stable_sort(expected.begin(), expected.end(),
                         [](const Item& a, const Item& b) { return a.key < b.key; });
        std::vector<Item> scratch(size);
        std::vector<Item> actual = items;
        ftl::StableSort(actual.data(), actual.size(), scratch.data(), scratch.size(),
                        [](const Item& a, const Item& b) { return a.key < b.key; });
        CHECK(actual.size() == expected.size());
        for (std::size_t i = 0; i < actual.size(); ++i) {
            CHECK(actual[i].key == expected[i].key);
            CHECK(actual[i].order == expected[i].order);
        }
    }

    // Scratch fallback: null and undersized scratch remain correct and stable.
    for (std::size_t size : {0u, 1u, 2u, 17u, 33u}) {
        std::vector<Item> items(size);
        for (std::size_t i = 0; i < size; ++i) {
            items[i] = Item{static_cast<int>((i * 5) % 4), static_cast<int>(i)};
        }
        auto compare = [](const Item& a, const Item& b) { return a.key < b.key; };
        std::vector<Item> expected = items;
        std::stable_sort(expected.begin(), expected.end(), compare);
        std::vector<Item> actual = items;
        ftl::StableSort(actual.data(), actual.size(), static_cast<Item*>(nullptr), 0, compare);
        for (std::size_t i = 0; i < size; ++i) {
            CHECK(actual[i].key == expected[i].key);
            CHECK(actual[i].order == expected[i].order);
        }
        std::vector<Item> smallScratch(1);
        actual = items;
        ftl::StableSort(actual.data(), actual.size(), smallScratch.data(),
                        smallScratch.size(), compare);
        for (std::size_t i = 0; i < size; ++i) {
            CHECK(actual[i].key == expected[i].key);
            CHECK(actual[i].order == expected[i].order);
        }
    }

    // Empty / null safety.
    ftl::Sort<int>(nullptr, 0);
    ftl::Sort<int>(nullptr, 0, Greater{});
    ftl::QuickSort<int>(nullptr, 0);
    ftl::HeapSort<int>(nullptr, 0);
    ftl::StableSort<int>(nullptr, 0, nullptr, 0);
    int single = 7;
    ftl::Sort(&single, 1);
    CHECK(single == 7);
}

void TestSelectAndPartialSort() {
    std::uint32_t seed = 0x10203040u;
    for (Pattern pattern : kPatterns) {
        for (std::size_t size : kSizes) {
            const std::vector<int> original = MakeData(size, pattern, seed);
            seed += 104729u;
            if (size == 0) {
                ftl::Select<int>(nullptr, 0, 0);
                ftl::PartialSort<int>(nullptr, 0, 0);
                continue;
            }
            std::vector<int> sorted = original;
            std::sort(sorted.begin(), sorted.end());
            const std::size_t indices[] = {0, size / 2, size - 1};
            for (std::size_t index : indices) {
                std::vector<int> data = original;
                ftl::Select(data.data(), data.size(), index);
                CHECK(data[index] == sorted[index]);
                for (std::size_t i = 0; i < index; ++i) {
                    CHECK(data[i] <= data[index]);
                }
                for (std::size_t i = index + 1; i < size; ++i) {
                    CHECK(data[i] >= data[index]);
                }
            }
            // Out of range select is a no-op.
            std::vector<int> untouched = original;
            ftl::Select(untouched.data(), untouched.size(), size);
            CHECK(untouched == original);

            const std::size_t middles[] = {0, 1, size / 2, size - 1, size, size + 5};
            for (std::size_t middle : middles) {
                std::vector<int> data = original;
                ftl::PartialSort(data.data(), data.size(), middle);
                const std::size_t sortedCount = middle < size ? middle : size;
                for (std::size_t i = 0; i < sortedCount; ++i) {
                    CHECK(data[i] == sorted[i]);
                }
                if (sortedCount < size && sortedCount > 0) {
                    for (std::size_t i = sortedCount; i < size; ++i) {
                        CHECK(data[i] >= data[sortedCount - 1]);
                    }
                }
            }
            std::vector<int> desc = original;
            std::vector<int> descSorted = original;
            std::sort(descSorted.begin(), descSorted.end(), Greater{});
            const std::size_t descMiddle = size / 2;
            ftl::Select(desc.data(), desc.size(), descMiddle, Greater{});
            CHECK(desc[descMiddle] == descSorted[descMiddle]);
            ftl::PartialSort(desc.data(), desc.size(), descMiddle, Greater{});
            for (std::size_t i = 0; i < descMiddle; ++i) {
                CHECK(desc[i] == descSorted[i]);
            }
        }
    }
}

void TestSearchAndMinMax() {
    for (std::size_t size : kSizes) {
        std::vector<int> data = MakeData(size, Pattern::Duplicates, 99u);
        std::sort(data.begin(), data.end());
        for (int value = -3; value <= 16; ++value) {
            const int* lowerRef =
                std::lower_bound(data.data(), data.data() + data.size(), value);
            const int* upperRef =
                std::upper_bound(data.data(), data.data() + data.size(), value);
            const int* lower = ftl::LowerBound(data.data(), data.size(), value);
            const int* upper = ftl::UpperBound(data.data(), data.size(), value);
            CHECK((lower == nullptr && size == 0) ||
                  (lower != nullptr && lower - data.data() == lowerRef - data.data()));
            CHECK((upper == nullptr && size == 0) ||
                  (upper != nullptr && upper - data.data() == upperRef - data.data()));
            const bool refFound =
                std::binary_search(data.data(), data.data() + data.size(), value);
            CHECK(ftl::BinarySearch(data.data(), data.size(), value) == refFound);
            if (size == 0) {
                CHECK(ftl::LowerBound(data.data(), 0, value) == data.data() ||
                      data.data() == nullptr);
            }
        }
        if (size > 0) {
            std::vector<int> desc = data;
            std::sort(desc.begin(), desc.end(), Greater{});
            for (int value = -1; value <= 16; value += 3) {
                const int* lowerRef = std::lower_bound(
                    desc.data(), desc.data() + desc.size(), value, Greater{});
                const int* upperRef = std::upper_bound(
                    desc.data(), desc.data() + desc.size(), value, Greater{});
                const int* lower =
                    ftl::LowerBound(desc.data(), desc.size(), value, Greater{});
                const int* upper =
                    ftl::UpperBound(desc.data(), desc.size(), value, Greater{});
                CHECK(lower - desc.data() == lowerRef - desc.data());
                CHECK(upper - desc.data() == upperRef - desc.data());
                CHECK(ftl::BinarySearch(desc.data(), desc.size(), value, Greater{}) ==
                      std::binary_search(desc.data(), desc.data() + desc.size(), value,
                                         Greater{}));
            }
            const int* minRef =
                std::min_element(data.data(), data.data() + data.size());
            const int* maxRef =
                std::max_element(data.data(), data.data() + data.size());
            int* minimum = ftl::MinElement(data.data(), data.size());
            int* maximum = ftl::MaxElement(data.data(), data.size());
            CHECK(minimum == minRef);
            CHECK(maximum == maxRef);
            ftl::MinMaxResult<int> both = ftl::MinMaxElement(data.data(), data.size());
            CHECK(both.min == minRef);
            CHECK(both.max == maxRef);
            ftl::MinMaxResult<int> bothDesc =
                ftl::MinMaxElement(data.data(), data.size(), Greater{});
            CHECK(*bothDesc.min == *maximum);
            CHECK(*bothDesc.max == *minimum);
        }
    }
    const int* nullMin = ftl::MinElement<int>(nullptr, 0);
    const int* nullMax = ftl::MaxElement<int>(nullptr, 0);
    ftl::MinMaxResult<int> nullBoth = ftl::MinMaxElement<int>(nullptr, 0);
    CHECK(nullMin == nullptr);
    CHECK(nullMax == nullptr);
    CHECK(nullBoth.min == nullptr && nullBoth.max == nullptr);
    CHECK(ftl::LowerBound(static_cast<const int*>(nullptr), 0, 1) == nullptr);
    CHECK(ftl::UpperBound(static_cast<const int*>(nullptr), 0, 1) == nullptr);
    CHECK(!ftl::BinarySearch(static_cast<const int*>(nullptr), 0, 1));
}

void TestFindCountAndMutation() {
    const int data[] = {4, 1, 4, 2, 4, 3};
    constexpr std::size_t n = sizeof(data) / sizeof(data[0]);
    CHECK(ftl::Find(data, n, 2) == data + 3);
    CHECK(ftl::Find(data, n, 99) == nullptr);
    CHECK(ftl::FindIf(data, n, [](int value) { return value > 3; }) == data);
    CHECK(ftl::Count(data, n, 4) == 3);
    CHECK(ftl::CountIf(data, n, [](int value) { return value % 2 == 0; }) == 4);
    CHECK(ftl::Count<int>(nullptr, 0, 1) == 0);
    CHECK(ftl::CountIf<int>(nullptr, 0, [](int) { return true; }) == 0);
    CHECK(ftl::Find<int>(nullptr, 0, 1) == nullptr);

    const std::size_t sizes[] = {0, 1, 2, 5, 17, 100};
    for (std::size_t size : sizes) {
        std::vector<int> original = MakeData(size, Pattern::Random, 555u + static_cast<std::uint32_t>(size));
        std::vector<int> reversed = original;
        std::reverse(reversed.begin(), reversed.end());
        ftl::Reverse(original.data(), original.size());
        CHECK(original == reversed);

        for (std::size_t shift : {std::size_t{0}, std::size_t{1}, std::size_t{2},
                                  size / 2, size, size + 3}) {
            std::vector<int> actual = MakeData(size, Pattern::FewUnique, 777u);
            std::vector<int> expected = actual;
            auto refFirst = std::rotate(expected.begin(), expected.begin() + (size == 0 ? 0 : static_cast<std::ptrdiff_t>(shift % size)), expected.end());
            (void)refFirst;
            int* ret = ftl::Rotate(actual.data(), actual.size(), shift);
            CHECK(actual == expected);
            if (size > 0) {
                CHECK(ret == actual.data() + (shift % size));
            }
        }

        std::vector<int> filled(size, 0);
        ftl::Fill(filled.data(), filled.size(), 9);
        CHECK(std::all_of(filled.begin(), filled.end(), [](int v) { return v == 9; }));

        std::vector<int> source(size);
        for (std::size_t i = 0; i < size; ++i) {
            source[i] = static_cast<int>(i * 3);
        }
        std::vector<int> copied(size, -1);
        int* copyEnd = ftl::Copy(source.data(), copied.data(), size);
        CHECK(copied == source);
        if (size > 0) {
            CHECK(copyEnd == copied.data() + size);
        }
        std::vector<int> moved(size, -1);
        int* moveEnd = ftl::Move(source.data(), moved.data(), size);
        CHECK(moved == source);
        if (size > 0) {
            CHECK(moveEnd == moved.data() + size);
        }
        CHECK(ftl::Equal(source.data(), copied.data(), size));
        CHECK(ftl::Equal(moved.data(), copied.data(), size));
        CHECK(ftl::Equal(moved.data(), copied.data(), size,
                         [](int a, int b) { return a == b; }));
    }
    CHECK(ftl::Equal<int>(nullptr, nullptr, 0));
    CHECK(!ftl::Equal<int>(nullptr, nullptr, 1));

    // Unique default and predicate.
    {
        std::vector<int> uniqueData = {1, 1, 2, 2, 2, 3, 1, 1, 4};
        std::vector<int> ref = uniqueData;
        auto refEnd = std::unique(ref.begin(), ref.end());
        const std::size_t count = ftl::Unique(uniqueData.data(), uniqueData.size());
        CHECK(count == static_cast<std::size_t>(refEnd - ref.begin()));
        for (std::size_t i = 0; i < count; ++i) {
            CHECK(uniqueData[i] == ref[i]);
        }
    }
    {
        std::vector<int> uniqueData = {1, 3, 5, 2, 4, 9, 10, 12};
        const std::size_t count = ftl::Unique(
            uniqueData.data(), uniqueData.size(), [](int a, int b) { return (a % 3) == (b % 3); });
        const std::vector<int> expected = {1, 3, 5, 4, 9, 10, 12};
        CHECK(count == expected.size());
        for (std::size_t i = 0; i < count; ++i) {
            CHECK(uniqueData[i] == expected[i]);
        }
    }
    CHECK(ftl::Unique<int>(nullptr, 0) == 0);
    ftl::Reverse<int>(nullptr, 0);
    CHECK(ftl::Rotate<int>(nullptr, 0, 3) == nullptr);
    ftl::Fill<int>(nullptr, 0, 1);
    CHECK(ftl::Copy<int>(nullptr, nullptr, 0) == nullptr);
    CHECK(ftl::Move<int>(nullptr, nullptr, 0) == nullptr);
    int foreachSeen = 0;
    ftl::ForEach<int>(nullptr, 0, [&foreachSeen](int) { ++foreachSeen; });
    CHECK(foreachSeen == 0);

    // Higher-order helpers.
    const std::vector<int> values = {1, 2, 3, 4, 5};
    int sum = 0;
    ftl::ForEach(values.data(), values.size(), [&sum](int value) { sum += value; });
    CHECK(sum == 15);
    std::vector<int> transformed(values.size());
    int* transformEnd =
        ftl::Transform(values.data(), values.size(), transformed.data(),
                       [](int value) { return value * value; });
    CHECK(transformEnd == transformed.data() + transformed.size());
    CHECK(transformed == std::vector<int>({1, 4, 9, 16, 25}));
    CHECK(ftl::Accumulate(values.data(), values.size(), 0) == 15);
    CHECK(ftl::Reduce(values.data(), values.size(), 1,
                      [](int acc, int value) { return acc * value; }) == 120);
    CHECK((ftl::Accumulate<int, int>(nullptr, 0, 7) == 7));
    CHECK((ftl::Reduce<int, int>(nullptr, 0, 8,
                                 [](int acc, int value) { return acc + value; }) == 8));
    ftl::Transform<int, int>(nullptr, 0, nullptr,
                             [](int value) { return value; });
}

// Compile-time checks for constexpr availability.
constexpr bool ConstexprAlgorithmsCheck() {
    int data[6] = {5, 1, 4, 2, 4, 3};
    ftl::Sort(data, 6);
    if (data[0] != 1 || data[1] != 2 || data[5] != 5) {
        return false;
    }
    if (!ftl::BinarySearch(data, 6, 4) || ftl::BinarySearch(data, 6, 9)) {
        return false;
    }
    const int* lower = ftl::LowerBound(data, 6, 4);
    if (lower - data != 3) {
        return false;
    }
    int single[5] = {1, 2, 3, 4, 5};
    ftl::Reverse(single, 5);
    if (single[0] != 5 || single[4] != 1) {
        return false;
    }
    int* rotated = ftl::Rotate(single, 5, 2);
    if (rotated != single + 2 || single[0] != 3 || single[4] != 4) {
        return false;
    }
    return true;
}
static_assert(ConstexprAlgorithmsCheck(), "algorithms must work in constexpr");

// ---------------------------------------------------------------------------
// Forced vectorization zone and helpers / зона векторизации и хелперы
// ---------------------------------------------------------------------------

FTL_VECTORIZE_ZONE_BEGIN

FTL_TARGET_AVX2
static std::int32_t VectorizedSumAvx2(const std::int32_t* FTL_RESTRICT data,
                                      std::size_t count) noexcept {
    const std::int32_t* aligned = FTL_ASSUME_ALIGNED(data, 32);
    std::int32_t sum = 0;
    FTL_VECTORIZE_LOOP_BEGIN
    for (std::size_t i = 0; i < count; ++i) {
        sum += aligned[i];
    }
    FTL_VECTORIZE_LOOP_END
    return sum;
}

FTL_TARGET_AVX2
static std::int32_t VectorizedDotAvx2(const std::int32_t* FTL_RESTRICT a,
                                      const std::int32_t* FTL_RESTRICT b,
                                      std::size_t count) noexcept {
    const std::int32_t* pa = FTL_ASSUME_ALIGNED(a, 32);
    const std::int32_t* pb = FTL_ASSUME_ALIGNED(b, 32);
    std::int32_t sum = 0;
    FTL_VECTORIZE_LOOP_BEGIN
    for (std::size_t i = 0; i < count; ++i) {
        sum += pa[i] * pb[i];
    }
    FTL_VECTORIZE_LOOP_END
    return sum;
}

FTL_TARGET_SCALAR
static std::int32_t ScalarSum(const std::int32_t* data, std::size_t count) noexcept {
    std::int32_t sum = 0;
    FTL_VECTORIZE_LOOP_BEGIN
    for (std::size_t i = 0; i < count; ++i) {
        sum += data[i];
    }
    FTL_VECTORIZE_LOOP_END
    return sum;
}

FTL_TARGET_SCALAR
static std::int32_t ScalarDot(const std::int32_t* a, const std::int32_t* b,
                              std::size_t count) noexcept {
    std::int32_t sum = 0;
    FTL_VECTORIZE_LOOP_BEGIN
    for (std::size_t i = 0; i < count; ++i) {
        sum += a[i] * b[i];
    }
    FTL_VECTORIZE_LOOP_END
    return sum;
}

FTL_VECTORIZE_ZONE_END

static FTL_FORCE_INLINE int BranchHintSample(int value) noexcept {
    if (FTL_LIKELY(value > 0)) {
        return 1;
    }
    if (FTL_UNLIKELY(value < 0)) {
        return -1;
    }
    return 0;
}

bool CpuHasAvx2() {
#if (defined(__x86_64__) || defined(__i386__)) && \
    (defined(__GNUC__) || defined(__clang__))
    __builtin_cpu_init();
    return __builtin_cpu_supports("avx2") != 0;
#else
    return false;
#endif
}

void TestVectorize() {
    alignas(32) std::int32_t a[256];
    alignas(32) std::int32_t b[256];
    for (std::size_t i = 0; i < 256; ++i) {
        a[i] = static_cast<std::int32_t>(i % 11) - 5;
        b[i] = static_cast<std::int32_t>((i * 3) % 13) - 6;
    }
    const bool hasAvx2 = CpuHasAvx2();
    for (std::size_t count : {std::size_t{0}, std::size_t{1}, std::size_t{7},
                              std::size_t{8}, std::size_t{16}, std::size_t{17},
                              std::size_t{64}, std::size_t{256}}) {
        std::int32_t refSum = 0;
        std::int32_t refDot = 0;
        for (std::size_t i = 0; i < count; ++i) {
            refSum += a[i];
            refDot += a[i] * b[i];
        }
        CHECK(ScalarSum(a, count) == refSum);
        CHECK(ScalarDot(a, b, count) == refDot);
        if (hasAvx2) {
            CHECK(VectorizedSumAvx2(a, count) == refSum);
            CHECK(VectorizedDotAvx2(a, b, count) == refDot);
        }
        CHECK(FTL_ASSUME_ALIGNED(a, 32) == a);
    }
    CHECK(BranchHintSample(5) == 1);
    CHECK(BranchHintSample(-5) == -1);
    CHECK(BranchHintSample(0) == 0);

    // Also test unaligned series and non-AVX2 fallback path.
    std::vector<std::int32_t> plain(257);
    for (std::size_t i = 0; i < plain.size(); ++i) {
        plain[i] = static_cast<std::int32_t>(i % 17) - 8;
    }
    std::int32_t ref = 0;
    for (std::int32_t value : plain) {
        ref += value;
    }
    CHECK(ScalarSum(plain.data(), plain.size()) == ref);
}

struct MoveOnlyItem {
    int key = 0;
    int order = 0;

    MoveOnlyItem() = default;
    MoveOnlyItem(int keyValue, int orderValue) noexcept : key(keyValue), order(orderValue) {}
    MoveOnlyItem(const MoveOnlyItem&) = delete;
    MoveOnlyItem& operator=(const MoveOnlyItem&) = delete;
    MoveOnlyItem(MoveOnlyItem&& other) noexcept : key(other.key), order(other.order) {
        other.key = -1;
        other.order = -1;
    }
    MoveOnlyItem& operator=(MoveOnlyItem&& other) noexcept {
        if (this != &other) {
            key = other.key;
            order = other.order;
            other.key = -1;
            other.order = -1;
        }
        return *this;
    }
    friend bool operator<(const MoveOnlyItem& a, const MoveOnlyItem& b) {
        return a.key < b.key;
    }
};

struct MoveOnlyGreater {
    bool operator()(const MoveOnlyItem& a, const MoveOnlyItem& b) const {
        return a.key > b.key;
    }
};

std::vector<MoveOnlyItem> MakeMoveOnlyData(std::size_t size, Pattern pattern,
                                           std::uint32_t seed) {
    const std::vector<int> values = MakeData(size, pattern, seed);
    std::vector<MoveOnlyItem> result;
    result.reserve(size);
    for (std::size_t i = 0; i < size; ++i) {
        result.emplace_back(values[i], static_cast<int>(i));
    }
    return result;
}

std::vector<int> ExtractKeys(const std::vector<MoveOnlyItem>& items) {
    std::vector<int> keys;
    keys.reserve(items.size());
    for (const MoveOnlyItem& item : items) {
        keys.push_back(item.key);
    }
    return keys;
}

template <typename SortFn>
void CheckMoveOnlySorting(const char* name, SortFn sortFn) {
    const std::size_t sizes[] = {0, 1, 2, 17, 33, 100, 257};
    std::uint32_t seed = 0x2468ace0u;
    for (Pattern pattern : kPatterns) {
        for (std::size_t size : sizes) {
            const std::uint32_t currentSeed = seed;
            seed += 7919u;
            std::vector<MoveOnlyItem> data = MakeMoveOnlyData(size, pattern, currentSeed);
            std::vector<int> expected = MakeData(size, pattern, currentSeed);
            std::sort(expected.begin(), expected.end());
            sortFn(data, false);
            if (ExtractKeys(data) != expected) {
                std::fprintf(stderr, "move-only sort mismatch %s size=%zu pattern=%d\n",
                             name, size, static_cast<int>(pattern));
                CHECK(false);
            }

            std::vector<MoveOnlyItem> desc = MakeMoveOnlyData(size, pattern, currentSeed);
            std::vector<int> expectedDesc = MakeData(size, pattern, currentSeed);
            std::sort(expectedDesc.begin(), expectedDesc.end(),
                      [](int a, int b) { return a > b; });
            sortFn(desc, true);
            if (ExtractKeys(desc) != expectedDesc) {
                std::fprintf(stderr, "move-only sort desc mismatch %s size=%zu pattern=%d\n",
                             name, size, static_cast<int>(pattern));
                CHECK(false);
            }
        }
    }
}

void TestMoveOnlyAlgorithms() {
    CheckMoveOnlySorting("MoveOnlySort", [](std::vector<MoveOnlyItem>& data, bool desc) {
        if (desc) {
            ftl::Sort(data.data(), data.size(), MoveOnlyGreater{});
        } else {
            ftl::Sort(data.data(), data.size());
        }
    });
    CheckMoveOnlySorting("MoveOnlyIntroSort", [](std::vector<MoveOnlyItem>& data, bool desc) {
        if (desc) {
            ftl::IntroSort(data.data(), data.size(), MoveOnlyGreater{});
        } else {
            ftl::IntroSort(data.data(), data.size());
        }
    });
    CheckMoveOnlySorting("MoveOnlyQuickSort", [](std::vector<MoveOnlyItem>& data, bool desc) {
        if (desc) {
            ftl::QuickSort(data.data(), data.size(), MoveOnlyGreater{});
        } else {
            ftl::QuickSort(data.data(), data.size());
        }
    });
    CheckMoveOnlySorting("MoveOnlyStableSort",
                         [](std::vector<MoveOnlyItem>& data, bool desc) {
        std::vector<MoveOnlyItem> scratch(data.size());
        if (desc) {
            ftl::StableSort(data.data(), data.size(), scratch.data(), scratch.size(),
                            MoveOnlyGreater{});
        } else {
            ftl::StableSort(data.data(), data.size(), scratch.data(), scratch.size());
        }
    });

    // Stability of move-only StableSort, including null-scratch fallback.
    for (std::size_t size : {33u, 100u, 257u}) {
        std::uint32_t seed = 0x13571357u + static_cast<std::uint32_t>(size);
        std::vector<int> sortedKeys = MakeData(size, Pattern::Duplicates, seed);
        std::sort(sortedKeys.begin(), sortedKeys.end());
        for (bool useScratch : {true, false}) {
            std::vector<MoveOnlyItem> data = MakeMoveOnlyData(size, Pattern::Duplicates, seed);
            std::vector<MoveOnlyItem> scratch(size);
            if (useScratch) {
                ftl::StableSort(data.data(), data.size(), scratch.data(), scratch.size());
            } else {
                ftl::StableSort(data.data(), data.size(),
                                static_cast<MoveOnlyItem*>(nullptr), 0);
            }
            CHECK(ExtractKeys(data) == sortedKeys);
            for (std::size_t i = 1; i < size; ++i) {
                if (data[i - 1].key == data[i].key) {
                    CHECK(data[i - 1].order < data[i].order);
                }
            }
        }
    }

    // Move-only Select with default and custom comparators.
    const std::size_t selectSizes[] = {0, 1, 2, 17, 33, 100, 257};
    std::uint32_t seed = 0xdeadbeefu;
    for (Pattern pattern : kPatterns) {
        for (std::size_t size : selectSizes) {
            const std::uint32_t currentSeed = seed;
            seed += 104729u;
            std::vector<MoveOnlyItem> empty = MakeMoveOnlyData(size, pattern, currentSeed);
            if (size == 0) {
                ftl::Select(empty.data(), empty.size(), 0);
                CHECK(empty.empty());
                continue;
            }
            std::vector<int> sorted = MakeData(size, pattern, currentSeed);
            std::sort(sorted.begin(), sorted.end());
            const std::size_t indices[] = {0, size / 2, size - 1};
            for (std::size_t index : indices) {
                std::vector<MoveOnlyItem> data =
                    MakeMoveOnlyData(size, pattern, currentSeed);
                ftl::Select(data.data(), data.size(), index);
                CHECK(data[index].key == sorted[index]);
                for (std::size_t i = 0; i < index; ++i) {
                    CHECK(data[i].key <= data[index].key);
                }
                for (std::size_t i = index + 1; i < size; ++i) {
                    CHECK(data[i].key >= data[index].key);
                }
            }
            std::vector<int> sortedDesc = MakeData(size, pattern, currentSeed);
            std::sort(sortedDesc.begin(), sortedDesc.end(),
                      [](int a, int b) { return a > b; });
            const std::size_t descIndex = size / 2;
            std::vector<MoveOnlyItem> desc =
                MakeMoveOnlyData(size, pattern, currentSeed);
            ftl::Select(desc.data(), desc.size(), descIndex, MoveOnlyGreater{});
            CHECK(desc[descIndex].key == sortedDesc[descIndex]);
        }
    }
}

// RTOS explicit task macro is usable in a normal translation unit.
bool gRtosTaskRan = false;

int RtosUserMain(int argc, char** argv) {
    (void)argc;
    (void)argv;
    gRtosTaskRan = true;
    return 0;
}

FTL_DEFINE_RTOS_TASK(TestRtosTask, RtosUserMain)

void TestEntryRtos() {
    gRtosTaskRan = false;
    TestRtosTask(nullptr);
    CHECK(gRtosTaskRan);
}

int AlgorithmsTestMain(int argc, char** argv) {
    CHECK(argc >= 1);
    CHECK(argv != nullptr);
    TestSorting();
    TestSelectAndPartialSort();
    TestSearchAndMinMax();
    TestFindCountAndMutation();
    TestVectorize();
    TestMoveOnlyAlgorithms();
    TestEntryRtos();
    std::printf("AlgorithmsTest: %d checks passed\n", gChecks);
    return 0;
}

} // namespace

FTL_DEFINE_MAIN(AlgorithmsTestMain)
