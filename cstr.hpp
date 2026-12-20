#pragma once

// Fixed C-string and memory helpers without standard string headers.
// Строковые и побайтовые функции без стандартных строковых заголовков.

#include "memory.hpp"
#include "types.hpp"

namespace ftl::cstr {

inline Size Len(const char* text) noexcept {
    if (text == nullptr) {
        return 0;
    }
    Size length = 0;
    while (text[length] != '\0') {
        ++length;
    }
    return length;
}

inline int Cmp(const char* lhs, const char* rhs) noexcept {
    if (lhs == rhs) {
        return 0;
    }
    if (lhs == nullptr) {
        return -1;
    }
    if (rhs == nullptr) {
        return 1;
    }
    while (*lhs != '\0' && *lhs == *rhs) {
        ++lhs;
        ++rhs;
    }
    const unsigned char left = static_cast<unsigned char>(*lhs);
    const unsigned char right = static_cast<unsigned char>(*rhs);
    if (left == right) {
        return 0;
    }
    return left < right ? -1 : 1;
}

inline int CompareN(const char* lhs, const char* rhs, Size count) noexcept {
    for (Size i = 0; i < count; ++i) {
        const unsigned char left = static_cast<unsigned char>(lhs[i]);
        const unsigned char right = static_cast<unsigned char>(rhs[i]);
        if (left != right) {
            return left < right ? -1 : 1;
        }
        if (left == 0) {
            return 0;
        }
    }
    return 0;
}

inline const char* FindStr(const char* haystack, const char* needle) noexcept {
    if (haystack == nullptr || needle == nullptr) {
        return nullptr;
    }
    if (*needle == '\0') {
        return haystack;
    }
    for (const char* cursor = haystack; *cursor != '\0'; ++cursor) {
        const char* left = cursor;
        const char* right = needle;
        while (*left != '\0' && *right != '\0' && *left == *right) {
            ++left;
            ++right;
        }
        if (*right == '\0') {
            return cursor;
        }
    }
    return nullptr;
}

inline const char* FindChar(const char* text, char value) noexcept {
    if (text == nullptr) {
        return nullptr;
    }
    for (const char* cursor = text; *cursor != '\0'; ++cursor) {
        if (*cursor == value) {
            return cursor;
        }
    }
    if (value == '\0') {
        return text + Len(text);
    }
    return nullptr;
}

inline void Copy(char* destination, const char* source) noexcept {
    if (destination == nullptr || source == nullptr) {
        return;
    }
    const Size length = Len(source);
    ftl::mem::Copy(destination, source, length + 1);
}

inline Size WLen(const wchar_t* text) noexcept {
    if (text == nullptr) {
        return 0;
    }
    Size length = 0;
    while (text[length] != 0) {
        ++length;
    }
    return length;
}

} // namespace ftl::cstr
