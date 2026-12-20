// FTL OS abstraction test: system info, environment, and process handling.
// Тест абстракции ОС FTL: информация о системе, окружение и работа с процессами.

#include "os/environment.hpp"
#include "os/process.hpp"
#include "os/system.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#if !defined(_WIN32)
#include <dirent.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#endif

namespace {

using namespace ftl::os;
using ftl::Size;
using ftl::Uint64;

int gChecks = 0;

#define CHECK(condition)                                                        \
    do {                                                                        \
        ++gChecks;                                                              \
        if (!(condition)) {                                                     \
            std::fprintf(stderr, "CHECK failed %s:%d: %s\n", __FILE__, __LINE__, \
                         #condition);                                           \
            std::abort();                                                       \
        }                                                                       \
    } while (false)

/// True when a positive integer is a power of two.
/// Истина, когда положительное целое число является степенью двойки.
bool IsPowerOfTwo(Size value) noexcept {
    return value != 0 && (value & (value - 1)) == 0;
}

// ---------------------------------------------------------------------------
// Fixed-capacity string tests / Тесты строк фиксированной ёмкости
// ---------------------------------------------------------------------------
void TestFixedStrings() {
    static_assert(OsString::Capacity() == 1024, "OsString capacity");
    static_assert(OsString::MaxLength() == 1023, "OsString max length");
    static_assert(PathString::Capacity() == 4096, "PathString capacity");

    OsString empty;
    CHECK(empty.Empty());
    CHECK(empty.Length() == 0);
    CHECK(std::strcmp(empty.c_str(), "") == 0);
    CHECK(empty == "");
    CHECK("" == empty);

    OsString text;
    CHECK(text.Assign("hello") == Error::None);
    CHECK(text.Length() == 5);
    CHECK(!text.Empty());
    CHECK(text == "hello");
    CHECK("hello" == text);
    CHECK(text != "world");
    CHECK(text.Append(" world") == Error::None);
    CHECK(text.Length() == 11);
    CHECK(text == "hello world");
    CHECK(text.Append("") == Error::None);
    CHECK(text.Append(nullptr) == Error::InvalidArgument);
    CHECK(text == "hello world");

    // Self-append is allowed and must measure length before writing.
    // Самодописывание допустимо и обязано измерить длину до записи.
    OsString alias;
    CHECK(alias.Assign("abc") == Error::None);
    CHECK(alias.Append(alias.Data()) == Error::None);
    CHECK(alias == "abcabc");

    // Copy/move preserve contents; moved-from strings become empty.
    // Копирование/перемещение сохраняют данные; источник после перемещения пуст.
    OsString copied = alias;
    CHECK(copied == alias);
    OsString moved = static_cast<OsString&&>(copied);
    CHECK(moved == "abcabc");
    CHECK(copied.Empty());
    OsString assigned;
    CHECK(assigned.Assign("old") == Error::None);
    assigned = moved;
    CHECK(assigned == "abcabc");
    OsString moveAssigned;
    moveAssigned = static_cast<OsString&&>(assigned);
    CHECK(moveAssigned == "abcabc");
    CHECK(assigned.Empty());

    // Error paths leave no partial or non-terminated state.
    // Ошибочные пути не оставляют частичное или незавершённое состояние.
    OsString failed;
    CHECK(failed.Assign("valid") == Error::None);
    CHECK(failed.Assign(nullptr) == Error::InvalidArgument);
    CHECK(failed.Empty());
    CHECK(std::strcmp(failed.Data(), "") == 0);
    CHECK(failed.Assign(nullptr, 0) == Error::InvalidArgument);
    CHECK(failed.Empty());
    CHECK(failed.AppendChar('x') == Error::None);
    CHECK(failed == "x");
    CHECK(failed.AppendChar('\0') == Error::None);
    CHECK(failed.Length() == 2);
    CHECK(failed.AppendChar('y') == Error::None);
    CHECK(failed.Length() == 3);

    char large[OsString::MaxLength() + 2];
    for (Size i = 0; i < OsString::MaxLength(); ++i) {
        large[i] = 'x';
    }
    large[OsString::MaxLength()] = '\0';
    large[OsString::MaxLength() + 1] = '\0';

    OsString full;
    CHECK(full.Assign(large) == Error::None);
    CHECK(full.Length() == OsString::MaxLength());
    CHECK(full.AppendChar('y') == Error::Overflow);
    CHECK(full.Length() == OsString::MaxLength());
    CHECK(full.Append("y") == Error::Overflow);
    CHECK(full.Length() == OsString::MaxLength());
    CHECK(full.Append(nullptr) == Error::InvalidArgument);
    CHECK(full.Length() == OsString::MaxLength());

    large[OsString::MaxLength()] = 'y';
    CHECK(full.Assign(large) == Error::Overflow);
    CHECK(full.Empty());
    CHECK(std::strcmp(full.c_str(), "") == 0);

    // SetLength validates bounds and always restores NUL termination.
    // SetLength проверяет границы и всегда восстанавливает завершающий NUL.
    OsString manual;
    manual.MutableData()[0] = 'o';
    manual.MutableData()[1] = 'k';
    manual.MutableData()[2] = '\0';
    CHECK(manual.SetLength(2) == Error::None);
    CHECK(manual == "ok");
    CHECK(manual.SetLength(OsString::Capacity()) == Error::Overflow);
    CHECK(manual.Empty());
    CHECK(manual.SetLength(OsString::MaxLength()) == Error::None);
    CHECK(manual.Length() == OsString::MaxLength());

    // Exact-length assignment with embedded NUL is length-authoritative.
    // Присваивание точной длины со встроенным NUL опирается на Length().
    const char embedded[3] = {'a', '\0', 'b'};
    OsString binary;
    CHECK(binary.Assign(embedded, 3) == Error::None);
    CHECK(binary.Length() == 3);
    CHECK(binary.Data()[0] == 'a');
    CHECK(binary.Data()[1] == '\0');
    CHECK(binary.Data()[2] == 'b');
    CHECK(binary.Data()[3] == '\0');
    CHECK(binary.Append(embedded, 0) == Error::None);
    CHECK(binary.Append(nullptr, 1) == Error::InvalidArgument);
}

// ---------------------------------------------------------------------------
// System information tests / Тесты информации о системе
// ---------------------------------------------------------------------------
void TestSystemInfo() {
    CHECK(CpuCount() >= 1);

    const Size cacheLine = CacheLineSize();
    CHECK(cacheLine == 0 || (cacheLine >= 16 && IsPowerOfTwo(cacheLine)));

    const Size pageSize = PageSize();
    CHECK(pageSize >= 512);
    CHECK(IsPowerOfTwo(pageSize));

    Result<OsString> host = Hostname();
    CHECK(host.error == Error::None);
    CHECK(!host.value.Empty());

    Result<OsString> osName = OsName();
    CHECK(osName.error == Error::None);
    CHECK(!osName.value.Empty());

    Result<OsString> osVersion = OsVersion();
    CHECK(osVersion.error == Error::None);
    CHECK(!osVersion.value.Empty());

    Result<Uint64> uptimeNs = UptimeNanoseconds();
    CHECK(uptimeNs.error == Error::None);
    CHECK(uptimeNs.value > 0);
    Result<Uint64> uptimeMs = UptimeMilliseconds();
    CHECK(uptimeMs.error == Error::None);
    CHECK(uptimeMs.value > 0);
    CHECK(uptimeMs.value <= uptimeNs.value / 1000000u + 1000u);

    Result<MemoryInfo> memory = GetMemoryInfo();
    CHECK(memory.error == Error::None);
    CHECK(memory.value.totalBytes > 0);
    CHECK(memory.value.availableBytes <= memory.value.totalBytes);
    CHECK(memory.value.freeBytes <= memory.value.totalBytes);

    Result<OsString> userName = UserName();
    CHECK(userName.error == Error::None);
    CHECK(!userName.value.Empty());

    Result<UserInfo> user = CurrentUser();
    CHECK(user.error == Error::None);
    CHECK(!user.value.userName.Empty());
    CHECK(!user.value.homeDirectory.Empty());

    Result<PathString> home = HomeDirectory();
    CHECK(home.error == Error::None);
    CHECK(!home.value.Empty());
    Result<PathString> config = ConfigDirectory();
    CHECK(config.error == Error::None);
    CHECK(!config.value.Empty());
    Result<PathString> cache = CacheDirectory();
    CHECK(cache.error == Error::None);
    CHECK(!cache.value.Empty());
    Result<PathString> temp = TempDirectory();
    CHECK(temp.error == Error::None);
    CHECK(!temp.value.Empty());
    Result<PathString> executable = ExecutablePath();
    CHECK(executable.error == Error::None);
    CHECK(!executable.value.Empty());
    Result<PathString> cwd = CurrentDirectory();
    CHECK(cwd.error == Error::None);
    CHECK(!cwd.value.Empty());
#if !defined(_WIN32)
    CHECK(home.value.Data()[0] == '/');
    CHECK(config.value.Data()[0] == '/');
    CHECK(cache.value.Data()[0] == '/');
    CHECK(temp.value.Data()[0] == '/');
    CHECK(executable.value.Data()[0] == '/');
    CHECK(cwd.value.Data()[0] == '/');
#endif

    const SystemInfo info = QuerySystemInfo();
    CHECK(info.cpuCount >= 1);
    CHECK(info.pageSize > 0);
    CHECK(IsPowerOfTwo(info.pageSize));
    CHECK(!info.hostname.Empty());
    CHECK(!info.osName.Empty());
    CHECK(!info.osVersion.Empty());
    CHECK(info.memory.totalBytes > 0);
    CHECK(info.uptimeNanoseconds > 0);
    CHECK(info.uptimeMilliseconds > 0);
}

// ---------------------------------------------------------------------------
// Environment tests / Тесты окружения
// ---------------------------------------------------------------------------
struct EnvScanContext {
    const char* expected = nullptr;
    bool found = false;
    bool allValid = true;
    int count = 0;
};

void ScanEnvEntry(const char* entry, void* user) noexcept {
    EnvScanContext* context = static_cast<EnvScanContext*>(user);
    ++context->count;
    if (entry == nullptr || entry[0] == '\0' || entry[0] == '=') {
        context->allValid = false;
        return;
    }
    bool hasEquals = false;
    for (const char* cursor = entry; *cursor != '\0'; ++cursor) {
        if (*cursor == '=') {
            hasEquals = true;
            break;
        }
    }
    if (!hasEquals) {
        context->allValid = false;
        return;
    }
    if (context->expected != nullptr && std::strcmp(entry, context->expected) == 0) {
        context->found = true;
    }
}

void TestEnvironment() {
    CHECK(ValidateEnvName(nullptr) == Error::InvalidArgument);
    CHECK(ValidateEnvName("") == Error::InvalidArgument);
    CHECK(ValidateEnvName("A=B") == Error::InvalidArgument);
    CHECK(ValidateEnvName("=") == Error::InvalidArgument);
    CHECK(ValidateEnvName("A") == Error::None);
    CHECK(ValidateEnvName("_FTL_1") == Error::None);
    CHECK(IsValidEnvName("PATH"));
    CHECK(!IsValidEnvName(nullptr));
    CHECK(!IsValidEnvName(""));

    const char* const name = "FTL_OS_TEST_ENV_V1";
    CHECK(UnsetEnv(name) == Error::None);
    CHECK(!HasEnv(name));
    CHECK(!HasEnv(nullptr));
    CHECK(!HasEnv("A=B"));

    char small[8];
    for (Size i = 0; i < sizeof(small); ++i) {
        small[i] = 'z';
    }
    Size length = 123;
    CHECK(GetEnv(name, small, sizeof(small), &length) == Error::NotFound);
    CHECK(length == 0);
    CHECK(small[0] == '\0');

    Result<OsString> missing = GetEnv(name);
    CHECK(missing.error == Error::NotFound);
    CHECK(missing.value.Empty());

    char invalidBuffer[4] = {'a', 'b', 'c', '\0'};
    CHECK(GetEnv(nullptr, invalidBuffer, sizeof(invalidBuffer)) == Error::InvalidArgument);
    CHECK(invalidBuffer[0] == '\0');
    CHECK(GetEnv("", invalidBuffer, sizeof(invalidBuffer)) == Error::InvalidArgument);
    CHECK(GetEnv("A=B", invalidBuffer, sizeof(invalidBuffer)) == Error::InvalidArgument);
    CHECK(GetEnv(name, nullptr, 4) == Error::InvalidArgument);
    CHECK(GetEnv(name, invalidBuffer, 0) == Error::InvalidArgument);

    CHECK(SetEnv(nullptr, "x") == Error::InvalidArgument);
    CHECK(SetEnv("", "x") == Error::InvalidArgument);
    CHECK(SetEnv("A=B", "x") == Error::InvalidArgument);
    CHECK(SetEnv(name, nullptr) == Error::InvalidArgument);
    CHECK(SetEnv(name, "value") == Error::None);
    CHECK(HasEnv(name));

    // Overflow reports the required length and leaves an empty buffer.
    // Переполнение сообщает требуемую длину и оставляет пустой буфер.
    const char* const longValue = "hello-world-long";
    CHECK(SetEnv(name, longValue) == Error::None);
    length = 999;
    CHECK(GetEnv(name, small, sizeof(small), &length) == Error::Overflow);
    CHECK(length == std::strlen(longValue));
    CHECK(small[0] == '\0');

    char medium[64];
    length = 0;
    CHECK(GetEnv(name, medium, sizeof(medium), &length) == Error::None);
    CHECK(length == std::strlen(longValue));
    CHECK(std::strcmp(medium, longValue) == 0);

    OsString fixed;
    Size fixedLength = 0;
    CHECK(GetEnv(name, fixed, &fixedLength) == Error::None);
    CHECK(fixedLength == std::strlen(longValue));
    CHECK(fixed == longValue);

    Result<OsString> convenience = GetEnv(name);
    CHECK(convenience.error == Error::None);
    CHECK(convenience.value == longValue);

#if !defined(_WIN32)
    // POSIX preserves empty values as existing variables.
    // POSIX сохраняет пустое значение как существующую переменную.
    CHECK(SetEnv(name, "") == Error::None);
    CHECK(HasEnv(name));
    char emptyBuffer[4] = {'x', 'x', 'x', '\0'};
    Size emptyLength = 42;
    CHECK(GetEnv(name, emptyBuffer, sizeof(emptyBuffer), &emptyLength) == Error::None);
    CHECK(emptyLength == 0);
    CHECK(emptyBuffer[0] == '\0');
#endif

    // Enumeration callback finds the exact "NAME=VALUE" entry.
    // Callback перечисления находит точную запись "NAME=VALUE".
    CHECK(SetEnv(name, "value") == Error::None);
    char expected[128];
    const int written = std::snprintf(expected, sizeof(expected), "%s=%s", name, "value");
    CHECK(written > 0);
    CHECK(static_cast<Size>(written) < sizeof(expected));
    EnvScanContext scan;
    scan.expected = expected;
    CHECK(ForEachEnv(&ScanEnvEntry, &scan) == Error::None);
    CHECK(scan.count > 0);
    CHECK(scan.allValid);
    CHECK(scan.found);
    CHECK(ForEachEnv(nullptr, &scan) == Error::InvalidArgument);

    // Very long values overflow OsString but fit PathString.
    // Очень длинные значения переполняют OsString, но помещаются в PathString.
    char longText[1501];
    for (Size i = 0; i < 1500; ++i) {
        longText[i] = 'x';
    }
    longText[1500] = '\0';
    const char* const longName = "FTL_OS_TEST_LONG_ENV_V1";
    CHECK(SetEnv(longName, longText) == Error::None);
    OsString overflowString;
    Size overflowLength = 0;
    CHECK(GetEnv(longName, overflowString, &overflowLength) == Error::Overflow);
    CHECK(overflowLength == 1500);
    CHECK(overflowString.Empty());
    Result<OsString> overflowResult = GetEnv(longName);
    CHECK(overflowResult.error == Error::Overflow);
    PathString largePath;
    Size largeLength = 0;
    CHECK(GetEnv(longName, largePath, &largeLength) == Error::None);
    CHECK(largeLength == 1500);
    CHECK(largePath.Length() == 1500);
    CHECK(UnsetEnv(longName) == Error::None);
    CHECK(!HasEnv(longName));
    CHECK(GetEnv(longName, medium, sizeof(medium)) == Error::NotFound);

    CHECK(UnsetEnv(name) == Error::None);
    CHECK(UnsetEnv(name) == Error::None);
    CHECK(!HasEnv(name));
    CHECK(UnsetEnv(nullptr) == Error::InvalidArgument);
    CHECK(UnsetEnv("") == Error::InvalidArgument);
    CHECK(UnsetEnv("A=B") == Error::InvalidArgument);
}

// ---------------------------------------------------------------------------
// Process identity tests / Тесты идентификации процессов
// ---------------------------------------------------------------------------
void TestProcessIdentity() {
    const ProcessId currentPid = CurrentProcessId();
    CHECK(currentPid != kInvalidProcessId);
    const ProcessId parentPid = ParentProcessId();
    CHECK(parentPid != kInvalidProcessId);
    CHECK(ProcessExists(currentPid));
    CHECK(!ProcessExists(kInvalidProcessId));
    CHECK(!ProcessExists(static_cast<ProcessId>(-1)));

    Process current = Process::Current();
    CHECK(current.IsValid());
    CHECK(static_cast<bool>(current));
    CHECK(current.Id() == currentPid);
    CHECK(current.IsRunning());
    CHECK(current.Wait().error == Error::InvalidArgument);
    CHECK(current.TryWait().error == Error::InvalidArgument);
    CHECK(current.Kill() == Error::InvalidArgument);
    CHECK(current.Terminate() == Error::InvalidArgument);
    current.Close();
    CHECK(!current.IsValid());
    CHECK(current.Id() == kInvalidProcessId);
    CHECK(ProcessExists(currentPid));

    Process invalid;
    CHECK(!invalid.IsValid());
    CHECK(invalid.Id() == kInvalidProcessId);
    CHECK(invalid.Wait().error == Error::Closed);
    CHECK(invalid.TryWait().error == Error::Closed);
    CHECK(invalid.Kill() == Error::Closed);
    CHECK(invalid.Terminate() == Error::Closed);
    CHECK(!invalid.IsRunning());
    char tiny[4];
    CHECK(invalid.ReadStdout(tiny, sizeof(tiny)).error == Error::Closed);
    CHECK(invalid.ReadStderr(tiny, sizeof(tiny)).error == Error::Closed);
    invalid.Close();
    invalid.Close();
    CHECK(!invalid.IsValid());
}

// ---------------------------------------------------------------------------
// POSIX process spawning/capture tests / Тесты запуска и захвата процессов POSIX
// ---------------------------------------------------------------------------
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__) && (defined(__unix__) || defined(__APPLE__))

int CountOpenFds() noexcept {
    DIR* directory = ::opendir("/proc/self/fd");
    if (directory == nullptr) {
        return -1;
    }
    int count = 0;
    for (;;) {
        struct dirent* item = ::readdir(directory);
        if (item == nullptr) {
            break;
        }
        if (std::strcmp(item->d_name, ".") != 0 && std::strcmp(item->d_name, "..") != 0) {
            ++count;
        }
    }
    (void)::closedir(directory);
    return count;
}

void TestProcessSpawnAndCapture() {
    // /bin/true exits 0 with no output.
    // /bin/true завершается с кодом 0 без вывода.
    char stdoutBuffer[256];
    char stderrBuffer[256];
    Result<RunCaptureResult> trueCapture =
        RunCapture("/bin/true", nullptr, stdoutBuffer, sizeof(stdoutBuffer),
                   stderrBuffer, sizeof(stderrBuffer));
    CHECK(trueCapture.error == Error::None);
    CHECK(trueCapture.value.status.state == ProcessState::Exited);
    CHECK(trueCapture.value.status.exitCode == 0);
    CHECK(trueCapture.value.status.IsSuccess());
    CHECK(trueCapture.value.stdoutLength == 0);
    CHECK(trueCapture.value.stderrLength == 0);
    CHECK(!trueCapture.value.stdoutTruncated);
    CHECK(!trueCapture.value.stderrTruncated);

    // Capture both streams and decode a nonzero exit code.
    // Захват обоих потоков и расшифровка ненулевого кода возврата.
    const char* const shellArgv[] = {
        "/bin/sh", "-c",
        "printf 'hello'; printf 'err' >&2; exit 7", nullptr};
    Result<RunCaptureResult> shellCapture =
        RunCapture("/bin/sh", shellArgv, stdoutBuffer, sizeof(stdoutBuffer),
                   stderrBuffer, sizeof(stderrBuffer));
    CHECK(shellCapture.error == Error::None);
    CHECK(shellCapture.value.status.state == ProcessState::Exited);
    CHECK(shellCapture.value.status.exitCode == 7);
    CHECK(!shellCapture.value.status.IsSuccess());
    CHECK(shellCapture.value.stdoutLength == 5);
    CHECK(std::memcmp(stdoutBuffer, "hello", 5) == 0);
    CHECK(shellCapture.value.stderrLength == 3);
    CHECK(std::memcmp(stderrBuffer, "err", 3) == 0);

    // Buffer overflow is drained and flagged rather than blocking the child.
    // Переполнение буфера вычитывается и помечается, не блокируя потомка.
    char truncatedBuffer[4];
    const char* const tenBytesArgv[] = {"/bin/sh", "-c", "printf 'abcdefghij'", nullptr};
    Result<RunCaptureResult> truncated =
        RunCapture("/bin/sh", tenBytesArgv, truncatedBuffer, sizeof(truncatedBuffer),
                   nullptr, 0);
    CHECK(truncated.error == Error::None);
    CHECK(truncated.value.status.IsSuccess());
    CHECK(truncated.value.stdoutLength == 4);
    CHECK(std::memcmp(truncatedBuffer, "abcd", 4) == 0);
    CHECK(truncated.value.stdoutTruncated);
    CHECK(truncated.value.stderrLength == 0);
    CHECK(!truncated.value.stderrTruncated);

    // Zero-capacity buffers discard output but set the truncation flag.
    // Буферы нулевой ёмкости отбрасывают вывод, но выставляют флаг усечения.
    const char* const discardArgv[] = {"/bin/sh", "-c", "printf 'discard'", nullptr};
    Result<RunCaptureResult> discarded =
        RunCapture("/bin/sh", discardArgv, nullptr, 0, nullptr, 0);
    CHECK(discarded.error == Error::None);
    CHECK(discarded.value.status.IsSuccess());
    CHECK(discarded.value.stdoutLength == 0);
    CHECK(discarded.value.stdoutTruncated);
    CHECK(discarded.value.stderrLength == 0);

    // Invalid RunCapture arguments and missing executable.
    // Некорректные аргументы RunCapture и отсутствующий исполняемый файл.
    CHECK(RunCapture(nullptr, nullptr, stdoutBuffer, sizeof(stdoutBuffer),
                     stderrBuffer, sizeof(stderrBuffer)).error == Error::InvalidArgument);
    CHECK(RunCapture("", nullptr, stdoutBuffer, sizeof(stdoutBuffer),
                     stderrBuffer, sizeof(stderrBuffer)).error == Error::InvalidArgument);
    CHECK(RunCapture("/bin/true", nullptr, nullptr, 8,
                     stderrBuffer, sizeof(stderrBuffer)).error == Error::InvalidArgument);
    CHECK(RunCapture("/bin/true", nullptr, stdoutBuffer, sizeof(stdoutBuffer),
                     nullptr, 8).error == Error::InvalidArgument);
    CHECK(RunCapture("/nonexistent/ftl_no_such_binary_987654", nullptr,
                     stdoutBuffer, sizeof(stdoutBuffer),
                     stderrBuffer, sizeof(stderrBuffer)).error == Error::NotFound);

    // Spawn options validation.
    // Проверка параметров Spawn.
    SpawnOptions badOptions;
    CHECK(Spawn(badOptions).error == Error::InvalidArgument);
    badOptions.executable = "";
    CHECK(Spawn(badOptions).error == Error::InvalidArgument);
    badOptions.executable = "/bin/true";
    badOptions.workingDirectory = "";
    CHECK(Spawn(badOptions).error == Error::InvalidArgument);
    badOptions.workingDirectory = nullptr;
    badOptions.stdoutMode = static_cast<StdioMode>(99);
    CHECK(Spawn(badOptions).error == Error::InvalidArgument);
    badOptions.stdoutMode = StdioMode::Inherit;
    const char* const malformedEnv[] = {"NO_EQUALS", nullptr};
    badOptions.envp = malformedEnv;
    CHECK(Spawn(badOptions).error == Error::InvalidArgument);
    const char* const emptyNameEnv[] = {"=bad", nullptr};
    badOptions.envp = emptyNameEnv;
    CHECK(Spawn(badOptions).error == Error::InvalidArgument);
    badOptions.envp = nullptr;
    badOptions.workingDirectory = "/nonexistent/ftl_no_such_dir_987654";
    CHECK(Spawn(badOptions).error == Error::NotFound);
    badOptions.workingDirectory = nullptr;
    badOptions.executable = "/nonexistent/ftl_no_such_binary_987654";
    CHECK(Spawn(badOptions).error == Error::NotFound);

    // Pipe mode: wait first for tiny output, then read buffered stdout/stderr.
    // Режим Pipe: ждём при малом выводе, затем читаем буферизованные stdout/stderr.
    SpawnOptions pipeOptions;
    pipeOptions.executable = "/bin/sh";
    const char* const pipeArgv[] = {
        "/bin/sh", "-c", "printf 'out'; printf 'err' >&2; exit 3", nullptr};
    pipeOptions.argv = pipeArgv;
    pipeOptions.stdoutMode = StdioMode::Pipe;
    pipeOptions.stderrMode = StdioMode::Pipe;
    Result<Process> pipeProcess = Spawn(pipeOptions);
    CHECK(pipeProcess.error == Error::None);
    CHECK(pipeProcess.value.IsValid());
    CHECK(pipeProcess.value.Id() != kInvalidProcessId);
    Result<ProcessStatus> pipeStatus = pipeProcess.value.Wait();
    CHECK(pipeStatus.error == Error::None);
    CHECK(pipeStatus.value.state == ProcessState::Exited);
    CHECK(pipeStatus.value.exitCode == 3);

    char readBuffer[64];
    Result<Size> stdoutRead = pipeProcess.value.ReadStdout(readBuffer, sizeof(readBuffer));
    CHECK(stdoutRead.error == Error::None);
    CHECK(stdoutRead.value == 3);
    CHECK(std::memcmp(readBuffer, "out", 3) == 0);
    Result<Size> stdoutEof = pipeProcess.value.ReadStdout(readBuffer, sizeof(readBuffer));
    CHECK(stdoutEof.error == Error::None);
    CHECK(stdoutEof.value == 0);
    Result<Size> stderrRead = pipeProcess.value.ReadStderr(readBuffer, sizeof(readBuffer));
    CHECK(stderrRead.error == Error::None);
    CHECK(stderrRead.value == 3);
    CHECK(std::memcmp(readBuffer, "err", 3) == 0);
    Result<Size> stderrEof = pipeProcess.value.ReadStderr(readBuffer, sizeof(readBuffer));
    CHECK(stderrEof.error == Error::None);
    CHECK(stderrEof.value == 0);

    CHECK(pipeProcess.value.ReadStdout(nullptr, 4).error == Error::InvalidArgument);
    CHECK(pipeProcess.value.ReadStdout(readBuffer, 0).error == Error::InvalidArgument);
    CHECK(pipeProcess.value.ReadStderr(nullptr, 4).error == Error::InvalidArgument);
    CHECK(pipeProcess.value.ReadStderr(readBuffer, 0).error == Error::InvalidArgument);

    // Cached status is returned by repeated wait calls.
    // Повторный вызов ожидания возвращает кэшированный статус.
    Result<ProcessStatus> cachedStatus = pipeProcess.value.Wait();
    CHECK(cachedStatus.error == Error::None);
    CHECK(cachedStatus.value.exitCode == 3);
    Result<ProcessStatus> cachedTry = pipeProcess.value.TryWait();
    CHECK(cachedTry.error == Error::None);
    CHECK(cachedTry.value.exitCode == 3);
    pipeProcess.value.Close();
    CHECK(!pipeProcess.value.IsValid());
    CHECK(pipeProcess.value.ReadStdout(readBuffer, sizeof(readBuffer)).error == Error::Closed);
    CHECK(pipeProcess.value.Wait().error == Error::Closed);
    pipeProcess.value.Close();

    // Null stdio and inherited streams.
    // Нулевые stdio и унаследованные потоки.
    SpawnOptions nullOptions;
    nullOptions.executable = "/bin/sh";
    const char* const nullArgv[] = {"/bin/sh", "-c", "printf 'ignored'; exit 0", nullptr};
    nullOptions.argv = nullArgv;
    nullOptions.stdoutMode = StdioMode::Null;
    nullOptions.stderrMode = StdioMode::Null;
    Result<Process> nullProcess = Spawn(nullOptions);
    CHECK(nullProcess.error == Error::None);
    Result<ProcessStatus> nullStatus = nullProcess.value.Wait();
    CHECK(nullStatus.error == Error::None);
    CHECK(nullStatus.value.IsSuccess());
    CHECK(nullProcess.value.ReadStdout(readBuffer, sizeof(readBuffer)).error ==
          Error::InvalidArgument);
    nullProcess.value.Close();

    SpawnOptions trueOptions;
    trueOptions.executable = "/bin/true";
    Result<Process> staticSpawn = Process::Spawn(trueOptions);
    CHECK(staticSpawn.error == Error::None);
    CHECK(staticSpawn.value.Wait().value.IsSuccess());
    CHECK(staticSpawn.value.ReadStderr(readBuffer, sizeof(readBuffer)).error ==
          Error::InvalidArgument);
    staticSpawn.value.Close();

    // Working directory and explicit replacement environment.
    // Рабочий каталог и явное заменяющее окружение.
    SpawnOptions cwdOptions;
    cwdOptions.executable = "/bin/sh";
    const char* const cwdArgv[] = {"/bin/sh", "-c", "pwd", nullptr};
    cwdOptions.argv = cwdArgv;
    cwdOptions.workingDirectory = "/";
    Result<RunCaptureResult> cwdCapture =
        RunCapture(cwdOptions, stdoutBuffer, sizeof(stdoutBuffer),
                   stderrBuffer, sizeof(stderrBuffer));
    CHECK(cwdCapture.error == Error::None);
    CHECK(cwdCapture.value.status.IsSuccess());
    CHECK(cwdCapture.value.stdoutLength >= 2);
    CHECK(stdoutBuffer[0] == '/');
    CHECK(stdoutBuffer[cwdCapture.value.stdoutLength - 1] == '\n');

    SpawnOptions envOptions;
    envOptions.executable = "/bin/sh";
    const char* const envArgv[] = {
        "/bin/sh", "-c", "printf '%s' \"$FTL_OS_CUSTOM_ENV\"", nullptr};
    envOptions.argv = envArgv;
    const char* const explicitEnv[] = {
        "FTL_OS_CUSTOM_ENV=custom", "PATH=/bin:/usr/bin", nullptr};
    envOptions.envp = explicitEnv;
    Result<RunCaptureResult> envCapture =
        RunCapture(envOptions, stdoutBuffer, sizeof(stdoutBuffer),
                   stderrBuffer, sizeof(stderrBuffer));
    CHECK(envCapture.error == Error::None);
    CHECK(envCapture.value.status.IsSuccess());
    CHECK(envCapture.value.stdoutLength == 6);
    CHECK(std::memcmp(stdoutBuffer, "custom", 6) == 0);

    // Parent environment inheritance and unset propagation through child.
    // Наследование окружения родителя и передача удаления переменной потомку.
    const char* const inheritedArgv[] = {
        "/bin/sh", "-c", "printf '%s' \"$FTL_OS_TEST_CHILD_ENV\"", nullptr};
    CHECK(SetEnv("FTL_OS_TEST_CHILD_ENV", "inherited") == Error::None);
    Result<RunCaptureResult> inherited =
        RunCapture("/bin/sh", inheritedArgv, stdoutBuffer, sizeof(stdoutBuffer),
                   stderrBuffer, sizeof(stderrBuffer));
    CHECK(inherited.error == Error::None);
    CHECK(inherited.value.status.IsSuccess());
    CHECK(inherited.value.stdoutLength == 9);
    CHECK(std::memcmp(stdoutBuffer, "inherited", 9) == 0);
    CHECK(UnsetEnv("FTL_OS_TEST_CHILD_ENV") == Error::None);
    Result<RunCaptureResult> absent =
        RunCapture("/bin/sh", inheritedArgv, stdoutBuffer, sizeof(stdoutBuffer),
                   stderrBuffer, sizeof(stderrBuffer));
    CHECK(absent.error == Error::None);
    CHECK(absent.value.status.IsSuccess());
    CHECK(absent.value.stdoutLength == 0);

    // Choose a real sleep binary for deterministic signal tests.
    // Выбираем реальный sleep для детерминированных тестов сигналов.
    const char* sleepExecutable = "/bin/sleep";
    if (::access(sleepExecutable, X_OK) != 0) {
        sleepExecutable = "/usr/bin/sleep";
    }
    if (::access(sleepExecutable, X_OK) == 0) {
        const char* const sleepArgv[] = {sleepExecutable, "10", nullptr};
        SpawnOptions sleepOptions;
        sleepOptions.executable = sleepExecutable;
        sleepOptions.argv = sleepArgv;

        Result<Process> sleepProcess = Spawn(sleepOptions);
        CHECK(sleepProcess.error == Error::None);
        const ProcessId sleepId = sleepProcess.value.Id();
        CHECK(sleepId != kInvalidProcessId);
        CHECK(ProcessExists(sleepId));
        CHECK(sleepProcess.value.IsRunning());
        Result<ProcessStatus> runningStatus = sleepProcess.value.TryWait();
        CHECK(runningStatus.error == Error::None);
        CHECK(runningStatus.value.IsRunning());
        CHECK(sleepProcess.value.Kill() == Error::None);
        Result<ProcessStatus> killed = sleepProcess.value.Wait();
        CHECK(killed.error == Error::None);
        CHECK(killed.value.state == ProcessState::Signaled);
        CHECK(killed.value.signal == SIGKILL);
        CHECK(!ProcessExists(sleepId));
        CHECK(sleepProcess.value.Kill() == Error::None);
        sleepProcess.value.Close();

        Result<Process> termProcess = Spawn(sleepOptions);
        CHECK(termProcess.error == Error::None);
        const ProcessId termId = termProcess.value.Id();
        CHECK(ProcessExists(termId));
        CHECK(termProcess.value.Terminate() == Error::None);
        Result<ProcessStatus> terminated = termProcess.value.Wait();
        CHECK(terminated.error == Error::None);
        CHECK(terminated.value.state == ProcessState::Signaled);
        CHECK(terminated.value.signal == SIGTERM);
        CHECK(!ProcessExists(termId));
        termProcess.value.Close();

        // Destructor kills and reaps a live child.
        // Деструктор убивает и реапит живого потомка.
        ProcessId scopedId = kInvalidProcessId;
        {
            Result<Process> scoped = Spawn(sleepOptions);
            CHECK(scoped.error == Error::None);
            scopedId = scoped.value.Id();
            CHECK(scopedId != kInvalidProcessId);
            CHECK(ProcessExists(scopedId));
        }
        CHECK(!ProcessExists(scopedId));

        // Move construction/assignment, invalidation, and reuse after close.
        // Перемещение, инвалидация и переиспользование после закрытия.
        Result<Process> movable = Spawn(sleepOptions);
        CHECK(movable.error == Error::None);
        const ProcessId movedId = movable.value.Id();
        Process holder = static_cast<Process&&>(movable.value);
        CHECK(!movable.value.IsValid());
        CHECK(movable.value.Id() == kInvalidProcessId);
        CHECK(movable.value.Wait().error == Error::Closed);
        CHECK(holder.IsValid());
        CHECK(holder.Id() == movedId);
        CHECK(ProcessExists(movedId));

        Result<Process> replacement = Spawn(trueOptions);
        CHECK(replacement.error == Error::None);
        const ProcessId replacementId = replacement.value.Id();
        holder = static_cast<Process&&>(replacement.value);
        CHECK(!replacement.value.IsValid());
        CHECK(holder.IsValid());
        CHECK(holder.Id() == replacementId);
        CHECK(!ProcessExists(movedId));
        Result<ProcessStatus> replacementStatus = holder.Wait();
        CHECK(replacementStatus.error == Error::None);
        CHECK(replacementStatus.value.IsSuccess());
        holder.Close();
        CHECK(!holder.IsValid());
        holder.Close();

        Result<Process> reused = Spawn(trueOptions);
        CHECK(reused.error == Error::None);
        holder = static_cast<Process&&>(reused.value);
        CHECK(holder.IsValid());
        CHECK(holder.Wait().error == Error::None);
        holder.Close();
    }

    // TryWait polling until termination, then Wait returns cached result.
    // Опрос TryWait до завершения, затем Wait возвращает кэшированный результат.
    SpawnOptions exitOptions;
    exitOptions.executable = "/bin/sh";
    const char* const exitArgv[] = {"/bin/sh", "-c", "exit 5", nullptr};
    exitOptions.argv = exitArgv;
    Result<Process> exitProcess = Spawn(exitOptions);
    CHECK(exitProcess.error == Error::None);
    ProcessStatus finalStatus;
    for (int attempt = 0; attempt < 2000; ++attempt) {
        Result<ProcessStatus> polled = exitProcess.value.TryWait();
        CHECK(polled.error == Error::None);
        if (polled.value.state != ProcessState::Running) {
            finalStatus = polled.value;
            break;
        }
        struct timespec delay {};
        delay.tv_nsec = 1000000L;
        (void)::nanosleep(&delay, nullptr);
    }
    CHECK(finalStatus.state == ProcessState::Exited);
    CHECK(finalStatus.exitCode == 5);
    Result<ProcessStatus> exitCached = exitProcess.value.Wait();
    CHECK(exitCached.error == Error::None);
    CHECK(exitCached.value.state == ProcessState::Exited);
    CHECK(exitCached.value.exitCode == 5);
    exitProcess.value.Close();

    // Timeout force-kills and reaps the child, only if sleep is available.
    // Таймаут принудительно убивает и реапит потомка (если доступен sleep).
    if (::access("/bin/sh", X_OK) == 0) {
        const char* const timeoutArgv[] = {"/bin/sh", "-c", "exec sleep 5", nullptr};
        struct timespec start {};
        struct timespec finish {};
        (void)::clock_gettime(CLOCK_MONOTONIC, &start);
        Result<RunCaptureResult> timedOut =
            RunCapture("/bin/sh", timeoutArgv, nullptr, 0, nullptr, 0, 50);
        (void)::clock_gettime(CLOCK_MONOTONIC, &finish);
        CHECK(timedOut.error == Error::TimedOut);
        CHECK(finish.tv_sec - start.tv_sec <= 2);
    }

    // Descriptor hygiene: repeated capture/spawn leaves no leaked fds.
    // Гигиена дескрипторов: повторный захват/запуск не оставляет утечек fd.
#if defined(__linux__)
    const int baselineFds = CountOpenFds();
    CHECK(baselineFds >= 0);
    const char* const leakArgv[] = {
        "/bin/sh", "-c", "printf 'x'; printf 'y' >&2; exit 0", nullptr};
    for (int iteration = 0; iteration < 16; ++iteration) {
        Result<RunCaptureResult> captured =
            RunCapture("/bin/sh", leakArgv, stdoutBuffer, sizeof(stdoutBuffer),
                       stderrBuffer, sizeof(stderrBuffer));
        CHECK(captured.error == Error::None);
        CHECK(captured.value.status.IsSuccess());
        Result<Process> direct = Spawn(pipeOptions);
        CHECK(direct.error == Error::None);
        CHECK(direct.value.Wait().error == Error::None);
        direct.value.Close();
    }
    CHECK(CountOpenFds() == baselineFds);
#endif
}

#endif // POSIX process tests

} // namespace

int main() {
    TestFixedStrings();
    TestSystemInfo();
    TestEnvironment();
    TestProcessIdentity();
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__) && (defined(__unix__) || defined(__APPLE__))
    TestProcessSpawnAndCapture();
#endif
    std::printf("OsProcessTest: %d checks passed\n", gChecks);
    return 0;
}
