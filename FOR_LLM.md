# FTL for AI agents (compact contract)

FTL = **Freestanding Template Library** (C++20, beta v0.5.1-beta). Read this
first; do not re-derive APIs from memory. If something is not listed here,
inspect the header before using it.

## Two layers: release core vs optional SF crutch

- **Core release** (`ftl.hpp`, CMake target `ftl_core`): pure `ftl::` code, ZERO
  SF headers/checks/contracts/logs. Core containers in `core/` with lowercase
  first word: `ftl::vector<T>`, `ftl::string` (16 B SSO), `ftl::deque<T>`,
  `ftl::list<T>`, `ftl::hashMap<K,V>`, `ftl::optional<T>`, `ftl::array<T,N>`,
  `ftl::span<T>`, `ftl::ringBuffer<T>` (`core/containers.hpp`). Core network:
  `ftl::net::{Reactor, HighloadServer, Server, ServerSettings, PacketBuilder,
  Connection, BufferPool, FrameDecoder, Socket, Address, ...}`
  (`core/reactor.hpp`, `core/network.hpp`, `core/packet.hpp`); core concurrency
  `ftl::mt::{pool, slice, ThreadPool, Counter, Flag, Channel, vector}` +
  `parallelFor`/`parallelReduce` (`core/concurrency.hpp`); core crypto
  `ftl::crypto::*` (`core/crypto.hpp`); OOP random `ftl::random<T>` plus
  low-level `ftl::rng` namespace (`random.hpp`, returns `ftl::string`/uses
  `ftl::span`); `convert.hpp` returns/parses `ftl::string`; `time.hpp` +
  `core/clock.hpp` sleep; `math/` SF-free; `algorithms.hpp`, `os`, `nt`,
  `console`, `filesystem`, `mmap`. No `SF_SAFETY_LEVEL` define on `ftl_core`;
  core probe links only `allocator.cpp mt.cpp`.
- **SF layer** (`ftl_sf.hpp`, target `ftl`): optional crutch for prototypes,
  debugging, staging AND stable release builds. Checked `ftl::sf::` containers/
  pointers/network/crypto/contracts/diagnostics/Scheduler/parallel. Lowercase
  SF aliases exist (`ftl::sf::vector/string/deque/list/hashMap/...`,
  `ftl::sf::mt::vector/string/hashMap`) alongside legacy PascalCase names.
- Naming rule for core containers: lower first word, camelCase next words:
  `vector`, `string`, `deque`, `list`, `hashMap`, `ringBuffer`, `optional`,
  `array`, `span`. Do not use PascalCase for core release container types.
  User-facing primitives are OOP/fluent lowercase objects/classes:
  `ftl::random<T>`, `ftl::mt::pool`, `ftl::mt::slice`, `ftl::mt::vector`,
  `ftl::net::Server<Handler>`, `server.set`, `ftl::net::PacketBuilder`.
  Legacy Pascal APIs remain available unless noted.
- Random namespace migration: low-level `ftl::random::*` moved to `ftl::rng::*`
  (`Random`, `ThreadRandom`, `TokenString`, `SecureBytes`, `FillRandom`, ...);
  `ftl::random<T>` is now the class template. No `ftl::random::` namespace.
- SF failure behavior: Debug SF = bilingual EN/RU + `ftl::Trap()` fail-fast;
  **Release SF = soft containment, program stays alive**: EN/RU log (never
  compiled out), bool false, thread-local OOB sink, double-free ignored,
  clamp/false/ignore. Use Release SF when runtime stability matters; use core
  release when maximum speed/zero checks matters.

## Hard rules (non-negotiable)

- C++20, `-fno-exceptions -fno-rtti`, no `virtual`, no RTTI, no exceptions.
- **Zero `std::` and zero C++ standard headers outside `Tests/` and the opt-in
  `Bridge/StlBridge.hpp` interoperability adapter** (`*.hpp,
  *.cpp` in root/`crypto/`/`math/`/`os/`/`site/server.cpp`/`Examples/`/bench
  code). Tests are the only place `std`/POSIX harness code is allowed; the
  bridge is never included by core/SF/library/app code and the no-STL audit
  exempts only `Bridge/*` while rejecting any include that resolves to Bridge.
- No `sf_*.hpp` duplicates; normal file names only. No comments in `site/*.js`,
  `site/*.html`, `site/server.cpp`; concise bilingual EN/RU comments elsewhere.
- Strict warnings clean: `-Wall -Wextra -Wpedantic -Wconversion
  -Wsign-conversion -Wshadow -Wcast-align -Wdouble-promotion -Wformat=2 -Werror`.
