#include "containers.hpp"
#include "ptr.hpp"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <type_traits>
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

[[maybe_unused]] void QuietDiagnosticSink(const char* text, ftl::sf::usize length,
                                          void* user) noexcept {
    (void)text;
    (void)length;
    auto* count = static_cast<std::atomic<ftl::sf::u64>*>(user);
    count->fetch_add(1, std::memory_order_relaxed);
}

template <typename T>
T& AliasOf(T& value) noexcept {
    return value;
}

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
    ftl::sf::u64 value;

    explicit OverAligned(ftl::sf::u64 initial = 0) noexcept : value(initial) {}

    bool operator==(const OverAligned& other) const noexcept {
        return value == other.value;
    }
};

struct CollideKey {
    int id;

    explicit CollideKey(int value = 0) noexcept : id(value) {}

    bool operator==(const CollideKey& other) const noexcept {
        return id == other.id;
    }
};

} // namespace

namespace ftl::sf {

template <>
struct Hash<CollideKey> {
    usize operator()(const CollideKey&) const noexcept {
        return 42;
    }
};

} // namespace ftl::sf

namespace {

void TestVectorBasics() {
    ftl::sf::Vector<int> vector;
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
    int value = 30;
    CHECK(vector.push_back(std::move(value)));
    CHECK(vector.emplace_back(40));
    CHECK(vector.size() == 4);
    CHECK(!vector.empty());
    CHECK(vector.capacity() >= 4);
    CHECK(vector[0] == 10 && vector[3] == 40);
    CHECK(vector.front() == 10 && vector.back() == 40);
    CHECK(vector.at(2) != nullptr && *vector.at(2) == 30);
    CHECK(vector.at(4) == nullptr);

    ftl::sf::usize sum = 0;
    for (int item : vector) {
        sum += static_cast<ftl::sf::usize>(item);
    }
    CHECK(sum == 100);

    const ftl::sf::usize oldCapacity = vector.capacity();
    CHECK(vector.reserve(16));
    CHECK(vector.capacity() >= 16);
    CHECK(vector.capacity() >= oldCapacity);
    CHECK(vector.size() == 4);
    CHECK(vector[3] == 40);
    CHECK(vector.reserve(4));

    ftl::sf::Vector<int> copy(vector);
    CHECK(copy == vector);
    copy[1] = 99;
    CHECK(vector[1] == 20);
    CHECK(copy != vector);

    ftl::sf::Vector<int> assigned;
    CHECK(assigned.push_back(7));
    assigned = vector;
    CHECK(assigned == vector);
    assigned = AliasOf(assigned);
    CHECK(assigned.size() == 4);

    ftl::sf::Vector<int> moved(std::move(copy));
    CHECK(copy.empty());
    CHECK(copy.data() == nullptr);
    CHECK(moved.size() == 4 && moved[1] == 99);

    ftl::sf::Vector<int> moveAssigned;
    CHECK(moveAssigned.push_back(1));
    moveAssigned = std::move(moved);
    CHECK(moved.empty());
    CHECK(moveAssigned.size() == 4 && moveAssigned[1] == 99);

    ftl::sf::Vector<int> seq;
    for (int i = 1; i <= 5; ++i) {
        CHECK(seq.push_back(i));
    }
    CHECK(seq.insert(0, 0));
    CHECK(seq.insert(3, 99));
    CHECK(seq.insert(seq.size(), 6));
    CHECK(seq.size() == 8);
    const int expected[] = {0, 1, 2, 99, 3, 4, 5, 6};
    for (ftl::sf::usize i = 0; i < seq.size(); ++i) {
        CHECK(seq[i] == expected[i]);
    }
    CHECK(seq.erase(3));
    CHECK(!seq.erase(100));
    CHECK(!seq.erase(seq.size()));
    CHECK(seq.size() == 7);
    const int erasedExpected[] = {0, 1, 2, 3, 4, 5, 6};
    for (ftl::sf::usize i = 0; i < seq.size(); ++i) {
        CHECK(seq[i] == erasedExpected[i]);
    }

    ftl::sf::Vector<int> resized;
    CHECK(resized.resize(5));
    CHECK(resized.size() == 5);
    for (ftl::sf::usize i = 0; i < resized.size(); ++i) {
        CHECK(resized[i] == 0);
    }
    CHECK(resized.resize(3));
    CHECK(resized.size() == 3);
    CHECK(resized.resize(5, 7));
    CHECK(resized.size() == 5 && resized[3] == 7 && resized[4] == 7);
    CHECK(resized.resize(0));
    CHECK(resized.empty());

    ftl::sf::Vector<int> first;
    ftl::sf::Vector<int> second;
    CHECK(first.push_back(1));
    CHECK(second.push_back(2));
    CHECK(second.push_back(3));
    first.swap(second);
    CHECK(first.size() == 2 && first[1] == 3);
    CHECK(second.size() == 1 && second[0] == 1);
}

void TestVectorTracked() {
    CHECK(Tracked::live == 0);
    {
        ftl::sf::Vector<Tracked> vector;
        CHECK(vector.push_back(Tracked(1)));
        CHECK(vector.emplace_back(2));
        Tracked local(3);
        CHECK(vector.push_back(local));
        CHECK(vector.size() == 3);
        CHECK(Tracked::live == static_cast<int>(vector.size()) + 1);

        CHECK(vector.reserve(64));
        CHECK(vector.size() == 3);
        CHECK(vector[0].value == 1 && vector[1].value == 2 &&
              vector[2].value == 3);
        CHECK(Tracked::live == static_cast<int>(vector.size()) + 1);

        CHECK(vector.insert(1, Tracked(9)));
        CHECK(vector.size() == 4);
        CHECK(vector[1].value == 9 && vector[2].value == 2);
        CHECK(Tracked::live == static_cast<int>(vector.size()) + 1);

        CHECK(vector.erase(2));
        CHECK(vector.size() == 3);
        CHECK(Tracked::live == static_cast<int>(vector.size()) + 1);

        ftl::sf::Vector<Tracked> copy(vector);
        CHECK(copy.size() == 3);
        CHECK(Tracked::live ==
              static_cast<int>(vector.size() + copy.size()) + 1);
        copy.clear();
        CHECK(copy.empty());
        CHECK(Tracked::live == static_cast<int>(vector.size()) + 1);

        CHECK(vector.pop_back());
        CHECK(Tracked::live == static_cast<int>(vector.size()) + 1);
        CHECK(Tracked::live == 3);
    }
    CHECK(Tracked::live == 0);
    CHECK(Tracked::constructed > 0);
    CHECK(Tracked::destroyed == Tracked::constructed);
}

void TestVectorOverAligned() {
    ftl::sf::Vector<OverAligned> vector;
    for (ftl::sf::u64 i = 0; i < 17; ++i) {
        CHECK(vector.emplace_back(i));
    }
    CHECK(vector.size() == 17);
    CHECK(reinterpret_cast<ftl::sf::uptr>(vector.data()) % 64 == 0);
    for (ftl::sf::usize i = 0; i < vector.size(); ++i) {
        const OverAligned* item = vector.at(i);
        CHECK(item != nullptr);
        CHECK(reinterpret_cast<ftl::sf::uptr>(item) % 64 == 0);
        CHECK(item->value == static_cast<ftl::sf::u64>(i));
    }
    ftl::sf::Vector<OverAligned> copy(vector);
    CHECK(copy.size() == 17);
    CHECK(reinterpret_cast<ftl::sf::uptr>(copy.at(16)) % 64 == 0);
    CHECK(copy[16].value == 16);
    ftl::sf::Vector<OverAligned> moved(std::move(vector));
    CHECK(moved.size() == 17);
    CHECK(reinterpret_cast<ftl::sf::uptr>(moved.at(0)) % 64 == 0);

    ftl::sf::Deque<OverAligned> deque;
    CHECK(deque.push_back(OverAligned(1)));
    CHECK(deque.push_front(OverAligned(2)));
    CHECK(reinterpret_cast<ftl::sf::uptr>(deque.at(0)) % 64 == 0);
    CHECK(reinterpret_cast<ftl::sf::uptr>(deque.at(1)) % 64 == 0);

    ftl::sf::List<OverAligned> list;
    CHECK(list.push_back(OverAligned(5)));
    CHECK(reinterpret_cast<ftl::sf::uptr>(&list.front()) % 64 == 0);

    ftl::sf::RingBuffer<OverAligned> ring(2);
    CHECK(ring.try_push(OverAligned(6)));
    CHECK(reinterpret_cast<ftl::sf::uptr>(ring.front()) % 64 == 0);

    ftl::sf::HashMap<int, OverAligned> map;
    CHECK(map.insert(1, OverAligned(7)));
    const OverAligned* mapValue = map.find(1);
    CHECK(mapValue != nullptr);
    CHECK(reinterpret_cast<ftl::sf::uptr>(mapValue) % 64 == 0);
    CHECK(mapValue->value == 7);
}

void TestVectorOverflowAndOom() {
    ftl::sf::Vector<int> vector;
    CHECK(vector.push_back(1));
    CHECK(!vector.reserve(ftl::sf::kInvalidIndex));
    CHECK(vector.size() == 1 && vector[0] == 1);
    CHECK(!vector.reserve(ftl::sf::kInvalidIndex / sizeof(int) + 1));
    CHECK(vector.size() == 1);

    ftl::sf::Vector<int> fresh;
    CHECK(!fresh.reserve(ftl::sf::kInvalidIndex / sizeof(int) + 1));
    CHECK(fresh.empty());
    CHECK(fresh.data() == nullptr);

    {
        ftl::sf::Vector<Tracked> tracked;
        CHECK(tracked.push_back(Tracked(5)));
        CHECK(Tracked::live == 1);
        CHECK(!tracked.reserve(ftl::sf::kInvalidIndex));
        CHECK(tracked.size() == 1 && tracked[0].value == 5);
        CHECK(Tracked::live == 1);
    }
    CHECK(Tracked::live == 0);
}

void TestString() {
    ftl::sf::String empty;
    CHECK(empty.empty());
    CHECK(empty.size() == 0);
    CHECK(empty.length() == 0);
    CHECK(std::strcmp(empty.c_str(), "") == 0);
    CHECK(empty.find('a') == ftl::sf::kInvalidIndex);
    CHECK(empty.find("a") == ftl::sf::kInvalidIndex);
    CHECK(empty == "");
    CHECK(empty != "x");
    CHECK(empty.substr(0) == "");
    CHECK(empty.substr(5) == "");

    ftl::sf::String hello("hello");
    CHECK(hello.size() == 5);
    CHECK(hello == "hello");
    CHECK(!(hello == "world"));
    CHECK(hello.find('l') == 2);
    CHECK(hello.find('z') == ftl::sf::kInvalidIndex);
    CHECK(hello.find("ll") == 2);
    CHECK(hello.find("lo") == 3);
    CHECK(hello.find("xx") == ftl::sf::kInvalidIndex);
    CHECK(hello.find("l", 3) == 3);
    CHECK(hello.substr(1, 3) == "ell");
    CHECK(hello.substr(3) == "lo");
    CHECK(hello.substr(10) == "");
    CHECK(hello != "hell");

    ftl::sf::String copy(hello);
    CHECK(copy == hello);
    copy += " world";
    CHECK(copy.size() == 11);
    CHECK(copy == "hello world");
    CHECK(copy.find("world") == 6);
    CHECK(copy.push_back('!'));
    CHECK(copy == "hello world!");
    CHECK(copy.append(" More"));
    CHECK(copy == "hello world! More");
    ftl::sf::String suffix("!");
    CHECK(copy.append(suffix));
    CHECK(copy == "hello world! More!");
    CHECK(copy.find("hello") == 0);
    CHECK(copy.find("More") == 13);
    CHECK(copy.substr(13, 4) == "More");

    ftl::sf::String combined = hello + " there";
    CHECK(combined == "hello there");
    ftl::sf::String combined2 = "say " + hello;
    CHECK(combined2 == "say hello");
    ftl::sf::String combined3 = hello + suffix;
    CHECK(combined3 == "hello!");
    CHECK(hello == "hello");

    ftl::sf::String self("ab");
    CHECK(self.append(self));
    CHECK(self == "abab");

    ftl::sf::String moved(std::move(copy));
    CHECK(copy.empty());
    CHECK(copy.size() == 0 && copy.c_str()[0] == '\0');
    CHECK(moved == "hello world! More!");

    ftl::sf::String longString;
    const int count = 5000;
    for (int i = 0; i < count; ++i) {
        const char ch = static_cast<char>('a' + (i % 26));
        CHECK(longString.push_back(ch));
    }
    CHECK(longString.size() == 5000);
    CHECK(longString.capacity() >= 5000);
    CHECK(std::strlen(longString.c_str()) == 5000);
    CHECK(longString.find("abc") == 0);
    CHECK(longString.find("xyz") == 23);
    ftl::sf::String longCopy = longString.substr(0, 1234);
    CHECK(longCopy.size() == 1234);
    CHECK(longCopy == longString.substr(0, 1234));
    CHECK(longCopy != longString);
    ftl::sf::String longSub = longString.substr(4990, 10);
    CHECK(longSub.size() == 10);
    CHECK(longSub == "yzabcdefgh");

    ftl::sf::String bounded("keep");
    CHECK(!bounded.reserve(ftl::sf::kInvalidIndex));
    CHECK(bounded == "keep");
    bounded = "new";
    CHECK(bounded == "new");
    bounded = "";
    CHECK(bounded.empty());
    bounded.clear();
    CHECK(bounded.empty() && bounded.c_str()[0] == '\0');
    ftl::sf::String cleared("data");
    cleared.clear();
    CHECK(cleared.empty() && cleared.c_str()[0] == '\0');
    CHECK(cleared.push_back('z'));
    CHECK(cleared == "z");
}

void TestDeque() {
    ftl::sf::Deque<int> deque;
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
        CHECK(deque[static_cast<ftl::sf::usize>(i)] == i);
    }
    CHECK(deque.front() == 0 && deque.back() == 3);
    for (int i = 4; i < 20; ++i) {
        CHECK(deque.push_back(i));
    }
    CHECK(deque.size() == 20);
    for (int i = 0; i < 20; ++i) {
        CHECK(deque[static_cast<ftl::sf::usize>(i)] == i);
    }
    for (int i = 0; i < 10; ++i) {
        CHECK(deque.pop_front());
    }
    for (int i = 10; i < 20; ++i) {
        CHECK(deque[static_cast<ftl::sf::usize>(i - 10)] == i);
    }
    CHECK(deque.size() == 10);
    CHECK(deque.pop_back());
    CHECK(deque.size() == 9);

