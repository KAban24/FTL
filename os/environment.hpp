#pragma once

// FTL OS abstraction: process environment variables.
// Абстракция ОС FTL: переменные окружения процесса.
//
// The API validates names identically on every platform, supports fixed
// caller-provided buffers plus fixed-capacity `BasicOsString` overloads, and
// enumerates the environment through a synchronous callback without allocating
// a container. All functions are non-throwing and report failures via
// `ftl::os::Error`.
//
// API одинаково проверяет имена на всех платформах, поддерживает
// фиксированные буферы вызывающего кода и перегрузки с `BasicOsString`,
// а также перечисляет окружение через синхронный callback без выделения
// контейнера. Все функции не бросают исключений и сообщают об ошибках через
// `ftl::os::Error`.
//
// Thread-safety / Потокобезопасность:
// Neither this layer nor the underlying C runtime takes a process-wide lock
// around environment mutation. POSIX `getenv` may return a pointer into libc
// storage that `setenv`/`unsetenv` can invalidate, and `environ` itself may be
// reallocated. Therefore callers must serialize `SetEnv`, `UnsetEnv`,
// `ForEachEnv`, and "read + copy" sequences that race with mutations. This is
// intentional: no hidden global mutex is placed on read paths.
//
// Этот слой и базовая C-библиотека не берут общепроцессную блокировку вокруг
// изменения окружения. POSIX `getenv` может вернуть указатель во внутреннюю
// память libc, которую `setenv`/`unsetenv` освобождают, а сам `environ` может
// быть перевыделен. Поэтому вызывающий код обязан сериализовать `SetEnv`,
// `UnsetEnv`, `ForEachEnv` и пары «прочитать + скопировать», гоняющиеся с
// изменениями. Это сделано намеренно: на путях чтения нет скрытого мьютекса.

#include "error.hpp"
#include "system.hpp"
#include "types.hpp"

