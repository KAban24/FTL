#pragma once

// Anonymous byte pipes with move-only RAII ownership and non-blocking support.
// Анонимные байтовые каналы с перемещаемым RAII-владением и неблокирующим режимом.
//
// A `Pipe` owns both ends of a unidirectional OS pipe: a read end and a write
// end. Bytes written to the write end are read back in order from the read
// end with no message boundaries. The object never throws, performs no hidden
// heap allocations, and uses `ftl::os::Error` for every fallible operation.
//
// `Pipe` владеет обоими концами однонаправленного канала ОС: концом чтения и
// концом записи. Байты, записанные в конец записи, читаются из конца чтения в
// том же порядке без границ сообщений. Объект не использует исключения, не
// выполняет скрытых выделений памяти и сообщает об ошибках через
// `ftl::os::Error`.
//
// Platform notes / Заметки о платформах:
//   - POSIX (Linux, macOS, BSD, Android): uses `pipe2` where available with a
//     `pipe` + `fcntl` fallback. `NonBlocking` sets `O_NONBLOCK` on both ends;
//     `CloseOnExec` sets `FD_CLOEXEC` on both ends. Reads use `read(2)` and
//     writes use `write(2)`. `WriteSome`/`Write` temporarily block `SIGPIPE`
//     for the calling thread with `pthread_sigmask`, snapshot whether SIGPIPE
//     was already pending before the write, map `EPIPE` to `Error::BrokenPipe`,
//     and consume only a newly generated pending signal while it is still
//     blocked. A SIGPIPE that was already blocked and pending before the call
//     belongs to the caller and is left pending; no process-wide signal handler
//     is modified.
//   - Windows: uses `CreatePipe` with non-inheritable handles. Anonymous
//     synchronous pipes have no portable non-blocking mode; requesting
//     `PipeFlags::NonBlocking` returns `Error::NotSupported`. `CloseOnExec` is
//     satisfied by the non-inheritable handles.
//   - Emscripten and other unsupported targets: creation returns
//     `Error::NotSupported`; `IsValid()` remains false.
//
//   - POSIX (Linux, macOS, BSD, Android): используется `pipe2`, где он есть,
//     с запасным путём `pipe` + `fcntl`. `NonBlocking` выставляет `O_NONBLOCK`
//     на обоих концах, `CloseOnExec` — `FD_CLOEXEC`. Чтение идёт через
//     `read(2)`, запись через `write(2)`. `WriteSome`/`Write` временно блокируют
//     `SIGPIPE` только в вызывающем потоке через `pthread_sigmask`, запоминают,
//     был ли SIGPIPE уже ожидающим до записи, отображают `EPIPE` в
//     `Error::BrokenPipe` и забирают только вновь сгенерированный ожидающий
//     сигнал, пока он заблокирован. Уже ожидавший до вызова SIGPIPE принадлежит
//     вызывающему коду и остаётся ожидающим; глобальный обработчик сигнала не
//     изменяется.
//   - Windows: используется `CreatePipe` с не наследуемыми дескрипторами.
//     У синхронных анонимных каналов нет переносимого неблокирующего режима,
//     поэтому запрос `PipeFlags::NonBlocking` возвращает `Error::NotSupported`.
//     `CloseOnExec` обеспечивается не наследуемыми дескрипторами.
//   - Emscripten и другие неподдерживаемые платформы: создание возвращает
//     `Error::NotSupported`; `IsValid()` остаётся ложным.
//
// Threading / Потокобезопасность:
//   Lifecycle operations (`Open`, `Close`, `CloseRead`, `CloseWrite`, move)
//   must be externally synchronized. Once a pipe is open, one thread may read
//   from the read end while another writes to the write end: the end states and
//   handles are immutable during I/O and `LastError()` is a lock-free atomic.
//   Concurrent calls on the same end are serialized only at the OS level; each
//   call is atomic with respect to bytes but their relative order is unspecified.
//
//   Операции жизненного цикла (`Open`, `Close`, `CloseRead`, `CloseWrite`,
//   перемещение) должны быть внешне синхронизированы. После открытия один поток
//   может читать из конца чтения, пока другой пишет в конец записи: состояния
//   концов и дескрипторы во время ввода-вывода не меняются, а `LastError()` —
//   атомарное значение без блокировок. Одновременные вызовы на одном конце
//   сериализуются только на уровне ОС; каждый вызов атомарен по байтам, но их
//   взаимный порядок не определён.

