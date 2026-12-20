#pragma once

// FTL OS abstraction: process identity and RAII child process handles.
// Абстракция ОС FTL: идентификация процессов и RAII-дескрипторы дочерних процессов.
//
// Process creation never invokes a shell: the executable and argument vector
// are passed directly to `execve` on POSIX and to `CreateProcessW` on Windows,
// so metacharacters in arguments are never interpreted. Handles are move-only
// RAII values; the destructor never throws and reaps owned children. The
// header is platform-neutral and includes no native OS headers.
//
// Создание процесса никогда не вызывает оболочку: исполняемый файл и вектор
// аргументов передаются напрямую в `execve` в POSIX и в `CreateProcessW` в
// Windows, поэтому метасимволы в аргументах не интерпретируются. Дескрипторы —
// move-only RAII-значения; деструктор не бросает исключений и освобождает
// ресурсы дочерних процессов. Заголовок платформенно-нейтрален и не подключает
// нативные заголовки ОС.
//
// Supported backends / Поддерживаемые бэкенды:
// - POSIX (Linux, Android, macOS, BSD): full implementation using `fork`,
//   `pipe`, `execve`, `waitpid`, `poll`, `SIGTERM`/`SIGKILL`.
//   Полная реализация на `fork`, `pipe`, `execve`, `waitpid`, `poll`,
//   `SIGTERM`/`SIGKILL`.
// - Windows: `CreateProcessW`, `CreatePipe`, `WaitForSingleObject`,
//   `TerminateProcess` guards. Windows has no POSIX signals: `Terminate()` and
//   `Kill()` both force termination with distinct synthetic exit codes.
//   Охранные ветки `CreateProcessW`, `CreatePipe`, `WaitForSingleObject`,
//   `TerminateProcess`. В Windows нет POSIX-сигналов: `Terminate()` и `Kill()`
//   оба принудительно завершают процесс с разными синтетическими кодами.
// - Emscripten / freestanding: process creation returns `Error::NotSupported`;
//   identity queries are minimal stubs.
//   Создание процессов возвращает `Error::NotSupported`; запросы
//   идентификации — минимальные заглушки.
//
// Thread-safety / Потокобезопасность:
// Each `Process` object is independent and must be used from one thread at a
// time (or externally synchronized). Distinct `Process` objects may be used
// concurrently. No hidden global lock or heap allocation is performed by this
// module; spawn options reference caller storage only for the duration of the
// call and must not be mutated concurrently.
//
// Каждый объект `Process` независим и должен использоваться из одного потока
// одновременно (или при внешней синхронизации). Разные объекты `Process`
// могут использоваться параллельно. Модуль не использует скрытых глобальных
// блокировок и выделений в куче; параметры запуска ссылаются на память
// вызывающего кода только на время вызова и не должны изменяться параллельно.

#include "error.hpp"
#include "types.hpp"

namespace ftl {
namespace os {

/// Native process identifier. Zero is reserved as the invalid sentinel.
/// Нативный идентификатор процесса. Ноль зарезервирован как недопустимый.
using ProcessId = Uint64;

/// Invalid process identifier sentinel (never a valid OS process ID).
/// Недопустимый идентификатор процесса (не является корректным PID ОС).
inline constexpr ProcessId kInvalidProcessId = 0;

/// Lifecycle state reported by wait operations.
/// Состояние жизненного цикла, сообщаемое операциями ожидания.
enum class ProcessState : Uint32 {
    /// The child has not been observed to terminate yet.
    /// Дочерний процесс ещё не наблюдался завершившимся.
    Running = 0,
    /// Normal exit; `ProcessStatus::exitCode` holds the status code.
    /// Нормальный выход; `ProcessStatus::exitCode` содержит код возврата.
    Exited,
    /// Terminated by a signal; `ProcessStatus::signal` holds the signal number.
    /// Завершён сигналом; `ProcessStatus::signal` содержит номер сигнала.
    Signaled
};

/// Decoded termination status of a child process.
/// Расшифрованный статус завершения дочернего процесса.
///
/// POSIX fills `exitCode` (0..255) for `WIFEXITED` and `signal` for
/// `WIFSIGNALED`; the two fields are mutually exclusive. Windows reports every
/// termination as `Exited` with the 32-bit exit code converted to `Int32` and
/// leaves `signal` at zero (Windows has no POSIX signal status).
///
/// POSIX заполняет `exitCode` (0..255) для `WIFEXITED` и `signal` для
/// `WIFSIGNALED`; поля взаимоисключающие. Windows сообщает любое завершение
/// как `Exited` с 32-битным кодом, приведённым к `Int32`, а `signal` остаётся
/// нулём (в Windows нет POSIX-статуса сигнала).
struct ProcessStatus {
    ProcessState state = ProcessState::Running; ///< Decoded state. / Расшифрованное состояние.
    Int32 exitCode = 0;                         ///< Valid when state == Exited. / Действителен при state == Exited.
    Int32 signal = 0;                           ///< Valid when state == Signaled. / Действителен при state == Signaled.

