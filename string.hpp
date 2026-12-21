#pragma once

// Compact ftl::sf::String with a 16-byte object size and small-string optimization.
// Компактная ftl::sf::String размером 16 байт с оптимизацией коротких строк.
//
// Layout / Раскладка:
//   inline: up to 15 chars plus NUL in 16 bytes; byte 15 is always 0 (tag).
//   heap:   pointer (8 bytes), u32 size, 3 pad bytes, tag 0xA5 at byte 15.
//           Capacity and allocation magic live in the block header before data.
// Strings containing an embedded NUL always use heap storage for binary lengths.

#include "hash.hpp"
#include "mt.hpp"
#include "alloc.hpp"
#include "checks.hpp"
#include "contract.hpp"
#include "diagnostics.hpp"
#include "types.hpp"

#include "types.hpp"
#include "cstr.hpp"
#include "traits.hpp"
#include "utility.hpp"

#if defined(__GNUC__) || defined(__clang__)
#define FTL_SF_STRING_NOINLINE __attribute__((noinline))
#define FTL_SF_STRING_ALWAYS_INLINE inline __attribute__((always_inline))
#else
#define FTL_SF_STRING_NOINLINE
#define FTL_SF_STRING_ALWAYS_INLINE inline
#endif

#if defined(__BYTE_ORDER__) && defined(__ORDER_LITTLE_ENDIAN__) && \
    (__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__)
#  define FTL_SF_STRING_INLINE_WORDS 1
#else
#  define FTL_SF_STRING_INLINE_WORDS 0
#endif

namespace ftl::sf {

class String {
private:
    struct HeapFields {
        char* Data;
        u32 Size;
        u8 Pad[16 - sizeof(char*) - sizeof(u32) - 1];
        u8 Tag;
    };

    struct HeapHeader {
        u64 Magic;
        usize Capacity;
    };

    union Storage {
        char Inline_[16];
        HeapFields Heap_;
    };

    static_assert(sizeof(HeapFields) == 16,
                  "String heap fields must fit in 16 bytes");
    static_assert(__builtin_offsetof(HeapFields, Tag) == 15,
                  "String heap tag must live at byte 15");
    static_assert(sizeof(HeapHeader) == 16,
                  "String heap header must be 16 bytes");
    static_assert(sizeof(Storage) == 16,
                  "String storage must be 16 bytes");

public:
    using SizeType = usize;

    static constexpr usize kInlineCapacity = 15;
    static constexpr u8 kHeapTag = 0xA5;
    static constexpr u32 kMaxHeapSize = 0xFFFFFFFFu;

    String() noexcept { ResetInlineEmpty(); }

    String(const char* text) noexcept {
        if (text == nullptr) {
            ResetInlineEmpty();
            return;
        }
        InitFromBytes(text, ftl::cstr::Len(text), true);
    }

    String(const char* text, usize length) noexcept {
        InitFromBytes(text, length, false);
    }

    String(const String& other) noexcept {
        if (!other.IsHeap()) {
            CopyStorage16(Storage_.Inline_, other.Storage_.Inline_);
            return;
        }
        InitCopyFromHeap(other);
    }

    String(String&& other) noexcept {
        if (other.IsHeap()) {
            Storage_.Heap_ = other.Storage_.Heap_;
        } else {
            CopyStorage16(Storage_.Inline_, other.Storage_.Inline_);
        }
        other.ResetInlineEmpty();
    }

    ~String() noexcept { Release(); }

    String& operator=(const String& other) noexcept {
        if (this == &other) {
            return *this;
        }
        (void)ReplaceWithCopy(other);
        return *this;
    }

    String& operator=(String&& other) noexcept {
        if (this == &other) {
            return *this;
        }
        Release();
        if (other.IsHeap()) {
            Storage_.Heap_ = other.Storage_.Heap_;
        } else {
            CopyStorage16(Storage_.Inline_, other.Storage_.Inline_);
        }
        other.ResetInlineEmpty();
        return *this;
    }

    String& operator=(const char* text) noexcept {
        if (text == nullptr) {
            clear();
            return *this;
        }
        String copy(text);
        if (text[0] != '\0' && copy.size() == 0) {
            return *this;
        }
        swap(copy);
        return *this;
    }

    FTL_SF_STRING_ALWAYS_INLINE usize size() const noexcept {
        if (IsHeap()) {
            return static_cast<usize>(Storage_.Heap_.Size);
        }
        return InlineSize();
    }

    FTL_SF_STRING_ALWAYS_INLINE usize length() const noexcept {
        return size();
    }

    usize capacity() const noexcept {
        if (!IsHeap()) {
            return kInlineCapacity;
        }
        return GetHeapHeader()->Capacity;
    }

    FTL_SF_STRING_ALWAYS_INLINE bool empty() const noexcept {
        return size() == 0;
    }

    FTL_SF_STRING_ALWAYS_INLINE const char* c_str() const noexcept {
        return IsHeap() ? Storage_.Heap_.Data : Storage_.Inline_;
    }

    FTL_SF_STRING_ALWAYS_INLINE const char* data() const noexcept {
        return c_str();
    }

    FTL_SF_STRING_ALWAYS_INLINE char* data() noexcept {
        return IsHeap() ? Storage_.Heap_.Data : Storage_.Inline_;
    }

    void clear() noexcept {
        if (IsHeap()) {
            Storage_.Heap_.Size = 0;
            Storage_.Heap_.Data[0] = '\0';
        } else {
            Zero16(Storage_.Inline_);
        }
    }