    ftl::sf::Deque<int> wrap;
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
        CHECK(wrap[static_cast<ftl::sf::usize>(i)] == 5 + i);
    }
    CHECK(wrap.at(7) == nullptr);
    CHECK(wrap.front() == 5 && wrap.back() == 11);

    ftl::sf::Deque<int> copy(wrap);
    CHECK(copy.size() == wrap.size());
    for (ftl::sf::usize i = 0; i < wrap.size(); ++i) {
        CHECK(copy[i] == wrap[i]);
    }
    CHECK(wrap.pop_back());
    CHECK(wrap.pop_front());
    CHECK(copy.size() == 7);
    CHECK(copy[0] == 5 && copy[6] == 11);

    ftl::sf::Deque<int> assigned;
    assigned = copy;
    CHECK(assigned.size() == copy.size());
    CHECK(assigned[3] == copy[3]);
    ftl::sf::Deque<int> moved(std::move(copy));
    CHECK(copy.empty());
    CHECK(moved.size() == 7 && moved[0] == 5);
    assigned = std::move(moved);
    CHECK(moved.empty());
    CHECK(assigned.size() == 7 && assigned[6] == 11);
    assigned.clear();
    CHECK(assigned.empty());
    CHECK(!assigned.reserve(ftl::sf::kInvalidIndex));

    CHECK(Tracked::live == 0);
    {
        ftl::sf::Deque<Tracked> tracked;
        CHECK(tracked.push_back(Tracked(1)));
        CHECK(tracked.push_front(Tracked(2)));
        CHECK(tracked.push_back(Tracked(3)));
        CHECK(Tracked::live == 3);
        CHECK(tracked[0].value == 2);
        CHECK(tracked[1].value == 1);
        CHECK(tracked[2].value == 3);
        ftl::sf::Deque<Tracked> copyTracked(tracked);
        CHECK(Tracked::live == 6);
        copyTracked.clear();
        CHECK(Tracked::live == 3);
        CHECK(tracked.pop_front());
        CHECK(Tracked::live == 2);
    }
    CHECK(Tracked::live == 0);
}