#include "os/error.hpp"
#include "types.hpp"

#include "atomic.hpp"

namespace ftl {
namespace os {

static_assert(ftl::Atomic<Error>::is_always_lock_free,
              "Pipe LastError cache must be lock-free");

/// @brief Creation flags for `Pipe::Open` / `Pipe::Create`.
/// @brief Флаги создания для `Pipe::Open` / `Pipe::Create`.
enum class PipeFlags : Uint32 {
    None = 0,                ///< Blocking pipe, default inheritance semantics. / Блокирующий канал, стандартное наследование.
    NonBlocking = 1u << 0,   ///< Set non-blocking mode on both ends (POSIX only). / Неблокирующий режим обоих концов (только POSIX).
    CloseOnExec = 1u << 1,   ///< Set close-on-exec on both ends. / Закрывать оба конца при exec.
};

/// @brief Combine pipe flag sets.
/// @brief Объединить наборы флагов канала.
[[nodiscard]] inline constexpr PipeFlags operator|(PipeFlags lhs,
                                                   PipeFlags rhs) noexcept {
    return static_cast<PipeFlags>(static_cast<Uint32>(lhs) |
                                  static_cast<Uint32>(rhs));
}

/// @brief Intersect pipe flag sets.
/// @brief Пересечь наборы флагов канала.
[[nodiscard]] inline constexpr PipeFlags operator&(PipeFlags lhs,
                                                   PipeFlags rhs) noexcept {
    return static_cast<PipeFlags>(static_cast<Uint32>(lhs) &
                                  static_cast<Uint32>(rhs));
}

/// @brief True when every bit of `flag` is present in `flags`.
/// @brief Истина, если в `flags` присутствуют все биты `flag`.
[[nodiscard]] inline constexpr bool HasPipeFlag(PipeFlags flags,
                                                PipeFlags flag) noexcept {
    const Uint32 raw = static_cast<Uint32>(flags);
    const Uint32 mask = static_cast<Uint32>(flag);
    return (raw & mask) == mask;
}

/// @brief Move-only anonymous pipe owning one read end and one write end.
/// @brief Перемещаемый анонимный канал, владеющий концом чтения и концом записи.
///
/// Both ends can be closed independently with `CloseRead()` and
/// `CloseWrite()`. Closing the write end lets readers observe EOF (a successful
/// read returning zero bytes). Closing all read ends makes writes fail with
/// `Error::BrokenPipe`.
///
/// Оба конца можно закрывать независимо через `CloseRead()` и `CloseWrite()`.
/// Закрытие конца записи позволяет читателю увидеть EOF (успешное чтение,
/// вернувшее ноль байт). Закрытие всех концов чтения приводит к ошибке записи
/// `Error::BrokenPipe`.
///
/// Ownership / Владение:
///   The object exclusively owns its open ends. Copying is deleted; moving
///   transfers all remaining open ends and leaves the source closed.
///
///   Объект единолично владеет открытыми концами. Копирование запрещено;
///   перемещение передаёт все оставшиеся открытые концы и оставляет источник
///   закрытым.
class Pipe {
public:
    /// @brief Construct a closed pipe with no valid ends.
    /// @brief Создать закрытый канал без действительных концов.
    Pipe() noexcept;

    /// @brief Close any remaining open ends; never throws.
    /// @brief Закрыть оставшиеся открытые концы; исключения не бросает.
    ///
    /// Native close errors are ignored here; use `Close()` explicitly when the
    /// result matters.
    ///
    /// Ошибки нативного закрытия здесь игнорируются; используйте `Close()`,
    /// если результат важен.
    ~Pipe() noexcept;

    /// @brief Transfer both ends from `other`, leaving `other` closed.
    /// @brief Передать оба конца из `other`, оставив `other` закрытым.
    Pipe(Pipe&& other) noexcept;

