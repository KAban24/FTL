#!/bin/sh
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
OUT=${FTL_SIMD_MATRIX_OUT:-${TMPDIR:-/tmp}/ftl-simd-matrix}
GCC=${CXX_GCC:-g++}
CLANG=${CXX_CLANG:-clang++}
JOBS=${FTL_SIMD_JOBS:-$(nproc 2>/dev/null || echo 4)}
mkdir -p "$OUT"

if command -v ninja >/dev/null 2>&1; then
    GEN="-G Ninja"
else
    GEN=""
fi

TARGETS="core_containers_test core_network_test core_crypto_test \
math_core_geo_test math_test simd_fun_test crypto_vector_test string_test \
algorithms_test no_stl_test forensics_test safety_test soft_contain_test"
TEST_RE='^(core_containers_test|core_network_test|core_crypto_test|math_core_geo_test|math_test|simd_fun_test|crypto_vector_test|string_test|algorithms_test|no_stl_test|forensics_test|safety_test|soft_contain_test)$'

for pair in "$GCC:gcc" "$CLANG:clang"; do
    cxx=${pair%%:*}
    tag=${pair##*:}
    if ! command -v "$cxx" >/dev/null 2>&1; then
        echo "SIMD_MATRIX compiler=$tag status=SKIP"
        continue
    fi
    for level in SCALAR SSE2 AVX2; do
        bdir="$OUT/${tag}_${level}"
        echo "=== SIMD matrix $tag $level ==="
        cmake -S "$ROOT" -B "$bdir" $GEN \
            -DCMAKE_BUILD_TYPE=Release \
            -DCMAKE_CXX_COMPILER="$cxx" \
            -DFTL_SIMD_LEVEL="$level" \
            -DFTL_BUILD_TESTS=ON \
            -DFTL_BUILD_EXAMPLES=OFF \
            -DFTL_BUILD_BENCHMARKS=OFF \
            >"$OUT/${tag}_${level}_cfg.log" 2>&1 \
            || { echo "SIMD_MATRIX compiler=$tag level=$level status=FAIL (configure)"; tail -60 "$OUT/${tag}_${level}_cfg.log"; exit 1; }
        cmake --build "$bdir" -j"$JOBS" --target $TARGETS \
            >"$OUT/${tag}_${level}_build.log" 2>&1 \
            || { echo "SIMD_MATRIX compiler=$tag level=$level status=FAIL (build)"; tail -80 "$OUT/${tag}_${level}_build.log"; exit 1; }
        ctest --test-dir "$bdir" --output-on-failure -R "$TEST_RE" -j"$JOBS" \
            >"$OUT/${tag}_${level}_test.log" 2>&1 \
            || { echo "SIMD_MATRIX compiler=$tag level=$level status=FAIL (tests)"; cat "$OUT/${tag}_${level}_test.log"; exit 1; }
        echo "SIMD_MATRIX compiler=$tag level=$level status=PASS"
    done
done
echo "SIMD MATRIX PASS"
