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

#ifndef FTL_CORE_LINEAR_INTERNAL_INCLUDE
#error "Include core/vector.hpp instead of core/linear.hpp directly"
#endif

namespace ftl {

enum class linearLayoutMode : uint8_t {
    empty = 0,
    uniform = 1,
    ragged = 2
};

namespace linear_detail {

inline bool mulOverflow(Size a, Size b, Size& out) noexcept {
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

inline bool addOverflow(Size a, Size b, Size& out) noexcept {
    if (a > kInvalidIndex - b) {
        return true;
    }
    out = a + b;
    return false;
}

inline Size nextCap(Size current, Size needed) noexcept {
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
inline void destroyElements(T* base, Size start, Size stop) noexcept {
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
inline void defaultConstructRange(T* base, Size start, Size stop) noexcept {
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
inline void moveConstructOne(T* slot, T& src) noexcept {
    if constexpr (ftl::IsMoveConstructibleV<T>) {
        (void)ftl::ConstructAt<T>(static_cast<void*>(slot), ftl::Move(src));
    } else {
        (void)ftl::ConstructAt<T>(static_cast<void*>(slot), src);
    }
}

template <typename T>
inline void relocateForward(T* dst, T* src, Size count) noexcept {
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
            moveConstructOne(dst + i, src[i]);
            if constexpr (!ftl::IsTriviallyDestructibleV<T>) {
                src[i].~T();
            }
        }
    }
}

template <typename T>
inline void relocateBackward(T* dst, T* src, Size count) noexcept {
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
            moveConstructOne(dst + i - 1, src[i - 1]);
            if constexpr (!ftl::IsTriviallyDestructibleV<T>) {
                src[i - 1].~T();
            }
        }
    }
}

template <typename T>
inline void copyElements(T* dst, const T* src, Size count) noexcept {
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

struct rowMeta {
    Size offset = 0;
    Size size = 0;
    Size cap = 0;
};

struct planeMeta {
    Size rowOffset = 0;
    Size rowCount = 0;
    Size rowCap = 0;
};

} // namespace linear_detail

template <typename T>
struct isVectorSpecialization {
    static constexpr bool value = false;
};

template <typename T>
struct isVectorSpecialization<vector<T>> {
    static constexpr bool value = true;
};

// 2D linear specialization: ftl::vector<ftl::vector<T>>.
// Single contiguous 1D T* data_ buffer; zero rowMeta allocation when uniform.
template <typename T>
    requires (!isVectorSpecialization<T>::value)
class vector<vector<T>> {
public:
    static_assert(!ftl::IsReference<T>::value && !ftl::IsVoid<T>::value,
                  "nested vector value type must be an object type");

    using innerType = vector<T>;
    using elementType = T;
    using valueType = innerType;
    using sizeType = Size;

    class constRowProxy {
    public:
        constRowProxy() noexcept = default;
        constRowProxy(const vector* owner, Size row) noexcept
            : owner_(owner), row_(row) {}

        Size size() const noexcept { return owner_->rowSizeImpl(row_); }
        Size capacity() const noexcept { return owner_->rowCapImpl(row_); }
        bool empty() const noexcept { return size() == 0; }
        const T* data() const noexcept { return owner_->rowDataImpl(row_); }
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

        friend bool operator==(const constRowProxy& a,
                               const constRowProxy& b) noexcept {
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
        friend bool operator!=(const constRowProxy& a,
                               const constRowProxy& b) noexcept {
            return !(a == b);
        }
        friend bool operator==(const constRowProxy& a,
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
                               const constRowProxy& b) noexcept {
            return b == a;
        }
        friend bool operator!=(const constRowProxy& a,
                               const vector<T>& b) noexcept {
            return !(a == b);
        }
        friend bool operator!=(const vector<T>& a,
                               const constRowProxy& b) noexcept {
            return !(a == b);
        }

    private:
        friend class vector<vector<T>>;
        const vector* owner_ = nullptr;
        Size row_ = 0;
    };

    class rowProxy {
    public:
        rowProxy() noexcept = default;
        rowProxy(vector* owner, Size row) noexcept
            : owner_(owner), row_(row) {}

        Size size() const noexcept { return owner_->rowSizeImpl(row_); }
        Size capacity() const noexcept { return owner_->rowCapImpl(row_); }
        bool empty() const noexcept { return size() == 0; }
        T* data() noexcept { return owner_->rowDataMutableImpl(row_); }
        const T* data() const noexcept { return owner_->rowDataImpl(row_); }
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
            return owner_->rowPushBack(row_, value);
        }
        bool push_back(T&& value) noexcept {
            return owner_->rowPushBackMove(row_, ftl::Move(value));
        }
        template <typename... Args>
        bool emplace_back(Args&&... args) noexcept {
            T tmp(ftl::Forward<Args>(args)...);
            return owner_->rowPushBackMove(row_, ftl::Move(tmp));
        }
        bool pop_back() noexcept { return owner_->rowPopBack(row_); }
        void clear() noexcept { owner_->rowClear(row_); }
        bool reserve(Size newCap) noexcept {
            return owner_->rowReserve(row_, newCap);
        }
        bool resize(Size newSize) noexcept {
            return owner_->rowResize(row_, newSize);
        }
        bool resize(Size newSize, const T& fillVal) noexcept {
            return owner_->rowResizeFill(row_, newSize, fillVal);
        }

        rowProxy& operator=(const vector<T>& src) noexcept {
            (void)owner_->rowAssign(row_, src.data(), src.size());
            return *this;
        }
        rowProxy& operator=(const rowProxy& src) noexcept {
            if (owner_ == src.owner_ && row_ == src.row_) {
                return *this;
            }
            (void)owner_->rowAssignFromRow(row_, src.owner_, src.row_);
            return *this;
        }
        rowProxy& operator=(const constRowProxy& src) noexcept {
            (void)owner_->rowAssignFromRow(row_, src.owner_, src.row_);
            return *this;
        }

        operator constRowProxy() const noexcept {
            return constRowProxy(owner_, row_);
        }
        vector<T> toVector() const noexcept {
            return constRowProxy(owner_, row_).toVector();
        }
        operator vector<T>() const noexcept { return toVector(); }

        friend bool operator==(const rowProxy& a, const rowProxy& b) noexcept {
            return constRowProxy(a) == constRowProxy(b);
        }
        friend bool operator!=(const rowProxy& a, const rowProxy& b) noexcept {
            return !(a == b);
        }
        friend bool operator==(const rowProxy& a,
                               const constRowProxy& b) noexcept {
            return constRowProxy(a) == b;
        }
        friend bool operator!=(const rowProxy& a,
                               const constRowProxy& b) noexcept {
            return !(a == b);
        }
        friend bool operator==(const constRowProxy& a,
                               const rowProxy& b) noexcept {
            return a == constRowProxy(b);
        }
        friend bool operator!=(const constRowProxy& a,
                               const rowProxy& b) noexcept {
            return !(a == b);
        }
        friend bool operator==(const rowProxy& a,
                               const vector<T>& b) noexcept {
            return constRowProxy(a) == b;
        }
        friend bool operator==(const vector<T>& a,
                               const rowProxy& b) noexcept {
            return constRowProxy(b) == a;
        }
        friend bool operator!=(const rowProxy& a,
                               const vector<T>& b) noexcept {
            return !(a == b);
        }
        friend bool operator!=(const vector<T>& a,
                               const rowProxy& b) noexcept {
            return !(a == b);
        }

    private:
        friend class vector<vector<T>>;
        vector* owner_ = nullptr;
        Size row_ = 0;
    };

    class iterator {
    public:
        iterator() noexcept = default;
        iterator(vector* owner, Size row) noexcept
            : owner_(owner), row_(row) {}
        rowProxy operator*() const noexcept { return rowProxy(owner_, row_); }
        iterator& operator++() noexcept {
            ++row_;
            return *this;
        }
        bool operator==(const iterator& other) const noexcept {
            return owner_ == other.owner_ && row_ == other.row_;
        }
        bool operator!=(const iterator& other) const noexcept {
            return !(*this == other);
        }

