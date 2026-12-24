#pragma once

// FTL native platform layer.
// Нативный платформенный слой FTL.
//
// This header exposes direct operating-system primitives under `ftl::nt`
// together with a compile-time selected, platform-neutral facade:
//   - `ftl::nt::linux_sys`  raw Linux syscall wrappers (x86-64/aarch64 inline
//                           `syscall`/`svc`, libc fallback or ENOSYS on other
//                           Linux architectures);
//   - `ftl::nt::posix`      native POSIX fallback for macOS/BSD/other POSIX;
//   - `ftl::nt::win32`      guarded direct Win32 wrappers (VirtualAlloc,
//                           WaitOnAddress, QueryPerformanceCounter, BCrypt);
//   - `ftl::nt`             portable facade: memory mapping/reservation,
//                           `Mapping`, clocks, random bytes, thread helpers,
//                           `Futex`, `Mutex`, `ConditionVariable` and
//                           `NativeAllocator`.
//
// Заголовок предоставляет прямые примитивы ОС в пространстве имён `ftl::nt`
// и платформенно-нейтральный фасад, выбираемый на этапе компиляции:
//   - `ftl::nt::linux_sys`  сырые системные вызовы Linux (inline
//                           `syscall`/`svc` на x86-64/aarch64, libc-фолбэк
//                           или ENOSYS на прочих архитектурах Linux);
//   - `ftl::nt::posix`      нативный POSIX-фолбэк для macOS/BSD/прочих POSIX;
//   - `ftl::nt::win32`      закрытые guards прямые обёртки Win32 (VirtualAlloc,
//                           WaitOnAddress, QueryPerformanceCounter, BCrypt);
//   - `ftl::nt`             переносимый фасад: отображение/резервирование
//                           памяти, `Mapping`, часы, случайные байты, потоки,
//                           `Futex`, `Mutex`, `ConditionVariable` и
//                           `NativeAllocator`.
//
// Design rules / Правила дизайна:
//   - C++20, no exceptions, no RTTI, no virtual dispatch; every backend is
//     selected with `if constexpr`/preprocessor guards (static dispatch).
//   - Fallible functions return `ftl::os::Result<T>`/`ftl::os::Error` or
//     `NativeStatus`, which additionally preserves the backend's raw code
//     (negative errno on Linux, positive errno on POSIX, Win32 error code).
//   - Raw Linux wrappers return the kernel return value unchanged: success is
//     non-negative, failure is `-errno` in `[-4095, -1]`.
//   - No hidden heap allocation or hidden global lock on primitive hot paths;
//     the allocator performs explicit per-size-class locking.
//   - Windows/Emscripten/unsupported branches are guarded and documented, but
//     only the Linux x86-64 backend is compiled and executed by this tree's
//     test environment.
//
//   - C++20, без исключений, RTTI и виртуального диспатча; бэкенд выбирается
//     на этапе компиляции (`if constexpr`/guards) — статический диспатч.
//   - Ошибочные функции возвращают `ftl::os::Result<T>`/`ftl::os::Error` или
//     `NativeStatus`, который дополнительно хранит сырой код бэкенда
//     (отрицательный errno в Linux, положительный errno в POSIX, код ошибки
//     Win32).
//   - Сырые обёртки Linux возвращают значение ядра без изменений: успех
//     неотрицателен, ошибка — `-errno` в диапазоне `[-4095, -1]`.
//   - На горячих путях примитивов нет скрытых выделений памяти и скрытых
//     глобальных блокировок; аллокатор использует явные блокировки на класс
//     размера.
//   - Ветки Windows/Emscripten/неподдерживаемых платформ закрыты guards и
//     задокументированы, но в данном окружении компилируется и исполняется
//     только Linux x86-64 бэкенд.

#include "os/error.hpp"
#include "types.hpp"
#include "atomic.hpp"

// Backend selection / Выбор бэкенда.
#if defined(__STDC_HOSTED__) && (__STDC_HOSTED__ == 0)
#define FTL_NT_FREESTANDING 1
#else
#define FTL_NT_FREESTANDING 0
#endif

#if defined(__EMSCRIPTEN__)
#define FTL_NT_EMSCRIPTEN 1
#else
#define FTL_NT_EMSCRIPTEN 0
#endif

#if FTL_NT_FREESTANDING
#define FTL_NT_WIN32 0
#define FTL_NT_LINUX 0
#define FTL_NT_POSIX 0
#else
#if defined(_WIN32)
#define FTL_NT_WIN32 1
#else
#define FTL_NT_WIN32 0
#endif
#if !FTL_NT_EMSCRIPTEN && defined(__linux__)
#define FTL_NT_LINUX 1
#else
#define FTL_NT_LINUX 0
#endif
#if !FTL_NT_EMSCRIPTEN && !FTL_NT_WIN32 && !FTL_NT_LINUX && \
    (defined(__unix__) || defined(__APPLE__))
#define FTL_NT_POSIX 1
#else
#define FTL_NT_POSIX 0
#endif
#endif

#if FTL_NT_LINUX && (defined(__x86_64__) || defined(_M_X64))
#define FTL_NT_ARCH_X86_64 1
#else
#define FTL_NT_ARCH_X86_64 0
#endif
#if FTL_NT_LINUX && (defined(__aarch64__) || defined(_M_ARM64))
#define FTL_NT_ARCH_AARCH64 1
#else
#define FTL_NT_ARCH_AARCH64 0
#endif
#if FTL_NT_ARCH_X86_64 || FTL_NT_ARCH_AARCH64
#define FTL_NT_RAW_SYSCALL 1
#else
#define FTL_NT_RAW_SYSCALL 0
#endif

#if FTL_NT_WIN32
#ifndef NOMINMAX
#define NOMINMAX 1
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN 1
#endif
#if !defined(_WIN32_WINNT) || (_WIN32_WINNT < 0x0602)
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0602
#endif
#include <windows.h>
#elif FTL_NT_LINUX
#include <fcntl.h>
#include <linux/futex.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <time.h>

#if !defined(MAP_ANONYMOUS) && defined(MAP_ANON)
#define MAP_ANONYMOUS MAP_ANON
#endif
#elif FTL_NT_POSIX
#include <pthread.h>
#endif

namespace ftl {
namespace nt {

using os::Error;
using os::Result;

/// @brief Runtime platform identifier.
/// @brief Идентификатор платформы времени исполнения.
enum class Platform : Uint32 {
    Linux = 0,      ///< Linux kernel (raw syscalls where supported). / Ядро Linux (сырые вызовы где поддерживается).
    MacOS = 1,      ///< Apple macOS (POSIX backend). / Apple macOS (POSIX-бэкенд).
    FreeBSD = 2,    ///< FreeBSD (POSIX backend). / FreeBSD (POSIX-бэкенд).
    NetBSD = 3,     ///< NetBSD (POSIX backend). / NetBSD (POSIX-бэкенд).
    OpenBSD = 4,    ///< OpenBSD (POSIX backend). / OpenBSD (POSIX-бэкенд).
    DragonFly = 5,  ///< DragonFly BSD (POSIX backend). / DragonFly BSD (POSIX-бэкенд).
    Windows = 6,    ///< Windows Win32 backend (Win8+ for WaitOnAddress). / Windows Win32-бэкенд (Win8+ для WaitOnAddress).
    Emscripten = 7, ///< Emscripten/WebAssembly (native operations return NotSupported). / Emscripten/WebAssembly (нативные операции возвращают NotSupported).
    Unsupported = 8 ///< Freestanding or unknown target (native operations return NotSupported). / Freestanding или неизвестная цель (нативные операции возвращают NotSupported).
};

/// @brief Compile-time platform selection as a constant expression.
/// @brief Выбор платформы на этапе компиляции как константное выражение.
///
/// Mirrors the preprocessor backend selection. Suitable for `if constexpr` and
/// `static_assert` in callers that want platform-specific branches without
/// virtual dispatch or runtime checks.
///
/// Повторяет выбор бэкенда препроцессором. Подходит для `if constexpr` и
/// `static_assert` в вызывающем коде, которому нужны платформенные ветки без
/// виртуального диспатча и проверок во время исполнения.
[[nodiscard]] constexpr Platform CurrentPlatform() noexcept {
#if FTL_NT_LINUX
    return Platform::Linux;
#elif FTL_NT_WIN32
    return Platform::Windows;
#elif FTL_NT_EMSCRIPTEN
    return Platform::Emscripten;
#elif FTL_NT_POSIX
#if defined(__APPLE__)
    return Platform::MacOS;
#elif defined(__FreeBSD__)
    return Platform::FreeBSD;
#elif defined(__NetBSD__)
    return Platform::NetBSD;
#elif defined(__OpenBSD__)
    return Platform::OpenBSD;
#elif defined(__DragonFly__)
    return Platform::DragonFly;
#else
    return Platform::Unsupported;
#endif
#else
    return Platform::Unsupported;
#endif
}

/// @brief Stable human-readable platform name (never null).
/// @brief Стабильное читаемое имя платформы (никогда не null).
[[nodiscard]] const char* PlatformName(Platform platform) noexcept;

/// @brief Name of the selected native backend (never null).
/// @brief Имя выбранного нативного бэкенда (никогда не null).
///
/// Returns `"linux-raw-syscall"` for inline x86-64/aarch64 syscalls,
/// `"linux-libc-syscall"` for the Linux libc fallback, `"posix-libc"` for
/// POSIX, `"win32-api"` for Windows, and `"unsupported"` otherwise.
///
/// Возвращает `"linux-raw-syscall"` для inline-вызовов x86-64/aarch64,
/// `"linux-libc-syscall"` для libc-фолбэка Linux, `"posix-libc"` для POSIX,
/// `"win32-api"` для Windows и `"unsupported"` в остальных случаях.
[[nodiscard]] const char* BackendName() noexcept;

/// @brief Portable timestamp with 64-bit seconds and nanoseconds.
/// @brief Переносимый штамп времени с 64-битными секундами и наносекундами.
///
/// The layout matches the Linux 64-bit kernel `struct __kernel_timespec`
/// (two 64-bit fields), so it can be passed directly to raw `clock_gettime`,
/// `nanosleep` and futex timeout syscalls. POSIX and Win32 backends convert to
/// and from their native time structures.
///
/// Раскладка совпадает с 64-битной ядерной структурой Linux
/// `struct __kernel_timespec` (два 64-битных поля), поэтому структуру можно
/// передавать напрямую в сырые вызовы `clock_gettime`, `nanosleep` и таймауты
/// futex. POSIX и Win32 бэкенды преобразуют её в нативные структуры времени.
struct Timespec {
    Int64 seconds = 0;     ///< Whole seconds since the clock epoch. / Целые секунды от эпохи часов.
    Int64 nanoseconds = 0; ///< Nanosecond part, normally [0, 1e9). / Наносекундная часть, обычно [0, 1e9).
};
static_assert(sizeof(Timespec) == 16, "Timespec layout must match kernel timespec");
static_assert(alignof(Timespec) == 8, "Timespec alignment must be 8");

/// @brief Result with a mapped OS error and the raw backend code.
/// @brief Результат с отображённой ошибкой ОС и сырым кодом бэкенда.
///
/// `rawCode` is backend-specific and intended for diagnostics: Linux raw
/// wrappers store the negative syscall result (for example `-EAGAIN`),
/// POSIX/libc paths store the positive errno, and Win32 stores `GetLastError`.
/// On success `rawCode` is normally zero.
///
/// `rawCode` зависит от бэкенда и предназначен для диагностики: сырые обёртки
/// Linux хранят отрицательный результат вызова (`-EAGAIN`), POSIX/libc пути —
/// положительный errno, Win32 — `GetLastError`. При успехе `rawCode` обычно 0.
struct NativeStatus {
    Error error = Error::None; ///< Stable mapped error. / Стабильная отображённая ошибка.
    Int64 rawCode = 0;         ///< Raw backend status (negative errno/positive errno/Win32). / Сырой статус бэкенда (отрицательный/положительный errno или Win32).

    /// @brief True when the operation succeeded. / Истина при успехе операции.
    [[nodiscard]] constexpr bool IsOk() const noexcept {
        return error == Error::None;
    }

    /// @brief Boolean conversion equivalent to `IsOk()`. / Булево преобразование, эквивалентное `IsOk()`.
    [[nodiscard]] constexpr explicit operator bool() const noexcept {
        return IsOk();
    }
};

/// @brief Value-or-status container preserving the raw backend code.
/// @brief Контейнер «значение или статус» с сохранением сырого кода бэкенда.
///
/// Provided for callers that need both the portable `Error` and the raw code
/// without inspecting platform-specific wrappers. Higher-level facade
/// functions in this header return `ftl::os::Result<T>` for consistency with
/// the rest of `ftl::os`; low-level portable primitives return `NativeStatus`.
///
/// Предназначен для кода, которому нужны одновременно переносимый `Error` и
/// сырой код без обращения к платформенным обёрткам. Высокоуровневые функции
/// фасада возвращают `ftl::os::Result<T>` для единообразия с остальным
/// `ftl::os`; низкоуровневые переносимые примитивы возвращают `NativeStatus`.
template <typename T>
struct NativeResult {
    T value{};                 ///< Payload valid only when `status.IsOk()`. / Значение, валидное только при `status.IsOk()`.
    NativeStatus status{};     ///< Mapped error plus raw code. / Отображённая ошибка и сырой код.

