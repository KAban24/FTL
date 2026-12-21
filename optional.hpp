#pragma once

// Optional<T> no-exception optional value.
// Optional<T> опциональное значение без исключений.

#include "container_base.hpp"
#include "checks.hpp"
#include "config.hpp"
#include "diagnostics.hpp"
#include "types.hpp"

#include "placement.hpp"
#include "utility.hpp"

namespace ftl::sf {
namespace optional_detail {

template <typename Arg>
inline constexpr bool IsScalarEmplaceArgumentV =
    !ftl::IsLValueReferenceV<Arg> &&
    (ftl::IsArithmeticV<ftl::RemoveCvT<ftl::RemoveReferenceT<Arg>>> ||
     ftl::IsEnumV<ftl::RemoveCvT<ftl::RemoveReferenceT<Arg>>>);

} // namespace optional_detail

template <typename T>
class Optional {
public:
    SF_STATIC_REQUIRE(!ftl::IsReference<T>::value && !ftl::IsVoid<T>::value,
        "CONT-37",
        "Optional value type must be an object type (no references/void).",
        "Тип значения Optional должен быть объектным (не ссылка и не void).");

    using ValueType = T;

    Optional() noexcept : has_(false) {}
    Optional(const T& value) noexcept : has_(false) { (void)emplace(value); }
    Optional(T&& value) noexcept : has_(false) { (void)emplace(ftl::Move(value)); }

    Optional(const Optional& other) noexcept : has_(false) {
        other.DebugTouch("copy");
        if (other.has_) {
            (void)emplace(*other.get());
        }
    }

    Optional(Optional&& other) noexcept : has_(false) {
        if (other.has_) {
            (void)emplace(ftl::Move(*other.Ptr()));
        }
        FTL_SF_DEBUG_TAKE(other);
    }

    ~Optional() noexcept {
        DebugTouch("destroy");
        reset();
    }

    Optional& operator=(const Optional& other) noexcept {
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

    Optional& operator=(Optional&& other) noexcept {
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
        FTL_SF_DEBUG_TAKE(other);
        FTL_SF_DEBUG_CLAIM();
        return *this;
    }

    Optional& operator=(const T& value) noexcept {
        DebugTouch("assign value");
        if (has_) {
            *Ptr() = value;
        } else {
            (void)emplace(value);
        }
        return *this;
    }

    Optional& operator=(T&& value) noexcept {
        DebugTouch("assign value");
        if (has_) {
            *Ptr() = ftl::Move(value);
        } else {
            (void)emplace(ftl::Move(value));
        }
        return *this;
    }

#ifndef NDEBUG
    void DebugDetachOwner() noexcept { FTL_SF_DEBUG_FORGET(); }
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
        if constexpr (kBoundsChecks) {
            if (!has_) {
                FTL_SF_DETAIL_BOUNDS_FAILURE("CONT-38",
                    "Optional is empty (operator->).", "Optional пуст (operator->).");
                return &detail::OutOfBoundsSink<T>();
            }
        }
        return Ptr();
    }

    const T* operator->() const noexcept {
        DebugTouch("operator->");
        if constexpr (kBoundsChecks) {
            if (!has_) {
                FTL_SF_DETAIL_BOUNDS_FAILURE("CONT-38R",
                    "Optional is empty (operator->).", "Optional пуст (operator->).");
                return &detail::OutOfBoundsConstSink<T>();
            }
        }
        return Ptr();
    }

    T& operator*() noexcept {
        DebugTouch("operator*");
        if constexpr (kBoundsChecks) {
            if (!has_) {
                FTL_SF_DETAIL_BOUNDS_FAILURE("CONT-39",
                    "Optional is empty (operator*).", "Optional пуст (operator*).");
                return detail::OutOfBoundsSink<T>();
            }
        }
        return *Ptr();
    }

