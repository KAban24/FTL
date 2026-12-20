#pragma once

// Page-granular virtual address-space reservation and commit/decommit control.
// Резервирование виртуального адресного пространства с гранулярностью страниц и управление фиксацией/освобождением страниц.
//
// This module exposes a small, zero-overhead virtual memory manager built
// directly on `mmap`/`mprotect`/`madvise`/`munmap` (POSIX) and
// `VirtualAlloc`/`VirtualProtect`/`VirtualFree` (Windows). A `MemoryRegion`
// owns one page-aligned reservation created by `VirtualMemory::Reserve`;
// pages start inaccessible (`NoAccess`) and must be committed before use.
//
// Модуль предоставляет небольшой виртуальный менеджер памяти без накладных
// расходов, построенный напрямую на `mmap`/`mprotect`/`madvise`/`munmap`
// (POSIX) и `VirtualAlloc`/`VirtualProtect`/`VirtualFree` (Windows).
// `MemoryRegion` владеет одним выровненным по страницам резервированием,
// созданным через `VirtualMemory::Reserve`; страницы изначально недоступны
// (`NoAccess`) и должны быть зафиксированы перед использованием.
//
// Contracts / Контракты:
//   - Sizes and offsets are 64-bit (`Uint64`) and checked for overflow before
//     any native call. A zero-size reservation is `Error::InvalidArgument`.
//   - `ReservedBytes()` is the requested size rounded up to `PageSize()`.
//     `RequestedBytes()` is the original byte count.
//   - Every range passed to `Commit`, `Decommit`, `Protect` and `Advise` must
//     have an offset aligned to `PageSize()`, a non-zero byte count (except
//     `Advise` where `bytes == 0` selects the remainder of the region), and
//     must lie entirely inside the reservation. Non-zero byte counts are
//     rounded up to `PageSize()` before validation and native calls.
//   - Newly committed pages are zero-initialized. Decommitting releases the
//     backing pages; a later `Commit` over the same range yields zero bytes
//     again on all supported platforms.
//   - `MemoryRegion` never tracks per-page state: callers must only `Protect`
//     or `Decommit` ranges that were previously committed. `Protect` on
//     uncommitted pages has platform-dependent behavior and is not allowed.
//
//   - Размеры и смещения 64-битные (`Uint64`) и проверяются на переполнение до
//     любого нативного вызова. Резервирование нулевого размера даёт
//     `Error::InvalidArgument`.
//   - `ReservedBytes()` — запрошенный размер, округлённый вверх до
//     `PageSize()`. `RequestedBytes()` — исходное число байт.
//   - Любой диапазон для `Commit`, `Decommit`, `Protect` и `Advise` должен
//     иметь смещение, выровненное по `PageSize()`, ненулевую длину (кроме
//     `Advise`, где `bytes == 0` выбирает остаток области) и целиком лежать
//     внутри резервирования. Ненулевая длина округляется вверх до `PageSize()`
//     перед проверкой и нативными вызовами.
//   - Свежезафиксированные страницы обнулены. Освобождение возвращает
//     физические страницы; последующий `Commit` того же диапазона снова даёт
//     нулевые байты на всех поддерживаемых платформах.
//   - `MemoryRegion` не хранит состояние отдельных страниц: вызывающий код
//     должен вызывать `Protect`/`Decommit` только для ранее зафиксированных
//     диапазонов. `Protect` незафиксированных страниц платформозависим и не
//     допускается.
//
// Platform notes / Заметки о платформах:
//   - POSIX: reservation is an anonymous private `PROT_NONE` mapping; `Commit`
//     replaces the subrange with a fresh anonymous mapping (`MAP_FIXED`),
//     `Decommit` replaces it with a fresh `PROT_NONE` mapping (discarding
//     contents), `Protect` uses `mprotect`, `Advise` uses `madvise` and
//     `Release` uses `munmap`. No executable protections are exposed.
//   - Windows: `VirtualAlloc(MEM_RESERVE, PAGE_NOACCESS)` for reservation,
//     `MEM_COMMIT` / `MEM_DECOMMIT` / `VirtualProtect` / `MEM_RELEASE` for the
//     rest. `Advise` returns `Error::NotSupported`.
//   - Emscripten and unsupported targets: `Reserve` validates arguments and
//     returns `Error::NotSupported`; `PageSize()`/`Granularity()` report the
//     64 KiB WebAssembly page size.
//
//   - POSIX: резервирование — анонимное приватное отображение `PROT_NONE`;
//     `Commit` заменяет поддиапазон новым анонимным отображением (`MAP_FIXED`),
//     `Decommit` заменяет его новым отображением `PROT_NONE` (отбрасывая
//     содержимое), `Protect` использует `mprotect`, `Advise` — `madvise`,
//     `Release` — `munmap`. Исполняемые защиты не предоставляются.
//   - Windows: `VirtualAlloc(MEM_RESERVE, PAGE_NOACCESS)` для резервирования,
//     затем `MEM_COMMIT` / `MEM_DECOMMIT` / `VirtualProtect` / `MEM_RELEASE`.
//     `Advise` возвращает `Error::NotSupported`.
//   - Emscripten и неподдерживаемые платформы: `Reserve` проверяет аргументы и
//     возвращает `Error::NotSupported`; `PageSize()`/`Granularity()` сообщают
//     размер страницы WebAssembly 64 КиБ.
//
// Threading and scaling / Потоки и масштабирование:
//   There is no global mutable state, hidden lock or heap allocation anywhere
//   in this module. Distinct `MemoryRegion` instances can be used freely from
//   different threads. A single `MemoryRegion` instance may be mutated only
//   from one thread at a time (its own cache line is the synchronization
//   boundary); concurrent operations on distinct regions never contend.
//
//   В модуле нет глобального изменяемого состояния, скрытых блокировок и
//   выделений памяти в куче. Разные экземпляры `MemoryRegion` можно свободно
//   использовать из разных потоков. Один экземпляр `MemoryRegion` можно
//   изменять только из одного потока одновременно (граница синхронизации —
//   его собственные поля); одновременные операции над разными областями не
//   конкурируют.

