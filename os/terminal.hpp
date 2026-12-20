#pragma once

// Terminal detection, dimensions, color capability, ANSI enabling and raw mode.
// Определение терминала, размеры, поддержка цвета, включение ANSI и raw-режим.
//
// This module centralizes the small set of terminal queries and mode switches
// needed by console front ends without leaking `<termios.h>`, `<windows.h>` or
// other platform headers into callers. All functions are `noexcept`, take a
// plain integer descriptor (`int fd`, matching CRT/POSIX file descriptors), and
// report failures through `ftl::os::Error`.
//
// Модуль собирает небольшой набор запросов к терминалу и переключений режима,
// необходимых консольным фронтендам, не раскрывая вызывающему коду
// `<termios.h>`, `<windows.h>` и другие платформенные заголовки. Все функции
// объявлены `noexcept`, принимают обычный целочисленный дескриптор (`int fd`,
// совместимый с CRT/POSIX) и сообщают об ошибках через `ftl::os::Error`.
//
// Platform notes / Заметки о платформах:
//   - POSIX (Linux, macOS, BSD, Android): `isatty`, `ioctl(TIOCGWINSZ)` and
//     `termios` (`tcgetattr` / `tcsetattr`). Color detection is a deterministic
//     heuristic over `isatty`, `NO_COLOR`, `TERM` and `COLORTERM`.
//   - Windows: `GetConsoleMode` / `SetConsoleMode` /
//     `GetConsoleScreenBufferInfo` over the OS handle obtained from the CRT
//     descriptor with `_get_osfhandle`. ANSI support is enabled with
//     `ENABLE_VIRTUAL_TERMINAL_PROCESSING` on Windows 10+ consoles.
//   - Emscripten and unsupported targets: queries report no terminal/color and
//     operations return `Error::NotSupported`.
//
//   - POSIX (Linux, macOS, BSD, Android): `isatty`, `ioctl(TIOCGWINSZ)` и
//     `termios` (`tcgetattr` / `tcsetattr`). Определение цвета — детерминированная
//     эвристика по `isatty`, `NO_COLOR`, `TERM` и `COLORTERM`.
//   - Windows: `GetConsoleMode` / `SetConsoleMode` /
//     `GetConsoleScreenBufferInfo` над дескриптором ОС, полученным из CRT-дескриптора
//     через `_get_osfhandle`. Поддержка ANSI включается флагом
//     `ENABLE_VIRTUAL_TERMINAL_PROCESSING` в консолях Windows 10+.
//   - Emscripten и неподдерживаемые платформы: запросы сообщают об отсутствии
//     терминала/цвета, операции возвращают `Error::NotSupported`.
//
// Safety / Безопасность:
//   Terminal functions validate the descriptor and never touch `stdin`,
//   `stdout` or `stderr` unless the caller passes them explicitly. Non-terminal
//   descriptors (pipes, files, sockets) are rejected with `Error::NotSupported`
//   instead of changing any process-wide state.
//
//   Функции терминала проверяют дескриптор и никогда не трогают `stdin`,
//   `stdout` или `stderr`, если вызывающий код не передал их явно. Нетерминальные
//   дескрипторы (каналы, файлы, сокеты) отклоняются с `Error::NotSupported`
//   вместо изменения общепроцессного состояния.

#include "os/error.hpp"
#include "types.hpp"

namespace ftl {
namespace os {

/// Fallback row count used when a terminal size cannot be queried.
/// Число строк по умолчанию, когда размер терминала получить не удалось.
inline constexpr Uint32 DefaultTerminalRows = 24;

/// Fallback column count used when a terminal size cannot be queried.
/// Число столбцов по умолчанию, когда размер терминала получить не удалось.
inline constexpr Uint32 DefaultTerminalColumns = 80;

/// @brief Simple row/column pair describing a terminal window in character cells.
/// @brief Простая пара «строки/столбцы», описывающая окно терминала в знакоместах.
struct TerminalDimensions {
    Uint32 Rows = DefaultTerminalRows;        ///< Visible rows (at least 1 when queried). / Видимые строки (не менее 1 при успешном запросе).
    Uint32 Columns = DefaultTerminalColumns;  ///< Visible columns (at least 1 when queried). / Видимые столбцы (не менее 1 при успешном запросе).

