#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE 1
#endif

#include "allocator.hpp"

#if defined(FTL_ALLOC_FREESTANDING)
#define FTL_PLATFORM_NONE 1
#elif defined(_WIN32)
#define FTL_PLATFORM_WINDOWS 1
#elif defined(__unix__) || defined(__APPLE__)
#define FTL_PLATFORM_POSIX 1
#else
#define FTL_PLATFORM_NONE 1
#endif

#include "sys.hpp"
#if defined(FTL_PLATFORM_WINDOWS)
#ifndef NOMINMAX
#define NOMINMAX 1
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN 1
#endif
#include <windows.h>
#elif defined(FTL_PLATFORM_POSIX)
#include <sys/mman.h>
#include <unistd.h>
#endif

#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#endif

#if defined(__linux__) && defined(MREMAP_MAYMOVE)
#define FTL_HAVE_MREMAP 1
#endif

namespace ftl {
namespace detail {

constexpr Uint32 kSegmentMagic = 0x5345474Du;
constexpr Uint32 kLargeMagic = 0x4C415247u;
constexpr Uint32 kLargeFreedMagic = 0x4C415246u;
constexpr Size kDecommitThreshold = Size{1} << 20;
constexpr Uint32 kLargeCachedMagic = 0x4C415243u;
#if !FTL_ALLOC_DEBUG
constexpr Size kLargeCacheMaxEntries = 64;
#endif
#if FTL_ALLOC_DEBUG
constexpr Uint32 kDebugLiveMagic = 0xA110CA7Eu;
constexpr Uint32 kDebugFreedMagic = 0xF4EEDBEEu;
constexpr Uint64 kDebugGuard = 0xDEADBEEFCAFEBABEull;
constexpr Uint64 kDebugCanary = 0xC0DEC0DEC0DEC0DEull;
constexpr int kAllocFill = 0xCD;
constexpr int kFreeFill = 0xDD;
#endif

struct PlatformState {
    bool Ready;
    bool UseHooks;
    bool NeedsCommit;
    bool Locked;
    Size PageSize;
    PlatformHooks Hooks;
};

PlatformState gPlatform = {};
AllocErrorHook gErrorHook = nullptr;

namespace {

struct TextBuffer {
    char Data[256];
    Size Length;
};

void AppendChar(TextBuffer& out, char value) noexcept {
    if (out.Length < sizeof(out.Data)) {
        out.Data[out.Length] = value;
        ++out.Length;
    }
}

void AppendText(TextBuffer& out, const char* text) noexcept {
    if (text == nullptr) {
        return;
    }
    while (*text != '\0') {
        AppendChar(out, *text);
        ++text;
    }
}

void AppendSize(TextBuffer& out, Size value) noexcept {
    if (value == 0) {
        AppendChar(out, '0');
        return;
    }
    char digits[32];
    Size count = 0;
    while (value != 0) {
        digits[count] = static_cast<char>('0' + static_cast<int>(value % 10));
        ++count;
        value /= 10;
    }
    while (count != 0) {
        --count;
        AppendChar(out, digits[count]);
    }
}

void AppendHex(TextBuffer& out, UintPtr value) noexcept {
    static constexpr char kDigits[] = "0123456789abcdef";
    int shift = static_cast<int>(sizeof(UintPtr) * 8) - 4;
    while (shift > 0 && ((value >> static_cast<unsigned>(shift)) & 0xFu) == 0) {
        shift -= 4;
    }
    for (; shift >= 0; shift -= 4) {
        const Size index = static_cast<Size>(
            (value >> static_cast<unsigned>(shift)) & 0xFu);
        AppendChar(out, kDigits[index]);
    }
}

bool IsFatal(AllocErrorCode code) noexcept {
    return code == AllocErrorCode::InvalidPointer ||
           code == AllocErrorCode::DoubleFree ||
           code == AllocErrorCode::BufferOverflow ||
           code == AllocErrorCode::CorruptMetadata;
}

[[noreturn]] void FtlAbort() noexcept {
#if defined(FTL_ALLOC_ABORT)
    FTL_ALLOC_ABORT();
#elif defined(_MSC_VER) && !defined(__clang__)
    __debugbreak();
    for (;;) {
    }
#elif defined(__GNUC__) || defined(__clang__)
    __builtin_trap();
#else
    for (;;) {
    }
#endif
}

Size NativePageSize() noexcept {
#if defined(FTL_PLATFORM_WINDOWS)
    SYSTEM_INFO info{};
    GetSystemInfo(&info);
    return static_cast<Size>(info.dwPageSize);
#elif defined(FTL_PLATFORM_POSIX)
    const long value = sysconf(_SC_PAGESIZE);
    return value > 0 ? static_cast<Size>(value) : static_cast<Size>(4096);
#else
    return 4096;
#endif
}

void* NativeReserve(Size bytes) noexcept {
#if defined(FTL_PLATFORM_WINDOWS)
    return VirtualAlloc(nullptr, bytes, MEM_RESERVE, PAGE_READWRITE);
#elif defined(FTL_PLATFORM_POSIX)
#if FTL_SYS_RAW_LINUX && !FTL_SYS_TSAN
    const int flags = ftl::sys::MapPrivate | ftl::sys::MapAnonymous |
                      ftl::sys::MapNoReserve;
    const long result = ftl::sys::MmapRaw(
        nullptr, bytes, ftl::sys::ProtRead | ftl::sys::ProtWrite,
        flags, -1, 0);
    if (result < 0) {
        return nullptr;
    }
    return reinterpret_cast<void*>(result);
#else
    int flags = MAP_PRIVATE;
#if defined(MAP_ANONYMOUS)
    flags |= MAP_ANONYMOUS;
#elif defined(MAP_ANON)
    flags |= MAP_ANON;
#else
    return nullptr;
#endif
#if defined(MAP_NORESERVE)
    flags |= MAP_NORESERVE;
#endif
    void* pointer = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, flags, -1, 0);
    return pointer == MAP_FAILED ? nullptr : pointer;
#endif
#else
    (void)bytes;
    return nullptr;
#endif
}

bool NativeCommit(void* pointer, Size bytes) noexcept {
#if defined(FTL_PLATFORM_WINDOWS)
    return VirtualAlloc(pointer, bytes, MEM_COMMIT, PAGE_READWRITE) != nullptr;
#else
    (void)pointer;
    (void)bytes;
    return true;
#endif
}

void NativeDecommit(void* pointer, Size bytes) noexcept {
#if defined(FTL_PLATFORM_WINDOWS)
    VirtualFree(pointer, bytes, MEM_DECOMMIT);
#elif defined(FTL_PLATFORM_POSIX)
#if FTL_SYS_RAW_LINUX && !FTL_SYS_TSAN
    (void)ftl::sys::MadviseRaw(pointer, bytes, ftl::sys::AdvDontNeed);
#elif defined(MADV_DONTNEED)
    madvise(pointer, bytes, MADV_DONTNEED);
#else
    (void)pointer;
    (void)bytes;
#endif
#else
    (void)pointer;
    (void)bytes;
#endif
}

void NativeRelease(void* pointer, Size bytes) noexcept {
#if defined(FTL_PLATFORM_WINDOWS)
    (void)bytes;
    VirtualFree(pointer, 0, MEM_RELEASE);
#elif defined(FTL_PLATFORM_POSIX)
#if FTL_SYS_RAW_LINUX && !FTL_SYS_TSAN
    (void)ftl::sys::MunmapRaw(pointer, bytes);
#else
    munmap(pointer, bytes);
#endif
#else
    (void)pointer;
    (void)bytes;
#endif
}

void NativeWrite(const char* text, Size length) noexcept {
#if defined(FTL_PLATFORM_WINDOWS)
    HANDLE handle = GetStdHandle(STD_ERROR_HANDLE);
    if (handle == nullptr || handle == INVALID_HANDLE_VALUE) {
        return;
    }
    Size offset = 0;
    while (offset < length) {
        DWORD written = 0;
        const DWORD chunk = static_cast<DWORD>(
            (length - offset > 0x7FFFFFFFu) ? 0x7FFFFFFFu : (length - offset));
        if (!WriteFile(handle, text + offset, chunk, &written, nullptr) ||
            written == 0) {
            break;
        }
        offset += static_cast<Size>(written);
    }
#elif defined(FTL_PLATFORM_POSIX)
    Size offset = 0;
    while (offset < length) {
        const long written = ftl::sys::WriteFd(
            2, text + offset, length - offset);
        if (written < 0) {
            if (written == -ftl::sys::EINTR) {
                continue;
            }
            break;
        }
        if (written == 0) {
            break;
        }
        offset += static_cast<Size>(written);
    }
#else
    (void)text;
    (void)length;
#endif
}

void PlatformWrite(const char* text, Size length) noexcept {
    if (gPlatform.UseHooks && gPlatform.Hooks.WriteError != nullptr) {
        gPlatform.Hooks.WriteError(text, length);
        return;
    }
    NativeWrite(text, length);
}

void DefaultErrorHook(const AllocErrorInfo& info) noexcept {
    TextBuffer out;
    out.Length = 0;
    AppendText(out, "[ftl::alloc] ");
    AppendText(out, info.Message != nullptr ? info.Message : "error");
    if (info.Pointer != nullptr) {
        AppendText(out, " ptr=0x");
        AppendHex(out, reinterpret_cast<UintPtr>(info.Pointer));
    }
    AppendText(out, " requested=");
    AppendSize(out, info.Requested);
    if (info.Actual != 0 && info.Actual != info.Requested) {
        AppendText(out, " actual=");
        AppendSize(out, info.Actual);
    }
    AppendChar(out, '\n');
    PlatformWrite(out.Data, out.Length);
    if (IsFatal(info.Code)) {
        FtlAbort();
    }
}

} // namespace

void ReportError(AllocErrorCode code, const void* pointer, Size requested,
                 Size actual, const char* message) noexcept {
    const AllocErrorInfo info{code, pointer, requested, actual, message};
    if (gErrorHook != nullptr) {
        gErrorHook(info);
        return;
    }
    DefaultErrorHook(info);
}

void EnsurePlatform() noexcept {
    if (gPlatform.Ready) {
        return;
    }
    Size page = 0;
    if (gPlatform.UseHooks && gPlatform.Hooks.PageSize != nullptr) {
        page = gPlatform.Hooks.PageSize();
    } else {
        page = NativePageSize();
    }
    if (page == 0 || !bits::IsPowerOfTwo(page)) {
        ReportError(AllocErrorCode::BadArgument, nullptr, page, 0,
                    "platform page size must be a nonzero power of two");
        page = 4096;
    }
    gPlatform.PageSize = page;
#if defined(FTL_PLATFORM_WINDOWS)
    gPlatform.NeedsCommit =
        !gPlatform.UseHooks || gPlatform.Hooks.Commit != nullptr;
#else
    gPlatform.NeedsCommit =
        gPlatform.UseHooks && gPlatform.Hooks.Commit != nullptr;
#endif
    gPlatform.Ready = true;
    gPlatform.Locked = true;
}

void SetPlatformHooks(const PlatformHooks* hooks) noexcept {
    if (gPlatform.Locked) {
        ReportError(AllocErrorCode::BadArgument, nullptr, 0, 0,
                    "platform hooks must be set before the first allocation");
        return;
    }
    if (hooks != nullptr) {
        gPlatform.Hooks = *hooks;
        gPlatform.UseHooks = true;
    } else {
        gPlatform.Hooks = PlatformHooks{};
        gPlatform.UseHooks = false;
    }
    gPlatform.Ready = false;
    gPlatform.NeedsCommit = false;
}

Size PlatformPageSize() noexcept {
    EnsurePlatform();
    return gPlatform.PageSize;
}

bool PlatformNeedsCommit() noexcept {
    EnsurePlatform();
    return gPlatform.NeedsCommit;
}

bool PlatformUsesHooks() noexcept {
    EnsurePlatform();
    return gPlatform.UseHooks;
}

bool PlatformCanDecommit() noexcept {
    EnsurePlatform();
    if (gPlatform.UseHooks) {
        return gPlatform.Hooks.Decommit != nullptr;
    }
#if defined(FTL_PLATFORM_WINDOWS)
    return true;
#elif defined(FTL_PLATFORM_POSIX)
    return true;
#else
    return false;
#endif
}

void* PlatformReserve(Size bytes) noexcept {
    EnsurePlatform();
    if (gPlatform.UseHooks) {
        return gPlatform.Hooks.Reserve != nullptr ? gPlatform.Hooks.Reserve(bytes)
                                                  : nullptr;
    }
    return NativeReserve(bytes);
}

bool PlatformCommit(void* pointer, Size bytes) noexcept {
    EnsurePlatform();
    if (gPlatform.UseHooks) {
        return gPlatform.Hooks.Commit != nullptr
                   ? gPlatform.Hooks.Commit(pointer, bytes)
                   : true;
    }
    return NativeCommit(pointer, bytes);
}

void PlatformDecommit(void* pointer, Size bytes) noexcept {
    if (gPlatform.UseHooks) {
        if (gPlatform.Hooks.Decommit != nullptr) {
            gPlatform.Hooks.Decommit(pointer, bytes);
        }
        return;
    }
    NativeDecommit(pointer, bytes);
}

void PlatformRelease(void* pointer, Size bytes) noexcept {
    if (pointer == nullptr) {
        return;
    }
    if (gPlatform.UseHooks) {
        if (gPlatform.Hooks.Release != nullptr) {
            gPlatform.Hooks.Release(pointer, bytes);
        }
        return;
    }
    NativeRelease(pointer, bytes);
}

Size DefaultArenaBytes() noexcept {
    if (sizeof(void*) >= 8) {
        return Size{4} << 30;
    }
    return Size{256} << 20;
}

Size DefaultLargeCacheBytes() noexcept {
    if (sizeof(void*) >= 8) {
        return Size{64} << 20;
    }
    return Size{16} << 20;
}

#if FTL_ALLOC_DEBUG
constexpr Uint32 kRecentFreedLargeSlots = 256;

void RememberFreedLarge(State& state, const void* pointer) noexcept {
    state.RecentFreedLarge[state.RecentFreedLargeNext] = pointer;
    state.RecentFreedLargeNext =
        (state.RecentFreedLargeNext + 1) % kRecentFreedLargeSlots;
}

void ForgetFreedLarge(State& state, const void* pointer) noexcept {
    for (Uint32 i = 0; i < kRecentFreedLargeSlots; ++i) {
        if (state.RecentFreedLarge[i] == pointer) {
            state.RecentFreedLarge[i] = nullptr;
        }
    }
}

bool IsRecentlyFreedLarge(const State& state, const void* pointer) noexcept {
    for (Uint32 i = 0; i < kRecentFreedLargeSlots; ++i) {
        if (state.RecentFreedLarge[i] == pointer) {
            return true;
        }
    }
    return false;
}
#endif

Size DefaultSlack(Size total, Size page) noexcept {
    Size slack = total / 2;
    if (slack < page) {
        slack = page;
    }
    const Size maxSlack = Size{64} << 20;
    if (slack > maxSlack) {
        slack = maxSlack;
    }
    return slack;
}

bool EnsureArenaCommitted(State& state, Arena* arena, Size end) noexcept {
    if (end <= arena->Committed) {
        return true;
    }
    if (!PlatformNeedsCommit()) {
        arena->Committed = arena->Reserved;
        return true;
    }
    Size target = bits::AlignUp(end, state.PageSize);
    if (target > arena->Reserved) {
        target = arena->Reserved;
    }
    if (target <= arena->Committed) {
        return true;
    }
    if (!PlatformCommit(arena->Base + arena->Committed,
                        target - arena->Committed)) {
        return false;
    }
    arena->Committed = target;
    return true;
}

bool CommitLarge(State& state, LargeHeader* header, Size newLive) noexcept {
    Size target = bits::AlignUp(newLive, state.PageSize);
    if (target < newLive) {
        return false;
    }
    if (target > header->Reserved) {
        target = header->Reserved;
    }
    if (target <= header->Committed) {
        return true;
    }
    if (PlatformNeedsCommit()) {
        if (!PlatformCommit(
                reinterpret_cast<void*>(header->Base + header->Committed),
                target - header->Committed)) {
            return false;
        }
    }
    header->Committed = target;
    return true;
}

void DecommitLargeTail(State& state, LargeHeader* header, Size newLive) noexcept {
    if (!PlatformCanDecommit()) {
        return;
    }
    const Size target = bits::AlignUp(newLive, state.PageSize);
    if (target >= header->Committed) {
        return;
    }
    if (header->Committed - target < kDecommitThreshold) {
        return;
    }
    PlatformDecommit(reinterpret_cast<void*>(header->Base + target),
                     header->Committed - target);
    header->Committed = target;
}

bool SetLargeLive(State& state, LargeHeader* header, Size newLive,
                  Size newRequested, bool allowDecommit) noexcept {
    if (newLive > header->Reserved) {
        return false;
    }
    if (newLive > header->Live) {
        if (!CommitLarge(state, header, newLive)) {
            return false;
        }
    } else if (allowDecommit && newLive < header->Live) {
        DecommitLargeTail(state, header, newLive);
    }
    header->Live = newLive;
    header->Requested = newRequested;
    return true;
}

Size LargeCapacity(const LargeHeader* header, UintPtr user, Size tail) noexcept {
    if (user < header->Base) {
        return 0;
    }
    const UintPtr base = header->Base;
    if (header->Live <= user - base) {
        return 0;
    }
    const Size capacity = header->Live - (user - base);
    return capacity > tail ? capacity - tail : 0;
}

void UnlinkLarge(State& state, LargeHeader* header) noexcept {
    if (header->Prev != nullptr) {
        header->Prev->Next = header->Next;
    } else if (state.LiveLarge == header) {
        state.LiveLarge = header->Next;
    }
    if (header->Next != nullptr) {
        header->Next->Prev = header->Prev;
    }
    header->Prev = nullptr;
    header->Next = nullptr;
}

LargeHeader* TakeCachedLarge(State& state, Size size, Size alignment,
                             Size tail) noexcept {
    LargeHeader* best = nullptr;
    Size bestReserved = 0;
    const Size headerBytes = sizeof(LargeHeader);
    for (LargeHeader* header = state.CachedLarge; header != nullptr;
         header = header->Next) {
        if (header->Magic != kLargeCachedMagic || header->Reserved == 0 ||
            header->Committed > header->Reserved ||
            header->CommitStart > header->Committed ||
            header->Alignment != alignment) {
            continue;
        }
        const UintPtr base = header->Base;
        if (base > SizeMax - headerBytes) {
            continue;
        }
        const UintPtr user = bits::AlignUp(base + headerBytes, alignment);
        if (user < base + headerBytes) {
            continue;
        }
        const Size delta = static_cast<Size>(user - base);
        if (size > SizeMax - delta || delta < headerBytes) {
            continue;
        }
        const Size withoutTail = delta + size;
        if (withoutTail > SizeMax - tail) {
            continue;
        }
        const Size live = withoutTail + tail;
        if (live > header->Reserved ||
            header->CommitStart !=
                bits::AlignDown(delta - headerBytes, state.PageSize)) {
            continue;
        }
        if (best == nullptr || header->Reserved < bestReserved) {
            best = header;
            bestReserved = header->Reserved;
        }
    }
    if (best == nullptr) {
        return nullptr;
    }
    if (best->Prev != nullptr) {
        best->Prev->Next = best->Next;
    } else {
        state.CachedLarge = best->Next;
    }
    if (best->Next != nullptr) {
        best->Next->Prev = best->Prev;
    }
    if (state.CachedLargeBytes >= best->Reserved) {
        state.CachedLargeBytes -= best->Reserved;
    } else {
        state.CachedLargeBytes = 0;
    }
    if (state.CachedLargeCount != 0) {
        state.CachedLargeCount--;
    }
    best->Prev = nullptr;
    best->Next = nullptr;
    return best;
}

void* GrowLargeMapping(State& state, LargeHeader* header, Size newLive,
                       bool allowMove) noexcept {
#if defined(FTL_HAVE_MREMAP)
    if (gPlatform.UseHooks) {
        return nullptr;
    }
    const UintPtr oldBase = header->Base;
    const Size oldReserved = header->Reserved;
    const Size oldCommitStart = header->CommitStart;
    const Size alignment = header->Alignment;
    const UintPtr oldUser = reinterpret_cast<UintPtr>(header) +
                            static_cast<UintPtr>(sizeof(LargeHeader));
    const Size delta = static_cast<Size>(oldUser - oldBase);
    Size slack = state.LargeSlack;
    if (slack == 0) {
        slack = DefaultSlack(newLive, state.PageSize);
    }
    Size newReserved = 0;
    if (newLive <= SizeMax - slack) {
        newReserved = bits::AlignUp(newLive + slack, state.PageSize);
    }
    if (newReserved < newLive) {
        newReserved = bits::AlignUp(newLive, state.PageSize);
    }
    if (newReserved < newLive || (newReserved % state.PageSize) != 0) {
        return nullptr;
    }
    if (newReserved <= oldReserved) {
        newReserved = bits::AlignUp(newLive, state.PageSize);
    }
    if (newReserved < newLive || (newReserved % state.PageSize) != 0) {
        return nullptr;
    }
    const int flags =
        (allowMove && alignment <= state.PageSize) ? MREMAP_MAYMOVE : 0;
#if FTL_SYS_RAW_LINUX && !FTL_SYS_TSAN
#if defined(__x86_64__)
    constexpr long kSysMremap = 25;
#elif defined(__aarch64__) || defined(__riscv)
    constexpr long kSysMremap = 216;
#else
    constexpr long kSysMremap = -1;
#endif
    if (kSysMremap < 0) {
        return nullptr;
    }
    const long rawMoved = ftl::sys::RawSyscall(
        kSysMremap, static_cast<long>(oldBase),
        static_cast<long>(oldReserved), static_cast<long>(newReserved),
        static_cast<long>(flags));
    if (rawMoved < 0) {
        return nullptr;
    }
    void* newBase = reinterpret_cast<void*>(rawMoved);
#else
    void* newBase = mremap(reinterpret_cast<void*>(oldBase), oldReserved,
                           newReserved, flags);
    if (newBase == MAP_FAILED) {
        return nullptr;
    }
#endif
    const UintPtr newBaseAddress = reinterpret_cast<UintPtr>(newBase);
#if FTL_ALLOC_DEBUG
    const UintPtr newUser = newBaseAddress + delta;
    ForgetFreedLarge(state, reinterpret_cast<void*>(newUser));
    if (newBaseAddress != oldBase) {
        RememberFreedLarge(state, reinterpret_cast<void*>(oldUser));
    }
#endif
    LargeHeader* newHeader = reinterpret_cast<LargeHeader*>(
        newBaseAddress + delta - static_cast<UintPtr>(sizeof(LargeHeader)));
    LargeHeader* previous = newHeader->Prev;
    LargeHeader* next = newHeader->Next;
    newHeader->Base = newBaseAddress;
    newHeader->Reserved = newReserved;
    newHeader->Live = newLive;
    newHeader->Committed = bits::AlignUp(newLive, state.PageSize);
    newHeader->CommitStart = oldCommitStart;
    newHeader->Prev = previous;
    newHeader->Next = next;
    if (previous != nullptr) {
        previous->Next = newHeader;
    } else {
        state.LiveLarge = newHeader;
    }
    if (next != nullptr) {
        next->Prev = newHeader;
    }
#if FTL_ALLOC_DEBUG
    if (state.Stats.LargeReservedBytes >= oldReserved) {
        state.Stats.LargeReservedBytes -= oldReserved;
    } else {
        state.Stats.LargeReservedBytes = 0;
    }
    state.Stats.LargeReservedBytes += newReserved;
#endif
    return reinterpret_cast<void*>(newBaseAddress + delta);
#else
    (void)state;
    (void)header;
    (void)newLive;
    (void)allowMove;
    return nullptr;
#endif
}

} // namespace detail

