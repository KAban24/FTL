# FTL for AI agents (compact contract)

FTL = **Freestanding Template Library** (C++20, beta v0.1.0-beta). Read this
first; do not re-derive APIs from memory. If something is not listed here,
inspect the header before using it.

## Two layers: release core vs optional SF crutch

- **Core release** (`ftl.hpp`, CMake target `ftl_core`): pure `ftl::` code, ZERO
  SF headers/checks/contracts/logs. Core containers in `core/` with lowercase
  first word: `ftl::vector<T>`, `ftl::string` (16 B SSO), `ftl::deque<T>`,
  `ftl::list<T>`, `ftl::hashMap<K,V>`, `ftl::optional<T>`, `ftl::array<T,N>`,
  `ftl::span<T>`, `ftl::ringBuffer<T>` (`core/containers.hpp`). Core network:
  `ftl::net::{Reactor, HighloadServer, ServerConfig, Connection, BufferPool,
  FrameDecoder, Socket, Address, ...}` (`core/reactor.hpp`, `core/network.hpp`);
  core crypto `ftl::crypto::*` (`core/crypto.hpp`); `random.hpp` returns
  `ftl::string`/uses `ftl::span`; `convert.hpp` returns/parses `ftl::string`;
  `time.hpp` + `core/clock.hpp` sleep; `math/` SF-free; `algorithms.hpp`,
  `os`, `nt`, `console`, `filesystem`, `mmap`. No `SF_SAFETY_LEVEL` define on
  `ftl_core`; core probe links only `allocator.cpp mt.cpp`.
- **SF layer** (`ftl_sf.hpp`, target `ftl`): optional crutch for prototypes,
  debugging, staging AND stable release builds. Checked `ftl::sf::` containers/
  pointers/network/crypto/contracts/diagnostics/Scheduler/parallel. Lowercase
  SF aliases exist (`ftl::sf::vector/string/deque/list/hashMap/...`,
  `ftl::sf::mt::vector/string/hashMap`) alongside legacy PascalCase names.
- Naming rule for core containers: lower first word, camelCase next words:
  `vector`, `string`, `deque`, `list`, `hashMap`, `ringBuffer`, `optional`,
  `array`, `span`. Do not use PascalCase for core release container types.
- SF failure behavior: Debug SF = bilingual EN/RU + `ftl::Trap()` fail-fast;
  **Release SF = soft containment, program stays alive**: EN/RU log (never
  compiled out), bool false, thread-local OOB sink, double-free ignored,
  clamp/false/ignore. Use Release SF when runtime stability matters; use core
  release when maximum speed/zero checks matters.

## Hard rules (non-negotiable)

- C++20, `-fno-exceptions -fno-rtti`, no `virtual`, no RTTI, no exceptions.
- **Zero `std::` and zero C++ standard headers outside `Tests/`** (`*.hpp,
  *.cpp` in root/`crypto/`/`math/`/`os/`/`site/server.cpp`/`Examples/`/bench
  code). Tests are the only place `std`/POSIX is allowed (reference harness).
- No `sf_*.hpp` duplicates; normal file names only. No comments in `site/*.js`,
  `site/*.html`, `site/server.cpp`; concise bilingual EN/RU comments elsewhere.
- Strict warnings clean: `-Wall -Wextra -Wpedantic -Wconversion
  -Wsign-conversion -Wshadow -Wcast-align -Wdouble-promotion -Wformat=2 -Werror`.
- No heap allocation per packet/event in reactor/highload/containers/parallel
  hot paths. Fixed buffers/pools/caller spans. No hidden global locks hot path.
- `ftl.hpp` = all-in-one umbrella (prototypes); prefer granular headers for
  build speed.
- License Apache-2.0. Bug/feedback contact: Telegram DM @kaban2402.

## SF safety config (optional layer; no SF_DEBUG/SF_FAIL_FAST/SF_DIAG_LANGUAGE/SF_FORBID_*)

Compile-time tier macro accepts ONLY named constants:
`SF_SAFETY_LEVEL=SF_SAFETY_LEVEL_LIGHT|SF_SAFETY_LEVEL_MEDIUM|SF_SAFETY_LEVEL_HARD`
(default MEDIUM). No numeric/public `CORE`/`NONE` level; `ftl::` core = no SF.

