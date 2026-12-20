#include "network.hpp"
#include "scheduler.hpp"
#include "parallel.hpp"
#include "clock.hpp"
#include "console.hpp"
#include "diagnostics.hpp"
#include "math/core.hpp"

#include "sys.hpp"
#include "cstr.hpp"
#include "utility.hpp"

#include <signal.h>

using namespace ftl::sf;
using namespace ftl::sf::net;
using ftl::ma::Vec2;

namespace {

constexpr u32 kMaxPlayers = 4;
constexpr u32 kOrbCount = 4;
constexpr u32 kTickRate = 60;
constexpr float kDt = 1.0f / 60.0f;
constexpr float kMoveSpeed = 6.0f;
constexpr float kArenaHalf = 10.0f;
constexpr float kOrbRadius = 0.45f;
constexpr u64 kTickNs = 1000000000ull / static_cast<u64>(kTickRate);
constexpr u16 kMsgJoin = 1;
constexpr u16 kMsgWelcome = 2;
constexpr u16 kMsgInput = 3;
constexpr u16 kMsgState = 4;
constexpr u16 kMsgUdpState = 5;

volatile sig_atomic_t gStopFlag = 0;

void HandleStopSignal(int) {
    gStopFlag = 1;
}

u64 TicksDurationNs(u32 ticks) noexcept {
    return static_cast<u64>(ticks) * kTickNs;
}

struct InputPair {
    i16 Dx;
    i16 Dy;
};

struct PlayerState {
    Vec2 Pos;
    Vec2 Vel;
    u32 Score;
    u8 Connected;
    u8 Reserved[3];
};

struct MiniGameConfig {
    u32 Players;
    u32 Ticks;
    bool Quiet;
};

struct ClientSlot {
    TcpStream Stream;
    FrameDecoder Decoder;
    bool Active;
    bool Joined;
    bool InputReady;
    bool UdpReady;
    Address UdpAddress;
    u32 PlayerId;
};

struct ServerResult {
    bool Started;
    bool Finished;
    u32 Joined;
    u32 TicksRun;
    u32 UdpSent;
    u32 FinalTick;
    u32 OrbMask;
    PlayerState Players[kMaxPlayers];
};

struct GameServer {
    TcpListener Listener;
    UdpSocket Udp;
    u16 TcpPort;
    u16 UdpPort;
    ClientSlot Slots[kMaxPlayers];
    PlayerState Players[kMaxPlayers];
    i16 InputX[kMaxPlayers];
    i16 InputY[kMaxPlayers];
    u32 OrbMask;
    u32 Tick;
    ServerResult Result;
};

struct ClientResult {
    bool Ok;
    bool Welcomed;
    bool Finished;
    u32 PlayerId;
    u32 States;
    u32 UdpPackets;
    u32 FinalTick;
    u32 RemoteUdpPort;
    PlayerState Players[kMaxPlayers];
};

struct WorldSnapshot {
    u32 Tick;
    u32 OrbMask;
    u32 Count;
    PlayerState Players[kMaxPlayers];
};

InputPair DirectionFor(u32 playerId) noexcept {
    switch (playerId % 4u) {
        case 0: return InputPair{1000, 0};
        case 1: return InputPair{0, 1000};
        case 2: return InputPair{-1000, 0};
        default: return InputPair{0, -1000};
    }
}

Vec2 OrbPosition(u32 index) noexcept {
    switch (index % 4u) {
        case 0: return Vec2{2.5f, 0.0f};
        case 1: return Vec2{0.0f, 2.5f};
        case 2: return Vec2{-2.5f, 0.0f};
        default: return Vec2{0.0f, -2.5f};
    }
}

bool SendTcpFrame(TcpStream& stream, u16 type, const u8* payload, usize length) noexcept {
    u8 frame[512];
    usize written = 0;
    if (EncodeFrame(type, 0, ByteSpan(payload, length),
                    MutableByteSpan(frame, sizeof(frame)), &written, 1024) !=
        NetError::None) {
        return false;
    }
    return stream.SendAll(frame, written, 1000).Ok();
}

bool SendUdpFrame(UdpSocket& udp, const Address& destination, u16 type,
                  const u8* payload, usize length) noexcept {
    u8 frame[256];
    usize written = 0;
    if (EncodeFrame(type, 0, ByteSpan(payload, length),
                    MutableByteSpan(frame, sizeof(frame)), &written, 512) !=
        NetError::None) {
        return false;
    }
    const SocketIoResult sent = udp.SendTo(frame, written, destination, 200);
    return sent.Error == SocketError::None && sent.Bytes == written;
}

usize EncodeWelcome(u8* payload, usize capacity, u8 playerId, u16 udpPort,
                    u32 ticks) noexcept {
    ByteWriter writer(MutableByteSpan(payload, capacity), Endian::Big);
    (void)writer.WriteU8(playerId);
    (void)writer.WriteU8(static_cast<u8>(kMaxPlayers));
    (void)writer.WriteU16(udpPort);
    (void)writer.WriteU16(static_cast<u16>(kTickRate));
    (void)writer.WriteU32(ticks);
    return writer.Written();
}

bool DecodeWelcome(ByteSpan payload, u8* playerId, u16* udpPort,
                   u32* ticks) noexcept {
    ByteReader reader(payload, Endian::Big);
    u8 maxPlayers = 0;
    u16 tickRate = 0;
    if (!reader.ReadU8(playerId) || !reader.ReadU8(&maxPlayers) ||
        !reader.ReadU16(udpPort) || !reader.ReadU16(&tickRate) ||
        !reader.ReadU32(ticks)) {
        return false;
    }
    return maxPlayers == kMaxPlayers && tickRate == kTickRate;
}

usize EncodeState(u8* payload, usize capacity, const GameServer& game) noexcept {
    ByteWriter writer(MutableByteSpan(payload, capacity), Endian::Big);
    (void)writer.WriteU32(game.Tick);
    (void)writer.WriteU32(game.OrbMask);
    (void)writer.WriteU8(static_cast<u8>(kMaxPlayers));
    for (u32 i = 0; i < kMaxPlayers; ++i) {
        const PlayerState& player = game.Players[i];
        (void)writer.WriteU8(static_cast<u8>(i));
        (void)writer.WriteU8(player.Connected);
        (void)writer.WriteU32(ftl::ma::FloatBits(player.Pos.x));
        (void)writer.WriteU32(ftl::ma::FloatBits(player.Pos.y));
        (void)writer.WriteU32(ftl::ma::FloatBits(player.Vel.x));
        (void)writer.WriteU32(ftl::ma::FloatBits(player.Vel.y));
        (void)writer.WriteU32(player.Score);
    }
    return writer.Written();
}

bool DecodeState(ByteSpan payload, WorldSnapshot* out) noexcept {
    ByteReader reader(payload, Endian::Big);
    u8 count = 0;
    if (!reader.ReadU32(&out->Tick) || !reader.ReadU32(&out->OrbMask) ||
        !reader.ReadU8(&count) || count > kMaxPlayers) {
        return false;
    }
    out->Count = count;
    for (u32 i = 0; i < count; ++i) {
        u8 id = 0;
        u8 connected = 0;
        u32 xBits = 0;
        u32 yBits = 0;
        u32 vxBits = 0;
        u32 vyBits = 0;
        u32 score = 0;
        if (!reader.ReadU8(&id) || !reader.ReadU8(&connected) ||
            !reader.ReadU32(&xBits) || !reader.ReadU32(&yBits) ||
            !reader.ReadU32(&vxBits) || !reader.ReadU32(&vyBits) ||
            !reader.ReadU32(&score)) {
            return false;
        }
        if (id >= kMaxPlayers) {
            return false;
        }
        PlayerState& player = out->Players[id];
        player.Pos.x = ftl::ma::FloatFromBits(xBits);
        player.Pos.y = ftl::ma::FloatFromBits(yBits);
        player.Vel.x = ftl::ma::FloatFromBits(vxBits);
        player.Vel.y = ftl::ma::FloatFromBits(vyBits);
        player.Score = score;
        player.Connected = connected;
        player.Reserved[0] = 0;
        player.Reserved[1] = 0;
        player.Reserved[2] = 0;
    }
    return true;
}

usize EncodeUdpState(u8* payload, usize capacity, const GameServer& game) noexcept {
    ByteWriter writer(MutableByteSpan(payload, capacity), Endian::Big);
    (void)writer.WriteU32(game.Tick);
    (void)writer.WriteU32(game.OrbMask);
    (void)writer.WriteU8(static_cast<u8>(kMaxPlayers));
    for (u32 i = 0; i < kMaxPlayers; ++i) {
        const PlayerState& player = game.Players[i];
        (void)writer.WriteU8(player.Connected);
        (void)writer.WriteU32(ftl::ma::FloatBits(player.Pos.x));
        (void)writer.WriteU32(ftl::ma::FloatBits(player.Pos.y));
        (void)writer.WriteU32(player.Score);
    }
    return writer.Written();
}

bool DecodeUdpState(ByteSpan payload, u32* tick, u32* orbMask) noexcept {
    ByteReader reader(payload, Endian::Big);
    u8 count = 0;
    if (!reader.ReadU32(tick) || !reader.ReadU32(orbMask) ||
        !reader.ReadU8(&count) || count != kMaxPlayers) {
        return false;
    }
    for (u32 i = 0; i < count; ++i) {
        u8 connected = 0;
        u32 xBits = 0;
        u32 yBits = 0;
        u32 score = 0;
        if (!reader.ReadU8(&connected) || !reader.ReadU32(&xBits) ||
            !reader.ReadU32(&yBits) || !reader.ReadU32(&score)) {
            return false;
        }
        (void)connected;
        (void)xBits;
        (void)yBits;
        (void)score;
    }
    return true;
}

void ResetServer(GameServer& game) noexcept {
    game.TcpPort = 0;
    game.UdpPort = 0;
    game.OrbMask = (1u << kOrbCount) - 1u;
    game.Tick = 0;
    for (u32 i = 0; i < kMaxPlayers; ++i) {
        game.Slots[i].Active = false;
        game.Slots[i].Joined = false;
        game.Slots[i].InputReady = false;
        game.Slots[i].UdpReady = false;
        game.Slots[i].UdpAddress = Address{};
        game.Slots[i].PlayerId = i;
        game.InputX[i] = 0;
        game.InputY[i] = 0;
        game.Players[i].Pos = Vec2{0.0f, 0.0f};
        game.Players[i].Vel = Vec2{0.0f, 0.0f};
        game.Players[i].Score = 0;
        game.Players[i].Connected = 0;
        game.Players[i].Reserved[0] = 0;
        game.Players[i].Reserved[1] = 0;
        game.Players[i].Reserved[2] = 0;
        game.Result.Players[i] = game.Players[i];
    }
    game.Result.Started = false;
    game.Result.Finished = false;
    game.Result.Joined = 0;
    game.Result.TicksRun = 0;
    game.Result.UdpSent = 0;
    game.Result.FinalTick = 0;
    game.Result.OrbMask = game.OrbMask;
}

bool InitGameServer(GameServer& game) noexcept {
    ResetServer(game);
    if (!game.Listener.OpenIpv4().Ok()) {
        return false;
    }
    if (!game.Listener.BindAndListen(Address::LoopbackIpv4(0), 16, true).Ok()) {
        return false;
    }
    Address local;
    if (!game.Listener.LocalAddress(&local).Ok()) {
        return false;
    }
    game.TcpPort = local.Port();
    if (!game.Udp.OpenIpv4().Ok()) {
        return false;
    }
    if (!game.Udp.Bind(Address::LoopbackIpv4(0), true).Ok()) {
        return false;
    }
    if (!game.Udp.LocalAddress(&local).Ok()) {
        return false;
    }
    game.UdpPort = local.Port();
    return true;
}

void StepWorld(GameServer& game, Scheduler& pool) noexcept {
    PlayerState oldPlayers[kMaxPlayers];
    PlayerState nextPlayers[kMaxPlayers];
    InputPair inputs[kMaxPlayers];
    ftl::mem::Copy(oldPlayers, game.Players, sizeof(oldPlayers));
    ftl::mem::Copy(nextPlayers, oldPlayers, sizeof(nextPlayers));
    for (u32 i = 0; i < kMaxPlayers; ++i) {
        inputs[i].Dx = game.InputX[i];
        inputs[i].Dy = game.InputY[i];
    }
    ftl::mt::ParallelOptions options;
    options.mode = ftl::mt::ExecMode::Dynamic;
    options.chunkSize = 1;
    options.minParallelCount = 1;
    options.elementBytes = static_cast<u32>(sizeof(PlayerState));
    (void)ftl::mt::ParallelFor(
        pool, static_cast<usize>(kMaxPlayers),
        [&oldPlayers, &nextPlayers, &inputs](usize index) noexcept {
            PlayerState& out = nextPlayers[index];
            const PlayerState& in = oldPlayers[index];
            if (in.Connected == 0) {
                out.Pos = in.Pos;
                out.Vel = Vec2{0.0f, 0.0f};
                return;
            }
            const float dx = static_cast<float>(inputs[index].Dx) * 0.001f;
            const float dy = static_cast<float>(inputs[index].Dy) * 0.001f;
            const Vec2 velocity{dx * kMoveSpeed, dy * kMoveSpeed};
            Vec2 position = in.Pos + velocity * kDt;
            if (position.x < -kArenaHalf) {
                position.x = -kArenaHalf;
            } else if (position.x > kArenaHalf) {
                position.x = kArenaHalf;
            }
            if (position.y < -kArenaHalf) {
                position.y = -kArenaHalf;
            } else if (position.y > kArenaHalf) {
                position.y = kArenaHalf;
            }
            out.Pos = position;
            out.Vel = velocity;
        },
        options);
    ftl::mem::Copy(game.Players, nextPlayers, sizeof(game.Players));
    const float radiusSq = kOrbRadius * kOrbRadius;
    for (u32 i = 0; i < kMaxPlayers; ++i) {
        if (game.Players[i].Connected == 0) {
            continue;
        }
        for (u32 orb = 0; orb < kOrbCount; ++orb) {
            const u32 bit = 1u << orb;
            if ((game.OrbMask & bit) == 0) {
                continue;
            }
            const Vec2 delta = game.Players[i].Pos - OrbPosition(orb);
            if (ftl::ma::LengthSq(delta) <= radiusSq) {
                game.OrbMask &= ~bit;
                game.Players[i].Score += 1u;
            }
        }
    }
}

void CloseSlot(ClientSlot& slot) noexcept {
    if (slot.Active) {
        (void)slot.Stream.Close();
    }
    slot.Active = false;
    slot.Joined = false;
    slot.InputReady = false;
    slot.UdpReady = false;
    slot.Decoder.Reset();
}

bool HandleSlotFrame(GameServer& game, ClientSlot& slot, const FrameView& frame,
                     const MiniGameConfig& config) noexcept {
    if (frame.Type == kMsgJoin) {
        if (slot.Joined) {
            return true;
        }
        ByteReader reader(frame.Payload, Endian::Big);
        u16 udpPort = 0;
        if (!reader.ReadU16(&udpPort)) {
            return false;
        }
        slot.Joined = true;
        slot.InputReady = false;
        slot.UdpReady = true;
        slot.UdpAddress = Address::LoopbackIpv4(udpPort);
        const u32 id = slot.PlayerId;
        game.InputX[id] = 0;
        game.InputY[id] = 0;
        game.Players[id].Pos = Vec2{0.0f, 0.0f};
        game.Players[id].Vel = Vec2{0.0f, 0.0f};
        game.Players[id].Score = 0;
        game.Players[id].Connected = 1;
        u8 payload[32];
        const usize len = EncodeWelcome(payload, sizeof(payload), static_cast<u8>(id),
                                        game.UdpPort, config.Ticks);
        return SendTcpFrame(slot.Stream, kMsgWelcome, payload, len);
    }
    if (frame.Type == kMsgInput) {
        ByteReader reader(frame.Payload, Endian::Big);
        u32 sequence = 0;
        i16 dx = 0;
        i16 dy = 0;
        if (!reader.ReadU32(&sequence) || !reader.ReadI16(&dx) ||
            !reader.ReadI16(&dy)) {
            return false;
        }
        (void)sequence;
        if (dx > 1000) {
            dx = 1000;
        } else if (dx < -1000) {
            dx = -1000;
        }
        if (dy > 1000) {
            dy = 1000;
        } else if (dy < -1000) {
            dy = -1000;
        }
        const u32 id = slot.PlayerId;
        game.InputX[id] = dx;
        game.InputY[id] = dy;
        slot.InputReady = true;
        return true;
    }
    return true;
}

void BroadcastState(GameServer& game, const MiniGameConfig& config) noexcept {
    u8 udpPayload[192];
    const usize udpLen = EncodeUdpState(udpPayload, sizeof(udpPayload), game);
    for (u32 i = 0; i < kMaxPlayers; ++i) {
        ClientSlot& slot = game.Slots[i];
        if (slot.Active && slot.Joined && slot.UdpReady) {
            if (SendUdpFrame(game.Udp, slot.UdpAddress, kMsgUdpState,
                             udpPayload, udpLen)) {
                ++game.Result.UdpSent;
            }
        }
    }
    u8 tcpPayload[192];
    const usize tcpLen = EncodeState(tcpPayload, sizeof(tcpPayload), game);
    for (u32 i = 0; i < kMaxPlayers; ++i) {
        ClientSlot& slot = game.Slots[i];
        if (slot.Active && slot.Joined) {
            if (!SendTcpFrame(slot.Stream, kMsgState, tcpPayload, tcpLen)) {
                CloseSlot(slot);
            }
        }
    }
    game.Result.FinalTick = game.Tick;
    game.Result.OrbMask = game.OrbMask;
    for (u32 i = 0; i < kMaxPlayers; ++i) {
        game.Result.Players[i] = game.Players[i];
    }
    if (!config.Quiet && (game.Tick % 30u == 0u || game.Tick == config.Ticks)) {
        ftl::print("tick", game.Tick, "p0", game.Players[0].Pos.x,
                   game.Players[0].Pos.y, "score0", game.Players[0].Score,
                   "score1", game.Players[1].Score,
                   "score2", game.Players[2].Score);
    }
}

void RunServer(GameServer* game, Scheduler* pool,
               const MiniGameConfig& config) noexcept {
    const u64 startNs = ftl::sf::time::NowNs();
    const u64 deadlineNs = startNs + TicksDurationNs(config.Ticks) + 10000000000ull;
    bool ticking = false;
    u64 nextTickNs = 0;
    u32 joinedCount = 0;
    while (gStopFlag == 0) {
        const u64 nowNs = ftl::sf::time::NowNs();
        if (nowNs >= deadlineNs) {
            break;
        }
        PollFd fds[kMaxPlayers + 1];
        int map[kMaxPlayers + 1];
        usize count = 0;
        fds[count].Handle = game->Listener.Native();
        fds[count].Events = PollEvent::Readable;
        fds[count].Revents = PollEvent::None;
        map[count] = -1;
        ++count;
        for (u32 i = 0; i < kMaxPlayers; ++i) {
            if (!game->Slots[i].Active) {
                continue;
            }
            fds[count].Handle = game->Slots[i].Stream.Native();
            fds[count].Events = PollEvent::Readable;
            fds[count].Revents = PollEvent::None;
            map[count] = static_cast<int>(i);
            ++count;
        }
        i32 waitMs = 2;
        if (ticking) {
            if (nowNs >= nextTickNs) {
                waitMs = 0;
            } else {
                const u64 deltaMs = (nextTickNs - nowNs) / 1000000ull;
                waitMs = deltaMs > 2ull ? 2 : static_cast<i32>(deltaMs);
            }
        }
        i32 ready = 0;
        const SocketResult polled = Poll(fds, count, waitMs, &ready);
        if (!polled.Ok()) {
            break;
        }
        if (ready > 0) {
            if (HasEvent(fds[0].Revents, PollEvent::Readable)) {
                Socket child;
                if (game->Listener.Handle().Accept(nullptr, &child).Ok()) {
                    TcpStream stream(ftl::Move(child));
                    (void)stream.SetNoDelay(true);
                    u32 freeSlot = kMaxPlayers;
                    for (u32 i = 0; i < kMaxPlayers; ++i) {
                        if (!game->Slots[i].Active) {
                            freeSlot = i;
                            break;
                        }
                    }
                    if (freeSlot == kMaxPlayers) {
                        (void)stream.Close();
                    } else {
                        ClientSlot& slot = game->Slots[freeSlot];
                        slot.Stream = ftl::Move(stream);
                        slot.Active = true;
                        slot.Joined = false;
                        slot.InputReady = false;
                        slot.UdpReady = false;
                        slot.UdpAddress = Address{};
                        slot.PlayerId = freeSlot;
                        slot.Decoder.Reset();
                    }
                }
            }
            for (usize k = 1; k < count; ++k) {
                const int index = map[k];
                if (index < 0 || index >= static_cast<int>(kMaxPlayers)) {
                    continue;
                }
                ClientSlot& slot = game->Slots[index];
                if (!slot.Active) {
                    continue;
                }
                const PollEvent events = fds[k].Revents;
                if (HasEvent(events, PollEvent::Error) ||
                    HasEvent(events, PollEvent::Invalid)) {
                    CloseSlot(slot);
                    continue;
                }
                if (HasEvent(events, PollEvent::Readable)) {
                    u8 buffer[1024];
                    const SocketIoResult received =
                        slot.Stream.Handle().Recv(buffer, sizeof(buffer));
                    if (received.Error != SocketError::None || received.Bytes == 0) {
                        CloseSlot(slot);
                        continue;
                    }
                    if (slot.Decoder.Append(buffer, received.Bytes) != NetError::None) {
                        CloseSlot(slot);
                        continue;
                    }
                    bool keep = true;
                    for (;;) {
                        FrameView frame{};
                        NetError frameError = NetError::None;
                        if (!slot.Decoder.NextFrame(&frame, &frameError)) {
                            if (frameError != NetError::NeedMoreData &&
                                frameError != NetError::None) {
                                keep = false;
                            }
                            break;
                        }
                        if (!HandleSlotFrame(*game, slot, frame, config)) {
                            keep = false;
                            break;
                        }
                    }
                    if (!keep) {
                        CloseSlot(slot);
                        continue;
                    }
                } else if (HasEvent(events, PollEvent::HangUp)) {
                    CloseSlot(slot);
                    continue;
                }
            }
        }
        joinedCount = 0;
        u32 readyInputs = 0;
        for (u32 i = 0; i < kMaxPlayers; ++i) {
            if (game->Slots[i].Active && game->Slots[i].Joined) {
                ++joinedCount;
                if (game->Slots[i].InputReady) {
                    ++readyInputs;
                }
            }
        }
        if (!ticking && joinedCount >= config.Players &&
            readyInputs >= config.Players) {
            ticking = true;
            game->Result.Started = true;
            nextTickNs = ftl::sf::time::NowNs();
        }
        if (ticking) {
            const u64 tickNow = ftl::sf::time::NowNs();
            if (tickNow >= nextTickNs && game->Tick < config.Ticks) {
                StepWorld(*game, *pool);
                ++game->Tick;
                ++game->Result.TicksRun;
                game->Result.Joined = joinedCount;
                BroadcastState(*game, config);
                nextTickNs += kTickNs;
                if (nextTickNs + kTickNs * 3ull < tickNow) {
                    nextTickNs = tickNow + kTickNs;
                }
                if (game->Tick >= config.Ticks) {
                    game->Result.Finished = true;
                    break;
                }
            }
        }
    }
    for (u32 i = 0; i < kMaxPlayers; ++i) {
        if (game->Slots[i].Active) {
            CloseSlot(game->Slots[i]);
        }
    }
}

void RunClient(const Address& serverAddress, const MiniGameConfig& config,
               ClientResult* result) noexcept {
    *result = ClientResult{};
    UdpSocket udp;
    if (!udp.OpenIpv4().Ok()) {
        return;
    }
    if (!udp.Bind(Address::LoopbackIpv4(0), true).Ok()) {
        return;
    }
    Address udpLocal;
    if (!udp.LocalAddress(&udpLocal).Ok()) {
        return;
    }
    TcpStream stream;
    if (!TcpStream::Connect(serverAddress, &stream, 1500).Ok()) {
        return;
    }
    (void)stream.SetNoDelay(true);
    u8 joinPayload[4];
    ByteWriter joinWriter(MutableByteSpan(joinPayload, sizeof(joinPayload)), Endian::Big);
    (void)joinWriter.WriteU16(udpLocal.Port());
    if (!SendTcpFrame(stream, kMsgJoin, joinPayload, joinWriter.Written())) {
        return;
    }
    FrameDecoder decoder(4096);
    const u64 startNs = ftl::sf::time::NowNs();
    const u64 deadlineNs = startNs + TicksDurationNs(config.Ticks) + 10000000000ull;
    bool welcomed = false;
    bool inputSent = false;
    u8 playerId = 0;
    u16 remoteUdpPort = 0;
    u32 expectedTicks = config.Ticks;
    WorldSnapshot snapshot{};
    u32 states = 0;
    u32 udpPackets = 0;
    bool finished = false;
    while (gStopFlag == 0 && ftl::sf::time::NowNs() < deadlineNs) {
        PollFd fds[2];
        fds[0].Handle = stream.Native();
        fds[0].Events = PollEvent::Readable;
        fds[0].Revents = PollEvent::None;
        fds[1].Handle = udp.Native();
        fds[1].Events = PollEvent::Readable;
        fds[1].Revents = PollEvent::None;
        i32 ready = 0;
        if (!Poll(fds, 2, 10, &ready).Ok()) {
            break;
        }
        if (ready == 0) {
            continue;
        }
        if (HasEvent(fds[0].Revents, PollEvent::Readable)) {
            u8 buffer[1024];
            const SocketIoResult received = stream.Handle().Recv(buffer, sizeof(buffer));
            if (received.Error != SocketError::None || received.Bytes == 0) {
                break;
            }
            if (decoder.Append(buffer, received.Bytes) != NetError::None) {
                break;
            }
            bool keep = true;
            for (;;) {
                FrameView frame{};
                NetError frameError = NetError::None;
                if (!decoder.NextFrame(&frame, &frameError)) {
                    if (frameError != NetError::NeedMoreData &&
                        frameError != NetError::None) {
                        keep = false;
                    }
                    break;
                }
                if (frame.Type == kMsgWelcome) {
                    u8 id = 0;
                    u16 remotePort = 0;
                    u32 ticks = 0;
                    if (!DecodeWelcome(frame.Payload, &id, &remotePort, &ticks) ||
                        id >= kMaxPlayers) {
                        keep = false;
                        break;
                    }
                    welcomed = true;
                    playerId = id;
                    remoteUdpPort = remotePort;
                    expectedTicks = ticks;
                    if (!inputSent) {
                        const InputPair direction = DirectionFor(playerId);
                        u8 inputPayload[16];
                        ByteWriter writer(MutableByteSpan(inputPayload, sizeof(inputPayload)),
                                          Endian::Big);
                        (void)writer.WriteU32(1);
                        (void)writer.WriteI16(direction.Dx);
                        (void)writer.WriteI16(direction.Dy);
                        if (!SendTcpFrame(stream, kMsgInput, inputPayload, writer.Written())) {
                            keep = false;
                            break;
                        }
                        inputSent = true;
                    }
                } else if (frame.Type == kMsgState) {
                    if (!DecodeState(frame.Payload, &snapshot)) {
                        keep = false;
                        break;
                    }
                    ++states;
                    if (snapshot.Tick >= expectedTicks) {
                        finished = true;
                    }
                }
            }
            if (!keep) {
                break;
            }
        }
        if (HasEvent(fds[1].Revents, PollEvent::Readable)) {
            u8 datagram[256];
            Address sender;
            const SocketIoResult received =
                udp.Handle().RecvFrom(datagram, sizeof(datagram), &sender);
            if (received.Error == SocketError::None && received.Bytes > 0) {
                FrameView frame{};
                usize consumed = 0;
                if (TryDecodeFrame(ByteSpan(datagram, received.Bytes), &frame,
                                   &consumed, 512, true) == NetError::None &&
                    frame.Type == kMsgUdpState) {
                    u32 tick = 0;
                    u32 mask = 0;
                    if (DecodeUdpState(frame.Payload, &tick, &mask)) {
                        ++udpPackets;
                    }
                }
            }
        }
        if (finished) {
            break;
        }
    }
    result->Welcomed = welcomed;
    result->Finished = finished;
    result->PlayerId = playerId;
    result->States = states;
    result->UdpPackets = udpPackets;
    result->FinalTick = snapshot.Tick;
    result->RemoteUdpPort = remoteUdpPort;
    ftl::mem::Copy(result->Players, snapshot.Players, sizeof(result->Players));
    result->Ok = welcomed && finished && states > 0 && udpPackets > 0 &&
                 snapshot.Tick >= expectedTicks;
    (void)stream.Close();
    (void)udp.Close();
}

bool Near(float left, float right, float epsilon) noexcept {
    float delta = left - right;
    if (delta < 0.0f) {
        delta = -delta;
    }
    return delta <= epsilon;
}


bool ParseUnsignedArgLocal(const char* text, u64 maxValue, u64* out) noexcept;

struct Options {
    bool Smoke;
    bool Help;
    u32 Players;
    u32 Ticks;
};

bool ParseOptions(int argc, char** argv, Options* options) noexcept {
    options->Smoke = false;
    options->Help = false;
    options->Players = 3;
    options->Ticks = 180;
    bool ticksExplicit = false;
    for (int i = 1; i < argc; ++i) {
        const char* arg = argv[i];
        if (ftl::cstr::Cmp(arg, "--smoke") == 0) {
            options->Smoke = true;
        } else if (ftl::cstr::Cmp(arg, "--help") == 0) {
            options->Help = true;
        } else if (ftl::cstr::Cmp(arg, "--players") == 0 && i + 1 < argc) {
            u64 value = 0;
            if (!ParseUnsignedArgLocal(argv[++i], 4, &value) || value < 2) {
                return false;
            }
            options->Players = static_cast<u32>(value);
        } else if (ftl::cstr::Cmp(arg, "--ticks") == 0 && i + 1 < argc) {
            u64 value = 0;
            if (!ParseUnsignedArgLocal(argv[++i], 100000, &value) || value == 0) {
                return false;
            }
            options->Ticks = static_cast<u32>(value);
            ticksExplicit = true;
        } else {
            return false;
        }
    }
    if (options->Smoke && !ticksExplicit) {
        options->Ticks = 36;
    }
    return true;
}

bool ParseUnsignedArgLocal(const char* text, u64 maxValue, u64* out) noexcept {
    if (text == nullptr || out == nullptr || *text == '\0') {
        return false;
    }
    u64 value = 0;
    for (const char* p = text; *p != '\0'; ++p) {
        if (*p < '0' || *p > '9') {
            return false;
        }
        const u64 digit = static_cast<u64>(*p - '0');
        if (value > (maxValue - digit) / 10u) {
            return false;
        }
        value = value * 10u + digit;
    }
    *out = value;
    return true;
}

void WatchdogMain(ftl::mt::Atomic<u32>* done, u64 timeoutNs) noexcept {
    const u64 step = 100000000ull;
    u64 waited = 0;
    while (waited < timeoutNs) {
        if (done->load(ftl::mt::MemoryOrder::Acquire) != 0u || gStopFlag != 0) {
            return;
        }
        ftl::mt::ThisThread::sleep_for(step);
        waited += step;
    }
    ftl::print("MiniGame timeout: aborting");
    ftl::sys::ExitProcess(3);
}

bool VerifySmoke(const MiniGameConfig& config, const GameServer& game,
                 const ClientResult* clientResults) noexcept {
    if (!game.Result.Started || !game.Result.Finished ||
        game.Result.TicksRun != config.Ticks ||
        game.Result.FinalTick != config.Ticks ||
        game.Result.UdpSent == 0) {
        return false;
    }
    u32 seenMask = 0;
    const float expectedTravel = kMoveSpeed * kDt * static_cast<float>(config.Ticks);
    for (u32 c = 0; c < config.Players; ++c) {
        const ClientResult& client = clientResults[c];
        if (!client.Ok || !client.Welcomed || !client.Finished ||
            client.States == 0 || client.UdpPackets == 0 ||
            client.FinalTick != config.Ticks ||
            client.PlayerId >= config.Players ||
            client.RemoteUdpPort != game.UdpPort) {
            return false;
        }
        const u32 id = client.PlayerId;
        if ((seenMask & (1u << id)) != 0u) {
            return false;
        }
        seenMask |= 1u << id;
        const InputPair direction = DirectionFor(id);
        float expectedX = static_cast<float>(direction.Dx) * 0.001f * expectedTravel;
        float expectedY = static_cast<float>(direction.Dy) * 0.001f * expectedTravel;
        if (expectedX > kArenaHalf) {
            expectedX = kArenaHalf;
        } else if (expectedX < -kArenaHalf) {
            expectedX = -kArenaHalf;
        }
        if (expectedY > kArenaHalf) {
            expectedY = kArenaHalf;
        } else if (expectedY < -kArenaHalf) {
            expectedY = -kArenaHalf;
        }
        if (!Near(client.Players[id].Pos.x, expectedX, 0.05f) ||
            !Near(client.Players[id].Pos.y, expectedY, 0.05f)) {
            return false;
        }
        if (config.Ticks >= 30 && client.Players[id].Score < 1) {
            return false;
        }
        for (u32 p = 0; p < kMaxPlayers; ++p) {
            if (!Near(client.Players[p].Pos.x, game.Result.Players[p].Pos.x, 0.001f) ||
                !Near(client.Players[p].Pos.y, game.Result.Players[p].Pos.y, 0.001f)) {
                return false;
            }
        }
    }
    return seenMask == ((1u << config.Players) - 1u);
}

}