- Core targets propagate `-ffunction-sections -fdata-sections` and
  `-Wl,--gc-sections`; non-sanitizer builds omit unwind tables. Size builds:
  `-DFTL_OPTIMIZE_FOR_SIZE=ON` (`-Os` GCC / `-Oz` Clang + LTO) or use the same
  flags directly. No per-TU AVX2 constructors; AVX2 dispatch resolves lazily
  with an atomic once state; `MtLargeHeader` is 128 bytes (page-offset 4K
  aliasing avoidance).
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
| **Core containers (release)** | `ftl` | `core/vector.hpp` `ftl::vector`, `core/linear.hpp` `ftl::linear<T, 2|3>` (2D/3D contiguous specializations of `ftl::vector<ftl::vector<T>>` / `3D`, `uniform`/`ragged`/`compact`), `core/string.hpp` `ftl::string` (16 B SSO), `core/deque.hpp` `deque`, `core/list.hpp` `list`, `core/hash_map.hpp` `hashMap`, `core/optional.hpp`, `core/array.hpp`, `core/span.hpp`, `core/ring_buffer.hpp`, `core/ptr.hpp` (`ftl::uniquePtr`, `sharedPtr`, `weakPtr`, `make_unique`, `make_unique_array`, `make_shared`), `core/containers.hpp` umbrella; raw unchecked fast path, bool/nullptr failures |
| **Core network (release)** | `ftl::net` | `core/reactor.hpp`, `core/network.hpp`, `core/packet.hpp`, `core/network_sockets_impl.hpp`: `Reactor<Backend>` (epoll/io_uring/kqueue/poll/select), `HighloadServer<Handler, Backend>`, `Server<Handler>` alias, `makeServer<Handler>()`, `ServerConfig` fluent setters, `ServerSettings set` proxy, `Connection` lowercase aliases, `PacketBuilder` typed builder, `WorkerContext`, `BufferPool`, `FrameDecoder`, `ByteSpan`, `Address`, `Socket`, `TcpListener`, `TcpStream`, `UdpSocket`; thread-per-core SO_REUSEPORT, timeouts/backpressure/zero-copy frames; zero SF deps |
| **Core concurrency (release)** | `ftl::mt`, `ftl::sort` | `core/concurrency.hpp`: `Counter<T>`, `Flag`, `Channel<T>`, `ThreadPool`, `DefaultThreadPool()`, `hardwareThreads()`, free `parallelFor`/`parallelReduce`, `pool<Fn, Args...>`, `slice<T>`, locked `mt::vector<T>` (`edit`/`view`), `sort::basic` overloads; zero SF deps |
| **Core crypto (release)** | `ftl::crypto` | `core/crypto.hpp` aliases all `crypto/*.hpp` API (`Sha256`, `ChaCha20Poly1305`, `Aes256Gcm`, `SecureRandom`, `Argon2*`, ...); existing crypto headers are SF-machinery-free (namespace alias only) |
| **Core time** | `ftl::time` | `core/clock.hpp` fast TSC/calibrated clock; `time.hpp` `sleep::nano/micro/milli/seconds/until/pure/hybrid`, `HybridSleepFor/Until`, `now_ns()`/`now::nano()`; SF-free |
| FTL support (replaces std) | `traits.hpp`, `utility.hpp`, `limits.hpp`, `placement.hpp`, `atomic.hpp`, `source_location.hpp`, `concepts.hpp`, `cstr.hpp`, `fmt.hpp`, `sys.hpp` | `IsIntegralV`, `IsSameV`, `RemoveCvT`, `Move`, `Forward`, `Swap`, `NumericLimits<T>`, `Place`/placement new, `Atomic<T>`/`MemoryOrder`, `SourceLocation`, `cstr::{Len,Cmp,Copy,FindChar}`, `fmt::TextBuilder`/`FormatDouble`/`ParseFloat`, `sys::RawSyscall`/`Errno`/error constants |
| Allocators | `allocator.hpp/.cpp` (`ftl::Heap`), `mt.hpp/.cpp` (`ftl::mt`) | `Heap::{alloc,alloc_zeroed,realloc,dealloc,validate,report_leaks}`; `mt::alloc/dealloc/realloc`, `mt::{Mutex,SpinMutex,SharedMutex,ConditionVariable,Semaphore,Latch,Barrier,Once,Atomic,Thread,ThisThread,LockGuard}` (`ThisThread::sleep_for/yield`) |
| SF containers/string | `containers.hpp`, `vector.hpp`, `string.hpp`, `deque.hpp`, `list.hpp`, `map.hpp`, `set.hpp`, `queue.hpp`, `stack.hpp`, `ring_buffer.hpp`, `array.hpp`, `span.hpp`, `optional.hpp`, `pair.hpp`, `locked.hpp`, `hash.hpp` (`ftl::sf`, `ftl::sf::mt`) | `Vector`, `String` (16 B, 15-char SSO, binary-safe), `HashMap`, `Deque`, `List`, `Array<T,N>`, `Span`, `Optional`, `Pair`, `RingBuffer`; `mt::{Locked,Vector,HashMap,String}` (`Locked`/`Vector` have `WithLock`/`TryWithLock`; all four have `edit`/`view` one-lock callbacks) |
| Smart pointers | `ptr.hpp` (`ftl::sf`) | `UniquePtr`, `UniquePtr<T[]>`, `SharedPtr`, `WeakPtr`, `make_unique`, `make_unique_array`, `make_shared`, `DeleteObject` |
| Parallel | `parallel.hpp` (`ftl::mt`), `scheduler.hpp/.cpp` (`ftl::sf`), `core/concurrency.hpp` (`ftl::mt`) | SF legacy: `Scheduler` (worker pool), `Executor`, `ParallelFor` Static/Dynamic/Guided, `ParallelReduce/Sum/Min/Max`, `ParallelTransform`, `TaskGroup`, `Scope`, `Pipeline<T>`, `ThreadLocal<T>`. Core OOP: `pool`, `slice`, `ThreadPool`, free `parallelFor`/`parallelReduce`, `DefaultThreadPool()`, `hardwareThreads`, `Counter<T>`, `Flag`, `Channel<T>`, locked `mt::vector<T>`, `sort::basic` |
| Algorithms/vectorize | `algorithms.hpp` (`ftl::algo`/`ftl`), `vectorize.hpp` | in-place `Sort/StableSort/PartialSort/Bounds/Search/Min/Max/Transform/Reduce`; `FTL_VECTORIZE_ZONE_BEGIN/END`, `FTL_TARGET_AVX2` |
| Math | `math/math.hpp` (`ftl::ma`) | `core`: `Vec2/3/4`, `Mat3/4`, `Quat`, `DualQuat`; `geo`: Ray/Aabb/Obb/Sphere/Capsule/Triangle/Frustum; `phys`: integrators/inertia/contacts/XPBD; `render`: PBR/ACES/sRGB; `noise`/`interp`/`rng`; explicit `ftl::ma::scalar`/`avx2`, runtime `ftl::ma::Simd` (AVX2 max 256-bit, scalar fallback/tails) |
| Reactor (SF alias) | `reactor.hpp/.cpp`, `core/reactor.hpp` (`ftl::sf::net` = `ftl::net` alias) | `Reactor<Backend>`, `Event`, `ReadyEvents`, `Interest`, `EventMask`, `ReactorToken`, concept `ReactorBackend`; backends `EpollBackend`, `IoUringBackend<N>`, `KqueueBackend`, `PollBackend<N>`, `SelectBackend<N>`; `ReactorBackendKind`, `DetectBestBackend()`, `BestReactorBackend` |
| Highload server facade | `network.hpp/.cpp` (`ftl::sf::net`) / core `ftl::net` (`core/network.hpp`, `core/packet.hpp`) | Core OOP primary: `Server<Handler>` alias of `HighloadServer<Handler, BestReactorBackend>`, `makeServer<Handler>()`, `server.set` (`ServerSettings` proxy: fluent lowercase setters, applies on next `start()`, `value()`/`apply`/`reset`/`valid`), lowercase `start`/`stop`/`shutdown`/`running`/`port`/`workerCount`/`workers`/`config`/`stats`/`backendName`/`wakeWorker`/`wakeAll`, `PacketBuilder`, `Connection::{send,sendFrame,close,closeAfterWrite,closeNow,id,open,isOpen,workerId}`. Pascal legacy: `HighloadServer`, `ReactorServer`, `HighloadHandler` (`OnData`, `OnFrame`, `OnOpen`, `OnClose`, `OnReject`), `ServerConfig` fields, `Connection::{Send,SendFrame,AcquireOutput,CommitOutput,MarkRequestComplete,SetPhase}`, `WorkerContext`, `ServerStats`/`WorkerStatsFor`, `CloseReason`; auto io_uring→epoll→kqueue→poll→select; thread-per-core SO_REUSEPORT, per-worker Reactor/eventfd/timers/slots/pool, keep-alive, deadlines, backpressure, FrameDecoder zero-copy |
| Sockets/codec | `network.hpp` (`ftl::sf::net`), `network_codec.hpp` (`ftl::nw`) | `Address`, `Socket`, `TcpListener`, `TcpStream`, `UdpSocket`, `Poll`; `ByteSpan`/`MutableByteSpan`, `Buffer`, `BufferPool`, `ByteReader/Writer`, `EncodeFrame/TryDecodeFrame/FrameDecoder`, `TransportOps`, `Packet`; `PacketBuilder` (`core/packet.hpp`: `type`/`flags`/`endian`/`u8..u64`/`i16..i64`/`varU64`/`text`/`cstr`/`payload`/`bytes`/`lengthPrefixed`/`add<T>`/`data`/`size`/`empty`/`encodedSize`/`ok`/`error`/`encode`/`send`/`sendRaw`/`clear`/`reset`); `nw::Connection`, `PlainCodec`, `EncryptedCodec` (ChaCha20-Poly1305/AAD/replay window), `PacketGuard`, `WirePipeline`, `Result` |
| Crypto (experimental) | `crypto/crypto.hpp` (`ftl::sf`) | SHA-256/512, SHA-3/SHAKE, HMAC/HKDF/PBKDF2, BLAKE2b/s, BLAKE3, Argon2i/d/id (caller workspace), ChaCha20/Poly1305/AEAD, XChaCha20, AES-CTR/GCM/SIV, ASCON, SipHash-2-4/1-3, Threefish-256/512, Base64/hex, `SecureRandom::Fill/Bytes/U32/U64`; `Zeroize()`/destructors wipe internal keys; caller buffers not auto-wiped |
| Random | `random.hpp` (`ftl::random<T>`, `ftl::rng`) | SF-free core; returns `ftl::string`, takes `ftl::span`. Primary OOP `template <typename T> class ftl::random` (arithmetic `T`, aliases `uint16_t`/`usize` etc. in `types.hpp`): `random()/random(seed)/random(seed, stream)`, `seed(seed[, stream])`, `reseedFromOS()`, `jump()`; `gen()`/`gen(low, high)`/`gen(low, high, out)`/`operator()` (inclusive integer `[low,high]`, half-open floating `[low,high)`), `chance(p=0.5)`, `real(low=0, high=1)`, `normal(mean=0, stddev=1)`, `fill`/`bytes`, `shuffle(ptr,count)`/`shuffle(span)`, `pick(ptr,count)`/`pick(span)`, `text(length[, alphabet])`/`string`, CSPRNG `hex(byteCount[, uppercase])`/`token(byteCount)`/`tokenString(chars)`/`uuid()`/`tokenBytes(out, count)`. Advanced/back-compat `ftl::rng`: `Random` (xoshiro256**, `Seeded`, `Seed`, `SeedStream`, `SeedFromOS`, `ReseedFromOS`, `NextU32/U64`, `Jump`, `Bool`, `RangeU32/U64/Range`, `Bounded*`, `Float/Double/FloatRange/DoubleRange`, `Normal`, `Fill/Bytes`, `Shuffle`, `Choice`, `String`, static `HexString/Hex/TokenBytes/Token/TokenString/UUIDv4`), `ThreadRandom`, `FillRandom`, `SecureBytes`, `SecureRandomAdapter`, free token helpers. Old namespace `ftl::random` migrated to `ftl::rng`; xoshiro is non-crypto; tokens use OS CSPRNG |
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
ftl::random<uint16_t> cords;
uint16_t cord = cords.gen(0, 100);
ftl::random<int> dice(42u);
int die = dice.gen(1, 6);
double unit = dice.real(0.0, 1.0);
bool lucky = dice.chance(0.25);
ftl::string token = dice.token(16);
ftl::rng::Random& threadRng = ftl::rng::ThreadRandom();
uint32_t roll = threadRng.RangeU32(1u, 6u);
ftl::string alnum = ftl::rng::TokenString(32);
ftl::time::sleep::nano(100);
```

For SF checked code / prototype / stable-release containment:
```cpp
#include "ftl_sf.hpp"           // optional SF layer (target ftl)
ftl::sf::vector<int> v;  v.push_back(1);
ftl::sf::string s("ok");
ftl::sf::hashMap<int, int> m; m.insert(1, 2);
```

Random OOP semantics and migration:
- `ftl::random<T>` requires arithmetic `T`; default ctor OS-seeds via CSPRNG
  (counter fallback); `random(seed)` / `random(seed, stream)` deterministic;
  `seed`, `reseedFromOS`, `jump` return `random&`.
- Integer `gen()`/`gen(low, high)` inclusive, `low >= high` returns `low`;
  floating `gen(low, high)`/`real(low, high)` in `[low, high)` with safe
  fallback on reversed/non-finite bounds; `gen(low, high, out)` returns bool.
- `fill`/`bytes`, `shuffle`, `pick`, `text`/`string` use the xoshiro256** PRNG;
  `hex`/`token`/`tokenString`/`uuid`/`tokenBytes` and `ftl::rng::SecureBytes`
  use the OS CSPRNG. Never use PRNG output for secrets.
- Low-level namespace is `ftl::rng` (not `ftl::random::`); `Random`,
  `ThreadRandom`, `FillRandom`, `SecureBytes`, token helpers stay available as
  advanced/back-compat API.

OOP concurrency (core `core/concurrency.hpp`; `ftl.hpp` includes it):
```cpp
ftl::mt::Counter<uint64_t> counter(0);
counter.add(2);
ftl::mt::Flag ready;
ready.set();
ftl::mt::Channel<int> ch(4);
ch.send(7);
int got = 0;
ch.recv(got);

