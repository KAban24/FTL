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
    Uint64 result = kFnvOffset;
    for (Size i = 0; i < size; ++i) {
        result ^= static_cast<Uint64>(bytes[i]);
        result *= kFnvPrime;
    }
    return result;
}

inline Size MixHash64(Uint64 value) noexcept {
    value += kGolden;
    value ^= value >> 30;
    value *= static_cast<Uint64>(0xBF58476D1CE4E5B9ULL);
    value ^= value >> 27;
    value *= static_cast<Uint64>(0x94D049BB133111EBULL);
    value ^= value >> 31;
    return static_cast<Size>(value);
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
        Uint64 result = hash_detail::kFnvOffset;
        const Size total = value.size();
        for (Size i = 0; i < total; ++i) {
            result ^= static_cast<Uint64>(bytes[i]);
            result *= hash_detail::kFnvPrime;
        }
        return static_cast<Size>(result);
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
            T(ftl::Forward<Arg>(argument));
        engaged_ = true;
        if constexpr (ftl::IsLValueReference<Arg&&>::value &&
                      CopyStateCheckableV<T>) {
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
            if (map_ == nullptr) {
                return;
            }
            while (index_ < map_->capacity_ &&
                   map_->states_[index_] != kOccupiedState) {
                ++index_;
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
          size_(other.size_),
          used_(other.used_) {
        other.entries_ = nullptr;
        other.states_ = nullptr;
        other.capacity_ = 0;
        other.size_ = 0;
        other.used_ = 0;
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
        used_ = other.used_;
        other.entries_ = nullptr;
        other.states_ = nullptr;
        other.capacity_ = 0;
        other.size_ = 0;
        other.used_ = 0;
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
        const Size existing = FindIndex(key, keyHash);
        if (existing != kInvalidIndex) {
            if (AddressInEntries(static_cast<const void*>(&value)) ||
                map_detail::CopyStateCheckableV<V>) {
                map_detail::AliasedStage<V> safeValue;
                if (!safeValue.Build(value)) {
                    return false;
                }
                entries_[existing].value = safeValue.MoveOut();
            } else {
                entries_[existing].value = value;
            }
            return true;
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
    bool insert(KArg&& key, VArg&& value) noexcept {
        DebugTouch("insert");
        const Size keyHash = hash<K>{}(key);
        const Size existing = FindIndex(key, keyHash);
        if (existing != kInvalidIndex) {
            if constexpr (ftl::IsLValueReference<VArg&&>::value) {
                if (AddressInEntries(static_cast<const void*>(&value)) ||
                    map_detail::CopyStateCheckableV<V>) {
                    map_detail::AliasedStage<V> safeValue;
                    if (!safeValue.Build(value)) {
                        return false;
                    }
                    entries_[existing].value = safeValue.MoveOut();
                    return true;
                }
            }
            entries_[existing].value = ftl::Forward<VArg>(value);
            return true;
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
        states_[index] = kDeletedState;
        --size_;
        return true;
    }

    void clear() noexcept {
        DebugTouch("clear");
        if (entries_ != nullptr) {
            for (Size i = 0; i < capacity_; ++i) {
                if (states_[i] == kOccupiedState) {
                    entries_[i].~Entry();
                }
            }
        }
        if (states_ != nullptr) {
            for (Size i = 0; i < capacity_; ++i) {
                states_[i] = kEmptyState;
            }
        }
        size_ = 0;
        used_ = 0;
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
        if (newCapacity == capacity_ && used_ == size_) {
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
        const Size existing = FindIndex(key, keyHash);
        if (existing != kInvalidIndex) {
            return entries_[existing].value;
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
        Uint8* temporaryStates = states_;
        states_ = other.states_;
        other.states_ = temporaryStates;
        Size temporary = capacity_;
        capacity_ = other.capacity_;
        other.capacity_ = temporary;
        temporary = size_;
        size_ = other.size_;
        other.size_ = temporary;
        temporary = used_;
        used_ = other.used_;
        other.used_ = temporary;
        FTL_CORE_DEBUG_SWAP(other);
    }

private:
    void DebugTouch(const char* operation) const noexcept {
        FTL_CORE_DEBUG_TOUCH(HashMap, operation);
    }

    static constexpr Uint8 kEmptyState = 0;
    static constexpr Uint8 kOccupiedState = 1;
    static constexpr Uint8 kDeletedState = 2;

    // floor(capacity * 7 / 10) without overflow.
    // floor(capacity * 7 / 10) без переполнения.
    static Size LoadLimit(Size capacity) noexcept {
        return (capacity / 10) * 7 + ((capacity % 10) * 7) / 10;
    }

    static V& OomFallback() noexcept {
        static thread_local V fallback{};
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
        Size index = 0;
        while (index < capacity_ && states_[index] != kOccupiedState) {
            ++index;
        }
        return index;
    }

    Size FindIndex(const K& key, Size keyHash) const noexcept {
        if (capacity_ == 0) {
            return kInvalidIndex;
        }
        const Size mask = capacity_ - 1;
        Size slot = keyHash & mask;
        for (Size probe = 0; probe < capacity_; ++probe) {
            const Uint8 state = states_[slot];
            if (state == kEmptyState) {
                return kInvalidIndex;
            }
            if (state == kOccupiedState && entries_[slot].hash == keyHash &&
                entries_[slot].key == key) {
                return slot;
            }
            slot = (slot + 1) & mask;
        }
        return kInvalidIndex;
    }

    bool EnsureInsertCapacity() noexcept {
        if (capacity_ == 0) {
            return RehashTo(8);
        }
        if (size_ + 1 > LoadLimit(capacity_)) {
            if (capacity_ > kInvalidIndex / 2) {
                return false;
            }
            return RehashTo(capacity_ * 2);
        }
        if (used_ + 1 > LoadLimit(capacity_)) {
            return RehashTo(capacity_);
        }
        return true;
    }

    struct InsertPreparation {
        Entry* Entries = nullptr;
        Uint8* States = nullptr;
        Size Capacity = 0;
    };

    bool AllocateTables(Size newCapacity, Entry** outEntries,
                        Uint8** outStates) noexcept {
        if (newCapacity > kInvalidIndex / sizeof(Entry)) {
            return false;
        }
        Entry* newEntries = core_detail::AllocStorage<Entry>(newCapacity);
        if (newEntries == nullptr) {
            return false;
        }
        Uint8* newStates = core_detail::AllocStorage<Uint8>(newCapacity);
        if (newStates == nullptr) {
            core_detail::FreeStorage(newEntries);
            return false;
        }
        for (Size i = 0; i < newCapacity; ++i) {
            newStates[i] = kEmptyState;
        }
        *outEntries = newEntries;
        *outStates = newStates;
        return true;
    }

    void CommitTables(Entry* newEntries, Uint8* newStates,
                      Size newCapacity) noexcept {
        const Size mask = newCapacity - 1;
        if (entries_ != nullptr) {
            for (Size i = 0; i < capacity_; ++i) {
                if (states_[i] != kOccupiedState) {
                    continue;
                }
                const Size entryHash = entries_[i].hash;
                Size slot = entryHash & mask;
                while (newStates[slot] == kOccupiedState) {
                    slot = (slot + 1) & mask;
                }
                ::new (ftl::Place, static_cast<void*>(newEntries + slot))
                    Entry{ftl::Move(entries_[i].key),
                          ftl::Move(entries_[i].value), entryHash};
                newStates[slot] = kOccupiedState;
            }
            for (Size i = 0; i < capacity_; ++i) {
                if (states_[i] == kOccupiedState) {
                    entries_[i].~Entry();
                }
            }
            core_detail::FreeStorage(entries_);
            core_detail::FreeStorage(states_);
        }
        entries_ = newEntries;
        states_ = newStates;
        capacity_ = newCapacity;
        used_ = size_;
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
        } else if (used_ + 1 > LoadLimit(capacity_)) {
            target = capacity_;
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
        if (preparation.States != nullptr) {
            core_detail::FreeStorage(preparation.States);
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
        if (capacity_ > kInvalidIndex / sizeof(Entry)) {
            return kInvalidIndex;
        }
        const Size mask = capacity_ - 1;
        Size slot = keyHash & mask;
        Size firstDeleted = kInvalidIndex;
        for (Size probe = 0; probe < capacity_; ++probe) {
            const Uint8 state = states_[slot];
            if (state == kEmptyState) {
                const bool reusedDeleted = firstDeleted != kInvalidIndex;
                if (reusedDeleted) {
                    slot = firstDeleted;
                }
                Entry* entry = ::new (ftl::Place,
                                      static_cast<void*>(entries_ + slot))
                    Entry{ftl::Forward<KArg>(key), ftl::Forward<VArg>(value),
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
                states_[slot] = kOccupiedState;
                ++size_;
                if (!reusedDeleted) {
                    ++used_;
                }
                return slot;
            }
            if (state == kDeletedState && firstDeleted == kInvalidIndex) {
                firstDeleted = slot;
            }
            slot = (slot + 1) & mask;
        }
        return kInvalidIndex;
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
        Uint8* newStates = nullptr;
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
        for (Size i = 0; i < other.capacity_; ++i) {
            if (other.states_[i] != kOccupiedState) {
                continue;
            }
            const Entry& entry = other.entries_[i];
            if (!insert(entry.key, entry.value)) {
                clear();
                return false;
            }
        }
        return true;
    }

    void Release() noexcept {
        if (entries_ != nullptr) {
            for (Size i = 0; i < capacity_; ++i) {
                if (states_[i] == kOccupiedState) {
                    entries_[i].~Entry();
                }
            }
            core_detail::FreeStorage(entries_);
        }
        if (states_ != nullptr) {
            core_detail::FreeStorage(states_);
        }
        entries_ = nullptr;
        states_ = nullptr;
        capacity_ = 0;
        size_ = 0;
        used_ = 0;
    }

    Entry* entries_ = nullptr;
    Uint8* states_ = nullptr;
    Size capacity_ = 0;
    Size size_ = 0;
    Size used_ = 0;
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
