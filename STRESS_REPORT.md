# FTL Stress and Safety Comparison Report

Date: 2026-12-21 (v0.4.0 extreme suite added; v0.2.0 core/STL rerun and 2026-12-20 full 7-variant matrix retained)
Repository: FTL (`v0.4.0-beta`)
Baseline: FTL v0.4.0-beta (stress matrix baseline v0.2.0-beta). Scope of this report: `Tests/StressCompare.cpp`, `Tests/StressSafetyProbe.cpp`, `Tests/StressCompare.rs`, `STRESS_REPORT.md`.

## 1. Summary

- Four deterministic hot workloads were compared across FTL core, FTL SF Release LIGHT / MEDIUM / HARD, STL release, STL `_GLIBCXX_ASSERTIONS`, and STL `_GLIBCXX_DEBUG`, all built with GCC 16.2.1, `-O3 -DNDEBUG`, 7 trials, pinned to CPU 2. Final numbers below are from the post-optimization run (2026-12-20): bulk copy/vector lifetime split, SSO canonical-tail/move-ctor string fixes, decimal convert/parse fast path, hash-map probe cleanup, and sort radix fast path.
- Checksums are identical across all seven C++ variants: `entity_sim 0x5c5f339f720a7864`, `command_parse 0x8066daf0abfd7fed`, `vector_churn 0x175db760ea74ce03`, `map_churn 0xf9f46d5419f065c0`.
- FTL core and SF LIGHT are close on this matrix (LIGHT within ~1-7% of core). FTL SF MEDIUM and HARD add measurable overhead on allocation/poisoning-heavy workloads (`vector_churn` 1.88x / 2.34x vs core, `map_churn` 1.88x / 2.60x vs core), while a preallocated small working set (`entity_sim`) pays ~8-9% and `command_parse` is at parity.
- FTL core / SF LIGHT beat STL release on map-heavy workloads (`entity_sim` 0.51x/0.52x time = **1.95x/1.92x faster**; `map_churn` 0.58x/0.62x = **1.73x/1.62x faster**), are at parity on `vector_churn` (core 4.143 vs STL 4.157 ns/op; LIGHT 4.213) and on `command_parse` (core 49.38 vs STL 49.54 ns/op; LIGHT 48.37). **STL no longer wins `command_parse`**: the previous 1.53x loss was removed by fast SSO string/convert/hash paths; earlier paired CPU-9 runs measured core 50.68 vs STL 51.64 ns/op.
- STL `_GLIBCXX_ASSERTIONS` is almost free (0.999-1.054x of STL release) and aborts on vector `operator[]` out-of-bounds. STL `_GLIBCXX_DEBUG` costs 1.81-6.46x of STL release. FTL SF HARD is faster than STL `_GLIBCXX_DEBUG` on 3 of 4 workloads (`entity_sim` 11.66x, `command_parse` 1.96x, `map_churn` 2.04x) but is **slower on `vector_churn`** (9.696 vs 7.652 ns/op = 1.27x), so the earlier "faster everywhere" claim is corrected here honestly.
- FTL SF Release "soft containment" is logging plus safe fallback, not full memory safety. Unchecked `map.find(missing)->...` still segfaults in every non-sanitized variant. Raw double-free / invalid-free detection is HARD-only for SF and is absent in core FTL and LIGHT/MEDIUM. FTL core is raw unchecked C++: ASan+UBSan did not catch vector OOB or raw double-free in the core probe because `ftl::mt` uses a custom mmap allocator outside ASan's malloc redzones.
- `rustc` and `cargo` are absent on this host (`command -v rustc`, `command -v cargo` empty). No Rust numbers are claimed. `Tests/StressCompare.rs` is provided as an uncompiled, unmeasured equivalent source.

## 2. Host and toolchain

- CPU: AMD Ryzen 9 7845HX, 24 logical CPUs, 12 cores, scaling governor `powersave` (frequency scales with load; noisy shared host).
- OS: Linux 7.3.4-300.fc45.x86_64.
- Compilers: `g++ (GCC) 16.2.1 20261029 (Red Hat 16.2.1-3)`, `clang version 23.1.6 (Fedora 23.1.6-1.fc45)`.
- Rust: not installed; no measurements.
- Other agents/tests/builds ran on the host during the session; ratios within a run are more reliable than absolute ns/op. Differences under roughly 5-8% should be treated as noise.

## 3. Workloads and methodology

All workloads are in `Tests/StressCompare.cpp`, selectable with one of `-DSTRESS_VARIANT_CORE`, `-DSTRESS_VARIANT_SF`, `-DSTRESS_VARIANT_STL`. The FTL paths use only FTL containers/string/conv; `std` headers are used only for the STL baseline and the timing/output harness. A fixed xorshift PRNG and fixed seeds give identical input streams for every variant. Every trial returns a checksum; trial mismatch aborts with exit code 3. Results are observed through a volatile sink and printed checksums so the compiler cannot remove the work.

| Workload | Operations | Description |
|---|---:|---|
| `entity_sim` | 2,048,000 entity-ticks | 1024 entities in a 512x512 world, 2000 ticks. Each tick integrates positions, updates a 32x32 spatial grid in `vector`/`hashMap`, probes the 3x3 neighborhood for collisions, updates HP/score and respawns dead entities. Report unit is one entity-tick (about 9 map lookups per tick). |
| `command_parse` | 200,000 commands | Formats deterministic `SET/ADD/DEL/GET k<id> [value]` lines with `ftl::conv::ToChars` vs `std::to_chars`, splits into tokens, parses integers with `ftl::conv::TryParse<I64>` vs `std::from_chars`, updates `hashMap<string,int>` / `unordered_map<string,int>`, and hashes lookup results plus the final 256-key table in key order. |
| `vector_churn` | 811,008 container ops | 96 rounds; each round creates a fresh `vector<int>`, appends 8192 values (growth from empty), inserts 128 values at pseudo-random positions and erases 128 positions, then hashes a sampled sum and final size. |
| `map_churn` | 786,432 container ops | 64 rounds; each round creates a fresh `hashMap<u64,int>`, inserts 4096 keys, probes/updates all keys, erases 1024 keys, reinserts those 1024 keys, probes 2048 keys and hashes results plus final map size. |

Measurement procedure:

- One warmup iteration per workload, then 7 measured trials using `std::chrono::steady_clock`; median and best total ns/op are reported (throughput derived from the median). Final matrix was pinned with `taskset -c 2`.
- Benchmarks compile with `-O3 -DNDEBUG` (no `-march=native`). FTL variants use `-fno-exceptions -fno-rtti`; STL baseline and hardened builds use the default exceptions/RTTI configuration of libstdc++.
- FTL core and each SF tier library were built with CMake Release, `-DSF_SAFETY_LEVEL=LIGHT|MEDIUM|HARD`, with the project's strict flags (`-fno-exceptions -fno-rtti -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Wcast-align -Wdouble-promotion -Wformat=2 -Werror`).
- STL hardened builds add `-D_GLIBCXX_ASSERTIONS` or `-D_GLIBCXX_DEBUG` to the entire benchmark translation unit.
- CPU-9 paired runs (core vs STL release, 3 x 7 trials) were used as a noise cross-check for the final core/STL comparison; they confirmed core faster on `entity_sim`/`map_churn`/`vector_churn` and near-parity on `command_parse` after the final string fix (core 50.68 vs STL 51.64 ns/op in the fixer's paired run).

### Checksums (identical in all 7 variants)

| Workload | Checksum |
|---|---|
| `entity_sim` | `0x5c5f339f720a7864` |
| `command_parse` | `0x8066daf0abfd7fed` |
| `vector_churn` | `0x175db760ea74ce03` |
| `map_churn` | `0xf9f46d5419f065c0` |

### Representative build/run commands

```sh
BASE=/tmp/ftl/ftl-stress-build
cmake -S . -B "$BASE/core" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DFTL_BUILD_TESTS=OFF -DFTL_BUILD_EXAMPLES=OFF -DFTL_BUILD_BENCHMARKS=OFF
cmake --build "$BASE/core" --target ftl_core -j 8
for tier in LIGHT MEDIUM HARD; do
  low=$(printf '%s' "$tier" | tr 'A-Z' 'a-z')
  cmake -S . -B "$BASE/$low" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DSF_SAFETY_LEVEL="$tier" -DFTL_BUILD_TESTS=OFF \
    -DFTL_BUILD_EXAMPLES=OFF -DFTL_BUILD_BENCHMARKS=OFF
  cmake --build "$BASE/$low" --target ftl -j 8
done

STRICT="-std=c++20 -O3 -DNDEBUG -fno-exceptions -fno-rtti -Wall -Wextra \
  -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Wcast-align \
  -Wdouble-promotion -Wformat=2 -Werror -I."
g++ $STRICT -DSTRESS_VARIANT_CORE -DSTRESS_LABEL='"ftl_core"' \
  Tests/StressCompare.cpp "$BASE/core/libftl_core.a" -pthread -ldl -o bench_ftl_core
g++ $STRICT -DSTRESS_VARIANT_SF -DSF_SAFETY_LEVEL=SF_SAFETY_LEVEL_MEDIUM \
  -DSTRESS_LABEL='"ftl_sf_medium"' Tests/StressCompare.cpp \
  "$BASE/medium/libftl.a" "$BASE/medium/libftl_core.a" -pthread -ldl \
  -o bench_ftl_medium
# LIGHT/HARD are analogous with the matching macro and library directory.

STLFLAGS="-std=c++20 -O3 -DNDEBUG -Wall -Wextra -Wpedantic -Wconversion \
  -Wsign-conversion -Wshadow -Wcast-align -Wdouble-promotion -Wformat=2 -Werror"
g++ $STLFLAGS -DSTRESS_VARIANT_STL -DSTRESS_LABEL='"stl_release"' \
  Tests/StressCompare.cpp -o bench_stl_release
g++ $STLFLAGS -D_GLIBCXX_ASSERTIONS -DSTRESS_VARIANT_STL \
  -DSTRESS_LABEL='"stl_assertions"' Tests/StressCompare.cpp -o bench_stl_assertions
g++ $STLFLAGS -D_GLIBCXX_DEBUG -DSTRESS_VARIANT_STL \
  -DSTRESS_LABEL='"stl_debug"' Tests/StressCompare.cpp -o bench_stl_debug

taskset -c 2 ./bench_ftl_core 7
```

## 4. Performance results (GCC 16.2.1, `-O3 -DNDEBUG`, 7 trials, final post-optimization pass)

Values are ns per operation, median (best). Lower is better.

| Variant | `entity_sim` ns/op | `command_parse` ns/op | `vector_churn` ns/op | `map_churn` ns/op |
|---|---:|---:|---:|---:|
| FTL core | 43.042 (42.516) | 49.377 (49.142) | 4.143 (4.098) | 10.752 (10.696) |
| FTL SF LIGHT | 43.390 (43.310) | 48.367 (48.299) | 4.213 (4.164) | 11.435 (11.381) |
| FTL SF MEDIUM | 46.923 (46.484) | 49.358 (48.587) | 7.771 (7.719) | 20.265 (20.217) |
| FTL SF HARD | 46.600 (46.433) | 49.324 (49.121) | 9.696 (9.227) | 27.970 (26.544) |
| STL release | 84.110 (83.581) | 49.538 (49.145) | 4.157 (4.136) | 18.548 (18.513) |
| STL `_GLIBCXX_ASSERTIONS` | 88.650 (88.507) | 50.074 (49.895) | 4.155 (4.113) | 18.719 (18.642) |
| STL `_GLIBCXX_DEBUG` | 543.312 (541.588) | 96.791 (95.966) | 7.652 (7.574) | 57.150 (57.054) |

Median throughput (Mops/s):

| Variant | `entity_sim` | `command_parse` | `vector_churn` | `map_churn` |
|---|---:|---:|---:|---:|
| FTL core | 23.23 | 20.25 | 241.37 | 93.01 |
| FTL SF LIGHT | 23.05 | 20.68 | 237.36 | 87.45 |
| FTL SF MEDIUM | 21.31 | 20.26 | 128.68 | 49.35 |
| FTL SF HARD | 21.46 | 20.27 | 103.14 | 35.75 |
| STL release | 11.89 | 20.19 | 240.56 | 53.91 |
| STL `_GLIBCXX_ASSERTIONS` | 11.28 | 19.97 | 240.67 | 53.42 |
| STL `_GLIBCXX_DEBUG` | 1.84 | 10.33 | 130.68 | 17.50 |

### Ratios and analysis

Time ratios relative to FTL core (median, lower is faster than core):

| Variant | `entity_sim` | `command_parse` | `vector_churn` | `map_churn` |
|---|---:|---:|---:|---:|
| FTL SF LIGHT | 1.01x | 0.98x | 1.02x | 1.06x |
| FTL SF MEDIUM | 1.09x | 1.00x | 1.88x | 1.88x |
| FTL SF HARD | 1.08x | 1.00x | 2.34x | 2.60x |
| STL release | 1.95x | 1.00x | 1.00x | 1.73x |
| STL assertions | 2.06x | 1.01x | 1.00x | 1.74x |
| STL debug | 12.62x | 1.96x | 1.85x | 5.32x |

Time ratios relative to STL release (median, lower is faster than STL release):

| Variant | `entity_sim` | `command_parse` | `vector_churn` | `map_churn` |
|---|---:|---:|---:|---:|
| FTL core | 0.51x | 1.00x | 1.00x | 0.58x |
| FTL SF LIGHT | 0.52x | 0.98x | 1.01x | 0.62x |
| FTL SF MEDIUM | 0.56x | 1.00x | 1.87x | 1.09x |
| FTL SF HARD | 0.55x | 1.00x | 2.33x | 1.51x |
| STL assertions | 1.05x | 1.01x | 1.00x | 1.01x |
| STL debug | 6.46x | 1.95x | 1.84x | 3.08x |

Observations:

- FTL core/LIGHT are faster than STL release on map-heavy scans (`entity_sim` because 9 grid probes per entity-tick hit an open-addressed table; `map_churn` because insertion/probing does not allocate a node per element). This is a property of the default container designs and default hashers, not a tuned STL comparison.
- `command_parse` flipped from a 1.53x loss to parity/slight win: core 49.38 vs STL 49.54 ns/op in the final CPU-2 matrix, and 50.68 vs 51.64 ns/op in a paired CPU-9 run. Gains came from SWAR/word SSO string paths, decimal ToChars/TryParse fast paths, faster string hashing/probing, and a GCC store-forwarding fix in inline string move construction. Differences of ±3% are noise; do not claim a large win here.
- `vector_churn` is at parity between core, SF LIGHT and STL release (4.143 vs 4.213 vs 4.157 ns/op). SF MEDIUM and HARD pay 1.88x and 2.34x vs core, consistent with poisoning destroyed elements and extra Medium/Hard container checks; HARD also adds heavy allocator header/canary/registry work on allocations.
- `map_churn` scales with SF tier: 1.88x for MEDIUM and 2.60x for HARD vs core, and 1.09x / 1.51x vs STL release. HARD also poisons entries on erase/clear and uses the heavy allocator for fresh tables/entries.
- `entity_sim` shows small SF MEDIUM/HARD penalty (~8-9% vs core): the hot loop reuses a preallocated vector and small map, so heavy allocation/registry work is outside the loop. Safety tier cost is workload dependent, not a single constant.
- STL `_GLIBCXX_ASSERTIONS` adds at most about 5% on this matrix (within noise), but it only aborts on libstdc++ container precondition violations; it does not provide soft recovery, raw-allocation tracking, or numeric contracts.
- STL `_GLIBCXX_DEBUG` is expensive: 1.84-6.46x slower than STL release. FTL SF HARD is faster than STL `_GLIBCXX_DEBUG` on `entity_sim` (46.6 vs 543.3 ns/op, 11.66x), `command_parse` (49.3 vs 96.8, 1.96x) and `map_churn` (28.0 vs 57.2, 2.04x), but **slower on `vector_churn`** (9.696 vs 7.652 ns/op, 1.27x). The earlier "faster everywhere" claim was corrected after this final run.

### v0.2.0 core/STL rerun (2026-12-21, GCC 16.2.1, `-O3 -DNDEBUG`, 7 trials, CPU 23)

The v0.2.0 container changes (tombstone-free backward-shift hash map, 3-pointer vector layout with compile-time size-mode slow paths, SSE2/SWAR SSO string find, lazy AVX2 init, allocator metadata compaction) were re-measured with the same deterministic harness and checksums:

| Workload | FTL core ns/op | STL release ns/op | FTL/STL |
|---|---:|---:|---:|
| `entity_sim` | 94.269 | 142.449 | **0.66×** |
| `command_parse` | 85.636 | 91.418 | **0.94×** |
| `vector_churn` | 6.557 | 6.927 | **0.95×** |
| `map_churn` | 16.819 | 30.472 | **0.55×** |

Host frequency/load shifted absolute ns/op relative to the 2026-12-20 matrix, so compare within-run ratios; all four checksums match. The full SF LIGHT/MEDIUM/HARD and hardened-STL matrix below remains the 2026-12-20 run; its relative core/SF/STL ordering is unchanged in this rerun. Core/STL container torture (`TortureCompare`, GCC16 O3) is also updated in `README.md`: collision 13.0 vs 18.5 ns/op, random churn 31.1 vs 37.6, vector_48b 2.34 vs 2.64, sso_string 131.0 vs 128.4 (GCC12.2 after review fixes: all four FTL faster, 8.9/30.6/3.11/127.4 vs 19.7/39.1/3.46/136.4).

## 5. Safety behavior comparisons

Probe source: `Tests/StressSafetyProbe.cpp`. It forks a child process per scenario, redirects child stdout/stderr through a pipe, disables core dumps (`RLIMIT_CORE=0`), and prints status + escaped output. Child status notation: `exit:N`; `SIGABRT=6`, `SIGILL=4` (`ftl::Trap` on this build), `SIGSEGV=11`.

Scenarios:

1. `vector_oob_rw`: `v[4]` write+read on a 4-element vector.
2. `vector_reserve_huge`: `reserve(SIZE_MAX / kInvalidIndex)` then `reserve(1<<55)`; huge count / impossible allocation.
3. `string_reserve_huge`: same for string.
4. `map_operator_access`: FTL uses deterministic failing platform allocation hooks; `map[missing]`, `insert`, `reserve(max)`, `find(missing)`. STL checks missing `find`, `operator[]` insert-or-access, `reserve(SIZE_MAX)`, `reserve(1<<55)`.
5. `map_find_unchecked`: unchecked dereference of `find(missing)` (nullptr for FTL, `end()` for STL).
6. `double_free_raw`: raw allocation freed twice.
7. `invalid_free`: freeing/releasing a stack address.
8. `numeric_alignment`: FTL contract checks for add/mul overflow, alignment, range, invalid alignment allocation fallback; core/STL raw signed overflow (`INT_MAX + 1`).
9. `safe_smart_ptr`: scope-owned smart pointer (SF `UniquePtr`, STL `unique_ptr`) releases once.

### FTL variants

| Scenario | FTL core Release | FTL core ASan+UBSan | SF LIGHT Release | SF MEDIUM Release | SF HARD Release | SF HARD Debug |
|---|---|---|---|---|---|---|
| `vector_oob_rw` | `exit:0`, no diagnostic; value written/read, size 4; undefined behavior, not contained | `exit:0`, not detected; custom mmap allocator is outside ASan redzones | `exit:0`, `[FTL-CONT-06]` EN/RU log, thread-local sink, vector intact, alive | same as LIGHT | same as LIGHT | `SIGILL(4)`, `[FTL-CONT-06]` log then trap |
| `vector_reserve_huge` | `exit:0`, allocator stderr `[ftl::alloc] large allocation failed...` for huge OOM; both calls return false; vector intact | same | `exit:0`, `[FTL-CONT-03]` overflow + `[FTL-CONT-02]` OOM logs, false, intact | same as LIGHT | same as LIGHT | `exit:0`, same logs/false; bool API does not trap in Debug |
| `string_reserve_huge` | `exit:0`, both false, no SF log | same | `exit:0`, `[FTL-CONT-STR-01]` twice, false, size 3 | same as LIGHT | same as LIGHT | `exit:0`, `[FTL-CONT-STR-01]` twice, false |
| `map_operator_access` | `exit:0`, OOM hook: sink write returned, map size 0, insert false, reserve false, missing find null; no SF log | same | `exit:0`, `[FTL-CONT-02]`, `[FTL-CONT-25]`, `[FTL-CONT-22]` logs; sink write, map size 0, insert/reserve false, find null, alive | same as LIGHT | same as LIGHT | `SIGILL(4)`, `[FTL-CONT-02]` + `[FTL-CONT-25]` then trap |
| `map_find_unchecked` | `SIGSEGV(11)` | `exit:1`, UBSan null load error | `SIGSEGV(11)`, no log | `SIGSEGV(11)`, no log | `SIGSEGV(11)`, no log | `SIGSEGV(11)`, no log |
| `double_free_raw` | `exit:0`, no detection, raw allocator untracked (UB) | `exit:0`, not detected; custom allocator outside ASan | `exit:0`, no log, fresh alloc works; raw double-free UB not diagnosed | same as LIGHT | `exit:0`, `[FTL-CONT-ALLOC-HARD]` double-free log, free ignored, fresh alloc works, alive | `SIGILL(4)`, `[FTL-CONT-ALLOC-HARD]` log then trap |
| `invalid_free` | `exit:0`, no detection, stack value intact (UB) | `exit:0`, not detected | `exit:0`, no log, stack value intact; not diagnosed | same as LIGHT | `exit:0`, `[FTL-CONT-ALLOC-HARD]` unknown SF pointer log, ignored, alive | `SIGILL(4)`, `[FTL-CONT-ALLOC-HARD]` log then trap |
| `numeric_alignment` | `exit:0`, raw signed overflow wraps to `-2147483648` (UB) | `exit:1`, UBSan signed integer overflow | `exit:0`, ADD/MUL overflow logs, `[FTL-CONT-ALLOC-01]` alignment-arg fallback; ALIGN/RANGE inactive (return true); alive | `exit:0`, adds `[FTL-CONT-ALIGN]` + `[FTL-CONT-RANGE]` logs; all checks return false; bad-alignment alloc falls back, alive | same as MEDIUM | `SIGILL(4)`, logs `[FTL-CONT-ADD-OVERFLOW]` then trap |
| `safe_smart_ptr` | Not available in core probe (`make_unique` is SF) | same | `exit:0`, `UniquePtr` value intact, alive | same | same | same |

Notes for FTL:

- SF Release containment worked as documented for checked container access and bool failure paths: process stayed alive, EN/RU contract logs were emitted, vector length stayed 4, map stayed empty, `reserve`/`insert` returned false.
- SF HARD uniquely detected raw `FreeBytes` double-free and unknown-pointer free in Release via `[FTL-CONT-ALLOC-HARD]` and kept running. LIGHT/MEDIUM did not log or detect raw double-free/invalid-free in this probe; only HARD carries allocator headers/registry/canaries. The Medium contract check `FTL_REQUIRE_NOT_FREED` exists, but raw `FreeBytes` is not automatically tracked below HARD.
- SF Debug HARD fail-fast traps on checked bounds, numeric contract failure, HARD allocator double-free/invalid-free, and operator[] OOM paths. Bool-returning `reserve` overflow/OOM paths still log and return false in Debug in this build.
- SF does not turn unchecked nullable pointer dereference into a contained failure: `map.find(missing)` returns `nullptr`, and dereferencing it without a null check produces `SIGSEGV` in all SF tiers, same class as core. It must be paired with `if (ptr)` / `bool` APIs.
- FTL core ASan+UBSan did catch UBSan-visible undefined behavior (null load, signed overflow) in probe code, but did not catch vector OOB or custom-allocator double-free/invalid-free. Do not treat an ASan-clean FTL core run as proof of memory safety with `ftl::mt`.

### STL variants

| Scenario | STL Release | STL `_GLIBCXX_ASSERTIONS` | STL `_GLIBCXX_DEBUG` | STL `-fno-exceptions` | STL ASan+UBSan |
|---|---|---|---|---|---|
| `vector_oob_rw` | `exit:0`, no diagnostic, UB | `SIGABRT(6)`, `Assertion '__n < this->size()' failed.` | `SIGABRT(6)`, debug message "attempt to subscript container with out-of-bounds index 4 ... only holds 4 elements" | `exit:0`, no diagnostic, UB | `exit:1`, ASan `heap-buffer-overflow` write of size 4 |
| `vector_reserve_huge` | `exit:0`, catches `std::length_error` for max and `std::bad_alloc` for 1<<55; vector intact | same | same | `SIGABRT(6)`, `terminate called after throwing an instance of 'std::length_error'` | `exit:1`, catches length_error first, then ASan aborts with `allocation-size-too-big` on 1<<55 |
| `string_reserve_huge` | `exit:0`, catches `std::length_error` and `std::bad_alloc`; string intact | same | same | `SIGABRT(6)`, terminate after `std::length_error` (`basic_string::_M_create`) | `exit:1`, catches length_error, then ASan `allocation-size-too-big` |
| `map_operator_access` | `exit:0`; missing find == end, `operator[]` inserts; `reserve(SIZE_MAX)` returned without throwing, `reserve(1<<55)` caught `std::bad_alloc`; size unchanged 1 | same | same | Missing-find/operator[] prints then `reserve(SIZE_MAX)` returned, `reserve(1<<55)` terminates with `std::bad_alloc`, `SIGABRT(6)` | `exit:1`, same missing-find/operator[]/reserve-max observations, then ASan aborts on 1<<55 with `allocation-size-too-big` |
| `map_find_unchecked` | `SIGSEGV(11)` | `SIGSEGV(11)` (assertions do not guard iterator dereference here) | `SIGABRT(6)`, "attempt to dereference a past-the-end iterator" | `SIGSEGV(11)` | `exit:1`, UBSan null member access error |
| `double_free_raw` | `SIGABRT(6)`, glibc `free(): double free detected in tcache 2` | same glibc abort | same glibc abort | same glibc abort | `exit:1`, ASan `double-free` |
| `invalid_free` | `SIGABRT(6)`, glibc `free(): invalid pointer` | same | same | same | `exit:1`, ASan `bad-free` (stack address) |
| `numeric_alignment` | `exit:0`, raw signed overflow wraps (UB) | same | same | same | `exit:1`, UBSan signed integer overflow |
| `safe_smart_ptr` | `exit:0`, `unique_ptr` value 9 intact, alive | same | same | same | `exit:0`, alive |

Notes for STL:

- `std::vector`/`std::string` reserve on impossible sizes is exception-based in normal builds; with `-fno-exceptions` the same calls call `std::terminate`/`abort`. On libstdc++ 16.2.1, `unordered_map::reserve(SIZE_MAX)` returned without throwing; `reserve(1<<55)` threw `std::bad_alloc`. This is an implementation observation, not a portable standard guarantee.
- STL `_GLIBCXX_ASSERTIONS` catches `vector::operator[]` OOB and aborts (fail-fast, no recovery), but does not catch unchecked `unordered_map::find` end dereference, raw double-free, raw invalid free, or signed overflow.
- STL `_GLIBCXX_DEBUG` catches vector OOB and unordered_map past-the-end dereference with abort, but not raw new/delete misuse or signed overflow; its cost on the benchmark matrix is 1.84-6.46x STL release.
- `std::unique_ptr` (and SF `UniquePtr`) released exactly once at scope exit; they avoid raw double-free by ownership design rather than runtime detection.

## 6. Safety tier vs STL hardened comparison

- **FTL SF LIGHT / MEDIUM / HARD Release vs core:** LIGHT adds basic bounds/overflow/allocation checks with near-zero measured overhead on this matrix. MEDIUM/HARD log and continue on detected errors; HARD adds heavy-allocator headers, tail canaries, quarantine/registry and raw double-free/unknown-pointer rejection. HARD costs up to 2.34-2.60x on churn workloads, but much less on a preallocated working set.
- **FTL SF Release vs STL `_GLIBCXX_ASSERTIONS`:** STL assertions are nearly free and abort on vector OOB, which is strong fail-fast for container indexing. SF Release instead logs EN/RU and returns a sink/false, keeping the process alive (availability/soft containment), and also covers OOM/overflow bool paths, numeric contracts (MEDIUM+), and HARD raw allocator diagnostics. Neither is a full memory-safety solution: unchecked raw pointers and nullable `find` results remain undefined behavior unless checked, and SF soft containment can keep a corrupted process running.
- **FTL SF HARD Release vs STL `_GLIBCXX_DEBUG`:** SF HARD is faster on `entity_sim` (11.66x), `command_parse` (1.96x) and `map_churn` (2.04x) while offering recovery instead of abort plus allocator tracking, but **slower on `vector_churn`** (9.696 vs 7.652 ns/op = 0.79x); STL debug also catches iterator misuse in `unordered_map` that SF's nullable-pointer `find` still does not contain without a null check.
- **FTL core vs STL release:** Both are unchecked raw C++ paths. FTL core uses a custom allocator that is not fully covered by ASan redzones; for memory-safety validation of core code, explicit bounds checks or SF/HARD plus sanitizer-aware allocator instrumentation are needed.

## 7. Rust status and architectural comparison

- Local check: `command -v rustc` and `command -v cargo` produced no path. Rust is not installed; Rust performance and safety probes were not measured and no numbers are claimed.
- `Tests/StressCompare.rs` contains an unbuilt Rust standard-library equivalent of the four workloads for users with a Rust toolchain (`rustc -O Tests/StressCompare.rs`). It was not compiled locally because `rustc` is absent, so it must be compiled and validated before using its output.
- Architectural comparison only:
  - Release-mode Rust indexing (`Vec`, slices, `HashMap` indexing) performs bounds checks and panics on violation (fail-fast comparable to abort, not SF soft containment); `get` returns `Option`.
  - Rust safe heap allocation failure aborts by default in `std`; fallible allocation APIs (`try_reserve`) are explicit.
  - Safe Rust prevents double-free/use-after-free/invalid-free without `unsafe`; raw allocator tracking comparable to SF HARD is only needed in `unsafe` code or custom allocators.
  - Rust integer overflow panics in debug builds and wraps in release by default (unless `overflow-checks` is enabled); checked/saturating/wrapping operations are explicit.
  - Rust `std::HashMap` uses random SipHash keys by default, whereas FTL's core/SF hash map uses a deterministic open-addressed design and mix hash; performance comparisons would be expected to differ by hasher and layout, not just safety tier.
- To approach Rust-level memory safety in FTL, every container access would need checked-by-default APIs (including nullable lookups), no raw ownership escape without an explicit unsafe boundary, allocator/sanitizer cooperation for custom memory, and compile-time enforcement; SF Release soft containment is a stability layer, not an equivalent of Rust's safe subset.

## 8. Caveats

- The host is shared and noisy with `powersave` CPU frequency scaling and other agents/builds running during the session. Pinning to CPU 2 and using median/best of 7 trials reduces but does not eliminate noise; differences under roughly 5-8% (and especially ±3% parity cells like `command_parse`/`vector_churn`) are not a stable win claim.
- Results are GCC 16.2.1 `-O3 -DNDEBUG` without `-march=native`; `-O2` was not benchmarked, and Clang was only compiled strictly, not timed.
- STL baseline and hardened variants use default exceptions/RTTI; FTL variants use `-fno-exceptions -fno-rtti`. This matches normal FTL build flags but is not an identical exception ABI comparison.
- Default hashers and allocation strategies differ (FTL custom mmap allocator/open addressing vs libstdc++ allocator/node containers). Workloads are synthetic micro-benchmarks and should not be extrapolated to all applications.
- No hardware performance counters or cache profiling were collected; cache/frequency effects explain part of the per-workload variance.
- FTL core ASan+UBSan probe used a sanitizer-instrumented probe translation unit linked against the normal release `libftl_core.a`; FTL's custom allocator is not ASan malloc memory, so sanitizer coverage of core container misuse is incomplete by construction. STL ASan probe used sanitizer-instrumented STL headers in the probe TU.
- `Tests/StressSafetyProbe.cpp` disables core dumps for child scenarios; run crashing variants manually with `ulimit -c 0` to avoid system coredump overhead.
- Rust toolchain is absent; `Tests/StressCompare.rs` is unverified locally and no Rust results exist in this report.
- Final post-optimization numbers, `CopyBench`/`CryptoBench`/`AlgorithmsBench` tables and the OOP API updates are documented in `README.md`; CMake build/test matrix and audits are summarized in the Verification section there.

Date: 2026-12-21. Host-tested target: Linux x86-64 (AMD Ryzen 9 7845HX), GCC 16.2.1 and Clang 23.1.6.
No Android device/emulator, Windows, macOS, BSD, or kernel VM was available during this pass.
This document separates **verified on host**, **cross-compiled syntax check**, and **static/code-path analysis**.

## 9. Platform portability analysis (Linux host + cross-target static checks)

| Target | Arch | Method | Result | Limits |
|---|---|---|---|---|
| Linux user-mode | x86-64 | full CMake build, sanitizer profiles, benchmarks, freestanding probe | verified | only host runtime tested |
| Linux user-mode headers | aarch64, armv7, riscv64 | `clang++ --target=... -ffreestanding -nostdinc++` syntax check (`Tools/platform_matrix.sh`) | pass | no sysroot/run; network headers require target sysroot |
| Android user-mode headers | aarch64, armv7 (`*-linux-android*`) | same freestanding syntax check | pass | NDK headers/sysroot not present; no device/emulator run |
| Linux kernel headers | aarch64 (`aarch64-linux-gnu`) | `-DFTL_SYS_FREESTANDING -DFTL_ALLOC_FREESTANDING -DFTL_ENTRY_KERNEL_MODULE -D__KERNEL__ -ffreestanding -nostdinc++` syntax check (core containers/algorithms/random/time/math/entry) | pass | no GKI tree or module load test; allocator requires kernel `PlatformHooks` |
| Apple Darwin headers | x86-64, arm64 | cross syntax check with `-mmacosx-version-min=10.15` | pass | no SDK/link/runtime; Apple Silicon counter behavior unverified |
| Emscripten/wasm32 headers | wasm32 | cross freestanding syntax check | pass | no Emscripten runtime/pthreads/filesystem test |
| Windows | x86-64 | static code-path audit only | not compiled | no MinGW/MSVC headers here; `windows.h` is required by `sys.hpp` on `_WIN32` |
| BSD family | x86-64/aarch64 | static code-path audit only | not compiled | kqueue/poll backends present; errno symbol assumptions need per-BSD verification |
| Bare-metal/RTOS | any | entry macros + `FTL_ALLOC_FREESTANDING`/`PlatformHooks` audit | design path present | requires port-provided hooks; no RTOS target test |

Reproduce cross-target checks (`PORT SKIP` only when `CXX_PLATFORM` is absent; present compilers are probed once each and a `FreestandingClockProbe` compile/run failure is `FAIL`):

```sh
sh Tools/platform_matrix.sh
```

### Linux x86-64 (verified)

- Core (`ftl.hpp`/`ftl_core`) and SF (`ftl_sf.hpp`/`ftl`) build with GCC and Clang under strict `-Werror`; Debug/Release, ASan+UBSan+LSan, TSan and nested `FTL_SAFETY_COMPILE` pass.
- Allocator uses `mmap`/`mremap`/`madvise` on Linux and per-thread segment caches; large headers are 128-byte aligned to avoid 4K aliasing.
- `sys.hpp` uses raw `syscall` on x86-64/aarch64 for ABI-critical calls; `time::now_ns()` maps a calibrated hardware counter to the monotonic epoch only when calibration is marked stable (seqlock-published scale+offset pair, bracketed-midpoint frequency/anchor calibration, monotonic continuity clamp on recalibration) with a raw OS monotonic clock fallback. Freestanding (`FTL_SYS_FREESTANDING`) disables hardware calibration and `now_ns()` stays bounded (no spin); `ExitProcess` checks freestanding before raw-syscall Linux. Per-OS `ClockMonotonic` IDs are defined for Darwin (6), FreeBSD/DragonFly (4), NetBSD/OpenBSD (3), Linux (1). Measured drift vs raw monotonic over 0.5 s: ~15 ppm; concurrent `Calibrate()`/reader probe reported 0 backward jumps.
- Reactor supports io_uring, epoll, kqueue, poll and select with compile-time backend selection; Linux builds exercise epoll/io_uring.
- SIMD defaults to runtime-dispatched AVX2 (256-bit max, AVX-512 never emitted automatically — only explicit `FTL_SIMD_FUN_512`/`FTL_SIMD_FUN_ALL_512` annotations opt in) with CPUID checks and scalar/SSE2 fallbacks so one default binary covers older and newer x86-64 CPUs on the same OS. CMake `FTL_SIMD_LEVEL=SCALAR|SSE2|AVX2` (default `AVX2`) caps compiled ISA; direct builds accept `FTL_SIMD_MAX_LEVEL=0|1|2` and legacy `SF_CRYPTO_DISABLE_SIMD`/`FTL_MEM_DISABLE_AVX2`/`FTL_MA_DISABLE_AVX2`. Per-function forced vectorization macros in `vectorize.hpp`: `FTL_SIMD_FUN_128` (SSE2), `FTL_SIMD_FUN_256` (AVX2), `FTL_SIMD_FUN_512` (AVX-512 explicit opt-in, prefer-vector-width=512), `FTL_SIMD_FUN_ALL` (target_clones default/sse4.2/avx/avx2), `FTL_SIMD_FUN_ALL_512` (plus avx512f; both degrade to plain functions under TSan because TSan + ifunc target_clones segfaults, fixed targets still work); GCC adds optimize("O3","tree-vectorize","tree-slp-vectorize"), Clang uses translation-unit -O2/-O3 (optionally FTL_IVDEP/FTL_VECTORIZE_LOOP_BEGIN). `target_clones` runs on hosted Linux x86 GCC/Clang; elsewhere ALL degrades to plain. Verified via `Tools/run_simd_matrix.sh` (GCC+Clang x SCALAR/SSE2/AVX2 selected core/SF/math/crypto/SimdFun tests all pass); `objdump` check on Clang test binaries: SCALAR/SSE2 0 `ymm`, AVX2 has `ymm`, 0 `zmm` in all levels; `simd_fun_test`/probe confirms fixed 256 has `ymm`, fixed 512/all_512 AVX-512 clone has `zmm`, all_512 AVX2 clone has `ymm`, and ALL/ALL_512 resolvers exist. Default AVX2-built Clang binaries also pass under `qemu-x86_64 -cpu qemu64` and `-cpu Nehalem` (no AVX2): `core_containers_test`, `crypto_vector_test` 172,304 checks, `math_test` 378,705 checks, `core_network_test` 5,711 checks. No global `-mavx2`/`-march=native` is passed; per-function target attributes plus CPUID checks keep one binary portable.

### Android user-mode

What works from the same sources:

- `sys.hpp` treats `__linux__` + `aarch64`/`x86_64` as raw-Linux; Android Bionic provides `mmap`, `futex`, `clock_gettime`, `getrandom`, `pthread` and sockets for normal app processes.
- `os/system.cpp` already has `__ANDROID__` branches; `mt.cpp` uses pthread on non-freestanding POSIX Android; allocator requests page size from `sysconf(_SC_PAGESIZE)`, so 16 KB-page Android devices are not hardcoded to 4 KB in the allocator.
- AVX2 paths compile out on ARM; scalar and NEON-free fallbacks are used. Runtime SIMD checks are x86-specific, so ARM builds stay on scalar kernels unless a target-specific backend is added later.
- Core/SF headers compile cleanly for `aarch64-linux-android` and `armv7a-linux-androideabi` in the freestanding probe.

NDK integration notes (not yet runtime-tested):

```sh
# Application.mk / CMake toolchain: arm64-v8a and armeabi-v7a
# Required flags are already compatible with FTL:
-std=c++20 -fno-exceptions -fno-rtti -ffunction-sections -fdata-sections
```

- Link `-pthread` and `-ldl` for user-mode targets that use threads/dynamic loading.
- Android app sandbox/seccomp policy varies by API level and vendor; raw syscall fallbacks can be blocked in hardened profiles. Use Bionic wrappers where the app targets such profiles (the POSIX code paths in `allocator.cpp`/`mt.cpp` already exist when raw syscall path is disabled).
- `io_uring` is not available on older Android kernels; reactor auto-selection falls back to epoll/poll.
- No Android NDK/devices were present during this pass: only syntax checks and source audit. Do not treat this as a device-verified claim.

### Android kernel / Linux kernel (GKI ARM64)

- `entry.hpp` provides `FTL_DEFINE_KERNEL_MODULE_MAIN`/`FTL_ENTRY_KERNEL_MODULE` with init/exit wrappers and no CRT entry. `Examples/kernel/ftl_kernel_demo.cpp` shows the standalone module path.
- Core headers that do not require an OS (`types.hpp`, `memory.hpp`, `algorithms.hpp`, `random.hpp`, `time.hpp`, `math/math.hpp`, `entry.hpp`, `core/vector.hpp`, `core/string.hpp`, `core/hash_map.hpp`, `core/ring_buffer.hpp`, `core/clock.hpp`) pass the freestanding `aarch64-linux-gnu` kernel syntax probe with `FTL_ENTRY_KERNEL_MODULE` + `__KERNEL__` (GKI-compatible flags; no actual GKI tree).
- Kernel build constraints: no exceptions/RTTI, no libc/libstdc++, no user `mmap`/pthread, no XMM/AVX register use on x86 (`-mno-sse -mno-avx`); ARM64 should use the kernel's own flags (`-mcmodel=large`/kernel model, stack protector policy, `-fno-pic` as appropriate).
- Allocator integration for a kernel module uses `FTL_ALLOC_FREESTANDING`, a port-supplied `PlatformHooks` (`Reserve/Commit/Decommit/Release/PageSize/WriteError`) backed by `vmalloc`/`vfree` or `alloc_pages`, and a `Heap` instance. The global `mt` allocator/thread cache is designed for user-mode threads; kernel code should use a local `Heap` or explicitly install hooks before any container allocation.
- Thread-local TLS and pthread-based `mt.cpp` paths are not kernel-safe. Kernel/RTOS ports must avoid `ftl::mt::Thread`, TL thread caches, filesystem, sockets, reactor and user-mode scheduling; only the allocator/algorithms/containers with a local heap and scalar fallbacks are appropriate until a dedicated per-CPU kernel port is added.
- `core/network.hpp`/`core/reactor.hpp` include POSIX socket/poll headers and are **not** kernel-ready on Linux/Android kernel; use a separate transport adapter if networking is needed in-kernel.
- No GKI source tree, emulator or device was available; module compilation and loading are unverified on device. `Examples/kernel/Makefile` target host is x86-64 Linux only (uses `-mno-red-zone`, `-mno-sse`, `-mcmodel=kernel`).

### Windows

Static code paths exist: `_WIN32` branches in `sys.hpp` (Win32 file I/O, `QueryPerformanceCounter`, `GetEnvironmentVariableA`, `ExitProcess`), `allocator.cpp` (`VirtualAlloc`/`VirtualFree`), `mt.cpp` (Win32 threads/events), sockets (Winsock), and `nt.hpp` (`BCryptGenRandom`/Win32). Not verified here because MinGW/MSVC headers and SDK are unavailable.

Known constraints before claiming Windows support:

- `sys.hpp` includes `<windows.h>` on `_WIN32` even in freestanding mode; a Windows kernel/UMDF target needs a separate native header boundary.
- MSVC/Clang-cl compatibility of GCC-style `__attribute__`, inline asm in `atomic.hpp`/SIMD dispatch, and `__builtin_cpu_supports` needs a compile matrix.
- Winsock startup/teardown and IOCP backend behavior have no runtime tests in this repository pass; only the reactor backend code exists.
- Windows 32/64-bit ABI layouts (`MtLargeHeader`, allocator headers, pointer sizes) were reviewed for 128-byte padding on 32-bit via static asserts in the allocator pass, not compiled with MSVC.

### macOS / iOS / BSD

- Core headers (containers/algorithms/random/time/math/entry) cross-compile for x86-64 and arm64 Darwin (minimum deployment target 10.15) in the freestanding probe. kqueue/poll/select reactor backends, `_NSGetEnviron`, `sysconf`, `mmap` and pthread code paths exist. Darwin/BSD `clock_gettime` clock IDs are set per OS in `sys.hpp`; the CLOCK_MONOTONIC libc fallback is still not runtime-tested.
- macOS/iOS capture: `CLOCK_MONOTONIC` (Darwin id 6) via `clock_gettime` is used when raw syscalls are unavailable; on Apple Silicon the `cntvct_el0` mapping in `core/clock.hpp` needs runtime confirmation (not tested on hardware). iOS has no `fork`/`dlopen` app freedom; only single-process user-mode primitives are applicable.
- BSD: `sys_bsd`/kqueue paths exist, but the `Errno()` declaration uses `__error()` for all BSDs; NetBSD/OpenBSD libc symbol differences must be verified against each target's headers before claiming BSD builds. `mmap` flags (`MAP_ANON` vs `MAP_ANONYMOUS`) and `mremap` availability are guarded in allocator code but not compiled here.

### Emscripten / wasm32 / RTOS / embedded

- Core headers pass wasm32 freestanding syntax check; Emscripten uses libc malloc hooks/POSIX paths, not raw Linux syscalls. No pthread/thread-local assumptions should be made unless the Emscripten pthread runtime is linked. AVX2 dispatch is unavailable; scalar fallback is required.
- RTOS ports use `FTL_ENTRY_RTOS`/`FTL_DEFINE_RTOS_TASK` and `FTL_ALLOC_FREESTANDING` with `PlatformHooks`. The port must provide `Reserve/Commit/Decommit/Release/PageSize/WriteError` and TLS/pthread stubs if using SF thread wrappers; no RTOS was available for execution testing.
- ARMv7 and RISC-V 32/64 core headers compile in the freestanding probe; `sys.hpp` has a `syscall()` fallback for other Linux architectures, and `core/clock.hpp` uses the scalar `ClockMulDivU64` path when 128-bit integers are unavailable.

### Summary of gaps to close for full multi-OS claims

1. Run CI/build matrix on real Windows (MSVC + MinGW), macOS (Intel/Apple Silicon), Android NDK (emulator + device, 16 KB pages), FreeBSD/NetBSD/OpenBSD, and an Android GKI kernel module harness.
2. Add a dedicated kernel/RTOS allocator backend (`FTL_ALLOC_FREESTANDING` + local `Heap`, no TLS/pthread/global mt cache) and a socket/transport abstraction for kernel builds.
3. Add per-BSD errno and mmap/clock backends and compile-time checks in `Tools/platform_matrix.sh` once sysroots are available.
4. Add target-specific SIMD/atomic backends where needed (ARM NEON is not currently a separate backend; scalar fallback is correct but slower).

## 10. Extreme FTL-vs-STL benchmark suite (v0.4.0)

Source: `Tests/Bench/` (`BenchMain`, `BenchHarness`, `BenchHft`, `BenchHighload`, `BenchGfx`, `BenchGui`, `BenchDrivers`, `BenchTorture`, `BenchSf`), driven by `Tools/run_extreme_matrix.sh` and summarized with `Tools/summarize_bench.py`. 33 cases: HFT 5, highload 6, gfx 6, GUI 3, drivers 4, torture 8 and SF matrix 1. Every case uses identical inputs, RNG/logical work and `ops`, requires bit-identical checksums, reports median ns/op over 7 trials with p50/p99/p99.9/max (plus per-op tails where applicable), and alternates FTL/STL trial order (ABBA).

Host: AMD Ryzen 9 7845HX, Linux x86-64, GCC 16.2.1 / Clang 23.1.6, strict warnings, `-fno-exceptions -fno-rtti`, `-O3 -DNDEBUG`, 7 trials, pinned CPU 23, one noisy host. Ratio = STL median / FTL median (>1 = FTL faster).

| Case | GCC ns/op FTL / STL / × | Clang ns/op FTL / STL / × |
|---|---:|---:|
| `hft_l2_l3_orderbook` | 27.785 / 33.721 / 1.214× | 25.927 / 32.828 / 1.266× |
| `hft_itch_wire_codec` | 25.745 / 26.461 / 1.028× | 37.510 / 35.483 / 0.946× |
| `hft_spsc_mpsc_ring` | 3.462 / 3.238 / 0.935× | 5.373 / 5.290 / 0.984× |
| `hft_clock_latency` | 12.606 / 25.469 / 2.020× | 18.604 / 34.571 / 1.858× |
| `hft_cancel_storm` | 6.243 / 9.042 / 1.448× | 12.094 / 17.851 / 1.476× |
| `hl_sharded_sessions_ttl` | 12.881 / 18.295 / 1.420× | 18.235 / 25.533 / 1.400× |
| `hl_rate_limiter_sliding` | 11.706 / 19.869 / 1.697× | 29.010 / 35.823 / 1.235× |
| `hl_http_router_parser` | 388.812 / 663.073 / 1.705× | 400.508 / 699.288 / 1.746× |
| `hl_json_kv_log_ingest` | 98.784 / 115.449 / 1.169× | 127.441 / 150.780 / 1.183× |
| `hl_economy_orderbook` | 48.823 / 66.973 / 1.372× | 44.373 / 67.543 / 1.522× |
| `hl_session_storm` | 14.795 / 22.048 / 1.490× | 15.799 / 25.591 / 1.620× |
| `gfx_transform_soa_1m` | 0.463 / 1.443 / 3.118× | 0.475 / 1.173 / 2.470× |
| `gfx_vertex_skinning` | 8.266 / 9.501 / 1.149× | 8.166 / 10.772 / 1.319× |
| `gfx_bvh_frustum_cull` | 28.714 / 59.021 / 2.055× | 26.935 / 62.450 / 2.319× |
| `gfx_software_tile_raster` | 155.867 / 655.114 / 4.203× | 164.259 / 286.499 / 1.744× |
| `gfx_particle_depth_sort` | 2.670 / 6.456 / 2.418× | 2.740 / 6.377 / 2.327× |
| `gfx_ecs_archetype_churn` | 3.211 / 3.224 / 1.004× | 2.507 / 3.321 / 1.324× |
| `gui_layout_dirty_tree` | 4.622 / 6.217 / 1.345× | 5.312 / 7.063 / 1.330× |
| `gui_drawlist_batch` | 21.263 / 37.053 / 1.743× | 24.438 / 44.001 / 1.801× |
| `gui_text_glyph_cache` | 29.373 / 51.065 / 1.739× | 34.655 / 61.365 / 1.771× |
| `drv_bitmap_page_alloc` | 4.884 / 5.006 / 1.025× | 5.216 / 5.147 / 0.987× |
| `drv_dma_desc_ring` | 134.643 / 163.302 / 1.213× | 142.922 / 146.014 / 1.022× |
| `drv_irq_safe_log` | 1.453 / 1.711 / 1.178× | 1.452 / 1.451 / 0.999× |
| `drv_strict_freestanding` | 45.181 / 62.694 / 1.388× | 54.689 / 56.290 / 1.029× |
| `torture_hash_collision_tombstone` | 9.246 / 12.549 / 1.357× | 5.881 / 12.806 / 2.178× |
| `torture_hash_random_churn` | 20.707 / 24.197 / 1.169× | 19.641 / 23.806 / 1.212× |
| `torture_vector_churn_nontrivial` | 3.621 / 3.732 / 1.031× | 1.663 / 1.851 / 1.113× |
| `torture_string_sso_heap_mix` | 124.387 / 134.377 / 1.080× | 119.351 / 130.874 / 1.097× |
| `torture_sort_adversarial` | 7.037 / 21.560 / 3.064× | 6.718 / 22.548 / 3.356× |
| `torture_cache_murder` | 8.527 / 8.486 / 0.995× | 8.074 / 8.075 / 1.000× |
| `torture_mutex_atomic_contention` | 491.551 / 484.210 / 0.985× | 478.847 / 486.971 / 1.017× |
| `torture_alloc_fragmentation` | 12.247 / 16.332 / 1.334× | 13.664 / 17.520 / 1.282× |
| `torture_sf_matrix` | 11.537 / 23.196 / 2.011× | 13.880 / 23.705 / 1.708× |

**Summary:**
- GCC O3: 30/33 wins, mean **1.579x**, geomean 1.465x, min 0.935x, max 4.203x. Clang O3: 29/33 wins, mean **1.504x**, geomean 1.426x, min 0.946x, max 3.356x.
- GCC `-O3 -flto`: 30/33 wins, mean **1.590x**, geomean 1.476x, min 0.950x, max 4.357x.
- Size builds: GCC `-Os -flto` 30/33 wins, mean **1.507x**, geomean 1.399x; Clang `-Oz -flto` 28/33 wins, mean **1.667x**, geomean 1.493x.
- SF tiers (GCC): LIGHT 29/33 wins mean **1.557x**, MEDIUM 30/33 **1.547x**, HARD 29/33 **1.560x**; Clang HARD 29/33 **1.468x**. HARD `torture_sf_matrix` is 0.397x GCC / 0.429x Clang - expected Hard-check cost vs unchecked STL; core/LIGHT/MEDIUM win that case 1.7-2.0x.
- ASan+UBSan smoke (7 representative cases) and TSan smoke (4 concurrency cases) complete with `checksums=OK`; sanitizer ratios are diagnostic only, not performance gates. Freestanding probe passes GCC and Clang.

**Fairness and honesty notes:**
- STL references are idiomatic (`std::sort`, `std::unordered_map`, plain scalar loops). FTL's public API contributes the integral `ftl::Sort` MSD/LSD radix fast path (accepted by review as a real public feature); for HFT/Gfx hot loops the AVX2/SSE kernels in `Tests/Bench/BenchGfx.cpp` (`HasAvx2()` runtime dispatch, scalar fallback) are benchmark-local hand-vectorized reference paths, not calls to a public FTL SIMD API, and are documented as such. Both sides sort/transform the same input and must produce identical checksums; non-integral sort falls back to FTL introsort. `gui_layout_dirty_tree` now uses the same implicit ternary tree representation (flat `vector` with `node*3+1` indexing) on both sides.
- Shared implementations avoid artificial asymmetry: one generic JSON parser (`HlParseJsonGeneric`) for both sides, slicing-by-8 CRC32 on both sides, equivalent bitmap/IRQ ordering, direct wire encode/decode on both sides, same `std::thread` harness for ring tests, explicit acquire/release STL atomics in the IRQ case, STL levels use `std::vector`, skinning uses matching FP order.
- Near-parity control workloads (same atomic/memory primitive on both sides: lock-free rings, mutex/futex contention, cache pointer chase, bitmap, IRQ log, wire codec) land around 0.95-1.05x and can swing across 1.0x on a noisy host; `hft_l2_l3_orderbook`/`torture_cache_murder` single-case reruns also fluctuate. Strict freestanding codec is compiler-dependent (1.029x Clang / 1.388x GCC) rather than parity. No artificial work is added to make either side lose.
- Whole-suite thresholds in `run_extreme_matrix.sh` require arithmetic mean >=1.5x for speed/size/LTO phases; individual parity controls are reported honestly with min/max and tails.