ftl::mt::pool task([&counter](int amount) noexcept {
    (void)counter.add(static_cast<uint64_t>(amount));
}, 5);
task.parallel(4).sync();

ftl::vector<int> data;
data.push_back(3); data.push_back(1); data.push_back(2);
ftl::mt::slice(data).chunks(0).for_each([](int& v) noexcept { v *= 2; });
ftl::mt::slice(data).chunks(4).sort();
int total = ftl::mt::slice(data).reduce(0, [](int acc, int v) noexcept {
    return acc + v;
});

ftl::mt::vector<int> locked;
locked.push_back(7);
int first = locked.view([](const auto& raw) noexcept {
    return raw.empty() ? -1 : raw[0];
});
ftl::sort::basic(locked);

ftl::mt::ThreadPool workers;
workers.set.workers(4).queue(1024);
workers.start();
bool posted = workers.submit([]() noexcept {});
workers.waitIdle();
workers.stop(true);
```

- `mt::pool(fn[, args...])`: inline stored callable/args (<=256 B each);
  `args(...)`, `parallel(width=0)` (0 = all cores), `start()` (width 1),
  `start(width)` (0 = all cores), `sync()` (runs current width; inline if
  width<=1), `async()` (launches without waiting), `wait()` (false from own
  worker), `stop()`; chain returns `pool&`; destructor waits and stops;
  callable may take bound args or bound args + `Uint32 workerIndex`.
- `mt::slice(container|ptr,count|span).chunks(K)`: `K=0` selects auto
  `hardwareThreads()`; `for_each(element&)`, `run(span<T> | (T*,T*))`,
  `sort()` (parallel chunk sort + merge, mutable elements only),
  `reduce(initial, (acc, element))`; no mutex in loops; works with
  `ftl::vector`, `ftl::span`, C arrays and containers exposing data/size.
- `mt::vector<T>`: `.edit(fn)` / `.view(fn)` hold one mutex per block; plus
  `push_back`/`emplace_back`/`pop_back`/`size`/`capacity`/`empty`/`clear`/
  `reserve`/`snapshot`. SF `ftl::sf::mt::{Locked,Vector,HashMap,String}` also
  provide `edit`/`view` (`Locked`/`Vector` add `WithLock`/`TryWithLock`).
  `ftl::sort::basic(T*, count)`, `(span<T>)`, `(ftl::vector<T>&)`,
  `(ftl::mt::vector<T>&)`, `(ftl::sf::mt::Vector<T>&)`.
- `Counter<T>`: `inc`/`dec`/`add`/`sub`/`get`/`set`/`try_set`/`reset`/
  `exchange` (+ `++`/`--`). `Flag`: `set`/`clear`/`raise`/`lower`/`get`/
  `test`/`toggle`/`wait(waitFor=true)` (no timeout). `Channel<T>`:
  `set.capacity(n)` (default 1024, 1..1<<20), `open`/`close`/`closed`/`send`/
  `try_send`/`recv`/`try_recv`/`size`/`capacity`/`empty`/`full`
  (`trySend`/`receive`/`tryReceive` camel aliases; auto-opens on first use).
- `ThreadPool`: `set.workers`/`threads(n)`, `set.queue`/`queueCapacity(n)`,
  `set.autoStart`, `start`/`stop(drain=true)`/`submit`/`post`/`waitIdle`/
  `waitIdleFor(ns)`/`running`/`workers`/`queued`/`stats`. Free
  `parallelFor(count, fn, chunkSize=0)` (`fn(index)` or `fn(begin,end)`) and
  `parallelReduce(count, initial, map, combine, chunkSize=0)` use
  `DefaultThreadPool()`.

OOP network (core `core/network.hpp` + `core/packet.hpp`; `ftl.hpp` includes
them):
```cpp
#include "ftl.hpp"