#include "os/error.hpp"
#include "types.hpp"

namespace ftl {
namespace os {

/// @brief Page protection mode requested for a committed virtual memory range.
/// @brief Режим защиты страниц, запрошенный для зафиксированного диапазона памяти.
///
/// Executable mappings are intentionally not exposed: the API targets data
/// buffers, arenas and code-less shared state where write/execute separation is
/// desirable. Unknown numeric values are rejected with `Error::InvalidArgument`.
///
/// Исполняемые отображения намеренно не предоставляются: API рассчитан на
/// буферы данных, арены и разделяемое состояние без кода, где желательно
/// разделение записи и исполнения. Неизвестные числовые значения отклоняются
/// с `Error::InvalidArgument`.
enum class MemoryProtection : Uint32 {
    NoAccess = 0,   ///< Pages are inaccessible; any access faults. / Страницы недоступны; любое обращение вызывает сбой.
    ReadOnly = 1,   ///< Pages may be read but writes fault. / Страницы доступны для чтения, запись вызывает сбой.
    ReadWrite = 2,  ///< Pages may be read and written. / Страницы доступны для чтения и записи.
};

/// @brief Non-binding access hint for `MemoryRegion::Advise`.
/// @brief Необязательная подсказка доступа для `MemoryRegion::Advise`.
enum class MemoryAdvice : Uint32 {
    Normal = 0,      ///< Default access pattern. / Обычный шаблон доступа.
    Sequential = 1,  ///< Forward sequential access expected. / Ожидается последовательный доступ вперёд.
    Random = 2,      ///< Random access expected. / Ожидается случайный доступ.
    WillNeed = 3,    ///< Pages are likely to be needed soon. / Страницы скоро понадобятся.
    DontNeed = 4,    ///< Pages are not needed now; contents are not guaranteed afterwards. / Страницы сейчас не нужны; содержимое после вызова не гарантируется.
};

/// @brief Move-only owner of one reserved virtual address range.
/// @brief Перемещаемый владелец одного зарезервированного виртуального диапазона.
///
/// A default-constructed or released region is invalid: `IsValid()` is false,
/// `Data()` is null and every operation except the idempotent `Release()`
/// returns `Error::Closed`. Regions are created only through
/// `VirtualMemory::Reserve`.
///
/// Созданная по умолчанию или освобождённая область недействительна:
/// `IsValid()` ложно, `Data()` равен null, а любая операция кроме
/// идемпотентного `Release()` возвращает `Error::Closed`. Области создаются
/// только через `VirtualMemory::Reserve`.
///
/// Ownership / Владение:
///   Copying is deleted; moving transfers the reservation and leaves the source
///   invalid. The destructor calls `Release()` and ignores the status because
///   destructors cannot report errors.
///
///   Копирование запрещено; перемещение передаёт резервирование и делает
///   источник недействительным. Деструктор вызывает `Release()` и игнорирует
///   статус, поскольку деструкторы не могут сообщать об ошибках.
///
/// @note Each fallible method caches its result in `LastError()`. Concurrent
/// calls on the same instance are not synchronized; protect the instance or
/// restrict it to one thread at a time.
/// @note Каждый потенциально ошибочный метод сохраняет результат в
/// `LastError()`. Одновременные вызовы одного экземпляра не синхронизированы;
/// защищайте экземпляр или используйте его только из одного потока.
class MemoryRegion {
public:
    /// @brief Construct an empty, invalid region owning no address space.
    /// @brief Создать пустую недействительную область без адресного пространства.
    MemoryRegion() noexcept;

