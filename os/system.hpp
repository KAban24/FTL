#pragma once

// FTL OS abstraction: fixed-capacity strings and host/system queries.
// Абстракция ОС FTL: строки фиксированной ёмкости и запросы о системе.
//
// This header is platform-neutral: it includes no native OS headers and uses
// only `ftl::` primitive types plus the shared `ftl::os::Error`/`Result<T>`
// model. All string results live in caller-owned or stack-owned fixed buffers,
// so the hot paths never allocate heap memory and never throw exceptions.
//
// Этот заголовок платформенно-нейтрален: он не подключает нативные заголовки
// ОС и использует только примитивные типы `ftl::` и общую модель ошибок
// `ftl::os::Error`/`Result<T>`. Все строковые результаты размещаются в
// фиксированных буферах вызывающего кода или на стеке, поэтому горячие пути
// не выделяют память в куче и не бросают исключений.

#include "error.hpp"
#include "types.hpp"

namespace ftl {
namespace os {

/// Fixed-capacity, always NUL-terminated byte string with no heap allocation.
/// Строка фиксированной ёмкости с завершающим NUL без выделения в куче.
///
/// The object owns an inline array of exactly `N` bytes. At most `N - 1`
/// payload bytes are stored; the byte at `Storage[Length()]` is always `'\0'`.
/// Copy and move operations copy only the used prefix (`Length() + 1` bytes),
/// so the uninitialized tail is never read. The type has trivial storage and no
/// destructor side effects; it is suitable for stack, static, and embedded
/// buffers. It intentionally provides no implicit conversion from arbitrary
/// `const char*` because silent truncation would hide configuration errors:
/// use `Assign()`/`Append()` and inspect the returned `Error`.
///
/// Объект владеет встроенным массивом ровно из `N` байт. Хранится не более
/// `N - 1` полезных байт; байт `Storage[Length()]` всегда равен `'\0'`.
/// Копирование и перемещение переносят только используемый префикс
/// (`Length() + 1` байт), поэтому неинициализированный хвост никогда не
/// читается. Тип не имеет побочных эффектов в деструкторе и подходит для
/// стековых, статических и встроенных буферов. Неявное преобразование из
/// произвольного `const char*` намеренно отсутствует, чтобы скрытое усечение
/// не маскировало ошибки конфигурации: используйте `Assign()`/`Append()` и
/// проверяйте возвращённый `Error`.
///
/// @tparam N Total buffer size in bytes, including the terminating NUL.
///           Полный размер буфера в байтах, включая завершающий NUL.
template <Size N>
class BasicOsString {
public:
    static_assert(N >= 2, "BasicOsString capacity must hold at least one character plus NUL");
    static_assert(N <= static_cast<Size>(0x7FFFFFFFu),
                  "BasicOsString capacity must fit portable 32-bit buffer APIs");

    /// Total inline buffer size in bytes (including the terminating NUL).
    /// Полный размер встроенного буфера в байтах (включая завершающий NUL).
    static constexpr Size kCapacity = N;

    /// Construct an empty string.
    /// Создать пустую строку.
    BasicOsString() noexcept : Length_(0) { Storage_[0] = '\0'; }

    /// Copy constructor: copies only the used prefix and its NUL terminator.
    /// Конструктор копирования: копирует только используемый префикс и NUL.
    BasicOsString(const BasicOsString& other) noexcept : Length_(other.Length_) {
        for (Size i = 0; i <= Length_; ++i) {
            Storage_[i] = other.Storage_[i];
        }
    }

    /// Copy assignment: copies only the used prefix and its NUL terminator.
    /// Присваивание копированием: копирует только используемый префикс и NUL.
    BasicOsString& operator=(const BasicOsString& other) noexcept {
        if (this != &other) {
            Length_ = other.Length_;
            for (Size i = 0; i <= Length_; ++i) {
                Storage_[i] = other.Storage_[i];
            }
        }
        return *this;
    }