struct Echo {
    ftl::net::usize OnData(ftl::net::WorkerContext&,
                           ftl::net::Connection& conn,
                           ftl::net::ByteSpan data) noexcept {
        conn.MarkRequestComplete();
        return conn.send(data) ? data.Length : 0;
    }
    void OnClose(ftl::net::WorkerContext&, ftl::net::Connection&,
                 ftl::net::CloseReason) noexcept {}
};
static_assert(ftl::net::HighloadHandler<Echo>);

bool Serve() {
    ftl::net::Server<Echo> server;
    server.set.address(ftl::net::Address::LoopbackIpv4(0))
        .port(0).workers(4).backlog(1024).maxConnections(1024)
        .buffer(4096, 8192).maxInput(65536).maxOutput(1u << 20)
        .keepAlive(1000).frameCodec(true, 512).reusePort(true);
    if (!server.set.valid()) return false;
    if (server.start() != ftl::net::ReactorError::None) return false;
    ftl::net::PacketBuilder packet;
    packet.type(7).flags(1).u32(42).text("hello");
    bool ok = packet.ok() && server.running();
    server.stop();
    return ok;
}
```

- `Server<Handler>` is an alias of `HighloadServer<Handler,
  BestReactorBackend>`; `makeServer<Handler>()` returns a default instance.
  `ServerConfig` fluent setters: `address`, `port`, `workers`, `backlog`,
  `maxConnections`, `bufferBlockSize`, `bufferBlocks`, `buffer`,
  `maxInput`, `maxOutput`, `headerTimeoutMs`, `bodyTimeoutMs`,
  `readTimeoutMs`, `writeTimeoutMs`, `processingTimeoutMs`, `idleTimeoutMs`,
  `slowlorisTimeoutMs`, `keepAlive`, `reusePort`, `tcpNoDelay`,
  `frameCodec(enable, maxFramePayload=0)`, `maxFramePayload`, `context`,
  `listenIpv4`, `listenIpv6`, `apply`, `reset`, `valid`.
- `server.set` is non-copyable `ServerSettings` bound to the server config;
  changes apply on next `start()`; `value()` returns `ServerConfig&` (or const),
  `apply(config)`/`reset()`/`valid()` also available. Lowercase server methods:
  `start`, `stop`, `shutdown`, `running`, `port`, `workerCount`, `workers`,
  `config`, `stats`, `backendName`, `wakeWorker`, `wakeAll`.
- `Connection`: lowercase `send(ByteSpan|ptr,size)`, `sendFrame(type, flags,
  payload=ByteSpan())`, `close()`, `closeAfterWrite(reason)`, `closeNow(reason=
  CloseReason::LocalClose)`, `id()`, `open()`, `isOpen()`, `workerId()`.
  Pascal `Send`/`SendFrame`/`Close`/`MarkRequestComplete`/`AcquireOutput`/
  `CommitOutput` remain.
- `PacketBuilder(reserveBytes=128)` move-only: `type`, `flags`, `maxPayload`,
  `endian`, `clear` (clears payload/error, keeps metadata), `reset(type=0,
  flags=0)`, `reserve`, `payload`, `bytes`, `cstr`, `text`, `u8/u16/u32/u64`,
  `i16/i32/i64`, `varU64`, `lengthPrefixed`, `add<T>` (integral), `data`,
  `size`, `empty`, `encodedSize`, `ok`, `error`, `encode(MutableByteSpan,
  usize*)`, `send(Connection&)`, `sendRaw(Connection&)`; errors are sticky
  until `clear`/`reset`.

Parallel SF legacy (reuse Scheduler; caller participates; nested inline):
```cpp
ftl::sf::Scheduler pool(0); // 0 = hardware concurrency
pool.Start();
ftl::mt::ParallelFor(pool, n, [&](size_t i) noexcept { a[i] *= 2; });
// ParallelFor(pool, n, fn) / ParallelOptions options; options.mode=ExecMode::Dynamic
float sum = ftl::mt::ParallelSum(pool, n, [&](size_t i) noexcept { return a[i]; });
pool.Stop(true);
```

Highload server: core release `ftl::net::Server<Handler>` (alias of
`HighloadServer`) in `core/network.hpp` + `PacketBuilder` in `core/packet.hpp`
(zero SF deps) has the same concept/handler/config shape as SF
`ftl::sf::net::HighloadServer`; see `Tests/CoreNetworkTest.cpp`,
`Tests/CoreCryptoTest.cpp`, `Tests/HighloadTest.cpp`, `Tests/ReactorBench.cpp`,
`site/server.cpp` (core OOP facade). Never hand-roll epoll for app servers: use
`Server`/`HighloadServer`/`Reactor<Backend>`; keep pool caps bounded.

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
  (also ALL): ASan+UBSan+LSan memory pass and TSan thread pass, 47 tests each.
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
# SIMD caps (default AVX2 = 256-bit runtime-dispatched; AVX-512 only via explicit FTL_SIMD_FUN_512/ALL_512 annotations)
cmake -S . -B build-sse2 -DCMAKE_BUILD_TYPE=Release -DFTL_SIMD_LEVEL=SSE2
cmake -S . -B build-scalar -DCMAKE_BUILD_TYPE=Release -DFTL_SIMD_LEVEL=SCALAR
```