    bool reserve(usize newCapacity) noexcept {
        if (newCapacity <= capacity()) {
            return true;
        }
        if (newCapacity == kInvalidIndex ||
            newCapacity > static_cast<usize>(kMaxHeapSize)) {
            ReportOverflow(FTL_CONTRACT_FILE, FTL_CONTRACT_LINE,
                           FTL_CONTRACT_COLUMN,
                           "String reserve size overflow.",
                           "Переполнение размера reserve у String.");
            return false;
        }
        return Reallocate(newCapacity);
    }

    FTL_SF_STRING_ALWAYS_INLINE bool push_back(char value) noexcept {
        return AppendBytes(&value, 1, false);
    }

    FTL_SF_STRING_ALWAYS_INLINE bool append(const char* text) noexcept {
        if (text == nullptr) {
            return false;
        }
        return AppendBytes(text, ftl::cstr::Len(text), true);
    }

    FTL_SF_STRING_ALWAYS_INLINE bool append(const char* text,
                                            usize length) noexcept {
        return AppendBytes(text, length, false);
    }

    FTL_SF_STRING_ALWAYS_INLINE bool append(const String& other) noexcept {
        return AppendBytes(other.data(), other.size(), !other.IsHeap());
    }

    String& operator+=(const char* text) noexcept {
        (void)append(text);
        return *this;
    }

    String& operator+=(const String& other) noexcept {
        (void)append(other);
        return *this;
    }

    String& operator+=(char value) noexcept {
        (void)push_back(value);
        return *this;
    }

    int Compare(const String& other) const noexcept {
        const usize leftSize = size();
        const usize rightSize = other.size();
        const usize minimum = leftSize < rightSize ? leftSize : rightSize;
        if (minimum != 0) {
            const int result = ftl::mem::Compare(data(), other.data(), minimum);
            if (result != 0) {
                return result;
            }
        }
        if (leftSize < rightSize) {
            return -1;
        }
        if (leftSize > rightSize) {
            return 1;
        }
        return 0;
    }

    FTL_SF_STRING_ALWAYS_INLINE bool Equals(
        const String& other) const noexcept {
        if (IsHeap() || other.IsHeap()) {
            return EqualsSlow(other);
        }
        const u64 lowLeft = ftl::mem::LoadU64(Storage_.Inline_);
        const u64 lowRight = ftl::mem::LoadU64(other.Storage_.Inline_);
        if (lowLeft == lowRight) {
            if (ftl::mem::LoadU64(Storage_.Inline_ + 8) ==
                ftl::mem::LoadU64(other.Storage_.Inline_ + 8)) {
                return true;
            }
            if (ZeroByteMask(lowLeft) != 0) {
                return true;
            }
            return EqualsInlineBytes(other);
        }
        if (ZeroByteMask(lowLeft) == 0 ||
            ZeroByteMask(lowRight) == 0) {
            return false;
        }
        return EqualsInlineBytes(other);
    }

    FTL_SF_STRING_ALWAYS_INLINE bool EqualsCString(
        const char* text) const noexcept {
        if (text == nullptr) {
            return false;
        }
        if (!IsHeap()) {
            const char* bytes = Storage_.Inline_;
            for (usize i = 0; i < kInlineCapacity + 1u; ++i) {
                if (bytes[i] != text[i]) {
                    return false;
                }
                if (bytes[i] == '\0') {
                    return true;
                }
            }
            return false;
        }
        return EqualsCStringSlow(text);
    }

    usize find(char value, usize start = 0) const noexcept {
        const usize total = size();
        if (start > total) {
            return kInvalidIndex;
        }
        const char* bytes = data();
        for (usize i = start; i < total; ++i) {
            if (bytes[i] == value) {
                return i;
            }
        }
        return kInvalidIndex;
    }

    usize find(const char* needle, usize start = 0) const noexcept {
        const usize total = size();
        if (needle == nullptr || start > total) {
            return kInvalidIndex;
        }
        const usize needleLength = ftl::cstr::Len(needle);
        if (needleLength == 0) {
            return start;
        }
        if (needleLength > total - start) {
            return kInvalidIndex;
        }
        const char* bytes = data();
        const usize lastStart = total - needleLength;
        for (usize i = start; i <= lastStart; ++i) {
            if (ftl::mem::Compare(bytes + i, needle, needleLength) == 0) {
                return i;
            }
        }
        return kInvalidIndex;
    }

    usize find(const String& needle, usize start = 0) const noexcept {
        const usize total = size();
        if (start > total) {
            return kInvalidIndex;
        }
        const usize needleLength = needle.size();
        if (needleLength == 0) {
            return start;
        }
        if (needleLength > total - start) {
            return kInvalidIndex;
        }
        const char* bytes = data();
        const char* target = needle.data();
        const usize lastStart = total - needleLength;
        for (usize i = start; i <= lastStart; ++i) {
            if (ftl::mem::Compare(bytes + i, target, needleLength) == 0) {
                return i;
            }
        }
        return kInvalidIndex;
    }

    FTL_SF_STRING_ALWAYS_INLINE String substr(
        usize position, usize count = kInvalidIndex) const noexcept {
        if (!IsHeap()) {
#if FTL_SF_STRING_INLINE_WORDS
            const u64 low = ftl::mem::LoadU64(Storage_.Inline_);
            const u64 high = ftl::mem::LoadU64(Storage_.Inline_ + 8);
            const usize total = InlineSizeFromWords(low, high);
            if (position > total) {
                return String();
            }
            const usize remaining = total - position;
            const usize actual = count < remaining ? count : remaining;
            if (actual == 0) {
                return String();
            }
            return SliceInlineWords(low, high, position, actual);
#else
            const usize total = InlineSize();
            if (position > total) {
                return String();
            }
            const usize remaining = total - position;
            const usize actual = count < remaining ? count : remaining;
            if (actual == 0) {
                return String();
            }
            String result;
            for (usize i = 0; i < actual; ++i) {
                result.Storage_.Inline_[i] = Storage_.Inline_[position + i];
            }
            return result;
#endif
        }
        const usize total = static_cast<usize>(Storage_.Heap_.Size);
        if (position > total) {
            return String();
        }
        const usize remaining = total - position;
        const usize actual = count < remaining ? count : remaining;
        if (actual == 0) {
            return String();
        }
        return String(Storage_.Heap_.Data + position, actual, false);
    }

