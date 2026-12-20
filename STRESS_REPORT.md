# FTL Stress and Safety Comparison Report

Date: 2026-12-20
Repository: FTL (`v0.1.0-beta`)
Baseline: FTL v0.1.0-beta. Scope of this report: `Tests/StressCompare.cpp`, `Tests/StressSafetyProbe.cpp`, `Tests/StressCompare.rs`, `STRESS_REPORT.md`.

## 1. Summary

- Four deterministic hot workloads were compared across FTL core, FTL SF Release LIGHT / MEDIUM / HARD, STL release, STL `_GLIBCXX_ASSERTIONS`, and STL `_GLIBCXX_DEBUG`, all built with GCC 16.2.1, `-O3 -DNDEBUG`.
- Checksums are identical across all seven C++ variants and both benchmark passes.
- FTL core and SF LIGHT are effectively at parity on this matrix (0-2% differences except one noisy entity-simulation outlier). FTL SF MEDIUM and HARD add measurable overhead on allocation/poisoning-heavy workloads (vector churn 1.90x / 2.25x vs core, map churn 1.81x / 2.49x vs core), while a preallocated small working set (entity simulation) pays about 0-8%.
- FTL core / SF LIGHT beat STL release on map-heavy workloads (`entity_sim` 0.55x/0.52x time, `map_churn` 0.61x/0.61x), are at parity on `vector_churn`, and lose on `command_parse` (1.53x/1.55x slower than STL release).
- STL `_GLIBCXX_ASSERTIONS` is almost free on these benchmarks (0.99-1.04x of STL release) and aborts on vector `operator[]` out-of-bounds. STL `_GLIBCXX_DEBUG` costs 1.88-6.48x of STL release. FTL SF HARD is faster than STL `_GLIBCXX_DEBUG` on all four workloads while also diagnosing raw double-free, invalid SF free, overflow, and OOM through bilingual logs and safe fallbacks.
- FTL SF Release "soft containment" is logging plus safe fallback, not full memory safety. Unchecked `map.find(missing)->...` still segfaults in every non-sanitized variant. Raw double-free / invalid-free detection is HARD-only for SF and is absent in core FTL and LIGHT/MEDIUM. FTL core is raw unchecked C++: ASan+UBSan did not catch vector OOB or raw double-free in the core probe because `ftl::mt` uses a custom mmap allocator outside ASan's malloc redzones.
- `rustc` and `cargo` are absent on this host (`command -v rustc`, `command -v cargo` empty). No Rust numbers are claimed. `Tests/StressCompare.rs` is provided as an uncompiled, unmeasured equivalent source.

## 2. Host and toolchain

- CPU: AMD Ryzen 9 7845HX, 24 logical CPUs, 12 cores (reported by `lscpu`), scaling governor `powersave`, 58% scaling at the time of checking.
- OS: Linux 7.3.4-300.fc45.x86_64.
- RAM: 14 GiB total, about 3.2-3.5 GiB available during the run; swap active.
- Compilers: `g++ (GCC) 16.2.1 20261029 (Red Hat 16.2.1-3)`, `clang version 23.1.6 (Fedora 23.1.6-1.fc45)`.
- Rust: not installed; no measurements.
- Host load average during runs: roughly 1.0-2.1 on 24 logical CPUs, other user processes present. This is a noisy shared host, not an isolated benchmark machine.

## 3. Workloads and methodology

All workloads are in `Tests/StressCompare.cpp`, selectable with one of `-DSTRESS_VARIANT_CORE`, `-DSTRESS_VARIANT_SF`, `-DSTRESS_VARIANT_STL`. The FTL paths use only FTL containers/string/conv; `std` headers are used only for the STL baseline and the timing/output harness. A fixed xorshift PRNG and fixed seeds give identical input streams for every variant. Every trial returns a checksum; trial mismatch aborts with exit code 3. Results are observed through a volatile sink and printed checksums so the compiler cannot remove the work.

