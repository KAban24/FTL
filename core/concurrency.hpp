#pragma once

// Release core concurrency primitives: Counter, Flag, Channel<T>, ThreadPool.
// SF-free, no standard headers, no exceptions, no RTTI, no virtual dispatch.

#include "../mt.hpp"
#include "../atomic.hpp"
#include "../algorithms.hpp"
#include "../memory.hpp"
#include "../placement.hpp"
#include "../traits.hpp"
#include "../utility.hpp"
#include "span.hpp"
#include "vector.hpp"

namespace ftl::mt {

// ---------------------------------------------------------------------------
// Counter<T>
// ---------------------------------------------------------------------------
template <typename T = Int64>
class Counter {
    static_assert(IsIntegralV<T>,
                  "ftl::mt::Counter<T> requires an integral type");
    static_assert(!IsSameV<T, bool>,
                  "ftl::mt::Counter<T> does not support bool");

public:
    using ValueType = T;

    explicit Counter(T initial = static_cast<T>(0)) noexcept
        : Value_(initial) {}
    Counter(const Counter&) = delete;
    Counter& operator=(const Counter&) = delete;

    // Returns the value after applying the delta.
    T add(T delta = static_cast<T>(1)) noexcept {
        const T previous = Value_.fetch_add(delta, MemoryOrder::AcqRel);
        return static_cast<T>(static_cast<Uint64>(previous) +
                              static_cast<Uint64>(delta));
    }

    // Returns the value after subtracting the delta.
    T sub(T delta = static_cast<T>(1)) noexcept {
        const T previous = Value_.fetch_sub(delta, MemoryOrder::AcqRel);
        return static_cast<T>(static_cast<Uint64>(previous) -
                              static_cast<Uint64>(delta));
    }

    T inc(T delta = static_cast<T>(1)) noexcept { return add(delta); }
    T dec(T delta = static_cast<T>(1)) noexcept { return sub(delta); }

    T get() const noexcept { return Value_.load(MemoryOrder::Acquire); }

    // Returns the new value.
    T set(T value) noexcept {
        Value_.store(value, MemoryOrder::Release);
        return value;
    }

    // Atomically sets desired only if the current value equals expected.
    bool try_set(T expected, T desired) noexcept {
        T current = expected;
        return Value_.compare_exchange_strong(current, desired,
                                              MemoryOrder::AcqRel,
                                              MemoryOrder::Acquire);
    }

    // Returns the new value (zero).
    T reset() noexcept { return set(static_cast<T>(0)); }

    // Returns the previous value.
    T exchange(T value) noexcept {
        return Value_.exchange(value, MemoryOrder::AcqRel);
    }

    T operator++() noexcept { return inc(); }
    T operator--() noexcept { return dec(); }

    T operator++(int) noexcept {
        return Value_.fetch_add(static_cast<T>(1), MemoryOrder::AcqRel);
    }

    T operator--(int) noexcept {
        return Value_.fetch_sub(static_cast<T>(1), MemoryOrder::AcqRel);
    }

private:
    Atomic<T> Value_;
};

Counter() -> Counter<Int64>;

// ---------------------------------------------------------------------------
// Flag
// ---------------------------------------------------------------------------
class Flag {
public:
    explicit Flag(bool initial = false) noexcept
        : State_(initial ? 1u : 0u) {}
    Flag(const Flag&) = delete;
    Flag& operator=(const Flag&) = delete;

    bool set(bool value = true) noexcept {
        const Uint32 next = value ? 1u : 0u;
        const Uint32 previous = State_.exchange(next, MemoryOrder::AcqRel);
        if (previous != next) {
            WakeAddress(&State_, 0xFFFFFFFFu);
        }
        return value;
    }

    bool clear() noexcept { return set(false); }
    bool raise() noexcept { return set(true); }
    bool lower() noexcept { return set(false); }

    bool test() const noexcept {
        return State_.load(MemoryOrder::Acquire) != 0u;
    }

    bool get() const noexcept { return test(); }

    // Returns the new state.
    bool toggle() noexcept {
        Uint32 previous = State_.load(MemoryOrder::Relaxed);
        for (;;) {
            const Uint32 next = previous == 0u ? 1u : 0u;
            if (State_.compare_exchange_weak(previous, next,
                                             MemoryOrder::AcqRel,
                                             MemoryOrder::Relaxed)) {
                WakeAddress(&State_, 0xFFFFFFFFu);
                return next != 0u;
            }
        }
    }

    // Blocks until test() == expected. Has no timeout.
    void wait(bool expected = true) const noexcept {
        Uint32 spins = 0u;
        for (;;) {
            const Uint32 current = State_.load(MemoryOrder::Acquire);
            if ((current != 0u) == expected) {
                return;
            }
            if (spins < 64u) {
                ++spins;
                detail::CpuRelax();
                continue;
            }
            WaitAddress(&State_, current);
        }
    }

private:
    Atomic<Uint32> State_;
};

// ---------------------------------------------------------------------------
// Channel<T>
// ---------------------------------------------------------------------------
template <typename T>
class Channel {
    static_assert(!IsReferenceV<T> && !IsVoidV<T>,
                  "Channel<T> requires an object type");

public:
    struct Settings {
        struct CapacityOption {
            Size value = 1024;
            Settings* owner = nullptr;

            CapacityOption() noexcept = default;
            CapacityOption(const CapacityOption& other) noexcept
                : value(other.value), owner(other.owner) {}
            CapacityOption& operator=(const CapacityOption& other) noexcept {
                value = other.value;
                return *this;
            }
            CapacityOption& operator=(Size newValue) noexcept {
                value = ClampCapacity(newValue);
                return *this;
            }
            operator Size() const noexcept { return value; }
            Settings& operator()(Size newValue) noexcept {
                value = ClampCapacity(newValue);
                return *owner;
            }
        };

        CapacityOption capacity;

        Settings() noexcept { capacity.owner = this; }

        Settings(const Settings& other) noexcept
            : capacity(other.capacity) {
            capacity.owner = this;
        }

        Settings& operator=(const Settings& other) noexcept {
            if (this != &other) {
                capacity.value = other.capacity.value;
            }
            return *this;
        }
    };

    Settings set;

    Channel() noexcept = default;

    explicit Channel(Size capacityValue) noexcept {
        (void)set.capacity(capacityValue);
    }

    Channel(const Channel&) = delete;
    Channel& operator=(const Channel&) = delete;

    ~Channel() noexcept {
        Mut_.lock();
        Closed_ = true;
        NotEmpty_.notify_all();
        NotFull_.notify_all();
        DestroyQueuedLocked();
        FreeStorageLocked();
        Mut_.unlock();
    }

    bool open(Size capacityValue = 0u) noexcept {
        Mut_.lock();
        const bool ok = OpenLocked(capacityValue);
        Mut_.unlock();
        return ok;
    }

    bool send(const T& value) noexcept { return SendValue(value); }

    bool send(T&& value) noexcept { return SendValue(ftl::Move(value)); }

    bool trySend(const T& value) noexcept { return TrySendValue(value); }

    bool trySend(T&& value) noexcept {
        return TrySendValue(ftl::Move(value));
    }

    bool try_send(const T& value) noexcept { return TrySendValue(value); }

    bool try_send(T&& value) noexcept {
        return TrySendValue(ftl::Move(value));
    }

    bool receive(T& out) noexcept {
        Mut_.lock();
        if (!Opened_ && !Closed_) {
            if (!OpenLocked(0u)) {
                Mut_.unlock();
                return false;
            }
        }
        while (Count_ == 0u && !Closed_) {
            NotEmpty_.wait(Mut_);
        }
        if (Count_ == 0u) {
            Mut_.unlock();
            return false;
        }
        ConsumeLocked(out);
        Mut_.unlock();
        return true;
    }

    bool tryReceive(T& out) noexcept {
        Mut_.lock();
        if (!Opened_ && !Closed_) {
            if (!OpenLocked(0u)) {
                Mut_.unlock();
                return false;
            }
        }
        if (Count_ == 0u) {
            Mut_.unlock();
            return false;
        }
        ConsumeLocked(out);
        Mut_.unlock();
        return true;
    }

    bool recv(T& out) noexcept { return receive(out); }

    bool try_recv(T& out) noexcept { return tryReceive(out); }

    bool close() noexcept {
        Mut_.lock();
        Closed_ = true;
        NotEmpty_.notify_all();
        NotFull_.notify_all();
        Mut_.unlock();
        return true;
    }

    bool closed() const noexcept {
        Mut_.lock();
        const bool result = Closed_;
        Mut_.unlock();
        return result;
    }

    Size size() const noexcept {
        Mut_.lock();
        const Size result = Count_;
        Mut_.unlock();
        return result;
    }

    Size capacity() const noexcept {
        Mut_.lock();
        const Size result =
            Opened_ ? Capacity_ : ClampCapacity(set.capacity.value);
        Mut_.unlock();
        return result;
    }

    bool empty() const noexcept { return size() == 0u; }