    bool Validate() const noexcept {
        const unsigned char tag =
            reinterpret_cast<const unsigned char*>(&Storage_)[kInlineCapacity];
        if (tag == 0) {
            return Storage_.Inline_[kInlineCapacity] == '\0';
        }
        if (tag != kHeapTag) {
            return false;
        }
        const char* heapData = Storage_.Heap_.Data;
        if (heapData == nullptr) {
            return false;
        }
        const HeapHeader* header = GetHeapHeader();
        if (header->Magic != kHeapMagic) {
            return false;
        }
        const usize total = static_cast<usize>(Storage_.Heap_.Size);
        if (header->Capacity == 0 ||
            header->Capacity < total ||
            header->Capacity > static_cast<usize>(kMaxHeapSize)) {
            return false;
        }
        return heapData[total] == '\0';
    }

    void swap(String& other) noexcept {
        if (this == &other) {
            return;
        }
        const bool thisHeap = IsHeap();
        const bool otherHeap = other.IsHeap();
        if (!thisHeap && !otherHeap) {
            char temporary[16];
            ftl::mem::Copy(temporary, Storage_.Inline_, 16);
            ftl::mem::Copy(Storage_.Inline_, other.Storage_.Inline_, 16);
            ftl::mem::Copy(other.Storage_.Inline_, temporary, 16);
            return;
        }
        if (thisHeap && otherHeap) {
            const HeapFields temporary = Storage_.Heap_;
            Storage_.Heap_ = other.Storage_.Heap_;
            other.Storage_.Heap_ = temporary;
            return;
        }
        if (thisHeap) {
            const HeapFields temporary = Storage_.Heap_;
            ftl::mem::Copy(Storage_.Inline_, other.Storage_.Inline_, 16);
            other.Storage_.Heap_ = temporary;
            return;
        }
        const HeapFields temporary = other.Storage_.Heap_;
        ftl::mem::Copy(other.Storage_.Inline_, Storage_.Inline_, 16);
        Storage_.Heap_ = temporary;
    }

private:
    static constexpr u64 kHeapMagic = 0x5346545354524E47ULL;
    static constexpr u64 kLowByteMasks[9] = {
        0ULL,
        0x00000000000000FFULL,
        0x000000000000FFFFULL,
        0x0000000000FFFFFFULL,
        0x00000000FFFFFFFFULL,
        0x000000FFFFFFFFFFULL,
        0x0000FFFFFFFFFFFFULL,
        0x00FFFFFFFFFFFFFFULL,
        0xFFFFFFFFFFFFFFFFULL,
    };

    struct InlineWordsTag {};

    String(const char* text, usize length, bool knownNoNul) noexcept {
        InitFromBytes(text, length, knownNoNul);
    }

    String(u64 low, u64 high, InlineWordsTag) noexcept {
        ftl::mem::StoreU64(Storage_.Inline_, low);
        ftl::mem::StoreU64(Storage_.Inline_ + 8, high);
    }

#if FTL_SF_STRING_INLINE_WORDS
    FTL_SF_STRING_ALWAYS_INLINE static String SliceInlineWords(
        u64 low, u64 high, usize position, usize actual) noexcept {
        const bool upper = position >= 8;
        const unsigned byteShift =
            static_cast<unsigned>(position & 7u) * 8u;
        const u64 selected = upper ? high : low;
        const u64 other = upper ? 0ULL : high;
        const u64 carry = other << ((64u - byteShift) & 63u);
        const u64 carryMask =
            (upper || byteShift == 0u) ? 0ULL : ~0ULL;
        u64 outLow = (selected >> byteShift) | (carry & carryMask);
        u64 outHigh = upper ? 0ULL : (high >> byteShift);
        if (actual <= 8) {
            outLow &= kLowByteMasks[actual];
            outHigh = 0;
        } else {
            const unsigned extra = static_cast<unsigned>(actual - 8);
            outHigh &= kLowByteMasks[extra];
        }
        return String(outLow, outHigh, InlineWordsTag{});
    }

    FTL_SF_STRING_ALWAYS_INLINE static bool InlineTailIsZero(
        u64 low, u64 high, usize size) noexcept {
        if (size < 8) {
            if (high != 0) {
                return false;
            }
            if (size >= 7) {
                return true;
            }
            const unsigned keptBits = static_cast<unsigned>(size + 1) * 8u;
            return (low >> keptBits) == 0;
        }
        if (size >= kInlineCapacity) {
            return true;
        }
        const unsigned keptBits =
            static_cast<unsigned>(size - 8 + 1) * 8u;
        return (high >> keptBits) == 0;
    }
#endif

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Warray-bounds"
#endif
    static u32 LoadU32(const void* p) noexcept {
#if defined(__GNUC__) || defined(__clang__)
        u32 value = 0;
        __builtin_memcpy(&value, p, sizeof(value));
        return value;
#else
        const u8* b = static_cast<const u8*>(p);
        return static_cast<u32>(b[0]) |
               (static_cast<u32>(b[1]) << 8) |
               (static_cast<u32>(b[2]) << 16) |
               (static_cast<u32>(b[3]) << 24);
#endif
    }