    /// @brief Release the reservation if still owned; never throws.
    /// @brief Освободить резервирование, если оно ещё принадлежит объекту; исключения не бросает.
    ~MemoryRegion() noexcept;

    /// @brief Transfer reservation ownership from `other`, leaving `other` invalid.
    /// @brief Передать владение резервированием от `other`, оставив `other` недействительным.
    MemoryRegion(MemoryRegion&& other) noexcept;

    /// @brief Release the current reservation and steal `other`'s reservation.
    /// @brief Освободить текущее резервирование и забрать резервирование `other`.
    ///
    /// Self-move is a safe no-op. Errors from releasing the previous reservation
    /// are ignored; afterwards the state and `LastError()` match `other`.
    ///
    /// Самоперемещение безопасно и ничего не делает. Ошибки освобождения
    /// прежнего резервирования игнорируются; после операции состояние и
    /// `LastError()` соответствуют `other`.
    MemoryRegion& operator=(MemoryRegion&& other) noexcept;

    MemoryRegion(const MemoryRegion&) = delete;
    MemoryRegion& operator=(const MemoryRegion&) = delete;

    /// @brief Commit and make accessible a subrange of the reservation.
    /// @brief Зафиксировать и сделать доступным поддиапазон резервирования.
    ///
    /// @param offset Byte offset inside the reservation; must be a multiple of
    /// `VirtualMemory::PageSize()`.
    /// @param offset Смещение в байтах внутри резервирования; должно быть кратно
    /// `VirtualMemory::PageSize()`.
    /// @param bytes Non-zero requested byte count; rounded up to the next page
    /// boundary before validation. The rounded range must not exceed the
    /// reservation.
    /// @param bytes Ненулевое число байт; округляется вверх до границы страницы
    /// перед проверкой. Округлённый диапазон не должен выходить за резервирование.
    /// @param protection Access protection for the committed pages.
    /// @param protection Защита доступа для зафиксированных страниц.
    ///
    /// @return `Error::None` on success; `Closed` if the region is invalid;
    ///         `InvalidArgument` for an unaligned offset, zero bytes, an
    ///         out-of-range range or invalid protection; `Overflow` if page
    ///         rounding overflows 64 bits; `OutOfMemory`/`PermissionDenied`/
    ///         `IoError` mapped from the native commit failure;
    ///         `NotSupported` on unsupported targets.
    /// @return `Error::None` при успехе; `Closed` для недействительной области;
    ///         `InvalidArgument` для невыровненного смещения, нулевой длины,
    ///         выхода за границы или неверной защиты; `Overflow` при
    ///         переполнении округления; `OutOfMemory`/`PermissionDenied`/
    ///         `IoError` из нативной ошибки фиксации; `NotSupported` на
    ///         неподдерживаемых платформах.
    ///
    /// @note Newly committed pages are guaranteed to read as zero. Committing
    /// an already committed range replaces its contents with fresh zero pages
    /// and applies `protection`.
    /// @note Свежезафиксированные страницы гарантированно читаются как нули.
    /// Фиксация уже зафиксированного диапазона заменяет содержимое свежими
    /// нулевыми страницами и применяет `protection`.
    [[nodiscard]] Error Commit(
        Uint64 offset, Uint64 bytes,
        MemoryProtection protection = MemoryProtection::ReadWrite) noexcept;

