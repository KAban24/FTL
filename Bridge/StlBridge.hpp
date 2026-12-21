#pragma once

// Opt-in STL interoperability bridge. This header is intentionally excluded
// from the core/SF library and from the no-STL audit: it includes standard
// library headers only at the application/test boundary. Core headers and
// ftl.hpp/ftl_sf.hpp never include it.

#include "core/array.hpp"
#include "core/deque.hpp"
#include "core/hash_map.hpp"
#include "core/list.hpp"
#include "core/optional.hpp"
#include "core/span.hpp"
#include "core/string.hpp"
#include "core/vector.hpp"

#include <array>
#include <cstddef>
#include <deque>
#include <list>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ftl::bridge {

inline ftl::string toFtl(std::string_view value) {
    return ftl::string(value.data(), value.size());
}

inline ftl::string toFtl(const std::string& value) {
    return ftl::string(value.data(), value.size());
}

inline ftl::string toFtl(const char* value) {
    return value != nullptr ? ftl::string(value) : ftl::string();
}

inline std::string toStl(const ftl::string& value) {
    return std::string(value.data(), value.size());
}

inline std::string toStl(ftl::string&& value) {
    return std::string(value.data(), value.size());
}

inline ftl::string moveToFtl(std::string&& value) {
    ftl::string result(value.data(), value.size());
    if (result.size() == value.size()) {
        value.clear();
    }
    return result;
}

inline std::string moveToStl(ftl::string&& value) {
    std::string result(value.data(), value.size());
    if (result.size() == value.size()) {
        value.clear();
    }
    return result;
}

template <typename T>
inline ftl::vector<T> toFtl(const std::vector<T>& source) {
    ftl::vector<T> result;
    if (!source.empty() && !result.reserve(source.size())) {
        return result;
    }
    for (const T& item : source) {
        if (!result.push_back(item)) {
            break;
        }
    }
    return result;
}

template <typename T>
inline ftl::vector<T> moveToFtl(std::vector<T>&& source) {
    ftl::vector<T> result;
    if (source.empty()) {
        return result;
    }
    if (!result.reserve(source.size())) {
        return result;
    }
    for (T& item : source) {
        if (!result.push_back(std::move(item))) {
            return result;
        }
    }
    if (result.size() == source.size()) {
        source.clear();
    }
    return result;
}

template <typename T>
inline std::vector<T> toStl(const ftl::vector<T>& source) {
    std::vector<T> result;
    result.reserve(source.size());
    for (const T& item : source) {
        result.push_back(item);
    }
    return result;
}

template <typename T>
inline std::vector<T> moveToStl(ftl::vector<T>&& source) {
    std::vector<T> result;
    result.reserve(source.size());
    for (ftl::Size i = 0; i < source.size(); ++i) {
        result.push_back(std::move(source[i]));
    }
    if (result.size() == source.size()) {
        source.clear();
    }
    return result;
}

template <typename T, ftl::Size N>
inline ftl::array<T, N> toFtl(const std::array<T, N>& source) {
    static_assert(N > 0, "ftl::array requires a non-zero size");
    ftl::array<T, N> result;
    for (ftl::Size i = 0; i < N; ++i) {
        result[i] = source[i];
    }
    return result;
}

template <typename T, std::size_t N>
inline ftl::array<T, static_cast<ftl::Size>(N)> toFtl(const T (&source)[N]) {
    static_assert(N > 0, "C array must not be empty");
    ftl::array<T, static_cast<ftl::Size>(N)> result;
    for (std::size_t i = 0; i < N; ++i) {
        result[i] = source[i];
    }
    return result;
}

template <typename T, ftl::Size N>
inline std::array<T, static_cast<std::size_t>(N)> toStl(
    const ftl::array<T, N>& source) {
    std::array<T, static_cast<std::size_t>(N)> result{};
    for (std::size_t i = 0; i < static_cast<std::size_t>(N); ++i) {
        result[i] = source[i];
    }
    return result;
}

inline ftl::vector<ftl::string> toFtl(const std::vector<std::string>& source) {
    ftl::vector<ftl::string> result;
    if (!source.empty() && !result.reserve(source.size())) {
        return result;
    }
    for (const std::string& item : source) {
        if (!result.push_back(toFtl(item))) {
            break;
        }
    }
    return result;
}

inline std::vector<std::string> toStl(const ftl::vector<ftl::string>& source) {
    std::vector<std::string> result;
    result.reserve(source.size());
    for (const ftl::string& item : source) {
        result.push_back(toStl(item));
    }
    return result;
}

template <typename T>
inline ftl::deque<T> toFtl(const std::deque<T>& source) {
    ftl::deque<T> result;
    (void)result.reserve(source.size());
    for (const T& item : source) {
        if (!result.push_back(item)) {
            break;
        }
    }
    return result;
}

template <typename T>
inline std::deque<T> toStl(const ftl::deque<T>& source) {
    std::deque<T> result;
    for (ftl::Size i = 0; i < source.size(); ++i) {
        result.push_back(source[i]);
    }
    return result;
}

template <typename T>
inline ftl::list<T> toFtl(const std::list<T>& source) {
    ftl::list<T> result;
    for (const T& item : source) {
        if (!result.push_back(item)) {
            break;
        }
    }
    return result;
}