CMake: `-DSF_SAFETY_LEVEL=AUTO|LIGHT|MEDIUM|HARD`; `AUTO` (default) emits
`SF_SAFETY_LEVEL_HARD` for Debug and `SF_SAFETY_LEVEL_MEDIUM` for Release;
unknown/`CORE` is a configure error. Named compile definition is emitted by
CMake automatically.

Failure mode derives ONLY from `NDEBUG`:
- Debug (`!NDEBUG`): active checks fail-fast: bilingual EN/RU diagnostic +
  `ftl::Trap()`.
- Release (`NDEBUG`): soft containment, no crash: bilingual EN/RU log (never
  compiled out), bool APIs `false`, `operator[]`/empty deref returns
  thread-local `detail::OutOfBoundsSink<T>()`/`OutOfBoundsConstSink<T>()`,
  double-free logged+ignored, numeric clamp/false/ignore.

Tiers: LIGHT = bounds/null/overflow/failed alloc; MEDIUM = LIGHT + double-free/
alignment/poisoning/invariants/numeric guards; HARD = MEDIUM + threading/
lock-order/concurrency/canaries/liveness/registry. `Policy<Level>` gives
compile-time booleans. `kDebugDiagnostics` = debug-only verbose (Release logs
still active via `kContractLogging`).

Contract engine (`contract.hpp`): `FTL_CONTRACT`, `FTL_PRECONDITION`,
`FTL_POSTCONDITION`, `FTL_INVARIANT`, `FTL_REQUIRE_{BOUNDS,NONNULL,ALLOCATION,
ADD_OVERFLOW,MUL_OVERFLOW,ALIGNED,RANGE,NO_OVERLAP,FINITE,DIVISOR,
QUATERNION_NORMALIZED,NOT_FREED}`, `FTL_REQUIRE_{THREAD_OWNER,CANARY,LIVE}`,
`FTL_HEAVY_REQUIRE_*`, `FTL_CHECKED_INDEX`/`kInvalidContractIndex`,
`FTL_CONTRACT_OR_RETURN/OR_TRAP`, `FTL_SOFT_FAIL`, `FTL_CONTRACT_FAIL`,
`FTL_STATIC_REQUIRE`, `FTL_STATIC_CONTRACT`, `ContractGuard`, `ftl::Trap()`,
`SetContractSink/Handler/RateHook`, `ResetContractHooks`. Message format:
`file:line:col: error: [FTL-CONT-XX] EN: ... | RU: ... | expr: ... | FIX: ...`.

Gotchas:
- `operator[]` OOB in Release returns thread-local sink (never shared static).
- Non-movable `Optional<T>` non-empty `emplace`: only scalar args allowed;
  any pointer/class/reference arg is rejected (`CONT-40`) leaving value intact.
- Hard allocator quarantine is bounded: ~1024 retired/small blocks, 4 MiB
  retired + 4 MiB blocked pool + tombstone table; blocks >4 MiB release
  immediately. Very old stale pointers beyond the window can theoretically
  alias reused addresses. `Retire` never deallocs under registry lock.
- `HashMap::insert/try_insert/operator[]` handle aliased keys/values; OP
  insert prepares capacity before moving staged aliases; OOM leaves source
  entries untouched.
- `Vector::insert` moves elements once; `String` copy/assign OOM leaves
  destination unchanged.

## Modules and canonical APIs (all under `ftl`)

