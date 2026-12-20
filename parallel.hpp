#pragma once

// Declarative parallel layer over ftl::sf::Scheduler: chunked loops, deterministic
// reductions, transforms, structured task groups, staged pipelines and
// cache-line isolated thread-local slots.
// Декларативный параллельный слой поверх ftl::sf::Scheduler: чанковые циклы,
// детерминированные редукции, трансформации, группы задач, конвейеры и
// потоколокальные слоты с раздельными кэш-линиями.

#include "alloc.hpp"
#include "config.hpp"
#include "diagnostics.hpp"
#include "mt.hpp"
#include "scheduler.hpp"
#include "span.hpp"
#include "types.hpp"

#include "concepts.hpp"
#include "types.hpp"
#include "fmt.hpp"
#include "limits.hpp"
#include "placement.hpp"
#include "source_location.hpp"
#include "traits.hpp"
#include "utility.hpp"

#ifndef FTL_CACHE_LINE
#define FTL_CACHE_LINE 64
#endif

static_assert(FTL_CACHE_LINE >= 16 &&
                  (FTL_CACHE_LINE & (FTL_CACHE_LINE - 1)) == 0,
              "FTL_CACHE_LINE must be a power of two >= 16");

namespace ftl {
namespace mt {

using usize = ftl::Size;
using u32 = ftl::Uint32;
using u64 = ftl::Uint64;
using iptr = ftl::IntPtr;
using uptr = ftl::UintPtr;

inline constexpr usize kAutoChunkSize = static_cast<usize>(-1);
inline constexpr u32 kInvalidWorkerIndex = ftl::sf::Scheduler::kInvalidWorkerIndex;

enum class ExecMode : ftl::Uint8 {
    Static = 0,
    Dynamic = 1,
    Guided = 2
};

enum class Status : ftl::Uint8 {
    Ok = 0,
    Empty = 1,
    Backpressure = 2,
    Stopped = 3,
    InvalidArgument = 4,
    NestedWait = 5,
    NestedInline = 6,
    OutOfMemory = 7
};

[[nodiscard]] constexpr const char* StatusName(Status status) noexcept {
    switch (status) {
        case Status::Ok: return "Ok";
        case Status::Empty: return "Empty";
        case Status::Backpressure: return "Backpressure";
        case Status::Stopped: return "Stopped";
        case Status::InvalidArgument: return "InvalidArgument";
        case Status::NestedWait: return "NestedWait";
        case Status::NestedInline: return "NestedInline";
        case Status::OutOfMemory: return "OutOfMemory";
    }
    return "Unknown";
}

struct ParallelOptions {
    ExecMode mode = ExecMode::Static;
    // 0 selects the executor worker count; values above the pool or hardware
    // concurrency are clamped and diagnosed in checking builds.
    // 0 выбирает число рабочих потоков исполнителя; значения выше пула или
    // аппаратной конкурентности ограничиваются с диагностикой в проверяющих сборках.
    u32 threadCount = 0;
    // kAutoChunkSize selects an automatic cache-line rounded chunk; 0 is
    // diagnosed as invalid and treated as automatic as well.
    // kAutoChunkSize выбирает автоматический чанк, кратный кэш-линии; 0
    // диагностируется как некорректное значение и тоже трактуется как авто.
    usize chunkSize = kAutoChunkSize;
    // 0 infers the element size from span/pointer overloads; the raw count
    // overload uses byte-sized index elements.
    // 0 выводит размер элемента из перегрузок span/указателя; перегрузка
    // только с count считает элемент байтовым индексом.
    u32 elementBytes = 0;
    usize minParallelCount = 256;
    u32 maxChunksPerParticipant = 4;
};

struct Chunk {
    usize Begin;
    usize End;
};

namespace detail {
struct ParallelSubmitProbe {
    void operator()() noexcept {}
};
} // namespace detail

// Executor contract: Submit(Task) and Submit(callable) are non-blocking and
// return false on rejection/backpressure; an accepted callable is invoked as
// void() on a worker and its destructor runs exactly once on completion,
// rejection, or discard (drop-aware for guarded parallel jobs).
// Контракт исполнителя: Submit(Task) и Submit(callable) неблокирующие и
// возвращают false при отказе/backpressure; принятая функция вызывается как
// void() в рабочем потоке, её деструктор ровно один раз при завершении,
// отказе или отбрасывании (учёт отказа для защищённых параллельных задач).
template <typename T>
concept ParallelExecutor = requires(T& executor, ftl::sf::Scheduler::Task task) {
    { executor.Submit(task) } -> ftl::ConvertibleTo<bool>;
    { executor.Submit(detail::ParallelSubmitProbe{}) } -> ftl::ConvertibleTo<bool>;
    { executor.IsRunning() } -> ftl::ConvertibleTo<bool>;
    { executor.IsWorkerThread() } -> ftl::ConvertibleTo<bool>;
    { executor.WorkerCount() } -> ftl::ConvertibleTo<u32>;
};

namespace detail {

// Checking builds: debug diagnostics or SF safety level Medium and above.
// Проверяющие сборки: debug-диагностика или уровень безопасности Medium+.
inline constexpr bool kParallelChecks = ftl::sf::kBoundsChecks;

// Live allocation ledger for regression tests; only state/slow-path allocs.
// Учёт живых выделений для регрессионных тестов; только состояние/медленный путь.
inline Atomic<u64> gParallelLiveAllocations{0};

inline void* ParallelAlloc(usize bytes, usize alignment) noexcept {
    void* pointer = ftl::mt::alloc(bytes, alignment);
    if (pointer != nullptr) {
        gParallelLiveAllocations.fetch_add(1, MemoryOrder::Relaxed);
    }
    return pointer;
}

inline void ParallelFree(void* pointer) noexcept {
    if (pointer != nullptr) {
        gParallelLiveAllocations.fetch_sub(1, MemoryOrder::Relaxed);
        ftl::mt::dealloc(pointer);
    }
}

[[nodiscard]] inline u64 LiveParallelAllocations() noexcept {
    return gParallelLiveAllocations.load(MemoryOrder::Acquire);
}

inline u32 HardwareConcurrencyCached() noexcept {
    static const u32 cached = []() noexcept -> u32 {
        const u32 count = ThisThread::hardware_concurrency();
        return count == 0 ? 1u : count;
    }();
    return cached;
}

inline void WarnAt(const char* id, const char* en, const char* ru,
                   const ftl::SourceLocation& loc) noexcept {
    if constexpr (kParallelChecks) {
        char line[1024];
        ftl::fmt::TextBuilder builder(line, sizeof(line));
        builder.Append(loc.file_name());
        builder.AppendChar(':');
        builder.AppendUint(static_cast<u64>(loc.line()));
        builder.AppendChar(':');
        builder.AppendUint(static_cast<u64>(loc.column()));
        builder.Append(": warning: [");
        builder.Append(id);
        builder.Append("] EN: ");
        builder.Append(en);
        builder.Append(" | RU: ");
        builder.Append(ru);
        builder.AppendChar('\n');
        (void)ftl::fmt::WriteStderr(line, builder.Length());
    } else {
        (void)id;
        (void)en;
        (void)ru;
        (void)loc;
    }
}

inline void Warn(const char* id, const char* en, const char* ru,
                 const ftl::SourceLocation& loc) noexcept {
    if constexpr (kParallelChecks) {
        WarnAt(id, en, ru, loc);
    } else {
        (void)id;
        (void)en;
        (void)ru;
        (void)loc;
    }
}

inline void WarnEmpty(const ftl::SourceLocation& loc) noexcept {
    Warn("FTL-MT-01",
         "empty range: no work scheduled, status Empty returned.",
         "пустой диапазон: работа не планируется, возвращён статус Empty.",
         loc);
}

inline void WarnUseAfterStop(const char* what,
                             const ftl::SourceLocation& loc) noexcept {
    if constexpr (kParallelChecks) {
        char messageEn[192];
        char messageRu[224];
        ftl::fmt::TextBuilder english(messageEn, sizeof(messageEn));
        english.Append(what);
        english.Append(" used while inactive/stopped; rejecting or running inline.");
        ftl::fmt::TextBuilder russian(messageRu, sizeof(messageRu));
        russian.Append(what);
        russian.Append(" использован в неактивном/остановленном состоянии; отказ или inline.");
        Warn("FTL-MT-09", messageEn, messageRu, loc);
    } else {
        (void)what;
        (void)loc;
    }
}

inline void WarnNestedWait(const ftl::SourceLocation& loc) noexcept {
    Warn("FTL-MT-10",
         "nested wait inside the same task group detected; returning NestedWait to avoid deadlock.",
         "вложенное ожидание внутри той же группы задач; возвращён NestedWait во избежание deadlock.",
         loc);
}

inline void WarnSmallArray(usize count, const ftl::SourceLocation& loc) noexcept {
    if constexpr (kParallelChecks) {
        char messageEn[192];
        char messageRu[224];
        ftl::fmt::TextBuilder english(messageEn, sizeof(messageEn));
        english.Append("small range N=");
        english.AppendUint(static_cast<u64>(count));
        english.Append(" below parallel threshold; use a plain loop or N=1 inline path.");
        ftl::fmt::TextBuilder russian(messageRu, sizeof(messageRu));
        russian.Append("малый диапазон N=");
        russian.AppendUint(static_cast<u64>(count));
        russian.Append(" ниже порога параллелизма; используй обычный цикл или inline N=1.");
        Warn("FTL-MT-06", messageEn, messageRu, loc);
    } else {
        (void)count;
        (void)loc;
    }
}

inline usize Gcd(usize a, usize b) noexcept {
    while (b != 0) {
        const usize t = a % b;
        a = b;
        b = t;
    }
    return a;
}

inline usize CacheLineElements(usize elementBytes) noexcept {
    if (elementBytes == 0) {
        elementBytes = 1;
    }
    const usize divisor =
        Gcd(static_cast<usize>(FTL_CACHE_LINE), elementBytes);
    return divisor == 0 ? 1 : static_cast<usize>(FTL_CACHE_LINE) / divisor;
}

inline usize AlignedPrefixElements(const void* base, usize elementBytes,
                                   usize count) noexcept {
    if (base == nullptr || elementBytes == 0 || count == 0) {
        return 0;
    }
    const usize misalign = static_cast<usize>(
        reinterpret_cast<uptr>(base) % static_cast<uptr>(FTL_CACHE_LINE));
    if (misalign == 0) {
        return 0;
    }
    const usize divisor = Gcd(static_cast<usize>(FTL_CACHE_LINE), elementBytes);
    if (misalign % divisor != 0) {
        return 0;
    }
    const usize period = static_cast<usize>(FTL_CACHE_LINE) / divisor;
    const usize limit = period < count ? period : count;
    const usize step = elementBytes % static_cast<usize>(FTL_CACHE_LINE);
    const usize line = static_cast<usize>(FTL_CACHE_LINE);
    for (usize prefix = 0; prefix < limit; ++prefix) {
        if ((misalign + (prefix * step) % line) % line == 0) {
            return prefix;
        }
    }
    return 0;
}

inline usize LcmCapped(usize a, usize b) noexcept {
    if (a == 0 || b == 0) {
        return 1;
    }
    const usize g = Gcd(a, b);
    const usize reduced = a / g;
    constexpr usize kMaxAlignElements = 4096;
    if (reduced > kMaxAlignElements / b) {
        return a > b ? a : b;
    }
    const usize value = reduced * b;
    return value > kMaxAlignElements ? a > b ? a : b : value;
}

inline usize AlignChunkSize(usize chunk, usize alignElements) noexcept {
    if (alignElements == 0) {
        alignElements = 1;
    }
    if (chunk == 0) {
        chunk = 1;
    }
    const usize rem = chunk % alignElements;
    if (rem != 0) {
        const usize add = alignElements - rem;
        const usize maxValue = static_cast<usize>(-1);
        if (chunk <= maxValue - add) {
            chunk += add;
        } else {
            chunk = maxValue - (maxValue % alignElements);
        }
    }
    return chunk;
}

struct WorkerDecision {
    u32 Desired = 1;
    bool Small = false;
};

inline WorkerDecision ResolveWorkers(u32 poolWorkers, usize count,
                                     const ParallelOptions& options,
                                     const ftl::SourceLocation& loc) noexcept {
    WorkerDecision decision;
    u32 pool = poolWorkers == 0 ? 1u : poolWorkers;
    if (options.chunkSize == 0) {
        Warn("FTL-MT-04",
             "chunkSize == 0 is invalid; automatic chunk sizing is used instead.",
             "chunkSize == 0 некорректен; используется автоматический размер чанка.",
             loc);
    }
    u32 requested = options.threadCount == 0 ? pool : options.threadCount;
    if (options.threadCount != 0) {
        const u32 hardware = HardwareConcurrencyCached();
        if (options.threadCount > hardware) {
            Warn("FTL-MT-03",
                 "threadCount exceeds hardware concurrency (oversubscription); clamped to executor workers.",
                 "threadCount превышает аппаратную конкурентность (переподписка); ограничен рабочими потоками исполнителя.",
                 loc);
        }
    }
    if (requested > pool) {
        if (options.threadCount != 0) {
            const u32 hardware = HardwareConcurrencyCached();
            if (options.threadCount <= hardware) {
                Warn("FTL-MT-03",
                     "threadCount exceeds executor worker count; clamped to executor workers.",
                     "threadCount превышает число рабочих потоков исполнителя; ограничен рабочими потоками.",
                     loc);
            }
        }
        requested = pool;
    }
    if (requested == 0) {
        requested = 1;
    }
    if (requested > pool) {
        requested = pool;
    }
    if (count > 0 && count < options.minParallelCount) {
        decision.Small = true;
        WarnSmallArray(count, loc);
    }
    decision.Desired = requested;
    return decision;
}

struct ChunkPlan {
    usize Prefix = 0;
    usize ChunkSize = 1;
    usize FullChunks = 0;
    usize ChunkEnd = 0;
    usize TailBegin = 0;
    usize TailCount = 0;
};

inline ChunkPlan MakeChunkPlan(usize count, usize strideElements,
                               usize elementBytes, const void* baseAddress,
                               u32 workers,
                               const ParallelOptions& options) noexcept {
    ChunkPlan plan;
    if (count == 0) {
        return plan;
    }
    if (strideElements == 0) {
        strideElements = 1;
    }
    plan.Prefix = AlignedPrefixElements(baseAddress, elementBytes, count);
    if (plan.Prefix >= count) {
        plan.Prefix = 0;
    }
    const usize regionCount = count - plan.Prefix;
    usize chunk = 0;
    if (options.chunkSize == 0 || options.chunkSize == kAutoChunkSize ||
        options.chunkSize > regionCount) {
        usize factor = 1;
        if (options.mode == ExecMode::Dynamic ||
            options.mode == ExecMode::Guided) {
            factor = options.maxChunksPerParticipant == 0
                         ? 1
                         : static_cast<usize>(options.maxChunksPerParticipant);
        }
        usize targets = static_cast<usize>(workers == 0 ? 1 : workers) * factor;
        if (targets == 0 || targets > regionCount) {
            targets = regionCount;
        }
        chunk = regionCount / targets +
                ((regionCount % targets) != 0 ? 1 : 0);
        if (chunk == 0) {
            chunk = 1;
        }
    } else {
        chunk = options.chunkSize;
    }
    chunk = AlignChunkSize(chunk, strideElements);
    if (chunk > regionCount) {
        chunk = regionCount;
    }
    if (chunk == 0) {
        chunk = 1;
    }
    plan.ChunkSize = chunk;
    plan.FullChunks = regionCount / chunk;
    plan.ChunkEnd = plan.Prefix + plan.FullChunks * chunk;
    plan.TailBegin = plan.ChunkEnd;
    plan.TailCount = count - plan.TailBegin;
    return plan;
}

inline bool PointerRangeFits(const void* data, usize count,
                             usize elementBytes,
                             const ftl::SourceLocation& loc) noexcept {
    if (count == 0) {
        return true;
    }
    if (data == nullptr) {
        Warn("FTL-MT-11",
             "null data pointer with non-zero count.",
             "нулевой указатель данных при ненулевом количестве элементов.",
             loc);
        return false;
    }
    if (elementBytes == 0) {
        elementBytes = 1;
    }
    const usize maxValue = static_cast<usize>(-1);
    if (count > maxValue / elementBytes) {
        Warn("FTL-MT-05",
             "end-begin byte size overflows address space.",
             "размер end-begin в байтах переполняет адресное пространство.",
             loc);
        return false;
    }
    const u64 base = static_cast<u64>(reinterpret_cast<uptr>(data));
    const u64 bytes = static_cast<u64>(count) * static_cast<u64>(elementBytes);
    if (base > ftl::NumericLimits<u64>::max() - bytes) {
        Warn("FTL-MT-05",
             "end pointer arithmetic overflow detected.",
             "обнаружено переполнение арифметики указателя конца.",
             loc);
        return false;
    }
    return true;
}

inline bool ValidateCountOverflow(usize count, const ftl::SourceLocation& loc) noexcept {
    constexpr usize kMaxReasonable = static_cast<usize>(-1) / 2;
    if (count > kMaxReasonable) {
        Warn("FTL-MT-05",
             "range end-begin overflows index arithmetic.",
             "конец-начало диапазона переполняет арифметику индексов.",
             loc);
        return false;
    }
    return true;
}

// Drop-aware scheduler closure: counts completion on run or discard, so raw
// task discard during Scheduler::Stop(false) cannot hang a Latch.
// Закрытие с учётом отказа: завершает учёт при выполнении или отбрасывании,
// чтобы отбрасывание задач при Scheduler::Stop(false) не вешало Latch.
template <typename JobType>
struct GuardedJobTask {
    JobType* Target = nullptr;
    usize Slot = 0;
    bool Ran = false;

