#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"

FILES=$(find . -type f \( -name '*.hpp' -o -name '*.cpp' \) \
    -not -path './Tests/*' -not -path './Bridge/*' -not -path './.git/*' | sort)
if grep -RInE '#[[:space:]]*include[[:space:]]*[<"].*(Bridge/|StlBridge)' $FILES; then
    echo "FAIL: library/application code includes the opt-in Bridge header" >&2
    exit 1
fi

if grep -n 'std::' $FILES; then
    echo "FAIL: std:: found in library files" >&2
    exit 1
fi

FORBIDDEN='#include <(type_traits|utility|new|limits|atomic|chrono|source_location|concepts|thread|cstddef|cstdint|cstring|cstdio|cstdlib|cwchar|climits|cerrno|csignal|cmath|cfloat|cassert|cctype|cinttypes|algorithm|memory|vector|string|array|span|optional|variant|tuple|functional|initializer_list|iterator|numeric|random|bit|compare|ranges|format|string_view|mutex|condition_variable|semaphore|future|latch|barrier|shared_mutex|filesystem|iostream|sstream|fstream|iomanip|system_error|exception|stdexcept|typeinfo|typeindex|any|charconv|ratio|numbers|coroutine|stacktrace|expected|print|spanstream|syncstream|stdfloat|stdatomic|threads)>'
if grep -nE "$FORBIDDEN" $FILES; then
    echo "FAIL: forbidden standard header in library files" >&2
    exit 1
fi

TMPDIR=${TMPDIR:-/tmp/ftl}
mkdir -p "$TMPDIR"
TU="$TMPDIR/ftl_no_stl_core.cpp"
cat >"$TU" <<'EOF'
#include "types.hpp"
#include "traits.hpp"
#include "utility.hpp"
#include "placement.hpp"
#include "limits.hpp"
#include "atomic.hpp"
#include "concepts.hpp"
#include "source_location.hpp"
#include "memory.hpp"
#include "cstr.hpp"
#include "sys.hpp"
#include "fmt.hpp"
#include "core/concurrency.hpp"
using namespace ftl;
extern "C" int FtlCoreProbe() {
    Atomic<Uint32> value{1};
    (void)value.fetch_add(2, MemoryOrder::Relaxed);
    char out[32];
    fmt::TextBuilder builder(out, sizeof(out));
    builder.AppendDouble(1.5);
    return static_cast<int>(builder.Length() + value.Load());
}
extern "C" int FtlConcurrencyProbe(int* data, size_t count) {
    int sum = 0;
    mt::slice values(data, count);
    values.for_each([&sum](int& value) noexcept { sum += value; });
    return sum + static_cast<int>(mt::DefaultThreadPool().workers());
}
EOF

for CXX in g++ clang++; do
    if command -v "$CXX" >/dev/null 2>&1; then
        OBJ="$TMPDIR/ftl_no_stl_core_${CXX}.o"
        "$CXX" -std=c++20 -O2 -ffreestanding -fno-exceptions -fno-rtti \
            -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow \
            -Wcast-align -Wdouble-promotion -Wformat=2 -Werror \
            -I"$ROOT" -c "$TU" -o "$OBJ"
        UNDEFINED=$(nm -u "$OBJ" | awk '{print $2}' | grep -vE '^(ftl|_ZN3ftl|_ZNK3ftl|_Z3ftl|_ZTHN3ftl|_GLOBAL_OFFSET_TABLE_|__)' || true)
        if [ -n "$UNDEFINED" ]; then
            echo "FAIL: freestanding core object ($CXX) references: $UNDEFINED" >&2
            exit 1
        fi
        FORBIDDEN_UNDEF=$(nm -uC "$OBJ" | grep -E '__cxa_|__dso_handle|__gxx_personality|_Unwind' || true)
        if [ -n "$FORBIDDEN_UNDEF" ]; then
            echo "FAIL: freestanding core object ($CXX) has CRT runtime refs:" >&2
            echo "$FORBIDDEN_UNDEF" >&2
            exit 1
        fi
    fi
done

"${CXX:-g++}" -std=c++20 -O2 -fno-exceptions -fno-rtti \
    -Wall -Wextra -Wpedantic -Werror -I"$ROOT" \
    "$ROOT/Tests/NoStlTest.cpp" -o "$TMPDIR/ftl_no_stl_test"
"$TMPDIR/ftl_no_stl_test"
echo "NoStl audit passed"