    /// @brief Commit the entire reservation with one protection mode.
    /// @brief Зафиксировать всё резервирование с одной защитой.
    ///
    /// Convenience wrapper for `Commit(0, ReservedBytes(), protection)`.
    /// Equivalent to that call in every respect, including error mapping and
    /// zero-fill guarantee.
    ///
    /// Удобная обёртка над `Commit(0, ReservedBytes(), protection)`.
    /// Во всём эквивалентна этому вызову, включая отображение ошибок и
    /// гарантию нулей.
    [[nodiscard]] Error CommitAll(
        MemoryProtection protection = MemoryProtection::ReadWrite) noexcept;

    /// @brief Discard backing pages of a committed subrange and make it inaccessible.
    /// @brief Освободить физические страницы зафиксированного поддиапазона и сделать его недоступным.
    ///
    /// The pages become inaccessible (`NoAccess`) and their contents are lost;
    /// a later `Commit` over the same range yields zero bytes. The reservation
    /// itself remains owned and valid.
    ///
    /// Страницы становятся недоступны (`NoAccess`), их содержимое теряется;
    /// последующий `Commit` того же диапазона даёт нулевые байты.
    /// Резервирование остаётся принадлежащим объекту и действительным.
    ///
    /// @param offset Page-aligned offset inside the reservation.
    /// @param offset Выровненное по странице смещение внутри резервирования.
    /// @param bytes Non-zero byte count rounded up to page size.
    /// @param bytes Ненулевое число байт, округляемое вверх до размера страницы.
    /// @return `Error::None` on success; `Closed` if invalid; `InvalidArgument`
    ///         for malformed/out-of-range arguments; `Overflow` for rounding
    ///         overflow; or a mapped native error.
    /// @return `Error::None` при успехе; `Closed` для недействительной области;
    ///         `InvalidArgument` для неверных/выходящих за границы аргументов;
    ///         `Overflow` при переполнении округления; либо отображённую
    ///         нативную ошибку.
    [[nodiscard]] Error Decommit(Uint64 offset, Uint64 bytes) noexcept;

    /// @brief Change the page protection of an already committed subrange.
    /// @brief Изменить защиту страниц уже зафиксированного поддиапазона.
    ///
    /// The caller must only protect ranges that were previously committed;
    /// the region does not track per-page commitment state. Passing
    /// `MemoryProtection::NoAccess` makes the range inaccessible without
    /// discarding contents, and protection can later be restored.
    ///
    /// Вызывающий код должен изменять защиту только ранее зафиксированных
    /// диапазонов; область не отслеживает состояние фиксации по страницам.
    /// Передача `MemoryProtection::NoAccess` делает диапазон недоступным без
    /// потери содержимого, после чего защиту можно восстановить.
    ///
    /// @param offset Page-aligned offset inside the reservation.
    /// @param offset Выровненное по странице смещение внутри резервирования.
    /// @param bytes Non-zero byte count rounded up to page size.
    /// @param bytes Ненулевое число байт, округляемое вверх до размера страницы.
    /// @param protection New access protection.
    /// @param protection Новая защита доступа.
    /// @return `Error::None` on success; `Closed` if invalid; `InvalidArgument`
    ///         for malformed/out-of-range arguments or unknown protection;
    ///         `Overflow` for rounding overflow; or a mapped native error.
    /// @return `Error::None` при успехе; `Closed` для недействительной области;
    ///         `InvalidArgument` для неверных/выходящих за границы аргументов
    ///         или неизвестной защиты; `Overflow` при переполнении округления;
    ///         либо отображённую нативную ошибку.
    [[nodiscard]] Error Protect(Uint64 offset, Uint64 bytes,
                                MemoryProtection protection) noexcept;