    static void StoreU32(void* p, u32 value) noexcept {
#if defined(__GNUC__) || defined(__clang__)
        __builtin_memcpy(p, &value, sizeof(value));
#else
        u8* b = static_cast<u8*>(p);
        b[0] = static_cast<u8>(value);
        b[1] = static_cast<u8>(value >> 8);
        b[2] = static_cast<u8>(value >> 16);
        b[3] = static_cast<u8>(value >> 24);
#endif
    }

    static u64 ZeroByteMask(u64 value) noexcept {
        return (value - 0x0101010101010101ULL) & ~value &
               0x8080808080808080ULL;
    }

    static u32 ZeroByteMask32(u32 value) noexcept {
        return (value - 0x01010101u) & ~value & 0x80808080u;
    }

    static unsigned CountTrailingZeros64(u64 value) noexcept {
#if defined(__GNUC__) || defined(__clang__)
        return static_cast<unsigned>(__builtin_ctzll(value));
#else
        unsigned count = 0;
        while ((value & 1u) == 0u) {
            value >>= 1;
            ++count;
        }
        return count;
#endif
    }

    static unsigned ZeroMask16(const char* bytes) noexcept {
        const u64 low = ftl::mem::LoadU64(bytes);
        const u64 lowMask = ZeroByteMask(low);
        if (lowMask != 0) {
            return CountTrailingZeros64(lowMask) >> 3;
        }
        const u64 high = ftl::mem::LoadU64(bytes + 8);
        const u64 highMask = ZeroByteMask(high);
        if (highMask == 0) {
            return static_cast<unsigned>(kInlineCapacity);
        }
        return 8u | (CountTrailingZeros64(highMask) >> 3);
    }

    static void Zero16(char* dst) noexcept {
        ftl::mem::StoreU64(dst, 0);
        ftl::mem::StoreU64(dst + 8, 0);
    }

    static void Copy16(char* dst, const char* src) noexcept {
        ftl::mem::StoreU64(dst, ftl::mem::LoadU64(src));
        ftl::mem::StoreU64(dst + 8, ftl::mem::LoadU64(src + 8));
    }

    static bool ContainsZero(const char* bytes, usize length) noexcept {
        usize i = 0;
        for (; i + 8 <= length; i += 8) {
            if (ZeroByteMask(ftl::mem::LoadU64(bytes + i)) != 0) {
                return true;
            }
        }
        if (i + 4 <= length) {
            if (ZeroByteMask32(LoadU32(bytes + i)) != 0) {
                return true;
            }
            i += 4;
        }
        for (; i < length; ++i) {
            if (bytes[i] == '\0') {
                return true;
            }
        }
        return false;
    }

    // Exact-length copy for small non-overlapping ranges; reads only [0, count).
    static void CopyBytesSmall(char* dst, const char* src,
                               usize count) noexcept {
        if (count >= 8) {
            ftl::mem::StoreU64(dst, ftl::mem::LoadU64(src));
            if (count > 8) {
                ftl::mem::StoreU64(dst + count - 8,
                                   ftl::mem::LoadU64(src + count - 8));
            }
            return;
        }
        if (count >= 4) {
            StoreU32(dst, LoadU32(src));
            if (count > 4) {
                StoreU32(dst + count - 4, LoadU32(src + count - 4));
            }
            return;
        }
        if (count >= 2) {
            dst[0] = src[0];
            dst[1] = src[1];
            if (count == 3) {
                dst[2] = src[2];
            }
            return;
        }
        if (count == 1) {
            dst[0] = src[0];
        }
    }

    static void CopyStorage16(char* dst, const char* src) noexcept {
        Copy16(dst, src);
    }

    // Reads only count bytes (0..8) and packs them little-endian with zero tail.
    FTL_SF_STRING_ALWAYS_INLINE static u64 LoadBytesPadded(
        const char* bytes, usize count) noexcept {
        if (count >= 4) {
            u64 result = static_cast<u64>(LoadU32(bytes));
            if (count > 4) {
                const u32 tail = LoadU32(bytes + count - 4);
                const unsigned shift =
                    (8u - static_cast<unsigned>(count)) * 8u;
                result |= (static_cast<u64>(tail) >> shift) << 32;
            }
            return result;
        }
        if (count >= 2) {
            u64 result =
                static_cast<u64>(static_cast<u8>(bytes[0])) |
                (static_cast<u64>(static_cast<u8>(bytes[1])) << 8);
            if (count == 3) {
                result |= static_cast<u64>(
                              static_cast<u8>(bytes[2])) << 16;
            }
            return result;
        }
        if (count == 1) {
            return static_cast<u64>(static_cast<u8>(bytes[0]));
        }
        return 0;
    }
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

    FTL_SF_STRING_ALWAYS_INLINE void StoreInline(const char* text,
                                                usize length) noexcept {
#if FTL_SF_STRING_INLINE_WORDS
        u64 low = 0;
        u64 high = 0;
        if (length <= 8) {
            low = LoadBytesPadded(text, length);
        } else {
            low = ftl::mem::LoadU64(text);
            const unsigned remaining =
                static_cast<unsigned>(length - 8);
            const u64 tail =
                ftl::mem::LoadU64(text + length - 8);
            high = tail >> ((8u - remaining) * 8u);
        }
        ftl::mem::StoreU64(Storage_.Inline_, low);
        ftl::mem::StoreU64(Storage_.Inline_ + 8, high);
#else
        for (usize i = 0; i < length; ++i) {
            Storage_.Inline_[i] = text[i];
        }
        for (usize i = length; i <= kInlineCapacity; ++i) {
            Storage_.Inline_[i] = '\0';
        }
#endif
    }

    FTL_SF_STRING_ALWAYS_INLINE bool IsHeap() const noexcept {
        return reinterpret_cast<const unsigned char*>(&Storage_)[kInlineCapacity] != 0;
    }