Heap::Heap() noexcept {
    mem::Zero(&State_, sizeof(State_));
}

Heap::Heap(const HeapConfig& config) noexcept {
    mem::Zero(&State_, sizeof(State_));
    State_.ArenaBytes = config.ArenaBytes;
    State_.LargeSlack = config.LargeSlackBytes;
    State_.LargeCacheDisabled = !config.LargeCache;
    State_.LargeCacheLimit = config.LargeCacheBytes;
}

Heap::~Heap() noexcept {
    if (!State_.Immortal) {
        ReleaseAll();
    }
}

void Heap::EnsurePlatform() noexcept {
    if (State_.PlatformReady) {
        return;
    }
    detail::EnsurePlatform();
    State_.PageSize = detail::PlatformPageSize();
    Size segmentSize = kAllocMinSegmentSize;
    while (segmentSize < State_.PageSize) {
        if (segmentSize > SizeMax / 2) {
            detail::ReportError(AllocErrorCode::OutOfMemory, nullptr,
                                State_.PageSize, 0,
                                "page size is too large for the allocator");
            return;
        }
        segmentSize <<= 1;
    }
    State_.SegmentSize = segmentSize;
    State_.SegmentMask = segmentSize - 1;
    Size arenaBytes = State_.ArenaBytes;
    if (arenaBytes == 0) {
        arenaBytes = detail::DefaultArenaBytes();
    }
    if (segmentSize > SizeMax / 4) {
        detail::ReportError(AllocErrorCode::OutOfMemory, nullptr, arenaBytes, 0,
                            "segment size is too large for the allocator");
        return;
    }
    const Size minimumArena = segmentSize * 4;
    arenaBytes = bits::AlignDown(arenaBytes, segmentSize);
    if (arenaBytes < minimumArena) {
        arenaBytes = minimumArena;
    }
    State_.ArenaBytes = arenaBytes;
#if FTL_ALLOC_DEBUG
    State_.LargeCacheDisabled = true;
    State_.LargeCacheLimit = 0;
#else
    if (!State_.LargeCacheDisabled) {
        if (State_.LargeCacheLimit == 0) {
            State_.LargeCacheLimit = detail::DefaultLargeCacheBytes();
        }
    } else {
        State_.LargeCacheLimit = 0;
    }
#endif
    State_.PlatformReady = true;
}

