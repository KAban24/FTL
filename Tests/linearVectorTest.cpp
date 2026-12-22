#include <cstdio>
#include <cstdlib>

#include "../core/vector.hpp"
#include "../core/string.hpp"

namespace {

int gFailures = 0;

void Check(bool cond, const char* msg, int line) {
    if (!cond) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, msg);
        ++gFailures;
    }
}

#define CHECK(expr) Check((expr), #expr, __LINE__)

struct Tracked {
    static inline int alive = 0;
    static inline int copies = 0;
    static inline int moves = 0;
    int value = 0;
    bool valid = false;

    Tracked() noexcept : value(0), valid(true) { ++alive; }
    explicit Tracked(int v) noexcept : value(v), valid(true) { ++alive; }
    Tracked(const Tracked& other) noexcept : value(other.value), valid(true) {
        ++alive;
        ++copies;
    }
    Tracked(Tracked&& other) noexcept : value(other.value), valid(true) {
        other.value = -999;
        other.valid = false;
        ++alive;
        ++moves;
    }
    Tracked& operator=(const Tracked& other) noexcept {
        if (this != &other) {
            value = other.value;
            valid = true;
            ++copies;
        }
        return *this;
    }
    Tracked& operator=(Tracked&& other) noexcept {
        if (this != &other) {
            value = other.value;
            valid = true;
            other.value = -999;
            other.valid = false;
            ++moves;
        }
        return *this;
    }
    ~Tracked() noexcept {
        valid = false;
        --alive;
    }
    bool operator==(const Tracked& other) const noexcept {
        return value == other.value;
    }
};

void Test2DUniform() {
    ftl::vector<ftl::vector<int>> grid;
    CHECK(grid.empty());
    CHECK(grid.isUniform());
    CHECK(grid.layoutMode() == ftl::linearLayoutMode::empty);

    CHECK(grid.resize(4, 5));
    CHECK(grid.size() == 4);
    CHECK(grid.uniformCols() == 5);
    CHECK(grid.linearSize() == 20);
    CHECK(grid.isUniform());
    CHECK(grid.layoutMode() == ftl::linearLayoutMode::uniform);

    int* base = grid.linearData();
    CHECK(base != nullptr);
    for (ftl::Size r = 0; r < 4; ++r) {
        CHECK(grid[r].size() == 5);
        CHECK(grid[r].data() == base + r * 5);
        for (ftl::Size c = 0; c < 5; ++c) {
            CHECK(grid[r][c] == 0);
            grid[r][c] = static_cast<int>(r * 100 + c);
        }
    }
    CHECK(grid(2, 3) == 203);
    CHECK(grid.at(2, 3) != nullptr && *grid.at(2, 3) == 203);
    CHECK(grid.at(4, 0) == nullptr);
    CHECK(grid.at(0, 5) == nullptr);

    ftl::vector<int> extraRow;
    for (int i = 0; i < 5; ++i) {
        CHECK(extraRow.push_back(400 + i));
    }
    CHECK(grid.push_back(extraRow));
    CHECK(grid.isUniform());
    CHECK(grid.size() == 5);
    CHECK(grid.linearSize() == 25);
    CHECK(grid(4, 4) == 404);
}

void Test2DRaggedAndCompact() {
    ftl::vector<ftl::vector<int>> g;
    CHECK(g.resize(3, 2, 7));
    CHECK(g.isUniform());

    CHECK(g[0].push_back(99));
    CHECK(!g.isUniform());
    CHECK(g.layoutMode() == ftl::linearLayoutMode::ragged);
    CHECK(g[0].size() == 3);
    CHECK(g[0][0] == 7 && g[0][1] == 7 && g[0][2] == 99);
    CHECK(g[1].size() == 2 && g[1][0] == 7 && g[1][1] == 7);
    CHECK(g[2].size() == 2 && g[2][0] == 7 && g[2][1] == 7);

    for (int i = 0; i < 12; ++i) {
        CHECK(g[1].push_back(100 + i));
    }
    CHECK(g[1].size() == 14);
    CHECK(g[0][2] == 99);
    CHECK(g[2][0] == 7 && g[2][1] == 7);

    // Self-aliasing checks.
    CHECK(g.push_back(g[0]));
    CHECK(g.size() == 4);
    CHECK(g[3] == g[0]);
    CHECK(g[0].push_back(g[1][5]));
    CHECK(g[0].back() == 103);
    g[2] = g[1];
    CHECK(g[2] == g[1]);

    // Equalize lengths and verify compact demotes back to Uniform.
    CHECK(g[0].resize(4, 1));
    CHECK(g[1].resize(4, 2));
    CHECK(g[2].resize(4, 3));
    CHECK(g[3].resize(4, 4));
    CHECK(g.compact());
    CHECK(g.isUniform());
    CHECK(g.uniformCols() == 4);
    CHECK(g.linearSize() == 16);
    CHECK(g[0].data() + 4 == g[1].data());
    CHECK(g[1].data() + 4 == g[2].data());
    CHECK(g[2].data() + 4 == g[3].data());
}

