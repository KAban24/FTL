#pragma once

// FTL OSDev toolkit (EXPERIMENTAL).
// Minimal-overhead, zero-syscall, zero-CRT freestanding building blocks for
// kernel and bare-metal prototypes. API may change without compatibility shims.
// Экспериментальный набор для OSDev/ядра без сисколлов, CRT и аллокаций кучи.

#include "allocator.hpp"
#include "sync.hpp"
#include "timer.hpp"
#include "random.hpp"
#include "scheduler.hpp"
#include "ramfs.hpp"

namespace ftl::osdev {

inline constexpr bool kExperimental = true;

} // namespace ftl::osdev
