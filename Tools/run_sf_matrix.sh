#!/bin/sh
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
OUT=${FTL_SF_MATRIX_OUT:-${TMPDIR:-/tmp}/ftl-sf-matrix}
GCC=${CXX_GCC:-g++}
CLANG=${CXX_CLANG:-clang++}
mkdir -p "$OUT"
STRICT="-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Wcast-align -Wdouble-promotion -Wformat=2 -Werror"
COMMON="-std=c++20 -fno-exceptions -fno-rtti -I$ROOT"

build_and_run() {
    local cxx=$1
    local tier=$2
    local build=$3
    local tag
    local flags
    local level
    local log
    tag=$(basename "$cxx")
    flags="-O2"
    if [ "$build" = "Debug" ]; then
        flags="-O1 -g"
    else
        flags="-O2 -DNDEBUG"
    fi
    if [ "$tier" = "CORE" ]; then
        (cd "$ROOT" && "$cxx" $COMMON $STRICT $flags -DSF_MATRIX_CORE \
            Tests/SfMatrix.cpp allocator.cpp mt.cpp -pthread -ldl \
            -o "$OUT/sf_matrix_${tag}_${tier}_${build}")
    else
        level=$(printf '%s' "$tier" | tr 'a-z' 'A-Z')
        (cd "$ROOT" && "$cxx" $COMMON $STRICT $flags \
            -DSF_SAFETY_LEVEL=SF_SAFETY_LEVEL_${level} \
            Tests/SfMatrix.cpp allocator.cpp mt.cpp contract.cpp diagnostics.cpp \
            -pthread -ldl -o "$OUT/sf_matrix_${tag}_${tier}_${build}")
    fi
    echo "=== SF matrix $tag $tier $build ==="
    log="$OUT/sf_matrix_${tag}_${tier}_${build}.log"
    if ! "$OUT/sf_matrix_${tag}_${tier}_${build}" >"$log" 2>&1; then
        cat "$log"
        return 1
    fi
    cat "$log"
}

for build in Debug Release; do
    for tier in CORE LIGHT MEDIUM HARD; do
        build_and_run "$GCC" "$tier" "$build"
    done
done
for build in Release; do
    for tier in CORE HARD; do
        if command -v "$CLANG" >/dev/null 2>&1; then
            build_and_run "$CLANG" "$tier" "$build"
        fi
    done
done
echo "SF MATRIX PASS"
