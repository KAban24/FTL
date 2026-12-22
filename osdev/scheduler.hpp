#pragma once

// Freestanding OSDev schedulers (zero heap allocations, zero virtual dispatch, zero CRT):
//   - scheduler<MaxTasks> (fixed-slot cooperative periodic/one-shot)
//   - priorityScheduler<MaxTasks, NumPriorities> (priority bitmap, states, sleep/wake,
//     quantum accounting, CPU affinity bitmask, SMP-ready)

#include "../types.hpp"
#include "math.hpp"

namespace ftl::osdev {

using taskFn = void (*)(void* context) noexcept;

template <Size MaxTasks = 32>
class scheduler {
public:
    static_assert(MaxTasks > 0, "MaxTasks must be positive");
    static constexpr Size kInvalidTask = static_cast<Size>(-1);

    constexpr scheduler() noexcept = default;

    void reset() noexcept {
        for (Size i = 0; i < MaxTasks; ++i) {
            tasks_[i] = taskSlot{};
        }
        cursor_ = 0;
        active_ = 0;
    }

    [[nodiscard]] Size add(taskFn fn, void* context = nullptr,
                           Uint64 periodTicks = 0,
                           Uint64 firstRunTick = 0) noexcept {
        if (fn == nullptr) {
            return kInvalidTask;
        }
        for (Size i = 0; i < MaxTasks; ++i) {
            if (!tasks_[i].active) {
                tasks_[i].fn = fn;
                tasks_[i].context = context;
                tasks_[i].periodTicks = periodTicks;
                tasks_[i].nextTick = firstRunTick;
                tasks_[i].active = true;
                ++active_;
                return i;
            }
        }
        return kInvalidTask;
    }

    bool remove(Size taskId) noexcept {
        if (taskId >= MaxTasks || !tasks_[taskId].active) {
            return false;
        }
        tasks_[taskId] = taskSlot{};
        if (active_ > 0) {
            --active_;
        }
        return true;
    }

    bool runNext(Uint64 nowTicks) noexcept {
        if (active_ == 0) {
            return false;
        }
        for (Size step = 0; step < MaxTasks; ++step) {
            const Size idx = (cursor_ + step) % MaxTasks;
            taskSlot& slot = tasks_[idx];
            if (!slot.active) {
                continue;
            }
            if (static_cast<Int64>(nowTicks - slot.nextTick) < 0) {
                continue;
            }
            const taskFn fn = slot.fn;
            void* ctx = slot.context;
            if (slot.periodTicks == 0) {
                slot.nextTick = nowTicks;
            } else {
                slot.nextTick = nowTicks + slot.periodTicks;
            }
            cursor_ = (idx + 1) % MaxTasks;
            fn(ctx);
            return true;
        }
        return false;
    }

    Size runReady(Uint64 nowTicks) noexcept {
        Size ran = 0;
        if (active_ == 0) {
            return 0;
        }
        for (Size i = 0; i < MaxTasks; ++i) {
            taskSlot& slot = tasks_[i];
            if (!slot.active) {
                continue;
            }
            if (static_cast<Int64>(nowTicks - slot.nextTick) < 0) {
                continue;
            }
            const taskFn fn = slot.fn;
            void* ctx = slot.context;
            slot.nextTick = slot.periodTicks == 0
                                ? nowTicks
                                : nowTicks + slot.periodTicks;
            fn(ctx);
            ++ran;
        }
        return ran;
    }

    Size activeCount() const noexcept { return active_; }
    static constexpr Size capacity() noexcept { return MaxTasks; }

private:
    struct taskSlot {
        taskFn fn = nullptr;
        void* context = nullptr;
        Uint64 periodTicks = 0;
        Uint64 nextTick = 0;
        bool active = false;
    };

    taskSlot tasks_[MaxTasks]{};
    Size cursor_ = 0;
    Size active_ = 0;
};

enum class taskState : Uint8 {
    dead = 0,
    ready = 1,
    running = 2,
    sleeping = 3,
    blocked = 4
};

// Priority-based OS task scheduler (0 = highest priority, NumPriorities-1 = lowest).
// Supports sleep/wake timers, block/unblock, CPU affinity bitmask, and time quanta.
template <Size MaxTasks = 64, Size NumPriorities = 8>
class priorityScheduler {
public:
    static_assert(MaxTasks > 0, "MaxTasks must be positive");
    static_assert(NumPriorities > 0 && NumPriorities <= 64,
                  "NumPriorities must be in [1, 64]");

    static constexpr Size kInvalidTask = static_cast<Size>(-1);
    static constexpr Uint64 kAnyCpu = ~0ULL;

    constexpr priorityScheduler() noexcept = default;

    void reset() noexcept {
        for (Size i = 0; i < MaxTasks; ++i) {
            tasks_[i] = tcb{};
        }
        for (Size p = 0; p < NumPriorities; ++p) {
            cursors_[p] = 0;
        }
        active_ = 0;
    }

