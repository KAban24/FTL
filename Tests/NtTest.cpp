#if !defined(_WIN32) && !defined(__EMSCRIPTEN__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE 1
#endif

#include "nt.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <thread>
#include <utility>

#if defined(__linux__)
#include <cerrno>
#include <fcntl.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#endif

namespace {

using ftl::Int64;
using ftl::IntPtr;
using ftl::Size;
using ftl::SizeMax;
using ftl::Uint16;
using ftl::Uint32;
using ftl::Uint64;
using ftl::Uint8;
using ftl::UintPtr;
using ftl::os::Error;
using ftl::os::Result;
namespace nt = ftl::nt;

std::atomic<int> gChecks{0};

#define CHECK(condition)                                                        \
    do {                                                                        \
        gChecks.fetch_add(1, std::memory_order_relaxed);                        \
        if (!(condition)) {                                                     \
            std::fprintf(stderr, "CHECK failed %s:%d: %s\n", __FILE__, __LINE__, \
                         #condition);                                           \
            std::fflush(stderr);                                                \
            std::abort();                                                       \
        }                                                                       \
    } while (false)

bool IsPowerOfTwo(Uint64 value) {
    return value != 0 && (value & (value - 1)) == 0;
}

void FillPattern(Uint8* pointer, Size size, Uint8 seed) {
    for (Size i = 0; i < size; ++i) {
        pointer[i] = static_cast<Uint8>(
            static_cast<unsigned int>(seed) +
            static_cast<unsigned int>(i) * 29u +
            (static_cast<unsigned int>(i) >> 8));
    }
}

bool CheckPattern(const Uint8* pointer, Size size, Uint8 seed) {
    for (Size i = 0; i < size; ++i) {
        const Uint8 expected = static_cast<Uint8>(
            static_cast<unsigned int>(seed) +
            static_cast<unsigned int>(i) * 29u +
            (static_cast<unsigned int>(i) >> 8));
        if (pointer[i] != expected) {
            return false;
        }
    }
    return true;
}

template <typename Function>
void RunGroup(const char* name, Function&& function) {
    const auto start = std::chrono::steady_clock::now();
    function();
    const auto end = std::chrono::steady_clock::now();
    const double milliseconds =
        std::chrono::duration<double, std::milli>(end - start).count();
    std::printf("[ OK ] %-36s %8.2f ms\n", name, milliseconds);
    std::fflush(stdout);
}

void TestPlatform() {
    CHECK(nt::PlatformName(nt::CurrentPlatform()) != nullptr);
    CHECK(nt::PlatformName(nt::Platform::Unsupported) != nullptr);
    CHECK(nt::BackendName() != nullptr);
    CHECK(nt::BackendName()[0] != '\0');
#if FTL_NT_LINUX
    CHECK(nt::CurrentPlatform() == nt::Platform::Linux);
    CHECK(std::strcmp(nt::BackendName(), "linux-raw-syscall") == 0 ||
          std::strcmp(nt::BackendName(), "linux-libc-syscall") == 0);
#if FTL_NT_RAW_SYSCALL
    CHECK(std::strcmp(nt::BackendName(), "linux-raw-syscall") == 0);
#endif
    CHECK(nt::linux_sys::kAvailable);
    CHECK(nt::linux_sys::kRawSyscall == (FTL_NT_RAW_SYSCALL != 0));
#elif FTL_NT_WIN32
    CHECK(nt::CurrentPlatform() == nt::Platform::Windows);
    CHECK(std::strcmp(nt::BackendName(), "win32-api") == 0);
#elif FTL_NT_POSIX
    CHECK(std::strcmp(nt::BackendName(), "posix-libc") == 0);
#endif

    const Uint64 pageSize = nt::PageSize();
    const Uint64 granularity = nt::Granularity();
    CHECK(pageSize >= 4096);
    CHECK(IsPowerOfTwo(pageSize));
    CHECK(granularity >= pageSize);
    CHECK((granularity % pageSize) == 0);
    CHECK(nt::NativeAllocator::PageSize() == pageSize);
}

void TestLinuxRawSyscalls() {
#if FTL_NT_LINUX
    using namespace nt::linux_sys;
    using nt::NativeStatus;
    using nt::Timespec;

    const long rawTid = RawGettid();
    CHECK(!IsSyscallError(rawTid));
    CHECK(rawTid > 0);
    CHECK(static_cast<Uint64>(rawTid) == nt::CurrentThreadId());
    CHECK(SyscallErrno(-EAGAIN) == EAGAIN);
    CHECK(SyscallErrno(0) == 0);
    CHECK(IsSyscallError(-EINVAL));
    CHECK(!IsSyscallError(4096));

    Result<Uint64> tid = Gettid();
    CHECK(!tid.HasError());
    CHECK(tid.value > 0);
    CHECK(tid.value == static_cast<Uint64>(rawTid));

    const long rawPid = RawGetpid();
    CHECK(!IsSyscallError(rawPid));
    CHECK(rawPid > 0);
    CHECK(static_cast<Uint64>(rawPid) == nt::CurrentProcessId());
    CHECK(static_cast<Uint64>(rawPid) ==
          static_cast<Uint64>(::syscall(SYS_getpid)));
    Result<Uint64> pid = Getpid();
    CHECK(!pid.HasError());
    CHECK(pid.value > 0);

    Timespec mono;
    CHECK(RawClockGettime(ClockMonotonic, &mono) == 0);
    CHECK(mono.seconds >= 0);
    CHECK(mono.nanoseconds >= 0);
    CHECK(mono.nanoseconds < 1000000000);
    Result<Timespec> monoResult = ClockGettime(ClockMonotonic);
    CHECK(!monoResult.HasError());
    CHECK(monoResult.value.seconds >= 0);
    CHECK(monoResult.value.nanoseconds >= 0);
    CHECK(monoResult.value.nanoseconds < 1000000000);
    Result<Uint64> monoNs = ClockGettimeNanoseconds(ClockMonotonic);
    CHECK(!monoNs.HasError());
    CHECK(monoNs.value > 0);
    Result<Uint64> monoNs2 = ClockGettimeNanoseconds(ClockMonotonic);
    CHECK(!monoNs2.HasError());
    CHECK(monoNs2.value >= monoNs.value);
    Result<Timespec> realtime = ClockGettime(ClockRealtime);
    CHECK(!realtime.HasError());
    CHECK(realtime.value.seconds > 1000000000);

    Uint8 randomBuffer[32] = {};
    CHECK(RawGetrandom(randomBuffer, sizeof(randomBuffer)) > 0);
    Uint8 randomBuffer2[32] = {};
    Result<Size> randomResult =
        Getrandom(randomBuffer2, sizeof(randomBuffer2));
    CHECK(!randomResult.HasError());
    CHECK(randomResult.value > 0);
    CHECK(randomResult.value <= sizeof(randomBuffer2));

    CHECK(RawSchedYield() == 0);
    CHECK(SchedYield() == Error::None);

    Timespec request;
    request.seconds = 0;
    request.nanoseconds = 1000000;
    CHECK(RawNanosleep(&request) == 0);
    CHECK(Nanosleep(&request) == Error::None);
    Timespec badRequest;
    badRequest.seconds = -1;
    badRequest.nanoseconds = 0;
    const long badSleepRaw = RawNanosleep(&badRequest);
    CHECK(IsSyscallError(badSleepRaw));
    CHECK(SyscallErrno(badSleepRaw) == EINVAL);
    CHECK(Nanosleep(&badRequest) == Error::InvalidArgument);
    CHECK(Nanosleep(nullptr) == Error::InvalidArgument);

    // Raw mmap / mprotect / madvise / munmap.
    const Size page = static_cast<Size>(nt::PageSize());
    const long rawMap = RawMmap(nullptr, page, ProtRead | ProtWrite,
                                MapPrivate | MapAnonymousFlag, -1, 0);
    CHECK(!IsSyscallError(rawMap));
    CHECK(rawMap > 0);
    void* const mapped =
        reinterpret_cast<void*>(static_cast<IntPtr>(rawMap));
    Uint8* const mappedBytes = static_cast<Uint8*>(mapped);
    mappedBytes[0] = 0x5A;
    mappedBytes[page - 1] = 0xA5;
    CHECK(mappedBytes[0] == 0x5A);
    CHECK(mappedBytes[page - 1] == 0xA5);
    CHECK(RawMprotect(mapped, page, ProtRead | ProtWrite) == 0);
    CHECK(Mprotect(mapped, page, ProtRead | ProtWrite) == Error::None);
    CHECK(RawMadvise(mapped, page, AdvDontNeed) == 0 ||
          RawMadvise(mapped, page, AdvNormal) == 0);
    CHECK(Madvise(mapped, page, AdvNormal) == Error::None);
    CHECK(RawMunmap(mapped, page) == 0);
    CHECK(Munmap(nullptr, page) == Error::InvalidArgument);
    CHECK(Munmap(mapped, 0) == Error::InvalidArgument);

    const long invalidMmap = RawMmap(nullptr, 0, ProtRead | ProtWrite,
                                     MapPrivate | MapAnonymousFlag, -1, 0);
    CHECK(IsSyscallError(invalidMmap));
    CHECK(SyscallErrno(invalidMmap) == EINVAL);
    Result<void*> mappedZero =
        Mmap(nullptr, 0, ProtRead | ProtWrite,
             MapPrivate | MapAnonymousFlag, -1, 0);
    CHECK(mappedZero.HasError());
    CHECK(mappedZero.error == Error::InvalidArgument);

    const long rawMap2 = RawMmap(nullptr, page, ProtRead | ProtWrite,
                                 MapPrivate | MapAnonymousFlag, -1, 0);
    CHECK(!IsSyscallError(rawMap2));
    void* const mapped2 =
        reinterpret_cast<void*>(static_cast<IntPtr>(rawMap2));
    const long badProtect = RawMprotect(mapped2, page, 0x40000000);
    CHECK(IsSyscallError(badProtect));
    CHECK(SyscallErrno(badProtect) == EINVAL);
    CHECK(Mprotect(mapped2, page, 0x40000000) == Error::InvalidArgument);
    CHECK(RawMunmap(mapped2, page) == 0);

    Result<void*> anon = MapAnonymous(page);
    CHECK(!anon.HasError());
    CHECK(anon.value != nullptr);
    CHECK((reinterpret_cast<UintPtr>(anon.value) % page) == 0);
    CHECK(Munmap(anon.value, page) == Error::None);
    CHECK(Munmap(nullptr, page) == Error::InvalidArgument);

    // Bad file descriptor paths.
    Uint8 scratch[8] = {};
    const long rawRead = RawRead(-1, scratch, sizeof(scratch));
    CHECK(IsSyscallError(rawRead));
    CHECK(SyscallErrno(rawRead) == EBADF);
    Result<Size> readResult = Read(-1, scratch, sizeof(scratch));
    CHECK(readResult.HasError());
    CHECK(readResult.error == Error::Closed);
    const long rawWrite = RawWrite(-1, scratch, sizeof(scratch));
    CHECK(IsSyscallError(rawWrite));
    CHECK(SyscallErrno(rawWrite) == EBADF);
    Result<Size> writeResult = Write(-1, scratch, sizeof(scratch));
    CHECK(writeResult.HasError());
    CHECK(writeResult.error == Error::Closed);
    const long rawClose = RawClose(-1);
    CHECK(IsSyscallError(rawClose));
    CHECK(SyscallErrno(rawClose) == EBADF);
    CHECK(Close(-1) == Error::Closed);

    // openat/read/close on /dev/null plus missing path.
    const long rawFd =
        RawOpenat(AtFdcwd, "/dev/null", OpenReadOnly | OpenCloseOnExec, 0);
    CHECK(!IsSyscallError(rawFd));
    CHECK(rawFd >= 0);
    CHECK(RawRead(static_cast<int>(rawFd), scratch, sizeof(scratch)) == 0);
    CHECK(RawClose(static_cast<int>(rawFd)) == 0);
    Result<int> fd =
        Openat(AtFdcwd, "/dev/null", OpenReadOnly | OpenCloseOnExec);
    CHECK(!fd.HasError());
    CHECK(fd.value >= 0);
    Result<Size> nullRead = Read(fd.value, scratch, sizeof(scratch));
    CHECK(!nullRead.HasError());
    CHECK(nullRead.value == 0);
    CHECK(Close(fd.value) == Error::None);
    const long missing =
        RawOpenat(AtFdcwd, "/nonexistent/ftl_nt_missing_9381",
                  OpenReadOnly | OpenCloseOnExec, 0);
    CHECK(IsSyscallError(missing));
    CHECK(SyscallErrno(missing) == ENOENT);
    Result<int> missingResult =
        Openat(AtFdcwd, "/nonexistent/ftl_nt_missing_9381",
               OpenReadOnly | OpenCloseOnExec);
    CHECK(missingResult.HasError());
    CHECK(missingResult.error == Error::NotFound);
    CHECK(Openat(AtFdcwd, nullptr, OpenReadOnly) .error ==
          Error::InvalidArgument);

    // Raw futex EAGAIN, timeout and wake.
    static_assert(sizeof(std::atomic<Uint32>) == sizeof(Uint32),
                  "atomic<Uint32> layout must match Uint32");
    alignas(64) std::atomic<Uint32> word{0};
    Uint32* const futexWord = reinterpret_cast<Uint32*>(&word);
    CHECK(RawFutex(futexWord, FutexWaitPrivateOp, 1) == -EAGAIN);
    NativeStatus mismatch = nt::linux_sys::FutexWait(futexWord, 1);
    CHECK(mismatch.error == Error::WouldBlock);
    CHECK(mismatch.rawCode == -static_cast<Int64>(EAGAIN));

    word.store(1, std::memory_order_relaxed);
    Timespec futexTimeout;
    futexTimeout.seconds = 0;
    futexTimeout.nanoseconds = 15000000;
    long rawWait = 0;
    for (int attempt = 0; attempt < 4; ++attempt) {
        rawWait = RawFutex(futexWord, FutexWaitPrivateOp, 1, &futexTimeout);
        if (rawWait != -static_cast<long>(EINTR)) {
            break;
        }
    }
    CHECK(rawWait == -static_cast<long>(ETIMEDOUT));
    NativeStatus timed = nt::linux_sys::FutexWait(futexWord, 1, &futexTimeout);
    CHECK(timed.error == Error::TimedOut);
    CHECK(timed.rawCode == -static_cast<Int64>(ETIMEDOUT));
    Result<Uint32> wake = nt::linux_sys::FutexWake(futexWord, 1);
    CHECK(!wake.HasError());
    CHECK(wake.value == 0);
    CHECK(nt::linux_sys::FutexWake(nullptr, 1).error == Error::InvalidArgument);
    CHECK(nt::linux_sys::FutexWait(nullptr, 0).error == Error::InvalidArgument);
    CHECK(nt::FutexWait(nullptr, 0).error == Error::InvalidArgument);
    CHECK(nt::FutexWake(nullptr, 1).error == Error::InvalidArgument);

    alignas(64) std::atomic<Uint32> word2{0};
    Uint32* const futexWord2 = reinterpret_cast<Uint32*>(&word2);
    word.store(5, std::memory_order_relaxed);
    NativeStatus requeued = nt::linux_sys::FutexCompareRequeue(futexWord, 0, 0, 5, futexWord2);
    CHECK(requeued.error == Error::None);
    CHECK(requeued.rawCode == 0);
    NativeStatus requeueMismatch =
        nt::linux_sys::FutexCompareRequeue(futexWord, 0, 0, 6, futexWord2);
    CHECK(requeueMismatch.error == Error::WouldBlock);
    CHECK(requeueMismatch.rawCode == -static_cast<Int64>(EAGAIN));

    CHECK(MapErrno(0) == Error::None);
    CHECK(MapErrno(EINVAL) == Error::InvalidArgument);
    CHECK(MapErrno(ENOMEM) == Error::OutOfMemory);
    CHECK(MapErrno(EBADF) == Error::Closed);
    CHECK(MapErrno(ETIMEDOUT) == Error::TimedOut);
    CHECK(MapErrno(ENOSYS) == Error::NotSupported);
    CHECK(MapErrno(EACCES) == Error::PermissionDenied);
    CHECK(MapErrno(EEXIST) == Error::AlreadyExists);
    CHECK(MapErrno(ENOENT) == Error::NotFound);
    CHECK(MapErrno(EPIPE) == Error::BrokenPipe);
    CHECK(StatusFromRaw(7).IsOk());
    CHECK(StatusFromRaw(7).rawCode == 7);
    CHECK(StatusFromRaw(-EAGAIN).error == Error::WouldBlock);
    CHECK(StatusFromRaw(-EAGAIN).rawCode == -static_cast<Int64>(EAGAIN));
#endif
}

void TestPortableMemory() {
    const Size page = static_cast<Size>(nt::PageSize());
    const Size twoPages = page * 2;

    Result<void*> invalid = nt::MapAnonymous(0);
    CHECK(invalid.HasError());
    CHECK(invalid.error == Error::InvalidArgument);
    invalid = nt::MapAnonymous(
        page, static_cast<nt::MemoryProtection>(77));
    CHECK(invalid.error == Error::InvalidArgument);
    invalid = nt::ReservePages(0);
    CHECK(invalid.error == Error::InvalidArgument);
    invalid = nt::ReservePages(SizeMax);
    CHECK(invalid.error == Error::Overflow);
    invalid = nt::MapAnonymous(static_cast<Size>(1) << 60);
    CHECK(invalid.HasError());
    CHECK(nt::CommitPages(nullptr, page) == Error::InvalidArgument);
    CHECK(nt::DecommitPages(nullptr, page) == Error::InvalidArgument);
    CHECK(nt::ProtectPages(nullptr, page, nt::MemoryProtection::ReadOnly) ==
          Error::InvalidArgument);
    CHECK(nt::AdvisePages(nullptr, page, nt::MemoryAdvice::Normal) ==
          Error::InvalidArgument);
    CHECK(nt::ReleasePages(nullptr, page) == Error::InvalidArgument);

    Result<nt::Mapping> created = nt::Mapping::Create(twoPages);
    CHECK(!created.HasError());
    nt::Mapping mapping = static_cast<nt::Mapping&&>(created.value);
    CHECK(mapping.IsValid());
    CHECK(static_cast<bool>(mapping));
    CHECK(mapping.Data() != nullptr);
    CHECK(mapping.ByteSize() == twoPages);
    CHECK((reinterpret_cast<UintPtr>(mapping.Data()) % page) == 0);
    Uint8* const bytes = static_cast<Uint8*>(mapping.Data());
    FillPattern(bytes, twoPages, 11);
    CHECK(CheckPattern(bytes, twoPages, 11));
    CHECK(mapping.ProtectAll(nt::MemoryProtection::ReadOnly) == Error::None);
    CHECK(mapping.ProtectAll(nt::MemoryProtection::ReadWrite) == Error::None);
    CHECK(mapping.Advise(nt::MemoryAdvice::Normal) == Error::None);
#if FTL_NT_LINUX
    CHECK(mapping.Advise(nt::MemoryAdvice::DontNeed) == Error::None);
#endif
    CHECK(mapping.Protect(0, page, nt::MemoryProtection::ReadWrite) ==
          Error::None);
    CHECK(mapping.Protect(1, page, nt::MemoryProtection::ReadWrite) ==
          Error::InvalidArgument);
    CHECK(mapping.Protect(0, 0, nt::MemoryProtection::ReadWrite) ==
          Error::InvalidArgument);
    CHECK(mapping.Protect(0, twoPages + page,
                          nt::MemoryProtection::ReadWrite) ==
          Error::InvalidArgument);
    CHECK(mapping.Protect(0, page,
                          static_cast<nt::MemoryProtection>(99)) ==
          Error::InvalidArgument);
    CHECK(mapping.Advise(static_cast<nt::MemoryAdvice>(99)) ==
          Error::InvalidArgument);
    CHECK(mapping.Advise(nt::MemoryAdvice::Normal, page, 0) == Error::None);
    CHECK(mapping.Advise(nt::MemoryAdvice::Normal, twoPages, 0) ==
          Error::InvalidArgument);

    nt::Mapping moved(static_cast<nt::Mapping&&>(mapping));
    CHECK(!mapping.IsValid());
    CHECK(mapping.Data() == nullptr);
    CHECK(mapping.Release() == Error::None);
    CHECK(mapping.ProtectAll(nt::MemoryProtection::ReadWrite) ==
          Error::Closed);
    CHECK(moved.IsValid());
    CHECK(moved.Release() == Error::None);
    CHECK(!moved.IsValid());
    CHECK(moved.Release() == Error::None);
    CHECK(moved.ByteSize() == 0);

    nt::Mapping assignTarget;
    Result<nt::Mapping> assignSource = nt::Mapping::Create(page);
    CHECK(!assignSource.HasError());
    assignTarget = static_cast<nt::Mapping&&>(assignSource.value);
    CHECK(assignTarget.IsValid());
    CHECK(!assignSource.value.IsValid());
    CHECK(assignTarget.Release() == Error::None);

    CHECK(nt::Mapping::Create(0).error == Error::InvalidArgument);
    CHECK(nt::Mapping::Create(SizeMax).error == Error::Overflow);
    CHECK(nt::Mapping::Create(page, static_cast<nt::MemoryProtection>(9))
              .error == Error::InvalidArgument);
    CHECK(nt::Mapping::Reserve(0).error == Error::InvalidArgument);

    // Reserve / commit / decommit / protect / release lifecycle.
    Result<nt::Mapping> reservedResult = nt::Mapping::Reserve(twoPages);
    CHECK(!reservedResult.HasError());
    nt::Mapping reserved =
        static_cast<nt::Mapping&&>(reservedResult.value);
    CHECK(reserved.IsValid());
    CHECK(reserved.ByteSize() == twoPages);
    CHECK(reserved.Commit(0, page, nt::MemoryProtection::ReadWrite) ==
          Error::None);
    Uint8* const reservedBytes = static_cast<Uint8*>(reserved.Data());
    FillPattern(reservedBytes, page, 23);
    CHECK(CheckPattern(reservedBytes, page, 23));
    CHECK(reserved.Protect(0, page, nt::MemoryProtection::ReadOnly) ==
          Error::None);
    CHECK(reserved.Protect(0, page, nt::MemoryProtection::ReadWrite) ==
          Error::None);
    CHECK(CheckPattern(reservedBytes, page, 23));
    CHECK(reserved.Decommit(0, page) == Error::None);
    CHECK(reserved.Commit(0, page, nt::MemoryProtection::ReadWrite) ==
          Error::None);
#if FTL_NT_LINUX
    for (Size i = 0; i < page; ++i) {
        CHECK(reservedBytes[i] == 0);
    }
#endif
    FillPattern(reservedBytes, page, 41);
    CHECK(reserved.Commit(page, page, nt::MemoryProtection::ReadWrite) ==
          Error::None);
    CHECK(reservedBytes[page] == 0);
    CHECK(reserved.Commit(1, page) == Error::InvalidArgument);
    CHECK(reserved.Commit(0, 0) == Error::InvalidArgument);
    CHECK(reserved.Commit(twoPages, page) == Error::InvalidArgument);
    CHECK(reserved.Decommit(0, twoPages + page) == Error::InvalidArgument);
    CHECK(reserved.Release() == Error::None);
    CHECK(reserved.Release() == Error::None);

    // Free-function page lifecycle.
    Result<void*> pages = nt::ReservePages(twoPages);
    CHECK(!pages.HasError());
    CHECK(pages.value != nullptr);
    Uint8* const pageBytes = static_cast<Uint8*>(pages.value);
    CHECK(nt::CommitPages(pageBytes, page) == Error::None);
    FillPattern(pageBytes, page, 5);
    CHECK(nt::ProtectPages(pageBytes, page, nt::MemoryProtection::ReadOnly) ==
          Error::None);
    CHECK(nt::ProtectPages(pageBytes, page,
                           nt::MemoryProtection::ReadWrite) ==
          Error::None);
    CHECK(CheckPattern(pageBytes, page, 5));
    CHECK(nt::AdvisePages(pageBytes, page, nt::MemoryAdvice::Normal) ==
          Error::None);
    CHECK(nt::DecommitPages(pageBytes, page) == Error::None);
    CHECK(nt::CommitPages(pageBytes, page) == Error::None);
#if FTL_NT_LINUX
    for (Size i = 0; i < page; ++i) {
        CHECK(pageBytes[i] == 0);
    }
#endif
    CHECK(nt::DecommitPages(pageBytes + 1, page) == Error::InvalidArgument);
    CHECK(nt::CommitPages(pageBytes, 0) == Error::InvalidArgument);
    CHECK(nt::ProtectPages(pageBytes, page,
                           static_cast<nt::MemoryProtection>(42)) ==
          Error::InvalidArgument);
    CHECK(nt::AdvisePages(pageBytes, page,
                          static_cast<nt::MemoryAdvice>(42)) ==
          Error::InvalidArgument);
    CHECK(nt::ReleasePages(pageBytes, twoPages) == Error::None);
    CHECK(nt::ReleasePages(pageBytes + 1, twoPages) ==
          Error::InvalidArgument);
    CHECK(nt::ReleasePages(pageBytes, 0) == Error::InvalidArgument);

    // Allocator static page operations delegate to the same backend.
    Result<void*> allocPages = nt::NativeAllocator::ReservePages(twoPages);
    CHECK(!allocPages.HasError());
    CHECK(nt::NativeAllocator::CommitPages(allocPages.value, page) ==
          Error::None);
    static_cast<Uint8*>(allocPages.value)[0] = 0x7E;
    CHECK(nt::NativeAllocator::ProtectPages(
              allocPages.value, page, nt::MemoryProtection::ReadWrite) ==
          Error::None);
    CHECK(nt::NativeAllocator::DecommitPages(allocPages.value, page) ==
          Error::None);
    CHECK(nt::NativeAllocator::CommitPages(allocPages.value, page) ==
          Error::None);
    CHECK(nt::NativeAllocator::ReleasePages(allocPages.value, twoPages) ==
          Error::None);
}

void TestPortableThreadAndFutex() {
    const nt::ThreadId mainId = nt::CurrentThreadId();
    CHECK(mainId > 0);
    CHECK(nt::CurrentProcessId() > 0);
    nt::Yield();
    CHECK(nt::SleepNs(0) == Error::None);
    Result<Uint64> before = nt::ClockGettimeNanoseconds(nt::ClockId::Monotonic);
    CHECK(!before.HasError());
    CHECK(nt::SleepNs(1000000) == Error::None);
    Result<Uint64> after = nt::ClockGettimeNanoseconds(nt::ClockId::Monotonic);
    CHECK(!after.HasError());
    CHECK(after.value >= before.value);
    Result<nt::Timespec> monotonic =
        nt::ClockGettime(nt::ClockId::Monotonic);
    CHECK(!monotonic.HasError());
    CHECK(monotonic.value.seconds >= 0);
    CHECK(monotonic.value.nanoseconds >= 0);
    CHECK(monotonic.value.nanoseconds < 1000000000);
    Result<nt::Timespec> realtime = nt::ClockGettime(nt::ClockId::Realtime);
    CHECK(!realtime.HasError());
    CHECK(realtime.value.seconds > 1000000000);
    CHECK(nt::ClockGettime(static_cast<nt::ClockId>(99)).error ==
          Error::InvalidArgument);

    Uint8 randomBytes[64] = {};
    Result<Size> randomResult = nt::GetRandomBytes(randomBytes, sizeof(randomBytes));
    CHECK(!randomResult.HasError());
    CHECK(randomResult.value == sizeof(randomBytes));
    bool anyNonZero = false;
    for (Size i = 0; i < sizeof(randomBytes); ++i) {
        if (randomBytes[i] != 0) {
            anyNonZero = true;
        }
    }
    CHECK(anyNonZero);
    CHECK(nt::GetRandomBytes(nullptr, 8).error == Error::InvalidArgument);
    Result<Size> emptyRandom = nt::GetRandomBytes(nullptr, 0);
    CHECK(!emptyRandom.HasError());
    CHECK(emptyRandom.value == 0);

    nt::ThreadId childId = 0;
    std::thread idThread([&childId] {
        childId = nt::CurrentThreadId();
    });
    idThread.join();
    CHECK(childId > 0);
    CHECK(childId != mainId);

    // Futex word operations.
    nt::Futex word;
    CHECK(word.Value() == 0);
    word.SetValue(5);
    CHECK(word.Value() == 5);
    CHECK(word.Exchange(7) == 5);
    CHECK(word.Value() == 7);
    Uint32 expected = 7;
    CHECK(word.CompareExchange(expected, 9));
    CHECK(word.Value() == 9);
    expected = 100;
    CHECK(!word.CompareExchange(expected, 11));
    CHECK(expected == 9);
    CHECK(word.Value() == 9);
    CHECK(word.FetchAdd(3) == 9);
    CHECK(word.Value() == 12);

    // Mismatch and timeout paths.
    nt::Futex mismatchWord;
    mismatchWord.SetValue(1);
    const Error mismatch = mismatchWord.Wait(0);
#if FTL_NT_LINUX
    CHECK(mismatch == Error::WouldBlock);
#else
    CHECK(mismatch == Error::None || mismatch == Error::WouldBlock);
#endif
    const auto waitStart = std::chrono::steady_clock::now();
    const Error timeoutError = mismatchWord.WaitFor(1, 10000000);
    const auto waitEnd = std::chrono::steady_clock::now();
    CHECK(timeoutError == Error::TimedOut);
    CHECK((std::chrono::duration<double, std::milli>(waitEnd - waitStart)
               .count() >= 5.0));
    CHECK(mismatchWord.WaitFor(0, 1000000) == Error::WouldBlock);
    nt::Futex zeroFutex;
    CHECK(zeroFutex.WaitFor(0, 0) == Error::TimedOut);

    // Cross-thread wakeup.
    nt::Futex wakeWord;
    std::atomic<int> wakeError{-1};
    std::atomic<bool> started{false};
    std::thread waiter([&wakeWord, &wakeError, &started] {
        started.store(true, std::memory_order_release);
        const Error error = wakeWord.Wait(0);
        wakeError.store(static_cast<int>(error), std::memory_order_release);
    });
    while (!started.load(std::memory_order_acquire)) {
        std::this_thread::yield();
    }
    (void)nt::SleepNs(2000000);
    wakeWord.SetValue(1);
    (void)wakeWord.WakeOne();
    waiter.join();
    const int observedWake = wakeError.load(std::memory_order_acquire);
    CHECK(observedWake == static_cast<int>(Error::None) ||
          observedWake == static_cast<int>(Error::WouldBlock));
    CHECK(wakeWord.Value() == 1);
    (void)wakeWord.WakeAll();
    CHECK(nt::FutexWait(nullptr, 0).error == Error::InvalidArgument);
    CHECK(nt::FutexWake(nullptr, 1).error == Error::InvalidArgument);

#if FTL_NT_LINUX
    alignas(64) std::atomic<Uint32> rawWord{0};
    Uint32* const rawAddress = reinterpret_cast<Uint32*>(&rawWord);
    nt::Timespec rawTimeout;
    rawTimeout.seconds = 0;
    rawTimeout.nanoseconds = 0;
    rawWord.store(1, std::memory_order_relaxed);
    CHECK(nt::FutexWait(rawAddress, 1, &rawTimeout).error == Error::TimedOut);
#endif
}

void TestMutexAndCondition() {
    nt::Mutex mutex;
    mutex.lock();
    CHECK(!mutex.try_lock());
    mutex.unlock();
    CHECK(mutex.try_lock());
    mutex.unlock();
    {
        nt::LockGuard guard(mutex);
        CHECK(!mutex.try_lock());
    }
    CHECK(mutex.try_lock());
    mutex.unlock();

    nt::Mutex moveSource;
    moveSource.lock();
    moveSource.unlock();
    nt::Mutex moveTarget(static_cast<nt::Mutex&&>(moveSource));
    moveTarget.lock();
    moveTarget.unlock();
    nt::Mutex moveAssigned;
    moveAssigned = static_cast<nt::Mutex&&>(moveTarget);
    moveAssigned.lock();
    moveAssigned.unlock();

    constexpr int threadCount = 4;
    constexpr int perThread = 40000;
    Uint64 counter = 0;
    std::thread workers[threadCount];
    for (int t = 0; t < threadCount; ++t) {
        workers[t] = std::thread([&mutex, &counter] {
            for (int i = 0; i < perThread; ++i) {
                nt::LockGuard guard(mutex);
                ++counter;
            }
        });
    }
    for (int t = 0; t < threadCount; ++t) {
        workers[t].join();
    }
    CHECK(counter == static_cast<Uint64>(threadCount) * perThread);

    // Contended try_lock loop also exercises the wait/wake slow path.
    Uint64 tryCounter = 0;
    std::atomic<int> failures{0};
    std::thread tryWorkers[threadCount];
    for (int t = 0; t < threadCount; ++t) {
        tryWorkers[t] = std::thread([&mutex, &tryCounter, &failures] {
            for (int i = 0; i < 10000; ++i) {
                while (!mutex.try_lock()) {
                    nt::Yield();
                }
                ++tryCounter;
                mutex.unlock();
            }
            failures.fetch_add(0, std::memory_order_relaxed);
        });
    }
    for (int t = 0; t < threadCount; ++t) {
        tryWorkers[t].join();
    }
    CHECK(tryCounter == static_cast<Uint64>(threadCount) * 10000);
    CHECK(failures.load(std::memory_order_relaxed) == 0);

    // Condition variable notification.
    nt::ConditionVariable condition;
    bool ready = false;
    std::thread waiter([&mutex, &condition, &ready] {
        mutex.lock();
        while (!ready) {
            condition.Wait(mutex);
        }
        mutex.unlock();
    });
    (void)nt::SleepNs(2000000);
    mutex.lock();
    ready = true;
    mutex.unlock();
    condition.NotifyOne();
    waiter.join();
    CHECK(ready);

    // Condition variable timed wait returns with the mutex reacquired.
    mutex.lock();
    const auto cvStart = std::chrono::steady_clock::now();
    const Error cvTimeout = condition.WaitFor(mutex, 10000000);
    const auto cvEnd = std::chrono::steady_clock::now();
    CHECK(cvTimeout == Error::TimedOut);
    CHECK((std::chrono::duration<double, std::milli>(cvEnd - cvStart)
               .count() >= 5.0));
    CHECK(!mutex.try_lock());
    mutex.unlock();
    CHECK(condition.WaitFor(mutex, 0) == Error::TimedOut);
    mutex.unlock();
}

void TestNativeAllocatorBasics() {
    nt::NativeAllocator allocator;
    nt::NativeAllocator::Stats stats = allocator.GetStats();
    CHECK(stats.allocations == 0);
    CHECK(stats.deallocations == 0);
    CHECK(stats.failedAllocations == 0);
    CHECK(stats.doubleFrees == 0);
    CHECK(stats.liveSmallBlocks == 0);
    CHECK(stats.liveLargeBlocks == 0);
    CHECK(stats.liveSmallBytes == 0);
    CHECK(stats.liveLargeBytes == 0);
    CHECK(stats.slabCount == 0);
    CHECK(stats.mappedBytes == 0);
    CHECK(allocator.IsEmpty());
    CHECK(allocator.LiveBytes() == 0);

    CHECK(nt::NativeAllocator::ClassifySize(0) == 0);
    CHECK(nt::NativeAllocator::ClassifySize(1) == 0);
    CHECK(nt::NativeAllocator::ClassifySize(16) == 0);
    CHECK(nt::NativeAllocator::ClassifySize(17) == 1);
    CHECK(nt::NativeAllocator::ClassifySize(4096) ==
          nt::NativeAllocator::kSizeClassCount - 1);
    CHECK(nt::NativeAllocator::ClassifySize(4097) ==
          nt::NativeAllocator::kLargeClass);
    for (Uint32 cls = 0; cls < nt::NativeAllocator::kSizeClassCount; ++cls) {
        const Size usable = nt::NativeAllocator::UsableSizeForClass(cls);
        CHECK(usable > 0);
        CHECK(nt::NativeAllocator::ClassifySize(usable) == cls);
    }
    CHECK(nt::NativeAllocator::UsableSizeForClass(nt::NativeAllocator::kLargeClass) ==
          0);

    // Alignment and basic live/dead patterns.
    const Size alignments[] = {16, 32, 64, 256, 4096};
    const Size sizes[] = {0, 1, 15, 16, 17, 63, 64, 100, 1000, 4096, 4097, 10000};
    for (Size alignment : alignments) {
        for (Size size : sizes) {
            Uint8* pointer = static_cast<Uint8*>(
                allocator.Allocate(size, alignment));
            CHECK(pointer != nullptr);
            CHECK((reinterpret_cast<UintPtr>(pointer) % alignment) == 0);
            if (size > 0) {
                FillPattern(pointer, size, static_cast<Uint8>(size + alignment));
                CHECK(CheckPattern(pointer, size,
                                   static_cast<Uint8>(size + alignment)));
            }
            allocator.Deallocate(pointer);
        }
    }
    stats = allocator.GetStats();
    CHECK(stats.liveSmallBlocks == 0);
    CHECK(stats.liveLargeBlocks == 0);
    CHECK(stats.liveSmallBytes == 0);
    CHECK(stats.liveLargeBytes == 0);
    CHECK(stats.deallocations == stats.allocations);
    CHECK(allocator.IsEmpty());

    // Zeroing across classes and direct mappings.
    for (Uint32 cls = 0; cls < nt::NativeAllocator::kSizeClassCount; ++cls) {
        const Size usable = nt::NativeAllocator::UsableSizeForClass(cls);
        Uint8* dirty = static_cast<Uint8*>(allocator.Allocate(usable));
        CHECK(dirty != nullptr);
        for (Size i = 0; i < usable; ++i) {
            dirty[i] = 0xCC;
        }
        allocator.Deallocate(dirty);
    }
    const Size zeroSizes[] = {17, 100, 1000, 4096, 8192};
    for (Size size : zeroSizes) {
        Uint8* zeroed = static_cast<Uint8*>(
            allocator.AllocateZeroed(size, size > 4096 ? 64 : 16));
        CHECK(zeroed != nullptr);
        for (Size i = 0; i < size; ++i) {
            CHECK(zeroed[i] == 0);
        }
        FillPattern(zeroed, size, 9);
        allocator.Deallocate(zeroed);
    }

    // Every size class works and slabs are reused after free.
    for (Uint32 cls = 0; cls < nt::NativeAllocator::kSizeClassCount; ++cls) {
        const Size usable = nt::NativeAllocator::UsableSizeForClass(cls);
        void* pointer = allocator.Allocate(usable);
        CHECK(pointer != nullptr);
        CHECK(nt::NativeAllocator::ClassifySize(usable) == cls);
        allocator.Deallocate(pointer);
    }
    const Uint64 slabBaseline = allocator.GetStats().slabCount;
    CHECK(slabBaseline > 0);
    for (Uint32 cls = 0; cls < nt::NativeAllocator::kSizeClassCount; ++cls) {
        const Size usable = nt::NativeAllocator::UsableSizeForClass(cls);
        void* pointer = allocator.Allocate(usable);
        CHECK(pointer != nullptr);
        allocator.Deallocate(pointer);
    }
    CHECK(allocator.GetStats().slabCount >= slabBaseline);

    // Large mapping accounting.
    Uint8* large = static_cast<Uint8*>(allocator.Allocate(1u << 20));
    CHECK(large != nullptr);
    stats = allocator.GetStats();
    CHECK(stats.liveLargeBlocks == 1);
    CHECK(stats.liveLargeBytes == (1u << 20));
    CHECK(stats.mappedBytes >= (1u << 20));
    FillPattern(large, 1u << 20, 77);
    CHECK(CheckPattern(large, 1u << 20, 77));
    allocator.Deallocate(large);
    stats = allocator.GetStats();
    CHECK(stats.liveLargeBlocks == 0);
    CHECK(stats.liveLargeBytes == 0);
    CHECK(stats.liveSmallBlocks == 0);
    CHECK(allocator.IsEmpty());

    // Overflow and invalid alignment checks.
    const Uint64 failedBefore = allocator.GetStats().failedAllocations;
    CHECK(allocator.Allocate(SizeMax) == nullptr);
    CHECK(allocator.Allocate(SizeMax - 100) == nullptr);
    CHECK(allocator.Allocate(100, 24) == nullptr);
    CHECK(allocator.Allocate(100, static_cast<Size>(1) << 63) == nullptr);
    CHECK(allocator.GetStats().failedAllocations >= failedBefore + 4);
    CHECK(allocator.IsEmpty());
}

void TestNativeAllocatorReallocate() {
    nt::NativeAllocator allocator;

    // Small shrink within usable size keeps the pointer.
    Uint8* small = static_cast<Uint8*>(allocator.Allocate(64));
    CHECK(small != nullptr);
    FillPattern(small, 64, 3);
    Uint8* shrunk = static_cast<Uint8*>(allocator.Reallocate(small, 48));
    CHECK(shrunk == small);
    CHECK(CheckPattern(shrunk, 48, 3));
    allocator.Deallocate(shrunk);

    // Small -> small growth copies bytes.
    Uint8* grow = static_cast<Uint8*>(allocator.Allocate(24));
    CHECK(grow != nullptr);
    FillPattern(grow, 24, 13);
    grow = static_cast<Uint8*>(allocator.Reallocate(grow, 200));
    CHECK(grow != nullptr);
    CHECK(CheckPattern(grow, 24, 13));
    FillPattern(grow, 200, 13);

    // Small -> large -> small copies preserved prefix.
    Uint8* large = static_cast<Uint8*>(allocator.Reallocate(grow, 20000));
    CHECK(large != nullptr);
    CHECK(CheckPattern(large, 200, 13));
    FillPattern(large, 20000, 19);
    Uint8* smallAgain = static_cast<Uint8*>(
        allocator.Reallocate(large, 128, 32));
    CHECK(smallAgain != nullptr);
    CHECK((reinterpret_cast<UintPtr>(smallAgain) % 32) == 0);
    CHECK(CheckPattern(smallAgain, 128, 19));
    allocator.Deallocate(smallAgain);

    // NULL and zero-size reallocation semantics.
    Uint8* fromNull = static_cast<Uint8*>(allocator.Reallocate(nullptr, 80));
    CHECK(fromNull != nullptr);
    FillPattern(fromNull, 80, 7);
    CHECK(allocator.Reallocate(fromNull, 0) == nullptr);
    CHECK(allocator.IsEmpty());

    // Failed reallocation preserves the original block and contents.
    Uint8* keep = static_cast<Uint8*>(allocator.Allocate(100));
    CHECK(keep != nullptr);
    FillPattern(keep, 100, 31);
    CHECK(allocator.Reallocate(keep, SizeMax) == nullptr);
    CHECK(CheckPattern(keep, 100, 31));
    CHECK(allocator.Reallocate(keep, 200, 24) == nullptr);
    CHECK(CheckPattern(keep, 100, 31));
    allocator.Deallocate(keep);
    CHECK(allocator.IsEmpty());

    // Large in-place shrink keeps the pointer and updates stats.
    Uint8* big = static_cast<Uint8*>(allocator.Allocate(1u << 20));
    CHECK(big != nullptr);
    FillPattern(big, 4096, 55);
    Uint8* bigShrunk = static_cast<Uint8*>(allocator.Reallocate(big, 4096));
    CHECK(bigShrunk == big);
    CHECK(CheckPattern(bigShrunk, 4096, 55));
    CHECK(allocator.GetStats().liveLargeBytes == 4096);
    allocator.Deallocate(bigShrunk);
    CHECK(allocator.IsEmpty());
    CHECK(allocator.GetStats().liveLargeBytes == 0);
}

void TestNativeAllocatorDoubleFree() {
    nt::NativeAllocator allocator;

    void* small = allocator.Allocate(128);
    CHECK(small != nullptr);
    allocator.Deallocate(small);
    CHECK(allocator.GetStats().liveSmallBlocks == 0);
    const Uint64 doubleFreeBefore = allocator.GetStats().doubleFrees;
    allocator.Deallocate(small);
    CHECK(allocator.GetStats().doubleFrees == doubleFreeBefore + 1);
    CHECK(allocator.GetStats().liveSmallBlocks == 0);
    void* reusedSmall = allocator.Allocate(128);
    CHECK(reusedSmall != nullptr);
    allocator.Deallocate(reusedSmall);

    void* large = allocator.Allocate(1u << 20);
    CHECK(large != nullptr);
    allocator.Deallocate(large);
    CHECK(allocator.GetStats().liveLargeBlocks == 0);
    const Uint64 largeDoubleBefore = allocator.GetStats().doubleFrees;
    allocator.Deallocate(large);
    CHECK(allocator.GetStats().doubleFrees == largeDoubleBefore + 1);
    CHECK(allocator.GetStats().liveLargeBlocks == 0);

    // Allocating and freeing the same large size again must not be mistaken
    // for a double free even if the OS reuses the address.
    void* largeAgain = allocator.Allocate(1u << 20);
    CHECK(largeAgain != nullptr);
    allocator.Deallocate(largeAgain);
    CHECK(allocator.GetStats().liveLargeBlocks == 0);
    CHECK(allocator.GetStats().doubleFrees == largeDoubleBefore + 1);

    const Uint64 allocationsBefore = allocator.GetStats().allocations;
    const Uint64 doubleBeforeNull = allocator.GetStats().doubleFrees;
    allocator.Deallocate(nullptr);
    CHECK(allocator.GetStats().allocations == allocationsBefore);
    CHECK(allocator.GetStats().doubleFrees == doubleBeforeNull);

    // Reallocation of a freed pointer is rejected safely.
    CHECK(allocator.Reallocate(small, 256) == nullptr);
    CHECK(allocator.GetStats().doubleFrees >= doubleBeforeNull + 1);
    CHECK(allocator.IsEmpty());
}

void TestNativeAllocatorThreadsAndMove() {
    {
        nt::NativeAllocator shared;
        constexpr int threadCount = 4;
        constexpr int iterations = 12000;
        std::atomic<Uint64> failures{0};
        std::thread workers[threadCount];
        for (int t = 0; t < threadCount; ++t) {
            workers[t] = std::thread([&shared, &failures, t] {
                unsigned int seed = static_cast<unsigned int>(t * 7919 + 17);
                for (int i = 0; i < iterations; ++i) {
                    seed = seed * 1664525u + 1013904223u;
                    const Uint32 selector = seed >> 8;
                    Size size = 0;
                    Size alignment = 16;
                    if ((selector % 23u) == 0u) {
                        size = 4096;
                        alignment = 64;
                    } else if ((selector % 101u) == 0u) {
                        size = 128 * 1024;
                        alignment = 16;
                    } else {
                        size = static_cast<Size>(selector % 4200u) + 1;
                        alignment = (selector & 1u) != 0u ? 64 : 16;
                    }
                    Uint8* pointer =
                        static_cast<Uint8*>(shared.Allocate(size, alignment));
                    if (pointer == nullptr) {
                        failures.fetch_add(1, std::memory_order_relaxed);
                        continue;
                    }
                    if ((reinterpret_cast<UintPtr>(pointer) % alignment) != 0) {
                        failures.fetch_add(1, std::memory_order_relaxed);
                    }
                    const Uint8 seedByte = static_cast<Uint8>(t * 31 + i);
                    if (size >= 32) {
                        FillPattern(pointer, 32, seedByte);
                        if (!CheckPattern(pointer, 32, seedByte)) {
                            failures.fetch_add(1, std::memory_order_relaxed);
                        }
                    }
                    if ((selector % 17u) == 0u) {
                        const Size grown = size + 96;
                        Uint8* resized = static_cast<Uint8*>(
                            shared.Reallocate(pointer, grown, 16));
                        if (resized == nullptr) {
                            failures.fetch_add(1, std::memory_order_relaxed);
                            shared.Deallocate(pointer);
                            continue;
                        }
                        if (size >= 32 &&
                            !CheckPattern(resized, 32, seedByte)) {
                            failures.fetch_add(1, std::memory_order_relaxed);
                        }
                        shared.Deallocate(resized);
                    } else {
                        shared.Deallocate(pointer);
                    }
                }
            });
        }
        for (int t = 0; t < threadCount; ++t) {
            workers[t].join();
        }
        CHECK(failures.load(std::memory_order_relaxed) == 0);
        const nt::NativeAllocator::Stats stats = shared.GetStats();
        CHECK(stats.liveSmallBlocks == 0);
        CHECK(stats.liveLargeBlocks == 0);
        CHECK(stats.liveSmallBytes == 0);
        CHECK(stats.liveLargeBytes == 0);
        CHECK(stats.deallocations == stats.allocations);
        CHECK(stats.doubleFrees == 0);
        CHECK(shared.IsEmpty());

        // Cross-thread deallocation of blocks allocated by the main thread.
        constexpr int crossCount = 64;
        void* blocks[crossCount] = {};
        for (int i = 0; i < crossCount; ++i) {
            const Size size = (i % 2 == 0) ? 128 : 8192;
            blocks[i] = shared.Allocate(size);
            CHECK(blocks[i] != nullptr);
        }
        std::thread crossWorkers[threadCount];
        for (int t = 0; t < threadCount; ++t) {
            crossWorkers[t] = std::thread([&shared, &blocks, t] {
                for (int i = t; i < crossCount; i += threadCount) {
                    shared.Deallocate(blocks[i]);
                }
            });
        }
        for (int t = 0; t < threadCount; ++t) {
            crossWorkers[t].join();
        }
        CHECK(shared.IsEmpty());
        CHECK(shared.GetStats().liveSmallBlocks == 0);
        CHECK(shared.GetStats().liveLargeBlocks == 0);
    }

    // Move semantics transfer ownership and leave the source reusable.
    nt::NativeAllocator sourceAllocator;
    void* movedBlock = sourceAllocator.Allocate(512);
    CHECK(movedBlock != nullptr);
    nt::NativeAllocator destinationAllocator(
        static_cast<nt::NativeAllocator&&>(sourceAllocator));
    CHECK(sourceAllocator.IsEmpty());
    CHECK(destinationAllocator.GetStats().liveSmallBlocks == 1);
    destinationAllocator.Deallocate(movedBlock);
    CHECK(destinationAllocator.IsEmpty());
    void* sourceBlock = sourceAllocator.Allocate(64);
    CHECK(sourceBlock != nullptr);
    sourceAllocator.Deallocate(sourceBlock);
    CHECK(sourceAllocator.IsEmpty());

    nt::NativeAllocator assignSource;
    void* assignBlock = assignSource.Allocate(256);
    CHECK(assignBlock != nullptr);
    nt::NativeAllocator assignTarget;
    void* discarded = assignTarget.Allocate(30000);
    CHECK(discarded != nullptr);
    assignTarget = static_cast<nt::NativeAllocator&&>(assignSource);
    CHECK(assignSource.IsEmpty());
    CHECK(assignTarget.GetStats().liveSmallBlocks == 1);
    assignTarget.Deallocate(assignBlock);
    CHECK(assignTarget.IsEmpty());

    // Live allocations are reclaimed by the destructor without sanitizer leaks.
    {
        nt::NativeAllocator scoped;
        void* leakedSmall = scoped.Allocate(128);
        void* leakedLarge = scoped.Allocate(1u << 20);
        CHECK(leakedSmall != nullptr);
        CHECK(leakedLarge != nullptr);
        static_cast<Uint8*>(leakedSmall)[0] = 1;
        static_cast<Uint8*>(leakedLarge)[0] = 2;
    }
}

} // namespace

int main() {
    RunGroup("platform", TestPlatform);
    RunGroup("linux raw syscalls", TestLinuxRawSyscalls);
    RunGroup("portable memory", TestPortableMemory);
    RunGroup("portable thread and futex", TestPortableThreadAndFutex);
    RunGroup("mutex and condition", TestMutexAndCondition);
    RunGroup("allocator basics", TestNativeAllocatorBasics);
    RunGroup("allocator reallocate", TestNativeAllocatorReallocate);
    RunGroup("allocator double free", TestNativeAllocatorDoubleFree);
    RunGroup("allocator threads and move", TestNativeAllocatorThreadsAndMove);
    std::printf("NtTest: %d checks passed\n", gChecks.load());
    return 0;
}
