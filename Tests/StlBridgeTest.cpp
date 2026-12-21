#include "Bridge/StlBridge.hpp"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <list>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace {

int gFailures = 0;

void CheckImpl(bool condition, const char* expression, int line) noexcept {
    if (!condition) {
        ++gFailures;
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
    }
}

#define CHECK(condition) CheckImpl(static_cast<bool>(condition), #condition, __LINE__)

void TestStrings() {
    const std::string shortText = "ftl-bridge";
    const ftl::string ftlShort = ftl::bridge::toFtl(shortText);
    CHECK(ftlShort.size() == shortText.size());
    CHECK(std::memcmp(ftlShort.data(), shortText.data(), shortText.size()) == 0);
    CHECK(ftl::bridge::toStl(ftlShort) == shortText);

    std::string binary("ab\0cd\0ef", 8);
    ftl::string ftlBinary = ftl::bridge::toFtl(binary);
    CHECK(ftlBinary.size() == binary.size());
    std::string back = ftl::bridge::toStl(ftlBinary);
    CHECK(back.size() == binary.size());
    CHECK(back == binary);

    std::string longText(4096, 'x');
    longText[0] = 'A';
    longText[4095] = 'Z';
    ftl::string ftlLong = ftl::bridge::toFtl(longText);
    CHECK(ftlLong.size() == longText.size());
    CHECK(ftl::bridge::toStl(ftlLong) == longText);

    CHECK(ftl::bridge::toFtl(static_cast<const char*>(nullptr)).empty());
    CHECK(ftl::bridge::toFtl(std::string_view("view")).size() == 4);
    std::string_view view = ftl::bridge::viewStl(ftlLong);
    CHECK(view.size() == ftlLong.size());
    CHECK(view.front() == 'A' && view.back() == 'Z');
    const ftl::span<const char> ftlView = ftl::bridge::viewFtl(binary);
    CHECK(ftlView.size() == binary.size());
    CHECK(ftlView[2] == '\0');

    std::string movedFrom = "move-me";
    ftl::string moved = ftl::bridge::moveToFtl(std::move(movedFrom));
    CHECK(movedFrom.empty());
    CHECK(ftl::bridge::toStl(moved) == "move-me");
    std::string movedBack = ftl::bridge::moveToStl(std::move(moved));
    CHECK(movedBack == "move-me");
    CHECK(moved.empty());
}

void TestVectors() {
    std::vector<int> source{1, 2, 3, 4, 5};
    ftl::vector<int> ftlValues = ftl::bridge::toFtl(source);
    CHECK(ftlValues.size() == source.size());
    CHECK(ftlValues[0] == 1 && ftlValues[4] == 5);
    std::vector<int> output = ftl::bridge::toStl(ftlValues);
    CHECK(output == source);
    const auto view = ftl::bridge::viewFtl(source);
    CHECK(view.size() == source.size() && view[2] == 3);
    const auto stlView = ftl::bridge::viewStl(ftlValues);
    CHECK(stlView.size() == ftlValues.size() && stlView[3] == 4);
    auto mutableView = ftl::bridge::mutableViewStl(ftlValues);
    mutableView[0] = 42;
    CHECK(ftlValues[0] == 42);
    std::vector<int> source2{9, 8, 7, 6};
    ftl::vector<int> moved = ftl::bridge::moveToFtl(std::move(source2));
    CHECK(moved.size() == 4 && moved[0] == 9);
    CHECK(source2.empty());
    std::vector<int> movedBack = ftl::bridge::moveToStl(std::move(moved));
    CHECK(movedBack.size() == 4 && movedBack[3] == 6);
    CHECK(moved.empty());
    std::vector<int> empty;
    CHECK(ftl::bridge::toFtl(empty).empty());
    CHECK(ftl::bridge::toStl(ftl::vector<int>()).empty());
    std::vector<std::string> names{"alpha", std::string("b\0eta", 4)};
    ftl::vector<ftl::string> ftlNames = ftl::bridge::toFtl(names);
    CHECK(ftlNames.size() == 2);
    CHECK(ftlNames[0].size() == 5 && ftlNames[1].size() == 4);
    std::vector<std::string> namesBack = ftl::bridge::toStl(ftlNames);
    CHECK(namesBack == names);
}

void TestArraysAndSpans() {
    const std::array<int, 4> stdArray{{3, 6, 9, 12}};
    ftl::array<int, 4> ftlArray = ftl::bridge::toFtl(stdArray);
    CHECK(ftlArray[0] == 3 && ftlArray[3] == 12);
    auto round = ftl::bridge::toStl(ftlArray);
    CHECK(round == stdArray);
    const int cArray[3] = {7, 8, 9};
    ftl::array<int, 3> fromC = ftl::bridge::toFtl(cArray);
    CHECK(fromC[2] == 9);
    const auto ftlView = ftl::bridge::viewFtl(stdArray);
    CHECK(ftlView.size() == 4 && ftlView[1] == 6);
    const auto stlView = ftl::bridge::viewStl(ftlArray);
    CHECK(stlView.size() == 4 && stlView[2] == 9);
    std::array<int, 3> stdInput{{1, 2, 3}};
    std::span<int> mutableStdSpan(stdInput);
    ftl::span<const int> ftlMutableSpan =
        ftl::bridge::viewFtl(mutableStdSpan);
    CHECK(ftlMutableSpan.size() == 3 && ftlMutableSpan[0] == 1);
    std::span<const int> stdSpan(stdInput);
    ftl::span<const int> ftlSpan = ftl::bridge::viewFtl(stdSpan);
    CHECK(ftlSpan.size() == 3 && ftlSpan[0] == 1);
    const int* pointer = ftlSpan.data();
    ftl::span<const int> copy(pointer, ftlSpan.size());
    std::span<const int> converted = ftl::bridge::viewStl(copy);
    CHECK(converted.size() == 3 && converted[2] == 3);
}

