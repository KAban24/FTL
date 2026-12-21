// FTL core quickstart: Python-like feel with C++20 speed.
// FTL core quickstart: питоновская простота со скоростью C++20.

#include "ftl.hpp"

int main() {
    ftl::print("FTL — Freestanding Template Library (core release)");

    ftl::vector<int> values;
    for (int i = 1; i <= 8; ++i) {
        values.push_back(i * i);
    }
    ftl::print("values[7] =", values[7]);

    ftl::string text = ftl::conv::ToString(values[7]);
    int parsed = 0;
    const bool ok = ftl::conv::TryParse<int>(text.c_str(), &parsed);
    ftl::print("converted:", text.c_str(), "parsed:", parsed, "ok:", ok);

    ftl::rng::Random engine(42u);
    uint32_t die = engine.RangeU32(1u, 6u);
    ftl::random<uint16_t> cords(42u);
    uint16_t cord = cords.gen(0, 100);
    ftl::print("die =", die, "cord =", cord, "token =",
               ftl::rng::TokenString(16).c_str());

    ftl::time::sleep::nano(100u);
    ftl::time::sleep::milli(1u);
    ftl::print("hello from ftl::time::sleep::nano(100)");
    return 0;
}
