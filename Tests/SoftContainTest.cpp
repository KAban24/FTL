// Tests for SF soft containment across containers, strings and Hard allocator.
// Тесты мягкой обработки SF для контейнеров, строк и жёсткого аллокатора.
//
// This test file uses POSIX fork/pipe/pthread/CRT; library headers stay
// FTL-only. The build mode is selected by NDEBUG (Debug fail-fast, Release
// soft containment); all tiers are exercised at compile time.
// Файл теста использует POSIX fork/pipe/pthread/CRT; библиотечные заголовки
// остаются без STL. Режим задаётся NDEBUG, уровни проверяются на этапе сборки.

#include "alloc.hpp"
#include "config.hpp"
#include "containers.hpp"
#include "contract.hpp"
#include "diagnostics.hpp"
#include "ptr.hpp"

#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <pthread.h>
#include <sched.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

struct BigMove {
    static int MoveCalls;
    ftl::sf::u64 payload;
    ftl::sf::u8 Pad[256];

    explicit BigMove(ftl::sf::u64 initial = 0) noexcept : payload(initial) {}
    BigMove(const BigMove&) = delete;
    BigMove& operator=(const BigMove&) = delete;
    BigMove(BigMove&& other) noexcept : payload(other.payload) {
        other.payload = 0;
        ++MoveCalls;
    }
    BigMove& operator=(BigMove&& other) noexcept {
        if (this != &other) {
            payload = other.payload;
            other.payload = 0;
        }
        return *this;
    }
};
int BigMove::MoveCalls = 0;

struct BigKey {
    int value;
    int Padding[15];

    explicit BigKey(int initial = 0) noexcept : value(initial) {}
    BigKey(const BigKey&) = delete;
    BigKey& operator=(const BigKey&) = delete;
    BigKey(BigKey&& other) noexcept : value(other.value) {
        other.value = -1;
    }
    BigKey& operator=(BigKey&& other) noexcept {
        if (this != &other) {
            value = other.value;
            other.value = -1;
        }
        return *this;
    }
    bool operator==(const BigKey& other) const noexcept {
        return value == other.value;
    }
};

namespace ftl::sf {
template <>
struct Hash<BigKey> {
    usize operator()(const BigKey& key) const noexcept {
        return static_cast<usize>(key.value);
    }
};
} // namespace ftl::sf