    /// @brief True when both dimensions are non-zero and safe for layout math.
    /// @brief Истина, если оба измерения ненулевые и пригодны для расчётов.
    [[nodiscard]] constexpr bool IsValid() const noexcept {
        return Rows > 0 && Columns > 0;
    }
};

/// @brief Report whether a descriptor refers to an interactive terminal.
/// @brief Сообщить, ссылается ли дескриптор на интерактивный терминал.
///
/// Never throws and never changes any state. Negative, closed, pipe, file and
/// socket descriptors all return `false`.
///
/// Никогда не бросает исключений и не меняет состояние. Отрицательные,
/// закрытые дескрипторы, каналы, файлы и сокеты возвращают `false`.
///
/// @param fd CRT/POSIX file descriptor to inspect. Only descriptor validity is
/// considered; the function does not modify it.
/// @param fd Проверяемый CRT/POSIX дескриптор. Учитывается только его
/// валидность; функция его не изменяет.
/// @note POSIX uses `isatty(fd) == 1`. Windows checks `GetConsoleMode` on the
/// handle from `_get_osfhandle(fd)`.
/// @note В POSIX используется `isatty(fd) == 1`. Windows проверяет
/// `GetConsoleMode` для дескриптора из `_get_osfhandle(fd)`.
[[nodiscard]] bool IsTerminal(int fd) noexcept;

/// @brief Heuristically report whether colored/ANSI output is appropriate on `fd`.
/// @brief Эвристически сообщить, уместен ли цветной/ANSI-вывод в `fd`.
///
/// Returns `false` for non-terminals and for negative/invalid descriptors.
/// On POSIX the decision is deterministic environment-driven:
///   1. `!IsTerminal(fd)` -> `false`.
///   2. `NO_COLOR` present and non-empty -> `false` (see no-color.org).
///   3. `TERM` missing, empty, or equal to `"dumb"` -> `false`.
///   4. `COLORTERM` present and non-empty -> `true`.
///   5. `TERM` contains a well-known color-capable family hint (for example
///      `xterm`, `screen`, `tmux`, `color`, `kitty`, `alacritty`, `wezterm`,
///      `foot`, `vt`, `linux`, `ansi`, `cygwin`) -> `true`; otherwise `false`.
///
/// Возвращает `false` для нетерминалов и отрицательных/недействительных
/// дескрипторов. В POSIX решение детерминированно зависит от окружения:
///   1. `!IsTerminal(fd)` -> `false`.
///   2. `NO_COLOR` задан и непуст -> `false` (см. no-color.org).
///   3. `TERM` отсутствует, пуст или равен `"dumb"` -> `false`.
///   4. `COLORTERM` задан и непуст -> `true`.
///   5. `TERM` содержит известное семейство с поддержкой цвета (например
///      `xterm`, `screen`, `tmux`, `color`, `kitty`, `alacritty`, `wezterm`,
///      `foot`, `vt`, `linux`, `ansi`, `cygwin`) -> `true`; иначе `false`.
///
/// On Windows the function requires a console output handle, honours
/// `NO_COLOR`, and probes whether `ENABLE_VIRTUAL_TERMINAL_PROCESSING` can be
/// enabled; the original console mode is restored after the probe.
///
/// В Windows функция требует консольный выходной дескриптор, учитывает
/// `NO_COLOR` и проверяет возможность включить
/// `ENABLE_VIRTUAL_TERMINAL_PROCESSING`; исходный режим консоли
/// восстанавливается после проверки.
[[nodiscard]] bool SupportsColor(int fd) noexcept;

/// @brief Query the visible terminal window size in character cells.
/// @brief Запросить видимый размер окна терминала в знакоместах.
///
/// Both output pointers are mandatory and are zeroed at entry after validation;
/// they receive non-zero dimensions only when the function returns
/// `Error::None`. The function does not consult environment defaults; use
/// `GetSizeOrDefault` when a fallback is preferred.
///
/// Оба выходных указателя обязательны и обнуляются на входе после проверки;
/// ненулевые размеры записываются только при возврате `Error::None`. Функция
/// не использует значения окружения по умолчанию; применяйте
/// `GetSizeOrDefault`, если нужен запасной вариант.
///
/// @param fd Terminal descriptor, typically `STDOUT_FILENO` / `STDERR_FILENO`.
/// @param fd Дескриптор терминала, обычно `STDOUT_FILENO` / `STDERR_FILENO`.
/// @param outRows Required output for rows; zeroed on failure.
/// @param outRows Обязательный выход для строк; обнуляется при ошибке.
/// @param outColumns Required output for columns; zeroed on failure.
/// @param outColumns Обязательный выход для столбцов; обнуляется при ошибке.
///
/// @return `Error::None` on success; `InvalidArgument` for a negative descriptor,
///         closed/bad descriptor, or null output pointer; `NotSupported` for a
///         valid non-terminal descriptor (pipe/file) or unsupported target;
///         `Interrupted`, `PermissionDenied` or `IoError` mapped from the
///         native query failure.
/// @return `Error::None` при успехе; `InvalidArgument` для отрицательного,
///         закрытого/неверного дескриптора или нулевого выходного указателя;
///         `NotSupported` для действительного нетерминального дескриптора
///         (канал/файл) или неподдерживаемой платформы; `Interrupted`,
///         `PermissionDenied` или `IoError` из нативной ошибки запроса.
[[nodiscard]] Error GetSize(int fd, Uint32* outRows,
                            Uint32* outColumns) noexcept;

/// @brief Query terminal dimensions, substituting validated fallbacks on failure.
/// @brief Запросить размеры терминала, подставляя проверенные значения при сбое.
///
/// Calls `GetSize(fd, ...)`. On success returns the queried dimensions. On any
/// failure returns `fallbackRows`/`fallbackColumns`, except that a zero
/// fallback component is replaced by `DefaultTerminalRows` /
/// `DefaultTerminalColumns`, so the result is always valid (`Rows > 0`,
/// `Columns > 0`).
///
/// Вызывает `GetSize(fd, ...)`. При успехе возвращает полученные размеры. При
/// любой ошибке возвращает `fallbackRows`/`fallbackColumns`, но нулевая
/// компонента заменяется на `DefaultTerminalRows` / `DefaultTerminalColumns`,
/// поэтому результат всегда валиден (`Rows > 0`, `Columns > 0`).
///
/// @param fd Descriptor forwarded to `GetSize`.
/// @param fd Дескриптор, передаваемый в `GetSize`.
/// @param fallbackRows Preferred rows on failure; 0 selects the default.
/// @param fallbackRows Желаемые строки при ошибке; 0 выбирает значение по умолчанию.
/// @param fallbackColumns Preferred columns on failure; 0 selects the default.
/// @param fallbackColumns Желаемые столбцы при ошибке; 0 выбирает значение по умолчанию.
[[nodiscard]] TerminalDimensions GetSizeOrDefault(
    int fd, Uint32 fallbackRows = DefaultTerminalRows,
    Uint32 fallbackColumns = DefaultTerminalColumns) noexcept;

/// @brief Enable ANSI/VT escape-sequence processing on a terminal descriptor.
/// @brief Включить обработку ANSI/VT escape-последовательностей для терминала.
///
/// On POSIX terminals ANSI processing is native; for a valid terminal the call
/// returns `Error::None` without changing modes. On Windows the function sets
/// `ENABLE_VIRTUAL_TERMINAL_PROCESSING` in the console output mode (an
/// already-enabled flag succeeds immediately). Non-terminal descriptors return
/// `Error::NotSupported` and are never modified.
///
/// В терминалах POSIX обработка ANSI нативна; для действительного терминала
/// вызов возвращает `Error::None`, не меняя режимы. В Windows функция
/// выставляет `ENABLE_VIRTUAL_TERMINAL_PROCESSING` в режиме консольного вывода
/// (уже установленный флаг сразу даёт успех). Нетерминальные дескрипторы
/// возвращают `Error::NotSupported` и не изменяются.
///
/// @return `Error::None` on success; `InvalidArgument` for negative/closed/bad
///         descriptors; `NotSupported` for non-terminals, unsupported targets,
///         or Windows consoles without VT processing support;
///         `PermissionDenied` when the console mode cannot be changed; or a
///         mapped native error.
/// @return `Error::None` при успехе; `InvalidArgument` для отрицательных,
///         закрытых или неверных дескрипторов; `NotSupported` для нетерминалов,
///         неподдерживаемых платформ или консолей Windows без поддержки VT;
///         `PermissionDenied`, если режим консоли нельзя изменить; либо
///         отображённую нативную ошибку.
[[nodiscard]] Error EnableAnsi(int fd) noexcept;

/// @brief Switch a terminal between raw and conventional canonical mode.
/// @brief Переключить терминал между raw-режимом и обычным каноническим режимом.
///
/// This stateless function does not remember previous settings. Enabling raw
/// mode disables canonical buffering, echo, signal generation and input/output
/// translations so single key presses and arbitrary bytes can be read. On
/// POSIX, `SetRawMode(fd, false)` applies a conventional cooked configuration
/// (canonical mode, echo, `ISIG`, `IEXTEN`, `ICRNL`, `IXON`, `OPOST`, `VMIN=1`,
/// `VTIME=0`) rather than restoring arbitrary custom settings. On Windows,
/// disabling restores `ENABLE_ECHO_INPUT | ENABLE_LINE_INPUT |
/// ENABLE_PROCESSED_INPUT` and preserves other mode bits. Use `RawModeGuard`
/// when the exact original terminal state must be restored automatically.
///
/// Эта функция без сохранения состояния не помнит прежние настройки. Включение
/// raw-режима отключает каноническую буферизацию, эхо, генерацию сигналов и
/// преобразования ввода/вывода, чтобы читать отдельные нажатия и произвольные
/// байты. В POSIX `SetRawMode(fd, false)` применяет обычную «приготовленную»
/// конфигурацию (канонический режим, эхо, `ISIG`, `IEXTEN`, `ICRNL`, `IXON`,
/// `OPOST`, `VMIN=1`, `VTIME=0`), а не восстанавливает произвольные
/// пользовательские настройки. В Windows отключение восстанавливает
/// `ENABLE_ECHO_INPUT | ENABLE_LINE_INPUT | ENABLE_PROCESSED_INPUT` и сохраняет
/// остальные биты режима. Используйте `RawModeGuard`, если нужно автоматически
/// восстановить точное исходное состояние терминала.
///
/// @param fd Terminal input descriptor, typically `STDIN_FILENO`.
/// @param fd Дескриптор ввода терминала, обычно `STDIN_FILENO`.
/// @param enabled `true` enters raw mode; `false` applies conventional cooked
/// mode.
/// @param enabled `true` включает raw-режим; `false` применяет обычный
/// канонический режим.
///
/// @return `Error::None` on success; `InvalidArgument` for negative, closed or
///         invalid descriptors; `NotSupported` for valid non-terminal
///         descriptors or unsupported targets; `PermissionDenied`, `Interrupted`
///         or `IoError` mapped from the native mode call.
/// @return `Error::None` при успехе; `InvalidArgument` для отрицательных,
///         закрытых или неверных дескрипторов; `NotSupported` для валидных
///         нетерминальных дескрипторов или неподдерживаемых платформ;
///         `PermissionDenied`, `Interrupted` или `IoError` из нативной ошибки
///         смены режима.
[[nodiscard]] Error SetRawMode(int fd, bool enabled) noexcept;

/// @brief Move-only RAII guard that enters raw mode and restores exact prior state.
/// @brief Перемещаемый RAII-сторож, включающий raw-режим и точно восстанавливающий прежнее состояние.
///
/// `RawModeGuard(fd)` attempts to capture the current terminal state and switch
/// `fd` to raw mode. The captured native state is stored inline (no heap
/// allocation). If `Enable(fd)` succeeds, `IsActive()` is true and the
/// destructor (or `Disable()`) restores the exact settings captured before the
/// switch. If construction fails (invalid/non-terminal fd, unsupported target)
/// the guard stays inactive and `LastError()` reports the failure; destruction
/// then does nothing.
///
/// `RawModeGuard(fd)` пытается сохранить текущее состояние терминала и
/// перевести `fd` в raw-режим. Сохранённое нативное состояние хранится внутри
/// объекта (без выделения памяти в куче). Если `Enable(fd)` успешен,
/// `IsActive()` истинно, а деструктор (или `Disable()`) восстанавливает точные
/// настройки, снятые до переключения. Если создание не удалось (неверный или
/// нетерминальный fd, неподдерживаемая платформа), сторож остаётся неактивным,
/// а `LastError()` сообщает ошибку; деструктор ничего не делает.
///
/// Ownership / Владение:
///   The guard owns only the saved terminal state; it does not own or close
///   the descriptor. The caller must keep `fd` open until `Disable()` or
///   destruction. Copying is deleted; moving transfers the active restoration
///   obligation and leaves the source inactive.
///
///   Сторож владеет только сохранённым состоянием терминала; дескриптор ему не
///   принадлежит и не закрывается. Вызывающий код должен держать `fd` открытым
///   до `Disable()` или разрушения. Копирование запрещено; перемещение передаёт
///   обязанность восстановления и оставляет источник неактивным.
///
/// @note Not thread-safe: use one guard per thread/descriptor and do not share
/// a single guard across threads. Concurrent terminal mode changes are
/// serialized only by the OS.
/// @note Не потокобезопасен: используйте отдельный сторож на поток/дескриптор и
/// не разделяйте один объект между потоками. Одновременные смены режима
/// терминала сериализуются только ОС.
class RawModeGuard {
public:
    /// @brief Construct an inactive guard that owns no terminal state.
    /// @brief Создать неактивный сторож, не владеющий состоянием терминала.
    RawModeGuard() noexcept;

