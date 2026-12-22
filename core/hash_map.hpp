#pragma once

// Release core open-addressing hash map with core hashing.
// Базовый хеш-массив с открытой адресацией и собственным хешированием.

#include "../types.hpp"
#include "../traits.hpp"
#include "../utility.hpp"
#include "../placement.hpp"
#include "container_detail.hpp"
#include "string.hpp"

namespace ftl {

namespace hash_detail {

inline constexpr Uint64 kFnvOffset =
    static_cast<Uint64>(14695981039346656037ULL);
inline constexpr Uint64 kFnvPrime = static_cast<Uint64>(1099511628211ULL);
inline constexpr Uint64 kGolden = static_cast<Uint64>(0x9E3779B97F4A7C15ULL);

inline Uint64 HashBytes64(const void* data, Size size) noexcept {
    const Uint8* bytes = static_cast<const Uint8*>(data);
    Uint64 result = kFnvOffset ^ (static_cast<Uint64>(size) * kGolden);
    Size i = 0;
    while (i + 8u <= size) {
        result ^= ftl::mem::LoadU64(bytes + i);
        result *= kFnvPrime;
        result ^= result >> 32u;
        i += 8u;
    }
    if (i < size) {
        Uint64 tail = 0;
        unsigned shift = 0;
        while (i < size) {
            tail |= static_cast<Uint64>(bytes[i]) << shift;
            shift += 8u;
            ++i;
        }
        result ^= tail;
        result *= kFnvPrime;
    }
    result ^= result >> 33u;
    result *= static_cast<Uint64>(0xff51afd7ed558ccdULL);
    result ^= result >> 33u;
    return result;
}

inline Size MixHash64(Uint64 value) noexcept {
    value ^= value >> 33;
    value *= static_cast<Uint64>(0xff51afd7ed558ccdULL);
    value ^= value >> 33;
    return static_cast<Size>(value);
}

inline Uint64 HashStringBytes(const Uint8* bytes, Size total) noexcept {
    Uint32 result = 2166136261u;
    if (total == 4) {
        result = (result ^ static_cast<Uint32>(bytes[0])) * 16777619u;
        result = (result ^ static_cast<Uint32>(bytes[1])) * 16777619u;
        result = (result ^ static_cast<Uint32>(bytes[2])) * 16777619u;
        result = (result ^ static_cast<Uint32>(bytes[3])) * 16777619u;
        result ^= result >> 16u;
        result *= 0x85ebca6bu;
        result ^= result >> 13u;
        return static_cast<Uint64>(result);
    }
    if (total == 3) {
        result = (result ^ static_cast<Uint32>(bytes[0])) * 16777619u;
        result = (result ^ static_cast<Uint32>(bytes[1])) * 16777619u;
        result = (result ^ static_cast<Uint32>(bytes[2])) * 16777619u;
        result ^= result >> 16u;
        result *= 0x85ebca6bu;
        result ^= result >> 13u;
        return static_cast<Uint64>(result);
    }
    if (total == 2) {
        result = (result ^ static_cast<Uint32>(bytes[0])) * 16777619u;
        result = (result ^ static_cast<Uint32>(bytes[1])) * 16777619u;
        result ^= result >> 16u;
        result *= 0x85ebca6bu;
        result ^= result >> 13u;
        return static_cast<Uint64>(result);
    }
    if (total == 1) {
        result = (result ^ static_cast<Uint32>(bytes[0])) * 16777619u;
        result ^= result >> 16u;
        result *= 0x85ebca6bu;
        result ^= result >> 13u;
        return static_cast<Uint64>(result);
    }
    Uint64 hash = kFnvOffset ^
                  (static_cast<Uint64>(total) * kGolden);
    Size index = 0u;
    while (index + 8u <= total) {
        hash ^= ftl::mem::LoadU64(bytes + index);
        hash *= 0x9E3779B97F4A7C15ULL;
        hash ^= hash >> 32u;
        index += 8u;
    }
    if (index < total) {
        Uint64 tail = 0u;
        unsigned shift = 0u;
        while (index < total) {
            tail |= static_cast<Uint64>(bytes[index]) << shift;
            shift += 8u;
            ++index;
        }
        hash ^= tail;
        hash *= 0x9E3779B97F4A7C15ULL;
        hash ^= hash >> 32u;
    }
    hash ^= hash >> 33u;
    hash *= 0xff51afd7ed558ccdULL;
    hash ^= hash >> 33u;
    return hash;
}

} // namespace hash_detail

// Customize hashing by specializing ftl::hash<T>.
// Настрой хеширование через специализацию ftl::hash<T>.
template <typename T, typename Enable = void>
struct hash {
    Size operator()(const T& value) const noexcept {
        static_assert(ftl::IsTriviallyCopyableV<T>,
                      "Provide an ftl::hash<T> specialization for this key type");
        return static_cast<Size>(
            hash_detail::HashBytes64(static_cast<const void*>(&value),
                                     sizeof(T)));
    }
};

template <typename T>
struct hash<T, typename ftl::EnableIf<ftl::IsIntegralV<T> ||
                                      ftl::IsEnumV<T>>::type> {
    Size operator()(const T& value) const noexcept {
        Uint64 raw = 0;
        if constexpr (ftl::IsEnumV<T>) {
            raw = static_cast<Uint64>(
                static_cast<typename ftl::UnderlyingType<T>::Type>(value));
        } else {
            raw = static_cast<Uint64>(value);
        }
        return hash_detail::MixHash64(raw);
    }
};

template <typename T>
struct hash<T, typename ftl::EnableIf<ftl::IsPointerV<T>>::type> {
    Size operator()(const T& value) const noexcept {
        const UintPtr address = reinterpret_cast<UintPtr>(value);
        return hash_detail::MixHash64(static_cast<Uint64>(address));
    }
};

template <>
struct hash<string> {
    Size operator()(const string& value) const noexcept {
        const Uint8* bytes =
            reinterpret_cast<const Uint8*>(value.data());
        return static_cast<Size>(
            hash_detail::HashStringBytes(bytes, value.size()));
    }
};

namespace map_detail {

template <typename T, typename = void>
struct HasValidatedCopyState : ftl::FalseType {};

template <typename T>
struct HasValidatedCopyState<T, ftl::VoidT<
    decltype(static_cast<bool>(ftl::DeclVal<const T&>().Validate())),
    decltype(ftl::DeclVal<const T&>().size())>> : ftl::TrueType {};

template <typename T>
inline constexpr bool CopyStateCheckableV =
    ftl::IsSameV<T, string> || HasValidatedCopyState<T>::value;

// Detects silent copy failure, for example string OOM yielding an empty value.
// Обнаруживает тихий сбой копирования, например OOM строки с пустым результатом.
template <typename T>
inline bool CopyStateOk(const T& source, const T& copy) noexcept {
    if constexpr (ftl::IsSameV<T, string>) {
        return copy.size() == source.size() &&
               copy.capacity() == source.capacity();
    } else if constexpr (HasValidatedCopyState<T>::value) {
        return copy.Validate() && copy.size() == source.size();
    } else {
        (void)source;
        (void)copy;
        return true;
    }
}

template <typename T, typename Arg>
inline T ConvertEntryArg(Arg&& value) noexcept {
    if constexpr (ftl::IsArithmeticV<T> || ftl::IsEnumV<T>) {
        return static_cast<T>(value);
    } else {
        return ftl::Forward<Arg>(value);
    }
}

// Local staged copy/move used before a possible rehash invalidates aliases.
// Локальная копия/перемещение до возможного rehash, пока алиасы валидны.
template <typename T>
class AliasedStage {
public:
    AliasedStage() noexcept : engaged_(false) {}
    ~AliasedStage() noexcept { Reset(); }
    AliasedStage(const AliasedStage&) = delete;
    AliasedStage& operator=(const AliasedStage&) = delete;

