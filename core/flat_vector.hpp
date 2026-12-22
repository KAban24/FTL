#pragma once

// Cache-localized flattened specializations for nested ftl::vector (2D and 3D).
// All elements live in a single contiguous 1D T* buffer with plain data layout
// metadata (no virtual dispatch). Uniform grids use zero descriptor allocation;
// ragged/jagged grids promote automatically and keep all values in one buffer.

#include "../types.hpp"
#include "../traits.hpp"
#include "../utility.hpp"
#include "../placement.hpp"
#include "../memory.hpp"
#include "container_detail.hpp"

#ifndef FTL_CORE_FLAT_VECTOR_INTERNAL_INCLUDE
#error "Include core/vector.hpp instead of core/flat_vector.hpp directly"
#endif

namespace ftl {

enum class FlatLayoutMode : uint8_t {
    Empty = 0,
    Uniform = 1,
    Ragged = 2
};

namespace flat_detail {

inline bool MulOverflow(Size a, Size b, Size& out) noexcept {
    if (a == 0 || b == 0) {
        out = 0;
        return false;
    }
    if (a > kInvalidIndex / b) {
        return true;
    }
    out = a * b;
    return false;
}

inline bool AddOverflow(Size a, Size b, Size& out) noexcept {
    if (a > kInvalidIndex - b) {
        return true;
    }
    out = a + b;
    return false;
}

inline Size NextCap(Size current, Size needed) noexcept {
    if (needed <= current) {
        return current;
    }
    Size cap = current == 0 ? 4 : current;
    while (cap < needed) {
        if (cap > kInvalidIndex / 2) {
            return needed;
        }
        cap *= 2;
    }
    return cap;
}

template <typename T>
inline constexpr bool kImplicit = FTL_VECTOR_IMPLICIT_LIFETIME(T);

template <typename T>
inline void DestroyElements(T* base, Size start, Size stop) noexcept {
    if constexpr (!ftl::IsTriviallyDestructibleV<T>) {
        for (Size i = stop; i > start; --i) {
            base[i - 1].~T();
        }
    } else {
        (void)base;
        (void)start;
        (void)stop;
    }
}

template <typename T>
inline void DefaultConstructRange(T* base, Size start, Size stop) noexcept {
    if (stop <= start) {
        return;
    }
    if constexpr (kImplicit<T> &&
                  (ftl::IsArithmeticV<T> || ftl::IsEnumV<T> ||
                   ftl::IsPointerV<T>)) {
        ftl::mem::Zero(base + start, (stop - start) * sizeof(T));
    } else {
        for (Size i = start; i < stop; ++i) {
            (void)ftl::ConstructAt<T>(static_cast<void*>(base + i));
        }
    }
}

template <typename T>
inline void MoveConstructOne(T* slot, T& src) noexcept {
    if constexpr (ftl::IsMoveConstructibleV<T>) {
        (void)ftl::ConstructAt<T>(static_cast<void*>(slot), ftl::Move(src));
    } else {
        (void)ftl::ConstructAt<T>(static_cast<void*>(slot), src);
    }
}

template <typename T>
inline void RelocateForward(T* dst, T* src, Size count) noexcept {
    if (count == 0 || dst == src) {
        return;
    }
    if constexpr (ftl::IsTriviallyCopyableV<T> && kImplicit<T>) {
        ftl::mem::detail::CopyOverlapForward(
            reinterpret_cast<Byte*>(dst),
            reinterpret_cast<const Byte*>(src),
            count * sizeof(T));
    } else {
        for (Size i = 0; i < count; ++i) {
            MoveConstructOne(dst + i, src[i]);
            if constexpr (!ftl::IsTriviallyDestructibleV<T>) {
                src[i].~T();
            }
        }
    }
}

template <typename T>
inline void RelocateBackward(T* dst, T* src, Size count) noexcept {
    if (count == 0 || dst == src) {
        return;
    }
    if constexpr (ftl::IsTriviallyCopyableV<T> && kImplicit<T>) {
        ftl::mem::detail::CopyOverlapBackward(
            reinterpret_cast<Byte*>(dst),
            reinterpret_cast<const Byte*>(src),
            count * sizeof(T));
    } else {
        for (Size i = count; i > 0; --i) {
            MoveConstructOne(dst + i - 1, src[i - 1]);
            if constexpr (!ftl::IsTriviallyDestructibleV<T>) {
                src[i - 1].~T();
            }
        }
    }
}

template <typename T>
inline void CopyElements(T* dst, const T* src, Size count) noexcept {
    if (count == 0) {
        return;
    }
    if constexpr (ftl::IsTriviallyCopyableV<T> && kImplicit<T>) {
        ftl::mem::Copy(dst, src, count * sizeof(T));
    } else {
        for (Size i = 0; i < count; ++i) {
            (void)ftl::ConstructAt<T>(static_cast<void*>(dst + i), src[i]);
        }
    }
}

struct RowMeta {
    Size offset = 0;
    Size size = 0;
    Size cap = 0;
};

struct PlaneMeta {
    Size rowOffset = 0;
    Size rowCount = 0;
    Size rowCap = 0;
};

} // namespace flat_detail

template <typename T>
struct IsVectorSpecialization {
    static constexpr bool value = false;
};

template <typename T>
struct IsVectorSpecialization<vector<T>> {
    static constexpr bool value = true;
};

// 2D flattened specialization: ftl::vector<ftl::vector<T>>.
// Single contiguous 1D T* data_ buffer; zero RowMeta allocation when Uniform.
template <typename T>
    requires (!IsVectorSpecialization<T>::value)
class vector<vector<T>> {
public:
    static_assert(!ftl::IsReference<T>::value && !ftl::IsVoid<T>::value,
                  "nested vector value type must be an object type");

    using InnerType = vector<T>;
    using ElementType = T;
    using ValueType = InnerType;
    using SizeType = Size;

    class ConstRowProxy {
    public:
        ConstRowProxy() noexcept = default;
        ConstRowProxy(const vector* owner, Size row) noexcept
            : owner_(owner), row_(row) {}

        Size size() const noexcept { return owner_->RowSizeImpl(row_); }
        Size capacity() const noexcept { return owner_->RowCapImpl(row_); }
        bool empty() const noexcept { return size() == 0; }
        const T* data() const noexcept { return owner_->RowDataImpl(row_); }
        const T* begin() const noexcept { return data(); }
        const T* end() const noexcept { return data() + size(); }
        const T& operator[](Size col) const noexcept { return data()[col]; }
        const T* at(Size col) const noexcept {
            const Size sz = size();
            return col >= sz ? nullptr : data() + col;
        }
        const T& front() const noexcept { return data()[0]; }
        const T& back() const noexcept { return data()[size() - 1]; }

        vector<T> toVector() const noexcept {
            vector<T> out;
            const Size sz = size();
            if (sz == 0) {
                return out;
            }
            if (!out.reserve(sz)) {
                return out;
            }
            const T* src = data();
            for (Size i = 0; i < sz; ++i) {
                if (!out.push_back(src[i])) {
                    out.clear();
                    return out;
                }
            }
            return out;
        }

        operator vector<T>() const noexcept { return toVector(); }

        friend bool operator==(const ConstRowProxy& a,
                               const ConstRowProxy& b) noexcept {
            const Size sa = a.size();
            if (sa != b.size()) {
                return false;
            }
            const T* pa = a.data();
            const T* pb = b.data();
            for (Size i = 0; i < sa; ++i) {
                if (!(pa[i] == pb[i])) {
                    return false;
                }
            }
            return true;
        }
        friend bool operator!=(const ConstRowProxy& a,
                               const ConstRowProxy& b) noexcept {
            return !(a == b);
        }
        friend bool operator==(const ConstRowProxy& a,
                               const vector<T>& b) noexcept {
            const Size sa = a.size();
            if (sa != b.size()) {
                return false;
            }
            const T* pa = a.data();
            for (Size i = 0; i < sa; ++i) {
                if (!(pa[i] == b[i])) {
                    return false;
                }
            }
            return true;
        }
        friend bool operator==(const vector<T>& a,
                               const ConstRowProxy& b) noexcept {
            return b == a;
        }
        friend bool operator!=(const ConstRowProxy& a,
                               const vector<T>& b) noexcept {
            return !(a == b);
        }
        friend bool operator!=(const vector<T>& a,
                               const ConstRowProxy& b) noexcept {
            return !(a == b);
        }

    private:
        friend class vector<vector<T>>;
        const vector* owner_ = nullptr;
        Size row_ = 0;
    };

    class RowProxy {
    public:
        RowProxy() noexcept = default;
        RowProxy(vector* owner, Size row) noexcept
            : owner_(owner), row_(row) {}

        Size size() const noexcept { return owner_->RowSizeImpl(row_); }
        Size capacity() const noexcept { return owner_->RowCapImpl(row_); }
        bool empty() const noexcept { return size() == 0; }
        T* data() noexcept { return owner_->RowDataMutableImpl(row_); }
        const T* data() const noexcept { return owner_->RowDataImpl(row_); }
        T* begin() noexcept { return data(); }
        const T* begin() const noexcept { return data(); }
        T* end() noexcept { return data() + size(); }
        const T* end() const noexcept { return data() + size(); }
        T& operator[](Size col) noexcept { return data()[col]; }
        const T& operator[](Size col) const noexcept { return data()[col]; }
        T* at(Size col) noexcept {
            const Size sz = size();
            return col >= sz ? nullptr : data() + col;
        }
        const T* at(Size col) const noexcept {
            const Size sz = size();
            return col >= sz ? nullptr : data() + col;
        }
        T& front() noexcept { return data()[0]; }
        const T& front() const noexcept { return data()[0]; }
        T& back() noexcept { return data()[size() - 1]; }
        const T& back() const noexcept { return data()[size() - 1]; }

