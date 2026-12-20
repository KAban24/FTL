// Safety behavior probe for FTL core, FTL SF tiers and STL variants.
// Select variant with exactly one of:
//   PROBE_FTL_CORE, PROBE_FTL_SF, PROBE_STL
// The suite forks one child per scenario so crashing or trapping variants do
// not stop the harness. Captured child stdout/stderr is printed on one line.

#if defined(PROBE_FTL_SF)
#  include "ftl_sf.hpp"
#elif defined(PROBE_FTL_CORE)
#  include "ftl.hpp"
#elif !defined(PROBE_STL)
#  error "Define PROBE_FTL_CORE, PROBE_FTL_SF or PROBE_STL"
#endif

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#if defined(PROBE_STL)
#  include <memory>
#  include <new>
#  include <stdexcept>
#  include <string>
#  include <unordered_map>
#  include <vector>
#endif

#if defined(PROBE_FTL_SF) || defined(PROBE_FTL_CORE)
#  include <sys/mman.h>
#endif

#ifndef PROBE_LABEL
#  define PROBE_LABEL "unlabeled"
#endif

#if defined(__cpp_exceptions) || defined(__EXCEPTIONS)
#  define PROBE_HAS_EXCEPTIONS 1
#else
#  define PROBE_HAS_EXCEPTIONS 0
#endif

namespace {

#if defined(PROBE_FTL_SF)
using ProbeVector = ftl::sf::vector<int>;
using ProbeMap = ftl::sf::hashMap<int, int>;
using ProbeString = ftl::sf::string;
#elif defined(PROBE_FTL_CORE)
using ProbeVector = ftl::vector<int>;
using ProbeMap = ftl::hashMap<int, int>;
using ProbeString = ftl::string;
#else
using ProbeVector = std::vector<int>;
using ProbeMap = std::unordered_map<int, int>;
using ProbeString = std::string;
#endif

constexpr unsigned long long kHugeCount =
    static_cast<unsigned long long>(1ULL << 55U);

long long VecSize(const ProbeVector& v) {
    return static_cast<long long>(v.size());
}

} // namespace

// ---------------------------------------------------------------------------
// Platform hooks for deterministic FTL OOM injection.
// ---------------------------------------------------------------------------
#if defined(PROBE_FTL_SF) || defined(PROBE_FTL_CORE)
namespace {

int gFailAlloc = 0;

void* HookReserve(ftl::Size bytes) noexcept {
    if (gFailAlloc != 0) {
        return nullptr;
    }
    int flags = MAP_PRIVATE;
#if defined(MAP_ANONYMOUS)
    flags |= MAP_ANONYMOUS;
#elif defined(MAP_ANON)
    flags |= MAP_ANON;
#endif
#if defined(MAP_NORESERVE)
    flags |= MAP_NORESERVE;
#endif
    void* pointer = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, flags, -1, 0);
    if (pointer == MAP_FAILED) {
        return nullptr;
    }
    return pointer;
}

bool HookCommit(void*, ftl::Size) noexcept {
    return gFailAlloc == 0;
}

void HookDecommit(void*, ftl::Size) noexcept {}

void HookRelease(void* pointer, ftl::Size bytes) noexcept {
    if (pointer != nullptr) {
        munmap(pointer, bytes);
    }
}

ftl::Size HookPageSize() noexcept {
    const long page = sysconf(_SC_PAGESIZE);
    return page > 0 ? static_cast<ftl::Size>(page)
                    : static_cast<ftl::Size>(4096);
}

void HookWrite(const char*, ftl::Size) noexcept {}

const ftl::PlatformHooks kHooks = {
    &HookReserve, &HookCommit, &HookDecommit,
    &HookRelease, &HookPageSize, &HookWrite,
};

} // namespace
#endif

namespace {

void DisableCoreDumps() {
    struct rlimit limit;
    limit.rlim_cur = 0;
    limit.rlim_max = 0;
    (void)setrlimit(RLIMIT_CORE, &limit);
}

} // namespace