    template <typename Arg>
    bool Build(Arg&& argument) noexcept {
        T* object = ::new (ftl::Place, static_cast<void*>(storage_))
            T(ConvertEntryArg<T>(ftl::Forward<Arg>(argument)));
        engaged_ = true;
        if constexpr (ftl::IsLValueReference<Arg&&>::value &&
                      CopyStateCheckableV<T> &&
                      ftl::IsSameV<
                          typename ftl::RemoveConst<
                              typename ftl::RemoveReference<Arg>::Type>::Type,
                          T>) {
            if (!CopyStateOk(static_cast<const T&>(argument), *object)) {
                Reset();
                return false;
            }
        }
        return true;
    }

    T&& MoveOut() noexcept { return ftl::Move(*Get()); }

private:
    T* Get() noexcept {
        return ftl::Launder(reinterpret_cast<T*>(storage_));
    }

    void Reset() noexcept {
        if (engaged_) {
            Get()->~T();
            engaged_ = false;
        }
    }

    alignas(T) unsigned char storage_[sizeof(T)];
    bool engaged_;
};

} // namespace map_detail

template <typename K, typename V>
class hashMap {
public:
    static_assert(!ftl::IsReference<K>::value && !ftl::IsVoid<K>::value &&
                      !ftl::IsReference<V>::value && !ftl::IsVoid<V>::value,
                  "hashMap key/value types must be object types");

    // Iteration exposes entry.key, entry.value and cached entry.hash.
    // При обходе доступны entry.key, entry.value и кешированный entry.hash.
    struct Entry {
        K key;
        V value;
        Size hash;
    };

    using KeyType = K;
    using ValueType = V;
    using EntryType = Entry;
    using SizeType = Size;

    template <bool IsConst>
    class BasicIterator {
    public:
        using MapPtr =
            typename ftl::Conditional<IsConst, const hashMap*, hashMap*>::Type;
        using EntryRef =
            typename ftl::Conditional<IsConst, const Entry&, Entry&>::Type;
        using EntryPtr =
            typename ftl::Conditional<IsConst, const Entry*, Entry*>::Type;

        BasicIterator() noexcept : map_(nullptr), index_(0) {}
        BasicIterator(MapPtr map, Size index) noexcept
            : map_(map), index_(index) {}

        EntryRef operator*() const noexcept { return map_->entries_[index_]; }
        EntryPtr operator->() const noexcept {
            return &map_->entries_[index_];
        }

        BasicIterator& operator++() noexcept {
            ++index_;
            Advance();
            return *this;
        }

        bool operator==(const BasicIterator& other) const noexcept {
            return map_ == other.map_ && index_ == other.index_;
        }

        bool operator!=(const BasicIterator& other) const noexcept {
            return !(*this == other);
        }

