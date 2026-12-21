# FTL — Freestanding Template Library

[![CI](https://github.com/KAban24/FTL/actions/workflows/ci.yml/badge.svg)](https://github.com/KAban24/FTL/actions/workflows/ci.yml)
[![Docs — GitHub Pages](https://img.shields.io/badge/docs-GitHub%20Pages-9ccc65?style=flat-square)](https://kaban24.github.io/FTL/)
[![License — Apache 2.0](https://img.shields.io/badge/license-Apache--2.0-blue?style=flat-square)](LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?style=flat-square)](#)
[![Beta](https://img.shields.io/badge/status-beta%20v0.2.0--beta-orange?style=flat-square)](#status-and-limitations)

**Documentation: [kaban24.github.io/FTL](https://kaban24.github.io/FTL/)** — 92-page bilingual EN/RU manual (API, benchmarks, 3D lab, roadmap, community, Telegram DM [@kaban2402](https://t.me/kaban2402)).

**C++20 low-level runtime, safety framework, highload networking and engine tooling — without STL, CRT, exceptions, RTTI or virtual dispatch in library and application code.**

`C++20` · `-fno-exceptions -fno-rtti` · header-first · `Apache-2.0` · **v0.2.0-beta** · Linux x86-64 usermode verified

FTL is a self-contained C++20 library for systems, network services, real-time/embedded and engine-adjacent code. It has **two release paths**:

- **Core release (`ftl.hpp` + `ftl_core`) — maximum speed, zero SF.** Pure `ftl::` core containers (`ftl::vector`, `ftl::string`, `ftl::deque`, `ftl::list`, `ftl::hashMap`, ...), core highload network (`ftl::net::Server<Handler>` with fluent `server.set` and `PacketBuilder`), crypto (`ftl::crypto`), OOP random (`ftl::random<T>`, low-level `ftl::rng`), convert, hybrid sleep, math, algorithms, core concurrency (`ftl::mt::pool`, `slice`, `ThreadPool`, `Counter`, `Flag`, `Channel`, `mt::vector`), OS/native APIs. No `SF_SAFETY_LEVEL`, no contracts, no diagnostics code, no logs, no per-operation checks. Core headers compile and link without SF headers/sources; `Tests/audit_core_no_sf.sh` proves it.
- **SF release/debug layer (`ftl_sf.hpp` + `ftl`) — optional stability/debug crutch.** Checked `ftl::sf::` containers, smart pointers, contracts, bilingual EN/RU diagnostics, Scheduler/parallel, SF network layer. Debug SF = fail-fast (`ftl::Trap()`); **Release SF = soft containment: bugs are logged and held, program stays alive** (bool `false`, thread-local OOB sink, ignored double-free, clamps). Use it for prototypes, debugging, staging, or a release build where stability matters more than the last percent of performance.

Naming convention for FTL releases: first word lowercase, subsequent words camelCase — `ftl::vector`, `ftl::string`, `ftl::deque`, `ftl::list`, `ftl::hashMap`, `ftl::ringBuffer`, `ftl::uniquePtr`/`sharedPtr`, plus fluent objects such as `ftl::random<T>`, `ftl::mt::pool`, `ftl::mt::slice`, `ftl::net::PacketBuilder` and `server.set`. SF checked aliases `ftl::sf::vector`, `ftl::sf::string`, `ftl::sf::hashMap` exist alongside legacy PascalCase names.

**Contents:** [Priorities](#engineering-priorities) · [Highlights](#highlights) · [Quick start](#quick-start) · [OOP fluent primitives](#oop-fluent-primitives) · [Safety model](#safety-model) · [Highload networking](#highload-networking) · [Cryptography](#cryptography) · [Benchmarks](#benchmarks-fresh-final-run-one-noisy-host) · [Projects, STL comparison and stress test](#projects-stl-comparison-and-stress-test) · [Verification](#verification-v020-beta) · [Repository layout](#repository-layout) · [Build and test](#build-and-test) · [Status and limitations](#status-and-limitations) · [License](#license)

## Engineering priorities

1. **Correctness and verified behavior first.** Crypto changes are checked against RFC/NIST/OpenSSL vectors, scalar and accelerated paths must agree bit-for-bit, and container/parser changes keep deterministic workload checksums.
2. **Speed on hot paths with size-aware builds.** Runtime-dispatched x86 fast paths (`AVX2` up to 256 bits, `AES-NI`, `PCLMUL`, `SHA-NI`) with a correct scalar fallback: bulk memory copy/move/fill/find, trivially-copyable container copies/shifts, SSO strings, integer parse/format, sorting, and crypto primitives. Hot loops avoid allocation, per-block dispatch and redundant zeroing. `FTL_OPTIMIZE_FOR_SIZE=ON` switches to `-Os` (GCC) or `-Oz` (Clang) with LTO and keeps container/memory hot paths fast instead of outlining them.
3. **Safety is a selectable layer, not hidden core overhead.** `ftl.hpp`/`ftl_core` stay raw and fast; `ftl_sf.hpp`/`ftl` adds contracts, checked containers, Debug fail-fast and Release soft containment. Sanitizer profiles (`FTL_SAFETY_COMPILE`) and constant-time/wipe rules apply to crypto regardless of tier.
4. **Binary size and footprint.** `ftl_core`/`ftl` propagate `-ffunction-sections -fdata-sections` and `-Wl,--gc-sections`, omit unwind tables in non-sanitizer builds, avoid per-TU constructors/atexit-pinned globals and keep allocator metadata compact. The static executable carries its own runtime, so raw executable bytes are not directly comparable to a dynamically linked STL binary whose implementation lives in `libstdc++.so`; total deployed footprint (executable + runtime) is much smaller. See **Size-optimized builds** below.
5. **Zero STL/CRT and portability.** Library code uses no `std::`/C++ standard headers, no exceptions/RTTI/virtual dispatch, and no libc calls in freestanding paths; every SIMD path compiles out cleanly (`SF_CRYPTO_DISABLE_SIMD`, `FTL_MEM_DISABLE_AVX2`, `FTL_MA_FORCE_SCALAR`).
6. **Measure, don't claim.** Benchmarks live in `Tests/` with identical checksums across variants; numbers are from one noisy host and are not universal guarantees.

## Highlights

- **Zero-SF core release path.** `ftl_core` target and `ftl.hpp` core umbrella; lowercase core containers in `core/` (`vector`, `string`, `deque`, `list`, `hashMap`, `optional`, `array`, `span`, `ringBuffer`), release network `ftl::net::{Reactor, HighloadServer, Server, ServerSettings, PacketBuilder, BufferPool, FrameDecoder, ...}` (`core/network.hpp`, `core/packet.hpp`, `core/reactor.hpp`), OOP concurrency/pool/slice in `core/concurrency.hpp` (`ftl::mt::pool`, `slice`, `ThreadPool`, `Counter`, `Flag`, `Channel`, locked `mt::vector`), crypto facade `ftl::crypto::*` (`core/crypto.hpp`), SF-free `random.hpp` (`ftl::random<T>` + `ftl::rng` back-compat namespace)/`convert.hpp`/`time.hpp`/`math`. Zero forbidden SF headers in dependency graph, zero SF symbols linked.
- **Optional SF stability layer in Release too.** Debug SF stops at the fault with bilingual diagnostic + `ftl::Trap()`; Release SF soft-contains active tier failures: EN/RU log, `false`, thread-local out-of-bounds sink, ignored double-free — the process keeps running.
- **No STL / no CRT in library and application code.** Zero `std::` and zero C++ standard headers outside `Tests/`; own FTL replacements (`traits.hpp`, `utility.hpp`, `limits.hpp`, `placement.hpp`, `atomic.hpp`, `source_location.hpp`, `concepts.hpp`, `cstr.hpp`, `fmt.hpp`, `sys.hpp`). `Tests/audit_no_stl.sh` enforces it and compiles a freestanding core object with zero undefined libc symbols.
- **Three named safety tiers + automatic build-config behavior.** `SF_SAFETY_LEVEL_LIGHT`, `SF_SAFETY_LEVEL_MEDIUM` (default), `SF_SAFETY_LEVEL_HARD`. Debug builds stop at the fault with a bilingual diagnostic and `ftl::Trap()`; Release builds stay alive with soft containment (log EN/RU, `false`, thread-local out-of-bounds sink, ignored double-free).
- **Contract engine (`contract.hpp`).** `FTL_CONTRACT`, precondition/postcondition/invariant/bounds/null/overflow/alignment/range/no-overlap/finite/thread-owner/canary/liveness macros, `FTL_CHECKED_INDEX`, hooks and rate filter, bilingual format `file:line:col: error: [FTL-CONT-XX] EN: ... | RU: ... | expr: ... | FIX: ...`.
- **Highload/Reactors:** measured **~0.95–1.0M RPS at C1K** and **~0.73–0.76M RPS at 10,000 concurrent connections** with 8 workers on one noisy host; fastest at C1K epoll, C10K epoll/io_uring close within noise. See table and caveats.
- **Complete math/parallel layer.** Core OOP concurrency: `ftl::mt::pool`, `ftl::mt::slice`, `ThreadPool` + free `parallelFor`/`parallelReduce`, lock-free atomic `Counter`/`Flag`, `Channel<T>`, locked `mt::vector` with `edit`/`view` and `sort::basic`; plus SF `ParallelFor` Static/Dynamic/Guided, `ParallelReduce`, `TaskGroup`, `Pipeline<T>`, `ThreadLocal<T>`, `Scheduler`. Math: vectors/matrices/quaternions/dual quaternions, geometry, ray tests, PBR, noise, XPBD, explicit `scalar`/`avx2`/`Simd` dispatch (AVX2 max 256-bit, scalar tails).
- **Verified cryptography (experimental status).** 172,304 checks against official RFC/NIST/official vectors for SHA-2/3/SHAKE, BLAKE2/3, HMAC/HKDF/PBKDF2, Argon2, ChaCha20/Poly1305/XChaCha20, AES-CTR/GCM/SIV, ASCON, SipHash, Threefish, Base64/hex; constant-time tag/secret comparison; optimization-resistant secure wipe. See [`CRYPTO_AUDIT.md`](CRYPTO_AUDIT.md) — **not externally audited, not production TLS**.
- **Practical utilities.** `random.hpp` (`ftl::random<T>` typed fluent generator + low-level `ftl::rng::Random`, xoshiro256**, unbiased ranges, distributions, OS-seeded secrets/tokens/UUIDv4), `convert.hpp` (checked string ↔ int/float/bool/hex), `time.hpp` (`ftl::time::sleep::nano(100)`, hybrid sleep), `nt.hpp` raw native OS layer, `os/` abstraction, console, filesystem, mmap, Linux kernel module demo.

---

## Quick start

Build and run the quickstart example:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/quickstart
```

```cpp
#include "ftl.hpp"   // core release umbrella (zero SF)

int main() {
    ftl::print("FTL — Freestanding Template Library (core release)");

    ftl::vector<int> values;
    for (int i = 1; i <= 8; ++i) {
        values.push_back(i * i);
    }

    ftl::string text = ftl::conv::ToString(values[7]);
    int parsed = 0;
    const bool ok = ftl::conv::TryParse<int>(text.c_str(), &parsed);

    ftl::random<uint16_t> cords(42u);
    const uint16_t die = cords.gen(1, 6);
    const ftl::string token = ftl::rng::TokenString(16);

    ftl::time::sleep::nano(100);   // sleeps 100 ns
    ftl::print("value =", parsed, "die =", die,
               "token =", token.c_str(), "ok =", ok);
    return 0;
}
```

Direct compile of the core release path without SF sources:

```sh
g++ -std=c++20 -O2 -DNDEBUG -fno-exceptions -fno-rtti \
  -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow \
  -Wcast-align -Wdouble-promotion -Wformat=2 -Werror -I. \
  Examples/QuickStart.cpp allocator.cpp mt.cpp console.cpp filesystem.cpp \
  mmap.cpp os/error.cpp os/system.cpp os/environment.cpp os/process.cpp \
  os/dynamic_library.cpp os/pipe.cpp os/terminal.cpp os/virtual_memory.cpp \
  nt.cpp -pthread -ldl
```

CMake targets: **`ftl_core`** (release core sources only) and **`ftl`** (SF layer linked on top of `ftl_core` for compatibility/prototypes/tests). `Examples/QuickStart.cpp` links only `ftl_core`.

> Use granular headers (`core/containers.hpp`, `core/concurrency.hpp`, `core/network.hpp`, `core/packet.hpp`, `core/crypto.hpp`, `math/math.hpp`, ...) for faster builds. Include `ftl_sf.hpp` and link `ftl` only when you want the SF crutch/stability layer; `ftl.hpp` stays SF-free.

> Use granular headers (`network.hpp`, `parallel.hpp`, `math/math.hpp`, ...) for faster builds; `ftl.hpp` is the one-include convenience umbrella.

---

## OOP fluent primitives

New user-facing APIs are per-object fluent primitives with lowercase operations; the legacy PascalCase low-level APIs keep working:

- **Random:** `ftl::random<T>` for arithmetic `T` (`uint16_t`, `int`, `uint64_t`, `double`, ...): `gen()` / `gen(low, high)` (inclusive integer bounds, half-open floating), `gen(low, high, out)`, `operator()`, `chance(p)`, `real(low, high)`, `normal(mean, stddev)`, `fill`/`bytes`, `shuffle`, `pick`, `text`/`string`, CSPRNG `hex`/`token`/`tokenString`/`uuid`/`tokenBytes`; `seed(seed[, stream])`, `reseedFromOS()`, `jump()`.
- **Network:** `ftl::net::Server<Handler>` (alias of `HighloadServer`, plus `makeServer<Handler>()`) with non-copyable `server.set` settings proxy (fluent lowercase setters, applied on the next `start()`, `value()`/`apply()`/`reset()`/`valid()`), lowercase `start`/`stop`/`shutdown`/`running`/`port`/`workerCount`/`workers`/`config`/`stats`/`backendName`/`wakeWorker`/`wakeAll`, `Connection` lowercase `send`/`sendFrame`/`close`/`closeAfterWrite`/`closeNow`/`id`/`open`/`isOpen`/`workerId`, and move-only `PacketBuilder` (`type`/`flags`/`endian`/`u8`..`u64`/`i16`..`i64`/`varU64`/`text`/`bytes`/`payload`/`lengthPrefixed`/`add<T>`/`encode`/`send`/`sendRaw`/`ok`/`error`/`clear`/`reset`).
- **Concurrency:** `ftl::mt::pool` (bound callable/argument executor with `args`, `parallel`, `start`, `start(width)`, `sync`, `async`, `wait`, `stop`; RAII wait + stop), `ftl::mt::slice` (`chunks(K)` with `K=0` auto, `for_each`, `run`, `sort`, `reduce`), `ThreadPool` + free `parallelFor`/`parallelReduce`, atomic `Counter<T>`/`Flag`, bounded `Channel<T>`, locked `mt::vector<T>` with `edit`/`view` (one lock per block) and `sort::basic`, plus SF `mt::Vector`/`HashMap`/`String`/`Locked` `edit`/`view`.
- **Migration:** the low-level random namespace `ftl::random` moved to `ftl::rng` (`ftl::rng::Random`, `ThreadRandom`, `TokenString`, `SecureBytes`, `FillRandom`, ...) so the class template can take the short name `ftl::random<T>`. Low-level `ftl::rng` remains the advanced/back-compatibility layer.

```cpp
#include "ftl.hpp"

int main() {
    ftl::random<uint16_t> cords;
    uint16_t cord = cords.gen(0, 100);
    ftl::random<int> dice(42u);
    int roll = dice.gen(1, 6);

    int total = 0;
    ftl::mt::pool task([&total](int value) noexcept { total += value; }, 21);
    task.parallel(4).sync();

    ftl::vector<int> values;
    values.push_back(3);
    values.push_back(1);
    values.push_back(2);
    ftl::mt::slice(values).chunks(0).for_each([](int& v) noexcept { v *= 2; });
    ftl::mt::slice(values).sort();
    const int sum = ftl::mt::slice(values).reduce(
        0, [](int acc, int value) noexcept { return acc + value; });

    return cord <= 100u && roll >= 1 && roll <= 6 &&
                   total == 21 && sum == 12 ? 0 : 1;
}
```

Interactive examples and explanations live in the [Learn tab](site/learn.html).

---

## Safety model

SF is an **optional** layer (`ftl_sf.hpp` / target `ftl`), not a requirement for the release core. When you enable SF, behavior comes from standard build configuration: **Debug SF** fails fast (diagnostic + `ftl::Trap()`); **Release SF** uses soft containment and keeps the program running. Tier is an explicit named compile-time constant:

### Tiers

| Tier | Named constant | Active checks |
|---|---|---|
| Light | `SF_SAFETY_LEVEL_LIGHT` | bounds, null, overflow, failed allocation |
| Medium (default) | `SF_SAFETY_LEVEL_MEDIUM` | Light + double-free, alignment, poisoning, invariants, numeric guards, aliasing/overlap |
| Hard | `SF_SAFETY_LEVEL_HARD` | Medium + threading/races, lock-order/concurrency checks, canaries, liveness and live-pointer registry |

`ftl::` core without `ftl::sf` simply carries no SF checks. There is no numeric `1/2/3` public interface and no `CORE`/`NONE` safety tier.

CMake sets the named definition automatically:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug     # AUTO -> SF_SAFETY_LEVEL_HARD
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release   # AUTO -> SF_SAFETY_LEVEL_MEDIUM
# Optional explicit override:
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DSF_SAFETY_LEVEL=HARD
```

### Failure behavior (automatic from `NDEBUG`)

| Path / build | Configuration | On an active SF contract/check failure |
|---|---|---|
| **Core release** (`ftl.hpp`, `ftl_core`) | any build | No SF checks/logs/contracts in core headers; standard C++ UB on invalid use (fast path) |
| Debug SF (`ftl_sf.hpp`, `ftl`) | `CMAKE_BUILD_TYPE=Debug` (`NDEBUG` undefined) | Bilingual EN/RU diagnostic + `ftl::Trap()` fail-fast |
| Release SF (`ftl_sf.hpp`, `ftl`) | `CMAKE_BUILD_TYPE=Release` (`NDEBUG` defined) | **Soft containment (stability):** bilingual EN/RU log (never compiled out), no crash; bool APIs return `false`; `operator[]`/empty dereference return thread-local `OutOfBoundsSink<T>()`; double-free is logged and ignored; clamps/false/ignore for numeric guards |

Containers, strings, smart pointers and the Hard allocator are integrated with these rules. Expected graceful errors (`at()` returning `nullptr`, `reserve`/`insert`/allocation overflow returning `false`) log and return safely at all tiers.

### SF layer/namespace advisor (Debug)

SF in Debug also acts as a layer guide when the wrong namespace/variant is used. Plain core/checked containers track their owning thread in Debug builds (zero field/overhead in Release); cross-thread access logs a one-time bilingual `SF-LAYER-XX` warning explaining why plain `ftl::vector`/`ftl::sf::vector` is unsafe and recommending `ftl::sf::mt::vector<T>`, `ftl::sf::Locked<T>`, or external synchronization. `ftl::sf::mt::vector`/`mt::HashMap`/`Locked` bypass the guard. Fixed-size 16-byte strings and pointer control blocks are not auto-guarded for size/atomicity reasons; use the compile-time macros/concepts below. Every module family has an advice table (`containers`, strings, pointers, parallel, network, packet codec `ftl::nw`, crypto, `ftl::os` vs `ftl::nt`, math `Simd`/`scalar`/`avx2`, allocator, filesystem, core safety):

```cpp
#include "ftl_sf.hpp"

const auto& hint = ftl::sf::advice::AdviceFor(ftl::sf::advice::Module::Containers);
ftl::sf::advice::Hint(ftl::sf::advice::Module::PacketCodec); // debug-only, once per category
ftl::sf::diag::Explain("layers");                            // prints all namespace guidance
// Compile-time guards with bilingual messages:
// SF_REQUIRE_MT_CONTAINER(T), SF_REQUIRE_CHECKED_CONTAINER(T),
// SF_REQUIRE_PACKET_CODEC(T), SF_REQUIRE_NATIVE_LAYER(T), SF_ADVISE_LAYER(...)
```

Release SF does not emit advisor hints; it keeps soft containment. Core release carries no SF advisor/guard code at all.

### Compile-time safety profile (`FTL_SAFETY_COMPILE`)

Rust-like compile-time hardening switch: configure with `-DFTL_SAFETY_COMPILE=ON`. It forces `SF_SAFETY_LEVEL_HARD`, defines `FTL_SAFETY_COMPILE=1` for SF/core targets (config rejects non-HARD SF levels in this profile), and adds the `ftl_safety_compile` target (also part of `ALL`) that builds the project **twice** in nested build trees and runs all 42 tests:

1. **memory pass** — Debug HARD + ASan+UBSan+LSan with `-fsanitize=address,undefined -fno-sanitize-recover=all`, leak detection, abort/halt on error;
2. **threads pass** — Debug HARD + TSan with `-fsanitize=thread`, `halt_on_error=1:second_deadlock_stack=1`.

So compile-time contracts/static checks/strict `-Werror` catch what they can at compile time; the two sanitizer passes prove memory/UB cleanliness and data-race freedom at runtime; then Debug SF's contracts + layer advisor catch what remains at runtime. Core release stays zero-SF (no checks/logs/contracts).

There are no `SF_DEBUG`, `SF_FAIL_FAST`, `SF_DIAG_LANGUAGE` or `SF_FORBID_STD_CONTAINERS` configuration macros. Diagnostics are always bilingual EN/RU. Contract sinks/rate hooks:

```cpp
ftl::sf::SetContractHandler(my_sink, my_user_data);
ftl::sf::SetContractRateHook(my_rate_filter, my_user_data);
```

---

## Highload networking

Core release networking lives in `core/network.hpp`, `core/reactor.hpp` and `core/packet.hpp` (all reachable via `ftl.hpp`); the SF compatibility facade in `network.hpp` keeps the same static-dispatch design — no virtual functions, no RTTI, no exceptions, no `std::`/CRT and no heap allocation per packet/event.

```cpp
#include "ftl.hpp"

using namespace ftl::net;

struct Handler {
    usize OnData(WorkerContext&, Connection& conn, ByteSpan data) noexcept {
        conn.MarkRequestComplete();
        if (!conn.send(data)) {                 // pooled output, no extra copy
            return 0;
        }
        return data.Length;
    }
    void OnClose(WorkerContext&, Connection&, CloseReason /*reason*/) noexcept {}
};

static_assert(HighloadHandler<Handler>);

bool ServeDemo() {
    Server<Handler> server;                     // alias of HighloadServer<Handler>
    server.set.address(Address::LoopbackIpv4(0))
        .port(0)
        .workers(8)                             // 0 = hardware concurrency
        .backlog(4096)
        .maxConnections(2048)
        .buffer(4096, 8192)
        .maxInput(65536)
        .maxOutput(1u << 20)
        .keepAlive(1000)
        .headerTimeoutMs(1500)
        .bodyTimeoutMs(2000)
        .writeTimeoutMs(2000)
        .idleTimeoutMs(1500)
        .slowlorisTimeoutMs(1500)
        .frameCodec(false)                      // true for FrameView zero-copy packets
        .reusePort(true)
        .tcpNoDelay(true);
    if (!server.set.valid()) return false;
    if (server.start() != ReactorError::None) return false;  // config applies on start

    PacketBuilder packet;
    packet.type(7).flags(1).u32(42).text("hello");
    const bool running = server.running();
    const u16 boundPort = server.port();
    (void)boundPort;
    const bool ok = packet.ok() && packet.size() == 11;
    server.stop();
    return running && ok;
}
```

- **OOP server surface:** `Server<Handler>` aliases `HighloadServer<Handler, BestReactorBackend>`, and `makeServer<Handler>()` returns a default-configured instance. `server.set` is a non-copyable `ServerSettings` proxy bound to the server's `ServerConfig`: fluent lowercase setters (`address`, `port`, `workers`, `backlog`, `maxConnections`, `bufferBlockSize`, `bufferBlocks`, `buffer`, `maxInput`, `maxOutput`, `headerTimeoutMs`, `bodyTimeoutMs`, `readTimeoutMs`, `writeTimeoutMs`, `processingTimeoutMs`, `idleTimeoutMs`, `slowlorisTimeoutMs`, `keepAlive`, `reusePort`, `tcpNoDelay`, `frameCodec`, `maxFramePayload`, `context`, `listenIpv4`, `listenIpv6`) return the proxy; `value()`, `apply`, `reset`, `valid` inspect/copy/reset/validate it. Changes take effect on the next `start()`; Pascal `Start`/`Stop`/`IsRunning`/`Port`/`Config`/`Stats` remain available alongside lowercase `start`/`stop`/`shutdown`/`running`/`port`/`workerCount`/`workers`/`config`/`stats`/`backendName`/`wakeWorker`/`wakeAll`.
- **Connections and packets:** `Connection` keeps pooled zero-copy `AcquireOutput`/`CommitOutput` and adds lowercase `send`, `sendFrame`, `close`, `closeAfterWrite`, `closeNow`, `id`, `open`, `isOpen`, `workerId` (Pascal `Send`/`SendFrame`/`Close`/`MarkRequestComplete` still work). `PacketBuilder` is a move-only builder with typed writes (`type`, `flags`, `maxPayload`, `endian`, `u8`/`u16`/`u32`/`u64`, `i16`/`i32`/`i64`, `varU64`, `payload`, `bytes`, `cstr`, `text`, `add<T>`, `lengthPrefixed`), `clear`/`reset`/`reserve`, views (`data`, `size`, `empty`, `encodedSize`, `ok`, `error`), `encode` into a caller buffer, and `send`/`sendRaw` through a `Connection` frame codec.
- **Backends:** `EpollBackend` (Linux primary), `IoUringBackend` (Linux, hash-table + free-list readiness rearm), `KqueueBackend` (BSD/macOS guarded), `PollBackend`/`SelectBackend` fallback. `DetectBestBackend()` and `BestReactorBackend` choose at compile time + runtime fallback. `Reactor<Backend>` remains available directly.
- **Thread-per-core:** each worker creates its own `SO_REUSEPORT` listener, its own `Reactor`, eventfd wake path, timer heap, connection slots, buffer pool and output queue; no shared work queue or locks between cores. Per-worker/aggregate atomic stats via `Stats()`/`WorkerStatsFor()`.
- **Built-in server behavior:** keep-alive, header/body/read/write/processing/idle/slowloris deadlines (timer heap, not fixed polling), input/output limits, bounded buffer pool backpressure, `FrameDecoder` zero-copy `FrameView` payloads, pooled `Send`/`SendFrame`/`AcquireOutput`/`CommitOutput`.
- `site/server.cpp` runs on this facade (HTTP/1.1 static docs site with ETag/304, traversal protection, slowloris 1.5 s timeout, 503 drain, graceful SIGINT/SIGTERM, workers=1 or 4).

### Reactor/highload benchmark (fresh final run)

Host: one noisy 24-thread AMD Ryzen 9 7845HX machine, loopback, client and server in the same process, 8 client threads, 3 s per case, keep-alive small request, 1 outstanding request per connection, all backends native (`fallback=0`). Numbers are indicative for this configuration, not a hardware limit; run-to-run variation on this host is roughly ±5–10% (an earlier run on the same setup reached 1.00M RPS at C1K and 755k RPS at C10K).

| Case | Connections | Backend / workers | RPS | p50 | p99 | p999 | RSS | CPU |
|---|---:|---|---:|---:|---:|---:|---:|---:|
| C1K, 1 worker | 1024/1024 | epoll / 1 | 140,692 | 7,117 µs | 9,494 µs | 11,139 µs | 12.8 MB | 160% |
| C1K, all workers | 1024/1024 | epoll / 8 | **953,955** | 1,019 µs | 2,335 µs | 3,567 µs | 17.7 MB | 994% |
| C1K, poll fallback | 1024/1024 | poll / 1 | 150,131 | 3,337 µs | 4,657 µs | 5,162 µs | 18.0 MB | 165% |
| C10K, 1 worker | 10000/10000 | epoll / 1 | 115,964 | 84,960 µs | 101,248 µs | 109,536 µs | 26.2 MB | 153% |
| C10K, all workers | 10000/10000 | epoll / 8 | **734,521** | 13,519 µs | 17,378 µs | 19,720 µs | 38.0 MB | 947% |
| C10K, all workers | 10000/10000 | io_uring / 8 | 726,902 | 13,650 µs | 17,139 µs | 19,184 µs | 45.0 MB | 939% |
| C10K, all workers (best) | 10000/10000 | io_uring / 8 | 722,668 | 13,739 µs | 17,265 µs | 20,500 µs | 44.9 MB | 936% |

C1K all-workers may include a loopback/client-side contribution; `poll`/`select` fallbacks are capacity-limited (`PollBackend<1024>`, `FD_SETSIZE`). See `Tests/HighloadTest.cpp` and `Tests/ReactorBench.cpp`.

---

## Cryptography

`crypto/` is self-contained (no STL/CRT) and implements:

SHA-256/512, SHA-3 (224/256/384/512)+SHAKE128/256, HMAC-SHA-2/3, HKDF, PBKDF2, BLAKE2b/s, BLAKE3, Argon2i/d/id (RFC 9106), ChaCha20, Poly1305, ChaCha20-Poly1305, XChaCha20/XChaCha20-Poly1305, AES-128/256-CTR/GCM (AES-NI + PCLMUL GHASH + software fallback), AES-SIV, ASCON-128/AEAD, SipHash-2-4/1-3, Threefish-256/512, Base64/Base64URL/hex, `SecureRandom` (OS CSPRNG).

- **Runtime SIMD / ISA dispatch (`crypto/crypto_simd.hpp`):** x86-64 hosted GCC/Clang only (32-bit x86/freestanding stay scalar): SHA-NI SHA-256, AES-NI 8-block CTR + PCLMUL GHASH/GCM + AES-SIV, AVX2 ChaCha20/Poly1305/XChaCha, AVX2 BLAKE2b/BLAKE2s/BLAKE3 (8-way chunk batching), AVX2 Argon2 block fill; ASCON/Threefish/SipHash scalar unrolling. `SF_CRYPTO_DISABLE_SIMD` forces all-scalar builds and `SF_CRYPTO_FORCE_SOFTWARE_AES` forces software AES; no AVX-512/VAES/VPCLMUL is emitted.
- **Vector verification:** `Tests/CryptoVectorTest.cpp` — **172,304** checks against official RFC/NIST/OpenSSL vectors, including empty/large (up to 1 MiB)/unaligned (offsets 1..15) inputs, every tag bit flip, all digest/key sizes, Argon2 RFC vectors, wrong password/salt/secret/AD, and hardware-vs-software AAD-aliasing GCM parity.
- **Constant-time and wipe:** centralized constant-time equality in `crypto_detail.hpp` (volatile byte reads + barrier, no early exit), `CryptoSecureZero` via x86 `cld; rep stosb` (volatile inline asm, memory clobber) / volatile byte loop elsewhere; object keys/streams/tags/state wiped in destructors, `Zeroize()` and failure paths. Per-block hot-loop temporaries are compiler-managed (documented in `CRYPTO_AUDIT.md`); caller-owned buffers are never auto-wiped.
- **UB/overflow audit:** Argon2 workspace is accessed bytewise with no `u64*` aliasing; shift masks and length-overflow guards added; hardware paths share scalar vector/tamper tests; tested with ASan/UBSan, `-O3 -DNDEBUG -fstrict-aliasing`, `-flto`, forced scalar/software-AES builds, GCC and Clang.
- **Reproducibility:** `python3 Tests/crypto_reference_check.py` recomputes/validates embedded boundary tables and independent spot checks (stdlib + optional libcrypto for GCM).

**Status:** experimental / not independently audited. Do not use for production TLS, long-term secrets or side-channel-sensitive deployments without external review. See [`CRYPTO_AUDIT.md`](CRYPTO_AUDIT.md) for the full matrix and honest caveats (hardware register scrubbing not guaranteed, AES-GCM uses 128-bit AES-NI/PCLMUL rather than wider VAES/AVX-512, SHA-512 is scalar, unverified platforms).

---

## Utilities

### Randomization (`random.hpp`)

`ftl::random<T>` is the primary typed fluent generator for arithmetic `T`:

```cpp
#include "ftl.hpp"

ftl::random<uint16_t> cords;
uint16_t a = cords.gen(0, 100);
uint16_t b = cords.gen(0, 100);
ftl::random<int> dice(42u);
int d = dice.gen(1, 6);
double r = dice.real(0.0, 1.0);
bool lucky = dice.chance(0.25);
ftl::string token = dice.token(16);
```

- Constructors: default (OS-CSPRNG seeded with counter fallback), `random(seed)`, `random(seed, stream)` deterministic; `seed(seed[, stream])`, `reseedFromOS()`, `jump()`.
- Integer `gen()` / `gen(low, high)` uses inclusive bounds (`gen(low, high, out)` returns bool and `operator()` mirrors both forms); floating `gen(low, high)`/`real(low, high)` uses half-open bounds with safe fallback on `low >= high`/non-finite values. `chance(p)`, `normal(mean, stddev)`, `fill`/`bytes`, `shuffle(ptr, count)`/`shuffle(span)`, `pick(ptr, count)`/`pick(span)`, `text`/`string` (PRNG alphabet string), and OS-CSPRNG `hex(byteCount[, uppercase])`, `token(byteCount)` (hex), `tokenString(chars)` (alphanumeric), `uuid()`, `tokenBytes(out, count)`.
- Advanced/back-compat layer: namespace `ftl::rng` (`Random` xoshiro256**, `ThreadRandom`, `FillRandom`, `SecureBytes`, `Token`/`TokenString`/`Hex`/`UUIDv4`, `SecureRandomAdapter`); same engine and helpers behind `ftl::rng::Random` etc. `uint16_t`/`usize` aliases live in `types.hpp`; user code may also use `uint16_t` from `<cstdint>` if it wants standard integer types.
- **Migration:** the low-level namespace `ftl::random` moved to `ftl::rng` so the class template can use `ftl::random<T>`; update `ftl::random::Random` → `ftl::rng::Random`, `ftl::random::TokenString` → `ftl::rng::TokenString`, and similar references. No modulo bias, no heap per numeric call; xoshiro256** is non-cryptographic — use `token`/`hex`/`tokenString`/`uuid`/`tokenBytes` or `ftl::rng::SecureBytes` for secrets.

### Concurrency (`core/concurrency.hpp`)

`ftl::mt::pool` (bound callable/arguments, `.args()`, `.parallel(width)`, `.start()`, `.start(width)`, `.sync()`, `.async()`, `.wait()`, `.stop()`, RAII wait/stop), `ftl::mt::slice` (`.chunks(K)` with `K=0` auto, `.for_each`, `.run`, `.sort`, `.reduce`), `ThreadPool` + free `parallelFor`/`parallelReduce`, atomic `Counter<T>`/`Flag`, bounded `Channel<T>`, locked `mt::vector<T>` with `.edit(lambda)`/`.view(lambda)` (one lock per block), and `ftl::sort::basic` overloads for core/SF locked vectors, raw pointers and `span`.

### Conversions (`convert.hpp`)

`ftl::conv::ToString/ToChars/Append` with `IntFormat` (base 2..36, prefixes, uppercase) and `FloatFormat`; checked `TryParseBool/Signed/Unsigned/Float/Double/LongDouble`, generic `TryParse<T>/Parse<T>/FromString<T>`, `Result<T>/TryParseResult<T>`, `ToHex/FromHex/AppendHex/ToHexString`. Null/empty/overflow/unaligned-safe, no exceptions/CRT.

### Time and sleep (`time.hpp`)

```cpp
ftl::time::sleep::nano(100);      // 100 ns
ftl::time::sleep::micro(250);
ftl::time::sleep::milli(1);
ftl::time::sleep::seconds(1);
ftl::time::sleep::until(deadlineNs);
ftl::time::sleep::pure(10'000'000); // OS-only sleep, zero busy CPU
```

Adaptive hybrid sleep: short sleeps spin with `pause` using calibrated `HwClock`; longer sleeps wait with absolute `clock_nanosleep` and spin only the final margin. Measured: `nano(100ns)` median part ~221 ns fast clock / ~591 ns external raw wall; overshoot ~4 µs at 1 ms, ~15 µs at 20 ms, ~11.8 µs at 100 ms; CPU for a 50 ms sleep ~5 µs.

---

## Benchmarks (fresh final run, one noisy host)

Host: AMD Ryzen 9 7845HX (12C/24T, 24 allowed CPUs), Linux x86-64, GCC 16.2 / Clang 23, Release build, unpinned unless noted. Indicative only; re-run on your hardware.

### Framework and memory (`FrameworkBench`)

| Case | FTL/SF | Reference | Speedup |
|---|---:|---:|---:|
| 64 B alloc+free pair | 5.63 ns | `new/delete` 10.56 ns | **1.87×** |
| `Vector` push_back 300k ints | 5.13 ns/elem | `std::vector` 5.75 ns/elem | **1.12×** |
| `HashMap` 100k insert+find | 44.76 ns/elem | `std::unordered_map` 32.58 ns/elem | 0.73× |
| `SharedPtr` copy+destroy | 4.27 ns | `std::shared_ptr` 7.15 ns | **1.67×** |
| `String` sizeof | 16 B (`mt::String` 32 B) | std 32 B | object layout |
| `String` 15-char ctor+copy+move | 6.81 ns | 24.53 ns | **3.60×** |
| `String` 255 B ctor+destroy | 46.48 ns | 19.76 ns | 0.43× |

Current `FrameworkBench` run (GCC 16.2.1 Release, single noisy host): SSO 15-char string path is now faster than libstdc++ in this harness, while 255 B single-allocation construct/destroy remains slower. Core `ftl::string` container torture below is near parity / faster depending on compiler. Allocator/vector/hashmap results remain workload-dependent; relieve cache/CPU-frequency noise by re-running locally.

### Memory, vector and string copy (`CopyBench`, final run)

| Case (size) | FTL | libc/STL | FTL speedup |
|---|---:|---:|---:|
| `mem::Copy` (16 B / 64 B / 4 KiB / 1 MiB) | 38.5 / 37.5 / 148.8 / 63.9 GB/s | `memcpy` 6.8 / 33.9 / 149.1 / 63.8 GB/s | **5.67× / 1.10× / 1.00× / 1.00×** |
| `mem::Fill` (16 B / 64 B / 4 KiB / 1 MiB) | 37.3 / 79.0 / 157.4 / 119.5 GB/s | `memset` 3.6 / 31.3 / 157.0 / 121.1 GB/s | **10.27× / 2.53× / 1.00× / 0.99×** |
| overlapping `mem::Move` (4 KiB / 64 KiB / 1 MiB) | 143.0 / 129.5 / 108.4 GB/s | `memmove` 121.8 / 109.9 / 94.8 GB/s | **1.17× / 1.18× / 1.14×** |
| `mem::Equal` (16 B / 64 B / 4 KiB / 1 MiB) | 34.0 / 33.1 / 138.5 / 60.7 GB/s | `memcmp` 7.1 / 27.3 / 142.0 / 58.6 GB/s | 4.79× / 1.21× / 0.98× / 1.04× |
| `mem::FindByte` (16 B / 64 B / 4 KiB / 64 KiB / 1 MiB) | 20.7 / 33.3 / 92.7 / 95.8 / 75.3 GB/s | `memchr` 7.1 / 27.6 / 177.7 / 148.3 / 115.3 GB/s | 2.91× / 1.20× / 0.52× / 0.65× / 0.65× |
| `vector<int>` copy ctor / copy assign (1 MiB) | 59.2 / 59.9 GB/s | `std::vector` 51.9 / 58.7 GB/s | **1.14× / 1.02×** |
| `vector<int>` insert/erase at front (64K elems ×512) | 66.8k GB/s* | `std::vector` 59.6k GB/s* | **1.12×** |
| `string` copy ctor (15 B / 4 KiB / 64 KiB) | 17.6 / 102.4 / 72.0 GB/s | `std::string` 3.6 / 99.7 / 69.7 GB/s | **4.92× / 1.03× / 1.03×** |
| `string` copy ctor (16 B / 64 B heap) | 1.27 / 5.07 GB/s | `std::string` 1.66 / 6.67 GB/s | 0.77× / 0.76× |
| `string` empty + append 13 B inline | 9.82 GB/s | `std::string` 12.33 GB/s | 0.80× |

\*`vec_shift` normalizes by the nominal bytes moved per operation; the useful number is the **1.12×** time ratio. Honest note: small heap-string copies and `FindByte` on medium/large buffers remain slower than libstdc++/glibc; raw copy/fill/move, vector bulk copies/shifts, SSO string copy and inline append are faster or at parity. Host noisy; re-run `copy_bench` locally.

### Core containers vs STL (`TortureCompare`)

GCC 16.2.1, `-O3 -DNDEBUG`, 7 trials, pinned to CPU 23, same harness/checksums before and after the v0.2.0 container pass (FTL containers in `core/` link `allocator.cpp mt.cpp`).

| Workload | Earlier FTL ns/op | Earlier STL ns/op | Current FTL ns/op | Current STL ns/op | Current FTL/STL |
|---|---:|---:|---:|---:|---:|
| `hash_collision_tombstone` | 28.924 | 18.929 | **13.005** | 18.506 | **0.70×** |
| `hash_random_churn` | 56.188 | 37.676 | **31.124** | 37.559 | **0.83×** |
| `vector_churn_48b` | 2.832 | 2.619 | **2.338** | 2.638 | **0.89×** |
| `sso_string_torture` | 171.757 | 132.203 | 131.031 | 128.375 | 1.02× |

Checksums: `0x11ac4db062cc2985`, `0xa60fa20495e644f6`, `0x2454123b14687acd`, `0x621f1929db95c2c5`.

GCC 12.2.0 container run after review fixes (`-O3 -DNDEBUG`, 5 trials, same checksums): collision **8.907** vs STL 19.666; churn **30.568** vs 39.108; vector_48b **3.109** vs 3.462; sso_string **127.375** vs 136.398. Earlier independent baselines (GCC 12, collision/churn/vector/sso) are fixed by tombstone-free backward-shift hash deletion with a 1-bit occupancy bitmap and 1-multiply Murmur-style mixing, 3-pointer vector layout with noinline growth helpers and split size-mode slow paths, and branchless/SWAR/SSE2 SSO string paths with AVX2 substring/byte search. GCC16 `sso_string_torture` stays within ~2% of STL; GCC12 is faster.

`vector_churn_48b` also exposed a 4K store-to-load aliasing pathology in the `-Os` path: small-segment data starts at page offset `0x40`, while the 80-byte `MtLargeHeader` placed large data at `0x50`, making `rep movsl` relocation loops ~6× slower. The header is now 128-byte aligned to avoid that page-offset collision.

### Size-optimized builds

Built with `-Os -flto` (GCC 16.2.1) or `-Oz -flto` (Clang 23.1.6), `-fno-exceptions -fno-rtti -fno-asynchronous-unwind-tables -fno-unwind-tables -ffunction-sections -fdata-sections -Wl,--gc-sections`, STL baseline with the matching optimization and link flags. Runtime ratios (FTL ns/op / STL ns/op, lower = FTL faster; 5 trials pinned):

| Workload | GCC `-Os -flto` | Clang `-Oz -flto` |
|---|---:|---:|
| `string_sso` | **0.75×** | **0.77×** |
| `string_heap` | 1.09× | **0.92×** |
| `hash_u64` | **0.87×** | **0.82×** |
| `hash_str` | **0.92×** | **0.85×** |
| `vector_int` | **1.00×** | **0.88×** |
| `vector_48b` | **0.94×** | **0.86×** |
| `vector_sort` | **0.33×** | **0.30×** |
| `mem_copy_256` | **0.55×** | **0.65×** |

Executable sizes for the multi-workload benchmark (bytes, stripped includes no symbol table; `-Wl,-z,noseparate-code` optional to remove segment page padding):

| Compiler / flags | FTL file / stripped | STL file / stripped | Note |
|---|---:|---:|---|
| GCC `-Os -gc -nu` | 59,432 / 44,808 | 32,232 / 23,408 | without LTO |
| GCC `-Os -flto -gc -nu` | 53,416 / 40,712 | 31,416 / 23,416 | default size-mode comparison |
| Clang `-Oz -flto -gc -nu` | 51,864 / 40,816 | 33,112 / 23,488 | default size-mode comparison |
| GCC `-Os -flto -gc -nu -Wl,-z,noseparate-code` | 49,320 / 36,616 | 27,320 / 19,320 | optional link packing |

The FTL executable is still larger in raw bytes than the dynamic STL baseline because FTL statically embeds its allocator/thread runtime and container/string/hash implementation, whereas the STL binary omits `libstdc++.so` (2.88 MB) and dispatches hot out-of-line operations into it. Counting the linked runtime, FTL's standalone total footprint is far smaller (~36–41 KB vs ~2.9 MB for STL's executable + libstdc++). Size-mode wins came from one lazy AVX2 state instead of per-TU constructors, BSS-backed constant-initialized default heap without `atexit`-pinned Heap destruction/release, compact size-class tables, leaf-only forced inlining, size-mode vector slow-path splitting and header/layout fixes rather than removing correctness checks.

`FTL_OPTIMIZE_FOR_SIZE=ON` enables `-Os`/`-Oz` + LTO and appends sections/gc/unwind suppression automatically (CMake compile lines put `-Os` after `-O3`). `ftl::mt` and `ftl::mem` keep runtime-dispatched AVX2 scalar fallbacks under all size flags.

### Parallelism (`ParallelBench`, 24 workers, 10M/100M elements)

| Workload | Mode | Speedup |
|---|---|---:|
| 10M light | Static / Dynamic / Guided | 2.54× / 2.55× / 3.04× |
| 10M heavy | Static / Dynamic / Guided | 8.88× / 11.90× / 12.06× |
| 100M light | Static / Dynamic / Guided | 1.04× / 1.07× / 1.07× |
| `ParallelSum` 10M / 100M | — | 2.22× / 1.07× |

Executor start+stop p50 0.079 ms / p99 0.099 ms; small arrays (1..64 elems) are inline loops (parallel dispatch ~751 ns overhead — use loops/tiny thresholds). Light 100M and reduce saturate on memory/merge; no universal scaling claim.

### Math and algorithms

`MathBench` AVX2 vs scalar: Vec3 normalize **10.01×**, Ray-AABB **5.50×**, Ray-Triangle **3.78×**, PBR **3.43×**, Vec3 cross **3.11×**, Mat4 multiply **2.08×**, transform **1.29×**; dot 0.50× (small kernel overhead), Perlin/fBm ~1.01–1.02× (no AVX2 noise kernel yet).

`AlgorithmsBench` (final run): default integral `ftl::Sort` with in-place MSD radix fast path is **1.36× / 3.88× / 3.24× faster** than `std::sort` at 1k / 10k / 100k elements (`speedup(std/ftl)`, default `Sort` only; custom comparators still use introsort). AVX2 sum **7.61×** vs plain loop (earlier 8.15×).

### Crypto throughput (`CryptoBench`, final run, GB/s, 64 KiB)

| Primitive | Auto (runtime SIMD/ISA) | Scalar (`SF_CRYPTO_DISABLE_SIMD`) | Speedup |
|---|---:|---:|---:|
| SHA-256 | **2.47** | 0.38 | 6.5× |
| SHA-512 | 0.68 | 0.68 | 1.0× (scalar-unrolled) |
| SHA3-256 | 0.45 | 0.44 | 1.0× (scalar-unrolled) |
| BLAKE2b-512 | **1.19** | 0.86 | 1.4× |
| BLAKE2s-256 | **0.76** | 0.53 | 1.4× |
| BLAKE3-256 | **3.47** (3.69 at 1 MiB) | 0.70 | 4.9× |
| ChaCha20 XOR | **3.50** | 0.54 | 6.5× |
| Poly1305 | **7.36** | 2.08 | 3.5× |
| ChaCha20-Poly1305 seal / open | **2.26 / 2.28** | 0.53 / 0.55 | 4.3× / 4.2× |
| XChaCha20-Poly1305 seal | **2.27** | 0.55 | 4.1× |
| AES-128-CTR / AES-256-CTR | **12.86 / 9.36** | 0.007 / 0.005 | ~1800× / ~1900× |
| AES-128-GCM seal / open | **4.16 / 6.76** (seal 4.45 at 1 MiB) | 0.006 / 0.079 | ~700× / ~86× |
| AES-256-GCM seal | **3.71** (4.06 at 1 MiB) | 0.005 | ~740× |
| ASCON-AEAD128 seal | **0.69** | 0.68 | 1.02× |
| SipHash-2-4 | **3.62** | 3.61 | 1.0× |

Reference on the same noisy host (OpenSSL 4.0.3 `speed -bytes 65536`): SHA-256 ~1.93, SHA-512 ~0.89, SHA3-256 ~0.46, BLAKE2b512 ~1.05, BLAKE2s256 ~0.67, ChaCha20-Poly1305 ~4.58, AES-128-GCM ~12.98, AES-256-GCM ~10.04, AES-128-CTR ~10.45 GB/s. FTL beats OpenSSL on SHA-256, BLAKE2/BLAKE3, AES-CTR and is honest below it on ChaCha20-Poly1305 (fusion gap; 2.26 vs 4.58), AES-GCM (128-bit AES-NI/PCLMUL vs OpenSSL wider VAES/AVX-512), SHA-512 and SHA3. Additional agent-measured speedups: Argon2 AVX2 **2.15–2.54×** (4–16 MiB cases, up to ~4.8 GB/s), Threefish-256/512 **~12.7×/~9.8×** scalar unrolling, ASCON Hash256 **1.41×**, ASCON-AEAD128 seal ~1.04× (sequential dependency limit without multi-buffer API). Crypto is experimental/unaudited; these are one-host indicative numbers, not a guarantee. 256 B frame encode+decode 1455 ns (0.35 GB/s) from the earlier `FrameworkBench` run.

### Native API layer (`NtBench`)

Raw syscalls are not automatically faster: `gettid` 211 vs glibc 227 ns; `mmap/munmap` 4K/64K/1M 4236/4256/5660 ns vs libc 4266/4148/5621 ns (noise); raw `clock_gettime` 266.75 ns vs vDSO 15.54 ns (**17.16× slower**). Raw-futex `nt::Mutex` is comparable to `ftl::mt::Mutex` (132.6/126.2 Mops/s at 2 threads; 43.6/44.3 at 8). `NativeAllocator` (~19.5 ns/small alloc) is slower than `ftl::mt::alloc` (2.6–3.0 ns) and `malloc` (4.5–11.5 ns); keep `ftl::mt::alloc` on hot allocation paths. Use `ftl::nt` for direct OS control and portability.

---

## Projects, STL comparison and stress test

### Console projects on core FTL

- **`Examples/Battleship.cpp`** — playable 10×10 console Battleship on `ftl.hpp` core only: 5/4/3/3/2 fleet, rotation, random placement, hunt-target AI, `show` / `fire x y` / `help` / `quit`, deterministic `--smoke`, headless `--bench N`. Zero `std::`/CRT headers, compiles with `-nostdinc++ -fno-exceptions -fno-rtti`, strict GCC/Clang Debug/Release, ASan/UBSan clean.
  - STL equivalent (`Tests/BattleshipStl.cpp`, same headless engine/rules/AI using `std::array/vector/mt19937_64`) comparison on one host, 5×100k games: FTL **2484 ns/game** (20.1 ns/shot) vs STL **4435 ns/game** (35.9 ns/shot) → **~1.79× faster**; STL `_GLIBCXX_ASSERTIONS` 4566 ns/game (+~3%), `-fno-exceptions/-fno-rtti` 4435 ns. Hot-loop allocations: 0 in both (fixed boards/arrays). Difference is mostly RNG (`ftl::random<T>`/`ftl::rng` xoshiro + unbiased range vs `std::mt19937_64` + `uniform_int_distribution`); game is light, absolute delta ~2 µs/game.
  - Code/build: FTL 929 lines incl. interactive/render/parser, **1 include, 0 `std::`**; STL 727 lines headless, **8 includes, 37 `std::`**. FTL single-TU compile 1.40 s vs STL 0.95 s; binary with `--gc-sections` 88.8 KB vs 30.4 KB (FTL carries its core runtime; STL links libstdc++). STL is more compact/idiomatic; FTL is freestanding, zero-runtime, faster and stricter under the same `-Werror`.
- **`Examples/Calculator.cpp`** — cold-start prototype written from `FOR_LLM.md` alone by a fresh-context agent: lexer/recursive parser/evaluator (`+ - * / %`, parentheses, unary, decimals, variables/assignment, `pi/e`, `sqrt/abs/min/max/sin/cos`), column-accurate errors, REPL/history, immediate-mode ASCII panel on TTY, `--smoke` 48 checks, `--eval`, `--bench N`. Zero `std`/CRT, strict GCC/Clang Debug/Release, ASan/UBSan clean, `--bench 500000` ~499 ns/op GCC Release. Docs feedback was folded into `FOR_LLM.md`.

### FTL core vs SF tiers vs STL vs hardened STL (stress)

Full methodology, probes, commands and safety matrix: [`STRESS_REPORT.md`](STRESS_REPORT.md). Four deterministic workloads, GCC 16.2.1 `-O3 -DNDEBUG`, taskset CPU, 7 trials; one noisy host; Rust not installed (source `Tests/StressCompare.rs` provided uncompiled/unmeasured — no Rust numbers claimed).

Median ns/op (final post-optimization pass):

| Variant | entity_sim | command_parse | vector_churn | map_churn |
|---|---:|---:|---:|---:|
| FTL core | 43.04 | 49.38 | 4.143 | 10.75 |
| FTL SF LIGHT | 43.39 | 48.37 | 4.213 | 11.43 |
| FTL SF MEDIUM | 46.92 | 49.36 | 7.771 | 20.27 |
| FTL SF HARD | 46.60 | 49.32 | 9.696 | 27.97 |
| STL release | 84.11 | 49.54 | 4.157 | 18.55 |
| STL `_GLIBCXX_ASSERTIONS` | 88.65 | 50.07 | 4.155 | 18.72 |
| STL `_GLIBCXX_DEBUG` | 543.31 | 96.79 | 7.652 | 57.15 |

- **FTL core / SF LIGHT** are close; faster than STL release on `entity_sim` (**1.95×/1.92×**) and `map_churn` (**1.73×/1.62×**), at parity on `vector_churn` (4.143/4.213 vs 4.157) and `command_parse` (49.38/48.37 vs 49.54; paired CPU-9 run core 50.68 vs STL 51.64). The previous 1.53× `command_parse` loss is gone; no universal winner — default hashers/container designs differ and ±3% is host noise.
- **SF cost is workload-dependent:** LIGHT within ~1–7% of core; MEDIUM/HARD add ~1.9–2.6× on allocation/poisoning churn (vector/map), ~8–9% on preallocated entity sim, parity on `command_parse`. SF HARD is faster than STL `_GLIBCXX_DEBUG` on 3/4 workloads (`entity_sim` 46.6 vs 543.3 ns/op = 11.66×, `command_parse` 1.96×, `map_churn` 2.04×) but **slower on `vector_churn`** (9.696 vs 7.652 ns/op = 1.27×) while covering far more bugs.
- **STL `_GLIBCXX_ASSERTIONS`** is nearly free (~0–5%) but abort-only on libstdc++ container preconditions; no raw-allocation/double-free/numeric tracking. **STL `_GLIBCXX_DEBUG`** costs 1.84–6.46× vs STL release.
- **Safety matrix (forked probes, Release):** SF LIGHT/MEDIUM/HARD soft-contain vector OOB (log `[FTL-CONT-06]` EN/RU + thread-local sink, vector intact), huge reserve/OOM (`false` + log), map OOM `operator[]` (log + sink); only **HARD** diagnoses raw double-free/invalid SF free (log + ignore, alive); SF Hard Debug traps (`SIGILL`). Core FTL and STL release have silent UB on OOB/double-free/overflow; STL `_GLIBCXX_ASSERTIONS`/debug abort (`SIGABRT`); ASan catches STL heap OOB but **FTL core ASan misses custom mmap-allocator OOB** (no malloc redzones — honest caveat). Missing `find()->` deref still segfaults everywhere non-sanitized. Soft containment is logging + safe fallback, not full memory safety; Rust comparison is architectural only because `rustc` is absent.

---

## Verification (v0.2.0-beta)

Final tree checks on Linux x86-64, GCC 16.2 and Clang 23, C++20:

- **v0.2.0 changes verified:** GCC 16.2 Debug/Release 42/42 CTest; Clang 23.1 Debug/Release 42/42; ASan+UBSan+LSan 42/42; TSan 42/42; nested `FTL_SAFETY_COMPILE` memory and threads passes 42/42 each. GCC 12.2 direct strict `CoreContainersTest` (O2 and Os), `AllocatorTest`, freestanding `NoStlTest` object with zero undefined libc symbols, and GCC 12.2 TortureCompare (all four workloads faster than STL). Adversarial review found and fixes verified: 1 blocker (constant-initialized default heap preserving early allocations in both link orders), 2 major (SSO stale-tail append mask, allocator ABI namespace link guard) and 2 minor (32-bit 128-byte header padding, vector attribute macros); recheck clean. `FTL_OPTIMIZE_FOR_SIZE` CMake quickstart build: 37,848 B file / 28,504 B stripped; site `/api/benchmarks` shows updated values and smoke routes return 200.
- **CTest 42/42** in GCC Debug (AUTO Hard), Release (AUTO Medium), Debug/Release × LIGHT/MEDIUM/HARD (6 configurations total) — all pass. Includes new core-release tests (`core_containers_test`, `core_network_test`, `core_crypto_test`, `core_no_sf_audit`) linked only against `ftl_core`.
- **Clang** Debug + Release: **42/42** each.
- **ASan+UBSan+LSan** (`-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all`, leaks on, Hard Debug): **42/42**.
- **TSan** (`halt_on_error=1`, Debug Medium, GCC): **42/42**.
- **No-STL audit:** `sh Tests/audit_no_stl.sh` passes (zero `std::` and forbidden standard headers outside `Tests/`; freestanding core object with zero undefined libc symbols).
- **`FTL_SAFETY_COMPILE=ON`:** `ftl_safety_compile` ran both nested passes (memory ASan+UBSan+LSan and threads TSan, Debug HARD) — **42/42** tests clean in each pass.
- **Traits portability:** `traits.hpp` avoids GCC-version-specific `__is_array/__is_function/__is_object/__is_destructible/__is_convertible` builtins (SFINAE equivalents; GCC 12+ / Clang compatible); `NoStlTest` compiles freestanding with `-nostdinc++`.
- **Core no-SF audit:** `sh Tests/audit_core_no_sf.sh` passes (GCC+Clang): `ftl.hpp` dependency graph has zero root SF headers (`config/contract/diagnostics/checks/alloc/...`), core probe links only `allocator.cpp mt.cpp` and has zero SF symbols. Core tests (`core_containers_test`, `core_network_test`, `core_crypto_test`, `random_test`, `convert_test`, `time_sleep_test`) link only `ftl_core`.
- **Crypto:** `CryptoVectorTest` 172,304 checks; `CryptoTest` 13,035; `CryptoAdvancedTest` 5,032; `python3 Tests/crypto_reference_check.py` passes; forced-software-AES and `-flto -O3 -fstrict-aliasing` runs pass.
- **Examples/smoke:** `QuickStart`, `MiniGame --smoke` (deterministic), `LocalhostDemo --smoke` (3840 messages, parallel checksum 1.68× on the final noisy run / up to ~3× in earlier runs), `HighloadTest` 7,515 checks, `ReactorTest` 362 checks, `LayerAdviceTest` debug cross-thread guidance, site smoke (all pages/API 200, ETag 304, 403 traversal, 404, slowloris 1.50 s timeout, 503 drain, SIGTERM) — pass.
- **Adversarial reviews:** multiple independent review/fix rounds covered parallel layer, network codec, math edge cases, Hard allocator quarantine/aliasing/OOM, container soft containment, crypto vectors/constant-time/wipe/UB, reactor/highload facade. Known remaining alpha/beta caveats are documented below.
- **Kernel demo:** `Examples/kernel/ftl_kernel_demo.cpp` builds against host kernel headers (`ftl_kernel_demo.ko`, `vermagic=7.3.4-300.fc45.x86_64`, `license=GPL`); `insmod` not run (no root).
- **Valgrind:** previously run per-module on base/console/filesystem/math/algorithms/os/crypto paths with 0 errors/leaks (not part of this final run).

CI workflows: `.github/workflows/ci.yml` (GCC/Clang Debug/Release, CTest, quickstart, no-STL audit, crypto reference script; memory+thread sanitizer `FTL_SAFETY_COMPILE` passes) and `.github/workflows/pages.yml` (deploys static `site/` to GitHub Pages when Pages is enabled for the repository; on a private repository GitHub Pages requires a plan that supports it, otherwise enable Pages after making the repository public).

---

## Repository layout

| Area | Namespace | Files |
|---|---|---|
| Base types/memory/support | `ftl`, `ftl::cstr`, `ftl::fmt`, `ftl::sys` | `types.hpp`, `bit.hpp`, `memory.hpp`, `traits.hpp`, `utility.hpp`, `limits.hpp`, `placement.hpp`, `atomic.hpp`, `source_location.hpp`, `concepts.hpp`, `cstr.hpp`, `fmt.hpp`, `sys.hpp` |
| Core release containers | `ftl` | `core/vector.hpp` (`ftl::vector`), `core/string.hpp` (`ftl::string` 16 B SSO), `core/deque.hpp` (`deque`), `core/list.hpp` (`list`), `core/hash_map.hpp` (`hashMap`), `core/optional.hpp`, `core/array.hpp`, `core/span.hpp`, `core/ring_buffer.hpp`, `core/ptr.hpp` (`uniquePtr`, `sharedPtr`, `weakPtr`, `make_unique`, `make_shared`), `core/containers.hpp` |
| Core release network/crypto | `ftl::net`, `ftl::crypto` | `core/reactor.hpp`, `core/network.hpp`, `core/packet.hpp` (`PacketBuilder`), `core/network_sockets_impl.hpp`, `core/crypto.hpp` |
| Core release concurrency | `ftl::mt`, `ftl::sort` | `core/concurrency.hpp` (`pool`, `slice`, `ThreadPool`, `Counter`, `Flag`, `Channel`, `mt::vector`, `parallelFor`, `parallelReduce`, `sort::basic`) |
| Core release clock/time | `ftl::time` | `core/clock.hpp`, `time.hpp` (`sleep::nano/micro/milli/seconds`, hybrid sleep), `random.hpp` (`ftl::random<T>`, `ftl::rng`), `convert.hpp`, `math/` |
| Umbrellas | `ftl` / `ftl::sf` | `ftl.hpp` (core release only), `ftl_sf.hpp` (SF stability/prototype umbrella) |
| Allocators | `ftl`, `ftl::mt` | `allocator.hpp/.cpp` (`ftl::Heap`), `mt.hpp/.cpp` (`ftl::mt` primitives + thread-safe allocator) |
| SF safety/core (optional) | `ftl::sf` | `config.hpp`, `contract.hpp/.cpp`, `diagnostics.hpp/.cpp`, `checks.hpp`, `alloc.hpp`, `ptr.hpp`, `clock.hpp/.cpp`, `scheduler.hpp/.cpp`; lowercase aliases `ftl::sf::vector/string/deque/list/hashMap/...` |
| Containers/strings | `ftl::sf`, `ftl::sf::mt` | `containers.hpp`, `vector.hpp`, `string.hpp`, `deque.hpp`, `list.hpp`, `map.hpp`, `set.hpp`, `queue.hpp`, `stack.hpp`, `ring_buffer.hpp`, `array.hpp`, `span.hpp`, `optional.hpp`, `pair.hpp`, `locked.hpp`, `hash.hpp`, `container_base.hpp` |
| Parallel/algorithms/entry | `ftl::mt`, `ftl::algo`, `ftl` | `core/concurrency.hpp`, `parallel.hpp`, `algorithms.hpp`, `vectorize.hpp`, `entry.hpp` |
| Math | `ftl::ma`, `ftl::ma::scalar`, `ftl::ma::avx2` | `math/math.hpp`, `math/core.hpp`, `math/geo.hpp`, `math/simd.hpp`, `math/phys.hpp`, `math/render.hpp`, `math/noise.hpp`, `math/interp.hpp`, `math/rng.hpp` |
| Reactor/highload/net | `ftl::sf::net` | `reactor.hpp/.cpp`, `network.hpp/.cpp` |
| Packet codec | `ftl::nw` | `network_codec.hpp` |
| Crypto | `ftl::sf` | `crypto/crypto.hpp`, `crypto/*.hpp` |
| Native/OS | `ftl::nt`, `ftl::os` | `nt.hpp/.cpp`, `os/os.hpp`, `os/error.hpp/.cpp`, `os/system.hpp/.cpp`, `os/environment.hpp/.cpp`, `os/process.hpp/.cpp`, `os/dynamic_library.hpp/.cpp`, `os/pipe.hpp/.cpp`, `os/terminal.hpp/.cpp`, `os/virtual_memory.hpp/.cpp` |
| Utilities | `ftl::random<T>`, `ftl::rng`, `ftl::conv`, `ftl::time` | `random.hpp`, `convert.hpp`, `time.hpp` |
| Console/FS/mmap | `ftl`, `ftl::fs` | `console.hpp/.cpp`, `filesystem.hpp/.cpp`, `mmap.hpp/.cpp` |
| Site | — | `site/` (92-page bilingual EN/RU docs, benchmarks, 3D lab, roadmap, community, FTL HTTP server on core `ftl::net::HighloadServer`, zero comments, no external CDN) |
| Examples/tests/tools | — | `Examples/` (`QuickStart`, `Calculator`, `Battleship`, `MiniGame`, `LocalhostDemo`, `kernel/`), `Tests/` (42 CTest targets + benchmarks + `audit_no_stl.sh` + `audit_core_no_sf.sh` + `crypto_reference_check.py`), `FOR_LLM.md`, `CRYPTO_AUDIT.md`, `STRESS_REPORT.md`, `LICENSE` |

`FOR_LLM.md` is a compact token-efficient contract for AI agents working on the repository.

---

## Build and test

```sh
# Debug: Hard safety tier + fail-fast trap diagnostics
cmake -S . -B build-debug -DCMAKE_BUILD_TYPE=Debug \
    -DFTL_BUILD_TESTS=ON -DFTL_BUILD_EXAMPLES=ON -DFTL_BUILD_BENCHMARKS=ON
cmake --build build-debug -j
ctest --test-dir build-debug --output-on-failure

# Release: Medium safety tier + soft containment
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release \
    -DFTL_BUILD_TESTS=ON -DFTL_BUILD_EXAMPLES=ON -DFTL_BUILD_BENCHMARKS=ON
cmake --build build-release -j
ctest --test-dir build-release --output-on-failure

# Explicit tier (LIGHT | MEDIUM | HARD; AUTO default is Debug=HARD, Release=MEDIUM)
cmake -S . -B build-hard -DCMAKE_BUILD_TYPE=Release -DSF_SAFETY_LEVEL=HARD
```

Run the FTL site server:

```sh
./build-release/site_server --root site --bind 127.0.0.1 --port 8080 --workers 4
```

Examples:

```sh
./build-release/quickstart
./build-release/mini_game --smoke
./build-release/localhost_demo --smoke
```

Linux kernel module demo:

```sh
make -C /lib/modules/$(uname -r)/build M=$PWD/Examples/kernel modules
modinfo Examples/kernel/ftl_kernel_demo.ko
```

CMake targets: **`ftl_core`** (pure release core, no SF defines/sources) and **`ftl`** (SF layer + `ftl_core`). CMake options: `SF_SAFETY_LEVEL` (`AUTO` default, or `LIGHT`/`MEDIUM`/`HARD`; emits `SF_SAFETY_LEVEL=SF_SAFETY_LEVEL_<tier>` for SF targets), `FTL_SAFETY_COMPILE` (compile-time safety profile + two nested ASan/UBSan and TSan test passes), `FTL_ENABLE_SANITIZERS`, `FTL_OPTIMIZE_FOR_SIZE` (`-Os`/`-Oz` + LTO), `FTL_BUILD_TESTS`, `FTL_BUILD_EXAMPLES`, `FTL_BUILD_BENCHMARKS`.

---

## Status and limitations

**Beta v0.2.0-beta.** The library is verified on Linux x86-64 usermode with GCC 16.2 and Clang 23; CI runs GCC/Clang Debug/Release and sanitizers. Be aware:

- **Crypto is experimental and not independently audited.** No production TLS, long-term key storage or hardware side-channel claims. AES-NI local vector registers are not guaranteed to be scrubbed; only key-schedule memory is wiped. Software GHASH/AES is slow on CPUs without AES-NI.
- **Platform branches:** Windows, macOS/BSD `kqueue`, Emscripten, lwIP and 32-bit/freestanding branches are compile-guarded and partially compile-checked, not executed here. `KqueueBackend` is guarded but untested on BSD/macOS. The io_uring→epoll→poll runtime fallback path was not exercised on this host because native io_uring/epoll were available.
- **Hard allocator containment window:** stale-pointer detection for Hard `AllocBytes` is bounded (quarantine/tombstone metadata ~1024 entries / 4 MiB + 4 MiB blocked pool; blocks >4 MiB release immediately). Beyond that window an extremely old stale raw pointer can theoretically alias a reused address.
- **Two safety scopes:** core release (`ftl::vector`, `ftl::hashMap`, `ftl::net`, ...) is fast raw C++: invalid indices, OOM handled by bool/nullptr where APIs return them, and standard UB beyond that; zero SF checks/logs. SF layer (`ftl::sf::...`) adds contracts, checked containers/allocator and Debug fail-fast / Release soft containment; it is optional for prototypes/debug and for release builds that need runtime stability containment. Soft containment logs and keeps running where safe; it is not formal memory safety or a Rust/CHERI replacement.
- **Benchmarks:** single noisy host, same-process client/server in network bench, no CPU pinning for most runs; numbers are indicative best-of/median runs, not guarantees. `String` 255-byte single-allocation construct/destroy, small-size parallel dispatch and Perlin/fBm math are honestly slower/no-better than references on those cases; SSO short strings and core string/container torture are now at parity or faster depending on compiler.
- **Kernel driver:** module compiles against installed kernel headers and passes `modinfo`; `insmod` was not executed (no root).
- **Site:** static multi-page docs site requires the FTL `site_server` for `/api/*` endpoints; bug reports and feedback go to Telegram DM [@kaban2402](https://t.me/kaban2402).
- **Not implemented (roadmap only):** hypervisors, motherboard/UEFI firmware, kernel subsystems/drivers beyond the demo, RTOS integrations, WASM/Emscripten runtime validation, graphics framework, game engine. See `site/roadmap.html`.
- **Python-like syntax:** FTL is C++20 with Python-like ergonomics (`ftl.hpp`, `print`/`input`, RAII containers, one-line parallel/sleep/convert/random); it is not a Python interpreter or embedded scripting runtime.

---

## License

Apache-2.0. See [`LICENSE`](LICENSE).