    /// @brief True when the operation succeeded. / Истина при успехе операции.
    [[nodiscard]] constexpr bool IsOk() const noexcept { return status.IsOk(); }
    /// @brief Boolean conversion equivalent to `IsOk()`. / Булево преобразование, эквивалентное `IsOk()`.
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return status.IsOk(); }
    /// @brief Payload pointer or null on failure. / Указатель на значение или null при ошибке.
    [[nodiscard]] constexpr T* Get() noexcept { return status.IsOk() ? &value : nullptr; }
    /// @brief Const payload pointer or null on failure. / Константный указатель на значение или null при ошибке.
    [[nodiscard]] constexpr const T* Get() const noexcept { return status.IsOk() ? &value : nullptr; }
};

/// @brief Page access protection for native memory operations.
/// @brief Защита доступа к страницам для нативных операций с памятью.
///
/// Executable mappings are intentionally not exposed; this layer targets data
/// buffers, allocator slabs and shared state with strict W^X separation.
///
/// Исполняемые отображения намеренно не предоставляются; слой рассчитан на
/// буферы данных, слабы выделения аллокатора и разделяемое состояние со строгим
/// разделением W^X.
enum class MemoryProtection : Uint32 {
    NoAccess = 0,  ///< Inaccessible; any access faults. / Недоступно; любое обращение вызывает сбой.
    ReadOnly = 1,  ///< Read-only access. / Доступ только на чтение.
    ReadWrite = 2  ///< Read and write access. / Доступ на чтение и запись.
};

/// @brief Non-binding page access hint for `AdvisePages`/`Mapping::Advise`.
/// @brief Необязательная подсказка доступа для `AdvisePages`/`Mapping::Advise`.
enum class MemoryAdvice : Uint32 {
    Normal = 0,     ///< Default access pattern. / Обычный шаблон доступа.
    Sequential = 1, ///< Forward sequential access expected. / Ожидается последовательный доступ вперёд.
    Random = 2,     ///< Random access expected. / Ожидается случайный доступ.
    WillNeed = 3,   ///< Pages will be needed soon. / Страницы скоро понадобятся.
    DontNeed = 4    ///< Pages are not needed now; contents may be discarded. / Страницы сейчас не нужны; содержимое может быть отброшено.
};

/// @brief Portable clock identifiers for `ClockGettime`.
/// @brief Переносимые идентификаторы часов для `ClockGettime`.
enum class ClockId : Uint32 {
    Realtime = 0,  ///< Wall-clock time since the Unix epoch. / Системное время от эпохи Unix.
    Monotonic = 1, ///< Monotonic time unaffected by wall-clock changes. / Монотонное время, не зависящее от смены системных часов.
    BootTime = 2   ///< Time since boot including suspend where supported. / Время с загрузки, включая сон, где поддерживается.
};

/// @brief Portable futex operation selector.
/// @brief Переносимый селектор операции futex.
enum class FutexOp : Uint32 {
    Wait = 0,               ///< Wait while the word equals `value`. / Ждать, пока слово равно `value`.
    Wake = 1,               ///< Wake up to `value` waiters. / Разбудить до `value` ожидающих.
    WaitPrivate = 2,        ///< Process-private wait (Linux optimization). / Процессно-приватное ожидание (оптимизация Linux).
    WakePrivate = 3,        ///< Process-private wake. / Процессно-приватное пробуждение.
    Requeue = 4,            ///< Requeue waiters to another word. / Переставить ожидающих на другое слово.
    RequeuePrivate = 5,     ///< Process-private requeue. / Процессно-приватная перестановка.
    CompareRequeue = 6,     ///< Requeue only when word equals a compare value. / Переставить, только если слово равно значению сравнения.
    CompareRequeuePrivate = 7 ///< Process-private compare-requeue. / Процессно-приватная перестановка со сравнением.
};

// ---------------------------------------------------------------------------
// Linux raw syscall backend / Сырой системный бэкенд Linux
// ---------------------------------------------------------------------------
#if FTL_NT_LINUX
/// @brief Direct Linux kernel syscall API with raw negative-errno returns.
/// @brief Прямой API системных вызовов ядра Linux с сырым отрицательным errno.
///
/// All `Raw*` functions return the kernel result unchanged: a non-negative
/// value on success, or `-errno` in `[-4095, -1]` on failure. Use
/// `IsSyscallError`/`SyscallErrno` to decode it, `MapErrno` to map to
/// `ftl::os::Error`, or the `Result`/`NativeStatus` helpers declared below.
///
/// On x86-64 and aarch64 the wrappers execute the `syscall`/`svc #0`
/// instruction directly, bypassing libc. Other Linux architectures call the
/// libc `syscall()` trampoline (implemented in `nt.cpp`); if that is
/// unavailable the wrapper returns `-ENOSYS` (mapped to `NotSupported`).
///
/// Все `Raw*` функции возвращают результат ядра без изменений: неотрицательное
/// значение при успехе либо `-errno` в `[-4095, -1]` при ошибке. Для разбора
/// используйте `IsSyscallError`/`SyscallErrno`, `MapErrno` для перевода в
/// `ftl::os::Error` или помощники `Result`/`NativeStatus` ниже.
///
/// На x86-64 и aarch64 обёртки напрямую исполняют инструкцию `syscall`/`svc #0`
/// в обход libc. На других архитектурах Linux используется libc-трамплин
/// `syscall()` (реализован в `nt.cpp`); если он недоступен, обёртка возвращает
/// `-ENOSYS` (отображается в `NotSupported`).
namespace linux_sys {

inline constexpr bool kAvailable = true; ///< Linux raw backend is compiled. / Сырой бэкенд Linux скомпилирован.
inline constexpr bool kRawSyscall = FTL_NT_RAW_SYSCALL != 0; ///< True when inline `syscall`/`svc` is used. / Истина при использовании inline `syscall`/`svc`.

/// @brief Execute a Linux syscall with up to six arguments.
/// @brief Выполнить системный вызов Linux с шестью аргументами.
///
/// @param number Linux syscall number (`SYS_*`).
/// @param number Номер системного вызова Linux (`SYS_*`).
/// @param a0..a5 Syscall arguments in kernel ABI order.
/// @param a0..a5 Аргументы вызова в порядке ABI ядра.
/// @return Kernel return value: non-negative on success, `-errno` on error.
/// @return Значение ядра: неотрицательное при успехе, `-errno` при ошибке.
///
/// Direct inline assembly clobbers `rcx`/`r11` and memory on x86-64 (or
/// `x0`/condition flags and memory on aarch64), matching the kernel ABI.
/// On other Linux architectures the definition lives in `nt.cpp` and uses the
/// libc `syscall()` trampoline, converting libc `-1`/`errno` back to `-errno`.
///
/// Прямой inline-ассемблер затирает `rcx`/`r11` и память на x86-64 (или
/// `x0`/флаги условий и память на aarch64), точно по ABI ядра. На других
/// архитектурах Linux определение находится в `nt.cpp`, использует трамплин
/// libc `syscall()` и преобразует `-1`/`errno` обратно в `-errno`.
#if FTL_NT_RAW_SYSCALL
[[nodiscard]] inline long Syscall(long number, long a0 = 0, long a1 = 0,
                                  long a2 = 0, long a3 = 0, long a4 = 0,
                                  long a5 = 0) noexcept {
#if FTL_NT_ARCH_X86_64
    long result = 0;
    register long r10 __asm__("r10") = a3;
    register long r8 __asm__("r8") = a4;
    register long r9 __asm__("r9") = a5;
    __asm__ volatile(
        "syscall"
        : "=a"(result)
        : "a"(number), "D"(a0), "S"(a1), "d"(a2), "r"(r10), "r"(r8), "r"(r9)
        : "rcx", "r11", "memory");
    return result;
#else
    register long x8 __asm__("x8") = number;
    register long x0 __asm__("x0") = a0;
    register long x1 __asm__("x1") = a1;
    register long x2 __asm__("x2") = a2;
    register long x3 __asm__("x3") = a3;
    register long x4 __asm__("x4") = a4;
    register long x5 __asm__("x5") = a5;
    __asm__ volatile("svc #0"
                     : "+r"(x0)
                     : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5)
                     : "memory", "cc");
    return x0;
#endif
}
#else
[[nodiscard]] long Syscall(long number, long a0 = 0, long a1 = 0,
                           long a2 = 0, long a3 = 0, long a4 = 0,
                           long a5 = 0) noexcept;
#endif

// Protection flags / Флаги защиты.
inline constexpr int ProtNone = PROT_NONE;
inline constexpr int ProtRead = PROT_READ;
inline constexpr int ProtWrite = PROT_WRITE;
inline constexpr int ProtExec = PROT_EXEC;

// Mapping flags / Флаги отображения.
inline constexpr int MapShared = MAP_SHARED;
inline constexpr int MapPrivate = MAP_PRIVATE;
inline constexpr int MapFixed = MAP_FIXED;
inline constexpr int MapAnonymousFlag = MAP_ANONYMOUS;
#if defined(MAP_NORESERVE)
inline constexpr int MapNoReserve = MAP_NORESERVE;
#else
inline constexpr int MapNoReserve = 0x4000;
#endif
#if defined(MAP_POPULATE)
inline constexpr int MapPopulate = MAP_POPULATE;
#else
inline constexpr int MapPopulate = 0x8000;
#endif

// Advise values / Значения подсказок.
inline constexpr int AdvNormal = MADV_NORMAL;
inline constexpr int AdvRandom = MADV_RANDOM;
inline constexpr int AdvSequential = MADV_SEQUENTIAL;
inline constexpr int AdvWillNeed = MADV_WILLNEED;
inline constexpr int AdvDontNeed = MADV_DONTNEED;
#if defined(MADV_FREE)
inline constexpr int AdvFree = MADV_FREE;
#else
inline constexpr int AdvFree = 8;
#endif

// Futex operations / Операции futex.
inline constexpr int FutexWaitOp = FUTEX_WAIT;
inline constexpr int FutexWakeOp = FUTEX_WAKE;
inline constexpr int FutexWaitPrivateOp = FUTEX_WAIT_PRIVATE;
inline constexpr int FutexWakePrivateOp = FUTEX_WAKE_PRIVATE;
inline constexpr int FutexRequeueOp = FUTEX_REQUEUE;
inline constexpr int FutexRequeuePrivateOp = FUTEX_REQUEUE_PRIVATE;
inline constexpr int FutexCompareRequeueOp = FUTEX_CMP_REQUEUE;
inline constexpr int FutexCompareRequeuePrivateOp = FUTEX_CMP_REQUEUE_PRIVATE;
inline constexpr int FutexPrivateFlag = FUTEX_PRIVATE_FLAG;
inline constexpr int FutexClockRealtimeFlag = FUTEX_CLOCK_REALTIME;

// Clock identifiers / Идентификаторы часов.
inline constexpr int ClockRealtime = CLOCK_REALTIME;
inline constexpr int ClockMonotonic = CLOCK_MONOTONIC;
#if defined(CLOCK_BOOTTIME)
inline constexpr int ClockBootTime = CLOCK_BOOTTIME;
#else
inline constexpr int ClockBootTime = 7;
#endif

// Open flags / Флаги открытия.
inline constexpr int OpenReadOnly = O_RDONLY;
inline constexpr int OpenWriteOnly = O_WRONLY;
inline constexpr int OpenReadWrite = O_RDWR;
inline constexpr int OpenCreate = O_CREAT;
inline constexpr int OpenCloseOnExec = O_CLOEXEC;
inline constexpr int AtFdcwd = AT_FDCWD;

/// @brief True when a raw Linux syscall return encodes `-errno`.
/// @brief Истина, если сырой результат вызова кодирует `-errno`.
[[nodiscard]] inline bool IsSyscallError(long rawResult) noexcept {
    return rawResult < 0 && rawResult >= -4095;
}

/// @brief Extract positive errno from a raw result, or zero on success.
/// @brief Извлечь положительный errno из сырого результата (0 при успехе).
[[nodiscard]] inline int SyscallErrno(long rawResult) noexcept {
    return IsSyscallError(rawResult) ? static_cast<int>(-rawResult) : 0;
}

/// @brief Raw `mmap` syscall returning address or `-errno`.
/// @brief Сырой вызов `mmap`: адрес или `-errno`.
[[nodiscard]] inline long RawMmap(void* address, Size length, int protection,
                                  int flags, int descriptor, Uint64 offset) noexcept {
    return Syscall(SYS_mmap, static_cast<long>(reinterpret_cast<IntPtr>(address)),
                   static_cast<long>(length), static_cast<long>(protection),
                   static_cast<long>(flags), static_cast<long>(descriptor),
                   static_cast<long>(offset));
}

/// @brief Raw `munmap` syscall (0 or `-errno`).
/// @brief Сырой вызов `munmap` (0 или `-errno`).
[[nodiscard]] inline long RawMunmap(void* address, Size length) noexcept {
    return Syscall(SYS_munmap,
                   static_cast<long>(reinterpret_cast<IntPtr>(address)),
                   static_cast<long>(length));
}

/// @brief Raw `mprotect` syscall (0 or `-errno`).
/// @brief Сырой вызов `mprotect` (0 или `-errno`).
[[nodiscard]] inline long RawMprotect(void* address, Size length,
                                      int protection) noexcept {
    return Syscall(SYS_mprotect,
                   static_cast<long>(reinterpret_cast<IntPtr>(address)),
                   static_cast<long>(length), static_cast<long>(protection));
}

/// @brief Raw `madvise` syscall (0 or `-errno`).
/// @brief Сырой вызов `madvise` (0 или `-errno`).
[[nodiscard]] inline long RawMadvise(void* address, Size length,
                                     int advice) noexcept {
    return Syscall(SYS_madvise,
                   static_cast<long>(reinterpret_cast<IntPtr>(address)),
                   static_cast<long>(length), static_cast<long>(advice));
}

/// @brief Raw `futex` syscall (0/positive woken count or `-errno`).
/// @brief Сырой вызов `futex` (0/число разбуженных или `-errno`).
///
/// `timeout` is used as the fourth syscall argument: for wait operations it is
/// a relative timeout pointer, for requeue operations the kernel ABI carries
/// the requeue count in the same register. Prefer the typed helpers below for
/// requeue calls.
///
/// `timeout` передаётся четвёртым аргументом: для ожидания это указатель на
/// относительный таймаут, для requeue ядро ожидает там число переставляемых
/// ожидающих. Для requeue используйте типизированные помощники ниже.
[[nodiscard]] inline long RawFutex(Uint32* address, int operation, Uint32 value,
                                   const Timespec* timeout = nullptr,
                                   Uint32* address2 = nullptr,
                                   Uint32 value3 = 0) noexcept {
    return Syscall(SYS_futex,
                   static_cast<long>(reinterpret_cast<IntPtr>(address)),
                   static_cast<long>(operation), static_cast<long>(value),
                   static_cast<long>(reinterpret_cast<IntPtr>(timeout)),
                   static_cast<long>(reinterpret_cast<IntPtr>(address2)),
                   static_cast<long>(value3));
}

/// @brief Raw `gettid` syscall (positive thread id or `-errno`).
/// @brief Сырой вызов `gettid` (положительный id потока или `-errno`).
[[nodiscard]] inline long RawGettid() noexcept {
    return Syscall(SYS_gettid);
}

/// @brief Raw `getpid` syscall (positive process id or `-errno`).
/// @brief Сырой вызов `getpid` (положительный id процесса или `-errno`).
[[nodiscard]] inline long RawGetpid() noexcept {
    return Syscall(SYS_getpid);
}

/// @brief Raw `sched_yield` syscall (0 or `-errno`).
/// @brief Сырой вызов `sched_yield` (0 или `-errno`).
[[nodiscard]] inline long RawSchedYield() noexcept {
    return Syscall(SYS_sched_yield);
}

/// @brief Raw `nanosleep` syscall (0 or `-errno`).
/// @brief Сырой вызов `nanosleep` (0 или `-errno`).
[[nodiscard]] inline long RawNanosleep(const Timespec* request,
                                       Timespec* remaining = nullptr) noexcept {
    return Syscall(SYS_nanosleep,
                   static_cast<long>(reinterpret_cast<IntPtr>(request)),
                   static_cast<long>(reinterpret_cast<IntPtr>(remaining)));
}

/// @brief Raw `clock_gettime` syscall (0 or `-errno`).
/// @brief Сырой вызов `clock_gettime` (0 или `-errno`).
[[nodiscard]] inline long RawClockGettime(int clockId, Timespec* timestamp) noexcept {
    return Syscall(SYS_clock_gettime, static_cast<long>(clockId),
                   static_cast<long>(reinterpret_cast<IntPtr>(timestamp)));
}

/// @brief Raw `getrandom` syscall (bytes written or `-errno`).
/// @brief Сырой вызов `getrandom` (записано байт или `-errno`).
[[nodiscard]] inline long RawGetrandom(void* buffer, Size length,
                                       unsigned int flags = 0) noexcept {
    return Syscall(SYS_getrandom,
                   static_cast<long>(reinterpret_cast<IntPtr>(buffer)),
                   static_cast<long>(length), static_cast<long>(flags));
}

/// @brief Raw `openat` syscall (fd or `-errno`).
/// @brief Сырой вызов `openat` (дескриптор или `-errno`).
[[nodiscard]] inline long RawOpenat(int directoryFd, const char* path, int flags,
                                    int mode = 0) noexcept {
    return Syscall(SYS_openat, static_cast<long>(directoryFd),
                   static_cast<long>(reinterpret_cast<IntPtr>(path)),
                   static_cast<long>(flags), static_cast<long>(mode));
}

/// @brief Raw `close` syscall (0 or `-errno`).
/// @brief Сырой вызов `close` (0 или `-errno`).
[[nodiscard]] inline long RawClose(int descriptor) noexcept {
    return Syscall(SYS_close, static_cast<long>(descriptor));
}

/// @brief Raw `read` syscall (bytes read or `-errno`).
/// @brief Сырой вызов `read` (прочитано байт или `-errno`).
[[nodiscard]] inline long RawRead(int descriptor, void* buffer, Size count) noexcept {
    return Syscall(SYS_read, static_cast<long>(descriptor),
                   static_cast<long>(reinterpret_cast<IntPtr>(buffer)),
                   static_cast<long>(count));
}

/// @brief Raw `write` syscall (bytes written or `-errno`).
/// @brief Сырой вызов `write` (записано байт или `-errno`).
[[nodiscard]] inline long RawWrite(int descriptor, const void* buffer,
                                   Size count) noexcept {
    return Syscall(SYS_write, static_cast<long>(descriptor),
                   static_cast<long>(reinterpret_cast<IntPtr>(buffer)),
                   static_cast<long>(count));
}

/// @brief Map a POSIX errno value to the stable FTL error enum.
/// @brief Преобразовать значение POSIX errno в стабильный enum ошибок FTL.
///
/// Mapping: `EINTR -> Interrupted`, `EAGAIN/EWOULDBLOCK -> WouldBlock`,
/// `ENOENT/ESRCH -> NotFound`, `EACCES/EPERM -> PermissionDenied`,
/// `EEXIST -> AlreadyExists`, `ENOMEM -> OutOfMemory`, `EINVAL/EFAULT ->
/// InvalidArgument`, `EBADF -> Closed`, `EBUSY -> Busy`, `EPIPE -> BrokenPipe`,
/// `ETIMEDOUT -> TimedOut`, `EOVERFLOW/ERANGE -> Overflow`, `ENOSYS/ENOTSUP ->
/// NotSupported`, `0 -> None`, everything else -> `IoError` (or `Unknown` for
/// unrecognized generic values is documented as `IoError` here).
///
/// Отображение: `EINTR -> Interrupted`, `EAGAIN/EWOULDBLOCK -> WouldBlock`,
/// `ENOENT/ESRCH -> NotFound`, `EACCES/EPERM -> PermissionDenied`,
/// `EEXIST -> AlreadyExists`, `ENOMEM -> OutOfMemory`, `EINVAL/EFAULT ->
/// InvalidArgument`, `EBADF -> Closed`, `EBUSY -> Busy`, `EPIPE -> BrokenPipe`,
/// `ETIMEDOUT -> TimedOut`, `EOVERFLOW/ERANGE -> Overflow`, `ENOSYS/ENOTSUP ->
/// NotSupported`, `0 -> None`, остальные значения -> `IoError`.
[[nodiscard]] Error MapErrno(int errorNumber) noexcept;

/// @brief Convert a raw syscall result to `NativeStatus` preserving raw code.
/// @brief Преобразовать сырой результат вызова в `NativeStatus` с сохранением кода.
[[nodiscard]] NativeStatus StatusFromRaw(long rawResult) noexcept;

/// @brief Map memory with raw Linux flags and map errors to `Result`.
/// @brief Отобразить память с сырыми флагами Linux и вернуть `Result`.
///
/// Validates only that `length` is non-zero; the kernel validates alignment,
/// flags, protection and file descriptor. On success returns the mapping
/// address; on failure returns the mapped error with a default null value.
///
/// Проверяет только ненулевую длину; ядро проверяет выравнивание, флаги,
/// защиту и дескриптор. При успехе возвращает адрес отображения, при ошибке —
/// отображённую ошибку и null.
[[nodiscard]] Result<void*> Mmap(void* hint, Size length, int protection,
                                 int flags, int descriptor = -1,
                                 Uint64 offset = 0) noexcept;

/// @brief Unmap pages and map the native error.
/// @brief Снять отображение страниц и отобразить ошибку.
[[nodiscard]] Error Munmap(void* address, Size length) noexcept;

/// @brief Change page protection and map the native error.
/// @brief Изменить защиту страниц и отобразить ошибку.
[[nodiscard]] Error Mprotect(void* address, Size length, int protection) noexcept;

/// @brief Apply a page advice and map the native error.
/// @brief Применить подсказку страницам и отобразить ошибку.
[[nodiscard]] Error Madvise(void* address, Size length, int advice) noexcept;

/// @brief Convenience anon private mapping with mapped errors.
/// @brief Удобное анонимное приватное отображение с отображением ошибок.
[[nodiscard]] Result<void*> MapAnonymous(Size length,
                                         int protection = ProtRead | ProtWrite) noexcept;

/// @brief Raw `gettid` as `Result<Uint64>` (must be positive).
/// @brief Сырой `gettid` как `Result<Uint64>` (должен быть положительным).
[[nodiscard]] Result<Uint64> Gettid() noexcept;

/// @brief Raw `getpid` as `Result<Uint64>` (must be positive).
/// @brief Сырой `getpid` как `Result<Uint64>` (должен быть положительным).
[[nodiscard]] Result<Uint64> Getpid() noexcept;

/// @brief Yield the CPU via raw `sched_yield`.
/// @brief Уступить процессор через сырой `sched_yield`.
[[nodiscard]] Error SchedYield() noexcept;

/// @brief Sleep via raw `nanosleep` with mapped errors.
/// @brief Спать через сырой `nanosleep` с отображением ошибок.
[[nodiscard]] Error Nanosleep(const Timespec* request,
                              Timespec* remaining = nullptr) noexcept;

/// @brief Read a clock via raw `clock_gettime`.
/// @brief Прочитать часы через сырой `clock_gettime`.
[[nodiscard]] Result<Timespec> ClockGettime(int clockId) noexcept;

/// @brief Read a clock and convert to total nanoseconds with overflow check.
/// @brief Прочитать часы и перевести в наносекунды с проверкой переполнения.
[[nodiscard]] Result<Uint64> ClockGettimeNanoseconds(int clockId) noexcept;

/// @brief Fill a buffer via raw `getrandom`.
/// @brief Заполнить буфер через сырой `getrandom`.
[[nodiscard]] Result<Size> Getrandom(void* buffer, Size length,
                                     unsigned int flags = 0) noexcept;

/// @brief Open a path via raw `openat`.
/// @brief Открыть путь через сырой `openat`.
[[nodiscard]] Result<int> Openat(int directoryFd, const char* path, int flags,
                                 int mode = 0) noexcept;

/// @brief Close a descriptor via raw `close`.
/// @brief Закрыть дескриптор через сырой `close`.
[[nodiscard]] Error Close(int descriptor) noexcept;

/// @brief Read via raw `read` with mapped errors.
/// @brief Чтение через сырой `read` с отображением ошибок.
[[nodiscard]] Result<Size> Read(int descriptor, void* buffer, Size count) noexcept;

/// @brief Write via raw `write` with mapped errors.
/// @brief Запись через сырой `write` с отображением ошибок.
[[nodiscard]] Result<Size> Write(int descriptor, const void* buffer,
                                 Size count) noexcept;

/// @brief Wait on a futex word with mapped error and raw code preserved.
/// @brief Ожидание на слове futex с отображённой ошибкой и сырым кодом.
///
/// Returns `Error::None` when woken, `Error::WouldBlock` for `EAGAIN` (word no
/// longer equals `expected`), `Error::TimedOut` for a relative timeout,
/// `Error::Interrupted` for `EINTR`, and other mapped errors as appropriate.
/// `rawCode` holds `0` or the negative errno.
///
/// Возвращает `Error::None` при пробуждении, `Error::WouldBlock` при `EAGAIN`
/// (слово уже не равно `expected`), `Error::TimedOut` по таймауту,
/// `Error::Interrupted` при `EINTR` и другие отображённые ошибки. `rawCode`
/// содержит `0` или отрицательный errno.
[[nodiscard]] NativeStatus FutexWait(Uint32* address, Uint32 expected,
                                     const Timespec* timeout = nullptr,
                                     bool isPrivate = true) noexcept;

/// @brief Wake futex waiters and return the count actually woken.
/// @brief Разбудить ожидающих futex и вернуть число разбуженных.
[[nodiscard]] Result<Uint32> FutexWake(Uint32* address, Uint32 count = 1,
                                       bool isPrivate = true) noexcept;

/// @brief Compare-and-requeue waiters via `FUTEX_CMP_REQUEUE`.
/// @brief Переставить ожидающих со сравнением через `FUTEX_CMP_REQUEUE`.
///
/// Returns the number of woken/requeued waiters in `rawCode` (non-negative) on
/// success; `NativeStatus::error` is mapped from the kernel result.
///
/// При успехе возвращает число разбуженных/переставленных ожидающих в
/// `rawCode` (неотрицательное); `NativeStatus::error` отображён из результата
/// ядра.
[[nodiscard]] NativeStatus FutexCompareRequeue(
    Uint32* address, Uint32 wakeCount, Uint32 requeueCount,
    Uint32 compareValue, Uint32* newAddress, bool isPrivate = true) noexcept;

} // namespace linux_sys
#else
/// @brief Linux syscall backend placeholder for non-Linux builds.
/// @brief Заглушка Linux-бэкенда для не-Linux сборок.
namespace linux_sys {
inline constexpr bool kAvailable = false; ///< Linux raw backend is not compiled. / Сырой бэкенд Linux не скомпилирован.
inline constexpr bool kRawSyscall = false; ///< Inline syscall is unavailable. / Inline-вызов недоступен.
} // namespace linux_sys
#endif

