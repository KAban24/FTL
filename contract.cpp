// FTL Safety Contract Engine implementation.
// Реализация движка контрактов безопасности FTL.
//
// No STL/CRT headers and no standard-library symbols: compiler builtins plus a
// direct Linux x86_64 write syscall, with a small POSIX fallback elsewhere.
// Без STL/CRT-заголовков и символов стандартной библиотеки: встроенные
// функции компилятора и прямой системный вызов write в Linux x86_64, с
// небольшим POSIX-запасным вариантом.

#include "contract.hpp"
#include "containment.hpp"
#include "forensics.hpp"

namespace ftl::sf::contract {
namespace {

inline bool HasFragment(const char* text, const char* fragment) noexcept {
    if (text == nullptr || fragment == nullptr) {
        return false;
    }
    if (fragment[0] == '\0') {
        return true;
    }
    for (const char* start = text; *start != '\0'; ++start) {
        const char* left = start;
        const char* right = fragment;
        while (*left != '\0' && *right != '\0' && *left == *right) {
            ++left;
            ++right;
        }
        if (*right == '\0') {
            return true;
        }
    }
    return false;
}

inline containment::BugKind MapBugKind(ContractKind kind,
                                       const char* code) noexcept {
    if (HasFragment(code, "DOUBLE") || HasFragment(code, "UNKNOWN") ||
        HasFragment(code, "INVALID")) {
        return containment::BugKind::Lifetime;
    }
    if (HasFragment(code, "CANARY") || HasFragment(code, "CORRUPT")) {
        return containment::BugKind::Corruption;
    }
    switch (kind) {
        case ContractKind::Bounds:
            return containment::BugKind::Bounds;
        case ContractKind::Overflow:
            return containment::BugKind::Overflow;
        case ContractKind::Null:
            return containment::BugKind::Null;
        case ContractKind::Alignment:
            return containment::BugKind::Alignment;
        case ContractKind::Aliasing:
            return containment::BugKind::Aliasing;
        case ContractKind::Numeric:
            return containment::BugKind::Numeric;
        case ContractKind::Lifetime:
            return containment::BugKind::Lifetime;
        case ContractKind::Threading:
            return containment::BugKind::Threading;
        case ContractKind::Invariant:
            return containment::BugKind::Corruption;
        case ContractKind::Precondition:
        case ContractKind::Postcondition:
        case ContractKind::Custom:
            if (HasFragment(code, "OVERFLOW")) {
                return containment::BugKind::Overflow;
            }
            if (HasFragment(code, "BOUNDS")) {
                return containment::BugKind::Bounds;
            }
            if (HasFragment(code, "ALIAS") || HasFragment(code, "OVERLAP")) {
                return containment::BugKind::Aliasing;
            }
            if (HasFragment(code, "NULL") || HasFragment(code, "ALLOC")) {
                return containment::BugKind::Null;
            }
            return containment::BugKind::Custom;
    }
    return containment::BugKind::Custom;
}

// Sink/rate hooks guarded by a tiny atomic spin lock touched only by hook
// configuration and on the cold failure path; successful checks never lock.
// Приёмник/фильтр под маленьким атомарным spinlock: только настройка хуков и
// холодный путь ошибки; успешные проверки замок не трогают.
ContractSink gContractSink = nullptr;
void* gContractSinkUser = nullptr;
ContractRateHook gContractRateHook = nullptr;
void* gContractRateUser = nullptr;
unsigned int gContractHookLock = 0;

inline void LockContractHooks() noexcept {
    while (__atomic_exchange_n(&gContractHookLock, 1u, __ATOMIC_ACQUIRE) != 0u) {
        while (__atomic_load_n(&gContractHookLock, __ATOMIC_RELAXED) != 0u) {
        }
    }
}

inline void UnlockContractHooks() noexcept {
    __atomic_store_n(&gContractHookLock, 0u, __ATOMIC_RELEASE);
}

struct HookSnapshot {
    ContractSink sink;
    void* sinkUser;
    ContractRateHook rateHook;
    void* rateUser;
};

inline HookSnapshot SnapshotHooks() noexcept {
    LockContractHooks();
    HookSnapshot snapshot{gContractSink, gContractSinkUser, gContractRateHook,
                          gContractRateUser};
    UnlockContractHooks();
    return snapshot;
}

struct BufferWriter {
    char* data;
    usize capacity;
    usize length;
};

inline void AppendChar(BufferWriter& writer, char value) noexcept {
    if (writer.length + 1 < writer.capacity) {
        writer.data[writer.length] = value;
        ++writer.length;
    }
}

inline void AppendText(BufferWriter& writer, const char* text) noexcept {
    if (text == nullptr) {
        return;
    }
    while (*text != '\0' && writer.length + 1 < writer.capacity) {
        writer.data[writer.length] = *text;
        ++writer.length;
        ++text;
    }
}

inline void AppendUnsigned(BufferWriter& writer,
                           unsigned long long value) noexcept {
    char digits[24];
    int count = 0;
    do {
        digits[count] = static_cast<char>('0' + (value % 10ull));
        ++count;
        value /= 10ull;
    } while (value != 0ull && count < 24);
    while (count > 0) {
        --count;
        AppendChar(writer, digits[count]);
    }
}

inline void AppendInt(BufferWriter& writer, int value) noexcept {
    if (value < 0) {
        AppendChar(writer, '-');
        const long long widened = static_cast<long long>(value);
        AppendUnsigned(writer, static_cast<unsigned long long>(-widened));
    } else {
        AppendUnsigned(writer, static_cast<unsigned long long>(value));
    }
}

inline void AppendContractCode(BufferWriter& writer,
                               const char* code) noexcept {
    if (code == nullptr || code[0] == '\0') {
        AppendText(writer, "[FTL-CONT-00]");
        return;
    }
    const bool alreadyPrefixed =
        code[0] == 'F' && code[1] == 'T' && code[2] == 'L' && code[3] == '-';
    AppendChar(writer, '[');
    if (!alreadyPrefixed) {
        AppendText(writer, "FTL-");
    }
    AppendText(writer, code);
    AppendChar(writer, ']');
}

usize FormatFailure(const Failure& failure, char* buffer,
                    usize capacity) noexcept {
    BufferWriter writer{buffer, capacity, 0};
    AppendText(writer, failure.file != nullptr ? failure.file : "<unknown>");
    AppendChar(writer, ':');
    AppendInt(writer, failure.line);
    AppendChar(writer, ':');
    AppendInt(writer, failure.column);
    AppendText(writer, ": error: ");
    AppendContractCode(writer, failure.code);
    AppendChar(writer, ' ');
    AppendText(writer, "EN: ");
    AppendText(writer, failure.en);
    AppendText(writer, " | RU: ");
    AppendText(writer, failure.ru);
    AppendText(writer, " | expr: ");
    AppendText(writer, failure.expression);
    AppendText(writer, " | FIX: EN: ");
    AppendText(writer, failure.fixEn);
    AppendText(writer, " | RU: ");
    AppendText(writer, failure.fixRu);
    if constexpr (::ftl::sf::kVerboseContractDiagnostics) {
        AppendText(writer,
                   " | DEBUG: EN: fail-fast trap enabled (Debug build); fix the "
                   "contract before rebuilding. | RU: включена остановка "
                   "(Debug build); исправь контракт до пересборки.");
    }
    AppendChar(writer, '\n');
    if (writer.capacity > 0) {
        writer.data[writer.length] = '\0';
    }
    return writer.length;
}

// Default stderr write: raw SYS_write on Linux x86_64 (rax=1, rdi=2), POSIX
// fallback elsewhere. No allocation/CRT on Linux x86_64.
// Запись в stderr: сырой SYS_write в Linux x86_64, POSIX-запасной вариант.
void WriteStderrRaw(const char* data, usize length) noexcept {
#if defined(__linux__) && defined(__x86_64__)
    while (length > 0) {
        long result = 0;
        __asm__ volatile("syscall"
                         : "=a"(result)
                         : "a"(1L), "D"(2), "S"(data), "d"(length)
                         : "rcx", "r11", "memory");
        if (result == -4) {
            continue;
        }
        if (result <= 0) {
            break;
        }
        const usize written = static_cast<usize>(result);
        data += written;
        length -= written;
    }
#elif defined(__unix__) || defined(__APPLE__)
    extern "C" long write(int fileDescriptor, const void* buffer,
                          __SIZE_TYPE__ count);
    while (length > 0) {
        const long result =
            write(2, data, static_cast<__SIZE_TYPE__>(length));
        if (result == -4) {
            continue;
        }
        if (result <= 0) {
            break;
        }
        const usize written = static_cast<usize>(result);
        data += written;
        length -= written;
    }
#else
    (void)data;
    (void)length;
#endif
}

} // namespace

void SetContractSink(ContractSink sink, void* user) noexcept {
    LockContractHooks();
    gContractSink = sink;
    gContractSinkUser = user;
    UnlockContractHooks();
}

ContractSink GetContractSink(void** user) noexcept {
    const HookSnapshot snapshot = SnapshotHooks();
    if (user != nullptr) {
        *user = snapshot.sinkUser;
    }
    return snapshot.sink;
}

void SetContractRateHook(ContractRateHook hook, void* user) noexcept {
    LockContractHooks();
    gContractRateHook = hook;
    gContractRateUser = user;
    UnlockContractHooks();
}

ContractRateHook GetContractRateHook(void** user) noexcept {
    const HookSnapshot snapshot = SnapshotHooks();
    if (user != nullptr) {
        *user = snapshot.rateUser;
    }
    return snapshot.rateHook;
}

void ResetContractHooks() noexcept {
    LockContractHooks();
    gContractSink = nullptr;
    gContractSinkUser = nullptr;
    gContractRateHook = nullptr;
    gContractRateUser = nullptr;
    UnlockContractHooks();
}

void LogFailure(const Failure& failure) noexcept {
    if constexpr (!::ftl::sf::kContractLogging) {
        return;
    }
    const HookSnapshot snapshot = SnapshotHooks();
    forensics::RecordContractFailure(
        failure.file, failure.line, failure.code,
        static_cast<int>(failure.kind), failure.heavy);
    const containment::Decision decision = containment::OnFailure(
        MapBugKind(failure.kind, failure.code), failure.heavy, failure.file,
        failure.line, failure.code);
    if (snapshot.rateHook != nullptr &&
        !snapshot.rateHook(snapshot.rateUser)) {
        return;
    }
    if (!decision.log) {
        return;
    }
    char buffer[kContractMessageCapacity];
    const usize length =
        FormatFailure(failure, buffer, kContractMessageCapacity);
    if (snapshot.sink != nullptr) {
        snapshot.sink(buffer, length, snapshot.sinkUser);
    } else {
        WriteStderrRaw(buffer, length);
    }
}

void HandleFailure(const Failure& failure) noexcept {
    if constexpr (::ftl::sf::kFailFast) {
#ifndef NDEBUG
        if (forensics::AuditMode()) {
            (void)SoftFailure(failure);
            return;
        }
#endif
        FatalFailure(failure);
    } else {
        LogFailure(failure);
    }
}

[[noreturn]] void FatalFailure(const Failure& failure) noexcept {
    LogFailure(failure);
    ::ftl::Trap();
}

bool SoftFailure(const Failure& failure) noexcept {
    LogFailure(failure);
    return false;
}

} // namespace ftl::sf::contract