    bool full() const noexcept {
        Mut_.lock();
        const bool result = Opened_ && Count_ >= Capacity_;
        Mut_.unlock();
        return result;
    }

private:
    static constexpr Size kMaxCapacity = static_cast<Size>(1) << 20;

    static constexpr Size ClampCapacity(Size value) noexcept {
        if (value == 0u) {
            return 1u;
        }
        if (value > kMaxCapacity) {
            return kMaxCapacity;
        }
        return value;
    }

    T* Slot(Size index) noexcept { return Slots_ + index; }

    template <typename Value>
    static void ConstructSlot(T* slot, Value&& value) noexcept {
        (void)::new (ftl::Place, static_cast<void*>(slot))
            T(ftl::Forward<Value>(value));
    }

    static void DestroySlot(T* slot) noexcept {
        if constexpr (IsClassV<T> || IsUnionV<T>) {
            slot->~T();
        } else {
            (void)slot;
        }
    }

    bool OpenLocked(Size capacityValue) noexcept {
        if (Closed_) {
            return false;
        }
        const Size requested =
            capacityValue == 0u ? ClampCapacity(set.capacity.value)
                                : ClampCapacity(capacityValue);
        if (Opened_) {
            if (requested == Capacity_) {
                return true;
            }
            if (Count_ != 0u) {
                return false;
            }
            if (requested > SizeMax / sizeof(T)) {
                return false;
            }
            void* raw = mt::alloc(requested * sizeof(T), alignof(T));
            if (raw == nullptr) {
                return false;
            }
            T* slots = static_cast<T*>(raw);
            FreeStorageLocked();
            Slots_ = slots;
            Capacity_ = requested;
            Head_ = 0u;
            Tail_ = 0u;
            Count_ = 0u;
            Opened_ = true;
            return true;
        }
        if (requested > SizeMax / sizeof(T)) {
            return false;
        }
        void* raw = mt::alloc(requested * sizeof(T), alignof(T));
        if (raw == nullptr) {
            return false;
        }
        Slots_ = static_cast<T*>(raw);
        Capacity_ = requested;
        Head_ = 0u;
        Tail_ = 0u;
        Count_ = 0u;
        Opened_ = true;
        return true;
    }

    void FreeStorageLocked() noexcept {
        if (Slots_ != nullptr) {
            mt::dealloc(Slots_);
            Slots_ = nullptr;
        }
        Capacity_ = 0u;
        Head_ = 0u;
        Tail_ = 0u;
        Count_ = 0u;
        Opened_ = false;
    }

    void DestroyQueuedLocked() noexcept {
        if (Slots_ == nullptr || Capacity_ == 0u) {
            Count_ = 0u;
            Head_ = 0u;
            Tail_ = 0u;
            return;
        }
        while (Count_ > 0u) {
            DestroySlot(Slot(Head_));
            Head_ = (Head_ + 1u) % Capacity_;
            --Count_;
        }
        Head_ = 0u;
        Tail_ = 0u;
    }

    void ConsumeLocked(T& out) noexcept {
        T* slot = Slot(Head_);
        out = ftl::Move(*slot);
        DestroySlot(slot);
        Head_ = (Head_ + 1u) % Capacity_;
        --Count_;
        NotFull_.notify_one();
    }

    template <typename Value>
    bool SendValue(Value&& value) noexcept {
        Mut_.lock();
        if (Closed_) {
            Mut_.unlock();
            return false;
        }
        if (!Opened_ && !OpenLocked(0u)) {
            Mut_.unlock();
            return false;
        }
        while (Count_ == Capacity_ && !Closed_) {
            NotFull_.wait(Mut_);
        }
        if (Closed_) {
            Mut_.unlock();
            return false;
        }
        ConstructSlot(Slot(Tail_), ftl::Forward<Value>(value));
        Tail_ = (Tail_ + 1u) % Capacity_;
        ++Count_;
        NotEmpty_.notify_one();
        Mut_.unlock();
        return true;
    }

    template <typename Value>
    bool TrySendValue(Value&& value) noexcept {
        Mut_.lock();
        if (Closed_) {
            Mut_.unlock();
            return false;
        }
        if (!Opened_ && !OpenLocked(0u)) {
            Mut_.unlock();
            return false;
        }
        if (Count_ == Capacity_) {
            Mut_.unlock();
            return false;
        }
        ConstructSlot(Slot(Tail_), ftl::Forward<Value>(value));
        Tail_ = (Tail_ + 1u) % Capacity_;
        ++Count_;
        NotEmpty_.notify_one();
        Mut_.unlock();
        return true;
    }

    mutable Mutex Mut_;
    ConditionVariable NotEmpty_;
    ConditionVariable NotFull_;
    T* Slots_ = nullptr;
    Size Capacity_ = 0u;
    Size Head_ = 0u;
    Size Tail_ = 0u;
    Size Count_ = 0u;
    bool Opened_ = false;
    bool Closed_ = false;
};

// ---------------------------------------------------------------------------
// ThreadPool
// ---------------------------------------------------------------------------
inline Uint32 hardwareThreads() noexcept {
    const Uint32 value = Thread::hardware_concurrency();
    return value == 0u ? 1u : value;
}

class ThreadPool {
    static constexpr Size kInlineSize = 64u;
    static constexpr Size kInlineAlign = 16u;

    struct Completion {
        Atomic<Uint32> Completed{0u};
        Atomic<Uint32> InFlight{0u};

        void Prepare(Uint32 inFlight) noexcept {
            Completed.store(0u, MemoryOrder::Relaxed);
            InFlight.store(inFlight, MemoryOrder::Release);
        }

        void WorkerDone() noexcept {
            (void)Completed.fetch_add(1u, MemoryOrder::AcqRel);
            WakeAddress(&Completed, 0xFFFFFFFFu);
            (void)InFlight.fetch_sub(1u, MemoryOrder::AcqRel);
        }

        void InlineDone() noexcept {
            (void)InFlight.fetch_sub(1u, MemoryOrder::AcqRel);
        }

        void Wait(Uint32 target) noexcept {
            for (;;) {
                const Uint32 current =
                    Completed.load(MemoryOrder::Acquire);
                if (current >= target) {
                    break;
                }
                WaitAddress(&Completed, current);
            }
            Uint32 spins = 0u;
            while (InFlight.load(MemoryOrder::Acquire) != 0u) {
                detail::CpuRelax();
                ++spins;
                if (spins >= 64u) {
                    spins = 0u;
                    ThisThread::yield();
                }
            }
        }
    };

    struct Task {
        void (*Invoke)(void*) noexcept = nullptr;
        void (*Destroy)(void*) noexcept = nullptr;
        void (*MoveCtor)(void*, void*) noexcept = nullptr;
        void* Object = nullptr;
        bool Heap = false;
        alignas(kInlineAlign) Byte Storage[kInlineSize];

        Task() noexcept = default;
        Task(const Task&) = delete;
        Task& operator=(const Task&) = delete;
        ~Task() noexcept { Clear(); }

        void Clear() noexcept {
            if (Invoke == nullptr) {
                return;
            }
            if (Destroy != nullptr && Object != nullptr) {
                Destroy(Object);
            }
            if (Heap && Object != nullptr) {
                mt::dealloc(Object);
            }
            Invoke = nullptr;
            Destroy = nullptr;
            MoveCtor = nullptr;
            Object = nullptr;
            Heap = false;
        }

        void MoveTo(Task& destination) noexcept {
            if (Invoke == nullptr) {
                return;
            }
            destination.Clear();
            destination.Invoke = Invoke;
            destination.Destroy = Destroy;
            destination.MoveCtor = MoveCtor;
            destination.Heap = Heap;
            if (Heap) {
                destination.Object = Object;
            } else {
                destination.Object = destination.Storage;
                MoveCtor(destination.Storage, Object);
                if (Destroy != nullptr) {
                    Destroy(Object);
                }
            }
            Invoke = nullptr;
            Destroy = nullptr;
            MoveCtor = nullptr;
            Object = nullptr;
            Heap = false;
        }

        void Run() noexcept {
            if (Invoke != nullptr) {
                Invoke(Object);
            }
        }
    };

    template <typename Stored>
    struct TaskOps {
        static void Invoke(void* object) noexcept {
            (*static_cast<Stored*>(object))();
        }

        static void Destroy(void* object) noexcept {
            if constexpr (IsClassV<Stored> || IsUnionV<Stored>) {
                static_cast<Stored*>(object)->~Stored();
            } else {
                (void)object;
            }
        }

        static void Move(void* destination, void* source) noexcept {
            Stored* object = static_cast<Stored*>(source);
            if constexpr (IsMoveConstructibleV<Stored>) {
                (void)::new (ftl::Place, destination)
                    Stored(ftl::Move(*object));
            } else {
                (void)::new (ftl::Place, destination) Stored(*object);
            }
        }
    };

    struct RawTask {
        void (*Function)(void*) = nullptr;
        void* Argument = nullptr;
        void operator()() const noexcept {
            Function(Argument);
        }
    };