// ---------------------------------------------------------------------------
// POSIX fallback backend / POSIX-фолбэк
// ---------------------------------------------------------------------------
#if FTL_NT_POSIX
/// @brief Native POSIX backend for macOS, BSD and other non-Linux POSIX systems.
/// @brief Нативный POSIX-бэкенд для macOS, BSD и других не-Linux POSIX систем.
///
/// Uses libc `mmap`/`munmap`/`mprotect`/`madvise`, `clock_gettime`, `nanosleep`,
/// `sched_yield` and platform random sources (`getrandom`, `arc4random_buf`,
/// `getentropy` or `/dev/urandom` with a documented priority in `nt.cpp`).
/// The portable `Mutex` and `Futex` classes use `pthread_mutex_t` and
/// `pthread_cond_t` on this backend because POSIX does not guarantee a futex
/// syscall.
///
/// Использует libc `mmap`/`munmap`/`mprotect`/`madvise`, `clock_gettime`,
/// `nanosleep`, `sched_yield` и платформенные источники случайности
/// (`getrandom`, `arc4random_buf`, `getentropy` или `/dev/urandom`; приоритет
/// описан в `nt.cpp`). Переносимые `Mutex` и `Futex` используют
/// `pthread_mutex_t` и `pthread_cond_t`, поскольку POSIX не гарантирует
/// системный вызов futex.
namespace posix {

inline constexpr bool kAvailable = true; ///< POSIX backend is compiled. / POSIX-бэкенд скомпилирован.

/// @brief Native page size in bytes. / Нативный размер страницы в байтах.
[[nodiscard]] Uint64 PageSize() noexcept;
/// @brief Anonymous private mapping via `mmap`. / Анонимное приватное отображение через `mmap`.
[[nodiscard]] Result<void*> MapAnonymous(Size length, MemoryProtection protection) noexcept;
/// @brief Reserved inaccessible mapping (`PROT_NONE`). / Недоступное резервирование (`PROT_NONE`).
[[nodiscard]] Result<void*> ReservePages(Size length) noexcept;
/// @brief Commit/access range via `mprotect`. / Сделать диапазон доступным через `mprotect`.
[[nodiscard]] Error CommitPages(void* address, Size length, MemoryProtection protection) noexcept;
/// @brief Discard range and make it inaccessible. / Отбросить диапазон и сделать недоступным.
[[nodiscard]] Error DecommitPages(void* address, Size length) noexcept;
/// @brief Change protection via `mprotect`. / Изменить защиту через `mprotect`.
[[nodiscard]] Error ProtectPages(void* address, Size length, MemoryProtection protection) noexcept;
/// @brief Apply advice via `madvise`. / Применить подсказку через `madvise`.
[[nodiscard]] Error AdvisePages(void* address, Size length, MemoryAdvice advice) noexcept;
/// @brief Unmap via `munmap`. / Снять отображение через `munmap`.
[[nodiscard]] Error UnmapPages(void* address, Size length) noexcept;
/// @brief Direct `mmap` wrapper with raw POSIX flags. / Прямая обёртка `mmap` с сырыми флагами POSIX.
[[nodiscard]] Result<void*> RawMmap(void* hint, Size length, int protection,
                                    int flags, int descriptor, Uint64 offset) noexcept;
/// @brief Current thread identifier (`pthread_threadid_np`, `pthread_getthreadid_np` or `pthread_self`). / Идентификатор текущего потока.
[[nodiscard]] Result<Uint64> Gettid() noexcept;
/// @brief Current process identifier. / Идентификатор текущего процесса.
[[nodiscard]] Result<Uint64> Getpid() noexcept;
/// @brief Yield the processor. / Уступить процессор.
[[nodiscard]] Error SchedYield() noexcept;
/// @brief Sleep for a relative duration. / Спать относительное время.
[[nodiscard]] Error Nanosleep(const Timespec* request, Timespec* remaining) noexcept;
/// @brief Read a POSIX clock. / Прочитать POSIX-часы.
[[nodiscard]] Result<Timespec> ClockGettime(ClockId clock) noexcept;
/// @brief Fill a buffer from the platform random source. / Заполнить буфер из платформенного источника случайности.
[[nodiscard]] Result<Size> GetRandom(void* buffer, Size length) noexcept;
/// @brief Map a POSIX errno value to the stable error enum. / Преобразовать errno в стабильный enum ошибок.
[[nodiscard]] Error MapErrnoToError(int errorNumber) noexcept;

} // namespace posix
#else
/// @brief POSIX backend placeholder for non-POSIX builds.
/// @brief Заглушка POSIX-бэкенда для не-POSIX сборок.
namespace posix {
inline constexpr bool kAvailable = false; ///< POSIX backend is not compiled. / POSIX-бэкенд не скомпилирован.
} // namespace posix
#endif

