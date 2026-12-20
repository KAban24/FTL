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

    string() noexcept { ResetInlineEmpty(); }

    string(const char* text) noexcept {
        ResetInlineEmpty();
        if (text != nullptr) {
            (void)Assign(text, ftl::cstr::Len(text));
        }
    }

    string(const char* text, Size length) noexcept {
        ResetInlineEmpty();
        if (text != nullptr) {
            (void)Assign(text, length);
        }
    }

    string(const string& other) noexcept {
        ResetInlineEmpty();
        (void)ReplaceWithCopy(other);
    }

    string(string&& other) noexcept {
        if (other.IsHeap()) {
            Storage_.Heap_ = other.Storage_.Heap_;
        } else {
            ftl::mem::Copy(Storage_.Inline_, other.Storage_.Inline_, 16);
        }
        other.ResetInlineEmpty();
    }

    ~string() noexcept { Release(); }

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
            ftl::mem::Copy(Storage_.Inline_, other.Storage_.Inline_, 16);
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

    Size size() const noexcept {
        if (IsHeap()) {
            return static_cast<Size>(Storage_.Heap_.Size);
        }
        return InlineSize();
    }

    Size length() const noexcept { return size(); }

    Size capacity() const noexcept {
        if (IsHeap()) {
            return GetHeapHeader()->Capacity;
        }
        return kInlineCapacity;
    }

    bool empty() const noexcept { return size() == 0; }

    const char* c_str() const noexcept {
        return IsHeap() ? Storage_.Heap_.Data : Storage_.Inline_;
    }

    const char* data() const noexcept { return c_str(); }

    char* data() noexcept {
        return IsHeap() ? Storage_.Heap_.Data : Storage_.Inline_;
    }

    void clear() noexcept {
        if (IsHeap()) {
            Storage_.Heap_.Size = 0;
            Storage_.Heap_.Data[0] = '\0';
        } else {
            ftl::mem::Zero(Storage_.Inline_, 16);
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

    bool push_back(char value) noexcept { return AppendBytes(&value, 1); }

    bool append(const char* text) noexcept {
        if (text == nullptr) {
            return false;
        }
        return AppendBytes(text, ftl::cstr::Len(text));
    }

    bool append(const char* text, Size length) noexcept {
        return AppendBytes(text, length);
    }

    bool append(const string& other) noexcept {
        return AppendBytes(other.data(), other.size());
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

    bool Equals(const string& other) const noexcept {
        return Compare(other) == 0;
    }

    bool EqualsCString(const char* text) const noexcept {
        if (text == nullptr) {
            return false;
        }
        const Size total = size();
        if (ftl::cstr::Len(text) != total) {
            return false;
        }
        return total == 0 || ftl::mem::Compare(data(), text, total) == 0;
    }

    Size find(char value, Size start = 0) const noexcept {
        const Size total = size();
        if (start > total) {
            return kInvalidIndex;
        }
        const char* bytes = data();
        for (Size i = start; i < total; ++i) {
            if (bytes[i] == value) {
                return i;
            }
        }
        return kInvalidIndex;
    }

    Size find(const char* needle, Size start = 0) const noexcept {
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
        const Size lastStart = total - needleLength;
        for (Size i = start; i <= lastStart; ++i) {
            if (ftl::mem::Compare(bytes + i, needle, needleLength) == 0) {
                return i;
            }
        }
        return kInvalidIndex;
    }

    Size find(const string& needle, Size start = 0) const noexcept {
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
        const char* target = needle.data();
        const Size lastStart = total - needleLength;
        for (Size i = start; i <= lastStart; ++i) {
            if (ftl::mem::Compare(bytes + i, target, needleLength) == 0) {
                return i;
            }
        }
        return kInvalidIndex;
    }

    string substr(Size position, Size count = kInvalidIndex) const noexcept {
        const Size total = size();
        if (position > total) {
            return string();
        }
        const Size remaining = total - position;
        const Size actual = count < remaining ? count : remaining;
        if (actual == 0) {
            return string();
        }
        return string(data() + position, actual);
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
    static constexpr Uint64 kHeapMagic = 0x5346545354524E47ULL;

    bool IsHeap() const noexcept {
        return reinterpret_cast<const Uint8*>(&Storage_)[kInlineCapacity] != 0;
    }

    Size InlineSize() const noexcept {
        const char* bytes = Storage_.Inline_;
        Size count = 0;
        while (count < kInlineCapacity && bytes[count] != '\0') {
            ++count;
        }
        return count;
    }

    const HeapHeader* GetHeapHeader() const noexcept {
        const Uint8* raw = reinterpret_cast<const Uint8*>(Storage_.Heap_.Data) -
                           sizeof(HeapHeader);
        return reinterpret_cast<const HeapHeader*>(
            static_cast<const void*>(raw));
    }

    void ResetInlineEmpty() noexcept {
        ftl::mem::Zero(Storage_.Inline_, 16);
    }

    void SetHeap(char* heapData, Size length) noexcept {
        HeapFields fields{};
        fields.Data = heapData;
        fields.Size = static_cast<Uint32>(length);
        fields.Tag = kHeapTag;
        Storage_.Heap_ = fields;
    }

    // Replaces this with a copy; false leaves the destination unchanged on OOM.
    // Заменяет строку копией; false оставляет получатель неизменным при OOM.
    bool ReplaceWithCopy(const string& other) noexcept {
        if (!other.IsHeap()) {
            if (IsHeap()) {
                FreeHeapStorage(Storage_.Heap_.Data);
            }
            ftl::mem::Copy(Storage_.Inline_, other.Storage_.Inline_, 16);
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

    static void FreeHeapStorage(char* heapData) noexcept {
        if (heapData == nullptr) {
            return;
        }
        Uint8* raw = reinterpret_cast<Uint8*>(heapData) - sizeof(HeapHeader);
        core_detail::FreeRaw(static_cast<void*>(raw));
    }

    bool Assign(const char* text, Size length) noexcept {
        if (length == 0 || text == nullptr) {
            ResetInlineEmpty();
            return true;
        }
        if (length > static_cast<Size>(kMaxHeapSize)) {
            return false;
        }
        const bool hasNul = ftl::mem::FindByte(text, 0, length) != nullptr;
        if (!hasNul && length <= kInlineCapacity) {
            ResetInlineEmpty();
            ftl::mem::Copy(Storage_.Inline_, text, length);
            Storage_.Inline_[length] = '\0';
            Storage_.Inline_[kInlineCapacity] = '\0';
            return true;
        }
        const Size heapCapacity = length < 16 ? static_cast<Size>(16) : length;
        char* newData = nullptr;
        if (!AllocHeapBlock(heapCapacity, &newData)) {
            return false;
        }
        ftl::mem::Copy(newData, text, length);
        newData[length] = '\0';
        SetHeap(newData, length);
        return true;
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

    bool AppendBytes(const char* bytes, Size length) noexcept {
        if (length == 0) {
            return true;
        }
        if (bytes == nullptr) {
            return false;
        }
        const Size oldSize = size();
        if (length > static_cast<Size>(kMaxHeapSize) - oldSize) {
            return false;
        }
        const bool hasNul = ftl::mem::FindByte(bytes, 0, length) != nullptr;
        const char* current = c_str();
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
        const Size required = oldSize + length;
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
        }
        return true;
    }

    void Release() noexcept {
        if (IsHeap()) {
            FreeHeapStorage(Storage_.Heap_.Data);
        }
        ResetInlineEmpty();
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
