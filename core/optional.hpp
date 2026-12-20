#pragma once

// Release core optional value without exceptions.
// Базовое опциональное значение без исключений.

#include "../types.hpp"
#include "../traits.hpp"
#include "../utility.hpp"
#include "../placement.hpp"

namespace ftl {

namespace optional_detail {

template <typename Arg>
inline constexpr bool IsScalarEmplaceArgumentV =
    !ftl::IsLValueReferenceV<Arg> &&
    (ftl::IsArithmeticV<ftl::RemoveCvT<ftl::RemoveReferenceT<Arg>>> ||
     ftl::IsEnumV<ftl::RemoveCvT<ftl::RemoveReferenceT<Arg>>>);

} // namespace optional_detail

template <typename T>
class optional {
public:
    static_assert(!ftl::IsReference<T>::value && !ftl::IsVoid<T>::value,
                  "optional value type must be an object type");

    using ValueType = T;

    optional() noexcept : has_(false) {}
    optional(const T& value) noexcept : has_(false) { (void)emplace(value); }
    optional(T&& value) noexcept : has_(false) {
        (void)emplace(ftl::Move(value));
    }

    optional(const optional& other) noexcept : has_(false) {
        other.DebugTouch("copy");
        if (other.has_) {
            (void)emplace(*other.get());
        }
    }

    optional(optional&& other) noexcept : has_(false) {
        if (other.has_) {
            (void)emplace(ftl::Move(*other.Ptr()));
        }
        FTL_CORE_DEBUG_TAKE(other);
    }

    ~optional() noexcept {
        DebugTouch("destroy");
        reset();
    }

    optional& operator=(const optional& other) noexcept {
        DebugTouch("copy assign");
        if (this == &other) {
            return *this;
        }
        other.DebugTouch("copy assign");
        if (other.has_) {
            if (has_) {
                *Ptr() = *other.Ptr();
            } else {
                (void)emplace(*other.Ptr());
            }
        } else {
            reset();
        }
        return *this;
    }

    optional& operator=(optional&& other) noexcept {
        DebugTouch("move assign");
        if (this == &other) {
            return *this;
        }
        if (other.has_) {
            if (has_) {
                *Ptr() = ftl::Move(*other.Ptr());
            } else {
                (void)emplace(ftl::Move(*other.Ptr()));
            }
        } else {
            reset();
        }
        FTL_CORE_DEBUG_TAKE(other);
        FTL_CORE_DEBUG_CLAIM();
        return *this;
    }

    optional& operator=(const T& value) noexcept {
        DebugTouch("assign value");
        if (has_) {
            *Ptr() = value;
        } else {
            (void)emplace(value);
        }
        return *this;
    }

    optional& operator=(T&& value) noexcept {
        DebugTouch("assign value");
        if (has_) {
            *Ptr() = ftl::Move(value);
        } else {
            (void)emplace(ftl::Move(value));
        }
        return *this;
    }

#ifndef NDEBUG
    void DebugDetachOwner() noexcept { FTL_CORE_DEBUG_FORGET(); }
#endif

    bool has_value() const noexcept { DebugTouch("has_value"); return has_; }
    explicit operator bool() const noexcept { DebugTouch("bool"); return has_; }

    T* get() noexcept {
        DebugTouch("get");
        return has_ ? Ptr() : nullptr;
    }
    const T* get() const noexcept {
        DebugTouch("get");
        return has_ ? Ptr() : nullptr;
    }

    T* operator->() noexcept {
        DebugTouch("operator->");
        return Ptr();
    }
    const T* operator->() const noexcept {
        DebugTouch("operator->");
        return Ptr();
    }

    T& operator*() noexcept {
        DebugTouch("operator*");
        return *Ptr();
    }
    const T& operator*() const noexcept {
        DebugTouch("operator*");
        return *Ptr();
    }

    T& value() noexcept {
        DebugTouch("value");
        return *Ptr();
    }
    const T& value() const noexcept {
        DebugTouch("value");
        return *Ptr();
    }

    // For movable T the new value is staged before reset, so aliases stay valid.
    // For immovable T, self-aliasing or non-scalar re-emplace on a non-empty
    // optional is rejected without modification; call reset() first.
    // Для movable T значение строится до reset, поэтому алиасы валидны.
    // Для immovable T небезопасный emplace в непустой optional отклоняется
    // без изменений; сначала вызови reset().
    template <typename... Args>
    T& emplace(Args&&... args) noexcept {
        DebugTouch("emplace");
        if constexpr (ftl::IsMoveConstructibleV<T>) {
            alignas(T) unsigned char stagedStorage[sizeof(T)];
            T* staged = ::new (ftl::Place, static_cast<void*>(stagedStorage))
                T(ftl::Forward<Args>(args)...);
            reset();
            T* pointer = ::new (ftl::Place, static_cast<void*>(storage_))
                T(ftl::Move(*staged));
            staged->~T();
            has_ = true;
            return *pointer;
        } else {
            constexpr bool kScalarArguments =
                (optional_detail::IsScalarEmplaceArgumentV<Args> && ...);
            bool rejected = false;
            if (has_) {
                if constexpr (!kScalarArguments) {
                    rejected = true;
                } else {
                    rejected = (ArgumentAliasesStorage(args) || ...);
                }
            }
            if (rejected) {
                return *Ptr();
            }
            reset();
            T* pointer = ::new (ftl::Place, static_cast<void*>(storage_))
                T(ftl::Forward<Args>(args)...);
            has_ = true;
            return *pointer;
        }
    }

    void reset() noexcept {
        DebugTouch("reset");
        if (has_) {
            Ptr()->~T();
            has_ = false;
        }
    }

    void swap(optional& other) noexcept {
        DebugTouch("swap");
        other.DebugTouch("swap");
        if (this == &other) {
            return;
        }
        if (has_ && other.has_) {
            T temporary(ftl::Move(*Ptr()));
            *Ptr() = ftl::Move(*other.Ptr());
            *other.Ptr() = ftl::Move(temporary);
        } else if (has_) {
            (void)other.emplace(ftl::Move(*Ptr()));
            reset();
        } else if (other.has_) {
            (void)emplace(ftl::Move(*other.Ptr()));
            other.reset();
        }
        FTL_CORE_DEBUG_SWAP(other);
    }

private:
    void DebugTouch(const char* operation) const noexcept {
        FTL_CORE_DEBUG_TOUCH(Optional, operation);
    }

    template <typename Arg>
    bool ArgumentAliasesStorage(const Arg& argument) const noexcept {
        const UintPtr begin = reinterpret_cast<UintPtr>(storage_);
        const UintPtr end = begin + sizeof(T);
        const UintPtr address = reinterpret_cast<UintPtr>(&argument);
        return address >= begin && address < end;
    }

    T* Ptr() noexcept {
        return ftl::Launder(static_cast<T*>(static_cast<void*>(storage_)));
    }

    const T* Ptr() const noexcept {
        return ftl::Launder(
            static_cast<const T*>(static_cast<const void*>(storage_)));
    }

    alignas(T) unsigned char storage_[sizeof(T)];
    bool has_;
    FTL_CORE_DEBUG_OWNER_FIELD
};

template <typename T>
bool operator==(const optional<T>& lhs, const optional<T>& rhs) noexcept {
    if (lhs.has_value() != rhs.has_value()) {
        return false;
    }
    if (!lhs.has_value()) {
        return true;
    }
    return *lhs == *rhs;
}

template <typename T>
bool operator!=(const optional<T>& lhs, const optional<T>& rhs) noexcept {
    return !(lhs == rhs);
}

} // namespace ftl