    /// @brief Capture `fd`'s state and enter raw mode if possible.
    /// @brief Сохранить состояние `fd` и по возможности включить raw-режим.
    ///
    /// Equivalent to constructing an inactive guard and calling `Enable(fd)`.
    /// Construction cannot return an error; inspect `IsActive()` or
    /// `LastError()` afterwards.
    ///
    /// Эквивалентно созданию неактивного сторожа и вызову `Enable(fd)`.
    /// Конструктор не может вернуть ошибку; проверьте `IsActive()` или
    /// `LastError()` после него.
    ///
    /// @param fd Terminal input descriptor to put in raw mode.
    /// @param fd Дескриптор ввода терминала для перевода в raw-режим.
    explicit RawModeGuard(int fd) noexcept;

    /// @brief Restore saved terminal state if active; never throws.
    /// @brief Восстановить сохранённое состояние терминала, если сторож активен; исключения не бросает.
    ///
    /// Errors from restoring are ignored here; call `Disable()` explicitly if
    /// the result matters.
    ///
    /// Ошибки восстановления здесь игнорируются; вызывайте `Disable()` явно,
    /// если результат важен.
    ~RawModeGuard() noexcept;

    /// @brief Transfer active restoration obligation from `other`.
    /// @brief Передать обязанность восстановления от `other`.
    RawModeGuard(RawModeGuard&& other) noexcept;

