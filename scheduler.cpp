#include "scheduler.hpp"

#include "mt.hpp"
#include "alloc.hpp"
#include "config.hpp"
#include "diagnostics.hpp"
#include "types.hpp"

#include "placement.hpp"
#include "traits.hpp"
#include "utility.hpp"

namespace ftl::sf {
namespace {

// Worker loop identity for self-wait/self-stop detection without locks.
// Идентификатор рабочего потока для защиты от ожидания/остановки самого себя.
thread_local const Scheduler* gWorkerOwner = nullptr;
thread_local u32 gWorkerIndex = Scheduler::kInvalidWorkerIndex;

constexpr u64 kWaitPollSliceNs = static_cast<u64>(100000);

[[maybe_unused]] void EmitSchedulerHintOnce() noexcept {
    if constexpr (kDebugDiagnostics) {
        static ftl::mt::Atomic<u32> shown{static_cast<u32>(0)};
        u32 expected = 0;
        if (shown.compare_exchange_strong(expected, static_cast<u32>(1),
                                          ftl::mt::MemoryOrder::Relaxed)) {
            diag::Explain("scheduler");
        }
    }
}

} // namespace

Scheduler::Scheduler(u32 workerCount, u32 queueCapacity) noexcept
    : Entries_(nullptr),
      ThreadsStorage_(nullptr),
      Capacity_(0),
      WorkerCount_(0),
      Head_(0),
      Tail_(0),
      QueueCount_(0),
      Active_(0),
      Dropping_(0),
      ConstructedThreads_(0),
      Running_(false),
      StopRequested_(false),
      DiscardPending_(false),
      BackpressureReported_(false),
      Submitted_(0),
      Executed_(0),
      Rejected_(0),
      Dropped_(0) {
    u32 hardware = ftl::mt::ThisThread::hardware_concurrency();
    if (hardware == 0) {
        hardware = 1;
    }
    if (workerCount == 0) {
        WorkerCount_ = hardware;
    } else {
        WorkerCount_ = workerCount;
    }
    const bool oversubscribed = workerCount != 0 && workerCount > hardware;
    if (WorkerCount_ > kMaxWorkers) {
        if constexpr (kDebugDiagnostics) {
            diag::Warn("SF-SCHED-18",
                       "Invalid or excessive worker count; clamped to kMaxWorkers (256).",
                       "Некорректное или чрезмерное число рабочих потоков; ограничено kMaxWorkers (256).",
                       "Request 0 for hardware concurrency or a value up to kMaxWorkers.",
                       "Укажи 0 для аппаратной конкурентности или значение до kMaxWorkers.");
        }
        WorkerCount_ = kMaxWorkers;
    }
    if (WorkerCount_ == 0) {
        WorkerCount_ = 1;
    }
    if (oversubscribed) {
        if constexpr (kDebugDiagnostics) {
            diag::Tip("SF-SCHED-19",
                      "Requested workers exceed hardware concurrency (oversubscription); expect extra scheduling latency.",
                      "Запрошено больше рабочих потоков, чем аппаратных (переподписка); возможны задержки планирования.",
                      "Use workerCount = 0 for auto sizing or no more than hardware concurrency for latency-sensitive work.",
                      "Используй workerCount = 0 для автоподбора или не больше аппаратной конкурентности для чувствительных к задержкам задач.");
        }
    }

    if (queueCapacity == 0) {
        u64 desired = static_cast<u64>(WorkerCount_) *
                      static_cast<u64>(kDefaultQueuePerWorker);
        if (desired > static_cast<u64>(kMaxDefaultQueueCapacity)) {
            desired = static_cast<u64>(kMaxDefaultQueueCapacity);
        }
        if (desired == 0) {
            desired = 1;
        }
        Capacity_ = static_cast<u32>(desired);
    } else if (queueCapacity > kMaxQueueCapacity) {
        if constexpr (kDebugDiagnostics) {
            diag::Warn("SF-SCHED-20",
                       "Invalid or excessive queue capacity; clamped to kMaxQueueCapacity.",
                       "Некорректная или чрезмерная ёмкость очереди; ограничена kMaxQueueCapacity.",
                       "Pass 0 for the default or a bounded capacity up to kMaxQueueCapacity.",
                       "Передай 0 для значения по умолчанию или ограниченную ёмкость до kMaxQueueCapacity.");
        }
        Capacity_ = kMaxQueueCapacity;
    } else {
        Capacity_ = queueCapacity;
    }

    const usize entryBytes =
        sizeof(TaskEntry) * static_cast<usize>(Capacity_);
    const usize threadBytes =
        sizeof(ftl::mt::Thread) * static_cast<usize>(WorkerCount_);
    Entries_ = static_cast<TaskEntry*>(AllocBytes(entryBytes, alignof(TaskEntry)));
    ThreadsStorage_ =
        static_cast<ftl::mt::Thread*>(AllocBytes(threadBytes, alignof(ftl::mt::Thread)));
    if (Entries_ == nullptr || ThreadsStorage_ == nullptr) {
        if constexpr (kDebugDiagnostics) {
            diag::Error("SF-SCHED-21",
                        "Scheduler storage allocation failed; Start() will refuse to run.",
                        "Не удалось выделить хранилище планировщика; Start() откажется запускаться.",
                        "Reduce queueCapacity/workerCount or free memory before constructing Scheduler.",
                        "Уменьши queueCapacity/workerCount или освободи память перед созданием Scheduler.");
        }
        if (Entries_ != nullptr) {
            FreeBytes(static_cast<void*>(Entries_));
            Entries_ = nullptr;
        }
        if (ThreadsStorage_ != nullptr) {
            FreeBytes(static_cast<void*>(ThreadsStorage_));
            ThreadsStorage_ = nullptr;
        }
    }

    if constexpr (kDebugDiagnostics) {
        EmitSchedulerHintOnce();
        diag::Info("SF-SCHED-22",
                   "Scheduler configured: bounded FIFO queue, non-blocking Submit, fixed worker pool.",
                   "Scheduler настроен: ограниченная FIFO-очередь, неблокирующий Submit, фиксированный пул потоков.");
    }
}

Scheduler::~Scheduler() noexcept {
    (void)Stop(true);
    if (Entries_ != nullptr) {
        FreeBytes(static_cast<void*>(Entries_));
        Entries_ = nullptr;
    }
    if (ThreadsStorage_ != nullptr) {
        FreeBytes(static_cast<void*>(ThreadsStorage_));
        ThreadsStorage_ = nullptr;
    }
}

bool Scheduler::Start() noexcept {
    // Calling Start from a worker must not race with Stop joining that worker.
    // Вызов Start из рабочего потока не должен гоняться со Stop/join.
    if (IsCurrentThreadWorker()) {
        return IsRunning();
    }
    ftl::mt::LockGuard<ftl::mt::Mutex> control(ControlMutex_);
    if (ConstructedThreads_ != 0) {
        return true;
    }
    if (Entries_ == nullptr || ThreadsStorage_ == nullptr || Capacity_ == 0) {
        if constexpr (kDebugDiagnostics) {
            diag::Error("SF-SCHED-23",
                        "Scheduler start failed: storage allocation failed or scheduler is invalid.",
                        "Запуск Scheduler не удался: ошибка выделения хранилища или некорректный планировщик.",
                        "Construct a new Scheduler and check memory limits.",
                        "Создай новый Scheduler и проверь лимиты памяти.");
        }
        return false;
    }

    {
        ftl::mt::LockGuard<ftl::mt::Mutex> lock(Lock_);
        Running_ = false;
        StopRequested_ = false;
        DiscardPending_ = false;
        Dropping_ = 0;
        BackpressureReported_ = false;
    }

    u32 built = 0;
    bool ok = true;
    for (u32 i = 0; i < WorkerCount_; ++i) {
        ::new (ftl::Place, static_cast<void*>(&ThreadsStorage_[i]))
            ftl::mt::Thread([this, i]() noexcept { this->WorkerLoop(i); });
        ++built;
        if (!ThreadsStorage_[i].joinable()) {
            ok = false;
            break;
        }
    }
    if (!ok) {
        {
            ftl::mt::LockGuard<ftl::mt::Mutex> lock(Lock_);
            Running_ = false;
            StopRequested_ = true;
            DiscardPending_ = true;
        }
        WorkCv_.notify_all();
        for (u32 i = 0; i < built; ++i) {
            if (ThreadsStorage_[i].joinable()) {
                ThreadsStorage_[i].join();
            }
            ThreadsStorage_[i].~Thread();
        }
        {
            ftl::mt::LockGuard<ftl::mt::Mutex> lock(Lock_);
            StopRequested_ = false;
            DiscardPending_ = false;
            Dropping_ = 0;
        }
        if constexpr (kDebugDiagnostics) {
            diag::Error("SF-SCHED-24",
                        "Scheduler start failed: could not create a worker thread; started workers were rolled back.",
                        "Запуск Scheduler не удался: не удалось создать рабочий поток; запущенные потоки свёрнуты.",
                        "Reduce workerCount or check process thread limits.",
                        "Уменьши workerCount или проверь лимиты потоков процесса.");
        }
        return false;
    }

    {
        ftl::mt::LockGuard<ftl::mt::Mutex> lock(Lock_);
        Running_ = true;
    }
    ConstructedThreads_ = WorkerCount_;
    if constexpr (kDebugDiagnostics) {
        diag::Info("SF-SCHED-25",
                   "Scheduler started: Submit is non-blocking and returns false on backpressure or shutdown; Stop(true) drains cleanly.",
                   "Планировщик запущен: Submit не блокирует и возвращает false при переполнении или остановке; Stop(true) аккуратно завершает задачи.");
    }
    return true;
}

bool Scheduler::IsRunning() const noexcept {
    ftl::mt::LockGuard<ftl::mt::Mutex> lock(Lock_);
    return Running_;
}

bool Scheduler::IsCurrentThreadWorker() const noexcept {
    return gWorkerOwner == this;
}

u32 Scheduler::CurrentWorkerIndex() const noexcept {
    if (!IsCurrentThreadWorker()) {
        return kInvalidWorkerIndex;
    }
    return gWorkerIndex;
}

bool Scheduler::Stop(bool drain) noexcept {
    if (IsCurrentThreadWorker()) {
        if constexpr (kDebugDiagnostics) {
            diag::Warn("SF-SCHED-26",
                       "Scheduler::Stop called from one of its own worker tasks; refusing self-join to avoid deadlock.",
                       "Scheduler::Stop вызван из собственной рабочей задачи; самосоединение отклонено во избежание deadlock.",
                       "Call Stop from an owning/non-worker thread; do not destroy Scheduler inside a task.",
                       "Вызывай Stop из владеющего/внешнего потока; не уничтожай Scheduler внутри задачи.");
        }
        return false;
    }

    ftl::mt::LockGuard<ftl::mt::Mutex> control(ControlMutex_);
    if (ConstructedThreads_ == 0) {
        ftl::mt::LockGuard<ftl::mt::Mutex> lock(Lock_);
        Running_ = false;
        return true;
    }

    bool hadQueued = false;
    bool hadActive = false;
    {
        ftl::mt::LockGuard<ftl::mt::Mutex> lock(Lock_);
        Running_ = false;
        StopRequested_ = true;
        if (!drain) {
            DiscardPending_ = true;
            Dropping_ = 1;
        }
        hadQueued = QueueCount_ != 0;
        hadActive = Active_ != 0;
    }
    WorkCv_.notify_all();

    if constexpr (kDebugDiagnostics) {
        if (!drain && (hadQueued || hadActive)) {
            diag::Warn("SF-SCHED-27",
                       "Scheduler Stop(false): queued tasks are dropped and closures freed; active tasks finish before join.",
                       "Остановка Scheduler Stop(false): задачи в очереди отбрасываются и замыкания освобождаются; активные задачи завершаются перед join.",
                       "Use Stop(true)/Shutdown() when already submitted work must complete.",
                       "Используй Stop(true)/Shutdown(), если уже принятые задачи должны завершиться.");
        } else if (drain && (hadQueued || hadActive)) {
            diag::Info("SF-SCHED-28",
                       "Scheduler Stop(true): draining active and queued tasks before joining workers.",
                       "Остановка Scheduler Stop(true): завершение активных и очередь задач перед join рабочих потоков.");
        }
    }

    if (!drain) {
        // Workers no longer pop: discard queued entries and destroy closures
        // outside the queue lock so user destructors can run safely.
        // Потоки больше не забирают задачи: очищаем очередь и уничтожаем
        // замыкания вне блокировки, чтобы деструкторы выполнялись безопасно.
        for (;;) {
            TaskEntry entry;
            bool haveEntry = false;
            {
                ftl::mt::LockGuard<ftl::mt::Mutex> lock(Lock_);
                if (QueueCount_ != 0) {
                    entry = Entries_[Head_];
                    ++Head_;
                    if (Head_ >= Capacity_) {
                        Head_ = 0;
                    }
                    --QueueCount_;
                    ++Dropped_;
                    haveEntry = true;
                }
            }
            if (!haveEntry) {
                break;
            }
            if (entry.Destroy != nullptr) {
                entry.Destroy(entry.Context);
            }
        }
        {
            ftl::mt::LockGuard<ftl::mt::Mutex> lock(Lock_);
            Dropping_ = 0;
        }
        IdleCv_.notify_all();
    }

    for (u32 i = 0; i < ConstructedThreads_; ++i) {
        if (ThreadsStorage_[i].joinable()) {
            ThreadsStorage_[i].join();
        }
        ThreadsStorage_[i].~Thread();
    }
    ConstructedThreads_ = 0;
    {
        ftl::mt::LockGuard<ftl::mt::Mutex> lock(Lock_);
        Running_ = false;
        StopRequested_ = false;
        DiscardPending_ = false;
        Dropping_ = 0;
    }
    IdleCv_.notify_all();
    return true;
}

bool Scheduler::WaitIdle() noexcept {
    if (IsCurrentThreadWorker()) {
        if constexpr (kDebugDiagnostics) {
            diag::Warn("SF-SCHED-29",
                       "Scheduler::WaitIdle called from its own worker task; returning false to avoid self-deadlock.",
                       "Scheduler::WaitIdle вызван из собственной рабочей задачи; возвращён false во избежание self-deadlock.",
                       "Wait for idle from an owner/producer thread; inside a task submit follow-up tasks instead.",
                       "Ожидай простоя из внешнего потока; внутри задачи отправь следующие задачи вместо ожидания.");
        }
        return false;
    }
    ftl::mt::UniqueLock<ftl::mt::Mutex> lock(Lock_);
    IdleCv_.wait(lock, [this]() noexcept { return IsIdleLocked(); });
    return true;
}

bool Scheduler::WaitIdleFor(u64 timeoutNanoseconds) noexcept {
    if (IsCurrentThreadWorker()) {
        if constexpr (kDebugDiagnostics) {
            diag::Warn("SF-SCHED-30",
                       "Scheduler::WaitIdleFor called from its own worker task; returning false to avoid self-deadlock.",
                       "Scheduler::WaitIdleFor вызван из собственной рабочей задачи; возвращён false во избежание self-deadlock.",
                       "Use WaitIdleFor from an owner/producer thread only.",
                       "Используй WaitIdleFor только из внешнего потока.");
        }
        return false;
    }
    if (timeoutNanoseconds == 0) {
        ftl::mt::LockGuard<ftl::mt::Mutex> lock(Lock_);
        return IsIdleLocked();
    }
    u64 waited = 0;
    for (;;) {
        {
            ftl::mt::LockGuard<ftl::mt::Mutex> lock(Lock_);
            if (IsIdleLocked()) {
                return true;
            }
        }
        if (waited >= timeoutNanoseconds) {
            return false;
        }
        u64 step = timeoutNanoseconds - waited;
        if (step > kWaitPollSliceNs) {
            step = kWaitPollSliceNs;
        }
        ftl::mt::ThisThread::sleep_for(step);
        waited += step;
    }
}

Scheduler::Stats Scheduler::GetStats() const noexcept {
    ftl::mt::LockGuard<ftl::mt::Mutex> lock(Lock_);
    Stats stats{};
    stats.Submitted = Submitted_;
    stats.Executed = Executed_;
    stats.Rejected = Rejected_;
    stats.Dropped = Dropped_;
    stats.Active = static_cast<u64>(Active_);
    stats.QueueDepth = static_cast<u64>(QueueCount_);
    stats.QueueCapacity = Capacity_;
    stats.Workers = WorkerCount_;
    return stats;
}

bool Scheduler::Submit(Task task) noexcept {
    if (task.Function == nullptr) {
        {
            ftl::mt::LockGuard<ftl::mt::Mutex> lock(Lock_);
            ++Rejected_;
        }
        if constexpr (kDebugDiagnostics) {
            diag::Warn("SF-SCHED-31",
                       "Scheduler::Submit rejected a task with a null Function pointer.",
                       "Scheduler::Submit отклонил задачу с пустым указателем Function.",
                       "Pass a non-null TaskFn or use the callable overload.",
                       "Передай ненулевой TaskFn или используй перегрузку с callable.");
        }
        return false;
    }
    TaskEntry entry;
    entry.Function = task.Function;
    entry.Context = task.Context;
    return EnqueueEntry(entry);
}

bool Scheduler::EnqueueEntry(TaskEntry entry) noexcept {
    bool accepted = false;
    bool reportFull = false;
    {
        ftl::mt::LockGuard<ftl::mt::Mutex> lock(Lock_);
        if (!Running_) {
            ++Rejected_;
        } else if (Capacity_ == 0 || QueueCount_ >= Capacity_) {
            ++Rejected_;
            if (!BackpressureReported_) {
                BackpressureReported_ = true;
                reportFull = true;
            }
        } else {
            Entries_[Tail_] = entry;
            ++Tail_;
            if (Tail_ >= Capacity_) {
                Tail_ = 0;
            }
            ++QueueCount_;
            ++Submitted_;
            accepted = true;
        }
    }
    if (reportFull) {
        if constexpr (kDebugDiagnostics) {
            diag::Warn("SF-SCHED-32",
                       "Scheduler queue is full: Submit rejected the task immediately instead of blocking (backpressure).",
                       "Очередь планировщика заполнена: Submit сразу отклонил задачу без блокировки (backpressure).",
                       "Respect the false result, increase queueCapacity, or reduce producer pressure; see ftl::sf::diag::Explain(\"scheduler\").",
                       "Проверяй false, увеличь queueCapacity или снизь давление производителей; см. ftl::sf::diag::Explain(\"scheduler\").");
        }
    }
    if (accepted) {
        WorkCv_.notify_one();
    }
    return accepted;
}

void Scheduler::NoteAllocationFailure() noexcept {
    {
        ftl::mt::LockGuard<ftl::mt::Mutex> lock(Lock_);
        ++Rejected_;
    }
    if constexpr (kDebugDiagnostics) {
        diag::Warn("SF-SCHED-33",
                   "Scheduler closure allocation failed; task rejected without leak.",
                   "Не удалось выделить память под замыкание планировщика; задача отклонена без утечки.",
                   "Reduce concurrent submissions or memory pressure; prefer raw Task for allocation-free hot paths.",
                   "Снизь число одновременных отправок или давление на память; используй сырой Task на горячем пути без выделений.");
    }
}

void Scheduler::WorkerLoop(u32 workerIndex) noexcept {
    gWorkerOwner = this;
    gWorkerIndex = workerIndex;
    for (;;) {
        TaskEntry entry;
        bool haveTask = false;
        bool shouldExit = false;
        {
            ftl::mt::UniqueLock<ftl::mt::Mutex> lock(Lock_);
            for (;;) {
                if (DiscardPending_) {
                    shouldExit = true;
                    break;
                }
                if (QueueCount_ != 0) {
                    entry = Entries_[Head_];
                    ++Head_;
                    if (Head_ >= Capacity_) {
                        Head_ = 0;
                    }
                    --QueueCount_;
                    ++Active_;
                    haveTask = true;
                    break;
                }
                if (StopRequested_) {
                    shouldExit = true;
                    break;
                }
                WorkCv_.wait(lock);
            }
        }
        if (shouldExit) {
            break;
        }
        if (!haveTask) {
            continue;
        }

        // Invoke user code outside the queue lock; worker completion notification
        // happens after closure destruction so WaitIdle observes full cleanup.
        // Пользовательский код вызывается без блокировки очереди; уведомление
        // о завершении идёт после уничтожения замыкания.
        if (entry.Function != nullptr) {
            entry.Function(entry.Context);
        }
        if (entry.Destroy != nullptr) {
            entry.Destroy(entry.Context);
        }
        bool notifyIdle = false;
        {
            ftl::mt::LockGuard<ftl::mt::Mutex> lock(Lock_);
            --Active_;
            ++Executed_;
            if (Active_ == 0 && QueueCount_ == 0 && Dropping_ == 0) {
                notifyIdle = true;
            }
        }
        if (notifyIdle) {
            IdleCv_.notify_all();
        }
    }
    gWorkerOwner = nullptr;
    gWorkerIndex = kInvalidWorkerIndex;
}

void Scheduler::ParallelWorkerTask(void* context) noexcept {
    ParallelContext* ctx = static_cast<ParallelContext*>(context);
    for (;;) {
        const usize chunk = ctx->NextChunk.fetch_add(
            static_cast<usize>(1), ftl::mt::MemoryOrder::Relaxed);
        if (chunk >= ctx->TotalChunks) {
            return;
        }
        const usize begin = chunk * ctx->ChunkSize;
        usize end = begin + ctx->ChunkSize;
        if (end > ctx->Count || end < begin) {
            end = ctx->Count;
        }
        ctx->RunRange(ctx->Fn, begin, end);
    }
}

} // namespace ftl::sf