    GuardedJobTask(JobType* target, usize slot) noexcept
        : Target(target), Slot(slot), Ran(false) {}
    GuardedJobTask(GuardedJobTask&& other) noexcept
        : Target(other.Target), Slot(other.Slot), Ran(other.Ran) {
        other.Target = nullptr;
        other.Slot = 0;
        other.Ran = false;
    }
    GuardedJobTask(const GuardedJobTask&) = delete;
    GuardedJobTask& operator=(const GuardedJobTask&) = delete;
    GuardedJobTask& operator=(GuardedJobTask&&) = delete;

    ~GuardedJobTask() noexcept {
        if (Target != nullptr) {
            if (!Ran) {
                Target->MarkDropped();
            }
            Target->Done.count_down();
        }
    }

    void operator()() noexcept {
        if (Target != nullptr) {
            Ran = true;
            Target->RunSlot(Slot);
        }
    }
};

template <typename Runner>
struct ChunkJob {
    Runner* Run;
    usize Count;
    usize Prefix;
    usize ChunkSize;
    usize FullChunks;
    usize ChunkEnd;
    usize Participants;
    ExecMode Mode;
    Atomic<usize> Next;
    Atomic<u32> Dropped;
    Latch Done;
    bool SlotRan[ftl::sf::Scheduler::kMaxWorkers];

    ChunkJob(Runner* runner, usize count, const ChunkPlan& plan,
             usize participants, ExecMode mode) noexcept
        : Run(runner),
          Count(count),
          Prefix(plan.Prefix),
          ChunkSize(plan.ChunkSize),
          FullChunks(plan.FullChunks),
          ChunkEnd(plan.ChunkEnd),
          Participants(participants),
          Mode(mode),
          Next(0),
          Dropped(0),
          Done(static_cast<ftl::Uint32>(participants)) {
        for (usize i = 0; i < static_cast<usize>(ftl::sf::Scheduler::kMaxWorkers);
             ++i) {
            SlotRan[i] = false;
        }
    }

    void MarkDropped() noexcept {
        Dropped.fetch_add(1, MemoryOrder::Relaxed);
    }

    void CancelOneDropped() noexcept {
        u32 value = Dropped.load(MemoryOrder::Relaxed);
        while (value != 0) {
            if (Dropped.compare_exchange_weak(value, value - 1,
                                              MemoryOrder::Relaxed,
                                              MemoryOrder::Relaxed)) {
                return;
            }
        }
    }

    void RunChunk(usize chunk) noexcept {
        const usize begin = Prefix + chunk * ChunkSize;
        usize end = begin + ChunkSize;
        if (end > ChunkEnd || end > Count || end < begin) {
            end = ChunkEnd < Count ? ChunkEnd : Count;
        }
        (*Run)(begin, end);
    }

    void RunStaticSlot(usize slot) noexcept {
        if (slot >= Participants) {
            return;
        }
        const usize base = FullChunks / Participants;
        const usize rem = FullChunks % Participants;
        const usize startChunk = slot * base + (slot < rem ? slot : rem);
        const usize chunkCount = base + (slot < rem ? 1 : 0);
        if (chunkCount == 0) {
            return;
        }
        const usize begin = Prefix + startChunk * ChunkSize;
        usize end = Prefix + (startChunk + chunkCount) * ChunkSize;
        if (end > ChunkEnd || end > Count || end < begin) {
            end = ChunkEnd < Count ? ChunkEnd : Count;
        }
        (*Run)(begin, end);
    }

    void RunDynamic() noexcept {
        for (;;) {
            const usize chunk = Next.fetch_add(1, MemoryOrder::Relaxed);
            if (chunk >= FullChunks) {
                return;
            }
            RunChunk(chunk);
        }
    }

    void RunGuided() noexcept {
        const usize divisor = Participants == 0 ? 2 : Participants * 2;
        for (;;) {
            usize start = Next.load(MemoryOrder::Relaxed);
            if (start >= FullChunks) {
                return;
            }
            const usize remaining = FullChunks - start;
            usize take = remaining / divisor;
            if (take == 0) {
                take = 1;
            }
            if (take > remaining) {
                take = remaining;
            }
            const usize desired = start + take;
            if (!Next.compare_exchange_weak(start, desired, MemoryOrder::Relaxed,
                                            MemoryOrder::Relaxed)) {
                continue;
            }
            const usize endChunk = start + take;
            const usize begin = Prefix + start * ChunkSize;
            usize end = Prefix + endChunk * ChunkSize;
            if (end > ChunkEnd || end > Count || end < begin) {
                end = ChunkEnd < Count ? ChunkEnd : Count;
            }
            (*Run)(begin, end);
        }
    }

    void RunSlot(usize slot) noexcept {
        if (Mode == ExecMode::Static) {
            RunStaticSlot(slot);
            if (slot < static_cast<usize>(ftl::sf::Scheduler::kMaxWorkers)) {
                SlotRan[slot] = true;
            }
        } else if (Mode == ExecMode::Dynamic) {
            RunDynamic();
        } else {
            RunGuided();
        }
    }
};

template <typename ExecutorT, typename Runner>
Status LaunchChunks(ExecutorT& executor, usize count, usize strideElements,
                    usize elementBytes, const void* baseAddress,
                    Runner& runner, const ParallelOptions& options,
                    const ftl::SourceLocation& loc) noexcept {
    if (count == 0) {
        WarnEmpty(loc);
        return Status::Empty;
    }
    if (!ValidateCountOverflow(count, loc)) {
        return Status::InvalidArgument;
    }
    const WorkerDecision decision =
        ResolveWorkers(executor.WorkerCount(), count, options, loc);
    const ChunkPlan plan = MakeChunkPlan(
        count, strideElements, elementBytes, baseAddress, decision.Desired,
        options);
    const bool inlineOnly = decision.Small || decision.Desired <= 1 ||
                            plan.FullChunks <= 1;
    const bool running = executor.IsRunning();
    if (!running) {
        WarnUseAfterStop("ParallelFor", loc);
        runner(0, count);
        return Status::Stopped;
    }
    if (executor.IsWorkerThread()) {
        runner(0, count);
        return Status::NestedInline;
    }
    if (inlineOnly) {
        runner(0, count);
        return Status::Ok;
    }

    usize participants = static_cast<usize>(decision.Desired);
    if (participants > plan.FullChunks) {
        participants = plan.FullChunks;
    }
    if (participants > static_cast<usize>(ftl::sf::Scheduler::kMaxWorkers)) {
        participants = static_cast<usize>(ftl::sf::Scheduler::kMaxWorkers);
    }
    if (participants <= 1) {
        runner(0, count);
        return Status::Ok;
    }

    ChunkJob<Runner> job(&runner, count, plan, participants, options.mode);
    const u32 attempts = static_cast<u32>(participants - 1);
    bool backpressure = false;
    for (u32 i = 0; i < attempts; ++i) {
        if (!backpressure) {
            if (executor.Submit(GuardedJobTask<ChunkJob<Runner>>(
                    &job, static_cast<usize>(i)))) {
                // accepted; destructor accounts completion or drop
            } else {
                backpressure = true;
                job.CancelOneDropped();
            }
        } else {
            job.Done.count_down();
        }
    }

    if (plan.Prefix != 0) {
        runner(0, plan.Prefix);
    }
    if (options.mode == ExecMode::Static) {
        job.RunStaticSlot(participants - 1);
        if (plan.TailCount != 0) {
            runner(plan.TailBegin, count);
        }
        job.Done.count_down();
        job.Done.wait();
        for (usize slot = 0; slot < static_cast<usize>(attempts); ++slot) {
            if (!job.SlotRan[slot]) {
                job.RunStaticSlot(slot);
            }
        }
    } else if (options.mode == ExecMode::Dynamic) {
        job.RunDynamic();
        if (plan.TailCount != 0) {
            runner(plan.TailBegin, count);
        }
        job.Done.count_down();
        job.Done.wait();
    } else {
        job.RunGuided();
        if (plan.TailCount != 0) {
            runner(plan.TailBegin, count);
        }
        job.Done.count_down();
        job.Done.wait();
    }
    Status status = backpressure ? Status::Backpressure : Status::Ok;
    if (job.Dropped.load(MemoryOrder::Relaxed) != 0) {
        status = Status::Stopped;
    }
    return status;
}

} // namespace detail

// ---------------------------------------------------------------------------
// Executor: owns the scheduler and exposes explicit thread-count startup.
// Executor: владеет планировщиком и явно задаёт число потоков при запуске.
// ---------------------------------------------------------------------------
class Executor {
public:
    explicit Executor(u32 threadCount = 0, u32 queueCapacity = 0) noexcept
        : RequestedThreads_(threadCount),
          QueueCapacity_(queueCapacity),
          Scheduler_(nullptr),
          BuiltThreads_(0),
          BuiltCapacity_(0) {
        Build(threadCount, queueCapacity);
    }

