#pragma once

// FTL OS abstraction error model.
// Модель ошибок абстракции ОС FTL.
//
// The OS layer never throws exceptions. Every fallible call returns either an
// `ftl::os::Result<T>` or an `ftl::os::Error` value that maps native POSIX /
// Windows error codes to one stable, small enum. Diagnostics and callers can
// compare against `Error` without including any platform headers.
//
// Слой ОС не использует исключения. Каждая потенциально ошибочная операция
// возвращает `ftl::os::Result<T>` либо `ftl::os::Error`, который сводит
// нативные коды POSIX / Windows к одному стабильному компактному перечислению.
// Диагностика и вызывающий код сравнивают `Error` без платформенных заголовков.

#include "types.hpp"

namespace ftl {
namespace os {

/// Stable, platform-independent OS error codes.
/// Стабильные платформенно-независимые коды ошибок ОС.
enum class Error : Uint32 {
    None = 0,           ///< Operation completed successfully. / Операция успешна.
    InvalidArgument,    ///< Null pointer, malformed value or impossible argument. / Некорректный аргумент.
    PermissionDenied,   ///< The OS rejected access (ftl::sys::EACCES/ftl::sys::EPERM, ERROR_ACCESS_DENIED). / Доступ запрещён.
    NotFound,           ///< Process, environment variable, library or path missing. / Объект не найден.
    AlreadyExists,      ///< Target already exists (pipe/file/process conflict). / Объект уже существует.
    OutOfMemory,        ///< Native allocation or address-space reservation failed. / Нехватка памяти.
    NotSupported,       ///< Feature unavailable on this platform or kernel. / Возможность не поддерживается.
    Busy,               ///< Resource is busy or temporarily unavailable. / Ресурс занят.
    Interrupted,        ///< Wait/read interrupted by signal or cancellation. / Операция прервана сигналом.
    WouldBlock,         ///< Non-blocking operation cannot progress now. / Неблокирующая операция заблокировалась бы.
    BrokenPipe,         ///< Peer closed the channel or pipe. / Пир закрыл канал или pipe.
    TimedOut,           ///< Deadline elapsed before completion. / Истекло время ожидания.
    IoError,            ///< Generic I/O or native API failure. / Общая ошибка ввода-вывода или системного API.
    Overflow,           ///< Size, path or counter would overflow the ABI limit. / Переполнение размера или счётчика.
    Closed,             ///< Handle was already closed or moved from. / Дескриптор уже закрыт или перемещён.
    Unknown             ///< Unmapped native error. / Неотображённая нативная ошибка.
};

/// Human-readable stable error name (always non-null).
/// Стабильное читаемое имя ошибки (всегда не nullptr).
[[nodiscard]] const char* ErrorName(Error error) noexcept;

/// True when error is `Error::None`.
/// Истина, если ошибка равна `Error::None`.
[[nodiscard]] constexpr bool IsOk(Error error) noexcept {
    return error == Error::None;
}

/// Small value-or-error container used across the OS abstraction.
/// Компактный контейнер «значение или ошибка» для абстракции ОС.
///
/// `T` must be default-constructible so failed results have a deterministic
/// empty value. Handles should provide `IsValid()`/`operator bool()` so callers
/// can also check state directly after moving.
///
/// `T` должен быть default-constructible, чтобы ошибочный результат имел
/// детерминированное пустое значение. Дескрипторы должны поддерживать
/// `IsValid()`/`operator bool()`, чтобы вызывающий код мог проверить состояние
/// и после перемещения.
template <typename T>
struct Result {
    T value{};                                   ///< Payload (valid only when error == None). / Значение (валидно только при error == None).
    Error error = Error::None;                   ///< Status code. / Код статуса.

    /// Construct a successful result owning `v`.
    /// Создать успешный результат, владеющий `v`.
    constexpr Result(T&& v) noexcept : value(static_cast<T&&>(v)), error(Error::None) {}

    /// Construct a failed result with a default payload.
    /// Создать ошибочный результат с пустым значением.
    constexpr Result(Error e) noexcept : value(), error(e) {}

    /// Construct a result from payload and status explicitly.
    /// Явно создать результат из значения и статуса.
    constexpr Result(T&& v, Error e) noexcept : value(static_cast<T&&>(v)), error(e) {}

    /// True when operation succeeded.
    /// Истина, если операция успешна.
    [[nodiscard]] constexpr explicit operator bool() const noexcept {
        return error == Error::None;
    }

    /// True when operation failed.
    /// Истина, если операция завершилась ошибкой.
    [[nodiscard]] constexpr bool HasError() const noexcept {
        return error != Error::None;
    }

    /// Return the payload pointer, or nullptr on failure.
    /// Вернуть указатель на значение либо nullptr при ошибке.
    [[nodiscard]] constexpr T* Get() noexcept {
        return error == Error::None ? &value : nullptr;
    }

    /// Return the payload pointer, or nullptr on failure (const).
    /// Вернуть константный указатель на значение либо nullptr при ошибке.
    [[nodiscard]] constexpr const T* Get() const noexcept {
        return error == Error::None ? &value : nullptr;
    }
};

/// Specialization for operations that only report success or failure.
/// Специализация для операций без возвращаемого значения.
template <>
struct Result<void> {
    Error error = Error::None;                   ///< Status code. / Код статуса.

    constexpr Result() noexcept : error(Error::None) {}
    constexpr Result(Error e) noexcept : error(e) {}

    [[nodiscard]] constexpr explicit operator bool() const noexcept {
        return error == Error::None;
    }
    [[nodiscard]] constexpr bool HasError() const noexcept {
        return error != Error::None;
    }
};

} // namespace os
} // namespace ftl