    /// @brief Close current ends and transfer `other`'s ends.
    /// @brief Закрыть текущие концы и забрать концы `other`.
    ///
    /// Self-move is a safe no-op. Errors from closing the old ends are ignored;
    /// after the move `LastError()` reflects `other`'s cached error.
    ///
    /// Самоперемещение безопасно и ничего не делает. Ошибки закрытия старых
    /// концов игнорируются; после перемещения `LastError()` отражает
    /// сохранённую ошибку `other`.
    Pipe& operator=(Pipe&& other) noexcept;

    Pipe(const Pipe&) = delete;
    Pipe& operator=(const Pipe&) = delete;

    /// @brief Create a new pipe, closing any previously owned ends.
    /// @brief Создать новый канал, закрыв ранее принадлежащие концы.
    ///
    /// Existing open ends are closed first, even if validation or creation
    /// fails. On failure the object is left with both ends closed and
    /// `LastError()` holds the mapped error.
    ///
    /// Ранее открытые концы закрываются первыми, даже если проверка или
    /// создание завершатся ошибкой. При ошибке объект остаётся с закрытыми
    /// концами, а `LastError()` хранит отображённую ошибку.
    ///
    /// @param flags Combination of `PipeFlags` values. Unknown bits return
    /// `Error::InvalidArgument`. `NonBlocking` returns `Error::NotSupported`
    /// on Windows and unsupported targets.
    /// @param flags Комбинация значений `PipeFlags`. Неизвестные биты дают
    /// `Error::InvalidArgument`. `NonBlocking` возвращает
    /// `Error::NotSupported` в Windows и на неподдерживаемых платформах.
    ///
    /// @return `Error::None` on success; `InvalidArgument` for unknown flag
    ///         bits; `NotSupported` for unsupported combinations/targets;
    ///         `OutOfMemory`, `PermissionDenied`, `Busy` or `IoError` mapped
    ///         from the native creation failure.
    /// @return `Error::None` при успехе; `InvalidArgument` для неизвестных
    ///         битов флагов; `NotSupported` для неподдерживаемых комбинаций или
    ///         платформ; `OutOfMemory`, `PermissionDenied`, `Busy` или
    ///         `IoError` из нативной ошибки создания.
    [[nodiscard]] Error Open(PipeFlags flags = PipeFlags::None) noexcept;

    /// @brief Convenience factory returning a new pipe or a mapped error.
    /// @brief Удобная фабрика: возвращает новый канал либо отображённую ошибку.
    ///
    /// On failure the result holds the error and a default (closed) `Pipe`
    /// whose `LastError()` equals that error.
    ///
    /// При ошибке результат хранит ошибку и созданный по умолчанию (закрытый)
    /// `Pipe`, чей `LastError()` равен этой ошибке.
    [[nodiscard]] static Result<Pipe> Create(
        PipeFlags flags = PipeFlags::None) noexcept;

    /// @brief Close the read end if open.
    /// @brief Закрыть конец чтения, если он открыт.
    ///
    /// Idempotent: closing an already closed end returns `Error::None`.
    /// After a successful close the read end reports `Error::Closed` for reads
    /// and `IsReadOpen()` is false. The write end is unaffected.
    ///
    /// Идемпотентно: закрытие уже закрытого конца возвращает `Error::None`.
    /// После успешного закрытия чтение возвращает `Error::Closed`, а
    /// `IsReadOpen()` ложно. Конец записи не затрагивается.
    [[nodiscard]] Error CloseRead() noexcept;

    /// @brief Close the write end if open.
    /// @brief Закрыть конец записи, если он открыт.
    ///
    /// Idempotent: closing an already closed end returns `Error::None`.
    /// After close, readers observing the shared pipe eventually receive EOF
    /// once buffered bytes are drained. The read end is unaffected.
    ///
    /// Идемпотентно: закрытие уже закрытого конца возвращает `Error::None`.
    /// После закрытия читатели общего канала в итоге получат EOF, когда
    /// буферизованные байты будут прочитаны. Конец чтения не затрагивается.
    [[nodiscard]] Error CloseWrite() noexcept;

    /// @brief Close both ends.
    /// @brief Закрыть оба конца.
    ///
    /// Idempotent. Both ends are attempted even if closing one fails; the
    /// returned error is the first non-`None` failure, and `LastError()` holds
    /// the same value.
    ///
    /// Идемпотентно. Оба конца закрываются, даже если закрытие одного не
    /// удалось; возвращается первая ненулевая ошибка, и `LastError()` содержит
    /// то же значение.
    [[nodiscard]] Error Close() noexcept;