    /// True while the child has not terminated.
    /// Истина, пока дочерний процесс не завершился.
    [[nodiscard]] constexpr bool IsRunning() const noexcept {
        return state == ProcessState::Running;
    }

    /// True only for a normal exit with code zero.
    /// Истина только при нормальном выходе с кодом ноль.
    [[nodiscard]] constexpr bool IsSuccess() const noexcept {
        return state == ProcessState::Exited && exitCode == 0;
    }
};

/// How a child's standard output or standard error stream is connected.
/// Как соединён стандартный вывод или поток ошибок дочернего процесса.
enum class StdioMode : Uint32 {
    /// Inherit the parent's corresponding standard handle/descriptor (default).
    /// Унаследовать соответствующий стандартный дескриптор родителя (по умолчанию).
    Inherit = 0,
    /// Create an anonymous pipe; parent reads it with `ReadStdout`/`ReadStderr`
    /// (or `RunCapture` drains it). The child write end is closed in the parent.
    /// Создать анонимный pipe; родитель читает через `ReadStdout`/`ReadStderr`
    /// (или `RunCapture` вычитывает его). Пишущий конец закрывается у родителя.
    Pipe,
    /// Connect to the platform null device (`/dev/null` on POSIX, `NUL` on Windows).
    /// Подключить к нулевому устройству (`/dev/null` в POSIX, `NUL` в Windows).
    Null
};

/// Options controlling one `Spawn()` call.
/// Параметры, управляющие одним вызовом `Spawn()`.
///
/// All pointer fields are borrowed for the duration of `Spawn()` only. Strings
/// are UTF-8 on POSIX. On Windows executable/working directory/argv/environment
/// strings are converted from UTF-8 to UTF-16 for `CreateProcessW`; conversion
/// failures return `Error::Overflow` or `Error::InvalidArgument`. Caller must
/// not modify the pointed-to data concurrently with `Spawn()`.
///
/// Все указатели заимствуются только на время вызова `Spawn()`. Строки — UTF-8
/// в POSIX. В Windows строки исполняемого файла, рабочего каталога, argv и
/// окружения преобразуются из UTF-8 в UTF-16 для `CreateProcessW`; ошибки
/// преобразования возвращают `Error::Overflow` или `Error::InvalidArgument`.
/// Вызывающий код не должен изменять данные параллельно с `Spawn()`.
struct SpawnOptions {
    /// Executable path or name (required, non-empty). A name without `'/'`
    /// (without path separators) is searched in `PATH` from the effective
    /// environment; a path containing `'/'` is executed directly. Never
    /// interpreted by a shell.
    /// Путь или имя исполняемого файла (обязательно, не пусто). Имя без `'/'`
    /// (без разделителей пути) ищется в `PATH` действующего окружения; путь с
    /// `'/'` исполняется напрямую. Никогда не передаётся оболочке.
    const char* executable = nullptr;

    /// Optional null-terminated argv array. If `nullptr` or `argv[0] == nullptr`,
    /// the child receives `{executable, nullptr}`. Otherwise the array must be
    /// null-terminated and remain valid until `Spawn()` returns; a very large
    /// array (more than 65536 pointers) is rejected with `Error::Overflow`.
    /// Необязательный null-терминированный массив argv. Если `nullptr` или
    /// `argv[0] == nullptr`, потомок получает `{executable, nullptr}`. Иначе
    /// массив должен быть null-терминирован и валиден до возврата `Spawn()`;
    /// слишком большой массив (более 65536 указателей) отклоняется с `Overflow`.
    const char* const* argv = nullptr;

    /// Optional full environment replacement: a null-terminated array of
    /// NUL-terminated `"NAME=VALUE"` strings with non-empty names. `nullptr`
    /// inherits the parent's current environment; an empty array
    /// (`envp[0] == nullptr`) passes an empty environment. Entries are validated
    /// before any child is created; malformed entries return `InvalidArgument`.
    /// Необязательная полная замена окружения: null-терминированный массив
    /// NUL-терминированных строк `"NAME=VALUE"` с непустыми именами. `nullptr`
    /// наследует текущее окружение родителя; пустой массив
    /// (`envp[0] == nullptr`) передаёт пустое окружение. Записи проверяются до
    /// создания потомка; некорректные записи возвращают `InvalidArgument`.
    const char* const* envp = nullptr;

