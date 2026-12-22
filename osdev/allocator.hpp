#pragma once

// Freestanding OSDev allocators (zero syscalls, zero CRT, zero heap dependencies).
// Includes:
//   - bumpAllocator (+ save/restore & RAII arenaScope)
//   - poolAllocator (fixed-size O(1) free-list pool)
//   - pageFrameAllocator (bitmap Physical Memory Manager / PMM)
//   - freeListAllocator (general-purpose coalescing kernel heap)

#include "../types.hpp"
#include "config.hpp"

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
    Size save() const noexcept { return offset_; }
    void restore(Size savedOffset) noexcept {
        if (savedOffset <= offset_) {
            offset_ = savedOffset;
        }
    }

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

class arenaScope {
public:
    explicit arenaScope(bumpAllocator& arena) noexcept
        : arena_(arena), saved_(arena.save()) {}
    ~arenaScope() noexcept { arena_.restore(saved_); }
    arenaScope(const arenaScope&) = delete;
    arenaScope& operator=(const arenaScope&) = delete;

private:
    bumpAllocator& arena_;
    Size saved_;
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
        for (Size i = 0; i < kBitmapBytes; ++i) {
            inUse_[i] = 0;
        }
        freeHead_ = 0;
        used_ = 0;
    }

    [[nodiscard]] void* alloc() noexcept {
        if (freeHead_ == kInvalid) {
            return nullptr;
        }
        const Size idx = freeHead_;
        freeHead_ = loadNext(idx);
        setInUse(idx);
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
        if (!isInUse(idx)) {
            return false; // Double-free guard.
        }
        clearInUse(idx);
        storeNext(idx, freeHead_);
        freeHead_ = idx;
        --used_;
        return true;
    }

    Size used() const noexcept { return used_; }
    Size available() const noexcept { return BlockCount - used_; }
    static constexpr Size blockSize() noexcept { return kStride; }
    static constexpr Size capacity() noexcept { return BlockCount; }

private:
    static constexpr Size kBitmapBytes = (BlockCount + 7u) / 8u;

    bool isInUse(Size idx) const noexcept {
        return (inUse_[idx >> 3u] & static_cast<Byte>(1u << (idx & 7u))) != 0;
    }
    void setInUse(Size idx) noexcept {
        inUse_[idx >> 3u] = static_cast<Byte>(inUse_[idx >> 3u] | (1u << (idx & 7u)));
    }
    void clearInUse(Size idx) noexcept {
        inUse_[idx >> 3u] = static_cast<Byte>(inUse_[idx >> 3u] & ~(1u << (idx & 7u)));
    }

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
    Byte inUse_[kBitmapBytes]{};
    Size freeHead_ = kInvalid;
    Size used_ = 0;
};

// Bitmap Physical Memory Manager (PMM) for 4 KiB (or custom) page frames.
// Caller supplies the bitmap buffer (size >= (totalFrames + 7) / 8 bytes).
// Bit = 1 means USED/RESERVED, Bit = 0 means FREE.
class pageFrameAllocator {
public:
    static constexpr UintPtr kInvalidPhys = static_cast<UintPtr>(-1);

    constexpr pageFrameAllocator() noexcept = default;

    // Initializes all frames as USED (safe default for boot memory maps; then
    // call freeRange() for usable RAM regions reported by multiboot/UEFI/Limine).
    void init(UintPtr basePhysAddr, Size totalFrames, Byte* bitmap,
              Size bitmapBytes, Size frameSize = kPageSize,
              bool markAllUsed = true) noexcept {
        basePhys_ = basePhysAddr;
        totalFrames_ = totalFrames;
        bitmap_ = bitmap;
        frameSize_ = frameSize == 0 ? kPageSize : frameSize;
        const Size neededBytes = (totalFrames + 7u) / 8u;
        if (bitmap_ == nullptr || bitmapBytes < neededBytes || totalFrames == 0) {
            bitmap_ = nullptr;
            totalFrames_ = 0;
            usedFrames_ = 0;
            return;
        }
        const Byte fill = markAllUsed ? static_cast<Byte>(0xFFu) : static_cast<Byte>(0x00u);
        for (Size i = 0; i < neededBytes; ++i) {
            bitmap_[i] = fill;
        }
        usedFrames_ = markAllUsed ? totalFrames : 0;
        hint_ = 0;
    }