    ~Executor() noexcept {
        if (Scheduler_ != nullptr) {
            (void)Scheduler_->Stop(true);
            Scheduler_->~Scheduler();
            Scheduler_ = nullptr;
        }
    }

    Executor(const Executor&) = delete;
    Executor& operator=(const Executor&) = delete;
    Executor(Executor&&) = delete;
    Executor& operator=(Executor&&) = delete;

    [[nodiscard]] bool Start() noexcept {
        return StartImpl(RequestedThreads_, false,
                         ftl::SourceLocation::current());
    }

    [[nodiscard]] bool Start(u32 threadCount,
                             ftl::SourceLocation loc =
                                 ftl::SourceLocation::current()) noexcept {
        if constexpr (detail::kParallelChecks) {
            if (threadCount == 0) {
                detail::Warn("FTL-MT-02",
                             "threadCount == 0 selects hardware concurrency.",
                             "threadCount == 0 выбирает аппаратную конкурентность.",
                             loc);
            }
        }
        return StartImpl(threadCount, true, loc);
    }

    bool Stop(bool drain = true) noexcept {
        if (Scheduler_ == nullptr) {
            return true;
        }
        return Scheduler_->Stop(drain);
    }

    [[nodiscard]] bool IsRunning() const noexcept {
        return Scheduler_ != nullptr && Scheduler_->IsRunning();
    }

    [[nodiscard]] bool WaitIdle() noexcept {
        return Scheduler_ != nullptr && Scheduler_->WaitIdle();
    }

    [[nodiscard]] bool WaitIdleFor(u64 timeoutNanoseconds) noexcept {
        return Scheduler_ != nullptr &&
               Scheduler_->WaitIdleFor(timeoutNanoseconds);
    }

    bool Submit(ftl::sf::Scheduler::Task task) noexcept {
        return Scheduler_ != nullptr && Scheduler_->Submit(task);
    }

    template <typename Fn>
    bool Submit(Fn&& fn) noexcept {
        return Scheduler_ != nullptr &&
               Scheduler_->Submit(ftl::Forward<Fn>(fn));
    }

    [[nodiscard]] u32 WorkerCount() const noexcept {
        return Scheduler_ != nullptr ? Scheduler_->WorkerCount() : 1u;
    }

    [[nodiscard]] u32 QueueCapacity() const noexcept {
        return Scheduler_ != nullptr ? Scheduler_->QueueCapacity() : 0u;
    }

    [[nodiscard]] bool IsWorkerThread() const noexcept {
        return Scheduler_ != nullptr && Scheduler_->IsWorkerThread();
    }

    [[nodiscard]] u32 CurrentWorkerIndex() const noexcept {
        return Scheduler_ != nullptr ? Scheduler_->CurrentWorkerIndex()
                                     : kInvalidWorkerIndex;
    }

    [[nodiscard]] ftl::sf::Scheduler& Raw() noexcept { return *Scheduler_; }
    [[nodiscard]] const ftl::sf::Scheduler& Raw() const noexcept {
        return *Scheduler_;
    }

    [[nodiscard]] static u32 HardwareThreadCount() noexcept {
        return detail::HardwareConcurrencyCached();
    }

    [[nodiscard]] ftl::sf::Scheduler::Stats GetStats() const noexcept {
        return Scheduler_ != nullptr ? Scheduler_->GetStats()
                                     : ftl::sf::Scheduler::Stats{};
    }

private:
    bool StartImpl(u32 threadCount, bool explicitRequest,
                   const ftl::SourceLocation& loc) noexcept {
        if (Scheduler_ != nullptr && Scheduler_->IsWorkerThread()) {
            detail::WarnUseAfterStop("Executor::Start", loc);
            return Scheduler_->IsRunning();
        }
        if constexpr (detail::kParallelChecks) {
            if (explicitRequest && threadCount != 0 &&
                threadCount > HardwareThreadCount()) {
                detail::Warn("FTL-MT-03",
                             "Start threadCount exceeds hardware concurrency (oversubscription).",
                             "threadCount в Start превышает аппаратную конкурентность (переподписка).",
                             loc);
            }
        }
        if (explicitRequest) {
            RequestedThreads_ = threadCount;
        }
        if (Scheduler_ != nullptr && Scheduler_->IsRunning()) {
            if (BuiltThreads_ == RequestedThreads_) {
                return true;
            }
            (void)Scheduler_->Stop(true);
        }
        if (Scheduler_ == nullptr || BuiltThreads_ != RequestedThreads_) {
            if (Scheduler_ != nullptr) {
                (void)Scheduler_->Stop(true);
                Scheduler_->~Scheduler();
                Scheduler_ = nullptr;
            }
            Build(RequestedThreads_, QueueCapacity_);
            if (Scheduler_ == nullptr) {
                return false;
            }
        }
        return Scheduler_->Start();
    }

    void Build(u32 threadCount, u32 queueCapacity) noexcept {
        Scheduler_ = ::new (ftl::Place, static_cast<void*>(Storage_))
            ftl::sf::Scheduler(threadCount, queueCapacity);
        BuiltThreads_ = threadCount;
        BuiltCapacity_ = queueCapacity;
    }

    u32 RequestedThreads_;
    u32 QueueCapacity_;
    alignas(ftl::sf::Scheduler) unsigned char Storage_[sizeof(ftl::sf::Scheduler)];
    ftl::sf::Scheduler* Scheduler_;
    u32 BuiltThreads_;
    u32 BuiltCapacity_;
};

// ---------------------------------------------------------------------------
// ParallelFor: index/range, pointer+count and Span overloads.
// ParallelFor: перегрузки index/range, указатель+count и Span.
// ---------------------------------------------------------------------------
template <ParallelExecutor ExecutorT, typename Fn>
    requires(ftl::Invocable<Fn&, usize> ||
             ftl::Invocable<Fn&, usize, usize>)
Status ParallelFor(ExecutorT& executor, usize count, Fn&& fn,
                   const ParallelOptions& options = {},
                   ftl::SourceLocation loc = ftl::SourceLocation::current()) noexcept {
    if (count == 0) {
        detail::WarnEmpty(loc);
        return Status::Empty;
    }
    if (!detail::ValidateCountOverflow(count, loc)) {
        return Status::InvalidArgument;
    }
    constexpr bool kIndexCallable = ftl::Invocable<Fn&, usize>;
    constexpr bool kRangeCallable = ftl::Invocable<Fn&, usize, usize>;
    constexpr bool kUseRange = !kIndexCallable && kRangeCallable;
    auto runner = [&fn](usize begin, usize end) noexcept {
        if constexpr (kUseRange) {
            fn(begin, end);
        } else {
            for (usize i = begin; i < end; ++i) {
                fn(i);
            }
        }
    };
    const usize elementBytes =
        options.elementBytes == 0 ? 1u : static_cast<usize>(options.elementBytes);
    const usize strideElements = detail::CacheLineElements(elementBytes);
    return detail::LaunchChunks(executor, count, strideElements, elementBytes,
                                nullptr, runner, options, loc);
}

template <ParallelExecutor ExecutorT, typename T, typename Fn>
    requires(ftl::Invocable<Fn&, usize> ||
             ftl::Invocable<Fn&, usize, usize>)
Status ParallelFor(ExecutorT& executor, T* data, usize count, Fn&& fn,
                   const ParallelOptions& options = {},
                   ftl::SourceLocation loc = ftl::SourceLocation::current()) noexcept {
    if (!detail::PointerRangeFits(data, count, sizeof(T), loc)) {
        return Status::InvalidArgument;
    }
    (void)data;
    constexpr bool kIndexCallable = ftl::Invocable<Fn&, usize>;
    constexpr bool kRangeCallable = ftl::Invocable<Fn&, usize, usize>;
    constexpr bool kUseRange = !kIndexCallable && kRangeCallable;
    auto runner = [&fn](usize begin, usize end) noexcept {
        if constexpr (kUseRange) {
            fn(begin, end);
        } else {
            for (usize i = begin; i < end; ++i) {
                fn(i);
            }
        }
    };
    const usize strideElements = detail::CacheLineElements(sizeof(T));
    return detail::LaunchChunks(executor, count, strideElements, sizeof(T),
                                data, runner, options, loc);
}

template <ParallelExecutor ExecutorT, typename T, typename Fn>
    requires(ftl::Invocable<Fn&, usize> ||
             ftl::Invocable<Fn&, usize, usize>)
Status ParallelFor(ExecutorT& executor, ftl::sf::Span<T> span, Fn&& fn,
                   const ParallelOptions& options = {},
                   ftl::SourceLocation loc = ftl::SourceLocation::current()) noexcept {
    return ParallelFor(executor, span.data(), span.size(),
                       ftl::Forward<Fn>(fn), options, loc);
}

// ---------------------------------------------------------------------------
// ParallelReduce: deterministic ordered partial merge.
// ParallelReduce: детерминированное упорядоченное слияние частичных результатов.
// ---------------------------------------------------------------------------
namespace detail {

inline constexpr usize kMaxReduceSlots = 64;

template <typename T>
struct alignas(FTL_CACHE_LINE) ReduceSlot {
    T Value;
};

template <typename T, typename MapFn, typename CombineFn>
struct ReduceJob {
    MapFn* Map;
    CombineFn* Combine;
    T Identity;
    ReduceSlot<T>* Slots;
    usize Count;
    usize Participants;
    Atomic<u32> Dropped;
    Latch Done;
    bool SlotRan[kMaxReduceSlots];

    ReduceJob(MapFn* map, CombineFn* combine, T identity,
              ReduceSlot<T>* slots, usize count, usize participants) noexcept
        : Map(map),
          Combine(combine),
          Identity(identity),
          Slots(slots),
          Count(count),
          Participants(participants),
          Dropped(0),
          Done(static_cast<ftl::Uint32>(participants)) {
        for (usize i = 0; i < kMaxReduceSlots; ++i) {
            SlotRan[i] = false;
        }
    }

    void MarkDropped() noexcept {
        Dropped.fetch_add(1, MemoryOrder::Relaxed);
    }

    void CancelOneDropped() noexcept {
        u32 value = Dropped.load(MemoryOrder::Relaxed);
        while (value != 0) {
            if (Dropped.compare_exchange_weak(value, value - 1,
                                              MemoryOrder::Relaxed,
                                              MemoryOrder::Relaxed)) {
                return;
            }
        }
    }

    void FoldSlot(usize slot) noexcept {
        if (slot >= Participants) {
            return;
        }
        const usize base = Count / Participants;
        const usize rem = Count % Participants;
        const usize begin = slot * base + (slot < rem ? slot : rem);
        const usize len = base + (slot < rem ? 1 : 0);
        T acc = Identity;
        for (usize i = 0; i < len; ++i) {
            const T value = static_cast<T>((*Map)(begin + i));
            acc = static_cast<T>((*Combine)(acc, value));
        }
        Slots[slot].Value = acc;
    }