namespace {

int gFailures = 0;

void CheckImpl(bool condition, const char* expression, int line,
               const char* label) noexcept {
    if (!condition) {
        ++gFailures;
        std::fprintf(stderr, "FAIL line %d [%s]: %s\n", line,
                     label != nullptr ? label : "", expression);
    }
}

#define CHECK(condition) \
    CheckImpl(static_cast<bool>(condition), #condition, __LINE__, nullptr)
#define CHECK_MSG(condition, label) \
    CheckImpl(static_cast<bool>(condition), #condition, __LINE__, (label))

bool Contains(const char* text, const char* needle) noexcept {
    return text != nullptr && needle != nullptr &&
           std::strstr(text, needle) != nullptr;
}

char gCaptured[16384];
std::size_t gCapturedLength = 0;
int gSinkCalls = 0;

void CaptureSink(const char* message, ftl::sf::contract::usize length,
                 void*) noexcept {
    ++gSinkCalls;
    const std::size_t count = static_cast<std::size_t>(length);
    const std::size_t room = (sizeof(gCaptured) - 1) - gCapturedLength;
    const std::size_t copy = count < room ? count : room;
    if (copy > 0 && message != nullptr) {
        std::memcpy(gCaptured + gCapturedLength, message, copy);
        gCapturedLength += copy;
    }
    gCaptured[gCapturedLength] = '\0';
}

void ResetCapture() noexcept {
    gCaptured[0] = '\0';
    gCapturedLength = 0;
    gSinkCalls = 0;
}

void CheckBilingual(const char* label, const char* enFragment = nullptr,
                    const char* ruFragment = nullptr) noexcept {
    CHECK_MSG(gSinkCalls > 0, label);
    CHECK_MSG(Contains(gCaptured, "[FTL-CONT-"), label);
    CHECK_MSG(Contains(gCaptured, " EN: "), label);
    CHECK_MSG(Contains(gCaptured, " | RU: "), label);
    CHECK_MSG(Contains(gCaptured, " | FIX: EN: "), label);
    if (enFragment != nullptr) {
        CHECK_MSG(Contains(gCaptured, enFragment), label);
    }
    if (ruFragment != nullptr) {
        CHECK_MSG(Contains(gCaptured, ruFragment), label);
    }
}

std::atomic<ftl::sf::u64> gDiagMessages{0};
void QuietDiagSink(const char* text, ftl::sf::usize length,
                   void* user) noexcept {
    (void)text;
    (void)length;
    auto* count = static_cast<std::atomic<ftl::sf::u64>*>(user);
    count->fetch_add(1, std::memory_order_relaxed);
}

void UseContractCapture() noexcept {
    ftl::sf::contract::ResetContractHooks();
    ftl::sf::contract::SetContractSink(&CaptureSink, nullptr);
    ftl::sf::diag::SetSink(&QuietDiagSink, &gDiagMessages);
}

struct MoveTracked {
    static int MoveCtors;
    static int MoveAssigns;
    int value;

    explicit MoveTracked(int initial = 0) noexcept : value(initial) {}
    MoveTracked(const MoveTracked& other) noexcept : value(other.value) {}
    MoveTracked(MoveTracked&& other) noexcept : value(other.value) {
        other.value = -1;
        ++MoveCtors;
    }
    MoveTracked& operator=(const MoveTracked& other) noexcept {
        if (this != &other) {
            value = other.value;
        }
        return *this;
    }
    MoveTracked& operator=(MoveTracked&& other) noexcept {
        if (this != &other) {
            value = other.value;
            other.value = -1;
        }
        ++MoveAssigns;
        return *this;
    }
};

int MoveTracked::MoveCtors = 0;
int MoveTracked::MoveAssigns = 0;

struct Immovable {
    int value;
    explicit Immovable(int initial) noexcept : value(initial) {}
    Immovable(const Immovable&) = delete;
    Immovable(Immovable&&) = delete;
    Immovable& operator=(const Immovable&) = delete;
    Immovable& operator=(Immovable&&) = delete;
};

struct ImmovableAlias {
    int value;
    explicit ImmovableAlias(int* source) noexcept
        : value(source != nullptr ? *source : -1) {}
    ImmovableAlias(const ImmovableAlias&) = delete;
    ImmovableAlias(ImmovableAlias&&) = delete;
    ImmovableAlias& operator=(const ImmovableAlias&) = delete;
    ImmovableAlias& operator=(ImmovableAlias&&) = delete;
};

struct ImmovableHolder {
    ftl::sf::String s;
    explicit ImmovableHolder(const char* text) noexcept : s(text) {}
    explicit ImmovableHolder(const ftl::sf::String& text) noexcept : s(text) {}
    ImmovableHolder(const ImmovableHolder&) = delete;
    ImmovableHolder(ImmovableHolder&&) = delete;
    ImmovableHolder& operator=(const ImmovableHolder&) = delete;
    ImmovableHolder& operator=(ImmovableHolder&&) = delete;
};

struct ImmovableCharHolder {
    ftl::sf::String s;
    explicit ImmovableCharHolder(const char* text) noexcept : s(text) {}
    explicit ImmovableCharHolder(char value) noexcept {
        const char single[1] = {value};
        s = ftl::sf::String(single, 1);
    }
    ImmovableCharHolder(const ImmovableCharHolder&) = delete;
    ImmovableCharHolder(ImmovableCharHolder&&) = delete;
    ImmovableCharHolder& operator=(const ImmovableCharHolder&) = delete;
    ImmovableCharHolder& operator=(ImmovableCharHolder&&) = delete;
};

// ---------------------------------------------------------------------------
// Platform hooks for deterministic OOM injection.
// Платформенные хуки для детерминированного OOM.
// ---------------------------------------------------------------------------
std::atomic<int> gFailAlloc{0};
std::atomic<unsigned> gHookReleaseCalls{0};
std::atomic<bool> gReenterOnRelease{false};
std::atomic<bool> gReenteredInRelease{false};

void* HookReserve(ftl::Size bytes) noexcept {
    if (gFailAlloc.load(std::memory_order_relaxed) != 0) {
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
    return gFailAlloc.load(std::memory_order_relaxed) == 0;
}

void HookDecommit(void*, ftl::Size) noexcept {}

void HookRelease(void* pointer, ftl::Size bytes) noexcept {
    if (pointer != nullptr) {
        gHookReleaseCalls.fetch_add(1, std::memory_order_relaxed);
        if (gReenterOnRelease.load(std::memory_order_relaxed) &&
            !gReenteredInRelease.exchange(true, std::memory_order_acq_rel)) {
            void* reentrant = ftl::sf::AllocBytes(64);
            if (reentrant != nullptr) {
                ftl::sf::FreeBytes(reentrant);
            }
        }
        munmap(pointer, bytes);
    }
}

ftl::Size HookPageSize() noexcept {
    const long page = sysconf(_SC_PAGESIZE);
    return page > 0 ? static_cast<ftl::Size>(page) : static_cast<ftl::Size>(4096);
}

void HookWrite(const char*, ftl::Size) noexcept {}

const ftl::PlatformHooks kHooks = {
    &HookReserve, &HookCommit, &HookDecommit, &HookRelease, &HookPageSize,
    &HookWrite,
};

// ---------------------------------------------------------------------------
// OOM path for HashMap::operator[] (must run before any SF allocation).
// Путь OOM для HashMap::operator[] (до первого выделения SF).
// ---------------------------------------------------------------------------
[[maybe_unused]] void TestHashMapOom() {
    if constexpr (!ftl::sf::kSoftContain) {
        return;
    }
    UseContractCapture();
    gFailAlloc.store(0, std::memory_order_relaxed);
    // Warm up the platform/arena once with a different size class so later
    // commit failure is a recoverable OOM, not a one-shot arena init failure.
    // Прогреваем арену другим классом размера, чтобы отказ commit был OOM.
    void* warm = ftl::sf::AllocBytes(8, 16);
    CHECK(warm != nullptr);
    gFailAlloc.store(1, std::memory_order_relaxed);
    ResetCapture();

    ftl::sf::HashMap<int, int> map;
    int& sink = map[1];
    CHECK(&sink == &ftl::sf::detail::OutOfBoundsSink<int>());
    CheckBilingual("hashmap operator[] OOM", "HashMap operator[]",
                   "HashMap operator[]");
    CHECK(map.empty());
    CHECK(map.size() == 0);

    ResetCapture();
    CHECK(!map.insert(2, 3));
    CheckBilingual("hashmap insert OOM");
    CHECK(map.empty());

    gFailAlloc.store(0, std::memory_order_relaxed);
    ftl::sf::FreeBytes(warm);
    ftl::sf::contract::ResetContractHooks();
}

// ---------------------------------------------------------------------------
// Valid paths stay quiet.
// Валидные пути не пишут диагностику.
// ---------------------------------------------------------------------------
[[maybe_unused]] void TestValidPathsQuiet() {
    UseContractCapture();
    ResetCapture();
    ftl::sf::diag::ResetStats();
    std::atomic<ftl::sf::u64> diagCalls{0};
    ftl::sf::diag::SetSink(&QuietDiagSink, &diagCalls);
    ftl::sf::diag::SetEnabled(true);
    ftl::sf::diag::SetMinSeverity(ftl::sf::diag::Severity::Info);

    ftl::sf::Vector<int> vector;
    CHECK(vector.reserve(8));
    CHECK(vector.push_back(1));
    CHECK(vector.push_back(2));
    CHECK(vector.emplace_back(3));
    CHECK(vector.insert(1, 9));
    CHECK(vector.erase(1));
    CHECK(vector.resize(4, 7));
    CHECK(vector.resize(3));
    CHECK(vector.front() == 1 && vector.back() == 3);
    CHECK(vector[1] == 2);
    const ftl::sf::Vector<int>& constVector = vector;
    CHECK(constVector[0] == 1 && constVector.back() == 3);

    ftl::sf::Array<int, 3> array;
    array.fill(5);
    CHECK(array[0] == 5 && array.back() == 5);
    const ftl::sf::Array<int, 3>& constArray = array;
    CHECK(constArray.front() == 5);

    ftl::sf::Span<int> span(array.data(), array.size());
    CHECK(span[0] == 5 && span.front() == 5 && span.back() == 5);
    ftl::sf::Span<const int> constSpan(array.data(), array.size());
    CHECK(constSpan[1] == 5);
    const ftl::sf::Span<int> constView(array.data(), array.size());
    CHECK(constView[2] == 5);

    ftl::sf::Deque<int> deque;
    CHECK(deque.reserve(16));
    CHECK(deque.push_back(2));
    CHECK(deque.push_front(1));
    CHECK(deque[0] == 1 && deque.back() == 2);
    const ftl::sf::Deque<int>& constDeque = deque;
    CHECK(constDeque.front() == 1 && constDeque[1] == 2);

    ftl::sf::List<int> list;
    CHECK(list.push_back(10));
    CHECK(list.push_front(9));
    CHECK(list.front() == 9 && list.back() == 10);
    const ftl::sf::List<int>& constList = list;
    CHECK(constList.front() == 9 && constList.back() == 10);

    ftl::sf::Optional<int> optional(42);
    CHECK(optional.has_value());
    CHECK(*optional == 42 && optional.value() == 42);
    CHECK(*optional.operator->() == 42);
    const ftl::sf::Optional<int>& constOptional = optional;
    CHECK(*constOptional == 42 && constOptional.value() == 42);
    CHECK(*constOptional.operator->() == 42);

    ftl::sf::HashMap<int, int> map;
    CHECK(map.insert(1, 10));
    CHECK(map.try_insert(2, 20));
    CHECK(map[1] == 10);
    CHECK(map[3] == 0);
    CHECK(map.erase(2));
    CHECK(map.reserve(32));
    CHECK(map.rehash(64));
    ftl::sf::HashMap<int, int> constMap;
    CHECK(constMap.insert(5, 50));
    CHECK(*constMap.find(5) == 50);

    ftl::sf::HashSet<int> set;
    CHECK(set.insert(1));
    CHECK(set.reserve(16));
    CHECK(set.contains(1));

    ftl::sf::String text("abc");
    CHECK(text.reserve(32));
    CHECK(text.append("def"));
    CHECK(text.push_back('g'));
    CHECK(text == "abcdefg");
    CHECK(text.Validate());
    CHECK(text.append(ftl::sf::String("h")));

    CHECK(gSinkCalls == 0);
    CHECK(gCapturedLength == 0);
    CHECK(diagCalls.load(std::memory_order_relaxed) == 0);
    CHECK(ftl::sf::diag::GetStats().Messages == 0);
    ftl::sf::diag::SetSink(nullptr, nullptr);
    ftl::sf::contract::ResetContractHooks();
}

// ---------------------------------------------------------------------------
// Vector::insert preserves order for move-only/move-sensitive elements.
// Vector::insert сохраняет порядок для move-only/move-чувствительных типов.
// ---------------------------------------------------------------------------
[[maybe_unused]] void TestVectorInsertOrder() {
    UseContractCapture();
    ResetCapture();

    ftl::sf::Vector<ftl::sf::String> strings;
    CHECK(strings.push_back(ftl::sf::String("a")));
    CHECK(strings.push_back(ftl::sf::String("b")));
    CHECK(strings.push_back(ftl::sf::String("c")));
    CHECK(strings.insert(1, ftl::sf::String("x")));
    CHECK(strings.size() == 4);
    CHECK(strings[0] == "a" && strings[1] == "x" &&
          strings[2] == "b" && strings[3] == "c");
    CHECK(strings[2].Validate() && strings[3].Validate());

    ftl::sf::Vector<ftl::sf::UniquePtr<int>> pointers;
    CHECK(pointers.emplace_back(ftl::sf::make_unique<int>(1)));
    CHECK(pointers.emplace_back(ftl::sf::make_unique<int>(2)));
    CHECK(pointers.emplace_back(ftl::sf::make_unique<int>(3)));
    CHECK(pointers.insert(1, ftl::sf::make_unique<int>(9)));
    CHECK(pointers.size() == 4);
    CHECK(pointers[0].get() != nullptr && *pointers[0] == 1);
    CHECK(pointers[1].get() != nullptr && *pointers[1] == 9);
    CHECK(pointers[2].get() != nullptr && *pointers[2] == 2);
    CHECK(pointers[3].get() != nullptr && *pointers[3] == 3);

    ftl::sf::Vector<MoveTracked> tracked;
    CHECK(tracked.emplace_back(10));
    CHECK(tracked.emplace_back(20));
    CHECK(tracked.emplace_back(30));
    MoveTracked::MoveCtors = 0;
    MoveTracked::MoveAssigns = 0;
    MoveTracked extra(99);
    CHECK(tracked.insert(1, extra));
    CHECK(tracked.size() == 4);
    CHECK(tracked[0].value == 10 && tracked[1].value == 99 &&
          tracked[2].value == 20 && tracked[3].value == 30);
    CHECK(MoveTracked::MoveCtors == 1);
    CHECK(MoveTracked::MoveAssigns == 2);
    CHECK(gSinkCalls == 0);
    ftl::sf::contract::ResetContractHooks();
}

// ---------------------------------------------------------------------------
// Optional::emplace handles self-aliasing arguments before reset().
// Optional::emplace обрабатывает self-alias аргументы до reset().
// ---------------------------------------------------------------------------
[[maybe_unused]] void TestOptionalSelfEmplace() {
    UseContractCapture();
    ResetCapture();
    ftl::sf::Optional<ftl::sf::String> optional(ftl::sf::String(
        "heap allocated value string 1234567890"));
    CHECK(optional.has_value());
    CHECK(optional->size() > 15);
    ftl::sf::String expected = *optional;
    optional.emplace(*optional);
    CHECK(optional.has_value());
    CHECK(*optional == expected && optional->Validate());
    optional.emplace(ftl::Move(*optional));
    CHECK(optional.has_value());
    CHECK(*optional == expected && optional->Validate());

    ftl::sf::Optional<ftl::sf::String> pointerAlias(ftl::sf::String(
        "heap pointer alias string 1234567890"));
    CHECK(pointerAlias.has_value() && pointerAlias->size() > 15);
    ftl::sf::String pointerExpected = *pointerAlias;
    pointerAlias.emplace(pointerAlias->c_str());
    CHECK(pointerAlias.has_value());
    CHECK(*pointerAlias == pointerExpected && pointerAlias->Validate());
    pointerAlias.emplace(pointerAlias->data(), pointerAlias->size());
    CHECK(pointerAlias.has_value());
    CHECK(*pointerAlias == pointerExpected && pointerAlias->Validate());

    ftl::sf::Optional<ftl::sf::String> inlineSmall(ftl::sf::String("abc"));
    CHECK(inlineSmall.has_value() && inlineSmall->size() <= 15);
    inlineSmall.emplace(inlineSmall->c_str());
    CHECK(inlineSmall.has_value() && *inlineSmall == "abc" &&
          inlineSmall->Validate());

    ftl::sf::Optional<int> number(42);
    int* pointer = &number.value();
    number.emplace(*pointer);
    CHECK(number.has_value() && number.value() == 42);
    ftl::sf::Optional<int> scalar(7);
    scalar.emplace(scalar.value());
    CHECK(scalar.has_value() && scalar.value() == 7);

    ftl::sf::Optional<Immovable> immovable;
    Immovable& placed = immovable.emplace(7);
    CHECK(immovable.has_value());
    CHECK(&placed == immovable.operator->());
    CHECK(immovable->value == 7);
    immovable.emplace(9);
    CHECK(immovable.has_value() && immovable->value == 9);

    ftl::sf::Optional<ImmovableAlias> immovableAlias;
    int seed = 17;
    ImmovableAlias& seeded = immovableAlias.emplace(&seed);
    CHECK(&seeded == immovableAlias.operator->());
    CHECK(immovableAlias.has_value() && immovableAlias->value == 17);
    ResetCapture();
    ImmovableAlias& preserved = immovableAlias.emplace(&immovableAlias->value);
    CHECK_MSG(gSinkCalls > 0, "immovable alias diagnostic");
    CHECK_MSG(Contains(gCaptured, "[FTL-CONT-"), "immovable alias code");
    CHECK_MSG(Contains(gCaptured, " EN: "), "immovable alias en");
    CHECK_MSG(Contains(gCaptured, " | RU: "), "immovable alias ru");
    CHECK_MSG(Contains(gCaptured, "Optional::emplace"),
              "immovable alias message");
    CHECK(&preserved == immovableAlias.operator->());
    CHECK(immovableAlias.has_value() && immovableAlias->value == 17);
    CHECK(gSinkCalls > 0);

    ftl::sf::Optional<ImmovableHolder> holder;
    holder.emplace("heap owned holder value 1234567890");
    CHECK(holder.has_value() && holder->s.size() > 15);
    CHECK(holder->s.Validate());
    ftl::sf::String expectedHolder = holder->s;
    auto expectHolderRejected = [&holder, &expectedHolder]() {
        ResetCapture();
        ImmovableHolder& kept = holder.emplace(holder->s.c_str());
        CHECK_MSG(gSinkCalls > 0, "holder alias diagnostic");
        CHECK_MSG(Contains(gCaptured, "[FTL-CONT-"), "holder alias code");
        CHECK_MSG(Contains(gCaptured, " EN: "), "holder alias en");
        CHECK_MSG(Contains(gCaptured, " | RU: "), "holder alias ru");
        CHECK(&kept == holder.operator->());
        CHECK(holder.has_value() && holder->s == expectedHolder);
        CHECK(holder->s.Validate());
    };
    expectHolderRejected();
    ResetCapture();
    ImmovableHolder& keptData = holder.emplace(holder->s.data());
    CHECK_MSG(gSinkCalls > 0, "holder data alias diagnostic");
    CHECK_MSG(Contains(gCaptured, "[FTL-CONT-"), "holder data code");
    CHECK(&keptData == holder.operator->());
    CHECK(holder.has_value() && holder->s == expectedHolder);
    ftl::sf::String replacement("replacement value 1234567890");
    ResetCapture();
    ImmovableHolder& keptRef = holder.emplace(replacement);
    CHECK_MSG(gSinkCalls > 0, "holder string ref diagnostic");
    CHECK_MSG(Contains(gCaptured, "[FTL-CONT-"), "holder ref code");
    CHECK(&keptRef == holder.operator->());
    CHECK(holder.has_value() && holder->s == expectedHolder);
    CHECK(holder->s.Validate());

    ftl::sf::Optional<ImmovableCharHolder> charHolder;
    charHolder.emplace("heap char holder value 1234567890");
    CHECK(charHolder.has_value() && charHolder->s.Validate());
    ftl::sf::String expectedChar = charHolder->s;
    ResetCapture();
    ImmovableCharHolder& charKept =
        charHolder.emplace(charHolder->s.c_str()[0]);
    CHECK_MSG(gSinkCalls > 0, "char lvalue alias diagnostic");
    CHECK_MSG(Contains(gCaptured, "[FTL-CONT-"), "char lvalue code");
    CHECK_MSG(Contains(gCaptured, " EN: "), "char lvalue en");
    CHECK_MSG(Contains(gCaptured, " | RU: "), "char lvalue ru");
    CHECK(&charKept == charHolder.operator->());
    CHECK(charHolder.has_value() && charHolder->s == expectedChar);
    CHECK(charHolder->s.Validate());
    const ftl::sf::String& constCharString = charHolder->s;
    ResetCapture();
    ImmovableCharHolder& constCharKept =
        charHolder.emplace(constCharString.c_str()[0]);
    CHECK_MSG(gSinkCalls > 0, "const char lvalue alias diagnostic");
    CHECK_MSG(Contains(gCaptured, "[FTL-CONT-"), "const char lvalue code");
    CHECK(&constCharKept == charHolder.operator->());
    CHECK(charHolder.has_value() && charHolder->s == expectedChar);
    CHECK(charHolder->s.Validate());

    ftl::sf::Optional<ImmovableCharHolder> scalarCharHolder;
    scalarCharHolder.emplace('z');
    CHECK(scalarCharHolder.has_value() && scalarCharHolder->s.size() == 1);
    CHECK(scalarCharHolder->s.c_str()[0] == 'z');
    scalarCharHolder.emplace('y');
    CHECK(scalarCharHolder.has_value() && scalarCharHolder->s.size() == 1);
    CHECK(scalarCharHolder->s.c_str()[0] == 'y');
    ftl::sf::contract::ResetContractHooks();
}

// ---------------------------------------------------------------------------
// Bool/nullptr graceful failure paths: log and return false in all tiers.
// Bool/nullptr пути: лог и false на всех уровнях, без trap.
// ---------------------------------------------------------------------------
[[maybe_unused]] void TestBoolFailurePaths() {
    UseContractCapture();
    ftl::sf::Vector<int> vector;
    CHECK(vector.push_back(1));

    ResetCapture();
    CHECK(!vector.reserve(ftl::sf::kInvalidIndex));
    CheckBilingual("vector reserve overflow", "reserve size overflow",
                   "Переполнение размера reserve");
    CHECK(vector.size() == 1 && vector[0] == 1);

    ResetCapture();
    CHECK(!vector.reserve(ftl::sf::kInvalidIndex / sizeof(int) + 1));
    CheckBilingual("vector reserve overflow sizeof");
    CHECK(vector.size() == 1);

    ResetCapture();
    CHECK(!vector.insert(vector.size() + 4, 99));
    CheckBilingual("vector insert invalid", "insert index out of range",
                   "Индекс insert у Vector вне диапазона");
    CHECK_MSG(Contains(gCaptured, "expr: insert index <= size()"),
              "insert expression");
    CHECK_MSG(Contains(gCaptured, "Check insert index against size()"),
              "insert advice");
    CHECK_MSG(!Contains(gCaptured, "at() bounds"), "insert not at()");
    CHECK(vector.size() == 1 && vector[0] == 1);

    ResetCapture();
    CHECK(!vector.erase(vector.size()));
    CheckBilingual("vector erase invalid", "erase index out of range",
                   "Индекс erase у Vector вне диапазона");
    CHECK_MSG(Contains(gCaptured, "expr: erase index < size()"),
              "erase expression");
    CHECK_MSG(Contains(gCaptured, "Check erase index against size()"),
              "erase advice");
    CHECK_MSG(!Contains(gCaptured, "at() bounds"), "erase not at()");
    CHECK(vector.size() == 1);

    ResetCapture();
    CHECK(vector.at(5) == nullptr);
    CheckBilingual("vector at invalid", "returning nullptr",
                   "возвращён nullptr");
    CHECK_MSG(Contains(gCaptured, "expr: at() bounds"), "at() expression");
    CHECK_MSG(Contains(gCaptured, "Check at() result for nullptr"),
              "at() advice");

    ResetCapture();
    ftl::sf::Deque<int> deque;
    CHECK(deque.push_back(1));
    ResetCapture();
    CHECK(!deque.reserve(ftl::sf::kInvalidIndex));
    CheckBilingual("deque reserve overflow", "reserve size overflow",
                   "Переполнение размера reserve у Deque");
    CHECK(deque.size() == 1 && deque[0] == 1);

    ftl::sf::Array<int, 2> array{};
    ResetCapture();
    CHECK(array.at(4) == nullptr);
    CheckBilingual("array at invalid");

    ftl::sf::Span<int> span(array.data(), array.size());
    ResetCapture();
    CHECK(span.at(4) == nullptr);
    CheckBilingual("span at invalid");

    ftl::sf::String text("abc");
    ResetCapture();
    CHECK(!text.reserve(ftl::sf::kInvalidIndex));
    CheckBilingual("string reserve overflow", "reserve size overflow",
                   "Переполнение размера reserve у String");
    CHECK(text == "abc" && text.Validate());

    ResetCapture();
    CHECK(!text.append("x", ftl::sf::kInvalidIndex));
    CheckBilingual("string append overflow", "append size overflow",
                   "Переполнение размера при append");
    CHECK(text == "abc" && text.Validate());

    ftl::sf::HashMap<int, int> map;
    ResetCapture();
    CHECK(!map.reserve(ftl::sf::kInvalidIndex));
    CheckBilingual("hashmap reserve overflow", "reserve size overflow",
                   "Переполнение размера reserve у HashMap");
    CHECK(map.empty());

    ResetCapture();
    CHECK(!map.rehash(ftl::sf::kInvalidIndex));
    CheckBilingual("hashmap rehash overflow", "rehash size overflow",
                   "Переполнение размера rehash");
    CHECK(map.empty());

    ftl::sf::HashSet<int> set;
    ResetCapture();
    CHECK(!set.reserve(ftl::sf::kInvalidIndex));
    CheckBilingual("hashset reserve overflow");
    CHECK(!set.rehash(ftl::sf::kInvalidIndex));
    ftl::sf::contract::ResetContractHooks();
}

// ---------------------------------------------------------------------------
// HashMap aliased move-only values survive rehash (no dangling reference).
// Алиасы move-only значений в HashMap переживают rehash без висячих ссылок.
// ---------------------------------------------------------------------------
[[maybe_unused]] void TestHashMapAliasedMoveOnly() {
    UseContractCapture();
    ResetCapture();
    ftl::sf::HashMap<int, ftl::sf::UniquePtr<int>> map;
    for (int i = 0; i < 5; ++i) {
        CHECK(map.insert(i, ftl::sf::make_unique<int>(i * 10)));
    }
    CHECK(map.capacity() == 8 && map.size() == 5);
    int* movedPointer = map.find(0)->get();
    CHECK(movedPointer != nullptr);
    CHECK(map.insert(100, ftl::Move(*map.find(0))));
    CHECK(map.size() == 6);
    CHECK(map.find(100) != nullptr);
    CHECK(map.find(100)->get() == movedPointer);
    CHECK(**map.find(100) == 0);
    CHECK(map.find(0) != nullptr && map.find(0)->get() == nullptr);
    CHECK(map.Validate());

    ftl::sf::HashMap<int, ftl::sf::UniquePtr<int>> second;
    for (int i = 0; i < 5; ++i) {
        CHECK(second.insert(i, ftl::sf::make_unique<int>(i * 20)));
    }
    CHECK(second.capacity() == 8 && second.size() == 5);
    int* secondPointer = second.find(2)->get();
    CHECK(secondPointer != nullptr);
    CHECK(second.try_insert(100, ftl::Move(*second.find(2))));
    CHECK(second.size() == 6);
    CHECK(second.find(100) != nullptr);
    CHECK(second.find(100)->get() == secondPointer);
    CHECK(**second.find(100) == 40);
    CHECK(second.find(2) != nullptr && second.find(2)->get() == nullptr);
    CHECK(second.Validate());
    CHECK(gSinkCalls == 0);
    ftl::sf::contract::ResetContractHooks();
}

// ---------------------------------------------------------------------------
// Failed rehash OOM must leave aliased move-only entries intact.
// Отказ rehash по OOM не должен портить алиасные move-only записи.
// ---------------------------------------------------------------------------
[[maybe_unused]] void TestHashMapAliasedInsertOom() {
    UseContractCapture();
    ResetCapture();

    // Key alias first: the aliased key comes from another entry's value.
    ftl::sf::HashMap<BigKey, BigKey> keyMap;
    for (int i = 0; i < 358; ++i) {
        CHECK(keyMap.insert(BigKey(i), BigKey(1000 + i)));
    }
    CHECK(keyMap.capacity() == 512 && keyMap.size() == 358);
    ftl::sf::HashMap<BigKey, BigKey>::Entry* keyEntry =
        keyMap.find_entry(BigKey(5));
    CHECK(keyEntry != nullptr && keyEntry->value.value == 1005);
    BigKey* aliasedKey = &keyEntry->value;
    gFailAlloc.store(1, std::memory_order_relaxed);
    ResetCapture();
    CHECK(!keyMap.insert(ftl::Move(*aliasedKey), BigKey(777)));
    gFailAlloc.store(0, std::memory_order_relaxed);
    CHECK(keyMap.size() == 358 && keyMap.capacity() == 512);
    CHECK(keyEntry->value.value == 1005);
    CHECK(keyMap.contains(BigKey(5)));
    CheckBilingual("hashmap aliased key OOM");
    CHECK(keyMap.Validate());
    CHECK(keyMap.insert(BigKey(1000), BigKey(1001)));
    CHECK(keyMap.size() == 359 && keyMap.contains(BigKey(1000)));
    CHECK(keyMap.Validate());

    ftl::sf::HashMap<int, BigMove> valueMap;
    for (int i = 0; i < 358; ++i) {
        CHECK(valueMap.insert(i, BigMove(static_cast<ftl::sf::u64>(i))));
    }
    CHECK(valueMap.capacity() == 512 && valueMap.size() == 358);
    BigMove::MoveCalls = 0;
    gFailAlloc.store(1, std::memory_order_relaxed);
    ResetCapture();
    CHECK(!valueMap.insert(1000, ftl::Move(*valueMap.find(5))));
    gFailAlloc.store(0, std::memory_order_relaxed);
    CHECK(valueMap.size() == 358 && valueMap.capacity() == 512);
    CHECK(valueMap.find(5) != nullptr && valueMap.find(5)->payload == 5);
    CHECK(BigMove::MoveCalls == 0);
    CheckBilingual("hashmap aliased value OOM");
    CHECK(valueMap.Validate());
    CHECK(valueMap.insert(1000, ftl::Move(*valueMap.find(5))));
    CHECK(valueMap.size() == 359 && valueMap.capacity() == 1024);
    CHECK(valueMap.find(1000) != nullptr &&
          valueMap.find(1000)->payload == 5);
    CHECK(valueMap.find(5) != nullptr && valueMap.find(5)->payload == 0);
    CHECK(valueMap.Validate());
    ftl::sf::contract::ResetContractHooks();
}

// ---------------------------------------------------------------------------
// HashMap aliased String copies detect OOM instead of inserting corrupt keys.
// Алиасные копии String в HashMap ловят OOM вместо порчи ключей.
// ---------------------------------------------------------------------------
[[maybe_unused]] void TestHashMapAliasedCopyOom() {
    UseContractCapture();
    char buffer[10001];
    for (int i = 0; i < 10000; ++i) {
        buffer[i] = static_cast<char>('a' + (i % 26));
    }
    buffer[10000] = '\0';
    ftl::sf::String bigValue(buffer, 10000);
    CHECK(bigValue.size() == 10000 && bigValue.Validate());

    ftl::sf::HashMap<ftl::sf::String, ftl::sf::String> map;
    CHECK(map.reserve(16));
    CHECK(map.insert(ftl::sf::String("seed"), bigValue));
    CHECK(map.size() == 1 && map.Validate());
    ftl::sf::String shortValue("x");
    ftl::sf::String shortKey("newk");
    const ftl::sf::String& aliased = map.begin()->value;

    gFailAlloc.store(1, std::memory_order_relaxed);
    ResetCapture();
    CHECK(!map.insert(aliased, shortValue));
    CheckBilingual("hashmap aliased const insert OOM");
    CHECK(map.size() == 1 && map.Validate());

    ResetCapture();
    CHECK(!map.insert(aliased, ftl::sf::String("y")));
    CheckBilingual("hashmap aliased forward insert OOM");
    CHECK(map.size() == 1 && map.Validate());

    ResetCapture();
    CHECK(!map.try_insert(aliased, shortValue));
    CheckBilingual("hashmap aliased try_insert OOM");
    CHECK(map.size() == 1 && map.Validate());

    ResetCapture();
    CHECK(!map.insert(shortKey, bigValue));
    CheckBilingual("hashmap insert copy OOM");
    CHECK(map.size() == 1 && map.Validate());

    if constexpr (ftl::sf::kSoftContain) {
        ResetCapture();
        ftl::sf::String& sink = map[aliased];
        CHECK(&sink == &ftl::sf::detail::OutOfBoundsSink<ftl::sf::String>());
        CheckBilingual("hashmap operator[] aliased key OOM");
        CHECK(map.size() == 1 && map.Validate());

        ResetCapture();
        ftl::sf::String& keySink = map[bigValue];
        CHECK(&keySink ==
              &ftl::sf::detail::OutOfBoundsSink<ftl::sf::String>());
        CheckBilingual("hashmap operator[] key copy OOM");
        CHECK(map.size() == 1 && map.Validate());
    }
    gFailAlloc.store(0, std::memory_order_relaxed);
    CHECK(map.size() == 1 && map.Validate());
    CHECK(map.begin()->key == "seed");

    ResetCapture();
    CHECK(map.insert(ftl::sf::String("extra"), ftl::sf::String("value")));
    CHECK(map.size() == 2);
    CHECK(gSinkCalls == 0);

    ftl::sf::HashMap<ftl::sf::String, ftl::sf::String> mixed;
    CHECK(mixed.reserve(16));
    CHECK(mixed.insert(ftl::sf::String("first"), bigValue));
    ftl::sf::String bigValue2(bigValue);
    CHECK(bigValue2.size() == 10000 && bigValue2.Validate());
    CHECK(mixed.insert(ftl::sf::String("second"), bigValue2));
    CHECK(mixed.size() == 2 && mixed.Validate());
    ftl::sf::HashMap<ftl::sf::String, ftl::sf::String>::Entry* firstEntry =
        mixed.find_entry(ftl::sf::String("first"));
    ftl::sf::HashMap<ftl::sf::String, ftl::sf::String>::Entry* secondEntry =
        mixed.find_entry(ftl::sf::String("second"));
    CHECK(firstEntry != nullptr && secondEntry != nullptr);
    gFailAlloc.store(1, std::memory_order_relaxed);
    ResetCapture();
    CHECK(!mixed.insert(ftl::Move(firstEntry->value), secondEntry->value));
    gFailAlloc.store(0, std::memory_order_relaxed);
    CheckBilingual("hashmap mixed aliased OOM");
    CHECK(mixed.size() == 2 && mixed.Validate());
    CHECK(firstEntry->value.size() == 10000 && firstEntry->value.Validate());
    CHECK(secondEntry->value.size() == 10000 && secondEntry->value.Validate());
    CHECK(secondEntry->value == bigValue2);
    CHECK(mixed.insert(ftl::sf::String("later"), ftl::sf::String("ok")));
    CHECK(mixed.size() == 3 && mixed.Validate());
    CHECK(mixed.find(ftl::sf::String("first")) != nullptr);
    CHECK(mixed.find(ftl::sf::String("second")) != nullptr);
    ftl::sf::contract::ResetContractHooks();
}

// ---------------------------------------------------------------------------
// String copy assignment from an empty reserved heap string on OOM keeps dst.
// Копирование пустой heap-строки с резервом при OOM не меняет получатель.
// ---------------------------------------------------------------------------
[[maybe_unused]] void TestStringAssignmentOom() {
    UseContractCapture();
    constexpr ftl::sf::usize kHeapReserve = static_cast<ftl::sf::usize>(1) << 20;
    ftl::sf::String source;
    CHECK(source.reserve(kHeapReserve));
    CHECK(source.empty());
    CHECK(source.capacity() >= kHeapReserve);
    ftl::sf::String destination("keep");
    gFailAlloc.store(1, std::memory_order_relaxed);
    ResetCapture();
    destination = source;
    gFailAlloc.store(0, std::memory_order_relaxed);
    CheckBilingual("string empty heap assign OOM",
                   "String allocation failed",
                   "Не удалось выделить память для String");
    CHECK(destination == "keep");
    CHECK(destination.Validate());
    CHECK(source.empty() && source.Validate());

    destination = source;
    CHECK(destination.empty());
    CHECK(destination.capacity() >= kHeapReserve);
    CHECK(destination.Validate());

    ftl::sf::String small("abc");
    ftl::sf::String heap("long heap string 1234567890");
    ftl::sf::String sso("sso");
    sso = small;
    CHECK(sso == "abc" && sso.Validate());
    sso = heap;
    CHECK(sso == "long heap string 1234567890" && sso.Validate());
    ftl::sf::contract::ResetContractHooks();
}

// ---------------------------------------------------------------------------
// Soft allocator failure paths (never trap): alignment fallback and overflow.
// Мягкие отказы аллокатора (без trap): выравнивание и переполнение.
// ---------------------------------------------------------------------------
[[maybe_unused]] void TestAllocSoftFailurePaths() {
    UseContractCapture();
    ResetCapture();
    void* alignedFallback = ftl::sf::AllocBytes(32, 3);
    CHECK(alignedFallback != nullptr);
    CheckBilingual("invalid alignment fallback",
                   "Invalid allocation alignment",
                   "Некорректное выравнивание выделения");
    CHECK((reinterpret_cast<ftl::sf::uptr>(alignedFallback) &
           (ftl::mt::kAllocAlignment - 1)) == 0);
    ftl::sf::FreeBytes(alignedFallback);

    ResetCapture();
    int* hugeArray = ftl::sf::AllocArray<int>(
        ftl::sf::kInvalidIndex / sizeof(int) + 1);
    CHECK(hugeArray == nullptr);
    CheckBilingual("AllocArray overflow", "Allocation size overflow",
                   "Переполнение размера выделения");

    if constexpr (ftl::sf::kHeavyChecks) {
        ResetCapture();
        void* hugeBytes = ftl::sf::AllocBytes(ftl::sf::kInvalidIndex, 16);
        CHECK(hugeBytes == nullptr);
        CheckBilingual("AllocHeavy overflow", "Allocation size overflow",
                       "Переполнение размера выделения");
    }
    ftl::sf::contract::ResetContractHooks();
}

// ---------------------------------------------------------------------------
// Release soft containment: operator[] and dereference UB paths.
// Мягкая обработка Release: operator[] и разыменование.
// ---------------------------------------------------------------------------
[[maybe_unused]] void TestSoftOperatorAccess() {
    if constexpr (!ftl::sf::kSoftContain) {
        return;
    }
    UseContractCapture();

    ftl::sf::Vector<int> vector;
    CHECK(vector.push_back(10));
    CHECK(vector.push_back(20));
    const ftl::sf::Vector<int>& constVector = vector;

    ResetCapture();
    int& vectorSink = vector[5];
    CHECK(&vectorSink == &ftl::sf::detail::OutOfBoundsSink<int>());
    CheckBilingual("vector nonconst oob", "Vector index out of range",
                   "Индекс Vector вне диапазона");
    vectorSink = 999;
    CHECK(vector.size() == 2 && vector[0] == 10 && vector[1] == 20);

    ResetCapture();
    const int& constVectorSink = constVector[5];
    CHECK(&constVectorSink == &ftl::sf::detail::OutOfBoundsConstSink<int>());
    CheckBilingual("vector const oob", "Vector index out of range",
                   "Индекс Vector вне диапазона");
    CHECK(vector.size() == 2 && vector[0] == 10 && vector[1] == 20);

    ftl::sf::Vector<int> emptyVector;
    ResetCapture();
    int& emptyFront = emptyVector.front();
    CHECK(&emptyFront == &ftl::sf::detail::OutOfBoundsSink<int>());
    CheckBilingual("vector empty front");
    ResetCapture();
    int& emptyBack = emptyVector.back();
    CHECK(&emptyBack == &ftl::sf::detail::OutOfBoundsSink<int>());
    CheckBilingual("vector empty back");
    CHECK(emptyVector.empty());

    ftl::sf::Array<int, 3> array{};
    array[0] = 1;
    array[1] = 2;
    array[2] = 3;
    const ftl::sf::Array<int, 3>& constArray = array;
    ResetCapture();
    int& arraySink = array[7];
    CHECK(&arraySink == &ftl::sf::detail::OutOfBoundsSink<int>());
    CheckBilingual("array nonconst oob", "Array index out of range",
                   "Индекс Array вне диапазона");
    arraySink = 55;
    CHECK(array[0] == 1 && array[1] == 2 && array[2] == 3);
    ResetCapture();
    const int& constArraySink = constArray[7];
    CHECK(&constArraySink == &ftl::sf::detail::OutOfBoundsConstSink<int>());
    CheckBilingual("array const oob", "Array index out of range",
                   "Индекс Array вне диапазона");

    int backing[3] = {4, 5, 6};
    ftl::sf::Span<int> span(backing, 3);
    const ftl::sf::Span<int>& constSpanView = span;
    ResetCapture();
    int& spanSink = span[9];
    CHECK(&spanSink == &ftl::sf::detail::OutOfBoundsSink<int>());
    CheckBilingual("span nonconst oob", "Span index out of range",
                   "Индекс Span вне диапазона");
    spanSink = 123;
    CHECK(backing[0] == 4 && backing[1] == 5 && backing[2] == 6);
    ResetCapture();
    int& constSpanSink = constSpanView[9];
    CHECK(&constSpanSink == &ftl::sf::detail::OutOfBoundsSink<int>());
    CheckBilingual("span const-view oob", "Span index out of range",
                   "Индекс Span вне диапазона");

    ftl::sf::Span<const int> readSpan(backing, 3);
    ResetCapture();
    const int& readSpanSink = readSpan[9];
    CHECK(&readSpanSink ==
          &ftl::sf::detail::OutOfBoundsConstSink<const int>());
    CheckBilingual("span const-element oob", "Span index out of range",
                   "Индекс Span вне диапазона");
    CHECK(backing[0] == 4 && backing[1] == 5 && backing[2] == 6);

    ftl::sf::Span<int> emptySpan;
    ResetCapture();
    int& emptySpanFront = emptySpan.front();
    CHECK(&emptySpanFront == &ftl::sf::detail::OutOfBoundsSink<int>());
    CheckBilingual("span empty front");
    ResetCapture();
    int& emptySpanBack = emptySpan.back();
    CHECK(&emptySpanBack == &ftl::sf::detail::OutOfBoundsSink<int>());
    CheckBilingual("span empty back");

    ftl::sf::Deque<int> deque;
    CHECK(deque.push_back(30));
    CHECK(deque.push_front(29));
    const ftl::sf::Deque<int>& constDeque = deque;
    ResetCapture();
    int& dequeSink = deque[8];
    CHECK(&dequeSink == &ftl::sf::detail::OutOfBoundsSink<int>());
    CheckBilingual("deque nonconst oob", "Deque index out of range",
                   "Индекс Deque вне диапазона");
    dequeSink = 77;
    CHECK(deque.size() == 2 && deque[0] == 29 && deque[1] == 30);
    ResetCapture();
    const int& constDequeSink = constDeque[8];
    CHECK(&constDequeSink == &ftl::sf::detail::OutOfBoundsConstSink<int>());
    CheckBilingual("deque const oob", "Deque index out of range",
                   "Индекс Deque вне диапазона");

    ftl::sf::Deque<int> emptyDeque;
    ResetCapture();
    int& emptyDequeFront = emptyDeque.front();
    CHECK(&emptyDequeFront == &ftl::sf::detail::OutOfBoundsSink<int>());
    CheckBilingual("deque empty front");
    ResetCapture();
    int& emptyDequeBack = emptyDeque.back();
    CHECK(&emptyDequeBack == &ftl::sf::detail::OutOfBoundsSink<int>());
    CheckBilingual("deque empty back");
    CHECK(emptyDeque.empty());

    ftl::sf::contract::ResetContractHooks();
}

// ---------------------------------------------------------------------------
// Release soft containment: List/Optional empty access.
// Мягкая обработка Release: пустые List/Optional.
// ---------------------------------------------------------------------------
[[maybe_unused]] void TestSoftSpecialAccess() {
    if constexpr (!ftl::sf::kSoftContain) {
        return;
    }
    UseContractCapture();

    ftl::sf::List<int> list;
    const ftl::sf::List<int>& constList = list;
    ResetCapture();
    int& listFront = list.front();
    CHECK(&listFront == &ftl::sf::detail::OutOfBoundsSink<int>());
    CheckBilingual("list empty front", "List front() on empty list",
                   "List front() на пустом списке");
    ResetCapture();
    const int& constListFront = constList.front();
    CHECK(&constListFront == &ftl::sf::detail::OutOfBoundsConstSink<int>());
    CheckBilingual("const list empty front", "List front() on empty list",
                   "List front() на пустом списке");
    ResetCapture();
    int& listBack = list.back();
    CHECK(&listBack == &ftl::sf::detail::OutOfBoundsSink<int>());
    CheckBilingual("list empty back", "List back() on empty list",
                   "List back() на пустом списке");
    ResetCapture();
    const int& constListBack = constList.back();
    CHECK(&constListBack == &ftl::sf::detail::OutOfBoundsConstSink<int>());
    CheckBilingual("const list empty back", "List back() on empty list",
                   "List back() на пустом списке");
    CHECK(list.empty());

    ftl::sf::Optional<int> optional;
    const ftl::sf::Optional<int>& constOptional = optional;
    ResetCapture();
    int& starSink = *optional;
    CHECK(&starSink == &ftl::sf::detail::OutOfBoundsSink<int>());
    CheckBilingual("optional empty operator*", "Optional is empty (operator*)",
                   "Optional пуст (operator*)");
    starSink = 5;
    ResetCapture();
    int& valueSink = optional.value();
    CHECK(&valueSink == &ftl::sf::detail::OutOfBoundsSink<int>());
    CheckBilingual("optional empty value", "Optional is empty (value)",
                   "Optional пуст (value)");
    ResetCapture();
    int* arrowSink = optional.operator->();
    CHECK(arrowSink == &ftl::sf::detail::OutOfBoundsSink<int>());
    CheckBilingual("optional empty operator->", "Optional is empty (operator->)",
                   "Optional пуст (operator->)");

    ResetCapture();
    const int& constStarSink = *constOptional;
    CHECK(&constStarSink == &ftl::sf::detail::OutOfBoundsConstSink<int>());
    CheckBilingual("const optional empty operator*");
    ResetCapture();
    const int& constValueSink = constOptional.value();
    CHECK(&constValueSink == &ftl::sf::detail::OutOfBoundsConstSink<int>());
    CheckBilingual("const optional empty value");
    ResetCapture();
    const int* constArrowSink = constOptional.operator->();
    CHECK(constArrowSink == &ftl::sf::detail::OutOfBoundsConstSink<int>());
    CheckBilingual("const optional empty operator->");
    CHECK(!optional.has_value());
    CHECK(optional.get() == nullptr);

    ftl::sf::contract::ResetContractHooks();
}

// ---------------------------------------------------------------------------
// Release Hard allocator soft containment: no crash, bilingual logs.
// Мягкая обработка Hard-аллокатора в Release: без падений и с логами.
// ---------------------------------------------------------------------------
[[maybe_unused]] void TestHardAllocContainment() {
    if constexpr (!ftl::sf::kSoftContain || !ftl::sf::kHeavyChecks) {
        return;
    }
    UseContractCapture();

    ResetCapture();
    void* valid = ftl::sf::AllocBytes(64);
    CHECK(valid != nullptr);
    ftl::sf::FreeBytes(valid);
    CHECK(gSinkCalls == 0);

    void* stale = ftl::sf::AllocBytes(64);
    CHECK(stale != nullptr);
    ftl::sf::FreeBytes(stale);
    void* fresh = ftl::sf::AllocBytes(64);
    CHECK(fresh != nullptr);
    CHECK(fresh != stale);
    static_cast<ftl::sf::u8*>(fresh)[0] = 0x42;
    ResetCapture();
    ftl::sf::FreeBytes(stale);
    CheckBilingual("quarantine stale double free", "double free",
                   "повторное освобождение");
    CHECK(static_cast<ftl::sf::u8*>(fresh)[0] == 0x42);
    ftl::sf::FreeBytes(fresh);

    ResetCapture();
    void* largeStale = ftl::sf::AllocBytes(256u * 1024u);
    CHECK(largeStale != nullptr);
    ftl::sf::FreeBytes(largeStale);
    void* largeFresh = ftl::sf::AllocBytes(256u * 1024u);
    CHECK(largeFresh != nullptr);
    CHECK(largeFresh != largeStale);
    static_cast<ftl::sf::u8*>(largeFresh)[0] = 0x43;
    ResetCapture();
    ftl::sf::FreeBytes(largeStale);
    CheckBilingual("quarantine large stale double free", "double free",
                   "повторное освобождение");
    CHECK(static_cast<ftl::sf::u8*>(largeFresh)[0] == 0x43);
    ftl::sf::FreeBytes(largeFresh);

    void* pointer = ftl::sf::AllocBytes(64);
    CHECK(pointer != nullptr);
    ftl::sf::FreeBytes(pointer);
    ResetCapture();
    ftl::sf::FreeBytes(pointer);
    CheckBilingual("soft double free", "double free",
                   "повторное освобождение");

    ResetCapture();
    int stackValue = 0;
    ftl::sf::FreeBytes(&stackValue);
    CheckBilingual("soft unknown pointer", "unknown SF pointer",
                   "неизвестный указатель SF");

    ResetCapture();
    ftl::sf::u8* canary = static_cast<ftl::sf::u8*>(ftl::sf::AllocBytes(64));
    CHECK(canary != nullptr);
    canary[64] = 0;
    ResetCapture();
    ftl::sf::FreeBytes(canary);
    CheckBilingual("soft canary corruption", "canary", "канарейк");

    void* corruptPointer = ftl::sf::AllocBytes(64);
    CHECK(corruptPointer != nullptr);
    ftl::sf::alloc_detail::HeavyAllocHeader* header =
        reinterpret_cast<ftl::sf::alloc_detail::HeavyAllocHeader*>(
            static_cast<ftl::sf::u8*>(corruptPointer) -
            sizeof(ftl::sf::alloc_detail::HeavyAllocHeader));
    header->Magic = 0;
    ResetCapture();
    ftl::sf::FreeBytes(corruptPointer);
    CheckBilingual("soft metadata corruption", "metadata",
                   "метаданные");
    ftl::sf::contract::ResetContractHooks();
}

// ---------------------------------------------------------------------------
// Quarantine is bounded: large blocks release promptly and byte-cap evicts.
// Карантин ограничен: большие блоки освобождаются сразу, byte-cap вытесняет.
// ---------------------------------------------------------------------------
[[maybe_unused]] void TestQuarantineBoundedRelease() {
    if constexpr (!ftl::sf::kHeavyChecks) {
        return;
    }
    UseContractCapture();
    ResetCapture();

    const unsigned beforeLarge = gHookReleaseCalls.load(std::memory_order_relaxed);
    void* large[96] = {};
    for (int i = 0; i < 96; ++i) {
        large[i] = ftl::sf::AllocBytes(256u * 1024u);
        CHECK(large[i] != nullptr);
    }
    gReenteredInRelease.store(false, std::memory_order_relaxed);
    gReenterOnRelease.store(true, std::memory_order_relaxed);
    for (int i = 0; i < 96; ++i) {
        ftl::sf::FreeBytes(large[i]);
    }
    const unsigned afterLarge = gHookReleaseCalls.load(std::memory_order_relaxed);
    CHECK(afterLarge > beforeLarge);
    gReenterOnRelease.store(false, std::memory_order_relaxed);
    CHECK(gReenteredInRelease.load(std::memory_order_relaxed));

    const unsigned beforeMedium = gHookReleaseCalls.load(std::memory_order_relaxed);
    void* medium[220] = {};
    for (int i = 0; i < 220; ++i) {
        medium[i] = ftl::sf::AllocBytes(32u * 1024u);
        CHECK(medium[i] != nullptr);
    }
    for (int i = 0; i < 220; ++i) {
        ftl::sf::FreeBytes(medium[i]);
    }
    const unsigned afterMedium = gHookReleaseCalls.load(std::memory_order_relaxed);
    CHECK(afterMedium > beforeMedium);
    CHECK(gSinkCalls == 0);
    ftl::sf::contract::ResetContractHooks();
}

// ---------------------------------------------------------------------------
// Byte-cap eviction must not let a stale pointer free a reused live block.
// Byte-cap вытеснение не должно позволять stale-указателю освободить новый q.
// ---------------------------------------------------------------------------
[[maybe_unused]] void TestQuarantineEvictionStale() {
    if constexpr (!ftl::sf::kSoftContain || !ftl::sf::kHeavyChecks) {
        return;
    }
    UseContractCapture();
    constexpr int kCount = 600;
    void* pointers[kCount];
    for (int i = 0; i < kCount; ++i) {
        pointers[i] = ftl::sf::AllocBytes(8000);
        CHECK(pointers[i] != nullptr);
    }
    for (int i = 0; i < kCount; ++i) {
        ftl::sf::FreeBytes(pointers[i]);
    }
    void* fresh = ftl::sf::AllocBytes(8000);
    CHECK(fresh != nullptr);
    for (int i = 0; i < kCount; ++i) {
        CHECK(fresh != pointers[i]);
    }
    static_cast<ftl::sf::u8*>(fresh)[0] = 0x42;
    ResetCapture();
    ftl::sf::FreeBytes(pointers[82]);
    CheckBilingual("bytecap stale double free", "double free",
                   "повторное освобождение");
    CHECK(static_cast<ftl::sf::u8*>(fresh)[0] == 0x42);
    ResetCapture();
    ftl::sf::FreeBytes(fresh);
    CHECK(gSinkCalls == 0);
    ftl::sf::contract::ResetContractHooks();
}

// ---------------------------------------------------------------------------
// Per-thread OOB sink addresses and race-free concurrent OOB access.
// Потоковые адреса OOB-приёмника и гонка-free конкурентный доступ.
// ---------------------------------------------------------------------------
std::atomic<ftl::sf::u64> gThreadSinkCalls{0};
std::atomic<int> gThreadSinkMismatches{0};

bool SinkAccessOk(const int& mutableSink, const int& constSink) noexcept {
    return &mutableSink == &constSink && mutableSink == constSink;
}

void ThreadContractSink(const char*, ftl::sf::contract::usize,
                        void*) noexcept {
    gThreadSinkCalls.fetch_add(1, std::memory_order_relaxed);
}

struct ThreadArg {
    int index;
    ftl::sf::Vector<int>* vector;
    ftl::sf::uptr address;
};

ThreadArg gThreadArgs[4];
std::atomic<int> gThreadsReady{0};
std::atomic<int> gThreadsGo{0};

void* OobThread(void* raw) {
    ThreadArg* arg = static_cast<ThreadArg*>(raw);
    ftl::sf::Vector<int>& vector = *arg->vector;
    const ftl::sf::Vector<int>& constVector = vector;
    int& sink = vector[100];
    arg->address = reinterpret_cast<ftl::sf::uptr>(&sink);
    gThreadsReady.fetch_add(1, std::memory_order_acq_rel);
    while (gThreadsGo.load(std::memory_order_acquire) == 0) {
        sched_yield();
    }
    for (int i = 0; i < 32; ++i) {
        int& mutableSink = vector[100 + (i & 1)];
        mutableSink = i;
        const int& constSink = constVector[100 + (i & 1)];
        if (!SinkAccessOk(mutableSink, constSink)) {
            gThreadSinkMismatches.fetch_add(1, std::memory_order_relaxed);
        }
    }
    return nullptr;
}

[[maybe_unused]] void TestSinkThreads() {
    if constexpr (!ftl::sf::kSoftContain) {
        return;
    }
    ftl::sf::contract::ResetContractHooks();
    ftl::sf::contract::SetContractSink(&ThreadContractSink, nullptr);
    gThreadSinkCalls.store(0, std::memory_order_relaxed);
    gThreadSinkMismatches.store(0, std::memory_order_relaxed);

    ftl::sf::Vector<int> shared;
    CHECK(shared.push_back(1));
    CHECK(shared.push_back(2));
    CHECK(shared.push_back(3));
    constexpr int kThreads = 4;
    for (int i = 0; i < kThreads; ++i) {
        gThreadArgs[i].index = i;
        gThreadArgs[i].vector = &shared;
        gThreadArgs[i].address = 0;
    }
    gThreadsReady.store(0, std::memory_order_relaxed);
    gThreadsGo.store(0, std::memory_order_relaxed);
    pthread_t threads[kThreads];
    int created[kThreads];
    for (int i = 0; i < kThreads; ++i) {
        created[i] = ::pthread_create(&threads[i], nullptr, &OobThread,
                                      &gThreadArgs[i]);
        CHECK(created[i] == 0);
    }
    while (gThreadsReady.load(std::memory_order_acquire) < kThreads) {
        sched_yield();
    }
    gThreadsGo.store(1, std::memory_order_release);
    for (int i = 0; i < kThreads; ++i) {
        if (created[i] == 0) {
            CHECK(::pthread_join(threads[i], nullptr) == 0);
        }
    }
    const ftl::sf::uptr mainAddress = reinterpret_cast<ftl::sf::uptr>(
        &ftl::sf::detail::OutOfBoundsSink<int>());
    for (int i = 0; i < kThreads; ++i) {
        CHECK(gThreadArgs[i].address != 0);
        CHECK(gThreadArgs[i].address != mainAddress);
        for (int j = i + 1; j < kThreads; ++j) {
            CHECK(gThreadArgs[i].address != gThreadArgs[j].address);
        }
    }
    constexpr int kIterations = 32;
    constexpr ftl::sf::u64 kCallsPerThread =
        1u + static_cast<ftl::sf::u64>(kIterations) * 2u;
    CHECK(gThreadSinkCalls.load(std::memory_order_relaxed) ==
          static_cast<ftl::sf::u64>(kThreads) * kCallsPerThread);
    CHECK(gThreadSinkMismatches.load(std::memory_order_relaxed) == 0);
    CHECK(shared.size() == 3 && shared[0] == 1 && shared[1] == 2 &&
          shared[2] == 3);

    // Negative self-test: the same mismatch detector must flag distinct sinks.
    // Негативный self-test: детектор расхождения должен ловить разные sink.
    gThreadSinkMismatches.store(0, std::memory_order_relaxed);
    int distinctFirst = 1;
    int distinctSecond = 2;
    if (!SinkAccessOk(distinctFirst, distinctSecond)) {
        gThreadSinkMismatches.fetch_add(1, std::memory_order_relaxed);
    }
    CHECK(gThreadSinkMismatches.load(std::memory_order_relaxed) == 1);
    ftl::sf::contract::ResetContractHooks();
}

// ---------------------------------------------------------------------------
// Debug fail-fast: forked children must log bilingual and trap.
// Debug fail-fast: дочерние процессы логируют двуязычно и ловят trap.
// ---------------------------------------------------------------------------
struct ChildOutput {
    bool signaled = false;
    int termSignal = 0;
    bool exited = false;
    int exitCode = -1;
    std::size_t length = 0;
    char text[8192] = {};
};

[[maybe_unused]] void ReadAllInto(int fileDescriptor, ChildOutput& output) noexcept {
    for (;;) {
        char chunk[512];
        const ssize_t count = ::read(fileDescriptor, chunk, sizeof(chunk));
        if (count > 0) {
            const std::size_t received = static_cast<std::size_t>(count);
            const std::size_t room = (sizeof(output.text) - 1) - output.length;
            const std::size_t copy = received < room ? received : room;
            std::memcpy(output.text + output.length, chunk, copy);
            output.length += copy;
        } else if (count == 0) {
            break;
        } else if (errno != EINTR) {
            break;
        }
    }
    output.text[output.length] = '\0';
}

template <typename Function>
ChildOutput RunChild(Function function) noexcept {
    ChildOutput output;
    int pipeEnds[2] = {-1, -1};
    if (::pipe(pipeEnds) != 0) {
        ++gFailures;
        std::fprintf(stderr, "FAIL: pipe() failed\n");
        return output;
    }
    std::fflush(nullptr);
    const pid_t pid = ::fork();
    if (pid < 0) {
        ++gFailures;
        std::fprintf(stderr, "FAIL: fork() failed\n");
        ::close(pipeEnds[0]);
        ::close(pipeEnds[1]);
        return output;
    }
    if (pid == 0) {
        // Disable core dumps: the SF arena reserves a huge virtual range and
        // a coredumping child would stall termination after SIGILL.
        // Отключаем core dump: арена SF резервирует огромный диапазон.
        const rlimit noCore = {0, 0};
        (void)::setrlimit(RLIMIT_CORE, &noCore);
        ::close(pipeEnds[0]);
        if (::dup2(pipeEnds[1], STDERR_FILENO) < 0) {
            ::_exit(125);
        }
        ::close(pipeEnds[1]);
        ::alarm(5);
        ftl::sf::contract::ResetContractHooks();
        function();
        ::_exit(0);
    }
    ::close(pipeEnds[1]);
    ReadAllInto(pipeEnds[0], output);
    ::close(pipeEnds[0]);
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            break;
        }
    }
    output.signaled = WIFSIGNALED(status) != 0;
    output.termSignal = output.signaled ? WTERMSIG(status) : 0;
    output.exited = WIFEXITED(status) != 0;
    output.exitCode = output.exited ? WEXITSTATUS(status) : -1;
    return output;
}

[[maybe_unused]] void ChildVectorOob() noexcept {
    ftl::sf::Vector<int> vector;
    if (!vector.push_back(1)) {
        ::_exit(4);
    }
    int& ref = vector[7];
    ref = 3;
}

[[maybe_unused]] void ChildListFrontEmpty() noexcept {
    ftl::sf::List<int> list;
    int& ref = list.front();
    ref = 3;
}

[[maybe_unused]] void ChildOptionalValueEmpty() noexcept {
    ftl::sf::Optional<int> optional;
    int& ref = optional.value();
    ref = 3;
}

[[maybe_unused]] void ChildHeavyDoubleFree() noexcept {
    void* pointer = ftl::sf::AllocBytes(64);
    if (pointer == nullptr) {
        ::_exit(4);
    }
    ftl::sf::FreeBytes(pointer);
    ftl::sf::FreeBytes(pointer);
}

[[maybe_unused]] void ChildHeavyReuseDoubleFree() noexcept {
    void* pointer = ftl::sf::AllocBytes(64);
    if (pointer == nullptr) {
        ::_exit(4);
    }
    ftl::sf::FreeBytes(pointer);
    void* fresh = ftl::sf::AllocBytes(64);
    if (fresh == nullptr) {
        ::_exit(5);
    }
    static_cast<ftl::sf::u8*>(fresh)[0] = 0x42;
    ftl::sf::FreeBytes(pointer);
    static_cast<ftl::sf::u8*>(fresh)[0] = 0x43;
    ftl::sf::FreeBytes(fresh);
}

[[maybe_unused]] void ChildHeavyCorruptUserBytes() noexcept {
    ftl::sf::u8* pointer =
        static_cast<ftl::sf::u8*>(ftl::sf::AllocBytes(64));
    if (pointer == nullptr) {
        ::_exit(4);
    }
    ftl::sf::alloc_detail::HeavyAllocHeader* header =
        reinterpret_cast<ftl::sf::alloc_detail::HeavyAllocHeader*>(
            pointer - sizeof(ftl::sf::alloc_detail::HeavyAllocHeader));
    header->UserBytes = 1u << 20;
    ftl::sf::FreeBytes(pointer);
}

[[maybe_unused]] void ChildHeavyCorruptRaw() noexcept {
    ftl::sf::u8* pointer =
        static_cast<ftl::sf::u8*>(ftl::sf::AllocBytes(64));
    if (pointer == nullptr) {
        ::_exit(4);
    }
    ftl::sf::alloc_detail::HeavyAllocHeader* header =
        reinterpret_cast<ftl::sf::alloc_detail::HeavyAllocHeader*>(
            pointer - sizeof(ftl::sf::alloc_detail::HeavyAllocHeader));
    header->Raw = reinterpret_cast<ftl::sf::u8*>(0x1000);
    ftl::sf::FreeBytes(pointer);
}

[[maybe_unused]] void ChildHeavyLargeStale() noexcept {
    ftl::sf::u8* pointer =
        static_cast<ftl::sf::u8*>(ftl::sf::AllocBytes(256u * 1024u));
    if (pointer == nullptr) {
        ::_exit(4);
    }
    ftl::sf::FreeBytes(pointer);
    ftl::sf::u8* fresh =
        static_cast<ftl::sf::u8*>(ftl::sf::AllocBytes(256u * 1024u));
    if (fresh == nullptr) {
        ::_exit(5);
    }
    if (fresh == pointer) {
        ::_exit(6);
    }
    fresh[0] = 0x42;
    ftl::sf::FreeBytes(pointer);
    if (fresh[0] != 0x42) {
        ::_exit(7);
    }
    ftl::sf::FreeBytes(fresh);
}

[[maybe_unused]] void ChildHeavyByteCapStale() noexcept {
    void* pointers[600];
    for (int i = 0; i < 600; ++i) {
        pointers[i] = ftl::sf::AllocBytes(8000);
        if (pointers[i] == nullptr) {
            ::_exit(4);
        }
    }
    for (int i = 0; i < 600; ++i) {
        ftl::sf::FreeBytes(pointers[i]);
    }
    ftl::sf::u8* fresh =
        static_cast<ftl::sf::u8*>(ftl::sf::AllocBytes(8000));
    if (fresh == nullptr) {
        ::_exit(5);
    }
    for (int i = 0; i < 600; ++i) {
        if (fresh == pointers[i]) {
            ::_exit(6);
        }
    }
    fresh[0] = 0x42;
    ftl::sf::FreeBytes(pointers[82]);
    if (fresh[0] != 0x42) {
        ::_exit(7);
    }
    ftl::sf::FreeBytes(fresh);
}

[[maybe_unused]] void CheckChildText(const ChildOutput& child, const char* label,
                       const char* en, const char* ru) noexcept {
    CHECK_MSG(Contains(child.text, "[FTL-CONT-"), label);
    CHECK_MSG(Contains(child.text, " EN: "), label);
    CHECK_MSG(Contains(child.text, " | RU: "), label);
    CHECK_MSG(Contains(child.text, en), label);
    CHECK_MSG(Contains(child.text, ru), label);
    CHECK_MSG(child.length > 0 && child.text[child.length - 1] == '\n', label);
}

[[maybe_unused]] void CheckChildFailure(const ChildOutput& child, const char* label,
                       const char* en, const char* ru) noexcept {
    CHECK_MSG(child.signaled || (child.exited && child.exitCode != 0), label);
    CHECK_MSG(child.termSignal != SIGALRM, label);
    CheckChildText(child, label, en, ru);
}

[[maybe_unused]] void CheckChildSoftExit(const ChildOutput& child, const char* label,
                       const char* en, const char* ru) noexcept {
    CHECK_MSG(child.exited && child.exitCode == 0, label);
    CHECK_MSG(!child.signaled, label);
    CheckChildText(child, label, en, ru);
}

[[maybe_unused]] void TestDebugFailFastFork() {
    if constexpr (!ftl::sf::kFailFast) {
        return;
    }
    const ChildOutput vectorChild = RunChild(&ChildVectorOob);
    CheckChildFailure(vectorChild, "debug vector oob",
                      "Vector index out of range",
                      "Индекс Vector вне диапазона");

    const ChildOutput listChild = RunChild(&ChildListFrontEmpty);
    CheckChildFailure(listChild, "debug list empty front",
                      "List front() on empty list",
                      "List front() на пустом списке");

    const ChildOutput optionalChild = RunChild(&ChildOptionalValueEmpty);
    CheckChildFailure(optionalChild, "debug optional empty value",
                      "Optional is empty (value)",
                      "Optional пуст (value)");

    if constexpr (ftl::sf::kHeavyChecks) {
        const ChildOutput doubleFreeChild = RunChild(&ChildHeavyDoubleFree);
        CheckChildFailure(doubleFreeChild, "debug hard double free",
                          "double free",
                          "повторное освобождение");
        const ChildOutput reuseChild = RunChild(&ChildHeavyReuseDoubleFree);
        CheckChildFailure(reuseChild, "debug hard stale double free",
                          "double free",
                          "повторное освобождение");
        const ChildOutput largeChild = RunChild(&ChildHeavyLargeStale);
        CheckChildFailure(largeChild, "debug hard large stale double free",
                          "double free",
                          "повторное освобождение");
        const ChildOutput byteCapChild = RunChild(&ChildHeavyByteCapStale);
        CheckChildFailure(byteCapChild, "debug hard byte-cap stale double free",
                          "double free",
                          "повторное освобождение");
    }
}

[[maybe_unused]] void TestHardMetadataFork() {
    if constexpr (!ftl::sf::kHeavyChecks) {
        return;
    }
    const ChildOutput userBytesChild = RunChild(&ChildHeavyCorruptUserBytes);
    const ChildOutput rawChild = RunChild(&ChildHeavyCorruptRaw);
    if constexpr (ftl::sf::kFailFast) {
        CheckChildFailure(userBytesChild, "debug metadata UserBytes",
                          "metadata", "метаданные");
        CheckChildFailure(rawChild, "debug metadata Raw",
                          "metadata", "метаданные");
    } else {
        CheckChildSoftExit(userBytesChild, "release metadata UserBytes",
                           "metadata", "метаданные");
        CheckChildSoftExit(rawChild, "release metadata Raw",
                           "metadata", "метаданные");
    }
}

} // namespace

int main() {
    ftl::sf::diag::SetSink(&QuietDiagSink, &gDiagMessages);
    ftl::sf::diag::SetEnabled(true);
    ftl::sf::diag::SetMinSeverity(ftl::sf::diag::Severity::Info);
    ftl::sf::diag::ResetStats();

    // Hook installation must happen before the first SF allocation.
    // Установка хуков должна произойти до первого выделения SF.
    ftl::mt::set_platform_hooks(&kHooks);

    TestHashMapOom();
    TestValidPathsQuiet();
    TestVectorInsertOrder();
    TestOptionalSelfEmplace();
    TestBoolFailurePaths();
    TestHashMapAliasedMoveOnly();
    TestHashMapAliasedCopyOom();
    TestHashMapAliasedInsertOom();
    TestStringAssignmentOom();
    TestAllocSoftFailurePaths();
    TestQuarantineBoundedRelease();

    if constexpr (ftl::sf::kSoftContain) {
        TestSoftOperatorAccess();
        TestSoftSpecialAccess();
        TestHardAllocContainment();
        TestHardMetadataFork();
        TestQuarantineEvictionStale();
        TestSinkThreads();
    }
    if constexpr (ftl::sf::kFailFast) {
        TestDebugFailFastFork();
        TestHardMetadataFork();
    }

    ftl::sf::diag::SetSink(nullptr, nullptr);
    ftl::sf::contract::ResetContractHooks();

    if (gFailures != 0) {
        std::fprintf(stderr, "SoftContainTest: %d failure(s)\n", gFailures);
        return 1;
    }
    std::printf(
        "SoftContainTest: PASS tier=%s debug=%d mode=%s\n",
        ftl::sf::SafetyLevelName(ftl::sf::kSafetyLevel),
        ftl::sf::kDebugDiagnostics ? 1 : 0,
        ftl::sf::kFailFast ? "fail-fast" : "soft");
    return 0;
}