    /// @brief True when the read end is owned and open.
    /// @brief Истина, если конец чтения принадлежит объекту и открыт.
    [[nodiscard]] bool IsReadOpen() const noexcept { return readOpen_; }

    /// @brief True when the write end is owned and open.
    /// @brief Истина, если конец записи принадлежит объекту и открыт.
    [[nodiscard]] bool IsWriteOpen() const noexcept { return writeOpen_; }

    /// @brief True when at least one end is open.
    /// @brief Истина, если открыт хотя бы один конец.
    [[nodiscard]] bool IsValid() const noexcept {
        return readOpen_ || writeOpen_;
    }

    /// @brief Boolean conversion equivalent to `IsValid()`.
    /// @brief Булево преобразование, эквивалентное `IsValid()`.
    explicit operator bool() const noexcept { return IsValid(); }

    /// @brief Perform one native read attempt from the read end.
    /// @brief Выполнить одну нативную попытку чтения из конца чтения.
    ///
    /// Reads at most `capacity` bytes. A single call may return fewer bytes
    /// than requested; it never loops to fill the buffer. With `capacity == 0`
    /// it succeeds with `*outRead == 0` even if `buffer` is null. `buffer` must
    /// be non-null when `capacity > 0`.
    ///
    /// Читает не более `capacity` байт. Один вызов может вернуть меньше
    /// запрошенного и не зацикливается для заполнения буфера. При
    /// `capacity == 0` вызов успешен с `*outRead == 0`, даже если `buffer`
    /// равен null. При `capacity > 0` `buffer` должен быть ненулевым.
    ///
    /// @param buffer Destination buffer, or null only when `capacity == 0`.
    /// @param buffer Буфер назначения; null допустим только при `capacity == 0`.
    /// @param capacity Maximum bytes to read.
    /// @param capacity Максимальное число читаемых байт.
    /// @param outRead Optional byte count output; zeroed on entry and set on
    /// every return (zero on error).
    /// @param outRead Необязательный выходной счётчик; обнуляется на входе и
    /// заполняется при любом возврате (ноль при ошибке).
    ///
    /// @return `Error::None` when bytes were read, or when EOF was reached
    ///         (`*outRead == 0`, peer closed every write end and no buffered
    ///         data remains). Returns `Error::Closed` if the read end is
    ///         closed, `InvalidArgument` for a null buffer with non-zero
    ///         capacity, `WouldBlock` in non-blocking mode when no bytes are
    ///         available, `Interrupted` if the native call was interrupted by a
    ///         signal (not retried by `ReadSome`), or a mapped I/O error.
    /// @return `Error::None` если байты прочитаны либо достигнут EOF
    ///         (`*outRead == 0`, все концы записи закрыты и данных нет).
    ///         Возвращает `Error::Closed`, если конец чтения закрыт;
    ///         `InvalidArgument` для нулевого буфера при ненулевой ёмкости;
    ///         `WouldBlock` в неблокирующем режиме при отсутствии данных;
    ///         `Interrupted`, если нативный вызов прерван сигналом
    ///         (`ReadSome` не повторяет вызов); либо отображённую ошибку ввода-вывода.
    ///
    /// @note On POSIX the single native read is capped to `SSIZE_MAX`; on
    /// Windows each call is capped to `DWORD` maximum.
    /// @note В POSIX одно нативное чтение ограничено `SSIZE_MAX`; в Windows
    /// каждый вызов ограничен максимумом `DWORD`.
    [[nodiscard]] Error ReadSome(void* buffer, ftl::Size capacity,
                                 ftl::Size* outRead = nullptr) noexcept;