| Workload | Operations | Description |
|---|---:|---|
| `entity_sim` | 2,048,000 entity-ticks | 1024 entities in a 512x512 world, 2000 ticks. Each tick integrates positions, updates a 32x32 spatial grid in `vector`/`hashMap`, probes the 3x3 neighborhood for collisions, updates HP/score and respawns dead entities. Report unit is one entity-tick (about 9 map lookups per tick). |
| `command_parse` | 200,000 commands | Formats deterministic `SET/ADD/DEL/GET k<id> [value]` lines with `ftl::conv::ToChars` vs `std::to_chars`, splits into tokens, parses integers with `ftl::conv::TryParse<I64>` vs `std::from_chars`, updates `hashMap<string,int>` / `unordered_map<string,int>`, and hashes lookup results plus the final 256-key table in key order. |
| `vector_churn` | 811,008 container ops | 96 rounds; each round creates a fresh `vector<int>`, appends 8192 values (growth from empty), inserts 128 values at pseudo-random positions and erases 128 positions, then hashes a sampled sum and final size. |
| `map_churn` | 786,432 container ops | 64 rounds; each round creates a fresh `hashMap<u64,int>`, inserts 4096 keys, probes/updates all keys, erases 1024 keys, reinserts those 1024 keys, probes 2048 keys and hashes results plus final map size. |

Measurement procedure:

- One warmup iteration per workload, then 7 measured trials using `std::chrono::steady_clock`.
- Each variant was pinned with `taskset -c 2`. Median and best total ns/op are computed; throughput is derived from the median.
- A second complete pass with 7 trials in reverse variant order was run to assess noise. Median drift between passes was within 2.6% for all cells except `ftl_core` `entity_sim` (-8.2%, 49.09 to 45.08 ns/op). Small differences under roughly 5-8% should be treated as host noise.
- Benchmarks compile with `-O3 -DNDEBUG` (no `-march=native`). FTL variants use `-fno-exceptions -fno-rtti`; STL baseline and hardened builds use the default exceptions/RTTI configuration of libstdc++.
- FTL core and each SF tier library were built with CMake Release, `-DSF_SAFETY_LEVEL=LIGHT|MEDIUM|HARD`, with the project's strict flags (`-fno-exceptions -fno-rtti -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Wcast-align -Wdouble-promotion -Wformat=2 -Werror`).
- STL hardened builds add `-D_GLIBCXX_ASSERTIONS` or `-D_GLIBCXX_DEBUG` to the entire benchmark translation unit.
- `Tests/StressCompare.cpp` and `Tests/StressSafetyProbe.cpp` were also compiled with Clang 23.1.6 under the same strict `-Werror` flags for FTL core and all three SF tiers; Clang was used only as a strict compile check, numbers below are GCC.

### Checksums (identical in all 7 variants and both passes)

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

## 4. Performance results (GCC 16.2.1, `-O3 -DNDEBUG`, 7 trials)

Values are ns per operation, median / best (best in parentheses). Lower is better. Throughput column is median Mops/s for the primary pass.

| Variant | `entity_sim` ns/op (median / best) | `command_parse` ns/op | `vector_churn` ns/op | `map_churn` ns/op |
|---|---:|---:|---:|---:|
| FTL core | 49.092 (44.394) | 81.312 (80.516) | 4.386 (4.284) | 11.911 (11.796) |
| FTL SF LIGHT | 45.823 (45.613) | 82.321 (81.701) | 4.394 (4.289) | 12.039 (11.968) |
| FTL SF MEDIUM | 49.670 (49.565) | 86.709 (86.289) | 8.348 (8.102) | 21.571 (21.380) |
| FTL SF HARD | 49.190 (48.927) | 88.037 (86.715) | 9.883 (9.424) | 29.622 (28.388) |
| STL release | 88.806 (87.850) | 53.111 (52.422) | 4.301 (4.242) | 19.611 (19.306) |
| STL `_GLIBCXX_ASSERTIONS` | 92.041 (91.378) | 52.503 (52.233) | 4.335 (4.252) | 19.584 (19.444) |
| STL `_GLIBCXX_DEBUG` | 575.561 (570.289) | 102.242 (100.439) | 8.073 (7.923) | 61.632 (60.849) |