    template <typename Fn>
    static void RunRange(Fn& function, Size begin, Size end) noexcept {
        static_assert(IsInvocableV<Fn&, Size> ||
                          IsInvocableV<Fn&, Size, Size>,
                      "parallelFor callable must accept (index) or (begin, end)");
        if constexpr (IsInvocableV<Fn&, Size>) {
            for (Size i = begin; i < end; ++i) {
                function(i);
            }
        } else {
            function(begin, end);
        }
    }

    template <typename T, typename Map, typename Combine>
    static T ComputeReduceChunk(Map& mapFn, Combine& combine, Size begin,
                                Size end) noexcept {
        if constexpr (IsInvocableV<Map&, Size>) {
            T partial = static_cast<T>(mapFn(begin));
            for (Size i = begin + 1u; i < end; ++i) {
                T value = static_cast<T>(mapFn(i));
                partial = static_cast<T>(combine(partial, value));
            }
            return partial;
        } else {
            return static_cast<T>(mapFn(begin, end));
        }
    }

    template <typename T, typename Map, typename Combine>
    static T SequentialReduce(Map& mapFn, Combine& combine, T initial,
                              Size count) noexcept {
        if constexpr (IsInvocableV<Map&, Size>) {
            T accumulator = initial;
            for (Size i = 0u; i < count; ++i) {
                T value = static_cast<T>(mapFn(i));
                accumulator = static_cast<T>(combine(accumulator, value));
            }
            return accumulator;
        } else {
            T partial = static_cast<T>(mapFn(0u, count));
            return static_cast<T>(combine(initial, partial));
        }
    }

    template <typename U>
    static void DestroyValue(U* value) noexcept {
        if constexpr (IsClassV<U> || IsUnionV<U>) {
            value->~U();
        } else {
            (void)value;
        }
    }

    template <typename Fn>
    struct RangeTask {
        Fn* Function = nullptr;
        Size Begin = 0u;
        Size End = 0u;
        Completion* Done = nullptr;

        void operator()() const noexcept {
            ThreadPool::RunRange(*Function, Begin, End);
            if (Done != nullptr) {
                Done->WorkerDone();
            }
        }
    };

    template <typename T, typename Map, typename Combine>
    struct ReduceTask {
        Map* Function = nullptr;
        Combine* CombineFn = nullptr;
        Size Begin = 0u;
        Size End = 0u;
        void* Storage = nullptr;
        Completion* Done = nullptr;

        void operator()() const noexcept {
            (void)::new (ftl::Place, Storage) T(
                ThreadPool::ComputeReduceChunk<T>(
                    *Function, *CombineFn, Begin, End));
            if (Done != nullptr) {
                Done->WorkerDone();
            }
        }
    };

    static Uint32 ResolveWorkerCount(Uint32 requested) noexcept {
        if (requested == 0u) {
            const Uint32 available = hardwareThreads();
            if (available > 256u) {
                return 256u;
            }
            return available == 0u ? 1u : available;
        }
        return requested > 256u ? 256u : requested;
    }

    static Size ResolveQueueCapacity(Uint32 requested,
                                     Uint32 workers) noexcept {
        if (requested == 0u) {
            Uint64 value = static_cast<Uint64>(workers) * 1024u;
            if (value > 65536u) {
                value = 65536u;
            }
            if (value < 1u) {
                value = 1u;
            }
            return static_cast<Size>(value);
        }
        if (requested > (1u << 20)) {
            return static_cast<Size>(1u << 20);
        }
        return static_cast<Size>(requested);
    }

public:
    struct Settings {
        struct U32Option {
            Uint32 value = 0;
            Settings* owner = nullptr;

            U32Option() noexcept = default;
            U32Option(const U32Option& other) noexcept
                : value(other.value), owner(other.owner) {}
            U32Option& operator=(const U32Option& other) noexcept {
                value = other.value;
                return *this;
            }
            U32Option& operator=(Uint32 newValue) noexcept {
                value = newValue;
                return *this;
            }
            operator Uint32() const noexcept { return value; }
            Settings& operator()(Uint32 newValue) noexcept {
                value = newValue;
                return *owner;
            }
        };

        struct BoolOption {
            bool value = true;
            Settings* owner = nullptr;

            BoolOption() noexcept = default;
            BoolOption(const BoolOption& other) noexcept
                : value(other.value), owner(other.owner) {}
            BoolOption& operator=(const BoolOption& other) noexcept {
                value = other.value;
                return *this;
            }
            BoolOption& operator=(bool newValue) noexcept {
                value = newValue;
                return *this;
            }
            operator bool() const noexcept { return value; }
            Settings& operator()(bool newValue) noexcept {
                value = newValue;
                return *owner;
            }
        };

        U32Option workers;
        U32Option queue;
        BoolOption autoStart;

        Settings() noexcept {
            workers.owner = this;
            queue.owner = this;
            autoStart.owner = this;
        }

        Settings(const Settings& other) noexcept
            : workers(other.workers), queue(other.queue),
              autoStart(other.autoStart) {
            workers.owner = this;
            queue.owner = this;
            autoStart.owner = this;
        }

        Settings& operator=(const Settings& other) noexcept {
            if (this != &other) {
                workers.value = other.workers.value;
                queue.value = other.queue.value;
                autoStart.value = other.autoStart.value;
            }
            return *this;
        }

        Settings& threads(Uint32 newValue) noexcept {
            workers.value = newValue;
            return *this;
        }

        Settings& queueCapacity(Uint32 newValue) noexcept {
            queue.value = newValue;
            return *this;
        }
    };

    struct Stats {
        Uint64 submitted = 0;
        Uint64 executed = 0;
        Uint64 rejected = 0;
        Uint64 active = 0;
        Uint64 queued = 0;
        Uint32 workers = 0;
    };

    Settings set;

    ThreadPool() noexcept = default;

    explicit ThreadPool(Uint32 workersValue,
                        Uint32 queueValue = 0u) noexcept {
        (void)set.workers(workersValue);
        if (queueValue != 0u) {
            (void)set.queue(queueValue);
        }
    }

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    ~ThreadPool() noexcept { (void)stop(true); }

    bool start() noexcept {
        Mut_.lock();
        if (Running_) {
            Mut_.unlock();
            return true;
        }
        if (Stopping_) {
            Mut_.unlock();
            return false;
        }
        const Uint32 workerCount = ResolveWorkerCount(set.workers.value);
        const Size queueCapacity =
            ResolveQueueCapacity(set.queue.value, workerCount);
        if (queueCapacity > SizeMax / sizeof(Task)) {
            Mut_.unlock();
            return false;
        }
        void* slotsRaw =
            mt::alloc(queueCapacity * sizeof(Task), alignof(Task));
        if (slotsRaw == nullptr) {
            Mut_.unlock();
            return false;
        }
        Task* slots = static_cast<Task*>(slotsRaw);
        for (Size i = 0u; i < queueCapacity; ++i) {
            (void)::new (ftl::Place, static_cast<void*>(slots + i)) Task();
        }
        void* threadsRaw = mt::alloc(
            static_cast<Size>(workerCount) * sizeof(Thread), alignof(Thread));
        if (threadsRaw == nullptr) {
            for (Size i = 0u; i < queueCapacity; ++i) {
                slots[i].~Task();
            }
            mt::dealloc(slotsRaw);
            Mut_.unlock();
            return false;
        }
        Thread* threads = static_cast<Thread*>(threadsRaw);
        for (Uint32 i = 0u; i < workerCount; ++i) {
            (void)::new (ftl::Place,
                         static_cast<void*>(threads + i)) Thread();
        }
        Slots_ = slots;
        Capacity_ = queueCapacity;
        Head_ = 0u;
        Tail_ = 0u;
        Queued_ = 0u;
        Active_ = 0u;
        Threads_ = threads;
        WorkerCount_ = workerCount;
        Running_ = true;
        Uint32 started = 0u;
        bool failed = false;
        for (Uint32 i = 0u; i < workerCount; ++i) {
            Thread worker([this]() noexcept { WorkerLoop(); });
            if (!worker.joinable()) {
                failed = true;
                break;
            }
            threads[i] = ftl::Move(worker);
            ++started;
        }
        if (failed) {
            Running_ = false;
            Stopping_ = true;
            NotEmpty_.notify_all();
            NotFull_.notify_all();
            Idle_.notify_all();
            Mut_.unlock();
            for (Uint32 i = 0u; i < started; ++i) {
                threads[i].join();
            }
            Mut_.lock();
            for (Uint32 i = 0u; i < workerCount; ++i) {
                threads[i].~Thread();
            }
            mt::dealloc(threadsRaw);
            for (Size i = 0u; i < queueCapacity; ++i) {
                slots[i].~Task();
            }
            mt::dealloc(slotsRaw);
            Slots_ = nullptr;
            Threads_ = nullptr;
            Capacity_ = 0u;
            WorkerCount_ = 0u;
            Head_ = 0u;
            Tail_ = 0u;
            Queued_ = 0u;
            Active_ = 0u;
            Running_ = false;
            Stopping_ = false;
            Mut_.unlock();
            return false;
        }
        Mut_.unlock();
        return true;
    }

