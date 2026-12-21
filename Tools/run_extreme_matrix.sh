#!/bin/sh
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
OUT=${FTL_BENCH_OUT:-${TMPDIR:-/tmp}/ftl-extreme}
TRIALS=${FTL_BENCH_TRIALS:-7}
CPU=${FTL_BENCH_CPU:-}
GCC=${CXX_GCC:-g++}
CLANG=${CXX_CLANG:-clang++}
mkdir -p "$OUT"

if [ "${1:-}" = "--help" ]; then
    echo "usage: FTL_BENCH_OUT=dir FTL_BENCH_TRIALS=7 [FTL_BENCH_CPU=23] sh Tools/run_extreme_matrix.sh [speed|lto|size|sf|sanitize|freestanding|all]"
    exit 0
fi

PHASE=${1:-all}
BENCH_SRC="Tests/Bench/BenchMain.cpp Tests/Bench/BenchHft.cpp Tests/Bench/BenchHighload.cpp Tests/Bench/BenchGfx.cpp Tests/Bench/BenchGui.cpp Tests/Bench/BenchDrivers.cpp Tests/Bench/BenchTorture.cpp Tests/Bench/BenchSf.cpp"
CORE_SRC="allocator.cpp mt.cpp"
SF_SRC="$CORE_SRC contract.cpp diagnostics.cpp"
STRICT="-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Wcast-align -Wdouble-promotion -Wformat=2 -Werror"
FTL_FLAGS="-std=c++20 -fno-exceptions -fno-rtti -ffunction-sections -fdata-sections -Wl,--gc-sections"

pin() {
    if [ -n "$CPU" ] && command -v taskset >/dev/null 2>&1; then
        taskset -c "$CPU" "$@"
    else
        "$@"
    fi
}

build_core() {
    local cxx=$1
    local tag=$2
    shift 2
    (cd "$ROOT" && "$cxx" $FTL_FLAGS $STRICT "$@" -I. $BENCH_SRC $CORE_SRC -pthread -ldl -o "$OUT/bench_$tag")
}

build_sf() {
    local cxx=$1
    local tag=$2
    local level=$3
    shift 3
    (cd "$ROOT" && "$cxx" $FTL_FLAGS $STRICT "$@" -I. -DFTL_BENCH_SF=1 -DSF_SAFETY_LEVEL=SF_SAFETY_LEVEL_"$level" $BENCH_SRC $SF_SRC -pthread -ldl -o "$OUT/bench_$tag")
}