    private:
        void Advance() noexcept {
            if (map_ == nullptr || index_ >= map_->capacity_) {
                return;
            }
            const Size words = StateWordCount(map_->capacity_);
            Size wordIndex = index_ >> 6;
            const unsigned startBit = static_cast<unsigned>(index_ & 63u);
            Uint64 bits = map_->states_[wordIndex] & (~0ULL << startBit);
            for (;;) {
                if (bits != 0) {
                    const Size found =
                        (wordIndex << 6) + TrailingZeroBit(bits);
                    index_ = found < map_->capacity_ ? found : map_->capacity_;
                    return;
                }
                ++wordIndex;
                if (wordIndex >= words) {
                    index_ = map_->capacity_;
                    return;
                }
                bits = map_->states_[wordIndex];
            }
        }

        MapPtr map_;
        Size index_;
    };

    using Iterator = BasicIterator<false>;
    using ConstIterator = BasicIterator<true>;

    hashMap() noexcept = default;

    hashMap(const hashMap& other) noexcept {
        other.DebugTouch("copy");
        (void)CopyFrom(other);
    }

    hashMap(hashMap&& other) noexcept
        : entries_(other.entries_),
          states_(other.states_),
          capacity_(other.capacity_),
          size_(other.size_) {
        other.entries_ = nullptr;
        other.states_ = nullptr;
        other.capacity_ = 0;
        other.size_ = 0;
        FTL_CORE_DEBUG_TAKE(other);
    }

    ~hashMap() noexcept {
        DebugTouch("destroy");
        Release();
    }

    hashMap& operator=(const hashMap& other) noexcept {
        DebugTouch("copy assign");
        if (this == &other) {
            return *this;
        }
        other.DebugTouch("copy assign");
        hashMap copy;
        if (!copy.CopyFrom(other)) {
            return *this;
        }
        swap(copy);
        FTL_CORE_DEBUG_TAKE(copy);
        FTL_CORE_DEBUG_CLAIM();
        return *this;
    }

    hashMap& operator=(hashMap&& other) noexcept {
        DebugTouch("move assign");
        if (this == &other) {
            return *this;
        }
        Release();
        entries_ = other.entries_;
        states_ = other.states_;
        capacity_ = other.capacity_;
        size_ = other.size_;
        other.entries_ = nullptr;
        other.states_ = nullptr;
        other.capacity_ = 0;
        other.size_ = 0;
        FTL_CORE_DEBUG_TAKE(other);
        FTL_CORE_DEBUG_CLAIM();
        return *this;
    }

#ifndef NDEBUG
    void DebugDetachOwner() noexcept { FTL_CORE_DEBUG_FORGET(); }
#endif

    Size size() const noexcept { DebugTouch("size"); return size_; }
    Size capacity() const noexcept { DebugTouch("capacity"); return capacity_; }
    bool empty() const noexcept { DebugTouch("empty"); return size_ == 0; }

    bool insert(const K& key, const V& value) noexcept {
        DebugTouch("insert");
        const Size keyHash = hash<K>{}(key);
        if (capacity_ != 0) {
            const Size mask = capacity_ - 1;
            const Size limit = LoadLimit(capacity_);
            Size slot = SlotForHash(keyHash, mask);
            for (;;) {
                if (!IsOccupiedAt(slot)) {
                    if (size_ + 1 <= limit &&
                        !AddressInEntries(static_cast<const void*>(&key)) &&
                        !AddressInEntries(static_cast<const void*>(&value))) {
                        Entry* entry = ::new (
                            ftl::Place,
                            static_cast<void*>(entries_ + slot))
                            Entry{key, value, keyHash};
                        const bool keyOk =
                            map_detail::CopyStateOk(key, entry->key);
                        const bool valueOk =
                            map_detail::CopyStateOk(value, entry->value);
                        if (!keyOk || !valueOk) {
                            entry->~Entry();
                            return false;
                        }
                        BitSet(states_, slot);
                        ++size_;
                        return true;
                    }
                    break;
                }
                if (entries_[slot].hash == keyHash &&
                    entries_[slot].key == key) {
                    if (AddressInEntries(static_cast<const void*>(&value)) ||
                        map_detail::CopyStateCheckableV<V>) {
                        map_detail::AliasedStage<V> safeValue;
                        if (!safeValue.Build(value)) {
                            return false;
                        }
                        entries_[slot].value = safeValue.MoveOut();
                    } else {
                        entries_[slot].value = value;
                    }
                    return true;
                }
                slot = (slot + 1) & mask;
            }
        }
        // Reaching here means either the table is empty or the probe loop
        // stopped at an empty slot, so the key is guaranteed not present.
        if (AddressInEntries(static_cast<const void*>(&key)) ||
            AddressInEntries(static_cast<const void*>(&value))) {
            InsertPreparation preparation;
            if (!PrepareInsertTables(preparation)) {
                return false;
            }
            map_detail::AliasedStage<K> safeKey;
            map_detail::AliasedStage<V> safeValue;
            if (!safeKey.Build(key) || !safeValue.Build(value)) {
                DiscardInsertTables(preparation);
                return false;
            }
            CommitInsertTables(preparation);
            return InsertNewSlot(safeKey.MoveOut(), safeValue.MoveOut(),
                                 keyHash) != kInvalidIndex;
        }
        return InsertNewSlot(key, value, keyHash) != kInvalidIndex;
    }