template <typename T>
inline std::list<T> toStl(const ftl::list<T>& source) {
    std::list<T> result;
    for (const T& item : source) {
        result.push_back(item);
    }
    return result;
}

template <typename T>
inline ftl::optional<T> toFtl(const std::optional<T>& source) {
    ftl::optional<T> result;
    if (source.has_value()) {
        (void)result.emplace(*source);
    }
    return result;
}

template <typename T>
inline std::optional<T> toStl(const ftl::optional<T>& source) {
    std::optional<T> result;
    if (source.has_value()) {
        result.emplace(*source.get());
    }
    return result;
}

template <typename V>
inline ftl::hashMap<ftl::string, V> toFtlMap(
    const std::map<std::string, V>& source) {
    ftl::hashMap<ftl::string, V> result;
    (void)result.reserve(source.size());
    for (const auto& entry : source) {
        if (!result.insert(toFtl(entry.first), entry.second)) {
            break;
        }
    }
    return result;
}

template <typename V>
inline ftl::hashMap<ftl::string, V> toFtlMap(
    const std::unordered_map<std::string, V>& source) {
    ftl::hashMap<ftl::string, V> result;
    (void)result.reserve(source.size());
    for (const auto& entry : source) {
        if (!result.insert(toFtl(entry.first), entry.second)) {
            break;
        }
    }
    return result;
}

template <typename K, typename V>
inline ftl::hashMap<K, V> toFtlMap(const std::map<K, V>& source) {
    ftl::hashMap<K, V> result;
    (void)result.reserve(source.size());
    for (const auto& entry : source) {
        if (!result.insert(entry.first, entry.second)) {
            break;
        }
    }
    return result;
}

template <typename K, typename V>
inline ftl::hashMap<K, V> toFtlMap(const std::unordered_map<K, V>& source) {
    ftl::hashMap<K, V> result;
    (void)result.reserve(source.size());
    for (const auto& entry : source) {
        if (!result.insert(entry.first, entry.second)) {
            break;
        }
    }
    return result;
}

template <typename K, typename V>
inline std::unordered_map<K, V> toStlMap(const ftl::hashMap<K, V>& source) {
    std::unordered_map<K, V> result;
    result.reserve(source.size());
    for (auto it = source.begin(); it != source.end(); ++it) {
        result.emplace(it->key, it->value);
    }
    return result;
}

template <typename V>
inline std::unordered_map<std::string, V> toStlMap(
    const ftl::hashMap<ftl::string, V>& source) {
    std::unordered_map<std::string, V> result;
    result.reserve(source.size());
    for (auto it = source.begin(); it != source.end(); ++it) {
        result.emplace(toStl(it->key), it->value);
    }
    return result;
}

template <typename Map, typename K, typename V>
inline Map toStlMapAs(const ftl::hashMap<K, V>& source) {
    Map result;
    for (auto it = source.begin(); it != source.end(); ++it) {
        result.emplace(it->key, it->value);
    }
    return result;
}

template <typename Map, typename V>
inline Map toStlMapAs(const ftl::hashMap<ftl::string, V>& source) {
    Map result;
    for (auto it = source.begin(); it != source.end(); ++it) {
        result.emplace(toStl(it->key), it->value);
    }
    return result;
}

template <typename T>
inline ftl::span<const T> viewFtl(const std::vector<T>& source) noexcept {
    return ftl::span<const T>(source.data(), source.size());
}

template <typename T, ftl::Size N>
inline ftl::span<const T> viewFtl(const std::array<T, N>& source) noexcept {
    return ftl::span<const T>(source.data(), static_cast<ftl::Size>(N));
}

template <typename T>
inline ftl::span<const T> viewFtl(const std::span<T>& source) noexcept {
    return ftl::span<const T>(source.data(), source.size());
}

template <typename T>
inline ftl::span<const T> viewFtl(const ftl::span<T>& source) noexcept {
    return ftl::span<const T>(source.data(), source.size());
}

inline ftl::span<const char> viewFtl(std::string_view source) noexcept {
    return ftl::span<const char>(source.data(), source.size());
}

inline ftl::span<const char> viewFtl(const std::string& source) noexcept {
    return ftl::span<const char>(source.data(), source.size());
}

template <typename T>
inline std::span<const T> viewStl(const ftl::vector<T>& source) noexcept {
    return std::span<const T>(source.data(), source.size());
}

template <typename T, ftl::Size N>
inline std::span<const T> viewStl(const ftl::array<T, N>& source) noexcept {
    return std::span<const T>(source.data(), static_cast<std::size_t>(N));
}

template <typename T>
inline std::span<const T> viewStl(const ftl::span<T>& source) noexcept {
    return std::span<const T>(source.data(), source.size());
}

inline std::string_view viewStl(const ftl::string& source) noexcept {
    return std::string_view(source.data(), source.size());
}

template <typename T>
inline std::span<T> mutableViewStl(ftl::vector<T>& source) noexcept {
    return std::span<T>(source.data(), source.size());
}

template <typename T>
inline ftl::span<T> mutableViewFtl(std::vector<T>& source) noexcept {
    return ftl::span<T>(source.data(), source.size());
}

inline std::span<const char> viewStl(std::string_view source) noexcept {
    return std::span<const char>(source.data(), source.size());
}

} // namespace ftl::bridge