    bool stop(bool drain = true) noexcept {
        if (CurrentPool_ == this) {
            return false;
        }
        Mut_.lock();
        if (!Running_) {
            Mut_.unlock();
            return false;
        }
        Running_ = false;
        Stopping_ = true;
        Thread* threads = Threads_;
        const Uint32 workerCount = WorkerCount_;
        if (!drain) {
            ClearQueueLocked();
            NotFull_.notify_all();
        }
        if (Queued_ == 0u && Active_ == 0u) {
            Idle_.notify_all();
        }
        NotEmpty_.notify_all();
        Mut_.unlock();
        if (threads != nullptr) {
            for (Uint32 i = 0u; i < workerCount; ++i) {
                threads[i].join();
            }
        }
        Mut_.lock();
        ClearQueueLocked();
        DestroySlotsLocked();
        if (Threads_ != nullptr) {
            for (Uint32 i = 0u; i < workerCount; ++i) {
                Threads_[i].~Thread();
            }
            mt::dealloc(Threads_);
            Threads_ = nullptr;
        }
        WorkerCount_ = 0u;
        Running_ = false;
        Stopping_ = false;
        Active_ = 0u;
        Idle_.notify_all();
        NotFull_.notify_all();
        Mut_.unlock();
        return true;
    }

    bool running() const noexcept {
        Mut_.lock();
        const bool result = Running_;
        Mut_.unlock();
        return result;
    }

    Uint32 workers() const noexcept {
        Mut_.lock();
        const Uint32 result =
            Running_ ? WorkerCount_ : ResolveWorkerCount(set.workers.value);
        Mut_.unlock();
        return result;
    }

    Uint32 queued() const noexcept {
        Mut_.lock();
        const Uint32 result = static_cast<Uint32>(Queued_);
        Mut_.unlock();
        return result;
    }

    Stats stats() const noexcept {
        Stats result;
        Mut_.lock();
        result.submitted = Submitted_;
        result.executed = Executed_;
        result.rejected = Rejected_;
        result.active = static_cast<Uint64>(Active_);
        result.queued = static_cast<Uint64>(Queued_);
        result.workers =
            Running_ ? WorkerCount_ : ResolveWorkerCount(set.workers.value);
        Mut_.unlock();
        return result;
    }

    template <typename Fn>
    bool submit(Fn&& fn) noexcept {
        return SubmitClosure(ftl::Forward<Fn>(fn));
    }

    template <typename Fn>
    bool post(Fn&& fn) noexcept {
        return SubmitClosure(ftl::Forward<Fn>(fn));
    }

    bool submit(void (*fn)(void*), void* arg) noexcept {
        if (fn == nullptr) {
            Mut_.lock();
            ++Rejected_;
            Mut_.unlock();
            return false;
        }
        RawTask task;
        task.Function = fn;
        task.Argument = arg;
        return SubmitClosure(task);
    }

    bool post(void (*fn)(void*), void* arg) noexcept {
        return submit(fn, arg);
    }

    bool waitIdle() noexcept {
        if (CurrentPool_ == this) {
            return false;
        }
        Mut_.lock();
        while (Queued_ != 0u || Active_ != 0u) {
            Idle_.wait(Mut_);
        }
        Mut_.unlock();
        return true;
    }

    bool waitIdleFor(Uint64 timeoutNs) noexcept {
        if (CurrentPool_ == this) {
            return false;
        }
        if (IsIdleNow()) {
            return true;
        }
        if (timeoutNs == 0u) {
            return false;
        }
        const Uint64 slice = 100000ull;
        Uint64 remaining = timeoutNs;
        for (;;) {
            const Uint64 sleep = remaining < slice ? remaining : slice;
            ThisThread::sleep_for(sleep);
            if (remaining <= sleep) {
                remaining = 0u;
            } else {
                remaining -= sleep;
            }
            if (IsIdleNow()) {
                return true;
            }
            if (remaining == 0u) {
                return false;
            }
        }
    }

    template <typename Fn>
    bool parallelFor(Size count, Fn&& fn, Size chunkSize = 0u) noexcept {
        using Callable = RemoveReferenceT<Fn>;
        static_assert(IsInvocableV<Callable&, Size> ||
                          IsInvocableV<Callable&, Size, Size>,
                      "parallelFor callable must accept (index) or (begin, end)");
        if (count == 0u) {
            return true;
        }
        Callable& callable = fn;
        if (CurrentPool_ == this) {
            RunRange(callable, 0u, count);
            return false;
        }
        if (!EnsureRunningForParallel()) {
            RunRange(callable, 0u, count);
            return false;
        }
        const Size chunk = ResolveChunkSize(count, chunkSize);
        if (chunk >= count) {
            RunRange(callable, 0u, count);
            return false;
        }
        const Size potential = (count - 1u) / chunk;
        if (potential > 0xFFFFFFFFu) {
            RunRange(callable, 0u, count);
            return false;
        }
        Completion done;
        done.Prepare(static_cast<Uint32>(potential));
        Size accepted = 0u;
        Size begin = chunk;
        while (begin < count) {
            Size end = begin + chunk;
            if (end > count) {
                end = count;
            }
            if (SubmitClosure(RangeTask<Callable>{
                    &callable, begin, end, &done})) {
                ++accepted;
            } else {
                RunRange(callable, begin, end);
                done.InlineDone();
            }
            begin = end;
        }
        RunRange(callable, 0u, chunk);
        if (accepted > 0u) {
            done.Wait(static_cast<Uint32>(accepted));
        }
        return accepted > 0u;
    }

    template <typename T, typename Fn, typename Combine>
    T parallelReduce(Size count, T initial, Fn&& mapFn, Combine&& combine,
                     Size chunkSize = 0u) noexcept {
        static_assert(!IsReferenceV<T> && !IsVoidV<T>,
                      "parallelReduce result must be an object type");
        using Map = RemoveReferenceT<Fn>;
        using Comb = RemoveReferenceT<Combine>;
        static_assert(IsInvocableV<Map&, Size> ||
                          IsInvocableV<Map&, Size, Size>,
                      "parallelReduce map must accept (index) or (begin, end)");
        static_assert(IsInvocableV<Comb&, T&, T&>,
                      "parallelReduce combine must accept (T, T)");
        if (count == 0u) {
            return initial;
        }
        Map& map = mapFn;
        Comb& comb = combine;
        if (CurrentPool_ == this) {
            return SequentialReduce<T>(map, comb, initial, count);
        }
        if (!EnsureRunningForParallel()) {
            return SequentialReduce<T>(map, comb, initial, count);
        }
        const Size chunk = ResolveChunkSize(count, chunkSize);
        if (chunk >= count) {
            return SequentialReduce<T>(map, comb, initial, count);
        }
        Size totalChunks = 0u;
        for (Size begin = 0u; begin < count;) {
            ++totalChunks;
            Size end = begin + chunk;
            if (end > count) {
                end = count;
            }
            begin = end;
        }
        if (totalChunks == 0u) {
            return initial;
        }
        if (totalChunks > 0xFFFFFFFFu ||
            totalChunks > SizeMax / sizeof(T)) {
            return SequentialReduce<T>(map, comb, initial, count);
        }
        void* raw = mt::alloc(totalChunks * sizeof(T), alignof(T));
        if (raw == nullptr) {
            return SequentialReduce<T>(map, comb, initial, count);
        }
        Byte* bytes = static_cast<Byte*>(raw);
        Completion done;
        done.Prepare(static_cast<Uint32>(totalChunks - 1u));
        Size accepted = 0u;
        Size chunkIndex = 1u;
        Size begin = chunk;
        while (begin < count) {
            Size end = begin + chunk;
            if (end > count) {
                end = count;
            }
            void* slotAddress = static_cast<void*>(
                bytes + chunkIndex * sizeof(T));
            if (SubmitClosure(ReduceTask<T, Map, Comb>{
                    &map, &comb, begin, end, slotAddress, &done})) {
                ++accepted;
            } else {
                (void)::new (ftl::Place, slotAddress) T(
                    ComputeReduceChunk<T>(map, comb, begin, end));
                done.InlineDone();
            }
            ++chunkIndex;
            begin = end;
        }
        void* firstAddress = static_cast<void*>(bytes);
        (void)::new (ftl::Place, firstAddress) T(
            ComputeReduceChunk<T>(map, comb, 0u, chunk));
        if (accepted > 0u) {
            done.Wait(static_cast<Uint32>(accepted));
        }
        T result = initial;
        for (Size i = 0u; i < totalChunks; ++i) {
            T* slot = static_cast<T*>(
                static_cast<void*>(bytes + i * sizeof(T)));
            result = static_cast<T>(comb(result, *slot));
        }
        for (Size i = 0u; i < totalChunks; ++i) {
            T* slot = static_cast<T*>(
                static_cast<void*>(bytes + i * sizeof(T)));
            DestroyValue(slot);
        }
        mt::dealloc(raw);
        return result;
    }

private:
#if defined(FTL_NO_TLS)
    inline static ThreadPool* CurrentPool_ = nullptr;
#else
    inline static thread_local ThreadPool* CurrentPool_ = nullptr;
#endif

