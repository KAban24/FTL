#pragma once

// HashSet<K> and Set/UnorderedSet aliases.
// HashSet<K> и псевдонимы Set/UnorderedSet.

#include "map.hpp"

namespace ftl::sf {
template <typename K>
class HashSet {
public:
    SF_STATIC_REQUIRE(!ftl::IsReference<K>::value && !ftl::IsVoid<K>::value,
        "CONT-41",
        "HashSet key type must be an object type (no references/void).",
        "Тип ключа HashSet должен быть объектным (не ссылка и не void).");

    class ConstIterator {
    public:
        using MapIterator = typename HashMap<K, u8>::ConstIterator;

        ConstIterator() noexcept = default;
        explicit ConstIterator(MapIterator iterator) noexcept
            : iterator_(iterator) {}

        const K& operator*() const noexcept { return iterator_->key; }
        const K* operator->() const noexcept { return &iterator_->key; }

        ConstIterator& operator++() noexcept {
            ++iterator_;
            return *this;
        }

        bool operator==(const ConstIterator& other) const noexcept {
            return iterator_ == other.iterator_;
        }

        bool operator!=(const ConstIterator& other) const noexcept {
            return !(*this == other);
        }

    private:
        MapIterator iterator_;
    };

    using Iterator = ConstIterator;
    using KeyType = K;
    using SizeType = usize;

    HashSet() noexcept = default;
    HashSet(const HashSet&) noexcept = default;
    HashSet(HashSet&&) noexcept = default;
    HashSet& operator=(const HashSet&) noexcept = default;
    HashSet& operator=(HashSet&&) noexcept = default;
    ~HashSet() noexcept = default;

    usize size() const noexcept { return map_.size(); }
    usize capacity() const noexcept { return map_.capacity(); }
    bool empty() const noexcept { return map_.empty(); }

    bool insert(const K& key) noexcept {
        return map_.try_insert(key, static_cast<u8>(0));
    }

    template <typename KArg,
              typename ftl::EnableIf<
                  !ftl::IsLValueReference<KArg&&>::value &&
                  ftl::IsConstructible<K, KArg&&>::value, int>::type = 0>
    bool insert(KArg&& key) noexcept {
        return map_.try_insert(ftl::Forward<KArg>(key), static_cast<u8>(0));
    }

    bool try_insert(const K& key) noexcept {
        return map_.try_insert(key, static_cast<u8>(0));
    }

    const K* find(const K& key) const noexcept {
        const typename HashMap<K, u8>::Entry* entry = map_.find_entry(key);
        return entry == nullptr ? nullptr : &entry->key;
    }

    bool contains(const K& key) const noexcept { return map_.contains(key); }
    bool erase(const K& key) noexcept { return map_.erase(key); }

    void clear() noexcept { map_.clear(); }
    bool reserve(usize count) noexcept { return map_.reserve(count); }
    bool rehash(usize buckets) noexcept { return map_.rehash(buckets); }

    ConstIterator begin() const noexcept {
        return ConstIterator(map_.begin());
    }

    ConstIterator end() const noexcept {
        return ConstIterator(map_.end());
    }

    void swap(HashSet& other) noexcept { map_.swap(other.map_); }

private:
    HashMap<K, u8> map_;
};
template <typename K>
using UnorderedSet = HashSet<K>;
template <typename K>
using Set = HashSet<K>;

template <typename K>
struct IsSfContainer<HashSet<K>> : ftl::TrueType {};

} // namespace ftl::sf