void Test3DUniformAndRagged() {
    ftl::vector<ftl::vector<ftl::vector<int>>> cube(2, 3, 4);
    CHECK(cube.isUniform());
    CHECK(cube.linearSize() == 24);
    int val = 1;
    for (ftl::Size z = 0; z < 2; ++z) {
        for (ftl::Size y = 0; y < 3; ++y) {
            for (ftl::Size x = 0; x < 4; ++x) {
                cube[z][y][x] = val++;
            }
        }
    }
    CHECK(cube(1, 2, 3) == 24);
    CHECK(cube.at(2, 0, 0) == nullptr);
    CHECK(cube.at(0, 0, 0) != nullptr && *cube.at(0, 0, 0) == 1);

    CHECK(cube[0][1].push_back(777));
    CHECK(!cube.isUniform());
    CHECK(cube[0][1].size() == 5);
    CHECK(cube[0][1][4] == 777);
    CHECK(cube[1][2][3] == 24);

    CHECK(cube[0][1].pop_back());
    CHECK(cube.compact());
    CHECK(cube.isUniform());
    CHECK(cube.linearSize() == 24);
    CHECK(cube(1, 2, 3) == 24);

    ftl::linearVector<int, 3> aliasCube;
    CHECK(aliasCube.resize(2, 2, 2, 5));
    CHECK(aliasCube(1, 1, 1) == 5);
}

void TestNonTrivialLifetime() {
    Tracked::alive = 0;
    {
        ftl::vector<ftl::vector<Tracked>> g;
        CHECK(g.resize(3, 2, Tracked(42)));
        CHECK(Tracked::alive == 6);
        CHECK(g[0].push_back(Tracked(99)));
        CHECK(Tracked::alive == 7);
        CHECK(g[1].push_back(Tracked(123)));
        CHECK(Tracked::alive == 8);

        ftl::vector<ftl::vector<Tracked>> copy = g;
        CHECK(copy == g);
        CHECK(Tracked::alive == 16);

        ftl::vector<ftl::vector<Tracked>> moved = ftl::Move(copy);
        CHECK(moved == g);
        CHECK(Tracked::alive == 16);

        CHECK(moved.compact());
        CHECK(moved == g);
        CHECK(Tracked::alive == 16);
    }
    CHECK(Tracked::alive == 0);
    CHECK(Tracked::copies >= 0 && Tracked::moves >= 0);

    ftl::vector<ftl::vector<ftl::string>> sg;
    CHECK(sg.push_back());
    CHECK(sg[0].push_back(ftl::string("hello_long_heap_string_0123456789")));
    CHECK(sg.push_back());
    CHECK(sg[1].push_back(ftl::string("world")));
    CHECK(sg[0][0] == "hello_long_heap_string_0123456789");
    CHECK(sg[1][0] == "world");
    CHECK(sg.compact());
    CHECK(sg[0][0] == "hello_long_heap_string_0123456789");
}

} // namespace

int main() {
    Test2DUniform();
    Test2DRaggedAndCompact();
    Test3DUniformAndRagged();
    TestNonTrivialLifetime();
    if (gFailures != 0) {
        std::fprintf(stderr, "linearVectorTest FAILED (%d errors)\n", gFailures);
        return 1;
    }
    std::printf("linearVectorTest PASS\n");
    return 0;
}