    [[nodiscard]] UintPtr allocFrame() noexcept {
        if (bitmap_ == nullptr || usedFrames_ >= totalFrames_) {
            return kInvalidPhys;
        }
        for (Size step = 0; step < totalFrames_; ++step) {
            const Size idx = (hint_ + step) % totalFrames_;
            if (!testBit(idx)) {
                setBit(idx);
                ++usedFrames_;
                hint_ = (idx + 1u) % totalFrames_;
                return basePhys_ + static_cast<UintPtr>(idx) * frameSize_;
            }
        }
        return kInvalidPhys;
    }

    [[nodiscard]] UintPtr allocContiguous(Size count) noexcept {
        if (bitmap_ == nullptr || count == 0 || count > (totalFrames_ - usedFrames_)) {
            return kInvalidPhys;
        }
        Size run = 0;
        Size runStart = 0;
        for (Size idx = 0; idx < totalFrames_; ++idx) {
            if (!testBit(idx)) {
                if (run == 0) {
                    runStart = idx;
                }
                ++run;
                if (run == count) {
                    for (Size k = 0; k < count; ++k) {
                        setBit(runStart + k);
                    }
                    usedFrames_ += count;
                    hint_ = (runStart + count) % totalFrames_;
                    return basePhys_ + static_cast<UintPtr>(runStart) * frameSize_;
                }
            } else {
                run = 0;
            }
        }
        return kInvalidPhys;
    }

    bool freeFrame(UintPtr physAddr) noexcept {
        Size idx = 0;
        if (!addrToIndex(physAddr, idx)) {
            return false;
        }
        if (!testBit(idx)) {
            return false; // Already free (double-free guard).
        }
        clearBit(idx);
        --usedFrames_;
        if (idx < hint_) {
            hint_ = idx;
        }
        return true;
    }

    bool freeContiguous(UintPtr physAddr, Size count) noexcept {
        Size start = 0;
        if (count == 0 || !addrToIndex(physAddr, start) || count > totalFrames_ - start) {
            return false;
        }
        for (Size k = 0; k < count; ++k) {
            if (testBit(start + k)) {
                clearBit(start + k);
                --usedFrames_;
            }
        }
        if (start < hint_) {
            hint_ = start;
        }
        return true;
    }

    void reserveRange(UintPtr physAddr, Size bytes) noexcept {
        if (bitmap_ == nullptr || bytes == 0) {
            return;
        }
        const Size spanBytes = totalFrames_ * frameSize_;
        Size relStart = 0;
        Size remBytes = bytes;
        if (physAddr >= basePhys_) {
            const UintPtr rel = physAddr - basePhys_;
            if (rel >= spanBytes) {
                return;
            }
            relStart = static_cast<Size>(rel);
        } else {
            const UintPtr skip = basePhys_ - physAddr;
            if (skip >= bytes) {
                return;
            }
            remBytes = bytes - static_cast<Size>(skip);
        }
        const Size maxAvail = spanBytes - relStart;
        const Size clamped = remBytes < maxAvail ? remBytes : maxAvail;
        const Size startIdx = relStart / frameSize_;
        const Size endIdx = (relStart + clamped + frameSize_ - 1u) / frameSize_;
        for (Size i = startIdx; i < endIdx && i < totalFrames_; ++i) {
            if (!testBit(i)) {
                setBit(i);
                ++usedFrames_;
            }
        }
    }

    void freeRange(UintPtr physAddr, Size bytes) noexcept {
        if (bitmap_ == nullptr || bytes == 0) {
            return;
        }
        const Size spanBytes = totalFrames_ * frameSize_;
        Size relStart = 0;
        Size remBytes = bytes;
        if (physAddr >= basePhys_) {
            const UintPtr rel = physAddr - basePhys_;
            if (rel >= spanBytes) {
                return;
            }
            relStart = static_cast<Size>(rel);
        } else {
            const UintPtr skip = basePhys_ - physAddr;
            if (skip >= bytes) {
                return;
            }
            remBytes = bytes - static_cast<Size>(skip);
        }
        const Size maxAvail = spanBytes - relStart;
        const Size clamped = remBytes < maxAvail ? remBytes : maxAvail;
        const Size startIdx = (relStart + frameSize_ - 1u) / frameSize_;
        const Size endIdx = (relStart + clamped) / frameSize_;
        for (Size i = startIdx; i < endIdx && i < totalFrames_; ++i) {
            if (testBit(i)) {
                clearBit(i);
                --usedFrames_;
            }
        }
    }

