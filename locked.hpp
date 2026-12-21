#pragma once

// ftl::sf::mt::Locked<T> generic mutex-protected value wrapper.
// ftl::sf::mt::Locked<T> универсальная обёртка значения под мьютексом.

#include "checks.hpp"
#include "config.hpp"
#include "diagnostics.hpp"
#include "mt.hpp"
#include "types.hpp"

#include "traits.hpp"
#include "utility.hpp"

namespace ftl::sf {
namespace mt {
template <typename T>
class Locked {
public:
    SF_STATIC_REQUIRE(!ftl::IsReference<T>::value && !ftl::IsVoid<T>::value,
        "CONT-20",
        "Locked value type must be an object type; share data with ftl::sf::mt::Locked<T>.",
        "Тип значения Locked должен быть объектным; разделяй данные через ftl::sf::mt::Locked<T>.");

    Locked() noexcept {
#ifndef NDEBUG
        ::ftl::sf::detail::DebugDetachIfGuarded(value_);
#endif
    }

    template <typename... Args>
    explicit Locked(Args&&... args) noexcept
        : value_(ftl::Forward<Args>(args)...) {
#ifndef NDEBUG
        ::ftl::sf::detail::DebugDetachIfGuarded(value_);
#endif
    }

    Locked(const Locked&) = delete;
    Locked& operator=(const Locked&) = delete;
    Locked(Locked&&) = delete;
    Locked& operator=(Locked&&) = delete;

    void lock() noexcept { mutex_.lock(); }
    void unlock() noexcept { mutex_.unlock(); }
    bool try_lock() noexcept { return mutex_.try_lock(); }

    template <typename Fn>
    decltype(auto) WithLock(Fn&& fn) noexcept {
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(mutex_);
#ifndef NDEBUG
        ::ftl::sf::detail::DebugOwnerBypassScope debugBypass;
#endif
        return ftl::Forward<Fn>(fn)(value_);
    }

    template <typename Fn>
    decltype(auto) WithLock(Fn&& fn) const noexcept {
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(mutex_);
#ifndef NDEBUG
        ::ftl::sf::detail::DebugOwnerBypassScope debugBypass;
#endif
        return ftl::Forward<Fn>(fn)(value_);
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
        if (!mutex_.try_lock()) {
            return false;
        }
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(mutex_,
                                                    ::ftl::mt::adopt_lock);
#ifndef NDEBUG
        ::ftl::sf::detail::DebugOwnerBypassScope debugBypass;
#endif
        ftl::Forward<Fn>(fn)(value_);
        return true;
    }

    template <typename Fn>
    bool TryWithLock(Fn&& fn) const noexcept {
        if (!mutex_.try_lock()) {
            return false;
        }
        ::ftl::mt::LockGuard<::ftl::mt::Mutex> guard(mutex_,
                                                    ::ftl::mt::adopt_lock);
#ifndef NDEBUG
        ::ftl::sf::detail::DebugOwnerBypassScope debugBypass;
#endif
        ftl::Forward<Fn>(fn)(value_);
        return true;
    }

private:
    mutable ::ftl::mt::Mutex mutex_;
    T value_;
};
} // namespace mt

template <typename T>
struct IsThreadSafeContainer<mt::Locked<T>> : ftl::TrueType {};
template <typename T>
struct IsMtSafeContainer<mt::Locked<T>> : ftl::TrueType {};

} // namespace ftl::sf