// ---------------------------------------------------------------------------
// Win32 backend / Бэкенд Win32
// ---------------------------------------------------------------------------
#if FTL_NT_WIN32
/// @brief Direct Win32 backend (guarded; Windows 8+ for WaitOnAddress).
/// @brief Прямой Win32-бэкенд (закрыт guards; Windows 8+ для WaitOnAddress).
///
/// Implemented with `VirtualAlloc`/`VirtualFree`/`VirtualProtect`,
/// `WaitOnAddress`/`WakeByAddressSingle`/`WakeByAddressAll`,
/// `GetCurrentThreadId`, `GetCurrentProcessId`, `QueryPerformanceCounter`,
/// `GetSystemTimePreciseAsFileTime`, `SwitchToThread`, `Sleep` and
/// `BCryptGenRandom` (or `RtlGenRandom` when `FTL_NT_WIN32_NO_BCRYPT` is
/// defined). Link `bcrypt.lib` (MSVC `#pragma comment` is emitted in `nt.cpp`;
/// MinGW add `-lbcrypt`). Reservation uses `MEM_RESERVE`, commit uses
/// `MEM_COMMIT`, decommit uses `MEM_DECOMMIT`, release uses `MEM_RELEASE`.
/// `AdvisePages` returns `NotSupported` because Windows has no generic
/// equivalent in this API subset.
///
/// Реализован через `VirtualAlloc`/`VirtualFree`/`VirtualProtect`,
/// `WaitOnAddress`/`WakeByAddressSingle`/`WakeByAddressAll`,
/// `GetCurrentThreadId`, `GetCurrentProcessId`, `QueryPerformanceCounter`,
/// `GetSystemTimePreciseAsFileTime`, `SwitchToThread`, `Sleep` и
/// `BCryptGenRandom` (или `RtlGenRandom` при `FTL_NT_WIN32_NO_BCRYPT`).
/// Линкуйте `bcrypt.lib` (`#pragma comment` для MSVC в `nt.cpp`; для MinGW
/// добавьте `-lbcrypt`). Резервирование — `MEM_RESERVE`, фиксация —
/// `MEM_COMMIT`, освобождение физических страниц — `MEM_DECOMMIT`, полный
/// возврат — `MEM_RELEASE`. `AdvisePages` возвращает `NotSupported`, так как
/// в этом подмножестве API нет универсального аналога.
namespace win32 {

inline constexpr bool kAvailable = true; ///< Win32 backend is compiled. / Win32-бэкенд скомпилирован.

/// @brief Map a Win32 error code to the stable error enum. / Преобразовать код ошибки Win32 в стабильный enum.
[[nodiscard]] Error MapErrorCode(DWORD code) noexcept;
/// @brief Build `NativeStatus` from a Win32 error code preserving the raw code. / Собрать `NativeStatus` из кода Win32 с сохранением сырого кода.
[[nodiscard]] NativeStatus StatusFromErrorCode(DWORD code) noexcept;
/// @brief Reserve address space via `VirtualAlloc(MEM_RESERVE)`. / Зарезервировать адресное пространство через `VirtualAlloc(MEM_RESERVE)`.
[[nodiscard]] Result<void*> VirtualReserve(Size bytes) noexcept;
/// @brief Commit pages via `VirtualAlloc(MEM_COMMIT)`. / Зафиксировать страницы через `VirtualAlloc(MEM_COMMIT)`.
[[nodiscard]] Result<void*> VirtualCommit(void* address, Size bytes,
                                          MemoryProtection protection) noexcept;
/// @brief Decommit pages via `VirtualFree(MEM_DECOMMIT)`. / Освободить физические страницы через `VirtualFree(MEM_DECOMMIT)`.
[[nodiscard]] Error VirtualDecommit(void* address, Size bytes) noexcept;
/// @brief Reserve and commit via `VirtualAlloc(MEM_RESERVE|MEM_COMMIT)`. / Зарезервировать и зафиксировать через `VirtualAlloc`.
[[nodiscard]] Result<void*> VirtualMap(Size bytes, MemoryProtection protection) noexcept;
/// @brief Change protection via `VirtualProtect`. / Изменить защиту через `VirtualProtect`.
[[nodiscard]] Error VirtualProtectPages(void* address, Size bytes,
                                        MemoryProtection protection) noexcept;
/// @brief Release a whole allocation via `VirtualFree(MEM_RELEASE)`. / Освободить всё выделение через `VirtualFree(MEM_RELEASE)`.
[[nodiscard]] Error VirtualRelease(void* address) noexcept;
/// @brief Current Win32 thread id via `GetCurrentThreadId`. / Id текущего потока через `GetCurrentThreadId`.
[[nodiscard]] Uint64 CurrentThreadId() noexcept;
/// @brief Current Win32 process id via `GetCurrentProcessId`. / Id текущего процесса через `GetCurrentProcessId`.
[[nodiscard]] Uint32 CurrentProcessId() noexcept;
/// @brief Raw `QueryPerformanceCounter` value. / Сырое значение `QueryPerformanceCounter`.
[[nodiscard]] Uint64 QueryPerformanceCounterValue() noexcept;
/// @brief Raw `QueryPerformanceFrequency` value. / Сырое значение `QueryPerformanceFrequency`.
[[nodiscard]] Uint64 QueryPerformanceFrequencyValue() noexcept;
/// @brief Read a clock using Win32 primitives. / Прочитать часы средствами Win32.
[[nodiscard]] Result<Timespec> ClockGettime(ClockId clock) noexcept;
/// @brief Wait on address via `WaitOnAddress`; `infinite` selects `INFINITE`. / Ожидание через `WaitOnAddress`; `infinite` выбирает `INFINITE`.
[[nodiscard]] Error WaitOnAddressValue(const Uint32* address, Uint32 expected,
                                       Uint64 timeoutNanoseconds,
                                       bool infinite) noexcept;
/// @brief Wake one waiter via `WakeByAddressSingle`. / Разбудить одного через `WakeByAddressSingle`.
void WakeOneAddress(const Uint32* address) noexcept;
/// @brief Wake all waiters via `WakeByAddressAll`. / Разбудить всех через `WakeByAddressAll`.
void WakeAllAddress(const Uint32* address) noexcept;
/// @brief Fill a buffer via `BCryptGenRandom` or fallback. / Заполнить буфер через `BCryptGenRandom` или фолбэк.
[[nodiscard]] NativeStatus BCryptGenRandomBytes(void* buffer, Size length) noexcept;
/// @brief Sleep exactly/at least the requested nanoseconds via `Sleep`. / Спать не менее заданных наносекунд через `Sleep`.
[[nodiscard]] Error SleepNanoseconds(Uint64 nanoseconds) noexcept;
/// @brief Yield via `SwitchToThread`. / Уступить процессор через `SwitchToThread`.
void SwitchThread() noexcept;
/// @brief System page size from `SYSTEM_INFO`. / Размер страницы из `SYSTEM_INFO`.
[[nodiscard]] Uint64 PageSize() noexcept;
/// @brief Allocation granularity from `SYSTEM_INFO`. / Гранулярность выделения из `SYSTEM_INFO`.
[[nodiscard]] Uint64 Granularity() noexcept;

} // namespace win32
#else
/// @brief Win32 backend placeholder for non-Windows builds.
/// @brief Заглушка Win32-бэкенда для не-Windows сборок.
namespace win32 {
inline constexpr bool kAvailable = false; ///< Win32 backend is not compiled. / Win32-бэкенд не скомпилирован.
} // namespace win32
#endif