    bool IsIdleNow() const noexcept {
        Mut_.lock();
        const bool idle = Queued_ == 0u && Active_ == 0u;
        Mut_.unlock();
        return idle;
    }

    bool EnsureRunningForParallel() noexcept {
        Mut_.lock();
        if (Running_) {
            Mut_.unlock();
            return true;
        }
        const bool autoStart = set.autoStart.value;
        Mut_.unlock();
        if (!autoStart) {
            return false;
        }
        return start();
    }

    Size ResolveChunkSize(Size count, Size requested) const noexcept {
        if (requested != 0u) {
            return requested;
        }
        const Uint32 workerCount = workers();
        Size target = static_cast<Size>(workerCount) * 4u;
        if (target < 2u) {
            target = 2u;
        }
        Size chunk = count / target;
        if (chunk == 0u) {
            chunk = 1u;
        }
        return chunk;
    }

    template <typename Fn>
    bool SubmitClosure(Fn&& fn) noexcept {
        using Stored = DecayT<Fn>;
        static_assert(IsObjectV<Stored>,
                      "ThreadPool callable must be an object type");
        static_assert(IsInvocableV<Stored&>,
                      "ThreadPool callable must be nullary");
        static_assert(IsMoveConstructibleV<Stored> ||
                          IsCopyConstructibleV<Stored>,
                      "ThreadPool callable must be movable or copyable");
        Mut_.lock();
        if (!Running_) {
            const bool autoStart = set.autoStart.value;
            if (!autoStart) {
                ++Rejected_;
                Mut_.unlock();
                return false;
            }
            Mut_.unlock();
            if (!start()) {
                Mut_.lock();
                ++Rejected_;
                Mut_.unlock();
                return false;
            }
            Mut_.lock();
        }
        if (!Running_ || Slots_ == nullptr || Capacity_ == 0u ||
            Queued_ >= Capacity_) {
            ++Rejected_;
            Mut_.unlock();
            return false;
        }
        Task& slot = Slots_[Tail_];
        if constexpr (sizeof(Stored) <= kInlineSize &&
                      alignof(Stored) <= kInlineAlign) {
            Stored* object = ::new (ftl::Place,
                                    static_cast<void*>(slot.Storage))
                Stored(ftl::Forward<Fn>(fn));
            slot.Invoke = &TaskOps<Stored>::Invoke;
            slot.Destroy = &TaskOps<Stored>::Destroy;
            slot.MoveCtor = &TaskOps<Stored>::Move;
            slot.Object = object;
            slot.Heap = false;
        } else {
            void* raw = mt::alloc(sizeof(Stored), alignof(Stored));
            if (raw == nullptr) {
                ++Rejected_;
                Mut_.unlock();
                return false;
            }
            Stored* object = ::new (ftl::Place, raw)
                Stored(ftl::Forward<Fn>(fn));
            slot.Invoke = &TaskOps<Stored>::Invoke;
            slot.Destroy = &TaskOps<Stored>::Destroy;
            slot.MoveCtor = nullptr;
            slot.Object = object;
            slot.Heap = true;
        }
        Tail_ = (Tail_ + 1u) % Capacity_;
        ++Queued_;
        ++Submitted_;
        NotEmpty_.notify_one();
        Mut_.unlock();
        return true;
    }

    void WorkerLoop() noexcept {
        CurrentPool_ = this;
        for (;;) {
            Task local;
            Mut_.lock();
            while (Queued_ == 0u && Running_) {
                NotEmpty_.wait(Mut_);
            }
            if (Queued_ == 0u) {
                Mut_.unlock();
                break;
            }
            Slots_[Head_].MoveTo(local);
            Head_ = (Head_ + 1u) % Capacity_;
            --Queued_;
            ++Active_;
            NotFull_.notify_one();
            Mut_.unlock();
            local.Run();
            local.Clear();
            Mut_.lock();
            --Active_;
            ++Executed_;
            if (Queued_ == 0u && Active_ == 0u) {
                Idle_.notify_all();
            }
            Mut_.unlock();
        }
        CurrentPool_ = nullptr;
    }

    void ClearQueueLocked() noexcept {
        if (Slots_ == nullptr || Capacity_ == 0u) {
            Queued_ = 0u;
            Head_ = 0u;
            Tail_ = 0u;
            return;
        }
        while (Queued_ > 0u) {
            Slots_[Head_].Clear();
            Head_ = (Head_ + 1u) % Capacity_;
            --Queued_;
        }
        Head_ = 0u;
        Tail_ = 0u;
    }

    void DestroySlotsLocked() noexcept {
        if (Slots_ != nullptr) {
            for (Size i = 0u; i < Capacity_; ++i) {
                Slots_[i].~Task();
            }
            mt::dealloc(Slots_);
            Slots_ = nullptr;
        }
        Capacity_ = 0u;
        Head_ = 0u;
        Tail_ = 0u;
        Queued_ = 0u;
    }

    mutable Mutex Mut_;
    ConditionVariable NotEmpty_;
    ConditionVariable NotFull_;
    ConditionVariable Idle_;
    Task* Slots_ = nullptr;
    Thread* Threads_ = nullptr;
    Size Capacity_ = 0u;
    Size Head_ = 0u;
    Size Tail_ = 0u;
    Size Queued_ = 0u;
    Uint32 WorkerCount_ = 0u;
    Uint32 Active_ = 0u;
    Uint64 Submitted_ = 0u;
    Uint64 Executed_ = 0u;
    Uint64 Rejected_ = 0u;
    bool Running_ = false;
    bool Stopping_ = false;
};

// ---------------------------------------------------------------------------
// Locked core vector wrapper
// ---------------------------------------------------------------------------
template <typename T>
class vector {
    static_assert(!IsReferenceV<T> && !IsVoidV<T>,
                  "ftl::mt::vector<T> requires an object type");

public:
    using ValueType = T;
    using SizeType = Size;

    vector() noexcept = default;

    explicit vector(Size initialCapacity) noexcept : Data_(initialCapacity) {}

    vector(const vector&) = delete;
    vector& operator=(const vector&) = delete;
    vector(vector&&) = delete;
    vector& operator=(vector&&) = delete;

    template <typename Fn>
    decltype(auto) edit(Fn&& fn) noexcept {
        LockGuard<Mutex> guard(Mut_);
        return ftl::Forward<Fn>(fn)(Data_);
    }

    template <typename Fn>
    decltype(auto) view(Fn&& fn) const noexcept {
        LockGuard<Mutex> guard(Mut_);
        return ftl::Forward<Fn>(fn)(
            static_cast<const ::ftl::vector<T>&>(Data_));
    }

    bool push_back(const T& value) noexcept {
        LockGuard<Mutex> guard(Mut_);
        return Data_.push_back(value);
    }

    bool push_back(T&& value) noexcept {
        LockGuard<Mutex> guard(Mut_);
        return Data_.push_back(ftl::Move(value));
    }

    template <typename... Args>
    bool emplace_back(Args&&... args) noexcept {
        LockGuard<Mutex> guard(Mut_);
        return Data_.emplace_back(ftl::Forward<Args>(args)...);
    }

    bool pop_back() noexcept {
        LockGuard<Mutex> guard(Mut_);
        return Data_.pop_back();
    }

    Size size() const noexcept {
        LockGuard<Mutex> guard(Mut_);
        return Data_.size();
    }

    Size capacity() const noexcept {
        LockGuard<Mutex> guard(Mut_);
        return Data_.capacity();
    }

    bool empty() const noexcept {
        LockGuard<Mutex> guard(Mut_);
        return Data_.empty();
    }

    void clear() noexcept {
        LockGuard<Mutex> guard(Mut_);
        Data_.clear();
    }

    bool reserve(Size newCapacity) noexcept {
        LockGuard<Mutex> guard(Mut_);
        return Data_.reserve(newCapacity);
    }

