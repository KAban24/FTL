#include "time.hpp"

extern "C" int main() {
    const ftl::Uint64 first = ftl::time::now_ns();
    const ftl::Uint64 second = ftl::time::now_ns();
    return first <= second ? 0 : 1;
}