    /// @brief Restore current state if active, then take `other`'s state.
    /// @brief Восстановить текущее состояние, если активно, затем забрать состояние `other`.
    ///
    /// Self-move is a safe no-op. A failure restoring the previous state is
    /// ignored before stealing `other`.
    ///
    /// Самоперемещение безопасно и ничего не делает. Ошибка восстановления
    /// прежнего состояния игнорируется перед заимствованием `other`.
    RawModeGuard& operator=(RawModeGuard&& other) noexcept;

    RawModeGuard(const RawModeGuard&) = delete;
    RawModeGuard& operator=(const RawModeGuard&) = delete;

    /// @brief Capture `fd`'s current state and switch it to raw mode.
    /// @brief Сохранить текущее состояние `fd` и переключить его в raw-режим.
    ///
    /// Fails with `Error::Busy` if this guard is already active (the existing
    /// state is preserved). On success the guard becomes active, stores the
    /// exact pre-switch state, and remembers `fd`. On failure it stays
    /// inactive, forgets any fd, and `LastError()` reports the mapped error.
    ///
    /// Возвращает `Error::Busy`, если сторож уже активен (существующее
    /// состояние сохраняется). При успехе сторож становится активным, хранит
    /// точное состояние до переключения и запоминает `fd`. При ошибке он
    /// остаётся неактивным, забывает fd, а `LastError()` сообщает отображённую
    /// ошибку.
    ///
    /// @param fd Terminal input descriptor to enter raw mode.
    /// @param fd Дескриптор ввода терминала для перевода в raw-режим.
    /// @return `Error::None` on success, `Busy` if already active,
    ///         `InvalidArgument` for negative/invalid/closed descriptors,
    ///         `NotSupported` for non-terminals or unsupported targets, or a
    ///         mapped native error.
    /// @return `Error::None` при успехе, `Busy` если уже активен,
    ///         `InvalidArgument` для отрицательных/неверных/закрытых
    ///         дескрипторов, `NotSupported` для нетерминалов или
    ///         неподдерживаемых платформ, либо отображённую нативную ошибку.
    [[nodiscard]] Error Enable(int fd) noexcept;