bool Heap::AddArena() noexcept {
    EnsurePlatform();
    if (!State_.PlatformReady) {
        return false;
    }
    const Size segmentSize = State_.SegmentSize;
    const Size pageSize = State_.PageSize;
    const Size minimumArena = segmentSize * 4;
    Size desired = State_.ArenaBytes;
    if (desired < minimumArena) {
        desired = minimumArena;
    }
    desired = bits::AlignDown(desired, segmentSize);
    while (desired >= minimumArena) {
        if (segmentSize > SizeMax - pageSize) {
            break;
        }
        const Size segmentAndPage = segmentSize + pageSize;
        if (segmentAndPage > SizeMax - sizeof(detail::Arena)) {
            break;
        }
        const Size extra = segmentAndPage + sizeof(detail::Arena);
        if (desired > SizeMax - extra) {
            break;
        }
        Size rawSize = bits::AlignUp(desired + extra, pageSize);
        if (rawSize < desired + extra || (rawSize % pageSize) != 0) {
            break;
        }
        void* raw = detail::PlatformReserve(rawSize);
        if (raw != nullptr) {
            const UintPtr rawAddress = reinterpret_cast<UintPtr>(raw);
            const UintPtr headerBytes = static_cast<UintPtr>(sizeof(detail::Arena));
            bool valid = rawAddress <= SizeMax - headerBytes;
            UintPtr baseAddress = 0;
            if (valid) {
                baseAddress = bits::AlignUp(rawAddress + headerBytes, segmentSize);
                valid = baseAddress >= rawAddress + headerBytes;
            }
            if (valid) {
                const Size prefix = static_cast<Size>(baseAddress - rawAddress);
                valid = prefix <= rawSize && desired <= rawSize - prefix;
            }
            if (valid && detail::PlatformNeedsCommit()) {
                valid = detail::PlatformCommit(raw, pageSize);
            }
            if (valid) {
                detail::Arena* arena = static_cast<detail::Arena*>(raw);
                arena->Base = reinterpret_cast<Byte*>(baseAddress);
                arena->Reserved = desired;
                arena->Used = 0;
                arena->Committed = 0;
                arena->RawBase = raw;
                arena->RawSize = rawSize;
                arena->Next = State_.Arenas;
                State_.Arenas = arena;
                if (State_.FirstArena == nullptr) {
                    State_.FirstArena = arena;
                    State_.SmallBase = baseAddress;
                    State_.SmallExtent = 0;
                }
#if FTL_ALLOC_DEBUG
                State_.Stats.Arenas++;
#endif
                return true;
            }
            detail::PlatformRelease(raw, rawSize);
        }
        const Size next = bits::AlignDown(desired / 2, segmentSize);
        if (next < minimumArena) {
            break;
        }
        desired = next;
    }
    detail::ReportError(AllocErrorCode::OutOfMemory, nullptr, State_.ArenaBytes, 0,
                        "unable to reserve allocator arena");
    return false;
}

detail::Segment* Heap::CarveSegment(Uint32 cls) noexcept {
    EnsurePlatform();
    if (!State_.PlatformReady) {
        return nullptr;
    }
    const Size segmentSize = State_.SegmentSize;
    detail::Arena* arena = State_.Arenas;
    while (arena != nullptr &&
           (arena->Used > arena->Reserved ||
            segmentSize > arena->Reserved - arena->Used)) {
        arena = arena->Next;
    }
    if (arena == nullptr) {
        if (!AddArena()) {
            return nullptr;
        }
        arena = State_.Arenas;
        if (arena == nullptr) {
            return nullptr;
        }
    }
    const Size end = arena->Used + segmentSize;
    if (!detail::EnsureArenaCommitted(State_, arena, end)) {
        detail::ReportError(AllocErrorCode::OutOfMemory, nullptr, segmentSize, 0,
                            "unable to commit allocator segment");
        return nullptr;
    }
    Byte* base = arena->Base + arena->Used;
    arena->Used = end;
    if (arena == State_.FirstArena) {
        State_.SmallExtent = end;
    }
    detail::Segment* segment = reinterpret_cast<detail::Segment*>(base);
    segment->Magic = detail::kSegmentMagic;
    segment->ClassIndex = cls;
    segment->BlockSize = static_cast<Uint32>(detail::kClassSizes[cls]);
    segment->Capacity = static_cast<Uint32>(
        (segmentSize - detail::kSegmentHeaderSize) / detail::kClassSizes[cls]);
    segment->Next = State_.Segments;
    State_.Segments = segment;
#if FTL_ALLOC_DEBUG
    State_.Stats.SmallSegments++;
#endif
    return segment;
}

void* Heap::Refill(Uint32 cls) noexcept {
    detail::ClassState& state = State_.Classes[cls];
    const Size blockSize = detail::kClassSizes[cls];
    if (state.Bump != state.BumpEnd) {
        void* block = state.Bump;
        state.Bump += blockSize;
        return block;
    }
    detail::Segment* segment = CarveSegment(cls);
    if (segment == nullptr) {
        return nullptr;
    }
    Byte* first = reinterpret_cast<Byte*>(segment) + detail::kSegmentHeaderSize;
    const Size capacity = static_cast<Size>(segment->Capacity);
    state.Current = segment;
    state.Bump = first + blockSize;
    state.BumpEnd = first + capacity * blockSize;
    return first;
}