// ---------------------------------------------------------------------------
// Portable memory facade / Переносимый фасад памяти
// ---------------------------------------------------------------------------

/// @brief Native page size in bytes (compile-time selected backend).
/// @brief Нативный размер страницы в байтах (бэкенд выбран на компиляции).
///
/// Linux and POSIX query `sysconf(_SC_PAGESIZE)` with a 4096 fallback, Win32
/// reads `SYSTEM_INFO::dwPageSize`, and Emscripten/unsupported targets report
/// the 64 KiB WebAssembly page size. No allocation or synchronization.
///
/// Linux и POSIX запрашивают `sysconf(_SC_PAGESIZE)` с фолбэком 4096, Win32
/// читает `SYSTEM_INFO::dwPageSize`, Emscripten/неподдерживаемые цели сообщают
/// размер страницы WebAssembly 64 КиБ. Без выделений и синхронизации.
[[nodiscard]] Uint64 PageSize() noexcept;

/// @brief Native allocation granularity in bytes.
/// @brief Нативная гранулярность выделения в байтах.
///
/// Equals `PageSize()` on Linux/POSIX, `SYSTEM_INFO::dwAllocationGranularity`
/// on Win32 (typically 64 KiB) and 64 KiB on Emscripten/unsupported targets.
///
/// Равна `PageSize()` в Linux/POSIX, `SYSTEM_INFO::dwAllocationGranularity` в
/// Win32 (обычно 64 КиБ) и 64 КиБ в Emscripten/неподдерживаемых целях.
[[nodiscard]] Uint64 Granularity() noexcept;

/// @brief Map an accessible anonymous private range of page-rounded bytes.
/// @brief Отобразить доступный анонимный приватный диапазон с округлением до страниц.
///
/// `bytes` must be non-zero and must not overflow page rounding. On Linux the
/// mapping is created with the direct `mmap` syscall (`MAP_PRIVATE |
/// MAP_ANONYMOUS`); POSIX uses libc `mmap`; Win32 uses `VirtualAlloc` with
/// `MEM_RESERVE | MEM_COMMIT`. Newly mapped pages read as zero.
///
/// `bytes` должен быть ненулевым и не переполнять округление до страниц. В
/// Linux отображение создаётся прямым вызовом `mmap` (`MAP_PRIVATE |
/// MAP_ANONYMOUS`); POSIX использует libc `mmap`; Win32 — `VirtualAlloc` с
/// `MEM_RESERVE | MEM_COMMIT`. Новые страницы читаются как нули.
[[nodiscard]] Result<void*> MapAnonymous(Size bytes,
                                         MemoryProtection protection = MemoryProtection::ReadWrite) noexcept;

/// @brief Reserve address space without committing physical pages.
/// @brief Зарезервировать адресное пространство без фиксации физических страниц.
///
/// Linux/POSIX create a `PROT_NONE` anonymous mapping (with `MAP_NORESERVE`
/// where available); Win32 calls `VirtualAlloc(MEM_RESERVE, PAGE_NOACCESS)`.
/// Reserved pages are inaccessible until `CommitPages` or `Mapping::Commit`.
/// `bytes` is rounded up to `PageSize()`.
///
/// Linux/POSIX создают анонимное отображение `PROT_NONE` (с `MAP_NORESERVE`,
/// где доступно); Win32 вызывает `VirtualAlloc(MEM_RESERVE, PAGE_NOACCESS)`.
/// Зарезервированные страницы недоступны до `CommitPages`/`Mapping::Commit`.
/// `bytes` округляется вверх до `PageSize()`.
[[nodiscard]] Result<void*> ReservePages(Size bytes) noexcept;

/// @brief Make a reserved range accessible and zero-filled.
/// @brief Сделать зарезервированный диапазон доступным и заполненным нулями.
///
/// On Linux/POSIX this is `mprotect` (reserved `PROT_NONE` pages become
/// accessible; first access faults in zero pages). On Win32 this is
/// `VirtualAlloc(MEM_COMMIT)`. The address must be page aligned and the range
/// must lie inside a previously reserved mapping; fresh commits read as zero.
/// `bytes` is rounded up to `PageSize()` and must be non-zero.
///
/// В Linux/POSIX это `mprotect` (страницы `PROT_NONE` становятся доступными;
/// первое обращение подгружает нулевые страницы). В Win32 это
/// `VirtualAlloc(MEM_COMMIT)`. Адрес должен быть выровнен по странице, диапазон
/// должен лежать внутри ранее зарезервированного отображения; свежая фиксация
/// читается как нули. `bytes` округляется вверх до `PageSize()` и не равен нулю.
[[nodiscard]] Error CommitPages(void* address, Size bytes,
                                MemoryProtection protection = MemoryProtection::ReadWrite) noexcept;

/// @brief Discard physical pages of a committed range and make it inaccessible.
/// @brief Освободить физические страницы диапазона и сделать его недоступным.
///
/// Linux/POSIX apply `madvise(MADV_DONTNEED)` (or platform equivalent) and
/// `mprotect(PROT_NONE)`; Win32 calls `VirtualFree(MEM_DECOMMIT)`. A later
/// `CommitPages` over the same range yields zero bytes again. The reservation
/// stays mapped. `bytes` is rounded up to `PageSize()`.
///
/// Linux/POSIX применяют `madvise(MADV_DONTNEED)` (или платформенный аналог) и
/// `mprotect(PROT_NONE)`; Win32 вызывает `VirtualFree(MEM_DECOMMIT)`.
/// Последующий `CommitPages` того же диапазона снова даёт нули. Резервирование
/// остаётся отображённым. `bytes` округляется вверх до `PageSize()`.
[[nodiscard]] Error DecommitPages(void* address, Size bytes) noexcept;

/// @brief Change access protection of an existing page range.
/// @brief Изменить защиту доступа существующего диапазона страниц.
///
/// Linux/POSIX use `mprotect`; Win32 uses `VirtualProtect` (restoring the old
/// protection because the caller owns lifetime). `address` must be page aligned
/// and `bytes` non-zero (rounded up to `PageSize()`). Unknown protection values
/// return `InvalidArgument`.
///
/// Linux/POSIX используют `mprotect`; Win32 — `VirtualProtect` (старая защита
/// не сохраняется, так как жизненным циклом владеет вызывающий код). `address`
/// должен быть выровнен по странице, `bytes` ненулевой (округляется до
/// `PageSize()`). Неизвестная защита даёт `InvalidArgument`.
[[nodiscard]] Error ProtectPages(void* address, Size bytes,
                                 MemoryProtection protection) noexcept;

/// @brief Apply a non-binding access hint to a page range.
/// @brief Применить необязательную подсказку доступа к диапазону страниц.
///
/// Linux/POSIX use `madvise` with the matching `MADV_*` constant; Win32 and
/// Emscripten/unsupported return `NotSupported`. `address` must be page aligned
/// and `bytes` non-zero (rounded up to `PageSize()`).
///
/// Linux/POSIX используют `madvise` с соответствующим `MADV_*`; Win32 и
/// Emscripten/неподдерживаемые возвращают `NotSupported`. `address` должен быть
/// выровнен по странице, `bytes` ненулевой (округляется до `PageSize()`).
[[nodiscard]] Error AdvisePages(void* address, Size bytes, MemoryAdvice advice) noexcept;

/// @brief Unmap a range created by `MapAnonymous`/`ReservePages`.
/// @brief Снять отображение диапазона, созданного `MapAnonymous`/`ReservePages`.
///
/// Linux/POSIX call `munmap`; Win32 calls `VirtualFree(base, 0, MEM_RELEASE)`
/// which requires `address` to be the allocation base (the byte length is
/// validated but Windows releases the whole reservation). `address` must be
/// non-null and page aligned, `bytes` non-zero rounded up to `PageSize()`.
///
/// Linux/POSIX вызывают `munmap`; Win32 вызывает `VirtualFree(base, 0,
/// MEM_RELEASE)`, требующий базовый адрес выделения (длина проверяется, но
/// Windows освобождает всё резервирование). `address` ненулевой и выровнен по
/// странице, `bytes` ненулевой с округлением до `PageSize()`.
[[nodiscard]] Error ReleasePages(void* address, Size bytes) noexcept;

/// @brief Move-only RAII owner of one contiguous virtual memory mapping.
/// @brief Перемещаемый RAII-владелец одного непрерывного отображения памяти.
///
/// `Create` produces an accessible zeroed anonymous mapping (for example a
/// writable arena); `Reserve` produces an inaccessible reservation that can be
/// selectively committed, decommitted, reprotected and advised. Offsets and
/// lengths passed to range methods must be page-aligned (lengths are rounded up
/// and must be non-zero); ranges must stay inside the mapping. The destructor
/// releases the mapping and ignores errors. Move transfers ownership and leaves
/// the source invalid; copy is deleted.
///
/// `Create` создаёт доступное нулевое анонимное отображение (например,
/// арену); `Reserve` — недоступное резервирование, которое можно выборочно
/// фиксировать, освобождать, менять защиту и применять подсказки. Смещения и
/// длины диапазонов должны быть выровнены по странице (длины округляются вверх
/// и не равны нулю); диапазоны не должны выходить за отображение. Деструктор
/// освобождает отображение, игнорируя ошибки. Перемещение передаёт владение и
/// делает источник недействительным; копирование запрещено.
class Mapping {
public:
    /// @brief Construct an empty invalid mapping. / Создать пустое недействительное отображение.
    Mapping() noexcept;
    /// @brief Release the mapping if still owned. / Освободить отображение, если оно ещё принадлежит объекту.
    ~Mapping() noexcept;
    /// @brief Transfer ownership from `other`. / Передать владение от `other`.
    Mapping(Mapping&& other) noexcept;
    /// @brief Release current mapping and take ownership from `other`. / Освободить текущее и забрать владение у `other`.
    Mapping& operator=(Mapping&& other) noexcept;
    Mapping(const Mapping&) = delete;
    Mapping& operator=(const Mapping&) = delete;

    /// @brief Create an accessible zeroed anonymous mapping of at least `bytes`.
    /// @brief Создать доступное нулевое анонимное отображение не менее `bytes` байт.
    [[nodiscard]] static Result<Mapping> Create(Size bytes,
                                                MemoryProtection protection = MemoryProtection::ReadWrite) noexcept;

    /// @brief Reserve inaccessible address space of at least `bytes`.
    /// @brief Зарезервировать недоступное адресное пространство не менее `bytes` байт.
    [[nodiscard]] static Result<Mapping> Reserve(Size bytes) noexcept;

    /// @brief Commit/access a page-aligned subrange. / Зафиксировать доступ к выровненному поддиапазону.
    [[nodiscard]] Error Commit(Size offset, Size bytes,
                               MemoryProtection protection = MemoryProtection::ReadWrite) noexcept;
    /// @brief Discard and make inaccessible a page-aligned subrange. / Отбросить и закрыть выровненный поддиапазон.
    [[nodiscard]] Error Decommit(Size offset, Size bytes) noexcept;
    /// @brief Change protection of a page-aligned subrange. / Изменить защиту выровненного поддиапазона.
    [[nodiscard]] Error Protect(Size offset, Size bytes, MemoryProtection protection) noexcept;
    /// @brief Change protection of the whole mapping. / Изменить защиту всего отображения.
    [[nodiscard]] Error ProtectAll(MemoryProtection protection) noexcept;
    /// @brief Apply access advice; `bytes == 0` selects the remainder. / Применить подсказку; `bytes == 0` выбирает остаток.
    [[nodiscard]] Error Advise(MemoryAdvice advice, Size offset = 0, Size bytes = 0) noexcept;
    /// @brief Release the mapping; idempotent. / Освободить отображение; идемпотентно.
    [[nodiscard]] Error Release() noexcept;