- Examples: `Examples/QuickStart.cpp`, `Examples/Calculator.cpp` (expression REPL/parser; `--smoke`/`--eval`/`--bench`), `Examples/Battleship.cpp` (console game; `--smoke`/`--bench N`). STL game baseline `Tests/BattleshipStl.cpp`.
- Stress/Safety compare: `Tests/StressCompare.cpp` (`-DSTRESS_VARIANT_CORE|SF|STL`, `-DSTRESS_LABEL=...`), `Tests/StressSafetyProbe.cpp` (`-DPROBE_FTL_CORE|PROBE_FTL_SF|PROBE_STL`), `Tests/StressCompare.rs` (uncompiled, rustc absent), report `STRESS_REPORT.md` (FTL core/SF tiers vs STL/hardened STL; honest caveats: FTL core ASan misses custom allocator redzones).
- 47 CTest targets incl core (`core_containers_test`, `core_network_test`, `core_crypto_test`, `core_no_sf_audit`), `forensics_test`, `stl_bridge_test`, `freestanding_probe`, `platform_matrix_test` + `no_stl_audit` + `crypto_vector_test`; benchmarks:
  `framework_bench`, `parallel_bench`, `math_bench`, `algorithms_bench`,
  `nt_bench`, `reactor_bench`.
- `sh Tests/audit_no_stl.sh` (outside Tests/Bridge must be zero `std::`/std headers; library/app code must not include Bridge; freestanding core zero undefined libc symbols).
- `sh Tools/run_simd_matrix.sh` (builds/tests GCC+Clang x `FTL_SIMD_LEVEL=SCALAR|SSE2|AVX2`;
  CMake default is `AVX2`, i.e. runtime-dispatched 256-bit AVX2 max; AVX-512 is
  never emitted automatically, only explicit `FTL_SIMD_FUN_512`/`FTL_SIMD_FUN_ALL_512`
  function annotations opt in; direct compile accepts `-DFTL_SIMD_MAX_LEVEL=0|1|2`;
  default binary keeps CPUID dispatch + scalar/SSE2 fallbacks for older CPUs on
  the same OS; no global `-mavx2`/`-march=native`, only per-function target attributes).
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


