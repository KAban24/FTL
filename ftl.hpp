#pragma once

// FTL — Freestanding Template Library: release core umbrella.
// Ядро релиза FTL — без SF-проверок, логов, контрактов и оверхеда.
//
// Pure release path: `ftl::` core containers, network/reactor, crypto,
// random, convert, time, math, os/nt, console/filesystem. `ftl::sf::` is an
// optional prototyping/debug/stability layer in `ftl_sf.hpp`.
// Чистый релизный путь: core-контейнеры, сеть/реактор, крипта, утилиты, математика.
// `ftl::sf::` — опциональный слой прототипирования/дебага/стабильности в `ftl_sf.hpp`.

#include "types.hpp"
#include "bit.hpp"
#include "traits.hpp"
#include "utility.hpp"
#include "limits.hpp"
#include "placement.hpp"
#include "atomic.hpp"
#include "source_location.hpp"
#include "concepts.hpp"
#include "memory.hpp"
#include "cstr.hpp"
#include "fmt.hpp"
#include "sys.hpp"

#include "allocator.hpp"
#include "mt.hpp"

#include "core/containers.hpp"
#include "core/ptr.hpp"
#include "core/clock.hpp"
#include "convert.hpp"
#include "random.hpp"
#include "time.hpp"
#include "algorithms.hpp"
#include "core/concurrency.hpp"
#include "vectorize.hpp"
#include "entry.hpp"

#include "core/crypto.hpp"
#include "core/network.hpp"
#include "core/packet.hpp"

#include "nt.hpp"
#include "os/os.hpp"
#include "console.hpp"
#include "filesystem.hpp"
#include "mmap.hpp"
#include "math/math.hpp"