    /// @brief Read until `capacity` bytes are collected, EOF is reached, or an
    /// error occurs.
    /// @brief Читать до накопления `capacity` байт, EOF или ошибки.
    ///
    /// Internally loops over `ReadSome`, retrying `Error::Interrupted`
    /// automatically. On success returns `Error::None` with `*outRead` equal to
    /// the number of bytes collected; the count is smaller than `capacity` only
    /// at EOF. If an error such as `WouldBlock` occurs after some bytes were
    /// already read, the error is returned and `*outRead` reports the partial
    /// count that must still be consumed by the caller.
    ///
    /// Внутри зацикливается через `ReadSome`, автоматически повторяя
    /// `Error::Interrupted`. При успехе возвращает `Error::None`, а `*outRead`
    /// равно числу собранных байт; счётчик меньше `capacity` только при EOF.
    /// Если ошибка вроде `WouldBlock` возникла после чтения части байт,
    /// возвращается ошибка, а `*outRead` содержит частичное количество, которое
    /// вызывающий код всё равно должен учесть.
    ///
    /// @warning On a blocking pipe `Read` waits until `capacity` bytes arrive
    /// or the write end is closed. Use `ReadSome` for request/response or
    /// interactive protocols.
    /// @warning На блокирующем канале `Read` ждёт, пока придёт `capacity` байт
    /// или закроется конец записи. Для запрос-ответных и интерактивных
    /// протоколов используйте `ReadSome`.
    [[nodiscard]] Error Read(void* buffer, ftl::Size capacity,
                             ftl::Size* outRead = nullptr) noexcept;

    /// @brief Perform one native write attempt to the write end.
    /// @brief Выполнить одну нативную попытку записи в конец записи.
    ///
    /// Writes at most `size` bytes and may accept only a prefix of the buffer.
    /// With `size == 0` it succeeds with `*outWritten == 0` even if `buffer` is
    /// null; with `size > 0`, `buffer` must be non-null.
    ///
    /// Пишет не более `size` байт и может принять только префикс буфера. При
    /// `size == 0` вызов успешен с `*outWritten == 0`, даже если `buffer` равен
    /// null; при `size > 0` `buffer` должен быть ненулевым.
    ///
    /// @param buffer Source buffer, or null only when `size == 0`.
    /// @param buffer Исходный буфер; null допустим только при `size == 0`.
    /// @param size Number of bytes to write.
    /// @param size Число записываемых байт.
    /// @param outWritten Optional byte count output; zeroed on entry and set
    /// on every return (zero on error).
    /// @param outWritten Необязательный выходной счётчик; обнуляется на входе
    /// и заполняется при любом возврате (ноль при ошибке).
    ///
    /// @return `Error::None` when at least one byte (or zero requested) was
    ///         written; `Closed` if the write end is closed; `InvalidArgument`
    ///         for a null buffer with non-zero size; `WouldBlock` in
    ///         non-blocking mode when the pipe is full; `BrokenPipe` when all
    ///         read ends are closed (the process is not terminated by
    ///         `SIGPIPE` on POSIX); `Interrupted` if interrupted by a signal
    ///         (not retried by `WriteSome`); or a mapped I/O error.
    /// @return `Error::None`, если записан хотя бы один байт (или запрошен
    ///         ноль); `Closed`, если конец записи закрыт; `InvalidArgument`
    ///         для нулевого буфера при ненулевой длине; `WouldBlock` в
    ///         неблокирующем режиме при заполненном канале; `BrokenPipe`, если
    ///         все концы чтения закрыты (в POSIX процесс не завершается по
    ///         `SIGPIPE`); `Interrupted` при прерывании сигналом (`WriteSome`
    ///         не повторяет вызов); либо отображённую ошибку ввода-вывода.
    ///
    /// @note POSIX implementation blocks `SIGPIPE` only for the calling thread
    /// around `write(2)`. It snapshots pending SIGPIPE state before the write
    /// and, on `EPIPE`, discards only the SIGPIPE newly generated by this call
    /// while it is still blocked (even when the caller already had SIGPIPE
    /// blocked). A pending SIGPIPE that existed before the call is preserved
    /// for the caller. Thus a closed peer yields `Error::BrokenPipe` without
    /// changing the process-wide disposition, and unblocking SIGPIPE later
    /// cannot deliver a signal left behind by this write. Each call is capped
    /// to `SSIZE_MAX` (POSIX) or `DWORD` maximum (Windows).
    /// @note Реализация POSIX блокирует `SIGPIPE` только в вызывающем потоке
    /// вокруг `write(2)`. Перед записью она запоминает состояние ожидания
    /// SIGPIPE и при `EPIPE` отбрасывает только вновь сгенерированный этим
    /// вызовом SIGPIPE, пока тот ещё заблокирован (даже если вызывающий поток
    /// уже блокировал SIGPIPE). Ожидавший до вызова SIGPIPE сохраняется для
    /// вызывающего кода. Поэтому закрытый пир даёт `Error::BrokenPipe` без
    /// изменения общепроцессного обработчика, а последующая разблокировка
    /// SIGPIPE не доставит сигнал, оставленный этой записью. Каждый вызов
    /// ограничен `SSIZE_MAX` (POSIX) или максимумом `DWORD` (Windows).
    [[nodiscard]] Error WriteSome(const void* buffer, ftl::Size size,
                                  ftl::Size* outWritten = nullptr) noexcept;