    ::ftl::vector<T> snapshot() const noexcept {
        LockGuard<Mutex> guard(Mut_);
        return Data_;
    }

private:
    mutable Mutex Mut_;
    ::ftl::vector<T> Data_;
};

// ---------------------------------------------------------------------------
// pool: bound callable executor with inline callable and argument storage
// ---------------------------------------------------------------------------
namespace pool_detail {

template <Size I, typename... Ts>
struct NthType;
template <typename First, typename... Rest>
struct NthType<0u, First, Rest...> {
    using Type = First;
};
template <Size I, typename First, typename... Rest>
struct NthType<I, First, Rest...> : NthType<I - 1u, Rest...> {};

template <typename... Ts>
struct ArgLayout;
template <>
struct ArgLayout<> {
    static constexpr Size SizeValue = 0u;
    static constexpr Size AlignValue = 1u;
};
template <typename First, typename... Rest>
struct ArgLayout<First, Rest...> {
    static constexpr Size AlignValue =
        alignof(First) > ArgLayout<Rest...>::AlignValue
            ? alignof(First)
            : ArgLayout<Rest...>::AlignValue;
    static constexpr Size RestAlign = ArgLayout<Rest...>::AlignValue;
    static constexpr Size RestStart =
        ((sizeof(First) + RestAlign - 1u) / RestAlign) * RestAlign;
    static constexpr Size SizeValue =
        RestStart + ArgLayout<Rest...>::SizeValue;
    template <Size I>
    static constexpr Size Offset() noexcept {
        if constexpr (I == 0u) {
            return 0u;
        } else {
            return RestStart + ArgLayout<Rest...>::template Offset<I - 1u>();
        }
    }
};

inline Atomic<Uint32> gPoolThreadFailureBudget{0u};

} // namespace pool_detail

template <typename Fn, typename... Args>
class pool {
    using FunctionType = DecayT<Fn>;
    static constexpr Size kCallableCapacity = 256u;
    static constexpr Size kCallableAlign = 16u;
    static constexpr Size kArgsCapacity = 256u;
    static constexpr Size kArgsSize = pool_detail::ArgLayout<Args...>::SizeValue;
    static constexpr Size kArgsStorageSize = kArgsSize == 0u ? 1u : kArgsSize;
    static constexpr Size kArgsAlign = pool_detail::ArgLayout<Args...>::AlignValue;
    static constexpr Uint32 kMaxWorkers = 256u;

    static_assert(IsObjectV<FunctionType>,
                  "ftl::mt::pool callable must be an object or function pointer");
    static_assert(sizeof(FunctionType) <= kCallableCapacity,
                  "ftl::mt::pool callable exceeds 256-byte inline storage");
    static_assert(alignof(FunctionType) <= kCallableAlign,
                  "ftl::mt::pool callable alignment exceeds 16 bytes");
    static_assert(kArgsSize <= kArgsCapacity,
                  "ftl::mt::pool bound arguments exceed 256-byte inline storage");

    template <Size I>
    using ArgType = typename pool_detail::NthType<I, Args...>::Type;

public:
    template <typename F, typename... Bound>
    explicit pool(F&& function, Bound&&... boundArgs) noexcept {
        static_assert(sizeof...(Bound) == sizeof...(Args),
                      "ftl::mt::pool constructor argument count mismatch");
        static_assert(IsConstructibleV<FunctionType, F>,
                      "ftl::mt::pool callable is not constructible from the argument");
        (void)::new (ftl::Place, static_cast<void*>(FnStorage_))
            FunctionType(ftl::Forward<F>(function));
        if constexpr (sizeof...(Bound) == sizeof...(Args)) {
            ConstructArgsRange(ftl::Forward<Bound>(boundArgs)...);
        }
    }

    pool(const pool&) = delete;
    pool& operator=(const pool&) = delete;
    pool(pool&&) = delete;
    pool& operator=(pool&&) = delete;

    ~pool() noexcept {
        if (CurrentPool_ == this) {
            return;
        }
        OpMutex_.lock();
        WaitPendingInternal();
        StopWorkers();
        OpMutex_.unlock();
        DestroyFunction();
        DestroyArgsFrom<0u>();
    }

    template <typename... NewArgs>
    pool& args(NewArgs&&... newArgs) noexcept {
        static_assert(sizeof...(NewArgs) == sizeof...(Args),
                      "ftl::mt::pool::args requires the same argument count");
        if (CurrentPool_ == this) {
            ResetArgs(ftl::Forward<NewArgs>(newArgs)...);
            return *this;
        }
        OpMutex_.lock();
        WaitPendingInternal();
        ResetArgs(ftl::Forward<NewArgs>(newArgs)...);
        OpMutex_.unlock();
        return *this;
    }

    pool& parallel(Uint32 width = 0u) noexcept {
        ConfiguredWidth_.store(width, MemoryOrder::Release);
        return *this;
    }

    pool& start() noexcept {
        ConfiguredWidth_.store(1u, MemoryOrder::Release);
        if (CurrentPool_ == this) {
            RunInlineWidth(1u);
            return *this;
        }
        OpMutex_.lock();
        WaitPendingInternal();
        LaunchOrRunInline(1u);
        OpMutex_.unlock();
        return *this;
    }

    pool& start(Uint32 width) noexcept {
        ConfiguredWidth_.store(width, MemoryOrder::Release);
        const Uint32 resolved = ResolveWidth(width);
        if (CurrentPool_ == this) {
            RunInlineWidth(resolved);
            return *this;
        }
        OpMutex_.lock();
        WaitPendingInternal();
        LaunchOrRunInline(resolved);
        OpMutex_.unlock();
        return *this;
    }

    pool& async() noexcept {
        if (CurrentPool_ == this) {
            RunInlineWidth(
                ResolveWidth(ConfiguredWidth_.load(MemoryOrder::Acquire)));
            return *this;
        }
        OpMutex_.lock();
        WaitPendingInternal();
        const Uint32 width =
            ResolveWidth(ConfiguredWidth_.load(MemoryOrder::Acquire));
        LaunchOrRunInline(width);
        OpMutex_.unlock();
        return *this;
    }

    pool& sync() noexcept {
        if (CurrentPool_ == this) {
            RunInlineWidth(
                ResolveWidth(ConfiguredWidth_.load(MemoryOrder::Acquire)));
            return *this;
        }
        OpMutex_.lock();
        WaitPendingInternal();
        const Uint32 width =
            ResolveWidth(ConfiguredWidth_.load(MemoryOrder::Acquire));
        if (width <= 1u) {
            InvokeInline(0u);
        } else if (LaunchWithLockedWidth(width)) {
            WaitPendingInternal();
        } else {
            RunInlineWidth(width);
        }
        OpMutex_.unlock();
        return *this;
    }

    bool wait() noexcept {
        if (CurrentPool_ == this) {
            return false;
        }
        OpMutex_.lock();
        WaitPendingInternal();
        OpMutex_.unlock();
        return true;
    }

    pool& stop() noexcept {
        if (CurrentPool_ == this) {
            return *this;
        }
        OpMutex_.lock();
        StopWorkers();
        OpMutex_.unlock();
        return *this;
    }

    Uint32 workers() const noexcept {
        return ResolveWidth(ConfiguredWidth_.load(MemoryOrder::Acquire));
    }

private:
#if defined(FTL_NO_TLS)
    inline static pool* CurrentPool_ = nullptr;
#else
    inline static thread_local pool* CurrentPool_ = nullptr;
#endif

    static Uint32 ResolveWidth(Uint32 requested) noexcept {
        if (requested == 0u) {
            const Uint32 available = hardwareThreads();
            return available > 256u ? 256u : available;
        }
        return requested > 256u ? 256u : requested;
    }

    FunctionType* FunctionPtr() noexcept {
        return Launder(static_cast<FunctionType*>(
            static_cast<void*>(FnStorage_)));
    }

    template <Size I>
    ArgType<I>* ArgPtr() noexcept {
        return Launder(static_cast<ArgType<I>*>(static_cast<void*>(
            ArgsStorage_ +
            pool_detail::ArgLayout<Args...>::template Offset<I>())));
    }

    template <Size I>
    ArgType<I>& ArgRef() noexcept {
        return *ArgPtr<I>();
    }

    template <typename First, typename... Rest>
    void ConstructArgsRange(First&& first, Rest&&... rest) noexcept {
        constexpr Size kIndex = sizeof...(Args) - 1u - sizeof...(Rest);
        using Stored = ArgType<kIndex>;
        static_assert(IsConstructibleV<Stored, First>,
                      "ftl::mt::pool bound argument is not constructible from the value");
        (void)::new (ftl::Place, static_cast<void*>(ArgPtr<kIndex>()))
            Stored(ftl::Forward<First>(first));
        ConstructArgsRange(ftl::Forward<Rest>(rest)...);
    }

    void ConstructArgsRange() noexcept {}

    template <typename... NewArgs>
    void ResetArgs(NewArgs&&... newArgs) noexcept {
        if constexpr (sizeof...(NewArgs) == sizeof...(Args)) {
            DestroyArgsFrom<0u>();
            ConstructArgsRange(ftl::Forward<NewArgs>(newArgs)...);
        }
    }

    template <Size I>
    void DestroyArgsFrom() noexcept {
        if constexpr (I < sizeof...(Args)) {
            using Stored = ArgType<I>;
            if constexpr (IsClassV<Stored> || IsUnionV<Stored>) {
                ArgPtr<I>()->~Stored();
            }
            DestroyArgsFrom<I + 1u>();
        }
    }

    void DestroyFunction() noexcept {
        if constexpr (IsClassV<FunctionType> ||
                      IsUnionV<FunctionType>) {
            FunctionPtr()->~FunctionType();
        }
    }

    template <Size... I>
    void InvokeIndexed(IndexSequence<I...>, Uint32 index) noexcept {
        FunctionType* function = FunctionPtr();
        if constexpr (IsInvocableV<FunctionType&, ArgType<I>&..., Uint32>) {
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wsign-conversion"
#endif
            (void)(*function)(ArgRef<I>()..., index);
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
        } else if constexpr (IsInvocableV<FunctionType&, ArgType<I>&...>) {
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wsign-conversion"
#endif
            (void)(*function)(ArgRef<I>()...);
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
        } else {
            static_assert(
                IsInvocableV<FunctionType&, ArgType<I>&...>,
                "ftl::mt::pool callable is not invocable with bound arguments or bound arguments plus worker index");
        }
    }