void TestList() {
    CHECK(Tracked::live == 0);
    {
        ftl::sf::List<Tracked> list;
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
        for (ftl::sf::List<Tracked>::Iterator it = list.begin();
             it != list.end(); ++it) {
            CHECK(it->value == expected);
            ++expected;
        }
        CHECK(expected == 4);

        ftl::sf::List<Tracked>::Iterator it = list.begin();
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

        ftl::sf::List<Tracked> original;
        CHECK(original.push_back(Tracked(7)));
        CHECK(original.push_back(Tracked(8)));
        CHECK(Tracked::live == 2);

        ftl::sf::List<Tracked> copy(original);
        CHECK(copy.size() == 2);
        CHECK(Tracked::live == 4);
        int sum = 0;
        for (const Tracked& item : copy) {
            sum += item.value;
        }
        CHECK(sum == 15);
        CHECK(copy.pop_back());
        CHECK(copy.size() == 1);
        CHECK(Tracked::live == 3);

        ftl::sf::List<Tracked> assigned;
        assigned = original;
        CHECK(assigned.size() == 2);
        CHECK(Tracked::live == 5);

        ftl::sf::List<Tracked> moved(std::move(original));
        CHECK(original.empty());
        CHECK(original.begin() == original.end());
        CHECK(moved.size() == 2);
        CHECK(Tracked::live == 5);

        assigned = std::move(moved);
        CHECK(moved.empty());
        CHECK(assigned.size() == 2);
        CHECK(Tracked::live == 3);

        assigned.clear();
        CHECK(assigned.empty());
        CHECK(Tracked::live == 1);
    }
    CHECK(Tracked::live == 0);
}

void TestHashMap() {
    ftl::sf::HashMap<int, int> map;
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
    CHECK(map.contains(2));
    CHECK(!map.try_insert(1, 99));
    CHECK(*map.find(1) == 11);
    CHECK(map.try_insert(3, 30));
    CHECK(map.size() == 3);

    map[4] = 40;
    CHECK(*map.find(4) == 40);
    CHECK(map[5] == 0);
    map[5] += 7;
    CHECK(*map.find(5) == 7);
    CHECK(map.size() == 5);

    for (ftl::sf::HashMap<int, int>::Iterator it = map.begin(); it != map.end();
         ++it) {
        it->value += 1;
    }
    CHECK(*map.find(1) == 12);
    CHECK(*map.find(5) == 8);
    int sum = 0;
    for (const auto& entry : map) {
        sum += entry.value;
    }
    CHECK(sum == 113);

    CHECK(map.erase(3));
    CHECK(!map.erase(3));
    CHECK(map.find(3) == nullptr);
    CHECK(map.size() == 4);

    const int count = 512;
    for (int i = 0; i < count; ++i) {
        CHECK(map.insert(i, i * 3));
    }
    CHECK(map.size() == static_cast<ftl::sf::usize>(count));
    CHECK(map.capacity() >= map.size());
    for (int i = 0; i < count; ++i) {
        const int* value = map.find(i);
        CHECK(value != nullptr && *value == i * 3);
    }
    for (int i = 0; i < count; i += 2) {
        CHECK(map.erase(i));
    }
    CHECK(map.size() == static_cast<ftl::sf::usize>(count / 2));
    CHECK(map.rehash(map.capacity()));
    for (int i = 0; i < count; ++i) {
        if ((i & 1) == 0) {
            CHECK(map.find(i) == nullptr);
        } else {
            const int* value = map.find(i);
            CHECK(value != nullptr && *value == i * 3);
        }
    }
    CHECK(map.reserve(2048));
    CHECK(map.capacity() >= 2048);

    ftl::sf::HashMap<int, int> copy(map);
    CHECK(copy.size() == map.size());
    CHECK(copy == map);
    CHECK(copy.insert(9999, 1));
    CHECK(copy != map);
    CHECK(copy.erase(9999));
    ftl::sf::HashMap<int, int> moved(std::move(copy));
    CHECK(copy.empty());
    CHECK(copy.capacity() == 0);
    CHECK(moved == map);

    ftl::sf::HashMap<int, int> assigned;
    CHECK(assigned.insert(1, 2));
    assigned = map;
    CHECK(assigned == map);
    ftl::sf::HashMap<int, int> moveAssigned;
    moveAssigned = std::move(moved);
    CHECK(moved.empty());
    CHECK(moveAssigned == map);

    ftl::sf::HashMap<int, int> swapped;
    CHECK(swapped.insert(42, 43));
    swapped.swap(map);
    CHECK(map.find(42) != nullptr && map.size() == 1);
    CHECK(swapped.find(42) == nullptr);
    CHECK(swapped.size() == static_cast<ftl::sf::usize>(count / 2));

    ftl::sf::HashMap<CollideKey, int> collisions;
    for (int i = 1; i <= 40; ++i) {
        CHECK(collisions.insert(CollideKey(i), i * 10));
    }
    CHECK(collisions.size() == 40);
    for (int i = 1; i <= 40; ++i) {
        const int* value = collisions.find(CollideKey(i));
        CHECK(value != nullptr && *value == i * 10);
    }
    CHECK(collisions.erase(CollideKey(20)));
    CHECK(!collisions.erase(CollideKey(20)));
    CHECK(collisions.find(CollideKey(20)) == nullptr);
    CHECK(collisions.find(CollideKey(40)) != nullptr);

    ftl::sf::HashMap<ftl::sf::String, int> words;
    CHECK(words.insert("alpha", 1));
    CHECK(words.insert(ftl::sf::String("beta"), 2));
    CHECK(words.contains("alpha"));
    CHECK(words.find("beta") != nullptr && *words.find("beta") == 2);
    words["gamma"] = 3;
    CHECK(*words.find("gamma") == 3);
    CHECK(words.size() == 3);
    int wordSum = 0;
    for (const auto& entry : words) {
        wordSum += entry.value;
    }
    CHECK(wordSum == 6);
    CHECK(words.erase("beta"));
    CHECK(words.size() == 2);

    ftl::sf::HashMap<int, int> bounded;
    CHECK(bounded.insert(1, 1));
    CHECK(!bounded.reserve(ftl::sf::kInvalidIndex));
    CHECK(bounded.size() == 1 && *bounded.find(1) == 1);
    CHECK(!bounded.rehash(ftl::sf::kInvalidIndex));

    ftl::sf::UnorderedMap<int, int> unorderedMap;
    ftl::sf::Map<int, int> mapAlias;
    CHECK(unorderedMap.insert(1, 1));
    CHECK(mapAlias.insert(1, 1));

    CHECK(Tracked::live == 0);
    {
        ftl::sf::HashMap<int, Tracked> trackedMap;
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
    }
    CHECK(Tracked::live == 0);
}