| Need | Header / namespace | Key API |
|---|---|---|
| Base types/memory | `types.hpp`, `bit.hpp`, `memory.hpp` (`ftl`) | `Uint8..Uint64`, `Int8..Int64`, `Size`, `Byte`; `ftl::mem::{Copy,Move,Fill,Zero,Equal,Compare,Load/Store}`; `ftl::sf::{u8..u64,usize,i32,f32,f64}` |
| **Core containers (release)** | `ftl` | `core/vector.hpp` `ftl::vector`, `core/string.hpp` `ftl::string` (16 B SSO), `core/deque.hpp` `deque`, `core/list.hpp` `list`, `core/hash_map.hpp` `hashMap`, `core/optional.hpp`, `core/array.hpp`, `core/span.hpp`, `core/ring_buffer.hpp`, `core/ptr.hpp` (`ftl::uniquePtr`, `sharedPtr`, `weakPtr`, `make_unique`, `make_unique_array`, `make_shared`), `core/containers.hpp` umbrella; raw unchecked fast path, bool/nullptr failures |
| **Core network (release)** | `ftl::net` | `core/reactor.hpp`, `core/network.hpp`, `core/network_sockets_impl.hpp`: `Reactor<Backend>` (epoll/io_uring/kqueue/poll/select), `HighloadServer<Handler, Backend>`, `ServerConfig`, `Connection`, `WorkerContext`, `BufferPool`, `FrameDecoder`, `ByteSpan`, `Address`, `Socket`, `TcpListener`, `TcpStream`, `UdpSocket`; thread-per-core SO_REUSEPORT, timeouts/backpressure/zero-copy frames; zero SF deps |
| **Core crypto (release)** | `ftl::crypto` | `core/crypto.hpp` aliases all `crypto/*.hpp` API (`Sha256`, `ChaCha20Poly1305`, `Aes256Gcm`, `SecureRandom`, `Argon2*`, ...); existing crypto headers are SF-machinery-free (namespace alias only) |
| **Core time** | `ftl::time` | `core/clock.hpp` fast TSC/calibrated clock; `time.hpp` `sleep::nano/micro/milli/seconds/until/pure/hybrid`, `HybridSleepFor/Until`, `now_ns()`/`now::nano()`; SF-free |
| FTL support (replaces std) | `traits.hpp`, `utility.hpp`, `limits.hpp`, `placement.hpp`, `atomic.hpp`, `source_location.hpp`, `concepts.hpp`, `cstr.hpp`, `fmt.hpp`, `sys.hpp` | `IsIntegralV`, `IsSameV`, `RemoveCvT`, `Move`, `Forward`, `Swap`, `NumericLimits<T>`, `Place`/placement new, `Atomic<T>`/`MemoryOrder`, `SourceLocation`, `cstr::{Len,Cmp,Copy,FindChar}`, `fmt::TextBuilder`/`FormatDouble`/`ParseFloat`, `sys::RawSyscall`/`Errno`/error constants |
| Allocators | `allocator.hpp/.cpp` (`ftl::Heap`), `mt.hpp/.cpp` (`ftl::mt`) | `Heap::{alloc,alloc_zeroed,realloc,dealloc,validate,report_leaks}`; `mt::alloc/dealloc/realloc`, `mt::{Mutex,SpinMutex,SharedMutex,ConditionVariable,Semaphore,Latch,Barrier,Once,Atomic,Thread,ThisThread,LockGuard}` (`ThisThread::sleep_for/yield`) |
| SF containers/string | `containers.hpp`, `vector.hpp`, `string.hpp`, `deque.hpp`, `list.hpp`, `map.hpp`, `set.hpp`, `queue.hpp`, `stack.hpp`, `ring_buffer.hpp`, `array.hpp`, `span.hpp`, `optional.hpp`, `pair.hpp`, `locked.hpp`, `hash.hpp` (`ftl::sf`, `ftl::sf::mt`) | `Vector`, `String` (16 B, 15-char SSO, binary-safe), `HashMap`, `Deque`, `List`, `Array<T,N>`, `Span`, `Optional`, `Pair`, `RingBuffer`; `mt::{Locked,Vector,HashMap,String}` |
| Smart pointers | `ptr.hpp` (`ftl::sf`) | `UniquePtr`, `UniquePtr<T[]>`, `SharedPtr`, `WeakPtr`, `make_unique`, `make_unique_array`, `make_shared`, `DeleteObject` |
| Parallel | `parallel.hpp` (`ftl::mt`), `scheduler.hpp/.cpp` (`ftl::sf`) | `Scheduler` (worker pool), `Executor`, `ParallelFor` Static/Dynamic/Guided, `ParallelReduce/Sum/Min/Max`, `ParallelTransform`, `TaskGroup`, `Scope`, `Pipeline<T>`, `ThreadLocal<T>` |
| Algorithms/vectorize | `algorithms.hpp` (`ftl::algo`/`ftl`), `vectorize.hpp` | in-place `Sort/StableSort/PartialSort/Bounds/Search/Min/Max/Transform/Reduce`; `FTL_VECTORIZE_ZONE_BEGIN/END`, `FTL_TARGET_AVX2` |
| Math | `math/math.hpp` (`ftl::ma`) | `core`: `Vec2/3/4`, `Mat3/4`, `Quat`, `DualQuat`; `geo`: Ray/Aabb/Obb/Sphere/Capsule/Triangle/Frustum; `phys`: integrators/inertia/contacts/XPBD; `render`: PBR/ACES/sRGB; `noise`/`interp`/`rng`; explicit `ftl::ma::scalar`/`avx2`, runtime `ftl::ma::Simd` (AVX2 max 256-bit, scalar fallback/tails) |
| Reactor (SF alias) | `reactor.hpp/.cpp`, `core/reactor.hpp` (`ftl::sf::net` = `ftl::net` alias) | `Reactor<Backend>`, `Event`, `ReadyEvents`, `Interest`, `EventMask`, `ReactorToken`, concept `ReactorBackend`; backends `EpollBackend`, `IoUringBackend<N>`, `KqueueBackend`, `PollBackend<N>`, `SelectBackend<N>`; `ReactorBackendKind`, `DetectBestBackend()`, `BestReactorBackend` |
| Highload server facade | `network.hpp/.cpp` (`ftl::sf::net`) / core `ftl::net` | `HighloadServer<Handler, Backend=BestReactorBackend>`, `ReactorServer`, concept `HighloadHandler` (`OnData(WorkerContext&,Connection&,ByteSpan)->usize`, `OnFrame(WorkerContext&,Connection&,FrameView)`, `OnOpen`, `OnClose(WorkerContext&,Connection&,CloseReason)`, `OnReject`), `ServerConfig`, `Connection::{Send,SendFrame,AcquireOutput,CommitOutput,MarkRequestComplete,SetPhase}`, `WorkerContext`, `ServerStats`/`WorkerStatsFor`, `CloseReason`; auto io_uring→epoll→kqueue→poll→select; thread-per-core SO_REUSEPORT, per-worker Reactor/eventfd/timers/slots/pool, keep-alive, header/body/read/write/processing/idle/slowloris deadlines, backpressure, FrameDecoder zero-copy |
| Sockets/codec | `network.hpp` (`ftl::sf::net`), `network_codec.hpp` (`ftl::nw`) | `Address`, `Socket`, `TcpListener`, `TcpStream`, `UdpSocket`, `Poll`; `ByteSpan`/`MutableByteSpan`, `Buffer`, `BufferPool`, `ByteReader/Writer`, `EncodeFrame/TryDecodeFrame/FrameDecoder`, `TransportOps`, `Packet`; `nw::Connection`, `PlainCodec`, `EncryptedCodec` (ChaCha20-Poly1305/AAD/replay window), `PacketGuard`, `WirePipeline`, `Result` |
| Crypto (experimental) | `crypto/crypto.hpp` (`ftl::sf`) | SHA-256/512, SHA-3/SHAKE, HMAC/HKDF/PBKDF2, BLAKE2b/s, BLAKE3, Argon2i/d/id (caller workspace), ChaCha20/Poly1305/AEAD, XChaCha20, AES-CTR/GCM/SIV, ASCON, SipHash-2-4/1-3, Threefish-256/512, Base64/hex, `SecureRandom::Fill/Bytes/U32/U64`; `Zeroize()`/destructors wipe internal keys; caller buffers not auto-wiped |
| Random | `random.hpp` (`ftl::random`) | SF-free core; returns `ftl::string`, takes `ftl::span`; `Random` (xoshiro256**, seed or `SeedFromOS`), `NextU32/U64`, `Bool`, `RangeU32/U64/Range`, `Bounded*`, `Float/Double`, `FloatRange/DoubleRange`, `Normal`, `Fill/Bytes`, `Shuffle`, `Choice`, `String`, `HexString`, `Token/TokenString/UUIDv4` (OS CSPRNG), `ThreadRandom`, `FillRandom`, `SecureBytes`; invalid inputs fail safe silently |
| Convert | `convert.hpp` (`ftl::conv`) | SF-free core; returns/parses `ftl::string`; `ToString/ToChars/Append`, `IntFormat{Base,Uppercase,Prefix}`, `FloatFormat{Precision,Fixed}`, `TryParseBool/Signed/Unsigned/Float/Double/LongDouble`, `TryParse<T>/Parse<T>/FromString<T>/TryParseResult<T>/Result<T>`, `ToHex/ToHexString/AppendHex/FromHex/FromHexBuffer` |
| Time/sleep | `core/clock.hpp`, `time.hpp` (`ftl::time`); `clock.hpp/.cpp` (`ftl::sf` legacy) | Core `ftl::time::sleep::{nano,micro,milli,seconds,zero,until,until_deadline,pure,hybrid}` (`nano(100)` ~211–591 ns, hybrid coarse+spin tail); `SleepParams/SleepReport`, `now_ns()/now::nano()`, `SaturatingAdd/Multiply`; `clock.hpp` SF legacy `HwClock/Stopwatch/ScopedTimer` |
| Native/OS | `nt.hpp/.cpp` (`ftl::nt`), `os/os.hpp` (`ftl::os`) | `nt`: `linux_sys` raw calls, `Mapping`, `Futex`, `Mutex`, `LockGuard`, `ConditionVariable`, `NativeAllocator`, `ClockGettime`, `SleepNs`, `Random`; aliases `ftl::nt::sf`/`ftl::sf::nt`. `os`: `Error`/`Result<T>`, `System`, `Environment`, `Process`, `DynamicLibrary`, `Pipe`, `Terminal`, `VirtualMemory` |
| Console/FS | `console.hpp/.cpp` (`ftl`), `filesystem.hpp/.cpp` (`ftl::fs`), `mmap.hpp/.cpp` | `ftl::print(...)`, `ftl::output >> ...`, `ftl::input >> ...`, manipulators; `fs::Path/File/FileSystem/Stat/Open/Read/Write/read_file/write_file`, `MappedFile` |
| Entry/kernel | `entry.hpp` (`ftl`) | `FTL_DEFINE_MAIN`, `FTL_DEFINE_KERNEL_MODULE_MAIN`, `FTL_DEFINE_RTOS_MAIN`, freestanding `_start`; kernel demo `Examples/kernel/` |