    /// Optional working directory for the child. `nullptr` inherits the
    /// parent's current directory; a non-null empty string is rejected with
    /// `Error::InvalidArgument`. A missing directory fails `Spawn()` with a
    /// mapped native error such as `NotFound`.
    /// Необязательный рабочий каталог потомка. `nullptr` наследует текущий
    /// каталог родителя; непустая строка не допускается (`InvalidArgument`
    /// для пустой). Отсутствующий каталог приводит к ошибке `Spawn()` вроде
    /// `NotFound`.
    const char* workingDirectory = nullptr;

    /// Connection mode for child stdout; `Pipe` exposes `ReadStdout()`.
    /// Режим подключения stdout потомка; `Pipe` открывает `ReadStdout()`.
    StdioMode stdoutMode = StdioMode::Inherit;

    /// Connection mode for child stderr; `Pipe` exposes `ReadStderr()`.
    /// Режим подключения stderr потомка; `Pipe` открывает `ReadStderr()`.
    StdioMode stderrMode = StdioMode::Inherit;
};

/// Outcome of `RunCapture()` including captured byte counts and truncation.
/// Результат `RunCapture()`, включая размеры захваченных данных и усечение.
struct RunCaptureResult {
    ProcessStatus status;       ///< Final decoded child status. / Итоговый статус потомка.
    Size stdoutLength = 0;      ///< Bytes stored in stdout buffer. / Байт записано в буфер stdout.
    Size stderrLength = 0;      ///< Bytes stored in stderr buffer. / Байт записано в буфер stderr.
    bool stdoutTruncated = false; ///< True if stdout exceeded capacity (data drained, excess dropped). / Истина, если stdout превысил ёмкость (лишнее вычитано и отброшено).
    bool stderrTruncated = false; ///< True if stderr exceeded capacity (data drained, excess dropped). / Истина, если stderr превысил ёмкость (лишнее вычитано и отброшено).
};

/// Return the current process identifier (never zero on hosted targets).
/// Вернуть идентификатор текущего процесса (не ноль на hosted-целях).
///
/// POSIX uses `getpid()`. Windows uses `GetCurrentProcessId()`. Emscripten
/// returns a stable nonzero stub (1); freestanding returns `kInvalidProcessId`.
///
/// POSIX использует `getpid()`. Windows — `GetCurrentProcessId()`. Emscripten
/// возвращает стабильную ненулевую заглушку (1); freestanding —
/// `kInvalidProcessId`.
[[nodiscard]] ProcessId CurrentProcessId() noexcept;

/// Return the parent process identifier, or `kInvalidProcessId` if unknown.
/// Вернуть идентификатор родительского процесса или `kInvalidProcessId`, если неизвестен.
///
/// POSIX uses `getppid()`; note that reparenting may change the parent to the
/// init process. Windows walks the Toolhelp process snapshot (`th32ParentProcessID`).
/// Emscripten returns 0; freestanding returns `kInvalidProcessId`.
///
/// POSIX использует `getppid()`; при переподчинении родителем может стать
/// процесс init. Windows обходит снимок Toolhelp (`th32ParentProcessID`).
/// Emscripten возвращает 0; freestanding — `kInvalidProcessId`.
[[nodiscard]] ProcessId ParentProcessId() noexcept;

/// Check whether a process with the given identifier currently exists.
/// Проверить, существует ли процесс с указанным идентификатором.
///
/// POSIX probes with `kill(pid, 0)`: success or `EPERM` means the process exists;
/// `ESRCH` means it does not. Zombies that have not been reaped still count as
/// existing. Windows opens the process with query rights and tests whether the
/// handle is signaled; access-denied failures are treated as "exists". The
/// result is inherently racy: a PID may exit or be reused immediately after the
/// check. Invalid/zero IDs always return false.
///
/// POSIX проверяет через `kill(pid, 0)`: успех или `EPERM` означают наличие
/// процесса, `ESRCH` — отсутствие. Нереапнутые зомби всё ещё считаются
/// существующими. Windows открывает процесс с правами запроса и проверяет
/// сигнальное состояние дескриптора; отказ доступа трактуется как «существует».
/// Результат по природе подвержен гонкам: PID может завершиться или быть
/// переиспользован сразу после проверки. Нулевые/некорректные ID дают false.
[[nodiscard]] bool ProcessExists(ProcessId processId) noexcept;

/// Move-only RAII handle to a child process (or non-owning view of current).
/// Move-only RAII-дескриптор дочернего процесса (или невладеющий взгляд на текущий).
///
/// Ownership and cleanup / Владение и очистка:
/// A default-constructed object is invalid (`Id() == kInvalidProcessId`).
/// `Spawn()` returns an owning handle. `Process::Current()` returns a
/// non-owning view whose `Id()` equals `CurrentProcessId()`; wait/kill/read
/// operations on that view return `Error::InvalidArgument`, and closing it only
/// clears the view. Moving transfers ownership and leaves the source invalid.
/// Move-assigning over a live owning handle first closes (kills and reaps) the
/// previous child. The destructor calls `Close()` and never throws.
///
/// По умолчанию созданный объект недействителен (`Id() == kInvalidProcessId`).
/// `Spawn()` возвращает владеющий дескриптор. `Process::Current()` возвращает
/// невладеющий взгляд с `Id() == CurrentProcessId()`; операции ожидания,
/// убийства и чтения для него возвращают `Error::InvalidArgument`, а закрытие
/// лишь очищает взгляд. Перемещение переносит владение и оставляет источник
/// недействительным. Присваивание поверх живого владеющего дескриптора сначала
/// закрывает (убивает и реапнит) прежнего потомка. Деструктор вызывает
/// `Close()` и не бросает исключений.
///
/// Destructor / Close policy / Политика деструктора и Close:
/// `Close()` closes pipe read ends. If the handle owns a child that has not
/// been reaped yet, it sends a forced kill (`SIGKILL` on POSIX,
/// `TerminateProcess(..., 137)` on Windows), then blocks in `Wait()` to reap it
/// so no zombie or orphan is left behind. This guarantees cleanup but may block
/// briefly if the kernel delays process teardown. Call `Wait()` explicitly when
/// graceful control or exit status is needed.
///
/// `Close()` закрывает читающие концы pipe. Если дескриптор владеет ещё не
/// реапнутым потомком, он посылает принудительное завершение (`SIGKILL` в
/// POSIX, `TerminateProcess(..., 137)` в Windows), затем блокируется в `Wait()`
/// для реапа, чтобы не оставлять зомби или сироту. Это гарантирует очистку, но
/// может ненадолго заблокироваться при задержке ядра. Вызывайте `Wait()`
/// явно, когда нужны корректное завершение или код возврата.
class Process {
public:
    /// Construct an invalid, non-owning handle.
    /// Создать недействительный невладеющий дескриптор.
    Process() noexcept = default;

