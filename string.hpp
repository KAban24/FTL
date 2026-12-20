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
        ResetInlineEmpty();
        if (text != nullptr) {
            (void)Assign(text, ftl::cstr::Len(text));
        }
    }

    String(const char* text, usize length) noexcept {
        ResetInlineEmpty();
        if (text != nullptr) {
            (void)Assign(text, length);
        }
    }

    String(const String& other) noexcept {
        ResetInlineEmpty();
        (void)ReplaceWithCopy(other);
    }

    String(String&& other) noexcept {
        if (other.IsHeap()) {
            Storage_.Heap_ = other.Storage_.Heap_;
        } else {
            ftl::mem::Copy(Storage_.Inline_, other.Storage_.Inline_, 16);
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
            ftl::mem::Copy(Storage_.Inline_, other.Storage_.Inline_, 16);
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

    usize size() const noexcept {
        if (IsHeap()) {
            return static_cast<usize>(Storage_.Heap_.Size);
        }
        return InlineSize();
    }

    usize length() const noexcept { return size(); }

    usize capacity() const noexcept {
        if (!IsHeap()) {
            return kInlineCapacity;
        }
        return GetHeapHeader()->Capacity;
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

    bool push_back(char value) noexcept { return AppendBytes(&value, 1); }

    bool append(const char* text) noexcept {
        if (text == nullptr) {
            return false;
        }
        return AppendBytes(text, ftl::cstr::Len(text));
    }

    bool append(const char* text, usize length) noexcept {
        return AppendBytes(text, length);
    }

    bool append(const String& other) noexcept {
        return AppendBytes(other.data(), other.size());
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

    bool Equals(const String& other) const noexcept {
        return Compare(other) == 0;
    }

    bool EqualsCString(const char* text) const noexcept {
        if (text == nullptr) {
            return false;
        }
        const usize total = size();
        if (ftl::cstr::Len(text) != total) {
            return false;
        }
        return total == 0 || ftl::mem::Compare(data(), text, total) == 0;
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

    String substr(usize position, usize count = kInvalidIndex) const noexcept {
        const usize total = size();
        if (position > total) {
            return String();
        }
        const usize remaining = total - position;
        const usize actual = count < remaining ? count : remaining;
        if (actual == 0) {
            return String();
        }
        return String(data() + position, actual);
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

    bool IsHeap() const noexcept {
        return reinterpret_cast<const unsigned char*>(&Storage_)[kInlineCapacity] != 0;
    }

    usize InlineSize() const noexcept {
        const char* bytes = Storage_.Inline_;
        usize count = 0;
        while (count < kInlineCapacity && bytes[count] != '\0') {
            ++count;
        }
        return count;
    }

    const HeapHeader* GetHeapHeader() const noexcept {
        const u8* raw = reinterpret_cast<const u8*>(Storage_.Heap_.Data) -
                        sizeof(HeapHeader);
        return reinterpret_cast<const HeapHeader*>(raw);
    }

    void ResetInlineEmpty() noexcept {
        ftl::mem::Zero(Storage_.Inline_, 16);
    }

    void SetHeap(char* heapData, usize length) noexcept {
        HeapFields fields{};
        fields.Data = heapData;
        fields.Size = static_cast<u32>(length);
        fields.Tag = kHeapTag;
        Storage_.Heap_ = fields;
    }

    // Replaces this with a copy; false leaves the destination unchanged on OOM.
    // Заменяет строку копией; false оставляет получатель неизменным при OOM.
    bool ReplaceWithCopy(const String& other) noexcept {
        if (!other.IsHeap()) {
            if (IsHeap()) {
                FreeHeapStorage(Storage_.Heap_.Data);
            }
            ftl::mem::Copy(Storage_.Inline_, other.Storage_.Inline_, 16);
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

    bool Assign(const char* text, usize length) noexcept {
        if (length == 0 || text == nullptr) {
            ResetInlineEmpty();
            return true;
        }
        if (length > static_cast<usize>(kMaxHeapSize)) {
            ReportOverflow(FTL_CONTRACT_FILE, FTL_CONTRACT_LINE,
                           FTL_CONTRACT_COLUMN,
                           "String size overflow.",
                           "Переполнение размера String.");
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
        const usize heapCapacity = length < 16 ? 16 : length;
        char* newData = nullptr;
        if (!AllocHeapBlock(heapCapacity, &newData)) {
            return false;
        }
        ftl::mem::Copy(newData, text, length);
        newData[length] = '\0';
        SetHeap(newData, length);
        return true;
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

    bool AppendBytes(const char* bytes, usize length) noexcept {
        if (length == 0) {
            return true;
        }
        if (bytes == nullptr) {
            return false;
        }
        const usize oldSize = size();
        if (length > static_cast<usize>(kMaxHeapSize) - oldSize) {
            ReportOverflow(FTL_CONTRACT_FILE, FTL_CONTRACT_LINE,
                           FTL_CONTRACT_COLUMN,
                           "String append size overflow.",
                           "Переполнение размера при append у String.");
            return false;
        }
        const bool hasNul = ftl::mem::FindByte(bytes, 0, length) != nullptr;
        const char* current = c_str();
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
        const usize required = oldSize + length;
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