    void RunSlot(usize slot) noexcept {
        FoldSlot(slot);
        if (slot < kMaxReduceSlots) {
            SlotRan[slot] = true;
        }
    }
};

template <typename T, typename MapFn, typename CombineFn>
T FoldInline(usize count, MapFn& map, T identity, CombineFn& combine) noexcept {
    T acc = identity;
    for (usize i = 0; i < count; ++i) {
        const T value = static_cast<T>(map(i));
        acc = static_cast<T>(combine(acc, value));
    }
    return acc;
}

} // namespace detail

template <ParallelExecutor ExecutorT, typename T, typename MapFn,
          typename CombineFn>
    requires ftl::Invocable<MapFn&, usize> &&
             ftl::Invocable<CombineFn&, T, T>
Status ParallelReduce(ExecutorT& executor, usize count, MapFn&& map,
                      T identity, CombineFn&& combine, T& out,
                      const ParallelOptions& options = {},
                      ftl::SourceLocation loc =
                          ftl::SourceLocation::current()) noexcept {
    using MapType = ftl::RemoveReferenceT<MapFn>;
    using CombineType = ftl::RemoveReferenceT<CombineFn>;
    static_assert(ftl::IsTriviallyCopyableV<T> &&
                      ftl::IsDefaultConstructibleV<T> &&
                      ftl::IsCopyConstructibleV<T> &&
                      ftl::IsCopyAssignableV<T>,
                  "ParallelReduce requires a trivially copyable POD result type");
    static_assert(ftl::IsConvertibleV<
                      ftl::InvokeResultT<MapType&, usize>, T>,
                  "ParallelReduce map(index) must convert to T");
    static_assert(ftl::IsConvertibleV<
                      ftl::InvokeResultT<CombineType&, T, T>, T>,
                  "ParallelReduce combine(T,T) must convert to T");
    if (count == 0) {
        detail::WarnEmpty(loc);
        out = identity;
        return Status::Empty;
    }
    if (!detail::ValidateCountOverflow(count, loc)) {
        return Status::InvalidArgument;
    }
    const detail::WorkerDecision decision =
        detail::ResolveWorkers(executor.WorkerCount(), count, options, loc);
    const bool running = executor.IsRunning();
    if (!running) {
        detail::WarnUseAfterStop("ParallelReduce", loc);
        out = detail::FoldInline(count, map, identity, combine);
        return Status::Stopped;
    }
    if (executor.IsWorkerThread()) {
        out = detail::FoldInline(count, map, identity, combine);
        return Status::NestedInline;
    }
    if (decision.Small || decision.Desired <= 1) {
        out = detail::FoldInline(count, map, identity, combine);
        return Status::Ok;
    }
    usize participants = static_cast<usize>(decision.Desired);
    if (participants > count) {
        participants = count;
    }
    if (participants > detail::kMaxReduceSlots) {
        participants = detail::kMaxReduceSlots;
    }
    if (participants <= 1) {
        out = detail::FoldInline(count, map, identity, combine);
        return Status::Ok;
    }

    detail::ReduceSlot<T> slots[detail::kMaxReduceSlots];
    detail::ReduceJob<T, MapType, CombineType> job(
        &map, &combine, identity, slots, count, participants);
    const u32 attempts = static_cast<u32>(participants - 1);
    bool backpressure = false;
    for (u32 i = 0; i < attempts; ++i) {
        if (!backpressure) {
            if (executor.Submit(detail::GuardedJobTask<
                    detail::ReduceJob<T, MapType, CombineType>>(
                    &job, static_cast<usize>(i)))) {
                // accepted; destructor accounts completion or drop
            } else {
                backpressure = true;
                job.CancelOneDropped();
            }
        } else {
            job.Done.count_down();
        }
    }
    job.FoldSlot(participants - 1);
    job.Done.count_down();
    job.Done.wait();
    for (usize slot = 0; slot < static_cast<usize>(attempts); ++slot) {
        if (!job.SlotRan[slot]) {
            job.FoldSlot(slot);
        }
    }

    T result = slots[0].Value;
    CombineType& combiner = combine;
    for (usize slot = 1; slot < participants; ++slot) {
        result = static_cast<T>(combiner(result, slots[slot].Value));
    }
    out = result;
    Status status = backpressure ? Status::Backpressure : Status::Ok;
    if (job.Dropped.load(MemoryOrder::Relaxed) != 0) {
        status = Status::Stopped;
    }
    return status;
}

template <ParallelExecutor ExecutorT, typename T>
Status ParallelSum(ExecutorT& executor, const T* data, usize count, T& out,
                   const ParallelOptions& options = {},
                   ftl::SourceLocation loc = ftl::SourceLocation::current()) noexcept {
    if (!detail::PointerRangeFits(data, count, sizeof(T), loc)) {
        return Status::InvalidArgument;
    }
    auto map = [data](usize index) noexcept -> T { return data[index]; };
    auto combine = [](T left, T right) noexcept -> T { return left + right; };
    return ParallelReduce(executor, count, map, static_cast<T>(0), combine,
                          out, options, loc);
}

template <ParallelExecutor ExecutorT, typename T>
Status ParallelSum(ExecutorT& executor, ftl::sf::Span<const T> span, T& out,
                   const ParallelOptions& options = {},
                   ftl::SourceLocation loc = ftl::SourceLocation::current()) noexcept {
    return ParallelSum(executor, span.data(), span.size(), out, options, loc);
}

template <ParallelExecutor ExecutorT, typename T>
Status ParallelMin(ExecutorT& executor, const T* data, usize count, T& out,
                   const ParallelOptions& options = {},
                   ftl::SourceLocation loc = ftl::SourceLocation::current()) noexcept {
    if (!detail::PointerRangeFits(data, count, sizeof(T), loc)) {
        return Status::InvalidArgument;
    }
    auto map = [data](usize index) noexcept -> T { return data[index]; };
    auto combine = [](T left, T right) noexcept -> T {
        return right < left ? right : left;
    };
    return ParallelReduce(executor, count, map,
                          ftl::NumericLimits<T>::max(), combine, out,
                          options, loc);
}

template <ParallelExecutor ExecutorT, typename T>
Status ParallelMin(ExecutorT& executor, ftl::sf::Span<const T> span, T& out,
                   const ParallelOptions& options = {},
                   ftl::SourceLocation loc = ftl::SourceLocation::current()) noexcept {
    return ParallelMin(executor, span.data(), span.size(), out, options, loc);
}

template <ParallelExecutor ExecutorT, typename T>
Status ParallelMax(ExecutorT& executor, const T* data, usize count, T& out,
                   const ParallelOptions& options = {},
                   ftl::SourceLocation loc = ftl::SourceLocation::current()) noexcept {
    if (!detail::PointerRangeFits(data, count, sizeof(T), loc)) {
        return Status::InvalidArgument;
    }
    auto map = [data](usize index) noexcept -> T { return data[index]; };
    auto combine = [](T left, T right) noexcept -> T {
        return left < right ? right : left;
    };
    return ParallelReduce(executor, count, map,
                          ftl::NumericLimits<T>::lowest(), combine, out,
                          options, loc);
}

template <ParallelExecutor ExecutorT, typename T>
Status ParallelMax(ExecutorT& executor, ftl::sf::Span<const T> span, T& out,
                   const ParallelOptions& options = {},
                   ftl::SourceLocation loc = ftl::SourceLocation::current()) noexcept {
    return ParallelMax(executor, span.data(), span.size(), out, options, loc);
}

// ---------------------------------------------------------------------------
// ParallelTransform / ParallelMap: disjoint slice writes with overlap checks.
// ParallelTransform / ParallelMap: запись в непересекающиеся срезы с проверкой перекрытия.
// ---------------------------------------------------------------------------
namespace detail {

inline bool RangesOverlap(const void* first, usize firstCount,
                          usize firstElementBytes, const void* second,
                          usize secondCount, usize secondElementBytes) noexcept {
    if (firstCount == 0 || secondCount == 0) {
        return false;
    }
    const uptr firstBegin = reinterpret_cast<uptr>(first);
    const uptr secondBegin = reinterpret_cast<uptr>(second);
    const usize firstBytes = firstCount * firstElementBytes;
    const usize secondBytes = secondCount * secondElementBytes;
    const uptr firstEnd = firstBegin + firstBytes;
    const uptr secondEnd = secondBegin + secondBytes;
    return firstBegin < secondEnd && secondBegin < firstEnd;
}

} // namespace detail

namespace detail {

template <typename Fn, typename In, typename Out>
concept TransformIndexCallable =
    ftl::Invocable<Fn&, usize, const In&> &&
    requires(Fn& fn, usize index, const In& value) {
        { fn(index, value) } -> ftl::ConvertibleTo<Out>;
    };

template <typename Fn, typename In, typename Out>
concept TransformValueCallable =
    ftl::Invocable<Fn&, const In&> &&
    requires(Fn& fn, const In& value) {
        { fn(value) } -> ftl::ConvertibleTo<Out>;
    };

} // namespace detail

template <ParallelExecutor ExecutorT, typename In, typename Out, typename Fn>
    requires ftl::Invocable<Fn&, usize, const In&> ||
             ftl::Invocable<Fn&, const In&>
Status ParallelTransform(ExecutorT& executor, const In* input, usize inputCount,
                         Out* output, usize outputCount, Fn&& fn,
                         const ParallelOptions& options = {},
                         ftl::SourceLocation loc =
                             ftl::SourceLocation::current()) noexcept {
    if constexpr (detail::kParallelChecks) {
        if (inputCount != outputCount) {
            detail::Warn("FTL-MT-08",
                         "ParallelTransform input/output length mismatch.",
                         "Несовпадение длин входа и выхода ParallelTransform.",
                         loc);
            return Status::InvalidArgument;
        }
    }
    usize count = inputCount;
    if constexpr (!detail::kParallelChecks) {
        if (outputCount < count) {
            count = outputCount;
        }
    }
    if (!detail::PointerRangeFits(input, count, sizeof(In), loc) ||
        !detail::PointerRangeFits(output, count, sizeof(Out), loc)) {
        return Status::InvalidArgument;
    }
    if (count != 0) {
        if constexpr (detail::kParallelChecks) {
            if (detail::RangesOverlap(input, count, sizeof(In), output,
                                      count, sizeof(Out))) {
                detail::Warn("FTL-MT-07",
                             "ParallelTransform input and output overlap; aliasing is rejected.",
                             "Вход и выход ParallelTransform перекрываются; алиасинг запрещён.",
                             loc);
                return Status::InvalidArgument;
            }
        }
    }
    constexpr bool kUseIndex = detail::TransformIndexCallable<Fn, In, Out>;
    constexpr bool kUseValue = detail::TransformValueCallable<Fn, In, Out>;
    static_assert(kUseIndex || kUseValue,
                  "ParallelTransform callback must be (const In&) or (usize, const In&) returning Out-convertible");
    auto runner = [input, output, &fn](usize begin, usize end) noexcept {
        for (usize i = begin; i < end; ++i) {
            if constexpr (kUseIndex) {
                output[i] = static_cast<Out>(fn(i, input[i]));
            } else {
                output[i] = static_cast<Out>(fn(input[i]));
            }
        }
    };
    const usize strideElements = detail::LcmCapped(
        detail::CacheLineElements(sizeof(In)),
        detail::CacheLineElements(sizeof(Out)));
    return detail::LaunchChunks(executor, count, strideElements, sizeof(Out),
                                output, runner, options, loc);
}

template <ParallelExecutor ExecutorT, typename In, typename Out, typename Fn>
    requires ftl::Invocable<Fn&, usize, const In&> ||
             ftl::Invocable<Fn&, const In&>
Status ParallelTransform(ExecutorT& executor, const In* input, Out* output,
                         usize count, Fn&& fn,
                         const ParallelOptions& options = {},
                         ftl::SourceLocation loc =
                             ftl::SourceLocation::current()) noexcept {
    return ParallelTransform(executor, input, count, output, count,
                             ftl::Forward<Fn>(fn), options, loc);
}

template <ParallelExecutor ExecutorT, typename In, typename Out, typename Fn>
    requires ftl::Invocable<Fn&, usize, const In&> ||
             ftl::Invocable<Fn&, const In&>
Status ParallelTransform(ExecutorT& executor, ftl::sf::Span<In> input,
                         ftl::sf::Span<Out> output, Fn&& fn,
                         const ParallelOptions& options = {},
                         ftl::SourceLocation loc =
                             ftl::SourceLocation::current()) noexcept {
    return ParallelTransform(executor, input.data(), input.size(),
                             output.data(), output.size(),
                             ftl::Forward<Fn>(fn), options, loc);
}

template <ParallelExecutor ExecutorT, typename In, typename Out, typename Fn>
    requires ftl::Invocable<Fn&, usize, const In&> ||
             ftl::Invocable<Fn&, const In&>
Status ParallelMap(ExecutorT& executor, const In* input, Out* output,
                   usize count, Fn&& fn,
                   const ParallelOptions& options = {},
                   ftl::SourceLocation loc = ftl::SourceLocation::current()) noexcept {
    return ParallelTransform(executor, input, output, count,
                             ftl::Forward<Fn>(fn), options, loc);
}

template <ParallelExecutor ExecutorT, typename In, typename Out, typename Fn>
    requires ftl::Invocable<Fn&, usize, const In&> ||
             ftl::Invocable<Fn&, const In&>
Status ParallelMap(ExecutorT& executor, ftl::sf::Span<In> input,
                   ftl::sf::Span<Out> output, Fn&& fn,
                   const ParallelOptions& options = {},
                   ftl::SourceLocation loc = ftl::SourceLocation::current()) noexcept {
    return ParallelTransform(executor, input, output, ftl::Forward<Fn>(fn),
                             options, loc);
}

// ---------------------------------------------------------------------------
// ThreadLocal<T>: cache-line isolated per-thread slots, no lock/allocation
// on access. Get(slot) avoids TLS entirely; Get() uses a lightweight
// thread-local index; ForEach visits all slots for cleanup.
// ThreadLocal<T>: изолированные по кэш-линиям слоты, без блокировок и
// выделений на доступ; Get(slot) не использует TLS, Get() — лёгкий индекс.
// ---------------------------------------------------------------------------
namespace detail {

inline constexpr u32 kMaxThreadLocalSlots = 512;
inline constexpr u32 kThreadLocalCacheEntries = 64;
inline constexpr u32 kInvalidThreadSlot = 0xFFFFFFFFu;
inline Atomic<u64> gNextThreadLocalId{1};
inline Atomic<u64> gNextThreadToken{1};
inline thread_local u64 gThreadToken = 0;

inline u64 CurrentThreadLocalToken() noexcept {
    if (gThreadToken == 0) {
        gThreadToken = gNextThreadToken.fetch_add(1, MemoryOrder::Relaxed);
    }
    return gThreadToken;
}

// TLS cache keyed by unique instance id; stale entries of destroyed instances
// can never match a placement-new successor at the same address.
// TLS-кэш по уникальному id экземпляра; старые записи уничтоженного объекта
// не совпадут с новым объектом, созданным в том же адресе.
struct ThreadLocalCacheEntry {
    u64 OwnerId;
    void* Value;
    u32 Slot;
};

struct ThreadLocalCache {
    ThreadLocalCacheEntry Entries[kThreadLocalCacheEntries];
    u32 Count;
    u32 NextEvict;
    u32 Last;
};

inline thread_local ThreadLocalCache gThreadLocalCache = {};

} // namespace detail

template <typename T>
class ThreadLocal {
public:
    static constexpr u32 kDefaultSlots = 256;

