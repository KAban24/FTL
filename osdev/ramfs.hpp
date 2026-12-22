#pragma once

// Experimental freestanding fixed-table in-memory filesystem (ramFs).
// Zero heap allocations, zero syscalls, zero CRT.

#include "../types.hpp"

namespace ftl::osdev {

template <Size MaxFiles = 32, Size MaxFileSize = 1024, Size MaxNameLen = 32>
class ramFs {
public:
    static_assert(MaxFiles > 0 && MaxFileSize > 0 && MaxNameLen > 1,
                  "ramFs template bounds must be positive");

    constexpr ramFs() noexcept = default;

    void clear() noexcept {
        for (Size i = 0; i < MaxFiles; ++i) {
            files_[i].used = false;
            files_[i].size = 0;
            files_[i].name[0] = '\0';
        }
        count_ = 0;
    }

    bool create(const char* name) noexcept {
        if (!validName(name) || findIndex(name) != kInvalid) {
            return false;
        }
        for (Size i = 0; i < MaxFiles; ++i) {
            if (!files_[i].used) {
                copyName(files_[i].name, name);
                files_[i].size = 0;
                files_[i].used = true;
                ++count_;
                return true;
            }
        }
        return false;
    }

    bool write(const char* name, const void* data, Size bytes) noexcept {
        if (bytes > MaxFileSize || (data == nullptr && bytes > 0)) {
            return false;
        }
        Size idx = findIndex(name);
        if (idx == kInvalid) {
            if (!create(name)) {
                return false;
            }
            idx = findIndex(name);
        }
        const Byte* src = static_cast<const Byte*>(data);
        for (Size i = 0; i < bytes; ++i) {
            files_[idx].data[i] = src[i];
        }
        files_[idx].size = bytes;
        return true;
    }

    bool append(const char* name, const void* data, Size bytes) noexcept {
        if (data == nullptr && bytes > 0) {
            return false;
        }
        const Size idx = findIndex(name);
        if (idx == kInvalid) {
            return false;
        }
        if (bytes > MaxFileSize - files_[idx].size) {
            return false;
        }
        const Byte* src = static_cast<const Byte*>(data);
        const Size base = files_[idx].size;
        for (Size i = 0; i < bytes; ++i) {
            files_[idx].data[base + i] = src[i];
        }
        files_[idx].size += bytes;
        return true;
    }

    Size read(const char* name, void* out, Size maxBytes,
              Size offset = 0) const noexcept {
        const Size idx = findIndex(name);
        if (idx == kInvalid || (out == nullptr && maxBytes > 0)) {
            return 0;
        }
        if (offset >= MaxFileSize || offset >= files_[idx].size) {
            return 0;
        }
        const Size clampedSize =
            files_[idx].size <= MaxFileSize ? files_[idx].size : MaxFileSize;
        const Size avail = clampedSize - offset;
        const Size take = maxBytes < avail ? maxBytes : avail;
        Byte* dst = static_cast<Byte*>(out);
        for (Size i = 0; i < take; ++i) {
            dst[i] = files_[idx].data[offset + i];
        }
        return take;
    }

    bool remove(const char* name) noexcept {
        const Size idx = findIndex(name);
        if (idx == kInvalid) {
            return false;
        }
        files_[idx].used = false;
        files_[idx].size = 0;
        files_[idx].name[0] = '\0';
        if (count_ > 0) {
            --count_;
        }
        return true;
    }

    bool exists(const char* name) const noexcept {
        return findIndex(name) != kInvalid;
    }

    Size sizeOf(const char* name) const noexcept {
        const Size idx = findIndex(name);
        return idx == kInvalid ? 0 : files_[idx].size;
    }

    const char* nameAt(Size index) const noexcept {
        Size seen = 0;
        for (Size i = 0; i < MaxFiles; ++i) {
            if (!files_[i].used) {
                continue;
            }
            if (seen == index) {
                return files_[i].name;
            }
            ++seen;
        }
        return nullptr;
    }

    Size count() const noexcept { return count_; }
    static constexpr Size capacity() noexcept { return MaxFiles; }
    static constexpr Size maxFileSize() noexcept { return MaxFileSize; }

private:
    static constexpr Size kInvalid = static_cast<Size>(-1);

    struct entry {
        char name[MaxNameLen]{};
        Byte data[MaxFileSize]{};
        Size size = 0;
        bool used = false;
    };

    static bool validName(const char* name) noexcept {
        if (name == nullptr || name[0] == '\0') {
            return false;
        }
        for (Size i = 0; i < MaxNameLen; ++i) {
            if (name[i] == '\0') {
                return true;
            }
        }
        return false;
    }

    static bool namesEqual(const char* a, const char* b) noexcept {
        for (Size i = 0; i < MaxNameLen; ++i) {
            if (a[i] != b[i]) {
                return false;
            }
            if (a[i] == '\0') {
                return true;
            }
        }
        return false;
    }

    static void copyName(char* dst, const char* src) noexcept {
        Size i = 0;
        for (; i + 1 < MaxNameLen && src[i] != '\0'; ++i) {
            dst[i] = src[i];
        }
        dst[i] = '\0';
    }

    Size findIndex(const char* name) const noexcept {
        if (!validName(name)) {
            return kInvalid;
        }
        for (Size i = 0; i < MaxFiles; ++i) {
            if (files_[i].used && namesEqual(files_[i].name, name)) {
                return i;
            }
        }
        return kInvalid;
    }

    entry files_[MaxFiles]{};
    Size count_ = 0;
};

} // namespace ftl::osdev
