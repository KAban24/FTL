# FTL OSDev (`osdev/`)

Freestanding, zero-CRT, zero-syscall, zero-exception, zero-RTTI foundation for writing your own OS kernel or bare-metal firmware in C++20.

Include the umbrella header:

```cpp
#include "osdev/osdev.hpp"
```

## Modules

| Header | Contents |
|---|---|
| `config.hpp` | Defines (`FTL_OSDEV`, `FTL_FREESTANDING`, `FTL_KERNEL_MODE`, `FTL_NO_TLS`, `FTL_NO_CRT`, `FTL_NO_EXCEPTIONS`, `FTL_NO_RTTI`), arch detection (`x86_64`, `i386`, `aarch64`, `riscv64`), alignment/page constants (`kPageSize`, `kHugePage2M`, `kHugePage1G`), barriers, IRQ/HLT hooks, `panic()` / `FTL_OSDEV_ASSERT`. |
| `math.hpp` | Integer/bit helpers (`gcd`, `lcm`, `popcount64`, `clz64`, `ctz64`, `nextPow2`, `rotl`/`rotr`, `mulHighU64`, `mulDivU64`, overflow-checked ops), fixed-point `fixedQ<N>` (`q16_16`, `q32_32` for `-mno-sse`), and freestanding IEEE-754 `double` math (`fabs`, `floor`, `ceil`, `round`, `trunc`, `fmod`, `sqrt`, `sin`, `cos`, `tan`, `atan`, `atan2`, `exp`, `log`). |
| `allocator.hpp` | `bumpAllocator` (+ `save`/`restore`/`arenaScope`), `poolAllocator<BlockSize, BlockCount>`, `pageFrameAllocator` (bitmap PMM with contiguous alloc & double-free guard), `freeListAllocator` (coalescing kernel heap `alloc`/`realloc`/`free` with magic/double-free checks). |
| `sync.hpp` | `cpuRelax()`, `atomic<T>` (compiler builtins), `spinlock`/`lockGuard`, `irqSpinlock`/`irqLockGuard`, `ticketLock`, `rwSpinlock`, `seqlock`, `onceFlag`, `barrier`, `spscRing<T, CapacityPow2>`, `mmio::*`, `portIo::*`. |
| `timer.hpp` | `readCycles()`, `readCyclesSerialized()`, `tickTimer`, `clockSource` (fixed-point tick↔ns + `spinTicks`/`spinNs`), `monotonicClock` (seqlock-backed SMP uptime clock). |
| `random.hpp` | `hardwareEntropy()` (`RDRAND`/`RNDR`), `rng` (`xoshiro256**` with unbiased `mulHighU64` `range`), `chacha20Rng` (RFC 8439 CSPRNG). |
| `scheduler.hpp` | `scheduler<MaxTasks>` (cooperative periodic/one-shot), `priorityScheduler<MaxTasks, NumPriorities>` (O(1) priority bitmap via `ctz64`, task states, sleep/wake, block/unblock, quantum tracking, CPU affinity bitmask). |
| `ramfs.hpp` | Fixed-table zero-allocation in-memory filesystem (`ramFs<MaxFiles, MaxFileSize, MaxNameLen>`). |
| `osdev_flags.cmake` | Ready-to-use `ftl_osdev_configure_target(target ARCH x86_64|aarch64|riscv64)` CMake helper. |

## Recommended Kernel Compilation Flags (x86_64)

```bash
g++ -std=c++20 -O2 -ffreestanding -fno-exceptions -fno-rtti \
    -fno-stack-protector -fno-pie -fno-pic -fno-use-cxa-atexit \
    -fno-threadsafe-statics -nostdlib -m64 -mno-red-zone \
    -mno-mmx -mno-sse -mno-sse2 -mcmodel=kernel \
    -DFTL_OSDEV=1 -DFTL_KERNEL_MODE=1 -DFTL_FREESTANDING=1 \
    -DFTL_NO_TLS=1 -DFTL_OSDEV_ALLOW_PRIVILEGED_OPS=1 \
    -Wall -Wextra -Wpedantic -Werror -I/path/to/FTL -c kernel.cpp
```

For usermode unit tests, leave `FTL_OSDEV_ALLOW_PRIVILEGED_OPS` at its default (`0` when `__STDC_HOSTED__ == 1`) so `cli`/`sti`/`hlt` compile as safe no-ops.
