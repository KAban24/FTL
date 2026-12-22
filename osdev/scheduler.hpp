#pragma once

// Experimental freestanding fixed-slot cooperative task scheduler.
// Zero heap allocations, zero virtual dispatch, zero CRT.

#include "../types.hpp"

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

} // namespace ftl::osdev
