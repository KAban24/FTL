#include "types.hpp"
#include "memory.hpp"
#include "core/vector.hpp"
#include "core/string.hpp"
#include "core/hash_map.hpp"
#include "core/ring_buffer.hpp"
#include "core/clock.hpp"
#include "algorithms.hpp"
#include "random.hpp"
#include "time.hpp"
#include "math/math.hpp"
#include "entry.hpp"

using namespace ftl;

extern "C" Uint64 FtlPortabilityProbe() {
    vector<Uint32> values;
    for (Uint32 i = 0; i < 16u; ++i) {
        if (!values.push_back(i * 2654435761u)) {
            return 0;
        }
    }
    string text("ftl-portability");
    (void)text.push_back('-');
    (void)text.append("probe");
    hashMap<string, Uint32> table;
    (void)table.insert(text, 7u);
    ringBuffer<Uint32> ring(32u);
    (void)ring.try_push(11u);
    Uint32 popped = 0;
    (void)ring.try_pop(popped);
    Uint32 sortable[8] = {7u, 3u, 5u, 1u, 8u, 2u, 6u, 4u};
    Sort(sortable, 8u);
    ftl::random<Uint32> rng(42u);
    const Uint32 roll = rng.gen(1u, 6u);
    return static_cast<Uint64>(values.size()) +
           static_cast<Uint64>(text.size()) +
           static_cast<Uint64>(table.size()) + popped + sortable[0] + roll +
           static_cast<Uint64>(time::now_ns() != 0u);
}