void* Heap::AllocLarge(Size size, Size alignment) noexcept {
    EnsurePlatform();
    if (!State_.PlatformReady) {
        return nullptr;
    }
    if (alignment == 0 || !bits::IsPowerOfTwo(alignment)) {
        detail::ReportError(AllocErrorCode::BadArgument, nullptr, size, alignment,
                            "alignment must be a nonzero power of two");
        return nullptr;
    }
    if (alignment < kAllocAlignment) {
        alignment = kAllocAlignment;
    }
    const Size headerBytes = sizeof(detail::LargeHeader);
    const Size tail = FTL_ALLOC_DEBUG ? detail::kDebugTail : 0;
    if (alignment > SizeMax - headerBytes) {
        detail::ReportError(AllocErrorCode::OutOfMemory, nullptr, size, 0,
                            "allocation size overflow");
        return nullptr;
    }
    const Size overhead = headerBytes + alignment;
    if (overhead > SizeMax - tail || size > SizeMax - overhead - tail) {
        detail::ReportError(AllocErrorCode::OutOfMemory, nullptr, size, 0,
                            "allocation size overflow");
        return nullptr;
    }
    const Size maxTotal = overhead + size + tail;
#if !FTL_ALLOC_DEBUG
    if (!State_.LargeCacheDisabled) {
        detail::LargeHeader* cached =
            detail::TakeCachedLarge(State_, size, alignment, tail);
        if (cached != nullptr) {
            const UintPtr cachedBase = cached->Base;
            const Size cachedReserved = cached->Reserved;
            const UintPtr cachedUser =
                bits::AlignUp(cachedBase + headerBytes, alignment);
            bool usable = cachedUser >= cachedBase + headerBytes;
            if (usable) {
                const Size delta = static_cast<Size>(cachedUser - cachedBase);
                usable = delta <= SizeMax - size &&
                         delta + size <= SizeMax - tail;
                if (usable) {
                    const Size live = delta + size + tail;
                    usable = live <= cachedReserved;
                    if (usable) {
                        cached->Live = live;
                        const Size commitStart = cached->CommitStart;
                        usable = detail::CommitLarge(State_, cached, live);
                        if (usable) {
                            const Size committed = cached->Committed;
                            detail::LargeHeader* header =
                                reinterpret_cast<detail::LargeHeader*>(
                                    cachedUser -
                                    static_cast<UintPtr>(headerBytes));
                            header->Base = cachedBase;
                            header->Reserved = cachedReserved;
                            header->Live = live;
                            header->Committed = committed;
                            header->CommitStart = commitStart;
                            header->Requested = size;
                            header->Alignment = alignment;
                            header->Magic = detail::kLargeMagic;
                            header->Flags = 0;
                            header->Prev = nullptr;
                            header->Next = State_.LiveLarge;
                            if (State_.LiveLarge != nullptr) {
                                State_.LiveLarge->Prev = header;
                            }
                            State_.LiveLarge = header;
                            return reinterpret_cast<void*>(cachedUser);
                        }
                    }
                }
            }
            detail::PlatformRelease(reinterpret_cast<void*>(cachedBase),
                                    cachedReserved);
        }
    }
#endif
    Size slack = State_.LargeSlack;
    if (slack == 0) {
        slack = detail::DefaultSlack(maxTotal, State_.PageSize);
    }
    Size reserveSize = 0;
    if (maxTotal <= SizeMax - slack) {
        reserveSize = bits::AlignUp(maxTotal + slack, State_.PageSize);
    }
    if (reserveSize < maxTotal) {
        reserveSize = bits::AlignUp(maxTotal, State_.PageSize);
    }
    if (reserveSize < maxTotal ||
        (reserveSize % State_.PageSize) != 0) {
        detail::ReportError(AllocErrorCode::OutOfMemory, nullptr, size, 0,
                            "allocation size overflow");
        return nullptr;
    }
    void* raw = detail::PlatformReserve(reserveSize);
    if (raw == nullptr) {
        reserveSize = bits::AlignUp(maxTotal, State_.PageSize);
        if (reserveSize < maxTotal ||
            (reserveSize % State_.PageSize) != 0) {
            detail::ReportError(AllocErrorCode::OutOfMemory, nullptr, size, 0,
                                "allocation size overflow");
            return nullptr;
        }
        raw = detail::PlatformReserve(reserveSize);
    }
    if (raw == nullptr) {
        detail::ReportError(AllocErrorCode::OutOfMemory, nullptr, size, 0,
                            "large allocation failed");
        return nullptr;
    }
    const UintPtr base = reinterpret_cast<UintPtr>(raw);
    if (base > SizeMax - headerBytes) {
        detail::PlatformRelease(raw, reserveSize);
        detail::ReportError(AllocErrorCode::OutOfMemory, nullptr, size, 0,
                            "allocation address overflow");
        return nullptr;
    }
    const UintPtr user = bits::AlignUp(base + headerBytes, alignment);
    if (user < base + headerBytes) {
        detail::PlatformRelease(raw, reserveSize);
        detail::ReportError(AllocErrorCode::OutOfMemory, nullptr, size, 0,
                            "allocation address overflow");
        return nullptr;
    }
    const Size delta = static_cast<Size>(user - base);
    if (delta > SizeMax - size || delta + size > SizeMax - tail) {
        detail::PlatformRelease(raw, reserveSize);
        detail::ReportError(AllocErrorCode::OutOfMemory, nullptr, size, 0,
                            "allocation size overflow");
        return nullptr;
    }
    const Size live = delta + size + tail;
    if (live > reserveSize) {
        detail::PlatformRelease(raw, reserveSize);
        detail::ReportError(AllocErrorCode::OutOfMemory, nullptr, size, 0,
                            "allocation exceeds reserved mapping");
        return nullptr;
    }
    Size committed = bits::AlignUp(live, State_.PageSize);
    if (committed < live || committed > reserveSize) {
        committed = reserveSize;
    }
    const Size headerOffset = delta - headerBytes;
    const Size commitStart = bits::AlignDown(headerOffset, State_.PageSize);
    if (committed < commitStart) {
        detail::PlatformRelease(raw, reserveSize);
        detail::ReportError(AllocErrorCode::OutOfMemory, nullptr, size, 0,
                            "large allocation commit range is invalid");
        return nullptr;
    }
    if (detail::PlatformNeedsCommit() &&
        !detail::PlatformCommit(reinterpret_cast<Byte*>(raw) + commitStart,
                                committed - commitStart)) {
        detail::PlatformRelease(raw, reserveSize);
        detail::ReportError(AllocErrorCode::OutOfMemory, nullptr, size, 0,
                            "large allocation commit failed");
        return nullptr;
    }
#if FTL_ALLOC_DEBUG
    detail::ForgetFreedLarge(State_, reinterpret_cast<void*>(user));
#endif
    detail::LargeHeader* header = reinterpret_cast<detail::LargeHeader*>(
        user - static_cast<UintPtr>(headerBytes));
    header->Base = base;
    header->Reserved = reserveSize;
    header->Live = live;
    header->Committed = committed;
    header->CommitStart = commitStart;
    header->Requested = size;
    header->Alignment = alignment;
    header->Magic = detail::kLargeMagic;
    header->Flags = 0;
    header->Prev = nullptr;
    header->Next = State_.LiveLarge;
    if (State_.LiveLarge != nullptr) {
        State_.LiveLarge->Prev = header;
    }
    State_.LiveLarge = header;
#if FTL_ALLOC_DEBUG
    header->Guard = detail::kDebugGuard;
    mem::Fill(reinterpret_cast<void*>(user), detail::kAllocFill, size);
    mem::StoreU64(reinterpret_cast<void*>(user + static_cast<UintPtr>(size)),
                  detail::kDebugCanary);
    State_.Stats.LiveBlocks++;
    State_.Stats.LiveBytes += size;
    if (State_.Stats.LiveBytes > State_.Stats.PeakLiveBytes) {
        State_.Stats.PeakLiveBytes = State_.Stats.LiveBytes;
    }
    State_.Stats.TotalAllocCalls++;
    State_.Stats.LargeBlocks++;
    State_.Stats.LargeReservedBytes += reserveSize;
#endif
    return reinterpret_cast<void*>(user);
}

void Heap::DeallocLarge(void* pointer) noexcept {
    if (pointer == nullptr) {
        return;
    }
    detail::LargeHeader* header = reinterpret_cast<detail::LargeHeader*>(
        reinterpret_cast<Byte*>(pointer) - sizeof(detail::LargeHeader));
    detail::UnlinkLarge(State_, header);
#if !FTL_ALLOC_DEBUG
    if (!State_.LargeCacheDisabled && State_.LargeCacheLimit != 0 &&
        State_.CachedLargeCount < detail::kLargeCacheMaxEntries &&
        header->Reserved <= State_.LargeCacheLimit &&
        State_.CachedLargeBytes <=
            State_.LargeCacheLimit - header->Reserved) {
        header->Magic = detail::kLargeCachedMagic;
        header->Prev = nullptr;
        header->Next = State_.CachedLarge;
        if (State_.CachedLarge != nullptr) {
            State_.CachedLarge->Prev = header;
        }
        State_.CachedLarge = header;
        State_.CachedLargeBytes += header->Reserved;
        State_.CachedLargeCount++;
        return;
    }
#endif
    detail::PlatformRelease(reinterpret_cast<void*>(header->Base),
                            header->Reserved);
}

void* Heap::ReallocSlow(void* pointer, Size old_size, Size new_size) noexcept {
    const UintPtr address = reinterpret_cast<UintPtr>(pointer);
    bool small = false;
    detail::Segment* segment = nullptr;
    if (address - State_.SmallBase < State_.SmallExtent) {
        small = true;
        segment = reinterpret_cast<detail::Segment*>(address & ~State_.SegmentMask);
    } else if (IsSmallSlow(pointer)) {
        small = true;
        segment = reinterpret_cast<detail::Segment*>(address & ~State_.SegmentMask);
    }
    if (small) {
        const Size blockSize = static_cast<Size>(segment->BlockSize);
        if (new_size <= blockSize) {
            return pointer;
        }
        Size copyLength = old_size;
        if (copyLength == 0 || copyLength > blockSize) {
            copyLength = blockSize;
        }
        if (copyLength > new_size) {
            copyLength = new_size;
        }
        Size alignment = kAllocAlignment;
        if ((address & 31) == 0) {
            alignment = 32;
        }
        if ((address & 63) == 0) {
            alignment = 64;
        }
        void* replacement = alloc(new_size, alignment);
        if (replacement == nullptr) {
            return nullptr;
        }
        mem::Copy(replacement, pointer, copyLength);
        dealloc(pointer);
        return replacement;
    }
    detail::LargeHeader* header = reinterpret_cast<detail::LargeHeader*>(
        address - static_cast<UintPtr>(sizeof(detail::LargeHeader)));
    const Size delta = static_cast<Size>(address - header->Base);
    const Size capacity = detail::LargeCapacity(header, address, 0);
    if (new_size <= capacity) {
        if (new_size < capacity) {
            (void)detail::SetLargeLive(State_, header, delta + new_size,
                                       new_size, true);
        } else {
            header->Requested = new_size;
        }
        return pointer;
    }
    if (new_size > SizeMax - delta) {
        detail::ReportError(AllocErrorCode::OutOfMemory, pointer, new_size, 0,
                            "reallocation size overflow");
        return nullptr;
    }
    const Size newLive = delta + new_size;
    if (newLive <= header->Reserved) {
        if (!detail::SetLargeLive(State_, header, newLive, new_size, false)) {
            detail::ReportError(AllocErrorCode::OutOfMemory, pointer, new_size, 0,
                                "large reallocation commit failed");
            return nullptr;
        }
        return pointer;
    }
    void* moved = detail::GrowLargeMapping(State_, header, newLive, true);
    if (moved != nullptr) {
        detail::LargeHeader* newHeader = reinterpret_cast<detail::LargeHeader*>(
            reinterpret_cast<Byte*>(moved) - sizeof(detail::LargeHeader));
        newHeader->Requested = new_size;
        return moved;
    }
    Size copyLength = old_size;
    if (copyLength == 0 || copyLength > capacity) {
        copyLength = capacity;
    }
    if (copyLength > new_size) {
        copyLength = new_size;
    }
    void* replacement = alloc(new_size, static_cast<Size>(header->Alignment));
    if (replacement == nullptr) {
        return nullptr;
    }
    mem::Copy(replacement, pointer, copyLength);
    dealloc(pointer);
    return replacement;
}

