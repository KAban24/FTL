#pragma once

// Bounded-queue worker pool and parallel-for foundation.
// Пул рабочих потоков с ограниченной очередью и параллельным циклом.

#include "mt.hpp"
#include "alloc.hpp"
#include "config.hpp"
#include "diagnostics.hpp"
#include "types.hpp"

#include "placement.hpp"
#include "traits.hpp"
#include "utility.hpp"

namespace ftl::sf {

// Compile-time contract for scheduled callables. Pseudo-Rust rule: callbacks
// run on worker threads, so shared state must be synchronized with ftl::mt
// primitives or ftl::sf::mt::Vector; plain shared containers are a data race.
// Контракт времени компиляции: задачи идут в рабочих потоках, поэтому общее
// состояние синхронизируется примитивами ftl::mt или ftl::sf::mt::Vector.
template <typename T, typename... Args>
struct RequireCallable {
    using Callable = typename ftl::Decay<T>::type;
    static constexpr bool kValue = ftl::IsInvocable<Callable&, Args...>::value;
    SF_STATIC_REQUIRE(kValue, "SCHED-01",
                      "Callable must be invocable with the requested arguments.",
                      "Функция должна вызываться с указанными аргументами.");
    static constexpr bool value = kValue;
};

class Scheduler {
public:
    using TaskFn = void (*)(void*);

    struct Task {
        TaskFn Function = nullptr;
        void* Context = nullptr;
    };

    struct Stats {
        u64 Submitted;
        u64 Executed;
        u64 Rejected;
        u64 Dropped;
        u64 Active;
        u64 QueueDepth;
        u32 QueueCapacity;
        u32 Workers;
    };

    static constexpr u32 kMaxWorkers = 256;
    static constexpr u32 kInvalidWorkerIndex = 0xFFFFFFFFu;
    static constexpr u32 kDefaultQueuePerWorker = 1024;
    static constexpr u32 kMaxDefaultQueueCapacity = 65536;
    static constexpr u32 kMaxQueueCapacity = 1048576;
    static constexpr usize kInlineThreshold = 64;

    // workerCount == 0 selects hardware concurrency; the value is clamped to
    // [1, kMaxWorkers]. Requesting more workers than hardware threads is
    // allowed (oversubscription) but adds scheduling latency.
    // workerCount == 0 выбирает число аппаратных потоков; значение
    // ограничивается [1, kMaxWorkers]. Запрос больше аппаратных потоков
    // разрешён (переподписка), но увеличивает задержки планирования.
    // queueCapacity == 0 selects min(workers * 1024, 65536); explicit values
    // are clamped to kMaxQueueCapacity. The scheduler starts stopped.
    // queueCapacity == 0 выбирает min(workers * 1024, 65536); явные значения
    // ограничиваются kMaxQueueCapacity. Планировщик создаётся остановленным.
    explicit Scheduler(u32 workerCount = 0, u32 queueCapacity = 0) noexcept;
    // Drains via Stop(true); destroy from the owning/external thread, never
    // from a worker task of this scheduler.
    // Освобождает через Stop(true); уничтожай из внешнего потока, не из
    // рабочей задачи этого планировщика.
    ~Scheduler() noexcept;
    Scheduler(const Scheduler&) = delete;
    Scheduler& operator=(const Scheduler&) = delete;
    Scheduler(Scheduler&&) = delete;
    Scheduler& operator=(Scheduler&&) = delete;

    // Idempotent. Returns true if running. Restart after Stop is supported;
    // returns false if storage allocation or worker thread creation failed.
    // Идемпотентно. Возвращает true, если запущен. Перезапуск после Stop
    // поддержан; false при ошибке выделения памяти или создании потока.
    bool Start() noexcept;
    [[nodiscard]] bool IsRunning() const noexcept;

