#include "types.hpp"
#include "core/vector.hpp"
#include "core/string.hpp"
#include "core/hash_map.hpp"
#include "core/ring_buffer.hpp"
#include "core/network.hpp"
#include "time.hpp"
#include "entry.hpp"

namespace {

using namespace ftl;

Uint64 RunFreestandingProbe() noexcept {
    vector<Uint32> values;
    Uint64 checksum = 0xCBF29CE484222325ull;
    for (Uint32 i = 0; i < 4096u; ++i) {
        if (!values.push_back(i * 2654435761u)) {
            return 0;
        }
    }
    string label("ftl-freestanding");
    (void)label.append("-probe");
    hashMap<string, Uint32> table;
    for (Uint32 i = 0; i < 256u; ++i) {
        string key("k");
        (void)key.push_back(static_cast<char>('a' + (i % 26u)));
        (void)table.insert(key, i * 7u + 1u);
    }
    ringBuffer<Uint32> ring(64u);
    for (Uint32 i = 0; i < 64u; ++i) {
        (void)ring.try_push(i);
    }
    Uint32 popped = 0;
    for (Uint32 i = 0; i < 32u; ++i) {
        if (ring.try_pop(popped)) {
            checksum ^= popped;
            checksum *= 1099511628211ull;
        }
    }
    const char* text = "ftl-freestanding-crc32";
    const Uint32 crc = net::Crc32(net::ByteSpan(
        reinterpret_cast<const Uint8*>(text), cstr::Len(text)));
    checksum ^= static_cast<Uint64>(crc);
    for (Size i = 0; i < values.size(); ++i) {
        checksum ^= values[i];
        checksum *= 1099511628211ull;
    }
    for (auto it = table.begin(); it != table.end(); ++it) {
        checksum ^= it->value;
        checksum *= 1099511628211ull;
    }
    checksum ^= static_cast<Uint64>(label.size());
    checksum ^= static_cast<Uint64>(::ftl::time::now_ns() != 0u);
    return checksum;
}

} // namespace

int FreestandingProbeMain(int, char**) {
    const ftl::Uint64 first = RunFreestandingProbe();
    const ftl::Uint64 second = RunFreestandingProbe();
    return (first != 0u && first == second) ? 0 : 1;
}

extern "C" int main(int argc, char** argv) {
    return FreestandingProbeMain(argc, argv);
}