void* Heap::ReallocInPlaceSlow(void* pointer, Size new_size) noexcept {
    const UintPtr address = reinterpret_cast<UintPtr>(pointer);
    bool small = false;
    detail::Segment* segment = nullptr;
    if (address - State_.SmallBase < State_.SmallExtent) {
        small = true;
        segment = reinterpret_cast<detail::Segment*>(address & ~State_.SegmentMask);
    } else if (IsSmallSlow(pointer)) {
        small = true;
        segment = reinterpret_cast<detail::Segment*>(address & ~State_.SegmentMask);
    }
    if (small) {
        return new_size <= static_cast<Size>(segment->BlockSize) ? pointer
                                                                 : nullptr;
    }
    detail::LargeHeader* header = reinterpret_cast<detail::LargeHeader*>(
        address - static_cast<UintPtr>(sizeof(detail::LargeHeader)));
    const Size delta = static_cast<Size>(address - header->Base);
    const Size capacity = detail::LargeCapacity(header, address, 0);
    if (new_size <= capacity) {
        if (new_size < capacity) {
            (void)detail::SetLargeLive(State_, header, delta + new_size,
                                       new_size, true);
        } else {
            header->Requested = new_size;
        }
        return pointer;
    }
    if (new_size > SizeMax - delta) {
        detail::ReportError(AllocErrorCode::OutOfMemory, pointer, new_size, 0,
                            "reallocation size overflow");
        return nullptr;
    }
    const Size newLive = delta + new_size;
    if (newLive <= header->Reserved) {
        if (!detail::SetLargeLive(State_, header, newLive, new_size, false)) {
            detail::ReportError(AllocErrorCode::OutOfMemory, pointer, new_size, 0,
                                "large reallocation commit failed");
            return nullptr;
        }
        return pointer;
    }
    void* moved = detail::GrowLargeMapping(State_, header, newLive, false);
    if (moved == nullptr) {
        return nullptr;
    }
    detail::LargeHeader* newHeader = reinterpret_cast<detail::LargeHeader*>(
        reinterpret_cast<Byte*>(moved) - sizeof(detail::LargeHeader));
    newHeader->Requested = new_size;
    return moved;
}

bool Heap::IsSmallSlow(const void* pointer) const noexcept {
    const UintPtr address = reinterpret_cast<UintPtr>(pointer);
    for (const detail::Arena* arena = State_.Arenas; arena != nullptr;
         arena = arena->Next) {
        const UintPtr base = reinterpret_cast<UintPtr>(arena->Base);
        if (address >= base && address - base < arena->Used) {
            return true;
        }
    }
    return false;
}

Size Heap::LargeUsableSize(const void* pointer) const noexcept {
    const UintPtr address = reinterpret_cast<UintPtr>(pointer);
    if (address < sizeof(detail::LargeHeader)) {
        return 0;
    }
    const detail::LargeHeader* header = reinterpret_cast<const detail::LargeHeader*>(
        address - static_cast<UintPtr>(sizeof(detail::LargeHeader)));
    if (address < header->Base) {
        return 0;
    }
    const Size delta = static_cast<Size>(address - header->Base);
    if (header->Live <= delta) {
        return 0;
    }
    return header->Live - delta;
}

bool Heap::LargeOwns(const void* pointer) const noexcept {
    const UintPtr address = reinterpret_cast<UintPtr>(pointer);
    if (address < sizeof(detail::LargeHeader)) {
        return false;
    }
    const detail::LargeHeader* header = reinterpret_cast<const detail::LargeHeader*>(
        address - static_cast<UintPtr>(sizeof(detail::LargeHeader)));
    if (header->Magic != detail::kLargeMagic &&
        header->Magic != detail::kLargeFreedMagic) {
        return false;
    }
    if (address < header->Base) {
        return false;
    }
    return address - header->Base < header->Reserved;
}

void Heap::ReleaseAll() noexcept {
    detail::LargeHeader* cached = State_.CachedLarge;
    while (cached != nullptr) {
        detail::LargeHeader* next = cached->Next;
        detail::PlatformRelease(reinterpret_cast<void*>(cached->Base),
                                cached->Reserved);
        cached = next;
    }
    detail::LargeHeader* large = State_.LiveLarge;
    while (large != nullptr) {
        detail::LargeHeader* next = large->Next;
        detail::PlatformRelease(reinterpret_cast<void*>(large->Base),
                                large->Reserved);
        large = next;
    }
    detail::Arena* arena = State_.Arenas;
    while (arena != nullptr) {
        detail::Arena* next = arena->Next;
        detail::PlatformRelease(arena->RawBase, arena->RawSize);
        arena = next;
    }
    mem::Zero(&State_, sizeof(State_));
}

#if FTL_ALLOC_DEBUG

void* Heap::PrepareDebug(void* block, Uint32 cls, Size requested) noexcept {
    detail::DebugHeader* header = static_cast<detail::DebugHeader*>(block);
    header->Magic = detail::kDebugLiveMagic;
    header->ClassIndex = cls;
    header->Requested = requested;
    header->BlockSize = detail::kClassSizes[cls];
    header->FreeNext = nullptr;
    header->Guard = detail::kDebugGuard;
    header->Pad = 0;
    header->LeakPrev = nullptr;
    header->LeakNext = State_.LiveSmall;
    if (State_.LiveSmall != nullptr) {
        State_.LiveSmall->LeakPrev = header;
    }
    State_.LiveSmall = header;
    Byte* user = static_cast<Byte*>(block) + detail::kDebugHeaderSize;
    mem::Fill(user, detail::kAllocFill, requested);
    mem::StoreU64(user + requested, detail::kDebugCanary);
    State_.Stats.LiveBlocks++;
    State_.Stats.LiveBytes += requested;
    if (State_.Stats.LiveBytes > State_.Stats.PeakLiveBytes) {
        State_.Stats.PeakLiveBytes = State_.Stats.LiveBytes;
    }
    State_.Stats.TotalAllocCalls++;
    return user;
}

void* Heap::AllocDebug(Size size, Size alignment) noexcept {
    EnsurePlatform();
    if (!State_.PlatformReady) {
        return nullptr;
    }
    if (alignment == 0 || !bits::IsPowerOfTwo(alignment)) {
        detail::ReportError(AllocErrorCode::BadArgument, nullptr, size, alignment,
                            "alignment must be a nonzero power of two");
        return nullptr;
    }
    Size actualAlignment = alignment;
    if (actualAlignment < kAllocAlignment) {
        actualAlignment = kAllocAlignment;
    }
    Size need = 0;
    if (!detail::DebugNeed(size, &need)) {
        detail::ReportError(AllocErrorCode::OutOfMemory, nullptr, size, 0,
                            "allocation size overflow");
        return nullptr;
    }
    Uint32 cls = detail::kLargeClass;
    if (actualAlignment <= kAllocAlignment) {
        cls = detail::ClassForSize(need);
    } else if (actualAlignment == 32 || actualAlignment == 64) {
        cls = detail::ClassForAlignedSize(need, actualAlignment);
    }
    if (cls == detail::kLargeClass) {
        return AllocLarge(size, actualAlignment);
    }
    detail::ClassState& state = State_.Classes[cls];
    void* block = state.FreeHead;
    if (block != nullptr) {
        detail::DebugHeader* header = static_cast<detail::DebugHeader*>(block);
        state.FreeHead = header->FreeNext;
    } else {
        block = Refill(cls);
        if (block == nullptr) {
            return nullptr;
        }
    }
    return PrepareDebug(block, cls, size);
}

void Heap::DeallocDebug(void* pointer) noexcept {
    if (pointer == nullptr) {
        return;
    }
    const UintPtr address = reinterpret_cast<UintPtr>(pointer);
    if (IsSmallSlow(pointer)) {
        detail::DebugHeader* header = reinterpret_cast<detail::DebugHeader*>(
            address - static_cast<UintPtr>(detail::kDebugHeaderSize));
        if (header->Magic != detail::kDebugLiveMagic) {
            if (header->Magic == detail::kDebugFreedMagic) {
                detail::ReportError(AllocErrorCode::DoubleFree, pointer,
                                    header->Requested, header->BlockSize,
                                    "small block double free");
            } else {
                detail::ReportError(AllocErrorCode::InvalidPointer, pointer,
                                    header->Requested, header->BlockSize,
                                    "small block has invalid metadata");
            }
            return;
        }
        if (header->Guard != detail::kDebugGuard ||
            header->ClassIndex >= detail::kNumClasses ||
            header->BlockSize != detail::kClassSizes[header->ClassIndex] ||
            header->BlockSize <
                detail::kDebugHeaderSize + detail::kDebugTail) {
            detail::ReportError(AllocErrorCode::CorruptMetadata, pointer,
                                header->Requested, header->BlockSize,
                                "small block header corrupted");
            return;
        }
        const Uint64 canary = mem::LoadU64(
            reinterpret_cast<const Byte*>(pointer) + header->Requested);
        if (canary != detail::kDebugCanary) {
            detail::ReportError(AllocErrorCode::BufferOverflow, pointer,
                                header->Requested, header->BlockSize,
                                "small block overflow");
            return;
        }
        if (header->LeakPrev != nullptr) {
            header->LeakPrev->LeakNext = header->LeakNext;
        } else if (State_.LiveSmall == header) {
            State_.LiveSmall = header->LeakNext;
        }
        if (header->LeakNext != nullptr) {
            header->LeakNext->LeakPrev = header->LeakPrev;
        }
        const Size requested = header->Requested;
        mem::Fill(pointer, detail::kFreeFill, requested);
        if (State_.Stats.LiveBlocks != 0) {
            State_.Stats.LiveBlocks--;
        }
        if (State_.Stats.LiveBytes >= requested) {
            State_.Stats.LiveBytes -= requested;
        } else {
            State_.Stats.LiveBytes = 0;
        }
        State_.Stats.TotalFreeCalls++;
        header->Magic = detail::kDebugFreedMagic;
        header->FreeNext = State_.Classes[header->ClassIndex].FreeHead;
        State_.Classes[header->ClassIndex].FreeHead = header;
        return;
    }
    if (address < sizeof(detail::LargeHeader)) {
        detail::ReportError(AllocErrorCode::InvalidPointer, pointer, 0, 0,
                            "large block pointer is invalid");
        return;
    }
    if (detail::IsRecentlyFreedLarge(State_, pointer)) {
        detail::ReportError(AllocErrorCode::DoubleFree, pointer, 0, 0,
                            "large block double free");
        return;
    }
    detail::LargeHeader* header = reinterpret_cast<detail::LargeHeader*>(
        address - static_cast<UintPtr>(sizeof(detail::LargeHeader)));
    if (header->Magic != detail::kLargeMagic) {
        detail::ReportError(header->Magic == detail::kLargeFreedMagic
                                ? AllocErrorCode::DoubleFree
                                : AllocErrorCode::InvalidPointer,
                            pointer, header->Requested, header->Reserved,
                            "large block has invalid metadata");
        return;
    }
    if (header->Guard != detail::kDebugGuard) {
        detail::ReportError(AllocErrorCode::CorruptMetadata, pointer,
                            header->Requested, header->Reserved,
                            "large block header corrupted");
        return;
    }
    if (address < header->Base ||
        header->Live < static_cast<Size>(address - header->Base) ||
        header->Live - static_cast<Size>(address - header->Base) <
            detail::kDebugTail ||
        header->Requested >
            header->Live - static_cast<Size>(address - header->Base) -
                detail::kDebugTail) {
        detail::ReportError(AllocErrorCode::CorruptMetadata, pointer,
                            header->Requested, header->Reserved,
                            "large block bounds corrupted");
        return;
    }
    const Uint64 canary = mem::LoadU64(
        reinterpret_cast<const Byte*>(pointer) + header->Requested);
    if (canary != detail::kDebugCanary) {
        detail::ReportError(AllocErrorCode::BufferOverflow, pointer,
                            header->Requested, header->Reserved,
                            "large block overflow");
        return;
    }
    const Size requested = header->Requested;
    detail::UnlinkLarge(State_, header);
    if (State_.Stats.LiveBlocks != 0) {
        State_.Stats.LiveBlocks--;
    }
    if (State_.Stats.LiveBytes >= requested) {
        State_.Stats.LiveBytes -= requested;
    } else {
        State_.Stats.LiveBytes = 0;
    }
    if (State_.Stats.LargeBlocks != 0) {
        State_.Stats.LargeBlocks--;
    }
    if (State_.Stats.LargeReservedBytes >= header->Reserved) {
        State_.Stats.LargeReservedBytes -= header->Reserved;
    } else {
        State_.Stats.LargeReservedBytes = 0;
    }
    State_.Stats.TotalFreeCalls++;
    mem::Fill(pointer, detail::kFreeFill, requested);
    header->Magic = detail::kLargeFreedMagic;
    detail::RememberFreedLarge(State_, pointer);
    detail::PlatformRelease(reinterpret_cast<void*>(header->Base),
                            header->Reserved);
}

