#pragma once

#include "types.hpp"
#include "atomic.hpp"

namespace ftl::mt {

template <typename WorkerFn>
struct poolConfig {
    uint32_t workerCount = 4;
    uint32_t queueDepth = 256;
    WorkerFn handler{};
};

class workerPool {
public:
    struct settings {
        workerPool& owner;
        settings& workers(uint32_t count) noexcept {
            owner.workerCount = count;
            return *this;
        }
        settings& depth(uint32_t count) noexcept {
            owner.queueDepth = count;
            return *this;
        }
    };

    uint32_t workerCount = 4;
    uint32_t queueDepth = 256;
    bool active = false;
    settings set{*this};

    bool start() noexcept {
        active = (workerCount > 0);
        return active;
    }

    bool update() noexcept {
        return active;
    }

    bool stop() noexcept {
        active = false;
        return true;
    }
};

} // namespace ftl::mt