    /// Destroy the handle, invoking `Close()` (kill + reap if still owned).
    /// Уничтожить дескриптор, вызвав `Close()` (kill + reap для владеемого).
    ~Process() noexcept;

    /// Copying is forbidden: process handles have unique ownership.
    /// Копирование запрещено: дескриптор процесса имеет единственного владельца.
    Process(const Process&) = delete;

    /// Copy assignment is forbidden: process handles have unique ownership.
    /// Присваивание копированием запрещено: владелец процесса уникален.
    Process& operator=(const Process&) = delete;

    /// Move constructor: steals the handle and invalidates `other`.
    /// Конструктор перемещения: забирает дескриптор и делает `other` недействительным.
    Process(Process&& other) noexcept;

    /// Move assignment: closes the current child if owned, then steals `other`.
    /// Присваивание перемещением: закрывает текущего потомка, затем забирает `other`.
    Process& operator=(Process&& other) noexcept;

    /// Create a non-owning handle viewing the current process.
    /// Создать невладеющий дескриптор, ссылающийся на текущий процесс.
    ///
    /// `Id()` returns `CurrentProcessId()` and `IsRunning()` reports process
    /// existence. The destructor does not wait for or kill this process.
    ///
    /// `Id()` возвращает `CurrentProcessId()`, `IsRunning()` сообщает о
    /// существовании процесса. Деструктор не ждёт и не убивает этот процесс.
    [[nodiscard]] static Process Current() noexcept;

    /// Spawn a child process; equivalent to the free function `Spawn(options)`.
    /// Запустить дочерний процесс; эквивалент свободной функции `Spawn(options)`.
    [[nodiscard]] static Result<Process> Spawn(const SpawnOptions& options) noexcept;