    /// @brief True while the mapping is owned. / Истина, пока отображение принадлежит объекту.
    [[nodiscard]] bool IsValid() const noexcept { return valid_; }
    /// @brief Boolean conversion equivalent to `IsValid()`. / Булево преобразование, эквивалентное `IsValid()`.
    explicit operator bool() const noexcept { return valid_; }
    /// @brief Base address or null when invalid. / Базовый адрес или null для недействительного.
    [[nodiscard]] void* Data() noexcept { return valid_ ? base_ : nullptr; }
    /// @brief Const base address or null when invalid. / Константный базовый адрес или null для недействительного.
    [[nodiscard]] const void* Data() const noexcept { return valid_ ? base_ : nullptr; }
    /// @brief Page-rounded mapping size in bytes. / Размер отображения в байтах, округлённый до страниц.
    [[nodiscard]] Size ByteSize() const noexcept { return size_; }
    /// @brief Last error recorded by this object. / Последняя ошибка, записанная объектом.
    [[nodiscard]] Error LastError() const noexcept { return lastError_; }

private:
    void* base_ = nullptr;          ///< Native base address or null. / Нативный базовый адрес или null.
    Size size_ = 0;                 ///< Page-rounded size in bytes. / Размер в байтах, округлённый до страниц.
    Error lastError_ = Error::None; ///< Last mapped error. / Последняя отображённая ошибка.
    bool valid_ = false;            ///< Ownership flag. / Флаг владения.
};

// ---------------------------------------------------------------------------
// Portable thread, time and random helpers / Переносимые помощники потоков, времени и случайности
// ---------------------------------------------------------------------------

/// @brief Native thread identifier type. / Тип нативного идентификатора потока.
using ThreadId = Uint64;

/// @brief Return the current thread identifier (always > 0 on supported systems).
/// @brief Вернуть идентификатор текущего потока (всегда > 0 в поддерживаемых системах).
///
/// Linux uses raw `gettid`; Win32 uses `GetCurrentThreadId`; POSIX uses
/// `pthread_threadid_np`/`pthread_getthreadid_np` when available or a stable
/// pthread identity fallback. Emscripten/unsupported returns 1.
///
/// Linux использует сырой `gettid`; Win32 — `GetCurrentThreadId`; POSIX —
/// `pthread_threadid_np`/`pthread_getthreadid_np`, где доступно, или
/// стабильный фолбэк по pthread. Emscripten/неподдерживаемые возвращают 1.
[[nodiscard]] ThreadId CurrentThreadId() noexcept;

/// @brief Return the current process identifier.
/// @brief Вернуть идентификатор текущего процесса.
///
/// Linux uses raw `getpid`, POSIX uses `getpid`, Win32 uses
/// `GetCurrentProcessId`; Emscripten/unsupported returns 1.
///
/// Linux использует сырой `getpid`, POSIX — `getpid`, Win32 —
/// `GetCurrentProcessId`; Emscripten/неподдерживаемые возвращают 1.
[[nodiscard]] Uint64 CurrentProcessId() noexcept;

/// @brief Yield the current time slice to another runnable thread.
/// @brief Уступить текущий квант другому готовому потоку.
///
/// Linux uses raw `sched_yield`, POSIX uses `sched_yield`, Win32 uses
/// `SwitchToThread`, unsupported targets perform a compiler barrier.
///
/// Linux использует сырой `sched_yield`, POSIX — `sched_yield`, Win32 —
/// `SwitchToThread`, неподдерживаемые цели выполняют барьер компилятора.
#pragma push_macro("Yield")
#undef Yield
void Yield() noexcept;
#pragma pop_macro("Yield")

/// @brief Sleep for at least `nanoseconds` nanoseconds.
/// @brief Спать не менее `nanoseconds` наносекунд.
///
/// Linux retries raw `nanosleep` on `EINTR` with the remaining time; POSIX
/// uses libc `nanosleep` with the same retry; Win32 uses `Sleep` with
/// millisecond rounding up (sub-millisecond sleeps round to 0 or 1 ms as
/// documented in `nt.cpp`). Emscripten/unsupported return `NotSupported`.
///
/// Linux повторяет сырой `nanosleep` при `EINTR` с остатком времени; POSIX
/// использует libc `nanosleep` с тем же повтором; Win32 использует `Sleep` с
/// округлением вверх до миллисекунд. Emscripten/неподдерживаемые возвращают
/// `NotSupported`.
[[nodiscard]] Error SleepNs(Uint64 nanoseconds) noexcept;

/// @brief Read a clock through the selected native backend.
/// @brief Прочитать часы через выбранный нативный бэкенд.
///
/// Linux calls raw `clock_gettime`, POSIX calls libc `clock_gettime` (vDSO on
/// Linux-like systems), Win32 uses `GetSystemTimePreciseAsFileTime` for
/// `Realtime` and `QueryPerformanceCounter` for `Monotonic`/`BootTime`
/// (converted to epoch-independent nanoseconds). Emscripten/unsupported return
/// `NotSupported`.
///
/// Linux вызывает сырой `clock_gettime`, POSIX — libc `clock_gettime` (vDSO в
/// Linux-подобных системах), Win32 использует `GetSystemTimePreciseAsFileTime`
/// для `Realtime` и `QueryPerformanceCounter` для `Monotonic`/`BootTime`
/// (переводится в наносекунды). Emscripten/неподдерживаемые возвращают
/// `NotSupported`.
[[nodiscard]] Result<Timespec> ClockGettime(ClockId clock = ClockId::Monotonic) noexcept;

/// @brief Read a clock and return total nanoseconds since its epoch.
/// @brief Прочитать часы и вернуть суммарные наносекунды от эпохи.
///
/// Returns `Overflow` if seconds would overflow a signed 64-bit nanosecond
/// count (for example far-future realtime values). Prefer this for monotonic
/// deadlines and benchmark timing.
///
/// Возвращает `Overflow`, если секунды переполнят знаковое 64-битное число
/// наносекунд (например, далёкое будущее realtime). Удобно для монотонных
/// дедлайнов и замеров.
[[nodiscard]] Result<Uint64> ClockGettimeNanoseconds(ClockId clock = ClockId::Monotonic) noexcept;

/// @brief Fill `buffer` with cryptographic-quality random bytes.
/// @brief Заполнить `buffer` криптографически стойкими случайными байтами.
///
/// Linux uses raw `getrandom` (restarting on `EINTR` until the whole buffer is
/// filled); POSIX uses `getrandom`, `arc4random_buf`, `getentropy` or
/// `/dev/urandom`; Win32 uses `BCryptGenRandom` or the documented fallback.
/// Returns `InvalidArgument` for null buffer with non-zero length, `None` with
/// size 0 for empty requests, and mapped native errors otherwise.
///
/// Linux использует сырой `getrandom` (повторяя при `EINTR` до заполнения
/// всего буфера); POSIX — `getrandom`, `arc4random_buf`, `getentropy` или
/// `/dev/urandom`; Win32 — `BCryptGenRandom` или документированный фолбэк.
/// Возвращает `InvalidArgument` для null-буфера при ненулевой длине, `None` с
/// размером 0 для пустого запроса и отображённые нативные ошибки иначе.
[[nodiscard]] Result<Size> GetRandomBytes(void* buffer, Size bytes) noexcept;

// ---------------------------------------------------------------------------
// Portable futex wrapper / Переносимый futex
// ---------------------------------------------------------------------------

/// @brief Portable low-level futex wait preserving raw backend status.
/// @brief Переносимое низкоуровневое ожидание futex с сохранением сырого статуса.
///
/// Linux calls raw `FUTEX_WAIT[_PRIVATE]`; Win32 uses `WaitOnAddress` (private
/// flag is ignored); POSIX fallback returns `NotSupported` (use `Futex` class
/// for a portable wait); Emscripten/unsupported returns `NotSupported`.
/// `timeout` is relative; null waits indefinitely. On Linux `EAGAIN` maps to
/// `WouldBlock`, `ETIMEDOUT` to `TimedOut`, `EINTR` to `Interrupted`, and
/// `rawCode` holds the negative errno.
///
/// Linux вызывает сырой `FUTEX_WAIT[_PRIVATE]`; Win32 использует
/// `WaitOnAddress` (флаг private игнорируется); POSIX-фолбэк возвращает
/// `NotSupported` (для переносимого ожидания используйте класс `Futex`);
/// Emscripten/неподдерживаемые возвращают `NotSupported`. `timeout` —
/// относительный; null означает бесконечное ожидание. В Linux `EAGAIN`
/// отображается в `WouldBlock`, `ETIMEDOUT` в `TimedOut`, `EINTR` в
/// `Interrupted`, `rawCode` содержит отрицательный errno.
[[nodiscard]] NativeStatus FutexWait(Uint32* address, Uint32 expected,
                                     const Timespec* timeout = nullptr,
                                     bool isPrivate = true) noexcept;

/// @brief Portable low-level futex wake returning the count woken.
/// @brief Переносимое низкоуровневое пробуждение futex с числом разбуженных.
///
/// Linux calls raw `FUTEX_WAKE[_PRIVATE]`; Win32 uses
/// `WakeByAddressSingle`/`WakeByAddressAll` and returns `1` or `0xFFFFFFFF`
/// as a best-effort count; POSIX/unsupported return `NotSupported`.
///
/// Linux вызывает сырой `FUTEX_WAKE[_PRIVATE]`; Win32 использует
/// `WakeByAddressSingle`/`WakeByAddressAll` и возвращает `1` или `0xFFFFFFFF`
/// как приблизительное число; POSIX/неподдерживаемые возвращают
/// `NotSupported`.
[[nodiscard]] Result<Uint32> FutexWake(Uint32* address, Uint32 count = 1,
                                       bool isPrivate = true) noexcept;

/// @brief Portable futex requeue wrapper.
/// @brief Переносимая обёртка перестановки futex.
///
/// Linux calls `FUTEX_REQUEUE[_PRIVATE]`; other backends return `NotSupported`.
/// On success `rawCode` holds the number of woken/requeued waiters.
///
/// Linux вызывает `FUTEX_REQUEUE[_PRIVATE]`; остальные бэкенды возвращают
/// `NotSupported`. При успехе `rawCode` содержит число разбуженных/переставленных
/// ожидающих.
[[nodiscard]] NativeStatus FutexRequeue(Uint32* address, Uint32 wakeCount,
                                        Uint32 requeueCount, Uint32* newAddress,
                                        bool isPrivate = true) noexcept;

/// @brief Portable compare-and-requeue futex wrapper.
/// @brief Переносимая обёртка compare-and-requeue futex.
///
/// Linux calls `FUTEX_CMP_REQUEUE[_PRIVATE]` with `compareValue`; other
/// backends return `NotSupported`.
///
/// Linux вызывает `FUTEX_CMP_REQUEUE[_PRIVATE]` со значением `compareValue`;
/// остальные бэкенды возвращают `NotSupported`.
[[nodiscard]] NativeStatus FutexCompareRequeue(
    Uint32* address, Uint32 wakeCount, Uint32 requeueCount,
    Uint32 compareValue, Uint32* newAddress, bool isPrivate = true) noexcept;

// ---------------------------------------------------------------------------
// Portable synchronization primitives / Переносимые примитивы синхронизации
// ---------------------------------------------------------------------------

