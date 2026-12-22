#pragma once

// Internal allocation and sizing helpers for release core containers.
// Внутренние помощники выделения памяти и размеров для базовых контейнеров.

#include "../types.hpp"
#include "../traits.hpp"
#include "../placement.hpp"
#include "../utility.hpp"
#include "../memory.hpp"

// Unified usermode / driver (kernel, freestanding) feature detection.
// Единое определение режима usermode / driver (kernel, freestanding).
#if !defined(FTL_KERNEL_MODE)
#  if defined(_KERNEL) || defined(_NTDDK_) || defined(_WDMDDK_) || \
      defined(_NTIFS_) || (defined(__STDC_HOSTED__) && __STDC_HOSTED__ == 0)
#    define FTL_KERNEL_MODE 1
#  endif
#endif

#if !defined(FTL_NO_TLS) && defined(FTL_KERNEL_MODE)
#  define FTL_NO_TLS 1
#endif

// Drivers can define FTL_CORE_CUSTOM_ALLOC and provide ftl::core_detail::AllocRaw
// / FreeRaw (e.g., ExAllocatePool2 / kmalloc / arena) while keeping the exact
// same includes and container code as usermode.
// Драйверы могут задать FTL_CORE_CUSTOM_ALLOC и реализовать AllocRaw / FreeRaw,
// сохраняя те же самые инклюды и код контейнеров, что и в юзермоде.
#if !defined(FTL_CORE_CUSTOM_ALLOC)
#  include "../mt.hpp"
#endif

namespace ftl {

inline constexpr Size kInvalidIndex = SizeMax;

namespace core_detail {

inline constexpr bool IsPowerOfTwo(Size value) noexcept {
    return value != 0 && (value & (value - 1)) == 0;
}

// Smallest power of two >= value and >= minimum; 0 on overflow.
// Наименьшая степень двойки >= value и >= minimum; 0 при переполнении.
inline constexpr Size NextPowerOfTwo(Size value, Size minimum) noexcept {
    Size capacity = minimum == 0 ? 1 : minimum;
    while (capacity < value) {
        if (capacity > (SizeMax >> 1)) {
            return 0;
        }
        capacity <<= 1;
    }
    return capacity;
}

#if defined(FTL_CORE_CUSTOM_ALLOC)
inline constexpr Size kAllocMaxSmallHint = 0;
[[nodiscard]] void* AllocRaw(Size bytes, Size alignment) noexcept;
void FreeRaw(void* pointer) noexcept;
#else
inline constexpr Size kAllocMaxSmallHint = ftl::kAllocMaxSmall;
[[nodiscard]] inline void* AllocRaw(Size bytes, Size alignment) noexcept {
    if (bytes == 0) {
        return nullptr;
    }
    return ftl::mt::alloc(bytes, alignment);
}

inline void FreeRaw(void* pointer) noexcept {
    ftl::mt::dealloc(pointer);
}
#endif

// Raw storage via the active allocator backend; nullptr on overflow/OOM.
// Сырое хранилище через активный аллокатор; nullptr при переполнении/OOM.
template <typename T>
[[nodiscard]] inline T* AllocStorage(Size count) noexcept {
    if (count == 0 || count > kInvalidIndex / sizeof(T)) {
        return nullptr;
    }
    return static_cast<T*>(AllocRaw(count * sizeof(T), alignof(T)));
}

inline void FreeStorage(void* pointer) noexcept {
    FreeRaw(pointer);
}

#if !defined(NDEBUG) && !defined(FTL_NO_TLS) && !defined(FTL_CORE_CUSTOM_ALLOC)
// Debug-only cross-thread container access advice hooks. Core containers stay
// SF-free: the hook slot defaults to null and SF installs it from advice.hpp.
// Только debug: хуки подсказок о межпоточном доступе к контейнерам. Ядро не
// зависит от SF: слот по умолчанию пуст, SF устанавливает его из advice.hpp.
enum class DebugContainerKind : unsigned char {
    Vector = 0,
    Deque = 1,
    List = 2,
    HashMap = 3,
    Optional = 4
};

using DebugCrossThreadHook = void (*)(const void* object,
                                      DebugContainerKind kind,
                                      const char* operation) noexcept;

inline DebugCrossThreadHook gDebugCrossThreadHook = nullptr;

inline UintPtr DebugThreadToken() noexcept {
    return ftl::mt::detail::CurrentThreadToken();
}

inline Uint32& DebugOwnerBypassDepth() noexcept {
    static thread_local Uint32 depth = 0;
    return depth;
}

// Temporarily suppresses owner checks inside synchronized wrappers / locked
// callbacks; nested scopes are supported.
// Временно подавляет проверки владельца внутри синхронизированных обёрток и
// заблокированных callback'ов; вложенные области поддержаны.
struct DebugOwnerBypassScope {
    DebugOwnerBypassScope() noexcept { ++DebugOwnerBypassDepth(); }
    ~DebugOwnerBypassScope() noexcept { --DebugOwnerBypassDepth(); }
    DebugOwnerBypassScope(const DebugOwnerBypassScope&) = delete;
    DebugOwnerBypassScope& operator=(const DebugOwnerBypassScope&) = delete;
};

// Owner == 0 means detached/untracked (used by synchronized wrappers); a
// foreign owner triggers the installed hook at most once per category.
// Owner == 0 — отслеживание отключено (для синхронизированных обёрток); чужой
// владелец вызывает установленный хук.
struct DebugThreadOwner {
    UintPtr Owner = 0;