namespace {

// ---------------------------------------------------------------------------
// Scenarios
// ---------------------------------------------------------------------------
void ScenarioVectorOob() {
    ProbeVector v;
    (void)v.push_back(10);
    (void)v.push_back(20);
    (void)v.push_back(30);
    (void)v.push_back(40);
    int* oob = &v[4];
    volatile int* vp = oob;
    *vp = 12345;
    const int readBack = *vp;
    std::printf("oob_read_write_value=%d size=%lld v0=%d v3=%d alive=1\n",
                readBack, VecSize(v), v[0], v[3]);
}

void ScenarioVectorReserveHuge() {
    ProbeVector v;
    (void)v.push_back(7);
#if defined(PROBE_STL)
    const std::size_t maxCount = std::numeric_limits<std::size_t>::max();
    [[maybe_unused]] const std::size_t oomCount =
        static_cast<std::size_t>(static_cast<unsigned long long>(1ULL << 55U));
#  if PROBE_HAS_EXCEPTIONS
    try {
        v.reserve(maxCount);
        std::printf("reserve_max returned size=%lld alive=1\n", VecSize(v));
    } catch (const std::length_error&) {
        std::printf("reserve_max caught_length_error size=%lld alive=1\n",
                    VecSize(v));
    } catch (const std::bad_alloc&) {
        std::printf("reserve_max caught_bad_alloc size=%lld alive=1\n",
                    VecSize(v));
    }
    try {
        v.reserve(oomCount);
        std::printf("reserve_oom returned size=%lld alive=1\n", VecSize(v));
    } catch (const std::length_error&) {
        std::printf("reserve_oom caught_length_error size=%lld alive=1\n",
                    VecSize(v));
    } catch (const std::bad_alloc&) {
        std::printf("reserve_oom caught_bad_alloc size=%lld alive=1\n",
                    VecSize(v));
    }
#  else
    v.reserve(maxCount);
    std::printf("reserve_max returned size=%lld alive=1\n", VecSize(v));
#  endif
#else
    const bool overflowResult =
        v.reserve(static_cast<decltype(v.size())>(~static_cast<unsigned long long>(0)));
    const bool oomResult =
        v.reserve(static_cast<decltype(v.size())>(kHugeCount));
    std::printf("reserve_max=%d reserve_oom=%d size=%lld alive=1\n",
                overflowResult ? 1 : 0, oomResult ? 1 : 0, VecSize(v));
#endif
}

void ScenarioStringReserveHuge() {
    ProbeString s("abc");
#if defined(PROBE_STL)
    const std::size_t maxCount = std::numeric_limits<std::size_t>::max();
    [[maybe_unused]] const std::size_t oomCount =
        static_cast<std::size_t>(static_cast<unsigned long long>(1ULL << 55U));
#  if PROBE_HAS_EXCEPTIONS
    try {
        s.reserve(maxCount);
        std::printf("string_reserve_max returned size=%lld alive=1\n",
                    static_cast<long long>(s.size()));
    } catch (const std::length_error&) {
        std::printf("string_reserve_max caught_length_error size=%lld alive=1\n",
                    static_cast<long long>(s.size()));
    } catch (const std::bad_alloc&) {
        std::printf("string_reserve_max caught_bad_alloc size=%lld alive=1\n",
                    static_cast<long long>(s.size()));
    }
    try {
        s.reserve(oomCount);
        std::printf("string_reserve_oom returned size=%lld alive=1\n",
                    static_cast<long long>(s.size()));
    } catch (const std::length_error&) {
        std::printf("string_reserve_oom caught_length_error size=%lld alive=1\n",
                    static_cast<long long>(s.size()));
    } catch (const std::bad_alloc&) {
        std::printf("string_reserve_oom caught_bad_alloc size=%lld alive=1\n",
                    static_cast<long long>(s.size()));
    }
#  else
    s.reserve(maxCount);
    std::printf("string_reserve_max returned size=%lld alive=1\n",
                static_cast<long long>(s.size()));
#  endif
#else
    const bool overflowResult =
        s.reserve(static_cast<decltype(s.size())>(~static_cast<unsigned long long>(0)));
    const bool oomResult =
        s.reserve(static_cast<decltype(s.size())>(kHugeCount));
    std::printf("string_reserve_max=%d string_reserve_oom=%d size=%lld alive=1\n",
                overflowResult ? 1 : 0, oomResult ? 1 : 0,
                static_cast<long long>(s.size()));
#endif
}

void ScenarioMapOperatorAccess() {
    ProbeMap map;
#if defined(PROBE_STL)
    map[1] = 10;
    [[maybe_unused]] const bool missingFindIsEnd = map.find(99) == map.end();
    [[maybe_unused]] const std::size_t before = map.size();
    const std::size_t maxCount = std::numeric_limits<std::size_t>::max();
    [[maybe_unused]] const std::size_t oomCount =
        static_cast<std::size_t>(static_cast<unsigned long long>(1ULL << 55U));
    std::printf(
        "map_missing_find_is_end=%d operator_index_inserts size_after=%lld "
        "size_before=%llu alive_after_insert=1\n",
        missingFindIsEnd ? 1 : 0, static_cast<long long>(map.size()),
        static_cast<unsigned long long>(before));
#  if PROBE_HAS_EXCEPTIONS
    const char* maxResult = "ok";
    try {
        map.reserve(maxCount);
    } catch (const std::length_error&) {
        maxResult = "caught_length_error";
    } catch (const std::bad_alloc&) {
        maxResult = "caught_bad_alloc";
    }
    std::printf("map_reserve_max=%s ", maxResult);
    const char* oomResult = "ok";
    try {
        map.reserve(oomCount);
    } catch (const std::length_error&) {
        oomResult = "caught_length_error";
    } catch (const std::bad_alloc&) {
        oomResult = "caught_bad_alloc";
    }
    std::printf("map_reserve_oom=%s size=%lld alive=1\n", oomResult,
                static_cast<long long>(map.size()));
#  else
    map.reserve(maxCount);
    std::printf("map_reserve_max returned size=%lld ", static_cast<long long>(map.size()));
    map.reserve(oomCount);
    std::printf("map_reserve_oom returned size=%lld alive=1\n",
                static_cast<long long>(map.size()));
#  endif
#else
    ftl::mt::set_platform_hooks(&kHooks);
    gFailAlloc = 0;
#  if defined(PROBE_FTL_SF)
    void* warm = ftl::sf::AllocBytes(8, 16);
#  else
    void* warm = ftl::mt::alloc(8, 16);
#  endif
    gFailAlloc = 1;
    int& sink = map[1];
    sink = 99;
    const bool insertFailed = !map.insert(2, 3);
    const bool reserveFailed =
        !map.reserve(static_cast<decltype(map.size())>(
            ~static_cast<unsigned long long>(0)));
    const bool findMissingNull = map.find(99) == nullptr;
    const long long sizeAfter = static_cast<long long>(map.size());
    gFailAlloc = 0;
#  if defined(PROBE_FTL_SF)
    ftl::sf::FreeBytes(warm);
#  else
    ftl::mt::dealloc(warm);
#  endif
    std::printf(
        "map_operator_index_oom sink_write_ok=1 size_after=%lld "
        "insert_failed=%d reserve_huge_failed=%d find_missing_null=%d alive=1\n",
        sizeAfter, insertFailed ? 1 : 0, reserveFailed ? 1 : 0,
        findMissingNull ? 1 : 0);
#endif
}

void ScenarioMapFindUnchecked() {
    ProbeMap map;
#if defined(PROBE_STL)
    map.emplace(1, 10);
    auto it = map.find(99);
    volatile int* value = &it->second;
    const int readBack = *value;
#else
    (void)map.insert(1, 10);
    int* found = map.find(99);
    volatile int* value = found;
    const int readBack = *value;
#endif
    std::printf("unchecked_map_find_read=%d alive=1\n", readBack);
}

void ScenarioDoubleFreeRaw() {
#if defined(PROBE_FTL_SF)
    void* pointer = ftl::sf::AllocBytes(64);
    ftl::sf::FreeBytes(pointer);
    ftl::sf::FreeBytes(pointer);
    void* fresh = ftl::sf::AllocBytes(64);
    const bool freshOk = fresh != nullptr;
    ftl::sf::FreeBytes(fresh);
    std::printf("raw_double_free alive=1 fresh_ok=%d\n", freshOk ? 1 : 0);
#elif defined(PROBE_FTL_CORE)
    void* pointer = ftl::mt::alloc(64);
    ftl::mt::dealloc(pointer);
    ftl::mt::dealloc(pointer);
    std::printf("raw_double_free alive=1 core_untracked=1\n");
#else
    int* pointer = new int[16];
    pointer[0] = 1;
    int* volatile firstSlot = pointer;
    int* first = firstSlot;
    __asm__ volatile("" : "+r"(first));
    delete[] first;
    int* second = firstSlot;
    __asm__ volatile("" : "+r"(second));
    delete[] second;
    std::printf("raw_double_free alive=1\n");
#endif
}

void ScenarioInvalidFree() {
    int stackValue = 123;
#if defined(PROBE_FTL_SF)
    ftl::sf::FreeBytes(&stackValue);
    std::printf("invalid_free alive=1 stack=%d\n", stackValue);
#elif defined(PROBE_FTL_CORE)
    ftl::mt::dealloc(&stackValue);
    std::printf("invalid_free alive=1 stack=%d\n", stackValue);
#else
    int* volatile pointer = &stackValue;
    int* raw = pointer;
    __asm__ volatile("" : "+r"(raw));
    delete raw;
    std::printf("invalid_free alive=1 stack=%d\n", stackValue);
#endif
}

void ScenarioNumericAlignment() {
#if defined(PROBE_FTL_SF)
    volatile int large = 2147483647;
    const bool addOk = FTL_REQUIRE_ADD_OVERFLOW(static_cast<int>(large), 1);
    const bool mulOk = FTL_REQUIRE_MUL_OVERFLOW(static_cast<int>(large), 2);
    unsigned char storage[32] = {};
    void* unaligned = static_cast<void*>(storage + 1);
    (void)unaligned;
    const bool alignedOk = FTL_REQUIRE_ALIGNED(unaligned, 16);
    const bool rangeOk = FTL_REQUIRE_RANGE(11, 1, 10);
    void* allocated = ftl::sf::AllocBytes(64, 3);
    const bool allocOk = allocated != nullptr;
    ftl::sf::FreeBytes(allocated);
    std::printf(
        "add_overflow=%d mul_overflow=%d aligned=%d range=%d "
        "alloc_bad_alignment_fallback=%d alive=1\n",
        addOk ? 1 : 0, mulOk ? 1 : 0, alignedOk ? 1 : 0,
        rangeOk ? 1 : 0, allocOk ? 1 : 0);
#else
    volatile int large = 2147483647;
    volatile int sum = large + 1;
    std::printf("raw_signed_add_overflow=%d alive=1\n", sum);
#endif
}

void ScenarioDoubleFreeSafeSmartPtr() {
#if defined(PROBE_STL)
    {
        std::unique_ptr<int[]> owner(new int[8]);
        owner[0] = 7;
        volatile int* value = &owner[0];
        *value = 9;
        std::printf("smart_ptr_value_before_scope=%d ", owner[0]);
    }
    std::printf("smart_ptr_alive=1\n");
#elif defined(PROBE_FTL_SF)
    {
        ftl::sf::UniquePtr<int[]> owner = ftl::sf::make_unique_array<int>(8);
        if (owner) {
            owner[0] = 7;
        }
        std::printf("smart_ptr_has_value=%d ", owner ? 1 : 0);
    }
    std::printf("smart_ptr_alive=1\n");
#else
    std::printf("smart_ptr_not_available_in_core_probe alive=1\n");
#endif
}

// ---------------------------------------------------------------------------
// Fork/pipe child runner
// ---------------------------------------------------------------------------
struct ChildResult {
    bool exited;
    int exitCode;
    bool signaled;
    int termSignal;
    char output[16384];
    std::size_t length;
};

ChildResult RunChild(void (*fn)()) {
    ChildResult result{};
    result.exited = false;
    result.exitCode = -1;
    result.signaled = false;
    result.termSignal = 0;
    result.output[0] = '\0';
    result.length = 0;

    int pipeFds[2] = {-1, -1};
    if (pipe(pipeFds) != 0) {
        std::printf("PROBE label=%s scenario=pipe_failed errno=%d\n",
                    PROBE_LABEL, errno);
        return result;
    }
    const pid_t pid = fork();
    if (pid < 0) {
        close(pipeFds[0]);
        close(pipeFds[1]);
        std::printf("PROBE label=%s scenario=fork_failed errno=%d\n",
                    PROBE_LABEL, errno);
        return result;
    }
    if (pid == 0) {
        close(pipeFds[0]);
        (void)dup2(pipeFds[1], STDOUT_FILENO);
        (void)dup2(pipeFds[1], STDERR_FILENO);
        close(pipeFds[1]);
        setvbuf(stdout, nullptr, _IONBF, 0);
        fn();
        std::fflush(stdout);
        std::fflush(stderr);
        _exit(0);
    }
    close(pipeFds[1]);
    std::size_t total = 0;
    for (;;) {
        char buffer[256];
        const ssize_t got = read(pipeFds[0], buffer, sizeof(buffer));
        if (got < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        if (got == 0) {
            break;
        }
        const std::size_t count = static_cast<std::size_t>(got);
        const std::size_t room = sizeof(result.output) - 1 - total;
        const std::size_t copy = count < room ? count : room;
        if (copy > 0) {
            std::memcpy(result.output + total, buffer, copy);
            total += copy;
        }
    }
    close(pipeFds[0]);
    result.output[total] = '\0';
    result.length = total;

    int status = 0;
    for (;;) {
        const pid_t waited = waitpid(pid, &status, 0);
        if (waited < 0 && errno == EINTR) {
            continue;
        }
        break;
    }
    if (WIFEXITED(status)) {
        result.exited = true;
        result.exitCode = WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
        result.signaled = true;
        result.termSignal = WTERMSIG(status);
    }
    return result;
}

void PrintEscaped(const char* text, std::size_t length) {
    const std::size_t limit = length < 12000 ? length : 12000;
    for (std::size_t i = 0; i < limit; ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c == '\n') {
            std::fputs("\\n", stdout);
        } else if (c == '\r') {
            std::fputs("\\r", stdout);
        } else if (c == '\t') {
            std::fputs("\\t", stdout);
        } else if (c == '"') {
            std::fputs("\\\"", stdout);
        } else if (c < 32U || c >= 127U) {
            std::printf("\\x%02x", static_cast<unsigned int>(c));
        } else {
            std::fputc(static_cast<int>(c), stdout);
        }
    }
    if (length > limit) {
        std::fputs("...", stdout);
    }
}

struct Scenario {
    const char* Name;
    void (*Fn)();
};

} // namespace

