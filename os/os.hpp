#pragma once

// FTL OS abstraction umbrella header.
// Зонтичный заголовок абстракции операционной системы FTL.
//
// This header exposes the complete `ftl::os` surface in one include:
//   - `os/error.hpp`            stable `Error`/`Result<T>` model
//   - `os/system.hpp`           CPU/page/cache info, directories, user/host info
//   - `os/environment.hpp`      environment variables and allocation-free iteration
//   - `os/process.hpp`          current/parent PID, spawn, pipes capture, wait/kill
//   - `os/dynamic_library.hpp`  dlopen/LoadLibrary symbol loading
//   - `os/pipe.hpp`             move-only pipes with nonblocking/CLOEXEC options
//   - `os/terminal.hpp`         TTY/color/size and raw-mode guard
//   - `os/virtual_memory.hpp`   reserve/commit/protect/advise/release pages
//   - `nt.hpp`                  direct native APIs `ftl::nt` (Linux raw syscalls, POSIX/win32 guards)
//
// Design rules / Правила дизайна:
//   - No exceptions, no RTTI, no virtual dispatch.
//   - Every fallible operation returns `ftl::os::Result<T>` or `Error`.
//   - POSIX implementations are verified on Linux; Windows/Emscripten branches
//     are guarded and documented for ports. Kernel/RTOS integrations can layer
//     their own entry points via `entry.hpp` and freestanding FTL headers.
//   - No hidden global locks or heap allocations on hot paths; fixed-size
//     string buffers (`OsString`, `PathString`) avoid CRT allocation.
//   - No exceptions, RTTI, virtual functions. / Без исключений, RTTI и virtual.
//
// Этот заголовок подключает весь API `ftl::os` одним include:
//   ошибки/Result, системную информацию, окружение, процессы, динамические
//   библиотеки, pipe, терминал и виртуальную память. POSIX-ветки проверены на
//   Linux; Windows/Emscripten-ветки закрыты guards и задокументированы.

#include "error.hpp"
#include "system.hpp"
#include "environment.hpp"
#include "process.hpp"
#include "dynamic_library.hpp"
#include "pipe.hpp"
#include "terminal.hpp"
#include "virtual_memory.hpp"
#include "nt.hpp"