int main(int argc, char** argv) {
    Options options{};
    if (!ParseOptions(argc, argv, &options)) {
        ftl::print("usage: minigame [--smoke] [--players 2..4] [--ticks n]");
        return 2;
    }
    if (options.Help) {
        ftl::print("usage: minigame [--smoke] [--players 2..4] [--ticks n]");
        return 0;
    }
    ftl::sf::diag::SetEnabled(false);
    static_cast<void>(::signal(SIGINT, HandleStopSignal));
    static_cast<void>(::signal(SIGTERM, HandleStopSignal));
#ifdef SIGPIPE
    static_cast<void>(::signal(SIGPIPE, SIG_IGN));
#endif
    gStopFlag = 0;

    MiniGameConfig config{};
    config.Players = options.Players;
    config.Ticks = options.Ticks;
    config.Quiet = options.Smoke;

    GameServer game;
    if (!InitGameServer(game)) {
        ftl::print("MiniGame failed to initialize sockets");
        return 1;
    }
    Scheduler pool(2, 1024);
    if (!pool.Start()) {
        ftl::print("MiniGame failed to start scheduler");
        return 1;
    }
    ftl::print("MiniGame server tcp", game.TcpPort, "udp", game.UdpPort,
               "players", config.Players, "ticks", config.Ticks,
               options.Smoke ? "smoke" : "live");

    Address serverAddress = Address::LoopbackIpv4(game.TcpPort);
    ClientResult clientResults[kMaxPlayers];
    for (u32 i = 0; i < kMaxPlayers; ++i) {
        clientResults[i] = ClientResult{};
    }
    ftl::mt::Atomic<u32> watchdogDone(0u);
    ftl::mt::Thread serverThread([&game, &pool, &config]() noexcept {
        RunServer(&game, &pool, config);
    });
    ftl::mt::Thread clientThreads[kMaxPlayers];
    for (u32 i = 0; i < config.Players; ++i) {
        clientThreads[i] = ftl::mt::Thread([&serverAddress, &config, &clientResults, i]() noexcept {
            RunClient(serverAddress, config, &clientResults[i]);
        });
    }
    const u64 watchdogTimeoutNs = TicksDurationNs(options.Ticks) + 15000000000ull;
    ftl::mt::Thread watchdog([&watchdogDone, watchdogTimeoutNs]() noexcept {
        WatchdogMain(&watchdogDone, watchdogTimeoutNs);
    });
    serverThread.join();
    for (u32 i = 0; i < config.Players; ++i) {
        clientThreads[i].join();
    }
    watchdogDone.store(1u, ftl::mt::MemoryOrder::Release);
    watchdog.join();
    (void)pool.Stop(true);
    (void)game.Listener.Close();
    (void)game.Udp.Close();

    if (options.Smoke) {
        const bool ok = VerifySmoke(config, game, clientResults);
        if (!ok) {
            ftl::print("MiniGame smoke FAILED", "ticks", game.Result.TicksRun,
                       "udpSent", game.Result.UdpSent);
            for (u32 i = 0; i < config.Players; ++i) {
                ftl::print("client", i, "ok", clientResults[i].Ok,
                           "states", clientResults[i].States,
                           "udp", clientResults[i].UdpPackets,
                           "tick", clientResults[i].FinalTick,
                           "player", clientResults[i].PlayerId,
                           "x", clientResults[i].Players[clientResults[i].PlayerId].Pos.x,
                           "y", clientResults[i].Players[clientResults[i].PlayerId].Pos.y);
            }
            return 1;
        }
        u32 sampled = 0;
        for (u32 i = 0; i < config.Players; ++i) {
            if (clientResults[i].PlayerId == 0) {
                sampled = i;
                break;
            }
        }
        ftl::print("MiniGame smoke OK", "players", config.Players,
                   "ticks", config.Ticks, "udpPackets",
                   clientResults[sampled].UdpPackets, "p0x",
                   clientResults[sampled].Players[0].Pos.x, "serverTick",
                   game.Result.FinalTick);
        return 0;
    }
    bool allOk = game.Result.Finished && game.Result.TicksRun == config.Ticks;
    for (u32 i = 0; i < config.Players; ++i) {
        if (!clientResults[i].Ok) {
            allOk = false;
        }
    }
    if (!allOk) {
        ftl::print("MiniGame finished with errors");
        return 1;
    }
    ftl::print("MiniGame summary", "ticks", game.Result.TicksRun,
               "udpSent", game.Result.UdpSent);
    for (u32 i = 0; i < config.Players; ++i) {
        ftl::print("player", i, "x", game.Result.Players[i].Pos.x,
                   "y", game.Result.Players[i].Pos.y,
                   "score", game.Result.Players[i].Score);
    }
    return 0;
}