    /// Move constructor: transfers contents and clears the source to empty.
    /// Конструктор перемещения: переносит содержимое и очищает источник.
    BasicOsString(BasicOsString&& other) noexcept : Length_(other.Length_) {
        for (Size i = 0; i <= Length_; ++i) {
            Storage_[i] = other.Storage_[i];
        }
        other.Clear();
    }

    /// Move assignment: transfers contents and clears the source to empty.
    /// Присваивание перемещением: переносит содержимое и очищает источник.
    BasicOsString& operator=(BasicOsString&& other) noexcept {
        if (this != &other) {
            Length_ = other.Length_;
            for (Size i = 0; i <= Length_; ++i) {
                Storage_[i] = other.Storage_[i];
            }
            other.Clear();
        }
        return *this;
    }

    /// Total buffer capacity in bytes, including space for the NUL terminator.
    /// Полная ёмкость буфера в байтах, включая место под завершающий NUL.
    [[nodiscard]] static constexpr Size Capacity() noexcept { return N; }

    /// Maximum number of payload bytes that fit (capacity minus one NUL byte).
    /// Максимальное число полезных байт (ёмкость минус один байт NUL).
    [[nodiscard]] static constexpr Size MaxLength() noexcept { return N - 1; }

    /// Current payload length in bytes, excluding the terminating NUL.
    /// Текущая длина полезных данных в байтах без завершающего NUL.
    [[nodiscard]] Size Length() const noexcept { return Length_; }

    /// True when the string is empty (length zero).
    /// Истина, когда строка пуста (длина ноль).
    [[nodiscard]] bool Empty() const noexcept { return Length_ == 0; }

    /// Read-only pointer to the always NUL-terminated payload.
    /// Указатель только для чтения на всегда NUL-терминированные данные.
    [[nodiscard]] const char* Data() const noexcept { return Storage_; }

    /// Read-only pointer to the always NUL-terminated payload (`c_str` alias).
    /// Указатель только для чтения на всегда NUL-терминированные данные.
    [[nodiscard]] const char* c_str() const noexcept { return Storage_; }

    /// Mutable storage for low-level OS adapters that fill buffers directly.
    /// Изменяемое хранилище для низкоуровневых адаптеров ОС, заполняющих буфер.
    ///
    /// Callers that write through this pointer must finish by calling
    /// `SetLength()` (or `Assign()`), because `Length_` and NUL termination are
    /// only updated by those methods. Prefer `Assign()`/`Append()` in normal
    /// code. The function itself does not modify the string state.
    ///
    /// Вызывающий код, пишущий через этот указатель, обязан завершить работу
    /// вызовом `SetLength()` (или `Assign()`), поскольку длина и завершающий
    /// NUL обновляются только этими методами. В обычном коде предпочитайте
    /// `Assign()`/`Append()`. Сама функция состояние строки не меняет.
    [[nodiscard]] char* MutableData() noexcept { return Storage_; }

    /// Clear contents to the empty string.
    /// Очистить содержимое до пустой строки.
    void Clear() noexcept {
        Storage_[0] = '\0';
        Length_ = 0;
    }

    /// Terminate the string after `length` bytes previously written to storage.
    /// Завершить строку после `length` байт, ранее записанных в хранилище.
    ///
    /// This is the companion of `MutableData()`: it writes `Storage[length] =
    /// '\0'` and stores `length`. If `length >= Capacity()`, the string is
    /// cleared and `Error::Overflow` is returned; the buffer is never overrun.
    ///
    /// Это дополнение к `MutableData()`: записывает `Storage[length] = '\0'` и
    /// сохраняет `length`. Если `length >= Capacity()`, строка очищается и
    /// возвращается `Error::Overflow`; выхода за границы буфера нет.
    Error SetLength(Size length) noexcept {
        if (length >= N) {
            Clear();
            return Error::Overflow;
        }
        Storage_[length] = '\0';
        Length_ = length;
        return Error::None;
    }

