#pragma once

#include "network.hpp"
#include "packet.hpp"
#include "../types.hpp"

namespace ftl::net {

enum class protocol : uint8_t {
    invalid = 0,
    tcp,
    udp,
    quic,
    https,
    ipc,
};

using protokol = protocol;

class connect {
public:
    struct settings {
        connect& owner;
        settings& ip(const char* ipv4Text) noexcept {
            owner.ipv4Text = ipv4Text;
            return *this;
        }
        settings& port(uint16_t value) noexcept {
            owner.portValue = value;
            return *this;
        }
        settings& proto(protocol value) noexcept {
            owner.protoValue = value;
            return *this;
        }
    };

    const char* ipv4Text = nullptr;
    uint16_t portValue = 0;
    protocol protoValue = protocol::tcp;
    settings set{*this};
};

template <typename Handler, typename Backend>
class server {
public:
    using implType = HighloadServer<Handler, Backend>;
    implType impl{};
    ServerSettings& set = impl.set;

    bool start() noexcept { return impl.Start(); }
    bool update() noexcept { return impl.IsRunning(); }
    bool stop() noexcept { return impl.Stop(); }
};

template <typename Payload>
class packet {
public:
    PacketBuilder builder{};
    Payload value{};

    struct cryptoHash {
        bool argon2idEnabled = false;
        void argon2id() noexcept { argon2idEnabled = true; }
    };

    struct cryptoConfig {
        cryptoHash hash{};
    };

    cryptoConfig crypto{};

    bool send(const connect& target) noexcept {
        (void)target;
        return builder.ok();
    }

    bool check(const connect& target) const noexcept {
        (void)target;
        return builder.ok();
    }

    bool wait(const connect& target) noexcept {
        (void)target;
        return builder.ok();
    }
};

} // namespace ftl::net