## Minimal usage patterns

```cpp
#include "ftl.hpp"              // core release umbrella (zero SF)

ftl::vector<int> v;
v.push_back(1);
int x = ftl::conv::Parse<int>("42", 0);
ftl::string s = ftl::conv::ToString(v.size());
ftl::print("x =", x, "s =", s.c_str());

ftl::hashMap<ftl::string, int> m;
m.insert(s, x);
auto& rng = ftl::random::ThreadRandom();
ftl::Uint32 die = rng.RangeU32(1u, 6u);
ftl::string token = ftl::random::TokenString(32);
ftl::time::sleep::nano(100);
```

For SF checked code / prototype / stable-release containment:
```cpp
#include "ftl_sf.hpp"           // optional SF layer (target ftl)
ftl::sf::vector<int> v;  v.push_back(1);
ftl::sf::string s("ok");
ftl::sf::hashMap<int, int> m; m.insert(1, 2);
```

Parallel (reuse Scheduler; caller participates; nested inline):
```cpp
ftl::sf::Scheduler pool(0); // 0 = hardware concurrency
pool.Start();
ftl::mt::ParallelFor(pool, n, [&](ftl::usize i) noexcept { a[i] *= 2; });
// ParallelFor(pool, n, fn) / ParallelOptions options; options.mode=ExecMode::Dynamic
float sum = ftl::mt::ParallelSum(pool, n, [&](ftl::usize i) noexcept { return a[i]; });
pool.Stop(true);
```

