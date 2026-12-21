#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"
TMPDIR=${TMPDIR:-/tmp/ftl}
mkdir -p "$TMPDIR"

FORBIDDEN='^'"$ROOT"'/(config|contract|diagnostics|checks|alloc|ptr|container_base|vector|string|deque|list|map|set|queue|stack|ring_buffer|array|span|optional|pair|locked|clock|scheduler|parallel|network|reactor|network_codec|ftl_sf)\.hpp$'

PROBE="$TMPDIR/ftl_core_audit_probe.cpp"
cat >"$PROBE" <<'EOF'
#include "ftl.hpp"
#include "core/concurrency.hpp"
int main() {
    ftl::vector<int> v;
    v.push_back(42);
    ftl::string s = ftl::conv::ToString(v[0]);
    ftl::hashMap<ftl::string, int> m;
    m.insert(s, 7);
    ftl::rng::Random rng(123u);
    const ftl::Uint32 r = rng.RangeU32(1u, 6u);
    ftl::random<ftl::Uint16> cords(123u);
    const ftl::Uint16 cord = cords.gen(0, 100);
    ftl::mt::Counter<ftl::Uint64> counter(1u);
    counter.inc();
    ftl::mt::Flag flag;
    flag.set(true);
    ftl::time::sleep::nano(100u);
    ftl::net::ByteSpan span;
    (void)span;
    ftl::crypto::Sha256 hash;
    (void)hash;
    return (m.size() == 1 && r >= 1u && r <= 6u && cord <= 100 &&
            counter.get() == 2u && flag.get()) ? 0 : 1;
}
EOF

for CXX in g++ clang++; do
    if ! command -v "$CXX" >/dev/null 2>&1; then
        continue
    fi
    DEPS="$TMPDIR/ftl_core_audit_${CXX}.d"
    "$CXX" -std=c++20 -O2 -DNDEBUG -fno-exceptions -fno-rtti \
        -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow \
        -Wcast-align -Wdouble-promotion -Wformat=2 -Werror \
        -I"$ROOT" -M "$PROBE" > "$DEPS"
    if grep -E "$FORBIDDEN" "$DEPS" | grep -q .; then
        echo "FAIL: core umbrella pulls SF headers ($CXX):" >&2
        grep -E "$FORBIDDEN" "$DEPS" >&2
        exit 1
    fi
    FORBIDDEN_MACHINERY='^'"$ROOT"'/(config|contract|diagnostics|checks|alloc|container_base|scheduler|parallel|clock)\.hpp$'
    if grep -E "$FORBIDDEN_MACHINERY" "$DEPS" | grep -q .; then
        echo "FAIL: core dependency graph includes SF machinery ($CXX)" >&2
        grep -E "$FORBIDDEN_MACHINERY" "$DEPS" >&2
        exit 1
    fi
    if grep -nE '\bstd::|#include <(cstring|cstdio|cstdlib|cstdint|cstddef|type_traits|utility|limits|atomic|chrono|new|source_location|concepts|thread|string|vector|map|span|optional)>' \
        "$ROOT/core"/*.hpp "$ROOT/random.hpp" "$ROOT/convert.hpp" "$ROOT/time.hpp" "$ROOT/math"/*.hpp >/dev/null 2>&1; then
        echo "FAIL: std/CRT header or std:: in core headers" >&2
        exit 1
    fi
    BIN="$TMPDIR/ftl_core_audit_${CXX}"
    "$CXX" -std=c++20 -O2 -DNDEBUG -fno-exceptions -fno-rtti \
        -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow \
        -Wcast-align -Wdouble-promotion -Wformat=2 -Werror \
        -I"$ROOT" "$PROBE" "$ROOT/allocator.cpp" "$ROOT/mt.cpp" \
        -pthread -ldl -o "$BIN"
    "$BIN"
    if nm -C "$BIN" 2>/dev/null | grep -E 'contract::|diagnostics\.cpp|::diag::|HandleFailure|SoftFailure|AllocBytes|FreeBytes' | grep -q .; then
        echo "FAIL: core probe links SF symbols ($CXX)" >&2
        exit 1
    fi
done

echo "Core no-SF audit passed"
