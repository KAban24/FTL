#pragma once

// Dynamic shared-library loading and runtime symbol resolution.
// Загрузка динамических разделяемых библиотек и разрешение символов во время выполнения.
//
// This module provides a strictly move-only RAII wrapper around a native
// library handle. It never throws, never allocates for symbol lookup, and
// exposes only plain pointers, integers and `ftl::os::Result<T>` so callers
// can use it without platform headers.
//
// Модуль предоставляет строго перемещаемую RAII-обёртку над нативным
// дескриптором библиотеки. Он не использует исключения, не выделяет память
// при поиске символов и работает только с указателями, целыми числами и
// `ftl::os::Result<T>`, поэтому вызывающий код не зависит от платформенных
// заголовков.
//
// Platform support / Поддержка платформ:
//   - POSIX (Linux, macOS, BSD, Android): `dlopen` / `dlsym` / `dlclose`
//     with `RTLD_NOW | RTLD_LOCAL` and `dlerror()` diagnostics.
//   - Windows: `LoadLibraryW` / `GetProcAddress` / `FreeLibrary`, with UTF-8
//     paths converted to UTF-16 internally. `nullptr` resolves the current
//     process image via `GetModuleHandleW(nullptr)` (not unloaded on `Close`).
//   - Emscripten and other unsupported targets: operations return
//     `Error::NotSupported` without side effects.
//
//   - POSIX (Linux, macOS, BSD, Android): `dlopen` / `dlsym` / `dlclose`
//     с флагами `RTLD_NOW | RTLD_LOCAL` и диагностикой через `dlerror()`.
//   - Windows: `LoadLibraryW` / `GetProcAddress` / `FreeLibrary`; путь в UTF-8
//     внутри преобразуется в UTF-16. `nullptr` открывает образ текущего
//     процесса через `GetModuleHandleW(nullptr)` (не выгружается в `Close`).
//   - Emscripten и другие неподдерживаемые платформы: операции возвращают
//     `Error::NotSupported` без побочных эффектов.
//
// Ownership and lifetime / Владение и время жизни:
//   A `DynamicLibrary` owns its native handle exclusively. Copying is deleted;
//   moving transfers ownership and leaves the source closed. Symbol addresses
//   returned by `FindSymbol` are borrowed and remain valid only while the
//   owning library handle stays open and loaded.
//
//   `DynamicLibrary` единолично владеет нативным дескриптором. Копирование
//   запрещено; перемещение передаёт владение, оставляя источник закрытым.
//   Адреса символов, полученные через `FindSymbol`, заимствованы и остаются
//   валидными только пока соответствующий дескриптор библиотеки открыт и
//   загружен.

#include "os/error.hpp"
#include "types.hpp"

#include "atomic.hpp"
#include "cstr.hpp"
#include "traits.hpp"

namespace ftl {
namespace os {

static_assert(ftl::Atomic<Error>::is_always_lock_free,
              "DynamicLibrary LastError cache must be lock-free");

/// @brief Move-only RAII handle to a loaded shared library or the current process.
/// @brief Перемещаемый RAII-дескриптор загруженной библиотеки или текущего процесса.
///
/// All fallible methods are noexcept and report failures through `Error`.
/// The most recent failure is cached and available through `LastError()`.
/// The cache is updated by `Open`, `Close` and `FindSymbol`; querying it does
/// not raise or clear the error.
///
/// Все потенциально ошибочные методы объявлены `noexcept` и сообщают об
/// ошибках через `Error`. Последняя ошибка сохраняется и доступна через
/// `LastError()`. Кэш обновляют `Open`, `Close` и `FindSymbol`; чтение
/// ошибки её не изменяет.
///
/// @note Not thread-safe for concurrent `Open`/`Close`: mutate lifecycle from
/// one thread. Concurrent read-only `FindSymbol` calls are not synchronized
/// either, because they update `LastError()`.
/// @note Не потокобезопасен при одновременных `Open`/`Close`: изменение
/// жизненного цикла выполняйте из одного потока. Одновременные вызовы
/// `FindSymbol` также не синхронизированы, поскольку обновляют `LastError()`.
class DynamicLibrary {
public:
    /// @brief Construct a closed, empty library handle.
    /// @brief Создать пустой закрытый дескриптор библиотеки.
    DynamicLibrary() noexcept;