    FTL_SF_STRING_ALWAYS_INLINE static usize InlineSizeFromWords(
        u64 low, u64 high) noexcept {
        const u64 lowMask = ZeroByteMask(low);
        if (lowMask != 0) {
            return static_cast<usize>(CountTrailingZeros64(lowMask)) >> 3;
        }
        const u64 highMask = ZeroByteMask(high);
        if (highMask == 0) {
            return kInlineCapacity;
        }
        return 8u + (static_cast<usize>(CountTrailingZeros64(highMask)) >> 3);
    }

    FTL_SF_STRING_ALWAYS_INLINE usize InlineSize() const noexcept {
#if FTL_SF_STRING_INLINE_WORDS
        return InlineSizeFromWords(ftl::mem::LoadU64(Storage_.Inline_),
                                   ftl::mem::LoadU64(Storage_.Inline_ + 8));
#else
        for (usize i = 0; i <= kInlineCapacity; ++i) {
            if (Storage_.Inline_[i] == '\0') {
                return i;
            }
        }
        return kInlineCapacity;
#endif
    }

    const HeapHeader* GetHeapHeader() const noexcept {
        const u8* raw = reinterpret_cast<const u8*>(Storage_.Heap_.Data) -
                        sizeof(HeapHeader);
        return reinterpret_cast<const HeapHeader*>(raw);
    }

    void ResetInlineEmpty() noexcept {
        Zero16(Storage_.Inline_);
    }

    void SetHeap(char* heapData, usize length) noexcept {
        HeapFields fields{};
        fields.Data = heapData;
        fields.Size = static_cast<u32>(length);
        fields.Tag = kHeapTag;
        Storage_.Heap_ = fields;
    }

    FTL_SF_STRING_NOINLINE void InitCopyFromHeap(
        const String& other) noexcept {
        const usize length = other.size();
        char* newData = nullptr;
        if (!AllocHeapBlock(other.capacity(), &newData)) {
            ResetInlineEmpty();
            return;
        }
        if (length != 0) {
            ftl::mem::Copy(newData, other.data(), length);
        }
        newData[length] = '\0';
        SetHeap(newData, length);
    }

    FTL_SF_STRING_NOINLINE bool EqualsSlow(
        const String& other) const noexcept {
        const usize leftSize = size();
        if (leftSize != other.size()) {
            return false;
        }
        return leftSize == 0 ||
               ftl::mem::Equal(data(), other.data(), leftSize);
    }

    FTL_SF_STRING_NOINLINE bool EqualsInlineBytes(
        const String& other) const noexcept {
        const char* left = Storage_.Inline_;
        const char* right = other.Storage_.Inline_;
        for (usize i = 0; i < kInlineCapacity; ++i) {
            if (left[i] != right[i]) {
                return false;
            }
            if (left[i] == '\0') {
                return true;
            }
        }
        return true;
    }

    FTL_SF_STRING_NOINLINE bool EqualsCStringSlow(
        const char* text) const noexcept {
        const usize total = size();
        if (ftl::cstr::Len(text) != total) {
            return false;
        }
        return total == 0 || ftl::mem::Compare(data(), text, total) == 0;
    }

    // Replaces this with a copy; false leaves the destination unchanged on OOM.
    // Заменяет строку копией; false оставляет получатель неизменным при OOM.
    bool ReplaceWithCopy(const String& other) noexcept {
        if (!other.IsHeap()) {
            if (IsHeap()) {
                FreeHeapStorage(Storage_.Heap_.Data);
            }
            CopyStorage16(Storage_.Inline_, other.Storage_.Inline_);
            return true;
        }
        const usize length = other.size();
        const usize heapCapacity = other.capacity();
        char* newData = nullptr;
        if (!AllocHeapBlock(heapCapacity, &newData)) {
            return false;
        }
        if (length != 0) {
            ftl::mem::Copy(newData, other.data(), length);
        }
        newData[length] = '\0';
        if (IsHeap()) {
            FreeHeapStorage(Storage_.Heap_.Data);
        }
        SetHeap(newData, length);
        return true;
    }

    static void ReportOverflow(const char* file, int line, int column,
                               const char* en, const char* ru) noexcept {
        (void)contract::SoftFailure(contract::MakeFailure(
            file, line, column, contract::Kind::Overflow, "CONT-STR-01",
            "string size", en, ru,
            "Reduce the requested string size or free memory.",
            "Уменьши запрошенный размер строки или освободи память.", false));
    }

    static void ReportAllocationFailure(const char* file, int line, int column,
                                        const char* en,
                                        const char* ru) noexcept {
        (void)contract::SoftFailure(contract::MakeFailure(
            file, line, column, contract::Kind::Custom, "CONT-STR-02",
            "string allocation", en, ru,
            "Reduce the requested string size or free memory.",
            "Уменьши запрошенный размер строки или освободи память.", false));
    }

    static bool AllocHeapBlock(usize blockCapacity, char** outData) noexcept {
        if (blockCapacity == 0 ||
            blockCapacity > static_cast<usize>(kMaxHeapSize)) {
            return false;
        }
        const usize headerBytes = sizeof(HeapHeader);
        if (blockCapacity > static_cast<usize>(-1) - headerBytes - 1) {
            ReportOverflow(FTL_CONTRACT_FILE, FTL_CONTRACT_LINE,
                           FTL_CONTRACT_COLUMN,
                           "String allocation size overflow.",
                           "Переполнение размера выделения String.");
            return false;
        }
        const usize totalBytes = headerBytes + blockCapacity + 1;
        void* raw = AllocBytes(totalBytes, alignof(HeapHeader));
        if (raw == nullptr) {
            ReportAllocationFailure(FTL_CONTRACT_FILE, FTL_CONTRACT_LINE,
                FTL_CONTRACT_COLUMN,
                "String allocation failed (out of memory); operation returns false.",
                "Не удалось выделить память для String (OOM); операция вернула false.");
            return false;
        }
        HeapHeader* header = static_cast<HeapHeader*>(raw);
        header->Magic = kHeapMagic;
        header->Capacity = blockCapacity;
        u8* bytes = static_cast<u8*>(raw);
        char* newData = reinterpret_cast<char*>(bytes + headerBytes);
        newData[0] = '\0';
        *outData = newData;
        return true;
    }