        bool push_back(const T& value) noexcept {
            return owner_->RowPushBack(row_, value);
        }
        bool push_back(T&& value) noexcept {
            return owner_->RowPushBackMove(row_, ftl::Move(value));
        }
        template <typename... Args>
        bool emplace_back(Args&&... args) noexcept {
            T tmp(ftl::Forward<Args>(args)...);
            return owner_->RowPushBackMove(row_, ftl::Move(tmp));
        }
        bool pop_back() noexcept { return owner_->RowPopBack(row_); }
        void clear() noexcept { owner_->RowClear(row_); }
        bool reserve(Size newCap) noexcept {
            return owner_->RowReserve(row_, newCap);
        }
        bool resize(Size newSize) noexcept {
            return owner_->RowResize(row_, newSize);
        }
        bool resize(Size newSize, const T& fillVal) noexcept {
            return owner_->RowResizeFill(row_, newSize, fillVal);
        }

        RowProxy& operator=(const vector<T>& src) noexcept {
            (void)owner_->RowAssign(row_, src.data(), src.size());
            return *this;
        }
        RowProxy& operator=(const RowProxy& src) noexcept {
            if (owner_ == src.owner_ && row_ == src.row_) {
                return *this;
            }
            (void)owner_->RowAssignFromRow(row_, src.owner_, src.row_);
            return *this;
        }
        RowProxy& operator=(const ConstRowProxy& src) noexcept {
            (void)owner_->RowAssignFromRow(row_, src.owner_, src.row_);
            return *this;
        }

        operator ConstRowProxy() const noexcept {
            return ConstRowProxy(owner_, row_);
        }
        vector<T> toVector() const noexcept {
            return ConstRowProxy(owner_, row_).toVector();
        }
        operator vector<T>() const noexcept { return toVector(); }

        friend bool operator==(const RowProxy& a, const RowProxy& b) noexcept {
            return ConstRowProxy(a) == ConstRowProxy(b);
        }
        friend bool operator!=(const RowProxy& a, const RowProxy& b) noexcept {
            return !(a == b);
        }
        friend bool operator==(const RowProxy& a,
                               const ConstRowProxy& b) noexcept {
            return ConstRowProxy(a) == b;
        }
        friend bool operator!=(const RowProxy& a,
                               const ConstRowProxy& b) noexcept {
            return !(a == b);
        }
        friend bool operator==(const ConstRowProxy& a,
                               const RowProxy& b) noexcept {
            return a == ConstRowProxy(b);
        }
        friend bool operator!=(const ConstRowProxy& a,
                               const RowProxy& b) noexcept {
            return !(a == b);
        }
        friend bool operator==(const RowProxy& a,
                               const vector<T>& b) noexcept {
            return ConstRowProxy(a) == b;
        }
        friend bool operator==(const vector<T>& a,
                               const RowProxy& b) noexcept {
            return ConstRowProxy(b) == a;
        }
        friend bool operator!=(const RowProxy& a,
                               const vector<T>& b) noexcept {
            return !(a == b);
        }
        friend bool operator!=(const vector<T>& a,
                               const RowProxy& b) noexcept {
            return !(a == b);
        }

    private:
        friend class vector<vector<T>>;
        vector* owner_ = nullptr;
        Size row_ = 0;
    };

    class Iterator {
    public:
        Iterator() noexcept = default;
        Iterator(vector* owner, Size row) noexcept
            : owner_(owner), row_(row) {}
        RowProxy operator*() const noexcept { return RowProxy(owner_, row_); }
        Iterator& operator++() noexcept {
            ++row_;
            return *this;
        }
        bool operator==(const Iterator& other) const noexcept {
            return owner_ == other.owner_ && row_ == other.row_;
        }
        bool operator!=(const Iterator& other) const noexcept {
            return !(*this == other);
        }

    private:
        vector* owner_ = nullptr;
        Size row_ = 0;
    };

    class ConstIterator {
    public:
        ConstIterator() noexcept = default;
        ConstIterator(const vector* owner, Size row) noexcept
            : owner_(owner), row_(row) {}
        ConstRowProxy operator*() const noexcept {
            return ConstRowProxy(owner_, row_);
        }
        ConstIterator& operator++() noexcept {
            ++row_;
            return *this;
        }
        bool operator==(const ConstIterator& other) const noexcept {
            return owner_ == other.owner_ && row_ == other.row_;
        }
        bool operator!=(const ConstIterator& other) const noexcept {
            return !(*this == other);
        }

    private:
        const vector* owner_ = nullptr;
        Size row_ = 0;
    };

    vector() noexcept = default;

    explicit vector(Size initialRows) noexcept {
        (void)reserve(initialRows);
    }

    vector(Size rows, Size cols) noexcept {
        (void)resize(rows, cols);
    }

    vector(Size rows, Size cols, const T& fillVal) noexcept {
        (void)resize(rows, cols, fillVal);
    }

    vector(const vector& other) noexcept {
        other.DebugTouch("copy");
        (void)CopyFrom(other);
    }

    vector(vector&& other) noexcept
        : data_(other.data_),
          dataSize_(other.dataSize_),
          dataCap_(other.dataCap_),
          rows_(other.rows_),
          rowCount_(other.rowCount_),
          rowCap_(other.rowCap_),
          uniformCols_(other.uniformCols_),
          mode_(other.mode_) {
        other.ResetEmptyFields();
        FTL_CORE_DEBUG_TAKE(other);
    }

    ~vector() noexcept {
        DebugTouch("destroy");
        Release();
    }

    vector& operator=(const vector& other) noexcept {
        DebugTouch("copy assign");
        if (this == &other) {
            return *this;
        }
        other.DebugTouch("copy assign");
        vector copy;
        if (!copy.CopyFrom(other)) {
            return *this;
        }
        swap(copy);
        FTL_CORE_DEBUG_TAKE(copy);
        FTL_CORE_DEBUG_CLAIM();
        return *this;
    }

    vector& operator=(vector&& other) noexcept {
        DebugTouch("move assign");
        if (this == &other) {
            return *this;
        }
        Release();
        data_ = other.data_;
        dataSize_ = other.dataSize_;
        dataCap_ = other.dataCap_;
        rows_ = other.rows_;
        rowCount_ = other.rowCount_;
        rowCap_ = other.rowCap_;
        uniformCols_ = other.uniformCols_;
        mode_ = other.mode_;
        other.ResetEmptyFields();
        FTL_CORE_DEBUG_TAKE(other);
        FTL_CORE_DEBUG_CLAIM();
        return *this;
    }

#ifndef NDEBUG
    void DebugDetachOwner() noexcept { FTL_CORE_DEBUG_FORGET(); }
#endif

    Size size() const noexcept {
        DebugTouch("size");
        return rowCount_;
    }
    Size rowCount() const noexcept { return rowCount_; }
    Size capacity() const noexcept { return rowCap_; }
    bool empty() const noexcept { return rowCount_ == 0; }
    Size flatSize() const noexcept { return dataSize_; }
    Size flatCapacity() const noexcept { return dataCap_; }
    T* flatData() noexcept { return data_; }
    const T* flatData() const noexcept { return data_; }
    bool isUniform() const noexcept {
        return mode_ == FlatLayoutMode::Uniform ||
               mode_ == FlatLayoutMode::Empty;
    }
    Size uniformCols() const noexcept {
        return mode_ == FlatLayoutMode::Uniform ? uniformCols_ : 0;
    }
    FlatLayoutMode layoutMode() const noexcept { return mode_; }

    RowProxy operator[](Size row) noexcept {
        DebugTouch("operator[]");
        return RowProxy(this, row);
    }
    ConstRowProxy operator[](Size row) const noexcept {
        DebugTouch("operator[]");
        return ConstRowProxy(this, row);
    }
    RowProxy front() noexcept { return RowProxy(this, 0); }
    ConstRowProxy front() const noexcept { return ConstRowProxy(this, 0); }
    RowProxy back() noexcept { return RowProxy(this, rowCount_ - 1); }
    ConstRowProxy back() const noexcept {
        return ConstRowProxy(this, rowCount_ - 1);
    }
    Iterator begin() noexcept { return Iterator(this, 0); }
    Iterator end() noexcept { return Iterator(this, rowCount_); }
    ConstIterator begin() const noexcept { return ConstIterator(this, 0); }
    ConstIterator end() const noexcept { return ConstIterator(this, rowCount_); }

    T& operator()(Size row, Size col) noexcept {
        DebugTouch("operator()");
        return RowDataMutableImpl(row)[col];
    }
    const T& operator()(Size row, Size col) const noexcept {
        DebugTouch("operator()");
        return RowDataImpl(row)[col];
    }

