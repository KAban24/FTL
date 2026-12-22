const TELEGRAM_URL = "https://t.me/kaban2402";
const STORAGE_LANG = "ftl.lang";
const STORAGE_THEME = "ftl.theme";
const STORAGE_LEARN = "ftl.learn.level";

const B = (en, ru) => ({ en, ru });
const N = (v, cls) => ({ v: v, cls: cls || "num" });
const T = (tag, text) => ({ tag: tag, text: text });
const HN = (en, ru) => ({ en: en, ru: ru, num: true });

const I18N = {
  en: {
    "meta.index.title": "FTL — Freestanding Template Library · v0.5.1-beta",
    "meta.docs.title": "FTL — Freestanding Template Library · docs",
    "meta.benchmarks.title": "FTL — Freestanding Template Library · benchmarks",
    "meta.lab.title": "FTL — Freestanding Template Library · 3D lab",
    "meta.roadmap.title": "FTL — Freestanding Template Library · roadmap",
    "meta.community.title": "FTL — Freestanding Template Library · test and report",
    "meta.learn.title": "FTL — Freestanding Template Library · learn",
    "a11y.skip": "Skip to content",
    "brand.sub": "Freestanding Template Library · v0.5.1-beta",
    "nav.index": "Overview",
    "nav.docs": "Docs",
    "nav.learn": "Learn",
    "nav.benchmarks": "Benchmarks",
    "nav.lab": "3D Lab",
    "nav.roadmap": "Roadmap",
    "nav.community": "Community",
    "ui.lang": "Switch language",
    "ui.theme": "Toggle theme",
    "ui.menu": "Menu",
    "ui.copy": "Copy",
    "ui.copied": "Copied",
    "crumbs.ftl": "FTL",
    "footer.about": "FTL — Freestanding Template Library (v0.5.1-beta): header-first C++20 runtime with two release paths — core ftl.hpp + ftl_core (ftl::vector, ftl::string, ftl::deque, ftl::list, ftl::hashMap, zero SF checks, contracts or logs) and optional ftl_sf.hpp + ftl SF layer (checked containers, smart pointers, bilingual EN/RU diagnostics, contracts, Scheduler/parallel; Debug fail-fast trap and layer/namespace advisor SF-LAYER-XX, Release SF holds bugs via soft containment for stability so the program stays alive). Includes print/input, conversion/random/time helpers, highload reactor server, algorithms, experimental crypto with 172304-check vector audit, native syscalls, OS wrappers and math. Zero STL/CRT in library and app code (Tests and opt-in Bridge/StlBridge.hpp may use std). Verified on Linux x86-64 usermode. Repository references: README.md, FOR_LLM.md, CRYPTO_AUDIT.md and STRESS_REPORT.md.",
    "footer.manual": "Manual",
    "footer.project": "Project",
    "footer.telegram": "Telegram",
    "footer.status": "Status",
    "footer.st1": "Beta v0.5.1-beta · C++20 · -fno-exceptions -fno-rtti",
    "footer.st2": "Verified: Linux x86-64 usermode",
    "footer.st3": "Crypto: experimental, unaudited",
    "footer.copy": "FTL engineering manual",
    "footer.host": "Measurements: one noisy host · indicative only",
    "index.title": "FTL — Freestanding Template Library · v0.5.1-beta",
    "index.lead": "FTL — Freestanding Template Library (beta v0.5.1-beta): Python-like developer simplicity with two release paths. Core max-speed path: #include \"ftl.hpp\" and link ftl_core — pure ftl:: with lowercase-first containers ftl::vector, ftl::string, ftl::deque, ftl::list, ftl::hashMap, print/input, conv/random/time helpers, core ftl::net networking and ftl::crypto, zero SF checks, contracts or logs. Optional SF crutch: ftl_sf.hpp + ftl adds checked containers, contracts, bilingual EN/RU diagnostics and Scheduler/parallel for prototypes, debugging and stable Release builds — Debug fails fast with ftl::Trap() and installs the layer/namespace advisor (SF-LAYER-01..12); Release SF holds bugs via soft containment for stability with EN/RU logs, false returns, thread-local OOB sink and ignored double-free so the program stays alive. Strict compile-time profile: cmake -DFTL_SAFETY_COMPILE=ON forces SF_SAFETY_LEVEL_HARD, defines FTL_SAFETY_COMPILE=1 and runs two nested Debug HARD sanitizer passes (memory ASan+UBSan+LSan, threads TSan, 47 tests each). Includes algorithms, experimental crypto with a 172304-check vector audit, native syscalls, OS wrappers and single-precision math. Zero STL/CRT in library and app code. Engineering manual and status report, not a product landing page.",
    "index.meta.verified": "Linux x86-64 usermode verified",
    "index.meta.crypto": "Crypto: experimental, unaudited",
    "index.meta.beta": "Beta v0.5.1-beta",
    "index.eyebrow.features": "Core advantages",
    "index.sec.features": "What FTL gives you",
    "index.note.features": "Concrete engineering properties with links to the detailed manual pages. No marketing claims.",
    "index.eyebrow.status": "Status",
    "index.sec.status": "Project status",
    "index.note.status": "What is in tree, what has been executed on the verification host, and what remains experimental or unverified.",
    "index.eyebrow.start": "Start here",
    "index.sec.quick": "Quick start",
    "index.note.quick": "Core quick start with one include: copy quickstart.cpp using ftl.hpp and link CMake target ftl_core (mirrors Examples/QuickStart.cpp; core ftl::vector, ftl::string, ftl::conv, ftl::random, ftl::time::sleep::nano). CMake builds both ftl_core (zero SF) and ftl (optional SF layer); add ftl_sf.hpp only when you want SF checks, contracts, diagnostics, layer advisor or Scheduler/parallel. SF Debug = auto HARD fail-fast, Release = auto MEDIUM soft containment stability (Release SF holds bugs and keeps the program alive); optional -DSF_SAFETY_LEVEL=LIGHT|MEDIUM|HARD. Strict compile-time profile: cmake -S . -B build-safety -DFTL_SAFETY_COMPILE=ON; cmake --build build-safety -j forces SF_SAFETY_LEVEL_HARD, defines FTL_SAFETY_COMPILE=1 on ftl_core/ftl and runs ftl_safety_compile (nested Debug HARD memory ASan+UBSan+LSan and threads TSan passes, 47 tests each).",
    "index.cap.cmake": "Configure ftl_core + ftl, tests, or the FTL_SAFETY_COMPILE two-pass profile",
    "index.cap.program": "Core quick start (ftl.hpp + ftl_core): ftl::vector, ftl::string, print, conv, random, time",
    "index.eyebrow.arch": "Namespaces and headers",
    "index.sec.arch": "Architecture map",
    "index.note.arch": "Every row links to the matching chapter of the API reference.",
    "index.eyebrow.numbers": "One noisy host",
    "index.sec.numbers": "Latest measured numbers",
    "index.link.bench": "All measurements and charts",
    "index.eyebrow.explore": "Manual sections",
    "index.sec.explore": "Where to go next",
    "index.eyebrow.limits": "Known boundaries",
    "index.sec.limits": "Current limits",
    "index.note.limits": "Read these before treating any result or module as production-ready.",
    "docs.title": "API documentation",
    "docs.lead": "Reference for every public module family across both FTL release paths — core ftl.hpp + ftl_core and optional SF ftl_sf.hpp + ftl — including the SF layer/namespace advisor (sf.layers, SF-LAYER-01..12) and the FTL_SAFETY_COMPILE memory+thread safety profile: what each interface does, a usage snippet, caveats and performance or safety notes. Entries are grouped by chapter, filterable and collapsible. Examples are syntax-checked against the headers with g++ -std=c++20 -fsyntax-only; report mismatches through the Community page.",
    "docs.meta.verified": "Linux x86-64 usermode baseline",
    "docs.meta.exp": "Crypto marked experimental",
    "docs.searchLabel": "Filter",
    "docs.search": "Search API, header, caveat",
    "docs.chapters": "Chapters",
    "docs.expand": "Expand all",
    "docs.collapse": "Collapse all",
    "docs.hint": "Select an entry header to open details. Search expands matching entries.",
    "docs.searchStatus": "{n} of {total} pages match",
    "docs.searchNone": "No pages match",
    "docs.pager.prev": "Previous page",
    "docs.pager.next": "Next page",
    "docs.chapterLabel": "Chapter {num} · {title}",
    "docs.step.what": "What it is and why use it",
    "docs.step.usage": "How to use it",
    "docs.step.variants": "Variants, options and overloads",
    "docs.step.ref": "API reference, caveats and performance",
    "docs.step.next": "Related pages and plans",
    "docs.ref.sig": "Signature",
    "docs.ref.caveats": "Caveats and gotchas",
    "docs.ref.perf": "Performance / safety notes",
    "docs.related.links": "Project links",
    "docs.related.chapter": "Pages in this chapter",
    "docs.related.prev": "Previous",
    "docs.related.next": "Next",
    "docs.label.what": "What it does",
    "docs.label.example": "Example",
    "docs.label.caveats": "Caveats",
    "docs.label.notes": "Performance / safety",
    "docs.count": "Showing {n} of {total} entries",
    "docs.empty": "No entries match the current filter.",
    "docs.all": "All chapters",
    "docs.crypto.title": "Experimental crypto",
    "docs.crypto.body": "Every cryptography entry is experimental and not independently audited for production use. Tests/CryptoVectorTest.cpp (172304 checks), Tests/crypto_reference_check.py and CRYPTO_AUDIT.md document vectors and wipe/constant-time checks; they do not replace external audit or hardware side-channel evaluation. Do not use for production TLS, certificates or long-term secrets.",
    "docs.tag.class": "class",
    "docs.tag.function": "function",
    "docs.tag.macro": "macro",
    "docs.tag.header": "header",
    "docs.tag.module": "module",
    "docs.tag.config": "config",
    "bench.title": "Measured benchmarks",
    "bench.lead": "Current-run measurements and earlier ranges for memory, containers, parallel scheduling, highload reactor server (1 to 10K connections), the native ftl::nt layer, crypto and the frame codec. Numbers come from one noisy host and are reported as ranges or single best-of-N outcomes, never as guarantees. Where the current run differs from the previous range, both are shown.",
    "bench.meta.noisy": "Noisy host · best-of-N · indicative",
    "bench.eyebrow.table": "Raw data",
    "bench.sec.table": "Measurement tables",
    "bench.note.table": "Current run values first; earlier ranges or previous-run numbers in the next column. Speedups above 1.0× favor FTL/SF; throughput and latency rows state their direction.",
    "bench.notice.tag": "Read first",
    "bench.notice.p1": "Host: AMD Ryzen 9 7845HX (12C/24T), Linux x86-64, GCC 16.2 / Clang 23. Release builds use -O3 -DNDEBUG; framework benchmarks pin 12 CPUs. Best-of-N on a noisy machine, so drift between runs is expected.",
    "bench.notice.p2": "Current framework run: SSO 15-char strings, vector push_back and shared_ptr are faster than the reference, while 255 B heap-string construct/destroy and unordered_map remain slower; size-mode Rust-free container/memory rows are updated in README.md. Crypto throughput is inside or above earlier ranges and highload numbers reflect the latest recorded ReactorBench run. Re-run on your hardware before relying on any figure.",
    "bench.eyebrow.chart": "Interactive",
    "bench.sec.chart": "Compare current run and previous range",
    "bench.note.chart": "Pick a group and a row. Bars show the current run; brackets show the earlier range where one exists. Values are not interpolated.",
    "bench.tab.containers": "Containers & memory",
    "bench.tab.parallel": "Parallel scaling",
    "bench.tab.crypto": "Crypto & network",
    "bench.eyebrow.method": "How to read and reproduce",
    "bench.sec.method": "Methodology and caveats",
    "bench.method.p1": "All numbers are indicative measurements from a single machine. Speedups compare FTL/SF facilities against STL or single-thread baselines from the same source files; throughput and latency rows are absolute. Current-run and previous-range columns may come from different builds or host load states. Recorded benchmark runs predate the core/SF split and were taken with the full SF build; no separate core-only measurements are claimed here.",
    "bench.method.p2": "Parallel results depend on workload shape, element count, executor mode and chunking. At 100M elements light-workload and reduce speedups drop sharply toward memory bandwidth and merge cost. Below the default minParallelCount of 256 elements work runs inline, and pool start + stop overhead dominates small arrays.",
    "bench.method.p3": "CryptoBench final run uses runtime SIMD/ISA dispatch: SHA-NI SHA-256, AES-NI + PCLMUL GHASH for AES-CTR/GCM, AVX2 ChaCha20/Poly1305/BLAKE2/BLAKE3/Argon2 with scalar fallback. Crypto is experimental and unaudited. Frame encode + decode timing covers the 256 B payload frame loop with checksum validation.",
    "bench.method.p4": "Native layer numbers come from Tests/NtBench.cpp on the same one noisy host: measured, not a guarantee. Bypassing libc is not generally faster — raw gettid is ~211 vs ~227 ns (~7%), raw clock_gettime is ~266.75 vs vDSO ~15.54 ns (~17.16× slower), mmap/munmap is within noise, and NativeAllocator is ~19.5–19.9 ns/small alloc vs ftl::mt::alloc 2.59–2.95 ns and malloc 4.54–11.49 ns (large blocks slower). Use ftl::nt for direct OS control and portability, and keep ftl::mt::alloc on hot allocation paths.",
    "bench.method.p5": "Highload reactor measurements use Tests/ReactorBench.cpp: 3 s per case, 24 hardware threads, all_workers = 8, client_threads = 8, same-process loopback client+server and native io_uring where available. C1K 8-worker throughput includes client/loopback contribution; poll fallback is limited to 1024 fds; numbers vary run-to-run on one noisy host (previous run C10K 8w epoll 755243 / io_uring 747718 RPS, C1K 8w 1002623 RPS) and are not a hardware limit or guarantee.",
    "bench.check.col": "Caveat",
    "bench.check.why": "Why it matters",
    "lab.title": "3D scaling lab",
    "lab.lead": "A restrained WebGL2 field of worker columns with a Canvas 2D fallback. Threads, work volume, workload, executor mode and safety level drive the picture; safety levels apply to the optional SF layer, while core ftl.hpp + ftl_core has zero SF overhead. Numeric outputs are a projection calibrated to measured 4-worker points at 10M elements, not new measurements.",
    "lab.meta.backend": "WebGL2 · Canvas 2D fallback",
    "lab.meta.anchor": "Anchors: current run, 4 workers, 10M elements",
    "lab.hint": "Drag to orbit · wheel to zoom",
    "lab.threads": "Worker threads",
    "lab.elements": "Elements",
    "lab.workload": "Workload",
    "lab.mode": "Executor mode",
    "lab.safety": "Safety level",
    "lab.work.light": "Light",
    "lab.work.heavy": "Heavy",
    "lab.work.reduce": "Reduce",
    "lab.mode.static": "Static",
    "lab.mode.dynamic": "Dynamic",
    "lab.mode.guided": "Guided",
    "lab.safety.light": "LIGHT",
    "lab.safety.medium": "MEDIUM",
    "lab.safety.hard": "HARD",
    "lab.reset": "Reset view",
    "lab.note": "Projection calibrated to 4-worker current-run points at 10M; not a fresh benchmark. Safety metadata applies to the optional SF layer; core ftl.hpp + ftl_core has zero SF overhead.",
    "lab.eyebrow.outputs": "Projected outputs",
    "lab.sec.outputs": "Model outputs for the selected point",
    "lab.note.outputs": "Only the 4-worker 10M anchors are measured. Thread scaling, time index and footprints are computed from them.",
    "lab.disc.tag": "Model boundary",
    "lab.disc.p1": "Projected speedup for other thread counts follows a saturating curve through 1.0× at one worker and the measured 4-worker anchor. It does not model cache topology, thermal throttling or host noise.",
    "lab.disc.p2": "At 100M elements measured speedups fall below the 10M anchor for light work and reduce (see Benchmarks). The lab keeps the 10M anchor and prints the measured 100M saturation values when elements exceed 20M so the projection is not mistaken for a measurement.",
    "lab.m.speed": "Projected speedup",
    "lab.m.time": "Projected time index",
    "lab.m.buffer": "Buffer footprint",
    "lab.m.meta": "Safety allocator metadata",
    "lab.m.string": "ftl::string / ftl::sf::String object size",
    "lab.m.startup": "4-worker start + stop",
    "lab.note.light": "Optional SF layer — LIGHT: basic checks (bounds, null, overflow, failed allocation); base allocator path with +0 B metadata per allocation. Debug fails fast with ftl::Trap(); Release logs the bilingual EN/RU diagnostic and soft-contains while the program stays alive.",
    "lab.note.medium": "Optional SF layer — MEDIUM: additional Medium checks (double-free, alignment, poisoning, invariants, numeric guards for NaN/Inf/domain/range/overlap); allocator remains on the base path with +0 B metadata per allocation; Release logs EN/RU and contains softly.",
    "lab.note.hard": "Optional SF layer — HARD: adds threading, races, lock-order, concurrency, canaries, liveness and registry checks; each SF allocation uses the heavy allocator with a 64 B HeavyAllocHeader and a 32 B tail guard (+96 B) plus the live-pointer registry. Freed memory is filled with 0xDD; registry memory is extra and not included in the per-allocation figure.",
    "lab.note.saturation": "Elements exceed 20M: measured 100M results are lower than the 10M anchor — light 1.04–1.07× (Static/Dynamic/Guided), reduce 1.07×. The projection above does not model this saturation.",
    "lab.note.saturationOff": "Anchor at 10M elements is active. Raise elements above 20M to see the measured 100M saturation caveat.",
    "road.title": "Roadmap and plans",
    "road.lead": "A strict split between what exists in the tree today, what is being validated or hardened next, and what is planned only. Planned items are direction, not commitments; there are no dates or delivery promises here.",
    "road.meta.now": "Linux x86-64 usermode verified now",
    "road.meta.warn": "Plans are not code",
    "road.eyebrow.avail": "Present state",
    "road.sec.avail": "Available now in the tree",
    "road.note.avail": "Modules exist as headers and sources; status reflects what has actually been compiled and executed on the verification host, not what was merely written.",
    "road.legend.avail": "In tree and exercised on Linux x86-64 usermode",
    "road.legend.prog": "In tree, validation or hardening continues",
    "road.legend.plan": "Design direction only — no shipped implementation",
    "road.eyebrow.prog": "Next work",
    "road.sec.prog": "In progress and validation",
    "road.note.prog": "Concrete work items that follow from current limitations. Order may change based on reproduced failures and community demand.",
    "road.eyebrow.planned": "Direction",
    "road.sec.planned": "Planned work",
    "road.note.planned": "Architectural directions that are not implemented as finished subsystems today. Each card states what exists as a first step and what is still missing.",
    "road.warn.tag": "No schedule",
    "road.warn.body": "Nothing in this section is a release promise. Features enter the tree only when tests, failure paths and documentation exist; until then treat them as absent.",
    "road.eyebrow.only": "Explicit boundaries",
    "road.sec.only": "Only in plans",
    "road.note.only": "Two areas people ask about most. They are listed separately so nobody mistakes plans for available software.",
    "road.eyebrow.community": "Priorities",
    "road.sec.community": "Testing and community demands",
    "road.cta.title": "Reproduce first, then demand",
    "road.cta.body": "Roadmap order is driven by reproducible bug reports, sanitizer findings, benchmark reproductions and concrete API critiques. Send failing cases and measured numbers directly to @kaban2402 in Telegram; see the community page for the checklist.",
    "road.cta.btn": "Open test and report guide",
    "community.title": "Test it, then challenge the claims",
    "community.lead": "FTL is beta (v0.5.1-beta) and experimental in crypto. The site publishes what was measured and what is still unverified; the fastest way to improve it is a reproducible failure, a sanitizer report or a benchmark rerun. Use the checklist below and send evidence directly to @kaban2402 in Telegram.",
    "community.meta.alpha": "Beta v0.5.1-beta · API may change",
    "community.meta.crypto": "Crypto unaudited",
    "community.meta.repro": "Reproductions first",
    "community.eyebrow.steps": "Hands on",
    "community.sec.steps": "Test checklist",
    "community.note.steps": "Run as much as your machine allows. If a step fails, stop there and report the exact step, command and output.",
    "community.eyebrow.report": "Feedback",
    "community.sec.report": "Report bugs, roasts and benchmark disputes",
    "community.note.report": "Reports are welcome in any tone as long as they carry enough detail to reproduce the result or the disagreement.",
    "community.eyebrow.telegram": "Telegram",
    "community.telegram.title": "Direct bug reports in Telegram",
    "community.telegram.body": "Found a bug, sanitizer finding, disputed benchmark or docs error? Send a direct message to @kaban2402 on Telegram with host, compiler and exact reproduction details. No group chat or channel is required.",
    "community.telegram.btn": "Message @kaban2402",
    "community.telegram.note": "Direct messages only: include the failing command, full output, compiler/OS/host details and whether sanitizers were enabled.",
    "tg.notConfigured": "Telegram contact is unavailable in this build",
    "tg.notConfiguredShort": "Telegram unavailable",
    "tg.placeholder": "@kaban2402",
    "community.report.col": "Report type",
    "community.report.must": "What it must include",
    "community.report.note": "Expected behavior, actual behavior, exact command and full error text beat summaries. Never paste production secrets or private keys.",
    "community.eyebrow.status": "Honest labels",
    "community.sec.status": "Beta and experimental status",
    "community.alpha.tag": "Beta v0.5.1-beta",
    "community.alpha.p1": "FTL is beta (v0.5.1-beta): two release paths — core ftl.hpp + ftl_core with zero SF overhead and optional ftl_sf.hpp + ftl SF layer as a crutch for prototypes, debugging and stable Release builds where Release SF holds bugs via soft containment for stability — plus the Debug SF layer/namespace advisor and FTL_SAFETY_COMPILE two-pass safety profile. Public APIs may change without compatibility shims while parallel, math, highload/reactor, codec, OS and prototype APIs are stabilized. Functional style and surface are not frozen.",
    "community.alpha.p2": "Experimental crypto has RFC/NIST vector checks and CRYPTO_AUDIT.md but no independent external audit or hardware side-channel proof. It must not be used for production TLS, certificate validation or long-term secret storage.",
    "community.eyebrow.claims": "Audit trail",
    "community.sec.claims": "Claims to challenge",
    "community.note.claims": "Every public statement on this site should be falsifiable. If a claim fails on your machine, that is a bug in the claim or in the code — report it.",
    "docs.learnTitle": "New to FTL?",
    "docs.learnBody": "Start with the 3-level Learn tab: Beginner, Intermediate and Advanced internals, bilingual EN/RU.",
    "docs.learnBtn": "Open Learn",
    "learn.title": "Learn FTL in three levels",
    "learn.lead": "A guided, bilingual path from the first include to reactor internals. Start as a beginner with core OOP primitives, continue to settings and tuning, then open the hood on frames, queues, SIMD dispatch and random sampling.",
    "learn.meta.levels": "3 levels · 21 chapters",
    "learn.meta.style": "Core ftl.hpp + ftl_core examples",
    "learn.meta.caveat": "Beta API · Linux x86-64 verified",
    "learn.tabsLabel": "Learning levels",
    "learn.tocLabel": "Chapters",
    "learn.stepsLabel": "Level path",
    "learn.progress": "Chapter {n} of {total}",
    "learn.progressLevel": "{label} · chapter {n} of {total}",
    "learn.prev": "Previous level",
    "learn.next": "Next level",
    "learn.callout.tip": "Tip",
    "learn.callout.why": "Why",
    "learn.callout.warn": "Caveat",
    "learn.callout.info": "Note",
    "learn.sideNote": "Use the arrow keys on the level tabs. The chosen level is stored locally and deep-linked as #beginner, #intermediate or #advanced.",
    "learn.w.random.title": "Live demo: random<T>",
    "learn.w.random.btn": "Roll again",
    "learn.w.random.roll": "Browser roll",
    "learn.w.random.note": "Illustrative browser values. In C++ the same calls use xoshiro256** and OS CSPRNG tokens; seed 42 makes gen() reproducible.",
    "learn.w.random.snippet": "C++ equivalent",
    "learn.w.server.title": "Live builder: server.set",
    "learn.w.server.note": "Change the fields and the generated C++ snippet updates immediately.",
    "learn.w.server.port": "Port",
    "learn.w.server.workers": "Workers",
    "learn.w.server.backlog": "Backlog",
    "learn.w.server.maxConn": "Max connections",
    "learn.w.server.idle": "Idle timeout, ms",
    "learn.w.server.frame": "Frame codec",
    "learn.w.server.maxPayload": "Max frame payload",
    "learn.w.server.nodelay": "TCP no delay",
    "learn.w.server.reuse": "Reuse port",
    "learn.w.server.reset": "Reset",
    "learn.w.server.snippet": "Generated C++",
    "learn.w.pool.title": "Live demo: ThreadPool tasks",
    "learn.w.pool.btn": "Run 8 tasks",
    "learn.w.pool.workers": "Worker {n}",
    "learn.w.pool.idle": "idle",
    "learn.w.pool.running": "running",
    "learn.w.pool.done": "done",
    "learn.w.pool.progress": "Tasks finished: {done} / {total}",
    "learn.w.pool.sum": "parallelReduce sum: {sum}",
    "learn.w.pool.note": "Browser animation of 8 tasks on 4 workers. C++ submits closures to ftl::mt::ThreadPool and waits with waitIdle().",
    "learn.w.pool.snippet": "C++ equivalent"
  },
  ru: {
    "meta.index.title": "FTL — Freestanding Template Library · v0.5.1-beta",
    "meta.docs.title": "FTL — Freestanding Template Library · документация",
    "meta.benchmarks.title": "FTL — Freestanding Template Library · бенчмарки",
    "meta.lab.title": "FTL — Freestanding Template Library · 3D-лаборатория",
    "meta.roadmap.title": "FTL — Freestanding Template Library · планы",
    "meta.community.title": "FTL — Freestanding Template Library · тестирование и отчёты",
    "meta.learn.title": "FTL — Freestanding Template Library · учебник",
    "a11y.skip": "Перейти к содержимому",
    "brand.sub": "Freestanding Template Library · v0.5.1-beta",
    "nav.index": "Обзор",
    "nav.docs": "Документация",
    "nav.learn": "Учебник",
    "nav.benchmarks": "Бенчмарки",
    "nav.lab": "3D-лаб",
    "nav.roadmap": "Планы",
    "nav.community": "Сообщество",
    "ui.lang": "Переключить язык",
    "ui.theme": "Переключить тему",
    "ui.menu": "Меню",
    "ui.copy": "Копировать",
    "ui.copied": "Скопировано",
    "crumbs.ftl": "FTL",
    "footer.about": "FTL — Freestanding Template Library (v0.5.1-beta): header-first рантайм C++20 с двумя релизными путями — core ftl.hpp + ftl_core (ftl::vector, ftl::string, ftl::deque, ftl::list, ftl::hashMap, ноль проверок/контрактов/логов SF) и опциональный SF-слой ftl_sf.hpp + ftl (проверяемые контейнеры, умные указатели, двуязычная диагностика EN/RU, контракты, Scheduler/parallel; Debug fail-fast trap и советчик слоёв/пространств имён SF-LAYER-XX, Release SF удерживает ошибки мягкой обработкой для стабильности, программа остаётся живой). Включает print/input, помощники conversion/random/time, highload-сервер-реактор, алгоритмы, экспериментальную криптографию с векторным аудитом на 172304 проверки, нативные системные вызовы, обёртки ОС и математику. Ноль STL/CRT в библиотеке и коде приложений (Tests и опциональный Bridge/StlBridge.hpp могут использовать std). Проверено на Linux x86-64 usermode. Ссылки репозитория: README.md, FOR_LLM.md, CRYPTO_AUDIT.md и STRESS_REPORT.md.",
    "footer.manual": "Руководство",
    "footer.project": "Проект",
    "footer.telegram": "Telegram",
    "footer.status": "Статус",
    "footer.st1": "Бета v0.5.1-beta · C++20 · -fno-exceptions -fno-rtti",
    "footer.st2": "Проверено: Linux x86-64 usermode",
    "footer.st3": "Криптография: экспериментально, без аудита",
    "footer.copy": "Инженерное руководство FTL",
    "footer.host": "Замеры: один шумный хост · только ориентир",
    "index.title": "FTL — Freestanding Template Library · v0.5.1-beta",
    "index.lead": "FTL — Freestanding Template Library (бета v0.5.1-beta): питоновская простота разработки с двумя релизными путями. Core-путь максимальной скорости: #include \"ftl.hpp\" и линковка ftl_core — чистый ftl:: с контейнерами, где первая часть имени в нижнем регистре: ftl::vector, ftl::string, ftl::deque, ftl::list, ftl::hashMap, print/input, помощники conv/random/time, core-сеть ftl::net и ftl::crypto, ноль проверок, контрактов и логов SF. Опциональный SF-костыль: ftl_sf.hpp + ftl добавляет проверяемые контейнеры, контракты, двуязычную диагностику EN/RU и Scheduler/parallel для прототипов, отладки и стабильных Release-сборок — Debug падает сразу через ftl::Trap() и ставит советчик слоёв/пространств имён (SF-LAYER-01..12); Release SF удерживает ошибки мягкой обработкой для стабильности: логи EN/RU, возвраты false, thread-local OOB sink и игнор double-free, программа остаётся живой. Строгий compile-time профиль: cmake -DFTL_SAFETY_COMPILE=ON включает SF_SAFETY_LEVEL_HARD, определяет FTL_SAFETY_COMPILE=1 и запускает два вложенных Debug HARD санитайзер-прохода (memory ASan+UBSan+LSan, threads TSan, по 47 тестов). Включает алгоритмы, экспериментальную криптографию с векторным аудитом на 172304 проверки, нативные системные вызовы, обёртки ОС и математику одинарной точности. Ноль STL/CRT в библиотеке и коде приложений. Инженерное руководство и отчёт о состоянии, а не продуктовая страница.",
    "index.meta.verified": "Проверено: Linux x86-64 usermode",
    "index.meta.crypto": "Криптография: экспериментально, без аудита",
    "index.meta.beta": "Бета v0.5.1-beta",
    "index.eyebrow.features": "Ключевые преимущества",
    "index.sec.features": "Что даёт FTL",
    "index.note.features": "Конкретные инженерные свойства со ссылками на подробные страницы руководства. Без рекламных заявлений.",
    "index.eyebrow.status": "Статус",
    "index.sec.status": "Состояние проекта",
    "index.note.status": "Что уже есть в дереве, что реально исполнялось на проверочном хосте и что остаётся экспериментальным или непроверенным.",
    "index.eyebrow.start": "С чего начать",
    "index.sec.quick": "Быстрый старт",
    "index.note.quick": "Core-быстрый старт с одним include: скопируйте quickstart.cpp с ftl.hpp и линкуйте цель CMake ftl_core (повторяет Examples/QuickStart.cpp; core ftl::vector, ftl::string, ftl::conv, ftl::random, ftl::time::sleep::nano). CMake собирает обе цели — ftl_core (без SF) и ftl (опциональный SF-слой); подключайте ftl_sf.hpp только когда нужны проверки SF, контракты, диагностика, советчик слоёв или Scheduler/parallel. SF Debug = автоматически HARD fail-fast, Release = автоматически MEDIUM мягкая стабильность (Release SF удерживает ошибки и оставляет программу живой); опционально -DSF_SAFETY_LEVEL=LIGHT|MEDIUM|HARD. Строгий compile-time профиль: cmake -S . -B build-safety -DFTL_SAFETY_COMPILE=ON; cmake --build build-safety -j включает SF_SAFETY_LEVEL_HARD, определяет FTL_SAFETY_COMPILE=1 на ftl_core/ftl и запускает ftl_safety_compile (вложенные Debug HARD проходы memory ASan+UBSan+LSan и threads TSan, по 47 тестов).",
    "index.cap.cmake": "Настройка ftl_core + ftl, тестов или двухпроходного профиля FTL_SAFETY_COMPILE",
    "index.cap.program": "Core-быстрый старт (ftl.hpp + ftl_core): ftl::vector, ftl::string, print, conv, random, time",
    "index.eyebrow.arch": "Пространства имён и заголовки",
    "index.sec.arch": "Карта архитектуры",
    "index.note.arch": "Каждая строка ведёт в соответствующий раздел справочника API.",
    "index.eyebrow.numbers": "Один шумный хост",
    "index.sec.numbers": "Последние измеренные числа",
    "index.link.bench": "Все замеры и графики",
    "index.eyebrow.explore": "Разделы руководства",
    "index.sec.explore": "Куда двигаться дальше",
    "index.eyebrow.limits": "Известные границы",
    "index.sec.limits": "Текущие ограничения",
    "index.note.limits": "Прочитайте до того, как считать любой модуль или результат готовым к продакшену.",
    "docs.title": "Документация API",
    "docs.lead": "Справочник по всем публичным семействам модулей обоих релизных путей FTL — core ftl.hpp + ftl_core и опционального SF ftl_sf.hpp + ftl — включая советчик слоёв/пространств имён SF (sf.layers, SF-LAYER-01..12) и профиль FTL_SAFETY_COMPILE с memory+thread проходами: что делает интерфейс, пример использования, оговорки и заметки о производительности или безопасности. Записи сгруппированы по главам, фильтруются и сворачиваются. Примеры проверяются на синтаксис по заголовкам через g++ -std=c++20 -fsyntax-only; о расхождениях сообщайте через страницу «Сообщество».",
    "docs.meta.verified": "Базовая проверка: Linux x86-64 usermode",
    "docs.meta.exp": "Криптография помечена как экспериментальная",
    "docs.searchLabel": "Фильтр",
    "docs.search": "Поиск по API, заголовку, оговорке",
    "docs.chapters": "Главы",
    "docs.expand": "Раскрыть всё",
    "docs.collapse": "Свернуть всё",
    "docs.hint": "Нажмите на заголовок записи, чтобы раскрыть детали. Поиск автоматически раскрывает совпадения.",
    "docs.searchStatus": "Совпадений: {n} из {total} страниц",
    "docs.searchNone": "Нет подходящих страниц",
    "docs.pager.prev": "Предыдущая страница",
    "docs.pager.next": "Следующая страница",
    "docs.chapterLabel": "Глава {num} · {title}",
    "docs.step.what": "Что это и зачем использовать",
    "docs.step.usage": "Как использовать",
    "docs.step.variants": "Варианты, опции и перегрузки",
    "docs.step.ref": "Справочник API, оговорки и производительность",
    "docs.step.next": "Связанные страницы и планы",
    "docs.ref.sig": "Сигнатура",
    "docs.ref.caveats": "Оговорки и подводные камни",
    "docs.ref.perf": "Производительность / безопасность",
    "docs.related.links": "Ссылки проекта",
    "docs.related.chapter": "Страницы этой главы",
    "docs.related.prev": "Назад",
    "docs.related.next": "Далее",
    "docs.label.what": "Что делает",
    "docs.label.example": "Пример",
    "docs.label.caveats": "Осторожно",
    "docs.label.notes": "Производительность / безопасность",
    "docs.count": "Показано {n} из {total} записей",
    "docs.empty": "По текущему фильтру записей нет.",
    "docs.all": "Все главы",
    "docs.crypto.title": "Экспериментальная криптография",
    "docs.crypto.body": "Все разделы криптографии экспериментальны и не проходили независимый аудит для продуктивного использования. Tests/CryptoVectorTest.cpp (172304 проверки), Tests/crypto_reference_check.py и CRYPTO_AUDIT.md документируют векторы и проверки затирания/constant-time; они не заменяют внешний аудит и оценку аппаратных побочных каналов. Не используйте для продуктивного TLS, сертификатов или долгосрочных секретов.",
    "docs.tag.class": "класс",
    "docs.tag.function": "функция",
    "docs.tag.macro": "макрос",
    "docs.tag.header": "заголовок",
    "docs.tag.module": "модуль",
    "docs.tag.config": "конфиг",
    "bench.title": "Измеренные бенчмарки",
    "bench.lead": "Замеры текущего прогона и более ранние диапазоны для памяти, контейнеров, параллельного планирования, highload-сервера-реактора (от 1 до 10K соединений), нативного слоя ftl::nt, криптографии и кадрового кодека. Числа сняты на одном шумном хосте и приводятся как диапазоны или отдельные результаты best-of-N, никогда как гарантии. Если текущий прогон отличается от прежнего диапазона, показаны оба.",
    "bench.meta.noisy": "Шумный хост · best-of-N · ориентир",
    "bench.eyebrow.table": "Сырые данные",
    "bench.sec.table": "Таблицы замеров",
    "bench.note.table": "Сначала значения текущего прогона; в следующем столбце — прежние диапазоны или прошлый прогон. Ускорение выше 1.0× в пользу FTL/SF; для пропускной способности и задержки направление указано отдельно.",
    "bench.notice.tag": "Сначала прочитать",
    "bench.notice.p1": "Хост: AMD Ryzen 9 7845HX (12C/24T), Linux x86-64, GCC 16.2 / Clang 23. Release-сборки с -O3 -DNDEBUG; фреймворковые бенчмарки закреплены на 12 CPU. Best-of-N на шумной машине, поэтому разброс между прогонами ожидаем.",
    "bench.notice.p2": "Текущий framework-прогон: SSO строки на 15 символах, vector push_back и shared_ptr быстрее эталона, тогда как 255-байтная heap-строка и unordered_map медленнее; контейнерные/памятные строки size-режима обновлены в README.md. Криптография в прежних диапазонах или выше, числа highload — последний записанный ReactorBench. Перемеряйте на своём железе, прежде чем опираться на любое число.",
    "bench.eyebrow.chart": "Интерактив",
    "bench.sec.chart": "Сравнение текущего прогона с прежним диапазоном",
    "bench.note.chart": "Выберите группу и строку. Полосы показывают текущий прогон; скобки — прежний диапазон, где он есть. Значения не интерполируются.",
    "bench.tab.containers": "Контейнеры и память",
    "bench.tab.parallel": "Параллельное масштабирование",
    "bench.tab.crypto": "Криптография и сеть",
    "bench.eyebrow.method": "Как читать и воспроизводить",
    "bench.sec.method": "Методика и оговорки",
    "bench.method.p1": "Все числа — ориентировочные замеры с одной машины. Ускорения сравнивают средства FTL/SF с STL или однопоточным циклом из тех же исходников; строки пропускной способности и задержки абсолютные. Текущий прогон и прежний диапазон могут быть получены на разных сборках или при разной нагрузке хоста. Записанные прогоны бенчмарков сделаны до разделения на core/SF на полной SF-сборке; отдельных замеров только core здесь не заявляется.",
    "bench.method.p2": "Параллельные результаты зависят от профиля нагрузки, числа элементов, режима исполнителя и нарезки на чанки. На 100M элементов ускорение лёгкой нагрузки и reduce резко падает к пропускной способности памяти и стоимости слияния. При размере ниже minParallelCount (по умолчанию 256) работа идёт inline, а накладные расходы старта и остановки пула доминируют на малых массивах.",
    "bench.method.p3": "Результаты AES-256-GCM используют программный путь GHASH в измеренном прогоне. Криптография экспериментальна и не проходила аудит. Замер кодирования и декодирования кадра охватывает цикл кадра с payload 256 Б и проверкой контрольной суммы.",
    "bench.method.p4": "Числа нативного слоя получены из Tests/NtBench.cpp на том же одном шумном хосте: измерено, не гарантия. Обход libc в целом не быстрее — сырой gettid ~211 против ~227 нс (~7%), сырой clock_gettime ~266.75 против vDSO ~15.54 нс (~17.16× медленнее), mmap/munmap в пределах шума, а NativeAllocator ~19.5–19.9 нс на малое выделение против 2.59–2.95 нс у ftl::mt::alloc и 4.54–11.49 нс у malloc (крупные блоки медленнее). Используйте ftl::nt для прямого контроля ОС и переносимости, а на горячих путях выделения оставляйте ftl::mt::alloc.",
    "bench.method.p5": "Замеры highload-реактора используют Tests/ReactorBench.cpp: 3 с на кейс, 24 аппаратных потока, all_workers = 8, client_threads = 8, same-process loopback клиент+сервер и нативный io_uring там, где доступен. Пропускная способность C1K 8w включает вклад клиента/loopback; фолбэк poll ограничен 1024 дескрипторами; числа плавают от прогона к прогону на одном шумном хосте (прошлый прогон C10K 8w epoll 755243 / io_uring 747718 RPS, C1K 8w 1002623 RPS) и не являются пределом железа или гарантией.",
    "bench.check.col": "Оговорка",
    "bench.check.why": "Почему это важно",
    "lab.title": "3D-лаборатория масштабирования",
    "lab.lead": "Сдержанное поле колонок-воркеров на WebGL2 с резервным вариантом на Canvas 2D. Потоки, объём работы, профиль нагрузки, режим исполнителя и уровень безопасности управляют картинкой; уровни безопасности относятся к опциональному SF-слою, а core ftl.hpp + ftl_core не несёт накладных расходов SF. Числовые выходы — проекция, откалиброванная по измеренным точкам для 4 воркеров на 10M элементов, а не новые замеры.",
    "lab.meta.backend": "WebGL2 · резерв Canvas 2D",
    "lab.meta.anchor": "Опоры: текущий прогон, 4 воркера, 10M элементов",
    "lab.hint": "Тяните для вращения · колесо для зума",
    "lab.threads": "Рабочие потоки",
    "lab.elements": "Элементы",
    "lab.workload": "Нагрузка",
    "lab.mode": "Режим исполнителя",
    "lab.safety": "Уровень безопасности",
    "lab.work.light": "Лёгкая",
    "lab.work.heavy": "Тяжёлая",
    "lab.work.reduce": "Reduce",
    "lab.mode.static": "Static",
    "lab.mode.dynamic": "Dynamic",
    "lab.mode.guided": "Guided",
    "lab.safety.light": "LIGHT",
    "lab.safety.medium": "MEDIUM",
    "lab.safety.hard": "HARD",
    "lab.reset": "Сбросить вид",
    "lab.note": "Проекция откалибрована по текущему прогону на 4 воркерах и 10M; это не новый бенчмарк. Метаданные безопасности относятся к опциональному SF-слою; core ftl.hpp + ftl_core не имеет накладных расходов SF.",
    "lab.eyebrow.outputs": "Проектируемые выходы",
    "lab.sec.outputs": "Выходы модели для выбранной точки",
    "lab.note.outputs": "Измерены только опоры для 4 воркеров на 10M. Масштаб по потокам, индекс времени и объёмы вычисляются из них.",
    "lab.disc.tag": "Граница модели",
    "lab.disc.p1": "Прогноз ускорения для другого числа потоков идёт по насыщающейся кривой через 1.0× на одном воркере и измеренную опору на 4 воркерах. Модель не учитывает топологию кэшей, троттлинг и шум хоста.",
    "lab.disc.p2": "На 100M элементов измеренные ускорения для лёгкой нагрузки и reduce ниже опоры 10M (см. Бенчмарки). Лаборатория сохраняет опору 10M и выводит измеренные значения насыщения на 100M, когда элементов больше 20M, чтобы проекцию не приняли за замер.",
    "lab.m.speed": "Прогноз ускорения",
    "lab.m.time": "Индекс времени",
    "lab.m.buffer": "Размер буфера",
    "lab.m.meta": "Метаданные аллокатора",
    "lab.m.string": "Размер объекта ftl::string / ftl::sf::String",
    "lab.m.startup": "Старт + стоп 4 воркеров",
    "lab.note.light": "Опциональный SF-слой — LIGHT: базовые проверки (границы, null, переполнение, сбой выделения); базовый путь аллокатора с +0 Б метаданных на выделение. Debug падает сразу через ftl::Trap(); Release пишет двуязычную диагностику EN/RU и мягко удерживает ошибку, программа остаётся живой.",
    "lab.note.medium": "Опциональный SF-слой — MEDIUM: дополнительные проверки Medium (double-free, выравнивание, poisoning, инварианты, числовые проверки NaN/Inf/домен/диапазон/перекрытие); аллокатор остаётся на базовом пути с +0 Б метаданных на выделение; Release пишет EN/RU и мягко удерживает ошибку.",
    "lab.note.hard": "Опциональный SF-слой — HARD: добавляет проверки потоков, гонок, порядка блокировок, конкурентности, канареек, liveness и реестра; каждое выделение SF использует тяжёлый аллокатор с 64 Б HeavyAllocHeader и 32 Б хвостовой канарейкой (+96 Б), плюс реестр живых указателей. Освобождённая память заполняется 0xDD; память реестра дополнительная и не входит в цифру на выделение.",
    "lab.note.saturation": "Элементов больше 20M: измеренные результаты на 100M ниже опоры 10M — лёгкая нагрузка 1.04–1.07× (Static/Dynamic/Guided), reduce 1.07×. Проекция выше не моделирует это насыщение.",
    "lab.note.saturationOff": "Активна опора на 10M элементов. Поднимите число элементов выше 20M, чтобы увидеть измеренную оговорку о насыщении на 100M.",
    "road.title": "Планы и дорожная карта",
    "road.lead": "Строгое разделение: что уже есть в дереве сегодня, что проверяется или усиливается дальше и что только планируется. Планы — направление, а не обязательства; дат и обещаний сроков здесь нет.",
    "road.meta.now": "Linux x86-64 usermode проверен сейчас",
    "road.meta.warn": "Планы — это не код",
    "road.eyebrow.avail": "Текущее состояние",
    "road.sec.avail": "Что уже доступно в дереве",
    "road.note.avail": "Модули существуют как заголовки и исходники; статус отражает то, что реально компилировалось и исполнялось на проверочном хосте, а не то, что просто написано.",
    "road.legend.avail": "В дереве и проверено на Linux x86-64 usermode",
    "road.legend.prog": "В дереве, проверка или усиление продолжаются",
    "road.legend.plan": "Только направление проектирования — реализации нет",
    "road.eyebrow.prog": "Следующая работа",
    "road.sec.prog": "В работе и на проверке",
    "road.note.prog": "Конкретные задачи, вытекающие из текущих ограничений. Порядок может меняться из-за воспроизводимых сбоев и запросов сообщества.",
    "road.eyebrow.planned": "Направление",
    "road.sec.planned": "Планируемая работа",
    "road.note.planned": "Архитектурные направления, которые сегодня не реализованы как готовые подсистемы. В каждой карточке указано, что есть как первый шаг и чего пока нет.",
    "road.warn.tag": "Без сроков",
    "road.warn.body": "Ничто в этом разделе не является обещанием релиза. Возможности попадают в дерево только вместе с тестами, путями ошибок и документацией; до этого считайте их отсутствующими.",
    "road.eyebrow.only": "Явные границы",
    "road.sec.only": "Только в планах",
    "road.note.only": "Две темы, о которых спрашивают чаще всего. Они вынесены отдельно, чтобы планы не приняли за доступное ПО.",
    "road.eyebrow.community": "Приоритеты",
    "road.sec.community": "Тестирование и запросы сообщества",
    "road.cta.title": "Сначала воспроизведение, потом требования",
    "road.cta.body": "Порядок планов определяют воспроизводимые баг-репорты, находки санитайзеров, повторные замеры бенчмарков и конкретная критика API. Присылайте падающие случаи и измеренные числа напрямую @kaban2402 в Telegram; чек-лист — на странице сообщества.",
    "road.cta.btn": "Открыть руководство по тестированию",
    "community.title": "Протестируй, затем оспаривай утверждения",
    "community.lead": "FTL — бета (v0.5.1-beta); криптография экспериментальна. Сайт публикует то, что измерено, и то, что ещё не проверено; быстрее всего проект улучшают воспроизводимый сбой, отчёт санитайзера или повторный замер бенчмарка. Используйте чек-лист ниже и присылайте доказательства напрямую @kaban2402 в Telegram.",
    "community.meta.alpha": "Бета v0.5.1-beta · API может меняться",
    "community.meta.crypto": "Криптография без аудита",
    "community.meta.repro": "Сначала воспроизведение",
    "community.eyebrow.steps": "Практика",
    "community.sec.steps": "Чек-лист тестирования",
    "community.note.steps": "Выполните столько, сколько позволяет машина. Если шаг падает, остановитесь на нём и сообщите точный шаг, команду и вывод.",
    "community.eyebrow.report": "Обратная связь",
    "community.sec.report": "Баг-репорты, разносы и споры о бенчмарках",
    "community.note.report": "Отчёты принимаются в любом тоне, если в них достаточно деталей, чтобы воспроизвести результат или разногласие.",
    "community.eyebrow.telegram": "Telegram",
    "community.telegram.title": "Баги и отчёты в личку Telegram",
    "community.telegram.body": "Нашли баг, находку санитайзера, спорный бенчмарк или ошибку в доках? Напишите в личные сообщения @kaban2402 в Telegram: приложите команду, полный вывод, компилятор/ОС/хост и данные о санитайзерах. Канал или групповой чат не нужны.",
    "community.telegram.btn": "Написать @kaban2402",
    "community.telegram.note": "Только личные сообщения: укажите падающую команду, полный вывод, компилятор/ОС/хост и были ли включены санитайзеры.",
    "tg.notConfigured": "Контакт Telegram недоступен в этой сборке",
    "tg.notConfiguredShort": "Telegram недоступен",
    "tg.placeholder": "@kaban2402",
    "community.report.col": "Тип отчёта",
    "community.report.must": "Что обязательно указать",
    "community.report.note": "Ожидаемое и фактическое поведение, точная команда и полный текст ошибки лучше пересказа. Никогда не вставляйте продуктивные секреты и приватные ключи.",
    "community.eyebrow.status": "Честные метки",
    "community.sec.status": "Статус беты и экспериментов",
    "community.alpha.tag": "Бета v0.5.1-beta",
    "community.alpha.p1": "FTL — бета (v0.5.1-beta): два релизных пути — core ftl.hpp + ftl_core без накладных расходов SF и опциональный SF-слой ftl_sf.hpp + ftl как страховка для прототипов, отладки и стабильных Release-сборок, где Release SF удерживает ошибки мягкой обработкой для стабильности — плюс Debug-советчик слоёв/пространств имён SF и двухпроходный профиль FTL_SAFETY_COMPILE. Публичные API могут меняться без слоёв совместимости, пока модули parallel, math, highload/reactor, codec, OS и прототипные API стабилизируются. Функциональный стиль и поверхность не заморожены.",
    "community.alpha.p2": "У экспериментальной криптографии есть проверки векторов RFC/NIST и CRYPTO_AUDIT.md, но нет независимого внешнего аудита и доказательства аппаратных побочных каналов. Её нельзя использовать для продуктивного TLS, проверки сертификатов или долгосрочного хранения секретов.",
    "community.eyebrow.claims": "След аудита",
    "community.sec.claims": "Утверждения для проверки",
    "community.note.claims": "Каждое публичное утверждение на сайте должно быть опровержимым. Если утверждение не подтверждается на вашей машине — это баг в утверждении или в коде, сообщите о нём.",
    "docs.learnTitle": "Впервые в FTL?",
    "docs.learnBody": "Начните с трёхуровневого учебника: Beginner, Intermediate и Advanced internals, двуязычно EN/RU.",
    "docs.learnBtn": "Открыть учебник",
    "learn.title": "Учебник FTL в трёх уровнях",
    "learn.lead": "Пошаговый двуязычный путь от первого include до внутренностей реактора. Начните с базовых ООП-примитивов, перейдите к настройкам и тюнингу, затем загляните внутрь кадров, очередей, SIMD-диспетчера и генераторов случайных чисел.",
    "learn.meta.levels": "3 уровня · 21 глава",
    "learn.meta.style": "Примеры на core ftl.hpp + ftl_core",
    "learn.meta.caveat": "Бета-API · проверено на Linux x86-64",
    "learn.tabsLabel": "Уровни обучения",
    "learn.tocLabel": "Главы",
    "learn.stepsLabel": "Путь по уровням",
    "learn.progress": "Глава {n} из {total}",
    "learn.progressLevel": "{label} · глава {n} из {total}",
    "learn.prev": "Предыдущий уровень",
    "learn.next": "Следующий уровень",
    "learn.callout.tip": "Совет",
    "learn.callout.why": "Почему",
    "learn.callout.warn": "Осторожно",
    "learn.callout.info": "Заметка",
    "learn.sideNote": "Переключайте вкладки клавишами ← и →. Выбранный уровень запоминается локально и доступен по ссылкам #beginner, #intermediate и #advanced.",
    "learn.w.random.title": "Живая демонстрация: random<T>",
    "learn.w.random.btn": "Бросить ещё",
    "learn.w.random.roll": "Бросок в браузере",
    "learn.w.random.note": "Иллюстративные значения в браузере. В C++ те же вызовы используют xoshiro256** и токены CSPRNG ОС; seed 42 делает gen() воспроизводимым.",
    "learn.w.random.snippet": "Эквивалент на C++",
    "learn.w.server.title": "Живой конструктор: server.set",
    "learn.w.server.note": "Меняйте поля — сгенерированный фрагмент C++ обновляется сразу.",
    "learn.w.server.port": "Порт",
    "learn.w.server.workers": "Воркеры",
    "learn.w.server.backlog": "Backlog",
    "learn.w.server.maxConn": "Макс. соединений",
    "learn.w.server.idle": "Таймаут простоя, мс",
    "learn.w.server.frame": "Кадровый кодек",
    "learn.w.server.maxPayload": "Макс. payload кадра",
    "learn.w.server.nodelay": "TCP no delay",
    "learn.w.server.reuse": "Reuse port",
    "learn.w.server.reset": "Сбросить",
    "learn.w.server.snippet": "Сгенерированный C++",
    "learn.w.pool.title": "Живая демонстрация: задачи ThreadPool",
    "learn.w.pool.btn": "Запустить 8 задач",
    "learn.w.pool.workers": "Воркер {n}",
    "learn.w.pool.idle": "свободен",
    "learn.w.pool.running": "работает",
    "learn.w.pool.done": "готово",
    "learn.w.pool.progress": "Задач выполнено: {done} / {total}",
    "learn.w.pool.sum": "Сумма parallelReduce: {sum}",
    "learn.w.pool.note": "Браузерная анимация 8 задач на 4 воркерах. В C++ замыкания отправляются в ftl::mt::ThreadPool и ожидаются через waitIdle().",
    "learn.w.pool.snippet": "Эквивалент на C++"
  }
};

const INDEX_DATA = {
  status: [
    [B("Language and core", "Язык и ядро"), T("ok", B("C++20 · -fno-exceptions -fno-rtti · no virtual/RTTI · library/app STL/CRT-free (Bridge opt-in)", "C++20 · -fno-exceptions -fno-rtti · без virtual/RTTI · библиотека/приложения без STL/CRT (Bridge опционален)")), B("Header-first: hot paths live inline in headers; freestanding option under FTL_ALLOC_FREESTANDING; library, Examples and site/server.cpp use no STL or CRT formatting headers. Repository references: README.md, FOR_LLM.md, CRYPTO_AUDIT.md.", "Header-first: горячие пути inline в заголовках; freestanding-режим через FTL_ALLOC_FREESTANDING; библиотека, Examples и site/server.cpp не используют STL и CRT-заголовки форматирования. Ссылки репозитория: README.md, FOR_LLM.md, CRYPTO_AUDIT.md.")],
    [B("Beta release status", "Статус бета-релиза"), T("ok", B("v0.5.1-beta · FTL — Freestanding Template Library", "v0.5.1-beta · FTL — Freestanding Template Library")), B("Beta v0.5.1-beta: two release paths — core ftl.hpp + ftl_core with pure ftl:: containers (lowercase-first vector/string/deque/list/hashMap) and zero SF overhead; optional ftl_sf.hpp + ftl SF layer for prototypes, debugging and stable Release builds. Examples/QuickStart.cpp is core-only; highload reactor and crypto vector audit are in tree with honest limitations.", "Бета v0.5.1-beta: два релизных пути — core ftl.hpp + ftl_core с чистыми ftl:: контейнерами (vector/string/deque/list/hashMap, первая часть имени в нижнем регистре) и без накладных расходов SF; опциональный SF-слой ftl_sf.hpp + ftl для прототипов, отладки и стабильных Release-сборок. Examples/QuickStart.cpp использует только core; highload-реактор и векторный аудит криптографии есть в дереве с честными ограничениями.")],
    [B("Two release paths", "Два релизных пути"), T("ok", B("Core: ftl.hpp + ftl_core · SF: ftl_sf.hpp + ftl (optional)", "Core: ftl.hpp + ftl_core · SF: ftl_sf.hpp + ftl (опционально)")), B("Core path: pure ftl:: support/containers/network/crypto/random/convert/time/math/os, no SF headers, checks, contracts or logs; CMake target ftl_core without SF sources/defines; Tests/audit_core_no_sf.sh checks zero forbidden SF headers and zero SF symbols; CoreContainersTest, CoreNetworkTest, CoreCryptoTest cover it. SF path: optional crutch with LIGHT/MEDIUM/HARD checks, bilingual EN/RU diagnostics, contracts, Scheduler/parallel and checked containers; Debug fails fast with ftl::Trap(), stable Release soft-contains (logs, false, thread-local OOB sink, double-free ignored) and keeps the program alive. Site server uses core ftl::net::HighloadServer (zero SF checks).", "Core-путь: чистый ftl:: support/контейнеры/сеть/крипта/random/convert/time/math/os, без SF-заголовков, проверок, контрактов и логов; цель CMake ftl_core без SF-исходников/define; Tests/audit_core_no_sf.sh проверяет ноль запрещённых SF-заголовков и ноль SF-символов; CoreContainersTest, CoreNetworkTest, CoreCryptoTest покрывают его. SF-путь: опциональная страховка с проверками LIGHT/MEDIUM/HARD, двуязычной диагностикой EN/RU, контрактами, Scheduler/parallel и проверяемыми контейнерами; Debug падает сразу через ftl::Trap(), стабильный Release мягко удерживает ошибку (логи, false, thread-local OOB sink, игнор double-free) и оставляет программу живой. Сервер сайта использует core ftl::net::HighloadServer (без проверок SF).")],
    [B("STL/CRT-free support", "Поддержка без STL/CRT"), T("ok", B("Zero STL/C++ standard headers outside Tests and opt-in Bridge/StlBridge.hpp", "Ноль STL и стандартных заголовков C++ вне Tests и опционального Bridge/StlBridge.hpp")), B("traits/utility/limits/placement/atomic/source_location/concepts/cstr/fmt/sys headers replace STL outside Tests; Tests/NoStlTest.cpp and Tests/audit_no_stl.sh freestanding check reports zero undefined libc symbols. OS ABI calls (POSIX sockets/pthread/fork/exec/poll/ioctl/stat/mmap, guarded Win32/macOS) remain.", "Заголовки traits/utility/limits/placement/atomic/source_location/concepts/cstr/fmt/sys заменяют STL вне Tests; Tests/NoStlTest.cpp и freestanding-проверка Tests/audit_no_stl.sh сообщают ноль неопределённых символов libc. Вызовы ABI ОС (POSIX sockets/pthread/fork/exec/poll/ioctl/stat/mmap, закрытые guards Win32/macOS) остаются.")],
    [B("Prototype helpers and umbrella", "Помощники прототипов и зонтик"), T("ok", B("ftl.hpp (core) · ftl_sf.hpp (optional SF) · random.hpp · convert.hpp · time.hpp · Examples/QuickStart.cpp", "ftl.hpp (core) · ftl_sf.hpp (опциональный SF) · random.hpp · convert.hpp · time.hpp · Examples/QuickStart.cpp")), B("Core-only ftl.hpp + ftl_core quickstart for Python-like flow: ftl::vector, ftl::string, ftl::print/input, ftl::conv returning ftl::string, ftl::random<T> gen/real/chance/token (xoshiro256** + OS CSPRNG), ftl::time::sleep::nano(100) and pure/hybrid sleeps; all core utils return ftl::string and pull no SF headers. Add ftl_sf.hpp + ftl only when SF safety/stability is wanted.", "Core-быстрый старт только на ftl.hpp + ftl_core для питоновского потока: ftl::vector, ftl::string, ftl::print/input, ftl::conv с возвратом ftl::string, ftl::random<T> gen/real/chance/token (xoshiro256** + токены CSPRNG ОС), ftl::time::sleep::nano(100) и pure/hybrid-сон; все core-утилиты возвращают ftl::string и не тянут SF-заголовки. Подключайте ftl_sf.hpp + ftl только когда нужна безопасность/стабильность SF.")],
    [B("Projects and stress report", "Проекты и стресс-отчёт"), T("ok", B("In tree · Calculator 48 checks · Battleship STL baseline · STRESS_REPORT.md", "В дереве · Calculator 48 проверок · STL-база Battleship · STRESS_REPORT.md")), B("Core-only console examples: Examples/Calculator.cpp (CMake calculator → ftl_core, expression lexer/parser/eval, column errors, REPL/history, TTY ASCII panel, --smoke 48 checks, --eval, --bench N, ~499 ns/op GCC Release) and Examples/Battleship.cpp (CMake battleship → ftl_core, 10x10, fleet 5/4/3/3/2, rotation, hunt-target AI, --smoke/--bench N); zero std/CRT, strict GCC/Clang, ASan clean. Tests/BattleshipStl.cpp (battleship_stl) is the same headless STL baseline: 5×100k games FTL 2484 ns/game (20.1 ns/shot) vs STL 4435 ns/game (35.9 ns/shot) ≈1.79× mostly RNG; hot-loop alloc 0 both. STRESS_REPORT.md compares FTL core/SF tiers vs STL/hardened STL with safety probes, honest caveats and uncompiled/unmeasured Rust source (rustc/cargo absent).", "Core-консольные примеры: Examples/Calculator.cpp (CMake calculator → ftl_core, лексер/парсер/вычислитель выражений, ошибки с колонкой, REPL/история, TTY ASCII-панель, --smoke 48 проверок, --eval, --bench N, ~499 нс/оп GCC Release) и Examples/Battleship.cpp (CMake battleship → ftl_core, 10x10, флот 5/4/3/3/2, поворот, hunt-target AI, --smoke/--bench N); ноль std/CRT, строгие GCC/Clang, ASan чистый. Tests/BattleshipStl.cpp (battleship_stl) — та же headless STL-база: 5×100k игр FTL 2484 нс/игру (20.1 нс/выстрел) против STL 4435 нс/игру (35.9 нс/выстрел) ≈1.79× в основном RNG; hot-loop аллокаций 0 в обоих. STRESS_REPORT.md сравнивает FTL core/SF-уровни против STL/усиленного STL с safety-пробами, честными оговорками и некомпилированным/неизмеренным Rust-исходником (rustc/cargo отсутствуют).")],
    [B("Verified target", "Проверенная цель"), T("ok", B("Linux x86-64 usermode · GCC 16.2 / Clang 23", "Linux x86-64 usermode · GCC 16.2 / Clang 23")), B("Tests and benchmarks were executed on this host. Windows, macOS, Emscripten and lwIP branches are written but not executed in CI here.", "Тесты и бенчмарки исполнялись на этом хосте. Ветки Windows, macOS, Emscripten и lwIP написаны, но в CI здесь не исполнялись.")],
    [B("SF safety framework and contracts", "Слой безопасности SF и контракты"), T("ok", B("Optional crutch · LIGHT / MEDIUM / HARD · stable Release soft containment", "Опциональный костыль · LIGHT / MEDIUM / HARD · мягкое удержание в Release")), B("SF is optional, not the release core: core ftl.hpp + ftl_core carries zero SF checks/contracts/logs. For the SF layer (ftl_sf.hpp + ftl), SF_SAFETY_LEVEL uses named SF_SAFETY_LEVEL_LIGHT/MEDIUM/HARD macros (default MEDIUM); CMake AUTO emits HARD for Debug fail-fast with bilingual diagnostics + ftl::Trap() and MEDIUM for Release soft containment stability with bilingual EN/RU logs never compiled out, bool false, thread-local OOB sink and double-free ignored while the program stays alive. Contract engine emits file:line:col: error: [FTL-CONT-XX] EN/RU ... | FIX, tested in SafetyTest.cpp and SoftContainTest.cpp. LIGHT/MEDIUM +0 B metadata; HARD +96 B (64 B header + 32 B guard) + live registry.", "SF опционален и не является релизным ядром: core ftl.hpp + ftl_core не несёт проверок/контрактов/логов SF. Для SF-слоя (ftl_sf.hpp + ftl) SF_SAFETY_LEVEL использует именованные макросы SF_SAFETY_LEVEL_LIGHT/MEDIUM/HARD (по умолчанию MEDIUM); CMake AUTO передаёт HARD для Debug fail-fast с двуязычной диагностикой + ftl::Trap() и MEDIUM для Release с мягким удержанием ошибок, двуязычными логами EN/RU, которые никогда не вырезаются, bool false, thread-local OOB sink и игнором double-free, пока программа остаётся живой. Движок контрактов печатает file:line:col: error: [FTL-CONT-XX] EN/RU ... | FIX, проверяется в SafetyTest.cpp и SoftContainTest.cpp. LIGHT/MEDIUM +0 Б метаданных; HARD +96 Б (64 Б заголовок + 32 Б канарейка) + реестр живых указателей.")],
    [B("SF layer/namespace advisor", "Советчик слоёв/пространств имён SF"), T("ok", B("Debug SF · 12 module categories · SF-LAYER-01..12", "Debug SF · 12 категорий модулей · SF-LAYER-01..12")), B("Debug SF plain core and checked SF containers track the owning thread and emit one-time bilingual warnings naming the exact namespace/type: core ftl::vector and checked ftl::sf::vector are not synchronized; use ftl::sf::mt::vector<T>, ftl::sf::Locked<T> (alias ftl::sf::mt::Locked<T>) or external synchronization. Covers core and SF Vector/Deque/List/HashMap/Optional; 16-byte String and pointer control blocks are not auto-guarded; mt::Vector/mt::HashMap/Locked bypass the guard; Release has no guard and no hint. AdviceFor(Module) covers all 12 categories (containers, strings, pointers, parallel, network, packet codec ftl::nw, crypto, OS/native, math SIMD, allocator, filesystem, core safety); Explain(\"layers\")/Explain(\"namespaces\") prints the table.", "Debug SF обычные core- и проверяемые SF-контейнеры отслеживают поток-владелец и печатают одноразовые двуязычные предупреждения с точным namespace/типом: core ftl::vector и проверяемый ftl::sf::vector не синхронизированы; используй ftl::sf::mt::vector<T>, ftl::sf::Locked<T> (псевдоним ftl::sf::mt::Locked<T>) или внешнюю синхронизацию. Покрыты core и SF Vector/Deque/List/HashMap/Optional; 16-байтная String и контрольные блоки указателей не охраняются автоматически; mt::Vector/mt::HashMap/Locked обходят сторож; в Release нет сторожа и подсказок. AdviceFor(Module) покрывает все 12 категорий (containers, strings, pointers, parallel, network, packet codec ftl::nw, crypto, OS/native, math SIMD, allocator, filesystem, core safety); Explain(\"layers\")/Explain(\"namespaces\") печатает таблицу.")],
    [B("FTL_SAFETY_COMPILE safety profile", "Профиль безопасности FTL_SAFETY_COMPILE"), T("ok", B("Debug HARD · memory + thread passes · 47 tests each", "Debug HARD · memory + thread проходы · по 47 тестов")), B("cmake -S . -B build -DFTL_SAFETY_COMPILE=ON forces SF_SAFETY_LEVEL_HARD even when AUTO, defines FTL_SAFETY_COMPILE=1 on ftl_core/ftl (config.hpp rejects non-HARD levels), and adds ftl_safety_compile in ALL: Tools/SafetyCompile.cmake runs two nested Debug HARD builds with ctest — memory pass ASan+UBSan+LSan (-fsanitize=address,undefined -fno-sanitize-recover=all, ASAN_OPTIONS detect_leaks=1:abort_on_error=1, UBSAN_OPTIONS halt_on_error=1:print_stacktrace=1) and thread pass TSan (-fsanitize=thread, TSAN_OPTIONS halt_on_error=1:second_deadlock_stack=1), 47 tests per pass. Compile-time warnings-as-errors/HARD/layer checks plus Debug SF contracts/advisor catch the rest; core release ftl_core stays zero-SF.", "cmake -S . -B build -DFTL_SAFETY_COMPILE=ON принудительно включает SF_SAFETY_LEVEL_HARD даже при AUTO, определяет FTL_SAFETY_COMPILE=1 на ftl_core/ftl (config.hpp отклоняет не-HARD уровни) и добавляет ftl_safety_compile в ALL: Tools/SafetyCompile.cmake запускает две вложенные Debug HARD сборки с ctest — memory-проход ASan+UBSan+LSan (-fsanitize=address,undefined -fno-sanitize-recover=all, ASAN_OPTIONS detect_leaks=1:abort_on_error=1, UBSAN_OPTIONS halt_on_error=1:print_stacktrace=1) и thread-проход TSan (-fsanitize=thread, TSAN_OPTIONS halt_on_error=1:second_deadlock_stack=1), по 47 тестов на проход. Compile-time предупреждения-как-ошибки/HARD/проверки слоёв плюс Debug SF контракты/советчик ловят остальное; core-релиз ftl_core остаётся zero-SF.")],
    [B("Containers and memory", "Контейнеры и память"), T("ok", B("Core ftl::vector/string/deque/list/hashMap + optional SF checked containers and pointers", "Core ftl::vector/string/deque/list/hashMap + опциональные проверяемые контейнеры и указатели SF")), B("Core release containers live in core/ with lowercase-first names: ftl::vector, ftl::string (16 B, 15-char SSO), ftl::deque, ftl::list, ftl::hashMap, ftl::optional, ftl::array, ftl::span, ftl::ringBuffer; no SF checks/contracts. Optional SF checked aliases use lowerCamel ftl::sf::vector/string/deque/list/hashMap/optional/array/span/ringBuffer/uniquePtr/sharedPtr/weakPtr plus mt::vector/string/hashMap; legacy Pascal names remain. ftl::sf::mt::String is 32 B alignas(32). Containers return bool/nullptr instead of throwing.", "Core-контейнеры релиза лежат в core/ с именами, где первая часть в нижнем регистре: ftl::vector, ftl::string (16 Б, SSO на 15 символов), ftl::deque, ftl::list, ftl::hashMap, ftl::optional, ftl::array, ftl::span, ftl::ringBuffer; без проверок/контрактов SF. Опциональные проверяемые псевдонимы SF — lowerCamel ftl::sf::vector/string/deque/list/hashMap/optional/array/span/ringBuffer/uniquePtr/sharedPtr/weakPtr плюс mt::vector/string/hashMap; старые Pascal-имена сохранены. ftl::sf::mt::String — 32 Б alignas(32). Контейнеры возвращают bool/nullptr вместо исключений.")],
    [B("Parallel and algorithms", "Параллелизм и алгоритмы"), T("ok", B("Scheduler + ftl::mt parallel layer + header algorithms", "Планировщик + параллельный слой ftl::mt + заголовочные алгоритмы")), B("Border in tree and covered by tests; API validation continues. Static/Dynamic/Guided chunking, reduce, transform, TaskGroup, Pipeline, ThreadLocal, pointer+count algorithms, vectorize macros.", "В дереве и покрыто тестами; проверка API продолжается. Чанки Static/Dynamic/Guided, reduce, transform, TaskGroup, Pipeline, ThreadLocal, алгоритмы по указателю и длине, макросы векторизации.")],
    [B("Network, reactor and codec", "Сеть, реактор и кодек"), T("ok", B("Core ftl::net in core/network.hpp + core/reactor.hpp · SF ftl::sf::net compatibility · ftl::nw codec experimental", "Core ftl::net в core/network.hpp + core/reactor.hpp · совместимость ftl::sf::net · кодек ftl::nw экспериментален")), B("POSIX loopback tests cover core ftl::net sockets/frames/BufferPool/FrameDecoder/Reactor/HighloadServer and SF ftl::sf::net checked layer. Current run C10K 8w epoll 734521 RPS / io_uring 726902 RPS (auto-best 722668), p99 17.1–17.4 µs in same-process loopback benchmark (one noisy host, run-to-run variance, not a guarantee; previous run 755243/747718). Site server uses core ftl::net::HighloadServer (zero SF); recorded benchmark numbers predate the two-path split and came from the full SF build. ftl::nw adds ChaCha20-Poly1305 + HKDF subkeys + 64-bit replay window; not TLS.", "Loopback-тесты POSIX покрывают core ftl::net сокеты/кадры/BufferPool/FrameDecoder/Reactor/HighloadServer и проверяемый слой ftl::sf::net. Текущий прогон C10K 8w epoll 734521 RPS / io_uring 726902 RPS (авто-best 722668), p99 17.1–17.4 µs в same-process loopback-бенчмарке (один шумный хост, разброс между прогонами, не гарантия; прошлый прогон 755243/747718). Сервер сайта использует core ftl::net::HighloadServer (без SF); записанные числа бенчмарков сделаны до разделения на два пути и сняты на полной SF-сборке. ftl::nw добавляет ChaCha20-Poly1305 + подключи HKDF + 64-битное окно replay; не TLS.")],
    [B("Crypto", "Криптография"), T("prog", B("Experimental · core ftl::crypto facade · CryptoVectorTest 172304 checks · unaudited", "Экспериментально · фасад ftl::crypto · CryptoVectorTest 172304 проверки · без аудита")), B("Public core facade ftl::crypto::* is declared in core/crypto.hpp and aliases all public crypto; SF ftl::sf::* compatibility remains. Tests/CryptoVectorTest.cpp, Tests/crypto_reference_check.py and CRYPTO_AUDIT.md document RFC/NIST vectors, constant-time/wipe checks and limits; still no independent external audit, hardware side-channel proof or AES-NI register wipe guarantee. Not for production TLS or secrets.", "Публичный core-фасад ftl::crypto::* объявлен в core/crypto.hpp и псевдонимизирует всю публичную криптографию; совместимость ftl::sf::* сохранена. Tests/CryptoVectorTest.cpp, Tests/crypto_reference_check.py и CRYPTO_AUDIT.md документируют векторы RFC/NIST, constant-time/затирание и ограничения; независимого внешнего аудита, доказательства аппаратных побочных каналов и гарантии затирания регистров AES-NI всё ещё нет. Не для продуктивного TLS или секретов.")],
    [B("OS, native layer and I/O", "ОС, нативный слой и ввод-вывод"), T("ok", B("ftl::os POSIX verified · ftl::nt raw syscalls + guarded posix/win32 · console, filesystem, mmap", "ftl::os POSIX проверен · ftl::nt сырые системные вызовы + закрытые posix/win32 · консоль, ФС, mmap")), B("System, environment, process, dynamic library, pipe, terminal, virtual memory; ftl::nt exposes linux_sys raw wrappers, guarded posix/win32 backends and portable Mapping/Futex/Mutex/ConditionVariable/ClockId/random/NativeAllocator; bypassing libc is not generally faster (one noisy host, measured, not a guarantee), so keep ftl::mt::alloc on hot allocation paths. Fixed-buffer OsString/PathString; Windows/Emscripten branches guarded but unverified.", "Система, окружение, процессы, динамическая загрузка, каналы, терминал, виртуальная память; ftl::nt даёт сырые обёртки linux_sys, закрытые guards бэкенды posix/win32 и переносимые Mapping/Futex/Mutex/ConditionVariable/ClockId/random/NativeAllocator; обход libc в целом не быстрее (один шумный хост, измерено, не гарантия), поэтому на горячих путях выделения оставляйте ftl::mt::alloc. Строки фиксированного буфера OsString/PathString; ветки Windows/Emscripten закрыты guards, но не проверены.")],
    [B("Math", "Математика"), T("prog", B("In tree · ftl::ma SF-free core path · validation continues", "В дереве · ftl::ma SF-free core-путь · проверка продолжается")), B("core, geo, simd (explicit scalar/avx2 + runtime Simd), phys, render, noise, interp, rng. ftl::ma is SF-free in the core path; AVX2 is 256-bit maximum with mandatory scalar tails.", "core, geo, simd (явные scalar/avx2 + runtime Simd), phys, render, noise, interp, rng. ftl::ma не зависит от SF в core-пути; AVX2 не шире 256 бит с обязательными скалярными хвостами.")],
    [B("Entry and freestanding", "Точки входа и freestanding"), T("prog", B("Macros in tree · kernel/RTOS paths unverified in host CI", "Макросы в дереве · пути ядра/RTOS не проверены в CI хоста")), B("FTL_DEFINE_MAIN, FTL_ENTRY_FREESTANDING, FTL_ENTRY_KERNEL_MODULE, FTL_ENTRY_RTOS; Examples/kernel contains an out-of-tree module demo.", "FTL_DEFINE_MAIN, FTL_ENTRY_FREESTANDING, FTL_ENTRY_KERNEL_MODULE, FTL_ENTRY_RTOS; в Examples/kernel есть пример внешнего модуля ядра.")],
    [B("Graphics and game engine", "Графика и игровой движок"), T("plan", B("Only in plans / experiments", "Только в планах / эксперименты")), B("No graphics framework and no game engine exist in the tree. math/render.hpp holds BRDF/tonemap/SH helpers only; Examples/MiniGame.cpp is a small local demo experiment.", "Графического фреймворка и игрового движка в дереве нет. math/render.hpp содержит только помощники BRDF/tonemap/SH; Examples/MiniGame.cpp — небольшой локальный демо-эксперимент.")]
  ],
  arch: [
    [B("Base, memory, allocator", "База, память, аллокатор"), "ftl", "types.hpp, bit.hpp, memory.hpp, allocator.hpp", B("Fixed-width types, bit and memory helpers, single-thread Heap, PlatformHooks and error hooks.", "Типы фиксированной ширины, побитовые и memory-помощники, однопоточный Heap, PlatformHooks и хуки ошибок."), "base"],
    [B("STL-free support headers", "Опорные заголовки без STL"), "ftl", "traits.hpp, utility.hpp, limits.hpp, placement.hpp, atomic.hpp, source_location.hpp, concepts.hpp, cstr.hpp, fmt.hpp, sys.hpp", B("Self-contained replacements for STL/C++ standard headers outside Tests and opt-in Bridge/StlBridge.hpp; freestanding audit reports zero undefined libc symbols; OS ABI calls remain in platform layers.", "Самодостаточные замены STL/стандартных заголовков C++ вне Tests и опционального Bridge/StlBridge.hpp; freestanding-аудит сообщает ноль неопределённых символов libc; вызовы ABI ОС остаются в платформенном слое."), "support"],
    [B("Umbrella and prototype helpers", "Зонтик и помощники прототипов"), "ftl · ftl::random<T> · ftl::conv · ftl::time", "ftl.hpp (core), ftl_sf.hpp (optional SF), random.hpp, convert.hpp, time.hpp", B("Core-only ftl.hpp + ftl_core umbrella and Examples/QuickStart.cpp; lowercase core containers; ftl::random<T> gen/real/chance/token (xoshiro256** + OS CSPRNG tokens) and low-level ftl::rng; conv::ToString/TryParse/hex returning ftl::string; sleep::nano(100)/pure/hybrid monotonic time; no SF headers in core utils.", "Core-зонтик ftl.hpp + ftl_core и Examples/QuickStart.cpp; core-контейнеры с именем в нижнем регистре; ftl::random<T> gen/real/chance/token (xoshiro256** + токены CSPRNG ОС) и низкоуровневый ftl::rng; conv::ToString/TryParse/hex с возвратом ftl::string; sleep::nano(100)/pure/hybrid и монотонное время; без SF-заголовков в core-утилитах."), "ftl"],
    [B("Core release path", "Core-релизный путь"), "ftl", "ftl.hpp, core/containers.hpp, core/network.hpp, core/reactor.hpp, core/crypto.hpp, CMake ftl_core", B("Pure ftl:: release path with zero SF checks/contracts/logs and no SF sources or compile definitions; audited by Tests/audit_core_no_sf.sh; CoreContainersTest, CoreNetworkTest and CoreCryptoTest cover containers, network/reactor and crypto.", "Чистый релизный путь ftl:: без проверок/контрактов/логов SF и без SF-исходников/define; проверяется Tests/audit_core_no_sf.sh; CoreContainersTest, CoreNetworkTest и CoreCryptoTest покрывают контейнеры, сеть/реактор и криптографию."), "core_release"],
    [B("Thread primitives and MT allocator", "Примитивы потоков и MT-аллокатор"), "ftl::mt", "mt.hpp, allocator.cpp", B("Atomics, mutexes, condition variable, semaphore, latch, barrier, OnceFlag, Thread; synchronized allocator with per-thread caches.", "Атомики, мьютексы, condition variable, семафор, latch, barrier, OnceFlag, Thread; синхронизированный аллокатор с кэшами на поток."), "base"],
    [B("SF safety framework (optional crutch)", "Слой безопасности SF (опциональный костыль)"), "ftl::sf", "ftl_sf.hpp + config.hpp, checks.hpp, contract.hpp, diagnostics.hpp, alloc.hpp, ptr.hpp, clock.hpp, scheduler.hpp, parallel.hpp", B("Optional safety/stability crutch separate from ftl_core: named LIGHT/MEDIUM/HARD tiers, bilingual EN/RU diagnostics and contract engine; Debug fail-fast trap, Release soft containment keeps the program alive; checked allocation, smart pointers, calibrated clock, Scheduler/parallel. Legacy Pascal names and lowercase aliases remain.", "Опциональная страховка/стабильность отдельно от ftl_core: именованные уровни LIGHT/MEDIUM/HARD, двуязычная диагностика EN/RU и движок контрактов; Debug fail-fast trap, Release мягко удерживает ошибку и оставляет программу живой; проверяемое выделение, умные указатели, калиброванные часы, Scheduler/parallel. Старые Pascal-имена и lowerCamel-псевдонимы сохранены."), "sf"],
    [B("SF layer advisor and compile profile", "Советчик слоёв SF и compile-профиль"), "ftl::sf::advice", "advice.hpp · diagnostics.hpp · config.hpp · CMakeLists.txt · Tools/SafetyCompile.cmake", B("Debug SF cross-thread container guard emits one-time SF-LAYER-01..12 bilingual advice for 12 module categories; AdviceFor/LayerOf/Hint/DescribeLayerHints/Explain(\"layers\"/\"namespaces\"), SF_REQUIRE_*/SF_ADVISE_LAYER/SF_THREAD_SAFE; Release has no guard/hint. FTL_SAFETY_COMPILE=ON forces HARD, defines FTL_SAFETY_COMPILE=1 and runs ftl_safety_compile two nested Debug HARD sanitizer passes (memory ASan+UBSan+LSan, threads TSan, 47 tests each); core ftl_core stays zero-SF.", "Debug SF сторож межпоточного доступа к контейнерам печатает одноразовые SF-LAYER-01..12 советы для 12 категорий модулей; AdviceFor/LayerOf/Hint/DescribeLayerHints/Explain(\"layers\"/\"namespaces\"), SF_REQUIRE_*/SF_ADVISE_LAYER/SF_THREAD_SAFE; в Release нет сторожа/подсказок. FTL_SAFETY_COMPILE=ON включает HARD, определяет FTL_SAFETY_COMPILE=1 и запускает ftl_safety_compile: два вложенных Debug HARD санитайзер-прохода (memory ASan+UBSan+LSan, threads TSan, по 47 тестов); core ftl_core остаётся zero-SF."), "layers"],
    [B("Examples, projects and stress report", "Примеры, проекты и стресс-отчёт"), "ftl · ftl_core · tests baseline", "Examples/Calculator.cpp, Examples/Battleship.cpp, Tests/BattleshipStl.cpp, Tests/StressCompare.cpp, Tests/StressSafetyProbe.cpp, Tests/StressCompare.rs, STRESS_REPORT.md", B("Core-only Calculator (48 checks, --eval/--bench, ~499 ns/op GCC Release) and Battleship (--smoke/--bench, 2484 ns/game vs STL 4435 ns/game ≈1.79×) examples; STL baseline battleship_stl; stress/safety report STRESS_REPORT.md with 7-variant matrix, safety probes, honest caveats and uncompiled Rust source.", "Core-примеры Calculator (48 проверок, --eval/--bench, ~499 нс/оп GCC Release) и Battleship (--smoke/--bench, 2484 нс/игру против STL 4435 нс/игру ≈1.79×); STL-база battleship_stl; stress/safety-отчёт STRESS_REPORT.md с матрицей из 7 вариантов, safety-пробами, честными оговорками и некомпилированным Rust-исходником."), "projects"],
    [B("Core containers", "Core-контейнеры"), "ftl", "core/containers.hpp: vector.hpp, string.hpp, deque.hpp, list.hpp, hash_map.hpp, optional.hpp, array.hpp, span.hpp, ring_buffer.hpp", B("Lowercase-first core containers: ftl::vector, 16-byte ftl::string with 15-char SSO, ftl::deque, ftl::list, ftl::hashMap, ftl::optional, ftl::array, ftl::span, ftl::ringBuffer; bool/nullptr failure, no SF checks or diagnostics.", "Core-контейнеры с первой частью имени в нижнем регистре: ftl::vector, 16-байтовый ftl::string с SSO на 15 символов, ftl::deque, ftl::list, ftl::hashMap, ftl::optional, ftl::array, ftl::span, ftl::ringBuffer; ошибки через bool/nullptr, без проверок и диагностики SF."), "core_containers"],
    [B("SF containers and aliases", "SF-контейнеры и псевдонимы"), "ftl::sf · ftl::sf::mt", "vector.hpp, string.hpp, deque.hpp, list.hpp, map.hpp, optional.hpp, array.hpp, span.hpp, ring_buffer.hpp, ptr.hpp", B("Optional checked SF containers, smart pointers, Locked and mt wrappers; lowerCamel aliases vector/string/deque/list/hashMap/optional/array/span/ringBuffer/uniquePtr/sharedPtr/weakPtr plus mt::vector/string/hashMap; legacy Pascal names remain.", "Опциональные проверяемые контейнеры SF, умные указатели, Locked и mt-обёртки; lowerCamel-псевдонимы vector/string/deque/list/hashMap/optional/array/span/ringBuffer/uniquePtr/sharedPtr/weakPtr плюс mt::vector/string/hashMap; старые Pascal-имена сохранены."), "containers"],
    [B("Parallel, algorithms, entry", "Параллелизм, алгоритмы, вход"), "ftl::mt · ftl::algo · ftl::sf", "parallel.hpp + scheduler.hpp (SF layer), algorithms.hpp, vectorize.hpp, entry.hpp", B("Parallel loops, deterministic reduce, transform, TaskGroup, Pipeline, ThreadLocal and Scheduler live in the optional SF layer (ftl_sf.hpp + ftl); pointer+count algorithms, vectorization macros and usermode/freestanding/kernel/RTOS entry wrappers are available to the core build.", "Параллельные циклы, детерминированный reduce, transform, TaskGroup, Pipeline, ThreadLocal и Scheduler живут в опциональном SF-слое (ftl_sf.hpp + ftl); алгоритмы по указателю и длине, макросы векторизации и обёртки входа usermode/freestanding/ядро/RTOS доступны core-сборке."), "parallel"],
    [B("Network, reactor and codec", "Сеть, реактор и кодек"), "ftl::net · ftl::sf::net · ftl::nw", "core/network.hpp, core/reactor.hpp, network.hpp, reactor.hpp, network_codec.hpp", B("Core release ftl::net: buffers, ByteReader/Writer, CRC32, frames, TCP/UDP/Poll sockets, static-dispatch Reactor (io_uring/epoll/kqueue/poll/select), HighloadServer and transport hooks without SF checks; SF ftl::sf::net checked compatibility layer and ftl::nw experimental packet codec remain.", "Core-релиз ftl::net: буферы, ByteReader/Writer, CRC32, кадры, сокеты TCP/UDP/Poll, Reactor со статической диспетчеризацией (io_uring/epoll/kqueue/poll/select), HighloadServer и хуки транспорта без проверок SF; проверяемый слой совместимости ftl::sf::net и экспериментальный пакетный кодек ftl::nw сохранены."), "network"],
    [B("Readiness reactor backends", "Бэкенды реактора готовности"), "ftl::net · ftl::sf::net", "core/reactor.hpp + core/network.hpp · SF reactor.hpp compatibility", B("Zero-cost static-dispatch Reactor in core ftl::net with fixed backend tables, caller-owned event buffers, DetectBestBackend/BestReactorBackend and no per-event heap; ftl::sf::net keeps the checked SF compatibility facade.", "Zero-cost Reactor со статической диспетчеризацией в core ftl::net с фиксированными таблицами бэкендов, буферами событий вызывающего, DetectBestBackend/BestReactorBackend и без выделений на событие; ftl::sf::net сохраняет проверяемый фасад совместимости SF."), "reactor"],
    [B("Highload reactor server", "Высоконагруженный сервер-реактор"), "ftl::net · ftl::sf::net", "core/network.hpp + core/reactor.hpp · SF network.hpp compatibility", B("Core release ftl::net::HighloadServer with per-worker SO_REUSEPORT/Reactor/eventfd/timers/slots/pools and zero-copy pooled Send/SendFrame/AcquireOutput/CommitOutput; SF ftl::sf::net checked compatibility facade remains; site/server.cpp uses core ftl::net::HighloadServer.", "Core-релиз ftl::net::HighloadServer с SO_REUSEPORT/Reactor/eventfd/таймерами/слотами/пулами на воркер и zero-copy pooled Send/SendFrame/AcquireOutput/CommitOutput; проверяемый фасад совместимости ftl::sf::net сохранён; site/server.cpp использует core ftl::net::HighloadServer."), "core_highload"],
    [B("Crypto (experimental)", "Криптография (эксперимент)"), "ftl::crypto · ftl::sf compatibility", "core/crypto.hpp + crypto headers", B("Core facade ftl::crypto aliases all public crypto (SHA-2/3, BLAKE2/3, HMAC/HKDF/PBKDF2, Argon2, ChaCha20/XChaCha20-Poly1305, AES/GCM/SIV, ASCON, SipHash, Threefish, Base64/Hex, SecureRandom); ftl::sf::* names remain for SF compatibility. Experimental and unaudited.", "Core-фасад ftl::crypto псевдонимизирует всю публичную криптографию (SHA-2/3, BLAKE2/3, HMAC/HKDF/PBKDF2, Argon2, ChaCha20/XChaCha20-Poly1305, AES/GCM/SIV, ASCON, SipHash, Threefish, Base64/Hex, SecureRandom); имена ftl::sf::* сохранены для совместимости SF. Экспериментально и без аудита."), "crypto_core"],
    [B("OS, console, files, mmap", "ОС, консоль, файлы, mmap"), "ftl::os · ftl::fs · ftl", "os headers (system, environment, process, dynamic_library, pipe, terminal, virtual_memory), nt.hpp, console.hpp, filesystem.hpp, mmap.hpp", B("System, environment, process, dynamic library, pipe, terminal and virtual memory; buffered print/input; filesystem ops; MappedFile over POSIX mmap.", "Система, окружение, процессы, динамическая загрузка, каналы, терминал и виртуальная память; буферизованные print/input; операции ФС; MappedFile поверх POSIX mmap."), "os"],
    [B("Native syscall layer", "Нативный слой системных вызовов"), "ftl::nt", "nt.hpp · linux_sys, guarded posix/win32, Mapping, Futex, Mutex, ConditionVariable, NativeAllocator", B("Raw Linux x86-64/aarch64 syscall wrappers, guarded POSIX/Win32 backends and portable facade with cross aliases ftl::nt::sf and ftl::sf::nt; use for direct OS control, keep ftl::mt::alloc on hot allocation paths.", "Сырые обёртки системных вызовов Linux x86-64/aarch64, закрытые guards бэкенды POSIX/Win32 и переносимый фасад с взаимными псевдонимами ftl::nt::sf и ftl::sf::nt; для прямого контроля ОС, на горячих путях выделения оставляйте ftl::mt::alloc."), "nt"],
    [B("Math", "Математика"), "ftl::ma", "math/math.hpp + core, geo, simd, phys, render, noise, interp, rng", B("Vec/Mat/Quat, geometry queries and AVX2 batches, scalar/AVX2 dispatch, physics integrators and rigid bodies, BRDF/tonemap, noise, interpolation, deterministic RNGs; SF-free in the core path.", "Vec/Mat/Quat, геометрические запросы и AVX2-пакеты, диспетчер scalar/AVX2, интеграторы физики и твёрдые тела, BRDF/tonemap, шум, интерполяция, детерминированные ГПСЧ; без SF в core-пути."), "math"],
  ],
  numbers: [
    [B("Allocator · 64 B allocation pair", "Аллокатор · пара выделений 64 Б"), N("1.87×", "num current"), B("vs new/delete (5.63 vs 10.56 ns) · earlier 1.8–2.1× · prior 1.8×", "против new/delete (5.63 против 10.56 нс) · ранее 1.8–2.1× · прошлый 1.8×")],
    [B("ftl::sf::Vector push_back · 300k int", "ftl::sf::Vector push_back · 300k int"), N("1.12×", "num current"), B("vs std::vector (5.13 vs 5.75 ns/elem) · earlier 6–8× · prior 11.36×", "против std::vector (5.13 против 5.75 нс/элем) · ранее 6–8× · прошлый 11.36×")],
    [B("ftl::sf::HashMap insert + find · 100k keys", "ftl::sf::HashMap insert + find · 100k ключей"), N("0.73×", "num current"), B("vs std::unordered_map (44.76 vs 32.58 ns/elem) · earlier 1.5–2.3× · prior 1.74×", "против std::unordered_map (44.76 против 32.58 нс/элем) · ранее 1.5–2.3× · прошлый 1.74×")],
    [B("ftl::sf::SharedPtr copy + destroy", "ftl::sf::SharedPtr copy + destroy"), N("1.67×", "num current"), B("vs std::shared_ptr (4.27 vs 7.15 ns) · earlier 1.4–1.6× · prior 1.52×", "против std::shared_ptr (4.27 против 7.15 нс) · ранее 1.4–1.6× · прошлый 1.52×")],
    [B("ParallelFor · heavy · 10M · 4 workers", "ParallelFor · тяжёлая · 10M · 4 воркера"), N("8.88× / 11.90× / 12.06×", "num current"), B("Static / Dynamic / Guided vs single thread · earlier overall 10.2–12.6× · prior 12.27/13.85/11.65×", "Static / Dynamic / Guided против одного потока · ранее в целом 10.2–12.6× · прошлый 12.27/13.85/11.65×")],
    [B("Crypto · 1 MiB buffers", "Криптография · буферы 1 MiB"), N("2470 / 1183 MB/s", "num current"), B("SHA-256 / BLAKE2b-512 · BLAKE3 3690 MB/s · ChaCha20-Poly1305 2225/2253 MB/s · AES-256-GCM 4059 MB/s (1 MiB, runtime SIMD; scalar fallbacks verified)", "SHA-256 / BLAKE2b-512 · BLAKE3 3690 МБ/с · ChaCha20-Poly1305 2225/2253 МБ/с · AES-256-GCM 4059 МБ/с (1 МиБ, runtime SIMD; скалярный fallback проверен)")],
    [B("Frame codec · 256 B encode + decode", "Кадровый кодек · 256 Б кодирование + декодирование"), N("1.455 µs", "num current"), B("1455.34 ns/op · ~0.35 GB/s · earlier ~1.45 µs · prior 1.76 µs", "1455.34 нс/оп · ~0.35 ГБ/с · ранее ~1.45 µs · прошлый 1.76 µs")],
    [B("Native ftl::nt · gettid / clock_gettime", "Нативный ftl::nt · gettid / clock_gettime"), N("~211 vs ~227 ns · ~266.75 vs ~15.54 ns", "num current"), B("raw vs glibc/vDSO · ~17.16× slower raw clock · bypassing libc is not generally faster · one noisy host, measured, not a guarantee", "сырой против glibc/vDSO · сырой clock ~17.16× медленнее · обход libc в целом не быстрее · один шумный хост, измерено, не гарантия")],
    [B("Highload reactor · C10K 8w epoll / io_uring", "Highload-реактор · C10K 8w epoll / io_uring"), N("734521 / 726902 RPS", "num current"), B("C10K 8w epoll / io_uring (auto-best 722668) · previous 755243 / 747718 · same-process loopback · 3 s/case · 8 client threads · one noisy host, run-to-run variance, measured, not a guarantee", "C10K 8w epoll / io_uring (авто-best 722668) · прошлый 755243 / 747718 · same-process loopback · 3 с/кейс · 8 клиентских потоков · один шумный хост, разброс между прогонами, измерено, не гарантия")],
    [B("AVX2 runtime · normalize / PBR / AVX2 sum", "AVX2 runtime · normalize / PBR / AVX2 sum"), N("10.01× / 3.43× / 8.15×", "num current"), B("MathBench / AlgorithmsBench current run · dot 0.50× slower than scalar · one noisy host, measured, not a guarantee", "MathBench / AlgorithmsBench текущий прогон · dot 0.50× медленнее скаляра · один шумный хост, измерено, не гарантия")],
  ],
  explore: [
    { href: "learn.html", tag: B("Guide", "Учебник"), name: B("3-level Learn tab", "Трёхуровневый учебник"), desc: B("Beginner, Intermediate and Advanced internals with syntax-highlighted examples, settings tables and live widgets, bilingual EN/RU.", "Чайник, Средний и Advanced internals с подсвеченными примерами, таблицами настроек и живыми виджетами, EN/RU.") },
    { href: "docs.html", tag: B("Reference", "Справочник"), name: B("API documentation", "Документация API"), desc: B("Every public module family with signature, usage example, caveats and performance/safety notes. Searchable and collapsible, EN/RU.", "Все публичные семейства модулей: сигнатура, пример, оговорки и заметки о производительности/безопасности. Поиск и сворачивание, EN/RU.") },
    { href: "benchmarks.html", tag: B("Numbers", "Числа"), name: B("Benchmarks", "Бенчмарки"), desc: B("Current-run tables, earlier ranges, interactive comparisons and methodology caveats from one noisy host.", "Таблицы текущего прогона, прежние диапазоны, интерактивные сравнения и методика с оговорками для одного шумного хоста.") },
    { href: "lab.html", tag: B("Model", "Модель"), name: B("3D scaling lab", "3D-лаборатория"), desc: B("Strict WebGL2 field with Canvas 2D fallback; projection calibrated to measured 4-worker anchors at 10M elements.", "Сдержанное поле WebGL2 с резервом Canvas 2D; проекция по измеренным опорам для 4 воркеров на 10M элементов.") },
    { href: "roadmap.html", tag: B("Plans", "Планы"), name: B("Roadmap and plans", "Планы и дорожная карта"), desc: B("What is available now vs in validation vs planned only, including kernel, firmware, RTOS/WASM, TLS and the only-in-plans graphics/game-engine boundary.", "Что доступно сейчас, что проверяется и что только планируется: ядро, прошивки, RTOS/WASM, TLS и граница «только в планах» для графики и движка.") },
    { href: "community.html", tag: B("Feedback", "Обратная связь"), name: B("Test and report", "Тестирование и отчёты"), desc: B("Checklist for tests, sanitizers, benchmarks and driver build; how to send reproducible reports and roasts directly to @kaban2402 in Telegram.", "Чек-лист тестов, санитайзеров, бенчмарков и сборки модуля ядра; как присылать воспроизводимые отчёты и разносы напрямую @kaban2402 в Telegram.") }
  ],
  limits: [
    B("Linux x86-64 usermode is the only executed target. Windows, macOS, Emscripten, lwIP, kernel and RTOS branches exist in code but are not verified by the host CI.", "Единственная исполняемая цель — Linux x86-64 usermode. Ветки Windows, macOS, Emscripten, lwIP, ядра и RTOS есть в коде, но не проверены CI хоста."),
    B("Crypto is experimental and unaudited. Do not use it for production TLS, certificate validation or long-term secrets.", "Криптография экспериментальна и без аудита. Не используйте её для продуктивного TLS, проверки сертификатов или долгосрочных секретов."),
    B("ftl::nw is an experimental packet codec with ChaCha20-Poly1305 and a replay window; it performs no key exchange and is not TLS.", "ftl::nw — экспериментальный пакетный кодек с ChaCha20-Poly1305 и окном replay; он не выполняет обмен ключами и не является TLS."),
    B("Kernel module entry macros and Examples/kernel are in tree, but module load and execution were not exercised by the host CI here.", "Макросы входа модуля ядра и Examples/kernel есть в дереве, но загрузка и исполнение модуля не проверялись CI хоста."),
    B("FTL is beta v0.5.1-beta: API surface may change while parallel, math, highload/reactor, codec, OS and prototype modules are stabilized. Expect churn without compatibility shims.", "FTL — бета v0.5.1-beta: поверхность API может меняться, пока стабилизируются parallel, math, highload/reactor, codec, OS и прототипные модули. Возможны изменения без слоёв совместимости."),
    B("Examples and stress comparison numbers are indicative one-host results, not new benchmark tables: Calculator ~499 ns/op is cold-start GCC Release; Battleship is a light game mostly RNG-driven (FTL 2484 vs STL 4435 ns/game, 0 hot-loop alloc; STL more compact, FTL freestanding/faster); stress comparison in STRESS_REPORT.md uses one noisy host, Rust source Tests/StressCompare.rs is uncompiled/unmeasured (rustc/cargo absent), ASan misses FTL core custom mmap allocator redzones, dangling find()-> segfaults non-sanitized variants, and existing benchmark numbers are unchanged.", "Числа примеров и stress-сравнения — ориентировочные однохостовые результаты, а не новые таблицы бенчмарков: Calculator ~499 нс/оп — cold-start GCC Release; Battleship — лёгкая игра с разницей в основном из-за RNG (FTL 2484 против STL 4435 нс/игру, 0 hot-loop аллокаций; STL компактнее, FTL freestanding/быстрее); stress-сравнение в STRESS_REPORT.md снято на одном шумном хосте, Rust-исходник Tests/StressCompare.rs не компилировался и не измерялся (rustc/cargo отсутствуют), ASan пропускает redzones кастомного mmap-аллокатора FTL core, висячий find()-> даёт segfault в несанитизированных вариантах, существующие числа бенчмарков не изменены."),
    B("SF layer advisor is Debug-only guidance, not a race detector or proof: 16-byte String and pointer control blocks are not auto-guarded, Release has no guard/hint, core ftl.hpp/ftl_core has no advisor code. FTL_SAFETY_COMPILE runs two nested Debug HARD sanitizer passes (memory ASan+UBSan+LSan and threads TSan, 47 tests each) plus strict compile-time checks, but it is not formal verification, external crypto audit or a guarantee on every host.", "Советчик слоёв SF — только Debug-подсказка, а не детектор гонок и не доказательство: 16-байтная String и контрольные блоки указателей не охраняются автоматически, в Release нет сторожа/подсказок, в core ftl.hpp/ftl_core нет кода советчика. FTL_SAFETY_COMPILE запускает два вложенных Debug HARD санитайзер-прохода (memory ASan+UBSan+LSan и threads TSan, по 47 тестов) плюс строгие compile-time проверки, но это не формальная верификация, не внешний криптоаудит и не гарантия на каждом хосте."),
    B("Core release has no SF safety net: bounds checks, contracts, diagnostics and heavy allocation are absent from ftl.hpp + ftl_core, so validate inputs and check bool/nullptr returns yourself. The optional SF layer is a crutch for prototypes, debugging and stable Release soft containment, not a proof of correctness.", "В core-релизе нет страховки SF: проверок границ, контрактов, диагностики и тяжёлого аллокатора в ftl.hpp + ftl_core нет, поэтому проверяйте входы и возвраты bool/nullptr сами. Опциональный SF-слой — костыль для прототипов, отладки и мягкого удержания в стабильном Release, а не доказательство корректности."),
    B("Benchmarks come from one noisy host and best-of-N runs; earlier rows predate the core/SF split and came from the full SF build. Current-run crypto and string numbers differ from earlier ranges; core size-mode and TortureCompare rows are in README.md; re-run locally before relying on them.", "Бенчмарки сняты на одном шумном хосте методом best-of-N; ранние строки сделаны до разделения на core/SF на полной SF-сборке. Текущие числа криптографии и строк отличаются от прежних диапазонов; core size-режим и TortureCompare — в README.md; перепроверяйте локально."),
    B("Library, app code, Examples and site/server.cpp are STL/CRT-free (Tests and opt-in Bridge/StlBridge.hpp may use std); OS ABI calls (POSIX sockets/pthread/fork/exec/poll/ioctl/stat/mmap and guarded Win32/macOS branches) remain, and freestanding support is not a universally libc-free runtime.", "Библиотека, код приложений, Examples и site/server.cpp свободны от STL/CRT (std допускается в Tests и опциональном Bridge/StlBridge.hpp); вызовы ABI ОС (POSIX sockets/pthread/fork/exec/poll/ioctl/stat/mmap и закрытые guards ветки Win32/macOS) остаются, а freestanding-поддержка не делает среду универсально свободной от libc."),
    B("ftl::nt bypassing libc is not generally faster: raw clock_gettime is ~17.16× slower than vDSO, mmap is within noise and NativeAllocator is ~19.5–19.9 ns vs ftl::mt::alloc 2.59–2.95 ns on small blocks. Use ftl::nt for direct OS control/portability, keep ftl::mt::alloc on hot allocation paths; native numbers are one noisy host, measured, not a guarantee.", "Обход libc через ftl::nt в целом не быстрее: сырой clock_gettime ~17.16× медленнее vDSO, mmap в пределах шума, а NativeAllocator ~19.5–19.9 нс против 2.59–2.95 нс у ftl::mt::alloc на малых блоках. Используйте ftl::nt для прямого контроля ОС/переносимости, на горячих путях выделения оставляйте ftl::mt::alloc; нативные числа — один шумный хост, измерено, не гарантия."),
    B("Highload reactor numbers are same-process loopback with 8 client threads and 3 s/case on one noisy host; C1K 8-worker throughput includes client/loopback contribution, poll fallback is limited to 1024 fds, and kqueue/Windows backends are unverified. The io_uring→epoll fallback branch was not exercised on the host; values are not a hardware limit or guarantee.", "Числа highload-реактора — same-process loopback с 8 клиентскими потоками и 3 с/кейс на одном шумном хосте; пропускная способность C1K 8w включает вклад клиента/loopback, фолбэк poll ограничен 1024 дескрипторами, а бэкенды kqueue/Windows не проверены. Ветка фолбэка io_uring→epoll не исполнялась на хосте; значения не являются пределом железа или гарантией."),
    B("Crypto vector audit (172304 checks, CRYPTO_AUDIT.md) is not an independent external audit and does not prove hardware side-channel resistance; AES-NI local vector registers are not claimed wiped. Production TLS, certificates and long-term secrets still require external review.", "Векторный аудит криптографии (172304 проверки, CRYPTO_AUDIT.md) не является независимым внешним аудитом и не доказывает стойкость к аппаратным побочным каналам; локальные векторные регистры AES-NI не заявляются затёртыми. Продуктивный TLS, сертификаты и долгосрочные секреты всё ещё требуют внешнего ревью.")
  ]
};

const BENCH = {
  tables: [
    {
      title: B("Containers, memory and strings", "Контейнеры, память и строки"),
      headers: [B("Benchmark", "Бенчмарк"), B("Metric", "Метрика"), B("Current run", "Текущий прогон"), B("Previous / range", "Прежний / диапазон"), B("Notes", "Примечания")],
      rows: [
        [B("Allocator · 64 B pair", "Аллокатор · пара 64 Б"), B("Speedup vs new/delete", "Ускорение против new/delete"), N("1.87×", "num current"), N("1.8–2.1× earlier · 1.8× prior"), B("Current: 5.63 ns vs new/delete 10.56 ns; earlier range 1.8–2.1×, prior run 1.8×.", "Текущий: 5.63 нс против new/delete 10.56 нс; прежний диапазон 1.8–2.1×, прошлый прогон 1.8×.")],
        [B("ftl::sf::Vector push_back · 300k int", "ftl::sf::Vector push_back · 300k int"), B("Speedup vs std::vector", "Ускорение против std::vector"), N("1.12×", "num current"), N("6–8× earlier · 11.36× prior"), B("Current: 5.13 vs 5.75 ns/elem (1.12×); earlier 6–8×, prior 11.36×. Much slower than earlier runs on this host; re-measure locally.", "Текущий: 5.13 против 5.75 нс/элем (1.12×); ранее 6–8×, прошлый 11.36×. Сильно медленнее прежних прогонов на этом хосте; перемеряйте локально.")],
        [B("ftl::sf::HashMap insert + find · 100k keys", "ftl::sf::HashMap insert + find · 100k ключей"), B("Speedup vs std::unordered_map", "Ускорение против std::unordered_map"), N("0.73×", "num current"), N("1.5–2.3× earlier · 1.74× prior"), B("Current: 44.76 vs 32.58 ns/elem (0.73×, slower than baseline this run); earlier 1.5–2.3×, prior 1.74×. Open-addressed map with allocator-backed storage; size-mode core hash benchmarks in README.md are faster than STL.", "Текущий: 44.76 против 32.58 нс/элем (0.73×, медленнее базы в этом прогоне); ранее 1.5–2.3×, прошлый 1.74×. Хеш-таблица с открытой адресацией и памятью через аллокатор; core hash-бенчмарки в size-режиме в README.md быстрее STL.")],
        [B("ftl::sf::SharedPtr copy + destroy", "ftl::sf::SharedPtr copy + destroy"), B("Speedup vs std::shared_ptr", "Ускорение против std::shared_ptr"), N("1.67×", "num current"), N("1.4–1.6× earlier · 1.52× prior"), B("Current: 4.27 vs 7.15 ns (1.67×); earlier 1.4–1.6×, prior 1.52×. Allocator-backed control block with atomic refcounts.", "Текущий: 4.27 против 7.15 нс (1.67×); ранее 1.4–1.6×, прошлый 1.52×. Блок управления через аллокатор с атомарным счётчиком.")],
        [B("String object size", "Размер объекта строки"), B("Bytes per object", "Байт на объект"), N("16 B ftl::sf::String · 32 B mt/std"), N("16 B / 32 B"), B("ftl::sf::mt::String is 32 B and 32-byte aligned; std::string is 32 B on this host. Size is not a speed claim.", "ftl::sf::mt::String — 32 Б с выравниванием 32; std::string на этом хосте — 32 Б. Размер — не заявление о скорости.")],
        [B("String SSO · 15-char ctor + copy + move", "Строки SSO · 15 символов ctor + copy + move"), B("Ratio vs std::string (1.00 = parity)", "Отношение к std::string (1.00 = паритет)"), N("3.60×", "num current"), N("0.67–0.88× earlier"), B("Current: 6.81 vs 24.53 ns (3.60×) — SSO path is faster than std::string in this harness; earlier 0.67–0.88×.", "Текущий: 6.81 против 24.53 нс (3.60×) — SSO-путь быстрее std::string в этом стенде; ранее 0.67–0.88×.")],
        [B("String SSO · 255 B ctor + destroy", "Строки SSO · 255 Б ctor + destroy"), B("Ratio vs std::string (1.00 = parity)", "Отношение к std::string (1.00 = паритет)"), N("0.43×", "num current"), N("0.49–0.96× earlier"), B("Current: 46.48 vs 19.76 ns (0.43×); earlier 0.49–0.96×. 255 B single-allocation heap fallback remains slower; reproduce locally.", "Текущий: 46.48 против 19.76 нс (0.43×); ранее 0.49–0.96×. 255-байтный heap-fallback остаётся медленнее; перепроверьте локально.")],
      ]
    },
    {
      title: B("Parallel layer · 4 workers vs single-thread loop", "Параллельный слой · 4 воркера против одного потока"),
      headers: [B("Workload", "Нагрузка"), B("Size", "Размер"), B("Mode", "Режим"), B("Current run", "Текущий прогон"), HN("Previous / context", "Прежний / контекст"), B("Notes", "Примечания")],
      rows: [
        [B("Heavy", "Тяжёлая"), "10M", "Static", N("8.88×", "num current"), B("earlier overall 10.2–12.6× · prior 12.27×", "ранее в целом 10.2–12.6× · прошлый 12.27×"), B("Current-run Static mode.", "Режим Static текущего прогона.")],
        [B("Heavy", "Тяжёлая"), "10M", "Dynamic", N("11.90×", "num current"), B("earlier overall 10.2–12.6× · prior 13.85×", "ранее в целом 10.2–12.6× · прошлый 13.85×"), B("Current-run Dynamic mode.", "Режим Dynamic текущего прогона.")],
        [B("Heavy", "Тяжёлая"), "10M", "Guided", N("12.06×", "num current"), B("earlier overall 10.2–12.6× · prior 11.65×", "ранее в целом 10.2–12.6× · прошлый 11.65×"), B("Best current-run mode for heavy 10M (12.06×).", "Лучший режим текущего прогона для тяжёлой 10M (12.06×).")],
        [B("Light", "Лёгкая"), "10M", "Static", N("2.54×", "num current"), B("earlier overall 2.3–2.9× · prior 1.72×", "ранее в целом 2.3–2.9× · прошлый 1.72×"), B("Current run inside earlier range; prior 1.72×.", "Текущий прогон внутри прежнего диапазона; прошлый 1.72×.")],
        [B("Light", "Лёгкая"), "10M", "Dynamic", N("2.55×", "num current"), B("earlier overall 2.3–2.9× · prior 2.16×", "ранее в целом 2.3–2.9× · прошлый 2.16×"), B("Current run inside earlier range; prior 2.16×.", "Текущий прогон внутри прежнего диапазона; прошлый 2.16×.")],
        [B("Light", "Лёгкая"), "10M", "Guided", N("3.04×", "num current"), B("earlier overall 2.3–2.9× · prior 1.56×", "ранее в целом 2.3–2.9× · прошлый 1.56×"), B("Current run above earlier range (3.04×); prior 1.56×.", "Текущий прогон выше прежнего диапазона (3.04×); прошлый 1.56×.")],
        [B("Light", "Лёгкая"), "100M", "Static", N("1.04×", "num current"), B("prior 1.38×", "прошлый 1.38×"), B("Large arrays move toward memory-bandwidth limits; prior 1.38×.", "Большие массивы упираются в пропускную способность памяти; прошлый 1.38×.")],
        [B("Light", "Лёгкая"), "100M", "Dynamic", N("1.07×", "num current"), B("prior 1.47×", "прошлый 1.47×"), B("Large arrays move toward memory-bandwidth limits; prior 1.47×.", "Большие массивы упираются в пропускную способность памяти; прошлый 1.47×.")],
        [B("Light", "Лёгкая"), "100M", "Guided", N("1.07×", "num current"), B("prior 1.46×", "прошлый 1.46×"), B("Large arrays move toward memory-bandwidth limits; prior 1.46×.", "Большие массивы упираются в пропускную способность памяти; прошлый 1.46×.")],
        [B("Reduce · ordered", "Reduce · упорядоченный"), "10M", "—", N("2.22×", "num current"), B("earlier 2.36× · prior 2.60×", "ранее 2.36× · прошлый 2.60×"), B("Deterministic ordered merge of partial results.", "Детерминированное упорядоченное слияние частичных результатов.")],
        [B("Reduce · ordered", "Reduce · упорядоченный"), "100M", "—", N("1.07×", "num current"), B("prior 1.19×", "прошлый 1.19×"), B("Merge and memory costs dominate at 100M; prior 1.19×.", "На 100M доминируют слияние и память; прошлый 1.19×.")],
        [B("Start + stop · 4 workers", "Старт + стоп · 4 воркера"), "—", "—", N("0.079 ms p50 · 0.099 ms p99", "num current"), B("earlier ~80 µs p50 · ~95 µs p99 · prior 0.202/0.449 ms", "ранее ~80 µs p50 · ~95 µs p99 · прошлый 0.202/0.449 мс"), B("Pool lifecycle overhead near earlier ~80/95 µs; prior run 0.202/0.449 ms.", "Накладные расходы жизненного цикла пула близки к прежним ~80/95 µs; прошлый прогон 0.202/0.449 мс.")],
        [B("Small arrays", "Малые массивы"), B("below threshold", "ниже порога"), "—", N("loop 20 ns · parallel 751 ns (1..64) · 1024 29.7 µs · 10000 32.5 µs", "num current"), B("minParallelCount default 256", "minParallelCount по умолчанию 256"), B("Work below minParallelCount runs inline. Current small-array overhead: loop ~20 ns vs parallel ~751 ns (1..64 elems), 1024 ~29.7 µs, 10000 ~32.5 µs; 4-worker pool start + stop 0.079 ms p50 / 0.099 ms p99.", "Работа ниже minParallelCount идёт inline. Текущие накладные расходы малых массивов: цикл ~20 нс против parallel ~751 нс (1..64 элемента), 1024 ~29.7 µs, 10000 ~32.5 µs; старт + стоп пула из 4 воркеров 0.079 мс p50 / 0.099 мс p99.")]
      ]
    },
    {
      title: B("Crypto and network codec", "Криптография и сетевой кодек"),
      headers: [B("Benchmark", "Бенчмарк"), B("Metric", "Метрика"), B("Current run", "Текущий прогон"), B("Previous / range", "Прежний / диапазон"), B("Notes", "Примечания")],
      rows: [
        [B("SHA-256 · 1 MiB", "SHA-256 · 1 MiB"), B("Throughput", "Пропускная способность"), N("2470 MB/s", "num current"), N("SHA-NI · scalar 378 MB/s"), B("Final CryptoBench run: SHA-NI path 2470 MB/s, scalar 378 MB/s.", "Финальный прогон CryptoBench: путь SHA-NI 2470 МБ/с, скалярный 378 МБ/с.")],
        [B("BLAKE2b-512 · 1 MiB", "BLAKE2b-512 · 1 MiB"), B("Throughput", "Пропускная способность"), N("1183 MB/s", "num current"), N("AVX2 · scalar 870 MB/s"), B("Final CryptoBench run: AVX2 path 1183 MB/s, scalar 870 MB/s.", "Финальный прогон CryptoBench: путь AVX2 1183 МБ/с, скалярный 870 МБ/с.")],
        [B("ChaCha20-Poly1305 · 1 MiB", "ChaCha20-Poly1305 · 1 MiB"), B("Seal / open throughput", "Пропускная способность seal / open"), N("2225 / 2253 MB/s", "num current"), N("AVX2 · scalar 548 / 543 MB/s"), B("Final CryptoBench run: AVX2 seal/open 2225/2253 MB/s, scalar 548/543 MB/s.", "Финальный прогон CryptoBench: AVX2 seal/open 2225/2253 МБ/с, скалярный 548/543 МБ/с.")],
        [B("AES-256-GCM · 1 MiB", "AES-256-GCM · 1 MiB"), B("Throughput · AES-NI + PCLMUL GHASH", "Пропускная способность · AES-NI + PCLMUL GHASH"), N("4059 MB/s", "num current"), N("scalar fallback ~5 MB/s"), B("Final CryptoBench run: AES-NI + PCLMUL GHASH 4059 MB/s; scalar fallback ~5 MB/s.", "Финальный прогон CryptoBench: AES-NI + PCLMUL GHASH 4059 МБ/с; скалярный fallback ~5 МБ/с.")],
        [B("Frame encode + decode · 256 B", "Кодирование + декодирование кадра · 256 Б"), B("Latency per loop (lower is better)", "Задержка на цикл (меньше — лучше)"), N("1.455 µs", "num current"), N("~1.45 µs earlier · 1.76 µs prior"), B("Current 1455.34 ns/op (~0.35 GB/s); near earlier ~1.45 µs; previous run 1.76 µs.", "Текущий 1455.34 нс/оп (~0.35 ГБ/с); рядом с прежними ~1.45 µs; прошлый прогон 1.76 µs.")],
      ]
    },
    {
      title: B("Native layer ftl::nt · Linux x86-64", "Нативный слой ftl::nt · Linux x86-64"),
      headers: [B("Benchmark", "Бенчмарк"), B("Metric", "Метрика"), B("Current run", "Текущий прогон"), B("Context / range", "Контекст / диапазон"), B("Notes", "Примечания")],
      rows: [
        [B("Raw gettid vs glibc", "Сырой gettid против glibc"), B("Latency per call (lower is better)", "Задержка на вызов (меньше — лучше)"), N("~211 ns vs ~227 ns", "num current"), B("raw ~7% faster", "сырой ~7% быстрее"), B("Direct syscall wrapper beats glibc gettid by ~7% on this run; prior run ~212 vs ~228 ns.", "Прямая обёртка системного вызова опережает glibc gettid на ~7% в этом прогоне; прошлый ~212 против ~228 нс.")],
        [B("Raw mmap + munmap · 4K / 64K / 1M", "Сырой mmap + munmap · 4K / 64K / 1M"), B("Latency per pair (lower is better)", "Задержка на пару (меньше — лучше)"), N("libc/raw µs: 4.266/4.236 · 4.148/4.256 · 5.621/5.660", "num current"), B("within noise of libc", "в пределах шума libc"), B("libc/raw ns: 4266/4236 (4K), 4148/4256 (64K), 5621/5660 (1M); within noise.", "libc/raw нс: 4266/4236 (4K), 4148/4256 (64K), 5621/5660 (1M); в пределах шума.")],
        [B("Raw clock_gettime vs vDSO", "Сырой clock_gettime против vDSO"), B("Latency per call (lower is better)", "Задержка на вызов (меньше — лучше)"), N("~266.75 ns vs ~15.54 ns", "num current"), B("~17.16× slower raw", "сырой ~17.16× медленнее"), B("Raw syscall loses to the vDSO fast path (~17.16× slower); use libc/vDSO clocks for timing.", "Сырой системный вызов проигрывает быстрому пути vDSO (~17.16× медленнее); для замеров времени используйте часы libc/vDSO.")],
        [B("Raw-futex Mutex vs ftl::mt::Mutex", "Мьютекс на сыром futex против ftl::mt::Mutex"), B("Contended throughput", "Пропускная способность под конкуренцией"), N("wins 2T/4T · loses 8T", "num current"), B("roughly comparable", "примерно сопоставим"), B("ftl::nt::Mutex roughly comparable to ftl::mt::Mutex: uncontended 3.11/3.08/4.70 ns (nt/mt/std); contended Mops/s 2T 132.64/126.15/107.64, 4T 92.94/88.47/67.41, 8T 43.64/44.29/29.65.", "ftl::nt::Mutex примерно сопоставим с ftl::mt::Mutex: без конкуренции 3.11/3.08/4.70 нс (nt/mt/std); под конкуренцией Mops/s 2T 132.64/126.15/107.64, 4T 92.94/88.47/67.41, 8T 43.64/44.29/29.65.")],
        [B("NativeAllocator vs ftl::mt::alloc vs malloc", "NativeAllocator против ftl::mt::alloc и malloc"), B("Small allocation pair (ns, lower is better)", "Пара малых выделений (нс, меньше — лучше)"), N("~19.5–19.9 ns vs 2.59–2.95 ns vs 4.54–11.49 ns", "num current"), B("64K/1M: nt 4344/4071 ns vs mt 10.76/12.90 vs malloc 12.13/10.95", "64K/1M: nt 4344/4071 нс против mt 10.76/12.90 и malloc 12.13/10.95"), B("NativeAllocator slower on small and large blocks; 4T alloc 64B/1024B: nt 13.2/12.64 vs mt 1153/1086 vs malloc 823/807 Mops/s; keep ftl::mt::alloc on hot allocation paths.", "NativeAllocator медленнее на малых и крупных блоках; 4T alloc 64B/1024B: nt 13.2/12.64 против mt 1153/1086 и malloc 823/807 Mops/s; на горячих путях выделения оставляйте ftl::mt::alloc.")],
        [B("Verdict", "Вывод"), B("Direct OS control vs speed", "Прямой контроль ОС против скорости"), N("not generally faster", "num current"), B("measured, not a guarantee", "измерено, не гарантия"), B("Bypassing libc is not generally faster. Use ftl::nt for direct OS control/portability; keep ftl::mt::alloc on hot allocation paths. One noisy host, measured, not a guarantee.", "Обход libc в целом не быстрее. Используйте ftl::nt для прямого контроля ОС/переносимости; на горячих путях выделения оставляйте ftl::mt::alloc. Один шумный хост, измерено, не гарантия.")]
      ]
    },
    {
      title: B("Highload reactor server · 3 s/case · same-process loopback · 24 HW / all_workers=8 / 8 client threads", "Highload-сервер-реактор · 3 с/кейс · same-process loopback · 24 HW / all_workers=8 / 8 клиентских потоков"),
      headers: [B("Case", "Кейс"), B("Connections", "Соединения"), B("Connect", "Connect"), B("RPS", "RPS"), B("p50 / p99 / p999 µs", "p50 / p99 / p999 µs"), B("RSS", "RSS"), B("CPU", "CPU"), B("Prev RPS", "Прошлый RPS"), B("Notes", "Примечания")],
      rows: [
        [B("C1K · 1 worker · epoll", "C1K · 1 воркер · epoll"), N("1024/1024"), N("65 ms"), N("140692", "num current"), N("7117 / 9494 / 11139", "num current"), N("13104 KB (Δ8860)"), N("160%"), N("160555", "num prev"), B("Single worker epoll baseline; previous run p50 6059 / p99 11077 µs; numbers vary run-to-run on the noisy host.", "Базовый однопоточный epoll; прошлый прогон p50 6059 / p99 11077 µs; числа плавают от прогона к прогону на шумном хосте.")],
        [B("C1K · 8 workers · epoll", "C1K · 8 воркеров · epoll"), N("1024/1024"), N("4 ms"), N("953955", "num current"), N("1019 / 2335 / 3567", "num current"), N("18108 KB (Δ5168)"), N("994%"), N("1002623", "num prev"), B("May include client/loopback contribution; previous run p50 961 / p99 2188 µs; run-to-run variance on the noisy host.", "Может включать вклад клиента/loopback; прошлый прогон p50 961 / p99 2188 µs; разброс между прогонами на шумном хосте.")],
        [B("C1K · 1 worker · poll", "C1K · 1 воркер · poll"), N("1024/1024"), N("3 ms"), N("150131", "num current"), N("3337 / 4657 / 5162", "num current"), N("18412 KB (Δ656)"), N("165%"), N("169337", "num prev"), B("Poll fallback; limited to 1024 fds; previous run p50 2961 / p99 3839 µs.", "Фолбэк poll; ограничен 1024 дескрипторами; прошлый прогон p50 2961 / p99 3839 µs.")],
        [B("C10K · 1 worker · epoll", "C10K · 1 воркер · epoll"), N("10000/10000"), N("1089 ms"), N("115964", "num current"), N("84960 / 101248 / 109536", "num current"), N("26792 KB (Δ8612)"), N("153%"), N("124470", "num prev"), B("Connect time 1089 ms for 10000 connections; previous run p50 79904 / p99 91936 µs.", "Время connect 1089 мс для 10000 соединений; прошлый прогон p50 79904 / p99 91936 µs.")],
        [B("C10K · 8 workers · epoll", "C10K · 8 воркеров · epoll"), N("10000/10000"), N("37 ms"), N("734521", "num current"), N("13519 / 17378 / 19720", "num current"), N("38876 KB (Δ12300)"), N("947%"), N("755243", "num prev"), B("SO_REUSEPORT 8-worker epoll scale-out; previous run p50 13151 / p99 16618 µs; run-to-run variance on the noisy host.", "Масштабирование 8 воркеров epoll через SO_REUSEPORT; прошлый прогон p50 13151 / p99 16618 µs; разброс между прогонами на шумном хосте.")],
        [B("C10K · 8 workers · best (native io_uring)", "C10K · 8 воркеров · best (нативный io_uring)"), N("10000/10000"), N("38 ms"), N("722668", "num current"), N("13739 / 17265 / 20500", "num current"), N("46012 KB (Δ8184)"), N("936%"), N("—"), B("DetectBestBackend selected native io_uring (fallback 0); no prior separate best row; noisy host.", "DetectBestBackend выбрал нативный io_uring (fallback 0); отдельной прошлой строки best нет; шумный хост.")],
        [B("C10K · 8 workers · io_uring", "C10K · 8 воркеров · io_uring"), N("10000/10000"), N("40 ms"), N("726902", "num current"), N("13650 / 17139 / 19184", "num current"), N("46060 KB (Δ1264)"), N("939%"), N("747718", "num prev"), B("Explicit native io_uring; comparable to epoll here; previous run p50 13282 / p99 16569 µs.", "Явный нативный io_uring; сопоставим с epoll здесь; прошлый прогон p50 13282 / p99 16569 µs.")],
      ]
    },
    {
      title: B("Math SIMD, algorithms and sleep · current run", "Математика SIMD, алгоритмы и сон · текущий прогон"),
      headers: [B("Benchmark", "Бенчмарк"), B("Metric", "Метрика"), B("Current run", "Текущий прогон"), B("Previous / context", "Прежний / контекст"), B("Notes", "Примечания")],
      rows: [
        [B("HwClock TSC vs steady_clock", "HwClock TSC против steady_clock"), B("Latency per call (ns, lower better)", "Задержка на вызов (нс, меньше — лучше)"), N("28.28 ns vs 25.25 ns (0.89×)", "num current"), B("earlier ~17–28 vs ~17–40 ns", "ранее ~17–28 против ~17–40 нс"), B("Tests/FrameworkBench.cpp; TSC slightly slower than steady_clock on this run; calibration ~5 ms; one noisy host.", "Tests/FrameworkBench.cpp; TSC чуть медленнее steady_clock в этом прогоне; калибровка ~5 мс; один шумный хост.")],
        [B("Math AVX2 runtime · speedup vs scalar", "Math AVX2 runtime · ускорение против скаляра"), B("Ratio (higher better; dot 0.50× slower)", "Отношение (больше лучше; dot 0.50× медленнее)"), N("dot 0.50× · cross 3.11× · normalize 10.01× · transform 1.29× · Mat4 2.08× · Ray-AABB 5.50× · Ray-Triangle 3.78× · Perlin 1.02× · fBm 1.01× · PBR 3.43×", "num current"), B("—", "—"), B("Tests/MathBench.cpp runtime AVX2 dispatch; dot below 1.0×, noise kernels ~1×; one noisy host, measured, not a guarantee.", "Tests/MathBench.cpp runtime AVX2-диспетчер; dot ниже 1.0×, шумовые ядра ~1×; один шумный хост, измерено, не гарантия.")],
        [B("Algorithms · sort vs std::sort", "Алгоритмы · сортировка против std::sort"), B("Ratio 1k / 10k / 100k (higher better)", "Отношение 1k / 10k / 100k (больше лучше)"), N("0.83× / 0.82× / 0.81×", "num current"), B("—", "—"), B("Tests/AlgorithmsBench.cpp; FTL sort below std::sort on this host; one noisy host, measured.", "Tests/AlgorithmsBench.cpp; сортировка FTL ниже std::sort на этом хосте; один шумный хост, измерено.")],
        [B("Algorithms · AVX2 sum vs plain loop", "Алгоритмы · AVX2 сумма против обычного цикла"), B("Speedup", "Ускорение"), N("8.15×", "num current"), B("—", "—"), B("Tests/AlgorithmsBench.cpp forced-vectorized sum; one noisy host, measured.", "Tests/AlgorithmsBench.cpp принудительно векторизованная сумма; один шумный хост, измерено.")],
        [B("TimeSleep · nano(100) and overshoot", "TimeSleep · nano(100) и превышение"), B("Median and overshoot", "Медиана и превышение"), N("~221 ns fast-clock / ~591 ns external wall; 1 ms ~4.0 µs; 20 ms ~15 µs; 100 ms ~11.8 µs; 4 threads × 2 ms ~2.15 ms", "num current"), B("earlier ~221/591 ns · ~4/15/11.8 µs", "ранее ~221/591 нс · ~4/15/11.8 µs"), B("Tests/TimeSleepTest.cpp; 50 ms sleep ~5 µs CPU pure/hybrid; first HwClock calibration ~5 ms; one noisy host, measured.", "Tests/TimeSleepTest.cpp; сон 50 мс ~5 µs CPU pure/hybrid; первая калибровка HwClock ~5 мс; один шумный хост, измерено.")]
      ]
    },
    {
      title: B("Projects, STL baseline and stress comparison · GCC Release · one noisy host", "Проекты, STL-база и stress-сравнение · GCC Release · один шумный хост"),
      headers: [B("Benchmark", "Бенчмарк"), B("Metric", "Метрика"), B("Current run", "Текущий прогон"), B("Previous / context", "Прежний / контекст"), B("Notes", "Примечания")],
      rows: [
        [B("Examples/Calculator.cpp · core --bench 500000", "Examples/Calculator.cpp · core --bench 500000"), B("Latency per operation · GCC Release", "Задержка на операцию · GCC Release"), N("~499 ns/op", "num current"), B("48 smoke checks · zero std/CRT", "48 smoke-проверок · ноль std/CRT"), B("Cold-start core-only expression calculator: lexer/parser/eval + - * / % parens unary decimals variables pi/e sqrt/abs/min/max/sin/cos, column errors, REPL/history, TTY ASCII panel, --smoke/--eval/--bench; CMake calculator → ftl_core; one noisy host.", "Core-калькулятор выражений: лексер/парсер/вычислитель + - * / % скобки унарные десятичные переменные pi/e sqrt/abs/min/max/sin/cos, ошибки с колонкой, REPL/история, TTY ASCII-панель, --smoke/--eval/--bench; CMake calculator → ftl_core; один шумный хост.")],
        [B("Examples/Battleship.cpp · ftl_core (5×100k games)", "Examples/Battleship.cpp · ftl_core (5×100k игр)"), B("Game / shot latency", "Задержка игры / выстрела"), N("2484 ns/game · 20.1 ns/shot", "num current"), B("0 hot-loop allocations", "0 hot-loop аллокаций"), B("Playable 10x10 console Battleship on core ftl.hpp: fleet 5/4/3/3/2, rotation, hunt-target AI, hit/miss/sunk, show/fire/help/quit, --smoke/--bench N; CMake battleship → ftl_core; zero std/CRT, ASan clean.", "Играбельный консольный Battleship 10x10 на core ftl.hpp: флот 5/4/3/3/2, поворот, hunt-target AI, hit/miss/sunk, show/fire/help/quit, --smoke/--bench N; CMake battleship → ftl_core; ноль std/CRT, ASan чистый.")],
        [B("Tests/BattleshipStl.cpp · STL release (battleship_stl)", "Tests/BattleshipStl.cpp · STL release (battleship_stl)"), B("Game / shot latency", "Задержка игры / выстрела"), N("4435 ns/game · 35.9 ns/shot", "num current"), B("~1.79× slower than FTL core; mostly RNG", "~1.79× медленнее FTL core; в основном RNG"), B("Same headless engine/rules/AI with STL containers/mt19937_64; _GLIBCXX_ASSERTIONS 4566 ns/game (+3%), -fno-exceptions -fno-rtti 4435 ns; hot-loop alloc 0 both; code metrics FTL 929 lines/1 include/0 std:: vs STL 727 headless/8 includes/37 std::; compile 1.40s vs 0.95s; binary GC 88.8KB vs 30.4KB; STL more compact/idiomatic, FTL freestanding/zero-runtime/faster.", "Тот же headless-движок/правила/AI на STL-контейнерах/mt19937_64; _GLIBCXX_ASSERTIONS 4566 нс/игру (+3%), -fno-exceptions -fno-rtti 4435 нс; hot-loop аллокаций 0 в обоих; метрики кода FTL 929 строк/1 include/0 std:: против STL 727 headless/8 include/37 std::; компиляция 1.40 с против 0.95 с; бинарник GC 88.8 КБ против 30.4 КБ; STL компактнее/идиоматичнее, FTL freestanding/без рантайма/быстрее.")],
        [B("Stress · FTL core", "Stress · FTL core"), B("Median ns/op: entity_sim / command_parse / vector_churn / map_churn", "Медианные нс/оп: entity_sim / command_parse / vector_churn / map_churn"), N("43.04 / 49.38 / 4.143 / 10.75", "num current"), B("1.95× / 1.73× faster than STL on entity/map; parity on command/vector", "1.95× / 1.73× быстрее STL на entity/map; паритет на command/vector"), B("STRESS_REPORT.md final pass · median ns/op; 7 trials, GCC 16.2.1 -O3 -DNDEBUG, taskset CPU, one noisy host; checksums identical across variants.", "STRESS_REPORT.md финальный проход · медианные нс/оп; 7 прогонов, GCC 16.2.1 -O3 -DNDEBUG, taskset CPU, один шумный хост; контрольные суммы совпадают во всех вариантах.")],
        [B("Stress · SF LIGHT", "Stress · SF LIGHT"), B("Median ns/op: entity_sim / command_parse / vector_churn / map_churn", "Медианные нс/оп: entity_sim / command_parse / vector_churn / map_churn"), N("43.39 / 48.37 / 4.213 / 11.43", "num current"), B("At parity with core within noise (0–2%, one outlier)", "На уровне core в пределах шума (0–2%, один выброс)"), B("STRESS_REPORT.md · SF LIGHT adds basic checks with near-zero overhead on this matrix.", "STRESS_REPORT.md · SF LIGHT добавляет базовые проверки с почти нулевой ценой на этой матрице.")],
        [B("Stress · SF MEDIUM", "Stress · SF MEDIUM"), B("Median ns/op: entity_sim / command_parse / vector_churn / map_churn", "Медианные нс/оп: entity_sim / command_parse / vector_churn / map_churn"), N("46.92 / 49.36 / 7.771 / 20.27", "num current"), B("Churn cost 1.88× vector / 1.88× map vs core", "Цена churn 1.88× vector / 1.88× map против core"), B("STRESS_REPORT.md · poisoning/Medium checks cost is workload-dependent; soft containment logs EN/RU and stays alive.", "STRESS_REPORT.md · цена poisoning/Medium-проверок зависит от нагрузки; мягкое удержание пишет EN/RU и остаётся живым.")],
        [B("Stress · SF HARD", "Stress · SF HARD"), B("Median ns/op: entity_sim / command_parse / vector_churn / map_churn", "Медианные нс/оп: entity_sim / command_parse / vector_churn / map_churn"), N("46.60 / 49.32 / 9.696 / 27.97", "num current"), B("Churn cost 2.34× vector / 2.60× map vs core", "Цена churn 2.34× vector / 2.60× map против core"), B("STRESS_REPORT.md · faster than STL _GLIBCXX_DEBUG on 3/4 workloads (slower vector_churn 1.27×); only HARD diagnoses raw double-free/invalid-free (Release log+ignore, Debug trap).", "STRESS_REPORT.md · быстрее STL _GLIBCXX_DEBUG на 3/4 нагрузках (медленнее vector_churn 1.27×); только HARD диагностирует сырой double-free/invalid-free (Release лог+игнор, Debug trap).")],
        [B("Stress · STL release", "Stress · STL release"), B("Median ns/op: entity_sim / command_parse / vector_churn / map_churn", "Медианные нс/оп: entity_sim / command_parse / vector_churn / map_churn"), N("84.11 / 49.54 / 4.157 / 18.55", "num current"), B("Parity on command_parse (49.54 vs FTL core 49.38)", "Паритет на command_parse (49.54 против FTL core 49.38)"), B("STRESS_REPORT.md · default STL containers/hashers; FTL core/LIGHT win entity_sim/map_churn, command/vector near parity; both core and STL release are unchecked raw C++.", "STRESS_REPORT.md · стандартные STL-контейнеры/хешеры; FTL core/LIGHT выигрывают entity_sim/map_churn, command/vector около паритета; core и STL release — непроверяемый сырой C++.")],
        [B("Stress · STL _GLIBCXX_ASSERTIONS", "Stress · STL _GLIBCXX_ASSERTIONS"), B("Median ns/op: entity_sim / command_parse / vector_churn / map_churn", "Медианные нс/оп: entity_sim / command_parse / vector_churn / map_churn"), N("88.65 / 50.07 / 4.155 / 18.72", "num current"), B("~0.99–1.04× of STL release", "~0.99–1.04× от STL release"), B("STRESS_REPORT.md · nearly free; aborts on vector operator[] OOB but not raw double-free/invalid-free/signed overflow; no soft recovery.", "STRESS_REPORT.md · почти бесплатно; abort на vector operator[] OOB, но не на сырой double-free/invalid-free/signed overflow; мягкого восстановления нет.")],
        [B("Stress · STL _GLIBCXX_DEBUG", "Stress · STL _GLIBCXX_DEBUG"), B("Median ns/op: entity_sim / command_parse / vector_churn / map_churn", "Медианные нс/оп: entity_sim / command_parse / vector_churn / map_churn"), N("543.31 / 96.79 / 7.652 / 57.15", "num current"), B("1.84–6.46× slower than STL release; SF HARD faster on 3/4 (slower vector_churn 1.27×)", "1.84–6.46× медленнее STL release; SF HARD быстрее на 3/4 (медленнее vector_churn 1.27×)"), B("STRESS_REPORT.md · abort-based debug mode; SF HARD comparison is workload-dependent; Rust source Tests/StressCompare.rs is uncompiled/unmeasured (rustc/cargo absent).", "STRESS_REPORT.md · abort-режим отладки; сравнение с SF HARD зависит от нагрузки; Rust-исходник Tests/StressCompare.rs не компилировался и не измерялся (rustc/cargo отсутствуют).")],
      ]
    }
  ],
  caveats: [
    [B("Host noise", "Шум хоста"), B("Best-of-N on one noisy machine; ranges drift between runs. Treat every number as indicative.", "Best-of-N на одной шумной машине; диапазоны плывут между прогонами. Любое число — ориентир.")],
    [B("Current vs previous", "Текущее и прежнее"), B("Columns are not guaranteed to come from the same binary or host load; both are shown when they disagree.", "Столбцы не гарантированно с одной сборки или нагрузки хоста; при расхождении показаны оба.")],
    [B("Small arrays", "Малые массивы"), B("Below minParallelCount (default 256) work runs inline; current small-array overhead is loop ~20 ns vs parallel ~751 ns (1..64), 1024 ~29.7 µs, 10000 ~32.5 µs; 4-worker pool start + stop is 0.079 ms p50 / 0.099 ms p99.", "Ниже minParallelCount (по умолчанию 256) работа идёт inline; текущие накладные расходы малых массивов: цикл ~20 нс против parallel ~751 нс (1..64), 1024 ~29.7 µs, 10000 ~32.5 µs; старт + стоп пула из 4 воркеров — 0.079 мс p50 / 0.099 мс p99.")],
    [B("100M elements", "100M элементов"), B("Light and reduce speedups saturate (current light 1.04–1.07×, reduce 1.07×; earlier light 1.38–1.47×, reduce 1.19×); do not extrapolate 10M results.", "Ускорения лёгкой нагрузки и reduce насыщаются (текущие лёгкая 1.04–1.07×, reduce 1.07×; ранее лёгкая 1.38–1.47×, reduce 1.19×); не экстраполируйте результаты 10M.")],
    [B("String SSO", "SSO строк"), B("Object is 16 B vs 32 B; SSO 15-char is faster in this harness (3.60×), while the 255 B heap path is still slower (0.43×); earlier 0.67–0.88× and 0.49–0.96×. Size and speed are separate claims.", "Объект 16 Б против 32 Б; SSO на 15 символах быстрее в этом стенде (3.60×), а 255-байтный heap-путь всё ещё медленнее (0.43×); ранее 0.67–0.88× и 0.49–0.96×. Размер и скорость — разные утверждения.")],
    [B("Crypto status", "Статус криптографии"), B("Experimental and unaudited; CryptoBench final run uses runtime SHA-NI/AES-NI/PCLMUL/AVX2 paths with scalar fallback. Not production TLS.", "Экспериментально и без аудита; финальный CryptoBench использует runtime-пути SHA-NI/AES-NI/PCLMUL/AVX2 со скалярным fallback. Не продуктивный TLS.")],
    [B("Native layer", "Нативный слой"), B("Tests/NtBench.cpp numbers come from the same one-host best-of-N setup and are measured, not a guarantee. Current: gettid ~211 vs ~227 ns (~7%), raw clock_gettime ~266.75 vs vDSO ~15.54 ns (~17.16× slower), mmap within noise, NativeAllocator ~19.5–19.9 ns vs ftl::mt::alloc 2.59–2.95 ns (large blocks slower). Use ftl::nt for direct OS control/portability and keep ftl::mt::alloc on hot allocation paths.", "Числа Tests/NtBench.cpp получены в той же однохостовой схеме best-of-N: измерено, не гарантия. Текущее: gettid ~211 против ~227 нс (~7%), сырой clock_gettime ~266.75 против vDSO ~15.54 нс (~17.16× медленнее), mmap в пределах шума, NativeAllocator ~19.5–19.9 нс против 2.59–2.95 нс у ftl::mt::alloc (крупные блоки медленнее). Используйте ftl::nt для прямого контроля ОС/переносимости, а на горячих путях выделения оставляйте ftl::mt::alloc.")],
    [B("Highload reactor", "Highload-реактор"), B("Tests/ReactorBench.cpp: 3 s/case, 24 HW threads, all_workers=8, client_threads=8, same-process loopback client+server, native io_uring where available. C1K 8-worker includes client/loopback contribution; poll fallback limited to 1024 fds; kqueue/Windows unverified; io_uring→epoll fallback branch not exercised on host. Numbers vary run-to-run on one noisy host (previous run C10K 8w epoll/io_uring 755243/747718 RPS, C1K 8w 1002623 RPS); measured, not a guarantee.", "Tests/ReactorBench.cpp: 3 с/кейс, 24 потока HW, all_workers=8, client_threads=8, same-process loopback клиент+сервер, нативный io_uring где доступен. C1K 8w включает вклад клиента/loopback; фолбэк poll ограничен 1024 дескрипторами; kqueue/Windows не проверены; ветка io_uring→epoll не исполнялась на хосте. Числа плавают от прогона к прогону на одном шумном хосте (прошлый прогон C10K 8w epoll/io_uring 755243/747718 RPS, C1K 8w 1002623 RPS); измерено, не гарантия.")],
    [B("Math, algorithms and time", "Математика, алгоритмы и время"), B("Current-run numbers from Tests/MathBench.cpp, Tests/AlgorithmsBench.cpp, Tests/FrameworkBench.cpp and Tests/TimeSleepTest.cpp on one noisy host: AVX2 dot 0.50× slower than scalar, sort 0.81–0.83× vs std::sort, AVX2 sum 8.15×, TSC 0.89× vs steady_clock, sleep overshoots ~4/15/11.8 µs. Measured, not guarantees.", "Текущие числа из Tests/MathBench.cpp, Tests/AlgorithmsBench.cpp, Tests/FrameworkBench.cpp и Tests/TimeSleepTest.cpp на одном шумном хосте: AVX2 dot 0.50× медленнее скаляра, сортировка 0.81–0.83× против std::sort, AVX2 сумма 8.15×, TSC 0.89× против steady_clock, превышение сна ~4/15/11.8 µs. Измерено, не гарантия.")],
    [B("Projects and stress comparison: Calculator ~499 ns/op is cold-start GCC Release with 48 smoke checks; Battleship FTL 2484 ns/game vs STL 4435 ns/game ≈1.79× (STL assertions 4566; mostly RNG, 0 hot-loop alloc; STL 727 headless lines/8 includes/37 std:: vs FTL 929 lines/1 include/0 std::; compile 1.40s vs 0.95s; binary GC 88.8KB vs 30.4KB). STRESS_REPORT.md median ns/op matrix is one noisy host, RNG-dominated game delta, Rust source uncompiled/unmeasured; SF soft containment logs EN/RU+sink/false and stays alive, only SF Hard diagnoses raw double-free/invalid-free, core/STL release UB, ASan misses FTL core custom mmap redzones, dangling find()-> segfaults non-sanitized variants. Existing benchmark tables are unchanged.", "Проекты и stress-сравнение: Calculator ~499 нс/оп — cold-start GCC Release с 48 smoke-проверками; Battleship FTL 2484 нс/игру против STL 4435 нс/игру ≈1.79× (STL assertions 4566; в основном RNG, 0 hot-loop аллокаций; STL 727 headless строк/8 include/37 std:: против FTL 929 строк/1 include/0 std::; компиляция 1.40 с против 0.95 с; бинарник GC 88.8 КБ против 30.4 КБ). Матрица медианных нс/оп STRESS_REPORT.md — один шумный хост, разница игры в основном RNG, Rust-исходник не компилировался/не измерялся; мягкое удержание SF пишет EN/RU+sink/false и остаётся живым, только SF Hard диагностирует сырой double-free/invalid-free, core/STL release — UB, ASan пропускает кастомные mmap-redzones FTL core, висячий find()-> даёт segfault в несанитизированных вариантах. Существующие таблицы бенчмарков не изменены.")],
  ],
  charts: {
    containers: {
      title: B("Speedup vs STL baseline · current run and earlier bracket", "Ускорение против базы STL · текущий прогон и прежняя скобка"),
      unit: "×",
      max: 12,
      grid: [0, 3, 6, 9, 12],
      rows: [
        { id: "alloc", label: B("Allocator · 64 B pair", "Аллокатор · пара 64 Б"), sub: B("ftl::sf::AllocBytes(64) + FreeBytes vs new/delete (5.63 vs 10.56 ns)", "ftl::sf::AllocBytes(64) + FreeBytes против new/delete (5.63 против 10.56 нс)"), cur: 1.87, prev: [1.8, 2.1], curText: "1.87×", prevText: "1.8–2.1× earlier · 1.8× prior", metric: B("Speedup vs new/delete", "Ускорение против new/delete"), desc: B("Single 64 B allocation/free pair current 5.63 ns vs new/delete 10.56 ns (1.87×); earlier range 1.8–2.1×, prior 1.8×.", "Пара выделения/освобождения 64 Б: текущие 5.63 нс против new/delete 10.56 нс (1.87×); ранее 1.8–2.1×, прошлый 1.8×."), src: "Tests/FrameworkBench.cpp" },
        { id: "vector", label: B("ftl::sf::Vector push_back · 300k int", "ftl::sf::Vector push_back · 300k int"), sub: B("vs std::vector (5.13 vs 5.75 ns/elem)", "против std::vector (5.13 против 5.75 нс/элем)"), cur: 1.12, prev: [6, 8], curText: "1.12×", prevText: "6–8× earlier · 11.36× prior", metric: B("Speedup vs std::vector", "Ускорение против std::vector"), desc: B("Current run 5.13 vs 5.75 ns/elem (1.12×), much slower than earlier 6–8× and prior 11.36×; re-measure locally.", "Текущий прогон 5.13 против 5.75 нс/элем (1.12×), сильно медленнее прежних 6–8× и прошлых 11.36×; перемеряйте локально."), src: "Tests/FrameworkBench.cpp" },
        { id: "hashmap", label: B("ftl::sf::HashMap insert + find · 100k keys", "ftl::sf::HashMap insert + find · 100k ключей"), sub: B("vs std::unordered_map (44.76 vs 32.58 ns/elem)", "против std::unordered_map (44.76 против 32.58 нс/элем)"), cur: 0.73, prev: [1.5, 2.3], curText: "0.73×", prevText: "1.5–2.3× earlier · 1.74× prior", metric: B("Speedup vs std::unordered_map", "Ускорение против std::unordered_map"), desc: B("Current run 44.76 vs 32.58 ns/elem (0.73×, slower than baseline); earlier 1.5–2.3×, prior 1.74×.", "Текущий прогон 44.76 против 32.58 нс/элем (0.73×, медленнее базы); ранее 1.5–2.3×, прошлый 1.74×."), src: "Tests/FrameworkBench.cpp" },
        { id: "shared", label: B("ftl::sf::SharedPtr copy + destroy", "ftl::sf::SharedPtr copy + destroy"), sub: B("vs std::shared_ptr (4.27 vs 7.15 ns)", "против std::shared_ptr (4.27 против 7.15 нс)"), cur: 1.67, prev: [1.4, 1.6], curText: "1.67×", prevText: "1.4–1.6× earlier · 1.52× prior", metric: B("Speedup vs std::shared_ptr", "Ускорение против std::shared_ptr"), desc: B("Current run 4.27 vs 7.15 ns (1.67×); earlier 1.4–1.6×, prior 1.52×.", "Текущий прогон 4.27 против 7.15 нс (1.67×); ранее 1.4–1.6×, прошлый 1.52×."), src: "Tests/FrameworkBench.cpp" },
      ],
      extra: {
        title: B("String ratio vs std::string · 1.00 = parity, above is faster", "Отношение строк к std::string · 1.00 = паритет, выше — быстрее"),
        unit: "×",
        max: 4,
        ref: 1.0,
        grid: [0, 1, 2, 3, 4],
        rows: [
          { id: "sso15", label: B("15-char ctor + copy + move", "15 символов: ctor + copy + move"), sub: B("ftl::sf::String vs std::string (6.81 vs 24.53 ns)", "ftl::sf::String против std::string (6.81 против 24.53 нс)"), cur: 3.60, prev: [0.67, 0.88], curText: "3.60×", prevText: "0.67–0.88× earlier", metric: B("Ratio vs std::string", "Отношение к std::string"), desc: B("Current 6.81 vs 24.53 ns (3.60×): above 1.00× means ftl::sf::String is faster here; earlier 0.67–0.88×.", "Текущий 6.81 против 24.53 нс (3.60×): выше 1.00× означает, что ftl::sf::String здесь быстрее; ранее 0.67–0.88×."), src: "Tests/FrameworkBench.cpp" },
          { id: "sso255", label: B("255 B ctor + destroy", "255 Б: ctor + destroy"), sub: B("ftl::sf::String vs std::string (46.48 vs 19.76 ns)", "ftl::sf::String против std::string (46.48 против 19.76 нс)"), cur: 0.43, prev: [0.49, 0.96], curText: "0.43×", prevText: "0.49–0.96× earlier", metric: B("Ratio vs std::string", "Отношение к std::string"), desc: B("Heap fallback path: current 46.48 vs 19.76 ns (0.43×), remains slower than the reference; earlier 0.49–0.96×; reproduce locally.", "Путь heap-fallback: текущий 46.48 против 19.76 нс (0.43×), остаётся медленнее эталона; ранее 0.49–0.96×; перепроверьте локально."), src: "Tests/FrameworkBench.cpp" },
        ],
        foot: B("Object sizes: ftl::sf::String 16 B · ftl::sf::mt::String 32 B (alignas 32) · std::string 32 B on this host. Smaller object; SSO 15-char is faster in this harness, 255 B heap path remains slower.", "Размеры объектов: ftl::sf::String 16 Б · ftl::sf::mt::String 32 Б (alignas 32) · std::string 32 Б на этом хосте. Меньший объект; SSO на 15 символах быстрее в этом стенде, 255-байтный heap-путь медленнее.")
      }
    },
    parallel: {
      title: B("Speedup vs single-thread loop · 4 workers · current run and earlier overall range", "Ускорение против одного потока · 4 воркера · текущий прогон и прежний общий диапазон"),
      unit: "×",
      defaultScenario: "heavy10",
      scenarios: [
        { id: "heavy10", label: B("Heavy · 10M", "Тяжёлая · 10M"), title: B("Heavy workload · 10M elements · 4 workers", "Тяжёлая нагрузка · 10M элементов · 4 воркера"), max: 16, grid: [0, 4, 8, 12, 16], prevRange: [10.2, 12.6], prevText: "earlier overall 10.2–12.6×", prevNote: B("Earlier overall bracket 10.2–12.6×; current 8.88–12.06×, prior run 12.27–13.85×.", "Прежняя общая скобка 10.2–12.6×; текущий 8.88–12.06×, прошлый прогон 12.27–13.85×."), rows: [
          { id: "heavy10-static", mode: B("Static", "Static"), cur: 8.88, curText: "8.88×", desc: B("Static chunking, heavy 10M tasks, 4 workers, current run; prior 12.27×.", "Статическая нарезка, тяжёлые задачи 10M, 4 воркера, текущий прогон; прошлый 12.27×.") },
          { id: "heavy10-dynamic", mode: B("Dynamic", "Dynamic"), cur: 11.90, curText: "11.90×", desc: B("Dynamic chunking, heavy 10M tasks, 4 workers, current run; prior 13.85×.", "Динамическая нарезка, тяжёлые задачи 10M, 4 воркера, текущий прогон; прошлый 13.85×.") },
          { id: "heavy10-guided", mode: B("Guided", "Guided"), cur: 12.06, curText: "12.06×", desc: B("Guided chunking, heavy 10M tasks, 4 workers, current run; best current heavy mode; prior 11.65×.", "Guided-нарезка, тяжёлые задачи 10M, 4 воркера, текущий прогон; лучший текущий тяжёлый режим; прошлый 11.65×.") }
        ] },
        { id: "light10", label: B("Light · 10M", "Лёгкая · 10M"), title: B("Light workload · 10M elements · 4 workers", "Лёгкая нагрузка · 10M элементов · 4 воркера"), max: 4, grid: [0, 1, 2, 3, 4], prevRange: [2.3, 2.9], prevText: "earlier overall 2.3–2.9×", prevNote: B("Earlier overall 2.3–2.9×; current Static 2.54×/Dynamic 2.55×/Guided 3.04× (Guided above earlier range); prior run 1.72/2.16/1.56×.", "Ранее в целом 2.3–2.9×; текущие Static 2.54×/Dynamic 2.55×/Guided 3.04× (Guided выше прежнего диапазона); прошлый прогон 1.72/2.16/1.56×."), rows: [
          { id: "light10-static", mode: B("Static", "Static"), cur: 2.54, curText: "2.54×", desc: B("Static chunking, light 10M tasks, 4 workers, current run; prior 1.72×.", "Статическая нарезка, лёгкие задачи 10M, 4 воркера, текущий прогон; прошлый 1.72×.") },
          { id: "light10-dynamic", mode: B("Dynamic", "Dynamic"), cur: 2.55, curText: "2.55×", desc: B("Dynamic chunking, light 10M tasks, 4 workers, current run; prior 2.16×.", "Динамическая нарезка, лёгкие задачи 10M, 4 воркера, текущий прогон; прошлый 2.16×.") },
          { id: "light10-guided", mode: B("Guided", "Guided"), cur: 3.04, curText: "3.04×", desc: B("Guided chunking, light 10M tasks, 4 workers, current run; above earlier range; prior 1.56×.", "Guided-нарезка, лёгкие задачи 10M, 4 воркера, текущий прогон; выше прежнего диапазона; прошлый 1.56×.") }
        ] },
        { id: "light100", label: B("Light · 100M", "Лёгкая · 100M"), title: B("Light workload · 100M elements · 4 workers", "Лёгкая нагрузка · 100M элементов · 4 воркера"), max: 3, grid: [0, 1, 2, 3], prevRange: null, prevText: "", prevNote: B("No earlier per-scenario range recorded; current 1.04/1.07/1.07×, prior run 1.38/1.47/1.46×. Speedup far below 10M due to memory bandwidth pressure.", "Прежний диапазон для этого сценария не зафиксирован; текущие 1.04/1.07/1.07×, прошлый прогон 1.38/1.47/1.46×. Ускорение сильно ниже 10M из-за давления на пропускную способность памяти."), rows: [
          { id: "light100-static", mode: B("Static", "Static"), cur: 1.04, curText: "1.04×", desc: B("Static chunking, light 100M tasks, 4 workers, current run; prior 1.38×.", "Статическая нарезка, лёгкие задачи 100M, 4 воркера, текущий прогон; прошлый 1.38×.") },
          { id: "light100-dynamic", mode: B("Dynamic", "Dynamic"), cur: 1.07, curText: "1.07×", desc: B("Dynamic chunking, light 100M tasks, 4 workers, current run; prior 1.47×.", "Динамическая нарезка, лёгкие задачи 100M, 4 воркера, текущий прогон; прошлый 1.47×.") },
          { id: "light100-guided", mode: B("Guided", "Guided"), cur: 1.07, curText: "1.07×", desc: B("Guided chunking, light 100M tasks, 4 workers, current run; prior 1.46×.", "Guided-нарезка, лёгкие задачи 100M, 4 воркера, текущий прогон; прошлый 1.46×.") }
        ] },
        { id: "reduce10", label: B("Reduce · 10M", "Reduce · 10M"), title: B("ParallelReduce · 10M elements · 4 workers", "ParallelReduce · 10M элементов · 4 воркера"), max: 4, grid: [0, 1, 2, 3, 4], prevRange: [2.36, 2.36], prevText: "earlier 2.36×", prevNote: B("Ordered deterministic reduce; earlier 2.36×, prior 2.60×, current 2.22×.", "Упорядоченный детерминированный reduce; ранее 2.36×, прошлый 2.60×, текущий 2.22×."), rows: [
          { id: "reduce10-row", mode: B("Ordered reduce", "Упорядоченный reduce"), cur: 2.22, curText: "2.22×", desc: B("Ordered partial merge at 10M elements, 4 workers, current run; prior 2.60×.", "Упорядоченное слияние частичных результатов на 10M элементов, 4 воркера, текущий прогон; прошлый 2.60×.") }
        ] },
        { id: "reduce100", label: B("Reduce · 100M", "Reduce · 100M"), title: B("ParallelReduce · 100M elements · 4 workers", "ParallelReduce · 100M элементов · 4 воркера"), max: 2, grid: [0, 0.5, 1, 1.5, 2], prevRange: null, prevText: "", prevNote: B("No earlier value recorded; current 1.07×, prior 1.19×. At 100M merge and memory traffic dominate.", "Прежнее значение не зафиксировано; текущий 1.07×, прошлый 1.19×. На 100M доминируют слияние и трафик памяти."), rows: [
          { id: "reduce100-row", mode: B("Ordered reduce", "Упорядоченный reduce"), cur: 1.07, curText: "1.07×", desc: B("Ordered partial merge at 100M elements, 4 workers, current run; prior 1.19×.", "Упорядоченное слияние частичных результатов на 100M элементов, 4 воркера, текущий прогон; прошлый 1.19×.") }
        ] }
      ],
      extra: {
        title: B("4-worker pool start + stop · milliseconds, lower is better", "Старт + стоп пула из 4 воркеров · миллисекунды, меньше — лучше"),
        unit: "ms",
        max: 0.5,
        grid: [0, 0.125, 0.25, 0.375, 0.5],
        rows: [
          { id: "start-p50", label: B("p50 latency", "Медиана p50"), sub: B("current 0.079 ms · earlier ~0.080 ms (80 µs) · prior 0.202 ms", "текущее 0.079 мс · ранее ~0.080 мс (80 µs) · прошлый 0.202 мс"), cur: 0.079, prev: [0.08, 0.202], curText: "0.079 ms", prevText: "0.080–0.202 ms earlier/prior", metric: B("Start + stop p50", "Старт + стоп p50"), desc: B("Pool start + stop with 4 workers, p50 current 0.079 ms ~79 µs; earlier ~80 µs, prior 0.202 ms.", "Старт + стоп пула из 4 воркеров, p50 текущий 0.079 мс ~79 µs; ранее ~80 µs, прошлый 0.202 мс."), src: "Tests/ParallelBench.cpp" },
          { id: "start-p99", label: B("p99 latency", "99-й процентиль p99"), sub: B("current 0.099 ms · earlier ~0.095 ms (95 µs) · prior 0.449 ms", "текущее 0.099 мс · ранее ~0.095 мс (95 µs) · прошлый 0.449 мс"), cur: 0.099, prev: [0.095, 0.449], curText: "0.099 ms", prevText: "0.095–0.449 ms earlier/prior", metric: B("Start + stop p99", "Старт + стоп p99"), desc: B("Pool start + stop with 4 workers, p99 current 0.099 ms ~99 µs; earlier ~95 µs, prior 0.449 ms.", "Старт + стоп пула из 4 воркеров, p99 текущий 0.099 мс ~99 µs; ранее ~95 µs, прошлый 0.449 мс."), src: "Tests/ParallelBench.cpp" }
        ],
        foot: B("Small arrays: work below minParallelCount (default 256) runs inline. Current small-array overhead: loop ~20 ns vs parallel ~751 ns (1..64), 1024 ~29.7 µs, 10000 ~32.5 µs; pool start + stop 0.079/0.099 ms p50/p99.", "Малые массивы: работа ниже minParallelCount (по умолчанию 256) идёт inline. Текущие накладные расходы: цикл ~20 нс против parallel ~751 нс (1..64), 1024 ~29.7 µs, 10000 ~32.5 µs; старт + стоп пула 0.079/0.099 мс p50/p99.")
      }
    },
    crypto: {
      title: B("Throughput on 1 MiB buffers · MB/s · current run and earlier range", "Пропускная способность на буферах 1 MiB · МБ/с · текущий прогон и прежний диапазон"),
      unit: "MB/s",
      max: 1000,
      grid: [0, 250, 500, 750, 1000],
      rows: [
        { id: "sha256", label: B("SHA-256", "SHA-256"), sub: B("1 MiB buffer · runtime SHA-NI", "буфер 1 MiB · runtime SHA-NI"), cur: 2470, prev: [378, 2470], curText: "2470 MB/s", prevText: "scalar 378 MB/s", metric: B("Hashing throughput", "Пропускная способность хеширования"), desc: B("Final CryptoBench run: SHA-NI path 2470 MB/s; scalar fallback 378 MB/s.", "Финальный прогон CryptoBench: путь SHA-NI 2470 МБ/с; скалярный fallback 378 МБ/с."), src: "Tests/CryptoBench.cpp" },
        { id: "blake2b", label: B("BLAKE2b-512", "BLAKE2b-512"), sub: B("1 MiB buffer · runtime AVX2", "буфер 1 MiB · runtime AVX2"), cur: 1183, prev: [870, 1183], curText: "1183 MB/s", prevText: "scalar 870 MB/s", metric: B("Hashing throughput", "Пропускная способность хеширования"), desc: B("Final CryptoBench run: AVX2 path 1183 MB/s; scalar fallback 870 MB/s.", "Финальный прогон CryptoBench: путь AVX2 1183 МБ/с; скалярный fallback 870 МБ/с."), src: "Tests/CryptoBench.cpp" },
        { id: "chacha", label: B("ChaCha20-Poly1305", "ChaCha20-Poly1305"), sub: B("seal / open, 1 MiB buffer · runtime AVX2", "seal / open, буфер 1 MiB · runtime AVX2"), cur: 2239, prev: [545, 2239], curText: "2225 / 2253 MB/s", prevText: "scalar 548 / 543 MB/s", metric: B("AEAD seal/open throughput", "Пропускная способность AEAD seal/open"), desc: B("Final CryptoBench run: AVX2 seal/open 2225/2253 MB/s; scalar fallback 548/543 MB/s.", "Финальный прогон CryptoBench: AVX2 seal/open 2225/2253 МБ/с; скалярный fallback 548/543 МБ/с."), src: "Tests/CryptoBench.cpp" },
        { id: "aesgcm", label: B("AES-256-GCM", "AES-256-GCM"), sub: B("1 MiB buffer · AES-NI + PCLMUL GHASH", "буфер 1 MiB · AES-NI + PCLMUL GHASH"), cur: 4059, prev: [5, 4059], curText: "4059 MB/s", prevText: "scalar fallback ~5 MB/s", metric: B("AEAD throughput", "Пропускная способность AEAD"), desc: B("Final CryptoBench run: AES-NI + PCLMUL GHASH 4059 MB/s; forced scalar ~5 MB/s.", "Финальный прогон CryptoBench: AES-NI + PCLMUL GHASH 4059 МБ/с; forced scalar ~5 МБ/с."), src: "Tests/CryptoBench.cpp" },
      ],
      extra: {
        title: B("Frame codec latency · 256 B payload encode + decode · µs, lower is better", "Задержка кадрового кодека · 256 Б payload кодирование + декодирование · µs, меньше — лучше"),
        unit: "µs",
        max: 2.0,
        grid: [0, 0.5, 1.0, 1.5, 2.0],
        rows: [
          { id: "frame", label: B("Encode + decode loop · 256 B", "Цикл кодирования + декодирования · 256 Б"), sub: B("16 B header + checksum validation", "16 Б заголовок + проверка контрольной суммы"), cur: 1.455, prev: [1.45, 1.76], curText: "1.455 µs", prevText: "~1.45 µs earlier · 1.76 µs prior", metric: B("Latency per loop", "Задержка на цикл"), desc: B("Current 1455.34 ns/op (1.455 µs, ~0.35 GB/s); near earlier ~1.45 µs; prior 1.76 µs.", "Текущие 1455.34 нс/оп (1.455 µs, ~0.35 ГБ/с); рядом с прежними ~1.45 µs; прошлый 1.76 µs."), src: "Tests/FrameworkBench.cpp" }
        ],
        foot: B("Crypto and codec stay experimental and unaudited. Current CryptoBench uses runtime SHA-NI/AES-NI/PCLMUL/AVX2 paths with verified scalar fallbacks; reproduce on your host before drawing conclusions.", "Криптография и кодек остаются экспериментальными и без аудита. Текущий CryptoBench использует runtime-пути SHA-NI/AES-NI/PCLMUL/AVX2 с проверенным скалярным fallback; воспроизведите на своём хосте перед выводами.")
      }
    }
  }
};

const ROADMAP = {
  available: [
    [B("Base types, bit/memory helpers, ftl::Heap, PlatformHooks", "Базовые типы, bit/memory, ftl::Heap, PlatformHooks"), T("ok", B("In tree · allocator tests pass on Linux", "В дереве · тесты аллокатора проходят на Linux")), B("Freestanding platform hooks exist; kernel/RTOS paths are not executed in host CI.", "Хуки платформы для freestanding есть; пути ядра/RTOS не исполняются в CI хоста.")],
    [B("Beta v0.5.1-beta: two release paths — core ftl.hpp + ftl_core and optional ftl_sf.hpp + ftl", "Бета v0.5.1-beta: два релизных пути — core ftl.hpp + ftl_core и опциональный ftl_sf.hpp + ftl"), T("ok", B("In tree · beta v0.5.1-beta", "В дереве · бета v0.5.1-beta")), B("FTL — Freestanding Template Library umbrella with Python-like print/input/containers and lowercase-first core names; Examples/QuickStart.cpp is core-only. Core utils: ftl::random<T> gen/real/chance/token (xoshiro256** + OS CSPRNG tokens) and low-level ftl::rng, ftl::conv checked formatting/parsing/hex returning ftl::string, ftl::time sleep::nano/pure/hybrid. Optional SF header ftl_sf.hpp adds checked containers, contracts, diagnostics, Scheduler/parallel. Header-only outside Tests; repository refs README.md, FOR_LLM.md, CRYPTO_AUDIT.md.", "Зонтик FTL — Freestanding Template Library с питоновскими print/input/контейнерами и именами core с первой частью в нижнем регистре; Examples/QuickStart.cpp использует только core. Core-утилиты: ftl::random<T> gen/real/chance/token (xoshiro256** + токены CSPRNG ОС) и низкоуровневый ftl::rng, ftl::conv проверяемое форматирование/разбор/hex с возвратом ftl::string, ftl::time sleep::nano/pure/hybrid. Опциональный SF-заголовок ftl_sf.hpp добавляет проверяемые контейнеры, контракты, диагностику, Scheduler/parallel. Header-only вне Tests; ссылки репозитория README.md, FOR_LLM.md, CRYPTO_AUDIT.md.")],
    [B("Core release path: ftl.hpp + ftl_core (zero SF)", "Core-релизный путь: ftl.hpp + ftl_core (без SF)"), T("ok", B("In tree · core release + audit_core_no_sf.sh", "В дереве · core-релиз + audit_core_no_sf.sh")), B("Pure ftl:: release path with core support headers, lowercase-first containers (ftl::vector/string/deque/list/hashMap/optional/array/span/ringBuffer), core network/reactor (core/network.hpp, core/reactor.hpp), crypto facade ftl::crypto (core/crypto.hpp), random/convert/time, algorithms, ftl::ma math, os/nt/console/fs/mmap; CMake ftl_core has no SF sources or compile definitions. CoreContainersTest, CoreNetworkTest, CoreCryptoTest and audit_core_no_sf.sh verify zero forbidden SF headers and zero SF symbols.", "Чистый релизный путь ftl:: с core-заголовками поддержки, контейнерами с первой частью имени в нижнем регистре (ftl::vector/string/deque/list/hashMap/optional/array/span/ringBuffer), core-сетью/реактором (core/network.hpp, core/reactor.hpp), фасадом криптографии ftl::crypto (core/crypto.hpp), random/convert/time, алгоритмами, математикой ftl::ma, os/nt/console/fs/mmap; у CMake-цели ftl_core нет SF-исходников и define. CoreContainersTest, CoreNetworkTest, CoreCryptoTest и audit_core_no_sf.sh проверяют ноль запрещённых SF-заголовков и ноль SF-символов.")],
    [B("Core containers lowercase-first names", "Core-контейнеры с именами в нижнем регистре"), T("ok", B("In tree · CoreContainersTest.cpp", "В дереве · CoreContainersTest.cpp")), B("ftl::vector, ftl::string (16 B, 15-char SSO), ftl::deque, ftl::list, ftl::hashMap, ftl::optional, ftl::array, ftl::span, ftl::ringBuffer in core/; bool/nullptr failure, no SF checks. SF aliases are lowerCamel checked classes and legacy Pascal names remain.", "ftl::vector, ftl::string (16 Б, SSO 15 символов), ftl::deque, ftl::list, ftl::hashMap, ftl::optional, ftl::array, ftl::span, ftl::ringBuffer в core/; ошибки через bool/nullptr, без проверок SF. Псевдонимы SF — проверяемые классы lowerCamel, старые Pascal-имена сохранены.")],
    [B("Optional SF crutch: ftl_sf.hpp + ftl (prototypes, debug, stable Release)", "Опциональный SF-костыль: ftl_sf.hpp + ftl (прототипы, отладка, стабильный Release)"), T("ok", B("In tree · fail-fast Debug / soft containment Release", "В дереве · fail-fast Debug / мягкое удержание Release")), B("Optional safety/stability layer: checked containers, smart pointers, contracts, bilingual EN/RU diagnostics, Scheduler/parallel; named LIGHT/MEDIUM/HARD tiers; Debug fail-fast trap; Release soft containment logs EN/RU, returns false, redirects OOB to thread-local sink and ignores double-free so the program stays alive. LowerCamel aliases vector/string/deque/list/hashMap/optional/array/span/ringBuffer/uniquePtr/sharedPtr/weakPtr (+ mt::vector/string/hashMap) alongside legacy Pascal names. Site server uses core ftl::net::HighloadServer (zero SF checks).", "Опциональный слой безопасности/стабильности: проверяемые контейнеры, умные указатели, контракты, двуязычная диагностика EN/RU, Scheduler/parallel; именованные уровни LIGHT/MEDIUM/HARD; Debug fail-fast trap; Release мягко удерживает ошибку: логи EN/RU, false, OOB в thread-local sink, double-free игнорируется, программа остаётся живой. LowerCamel-псевдонимы vector/string/deque/list/hashMap/optional/array/span/ringBuffer/uniquePtr/sharedPtr/weakPtr (+ mt::vector/string/hashMap) рядом со старыми Pascal-именами. Сервер сайта использует core ftl::net::HighloadServer (без проверок SF).")],
    [B("SF layer/namespace advisor: Debug SF-LAYER-XX for 12 categories", "Советчик слоёв/пространств имён SF: Debug SF-LAYER-XX для 12 категорий"), T("ok", B("In tree · LayerAdviceTest.cpp · Release compiles guard/hint out", "В дереве · LayerAdviceTest.cpp · Release вырезает сторож/подсказки")), B("advice.hpp teaches exact ftl:: / ftl_sf::mt/nw/ma/os/nt choices across 12 Module categories; Debug owner guard catches plain core/checked SF Vector/Deque/List/HashMap/Optional cross-thread use with one-time bilingual SF-LAYER-XX warnings (core ftl::vector/ftl::sf::vector not synchronized; use ftl::sf::mt::vector<T>, ftl::sf::Locked<T> or external sync); 16-byte String and pointer control blocks are not auto-guarded; mt::Vector/mt::HashMap/Locked bypass guard. AdviceFor/LayerOf/Hint/DescribeLayerHints; Explain(\"layers\"/\"namespaces\"); SF_REQUIRE_*/SF_ADVISE_LAYER/SF_THREAD_SAFE.", "advice.hpp учит точным выборам ftl:: / ftl_sf::mt/nw/ma/os/nt для 12 категорий Module; Debug-сторож владельца ловит межпоточное использование обычных core/проверяемых SF Vector/Deque/List/HashMap/Optional одноразовыми двуязычными предупреждениями SF-LAYER-XX (core ftl::vector/ftl::sf::vector не синхронизированы; используй ftl::sf::mt::vector<T>, ftl::sf::Locked<T> или внешнюю синхронизацию); 16-байтная String и контрольные блоки указателей не охраняются автоматически; mt::Vector/mt::HashMap/Locked обходят сторож. AdviceFor/LayerOf/Hint/DescribeLayerHints; Explain(\"layers\"/\"namespaces\"); SF_REQUIRE_*/SF_ADVISE_LAYER/SF_THREAD_SAFE.")],
    [B("FTL_SAFETY_COMPILE: Rust-like compile-time profile + two sanitizer passes", "FTL_SAFETY_COMPILE: Rust-подобный compile-time профиль + два санитайзер-прохода"), T("ok", B("In tree · memory ASan+UBSan+LSan and threads TSan · 47 tests each", "В дереве · memory ASan+UBSan+LSan и threads TSan · по 47 тестов")), B("cmake -S . -B build -DFTL_SAFETY_COMPILE=ON forces SF_SAFETY_LEVEL_HARD even with AUTO, defines FTL_SAFETY_COMPILE=1 on ftl_core/ftl (config.hpp rejects non-HARD), and adds ftl_safety_compile in ALL; Tools/SafetyCompile.cmake runs two nested Debug HARD builds with ctest (47 tests each): memory pass -fsanitize=address,undefined -fno-sanitize-recover=all with leak/abort/halt options; thread pass -fsanitize=thread with halt_on_error/second_deadlock_stack. Strict warnings-as-errors/HARD/layer checks + Debug SF contracts/advisor; ftl_core release stays zero-SF.", "cmake -S . -B build -DFTL_SAFETY_COMPILE=ON принудительно включает SF_SAFETY_LEVEL_HARD даже при AUTO, определяет FTL_SAFETY_COMPILE=1 на ftl_core/ftl (config.hpp отклоняет не-HARD) и добавляет ftl_safety_compile в ALL; Tools/SafetyCompile.cmake запускает две вложенные Debug HARD сборки с ctest (по 47 тестов): memory-проход -fsanitize=address,undefined -fno-sanitize-recover=all с опциями leak/abort/halt; thread-проход -fsanitize=thread с halt_on_error/second_deadlock_stack. Строгие предупреждения-как-ошибки/HARD/проверки слоёв + Debug SF контракты/советчик; релиз ftl_core остаётся zero-SF.")],
    [B("Core console projects: Calculator and Battleship examples", "Core-консольные проекты: примеры Calculator и Battleship"), T("ok", B("In tree · Calculator 48 smoke checks · Battleship --smoke/--bench · CMake ftl_core", "В дереве · Calculator 48 smoke-проверок · Battleship --smoke/--bench · CMake ftl_core")), B("Examples/Calculator.cpp (CMake calculator → ftl_core): cold-start core-only expression calc with lexer/parser/eval + - * / % parens unary decimals variables pi/e sqrt/abs/min/max/sin/cos, column errors, REPL/history, TTY ASCII panel, --smoke 48 checks, --eval, --bench N; ~499 ns/op GCC Release; zero std/CRT, strict GCC/Clang, ASan clean. Examples/Battleship.cpp (CMake battleship → ftl_core): playable 10x10 console Battleship, fleet 5/4/3/3/2, rotation, hunt-target AI, hit/miss/sunk, show/fire/help/quit, --smoke/--bench N; zero std/CRT, ASan clean. Tests/BattleshipStl.cpp (battleship_stl) STL baseline: 5×100k games FTL 2484 ns/game (20.1 ns/shot) vs STL 4435 ns/game (35.9 ns/shot) ≈1.79×, mostly RNG; 0 hot-loop alloc both; STL assertions 4566 ns/game (+3%); code metrics FTL 929 lines/1 include/0 std:: vs STL 727 headless/8 includes/37 std::; compile 1.40s vs 0.95s; binary GC 88.8KB vs 30.4KB; honest verdict STL more compact/convenient, FTL freestanding/zero-runtime/faster.", "Examples/Calculator.cpp (CMake calculator → ftl_core): cold-start core-only калькулятор выражений с лексером/парсером/вычислителем + - * / % скобками унарными десятичными переменными pi/e sqrt/abs/min/max/sin/cos, ошибками с колонкой, REPL/историей, TTY ASCII-панелью, --smoke 48 проверок, --eval, --bench N; ~499 нс/оп GCC Release; ноль std/CRT, строгие GCC/Clang, ASan чистый. Examples/Battleship.cpp (CMake battleship → ftl_core): играбельный консольный Battleship 10x10, флот 5/4/3/3/2, поворот, hunt-target AI, hit/miss/sunk, show/fire/help/quit, --smoke/--bench N; ноль std/CRT, ASan чистый. Tests/BattleshipStl.cpp (battleship_stl) STL-база: 5×100k игр FTL 2484 нс/игру (20.1 нс/выстрел) против STL 4435 нс/игру (35.9 нс/выстрел) ≈1.79×, в основном RNG; 0 hot-loop аллокаций в обоих; STL assertions 4566 нс/игру (+3%); метрики кода FTL 929 строк/1 include/0 std:: против STL 727 headless/8 include/37 std::; компиляция 1.40 с против 0.95 с; бинарник GC 88.8 КБ против 30.4 КБ; честный вывод: STL компактнее/удобнее, FTL freestanding/без рантайма/быстрее.")],
    [B("Stress and safety comparison report: STRESS_REPORT.md", "Отчёт стресс- и safety-сравнения: STRESS_REPORT.md"), T("ok", B("In tree · 7-variant matrix · safety probe · Rust unmeasured", "В дереве · матрица 7 вариантов · safety-проба · Rust не измерен")), B("STRESS_REPORT.md compares FTL core/SF LIGHT/MEDIUM/HARD vs STL release/assertions/_GLIBCXX_DEBUG on four deterministic workloads (median ns/op entity_sim/command_parse/vector_churn/map_churn): FTL core 43.04/49.38/4.143/10.75; SF LIGHT 43.39/48.37/4.213/11.43; SF MEDIUM 46.92/49.36/7.771/20.27; SF HARD 46.60/49.32/9.696/27.97; STL release 84.11/49.54/4.157/18.55; STL assertions 88.65/50.07/4.155/18.72; STL _GLIBCXX_DEBUG 543.31/96.79/7.652/57.15. Verdict: FTL core/LIGHT faster on map/entity (1.95×/1.73× vs STL), command_parse and vector_churn near parity, SF MEDIUM/HARD cost 1.9–2.6× on churn, SF HARD faster than STL _GLIBCXX_DEBUG on 3/4 workloads (slower vector_churn 1.27×); safety matrix: SF Release soft containment logs EN/RU+sink/false and stays alive for OOB/overflow/OOM, only SF Hard diagnoses raw double-free/invalid-free (Release log+ignore, Debug trap), core/STL release UB, STL assertions/debug abort, ASan catches STL OOB but misses FTL core mmap redzones, dangling find()-> segfaults non-sanitized all variants; Rust source Tests/StressCompare.rs uncompiled/unmeasured (rustc/cargo absent). Existing benchmark tables unchanged.", "STRESS_REPORT.md сравнивает FTL core/SF LIGHT/MEDIUM/HARD против STL release/assertions/_GLIBCXX_DEBUG на четырёх детерминированных нагрузках (медианные нс/оп entity_sim/command_parse/vector_churn/map_churn): FTL core 43.04/49.38/4.143/10.75; SF LIGHT 43.39/48.37/4.213/11.43; SF MEDIUM 46.92/49.36/7.771/20.27; SF HARD 46.60/49.32/9.696/27.97; STL release 84.11/49.54/4.157/18.55; STL assertions 88.65/50.07/4.155/18.72; STL _GLIBCXX_DEBUG 543.31/96.79/7.652/57.15. Вывод: FTL core/LIGHT быстрее на map/entity (1.95×/1.73× против STL), command_parse и vector_churn около паритета, SF MEDIUM/HARD стоят 1.9–2.6× на churn, SF HARD быстрее STL _GLIBCXX_DEBUG на 3/4 нагрузках (медленнее vector_churn 1.27×); матрица безопасности: SF Release мягкое удержание пишет EN/RU+sink/false и остаётся живым для OOB/overflow/OOM, только SF Hard диагностирует сырой double-free/invalid-free (Release лог+игнор, Debug trap), core/STL release — UB, STL assertions/debug делают abort, ASan ловит STL OOB, но пропускает mmap-redzones FTL core, висячий find()-> даёт segfault в несанитизированных вариантах всех; Rust-исходник Tests/StressCompare.rs не компилировался и не измерялся (rustc/cargo отсутствуют). Существующие таблицы бенчмарков не изменены.")],
    [B("STL/CRT-free library, Examples and site server", "Библиотека, Examples и сервер сайта без STL/CRT"), T("ok", B("In tree · NoStlTest and audit_no_stl.sh jobs", "В дереве · тесты NoStlTest и audit_no_stl.sh")), B("Zero STL types and zero C++ standard headers outside Tests and opt-in Bridge/StlBridge.hpp; support headers traits/utility/limits/placement/atomic/source_location/concepts/cstr/fmt/sys; freestanding check reports zero undefined libc symbols; OS ABI calls (POSIX sockets/pthread/fork/exec/poll/ioctl/stat/mmap, guarded Win32/macOS) remain.", "Ноль STL-типов и стандартных заголовков C++ вне Tests и опционального Bridge/StlBridge.hpp; опорные заголовки traits/utility/limits/placement/atomic/source_location/concepts/cstr/fmt/sys; freestanding-проверка сообщает ноль неопределённых символов libc; вызовы ABI ОС (POSIX sockets/pthread/fork/exec/poll/ioctl/stat/mmap, закрытые guards Win32/macOS) остаются.")],
    [B("ftl::mt primitives + synchronized allocator", "Примитивы ftl::mt + синхронизированный аллокатор"), T("ok", B("In tree · tested", "В дереве · протестировано")), B("Atomics, mutexes, condition variable, semaphore, latch, barrier, OnceFlag, Thread; per-thread caches over shared slab arena.", "Атомики, мьютексы, condition variable, семафор, latch, barrier, OnceFlag, Thread; кэши на поток поверх общей арены.")],
    [B("Optional SF layer: tiers, contract engine, diagnostics, alloc, smart pointers, clock, Scheduler", "Опциональный SF-слой: уровни, движок контрактов, диагностика, alloc, умные указатели, часы, Scheduler"), T("ok", B("In tree · covered by CTest, SafetyTest, SoftContainTest and sanitizer runs", "В дереве · покрыто CTest, SafetyTest, SoftContainTest и прогонами санитайзеров")), B("SF is a crutch for prototypes, debugging and stable Release builds, separate from ftl_core: named LIGHT/MEDIUM/HARD tiers; CMake AUTO = HARD fail-fast with ftl::Trap() in Debug and MEDIUM soft containment stability in Release with EN/RU logs never compiled out, bool false, thread-local OOB sink and double-free ignored while the program stays alive; contract format [FTL-CONT-XX] tested in SafetyTest.cpp and SoftContainTest.cpp; HARD +96 B (64 B header + 32 B guard) + live registry, LIGHT/MEDIUM +0 B.", "SF — костыль для прототипов, отладки и стабильных Release-сборок, отдельно от ftl_core: именованные уровни LIGHT/MEDIUM/HARD; CMake AUTO = HARD fail-fast с ftl::Trap() в Debug и MEDIUM мягкое удержание в Release с двуязычными логами EN/RU, которые никогда не вырезаются, bool false, thread-local OOB sink и игнором double-free, пока программа остаётся живой; формат контрактов [FTL-CONT-XX] проверяется в SafetyTest.cpp и SoftContainTest.cpp; HARD +96 Б (64 Б заголовок + 32 Б канарейка) + реестр живых указателей, LIGHT/MEDIUM +0 Б.")],
    [B("Containers: core ftl:: lowercase names and optional SF checked aliases", "Контейнеры: core ftl:: с именами в нижнем регистре и опциональные проверяемые псевдонимы SF"), T("ok", B("In tree · tested", "В дереве · протестировано")), B("Core release in core/: ftl::vector, ftl::string (16 B SSO), ftl::deque, ftl::list, ftl::hashMap, ftl::optional, ftl::array, ftl::span, ftl::ringBuffer. Optional SF checked containers keep legacy Pascal names and add lowerCamel aliases vector/string/deque/list/hashMap/optional/array/span/ringBuffer/uniquePtr/sharedPtr/weakPtr plus mt::vector/string/hashMap; mt::String is 32 B.", "Core-релиз в core/: ftl::vector, ftl::string (16 Б SSO), ftl::deque, ftl::list, ftl::hashMap, ftl::optional, ftl::array, ftl::span, ftl::ringBuffer. Опциональные проверяемые контейнеры SF сохраняют старые Pascal-имена и добавляют lowerCamel-псевдонимы vector/string/deque/list/hashMap/optional/array/span/ringBuffer/uniquePtr/sharedPtr/weakPtr плюс mt::vector/string/hashMap; mt::String — 32 Б.")],
    [B("Parallel layer (parallel.hpp), basic algorithms, vectorize, entry", "Параллельный слой (parallel.hpp), базовые алгоритмы, vectorize, entry"), T("prog", B("In tree · SF layer validation continues", "В дереве · проверка SF-слоя продолжается")), B("Scheduler/parallel (ParallelFor modes, ParallelReduce, ParallelTransform, TaskGroup, Pipeline, ThreadLocal) live in the optional SF layer (ftl_sf.hpp + ftl); algorithms.hpp/vectorize.hpp/entry.hpp and basic pointer+count algorithms are core-accessible. API validation continues.", "Scheduler/parallel (режимы ParallelFor, ParallelReduce, ParallelTransform, TaskGroup, Pipeline, ThreadLocal) живут в опциональном SF-слое (ftl_sf.hpp + ftl); algorithms.hpp/vectorize.hpp/entry.hpp и базовые алгоритмы по указателю и длине доступны core. Проверка API продолжается.")],
    [B("Math modules (core, geo, simd, phys, render, noise, interp, rng)", "Модули математики (core, geo, simd, phys, render, noise, interp, rng)"), T("prog", B("In tree · tests exist, validation continues", "В дереве · тесты есть, проверка продолжается")), B("Scalar reference, explicit AVX2, runtime Simd dispatch with scalar tails; physics integrators/rigid bodies; BRDF/tonemap/SH; deterministic noise and RNG.", "Скалярный эталон, явный AVX2, runtime-диспетчер Simd со скалярными хвостами; интеграторы физики и твёрдые тела; BRDF/tonemap/SH; детерминированный шум и ГПСЧ.")],
    [B("Network foundation and sockets (core ftl::net, SF ftl::sf::net compatible)", "Сетевой фундамент и сокеты (core ftl::net, совместимость ftl::sf::net)"), T("ok", B("In tree · core ftl::net and SF layer verified on POSIX Linux", "В дереве · core ftl::net и SF-слой проверены на POSIX Linux")), B("Core ftl::net in core/network.hpp + core/reactor.hpp: buffers, ByteReader/Writer, CRC32, frames, TCP/UDP/Poll sockets, Reactor and HighloadServer without SF checks; SF ftl::sf::net compatibility layer remains; ftl::nw codec experimental. WinSock/Emscripten/lwIP branches are written but unverified here.", "Core ftl::net в core/network.hpp + core/reactor.hpp: буферы, ByteReader/Writer, CRC32, кадры, сокеты TCP/UDP/Poll, Reactor и HighloadServer без проверок SF; слой совместимости ftl::sf::net сохранён; кодек ftl::nw экспериментален. Ветки WinSock/Emscripten/lwIP написаны, но здесь не проверены.")],
    [B("Core Reactor/HighloadServer (core/reactor.hpp + core/network.hpp) and SF ftl::sf::net compatibility", "Core Reactor/HighloadServer (core/reactor.hpp + core/network.hpp) и совместимость ftl::sf::net"), T("ok", B("In tree · core ftl::net Linux epoll/io_uring/poll/select verified", "В дереве · core ftl::net Linux epoll/io_uring/poll/select проверены")), B("Core ftl::net::Reactor/HighloadServer use zero-cost static dispatch, per-worker SO_REUSEPORT/Reactor/eventfd/timers/pools, zero-copy OnData/OnFrame, pooled Send/SendFrame/AcquireOutput/CommitOutput, backpressure and stats without SF checks; SF ftl::sf::net keeps the checked compatibility facade and site server uses core ftl::net::HighloadServer. Recorded benchmark numbers are unchanged (current C10K 8w epoll 734521 RPS / io_uring 726902 RPS, auto-best 722668; previous 755243/747718), same-process loopback, one noisy host, not a guarantee; kqueue/Windows unverified; io_uring→epoll fallback branch not exercised on host.", "Core ftl::net::Reactor/HighloadServer используют zero-cost статическую диспетчеризацию, SO_REUSEPORT/Reactor/eventfd/таймеры/пулы на воркер, zero-copy OnData/OnFrame, pooled Send/SendFrame/AcquireOutput/CommitOutput, backpressure и статистику без проверок SF; ftl::sf::net сохраняет проверяемый фасад совместимости, а сервер сайта использует core ftl::net::HighloadServer. Записанные числа бенчмарков не изменены (текущий C10K 8w epoll 734521 RPS / io_uring 726902 RPS, авто-best 722668; прошлый 755243/747718), same-process loopback, один шумный хост, не гарантия; kqueue/Windows не проверены; ветка io_uring→epoll не исполнялась на хосте.")],
    [B("Packet codec (ftl::nw, network_codec.hpp)", "Пакетный кодек (ftl::nw, network_codec.hpp)"), T("prog", B("In tree · experimental protocol layer", "В дереве · экспериментальный протокольный слой")), B("WirePacket pipeline, PlainCodec, EncryptedCodec with HKDF-SHA256 directional subkeys, ChaCha20-Poly1305, sequence counter and 64-bit replay window. Not TLS; no key exchange.", "Конвейер WirePacket, PlainCodec, EncryptedCodec с направленными подключами HKDF-SHA256, ChaCha20-Poly1305, счётчиком последовательности и 64-битным окном replay. Не TLS; без обмена ключами.")],
    [B("Crypto headers and vector audit (experimental, core ftl::crypto facade)", "Заголовки криптографии и векторный аудит (экспериментально, core-фасад ftl::crypto)"), T("prog", B("In tree · core ftl::crypto facade · CryptoVectorTest 172304 checks · not independently audited", "В дереве · core-фасад ftl::crypto · CryptoVectorTest 172304 проверки · без независимого аудита")), B("core/crypto.hpp declares ftl::crypto aliases for every public primitive (SHA-2/3, BLAKE2/3, HMAC/HKDF/PBKDF2, Argon2i/d/id, ChaCha20/XChaCha20-Poly1305, AES/CTR/GCM/SIV, ASCON, SipHash, Threefish, Base64/Hex, SecureRandom); ftl::sf::* compatibility remains. Tests/CryptoVectorTest.cpp (172304 checks), Tests/crypto_reference_check.py and CRYPTO_AUDIT.md; constant-time/wipe audit does not replace external audit or hardware side-channel proof; AES-NI local registers not claimed wiped.", "core/crypto.hpp объявляет псевдонимы ftl::crypto для каждого публичного примитива (SHA-2/3, BLAKE2/3, HMAC/HKDF/PBKDF2, Argon2i/d/id, ChaCha20/XChaCha20-Poly1305, AES/CTR/GCM/SIV, ASCON, SipHash, Threefish, Base64/Hex, SecureRandom); совместимость ftl::sf::* сохранена. Tests/CryptoVectorTest.cpp (172304 проверки), Tests/crypto_reference_check.py и CRYPTO_AUDIT.md; аудит constant-time/затирания не заменяет внешний аудит и доказательство аппаратных побочных каналов; локальные регистры AES-NI не заявляются затёртыми.")],
    [B("OS abstraction, native layer ftl::nt, console, filesystem, mmap", "Абстракция ОС, нативный слой ftl::nt, консоль, ФС, mmap"), T("ok", B("In tree · POSIX Linux verified; other ports guarded", "В дереве · POSIX Linux проверен; другие порты закрыты guards")), B("ftl::os system/environment/process/dynamic_library/pipe/terminal/virtual_memory; ftl::nt raw linux_sys x86-64/aarch64 wrappers, guarded posix/win32 and portable facade Mapping/Futex/Mutex/ConditionVariable/NativeAllocator with ftl::nt::sf and ftl::sf::nt aliases; bypassing libc is not generally faster (one noisy host, measured, not a guarantee), keep ftl::mt::alloc on hot allocation paths; ftl::print/output; FileSystem/Path/File; MappedFile over POSIX mmap / Windows mapping guards.", "ftl::os system/environment/process/dynamic_library/pipe/terminal/virtual_memory; ftl::nt сырые обёртки linux_sys x86-64/aarch64, закрытые guards posix/win32 и переносимый фасад Mapping/Futex/Mutex/ConditionVariable/NativeAllocator с псевдонимами ftl::nt::sf и ftl::sf::nt; обход libc в целом не быстрее (один шумный хост, измерено, не гарантия), на горячих путях выделения оставляйте ftl::mt::alloc; ftl::print/output; FileSystem/Path/File; MappedFile поверх POSIX mmap / guards Windows.")],
    [B("Kernel/freestanding entry demo", "Демо входа ядра/freestanding"), T("prog", B("Examples/kernel + entry.hpp macros · not verified in CI", "Examples/kernel + макросы entry.hpp · не проверено в CI")), B("Standalone C++ kernel module path emits init_module/cleanup_module; loading requires matching kernel headers and a disposable test machine.", "Автономный путь C++-модуля ядра создаёт init_module/cleanup_module; для загрузки нужны подходящие заголовки ядра и одноразовая тестовая машина.")],
    [B("Graphics framework and game engine", "Графический фреймворк и игровой движок"), T("plan", B("Only in plans / experiments", "Только в планах / эксперименты")), B("No graphics framework or engine exists. Examples/MiniGame.cpp is a small experiment demo using scheduler/network/math. math/render.hpp is math helpers only.", "Графического фреймворка и движка нет. Examples/MiniGame.cpp — небольшой демо-эксперимент на scheduler/network/math. math/render.hpp — только математические помощники.")]
  ],
  progress: [
    { title: B("C++20 integration and API stabilization", "Интеграция C++20 и стабилизация API"), body: B("Validate parallel, math, network codec and OS APIs under C++20 builds, tighten contracts and error paths, then freeze surfaces where possible. Functional style and signatures may still change.", "Проверить API parallel, math, сетевого кодека и OS в сборках C++20, ужесточить контракты и пути ошибок, затем по возможности заморозить поверхности. Функциональный стиль и сигнатуры ещё могут меняться."), tags: ["parallel.hpp", "math", "network_codec.hpp", "os"] },
    { title: B("Allocator hardening and PGO", "Усиление аллокатора и PGO"), body: B("Harden the Heap and ftl::mt allocator invariants, quarantine and double-free detection; add profile-guided optimization (PGO) builds and regression thresholds for hot paths. The current allocator is tested but not yet hardened for hostile use.", "Усилить инварианты Heap и ftl::mt, карантин и обнаружение двойного освобождения; добавить сборки с профильно-управляемой оптимизацией (PGO) и пороги регрессий для горячих путей. Текущий аллокатор протестирован, но не усилен для враждебной среды."), tags: ["allocator.hpp", "mt.hpp", "PGO"] },
    { title: B("Crypto audit preparation and new primitives", "Подготовка аудита криптографии и новые примитивы"), body: B("Pursue independent review of existing primitives and add new algorithms only with vectors, constant-time review and documented limitations. No production security claims until an external audit exists.", "Добиваться независимого ревью существующих примитивов и добавлять новые алгоритмы только с векторами, проверкой constant-time и документированными ограничениями. Никаких заявлений о продуктивной безопасности до внешнего аудита."), tags: ["crypto/", "audit", "vectors"] },
    { title: B("Deeper RTOS and WASM validation", "Углублённая проверка RTOS и WASM"), body: B("Exercise FTL_ENTRY_RTOS on real RTOS toolchains, and validate Emscripten/WASM branches: socket behavior, threading constraints and a real randomness hook (SF_CRYPTO_EMSCRIPTEN_RANDOM). lwIP socket branches also need hardware validation.", "Проверить FTL_ENTRY_RTOS на реальных тулчейнах RTOS и валидировать ветки Emscripten/WASM: поведение сокетов, ограничения потоков и реальный хук случайности (SF_CRYPTO_EMSCRIPTEN_RANDOM). Ветки сокетов lwIP также нуждаются в проверке на железе."), tags: ["entry.hpp", "Emscripten", "lwIP", "RTOS"] },
    { title: B("OS port validation", "Проверка портов ОС"), body: B("Run Windows/WinSock and macOS builds, Emscripten sockets and lwIP on real targets. Today these branches are guarded and documented but not executed by CI on the Linux host.", "Проверить сборки Windows/WinSock и macOS, сокеты Emscripten и lwIP на реальных целях. Сегодня эти ветки закрыты guards и документированы, но не исполняются в CI на Linux-хосте."), tags: ["os/", "network.hpp"] },
    { title: B("Kernel and driver validation", "Проверка ядра и драйверов"), body: B("Test Examples/kernel and entry.hpp module paths against real kernel headers in a disposable VM; define validation rules for driver-facing allocation and synchronization before expanding kernel support.", "Проверить Examples/kernel и пути модуля entry.hpp с реальными заголовками ядра в одноразовой ВМ; определить правила проверки для драйверного выделения памяти и синхронизации до расширения поддержки ядра."), tags: ["Examples/kernel", "entry.hpp", "VM only"] }
  ],
  planned: [
    { title: B("Advanced algorithms", "Продвинутые алгоритмы"), body: B("Beyond the current pointer + count basic algorithms (sort, select, search, sequence transforms) toward parallel and specialized numeric/algorithm families on top of algorithms.hpp and parallel.hpp. No advanced algorithm families exist yet.", "За пределами текущих базовых алгоритмов по указателю и длине (сортировка, select, поиск, последовательные трансформации) — к параллельным и специализированным численным/алгоритмическим семействам поверх algorithms.hpp и parallel.hpp. Продвинутых семейств алгоритмов пока нет."), tags: ["algorithms.hpp", "parallel.hpp"] },
    { title: B("Hypervisors", "Гипервизоры"), body: B("Research direction only: type-1/type-2 hypervisor ideas built on the freestanding base and entry macros. There is no hypervisor code in the tree.", "Только исследовательское направление: идеи гипервизоров type-1/type-2 на freestanding-базе и макросах входа. Кода гипервизора в дереве нет."), tags: ["research", "freestanding"] },
    { title: B("Motherboard, BIOS, UEFI firmware and embedded", "Материнские платы, BIOS, UEFI-прошивки и embedded"), body: B("Firmware and embedded direction: no-CRT entry, PlatformHooks and freestanding headers are first steps. No UEFI/BIOS/board ports, boot services or firmware drivers exist yet.", "Направление прошивок и embedded: вход без CRT, PlatformHooks и freestanding-заголовки — первые шаги. Портов UEFI/BIOS/плат, загрузочных сервисов и прошивочных драйверов пока нет."), tags: ["UEFI", "BIOS", "embedded"] },
    { title: B("Kernel and driver expansion", "Расширение ядра и драйверов"), body: B("Current state is kernel module entry macros plus a demo in Examples/kernel. Planned: driver-facing framework, kernel allocation and synchronization integration, and a validation matrix. Not present yet.", "Текущее состояние — макросы входа модуля ядра и демо в Examples/kernel. В планах: драйверный фреймворк, интеграция выделения памяти и синхронизации в ядре, матрица проверки. Пока отсутствует."), tags: ["kernel", "drivers"] },
    { title: B("Network / TLS", "Сеть / TLS"), body: B("Planned: real TLS with authenticated key exchange, certificates and forward secrecy, either built on audited primitives or integrated with an audited library. Current ftl::nw is an experimental packet codec with pre-shared session keys and is explicitly not TLS.", "В планах: настоящий TLS с аутентифицированным обменом ключами, сертификатами и forward secrecy — на проверенных примитивах или через аудированную библиотеку. Текущий ftl::nw — экспериментальный пакетный кодек с заранее общим сессионным ключом и явно не TLS."), tags: ["TLS", "ftl::nw", "crypto audit first"] },
    { title: B("OS ports", "Порты ОС"), body: B("Planned: validate and finish Windows, macOS, Emscripten and lwIP backends, plus additional POSIX targets. Implementations are guarded in headers today but unverified outside Linux x86-64 usermode.", "В планах: проверить и довести бэкенды Windows, macOS, Emscripten и lwIP, а также дополнительные POSIX-цели. Реализации сегодня закрыты guards в заголовках, но не проверены вне Linux x86-64 usermode."), tags: ["Windows", "macOS", "Emscripten", "lwIP"] }
  ],
  only: [
    { title: B("Graphics framework — only in plans", "Графический фреймворк — только в планах"), body: B("Only in plans / только в планах. There is no graphics framework, renderer, scene graph, material system or shader pipeline in the tree. math/render.hpp provides BRDF, tonemapping, sRGB, spherical harmonics and sampling math helpers only; that is not a graphics engine.", "Только в планах. В дереве нет графического фреймворка, рендерера, графа сцены, системы материалов или шейдерного конвейера. math/render.hpp содержит только математические помощники BRDF, тонамаппинга, sRGB, сферических гармоник и сэмплинга — это не графический движок."), tags: ["only in plans", "gfx"] },
    { title: B("Game engine on FTL — experiments and plans", "Игровой движок на FTL — эксперименты и планы"), body: B("Experiments / plans only. Examples/MiniGame.cpp is a small local multiplayer demo that uses ftl::sf::Scheduler, network, clock and math; it is not an engine. A game engine (scenes, assets, scripting, editor, physics pipeline) is a future experiment, not a shipped subsystem.", "Только эксперименты и планы. Examples/MiniGame.cpp — небольшое локальное демо с мультиплеером на ftl::sf::Scheduler, сети, часах и математике; это не движок. Игровой движок (сцены, ассеты, скриптинг, редактор, физический конвейер) — будущий эксперимент, а не готовая подсистема."), tags: ["experiment", "Examples/MiniGame.cpp"] }
  ],
  community: [
    { title: B("Reproducible failures shape order", "Воспроизводимые сбои определяют порядок"), body: B("A failing test with exact flags, host and output moves work ahead of untested wish-list items. Reports without reproduction steps are still read but cannot be prioritized.", "Падающий тест с точными флагами, хостом и выводом продвигает работу вперёд списка непроверенных пожеланий. Отчёты без шагов воспроизведения тоже читаются, но не могут быть приоритетными.") },
    { title: B("Benchmark claims must survive reruns", "Заявления о бенчмарках должны переживать перезапуск"), body: B("Any speed claim can be challenged with a reproducible run on another host. Current-run drift in crypto, SSO and pool startup is treated as data, not silenced.", "Любое заявление о скорости можно оспорить воспроизводимым прогоном на другом хосте. Расхождение текущего прогона в криптографии, SSO и старте пула считается данными, а не замалчивается.") },
    { title: B("Crypto skepticism is expected", "Скепсис к криптографии ожидаем"), body: B("Reports about missing audit, constant-time concerns or protocol gaps are prioritized before adding new crypto features. TLS stays planned until audited foundations exist.", "Сообщения об отсутствии аудита, вопросах constant-time или пробелах протокола приоритетнее добавления новых крипто-возможностей. TLS остаётся в планах до появления проверенных основ.") }
  ]
};

const COMMUNITY = {
  steps: [
    {
      title: B("Configure core (ftl_core) and optional SF (ftl) targets for Debug or Release", "Настройте core (ftl_core) и опциональный SF (ftl) для Debug или Release"),
      text: B("CMake builds ftl_core (core release: ftl.hpp, no SF sources or SF compile definitions) and ftl (optional SF layer: ftl_sf.hpp; AUTO selects HARD fail-fast with bilingual diagnostics + ftl::Trap() in Debug and MEDIUM soft containment stability in Release — EN/RU logs, bool false, thread-local OOB sink, double-free ignored, program stays alive). Optional override: -DSF_SAFETY_LEVEL=LIGHT|MEDIUM|HARD (HIGH alias HARD); invalid values fail configure. SF is a crutch for prototypes, debugging and stable Release builds, not part of ftl_core.", "CMake собирает ftl_core (core-релиз: ftl.hpp, без SF-исходников и SF-define) и ftl (опциональный SF-слой: ftl_sf.hpp; AUTO выбирает HARD fail-fast с двуязычной диагностикой + ftl::Trap() в Debug и MEDIUM мягкое удержание в Release — логи EN/RU, bool false, thread-local OOB sink, double-free игнорируется, программа остаётся живой). Необязательное переопределение: -DSF_SAFETY_LEVEL=LIGHT|MEDIUM|HARD (HIGH псевдоним HARD); неверные значения роняют конфигурацию. SF — костыль для прототипов, отладки и стабильных Release-сборок, а не часть ftl_core."),
      code: "cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug \\\n    -DFTL_BUILD_TESTS=ON -DFTL_BUILD_EXAMPLES=ON\ncmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release \\\n    -DFTL_BUILD_TESTS=ON -DFTL_BUILD_BENCHMARKS=ON -DFTL_BUILD_EXAMPLES=ON"
    },
    {
      title: B("Build and run CTest", "Соберите и запустите CTest"),
      text: B("Report the first failing target with the exact command and full output; later failures may be cascades. The suite includes Tests/NoStlTest.cpp, Tests/audit_no_stl.sh, core_containers_test/core_network_test/core_crypto_test, core_no_sf_audit (Tests/audit_core_no_sf.sh) and the SF SafetyTest/SoftContainTest checks.", "Сообщите первую падающую цель с точной командой и полным выводом; последующие падения могут быть следствием. Набор включает Tests/NoStlTest.cpp, Tests/audit_no_stl.sh, core_containers_test/core_network_test/core_crypto_test, core_no_sf_audit (Tests/audit_core_no_sf.sh) и проверки SF SafetyTest/SoftContainTest."),
      code: "cmake --build build -j\nctest --test-dir build --output-on-failure\ncmake --build build-release -j\nctest --test-dir build-release --output-on-failure"
    },
    {
      title: B("Run sanitizers or FTL_SAFETY_COMPILE memory+thread passes", "Запустите санитайзеры или FTL_SAFETY_COMPILE memory+thread проходы"),
      text: B("Preferred strict profile: -DFTL_SAFETY_COMPILE=ON forces SF_SAFETY_LEVEL_HARD even with AUTO, defines FTL_SAFETY_COMPILE=1 on ftl_core/ftl, and adds ftl_safety_compile in ALL. Tools/SafetyCompile.cmake runs two nested Debug HARD builds with ctest (47 tests each): memory pass ASan+UBSan+LSan (-fsanitize=address,undefined -fno-sanitize-recover=all, ASAN_OPTIONS detect_leaks=1:abort_on_error=1, UBSAN_OPTIONS halt_on_error=1:print_stacktrace=1) and threads pass TSan (-fsanitize=thread, TSAN_OPTIONS halt_on_error=1:second_deadlock_stack=1). Compile-time -Werror/HARD/layer checks plus Debug SF contracts/advisor catch the rest; core ftl_core release stays zero-SF. Manual ASan and TSan builds remain available below.", "Предпочтительный строгий профиль: -DFTL_SAFETY_COMPILE=ON включает SF_SAFETY_LEVEL_HARD даже при AUTO, определяет FTL_SAFETY_COMPILE=1 на ftl_core/ftl и добавляет ftl_safety_compile в ALL. Tools/SafetyCompile.cmake запускает две вложенные Debug HARD сборки с ctest (по 47 тестов): memory-проход ASan+UBSan+LSan (-fsanitize=address,undefined -fno-sanitize-recover=all, ASAN_OPTIONS detect_leaks=1:abort_on_error=1, UBSAN_OPTIONS halt_on_error=1:print_stacktrace=1) и thread-проход TSan (-fsanitize=thread, TSAN_OPTIONS halt_on_error=1:second_deadlock_stack=1). Compile-time -Werror/HARD/проверки слоёв плюс Debug SF контракты/советчик ловят остальное; релиз ftl_core остаётся zero-SF. Ручные ASan и TSan сборки ниже также доступны."),
      code: "cmake -S . -B build-safety -DFTL_SAFETY_COMPILE=ON\ncmake --build build-safety -j\ncmake --build build-safety --target ftl_safety_compile\n\ncmake -S . -B build-asan -DCMAKE_BUILD_TYPE=Debug \\\n    -DFTL_ENABLE_SANITIZERS=ON -DFTL_BUILD_TESTS=ON\ncmake --build build-asan -j\nctest --test-dir build-asan --output-on-failure\n\ncmake -S . -B build-tsan -DCMAKE_BUILD_TYPE=Debug \\\n    -DFTL_BUILD_TESTS=ON \\\n    -DCMAKE_CXX_FLAGS=\"-fsanitize=thread -O1 -g -fno-omit-frame-pointer\" \\\n    -DCMAKE_EXE_LINKER_FLAGS=\"-fsanitize=thread\"\ncmake --build build-tsan -j\nctest --test-dir build-tsan --output-on-failure"
    },
    {
      title: B("Run benchmarks, Calculator/Battleship smoke checks and optional stress harness", "Запустите бенчмарки, smoke-проверки Calculator/Battleship и опциональный stress-стенд"),
      text: B("Close background load, note CPU model, core count, compiler and flags. Run several times and report best-of-N and spread. Binary paths are ./build-release/<target> for single-config generators; nt_bench measures the native layer, reactor_bench measures highload reactor cases (same-process loopback, one noisy host, measured, not a guarantee), calculator/battleship are core-only examples (--smoke/--eval/--bench) and battleship_stl is the STL baseline for the 5×100k-game comparison; STRESS_REPORT.md documents the 7-variant stress/safety matrix with honest caveats and unmeasured Rust source. Recorded site benchmarks predate the core/SF split and came from the full SF build; no separate core-only measurements are claimed, and existing benchmark values are unchanged.", "Закройте фоновую нагрузку, зафиксируйте модель CPU, число ядер, компилятор и флаги. Запустите несколько раз и сообщите best-of-N и разброс. Пути бинарников — ./build-release/<target> для одноконфигурационных генераторов; nt_bench измеряет нативный слой, reactor_bench — кейсы highload-реактора (same-process loopback, один шумный хост, измерено, не гарантия), calculator/battleship — core-примеры (--smoke/--eval/--bench), а battleship_stl — STL-база для сравнения 5×100k игр; STRESS_REPORT.md документирует матрицу stress/safety из 7 вариантов с честными оговорками и неизмеренным Rust-исходником. Записанные бенчмарки сайта сделаны до разделения на core/SF на полной SF-сборке; отдельных замеров только core не заявляется, существующие значения бенчмарков не изменены."),
      code: "./build-release/parallel_bench\n./build-release/framework_bench\n./build-release/math_bench\n./build-release/algorithms_bench\n./build-release/nt_bench\n./build-release/reactor_bench\n./build-release/calculator --smoke\n./build-release/calculator --eval \"2 + 3 * sqrt(16)\"\n./build-release/calculator --bench 500000\n./build-release/battleship --smoke\n./build-release/battleship --bench 100000\n./build-release/battleship_stl --bench 100000"
    },
    {
      title: B("Build the kernel module demo", "Соберите демо-модуль ядра"),
      text: B("Examples/kernel builds a freestanding C++ kernel module via entry.hpp and needs kernel headers for the running kernel. Load only in a disposable VM; loading is not covered by host CI.", "Examples/kernel собирает freestanding C++ модуль ядра через entry.hpp и требует заголовки ядра текущей системы. Загружайте только в одноразовой ВМ; загрузка не покрыта CI хоста."),
      code: "make -C Examples/kernel\nmake -C Examples/kernel clean"
    },
    {
      title: B("Core-only direct compile or CMake targets ftl_core / ftl", "Прямая core-компиляция или цели CMake ftl_core / ftl"),
      text: B("Core release apps include ftl.hpp and link ftl_core: the minimal core probe in Tests/audit_core_no_sf.sh compiles only allocator.cpp and mt.cpp; add needed core OS/console/filesystem/mmap sources as the app requires. CMake target ftl_core carries no SF compile definitions or sources; target ftl adds the optional SF layer (ftl_sf.hpp) for checked containers, contracts, diagnostics and Scheduler/parallel. Run sh Tests/audit_core_no_sf.sh to verify zero forbidden SF headers in the core dependency graph and zero SF symbols.", "Core-приложения включают ftl.hpp и линкуют ftl_core: минимальная core-проба в Tests/audit_core_no_sf.sh компилирует только allocator.cpp и mt.cpp; добавляйте нужные core-исходники OS/console/filesystem/mmap по потребности. Цель CMake ftl_core не несёт SF-define и SF-исходников; цель ftl добавляет опциональный SF-слой (ftl_sf.hpp) для проверяемых контейнеров, контрактов, диагностики и Scheduler/parallel. Запустите sh Tests/audit_core_no_sf.sh, чтобы проверить ноль запрещённых SF-заголовков в графе зависимостей core и ноль SF-символов."),
      code: "cmake --build build-release --target ftl_core\ncmake --build build-release --target ftl\nsh Tests/audit_core_no_sf.sh\ng++ -std=c++20 -O2 -DNDEBUG -fno-exceptions -fno-rtti \\\n  -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow \\\n  -Wcast-align -Wdouble-promotion -Wformat=2 -Werror -I. \\\n  allocator.cpp mt.cpp your_core_app.cpp -pthread -ldl"
    }
  ],
  report: [
    [B("Build failure", "Падение сборки"), B("Compiler and version, OS, full CMake/compile flags, safety level, complete error output.", "Компилятор и версия, ОС, полные флаги CMake/компиляции, уровень безопасности, полный текст ошибки.")],
    [B("Test failure", "Падение теста"), B("Test name, build type and safety tier (LIGHT/MEDIUM/HARD), sanitizer, exact command and output.", "Имя теста, тип сборки и уровень безопасности (LIGHT/MEDIUM/HARD), санитайзер, точная команда и вывод.")],
    [B("Sanitizer report", "Отчёт санитайзера"), B("Full ASan/UBSan/TSan stack trace, build flags, minimal reproduction snippet if possible.", "Полная трасса ASan/UBSan/TSan, флаги сборки, минимальный воспроизводящий сниппет, если возможно.")],
    [B("Benchmark dispute", "Спор о бенчмарке"), B("CPU model, cores/threads, pinning, compiler, build flags, number of runs, best-of-N and spread.", "Модель CPU, ядра/потоки, закрепление, компилятор, флаги сборки, число прогонов, best-of-N и разброс.")],
    [B("API roast or docs error", "Критика API или ошибка в доках"), B("Header or page, what is wrong or risky, expected vs actual, suggested fix.", "Заголовок или страница, что не так или рискованно, ожидаемое и фактическое, предложение исправления.")],
    [B("Crypto or protocol concern", "Замечание по криптографии или протоколу"), B("The gap or failing vector. Never paste real secrets, private keys or production traffic.", "Пробел или падающий вектор. Никогда не вставляйте реальные секреты, приватные ключи или продуктивный трафик.")]
  ],
  status: [
    [B("Verification host", "Проверочный хост"), T("ok", B("Linux x86-64 usermode", "Linux x86-64 usermode")), B("Tests and benchmarks executed here with GCC 16.2 / Clang 23. Windows, macOS, Emscripten, lwIP, kernel and RTOS paths are unverified.", "Тесты и бенчмарки исполнялись здесь с GCC 16.2 / Clang 23. Пути Windows, macOS, Emscripten, lwIP, ядра и RTOS не проверены.")],
    [B("Safety levels", "Уровни безопасности"), T("ok", B("Named LIGHT / MEDIUM / HARD tiers (optional SF layer)", "Именованные уровни LIGHT / MEDIUM / HARD (опциональный SF-слой)")), B("SF is an optional crutch (ftl_sf.hpp + ftl), not ftl_core: core ftl.hpp + ftl_core has zero SF checks/contracts/logs. CMake AUTO = HARD fail-fast in Debug and MEDIUM soft containment stability in Release; contract diagnostics/logs are bilingual EN/RU and never compiled out for active tiers; Release keeps the program alive with bool false, thread-local OOB sink and ignored double-free. Debug and sanitizer builds are recommended before reporting memory bugs.", "SF — опциональный костыль (ftl_sf.hpp + ftl), а не ftl_core: core ftl.hpp + ftl_core не содержит проверок/контрактов/логов SF. CMake AUTO = HARD fail-fast в Debug и MEDIUM мягкое удержание в Release; диагностика/логи контрактов двуязычны EN/RU и никогда не вырезаются для активных уровней; Release оставляет программу живой через bool false, thread-local OOB sink и игнор double-free. Перед отчётами о памяти рекомендуются debug- и sanitizer-сборки.")],
    [B("Core release", "Core-релиз"), T("ok", B("ftl.hpp + ftl_core · zero SF headers/checks/logs", "ftl.hpp + ftl_core · ноль SF-заголовков/проверок/логов")), B("Pure ftl:: release path with lowercase-first containers (ftl::vector/string/deque/list/hashMap), core ftl::net network/reactor, ftl::crypto facade, conv/random/time returning ftl::string, algorithms, math and OS; CMake ftl_core has no SF sources or compile definitions. Tests/CoreContainersTest.cpp, CoreNetworkTest.cpp, CoreCryptoTest.cpp and Tests/audit_core_no_sf.sh check the boundary (zero forbidden SF headers, probe links only allocator.cpp/mt.cpp with zero SF symbols).", "Чистый релизный путь ftl:: с контейнерами в нижнем регистре (ftl::vector/string/deque/list/hashMap), core-сетью/реактором ftl::net, фасадом ftl::crypto, conv/random/time с возвратом ftl::string, алгоритмами, математикой и ОС; у CMake-цели ftl_core нет SF-исходников и define. Tests/CoreContainersTest.cpp, CoreNetworkTest.cpp, CoreCryptoTest.cpp и Tests/audit_core_no_sf.sh проверяют границу (ноль запрещённых SF-заголовков, проба линкует только allocator.cpp/mt.cpp с нулём SF-символов).")],
    [B("SF layer and build profile", "Слои SF и профиль сборки"), T("ok", B("Debug SF · SF-LAYER-01..12 · 12 module categories · FTL_SAFETY_COMPILE ON", "Debug SF · SF-LAYER-01..12 · 12 категорий модулей · FTL_SAFETY_COMPILE ON")), B("advice.hpp catches wrong plain/checked container usage across threads with one-time bilingual SF-LAYER-XX guidance and exposes AdviceFor/LayerOf/Hint/DescribeLayerHints for all 12 categories; 16-byte String and pointer control blocks are not auto-guarded and Release compiles guard/hint out. FTL_SAFETY_COMPILE=ON forces SF_SAFETY_LEVEL_HARD, defines FTL_SAFETY_COMPILE=1 on ftl_core/ftl and adds ftl_safety_compile (ALL) running nested Debug HARD memory ASan+UBSan+LSan and threads TSan builds, 47 tests each; core ftl_core stays zero-SF.", "advice.hpp ловит неверное использование обычных/проверяемых контейнеров между потоками одноразовыми двуязычными подсказками SF-LAYER-XX и даёт AdviceFor/LayerOf/Hint/DescribeLayerHints для всех 12 категорий; 16-байтная String и контрольные блоки указателей не охраняются автоматически, а Release вырезает сторож/подсказки. FTL_SAFETY_COMPILE=ON включает SF_SAFETY_LEVEL_HARD, определяет FTL_SAFETY_COMPILE=1 на ftl_core/ftl и добавляет ftl_safety_compile (ALL) с вложенными Debug HARD memory ASan+UBSan+LSan и threads TSan сборками, по 47 тестов; core ftl_core остаётся zero-SF.")],
    [B("Projects and stress report", "Проекты и стресс-отчёт"), T("ok", B("Calculator/Battleship core-only · battleship_stl baseline · STRESS_REPORT.md", "Calculator/Battleship только core · база battleship_stl · STRESS_REPORT.md")), B("Examples/Calculator.cpp and Examples/Battleship.cpp are core-only zero-std/CRT examples (CMake targets calculator/battleship → ftl_core); Calculator --smoke 48 checks, ~499 ns/op GCC Release; Battleship --smoke/--bench N, FTL 2484 ns/game vs STL 4435 ns/game ≈1.79× (mostly RNG), STL assertions 4566 ns/game (+3%), 0 hot-loop allocations both, code metrics FTL 929 lines/1 include/0 std:: vs STL 727 headless/8 includes/37 std::, compile 1.40s vs 0.95s, binary GC 88.8KB vs 30.4KB. STRESS_REPORT.md compares FTL core/SF tiers vs STL/hardened STL with safety probes; Rust source uncompiled/unmeasured (rustc/cargo absent); existing benchmark tables unchanged.", "Examples/Calculator.cpp и Examples/Battleship.cpp — core-примеры без std/CRT (CMake цели calculator/battleship → ftl_core); Calculator --smoke 48 проверок, ~499 нс/оп GCC Release; Battleship --smoke/--bench N, FTL 2484 нс/игру против STL 4435 нс/игру ≈1.79× (в основном RNG), STL assertions 4566 нс/игру (+3%), 0 hot-loop аллокаций в обоих, метрики кода FTL 929 строк/1 include/0 std:: против STL 727 headless/8 include/37 std::, компиляция 1.40 с против 0.95 с, бинарник GC 88.8 КБ против 30.4 КБ. STRESS_REPORT.md сравнивает FTL core/SF-уровни против STL/усиленного STL с safety-пробами; Rust-исходник не компилировался и не измерялся (rustc/cargo отсутствуют); существующие таблицы бенчмарков не изменены.")],
    [B("Crypto", "Криптография"), T("prog", B("Experimental · core ftl::crypto facade · unaudited", "Экспериментально · core-фасад ftl::crypto · без аудита")), B("core/crypto.hpp declares ftl::crypto aliases for all public primitives while ftl::sf::* compatibility remains. Vectors and tamper tests exist (CryptoVectorTest 172304 checks, CRYPTO_AUDIT.md); no independent audit, hardware side-channel proof or AES-NI register wipe guarantee. Not for production TLS, certificates or long-term secrets.", "core/crypto.hpp объявляет псевдонимы ftl::crypto для всей публичной криптографии, совместимость ftl::sf::* сохранена. Векторы и тесты подмены есть (CryptoVectorTest 172304 проверки, CRYPTO_AUDIT.md); независимого аудита, доказательства аппаратных побочных каналов и гарантии затирания регистров AES-NI нет. Не для продуктивного TLS, сертификатов или долгосрочных секретов.")],
    [B("Network codec", "Сетевой кодек"), T("prog", B("Experimental protocol layer", "Экспериментальный протокольный слой")), B("ChaCha20-Poly1305 with HKDF directional subkeys and 64-bit replay window; no key exchange or certificates, not TLS.", "ChaCha20-Poly1305 с направленными подключами HKDF и 64-битным окном replay; без обмена ключами и сертификатов, не TLS.")],
    [B("Reactor and HighloadServer", "Реактор и HighloadServer"), T("ok", B("Core ftl::net (core/reactor.hpp + core/network.hpp) · SF ftl::sf::net compatibility · kqueue/Windows guarded", "Core ftl::net (core/reactor.hpp + core/network.hpp) · совместимость ftl::sf::net · kqueue/Windows закрыты guards")), B("Core release ftl::net::Reactor/HighloadServer use zero-cost static dispatch, per-worker SO_REUSEPORT/Reactor/eventfd/timers/pools, zero-copy OnData/OnFrame and pooled Send/SendFrame without SF checks; SF ftl::sf::net keeps the checked compatibility facade and site server uses core ftl::net::HighloadServer. Same-process loopback benchmark (one noisy host, run-to-run variance, not a guarantee): recorded current C10K 8w epoll 734521 RPS / io_uring 726902 RPS (auto-best 722668), p99 17.1–17.4 µs; previous run 755243/747718; numbers unchanged and taken before the split on the full SF build. io_uring→epoll fallback branch not exercised on host.", "Core-релиз ftl::net::Reactor/HighloadServer использует zero-cost статическую диспетчеризацию, SO_REUSEPORT/Reactor/eventfd/таймеры/пулы на воркер, zero-copy OnData/OnFrame и pooled Send/SendFrame без проверок SF; ftl::sf::net сохраняет проверяемый фасад совместимости, а сервер сайта использует core ftl::net::HighloadServer. Same-process loopback-бенчмарк (один шумный хост, разброс между прогонами, не гарантия): записанный текущий C10K 8w epoll 734521 RPS / io_uring 726902 RPS (авто-best 722668), p99 17.1–17.4 µs; прошлый прогон 755243/747718; числа не менялись и сняты до разделения на полной SF-сборке. Ветка io_uring→epoll не исполнялась на хосте.")],
    [B("Kernel / RTOS entry", "Вход ядра / RTOS"), T("prog", B("In tree · not verified in CI", "В дереве · не проверено в CI")), B("entry.hpp macros and Examples/kernel exist; module loading and RTOS startup require dedicated hardware or a disposable VM.", "Макросы entry.hpp и Examples/kernel есть; загрузка модуля и старт RTOS требуют отдельного железа или одноразовой ВМ.")],
    [B("API stability", "Стабильность API"), T("prog", B("Beta v0.5.1-beta", "Бета v0.5.1-beta")), B("Parallel, math, highload/reactor, codec, OS, crypto and prototype APIs may change without compatibility shims while validation continues.", "Поверхности parallel, math, highload/reactor, codec, OS, crypto и прототипных API могут меняться без слоёв совместимости, пока идёт проверка.")],
  ],
  claims: [
    [B("ftl::string and ftl::sf::String are 16 bytes; ftl::sf::mt::String is 32 bytes", "ftl::string и ftl::sf::String — 16 байт; ftl::sf::mt::String — 32 байта"), B("Static assertions in core/string.hpp and string.hpp; Containers chapter of Docs.", "Статические проверки в core/string.hpp и string.hpp; глава «Контейнеры» в Документации."), B("Compile a core or SF program that prints sizeof/alignof for ftl::string, ftl::sf::String and ftl::sf::mt::String.", "Скомпилируйте core- или SF-программу, печатающую sizeof/alignof для ftl::string, ftl::sf::String и ftl::sf::mt::String.")],
    [B("Core release path excludes SF headers, contracts and logs", "Core-релизный путь не содержит SF-заголовков, контрактов и логов"), B("ftl.hpp core umbrella, core/containers.hpp, core/network.hpp, core/reactor.hpp, core/crypto.hpp, CMake target ftl_core without SF sources/defines; Tests/audit_core_no_sf.sh checks forbidden SF headers in -M output and zero SF symbols in a probe linked only with allocator.cpp/mt.cpp; CoreContainersTest, CoreNetworkTest, CoreCryptoTest cover the core path.", "Core-зонтик ftl.hpp, core/containers.hpp, core/network.hpp, core/reactor.hpp, core/crypto.hpp, цель CMake ftl_core без SF-исходников/define; Tests/audit_core_no_sf.sh проверяет запрещённые SF-заголовки в выводе -M и ноль SF-символов в пробе, слинкованной только с allocator.cpp/mt.cpp; CoreContainersTest, CoreNetworkTest, CoreCryptoTest покрывают core-путь."), B("Run sh Tests/audit_core_no_sf.sh and ctest -R core; report any SF header in the core dependency graph or SF symbol in the probe.", "Запустите sh Tests/audit_core_no_sf.sh и ctest -R core; сообщите о любом SF-заголовке в графе зависимостей core или SF-символе в пробе.")],    [B("Release SF soft containment keeps the program alive", "Мягкое удержание Release SF оставляет программу живой"), B("config.hpp, contract.hpp, alloc.hpp, container headers and Tests/SoftContainTest.cpp; Release logs EN/RU and returns false, routes operator[] OOB to thread-local sink and ignores double-free without crashing.", "config.hpp, contract.hpp, alloc.hpp, заголовки контейнеров и Tests/SoftContainTest.cpp; Release пишет EN/RU и возвращает false, уводит OOB operator[] в thread-local sink и игнорирует double-free без падения."), B("Build Release with NDEBUG, run soft_contain_test and inspect tests for OOB sink, failed bool ops and double-free; report any crash or silent success.", "Соберите Release с NDEBUG, запустите soft_contain_test и проверьте тесты OOB sink, неуспешных bool-операций и double-free; сообщите о падении или молчаливом успехе.")],
    [B("HARD allocator adds 64 B header + 32 B guard (+96 B) + live registry", "HARD-аллокатор добавляет 64 Б заголовок + 32 Б канарейку (+96 Б) и реестр живых указателей"), B("alloc.hpp HeavyAllocHeader, kHeavyGuardBytes; LIGHT/MEDIUM +0 B metadata; SF chapter of Docs.", "alloc.hpp HeavyAllocHeader, kHeavyGuardBytes; LIGHT/MEDIUM +0 Б метаданных; глава SF в Документации."), B("Build at HARD and inspect source or measure per-allocation footprint.", "Соберите на HARD и проверьте исходники или замерьте размер выделения.")],
    [B("Parallel layer is bounded and returns backpressure", "Параллельный слой ограничен и возвращает backpressure"), B("Scheduler queue, TaskGroup, Pipeline and internal bounded queues in parallel.hpp / scheduler.hpp.", "Очередь Scheduler, TaskGroup, Pipeline и внутренние ограниченные очереди в parallel.hpp / scheduler.hpp."), B("Run saturation cases from Tests/ParallelTest.cpp and send failing traces.", "Запустите случаи насыщения из Tests/ParallelTest.cpp и пришлите падающие трассы.")],
    [B("Crypto is experimental and not TLS", "Криптография экспериментальна и не TLS"), B("crypto headers, network_codec.hpp security caveat, CRYPTO_AUDIT.md and community beta notice.", "Заголовки crypto, предупреждение в network_codec.hpp, CRYPTO_AUDIT.md и уведомление о бете здесь."), B("Read the headers and codec docs; report any claim that suggests production TLS safety.", "Прочитайте заголовки и доки кодека; сообщите об утверждении, намекающем на продуктивную безопасность TLS.")],
    [B("Benchmarks are one-host, noisy, best-of-N", "Бенчмарки — один хост, шум, best-of-N"), B("Benchmarks tables, current vs previous drift, methodology section.", "Таблицы бенчмарков, расхождение текущего и прежнего, раздел методики."), B("Rebuild with -DFTL_BUILD_BENCHMARKS=ON and rerun on your machine; send the numbers.", "Пересоберите с -DFTL_BUILD_BENCHMARKS=ON и перезапустите на своей машине; пришлите числа.")],
    [B("Graphics framework and game engine are not shipped", "Графический фреймворк и игровой движок не выпущены"), B("Roadmap only-in-plans section and module status table.", "Раздел «Только в планах» и таблица статуса модулей."), B("Search the tree: only math/render.hpp helpers and Examples/MiniGame.cpp exist.", "Проверьте дерево: есть только помощники math/render.hpp и Examples/MiniGame.cpp.")],
    [B("Optional SF contract engine logs bilingual EN/RU in Debug and Release and soft-contains in Release", "Опциональный SF-движок контрактов пишет двуязычный EN/RU в Debug и Release и мягко удерживает ошибку в Release"), B("contract.hpp, Tests/SafetyTest.cpp, Tests/SoftContainTest.cpp, sf.contract docs page; format file:line:col: error: [FTL-CONT-XX] EN: ... | RU: ... | expr: ... | FIX: ...; core ftl.hpp + ftl_core excludes the contract engine. Release keeps the process alive with EN/RU logs and soft returns.", "contract.hpp, Tests/SafetyTest.cpp, Tests/SoftContainTest.cpp, страница sf.contract; формат file:line:col: error: [FTL-CONT-XX] EN: ... | RU: ... | expr: ... | FIX: ...; core ftl.hpp + ftl_core исключает движок контрактов. Release оставляет процесс живым через логи EN/RU и мягкие возвраты."), B("Build debug and release SF targets, run safety_test and soft_contain_test; inspect captured diagnostics and child trap/containment results.", "Соберите debug- и release-цели SF, запустите safety_test и soft_contain_test; проверьте перехваченную диагностику и результаты trap/удержания в дочерних процессах.")],
    [B("Debug SF layer advisor warns once per category and Release compiles it out", "Debug SF советчик слоёв предупреждает один раз на категорию, а Release вырезает его"), B("advice.hpp, checks.hpp, Tests/LayerAdviceTest.cpp, sf.layers docs page: SF-LAYER-01..12 tables; Debug owner field detects cross-thread plain/checked Vector/Deque/List/HashMap/Optional; 16-byte String and pointer control blocks exempt; mt::Vector/mt::HashMap/Locked bypass; Release no guard/hint.", "advice.hpp, checks.hpp, Tests/LayerAdviceTest.cpp, страница sf.layers: таблицы SF-LAYER-01..12; Debug-поле владельца ловит межпоточный доступ к обычным/проверяемым Vector/Deque/List/HashMap/Optional; 16-байтная String и контрольные блоки указателей исключены; mt::Vector/mt::HashMap/Locked обходят; в Release нет сторожа/подсказок."), B("Run layer_advice_test in Debug and Release (ctest -R layer_advice_test); inspect one-time SF-LAYER warning and Explain(\"layers\"/\"namespaces\").", "Запустите layer_advice_test в Debug и Release (ctest -R layer_advice_test); проверьте одноразовое предупреждение SF-LAYER и Explain(\"layers\"/\"namespaces\").")],
    [B("FTL_SAFETY_COMPILE runs two nested Debug HARD sanitizer passes with 47 tests each", "FTL_SAFETY_COMPILE запускает два вложенных Debug HARD санитайзер-прохода по 47 тестов"), B("CMakeLists.txt FTL_SAFETY_COMPILE option; config.hpp errors if SF level != HARD; Tools/SafetyCompile.cmake memory ASan+UBSan+LSan and threads TSan nested builds with ASAN_OPTIONS/UBSAN_OPTIONS/TSAN_OPTIONS; README.md build section; base.core_release/sf.config docs pages.", "Опция CMakeLists.txt FTL_SAFETY_COMPILE; config.hpp даёт ошибку при SF level != HARD; Tools/SafetyCompile.cmake вложенные memory ASan+UBSan+LSan и threads TSan сборки с ASAN_OPTIONS/UBSAN_OPTIONS/TSAN_OPTIONS; раздел сборки README.md; страницы base.core_release/sf.config."), B("Configure with -DFTL_SAFETY_COMPILE=ON, build ftl_safety_compile and report any failed pass/test output or sanitizer trace.", "Настройте с -DFTL_SAFETY_COMPILE=ON, соберите ftl_safety_compile и сообщите о падении прохода/теста или трассе санитайзера.")],
    [B("Core examples and STRESS_REPORT.md are reproducible with honest caveats", "Core-примеры и STRESS_REPORT.md воспроизводимы с честными оговорками"), B("Examples/Calculator.cpp, Examples/Battleship.cpp, Tests/BattleshipStl.cpp, Tests/StressCompare.cpp, Tests/StressSafetyProbe.cpp, Tests/StressCompare.rs, STRESS_REPORT.md; CMake targets calculator/battleship/battleship_stl; 47 CTest targets.", "Examples/Calculator.cpp, Examples/Battleship.cpp, Tests/BattleshipStl.cpp, Tests/StressCompare.cpp, Tests/StressSafetyProbe.cpp, Tests/StressCompare.rs, STRESS_REPORT.md; цели CMake calculator/battleship/battleship_stl; 47 CTest-цели."), B("Build targets calculator/battleship/battleship_stl, run --smoke and --bench, rerun stress variants on your host and report discrepancies; note Rust source is uncompiled/unmeasured and existing benchmarks are unchanged.", "Соберите цели calculator/battleship/battleship_stl, запустите --smoke и --bench, перемерьте stress-варианты на своём хосте и сообщите о расхождениях; учтите, что Rust-исходник не компилировался/не измерялся, а существующие бенчмарки не изменены.")],
    [B("Library and apps outside Tests and Bridge are STL/CRT-free", "Библиотека и приложения вне Tests и Bridge свободны от STL/CRT"), B("Tests/NoStlTest.cpp and Tests/audit_no_stl.sh; zero undefined libc symbols in the freestanding core object; library, Examples and site/server.cpp use no STL/C++ standard headers (only Tests and opt-in Bridge/StlBridge.hpp may use std); OS ABI calls remain POSIX/Win32/macOS.", "Tests/NoStlTest.cpp и Tests/audit_no_stl.sh; ноль неопределённых символов libc во freestanding-объекте ядра; библиотека, Examples и site/server.cpp не используют STL/стандартные заголовки C++ (std допускается только в Tests и опциональном Bridge/StlBridge.hpp); вызовы ABI ОС остаются POSIX/Win32/macOS."), B("Run ctest -R no_stl and sh Tests/audit_no_stl.sh; inspect headers and sources.", "Запустите ctest -R no_stl и sh Tests/audit_no_stl.sh; проверьте заголовки и исходники.")],
    [B("ftl::nt bypassing libc is not generally faster", "Обход libc через ftl::nt в целом не быстрее"), B("Tests/NtBench.cpp, os.nt docs page and the native benchmark table: gettid ~211 vs ~227 ns (~7% faster raw), clock_gettime ~266.75 vs ~15.54 ns (~17.16× slower raw), mmap within noise, NativeAllocator ~19.5–19.9 ns vs ftl::mt::alloc 2.59–2.95 ns on small blocks; one noisy host, measured, not a guarantee.", "Tests/NtBench.cpp, страница os.nt и таблица нативного бенчмарка: gettid ~211 против ~227 нс (~7% быстрее сырой), clock_gettime ~266.75 против ~15.54 нс (~17.16× медленнее сырой), mmap в пределах шума, NativeAllocator ~19.5–19.9 нс против 2.59–2.95 нс у ftl::mt::alloc на малых блоках; один шумный хост, измерено, не гарантия."), B("Rebuild with -DFTL_BUILD_BENCHMARKS=ON and run ./build-release/nt_bench on your host.", "Пересоберите с -DFTL_BUILD_BENCHMARKS=ON и запустите ./build-release/nt_bench на своём хосте.")],
    [B("Beta v0.5.1-beta core quickstart compiles from ftl.hpp and links ftl_core", "Бета v0.5.1-beta: core-быстрый старт компилируется из ftl.hpp и линкуется с ftl_core"), B("ftl.hpp, ftl_sf.hpp, Examples/QuickStart.cpp, base.ftl/base.core_release/base.core_containers/base.random/base.convert/base.time docs pages and syntax-checked snippets; optional SF layer uses ftl_sf.hpp + ftl.", "ftl.hpp, ftl_sf.hpp, Examples/QuickStart.cpp, страницы base.ftl/base.core_release/base.core_containers/base.random/base.convert/base.time и проверенные на синтаксис сниппеты; опциональный SF-слой использует ftl_sf.hpp + ftl."), B("Compile Examples/QuickStart.cpp or a QuickStart-style program with g++ -std=c++20 -fno-exceptions -fno-rtti -fsyntax-only -I. and inspect docs.", "Скомпилируйте Examples/QuickStart.cpp или программу в стиле QuickStart через g++ -std=c++20 -fno-exceptions -fno-rtti -fsyntax-only -I. и проверьте документацию.")],
    [B("Highload reactor reaches ~734521 RPS C10K 8w epoll / ~726902 RPS io_uring (auto-best ~722668)", "Highload-реактор достигает ~734521 RPS C10K 8w epoll / ~726902 RPS io_uring (авто-best ~722668)"), B("Tests/ReactorBench.cpp, net.core_highload/net.highload docs pages, highload benchmark table and /api/benchmarks JSON; core ftl::net::HighloadServer is the release facade and ftl::sf::net compatibility remains; site server uses core ftl::net::HighloadServer. Same-process loopback, 3 s/case, 24 HW, all_workers=8, 8 client threads, one noisy host; recorded before the core/SF split on the full SF build; previous run 755243/747718.", "Tests/ReactorBench.cpp, страницы net.core_highload/net.highload, таблица highload-бенчмарка и JSON /api/benchmarks; core ftl::net::HighloadServer — релизный фасад, совместимость ftl::sf::net сохранена; сервер сайта использует core ftl::net::HighloadServer. Same-process loopback, 3 с/кейс, 24 HW, all_workers=8, 8 клиентских потоков, один шумный хост; записано до разделения на core/SF на полной SF-сборке; прошлый прогон 755243/747718."), B("Rebuild with -DFTL_BUILD_BENCHMARKS=ON and run ./build-release/reactor_bench on your host; numbers are measured, not a guarantee.", "Пересоберите с -DFTL_BUILD_BENCHMARKS=ON и запустите ./build-release/reactor_bench на своём хосте; числа измерены, не гарантия.")],
    [B("CryptoVectorTest passes 172304 checks and CRYPTO_AUDIT.md documents limits", "CryptoVectorTest проходит 172304 проверки, а CRYPTO_AUDIT.md фиксирует границы"), B("Tests/CryptoVectorTest.cpp, Tests/crypto_reference_check.py, CRYPTO_AUDIT.md and crypto.vectors docs page; no external audit, no hardware side-channel proof, AES-NI local registers not claimed wiped.", "Tests/CryptoVectorTest.cpp, Tests/crypto_reference_check.py, CRYPTO_AUDIT.md и страница crypto.vectors; нет внешнего аудита, доказательства аппаратных побочных каналов и гарантии затирания локальных регистров AES-NI."), B("Run python3 Tests/crypto_reference_check.py and build/run Tests/CryptoVectorTest.cpp with strict flags; report mismatches or side-channel concerns.", "Запустите python3 Tests/crypto_reference_check.py и соберите/запустите Tests/CryptoVectorTest.cpp со строгими флагами; сообщайте о расхождениях или проблемах побочных каналов.")]
  ]
};

const DOC_BUNDLE = window.FTL_DOCS || { DOC_GROUPS: [], DOCS: [], GROUP_WHY: {}, GROUP_FUTURE: {}, DOC_ADVANTAGES: {}, DOC_VARIANTS: {} };
const DOC_GROUPS = DOC_BUNDLE.DOC_GROUPS;
const DOCS = DOC_BUNDLE.DOCS;
const GROUP_WHY = DOC_BUNDLE.GROUP_WHY;
const GROUP_FUTURE = DOC_BUNDLE.GROUP_FUTURE;
const DOC_ADVANTAGES = DOC_BUNDLE.DOC_ADVANTAGES;
const DOC_VARIANTS = DOC_BUNDLE.DOC_VARIANTS;

const INDEX_FEATURES = [
  { metric: "ftl_core · 0 SF checks · ftl_sf optional", title: B("Two release paths", "Два релизных пути"), desc: B("Core release path: #include ftl.hpp and link ftl_core — pure ftl:: containers (ftl::vector, 16 B ftl::string SSO, ftl::deque, ftl::list, ftl::hashMap), core ftl::net network/reactor, ftl::crypto facade, conv/random/time, algorithms, math and OS with zero SF checks, contracts or logs; audited by Tests/audit_core_no_sf.sh. Optional SF path: ftl_sf.hpp + ftl is a crutch for prototypes, debugging and stable Release builds — LIGHT/MEDIUM/HARD checks, contracts, EN/RU diagnostics, Scheduler/parallel; Debug fails fast with ftl::Trap(), Release soft containment keeps the program alive.", "Core-релизный путь: #include ftl.hpp и линковка ftl_core — чистые ftl:: контейнеры (ftl::vector, 16-байтовый ftl::string с SSO, ftl::deque, ftl::list, ftl::hashMap), core-сеть/реактор ftl::net, фасад ftl::crypto, conv/random/time, алгоритмы, математика и ОС без единой проверки, контракта или лога SF; проверяется Tests/audit_core_no_sf.sh. Опциональный SF-путь: ftl_sf.hpp + ftl — костыль для прототипов, отладки и стабильных Release-сборок: проверки LIGHT/MEDIUM/HARD, контракты, диагностика EN/RU, Scheduler/parallel; Debug падает сразу через ftl::Trap(), Release мягко удерживает ошибку и оставляет программу живой."), href: "docs.html#base.core_release", link: B("Core release manual page", "Страница core-релиза") },
  { metric: "C++20 · -fno-exceptions -fno-rtti", title: B("Header-first core and SF layer", "Header-first ядро и слой SF"), desc: B("Core and SF compile without exceptions or RTTI; hot paths live inline in headers. CMake builds ftl_core without SF sources/defines and optional ftl on top; single-thread Heap and PlatformHooks cover freestanding targets.", "Ядро и SF собираются без исключений и RTTI; горячие пути inline в заголовках. CMake собирает ftl_core без SF-исходников/define и опциональный ftl поверх; однопоточный Heap и PlatformHooks закрывают freestanding-цели."), href: "docs.html#base.heap", link: B("Allocator manual page", "Страница аллокатора") },
  { metric: "8.88–12.06× heavy 10M · 4 workers", title: B("Bounded parallelism", "Ограниченный параллелизм"), desc: B("One reusable Scheduler/Executor for ParallelFor modes, deterministic reduction, transforms, TaskGroup, Pipeline and ThreadLocal in the optional SF layer (ftl_sf.hpp + ftl); saturation is explicit backpressure. Core path keeps algorithms/vectorize. Current run: heavy 8.88×/11.90×/12.06×, light 10M 2.54×/2.55×/3.04× (Static/Dynamic/Guided); earlier overall 10.2–12.6×.", "Один переиспользуемый Scheduler/Executor для режимов ParallelFor, детерминированной редукции, преобразований, TaskGroup, Pipeline и ThreadLocal в опциональном SF-слое (ftl_sf.hpp + ftl); насыщение — явный backpressure. Core-путь сохраняет алгоритмы/vectorize. Текущий прогон: тяжёлая 8.88×/11.90×/12.06×, лёгкая 10M 2.54×/2.55×/3.04× (Static/Dynamic/Guided); ранее в целом 10.2–12.6×."), href: "docs.html#par.for", link: B("ParallelFor manual page", "Страница ParallelFor") },
  { metric: "16 B ftl::string / ftl::sf::String · 15-char SSO", title: B("Core and SF containers", "Core- и SF-контейнеры"), desc: B("Core release containers in core/: lowercase-first ftl::vector, ftl::string (16 B, 15-char SSO), ftl::deque, ftl::list, ftl::hashMap, ftl::optional, ftl::array, ftl::span, ftl::ringBuffer with bool/nullptr failure and no SF checks. Optional SF layer adds checked lowerCamel aliases vector/string/deque/list/hashMap/optional/array/span/ringBuffer/uniquePtr/sharedPtr/weakPtr plus mt::vector/string/hashMap; legacy Pascal names remain.", "Core-контейнеры релиза в core/: ftl::vector, ftl::string (16 Б, SSO 15 символов), ftl::deque, ftl::list, ftl::hashMap, ftl::optional, ftl::array, ftl::span, ftl::ringBuffer с первой частью имени в нижнем регистре, ошибками через bool/nullptr и без проверок SF. Опциональный SF-слой добавляет проверяемые lowerCamel-псевдонимы vector/string/deque/list/hashMap/optional/array/span/ringBuffer/uniquePtr/sharedPtr/weakPtr и mt::vector/string/hashMap; старые Pascal-имена сохранены."), href: "docs.html#base.core_containers", link: B("Core and SF containers page", "Страница core- и SF-контейнеров") },
  { metric: "+96 B per HARD allocation · +0 B LIGHT/MEDIUM", title: B("Optional SF layer: safety and stability", "Опциональный SF-слой: безопасность и стабильность"), desc: B("SF is an optional crutch in ftl_sf.hpp + ftl, not the release core: core ftl.hpp + ftl_core has zero SF checks/contracts/logs. LIGHT/MEDIUM/HARD named tiers: Debug fails fast with bilingual EN/RU diagnostic + ftl::Trap() and runs the layer/namespace advisor; Release SF holds bugs via soft containment for stability with EN/RU logs never compiled out, bool false, thread-local OOB sink and ignored double-free so the program stays alive. Contract engine emits [FTL-CONT-XX] with expr/FIX; HARD adds 64 B header + 32 B guard (+96 B) + live registry; LIGHT/MEDIUM +0 B metadata. Tests: SafetyTest.cpp, SoftContainTest.cpp, LayerAdviceTest.cpp.", "SF — опциональный костыль в ftl_sf.hpp + ftl, а не релизное ядро: core ftl.hpp + ftl_core не содержит проверок/контрактов/логов SF. Именованные уровни LIGHT/MEDIUM/HARD: Debug падает сразу с двуязычной диагностикой EN/RU + ftl::Trap() и запускает советчик слоёв/пространств имён; Release SF удерживает ошибки мягкой обработкой для стабильности: логи EN/RU никогда не вырезаются, bool false, thread-local OOB sink, double-free игнорируется, программа остаётся живой. Движок контрактов печатает [FTL-CONT-XX] с expr/FIX; HARD добавляет 64 Б заголовок + 32 Б канарейку (+96 Б) + реестр живых указателей; LIGHT/MEDIUM +0 Б метаданных. Тесты: SafetyTest.cpp, SoftContainTest.cpp, LayerAdviceTest.cpp."), href: "docs.html#sf.contract", link: B("Contract engine manual page", "Страница движка контрактов") },
  { metric: "12 SF-LAYER categories · FTL_SAFETY_COMPILE 2 passes", title: B("Layer advisor and strict safety profile", "Советчик слоёв и строгий профиль безопасности"), desc: B("Debug SF detects cross-thread plain/SF container use and emits one-time bilingual SF-LAYER-XX guidance: use ftl::sf::mt::vector<T>, ftl::sf::Locked<T> or external synchronization; 16-byte String and pointer control blocks are not auto-guarded, Release compiles guard/hint out. AdviceFor(Module) covers 12 categories and Explain(\"layers\"/\"namespaces\") prints the table. CMake -DFTL_SAFETY_COMPILE=ON forces SF_SAFETY_LEVEL_HARD, defines FTL_SAFETY_COMPILE=1 and runs two nested Debug HARD sanitizer passes with 47 tests each: memory ASan+UBSan+LSan and threads TSan. Core release stays zero-SF.", "Debug SF ловит межпоточное использование обычных core/SF-контейнеров и печатает одноразовые двуязычные подсказки SF-LAYER-XX: используй ftl::sf::mt::vector<T>, ftl::sf::Locked<T> или внешнюю синхронизацию; 16-байтная String и контрольные блоки указателей не охраняются автоматически, Release вырезает сторож/подсказки. AdviceFor(Module) покрывает 12 категорий, Explain(\"layers\"/\"namespaces\") печатает таблицу. CMake -DFTL_SAFETY_COMPILE=ON включает SF_SAFETY_LEVEL_HARD, определяет FTL_SAFETY_COMPILE=1 и запускает два вложенных Debug HARD санитайзер-прохода по 47 тестов: memory ASan+UBSan+LSan и threads TSan. Core-релиз остаётся zero-SF."), href: "docs.html#sf.layers", link: B("Layer advisor manual page", "Страница советчика слоёв") },
  { metric: "Calculator 48 checks · Battleship 2484 vs 4435 ns/game · stress report", title: B("Core console projects and stress report", "Core-консольные проекты и стресс-отчёт"), desc: B("Examples/Calculator.cpp is a cold-start core-only expression calculator (lexer/parser/eval + - * / % parens unary decimals variables pi/e sqrt/abs/min/max/sin/cos, column errors, REPL/history, TTY ASCII panel, --smoke 48 checks, --eval, --bench N, ~499 ns/op GCC Release; CMake calculator → ftl_core). Examples/Battleship.cpp is a playable 10x10 console Battleship on core ftl.hpp (fleet 5/4/3/3/2, rotation, hunt-target AI, hit/miss/sunk, show/fire/help/quit, --smoke/--bench N; CMake battleship → ftl_core). Tests/BattleshipStl.cpp baseline: 5×100k games FTL 2484 ns/game (20.1 ns/shot) vs STL 4435 ns/game (35.9 ns/shot) ≈1.79×, mostly RNG, 0 hot-loop alloc; STL assertions 4566 ns/game (+3%), STL -fno-exceptions/-fno-rtti 4435 ns. STRESS_REPORT.md compares FTL core/SF LIGHT/MEDIUM/HARD vs STL/hardened STL with safety probes and honest caveats; Rust source uncompiled/unmeasured.", "Examples/Calculator.cpp — core-калькулятор выражений, написанный с нуля (лексер/парсер/вычислитель + - * / % скобки унарные десятичные переменные pi/e sqrt/abs/min/max/sin/cos, ошибки с колонкой, REPL/история, TTY ASCII-панель, --smoke 48 проверок, --eval, --bench N, ~499 нс/оп GCC Release; CMake calculator → ftl_core). Examples/Battleship.cpp — играбельный консольный Battleship 10x10 на core ftl.hpp (флот 5/4/3/3/2, поворот, hunt-target AI, hit/miss/sunk, show/fire/help/quit, --smoke/--bench N; CMake battleship → ftl_core). База Tests/BattleshipStl.cpp: 5×100k игр FTL 2484 нс/игру (20.1 нс/выстрел) против STL 4435 нс/игру (35.9 нс/выстрел) ≈1.79×, в основном RNG, 0 hot-loop аллокаций; STL assertions 4566 нс/игру (+3%), STL -fno-exceptions/-fno-rtti 4435 нс. STRESS_REPORT.md сравнивает FTL core/SF LIGHT/MEDIUM/HARD против STL/усиленного STL с safety-пробами и честными оговорками; Rust-исходник не компилировался и не измерялся."), href: "docs.html#base.projects", link: B("Projects and stress report page", "Страница проектов и стресс-отчёта") },
  { metric: "ChaCha20-Poly1305 · replay window 64", title: B("Framed network codec", "Кадровый сетевой кодек"), desc: B("Core ftl::net (core/network.hpp) provides buffers, CRC32 frames, TCP/UDP/Poll sockets, Reactor and HighloadServer without SF checks; optional SF ftl::sf::net compatibility remains. Experimental encrypted packet layer ftl::nw adds HKDF directional subkeys and 64-bit replay window. Not TLS; no key exchange.", "Core ftl::net (core/network.hpp) даёт буферы, кадры CRC32, сокеты TCP/UDP/Poll, Reactor и HighloadServer без проверок SF; совместимость ftl::sf::net сохранена. Экспериментальный шифрованный пакетный слой ftl::nw добавляет направленные подключи HKDF и 64-битное окно replay. Не TLS; без обмена ключами."), href: "docs.html#nw.codec", link: B("Packet codec page", "Страница пакетного кодека") },
  { metric: "Scalar reference + runtime AVX2 (256-bit)", title: B("Math and OS without exceptions", "Математика и ОС без исключений"), desc: B("Single-precision math ftl::ma is SF-free in the core path with explicit conventions, physics, noise and RNG; Result/Error OS wrappers, filesystem and mmap are core too. Crypto is experimental and unaudited; graphics exists only in plans.", "Математика одинарной точности ftl::ma не зависит от SF в core-пути и имеет явные соглашения, физику, шум и ГПСЧ; обёртки ОС с Result/Error, файловая система и mmap тоже core. Криптография экспериментальна и без аудита; графика только в планах."), href: "docs.html#math.core", link: B("Math core manual page", "Страница ядра математики") },
  { metric: "0 STL headers · 0 undefined libc symbols", title: B("STL/CRT-free core outside Tests and Bridge", "Ядро без STL/CRT вне Tests и Bridge"), desc: B("traits, utility, limits, placement, atomic, source_location, concepts, cstr, fmt and sys replace standard headers across the library, Examples and site/server.cpp (std usage is confined to Tests and opt-in Bridge/StlBridge.hpp); Tests/NoStlTest.cpp + audit_no_stl.sh check a freestanding object, and Tests/audit_core_no_sf.sh checks the core dependency graph has zero forbidden SF headers and zero SF symbols in the probe linked only with allocator.cpp/mt.cpp.", "traits, utility, limits, placement, atomic, source_location, concepts, cstr, fmt и sys заменяют стандартные заголовки в библиотеке, Examples и site/server.cpp (std допускается только в Tests и опциональном Bridge/StlBridge.hpp); Tests/NoStlTest.cpp + audit_no_stl.sh проверяют freestanding-объект, а Tests/audit_core_no_sf.sh проверяет, что граф зависимостей core не содержит запрещённых SF-заголовков, а проба, слинкованная только с allocator.cpp/mt.cpp, не содержит SF-символов."), href: "docs.html#base.ftl_support", link: B("Support headers manual page", "Страница опорных заголовков") },
  { metric: "~211 vs ~227 ns gettid · not generally faster", title: B("Native syscall layer ftl::nt", "Нативный слой системных вызовов ftl::nt"), desc: B("Raw Linux x86-64/aarch64 syscall wrappers, guarded POSIX/Win32 backends and a portable facade (Mapping, Futex, Mutex/ConditionVariable, NativeAllocator). Measured current: gettid ~211 vs ~227 ns (~7% faster), clock_gettime ~266.75 vs ~15.54 ns (~17.16× slower raw), NativeAllocator ~19.5–19.9 ns vs ftl::mt::alloc 2.59–2.95 ns; bypassing libc is not generally faster. One noisy host, measured, not a guarantee.", "Сырые обёртки системных вызовов Linux x86-64/aarch64, закрытые guards бэкенды POSIX/Win32 и переносимый фасад (Mapping, Futex, Mutex/ConditionVariable, NativeAllocator). Измерено: gettid ~211 против ~227 нс (~7% быстрее), clock_gettime ~266.75 против ~15.54 нс (~17.16× медленнее сырой), NativeAllocator ~19.5–19.9 нс против 2.59–2.95 нс у ftl::mt::alloc; обход libc в целом не быстрее. Один шумный хост, измерено, не гарантия."), href: "docs.html#os.nt", link: B("Native layer manual page", "Страница нативного слоя") },
  { metric: "v0.5.1-beta · ftl.hpp core · ftl_sf.hpp optional", title: B("Python-like prototypes at C++20 speed", "Питоновские прототипы на скорости C++20"), desc: B("FTL — Freestanding Template Library: core release starts with #include ftl.hpp + ftl_core — ftl::vector, ftl::string, ftl::print/input and conv/random/time helpers cut boilerplate while keeping zero SF checks, contracts or logs; Examples/QuickStart.cpp is core-only. Add optional ftl_sf.hpp + ftl only when you want SF checked containers, diagnostics, contracts, Debug trap and stable Release soft containment. Lowercase-first naming: vector/string/deque/list/hashMap.", "FTL — Freestanding Template Library: core-релиз начинается с #include ftl.hpp + ftl_core — ftl::vector, ftl::string, ftl::print/input и помощники conv/random/time сокращают шаблонный код при нуле проверок, контрактов и логов SF; Examples/QuickStart.cpp использует только core. Подключайте опциональный ftl_sf.hpp + ftl только когда нужны проверяемые контейнеры SF, диагностика, контракты, trap в Debug и мягкое удержание в стабильном Release. Имена с первой частью в нижнем регистре: vector/string/deque/list/hashMap."), href: "docs.html#base.ftl", link: B("Umbrella and QuickStart page", "Страница зонтика и QuickStart") },
  { metric: "734521 RPS C10K 8w epoll · 726902 RPS io_uring", title: B("Highload reactor server", "Высоконагруженный сервер-реактор"), desc: B("Core release ftl::net::HighloadServer in core/network.hpp + core/reactor.hpp keeps the same zero-cost static Reactor<Backend> (io_uring/epoll/kqueue/poll/select), per-worker SO_REUSEPORT/Reactor/timers/pools, zero-copy OnData/OnFrame, pooled Send/SendFrame, backpressure and stats without SF checks; ftl::sf::net remains the checked SF compatibility/crutch and site server uses core ftl::net::HighloadServer. Recorded current run C10K 8w epoll 734521 RPS / io_uring 726902 RPS (auto-best 722668; previous 755243/747718), same-process loopback on one noisy host, run-to-run variance, measured, not a guarantee; kqueue/Windows and io_uring fallback branch unverified; numbers predate the split and are not a new core-only measurement.", "Core-релиз ftl::net::HighloadServer в core/network.hpp + core/reactor.hpp сохраняет тот же zero-cost статический Reactor<Backend> (io_uring/epoll/kqueue/poll/select), SO_REUSEPORT/Reactor/таймеры/пулы на воркер, zero-copy OnData/OnFrame, pooled Send/SendFrame, backpressure и статистику без проверок SF; ftl::sf::net остаётся проверяемым слоем совместимости/костылём SF, а сервер сайта использует core ftl::net::HighloadServer. Записанный текущий прогон C10K 8w epoll 734521 RPS / io_uring 726902 RPS (авто-best 722668; прошлый 755243/747718), same-process loopback на одном шумном хосте, разброс между прогонами, измерено, не гарантия; kqueue/Windows и ветка фолбэка io_uring не проверены; числа сделаны до разделения и не являются новым замером только core."), href: "docs.html#net.core_highload", link: B("Core highload server page", "Страница core highload-сервера") },
];

const PAGE = document.body.dataset.page || "index";
let lang = "en";
let theme = "dark";
let docsActive = "base.types";
let docsQuery = "";
const docOpenGroups = new Set(["base"]);
let benchGroup = "containers";
let benchScenario = "heavy10";
const benchSelected = { containers: "alloc", parallel: "heavy10-static", crypto: "sha256" };
const COPY_ICON = '<svg viewBox="0 0 24 24" width="13" height="13" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linejoin="round" aria-hidden="true"><rect x="9" y="9" width="11" height="11" rx="1.5"/><path d="M5 15V5a1 1 0 0 1 1-1h10"/></svg>';
let learnLevel = "beginner";
let learnChapter = "";
let poolRunTimer = null;
let learnScrollRaf = 0;
let revealObserver = null;

function readStore(key) {
  try {
    return window.localStorage.getItem(key);
  } catch (error) {
    return null;
  }
}

function writeStore(key, value) {
  try {
    window.localStorage.setItem(key, value);
  } catch (error) {
    return;
  }
}

function t(key) {
  const table = I18N[lang] || I18N.en;
  if (Object.prototype.hasOwnProperty.call(table, key)) return table[key];
  if (Object.prototype.hasOwnProperty.call(I18N.en, key)) return I18N.en[key];
  return key;
}

function L(pair) {
  if (pair == null) return "";
  if (typeof pair === "string") return pair;
  return lang === "ru" ? pair.ru : pair.en;
}

function esc(value) {
  return String(value)
    .replace(/&/g, "&amp;")
    .replace(/</g, "&lt;")
    .replace(/>/g, "&gt;")
    .replace(/"/g, "&quot;")
    .replace(/'/g, "&#39;");
}

const CODE_KEYWORDS = new Set(["alignas", "alignof", "auto", "bool", "break", "case", "catch", "char", "class", "concept", "const", "consteval", "constexpr", "constinit", "const_cast", "continue", "co_await", "co_return", "co_yield", "decltype", "default", "delete", "do", "double", "dynamic_cast", "else", "enum", "explicit", "extern", "false", "float", "for", "friend", "goto", "if", "inline", "int", "long", "mutable", "namespace", "new", "noexcept", "nullptr", "operator", "private", "protected", "public", "register", "reinterpret_cast", "requires", "return", "short", "signed", "sizeof", "static", "static_assert", "static_cast", "struct", "switch", "template", "this", "thread_local", "throw", "true", "try", "typedef", "typeid", "typename", "union", "unsigned", "using", "virtual", "void", "volatile", "while"]);
const CODE_TYPES = new Set(["Uint8", "Uint16", "Uint32", "Uint64", "Int8", "Int16", "Int32", "Int64", "u8", "u16", "u32", "u64", "i16", "i32", "i64", "usize", "Size", "Byte", "vector", "string", "deque", "list", "hashMap", "optional", "array", "span", "ringBuffer", "random", "ThreadPool", "Counter", "Flag", "Channel", "Atomic", "Mutex", "Thread", "Server", "PacketBuilder", "Connection", "WorkerContext", "FrameView", "ByteSpan", "MutableByteSpan", "ServerStats", "WorkerStats", "ReactorError", "NetError", "Endian", "Address", "CloseReason", "ServerConfig", "ServerSettings", "HighloadServer", "Reactor", "BufferPool", "SecureRandom", "Sha256Digest", "EchoHandler", "MyHandler", "MetricsHandler"]);
const SHELL_COMMANDS = new Set(["cmake", "ctest", "cpack", "make", "g++", "clang++", "gcc", "clang", "sh", "bash", "python3", "git", "mkdir", "echo", "cd"]);
const SHELL_KEYWORDS = new Set(["if", "then", "else", "fi", "for", "do", "done", "while", "set", "option", "project", "add_executable", "target_link_libraries", "true", "false", "include", "function", "endfunction"]);

function isAlpha(ch) {
  return (ch >= 65 && ch <= 90) || (ch >= 97 && ch <= 122) || ch === 95;
}

function isDigit(ch) {
  return ch >= 48 && ch <= 57;
}

function isIdent(ch) {
  return isAlpha(ch) || isDigit(ch);
}

function highlightCpp(code) {
  const out = [];
  const text = String(code == null ? "" : code);
  const n = text.length;
  const slash = 47;
  const star = 42;
  const quote = 34;
  const apos = 39;
  const backslash = 92;
  const hash = 35;
  const lt = 60;
  const gt = 62;
  const nl = 10;
  const opChars = "+-*/%=<>!&|^~?";
  const puncChars = "{}()[];,:.";
  const push = (cls, value) => {
    if (cls) out.push('<span class="' + cls + '">' + esc(value) + "</span>");
    else out.push(esc(value));
  };
  let i = 0;
  while (i < n) {
    const ch = text.charCodeAt(i);
    const next = i + 1 < n ? text.charCodeAt(i + 1) : 0;
    if (ch === nl) {
      out.push("\n");
      i++;
      continue;
    }
    if (ch === slash && next === slash) {
      let j = i + 2;
      while (j < n && text.charCodeAt(j) !== nl) j++;
      push("tok-com", text.slice(i, j));
      i = j;
      continue;
    }
    if (ch === slash && next === star) {
      let j = i + 2;
      while (j + 1 < n && !(text.charCodeAt(j) === star && text.charCodeAt(j + 1) === slash)) j++;
      j = j + 2 <= n ? j + 2 : n;
      push("tok-com", text.slice(i, j));
      i = j;
      continue;
    }
    if (ch === 32 || ch === 9 || ch === 13) {
      let j = i;
      while (j < n) {
        const cj = text.charCodeAt(j);
        if (cj !== 32 && cj !== 9 && cj !== 13) break;
        j++;
      }
      push(null, text.slice(i, j));
      i = j;
      continue;
    }
    if (ch === quote || ch === apos) {
      let j = i + 1;
      while (j < n) {
        const cj = text.charCodeAt(j);
        if (cj === backslash) {
          j += 2;
          continue;
        }
        if (cj === ch) {
          j++;
          break;
        }
        if (cj === nl) break;
        j++;
      }
      if (j > n) j = n;
      push("tok-str", text.slice(i, j));
      i = j;
      continue;
    }
    if (ch === hash && (i === 0 || text.charCodeAt(i - 1) === nl)) {
      let j = i + 1;
      while (j < n && isIdent(text.charCodeAt(j))) j++;
      const directive = text.slice(i, j);
      push("tok-pre", directive);
      i = j;
      if (directive === "#include") {
        let k = i;
        while (k < n && (text.charCodeAt(k) === 32 || text.charCodeAt(k) === 9)) k++;
        if (k < n && text.charCodeAt(k) === lt) {
          const start = k;
          while (k < n && text.charCodeAt(k) !== gt && text.charCodeAt(k) !== nl) k++;
          if (k < n && text.charCodeAt(k) === gt) k++;
          push(null, text.slice(i, start));
          push("tok-str", text.slice(start, k));
          i = k;
        }
      }
      continue;
    }
    if (isDigit(ch)) {
      let j = i;
      while (j < n && (isIdent(text.charCodeAt(j)) || text.charCodeAt(j) === apos)) j++;
      if (j < n && text.charCodeAt(j) === 46) {
        j++;
        while (j < n && isDigit(text.charCodeAt(j))) j++;
      }
      push("tok-num", text.slice(i, j));
      i = j;
      continue;
    }
    if (isAlpha(ch)) {
      let j = i + 1;
      while (j < n && isIdent(text.charCodeAt(j))) j++;
      const word = text.slice(i, j);
      let k = j;
      while (k < n && (text.charCodeAt(k) === 32 || text.charCodeAt(k) === 9)) k++;
      const after = k < n ? text.charCodeAt(k) : 0;
      let cls = "";
      if (CODE_KEYWORDS.has(word)) cls = "tok-kw";
      else if (word === "ftl" || word === "std") cls = "tok-ns";
      else if (CODE_TYPES.has(word)) cls = "tok-type";
      else if (after === 40) cls = "tok-fn";
      else if (word.charCodeAt(0) >= 65 && word.charCodeAt(0) <= 90) cls = "tok-type";
      push(cls, word);
      i = j;
      continue;
    }
    if (ch === 46 && next === 46 && i + 2 < n && text.charCodeAt(i + 2) === 46) {
      push("tok-op", "...");
      i += 3;
      continue;
    }
    const two = text.slice(i, i + 2);
    if (["::", "->", "==", "!=", "<=", ">=", "&&", "||", "<<", ">>", "++", "--", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^="].indexOf(two) !== -1) {
      push("tok-op", two);
      i += 2;
      continue;
    }
    if (opChars.indexOf(text[i]) !== -1) {
      push("tok-op", text[i]);
      i++;
      continue;
    }
    if (puncChars.indexOf(text[i]) !== -1) {
      push("tok-punc", text[i]);
      i++;
      continue;
    }
    push(null, text[i]);
    i++;
  }
  return out.join("");
}

function highlightShell(code) {
  const out = [];
  const text = String(code == null ? "" : code);
  const n = text.length;
  const hash = 35;
  const quote = 34;
  const apos = 39;
  const backslash = 92;
  const dollar = 36;
  const nl = 10;
  const push = (cls, value) => {
    if (cls) out.push('<span class="' + cls + '">' + esc(value) + "</span>");
    else out.push(esc(value));
  };
  const atCommand = (pos) => {
    let k = pos - 1;
    while (k >= 0) {
      const ck = text.charCodeAt(k);
      if (ck === nl) return true;
      if (ck !== 32 && ck !== 9 && ck !== 13) return false;
      k--;
    }
    return true;
  };
  let i = 0;
  while (i < n) {
    const ch = text.charCodeAt(i);
    const next = i + 1 < n ? text.charCodeAt(i + 1) : 0;
    if (ch === nl) {
      out.push("\n");
      i++;
      continue;
    }
    if (ch === 32 || ch === 9 || ch === 13) {
      let j = i;
      while (j < n) {
        const cj = text.charCodeAt(j);
        if (cj !== 32 && cj !== 9 && cj !== 13) break;
        j++;
      }
      push(null, text.slice(i, j));
      i = j;
      continue;
    }
    if (ch === hash) {
      let j = i;
      while (j < n && text.charCodeAt(j) !== nl) j++;
      push("tok-com", text.slice(i, j));
      i = j;
      continue;
    }
    if (ch === quote || ch === apos) {
      let j = i + 1;
      while (j < n) {
        const cj = text.charCodeAt(j);
        if (cj === backslash) {
          j += 2;
          continue;
        }
        if (cj === ch) {
          j++;
          break;
        }
        if (cj === nl) break;
        j++;
      }
      if (j > n) j = n;
      push("tok-str", text.slice(i, j));
      i = j;
      continue;
    }
    if (ch === dollar) {
      let j = i + 1;
      if (j < n && text.charCodeAt(j) === 123) {
        while (j < n && text.charCodeAt(j) !== 125 && text.charCodeAt(j) !== nl) j++;
        if (j < n && text.charCodeAt(j) === 125) j++;
      } else {
        while (j < n && isIdent(text.charCodeAt(j))) j++;
      }
      push("tok-num", text.slice(i, j));
      i = j;
      continue;
    }
    if (ch === 46 && next === 47 && atCommand(i)) {
      let j = i;
      while (j < n) {
        const cj = text.charCodeAt(j);
        if (cj === 32 || cj === 9 || cj === 10 || cj === 13) break;
        j++;
      }
      push("tok-fn", text.slice(i, j));
      i = j;
      continue;
    }
    if (ch === 45 && (isAlpha(next) || isDigit(next) || next === 45)) {
      let j = i + 1;
      while (j < n && (isIdent(text.charCodeAt(j)) || text.charCodeAt(j) === 45 || text.charCodeAt(j) === 46)) j++;
      push("tok-pre", text.slice(i, j));
      i = j;
      continue;
    }
    if (isDigit(ch)) {
      let j = i;
      while (j < n && (isDigit(text.charCodeAt(j)) || text.charCodeAt(j) === 46)) j++;
      push("tok-num", text.slice(i, j));
      i = j;
      continue;
    }
    if (isAlpha(ch)) {
      let j = i + 1;
      while (j < n && (isIdent(text.charCodeAt(j)) || text.charCodeAt(j) === 43 || (text.charCodeAt(j) === 43 && next === 43))) j++;
      const word = text.slice(i, j);
      let cls = "";
      if (atCommand(i) && SHELL_COMMANDS.has(word)) cls = "tok-fn";
      else if (SHELL_KEYWORDS.has(word)) cls = "tok-kw";
      else if (word.indexOf("=") !== -1) cls = "tok-attr";
      push(cls, word);
      i = j;
      continue;
    }
    if ("|&;<>=".indexOf(text[i]) !== -1) {
      push("tok-op", text[i]);
      i++;
      continue;
    }
    push(null, text[i]);
    i++;
  }
  return out.join("");
}

function normalizeLang(value) {
  const raw = String(value || "").trim().toLowerCase();
  if (!raw) return "";
  if (raw === "sh" || raw === "bash" || raw === "shell" || raw === "cmake" || raw.endsWith(".sh") || raw.endsWith(".cmake")) return "sh";
  if (raw === "cpp" || raw === "c++" || raw === "cxx" || raw === "hpp" || raw.endsWith(".cpp") || raw.endsWith(".hpp")) return "cpp";
  return "";
}

function detectLang(code, hint) {
  const hintLang = normalizeLang(hint);
  if (hintLang) return hintLang;
  const text = String(code || "").trim();
  if (text.indexOf("#include") === 0 || text.indexOf("#pragma") === 0 || text.indexOf("ftl::") !== -1 || text.indexOf("int main(") !== -1) return "cpp";
  if (/^(cmake|ctest|g\+\+|clang\+\+|gcc|clang|make|sh |bash |python3 |\.\/)/m.test(text)) return "sh";
  return "cpp";
}

function highlightCode(code, lang) {
  return lang === "sh" ? highlightShell(code) : highlightCpp(code);
}

function codeCardHtml(code, file, lang) {
  const raw = String(code == null ? "" : code);
  const resolved = normalizeLang(lang) || detectLang(raw, file);
  const label = file || (resolved === "sh" ? "shell" : "example.cpp");
  return '<div class="code-card" data-lang="' + resolved + '">' +
    '<div class="code-head"><span class="code-file">' + esc(label) + '</span>' +
    '<button class="copy-btn" type="button" data-copy>' + COPY_ICON + "<span>" + esc(t("ui.copy")) + "</span></button></div>" +
    '<pre><code data-lang="' + resolved + '" data-hl="1">' + highlightCode(raw, resolved) + "</code></pre></div>";
}

function applyHighlight(root) {
  const scope = root || document;
  scope.querySelectorAll("pre code").forEach((code) => {
    if (code.getAttribute("data-hl") === "1") return;
    const raw = code.textContent || "";
    const card = code.closest(".code-card");
    const fileEl = card ? card.querySelector(".code-file") : null;
    const hint = code.getAttribute("data-lang") || (card && card.getAttribute("data-lang")) || (fileEl ? fileEl.textContent : "");
    const lang = normalizeLang(hint) || detectLang(raw, hint);
    code.innerHTML = highlightCode(raw, lang);
    code.setAttribute("data-hl", "1");
    code.setAttribute("data-lang", lang);
    if (card) card.setAttribute("data-lang", lang);
  });
}

function prefersReducedMotion() {
  return !!(window.matchMedia && window.matchMedia("(prefers-reduced-motion: reduce)").matches);
}

function initReveal() {
  if (prefersReducedMotion() || typeof IntersectionObserver === "undefined") return;
  document.documentElement.classList.add("js-reveal");
  revealObserver = new IntersectionObserver((entries) => {
    entries.forEach((entry) => {
      if (!entry.isIntersecting) return;
      entry.target.classList.add("in");
      if (revealObserver) revealObserver.unobserve(entry.target);
    });
  }, { rootMargin: "0px 0px -6% 0px", threshold: 0.04 });
}

function observeReveal(root) {
  if (!revealObserver) return;
  const scope = root || document;
  scope.querySelectorAll(".reveal:not(.in)").forEach((node, index) => {
    if (node.getAttribute("data-reveal-bound") === "1") return;
    node.setAttribute("data-reveal-bound", "1");
    if (!node.style.getPropertyValue("--reveal-delay") && index < 8) {
      node.style.setProperty("--reveal-delay", String(Math.min(index, 6) * 45) + "ms");
    }
    revealObserver.observe(node);
  });
}

function markReveal(root) {
  const scope = root || document;
  scope.querySelectorAll(".section, .feature, .explore-item, .learn-chapter, .learn-level-head, .learn-level-nav, .road-item, .info-item, .step, .bench-block, .panel, .cta-box, .doc-step, .doc-page-head").forEach((node) => {
    if (!node.classList.contains("reveal")) node.classList.add("reveal");
  });
  observeReveal(scope);
}

function fmtNum(value) {
  return Number(value).toFixed(2).replace(/\.?0+$/, "");
}

function renderCell(cell) {
  if (cell == null) return "<td></td>";
  if (typeof cell === "string") return "<td>" + esc(cell) + "</td>";
  if (cell.tag) return '<td><span class="status-tag ' + cell.tag + '">' + esc(L(cell.text)) + "</span></td>";
  if (cell.v !== undefined) return "<td" + (cell.cls ? ' class="' + cell.cls + '"' : "") + ">" + esc(cell.v) + "</td>";
  return "<td>" + esc(L(cell)) + "</td>";
}

function renderHeadCell(head) {
  if (typeof head === "string") return "<th>" + esc(head) + "</th>";
  return "<th" + (head.num ? ' class="num"' : "") + ">" + esc(L(head)) + "</th>";
}

function tableHtml(headers, rows) {
  return '<div class="table-wrap"><table class="data-table"><thead><tr>' +
    headers.map(renderHeadCell).join("") +
    "</tr></thead><tbody>" +
    rows.map((row) => "<tr>" + row.map(renderCell).join("") + "</tr>").join("") +
    "</tbody></table></div>";
}

function applyTheme() {
  document.documentElement.setAttribute("data-theme", theme);
  const meta = document.querySelector('meta[name="theme-color"]');
  if (meta) meta.setAttribute("content", theme === "light" ? "#f4f5f3" : "#101214");
}

function renderIndex() {
  if (PAGE !== "index") return;
  const features = document.getElementById("index-features");
  if (features) {
    features.innerHTML = INDEX_FEATURES.map((item) =>
      '<article class="feature"><span class="feature-metric">' + esc(item.metric) + "</span>" +
      "<h3>" + esc(L(item.title)) + "</h3><p>" + esc(L(item.desc)) + "</p>" +
      '<a href="' + item.href + '">' + esc(L(item.link)) + ' <span aria-hidden="true">→</span></a></article>'
    ).join("");
  }
  const status = document.getElementById("index-status");
  if (status) {
    status.innerHTML = tableHtml(
      [B("Area", "Область"), B("State", "Состояние"), B("Notes", "Примечания")],
      INDEX_DATA.status
    );
  }
  const arch = document.getElementById("index-arch");
  if (arch) {
    const targets = {
      base: "base.heap", support: "base.ftl_support", ftl: "base.ftl", core_release: "base.core_release", core_containers: "base.core_containers", random: "base.random", convert: "base.convert", time: "base.time", sf: "sf.scheduler", containers: "cont.vector", parallel: "par.for",
      network: "nw.codec", reactor: "net.reactor", highload: "net.highload", core_highload: "net.core_highload", crypto: "crypto.overview", crypto_core: "crypto.core", crypto_audit: "crypto.vectors", layers: "sf.layers", projects: "base.projects", os: "os.error", nt: "os.nt", math: "math.core"
    };
    const head = [B("Area", "Область"), B("Namespace", "Пространство имён"), B("Key headers", "Ключевые заголовки"), B("Responsibility", "Ответственность"), B("Manual", "Руководство")];
    arch.innerHTML = '<div class="table-wrap"><table class="data-table"><thead><tr>' +
      head.map(renderHeadCell).join("") + "</tr></thead><tbody>" +
      INDEX_DATA.arch.map((row) =>
        "<tr><td><strong>" + esc(L(row[0])) + "</strong></td><td><code>" + esc(row[1]) + "</code></td><td><code>" + esc(row[2]) + "</code></td><td>" + esc(L(row[3])) + '</td><td><a href="docs.html#' + targets[row[4]] + '">' + esc(lang === "ru" ? "Открыть" : "Open") + "</a></td></tr>"
      ).join("") + "</tbody></table></div>";
  }
  const numbers = document.getElementById("index-numbers");
  if (numbers) {
    numbers.innerHTML = tableHtml(
      [B("Benchmark", "Бенчмарк"), HN("Current run", "Текущий прогон"), B("Context and previous range", "Контекст и прежний диапазон")],
      INDEX_DATA.numbers
    );
  }
  const explore = document.getElementById("index-explore");
  if (explore) {
    explore.innerHTML = INDEX_DATA.explore.map((item) =>
      '<a class="explore-item" href="' + item.href + '"><span class="explore-tag">' + esc(L(item.tag)) + '</span><span><span class="explore-name">' + esc(L(item.name)) + '</span><span class="explore-desc">' + esc(L(item.desc)) + '</span></span><span class="explore-arrow" aria-hidden="true">→</span></a>'
    ).join("");
  }
  const limits = document.getElementById("index-limits");
  if (limits) {
    limits.innerHTML = '<ul class="check-list">' + INDEX_DATA.limits.map((item) => "<li>" + esc(L(item)) + "</li>").join("") + "</ul>";
  }
}

function docHay(entry) {
  return [
    entry.id, L(entry.title), entry.sig, entry.tag, L(entry.what), entry.code,
    L(entry.caveats), L(entry.notes),
    L(DOC_ADVANTAGES[entry.id] || B("", "")),
    L(DOC_VARIANTS[entry.id] || B("", "")),
    L(GROUP_WHY[entry.group]), L(GROUP_FUTURE[entry.group])
  ].join(" ").toLowerCase();
}

function docsTargetFromLocation() {
  const params = new URLSearchParams(window.location.search);
  let hash = "";
  try {
    hash = decodeURIComponent(window.location.hash.replace(/^#/, ""));
  } catch (error) {
    hash = "";
  }
  if (hash.indexOf("entry=") === 0) hash = hash.slice(6);
  if (hash && DOCS.some((entry) => entry.id === hash)) return hash;
  const queryEntry = params.get("entry");
  if (queryEntry && DOCS.some((entry) => entry.id === queryEntry)) return queryEntry;
  const group = params.get("group");
  if (group) {
    const first = DOCS.find((entry) => entry.group === group);
    if (first) return first.id;
  }
  return "base.types";
}

function renderDocPage(entry) {
  const content = document.getElementById("docs-content");
  if (!content || !entry) return;
  const group = DOC_GROUPS.find((g) => g.id === entry.group) || DOC_GROUPS[0];
  const index = DOCS.indexOf(entry);
  const prev = index > 0 ? DOCS[index - 1] : null;
  const next = index < DOCS.length - 1 ? DOCS[index + 1] : null;
  const tag = t("docs.tag." + entry.tag);
  const why = L(DOC_ADVANTAGES[entry.id] || GROUP_WHY[entry.group]);
  const variants = L(DOC_VARIANTS[entry.id] || entry.sig).split(" | ");
  const siblings = DOCS.filter((item) => item.group === entry.group);
  const future = L(GROUP_FUTURE[entry.group]);
  const pager = '<div class="doc-pager">' +
    '<button type="button" class="pager-btn" data-pager="prev"' + (prev ? "" : " disabled") + '><span>' + esc(t("docs.pager.prev")) + "</span><strong>" + esc(prev ? L(prev.title) : "—") + "</strong></button>" +
    '<button type="button" class="pager-btn next" data-pager="next"' + (next ? "" : " disabled") + '><span>' + esc(t("docs.pager.next")) + "</span><strong>" + esc(next ? L(next.title) : "—") + "</strong></button>" +
    "</div>";
  const related = [
    ['learn.html', t("nav.learn")],
    ['benchmarks.html', t("nav.benchmarks")],
    ['lab.html', t("nav.lab")],
    ['roadmap.html', t("nav.roadmap")],
    ['community.html', t("nav.community")]
  ].map((pair) => '<a href="' + pair[0] + '">' + esc(pair[1]) + "</a>").join("");
  content.innerHTML =
    '<header class="doc-page-head">' +
      '<p class="doc-crumb">' + esc(t("docs.chapterLabel").replace("{num}", group.num).replace("{title}", L(group.title))) + "</p>" +
      '<h1 class="doc-page-title">' + esc(L(entry.title)) + "</h1>" +
      '<div class="doc-page-tags"><span class="entry-tag' + (entry.group === "crypto" ? " exp" : "") + '">' + esc(tag) + '</span><span class="micro">' + esc(entry.id) + "</span></div>" +
      pager +
    "</header>" +
    '<section class="doc-step"><div class="doc-step-head"><span class="doc-step-num">01</span><h2>' + esc(t("docs.step.what")) + "</h2></div>" +
      '<p class="doc-text">' + esc(L(entry.what)) + "</p>" +
      '<p class="doc-why">' + esc(why) + "</p></section>" +
    '<section class="doc-step"><div class="doc-step-head"><span class="doc-step-num">02</span><h2>' + esc(t("docs.step.usage")) + "</h2></div>" +
      codeCardHtml(entry.code, entry.id + ".cpp", "cpp") + "</section>" +
    '<section class="doc-step"><div class="doc-step-head"><span class="doc-step-num">03</span><h2>' + esc(t("docs.step.variants")) + "</h2></div>" +
      '<ul class="doc-variants">' + variants.map((line) => "<li>" + esc(line) + "</li>").join("") + "</ul></section>" +
    '<section class="doc-step"><div class="doc-step-head"><span class="doc-step-num">04</span><h2>' + esc(t("docs.step.ref")) + "</h2></div>" +
      '<div class="doc-ref">' +
        '<div class="doc-ref-row"><span class="doc-ref-label">' + esc(t("docs.ref.sig")) + '</span><div class="doc-ref-body"><code class="doc-signature">' + esc(entry.sig) + "</code></div></div>" +
        '<div class="doc-ref-row"><span class="doc-ref-label">' + esc(t("docs.ref.caveats")) + '</span><div class="doc-ref-body">' + esc(L(entry.caveats)) + "</div></div>" +
        '<div class="doc-ref-row"><span class="doc-ref-label">' + esc(t("docs.ref.perf")) + '</span><div class="doc-ref-body">' + esc(L(entry.notes)) + "</div></div>" +
      "</div></section>" +
    '<section class="doc-step"><div class="doc-step-head"><span class="doc-step-num">05</span><h2>' + esc(t("docs.step.next")) + "</h2></div>" +
      '<p class="doc-text">' + esc(future) + "</p>" +
      '<p class="related-title">' + esc(t("docs.related.links")) + '</p><div class="related-links">' + related + "</div>" +
      '<p class="related-title">' + esc(t("docs.related.chapter")) + '</p><div class="chip-row">' +
      siblings.map((item) => '<button type="button" class="page-chip' + (item.id === entry.id ? " active" : "") + '" data-doc-id="' + item.id + '">' + esc(L(item.title)) + "</button>").join("") +
      "</div></section>";
}

function renderDocs() {
  if (PAGE !== "docs") return;
  const groupsEl = document.getElementById("docs-groups");
  const content = document.getElementById("docs-content");
  const statusEl = document.getElementById("docs-search-status");
  const noteEl = document.getElementById("docs-crypto-note");
  if (!groupsEl || !content) return;
  const q = docsQuery.trim().toLowerCase();
  const matches = q ? DOCS.filter((entry) => docHay(entry).includes(q)) : DOCS;
  const matchIds = new Set(matches.map((entry) => entry.id));
  if (q && matches.length > 0 && !matchIds.has(docsActive)) docsActive = matches[0].id;
  const activeEntry = DOCS.find((entry) => entry.id === docsActive) || DOCS[0];
  const activeGroupId = activeEntry ? activeEntry.group : DOC_GROUPS[0].id;
  if (statusEl) {
    statusEl.textContent = q
      ? (matches.length > 0 ? t("docs.searchStatus").replace("{n}", String(matches.length)).replace("{total}", String(DOCS.length)) : t("docs.searchNone"))
      : t("docs.searchStatus").replace("{n}", String(DOCS.length)).replace("{total}", String(DOCS.length));
  }
  if (noteEl) noteEl.innerHTML = "<strong>" + esc(t("docs.crypto.title")) + "</strong>" + esc(t("docs.crypto.body"));
  groupsEl.innerHTML = DOC_GROUPS.map((group) => {
    const items = DOCS.filter((entry) => entry.group === group.id);
    const visible = q ? items.filter((entry) => matchIds.has(entry.id)) : items;
    if (q && visible.length === 0) return "";
    const open = q ? true : docOpenGroups.has(group.id);
    const count = q ? String(visible.length) + "/" + String(items.length) : String(items.length);
    return '<div class="tree-group' + (open ? " open" : "") + '" data-group="' + group.id + '">' +
      '<button type="button" class="tree-group-btn' + (group.id === activeGroupId ? " active" : "") + '" data-group-toggle="' + group.id + '" aria-expanded="' + (open ? "true" : "false") + '">' +
      '<span class="tree-num">' + group.num + '</span><span class="tree-title">' + esc(L(group.title)) + '</span><span class="tree-count">' + count + "</span>" +
      '<svg class="tree-caret" viewBox="0 0 24 24" width="13" height="13" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M9 6l6 6-6 6"/></svg></button>' +
      '<div class="tree-items">' + items.map((entry) => {
        const hidden = q && !matchIds.has(entry.id);
        return '<button type="button" class="tree-item' + (entry.id === docsActive ? " active" : "") + (hidden ? " hidden" : "") + '" data-doc-id="' + entry.id + '"' + (entry.id === docsActive ? ' aria-current="page"' : "") + ">" + esc(L(entry.title)) + "</button>";
      }).join("") + "</div></div>";
  }).join("");
  if (q && matches.length === 0) {
    content.innerHTML = '<div class="docs-empty">' + esc(t("docs.empty")) + "</div>";
    return;
  }
  renderDocPage(activeEntry);
}

function scrollDocsToTop() {
  const content = document.getElementById("docs-content");
  if (!content) return;
  const top = content.getBoundingClientRect().top + window.scrollY - 68;
  if (window.scrollY > top + 4) {
    const reduce = window.matchMedia && window.matchMedia("(prefers-reduced-motion: reduce)").matches;
    window.scrollTo({ top: Math.max(0, top), behavior: reduce ? "auto" : "smooth" });
  }
}

function setDocsActive(id, updateHash) {
  const entry = DOCS.find((item) => item.id === id);
  if (!entry) return;
  docsActive = id;
  docOpenGroups.add(entry.group);
  if (updateHash !== false) {
    try {
      window.history.replaceState(null, "", window.location.pathname + "#" + id);
    } catch (error) {
      return;
    }
  }
  renderDocs();
  scrollDocsToTop();
}

function initDocs() {
  if (PAGE !== "docs") return;
  docsActive = docsTargetFromLocation();
  const initial = DOCS.find((entry) => entry.id === docsActive);
  if (initial) docOpenGroups.add(initial.group);
  const search = document.getElementById("docs-search");
  const layout = document.querySelector(".docs-layout");
  if (search) {
    search.addEventListener("input", () => {
      docsQuery = search.value;
      const q = docsQuery.trim().toLowerCase();
      if (q) {
        const first = DOCS.find((entry) => docHay(entry).includes(q));
        const current = DOCS.find((entry) => entry.id === docsActive);
        if (first && (!current || !docHay(current).includes(q))) docsActive = first.id;
      }
      renderDocs();
    });
  }
  if (layout) {
    layout.addEventListener("click", (event) => {
      const toggle = event.target.closest("[data-group-toggle]");
      if (toggle) {
        const groupId = toggle.getAttribute("data-group-toggle");
        const groupEl = toggle.closest(".tree-group");
        if (!groupEl) return;
        if (docsQuery.trim()) {
          const open = !groupEl.classList.contains("open");
          groupEl.classList.toggle("open", open);
          toggle.setAttribute("aria-expanded", open ? "true" : "false");
          return;
        }
        if (docOpenGroups.has(groupId)) docOpenGroups.delete(groupId);
        else docOpenGroups.add(groupId);
        groupEl.classList.toggle("open", docOpenGroups.has(groupId));
        toggle.setAttribute("aria-expanded", docOpenGroups.has(groupId) ? "true" : "false");
        return;
      }
      const docBtn = event.target.closest("[data-doc-id]");
      if (docBtn) {
        const id = docBtn.getAttribute("data-doc-id");
        const entry = DOCS.find((item) => item.id === id);
        if (entry && docsQuery.trim() && !docHay(entry).includes(docsQuery.trim().toLowerCase())) {
          docsQuery = "";
          if (search) search.value = "";
        }
        setDocsActive(id, true);
        return;
      }
      const pager = event.target.closest("[data-pager]");
      if (pager) {
        const index = DOCS.findIndex((entry) => entry.id === docsActive);
        const targetIndex = pager.getAttribute("data-pager") === "prev" ? index - 1 : index + 1;
        if (targetIndex >= 0 && targetIndex < DOCS.length) setDocsActive(DOCS[targetIndex].id, true);
      }
    });
  }
  window.addEventListener("hashchange", () => {
    const id = docsTargetFromLocation();
    if (id !== docsActive) setDocsActive(id, false);
  });
}

function benchChartData() {
  if (benchGroup === "parallel") {
    const group = BENCH.charts.parallel;
    const scenario = group.scenarios.find((item) => item.id === benchScenario) || group.scenarios[0];
    return {
      groupType: "parallel",
      scenario: scenario,
      title: L(scenario.title),
      unit: "×",
      max: scenario.max,
      grid: scenario.grid,
      prevRange: scenario.prevRange,
      ref: null,
      rows: scenario.rows.map((row) => ({
        id: row.id, label: row.mode, sub: B("vs single-thread loop", "против одного потока"),
        cur: row.cur, curText: row.curText, prev: null, prevText: "", refValue: null
      })),
      foot: L(scenario.prevNote)
    };
  }
  const group = BENCH.charts[benchGroup];
  return {
    groupType: benchGroup,
    title: L(group.title),
    unit: group.unit,
    max: group.max,
    grid: group.grid,
    prevRange: null,
    ref: group.ref !== undefined ? group.ref : null,
    rows: group.rows.map((row) => ({
      id: row.id, label: row.label, sub: row.sub, cur: row.cur, curText: row.curText,
      prev: row.prev || null, prevText: row.prevText || ""
    })),
    foot: benchGroup === "containers"
      ? L(B("Current-run bars; brackets mark earlier ranges where recorded. SSO rows relative to std::string are shown in the panel below.", "Полосы текущего прогона; скобки отмечают прежние диапазоны, где они записаны. Строки SSO относительно std::string — в панели ниже."))
      : L(B("Bars show current-run throughput; brackets show earlier ranges. ChaCha20-Poly1305 and AES-256-GCM bars use midpoints of their measured ranges.", "Полосы показывают пропускную способность текущего прогона; скобки — прежние диапазоны. Полосы ChaCha20-Poly1305 и AES-256-GCM используют середины измеренных диапазонов."))
  };
}

function axisText(grid, unit) {
  return grid.map((value) => esc(fmtNum(value)) + (unit === "×" || unit === "µs" || unit === "ms" ? " " + unit : " " + unit)).join(" · ");
}

function renderChartRowsHtml(cfg, interactive) {
  const max = cfg.max;
  const selectedId = interactive ? benchSelected[benchGroup] : null;
  return cfg.rows.map((row) => {
    const active = interactive && row.id === selectedId;
    const pct = Math.max(1.5, Math.min(100, (row.cur / max) * 100));
    let overlay = "";
    const prev = row.prev || cfg.prevRange;
    if (prev) {
      const lo = Math.max(0, (prev[0] / max) * 100);
      const hi = Math.min(100, (prev[1] / max) * 100);
      overlay += '<span class="chart-prev" style="left:' + lo + "%;width:" + Math.max(hi - lo, 0.7) + '%"></span>';
    }
    if (cfg.ref != null) {
      overlay += '<span class="chart-ref" style="left:' + Math.min(100, (cfg.ref / max) * 100) + '%"></span>';
    }
    const prevText = row.prevText || (cfg.groupType === "parallel" ? cfg.scenario.prevText : "");
    const tag = interactive ? "button" : "div";
    const attrs = interactive ? ' type="button" data-chart-row="' + row.id + '" aria-pressed="' + (active ? "true" : "false") + '"' : "";
    return "<" + tag + ' class="chart-row' + (active ? " active" : "") + (interactive ? "" : " static") + '"' + attrs + ">" +
      '<span class="chart-label"><span class="chart-name">' + esc(L(row.label)) + '</span><span class="chart-sub">' + esc(L(row.sub)) + "</span></span>" +
      '<span class="chart-track"><span class="chart-fill" style="width:' + pct + '%"></span>' + overlay + "</span>" +
      '<span class="chart-value">' + esc(row.curText) + (prevText ? "<small>prev " + esc(prevText) + "</small>" : "") + "</span>" +
      "</" + tag + ">";
  }).join("");
}

function renderBenchDetail() {
  const el = document.getElementById("bench-detail");
  if (!el) return;
  let item = null;
  if (benchGroup === "parallel") {
    const group = BENCH.charts.parallel;
    const scenario = group.scenarios.find((entry) => entry.id === benchScenario) || group.scenarios[0];
    const row = scenario.rows.find((entry) => entry.id === benchSelected.parallel) || scenario.rows[0];
    item = {
      kicker: L(scenario.label) + " · Tests/ParallelBench.cpp",
      title: L(row.mode),
      big: row.curText,
      sub: scenario.prevText ? (lang === "ru" ? "Ранее в целом: " : "Earlier overall: ") + scenario.prevText : L(B("No earlier value recorded", "Прежнее значение не записано")),
      range: scenario.prevText || "—",
      metric: L(B("Speedup vs single-thread loop, 4 workers", "Ускорение против одного потока, 4 воркера")),
      src: "Tests/ParallelBench.cpp",
      desc: L(row.desc),
      note: L(B("Current run; single host, noisy. See table for startup overhead and small-array notes.", "Текущий прогон; один хост, шумно. Старт/стоп и о малых массивах — в таблице."))
    };
  } else {
    const group = BENCH.charts[benchGroup];
    const row = group.rows.find((entry) => entry.id === benchSelected[benchGroup]) || group.rows[0];
    item = {
      kicker: (lang === "ru" ? "Текущий прогон" : "Current run") + " · " + row.src,
      title: L(row.label),
      big: row.curText,
      sub: L(row.sub),
      range: row.prevText || "—",
      metric: L(row.metric),
      src: row.src,
      desc: L(row.desc),
      note: L(B("Current-run value shown as measured; bracket in the chart marks the earlier range where one exists.", "Значение текущего прогона показано как измерено; скобка на графике отмечает прежний диапазон, где он есть."))
    };
  }
  el.innerHTML =
    '<span class="detail-kicker">' + esc(item.kicker) + "</span>" +
    '<h3 class="detail-title">' + esc(item.title) + "</h3>" +
    '<div class="detail-big">' + esc(item.big) + "</div>" +
    '<div class="detail-sub">' + esc(item.sub) + "</div>" +
    '<div class="detail-rows">' +
      '<div class="detail-row"><span>' + esc(lang === "ru" ? "Прежний диапазон" : "Previous / range") + "</span><span>" + esc(item.range) + "</span></div>" +
      '<div class="detail-row"><span>' + esc(lang === "ru" ? "Метрика" : "Metric") + "</span><span>" + esc(item.metric) + "</span></div>" +
      '<div class="detail-row"><span>' + esc(lang === "ru" ? "Источник" : "Source") + "</span><span>" + esc(item.src) + "</span></div>" +
    "</div>" +
    '<p class="detail-desc">' + esc(item.desc) + "</p>" +
    '<div class="detail-src">' + esc(item.note) + "</div>";
}

function renderBenchCharts() {
  if (PAGE !== "benchmarks") return;
  const tabs = document.getElementById("bench-tabs");
  if (tabs) {
    tabs.querySelectorAll("[data-bench]").forEach((btn) => {
      const active = btn.getAttribute("data-bench") === benchGroup;
      btn.classList.toggle("active", active);
      btn.setAttribute("aria-selected", active ? "true" : "false");
    });
  }
  const controls = document.getElementById("bench-controls-slot");
  if (controls) {
    controls.innerHTML = benchGroup === "parallel"
      ? '<div class="chart-scenario">' + BENCH.charts.parallel.scenarios.map((sc) =>
          '<button type="button" class="btn btn-sm' + (sc.id === benchScenario ? " active" : "") + '" data-scenario="' + sc.id + '">' + esc(L(sc.label)) + "</button>"
        ).join("") + "</div>"
      : "";
  }
  const cfg = benchChartData();
  if (benchGroup === "parallel") {
    const scenario = cfg.scenario;
    if (!scenario.rows.some((row) => row.id === benchSelected.parallel)) benchSelected.parallel = scenario.rows[0].id;
    cfg.rows.forEach((row) => { row.prev = scenario.prevRange || null; });
  }
  const titleEl = document.getElementById("bench-chart-title");
  if (titleEl) titleEl.textContent = cfg.title;
  const legendEl = document.getElementById("bench-legend");
  if (legendEl) {
    let legend = '<span class="legend-item"><span class="legend-swatch cur"></span>' + esc(lang === "ru" ? "Текущий прогон" : "Current run") + "</span>";
    if (benchGroup !== "parallel" || cfg.prevRange) legend += '<span class="legend-item"><span class="legend-swatch prev"></span>' + esc(lang === "ru" ? "Прежний диапазон" : "Earlier range") + "</span>";
    if (cfg.ref != null) legend += '<span class="legend-item">' + esc(lang === "ru" ? "1.00× = std::string" : "1.00× = std::string") + "</span>";
    legendEl.innerHTML = legend;
  }
  const chartEl = document.getElementById("bench-chart");
  if (chartEl) chartEl.innerHTML = renderChartRowsHtml(cfg, true);
  const axisEl = document.getElementById("bench-axis");
  if (axisEl) axisEl.innerHTML = cfg.grid.map((value) => "<span>" + esc(fmtNum(value)) + (cfg.unit === "×" ? "×" : " " + cfg.unit) + "</span>").join("");
  const footEl = document.getElementById("bench-chart-foot");
  if (footEl) {
    const extra = benchGroup === "parallel"
      ? L(B("Note: earlier overall range across modes; per-mode split was not recorded then. Current-run pool start + stop and small-array overhead are shown below.", "Примечание: прежний общий диапазон по режимам; разбивка по режимам тогда не записывалась. Старт + стоп пула и накладные расходы на малых массивах — ниже."))
      : cfg.foot;
    footEl.textContent = (benchGroup === "parallel" && cfg.prevRange ? cfg.foot + " " : "") + (benchGroup === "parallel" ? extra : cfg.foot);
  }
  const extra = benchGroup === "parallel" ? BENCH.charts.parallel.extra : BENCH.charts[benchGroup].extra;
  const extraTitle = document.getElementById("bench-extra-title");
  if (extraTitle) extraTitle.textContent = L(extra.title);
  const extraLegend = document.getElementById("bench-extra-legend");
  if (extraLegend) extraLegend.innerHTML = '<span class="legend-item"><span class="legend-swatch cur"></span>' + esc(lang === "ru" ? "Текущий прогон" : "Current run") + '</span><span class="legend-item"><span class="legend-swatch prev"></span>' + esc(lang === "ru" ? "Прежний диапазон" : "Earlier range") + "</span>";
  const extraEl = document.getElementById("bench-extra");
  if (extraEl) {
    const extraCfg = { max: extra.max, grid: extra.grid, ref: extra.ref !== undefined ? extra.ref : null, rows: extra.rows, groupType: benchGroup, prevRange: null, scenario: {} };
    extraEl.innerHTML = renderChartRowsHtml(extraCfg, false);
  }
  const extraFoot = document.getElementById("bench-extra-foot");
  if (extraFoot) extraFoot.textContent = L(extra.foot);
  renderBenchDetail();
}

function renderBench() {
  if (PAGE !== "benchmarks") return;
  const tablesEl = document.getElementById("bench-tables");
  if (tablesEl) {
    tablesEl.innerHTML = BENCH.tables.map((table) =>
      '<div class="bench-block"><p class="block-title">' + esc(L(table.title)) + "</p>" + tableHtml(table.headers, table.rows) + "</div>"
    ).join("");
  }
  const caveatsEl = document.getElementById("bench-caveats");
  if (caveatsEl) {
    caveatsEl.innerHTML = BENCH.caveats.map((row) => row.length === 1
      ? '<tr><td colspan="2">' + esc(L(row[0])) + "</td></tr>"
      : "<tr><td><strong>" + esc(L(row[0])) + "</strong></td><td>" + esc(L(row[1])) + "</td></tr>"
    ).join("");
  }
  renderBenchCharts();
}

function initBench() {
  if (PAGE !== "benchmarks") return;
  const tabs = document.getElementById("bench-tabs");
  if (tabs) {
    tabs.addEventListener("click", (event) => {
      const btn = event.target.closest("[data-bench]");
      if (!btn) return;
      benchGroup = btn.getAttribute("data-bench");
      renderBenchCharts();
    });
  }
  const controls = document.getElementById("bench-controls-slot");
  if (controls) {
    controls.addEventListener("click", (event) => {
      const btn = event.target.closest("[data-scenario]");
      if (!btn) return;
      benchScenario = btn.getAttribute("data-scenario");
      const scenario = BENCH.charts.parallel.scenarios.find((item) => item.id === benchScenario);
      benchSelected.parallel = scenario.rows[0].id;
      renderBenchCharts();
    });
  }
  const chart = document.getElementById("bench-chart");
  if (chart) {
    chart.addEventListener("click", (event) => {
      const row = event.target.closest("[data-chart-row]");
      if (!row) return;
      benchSelected[benchGroup] = row.getAttribute("data-chart-row");
      renderBenchCharts();
    });
  }
}

function roadmapTagLabel(tagKey) {
  if (tagKey === "ok") return L(B("available", "доступно"));
  if (tagKey === "prog") return L(B("in validation", "на проверке"));
  return L(B("planned", "в планах"));
}

function renderRoadmap() {
  if (PAGE !== "roadmap") return;
  const statusEl = document.getElementById("road-status");
  if (statusEl) {
    statusEl.innerHTML = tableHtml(
      [B("Module or area", "Модуль или область"), B("Status", "Статус"), B("What is actually true now", "Что реально есть сейчас")],
      ROADMAP.available
    );
  }
  const progressEl = document.getElementById("road-progress");
  if (progressEl) {
    progressEl.innerHTML = ROADMAP.progress.map((item, index) => {
      const tags = (item.tags || []).map((tag) => '<span class="tag">' + esc(tag) + "</span>").join("");
      return '<article class="road-item"><div class="road-status-col"><span class="road-idx">P' + (index + 1) + '</span><span class="status-tag prog">' + esc(roadmapTagLabel("prog")) + "</span></div>" +
        '<div><h3 class="road-title">' + esc(L(item.title)) + '</h3><p class="road-body">' + esc(L(item.body)) + "</p>" + (tags ? '<div class="road-tags">' + tags + "</div>" : "") + "</div></article>";
    }).join("");
  }
  const plannedEl = document.getElementById("road-planned");
  if (plannedEl) {
    plannedEl.innerHTML = ROADMAP.planned.map((item, index) => {
      const tags = (item.tags || []).map((tag) => '<span class="tag">' + esc(tag) + "</span>").join("");
      return '<article class="road-item"><div class="road-status-col"><span class="road-idx">F' + (index + 1) + '</span><span class="status-tag plan">' + esc(roadmapTagLabel("plan")) + "</span></div>" +
        '<div><h3 class="road-title">' + esc(L(item.title)) + '</h3><p class="road-body">' + esc(L(item.body)) + "</p>" + (tags ? '<div class="road-tags">' + tags + "</div>" : "") + "</div></article>";
    }).join("");
  }
  const onlyEl = document.getElementById("road-only");
  if (onlyEl) {
    onlyEl.innerHTML = ROADMAP.only.map((item, index) => {
      const tags = (item.tags || []).map((tag) => '<span class="tag">' + esc(tag) + "</span>").join("");
      return '<article class="road-item only-plans"><div class="road-status-col"><span class="road-idx">O' + (index + 1) + '</span><span class="status-tag plan">' + esc(roadmapTagLabel("plan")) + "</span></div>" +
        '<div><h3 class="road-title">' + esc(L(item.title)) + '</h3><p class="road-body">' + esc(L(item.body)) + "</p>" + (tags ? '<div class="road-tags">' + tags + "</div>" : "") + "</div></article>";
    }).join("");
  }
  const communityEl = document.getElementById("road-community");
  if (communityEl) {
    communityEl.innerHTML = ROADMAP.community.map((item) =>
      '<div class="info-item"><h3>' + esc(L(item.title)) + "</h3><p>" + esc(L(item.body)) + "</p></div>"
    ).join("");
  }
}

function renderCommunity() {
  if (PAGE !== "community") return;
  const stepsEl = document.getElementById("community-steps");
  if (stepsEl) {
    stepsEl.innerHTML = COMMUNITY.steps.map((step, index) =>
      '<div class="step"><span class="step-num">' + String(index + 1).padStart(2, "0") + '</span><div class="step-body"><h3 class="step-title">' + esc(L(step.title)) + '</h3><p class="step-text">' + esc(L(step.text)) + "</p>" +
      codeCardHtml(step.code, "shell", "sh") + "</div></div>"
    ).join("");
  }
  const reportEl = document.getElementById("community-report");
  if (reportEl) {
    reportEl.innerHTML = COMMUNITY.report.map((row) => "<tr><td><strong>" + esc(L(row[0])) + "</strong></td><td>" + esc(L(row[1])) + "</td></tr>").join("");
  }
  const statusEl = document.getElementById("community-status");
  if (statusEl) {
    statusEl.innerHTML = '<table class="data-table"><thead><tr>' +
      [B("Area", "Область"), B("State", "Состояние"), B("Detail", "Детали")].map(renderHeadCell).join("") +
      "</tr></thead><tbody>" +
      COMMUNITY.status.map((row) => "<tr>" + row.map(renderCell).join("") + "</tr>").join("") +
      "</tbody></table>";
  }
  const claimsEl = document.getElementById("community-claims");
  if (claimsEl) {
    claimsEl.innerHTML = '<table class="data-table"><thead><tr>' +
      [B("Claim", "Утверждение"), B("Evidence on this site", "Подтверждение на сайте"), B("How to challenge it", "Как оспорить")].map(renderHeadCell).join("") +
      "</tr></thead><tbody>" +
      COMMUNITY.claims.map((row) => "<tr>" + row.map(renderCell).join("") + "</tr>").join("") +
      "</tbody></table>";
  }
}

function learnLevels() {
  if (!window.FTL_LEARN || !Array.isArray(window.FTL_LEARN.levels)) return [];
  return window.FTL_LEARN.levels;
}

function currentLearnLevel() {
  const levels = learnLevels();
  return levels.find((item) => item.id === learnLevel) || levels[0] || null;
}

function inlineFmt(text) {
  let html = esc(text);
  html = html.replace(/`([^`]+)`/g, "<code>$1</code>");
  html = html.replace(/\*\*([^*]+)\*\*/g, "<strong>$1</strong>");
  return html;
}

function learnCell(cell, tag) {
  if (cell && typeof cell === "object" && cell.href) {
    return "<" + tag + '><a href="' + esc(cell.href) + '">' + inlineFmt(L(cell.text)) + "</a></" + tag + ">";
  }
  const raw = (cell && typeof cell === "object") ? L(cell) : String(cell == null ? "" : cell);
  return "<" + tag + ">" + inlineFmt(raw) + "</" + tag + ">";
}

const RANDOM_DEMO_SNIPPET = ['ftl::random<uint16_t> cords;', 'const uint16_t a = cords.gen(0, 100);', 'const uint16_t b = cords.gen(0, 100);', '', 'ftl::random<int> dice(42u);', 'const int roll = dice.gen(1, 6);', 'const double unit = dice.real(0.0, 1.0);', 'const bool lucky = dice.chance(0.25);', 'const ftl::string token = dice.token(16);'].join("\n");
const POOL_DEMO_SNIPPET = ['ftl::mt::ThreadPool pool;', 'pool.set.workers(4).queue(64);', 'pool.parallelFor(8, [](size_t i) {', '    work(i);', '});', 'const int total = pool.parallelReduce(8, 0,', '    [](size_t i) { return static_cast<int>(i); },', '    [](int a, int b) { return a + b; });', 'pool.waitIdle();', 'pool.stop();'].join("\n");
const SERVER_WIDGET_DEFAULTS = { port: 8080, workers: 4, backlog: 1024, maxConn: 1024, idle: 30000, frameCodec: true, maxPayload: 4096, noDelay: true, reusePort: true };

function randomDemoValues() {
  const hex = "0123456789abcdef";
  let token = "";
  for (let i = 0; i < 32; i++) token += hex.charAt(Math.floor(Math.random() * 16));
  return {
    a: Math.floor(Math.random() * 101),
    b: Math.floor(Math.random() * 101),
    die: 1 + Math.floor(Math.random() * 6),
    real: Math.random().toFixed(4),
    lucky: Math.random() < 0.25 ? "true" : "false",
    token: token
  };
}

function randomChipsHtml(values) {
  const rows = [
    ["cord_a", String(values.a)],
    ["cord_b", String(values.b)],
    ["dice.gen(1, 6)", String(values.die)],
    ["real(0.0, 1.0)", values.real],
    ["chance(0.25)", values.lucky],
    ["token(16)", values.token]
  ];
  return rows.map((row) => '<span class="rand-chip"><code>' + esc(row[0]) + "</code><strong>" + esc(row[1]) + "</strong></span>").join("");
}

function serverSnippet(cfg) {
  const frameLine = cfg.frameCodec ? "true, " + cfg.maxPayload : "false";
  return [
    "ftl::net::Server<EchoHandler> server;",
    "server.set.address(ftl::net::Address::LoopbackIpv4(0))",
    "          .port(" + cfg.port + ").workers(" + cfg.workers + ")",
    "          .backlog(" + cfg.backlog + ").maxConnections(" + cfg.maxConn + ")",
    "          .idleTimeoutMs(" + cfg.idle + ")",
    "          .frameCodec(" + frameLine + ")",
    "          .tcpNoDelay(" + (cfg.noDelay ? "true" : "false") + ")",
    "          .reusePort(" + (cfg.reusePort ? "true" : "false") + ");",
    "",
    "if (server.start() != ftl::net::ReactorError::None) {",
    "    return 1;",
    "}",
    "const uint16_t port = server.port();",
    "const bool alive = server.running();",
    "const ftl::net::ServerStats stats = server.stats();",
    "server.stop();"
  ].join("\n");
}

function serverNumberField(labelKey, name, min, max, value) {
  return '<label class="widget-field"><span>' + esc(t(labelKey)) + '</span><input type="number" data-server-field="' + name + '" min="' + min + '" max="' + max + '" value="' + value + '"></label>';
}

function serverCheckField(labelKey, name, checked) {
  return '<label class="widget-check"><input type="checkbox" data-server-field="' + name + '"' + (checked ? " checked" : "") + "><span>" + esc(t(labelKey)) + "</span></label>";
}

function randomWidgetHtml() {
  return '<div class="learn-widget" data-widget="random">' +
    '<div class="widget-head"><span class="widget-title">' + esc(t("learn.w.random.title")) + '</span>' +
    '<button type="button" class="btn btn-sm" data-random-roll>' + esc(t("learn.w.random.btn")) + "</button></div>" +
    '<div class="widget-body">' +
      '<div class="random-grid" data-random-out>' + randomChipsHtml(randomDemoValues()) + "</div>" +
      '<p class="widget-note">' + esc(t("learn.w.random.note")) + "</p>" +
      '<div class="widget-snippet"><span class="widget-sublabel">' + esc(t("learn.w.random.snippet")) + "</span>" +
      codeCardHtml(RANDOM_DEMO_SNIPPET, "random_demo.cpp", "cpp") + "</div>" +
    "</div></div>";
}

function serverWidgetHtml() {
  const cfg = SERVER_WIDGET_DEFAULTS;
  const snippet = serverSnippet(cfg);
  return '<div class="learn-widget" data-widget="server">' +
    '<div class="widget-head"><span class="widget-title">' + esc(t("learn.w.server.title")) + '</span>' +
    '<button type="button" class="btn btn-sm" data-server-reset>' + esc(t("learn.w.server.reset")) + "</button></div>" +
    '<div class="widget-body">' +
      '<div class="widget-form">' +
        serverNumberField("learn.w.server.port", "port", 0, 65535, cfg.port) +
        serverNumberField("learn.w.server.workers", "workers", 1, 256, cfg.workers) +
        serverNumberField("learn.w.server.backlog", "backlog", 1, 65535, cfg.backlog) +
        serverNumberField("learn.w.server.maxConn", "maxConn", 1, 1048576, cfg.maxConn) +
        serverNumberField("learn.w.server.idle", "idle", 0, 3600000, cfg.idle) +
        serverNumberField("learn.w.server.maxPayload", "maxPayload", 16, 1048576, cfg.maxPayload) +
        '<div class="widget-checks">' +
          serverCheckField("learn.w.server.frame", "frameCodec", cfg.frameCodec) +
          serverCheckField("learn.w.server.nodelay", "noDelay", cfg.noDelay) +
          serverCheckField("learn.w.server.reuse", "reusePort", cfg.reusePort) +
        "</div>" +
      "</div>" +
      '<p class="widget-note">' + esc(t("learn.w.server.note")) + "</p>" +
      '<div class="widget-snippet"><span class="widget-sublabel">' + esc(t("learn.w.server.snippet")) + "</span>" +
      '<div class="code-card" data-lang="cpp"><div class="code-head"><span class="code-file">server_setup.cpp</span><button class="copy-btn" type="button" data-copy>' + COPY_ICON + "<span>" + esc(t("ui.copy")) + '</span></button></div><pre><code data-lang="cpp" data-hl="1" data-server-snippet>' + highlightCode(snippet, "cpp") + "</code></pre></div></div>" +
    "</div></div>";
}

function poolWidgetHtml() {
  const workers = [0, 1, 2, 3].map((w) =>
    '<div class="pool-worker" data-pool-worker="' + w + '">' +
      '<div class="pool-worker-head"><span>' + esc(t("learn.w.pool.workers").replace("{n}", String(w + 1))) + '</span><span class="pool-worker-state" data-worker-state>' + esc(t("learn.w.pool.idle")) + "</span></div>" +
      '<div class="pool-lane" data-worker-lane><span class="pool-lane-empty">—</span></div>' +
    "</div>"
  ).join("");
  let tasks = "";
  for (let i = 0; i < 8; i++) tasks += '<span class="pool-task" data-pool-task="' + i + '">i=' + i + "</span>";
  return '<div class="learn-widget" data-widget="pool">' +
    '<div class="widget-head"><span class="widget-title">' + esc(t("learn.w.pool.title")) + '</span>' +
    '<button type="button" class="btn btn-sm" data-pool-run>' + esc(t("learn.w.pool.btn")) + "</button></div>" +
    '<div class="widget-body">' +
      '<div class="pool-grid">' + workers + "</div>" +
      '<div class="pool-tasks">' + tasks + "</div>" +
      '<div class="pool-progress"><span class="micro" data-pool-progress-label>' + esc(t("learn.w.pool.progress").replace("{done}", "0").replace("{total}", "8")) + '</span><span class="pool-progress-track"><span class="pool-progress-fill" data-pool-progress-fill></span></span></div>' +
      '<div class="pool-sum micro" data-pool-sum>' + esc(t("learn.w.pool.sum").replace("{sum}", "—")) + "</div>" +
      '<p class="widget-note">' + esc(t("learn.w.pool.note")) + "</p>" +
      '<div class="widget-snippet"><span class="widget-sublabel">' + esc(t("learn.w.pool.snippet")) + "</span>" +
      codeCardHtml(POOL_DEMO_SNIPPET, "pool_demo.cpp", "cpp") + "</div>" +
    "</div></div>";
}

function renderLearnWidget(kind) {
  if (kind === "random") return randomWidgetHtml();
  if (kind === "server") return serverWidgetHtml();
  if (kind === "pool") return poolWidgetHtml();
  return "";
}

function renderLearnBlock(block) {
  if (!block) return "";
  if (block.t === "p") return '<p class="learn-p">' + inlineFmt(L(block.text)) + "</p>";
  if (block.t === "h") return '<h4 class="learn-subhead">' + inlineFmt(L(block.text)) + "</h4>";
  if (block.t === "code") {
    const lang = normalizeLang(block.lang) || detectLang(block.code, block.file);
    return '<div class="learn-code">' + codeCardHtml(block.code, block.file, lang) + "</div>";
  }
  if (block.t === "note") {
    const kind = ["tip", "why", "warn", "info"].indexOf(block.kind) !== -1 ? block.kind : "info";
    return '<aside class="learn-callout callout-' + kind + '"><span class="callout-tag">' + esc(t("learn.callout." + kind)) + '</span><div class="callout-body"><strong>' + inlineFmt(L(block.title)) + "</strong><p>" + inlineFmt(L(block.text)) + "</p></div></aside>";
  }
  if (block.t === "list") {
    return '<ul class="learn-list">' + (block.items || []).map((item) => "<li>" + inlineFmt(L(item)) + "</li>").join("") + "</ul>";
  }
  if (block.t === "steps") {
    return '<ol class="learn-numbered">' + (block.items || []).map((item) => "<li>" + inlineFmt(L(item)) + "</li>").join("") + "</ol>";
  }
  if (block.t === "table") {
    const head = (block.head || []).map((cell) => learnCell(cell, "th")).join("");
    const rows = (block.rows || []).map((row) => "<tr>" + row.map((cell) => learnCell(cell, "td")).join("") + "</tr>").join("");
    return '<div class="table-wrap learn-table-wrap"><table class="data-table learn-table"><thead><tr>' + head + "</tr></thead><tbody>" + rows + "</tbody></table></div>";
  }
  if (block.t === "widget") return renderLearnWidget(block.kind);
  if (block.t === "links") {
    return '<div class="learn-links">' + (block.items || []).map((item) =>
      '<a class="learn-link-card" href="' + esc(item.href) + '"><span>' + inlineFmt(L(item.text)) + '</span><span aria-hidden="true">→</span></a>'
    ).join("") + "</div>";
  }
  return "";
}

function renderLearnChapter(chapter) {
  return '<article class="learn-chapter" id="learn-' + esc(chapter.id) + '" data-chapter-id="' + esc(chapter.id) + '">' +
    '<header class="learn-chapter-head"><span class="learn-chapter-kicker">' + esc(chapter.kicker ? L(chapter.kicker) : chapter.id) + '</span>' +
    '<h3 class="learn-chapter-title">' + esc(L(chapter.title)) + "</h3></header>" +
    '<div class="learn-chapter-body">' + (chapter.blocks || []).map(renderLearnBlock).join("") + "</div></article>";
}

function renderLearnLevelNav(index, levels) {
  const prev = index > 0 ? levels[index - 1] : null;
  const next = index < levels.length - 1 ? levels[index + 1] : null;
  const prevHtml = prev
    ? '<button type="button" class="learn-nav-btn prev" data-learn-level="' + esc(prev.id) + '"><span>' + esc(t("learn.prev")) + "</span><strong>" + esc(L(prev.label)) + "</strong></button>"
    : "<span></span>";
  const nextHtml = next
    ? '<button type="button" class="learn-nav-btn next" data-learn-level="' + esc(next.id) + '"><span>' + esc(t("learn.next")) + "</span><strong>" + esc(L(next.label)) + "</strong></button>"
    : "<span></span>";
  return '<nav class="learn-level-nav" aria-label="Level navigation">' + prevHtml + nextHtml + "</nav>";
}

function updateLearnProgress() {
  if (PAGE !== "learn") return;
  const level = currentLearnLevel();
  const fill = document.getElementById("learn-progress-fill");
  if (!level) return;
  const total = level.chapters.length;
  const idx = Math.max(0, level.chapters.findIndex((item) => item.id === learnChapter));
  const labelEl = document.getElementById("learn-progress-label");
  if (labelEl) {
    labelEl.textContent = t("learn.progressLevel")
      .replace("{label}", L(level.label))
      .replace("{n}", String(idx + 1))
      .replace("{total}", String(total));
  }
  if (fill) fill.style.width = (total ? Math.round(((idx + 1) / total) * 100) : 0) + "%";
  document.querySelectorAll(".learn-toc-item").forEach((btn) => {
    const active = btn.getAttribute("data-chapter") === learnChapter;
    btn.classList.toggle("active", active);
    if (active) btn.setAttribute("aria-current", "true");
    else btn.removeAttribute("aria-current");
  });
}

function moveLearnIndicator() {
  const tabs = document.getElementById("learn-tabs");
  const indicator = document.getElementById("learn-tab-indicator");
  if (!tabs || !indicator) return;
  const active = tabs.querySelector(".learn-tab.active");
  if (!active || !active.offsetWidth) {
    indicator.style.opacity = "0";
    return;
  }
  indicator.style.opacity = "1";
  indicator.style.width = active.offsetWidth + "px";
  indicator.style.transform = "translateX(" + active.offsetLeft + "px)";
}

function stopPoolWidget() {
  if (poolRunTimer !== null) {
    window.clearInterval(poolRunTimer);
    poolRunTimer = null;
  }
}

function bindRandomWidget(root) {
  const box = root.querySelector('[data-widget="random"]');
  if (!box) return;
  const btn = box.querySelector("[data-random-roll]");
  const out = box.querySelector("[data-random-out]");
  if (!btn || !out) return;
  btn.addEventListener("click", () => {
    out.innerHTML = randomChipsHtml(randomDemoValues());
  });
}

function bindServerWidget(root) {
  const box = root.querySelector('[data-widget="server"]');
  if (!box) return;
  const codeEl = box.querySelector("[data-server-snippet]");
  const fields = Array.from(box.querySelectorAll("[data-server-field]"));
  const cfg = {};
  Object.keys(SERVER_WIDGET_DEFAULTS).forEach((key) => { cfg[key] = SERVER_WIDGET_DEFAULTS[key]; });
  const sync = () => {
    fields.forEach((el) => {
      const key = el.getAttribute("data-server-field");
      if (!Object.prototype.hasOwnProperty.call(SERVER_WIDGET_DEFAULTS, key)) return;
      if (el.type === "checkbox") {
        cfg[key] = el.checked;
        return;
      }
      let value = parseInt(el.value, 10);
      if (!Number.isFinite(value)) value = SERVER_WIDGET_DEFAULTS[key];
      const min = parseInt(el.getAttribute("min"), 10);
      const max = parseInt(el.getAttribute("max"), 10);
      if (Number.isFinite(min) && value < min) value = min;
      if (Number.isFinite(max) && value > max) value = max;
      cfg[key] = value;
    });
    const payloadEl = box.querySelector('[data-server-field="maxPayload"]');
    if (payloadEl) payloadEl.disabled = !cfg.frameCodec;
    if (codeEl) codeEl.innerHTML = highlightCode(serverSnippet(cfg), "cpp");
  };
  fields.forEach((el) => {
    el.addEventListener("input", sync);
    el.addEventListener("change", sync);
  });
  const resetBtn = box.querySelector("[data-server-reset]");
  if (resetBtn) {
    resetBtn.addEventListener("click", () => {
      fields.forEach((el) => {
        const key = el.getAttribute("data-server-field");
        if (!Object.prototype.hasOwnProperty.call(SERVER_WIDGET_DEFAULTS, key)) return;
        if (el.type === "checkbox") el.checked = !!SERVER_WIDGET_DEFAULTS[key];
        else el.value = String(SERVER_WIDGET_DEFAULTS[key]);
      });
      sync();
    });
  }
}

function bindPoolWidget(root) {
  const box = root.querySelector('[data-widget="pool"]');
  if (!box) return;
  const runBtn = box.querySelector("[data-pool-run]");
  const tasks = Array.from(box.querySelectorAll("[data-pool-task]"));
  const workers = Array.from(box.querySelectorAll("[data-pool-worker]"));
  const label = box.querySelector("[data-pool-progress-label]");
  const fill = box.querySelector("[data-pool-progress-fill]");
  const sumEl = box.querySelector("[data-pool-sum]");
  if (!runBtn) return;
  let running = false;
  const setTask = (index, state) => {
    if (tasks[index]) tasks[index].setAttribute("data-state", state);
  };
  const setWorker = (workerIndex, value, state, stateKey) => {
    const el = workers[workerIndex];
    if (!el) return;
    const lane = el.querySelector("[data-worker-lane]");
    const stateEl = el.querySelector("[data-worker-state]");
    if (lane) lane.innerHTML = value === "" ? '<span class="pool-lane-empty">—</span>' : esc(value);
    if (stateEl) stateEl.textContent = state;
    el.setAttribute("data-state", stateKey);
  };
  const update = (done) => {
    if (label) label.textContent = t("learn.w.pool.progress").replace("{done}", String(done)).replace("{total}", "8");
    if (fill) fill.style.width = String(Math.round((done / 8) * 100)) + "%";
  };
  const startFrame = (first, done) => {
    for (let w = 0; w < 4; w++) {
      const idx = first + w;
      setWorker(w, "i=" + idx, t("learn.w.pool.running"), "running");
      setTask(idx, "running");
    }
    update(done);
  };
  const finishFrame = (first, done) => {
    for (let w = 0; w < 4; w++) {
      const idx = first + w;
      setWorker(w, "i=" + idx, t("learn.w.pool.done"), "done");
      setTask(idx, "done");
    }
    update(done);
  };
  runBtn.addEventListener("click", () => {
    if (running) return;
    running = true;
    stopPoolWidget();
    tasks.forEach((el) => el.setAttribute("data-state", "pending"));
    workers.forEach((el, w) => setWorker(w, "", t("learn.w.pool.idle"), "idle"));
    if (sumEl) sumEl.textContent = t("learn.w.pool.sum").replace("{sum}", "—");
    update(0);
    let frame = 0;
    const tick = () => {
      if (frame === 0) startFrame(0, 0);
      else if (frame === 1) {
        finishFrame(0, 4);
        startFrame(4, 4);
      } else if (frame === 2) {
        finishFrame(4, 8);
        if (sumEl) sumEl.textContent = t("learn.w.pool.sum").replace("{sum}", "28");
        stopPoolWidget();
        running = false;
      }
      frame++;
    };
    tick();
    poolRunTimer = window.setInterval(() => {
      if (frame > 2) {
        stopPoolWidget();
        running = false;
        return;
      }
      tick();
    }, 650);
  });
}

function bindLearnWidgets(root) {
  if (!root) return;
  bindRandomWidget(root);
  bindServerWidget(root);
  bindPoolWidget(root);
}

function scrollToLearnChapter(id) {
  const el = document.getElementById("learn-" + id);
  if (!el) return;
  learnChapter = id;
  updateLearnProgress();
  const top = Math.max(0, el.getBoundingClientRect().top + window.scrollY - 126);
  window.scrollTo({ top: top, behavior: prefersReducedMotion() ? "auto" : "smooth" });
}

function renderLearn() {
  if (PAGE !== "learn") return;
  const panel = document.getElementById("learn-panel");
  const levels = learnLevels();
  if (!panel) return;
  stopPoolWidget();
  if (!levels.length) {
    panel.innerHTML = '<div class="docs-empty">' + esc(t("docs.empty")) + "</div>";
    return;
  }
  let levelIndex = levels.findIndex((item) => item.id === learnLevel);
  if (levelIndex < 0) levelIndex = 0;
  learnLevel = levels[levelIndex].id;
  const level = levels[levelIndex];
  if (!level.chapters.some((item) => item.id === learnChapter)) {
    learnChapter = level.chapters.length ? level.chapters[0].id : "";
  }
  document.querySelectorAll(".learn-tab").forEach((btn) => {
    const id = btn.getAttribute("data-level");
    const item = levels.find((lv) => lv.id === id);
    const labelEl = btn.querySelector(".learn-tab-label");
    const numEl = btn.querySelector(".learn-tab-num");
    if (item && labelEl) labelEl.textContent = L(item.label);
    if (item && numEl) numEl.textContent = item.num;
    const active = id === level.id;
    btn.classList.toggle("active", active);
    btn.setAttribute("aria-selected", active ? "true" : "false");
    btn.setAttribute("tabindex", active ? "0" : "-1");
  });
  const activeTab = document.getElementById("learn-tab-" + level.id);
  if (activeTab) panel.setAttribute("aria-labelledby", activeTab.id);
  const tocEl = document.getElementById("learn-toc");
  if (tocEl) {
    tocEl.innerHTML = level.chapters.map((chapter, index) =>
      '<button type="button" class="learn-toc-item' + (chapter.id === learnChapter ? " active" : "") + '" data-chapter="' + esc(chapter.id) + '">' +
      '<span class="learn-toc-num">' + String(index + 1).padStart(2, "0") + "</span>" +
      '<span class="learn-toc-label">' + esc(L(chapter.title)) + "</span></button>"
    ).join("");
  }
  const stepsEl = document.getElementById("learn-steps");
  if (stepsEl) {
    stepsEl.innerHTML = levels.map((item) =>
      '<button type="button" class="learn-step-btn' + (item.id === level.id ? " active" : "") + '" data-learn-level="' + esc(item.id) + '"' + (item.id === level.id ? ' aria-current="true"' : "") + ">" +
      '<span class="learn-step-num">' + esc(item.num) + "</span>" +
      '<span class="learn-step-text"><strong>' + esc(L(item.label)) + "</strong><small>" + esc(L(item.title)) + "</small></span></button>"
    ).join("");
  }
  const sideNote = document.getElementById("learn-side-note");
  if (sideNote) sideNote.textContent = t("learn.sideNote");
  panel.innerHTML =
    '<header class="learn-level-head">' +
      '<p class="eyebrow">' + esc(level.num) + " / " + esc(String(levels.length).padStart(2, "0")) + " · " + esc(L(level.label)) + "</p>" +
      '<h2 class="learn-level-title">' + esc(L(level.title)) + "</h2>" +
      '<p class="learn-level-lead">' + esc(L(level.lead)) + "</p>" +
      '<div class="learn-level-meta">' + (level.meta || []).map((item) => '<span class="meta-item">' + esc(L(item)) + "</span>").join("") + "</div>" +
    "</header>" +
    level.chapters.map(renderLearnChapter).join("") +
    renderLearnLevelNav(levelIndex, levels);
  bindLearnWidgets(panel);
  applyHighlight(panel);
  markReveal(panel);
  moveLearnIndicator();
  updateLearnProgress();
}

function setLearnLevel(id, options) {
  const levels = learnLevels();
  if (!levels.some((item) => item.id === id)) return;
  const opts = options || {};
  const changed = id !== learnLevel;
  learnLevel = id;
  writeStore(STORAGE_LEARN, learnLevel);
  if (opts.updateHash !== false) {
    try {
      window.history.replaceState(null, "", window.location.pathname + window.location.search + "#" + learnLevel);
    } catch (error) {
    }
  }
  if (changed) learnChapter = "";
  renderLearn();
  const panel = document.getElementById("learn-panel");
  if (panel && (changed || opts.scroll)) {
    const top = Math.max(0, panel.getBoundingClientRect().top + window.scrollY - 122);
    if (window.scrollY > top + 8 || opts.scroll) {
      window.scrollTo({ top: top, behavior: prefersReducedMotion() ? "auto" : "smooth" });
    }
  }
  if (opts.focus) {
    const tab = document.getElementById("learn-tab-" + id);
    if (tab) tab.focus();
  }
}

function learnTargetFromLocation() {
  const levels = learnLevels().map((item) => item.id);
  let hash = "";
  try {
    hash = decodeURIComponent(window.location.hash.replace(/^#/, "")).toLowerCase();
  } catch (error) {
    hash = "";
  }
  if (levels.indexOf(hash) !== -1) return hash;
  const stored = readStore(STORAGE_LEARN);
  if (stored && levels.indexOf(stored) !== -1) return stored;
  return levels[0] || "beginner";
}

function initLearn() {
  if (PAGE !== "learn") return;
  learnLevel = learnTargetFromLocation();
  const tabs = document.getElementById("learn-tabs");
  if (tabs) {
    tabs.addEventListener("click", (event) => {
      const btn = event.target.closest(".learn-tab");
      if (!btn) return;
      setLearnLevel(btn.getAttribute("data-level"), { scroll: false });
    });
    tabs.addEventListener("keydown", (event) => {
      const levels = learnLevels().map((item) => item.id);
      if (!levels.length) return;
      const current = Math.max(0, levels.indexOf(learnLevel));
      let next = current;
      if (event.key === "ArrowRight") next = (current + 1) % levels.length;
      else if (event.key === "ArrowLeft") next = (current - 1 + levels.length) % levels.length;
      else if (event.key === "Home") next = 0;
      else if (event.key === "End") next = levels.length - 1;
      else return;
      event.preventDefault();
      setLearnLevel(levels[next], { scroll: false, focus: true });
    });
  }
  const steps = document.getElementById("learn-steps");
  if (steps) {
    steps.addEventListener("click", (event) => {
      const btn = event.target.closest("[data-learn-level]");
      if (!btn) return;
      setLearnLevel(btn.getAttribute("data-learn-level"), { scroll: true });
    });
  }
  const toc = document.getElementById("learn-toc");
  if (toc) {
    toc.addEventListener("click", (event) => {
      const btn = event.target.closest("[data-chapter]");
      if (!btn) return;
      scrollToLearnChapter(btn.getAttribute("data-chapter"));
    });
  }
  const panel = document.getElementById("learn-panel");
  if (panel) {
    panel.addEventListener("click", (event) => {
      const navBtn = event.target.closest("[data-learn-level]");
      if (!navBtn) return;
      setLearnLevel(navBtn.getAttribute("data-learn-level"), { scroll: true });
    });
  }
  window.addEventListener("hashchange", () => {
    const levels = learnLevels().map((item) => item.id);
    let hash = "";
    try {
      hash = decodeURIComponent(window.location.hash.replace(/^#/, "")).toLowerCase();
    } catch (error) {
      hash = "";
    }
    if (levels.indexOf(hash) !== -1 && hash !== learnLevel) {
      setLearnLevel(hash, { updateHash: false, scroll: false });
    }
  });
  window.addEventListener("resize", () => { moveLearnIndicator(); });
  window.addEventListener("scroll", () => {
    if (learnScrollRaf) return;
    learnScrollRaf = window.requestAnimationFrame(() => {
      learnScrollRaf = 0;
      const level = currentLearnLevel();
      if (!level || !level.chapters.length) return;
      let active = level.chapters[0].id;
      level.chapters.forEach((chapter) => {
        const el = document.getElementById("learn-" + chapter.id);
        if (el && el.getBoundingClientRect().top <= 150) active = chapter.id;
      });
      if (active !== learnChapter) {
        learnChapter = active;
        updateLearnProgress();
      }
    });
  }, { passive: true });
}

function applyLanguage() {
  document.documentElement.setAttribute("lang", lang);
  document.title = t("meta." + PAGE + ".title");
  document.querySelectorAll("[data-i18n]").forEach((node) => {
    node.textContent = t(node.getAttribute("data-i18n"));
  });
  document.querySelectorAll("[data-i18n-placeholder]").forEach((node) => {
    node.setAttribute("placeholder", t(node.getAttribute("data-i18n-placeholder")));
  });
  document.querySelectorAll("[data-i18n-aria]").forEach((node) => {
    node.setAttribute("aria-label", t(node.getAttribute("data-i18n-aria")));
  });
  document.querySelectorAll(".copy-btn").forEach((btn) => {
    btn.classList.remove("copied");
    const label = btn.querySelector("span");
    if (label) label.textContent = t("ui.copy");
  });
  renderTelegram();
  if (PAGE === "index") renderIndex();
  else if (PAGE === "docs") renderDocs();
  else if (PAGE === "benchmarks") renderBench();
  else if (PAGE === "roadmap") renderRoadmap();
  else if (PAGE === "community") renderCommunity();
  else if (PAGE === "learn") renderLearn();
  applyHighlight(document);
  markReveal(document);
  document.dispatchEvent(new CustomEvent("ftl:lang", { detail: { lang: lang } }));
}

function telegramReady() {
  return typeof TELEGRAM_URL === "string" && (TELEGRAM_URL.indexOf("https://") === 0 || TELEGRAM_URL.indexOf("http://") === 0);
}

function renderTelegram() {
  const ready = telegramReady();
  document.querySelectorAll(".tg-link").forEach((el) => {
    el.classList.toggle("is-disabled", !ready);
    if (ready) {
      el.setAttribute("href", TELEGRAM_URL);
      el.setAttribute("target", "_blank");
      el.setAttribute("rel", "noopener");
      el.removeAttribute("aria-disabled");
    } else {
      el.removeAttribute("href");
      el.removeAttribute("target");
      el.removeAttribute("rel");
      el.setAttribute("aria-disabled", "true");
    }
    const label = el.querySelector("span[data-i18n]");
    if (label) label.textContent = ready ? t("community.telegram.btn") : t("tg.notConfiguredShort");
  });
  const handle = document.getElementById("tg-handle");
  if (handle) handle.textContent = ready ? TELEGRAM_URL.replace("https://t.me/", "@").replace("https://", "").replace("http://", "") : "@kaban2402";
}

function initChrome() {
  const storedLang = readStore(STORAGE_LANG);
  const storedTheme = readStore(STORAGE_THEME);
  lang = storedLang === "ru" ? "ru" : "en";
  theme = storedTheme === "light" ? "light" : "dark";
  const nav = document.getElementById("primary-nav");
  if (nav) {
    nav.querySelectorAll("a[data-nav]").forEach((link) => {
      const active = link.getAttribute("data-nav") === PAGE;
      link.classList.toggle("active", active);
      if (active) link.setAttribute("aria-current", "page");
    });
  }
  const langBtn = document.getElementById("lang-toggle");
  if (langBtn) {
    langBtn.addEventListener("click", () => {
      lang = lang === "en" ? "ru" : "en";
      writeStore(STORAGE_LANG, lang);
      applyLanguage();
    });
  }
  const themeBtn = document.getElementById("theme-toggle");
  if (themeBtn) {
    themeBtn.addEventListener("click", () => {
      theme = theme === "dark" ? "light" : "dark";
      writeStore(STORAGE_THEME, theme);
      applyTheme();
    });
  }
  const menuBtn = document.getElementById("menu-toggle");
  if (menuBtn && nav) {
    const setMenu = (open) => {
      nav.classList.toggle("open", open);
      menuBtn.setAttribute("aria-expanded", open ? "true" : "false");
    };
    menuBtn.addEventListener("click", () => setMenu(!nav.classList.contains("open")));
    nav.querySelectorAll("a").forEach((link) => link.addEventListener("click", () => setMenu(false)));
    document.addEventListener("keydown", (event) => {
      if (event.key === "Escape") setMenu(false);
    });
    window.addEventListener("resize", () => {
      if (window.innerWidth > 980) setMenu(false);
    });
  }
}

function initCopy() {
  document.addEventListener("click", (event) => {
    const btn = event.target.closest("[data-copy]");
    if (!btn) return;
    const host = btn.closest(".code-card");
    const code = host ? host.querySelector("pre code") : null;
    if (!code) return;
    const text = code.textContent;
    const done = () => {
      btn.classList.add("copied");
      const label = btn.querySelector("span");
      if (label) label.textContent = t("ui.copied");
      window.setTimeout(() => {
        btn.classList.remove("copied");
        if (label) label.textContent = t("ui.copy");
      }, 1600);
    };
    const fallback = () => {
      const area = document.createElement("textarea");
      area.value = text;
      area.setAttribute("readonly", "");
      area.style.position = "fixed";
      area.style.opacity = "0";
      document.body.appendChild(area);
      area.select();
      try {
        document.execCommand("copy");
        done();
      } catch (error) {
        return;
      } finally {
        area.remove();
      }
    };
    if (navigator.clipboard && navigator.clipboard.writeText) {
      navigator.clipboard.writeText(text).then(done).catch(fallback);
    } else {
      fallback();
    }
  });
}

function init() {
  initChrome();
  initCopy();
  initReveal();
  if (PAGE === "docs") initDocs();
  if (PAGE === "benchmarks") initBench();
  if (PAGE === "learn") initLearn();
  window.FTL = {
    t: t,
    L: L,
    getLang: function () { return lang; },
    getTheme: function () { return theme; },
    getLearnLevel: function () { return learnLevel; },
    highlight: highlightCode,
    TELEGRAM_URL: TELEGRAM_URL
  };
  applyTheme();
  applyLanguage();
}

init();