    static void FreeHeapStorage(char* heapData) noexcept {
        if (heapData == nullptr) {
            return;
        }
        u8* raw = reinterpret_cast<u8*>(heapData) - sizeof(HeapHeader);
        FreeBytes(static_cast<void*>(raw));
    }

    FTL_SF_STRING_ALWAYS_INLINE void InitFromBytes(const char* text,
                                                   usize length,
                                                   bool knownNoNul) noexcept {
        if (text == nullptr) {
            ResetInlineEmpty();
            return;
        }
        if (length <= kInlineCapacity &&
            (knownNoNul || !ContainsZero(text, length))) {
            StoreInline(text, length);
            return;
        }
        InitFromBytesSlow(text, length);
    }

    FTL_SF_STRING_NOINLINE void InitFromBytesSlow(const char* text,
                                                  usize length) noexcept {
        if (text == nullptr || length == 0) {
            ResetInlineEmpty();
            return;
        }
        if (length > static_cast<usize>(kMaxHeapSize)) {
            ReportOverflow(FTL_CONTRACT_FILE, FTL_CONTRACT_LINE,
                           FTL_CONTRACT_COLUMN,
                           "String size overflow.",
                           "Переполнение размера String.");
            ResetInlineEmpty();
            return;
        }
        const usize heapCapacity = length < 16 ? 16u : length;
        char* newData = nullptr;
        if (!AllocHeapBlock(heapCapacity, &newData)) {
            ResetInlineEmpty();
            return;
        }
        ftl::mem::Copy(newData, text, length);
        newData[length] = '\0';
        SetHeap(newData, length);
    }

    usize GrowCapacity(usize required) const noexcept {
        usize newCapacity = IsHeap() ? capacity() : static_cast<usize>(16);
        if (newCapacity < 16) {
            newCapacity = 16;
        }
        const usize maxCapacity = static_cast<usize>(kMaxHeapSize);
        while (newCapacity < required) {
            if (newCapacity > maxCapacity / 2) {
                newCapacity = required;
                break;
            }
            newCapacity *= 2;
        }
        if (newCapacity > maxCapacity) {
            newCapacity = required;
        }
        return newCapacity;
    }

    bool Reallocate(usize newCapacity) noexcept {
        char* newData = nullptr;
        if (!AllocHeapBlock(newCapacity, &newData)) {
            return false;
        }
        const usize oldSize = size();
        const char* oldData = c_str();
        if (oldSize != 0) {
            ftl::mem::Copy(newData, oldData, oldSize);
        }
        newData[oldSize] = '\0';
        if (IsHeap()) {
            FreeHeapStorage(Storage_.Heap_.Data);
        }
        SetHeap(newData, oldSize);
        return true;
    }

    bool EnsureCapacityInternal(usize required, bool forceHeap) noexcept {
        if (IsHeap()) {
            if (capacity() >= required) {
                return true;
            }
            return Reallocate(GrowCapacity(required));
        }
        if (!forceHeap && required <= kInlineCapacity) {
            return true;
        }
        usize newCapacity = 16;
        const usize maxCapacity = static_cast<usize>(kMaxHeapSize);
        while (newCapacity < required) {
            if (newCapacity > maxCapacity / 2) {
                newCapacity = required;
                break;
            }
            newCapacity *= 2;
        }
        if (newCapacity > maxCapacity) {
            newCapacity = required;
        }
        return Reallocate(newCapacity);
    }