void TestSequenceAndOptional() {
    std::deque<int> stdDeque{4, 5, 6};
    ftl::deque<int> ftlDeque = ftl::bridge::toFtl(stdDeque);
    CHECK(ftlDeque.size() == 3 && ftlDeque[0] == 4 && ftlDeque[2] == 6);
    std::deque<int> roundDeque = ftl::bridge::toStl(ftlDeque);
    CHECK(roundDeque == stdDeque);

    std::list<int> stdList{7, 8, 9};
    ftl::list<int> ftlList = ftl::bridge::toFtl(stdList);
    CHECK(ftlList.size() == 3);
    std::list<int> roundList = ftl::bridge::toStl(ftlList);
    CHECK(roundList == stdList);

    std::optional<int> emptyOptional;
    CHECK(!ftl::bridge::toFtl(emptyOptional).has_value());
    std::optional<int> valueOptional(77);
    ftl::optional<int> ftlOptional = ftl::bridge::toFtl(valueOptional);
    CHECK(ftlOptional.has_value() && *ftlOptional.get() == 77);
    std::optional<int> roundOptional = ftl::bridge::toStl(ftlOptional);
    CHECK(roundOptional.has_value() && *roundOptional == 77);
}

void TestMaps() {
    std::map<int, int> ordered{{1, 10}, {2, 20}, {3, 30}};
    ftl::hashMap<int, int> ftlMap = ftl::bridge::toFtlMap(ordered);
    CHECK(ftlMap.size() == 3);
    const int* found = ftlMap.find(2);
    CHECK(found != nullptr && *found == 20);
    std::map<int, int> backOrdered =
        ftl::bridge::toStlMapAs<std::map<int, int>>(ftlMap);
    CHECK(backOrdered == ordered);
    std::unordered_map<int, int> unordered = ftl::bridge::toStlMap(ftlMap);
    CHECK(unordered.size() == 3 && unordered[3] == 30);

    std::unordered_map<uint64_t, uint64_t> stdHash{{1, 11}, {2, 22}};
    ftl::hashMap<uint64_t, uint64_t> ftlHash = ftl::bridge::toFtlMap(stdHash);
    CHECK(ftlHash.size() == 2);
    const uint64_t* value = ftlHash.find(2);
    CHECK(value != nullptr && *value == 22);
    std::unordered_map<uint64_t, uint64_t> backHash =
        ftl::bridge::toStlMap(ftlHash);
    CHECK(backHash == stdHash);

    std::unordered_map<std::string, int> stringMap{{"one", 1}, {"two", 2}};
    ftl::hashMap<ftl::string, int> ftlStringMap =
        ftl::bridge::toFtlMap(stringMap);
    CHECK(ftlStringMap.size() == 2);
    const int* foundString = ftlStringMap.find(ftl::bridge::toFtl("two"));
    CHECK(foundString != nullptr && *foundString == 2);
    std::map<std::string, int> orderedStrings{{"a", 1}, {"b", 2}};
    auto ftlOrderedStrings = ftl::bridge::toFtlMap(orderedStrings);
    CHECK(ftlOrderedStrings.size() == 2);
    std::string binaryKey("k\0ey", 4);
    ftlStringMap.insert(ftl::bridge::toFtl(binaryKey), 9);
    const auto unorderedStrings = ftl::bridge::toStlMap(ftlStringMap);
    CHECK(unorderedStrings.size() == 3);
    CHECK(unorderedStrings.at(std::string("k\0ey", 4)) == 9);
    const auto mapStrings =
        ftl::bridge::toStlMapAs<std::map<std::string, int>>(ftlStringMap);
    CHECK(mapStrings.size() == 3);
    CHECK(mapStrings.at(std::string("k\0ey", 4)) == 9);
}

void TestTypeTraits() {
    static_assert(std::is_same_v<decltype(ftl::bridge::toFtl(std::string{})),
                                 ftl::string>);
    static_assert(std::is_same_v<decltype(ftl::bridge::toFtl(std::vector<int>{})),
                                 ftl::vector<int>>);
    static_assert(std::is_same_v<decltype(ftl::bridge::toStl(ftl::string{})),
                                 std::string>);
    static_assert(std::is_same_v<decltype(ftl::bridge::toStl(ftl::vector<int>{})),
                                 std::vector<int>>);
    static_assert(std::is_same_v<decltype(ftl::bridge::toFtl(std::array<int, 2>{})),
                                 ftl::array<int, 2>>);
    static_assert(std::is_same_v<decltype(ftl::bridge::toStl(ftl::array<int, 2>{})),
                                 std::array<int, 2>>);
}

} // namespace

int main() {
    TestStrings();
    TestVectors();
    TestArraysAndSpans();
    TestSequenceAndOptional();
    TestMaps();
    TestTypeTraits();
    if (gFailures != 0) {
        std::fprintf(stderr, "StlBridgeTest failures: %d\n", gFailures);
        return 1;
    }
    std::printf("[ OK ] StlBridgeTest\n");
    return 0;
}