    /// @brief Close the library if still open; never throws.
    /// @brief Закрыть библиотеку, если она открыта; исключения не бросает.
    ///
    /// Any failure from the native close call is ignored here; use `Close()`
    /// explicitly when the result matters.
    ///
    /// Любая ошибка нативного закрытия здесь игнорируется; используйте
    /// `Close()`, если результат важен.
    ~DynamicLibrary() noexcept;

    /// @brief Take ownership of `other`'s handle, leaving `other` closed.
    /// @brief Забрать владение дескриптором `other`, оставив `other` закрытым.
    DynamicLibrary(DynamicLibrary&& other) noexcept;

    /// @brief Close the current handle and take ownership of `other`'s handle.
    /// @brief Закрыть текущий дескриптор и забрать владение дескриптором `other`.
    ///
    /// Self-move is a safe no-op. Any error from closing the previous handle is
    /// ignored; `LastError()` afterwards reflects `other`'s state.
    ///
    /// Самоперемещение безопасно и ничего не делает. Ошибка закрытия прежнего
    /// дескриптора игнорируется; `LastError()` после операции отражает
    /// состояние `other`.
    DynamicLibrary& operator=(DynamicLibrary&& other) noexcept;

    DynamicLibrary(const DynamicLibrary&) = delete;
    DynamicLibrary& operator=(const DynamicLibrary&) = delete;

    /// @brief Load a shared library, replacing any currently owned handle.
    /// @brief Загрузить разделяемую библиотеку, заменив текущий дескриптор.
    ///
    /// If this object already owns a handle it is closed first, even when the
    /// new request fails. On failure the object is left closed and
    /// `LastError()` holds the mapped error.
    ///
    /// Если объект уже владеет дескриптором, он закрывается первым, даже если
    /// новый запрос завершится ошибкой. При ошибке объект остаётся закрытым,
    /// а `LastError()` содержит отображённый код ошибки.
    ///
    /// @param path UTF-8 library path. `nullptr` requests a handle to the
    /// current process for self-symbol lookup; an empty string `""` is
    /// `Error::InvalidArgument`.
    /// @param path Путь к библиотеке в UTF-8. `nullptr` запрашивает дескриптор
    /// текущего процесса для поиска собственных символов; пустая строка `""`
    /// даёт `Error::InvalidArgument`.
    ///
    /// @return `Error::None` on success, otherwise a mapped error:
    ///         `NotFound` (missing file/module), `PermissionDenied`,
    ///         `OutOfMemory`, `InvalidArgument`, `NotSupported` (unsupported
    ///         target) or `IoError` (corrupt image or unmapped failure).
    /// @return `Error::None` при успехе, иначе отображённую ошибку:
    ///         `NotFound` (нет файла/модуля), `PermissionDenied`,
    ///         `OutOfMemory`, `InvalidArgument`, `NotSupported`
    ///         (неподдерживаемая платформа) или `IoError` (повреждённый образ
    ///         либо неотображённый сбой).
    ///
    /// @note POSIX loads with `RTLD_NOW | RTLD_LOCAL`, so unresolved symbols
    /// fail immediately and library symbols do not leak into the global scope.
    /// Windows converts paths with `MultiByteToWideChar(CP_UTF8, ...)`;
    /// `Open(nullptr)` keeps the main module handle unowned.
    /// @note POSIX загружает с `RTLD_NOW | RTLD_LOCAL`, поэтому неразрешённые
    /// символы приводят к ошибке сразу, а символы библиотеки не попадают в
    /// глобальную область видимости. Windows преобразует путь через
    /// `MultiByteToWideChar(CP_UTF8, ...)`; `Open(nullptr)` хранит дескриптор
    /// главного модуля без права выгрузки.
    [[nodiscard]] Error Open(const char* path) noexcept;