    FTL_SF_STRING_ALWAYS_INLINE bool AppendBytes(const char* bytes,
                                                usize length,
                                                bool knownNoNul) noexcept {
        if (length == 0) {
            return true;
        }
        if (bytes == nullptr) {
            return false;
        }
#if FTL_SF_STRING_INLINE_WORDS
        if (!IsHeap()) {
            if (length <= 8) {
                const u64 chunk = LoadBytesPadded(bytes, length);
                if (!knownNoNul) {
                    if ((ZeroByteMask(chunk) & kLowByteMasks[length]) != 0) {
                        return AppendBytesSlow(bytes, length, knownNoNul);
                    }
                }
                const u64 low = ftl::mem::LoadU64(Storage_.Inline_);
                const u64 high = ftl::mem::LoadU64(Storage_.Inline_ + 8);
                const usize oldSize = InlineSizeFromWords(low, high);
                if (oldSize <= kInlineCapacity - length &&
                    InlineTailIsZero(low, high, oldSize)) {
                    u64 newLow = low;
                    u64 newHigh = high;
                    if (oldSize == 0) {
                        newLow = chunk;
                        newHigh = 0;
                    } else if (oldSize < 8) {
                        const unsigned shift =
                            static_cast<unsigned>(oldSize) * 8u;
                        newLow = low | (chunk << shift);
                        newHigh = chunk >> (64u - shift);
                    } else if (oldSize == 8) {
                        newLow = low;
                        newHigh = chunk;
                    } else {
                        const unsigned shift =
                            static_cast<unsigned>(oldSize - 8u) * 8u;
                        newLow = low;
                        newHigh = high | (chunk << shift);
                    }
                    ftl::mem::StoreU64(Storage_.Inline_, newLow);
                    ftl::mem::StoreU64(Storage_.Inline_ + 8, newHigh);
                    return true;
                }
            } else if (length <= kInlineCapacity) {
                const u64 chunkLow = ftl::mem::LoadU64(bytes);
                const u64 tail =
                    ftl::mem::LoadU64(bytes + length - 8u);
                const unsigned tailShift =
                    (16u - static_cast<unsigned>(length)) * 8u;
                const u64 chunkHigh = tail >> tailShift;
                if (!knownNoNul) {
                    if (ZeroByteMask(chunkLow) != 0 ||
                        (ZeroByteMask(chunkHigh) &
                         kLowByteMasks[length - 8u]) != 0) {
                        return AppendBytesSlow(bytes, length, knownNoNul);
                    }
                }
                const u64 low = ftl::mem::LoadU64(Storage_.Inline_);
                const u64 high = ftl::mem::LoadU64(Storage_.Inline_ + 8);
                const usize oldSize = InlineSizeFromWords(low, high);
                if (oldSize <= kInlineCapacity - length &&
                    InlineTailIsZero(low, high, oldSize)) {
                    const unsigned shift =
                        static_cast<unsigned>(oldSize) * 8u;
                    const u64 carryLow =
                        oldSize == 0 ? 0ULL : (chunkLow >> (64u - shift));
                    const u64 newLow = low | (chunkLow << shift);
                    const u64 newHigh = carryLow | (chunkHigh << shift);
                    ftl::mem::StoreU64(Storage_.Inline_, newLow);
                    ftl::mem::StoreU64(Storage_.Inline_ + 8, newHigh);
                    return true;
                }
            }
        }
#endif
        return AppendBytesSlow(bytes, length, knownNoNul);
    }

    FTL_SF_STRING_NOINLINE bool AppendBytesSlow(const char* bytes,
                                                usize length,
                                                bool knownNoNul) noexcept {
        const bool wasHeap = IsHeap();
        const usize oldSize = wasHeap
                                  ? static_cast<usize>(Storage_.Heap_.Size)
                                  : InlineSize();
        if (length > static_cast<usize>(kMaxHeapSize) - oldSize) {
            ReportOverflow(FTL_CONTRACT_FILE, FTL_CONTRACT_LINE,
                           FTL_CONTRACT_COLUMN,
                           "String append size overflow.",
                           "Переполнение размера при append у String.");
            return false;
        }
        const usize required = oldSize + length;
        bool hasNul = false;
        if (!wasHeap && required <= kInlineCapacity) {
            hasNul = knownNoNul ? false : ContainsZero(bytes, length);
        }
        const char* current =
            wasHeap ? Storage_.Heap_.Data : Storage_.Inline_;
        bool aliased = false;
        usize sourceOffset = 0;
        const uptr beginAddress = reinterpret_cast<uptr>(current);
        const uptr sourceAddress = reinterpret_cast<uptr>(bytes);
        const usize span = oldSize + 1;
        if (sourceAddress >= beginAddress) {
            const usize offset =
                static_cast<usize>(sourceAddress - beginAddress);
            if (offset < span && length <= span - offset) {
                aliased = true;
                sourceOffset = offset;
            }
        }
        const bool forceHeap = hasNul || required > kInlineCapacity;
        if (!EnsureCapacityInternal(required, forceHeap)) {
            return false;
        }
        const char* source = aliased ? (data() + sourceOffset) : bytes;
        if (IsHeap()) {
            ftl::mem::Move(Storage_.Heap_.Data + oldSize, source, length);
            Storage_.Heap_.Size = static_cast<u32>(required);
            Storage_.Heap_.Data[required] = '\0';
        } else {
            // EnsureCapacityInternal(required, forceHeap) transitions to heap
            // whenever required exceeds inline capacity or a NUL is embedded.
            if (required > kInlineCapacity) {
                return false;
            }
            ftl::mem::Move(Storage_.Inline_ + oldSize, source, length);
            Storage_.Inline_[required] = '\0';
            const usize tailCount = static_cast<usize>(16) - required - 1;
            if (tailCount != 0) {
                ftl::mem::Zero(Storage_.Inline_ + required + 1, tailCount);
            }
        }
        return true;
    }

    void Release() noexcept {
        if (IsHeap()) {
            FreeHeapStorage(Storage_.Heap_.Data);
        }
    }

    Storage Storage_;
};

inline String operator+(const String& lhs, const String& rhs) noexcept {
    String result(lhs);
    (void)result.append(rhs);
    return result;
}

inline String operator+(const String& lhs, const char* rhs) noexcept {
    String result(lhs);
    (void)result.append(rhs);
    return result;
}

inline String operator+(const char* lhs, const String& rhs) noexcept {
    String result(lhs);
    (void)result.append(rhs);
    return result;
}

inline bool operator==(const String& lhs, const String& rhs) noexcept {
    return lhs.Equals(rhs);
}

inline bool operator!=(const String& lhs, const String& rhs) noexcept {
    return !lhs.Equals(rhs);
}

inline bool operator==(const String& lhs, const char* rhs) noexcept {
    return lhs.EqualsCString(rhs);
}

inline bool operator==(const char* lhs, const String& rhs) noexcept {
    return rhs.EqualsCString(lhs);
}

inline bool operator!=(const String& lhs, const char* rhs) noexcept {
    return !lhs.EqualsCString(rhs);
}

inline bool operator!=(const char* lhs, const String& rhs) noexcept {
    return !rhs.EqualsCString(lhs);
}

inline bool operator<(const String& lhs, const String& rhs) noexcept {
    return lhs.Compare(rhs) < 0;
}

inline usize StringHash(const String& value) noexcept {
    const unsigned char* bytes =
        reinterpret_cast<const unsigned char*>(value.data());
    u64 hash = 14695981039346656037ULL;
    const usize total = value.size();
    for (usize i = 0; i < total; ++i) {
        hash ^= static_cast<u64>(bytes[i]);
        hash *= 1099511628211ULL;
    }
    return static_cast<usize>(hash);
}

template <>
struct Hash<String> {
    usize operator()(const String& value) const noexcept {
        return StringHash(value);
    }
};

template <>
struct IsSfContainer<String> : ftl::TrueType {};

namespace mt {

// Synchronized string wrapper, cache-line aligned to exactly 32 bytes.
// Потокобезопасная обёртка строки, выровненная на кэш-линию ровно в 32 байта.
class alignas(32) String {
public:
    String() noexcept = default;