    T* at(Size row, Size col) noexcept {
        DebugTouch("at");
        if (row >= rowCount_) {
            return nullptr;
        }
        const Size cols = RowSizeImpl(row);
        if (col >= cols) {
            return nullptr;
        }
        return RowDataMutableImpl(row) + col;
    }
    const T* at(Size row, Size col) const noexcept {
        DebugTouch("at");
        if (row >= rowCount_) {
            return nullptr;
        }
        const Size cols = RowSizeImpl(row);
        if (col >= cols) {
            return nullptr;
        }
        return RowDataImpl(row) + col;
    }

    void clear() noexcept {
        DebugTouch("clear");
        DestroyAllElements();
        dataSize_ = 0;
        rowCount_ = 0;
        uniformCols_ = 0;
        if (rows_ != nullptr) {
            core_detail::FreeStorage(rows_);
            rows_ = nullptr;
            rowCap_ = 0;
        }
        mode_ = FlatLayoutMode::Empty;
    }

    bool reserveFlat(Size newCap) noexcept {
        DebugTouch("reserveFlat");
        if (newCap <= dataCap_) {
            return true;
        }
        return ReallocData(newCap);
    }

    bool reserve(Size newRowCap) noexcept {
        DebugTouch("reserve");
        if (mode_ == FlatLayoutMode::Ragged) {
            return EnsureRowMetaCap(newRowCap);
        }
        if (uniformCols_ != 0) {
            Size total = 0;
            if (flat_detail::MulOverflow(newRowCap, uniformCols_, total)) {
                return false;
            }
            return reserveFlat(total);
        }
        if (newRowCap > rowCap_) {
            rowCap_ = newRowCap;
        }
        return true;
    }

    bool resize(Size newRows) noexcept {
        DebugTouch("resize");
        if (newRows == rowCount_) {
            return true;
        }
        if (newRows == 0) {
            clear();
            return true;
        }
        if (mode_ == FlatLayoutMode::Ragged) {
            if (newRows < rowCount_) {
                for (Size r = newRows; r < rowCount_; ++r) {
                    flat_detail::DestroyElements(
                        data_, rows_[r].offset,
                        rows_[r].offset + rows_[r].size);
                }
                rowCount_ = newRows;
                if (rowCount_ == 0) {
                    clear();
                } else {
                    const flat_detail::RowMeta& last = rows_[rowCount_ - 1];
                    dataSize_ = last.offset + last.size;
                }
                return true;
            }
            if (!EnsureRowMetaCap(newRows)) {
                return false;
            }
            for (Size r = rowCount_; r < newRows; ++r) {
                rows_[r] = flat_detail::RowMeta{dataSize_, 0, 0};
            }
            rowCount_ = newRows;
            return true;
        }
        if (newRows < rowCount_) {
            Size newDataSize = 0;
            if (flat_detail::MulOverflow(newRows, uniformCols_, newDataSize)) {
                return false;
            }
            flat_detail::DestroyElements(data_, newDataSize, dataSize_);
            dataSize_ = newDataSize;
            rowCount_ = newRows;
            return true;
        }
        if (uniformCols_ != 0) {
            Size newDataSize = 0;
            if (flat_detail::MulOverflow(newRows, uniformCols_, newDataSize)) {
                return false;
            }
            if (!reserveFlat(newDataSize)) {
                return false;
            }
            flat_detail::DefaultConstructRange(data_, dataSize_, newDataSize);
            dataSize_ = newDataSize;
            rowCount_ = newRows;
            return true;
        }
        rowCount_ = newRows;
        if (rowCount_ > rowCap_) {
            rowCap_ = rowCount_;
        }
        mode_ = FlatLayoutMode::Uniform;
        return true;
    }

    bool resize(Size newRows, Size newCols) noexcept {
        DebugTouch("resize");
        Size total = 0;
        if (flat_detail::MulOverflow(newRows, newCols, total)) {
            return false;
        }
        T* newData = nullptr;
        if (total > 0) {
            newData = core_detail::AllocStorage<T>(total);
            if (newData == nullptr) {
                return false;
            }
            flat_detail::DefaultConstructRange(newData, 0, total);
        }
        DestroyAllElements();
        if (data_ != nullptr) {
            core_detail::FreeStorage(data_);
        }
        if (rows_ != nullptr) {
            core_detail::FreeStorage(rows_);
            rows_ = nullptr;
        }
        data_ = newData;
        dataSize_ = total;
        dataCap_ = total;
        rowCount_ = newRows;
        rowCap_ = newRows;
        uniformCols_ = newCols;
        mode_ = newRows == 0 ? FlatLayoutMode::Empty : FlatLayoutMode::Uniform;
        return true;
    }

    bool resize(Size newRows, Size newCols, const T& fillVal) noexcept {
        DebugTouch("resize");
        Size total = 0;
        if (flat_detail::MulOverflow(newRows, newCols, total)) {
            return false;
        }
        T temporary(fillVal);
        T* newData = nullptr;
        if (total > 0) {
            newData = core_detail::AllocStorage<T>(total);
            if (newData == nullptr) {
                return false;
            }
            for (Size i = 0; i < total; ++i) {
                (void)ftl::ConstructAt<T>(
                    static_cast<void*>(newData + i), temporary);
            }
        }
        DestroyAllElements();
        if (data_ != nullptr) {
            core_detail::FreeStorage(data_);
        }
        if (rows_ != nullptr) {
            core_detail::FreeStorage(rows_);
            rows_ = nullptr;
        }
        data_ = newData;
        dataSize_ = total;
        dataCap_ = total;
        rowCount_ = newRows;
        rowCap_ = newRows;
        uniformCols_ = newCols;
        mode_ = newRows == 0 ? FlatLayoutMode::Empty : FlatLayoutMode::Uniform;
        return true;
    }

    bool push_back() noexcept {
        DebugTouch("push_back");
        if (mode_ == FlatLayoutMode::Empty) {
            rowCount_ = 1;
            if (rowCount_ > rowCap_) {
                rowCap_ = rowCount_;
            }
            uniformCols_ = 0;
            mode_ = FlatLayoutMode::Uniform;
            return true;
        }
        if (mode_ == FlatLayoutMode::Uniform && uniformCols_ == 0) {
            ++rowCount_;
            if (rowCount_ > rowCap_) {
                rowCap_ = rowCount_;
            }
            return true;
        }
        if (!EnsureRagged()) {
            return false;
        }
        if (!EnsureRowMetaCap(rowCount_ + 1)) {
            return false;
        }
        rows_[rowCount_] = flat_detail::RowMeta{dataSize_, 0, 0};
        ++rowCount_;
        return true;
    }

    bool emplace_back() noexcept { return push_back(); }

    bool push_back(const vector<T>& row) noexcept {
        DebugTouch("push_back");
        return PushBackSlice(row.data(), row.size(), false, 0);
    }

    bool push_back(const ConstRowProxy& row) noexcept {
        DebugTouch("push_back");
        const bool aliased = (row.owner_ == this);
        return PushBackSlice(row.data(), row.size(), aliased, row.row_);
    }

    bool push_back(const RowProxy& row) noexcept {
        return push_back(ConstRowProxy(row));
    }

    bool pop_back() noexcept {
        DebugTouch("pop_back");
        if (rowCount_ == 0) {
            return false;
        }
        if (mode_ == FlatLayoutMode::Uniform) {
            const Size newSize = dataSize_ - uniformCols_;
            flat_detail::DestroyElements(data_, newSize, dataSize_);
            dataSize_ = newSize;
            --rowCount_;
            if (rowCount_ == 0) {
                uniformCols_ = 0;
                mode_ = FlatLayoutMode::Empty;
            }
            return true;
        }
        const Size lastIdx = rowCount_ - 1;
        flat_detail::DestroyElements(
            data_, rows_[lastIdx].offset,
            rows_[lastIdx].offset + rows_[lastIdx].size);
        --rowCount_;
        if (rowCount_ == 0) {
            dataSize_ = 0;
            mode_ = FlatLayoutMode::Empty;
            core_detail::FreeStorage(rows_);
            rows_ = nullptr;
            rowCap_ = 0;
        } else {
            dataSize_ = rows_[rowCount_ - 1].offset +
                        rows_[rowCount_ - 1].size;
        }
        return true;
    }