    /// @brief Convenience factory returning either a loaded library or an error.
    /// @brief Удобная фабрика: возвращает загруженную библиотеку либо ошибку.
    ///
    /// On failure the returned `Result` has `error != Error::None`,
    /// `Get() == nullptr`, and its default-constructed `value` is closed with
    /// `LastError()` equal to the failure.
    ///
    /// При ошибке возвращённый `Result` имеет `error != Error::None`,
    /// `Get() == nullptr`, а его созданное по умолчанию значение `value`
    /// закрыто и хранит ту же ошибку в `LastError()`.
    ///
    /// @param path Same contract as `Open(path)`.
    /// @param path Тот же контракт, что и у `Open(path)`.
    [[nodiscard]] static Result<DynamicLibrary> Load(const char* path) noexcept;

    /// @brief Close the owned library handle.
    /// @brief Закрыть принадлежащий дескриптор библиотеки.
    ///
    /// Idempotent: closing an already closed object returns `Error::None` and
    /// sets `LastError()` to `Error::None`. After the call the object is closed
    /// regardless of whether the native close reported an error, and all
    /// previously resolved symbol addresses become invalid.
    ///
    /// Идемпотентно: закрытие уже закрытого объекта возвращает `Error::None`
    /// и устанавливает `LastError()` в `Error::None`. После вызова объект
    /// закрыт независимо от того, сообщило ли нативное закрытие ошибку, а все
    /// ранее найденные адреса символов становятся недействительными.
    ///
    /// @return `Error::None` on success or when already closed, otherwise the
    /// mapped native unload failure.
    /// @return `Error::None` при успехе или если объект уже закрыт, иначе
    /// отображённую ошибку нативной выгрузки.
    [[nodiscard]] Error Close() noexcept;

    /// @brief Resolve a symbol and store it in a typed pointer.
    /// @brief Найти символ и сохранить его в типизированный указатель.
    ///
    /// `Symbol` may be a function pointer type (for example
    /// `int (*)(int)`) or an object pointer type (for example `void*` or
    /// `const char*`). The address is returned as-is; the caller is responsible
    /// for declaring the correct signature and type.
    ///
    /// `Symbol` может быть типом указателя на функцию (например
    /// `int (*)(int)`) или указателя на объект (например `void*` или
    /// `const char*`). Адрес возвращается как есть; вызывающий код отвечает за
    /// правильную сигнатуру и тип.
    ///
    /// @param name Non-null, non-empty NUL-terminated symbol name. POSIX name
    /// mangling rules apply (C symbols are usually unmangled).
    /// @param name Ненулевое непустое имя символа, завершённое NUL. Действуют
    /// правила именования POSIX (C-символы обычно не искажаются).
    /// @param outSymbol Required output pointer. It is set to `nullptr` on
    /// every failure, including invalid arguments, closed library, and missing
    /// symbol.
    /// @param outSymbol Обязательный выходной указатель. При любой ошибке,
    /// включая неверные аргументы, закрытую библиотеку и отсутствующий
    /// символ, устанавливается в `nullptr`.
    ///
    /// @return `Error::None` on success; `Closed` if the library is closed;
    ///         `InvalidArgument` if `name` is null/empty or `outSymbol` is
    ///         null; `NotFound` if the symbol is not exported (or resolves to
    ///         a null address); `NotSupported` on unsupported targets;
    ///         `OutOfMemory` or a mapped loader error otherwise.
    /// @return `Error::None` при успехе; `Closed` для закрытой библиотеки;
    ///         `InvalidArgument` при `name == nullptr`/пустом имени или
    ///         `outSymbol == nullptr`; `NotFound`, если символ не экспортирован
    ///         (или его адрес равен nullptr); `NotSupported` на неподдерживаемых
    ///         платформах; иначе `OutOfMemory` или отображённую ошибку
    ///         загрузчика.
    template <typename Symbol>
    [[nodiscard]] Error FindSymbol(const char* name,
                                   Symbol* outSymbol) const noexcept {
        static_assert(ftl::IsPointerV<Symbol>,
                      "FindSymbol requires a pointer symbol type");
        if (outSymbol == nullptr) {
            return Record(Error::InvalidArgument);
        }
        *outSymbol = nullptr;
        void* address = nullptr;
        const Error error = FindSymbolRaw(name, &address);
        if (error != Error::None) {
            return error;
        }
        Symbol resolved{};
        if constexpr (ftl::IsFunctionV<ftl::RemovePointerT<Symbol>>) {
            // POSIX dlsym returns void* and Windows GetProcAddress returns
            // FARPROC; copying the representation avoids conditionally
            // supported pointer-to-function casts under strict pedantic flags.
            // POSIX dlsym возвращает void*, а Windows GetProcAddress —
            // FARPROC; копирование представления избегает условно
            // поддерживаемых приведений между указателями на объект и функцию
            // при строгих флагах pedantic.
            constexpr Size kCopySize =
                sizeof(Symbol) < sizeof(address) ? sizeof(Symbol)
                                                 : sizeof(address);
            ftl::mem::Copy(&resolved, &address, kCopySize);
        } else {
            resolved = reinterpret_cast<Symbol>(address);
        }
        *outSymbol = resolved;
        lastError_.store(Error::None, ftl::MemoryOrder::Relaxed);
        return Error::None;
    }