void TestHashSet() {
    ftl::sf::HashSet<int> set;
    CHECK(set.empty());
    CHECK(set.size() == 0);
    CHECK(!set.contains(1));
    CHECK(set.insert(1));
    CHECK(!set.insert(1));
    CHECK(!set.try_insert(1));
    CHECK(set.insert(2));
    CHECK(set.contains(2));
    const int* found = set.find(2);
    CHECK(found != nullptr && *found == 2);
    CHECK(set.find(3) == nullptr);

    int sum = 0;
    for (const int& value : set) {
        sum += value;
    }
    CHECK(sum == 3);
    CHECK(set.erase(1));
    CHECK(!set.erase(1));
    CHECK(set.size() == 1);

    for (int i = 10; i < 200; ++i) {
        CHECK(set.insert(i));
    }
    CHECK(set.size() == 191);
    for (int i = 10; i < 200; ++i) {
        CHECK(set.contains(i));
    }
    CHECK(set.contains(2));
    CHECK(!set.contains(1));

    ftl::sf::HashSet<int> copy(set);
    CHECK(copy.size() == set.size());
    CHECK(copy.contains(2));
    CHECK(copy.contains(150));
    copy.insert(500);
    CHECK(!set.contains(500));
    ftl::sf::HashSet<int> moved(std::move(copy));
    CHECK(copy.empty());
    CHECK(moved.contains(500));
    ftl::sf::HashSet<int> assigned;
    assigned = set;
    CHECK(assigned.size() == set.size());
    ftl::sf::HashSet<int> aliased;
    CHECK(aliased.insert(1));
    CHECK(aliased.erase(1));
    aliased.clear();
    CHECK(aliased.empty());
    CHECK(aliased.reserve(100));
    CHECK(aliased.rehash(64));
    CHECK(!aliased.reserve(ftl::sf::kInvalidIndex));

    ftl::sf::HashSet<CollideKey> keys;
    for (int i = 0; i < 20; ++i) {
        CHECK(keys.insert(CollideKey(i)));
    }
    CHECK(keys.size() == 20);
    CHECK(keys.contains(CollideKey(10)));
    CHECK(keys.erase(CollideKey(10)));
    CHECK(!keys.contains(CollideKey(10)));

    ftl::sf::UnorderedSet<int> unorderedSet;
    CHECK(unorderedSet.insert(7));
}

void TestQueueStack() {
    ftl::sf::Queue<int> queue;
    CHECK(queue.empty());
    CHECK(queue.size() == 0);
    CHECK(!queue.pop());
    CHECK(queue.push(1));
    int two = 2;
    CHECK(queue.push(std::move(two)));
    CHECK(queue.emplace(3));
    CHECK(queue.size() == 3);
    CHECK(queue.front() == 1 && queue.back() == 3);
    CHECK(queue.at(1) != nullptr && *queue.at(1) == 2);
    CHECK(queue.at(3) == nullptr);
    CHECK(queue.pop());
    CHECK(queue.front() == 2);
    CHECK(queue.size() == 2);
    CHECK(queue.pop());
    CHECK(queue.front() == 3);
    CHECK(queue.pop());
    CHECK(queue.empty());

    ftl::sf::Queue<int> queueCopySource;
    CHECK(queueCopySource.push(5));
    ftl::sf::Queue<int> queueCopy(queueCopySource);
    CHECK(queueCopy.size() == 1 && queueCopy.front() == 5);
    CHECK(queueCopy.pop());
    CHECK(queueCopySource.size() == 1);

    ftl::sf::Stack<int> stack;
    CHECK(stack.empty());
    CHECK(!stack.pop());
    CHECK(stack.push(1));
    CHECK(stack.push(2));
    CHECK(stack.emplace(3));
    CHECK(stack.size() == 3);
    CHECK(stack.top() == 3);
    CHECK(stack.at(0) != nullptr && *stack.at(0) == 1);
    CHECK(stack.pop());
    CHECK(stack.top() == 2);
    CHECK(stack.pop());
    CHECK(stack.top() == 1);
    CHECK(stack.pop());
    CHECK(stack.empty());

    ftl::sf::Stack<int> stackCopySource;
    CHECK(stackCopySource.push(5));
    ftl::sf::Stack<int> stackCopy(stackCopySource);
    CHECK(stackCopy.size() == 1 && stackCopy.top() == 5);
    CHECK(stackCopy.pop());
    CHECK(stackCopySource.size() == 1);
}