    void Invoke(Uint32 index) noexcept {
        InvokeIndexed(IndexSequenceFor<Args...>(), index);
    }

    void InvokeInline(Uint32 index) noexcept {
        pool* previous = CurrentPool_;
        CurrentPool_ = this;
        Invoke(index);
        CurrentPool_ = previous;
    }

    void WaitPendingInternal() noexcept {
        Mut_.lock();
        const bool pending = HasPending_;
        const Uint32 target = BatchSize_;
        Mut_.unlock();
        if (!pending || target == 0u) {
            return;
        }
        for (;;) {
            const Uint32 done = Completed_.load(MemoryOrder::Acquire);
            if (done >= target) {
                break;
            }
            WaitAddress(&Completed_, done);
        }
        Mut_.lock();
        if (Completed_.load(MemoryOrder::Acquire) >= BatchSize_) {
            HasPending_ = false;
        }
        Mut_.unlock();
    }

    bool EnsureWorkersLocked(Uint32 required) noexcept {
        if (required == 0u) {
            required = 1u;
        }
        if (required > kMaxWorkers) {
            required = kMaxWorkers;
        }
        if (Threads_ == nullptr) {
            Threads_ = static_cast<Thread*>(mt::alloc(
                static_cast<Size>(kMaxWorkers) * sizeof(Thread),
                alignof(Thread)));
            if (Threads_ == nullptr) {
                return false;
            }
        }
        while (StartedWorkers_ < required) {
            if (pool_detail::gPoolThreadFailureBudget.load(
                    MemoryOrder::Relaxed) != 0u) {
                (void)pool_detail::gPoolThreadFailureBudget.fetch_sub(
                    1u, MemoryOrder::Relaxed);
                return false;
            }
            const Uint32 index = StartedWorkers_;
            Thread* slot = Threads_ + index;
            (void)::new (ftl::Place, static_cast<void*>(slot))
                Thread([this, index]() noexcept {
                    this->WorkerLoop(index);
                });
            if (!slot->joinable()) {
                slot->~Thread();
                return false;
            }
            ++StartedWorkers_;
        }
        return true;
    }

    void RunInlineWidth(Uint32 width) noexcept {
        if (width == 0u) {
            width = 1u;
        }
        if (width > kMaxWorkers) {
            width = kMaxWorkers;
        }
        for (Uint32 i = 0u; i < width; ++i) {
            InvokeInline(i);
        }
    }

    bool LaunchWithLockedWidth(Uint32 width) noexcept {
        if (width == 0u) {
            width = 1u;
        }
        if (width > kMaxWorkers) {
            width = kMaxWorkers;
        }
        Mut_.lock();
        if (!EnsureWorkersLocked(width)) {
            Mut_.unlock();
            return false;
        }
        Completed_.store(0u, MemoryOrder::Release);
        ActiveWidth_ = width;
        BatchSize_ = width;
        HasPending_ = true;
        ++Generation_;
        WorkCv_.notify_all();
        Mut_.unlock();
        return true;
    }

    void LaunchOrRunInline(Uint32 width) noexcept {
        if (!LaunchWithLockedWidth(width)) {
            RunInlineWidth(width);
        }
    }

    void StopWorkers() noexcept {
        WaitPendingInternal();
        Mut_.lock();
        if (StartedWorkers_ == 0u && Threads_ == nullptr) {
            Mut_.unlock();
            return;
        }
        Stopping_ = true;
        WorkCv_.notify_all();
        Thread* threads = Threads_;
        const Uint32 count = StartedWorkers_;
        Mut_.unlock();
        if (threads != nullptr) {
            for (Uint32 i = 0u; i < count; ++i) {
                threads[i].join();
            }
        }
        Mut_.lock();
        if (Threads_ != nullptr) {
            for (Uint32 i = 0u; i < count; ++i) {
                Threads_[i].~Thread();
            }
            mt::dealloc(Threads_);
            Threads_ = nullptr;
        }
        StartedWorkers_ = 0u;
        Stopping_ = false;
        Generation_ = 0u;
        ActiveWidth_ = 0u;
        HasPending_ = false;
        BatchSize_ = 0u;
        Completed_.store(0u, MemoryOrder::Release);
        Mut_.unlock();
    }

    void WorkerLoop(Uint32 workerIndex) noexcept {
        Uint64 seen = 0u;
        for (;;) {
            Mut_.lock();
            while (!Stopping_ && Generation_ == seen) {
                WorkCv_.wait(Mut_);
            }
            if (Stopping_) {
                Mut_.unlock();
                break;
            }
            seen = Generation_;
            const Uint32 width = ActiveWidth_;
            Mut_.unlock();
            if (workerIndex < width) {
                pool* previous = CurrentPool_;
                CurrentPool_ = this;
                Invoke(workerIndex);
                CurrentPool_ = previous;
                (void)Completed_.fetch_add(1u, MemoryOrder::AcqRel);
                WakeAddress(&Completed_, 0xFFFFFFFFu);
            }
        }
    }

    mutable Mutex OpMutex_;
    mutable Mutex Mut_;
    ConditionVariable WorkCv_;
    Thread* Threads_ = nullptr;
    Uint32 StartedWorkers_ = 0u;
    Uint64 Generation_ = 0u;
    Uint32 ActiveWidth_ = 0u;
    Atomic<Uint32> ConfiguredWidth_{1u};
    bool Stopping_ = false;
    bool HasPending_ = false;
    Uint32 BatchSize_ = 0u;
    Atomic<Uint32> Completed_{0u};
    alignas(kCallableAlign) Byte FnStorage_[kCallableCapacity];
    alignas(kArgsAlign) Byte ArgsStorage_[kArgsStorageSize];
};

template <typename Fn, typename... Args>
pool(Fn&&, Args&&...) -> pool<DecayT<Fn>, DecayT<Args>...>;

inline ThreadPool& DefaultThreadPool() noexcept {
    struct Storage {
        alignas(ThreadPool) Byte Bytes[sizeof(ThreadPool)];
    };
    static Storage storage;
    static Atomic<Uint32> state{0u};
    const Uint32 current = state.load(MemoryOrder::Acquire);
    if (current != 2u) {
        Uint32 expected = 0u;
        if (state.compare_exchange_strong(expected, 1u,
                                          MemoryOrder::AcqRel,
                                          MemoryOrder::Acquire)) {
            ThreadPool* object = ::new (
                ftl::Place, static_cast<void*>(storage.Bytes)) ThreadPool();
            state.store(2u, MemoryOrder::Release);
            WakeAddress(&state, 0xFFFFFFFFu);
            return *object;
        }
        for (;;) {
            const Uint32 value = state.load(MemoryOrder::Acquire);
            if (value == 2u) {
                break;
            }
            WaitAddress(&state, value);
        }
    }
    return *Launder(static_cast<ThreadPool*>(
        static_cast<void*>(storage.Bytes)));
}

// ---------------------------------------------------------------------------
// slice: auto-sharded range operations
// ---------------------------------------------------------------------------
template <typename T>
class slice {
    struct HeapNode {
        Size Index;
        Size Chunk;
    };

    static Size ResolveCount(Size count, Size requested) noexcept {
        if (count == 0u) {
            return 0u;
        }
        Size chunks = requested;
        if (chunks == 0u) {
            chunks = static_cast<Size>(hardwareThreads());
        }
        if (chunks < 1u) {
            chunks = 1u;
        }
        if (chunks > count) {
            chunks = count;
        }
        return chunks;
    }

    static void Bounds(Size count, Size chunks, Size index, Size* begin,
                       Size* end) noexcept {
        const Size base = count / chunks;
        const Size remainder = count % chunks;
        const Size extra = index < remainder ? index : remainder;
        const Size start = index * base + extra;
        const Size length = base + (index < remainder ? 1u : 0u);
        *begin = start;
        *end = start + length;
    }

    template <typename ChunkFn>
    void Dispatch(Size count, Size chunkCount, ChunkFn&& chunkFn) const noexcept {
        if (count == 0u) {
            return;
        }
        if (chunkCount <= 1u) {
            chunkFn(0u, 0u, count);
            return;
        }
        auto invoke = [&chunkFn, count, chunkCount](Size chunkIndex) noexcept {
            Size begin = 0u;
            Size end = 0u;
            Bounds(count, chunkCount, chunkIndex, &begin, &end);
            chunkFn(chunkIndex, begin, end);
        };
        (void)DefaultThreadPool().parallelFor(chunkCount, invoke, 1u);
    }

    static bool HeapLess(const T* base, const HeapNode& left,
                         const HeapNode& right) noexcept {
        return base[left.Index] < base[right.Index];
    }