    private:
        vector* owner_ = nullptr;
        Size row_ = 0;
    };

    class constIterator {
    public:
        constIterator() noexcept = default;
        constIterator(const vector* owner, Size row) noexcept
            : owner_(owner), row_(row) {}
        constRowProxy operator*() const noexcept {
            return constRowProxy(owner_, row_);
        }
        constIterator& operator++() noexcept {
            ++row_;
            return *this;
        }
        bool operator==(const constIterator& other) const noexcept {
            return owner_ == other.owner_ && row_ == other.row_;
        }
        bool operator!=(const constIterator& other) const noexcept {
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
        other.debugTouch("copy");
        (void)copyFrom(other);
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
        other.resetEmptyFields();
        FTL_CORE_DEBUG_TAKE(other);
    }

    ~vector() noexcept {
        debugTouch("destroy");
        release();
    }

    vector& operator=(const vector& other) noexcept {
        debugTouch("copy assign");
        if (this == &other) {
            return *this;
        }
        other.debugTouch("copy assign");
        vector copy;
        if (!copy.copyFrom(other)) {
            return *this;
        }
        swap(copy);
        FTL_CORE_DEBUG_TAKE(copy);
        FTL_CORE_DEBUG_CLAIM();
        return *this;
    }

    vector& operator=(vector&& other) noexcept {
        debugTouch("move assign");
        if (this == &other) {
            return *this;
        }
        release();
        data_ = other.data_;
        dataSize_ = other.dataSize_;
        dataCap_ = other.dataCap_;
        rows_ = other.rows_;
        rowCount_ = other.rowCount_;
        rowCap_ = other.rowCap_;
        uniformCols_ = other.uniformCols_;
        mode_ = other.mode_;
        other.resetEmptyFields();
        FTL_CORE_DEBUG_TAKE(other);
        FTL_CORE_DEBUG_CLAIM();
        return *this;
    }

#ifndef NDEBUG
    void debugDetachOwner() noexcept { FTL_CORE_DEBUG_FORGET(); }
#endif

    Size size() const noexcept {
        debugTouch("size");
        return rowCount_;
    }
    Size rowCount() const noexcept { return rowCount_; }
    Size capacity() const noexcept { return rowCap_; }
    bool empty() const noexcept { return rowCount_ == 0; }
    Size linearSize() const noexcept { return dataSize_; }
    Size linearCapacity() const noexcept { return dataCap_; }
    T* linearData() noexcept { return data_; }
    const T* linearData() const noexcept { return data_; }
    bool isUniform() const noexcept {
        return mode_ == linearLayoutMode::uniform ||
               mode_ == linearLayoutMode::empty;
    }
    Size uniformCols() const noexcept {
        return mode_ == linearLayoutMode::uniform ? uniformCols_ : 0;
    }
    linearLayoutMode layoutMode() const noexcept { return mode_; }

    rowProxy operator[](Size row) noexcept {
        debugTouch("operator[]");
        return rowProxy(this, row);
    }
    constRowProxy operator[](Size row) const noexcept {
        debugTouch("operator[]");
        return constRowProxy(this, row);
    }
    rowProxy front() noexcept { return rowProxy(this, 0); }
    constRowProxy front() const noexcept { return constRowProxy(this, 0); }
    rowProxy back() noexcept { return rowProxy(this, rowCount_ - 1); }
    constRowProxy back() const noexcept {
        return constRowProxy(this, rowCount_ - 1);
    }
    iterator begin() noexcept { return iterator(this, 0); }
    iterator end() noexcept { return iterator(this, rowCount_); }
    constIterator begin() const noexcept { return constIterator(this, 0); }
    constIterator end() const noexcept { return constIterator(this, rowCount_); }

    T& operator()(Size row, Size col) noexcept {
        debugTouch("operator()");
        return rowDataMutableImpl(row)[col];
    }
    const T& operator()(Size row, Size col) const noexcept {
        debugTouch("operator()");
        return rowDataImpl(row)[col];
    }

    T* at(Size row, Size col) noexcept {
        debugTouch("at");
        if (row >= rowCount_) {
            return nullptr;
        }
        const Size cols = rowSizeImpl(row);
        if (col >= cols) {
            return nullptr;
        }
        return rowDataMutableImpl(row) + col;
    }
    const T* at(Size row, Size col) const noexcept {
        debugTouch("at");
        if (row >= rowCount_) {
            return nullptr;
        }
        const Size cols = rowSizeImpl(row);
        if (col >= cols) {
            return nullptr;
        }
        return rowDataImpl(row) + col;
    }

    void clear() noexcept {
        debugTouch("clear");
        destroyAllElements();
        dataSize_ = 0;
        rowCount_ = 0;
        uniformCols_ = 0;
        if (rows_ != nullptr) {
            core_detail::FreeStorage(rows_);
            rows_ = nullptr;
            rowCap_ = 0;
        }
        mode_ = linearLayoutMode::empty;
    }

    bool reserveLinear(Size newCap) noexcept {
        debugTouch("reserveLinear");
        if (newCap <= dataCap_) {
            return true;
        }
        return reallocData(newCap);
    }

    bool reserve(Size newRowCap) noexcept {
        debugTouch("reserve");
        if (mode_ == linearLayoutMode::ragged) {
            return ensureRowMetaCap(newRowCap);
        }
        if (uniformCols_ != 0) {
            Size total = 0;
            if (linear_detail::mulOverflow(newRowCap, uniformCols_, total)) {
                return false;
            }
            return reserveLinear(total);
        }
        if (newRowCap > rowCap_) {
            rowCap_ = newRowCap;
        }
        return true;
    }

    bool resize(Size newRows) noexcept {
        debugTouch("resize");
        if (newRows == rowCount_) {
            return true;
        }
        if (newRows == 0) {
            clear();
            return true;
        }
        if (mode_ == linearLayoutMode::ragged) {
            if (newRows < rowCount_) {
                for (Size r = newRows; r < rowCount_; ++r) {
                    linear_detail::destroyElements(
                        data_, rows_[r].offset,
                        rows_[r].offset + rows_[r].size);
                }
                rowCount_ = newRows;
                if (rowCount_ == 0) {
                    clear();
                } else {
                    const linear_detail::rowMeta& last = rows_[rowCount_ - 1];
                    dataSize_ = last.offset + last.size;
                }
                return true;
            }
            if (!ensureRowMetaCap(newRows)) {
                return false;
            }
            for (Size r = rowCount_; r < newRows; ++r) {
                rows_[r] = linear_detail::rowMeta{dataSize_, 0, 0};
            }
            rowCount_ = newRows;
            return true;
        }
        if (newRows < rowCount_) {
            Size newDataSize = 0;
            if (linear_detail::mulOverflow(newRows, uniformCols_, newDataSize)) {
                return false;
            }
            linear_detail::destroyElements(data_, newDataSize, dataSize_);
            dataSize_ = newDataSize;
            rowCount_ = newRows;
            return true;
        }
        if (uniformCols_ != 0) {
            Size newDataSize = 0;
            if (linear_detail::mulOverflow(newRows, uniformCols_, newDataSize)) {
                return false;
            }
            if (!reserveLinear(newDataSize)) {
                return false;
            }
            linear_detail::defaultConstructRange(data_, dataSize_, newDataSize);
            dataSize_ = newDataSize;
            rowCount_ = newRows;
            return true;
        }
        rowCount_ = newRows;
        if (rowCount_ > rowCap_) {
            rowCap_ = rowCount_;
        }
        mode_ = linearLayoutMode::uniform;
        return true;
    }

    bool resize(Size newRows, Size newCols) noexcept {
        debugTouch("resize");
        Size total = 0;
        if (linear_detail::mulOverflow(newRows, newCols, total)) {
            return false;
        }
        T* newData = nullptr;
        if (total > 0) {
            newData = core_detail::AllocStorage<T>(total);
            if (newData == nullptr) {
                return false;
            }
            linear_detail::defaultConstructRange(newData, 0, total);
        }
        destroyAllElements();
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
        mode_ = newRows == 0 ? linearLayoutMode::empty : linearLayoutMode::uniform;
        return true;
    }