    template <typename KArg, typename VArg,
              typename ftl::EnableIf<
                  !(ftl::IsLValueReference<KArg&&>::value &&
                    ftl::IsLValueReference<VArg&&>::value) &&
                  ftl::IsConstructible<K, KArg&&>::value &&
                  ftl::IsConstructible<V, VArg&&>::value, int>::type = 0>
    bool insert(KArg&& key, VArg&& value) noexcept {
        DebugTouch("insert");
        const Size keyHash = hash<K>{}(key);
        if (capacity_ != 0) {
            const ProbeResult probe = FindSlotOrHole(key, keyHash);
            if (probe.found) {
                if constexpr (ftl::IsLValueReference<VArg&&>::value) {
                    if (AddressInEntries(static_cast<const void*>(&value)) ||
                        map_detail::CopyStateCheckableV<V>) {
                        map_detail::AliasedStage<V> safeValue;
                        if (!safeValue.Build(value)) {
                            return false;
                        }
                        entries_[probe.slot].value = safeValue.MoveOut();
                        return true;
                    }
                }
                entries_[probe.slot].value =
                    map_detail::ConvertEntryArg<V>(
                        ftl::Forward<VArg>(value));
                return true;
            }
            if (size_ + 1 <= LoadLimit(capacity_) &&
                !AddressInEntries(static_cast<const void*>(&key)) &&
                !AddressInEntries(static_cast<const void*>(&value))) {
                Entry* entry = ::new (
                    ftl::Place, static_cast<void*>(entries_ + probe.slot))
                    Entry{map_detail::ConvertEntryArg<K>(
                              ftl::Forward<KArg>(key)),
                          map_detail::ConvertEntryArg<V>(
                              ftl::Forward<VArg>(value)),
                          keyHash};
                bool keyOk = true;
                if constexpr (ftl::IsLValueReference<KArg&&>::value) {
                    keyOk = map_detail::CopyStateOk(
                        static_cast<const K&>(key), entry->key);
                }
                bool valueOk = true;
                if constexpr (ftl::IsLValueReference<VArg&&>::value) {
                    valueOk = map_detail::CopyStateOk(
                        static_cast<const V&>(value), entry->value);
                }
                if (!keyOk || !valueOk) {
                    entry->~Entry();
                    return false;
                }
                BitSet(states_, probe.slot);
                ++size_;
                return true;
            }
        }
        if (AddressInEntries(static_cast<const void*>(&key)) ||
            AddressInEntries(static_cast<const void*>(&value))) {
            InsertPreparation preparation;
            if (!PrepareInsertTables(preparation)) {
                return false;
            }
            map_detail::AliasedStage<K> safeKey;
            map_detail::AliasedStage<V> safeValue;
            constexpr bool kKeyLvalue =
                ftl::IsLValueReference<KArg&&>::value;
            constexpr bool kValueLvalue =
                ftl::IsLValueReference<VArg&&>::value;
            bool staged = true;
            if constexpr (kKeyLvalue) {
                staged = safeKey.Build(key);
            }
            if constexpr (kValueLvalue) {
                if (staged) {
                    staged = safeValue.Build(value);
                }
            }
            if (!staged) {
                DiscardInsertTables(preparation);
                return false;
            }
            if constexpr (!kKeyLvalue) {
                if (!safeKey.Build(ftl::Forward<KArg>(key))) {
                    DiscardInsertTables(preparation);
                    return false;
                }
            }
            if constexpr (!kValueLvalue) {
                if (!safeValue.Build(ftl::Forward<VArg>(value))) {
                    DiscardInsertTables(preparation);
                    return false;
                }
            }
            CommitInsertTables(preparation);
            return InsertNewSlot(safeKey.MoveOut(), safeValue.MoveOut(),
                                 keyHash) != kInvalidIndex;
        }
        return InsertNewSlot(ftl::Forward<KArg>(key),
                             ftl::Forward<VArg>(value),
                             keyHash) != kInvalidIndex;
    }

    bool try_insert(const K& key, const V& value) noexcept {
        DebugTouch("try_insert");
        const Size keyHash = hash<K>{}(key);
        if (FindIndex(key, keyHash) != kInvalidIndex) {
            return false;
        }
        if (AddressInEntries(static_cast<const void*>(&key)) ||
            AddressInEntries(static_cast<const void*>(&value))) {
            InsertPreparation preparation;
            if (!PrepareInsertTables(preparation)) {
                return false;
            }
            map_detail::AliasedStage<K> safeKey;
            map_detail::AliasedStage<V> safeValue;
            if (!safeKey.Build(key) || !safeValue.Build(value)) {
                DiscardInsertTables(preparation);
                return false;
            }
            CommitInsertTables(preparation);
            return InsertNewSlot(safeKey.MoveOut(), safeValue.MoveOut(),
                                 keyHash) != kInvalidIndex;
        }
        return InsertNewSlot(key, value, keyHash) != kInvalidIndex;
    }