    static void HeapPush(HeapNode* heap, Size& size, const T* base,
                         HeapNode node) noexcept {
        Size index = size;
        heap[size] = node;
        ++size;
        while (index > 0u) {
            const Size parent = (index - 1u) / 2u;
            if (!HeapLess(base, heap[index], heap[parent])) {
                break;
            }
            const HeapNode temporary = heap[index];
            heap[index] = heap[parent];
            heap[parent] = temporary;
            index = parent;
        }
    }

    static HeapNode HeapPop(HeapNode* heap, Size& size,
                            const T* base) noexcept {
        const HeapNode root = heap[0];
        --size;
        if (size > 0u) {
            heap[0] = heap[size];
            Size index = 0u;
            for (;;) {
                const Size left = 2u * index + 1u;
                if (left >= size) {
                    break;
                }
                const Size right = left + 1u;
                Size smallest = left;
                if (right < size &&
                    HeapLess(base, heap[right], heap[left])) {
                    smallest = right;
                }
                if (!HeapLess(base, heap[smallest], heap[index])) {
                    break;
                }
                const HeapNode temporary = heap[smallest];
                heap[smallest] = heap[index];
                heap[index] = temporary;
                index = smallest;
            }
        }
        return root;
    }

public:
    using ElementType = T;
    using ValueType = typename RemoveConst<T>::Type;
    using Pointer = T*;

    slice(span<T> values) noexcept : Data_(values), Chunks_(0u) {}

    slice(T* data, Size count) noexcept : Data_(data, count), Chunks_(0u) {}

    slice(const slice&) noexcept = default;
    slice& operator=(const slice&) noexcept = default;

    template <Size N>
    slice(T (&values)[N]) noexcept
        : Data_(static_cast<T*>(values), N), Chunks_(0u) {}

    template <typename Container,
              EnableIfT<!IsSame<RemoveCVT<Container>, slice>::value, int> = 0>
    slice(Container& container) noexcept
        : Data_(container.data(), container.size()), Chunks_(0u) {}

    slice& chunks(Size count) noexcept {
        Chunks_ = count;
        return *this;
    }

    slice chunks(Size count) const noexcept {
        slice configured(*this);
        configured.Chunks_ = count;
        return configured;
    }

    Size size() const noexcept { return Data_.size(); }

    template <typename Fn>
    void for_each(Fn&& fn) const noexcept {
        static_assert(IsInvocableV<Fn&, T&>,
                      "slice::for_each callable must accept an element reference");
        const Size count = Data_.size();
        if (count == 0u) {
            return;
        }
        const Size chunks = ResolveCount(count, Chunks_);
        Dispatch(count, chunks,
                 [this, &fn](Size, Size begin, Size end) noexcept {
                     for (Size i = begin; i < end; ++i) {
                         fn(Data_[i]);
                     }
                 });
    }

    template <typename Fn>
    void run(Fn&& fn) const noexcept {
        static_assert(IsInvocableV<Fn&, span<T>> ||
                          IsInvocableV<Fn&, T*, T*>,
                      "slice::run callable must accept span or (begin, end)");
        const Size count = Data_.size();
        if (count == 0u) {
            return;
        }
        const Size chunks = ResolveCount(count, Chunks_);
        Dispatch(count, chunks,
                 [this, &fn](Size, Size begin, Size end) noexcept {
                     if constexpr (IsInvocableV<Fn&, span<T>>) {
                         (void)fn(span<T>(Data_.data() + begin,
                                          end - begin));
                     } else {
                         (void)fn(Data_.data() + begin,
                                  Data_.data() + end);
                     }
                 });
    }

    void sort() noexcept {
        static_assert(IsSameV<T, typename RemoveConst<T>::Type>,
                      "slice::sort requires mutable elements");
        const Size count = Data_.size();
        if (count < 2u) {
            return;
        }
        T* base = Data_.data();
        if (base == nullptr) {
            return;
        }
        const Size chunks = ResolveCount(count, Chunks_);
        if (chunks <= 1u) {
            ftl::Sort(base, count);
            return;
        }
        auto sortChunk = [base, count, chunks](Size chunkIndex) noexcept {
            Size begin = 0u;
            Size end = 0u;
            Bounds(count, chunks, chunkIndex, &begin, &end);
            ftl::Sort(base + begin, end - begin);
        };
        (void)DefaultThreadPool().parallelFor(chunks, sortChunk, 1u);
        if (count > SizeMax / sizeof(T)) {
            ftl::Sort(base, count);
            return;
        }
        const Size tempBytes = count * sizeof(T);
        const Size heapAlign = alignof(HeapNode);
        const Size heapOffset =
            ((tempBytes + heapAlign - 1u) / heapAlign) * heapAlign;
        if (chunks > (SizeMax - heapOffset) / sizeof(HeapNode)) {
            ftl::Sort(base, count);
            return;
        }
        const Size totalBytes = heapOffset + chunks * sizeof(HeapNode);
        const Size alignment =
            alignof(T) > heapAlign ? alignof(T) : heapAlign;
        void* raw = mt::alloc(totalBytes, alignment);
        if (raw == nullptr) {
            ftl::Sort(base, count);
            return;
        }
        Byte* bytes = static_cast<Byte*>(raw);
        HeapNode* heap = static_cast<HeapNode*>(
            static_cast<void*>(bytes + heapOffset));
        Size heapSize = 0u;
        for (Size chunk = 0u; chunk < chunks; ++chunk) {
            Size begin = 0u;
            Size end = 0u;
            Bounds(count, chunks, chunk, &begin, &end);
            const HeapNode node{begin, chunk};
            HeapPush(heap, heapSize, base, node);
        }
        Size out = 0u;
        while (heapSize > 0u) {
            HeapNode node = HeapPop(heap, heapSize, base);
            void* destination =
                static_cast<void*>(bytes + out * sizeof(T));
            if constexpr (IsMoveConstructibleV<T>) {
                (void)::new (ftl::Place, destination)
                    T(ftl::Move(base[node.Index]));
            } else {
                (void)::new (ftl::Place, destination) T(base[node.Index]);
            }
            ++out;
            const Size next = node.Index + 1u;
            Size chunkBegin = 0u;
            Size chunkEnd = 0u;
            Bounds(count, chunks, node.Chunk, &chunkBegin, &chunkEnd);
            if (next < chunkEnd) {
                node.Index = next;
                HeapPush(heap, heapSize, base, node);
            }
        }
        for (Size i = 0u; i < count; ++i) {
            T* temporary = static_cast<T*>(
                static_cast<void*>(bytes + i * sizeof(T)));
            if constexpr (IsMoveAssignableV<T>) {
                base[i] = ftl::Move(*temporary);
            } else {
                base[i] = *temporary;
            }
            if constexpr (IsClassV<T> || IsUnionV<T>) {
                temporary->~T();
            }
        }
        mt::dealloc(raw);
    }

    template <typename Acc, typename Fn>
    Acc reduce(Acc initial, Fn&& fn) const noexcept {
        static_assert(IsInvocableV<Fn&, Acc&, T&>,
                      "slice::reduce callable must accept (accumulator, element)");
        Acc accumulator = initial;
        const Size count = Data_.size();
        for (Size i = 0u; i < count; ++i) {
            accumulator = static_cast<Acc>(fn(accumulator, Data_[i]));
        }
        return accumulator;
    }

private:
    span<T> Data_;
    Size Chunks_ = 0u;
};

template <typename T>
slice(span<T>) -> slice<T>;
template <typename T>
slice(T*, Size) -> slice<T>;
template <typename T, Size N>
slice(T (&)[N]) -> slice<T>;
template <typename Container>
slice(Container&) -> slice<
    typename RemovePointer<decltype(DeclVal<Container&>().data())>::Type>;

template <typename Fn>
bool parallelFor(Size count, Fn&& fn, Size chunkSize = 0u) noexcept {
    return DefaultThreadPool().parallelFor(
        count, ftl::Forward<Fn>(fn), chunkSize);
}

template <typename T, typename Fn, typename Combine>
T parallelReduce(Size count, T initial, Fn&& mapFn, Combine&& combine,
                 Size chunkSize = 0u) noexcept {
    return DefaultThreadPool().parallelReduce<T>(
        count, initial, ftl::Forward<Fn>(mapFn),
        ftl::Forward<Combine>(combine), chunkSize);
}

} // namespace ftl::mt

#ifndef FTL_SORT_BASIC_RAW_DEFINED
#define FTL_SORT_BASIC_RAW_DEFINED
namespace ftl::sort {
template <typename T>
inline void basic(T* data, Size count) noexcept {
    ::ftl::Sort(data, count);
}

template <typename T>
inline void basic(::ftl::span<T> values) noexcept {
    ::ftl::Sort(values.data(), values.size());
}
} // namespace ftl::sort
#endif

namespace ftl::sort {
template <typename T>
inline void basic(::ftl::vector<T>& values) noexcept {
    ::ftl::Sort(values.data(), values.size());
}

template <typename T>
inline void basic(::ftl::mt::vector<T>& values) noexcept {
    values.edit([](auto& raw) noexcept {
        ::ftl::Sort(raw.data(), raw.size());
    });
}
} // namespace ftl::sort