    // Packs all rows contiguously with zero slack and demotes to Uniform if
    // every row has the same length.
    bool compact() noexcept {
        DebugTouch("compact");
        if (rowCount_ == 0) {
            if (data_ != nullptr) {
                core_detail::FreeStorage(data_);
                data_ = nullptr;
            }
            if (rows_ != nullptr) {
                core_detail::FreeStorage(rows_);
                rows_ = nullptr;
            }
            dataSize_ = 0;
            dataCap_ = 0;
            rowCap_ = 0;
            uniformCols_ = 0;
            mode_ = FlatLayoutMode::Empty;
            return true;
        }
        if (mode_ == FlatLayoutMode::Uniform) {
            if (dataCap_ == dataSize_) {
                return true;
            }
            return ReallocData(dataSize_);
        }
        Size totalElems = 0;
        const Size firstLen = rows_[0].size;
        bool allEqual = true;
        for (Size r = 0; r < rowCount_; ++r) {
            if (rows_[r].size != firstLen) {
                allEqual = false;
            }
            if (flat_detail::AddOverflow(totalElems, rows_[r].size,
                                         totalElems)) {
                return false;
            }
        }
        T* newData = nullptr;
        if (totalElems > 0) {
            newData = core_detail::AllocStorage<T>(totalElems);
            if (newData == nullptr) {
                return false;
            }
        }
        Size writePos = 0;
        for (Size r = 0; r < rowCount_; ++r) {
            const Size sz = rows_[r].size;
            if (sz > 0) {
                flat_detail::RelocateForward(newData + writePos,
                                             data_ + rows_[r].offset, sz);
            }
            rows_[r].offset = writePos;
            rows_[r].cap = sz;
            writePos += sz;
        }
        if (data_ != nullptr) {
            core_detail::FreeStorage(data_);
        }
        data_ = newData;
        dataSize_ = totalElems;
        dataCap_ = totalElems;
        if (allEqual) {
            core_detail::FreeStorage(rows_);
            rows_ = nullptr;
            rowCap_ = rowCount_;
            uniformCols_ = firstLen;
            mode_ = FlatLayoutMode::Uniform;
        }
        return true;
    }

    bool shrink_to_fit() noexcept { return compact(); }

    void swap(vector& other) noexcept {
        DebugTouch("swap");
        other.DebugTouch("swap");
        ftl::Swap(data_, other.data_);
        ftl::Swap(dataSize_, other.dataSize_);
        ftl::Swap(dataCap_, other.dataCap_);
        ftl::Swap(rows_, other.rows_);
        ftl::Swap(rowCount_, other.rowCount_);
        ftl::Swap(rowCap_, other.rowCap_);
        ftl::Swap(uniformCols_, other.uniformCols_);
        ftl::Swap(mode_, other.mode_);
        FTL_CORE_DEBUG_SWAP(other);
    }

private:
    void DebugTouch(const char* op) const noexcept {
        FTL_CORE_DEBUG_TOUCH(Vector, op);
    }

    void ResetEmptyFields() noexcept {
        data_ = nullptr;
        dataSize_ = 0;
        dataCap_ = 0;
        rows_ = nullptr;
        rowCount_ = 0;
        rowCap_ = 0;
        uniformCols_ = 0;
        mode_ = FlatLayoutMode::Empty;
    }

    Size RowSizeImpl(Size row) const noexcept {
        return mode_ == FlatLayoutMode::Ragged ? rows_[row].size : uniformCols_;
    }

    Size RowCapImpl(Size row) const noexcept {
        return mode_ == FlatLayoutMode::Ragged ? rows_[row].cap : uniformCols_;
    }

    const T* RowDataImpl(Size row) const noexcept {
        if (mode_ == FlatLayoutMode::Ragged) {
            return data_ + rows_[row].offset;
        }
        return data_ + row * uniformCols_;
    }

    T* RowDataMutableImpl(Size row) noexcept {
        if (mode_ == FlatLayoutMode::Ragged) {
            return data_ + rows_[row].offset;
        }
        return data_ + row * uniformCols_;
    }

    Size LogicalFlatEnd() const noexcept {
        if (mode_ == FlatLayoutMode::Ragged && rowCount_ > 0) {
            const flat_detail::RowMeta& last = rows_[rowCount_ - 1];
            return last.offset + last.cap;
        }
        return dataSize_;
    }

    void DestroyAllElements() noexcept {
        if (data_ == nullptr || rowCount_ == 0) {
            return;
        }
        if (mode_ == FlatLayoutMode::Ragged) {
            for (Size r = 0; r < rowCount_; ++r) {
                flat_detail::DestroyElements(
                    data_, rows_[r].offset, rows_[r].offset + rows_[r].size);
            }
        } else {
            flat_detail::DestroyElements(data_, 0, dataSize_);
        }
    }

    void Release() noexcept {
        DestroyAllElements();
        if (data_ != nullptr) {
            core_detail::FreeStorage(data_);
        }
        if (rows_ != nullptr) {
            core_detail::FreeStorage(rows_);
        }
        ResetEmptyFields();
    }

    bool EnsureRowMetaCap(Size needed) noexcept {
        if (needed <= rowCap_ && rows_ != nullptr) {
            return true;
        }
        const Size newCap = flat_detail::NextCap(rows_ ? rowCap_ : 0, needed);
        flat_detail::RowMeta* newRows =
            core_detail::AllocStorage<flat_detail::RowMeta>(newCap);
        if (newRows == nullptr) {
            return false;
        }
        if (rows_ != nullptr) {
            ftl::mem::Copy(newRows, rows_,
                           rowCount_ * sizeof(flat_detail::RowMeta));
            core_detail::FreeStorage(rows_);
        }
        rows_ = newRows;
        rowCap_ = newCap;
        return true;
    }

    bool EnsureRagged() noexcept {
        if (mode_ == FlatLayoutMode::Ragged) {
            return true;
        }
        const Size targetCap = flat_detail::NextCap(0, rowCount_ == 0 ? 4 : rowCount_);
        flat_detail::RowMeta* newRows =
            core_detail::AllocStorage<flat_detail::RowMeta>(targetCap);
        if (newRows == nullptr) {
            return false;
        }
        for (Size r = 0; r < rowCount_; ++r) {
            newRows[r] = flat_detail::RowMeta{r * uniformCols_,
                                              uniformCols_, uniformCols_};
        }
        rows_ = newRows;
        rowCap_ = targetCap;
        uniformCols_ = 0;
        mode_ = FlatLayoutMode::Ragged;
        return true;
    }

    bool ReallocData(Size newCap) noexcept {
        if (newCap == 0) {
            if (data_ != nullptr) {
                core_detail::FreeStorage(data_);
                data_ = nullptr;
            }
            dataCap_ = 0;
            return true;
        }
        T* newData = core_detail::AllocStorage<T>(newCap);
        if (newData == nullptr) {
            return false;
        }
        if (data_ != nullptr) {
            if constexpr (ftl::IsTriviallyCopyableV<T> &&
                          flat_detail::kImplicit<T>) {
                const Size end = LogicalFlatEnd();
                if (end > 0) {
                    ftl::mem::Copy(newData, data_, end * sizeof(T));
                }
            } else if (mode_ == FlatLayoutMode::Ragged) {
                for (Size r = 0; r < rowCount_; ++r) {
                    if (rows_[r].size > 0) {
                        flat_detail::RelocateForward(
                            newData + rows_[r].offset,
                            data_ + rows_[r].offset, rows_[r].size);
                    }
                }
            } else {
                flat_detail::RelocateForward(newData, data_, dataSize_);
            }
            core_detail::FreeStorage(data_);
        }
        data_ = newData;
        dataCap_ = newCap;
        return true;
    }

    bool EnsureRowSlack(Size row, Size neededCap) noexcept {
        if (!EnsureRagged()) {
            return false;
        }
        flat_detail::RowMeta& rm = rows_[row];
        if (neededCap <= rm.cap) {
            return true;
        }
        const Size newRowCap = flat_detail::NextCap(rm.cap, neededCap);
        const Size delta = newRowCap - rm.cap;
        const Size logicalEnd = LogicalFlatEnd();
        Size newEnd = 0;
        if (flat_detail::AddOverflow(logicalEnd, delta, newEnd)) {
            return false;
        }
        const Size tailStart = rm.offset + rm.cap;
        if (newEnd > dataCap_) {
            const Size newDataCap = flat_detail::NextCap(dataCap_, newEnd);
            T* newData = core_detail::AllocStorage<T>(newDataCap);
            if (newData == nullptr) {
                return false;
            }
            if (data_ != nullptr) {
                if constexpr (ftl::IsTriviallyCopyableV<T> &&
                              flat_detail::kImplicit<T>) {
                    if (row + 1 == rowCount_) {
                        if (logicalEnd > 0) {
                            ftl::mem::Copy(newData, data_,
                                           logicalEnd * sizeof(T));
                        }
                    } else {
                        const Size prefixEnd = rm.offset + rm.size;
                        if (prefixEnd > 0) {
                            ftl::mem::Copy(newData, data_,
                                           prefixEnd * sizeof(T));
                        }
                        const Size tailOff = rm.offset + rm.cap;
                        if (logicalEnd > tailOff) {
                            ftl::mem::Copy(newData + tailOff + delta,
                                           data_ + tailOff,
                                           (logicalEnd - tailOff) * sizeof(T));
                        }
                    }
                } else {
                    for (Size r = 0; r < rowCount_; ++r) {
                        const Size sz = rows_[r].size;
                        if (sz == 0) {
                            continue;
                        }
                        const Size dstOff =
                            r > row ? rows_[r].offset + delta : rows_[r].offset;
                        flat_detail::RelocateForward(newData + dstOff,
                                                     data_ + rows_[r].offset, sz);
                    }
                }
                core_detail::FreeStorage(data_);
            }
            data_ = newData;
            dataCap_ = newDataCap;
        } else if (row + 1 < rowCount_) {
            for (Size r = rowCount_; r > row + 1; --r) {
                const Size idx = r - 1;
                const Size sz = rows_[idx].size;
                if (sz > 0) {
                    flat_detail::RelocateBackward(
                        data_ + rows_[idx].offset + delta,
                        data_ + rows_[idx].offset, sz);
                }
            }
        }
        (void)tailStart;
        for (Size r = row + 1; r < rowCount_; ++r) {
            rows_[r].offset += delta;
        }
        rm.cap = newRowCap;
        if (row + 1 == rowCount_) {
            dataSize_ = rm.offset + rm.size;
        } else {
            dataSize_ = rows_[rowCount_ - 1].offset +
                        rows_[rowCount_ - 1].size;
        }
        return true;
    }