    /// Copy a NUL-terminated string into this buffer.
    /// Скопировать NUL-терминированную строку в этот буфер.
    ///
    /// On `nullptr` the string is cleared and `Error::InvalidArgument` is
    /// returned. If the source is longer than `MaxLength()`, the string is
    /// cleared and `Error::Overflow` is returned without modifying the source.
    /// On success the object holds a copy and `Error::None` is returned.
    ///
    /// При `nullptr` строка очищается и возвращается `Error::InvalidArgument`.
    /// Если источник длиннее `MaxLength()`, строка очищается и возвращается
    /// `Error::Overflow` без изменения источника. При успехе объект содержит
    /// копию и возвращается `Error::None`.
    Error Assign(const char* text) noexcept {
        if (text == nullptr) {
            Clear();
            return Error::InvalidArgument;
        }
        Size length = 0;
        for (;;) {
            if (text[length] == '\0') {
                break;
            }
            if (length == N - 1) {
                Clear();
                return Error::Overflow;
            }
            ++length;
        }
        for (Size i = 0; i < length; ++i) {
            Storage_[i] = text[i];
        }
        Storage_[length] = '\0';
        Length_ = length;
        return Error::None;
    }

    /// Copy exactly `length` bytes and append a terminating NUL.
    /// Скопировать ровно `length` байт и добавить завершающий NUL.
    ///
    /// `data` must point to at least `length` readable bytes; a NUL byte inside
    /// the range is copied as ordinary data (the string may then contain an
    /// embedded NUL, while `Length()` remains authoritative). On `nullptr` or
    /// `length >= Capacity()` the string is cleared and the corresponding error
    /// (`InvalidArgument`/`Overflow`) is returned.
    ///
    /// `data` должен указывать как минимум на `length` читаемых байт; NUL внутри
    /// диапазона копируется как обычный байт (строка может содержать встроенный
    /// NUL, а `Length()` остаётся авторитетной длиной). При `nullptr` или
    /// `length >= Capacity()` строка очищается и возвращается соответствующая
    /// ошибка (`InvalidArgument`/`Overflow`).
    Error Assign(const char* data, Size length) noexcept {
        if (data == nullptr) {
            Clear();
            return Error::InvalidArgument;
        }
        if (length >= N) {
            Clear();
            return Error::Overflow;
        }
        for (Size i = 0; i < length; ++i) {
            Storage_[i] = data[i];
        }
        Storage_[length] = '\0';
        Length_ = length;
        return Error::None;
    }

    /// Append a NUL-terminated string to the current contents.
    /// Дописать NUL-терминированную строку к текущему содержимому.
    ///
    /// On `nullptr` returns `Error::InvalidArgument`. On insufficient remaining
    /// capacity returns `Error::Overflow` and leaves the string unchanged. On
    /// success returns `Error::None`. The source may alias this string's own
    /// buffer because the length is measured before any byte is written.
    ///
    /// При `nullptr` возвращает `Error::InvalidArgument`. При нехватке места
    /// возвращает `Error::Overflow` и оставляет строку без изменений. При успехе
    /// возвращает `Error::None`. Источник может ссылаться на собственный буфер
    /// строки, поскольку длина измеряется до записи первого байта.
    Error Append(const char* text) noexcept {
        if (text == nullptr) {
            return Error::InvalidArgument;
        }
        Size extra = 0;
        for (;;) {
            if (text[extra] == '\0') {
                break;
            }
            if (Length_ + extra == N - 1) {
                return Error::Overflow;
            }
            ++extra;
        }
        for (Size i = 0; i < extra; ++i) {
            Storage_[Length_ + i] = text[i];
        }
        Length_ += extra;
        Storage_[Length_] = '\0';
        return Error::None;
    }

    /// Append exactly `length` bytes from `data` and keep NUL termination.
    /// Дописать ровно `length` байт из `data`, сохранив завершающий NUL.
    ///
    /// The source may contain embedded NUL bytes. On invalid source or
    /// insufficient capacity the string is left unchanged and the error is
    /// returned (`InvalidArgument` or `Overflow`).
    ///
    /// Источник может содержать встроенные NUL. При некорректном источнике или
    /// нехватке места строка остаётся без изменений, а ошибка возвращается
    /// (`InvalidArgument` или `Overflow`).
    Error Append(const char* data, Size length) noexcept {
        if (data == nullptr) {
            return Error::InvalidArgument;
        }
        if (length > (N - 1) - Length_) {
            return Error::Overflow;
        }
        for (Size i = 0; i < length; ++i) {
            Storage_[Length_ + i] = data[i];
        }
        Length_ += length;
        Storage_[Length_] = '\0';
        return Error::None;
    }

