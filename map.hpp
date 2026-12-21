#pragma once

// HashMap<K, V> open-addressing map, Map/UnorderedMap aliases and ftl::sf::mt::HashMap.
// HashMap<K, V> хеш-таблица, псевдонимы Map/UnorderedMap и ftl::sf::mt::HashMap.

#include "container_base.hpp"
#include "checks.hpp"
#include "config.hpp"
#include "diagnostics.hpp"
#include "hash.hpp"
#include "mt.hpp"
#include "types.hpp"

#include "placement.hpp"
#include "traits.hpp"
#include "utility.hpp"

namespace ftl::sf {
class String;

namespace map_detail {

template <typename T, typename = void>
struct HasValidatedCopyState : ftl::FalseType {};

template <typename T>
struct HasValidatedCopyState<T, ftl::VoidT<
    decltype(static_cast<bool>(ftl::DeclVal<const T&>().Validate())),
    decltype(ftl::DeclVal<const T&>().size())>> : ftl::TrueType {};

// Detects silent copy failures (for example String OOM yielding empty).
// Обнаруживает тихий сбой копирования (например OOM String -> пустая строка).
template <typename T>
inline bool CopyStateOk(const T& source, const T& copy) noexcept {
    if constexpr (ftl::IsSameV<T, String>) {
        return copy.Validate() && copy.size() == source.size() &&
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
    AliasedStage() noexcept : Engaged_(false) {}
    ~AliasedStage() noexcept { Reset(); }
    AliasedStage(const AliasedStage&) = delete;
    AliasedStage& operator=(const AliasedStage&) = delete;

    template <typename Arg>
    bool Build(Arg&& argument) noexcept {
        T* object = ::new (ftl::Place, static_cast<void*>(Storage_))
            T(ftl::Forward<Arg>(argument));
        Engaged_ = true;
        if constexpr (ftl::IsLValueReference<Arg&&>::value &&
                      HasValidatedCopyState<T>::value) {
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
        return ftl::Launder(reinterpret_cast<T*>(Storage_));
    }

    void Reset() noexcept {
        if (Engaged_) {
            Get()->~T();
            Engaged_ = false;
        }
    }

    alignas(T) unsigned char Storage_[sizeof(T)];
    bool Engaged_;
};

} // namespace map_detail

template <typename K, typename V>
class HashMap {
public:
    SF_STATIC_REQUIRE(!ftl::IsReference<K>::value && !ftl::IsVoid<K>::value &&
                      !ftl::IsReference<V>::value && !ftl::IsVoid<V>::value,
        "CONT-21",
        "HashMap key/value types must be object types (no references/void).",
        "Типы ключа и значения HashMap должны быть объектными (не ссылки и не void).");

    // Iteration exposes entry.key, entry.value and the cached entry.hash.
    // При обходе доступны entry.key, entry.value и кешированный entry.hash.
    struct Entry {
        K key;
        V value;
        usize hash;
    };

    using KeyType = K;
    using ValueType = V;
    using EntryType = Entry;
    using SizeType = usize;

    template <bool IsConst>
    class BasicIterator {
    public:
        using MapPtr =
            typename ftl::Conditional<IsConst, const HashMap*, HashMap*>::type;
        using EntryRef =
            typename ftl::Conditional<IsConst, const Entry&, Entry&>::type;
        using EntryPtr =
            typename ftl::Conditional<IsConst, const Entry*, Entry*>::type;

        BasicIterator() noexcept : map_(nullptr), index_(0) {}
        BasicIterator(MapPtr map, usize index) noexcept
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
        usize index_;
    };

    using Iterator = BasicIterator<false>;
    using ConstIterator = BasicIterator<true>;

    HashMap() noexcept = default;

    HashMap(const HashMap& other) noexcept {
        other.DebugTouch("copy");
        (void)CopyFrom(other);
    }

    HashMap(HashMap&& other) noexcept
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
        FTL_SF_DEBUG_TAKE(other);
    }

    ~HashMap() noexcept {
        DebugTouch("destroy");
        Release();
    }

    HashMap& operator=(const HashMap& other) noexcept {
        DebugTouch("copy assign");
        if (this == &other) {
            return *this;
        }
        other.DebugTouch("copy assign");
        HashMap copy;
        if (!copy.CopyFrom(other)) {
            return *this;
        }
        swap(copy);
        FTL_SF_DEBUG_TAKE(copy);
        FTL_SF_DEBUG_CLAIM();
        return *this;
    }

    HashMap& operator=(HashMap&& other) noexcept {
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
        FTL_SF_DEBUG_TAKE(other);
        FTL_SF_DEBUG_CLAIM();
        return *this;
    }

#ifndef NDEBUG
    void DebugDetachOwner() noexcept { FTL_SF_DEBUG_FORGET(); }
#endif

    usize size() const noexcept { DebugTouch("size"); return size_; }
    usize capacity() const noexcept { DebugTouch("capacity"); return capacity_; }
    bool empty() const noexcept { DebugTouch("empty"); return size_ == 0; }

    // Inserts a new key or overwrites an existing value. False only on OOM.
    // Вставляет новый ключ или заменяет значение. False только при OOM.
    bool insert(const K& key, const V& value) noexcept {
        DebugTouch("insert");
        const usize hash = Hash<K>{}(key);
        const usize existing = FindIndex(key, hash);
        if (existing != kInvalidIndex) {
            if (AddressInEntries(static_cast<const void*>(&value))) {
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
            return InsertNewSlot(safeKey.MoveOut(), safeValue.MoveOut(), hash) !=
                   kInvalidIndex;
        }
        return InsertNewSlot(key, value, hash) != kInvalidIndex;
    }

    // Forwarding insert for rvalue/move-only values (e.g. ftl::sf::UniquePtr).
    // Forwarding-вставка для rvalue/move-only значений (например ftl::sf::UniquePtr).
    template <typename KArg, typename VArg,
              typename ftl::EnableIf<
                  !(ftl::IsLValueReference<KArg&&>::value &&
                    ftl::IsLValueReference<VArg&&>::value) &&
                  ftl::IsConstructible<K, KArg&&>::value &&
                  ftl::IsConstructible<V, VArg&&>::value, int>::type = 0>
    bool insert(KArg&& key, VArg&& value) noexcept {
        DebugTouch("insert");
        const usize hash = Hash<K>{}(key);
        const usize existing = FindIndex(key, hash);
        if (existing != kInvalidIndex) {
            if (AddressInEntries(static_cast<const void*>(&value))) {
                if constexpr (ftl::IsLValueReference<VArg&&>::value) {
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
            return InsertNewSlot(safeKey.MoveOut(), safeValue.MoveOut(), hash) !=
                   kInvalidIndex;
        }
        return InsertNewSlot(ftl::Forward<KArg>(key),
                             ftl::Forward<VArg>(value), hash) != kInvalidIndex;
    }

    // Inserts only when the key is absent. False if present or on OOM.
    // Вставляет только отсутствующий ключ. False если ключ есть или OOM.
    bool try_insert(const K& key, const V& value) noexcept {
        DebugTouch("try_insert");
        const usize hash = Hash<K>{}(key);
        if (FindIndex(key, hash) != kInvalidIndex) {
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
            return InsertNewSlot(safeKey.MoveOut(), safeValue.MoveOut(), hash) !=
                   kInvalidIndex;
        }
        return InsertNewSlot(key, value, hash) != kInvalidIndex;
    }

    template <typename KArg, typename VArg,
              typename ftl::EnableIf<
                  !(ftl::IsLValueReference<KArg&&>::value &&
                    ftl::IsLValueReference<VArg&&>::value) &&
                  ftl::IsConstructible<K, KArg&&>::value &&
                  ftl::IsConstructible<V, VArg&&>::value, int>::type = 0>
    bool try_insert(KArg&& key, VArg&& value) noexcept {
        DebugTouch("try_insert");
        const usize hash = Hash<K>{}(key);
        if (FindIndex(key, hash) != kInvalidIndex) {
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
            return InsertNewSlot(safeKey.MoveOut(), safeValue.MoveOut(), hash) !=
                   kInvalidIndex;
        }
        return InsertNewSlot(ftl::Forward<KArg>(key),
                             ftl::Forward<VArg>(value), hash) != kInvalidIndex;
    }

    V* find(const K& key) noexcept {
        DebugTouch("find");
        const usize index = FindIndex(key, Hash<K>{}(key));
        return index == kInvalidIndex ? nullptr : &entries_[index].value;
    }

    const V* find(const K& key) const noexcept {
        DebugTouch("find");
        const usize index = FindIndex(key, Hash<K>{}(key));
        return index == kInvalidIndex ? nullptr : &entries_[index].value;
    }

    Entry* find_entry(const K& key) noexcept {
        DebugTouch("find_entry");
        const usize index = FindIndex(key, Hash<K>{}(key));
        return index == kInvalidIndex ? nullptr : &entries_[index];
    }

    const Entry* find_entry(const K& key) const noexcept {
        DebugTouch("find_entry");
        const usize index = FindIndex(key, Hash<K>{}(key));
        return index == kInvalidIndex ? nullptr : &entries_[index];
    }

    bool contains(const K& key) const noexcept {
        DebugTouch("contains");
        return FindIndex(key, Hash<K>{}(key)) != kInvalidIndex;
    }

    bool erase(const K& key) noexcept {
        DebugTouch("erase");
        const usize index = FindIndex(key, Hash<K>{}(key));
        if (index == kInvalidIndex) {
            return false;
        }
        entries_[index].~Entry();
        detail::PoisonMemory(entries_ + index, sizeof(Entry));
        states_[index] = kDeletedState;
        --size_;
        return true;
    }

    void clear() noexcept {
        DebugTouch("clear");
        if (entries_ != nullptr) {
            for (usize i = 0; i < capacity_; ++i) {
                if (states_[i] == kOccupiedState) {
                    entries_[i].~Entry();
                    detail::PoisonMemory(entries_ + i, sizeof(Entry));
                }
            }
        }
        if (states_ != nullptr) {
            for (usize i = 0; i < capacity_; ++i) {
                states_[i] = kEmptyState;
            }
        }
        size_ = 0;
        used_ = 0;
    }

    bool reserve(usize count) noexcept {
        DebugTouch("reserve");
        if (count == 0) {
            return true;
        }
        const usize extra = count / 2;
        if (count > kInvalidIndex - extra - 1) {
            FTL_SF_DETAIL_REPORT_OVERFLOW("CONT-22",
                "HashMap reserve size overflow.",
                "Переполнение размера reserve у HashMap.");
            return false;
        }
        const usize needed = count + extra + 1;
        const usize newCapacity = detail::NextPowerOfTwo(needed, 8);
        if (newCapacity == 0) {
            FTL_SF_DETAIL_REPORT_OVERFLOW("CONT-22",
                "HashMap reserve size overflow.",
                "Переполнение размера reserve у HashMap.");
            return false;
        }
        if (newCapacity <= capacity_) {
            return true;
        }
        return RehashTo(newCapacity);
    }

    bool rehash(usize requestedBuckets) noexcept {
        DebugTouch("rehash");
        usize capacity = requestedBuckets < 8 ? 8 : requestedBuckets;
        if (!detail::IsPowerOfTwo(capacity)) {
            capacity = detail::NextPowerOfTwo(capacity, 8);
            if (capacity == 0) {
                FTL_SF_DETAIL_REPORT_OVERFLOW("CONT-23",
                    "HashMap rehash size overflow.",
                    "Переполнение размера rehash у HashMap.");
                return false;
            }
        }
        usize minimum = 8;
        while (size_ > LoadLimit(minimum)) {
            if (minimum > kInvalidIndex / 2) {
                FTL_SF_DETAIL_REPORT_OVERFLOW("CONT-23",
                    "HashMap rehash size overflow.",
                    "Переполнение размера rehash у HashMap.");
                return false;
            }
            minimum *= 2;
        }
        if (capacity < minimum) {
            capacity = minimum;
        }
        if (capacity == capacity_ && used_ == size_) {
            return true;
        }
        return RehashTo(capacity);
    }

    // Requires default-constructible V; use insert/try_insert/find otherwise.
    // Требует V с конструктором по умолчанию; иначе используй insert/try_insert/find.
    template <typename V2 = V,
              typename = typename ftl::EnableIf<
                  ftl::IsDefaultConstructible<V2>::value>::type>
    V& operator[](const K& key) noexcept {
        DebugTouch("operator[]");
        const usize hash = Hash<K>{}(key);
        const usize existing = FindIndex(key, hash);
        if (existing != kInvalidIndex) {
            return entries_[existing].value;
        }
        usize slot = kInvalidIndex;
        if (AddressInEntries(static_cast<const void*>(&key))) {
            InsertPreparation preparation;
            if (!PrepareInsertTables(preparation)) {
                FTL_SF_DETAIL_ALLOCATION_FAILURE("CONT-25",
                    "HashMap operator[] could not insert a default value (OOM).",
                    "HashMap operator[] не смог вставить значение по умолчанию (OOM).");
                return detail::OutOfBoundsSink<V>();
            }
            map_detail::AliasedStage<K> safeKey;
            if (!safeKey.Build(key)) {
                DiscardInsertTables(preparation);
                FTL_SF_DETAIL_ALLOCATION_FAILURE("CONT-25",
                    "HashMap operator[] could not insert a default value (OOM).",
                    "HashMap operator[] не смог вставить значение по умолчанию (OOM).");
                return detail::OutOfBoundsSink<V>();
            }
            CommitInsertTables(preparation);
            slot = InsertNewSlot(safeKey.MoveOut(), V{}, hash);
        } else {
            slot = InsertNewSlot(key, V{}, hash);
        }
        if (slot == kInvalidIndex) {
            FTL_SF_DETAIL_ALLOCATION_FAILURE("CONT-25",
                "HashMap operator[] could not insert a default value (OOM).",
                "HashMap operator[] не смог вставить значение по умолчанию (OOM).");
            return detail::OutOfBoundsSink<V>();
        }
        return entries_[slot].value;
    }

    Iterator begin() noexcept { DebugTouch("begin"); return Iterator(this, FirstOccupied()); }
    ConstIterator begin() const noexcept {
        DebugTouch("begin");
        return ConstIterator(this, FirstOccupied());
    }
    Iterator end() noexcept { DebugTouch("end"); return Iterator(this, capacity_); }
    ConstIterator end() const noexcept {
        DebugTouch("end");
        return ConstIterator(this, capacity_);
    }

    bool Validate() const noexcept {
        DebugTouch("Validate");
        if (capacity_ == 0) {
            return entries_ == nullptr && states_ == nullptr &&
                   size_ == 0 && used_ == 0;
        }
        if (entries_ == nullptr || states_ == nullptr ||
            (capacity_ & (capacity_ - 1)) != 0) {
            return false;
        }
        if (size_ > used_ || used_ > capacity_) {
            return false;
        }
        if constexpr (kHeavyChecks) {
            usize occupied = 0;
            usize live = 0;
            for (usize i = 0; i < capacity_; ++i) {
                if (states_[i] == kOccupiedState) {
                    ++occupied;
                    ++live;
                } else if (states_[i] == kDeletedState) {
                    ++live;
                } else if (states_[i] != kEmptyState) {
                    return false;
                }
            }
            if (occupied != size_ || live != used_) {
                return false;
            }
        }
        return true;
    }

    void swap(HashMap& other) noexcept {
        DebugTouch("swap");
        other.DebugTouch("swap");
        Entry* temporaryEntries = entries_;
        entries_ = other.entries_;
        other.entries_ = temporaryEntries;
        u8* temporaryStates = states_;
        states_ = other.states_;
        other.states_ = temporaryStates;
        usize temporary = capacity_;
        capacity_ = other.capacity_;
        other.capacity_ = temporary;
        temporary = size_;
        size_ = other.size_;
        other.size_ = temporary;
        temporary = used_;
        used_ = other.used_;
        other.used_ = temporary;
        FTL_SF_DEBUG_SWAP(other);
    }

private:
    void DebugTouch(const char* operation) const noexcept {
        FTL_SF_DEBUG_TOUCH(HashMap, operation);
    }

    static constexpr u8 kEmptyState = 0;
    static constexpr u8 kOccupiedState = 1;
    static constexpr u8 kDeletedState = 2;

    // floor(capacity * 7 / 10) without overflow.
    // floor(capacity * 7 / 10) без переполнения.
    static usize LoadLimit(usize capacity) noexcept {
        return (capacity / 10) * 7 + ((capacity % 10) * 7) / 10;
    }

    bool AddressInEntries(const void* pointer) const noexcept {
        if (entries_ == nullptr || capacity_ == 0 || pointer == nullptr) {
            return false;
        }
        const uptr address = reinterpret_cast<uptr>(pointer);
        const uptr begin = reinterpret_cast<uptr>(entries_);
        const uptr end = begin + capacity_ * sizeof(Entry);
        return address >= begin && address < end;
    }

    usize FirstOccupied() const noexcept {
        usize index = 0;
        while (index < capacity_ && states_[index] != kOccupiedState) {
            ++index;
        }
        return index;
    }

    usize FindIndex(const K& key, usize hash) const noexcept {
        if (capacity_ == 0) {
            return kInvalidIndex;
        }
        const usize mask = capacity_ - 1;
        usize slot = hash & mask;
        for (usize probe = 0; probe < capacity_; ++probe) {
            const u8 state = states_[slot];
            if (state == kEmptyState) {
                return kInvalidIndex;
            }
            if (state == kOccupiedState && entries_[slot].hash == hash &&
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
                FTL_SF_DETAIL_REPORT_OVERFLOW("CONT-26",
                    "HashMap growth capacity overflow.",
                    "Переполнение ёмкости при росте HashMap.");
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
        u8* States = nullptr;
        usize Capacity = 0;
    };

    bool AllocateTables(usize newCapacity, Entry** outEntries,
                        u8** outStates) noexcept {
        if (newCapacity > kInvalidIndex / sizeof(Entry)) {
            FTL_SF_DETAIL_REPORT_OVERFLOW("CONT-27",
                "HashMap capacity overflow.",
                "Переполнение ёмкости HashMap.");
            return false;
        }
        Entry* newEntries = detail::AllocStorage<Entry>(newCapacity);
        if (newEntries == nullptr) {
            return false;
        }
        u8* newStates = detail::AllocStorage<u8>(newCapacity);
        if (newStates == nullptr) {
            detail::PoisonMemory(newEntries, newCapacity * sizeof(Entry));
            FreeArray(newEntries);
            return false;
        }
        for (usize i = 0; i < newCapacity; ++i) {
            newStates[i] = kEmptyState;
        }
        *outEntries = newEntries;
        *outStates = newStates;
        return true;
    }

    void CommitTables(Entry* newEntries, u8* newStates,
                      usize newCapacity) noexcept {
        const usize mask = newCapacity - 1;
        if (entries_ != nullptr) {
            for (usize i = 0; i < capacity_; ++i) {
                if (states_[i] != kOccupiedState) {
                    continue;
                }
                const usize hash = entries_[i].hash;
                usize slot = hash & mask;
                while (newStates[slot] == kOccupiedState) {
                    slot = (slot + 1) & mask;
                }
                ::new (ftl::Place, static_cast<void*>(newEntries + slot))
                    Entry{ftl::Move(entries_[i].key),
                          ftl::Move(entries_[i].value), hash};
                newStates[slot] = kOccupiedState;
            }
            for (usize i = 0; i < capacity_; ++i) {
                if (states_[i] == kOccupiedState) {
                    entries_[i].~Entry();
                    detail::PoisonMemory(entries_ + i, sizeof(Entry));
                }
            }
            detail::PoisonMemory(entries_, capacity_ * sizeof(Entry));
            detail::PoisonMemory(states_, capacity_ * sizeof(u8));
            FreeArray(entries_);
            FreeArray(states_);
        }
        entries_ = newEntries;
        states_ = newStates;
        capacity_ = newCapacity;
        used_ = size_;
    }

    // Allocates rehash tables without touching old entries; staging aliased
    // keys/values can happen after this succeeds and before commit.
    // Выделяет таблицы rehash без изменения старых записей; staging алиасов
    // выполняется после успеха и до commit.
    bool PrepareInsertTables(InsertPreparation& preparation) noexcept {
        preparation.Entries = nullptr;
        preparation.States = nullptr;
        preparation.Capacity = 0;
        usize target = 0;
        if (capacity_ == 0) {
            target = 8;
        } else if (size_ + 1 > LoadLimit(capacity_)) {
            if (capacity_ > kInvalidIndex / 2) {
                FTL_SF_DETAIL_REPORT_OVERFLOW("CONT-26",
                    "HashMap growth capacity overflow.",
                    "Переполнение ёмкости при росте HashMap.");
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
        if (!detail::IsPowerOfTwo(target)) {
            target = detail::NextPowerOfTwo(target, 8);
            if (target == 0) {
                FTL_SF_DETAIL_REPORT_OVERFLOW("CONT-28",
                    "HashMap rehash size overflow.",
                    "Переполнение размера rehash у HashMap.");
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
            detail::PoisonMemory(preparation.Entries,
                                 preparation.Capacity * sizeof(Entry));
            FreeArray(preparation.Entries);
        }
        if (preparation.States != nullptr) {
            detail::PoisonMemory(preparation.States, preparation.Capacity);
            FreeArray(preparation.States);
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
    usize InsertNewSlot(KArg&& key, VArg&& value, usize hash) noexcept {
        if (!EnsureInsertCapacity()) {
            return kInvalidIndex;
        }
        if (capacity_ > kInvalidIndex / sizeof(Entry)) {
            FTL_SF_DETAIL_REPORT_OVERFLOW("CONT-27",
                "HashMap capacity overflow.",
                "Переполнение ёмкости HashMap.");
            return kInvalidIndex;
        }
        const usize mask = capacity_ - 1;
        usize slot = hash & mask;
        usize firstDeleted = kInvalidIndex;
        for (usize probe = 0; probe < capacity_; ++probe) {
            const u8 state = states_[slot];
            if (state == kEmptyState) {
                const bool reusedDeleted = firstDeleted != kInvalidIndex;
                if (reusedDeleted) {
                    slot = firstDeleted;
                }
                Entry* entry = ::new (ftl::Place, static_cast<void*>(entries_ + slot))
                    Entry{ftl::Forward<KArg>(key), ftl::Forward<VArg>(value), hash};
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
                    detail::PoisonMemory(entry, sizeof(Entry));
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

    bool RehashTo(usize newCapacity) noexcept {
        if (newCapacity < 8) {
            newCapacity = 8;
        }
        if (!detail::IsPowerOfTwo(newCapacity)) {
            newCapacity = detail::NextPowerOfTwo(newCapacity, 8);
            if (newCapacity == 0) {
                FTL_SF_DETAIL_REPORT_OVERFLOW("CONT-28",
                    "HashMap rehash size overflow.",
                    "Переполнение размера rehash у HashMap.");
                return false;
            }
        }
        Entry* newEntries = nullptr;
        u8* newStates = nullptr;
        if (!AllocateTables(newCapacity, &newEntries, &newStates)) {
            return false;
        }
        CommitTables(newEntries, newStates, newCapacity);
        return true;
    }

    bool CopyFrom(const HashMap& other) noexcept {
        clear();
        if (other.size_ == 0) {
            return true;
        }
        if (!reserve(other.size_)) {
            return false;
        }
        for (usize i = 0; i < other.capacity_; ++i) {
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
            for (usize i = 0; i < capacity_; ++i) {
                if (states_[i] == kOccupiedState) {
                    entries_[i].~Entry();
                    detail::PoisonMemory(entries_ + i, sizeof(Entry));
                }
            }
            detail::PoisonMemory(entries_, capacity_ * sizeof(Entry));
            FreeArray(entries_);
        }
        if (states_ != nullptr) {
            detail::PoisonMemory(states_, capacity_);
            FreeArray(states_);
        }
        entries_ = nullptr;
        states_ = nullptr;
        capacity_ = 0;
        size_ = 0;
        used_ = 0;
    }

    Entry* entries_ = nullptr;
    u8* states_ = nullptr;
    usize capacity_ = 0;
    usize size_ = 0;
    usize used_ = 0;
    FTL_SF_DEBUG_OWNER_FIELD
};

template <typename K, typename V>
bool operator==(const HashMap<K, V>& lhs, const HashMap<K, V>& rhs) noexcept {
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
bool operator!=(const HashMap<K, V>& lhs, const HashMap<K, V>& rhs) noexcept {
    return !(lhs == rhs);
}
template <typename K, typename V>
using UnorderedMap = HashMap<K, V>;
template <typename K, typename V>
using Map = HashMap<K, V>;

template <typename K, typename V>
struct IsSfContainer<HashMap<K, V>> : ftl::TrueType {};

namespace mt {
template <typename K, typename V>
class HashMap {
public:
    SF_STATIC_REQUIRE(!ftl::IsReference<K>::value && !ftl::IsVoid<K>::value &&
                      !ftl::IsReference<V>::value && !ftl::IsVoid<V>::value,
        "CONT-22",
        "Use ftl::sf::mt::HashMap in MT code for maps shared between threads.",
        "Используй ftl::sf::mt::HashMap в многопоточном коде для общих таблиц.");

    HashMap() noexcept {
#ifndef NDEBUG
        data_.DebugDetachOwner();
#endif
    }

    HashMap(const HashMap&) = delete;
    HashMap& operator=(const HashMap&) = delete;
    HashMap(HashMap&&) = delete;
    HashMap& operator=(HashMap&&) = delete;

    bool insert(const K& key, const V& value) noexcept {
        FTL_SF_DEBUG_BYPASS();
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(mutex_);
        const bool ok = data_.insert(key, value);
        CheckInvariant();
        return ok;
    }

    bool try_insert(const K& key, const V& value) noexcept {
        FTL_SF_DEBUG_BYPASS();
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(mutex_);
        const bool ok = data_.try_insert(key, value);
        CheckInvariant();
        return ok;
    }

    bool contains(const K& key) const noexcept {
        FTL_SF_DEBUG_BYPASS();
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(mutex_);
        return data_.contains(key);
    }

    bool erase(const K& key) noexcept {
        FTL_SF_DEBUG_BYPASS();
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(mutex_);
        const bool ok = data_.erase(key);
        CheckInvariant();
        return ok;
    }

    void clear() noexcept {
        FTL_SF_DEBUG_BYPASS();
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(mutex_);
        data_.clear();
        CheckInvariant();
    }

    bool reserve(usize count) noexcept {
        FTL_SF_DEBUG_BYPASS();
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(mutex_);
        return data_.reserve(count);
    }

    usize size() const noexcept {
        FTL_SF_DEBUG_BYPASS();
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(mutex_);
        return data_.size();
    }

    bool empty() const noexcept {
        FTL_SF_DEBUG_BYPASS();
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(mutex_);
        return data_.empty();
    }

    template <typename Fn>
    decltype(auto) WithLock(Fn&& fn) noexcept {
        FTL_SF_DEBUG_BYPASS();
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(mutex_);
        return ftl::Forward<Fn>(fn)(data_);
    }

    template <typename Fn>
    decltype(auto) WithLock(Fn&& fn) const noexcept {
        FTL_SF_DEBUG_BYPASS();
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(mutex_);
        return ftl::Forward<Fn>(fn)(data_);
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
        FTL_SF_DEBUG_BYPASS();
        if (!mutex_.try_lock()) {
            return false;
        }
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(mutex_,
                                                    ::ftl::mt::adopt_lock);
        ftl::Forward<Fn>(fn)(data_);
        return true;
    }

    ::ftl::sf::HashMap<K, V> Snapshot() const noexcept {
        FTL_SF_DEBUG_BYPASS();
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(mutex_);
        CheckInvariant();
        ::ftl::sf::HashMap<K, V> snapshot = data_;
#ifndef NDEBUG
        snapshot.DebugDetachOwner();
#endif
        return snapshot;
    }

private:
    void CheckInvariant() const noexcept {
        if constexpr (::ftl::sf::kConcurrentChecks && ::ftl::sf::kInvariantChecks) {
            if (!data_.Validate()) {
                ::ftl::sf::contract::HandleFailure(
                    ::ftl::sf::contract::MakeFailure(
                        FTL_CONTRACT_FILE, FTL_CONTRACT_LINE,
                        FTL_CONTRACT_COLUMN,
                        ::ftl::sf::contract::Kind::Invariant, "CONT-MT-102",
                        "data_.Validate()",
                        "ftl::sf::mt::HashMap invariant check failed; container metadata is corrupted.",
                        "Проверка инвариантов ftl::sf::mt::HashMap не прошла; метаданные контейнера повреждены.",
                        "Run with Hard safety level and sanitizers; check for concurrent direct access.",
                        "Запусти с уровнем Hard и санитайзерами; проверь прямой доступ из потоков."));
            }
        }
    }
    mutable ::ftl::mt::Mutex mutex_;
    ::ftl::sf::HashMap<K, V> data_;
};
} // namespace mt

template <typename K, typename V>
struct IsThreadSafeContainer<mt::HashMap<K, V>> : ftl::TrueType {};
template <typename K, typename V>
struct IsMtSafeContainer<mt::HashMap<K, V>> : ftl::TrueType {};

template <typename K, typename V>
using hashMap = HashMap<K, V>;
namespace mt {
template <typename K, typename V>
using hashMap = HashMap<K, V>;
}

} // namespace ftl::sf