    [[nodiscard]] Size spawn(taskFn fn, void* context = nullptr,
                             Uint8 priority = static_cast<Uint8>(NumPriorities / 2),
                             Uint64 quantumTicks = 10,
                             Uint64 cpuAffinity = kAnyCpu) noexcept {
        if (fn == nullptr) {
            return kInvalidTask;
        }
        if (priority >= NumPriorities) {
            priority = static_cast<Uint8>(NumPriorities - 1);
        }
        for (Size i = 0; i < MaxTasks; ++i) {
            if (tasks_[i].state == taskState::dead) {
                tcb& t = tasks_[i];
                t.fn = fn;
                t.context = context;
                t.priority = priority;
                t.state = taskState::ready;
                t.quantumTicks = quantumTicks == 0 ? 1 : quantumTicks;
                t.remainingTicks = t.quantumTicks;
                t.wakeTick = 0;
                t.cpuAffinity = cpuAffinity == 0 ? kAnyCpu : cpuAffinity;
                t.totalRuns = 0;
                ++active_;
                return i;
            }
        }
        return kInvalidTask;
    }

    bool kill(Size taskId) noexcept {
        if (taskId >= MaxTasks || tasks_[taskId].state == taskState::dead) {
            return false;
        }
        tasks_[taskId] = tcb{};
        if (active_ > 0) {
            --active_;
        }
        return true;
    }

    bool sleepUntil(Size taskId, Uint64 wakeTick) noexcept {
        if (taskId >= MaxTasks || tasks_[taskId].state == taskState::dead) {
            return false;
        }
        tasks_[taskId].state = taskState::sleeping;
        tasks_[taskId].wakeTick = wakeTick;
        return true;
    }

    bool block(Size taskId) noexcept {
        if (taskId >= MaxTasks || tasks_[taskId].state == taskState::dead) {
            return false;
        }
        tasks_[taskId].state = taskState::blocked;
        return true;
    }

    bool wake(Size taskId) noexcept {
        if (taskId >= MaxTasks) {
            return false;
        }
        tcb& t = tasks_[taskId];
        if (t.state != taskState::sleeping && t.state != taskState::blocked) {
            return false;
        }
        t.state = taskState::ready;
        t.remainingTicks = t.quantumTicks;
        return true;
    }

    bool setPriority(Size taskId, Uint8 priority) noexcept {
        if (taskId >= MaxTasks || tasks_[taskId].state == taskState::dead) {
            return false;
        }
        if (priority >= NumPriorities) {
            priority = static_cast<Uint8>(NumPriorities - 1);
        }
        tasks_[taskId].priority = priority;
        return true;
    }

    taskState stateOf(Size taskId) const noexcept {
        return taskId >= MaxTasks ? taskState::dead : tasks_[taskId].state;
    }

    Uint64 runsOf(Size taskId) const noexcept {
        return taskId >= MaxTasks ? 0 : tasks_[taskId].totalRuns;
    }

    void wakeExpired(Uint64 nowTicks) noexcept {
        for (Size i = 0; i < MaxTasks; ++i) {
            tcb& t = tasks_[i];
            if (t.state == taskState::sleeping &&
                static_cast<Int64>(nowTicks - t.wakeTick) >= 0) {
                t.state = taskState::ready;
                t.remainingTicks = t.quantumTicks;
            }
        }
    }

    // Selects next runnable task ID for cpuId using highest ready priority
    // and round-robin cursor within that priority level.
    [[nodiscard]] Size pickNext(Uint64 nowTicks, Uint32 cpuId = 0) noexcept {
        wakeExpired(nowTicks);
        const Uint64 cpuMask = cpuId < 64 ? (1ULL << cpuId) : kAnyCpu;
        Uint64 readyMask = 0;
        for (Size i = 0; i < MaxTasks; ++i) {
            const tcb& t = tasks_[i];
            if (t.state == taskState::ready && (t.cpuAffinity & cpuMask) != 0) {
                readyMask |= (1ULL << t.priority);
            }
        }
        if (readyMask == 0) {
            return kInvalidTask;
        }
        const unsigned prio = math::ctz64(readyMask);
        const Size start = cursors_[prio];
        for (Size step = 0; step < MaxTasks; ++step) {
            const Size idx = (start + step) % MaxTasks;
            tcb& t = tasks_[idx];
            if (t.state == taskState::ready && t.priority == prio &&
                (t.cpuAffinity & cpuMask) != 0) {
                cursors_[prio] = (idx + 1u) % MaxTasks;
                return idx;
            }
        }
        return kInvalidTask;
    }

    // Picks and executes one task cooperatively.
    bool dispatchNext(Uint64 nowTicks, Uint32 cpuId = 0) noexcept {
        const Size id = pickNext(nowTicks, cpuId);
        if (id == kInvalidTask) {
            return false;
        }
        tcb& t = tasks_[id];
        t.state = taskState::running;
        ++t.totalRuns;
        const taskFn fn = t.fn;
        void* ctx = t.context;
        fn(ctx);
        if (t.state == taskState::running) {
            if (t.remainingTicks > 1) {
                --t.remainingTicks;
            } else {
                t.remainingTicks = t.quantumTicks;
            }
            t.state = taskState::ready;
        }
        return true;
    }

    Size activeCount() const noexcept { return active_; }
    static constexpr Size capacity() noexcept { return MaxTasks; }

private:
    struct tcb {
        taskFn fn = nullptr;
        void* context = nullptr;
        Uint64 quantumTicks = 10;
        Uint64 remainingTicks = 10;
        Uint64 wakeTick = 0;
        Uint64 cpuAffinity = kAnyCpu;
        Uint64 totalRuns = 0;
        Uint8 priority = 0;
        taskState state = taskState::dead;
    };

    tcb tasks_[MaxTasks]{};
    Size cursors_[NumPriorities]{};
    Size active_ = 0;
};

} // namespace ftl::osdev