    /// Return the process ID, or `kInvalidProcessId` if invalid/moved-from/closed.
    /// Вернуть PID либо `kInvalidProcessId`, если дескриптор недействителен/перемещён/закрыт.
    [[nodiscard]] ProcessId Id() const noexcept;

    /// True when the handle still identifies a process (owned or current view).
    /// Истина, когда дескриптор всё ещё идентифицирует процесс (владеемый или текущий).
    [[nodiscard]] bool IsValid() const noexcept;

    /// Contextual boolean conversion equivalent to `IsValid()`.
    /// Контекстное приведение к bool, эквивалентное `IsValid()`.
    [[nodiscard]] explicit operator bool() const noexcept { return IsValid(); }

    /// Block until the owned child terminates and decode its final status.
    /// Блокироваться до завершения владеемого потомка и расшифровать статус.
    ///
    /// Retries transparently on `EINTR`. Once reaped, subsequent `Wait()` and
    /// `TryWait()` calls return the cached final status until `Close()`/move.
    /// Pipe read ends stay open after `Wait()` so buffered output can still be
    /// read; they close in `Close()`/destructor. Calling `Wait()` on an
    /// invalid/moved-from handle returns `Error::Closed`; on a non-owning
    /// `Current()` view returns `Error::InvalidArgument`.
    ///
    /// Прозрачно повторяет ожидание при `EINTR`. После реапа последующие
    /// `Wait()`/`TryWait()` возвращают кэшированный статус до `Close()` или
    /// перемещения. Читающие концы pipe остаются открытыми после `Wait()`,
    /// чтобы можно было прочитать буферизованный вывод; закрываются в
    /// `Close()`/деструкторе. Для недействительного/перемещённого дескриптора
    /// возвращается `Error::Closed`, для невладеющего `Current()` —
    /// `Error::InvalidArgument`.
    ///
    /// Pipe deadlock warning / Предупреждение о взаимной блокировке pipe:
    /// `Wait()` does not drain pipes. If the child writes more than the pipe
    /// buffer capacity (~64 KiB on Linux) to a `Pipe` stream, it blocks in
    /// `write` and `Wait()` blocks forever. Use `RunCapture()` for concurrent
    /// draining of stdout and stderr, or drain with `ReadStdout()`/`ReadStderr()`
    /// before waiting when output is known to be small.
    ///
    /// `Wait()` не вычитывает pipe. Если потомок пишет в `Pipe`-поток больше
    /// ёмкости буфера pipe (~64 КиБ в Linux), он блокируется в `write`, и
    /// `Wait()` зависает. Используйте `RunCapture()` для одновременного чтения
    /// stdout и stderr либо вычитывайте `ReadStdout()`/`ReadStderr()` до
    /// ожидания, когда объём вывода заведомо мал.
    [[nodiscard]] Result<ProcessStatus> Wait() noexcept;

    /// Non-blocking poll for child termination.
    /// Неблокирующая проверка завершения потомка.
    ///
    /// Returns a status with `ProcessState::Running` when the child is alive;
    /// otherwise decodes and caches the final status (same caching contract as
    /// `Wait()`). Retries on `EINTR`. Invalid/moved-from handles return
    /// `Error::Closed`; non-owning `Current()` views return
    /// `Error::InvalidArgument`. If the OS reports that the child is not our
    /// child (for example `ECHILD`), a mapped native error is returned.
    ///
    /// Возвращает статус с `ProcessState::Running`, пока потомок жив; иначе
    /// расшифровывает и кэширует итоговый статус (тот же контракт, что у
    /// `Wait()`). Повторяет при `EINTR`. Недействительный/перемещённый дескриптор
    /// даёт `Error::Closed`, невладеющий `Current()` —
    /// `Error::InvalidArgument`. Если ОС сообщает, что потомок не наш
    /// (например `ECHILD`), возвращается отображённая нативная ошибка.
    [[nodiscard]] Result<ProcessStatus> TryWait() noexcept;

    /// Forcefully terminate the owned child (SIGKILL on POSIX; TerminateProcess
    /// with synthetic exit code 137 on Windows).
    /// Принудительно завершить владеемого потомка (SIGKILL в POSIX;
    /// TerminateProcess с синтетическим кодом 137 в Windows).
    ///
    /// Does not wait; call `Wait()`/`TryWait()` to reap. Returns `Error::None`
    /// if the child was already reaped or has already terminated (checked
    /// non-blockingly on Windows), `Error::Closed` for an invalid/moved-from
    /// handle, `Error::InvalidArgument` for a non-owning `Current()` view, or a
    /// mapped native error if the kill request is rejected (for example
    /// `PermissionDenied` or `NotFound`). On POSIX `EINTR` is retried.
    ///
    /// Не ожидает; для реапа вызовите `Wait()`/`TryWait()`. Возвращает
    /// `Error::None`, если потомок уже реапнут или уже завершился (в Windows
    /// проверяется неблокирующе), `Error::Closed` для недействительного/
    /// перемещённого дескриптора, `Error::InvalidArgument` для невладеющего
    /// `Current()`, либо отображённую нативную ошибку при отказе (например
    /// `PermissionDenied`, `NotFound`). В POSIX `EINTR` повторяется.
    [[nodiscard]] Error Kill() noexcept;