void TestRingBuffer() {
    ftl::sf::RingBuffer<int> ring(4);
    CHECK(ring.capacity() == 4);
    CHECK(ring.empty());
    CHECK(!ring.full());
    CHECK(ring.front() == nullptr);
    CHECK(ring.back() == nullptr);
    int out = -1;
    CHECK(!ring.try_pop(out));

    CHECK(ring.try_push(1));
    CHECK(ring.try_push(2));
    CHECK(ring.try_push(3));
    CHECK(ring.try_push(4));
    CHECK(ring.full());
    CHECK(!ring.try_push(5));
    CHECK(ring.size() == 4);
    CHECK(*ring.front() == 1);
    CHECK(*ring.back() == 4);
    CHECK(ring.try_pop(out));
    CHECK(out == 1);
    CHECK(ring.try_push(5));
    CHECK(*ring.front() == 2);
    CHECK(*ring.back() == 5);
    CHECK(ring.pop());
    CHECK(*ring.front() == 3);
    CHECK(ring.push_overwrite(6));
    CHECK(ring.size() == 4);
    CHECK(*ring.front() == 3);
    CHECK(*ring.back() == 6);
    CHECK(ring.push_overwrite(7));
    CHECK(*ring.front() == 4);
    CHECK(*ring.back() == 7);

    for (int i = 8; i < 20; ++i) {
        CHECK(ring.try_pop(out));
        CHECK(ring.try_push(i));
    }
    CHECK(ring.size() == 4);
    int expected = 16;
    for (int i = 0; i < 4; ++i) {
        CHECK(ring.try_pop(out));
        CHECK(out == expected + i);
    }
    CHECK(ring.empty());
    CHECK(ring.try_push(100));
    ring.clear();
    CHECK(ring.empty());
    CHECK(ring.try_push(101));
    CHECK(ring.try_pop(out));
    CHECK(out == 101);

    ftl::sf::RingBuffer<int> source(3);
    CHECK(source.try_push(10));
    CHECK(source.try_push(20));
    CHECK(source.try_push(30));
    CHECK(!source.try_push(40));
    CHECK(source.push_overwrite(40));
    ftl::sf::RingBuffer<int> copy(source);
    CHECK(copy.capacity() == 3);
    CHECK(copy.size() == 3);
    CHECK(*copy.front() == 20);
    CHECK(*copy.back() == 40);
    CHECK(source.pop());
    CHECK(*copy.front() == 20);

    ftl::sf::RingBuffer<int> assigned(1);
    assigned = source;
    CHECK(assigned.capacity() == 3);
    CHECK(assigned.size() == 2);
    CHECK(*assigned.front() == 30);
    CHECK(*assigned.back() == 40);

    ftl::sf::RingBuffer<int> moved(std::move(source));
    CHECK(source.capacity() == 0);
    CHECK(source.empty());
    CHECK(*moved.front() == 30);
    CHECK(*moved.back() == 40);

    ftl::sf::RingBuffer<int> zero;
    CHECK(zero.capacity() == 0);
    CHECK(zero.empty());
    CHECK(zero.front() == nullptr);
    CHECK(zero.back() == nullptr);
    CHECK(!zero.try_push(1));
    CHECK(!zero.push_overwrite(1));
    int discard = 0;
    CHECK(!zero.try_pop(discard));

    ftl::sf::RingBuffer<int> huge(ftl::sf::kInvalidIndex);
    CHECK(huge.capacity() == 0);
    CHECK(!huge.try_push(1));

    CHECK(Tracked::live == 0);
    {
        ftl::sf::RingBuffer<Tracked> tracked(2);
        CHECK(tracked.try_push(Tracked(1)));
        CHECK(tracked.push_overwrite(Tracked(2)));
        CHECK(tracked.push_overwrite(Tracked(3)));
        CHECK(Tracked::live == 2);
        Tracked trackedOut;
        CHECK(tracked.try_pop(trackedOut));
        CHECK(trackedOut.value == 2);
        CHECK(Tracked::live == 2);
        tracked.clear();
        CHECK(Tracked::live == 1);
    }
    CHECK(Tracked::live == 0);
}

void TestArraySpanOptionalPair() {
    ftl::sf::Array<int, 4> array;
    array.fill(7);
    CHECK(array.size() == 4);
    CHECK(!array.empty());
    for (ftl::sf::usize i = 0; i < 4; ++i) {
        CHECK(array[i] == 7);
    }
    array[1] = 42;
    CHECK(array.front() == 7);
    CHECK(array.back() == 7);
    CHECK(array.at(1) != nullptr && *array.at(1) == 42);
    CHECK(array.at(4) == nullptr);
    CHECK(array.data()[1] == 42);
    int sum = 0;
    for (int value : array) {
        sum += value;
    }
    CHECK(sum == 7 + 42 + 7 + 7);
    ftl::sf::Array<int, 4> arrayCopy(array);
    CHECK(arrayCopy[1] == 42);
    arrayCopy[1] = 0;
    CHECK(array[1] == 42);

    ftl::sf::Span<int> span(array.data(), array.size());
    CHECK(span.size() == 4);
    CHECK(!span.empty());
    CHECK(span[1] == 42);
    CHECK(span.at(4) == nullptr);
    span[2] = 99;
    CHECK(array[2] == 99);
    sum = 0;
    for (int value : span) {
        sum += value;
    }
    CHECK(sum == 7 + 42 + 99 + 7);
    ftl::sf::Span<int> sub = span.subspan(1, 2);
    CHECK(sub.size() == 2);
    CHECK(sub[0] == 42 && sub[1] == 99);
    CHECK(span.subspan(10).empty());
    CHECK(span.subspan(0, 100).size() == 4);
    ftl::sf::ConstSpan<int> constSpan(array.data(), array.size());
    CHECK(constSpan[2] == 99);
    CHECK(constSpan.size() == 4);
    ftl::sf::Span<int> emptySpan;
    CHECK(emptySpan.empty());
    CHECK(emptySpan.at(0) == nullptr);
    CHECK(emptySpan.begin() == emptySpan.end());
    static_assert(std::is_same<ftl::sf::ConstSpan<int>,
                               ftl::sf::Span<const int>>::value,
                  "ConstSpan must be Span<const T>");

    ftl::sf::Optional<int> optional;
    CHECK(!optional.has_value());
    CHECK(!static_cast<bool>(optional));
    CHECK(optional.get() == nullptr);
    optional = 5;
    CHECK(optional.has_value());
    CHECK(static_cast<bool>(optional));
    CHECK(optional.get() != nullptr && *optional.get() == 5);
    CHECK(*optional == 5);
    optional.emplace(9);
    CHECK(*optional == 9);
    ftl::sf::Optional<int> optionalCopy(optional);
    CHECK(optionalCopy.has_value());
    CHECK(*optionalCopy == 9);
    optionalCopy.reset();
    CHECK(!optionalCopy.has_value());
    optionalCopy = optional;
    CHECK(optionalCopy.has_value() && *optionalCopy == 9);
    ftl::sf::Optional<int> optionalMoved(std::move(optionalCopy));
    CHECK(optionalMoved.has_value() && *optionalMoved == 9);
    optionalMoved = std::move(optional);
    CHECK(optionalMoved.has_value() && *optionalMoved == 9);
    ftl::sf::Optional<int> swapA(1);
    ftl::sf::Optional<int> swapB;
    swapA.swap(swapB);
    CHECK(!swapA.has_value());
    CHECK(swapB.has_value() && *swapB == 1);
    swapB.swap(swapA);
    CHECK(swapA.has_value() && !swapB.has_value());

    CHECK(Tracked::live == 0);
    {
        ftl::sf::Optional<Tracked> tracked;
        tracked.emplace(3);
        CHECK(Tracked::live == 1);
        ftl::sf::Optional<Tracked> trackedCopy(tracked);
        CHECK(Tracked::live == 2);
        tracked.reset();
        CHECK(!tracked.has_value());
        CHECK(Tracked::live == 1);
        ftl::sf::Optional<Tracked> trackedMoved(std::move(trackedCopy));
        CHECK(trackedMoved.has_value());
        CHECK(trackedMoved->value == 3);
        CHECK(Tracked::live == 2);
    }
    CHECK(Tracked::live == 0);

    ftl::sf::Pair<int, int> pair(1, 2);
    CHECK(pair.first == 1 && pair.second == 2);
    ftl::sf::Pair<int, int> pair2 = ftl::sf::MakePair(1, 2);
    CHECK(pair == pair2);
    int pairLeft = 5;
    int pairRight = 6;
    ftl::sf::Pair<int, int> pairFromLvalues = ftl::sf::MakePair(pairLeft, pairRight);
    CHECK(pairFromLvalues.first == 5 && pairFromLvalues.second == 6);
    ftl::sf::Pair<int, ftl::sf::String> named(7, "seven");
    CHECK(named.first == 7);
    CHECK(named.second == "seven");
    ftl::sf::Pair<int, ftl::sf::String> otherNamed(8, "eight");
    named.swap(otherNamed);
    CHECK(named.first == 8 && named.second == "eight");
    CHECK(otherNamed.first == 7 && otherNamed.second == "seven");
}