namespace ftl {
namespace os {

/// Validate an environment variable name according to cross-platform rules.
/// Проверить имя переменной окружения по кроссплатформенным правилам.
///
/// A valid name is a non-null, non-empty string that contains no `'='`
/// character. Windows pseudo-variables such as `=C:` are deliberately rejected
/// everywhere so portable code cannot accidentally depend on them.
///
/// Допустимое имя — ненулевая непустая строка без символа `'='`. Псевдо-
/// переменные Windows вида `=C:` намеренно отклоняются везде, чтобы
/// переносимый код не зависел от них случайно.
///
/// @return `Error::None` when valid, `Error::InvalidArgument` otherwise.
///         `Error::None` при корректном имени, `Error::InvalidArgument` иначе.
[[nodiscard]] Error ValidateEnvName(const char* name) noexcept;

/// Convenience predicate wrapping `ValidateEnvName()`.
/// Удобный предикат, обёртка над `ValidateEnvName()`.
///
/// @return True when `name` is non-null, non-empty, and contains no `'='`.
///         Истина, если `name` не nullptr, не пусто и не содержит `'='`.
[[nodiscard]] bool IsValidEnvName(const char* name) noexcept;

/// Read an environment variable into a caller-provided fixed buffer.
/// Прочитать переменную окружения в предоставленный вызывающим кодом буфер.
///
/// `bufferSize` is the total byte capacity of `buffer`, including the space
/// required for the terminating NUL. On success the value is copied together
/// with its NUL terminator, `*outLength` (when non-null) receives the value
/// length excluding the NUL byte, and `Error::None` is returned.
///
/// `bufferSize` — полная ёмкость `buffer` в байтах, включая место под
/// завершающий NUL. При успехе значение копируется вместе с NUL-терминатором,
/// `*outLength` (если не nullptr) получает длину значения без NUL, и
/// возвращается `Error::None`.
///
/// Error behavior / Поведение при ошибках:
/// - `Error::InvalidArgument`: invalid key, `buffer == nullptr`, or
///   `bufferSize == 0`. If `buffer` is writable its first byte is set to NUL.
///   Некорректный ключ, `buffer == nullptr` или `bufferSize == 0`. Если буфер
///   доступен для записи, его первый байт обнуляется.
/// - `Error::NotFound`: the variable is not present. `buffer[0]` is set to NUL
///   and `*outLength` is set to 0 when provided.
///   Переменная отсутствует. `buffer[0]` обнуляется, `*outLength` = 0.
/// - `Error::Overflow`: the value does not fit together with the NUL byte.
///   `buffer[0]` is set to NUL and `*outLength` receives the required value
///   length (excluding NUL), allowing the caller to size a larger buffer.
///   Значение не помещается вместе с NUL. `buffer[0]` обнуляется, а
///   `*outLength` получает требуемую длину значения (без NUL), чтобы вызывающий
///   код мог подготовить буфер большего размера.
/// - `Error::NotSupported`: freestanding builds without an environment.
///   Freestanding-сборки без окружения.
///
/// The copy is completed before the function returns; no pointer into native
/// environment storage escapes to the caller.
///
/// Копирование завершается до возврата из функции; наружу не передаётся ни
/// одного указателя на нативное хранилище окружения.
[[nodiscard]] Error GetEnv(const char* key, char* buffer, Size bufferSize,
                           Size* outLength = nullptr) noexcept;

/// Read an environment variable into a fixed-capacity string object.
/// Прочитать переменную окружения в строку фиксированной ёмкости.
///
/// Convenience overload writing directly into `out`'s inline storage. `out` is
/// cleared on every error. When `outLength` is non-null it follows the same
/// contract as the raw-buffer overload (required length on `Overflow`, zero on
/// other errors, actual length on success).
///
/// Удобная перегрузка, пишущая прямо во встроенное хранилище `out`. При любой
/// ошибке `out` очищается. Если `outLength` не nullptr, действует тот же
/// контракт, что и у буферной перегрузки (требуемая длина при `Overflow`, ноль
/// при прочих ошибках, фактическая длина при успехе).
template <Size N>
inline Error GetEnv(const char* key, BasicOsString<N>& out,
                    Size* outLength = nullptr) noexcept {
    Size length = 0;
    const Error result =
        GetEnv(key, out.MutableData(), BasicOsString<N>::Capacity(), &length);
    if (result == Error::None) {
        const Error commit = out.SetLength(length);
        if (commit != Error::None) {
            out.Clear();
            if (outLength != nullptr) {
                *outLength = 0;
            }
            return commit;
        }
    } else {
        out.Clear();
    }
    if (outLength != nullptr) {
        *outLength = length;
    }
    return result;
}

/// Read an environment variable into a new `OsString` (1024-byte capacity).
/// Прочитать переменную окружения в новую `OsString` (ёмкость 1024 байта).
///
/// Values longer than `OsString::MaxLength()` fail with `Error::Overflow`. Use
/// the raw-buffer or `PathString` overload when larger values are expected.
///
/// Значения длиннее `OsString::MaxLength()` завершаются `Error::Overflow`.
/// Для больших значений используйте буферную перегрузку или `PathString`.
[[nodiscard]] Result<OsString> GetEnv(const char* key) noexcept;

/// Set or overwrite an environment variable in the current process.
/// Установить или перезаписать переменную окружения текущего процесса.
///
/// `key` must pass `ValidateEnvName()` and `value` must be non-null; a non-null
/// value may be empty and may contain `'='`. POSIX uses `setenv(key, value, 1)`.
/// Windows uses `_putenv_s`, where an empty value removes the variable (see the
/// platform note on `UnsetEnv`). Only the current process environment is
/// affected; child processes spawned later inherit it unless `SpawnOptions`
/// supplies an explicit environment.
///
/// `key` должен пройти `ValidateEnvName()`, `value` не должен быть nullptr;
/// значение может быть пустым и содержать `'='`. POSIX использует
/// `setenv(key, value, 1)`. Windows использует `_putenv_s`, где пустое значение
/// удаляет переменную (см. примечание у `UnsetEnv`). Изменяется только
/// окружение текущего процесса; дочерние процессы наследуют его при запуске,
/// если `SpawnOptions` не задаёт собственное окружение.
///
/// @return `Error::None` on success, `Error::InvalidArgument` for bad arguments,
///         `Error::NotSupported` on freestanding targets, or a mapped native
///         error (for example `OutOfMemory`, `PermissionDenied`, `IoError`).
///         `Error::None` при успехе, `Error::InvalidArgument` при плохих
///         аргументах, `Error::NotSupported` на freestanding-целях или
///         отображённая нативная ошибка (`OutOfMemory`, `PermissionDenied`,
///         `IoError`).
[[nodiscard]] Error SetEnv(const char* key, const char* value) noexcept;

/// Remove an environment variable from the current process.
/// Удалить переменную окружения из текущего процесса.
///
/// `key` must pass `ValidateEnvName()`. Removing a missing variable succeeds
/// (`Error::None`). POSIX uses `unsetenv(key)`. Windows implements removal as
/// `_putenv_s(key, "")`, which also deletes the variable.
///
/// `key` должен пройти `ValidateEnvName()`. Удаление отсутствующей переменной
/// считается успехом (`Error::None`). POSIX использует `unsetenv(key)`.
/// Windows реализует удаление как `_putenv_s(key, "")`, что также удаляет
/// переменную.
[[nodiscard]] Error UnsetEnv(const char* key) noexcept;

/// Test whether an environment variable exists (including an empty value).
/// Проверить существование переменной окружения (включая пустое значение).
///
/// Returns false for a null/invalid key, on freestanding targets, or when the
/// native lookup fails. On POSIX an empty value still exists (`getenv` returns
/// a non-null pointer to `""`). On Windows the CRT cannot reliably distinguish
/// an empty value from an absent variable, so `SetEnv(key, "")` removes the
/// variable and `HasEnv` returns false afterward.
///
/// Возвращает false для nullptr/некорректного ключа, на freestanding-целях или
/// при сбое нативного запроса. В POSIX пустое значение существует (`getenv`
/// возвращает ненулевой указатель на `""`). В Windows CRT не различает пустое
/// значение и отсутствие переменной, поэтому `SetEnv(key, "")` удаляет
/// переменную, и затем `HasEnv` возвращает false.
[[nodiscard]] bool HasEnv(const char* key) noexcept;

/// Synchronous callback invoked for each environment entry during enumeration.
/// Синхронный callback, вызываемый для каждой записи окружения при перечислении.
///
/// @param entry NUL-terminated `"NAME=VALUE"` text. Entries have a non-empty
///              name and at least one `'='`; Windows per-drive pseudo entries
///              beginning with `'='` are skipped. The pointer is valid only for
///              the duration of this callback call; copy any data you retain.
///              Нуль-терминированный текст `"NAME=VALUE"`. У записей непустое
///              имя и есть `'='`; псевдозаписи Windows, начинающиеся с `'='`,
///              пропускаются. Указатель действителен только на время вызова;
///              сохраняемые данные нужно копировать.
/// @param user Opaque pointer supplied to `ForEachEnv` unchanged.
///             Непрозрачный указатель, переданный в `ForEachEnv` без изменений.
using EnvEntryCallback = void (*)(const char* entry, void* user) noexcept;

/// Enumerate the current environment without allocating memory.
/// Перечислить текущее окружение без выделения памяти.
///
/// Invokes `callback(entry, user)` synchronously once per valid entry in
/// platform order. POSIX walks the `environ` array; Windows walks the block
/// returned by `GetEnvironmentStringsA` and frees it before returning. No
/// STL container, heap buffer, or global lock is used by this layer.
///
/// Синхронно вызывает `callback(entry, user)` для каждой корректной записи в
/// платформенном порядке. POSIX обходит массив `environ`; Windows обходит блок
/// `GetEnvironmentStringsA` и освобождает его до возврата. Этот слой не
/// использует STL-контейнеры, кучу или глобальную блокировку.
///
/// @param callback Function pointer; must be non-null. Указатель на функцию; не
///                 должен быть nullptr.
/// @param user Opaque context forwarded unchanged. Непрозрачный контекст.
/// @return `Error::None` after enumeration completes, `Error::InvalidArgument`
///         if `callback` is null, `Error::NotSupported` on freestanding targets,
///         or a mapped native error if enumeration itself fails (for example
///         `GetEnvironmentStringsA` failure on Windows).
///         `Error::None` после завершения, `Error::InvalidArgument` при
///         `callback == nullptr`, `Error::NotSupported` на freestanding-целях
///         или отображённая нативная ошибка при отказе перечисления.
///
/// Do not call `SetEnv`/`UnsetEnv` from inside the callback: mutation may
/// reallocate or corrupt the storage being iterated. Collect changes and apply
/// them after `ForEachEnv` returns.
///
/// Не вызывайте `SetEnv`/`UnsetEnv` внутри callback: изменение может
/// перевыделить или повредить перебираемое хранилище. Соберите изменения и
/// примените их после возврата из `ForEachEnv`.
[[nodiscard]] Error ForEachEnv(EnvEntryCallback callback, void* user = nullptr) noexcept;

} // namespace os
} // namespace ftl