## STL bridge, extreme benchmarks and portability probes (2026-12-21)

- **Forced SIMD function macros (`vectorize.hpp`, v0.4.0-beta):** place before a
  function definition: `FTL_SIMD_FUN_128` (SSE2), `FTL_SIMD_FUN_256` (AVX2),
  `FTL_SIMD_FUN_512` (AVX-512 explicit opt-in, prefer-vector-width=512),
  `FTL_SIMD_FUN_ALL` (`target_clones("default","sse4.2","avx","avx2")`),
  `FTL_SIMD_FUN_ALL_512` (plus `"avx512f"`). GCC adds
  `optimize("O3","tree-vectorize","tree-slp-vectorize")`; Clang uses -O2/-O3
  vectorization (add `FTL_IVDEP`/`FTL_VECTORIZE_LOOP_BEGIN` around hot loops).
  `FTL_SIMD_MAX_LEVEL` caps: level 2 default (256-bit library max; `_512`/`ALL_512`
  explicit opt-in), level 1 clamps to 128-bit, level 0 no-ops. `target_clones`
  multiversioning requires hosted Linux x86 GCC/Clang and is disabled (plain
  functions) under ThreadSanitizer (`__SANITIZE_THREAD__`); elsewhere `ALL*`
  degrades to a plain function and fixed targets degrade to no-ops off x86.
  Test: `simd_fun_test`; `Tools/run_simd_matrix.sh` includes it.