    /// Request graceful termination of the owned child.
    /// Запросить корректное завершение владеемого потомка.
    ///
    /// POSIX sends `SIGTERM`; the child may catch it, clean up, or exit with a
    /// signal status. Windows has no portable graceful signal for arbitrary GUI
    /// processes, so this mapped guard uses `TerminateProcess` with synthetic
    /// exit code 143 and documents that behavior explicitly. Same return
    /// contract and non-blocking nature as `Kill()`.
    ///
    /// POSIX посылает `SIGTERM`; потомок может перехватить сигнал, выполнить
    /// очистку или завершиться со статусом сигнала. В Windows нет переносимого
    /// корректного сигнала для произвольных GUI-процессов, поэтому охранная
    /// реализация использует `TerminateProcess` с синтетическим кодом 143; это
    /// явно документировано. Контракт возврата и неблокирующий характер те же,
    /// что у `Kill()`.
    [[nodiscard]] Error Terminate() noexcept;

    /// Poll whether the owned child is still running (reaps on Windows/POSIX if it exited).
    /// Опросить, жив ли владеемый потомок (реапит при завершении в POSIX/Windows).
    ///
    /// For non-owning `Current()` views this reports `ProcessExists(Id())`.
    /// Invalid/moved-from handles return false. For owned handles this may
    /// cache a final status (via `TryWait()`), but never blocks.
    ///
    /// Для невладеющего `Current()` сообщает `ProcessExists(Id())`.
    /// Недействительные/перемещённые дескрипторы дают false. Для владеемых может
    /// закэшировать итоговый статус через `TryWait()`, но никогда не блокируется.
    [[nodiscard]] bool IsRunning() noexcept;

    /// Read a chunk of child stdout from a `StdioMode::Pipe` stream.
    /// Прочитать порцию stdout потомка из потока `StdioMode::Pipe`.
    ///
    /// Reads at most `capacity` bytes, retrying on `EINTR`. Returns the number
    /// of bytes read; 0 means end-of-file (the child closed the stream). The
    /// call may block until data or EOF is available. Returns `Error::Closed`
    /// for an invalid/moved-from or non-owning handle, `Error::InvalidArgument`
    /// if stdout was not created with `StdioMode::Pipe` or if `buffer == nullptr`
    /// or `capacity == 0`, or a mapped native error on read failure. Buffer is
    /// not NUL-terminated (it is arbitrary binary data).
    ///
    /// Читает не более `capacity` байт, повторяя при `EINTR`. Возвращает число
    /// прочитанных байт; 0 означает конец файла (потомок закрыл поток). Вызов
    /// может блокироваться до появления данных или EOF. Возвращает
    /// `Error::Closed` для недействительного/перемещённого/невладеющего
    /// дескриптора, `Error::InvalidArgument`, если stdout не был создан с
    /// `StdioMode::Pipe`, либо при `buffer == nullptr`/`capacity == 0`, или
    /// отображённую нативную ошибку при сбое чтения. Буфер не завершается NUL
    /// (это произвольные двоичные данные).
    [[nodiscard]] Result<Size> ReadStdout(char* buffer, Size capacity) noexcept;

    /// Read a chunk of child stderr from a `StdioMode::Pipe` stream.
    /// Прочитать порцию stderr потомка из потока `StdioMode::Pipe`.
    ///
    /// Identical contract to `ReadStdout()`, applied to the stderr pipe.
    /// Контракт идентичен `ReadStdout()`, но для pipe stderr.
    [[nodiscard]] Result<Size> ReadStderr(char* buffer, Size capacity) noexcept;