    explicit ThreadLocal(u32 slotCount = kDefaultSlots) noexcept
        : Id_(detail::gNextThreadLocalId.fetch_add(1, MemoryOrder::Relaxed)),
          Slots_(nullptr),
          Capacity_(0),
          MapHead_(nullptr),
          MapTail_(nullptr),
          OverflowHead_(nullptr),
          NextSlot_(0) {
        static_assert(ftl::IsDefaultConstructibleV<T> &&
                          ftl::IsDestructibleV<T>,
                      "ThreadLocal<T> requires default-constructible T");
        u32 capacity = slotCount == 0 ? 1u : slotCount;
        if (capacity > detail::kMaxThreadLocalSlots) {
            capacity = detail::kMaxThreadLocalSlots;
        }
        const usize bytes = static_cast<usize>(capacity) * sizeof(Slot);
        void* raw = detail::ParallelAlloc(bytes, FTL_CACHE_LINE);
        if (raw == nullptr) {
            return;
        }
        Slots_ = static_cast<Slot*>(raw);
        Capacity_ = capacity;
        for (u32 i = 0; i < Capacity_; ++i) {
            ::new (ftl::Place, static_cast<void*>(Slots_ + i)) Slot{};
        }
    }

    ~ThreadLocal() noexcept {
        if (Id_ != 0) {
            detail::ThreadLocalCache& cache = detail::gThreadLocalCache;
            for (u32 i = 0; i < cache.Count; ++i) {
                if (cache.Entries[i].OwnerId == Id_) {
                    cache.Entries[i].OwnerId = 0;
                    cache.Entries[i].Value = nullptr;
                    cache.Entries[i].Slot = detail::kInvalidThreadSlot;
                }
            }
        }
        MapEntry* map = MapHead_;
        while (map != nullptr) {
            MapEntry* next = map->Next;
            detail::ParallelFree(map);
            map = next;
        }
        MapHead_ = nullptr;
        MapTail_ = nullptr;
        OverflowEntry* overflow = OverflowHead_;
        while (overflow != nullptr) {
            OverflowEntry* next = overflow->Next;
            overflow->~OverflowEntry();
            detail::ParallelFree(overflow);
            overflow = next;
        }
        OverflowHead_ = nullptr;
        if (Slots_ != nullptr) {
            for (u32 i = 0; i < Capacity_; ++i) {
                Slots_[i].~Slot();
            }
            detail::ParallelFree(Slots_);
            Slots_ = nullptr;
        }
        Capacity_ = 0;
        Id_ = 0;
    }

    ThreadLocal(const ThreadLocal&) = delete;
    ThreadLocal& operator=(const ThreadLocal&) = delete;
    ThreadLocal(ThreadLocal&&) = delete;
    ThreadLocal& operator=(ThreadLocal&&) = delete;

    struct alignas(FTL_CACHE_LINE) Slot {
        T Value;
    };

    [[nodiscard]] bool IsValid() const noexcept {
        return Slots_ != nullptr && Capacity_ != 0;
    }
    [[nodiscard]] u32 Capacity() const noexcept { return Capacity_; }

    T& Get(u32 slot,
           ftl::SourceLocation loc = ftl::SourceLocation::current()) noexcept {
        if (slot >= Capacity_) {
            if constexpr (detail::kParallelChecks) {
                detail::Warn("FTL-MT-11",
                             "ThreadLocal slot index out of range; using per-instance overflow slot.",
                             "Индекс слота ThreadLocal вне диапазона; используется переполняющий слот экземпляра.",
                             loc);
            }
            return OverflowSlot(loc);
        }
        return Slots_[slot].Value;
    }

    T& Get(ftl::SourceLocation loc = ftl::SourceLocation::current()) noexcept {
        u32 slot = detail::kInvalidThreadSlot;
        T* pointer = Resolve(loc, &slot, true);
        return *pointer;
    }

    [[nodiscard]] u32 CurrentSlot() const noexcept {
        detail::ThreadLocalCache& cache = detail::gThreadLocalCache;
        if (cache.Count != 0 && cache.Last < cache.Count &&
            cache.Entries[cache.Last].OwnerId == Id_) {
            return cache.Entries[cache.Last].Slot;
        }
        LockGuard<Mutex> guard(MapLock_);
        const u64 token = detail::CurrentThreadLocalToken();
        for (const MapEntry* entry = MapHead_; entry != nullptr;
             entry = entry->Next) {
            if (entry->Token == token) {
                return entry->Slot;
            }
        }
        return detail::kInvalidThreadSlot;
    }

    template <typename Fn>
        requires ftl::Invocable<Fn&, T&>
    void ForEach(Fn&& fn) noexcept {
        for (u32 i = 0; i < Capacity_; ++i) {
            fn(Slots_[i].Value);
        }
    }

    template <typename Fn>
        requires ftl::Invocable<Fn&, u32, T&>
    void ForEachIndexed(Fn&& fn) noexcept {
        for (u32 i = 0; i < Capacity_; ++i) {
            fn(i, Slots_[i].Value);
        }
    }

private:
    struct MapEntry {
        u64 Token;
        u32 Slot;
        MapEntry* Next;
    };

    struct OverflowEntry {
        u64 Token;
        OverflowEntry* Next;
        T Value;

        OverflowEntry(u64 token, OverflowEntry* next) noexcept
            : Token(token), Next(next), Value() {}
    };

    static T& EmergencySlot() noexcept {
        static thread_local T value{};
        return value;
    }

    T* CacheFind(u32* outSlot) noexcept {
        detail::ThreadLocalCache& cache = detail::gThreadLocalCache;
        if (cache.Count != 0 && cache.Last < cache.Count &&
            cache.Entries[cache.Last].OwnerId == Id_) {
            if (outSlot != nullptr) {
                *outSlot = cache.Entries[cache.Last].Slot;
            }
            return static_cast<T*>(cache.Entries[cache.Last].Value);
        }
        for (u32 i = 0; i < cache.Count; ++i) {
            if (cache.Entries[i].OwnerId == Id_) {
                cache.Last = i;
                if (outSlot != nullptr) {
                    *outSlot = cache.Entries[i].Slot;
                }
                return static_cast<T*>(cache.Entries[i].Value);
            }
        }
        return nullptr;
    }

    void CachePut(void* value, u32 slot) noexcept {
        detail::ThreadLocalCache& cache = detail::gThreadLocalCache;
        for (u32 i = 0; i < cache.Count; ++i) {
            if (cache.Entries[i].OwnerId == Id_) {
                cache.Entries[i].Value = value;
                cache.Entries[i].Slot = slot;
                cache.Last = i;
                return;
            }
        }
        u32 index = 0;
        if (cache.Count < detail::kThreadLocalCacheEntries) {
            index = cache.Count;
            ++cache.Count;
        } else {
            index = cache.NextEvict;
            cache.NextEvict =
                (cache.NextEvict + 1) % detail::kThreadLocalCacheEntries;
        }
        cache.Entries[index].OwnerId = Id_;
        cache.Entries[index].Value = value;
        cache.Entries[index].Slot = slot;
        cache.Last = index;
    }

    T* CreateOverflowLocked(u64 token) noexcept {
        for (OverflowEntry* entry = OverflowHead_; entry != nullptr;
             entry = entry->Next) {
            if (entry->Token == token) {
                return &entry->Value;
            }
        }
        void* raw = detail::ParallelAlloc(sizeof(OverflowEntry),
                                          alignof(OverflowEntry));
        if (raw == nullptr) {
            return &EmergencySlot();
        }
        OverflowEntry* node = ::new (ftl::Place, raw) OverflowEntry(token, OverflowHead_);
        OverflowHead_ = node;
        return &node->Value;
    }

    T& OverflowSlot(const ftl::SourceLocation& loc) noexcept {
        LockGuard<Mutex> guard(MapLock_);
        const u64 token = detail::CurrentThreadLocalToken();
        T* pointer = CreateOverflowLocked(token);
        (void)loc;
        return *pointer;
    }

    T* Resolve(const ftl::SourceLocation& loc, u32* outSlot,
               bool allowAssign) noexcept {
        T* cached = CacheFind(outSlot);
        if (cached != nullptr) {
            return cached;
        }
        if (!allowAssign) {
            if (outSlot != nullptr) {
                *outSlot = detail::kInvalidThreadSlot;
            }
            return nullptr;
        }
        LockGuard<Mutex> guard(MapLock_);
        const u64 token = detail::CurrentThreadLocalToken();
        for (MapEntry* entry = MapHead_; entry != nullptr;
             entry = entry->Next) {
            if (entry->Token == token) {
                T* pointer = &Slots_[entry->Slot].Value;
                if (outSlot != nullptr) {
                    *outSlot = entry->Slot;
                }
                CachePut(pointer, entry->Slot);
                return pointer;
            }
        }
        for (OverflowEntry* entry = OverflowHead_; entry != nullptr;
             entry = entry->Next) {
            if (entry->Token == token) {
                T* pointer = &entry->Value;
                if (outSlot != nullptr) {
                    *outSlot = detail::kInvalidThreadSlot;
                }
                CachePut(pointer, detail::kInvalidThreadSlot);
                return pointer;
            }
        }
        if (Slots_ != nullptr && NextSlot_ < Capacity_) {
            const u32 slot = NextSlot_;
            void* raw = detail::ParallelAlloc(sizeof(MapEntry),
                                              alignof(MapEntry));
            if (raw == nullptr) {
                T* pointer = CreateOverflowLocked(token);
                if (outSlot != nullptr) {
                    *outSlot = detail::kInvalidThreadSlot;
                }
                CachePut(pointer, detail::kInvalidThreadSlot);
                return pointer;
            }
            ++NextSlot_;
            MapEntry* node = ::new (ftl::Place, raw) MapEntry{token, slot, nullptr};
            if (MapTail_ != nullptr) {
                MapTail_->Next = node;
            } else {
                MapHead_ = node;
            }
            MapTail_ = node;
            T* pointer = &Slots_[slot].Value;
            if (outSlot != nullptr) {
                *outSlot = slot;
            }
            CachePut(pointer, slot);
            return pointer;
        }
        if constexpr (detail::kParallelChecks) {
            detail::Warn("FTL-MT-11",
                         "ThreadLocal capacity exceeded; using per-instance overflow slot.",
                         "Ёмкость ThreadLocal превышена; используется переполняющий слот экземпляра.",
                         loc);
        }
        T* pointer = CreateOverflowLocked(token);
        if (outSlot != nullptr) {
            *outSlot = detail::kInvalidThreadSlot;
        }
        CachePut(pointer, detail::kInvalidThreadSlot);
        return pointer;
    }

    u64 Id_;
    Slot* Slots_;
    u32 Capacity_;
    MapEntry* MapHead_;
    MapEntry* MapTail_;
    OverflowEntry* OverflowHead_;
    u32 NextSlot_;
    mutable Mutex MapLock_;
};

// ---------------------------------------------------------------------------
// TaskGroup / Scope: structured concurrency with explicit backpressure and
// destructor draining. Waiting on a worker thread caller-assists queued jobs;
// waiting inside the same group task returns NestedWait instead of deadlock.
// TaskGroup / Scope: структурный параллелизм с явным backpressure и ожиданием
// в деструкторе; ожидание в рабочем потоке помогает выполнять задачи, а внутри
// собственной задачи возвращает NestedWait вместо deadlock.
// ---------------------------------------------------------------------------
namespace detail {

struct TaskGroupEntry {
    void (*Run)(void*) noexcept;
    void (*Destroy)(void*) noexcept;
    void* Context;
};

struct TaskGroupState {
    Mutex Lock;
    ConditionVariable Cv;
    TaskGroupEntry* Entries;
    u32 Capacity;
    u32 Head;
    u32 Tail;
    u32 Count;
    u32 Pending;
    bool Accepting;
    bool PumpScheduled;
    bool Valid;
    Atomic<u32> Refs;