    template <typename KArg, typename VArg,
              typename ftl::EnableIf<
                  !(ftl::IsLValueReference<KArg&&>::value &&
                    ftl::IsLValueReference<VArg&&>::value) &&
                  ftl::IsConstructible<K, KArg&&>::value &&
                  ftl::IsConstructible<V, VArg&&>::value, int>::type = 0>
    bool try_insert(KArg&& key, VArg&& value) noexcept {
        DebugTouch("try_insert");
        const Size keyHash = hash<K>{}(key);
        if (FindIndex(key, keyHash) != kInvalidIndex) {
            return false;
        }
        if (AddressInEntries(static_cast<const void*>(&key)) ||
            AddressInEntries(static_cast<const void*>(&value))) {
            InsertPreparation preparation;
            if (!PrepareInsertTables(preparation)) {
                return false;
            }
            map_detail::AliasedStage<K> safeKey;
            map_detail::AliasedStage<V> safeValue;
            constexpr bool kKeyLvalue =
                ftl::IsLValueReference<KArg&&>::value;
            constexpr bool kValueLvalue =
                ftl::IsLValueReference<VArg&&>::value;
            bool staged = true;
            if constexpr (kKeyLvalue) {
                staged = safeKey.Build(key);
            }
            if constexpr (kValueLvalue) {
                if (staged) {
                    staged = safeValue.Build(value);
                }
            }
            if (!staged) {
                DiscardInsertTables(preparation);
                return false;
            }
            if constexpr (!kKeyLvalue) {
                if (!safeKey.Build(ftl::Forward<KArg>(key))) {
                    DiscardInsertTables(preparation);
                    return false;
                }
            }
            if constexpr (!kValueLvalue) {
                if (!safeValue.Build(ftl::Forward<VArg>(value))) {
                    DiscardInsertTables(preparation);
                    return false;
                }
            }
            CommitInsertTables(preparation);
            return InsertNewSlot(safeKey.MoveOut(), safeValue.MoveOut(),
                                 keyHash) != kInvalidIndex;
        }
        return InsertNewSlot(ftl::Forward<KArg>(key),
                             ftl::Forward<VArg>(value),
                             keyHash) != kInvalidIndex;
    }

    V* find(const K& key) noexcept {
        DebugTouch("find");
        const Size index = FindIndex(key, hash<K>{}(key));
        return index == kInvalidIndex ? nullptr : &entries_[index].value;
    }

    const V* find(const K& key) const noexcept {
        DebugTouch("find");
        const Size index = FindIndex(key, hash<K>{}(key));
        return index == kInvalidIndex ? nullptr : &entries_[index].value;
    }

    Entry* find_entry(const K& key) noexcept {
        DebugTouch("find_entry");
        const Size index = FindIndex(key, hash<K>{}(key));
        return index == kInvalidIndex ? nullptr : &entries_[index];
    }

    const Entry* find_entry(const K& key) const noexcept {
        DebugTouch("find_entry");
        const Size index = FindIndex(key, hash<K>{}(key));
        return index == kInvalidIndex ? nullptr : &entries_[index];
    }

    bool contains(const K& key) const noexcept {
        DebugTouch("contains");
        return FindIndex(key, hash<K>{}(key)) != kInvalidIndex;
    }

    bool erase(const K& key) noexcept {
        DebugTouch("erase");
        const Size index = FindIndex(key, hash<K>{}(key));
        if (index == kInvalidIndex) {
            return false;
        }
        entries_[index].~Entry();
        const Size mask = capacity_ - 1;
        Size hole = index;
        Size next = (hole + 1) & mask;
        while (IsOccupiedAt(next)) {
            const Size home = entries_[next].hash & mask;
            if (((hole - home) & mask) < ((next - home) & mask)) {
                ::new (ftl::Place, static_cast<void*>(entries_ + hole))
                    Entry{ftl::Move(entries_[next].key),
                          ftl::Move(entries_[next].value),
                          entries_[next].hash};
                entries_[next].~Entry();
                hole = next;
            }
            next = (next + 1) & mask;
        }
        ClearBit(states_, hole);
        --size_;
        return true;
    }

    void clear() noexcept {
        DebugTouch("clear");
        if constexpr (!ftl::IsTriviallyDestructibleV<Entry>) {
            if (entries_ != nullptr && states_ != nullptr) {
                const Size words = StateWordCount(capacity_);
                for (Size wordIndex = 0; wordIndex < words; ++wordIndex) {
                    Uint64 bits = states_[wordIndex];
                    while (bits != 0) {
                        const unsigned bit = TrailingZeroBit(bits);
                        bits &= bits - 1;
                        entries_[(wordIndex << 6) + bit].~Entry();
                    }
                }
            }
        }
        if (states_ != nullptr) {
            ftl::mem::Zero(states_, (StateWordCount(capacity_)) * sizeof(Uint64));
        }
        size_ = 0;
    }

    bool reserve(Size count) noexcept {
        DebugTouch("reserve");
        if (count == 0) {
            return true;
        }
        const Size extra = count / 2;
        if (count > kInvalidIndex - extra - 1) {
            return false;
        }
        const Size needed = count + extra + 1;
        const Size newCapacity = core_detail::NextPowerOfTwo(needed, 8);
        if (newCapacity == 0) {
            return false;
        }
        if (newCapacity <= capacity_) {
            return true;
        }
        return RehashTo(newCapacity);
    }

    bool rehash(Size requestedBuckets) noexcept {
        DebugTouch("rehash");
        Size newCapacity = requestedBuckets < 8 ? 8 : requestedBuckets;
        if (!core_detail::IsPowerOfTwo(newCapacity)) {
            newCapacity = core_detail::NextPowerOfTwo(newCapacity, 8);
            if (newCapacity == 0) {
                return false;
            }
        }
        Size minimum = 8;
        while (size_ > LoadLimit(minimum)) {
            if (minimum > kInvalidIndex / 2) {
                return false;
            }
            minimum *= 2;
        }
        if (newCapacity < minimum) {
            newCapacity = minimum;
        }
        if (newCapacity == capacity_) {
            return true;
        }
        return RehashTo(newCapacity);
    }