    Size totalFrames() const noexcept { return totalFrames_; }
    Size usedFrames() const noexcept { return usedFrames_; }
    Size freeFrames() const noexcept { return totalFrames_ - usedFrames_; }
    Size frameSize() const noexcept { return frameSize_; }
    UintPtr basePhys() const noexcept { return basePhys_; }

private:
    bool testBit(Size idx) const noexcept {
        return (bitmap_[idx >> 3u] & static_cast<Byte>(1u << (idx & 7u))) != 0;
    }
    void setBit(Size idx) noexcept {
        bitmap_[idx >> 3u] = static_cast<Byte>(bitmap_[idx >> 3u] | (1u << (idx & 7u)));
    }
    void clearBit(Size idx) noexcept {
        bitmap_[idx >> 3u] = static_cast<Byte>(bitmap_[idx >> 3u] & ~(1u << (idx & 7u)));
    }
    bool addrToIndex(UintPtr physAddr, Size& outIdx) const noexcept {
        if (bitmap_ == nullptr || physAddr < basePhys_) {
            return false;
        }
        const UintPtr rel = physAddr - basePhys_;
        if ((rel % frameSize_) != 0) {
            return false;
        }
        const Size idx = static_cast<Size>(rel / frameSize_);
        if (idx >= totalFrames_) {
            return false;
        }
        outIdx = idx;
        return true;
    }

    UintPtr basePhys_ = 0;
    Byte* bitmap_ = nullptr;
    Size totalFrames_ = 0;
    Size usedFrames_ = 0;
    Size frameSize_ = kPageSize;
    Size hint_ = 0;
};

// General-purpose coalescing free-list kernel heap allocator (kmalloc/kfree).
// Zero CRT, zero syscalls, 16-byte aligned headers and payloads, double-free safe.
class freeListAllocator {
public:
    static constexpr Size kMinAlign = 16u;

    constexpr freeListAllocator() noexcept = default;

    freeListAllocator(Byte* base, Size capacity) noexcept {
        init(base, capacity);
    }

    void init(Byte* base, Size capacity) noexcept {
        head_ = nullptr;
        base_ = nullptr;
        capacity_ = 0;
        usedBytes_ = 0;
        if (base == nullptr || capacity < sizeof(blockHeader) + kMinAlign) {
            return;
        }
        const UintPtr rawStart = reinterpret_cast<UintPtr>(base);
        const UintPtr alignedStart = alignUp(static_cast<Size>(rawStart), kMinAlign);
        const Size lost = static_cast<Size>(alignedStart - rawStart);
        if (lost >= capacity || (capacity - lost) < sizeof(blockHeader) + kMinAlign) {
            return;
        }
        base_ = reinterpret_cast<Byte*>(alignedStart);
        capacity_ = alignDown(capacity - lost, kMinAlign);
        head_ = reinterpret_cast<blockHeader*>(base_);
        head_->size = capacity_ - sizeof(blockHeader);
        head_->next = nullptr;
        head_->prev = nullptr;
        head_->magic = kFreeMagic;
    }

    [[nodiscard]] void* alloc(Size bytes) noexcept {
        if (head_ == nullptr || bytes == 0) {
            return nullptr;
        }
        const Size alignedSize = alignUp(bytes, kMinAlign);
        if (alignedSize < bytes) {
            return nullptr; // Overflow guard.
        }
        blockHeader* cur = head_;
        while (cur != nullptr) {
            if (cur->magic == kFreeMagic && cur->size >= alignedSize) {
                const Size leftover = cur->size - alignedSize;
                if (leftover >= sizeof(blockHeader) + kMinAlign) {
                    Byte* splitAddr = reinterpret_cast<Byte*>(cur) +
                                      sizeof(blockHeader) + alignedSize;
                    blockHeader* split = reinterpret_cast<blockHeader*>(splitAddr);
                    split->size = leftover - sizeof(blockHeader);
                    split->next = cur->next;
                    split->prev = cur;
                    split->magic = kFreeMagic;
                    if (cur->next != nullptr) {
                        cur->next->prev = split;
                    }
                    cur->next = split;
                    cur->size = alignedSize;
                }
                cur->magic = kUsedMagic;
                usedBytes_ += cur->size;
                return reinterpret_cast<Byte*>(cur) + sizeof(blockHeader);
            }
            cur = cur->next;
        }
        return nullptr;
    }