    explicit TaskGroupState(u32 capacity) noexcept
        : Entries(nullptr),
          Capacity(capacity == 0 ? 1u : capacity),
          Head(0),
          Tail(0),
          Count(0),
          Pending(0),
          Accepting(true),
          PumpScheduled(false),
          Valid(false),
          Refs(1) {
        if (Capacity > 65536u) {
            Capacity = 65536u;
        }
        const usize bytes =
            static_cast<usize>(Capacity) * sizeof(TaskGroupEntry);
        void* raw = ParallelAlloc(bytes, alignof(TaskGroupEntry));
        if (raw != nullptr) {
            Entries = static_cast<TaskGroupEntry*>(raw);
            Valid = true;
        }
    }

    void AddRef() noexcept { Refs.fetch_add(1, MemoryOrder::Relaxed); }
    void Release() noexcept {
        if (Refs.fetch_sub(1, MemoryOrder::AcqRel) == 1) {
            Finalize();
        }
    }

    void Finalize() noexcept {
        void* self = static_cast<void*>(this);
        if (Entries != nullptr) {
            for (u32 i = 0; i < Count; ++i) {
                const u32 slot = (Head + i) % Capacity;
                const TaskGroupEntry entry = Entries[slot];
                if (entry.Destroy != nullptr) {
                    entry.Destroy(entry.Context);
                }
            }
            ParallelFree(static_cast<void*>(Entries));
            Entries = nullptr;
        }
        this->~TaskGroupState();
        ParallelFree(self);
    }

    void OnPumpDropped() noexcept {
        LockGuard<Mutex> guard(Lock);
        PumpScheduled = false;
        Cv.notify_all();
    }
};

inline thread_local TaskGroupState* gCurrentTaskGroup = nullptr;

inline void ExecuteTaskGroupEntry(TaskGroupState* state,
                                  TaskGroupEntry entry) noexcept {
    TaskGroupState* previous = gCurrentTaskGroup;
    gCurrentTaskGroup = state;
    entry.Run(entry.Context);
    gCurrentTaskGroup = previous;
    entry.Destroy(entry.Context);
    {
        LockGuard<Mutex> guard(state->Lock);
        if (state->Pending != 0) {
            --state->Pending;
        }
        state->Cv.notify_all();
    }
    state->Release();
}

inline void PumpTaskGroup(TaskGroupState* state) noexcept {
    for (;;) {
        TaskGroupEntry entry{};
        bool have = false;
        {
            LockGuard<Mutex> guard(state->Lock);
            if (state->Count != 0) {
                entry = state->Entries[state->Head];
                ++state->Head;
                if (state->Head >= state->Capacity) {
                    state->Head = 0;
                }
                --state->Count;
                have = true;
            } else {
                state->PumpScheduled = false;
                state->Cv.notify_all();
            }
        }
        if (!have) {
            break;
        }
        ExecuteTaskGroupEntry(state, entry);
    }
}

struct TaskGroupPump {
    TaskGroupState* State;
    bool Ran;

    explicit TaskGroupPump(TaskGroupState* state) noexcept
        : State(state), Ran(false) {
        if (State != nullptr) {
            State->AddRef();
        }
    }
    TaskGroupPump(TaskGroupPump&& other) noexcept
        : State(other.State), Ran(other.Ran) {
        other.State = nullptr;
        other.Ran = false;
    }
    TaskGroupPump(const TaskGroupPump&) = delete;
    TaskGroupPump& operator=(const TaskGroupPump&) = delete;
    TaskGroupPump& operator=(TaskGroupPump&&) = delete;

    ~TaskGroupPump() noexcept {
        if (State != nullptr) {
            if (!Ran) {
                State->OnPumpDropped();
            }
            State->Release();
        }
    }

    void operator()() noexcept {
        if (State != nullptr) {
            Ran = true;
            PumpTaskGroup(State);
        }
    }
};

} // namespace detail

template <ParallelExecutor ExecutorT>
class TaskGroup {
public:
    struct CallableEntry {
        void (*Run)(void*) noexcept;
        void (*Destroy)(void*) noexcept;
        void* Context;
    };

    explicit TaskGroup(ExecutorT& executor, u32 queueCapacity = 256) noexcept
        : Exec_(&executor), State_(nullptr) {
        void* raw = detail::ParallelAlloc(sizeof(detail::TaskGroupState),
                                          alignof(detail::TaskGroupState));
        if (raw != nullptr) {
            State_ = ::new (ftl::Place, raw) detail::TaskGroupState(queueCapacity);
        }
    }

    ~TaskGroup() noexcept {
        if (State_ == nullptr) {
            return;
        }
        if (State_->Valid) {
            if (detail::gCurrentTaskGroup == State_) {
                // Own-task destruction: drain every other closure inline and
                // leave only the executing closure pending; never self-wait.
                // Уничтожение из своей задачи: выполняем остальные замыкания
                // inline, оставляя только текущее; без ожидания себя.
                if constexpr (detail::kParallelChecks) {
                    detail::Warn(
                        "FTL-MT-10",
                        "TaskGroup destroyed inside its own task; draining other closures without self-wait.",
                        "TaskGroup уничтожен внутри своей задачи; остальные замыкания выполнены без ожидания себя.",
                        ftl::SourceLocation::current());
                }
                {
                    LockGuard<Mutex> guard(State_->Lock);
                    State_->Accepting = false;
                    State_->Cv.notify_all();
                }
                for (;;) {
                    detail::TaskGroupEntry entry{};
                    bool haveEntry = false;
                    bool done = false;
                    {
                        LockGuard<Mutex> guard(State_->Lock);
                        if (State_->Count == 0 && State_->Pending <= 1) {
                            done = true;
                        } else if (State_->Count != 0) {
                            entry = State_->Entries[State_->Head];
                            ++State_->Head;
                            if (State_->Head >= State_->Capacity) {
                                State_->Head = 0;
                            }
                            --State_->Count;
                            haveEntry = true;
                        }
                    }
                    if (done) {
                        break;
                    }
                    if (haveEntry) {
                        detail::ExecuteTaskGroupEntry(State_, entry);
                        continue;
                    }
                    UniqueLock<Mutex> lock(State_->Lock, defer_lock);
                    lock.lock();
                    State_->Cv.wait(lock, [this]() noexcept {
                        return State_->Count != 0 || State_->Pending <= 1;
                    });
                }
            } else {
                (void)Wait();
            }
        }
        {
            LockGuard<Mutex> guard(State_->Lock);
            State_->Accepting = false;
        }
        State_->Release();
        State_ = nullptr;
    }

    TaskGroup(const TaskGroup&) = delete;
    TaskGroup& operator=(const TaskGroup&) = delete;
    TaskGroup(TaskGroup&&) = delete;
    TaskGroup& operator=(TaskGroup&&) = delete;

    // Backpressure: group queue full (closure destroyed, not accepted) or
    // scheduler rejected the pump after enqueue (closure stays queued and
    // Wait/destructor caller-assists it). Ok means accepted and scheduled.
    // Backpressure: очередь группы полна (замыкание уничтожено) либо
    // планировщик отклонил pump после постановки (замыкание ждёт в очереди,
    // Wait/деструктор выполняет его сами). Ok — задача принята и запланирована.
    template <typename Fn>
        requires ftl::Invocable<ftl::DecayT<Fn>&> &&
                 ftl::ConstructibleFrom<ftl::DecayT<Fn>, Fn>
    Status Run(Fn&& fn,
               ftl::SourceLocation loc = ftl::SourceLocation::current()) noexcept {
        using FnType = ftl::DecayT<Fn>;
        if (State_ == nullptr || !State_->Valid) {
            return Status::OutOfMemory;
        }
        if (!Exec_->IsRunning()) {
            detail::WarnUseAfterStop("TaskGroup::Run", loc);
            return Status::Stopped;
        }
        void* raw = detail::ParallelAlloc(sizeof(FnType), alignof(FnType));
        if (raw == nullptr) {
            return Status::OutOfMemory;
        }
        FnType* closure = ::new (ftl::Place, raw) FnType(ftl::Forward<Fn>(fn));
        const CallableEntry entry{
            &TaskGroup::InvokeThunk<FnType>,
            &TaskGroup::DestroyThunk<FnType>,
            static_cast<void*>(closure)};

        bool accepted = false;
        bool stopped = false;
        bool needPump = false;
        {
            LockGuard<Mutex> guard(State_->Lock);
            if (!State_->Accepting) {
                stopped = true;
            } else if (State_->Count < State_->Capacity) {
                const u32 slot = State_->Tail;
                State_->Entries[slot] = detail::TaskGroupEntry{
                    entry.Run, entry.Destroy, entry.Context};
                State_->Tail = (State_->Tail + 1) % State_->Capacity;
                ++State_->Count;
                ++State_->Pending;
                State_->AddRef();
                if (!State_->PumpScheduled) {
                    State_->PumpScheduled = true;
                    needPump = true;
                }
                State_->Cv.notify_all();
                accepted = true;
            }
        }
        if (!accepted) {
            entry.Destroy(entry.Context);
            if (stopped) {
                detail::WarnUseAfterStop("TaskGroup::Run", loc);
                return Status::Stopped;
            }
            return Status::Backpressure;
        }
        if (!needPump) {
            return Status::Ok;
        }
        if (Exec_->Submit(detail::TaskGroupPump(State_))) {
            return Status::Ok;
        }
        return Status::Backpressure;
    }

    Status Wait(ftl::SourceLocation loc = ftl::SourceLocation::current()) noexcept {
        if (State_ == nullptr || !State_->Valid) {
            return Status::OutOfMemory;
        }
        detail::TaskGroupState* state = State_;
        state->AddRef();
        if (detail::gCurrentTaskGroup == state) {
            detail::WarnNestedWait(loc);
            state->Release();
            return Status::NestedWait;
        }
        const bool onWorker = Exec_->IsWorkerThread();
        for (;;) {
            detail::TaskGroupEntry entry{};
            bool haveEntry = false;
            bool done = false;
            {
                LockGuard<Mutex> guard(state->Lock);
                if (state->Pending == 0) {
                    done = true;
                } else if (state->Count != 0) {
                    entry = state->Entries[state->Head];
                    ++state->Head;
                    if (state->Head >= state->Capacity) {
                        state->Head = 0;
                    }
                    --state->Count;
                    haveEntry = true;
                }
            }
            if (done) {
                state->Release();
                return Status::Ok;
            }
            if (haveEntry) {
                detail::ExecuteTaskGroupEntry(state, entry);
                continue;
            }
            if (onWorker) {
                ThisThread::yield();
                continue;
            }
            UniqueLock<Mutex> lock(state->Lock, defer_lock);
            lock.lock();
            state->Cv.wait(lock, [state]() noexcept {
                return state->Pending == 0 || state->Count != 0;
            });
        }
    }

    void Stop() noexcept {
        if (State_ == nullptr) {
            return;
        }
        LockGuard<Mutex> guard(State_->Lock);
        State_->Accepting = false;
        State_->Cv.notify_all();
    }

    void Deactivate() noexcept { Stop(); }

    [[nodiscard]] bool IsActive() const noexcept {
        if (State_ == nullptr) {
            return false;
        }
        LockGuard<Mutex> guard(State_->Lock);
        return State_->Accepting;
    }

    [[nodiscard]] u32 WorkerCount() const noexcept {
        return Exec_->WorkerCount();
    }

private:
    template <typename FnType>
    static void InvokeThunk(void* context) noexcept {
        (*static_cast<FnType*>(context))();
    }

    template <typename FnType>
    static void DestroyThunk(void* context) noexcept {
        FnType* closure = static_cast<FnType*>(context);
        closure->~FnType();
        detail::ParallelFree(static_cast<void*>(closure));
    }