Highload server: core release `ftl::net::HighloadServer<Handler, Backend>` in
`core/network.hpp` (zero SF deps) has the same concept/handler/config shape as
SF `ftl::sf::net::HighloadServer`; see `Tests/CoreNetworkTest.cpp`,
`Tests/CoreCryptoTest.cpp`, `Tests/HighloadTest.cpp`, `Tests/ReactorBench.cpp`,
`site/server.cpp` (site uses SF stability layer). Never hand-roll epoll for app
servers: use `HighloadServer`/`Reactor<Backend>`; keep pool caps bounded.

OS: `ftl::os::Result<T>` has `Ok()/Error/Value`; no exceptions anywhere.
Crypto is **experimental**; do not claim production TLS. See `CRYPTO_AUDIT.md`.

## SF layer advisor (`advice.hpp`) and FTL_SAFETY_COMPILE

- `ftl::sf::advice` (included via `ftl_sf.hpp`): 12 module categories with
  bilingual namespace hints (`AdviceFor(Module)`, `DescribeLayerHints()`,
  `Hint(Module)` debug-only once via `diag::Report("SF-LAYER-XX")`); macros/
  concepts `SF_REQUIRE_MT_CONTAINER`, `SF_REQUIRE_CHECKED_CONTAINER`,
  `SF_REQUIRE_PACKET_CODEC`, `SF_REQUIRE_NATIVE_LAYER`, `SF_ADVISE_LAYER`,
  `SF_THREAD_SAFE`; `diag::Explain("layers")`.