    /// Append a single byte while preserving NUL termination.
    /// Дописать один байт, сохраняя завершающий NUL.
    ///
    /// Returns `Error::Overflow` (leaving contents unchanged) when full.
    /// Возвращает `Error::Overflow` (не меняя содержимое), когда места нет.
    Error AppendChar(char value) noexcept {
        if (Length_ >= N - 1) {
            return Error::Overflow;
        }
        Storage_[Length_] = value;
        ++Length_;
        Storage_[Length_] = '\0';
        return Error::None;
    }

    /// Compare with another fixed string (byte-exact, length-aware).
    /// Сравнить с другой фиксированной строкой (побайтно, с учётом длины).
    [[nodiscard]] bool operator==(const BasicOsString& other) const noexcept {
        if (Length_ != other.Length_) {
            return false;
        }
        for (Size i = 0; i < Length_; ++i) {
            if (Storage_[i] != other.Storage_[i]) {
                return false;
            }
        }
        return true;
    }

    /// Compare with another fixed string for inequality.
    /// Сравнить с другой фиксированной строкой на неравенство.
    [[nodiscard]] bool operator!=(const BasicOsString& other) const noexcept {
        return !(*this == other);
    }

    /// Compare with a NUL-terminated C string (null never equals).
    /// Сравнить с NUL-терминированной C-строкой (nullptr никогда не равен).
    [[nodiscard]] bool operator==(const char* text) const noexcept {
        if (text == nullptr) {
            return false;
        }
        Size i = 0;
        for (; i < Length_; ++i) {
            if (text[i] == '\0' || text[i] != Storage_[i]) {
                return false;
            }
        }
        return text[i] == '\0';
    }

    /// Compare with a NUL-terminated C string for inequality.
    /// Сравнить с NUL-терминированной C-строкой на неравенство.
    [[nodiscard]] bool operator!=(const char* text) const noexcept {
        return !(*this == text);
    }

    /// Symmetric comparison with a C string on the left-hand side.
    /// Симметричное сравнение с C-строкой слева.
    [[nodiscard]] friend bool operator==(const char* lhs, const BasicOsString& rhs) noexcept {
        return rhs == lhs;
    }

