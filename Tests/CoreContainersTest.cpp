#include "core/containers.hpp"
#include "core/ptr.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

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

struct Tracked {
    static int live;
    static int constructed;
    static int destroyed;

    int value;

    explicit Tracked(int initial = 0) noexcept : value(initial) {
        ++live;
        ++constructed;
    }

    Tracked(const Tracked& other) noexcept : value(other.value) {
        ++live;
        ++constructed;
    }

    Tracked(Tracked&& other) noexcept : value(other.value) {
        other.value = -1;
        ++live;
        ++constructed;
    }

    Tracked& operator=(const Tracked& other) noexcept {
        if (this != &other) {
            value = other.value;
        }
        return *this;
    }

    Tracked& operator=(Tracked&& other) noexcept {
        if (this != &other) {
            value = other.value;
            other.value = -1;
        }
        return *this;
    }

    ~Tracked() noexcept {
        --live;
        ++destroyed;
    }

    bool operator==(const Tracked& other) const noexcept {
        return value == other.value;
    }

    bool operator!=(const Tracked& other) const noexcept {
        return value != other.value;
    }
};

int Tracked::live = 0;
int Tracked::constructed = 0;
int Tracked::destroyed = 0;

struct alignas(64) OverAligned {
    uint64_t value;

    explicit OverAligned(uint64_t initial = 0) noexcept : value(initial) {}

    bool operator==(const OverAligned& other) const noexcept {
        return value == other.value;
    }
};

struct TrivialPair {
    int a;
    int b;
};

struct ConstMemberTrivial {
    const int v;

    explicit ConstMemberTrivial(int value = 0) noexcept : v(value) {}
    ConstMemberTrivial(const ConstMemberTrivial&) noexcept = default;
    ConstMemberTrivial& operator=(const ConstMemberTrivial&) = delete;
    ConstMemberTrivial(ConstMemberTrivial&&) noexcept = default;
    ConstMemberTrivial& operator=(ConstMemberTrivial&&) = delete;
};

struct alignas(64) OverAlignedTrivial {
    int x;
};

struct CollideKey {
    int id;

    explicit CollideKey(int value = 0) noexcept : id(value) {}

    bool operator==(const CollideKey& other) const noexcept {
        return id == other.id;
    }
};

struct MoveOnlyKey {
    int id;

    explicit MoveOnlyKey(int value = 0) noexcept : id(value) {}
    MoveOnlyKey(const MoveOnlyKey&) = delete;
    MoveOnlyKey& operator=(const MoveOnlyKey&) = delete;

    MoveOnlyKey(MoveOnlyKey&& other) noexcept : id(other.id) {
        other.id = -1;
    }

    MoveOnlyKey& operator=(MoveOnlyKey&& other) noexcept {
        if (this != &other) {
            id = other.id;
            other.id = -1;
        }
        return *this;
    }

    bool operator==(const MoveOnlyKey& other) const noexcept {
        return id == other.id;
    }
};

struct MoveOnlyValue {
    static int live;
    int value;

    explicit MoveOnlyValue(int initial = 0) noexcept : value(initial) {
        ++live;
    }

    MoveOnlyValue(const MoveOnlyValue&) = delete;
    MoveOnlyValue& operator=(const MoveOnlyValue&) = delete;

    MoveOnlyValue(MoveOnlyValue&& other) noexcept : value(other.value) {
        other.value = -1;
        ++live;
    }

    MoveOnlyValue& operator=(MoveOnlyValue&& other) noexcept {
        if (this != &other) {
            value = other.value;
            other.value = -1;
        }
        return *this;
    }

    ~MoveOnlyValue() noexcept { --live; }
};

int MoveOnlyValue::live = 0;

struct Immovable {
    int value;

    explicit Immovable(int initial) noexcept : value(initial) {}
    Immovable(const Immovable&) = delete;
    Immovable& operator=(const Immovable&) = delete;
    Immovable(Immovable&&) = delete;
    Immovable& operator=(Immovable&&) = delete;
};

struct ImmovableHolder {
    ftl::string text;

    explicit ImmovableHolder(const char* source) noexcept : text(source) {}
    ImmovableHolder(const ImmovableHolder&) = delete;
    ImmovableHolder& operator=(const ImmovableHolder&) = delete;
    ImmovableHolder(ImmovableHolder&&) = delete;
    ImmovableHolder& operator=(ImmovableHolder&&) = delete;
};

enum class Color : unsigned char {
    Red = 1,
    Green = 2,
    Blue = 3,
};

std::size_t AddressOf(const void* pointer) noexcept {
    return reinterpret_cast<std::size_t>(pointer);
}

template <typename T>
T& AliasOf(T& value) noexcept {
    return value;
}

} // namespace

namespace ftl {

template <>
struct hash<CollideKey> {
    Size operator()(const CollideKey&) const noexcept { return 42; }
};

template <>
struct hash<MoveOnlyKey> {
    Size operator()(const MoveOnlyKey& key) const noexcept {
        return static_cast<Size>(key.id);
    }
};

} // namespace ftl

