#pragma once

#include "../types.hpp"

#ifndef FTL_OSDEV_SYSCALL_HOOK
#define FTL_OSDEV_SYSCALL_HOOK(id, a0, a1, a2) (0)
#endif

namespace ftl::osdev {

struct netEndpoint {
    uint32_t ipv4Host = 0;
    uint16_t port = 0;
    uint8_t proto = 1;
};

struct netConfig {
    uint16_t portValue = 8080;
    uint32_t workersCount = 1;
    uint32_t backlogSize = 64;
};

class netServer {
public:
    struct settings {
        netServer& owner;
        settings& port(uint16_t value) noexcept {
            owner.config.portValue = value;
            return *this;
        }
        settings& workers(uint32_t value) noexcept {
            owner.config.workersCount = value;
            return *this;
        }
        settings& backlog(uint32_t value) noexcept {
            owner.config.backlogSize = value;
            return *this;
        }
    };

    netConfig config{};
    bool running = false;
    settings set{*this};

    bool start() noexcept {
        running = (FTL_OSDEV_SYSCALL_HOOK(1, config.portValue, config.backlogSize, 0) >= 0);
        return running;
    }

    bool update() noexcept {
        return running;
    }

    bool stop() noexcept {
        running = false;
        return true;
    }
};

} // namespace ftl::osdev