    ExecutorT* Exec_;
    detail::TaskGroupState* State_;
};

template <ParallelExecutor ExecutorT>
TaskGroup(ExecutorT&, u32 = 256) -> TaskGroup<ExecutorT>;

template <typename ExecutorT = Executor>
using Scope = TaskGroup<ExecutorT>;

// ---------------------------------------------------------------------------
// Bounded lock-free MPMC queue used by Pipeline stage links and backpressure.
// Ограниченная lock-free MPMC-очередь для звеньев Pipeline и backpressure.
// ---------------------------------------------------------------------------
namespace detail {

inline thread_local const void* gActivePipelineState = nullptr;

template <typename T>
class BoundedQueue {
public:
    explicit BoundedQueue(usize capacity) noexcept
        : Cells_(nullptr),
          Capacity_(0),
          Mask_(0),
          EnqueuePos_(0),
          DequeuePos_(0),
          Count_(0) {
        usize requested = capacity < 2 ? 2 : capacity;
        usize power = 2;
        const usize maxValue = static_cast<usize>(-1);
        while (power < requested) {
            if (power > (maxValue >> 1)) {
                power = 0;
                break;
            }
            power <<= 1;
        }
        if (power == 0 || power > (static_cast<usize>(1) << 20)) {
            return;
        }
        if (power > maxValue / sizeof(Cell)) {
            return;
        }
        void* raw = ParallelAlloc(power * sizeof(Cell), alignof(Cell));
        if (raw == nullptr) {
            return;
        }
        Cells_ = static_cast<Cell*>(raw);
        Capacity_ = power;
        Mask_ = power - 1;
        for (usize i = 0; i < Capacity_; ++i) {
            ::new (ftl::Place, static_cast<void*>(Cells_ + i)) Cell(i);
        }
    }

    ~BoundedQueue() noexcept {
        Clear();
        if (Cells_ != nullptr) {
            for (usize i = 0; i < Capacity_; ++i) {
                Cells_[i].~Cell();
            }
            ParallelFree(static_cast<void*>(Cells_));
            Cells_ = nullptr;
        }
    }

    BoundedQueue(const BoundedQueue&) = delete;
    BoundedQueue& operator=(const BoundedQueue&) = delete;

    [[nodiscard]] bool IsValid() const noexcept { return Cells_ != nullptr; }
    [[nodiscard]] usize Capacity() const noexcept { return Capacity_; }
    [[nodiscard]] usize Size() const noexcept {
        return Count_.load(MemoryOrder::Relaxed);
    }

    bool TryPush(const T& value) noexcept { return PushImpl(value); }
    bool TryPush(T&& value) noexcept { return PushImpl(ftl::Move(value)); }

    bool TryPopInto(void* destination) noexcept {
        if (Cells_ == nullptr) {
            return false;
        }
        for (;;) {
            const usize pos = DequeuePos_.load(MemoryOrder::Relaxed);
            Cell& cell = Cells_[pos & Mask_];
            const usize sequence = cell.Sequence.load(MemoryOrder::Acquire);
            const iptr diff = static_cast<iptr>(sequence) -
                              static_cast<iptr>(pos + 1);
            if (diff == 0) {
                usize expected = pos;
                if (DequeuePos_.compare_exchange_strong(
                        expected, pos + 1, MemoryOrder::Relaxed,
                        MemoryOrder::Relaxed)) {
                    T* source = reinterpret_cast<T*>(cell.Storage);
                    ::new (ftl::Place, destination) T(ftl::Move(*source));
                    source->~T();
                    Count_.fetch_sub(1, MemoryOrder::Relaxed);
                    cell.Sequence.store(pos + Capacity_, MemoryOrder::Release);
                    return true;
                }
            } else if (diff < 0) {
                return false;
            }
        }
    }

    bool TryPop(T& out) noexcept {
        alignas(T) unsigned char storage[sizeof(T)];
        if (!TryPopInto(storage)) {
            return false;
        }
        T* value = reinterpret_cast<T*>(storage);
        out = ftl::Move(*value);
        value->~T();
        return true;
    }

    // Not thread-safe with concurrent users; for shutdown/destruction only.
    void Clear() noexcept {
        if (Cells_ == nullptr) {
            return;
        }
        for (;;) {
            const usize pos = DequeuePos_.load(MemoryOrder::Relaxed);
            Cell& cell = Cells_[pos & Mask_];
            const usize sequence = cell.Sequence.load(MemoryOrder::Acquire);
            const iptr diff = static_cast<iptr>(sequence) -
                              static_cast<iptr>(pos + 1);
            if (diff != 0) {
                break;
            }
            usize expected = pos;
            if (DequeuePos_.compare_exchange_strong(
                    expected, pos + 1, MemoryOrder::Relaxed,
                    MemoryOrder::Relaxed)) {
                T* source = reinterpret_cast<T*>(cell.Storage);
                source->~T();
                Count_.fetch_sub(1, MemoryOrder::Relaxed);
                cell.Sequence.store(pos + Capacity_, MemoryOrder::Release);
            }
        }
    }

private:
    static constexpr usize kCellAlign =
        alignof(T) > static_cast<usize>(FTL_CACHE_LINE)
            ? alignof(T)
            : static_cast<usize>(FTL_CACHE_LINE);

    struct alignas(kCellAlign) Cell {
        Atomic<usize> Sequence;
        alignas(T) unsigned char Storage[sizeof(T)];

        explicit Cell(usize sequence = 0) noexcept : Sequence(sequence) {}
    };

    template <typename U>
    bool PushImpl(U&& value) noexcept {
        if (Cells_ == nullptr) {
            return false;
        }
        for (;;) {
            const usize pos = EnqueuePos_.load(MemoryOrder::Relaxed);
            Cell& cell = Cells_[pos & Mask_];
            const usize sequence = cell.Sequence.load(MemoryOrder::Acquire);
            const iptr diff = static_cast<iptr>(sequence) -
                              static_cast<iptr>(pos);
            if (diff == 0) {
                usize expected = pos;
                if (EnqueuePos_.compare_exchange_strong(
                        expected, pos + 1, MemoryOrder::Relaxed,
                        MemoryOrder::Relaxed)) {
                    ::new (ftl::Place, static_cast<void*>(cell.Storage))
                        T(ftl::Forward<U>(value));
                    Count_.fetch_add(1, MemoryOrder::Relaxed);
                    cell.Sequence.store(pos + 1, MemoryOrder::Release);
                    return true;
                }
            } else if (diff < 0) {
                return false;
            }
        }
    }

    Cell* Cells_;
    usize Capacity_;
    usize Mask_;
    alignas(FTL_CACHE_LINE) Atomic<usize> EnqueuePos_;
    alignas(FTL_CACHE_LINE) Atomic<usize> DequeuePos_;
    alignas(FTL_CACHE_LINE) Atomic<usize> Count_;
};

} // namespace detail

// ---------------------------------------------------------------------------
// Pipeline<T>: stages chained by bounded lock-free queues; Push applies
// backpressure, Drain/Wait finish all accepted items on scheduler workers,
// Stop rejects further items and destructor drains.
// Pipeline<T>: ступени связаны ограниченными lock-free очередями; Push даёт
// backpressure, Drain/Wait завершают принятые элементы в рабочих потоках,
// Stop отклоняет новые, деструктор осушает конвейер.
// ---------------------------------------------------------------------------
template <typename T>
class Pipeline {
private:
    static constexpr u32 kMaxStages = 16;

    struct StageEntry {
        void (*Apply)(void*, T&) noexcept;
        void (*Destroy)(void*) noexcept;
        void* Fn;
    };

    struct State {
        Mutex WaitLock;
        ConditionVariable WaitCv;
        Atomic<u32> Refs;
        void* ExecCtx;
        bool (*SubmitPump)(void*, State*) noexcept;
        bool (*CheckRunning)(void*) noexcept;
        bool (*CheckWorker)(void*) noexcept;
        StageEntry Stages[kMaxStages];
        u32 StageCount;
        u32 QueueCapacity;
        u32 Started;
        detail::BoundedQueue<T>* Queues;
        bool QueuesValid;
        Atomic<u32> Accepting;
        Atomic<u32> PumpScheduled;
        Atomic<u32> Pumping;
        u64 Pushed;
        u64 Completed;

        State() noexcept
            : Refs(1),
              ExecCtx(nullptr),
              SubmitPump(nullptr),
              CheckRunning(nullptr),
              CheckWorker(nullptr),
              StageCount(0),
              QueueCapacity(1),
              Started(0),
              Queues(nullptr),
              QueuesValid(false),
              Accepting(0),
              PumpScheduled(0),
              Pumping(0),
              Pushed(0),
              Completed(0) {
            for (u32 i = 0; i < kMaxStages; ++i) {
                Stages[i] = StageEntry{nullptr, nullptr, nullptr};
            }
        }

        void AddRef() noexcept { Refs.fetch_add(1, MemoryOrder::Relaxed); }
        void Release() noexcept {
            if (Refs.fetch_sub(1, MemoryOrder::AcqRel) == 1) {
                Finalize();
            }
        }

        void NotifyWaiters() noexcept {
            LockGuard<Mutex> guard(WaitLock);
            WaitCv.notify_all();
        }

        void CompleteOne() noexcept {
            LockGuard<Mutex> guard(WaitLock);
            ++Completed;
            WaitCv.notify_all();
        }

        [[nodiscard]] bool HasQueued() const noexcept {
            if (!QueuesValid) {
                return false;
            }
            for (u32 i = 0; i < StageCount; ++i) {
                if (Queues[i].Size() != 0) {
                    return true;
                }
            }
            return false;
        }

        void PumpBody() noexcept {
            if (!QueuesValid || StageCount == 0) {
                return;
            }
            const void* previousActive = detail::gActivePipelineState;
            detail::gActivePipelineState = static_cast<const void*>(this);
            for (;;) {
                bool any = false;
                for (u32 idx = StageCount; idx-- > 0;) {
                    detail::BoundedQueue<T>& source = Queues[idx];
                    for (;;) {
                        if (source.Size() == 0) {
                            break;
                        }
                        if (idx + 1 < StageCount) {
                            detail::BoundedQueue<T>& destination =
                                Queues[idx + 1];
                            if (destination.Size() >=
                                destination.Capacity()) {
                                break;
                            }
                        }
                        alignas(T) unsigned char storage[sizeof(T)];
                        if (!source.TryPopInto(storage)) {
                            break;
                        }
                        T* item = reinterpret_cast<T*>(storage);
                        any = true;
                        Stages[idx].Apply(Stages[idx].Fn, *item);
                        if (idx + 1 < StageCount) {
                            detail::BoundedQueue<T>& destination =
                                Queues[idx + 1];
                            (void)destination.TryPush(ftl::Move(*item));
                            item->~T();
                        } else {
                            item->~T();
                            CompleteOne();
                        }
                    }
                }
                if (!any) {
                    break;
                }
            }
            detail::gActivePipelineState = previousActive;
        }

        void RunPumpTask() noexcept {
            u32 expected = 0;
            if (!Pumping.compare_exchange_strong(expected, 1,
                                                 MemoryOrder::AcqRel,
                                                 MemoryOrder::Acquire)) {
                PumpScheduled.store(0, MemoryOrder::Release);
                NotifyWaiters();
                return;
            }
            PumpBody();
            Pumping.store(0, MemoryOrder::Release);
            PumpScheduled.store(0, MemoryOrder::Release);
            NotifyWaiters();
            if (HasQueued()) {
                u32 scheduleExpected = 0;
                if (PumpScheduled.compare_exchange_strong(
                        scheduleExpected, 1, MemoryOrder::AcqRel,
                        MemoryOrder::Acquire)) {
                    if (!CheckRunning(ExecCtx)) {
                        PumpScheduled.store(0, MemoryOrder::Release);
                        NotifyWaiters();
                    } else if (!SubmitPump(ExecCtx, this)) {
                        // PumpClosure destructor clears schedule and notifies.
                    }
                }
            }
        }

        bool TryInlinePump() noexcept {
            u32 expected = 0;
            if (!Pumping.compare_exchange_strong(expected, 1,
                                                 MemoryOrder::AcqRel,
                                                 MemoryOrder::Acquire)) {
                return false;
            }
            AddRef();
            PumpBody();
            Pumping.store(0, MemoryOrder::Release);
            Release();
            return true;
        }

        void OnPumpDropped() noexcept {
            PumpScheduled.store(0, MemoryOrder::Release);
            NotifyWaiters();
        }

        bool EnsurePump() noexcept {
            u32 expected = 0;
            if (!PumpScheduled.compare_exchange_strong(
                    expected, 1, MemoryOrder::AcqRel,
                    MemoryOrder::Acquire)) {
                return true;
            }
            if (!CheckRunning(ExecCtx)) {
                PumpScheduled.store(0, MemoryOrder::Release);
                NotifyWaiters();
                return false;
            }
            if (SubmitPump(ExecCtx, this)) {
                return true;
            }
            return false;
        }

        void Finalize() noexcept {
            void* self = static_cast<void*>(this);
            if (Queues != nullptr) {
                for (u32 i = 0; i < StageCount; ++i) {
                    Queues[i].~BoundedQueue<T>();
                }
                detail::ParallelFree(static_cast<void*>(Queues));
                Queues = nullptr;
            }
            for (u32 i = 0; i < StageCount; ++i) {
                if (Stages[i].Destroy != nullptr) {
                    Stages[i].Destroy(Stages[i].Fn);
                }
            }
            StageCount = 0;
            this->~State();
            detail::ParallelFree(self);
        }
    };

