#pragma once

// FTL basic algorithms: header-only, freestanding C++20 templates.
// FTL базовые алгоритмы: header-only freestanding шаблоны C++20.
//
// Contracts / контракты:
//   - All range algorithms are pointer + count based and never allocate.
//   - Empty ranges (data == nullptr or count == 0) are valid and no-ops.
//   - Comparators are strict weak orders: compare(a, b) == (a before b).
//   - StableSort uses caller-provided scratch (count elements); if scratch is
//     null or too small it falls back to stable in-place insertion sort.
//   - StableSort scratch must not overlap the input range.
//   - Select places the element that would be at index in sorted order.
//   - PartialSort sorts [0, middle) ascending and leaves all remaining
//     elements >= data[middle - 1].
//   - Все алгоритмы работают по указателю и длине и не выделяют память.
//   - Пустой диапазон (nullptr или count == 0) допустим и ничего не делает.
//   - StableSort требует scratch на count элементов; при нехватке scratch
//     используется стабильная сортировка вставками на месте.

#include "traits.hpp"
#include "memory.hpp"

namespace ftl {

namespace algo_detail {

// sizeof-based size type avoids any standard header dependency.
using SizeType = decltype(sizeof(0));

struct Less {
    template <typename T>
    constexpr bool operator()(const T& a, const T& b) const {
        return a < b;
    }
};

template <typename T>
constexpr void SwapValues(T& a, T& b) {
    T temporary = static_cast<T&&>(a);
    a = static_cast<T&&>(b);
    b = static_cast<T&&>(temporary);
}

template <typename T>
constexpr void SwapIfDistinct(T& a, T& b) {
    if (&a != &b) {
        SwapValues(a, b);
    }
}

template <typename T, typename Compare>
constexpr void InsertionSortRange(T* data, SizeType lo, SizeType hi, Compare& compare) {
    for (SizeType i = lo + 1; i < hi; ++i) {
        T key = static_cast<T&&>(data[i]);
        SizeType j = i;
        while (j > lo && compare(key, data[j - 1])) {
            data[j] = static_cast<T&&>(data[j - 1]);
            --j;
        }
        data[j] = static_cast<T&&>(key);
    }
}

template <typename T, typename Compare>
constexpr void SiftDown(T* data, SizeType lo, SizeType root, SizeType hi, Compare& compare) {
    while (true) {
        SizeType child = lo + (root - lo) * 2 + 1;
        if (child >= hi) {
            return;
        }
        if (child + 1 < hi && compare(data[child], data[child + 1])) {
            ++child;
        }
        if (!compare(data[root], data[child])) {
            return;
        }
        SwapValues(data[root], data[child]);
        root = child;
    }
}

template <typename T, typename Compare>
constexpr void HeapSortRange(T* data, SizeType lo, SizeType hi, Compare& compare) {
    const SizeType count = hi - lo;
    for (SizeType i = count / 2; i > 0; --i) {
        SiftDown(data, lo, lo + i - 1, hi, compare);
    }
    for (SizeType end = hi; end > lo + 1; --end) {
        SwapValues(data[lo], data[end - 1]);
        SiftDown(data, lo, lo, end - 1, compare);
    }
}

constexpr SizeType ComputeDepthLimit(SizeType count) {
    SizeType depth = 0;
    for (SizeType n = count; n > 1; n >>= 1) {
        ++depth;
    }
    return depth * 2;
}

template <typename T, typename Compare>
constexpr SizeType MedianOfThree(T* data, SizeType lo, SizeType hi, Compare& compare) {
    const SizeType mid = lo + (hi - lo) / 2;
    SizeType last = hi - 1;
    if (compare(data[mid], data[lo])) {
        SwapValues(data[mid], data[lo]);
    }
    if (compare(data[last], data[mid])) {
        SwapValues(data[last], data[mid]);
        if (compare(data[mid], data[lo])) {
            SwapValues(data[mid], data[lo]);
        }
    }
    return mid;
}

template <typename T, typename Compare>
constexpr SizeType MedianOfThreeIndex(T* data, SizeType a, SizeType b, SizeType c, Compare& compare) {
    if (compare(data[a], data[b])) {
        if (compare(data[b], data[c])) return b;
        return compare(data[a], data[c]) ? c : a;
    }
    if (compare(data[a], data[c])) return a;
    return compare(data[b], data[c]) ? c : b;
}

// Fast 2-way Hoare partition with Tukey ninther pivot for large ranges.
// Pivot is moved to lo and kept excluded from the inner scan loops.
template <typename T, typename Compare>
constexpr SizeType PartitionHoare(T* data, SizeType lo, SizeType hi, Compare& compare) {
    const SizeType count = hi - lo;
    const SizeType mid = lo + count / 2;
    SizeType pivotIndex;
    if (count >= 128) {
        const SizeType step = count / 8;
        const SizeType m1 = MedianOfThreeIndex(data, lo, lo + step, lo + step * 2, compare);
        const SizeType m2 = MedianOfThreeIndex(data, mid - step, mid, mid + step, compare);
        const SizeType m3 = MedianOfThreeIndex(data, hi - 1 - step * 2, hi - 1 - step, hi - 1, compare);
        pivotIndex = MedianOfThreeIndex(data, m1, m2, m3, compare);
    } else {
        pivotIndex = MedianOfThreeIndex(data, lo, mid, hi - 1, compare);
    }
    if (pivotIndex != lo) {
        SwapValues(data[pivotIndex], data[lo]);
    }
    SizeType i = lo + 1;
    SizeType j = hi - 1;
    while (true) {
        while (i <= j && compare(data[i], data[lo])) {
            ++i;
        }
        while (j > lo && compare(data[lo], data[j])) {
            --j;
        }
        if (i >= j) {
            break;
        }
        SwapValues(data[i], data[j]);
        ++i;
        --j;
    }
    if (j != lo) {
        SwapValues(data[lo], data[j]);
    }
    return j;
}

constexpr SizeType kInsertionThreshold = 16;

template <typename T, typename Compare>
constexpr void IntroSortLoop(T* data, SizeType lo, SizeType hi, Compare& compare,
                             SizeType depthLimit, bool fallbackToHeap) {
    while (hi - lo > kInsertionThreshold) {
        if (fallbackToHeap && depthLimit == 0) {
            HeapSortRange(data, lo, hi, compare);
            return;
        }
        if (depthLimit != 0) {
            --depthLimit;
        }
        const SizeType pivotPos = PartitionHoare(data, lo, hi, compare);
        const SizeType rightLo = pivotPos + 1;
        // Recurse into the smaller side to keep stack depth O(log n).
        if (pivotPos - lo < hi - rightLo) {
            IntroSortLoop(data, lo, pivotPos, compare, depthLimit, fallbackToHeap);
            lo = rightLo;
        } else {
            IntroSortLoop(data, rightLo, hi, compare, depthLimit, fallbackToHeap);
            hi = pivotPos;
        }
    }
}

template <typename T, typename Compare>
constexpr void IntroSortRange(T* data, SizeType lo, SizeType hi, Compare& compare,
                              SizeType depthLimit, bool fallbackToHeap) {
    IntroSortLoop(data, lo, hi, compare, depthLimit, fallbackToHeap);
    if (hi - lo > 1) {
        InsertionSortRange(data, lo, hi, compare);
    }
}

template <typename T, typename Compare>
constexpr void MergeRanges(T* source, T* destination, SizeType left, SizeType mid,
                           SizeType right, Compare& compare) {
    SizeType i = left;
    SizeType j = mid;
    SizeType k = left;
    while (i < mid && j < right) {
        if (compare(source[j], source[i])) {
            destination[k++] = static_cast<T&&>(source[j++]);
        } else {
            destination[k++] = static_cast<T&&>(source[i++]);
        }
    }
    while (i < mid) {
        destination[k++] = static_cast<T&&>(source[i++]);
    }
    while (j < right) {
        destination[k++] = static_cast<T&&>(source[j++]);
    }
}

template <typename T, typename Compare>
constexpr void SelectRange(T* data, SizeType lo, SizeType hi, SizeType index, Compare& compare) {
    SizeType depthLimit = ComputeDepthLimit(hi - lo);
    while (hi - lo > kInsertionThreshold) {
        if (depthLimit == 0) {
            HeapSortRange(data, lo, hi, compare);
            return;
        }
        --depthLimit;
        const SizeType pivotPos = PartitionHoare(data, lo, hi, compare);
        if (index < pivotPos) {
            hi = pivotPos;
        } else if (index > pivotPos) {
            lo = pivotPos + 1;
        } else {
            return;
        }
    }
    InsertionSortRange(data, lo, hi, compare);
}

template <typename T, typename Compare>
constexpr const T* LowerBoundImpl(const T* first, SizeType count, const T& value,
                                  Compare& compare) {
    SizeType lo = 0;
    SizeType hi = count;
    while (lo < hi) {
        const SizeType mid = lo + (hi - lo) / 2;
        if (compare(first[mid], value)) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return first + lo;
}

template <typename T, typename Compare>
constexpr T* LowerBoundImpl(T* first, SizeType count, const T& value, Compare& compare) {
    SizeType lo = 0;
    SizeType hi = count;
    while (lo < hi) {
        const SizeType mid = lo + (hi - lo) / 2;
        if (compare(first[mid], value)) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return first + lo;
}

template <typename T, typename Compare>
constexpr const T* UpperBoundImpl(const T* first, SizeType count, const T& value,
                                  Compare& compare) {
    SizeType lo = 0;
    SizeType hi = count;
    while (lo < hi) {
        const SizeType mid = lo + (hi - lo) / 2;
        if (compare(value, first[mid])) {
            hi = mid;
        } else {
            lo = mid + 1;
        }
    }
    return first + lo;
}

template <typename T, typename Compare>
constexpr T* UpperBoundImpl(T* first, SizeType count, const T& value, Compare& compare) {
    SizeType lo = 0;
    SizeType hi = count;
    while (lo < hi) {
        const SizeType mid = lo + (hi - lo) / 2;
        if (compare(value, first[mid])) {
            hi = mid;
        } else {
            lo = mid + 1;
        }
    }
    return first + lo;
}

// ---------------------------------------------------------------------------
// Integral radix fast path / быстрый путь целочисленной сортировки
// ---------------------------------------------------------------------------

template <SizeType Size>
struct UnsignedKeyBySize;
template <>
struct UnsignedKeyBySize<1> {
    using Type = unsigned char;
};
template <>
struct UnsignedKeyBySize<2> {
    using Type = unsigned short;
};
template <>
struct UnsignedKeyBySize<4> {
    using Type = unsigned int;
};
template <>
struct UnsignedKeyBySize<8> {
    using Type = unsigned long long;
};

template <typename T>
struct RadixKeyTraits {
    using Key = typename UnsignedKeyBySize<sizeof(T)>::Type;
    static constexpr unsigned kWidth = static_cast<unsigned>(sizeof(Key)) * 8u;
    static constexpr Key kSignBit =
        static_cast<Key>(static_cast<Key>(1) << (kWidth - 1u));

    static inline Key Map(T value) {
        Key raw = static_cast<Key>(value);
        if constexpr (ftl::IsSignedV<T>) {
            raw ^= kSignBit;
        }
        return raw;
    }
};

inline unsigned RadixBitLength32(unsigned value) {
#if defined(__GNUC__) || defined(__clang__)
    return value == 0 ? 0u : 32u - static_cast<unsigned>(__builtin_clz(value));
#else
    unsigned bits = 0;
    while (value != 0) {
        value >>= 1;
        ++bits;
    }
    return bits;
#endif
}

inline unsigned RadixBitLength64(unsigned long long value) {
#if defined(__GNUC__) || defined(__clang__)
    return value == 0 ? 0u : 64u - static_cast<unsigned>(__builtin_clzll(value));
#else
    unsigned bits = 0;
    while (value != 0) {
        value >>= 1;
        ++bits;
    }
    return bits;
#endif
}

template <typename Key>
inline unsigned RadixKeyBitLength(Key value) {
    if constexpr (sizeof(Key) <= 4) {
        return RadixBitLength32(static_cast<unsigned>(value));
    } else {
        return RadixBitLength64(static_cast<unsigned long long>(value));
    }
}

template <typename Key>
inline unsigned RadixDigit(Key key, unsigned shift, unsigned mask) {
    return static_cast<unsigned>((key >> shift) & static_cast<Key>(mask));
}

template <typename T>
inline void RadixCompareSwap(T& a, T& b) {
    const T left = a;
    const T right = b;
    const bool ordered = left < right;
    a = ordered ? left : right;
    b = ordered ? right : left;
}

template <typename T>
inline void RadixSortSmall(T* data, SizeType count) {
    switch (count) {
    case 2:
        RadixCompareSwap(data[0], data[1]);
        break;
    case 3:
        RadixCompareSwap(data[0], data[1]);
        RadixCompareSwap(data[1], data[2]);
        RadixCompareSwap(data[0], data[1]);
        break;
    case 4:
        RadixCompareSwap(data[0], data[1]);
        RadixCompareSwap(data[2], data[3]);
        RadixCompareSwap(data[0], data[2]);
        RadixCompareSwap(data[1], data[3]);
        RadixCompareSwap(data[1], data[2]);
        break;
    case 5:
        RadixCompareSwap(data[0], data[1]);
        RadixCompareSwap(data[3], data[4]);
        RadixCompareSwap(data[2], data[4]);
        RadixCompareSwap(data[2], data[3]);
        RadixCompareSwap(data[1], data[4]);
        RadixCompareSwap(data[0], data[3]);
        RadixCompareSwap(data[0], data[2]);
        RadixCompareSwap(data[1], data[3]);
        RadixCompareSwap(data[1], data[2]);
        break;
    case 6:
        RadixCompareSwap(data[1], data[2]);
        RadixCompareSwap(data[4], data[5]);
        RadixCompareSwap(data[0], data[2]);
        RadixCompareSwap(data[3], data[5]);
        RadixCompareSwap(data[0], data[1]);
        RadixCompareSwap(data[3], data[4]);
        RadixCompareSwap(data[2], data[5]);
        RadixCompareSwap(data[0], data[3]);
        RadixCompareSwap(data[1], data[4]);
        RadixCompareSwap(data[2], data[4]);
        RadixCompareSwap(data[1], data[3]);
        RadixCompareSwap(data[2], data[3]);
        break;
    case 7:
        RadixCompareSwap(data[1], data[2]);
        RadixCompareSwap(data[3], data[4]);
        RadixCompareSwap(data[5], data[6]);
        RadixCompareSwap(data[0], data[2]);
        RadixCompareSwap(data[3], data[5]);
        RadixCompareSwap(data[4], data[6]);
        RadixCompareSwap(data[0], data[1]);
        RadixCompareSwap(data[4], data[5]);
        RadixCompareSwap(data[2], data[6]);
        RadixCompareSwap(data[0], data[4]);
        RadixCompareSwap(data[1], data[5]);
        RadixCompareSwap(data[0], data[3]);
        RadixCompareSwap(data[2], data[5]);
        RadixCompareSwap(data[1], data[3]);
        RadixCompareSwap(data[2], data[4]);
        RadixCompareSwap(data[2], data[3]);
        break;
    case 8:
        RadixCompareSwap(data[0], data[2]);
        RadixCompareSwap(data[1], data[3]);
        RadixCompareSwap(data[4], data[6]);
        RadixCompareSwap(data[5], data[7]);
        RadixCompareSwap(data[0], data[4]);
        RadixCompareSwap(data[1], data[5]);
        RadixCompareSwap(data[2], data[6]);
        RadixCompareSwap(data[3], data[7]);
        RadixCompareSwap(data[0], data[1]);
        RadixCompareSwap(data[2], data[3]);
        RadixCompareSwap(data[4], data[5]);
        RadixCompareSwap(data[6], data[7]);
        RadixCompareSwap(data[2], data[4]);
        RadixCompareSwap(data[3], data[5]);
        RadixCompareSwap(data[1], data[4]);
        RadixCompareSwap(data[3], data[6]);
        RadixCompareSwap(data[1], data[2]);
        RadixCompareSwap(data[3], data[4]);
        RadixCompareSwap(data[5], data[6]);
        break;
    default: {
        Less compare{};
        InsertionSortRange(data, 0, count, compare);
        break;
    }
    }
}

constexpr unsigned kRadixInnerBits = 8;
constexpr unsigned kRadixSmallTopBits = 12;
constexpr unsigned kRadixLargeTopBits = 8;
constexpr unsigned kRadixSmallTopThreshold = 24576;
constexpr unsigned kRadixInsertionThreshold = 32;

template <typename T, unsigned MaxBuckets, unsigned MaxBits,
          unsigned NextMaxBuckets, unsigned NextMaxBits>
inline void RadixSortRange(T* data, unsigned count, unsigned bitsLeft) {
    using Traits = RadixKeyTraits<T>;
    using Key = typename Traits::Key;

    while (bitsLeft > 0) {
        unsigned bits = 1;
        for (unsigned n = count; n > 4; n >>= 1) {
            ++bits;
        }
        if (bits > MaxBits) {
            bits = MaxBits;
        }
        if (bits > bitsLeft) {
            bits = bitsLeft;
        }
        const unsigned bucketCount = 1u << bits;
        const unsigned shift = bitsLeft - bits;
        const unsigned mask = bucketCount - 1u;

        unsigned offsets[MaxBuckets + 1];
        for (unsigned i = 0; i <= bucketCount; ++i) {
            offsets[i] = 0;
        }
        for (unsigned i = 0; i < count; ++i) {
            const Key key = Traits::Map(data[i]);
            ++offsets[RadixDigit(key, shift, mask) + 1u];
        }
        bool singleBucket = false;
        for (unsigned i = 1; i <= bucketCount; ++i) {
            if (offsets[i] == count) {
                singleBucket = true;
                break;
            }
            offsets[i] += offsets[i - 1];
        }
        if (singleBucket) {
            if (shift == 0) {
                return;
            }
            bitsLeft = shift;
            continue;
        }

        unsigned nextPositions[MaxBuckets];
        for (unsigned b = 0; b < bucketCount; ++b) {
            nextPositions[b] = offsets[b];
        }
        for (unsigned b = 0; b < bucketCount; ++b) {
            const unsigned end = offsets[b + 1];
            while (nextPositions[b] < end) {
                const unsigned slot = nextPositions[b];
                T carry = data[slot];
                unsigned digit = RadixDigit(Traits::Map(carry), shift, mask);
                if (digit == b) {
                    ++nextPositions[b];
                    continue;
                }
                while (digit != b) {
                    const unsigned target = nextPositions[digit];
                    const T displaced = data[target];
                    data[target] = carry;
                    ++nextPositions[digit];
                    carry = displaced;
                    digit = RadixDigit(Traits::Map(carry), shift, mask);
                }
                data[slot] = carry;
                ++nextPositions[b];
            }
        }
        if (shift == 0) {
            return;
        }
        for (unsigned b = 0; b < bucketCount; ++b) {
            const unsigned start = offsets[b];
            const unsigned end = offsets[b + 1];
            const unsigned size = end - start;
            if (size < 2) {
                continue;
            }
            if (size <= kRadixInsertionThreshold) {
                RadixSortSmall(data + start, size);
            } else {
                RadixSortRange<T, NextMaxBuckets, NextMaxBits,
                               NextMaxBuckets, NextMaxBits>(
                    data + start, size, shift);
            }
        }
        return;
    }
}

template <typename T>
inline void RadixSortIntegral(T* data, unsigned count) {
    using Traits = RadixKeyTraits<T>;
    using Key = typename Traits::Key;
    if (count < 2) {
        return;
    }
    if (count <= kRadixInsertionThreshold) {
        RadixSortSmall(data, count);
        return;
    }
    bool nonDecreasing = true;
    bool nonIncreasing = true;
    Key minimumKey = Traits::Map(data[0]);
    Key maximumKey = minimumKey;
    unsigned i = 1;
    for (; i < count && (nonDecreasing || nonIncreasing); ++i) {
        const T prev = data[i - 1];
        const T curr = data[i];
        if (prev < curr) {
            nonIncreasing = false;
        } else if (prev > curr) {
            nonDecreasing = false;
        }
        const Key key = Traits::Map(curr);
        if (key < minimumKey) {
            minimumKey = key;
        }
        if (key > maximumKey) {
            maximumKey = key;
        }
    }
    for (; i < count; ++i) {
        const Key key = Traits::Map(data[i]);
        if (key < minimumKey) {
            minimumKey = key;
        }
        if (key > maximumKey) {
            maximumKey = key;
        }
    }
    if (nonDecreasing) {
        return;
    }
    if (nonIncreasing) {
        unsigned left = 0;
        unsigned right = count - 1;
        while (left < right) {
            SwapValues(data[left], data[right]);
            ++left;
            --right;
        }
        return;
    }
    const unsigned bitsLeft =
        RadixKeyBitLength(static_cast<Key>(minimumKey ^ maximumKey));
    if (bitsLeft == 0) {
        return;
    }
    if (count <= kRadixSmallTopThreshold) {
        RadixSortRange<T, 1u << kRadixSmallTopBits, kRadixSmallTopBits,
                       1u << kRadixInnerBits, kRadixInnerBits>(
            data, count, bitsLeft);
    } else {
        RadixSortRange<T, 1u << kRadixLargeTopBits, kRadixLargeTopBits,
                       1u << kRadixInnerBits, kRadixInnerBits>(
            data, count, bitsLeft);
    }
}

} // namespace algo_detail

using AlgoSize = algo_detail::SizeType;

// ---------------------------------------------------------------------------
// Sorting / сортировка
// ---------------------------------------------------------------------------

template <typename T, typename Compare>
constexpr void InsertionSort(T* data, AlgoSize count, Compare compare) {
    if (data == nullptr || count < 2) {
        return;
    }
    algo_detail::InsertionSortRange(data, 0, count, compare);
}

template <typename T>
constexpr void InsertionSort(T* data, AlgoSize count) {
    InsertionSort(data, count, algo_detail::Less{});
}

// Heap sort: O(n log n) worst case, not stable, in-place.
template <typename T, typename Compare>
constexpr void HeapSort(T* data, AlgoSize count, Compare compare) {
    if (data == nullptr || count < 2) {
        return;
    }
    algo_detail::HeapSortRange(data, 0, count, compare);
}

template <typename T>
constexpr void HeapSort(T* data, AlgoSize count) {
    HeapSort(data, count, algo_detail::Less{});
}

// Quick sort: 3-way partition, median-of-three pivot, insertion threshold.
template <typename T, typename Compare>
constexpr void QuickSort(T* data, AlgoSize count, Compare compare) {
    if (data == nullptr || count < 2) {
        return;
    }
    const AlgoSize unlimitedDepth = ~static_cast<AlgoSize>(0);
    algo_detail::IntroSortRange(data, 0, count, compare, unlimitedDepth, false);
}

template <typename T>
constexpr void QuickSort(T* data, AlgoSize count) {
    QuickSort(data, count, algo_detail::Less{});
}

// Intro sort: quick sort with heap sort fallback after depth limit.
template <typename T, typename Compare>
constexpr void IntroSort(T* data, AlgoSize count, Compare compare) {
    if (data == nullptr || count < 2) {
        return;
    }
    const AlgoSize depthLimit = algo_detail::ComputeDepthLimit(count);
    algo_detail::IntroSortRange(data, 0, count, compare, depthLimit, true);
}

template <typename T>
constexpr void IntroSort(T* data, AlgoSize count) {
    IntroSort(data, count, algo_detail::Less{});
}

template <typename T>
constexpr void Sort(T* data, AlgoSize count);

// 8-bit LSD radix sort for integral types using caller-provided scratch buffer.
// Computes all byte histograms in a single pass and guards against overlap.
// Falls back to default Sort when scratch is null, smaller than count, or overlaps.
template <typename T>
inline void RadixSortLsd(T* data, AlgoSize count, T* scratch, AlgoSize scratchCount) {
    if (data == nullptr || count < 2) {
        return;
    }
    if constexpr (!ftl::IsIntegralV<T>) {
        Sort(data, count);
        return;
    } else {
        if (scratch == nullptr || scratchCount < count ||
            count > static_cast<AlgoSize>(~0u) ||
            count > static_cast<AlgoSize>(-1) / sizeof(T)) {
            Sort(data, count);
            return;
        }
        const auto dataAddr = reinterpret_cast<UintPtr>(data);
        const auto scratchAddr = reinterpret_cast<UintPtr>(scratch);
        const AlgoSize bytes = count * sizeof(T);
        const bool overlaps =
            (dataAddr >= scratchAddr && dataAddr - scratchAddr < bytes) ||
            (scratchAddr >= dataAddr && scratchAddr - dataAddr < bytes);
        if (overlaps) {
            Sort(data, count);
            return;
        }
        using Traits = algo_detail::RadixKeyTraits<T>;
        using Key = typename Traits::Key;
        constexpr unsigned kPasses = static_cast<unsigned>(sizeof(Key));
        AlgoSize counts[kPasses][256] = {};
        for (AlgoSize i = 0; i < count; ++i) {
            const Key key = Traits::Map(data[i]);
            for (unsigned p = 0; p < kPasses; ++p) {
                ++counts[p][(key >> (p * 8u)) & 0xFFu];
            }
        }
        T* src = data;
        T* dst = scratch;
        unsigned executedPasses = 0;
        for (unsigned p = 0; p < kPasses; ++p) {
            bool singleBucket = false;
            AlgoSize sum = 0;
            for (unsigned b = 0; b < 256u; ++b) {
                const AlgoSize c = counts[p][b];
                if (c == count) {
                    singleBucket = true;
                    break;
                }
                counts[p][b] = sum;
                sum += c;
            }
            if (singleBucket) {
                continue;
            }
            const unsigned shift = p * 8u;
            for (AlgoSize i = 0; i < count; ++i) {
                dst[counts[p][(Traits::Map(src[i]) >> shift) & 0xFFu]++] = src[i];
            }
            T* tmp = src;
            src = dst;
            dst = tmp;
            ++executedPasses;
        }
        if ((executedPasses & 1u) != 0u) {
            ftl::mem::Copy(data, src, bytes);
        }
    }
}

// Default Sort uses radix MSD for integral types and IntroSort otherwise
// (O(n log n) worst case, in-place).
template <typename T, typename Compare>
constexpr void Sort(T* data, AlgoSize count, Compare compare) {
    IntroSort(data, count, compare);
}

template <typename T>
constexpr void Sort(T* data, AlgoSize count) {
    if (data == nullptr || count < 2) {
        return;
    }
    if constexpr (ftl::IsIntegralV<T>) {
        if (!__builtin_is_constant_evaluated() &&
            count <= static_cast<AlgoSize>(~0u)) {
            algo_detail::RadixSortIntegral(data, static_cast<unsigned>(count));
            return;
        }
    }
    IntroSort(data, count, algo_detail::Less{});
}

// Stable merge sort with caller-provided scratch. Falls back to stable
// insertion sort when scratch is null or smaller than count.
template <typename T, typename Compare>
constexpr void StableSort(T* data, AlgoSize count, T* scratch, AlgoSize scratchCount,
                          Compare compare) {
    if (data == nullptr || count < 2) {
        return;
    }
    if (scratch == nullptr || scratchCount < count) {
        algo_detail::InsertionSortRange(data, 0, count, compare);
        return;
    }
    if (count > static_cast<AlgoSize>(-1) / sizeof(T)) {
        algo_detail::InsertionSortRange(data, 0, count, compare);
        return;
    }
    const auto dataAddr = reinterpret_cast<UintPtr>(data);
    const auto scratchAddr = reinterpret_cast<UintPtr>(scratch);
    const AlgoSize bytes = count * sizeof(T);
    const bool overlaps =
        (dataAddr >= scratchAddr && dataAddr - scratchAddr < bytes) ||
        (scratchAddr >= dataAddr && scratchAddr - dataAddr < bytes);
    if (overlaps) {
        algo_detail::InsertionSortRange(data, 0, count, compare);
        return;
    }
    constexpr AlgoSize kMergeThreshold = 16;
    if (count <= kMergeThreshold) {
        algo_detail::InsertionSortRange(data, 0, count, compare);
        return;
    }
    for (AlgoSize left = 0; left < count; ) {
        const AlgoSize rem = count - left;
        const AlgoSize run = rem < kMergeThreshold ? rem : kMergeThreshold;
        algo_detail::InsertionSortRange(data, left, left + run, compare);
        if (rem <= kMergeThreshold) {
            break;
        }
        left += run;
    }
    T* source = data;
    T* destination = scratch;
    for (AlgoSize width = kMergeThreshold; width < count; ) {
        const AlgoSize step =
            width > (static_cast<AlgoSize>(-1) >> 1) ? count : width * 2;
        for (AlgoSize left = 0; left < count; ) {
            const AlgoSize rem = count - left;
            const AlgoSize mid = rem > width ? left + width : count;
            const AlgoSize rightRem = count - mid;
            const AlgoSize right = rightRem > width ? mid + width : count;
            algo_detail::MergeRanges(source, destination, left, mid, right, compare);
            if (rem <= step) {
                break;
            }
            left += step;
        }
        T* temporary = source;
        source = destination;
        destination = temporary;
        if (width >= count - width) {
            break;
        }
        width = step;
    }
    if (source != data) {
        for (AlgoSize i = 0; i < count; ++i) {
            data[i] = static_cast<T&&>(source[i]);
        }
    }
}

template <typename T>
constexpr void StableSort(T* data, AlgoSize count, T* scratch, AlgoSize scratchCount) {
    StableSort(data, count, scratch, scratchCount, algo_detail::Less{});
}

// In-place stable fallback (insertion sort, O(n^2)).
template <typename T, typename Compare>
constexpr void StableSort(T* data, AlgoSize count, Compare compare) {
    if (data == nullptr || count < 2) {
        return;
    }
    algo_detail::InsertionSortRange(data, 0, count, compare);
}

template <typename T>
constexpr void StableSort(T* data, AlgoSize count) {
    StableSort(data, count, algo_detail::Less{});
}

// ---------------------------------------------------------------------------
// Selection / поиск порядковой статистики
// ---------------------------------------------------------------------------

// After Select, data[index] is the element that belongs at index in sorted
// order; elements before it are <= it, elements after it are >= it.
template <typename T, typename Compare>
constexpr void Select(T* data, AlgoSize count, AlgoSize index, Compare compare) {
    if (data == nullptr || count < 2 || index >= count) {
        return;
    }
    algo_detail::SelectRange(data, 0, count, index, compare);
}

template <typename T>
constexpr void Select(T* data, AlgoSize count, AlgoSize index) {
    Select(data, count, index, algo_detail::Less{});
}

// Sorts the first min(middle, count) elements ascending via a bounded heap.
template <typename T, typename Compare>
constexpr void PartialSort(T* data, AlgoSize count, AlgoSize middle, Compare compare) {
    if (data == nullptr || count < 2 || middle == 0) {
        return;
    }
    if (middle >= count) {
        Sort(data, count, compare);
        return;
    }
    for (AlgoSize i = middle / 2; i > 0; --i) {
        algo_detail::SiftDown(data, 0, i - 1, middle, compare);
    }
    for (AlgoSize i = middle; i < count; ++i) {
        if (compare(data[i], data[0])) {
            algo_detail::SwapValues(data[0], data[i]);
            algo_detail::SiftDown(data, 0, 0, middle, compare);
        }
    }
    algo_detail::HeapSortRange(data, 0, middle, compare);
}

template <typename T>
constexpr void PartialSort(T* data, AlgoSize count, AlgoSize middle) {
    PartialSort(data, count, middle, algo_detail::Less{});
}

// ---------------------------------------------------------------------------
// Binary search over sorted ranges / бинарный поиск
// ---------------------------------------------------------------------------

template <typename T, typename Compare>
constexpr const T* LowerBound(const T* first, AlgoSize count, const T& value, Compare compare) {
    if (first == nullptr) {
        return nullptr;
    }
    return algo_detail::LowerBoundImpl(first, count, value, compare);
}

template <typename T>
constexpr const T* LowerBound(const T* first, AlgoSize count, const T& value) {
    return LowerBound(first, count, value, algo_detail::Less{});
}

template <typename T, typename Compare>
constexpr T* LowerBound(T* first, AlgoSize count, const T& value, Compare compare) {
    if (first == nullptr) {
        return nullptr;
    }
    return algo_detail::LowerBoundImpl(first, count, value, compare);
}

template <typename T>
constexpr T* LowerBound(T* first, AlgoSize count, const T& value) {
    return LowerBound(first, count, value, algo_detail::Less{});
}

template <typename T, typename Compare>
constexpr const T* UpperBound(const T* first, AlgoSize count, const T& value, Compare compare) {
    if (first == nullptr) {
        return nullptr;
    }
    return algo_detail::UpperBoundImpl(first, count, value, compare);
}

template <typename T>
constexpr const T* UpperBound(const T* first, AlgoSize count, const T& value) {
    return UpperBound(first, count, value, algo_detail::Less{});
}

template <typename T, typename Compare>
constexpr T* UpperBound(T* first, AlgoSize count, const T& value, Compare compare) {
    if (first == nullptr) {
        return nullptr;
    }
    return algo_detail::UpperBoundImpl(first, count, value, compare);
}

template <typename T>
constexpr T* UpperBound(T* first, AlgoSize count, const T& value) {
    return UpperBound(first, count, value, algo_detail::Less{});
}

template <typename T, typename Compare>
constexpr bool BinarySearch(const T* first, AlgoSize count, const T& value, Compare compare) {
    if (first == nullptr || count == 0) {
        return false;
    }
    const AlgoSize index =
        static_cast<AlgoSize>(algo_detail::LowerBoundImpl(first, count, value, compare) - first);
    return index < count && !compare(value, first[index]) && !compare(first[index], value);
}

template <typename T>
constexpr bool BinarySearch(const T* first, AlgoSize count, const T& value) {
    return BinarySearch(first, count, value, algo_detail::Less{});
}

// ---------------------------------------------------------------------------
// Min / max / поиск
// ---------------------------------------------------------------------------

template <typename T, typename Compare>
constexpr T* MinElement(T* first, AlgoSize count, Compare compare) {
    if (first == nullptr || count == 0) {
        return nullptr;
    }
    T* best = first;
    for (AlgoSize i = 1; i < count; ++i) {
        if (compare(first[i], *best)) {
            best = first + i;
        }
    }
    return best;
}

template <typename T>
constexpr T* MinElement(T* first, AlgoSize count) {
    return MinElement(first, count, algo_detail::Less{});
}

template <typename T, typename Compare>
constexpr T* MaxElement(T* first, AlgoSize count, Compare compare) {
    if (first == nullptr || count == 0) {
        return nullptr;
    }
    T* best = first;
    for (AlgoSize i = 1; i < count; ++i) {
        if (compare(*best, first[i])) {
            best = first + i;
        }
    }
    return best;
}

template <typename T>
constexpr T* MaxElement(T* first, AlgoSize count) {
    return MaxElement(first, count, algo_detail::Less{});
}

template <typename T>
struct MinMaxResult {
    T* min;
    T* max;
};

template <typename T, typename Compare>
constexpr MinMaxResult<T> MinMaxElement(T* first, AlgoSize count, Compare compare) {
    if (first == nullptr || count == 0) {
        return MinMaxResult<T>{nullptr, nullptr};
    }
    T* minimum = first;
    T* maximum = first;
    AlgoSize i = 1;
    if ((count & 1u) == 0u && count >= 2) {
        if (compare(first[1], first[0])) {
            minimum = first + 1;
            maximum = first;
        } else {
            minimum = first;
            maximum = first + 1;
        }
        i = 2;
    }
    for (; i + 1 < count; i += 2) {
        if (compare(first[i], first[i + 1])) {
            if (compare(first[i], *minimum)) minimum = first + i;
            if (compare(*maximum, first[i + 1])) maximum = first + i + 1;
        } else {
            if (compare(first[i + 1], *minimum)) minimum = first + i + 1;
            if (compare(*maximum, first[i])) maximum = first + i;
        }
    }
    return MinMaxResult<T>{minimum, maximum};
}

template <typename T>
constexpr MinMaxResult<T> MinMaxElement(T* first, AlgoSize count) {
    return MinMaxElement(first, count, algo_detail::Less{});
}

template <typename T, typename Value>
constexpr T* Find(T* first, AlgoSize count, const Value& value) {
    if (first == nullptr) {
        return nullptr;
    }
    if constexpr (sizeof(T) == 1 && ftl::IsIntegralV<T> &&
                  ftl::IsSameV<ftl::RemoveCvT<T>, ftl::RemoveCvT<Value>>) {
        if (!__builtin_is_constant_evaluated() && count > 0) {
            const void* hit = ftl::mem::FindByte(
                first, static_cast<unsigned char>(value), count);
            return hit ? const_cast<T*>(static_cast<const T*>(hit)) : nullptr;
        }
    }
    for (AlgoSize i = 0; i < count; ++i) {
        if (first[i] == value) {
            return first + i;
        }
    }
    return nullptr;
}

template <typename T, typename Predicate>
constexpr T* FindIf(T* first, AlgoSize count, Predicate predicate) {
    if (first == nullptr) {
        return nullptr;
    }
    for (AlgoSize i = 0; i < count; ++i) {
        if (predicate(first[i])) {
            return first + i;
        }
    }
    return nullptr;
}

template <typename T, typename Value>
constexpr AlgoSize Count(const T* first, AlgoSize count, const Value& value) {
    if (first == nullptr) {
        return 0;
    }
    AlgoSize result = 0;
    for (AlgoSize i = 0; i < count; ++i) {
        if (first[i] == value) {
            ++result;
        }
    }
    return result;
}

template <typename T, typename Predicate>
constexpr AlgoSize CountIf(const T* first, AlgoSize count, Predicate predicate) {
    if (first == nullptr) {
        return 0;
    }
    AlgoSize result = 0;
    for (AlgoSize i = 0; i < count; ++i) {
        if (predicate(first[i])) {
            ++result;
        }
    }
    return result;
}

// ---------------------------------------------------------------------------
// Range mutation / изменение диапазонов
// ---------------------------------------------------------------------------

template <typename T>
constexpr void Reverse(T* first, AlgoSize count) {
    if (first == nullptr || count < 2) {
        return;
    }
    AlgoSize left = 0;
    AlgoSize right = count - 1;
    while (left < right) {
        algo_detail::SwapValues(first[left], first[right]);
        ++left;
        --right;
    }
}

// Left-rotates [first, first + count) by shift positions. Returns the new
// logical first element (first + shift % count, or first when count == 0).
template <typename T>
constexpr T* Rotate(T* first, AlgoSize count, AlgoSize shift) {
    if (first == nullptr || count < 2) {
        return first;
    }
    const AlgoSize offset = shift % count;
    if (offset == 0) {
        return first;
    }
    Reverse(first, offset);
    Reverse(first + offset, count - offset);
    Reverse(first, count);
    return first + offset;
}

template <typename T>
constexpr void Fill(T* first, AlgoSize count, const T& value) {
    if (first == nullptr) {
        return;
    }
    if constexpr (sizeof(T) == 1 && ftl::IsTriviallyCopyableV<T>) {
        if (!__builtin_is_constant_evaluated() && count > 0) {
            unsigned char fillByte = 0;
#if defined(__GNUC__) || defined(__clang__)
            __builtin_memcpy(&fillByte, &value, 1);
#else
            fillByte = *reinterpret_cast<const unsigned char*>(&value);
#endif
            ftl::mem::Fill(first, fillByte, count);
            return;
        }
    }
    for (AlgoSize i = 0; i < count; ++i) {
        first[i] = value;
    }
}

template <typename T>
constexpr T* Copy(const T* source, T* destination, AlgoSize count) {
    if (destination == nullptr || source == nullptr) {
        return destination;
    }
    if constexpr (ftl::IsTriviallyCopyableV<T>) {
        if (!__builtin_is_constant_evaluated() && count > 0) {
            ftl::mem::Copy(destination, source, count * sizeof(T));
            return destination + count;
        }
    }
    for (AlgoSize i = 0; i < count; ++i) {
        destination[i] = source[i];
    }
    return destination + count;
}

template <typename T>
constexpr T* Move(T* source, T* destination, AlgoSize count) {
    if (destination == nullptr || source == nullptr) {
        return destination;
    }
    if constexpr (ftl::IsTriviallyCopyableV<T>) {
        if (!__builtin_is_constant_evaluated() && count > 0) {
            ftl::mem::Move(destination, source, count * sizeof(T));
            return destination + count;
        }
    }
    for (AlgoSize i = 0; i < count; ++i) {
        destination[i] = static_cast<T&&>(source[i]);
    }
    return destination + count;
}

template <typename T>
constexpr bool Equal(const T* a, const T* b, AlgoSize count) {
    if (count == 0) {
        return true;
    }
    if (a == nullptr || b == nullptr) {
        return false;
    }
    if constexpr (ftl::IsIntegralV<T> || ftl::IsEnumV<T> ||
                  ftl::IsPointerV<T>) {
        if (!__builtin_is_constant_evaluated()) {
            return ftl::mem::Equal(a, b, count * sizeof(T));
        }
    }
    for (AlgoSize i = 0; i < count; ++i) {
        if (!(a[i] == b[i])) {
            return false;
        }
    }
    return true;
}

template <typename T, typename Predicate>
constexpr bool Equal(const T* a, const T* b, AlgoSize count, Predicate predicate) {
    if (count == 0) {
        return true;
    }
    if (a == nullptr || b == nullptr) {
        return false;
    }
    for (AlgoSize i = 0; i < count; ++i) {
        if (!predicate(a[i], b[i])) {
            return false;
        }
    }
    return true;
}

// Compacts unique consecutive elements to the front; returns new element count.
// The relative order of retained elements is preserved.
template <typename T, typename Predicate>
constexpr AlgoSize Unique(T* first, AlgoSize count, Predicate predicate) {
    if (first == nullptr || count < 2) {
        return count;
    }
    AlgoSize write = 1;
    for (AlgoSize read = 1; read < count; ++read) {
        if (!predicate(first[write - 1], first[read])) {
            if (write != read) {
                first[write] = static_cast<T&&>(first[read]);
            }
            ++write;
        }
    }
    return write;
}

template <typename T>
constexpr AlgoSize Unique(T* first, AlgoSize count) {
    return Unique(first, count, [](const T& a, const T& b) { return a == b; });
}

// ---------------------------------------------------------------------------
// Higher-order loops / функциональные проходы
// ---------------------------------------------------------------------------

template <typename T, typename Fn>
constexpr Fn ForEach(T* first, AlgoSize count, Fn fn) {
    if (first == nullptr) {
        return fn;
    }
    for (AlgoSize i = 0; i < count; ++i) {
        fn(first[i]);
    }
    return fn;
}

template <typename T, typename Out, typename Fn>
constexpr Out* Transform(const T* first, AlgoSize count, Out* destination, Fn fn) {
    if (destination == nullptr || first == nullptr) {
        return destination;
    }
    for (AlgoSize i = 0; i < count; ++i) {
        destination[i] = fn(first[i]);
    }
    return destination + count;
}

template <typename T, typename Init, typename Op>
constexpr Init Accumulate(const T* first, AlgoSize count, Init init, Op op) {
    if (first == nullptr) {
        return init;
    }
    for (AlgoSize i = 0; i < count; ++i) {
        init = op(init, first[i]);
    }
    return init;
}

template <typename T, typename Init>
constexpr Init Accumulate(const T* first, AlgoSize count, Init init) {
    if (first == nullptr) {
        return init;
    }
    for (AlgoSize i = 0; i < count; ++i) {
        init = init + first[i];
    }
    return init;
}

template <typename T, typename Init, typename Op>
constexpr Init Reduce(const T* first, AlgoSize count, Init init, Op op) {
    return Accumulate(first, count, init, op);
}

template <typename T, typename Init>
constexpr Init Reduce(const T* first, AlgoSize count, Init init) {
    return Accumulate(first, count, init);
}

// Optional short aliases / необязательные короткие алиасы.
namespace algo {
using ::ftl::Accumulate;
using ::ftl::AlgoSize;
using ::ftl::BinarySearch;
using ::ftl::Copy;
using ::ftl::Count;
using ::ftl::CountIf;
using ::ftl::Equal;
using ::ftl::Fill;
using ::ftl::Find;
using ::ftl::FindIf;
using ::ftl::ForEach;
using ::ftl::HeapSort;
using ::ftl::InsertionSort;
using ::ftl::IntroSort;
using ::ftl::LowerBound;
using ::ftl::MaxElement;
using ::ftl::MinElement;
using ::ftl::MinMaxElement;
using ::ftl::MinMaxResult;
using ::ftl::Move;
using ::ftl::PartialSort;
using ::ftl::QuickSort;
using ::ftl::Reduce;
using ::ftl::Reverse;
using ::ftl::Rotate;
using ::ftl::Select;
using ::ftl::Sort;
using ::ftl::StableSort;
using ::ftl::Transform;
using ::ftl::Unique;
using ::ftl::UpperBound;
} // namespace algo

} // namespace ftl