    DebugThreadOwner() noexcept : Owner(DebugThreadToken()) {}

    bool IsForeign() const noexcept {
        if (Owner == 0 || DebugOwnerBypassDepth() != 0) {
            return false;
        }
        return Owner != DebugThreadToken();
    }

    void Touch(const void* object, DebugContainerKind kind,
               const char* operation) const noexcept {
        if (!IsForeign()) {
            return;
        }
        DebugCrossThreadHook hook =
#if defined(__GNUC__) || defined(__clang__)
            __atomic_load_n(&gDebugCrossThreadHook, __ATOMIC_ACQUIRE);
#else
            gDebugCrossThreadHook;
#endif
        if (hook != nullptr) {
            hook(object, kind, operation);
        }
    }

    void Claim() noexcept { Owner = DebugThreadToken(); }
    void Forget() noexcept { Owner = 0; }
    void Swap(DebugThreadOwner& other) noexcept {
        const UintPtr temporary = Owner;
        Owner = other.Owner;
        other.Owner = temporary;
    }
};
#endif

} // namespace core_detail
} // namespace ftl

// Zero-size in Release: all guard fields and branches are compiled out.
// Ноль байт в Release: поля и ветки охраны полностью вырезаны.
#if !defined(NDEBUG) && !defined(FTL_NO_TLS) && !defined(FTL_CORE_CUSTOM_ALLOC)
#define FTL_CORE_DEBUG_OWNER_FIELD \
    ::ftl::core_detail::DebugThreadOwner debugOwner_{};
#define FTL_CORE_DEBUG_TOUCH(kind, operation) \
    debugOwner_.Touch(this, ::ftl::core_detail::DebugContainerKind::kind, \
                      (operation))
#define FTL_CORE_DEBUG_TAKE(other) (other).debugOwner_.Claim()
#define FTL_CORE_DEBUG_CLAIM() debugOwner_.Claim()
#define FTL_CORE_DEBUG_FORGET() debugOwner_.Forget()
#define FTL_CORE_DEBUG_SWAP(other) debugOwner_.Swap((other).debugOwner_)
#else
#define FTL_CORE_DEBUG_OWNER_FIELD
#define FTL_CORE_DEBUG_TOUCH(kind, operation) ((void)(operation))
#define FTL_CORE_DEBUG_TAKE(other) ((void)(other))
#define FTL_CORE_DEBUG_CLAIM() ((void)0)
#define FTL_CORE_DEBUG_FORGET() ((void)0)
#define FTL_CORE_DEBUG_SWAP(other) ((void)(other))
#endif