void* Heap::ReallocDebug(void* pointer, Size old_size, Size new_size) noexcept {
    if (pointer == nullptr) {
        return AllocDebug(new_size, kAllocAlignment);
    }
    if (new_size == 0) {
        DeallocDebug(pointer);
        return nullptr;
    }
    const UintPtr address = reinterpret_cast<UintPtr>(pointer);
    if (IsSmallSlow(pointer)) {
        detail::DebugHeader* header = reinterpret_cast<detail::DebugHeader*>(
            address - static_cast<UintPtr>(detail::kDebugHeaderSize));
        if (header->Magic != detail::kDebugLiveMagic ||
            header->Guard != detail::kDebugGuard ||
            header->ClassIndex >= detail::kNumClasses ||
            header->BlockSize != detail::kClassSizes[header->ClassIndex] ||
            header->BlockSize <
                detail::kDebugHeaderSize + detail::kDebugTail) {
            detail::ReportError(AllocErrorCode::CorruptMetadata, pointer,
                                header->Requested, header->BlockSize,
                                "small realloc metadata corrupted");
            return nullptr;
        }
        const Uint64 canary = mem::LoadU64(
            reinterpret_cast<const Byte*>(pointer) + header->Requested);
        if (canary != detail::kDebugCanary) {
            detail::ReportError(AllocErrorCode::BufferOverflow, pointer,
                                header->Requested, header->BlockSize,
                                "small realloc overflow");
        }
        const Size capacity =
            header->BlockSize - detail::kDebugHeaderSize - detail::kDebugTail;
        if (new_size <= capacity) {
            const Size oldRequested = header->Requested;
            if (new_size > oldRequested) {
                mem::Fill(reinterpret_cast<Byte*>(pointer) + oldRequested,
                          detail::kAllocFill, new_size - oldRequested);
            } else if (new_size < oldRequested) {
                mem::Fill(reinterpret_cast<Byte*>(pointer) + new_size,
                          detail::kFreeFill, oldRequested - new_size);
            }
            mem::StoreU64(reinterpret_cast<Byte*>(pointer) + new_size,
                          detail::kDebugCanary);
            if (State_.Stats.LiveBytes >= oldRequested) {
                State_.Stats.LiveBytes -= oldRequested;
            } else {
                State_.Stats.LiveBytes = 0;
            }
            State_.Stats.LiveBytes += new_size;
            if (State_.Stats.LiveBytes > State_.Stats.PeakLiveBytes) {
                State_.Stats.PeakLiveBytes = State_.Stats.LiveBytes;
            }
            header->Requested = new_size;
            return pointer;
        }
        Size alignment = kAllocAlignment;
        if ((address & 31) == 0) {
            alignment = 32;
        }
        if ((address & 63) == 0) {
            alignment = 64;
        }
        void* replacement = AllocDebug(new_size, alignment);
        if (replacement == nullptr) {
            return nullptr;
        }
        Size copyLength = old_size;
        if (copyLength == 0 || copyLength > header->Requested) {
            copyLength = header->Requested;
        }
        if (copyLength > new_size) {
            copyLength = new_size;
        }
        mem::Copy(replacement, pointer, copyLength);
        DeallocDebug(pointer);
        return replacement;
    }
    if (address < sizeof(detail::LargeHeader)) {
        detail::ReportError(AllocErrorCode::InvalidPointer, pointer, 0, 0,
                            "large realloc pointer is invalid");
        return nullptr;
    }
    detail::LargeHeader* header = reinterpret_cast<detail::LargeHeader*>(
        address - static_cast<UintPtr>(sizeof(detail::LargeHeader)));
    if (header->Magic != detail::kLargeMagic ||
        header->Guard != detail::kDebugGuard) {
        detail::ReportError(AllocErrorCode::CorruptMetadata, pointer,
                            header->Requested, header->Reserved,
                            "large realloc metadata corrupted");
        return nullptr;
    }
    const Size delta = static_cast<Size>(address - header->Base);
    if (header->Live < delta || header->Live - delta < detail::kDebugTail ||
        header->Requested > header->Live - delta - detail::kDebugTail) {
        detail::ReportError(AllocErrorCode::CorruptMetadata, pointer,
                            header->Requested, header->Reserved,
                            "large realloc bounds corrupted");
        return nullptr;
    }
    const Uint64 canary = mem::LoadU64(
        reinterpret_cast<const Byte*>(pointer) + header->Requested);
    if (canary != detail::kDebugCanary) {
        detail::ReportError(AllocErrorCode::BufferOverflow, pointer,
                            header->Requested, header->Reserved,
                            "large realloc overflow");
    }
    const Size oldRequested = header->Requested;
    const Size capacity = header->Live - delta - detail::kDebugTail;
    if (new_size <= capacity) {
        if (new_size > oldRequested) {
            mem::Fill(reinterpret_cast<Byte*>(pointer) + oldRequested,
                      detail::kAllocFill, new_size - oldRequested);
        } else if (new_size < oldRequested) {
            mem::Fill(reinterpret_cast<Byte*>(pointer) + new_size,
                      detail::kFreeFill, oldRequested - new_size);
        }
        mem::StoreU64(reinterpret_cast<Byte*>(pointer) + new_size,
                      detail::kDebugCanary);
        if (!detail::SetLargeLive(State_, header, delta + new_size + detail::kDebugTail,
                                  new_size, true)) {
            return nullptr;
        }
        if (State_.Stats.LiveBytes >= oldRequested) {
            State_.Stats.LiveBytes -= oldRequested;
        } else {
            State_.Stats.LiveBytes = 0;
        }
        State_.Stats.LiveBytes += new_size;
        if (State_.Stats.LiveBytes > State_.Stats.PeakLiveBytes) {
            State_.Stats.PeakLiveBytes = State_.Stats.LiveBytes;
        }
        return pointer;
    }
    if (new_size > SizeMax - delta - detail::kDebugTail) {
        detail::ReportError(AllocErrorCode::OutOfMemory, pointer, new_size, 0,
                            "large reallocation size overflow");
        return nullptr;
    }
    const Size newLive = delta + new_size + detail::kDebugTail;
    if (newLive <= header->Reserved) {
        if (!detail::SetLargeLive(State_, header, newLive, new_size, false)) {
            detail::ReportError(AllocErrorCode::OutOfMemory, pointer, new_size, 0,
                                "large reallocation commit failed");
            return nullptr;
        }
        mem::Fill(reinterpret_cast<Byte*>(pointer) + oldRequested,
                  detail::kAllocFill, new_size - oldRequested);
        mem::StoreU64(reinterpret_cast<Byte*>(pointer) + new_size,
                      detail::kDebugCanary);
        if (State_.Stats.LiveBytes >= oldRequested) {
            State_.Stats.LiveBytes -= oldRequested;
        } else {
            State_.Stats.LiveBytes = 0;
        }
        State_.Stats.LiveBytes += new_size;
        if (State_.Stats.LiveBytes > State_.Stats.PeakLiveBytes) {
            State_.Stats.PeakLiveBytes = State_.Stats.LiveBytes;
        }
        return pointer;
    }
    void* moved = detail::GrowLargeMapping(State_, header, newLive, true);
    if (moved != nullptr) {
        detail::LargeHeader* newHeader = reinterpret_cast<detail::LargeHeader*>(
            reinterpret_cast<Byte*>(moved) - sizeof(detail::LargeHeader));
        newHeader->Requested = new_size;
        mem::Fill(reinterpret_cast<Byte*>(moved) + oldRequested,
                  detail::kAllocFill, new_size - oldRequested);
        mem::StoreU64(reinterpret_cast<Byte*>(moved) + new_size,
                      detail::kDebugCanary);
        if (State_.Stats.LiveBytes >= oldRequested) {
            State_.Stats.LiveBytes -= oldRequested;
        } else {
            State_.Stats.LiveBytes = 0;
        }
        State_.Stats.LiveBytes += new_size;
        if (State_.Stats.LiveBytes > State_.Stats.PeakLiveBytes) {
            State_.Stats.PeakLiveBytes = State_.Stats.LiveBytes;
        }
        return moved;
    }
    void* replacement = AllocDebug(new_size, static_cast<Size>(header->Alignment));
    if (replacement == nullptr) {
        return nullptr;
    }
    Size copyLength = old_size;
    if (copyLength == 0 || copyLength > oldRequested) {
        copyLength = oldRequested;
    }
    if (copyLength > new_size) {
        copyLength = new_size;
    }
    mem::Copy(replacement, pointer, copyLength);
    DeallocDebug(pointer);
    return replacement;
}