void TestLockedAndMt() {
    static_assert(ftl::sf::IsThreadSafeContainer<ftl::sf::mt::Locked<int>>::value,
                  "Locked must be marked thread-safe");
    static_assert(ftl::sf::IsThreadSafeContainer<ftl::sf::mt::Vector<int>>::value,
                  "mt::Vector must be marked thread-safe");
    static_assert(ftl::sf::IsThreadSafeContainer<ftl::sf::mt::HashMap<int, int>>::value,
                  "mt::HashMap must be marked thread-safe");
    static_assert(!ftl::sf::IsThreadSafeContainer<ftl::sf::Vector<int>>::value,
                  "plain Vector must not be marked thread-safe");
    static_assert(!ftl::sf::IsThreadSafeContainer<ftl::sf::HashMap<int, int>>::value,
                  "plain HashMap must not be marked thread-safe");

    ftl::sf::mt::Locked<int> locked(10);
    CHECK(locked.WithLock([](int& value) {
        value += 5;
        return value;
    }) == 15);
    CHECK(locked.WithLock([](const int& value) {
        return value;
    }) == 15);
    CHECK(locked.TryWithLock([](int& value) {
        value += 1;
    }));
    CHECK(locked.WithLock([](const int& value) {
        return value;
    }) == 16);
    locked.lock();
    CHECK(!locked.TryWithLock([](int&) {}));
    locked.unlock();
    CHECK(locked.WithLock([](const int& value) {
        return value;
    }) == 16);
    CHECK(locked.edit([](int& value) {
        value += 10;
        return value;
    }) == 26);
    CHECK(locked.view([](const int& value) {
        return value;
    }) == 26);
    const ftl::sf::mt::Locked<int>& constLocked = locked;
    CHECK(constLocked.view([](const int& value) {
        return value == 26;
    }));

    ftl::sf::mt::Locked<ftl::sf::String> lockedString("a");
    CHECK(lockedString.WithLock([](ftl::sf::String& text) {
        text += "b";
        return text.size();
    }) == 2);
    CHECK(lockedString.WithLock([](const ftl::sf::String& text) {
        return text == "ab";
    }));
    CHECK(lockedString.edit([](ftl::sf::String& text) {
        text.push_back('c');
        return text.size();
    }) == 3);
    CHECK(lockedString.view([](const ftl::sf::String& text) {
        return text == "abc" && text.Validate();
    }));

    ftl::sf::mt::Vector<int> vector;
    CHECK(vector.empty());
    CHECK(vector.push_back(1));
    int two = 2;
    CHECK(vector.push_back(std::move(two)));
    CHECK(vector.emplace_back(3));
    CHECK(vector.size() == 3);
    CHECK(!vector.empty());
    CHECK(vector.pop_back());
    CHECK(vector.size() == 2);
    CHECK(vector.reserve(16));
    CHECK(vector.capacity() >= 16);
    int sum = 0;
    const ftl::sf::usize observed = vector.WithLock(
        [&sum](const ftl::sf::Vector<int>& data) {
            for (int value : data) {
                sum += value;
            }
            return data.size();
        });
    CHECK(observed == 2);
    CHECK(sum == 3);
    ftl::sf::Vector<int> snapshot = vector.Snapshot();
    CHECK(snapshot.size() == 2);
    CHECK(snapshot[0] == 1 && snapshot[1] == 2);
    CHECK(vector.WithLock([](ftl::sf::Vector<int>& data) {
        return data.push_back(4);
    }));
    CHECK(vector.size() == 3);
    CHECK(vector.TryWithLock([](ftl::sf::Vector<int>& data) {
        data.push_back(5);
    }));
    CHECK(vector.size() == 4);
    CHECK(vector.edit([](ftl::sf::Vector<int>& data) {
        data.push_back(6);
        data[0] = 10;
        return data.size();
    }) == 5);
    CHECK(vector.view([](const ftl::sf::Vector<int>& data) {
        return data.size() == 5 && data[0] == 10 && data[4] == 6;
    }));
    const ftl::sf::mt::Vector<int>& constVector = vector;
    CHECK(constVector.view([](const ftl::sf::Vector<int>& data) {
        return data.size() == 5;
    }));
    vector.clear();
    CHECK(vector.empty());
    ftl::sf::mt::Vector<int> preallocated(32);
    CHECK(preallocated.capacity() >= 32);
    CHECK(preallocated.push_back(7));

    ftl::sf::mt::Vector<int> sortable;
    const int unsorted[] = {9, 1, 5, 3, 7, 2, 8, 4, 6, 0};
    for (int value : unsorted) {
        CHECK(sortable.push_back(value));
    }
    ftl::sort::basic(sortable);
    const ftl::sf::Vector<int> sortedSnapshot = sortable.Snapshot();
    CHECK(sortedSnapshot.size() == 10);
    for (ftl::sf::usize i = 0; i < sortedSnapshot.size(); ++i) {
        CHECK(sortedSnapshot[i] == static_cast<int>(i));
    }
    CHECK(sortable.view([](const ftl::sf::Vector<int>& data) {
        return data.size() == 10 && data[0] == 0 && data[9] == 9;
    }));

    ftl::sf::mt::HashMap<ftl::sf::String, int> sharedMap;
    CHECK(sharedMap.insert("one", 1));
    CHECK(sharedMap.try_insert("two", 2));
    CHECK(!sharedMap.try_insert("two", 3));
    CHECK(sharedMap.contains("one"));
    CHECK(sharedMap.size() == 2);
    int found = 0;
    const bool got = sharedMap.WithLock(
        [&found](const ftl::sf::HashMap<ftl::sf::String, int>& data) {
            const int* value = data.find("two");
            if (value == nullptr) {
                return false;
            }
            found = *value;
            return true;
        });
    CHECK(got);
    CHECK(found == 2);
    ftl::sf::HashMap<ftl::sf::String, int> mapSnapshot = sharedMap.Snapshot();
    CHECK(mapSnapshot.size() == 2);
    CHECK(mapSnapshot.contains("one"));
    CHECK(sharedMap.erase("one"));
    CHECK(!sharedMap.contains("one"));
    CHECK(sharedMap.size() == 1);
    CHECK(sharedMap.TryWithLock([](ftl::sf::HashMap<ftl::sf::String, int>& data) {
        return data.insert("three", 3);
    }));
    CHECK(sharedMap.edit([](ftl::sf::HashMap<ftl::sf::String, int>& data) {
        const bool inserted = data.insert("four", 4);
        int* twoValue = data.find("two");
        if (twoValue != nullptr) {
            *twoValue += 10;
        }
        return inserted ? data.size() : static_cast<ftl::sf::usize>(0);
    }) == 3);
    CHECK(sharedMap.view(
        [](const ftl::sf::HashMap<ftl::sf::String, int>& data) {
            const int* twoValue = data.find("two");
            const int* fourValue = data.find("four");
            return data.size() == 3 && twoValue != nullptr &&
                   *twoValue == 12 && fourValue != nullptr &&
                   *fourValue == 4;
        }));
    const ftl::sf::mt::HashMap<ftl::sf::String, int>& constSharedMap =
        sharedMap;
    CHECK(constSharedMap.view(
        [](const ftl::sf::HashMap<ftl::sf::String, int>& data) {
            return data.size() == 3 && data.contains("four");
        }));
    sharedMap.clear();
    CHECK(sharedMap.empty());
    CHECK(sharedMap.reserve(64));
}

