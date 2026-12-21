#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE 1
#endif

#include "string.hpp"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <type_traits>
#include <utility>

#if defined(__unix__) || defined(__APPLE__)
#include <sys/mman.h>
#include <unistd.h>
#endif

namespace {

[[noreturn]] void FailCheck(const char* expression, const char* file, int line) {
    std::fprintf(stderr, "CHECK failed: %s (%s:%d)\n", expression, file, line);
    std::fflush(stderr);
    std::abort();
}

#define CHECK(expression) \
    do { \
        if (!(expression)) { \
            FailCheck(#expression, __FILE__, __LINE__); \
        } \
    } while (false)

std::atomic<ftl::sf::u64> gDiagnosticCount{0};

template <typename T>
T& AliasOf(T& value) noexcept {
    return value;
}

void QuietDiagnosticSink(const char* text, ftl::sf::usize length,
                         void* user) noexcept {
    (void)text;
    (void)length;
    auto* count = static_cast<std::atomic<ftl::sf::u64>*>(user);
    count->fetch_add(1, std::memory_order_relaxed);
}

#if defined(__unix__) || defined(__APPLE__)
std::atomic<int> gFailCommit{0};
std::atomic<int> gAllocErrorCount{0};

void AllocationErrorHook(const ftl::AllocErrorInfo& info) noexcept {
    (void)info;
    gAllocErrorCount.fetch_add(1, std::memory_order_relaxed);
}

void* HookReserve(ftl::Size bytes) noexcept {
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
    return gFailCommit.load(std::memory_order_relaxed) == 0;
}

void HookDecommit(void*, ftl::Size) noexcept {}

void HookRelease(void* pointer, ftl::Size bytes) noexcept {
    if (pointer != nullptr) {
        munmap(pointer, bytes);
    }
}

ftl::Size HookPageSize() noexcept {
    const long page = sysconf(_SC_PAGESIZE);
    return page > 0 ? static_cast<ftl::Size>(page) : static_cast<ftl::Size>(4096);
}

void HookWrite(const char*, ftl::Size) noexcept {}
#endif

void TestSizeAndTraits() {
    static_assert(sizeof(ftl::sf::String) == 16,
                  "ftl::sf::String must be exactly 16 bytes");
    static_assert(alignof(ftl::sf::String) <= 16,
                  "ftl::sf::String alignment must be <= 16");
    static_assert(sizeof(ftl::sf::mt::String) == 32,
                  "ftl::sf::mt::String must be exactly 32 bytes");
    static_assert(alignof(ftl::sf::mt::String) == 32,
                  "ftl::sf::mt::String must be 32-byte aligned");
    static_assert(ftl::sf::IsSfContainer<ftl::sf::String>::value,
                  "ftl::sf::String must be marked as an SF container");
    static_assert(ftl::sf::IsMtSafeContainer<ftl::sf::mt::String>::value,
                  "ftl::sf::mt::String must be marked thread-safe");
    CHECK(true);
}

void TestAllocationFailure() {
#if defined(__unix__) || defined(__APPLE__)
    gFailCommit.store(1, std::memory_order_relaxed);

    ftl::sf::String empty;
    CHECK(empty.empty());
    CHECK(!empty.reserve(64));
    CHECK(empty.empty() && empty.Validate());
    CHECK(empty.reserve(15));
    CHECK(empty.capacity() == 15);

    ftl::sf::String inlineText("123456789012345");
    CHECK(inlineText.size() == 15 && inlineText.Validate());
    CHECK(!inlineText.push_back('x'));
    CHECK(inlineText == "123456789012345");
    CHECK(inlineText.size() == 15 && inlineText.Validate());
    CHECK(!inlineText.append("more"));
    CHECK(inlineText == "123456789012345");
    CHECK(inlineText.Validate());

    ftl::sf::String failedHeap("0123456789abcdef");
    CHECK(failedHeap.empty() && failedHeap.Validate());
    CHECK(failedHeap.c_str()[0] == '\0');

    const char binary[] = {'a', '\0', 'b'};
    ftl::sf::String failedBinary(binary, 3);
    CHECK(failedBinary.empty() && failedBinary.Validate());

    gFailCommit.store(0, std::memory_order_relaxed);
    CHECK(gAllocErrorCount.load(std::memory_order_relaxed) > 0);
#endif
}

void TestBasicsAndSso() {
    ftl::sf::String empty;
    CHECK(empty.empty());
    CHECK(empty.size() == 0);
    CHECK(empty.length() == 0);
    CHECK(empty.capacity() == 15);
    CHECK(std::strcmp(empty.c_str(), "") == 0);
    CHECK(std::strcmp(empty.data(), "") == 0);
    CHECK(empty.Validate());
    CHECK(empty.find('a') == ftl::sf::kInvalidIndex);
    CHECK(empty.find("a") == ftl::sf::kInvalidIndex);
    CHECK(empty.find("") == 0);
    CHECK(empty.find(ftl::sf::String("")) == 0);
    CHECK(empty.find(ftl::sf::String("a")) == ftl::sf::kInvalidIndex);
    CHECK(empty == "");
    CHECK(empty != "x");
    CHECK(empty.substr(0) == "");
    CHECK(empty.substr(5) == "");
    CHECK(empty.Compare(empty) == 0);
    CHECK(empty.EqualsCString(""));
    CHECK(!empty.EqualsCString(nullptr));

    const char fourteen[] = "12345678901234";
    const char fifteen[] = "123456789012345";
    const char sixteen[] = "1234567890123456";
    CHECK(std::strlen(fourteen) == 14);
    CHECK(std::strlen(fifteen) == 15);
    CHECK(std::strlen(sixteen) == 16);

    ftl::sf::String s14(fourteen);
    CHECK(s14.size() == 14 && s14.capacity() == 15 && s14 == fourteen);
    CHECK(s14.Validate());

    ftl::sf::String s15(fifteen);
    CHECK(s15.size() == 15 && s15.capacity() == 15 && s15 == fifteen);
    CHECK(s15.Validate());
    CHECK(s15.push_back('6'));
    CHECK(s15.size() == 16 && s15.capacity() >= 16);
    CHECK(s15 == sixteen && s15.Validate());

    ftl::sf::String s16(sixteen);
    CHECK(s16.size() == 16 && s16.capacity() >= 16);
    CHECK(s16 == sixteen && s16.Validate());
    CHECK(s16.substr(0, 15) == fifteen);
    CHECK(s16.substr(1, 15) == "234567890123456");

    ftl::sf::String reserveInline("short");
    CHECK(reserveInline.reserve(10));
    CHECK(reserveInline.capacity() == 15 && reserveInline == "short");
    CHECK(reserveInline.reserve(15));
    CHECK(reserveInline.capacity() == 15);
    CHECK(reserveInline.reserve(16));
    CHECK(reserveInline.capacity() >= 16 && reserveInline == "short");
    CHECK(reserveInline.Validate());
    CHECK(reserveInline.reserve(8));
    CHECK(reserveInline.capacity() >= 16 && reserveInline == "short");

    ftl::sf::String nullText(static_cast<const char*>(nullptr));
    CHECK(nullText.empty() && nullText.Validate());
    const char raw[] = {'x', 'y', 'z'};
    ftl::sf::String rawText(raw, 3);
    CHECK(rawText == "xyz" && rawText.Validate());
    ftl::sf::String rawEmpty(raw, 0);
    CHECK(rawEmpty.empty());
    ftl::sf::String rawNull(static_cast<const char*>(nullptr), 5);
    CHECK(rawNull.empty());
}

void TestOperations() {
    ftl::sf::String hello("hello");
    CHECK(hello.size() == 5);
    CHECK(hello == "hello");
    CHECK(!(hello == "world"));
    CHECK(hello != "world");
    CHECK(hello.find('l') == 2);
    CHECK(hello.find('l', 3) == 3);
    CHECK(hello.find('z') == ftl::sf::kInvalidIndex);
    CHECK(hello.find('l', 6) == ftl::sf::kInvalidIndex);
    CHECK(hello.find("ll") == 2);
    CHECK(hello.find("lo") == 3);
    CHECK(hello.find("xx") == ftl::sf::kInvalidIndex);
    CHECK(hello.find("l", 3) == 3);
    CHECK(hello.find("", 2) == 2);
    CHECK(hello.find(ftl::sf::String("ell")) == 1);
    CHECK(hello.find(ftl::sf::String("")) == 0);
    CHECK(hello.find(ftl::sf::String("ell"), 2) == ftl::sf::kInvalidIndex);
    CHECK(hello.find(static_cast<const char*>(nullptr)) == ftl::sf::kInvalidIndex);
    CHECK(hello.substr(1, 3) == "ell");
    CHECK(hello.substr(3) == "lo");
    CHECK(hello.substr(10) == "");
    CHECK(hello.substr(5) == "");
    CHECK(hello.Compare(ftl::sf::String("hello")) == 0);
    CHECK(hello.Compare(ftl::sf::String("hell")) > 0);
    CHECK(hello.Compare(ftl::sf::String("hellp")) < 0);
    CHECK(hello.Equals(ftl::sf::String("hello")));
    CHECK(!hello.Equals(ftl::sf::String("HELLO")));
    CHECK(hello.EqualsCString("hello"));
    CHECK(!hello.EqualsCString("hell"));
    CHECK(hello < ftl::sf::String("hellp"));
    CHECK(!(hello < ftl::sf::String("hello")));
    CHECK(ftl::sf::String("abc") < ftl::sf::String("abd"));
    CHECK(ftl::sf::String("ab") < ftl::sf::String("abc"));

    char* mutableData = hello.data();
    CHECK(mutableData != nullptr);
    mutableData[0] = 'H';
    CHECK(hello == "Hello");
    CHECK(hello.Validate());
    CHECK(std::strcmp(hello.c_str(), "Hello") == 0);

    ftl::sf::String copy(hello);
    CHECK(copy == hello);
    CHECK(copy.push_back(' '));
    CHECK(copy.append("world"));
    CHECK(copy.size() == 11 && copy == "Hello world");
    ftl::sf::String suffix("!");
    CHECK(copy.append(suffix));
    CHECK(copy == "Hello world!");
    CHECK(copy.append(" More"));
    CHECK(copy == "Hello world! More");
    copy += " and more";
    CHECK(copy == "Hello world! More and more");
    copy += suffix;
    CHECK(copy == "Hello world! More and more!");
    copy += '?';
    CHECK(copy == "Hello world! More and more!?");
    CHECK(copy.find("world") == 6);
    CHECK(copy.substr(13, 4) == "More");
    CHECK(copy.Validate());

    const char* chunk = "chunk";
    ftl::sf::String partial;
    CHECK(partial.append(chunk, 3));
    CHECK(partial == "chu");
    CHECK(partial.append("", 0));
    CHECK(partial == "chu");
    CHECK(!partial.append(static_cast<const char*>(nullptr), 1));
    CHECK(!partial.append(static_cast<const char*>(nullptr)));
    CHECK(partial == "chu");

    ftl::sf::String combined = hello + " there";
    CHECK(combined == "Hello there");
    ftl::sf::String combined2 = "say " + hello;
    CHECK(combined2 == "say Hello");
    ftl::sf::String combined3 = hello + suffix;
    CHECK(combined3 == "Hello!");
    CHECK(hello == "Hello");
    CHECK(combined.Validate() && combined2.Validate() && combined3.Validate());

    ftl::sf::String plusEmpty = ftl::sf::String() + ftl::sf::String();
    CHECK(plusEmpty.empty() && plusEmpty.Validate());

    const ftl::sf::String& constHello = hello;
    CHECK(std::strcmp(constHello.data(), "Hello") == 0);
    CHECK(constHello.data()[5] == '\0');

    ftl::sf::String assigned("old");
    assigned = "new";
    CHECK(assigned == "new");
    assigned = "";
    CHECK(assigned.empty());
    assigned.clear();
    CHECK(assigned.empty() && assigned.c_str()[0] == '\0');
    assigned = static_cast<const char*>(nullptr);
    CHECK(assigned.empty());
    assigned = "keep";
    CHECK(assigned == "keep");

    ftl::sf::String cleared("data");
    cleared.clear();
    CHECK(cleared.empty() && cleared.c_str()[0] == '\0');
    CHECK(cleared.push_back('z'));
    CHECK(cleared == "z");
    CHECK(cleared.Validate());

    ftl::sf::String aliasSource("abcdef");
    aliasSource = aliasSource.c_str();
    CHECK(aliasSource == "abcdef");
    aliasSource = aliasSource.c_str() + 2;
    CHECK(aliasSource == "cdef");
    CHECK(aliasSource.Validate());
}

void TestBinaryAndSelfAppend() {
    const char bin[] = {'a', '\0', 'b', 'c'};
    ftl::sf::String binary(bin, 4);
    CHECK(binary.size() == 4);
    CHECK(binary.capacity() >= 16);
    CHECK(binary.data()[1] == '\0');
    CHECK(std::memcmp(binary.data(), bin, 4) == 0);
    CHECK(binary.c_str()[4] == '\0');
    CHECK(binary.Validate());
    CHECK(binary == ftl::sf::String(bin, 4));
    CHECK(binary != ftl::sf::String(bin, 3));
    CHECK(binary.Equals(ftl::sf::String(bin, 4)));
    CHECK(!binary.EqualsCString("a"));
    CHECK(binary.find('b') == 2);
    CHECK(binary.find('\0') == 1);
    CHECK(binary.find(ftl::sf::String(bin + 1, 2)) == 1);
    ftl::sf::String binarySub = binary.substr(1, 2);
    CHECK(binarySub.size() == 2);
    CHECK(std::memcmp(binarySub.data(), bin + 1, 2) == 0);
    CHECK(binarySub.Validate());

    ftl::sf::String inlineNul("abc");
    CHECK(inlineNul.capacity() == 15);
    CHECK(inlineNul.push_back('\0'));
    CHECK(inlineNul.size() == 4);
    CHECK(inlineNul.capacity() >= 16);
    CHECK(inlineNul.data()[3] == '\0');
    CHECK(inlineNul.c_str()[4] == '\0');
    CHECK(inlineNul.Validate());

    ftl::sf::String inlineAppendNul("xy");
    CHECK(inlineAppendNul.append(bin, 1));
    CHECK(inlineAppendNul.capacity() == 15);
    CHECK(inlineAppendNul == "xya");
    CHECK(inlineAppendNul.append(bin + 1, 1));
    CHECK(inlineAppendNul.size() == 4);
    CHECK(inlineAppendNul.capacity() >= 16);
    CHECK(inlineAppendNul.Validate());
    CHECK(inlineAppendNul.data()[3] == '\0');

    ftl::sf::String binarySelf(bin, 4);
    CHECK(binarySelf.append(binarySelf));
    CHECK(binarySelf.size() == 8);
    CHECK(std::memcmp(binarySelf.data(), "a\0bca\0bc", 8) == 0);
    CHECK(binarySelf.Validate());
    CHECK(binarySelf.append(binarySelf.c_str() + 1, 2));
    CHECK(binarySelf.size() == 10);
    CHECK(binarySelf.Validate());
    CHECK(binarySelf.data()[8] == '\0' && binarySelf.data()[9] == 'b');

    ftl::sf::String self("ab");
    CHECK(self.append(self));
    CHECK(self == "abab");
    CHECK(self.Validate());
    CHECK(self.append(self.c_str() + 1, 3));
    CHECK(self == "ababbab");
    CHECK(self.Validate());

    ftl::sf::String boundary("0123456789abcde");
    CHECK(boundary.capacity() == 15);
    CHECK(boundary.append(boundary.c_str(), 10));
    CHECK(boundary.size() == 25);
    CHECK(boundary.capacity() >= 25);
    CHECK(boundary == "0123456789abcde0123456789");
    CHECK(boundary.Validate());

    ftl::sf::String overlap("abcdefghijkl");
    CHECK(overlap.capacity() == 15);
    CHECK(overlap.append(overlap.c_str() + 4, 6));
    CHECK(overlap.size() == 18);
    CHECK(overlap.capacity() >= 18);
    CHECK(overlap == "abcdefghijkl" "efghij");
    CHECK(overlap.Validate());

    const char base[] = "abcdefghijklmnopqrstuvwxyz";
    ftl::sf::String longOverlap(base);
    CHECK(longOverlap.size() == 26);
    CHECK(longOverlap.capacity() >= 26);
    const ftl::sf::usize capacityBefore = longOverlap.capacity();
    CHECK(longOverlap.append(longOverlap.c_str() + 2, 20));
    CHECK(longOverlap.size() == 46);
    CHECK(longOverlap.capacity() >= 46);
    CHECK(longOverlap.capacity() >= capacityBefore);
    char expected[47];
    std::memcpy(expected, base, 26);
    std::memcpy(expected + 26, base + 2, 20);
    expected[46] = '\0';
    CHECK(std::memcmp(longOverlap.data(), expected, 47) == 0);
    CHECK(longOverlap.Validate());

    ftl::sf::String terminator("abc");
    CHECK(terminator.append(terminator.c_str() + terminator.size(), 1));
    CHECK(terminator.size() == 4);
    CHECK(terminator.capacity() >= 16);
    CHECK(terminator.data()[3] == '\0');
    CHECK(terminator.c_str()[4] == '\0');
    CHECK(terminator.Validate());
}

void TestSsoMutationRegression() {
    {
        ftl::sf::String mutated("0123456789");
        mutated.data()[5] = '\0';
        CHECK(mutated.size() == 5);
        CHECK(mutated.append("XY", 2));
        CHECK(mutated == "01234XY");
        CHECK(mutated.size() == 7);
        CHECK(mutated.c_str()[7] == '\0');
        CHECK(mutated.Validate());
        for (ftl::sf::usize i = mutated.size(); i < 16; ++i) {
            CHECK(mutated.data()[i] == '\0');
        }
        CHECK(mutated.substr(2, 5) == "234XY");
        CHECK(mutated.substr(2, 5).Validate());
        CHECK(mutated.find("XY") == 5);
        CHECK(mutated.append("!", 1));
        CHECK(mutated == "01234XY!");
        CHECK(mutated.size() == 8);
        CHECK(mutated.c_str()[8] == '\0');
        CHECK(mutated.Validate());
        for (ftl::sf::usize i = mutated.size(); i < 16; ++i) {
            CHECK(mutated.data()[i] == '\0');
        }
    }

    {
        ftl::sf::String stale("ab");
        stale.data()[8] = 'X';
        CHECK(stale.size() == 2);
        CHECK(stale.append("CDEFGH", 6));
        CHECK(stale == "abCDEFGH");
        CHECK(stale.size() == 8);
        CHECK(stale.c_str()[8] == '\0');
        CHECK(stale.data()[8] == '\0');
        CHECK(stale.Validate());
        CHECK(stale.substr(2, 2) == "CD");
        CHECK(stale.substr(2, 2).Validate());
        CHECK(stale.append("ij", 2));
        CHECK(stale == "abCDEFGHij");
        CHECK(stale.Validate());
    }

    {
        ftl::sf::String mutatedNul("abcdefghij");
        mutatedNul.data()[3] = '\0';
        CHECK(mutatedNul.size() == 3);
        CHECK(mutatedNul.substr(5, 5).empty());
        CHECK(mutatedNul.substr(5, 5).Validate());
        CHECK(mutatedNul.substr(2, 1) == "c");
        CHECK(mutatedNul.substr(2, 1).Validate());
        CHECK(mutatedNul.substr(3, 3).empty());
        CHECK(mutatedNul.substr(3, 3).Validate());
        CHECK(mutatedNul.substr(0, 10) == "abc");
        CHECK(mutatedNul.substr(0, 10).Validate());
        CHECK(mutatedNul.substr(0).size() == 3);
        CHECK(mutatedNul.substr(0).Validate());
    }

    {
        const char base[] = "0123456789abcde";
        for (ftl::sf::usize length = 0; length <= 15; ++length) {
            for (ftl::sf::usize nulAt = 0; nulAt <= length; ++nulAt) {
                ftl::sf::String text(base, length);
                text.data()[nulAt] = '\0';
                CHECK(text.size() == nulAt);
                for (ftl::sf::usize position = 0; position <= length + 2;
                     ++position) {
                    for (ftl::sf::usize count = 0; count <= length + 2;
                         ++count) {
                        ftl::sf::String sub = text.substr(position, count);
                        ftl::sf::usize expectedLength = 0;
                        if (position <= nulAt) {
                            const ftl::sf::usize remaining = nulAt - position;
                            expectedLength = count < remaining ? count
                                                               : remaining;
                        }
                        CHECK(sub.size() == expectedLength);
                        for (ftl::sf::usize i = 0; i < expectedLength; ++i) {
                            CHECK(sub.data()[i] == base[position + i]);
                        }
                        CHECK(sub.c_str()[expectedLength] == '\0');
                        for (ftl::sf::usize i = expectedLength; i < 16; ++i) {
                            CHECK(sub.data()[i] == '\0');
                        }
                        CHECK(sub.Validate());
                    }
                    ftl::sf::String defaultSub = text.substr(position);
                    const ftl::sf::usize expectedDefault =
                        position <= nulAt ? nulAt - position : 0;
                    CHECK(defaultSub.size() == expectedDefault);
                    for (ftl::sf::usize i = 0; i < expectedDefault; ++i) {
                        CHECK(defaultSub.data()[i] == base[position + i]);
                    }
                    CHECK(defaultSub.c_str()[expectedDefault] == '\0');
                    for (ftl::sf::usize i = expectedDefault; i < 16; ++i) {
                        CHECK(defaultSub.data()[i] == '\0');
                    }
                    CHECK(defaultSub.Validate());
                }
            }
        }
    }
}

void TestCopyMoveSwap() {
    ftl::sf::String inlineSource("inline");
    ftl::sf::String inlineCopy(inlineSource);
    CHECK(inlineCopy == inlineSource);
    CHECK(inlineCopy.push_back('!'));
    CHECK(inlineCopy == "inline!");
    CHECK(inlineSource == "inline");
    CHECK(inlineCopy.Validate());

    ftl::sf::String heapSource("this is a heap string longer than fifteen");
    ftl::sf::String heapCopy(heapSource);
    CHECK(heapCopy == heapSource);
    CHECK(heapCopy.size() == heapSource.size());
    CHECK(heapCopy.data() != heapSource.data());
    heapCopy.data()[0] = 'T';
    CHECK(heapSource.data()[0] == 't');
    CHECK(heapCopy != heapSource);
    CHECK(heapCopy.Validate() && heapSource.Validate());

    ftl::sf::String target("target");
    target = heapSource;
    CHECK(target == heapSource);
    target = inlineSource;
    CHECK(target == inlineSource);
    target = AliasOf(target);
    CHECK(target == inlineSource);

    ftl::sf::String heapSelf("heap self assignment string");
    heapSelf = AliasOf(heapSelf);
    CHECK(heapSelf == "heap self assignment string");
    CHECK(heapSelf.Validate());

    const char bin[] = {'q', '\0', 'w', 'e'};
    ftl::sf::String binSource(bin, 4);
    ftl::sf::String binTarget;
    binTarget = binSource;
    CHECK(binTarget.size() == 4);
    CHECK(std::memcmp(binTarget.data(), bin, 4) == 0);
    CHECK(binTarget.Validate());

    ftl::sf::String moveSource("move me to heap storage please");
    const char* oldPtr = moveSource.data();
    ftl::sf::String moved(std::move(moveSource));
    CHECK(moved.c_str() == oldPtr);
    CHECK(moved == "move me to heap storage please");
    CHECK(moveSource.empty());
    CHECK(moveSource.size() == 0);
    CHECK(moveSource.c_str()[0] == '\0');
    CHECK(moveSource.Validate() && moved.Validate());

    ftl::sf::String inlineMoveSource("short");
    ftl::sf::String inlineMoved(std::move(inlineMoveSource));
    CHECK(inlineMoved == "short");
    CHECK(inlineMoveSource.empty() && inlineMoveSource.Validate());

    ftl::sf::String moveTarget("old heap destination string number one");
    moveTarget = std::move(moved);
    CHECK(moveTarget == "move me to heap storage please");
    CHECK(moved.empty() && moved.Validate());
    CHECK(moveTarget.Validate());
    ftl::sf::String inlineAssignSource("tiny");
    moveTarget = std::move(inlineAssignSource);
    CHECK(moveTarget == "tiny");
    CHECK(inlineAssignSource.empty());
    CHECK(moveTarget.Validate());

    ftl::sf::String a("inline-a");
    ftl::sf::String b("inline-bb");
    a.swap(b);
    CHECK(a == "inline-bb" && b == "inline-a");
    CHECK(a.Validate() && b.Validate());

    ftl::sf::String heap("heap string with enough characters");
    ftl::sf::String inl("inl");
    heap.swap(inl);
    CHECK(heap == "inl" && heap.Validate());
    CHECK(inl == "heap string with enough characters" && inl.Validate());
    inl.swap(heap);
    CHECK(heap == "heap string with enough characters");
    CHECK(inl == "inl");
    CHECK(heap.Validate() && inl.Validate());

    ftl::sf::String heap2("second heap string long enough");
    const char* heapPtr = heap.data();
    const char* heap2Ptr = heap2.data();
    heap.swap(heap2);
    CHECK(heap.c_str() == heap2Ptr && heap2.c_str() == heapPtr);
    CHECK(heap == "second heap string long enough");
    CHECK(heap2 == "heap string with enough characters");
    CHECK(heap.Validate() && heap2.Validate());
    heap.swap(heap);
    CHECK(heap == "second heap string long enough");
}

void TestLongAndCapacity() {
    ftl::sf::String longString;
    const int count = 6000;
    for (int i = 0; i < count; ++i) {
        const char ch = static_cast<char>('a' + (i % 26));
        CHECK(longString.push_back(ch));
    }
    CHECK(longString.size() == static_cast<ftl::sf::usize>(count));
    CHECK(longString.length() == static_cast<ftl::sf::usize>(count));
    CHECK(longString.capacity() >= static_cast<ftl::sf::usize>(count));
    CHECK(std::strlen(longString.c_str()) == static_cast<ftl::sf::usize>(count));
    CHECK(longString.find("abc") == 0);
    CHECK(longString.find("xyz") == 23);
    CHECK(longString.find('a', 1) == 26);
    CHECK(longString.Validate());

    ftl::sf::String chunked;
    const char* chunk = "0123456789abcdef";
    const int chunkCount = 400;
    for (int i = 0; i < chunkCount; ++i) {
        CHECK(chunked.append(chunk));
    }
    CHECK(chunked.size() == 6400);
    CHECK(chunked.Validate());

    ftl::sf::String longCopy = longString.substr(0, 1234);
    CHECK(longCopy.size() == 1234);
    CHECK(longCopy == longString.substr(0, 1234));
    CHECK(longCopy != longString);
    CHECK(longCopy.Validate());
    ftl::sf::String longSub = longString.substr(4990, 10);
    CHECK(longSub.size() == 10);
    CHECK(longSub == "yzabcdefgh");
    CHECK(longSub.Validate());

    ftl::sf::String retained("content");
    CHECK(retained.reserve(100));
    CHECK(retained.capacity() >= 100);
    CHECK(retained == "content");
    const ftl::sf::usize retainedCapacity = retained.capacity();
    retained.clear();
    CHECK(retained.empty());
    CHECK(retained.capacity() == retainedCapacity);
    CHECK(retained.c_str()[0] == '\0');
    CHECK(retained.Validate());
    CHECK(retained.push_back('x'));
    CHECK(retained == "x");
    CHECK(retained.capacity() == retainedCapacity);
    CHECK(retained.Validate());

    ftl::sf::String bounded("keep");
    CHECK(!bounded.reserve(ftl::sf::kInvalidIndex));
    CHECK(bounded == "keep");
    CHECK(bounded.Validate());
    CHECK(!bounded.reserve(
        static_cast<ftl::sf::usize>(ftl::sf::String::kMaxHeapSize) + 1u));
    CHECK(bounded == "keep");
    CHECK(bounded.reserve(0));
    CHECK(bounded.reserve(15));
    CHECK(bounded.Validate());

    ftl::sf::String bigReserve;
    CHECK(bigReserve.reserve(5000));
    CHECK(bigReserve.capacity() >= 5000);
    CHECK(bigReserve.empty());
    CHECK(bigReserve.c_str()[0] == '\0');
    CHECK(bigReserve.Validate());
    for (int i = 0; i < 100; ++i) {
        CHECK(bigReserve.push_back('a'));
    }
    CHECK(bigReserve.size() == 100);
    CHECK(bigReserve.capacity() >= 5000);
    CHECK(bigReserve.Validate());
}

void TestHash() {
    ftl::sf::String a("hash me");
    ftl::sf::String b("hash me");
    ftl::sf::String c("hash other");
    ftl::sf::Hash<ftl::sf::String> hasher;
    CHECK(hasher(a) == hasher(b));
    CHECK(hasher(a) == ftl::sf::StringHash(a));
    CHECK(hasher(a) != hasher(c));
    const char bin[] = {'a', '\0', 'b'};
    ftl::sf::String binA(bin, 3);
    ftl::sf::String binB(bin, 3);
    ftl::sf::String binC("a");
    CHECK(hasher(binA) == hasher(binB));
    CHECK(hasher(binA) != hasher(binC));
    ftl::sf::String longA("this is a long hash string exceeding small string capacity");
    ftl::sf::String longB(longA);
    CHECK(hasher(longA) == hasher(longB));
}

void TestMtString() {
    ftl::sf::mt::String locked;
    CHECK(locked.empty());
    CHECK(locked.size() == 0);
    CHECK(locked.capacity() >= 15);
    CHECK(locked.append("a"));
    CHECK(locked.push_back('b'));
    CHECK(locked.append("cdefghijklmnop", 14));
    CHECK(locked.size() == 16);
    CHECK(locked.Snapshot() == "abcdefghijklmnop");
    CHECK(locked.Snapshot().Validate());
    CHECK(!locked.empty());
    CHECK(locked.reserve(64));
    CHECK(locked.capacity() >= 64);
    CHECK(locked.append(ftl::sf::String("qrstuvwxyz0123456789")));
    CHECK(locked.WithLock([](ftl::sf::String& text) { return text.size(); }) == 36);
    CHECK(locked.WithLock(
        [](const ftl::sf::String& text) { return text.Validate(); }));
    CHECK(locked.TryWithLock([](ftl::sf::String& text) {
        text += "++";
        return true;
    }));
    CHECK(locked.Snapshot().size() == 38);

    const ftl::sf::mt::String& constLocked = locked;
    CHECK(constLocked.WithLock(
        [](const ftl::sf::String& text) { return text.size(); }) == 38);
    CHECK(constLocked.TryWithLock(
        [](const ftl::sf::String& text) { return text.Validate(); }));

    bool nestedTry = true;
    CHECK(locked.WithLock([&nestedTry, &locked](ftl::sf::String& text) {
        nestedTry = locked.TryWithLock([](ftl::sf::String& inner) {
            inner.clear();
        });
        return text.size();
    }) == 38);
    CHECK(!nestedTry);
    CHECK(locked.Snapshot().size() == 38);
    ftl::sf::String snapshot = locked.Snapshot();
    CHECK(snapshot.size() == 38 && snapshot.Validate());
    snapshot.clear();
    CHECK(locked.size() == 38);
    locked.clear();
    CHECK(locked.empty());
    CHECK(locked.Snapshot().empty());

    ftl::sf::mt::String shared;
    CHECK(shared.append("seed"));
    constexpr int kThreads = 4;
    constexpr int kIterations = 250;
    constexpr ftl::sf::usize expected =
        4 + static_cast<ftl::sf::usize>(kThreads) *
                static_cast<ftl::sf::usize>(kIterations) * 3;
    std::atomic<bool> done{false};
    ftl::mt::Thread reader([&shared, &done] {
        while (!done.load(std::memory_order_relaxed)) {
            ftl::sf::String current = shared.Snapshot();
            CHECK(current.Validate());
            CHECK(current.size() <= expected);
            CHECK(shared.size() <= expected);
        }
    });
    ftl::mt::Thread workers[kThreads];
    for (int t = 0; t < kThreads; ++t) {
        workers[t] = ftl::mt::Thread([&shared] {
            for (int i = 0; i < kIterations; ++i) {
                CHECK(shared.append("ab", 2));
                CHECK(shared.push_back('c'));
            }
        });
    }
    for (int t = 0; t < kThreads; ++t) {
        workers[t].join();
    }
    done.store(true, std::memory_order_relaxed);
    reader.join();
    CHECK(shared.size() == expected);
    CHECK(!shared.empty());
    ftl::sf::String finalCopy = shared.Snapshot();
    CHECK(finalCopy.size() == expected);
    CHECK(finalCopy.Validate());
}

void TestMtStringEditView() {
    ftl::sf::mt::String editable("base");
    CHECK(editable.edit([](ftl::sf::String& text) {
        text.append("-edit", 5);
        return text.size();
    }) == 9);
    CHECK(editable.view([](const ftl::sf::String& text) {
        return text == "base-edit" && text.Validate();
    }));
    const ftl::sf::mt::String& constEditable = editable;
    CHECK(constEditable.view([](const ftl::sf::String& text) {
        return text.size();
    }) == 9);
    CHECK(editable.edit([](ftl::sf::String& text) {
        text.data()[0] = 'B';
        return text.c_str()[0];
    }) == 'B');
    CHECK(editable.view([](const ftl::sf::String& text) {
        return text == "Base-edit" && text.Validate();
    }));
    const auto viewSize = [](const ftl::sf::String& text) {
        return text.size();
    };
    static_assert(std::is_same_v<decltype(editable.view(viewSize)),
                                 ftl::sf::usize>);
    const auto viewRef = [](const ftl::sf::String& text)
        -> const ftl::sf::String& { return text; };
    static_assert(std::is_same_v<decltype(constEditable.view(viewRef)),
                                 const ftl::sf::String&>);

    ftl::sf::mt::String shared("seed");
    constexpr int kThreads = 4;
    constexpr int kIterations = 250;
    const ftl::sf::usize expected =
        4 + static_cast<ftl::sf::usize>(kThreads) *
                static_cast<ftl::sf::usize>(kIterations) * 2;
    std::atomic<bool> done{false};
    ftl::mt::Thread observer([&shared, &done] {
        while (!done.load(std::memory_order_relaxed)) {
            const ftl::sf::usize size = shared.view(
                [](const ftl::sf::String& text) {
                    CHECK(text.Validate());
                    return text.size();
                });
            CHECK(size <= expected);
        }
    });
    ftl::mt::Thread workers[kThreads];
    for (int worker = 0; worker < kThreads; ++worker) {
        workers[worker] = ftl::mt::Thread([&shared] {
            for (int i = 0; i < kIterations; ++i) {
                const ftl::sf::usize size = shared.edit(
                    [](ftl::sf::String& text) {
                        text.append("ab", 2);
                        return text.size();
                    });
                CHECK(size > 0);
            }
        });
    }
    for (int worker = 0; worker < kThreads; ++worker) {
        workers[worker].join();
    }
    done.store(true, std::memory_order_relaxed);
    observer.join();
    CHECK(shared.view([](const ftl::sf::String& text) {
        return text.size();
    }) == expected);
    CHECK(shared.edit([](ftl::sf::String& text) {
        text.push_back('!');
        return text.size();
    }) == expected + 1);
    CHECK(shared.view([](const ftl::sf::String& text) {
        return text.size() == expected + 1 && text.Validate();
    }));
}

} // namespace

int main() {
    ftl::sf::diag::SetSink(&QuietDiagnosticSink, &gDiagnosticCount);
#if defined(__unix__) || defined(__APPLE__)
    ftl::set_alloc_error_hook(&AllocationErrorHook);
    ftl::PlatformHooks hooks{
        &HookReserve, &HookCommit, &HookDecommit, &HookRelease,
        &HookPageSize, &HookWrite,
    };
    ftl::set_platform_hooks(&hooks);
#endif

    TestAllocationFailure();
    TestSizeAndTraits();
    TestBasicsAndSso();
    TestOperations();
    TestBinaryAndSelfAppend();
    TestSsoMutationRegression();
    TestCopyMoveSwap();
    TestLongAndCapacity();
    TestHash();
    TestMtString();
    TestMtStringEditView();

    std::printf("sf string tests passed (diag=%llu)\n",
                static_cast<unsigned long long>(
                    gDiagnosticCount.load(std::memory_order_relaxed)));
    return 0;
}