    // OOM/overflow fallback: returns a per-thread scratch default V not stored
    // in the map; the map stays valid and unchanged. Use try_insert or insert
    // when explicit failure handling is needed.
    // При OOM/переполнении возвращает потоковый запасной V по умолчанию, не
    // записанный в таблицу; таблица остаётся валидной и неизменной. Для явной
    // обработки отказа используй try_insert или insert.
    template <typename V2 = V,
              typename = typename ftl::EnableIf<
                  ftl::IsDefaultConstructible<V2>::value>::Type>
    V& operator[](const K& key) noexcept {
        DebugTouch("operator[]");
        const Size keyHash = hash<K>{}(key);
        if (capacity_ != 0) {
            const ProbeResult probe = FindSlotOrHole(key, keyHash);
            if (probe.found) {
                return entries_[probe.slot].value;
            }
            if (size_ + 1 <= LoadLimit(capacity_) &&
                !AddressInEntries(static_cast<const void*>(&key))) {
                Entry* entry = ::new (
                    ftl::Place, static_cast<void*>(entries_ + probe.slot))
                    Entry{key, V{}, keyHash};
                if (!map_detail::CopyStateOk(key, entry->key)) {
                    entry->~Entry();
                    return OomFallback();
                }
                BitSet(states_, probe.slot);
                ++size_;
                return entry->value;
            }
        }
        Size slot = kInvalidIndex;
        if (AddressInEntries(static_cast<const void*>(&key))) {
            InsertPreparation preparation;
            if (!PrepareInsertTables(preparation)) {
                return OomFallback();
            }
            map_detail::AliasedStage<K> safeKey;
            if (!safeKey.Build(key)) {
                DiscardInsertTables(preparation);
                return OomFallback();
            }
            CommitInsertTables(preparation);
            slot = InsertNewSlot(safeKey.MoveOut(), V{}, keyHash);
        } else {
            slot = InsertNewSlot(key, V{}, keyHash);
        }
        if (slot == kInvalidIndex) {
            return OomFallback();
        }
        return entries_[slot].value;
    }

    Iterator begin() noexcept { DebugTouch("begin"); return Iterator(this, FirstOccupied()); }
    ConstIterator begin() const noexcept {
        DebugTouch("begin");
        return ConstIterator(this, FirstOccupied());
    }
    Iterator end() noexcept { DebugTouch("end"); return Iterator(this, capacity_); }
    ConstIterator end() const noexcept { DebugTouch("end"); return ConstIterator(this, capacity_); }

    void swap(hashMap& other) noexcept {
        DebugTouch("swap");
        other.DebugTouch("swap");
        Entry* temporaryEntries = entries_;
        entries_ = other.entries_;
        other.entries_ = temporaryEntries;
        Uint64* temporaryStates = states_;
        states_ = other.states_;
        other.states_ = temporaryStates;
        Size temporary = capacity_;
        capacity_ = other.capacity_;
        other.capacity_ = temporary;
        temporary = size_;
        size_ = other.size_;
        other.size_ = temporary;
        FTL_CORE_DEBUG_SWAP(other);
    }

private:
    void DebugTouch(const char* operation) const noexcept {
        FTL_CORE_DEBUG_TOUCH(HashMap, operation);
    }

    static unsigned TrailingZeroBit(Uint64 value) noexcept {
#if defined(__GNUC__) || defined(__clang__)
        return static_cast<unsigned>(__builtin_ctzll(value));
#else
        unsigned count = 0;
        while ((value & 1ULL) == 0) {
            value >>= 1;
            ++count;
        }
        return count;
#endif
    }

    static Size StateWordCount(Size capacity) noexcept {
        return (capacity + 63u) >> 6;
    }

    static bool BitIsSet(const Uint64* states, Size index) noexcept {
        return ((states[index >> 6] >> (index & 63u)) & 1ULL) != 0;
    }

    static void BitSet(Uint64* states, Size index) noexcept {
        states[index >> 6] |= static_cast<Uint64>(1) << (index & 63u);
    }

    static void ClearBit(Uint64* states, Size index) noexcept {
        states[index >> 6] &= ~(static_cast<Uint64>(1) << (index & 63u));
    }

    bool IsOccupiedAt(Size index) const noexcept {
        return BitIsSet(states_, index);
    }

    // Shift-only load limit (~0.6875 * capacity, avoids division in hot path).
    // Лимит загрузки только на сдвигах (~0.6875 * capacity, без деления).
    static Size LoadLimit(Size capacity) noexcept {
        return (capacity >> 1) + (capacity >> 3) + (capacity >> 4);
    }

    // Capacity is always a power of two; the hash map uses low hash bits.
    static Size SlotForHash(Size keyHash, Size mask) noexcept {
        return keyHash & mask;
    }

    static V& OomFallback() noexcept {
#if defined(FTL_NO_TLS)
        static V fallback{};
#else
        static thread_local V fallback{};
#endif
        if constexpr (ftl::IsDefaultConstructibleV<V> &&
                      ftl::IsMoveAssignableV<V>) {
            fallback = V{};
        }
        return fallback;
    }

    bool AddressInEntries(const void* pointer) const noexcept {
        if (entries_ == nullptr || capacity_ == 0 || pointer == nullptr) {
            return false;
        }
        const UintPtr address = reinterpret_cast<UintPtr>(pointer);
        const UintPtr begin = reinterpret_cast<UintPtr>(entries_);
        const UintPtr end = begin + capacity_ * sizeof(Entry);
        return address >= begin && address < end;
    }

