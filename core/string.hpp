#pragma once

// Release core string: 16-byte object with 15-char SSO and binary-safe heap.
// Базовый release string: объект 16 байт, SSO на 15 символов и бинарно-безопасная куча.
//
// Layout / Раскладка:
//   inline: up to 15 chars plus NUL; byte 15 is zero.
//   heap:   pointer (8 bytes), Uint32 size, padding, tag 0xA5 at byte 15;
//           capacity and magic live in a 16-byte header before the data.
// Strings with an embedded NUL always use heap storage.
// Строки со встроенным NUL всегда хранятся в куче.

#include "../types.hpp"
#include "../traits.hpp"
#include "../utility.hpp"
#include "../memory.hpp"
#include "../cstr.hpp"
#include "container_detail.hpp"

#if defined(__GNUC__) || defined(__clang__)
#define FTL_CORE_STRING_NOINLINE __attribute__((noinline))
#define FTL_CORE_STRING_ALWAYS_INLINE inline __attribute__((always_inline))
#else
#define FTL_CORE_STRING_NOINLINE
#define FTL_CORE_STRING_ALWAYS_INLINE inline
#endif

#if defined(__BYTE_ORDER__) && defined(__ORDER_LITTLE_ENDIAN__) && \
    (__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__)
#  define FTL_CORE_STRING_INLINE_WORDS 1
#else
#  define FTL_CORE_STRING_INLINE_WORDS 0
#endif

namespace ftl {

class string {
private:
    struct HeapFields {
        char* Data;
        Uint32 Size;
        Uint8 Pad[16 - sizeof(char*) - sizeof(Uint32) - 1];
        Uint8 Tag;
    };

    struct HeapHeader {
        Uint64 Magic;
        Size Capacity;
    };

    union Storage {
        char Inline_[16];
        HeapFields Heap_;
    };

    static_assert(sizeof(HeapFields) == 16,
                  "string heap fields must fit in 16 bytes");
    static_assert(FTL_OFFSETOF(HeapFields, Tag) == 15,
                  "string heap tag must live at byte 15");
    static_assert(sizeof(HeapHeader) == 16,
                  "string heap header must be 16 bytes");
    static_assert(sizeof(Storage) == 16, "string storage must be 16 bytes");

public:
    using SizeType = Size;

    static constexpr Size kInlineCapacity = 15;
    static constexpr Uint8 kHeapTag = 0xA5;
    static constexpr Uint32 kMaxHeapSize = 0xFFFFFFFFu;

    FTL_CORE_STRING_ALWAYS_INLINE string() noexcept { ResetInlineEmpty(); }

    string(const char* text) noexcept {
        if (text == nullptr) {
            ResetInlineEmpty();
            return;
        }
        InitFromBytes(text, ftl::cstr::Len(text), true);
    }

    string(const char* text, Size length) noexcept {
        InitFromBytes(text, length, false);
    }

    FTL_CORE_STRING_ALWAYS_INLINE string(const string& other) noexcept {
        if (!other.IsHeap()) {
            CopyStorage16(Storage_.Inline_, other.Storage_.Inline_);
            return;
        }
        InitCopyFromHeap(other);
    }

    FTL_CORE_STRING_ALWAYS_INLINE string(string&& other) noexcept {
        if (other.IsHeap()) {
            Storage_.Heap_ = other.Storage_.Heap_;
        } else {
            Uint64 low = ftl::mem::LoadU64(other.Storage_.Inline_);
            Uint64 high = ftl::mem::LoadU64(other.Storage_.Inline_ + 8);
            // Keep split 8-byte moves so GCC does not merge them into a
            // 16-byte reload of the just-stored substr temporary.
#if defined(__GNUC__) || defined(__clang__)
            __asm__ __volatile__("" : "+r"(low), "+r"(high));
#endif
            ftl::mem::StoreU64(Storage_.Inline_, low);
            ftl::mem::StoreU64(Storage_.Inline_ + 8, high);
        }
        other.ResetInlineEmpty();
    }

    FTL_CORE_STRING_ALWAYS_INLINE ~string() noexcept { Release(); }

    // Assignment leaves the destination unchanged on allocation failure.
    // Присваивание оставляет получатель неизменным при отказе выделения памяти.
    string& operator=(const string& other) noexcept {
        if (this == &other) {
            return *this;
        }
        if (!ReplaceWithCopy(other)) {
            return *this;
        }
        return *this;
    }

