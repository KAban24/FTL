#if !defined(_WIN32) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE 1
#endif

#include "os/dynamic_library.hpp"
#include "os/error.hpp"
#include "os/pipe.hpp"
#include "os/terminal.hpp"
#include "os/virtual_memory.hpp"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <thread>
#include <utility>

#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#include <process.h>
#else
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {

using namespace ftl::os;
using ftl::Size;
using ftl::Uint32;
using ftl::Uint64;
using ftl::Uint8;
using ftl::UintPtr;

std::atomic<int> gChecks{0};

#define CHECK(condition)                                                        \
    do {                                                                        \
        gChecks.fetch_add(1, std::memory_order_relaxed);                        \
        if (!(condition)) {                                                     \
            std::fprintf(stderr, "CHECK failed %s:%d: %s\n", __FILE__, __LINE__, \
                         #condition);                                           \
            std::abort();                                                       \
        }                                                                       \
    } while (false)

void TestDynamicLibrary() {
    DynamicLibrary empty;
    CHECK(!empty.IsOpen());
    CHECK(!static_cast<bool>(empty));
    CHECK(empty.LastError() == Error::None);
    CHECK(empty.Close() == Error::None);

    void* rawSymbol = reinterpret_cast<void*>(static_cast<UintPtr>(1));
    CHECK(empty.FindSymbol("any_symbol", &rawSymbol) == Error::Closed);
    CHECK(rawSymbol == nullptr);
    CHECK(empty.FindSymbol<void*>("any_symbol", nullptr) ==
          Error::InvalidArgument);
    CHECK(empty.Open("") == Error::InvalidArgument);
    CHECK(!empty.IsOpen());
    CHECK(empty.LastError() == Error::InvalidArgument);

#if defined(__EMSCRIPTEN__)
    CHECK(empty.Open(nullptr) == Error::NotSupported);
    CHECK(!empty.IsOpen());
    CHECK(empty.LastError() == Error::NotSupported);
    Result<DynamicLibrary> unsupportedSelf = DynamicLibrary::Load(nullptr);
    CHECK(unsupportedSelf.HasError());
    CHECK(unsupportedSelf.error == Error::NotSupported);
    CHECK(unsupportedSelf.Get() == nullptr);
    CHECK(!unsupportedSelf.value.IsOpen());
    CHECK(unsupportedSelf.value.LastError() == Error::NotSupported);
#else
#if defined(_WIN32)
    const char* missingPath = "C:\\ftl_os_missing_library_9381.dll";
#else
    const char* missingPath = "/nonexistent/ftl_os_missing_library_9381.so";
#endif
    CHECK(empty.Open(missingPath) == Error::NotFound);
    CHECK(!empty.IsOpen());
    CHECK(empty.LastError() == Error::NotFound);

    Result<DynamicLibrary> failed = DynamicLibrary::Load(missingPath);
    CHECK(failed.HasError());
    CHECK(failed.error == Error::NotFound);
    CHECK(failed.Get() == nullptr);
    CHECK(!failed.value.IsOpen());
    CHECK(failed.value.LastError() == Error::NotFound);

    Result<DynamicLibrary> loaded = DynamicLibrary::Load(nullptr);
    CHECK(!loaded.HasError());
    CHECK(loaded.Get() != nullptr);
    CHECK(loaded.value.IsOpen());
    CHECK(loaded.value.LastError() == Error::None);
    CHECK(loaded.value.Close() == Error::None);
    CHECK(loaded.value.Close() == Error::None);
    CHECK(!loaded.value.IsOpen());

    CHECK(empty.Open(nullptr) == Error::None);
    CHECK(empty.IsOpen());
    CHECK(static_cast<bool>(empty));
    CHECK(empty.LastError() == Error::None);

    void* symbol = nullptr;
    CHECK(empty.FindSymbol("", &symbol) == Error::InvalidArgument);
    CHECK(symbol == nullptr);
    CHECK(empty.FindSymbol(nullptr, &symbol) == Error::InvalidArgument);
    CHECK(symbol == nullptr);
    CHECK(empty.FindSymbol<void*>("getpid", nullptr) ==
          Error::InvalidArgument);

#if !defined(_WIN32)
    using GetPidFn = pid_t (*)();
    GetPidFn getPid = nullptr;
    Error lookupError = empty.FindSymbol<GetPidFn>("getpid", &getPid);
    if (lookupError != Error::None) {
#if defined(__linux__) || defined(__ANDROID__)
        const char* fallbackLibraries[] = {"libc.so.6", nullptr};
#elif defined(__APPLE__)
        const char* fallbackLibraries[] = {"/usr/lib/libSystem.B.dylib",
                                           nullptr};
#elif defined(__FreeBSD__)
        const char* fallbackLibraries[] = {"libc.so.7", nullptr};
#else
        const char* fallbackLibraries[] = {"libc.so", nullptr};
#endif
        for (const char* libraryPath : fallbackLibraries) {
            if (libraryPath == nullptr) {
                break;
            }
            if (empty.Open(libraryPath) == Error::None) {
                getPid = nullptr;
                lookupError =
                    empty.FindSymbol<GetPidFn>("getpid", &getPid);
                if (lookupError == Error::None) {
                    break;
                }
            } else {
                lookupError = empty.LastError();
            }
        }
    }
    if (lookupError == Error::None) {
        CHECK(getPid != nullptr);
        CHECK(getPid() == ::getpid());
        Result<GetPidFn> resolved = empty.FindSymbol<GetPidFn>("getpid");
        CHECK(!resolved.HasError());
        CHECK(resolved.Get() != nullptr);
        CHECK(resolved.value != nullptr);
        CHECK(resolved.value() == ::getpid());
        CHECK(empty.LastError() == Error::None);

        GetPidFn missing = nullptr;
        CHECK(empty.FindSymbol<GetPidFn>(
                  "ftl_os_missing_symbol_9f3a", &missing) == Error::NotFound);
        CHECK(missing == nullptr);
        CHECK(empty.LastError() == Error::NotFound);

        Result<GetPidFn> missingResult =
            empty.FindSymbol<GetPidFn>("ftl_os_missing_symbol_9f3a");
        CHECK(missingResult.HasError());
        CHECK(missingResult.error == Error::NotFound);
        CHECK(missingResult.Get() == nullptr);
        CHECK(missingResult.value == nullptr);
    } else {
        std::printf(
            "OsSystemIOTest: DynamicLibrary getpid lookup skipped (%s)\n",
            ErrorName(lookupError));
        CHECK(lookupError == Error::NotFound ||
              lookupError == Error::NotSupported);
        if (!empty.IsOpen()) {
            CHECK(empty.Open(nullptr) == Error::None);
        }
        GetPidFn missing = nullptr;
        const Error missingError = empty.FindSymbol<GetPidFn>(
            "ftl_os_missing_symbol_9f3a", &missing);
        CHECK(missingError == Error::NotFound ||
              missingError == Error::NotSupported);
        CHECK(missing == nullptr);
    }
#else
    void* missingSymbol = nullptr;
    const Error missingError =
        empty.FindSymbol("ftl_os_missing_symbol_9f3a", &missingSymbol);
    CHECK(missingError == Error::NotFound);
    CHECK(missingSymbol == nullptr);
#endif

    DynamicLibrary moved(std::move(empty));
    CHECK(!empty.IsOpen());
    CHECK(moved.IsOpen());
    CHECK(empty.Close() == Error::None);
    CHECK(empty.FindSymbol<void*>("getpid", &symbol) == Error::Closed);
    CHECK(symbol == nullptr);

    DynamicLibrary assigned;
    assigned = std::move(moved);
    CHECK(!moved.IsOpen());
    CHECK(assigned.IsOpen());
    CHECK(assigned.Close() == Error::None);
    CHECK(!assigned.IsOpen());
    CHECK(assigned.Close() == Error::None);
    CHECK(assigned.LastError() == Error::None);
    CHECK(assigned.FindSymbol<void*>("getpid", &symbol) == Error::Closed);
#endif
}

void TestPipeBasicsAndEof() {
    Pipe empty;
    CHECK(!empty.IsValid());
    CHECK(!empty.IsReadOpen());
    CHECK(!empty.IsWriteOpen());
    CHECK(!static_cast<bool>(empty));
    CHECK(empty.LastError() == Error::None);

    Uint8 byte = 0;
    Size count = 123;
    CHECK(empty.ReadSome(&byte, 1, &count) == Error::Closed);
    CHECK(count == 0);
    CHECK(empty.WriteSome(&byte, 1, &count) == Error::Closed);
    CHECK(count == 0);
    CHECK(empty.Read(&byte, 1, &count) == Error::Closed);
    CHECK(count == 0);
    CHECK(empty.Write(&byte, 1, &count) == Error::Closed);
    CHECK(count == 0);
    CHECK(empty.CloseRead() == Error::None);
    CHECK(empty.CloseWrite() == Error::None);
    CHECK(empty.Close() == Error::None);
    CHECK(empty.LastError() == Error::None);

    Result<Pipe> badFlags = Pipe::Create(static_cast<PipeFlags>(0x80u));
    CHECK(badFlags.HasError());
    CHECK(badFlags.error == Error::InvalidArgument);
    CHECK(badFlags.Get() == nullptr);
    CHECK(!badFlags.value.IsValid());
    CHECK(badFlags.value.LastError() == Error::InvalidArgument);

    Pipe openBad;
    CHECK(openBad.Open(static_cast<PipeFlags>(0x80u)) ==
          Error::InvalidArgument);
    CHECK(!openBad.IsValid());
    CHECK(openBad.LastError() == Error::InvalidArgument);

#if defined(__EMSCRIPTEN__)
    Result<Pipe> unsupported = Pipe::Create();
    CHECK(unsupported.HasError());
    CHECK(unsupported.error == Error::NotSupported);
    CHECK(unsupported.Get() == nullptr);
    CHECK(!unsupported.value.IsValid());
    CHECK(unsupported.value.LastError() == Error::NotSupported);
#else
    Result<Pipe> created = Pipe::Create();
    CHECK(!created.HasError());
    CHECK(created.Get() != nullptr);
    Pipe& pipe = created.value;
    CHECK(pipe.IsValid());
    CHECK(pipe.IsReadOpen());
    CHECK(pipe.IsWriteOpen());
    CHECK(static_cast<bool>(pipe));
    CHECK(pipe.LastError() == Error::None);

    CHECK(pipe.ReadSome(nullptr, 4, &count) == Error::InvalidArgument);
    CHECK(pipe.WriteSome(nullptr, 4, &count) == Error::InvalidArgument);
    CHECK(pipe.ReadSome(nullptr, 0, &count) == Error::None);
    CHECK(count == 0);
    CHECK(pipe.WriteSome(nullptr, 0, &count) == Error::None);
    CHECK(count == 0);
    CHECK(pipe.ReadSome(&byte, 0, nullptr) == Error::None);
    CHECK(pipe.WriteSome(&byte, 0, nullptr) == Error::None);

    const Uint8 payload[] = {0x00, 0x01, 0xFF, 0x7F, 0x80, 0x41};
    CHECK(pipe.Write(payload, sizeof(payload), &count) == Error::None);
    CHECK(count == sizeof(payload));
    Uint8 buffer[16] = {};
    CHECK(pipe.ReadSome(buffer, sizeof(buffer), &count) == Error::None);
    CHECK(count == sizeof(payload));
    CHECK(std::memcmp(buffer, payload, sizeof(payload)) == 0);

    CHECK(pipe.Write(payload, 3, &count) == Error::None);
    CHECK(count == 3);
    CHECK(pipe.CloseWrite() == Error::None);
    CHECK(!pipe.IsWriteOpen());
    CHECK(pipe.IsReadOpen());
    CHECK(pipe.CloseWrite() == Error::None);
    CHECK(pipe.WriteSome(payload, 1, &count) == Error::Closed);
    CHECK(count == 0);
    CHECK(pipe.Write(payload, 1, nullptr) == Error::Closed);

    Uint8 fillBuffer[8] = {};
    CHECK(pipe.Read(fillBuffer, sizeof(fillBuffer), &count) == Error::None);
    CHECK(count == 3);
    CHECK(std::memcmp(fillBuffer, payload, 3) == 0);
    CHECK(pipe.ReadSome(fillBuffer, sizeof(fillBuffer), &count) ==
          Error::None);
    CHECK(count == 0);
    CHECK(pipe.Read(fillBuffer, sizeof(fillBuffer), &count) == Error::None);
    CHECK(count == 0);

    CHECK(pipe.CloseRead() == Error::None);
    CHECK(!pipe.IsReadOpen());
    CHECK(!pipe.IsValid());
    CHECK(pipe.ReadSome(fillBuffer, 1, &count) == Error::Closed);
    CHECK(pipe.CloseRead() == Error::None);
    CHECK(pipe.Close() == Error::None);

    // Opening a new pipe on an object owning an old one closes the old ends.
    CHECK(pipe.Open(PipeFlags::CloseOnExec) == Error::None);
    CHECK(pipe.IsValid());
    CHECK(pipe.Open(PipeFlags::None) == Error::None);
    CHECK(pipe.IsValid());
    CHECK(pipe.Close() == Error::None);
#endif
}

void TestPipeBrokenPipe() {
#if defined(__EMSCRIPTEN__)
    Pipe unsupported;
    CHECK(unsupported.Open(PipeFlags::None) == Error::NotSupported);
    CHECK(!unsupported.IsValid());
    CHECK(unsupported.LastError() == Error::NotSupported);
#else
    Pipe broken;
    CHECK(broken.Open(PipeFlags::None) == Error::None);
    CHECK(broken.CloseRead() == Error::None);
    CHECK(!broken.IsReadOpen());
    CHECK(broken.IsWriteOpen());
    Uint8 value = 7;
    Size written = 99;
    CHECK(broken.WriteSome(&value, 1, &written) == Error::BrokenPipe);
    CHECK(written == 0);
    CHECK(broken.LastError() == Error::BrokenPipe);
    CHECK(broken.Write(&value, 1, &written) == Error::BrokenPipe);
    CHECK(written == 0);
    CHECK(broken.WriteAll(&value, 1, &written) == Error::BrokenPipe);
    CHECK(written == 0);
    CHECK(broken.Close() == Error::None);
    CHECK(!broken.IsValid());

    Pipe nonBlockingBroken;
    CHECK(nonBlockingBroken.Open(PipeFlags::NonBlocking) == Error::None);
    CHECK(nonBlockingBroken.CloseRead() == Error::None);
    CHECK(nonBlockingBroken.WriteSome(&value, 1, &written) ==
          Error::BrokenPipe);
    CHECK(nonBlockingBroken.Close() == Error::None);
#endif
}

void TestPipeSigpipeBlocked() {
#if defined(_WIN32) || defined(__EMSCRIPTEN__)
    return;
#else
    // Child 1: SIGPIPE was already blocked (but not pending) before the call.
    // WriteSome/Write on a broken pipe must drain the newly generated pending
    // SIGPIPE so unblocking it cannot terminate the process.
    const pid_t firstChild = ::fork();
    CHECK(firstChild >= 0);
    if (firstChild == 0) {
        sigset_t set;
        sigemptyset(&set);
        sigaddset(&set, SIGPIPE);
        if (::pthread_sigmask(SIG_BLOCK, &set, nullptr) != 0) {
            ::_exit(10);
        }
        sigset_t pending;
        if (::sigpending(&pending) != 0 ||
            ::sigismember(&pending, SIGPIPE) != 0) {
            ::_exit(11);
        }
        Pipe childPipe;
        if (childPipe.Open(PipeFlags::None) != Error::None) {
            ::_exit(12);
        }
        if (childPipe.CloseRead() != Error::None) {
            ::_exit(13);
        }
        Uint8 byte = 1;
        Size written = 99;
        if (childPipe.WriteSome(&byte, 1, &written) != Error::BrokenPipe ||
            written != 0) {
            ::_exit(14);
        }
        written = 99;
        if (childPipe.Write(&byte, 1, &written) != Error::BrokenPipe ||
            written != 0) {
            ::_exit(15);
        }
        if (::pthread_sigmask(SIG_UNBLOCK, &set, nullptr) != 0) {
            ::_exit(16);
        }
        if (::sigpending(&pending) != 0 ||
            ::sigismember(&pending, SIGPIPE) != 0) {
            ::_exit(17);
        }
        if (childPipe.Close() != Error::None) {
            ::_exit(18);
        }
        ::_exit(0);
    }
    int status = 0;
    CHECK(::waitpid(firstChild, &status, 0) == firstChild);
    CHECK(WIFEXITED(status));
    CHECK(WEXITSTATUS(status) == 0);

    // Child 2: SIGPIPE was blocked and pending before the call. That signal
    // belongs to the caller and must survive WriteSome on a broken pipe.
    const pid_t secondChild = ::fork();
    CHECK(secondChild >= 0);
    if (secondChild == 0) {
        sigset_t set;
        sigemptyset(&set);
        sigaddset(&set, SIGPIPE);
        if (::pthread_sigmask(SIG_BLOCK, &set, nullptr) != 0) {
            ::_exit(20);
        }
        if (::raise(SIGPIPE) != 0) {
            ::_exit(21);
        }
        sigset_t pending;
        if (::sigpending(&pending) != 0 ||
            ::sigismember(&pending, SIGPIPE) != 1) {
            ::_exit(22);
        }
        Pipe childPipe;
        if (childPipe.Open(PipeFlags::None) != Error::None) {
            ::_exit(23);
        }
        if (childPipe.CloseRead() != Error::None) {
            ::_exit(24);
        }
        Uint8 byte = 2;
        Size written = 99;
        if (childPipe.WriteSome(&byte, 1, &written) != Error::BrokenPipe ||
            written != 0) {
            ::_exit(25);
        }
        if (::sigpending(&pending) != 0 ||
            ::sigismember(&pending, SIGPIPE) != 1) {
            ::_exit(26);
        }
        int received = 0;
        if (::sigwait(&set, &received) != 0 || received != SIGPIPE) {
            ::_exit(27);
        }
        if (::sigpending(&pending) != 0 ||
            ::sigismember(&pending, SIGPIPE) != 0) {
            ::_exit(28);
        }
        if (::pthread_sigmask(SIG_UNBLOCK, &set, nullptr) != 0) {
            ::_exit(29);
        }
        if (childPipe.Close() != Error::None) {
            ::_exit(30);
        }
        ::_exit(0);
    }
    status = 0;
    CHECK(::waitpid(secondChild, &status, 0) == secondChild);
    CHECK(WIFEXITED(status));
    CHECK(WEXITSTATUS(status) == 0);
#endif
}

void TestPipeMoves() {
#if defined(__EMSCRIPTEN__)
    Pipe unsupported;
    CHECK(unsupported.Open(PipeFlags::None) == Error::NotSupported);
    CHECK(!unsupported.IsValid());
#else
    Pipe source;
    CHECK(source.Open(PipeFlags::None) == Error::None);
    const Uint8 marker = 0x42;
    Size count = 0;
    CHECK(source.Write(&marker, 1, &count) == Error::None);
    CHECK(count == 1);

    Pipe moved(std::move(source));
    CHECK(!source.IsValid());
    CHECK(!source.IsReadOpen());
    CHECK(!source.IsWriteOpen());
    Uint8 byte = 0;
    CHECK(source.ReadSome(&byte, 1, &count) == Error::Closed);
    CHECK(source.WriteSome(&byte, 1, &count) == Error::Closed);
    CHECK(source.Close() == Error::None);
    CHECK(source.CloseRead() == Error::None);
    CHECK(source.CloseWrite() == Error::None);

    CHECK(moved.IsValid());
    CHECK(moved.IsReadOpen());
    CHECK(moved.IsWriteOpen());
    Uint8 readBack = 0;
    CHECK(moved.ReadSome(&readBack, 1, &count) == Error::None);
    CHECK(count == 1);
    CHECK(readBack == marker);

    Pipe target;
    CHECK(target.Open(PipeFlags::None) == Error::None);
    const Uint8 discarded = 0x11;
    CHECK(target.Write(&discarded, 1, &count) == Error::None);
    target = std::move(moved);
    CHECK(!moved.IsValid());
    CHECK(moved.Close() == Error::None);
    CHECK(target.IsValid());
    CHECK(target.LastError() == Error::None);
    CHECK(target.Close() == Error::None);
    CHECK(target.Close() == Error::None);
    CHECK(!target.IsValid());
#endif
}

void TestPipeNonBlocking() {
#if defined(__EMSCRIPTEN__)
    Result<Pipe> unsupported = Pipe::Create(PipeFlags::NonBlocking);
    CHECK(unsupported.HasError());
    CHECK(unsupported.error == Error::NotSupported);
    CHECK(!unsupported.value.IsValid());
#elif defined(_WIN32)
    Pipe winPipe;
    const Error openError = winPipe.Open(PipeFlags::NonBlocking);
    CHECK(openError == Error::NotSupported);
    CHECK(!winPipe.IsValid());
#else
    Pipe pipe;
    CHECK(pipe.Open(PipeFlags::NonBlocking | PipeFlags::CloseOnExec) ==
          Error::None);
    CHECK(pipe.IsValid());

    Uint8 buffer[64] = {};
    Size count = 123;
    CHECK(pipe.ReadSome(buffer, sizeof(buffer), &count) == Error::WouldBlock);
    CHECK(count == 0);
    CHECK(pipe.LastError() == Error::WouldBlock);

    const Uint8 message[10] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
    CHECK(pipe.WriteSome(message, sizeof(message), &count) == Error::None);
    CHECK(count == sizeof(message));

    Uint8 chunk[4] = {};
    CHECK(pipe.ReadSome(chunk, sizeof(chunk), &count) == Error::None);
    CHECK(count == 4);
    CHECK(std::memcmp(chunk, message, 4) == 0);
    CHECK(pipe.ReadSome(chunk, sizeof(chunk), &count) == Error::None);
    CHECK(count == 4);
    CHECK(std::memcmp(chunk, message + 4, 4) == 0);
    CHECK(pipe.ReadSome(chunk, sizeof(chunk), &count) == Error::None);
    CHECK(count == 2);
    CHECK(std::memcmp(chunk, message + 8, 2) == 0);
    CHECK(pipe.ReadSome(chunk, sizeof(chunk), &count) == Error::WouldBlock);
    CHECK(count == 0);

    // Non-blocking Read reports partial progress together with WouldBlock.
    CHECK(pipe.Write(message, 3, &count) == Error::None);
    CHECK(count == 3);
    Uint8 partial[10] = {};
    CHECK(pipe.Read(partial, sizeof(partial), &count) == Error::WouldBlock);
    CHECK(count == 3);
    CHECK(std::memcmp(partial, message, 3) == 0);

    CHECK(pipe.CloseWrite() == Error::None);
    CHECK(pipe.Read(partial, sizeof(partial), &count) == Error::None);
    CHECK(count == 0);
    CHECK(pipe.Close() == Error::None);

    // Large binary stream through a bounded non-blocking pipe: exercises
    // partial writes, partial reads, and WouldBlock without threads.
    constexpr Size kTotal = 512 * 1024;
    static Uint8 source[kTotal];
    static Uint8 sink[kTotal];
    for (Size i = 0; i < kTotal; ++i) {
        source[i] = static_cast<Uint8>(
            (static_cast<Uint32>(i) * 37u + 11u) & 0xFFu);
    }
    Pipe stream;
    CHECK(stream.Open(PipeFlags::NonBlocking) == Error::None);
    bool sawWouldBlock = false;
    bool sawPartial = false;
    Size sent = 0;
    Size received = 0;
    int guard = 0;
    while (received < kTotal && guard < 1000000) {
        if (sent < kTotal) {
            Size wrote = 0;
            const Error error =
                stream.WriteSome(source + sent, kTotal - sent, &wrote);
            if (error == Error::None) {
                CHECK(wrote > 0);
                if (wrote < kTotal - sent) {
                    sawPartial = true;
                }
                sent += wrote;
            } else {
                CHECK(error == Error::WouldBlock);
                CHECK(wrote == 0);
                sawWouldBlock = true;
            }
        }
        for (;;) {
            Size got = 0;
            const Error error =
                stream.ReadSome(sink + received, kTotal - received, &got);
            if (error == Error::None) {
                CHECK(got > 0);
                received += got;
                if (received == kTotal) {
                    break;
                }
            } else {
                CHECK(error == Error::WouldBlock);
                CHECK(got == 0);
                break;
            }
        }
        ++guard;
    }
    CHECK(guard < 1000000);
    CHECK(sent == kTotal);
    CHECK(received == kTotal);
    CHECK(sawWouldBlock || sawPartial);
    CHECK(std::memcmp(source, sink, kTotal) == 0);
    CHECK(stream.Close() == Error::None);
#endif
}

void TestPipeBlockingThread() {
#if defined(__EMSCRIPTEN__)
    return;
#else
    Pipe pipe;
    CHECK(pipe.Open(PipeFlags::None) == Error::None);
    constexpr Size kTotal = 256 * 1024;
    static Uint8 source[kTotal];
    static Uint8 sink[kTotal];
    for (Size i = 0; i < kTotal; ++i) {
        source[i] = static_cast<Uint8>(
            (static_cast<Uint32>(i) * 13u + 7u) & 0xFFu);
    }
    std::atomic<bool> writeOk{false};
    std::thread writer([&pipe, &writeOk]() {
        Size written = 0;
        const Error error = pipe.WriteAll(source, kTotal, &written);
        if (error == Error::None && written == kTotal) {
            writeOk.store(true, std::memory_order_relaxed);
        }
    });
    Size received = 0;
    while (received < kTotal) {
        Size got = 0;
        const Error error =
            pipe.ReadSome(sink + received, kTotal - received, &got);
        CHECK(error == Error::None);
        CHECK(got > 0);
        received += got;
    }
    writer.join();
    CHECK(writeOk.load(std::memory_order_relaxed));
    CHECK(std::memcmp(source, sink, kTotal) == 0);
    CHECK(pipe.Close() == Error::None);
#endif
}

void TestTerminal() {
#if !defined(__EMSCRIPTEN__)
    int pipeFds[2] = {-1, -1};
#if defined(_WIN32)
    CHECK(_pipe(pipeFds, 64, _O_BINARY) == 0);
#else
    CHECK(::pipe(pipeFds) == 0);
#endif
    const int readFd = pipeFds[0];
    const int writeFd = pipeFds[1];

    CHECK(!IsTerminal(-1));
    CHECK(!IsTerminal(readFd));
    CHECK(!IsTerminal(writeFd));
    CHECK(!SupportsColor(-1));
    CHECK(!SupportsColor(readFd));

    Uint32 rows = 77;
    Uint32 columns = 88;
    CHECK(GetSize(-1, &rows, &columns) == Error::InvalidArgument);
    CHECK(GetSize(readFd, nullptr, &columns) == Error::InvalidArgument);
    CHECK(GetSize(readFd, &rows, nullptr) == Error::InvalidArgument);
    rows = 77;
    columns = 88;
    CHECK(GetSize(readFd, &rows, &columns) == Error::NotSupported);
    CHECK(rows == 0);
    CHECK(columns == 0);

    TerminalDimensions fallback = GetSizeOrDefault(readFd);
    CHECK(fallback.IsValid());
    CHECK(fallback.Rows == DefaultTerminalRows);
    CHECK(fallback.Columns == DefaultTerminalColumns);
    TerminalDimensions custom = GetSizeOrDefault(readFd, 33, 111);
    CHECK(custom.Rows == 33);
    CHECK(custom.Columns == 111);
    TerminalDimensions zeroFallback = GetSizeOrDefault(readFd, 0, 0);
    CHECK(zeroFallback.Rows == DefaultTerminalRows);
    CHECK(zeroFallback.Columns == DefaultTerminalColumns);

    CHECK(EnableAnsi(-1) == Error::InvalidArgument);
    CHECK(SetRawMode(-1, true) == Error::InvalidArgument);
    CHECK(SetRawMode(-1, false) == Error::InvalidArgument);
#if defined(_WIN32)
    CHECK(EnableAnsi(readFd) == Error::NotSupported);
    CHECK(SetRawMode(readFd, true) == Error::NotSupported);
    CHECK(SetRawMode(readFd, false) == Error::NotSupported);
#else
    CHECK(EnableAnsi(readFd) == Error::NotSupported);
    CHECK(SetRawMode(readFd, true) == Error::NotSupported);
    CHECK(SetRawMode(readFd, false) == Error::NotSupported);
#endif

    RawModeGuard guard;
    CHECK(!guard.IsActive());
    CHECK(!static_cast<bool>(guard));
    CHECK(guard.Fd() == -1);
    CHECK(guard.LastError() == Error::None);
    CHECK(guard.Disable() == Error::None);
    CHECK(guard.Disable() == Error::None);
    CHECK(guard.Enable(-1) == Error::InvalidArgument);
    CHECK(guard.LastError() == Error::InvalidArgument);
    CHECK(!guard.IsActive());
    CHECK(guard.Enable(readFd) == Error::NotSupported);
    CHECK(guard.LastError() == Error::NotSupported);
    CHECK(!guard.IsActive());
    CHECK(guard.Enable(writeFd) == Error::NotSupported);
    CHECK(!guard.IsActive());

    RawModeGuard nonTty(readFd);
    CHECK(!nonTty.IsActive());
    CHECK(nonTty.LastError() == Error::NotSupported);
    CHECK(nonTty.Disable() == Error::None);
    RawModeGuard movedGuard(std::move(nonTty));
    CHECK(!movedGuard.IsActive());
    CHECK(movedGuard.LastError() == Error::None);
    CHECK(!nonTty.IsActive());
    CHECK(movedGuard.Enable(readFd) == Error::NotSupported);
    CHECK(!movedGuard.IsActive());
    CHECK(movedGuard.Disable() == Error::None);

#if defined(_WIN32)
    CHECK(_close(pipeFds[0]) == 0);
    CHECK(_close(pipeFds[1]) == 0);
#else
    CHECK(::close(pipeFds[0]) == 0);
    CHECK(::close(pipeFds[1]) == 0);
#endif
    CHECK(!IsTerminal(readFd));
    CHECK(!SupportsColor(readFd));
    rows = 1;
    columns = 1;
    CHECK(GetSize(readFd, &rows, &columns) == Error::InvalidArgument);
    CHECK(EnableAnsi(readFd) == Error::InvalidArgument);
    CHECK(SetRawMode(readFd, true) == Error::InvalidArgument);
    RawModeGuard closedGuard;
    CHECK(closedGuard.Enable(readFd) == Error::InvalidArgument);
    CHECK(!closedGuard.IsActive());
#else
    CHECK(!IsTerminal(-1));
    CHECK(!SupportsColor(-1));
    Uint32 rows = 7;
    Uint32 columns = 9;
    CHECK(GetSize(-1, &rows, &columns) == Error::InvalidArgument);
    CHECK(GetSize(0, &rows, &columns) == Error::NotSupported);
    TerminalDimensions fallback = GetSizeOrDefault(-1);
    CHECK(fallback.Rows == DefaultTerminalRows);
    CHECK(fallback.Columns == DefaultTerminalColumns);
    CHECK(EnableAnsi(-1) == Error::InvalidArgument);
    CHECK(EnableAnsi(0) == Error::NotSupported);
    CHECK(SetRawMode(-1, true) == Error::InvalidArgument);
    CHECK(SetRawMode(0, true) == Error::NotSupported);
    RawModeGuard guard;
    CHECK(guard.Enable(0) == Error::NotSupported);
    CHECK(!guard.IsActive());
#endif
}

void TestVirtualMemory() {
    const Uint64 page = VirtualMemory::PageSize();
    const Uint64 granularity = VirtualMemory::Granularity();
    CHECK(page > 0);
    CHECK((page & (page - 1)) == 0);
    CHECK(granularity >= page);
    CHECK((granularity & (granularity - 1)) == 0);
    CHECK((granularity % page) == 0);

    MemoryRegion empty;
    CHECK(!empty.IsValid());
    CHECK(!static_cast<bool>(empty));
    CHECK(empty.Data() == nullptr);
    CHECK(empty.ConstData() == nullptr);
    CHECK(empty.Size() == 0);
    CHECK(empty.ReservedBytes() == 0);
    CHECK(empty.RequestedBytes() == 0);
    CHECK(empty.LastError() == Error::None);
    CHECK(empty.Commit(0, page) == Error::Closed);
    CHECK(empty.CommitAll() == Error::Closed);
    CHECK(empty.Decommit(0, page) == Error::Closed);
    CHECK(empty.Protect(0, page, MemoryProtection::ReadOnly) ==
          Error::Closed);
    CHECK(empty.Advise(MemoryAdvice::Normal) == Error::Closed);
    CHECK(empty.Release() == Error::None);
    CHECK(empty.LastError() == Error::None);

    MemoryRegion* nullRegion = nullptr;
    CHECK(VirtualMemory::Reserve(page, nullRegion) == Error::InvalidArgument);
    CHECK(VirtualMemory::Reserve(0, &empty) == Error::InvalidArgument);
    CHECK(empty.LastError() == Error::InvalidArgument);
    CHECK(!empty.IsValid());

    Result<MemoryRegion> overflowResult = VirtualMemory::Reserve(
        (std::numeric_limits<Uint64>::max)());
    CHECK(overflowResult.HasError());
    CHECK(overflowResult.error == Error::Overflow);
    CHECK(overflowResult.Get() == nullptr);
    CHECK(!overflowResult.value.IsValid());
    CHECK(overflowResult.value.LastError() == Error::Overflow);

#if defined(__EMSCRIPTEN__)
    Result<MemoryRegion> unsupported = VirtualMemory::Reserve(page);
    CHECK(unsupported.HasError());
    CHECK(unsupported.error == Error::NotSupported);
    CHECK(!unsupported.value.IsValid());
    MemoryRegion region;
    CHECK(VirtualMemory::Reserve(page, &region) == Error::NotSupported);
    CHECK(!region.IsValid());
    CHECK(region.Release() == Error::None);
#else
    Result<MemoryRegion> tinyResult = VirtualMemory::Reserve(1);
    CHECK(!tinyResult.HasError());
    CHECK(tinyResult.Get() != nullptr);
    MemoryRegion& tiny = tinyResult.value;
    CHECK(tiny.IsValid());
    CHECK(static_cast<bool>(tiny));
    CHECK(tiny.RequestedBytes() == 1);
    CHECK(tiny.ReservedBytes() == page);
    CHECK(tiny.Size() == page);
    CHECK(tiny.Data() != nullptr);
    CHECK(tiny.ConstData() == tiny.Data());
    CHECK((reinterpret_cast<UintPtr>(tiny.Data()) % page) == 0);
    CHECK(tiny.Release() == Error::None);
    CHECK(!tiny.IsValid());
    CHECK(tiny.Data() == nullptr);
    CHECK(tiny.Release() == Error::None);

    MemoryRegion region;
    CHECK(VirtualMemory::Reserve(page * 3, &region) == Error::None);
    CHECK(region.IsValid());
    CHECK(region.RequestedBytes() == page * 3);
    CHECK(region.ReservedBytes() == page * 3);
    CHECK(region.LastError() == Error::None);
    const Size pageBytes = static_cast<Size>(page);
    const Size regionBytes = pageBytes * 3;
    Uint8* base = static_cast<Uint8*>(region.Data());
    CHECK(base != nullptr);
    CHECK((reinterpret_cast<UintPtr>(base) % page) == 0);

    CHECK(region.Commit(1, page) == Error::InvalidArgument);
    CHECK(region.LastError() == Error::InvalidArgument);
    CHECK(region.Commit(0, 0) == Error::InvalidArgument);
    CHECK(region.Commit(page * 3, page) == Error::InvalidArgument);
    CHECK(region.Commit(page * 2, page * 2) == Error::InvalidArgument);
    CHECK(region.Commit(0, (std::numeric_limits<Uint64>::max)()) ==
          Error::Overflow);
    CHECK(region.Decommit(0, 0) == Error::InvalidArgument);
    CHECK(region.Decommit(1, page) == Error::InvalidArgument);
    CHECK(region.Decommit(page * 3, page) == Error::InvalidArgument);
    CHECK(region.Protect(0, page, static_cast<MemoryProtection>(99)) ==
          Error::InvalidArgument);
    CHECK(region.Protect(1, page, MemoryProtection::ReadOnly) ==
          Error::InvalidArgument);
    CHECK(region.Protect(page * 3, page, MemoryProtection::ReadOnly) ==
          Error::InvalidArgument);
    CHECK(region.Advise(static_cast<MemoryAdvice>(99)) ==
          Error::InvalidArgument);
    CHECK(region.Advise(MemoryAdvice::Normal, 1, page) ==
          Error::InvalidArgument);
    CHECK(region.Advise(MemoryAdvice::Normal, 0, page * 4) ==
          Error::InvalidArgument);
    CHECK(region.Advise(MemoryAdvice::DontNeed, page * 3, 0) ==
          Error::InvalidArgument);

    CHECK(region.Commit(0, page * 3, MemoryProtection::ReadWrite) ==
          Error::None);
    for (Size i = 0; i < regionBytes; ++i) {
        CHECK(base[i] == 0);
    }
    for (Size i = 0; i < regionBytes; ++i) {
        base[i] = static_cast<Uint8>(
            (static_cast<Uint32>(i) * 17u + 5u) & 0xFFu);
    }
    for (Size i = 3; i < regionBytes; i += 97) {
        CHECK(base[i] ==
              static_cast<Uint8>(
                  (static_cast<Uint32>(i) * 17u + 5u) & 0xFFu));
    }

    CHECK(region.Protect(page, page, MemoryProtection::ReadOnly) ==
          Error::None);
    for (Size i = 0; i < pageBytes; ++i) {
        const Size index = pageBytes + i;
        CHECK(base[index] ==
              static_cast<Uint8>(
                  (static_cast<Uint32>(index) * 17u + 5u) & 0xFFu));
    }
    CHECK(region.Protect(page, page, MemoryProtection::ReadWrite) ==
          Error::None);
    base[pageBytes] = 0xAB;
    CHECK(base[pageBytes] == 0xAB);
    CHECK(region.Protect(page, page, MemoryProtection::NoAccess) ==
          Error::None);
    CHECK(region.Protect(page, page, MemoryProtection::ReadWrite) ==
          Error::None);
    CHECK(base[pageBytes] == 0xAB);

    CHECK(region.Protect(page, 1, MemoryProtection::ReadOnly) == Error::None);
    CHECK(region.Protect(page, 1, MemoryProtection::ReadWrite) ==
          Error::None);

    CHECK(region.Decommit(page, page) == Error::None);
    CHECK(region.Commit(page, page, MemoryProtection::ReadWrite) ==
          Error::None);
    for (Size i = 0; i < pageBytes; ++i) {
        CHECK(base[pageBytes + i] == 0);
    }
    CHECK(base[0] == static_cast<Uint8>(5u));
    CHECK(base[pageBytes * 2] ==
          static_cast<Uint8>(
              (static_cast<Uint32>(pageBytes * 2) * 17u + 5u) & 0xFFu));

    CHECK(region.Decommit(page * 2, page) == Error::None);
    CHECK(region.Commit(page * 2, 1, MemoryProtection::ReadOnly) ==
          Error::None);
    CHECK(base[pageBytes * 2] == 0);
    CHECK(region.Protect(page * 2, page, MemoryProtection::ReadWrite) ==
          Error::None);
    base[pageBytes * 2] = 0x5A;
    CHECK(base[pageBytes * 2] == 0x5A);

#if defined(_WIN32)
    CHECK(region.Advise(MemoryAdvice::Normal) == Error::NotSupported);
#else
    CHECK(region.Advise(MemoryAdvice::Normal) == Error::None);
    CHECK(region.Advise(MemoryAdvice::Sequential, 0, page) == Error::None);
    CHECK(region.Advise(MemoryAdvice::Random, 0, page) == Error::None);
    CHECK(region.Advise(MemoryAdvice::WillNeed, 0, page) == Error::None);
    CHECK(region.Advise(MemoryAdvice::DontNeed, 0, page) == Error::None);
#endif

    MemoryRegion first;
    CHECK(VirtualMemory::Reserve(page, &first) == Error::None);
    CHECK(first.CommitAll() == Error::None);
    static_cast<Uint8*>(first.Data())[0] = 0x11;
    MemoryRegion second(std::move(first));
    CHECK(!first.IsValid());
    CHECK(first.Data() == nullptr);
    CHECK(first.Commit(0, page) == Error::Closed);
    CHECK(second.IsValid());
    CHECK(second.Size() == page);
    CHECK(static_cast<Uint8*>(second.Data())[0] == 0x11);
    CHECK(second.Release() == Error::None);
    CHECK(second.Data() == nullptr);
    CHECK(second.Commit(0, page) == Error::Closed);

    MemoryRegion target;
    CHECK(VirtualMemory::Reserve(page, &target) == Error::None);
    MemoryRegion source;
    CHECK(VirtualMemory::Reserve(page * 2, &source) == Error::None);
    CHECK(source.CommitAll(MemoryProtection::ReadWrite) == Error::None);
    static_cast<Uint8*>(source.Data())[0] = 0x22;
    target = std::move(source);
    CHECK(!source.IsValid());
    CHECK(target.IsValid());
    CHECK(target.Size() == page * 2);
    CHECK(static_cast<Uint8*>(target.Data())[0] == 0x22);
    CHECK(target.Release() == Error::None);

    MemoryRegion reused;
    CHECK(VirtualMemory::Reserve(page, &reused) == Error::None);
    CHECK(reused.IsValid());
    CHECK(VirtualMemory::Reserve(0, &reused) == Error::InvalidArgument);
    CHECK(!reused.IsValid());
    CHECK(reused.LastError() == Error::InvalidArgument);
    CHECK(VirtualMemory::Reserve(page, &reused) == Error::None);
    CHECK(VirtualMemory::Reserve(page * 2, &reused) == Error::None);
    CHECK(reused.ReservedBytes() == page * 2);
    CHECK(reused.Release() == Error::None);

    CHECK(region.Release() == Error::None);
    CHECK(!region.IsValid());
    CHECK(region.Data() == nullptr);
    CHECK(region.Commit(0, page) == Error::Closed);
    CHECK(region.Release() == Error::None);
    CHECK(region.LastError() == Error::None);
#endif
}

void TestVirtualMemoryThreads() {
#if defined(__EMSCRIPTEN__)
    return;
#else
    constexpr int kThreads = 4;
    const Uint64 page = VirtualMemory::PageSize();
    std::atomic<bool> ok{true};
    std::thread threads[kThreads];
    for (int index = 0; index < kThreads; ++index) {
        threads[index] = std::thread([index, page, &ok]() {
            for (int iteration = 0; iteration < 32; ++iteration) {
                MemoryRegion region;
                if (VirtualMemory::Reserve(page, &region) != Error::None) {
                    ok.store(false, std::memory_order_relaxed);
                    return;
                }
                if (region.Commit(0, page, MemoryProtection::ReadWrite) !=
                    Error::None) {
                    ok.store(false, std::memory_order_relaxed);
                    return;
                }
                Uint8* bytes = static_cast<Uint8*>(region.Data());
                bytes[0] = static_cast<Uint8>(index);
                bytes[static_cast<Size>(page) - 1] =
                    static_cast<Uint8>(iteration);
                if (bytes[0] != static_cast<Uint8>(index) ||
                    bytes[static_cast<Size>(page) - 1] !=
                        static_cast<Uint8>(iteration)) {
                    ok.store(false, std::memory_order_relaxed);
                    return;
                }
                if (region.Release() != Error::None) {
                    ok.store(false, std::memory_order_relaxed);
                    return;
                }
            }
        });
    }
    for (int index = 0; index < kThreads; ++index) {
        threads[index].join();
    }
    CHECK(ok.load(std::memory_order_relaxed));
#endif
}

} // namespace

int main() {
    TestDynamicLibrary();
    TestPipeBasicsAndEof();
    TestPipeBrokenPipe();
    TestPipeSigpipeBlocked();
    TestPipeMoves();
    TestPipeNonBlocking();
    TestPipeBlockingThread();
    TestTerminal();
    TestVirtualMemory();
    TestVirtualMemoryThreads();
    std::printf("OsSystemIOTest: %d checks passed\n",
                gChecks.load(std::memory_order_relaxed));
    return 0;
}