    /// @brief Write all `size` bytes, looping over partial writes.
    /// @brief Записать все `size` байт, обрабатывая частичные записи.
    ///
    /// Internally loops over `WriteSome`, retrying `Error::Interrupted`
    /// automatically and advancing after each partial write. On success
    /// `*outWritten == size`. On error the call returns immediately with
    /// `*outWritten` equal to the total bytes already written; in non-blocking
    /// mode a `WouldBlock` result may therefore report partial progress.
    ///
    /// Внутри зацикливается через `WriteSome`, автоматически повторяя
    /// `Error::Interrupted` и продвигаясь после каждой частичной записи. При
    /// успехе `*outWritten == size`. При ошибке вызов немедленно возвращается,
    /// а `*outWritten` равно уже записанному количеству; в неблокирующем режиме
    /// результат `WouldBlock` может сообщать частичный прогресс.
    ///
    /// @warning On a blocking pipe a write larger than the OS pipe buffer waits
    /// for a concurrent reader to drain data; otherwise it blocks indefinitely.
    /// @warning На блокирующем канале запись больше буфера канала ОС ждёт, пока
    /// параллельный читатель освободит место; иначе вызов заблокируется навсегда.
    [[nodiscard]] Error Write(const void* buffer, ftl::Size size,
                              ftl::Size* outWritten = nullptr) noexcept;

    /// @brief Alias for `Write` emphasizing that all bytes are attempted.
    /// @brief Псевдоним `Write`, подчёркивающий попытку записать все байты.
    ///
    /// Has identical semantics, partial-progress reporting and error behavior
    /// as `Write`.
    ///
    /// Имеет ту же семантику, отчёт о частичном прогрессе и поведение ошибок,
    /// что и `Write`.
    [[nodiscard]] Error WriteAll(const void* buffer, ftl::Size size,
                                 ftl::Size* outWritten = nullptr) noexcept {
        return Write(buffer, size, outWritten);
    }

    /// @brief Last mapped error recorded by this object.
    /// @brief Последняя отображённая ошибка, записанная объектом.
    ///
    /// Lock-free atomic; concurrent reads and writes on opposite pipe ends do
    /// not race, but the value may reflect the other end's latest operation.
    ///
    /// Атомарное значение без блокировок; одновременные чтение и запись на
    /// разных концах канала не создают гонку, но значение может отражать
    /// последнюю операцию другого конца.
    [[nodiscard]] Error LastError() const noexcept {
        return lastError_.load(ftl::MemoryOrder::Relaxed);
    }

private:
    [[nodiscard]] Error CloseEnd(IntPtr* handle, bool* open) noexcept;
    [[nodiscard]] Error Record(Error error) const noexcept {
        lastError_.store(error, ftl::MemoryOrder::Relaxed);
        return error;
    }
    void StealFrom(Pipe& other) noexcept;
    void ResetOwnership() noexcept;

    IntPtr readHandle_ = -1;   ///< POSIX fd or Windows HANDLE; -1 when closed. / POSIX fd или Windows HANDLE; -1 при закрытии.
    IntPtr writeHandle_ = -1;  ///< POSIX fd or Windows HANDLE; -1 when closed. / POSIX fd или Windows HANDLE; -1 при закрытии.
    bool readOpen_ = false;    ///< True while the read end is owned. / Истина, пока конец чтения принадлежит объекту.
    bool writeOpen_ = false;   ///< True while the write end is owned. / Истина, пока конец записи принадлежит объекту.
    mutable ftl::Atomic<Error> lastError_{Error::None}; ///< Cached mapped error, lock-free atomic. / Кэшированная ошибка, атомарная без блокировок.
};

} // namespace os
} // namespace ftl