    /// @brief Restore the exact saved terminal state and become inactive.
    /// @brief Восстановить точное сохранённое состояние терминала и стать неактивным.
    ///
    /// Idempotent: disabling an inactive guard returns `Error::None` and sets
    /// `LastError()` to `Error::None`. If restoring fails (for example the
    /// caller already closed `fd`), the guard still becomes inactive and
    /// returns the mapped error. The descriptor itself is never closed.
    ///
    /// Идемпотентно: отключение неактивного сторожа возвращает `Error::None`
    /// и устанавливает `LastError()` в `Error::None`. Если восстановление не
    /// удалось (например, вызывающий код уже закрыл `fd`), сторож всё равно
    /// становится неактивным и возвращает отображённую ошибку. Сам дескриптор
    /// никогда не закрывается.
    [[nodiscard]] Error Disable() noexcept;

    /// @brief True while raw mode was enabled and not yet restored.
    /// @brief Истина, пока raw-режим включён и ещё не восстановлен.
    [[nodiscard]] bool IsActive() const noexcept { return active_; }

    /// @brief Boolean conversion equivalent to `IsActive()`.
    /// @brief Булево преобразование, эквивалентное `IsActive()`.
    explicit operator bool() const noexcept { return active_; }

    /// @brief Descriptor currently under raw mode, or -1 when inactive.
    /// @brief Дескриптор в raw-режиме, или -1 когда сторож неактивен.
    [[nodiscard]] int Fd() const noexcept { return fd_; }

