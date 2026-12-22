#pragma once

// Experimental freestanding bump and fixed-pool allocators for OSDev / bare-metal.
// Zero syscalls, zero CRT, zero heap dependencies. Caller supplies backing storage.

#include "../types.hpp"

namespace ftl::osdev {

class bumpAllocator {
public:
    constexpr bumpAllocator() noexcept = default;

    constexpr bumpAllocator(Byte* base, Size capacity) noexcept
        : base_(base), capacity_(base == nullptr ? 0 : capacity), offset_(0) {}

    void init(Byte* base, Size capacity) noexcept {
        base_ = base;
        capacity_ = base == nullptr ? 0 : capacity;
        offset_ = 0;
    }

    void reset() noexcept { offset_ = 0; }

    [[nodiscard]] void* alloc(Size bytes, Size alignment = 16) noexcept {
        if (base_ == nullptr || bytes == 0) {
            return nullptr;
        }
        if (alignment == 0 || (alignment & (alignment - 1)) != 0) {
            return nullptr;
        }
        const UintPtr current = reinterpret_cast<UintPtr>(base_ + offset_);
        const UintPtr mask = static_cast<UintPtr>(alignment - 1);
        const UintPtr aligned = (current + mask) & ~mask;
        if (aligned < current) {
            return nullptr;
        }
        const Size padding = static_cast<Size>(aligned - current);
        if (padding > capacity_ - offset_ || bytes > capacity_ - offset_ - padding) {
            return nullptr;
        }
        offset_ += padding + bytes;
        return reinterpret_cast<void*>(aligned);
    }

    template <typename T>
    [[nodiscard]] T* allocType(Size count = 1) noexcept {
        if (count == 0 || count > static_cast<Size>(-1) / sizeof(T)) {
            return nullptr;
        }
        return static_cast<T*>(alloc(count * sizeof(T), alignof(T)));
    }

    Size used() const noexcept { return offset_; }
    Size remaining() const noexcept { return capacity_ - offset_; }
    Size capacity() const noexcept { return capacity_; }

private:
    Byte* base_ = nullptr;
    Size capacity_ = 0;
    Size offset_ = 0;
};

template <Size BlockSize, Size BlockCount>
class poolAllocator {
public:
    static_assert(BlockSize >= sizeof(Size), "BlockSize must hold free-list index");
    static_assert(BlockCount > 0, "BlockCount must be positive");

    static constexpr Size kInvalid = static_cast<Size>(-1);
    static constexpr Size kStride = (BlockSize + 15u) & ~static_cast<Size>(15u);

    poolAllocator() noexcept { reset(); }

    void reset() noexcept {
        for (Size i = 0; i + 1 < BlockCount; ++i) {
            storeNext(i, i + 1);
        }
        storeNext(BlockCount - 1, kInvalid);
        freeHead_ = 0;
        used_ = 0;
    }

    [[nodiscard]] void* alloc() noexcept {
        if (freeHead_ == kInvalid) {
            return nullptr;
        }
        const Size idx = freeHead_;
        freeHead_ = loadNext(idx);
        ++used_;
        return static_cast<void*>(storage_ + idx * kStride);
    }

    bool free(void* ptr) noexcept {
        if (ptr == nullptr) {
            return false;
        }
        const UintPtr addr = reinterpret_cast<UintPtr>(ptr);
        const UintPtr begin = reinterpret_cast<UintPtr>(storage_);
        const UintPtr end = begin + kStride * BlockCount;
        if (addr < begin || addr >= end) {
            return false;
        }
        const Size rel = static_cast<Size>(addr - begin);
        if ((rel % kStride) != 0) {
            return false;
        }
        const Size idx = rel / kStride;
        storeNext(idx, freeHead_);
        freeHead_ = idx;
        if (used_ > 0) {
            --used_;
        }
        return true;
    }

    Size used() const noexcept { return used_; }
    Size available() const noexcept { return BlockCount - used_; }
    static constexpr Size blockSize() noexcept { return kStride; }
    static constexpr Size capacity() noexcept { return BlockCount; }

private:
    void storeNext(Size idx, Size next) noexcept {
        Byte* slot = storage_ + idx * kStride;
        const Byte* src = reinterpret_cast<const Byte*>(&next);
        for (Size i = 0; i < sizeof(Size); ++i) {
            slot[i] = src[i];
        }
    }

    Size loadNext(Size idx) const noexcept {
        Size next = 0;
        const Byte* slot = storage_ + idx * kStride;
        Byte* dst = reinterpret_cast<Byte*>(&next);
        for (Size i = 0; i < sizeof(Size); ++i) {
            dst[i] = slot[i];
        }
        return next;
    }

    alignas(16) Byte storage_[kStride * BlockCount]{};
    Size freeHead_ = kInvalid;
    Size used_ = 0;
};

} // namespace ftl::osdev