run_phase_speed() {
    for pair in "$GCC:gcc" "$CLANG:clang"; do
        cxx=${pair%%:*}
        tag=${pair##*:}
        if ! command -v "$cxx" >/dev/null 2>&1; then
            continue
        fi
        echo "=== build speed core $tag ==="
        build_core "$cxx" "speed_core_$tag" -O3 -DNDEBUG
        echo "=== run speed core $tag ==="
        pin "$OUT/bench_speed_core_$tag" --trials "$TRIALS" --mode "CORE_${tag}_O3" --json "$OUT/speed_core_$tag.json" --require-mean 1.5
    done
}

run_phase_size() {
    local status=0
    for pair in "$GCC:gcc:-Os" "$CLANG:clang:-Oz"; do
        cxx=$(printf '%s' "$pair" | cut -d: -f1)
        tag=$(printf '%s' "$pair" | cut -d: -f2)
        opt=$(printf '%s' "$pair" | cut -d: -f3)
        if ! command -v "$cxx" >/dev/null 2>&1; then
            continue
        fi
        echo "=== build size core $tag ==="
        build_core "$cxx" "size_core_$tag" "$opt" -DNDEBUG -flto -fno-asynchronous-unwind-tables -fno-unwind-tables
        echo "=== run size core $tag ==="
        if ! pin "$OUT/bench_size_core_$tag" --trials "$TRIALS" --mode "CORE_${tag}_$opt" --json "$OUT/size_core_$tag.json" --require-mean 1.5; then
            status=1
        fi
    done
    return "$status"
}

run_phase_lto() {
    if ! command -v "$GCC" >/dev/null 2>&1; then
        return 0
    fi
    echo "=== build speed core gcc O3 LTO ==="
    build_core "$GCC" "lto_core_gcc" -O3 -DNDEBUG -flto
    echo "=== run speed core gcc O3 LTO ==="
    pin "$OUT/bench_lto_core_gcc" --trials "$TRIALS" --mode "CORE_gcc_O3_LTO" --json "$OUT/lto_core_gcc.json" --require-mean 1.5
}

run_phase_sf() {
    for level in LIGHT MEDIUM HARD; do
        if ! command -v "$GCC" >/dev/null 2>&1; then
            break
        fi
        echo "=== build sf $level ==="
        build_sf "$GCC" "sf_${level}_gcc" "$level" -O3 -DNDEBUG
        echo "=== run sf $level ==="
        pin "$OUT/bench_sf_${level}_gcc" --trials "$TRIALS" --mode "SF_${level}_gcc_O3" --json "$OUT/sf_${level}_gcc.json"
    done
    if command -v "$CLANG" >/dev/null 2>&1; then
        echo "=== build sf HARD clang ==="
        build_sf "$CLANG" "sf_HARD_clang" HARD -O3 -DNDEBUG
        echo "=== run sf HARD clang ==="
        pin "$OUT/bench_sf_HARD_clang" --trials "$TRIALS" --mode "SF_HARD_clang_O3" --json "$OUT/sf_HARD_clang.json"
    fi
}

run_phase_sanitize() {
    cxx=$GCC
    if ! command -v "$cxx" >/dev/null 2>&1; then
        cxx=$CLANG
    fi
    echo "=== build ASan+UBSan ==="
    (cd "$ROOT" && "$cxx" $FTL_FLAGS $STRICT -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all -I. -DFTL_BENCH_SF=1 -DSF_SAFETY_LEVEL=SF_SAFETY_LEVEL_HARD $BENCH_SRC $SF_SRC -pthread -ldl -o "$OUT/bench_asan")
    for case_name in hft_itch_wire_codec hl_session_storm gfx_bvh_frustum_cull gui_drawlist_batch drv_dma_desc_ring torture_hash_random_churn torture_vector_churn_nontrivial; do
        echo "=== asan smoke $case_name ==="
        ASAN_OPTIONS=detect_leaks=1:abort_on_error=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 \
            "$OUT/bench_asan" --trials 1 --allow-few-trials --case "$case_name" --quiet --mode ASAN_UBSAN
    done
    echo "=== build TSan ==="
    (cd "$ROOT" && "$cxx" $FTL_FLAGS $STRICT -O1 -g -fno-omit-frame-pointer -fsanitize=thread -I. -DFTL_BENCH_SF=1 -DSF_SAFETY_LEVEL=SF_SAFETY_LEVEL_HARD $BENCH_SRC $SF_SRC -pthread -ldl -o "$OUT/bench_tsan")
    for case_name in hft_spsc_mpsc_ring hl_sharded_sessions_ttl hl_rate_limiter_sliding torture_mutex_atomic_contention; do
        echo "=== tsan smoke $case_name ==="
        TSAN_OPTIONS=halt_on_error=1:second_deadlock_stack=1 \
            "$OUT/bench_tsan" --trials 1 --allow-few-trials --case "$case_name" --quiet --mode TSAN
    done
}

run_phase_freestanding() {
    for cxx in "$GCC" "$CLANG"; do
        if ! command -v "$cxx" >/dev/null 2>&1; then
            continue
        fi
        tag=$(basename "$cxx")
        echo "=== freestanding $tag ==="
        (cd "$ROOT" && "$cxx" -std=c++20 -O2 -DNDEBUG -ffreestanding -nostdinc++ -fno-exceptions -fno-rtti -fno-asynchronous-unwind-tables -fno-unwind-tables $STRICT -ffunction-sections -fdata-sections -Wl,--gc-sections -I. Tests/FreestandingProbe.cpp allocator.cpp mt.cpp -pthread -ldl -o "$OUT/freestanding_$tag")
        "$OUT/freestanding_$tag"
        echo "FREESTANDING $tag PASS"
    done
}

case "$PHASE" in
    speed) run_phase_speed ;;
    lto) run_phase_lto ;;
    size) run_phase_size ;;
    sf) run_phase_sf ;;
    sanitize) run_phase_sanitize ;;
    freestanding) run_phase_freestanding ;;
    all)
        run_phase_freestanding
        run_phase_speed
        run_phase_lto
        run_phase_size
        run_phase_sf
        run_phase_sanitize
        ;;
    *) echo "unknown phase: $PHASE" >&2; exit 2 ;;
esac