void TestMtVectorConcurrency() {
    ftl::sf::mt::Vector<int> shared;
    constexpr int kProducerCount = 4;
    constexpr int kPerProducer = 2000;
    std::atomic<bool> done{false};
    std::atomic<ftl::sf::u64> observedMax{0};

    ftl::mt::Thread reader([&shared, &done, &observedMax] {
        while (!done.load(std::memory_order_relaxed)) {
            const ftl::sf::usize count = shared.WithLock(
                [&observedMax](const ftl::sf::Vector<int>& data) {
                    const ftl::sf::u64 candidate =
                        static_cast<ftl::sf::u64>(data.size());
                    ftl::sf::u64 current =
                        observedMax.load(std::memory_order_relaxed);
                    while (candidate > current &&
                           !observedMax.compare_exchange_weak(
                               current, candidate,
                               std::memory_order_relaxed)) {
                    }
                    return data.size();
                });
            if (count == 0) {
                ftl::mt::ThisThread::yield();
            }
        }
    });

    ftl::mt::Thread producers[kProducerCount];
    for (int producer = 0; producer < kProducerCount; ++producer) {
        producers[producer] = ftl::mt::Thread(
            [&shared, producer] {
                for (int i = 0; i < kPerProducer; ++i) {
                    (void)shared.push_back(producer * kPerProducer + i);
                }
            });
    }
    for (int producer = 0; producer < kProducerCount; ++producer) {
        producers[producer].join();
    }
    done.store(true, std::memory_order_relaxed);
    reader.join();

    const ftl::sf::usize total =
        static_cast<ftl::sf::usize>(kProducerCount * kPerProducer);
    CHECK(shared.size() == total);
    ftl::sf::Vector<int> snapshot = shared.Snapshot();
    CHECK(snapshot.size() == total);
    ftl::sf::u64 sum = 0;
    for (ftl::sf::usize i = 0; i < snapshot.size(); ++i) {
        sum += static_cast<ftl::sf::u64>(snapshot[i]);
    }
    const ftl::sf::u64 expectedSum =
        static_cast<ftl::sf::u64>(total) * static_cast<ftl::sf::u64>(total - 1) / 2;
    CHECK(sum == expectedSum);
    CHECK(observedMax.load(std::memory_order_relaxed) <=
          static_cast<ftl::sf::u64>(total));
}

void TestMtEditViewConcurrency() {
    {
        ftl::sf::mt::Locked<int> counter(0);
        constexpr int kThreads = 4;
        constexpr int kIterations = 400;
        const ftl::sf::usize total =
            static_cast<ftl::sf::usize>(kThreads) *
            static_cast<ftl::sf::usize>(kIterations);
        std::atomic<bool> done{false};
        ftl::mt::Thread observer([&counter, &done] {
            while (!done.load(std::memory_order_relaxed)) {
                const int value = counter.view(
                    [](const int& current) { return current; });
                CHECK(value >= 0);
                CHECK(static_cast<ftl::sf::usize>(value) <= total);
            }
        });
        ftl::mt::Thread workers[kThreads];
        for (int worker = 0; worker < kThreads; ++worker) {
            workers[worker] = ftl::mt::Thread([&counter] {
                for (int i = 0; i < kIterations; ++i) {
                    const int updated = counter.edit([](int& value) {
                        ++value;
                        return value;
                    });
                    CHECK(updated > 0);
                }
            });
        }
        for (int worker = 0; worker < kThreads; ++worker) {
            workers[worker].join();
        }
        done.store(true, std::memory_order_relaxed);
        observer.join();
        const ftl::sf::usize finalValue = static_cast<ftl::sf::usize>(
            counter.view([](const int& value) { return value; }));
        CHECK(finalValue == total);
        const int incremented = counter.edit([](int& value) {
            value += 1;
            return value;
        });
        CHECK(incremented == static_cast<int>(total) + 1);
        CHECK(counter.view([incremented](const int& value) {
            return value == incremented;
        }));
    }

    {
        ftl::sf::mt::Vector<int> shared;
        CHECK(shared.push_back(0));
        constexpr int kThreads = 4;
        constexpr int kIterations = 300;
        const ftl::sf::usize total =
            1 + static_cast<ftl::sf::usize>(kThreads) *
                    static_cast<ftl::sf::usize>(kIterations);
        std::atomic<bool> done{false};
        ftl::mt::Thread observer([&shared, &done] {
            while (!done.load(std::memory_order_relaxed)) {
                const ftl::sf::usize count = shared.view(
                    [](const ftl::sf::Vector<int>& data) {
                        return data.size();
                    });
                CHECK(count <= total);
            }
        });
        ftl::mt::Thread workers[kThreads];
        for (int worker = 0; worker < kThreads; ++worker) {
            workers[worker] = ftl::mt::Thread([&shared] {
                for (int i = 0; i < kIterations; ++i) {
                    const ftl::sf::usize count = shared.edit(
                        [i](ftl::sf::Vector<int>& data) {
                            const bool ok = data.push_back(i);
                            return ok ? data.size()
                                      : static_cast<ftl::sf::usize>(0);
                        });
                    CHECK(count > 0);
                }
            });
        }
        for (int worker = 0; worker < kThreads; ++worker) {
            workers[worker].join();
        }
        done.store(true, std::memory_order_relaxed);
        observer.join();
        const ftl::sf::usize finalSize = shared.view(
            [](const ftl::sf::Vector<int>& data) { return data.size(); });
        CHECK(finalSize == total);
        CHECK(shared.size() == total);
        CHECK(shared.edit([](ftl::sf::Vector<int>& data) {
            const int before = data[0];
            data[0] = before + 1;
            return data[0] == before + 1;
        }));
        CHECK(shared.view([](const ftl::sf::Vector<int>& data) {
            return data.size() > 1 && data[0] == 1;
        }));
    }

    {
        ftl::sf::mt::HashMap<int, int> shared;
        CHECK(shared.insert(0, 0));
        constexpr int kThreads = 4;
        constexpr int kIterations = 300;
        const ftl::sf::usize total =
            static_cast<ftl::sf::usize>(kThreads) *
            static_cast<ftl::sf::usize>(kIterations);
        std::atomic<bool> done{false};
        ftl::mt::Thread observer([&shared, &done] {
            while (!done.load(std::memory_order_relaxed)) {
                const int value = shared.view(
                    [](const ftl::sf::HashMap<int, int>& data) {
                        const int* current = data.find(0);
                        return current != nullptr ? *current : -1;
                    });
                CHECK(value >= 0);
                CHECK(static_cast<ftl::sf::usize>(value) <= total);
            }
        });
        ftl::mt::Thread workers[kThreads];
        for (int worker = 0; worker < kThreads; ++worker) {
            workers[worker] = ftl::mt::Thread([&shared] {
                for (int i = 0; i < kIterations; ++i) {
                    const int updated = shared.edit(
                        [](ftl::sf::HashMap<int, int>& data) {
                            int* current = data.find(0);
                            if (current == nullptr) {
                                return -1;
                            }
                            *current = *current + 1;
                            return *current;
                        });
                    CHECK(updated > 0);
                }
            });
        }
        for (int worker = 0; worker < kThreads; ++worker) {
            workers[worker].join();
        }
        done.store(true, std::memory_order_relaxed);
        observer.join();
        const int finalValue = shared.view(
            [](const ftl::sf::HashMap<int, int>& data) {
                const int* current = data.find(0);
                return current != nullptr ? *current : -1;
            });
        CHECK(static_cast<ftl::sf::usize>(finalValue) == total);
        CHECK(shared.edit([](ftl::sf::HashMap<int, int>& data) {
            const bool inserted = data.insert(1, 10);
            return inserted ? data.size()
                            : static_cast<ftl::sf::usize>(0);
        }) == 2);
        CHECK(shared.view([](const ftl::sf::HashMap<int, int>& data) {
            const int* added = data.find(1);
            return data.size() == 2 && added != nullptr && *added == 10;
        }));
    }
}

} // namespace