/// @brief Portable futex-like word with wait/wake operations.
/// @brief Переносимое futex-подобное слово с операциями ожидания/пробуждения.
///
/// On Linux the word is an atomic 32-bit value waited/woken through raw
/// futex syscalls (`FUTEX_WAIT_PRIVATE`/`FUTEX_WAKE_PRIVATE`). On Win32 it
/// uses `WaitOnAddress`/`WakeByAddress*`. On the POSIX fallback it uses an
/// internal `pthread_mutex_t`/`pthread_cond_t` pair (the word is protected by
/// the internal mutex) because POSIX does not guarantee futex. Unsupported
/// targets use an atomic spin/yield fallback and `SleepNs` is unavailable, so
/// waiting may spin. Copy is deleted; moving is allowed only when no thread is
/// concurrently waiting on or updating `other`. The destructor is trivial on
/// Linux/Win32; POSIX destroys its pthread objects.
///
/// В Linux слово — атомарное 32-битное значение, ожидание/пробуждение через
/// сырые вызовы futex (`FUTEX_WAIT_PRIVATE`/`FUTEX_WAKE_PRIVATE`). В Win32
/// используются `WaitOnAddress`/`WakeByAddress*`. В POSIX-фолбэке —
/// внутренняя пара `pthread_mutex_t`/`pthread_cond_t` (слово защищено
/// внутренним мьютексом), так как POSIX не гарантирует futex. На
/// неподдерживаемых целях используется атомарный spin/yield-фолбэк. Копирование
/// запрещено; перемещение допустимо только без одновременного ожидания или
/// обновления `other`. Деструктор тривиален в Linux/Win32; POSIX уничтожает
/// свои pthread-объекты.
class alignas(64) Futex {
public:
    /// @brief Construct a futex word initialized to zero. / Создать слово futex, инициализированное нулём.
    Futex() noexcept;
    /// @brief Destroy backend resources (POSIX pthread objects). / Уничтожить ресурсы бэкенда (pthread-объекты в POSIX).
    ~Futex() noexcept;
    /// @brief Move word state; `other` is reset to zero. / Переместить состояние; `other` сбрасывается в ноль.
    Futex(Futex&& other) noexcept;
    /// @brief Move-assign word state; `other` is reset to zero. / Переместить с присваиванием; `other` сбрасывается в ноль.
    Futex& operator=(Futex&& other) noexcept;
    Futex(const Futex&) = delete;
    Futex& operator=(const Futex&) = delete;

    /// @brief Atomically load the word with acquire semantics. / Атомарно прочитать слово с acquire.
    [[nodiscard]] Uint32 Value() const noexcept;
    /// @brief Atomically store the word with release semantics. / Атомарно записать слово с release.
    void SetValue(Uint32 value) noexcept;
    /// @brief Atomically exchange the word and return the old value. / Атомарно заменить слово и вернуть старое значение.
    [[nodiscard]] Uint32 Exchange(Uint32 value) noexcept;
    /// @brief Weak/strong CAS loop; updates `expected` on failure. / CAS-цикл; обновляет `expected` при неудаче.
    [[nodiscard]] bool CompareExchange(Uint32& expected, Uint32 desired) noexcept;
    /// @brief Atomically add `value` and return the previous word. / Атомарно прибавить `value` и вернуть прежнее слово.
    [[nodiscard]] Uint32 FetchAdd(Uint32 value) noexcept;

    /// @brief Block while the word equals `expected` (spurious wakeups allowed).
    /// @brief Блокироваться, пока слово равно `expected` (допустимы ложные пробуждения).
    ///
    /// Returns `None` when woken, `WouldBlock` if the word already differed on
    /// Linux, `Interrupted` on signal, or a mapped backend error.
    ///
    /// Возвращает `None` при пробуждении, `WouldBlock` в Linux, если слово уже
    /// отличалось, `Interrupted` при сигнале или отображённую ошибку бэкенда.
    [[nodiscard]] Error Wait(Uint32 expected) noexcept;

    /// @brief Block while equal to `expected`, bounded by a relative timeout.
    /// @brief Блокироваться при равенстве `expected` с относительным таймаутом.
    ///
    /// `timeoutNanoseconds == 0` polls once without blocking. Returns
    /// `TimedOut` when the timeout elapsed, `None` when woken, or another
    /// mapped error.
    ///
    /// `timeoutNanoseconds == 0` проверяет один раз без блокировки. Возвращает
    /// `TimedOut` по истечении таймаута, `None` при пробуждении или иную
    /// отображённую ошибку.
    [[nodiscard]] Error WaitFor(Uint32 expected, Uint64 timeoutNanoseconds) noexcept;

    /// @brief Wake at most one waiter and return the native wake count. / Разбудить не более одного ожидающего и вернуть нативное число.
    [[nodiscard]] Uint32 WakeOne() noexcept;
    /// @brief Wake all waiters and return the native wake count. / Разбудить всех ожидающих и вернуть нативное число.
    [[nodiscard]] Uint32 WakeAll() noexcept;

private:
#if FTL_NT_POSIX
    pthread_mutex_t mutex_;
    pthread_cond_t condition_;
    Uint32 word_ = 0;
#else
    alignas(64) Atomic<Uint32> word_{0};
#endif
};

/// @brief Portable non-recursive mutex built on the selected native backend.
/// @brief Переносимый нерекурсивный мьютекс на выбранном нативном бэкенде.
///
/// Linux uses a three-state atomic word (`0` unlocked, `1` locked without
/// waiters, `2` locked with waiters) and raw private futex waits/wakes with a
/// short spin before blocking. Win32 uses the same algorithm with
/// `WaitOnAddress`/`WakeByAddressSingle`. POSIX fallback wraps
/// `pthread_mutex_t`. Copy is deleted; move transfers ownership of an unlocked
/// mutex (moving a locked mutex is undefined). The destructor destroys POSIX
/// pthread resources. No heap allocation or hidden global lock.
///
/// Linux использует трёхсостояние атомарного слова (`0` свободен, `1` занят без
/// ожидающих, `2` занят с ожидающими) и сырые приватные futex-ожидания с
/// коротким spin до блокировки. Win32 использует тот же алгоритм с
/// `WaitOnAddress`/`WakeByAddressSingle`. POSIX-фолбэк оборачивает
/// `pthread_mutex_t`. Копирование запрещено; перемещение передаёт владение
/// незаблокированным мьютексом (перемещение заблокированного — UB). Деструктор
/// освобождает POSIX-ресурсы. Без выделения памяти и скрытой глобальной
/// блокировки.
class alignas(64) Mutex {
public:
    /// @brief Construct an unlocked mutex. / Создать незаблокированный мьютекс.
    Mutex() noexcept;
    /// @brief Destroy backend mutex resources. / Уничтожить ресурсы мьютекса.
    ~Mutex() noexcept;
    /// @brief Move an unlocked mutex; `other` becomes unlocked. / Переместить незаблокированный мьютекс; `other` становится свободным.
    Mutex(Mutex&& other) noexcept;
    /// @brief Move-assign an unlocked mutex; `other` becomes unlocked. / Переместить с присваиванием; `other` становится свободным.
    Mutex& operator=(Mutex&& other) noexcept;
    Mutex(const Mutex&) = delete;
    Mutex& operator=(const Mutex&) = delete;

    /// @brief Acquire the mutex, blocking when contended. / Захватить мьютекс, блокируясь при конкуренции.
    void lock() noexcept;
    /// @brief Try to acquire without blocking. / Попытаться захватить без блокировки.
    /// @return True if acquired. / Истина, если мьютекс захвачен.
    [[nodiscard]] bool try_lock() noexcept;
    /// @brief Release the mutex (must be owned by the caller). / Освободить мьютекс (должен принадлежать вызывающему).
    void unlock() noexcept;

private:
#if FTL_NT_POSIX
    pthread_mutex_t mutex_;
#else
    void LockSlow() noexcept;
    alignas(64) Atomic<Uint32> state_{0};
#endif
};

/// @brief Scoped RAII lock guard for `ftl::nt::Mutex`.
/// @brief RAII-защита области видимости для `ftl::nt::Mutex`.
class LockGuard {
public:
    /// @brief Lock `mutex` in the constructor. / Захватить `mutex` в конструкторе.
    explicit LockGuard(Mutex& mutex) noexcept : mutex_(mutex) { mutex_.lock(); }
    /// @brief Unlock the mutex in the destructor. / Освободить мьютекс в деструкторе.
    ~LockGuard() noexcept { mutex_.unlock(); }
    LockGuard(const LockGuard&) = delete;
    LockGuard& operator=(const LockGuard&) = delete;
    LockGuard(LockGuard&&) = delete;
    LockGuard& operator=(LockGuard&&) = delete;

private:
    Mutex& mutex_;
};

/// @brief Portable condition variable (Mesa-style sequence futex).
/// @brief Переносимая условная переменная (последовательный futex).
///
/// Notifications increment an internal sequence word and wake waiters. `Wait`
/// captures the sequence while holding the user mutex, releases the mutex,
/// waits on the sequence and reacquires the mutex. `NotifyOne`/`NotifyAll` may
/// be called with or without the mutex held; holding it is recommended to avoid
/// lost notifications between a predicate check and `Wait`. Allows spurious
/// wakeups. WaitFor uses monotonic deadlines and returns `TimedOut` when no
/// notification arrives.
///
/// Уведомления увеличивают внутреннее слово последовательности и будят
/// ожидающих. `Wait` запоминает последовательность под пользовательским
/// мьютексом, отпускает мьютекс, ждёт изменения последовательности и снова
/// захватывает мьютекс. `NotifyOne`/`NotifyAll` можно вызывать с мьютексом и
/// без него; удержание мьютекса рекомендуется, чтобы не потерять уведомление
/// между проверкой условия и `Wait`. Допускаются ложные пробуждения. WaitFor
/// использует монотонный дедлайн и возвращает `TimedOut`, если уведомление не
/// пришло.
class ConditionVariable {
public:
    /// @brief Construct a condition variable with sequence zero. / Создать условную переменную с нулевой последовательностью.
    ConditionVariable() noexcept;
    /// @brief Destroy backend resources. / Уничтожить ресурсы бэкенда.
    ~ConditionVariable() noexcept;
    ConditionVariable(const ConditionVariable&) = delete;
    ConditionVariable& operator=(const ConditionVariable&) = delete;
    /// @brief Move sequence state; `other` must not be in use. / Переместить состояние; `other` не должен использоваться.
    ConditionVariable(ConditionVariable&& other) noexcept;
    /// @brief Move-assign sequence state. / Переместить с присваиванием.
    ConditionVariable& operator=(ConditionVariable&& other) noexcept;

    /// @brief Wake one waiting thread. / Разбудить один ожидающий поток.
    void NotifyOne() noexcept;
    /// @brief Wake all waiting threads. / Разбудить все ожидающие потоки.
    void NotifyAll() noexcept;
    /// @brief Atomically release `mutex` and wait for a notification. / Атомарно отпустить `mutex` и ждать уведомления.
    void Wait(Mutex& mutex) noexcept;
    /// @brief Wait with a relative monotonic timeout; returns `TimedOut` on timeout. / Ждать с таймаутом; возвращает `TimedOut` при истечении.
    [[nodiscard]] Error WaitFor(Mutex& mutex, Uint64 timeoutNanoseconds) noexcept;

private:
    Futex sequence_; ///< Notification sequence word. / Слово последовательности уведомлений.
};

// ---------------------------------------------------------------------------
// Native allocator / Нативный аллокатор
// ---------------------------------------------------------------------------