    bool resize(Size newRows, Size newCols, const T& fillVal) noexcept {
        debugTouch("resize");
        Size total = 0;
        if (linear_detail::mulOverflow(newRows, newCols, total)) {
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
        destroyAllElements();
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
        mode_ = newRows == 0 ? linearLayoutMode::empty : linearLayoutMode::uniform;
        return true;
    }

    bool push_back() noexcept {
        debugTouch("push_back");
        if (mode_ == linearLayoutMode::empty) {
            rowCount_ = 1;
            if (rowCount_ > rowCap_) {
                rowCap_ = rowCount_;
            }
            uniformCols_ = 0;
            mode_ = linearLayoutMode::uniform;
            return true;
        }
        if (mode_ == linearLayoutMode::uniform && uniformCols_ == 0) {
            ++rowCount_;
            if (rowCount_ > rowCap_) {
                rowCap_ = rowCount_;
            }
            return true;
        }
        if (!ensureRagged()) {
            return false;
        }
        if (!ensureRowMetaCap(rowCount_ + 1)) {
            return false;
        }
        rows_[rowCount_] = linear_detail::rowMeta{dataSize_, 0, 0};
        ++rowCount_;
        return true;
    }

    bool emplace_back() noexcept { return push_back(); }

    bool push_back(const vector<T>& row) noexcept {
        debugTouch("push_back");
        return pushBackSlice(row.data(), row.size(), false, 0);
    }

    bool push_back(const constRowProxy& row) noexcept {
        debugTouch("push_back");
        const bool aliased = (row.owner_ == this);
        return pushBackSlice(row.data(), row.size(), aliased, row.row_);
    }

    bool push_back(const rowProxy& row) noexcept {
        return push_back(constRowProxy(row));
    }

    bool pop_back() noexcept {
        debugTouch("pop_back");
        if (rowCount_ == 0) {
            return false;
        }
        if (mode_ == linearLayoutMode::uniform) {
            const Size newSize = dataSize_ - uniformCols_;
            linear_detail::destroyElements(data_, newSize, dataSize_);
            dataSize_ = newSize;
            --rowCount_;
            if (rowCount_ == 0) {
                uniformCols_ = 0;
                mode_ = linearLayoutMode::empty;
            }
            return true;
        }
        const Size lastIdx = rowCount_ - 1;
        linear_detail::destroyElements(
            data_, rows_[lastIdx].offset,
            rows_[lastIdx].offset + rows_[lastIdx].size);
        --rowCount_;
        if (rowCount_ == 0) {
            dataSize_ = 0;
            mode_ = linearLayoutMode::empty;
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
        debugTouch("compact");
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
            mode_ = linearLayoutMode::empty;
            return true;
        }
        if (mode_ == linearLayoutMode::uniform) {
            if (dataCap_ == dataSize_) {
                return true;
            }
            return reallocData(dataSize_);
        }
        Size totalElems = 0;
        const Size firstLen = rows_[0].size;
        bool allEqual = true;
        for (Size r = 0; r < rowCount_; ++r) {
            if (rows_[r].size != firstLen) {
                allEqual = false;
            }
            if (linear_detail::addOverflow(totalElems, rows_[r].size,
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
                linear_detail::relocateForward(newData + writePos,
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
            mode_ = linearLayoutMode::uniform;
        }
        return true;
    }

    bool shrink_to_fit() noexcept { return compact(); }

    void swap(vector& other) noexcept {
        debugTouch("swap");
        other.debugTouch("swap");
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
    void debugTouch(const char* op) const noexcept {
        FTL_CORE_DEBUG_TOUCH(Vector, op);
    }

    void resetEmptyFields() noexcept {
        data_ = nullptr;
        dataSize_ = 0;
        dataCap_ = 0;
        rows_ = nullptr;
        rowCount_ = 0;
        rowCap_ = 0;
        uniformCols_ = 0;
        mode_ = linearLayoutMode::empty;
    }

    Size rowSizeImpl(Size row) const noexcept {
        return mode_ == linearLayoutMode::ragged ? rows_[row].size : uniformCols_;
    }

    Size rowCapImpl(Size row) const noexcept {
        return mode_ == linearLayoutMode::ragged ? rows_[row].cap : uniformCols_;
    }

    const T* rowDataImpl(Size row) const noexcept {
        if (mode_ == linearLayoutMode::ragged) {
            return data_ + rows_[row].offset;
        }
        return data_ + row * uniformCols_;
    }

    T* rowDataMutableImpl(Size row) noexcept {
        if (mode_ == linearLayoutMode::ragged) {
            return data_ + rows_[row].offset;
        }
        return data_ + row * uniformCols_;
    }

    Size logicalLinearEnd() const noexcept {
        if (mode_ == linearLayoutMode::ragged && rowCount_ > 0) {
            const linear_detail::rowMeta& last = rows_[rowCount_ - 1];
            return last.offset + last.cap;
        }
        return dataSize_;
    }

    void destroyAllElements() noexcept {
        if (data_ == nullptr || rowCount_ == 0) {
            return;
        }
        if (mode_ == linearLayoutMode::ragged) {
            for (Size r = 0; r < rowCount_; ++r) {
                linear_detail::destroyElements(
                    data_, rows_[r].offset, rows_[r].offset + rows_[r].size);
            }
        } else {
            linear_detail::destroyElements(data_, 0, dataSize_);
        }
    }

    void release() noexcept {
        destroyAllElements();
        if (data_ != nullptr) {
            core_detail::FreeStorage(data_);
        }
        if (rows_ != nullptr) {
            core_detail::FreeStorage(rows_);
        }
        resetEmptyFields();
    }

    bool ensureRowMetaCap(Size needed) noexcept {
        if (needed <= rowCap_ && rows_ != nullptr) {
            return true;
        }
        const Size newCap = linear_detail::nextCap(rows_ ? rowCap_ : 0, needed);
        linear_detail::rowMeta* newRows =
            core_detail::AllocStorage<linear_detail::rowMeta>(newCap);
        if (newRows == nullptr) {
            return false;
        }
        if (rows_ != nullptr) {
            ftl::mem::Copy(newRows, rows_,
                           rowCount_ * sizeof(linear_detail::rowMeta));
            core_detail::FreeStorage(rows_);
        }
        rows_ = newRows;
        rowCap_ = newCap;
        return true;
    }

    bool ensureRagged() noexcept {
        if (mode_ == linearLayoutMode::ragged) {
            return true;
        }
        const Size targetCap = linear_detail::nextCap(0, rowCount_ == 0 ? 4 : rowCount_);
        linear_detail::rowMeta* newRows =
            core_detail::AllocStorage<linear_detail::rowMeta>(targetCap);
        if (newRows == nullptr) {
            return false;
        }
        for (Size r = 0; r < rowCount_; ++r) {
            newRows[r] = linear_detail::rowMeta{r * uniformCols_,
                                              uniformCols_, uniformCols_};
        }
        rows_ = newRows;
        rowCap_ = targetCap;
        uniformCols_ = 0;
        mode_ = linearLayoutMode::ragged;
        return true;
    }

    bool reallocData(Size newCap) noexcept {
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
                          linear_detail::kImplicit<T>) {
                const Size end = logicalLinearEnd();
                if (end > 0) {
                    ftl::mem::Copy(newData, data_, end * sizeof(T));
                }
            } else if (mode_ == linearLayoutMode::ragged) {
                for (Size r = 0; r < rowCount_; ++r) {
                    if (rows_[r].size > 0) {
                        linear_detail::relocateForward(
                            newData + rows_[r].offset,
                            data_ + rows_[r].offset, rows_[r].size);
                    }
                }
            } else {
                linear_detail::relocateForward(newData, data_, dataSize_);
            }
            core_detail::FreeStorage(data_);
        }
        data_ = newData;
        dataCap_ = newCap;
        return true;
    }

    bool ensureRowSlack(Size row, Size neededCap) noexcept {
        if (!ensureRagged()) {
            return false;
        }
        linear_detail::rowMeta& rm = rows_[row];
        if (neededCap <= rm.cap) {
            return true;
        }
        const Size newRowCap = linear_detail::nextCap(rm.cap, neededCap);
        const Size delta = newRowCap - rm.cap;
        const Size logicalEnd = logicalLinearEnd();
        Size newEnd = 0;
        if (linear_detail::addOverflow(logicalEnd, delta, newEnd)) {
            return false;
        }
        const Size tailStart = rm.offset + rm.cap;
        if (newEnd > dataCap_) {
            const Size newDataCap = linear_detail::nextCap(dataCap_, newEnd);
            T* newData = core_detail::AllocStorage<T>(newDataCap);
            if (newData == nullptr) {
                return false;
            }
            if (data_ != nullptr) {
                if constexpr (ftl::IsTriviallyCopyableV<T> &&
                              linear_detail::kImplicit<T>) {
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
                        linear_detail::relocateForward(newData + dstOff,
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
                    linear_detail::relocateBackward(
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

    bool pushBackSlice(const T* src, Size count, bool aliased,
                       Size srcRow) noexcept {
        if (mode_ == linearLayoutMode::empty) {
            if (count > 0) {
                T* newData = core_detail::AllocStorage<T>(count);
                if (newData == nullptr) {
                    return false;
                }
                linear_detail::copyElements(newData, src, count);
                data_ = newData;
                dataCap_ = count;
                dataSize_ = count;
            }
            rowCount_ = 1;
            rowCap_ = 1;
            uniformCols_ = count;
            mode_ = linearLayoutMode::uniform;
            return true;
        }
        if (mode_ == linearLayoutMode::uniform && count == uniformCols_) {
            Size newTotal = 0;
            if (linear_detail::addOverflow(dataSize_, count, newTotal)) {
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
                    const Size newCap = linear_detail::nextCap(dataCap_, newTotal);
                    if (!reallocData(newCap)) {
                        return false;
                    }
                }
                linear_detail::copyElements(data_ + dataSize_, copySrc, count);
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
            const T* realSrc = rowDataImpl(srcRow);
            for (Size i = 0; i < count; ++i) {
                if (!staged.push_back(realSrc[i])) {
                    return false;
                }
            }
            copySrc = staged.data();
        }
        if (!ensureRagged()) {
            return false;
        }
        if (!ensureRowMetaCap(rowCount_ + 1)) {
            return false;
        }
        const Size startOffset = logicalLinearEnd();
        Size newEnd = 0;
        if (linear_detail::addOverflow(startOffset, count, newEnd)) {
            return false;
        }
        if (newEnd > dataCap_) {
            const Size newCap = linear_detail::nextCap(dataCap_, newEnd);
            if (!reallocData(newCap)) {
                return false;
            }
        }
        if (count > 0) {
            linear_detail::copyElements(data_ + startOffset, copySrc, count);
        }
        rows_[rowCount_] = linear_detail::rowMeta{startOffset, count, count};
        ++rowCount_;
        dataSize_ = newEnd;
        return true;
    }

    FTL_CORE_VECTOR_ALWAYS_INLINE bool rowPushBack(Size row, const T& value) noexcept {
        if (mode_ == linearLayoutMode::ragged) [[likely]] {
            linear_detail::rowMeta& rm = rows_[row];
            if (rm.size < rm.cap) [[likely]] {
                const T* valPtr = &value;
                const bool maybeAliased =
                    reinterpret_cast<UintPtr>(valPtr) >=
                        reinterpret_cast<UintPtr>(data_) &&
                    reinterpret_cast<UintPtr>(valPtr) <
                        reinterpret_cast<UintPtr>(data_ + dataCap_);
                if (!maybeAliased) [[likely]] {
                    (void)ftl::ConstructAt<T>(
                        static_cast<void*>(data_ + rm.offset + rm.size), value);
                    ++rm.size;
                    if (row + 1 == rowCount_) {
                        dataSize_ = rm.offset + rm.size;
                    }
                    return true;
                }
            }
        }
        return rowPushBackSlow(row, value);
    }

    FTL_CORE_VECTOR_NOINLINE bool rowPushBackSlow(Size row, const T& value) noexcept {
        const T* valPtr = &value;
        const bool maybeAliased =
            data_ != nullptr &&
            reinterpret_cast<UintPtr>(valPtr) >=
                reinterpret_cast<UintPtr>(data_) &&
            reinterpret_cast<UintPtr>(valPtr) <
                reinterpret_cast<UintPtr>(data_ + dataCap_);
        if (maybeAliased) {
            T tmp(value);
            return rowPushBackMoveSlow(row, ftl::Move(tmp));
        }
        if (!ensureRagged()) {
            return false;
        }
        if (rows_[row].size == kInvalidIndex) {
            return false;
        }
        if (!ensureRowSlack(row, rows_[row].size + 1)) {
            return false;
        }
        linear_detail::rowMeta& rm = rows_[row];
        (void)ftl::ConstructAt<T>(
            static_cast<void*>(data_ + rm.offset + rm.size), value);
        ++rm.size;
        if (row + 1 == rowCount_) {
            dataSize_ = rm.offset + rm.size;
        }
        return true;
    }

    FTL_CORE_VECTOR_ALWAYS_INLINE bool rowPushBackMove(Size row, T&& value) noexcept {
        if (mode_ == linearLayoutMode::ragged) [[likely]] {
            linear_detail::rowMeta& rm = rows_[row];
            if (rm.size < rm.cap) [[likely]] {
                linear_detail::moveConstructOne(data_ + rm.offset + rm.size, value);
                ++rm.size;
                if (row + 1 == rowCount_) {
                    dataSize_ = rm.offset + rm.size;
                }
                return true;
            }
        }
        return rowPushBackMoveSlow(row, ftl::Move(value));
    }

    FTL_CORE_VECTOR_NOINLINE bool rowPushBackMoveSlow(Size row, T&& value) noexcept {
        T tmp(ftl::Move(value));
        if (!ensureRagged()) {
            return false;
        }
        if (rows_[row].size == kInvalidIndex) {
            return false;
        }
        if (!ensureRowSlack(row, rows_[row].size + 1)) {
            return false;
        }
        linear_detail::rowMeta& rm = rows_[row];
        linear_detail::moveConstructOne(data_ + rm.offset + rm.size, tmp);
        ++rm.size;
        if (row + 1 == rowCount_) {
            dataSize_ = rm.offset + rm.size;
        }
        return true;
    }

    bool rowPopBack(Size row) noexcept {
        if (!ensureRagged()) {
            return false;
        }
        linear_detail::rowMeta& rm = rows_[row];
        if (rm.size == 0) {
            return false;
        }
        linear_detail::destroyElements(data_, rm.offset + rm.size - 1,
                                     rm.offset + rm.size);
        --rm.size;
        if (row + 1 == rowCount_) {
            dataSize_ = rm.offset + rm.size;
        }
        return true;
    }

    void rowClear(Size row) noexcept {
        if (!ensureRagged()) {
            return;
        }
        linear_detail::rowMeta& rm = rows_[row];
        linear_detail::destroyElements(data_, rm.offset, rm.offset + rm.size);
        rm.size = 0;
        if (row + 1 == rowCount_) {
            dataSize_ = rm.offset;
        }
    }

    bool rowReserve(Size row, Size newCap) noexcept {
        if (mode_ == linearLayoutMode::uniform && newCap <= uniformCols_) {
            return true;
        }
        return ensureRowSlack(row, newCap);
    }

    bool rowResize(Size row, Size newSize) noexcept {
        const Size cur = rowSizeImpl(row);
        if (newSize == cur) {
            return true;
        }
        if (!ensureRagged()) {
            return false;
        }
        if (newSize < cur) {
            linear_detail::rowMeta& rm = rows_[row];
            linear_detail::destroyElements(data_, rm.offset + newSize,
                                         rm.offset + cur);
            rm.size = newSize;
            if (row + 1 == rowCount_) {
                dataSize_ = rm.offset + rm.size;
            }
            return true;
        }
        if (!ensureRowSlack(row, newSize)) {
            return false;
        }
        linear_detail::rowMeta& rm = rows_[row];
        linear_detail::defaultConstructRange(data_, rm.offset + cur,
                                           rm.offset + newSize);
        rm.size = newSize;
        if (row + 1 == rowCount_) {
            dataSize_ = rm.offset + rm.size;
        }
        return true;
    }

    bool rowResizeFill(Size row, Size newSize, const T& fillVal) noexcept {
        const Size cur = rowSizeImpl(row);
        if (newSize == cur) {
            return true;
        }
        T tmp(fillVal);
        if (!ensureRagged()) {
            return false;
        }
        if (newSize < cur) {
            linear_detail::rowMeta& rm = rows_[row];
            linear_detail::destroyElements(data_, rm.offset + newSize,
                                         rm.offset + cur);
            rm.size = newSize;
            if (row + 1 == rowCount_) {
                dataSize_ = rm.offset + rm.size;
            }
            return true;
        }
        if (!ensureRowSlack(row, newSize)) {
            return false;
        }
        linear_detail::rowMeta& rm = rows_[row];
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

    bool rowAssign(Size row, const T* src, Size count) noexcept {
        if (mode_ == linearLayoutMode::uniform && count == uniformCols_) {
            T* dst = rowDataMutableImpl(row);
            linear_detail::destroyElements(dst, 0, count);
            linear_detail::copyElements(dst, src, count);
            return true;
        }
        if (!ensureRagged()) {
            return false;
        }
        if (!ensureRowSlack(row, count)) {
            return false;
        }
        linear_detail::rowMeta& rm = rows_[row];
        linear_detail::destroyElements(data_, rm.offset, rm.offset + rm.size);
        linear_detail::copyElements(data_ + rm.offset, src, count);
        rm.size = count;
        if (row + 1 == rowCount_) {
            dataSize_ = rm.offset + rm.size;
        }
        return true;
    }

    bool rowAssignFromRow(Size dstRow, const vector* srcOwner,
                          Size srcRow) noexcept {
        const Size count = srcOwner->rowSizeImpl(srcRow);
        if (srcOwner == this && count > 0) {
            vector<T> staged;
            if (!staged.reserve(count)) {
                return false;
            }
            const T* s = srcOwner->rowDataImpl(srcRow);
            for (Size i = 0; i < count; ++i) {
                if (!staged.push_back(s[i])) {
                    return false;
                }
            }
            return rowAssign(dstRow, staged.data(), count);
        }
        return rowAssign(dstRow, srcOwner->rowDataImpl(srcRow), count);
    }

    bool copyFrom(const vector& other) noexcept {
        clear();
        if (other.rowCount_ == 0) {
            return true;
        }
        if (other.mode_ == linearLayoutMode::uniform) {
            const Size total = other.dataSize_;
            if (total > 0) {
                T* newData = core_detail::AllocStorage<T>(total);
                if (newData == nullptr) {
                    return false;
                }
                linear_detail::copyElements(newData, other.data_, total);
                data_ = newData;
                dataSize_ = total;
                dataCap_ = total;
            }
            rowCount_ = other.rowCount_;
            rowCap_ = other.rowCount_;
            uniformCols_ = other.uniformCols_;
            mode_ = linearLayoutMode::uniform;
            return true;
        }
        Size totalElems = 0;
        for (Size r = 0; r < other.rowCount_; ++r) {
            if (linear_detail::addOverflow(totalElems, other.rows_[r].size,
                                         totalElems)) {
                return false;
            }
        }
        linear_detail::rowMeta* newRows =
            core_detail::AllocStorage<linear_detail::rowMeta>(other.rowCount_);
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
                linear_detail::copyElements(
                    newData + pos, other.data_ + other.rows_[r].offset, sz);
            }
            newRows[r] = linear_detail::rowMeta{pos, sz, sz};
            pos += sz;
        }
        data_ = newData;
        dataSize_ = totalElems;
        dataCap_ = totalElems;
        rows_ = newRows;
        rowCount_ = other.rowCount_;
        rowCap_ = other.rowCount_;
        uniformCols_ = 0;
        mode_ = linearLayoutMode::ragged;
        return true;
    }

    T* data_ = nullptr;
    Size dataSize_ = 0;
    Size dataCap_ = 0;
    linear_detail::rowMeta* rows_ = nullptr;
    Size rowCount_ = 0;
    Size rowCap_ = 0;
    Size uniformCols_ = 0;
    linearLayoutMode mode_ = linearLayoutMode::empty;
    FTL_CORE_DEBUG_OWNER_FIELD
};

// 3D flattened specialization: ftl::vector<ftl::vector<ftl::vector<T>>>.
// Single contiguous 1D T* data_ buffer; zero metadata allocation when Uniform.
template <typename T>
    requires (!isVectorSpecialization<T>::value)
class vector<vector<vector<T>>> {
public:
    static_assert(!ftl::IsReference<T>::value && !ftl::IsVoid<T>::value,
                  "3D nested vector value type must be an object type");

    using sizeType = Size;
    using elementType = T;

    class constRowProxy {
    public:
        constRowProxy(const vector* owner, Size z, Size y) noexcept
            : owner_(owner), z_(z), y_(y) {}
        Size size() const noexcept { return owner_->rowLen(z_, y_); }
        bool empty() const noexcept { return size() == 0; }
        const T* data() const noexcept { return owner_->rowPtr(z_, y_); }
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

    class rowProxy {
    public:
        rowProxy(vector* owner, Size z, Size y) noexcept
            : owner_(owner), z_(z), y_(y) {}
        Size size() const noexcept { return owner_->rowLen(z_, y_); }
        bool empty() const noexcept { return size() == 0; }
        T* data() noexcept { return owner_->rowPtrMut(z_, y_); }
        const T* data() const noexcept { return owner_->rowPtr(z_, y_); }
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
            return owner_->rowPushBack(z_, y_, value);
        }
        bool pop_back() noexcept { return owner_->rowPopBack(z_, y_); }
        void clear() noexcept { owner_->rowClear(z_, y_); }
        bool resize(Size newSize) noexcept {
            return owner_->rowResize(z_, y_, newSize);
        }
        bool resize(Size newSize, const T& fillVal) noexcept {
            return owner_->rowResizeFill(z_, y_, newSize, fillVal);
        }
        operator constRowProxy() const noexcept {
            return constRowProxy(owner_, z_, y_);
        }

    private:
        vector* owner_ = nullptr;
        Size z_ = 0;
        Size y_ = 0;
    };

    class constPlaneProxy {
    public:
        constPlaneProxy(const vector* owner, Size z) noexcept
            : owner_(owner), z_(z) {}
        Size size() const noexcept { return owner_->planeRows(z_); }
        bool empty() const noexcept { return size() == 0; }
        constRowProxy operator[](Size y) const noexcept {
            return constRowProxy(owner_, z_, y);
        }

    private:
        const vector* owner_ = nullptr;
        Size z_ = 0;
    };

    class planeProxy {
    public:
        planeProxy(vector* owner, Size z) noexcept : owner_(owner), z_(z) {}
        Size size() const noexcept { return owner_->planeRows(z_); }
        bool empty() const noexcept { return size() == 0; }
        rowProxy operator[](Size y) noexcept {
            return rowProxy(owner_, z_, y);
        }
        constRowProxy operator[](Size y) const noexcept {
            return constRowProxy(owner_, z_, y);
        }
        bool resize(Size newRows) noexcept {
            return owner_->planeResize(z_, newRows);
        }
        operator constPlaneProxy() const noexcept {
            return constPlaneProxy(owner_, z_);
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
        other.debugTouch("copy");
        (void)copyFrom(other);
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
        other.resetEmpty();
        FTL_CORE_DEBUG_TAKE(other);
    }
    ~vector() noexcept {
        debugTouch("destroy");
        release();
    }

    vector& operator=(const vector& other) noexcept {
        debugTouch("copy assign");
        if (this == &other) {
            return *this;
        }
        other.debugTouch("copy assign");
        vector copy;
        if (!copy.copyFrom(other)) {
            return *this;
        }
        swap(copy);
        FTL_CORE_DEBUG_TAKE(copy);
        FTL_CORE_DEBUG_CLAIM();
        return *this;
    }

    vector& operator=(vector&& other) noexcept {
        debugTouch("move assign");
        if (this == &other) {
            return *this;
        }
        release();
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
        other.resetEmpty();
        FTL_CORE_DEBUG_TAKE(other);
        FTL_CORE_DEBUG_CLAIM();
        return *this;
    }

#ifndef NDEBUG
    void debugDetachOwner() noexcept { FTL_CORE_DEBUG_FORGET(); }
#endif

    Size size() const noexcept { return planeCount_; }
    Size depth() const noexcept { return planeCount_; }
    Size rows() const noexcept { return uniformRows_; }
    Size cols() const noexcept { return uniformCols_; }
    bool empty() const noexcept { return planeCount_ == 0; }
    Size linearSize() const noexcept { return dataSize_; }
    Size linearCapacity() const noexcept { return dataCap_; }
    T* linearData() noexcept { return data_; }
    const T* linearData() const noexcept { return data_; }
    bool isUniform() const noexcept {
        return mode_ == linearLayoutMode::uniform ||
               mode_ == linearLayoutMode::empty;
    }
    linearLayoutMode layoutMode() const noexcept { return mode_; }

    planeProxy operator[](Size z) noexcept {
        debugTouch("operator[]");
        return planeProxy(this, z);
    }
    constPlaneProxy operator[](Size z) const noexcept {
        debugTouch("operator[]");
        return constPlaneProxy(this, z);
    }

    T& operator()(Size z, Size y, Size x) noexcept {
        return rowPtrMut(z, y)[x];
    }
    const T& operator()(Size z, Size y, Size x) const noexcept {
        return rowPtr(z, y)[x];
    }

    T* at(Size z, Size y, Size x) noexcept {
        if (z >= planeCount_ || y >= planeRows(z) || x >= rowLen(z, y)) {
            return nullptr;
        }
        return rowPtrMut(z, y) + x;
    }
    const T* at(Size z, Size y, Size x) const noexcept {
        if (z >= planeCount_ || y >= planeRows(z) || x >= rowLen(z, y)) {
            return nullptr;
        }
        return rowPtr(z, y) + x;
    }

    void clear() noexcept {
        destroyAll();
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
        mode_ = linearLayoutMode::empty;
    }

    bool resize(Size d) noexcept {
        debugTouch("resize");
        if (d == planeCount_) {
            return true;
        }
        if (d == 0) {
            clear();
            return true;
        }
        if (mode_ == linearLayoutMode::ragged) {
            if (d < planeCount_) {
                for (Size z = d; z < planeCount_; ++z) {
                    const Size start = planes_[z].rowOffset;
                    const Size end = start + planes_[z].rowCount;
                    for (Size r = start; r < end; ++r) {
                        linear_detail::destroyElements(
                            data_, rowMetas_[r].offset,
                            rowMetas_[r].offset + rowMetas_[r].size);
                    }
                }
                rowMetaCount_ = planes_[d - 1].rowOffset + planes_[d - 1].rowCount;
                planeCount_ = d;
                dataSize_ = rowMetaCount_ > 0
                                ? rowMetas_[rowMetaCount_ - 1].offset +
                                      rowMetas_[rowMetaCount_ - 1].size
                                : 0;
                return true;
            }
            linear_detail::planeMeta* newPlanes =
                core_detail::AllocStorage<linear_detail::planeMeta>(d);
            if (newPlanes == nullptr) {
                return false;
            }
            for (Size z = 0; z < planeCount_; ++z) {
                newPlanes[z] = planes_[z];
            }
            for (Size z = planeCount_; z < d; ++z) {
                newPlanes[z] = linear_detail::planeMeta{rowMetaCount_, 0, 0};
            }
            if (planes_ != nullptr) {
                core_detail::FreeStorage(planes_);
            }
            planes_ = newPlanes;
            planeCount_ = d;
            return true;
        }
        if (mode_ == linearLayoutMode::uniform) {
            if (d < planeCount_) {
                Size dr = 0;
                Size newDataSize = 0;
                if (linear_detail::mulOverflow(d, uniformRows_, dr) ||
                    linear_detail::mulOverflow(dr, uniformCols_, newDataSize)) {
                    return false;
                }
                linear_detail::destroyElements(data_, newDataSize, dataSize_);
                dataSize_ = newDataSize;
                planeCount_ = d;
                return true;
            }
            if (uniformRows_ != 0 && uniformCols_ != 0) {
                Size dr = 0;
                Size newDataSize = 0;
                if (linear_detail::mulOverflow(d, uniformRows_, dr) ||
                    linear_detail::mulOverflow(dr, uniformCols_, newDataSize)) {
                    return false;
                }
                if (newDataSize > dataCap_) {
                    const Size newCap =
                        linear_detail::nextCap(dataCap_, newDataSize);
                    T* newData = core_detail::AllocStorage<T>(newCap);
                    if (newData == nullptr) {
                        return false;
                    }
                    if (dataSize_ > 0) {
                        linear_detail::relocateForward(newData, data_, dataSize_);
                    }
                    if (data_ != nullptr) {
                        core_detail::FreeStorage(data_);
                    }
                    data_ = newData;
                    dataCap_ = newCap;
                }
                linear_detail::defaultConstructRange(data_, dataSize_, newDataSize);
                dataSize_ = newDataSize;
            }
            planeCount_ = d;
            return true;
        }
        planeCount_ = d;
        mode_ = linearLayoutMode::uniform;
        return true;
    }

    bool resize(Size d, Size r, Size c) noexcept {
        Size dr = 0;
        Size total = 0;
        if (linear_detail::mulOverflow(d, r, dr) ||
            linear_detail::mulOverflow(dr, c, total)) {
            return false;
        }
        T* newData = nullptr;
        if (total > 0) {
            newData = core_detail::AllocStorage<T>(total);
            if (newData == nullptr) {
                return false;
            }
            linear_detail::defaultConstructRange(newData, 0, total);
        }
        release();
        data_ = newData;
        dataSize_ = total;
        dataCap_ = total;
        planeCount_ = d;
        uniformRows_ = r;
        uniformCols_ = c;
        mode_ = d == 0 ? linearLayoutMode::empty : linearLayoutMode::uniform;
        return true;
    }

    bool resize(Size d, Size r, Size c, const T& fillVal) noexcept {
        Size dr = 0;
        Size total = 0;
        if (linear_detail::mulOverflow(d, r, dr) ||
            linear_detail::mulOverflow(dr, c, total)) {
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
        release();
        data_ = newData;
        dataSize_ = total;
        dataCap_ = total;
        planeCount_ = d;
        uniformRows_ = r;
        uniformCols_ = c;
        mode_ = d == 0 ? linearLayoutMode::empty : linearLayoutMode::uniform;
        return true;
    }

    bool compact() noexcept {
        if (planeCount_ == 0) {
            release();
            return true;
        }
        if (mode_ == linearLayoutMode::uniform) {
            if (dataCap_ == dataSize_) {
                return true;
            }
            T* newData = dataSize_ > 0 ? core_detail::AllocStorage<T>(dataSize_) : nullptr;
            if (dataSize_ > 0 && newData == nullptr) {
                return false;
            }
            if (dataSize_ > 0) {
                linear_detail::relocateForward(newData, data_, dataSize_);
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
                if (linear_detail::addOverflow(total, len, total)) {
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
                linear_detail::rowMeta& rm = rowMetas_[planes_[z].rowOffset + y];
                if (rm.size > 0) {
                    linear_detail::relocateForward(newData + pos, data_ + rm.offset, rm.size);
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
            mode_ = linearLayoutMode::uniform;
        }
        return true;
    }

    void swap(vector& other) noexcept {
        debugTouch("swap");
        other.debugTouch("swap");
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
    void debugTouch(const char* op) const noexcept {
        FTL_CORE_DEBUG_TOUCH(Vector, op);
    }
    void resetEmpty() noexcept {
        data_ = nullptr;
        dataSize_ = 0;
        dataCap_ = 0;
        planes_ = nullptr;
        rowMetas_ = nullptr;
        planeCount_ = 0;
        rowMetaCount_ = 0;
        uniformRows_ = 0;
        uniformCols_ = 0;
        mode_ = linearLayoutMode::empty;
    }
    Size planeRows(Size z) const noexcept {
        return mode_ == linearLayoutMode::ragged ? planes_[z].rowCount : uniformRows_;
    }
    Size rowLen(Size z, Size y) const noexcept {
        if (mode_ == linearLayoutMode::ragged) {
            return rowMetas_[planes_[z].rowOffset + y].size;
        }
        return uniformCols_;
    }
    const T* rowPtr(Size z, Size y) const noexcept {
        if (mode_ == linearLayoutMode::ragged) {
            return data_ + rowMetas_[planes_[z].rowOffset + y].offset;
        }
        return data_ + (z * uniformRows_ + y) * uniformCols_;
    }
    T* rowPtrMut(Size z, Size y) noexcept {
        if (mode_ == linearLayoutMode::ragged) {
            return data_ + rowMetas_[planes_[z].rowOffset + y].offset;
        }
        return data_ + (z * uniformRows_ + y) * uniformCols_;
    }
    void destroyAll() noexcept {
        if (data_ == nullptr || planeCount_ == 0) {
            return;
        }
        if (mode_ == linearLayoutMode::ragged) {
            for (Size i = 0; i < rowMetaCount_; ++i) {
                linear_detail::destroyElements(
                    data_, rowMetas_[i].offset,
                    rowMetas_[i].offset + rowMetas_[i].size);
            }
        } else {
            linear_detail::destroyElements(data_, 0, dataSize_);
        }
    }
    void release() noexcept {
        destroyAll();
        if (data_ != nullptr) {
            core_detail::FreeStorage(data_);
        }
        if (planes_ != nullptr) {
            core_detail::FreeStorage(planes_);
        }
        if (rowMetas_ != nullptr) {
            core_detail::FreeStorage(rowMetas_);
        }
        resetEmpty();
    }
    bool ensureRagged() noexcept {
        if (mode_ == linearLayoutMode::ragged) {
            return true;
        }
        if (planeCount_ == 0) {
            return false;
        }
        Size totalRows = 0;
        if (linear_detail::mulOverflow(planeCount_, uniformRows_, totalRows)) {
            return false;
        }
        linear_detail::planeMeta* pm =
            core_detail::AllocStorage<linear_detail::planeMeta>(planeCount_);
        if (pm == nullptr) {
            return false;
        }
        linear_detail::rowMeta* rm =
            totalRows > 0
                ? core_detail::AllocStorage<linear_detail::rowMeta>(totalRows)
                : nullptr;
        if (totalRows > 0 && rm == nullptr) {
            core_detail::FreeStorage(pm);
            return false;
        }
        for (Size z = 0; z < planeCount_; ++z) {
            pm[z] = linear_detail::planeMeta{z * uniformRows_, uniformRows_,
                                           uniformRows_};
            for (Size y = 0; y < uniformRows_; ++y) {
                const Size idx = z * uniformRows_ + y;
                rm[idx] = linear_detail::rowMeta{idx * uniformCols_,
                                               uniformCols_, uniformCols_};
            }
        }
        planes_ = pm;
        rowMetas_ = rm;
        rowMetaCount_ = totalRows;
        uniformRows_ = 0;
        uniformCols_ = 0;
        mode_ = linearLayoutMode::ragged;
        return true;
    }
    bool rowPushBack(Size z, Size y, const T& value) noexcept {
        T tmp(value);
        if (!ensureRagged()) {
            return false;
        }
        const Size globalRow = planes_[z].rowOffset + y;
        linear_detail::rowMeta& rm = rowMetas_[globalRow];
        if (rm.size == kInvalidIndex) {
            return false;
        }
        if (rm.size == rm.cap) {
            const Size newRowCap = linear_detail::nextCap(rm.cap, rm.size + 1);
            const Size delta = newRowCap - rm.cap;
            Size newEnd = 0;
            if (linear_detail::addOverflow(
                    rowMetas_[rowMetaCount_ - 1].offset +
                        rowMetas_[rowMetaCount_ - 1].cap,
                    delta, newEnd)) {
                return false;
            }
            if (newEnd > dataCap_) {
                const Size newDataCap = linear_detail::nextCap(dataCap_, newEnd);
                T* newData = core_detail::AllocStorage<T>(newDataCap);
                if (newData == nullptr) {
                    return false;
                }
                for (Size i = 0; i < rowMetaCount_; ++i) {
                    if (rowMetas_[i].size > 0) {
                        const Size dstOff = i > globalRow
                                                ? rowMetas_[i].offset + delta
                                                : rowMetas_[i].offset;
                        linear_detail::relocateForward(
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
                        linear_detail::relocateBackward(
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
        linear_detail::moveConstructOne(data_ + rm.offset + rm.size, tmp);
        ++rm.size;
        dataSize_ = rowMetas_[rowMetaCount_ - 1].offset +
                    rowMetas_[rowMetaCount_ - 1].size;
        return true;
    }
    bool rowPopBack(Size z, Size y) noexcept {
        if (!ensureRagged()) {
            return false;
        }
        const Size globalRow = planes_[z].rowOffset + y;
        linear_detail::rowMeta& rm = rowMetas_[globalRow];
        if (rm.size == 0) {
            return false;
        }
        linear_detail::destroyElements(data_, rm.offset + rm.size - 1,
                                     rm.offset + rm.size);
        --rm.size;
        dataSize_ = rowMetas_[rowMetaCount_ - 1].offset +
                    rowMetas_[rowMetaCount_ - 1].size;
        return true;
    }
    void rowClear(Size z, Size y) noexcept {
        if (!ensureRagged()) {
            return;
        }
        const Size globalRow = planes_[z].rowOffset + y;
        linear_detail::rowMeta& rm = rowMetas_[globalRow];
        linear_detail::destroyElements(data_, rm.offset, rm.offset + rm.size);
        rm.size = 0;
        dataSize_ = rowMetas_[rowMetaCount_ - 1].offset +
                    rowMetas_[rowMetaCount_ - 1].size;
    }
    bool planeResize(Size z, Size newRows) noexcept {
        if (z >= planeCount_) {
            return false;
        }
        if (!ensureRagged()) {
            return false;
        }
        linear_detail::planeMeta& pm = planes_[z];
        if (newRows == pm.rowCount) {
            return true;
        }
        if (newRows < pm.rowCount) {
            const Size dropStart = pm.rowOffset + newRows;
            const Size dropEnd = pm.rowOffset + pm.rowCount;
            const Size dropCount = dropEnd - dropStart;
            for (Size r = dropStart; r < dropEnd; ++r) {
                linear_detail::destroyElements(
                    data_, rowMetas_[r].offset,
                    rowMetas_[r].offset + rowMetas_[r].size);
            }
            for (Size r = dropEnd; r < rowMetaCount_; ++r) {
                rowMetas_[r - dropCount] = rowMetas_[r];
            }
            for (Size k = z + 1; k < planeCount_; ++k) {
                planes_[k].rowOffset -= dropCount;
            }
            pm.rowCount = newRows;
            pm.rowCap = newRows;
            rowMetaCount_ -= dropCount;
            dataSize_ = rowMetaCount_ > 0
                            ? rowMetas_[rowMetaCount_ - 1].offset +
                                  rowMetas_[rowMetaCount_ - 1].size
                            : 0;
            return true;
        }
        const Size add = newRows - pm.rowCount;
        Size newTotalRows = 0;
        if (linear_detail::addOverflow(rowMetaCount_, add, newTotalRows)) {
            return false;
        }
        const Size insertPos = pm.rowOffset + pm.rowCount;
        const Size newRowDataOffset =
            insertPos == 0
                ? 0
                : (rowMetas_[insertPos - 1].offset +
                   rowMetas_[insertPos - 1].cap);
        linear_detail::rowMeta* newRowMetas =
            core_detail::AllocStorage<linear_detail::rowMeta>(newTotalRows);
        if (newRowMetas == nullptr) {
            return false;
        }
        for (Size i = 0; i < insertPos; ++i) {
            newRowMetas[i] = rowMetas_[i];
        }
        for (Size i = 0; i < add; ++i) {
            newRowMetas[insertPos + i] =
                linear_detail::rowMeta{newRowDataOffset, 0, 0};
        }
        for (Size i = insertPos; i < rowMetaCount_; ++i) {
            newRowMetas[i + add] = rowMetas_[i];
        }
        if (rowMetas_ != nullptr) {
            core_detail::FreeStorage(rowMetas_);
        }
        rowMetas_ = newRowMetas;
        rowMetaCount_ = newTotalRows;
        for (Size k = z + 1; k < planeCount_; ++k) {
            planes_[k].rowOffset += add;
        }
        pm.rowCount = newRows;
        pm.rowCap = newRows;
        dataSize_ = rowMetaCount_ > 0
                        ? rowMetas_[rowMetaCount_ - 1].offset +
                              rowMetas_[rowMetaCount_ - 1].size
                        : 0;
        return true;
    }
    bool rowReserveData(Size globalRow, Size newRowCap) noexcept {
        linear_detail::rowMeta& rm = rowMetas_[globalRow];
        if (newRowCap <= rm.cap) {
            return true;
        }
        const Size delta = newRowCap - rm.cap;
        Size newEnd = 0;
        if (linear_detail::addOverflow(
                rowMetas_[rowMetaCount_ - 1].offset +
                    rowMetas_[rowMetaCount_ - 1].cap,
                delta, newEnd)) {
            return false;
        }
        if (newEnd > dataCap_) {
            const Size newDataCap = linear_detail::nextCap(dataCap_, newEnd);
            T* newData = core_detail::AllocStorage<T>(newDataCap);
            if (newData == nullptr) {
                return false;
            }
            for (Size i = 0; i < rowMetaCount_; ++i) {
                if (rowMetas_[i].size > 0) {
                    const Size dstOff = i > globalRow
                                            ? rowMetas_[i].offset + delta
                                            : rowMetas_[i].offset;
                    linear_detail::relocateForward(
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
                    linear_detail::relocateBackward(
                        data_ + rowMetas_[idx].offset + delta,
                        data_ + rowMetas_[idx].offset, rowMetas_[idx].size);
                }
            }
        }
        for (Size i = globalRow + 1; i < rowMetaCount_; ++i) {
            rowMetas_[i].offset += delta;
        }
        rm.cap = newRowCap;
        return true;
    }
    bool rowResize(Size z, Size y, Size newSize) noexcept {
        if (z >= planeCount_ || y >= planeRows(z)) {
            return false;
        }
        if (!ensureRagged()) {
            return false;
        }
        const Size globalRow = planes_[z].rowOffset + y;
        linear_detail::rowMeta& rm = rowMetas_[globalRow];
        if (newSize == rm.size) {
            return true;
        }
        if (newSize < rm.size) {
            linear_detail::destroyElements(data_, rm.offset + newSize,
                                           rm.offset + rm.size);
            rm.size = newSize;
            dataSize_ = rowMetas_[rowMetaCount_ - 1].offset +
                        rowMetas_[rowMetaCount_ - 1].size;
            return true;
        }
        if (!rowReserveData(globalRow, newSize)) {
            return false;
        }
        linear_detail::defaultConstructRange(data_, rm.offset + rm.size,
                                             rm.offset + newSize);
        rm.size = newSize;
        dataSize_ = rowMetas_[rowMetaCount_ - 1].offset +
                    rowMetas_[rowMetaCount_ - 1].size;
        return true;
    }
    bool rowResizeFill(Size z, Size y, Size newSize, const T& fillVal) noexcept {
        if (z >= planeCount_ || y >= planeRows(z)) {
            return false;
        }
        if (!ensureRagged()) {
            return false;
        }
        const Size globalRow = planes_[z].rowOffset + y;
        linear_detail::rowMeta& rm = rowMetas_[globalRow];
        if (newSize == rm.size) {
            return true;
        }
        if (newSize < rm.size) {
            linear_detail::destroyElements(data_, rm.offset + newSize,
                                           rm.offset + rm.size);
            rm.size = newSize;
            dataSize_ = rowMetas_[rowMetaCount_ - 1].offset +
                        rowMetas_[rowMetaCount_ - 1].size;
            return true;
        }
        T tmp(fillVal);
        if (!rowReserveData(globalRow, newSize)) {
            return false;
        }
        for (Size i = rm.size; i < newSize; ++i) {
            (void)ftl::ConstructAt<T>(static_cast<void*>(data_ + rm.offset + i),
                                       tmp);
        }
        rm.size = newSize;
        dataSize_ = rowMetas_[rowMetaCount_ - 1].offset +
                    rowMetas_[rowMetaCount_ - 1].size;
        return true;
    }
    bool copyFrom(const vector& other) noexcept {
        release();
        if (other.planeCount_ == 0) {
            return true;
        }
        if (other.mode_ == linearLayoutMode::uniform) {
            Size dr = 0;
            Size total = 0;
            if (linear_detail::mulOverflow(other.planeCount_, other.uniformRows_,
                                         dr) ||
                linear_detail::mulOverflow(dr, other.uniformCols_, total)) {
                return false;
            }
            T* newData = total > 0 ? core_detail::AllocStorage<T>(total) : nullptr;
            if (total > 0 && newData == nullptr) {
                return false;
            }
            if (total > 0) {
                linear_detail::copyElements(newData, other.data_, total);
            }
            data_ = newData;
            dataSize_ = total;
            dataCap_ = total;
            planeCount_ = other.planeCount_;
            uniformRows_ = other.uniformRows_;
            uniformCols_ = other.uniformCols_;
            mode_ = linearLayoutMode::uniform;
            return true;
        }
        linear_detail::planeMeta* pm =
            core_detail::AllocStorage<linear_detail::planeMeta>(other.planeCount_);
        if (pm == nullptr) {
            return false;
        }
        linear_detail::rowMeta* rm =
            other.rowMetaCount_ > 0
                ? core_detail::AllocStorage<linear_detail::rowMeta>(other.rowMetaCount_)
                : nullptr;
        if (other.rowMetaCount_ > 0 && rm == nullptr) {
            core_detail::FreeStorage(pm);
            return false;
        }
        Size total = 0;
        for (Size i = 0; i < other.rowMetaCount_; ++i) {
            if (linear_detail::addOverflow(total, other.rowMetas_[i].size, total)) {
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
                       other.planeCount_ * sizeof(linear_detail::planeMeta));
        Size pos = 0;
        for (Size i = 0; i < other.rowMetaCount_; ++i) {
            const Size sz = other.rowMetas_[i].size;
            if (sz > 0) {
                linear_detail::copyElements(
                    newData + pos, other.data_ + other.rowMetas_[i].offset, sz);
            }
            rm[i] = linear_detail::rowMeta{pos, sz, sz};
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
        mode_ = linearLayoutMode::ragged;
        return true;
    }

    T* data_ = nullptr;
    Size dataSize_ = 0;
    Size dataCap_ = 0;
    linear_detail::planeMeta* planes_ = nullptr;
    linear_detail::rowMeta* rowMetas_ = nullptr;
    Size planeCount_ = 0;
    Size rowMetaCount_ = 0;
    Size uniformRows_ = 0;
    Size uniformCols_ = 0;
    linearLayoutMode mode_ = linearLayoutMode::empty;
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
struct linearSelector {
    static_assert(Dims == 2 || Dims == 3,
                  "linear supports 2 or 3 dimensions");
};

template <typename T>
struct linearSelector<T, 2> {
    using type = vector<vector<T>>;
};

template <typename T>
struct linearSelector<T, 3> {
    using type = vector<vector<vector<T>>>;
};

template <typename T, Size Dims = 2>
using linear = typename linearSelector<T, Dims>::type;

} // namespace ftl