void* Heap::ReallocInPlaceDebug(void* pointer, Size new_size) noexcept {
    if (pointer == nullptr) {
        return new_size != 0 ? AllocDebug(new_size, kAllocAlignment) : nullptr;
    }
    if (new_size == 0) {
        DeallocDebug(pointer);
        return nullptr;
    }
    const UintPtr address = reinterpret_cast<UintPtr>(pointer);
    if (IsSmallSlow(pointer)) {
        detail::DebugHeader* header = reinterpret_cast<detail::DebugHeader*>(
            address - static_cast<UintPtr>(detail::kDebugHeaderSize));
        if (header->Magic != detail::kDebugLiveMagic ||
            header->Guard != detail::kDebugGuard ||
            header->ClassIndex >= detail::kNumClasses ||
            header->BlockSize != detail::kClassSizes[header->ClassIndex] ||
            header->BlockSize <
                detail::kDebugHeaderSize + detail::kDebugTail) {
            detail::ReportError(AllocErrorCode::CorruptMetadata, pointer,
                                header->Requested, header->BlockSize,
                                "small in-place realloc metadata corrupted");
            return nullptr;
        }
        const Uint64 canary = mem::LoadU64(
            reinterpret_cast<const Byte*>(pointer) + header->Requested);
        if (canary != detail::kDebugCanary) {
            detail::ReportError(AllocErrorCode::BufferOverflow, pointer,
                                header->Requested, header->BlockSize,
                                "small in-place realloc overflow");
        }
        const Size capacity =
            header->BlockSize - detail::kDebugHeaderSize - detail::kDebugTail;
        if (new_size > capacity) {
            return nullptr;
        }
        const Size oldRequested = header->Requested;
        if (new_size > oldRequested) {
            mem::Fill(reinterpret_cast<Byte*>(pointer) + oldRequested,
                      detail::kAllocFill, new_size - oldRequested);
        } else if (new_size < oldRequested) {
            mem::Fill(reinterpret_cast<Byte*>(pointer) + new_size,
                      detail::kFreeFill, oldRequested - new_size);
        }
        mem::StoreU64(reinterpret_cast<Byte*>(pointer) + new_size,
                      detail::kDebugCanary);
        if (State_.Stats.LiveBytes >= oldRequested) {
            State_.Stats.LiveBytes -= oldRequested;
        } else {
            State_.Stats.LiveBytes = 0;
        }
        State_.Stats.LiveBytes += new_size;
        if (State_.Stats.LiveBytes > State_.Stats.PeakLiveBytes) {
            State_.Stats.PeakLiveBytes = State_.Stats.LiveBytes;
        }
        header->Requested = new_size;
        return pointer;
    }
    if (address < sizeof(detail::LargeHeader)) {
        detail::ReportError(AllocErrorCode::InvalidPointer, pointer, 0, 0,
                            "large in-place realloc pointer is invalid");
        return nullptr;
    }
    detail::LargeHeader* header = reinterpret_cast<detail::LargeHeader*>(
        address - static_cast<UintPtr>(sizeof(detail::LargeHeader)));
    if (header->Magic != detail::kLargeMagic ||
        header->Guard != detail::kDebugGuard) {
        detail::ReportError(AllocErrorCode::CorruptMetadata, pointer,
                            header->Requested, header->Reserved,
                            "large in-place realloc metadata corrupted");
        return nullptr;
    }
    const Size delta = static_cast<Size>(address - header->Base);
    if (header->Live < delta || header->Live - delta < detail::kDebugTail ||
        header->Requested > header->Live - delta - detail::kDebugTail) {
        detail::ReportError(AllocErrorCode::CorruptMetadata, pointer,
                            header->Requested, header->Reserved,
                            "large in-place realloc bounds corrupted");
        return nullptr;
    }
    const Uint64 canary = mem::LoadU64(
        reinterpret_cast<const Byte*>(pointer) + header->Requested);
    if (canary != detail::kDebugCanary) {
        detail::ReportError(AllocErrorCode::BufferOverflow, pointer,
                            header->Requested, header->Reserved,
                            "large in-place realloc overflow");
    }
    const Size oldRequested = header->Requested;
    const Size capacity = header->Live - delta - detail::kDebugTail;
    if (new_size <= capacity) {
        if (new_size > oldRequested) {
            mem::Fill(reinterpret_cast<Byte*>(pointer) + oldRequested,
                      detail::kAllocFill, new_size - oldRequested);
        } else if (new_size < oldRequested) {
            mem::Fill(reinterpret_cast<Byte*>(pointer) + new_size,
                      detail::kFreeFill, oldRequested - new_size);
        }
        mem::StoreU64(reinterpret_cast<Byte*>(pointer) + new_size,
                      detail::kDebugCanary);
        if (!detail::SetLargeLive(State_, header, delta + new_size + detail::kDebugTail,
                                  new_size, true)) {
            return nullptr;
        }
        if (State_.Stats.LiveBytes >= oldRequested) {
            State_.Stats.LiveBytes -= oldRequested;
        } else {
            State_.Stats.LiveBytes = 0;
        }
        State_.Stats.LiveBytes += new_size;
        if (State_.Stats.LiveBytes > State_.Stats.PeakLiveBytes) {
            State_.Stats.PeakLiveBytes = State_.Stats.LiveBytes;
        }
        return pointer;
    }
    if (new_size > SizeMax - delta - detail::kDebugTail) {
        detail::ReportError(AllocErrorCode::OutOfMemory, pointer, new_size, 0,
                            "large in-place reallocation size overflow");
        return nullptr;
    }
    const Size newLive = delta + new_size + detail::kDebugTail;
    if (newLive <= header->Reserved) {
        if (!detail::SetLargeLive(State_, header, newLive, new_size, false)) {
            detail::ReportError(AllocErrorCode::OutOfMemory, pointer, new_size, 0,
                                "large in-place reallocation commit failed");
            return nullptr;
        }
        mem::Fill(reinterpret_cast<Byte*>(pointer) + oldRequested,
                  detail::kAllocFill, new_size - oldRequested);
        mem::StoreU64(reinterpret_cast<Byte*>(pointer) + new_size,
                      detail::kDebugCanary);
        if (State_.Stats.LiveBytes >= oldRequested) {
            State_.Stats.LiveBytes -= oldRequested;
        } else {
            State_.Stats.LiveBytes = 0;
        }
        State_.Stats.LiveBytes += new_size;
        if (State_.Stats.LiveBytes > State_.Stats.PeakLiveBytes) {
            State_.Stats.PeakLiveBytes = State_.Stats.LiveBytes;
        }
        return pointer;
    }
    void* moved = detail::GrowLargeMapping(State_, header, newLive, false);
    if (moved == nullptr) {
        return nullptr;
    }
    detail::LargeHeader* newHeader = reinterpret_cast<detail::LargeHeader*>(
        reinterpret_cast<Byte*>(moved) - sizeof(detail::LargeHeader));
    newHeader->Requested = new_size;
    mem::Fill(reinterpret_cast<Byte*>(moved) + oldRequested,
              detail::kAllocFill, new_size - oldRequested);
    mem::StoreU64(reinterpret_cast<Byte*>(moved) + new_size,
                  detail::kDebugCanary);
    if (State_.Stats.LiveBytes >= oldRequested) {
        State_.Stats.LiveBytes -= oldRequested;
    } else {
        State_.Stats.LiveBytes = 0;
    }
    State_.Stats.LiveBytes += new_size;
    if (State_.Stats.LiveBytes > State_.Stats.PeakLiveBytes) {
        State_.Stats.PeakLiveBytes = State_.Stats.LiveBytes;
    }
    return moved;
}

Size Heap::UsableSizeDebug(const void* pointer) const noexcept {
    if (pointer == nullptr) {
        return 0;
    }
    const UintPtr address = reinterpret_cast<UintPtr>(pointer);
    if (IsSmallSlow(pointer)) {
        if (address < detail::kDebugHeaderSize) {
            return 0;
        }
        const detail::DebugHeader* header =
            reinterpret_cast<const detail::DebugHeader*>(
                address - static_cast<UintPtr>(detail::kDebugHeaderSize));
        if (header->Magic != detail::kDebugLiveMagic) {
            detail::ReportError(AllocErrorCode::InvalidPointer, pointer,
                                header->Requested, header->BlockSize,
                                "usable_size on a non-live small block");
            return 0;
        }
        return header->Requested;
    }
    if (address < sizeof(detail::LargeHeader)) {
        return 0;
    }
    const detail::LargeHeader* header = reinterpret_cast<const detail::LargeHeader*>(
        address - static_cast<UintPtr>(sizeof(detail::LargeHeader)));
    if (header->Magic != detail::kLargeMagic) {
        detail::ReportError(AllocErrorCode::InvalidPointer, pointer,
                            header->Requested, header->Reserved,
                            "usable_size on a non-live large block");
        return 0;
    }
    return header->Requested;
}