    string& operator=(string&& other) noexcept {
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

    string& operator=(const char* text) noexcept {
        if (text == nullptr) {
            clear();
            return *this;
        }
        string copy(text);
        if (text[0] != '\0' && copy.size() == 0) {
            return *this;
        }
        swap(copy);
        return *this;
    }

    FTL_CORE_STRING_ALWAYS_INLINE Size size() const noexcept {
        if (IsHeap()) {
            return static_cast<Size>(Storage_.Heap_.Size);
        }
        return InlineSize();
    }

    FTL_CORE_STRING_ALWAYS_INLINE Size length() const noexcept {
        return size();
    }

    Size capacity() const noexcept {
        if (IsHeap()) {
            return GetHeapHeader()->Capacity;
        }
        return kInlineCapacity;
    }

    FTL_CORE_STRING_ALWAYS_INLINE bool empty() const noexcept {
        return size() == 0;
    }

    FTL_CORE_STRING_ALWAYS_INLINE const char* c_str() const noexcept {
        return IsHeap() ? Storage_.Heap_.Data : Storage_.Inline_;
    }

    FTL_CORE_STRING_ALWAYS_INLINE const char* data() const noexcept {
        return c_str();
    }

    FTL_CORE_STRING_ALWAYS_INLINE char* data() noexcept {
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

    bool reserve(Size newCapacity) noexcept {
        if (newCapacity <= capacity()) {
            return true;
        }
        if (newCapacity == kInvalidIndex ||
            newCapacity > static_cast<Size>(kMaxHeapSize)) {
            return false;
        }
        return Reallocate(newCapacity);
    }

    FTL_CORE_STRING_ALWAYS_INLINE bool push_back(char value) noexcept {
        return AppendBytes(&value, 1, false);
    }

    FTL_CORE_STRING_ALWAYS_INLINE bool append(const char* text) noexcept {
        if (text == nullptr) {
            return false;
        }
        return AppendBytes(text, ftl::cstr::Len(text), true);
    }

    FTL_CORE_STRING_ALWAYS_INLINE bool append(const char* text,
                                              Size length) noexcept {
        return AppendBytes(text, length, false);
    }

    FTL_CORE_STRING_ALWAYS_INLINE bool append(const string& other) noexcept {
        return AppendBytes(other.data(), other.size(), !other.IsHeap());
    }

    string& operator+=(const char* text) noexcept {
        (void)append(text);
        return *this;
    }

    string& operator+=(const string& other) noexcept {
        (void)append(other);
        return *this;
    }

    string& operator+=(char value) noexcept {
        (void)push_back(value);
        return *this;
    }

    int Compare(const string& other) const noexcept {
        const Size leftSize = size();
        const Size rightSize = other.size();
        const Size minimum = leftSize < rightSize ? leftSize : rightSize;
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

    FTL_CORE_STRING_ALWAYS_INLINE bool Equals(const string& other) const noexcept {
        if (IsHeap() || other.IsHeap()) {
            return EqualsSlow(other);
        }
        const Uint64 lowLeft = ftl::mem::LoadU64(Storage_.Inline_);
        const Uint64 lowRight = ftl::mem::LoadU64(other.Storage_.Inline_);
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

    FTL_CORE_STRING_ALWAYS_INLINE bool EqualsCString(const char* text) const noexcept {
        if (text == nullptr) {
            return false;
        }
        if (!IsHeap()) {
            const char* bytes = Storage_.Inline_;
            for (Size i = 0; i < kInlineCapacity + 1u; ++i) {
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

    FTL_CORE_STRING_ALWAYS_INLINE Size find(char value, Size start = 0) const noexcept {
#if FTL_CORE_STRING_INLINE_WORDS
        if (!IsHeap()) {
            if (start >= kInlineCapacity) {
                return kInvalidIndex;
            }
            const Uint8 target = static_cast<Uint8>(value);
            // SSO strings never contain an embedded NUL before total.
            if (target == 0) {
                return kInvalidIndex;
            }
#if defined(__SSE2__) && defined(__x86_64__) && \
    !defined(FTL_SIMD_DISABLE_SSE2) && \
    (defined(__GNUC__) || defined(__clang__))
            typedef char FtlStringVec16
                __attribute__((vector_size(16)));
            FtlStringVec16 bytes;
            __builtin_memcpy(&bytes, Storage_.Inline_, sizeof(bytes));
            const char stored = static_cast<char>(value);
            const FtlStringVec16 pattern = {
                stored, stored, stored, stored, stored, stored, stored, stored,
                stored, stored, stored, stored, stored, stored, stored, stored,
            };
            const FtlStringVec16 zeros = {
                0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            };
            Uint32 zeroMask = static_cast<Uint32>(
                __builtin_ia32_pmovmskb128(bytes == zeros));
            Uint32 mask = static_cast<Uint32>(
                __builtin_ia32_pmovmskb128(bytes == pattern));
            // Byte 15 is always zero for inline strings, so zeroMask != 0.
            const Uint32 within =
                (zeroMask & (0u - zeroMask)) - 1u;
            mask &= within &
                    ~((1u << static_cast<unsigned>(start)) - 1u);
            return mask == 0
                ? kInvalidIndex
                : static_cast<Size>(__builtin_ctz(mask));
#else
            const Uint64 low = ftl::mem::LoadU64(Storage_.Inline_);
            const Uint64 high = ftl::mem::LoadU64(Storage_.Inline_ + 8);
            const Size total = InlineSizeFromWords(low, high);
            if (start >= total) {
                return kInvalidIndex;
            }
            const Uint64 pattern = static_cast<Uint64>(target) *
                                   static_cast<Uint64>(0x0101010101010101ULL);
            const Uint64 ones = static_cast<Uint64>(0x0101010101010101ULL);
            const Uint64 highs = static_cast<Uint64>(0x8080808080808080ULL);
            const Size lowEnd = total < 8 ? total : 8;
            const Size lowStart = start < 8 ? start : 8;
            const Size highEnd = total > 8 ? total - 8 : 0;
            const Size highStart = start > 8 ? start - 8 : 0;
            const Uint64 maskedLow = low ^ pattern;
            const Uint64 maskedHigh = high ^ pattern;
            Uint64 lowHits =
                (maskedLow - ones) & ~maskedLow & highs &
                kLowByteMasks[lowEnd] & ~kLowByteMasks[lowStart];
            Uint64 highHits =
                (maskedHigh - ones) & ~maskedHigh & highs &
                kLowByteMasks[highEnd] & ~kLowByteMasks[highStart];
            while ((lowHits | highHits) != 0) {
                const Uint64 lowPivot = lowHits | (0ULL - lowHits);
                const Uint64 lowMaskAll = 0ULL - (lowPivot >> 63u);
                const Uint64 chosenAll =
                    (lowHits & lowMaskAll) | (highHits & ~lowMaskAll);
                const Uint64 chosen = chosenAll & (0ULL - chosenAll);
                const Size base = 8u & static_cast<Size>(~lowMaskAll);
                const Size candidate =
                    base +
                    (static_cast<Size>(CountTrailingZeros64(chosen)) >> 3);
                if (static_cast<Uint8>(Storage_.Inline_[candidate]) == target) {
                    return candidate;
                }
                lowHits &= ~(chosen & lowMaskAll);
                highHits &= ~(chosen & ~lowMaskAll);
            }
            return kInvalidIndex;
#endif
        }
#endif
#if FTL_CORE_STRING_INLINE_WORDS
        const Size total = static_cast<Size>(Storage_.Heap_.Size);
        if (start >= total) {
            return kInvalidIndex;
        }
        const char* bytes = Storage_.Heap_.Data;
#else
        const Size total = size();
        if (start >= total) {
            return kInvalidIndex;
        }
        const char* bytes = data();
#endif
        const void* match = ftl::mem::FindByte(
            bytes + start, static_cast<unsigned char>(value), total - start);
        if (match == nullptr) {
            return kInvalidIndex;
        }
        return static_cast<Size>(static_cast<const char*>(match) - bytes);
    }

    FTL_CORE_STRING_ALWAYS_INLINE Size find(const char* needle, Size start = 0) const noexcept {
        const Size total = size();
        if (needle == nullptr || start > total) {
            return kInvalidIndex;
        }
        const Size needleLength = ftl::cstr::Len(needle);
        if (needleLength == 0) {
            return start;
        }
        if (needleLength > total - start) {
            return kInvalidIndex;
        }
        const char* bytes = data();
        if (total <= 32) {
            return FindSmall(bytes, total - needleLength, needle,
                             needleLength, start);
        }
        return FindBytes(bytes, total, needle, needleLength, start);
    }

    FTL_CORE_STRING_ALWAYS_INLINE Size find(const string& needle, Size start = 0) const noexcept {
        const Size total = size();
        if (start > total) {
            return kInvalidIndex;
        }
        const Size needleLength = needle.size();
        if (needleLength == 0) {
            return start;
        }
        if (needleLength > total - start) {
            return kInvalidIndex;
        }
        const char* bytes = data();
        if (total <= 32) {
            return FindSmall(bytes, total - needleLength, needle.data(),
                             needleLength, start);
        }
        return FindBytes(bytes, total, needle.data(), needleLength, start);
    }

    FTL_CORE_STRING_ALWAYS_INLINE string substr(
        Size position, Size count = kInvalidIndex) const noexcept {
        if (!IsHeap()) {
#if FTL_CORE_STRING_INLINE_WORDS
            const Uint64 low = ftl::mem::LoadU64(Storage_.Inline_);
            const Uint64 high = ftl::mem::LoadU64(Storage_.Inline_ + 8);
            const Size total = InlineSizeFromWords(low, high);
            if (position > total) {
                return string();
            }
            const Size remaining = total - position;
            const Size actual = count < remaining ? count : remaining;
            if (actual == 0) {
                return string();
            }
            return SliceInlineWords(low, high, position, actual);
#else
            const Size total = InlineSize();
            if (position > total) {
                return string();
            }
            const Size remaining = total - position;
            const Size actual = count < remaining ? count : remaining;
            if (actual == 0) {
                return string();
            }
            string result;
            for (Size i = 0; i < actual; ++i) {
                result.Storage_.Inline_[i] = Storage_.Inline_[position + i];
            }
            return result;
#endif
        }
        const Size total = static_cast<Size>(Storage_.Heap_.Size);
        if (position > total) {
            return string();
        }
        const Size remaining = total - position;
        const Size actual = count < remaining ? count : remaining;
        if (actual == 0) {
            return string();
        }
        return string(Storage_.Heap_.Data + position, actual, false);
    }

    void swap(string& other) noexcept {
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
#if defined(__GNUC__) || defined(__clang__)
#  pragma GCC diagnostic push
#  pragma GCC diagnostic ignored "-Warray-bounds"
#endif
    FTL_CORE_STRING_ALWAYS_INLINE static Size FindSmall(
        const char* bytes, Size lastStart, const char* needle,
        Size needleLength, Size start) noexcept {
        const Uint8 first = static_cast<Uint8>(needle[0]);
        if (needleLength == 1) {
            const void* match = ftl::mem::FindByte(
                bytes + start, first, lastStart + 1 - start);
            return match == nullptr
                ? kInvalidIndex
                : static_cast<Size>(
                      static_cast<const char*>(match) - bytes);
        }
#if FTL_CORE_STRING_INLINE_WORDS
        const Size total = lastStart + needleLength;
        if (total <= kInlineCapacity) {
            const Uint8 second = static_cast<Uint8>(needle[1]);
#if defined(__SSE2__) && defined(__x86_64__) && \
    !defined(FTL_SIMD_DISABLE_SSE2) && \
    (defined(__GNUC__) || defined(__clang__))
            typedef char FtlStringFindVec16
                __attribute__((vector_size(16)));
            FtlStringFindVec16 haystack;
            __builtin_memcpy(&haystack, bytes, sizeof(haystack));
            const char firstChar = static_cast<char>(first);
            const char secondChar = static_cast<char>(second);
            const FtlStringFindVec16 firstPattern = {
                firstChar, firstChar, firstChar, firstChar,
                firstChar, firstChar, firstChar, firstChar,
                firstChar, firstChar, firstChar, firstChar,
                firstChar, firstChar, firstChar, firstChar,
            };
            const FtlStringFindVec16 secondPattern = {
                secondChar, secondChar, secondChar, secondChar,
                secondChar, secondChar, secondChar, secondChar,
                secondChar, secondChar, secondChar, secondChar,
                secondChar, secondChar, secondChar, secondChar,
            };
            const Uint32 firstMask = static_cast<Uint32>(
                __builtin_ia32_pmovmskb128(haystack == firstPattern));
            const Uint32 secondMask = static_cast<Uint32>(
                __builtin_ia32_pmovmskb128(haystack == secondPattern));
            const Uint32 rangeMask =
                ((1u << static_cast<unsigned>(lastStart + 1)) - 1u) &
                ~((1u << static_cast<unsigned>(start)) - 1u);
            Uint32 candidates = firstMask & (secondMask >> 1) & rangeMask;
            while (candidates != 0) {
                const Size candidate =
                    static_cast<Size>(__builtin_ctz(candidates));
                if (needleLength == 2 ||
                    ftl::mem::Equal(bytes + candidate + 2, needle + 2,
                                     needleLength - 2)) {
                    return candidate;
                }
                candidates &= candidates - 1u;
            }
            return kInvalidIndex;
#else
            const Uint64 ones = static_cast<Uint64>(0x0101010101010101ULL);
            const Uint64 highs = static_cast<Uint64>(0x8080808080808080ULL);
            const Uint64 pattern0 = static_cast<Uint64>(first) * ones;
            const Uint64 pattern1 = static_cast<Uint64>(second) * ones;
            const Uint64 low = ftl::mem::LoadU64(bytes);
            const Uint64 high = ftl::mem::LoadU64(bytes + 8);
            const Uint64 low0 = low ^ pattern0;
            const Uint64 high0 = high ^ pattern0;
            const Uint64 low1 = low ^ pattern1;
            const Uint64 high1 = high ^ pattern1;
            const Uint64 match0Low = (low0 - ones) & ~low0 & highs;
            const Uint64 match0High = (high0 - ones) & ~high0 & highs;
            const Uint64 match1Low = (low1 - ones) & ~low1 & highs;
            const Uint64 match1High = (high1 - ones) & ~high1 & highs;
            Uint64 candidatesLow =
                match0Low &
                ((match1Low >> 8) | ((match1High & 0x80ULL) << 56));
            Uint64 candidatesHigh = match0High & (match1High >> 8);
            const Size endCount = lastStart + 1;
            const Size lowEnd = endCount < 8 ? endCount : 8;
            const Size lowStart = start < 8 ? start : 8;
            const Size highEnd =
                (endCount - 8) &
                (0u - static_cast<Size>(endCount > 8));
            const Size highStart =
                (start - 8) & (0u - static_cast<Size>(start > 8));
            candidatesLow &=
                kLowByteMasks[lowEnd] & ~kLowByteMasks[lowStart];
            candidatesHigh &=
                kLowByteMasks[highEnd] & ~kLowByteMasks[highStart];
            if ((candidatesLow | candidatesHigh) == 0) {
                return kInvalidIndex;
            }
            for (;;) {
                const Uint64 lowPivot =
                    candidatesLow | (0ULL - candidatesLow);
                const Uint64 lowMaskAll = 0ULL - (lowPivot >> 63u);
                const Uint64 chosenAll =
                    (candidatesLow & lowMaskAll) |
                    (candidatesHigh & ~lowMaskAll);
                const Uint64 chosen = chosenAll & (0ULL - chosenAll);
                const Size baseOffset =
                    8u & static_cast<Size>(~lowMaskAll);
                const Size candidate =
                    baseOffset +
                    (static_cast<Size>(CountTrailingZeros64(chosen)) >> 3);
                if (static_cast<Uint8>(bytes[candidate]) == first &&
                    static_cast<Uint8>(bytes[candidate + 1]) == second &&
                    (needleLength == 2 ||
                     ftl::mem::Equal(bytes + candidate + 2, needle + 2,
                                     needleLength - 2))) {
                    return candidate;
                }
                candidatesLow &= ~(chosen & lowMaskAll);
                candidatesHigh &= ~(chosen & ~lowMaskAll);
                if ((candidatesLow | candidatesHigh) == 0) {
                    return kInvalidIndex;
                }
            }
#endif
        }
#endif
#if defined(__SSE2__) && defined(__x86_64__) && \
    !defined(FTL_SIMD_DISABLE_SSE2) && \
    (defined(__GNUC__) || defined(__clang__))
        {
            const Size totalLen = lastStart + needleLength;
            if (totalLen >= 17 && totalLen <= 32) {
                typedef char FtlStringFindVec16b
                    __attribute__((vector_size(16)));
                const char firstChar = static_cast<char>(first);
                const FtlStringFindVec16b firstPat = {
                    firstChar, firstChar, firstChar, firstChar,
                    firstChar, firstChar, firstChar, firstChar,
                    firstChar, firstChar, firstChar, firstChar,
                    firstChar, firstChar, firstChar, firstChar,
                };
                FtlStringFindVec16b h0, h1;
                __builtin_memcpy(&h0, bytes, 16);
                const Size tailOff = totalLen - 16;
                __builtin_memcpy(&h1, bytes + tailOff, 16);
                const Uint32 m0 = static_cast<Uint32>(
                    __builtin_ia32_pmovmskb128(h0 == firstPat));
                const Uint32 m1 = static_cast<Uint32>(
                    __builtin_ia32_pmovmskb128(h1 == firstPat));
                const Uint64 combined =
                    static_cast<Uint64>(m0) |
                    (static_cast<Uint64>(m1) << static_cast<unsigned>(tailOff));
                const Uint64 endMask = (lastStart + 1 >= 64)
                    ? ~0ULL
                    : ((1ULL << static_cast<unsigned>(lastStart + 1)) - 1ULL);
                const Uint64 startMask = (start >= 64)
                    ? 0ULL
                    : ~((1ULL << static_cast<unsigned>(start)) - 1ULL);
                Uint64 candidates = combined & endMask & startMask;
                while (candidates != 0) {
                    const Size candidate =
                        static_cast<Size>(__builtin_ctzll(candidates));
                    if (ftl::mem::Equal(bytes + candidate + 1, needle + 1,
                                        needleLength - 1)) {
                        return candidate;
                    }
                    candidates &= candidates - 1ULL;
                }
                return kInvalidIndex;
            }
        }
#endif
        const Uint16 wanted = ftl::mem::detail::LoadU16Unaligned(needle);
        for (Size i = start; i <= lastStart; ++i) {
            if (ftl::mem::detail::LoadU16Unaligned(bytes + i) == wanted &&
                (needleLength == 2 ||
                 ftl::mem::Equal(bytes + i + 2, needle + 2,
                                 needleLength - 2))) {
                return i;
            }
        }
        return kInvalidIndex;
    }

#if defined(__GNUC__) || defined(__clang__)
#  pragma GCC diagnostic pop
#endif
    FTL_CORE_STRING_NOINLINE static Size FindBytes(const char* bytes, Size total, const char* needle,
                          Size needleLength, Size start) noexcept {
        const unsigned char first = static_cast<unsigned char>(needle[0]);
        if (needleLength == 1) {
            const void* match = ftl::mem::FindByte(
                bytes + start, first, total - start);
            if (match == nullptr) {
                return kInvalidIndex;
            }
            return static_cast<Size>(static_cast<const char*>(match) - bytes);
        }
        const Uint8* match = ftl::mem::detail::FindSubstring(
            reinterpret_cast<const Uint8*>(bytes), total,
            reinterpret_cast<const Uint8*>(needle), needleLength, start);
        if (match == nullptr) {
            return kInvalidIndex;
        }
        return static_cast<Size>(
            reinterpret_cast<const char*>(match) - bytes);
    }

    static constexpr Uint64 kHeapMagic = 0x5346545354524E47ULL;
    static constexpr Uint64 kLowByteMasks[9] = {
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

    string(const char* text, Size length, bool knownNoNul) noexcept {
        InitFromBytes(text, length, knownNoNul);
    }

    string(Uint64 low, Uint64 high, InlineWordsTag) noexcept {
        ftl::mem::StoreU64(Storage_.Inline_, low);
        ftl::mem::StoreU64(Storage_.Inline_ + 8, high);
    }

#if FTL_CORE_STRING_INLINE_WORDS
    FTL_CORE_STRING_ALWAYS_INLINE static string SliceInlineWords(
        Uint64 low, Uint64 high, Size position, Size actual) noexcept {
        const bool upper = position >= 8;
        const unsigned byteShift =
            static_cast<unsigned>(position & 7u) * 8u;
        const Uint64 selected = upper ? high : low;
        const Uint64 other = upper ? 0ULL : high;
        const Uint64 carry = other << ((64u - byteShift) & 63u);
        const Uint64 carryMask =
            (upper || byteShift == 0u) ? 0ULL : ~0ULL;
        Uint64 outLow = (selected >> byteShift) | (carry & carryMask);
        Uint64 outHigh = upper ? 0ULL : (high >> byteShift);
        if (actual <= 8) {
            outLow &= kLowByteMasks[actual];
            outHigh = 0;
        } else {
            const unsigned extra = static_cast<unsigned>(actual - 8);
            outHigh &= kLowByteMasks[extra];
        }
        return string(outLow, outHigh, InlineWordsTag{});
    }

    FTL_CORE_STRING_ALWAYS_INLINE static bool InlineTailIsZero(
        Uint64 low, Uint64 high, Size size) noexcept {
        const Size lowIndex = size < 8 ? size : 8;
        const Uint64 lowMask = kLowByteMasks[lowIndex];
        const Uint64 upper =
            0ULL - static_cast<Uint64>(size >= 8);
        const Uint64 highMask = kLowByteMasks[size & 7u] & upper;
        return ((low & ~lowMask) | (high & ~highMask)) == 0;
    }
#endif

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Warray-bounds"
#endif
    FTL_CORE_STRING_ALWAYS_INLINE static Uint32 LoadU32(const void* p) noexcept {
#if defined(__GNUC__) || defined(__clang__)
        Uint32 value = 0;
        __builtin_memcpy(&value, p, sizeof(value));
        return value;
#else
        const Uint8* b = static_cast<const Uint8*>(p);
        return static_cast<Uint32>(b[0]) |
               (static_cast<Uint32>(b[1]) << 8) |
               (static_cast<Uint32>(b[2]) << 16) |
               (static_cast<Uint32>(b[3]) << 24);
#endif
    }

    FTL_CORE_STRING_ALWAYS_INLINE static void StoreU32(void* p, Uint32 value) noexcept {
#if defined(__GNUC__) || defined(__clang__)
        __builtin_memcpy(p, &value, sizeof(value));
#else
        Uint8* b = static_cast<Uint8*>(p);
        b[0] = static_cast<Uint8>(value);
        b[1] = static_cast<Uint8>(value >> 8);
        b[2] = static_cast<Uint8>(value >> 16);
        b[3] = static_cast<Uint8>(value >> 24);
#endif
    }

    FTL_CORE_STRING_ALWAYS_INLINE static Uint64 ZeroByteMask(Uint64 value) noexcept {
        return (value - 0x0101010101010101ULL) & ~value &
               0x8080808080808080ULL;
    }

    FTL_CORE_STRING_ALWAYS_INLINE static Uint32 ZeroByteMask32(Uint32 value) noexcept {
        return (value - 0x01010101u) & ~value & 0x80808080u;
    }

    FTL_CORE_STRING_ALWAYS_INLINE static unsigned CountTrailingZeros64(Uint64 value) noexcept {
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

    FTL_CORE_STRING_ALWAYS_INLINE static unsigned ZeroMask16(const char* bytes) noexcept {
        const Uint64 low = ftl::mem::LoadU64(bytes);
        const Uint64 lowMask = ZeroByteMask(low);
        if (lowMask != 0) {
            return CountTrailingZeros64(lowMask) >> 3;
        }
        const Uint64 high = ftl::mem::LoadU64(bytes + 8);
        const Uint64 highMask = ZeroByteMask(high);
        if (highMask == 0) {
            return static_cast<unsigned>(kInlineCapacity);
        }
        return 8u | (CountTrailingZeros64(highMask) >> 3);
    }

    FTL_CORE_STRING_ALWAYS_INLINE static void Zero16(char* dst) noexcept {
        ftl::mem::StoreU64(dst, 0);
        ftl::mem::StoreU64(dst + 8, 0);
    }

    FTL_CORE_STRING_ALWAYS_INLINE static void Copy16(char* dst, const char* src) noexcept {
        ftl::mem::StoreU64(dst, ftl::mem::LoadU64(src));
        ftl::mem::StoreU64(dst + 8, ftl::mem::LoadU64(src + 8));
    }

    static bool ContainsZero(const char* bytes, Size length) noexcept {
        Size i = 0;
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
                               Size count) noexcept {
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

    FTL_CORE_STRING_ALWAYS_INLINE static void CopyStorage16(char* dst, const char* src) noexcept {
        Copy16(dst, src);
    }

    // Reads only count bytes (0..8) and packs them little-endian with zero tail.
    FTL_CORE_STRING_ALWAYS_INLINE static Uint64 LoadBytesPadded(
        const char* bytes, Size count) noexcept {
        if (count >= 5) {
            Uint64 result = static_cast<Uint64>(LoadU32(bytes));
            const Uint32 tail = LoadU32(bytes + count - 4);
            const unsigned shift =
                (8u - static_cast<unsigned>(count)) * 8u;
            result |= (static_cast<Uint64>(tail) >> shift) << 32;
            return result;
        }
        if (count >= 2) {
            const unsigned shift =
                static_cast<unsigned>(count - 2) * 8u;
            return static_cast<Uint64>(
                       ftl::mem::detail::LoadU16Unaligned(bytes)) |
                   (static_cast<Uint64>(
                        ftl::mem::detail::LoadU16Unaligned(
                            bytes + count - 2)) << shift);
        }
        if (count == 1) {
            return static_cast<Uint64>(static_cast<Uint8>(bytes[0]));
        }
        return 0;
    }
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

    FTL_CORE_STRING_ALWAYS_INLINE void StoreInline(const char* text,
                                                   Size length) noexcept {
#if FTL_CORE_STRING_INLINE_WORDS
        Uint64 low = 0;
        Uint64 high = 0;
        if (length <= 8) {
            low = LoadBytesPadded(text, length);
        } else {
            low = ftl::mem::LoadU64(text);
            const unsigned remaining =
                static_cast<unsigned>(length - 8);
            const Uint64 tail =
                ftl::mem::LoadU64(text + length - 8);
            high = tail >> ((8u - remaining) * 8u);
        }
        ftl::mem::StoreU64(Storage_.Inline_, low);
        ftl::mem::StoreU64(Storage_.Inline_ + 8, high);
#else
        for (Size i = 0; i < length; ++i) {
            Storage_.Inline_[i] = text[i];
        }
        for (Size i = length; i <= kInlineCapacity; ++i) {
            Storage_.Inline_[i] = '\0';
        }
#endif
    }

    FTL_CORE_STRING_ALWAYS_INLINE bool IsHeap() const noexcept {
        return reinterpret_cast<const Uint8*>(&Storage_)[kInlineCapacity] != 0;
    }

    FTL_CORE_STRING_ALWAYS_INLINE static Size InlineSizeFromWords(
        Uint64 low, Uint64 high) noexcept {
        const Uint64 lowMask = ZeroByteMask(low);
        const Uint64 highMask = ZeroByteMask(high);
        const Uint64 marker = static_cast<Uint64>(1) << 63;
        const Size lowPos =
            static_cast<Size>(CountTrailingZeros64(lowMask | marker)) >> 3;
        const Size highPos =
            8u + (static_cast<Size>(CountTrailingZeros64(
                      highMask | marker)) >> 3);
        const Uint64 selectLow =
            0ULL - static_cast<Uint64>(lowMask != 0);
        return (lowPos & selectLow) | (highPos & ~selectLow);
    }

    FTL_CORE_STRING_ALWAYS_INLINE Size InlineSize() const noexcept {
#if FTL_CORE_STRING_INLINE_WORDS
        return InlineSizeFromWords(ftl::mem::LoadU64(Storage_.Inline_),
                                   ftl::mem::LoadU64(Storage_.Inline_ + 8));
#else
        for (Size i = 0; i <= kInlineCapacity; ++i) {
            if (Storage_.Inline_[i] == '\0') {
                return i;
            }
        }
        return kInlineCapacity;
#endif
    }

    FTL_CORE_STRING_ALWAYS_INLINE const HeapHeader* GetHeapHeader() const noexcept {
        const Uint8* raw = reinterpret_cast<const Uint8*>(Storage_.Heap_.Data) -
                           sizeof(HeapHeader);
        return reinterpret_cast<const HeapHeader*>(
            static_cast<const void*>(raw));
    }

    FTL_CORE_STRING_ALWAYS_INLINE void ResetInlineEmpty() noexcept {
        Zero16(Storage_.Inline_);
    }

    void SetHeap(char* heapData, Size length) noexcept {
        HeapFields fields{};
        fields.Data = heapData;
        fields.Size = static_cast<Uint32>(length);
        fields.Tag = kHeapTag;
        Storage_.Heap_ = fields;
    }

    FTL_CORE_STRING_NOINLINE void InitCopyFromHeap(
        const string& other) noexcept {
        const Size length = other.size();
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

    FTL_CORE_STRING_NOINLINE bool EqualsSlow(
        const string& other) const noexcept {
        const Size leftSize = size();
        if (leftSize != other.size()) {
            return false;
        }
        return leftSize == 0 ||
               ftl::mem::Equal(data(), other.data(), leftSize);
    }

    FTL_CORE_STRING_NOINLINE bool EqualsInlineBytes(
        const string& other) const noexcept {
        const char* left = Storage_.Inline_;
        const char* right = other.Storage_.Inline_;
        for (Size i = 0; i < kInlineCapacity; ++i) {
            if (left[i] != right[i]) {
                return false;
            }
            if (left[i] == '\0') {
                return true;
            }
        }
        return true;
    }

    FTL_CORE_STRING_NOINLINE bool EqualsCStringSlow(
        const char* text) const noexcept {
        const Size total = size();
        const char* ptr = data();
        for (Size i = 0; i < total; ++i) {
            const char ch = text[i];
            if (ch == '\0' || ptr[i] != ch) {
                return false;
            }
        }
        return text[total] == '\0';
    }

    // Replaces this with a copy; false leaves the destination unchanged on OOM.
    // Заменяет строку копией; false оставляет получатель неизменным при OOM.
    bool ReplaceWithCopy(const string& other) noexcept {
        if (!other.IsHeap()) {
            if (IsHeap()) {
                FreeHeapStorage(Storage_.Heap_.Data);
            }
            CopyStorage16(Storage_.Inline_, other.Storage_.Inline_);
            return true;
        }
        const Size length = other.size();
        const Size heapCapacity = other.capacity();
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

    static bool AllocHeapBlock(Size blockCapacity, char** outData) noexcept {
        if (blockCapacity == 0 ||
            blockCapacity > static_cast<Size>(kMaxHeapSize)) {
            return false;
        }
        const Size headerBytes = sizeof(HeapHeader);
        if (blockCapacity > kInvalidIndex - headerBytes - 1) {
            return false;
        }
        const Size totalBytes = headerBytes + blockCapacity + 1;
        void* raw = core_detail::AllocRaw(totalBytes, alignof(HeapHeader));
        if (raw == nullptr) {
            return false;
        }
        HeapHeader* header = static_cast<HeapHeader*>(raw);
        header->Magic = kHeapMagic;
        header->Capacity = blockCapacity;
        Uint8* bytes = static_cast<Uint8*>(raw);
        char* newData = reinterpret_cast<char*>(bytes + headerBytes);
        newData[0] = '\0';
        *outData = newData;
        return true;
    }

    FTL_CORE_STRING_ALWAYS_INLINE static void FreeHeapStorage(char* heapData) noexcept {
        if (heapData == nullptr) {
            return;
        }
        Uint8* raw = reinterpret_cast<Uint8*>(heapData) - sizeof(HeapHeader);
        core_detail::FreeRaw(static_cast<void*>(raw));
    }

    FTL_CORE_STRING_ALWAYS_INLINE void InitFromBytes(const char* text,
                                                     Size length,
                                                     bool knownNoNul) noexcept {
        if (text == nullptr) {
            ResetInlineEmpty();
            return;
        }
#if FTL_CORE_STRING_INLINE_WORDS
        if (length <= kInlineCapacity) {
            Uint64 low = 0;
            Uint64 high = 0;
            if (length <= 8) {
                low = LoadBytesPadded(text, length);
                if (!knownNoNul &&
                    (ZeroByteMask(low) & kLowByteMasks[length]) != 0) {
                    InitFromBytesSlow(text, length);
                    return;
                }
            } else {
                low = ftl::mem::LoadU64(text);
                const Uint64 tail = ftl::mem::LoadU64(text + length - 8);
                high = tail >> ((16u - static_cast<unsigned>(length)) * 8u);
                if (!knownNoNul &&
                    (ZeroByteMask(low) != 0 ||
                     (ZeroByteMask(high) &
                      kLowByteMasks[length - 8]) != 0)) {
                    InitFromBytesSlow(text, length);
                    return;
                }
            }
            ftl::mem::StoreU64(Storage_.Inline_, low);
            ftl::mem::StoreU64(Storage_.Inline_ + 8, high);
            return;
        }
#else
        if (length <= kInlineCapacity &&
            (knownNoNul || !ContainsZero(text, length))) {
            StoreInline(text, length);
            return;
        }
#endif
        InitFromBytesSlow(text, length);
    }

    FTL_CORE_STRING_NOINLINE void InitFromBytesSlow(const char* text,
                                                    Size length) noexcept {
        if (text == nullptr || length == 0) {
            ResetInlineEmpty();
            return;
        }
        if (length > static_cast<Size>(kMaxHeapSize)) {
            ResetInlineEmpty();
            return;
        }
        const Size heapCapacity = length < 16 ? static_cast<Size>(16) : length;
        char* newData = nullptr;
        if (!AllocHeapBlock(heapCapacity, &newData)) {
            ResetInlineEmpty();
            return;
        }
        ftl::mem::Copy(newData, text, length);
        newData[length] = '\0';
        SetHeap(newData, length);
    }

    Size GrowCapacity(Size required) const noexcept {
        Size newCapacity = IsHeap() ? capacity() : static_cast<Size>(16);
        if (newCapacity < 16) {
            newCapacity = 16;
        }
        const Size maxCapacity = static_cast<Size>(kMaxHeapSize);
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

    bool Reallocate(Size newCapacity) noexcept {
        char* newData = nullptr;
        if (!AllocHeapBlock(newCapacity, &newData)) {
            return false;
        }
        const Size oldSize = size();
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

    bool EnsureCapacityInternal(Size required, bool forceHeap) noexcept {
        if (IsHeap()) {
            if (capacity() >= required) {
                return true;
            }
            return Reallocate(GrowCapacity(required));
        }
        if (!forceHeap && required <= kInlineCapacity) {
            return true;
        }
        Size newCapacity = 16;
        const Size maxCapacity = static_cast<Size>(kMaxHeapSize);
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

    FTL_CORE_STRING_ALWAYS_INLINE bool AppendBytes(const char* bytes,
                                                   Size length,
                                                   bool knownNoNul) noexcept {
        if (length == 0) {
            return true;
        }
        if (bytes == nullptr) {
            return false;
        }
#if FTL_CORE_STRING_INLINE_WORDS
        if (!IsHeap()) {
            if (length <= 8) {
                const Uint64 chunk = LoadBytesPadded(bytes, length);
                if (!knownNoNul) {
                    if ((ZeroByteMask(chunk) & kLowByteMasks[length]) != 0) {
                        return AppendBytesSlow(bytes, length, knownNoNul);
                    }
                }
                const Uint64 low = ftl::mem::LoadU64(Storage_.Inline_);
                const Uint64 high =
                    ftl::mem::LoadU64(Storage_.Inline_ + 8);
                const Size oldSize = InlineSizeFromWords(low, high);
                if (oldSize <= kInlineCapacity - length) {
                    const Size maskIndex = oldSize & 7u;
                    const Uint64 keepMask = kLowByteMasks[maskIndex];
                    const unsigned shift =
                        static_cast<unsigned>(maskIndex) * 8u;
                    const unsigned inverseShift = (64u - shift) & 63u;
                    const Uint64 lowerMask =
                        0ULL - static_cast<Uint64>(oldSize < 8);
                    const Uint64 carryMask =
                        0ULL - static_cast<Uint64>(oldSize != 0);
                    const Uint64 lowerLow =
                        (low & keepMask) | (chunk << shift);
                    const Uint64 lowerHigh =
                        ((chunk >> inverseShift) & carryMask);
                    const Uint64 upperHigh =
                        (high & keepMask) | (chunk << shift);
                    const Uint64 newLow =
                        (lowerLow & lowerMask) | (low & ~lowerMask);
                    const Uint64 newHigh =
                        (lowerHigh & lowerMask) | (upperHigh & ~lowerMask);
                    ftl::mem::StoreU64(Storage_.Inline_, newLow);
                    ftl::mem::StoreU64(Storage_.Inline_ + 8, newHigh);
                    return true;
                }
            } else if (length <= kInlineCapacity) {
                const Uint64 chunkLow = ftl::mem::LoadU64(bytes);
                const Uint64 tail =
                    ftl::mem::LoadU64(bytes + length - 8u);
                const unsigned tailShift =
                    (16u - static_cast<unsigned>(length)) * 8u;
                const Uint64 chunkHigh = tail >> tailShift;
                if (!knownNoNul) {
                    if (ZeroByteMask(chunkLow) != 0 ||
                        (ZeroByteMask(chunkHigh) &
                         kLowByteMasks[length - 8u]) != 0) {
                        return AppendBytesSlow(bytes, length, knownNoNul);
                    }
                }
                const Uint64 low = ftl::mem::LoadU64(Storage_.Inline_);
                const Uint64 high =
                    ftl::mem::LoadU64(Storage_.Inline_ + 8);
                const Size oldSize = InlineSizeFromWords(low, high);
                if (oldSize <= kInlineCapacity - length) {
                    const unsigned shift =
                        static_cast<unsigned>(oldSize) * 8u;
                    const Uint64 carryLow =
                        oldSize == 0 ? 0ULL : (chunkLow >> (64u - shift));
                    const Uint64 newLow =
                        (low & kLowByteMasks[oldSize & 7u]) |
                        (chunkLow << shift);
                    const Uint64 newHigh = carryLow | (chunkHigh << shift);
                    ftl::mem::StoreU64(Storage_.Inline_, newLow);
                    ftl::mem::StoreU64(Storage_.Inline_ + 8, newHigh);
                    return true;
                }
            }
        }
#endif
        return AppendBytesSlow(bytes, length, knownNoNul);
    }

    FTL_CORE_STRING_NOINLINE bool AppendBytesSlow(const char* bytes,
                                                  Size length,
                                                  bool knownNoNul) noexcept {
        const bool wasHeap = IsHeap();
        const Size oldSize = wasHeap
                                 ? static_cast<Size>(Storage_.Heap_.Size)
                                 : InlineSize();
        if (length > static_cast<Size>(kMaxHeapSize) - oldSize) {
            return false;
        }
        const Size required = oldSize + length;
        bool hasNul = false;
        if (!wasHeap && required <= kInlineCapacity) {
            hasNul = knownNoNul ? false : ContainsZero(bytes, length);
        }
        const char* current =
            wasHeap ? Storage_.Heap_.Data : Storage_.Inline_;
        bool aliased = false;
        Size sourceOffset = 0;
        const UintPtr beginAddress = reinterpret_cast<UintPtr>(current);
        const UintPtr sourceAddress = reinterpret_cast<UintPtr>(bytes);
        const Size span = oldSize + 1;
        if (sourceAddress >= beginAddress) {
            const Size offset =
                static_cast<Size>(sourceAddress - beginAddress);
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
            Storage_.Heap_.Size = static_cast<Uint32>(required);
            Storage_.Heap_.Data[required] = '\0';
        } else {
            if (required > kInlineCapacity) {
                return false;
            }
            ftl::mem::Move(Storage_.Inline_ + oldSize, source, length);
            Storage_.Inline_[required] = '\0';
            const Size tailCount = static_cast<Size>(16) - required - 1;
            if (tailCount != 0) {
                ftl::mem::Zero(Storage_.Inline_ + required + 1, tailCount);
            }
        }
        return true;
    }

    FTL_CORE_STRING_ALWAYS_INLINE void Release() noexcept {
        if (IsHeap()) {
            FreeHeapStorage(Storage_.Heap_.Data);
        }
    }

    Storage Storage_;
};

inline string operator+(const string& lhs, const string& rhs) noexcept {
    string result(lhs);
    (void)result.append(rhs);
    return result;
}

inline string operator+(const string& lhs, const char* rhs) noexcept {
    string result(lhs);
    (void)result.append(rhs);
    return result;
}

inline string operator+(const char* lhs, const string& rhs) noexcept {
    string result(lhs);
    (void)result.append(rhs);
    return result;
}

inline bool operator==(const string& lhs, const string& rhs) noexcept {
    return lhs.Equals(rhs);
}

inline bool operator!=(const string& lhs, const string& rhs) noexcept {
    return !lhs.Equals(rhs);
}

inline bool operator==(const string& lhs, const char* rhs) noexcept {
    return lhs.EqualsCString(rhs);
}

inline bool operator==(const char* lhs, const string& rhs) noexcept {
    return rhs.EqualsCString(lhs);
}

inline bool operator!=(const string& lhs, const char* rhs) noexcept {
    return !lhs.EqualsCString(rhs);
}

inline bool operator!=(const char* lhs, const string& rhs) noexcept {
    return !rhs.EqualsCString(lhs);
}

inline bool operator<(const string& lhs, const string& rhs) noexcept {
    return lhs.Compare(rhs) < 0;
}

static_assert(sizeof(string) == 16, "ftl::string must be exactly 16 bytes");
static_assert(alignof(string) <= 16, "ftl::string alignment must be <= 16");

} // namespace ftl

#undef FTL_CORE_STRING_NOINLINE
#undef FTL_CORE_STRING_ALWAYS_INLINE
#undef FTL_CORE_STRING_INLINE_WORDS