    /// Close pipe handles and terminate/reap the owned child if still unreaped.
    /// Закрыть pipe-дескрипторы и завершить/реапнуть владеемого потомка, если он не реапнут.
    ///
    /// Idempotent and non-throwing. For owned children this implements the
    /// destructor policy described above (forced kill + blocking reap) and then
    /// resets the object to the invalid default state; for non-owning views it
    /// only resets. Already-reaped status information is discarded. Does not
    /// affect `Process` objects to which ownership was moved.
    ///
    /// Идемпотентна и не бросает исключений. Для владеемых потомков реализует
    /// политику деструктора (принудительное убийство + блокирующий реап), после
    /// чего сбрасывает объект в недействительное состояние; для невладеющих
    /// взглядов только сбрасывает. Уже реапнутый статус отбрасывается. Не влияет
    /// на объекты `Process`, которым было передано владение.
    void Close() noexcept;

private:
    friend Result<Process> Spawn(const SpawnOptions& options) noexcept;
    friend Result<RunCaptureResult> RunCapture(
        const SpawnOptions& options, char* stdoutBuffer, Size stdoutCapacity,
        char* stderrBuffer, Size stderrCapacity, Uint32 timeoutMilliseconds) noexcept;

    ProcessId id_ = kInvalidProcessId;   ///< Child PID or current PID view. / PID потомка или взгляд на текущий PID.
    ProcessStatus status_{};              ///< Cached final status after reap. / Кэшированный итоговый статус после реапа.
    bool reaped_ = false;                 ///< True once final status was collected. / Истина после получения итогового статуса.
    bool owned_ = false;                  ///< True for spawned children; false for Current(). / Истина для запущенных потомков; false для Current().