- **STL bridge (opt-in boundary header, NOT included by `ftl.hpp`/`ftl_sf.hpp`):**
  `Bridge/StlBridge.hpp`, namespace `ftl::bridge`:
  `toFtl`/`toStl`/`moveToFtl`/`moveToStl` for `std::vector`, `std::string`,
  `std::array`, C arrays, `std::deque`, `std::list`, `std::optional`;
  `toFtlMap(std::map|std::unordered_map)` -> `ftl::hashMap`,
  `toStlMap`/`toStlMapAs<StdMap>` -> STL maps;
  zero-copy `viewFtl`/`viewStl`/`mutableViewFtl`/`mutableViewStl` for
  vector/array/string/string_view/span. Binary strings and embedded NULs are
  preserved. Core/SF library headers must never include `Bridge/*`; the no-STL
  audit exempts only `Bridge/*` and enforces that library/app code does not
  include it. Tests: `Tests/StlBridgeTest.cpp`.
- **Extreme benchmark harness:** `Tests/Bench/BenchHarness.hpp` +
  `Tests/Bench/BenchMain.cpp`; suites `hft`, `highload`, `gfx`, `gui`,
  `drivers`, `torture` (including `torture_sf_matrix`). Default 7 trials,
  0.1 ns reporting (`%.3f` ns/op), median/p50/p99/p99.9/max over trials,
  optional per-op tail (`tail_count`, `p50/p99/p99.9/max`), bit-exact checksum
  and identical `ops` gate, JSON output. CLI:
  `extreme_bench --trials 7 --suite <name> --case <name> --json out.json --mode LABEL [--require-mean 1.5 --require-min 1.0]`;
  `--list`; `--allow-few-trials` only for development. CMake targets:
  `extreme_bench` (SF build with `FTL_BENCH_SF=1`) and `extreme_bench_core`
  (`ftl_core`). Matrix scripts: `Tools/run_extreme_matrix.sh`
  (`speed|lto|size|sf|sanitize|freestanding|all`) and `Tools/run_sf_matrix.sh`.
  Latest pinned run (7 trials, CPU 23, strict `-O3 -DNDEBUG`): GCC 30/33 wins,
  mean 1.579x / geomean 1.465x; Clang 29/33 wins, mean 1.504x / geomean 1.426x;
  GCC LTO mean 1.590x; GCC `-Os` mean 1.507x, Clang `-Oz` mean 1.667x; SF
  LIGHT/MEDIUM/HARD GCC means 1.557/1.547/1.560x, Clang HARD 1.468x (HARD
  `torture_sf_matrix` 0.397x/0.429x is expected check overhead vs unchecked STL).
  Full 33-case table/fairness notes: `README.md` extreme suite and
  `STRESS_REPORT.md` section 10.