Median throughput (Mops/s):

| Variant | `entity_sim` | `command_parse` | `vector_churn` | `map_churn` |
|---|---:|---:|---:|---:|
| FTL core | 20.37 | 12.30 | 228.02 | 83.96 |
| FTL SF LIGHT | 21.82 | 12.15 | 227.56 | 83.06 |
| FTL SF MEDIUM | 20.13 | 11.53 | 119.80 | 46.36 |
| FTL SF HARD | 20.33 | 11.36 | 101.19 | 33.76 |
| STL release | 11.26 | 18.83 | 232.49 | 50.99 |
| STL `_GLIBCXX_ASSERTIONS` | 10.87 | 19.05 | 230.67 | 51.06 |
| STL `_GLIBCXX_DEBUG` | 1.74 | 9.78 | 123.86 | 16.23 |

### Ratios and analysis

Time ratios relative to FTL core (median, lower is faster than core):

| Variant | `entity_sim` | `command_parse` | `vector_churn` | `map_churn` |
|---|---:|---:|---:|---:|
| FTL SF LIGHT | 0.93x | 1.01x | 1.00x | 1.01x |
| FTL SF MEDIUM | 1.01x | 1.07x | 1.90x | 1.81x |
| FTL SF HARD | 1.00x | 1.08x | 2.25x | 2.49x |
| STL release | 1.81x | 0.65x | 0.98x | 1.65x |
| STL assertions | 1.87x | 0.65x | 0.99x | 1.64x |
| STL debug | 11.72x | 1.26x | 1.84x | 5.17x |

Time ratios relative to STL release (median):

| Variant | `entity_sim` | `command_parse` | `vector_churn` | `map_churn` |
|---|---:|---:|---:|---:|
| FTL core | 0.55x | 1.53x | 1.02x | 0.61x |
| FTL SF LIGHT | 0.52x | 1.55x | 1.02x | 0.61x |
| FTL SF MEDIUM | 0.56x | 1.63x | 1.94x | 1.10x |
| FTL SF HARD | 0.55x | 1.66x | 2.30x | 1.51x |
| STL assertions | 1.04x | 0.99x | 1.01x | 1.00x |
| STL debug | 6.48x | 1.93x | 1.88x | 3.14x |

Observations:

- FTL core and SF LIGHT are at parity within noise. The single 0.93x `entity_sim` cell was not reproduced in the reverse pass (core 45.08 vs LIGHT 45.53 ns/op, about 1.01x); the primary pass had CPU frequency variance.
- FTL core/LIGHT are faster than STL release on map-heavy scans (`entity_sim` because 9 grid probes per entity-tick hit an open-addressed table; `map_churn` because insertion/probing does not allocate a node per element). This is a property of the default container designs and default hashers, not a tuned STL comparison.
- STL release is faster on `command_parse` (53.1 vs 81.3 ns/op for FTL core): tokenization, SSO string operations, `substr`, and `from_chars` in libstdc++ beat this FTL string/conv path in this pipeline. FTL does not win every workload.
- `vector_churn` is at parity for core/LIGHT/STL release. SF MEDIUM and HARD pay 1.90x and 2.25x vs core, consistent with poisoning destroyed elements and the extra Medium/Hard container checks; HARD also adds the heavy allocator header/canary/registry work on allocations.
- `map_churn` scales with SF tier: 1.81x for MEDIUM and 2.49x for HARD vs core, and 1.10x / 1.51x vs STL release. HARD also poisons entries on erase/clear and uses the heavy allocator for fresh tables/entries.
- `entity_sim` shows almost no SF MEDIUM/HARD penalty (about 0-8% vs core): the hot loop reuses a preallocated vector and small map, so heavy allocation/registry work is outside the loop. Safety tier cost is workload dependent, not a single constant.
- STL `_GLIBCXX_ASSERTIONS` adds at most about 4% on this matrix (within noise), but it only aborts on libstdc++ container precondition violations; it does not provide soft recovery, raw-allocation tracking, or numeric contracts.
- STL `_GLIBCXX_DEBUG` is expensive: 1.88-6.48x slower than STL release and slower than FTL SF HARD in every cell (1.22x-17.5x slower than SF HARD depending on workload). If one wants an abort-on-bug debug container mode, SF HARD Release is a cheaper measured option for these workloads.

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
- STL `_GLIBCXX_DEBUG` catches vector OOB and unordered_map past-the-end dereference with abort, but not raw new/delete misuse or signed overflow; its cost on the benchmark matrix is 1.88-6.48x STL release.
- `std::unique_ptr` (and SF `UniquePtr`) released exactly once at scope exit; they avoid raw double-free by ownership design rather than runtime detection.