    Size FirstOccupied() const noexcept {
        if (size_ == 0 || states_ == nullptr) {
            return capacity_;
        }
        const Size words = StateWordCount(capacity_);
        for (Size wordIndex = 0; wordIndex < words; ++wordIndex) {
            const Uint64 bits = states_[wordIndex];
            if (bits != 0) {
                const Size found = (wordIndex << 6) + TrailingZeroBit(bits);
                return found < capacity_ ? found : capacity_;
            }
        }
        return capacity_;
    }

    struct ProbeResult {
        Size slot;
        bool found;
    };

    ProbeResult FindSlotOrHole(const K& key, Size keyHash) const noexcept {
        const Size mask = capacity_ - 1;
        Size slot = SlotForHash(keyHash, mask);
        for (;;) {
            if (!IsOccupiedAt(slot)) {
                return ProbeResult{slot, false};
            }
            if (entries_[slot].hash == keyHash && entries_[slot].key == key) {
                return ProbeResult{slot, true};
            }
            slot = (slot + 1) & mask;
        }
    }

    Size FindIndex(const K& key, Size keyHash) const noexcept {
        if (capacity_ == 0) {
            return kInvalidIndex;
        }
        const Size mask = capacity_ - 1;
        Size slot = SlotForHash(keyHash, mask);
        for (;;) {
            if (!IsOccupiedAt(slot)) {
                return kInvalidIndex;
            }
            if (entries_[slot].hash == keyHash &&
                entries_[slot].key == key) {
                return slot;
            }
            slot = (slot + 1) & mask;
        }
    }

    bool EnsureInsertCapacity() noexcept {
        if (capacity_ == 0) {
            return RehashTo(8);
        }
        const Size limit = LoadLimit(capacity_);
        if (size_ + 1 > limit) {
            if (capacity_ > kInvalidIndex / 2) {
                return false;
            }
            return RehashTo(capacity_ * 2);
        }
        return true;
    }

    struct InsertPreparation {
        Entry* Entries = nullptr;
        Uint64* States = nullptr;
        Size Capacity = 0;
    };

    static Size StatesByteOffset(Size capacity) noexcept {
        const Size entriesBytes = capacity * sizeof(Entry);
        constexpr Size kAlign = alignof(Uint64);
        const Size rem = entriesBytes & (kAlign - 1u);
        return rem == 0u ? entriesBytes : entriesBytes + (kAlign - rem);
    }

    bool AllocateTables(Size newCapacity, Entry** outEntries,
                        Uint64** outStates) noexcept {
        if (newCapacity > kInvalidIndex / sizeof(Entry)) {
            return false;
        }
        const Size words = StateWordCount(newCapacity);
        if (words > kInvalidIndex / sizeof(Uint64)) {
            return false;
        }
        const Size entriesBytes = newCapacity * sizeof(Entry);
        constexpr Size kAlign = alignof(Uint64);
        if (entriesBytes > kInvalidIndex - (kAlign - 1u)) {
            return false;
        }
        const Size statesOffset = StatesByteOffset(newCapacity);
        const Size statesBytes = words * sizeof(Uint64);
        if (statesOffset > kInvalidIndex - statesBytes) {
            return false;
        }
        const Size totalBytes = statesOffset + statesBytes;
        unsigned char* raw = static_cast<unsigned char*>(
            core_detail::AllocStorage<unsigned char>(totalBytes));
        if (raw == nullptr) {
            return false;
        }
        Entry* newEntries = reinterpret_cast<Entry*>(raw);
        Uint64* newStates = reinterpret_cast<Uint64*>(raw + statesOffset);
        ftl::mem::Zero(newStates, statesBytes);
        *outEntries = newEntries;
        *outStates = newStates;
        return true;
    }

    void CommitTables(Entry* newEntries, Uint64* newStates,
                      Size newCapacity) noexcept {
        const Size mask = newCapacity - 1;
        if (entries_ != nullptr) {
            const Size oldWords = StateWordCount(capacity_);
            for (Size wordIndex = 0; wordIndex < oldWords; ++wordIndex) {
                Uint64 bits = states_[wordIndex];
                while (bits != 0) {
                    const unsigned bit = TrailingZeroBit(bits);
                    bits &= bits - 1;
                    const Size i = (wordIndex << 6) + bit;
                    const Size entryHash = entries_[i].hash;
                    Size slot = SlotForHash(entryHash, mask);
                    while (BitIsSet(newStates, slot)) {
                        slot = (slot + 1) & mask;
                    }
                    ::new (ftl::Place, static_cast<void*>(newEntries + slot))
                        Entry{ftl::Move(entries_[i].key),
                              ftl::Move(entries_[i].value), entryHash};
                    BitSet(newStates, slot);
                    entries_[i].~Entry();
                }
            }
            core_detail::FreeStorage(entries_);
        }
        entries_ = newEntries;
        states_ = newStates;
        capacity_ = newCapacity;
    }

    bool PrepareInsertTables(InsertPreparation& preparation) noexcept {
        preparation.Entries = nullptr;
        preparation.States = nullptr;
        preparation.Capacity = 0;
        Size target = 0;
        if (capacity_ == 0) {
            target = 8;
        } else if (size_ + 1 > LoadLimit(capacity_)) {
            if (capacity_ > kInvalidIndex / 2) {
                return false;
            }
            target = capacity_ * 2;
        } else {
            return true;
        }
        if (target < 8) {
            target = 8;
        }
        if (!core_detail::IsPowerOfTwo(target)) {
            target = core_detail::NextPowerOfTwo(target, 8);
            if (target == 0) {
                return false;
            }
        }
        if (!AllocateTables(target, &preparation.Entries,
                            &preparation.States)) {
            return false;
        }
        preparation.Capacity = target;
        return true;
    }