namespace {

void TestString() {
    static_assert(sizeof(ftl::string) == 16,
                  "ftl::string must be exactly 16 bytes");
    static_assert(alignof(ftl::string) <= 16,
                  "ftl::string alignment must be <= 16");

    ftl::string empty;
    CHECK(empty.empty());
    CHECK(empty.size() == 0);
    CHECK(empty.length() == 0);
    CHECK(empty.capacity() == 15);
    CHECK(std::strcmp(empty.c_str(), "") == 0);
    CHECK(empty.find('a') == ftl::kInvalidIndex);
    CHECK(empty.find("a") == ftl::kInvalidIndex);
    CHECK(empty == "");
    CHECK(empty != "x");
    CHECK(empty.substr(0) == "");
    CHECK(empty.substr(5) == "");
    CHECK(empty.substr(0, 0) == "");
    CHECK(empty == ftl::string());

    ftl::string inline15("0123456789abcde");
    CHECK(inline15.size() == 15);
    CHECK(inline15.capacity() == 15);
    CHECK(inline15.c_str()[15] == '\0');
    const std::size_t inlineBegin = AddressOf(&inline15);
    const std::size_t inlineData = AddressOf(inline15.c_str());
    CHECK(inlineData >= inlineBegin && inlineData < inlineBegin + sizeof(ftl::string));

    ftl::string heap16("0123456789abcdef");
    CHECK(heap16.size() == 16);
    CHECK(heap16.capacity() >= 16);
    const std::size_t heapBegin = AddressOf(&heap16);
    const std::size_t heapData = AddressOf(heap16.c_str());
    CHECK(heapData < heapBegin || heapData >= heapBegin + sizeof(ftl::string));
    CHECK(heap16.c_str()[16] == '\0');

    CHECK(inline15.append("f"));
    CHECK(inline15 == heap16);
    CHECK(inline15.size() == 16);
    CHECK(inline15.capacity() >= 16);

    ftl::string hello("hello");
    CHECK(hello.size() == 5);
    CHECK(hello == "hello");
    CHECK(!(hello == "world"));
    CHECK(hello.find('l') == 2);
    CHECK(hello.find('z') == ftl::kInvalidIndex);
    CHECK(hello.find("ll") == 2);
    CHECK(hello.find("lo") == 3);
    CHECK(hello.find("xx") == ftl::kInvalidIndex);
    CHECK(hello.find("l", 3) == 3);
    CHECK(hello.find("") == 0);
    CHECK(hello.find("", 3) == 3);
    CHECK(hello.find("", 6) == ftl::kInvalidIndex);
    CHECK(hello.find("hello", 1) == ftl::kInvalidIndex);
    CHECK(hello.substr(1, 3) == "ell");
    CHECK(hello.substr(3) == "lo");
    CHECK(hello.substr(10) == "");
    CHECK(hello.substr(2, 0) == "");
    CHECK(hello != "hell");
    CHECK(hello < "world");
    CHECK(!(ftl::string("world") < hello));
    CHECK(hello.Compare("hello") == 0);
    CHECK(hello.Compare("hell") > 0);
    CHECK(hello.Equals("hello"));
    CHECK(hello.EqualsCString("hello"));
    CHECK(!hello.EqualsCString(nullptr));
    CHECK(hello == "hello");
    CHECK("hello" == hello);
    CHECK("hello" != ftl::string("other"));

    ftl::string copy(hello);
    CHECK(copy == hello);
    copy += " world";
    CHECK(copy.size() == 11);
    CHECK(copy == "hello world");
    CHECK(copy.find("world") == 6);
    CHECK(copy.push_back('!'));
    CHECK(copy == "hello world!");
    CHECK(copy.append(" More"));
    CHECK(copy == "hello world! More");
    ftl::string suffix("!");
    CHECK(copy.append(suffix));
    CHECK(copy == "hello world! More!");
    CHECK(copy.append(suffix.data(), suffix.size()));
    CHECK(copy == "hello world! More!!");
    const char* copyExpected = "hello world! More!!";
    CHECK(copy == copyExpected);
    CHECK(copy.find("More") == 13);
    CHECK(copy.substr(13, 4) == "More");
    CHECK(copy.push_back('?'));
    CHECK(copy.data()[copy.size() - 1] == '?');

    ftl::string combined = hello + " there";
    CHECK(combined == "hello there");
    ftl::string combined2 = "say " + hello;
    CHECK(combined2 == "say hello");
    ftl::string combined3 = hello + suffix;
    CHECK(combined3 == "hello!");
    CHECK(hello == "hello");

    ftl::string self("ab");
    CHECK(self.append(self));
    CHECK(self == "abab");
    ftl::string growingSelf("0123456789abcdef");
    CHECK(growingSelf.append(growingSelf));
    CHECK(growingSelf == "0123456789abcdef0123456789abcdef");
    ftl::string sliceAlias("0123456789abcdef");
    CHECK(sliceAlias.append(sliceAlias.data() + 4, 8));
    CHECK(sliceAlias == "0123456789abcdef456789ab");
    ftl::string inlineAlias("xyz");
    CHECK(inlineAlias.append(inlineAlias.data() + 1, 2));
    CHECK(inlineAlias == "xyz" "yz");

    ftl::string moved(std::move(copy));
    CHECK(copy.empty());
    CHECK(copy.size() == 0 && copy.c_str()[0] == '\0');
    CHECK(moved == "hello world! More!!?");
    ftl::string moveAssigned("old");
    moveAssigned = std::move(moved);
    CHECK(moved.empty());
    CHECK(moveAssigned == "hello world! More!!?");

    ftl::string assigned;
    assigned = hello;
    CHECK(assigned == "hello");
    assigned = AliasOf(assigned);
    CHECK(assigned == "hello");
    assigned = "new";
    CHECK(assigned == "new");
    assigned = "";
    CHECK(assigned.empty());
    assigned = nullptr;
    CHECK(assigned.empty());
    assigned = "keep-change";
    assigned.clear();
    CHECK(assigned.empty() && assigned.c_str()[0] == '\0');
    CHECK(assigned.push_back('z'));
    CHECK(assigned == "z");

    ftl::string heapPrefix("heap value string 1234567890");
    ftl::string selfPointer = heapPrefix;
    const char* heapPointer = heapPrefix.c_str();
    selfPointer = heapPointer;
    CHECK(selfPointer == heapPrefix);

    ftl::string longString;
    const int count = 5000;
    for (int i = 0; i < count; ++i) {
        const char ch = static_cast<char>('a' + (i % 26));
        CHECK(longString.push_back(ch));
    }
    CHECK(longString.size() == static_cast<size_t>(count));
    CHECK(longString.capacity() >= static_cast<size_t>(count));
    CHECK(std::strlen(longString.c_str()) == static_cast<std::size_t>(count));
    CHECK(longString.find("abc") == 0);
    CHECK(longString.find("xyz") == 23);
    ftl::string longCopy = longString.substr(0, 1234);
    CHECK(longCopy.size() == 1234);
    CHECK(longCopy == longString.substr(0, 1234));
    CHECK(longCopy != longString);
    ftl::string longSub = longString.substr(4990, 10);
    CHECK(longSub.size() == 10);
    CHECK(longSub == "yzabcdefgh");

    ftl::string binarySource("plain");
    CHECK(binarySource.reserve(100));
    CHECK(binarySource.capacity() >= 100);
    CHECK(binarySource == "plain");

    const char raw[] = {'a', '\0', 'b', '\0', 'c'};
    ftl::string binary(raw, 5);
    CHECK(binary.size() == 5);
    CHECK(std::memcmp(binary.data(), raw, 5) == 0);
    CHECK(binary.c_str()[5] == '\0');
    CHECK(binary.capacity() >= 16);
    CHECK(binary.find(ftl::string(raw, 3)) == 0);
    CHECK(binary.find(ftl::string(raw + 1, 2)) == 1);
    CHECK(binary.find(static_cast<char>('\0')) == 1);
    CHECK(binary.append(raw, 5));
    CHECK(binary.size() == 10);
    const char rawDouble[] = {'a', '\0', 'b', '\0', 'c',
                              'a', '\0', 'b', '\0', 'c'};
    CHECK(std::memcmp(binary.data(), rawDouble, 10) == 0);
    CHECK(binary.c_str()[10] == '\0');
    ftl::string binarySub = binary.substr(1, 4);
    CHECK(binarySub.size() == 4);
    CHECK(binarySub.data()[0] == '\0');
    CHECK(binarySub.data()[1] == 'b');
    CHECK(binarySub.data()[2] == '\0');
    CHECK(binarySub.data()[3] == 'c');
    CHECK(binarySub.c_str()[4] == '\0');

    ftl::string inlineWithNul("x");
    CHECK(inlineWithNul.append("y\0z", 3));
    CHECK(inlineWithNul.size() == 4);
    CHECK(inlineWithNul.capacity() >= 16);
    const char withNul[] = {'x', 'y', '\0', 'z'};
    CHECK(std::memcmp(inlineWithNul.data(), withNul, 4) == 0);

    ftl::string swappedInline("abc");
    ftl::string swappedHeap("0123456789abcdefghij");
    swappedInline.swap(swappedHeap);
    CHECK(swappedInline == "0123456789abcdefghij");
    CHECK(swappedHeap == "abc");
    swappedInline.swap(swappedHeap);
    CHECK(swappedInline == "abc");
    CHECK(swappedHeap == "0123456789abcdefghij");
    ftl::string heapOther("another-long-heap-string-xyz");
    swappedHeap.swap(heapOther);
    CHECK(swappedHeap == "another-long-heap-string-xyz");
    CHECK(heapOther == "0123456789abcdefghij");
    swappedHeap.swap(swappedHeap);
    CHECK(swappedHeap == "another-long-heap-string-xyz");

    ftl::string bounded("keep");
    CHECK(!bounded.reserve(ftl::kInvalidIndex));
    CHECK(bounded == "keep");
    if constexpr (sizeof(size_t) > sizeof(uint32_t)) {
        const size_t overMax =
            static_cast<size_t>(static_cast<uint64_t>(0x100000000ULL));
        CHECK(!bounded.reserve(overMax));
        CHECK(bounded == "keep");
        ftl::string tooLong("x", overMax);
        CHECK(tooLong.empty());
    }
    CHECK(!bounded.append(static_cast<const char*>(nullptr)));
    ftl::string nullAppend;
    CHECK(nullAppend.append(static_cast<const char*>(nullptr), 0));
    CHECK(nullAppend.empty());

    ftl::string selfAssign0;
    selfAssign0 = AliasOf(selfAssign0);
    CHECK(selfAssign0.empty());

    {
        ftl::string mutated("0123456789");
        mutated.data()[5] = '\0';
        CHECK(mutated.size() == 5);
        CHECK(mutated.append("XY", 2));
        CHECK(mutated == "01234XY");
        CHECK(mutated.size() == 7);
        CHECK(mutated.c_str()[7] == '\0');
        for (size_t i = mutated.size(); i < 16; ++i) {
            CHECK(mutated.data()[i] == '\0');
        }
        CHECK(mutated.substr(2, 5) == "234XY");
        CHECK(mutated.find("XY") == 5);
        CHECK(mutated.append("!", 1));
        CHECK(mutated == "01234XY!");
        CHECK(mutated.size() == 8);
        CHECK(mutated.c_str()[8] == '\0');
        for (size_t i = mutated.size(); i < 16; ++i) {
            CHECK(mutated.data()[i] == '\0');
        }
    }

    {
        ftl::string stale("ab");
        stale.data()[8] = 'X';
        CHECK(stale.size() == 2);
        CHECK(stale.find('X') == ftl::kInvalidIndex);
        CHECK(stale.find('X', 0) == ftl::kInvalidIndex);
        CHECK(stale.find('a') == 0);
        CHECK(stale.find('b') == 1);
        CHECK(stale.find("bX") == ftl::kInvalidIndex);
        CHECK(stale.find("X") == ftl::kInvalidIndex);
        CHECK(stale.append("CDEFGH", 6));
        CHECK(stale == "abCDEFGH");
        CHECK(stale.size() == 8);
        CHECK(stale.c_str()[8] == '\0');
        CHECK(stale.data()[8] == '\0');
        CHECK(stale.substr(2, 2) == "CD");
        CHECK(stale.append("ij", 2));
        CHECK(stale == "abCDEFGHij");
    }

    {
        ftl::string staleTail("0123456789");
        staleTail.data()[5] = '\0';
        CHECK(staleTail.size() == 5);
        CHECK(staleTail.append("ABCDEFGHIJ", 10));
        CHECK(staleTail == "01234ABCDEFGHIJ");
        CHECK(staleTail.size() == 15);
        ftl::string staleSmall("ab");
        staleSmall.data()[4] = 'Z';
        CHECK(staleSmall.append("0123456789", 10));
        CHECK(staleSmall == "ab0123456789");
        CHECK(staleSmall.size() == 12);
    }

    {
        ftl::string mutatedNul("abcdefghij");
        mutatedNul.data()[3] = '\0';
        CHECK(mutatedNul.size() == 3);
        CHECK(mutatedNul.substr(5, 5).empty());
        CHECK(mutatedNul.substr(2, 1) == "c");
        CHECK(mutatedNul.substr(3, 3).empty());
        CHECK(mutatedNul.substr(0, 10) == "abc");
        CHECK(mutatedNul.substr(0).size() == 3);
    }

    {
        const char base[] = "0123456789abcde";
        const size_t baseCapacity = 15;
        for (size_t length = 0; length <= baseCapacity; ++length) {
            for (size_t nulAt = 0; nulAt <= length; ++nulAt) {
                ftl::string text(base, length);
                text.data()[nulAt] = '\0';
                CHECK(text.size() == nulAt);
                for (size_t position = 0; position <= length + 2;
                     ++position) {
                    for (size_t sliceCount = 0;
                         sliceCount <= length + 2; ++sliceCount) {
                        ftl::string sub = text.substr(position, sliceCount);
                        size_t expectedLength = 0;
                        if (position <= nulAt) {
                            const size_t remaining = nulAt - position;
                            expectedLength = sliceCount < remaining
                                                 ? sliceCount
                                                 : remaining;
                        }
                        CHECK(sub.size() == expectedLength);
                        for (size_t i = 0; i < expectedLength; ++i) {
                            CHECK(sub.data()[i] == base[position + i]);
                        }
                        CHECK(sub.c_str()[expectedLength] == '\0');
                        for (size_t i = expectedLength; i < 16; ++i) {
                            CHECK(sub.data()[i] == '\0');
                        }
                    }
                    ftl::string defaultSub = text.substr(position);
                    const size_t expectedDefault =
                        position <= nulAt ? nulAt - position : 0;
                    CHECK(defaultSub.size() == expectedDefault);
                    for (size_t i = 0; i < expectedDefault; ++i) {
                        CHECK(defaultSub.data()[i] == base[position + i]);
                    }
                    CHECK(defaultSub.c_str()[expectedDefault] == '\0');
                    for (size_t i = expectedDefault; i < 16; ++i) {
                        CHECK(defaultSub.data()[i] == '\0');
                    }
                }
            }
        }
    }

    {
        ftl::string heapNeedleSource("0123456789 abcdefghijklmnopqrstuvwxyz "
                                      "0123456789 abcdefghijklmnopqrstuvwxyz");
        ftl::string needle("xyz 012");
        CHECK(heapNeedleSource.find(needle) == 34);
        CHECK(heapNeedleSource.find(needle.data()) == 34);
        CHECK(heapNeedleSource.find('z') == 36);
        CHECK(heapNeedleSource.find('z', 37) == 74);
        CHECK(heapNeedleSource.find("missing-token") == ftl::kInvalidIndex);
        ftl::string repeated("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
        CHECK(repeated.find("aaab") == ftl::kInvalidIndex);
        CHECK(repeated.find("aaaa", 37) == ftl::kInvalidIndex);
        ftl::string shortNeedle("abababab");
        CHECK(shortNeedle.find("abab") == 0);
        CHECK(shortNeedle.find("abab", 1) == 2);
        CHECK(shortNeedle.find(ftl::string("abab"), 1) == 2);
        CHECK(shortNeedle.find(ftl::string("ba"), 5) == 5);
        ftl::string missed("mississippi");
        CHECK(missed.find(ftl::string("ssissi")) == 2);
        CHECK(missed.find(ftl::string("issippi")) == 4);
        ftl::string emptyNeedle;
        CHECK(missed.find(emptyNeedle) == 0);
        CHECK(missed.find(emptyNeedle.data()) == 0);
    }

    {
        char hay[64];
        char nd[32];
        ftl::Uint64 seed = 0x13198A2E03707344ULL;
        for (int round = 0; round < 600; ++round) {
            seed ^= seed >> 12;
            seed ^= seed << 25;
            seed ^= seed >> 27;
            const ftl::Uint64 random = seed * 2685821657736338717ULL;
            const size_t hayLength = static_cast<size_t>(random % 48U);
            const size_t ndLength =
                static_cast<size_t>((random >> 8U) % 21U);
            for (size_t i = 0; i < hayLength; ++i) {
                hay[i] = static_cast<char>(
                    'a' + static_cast<int>((random >> (16U + (i & 15U))) % 5U));
            }
            for (size_t i = 0; i < ndLength; ++i) {
                nd[i] = static_cast<char>(
                    'a' + static_cast<int>((random >> (20U + (i & 7U))) % 5U));
            }
            hay[hayLength] = '\0';
            nd[ndLength] = '\0';
            ftl::string text(hay, hayLength);
            ftl::string needle(nd, ndLength);
            const size_t start =
                hayLength == 0 ? 0 : static_cast<size_t>(random % (hayLength + 1U));
            size_t expected = ftl::kInvalidIndex;
            if (ndLength == 0) {
                expected = start;
            } else if (ndLength <= hayLength && start <= hayLength - ndLength) {
                for (size_t pos = start; pos + ndLength <= hayLength; ++pos) {
                    if (std::memcmp(hay + pos, nd, ndLength) == 0) {
                        expected = pos;
                        break;
                    }
                }
            }
            CHECK(text.find(needle, start) == expected);
            CHECK(text.find(needle.data(), start) == expected);
            const size_t charStart =
                hayLength == 0 ? 0 : static_cast<size_t>((random >> 4U) % (hayLength + 1U));
            const char wanted = static_cast<char>('a' + static_cast<int>((random >> 12U) % 6U));
            size_t expectedChar = ftl::kInvalidIndex;
            for (size_t pos = charStart; pos < hayLength; ++pos) {
                if (hay[pos] == wanted) {
                    expectedChar = pos;
                    break;
                }
            }
            CHECK(text.find(wanted, charStart) == expectedChar);
        }
    }
}

void TestVector() {
    static_assert(ftl::IsTriviallyDestructibleV<int>);
    static_assert(ftl::IsTriviallyDestructibleV<TrivialPair>);
    static_assert(!ftl::IsTriviallyDestructibleV<Tracked>);
    ftl::vector<int> vector;
    CHECK(vector.empty());
    CHECK(vector.size() == 0);
    CHECK(vector.capacity() == 0);
    CHECK(vector.data() == nullptr);
    CHECK(vector.begin() == vector.end());
    CHECK(vector.at(0) == nullptr);
    CHECK(!vector.pop_back());
    CHECK(!vector.erase(0));
    CHECK(!vector.insert(1, 5));

    CHECK(vector.push_back(10));
    CHECK(vector.push_back(20));
    int localValue = 30;
    CHECK(vector.push_back(std::move(localValue)));
    CHECK(vector.emplace_back(40));
    CHECK(vector.size() == 4);
    CHECK(!vector.empty());
    CHECK(vector.capacity() >= 4);
    CHECK(vector[0] == 10 && vector[3] == 40);
    CHECK(vector.front() == 10 && vector.back() == 40);
    CHECK(vector.at(2) != nullptr && *vector.at(2) == 30);
    CHECK(vector.at(4) == nullptr);
    const ftl::vector<int>& constVector = vector;
    CHECK(constVector[0] == 10 && constVector.at(3) != nullptr &&
          *constVector.at(3) == 40);
    CHECK(constVector.at(4) == nullptr);

    size_t sum = 0;
    for (int item : vector) {
        sum += static_cast<size_t>(item);
    }
    CHECK(sum == 100);

    const size_t oldCapacity = vector.capacity();
    CHECK(vector.reserve(16));
    CHECK(vector.capacity() >= 16);
    CHECK(vector.capacity() >= oldCapacity);
    CHECK(vector.size() == 4);
    CHECK(vector[3] == 40);
    CHECK(vector.reserve(4));

    ftl::vector<int> copy(vector);
    CHECK(copy == vector);
    copy[1] = 99;
    CHECK(vector[1] == 20);
    CHECK(copy != vector);

    ftl::vector<int> assigned;
    CHECK(assigned.push_back(7));
    assigned = vector;
    CHECK(assigned == vector);
    assigned = static_cast<ftl::vector<int>&>(assigned);
    CHECK(assigned.size() == 4);

    ftl::vector<int> moved(std::move(copy));
    CHECK(copy.empty());
    CHECK(copy.data() == nullptr);
    CHECK(moved.size() == 4 && moved[1] == 99);

    ftl::vector<int> moveAssigned;
    CHECK(moveAssigned.push_back(1));
    moveAssigned = std::move(moved);
    CHECK(moved.empty());
    CHECK(moveAssigned.size() == 4 && moveAssigned[1] == 99);

    ftl::vector<int> seq;
    for (int i = 1; i <= 5; ++i) {
        CHECK(seq.push_back(i));
    }
    CHECK(seq.insert(0, 0));
    CHECK(seq.insert(3, 99));
    CHECK(seq.insert(seq.size(), 6));
    CHECK(!seq.insert(seq.size() + 1, 1));
    CHECK(seq.size() == 8);
    const int expected[] = {0, 1, 2, 99, 3, 4, 5, 6};
    for (size_t i = 0; i < seq.size(); ++i) {
        CHECK(seq[i] == expected[i]);
    }
    CHECK(seq.erase(3));
    CHECK(!seq.erase(100));
    CHECK(!seq.erase(seq.size()));
    CHECK(seq.size() == 7);
    const int erasedExpected[] = {0, 1, 2, 3, 4, 5, 6};
    for (size_t i = 0; i < seq.size(); ++i) {
        CHECK(seq[i] == erasedExpected[i]);
    }

    ftl::vector<int> resized;
    CHECK(resized.resize(5));
    CHECK(resized.size() == 5);
    for (size_t i = 0; i < resized.size(); ++i) {
        CHECK(resized[i] == 0);
    }
    CHECK(resized.resize(3));
    CHECK(resized.size() == 3);
    CHECK(resized.resize(5, 7));
    CHECK(resized.size() == 5 && resized[3] == 7 && resized[4] == 7);
    CHECK(resized.resize(0));
    CHECK(resized.empty());

    ftl::vector<int> first;
    ftl::vector<int> second;
    CHECK(first.push_back(1));
    CHECK(second.push_back(2));
    CHECK(second.push_back(3));
    first.swap(second);
    CHECK(first.size() == 2 && first[1] == 3);
    CHECK(second.size() == 1 && second[0] == 1);
    first.swap(first);
    CHECK(first.size() == 2);

    ftl::vector<int> initialCap(static_cast<size_t>(10));
    CHECK(initialCap.capacity() >= 10);
    CHECK(initialCap.empty());

    // Self-aliasing insert/emplace with forced growth.
    ftl::vector<int> alias;
    CHECK(alias.push_back(1));
    CHECK(alias.push_back(2));
    CHECK(alias.push_back(3));
    CHECK(alias.emplace_back(alias[0]));
    CHECK(alias.size() == 4 && alias[3] == 1);
    CHECK(alias.push_back(alias[1]));
    CHECK(alias.size() == 5 && alias[4] == 2);
    CHECK(alias.insert(0, alias[0]));
    CHECK(alias.size() == 6);
    const int aliasExpected[] = {1, 1, 2, 3, 1, 2};
    for (size_t i = 0; i < alias.size(); ++i) {
        CHECK(alias[i] == aliasExpected[i]);
    }
    CHECK(alias.insert(3, alias[5]));
    CHECK(alias.size() == 7);
    CHECK(alias[3] == 2 && alias[4] == 3);
    CHECK(alias.resize(9, alias[0]));
    CHECK(alias.size() == 9 && alias[8] == 1);
    CHECK(alias.insert(alias.size(), 55));
    CHECK(alias.back() == 55);

    ftl::vector<int> overflow;
    CHECK(overflow.push_back(1));
    CHECK(!overflow.reserve(ftl::kInvalidIndex));
    CHECK(overflow.size() == 1 && overflow[0] == 1);
    CHECK(!overflow.reserve(ftl::kInvalidIndex / sizeof(int) + 1));
    CHECK(overflow.size() == 1);
    ftl::vector<int> freshOverflow;
    CHECK(!freshOverflow.reserve(ftl::kInvalidIndex / sizeof(int) + 1));
    CHECK(freshOverflow.empty());
    CHECK(freshOverflow.data() == nullptr);

    CHECK(Tracked::live == 0);
    {
        ftl::vector<Tracked> tracked;
        CHECK(tracked.push_back(Tracked(1)));
        CHECK(tracked.emplace_back(2));
        Tracked local(3);
        CHECK(tracked.push_back(local));
        CHECK(tracked.size() == 3);
        CHECK(Tracked::live == static_cast<int>(tracked.size()) + 1);
        CHECK(tracked.reserve(64));
        CHECK(tracked.size() == 3);
        CHECK(tracked[0].value == 1 && tracked[1].value == 2 &&
              tracked[2].value == 3);
        CHECK(Tracked::live == static_cast<int>(tracked.size()) + 1);
        CHECK(tracked.insert(1, Tracked(9)));
        CHECK(tracked.size() == 4);
        CHECK(tracked[1].value == 9 && tracked[2].value == 2);
        CHECK(Tracked::live == static_cast<int>(tracked.size()) + 1);
        CHECK(tracked.erase(2));
        CHECK(tracked.size() == 3);
        CHECK(Tracked::live == static_cast<int>(tracked.size()) + 1);
        ftl::vector<Tracked> trackedCopy(tracked);
        CHECK(trackedCopy.size() == 3);
        CHECK(Tracked::live ==
              static_cast<int>(tracked.size() + trackedCopy.size()) + 1);
        trackedCopy.clear();
        CHECK(trackedCopy.empty());
        CHECK(Tracked::live == static_cast<int>(tracked.size()) + 1);
        CHECK(tracked.pop_back());
        CHECK(Tracked::live == static_cast<int>(tracked.size()) + 1);
    }
    CHECK(Tracked::live == 0);
    CHECK(Tracked::destroyed == Tracked::constructed);

    ftl::vector<OverAligned> over;
    for (uint64_t i = 0; i < 17; ++i) {
        CHECK(over.emplace_back(i));
    }
    CHECK(over.size() == 17);
    CHECK(AddressOf(over.data()) % 64 == 0);
    for (size_t i = 0; i < over.size(); ++i) {
        const OverAligned* item = over.at(i);
        CHECK(item != nullptr);
        CHECK(AddressOf(item) % 64 == 0);
        CHECK(item->value == i);
    }
    ftl::vector<OverAligned> overCopy(over);
    CHECK(overCopy.size() == 17);
    CHECK(AddressOf(overCopy.at(16)) % 64 == 0);
    CHECK(overCopy[16].value == 16);

    ftl::vector<ftl::string> strings;
    CHECK(strings.push_back(ftl::string("a")));
    CHECK(strings.push_back(ftl::string("b")));
    CHECK(strings.emplace_back("c"));
    CHECK(strings.insert(1, ftl::string("0123456789abcdef")));
    CHECK(strings.size() == 4);
    CHECK(strings[0] == "a");
    CHECK(strings[1] == "0123456789abcdef");
    CHECK(strings[2] == "b" && strings[3] == "c");
    CHECK(strings.insert(0, strings[1]));
    CHECK(strings[0] == "0123456789abcdef" && strings[1] == "a");

    struct MoveOnly {
        int value;
        explicit MoveOnly(int v = 0) noexcept : value(v) {}
        MoveOnly(const MoveOnly&) = delete;
        MoveOnly& operator=(const MoveOnly&) = delete;
        MoveOnly(MoveOnly&& other) noexcept : value(other.value) {
            other.value = -1;
        }
        MoveOnly& operator=(MoveOnly&& other) noexcept {
            if (this != &other) {
                value = other.value;
                other.value = -1;
            }
            return *this;
        }
    };
    ftl::vector<MoveOnly> moveOnly;
    CHECK(moveOnly.emplace_back(1));
    CHECK(moveOnly.emplace_back(2));
    CHECK(moveOnly.emplace_back(3));
    CHECK(moveOnly.insert(1, MoveOnly(9)));
    CHECK(moveOnly.size() == 4);
    CHECK(moveOnly[0].value == 1 && moveOnly[1].value == 9 &&
          moveOnly[2].value == 2 && moveOnly[3].value == 3);
    CHECK(moveOnly.erase(2));
    CHECK(moveOnly.size() == 3 && moveOnly[2].value == 3);

    {
        static_assert(ftl::IsTriviallyCopyableV<TrivialPair>,
                      "TrivialPair must be trivially copyable");
        static_assert(ftl::IsTriviallyCopyableV<ConstMemberTrivial>,
                      "ConstMemberTrivial must be trivially copyable");
        static_assert(ftl::IsTriviallyCopyableV<OverAlignedTrivial>,
                      "OverAlignedTrivial must be trivially copyable");

        ftl::vector<TrivialPair> pairs;
        CHECK(pairs.push_back(TrivialPair{1, 10}));
        CHECK(pairs.push_back(TrivialPair{2, 20}));
        CHECK(pairs.push_back(TrivialPair{3, 30}));
        CHECK(pairs.push_back(TrivialPair{4, 40}));
        CHECK(pairs.size() == 4);
        CHECK(pairs[0].a == 1 && pairs[0].b == 10);
        CHECK(pairs[3].a == 4 && pairs[3].b == 40);
        CHECK(pairs.pop_back());
        CHECK(pairs.size() == 3);
        CHECK(pairs[2].a == 3 && pairs[2].b == 30);
        CHECK(pairs.push_back(TrivialPair{4, 40}));
        CHECK(pairs.insert(1, TrivialPair{9, 90}));
        CHECK(pairs.size() == 5);
        CHECK(pairs[0].a == 1 && pairs[1].a == 9 && pairs[2].a == 2 &&
              pairs[3].a == 3 && pairs[4].a == 4);
        CHECK(pairs.erase(2));
        CHECK(pairs.size() == 4);
        CHECK(pairs[0].a == 1 && pairs[1].a == 9 && pairs[2].a == 3 &&
              pairs[3].a == 4);
        CHECK(pairs.insert(pairs.size(), TrivialPair{5, 50}));
        CHECK(pairs.size() == 5 && pairs[4].a == 5 && pairs[4].b == 50);
        CHECK(pairs.reserve(32));
        CHECK(pairs.size() == 5 && pairs[0].a == 1 && pairs[4].b == 50);
        CHECK(pairs.erase(0));
        CHECK(pairs.size() == 4 && pairs[0].a == 9 && pairs[3].b == 50);

        ftl::vector<TrivialPair> pairsCopy(pairs);
        CHECK(pairsCopy.size() == pairs.size());
        for (size_t i = 0; i < pairs.size(); ++i) {
            CHECK(pairsCopy[i].a == pairs[i].a &&
                  pairsCopy[i].b == pairs[i].b);
        }
        pairsCopy[0].a = 100;
        CHECK(pairs[0].a == 9);

        ftl::vector<TrivialPair> pairsAssigned;
        CHECK(pairsAssigned.push_back(TrivialPair{7, 70}));
        pairsAssigned = pairs;
        CHECK(pairsAssigned.size() == pairs.size());
        for (size_t i = 0; i < pairs.size(); ++i) {
            CHECK(pairsAssigned[i].a == pairs[i].a &&
                  pairsAssigned[i].b == pairs[i].b);
        }
        pairsAssigned.clear();
        CHECK(pairsAssigned.empty());
        CHECK(pairsAssigned.push_back(TrivialPair{8, 80}));
        CHECK(pairsAssigned.size() == 1 && pairsAssigned[0].a == 8 &&
              pairsAssigned[0].b == 80);

        ftl::vector<TrivialPair> aliasPairs;
        CHECK(aliasPairs.reserve(4));
        CHECK(aliasPairs.push_back(TrivialPair{1, 10}));
        CHECK(aliasPairs.push_back(TrivialPair{2, 20}));
        CHECK(aliasPairs.push_back(TrivialPair{3, 30}));
        CHECK(aliasPairs.push_back(TrivialPair{4, 40}));
        CHECK(aliasPairs.size() == aliasPairs.capacity());
        CHECK(aliasPairs.push_back(aliasPairs[0]));
        CHECK(aliasPairs.size() == 5);
        CHECK(aliasPairs[0].a == 1 && aliasPairs[4].a == 1 &&
              aliasPairs[4].b == 10);
        CHECK(aliasPairs.push_back(aliasPairs[2]));
        CHECK(aliasPairs.size() == 6 && aliasPairs[5].a == 3 &&
              aliasPairs[5].b == 30);
        CHECK(aliasPairs.insert(1, aliasPairs[4]));
        CHECK(aliasPairs.size() == 7 && aliasPairs[1].a == 1 &&
              aliasPairs[2].a == 2);

        ftl::vector<TrivialPair> insertAlias;
        CHECK(insertAlias.reserve(4));
        CHECK(insertAlias.push_back(TrivialPair{1, 10}));
        CHECK(insertAlias.push_back(TrivialPair{2, 20}));
        CHECK(insertAlias.push_back(TrivialPair{3, 30}));
        CHECK(insertAlias.push_back(TrivialPair{4, 40}));
        CHECK(insertAlias.size() == insertAlias.capacity());
        CHECK(insertAlias.insert(1, insertAlias[0]));
        CHECK(insertAlias.size() == 5);
        const int insertAliasExpected[] = {1, 1, 2, 3, 4};
        for (size_t i = 0; i < insertAlias.size(); ++i) {
            CHECK(insertAlias[i].a == insertAliasExpected[i]);
            CHECK(insertAlias[i].b == insertAliasExpected[i] * 10);
        }
        CHECK(insertAlias.insert(insertAlias.size(), insertAlias[1]));
        CHECK(insertAlias.size() == 6 && insertAlias[5].a == 1);

        ftl::vector<ConstMemberTrivial> constants;
        CHECK(constants.push_back(ConstMemberTrivial(1)));
        CHECK(constants.push_back(ConstMemberTrivial(2)));
        CHECK(constants.push_back(ConstMemberTrivial(3)));
        CHECK(constants.push_back(ConstMemberTrivial(4)));
        CHECK(constants.pop_back());
        CHECK(constants.size() == 3 && constants[2].v == 3);
        CHECK(constants.push_back(ConstMemberTrivial(4)));
        CHECK(constants.insert(1, ConstMemberTrivial(9)));
        CHECK(constants.size() == 5);
        CHECK(constants[0].v == 1 && constants[1].v == 9 &&
              constants[2].v == 2 && constants[3].v == 3 &&
              constants[4].v == 4);
        CHECK(constants.erase(2));
        CHECK(constants.size() == 4);
        CHECK(constants[0].v == 1 && constants[1].v == 9 &&
              constants[2].v == 3 && constants[3].v == 4);
        CHECK(constants.reserve(16));
        CHECK(constants.size() == 4 && constants[3].v == 4);
        ftl::vector<ConstMemberTrivial> constantsCopy(constants);
        CHECK(constantsCopy.size() == 4);
        for (size_t i = 0; i < constants.size(); ++i) {
            CHECK(constantsCopy[i].v == constants[i].v);
        }
        ftl::vector<ConstMemberTrivial> constantsAssigned;
        CHECK(constantsAssigned.push_back(ConstMemberTrivial(7)));
        constantsAssigned = constants;
        CHECK(constantsAssigned.size() == 4);
        for (size_t i = 0; i < constants.size(); ++i) {
            CHECK(constantsAssigned[i].v == constants[i].v);
        }
        constantsAssigned.clear();
        CHECK(constantsAssigned.empty());
        CHECK(constantsAssigned.push_back(ConstMemberTrivial(5)));
        CHECK(constantsAssigned.size() == 1 && constantsAssigned[0].v == 5);

        ftl::vector<ConstMemberTrivial> constAlias;
        CHECK(constAlias.reserve(4));
        CHECK(constAlias.push_back(ConstMemberTrivial(1)));
        CHECK(constAlias.push_back(ConstMemberTrivial(2)));
        CHECK(constAlias.push_back(ConstMemberTrivial(3)));
        CHECK(constAlias.push_back(ConstMemberTrivial(4)));
        CHECK(constAlias.size() == constAlias.capacity());
        CHECK(constAlias.push_back(constAlias[0]));
        CHECK(constAlias.size() == 5 && constAlias[4].v == 1);
        CHECK(constAlias.insert(1, constAlias[0]));
        CHECK(constAlias.size() == 6);
        CHECK(constAlias[0].v == 1 && constAlias[1].v == 1 &&
              constAlias[2].v == 2 && constAlias[3].v == 3 &&
              constAlias[4].v == 4 && constAlias[5].v == 1);

        ftl::vector<ConstMemberTrivial> constInsertAlias;
        CHECK(constInsertAlias.reserve(4));
        CHECK(constInsertAlias.push_back(ConstMemberTrivial(1)));
        CHECK(constInsertAlias.push_back(ConstMemberTrivial(2)));
        CHECK(constInsertAlias.push_back(ConstMemberTrivial(3)));
        CHECK(constInsertAlias.push_back(ConstMemberTrivial(4)));
        CHECK(constInsertAlias.size() == constInsertAlias.capacity());
        CHECK(constInsertAlias.insert(2, constInsertAlias[0]));
        CHECK(constInsertAlias.size() == 5);
        const int constExpected[] = {1, 2, 1, 3, 4};
        for (size_t i = 0; i < constInsertAlias.size(); ++i) {
            CHECK(constInsertAlias[i].v == constExpected[i]);
        }

        ftl::vector<OverAlignedTrivial> overTrivial;
        CHECK(overTrivial.push_back(OverAlignedTrivial{1}));
        CHECK(overTrivial.push_back(OverAlignedTrivial{2}));
        CHECK(overTrivial.push_back(OverAlignedTrivial{3}));
        CHECK(overTrivial.push_back(OverAlignedTrivial{4}));
        CHECK(overTrivial.size() == 4);
        CHECK(AddressOf(overTrivial.data()) % 64 == 0);
        for (size_t i = 0; i < overTrivial.size(); ++i) {
            CHECK(AddressOf(&overTrivial[i]) % 64 == 0);
            CHECK(overTrivial[i].x == static_cast<int>(i) + 1);
        }
        CHECK(overTrivial.insert(2, OverAlignedTrivial{9}));
        CHECK(overTrivial.size() == 5);
        CHECK(AddressOf(overTrivial.data()) % 64 == 0);
        const int overExpected[] = {1, 2, 9, 3, 4};
        for (size_t i = 0; i < overTrivial.size(); ++i) {
            CHECK(AddressOf(&overTrivial[i]) % 64 == 0);
            CHECK(overTrivial[i].x == overExpected[i]);
        }
        CHECK(overTrivial.insert(0, overTrivial[2]));
        CHECK(overTrivial.size() == 6);
        const int overAliasExpected[] = {9, 1, 2, 9, 3, 4};
        for (size_t i = 0; i < overTrivial.size(); ++i) {
            CHECK(AddressOf(&overTrivial[i]) % 64 == 0);
            CHECK(overTrivial[i].x == overAliasExpected[i]);
        }
        CHECK(overTrivial.erase(3));
        CHECK(overTrivial.size() == 5);
        const int overErasedExpected[] = {9, 1, 2, 3, 4};
        for (size_t i = 0; i < overTrivial.size(); ++i) {
            CHECK(AddressOf(&overTrivial[i]) % 64 == 0);
            CHECK(overTrivial[i].x == overErasedExpected[i]);
        }
        CHECK(overTrivial.reserve(32));
        CHECK(overTrivial.size() == 5);
        CHECK(AddressOf(overTrivial.data()) % 64 == 0);
        for (size_t i = 0; i < overTrivial.size(); ++i) {
            CHECK(AddressOf(&overTrivial[i]) % 64 == 0);
            CHECK(overTrivial[i].x == overErasedExpected[i]);
        }
        ftl::vector<OverAlignedTrivial> overTrivialCopy(overTrivial);
        CHECK(overTrivialCopy.size() == overTrivial.size());
        CHECK(AddressOf(overTrivialCopy.data()) % 64 == 0);
        for (size_t i = 0; i < overTrivialCopy.size(); ++i) {
            CHECK(AddressOf(&overTrivialCopy[i]) % 64 == 0);
            CHECK(overTrivialCopy[i].x == overErasedExpected[i]);
        }
        ftl::vector<OverAlignedTrivial> overAssigned;
        CHECK(overAssigned.push_back(OverAlignedTrivial{8}));
        overAssigned = overTrivial;
        CHECK(overAssigned.size() == overTrivial.size());
        CHECK(AddressOf(overAssigned.data()) % 64 == 0);
        for (size_t i = 0; i < overAssigned.size(); ++i) {
            CHECK(AddressOf(&overAssigned[i]) % 64 == 0);
            CHECK(overAssigned[i].x == overErasedExpected[i]);
        }
        overAssigned.clear();
        CHECK(overAssigned.empty());
        CHECK(overAssigned.push_back(OverAlignedTrivial{6}));
        CHECK(AddressOf(overAssigned.data()) % 64 == 0);
        CHECK(AddressOf(&overAssigned[0]) % 64 == 0);
        CHECK(overAssigned[0].x == 6);
    }
}

void TestDeque() {
    ftl::deque<int> deque;
    CHECK(deque.empty());
    CHECK(deque.size() == 0);
    CHECK(deque.capacity() == 0);
    CHECK(deque.at(0) == nullptr);
    CHECK(!deque.pop_back());
    CHECK(!deque.pop_front());

    CHECK(deque.push_back(2));
    CHECK(deque.push_front(1));
    CHECK(deque.push_back(3));
    CHECK(deque.push_front(0));
    CHECK(deque.size() == 4);
    for (int i = 0; i < 4; ++i) {
        CHECK(deque[static_cast<size_t>(i)] == i);
    }
    CHECK(deque.front() == 0 && deque.back() == 3);
    for (int i = 4; i < 20; ++i) {
        CHECK(deque.push_back(i));
    }
    CHECK(deque.size() == 20);
    for (int i = 0; i < 20; ++i) {
        CHECK(deque[static_cast<size_t>(i)] == i);
    }
    for (int i = 0; i < 10; ++i) {
        CHECK(deque.pop_front());
    }
    for (int i = 10; i < 20; ++i) {
        CHECK(deque[static_cast<size_t>(i - 10)] == i);
    }
    CHECK(deque.size() == 10);
    CHECK(deque.pop_back());
    CHECK(deque.size() == 9);
    const ftl::deque<int>& constDeque = deque;
    CHECK(constDeque.front() == 10 && constDeque.back() == 18);
    CHECK(constDeque.at(9) == nullptr);

    ftl::deque<int> wrap;
    CHECK(wrap.reserve(4));
    CHECK(wrap.capacity() >= 4);
    for (int i = 0; i < 6; ++i) {
        CHECK(wrap.push_back(i));
    }
    for (int i = 0; i < 5; ++i) {
        CHECK(wrap.pop_front());
    }
    for (int i = 6; i < 12; ++i) {
        CHECK(wrap.push_back(i));
    }
    CHECK(wrap.size() == 7);
    for (int i = 0; i < 7; ++i) {
        CHECK(wrap[static_cast<size_t>(i)] == 5 + i);
    }
    CHECK(wrap.at(7) == nullptr);
    CHECK(wrap.front() == 5 && wrap.back() == 11);
    CHECK(wrap.push_front(4));
    CHECK(wrap.front() == 4 && wrap.size() == 8);
    CHECK(wrap.push_front(3));
    CHECK(wrap.size() == 9 && wrap.front() == 3);
    CHECK(wrap[0] == 3 && wrap[1] == 4 && wrap[2] == 5);
    CHECK(wrap.emplace_back(12));
    CHECK(wrap.back() == 12);

    ftl::deque<int> copy(wrap);
    CHECK(copy.size() == wrap.size());
    for (size_t i = 0; i < wrap.size(); ++i) {
        CHECK(copy[i] == wrap[i]);
    }
    CHECK(wrap.pop_back());
    CHECK(wrap.pop_front());
    CHECK(copy.size() == 10);
    CHECK(copy[0] == 3 && copy[9] == 12);

    ftl::deque<int> assigned;
    assigned = copy;
    CHECK(assigned.size() == copy.size());
    CHECK(assigned[3] == copy[3]);
    assigned = static_cast<ftl::deque<int>&>(assigned);
    CHECK(assigned.size() == copy.size());
    ftl::deque<int> moved(std::move(copy));
    CHECK(copy.empty());
    CHECK(copy.capacity() == 0);
    CHECK(moved.size() == 10 && moved[0] == 3);
    assigned = std::move(moved);
    CHECK(moved.empty());
    CHECK(assigned.size() == 10 && assigned[9] == 12);
    assigned.clear();
    CHECK(assigned.empty());
    CHECK(!assigned.reserve(ftl::kInvalidIndex));
    CHECK(assigned.capacity() >= 8);

    ftl::deque<int> swapA;
    ftl::deque<int> swapB;
    CHECK(swapA.push_back(1));
    CHECK(swapB.push_back(2));
    CHECK(swapB.push_back(3));
    swapA.swap(swapB);
    CHECK(swapA.size() == 2 && swapA[1] == 3);
    CHECK(swapB.size() == 1 && swapB[0] == 1);
    swapA.swap(swapA);
    CHECK(swapA.size() == 2);

    ftl::deque<int> alias;
    for (int i = 0; i < 8; ++i) {
        CHECK(alias.push_back(i));
    }
    CHECK(alias.capacity() == 8);
    CHECK(alias.emplace_back(alias[0]));
    CHECK(alias.size() == 9 && alias[8] == 0);
    CHECK(alias.push_back(alias[1]));
    CHECK(alias.size() == 10 && alias[9] == 1);
    CHECK(alias.push_back(alias.front()));
    CHECK(alias.push_front(alias.back()));
    CHECK(alias.size() == 12);
    CHECK(alias.front() == 0);
    CHECK(alias[0] == 0 && alias[1] == 0 && alias[2] == 1);
    CHECK(alias.back() == 0);

    CHECK(Tracked::live == 0);
    {
        ftl::deque<Tracked> tracked;
        CHECK(tracked.push_back(Tracked(1)));
        CHECK(tracked.push_front(Tracked(2)));
        CHECK(tracked.push_back(Tracked(3)));
        CHECK(Tracked::live == 3);
        CHECK(tracked[0].value == 2);
        CHECK(tracked[1].value == 1);
        CHECK(tracked[2].value == 3);
        ftl::deque<Tracked> trackedCopy(tracked);
        CHECK(Tracked::live == 6);
        trackedCopy.clear();
        CHECK(Tracked::live == 3);
        CHECK(tracked.pop_front());
        CHECK(Tracked::live == 2);
        CHECK(tracked.emplace_back(tracked[0]));
        CHECK(Tracked::live == 3);
        CHECK(tracked.back().value == 1);
        CHECK(tracked.front().value == 1);
    }
    CHECK(Tracked::live == 0);

    ftl::deque<OverAligned> over;
    CHECK(over.push_back(OverAligned(1)));
    CHECK(over.push_front(OverAligned(2)));
    CHECK(AddressOf(over.at(0)) % 64 == 0);
    CHECK(AddressOf(over.at(1)) % 64 == 0);
    CHECK(over[0].value == 2 && over[1].value == 1);
}

void TestList() {
    CHECK(Tracked::live == 0);
    {
        ftl::list<Tracked> list;
        CHECK(list.empty());
        CHECK(list.size() == 0);
        CHECK(list.begin() == list.end());
        CHECK(!list.pop_back());
        CHECK(!list.pop_front());

        CHECK(list.push_back(Tracked(2)));
        CHECK(list.push_front(Tracked(1)));
        CHECK(list.push_back(Tracked(3)));
        CHECK(Tracked::live == 3);
        CHECK(list.size() == 3);
        CHECK(list.front().value == 1);
        CHECK(list.back().value == 3);

        int expected = 1;
        for (ftl::list<Tracked>::Iterator it = list.begin(); it != list.end();
             ++it) {
            CHECK(it->value == expected);
            ++expected;
        }
        CHECK(expected == 4);

        ftl::list<Tracked>::Iterator it = list.begin();
        ++it;
        it = list.erase(it);
        CHECK(it != list.end());
        CHECK(it->value == 3);
        CHECK(list.size() == 2);
        CHECK(Tracked::live == 2);
        CHECK(list.front().value == 1);
        CHECK(list.back().value == 3);

        it = list.erase(list.begin());
        CHECK(it != list.end());
        CHECK(it->value == 3);
        CHECK(list.size() == 1);
        CHECK(Tracked::live == 1);

        it = list.erase(list.begin());
        CHECK(it == list.end());
        CHECK(list.empty());
        CHECK(Tracked::live == 0);
        CHECK(list.erase(list.end()) == list.end());

        ftl::list<Tracked> original;
        CHECK(original.push_back(Tracked(7)));
        CHECK(original.push_back(Tracked(8)));
        CHECK(original.emplace_back(9));
        CHECK(original.emplace_front(6));
        CHECK(Tracked::live == 4);
        CHECK(original.size() == 4);
        CHECK(original.front().value == 6 && original.back().value == 9);

        ftl::list<Tracked> copy(original);
        CHECK(copy.size() == 4);
        CHECK(Tracked::live == 8);
        int sum = 0;
        for (const Tracked& item : copy) {
            sum += item.value;
        }
        CHECK(sum == 30);
        CHECK(copy.pop_back());
        CHECK(copy.size() == 3);
        CHECK(Tracked::live == 7);
        CHECK(copy.pop_front());
        CHECK(copy.size() == 2);
        CHECK(Tracked::live == 6);

        ftl::list<Tracked> assigned;
        assigned = original;
        CHECK(assigned.size() == 4);
        CHECK(Tracked::live == 10);
        assigned = static_cast<ftl::list<Tracked>&>(assigned);
        CHECK(assigned.size() == 4);

        ftl::list<Tracked> moved(std::move(original));
        CHECK(original.empty());
        CHECK(original.begin() == original.end());
        CHECK(moved.size() == 4);
        CHECK(Tracked::live == 10);

        assigned = std::move(moved);
        CHECK(moved.empty());
        CHECK(assigned.size() == 4);
        CHECK(Tracked::live == 6);

        ftl::list<Tracked> other;
        CHECK(other.push_back(Tracked(99)));
        assigned.swap(other);
        CHECK(assigned.size() == 1 && assigned.front().value == 99);
        CHECK(other.size() == 4 && other.front().value == 6);
        assigned.swap(assigned);
        CHECK(assigned.size() == 1);

        const ftl::list<Tracked>& constList = other;
        CHECK(constList.front().value == 6);
        CHECK(constList.back().value == 9);
        ftl::list<Tracked>::ConstIterator constIt = constList.begin();
        CHECK(constIt->value == 6);
        ++constIt;
        CHECK(constIt->value == 7);

        assigned.clear();
        other.clear();
        CHECK(assigned.empty() && other.empty());
        CHECK(Tracked::live == 2);
        CHECK(copy.size() == 2);
        copy.clear();
        CHECK(Tracked::live == 0);
    }
    CHECK(Tracked::live == 0);

    ftl::list<int> many;
    for (int i = 0; i < 1000; ++i) {
        CHECK(many.push_back(i));
    }
    CHECK(many.size() == 1000);
    ftl::list<int>::Iterator walk = many.begin();
    for (int i = 0; i < 500; ++i) {
        ++walk;
    }
    for (int i = 500; i < 1000; ++i) {
        CHECK(walk != many.end());
        CHECK(*walk == i);
        walk = many.erase(walk);
    }
    CHECK(walk == many.end());
    CHECK(many.size() == 500);
    int expectedMany = 0;
    for (int item : many) {
        CHECK(item == expectedMany);
        ++expectedMany;
    }
    CHECK(expectedMany == 500);

    ftl::list<OverAligned> over;
    CHECK(over.push_back(OverAligned(5)));
    CHECK(AddressOf(&over.front()) % 64 == 0);
}

void TestHashMap() {
    ftl::hashMap<int, int> map;
    CHECK(map.empty());
    CHECK(map.size() == 0);
    CHECK(map.capacity() == 0);
    CHECK(map.begin() == map.end());
    CHECK(map.find(1) == nullptr);
    CHECK(!map.contains(1));
    CHECK(!map.erase(1));

    CHECK(map.insert(1, 10));
    CHECK(map.insert(2, 20));
    CHECK(map.insert(1, 11));
    CHECK(map.size() == 2);
    CHECK(map.find(1) != nullptr && *map.find(1) == 11);
    CHECK(map.find_entry(1) != nullptr &&
          map.find_entry(1)->key == 1 &&
          map.find_entry(1)->value == 11);
    CHECK(map.contains(2));
    CHECK(!map.try_insert(1, 99));
    CHECK(*map.find(1) == 11);
    CHECK(map.try_insert(3, 30));
    CHECK(map.size() == 3);
    int key = 4;
    int value = 40;
    CHECK(map.insert(key, value));
    CHECK(map.try_insert(6, 60));
    CHECK(map[5] == 0);
    map[5] += 7;
    CHECK(*map.find(5) == 7);
    map[4] = 41;
    CHECK(*map.find(4) == 41);
    CHECK(map.size() == 6);

    for (ftl::hashMap<int, int>::Iterator it = map.begin(); it != map.end();
         ++it) {
        it->value += 1;
    }
    CHECK(*map.find(1) == 12);
    CHECK(*map.find(5) == 8);
    int sum = 0;
    for (const auto& entry : map) {
        sum += entry.value;
    }
    CHECK(sum == 175);

    CHECK(map.erase(3));
    CHECK(!map.erase(3));
    CHECK(map.find(3) == nullptr);
    CHECK(map.size() == 5);

    const int count = 512;
    for (int i = 0; i < count; ++i) {
        CHECK(map.insert(i, i * 3));
    }
    CHECK(map.size() == static_cast<size_t>(count));
    CHECK(map.capacity() >= map.size());
    for (int i = 0; i < count; ++i) {
        const int* found = map.find(i);
        CHECK(found != nullptr && *found == i * 3);
    }
    for (int i = 0; i < count; i += 2) {
        CHECK(map.erase(i));
    }
    CHECK(map.size() == static_cast<size_t>(count / 2));
    for (int i = 0; i < count; ++i) {
        if ((i & 1) == 0) {
            CHECK(map.find(i) == nullptr);
        } else {
            const int* found = map.find(i);
            CHECK(found != nullptr && *found == i * 3);
        }
    }
    CHECK(map.rehash(0));
    CHECK(map.rehash(1024));
    CHECK(!map.rehash(ftl::kInvalidIndex));
    CHECK(map.reserve(2048));
    CHECK(map.capacity() >= 2048);
    CHECK(map.rehash(map.capacity()));
    for (int i = 1; i < count; i += 2) {
        const int* found = map.find(i);
        CHECK(found != nullptr && *found == i * 3);
    }

    ftl::hashMap<int, int> copy(map);
    CHECK(copy.size() == map.size());
    CHECK(copy == map);
    CHECK(copy.insert(9999, 1));
    CHECK(copy != map);
    CHECK(copy.erase(9999));
    ftl::hashMap<int, int> moved(std::move(copy));
    CHECK(copy.empty());
    CHECK(copy.capacity() == 0);
    CHECK(moved == map);

    ftl::hashMap<int, int> assigned;
    CHECK(assigned.insert(1, 2));
    assigned = map;
    CHECK(assigned == map);
    assigned = static_cast<ftl::hashMap<int, int>&>(assigned);
    CHECK(assigned == map);
    ftl::hashMap<int, int> moveAssigned;
    moveAssigned = std::move(moved);
    CHECK(moved.empty());
    CHECK(moveAssigned == map);

    ftl::hashMap<int, int> swapped;
    CHECK(swapped.insert(42, 43));
    swapped.swap(map);
    CHECK(map.find(42) != nullptr && map.size() == 1);
    CHECK(swapped.find(42) == nullptr);
    CHECK(swapped.size() == static_cast<size_t>(count / 2));
    swapped.swap(swapped);
    CHECK(swapped.size() == static_cast<size_t>(count / 2));

    const ftl::hashMap<int, int>& constMap = swapped;
    CHECK(constMap.find(1) != nullptr && *constMap.find(1) == 3);
    CHECK(constMap.find_entry(1) != nullptr && constMap.find_entry(1)->key == 1);
    CHECK(constMap.contains(1));
    ftl::hashMap<int, int>::ConstIterator constIt = constMap.begin();
    CHECK(constIt != constMap.end());
    CHECK((*constIt).key % 2 == 1);

    ftl::hashMap<int, int> bounded;
    CHECK(bounded.insert(1, 1));
    CHECK(!bounded.reserve(ftl::kInvalidIndex));
    CHECK(!bounded.rehash(ftl::kInvalidIndex));
    CHECK(bounded.size() == 1 && *bounded.find(1) == 1);
    CHECK(bounded.rehash(64));

    ftl::hashMap<int, int> cleared;
    CHECK(cleared.insert(1, 1));
    CHECK(cleared.insert(2, 2));
    cleared.clear();
    CHECK(cleared.empty());
    CHECK(cleared.find(1) == nullptr);
    CHECK(cleared.insert(3, 3));
    CHECK(cleared.size() == 1 && *cleared.find(3) == 3);

    ftl::hashMap<CollideKey, int> collisions;
    for (int i = 1; i <= 100; ++i) {
        CHECK(collisions.insert(CollideKey(i), i * 10));
    }
    CHECK(collisions.size() == 100);
    for (int i = 1; i <= 100; ++i) {
        const int* found = collisions.find(CollideKey(i));
        CHECK(found != nullptr && *found == i * 10);
    }
    CHECK(collisions.erase(CollideKey(20)));
    CHECK(!collisions.erase(CollideKey(20)));
    CHECK(collisions.find(CollideKey(20)) == nullptr);
    CHECK(collisions.find(CollideKey(40)) != nullptr);
    for (int i = 1; i <= 100; i += 2) {
        collisions.erase(CollideKey(i));
    }
    CHECK(collisions.erase(CollideKey(50)));
    CHECK(collisions.insert(CollideKey(50), 500));
    CHECK(collisions.find(CollideKey(50)) != nullptr);
    CHECK(collisions.rehash(256));
    CHECK(collisions.find(CollideKey(50)) != nullptr &&
          *collisions.find(CollideKey(50)) == 500);
    for (int i = 1; i <= 100; ++i) {
        const int* found = collisions.find(CollideKey(i));
        if (i % 2 == 0 && i != 20) {
            CHECK(found != nullptr);
            if (i == 50) {
                CHECK(*found == 500);
            }
        } else {
            CHECK(found == nullptr);
        }
    }

    ftl::hashMap<ftl::string, int> words;
    CHECK(words.insert("alpha", 1));
    CHECK(words.insert(ftl::string("beta"), 2));
    CHECK(words.contains("alpha"));
    CHECK(words.find("beta") != nullptr && *words.find("beta") == 2);
    words[ftl::string("gamma")] = 3;
    words["delta"] = 4;
    CHECK(*words.find("gamma") == 3);
    CHECK(*words.find("delta") == 4);
    CHECK(words.size() == 4);
    int wordSum = 0;
    for (const auto& entry : words) {
        wordSum += entry.value;
    }
    CHECK(wordSum == 10);
    CHECK(words.erase("beta"));
    CHECK(words.size() == 3);
    CHECK(words.try_insert(ftl::string("epsilon"), 5));
    CHECK(!words.try_insert("alpha", 99));

    // Aliasing keys/values that live inside the map across growth.
    ftl::hashMap<ftl::string, ftl::string> aliasMap;
    CHECK(aliasMap.insert(ftl::string("k1"), ftl::string("alias-key-heap-1234567890")));
    CHECK(aliasMap.insert(ftl::string("k2"), ftl::string("value-one-heap-1234567890")));
    CHECK(aliasMap.insert(ftl::string("k3"), ftl::string("value-two-heap-1234567890")));
    CHECK(aliasMap.insert(ftl::string("k4"), ftl::string("value-three-heap-1234567890")));
    const ftl::string& valueAlias = *aliasMap.find(ftl::string("k1"));
    CHECK(aliasMap.insert(valueAlias, ftl::string("inserted-via-value-key")));
    CHECK(aliasMap.contains("alias-key-heap-1234567890"));
    CHECK(aliasMap.size() == 5);
    const ftl::string& sourceValue = *aliasMap.find(ftl::string("k2"));
    CHECK(aliasMap.insert(ftl::string("k5"), sourceValue));
    CHECK(*aliasMap.find(ftl::string("k5")) == "value-one-heap-1234567890");
    const ftl::string& reloadedSource = *aliasMap.find(ftl::string("k2"));
    CHECK(aliasMap.insert(ftl::string("k2"), reloadedSource));
    CHECK(*aliasMap.find(ftl::string("k2")) == "value-one-heap-1234567890");
    const char* fillKeys[] = {"fill6", "fill7", "fill8", "fill9", "fill10"};
    for (const char* fillKey : fillKeys) {
        CHECK(aliasMap.insert(ftl::string(fillKey),
                              ftl::string("fill-value-heap-1234567890")));
    }
    CHECK(aliasMap.size() == 11);
    const ftl::string& aliasKeyPtr = *aliasMap.find(ftl::string("k3"));
    aliasMap[aliasKeyPtr] = ftl::string("assigned-through-alias");
    CHECK(aliasMap.contains("value-two-heap-1234567890"));
    CHECK(*aliasMap.find("value-two-heap-1234567890") ==
          "assigned-through-alias");
    const char* moreKeys[] = {"more1", "more2", "more3", "more4", "more5",
                              "more6", "more7", "more8", "more9", "more10"};
    for (const char* moreKey : moreKeys) {
        CHECK(aliasMap.insert(ftl::string(moreKey),
                              ftl::string("more-value-heap-1234567890")));
    }
    CHECK(aliasMap.size() == 22);
    const ftl::string& keyAlias2 = *aliasMap.find(ftl::string("k4"));
    CHECK(aliasMap.try_insert(keyAlias2, ftl::string("try-alias-value")));
    CHECK(aliasMap.contains("value-three-heap-1234567890"));
    CHECK(!aliasMap.try_insert(ftl::string("value-three-heap-1234567890"),
                               ftl::string("dup")));
    ftl::hashMap<ftl::string, ftl::string> aliasCopy(aliasMap);
    CHECK(aliasCopy == aliasMap);
    CHECK(aliasCopy.find("alias-key-heap-1234567890") != nullptr);

    ftl::hashMap<Color, int> colors;
    CHECK(colors.insert(Color::Red, 1));
    CHECK(colors.insert(Color::Green, 2));
    CHECK(colors.insert(Color::Blue, 3));
    CHECK(*colors.find(Color::Green) == 2);
    CHECK(colors.erase(Color::Red));
    CHECK(colors.size() == 2);

    int pointeeA = 1;
    int pointeeB = 2;
    ftl::hashMap<int*, int> pointers;
    CHECK(pointers.insert(&pointeeA, 10));
    CHECK(pointers.insert(&pointeeB, 20));
    CHECK(*pointers.find(&pointeeA) == 10);
    CHECK(*pointers.find(&pointeeB) == 20);

    CHECK(ftl::hash<float>{}(1.5f) == ftl::hash<float>{}(1.5f));
    CHECK(ftl::hash<int>{}(42) == ftl::hash<int>{}(42));
    CHECK(ftl::hash<const void*>{}(&pointeeA) ==
          ftl::hash<const void*>{}(&pointeeA));
    CHECK(ftl::hash<ftl::string>{}(ftl::string("same")) ==
          ftl::hash<ftl::string>{}(ftl::string("same")));
    CHECK(ftl::hash<ftl::string>{}(ftl::string("same")) !=
          ftl::hash<ftl::string>{}(ftl::string("different")));

    CHECK(MoveOnlyValue::live == 0);
    {
        ftl::hashMap<MoveOnlyKey, MoveOnlyValue> moveMap;
        CHECK(moveMap.insert(MoveOnlyKey(1), MoveOnlyValue(10)));
        CHECK(moveMap.try_insert(MoveOnlyKey(2), MoveOnlyValue(20)));
        CHECK(!moveMap.try_insert(MoveOnlyKey(2), MoveOnlyValue(21)));
        CHECK(moveMap.insert(MoveOnlyKey(1), MoveOnlyValue(11)));
        CHECK(moveMap.size() == 2);
        CHECK(MoveOnlyValue::live == 2);
        CHECK(moveMap.find(MoveOnlyKey(1)) != nullptr &&
              moveMap.find(MoveOnlyKey(1))->value == 11);
        CHECK(moveMap.find(MoveOnlyKey(2)) != nullptr &&
              moveMap.find(MoveOnlyKey(2))->value == 20);
        for (int i = 3; i <= 80; ++i) {
            CHECK(moveMap.insert(MoveOnlyKey(i), MoveOnlyValue(i * 10)));
        }
        CHECK(moveMap.size() == 80);
        CHECK(MoveOnlyValue::live == 80);
        CHECK(moveMap.rehash(256));
        CHECK(MoveOnlyValue::live == 80);
        CHECK(moveMap.erase(MoveOnlyKey(3)));
        CHECK(MoveOnlyValue::live == 79);
        ftl::hashMap<MoveOnlyKey, MoveOnlyValue> movedMap(std::move(moveMap));
        CHECK(moveMap.empty());
        CHECK(movedMap.size() == 79);
        CHECK(movedMap.find(MoveOnlyKey(80)) != nullptr &&
              movedMap.find(MoveOnlyKey(80))->value == 800);
        ftl::hashMap<MoveOnlyKey, MoveOnlyValue> swappedMap;
        swappedMap.swap(movedMap);
        CHECK(movedMap.empty());
        CHECK(swappedMap.size() == 79);
        swappedMap.clear();
        CHECK(swappedMap.empty());
    }
    CHECK(MoveOnlyValue::live == 0);

    CHECK(Tracked::live == 0);
    {
        ftl::hashMap<int, Tracked> trackedMap;
        CHECK(trackedMap.insert(1, Tracked(10)));
        CHECK(trackedMap.insert(2, Tracked(20)));
        CHECK(Tracked::live == 2);
        CHECK(trackedMap.insert(2, Tracked(21)));
        CHECK(Tracked::live == 2);
        CHECK(trackedMap.find(2) != nullptr && trackedMap.find(2)->value == 21);
        CHECK(trackedMap.erase(1));
        CHECK(Tracked::live == 1);
        trackedMap.clear();
        CHECK(trackedMap.empty());
        CHECK(Tracked::live == 0);
        CHECK(trackedMap.insert(3, Tracked(30)));
        CHECK(Tracked::live == 1);
        ftl::hashMap<int, Tracked> trackedCopy(trackedMap);
        CHECK(Tracked::live == 2);
        CHECK(trackedCopy.find(3) != nullptr && trackedCopy.find(3)->value == 30);
    }
    CHECK(Tracked::live == 0);

    ftl::hashMap<int, OverAligned> overMap;
    CHECK(overMap.insert(1, OverAligned(7)));
    const OverAligned* mapValue = overMap.find(1);
    CHECK(mapValue != nullptr);
    CHECK(AddressOf(mapValue) % 64 == 0);
    CHECK(mapValue->value == 7);

    ftl::hashMap<ftl::Uint64, ftl::Uint8> narrow;
    CHECK(narrow.insert(static_cast<ftl::Uint64>(7), 1u));
    CHECK(narrow.insert(static_cast<ftl::Uint64>(7), 2u));
    CHECK(narrow.find(static_cast<ftl::Uint64>(7)) != nullptr &&
          *narrow.find(static_cast<ftl::Uint64>(7)) == 2u);

    {
        ftl::hashMap<ftl::Uint64, ftl::Uint64> churn;
        ftl::Uint64 reference[4096];
        for (ftl::Uint64& slot : reference) {
            slot = 0;
        }
        ftl::Uint64 state = 0x243F6A8885A308D3ULL;
        for (int i = 0; i < 30000; ++i) {
            state ^= state >> 12;
            state ^= state << 25;
            state ^= state >> 27;
            const ftl::Uint64 random = state * 2685821657736338717ULL;
            const ftl::Uint64 churnKey = random & 4095u;
            const ftl::Uint64 churnValue = (random >> 16) | 1ULL;
            switch ((random >> 32) % 3) {
            case 0:
                CHECK(churn.insert(churnKey, churnValue));
                reference[churnKey] = churnValue;
                break;
            case 1: {
                const ftl::Uint64* found = churn.find(churnKey);
                if (reference[churnKey] == 0) {
                    CHECK(found == nullptr);
                } else {
                    CHECK(found != nullptr && *found == reference[churnKey]);
                }
                break;
            }
            default:
                if (reference[churnKey] == 0) {
                    CHECK(!churn.erase(churnKey));
                } else {
                    CHECK(churn.erase(churnKey));
                    reference[churnKey] = 0;
                }
                break;
            }
        }
        CHECK(churn.size() <= churn.capacity());
        for (ftl::Uint64 scanKey = 0; scanKey < 4096; ++scanKey) {
            const ftl::Uint64* found = churn.find(scanKey);
            if (reference[scanKey] == 0) {
                CHECK(found == nullptr);
            } else {
                CHECK(found != nullptr && *found == reference[scanKey]);
            }
        }
    }
}

void TestArrayAndSpan() {
    ftl::array<int, 4> array;
    CHECK(array.size() == 4);
    CHECK(!array.empty());
    CHECK(array.at(4) == nullptr);
    array.fill(5);
    CHECK(array[0] == 5 && array[3] == 5);
    array[1] = 9;
    CHECK(array.front() == 5 && array.back() == 5);
    CHECK(array.at(1) != nullptr && *array.at(1) == 9);
    const ftl::array<int, 4>& constArray = array;
    CHECK(constArray[1] == 9);
    CHECK(constArray.at(1) != nullptr && *constArray.at(1) == 9);
    CHECK(constArray.at(4) == nullptr);
    CHECK(constArray.front() == 5 && constArray.back() == 5);
    int arraySum = 0;
    for (int item : array) {
        arraySum += item;
    }
    CHECK(arraySum == 24);
    ftl::array<int, 4> arrayCopy = array;
    CHECK(arrayCopy[1] == 9);
    ftl::array<int, 4> arrayAssigned;
    arrayAssigned = array;
    CHECK(arrayAssigned[1] == 9);

    ftl::span<int> emptySpan;
    CHECK(emptySpan.empty());
    CHECK(emptySpan.size() == 0);
    CHECK(emptySpan.data() == nullptr);
    CHECK(emptySpan.at(0) == nullptr);
    CHECK(emptySpan.begin() == emptySpan.end());
    CHECK(emptySpan.subspan(1).empty());

    ftl::span<int> span(array.data(), array.size());
    CHECK(!span.empty());
    CHECK(span.size() == 4);
    CHECK(span[1] == 9);
    CHECK(span.at(1) != nullptr && *span.at(1) == 9);
    CHECK(span.at(4) == nullptr);
    CHECK(span.front() == 5 && span.back() == 5);
    span[2] = 11;
    CHECK(array[2] == 11);
    int spanSum = 0;
    for (int item : span) {
        spanSum += item;
    }
    CHECK(spanSum == 30);
    ftl::span<int> sub = span.subspan(1, 2);
    CHECK(sub.size() == 2);
    CHECK(sub[0] == 9 && sub[1] == 11);
    CHECK(sub.subspan(1).size() == 1);
    CHECK(sub.subspan(1)[0] == 11);
    CHECK(sub.subspan(5).empty());
    CHECK(sub.subspan(2).empty());
    CHECK(sub.subspan(0, 100).size() == 2);

    const ftl::array<int, 4>& constArrayForSpan = array;
    ftl::constSpan<int> constView(constArrayForSpan.data(),
                                  constArrayForSpan.size());
    CHECK(constView[0] == 5 && constView[2] == 11);
    CHECK(constView.at(1) != nullptr && *constView.at(1) == 9);
    CHECK(constView.at(4) == nullptr);
    const ftl::span<int> constSpanObject(array.data(), array.size());
    CHECK(constSpanObject[2] == 11);

    ftl::array<OverAligned, 2> overArray;
    overArray.fill(OverAligned(3));
    CHECK(AddressOf(overArray.data()) % 64 == 0);
    CHECK(AddressOf(overArray.at(0)) % 64 == 0);
    ftl::span<OverAligned> overSpan(overArray.data(), overArray.size());
    CHECK(AddressOf(overSpan.at(1)) % 64 == 0);
}

void TestOptional() {
    ftl::optional<int> empty;
    CHECK(!empty.has_value());
    CHECK(!empty);
    CHECK(empty.get() == nullptr);
    CHECK(!(empty == ftl::optional<int>(1)));
    CHECK(empty != ftl::optional<int>(1));
    CHECK(empty == ftl::optional<int>());

    ftl::optional<int> value(42);
    CHECK(value.has_value());
    CHECK(static_cast<bool>(value));
    CHECK(value.get() != nullptr && *value.get() == 42);
    CHECK(*value == 42);
    CHECK(value.value() == 42);
    CHECK(*value.operator->() == 42);
    const ftl::optional<int>& constValue = value;
    CHECK(*constValue == 42);
    CHECK(constValue.value() == 42);
    CHECK(*constValue.operator->() == 42);
    CHECK(constValue.get() != nullptr && *constValue.get() == 42);

    ftl::optional<int> copy(value);
    CHECK(copy == value);
    ftl::optional<int> moved(std::move(copy));
    CHECK(copy.has_value());
    CHECK(moved == value);
    ftl::optional<int> assigned;
    assigned = value;
    CHECK(assigned == value);
    assigned = ftl::optional<int>();
    CHECK(!assigned.has_value());
    assigned = 7;
    CHECK(assigned.has_value() && assigned.value() == 7);
    assigned = 8;
    CHECK(assigned.value() == 8);
    ftl::optional<int> moveAssigned;
    moveAssigned = std::move(assigned);
    CHECK(moveAssigned.value() == 8);

    ftl::optional<int> selfAssigned(3);
    selfAssigned = AliasOf(selfAssigned);
    CHECK(selfAssigned.value() == 3);

    int* pointer = &value.value();
    value.emplace(*pointer);
    CHECK(value.has_value() && value.value() == 42);
    value.emplace(55);
    CHECK(value.value() == 55);
    value.reset();
    CHECK(!value.has_value());
    CHECK(value.get() == nullptr);
    value.reset();
    CHECK(!value.has_value());

    ftl::optional<int> swapA(1);
    ftl::optional<int> swapB(2);
    swapA.swap(swapB);
    CHECK(swapA.value() == 2 && swapB.value() == 1);
    ftl::optional<int> emptyForSwap;
    swapA.swap(emptyForSwap);
    CHECK(!swapA.has_value());
    CHECK(emptyForSwap.value() == 2);
    emptyForSwap.swap(swapB);
    CHECK(emptyForSwap.value() == 1);
    CHECK(swapB.has_value() && swapB.value() == 2);
    emptyForSwap.swap(emptyForSwap);
    CHECK(emptyForSwap.value() == 1);

    CHECK(Tracked::live == 0);
    {
        ftl::optional<Tracked> tracked(Tracked(3));
        CHECK(tracked.has_value() && tracked->value == 3);
        CHECK(Tracked::live == 1);
        ftl::optional<Tracked> trackedCopy(tracked);
        CHECK(Tracked::live == 2);
        CHECK(trackedCopy->value == 3);
        tracked.emplace(tracked.value());
        CHECK(Tracked::live == 2);
        CHECK(tracked->value == 3);
        tracked.reset();
        CHECK(Tracked::live == 1);
        tracked = Tracked(9);
        CHECK(tracked.has_value() && tracked->value == 9);
        CHECK(Tracked::live == 2);
        trackedCopy.swap(tracked);
        CHECK(tracked.get()->value == 3);
        CHECK(trackedCopy.get()->value == 9);
        tracked.reset();
        trackedCopy.reset();
        CHECK(Tracked::live == 0);
    }
    CHECK(Tracked::live == 0);

    ftl::optional<ftl::string> optionalString(ftl::string(
        "heap allocated optional string 1234567890"));
    CHECK(optionalString.has_value());
    CHECK(optionalString->size() > 15);
    ftl::string expectedString = *optionalString;
    optionalString.emplace(*optionalString);
    CHECK(optionalString.has_value());
    CHECK(*optionalString == expectedString);
    optionalString.emplace(std::move(*optionalString));
    CHECK(optionalString.has_value());
    CHECK(*optionalString == expectedString);
    optionalString.emplace(optionalString->c_str());
    CHECK(optionalString.has_value());
    CHECK(*optionalString == expectedString);
    optionalString.emplace(optionalString->data(), optionalString->size());
    CHECK(optionalString.has_value());
    CHECK(*optionalString == expectedString);
    ftl::optional<ftl::string> inlineString(ftl::string("abc"));
    CHECK(inlineString.has_value() && inlineString->size() <= 15);
    inlineString.emplace(inlineString->c_str());
    CHECK(inlineString.has_value() && *inlineString == "abc");

    ftl::optional<Immovable> immovable;
    Immovable& placed = immovable.emplace(7);
    CHECK(immovable.has_value());
    CHECK(&placed == immovable.operator->());
    CHECK(immovable->value == 7);
    CHECK(&immovable.emplace(9) == immovable.operator->());
    CHECK(immovable.has_value() && immovable->value == 9);
    immovable.reset();
    CHECK(!immovable.has_value());
    immovable.emplace(11);
    CHECK(immovable.has_value() && immovable->value == 11);

    ftl::optional<ImmovableHolder> holder;
    holder.emplace("old");
    CHECK(holder.has_value() && holder->text == "old");
    ImmovableHolder* holderPointer = holder.operator->();
    ImmovableHolder& rejected = holder.emplace("new");
    CHECK(&rejected == holderPointer);
    CHECK(holder.has_value() && holder->text == "old");
    holder.reset();
    holder.emplace("new-heap-value-1234567890");
    CHECK(holder.has_value() && holder->text == "new-heap-value-1234567890");

    ftl::optional<OverAligned> overAligned;
    OverAligned& overRef = overAligned.emplace(static_cast<uint64_t>(5));
    CHECK(AddressOf(&overRef) % 64 == 0);
    CHECK(overAligned->value == 5);
}

void TestRingBuffer() {
    ftl::ringBuffer<int> zero;
    CHECK(zero.capacity() == 0);
    CHECK(zero.size() == 0);
    CHECK(zero.empty());
    CHECK(!zero.full());
    CHECK(!zero.try_push(1));
    CHECK(!zero.push_overwrite(1));
    CHECK(!zero.pop());
    int out = 0;
    CHECK(!zero.try_pop(out));
    CHECK(zero.front() == nullptr);
    CHECK(zero.back() == nullptr);

    ftl::ringBuffer<int> ring(3);
    CHECK(ring.capacity() == 3);
    CHECK(ring.empty());
    CHECK(!ring.full());
    CHECK(ring.front() == nullptr);
    CHECK(ring.back() == nullptr);
    CHECK(ring.try_push(1));
    CHECK(ring.try_push(2));
    CHECK(ring.try_push(3));
    CHECK(ring.full());
    CHECK(!ring.try_push(4));
    CHECK(ring.size() == 3);
    CHECK(ring.front() != nullptr && *ring.front() == 1);
    CHECK(ring.back() != nullptr && *ring.back() == 3);
    CHECK(ring.try_pop(out));
    CHECK(out == 1);
    CHECK(ring.size() == 2);
    CHECK(*ring.front() == 2);
    CHECK(ring.pop());
    CHECK(ring.size() == 1 && *ring.front() == 3);
    CHECK(ring.push_overwrite(4));
    CHECK(!ring.full());
    CHECK(ring.size() == 2);
    CHECK(ring.push_overwrite(5));
    CHECK(ring.full());
    CHECK(ring.size() == 3);
    CHECK(ring.push_overwrite(6));
    CHECK(ring.full());
    CHECK(ring.size() == 3);
    CHECK(*ring.front() == 4);
    CHECK(*ring.back() == 6);
    CHECK(ring.push_overwrite(7));
    CHECK(ring.full());
    CHECK(*ring.front() == 5);
    CHECK(*ring.back() == 7);
    CHECK(ring.try_pop(out) && out == 5);
    CHECK(ring.try_pop(out) && out == 6);
    CHECK(ring.try_pop(out) && out == 7);
    CHECK(!ring.try_pop(out));
    CHECK(ring.empty());
    CHECK(ring.front() == nullptr);

    ftl::ringBuffer<int> copy(ring);
    CHECK(copy.empty() && copy.capacity() == ring.capacity());

    CHECK(ring.push_overwrite(10));
    CHECK(ring.push_overwrite(20));
    CHECK(ring.push_overwrite(30));
    CHECK(ring.pop());
    CHECK(ring.push_overwrite(40));
    CHECK(ring.size() == 3);
    CHECK(*ring.front() == 20 && *ring.back() == 40);
    ftl::ringBuffer<int> wrappedCopy(ring);
    CHECK(wrappedCopy.size() == 3);
    CHECK(wrappedCopy.capacity() == 3);
    CHECK(*wrappedCopy.front() == 20);
    CHECK(*wrappedCopy.back() == 40);
    ftl::ringBuffer<int> assigned;
    assigned = ring;
    CHECK(assigned.size() == 3);
    CHECK(*assigned.front() == 20 && *assigned.back() == 40);
    assigned = static_cast<ftl::ringBuffer<int>&>(assigned);
    CHECK(assigned.size() == 3);
    ftl::ringBuffer<int> moved(std::move(assigned));
    CHECK(assigned.empty());
    CHECK(assigned.capacity() == 0);
    CHECK(moved.size() == 3 && *moved.front() == 20);
    ftl::ringBuffer<int> moveAssigned;
    moveAssigned = std::move(moved);
    CHECK(moved.empty());
    CHECK(moveAssigned.size() == 3 && *moveAssigned.back() == 40);
    ftl::ringBuffer<int> other(2);
    CHECK(other.try_push(99));
    moveAssigned.swap(other);
    CHECK(moveAssigned.size() == 1 && *moveAssigned.front() == 99);
    CHECK(other.size() == 3 && *other.front() == 20);
    moveAssigned.clear();
    CHECK(moveAssigned.empty() && moveAssigned.capacity() == 2);
    other.clear();
    CHECK(other.empty() && other.capacity() == 3);

    ftl::ringBuffer<int> huge(ftl::kInvalidIndex);
    CHECK(huge.capacity() == 0);
    CHECK(huge.empty());

    CHECK(Tracked::live == 0);
    {
        ftl::ringBuffer<Tracked> tracked(2);
        CHECK(tracked.try_push(Tracked(1)));
        CHECK(tracked.try_push(Tracked(2)));
        CHECK(tracked.full());
        CHECK(tracked.push_overwrite(Tracked(3)));
        CHECK(Tracked::live == 2);
        CHECK(tracked.front()->value == 2);
        CHECK(tracked.back()->value == 3);
        ftl::ringBuffer<Tracked> trackedCopy(tracked);
        CHECK(Tracked::live == 4);
        CHECK(trackedCopy.front()->value == 2);
        CHECK(tracked.pop());
        CHECK(Tracked::live == 3);
        CHECK(!trackedCopy.try_push(Tracked(4)));
        CHECK(trackedCopy.push_overwrite(Tracked(4)));
        CHECK(Tracked::live == 3);
        trackedCopy.clear();
        CHECK(Tracked::live == 1);
        tracked.clear();
        CHECK(Tracked::live == 0);
    }
    CHECK(Tracked::live == 0);

    ftl::ringBuffer<ftl::string> stringRing(2);
    CHECK(stringRing.push_overwrite(ftl::string("first-long-string-1234567890")));
    CHECK(stringRing.push_overwrite(ftl::string("second-long-string-1234567890")));
    CHECK(stringRing.push_overwrite(*stringRing.front()));
    CHECK(stringRing.size() == 2);
    CHECK(*stringRing.front() == "second-long-string-1234567890");
    CHECK(*stringRing.back() == "first-long-string-1234567890");

    ftl::ringBuffer<OverAligned> over(2);
    CHECK(over.try_push(OverAligned(6)));
    CHECK(AddressOf(over.front()) % 64 == 0);
    CHECK(over.front()->value == 6);
}

struct FreeDeleter {
    int* calls;

    explicit FreeDeleter(int* counter) noexcept : calls(counter) {}

    void operator()(int* pointer) const noexcept {
        if (pointer != nullptr) {
            ++(*calls);
            ftl::mt::dealloc(static_cast<void*>(pointer));
        }
    }
};

void TestPtr() {
    ftl::uniquePtr<int> empty;
    CHECK(!empty);
    CHECK(empty.get() == nullptr);
    empty.reset();
    empty.reset(nullptr);
    ftl::uniquePtr<int> nullUnique(nullptr);
    CHECK(!nullUnique);

    ftl::uniquePtr<int> number = ftl::make_unique<int>(42);
    CHECK(static_cast<bool>(number));
    CHECK(number.get() != nullptr);
    CHECK(*number == 42);
    int* released = number.release();
    CHECK(number.get() == nullptr);
    ftl::uniquePtr<int> reclaimed(released);
    CHECK(*reclaimed == 42);
    reclaimed.reset();
    CHECK(!reclaimed);
    number = ftl::make_unique<int>(7);
    number = std::move(reclaimed);
    CHECK(!number);
    number = ftl::make_unique<int>(9);
    ftl::uniquePtr<int> numberOther = ftl::make_unique<int>(10);
    number.swap(numberOther);
    CHECK(*number == 10 && *numberOther == 9);
    swap(number, numberOther);
    CHECK(*number == 9 && *numberOther == 10);

    int deleterCalls = 0;
    void* rawInt = ftl::mt::alloc(sizeof(int), alignof(int));
    CHECK(rawInt != nullptr);
    int* rawIntValue = ::new (ftl::Place, rawInt) int(123);
    {
        ftl::uniquePtr<int, FreeDeleter> custom(rawIntValue,
                                                FreeDeleter(&deleterCalls));
        CHECK(*custom == 123);
    }
    CHECK(deleterCalls == 1);

    CHECK(Tracked::live == 0);
    {
        ftl::uniquePtr<Tracked> tracked = ftl::make_unique<Tracked>(5);
        CHECK(tracked && tracked->value == 5);
        CHECK(Tracked::live == 1);
        tracked.reset(tracked.get());
        CHECK(Tracked::live == 1);
        ftl::uniquePtr<Tracked> replacement = ftl::make_unique<Tracked>(6);
        CHECK(Tracked::live == 2);
        tracked = std::move(replacement);
        CHECK(!replacement);
        CHECK(Tracked::live == 1);
        CHECK(tracked->value == 6);
        tracked.reset();
        CHECK(Tracked::live == 0);
        CHECK(!tracked);

        ftl::uniquePtr<Tracked[]> arrayOwned = ftl::make_unique_array<Tracked>(3);
        CHECK(arrayOwned);
        CHECK(arrayOwned.size() == 3);
        CHECK(Tracked::live == 3);
        arrayOwned[1] = Tracked(44);
        CHECK(Tracked::live == 3);
        CHECK(arrayOwned[1].value == 44);
        ftl::uniquePtr<Tracked[]> arrayMoved(std::move(arrayOwned));
        CHECK(!arrayOwned);
        CHECK(arrayOwned.size() == 0);
        CHECK(arrayMoved.size() == 3 && arrayMoved[1].value == 44);
        arrayMoved.reset();
        CHECK(Tracked::live == 0);
        CHECK(arrayMoved.get() == nullptr);
        ftl::uniquePtr<Tracked[]> emptyArray = ftl::make_unique_array<Tracked>(0);
        CHECK(!emptyArray && emptyArray.size() == 0);
    }
    CHECK(Tracked::live == 0);
    ftl::uniquePtr<OverAligned> overUnique =
        ftl::make_unique<OverAligned>(static_cast<uint64_t>(9));
    CHECK(AddressOf(overUnique.get()) % 64 == 0);
    CHECK(overUnique->value == 9);

    ftl::sharedPtr<Tracked> emptyShared;
    CHECK(!emptyShared);
    CHECK(emptyShared.use_count() == 0);
    ftl::sharedPtr<Tracked> nullShared(nullptr);
    CHECK(!nullShared);
    ftl::weakPtr<Tracked> emptyWeak;
    CHECK(emptyWeak.expired());
    CHECK(emptyWeak.use_count() == 0);
    CHECK(!emptyWeak.lock());

    CHECK(Tracked::live == 0);
    {
        ftl::sharedPtr<Tracked> owner = ftl::make_shared<Tracked>(7);
        CHECK(static_cast<bool>(owner));
        CHECK(owner && owner->value == 7);
        CHECK(owner.use_count() == 1);
        CHECK(owner.unique());
        CHECK(Tracked::live == 1);

        ftl::sharedPtr<Tracked> copy(owner);
        CHECK(owner.use_count() == 2);
        CHECK(copy.get() == owner.get());
        CHECK(copy->value == 7);
        CHECK(!copy.unique());
        copy = AliasOf(copy);
        CHECK(copy.use_count() == 2);
        copy = owner;
        CHECK(copy.use_count() == 2);

        ftl::weakPtr<Tracked> weak(owner);
        ftl::weakPtr<Tracked> weakCopy(weak);
        CHECK(!weak.expired());
        CHECK(!weakCopy.expired());
        CHECK(weak.use_count() == 2);
        CHECK(weakCopy.use_count() == 2);

        ftl::sharedPtr<Tracked> locked = weak.lock();
        CHECK(static_cast<bool>(locked));
        CHECK(locked.get() == owner.get());
        CHECK(locked->value == 7);
        CHECK(owner.use_count() == 3);
        locked.reset();
        CHECK(owner.use_count() == 2);

        ftl::sharedPtr<Tracked> movedCopy(std::move(copy));
        CHECK(!copy);
        CHECK(copy.use_count() == 0);
        CHECK(movedCopy.get() == owner.get());
        CHECK(owner.use_count() == 2);

        ftl::sharedPtr<Tracked> swapped;
        CHECK(swapped.use_count() == 0);
        swapped.swap(movedCopy);
        CHECK(!movedCopy);
        CHECK(swapped.get() == owner.get());
        CHECK(swapped.use_count() == 2);
        swap(swapped, movedCopy);
        CHECK(swapped.get() == nullptr);
        CHECK(movedCopy.get() == owner.get());

        ftl::weakPtr<Tracked> assignedWeak;
        assignedWeak = owner;
        CHECK(!assignedWeak.expired());
        assignedWeak = weakCopy;
        CHECK(!assignedWeak.expired());
        ftl::weakPtr<Tracked> movedWeak(std::move(assignedWeak));
        CHECK(assignedWeak.expired());
        CHECK(!movedWeak.expired());
        ftl::weakPtr<Tracked> swappedWeak;
        swappedWeak.swap(movedWeak);
        CHECK(movedWeak.expired());
        CHECK(!swappedWeak.expired());
        swap(swappedWeak, movedWeak);
        CHECK(!movedWeak.expired());
        movedWeak.reset();
        CHECK(movedWeak.expired());

        owner.reset(owner.get());
        CHECK(owner.use_count() == 2);
        owner.reset();
        movedCopy.reset();
        CHECK(owner.use_count() == 0);
        CHECK(!owner);
        CHECK(Tracked::live == 0);
        CHECK(weak.expired());
        CHECK(weakCopy.expired());
        CHECK(weak.use_count() == 0);
        CHECK(!weak.lock());
        CHECK(!movedWeak.lock());
        weak.reset();
        weakCopy.reset();
        movedWeak.reset();
    }
    CHECK(Tracked::live == 0);

    ftl::sharedPtr<Tracked> fromUnique;
    {
        ftl::uniquePtr<Tracked> unique = ftl::make_unique<Tracked>(11);
        fromUnique.reset(unique.release());
        CHECK(!unique);
        CHECK(fromUnique && fromUnique->value == 11);
        CHECK(Tracked::live == 1);
    }
    fromUnique = nullptr;
    CHECK(!fromUnique);
    CHECK(Tracked::live == 0);

    void* rawTracked = ftl::mt::alloc(sizeof(Tracked), alignof(Tracked));
    CHECK(rawTracked != nullptr);
    Tracked* rawTrackedValue = ::new (ftl::Place, rawTracked) Tracked(13);
    {
        ftl::sharedPtr<Tracked> rawOwner(rawTrackedValue);
        CHECK(rawOwner && rawOwner->value == 13);
        CHECK(rawOwner.use_count() == 1);
        ftl::weakPtr<Tracked> rawWeak(rawOwner);
        rawOwner.reset();
        CHECK(rawWeak.expired());
        CHECK(Tracked::live == 0);
    }

    {
        ftl::sharedPtr<OverAligned> overShared =
            ftl::make_shared<OverAligned>(static_cast<uint64_t>(12));
        CHECK(overShared);
        CHECK(AddressOf(overShared.get()) % 64 == 0);
        CHECK(overShared->value == 12);
        ftl::weakPtr<OverAligned> overWeak(overShared);
        ftl::sharedPtr<OverAligned> overLocked = overWeak.lock();
        CHECK(overLocked.get() == overShared.get());
        CHECK(overShared.use_count() == 2);
    }
}

} // namespace

int main() {
    TestString();
    TestVector();
    TestDeque();
    TestList();
    TestHashMap();
    TestArrayAndSpan();
    TestOptional();
    TestRingBuffer();
    TestPtr();
    std::printf("Core containers tests passed\n");
    return 0;
}