    /// Symmetric inequality comparison with a C string on the left-hand side.
    /// Симметричное сравнение на неравенство с C-строкой слева.
    [[nodiscard]] friend bool operator!=(const char* lhs, const BasicOsString& rhs) noexcept {
        return !(rhs == lhs);
    }

private:
    char Storage_[N];
    Size Length_;
};

/// General-purpose fixed string (1024 bytes: up to 1023 payload bytes + NUL).
/// Универсальная фиксированная строка (1024 байта: до 1023 байт данных + NUL).
using OsString = BasicOsString<1024>;

/// Filesystem path string (4096 bytes: up to 4095 payload bytes + NUL).
/// Строка пути файловой системы (4096 байт: до 4095 байт данных + NUL).
using PathString = BasicOsString<4096>;

/// Memory statistics snapshot expressed in bytes.
/// Снимок статистики памяти в байтах.
struct MemoryInfo {
    Uint64 totalBytes = 0;      ///< Total usable physical memory. / Всего физической памяти.
    Uint64 availableBytes = 0;  ///< Memory available to new allocations. / Память, доступная новым выделениям.
    Uint64 freeBytes = 0;       ///< Completely unused physical memory. / Полностью свободная физическая память.
};

/// Identity and home directory of the effective current user.
/// Идентификатор и домашний каталог действующего пользователя.
struct UserInfo {
    OsString userName;          ///< Login/user name (never null). / Имя пользователя (не nullptr).
    PathString homeDirectory;   ///< Home directory from account database/env. / Домашний каталог из БД учётных записей/окружения.
    Uint32 userId = 0;          ///< Effective user ID (0 on Windows). / Эффективный ID пользователя (0 в Windows).
    Uint32 groupId = 0;         ///< Effective group ID (0 on Windows). / Эффективный ID группы (0 в Windows).
};

/// Aggregated, best-effort snapshot of the host system.
/// Сводный снимок системы, заполняемый по мере доступности данных.
///
/// Numeric fields are zero and fixed strings are empty when the corresponding
/// query is unavailable on the platform. Individual query functions report
/// precise errors; `QuerySystemInfo()` intentionally collapses failures.
///
/// Числовые поля равны нулю, а строки пусты, когда соответствующий запрос
/// недоступен на платформе. Индивидуальные функции сообщают точные ошибки;
/// `QuerySystemInfo()` намеренно сводит их к значениям по умолчанию.
struct SystemInfo {
    Uint32 cpuCount = 0;            ///< Logical CPUs usable by the process. / Логические CPU, доступные процессу.
    Size cacheLineSize = 0;         ///< CPU cache line bytes, or 0 if unknown. / Байт кэш-линии CPU или 0, если неизвестно.
    Size pageSize = 0;              ///< Virtual memory page size in bytes. / Размер страницы виртуальной памяти в байтах.
    OsString hostname;              ///< Network node name. / Сетевое имя узла.
    OsString osName;                ///< Operating system family name (Linux, macOS, Windows). / Семейство ОС.
    OsString osVersion;             ///< Kernel release / OS version string. / Релиз ядра / версия ОС.
    MemoryInfo memory;              ///< Memory snapshot (zero fields if unavailable). / Снимок памяти (нули, если недоступно).
    Uint64 uptimeMilliseconds = 0;  ///< Monotonic time since boot in milliseconds. / Монотонное время с загрузки в миллисекундах.
    Uint64 uptimeNanoseconds = 0;   ///< Monotonic time since boot in nanoseconds. / Монотонное время с загрузки в наносекундах.
};

/// Number of logical CPUs available to this process.
/// Количество логических CPU, доступных этому процессу.
///
/// Never returns zero on supported hosted platforms: if the kernel query fails,
/// the function conservatively returns 1. On freestanding targets it returns 1.
///
/// Никогда не возвращает ноль на поддерживаемых hosted-платформах: при ошибке
/// запроса к ядру консервативно возвращается 1. На freestanding-целях — 1.
[[nodiscard]] Uint32 CpuCount() noexcept;

/// CPU cache line size in bytes, or 0 when it cannot be determined.
/// Размер кэш-линии CPU в байтах или 0, если его нельзя определить.
///
/// POSIX: `sysconf(_SC_LEVEL1_DCACHE_LINESIZE)` where available; macOS/BSD use
/// `sysctlbyname`. Windows: `GetLogicalProcessorInformation`. The value is a
/// hint for false-sharing avoidance, never used for correctness.
///
/// POSIX: `sysconf(_SC_LEVEL1_DCACHE_LINESIZE)` где доступно; macOS/BSD
/// используют `sysctlbyname`. Windows: `GetLogicalProcessorInformation`.
/// Значение — подсказка против ложного разделения, не влияет на корректность.
[[nodiscard]] Size CacheLineSize() noexcept;

/// Virtual memory page size in bytes.
/// Размер страницы виртуальной памяти в байтах.
///
/// Uses `sysconf(_SC_PAGESIZE)` on POSIX and `GetSystemInfo().dwPageSize` on
/// Windows. Falls back to 4096 if the platform query fails.
///
/// Использует `sysconf(_SC_PAGESIZE)` в POSIX и `GetSystemInfo().dwPageSize`
/// в Windows. При ошибке запроса возвращает запасное значение 4096.
[[nodiscard]] Size PageSize() noexcept;

/// Query the network host name into a fixed string.
/// Получить сетевое имя узла в фиксированную строку.
///
/// POSIX: `uname().nodename` with a `gethostname` fallback. Windows:
/// `GetComputerNameA`. Returns `Overflow` if the native name exceeds
/// `OsString::MaxLength()`, or a mapped native error when the query fails.
///
/// POSIX: `uname().nodename` с запасным `gethostname`. Windows:
/// `GetComputerNameA`. Возвращает `Overflow`, если имя длиннее
/// `OsString::MaxLength()`, либо отображённую нативную ошибку при сбое.
[[nodiscard]] Result<OsString> Hostname() noexcept;

/// Query the operating system family name (e.g. "Linux", "macOS", "Windows").
/// Получить имя семейства ОС (например, "Linux", "macOS", "Windows").
///
/// POSIX returns `uname().sysname`; Windows reports `"Windows"`. The result is
/// a short display identifier, not a security boundary.
///
/// POSIX возвращает `uname().sysname`; Windows сообщает `"Windows"`. Результат
/// — короткий идентификатор для отображения, не граница безопасности.
[[nodiscard]] Result<OsString> OsName() noexcept;

/// Query the kernel release or OS version string.
/// Получить строку релиза ядра или версии ОС.
///
/// POSIX returns `uname().release` (for example `"6.8.0-generic"`). Windows
/// formats the `RtlGetVersion` major.minor.build triple via the ntdll export.
/// Returns a mapped native error if the platform call fails.
///
/// POSIX возвращает `uname().release` (например, `"6.8.0-generic"`). Windows
/// форматирует тройку major.minor.build из `RtlGetVersion` через экспорт ntdll.
/// При сбое платформенного вызова возвращается отображённая ошибка.
[[nodiscard]] Result<OsString> OsVersion() noexcept;

/// Monotonic uptime since system boot in nanoseconds.
/// Монотонное время работы системы с загрузки в наносекундах.
///
/// POSIX uses `CLOCK_BOOTTIME` where available (Linux, includes suspend), then
/// falls back to `CLOCK_MONOTONIC`. Windows derives nanoseconds from
/// `GetTickCount64()` milliseconds. Returns `NotSupported` on freestanding
/// targets and mapped native errors if `clock_gettime` fails.
///
/// POSIX использует `CLOCK_BOOTTIME` где доступно (Linux, учитывает suspend),
/// затем `CLOCK_MONOTONIC`. Windows вычисляет наносекунды из миллисекунд
/// `GetTickCount64()`. На freestanding-целях возвращает `NotSupported`, при
/// сбое `clock_gettime` — отображённую нативную ошибку.
[[nodiscard]] Result<Uint64> UptimeNanoseconds() noexcept;

/// Monotonic uptime since system boot in milliseconds.
/// Монотонное время работы системы с загрузки в миллисекундах.
///
/// Derived from `UptimeNanoseconds()` on POSIX and from `GetTickCount64()` on
/// Windows. Saturates at `Uint64` range limits instead of wrapping.
///
/// На POSIX вычисляется из `UptimeNanoseconds()`, в Windows — из
/// `GetTickCount64()`. При переполнении насыщается, а не заворачивается.
[[nodiscard]] Result<Uint64> UptimeMilliseconds() noexcept;

/// Query host physical memory statistics (total/available/free bytes).
/// Получить статистику физической памяти (всего/доступно/свободно байт).
///
/// Linux/Android parse `/proc/meminfo` (`MemTotal`, `MemAvailable`, `MemFree`)
/// with a `sysinfo(2)` fallback. macOS uses `sysctlbyname("hw.memsize")` where
/// possible; other POSIX systems fall back to `sysconf(_SC_PHYS_PAGES,
/// _SC_AVPHYS_PAGES)`. Windows uses `GlobalMemoryStatusEx`; both `available`
/// and `free` map to `ullAvailPhys` because Windows does not separate them.
/// Returns `NotSupported` when no platform query succeeds.
///
/// Linux/Android читают `/proc/meminfo` (`MemTotal`, `MemAvailable`, `MemFree`)
/// с запасным `sysinfo(2)`. macOS по возможности использует
/// `sysctlbyname("hw.memsize")`; остальные POSIX — `sysconf(_SC_PHYS_PAGES,
/// _SC_AVPHYS_PAGES)`. Windows использует `GlobalMemoryStatusEx`, где и
/// `available`, и `free` равны `ullAvailPhys`. Если ни один запрос не удался,
/// возвращается `NotSupported`.
[[nodiscard]] Result<MemoryInfo> GetMemoryInfo() noexcept;

/// Query the effective user name.
/// Получить имя действующего пользователя.
///
/// POSIX reads the password database via thread-safe `getpwuid_r(geteuid())`
/// and falls back to `USER`/`LOGNAME` environment variables if the database
/// lookup fails. Windows uses `GetUserNameA`. The result is a login name, not
/// a security credential.
///
/// POSIX читает базу паролей через потокобезопасный `getpwuid_r(geteuid())` и
/// при сбое обращается к переменным окружения `USER`/`LOGNAME`. Windows
/// использует `GetUserNameA`. Результат — имя входа, а не секрет.
[[nodiscard]] Result<OsString> UserName() noexcept;

/// Query effective user identity (name, home directory, uid/gid).
/// Получить идентификатор действующего пользователя (имя, домашний каталог, uid/gid).
///
/// POSIX uses `getpwuid_r` with a fixed stack buffer (no heap allocation);
/// `ERANGE` maps to `Overflow`. Windows fills the name from `GetUserNameA`,
/// the home directory from `USERPROFILE`/`HOMEDRIVE`+`HOMEPATH`, and leaves
/// uid/gid at zero. Does not verify that the home directory exists.
///
/// POSIX использует `getpwuid_r` с фиксированным стековым буфером (без кучи);
/// `ERANGE` отображается в `Overflow`. Windows берёт имя из `GetUserNameA`,
/// домашний каталог из `USERPROFILE`/`HOMEDRIVE`+`HOMEPATH`, а uid/gid равны
/// нулю. Существование каталога не проверяется.
[[nodiscard]] Result<UserInfo> CurrentUser() noexcept;

/// Resolve the current user's home directory without creating it.
/// Определить домашний каталог пользователя без его создания.
///
/// POSIX prefers a non-empty `HOME`, then the password database entry. Windows
/// prefers `USERPROFILE`, then `HOMEDRIVE`+`HOMEPATH`. Returns `NotFound` when
/// no source yields a non-empty path and `Overflow` if it exceeds `PathString`.
///
/// POSIX предпочитает непустой `HOME`, затем запись из базы паролей. Windows
/// предпочитает `USERPROFILE`, затем `HOMEDRIVE`+`HOMEPATH`. Возвращает
/// `NotFound`, если непустой путь не найден, и `Overflow` при превышении
/// `PathString`.
[[nodiscard]] Result<PathString> HomeDirectory() noexcept;

/// Resolve the conventional per-user configuration directory (no creation).
/// Определить стандартный каталог конфигурации пользователя (без создания).
///
/// POSIX honors an absolute `XDG_CONFIG_HOME`; otherwise uses
/// `$HOME/.config` (Linux/BSD/Android) or `$HOME/Library/Application Support`
/// (macOS). Windows uses `%APPDATA%`, falling back to
/// `%USERPROFILE%\\AppData\\Roaming`. Relative XDG values are ignored per the
/// XDG Base Directory specification. The directory is not created or checked.
///
/// POSIX учитывает абсолютный `XDG_CONFIG_HOME`; иначе использует
/// `$HOME/.config` (Linux/BSD/Android) или `$HOME/Library/Application Support`
/// (macOS). Windows использует `%APPDATA%` с запасным
/// `%USERPROFILE%\\AppData\\Roaming`. Относительные значения XDG игнорируются
/// по спецификации XDG Base Directory. Каталог не создаётся и не проверяется.
[[nodiscard]] Result<PathString> ConfigDirectory() noexcept;

/// Resolve the conventional per-user cache directory (no creation).
/// Определить стандартный каталог кэша пользователя (без создания).
///
/// POSIX honors an absolute `XDG_CACHE_HOME`; otherwise uses `$HOME/.cache`
/// (Linux/BSD/Android) or `$HOME/Library/Caches` (macOS). Windows uses
/// `%LOCALAPPDATA%`, falling back to `%USERPROFILE%\\AppData\\Local`. Relative
/// XDG values are ignored. The directory is not created or checked.
///
/// POSIX учитывает абсолютный `XDG_CACHE_HOME`; иначе использует
/// `$HOME/.cache` (Linux/BSD/Android) или `$HOME/Library/Caches` (macOS).
/// Windows использует `%LOCALAPPDATA%` с запасным
/// `%USERPROFILE%\\AppData\\Local`. Относительные значения XDG игнорируются.
/// Каталог не создаётся и не проверяется.
[[nodiscard]] Result<PathString> CacheDirectory() noexcept;

/// Resolve the system temporary directory path (no creation, may keep slash).
/// Определить путь системного временного каталога (без создания, может со слэшем).
///
/// POSIX uses non-empty `TMPDIR`, otherwise `/tmp`. Windows calls
/// `GetTempPathA`, which normally returns a trailing backslash. The returned
/// string is passed through unchanged and is not checked for existence.
///
/// POSIX использует непустой `TMPDIR`, иначе `/tmp`. Windows вызывает
/// `GetTempPathA`, обычно возвращающий завершающий обратный слэш. Строка
/// возвращается без изменений и не проверяется на существование.
[[nodiscard]] Result<PathString> TempDirectory() noexcept;

/// Resolve the absolute path of the running executable.
/// Определить абсолютный путь запущенного исполняемого файла.
///
/// Linux/Android read `/proc/self/exe`. macOS uses `_NSGetExecutablePath`.
/// FreeBSD/DragonFly use `sysctl(KERN_PROC_PATHNAME)`; other BSDs try the
/// `/proc/curproc/file` link and return `NotSupported` if unavailable. Windows
/// uses `GetModuleFileNameA(nullptr, ...)`. Returns `Overflow` if the path does
/// not fit in `PathString`.
///
/// Linux/Android читают `/proc/self/exe`. macOS использует `_NSGetExecutablePath`.
/// FreeBSD/DragonFly — `sysctl(KERN_PROC_PATHNAME)`; остальные BSD пробуют
/// ссылку `/proc/curproc/file` и возвращают `NotSupported`, если её нет.
/// Windows использует `GetModuleFileNameA(nullptr, ...)`. Возвращает `Overflow`,
/// если путь не помещается в `PathString`.
[[nodiscard]] Result<PathString> ExecutablePath() noexcept;

/// Resolve the process current working directory.
/// Определить текущий рабочий каталог процесса.
///
/// POSIX calls `getcwd` directly into a fixed `PathString`; `ERANGE` maps to
/// `Overflow`. Windows calls `GetCurrentDirectoryA`. Returns a mapped native
/// error if the kernel rejects the query (for example after directory removal).
///
/// POSIX вызывает `getcwd` прямо в фиксированный `PathString`; `ERANGE`
/// отображается в `Overflow`. Windows вызывает `GetCurrentDirectoryA`. При
/// отказе ядра (например, после удаления каталога) возвращается ошибка.
[[nodiscard]] Result<PathString> CurrentDirectory() noexcept;

/// Collect a best-effort snapshot of all system information fields.
/// Собрать сводный снимок всех полей информации о системе.
///
/// Calls the individual query functions and copies successful results; fields
/// whose queries fail stay at their default empty/zero values. This function
/// never fails and performs no dynamic allocation. It may issue several
/// syscalls, so cache the result if used on a hot path.
///
/// Вызывает индивидуальные функции запросов и копирует успешные результаты;
/// поля с неудачными запросами остаются пустыми/нулевыми. Функция не может
/// завершиться ошибкой и не выделяет динамическую память. Она выполняет
/// несколько системных вызовов, поэтому кэшируйте результат на горячем пути.
[[nodiscard]] SystemInfo QuerySystemInfo() noexcept;

} // namespace os
} // namespace ftl