    void DiscardInsertTables(InsertPreparation& preparation) noexcept {
        if (preparation.Entries != nullptr) {
            core_detail::FreeStorage(preparation.Entries);
        }
        preparation.Entries = nullptr;
        preparation.States = nullptr;
        preparation.Capacity = 0;
    }

    void CommitInsertTables(InsertPreparation& preparation) noexcept {
        if (preparation.Capacity == 0) {
            return;
        }
        CommitTables(preparation.Entries, preparation.States,
                     preparation.Capacity);
        preparation.Entries = nullptr;
        preparation.States = nullptr;
        preparation.Capacity = 0;
    }

    template <typename KArg, typename VArg>
    Size InsertNewSlot(KArg&& key, VArg&& value, Size keyHash) noexcept {
        if (!EnsureInsertCapacity()) {
            return kInvalidIndex;
        }
        const Size mask = capacity_ - 1;
        Size slot = SlotForHash(keyHash, mask);
        for (;;) {
            if (!IsOccupiedAt(slot)) {
                Entry* entry = ::new (
                    ftl::Place, static_cast<void*>(entries_ + slot))
                    Entry{map_detail::ConvertEntryArg<K>(
                              ftl::Forward<KArg>(key)),
                          map_detail::ConvertEntryArg<V>(
                              ftl::Forward<VArg>(value)),
                          keyHash};
                bool keyOk = true;
                if constexpr (ftl::IsLValueReference<KArg&&>::value) {
                    keyOk = map_detail::CopyStateOk(
                        static_cast<const K&>(key), entry->key);
                }
                bool valueOk = true;
                if constexpr (ftl::IsLValueReference<VArg&&>::value) {
                    valueOk = map_detail::CopyStateOk(
                        static_cast<const V&>(value), entry->value);
                }
                if (!keyOk || !valueOk) {
                    entry->~Entry();
                    return kInvalidIndex;
                }
                BitSet(states_, slot);
                ++size_;
                return slot;
            }
            slot = (slot + 1) & mask;
        }
    }

    bool RehashTo(Size newCapacity) noexcept {
        if (newCapacity < 8) {
            newCapacity = 8;
        }
        if (!core_detail::IsPowerOfTwo(newCapacity)) {
            newCapacity = core_detail::NextPowerOfTwo(newCapacity, 8);
            if (newCapacity == 0) {
                return false;
            }
        }
        Entry* newEntries = nullptr;
        Uint64* newStates = nullptr;
        if (!AllocateTables(newCapacity, &newEntries, &newStates)) {
            return false;
        }
        CommitTables(newEntries, newStates, newCapacity);
        return true;
    }

    bool CopyFrom(const hashMap& other) noexcept {
        clear();
        if (other.size_ == 0) {
            return true;
        }
        if (!reserve(other.size_)) {
            return false;
        }
        const Size mask = capacity_ - 1;
        const Size words = StateWordCount(other.capacity_);
        for (Size wordIndex = 0; wordIndex < words; ++wordIndex) {
            Uint64 bits = other.states_[wordIndex];
            while (bits != 0) {
                const unsigned bit = TrailingZeroBit(bits);
                bits &= bits - 1;
                const Size srcIndex = (wordIndex << 6) + bit;
                const Entry& src = other.entries_[srcIndex];
                Size slot = SlotForHash(src.hash, mask);
                while (BitIsSet(states_, slot)) {
                    slot = (slot + 1) & mask;
                }
                Entry* dst = ::new (
                    ftl::Place, static_cast<void*>(entries_ + slot))
                    Entry{src.key, src.value, src.hash};
                if (!map_detail::CopyStateOk(src.key, dst->key) ||
                    !map_detail::CopyStateOk(src.value, dst->value)) {
                    dst->~Entry();
                    clear();
                    return false;
                }
                BitSet(states_, slot);
                ++size_;
            }
        }
        return true;
    }

    void Release() noexcept {
        if (entries_ != nullptr) {
            if constexpr (!ftl::IsTriviallyDestructibleV<Entry>) {
                if (states_ != nullptr) {
                    const Size words = StateWordCount(capacity_);
                    for (Size wordIndex = 0; wordIndex < words; ++wordIndex) {
                        Uint64 bits = states_[wordIndex];
                        while (bits != 0) {
                            const unsigned bit = TrailingZeroBit(bits);
                            bits &= bits - 1;
                            entries_[(wordIndex << 6) + bit].~Entry();
                        }
                    }
                }
            }
            core_detail::FreeStorage(entries_);
        }
        entries_ = nullptr;
        states_ = nullptr;
        capacity_ = 0;
        size_ = 0;
    }

    Entry* entries_ = nullptr;
    Uint64* states_ = nullptr;
    Size capacity_ = 0;
    Size size_ = 0;
    FTL_CORE_DEBUG_OWNER_FIELD
};

template <typename K, typename V>
bool operator==(const hashMap<K, V>& lhs, const hashMap<K, V>& rhs) noexcept {
    if (lhs.size() != rhs.size()) {
        return false;
    }
    for (auto it = lhs.begin(); it != lhs.end(); ++it) {
        const V* value = rhs.find(it->key);
        if (value == nullptr || !(*value == it->value)) {
            return false;
        }
    }
    return true;
}

template <typename K, typename V>
bool operator!=(const hashMap<K, V>& lhs, const hashMap<K, V>& rhs) noexcept {
    return !(lhs == rhs);
}

} // namespace ftl
