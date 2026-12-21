#pragma once

// FTL SF umbrella: optional safety/stability layer for prototypes and debugging.
// SF-слой FTL: опциональная страховка/стабильность для прототипов и отладки.
//
// SF is a crutch, not the release core: use `ftl.hpp` + `ftl_core` for a
// zero-check release; include this header / link `ftl` when you want checked
// containers, contracts, bilingual diagnostics, Scheduler/parallel or the SF
// networking layer. Debug SF = fail-fast trap; Release SF = soft containment
// (logs EN/RU, keeps running, bool false / thread-local sink / ignored double-free).
// SF — костыль, не релизное ядро: для чистого релиза используй `ftl.hpp` и
// `ftl_core`; подключай этот заголовок/линкуй `ftl`, если нужны проверяемые
// контейнеры, контракты, двуязычная диагностика, Scheduler/parallel или SF-сеть.
// Debug SF — остановка на ошибке; Release SF — мягкое удержание бага без падения.

#include "ftl.hpp"

#include "config.hpp"
#include "contract.hpp"
#include "diagnostics.hpp"
#include "containment.hpp"
#include "forensics.hpp"
#include "checks.hpp"
#include "alloc.hpp"
#include "ptr.hpp"
#include "container_base.hpp"
#include "containers.hpp"
#include "vector.hpp"
#include "string.hpp"
#include "deque.hpp"
#include "list.hpp"
#include "map.hpp"
#include "set.hpp"
#include "queue.hpp"
#include "stack.hpp"
#include "ring_buffer.hpp"
#include "array.hpp"
#include "span.hpp"
#include "optional.hpp"
#include "pair.hpp"
#include "locked.hpp"
#include "clock.hpp"
#include "scheduler.hpp"
#include "parallel.hpp"
#include "network.hpp"
#include "reactor.hpp"
#include "network_codec.hpp"
#include "crypto/crypto.hpp"
#include "advice.hpp"