    /// @brief Last mapped error recorded by this guard.
    /// @brief Последняя отображённая ошибка, записанная сторожем.
    [[nodiscard]] Error LastError() const noexcept { return lastError_; }

private:
    /// Opaque inline storage for `struct termios` (POSIX) or console mode
    /// words (Windows); sized generously and checked with `static_assert` in
    /// the implementation so no heap allocation is required.
    /// Непрозрачное встроенное хранилище для `struct termios` (POSIX) или слов
    /// режима консоли (Windows); размер выбран с запасом и проверяется
    /// `static_assert` в реализации, чтобы обойтись без кучи.
    struct Storage {
        alignas(8) Uint64 Words[16] = {};
    };

    [[nodiscard]] Error Record(Error error) noexcept {
        lastError_ = error;
        return error;
    }

    Storage savedState_{};   ///< Exact native state captured by `Enable`. / Точное нативное состояние, сохранённое `Enable`.
    int fd_ = -1;            ///< Descriptor owning raw mode, or -1. / Дескриптор в raw-режиме, или -1.
    bool active_ = false;    ///< True while restoration is owed. / Истина, пока требуется восстановление.
    Error lastError_ = Error::None; ///< Cached mapped error. / Кэшированная отображённая ошибка.
};

} // namespace os
} // namespace ftl