void TestSelfAliasEmplace() {
    // Vector emplace at full capacity must keep self-references valid.
    ftl::sf::Vector<int> vector;
    CHECK(vector.reserve(1));
    CHECK(vector.push_back(42));
    CHECK(vector.size() == 1);
    CHECK(vector.emplace_back(vector[0]));
    CHECK(vector.size() == 2);
    CHECK(vector[0] == 42 && vector[1] == 42);

    // Same for Deque at full capacity.
    ftl::sf::Deque<int> deque;
    CHECK(deque.reserve(8));
    while (deque.size() < deque.capacity()) {
        CHECK(deque.push_back(static_cast<int>(deque.size() + 10)));
    }
    const int dequeFirst = deque[0];
    CHECK(deque.emplace_back(deque[0]));
    CHECK(deque.size() == deque.capacity());
    CHECK(deque[deque.size() - 1] == dequeFirst);

    // Queue/Stack wrappers inherit the aliasing safety.
    ftl::sf::Queue<int> queue;
    CHECK(queue.reserve(8));
    while (queue.size() < queue.capacity()) {
        CHECK(queue.push(static_cast<int>(queue.size() + 1)));
    }
    const int queueFront = queue.front();
    CHECK(queue.emplace(queue.front()));
    CHECK(queue.back() == queueFront);

    ftl::sf::Stack<int> stack;
    CHECK(stack.reserve(1));
    CHECK(stack.push(7));
    CHECK(stack.emplace(stack.top()));
    CHECK(stack.size() == 2 && stack.top() == 7);
    CHECK(Tracked::live == 0);
}

void TestSmartPointersInContainers() {
    ftl::sf::Vector<ftl::sf::UniquePtr<int>> vector;
    CHECK(vector.emplace_back(ftl::sf::make_unique<int>(11)));
    CHECK(vector.push_back(ftl::sf::make_unique<int>(12)));
    CHECK(vector.size() == 2 && *vector[0] == 11 && *vector[1] == 12);

    ftl::sf::List<ftl::sf::UniquePtr<int>> list;
    CHECK(list.emplace_back(ftl::sf::make_unique<int>(21)));
    CHECK(list.push_front(ftl::sf::make_unique<int>(20)));
    CHECK(list.size() == 2 && **list.begin() == 20);

    ftl::sf::HashMap<int, ftl::sf::UniquePtr<int>> map;
    CHECK(map.insert(1, ftl::sf::make_unique<int>(31)));
    CHECK(map.try_insert(2, ftl::sf::make_unique<int>(32)));
    CHECK(map.find(1) != nullptr && **map.find(1) == 31);
    CHECK(map.find(2) != nullptr && **map.find(2) == 32);
    CHECK(!map.try_insert(1, ftl::sf::make_unique<int>(33)));

    ftl::sf::RingBuffer<ftl::sf::UniquePtr<int>> ring(2);
    CHECK(ring.try_push(ftl::sf::make_unique<int>(41)));
    CHECK(ring.try_push(ftl::sf::make_unique<int>(42)));
    CHECK(!ring.try_push(ftl::sf::make_unique<int>(43)));
    CHECK(ring.push_overwrite(ftl::sf::make_unique<int>(44)));
    CHECK(ring.front() != nullptr && **ring.front() == 42);

    ftl::sf::Vector<ftl::sf::SharedPtr<int>> sharedVector;
    ftl::sf::SharedPtr<int> shared = ftl::sf::make_shared<int>(51);
    CHECK(sharedVector.push_back(shared));
    CHECK(shared.use_count() == 2);
    CHECK(*sharedVector[0] == 51);
}

int main() {
    Tracked::live = 0;
    Tracked::constructed = 0;
    Tracked::destroyed = 0;

    std::atomic<ftl::sf::u64> diagnosticCount{0};
    if constexpr (ftl::sf::kDebugDiagnostics) {
        ftl::sf::diag::SetSink(&QuietDiagnosticSink, &diagnosticCount);
    }

    TestVectorBasics();
    TestVectorTracked();
    TestVectorOverAligned();
    TestVectorOverflowAndOom();
    TestString();
    TestDeque();
    TestList();
    TestHashMap();
    TestHashSet();
    TestQueueStack();
    TestRingBuffer();
    TestArraySpanOptionalPair();
    TestLockedAndMt();
    TestMtVectorConcurrency();
    TestMtEditViewConcurrency();

    CHECK(Tracked::live == 0);
    if constexpr (ftl::sf::kDebugDiagnostics) {
        CHECK(diagnosticCount.load(std::memory_order_relaxed) > 0);
    }
    std::printf("sf containers tests passed\n");
    return 0;
}