    /// @brief Resolve a symbol and return it through `Result<Symbol>`.
    /// @brief Найти символ и вернуть его через `Result<Symbol>`.
    ///
    /// Equivalent to the out-parameter overload: on failure the result holds
    /// the mapped error and its value is a null pointer.
    ///
    /// Эквивалентно перегрузке с выходным параметром: при ошибке результат
    /// содержит отображённую ошибку, а его значение — нулевой указатель.
    template <typename Symbol>
    [[nodiscard]] Result<Symbol> FindSymbol(const char* name) const noexcept {
        static_assert(ftl::IsPointerV<Symbol>,
                      "FindSymbol requires a pointer symbol type");
        Symbol symbol{};
        const Error error = FindSymbol<Symbol>(name, &symbol);
        if (error != Error::None) {
            return Result<Symbol>(error);
        }
        return Result<Symbol>(static_cast<Symbol&&>(symbol));
    }

    /// @brief True when a native library handle is currently owned or borrowed.
    /// @brief Истина, если сейчас открыт нативный дескриптор библиотеки.
    [[nodiscard]] bool IsOpen() const noexcept {
        return nativeHandle_ != nullptr;
    }

    /// @brief Boolean conversion equivalent to `IsOpen()`.
    /// @brief Булево преобразование, эквивалентное `IsOpen()`.
    explicit operator bool() const noexcept { return IsOpen(); }

    /// @brief Last mapped error recorded by this object.
    /// @brief Последняя отображённая ошибка, записанная объектом.
    ///
    /// Reading is relaxed atomic; a value written by another thread is visible
    /// eventually and may not correspond to the caller's own operation.
    ///
    /// Чтение атомарное с ослабленной семантикой; значение, записанное другим
    /// потоком, рано или поздно станет видно и может не относиться к операции
    /// вызывающего потока.
    [[nodiscard]] Error LastError() const noexcept {
        return lastError_.load(ftl::MemoryOrder::Relaxed);
    }

private:
    [[nodiscard]] Error FindSymbolRaw(const char* name,
                                      void** outAddress) const noexcept;
    [[nodiscard]] Error Record(Error error) const noexcept {
        lastError_.store(error, ftl::MemoryOrder::Relaxed);
        return error;
    }

    void* nativeHandle_;                         ///< POSIX dlopen handle or Windows HMODULE; null = closed. / Дескриптор POSIX dlopen или Windows HMODULE; null = закрыт.
    bool owned_;                                 ///< False for the Windows main module handle. / Ложь для дескриптора главного модуля Windows.
    mutable ftl::Atomic<Error> lastError_{Error::None}; ///< Cached mapped error, lock-free atomic. / Кэшированная ошибка, атомарная без блокировок.
};

} // namespace os
} // namespace ftl