    /// @brief Apply a non-binding access hint to a committed subrange.
    /// @brief Применить необязательную подсказку доступа к зафиксированному поддиапазону.
    ///
    /// @param advice Hint describing the expected access pattern. Unknown
    /// numeric values return `Error::InvalidArgument`.
    /// @param advice Подсказка ожидаемого шаблона доступа. Неизвестные числовые
    /// значения возвращают `Error::InvalidArgument`.
    /// @param offset Page-aligned offset inside the reservation.
    /// @param offset Выровненное по странице смещение внутри резервирования.
    /// @param bytes Byte count rounded up to page size. Zero is special: it
    /// selects the whole remaining reservation starting at `offset` (which
    /// must then be a valid page-aligned offset below `ReservedBytes()`).
    /// @param bytes Число байт, округляемое вверх до размера страницы. Ноль
    /// особый: выбирает весь остаток резервирования начиная с `offset`
    /// (который тогда должен быть корректным выровненным смещением меньше
    /// `ReservedBytes()`).
    ///
    /// @return `Error::None` on success; `Closed` if invalid; `InvalidArgument`
    ///         for malformed/out-of-range arguments or unknown advice;
    ///         `Overflow` for rounding overflow; `NotSupported` on Windows,
    ///         unsupported targets, or categories unavailable on the current
    ///         POSIX kernel; or a mapped native error.
    /// @return `Error::None` при успехе; `Closed` для недействительной области;
    ///         `InvalidArgument` для неверных/выходящих за границы аргументов
    ///         или неизвестной подсказки; `Overflow` при переполнении
    ///         округления; `NotSupported` в Windows, на неподдерживаемых
    ///         платформах или для категорий, отсутствующих в текущем ядре
    ///         POSIX; либо отображённую нативную ошибку.
    ///
    /// @warning `MemoryAdvice::DontNeed` is a hint: page contents are not
    /// guaranteed to be preserved after it, even though the range remains
    /// mapped and accessible.
    /// @warning `MemoryAdvice::DontNeed` — лишь подсказка: содержимое страниц не
    /// гарантированно сохраняется после него, хотя диапазон остаётся
    /// отображённым и доступным.
    [[nodiscard]] Error Advise(MemoryAdvice advice, Uint64 offset = 0,
                               Uint64 bytes = 0) noexcept;

    /// @brief Release the entire reservation back to the OS.
    /// @brief Вернуть всё резервирование операционной системе.
    ///
    /// Idempotent: releasing an already released/invalid region returns
    /// `Error::None` and resets `LastError()` to `Error::None`. The object is
    /// always left invalid after the call, even if the native release failed,
    /// so no mapping is forgotten or double-freed. All pointers previously
    /// returned by `Data()` become invalid.
    ///
    /// Идемпотентно: освобождение уже освобождённой/недействительной области
    /// возвращает `Error::None` и сбрасывает `LastError()` в `Error::None`.
    /// После вызова объект всегда недействителен, даже если нативное
    /// освобождение не удалось, чтобы не потерять и не освободить повторно
    /// отображение. Все ранее возвращённые `Data()` указатели становятся
    /// недействительными.
    ///
    /// @return `Error::None` on success or when already invalid, otherwise the
    /// mapped native release error.
    /// @return `Error::None` при успехе или если область уже недействительна,
    /// иначе отображённую ошибку нативного освобождения.
    [[nodiscard]] Error Release() noexcept;

    /// @brief True while this object owns a live reservation.
    /// @brief Истина, пока объект владеет действующим резервированием.
    [[nodiscard]] bool IsValid() const noexcept { return valid_; }

    /// @brief Boolean conversion equivalent to `IsValid()`.
    /// @brief Булево преобразование, эквивалентное `IsValid()`.
    explicit operator bool() const noexcept { return valid_; }

    /// @brief Base address of the reservation, or null when invalid.
    /// @brief Базовый адрес резервирования или null для недействительной области.
    ///
    /// The address is aligned to at least `VirtualMemory::PageSize()` (and to
    /// the allocation granularity on Windows). Expressing this as byte access
    /// is only valid after the corresponding range has been committed and the
    /// protection permits the access.
    ///
    /// Адрес выровнен как минимум по `VirtualMemory::PageSize()` (а в Windows —
    /// по гранулярности выделения). Доступ к байтам допустим только после
    /// фиксации соответствующего диапазона и при разрешающей защите.
    [[nodiscard]] void* Data() noexcept { return valid_ ? base_ : nullptr; }

