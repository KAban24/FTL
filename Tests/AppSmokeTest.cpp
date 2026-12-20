#include "network.hpp"
#include "scheduler.hpp"
#include "parallel.hpp"
#include "clock.hpp"
#include "diagnostics.hpp"
#include "math/core.hpp"
#include "crypto/crypto.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace ftl::sf;
using namespace ftl::sf::net;
using ftl::ma::Vec2;

namespace {

int gChecks = 0;

#define CHECK(condition)                                                        \
    do {                                                                        \
        ++gChecks;                                                              \
        if (!(condition)) {                                                     \
            std::fprintf(stderr, "CHECK failed %s:%d: %s\n", __FILE__, __LINE__, \
                         #condition);                                           \
            std::abort();                                                       \
        }                                                                       \
    } while (false)

constexpr u32 kPlayers = 4;
constexpr u32 kOrbCount = 4;
constexpr float kDt = 1.0f / 60.0f;
constexpr float kMoveSpeed = 6.0f;
constexpr float kArenaHalf = 10.0f;
constexpr float kOrbRadius = 0.45f;
constexpr u32 kTicks = 36;

struct SimPlayer {
    Vec2 Pos;
    Vec2 Vel;
    u32 Score;
    u8 Connected;
};

struct InputPair {
    i16 Dx;
    i16 Dy;
};

Vec2 OrbPosition(u32 index) noexcept {
    switch (index % 4u) {
        case 0: return Vec2{2.5f, 0.0f};
        case 1: return Vec2{0.0f, 2.5f};
        case 2: return Vec2{-2.5f, 0.0f};
        default: return Vec2{0.0f, -2.5f};
    }
}

InputPair DirectionFor(u32 id) noexcept {
    switch (id % 4u) {
        case 0: return InputPair{1000, 0};
        case 1: return InputPair{0, 1000};
        case 2: return InputPair{-1000, 0};
        default: return InputPair{0, -1000};
    }
}

void TestFraming() noexcept {
    u8 payload[68];
    ByteWriter writer(MutableByteSpan(payload, sizeof(payload)), Endian::Big);
    CHECK(writer.WriteU32(0x12345678u));
    for (usize i = 0; i < 64; ++i) {
        payload[4 + i] = static_cast<u8>(i * 3u + 1u);
    }
    u8 frame[128];
    usize written = 0;
    CHECK(EncodeFrame(7, 1, ByteSpan(payload, sizeof(payload)),
                      MutableByteSpan(frame, sizeof(frame)), &written) ==
          NetError::None);
    CHECK(written == 16u + sizeof(payload));
    FrameView view{};
    usize consumed = 0;
    CHECK(TryDecodeFrame(ByteSpan(frame, written), &view, &consumed) ==
          NetError::None);
    CHECK(consumed == written);
    CHECK(view.Type == 7 && view.Flags == 1);
    CHECK(view.Payload.Length == sizeof(payload));
    CHECK(std::memcmp(view.Payload.Data, payload, sizeof(payload)) == 0);
    u8 corrupted[128];
    std::memcpy(corrupted, frame, written);
    corrupted[20] ^= 0x5Au;
    CHECK(TryDecodeFrame(ByteSpan(corrupted, written), &view, &consumed) ==
          NetError::ChecksumMismatch);
    CHECK(TryDecodeFrame(ByteSpan(frame, 8), &view, &consumed) ==
          NetError::NeedMoreData);
    FrameDecoder decoder(256);
    CHECK(decoder.Append(frame, 10) == NetError::None);
    FrameView partial{};
    NetError error = NetError::None;
    CHECK(!decoder.NextFrame(&partial, &error));
    CHECK(error == NetError::NeedMoreData);
    CHECK(decoder.Append(frame + 10, written - 10) == NetError::None);
    CHECK(decoder.NextFrame(&partial, &error));
    CHECK(error == NetError::None);
    CHECK(partial.Type == 7);
    CHECK(partial.Payload.Length == sizeof(payload));
    CHECK(decoder.Append(frame, written) == NetError::None);
    CHECK(decoder.NextFrame(&partial, &error));
    CHECK(partial.Type == 7);
    CHECK(!decoder.NextFrame(&partial, &error));
    CHECK(error == NetError::NeedMoreData);
}

void RunEchoServer(TcpListener* listener, u32 expectedFrames,
                   ftl::mt::Atomic<u32>* handled) noexcept {
    TcpStream stream;
    if (!listener->Accept(nullptr, &stream, 3000).Ok()) {
        return;
    }
    FrameDecoder decoder(8192);
    const u64 deadline = ftl::sf::time::NowNs() + 5000000000ull;
    while (handled->load(ftl::mt::MemoryOrder::Relaxed) < expectedFrames &&
           ftl::sf::time::NowNs() < deadline) {
        u8 buffer[512];
        const SocketIoResult received = stream.RecvSome(buffer, sizeof(buffer), 50);
        if (received.Error == SocketError::Timeout ||
            received.Error == SocketError::WouldBlock) {
            continue;
        }
        if (received.Error != SocketError::None || received.Bytes == 0) {
            break;
        }
        if (decoder.Append(buffer, received.Bytes) != NetError::None) {
            break;
        }
        bool keep = true;
        for (;;) {
            FrameView request{};
            NetError frameError = NetError::None;
            if (!decoder.NextFrame(&request, &frameError)) {
                if (frameError != NetError::NeedMoreData &&
                    frameError != NetError::None) {
                    keep = false;
                }
                break;
            }
            u8 reply[256];
            usize replyLen = 0;
            if (EncodeFrame(2, 0, request.Payload,
                            MutableByteSpan(reply, sizeof(reply)), &replyLen,
                            256) != NetError::None) {
                keep = false;
                break;
            }
            if (!stream.SendAll(reply, replyLen, 1000).Ok()) {
                keep = false;
                break;
            }
            handled->fetch_add(1u, ftl::mt::MemoryOrder::Relaxed);
        }
        if (!keep) {
            break;
        }
    }
    (void)stream.Close();
}

void TestLoopbackEcho() noexcept {
    TcpListener listener;
    CHECK(listener.OpenIpv4().Ok());
    CHECK(listener.BindAndListen(Address::LoopbackIpv4(0), 8, true).Ok());
    Address local;
    CHECK(listener.LocalAddress(&local).Ok());
    CHECK(local.Port() != 0);

    constexpr u32 kFrames = 96;
    ftl::mt::Atomic<u32> handled(0u);
    ftl::mt::Thread serverThread([&listener, &handled]() noexcept {
        RunEchoServer(&listener, kFrames, &handled);
    });

    TcpStream client;
    CHECK(TcpStream::Connect(local, &client, 2000).Ok());
    (void)client.SetNoDelay(true);
    u8 sendBuffer[16384];
    usize offset = 0;
    for (u32 seq = 0; seq < kFrames; ++seq) {
        u8 payload[68];
        ByteWriter writer(MutableByteSpan(payload, sizeof(payload)), Endian::Big);
        CHECK(writer.WriteU32(seq));
        for (usize i = 0; i < 64; ++i) {
            payload[4 + i] = static_cast<u8>((seq * 29u + static_cast<u32>(i)) & 0xFFu);
        }
        usize written = 0;
        CHECK(EncodeFrame(1, 0, ByteSpan(payload, sizeof(payload)),
                          MutableByteSpan(sendBuffer + offset,
                                          sizeof(sendBuffer) - offset),
                          &written, 256) == NetError::None);
        offset += written;
    }
    CHECK(client.SendAll(sendBuffer, offset, 2000).Ok());
    u8 receiveBuffer[16384];
    CHECK(client.RecvExact(receiveBuffer, offset, 3000).Ok());
    usize consumedTotal = 0;
    for (u32 seq = 0; seq < kFrames; ++seq) {
        FrameView reply{};
        usize consumed = 0;
        CHECK(TryDecodeFrame(ByteSpan(receiveBuffer + consumedTotal,
                                      offset - consumedTotal),
                             &reply, &consumed, 256, true) == NetError::None);
        CHECK(reply.Type == 2);
        CHECK(reply.Payload.Length == 68);
        ByteReader reader(reply.Payload, Endian::Big);
        u32 decodedSeq = 0;
        CHECK(reader.ReadU32(&decodedSeq));
        CHECK(decodedSeq == seq);
        for (usize i = 0; i < 64; ++i) {
            const u8 expected =
                static_cast<u8>((seq * 29u + static_cast<u32>(i)) & 0xFFu);
            CHECK(reply.Payload.Data[4 + i] == expected);
        }
        consumedTotal += consumed;
    }
    CHECK(consumedTotal == offset);
    serverThread.join();
    CHECK(handled.load(ftl::mt::MemoryOrder::Relaxed) == kFrames);
    (void)client.Close();
    (void)listener.Close();
}

void Simulate(Scheduler& pool, SimPlayer out[kPlayers], u32* orbMask) noexcept {
    for (u32 i = 0; i < kPlayers; ++i) {
        out[i].Pos = Vec2{0.0f, 0.0f};
        out[i].Vel = Vec2{0.0f, 0.0f};
        out[i].Score = 0;
        out[i].Connected = 1;
    }
    *orbMask = (1u << kOrbCount) - 1u;
    ftl::mt::ParallelOptions options;
    options.mode = ftl::mt::ExecMode::Dynamic;
    options.chunkSize = 1;
    options.minParallelCount = 1;
    options.elementBytes = static_cast<u32>(sizeof(SimPlayer));
    for (u32 tick = 0; tick < kTicks; ++tick) {
        SimPlayer oldPlayers[kPlayers];
        SimPlayer nextPlayers[kPlayers];
        InputPair inputs[kPlayers];
        std::memcpy(oldPlayers, out, sizeof(oldPlayers));
        std::memcpy(nextPlayers, oldPlayers, sizeof(nextPlayers));
        for (u32 i = 0; i < kPlayers; ++i) {
            inputs[i] = DirectionFor(i);
        }
        const ftl::mt::Status status = ftl::mt::ParallelFor(
            pool, static_cast<usize>(kPlayers),
            [&oldPlayers, &nextPlayers, &inputs](usize index) noexcept {
                const float dx = static_cast<float>(inputs[index].Dx) * 0.001f;
                const float dy = static_cast<float>(inputs[index].Dy) * 0.001f;
                const Vec2 velocity{dx * kMoveSpeed, dy * kMoveSpeed};
                Vec2 position = oldPlayers[index].Pos + velocity * kDt;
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
                nextPlayers[index].Pos = position;
                nextPlayers[index].Vel = velocity;
            },
            options);
        CHECK(status == ftl::mt::Status::Ok);
        std::memcpy(out, nextPlayers, sizeof(nextPlayers));
        const float radiusSq = kOrbRadius * kOrbRadius;
        for (u32 i = 0; i < kPlayers; ++i) {
            for (u32 orb = 0; orb < kOrbCount; ++orb) {
                const u32 bit = 1u << orb;
                if ((*orbMask & bit) == 0) {
                    continue;
                }
                const Vec2 delta = out[i].Pos - OrbPosition(orb);
                if (ftl::ma::LengthSq(delta) <= radiusSq) {
                    *orbMask &= ~bit;
                    out[i].Score += 1u;
                }
            }
        }
    }
}

void TestSchedulerAndSimulation() noexcept {
    Scheduler pool(2, 1024);
    CHECK(pool.Start());
    ftl::mt::Atomic<u32> tasksDone(0u);
    for (u32 i = 0; i < 64; ++i) {
        const bool submitted = pool.Submit([&tasksDone]() noexcept {
            tasksDone.fetch_add(1u, ftl::mt::MemoryOrder::Relaxed);
        });
        CHECK(submitted);
    }
    CHECK(pool.WaitIdle());
    CHECK(tasksDone.load(ftl::mt::MemoryOrder::Relaxed) == 64u);

    SimPlayer first[kPlayers];
    SimPlayer second[kPlayers];
    u32 firstOrbMask = 0;
    u32 secondOrbMask = 0;
    Simulate(pool, first, &firstOrbMask);
    Simulate(pool, second, &secondOrbMask);
    CHECK(firstOrbMask == 0u);
    CHECK(secondOrbMask == 0u);
    for (u32 i = 0; i < kPlayers; ++i) {
        CHECK(first[i].Pos.x == second[i].Pos.x);
        CHECK(first[i].Pos.y == second[i].Pos.y);
        CHECK(first[i].Vel.x == second[i].Vel.x);
        CHECK(first[i].Vel.y == second[i].Vel.y);
        CHECK(first[i].Score == second[i].Score);
        CHECK(first[i].Connected == second[i].Connected);
    }
    const float expected = kMoveSpeed * kDt * static_cast<float>(kTicks);
    CHECK(ftl::ma::Abs(first[0].Pos.x - expected) < 0.01f);
    CHECK(first[0].Pos.y == 0.0f);
    CHECK(ftl::ma::Abs(first[1].Pos.y - expected) < 0.01f);
    CHECK(ftl::ma::Abs(first[2].Pos.x + expected) < 0.01f);
    CHECK(ftl::ma::Abs(first[3].Pos.y + expected) < 0.01f);
    for (u32 i = 0; i < kPlayers; ++i) {
        CHECK(first[i].Score == 1u);
        CHECK(first[i].Connected == 1u);
    }

    u8 snapshot[256];
    usize snapshotLen = 0;
    for (u32 i = 0; i < kPlayers; ++i) {
        const u32 xBits = ftl::ma::FloatBits(first[i].Pos.x);
        const u32 yBits = ftl::ma::FloatBits(first[i].Pos.y);
        std::memcpy(snapshot + snapshotLen, &xBits, 4);
        snapshotLen += 4;
        std::memcpy(snapshot + snapshotLen, &yBits, 4);
        snapshotLen += 4;
        std::memcpy(snapshot + snapshotLen, &first[i].Score, 4);
        snapshotLen += 4;
    }
    u8 sha1[32];
    u8 sha2[32];
    u8 blake1[64];
    u8 blake2[64];
    CHECK(Sha256Digest(snapshot, snapshotLen, sha1));
    CHECK(Sha256Digest(snapshot, snapshotLen, sha2));
    CHECK(std::memcmp(sha1, sha2, 32) == 0);
    CHECK(Blake2bDigest(snapshot, snapshotLen, blake1, 64));
    CHECK(Blake2bDigest(snapshot, snapshotLen, blake2, 64));
    CHECK(std::memcmp(blake1, blake2, 64) == 0);
    snapshot[0] ^= 0x01u;
    CHECK(Sha256Digest(snapshot, snapshotLen, sha2));
    CHECK(std::memcmp(sha1, sha2, 32) != 0);

    u8 key[32];
    u8 nonce[12];
    for (usize i = 0; i < sizeof(key); ++i) {
        key[i] = static_cast<u8>(i * 11u + 3u);
    }
    for (usize i = 0; i < sizeof(nonce); ++i) {
        nonce[i] = static_cast<u8>(i * 7u + 1u);
    }
    u8 plaintext[64];
    u8 ciphertext[64];
    u8 decrypted[64];
    for (usize i = 0; i < sizeof(plaintext); ++i) {
        plaintext[i] = static_cast<u8>(i * 5u + 9u);
    }
    CHECK(ChaCha20Xor(key, 1u, nonce, plaintext, ciphertext, sizeof(plaintext)));
    CHECK(ChaCha20Xor(key, 1u, nonce, ciphertext, decrypted, sizeof(ciphertext)));
    CHECK(std::memcmp(plaintext, decrypted, sizeof(plaintext)) == 0);
    AesGcm gcm;
    CHECK(gcm.Init(key, sizeof(key)));
    u8 tag[16];
    CHECK(gcm.Seal(nonce, sizeof(nonce), nullptr, 0, plaintext, sizeof(plaintext),
                   ciphertext, tag));
    CHECK(gcm.Open(nonce, sizeof(nonce), nullptr, 0, ciphertext, sizeof(ciphertext),
                   tag, decrypted));
    CHECK(std::memcmp(plaintext, decrypted, sizeof(plaintext)) == 0);
    tag[0] ^= 0x80u;
    CHECK(!gcm.Open(nonce, sizeof(nonce), nullptr, 0, ciphertext, sizeof(ciphertext),
                    tag, decrypted));
    CHECK(pool.Stop(true));
}

}

int main() {
    ftl::sf::diag::SetEnabled(false);
    TestFraming();
    TestLoopbackEcho();
    TestSchedulerAndSimulation();
    std::printf("[ OK ] AppSmokeTest checks=%d\n", gChecks);
    return 0;
}