    // drain == true processes all queued and active tasks before joining;
    // drain == false drops queued tasks (freeing closures), lets active tasks
    // finish, then joins. Returns false only if called from this scheduler's
    // own worker thread (self-join is refused to avoid deadlock).
    // drain == true выполняет очередь и активные задачи перед join;
    // drain == false отбрасывает очередь (освобождая замыкания), даёт
    // активным задачам завершиться и делает join. false — только при вызове
    // из собственного рабочего потока (самозащита от deadlock).
    bool Stop(bool drain = true) noexcept;
    bool Shutdown(bool drain = true) noexcept { return Stop(drain); }

    // Waits until queue and active tasks are empty. Returns false when called
    // from a worker of this scheduler (waiting would deadlock on itself).
    // Ждёт опустошения очереди и завершения активных задач. Возвращает false
    // из рабочего потока этого планировщика (ожидание заблокировало бы себя).
    [[nodiscard]] bool WaitIdle() noexcept;
    // Best-effort timeout without timed condition-variable support: polls
    // using ThisThread::sleep_for slices. Prefer WaitIdle() when possible.
    // Таймаут без timed-CV: опрос через sleep_for. По возможности используй
    // WaitIdle().
    [[nodiscard]] bool WaitIdleFor(u64 timeoutNanoseconds) noexcept;
    [[nodiscard]] Stats GetStats() const noexcept;

    [[nodiscard]] u32 WorkerCount() const noexcept { return WorkerCount_; }
    [[nodiscard]] u32 QueueCapacity() const noexcept { return Capacity_; }
    // True when the calling thread is a worker of this scheduler.
    // Истина, если вызывающий поток — рабочий поток этого планировщика.
    [[nodiscard]] bool IsWorkerThread() const noexcept {
        return IsCurrentThreadWorker();
    }
    // Stable zero-based worker index on a worker thread, kInvalidWorkerIndex otherwise.
    // Стабильный индекс рабочего потока (с нуля), kInvalidWorkerIndex вне рабочих потоков.
    [[nodiscard]] u32 CurrentWorkerIndex() const noexcept;

    // Raw task submission: no allocation on the hot path. Returns false when
    // not running, queue is full (backpressure), or Function is null. Task
    // callbacks must not throw; they run without the queue lock.
    // Отправка сырой задачи: без выделения памяти. false при остановленном
    // планировщике, переполненной очереди (backpressure) или Function == null.
    // Задачи не должны бросать исключения и выполняются без блокировки очереди.
    bool Submit(Task task) noexcept;

    // Closure submission: allocates the closure in SF allocator storage,
    // invokes it on a worker, then destroys and frees it. On rejection it is
    // destroyed and freed before returning false. Callable must be invocable
    // as void() and move- or copy-constructible; exceptions are not supported.
    // Замыкание выделяется в аллокаторе SF, вызывается в рабочем потоке,
    // затем уничтожается и освобождается. При отказе освобождается до выхода.
    // Callable вызывается как void(), move/copy-конструируем, без исключений.
    template <typename Fn,
              typename ftl::EnableIf<!ftl::IsSame<
                  typename ftl::Decay<Fn>::type, Task>::value, int>::type = 0>
    bool Submit(Fn&& fn) noexcept {
        using Decayed = typename ftl::Decay<Fn>::type;
        SF_STATIC_REQUIRE(ftl::IsInvocable<Decayed&>::value, "SCHED-02",
                          "Scheduler::Submit callable must be invocable as void() with no arguments.",
                          "Функция Scheduler::Submit должна вызываться как void() без аргументов.");
        SF_STATIC_REQUIRE(
            ftl::IsMoveConstructible<Decayed>::value ||
                ftl::IsCopyConstructible<Decayed>::value,
            "SCHED-03",
            "Scheduler::Submit callable must be move- or copy-constructible into scheduler storage.",
            "Функция Scheduler::Submit должна быть move- или copy-конструируемой в хранилище планировщика.");
        SF_STATIC_REQUIRE((ftl::IsConstructible<Decayed, Fn&&>::value),
                          "SCHED-04",
                          "Scheduler::Submit callable must be constructible from the forwarded callable.",
                          "Функция Scheduler::Submit должна конструироваться из переданного callable.");
        SF_STATIC_REQUIRE(ftl::IsDestructible<Decayed>::value, "SCHED-05",
                          "Scheduler callable must be destructible; callbacks run on worker threads, so synchronize shared state with ftl::mt primitives or ftl::sf::mt::Vector.",
                          "Callable планировщика должен корректно уничтожаться; задачи идут в рабочих потоках, синхронизируй общее состояние примитивами ftl::mt или ftl::sf::mt::Vector.");
        return SubmitClosure<Decayed>(ftl::Forward<Fn>(fn));
    }