    /// @brief Const base address of the reservation, or null when invalid.
    /// @brief Константный базовый адрес резервирования или null для недействительной области.
    [[nodiscard]] const void* ConstData() const noexcept {
        return valid_ ? base_ : nullptr;
    }

    /// @brief Alias for `ReservedBytes()`.
    /// @brief Псевдоним `ReservedBytes()`.
    [[nodiscard]] Uint64 Size() const noexcept { return reservedSize_; }

    /// @brief Page-rounded reservation size in bytes, zero when invalid.
    /// @brief Размер резервирования в байтах с округлением до страниц; ноль для недействительной области.
    [[nodiscard]] Uint64 ReservedBytes() const noexcept {
        return reservedSize_;
    }

    /// @brief Original requested byte count passed to `Reserve`, zero when invalid.
    /// @brief Исходный запрошенный размер в байтах, переданный в `Reserve`; ноль для недействительной области.
    [[nodiscard]] Uint64 RequestedBytes() const noexcept {
        return requestedSize_;
    }

    /// @brief Last mapped error recorded by this object.
    /// @brief Последняя отображённая ошибка, записанная объектом.
    [[nodiscard]] Error LastError() const noexcept { return lastError_; }

private:
    friend struct VirtualMemory;

    [[nodiscard]] Error Record(Error error) noexcept {
        lastError_ = error;
        return error;
    }
    void ResetState() noexcept;

    void* base_ = nullptr;          ///< Native base address, null when invalid. / Нативный базовый адрес, null если недействительно.
    Uint64 requestedSize_ = 0;      ///< Requested bytes before page rounding. / Запрошенные байты до округления.
    Uint64 reservedSize_ = 0;       ///< Page-rounded reserved bytes. / Зарезервированные байты, округлённые до страниц.
    bool valid_ = false;            ///< True while the reservation is owned. / Истина, пока резервирование принадлежит объекту.
    Error lastError_ = Error::None; ///< Cached mapped error. / Кэшированная отображённая ошибка.
};

/// @brief Stateless virtual memory operations and platform geometry queries.
/// @brief Операции виртуальной памяти без состояния и запросы геометрии платформы.
///
/// `VirtualMemory` has no instances and no global mutable state; every call is
/// a thin, noexcept wrapper over the platform API. `Protection` and `Advice`
/// are aliases of the namespace-level enums so callers may write either
/// `VirtualMemory::Protection::ReadWrite` or `MemoryProtection::ReadWrite`.
///
/// `VirtualMemory` не имеет экземпляров и глобального изменяемого состояния;
/// каждый вызов — тонкая `noexcept`-обёртка над API платформы. `Protection` и
/// `Advice` — псевдонимы перечислений уровня пространства имён, поэтому можно
/// писать как `VirtualMemory::Protection::ReadWrite`, так и
/// `MemoryProtection::ReadWrite`.
struct VirtualMemory {
    using Protection = MemoryProtection;  ///< Alias for `MemoryProtection`. / Псевдоним `MemoryProtection`.
    using Advice = MemoryAdvice;          ///< Alias for `MemoryAdvice`. / Псевдоним `MemoryAdvice`.

    /// @brief Native page size in bytes.
    /// @brief Нативный размер страницы в байтах.
    ///
    /// This is the alignment and rounding unit for every offset and byte count
    /// accepted by `MemoryRegion`. It is always a non-zero power of two in
    /// practice; POSIX queries `sysconf(_SC_PAGESIZE)` with a 4096 fallback,
    /// Windows reads `SYSTEM_INFO::dwPageSize` with a 4096 fallback, and
    /// Emscripten reports 65536. The function performs no allocation and no
    /// synchronization.
    ///
    /// Это единица выравнивания и округления для всех смещений и размеров,
    /// принимаемых `MemoryRegion`. На практике всегда ненулевая степень двойки;
    /// POSIX запрашивает `sysconf(_SC_PAGESIZE)` с запасным значением 4096,
    /// Windows читает `SYSTEM_INFO::dwPageSize` с запасным 4096, Emscripten
    /// сообщает 65536. Функция не выделяет память и не синхронизируется.
    [[nodiscard]] static Uint64 PageSize() noexcept;