    bool free(void* ptr) noexcept {
        blockHeader* hdr = validateUsedBlock(ptr);
        if (hdr == nullptr) {
            return false; // Invalid, interior, forged, or double-freed pointer.
        }
        usedBytes_ -= hdr->size;
        hdr->magic = kFreeMagic;

        // Coalesce with next block if free.
        if (hdr->next != nullptr && hdr->next->magic == kFreeMagic) {
            blockHeader* nxt = hdr->next;
            hdr->size += sizeof(blockHeader) + nxt->size;
            hdr->next = nxt->next;
            if (nxt->next != nullptr) {
                nxt->next->prev = hdr;
            }
        }
        // Coalesce with previous block if free.
        if (hdr->prev != nullptr && hdr->prev->magic == kFreeMagic) {
            blockHeader* prv = hdr->prev;
            prv->size += sizeof(blockHeader) + hdr->size;
            prv->next = hdr->next;
            if (hdr->next != nullptr) {
                hdr->next->prev = prv;
            }
        }
        return true;
    }

    [[nodiscard]] void* realloc(void* ptr, Size newBytes) noexcept {
        if (ptr == nullptr) {
            return alloc(newBytes);
        }
        if (newBytes == 0) {
            (void)free(ptr);
            return nullptr;
        }
        blockHeader* hdr = validateUsedBlock(ptr);
        if (hdr == nullptr) {
            return nullptr;
        }
        const Size alignedNew = alignUp(newBytes, kMinAlign);
        if (alignedNew < newBytes) {
            return nullptr; // Overflow guard.
        }
        if (hdr->size >= alignedNew) {
            return ptr;
        }
        void* next = alloc(newBytes);
        if (next == nullptr) {
            return nullptr;
        }
        const Byte* src = static_cast<const Byte*>(ptr);
        Byte* dst = static_cast<Byte*>(next);
        for (Size i = 0; i < hdr->size; ++i) {
            dst[i] = src[i];
        }
        (void)free(ptr);
        return next;
    }

    Size usedBytes() const noexcept { return usedBytes_; }
    Size capacity() const noexcept { return capacity_; }

private:
    static constexpr Uint32 kFreeMagic = 0x46524545u; // "FREE"
    static constexpr Uint32 kUsedMagic = 0x55534544u; // "USED"

    struct alignas(16) blockHeader {
        Size size = 0;
        blockHeader* next = nullptr;
        blockHeader* prev = nullptr;
        Uint32 magic = 0;
        Uint32 pad = 0;
    };

    blockHeader* validateUsedBlock(void* ptr) const noexcept {
        if (ptr == nullptr || base_ == nullptr || head_ == nullptr) {
            return nullptr;
        }
        const UintPtr addr = reinterpret_cast<UintPtr>(ptr);
        const UintPtr begin = reinterpret_cast<UintPtr>(base_) + sizeof(blockHeader);
        const UintPtr end = reinterpret_cast<UintPtr>(base_) + capacity_;
        if (addr < begin || addr >= end || (addr % kMinAlign) != 0) {
            return nullptr;
        }
        blockHeader* target = reinterpret_cast<blockHeader*>(
            static_cast<Byte*>(ptr) - sizeof(blockHeader));
        if (target->magic != kUsedMagic) {
            return nullptr;
        }
        // Verify node is actually in the block list (defeats forged interior pointers).
        for (blockHeader* cur = head_; cur != nullptr; cur = cur->next) {
            if (cur == target) {
                return target;
            }
        }
        return nullptr;
    }

    blockHeader* head_ = nullptr;
    Byte* base_ = nullptr;
    Size capacity_ = 0;
    Size usedBytes_ = 0;
};

} // namespace ftl::osdev