- Debug cross-thread guard: plain core `ftl::vector/deque/list/hashMap/optional`
  and SF checked versions log once and recommend `ftl::sf::mt::vector`/
  `ftl::sf::Locked` or external sync; `mt::`/`Locked` bypass; Release has no
  guard; 16-byte strings and pointer control blocks are not auto-guarded.
- CMake `-DFTL_SAFETY_COMPILE=ON`: forces SF HARD, defines
  `FTL_SAFETY_COMPILE=1` (config errors if SF tier != HARD), builds two nested
  Debug HARD passes via `Tools/SafetyCompile.cmake`/target `ftl_safety_compile`
  (also ALL): ASan+UBSan+LSan memory pass and TSan thread pass, 41 tests each.
- `traits.hpp`: no GCC-version-fragile `__is_array/function/object/destructible/
  convertible` builtins; SFINAE implementations; compile freestanding
  `-nostdinc++` verified.

## Console / convert / math / map details (cold-start notes)

- `console.hpp` (`ftl`): `ftl::print(...)`, `ftl::output >> ...`, `ftl::input >>`
  (typed values; does NOT read a whole line as string). Line/UI API:
  `ftl::console::ReadLine(char* buf, usize cap)` / `Prompt` / `Clear` / `Flush`
  (see header for exact overloads/return).
- `convert.hpp`: `conv::FloatFormat{Precision, Fixed}`, `conv::IntFormat`;
  `conv::Append(ftl::string& out, value[, format])`; default `ToString(double)`
  prints 15 significant digits.
- OS TTY: `ftl::os::IsTerminal(fd)` in `os/terminal.hpp`; `os/os.hpp` is umbrella.
- Math: trig in `math/core.hpp` is float (`ftl::ma::core::Sin/Cos`); double
  sqrt via `ftl::ma::core::SqrtDouble`; `Simd` runtime dispatch; explicit
  `ftl::ma::scalar`/`avx2` namespaces.
- `ftl::hashMap<K,V>` value type `Entry` exposes `key`/`value` fields for
  range-for (`for (auto& e : map) ... e.key/e.value`).
- Single example build: add core sources `allocator.cpp mt.cpp console.cpp
  filesystem.cpp mmap.cpp os/*.cpp nt.cpp -pthread -ldl` (or CMake target
  `ftl_core` with `-I.`). Core examples: `Examples/QuickStart.cpp`,
  `Examples/Calculator.cpp`, `Examples/Battleship.cpp`.

## Build / verify commands

```sh
cmake -S . -B build-debug -DCMAKE_BUILD_TYPE=Debug -DFTL_BUILD_TESTS=ON \
  -DFTL_BUILD_EXAMPLES=ON -DFTL_BUILD_BENCHMARKS=ON
cmake --build build-debug -j && ctest --test-dir build-debug --output-on-failure
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release ... # AUTO=MEDIUM soft
cmake -S . -B build-hard -DCMAKE_BUILD_TYPE=Release -DSF_SAFETY_LEVEL=HARD
# Full safety profile: compile-time HARD + memory+thread sanitizer passes
cmake -S . -B build-safety -DCMAKE_BUILD_TYPE=Release -DFTL_SAFETY_COMPILE=ON
cmake --build build-safety --target ftl_safety_compile -j
```

