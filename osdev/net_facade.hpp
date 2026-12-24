#pragma once

#include "../types.hpp"
#include "../core/net_facade.hpp"
#include "net.hpp"

namespace ftl::osdev {

// Обязательный контракт драйвера сети для ядра/OSDev: без валидных указателей start() не поднимется.
struct netDriverOps {
    int32_t (*tx)(void* ctx, const void* data, usize len) = nullptr;
    int32_t (*rx)(void* ctx, void* out, usize cap) = nullptr;
    int32_t (*poll)(void* ctx, uint32_t timeoutMs) = nullptr;
    void (*close)(void* ctx) = nullptr;
};

struct netBackendBinding {
    void* driverCtx = nullptr;
    netDriverOps ops{};
    uint32_t mtu = 1500;
    uint8_t mac[6]{};

    bool isValid() const noexcept {
        return ops.tx != nullptr && ops.rx != nullptr && ops.poll != nullptr;
    }
};

// Прокси-интерфейс к фичам ftl::net через кастомный бэкенд драйвера (без прямых сисколлов юзермода).
class netFacade {
public:
    struct settings {
        netFacade& owner;

        settings& bind(const netBackendBinding& binding) noexcept {
            owner.binding = binding;
            return *this;
        }
        settings& port(uint16_t value) noexcept {
            owner.portValue = value;
            return *this;
        }
        settings& workers(uint32_t count) noexcept {
            owner.workersCount = count;
            return *this;
        }
        settings& backlog(uint32_t size) noexcept {
            owner.backlogSize = size;
            return *this;
        }
    };

    netBackendBinding binding{};
    uint16_t portValue = 8080;
    uint32_t workersCount = 1;
    uint32_t backlogSize = 64;
    bool active = false;
    settings set{*this};

    bool start() noexcept {
        if (!binding.isValid()) {
            active = false;
            return false;
        }
        active = true;
        return true;
    }

    bool update() noexcept {
        if (!active || !binding.isValid()) {
            return false;
        }
        const int32_t rc = binding.ops.poll(binding.driverCtx, 0);
        return rc >= 0;
    }

    bool stop() noexcept {
        if (binding.ops.close != nullptr) {
            binding.ops.close(binding.driverCtx);
        }
        active = false;
        return true;
    }

    template <typename Payload>
    bool sendPacket(const ftl::net::connect& target, const ftl::net::packet<Payload>& pkt) noexcept {
        if (!active || !binding.isValid()) {
            return false;
        }
        (void)target;
        const int32_t sent = binding.ops.tx(binding.driverCtx, &pkt.value, sizeof(Payload));
        return sent == static_cast<int32_t>(sizeof(Payload));
    }

    template <typename Payload>
    bool checkPacket(const ftl::net::connect& target, ftl::net::packet<Payload>& pkt) noexcept {
        if (!active || !binding.isValid()) {
            return false;
        }
        (void)target;
        return binding.ops.poll(binding.driverCtx, 0) > 0 && pkt.builder.ok();
    }

    template <typename Payload>
    bool waitPacket(const ftl::net::connect& target, ftl::net::packet<Payload>& pkt, uint32_t timeoutMs = 1000) noexcept {
        if (!active || !binding.isValid()) {
            return false;
        }
        (void)target;
        const int32_t ready = binding.ops.poll(binding.driverCtx, timeoutMs);
        if (ready <= 0) {
            return false;
        }
        const int32_t got = binding.ops.rx(binding.driverCtx, &pkt.value, sizeof(Payload));
        return got == static_cast<int32_t>(sizeof(Payload));
    }
};

} // namespace ftl::osdev
