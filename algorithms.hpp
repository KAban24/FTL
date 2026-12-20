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
    if (&a == &b) {
        return;
    }
    T temporary = static_cast<T&&>(a);
    a = static_cast<T&&>(b);
    b = static_cast<T&&>(temporary);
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

// Partitions [lo, hi) into (< pivot), (== pivot), (> pivot).
// Pivot handling is move/swap-only: the pivot stays in place at hi - 1 while
// [lo, hi - 1) is partitioned, then moves to the boundary with one swap.
// Разбиение не копирует pivot: он остаётся в hi - 1, затем меняется местами
// с границей; поддерживаются move-only типы.
template <typename T, typename Compare>
constexpr void PartitionThreeWay(T* data, SizeType lo, SizeType hi, Compare& compare,
                                 SizeType& equalBegin, SizeType& equalEnd) {
    const SizeType pivotIndex = MedianOfThree(data, lo, hi, compare);
    if (pivotIndex != hi - 1) {
        SwapValues(data[pivotIndex], data[hi - 1]);
    }
    // The pivot remains at hi - 1 and is excluded from the active range.
    const T& pivot = data[hi - 1];
    SizeType lt = lo;
    SizeType i = lo;
    SizeType gt = hi - 1;
    while (i < gt) {
        if (compare(data[i], pivot)) {
            if (lt != i) {
                SwapValues(data[lt], data[i]);
            }
            ++lt;
            ++i;
        } else if (compare(pivot, data[i])) {
            --gt;
            if (i != gt) {
                SwapValues(data[i], data[gt]);
            }
        } else {
            ++i;
        }
    }
    // Move pivot from hi - 1 to lt. With equals, [lt, gt) is the equal block
    // (pivot plus equal core); one equal may remain at hi - 1 for the right
    // recursion. Without equals only the pivot at [lt, lt + 1) is excluded.
    const bool hasEquals = lt < gt;
    if (lt != hi - 1) {
        SwapValues(data[lt], data[hi - 1]);
    }
    equalBegin = lt;
    equalEnd = hasEquals ? gt : lt + 1;
}

constexpr SizeType kInsertionThreshold = 16;

template <typename T, typename Compare>
constexpr void IntroSortRange(T* data, SizeType lo, SizeType hi, Compare& compare,
                              SizeType depthLimit, bool fallbackToHeap) {
    while (hi - lo > kInsertionThreshold) {
        if (fallbackToHeap && depthLimit == 0) {
            HeapSortRange(data, lo, hi, compare);
            return;
        }
        if (depthLimit != 0) {
            --depthLimit;
        }
        SizeType lt = 0;
        SizeType gt = 0;
        PartitionThreeWay(data, lo, hi, compare, lt, gt);
        // Recurse into the smaller side to keep stack depth O(log n).
        if (lt - lo < hi - gt) {
            IntroSortRange(data, lo, lt, compare, depthLimit, fallbackToHeap);
            lo = gt;
        } else {
            IntroSortRange(data, gt, hi, compare, depthLimit, fallbackToHeap);
            hi = lt;
        }
    }
    InsertionSortRange(data, lo, hi, compare);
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
        SizeType lt = 0;
        SizeType gt = 0;
        PartitionThreeWay(data, lo, hi, compare, lt, gt);
        if (index < lt) {
            hi = lt;
        } else if (index >= gt) {
            lo = gt;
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

// Default Sort uses IntroSort (O(n log n) worst case, in-place).
template <typename T, typename Compare>
constexpr void Sort(T* data, AlgoSize count, Compare compare) {
    IntroSort(data, count, compare);
}

template <typename T>
constexpr void Sort(T* data, AlgoSize count) {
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
    if (scratch == nullptr || scratchCount < count || data == scratch) {
        algo_detail::InsertionSortRange(data, 0, count, compare);
        return;
    }
    constexpr AlgoSize kMergeThreshold = 16;
    if (count <= kMergeThreshold) {
        algo_detail::InsertionSortRange(data, 0, count, compare);
        return;
    }
    T* source = data;
    T* destination = scratch;
    for (AlgoSize width = 1; width < count; width *= 2) {
        for (AlgoSize left = 0; left < count; left += width * 2) {
            AlgoSize midSize = left + width;
            AlgoSize mid = midSize < count ? midSize : count;
            AlgoSize rightSize = mid + width;
            AlgoSize right = rightSize < count ? rightSize : count;
            algo_detail::MergeRanges(source, destination, left, mid, right, compare);
        }
        T* temporary = source;
        source = destination;
        destination = temporary;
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
    for (AlgoSize i = 1; i < count; ++i) {
        if (compare(first[i], *minimum)) {
            minimum = first + i;
        }
        if (compare(*maximum, first[i])) {
            maximum = first + i;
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
    for (AlgoSize i = 0; i < count; ++i) {
        first[i] = value;
    }
}

template <typename T>
constexpr T* Copy(const T* source, T* destination, AlgoSize count) {
    if (destination == nullptr || source == nullptr) {
        return destination;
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