    struct PumpClosure {
        State* S;
        bool Ran;

        explicit PumpClosure(State* state) noexcept : S(state), Ran(false) {
            if (S != nullptr) {
                S->AddRef();
            }
        }
        PumpClosure(PumpClosure&& other) noexcept
            : S(other.S), Ran(other.Ran) {
            other.S = nullptr;
            other.Ran = false;
        }
        PumpClosure(const PumpClosure&) = delete;
        PumpClosure& operator=(const PumpClosure&) = delete;
        PumpClosure& operator=(PumpClosure&&) = delete;

        ~PumpClosure() noexcept {
            if (S != nullptr) {
                if (!Ran) {
                    S->OnPumpDropped();
                }
                S->Release();
            }
        }

        void operator()() noexcept {
            if (S != nullptr) {
                Ran = true;
                S->RunPumpTask();
            }
        }
    };

    template <typename ExecutorT>
    static bool SubmitPumpThunk(void* execCtx, State* state) noexcept {
        return static_cast<ExecutorT*>(execCtx)->Submit(PumpClosure(state));
    }

    template <typename ExecutorT>
    static bool IsRunningThunk(void* execCtx) noexcept {
        return static_cast<ExecutorT*>(execCtx)->IsRunning();
    }

    template <typename ExecutorT>
    static bool IsWorkerThunk(void* execCtx) noexcept {
        return static_cast<ExecutorT*>(execCtx)->IsWorkerThread();
    }

    template <typename FnType>
    static void StageInvokeThunk(void* fn, T& item) noexcept {
        (*static_cast<FnType*>(fn))(item);
    }

    template <typename FnType>
    static void StageDestroyThunk(void* fn) noexcept {
        FnType* closure = static_cast<FnType*>(fn);
        closure->~FnType();
        detail::ParallelFree(static_cast<void*>(closure));
    }

public:
    template <typename ExecutorT>
        requires ParallelExecutor<ExecutorT>
    explicit Pipeline(ExecutorT& executor, u32 queueCapacity = 64) noexcept
        : State_(nullptr) {
        void* raw = detail::ParallelAlloc(sizeof(State), alignof(State));
        if (raw == nullptr) {
            return;
        }
        State_ = ::new (ftl::Place, raw) State();
        State_->ExecCtx = static_cast<void*>(&executor);
        State_->SubmitPump = &Pipeline::SubmitPumpThunk<ExecutorT>;
        State_->CheckRunning = &Pipeline::IsRunningThunk<ExecutorT>;
        State_->CheckWorker = &Pipeline::IsWorkerThunk<ExecutorT>;
        State_->QueueCapacity = queueCapacity == 0 ? 1u : queueCapacity;
    }

    ~Pipeline() noexcept {
        if (State_ == nullptr) {
            return;
        }
        State_->Accepting.store(0, MemoryOrder::Release);
        if (detail::gActivePipelineState == static_cast<const void*>(State_)) {
            // Own-stage destruction: active pump keeps its state ref and drains
            // accepted items; destructor must not wait on itself.
            // Уничтожение из своей ступени: активный pump держит ссылку и
            // доосушает элементы; деструктор не ждёт сам себя.
            if constexpr (detail::kParallelChecks) {
                detail::Warn(
                    "FTL-MT-10",
                    "Pipeline destroyed inside its own stage; active pump defers drain.",
                    "Pipeline уничтожен внутри своей ступени; активный pump откладывает Drain.",
                    ftl::SourceLocation::current());
            }
            State_->NotifyWaiters();
        } else {
            (void)Drain();
        }
        State_->Release();
        State_ = nullptr;
    }

    Pipeline(const Pipeline&) = delete;
    Pipeline& operator=(const Pipeline&) = delete;
    Pipeline(Pipeline&&) = delete;
    Pipeline& operator=(Pipeline&&) = delete;

    template <typename Fn>
        requires ftl::Invocable<ftl::DecayT<Fn>&, T&> &&
                 ftl::ConstructibleFrom<ftl::DecayT<Fn>, Fn>
    Status Stage(Fn&& fn,
                 ftl::SourceLocation loc = ftl::SourceLocation::current()) noexcept {
        using FnType = ftl::DecayT<Fn>;
        if (State_ == nullptr) {
            return Status::OutOfMemory;
        }
        void* raw = detail::ParallelAlloc(sizeof(FnType), alignof(FnType));
        if (raw == nullptr) {
            return Status::OutOfMemory;
        }
        FnType* closure = ::new (ftl::Place, raw) FnType(ftl::Forward<Fn>(fn));
        const StageEntry entry{&Pipeline::StageInvokeThunk<FnType>,
                               &Pipeline::StageDestroyThunk<FnType>,
                               static_cast<void*>(closure)};
        bool accepted = false;
        {
            LockGuard<Mutex> guard(State_->WaitLock);
            if (State_->QueuesValid ||
                State_->Accepting.load(MemoryOrder::Acquire) != 0) {
                accepted = false;
            } else if (State_->StageCount >= kMaxStages) {
                accepted = false;
            } else {
                State_->Stages[State_->StageCount] = entry;
                ++State_->StageCount;
                accepted = true;
            }
        }
        if (!accepted) {
            entry.Destroy(entry.Fn);
            if constexpr (detail::kParallelChecks) {
                detail::Warn("FTL-MT-11",
                             "Pipeline::Stage rejected: stages must be added before Start.",
                             "Pipeline::Stage отклонён: ступени добавляются до Start.",
                             loc);
            }
            return Status::InvalidArgument;
        }
        return Status::Ok;
    }

    Status Start(ftl::SourceLocation loc =
                     ftl::SourceLocation::current()) noexcept {
        if (State_ == nullptr) {
            return Status::OutOfMemory;
        }
        LockGuard<Mutex> guard(State_->WaitLock);
        if (State_->Accepting.load(MemoryOrder::Acquire) != 0) {
            return Status::Ok;
        }
        if (State_->StageCount == 0) {
            if constexpr (detail::kParallelChecks) {
                detail::Warn("FTL-MT-11",
                             "Pipeline::Start requires at least one Stage before starting.",
                             "Pipeline::Start требует хотя бы одну Stage перед запуском.",
                             loc);
            }
            return Status::InvalidArgument;
        }
        if (!State_->QueuesValid) {
            if (State_->Queues == nullptr) {
                const usize bytes = static_cast<usize>(State_->StageCount) *
                                    sizeof(detail::BoundedQueue<T>);
                void* raw = detail::ParallelAlloc(
                    bytes, alignof(detail::BoundedQueue<T>));
                if (raw == nullptr) {
                    return Status::OutOfMemory;
                }
                State_->Queues =
                    static_cast<detail::BoundedQueue<T>*>(raw);
                for (u32 i = 0; i < State_->StageCount; ++i) {
                    ::new (ftl::Place, static_cast<void*>(State_->Queues + i))
                        detail::BoundedQueue<T>(State_->QueueCapacity);
                }
                for (u32 i = 0; i < State_->StageCount; ++i) {
                    if (!State_->Queues[i].IsValid()) {
                        for (u32 j = 0; j < State_->StageCount; ++j) {
                            State_->Queues[j].~BoundedQueue<T>();
                        }
                        detail::ParallelFree(
                            static_cast<void*>(State_->Queues));
                        State_->Queues = nullptr;
                        return Status::OutOfMemory;
                    }
                }
                State_->QueuesValid = true;
            }
        }
        State_->Started = 1;
        State_->Accepting.store(1, MemoryOrder::Release);
        State_->WaitCv.notify_all();
        return Status::Ok;
    }

    Status Stop(bool drain = true,
                ftl::SourceLocation loc =
                    ftl::SourceLocation::current()) noexcept {
        if (State_ == nullptr) {
            return Status::Ok;
        }
        State_->Accepting.store(0, MemoryOrder::Release);
        State_->NotifyWaiters();
        if (drain) {
            return Drain(loc);
        }
        return Status::Ok;
    }

    Status Drain(ftl::SourceLocation loc =
                     ftl::SourceLocation::current()) noexcept {
        if (State_ == nullptr) {
            return Status::OutOfMemory;
        }
        State* state = State_;
        state->AddRef();
        if (detail::gActivePipelineState == static_cast<const void*>(state)) {
            if constexpr (detail::kParallelChecks) {
                detail::Warn(
                    "FTL-MT-10",
                    "Pipeline Drain/Wait/Stop(true) called inside its own stage; returning NestedWait.",
                    "Pipeline Drain/Wait/Stop(true) вызван внутри своей ступени; возвращён NestedWait.",
                    loc);
            }
            state->Release();
            return Status::NestedWait;
        }
        if (!state->QueuesValid) {
            state->Release();
            return Status::Ok;
        }
        const bool onWorker = state->CheckWorker(state->ExecCtx);
        for (;;) {
            bool done = false;
            {
                LockGuard<Mutex> guard(state->WaitLock);
                done = state->Completed >= state->Pushed;
            }
            if (done) {
                // Release after the WaitLock guard is destroyed so Finalize
                // can never free a locked state mutex.
                state->Release();
                return Status::Ok;
            }
            if (!state->EnsurePump()) {
                if (state->TryInlinePump()) {
                    continue;
                }
            } else if (onWorker) {
                if (state->TryInlinePump()) {
                    continue;
                }
            }
            if (onWorker) {
                ThisThread::yield();
                continue;
            }
            UniqueLock<Mutex> lock(state->WaitLock, defer_lock);
            lock.lock();
            state->WaitCv.wait(lock, [state]() noexcept {
                return state->Completed >= state->Pushed ||
                       state->PumpScheduled.load(MemoryOrder::Acquire) == 0 ||
                       !state->CheckRunning(state->ExecCtx);
            });
        }
    }

    Status Wait(ftl::SourceLocation loc =
                    ftl::SourceLocation::current()) noexcept {
        return Drain(loc);
    }

    Status Push(const T& item,
                ftl::SourceLocation loc = ftl::SourceLocation::current()) noexcept {
        return PushImpl(item, loc);
    }

    Status Push(T&& item,
                ftl::SourceLocation loc = ftl::SourceLocation::current()) noexcept {
        return PushImpl(ftl::Move(item), loc);
    }

    [[nodiscard]] u64 PushedCount() const noexcept {
        if (State_ == nullptr) {
            return 0;
        }
        LockGuard<Mutex> guard(State_->WaitLock);
        return State_->Pushed;
    }

    [[nodiscard]] u64 CompletedCount() const noexcept {
        if (State_ == nullptr) {
            return 0;
        }
        LockGuard<Mutex> guard(State_->WaitLock);
        return State_->Completed;
    }

    [[nodiscard]] bool IsIdle() const noexcept {
        if (State_ == nullptr) {
            return true;
        }
        LockGuard<Mutex> guard(State_->WaitLock);
        return State_->Completed >= State_->Pushed;
    }

    [[nodiscard]] bool IsAccepting() const noexcept {
        return State_ != nullptr &&
               State_->Accepting.load(MemoryOrder::Acquire) != 0;
    }

    [[nodiscard]] u32 StageCount() const noexcept {
        return State_ != nullptr ? State_->StageCount : 0u;
    }

    [[nodiscard]] u32 QueueCapacity() const noexcept {
        return State_ != nullptr ? State_->QueueCapacity : 0u;
    }

private:
    // Backpressure: bounded input queue full (item rejected) or scheduler
    // rejected the pump after enqueue (item stays queued; Drain/Wait resumes).
    // Backpressure: входная очередь полна (элемент отклонён) либо планировщик
    // отклонил pump после постановки (элемент в очереди; Drain/Wait продолжит).
    template <typename U>
    Status PushImpl(U&& item,
                    const ftl::SourceLocation& loc) noexcept {
        if (State_ == nullptr || !State_->QueuesValid) {
            detail::WarnUseAfterStop("Pipeline::Push", loc);
            return Status::Stopped;
        }
        if (!State_->CheckRunning(State_->ExecCtx)) {
            detail::WarnUseAfterStop("Pipeline::Push", loc);
            return Status::Stopped;
        }
        bool accepted = false;
        bool accepting = false;
        {
            LockGuard<Mutex> guard(State_->WaitLock);
            accepting =
                State_->Accepting.load(MemoryOrder::Acquire) != 0;
            if (accepting &&
                State_->Queues[0].TryPush(ftl::Forward<U>(item))) {
                ++State_->Pushed;
                accepted = true;
                State_->WaitCv.notify_all();
            }
        }
        if (!accepting) {
            detail::WarnUseAfterStop("Pipeline::Push", loc);
            return Status::Stopped;
        }
        if (!accepted) {
            return Status::Backpressure;
        }
        if (!State_->EnsurePump()) {
            return Status::Backpressure;
        }
        return Status::Ok;
    }

    State* State_;
};

} // namespace mt
} // namespace ftl