bool Heap::ValidateDebug() const noexcept {
    if (!State_.PlatformReady) {
        return true;
    }
    if (State_.SegmentSize == 0 || !bits::IsPowerOfTwo(State_.SegmentSize) ||
        State_.SegmentMask != State_.SegmentSize - 1) {
        detail::ReportError(AllocErrorCode::CorruptMetadata, nullptr,
                            State_.SegmentSize, 0, "invalid segment geometry");
        return false;
    }

    auto inArena = [this](UintPtr address) noexcept {
        for (const detail::Arena* arena = State_.Arenas; arena != nullptr;
             arena = arena->Next) {
            const UintPtr base = reinterpret_cast<UintPtr>(arena->Base);
            if (address >= base && address - base < arena->Used) {
                return true;
            }
        }
        return false;
    };

    if (State_.CachedLarge != nullptr || State_.CachedLargeBytes != 0 ||
        State_.CachedLargeCount != 0) {
        detail::ReportError(AllocErrorCode::CorruptMetadata, nullptr, 0, 0,
                            "debug build has live large cache entries");
        return false;
    }

    Size arenaCount = 0;
    Size maxSegments = 0;
    for (const detail::Arena* arena = State_.Arenas; arena != nullptr;
         arena = arena->Next) {
        if (++arenaCount > (Size{1} << 20)) {
            detail::ReportError(AllocErrorCode::CorruptMetadata, arena, 0, 0,
                                "arena list cycle");
            return false;
        }
        const UintPtr arenaBase = reinterpret_cast<UintPtr>(arena->Base);
        if (arena->Base == nullptr || arena->Reserved == 0 ||
            arena->Used > arena->Reserved ||
            arena->Committed > arena->Reserved ||
            (arena->Used % State_.SegmentSize) != 0 ||
            (arenaBase & State_.SegmentMask) != 0 ||
            arena->RawSize < arena->Reserved) {
            detail::ReportError(AllocErrorCode::CorruptMetadata, arena,
                                arena->Used, arena->Reserved,
                                "invalid arena metadata");
            return false;
        }
        const UintPtr raw = reinterpret_cast<UintPtr>(arena->RawBase);
        const UintPtr self = reinterpret_cast<UintPtr>(arena);
        if (self < raw || self - raw >= arena->RawSize) {
            detail::ReportError(AllocErrorCode::CorruptMetadata, arena,
                                arena->RawSize, 0, "arena header outside mapping");
            return false;
        }
        const Size arenaSegments = arena->Reserved / State_.SegmentSize;
        if (maxSegments > SizeMax - arenaSegments) {
            detail::ReportError(AllocErrorCode::CorruptMetadata, arena,
                                arena->Reserved, 0, "segment capacity overflow");
            return false;
        }
        maxSegments += arenaSegments;
    }

    Size capacities[detail::kNumClasses];
    mem::Zero(capacities, sizeof(capacities));
    Size liveCapacities = 0;
    Size segmentCount = 0;
    for (const detail::Segment* segment = State_.Segments; segment != nullptr;
         segment = segment->Next) {
        if (++segmentCount > maxSegments) {
            detail::ReportError(AllocErrorCode::CorruptMetadata, segment, 0, 0,
                                "segment list cycle or overflow");
            return false;
        }
        if (segment->Magic != detail::kSegmentMagic) {
            detail::ReportError(AllocErrorCode::CorruptMetadata, segment, 0, 0,
                                "invalid segment magic");
            return false;
        }
        if (segment->ClassIndex >= detail::kNumClasses) {
            detail::ReportError(AllocErrorCode::CorruptMetadata, segment,
                                segment->ClassIndex, 0,
                                "invalid segment class");
            return false;
        }
        const Size blockSize = detail::kClassSizes[segment->ClassIndex];
        const Size expectedCapacity =
            (State_.SegmentSize - detail::kSegmentHeaderSize) / blockSize;
        if (segment->BlockSize != blockSize ||
            segment->Capacity != expectedCapacity) {
            detail::ReportError(AllocErrorCode::CorruptMetadata, segment,
                                segment->BlockSize, blockSize,
                                "invalid segment block geometry");
            return false;
        }
        const UintPtr address = reinterpret_cast<UintPtr>(segment);
        if ((address & State_.SegmentMask) != 0 ||
            !inArena(address) ||
            !inArena(address + State_.SegmentSize - 1)) {
            detail::ReportError(AllocErrorCode::CorruptMetadata, segment, 0, 0,
                                "segment outside arena");
            return false;
        }
        capacities[segment->ClassIndex] += segment->Capacity;
        liveCapacities += segment->Capacity;
    }

    for (Uint32 cls = 0; cls < detail::kNumClasses; ++cls) {
        const detail::ClassState& state = State_.Classes[cls];
        if (state.Bump == nullptr && state.BumpEnd == nullptr) {
            continue;
        }
        const detail::Segment* segment = state.Current;
        if (state.Bump == nullptr || state.BumpEnd == nullptr ||
            state.Bump > state.BumpEnd || segment == nullptr ||
            segment->Magic != detail::kSegmentMagic ||
            segment->ClassIndex != cls) {
            detail::ReportError(AllocErrorCode::CorruptMetadata, segment,
                                cls, 0, "invalid class bump state");
            return false;
        }
        const Byte* first =
            reinterpret_cast<const Byte*>(segment) + detail::kSegmentHeaderSize;
        const Size bytes =
            static_cast<Size>(segment->Capacity) * segment->BlockSize;
        const Byte* last = first + bytes;
        if (state.Bump < first || state.BumpEnd > last ||
            (state.BumpEnd - first) % segment->BlockSize != 0 ||
            (state.Bump - first) % segment->BlockSize != 0 ||
            state.BumpEnd != last) {
            detail::ReportError(AllocErrorCode::CorruptMetadata, segment,
                                cls, bytes, "class bump outside segment");
            return false;
        }
    }

    for (Uint32 cls = 0; cls < detail::kNumClasses; ++cls) {
        void* node = State_.Classes[cls].FreeHead;
        Size freeCount = 0;
        while (node != nullptr) {
            ++freeCount;
            if (freeCount > capacities[cls]) {
                detail::ReportError(AllocErrorCode::CorruptMetadata, node, cls,
                                    freeCount, "free list cycle or overflow");
                return false;
            }
            const UintPtr address = reinterpret_cast<UintPtr>(node);
            if (!inArena(address)) {
                detail::ReportError(AllocErrorCode::CorruptMetadata, node, cls,
                                    0, "free block outside arena");
                return false;
            }
            const detail::Segment* segment =
                reinterpret_cast<const detail::Segment*>(
                    address & ~State_.SegmentMask);
            if (segment->Magic != detail::kSegmentMagic ||
                segment->ClassIndex != cls) {
                detail::ReportError(AllocErrorCode::CorruptMetadata, node, cls,
                                    0, "free block in wrong segment");
                return false;
            }
            const UintPtr first = reinterpret_cast<UintPtr>(segment) +
                                  detail::kSegmentHeaderSize;
            if (address < first) {
                detail::ReportError(AllocErrorCode::CorruptMetadata, node, cls,
                                    0, "free block before segment payload");
                return false;
            }
            const Size offset = static_cast<Size>(address - first);
            if (offset >= static_cast<Size>(segment->Capacity) *
                               segment->BlockSize ||
                offset % segment->BlockSize != 0) {
                detail::ReportError(AllocErrorCode::CorruptMetadata, node, cls,
                                    offset, "misaligned free block");
                return false;
            }
            const detail::DebugHeader* header =
                static_cast<const detail::DebugHeader*>(node);
            if (header->Magic != detail::kDebugFreedMagic ||
                header->Guard != detail::kDebugGuard ||
                header->ClassIndex != cls ||
                header->BlockSize != detail::kClassSizes[cls] ||
                header->BlockSize <
                    detail::kDebugHeaderSize + detail::kDebugTail) {
                detail::ReportError(AllocErrorCode::CorruptMetadata, node, cls,
                                    0, "invalid free block header");
                return false;
            }
            node = header->FreeNext;
        }
    }

    Size liveSmall = 0;
    Size liveBytes = 0;
    for (const detail::DebugHeader* header = State_.LiveSmall;
         header != nullptr; header = header->LeakNext) {
        ++liveSmall;
        if (liveSmall > liveCapacities) {
            detail::ReportError(AllocErrorCode::CorruptMetadata, header,
                                liveSmall, liveCapacities,
                                "live list cycle or overflow");
            return false;
        }
        if (header->Magic != detail::kDebugLiveMagic ||
            header->Guard != detail::kDebugGuard ||
            header->ClassIndex >= detail::kNumClasses ||
            header->BlockSize != detail::kClassSizes[header->ClassIndex] ||
            header->BlockSize <
                detail::kDebugHeaderSize + detail::kDebugTail ||
            header->Requested >
                header->BlockSize - detail::kDebugHeaderSize -
                    detail::kDebugTail) {
            detail::ReportError(AllocErrorCode::CorruptMetadata, header,
                                header->Requested, header->BlockSize,
                                "invalid live small header");
            return false;
        }
        const UintPtr block = reinterpret_cast<UintPtr>(header);
        if (!inArena(block + detail::kDebugHeaderSize)) {
            detail::ReportError(AllocErrorCode::CorruptMetadata, header, 0, 0,
                                "live small block outside arena");
            return false;
        }
        const detail::Segment* segment =
            reinterpret_cast<const detail::Segment*>(
                block & ~State_.SegmentMask);
        if (segment->Magic != detail::kSegmentMagic ||
            segment->ClassIndex != header->ClassIndex) {
            detail::ReportError(AllocErrorCode::CorruptMetadata, header,
                                header->ClassIndex, 0,
                                "live small block in wrong segment");
            return false;
        }
        const UintPtr first = reinterpret_cast<UintPtr>(segment) +
                              detail::kSegmentHeaderSize;
        if (block < first) {
            detail::ReportError(AllocErrorCode::CorruptMetadata, header, 0, 0,
                                "live small block before payload");
            return false;
        }
        const Size offset = static_cast<Size>(block - first);
        if (offset >= static_cast<Size>(segment->Capacity) *
                           segment->BlockSize ||
            offset % segment->BlockSize != 0) {
            detail::ReportError(AllocErrorCode::CorruptMetadata, header,
                                offset, 0, "misaligned live small block");
            return false;
        }
        const Byte* user =
            reinterpret_cast<const Byte*>(header) + detail::kDebugHeaderSize;
        if (mem::LoadU64(user + header->Requested) != detail::kDebugCanary) {
            detail::ReportError(AllocErrorCode::BufferOverflow, header,
                                header->Requested, header->BlockSize,
                                "live small block canary");
            return false;
        }
        liveBytes += header->Requested;
    }

    Size liveLarge = 0;
    Size reservedLarge = 0;
    for (const detail::LargeHeader* header = State_.LiveLarge;
         header != nullptr; header = header->Next) {
        if (++liveLarge > (Size{1} << 20)) {
            detail::ReportError(AllocErrorCode::CorruptMetadata, header, 0, 0,
                                "large live list cycle");
            return false;
        }
        if (header->Magic != detail::kLargeMagic ||
            header->Guard != detail::kDebugGuard ||
            header->Alignment == 0 ||
            !bits::IsPowerOfTwo(header->Alignment) ||
            header->Reserved < sizeof(detail::LargeHeader) ||
            header->Live > header->Reserved ||
            (header->CommitStart % State_.PageSize) != 0 ||
            (header->Committed % State_.PageSize) != 0 ||
            header->CommitStart > header->Committed) {
            detail::ReportError(AllocErrorCode::CorruptMetadata, header,
                                header->Requested, header->Reserved,
                                "invalid live large header");
            return false;
        }
        const UintPtr address = reinterpret_cast<UintPtr>(header);
        const UintPtr user =
            address + static_cast<UintPtr>(sizeof(detail::LargeHeader));
        if (user < header->Base ||
            header->Live < static_cast<Size>(user - header->Base) ||
            header->Live - static_cast<Size>(user - header->Base) <
                detail::kDebugTail ||
            header->Requested >
                header->Live - static_cast<Size>(user - header->Base) -
                    detail::kDebugTail ||
            header->Committed > header->Reserved) {
            detail::ReportError(AllocErrorCode::CorruptMetadata, header,
                                header->Requested, header->Reserved,
                                "invalid live large bounds");
            return false;
        }
        const Byte* userBytes = reinterpret_cast<const Byte*>(user);
        if (mem::LoadU64(userBytes + header->Requested) !=
            detail::kDebugCanary) {
            detail::ReportError(AllocErrorCode::BufferOverflow, header,
                                header->Requested, header->Reserved,
                                "live large block canary");
            return false;
        }
        if (header->Prev != nullptr && header->Prev->Next != header) {
            detail::ReportError(AllocErrorCode::CorruptMetadata, header, 0, 0,
                                "large live list prev link");
            return false;
        }
        if (header->Next != nullptr && header->Next->Prev != header) {
            detail::ReportError(AllocErrorCode::CorruptMetadata, header, 0, 0,
                                "large live list next link");
            return false;
        }
        liveBytes += header->Requested;
        reservedLarge += header->Reserved;
    }

    if (State_.Stats.LiveBlocks != liveSmall + liveLarge ||
        State_.Stats.LiveBytes != liveBytes ||
        State_.Stats.SmallSegments != segmentCount ||
        State_.Stats.Arenas != arenaCount ||
        State_.Stats.LargeBlocks != liveLarge ||
        State_.Stats.LargeReservedBytes != reservedLarge) {
        detail::ReportError(AllocErrorCode::CorruptMetadata, nullptr,
                            State_.Stats.LiveBlocks, liveSmall + liveLarge,
                            "allocator statistics mismatch");
        return false;
    }
    return true;
}

void Heap::ReportLeaksDebug() const noexcept {
    Size count = 0;
    for (const detail::DebugHeader* header = State_.LiveSmall;
         header != nullptr; header = header->LeakNext) {
        if (++count > (Size{1} << 20)) {
            detail::ReportError(AllocErrorCode::CorruptMetadata, header, 0, 0,
                                "small live list cycle");
            return;
        }
        detail::ReportError(AllocErrorCode::Leak, header,
                            header->Requested, header->BlockSize,
                            "live small allocation");
    }
    count = 0;
    for (const detail::LargeHeader* header = State_.LiveLarge;
         header != nullptr; header = header->Next) {
        if (++count > (Size{1} << 20)) {
            detail::ReportError(AllocErrorCode::CorruptMetadata, header, 0, 0,
                                "large live list cycle");
            return;
        }
        detail::ReportError(AllocErrorCode::Leak, header,
                            header->Requested, header->Reserved,
                            "live large allocation");
    }
}

#endif // FTL_ALLOC_DEBUG

} // namespace ftl

namespace ftl {

#if !defined(FTL_ALLOC_FREESTANDING)
namespace detail {
#if FTL_ALLOC_DEBUG
namespace alloc_abi_debug {
#else
namespace alloc_abi_release {
#endif
constinit DefaultHeapBox gDefaultHeapBox;
}
}
#endif

void set_alloc_error_hook(AllocErrorHook hook) noexcept {
    detail::gErrorHook = hook;
}

void set_platform_hooks(const PlatformHooks* hooks) noexcept {
    detail::SetPlatformHooks(hooks);
}

} // namespace ftl