    // Platform-private handle slots kept in the header to avoid native includes.
    // Платформенные слоты дескрипторов в заголовке, чтобы не подключать нативные заголовки.
    void* nativeProcess_ = nullptr;       ///< Windows process HANDLE (unused on POSIX). / HANDLE процесса Windows (не используется в POSIX).
    void* stdoutHandle_ = nullptr;        ///< Windows stdout pipe read HANDLE. / HANDLE чтения pipe stdout в Windows.
    void* stderrHandle_ = nullptr;        ///< Windows stderr pipe read HANDLE. / HANDLE чтения pipe stderr в Windows.
    int stdoutFd_ = -1;                   ///< POSIX stdout pipe read fd (-1 if none). / POSIX fd чтения pipe stdout (-1 если нет).
    int stderrFd_ = -1;                   ///< POSIX stderr pipe read fd (-1 if none). / POSIX fd чтения pipe stderr (-1 если нет).
};

/// Spawn a child process using direct execution (no shell interpretation).
/// Запустить дочерний процесс прямым исполнением (без интерпретации оболочкой).
///
/// Validates all options before creating any OS resource. On POSIX the child
/// is created with `fork`; an error-reporting pipe with `FD_CLOEXEC` conveys
/// setup/exec errno values back to the parent, so `NotFound`,
/// `PermissionDenied`, etc. are reported accurately and no zombie or leaked
/// descriptor remains on failure. `stdoutMode`/`stderrMode` create pipes or
/// `/dev/null`; inherited streams are left untouched. On Windows the guard uses
/// `CreateProcessW` with fixed UTF-16 buffers, `CreatePipe`, and `NUL`
/// handles; no heap allocation is performed by this module.
///
/// Проверяет все параметры до создания ресурсов ОС. В POSIX потомок создаётся
/// через `fork`; pipe ошибок с `FD_CLOEXEC` передаёт errno настройки/exec
/// родителю, поэтому `NotFound`, `PermissionDenied` и т.д. сообщаются точно, а
/// при сбое не остаётся зомби или утечки дескрипторов. `stdoutMode`/
/// `stderrMode` создают pipe или `/dev/null`; унаследованные потоки не
/// трогаются. В Windows охранная ветка использует `CreateProcessW` с
/// фиксированными UTF-16 буферами, `CreatePipe` и `NUL`; модуль не выделяет
/// память в куче.
///
/// @return Owning `Process` handle on success, or a default `Process` plus error.
///         `Error::InvalidArgument` for malformed options; `Error::NotFound`
///         when the executable or working directory does not exist;
///         `Error::PermissionDenied` when execution is denied; `Error::Overflow`
///         when fixed path/command/environment buffers are too small;
///         `Error::NotSupported` on Emscripten/freestanding.
///         Владеющий дескриптор `Process` при успехе либо пустой `Process` и
///         ошибка. `InvalidArgument` для некорректных параметров; `NotFound`,
///         если исполняемый файл или рабочий каталог отсутствует;
///         `PermissionDenied` при отказе доступа; `Overflow` при нехватке
///         фиксированных буферов пути/команды/окружения; `NotSupported` в
///         Emscripten/freestanding.
[[nodiscard]] Result<Process> Spawn(const SpawnOptions& options) noexcept;

/// Run a child, capturing stdout and stderr into caller buffers, with timeout.
/// Запустить потомка, захватив stdout и stderr в буферы вызывающего кода, с таймаутом.
///
/// This convenience overload constructs `SpawnOptions` with `executable`,
/// `argv`, inherited environment and current directory, then delegates to the
/// options overload while forcing stdout/stderr to `StdioMode::Pipe`. The raw
/// buffers are not NUL-terminated; bytes beyond capacity are drained and
/// discarded (never causing a child pipe deadlock) and set the corresponding
/// `Truncated` flag. Both stdout and stderr are multiplexed with `poll()` on
/// POSIX or a non-blocking `PeekNamedPipe` loop on Windows.
///
/// Удобная перегрузка создаёт `SpawnOptions` с `executable`, `argv`,
/// унаследованным окружением и текущим каталогом, затем вызывает перегрузку с
/// опциями, принудительно включая `StdioMode::Pipe` для stdout/stderr. Сырые
/// буферы не завершаются NUL; байты сверх ёмкости вычитываются и отбрасываются
/// (без взаимной блокировки pipe) и выставляют соответствующий флаг
/// `Truncated`. stdout и stderr мультиплексируются через `poll()` в POSIX или
/// неблокирующий цикл `PeekNamedPipe` в Windows.
///
/// @param executable Required non-empty executable path/name.
///                   Обязательный непустой путь/имя исполняемого файла.
/// @param argv Optional null-terminated argv array (see `SpawnOptions`).
///             Необязательный null-терминированный массив argv.
/// @param stdoutBuffer Destination buffer; may be null only when capacity is 0
///                     (output is drained and discarded, marking truncation).
///                     Буфер назначения; допускается nullptr только при ёмкости 0
///                     (вывод вычитывается и отбрасывается с флагом усечения).
/// @param stdoutCapacity Capacity of `stdoutBuffer` in bytes.
///                       Ёмкость `stdoutBuffer` в байтах.
/// @param stderrBuffer Destination buffer for stderr (same null/0 rule).
///                     Буфер назначения для stderr (то же правило null/0).
/// @param stderrCapacity Capacity of `stderrBuffer` in bytes.
///                       Ёмкость `stderrBuffer` в байтах.
/// @param timeoutMilliseconds 0 means wait indefinitely; a positive value limits
///                     total runtime. On timeout the child is force-killed and
///                     reaped before returning `Error::TimedOut`.
///                     0 — ждать бесконечно; положительное значение ограничивает
///                     общее время. При таймауте потомок принудительно убивается
///                     и реапится до возврата `Error::TimedOut`.
/// @return `RunCaptureResult` on normal child exit (any exit code/signal is a
///         successful capture; inspect `result.status`), or a mapped error
///         (`InvalidArgument`, `NotFound`, `Overflow`, `TimedOut`, I/O error).
///         `RunCaptureResult` при нормальном завершении потомка (любой код или
///         сигнал — успешный захват; смотрите `result.status`) либо
///         отображённая ошибка (`InvalidArgument`, `NotFound`, `Overflow`,
///         `TimedOut`, ошибка ввода-вывода).
[[nodiscard]] Result<RunCaptureResult> RunCapture(
    const char* executable, const char* const* argv, char* stdoutBuffer,
    Size stdoutCapacity, char* stderrBuffer, Size stderrCapacity,
    Uint32 timeoutMilliseconds = 0) noexcept;

/// Run a child using `SpawnOptions`, capturing stdout and stderr with timeout.
/// Запустить потомка с `SpawnOptions`, захватив stdout и stderr с таймаутом.
///
/// Identical to the raw overload, but uses the provided options for environment,
/// working directory, and `executable`/`argv`. `stdoutMode` and `stderrMode` are
/// overridden to `StdioMode::Pipe`; all other option fields are honored.
///
/// Аналогично сырой перегрузке, но использует переданные опции для окружения,
/// рабочего каталога и `executable`/`argv`. Поля `stdoutMode` и `stderrMode`
/// переопределяются на `StdioMode::Pipe`; остальные поля учитываются.
[[nodiscard]] Result<RunCaptureResult> RunCapture(
    const SpawnOptions& options, char* stdoutBuffer, Size stdoutCapacity,
    char* stderrBuffer, Size stderrCapacity, Uint32 timeoutMilliseconds = 0) noexcept;

} // namespace os
} // namespace ftl