/// @brief Thread-safe native memory allocator with size-class slabs and direct mappings.
/// @brief Потокобезопасный нативный аллокатор со слабами классов и прямыми отображениями.
///
/// The allocator is built directly on the selected backend memory primitives
/// (raw Linux `mmap`/`munmap` on Linux, libc `mmap` on POSIX, `VirtualAlloc`
/// on Win32). Payload never goes through `malloc`/CRT.
///
/// Small allocations (size <= `kMaxSmallSize`, alignment <= 16) come from
/// 64 KiB slabs split into fixed-size blocks of 16 size classes
/// (16..4096 usable bytes). Each block carries a 16-byte live/freed header;
/// free blocks are kept in intrusive per-class free lists protected by a
/// per-class `ftl::nt::Mutex`. Large allocations, or any allocation requiring
/// alignment > 16, use a dedicated native mapping with a 64-byte header that
/// records the mapping base/length and links the block into a live list (freed
/// by the destructor if leaked). Slabs stay mapped until the allocator is
/// destroyed, which keeps headers of freed small blocks readable for safe
/// double-free detection.
///
/// Failure handling: zero-size `Allocate` allocates the smallest class and
/// returns a unique pointer; `Reallocate(pointer, 0)` frees and returns null.
/// Allocation failure returns null and increments `failedAllocations` without
/// throwing. Size/alignment arithmetic is checked for overflow; non-power-of-two
/// alignments are rejected (alignment 0 or < 16 is normalized to 16). Alignment
/// greater than 16 is satisfied by direct mappings.
///
/// Double-free safety: immediate double-free of a small block is detected via
/// its header magic and counted in `Stats::doubleFrees` without corrupting the
/// free list. Immediate double-free of a large block is detected through a
/// fixed-size direct-mapped quarantine of recently freed large user pointers
/// before any unmapped header is touched; entries are cleared when the address
/// range is reused. A hash collision with later large frees can evict an old
/// quarantine entry, so only the most recent window is guaranteed. Double-free
/// after a block has been reallocated to another caller (ABA) cannot be
/// distinguished by any allocator without external handles; the same applies
/// to invalid pointers not produced by this allocator, which remain caller
/// errors.
///
/// Page operations: `ReservePages`, `CommitPages`, `DecommitPages`,
/// `ProtectPages` and `ReleasePages` expose page-granular reserve/commit/
/// decommit/protect/release through the same native backend (and delegate to
/// the portable facade functions of the same names).
///
/// Threading and scaling: all shared state is per-instance; distinct allocator
/// instances never contend or share locks. Small allocation/free paths take one
/// per-class mutex; large allocation/free takes the large-list mutex only to
/// link/unlink. Moving or destroying an allocator requires exclusive access
/// (no concurrent operations on that instance).
///
/// Аллокатор построен напрямую на примитивах памяти выбранного бэкенда (сырые
/// `mmap`/`munmap` в Linux, libc `mmap` в POSIX, `VirtualAlloc` в Win32).
/// Полезная нагрузка никогда не проходит через `malloc`/CRT.
///
/// Малые выделения (размер <= `kMaxSmallSize`, выравнивание <= 16) берутся из
/// слабов по 64 КиБ, разбитых на блоки фиксированного размера 16 классов
/// (16..4096 полезных байт). Каждый блок имеет 16-байтный заголовок
/// live/freed; свободные блоки хранятся во встроенных списках свободных блоков
/// класса под защитой `ftl::nt::Mutex` класса. Большие выделения и любое
/// выравнивание > 16 используют отдельное нативное отображение с 64-байтным
/// заголовком, хранящим базу/длину отображения и связывающим блок со списком
/// живых (деструктор освобождает утечки). Слабы остаются отображёнными до
/// уничтожения аллокатора, поэтому заголовки освобождённых малых блоков
/// остаются читаемыми для безопасного обнаружения двойного освобождения.
///
/// Ошибки: `Allocate(0)` выделяет минимальный класс и возвращает уникальный
/// указатель; `Reallocate(pointer, 0)` освобождает и возвращает null. При
/// нехватке памяти возвращается null и увеличивается `failedAllocations`, без
/// исключений. Арифметика размеров/выравнивания проверяется на переполнение;
/// выравнивание не степени двойки отклоняется (0 или < 16 приводится к 16).
/// Выравнивание > 16 обеспечивается прямыми отображениями.
///
/// Безопасность двойного освобождения: немедленное повторное освобождение
/// малого блока определяется по магии заголовка и учитывается в
/// `Stats::doubleFrees` без порчи списка. Для большого блока немедленное
/// повторное освобождение определяется прямым отображением недавно
/// освобождённых указателей до чтения уже снятого заголовка; записи очищаются
/// при повторном использовании диапазона. Двойное освобождение после повторной
/// выдачи блока другому вызывающему (ABA) неразличимо без внешних дескрипторов;
/// это же относится к чужим указателям, которые остаются ошибкой вызывающего.
///
/// Операции со страницами: `ReservePages`, `CommitPages`, `DecommitPages`,
/// `ProtectPages`, `ReleasePages` предоставляют постраничное
/// резервирование/фиксацию/освобождение/защиту/возврат через тот же бэкенд.
///
/// Потоки и масштабирование: всё разделяемое состояние принадлежит экземпляру;
/// разные экземпляры не конкурируют и не делят блокировки. Малые выделение и
/// освобождение берут одну блокировку класса; большие — блокировку списка
/// живых только для включения/исключения. Перемещение и уничтожение требуют
/// эксклюзивного доступа (без одновременных операций над экземпляром).
class NativeAllocator {
public:
    static constexpr Size kDefaultAlignment = 16; ///< Default alignment (max_align_t-like). / Выравнивание по умолчанию.
    static constexpr Uint32 kSizeClassCount = 16; ///< Number of small size classes. / Число малых классов размера.
    static constexpr Uint32 kLargeClass = kSizeClassCount; ///< Sentinel class for direct mappings. / Класс-маркер прямых отображений.
    static constexpr Size kMaxSmallSize = 4096;   ///< Largest small allocation size. / Максимальный размер малого выделения.

    /// @brief Snapshot of allocator counters (relaxed atomics). / Снимок счётчиков аллокатора (relaxed-атомики).
    struct Stats {
        Uint64 allocations = 0;       ///< Successful allocation calls. / Успешные вызовы выделения.
        Uint64 deallocations = 0;     ///< Successful deallocation calls. / Успешные вызовы освобождения.
        Uint64 failedAllocations = 0; ///< Failed allocation calls. / Неудачные вызовы выделения.
        Uint64 doubleFrees = 0;       ///< Detected duplicate/invalid frees. / Обнаруженные повторные/некорректные освобождения.
        Uint64 liveSmallBlocks = 0;   ///< Currently live small blocks. / Текущие живые малые блоки.
        Uint64 liveLargeBlocks = 0;   ///< Currently live large mappings. / Текущие живые большие отображения.
        Uint64 liveSmallBytes = 0;    ///< Sum of usable bytes in live small blocks. / Сумма полезных байт живых малых блоков.
        Uint64 liveLargeBytes = 0;    ///< Sum of requested bytes in live large mappings. / Сумма запрошенных байт живых больших отображений.
        Uint64 slabCount = 0;         ///< Mapped 64 KiB slabs. / Отображённые слабы по 64 КиБ.
        Uint64 mappedBytes = 0;       ///< Bytes mapped for slabs plus live large mappings. / Байты слабов и живых больших отображений.
        Uint64 freeSmallBlocks = 0;   ///< Free blocks currently available in slabs. / Свободные блоки в слабах.
    };

    /// @brief Construct an empty allocator owning no mappings. / Создать пустой аллокатор без отображений.
    NativeAllocator() noexcept;
    /// @brief Release all slabs and any still-live large mappings. / Освободить все слабы и живые большие отображения.
    ~NativeAllocator() noexcept;
    NativeAllocator(const NativeAllocator&) = delete;
    NativeAllocator& operator=(const NativeAllocator&) = delete;
    /// @brief Move ownership; `other` becomes empty. / Переместить владение; `other` становится пустым.
    NativeAllocator(NativeAllocator&& other) noexcept;
    /// @brief Release current state and move ownership from `other`. / Освободить текущее состояние и забрать владение у `other`.
    NativeAllocator& operator=(NativeAllocator&& other) noexcept;

    /// @brief Allocate at least `bytes` bytes with the requested alignment.
    /// @brief Выделить не менее `bytes` байт с запрошенным выравниванием.
    ///
    /// @param bytes Requested size; zero allocates the minimum class. / Запрошенный размер; ноль даёт минимальный класс.
    /// @param alignment Power-of-two alignment; 0 or values < 16 normalize to 16. / Выравнивание степени двойки; 0 или < 16 приводятся к 16.
    /// @return Aligned pointer, or null on OOM/invalid alignment/overflow. / Выровненный указатель или null при OOM/неверном выравнивании/переполнении.
    [[nodiscard]] void* Allocate(Size bytes, Size alignment = kDefaultAlignment) noexcept;

    /// @brief Allocate and zero exactly the requested bytes.
    /// @brief Выделить и обнулить ровно запрошенные байты.
    [[nodiscard]] void* AllocateZeroed(Size bytes, Size alignment = kDefaultAlignment) noexcept;

    /// @brief Free a pointer returned by this allocator (nullptr is ignored).
    /// @brief Освободить указатель этого аллокатора (nullptr игнорируется).
    ///
    /// Immediate double-free is detected and counted without corrupting state.
    /// Passing a foreign pointer is invalid; passing a pointer already freed and
    /// later reallocated has ABA semantics.
    ///
    /// Немедленное двойное освобождение обнаруживается и учитывается без порчи
    /// состояния. Чужой указатель недопустим; повторно выданный адрес имеет
    /// ABA-семантику.
    void Deallocate(void* pointer) noexcept;

    /// @brief Resize an allocation, preserving data on success.
    /// @brief Изменить размер выделения, сохраняя данные при успехе.
    ///
    /// `pointer == nullptr` behaves like `Allocate(newBytes, alignment)`;
    /// `newBytes == 0` frees `pointer` and returns null. On failure returns
    /// null and leaves the original allocation untouched. The copy uses the
    /// smaller of the old usable size and `newBytes`; extra bytes are not
    /// zeroed. Growth within the same small class may return the same pointer.
    ///
    /// `pointer == nullptr` ведёт себя как `Allocate(newBytes, alignment)`;
    /// `newBytes == 0` освобождает указатель и возвращает null. При ошибке
    /// возвращает null, исходное выделение остаётся нетронутым. Копируется
    /// минимум из старого доступного размера и `newBytes`; хвост не
    /// обнуляется. Рост в пределах того же малого класса может вернуть тот же
    /// указатель.
    [[nodiscard]] void* Reallocate(void* pointer, Size newBytes,
                                   Size alignment = kDefaultAlignment) noexcept;

    /// @brief Read a consistent-enough snapshot of atomic counters. / Прочитать снимок атомарных счётчиков.
    [[nodiscard]] Stats GetStats() const noexcept;
    /// @brief Sum of live small usable bytes and live large requested bytes. / Сумма живых малых полезных и больших запрошенных байт.
    [[nodiscard]] Uint64 LiveBytes() const noexcept;
    /// @brief True when no live small or large allocations remain. / Истина, если нет живых малых и больших выделений.
    [[nodiscard]] bool IsEmpty() const noexcept;

    /// @brief Size class for `bytes`: 0..15 or `kLargeClass` for direct mappings.
    /// @brief Класс размера для `bytes`: 0..15 или `kLargeClass` для прямых отображений.
    [[nodiscard]] static Uint32 ClassifySize(Size bytes) noexcept;
    /// @brief Usable bytes for class 0..15, or 0 for invalid/large. / Полезные байты класса 0..15 или 0 для неверного/большого.
    [[nodiscard]] static Size UsableSizeForClass(Uint32 classIndex) noexcept;

    /// @brief Portable page size (same as `ftl::nt::PageSize`). / Размер страницы (как `ftl::nt::PageSize`).
    [[nodiscard]] static Uint64 PageSize() noexcept;
    /// @brief Reserve pages via native backend (same as `ftl::nt::ReservePages`). / Зарезервировать страницы через нативный бэкенд.
    [[nodiscard]] static Result<void*> ReservePages(Size bytes) noexcept;
    /// @brief Commit/access pages via native backend. / Зафиксировать/сделать доступными страницы.
    [[nodiscard]] static Error CommitPages(void* address, Size bytes,
                                           MemoryProtection protection = MemoryProtection::ReadWrite) noexcept;
    /// @brief Decommit pages via native backend. / Освободить физические страницы.
    [[nodiscard]] static Error DecommitPages(void* address, Size bytes) noexcept;
    /// @brief Change page protection via native backend. / Изменить защиту страниц.
    [[nodiscard]] static Error ProtectPages(void* address, Size bytes,
                                            MemoryProtection protection) noexcept;
    /// @brief Release a page range via native backend. / Освободить диапазон страниц.
    [[nodiscard]] static Error ReleasePages(void* address, Size bytes) noexcept;

private:
    struct SlabHeader;
    struct LargeHeader;
    struct StatsCounters {
        Atomic<Uint64> allocations{0};
        Atomic<Uint64> deallocations{0};
        Atomic<Uint64> failedAllocations{0};
        Atomic<Uint64> doubleFrees{0};
        Atomic<Uint64> liveSmallBlocks{0};
        Atomic<Uint64> liveLargeBlocks{0};
        Atomic<Uint64> liveSmallBytes{0};
        Atomic<Uint64> liveLargeBytes{0};
        Atomic<Uint64> slabCount{0};
        Atomic<Uint64> mappedBytes{0};
        Atomic<Uint64> freeSmallBlocks{0};
    };

    static constexpr Size kFreedLargeSlots = 256; ///< Direct-mapped large-free quarantine slots. / Слоты карантина больших освобождений.

    [[nodiscard]] void* AllocateSmall(Uint32 classIndex) noexcept;
    [[nodiscard]] void* AllocateLarge(Size bytes, Size alignment) noexcept;
    [[nodiscard]] SlabHeader* CreateSlab(Uint32 classIndex) noexcept;
    void ReleaseSlabs() noexcept;
    void ReleaseLargeList() noexcept;

    alignas(64) Mutex classLocks_[kSizeClassCount];
    alignas(64) Mutex largeLock_;
    SlabHeader* slabs_[kSizeClassCount] = {};
    void* freeLists_[kSizeClassCount] = {};
    LargeHeader* largeHead_ = nullptr;
    Atomic<UintPtr> freedLargeSlots_[kFreedLargeSlots] = {};
    StatsCounters counters_;
};

} // namespace nt
} // namespace ftl

// Cross-alias native/safety namespaces under ftl:
// ftl::nt::sf::* and ftl::sf::nt::* are zero-cost namespace aliases.
// Взаимные алиасы: ftl::nt::sf::* и ftl::sf::nt::* — zero-cost псевдонимы.
namespace ftl { namespace sf {} }
namespace ftl::nt { namespace sf = ::ftl::sf; }
namespace ftl::sf { namespace nt = ::ftl::nt; }