    bool PushBackSlice(const T* src, Size count, bool aliased,
                       Size srcRow) noexcept {
        if (mode_ == FlatLayoutMode::Empty) {
            if (count > 0) {
                T* newData = core_detail::AllocStorage<T>(count);
                if (newData == nullptr) {
                    return false;
                }
                flat_detail::CopyElements(newData, src, count);
                data_ = newData;
                dataCap_ = count;
                dataSize_ = count;
            }
            rowCount_ = 1;
            rowCap_ = 1;
            uniformCols_ = count;
            mode_ = FlatLayoutMode::Uniform;
            return true;
        }
        if (mode_ == FlatLayoutMode::Uniform && count == uniformCols_) {
            Size newTotal = 0;
            if (flat_detail::AddOverflow(dataSize_, count, newTotal)) {
                return false;
            }
            if (count > 0) {
                vector<T> staged;
                const T* copySrc = src;
                if (aliased) {
                    if (!staged.reserve(count)) {
                        return false;
                    }
                    for (Size i = 0; i < count; ++i) {
                        if (!staged.push_back(src[i])) {
                            return false;
                        }
                    }
                    copySrc = staged.data();
                }
                if (newTotal > dataCap_) {
                    const Size newCap = flat_detail::NextCap(dataCap_, newTotal);
                    if (!ReallocData(newCap)) {
                        return false;
                    }
                }
                flat_detail::CopyElements(data_ + dataSize_, copySrc, count);
            }
            dataSize_ = newTotal;
            ++rowCount_;
            return true;
        }
        vector<T> staged;
        const T* copySrc = src;
        if (aliased && count > 0) {
            if (!staged.reserve(count)) {
                return false;
            }
            const T* realSrc = RowDataImpl(srcRow);
            for (Size i = 0; i < count; ++i) {
                if (!staged.push_back(realSrc[i])) {
                    return false;
                }
            }
            copySrc = staged.data();
        }
        if (!EnsureRagged()) {
            return false;
        }
        if (!EnsureRowMetaCap(rowCount_ + 1)) {
            return false;
        }
        const Size startOffset = LogicalFlatEnd();
        Size newEnd = 0;
        if (flat_detail::AddOverflow(startOffset, count, newEnd)) {
            return false;
        }
        if (newEnd > dataCap_) {
            const Size newCap = flat_detail::NextCap(dataCap_, newEnd);
            if (!ReallocData(newCap)) {
                return false;
            }
        }
        if (count > 0) {
            flat_detail::CopyElements(data_ + startOffset, copySrc, count);
        }
        rows_[rowCount_] = flat_detail::RowMeta{startOffset, count, count};
        ++rowCount_;
        dataSize_ = newEnd;
        return true;
    }

    bool RowPushBack(Size row, const T& value) noexcept {
        const T* valPtr = &value;
        const bool maybeAliased =
            data_ != nullptr &&
            reinterpret_cast<UintPtr>(valPtr) >=
                reinterpret_cast<UintPtr>(data_) &&
            reinterpret_cast<UintPtr>(valPtr) <
                reinterpret_cast<UintPtr>(data_ + dataCap_);
        if (maybeAliased) {
            T tmp(value);
            return RowPushBackMove(row, ftl::Move(tmp));
        }
        if (!EnsureRagged()) {
            return false;
        }
        if (rows_[row].size == kInvalidIndex) {
            return false;
        }
        if (!EnsureRowSlack(row, rows_[row].size + 1)) {
            return false;
        }
        flat_detail::RowMeta& rm = rows_[row];
        (void)ftl::ConstructAt<T>(
            static_cast<void*>(data_ + rm.offset + rm.size), value);
        ++rm.size;
        if (row + 1 == rowCount_) {
            dataSize_ = rm.offset + rm.size;
        }
        return true;
    }

    bool RowPushBackMove(Size row, T&& value) noexcept {
        T tmp(ftl::Move(value));
        if (!EnsureRagged()) {
            return false;
        }
        if (rows_[row].size == kInvalidIndex) {
            return false;
        }
        if (!EnsureRowSlack(row, rows_[row].size + 1)) {
            return false;
        }
        flat_detail::RowMeta& rm = rows_[row];
        flat_detail::MoveConstructOne(data_ + rm.offset + rm.size, tmp);
        ++rm.size;
        if (row + 1 == rowCount_) {
            dataSize_ = rm.offset + rm.size;
        }
        return true;
    }

    bool RowPopBack(Size row) noexcept {
        if (!EnsureRagged()) {
            return false;
        }
        flat_detail::RowMeta& rm = rows_[row];
        if (rm.size == 0) {
            return false;
        }
        flat_detail::DestroyElements(data_, rm.offset + rm.size - 1,
                                     rm.offset + rm.size);
        --rm.size;
        if (row + 1 == rowCount_) {
            dataSize_ = rm.offset + rm.size;
        }
        return true;
    }

    void RowClear(Size row) noexcept {
        if (!EnsureRagged()) {
            return;
        }
        flat_detail::RowMeta& rm = rows_[row];
        flat_detail::DestroyElements(data_, rm.offset, rm.offset + rm.size);
        rm.size = 0;
        if (row + 1 == rowCount_) {
            dataSize_ = rm.offset;
        }
    }

    bool RowReserve(Size row, Size newCap) noexcept {
        if (mode_ == FlatLayoutMode::Uniform && newCap <= uniformCols_) {
            return true;
        }
        return EnsureRowSlack(row, newCap);
    }

    bool RowResize(Size row, Size newSize) noexcept {
        const Size cur = RowSizeImpl(row);
        if (newSize == cur) {
            return true;
        }
        if (!EnsureRagged()) {
            return false;
        }
        if (newSize < cur) {
            flat_detail::RowMeta& rm = rows_[row];
            flat_detail::DestroyElements(data_, rm.offset + newSize,
                                         rm.offset + cur);
            rm.size = newSize;
            if (row + 1 == rowCount_) {
                dataSize_ = rm.offset + rm.size;
            }
            return true;
        }
        if (!EnsureRowSlack(row, newSize)) {
            return false;
        }
        flat_detail::RowMeta& rm = rows_[row];
        flat_detail::DefaultConstructRange(data_, rm.offset + cur,
                                           rm.offset + newSize);
        rm.size = newSize;
        if (row + 1 == rowCount_) {
            dataSize_ = rm.offset + rm.size;
        }
        return true;
    }

    bool RowResizeFill(Size row, Size newSize, const T& fillVal) noexcept {
        const Size cur = RowSizeImpl(row);
        if (newSize == cur) {
            return true;
        }
        T tmp(fillVal);
        if (!EnsureRagged()) {
            return false;
        }
        if (newSize < cur) {
            flat_detail::RowMeta& rm = rows_[row];
            flat_detail::DestroyElements(data_, rm.offset + newSize,
                                         rm.offset + cur);
            rm.size = newSize;
            if (row + 1 == rowCount_) {
                dataSize_ = rm.offset + rm.size;
            }
            return true;
        }
        if (!EnsureRowSlack(row, newSize)) {
            return false;
        }
        flat_detail::RowMeta& rm = rows_[row];
        for (Size i = cur; i < newSize; ++i) {
            (void)ftl::ConstructAt<T>(
                static_cast<void*>(data_ + rm.offset + i), tmp);
        }
        rm.size = newSize;
        if (row + 1 == rowCount_) {
            dataSize_ = rm.offset + rm.size;
        }
        return true;
    }

    bool RowAssign(Size row, const T* src, Size count) noexcept {
        if (mode_ == FlatLayoutMode::Uniform && count == uniformCols_) {
            T* dst = RowDataMutableImpl(row);
            flat_detail::DestroyElements(dst, 0, count);
            flat_detail::CopyElements(dst, src, count);
            return true;
        }
        if (!EnsureRagged()) {
            return false;
        }
        if (!EnsureRowSlack(row, count)) {
            return false;
        }
        flat_detail::RowMeta& rm = rows_[row];
        flat_detail::DestroyElements(data_, rm.offset, rm.offset + rm.size);
        flat_detail::CopyElements(data_ + rm.offset, src, count);
        rm.size = count;
        if (row + 1 == rowCount_) {
            dataSize_ = rm.offset + rm.size;
        }
        return true;
    }

    bool RowAssignFromRow(Size dstRow, const vector* srcOwner,
                          Size srcRow) noexcept {
        const Size count = srcOwner->RowSizeImpl(srcRow);
        if (srcOwner == this && count > 0) {
            vector<T> staged;
            if (!staged.reserve(count)) {
                return false;
            }
            const T* s = srcOwner->RowDataImpl(srcRow);
            for (Size i = 0; i < count; ++i) {
                if (!staged.push_back(s[i])) {
                    return false;
                }
            }
            return RowAssign(dstRow, staged.data(), count);
        }
        return RowAssign(dstRow, srcOwner->RowDataImpl(srcRow), count);
    }