    /// @brief Native allocation granularity in bytes.
    /// @brief Нативная гранулярность выделения в байтах.
    ///
    /// Reservation base addresses are aligned to this value. On POSIX it equals
    /// `PageSize()`; on Windows it is `SYSTEM_INFO::dwAllocationGranularity`
    /// (typically 64 KiB, always a multiple of `PageSize()`); Emscripten
    /// reports 65536.
    ///
    /// Базовые адреса резервирований выровнены по этому значению. В POSIX оно
    /// равно `PageSize()`; в Windows — `SYSTEM_INFO::dwAllocationGranularity`
    /// (обычно 64 КиБ, всегда кратно `PageSize()`); Emscripten сообщает 65536.
    [[nodiscard]] static Uint64 Granularity() noexcept;

    /// @brief Reserve a new inaccessible region of at least `bytes` bytes.
    /// @brief Зарезервировать новый недоступный диапазон размером не менее `bytes` байт.
    ///
    /// Reserves address space only; no physical pages are committed until a
    /// `MemoryRegion::Commit` call. On failure the returned `Result` holds the
    /// mapped error and a default invalid `MemoryRegion` whose `LastError()`
    /// equals that error.
    ///
    /// Резервирует только адресное пространство; физические страницы не
    /// фиксируются до вызова `MemoryRegion::Commit`. При ошибке возвращённый
    /// `Result` содержит отображённую ошибку и недействительную область
    /// `MemoryRegion`, чей `LastError()` равен этой ошибке.
    ///
    /// @param bytes Requested size; must be non-zero and must not overflow when
    /// rounded up to `PageSize()` or exceed the native address-space limit.
    /// @param bytes Запрошенный размер; должен быть ненулевым, не переполнять
    /// 64 бита при округлении до `PageSize()` и помещаться в лимит адресного
    /// пространства платформы.
    /// @return `Result<MemoryRegion>` with `Error::None` on success or
    ///         `InvalidArgument`, `Overflow`, `OutOfMemory`, `PermissionDenied`,
    ///         `Busy`, `IoError` or `NotSupported`.
    /// @return `Result<MemoryRegion>` с `Error::None` при успехе либо
    ///         `InvalidArgument`, `Overflow`, `OutOfMemory`, `PermissionDenied`,
    ///         `Busy`, `IoError` или `NotSupported`.
    [[nodiscard]] static Result<MemoryRegion> Reserve(Uint64 bytes) noexcept;

    /// @brief Reserve into an existing region, overwriting any previous mapping.
    /// @brief Зарезервировать в существующую область, заменив прежнее отображение.
    ///
    /// If `outRegion` already owns a live reservation it is released first,
    /// even if the new reservation fails validation or allocation. On failure
    /// `outRegion` is left invalid with `LastError()` set to the error; on
    /// success it owns the new reservation. A null `outRegion` returns
    /// `Error::InvalidArgument` without touching anything.
    ///
    /// Если `outRegion` уже владеет действующим резервированием, оно сначала
    /// освобождается, даже если новое резервирование не пройдёт проверку или
    /// выделение. При ошибке `outRegion` остаётся недействительной с кодом в
    /// `LastError()`; при успехе она владеет новым резервированием. Нулевой
    /// `outRegion` возвращает `Error::InvalidArgument`, ничего не затрагивая.
    ///
    /// @param bytes Same validation as the result-returning `Reserve(bytes)`.
    /// @param bytes Те же проверки, что у `Reserve(bytes)`, возвращающего результат.
    /// @param outRegion Required pointer to the region to populate.
    /// @param outRegion Обязательный указатель на заполняемую область.
    /// @return `Error::None` on success; otherwise the mapped failure, with
    ///         `outRegion` left invalid when it is non-null.
    /// @return `Error::None` при успехе; иначе отображённую ошибку, при этом
    ///         непустой `outRegion` остаётся недействительной.
    [[nodiscard]] static Error Reserve(Uint64 bytes,
                                       MemoryRegion* outRegion) noexcept;
};

} // namespace os
} // namespace ftl