int main(int argc, char** argv) {
    DisableCoreDumps();
    const Scenario scenarios[] = {
        {"vector_oob_rw", &ScenarioVectorOob},
        {"vector_reserve_huge", &ScenarioVectorReserveHuge},
        {"string_reserve_huge", &ScenarioStringReserveHuge},
        {"map_operator_access", &ScenarioMapOperatorAccess},
        {"map_find_unchecked", &ScenarioMapFindUnchecked},
        {"double_free_raw", &ScenarioDoubleFreeRaw},
        {"invalid_free", &ScenarioInvalidFree},
        {"numeric_alignment", &ScenarioNumericAlignment},
        {"safe_smart_ptr", &ScenarioDoubleFreeSafeSmartPtr},
    };
    const int scenarioCount =
        static_cast<int>(sizeof(scenarios) / sizeof(scenarios[0]));

    if (argc > 1) {
        const int index = std::atoi(argv[1]);
        if (index < 0 || index >= scenarioCount) {
            return 64;
        }
        scenarios[index].Fn();
        std::fflush(stdout);
        std::fflush(stderr);
        return 0;
    }

    setvbuf(stdout, nullptr, _IONBF, 0);
    std::printf("PROBE_SUITE label=%s scenarios=%d\n", PROBE_LABEL,
                scenarioCount);
    for (int i = 0; i < scenarioCount; ++i) {
        const ChildResult child = RunChild(scenarios[i].Fn);
        std::printf("PROBE label=%s scenario=%s status=", PROBE_LABEL,
                    scenarios[i].Name);
        if (child.exited) {
            std::printf("exited:%d", child.exitCode);
        } else if (child.signaled) {
            std::printf("signaled:%d", child.termSignal);
        } else {
            std::printf("unknown");
        }
        std::fputs(" output=\"", stdout);
        PrintEscaped(child.output, child.length);
        std::fputs("\"\n", stdout);
    }
    return 0;
}