    bool CopyFrom(const vector& other) noexcept {
        clear();
        if (other.rowCount_ == 0) {
            return true;
        }
        if (other.mode_ == FlatLayoutMode::Uniform) {
            const Size total = other.dataSize_;
            if (total > 0) {
                T* newData = core_detail::AllocStorage<T>(total);
                if (newData == nullptr) {
                    return false;
                }
                flat_detail::CopyElements(newData, other.data_, total);
                data_ = newData;
                dataSize_ = total;
                dataCap_ = total;
            }
            rowCount_ = other.rowCount_;
            rowCap_ = other.rowCount_;
            uniformCols_ = other.uniformCols_;
            mode_ = FlatLayoutMode::Uniform;
            return true;
        }
        Size totalElems = 0;
        for (Size r = 0; r < other.rowCount_; ++r) {
            if (flat_detail::AddOverflow(totalElems, other.rows_[r].size,
                                         totalElems)) {
                return false;
            }
        }
        flat_detail::RowMeta* newRows =
            core_detail::AllocStorage<flat_detail::RowMeta>(other.rowCount_);
        if (newRows == nullptr) {
            return false;
        }
        T* newData = nullptr;
        if (totalElems > 0) {
            newData = core_detail::AllocStorage<T>(totalElems);
            if (newData == nullptr) {
                core_detail::FreeStorage(newRows);
                return false;
            }
        }
        Size pos = 0;
        for (Size r = 0; r < other.rowCount_; ++r) {
            const Size sz = other.rows_[r].size;
            if (sz > 0) {
                flat_detail::CopyElements(
                    newData + pos, other.data_ + other.rows_[r].offset, sz);
            }
            newRows[r] = flat_detail::RowMeta{pos, sz, sz};
            pos += sz;
        }
        data_ = newData;
        dataSize_ = totalElems;
        dataCap_ = totalElems;
        rows_ = newRows;
        rowCount_ = other.rowCount_;
        rowCap_ = other.rowCount_;
        uniformCols_ = 0;
        mode_ = FlatLayoutMode::Ragged;
        return true;
    }

    T* data_ = nullptr;
    Size dataSize_ = 0;
    Size dataCap_ = 0;
    flat_detail::RowMeta* rows_ = nullptr;
    Size rowCount_ = 0;
    Size rowCap_ = 0;
    Size uniformCols_ = 0;
    FlatLayoutMode mode_ = FlatLayoutMode::Empty;
    FTL_CORE_DEBUG_OWNER_FIELD
};

// 3D flattened specialization: ftl::vector<ftl::vector<ftl::vector<T>>>.
// Single contiguous 1D T* data_ buffer; zero metadata allocation when Uniform.
template <typename T>
    requires (!IsVectorSpecialization<T>::value)
class vector<vector<vector<T>>> {
public:
    static_assert(!ftl::IsReference<T>::value && !ftl::IsVoid<T>::value,
                  "3D nested vector value type must be an object type");

    using SizeType = Size;
    using ElementType = T;

    class ConstRowProxy {
    public:
        ConstRowProxy(const vector* owner, Size z, Size y) noexcept
            : owner_(owner), z_(z), y_(y) {}
        Size size() const noexcept { return owner_->RowLen(z_, y_); }
        bool empty() const noexcept { return size() == 0; }
        const T* data() const noexcept { return owner_->RowPtr(z_, y_); }
        const T* begin() const noexcept { return data(); }
        const T* end() const noexcept { return data() + size(); }
        const T& operator[](Size x) const noexcept { return data()[x]; }
        const T* at(Size x) const noexcept {
            return x >= size() ? nullptr : data() + x;
        }
        const T& front() const noexcept { return data()[0]; }
        const T& back() const noexcept { return data()[size() - 1]; }

    private:
        const vector* owner_ = nullptr;
        Size z_ = 0;
        Size y_ = 0;
    };

    class RowProxy {
    public:
        RowProxy(vector* owner, Size z, Size y) noexcept
            : owner_(owner), z_(z), y_(y) {}
        Size size() const noexcept { return owner_->RowLen(z_, y_); }
        bool empty() const noexcept { return size() == 0; }
        T* data() noexcept { return owner_->RowPtrMut(z_, y_); }
        const T* data() const noexcept { return owner_->RowPtr(z_, y_); }
        T* begin() noexcept { return data(); }
        T* end() noexcept { return data() + size(); }
        const T* begin() const noexcept { return data(); }
        const T* end() const noexcept { return data() + size(); }
        T& operator[](Size x) noexcept { return data()[x]; }
        const T& operator[](Size x) const noexcept { return data()[x]; }
        T* at(Size x) noexcept { return x >= size() ? nullptr : data() + x; }
        const T* at(Size x) const noexcept {
            return x >= size() ? nullptr : data() + x;
        }
        bool push_back(const T& value) noexcept {
            return owner_->RowPushBack(z_, y_, value);
        }
        bool pop_back() noexcept { return owner_->RowPopBack(z_, y_); }
        void clear() noexcept { owner_->RowClear(z_, y_); }
        operator ConstRowProxy() const noexcept {
            return ConstRowProxy(owner_, z_, y_);
        }

    private:
        vector* owner_ = nullptr;
        Size z_ = 0;
        Size y_ = 0;
    };

    class ConstPlaneProxy {
    public:
        ConstPlaneProxy(const vector* owner, Size z) noexcept
            : owner_(owner), z_(z) {}
        Size size() const noexcept { return owner_->PlaneRows(z_); }
        bool empty() const noexcept { return size() == 0; }
        ConstRowProxy operator[](Size y) const noexcept {
            return ConstRowProxy(owner_, z_, y);
        }

    private:
        const vector* owner_ = nullptr;
        Size z_ = 0;
    };

    class PlaneProxy {
    public:
        PlaneProxy(vector* owner, Size z) noexcept : owner_(owner), z_(z) {}
        Size size() const noexcept { return owner_->PlaneRows(z_); }
        bool empty() const noexcept { return size() == 0; }
        RowProxy operator[](Size y) noexcept {
            return RowProxy(owner_, z_, y);
        }
        ConstRowProxy operator[](Size y) const noexcept {
            return ConstRowProxy(owner_, z_, y);
        }
        operator ConstPlaneProxy() const noexcept {
            return ConstPlaneProxy(owner_, z_);
        }

    private:
        vector* owner_ = nullptr;
        Size z_ = 0;
    };

    vector() noexcept = default;
    vector(Size d, Size r, Size c) noexcept { (void)resize(d, r, c); }
    vector(Size d, Size r, Size c, const T& fillVal) noexcept {
        (void)resize(d, r, c, fillVal);
    }
    vector(const vector& other) noexcept {
        other.DebugTouch("copy");
        (void)CopyFrom(other);
    }
    vector(vector&& other) noexcept
        : data_(other.data_),
          dataSize_(other.dataSize_),
          dataCap_(other.dataCap_),
          planes_(other.planes_),
          rowMetas_(other.rowMetas_),
          planeCount_(other.planeCount_),
          rowMetaCount_(other.rowMetaCount_),
          uniformRows_(other.uniformRows_),
          uniformCols_(other.uniformCols_),
          mode_(other.mode_) {
        other.ResetEmpty();
        FTL_CORE_DEBUG_TAKE(other);
    }
    ~vector() noexcept {
        DebugTouch("destroy");
        Release();
    }

    vector& operator=(const vector& other) noexcept {
        DebugTouch("copy assign");
        if (this == &other) {
            return *this;
        }
        other.DebugTouch("copy assign");
        vector copy;
        if (!copy.CopyFrom(other)) {
            return *this;
        }
        swap(copy);
        FTL_CORE_DEBUG_TAKE(copy);
        FTL_CORE_DEBUG_CLAIM();
        return *this;
    }

    vector& operator=(vector&& other) noexcept {
        DebugTouch("move assign");
        if (this == &other) {
            return *this;
        }
        Release();
        data_ = other.data_;
        dataSize_ = other.dataSize_;
        dataCap_ = other.dataCap_;
        planes_ = other.planes_;
        rowMetas_ = other.rowMetas_;
        planeCount_ = other.planeCount_;
        rowMetaCount_ = other.rowMetaCount_;
        uniformRows_ = other.uniformRows_;
        uniformCols_ = other.uniformCols_;
        mode_ = other.mode_;
        other.ResetEmpty();
        FTL_CORE_DEBUG_TAKE(other);
        FTL_CORE_DEBUG_CLAIM();
        return *this;
    }

#ifndef NDEBUG
    void DebugDetachOwner() noexcept { FTL_CORE_DEBUG_FORGET(); }
#endif

    Size size() const noexcept { return planeCount_; }
    Size depth() const noexcept { return planeCount_; }
    Size rows() const noexcept { return uniformRows_; }
    Size cols() const noexcept { return uniformCols_; }
    bool empty() const noexcept { return planeCount_ == 0; }
    Size flatSize() const noexcept { return dataSize_; }
    Size flatCapacity() const noexcept { return dataCap_; }
    T* flatData() noexcept { return data_; }
    const T* flatData() const noexcept { return data_; }
    bool isUniform() const noexcept {
        return mode_ == FlatLayoutMode::Uniform ||
               mode_ == FlatLayoutMode::Empty;
    }
    FlatLayoutMode layoutMode() const noexcept { return mode_; }

