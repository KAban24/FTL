#pragma once

#include "types.hpp"

namespace ftl {

template <typename T, usize inlineSlots = 16>
struct smallVectorSlotHint {
    static constexpr usize inlineCount = inlineSlots;
};

namespace net {

enum class protokol : uint8_t {
    invalid = 0,
    tcp,
    udp,
    quic,
    https,
    ipc,
};

using protocol = protokol;

struct connectConfig {
    uint32_t ipv4Host{0};
    uint16_t port{0};
    protokol proto{protokol::tcp};
};

} // namespace net

} // namespace ftl