- **SF safety engine (Debug analytics + Release containment):** `forensics.hpp`
  and `containment.hpp` are included by `ftl_sf.hpp`; `Tests/ForensicsTest.cpp`
  and `Tests/SfMatrix.cpp` cover them.
  - `ftl::sf::forensics` (Debug only; Release compiles out to no-ops):
    `BugClass` (`BoundsRead/Write`, `UseAfterFree`, `DoubleFree`, `InvalidFree`,
    `UninitializedRead`, `Overflow`, `Leak`, `DataRace`, `Corruption`,
    `NullAccess`, `Aliasing`, `None`), `Report`/`Finding`, `AuditScope`,
    `SetAuditMode`/`AuditMode`/`BeginAudit`/`EndAudit`, `Reset`/`SetEnabled`,
    `ShadowRecordAlloc`/`ShadowCheckFree`/`ShadowMarkFreed`/`CheckRead`/
    `CheckWrite`/`GetShadowStats`, `RecordBoundsRead/Write`,
    `RecordUseAfterFree`, `RecordDoubleFree`, `RecordInvalidFree`,
    `RecordUninitializedRead`, `RecordOverflow`, `RecordLeak`,
    `RecordCorruption`, `RecordNullAccess`, `RecordAliasing`, `RecordRace`,
    `FinalizeLeaks`, `Analyze`, `FormatReport`, `EmitReport`, `RootCause`,
    `RootCauseCode`. Rule IDs `FORENSIC-HEUR-*`; findings carry severity,
    confidence, count, causal chain/cause site, bilingual explanation/fix,
    recommended containment action. Shadow tracker is bounded 4096 entries,
    allocation-free, all Debug tiers; overflow sets grace flag. Default Debug
    audit=false remains fail-fast trap; `AuditScope` records+contains policy-
    aware failures for one-run multi-bug analysis; `FatalFailure`/explicit
    `OR_TRAP` remain always fatal.
  - `ftl::sf::containment` (active failure path in Release; Debug logging path
    also updates stats): `Action` (`Ignore`, `ReturnFalse`, `UseSink`, `Clamp`,
    `Rebuild`, `Quarantine`, `ClearCorrupted`, `Fallback`), `BugKind`, `Stats`,
    `Decision`, `OnFailure`, `RecommendedAction`, `GetStats`, `ResetStats`.
    Rate limiter allows first 1024 logs then every 256th repeating site; no
    locks on success paths; no allocation; Release never traps; bilingual
    EN/RU logs stay active. Shadow tracker is compiled out in Release.
  - Hard allocator Debug shadow detects double/invalid free across all tiers;
    Release Hard keeps canary/registry quarantine; Light/Medium Release keep
    contract checks. `FTL_SAFETY_COMPILE` nested memory/threads passes include
    `forensics_test`.
- **Platform probes:** `Tools/platform_matrix.sh` cross-checks freestanding
  core headers for x86_64/aarch64/armv7/riscv64 Linux, aarch64/armv7 Android,
  wasm32, x86_64/arm64 Darwin and ARM64 kernel headers; `Tests/FreestandingProbe.cpp`
  is the strict `-ffreestanding -nostdinc++ -fno-rtti -fno-exceptions -Werror`
  build/run probe; results/limitations are in `STRESS_REPORT.md` section 9.
- **Clock/CRC changes:** `ftl::time::now_ns()`/`now::nano()` map a calibrated
  hardware counter to the monotonic epoch only when calibration is marked
  stable (seqlock-published scale+offset pair, bracketed-midpoint calibration,
  monotonic continuity clamp on recalibration) with raw OS monotonic fallback;
  freestanding disables hardware calibration and stays bounded. `ftl::net::Crc32`
  uses scalar 8x256 slicing-by-8 tables (exact CRC-32, seed-compatible) with
  byte-assembly loads for stable Clang codegen; `ByteReader/WriteBytes` varint
  and byte-copy paths use `FTL_NET_ALWAYS_INLINE` so Clang keeps codec state in
  registers. Cross-target fixes: `sys.hpp` exit guard uses `#if FTL_SYS_RAW_LINUX`;
  `core/clock.hpp` 32-bit/no-int128 fallback marks unused `scale`; per-OS
  `ClockMonotonic` IDs cover Darwin/BSD/Linux.
- **Benchmark fairness notes (2026-12-21):** all 33 cases use identical inputs,
  RNG/logical work and bit-exact checksums on both sides. STL references are
  idiomatic (`std::sort`, `std::unordered_map`, raw loops); FTL's public API
  contributes the integral `ftl::Sort` MSD/LSD radix fast path (accepted as a
  public feature). For HFT/Gfx hot loops the AVX2/SSE kernels in
  `Tests/Bench/BenchGfx.cpp` (`HasAvx2()` runtime dispatch + scalar fallback)
  are benchmark-local hand-vectorized reference paths, not calls to a public
  FTL SIMD API; `gui_layout_dirty_tree` uses the same implicit ternary tree
  representation on both sides. Shared helpers where parity matters:
  `HlParseJsonGeneric` on both sides, slicing-by-8 CRC on both sides, equivalent
  bitmap/IRQ ordering, direct wire encode/decode, same `std::thread` harness for
  lock-free ring tests, explicit acquire/release std atomics on the STL IRQ side.
  Near-parity controls (lock-free rings, mutex, bitmap, IRQ log, cache chase,
  wire codec) land ~0.95–1.05× on a noisy host; strict freestanding codec is
  1.029× Clang / 1.388× GCC. Average speedup is the target, not every-case wins.

## Pitfalls checklist before editing

- Core release files (`ftl.hpp`, `core/*`, `random/convert/time`, SF-free math)
  must NOT include `config/contract/diagnostics/checks/alloc.hpp`, root SF
  containers/clock/scheduler/parallel/network/reactor, or use `std::`/CRT;
  run `Tests/audit_core_no_sf.sh`. Core container types lowercase-first
  (`ftl::vector`, `string`, `deque`, `list`, `hashMap`); keep SF aliases too.
- Random namespace: use `ftl::rng::Random`/`ThreadRandom`/token helpers for
  low-level/back-compat code and `ftl::random<T>` for user-facing typed random;
  never reintroduce a `ftl::random::` namespace (conflicts with the template).
  New OOP network/concurrency headers `core/network.hpp`, `core/packet.hpp`,
  `core/concurrency.hpp` stay SF-free; `server.set` changes apply on next
  `start()`, `mt::vector` locks are non-recursive (no nested `edit`/`view`).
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