    PlaneProxy operator[](Size z) noexcept {
        DebugTouch("operator[]");
        return PlaneProxy(this, z);
    }
    ConstPlaneProxy operator[](Size z) const noexcept {
        DebugTouch("operator[]");
        return ConstPlaneProxy(this, z);
    }

    T& operator()(Size z, Size y, Size x) noexcept {
        return RowPtrMut(z, y)[x];
    }
    const T& operator()(Size z, Size y, Size x) const noexcept {
        return RowPtr(z, y)[x];
    }

    T* at(Size z, Size y, Size x) noexcept {
        if (z >= planeCount_ || y >= PlaneRows(z) || x >= RowLen(z, y)) {
            return nullptr;
        }
        return RowPtrMut(z, y) + x;
    }
    const T* at(Size z, Size y, Size x) const noexcept {
        if (z >= planeCount_ || y >= PlaneRows(z) || x >= RowLen(z, y)) {
            return nullptr;
        }
        return RowPtr(z, y) + x;
    }

    void clear() noexcept {
        DestroyAll();
        if (planes_ != nullptr) {
            core_detail::FreeStorage(planes_);
            planes_ = nullptr;
        }
        if (rowMetas_ != nullptr) {
            core_detail::FreeStorage(rowMetas_);
            rowMetas_ = nullptr;
        }
        dataSize_ = 0;
        planeCount_ = 0;
        rowMetaCount_ = 0;
        uniformRows_ = 0;
        uniformCols_ = 0;
        mode_ = FlatLayoutMode::Empty;
    }

    bool resize(Size d, Size r, Size c) noexcept {
        Size dr = 0;
        Size total = 0;
        if (flat_detail::MulOverflow(d, r, dr) ||
            flat_detail::MulOverflow(dr, c, total)) {
            return false;
        }
        T* newData = nullptr;
        if (total > 0) {
            newData = core_detail::AllocStorage<T>(total);
            if (newData == nullptr) {
                return false;
            }
            flat_detail::DefaultConstructRange(newData, 0, total);
        }
        Release();
        data_ = newData;
        dataSize_ = total;
        dataCap_ = total;
        planeCount_ = d;
        uniformRows_ = r;
        uniformCols_ = c;
        mode_ = d == 0 ? FlatLayoutMode::Empty : FlatLayoutMode::Uniform;
        return true;
    }

    bool resize(Size d, Size r, Size c, const T& fillVal) noexcept {
        Size dr = 0;
        Size total = 0;
        if (flat_detail::MulOverflow(d, r, dr) ||
            flat_detail::MulOverflow(dr, c, total)) {
            return false;
        }
        T tmp(fillVal);
        T* newData = nullptr;
        if (total > 0) {
            newData = core_detail::AllocStorage<T>(total);
            if (newData == nullptr) {
                return false;
            }
            for (Size i = 0; i < total; ++i) {
                (void)ftl::ConstructAt<T>(
                    static_cast<void*>(newData + i), tmp);
            }
        }
        Release();
        data_ = newData;
        dataSize_ = total;
        dataCap_ = total;
        planeCount_ = d;
        uniformRows_ = r;
        uniformCols_ = c;
        mode_ = d == 0 ? FlatLayoutMode::Empty : FlatLayoutMode::Uniform;
        return true;
    }

    bool compact() noexcept {
        if (planeCount_ == 0) {
            Release();
            return true;
        }
        if (mode_ == FlatLayoutMode::Uniform) {
            if (dataCap_ == dataSize_) {
                return true;
            }
            T* newData = dataSize_ > 0 ? core_detail::AllocStorage<T>(dataSize_) : nullptr;
            if (dataSize_ > 0 && newData == nullptr) {
                return false;
            }
            if (dataSize_ > 0) {
                flat_detail::RelocateForward(newData, data_, dataSize_);
            }
            if (data_ != nullptr) {
                core_detail::FreeStorage(data_);
            }
            data_ = newData;
            dataCap_ = dataSize_;
            return true;
        }
        Size total = 0;
        const Size firstRows = planes_[0].rowCount;
        const Size firstCols = firstRows > 0 ? rowMetas_[planes_[0].rowOffset].size : 0;
        bool allEqual = true;
        for (Size z = 0; z < planeCount_; ++z) {
            if (planes_[z].rowCount != firstRows) {
                allEqual = false;
            }
            for (Size y = 0; y < planes_[z].rowCount; ++y) {
                const Size len = rowMetas_[planes_[z].rowOffset + y].size;
                if (len != firstCols) {
                    allEqual = false;
                }
                if (flat_detail::AddOverflow(total, len, total)) {
                    return false;
                }
            }
        }
        T* newData = total > 0 ? core_detail::AllocStorage<T>(total) : nullptr;
        if (total > 0 && newData == nullptr) {
            return false;
        }
        Size pos = 0;
        for (Size z = 0; z < planeCount_; ++z) {
            for (Size y = 0; y < planes_[z].rowCount; ++y) {
                flat_detail::RowMeta& rm = rowMetas_[planes_[z].rowOffset + y];
                if (rm.size > 0) {
                    flat_detail::RelocateForward(newData + pos, data_ + rm.offset, rm.size);
                }
                rm.offset = pos;
                rm.cap = rm.size;
                pos += rm.size;
            }
        }
        if (data_ != nullptr) {
            core_detail::FreeStorage(data_);
        }
        data_ = newData;
        dataSize_ = total;
        dataCap_ = total;
        if (allEqual) {
            core_detail::FreeStorage(planes_);
            core_detail::FreeStorage(rowMetas_);
            planes_ = nullptr;
            rowMetas_ = nullptr;
            rowMetaCount_ = 0;
            uniformRows_ = firstRows;
            uniformCols_ = firstCols;
            mode_ = FlatLayoutMode::Uniform;
        }
        return true;
    }