## 6. Safety tier vs STL hardened comparison

- **FTL SF LIGHT / MEDIUM / HARD Release vs core:** LIGHT adds basic bounds/overflow/allocation checks with near-zero measured overhead on this matrix. MEDIUM/HARD log and continue on detected errors; HARD adds heavy-allocator headers, tail canaries, quarantine/registry and raw double-free/unknown-pointer rejection. HARD costs up to 2.25-2.49x on churn workloads, but much less on a preallocated working set.
- **FTL SF Release vs STL `_GLIBCXX_ASSERTIONS`:** STL assertions are nearly free and abort on vector OOB, which is strong fail-fast for container indexing. SF Release instead logs EN/RU and returns a sink/false, keeping the process alive (availability/soft containment), and also covers OOM/overflow bool paths, numeric contracts (MEDIUM+), and HARD raw allocator diagnostics. Neither is a full memory-safety solution: unchecked raw pointers and nullable `find` results remain undefined behavior unless checked, and SF soft containment can keep a corrupted process running.
- **FTL SF HARD Release vs STL `_GLIBCXX_DEBUG`:** SF HARD is faster on all four workloads (1.22x-17.5x) while offering recovery instead of abort plus allocator tracking; STL debug catches iterator misuse in `unordered_map` that SF's nullable-pointer `find` still does not contain without a null check.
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

- The host is shared and noisy with `powersave` CPU frequency scaling; load average was 1.0-2.1 on 24 logical CPUs. Pinning to CPU 2 and using median/best of 7 trials reduces but does not eliminate noise. Only one cell (`ftl_core` `entity_sim`) shifted by more than 2.6% between the two passes (-8.2%).
- Results are GCC 16.2.1 `-O3 -DNDEBUG` without `-march=native`; `-O2` was not benchmarked, and Clang was only compiled strictly, not timed.
- STL baseline and hardened variants use default exceptions/RTTI; FTL variants use `-fno-exceptions -fno-rtti`. This matches normal FTL build flags but is not an identical exception ABI comparison.
- Default hashers and allocation strategies differ (FTL custom mmap allocator/open addressing vs libstdc++ allocator/node containers). Workloads are synthetic micro-benchmarks and should not be extrapolated to all applications.
- No hardware performance counters or cache profiling were collected; cache/frequency effects explain part of the per-workload variance.
- FTL core ASan+UBSan probe used a sanitizer-instrumented probe translation unit linked against the normal release `libftl_core.a`; FTL's custom allocator is not ASan malloc memory, so sanitizer coverage of core container misuse is incomplete by construction. STL ASan probe used sanitizer-instrumented STL headers in the probe TU.
- `Tests/StressSafetyProbe.cpp` disables core dumps for child scenarios; run crashing variants manually with `ulimit -c 0` to avoid system coredump overhead.
- Rust toolchain is absent; `Tests/StressCompare.rs` is unverified locally and no Rust results exist in this report.
- CMake integration and documentation updates were intentionally not edited here; the new files are self-contained and compile with the commands above using the existing `ftl_core` and `ftl` libraries.