    // Runs [0, count) in chunks; fn(index) is used when invocable with one
    // argument, otherwise fn(begin, end) range callback is required. The
    // calling thread participates and waits for accepted tasks to finish. fn
    // must not throw. chunkSize == 0 picks an automatic chunk. Inline
    // fallback is used when stopped, count < kInlineThreshold, or called from
    // this scheduler's worker. Returns true if count == 0 or at least one
    // task was accepted by the running pool; false for inline-only fallback.
    // Выполняет [0, count) частями; fn(index) или fn(begin, end). Вызывающий
    // поток участвует и ждёт принятые задачи. fn не должен бросать исключения.
    // chunkSize == 0 — авторазмер. Inline-fallback при остановке, малом count
    // или вызове из рабочего потока. true при count == 0 или если пул принял
    // хотя бы одну задачу; false при полностью inline-fallback.
    template <typename Fn>
    bool ParallelFor(usize count, usize chunkSize, Fn&& fn) noexcept {
        using Callable = typename ftl::RemoveReference<Fn>::type;
        SF_STATIC_REQUIRE(ftl::IsObject<Callable>::value, "SCHED-06",
                          "Scheduler::ParallelFor requires a callable object (lambda or functor).",
                          "Scheduler::ParallelFor требует объект-функцию (лямбду или функтор).");
        constexpr bool kIndexCallable =
            ftl::IsInvocable<Callable&, usize>::value;
        constexpr bool kRangeCallable =
            ftl::IsInvocable<Callable&, usize, usize>::value;
        SF_STATIC_REQUIRE(kIndexCallable || kRangeCallable, "SCHED-07",
                          "Scheduler::ParallelFor callable must accept (usize index) or (usize begin, usize end) and must not throw.",
                          "Функция Scheduler::ParallelFor должна принимать (usize index) или (usize begin, usize end) и не должна бросать исключения.");

        if (count == 0) {
            return true;
        }
        if (chunkSize == 0) {
            const usize parts =
                static_cast<usize>(WorkerCount_) * static_cast<usize>(4);
            chunkSize = count / (parts != 0 ? parts : static_cast<usize>(1));
            if (chunkSize == 0) {
                chunkSize = 1;
            }
        }
        const usize totalChunks =
            count / chunkSize + ((count % chunkSize) != 0 ? 1u : 0u);

        Callable* callable = &fn;
        void* callableRaw =
            const_cast<void*>(static_cast<const void*>(callable));
        constexpr bool kUseRange = !kIndexCallable && kRangeCallable;
        auto runRange = [](void* raw, usize begin, usize end) noexcept {
            Callable* target = static_cast<Callable*>(raw);
            if constexpr (kUseRange) {
                (*target)(begin, end);
            } else {
                for (usize i = begin; i < end; ++i) {
                    (*target)(i);
                }
            }
        };

        if (!IsRunning() || count < kInlineThreshold ||
            IsCurrentThreadWorker()) {
            RunChunksInline(runRange, callableRaw, count, chunkSize,
                            totalChunks);
            return false;
        }

        ParallelContext context(runRange, callableRaw, count, chunkSize,
                                totalChunks);
        bool poolAccepted = false;
        u32 attempts = WorkerCount_;
        if (static_cast<usize>(attempts) > totalChunks) {
            attempts = static_cast<u32>(totalChunks);
        }
        for (u32 i = 0; i < attempts; ++i) {
            if (!Submit(Task{&Scheduler::ParallelWorkerTask, &context})) {
                break;
            }
            poolAccepted = true;
        }
        for (;;) {
            const usize chunk = context.NextChunk.fetch_add(
                static_cast<usize>(1), ftl::mt::MemoryOrder::Relaxed);
            if (chunk >= totalChunks) {
                break;
            }
            const usize begin = chunk * chunkSize;
            usize end = begin + chunkSize;
            if (end > count || end < begin) {
                end = count;
            }
            runRange(callableRaw, begin, end);
        }
        if (poolAccepted) {
            (void)WaitIdle();
        }
        return poolAccepted;
    }