    void swap(vector& other) noexcept {
        DebugTouch("swap");
        other.DebugTouch("swap");
        ftl::Swap(data_, other.data_);
        ftl::Swap(dataSize_, other.dataSize_);
        ftl::Swap(dataCap_, other.dataCap_);
        ftl::Swap(planes_, other.planes_);
        ftl::Swap(rowMetas_, other.rowMetas_);
        ftl::Swap(planeCount_, other.planeCount_);
        ftl::Swap(rowMetaCount_, other.rowMetaCount_);
        ftl::Swap(uniformRows_, other.uniformRows_);
        ftl::Swap(uniformCols_, other.uniformCols_);
        ftl::Swap(mode_, other.mode_);
        FTL_CORE_DEBUG_SWAP(other);
    }

private:
    void DebugTouch(const char* op) const noexcept {
        FTL_CORE_DEBUG_TOUCH(Vector, op);
    }
    void ResetEmpty() noexcept {
        data_ = nullptr;
        dataSize_ = 0;
        dataCap_ = 0;
        planes_ = nullptr;
        rowMetas_ = nullptr;
        planeCount_ = 0;
        rowMetaCount_ = 0;
        uniformRows_ = 0;
        uniformCols_ = 0;
        mode_ = FlatLayoutMode::Empty;
    }
    Size PlaneRows(Size z) const noexcept {
        return mode_ == FlatLayoutMode::Ragged ? planes_[z].rowCount : uniformRows_;
    }
    Size RowLen(Size z, Size y) const noexcept {
        if (mode_ == FlatLayoutMode::Ragged) {
            return rowMetas_[planes_[z].rowOffset + y].size;
        }
        return uniformCols_;
    }
    const T* RowPtr(Size z, Size y) const noexcept {
        if (mode_ == FlatLayoutMode::Ragged) {
            return data_ + rowMetas_[planes_[z].rowOffset + y].offset;
        }
        return data_ + (z * uniformRows_ + y) * uniformCols_;
    }
    T* RowPtrMut(Size z, Size y) noexcept {
        if (mode_ == FlatLayoutMode::Ragged) {
            return data_ + rowMetas_[planes_[z].rowOffset + y].offset;
        }
        return data_ + (z * uniformRows_ + y) * uniformCols_;
    }
    void DestroyAll() noexcept {
        if (data_ == nullptr || planeCount_ == 0) {
            return;
        }
        if (mode_ == FlatLayoutMode::Ragged) {
            for (Size i = 0; i < rowMetaCount_; ++i) {
                flat_detail::DestroyElements(
                    data_, rowMetas_[i].offset,
                    rowMetas_[i].offset + rowMetas_[i].size);
            }
        } else {
            flat_detail::DestroyElements(data_, 0, dataSize_);
        }
    }
    void Release() noexcept {
        DestroyAll();
        if (data_ != nullptr) {
            core_detail::FreeStorage(data_);
        }
        if (planes_ != nullptr) {
            core_detail::FreeStorage(planes_);
        }
        if (rowMetas_ != nullptr) {
            core_detail::FreeStorage(rowMetas_);
        }
        ResetEmpty();
    }
    bool EnsureRagged() noexcept {
        if (mode_ == FlatLayoutMode::Ragged) {
            return true;
        }
        if (planeCount_ == 0) {
            return false;
        }
        Size totalRows = 0;
        if (flat_detail::MulOverflow(planeCount_, uniformRows_, totalRows)) {
            return false;
        }
        flat_detail::PlaneMeta* pm =
            core_detail::AllocStorage<flat_detail::PlaneMeta>(planeCount_);
        if (pm == nullptr) {
            return false;
        }
        flat_detail::RowMeta* rm =
            totalRows > 0
                ? core_detail::AllocStorage<flat_detail::RowMeta>(totalRows)
                : nullptr;
        if (totalRows > 0 && rm == nullptr) {
            core_detail::FreeStorage(pm);
            return false;
        }
        for (Size z = 0; z < planeCount_; ++z) {
            pm[z] = flat_detail::PlaneMeta{z * uniformRows_, uniformRows_,
                                           uniformRows_};
            for (Size y = 0; y < uniformRows_; ++y) {
                const Size idx = z * uniformRows_ + y;
                rm[idx] = flat_detail::RowMeta{idx * uniformCols_,
                                               uniformCols_, uniformCols_};
            }
        }
        planes_ = pm;
        rowMetas_ = rm;
        rowMetaCount_ = totalRows;
        uniformRows_ = 0;
        uniformCols_ = 0;
        mode_ = FlatLayoutMode::Ragged;
        return true;
    }
    bool RowPushBack(Size z, Size y, const T& value) noexcept {
        T tmp(value);
        if (!EnsureRagged()) {
            return false;
        }
        const Size globalRow = planes_[z].rowOffset + y;
        flat_detail::RowMeta& rm = rowMetas_[globalRow];
        if (rm.size == kInvalidIndex) {
            return false;
        }
        if (rm.size == rm.cap) {
            const Size newRowCap = flat_detail::NextCap(rm.cap, rm.size + 1);
            const Size delta = newRowCap - rm.cap;
            Size newEnd = 0;
            if (flat_detail::AddOverflow(
                    rowMetas_[rowMetaCount_ - 1].offset +
                        rowMetas_[rowMetaCount_ - 1].cap,
                    delta, newEnd)) {
                return false;
            }
            if (newEnd > dataCap_) {
                const Size newDataCap = flat_detail::NextCap(dataCap_, newEnd);
                T* newData = core_detail::AllocStorage<T>(newDataCap);
                if (newData == nullptr) {
                    return false;
                }
                for (Size i = 0; i < rowMetaCount_; ++i) {
                    if (rowMetas_[i].size > 0) {
                        const Size dstOff = i > globalRow
                                                ? rowMetas_[i].offset + delta
                                                : rowMetas_[i].offset;
                        flat_detail::RelocateForward(
                            newData + dstOff, data_ + rowMetas_[i].offset,
                            rowMetas_[i].size);
                    }
                }
                if (data_ != nullptr) {
                    core_detail::FreeStorage(data_);
                }
                data_ = newData;
                dataCap_ = newDataCap;
            } else {
                for (Size i = rowMetaCount_; i > globalRow + 1; --i) {
                    const Size idx = i - 1;
                    if (rowMetas_[idx].size > 0) {
                        flat_detail::RelocateBackward(
                            data_ + rowMetas_[idx].offset + delta,
                            data_ + rowMetas_[idx].offset, rowMetas_[idx].size);
                    }
                }
            }
            for (Size i = globalRow + 1; i < rowMetaCount_; ++i) {
                rowMetas_[i].offset += delta;
            }
            rm.cap = newRowCap;
        }
        flat_detail::MoveConstructOne(data_ + rm.offset + rm.size, tmp);
        ++rm.size;
        dataSize_ = rowMetas_[rowMetaCount_ - 1].offset +
                    rowMetas_[rowMetaCount_ - 1].size;
        return true;
    }
    bool RowPopBack(Size z, Size y) noexcept {
        if (!EnsureRagged()) {
            return false;
        }
        const Size globalRow = planes_[z].rowOffset + y;
        flat_detail::RowMeta& rm = rowMetas_[globalRow];
        if (rm.size == 0) {
            return false;
        }
        flat_detail::DestroyElements(data_, rm.offset + rm.size - 1,
                                     rm.offset + rm.size);
        --rm.size;
        dataSize_ = rowMetas_[rowMetaCount_ - 1].offset +
                    rowMetas_[rowMetaCount_ - 1].size;
        return true;
    }
    void RowClear(Size z, Size y) noexcept {
        if (!EnsureRagged()) {
            return;
        }
        const Size globalRow = planes_[z].rowOffset + y;
        flat_detail::RowMeta& rm = rowMetas_[globalRow];
        flat_detail::DestroyElements(data_, rm.offset, rm.offset + rm.size);
        rm.size = 0;
        dataSize_ = rowMetas_[rowMetaCount_ - 1].offset +
                    rowMetas_[rowMetaCount_ - 1].size;
    }
    bool CopyFrom(const vector& other) noexcept {
        Release();
        if (other.planeCount_ == 0) {
            return true;
        }
        if (other.mode_ == FlatLayoutMode::Uniform) {
            Size dr = 0;
            Size total = 0;
            if (flat_detail::MulOverflow(other.planeCount_, other.uniformRows_,
                                         dr) ||
                flat_detail::MulOverflow(dr, other.uniformCols_, total)) {
                return false;
            }
            T* newData = total > 0 ? core_detail::AllocStorage<T>(total) : nullptr;
            if (total > 0 && newData == nullptr) {
                return false;
            }
            if (total > 0) {
                flat_detail::CopyElements(newData, other.data_, total);
            }
            data_ = newData;
            dataSize_ = total;
            dataCap_ = total;
            planeCount_ = other.planeCount_;
            uniformRows_ = other.uniformRows_;
            uniformCols_ = other.uniformCols_;
            mode_ = FlatLayoutMode::Uniform;
            return true;
        }
        flat_detail::PlaneMeta* pm =
            core_detail::AllocStorage<flat_detail::PlaneMeta>(other.planeCount_);
        if (pm == nullptr) {
            return false;
        }
        flat_detail::RowMeta* rm =
            other.rowMetaCount_ > 0
                ? core_detail::AllocStorage<flat_detail::RowMeta>(other.rowMetaCount_)
                : nullptr;
        if (other.rowMetaCount_ > 0 && rm == nullptr) {
            core_detail::FreeStorage(pm);
            return false;
        }
        Size total = 0;
        for (Size i = 0; i < other.rowMetaCount_; ++i) {
            if (flat_detail::AddOverflow(total, other.rowMetas_[i].size, total)) {
                core_detail::FreeStorage(pm);
                if (rm != nullptr) {
                    core_detail::FreeStorage(rm);
                }
                return false;
            }
        }
        T* newData = total > 0 ? core_detail::AllocStorage<T>(total) : nullptr;
        if (total > 0 && newData == nullptr) {
            core_detail::FreeStorage(pm);
            if (rm != nullptr) {
                core_detail::FreeStorage(rm);
            }
            return false;
        }
        ftl::mem::Copy(pm, other.planes_,
                       other.planeCount_ * sizeof(flat_detail::PlaneMeta));
        Size pos = 0;
        for (Size i = 0; i < other.rowMetaCount_; ++i) {
            const Size sz = other.rowMetas_[i].size;
            if (sz > 0) {
                flat_detail::CopyElements(
                    newData + pos, other.data_ + other.rowMetas_[i].offset, sz);
            }
            rm[i] = flat_detail::RowMeta{pos, sz, sz};
            pos += sz;
        }
        data_ = newData;
        dataSize_ = total;
        dataCap_ = total;
        planes_ = pm;
        rowMetas_ = rm;
        planeCount_ = other.planeCount_;
        rowMetaCount_ = other.rowMetaCount_;
        uniformRows_ = 0;
        uniformCols_ = 0;
        mode_ = FlatLayoutMode::Ragged;
        return true;
    }

    T* data_ = nullptr;
    Size dataSize_ = 0;
    Size dataCap_ = 0;
    flat_detail::PlaneMeta* planes_ = nullptr;
    flat_detail::RowMeta* rowMetas_ = nullptr;
    Size planeCount_ = 0;
    Size rowMetaCount_ = 0;
    Size uniformRows_ = 0;
    Size uniformCols_ = 0;
    FlatLayoutMode mode_ = FlatLayoutMode::Empty;
    FTL_CORE_DEBUG_OWNER_FIELD
};

template <typename T>
bool operator==(const vector<vector<T>>& lhs,
                const vector<vector<T>>& rhs) noexcept {
    if (lhs.size() != rhs.size()) {
        return false;
    }
    for (Size r = 0; r < lhs.size(); ++r) {
        if (!(lhs[r] == rhs[r])) {
            return false;
        }
    }
    return true;
}

template <typename T>
bool operator!=(const vector<vector<T>>& lhs,
                const vector<vector<T>>& rhs) noexcept {
    return !(lhs == rhs);
}

template <typename T, Size Dims = 2>
struct FlatVectorSelector {
    static_assert(Dims == 2 || Dims == 3,
                  "flatVector supports 2 or 3 dimensions");
};

template <typename T>
struct FlatVectorSelector<T, 2> {
    using Type = vector<vector<T>>;
};

template <typename T>
struct FlatVectorSelector<T, 3> {
    using Type = vector<vector<vector<T>>>;
};

template <typename T, Size Dims = 2>
using flatVector = typename FlatVectorSelector<T, Dims>::Type;

} // namespace ftl