    const T& operator*() const noexcept {
        DebugTouch("operator*");
        if constexpr (kBoundsChecks) {
            if (!has_) {
                FTL_SF_DETAIL_BOUNDS_FAILURE("CONT-39R",
                    "Optional is empty (operator*).", "Optional пуст (operator*).");
                return detail::OutOfBoundsConstSink<T>();
            }
        }
        return *Ptr();
    }

    T& value() noexcept {
        DebugTouch("value");
        if constexpr (kBoundsChecks) {
            if (!has_) {
                FTL_SF_DETAIL_BOUNDS_FAILURE("CONT-39",
                    "Optional is empty (value).", "Optional пуст (value).");
                return detail::OutOfBoundsSink<T>();
            }
        }
        return *Ptr();
    }

    const T& value() const noexcept {
        DebugTouch("value");
        if constexpr (kBoundsChecks) {
            if (!has_) {
                FTL_SF_DETAIL_BOUNDS_FAILURE("CONT-39R",
                    "Optional is empty (value).", "Optional пуст (value).");
                return detail::OutOfBoundsConstSink<T>();
            }
        }
        return *Ptr();
    }

    template <typename... Args>
    T& emplace(Args&&... args) noexcept {
        DebugTouch("emplace");
        if constexpr (ftl::IsMoveConstructibleV<T>) {
            // Materialize before reset so pointer/iterator aliases (including
            // c_str()/data() into owned heap storage) stay valid.
            // Создаём значение до reset(), чтобы алиасы-указатели/итераторы
            // (включая c_str()/data() во владеемом heap) оставались валидны.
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
                    // Conservative rule for non-empty immovable T: non-scalar
                    // args may reference owned heap; refuse before reset().
                    // Консервативно: для непустого immovable T не-скалярные
                    // аргументы могут ссылаться на owned heap; отказ до reset().
                    rejected = true;
                } else {
                    rejected = (ArgumentAliasesStorage(args) || ...);
                }
            }
            if (rejected) {
                (void)contract::SoftFailure(contract::MakeFailure(
                    FTL_CONTRACT_FILE, FTL_CONTRACT_LINE,
                    FTL_CONTRACT_COLUMN, contract::Kind::Aliasing,
                    "CONT-40", "Optional::emplace self-alias",
                    "Optional::emplace refused unsafe/aliasing argument for immovable value.",
                    "Optional::emplace отклонил небезопасный/алиасный аргумент для immovable значения.",
                    "Pass only scalar arguments by value for non-empty immovable Optional, or reset first.",
                    "Передавай только скалярные аргументы по значению для непустого immovable Optional или сначала reset().",
                    false));
                if (has_) {
                    return *Ptr();
                }
                return detail::OutOfBoundsSink<T>();
            }
            // Immovable T cannot be staged; construct directly in storage.
            // Immovable T нельзя stage; конструируем прямо в storage.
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
            detail::PoisonMemory(storage_, sizeof(T));
            has_ = false;
        }
    }

    void swap(Optional& other) noexcept {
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
        FTL_SF_DEBUG_SWAP(other);
    }

private:
    void DebugTouch(const char* operation) const noexcept {
        FTL_SF_DEBUG_TOUCH(Optional, operation);
    }

    template <typename Arg>
    bool ArgumentAliasesStorage(const Arg& argument) const noexcept {
        const uptr begin = reinterpret_cast<uptr>(storage_);
        const uptr end = begin + sizeof(T);
        const uptr address = reinterpret_cast<uptr>(&argument);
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
    FTL_SF_DEBUG_OWNER_FIELD
};

template <typename T>
bool operator==(const Optional<T>& lhs, const Optional<T>& rhs) noexcept {
    if (lhs.has_value() != rhs.has_value()) {
        return false;
    }
    if (!lhs.has_value()) {
        return true;
    }
    return *lhs == *rhs;
}

template <typename T>
bool operator!=(const Optional<T>& lhs, const Optional<T>& rhs) noexcept {
    return !(lhs == rhs);
}
template <typename T>
struct IsSfContainer<Optional<T>> : ftl::TrueType {};

template <typename T>
using optional = Optional<T>;

} // namespace ftl::sf