    template <typename Fn>
    bool ParallelFor(usize count, Fn&& fn) noexcept {
        return ParallelFor(count, static_cast<usize>(0),
                           ftl::Forward<Fn>(fn));
    }

private:
    struct TaskEntry {
        TaskFn Function = nullptr;
        void* Context = nullptr;
        void (*Destroy)(void*) noexcept = nullptr;
    };

    struct ParallelContext {
        void (*RunRange)(void*, usize, usize);
        void* Fn;
        usize Count;
        usize ChunkSize;
        usize TotalChunks;
        ftl::mt::Atomic<usize> NextChunk;

        ParallelContext(void (*runRange)(void*, usize, usize), void* fn,
                        usize count, usize chunkSize, usize totalChunks) noexcept
            : RunRange(runRange),
              Fn(fn),
              Count(count),
              ChunkSize(chunkSize),
              TotalChunks(totalChunks),
              NextChunk(static_cast<usize>(0)) {}
    };

    bool EnqueueEntry(TaskEntry entry) noexcept;
    void NoteAllocationFailure() noexcept;
    void WorkerLoop(u32 workerIndex) noexcept;
    [[nodiscard]] bool IsCurrentThreadWorker() const noexcept;
    [[nodiscard]] bool IsIdleLocked() const noexcept {
        return QueueCount_ == 0 && Active_ == 0 && Dropping_ == 0;
    }
    static void ParallelWorkerTask(void* context) noexcept;

    template <typename Runner>
    static void RunChunksInline(Runner& runner, void* fn, usize count,
                                usize chunkSize, usize totalChunks) noexcept {
        for (usize chunk = 0; chunk < totalChunks; ++chunk) {
            const usize begin = chunk * chunkSize;
            usize end = begin + chunkSize;
            if (end > count || end < begin) {
                end = count;
            }
            runner(fn, begin, end);
        }
    }

    template <typename Callable>
    static void ClosureThunk(void* context) noexcept {
        Callable* closure = static_cast<Callable*>(context);
        (*closure)();
    }

    template <typename Callable>
    static void ClosureDestroy(void* context) noexcept {
        Callable* closure = static_cast<Callable*>(context);
        closure->~Callable();
        FreeBytes(static_cast<void*>(closure));
    }

    template <typename Decayed, typename Fn>
    bool SubmitClosure(Fn&& fn) noexcept {
        void* raw = AllocBytes(sizeof(Decayed), alignof(Decayed));
        if (raw == nullptr) {
            NoteAllocationFailure();
            return false;
        }
        Decayed* closure = ::new (ftl::Place, raw) Decayed(ftl::Forward<Fn>(fn));
        TaskEntry entry;
        entry.Function = &ClosureThunk<Decayed>;
        entry.Context = closure;
        entry.Destroy = &ClosureDestroy<Decayed>;
        if (!EnqueueEntry(entry)) {
            ClosureDestroy<Decayed>(closure);
            return false;
        }
        return true;
    }

    TaskEntry* Entries_;
    ftl::mt::Thread* ThreadsStorage_;
    u32 Capacity_;
    u32 WorkerCount_;
    u32 Head_;
    u32 Tail_;
    u32 QueueCount_;
    u32 Active_;
    u32 Dropping_;
    u32 ConstructedThreads_;
    bool Running_;
    bool StopRequested_;
    bool DiscardPending_;
    bool BackpressureReported_;
    u64 Submitted_;
    u64 Executed_;
    u64 Rejected_;
    u64 Dropped_;
    mutable ftl::mt::Mutex Lock_;
    ftl::mt::Mutex ControlMutex_;
    ftl::mt::ConditionVariable WorkCv_;
    ftl::mt::ConditionVariable IdleCv_;
};

} // namespace ftl::sf