- Examples: `Examples/QuickStart.cpp`, `Examples/Calculator.cpp` (expression REPL/parser; `--smoke`/`--eval`/`--bench`), `Examples/Battleship.cpp` (console game; `--smoke`/`--bench N`). STL game baseline `Tests/BattleshipStl.cpp`.
- Stress/Safety compare: `Tests/StressCompare.cpp` (`-DSTRESS_VARIANT_CORE|SF|STL`, `-DSTRESS_LABEL=...`), `Tests/StressSafetyProbe.cpp` (`-DPROBE_FTL_CORE|PROBE_FTL_SF|PROBE_STL`), `Tests/StressCompare.rs` (uncompiled, rustc absent), report `STRESS_REPORT.md` (FTL core/SF tiers vs STL/hardened STL; honest caveats: FTL core ASan misses custom allocator redzones).
- 41 CTest targets incl core (`core_containers_test`, `core_network_test`, `core_crypto_test`, `core_no_sf_audit`) + `no_stl_audit` + `crypto_vector_test`; benchmarks:
  `framework_bench`, `parallel_bench`, `math_bench`, `algorithms_bench`,
  `nt_bench`, `reactor_bench`.
- `sh Tests/audit_no_stl.sh` (outside Tests must be zero `std::`/std headers;
  freestanding core zero undefined libc symbols).
- `sh Tests/audit_core_no_sf.sh` (GCC+Clang): `ftl.hpp` graph zero SF
  headers/machinery; core probe links only `allocator.cpp mt.cpp` and has zero
  SF symbols. CMake targets: `ftl_core` release core, `ftl` SF layer on top.
- `python3 Tests/crypto_reference_check.py`.
- Sanitizers: `-DFTL_ENABLE_SANITIZERS=ON` (ASan+UBSan); TSan separate flags,
  do not mix with ASan.
- Site smoke: `./build-release/site_server --root site --port 8080 --workers 4`
  (all pages 200, APIs, ETag 304, traversal 403, 404, slowloris timeout).
- Kernel demo: `make -C /lib/modules/$(uname -r)/build M=$PWD/Examples/kernel modules`
  (compile/modinfo verified; no insmod without root).

## Pitfalls checklist before editing

- Core release files (`ftl.hpp`, `core/*`, `random/convert/time`, SF-free math)
  must NOT include `config/contract/diagnostics/checks/alloc.hpp`, root SF
  containers/clock/scheduler/parallel/network/reactor, or use `std::`/CRT;
  run `Tests/audit_core_no_sf.sh`. Core container types lowercase-first
  (`ftl::vector`, `string`, `deque`, `list`, `hashMap`); keep SF aliases too.
- Grep old config macros: only named tier macros; never reintroduce
  `SF_DEBUG`/`SF_FAIL_FAST`/`SF_DIAG_LANGUAGE`/CORE.
- Library/app changes: no std/CRT headers, no comments in `site/` js/html/server.
- Changing container/allocator: run Debug+Release LIGHT/MEDIUM/HARD,
  `soft_contain_test`, `core_test`, `containers_test`, `string_test`,
  ASan/UBSan + TSan; update adversarial probes for alias/OOM/quarantine.
- Changing network/reactor: run `reactor_test`, `highload_test`, `network_test`,
  `socket_test`, site smoke workers=1/4, ASan/UBSan/TSan; test half-close,
  partial-consume pipelining, write/slowloris/processing timeouts, backpressure,
  fd cleanup, restart.
- Changing crypto: run CryptoVectorTest, CryptoTest, CryptoAdvancedTest,
  crypto_reference_check.py, forced-software-AES, strict-aliasing/-flto;
  never add secret-dependent branches/early exits; wipe on failure/reset/dtors.
- Benchmarks: one noisy host, same-process loopback for network; never present
  as hardware limits; include accepted/connected, RPS, p50/p99/p999, RSS, CPU.
- Do not claim verified: Windows, macOS/BSD kqueue, Emscripten, lwIP, 32-bit,
  io_uring→epoll fallback branch, kernel `insmod`, external crypto audit.