    String(const char* text) noexcept : Data_(text) {}

    String(const char* text, usize length) noexcept : Data_(text, length) {}

    String(const ::ftl::sf::String& text) noexcept : Data_(text) {}

    String(const String&) = delete;
    String& operator=(const String&) = delete;
    String(String&&) = delete;
    String& operator=(String&&) = delete;

    bool append(const char* text) noexcept {
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(Mutex_);
        const bool ok = Data_.append(text);
        CheckInvariant();
        return ok;
    }

    bool append(const char* text, usize length) noexcept {
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(Mutex_);
        const bool ok = Data_.append(text, length);
        CheckInvariant();
        return ok;
    }

    bool append(const ::ftl::sf::String& other) noexcept {
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(Mutex_);
        const bool ok = Data_.append(other);
        CheckInvariant();
        return ok;
    }

    bool push_back(char value) noexcept {
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(Mutex_);
        const bool ok = Data_.push_back(value);
        CheckInvariant();
        return ok;
    }

    void clear() noexcept {
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(Mutex_);
        Data_.clear();
        CheckInvariant();
    }

    bool reserve(usize newCapacity) noexcept {
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(Mutex_);
        const bool ok = Data_.reserve(newCapacity);
        CheckInvariant();
        return ok;
    }

    usize size() const noexcept {
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(Mutex_);
        return Data_.size();
    }

    usize length() const noexcept {
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(Mutex_);
        return Data_.length();
    }

    usize capacity() const noexcept {
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(Mutex_);
        return Data_.capacity();
    }

    bool empty() const noexcept {
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(Mutex_);
        return Data_.empty();
    }

    template <typename Fn>
    decltype(auto) WithLock(Fn&& fn) noexcept {
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(Mutex_);
        return ftl::Forward<Fn>(fn)(Data_);
    }

    template <typename Fn>
    decltype(auto) WithLock(Fn&& fn) const noexcept {
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(Mutex_);
        return ftl::Forward<Fn>(fn)(Data_);
    }

    template <typename Fn>
    decltype(auto) edit(Fn&& fn) noexcept {
        return WithLock(ftl::Forward<Fn>(fn));
    }

    template <typename Fn>
    decltype(auto) view(Fn&& fn) const noexcept {
        return WithLock(ftl::Forward<Fn>(fn));
    }

    template <typename Fn>
    bool TryWithLock(Fn&& fn) noexcept {
        if (!Mutex_.try_lock()) {
            return false;
        }
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(Mutex_,
                                                     ::ftl::mt::adopt_lock);
        ftl::Forward<Fn>(fn)(Data_);
        return true;
    }

    template <typename Fn>
    bool TryWithLock(Fn&& fn) const noexcept {
        if (!Mutex_.try_lock()) {
            return false;
        }
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(Mutex_,
                                                     ::ftl::mt::adopt_lock);
        ftl::Forward<Fn>(fn)(Data_);
        return true;
    }

    ::ftl::sf::String Snapshot() const noexcept {
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(Mutex_);
        CheckInvariant();
        return Data_;
    }

private:
    void CheckInvariant() const noexcept {
        if constexpr (::ftl::sf::kConcurrentChecks && ::ftl::sf::kInvariantChecks) {
            if (!Data_.Validate()) {
                ::ftl::sf::contract::HandleFailure(
                    ::ftl::sf::contract::MakeFailure(
                        FTL_CONTRACT_FILE, FTL_CONTRACT_LINE,
                        FTL_CONTRACT_COLUMN,
                        ::ftl::sf::contract::Kind::Invariant, "CONT-MT-103",
                        "Data_.Validate()",
                        "ftl::sf::mt::String invariant check failed; metadata is corrupted.",
                        "Проверка инвариантов ftl::sf::mt::String не прошла; метаданные повреждены.",
                        "Run with Hard safety level and sanitizers; check for concurrent direct access.",
                        "Запусти с уровнем Hard и санитайзерами; проверь прямой доступ из потоков."));
            }
        }
    }

    mutable ::ftl::mt::Mutex Mutex_;
    ::ftl::sf::String Data_;
};

} // namespace mt

template <>
struct IsMtSafeContainer<mt::String> : ftl::TrueType {};
template <>
struct IsThreadSafeContainer<mt::String> : ftl::TrueType {};

static_assert(sizeof(String) == 16, "ftl::sf::String must be exactly 16 bytes");
static_assert(alignof(String) <= 16, "ftl::sf::String alignment must be <= 16");
static_assert(sizeof(mt::String) == 32, "ftl::sf::mt::String must be exactly 32 bytes");
static_assert(alignof(mt::String) == 32,
              "ftl::sf::mt::String must be 32-byte aligned");

using string = String;
namespace mt {
using string = String;
}

} // namespace ftl::sf

#undef FTL_SF_STRING_NOINLINE
#undef FTL_SF_STRING_ALWAYS_INLINE
#undef FTL_SF_STRING_INLINE_WORDS
