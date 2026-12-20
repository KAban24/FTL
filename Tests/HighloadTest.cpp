#define FTL_REACTOR_TEST_HOOKS 1
#include "network.hpp"
#include "sys.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <type_traits>
#include <vector>
#include <dirent.h>

using namespace ftl::sf;
using namespace ftl::sf::net;

namespace {

int gChecks = 0;

#define CHECK(condition)                                                        \
    do {                                                                        \
        ++gChecks;                                                              \
        if (!(condition)) {                                                     \
            std::fprintf(stderr, "CHECK failed %s:%d: %s\n", __FILE__, __LINE__, \
                         #condition);                                           \
            std::fflush(stderr);                                                \
            std::abort();                                                       \
        }                                                                       \
    } while (false)

template <typename T>
inline constexpr bool IsPolymorphicV = std::is_polymorphic_v<T>;

static_assert(!IsPolymorphicV<Connection>);
static_assert(!IsPolymorphicV<WorkerContext>);
static_assert(ReactorBackend<BestReactorBackend>);
static_assert(ReactorBackend<EpollBackend>);
static_assert(ReactorBackend<BestReactorBackend>);

struct DummyHandler {
    usize OnData(WorkerContext&, Connection&, ByteSpan data) noexcept {
        return data.Length;
    }
};
static_assert(HighloadHandler<DummyHandler>);
static_assert(!IsPolymorphicV<HighloadServer<DummyHandler>>);

using Clock = std::chrono::steady_clock;

i64 ElapsedMs(Clock::time_point start) noexcept {
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                             Clock::now() - start)
                             .count();
    return static_cast<i64>(elapsed);
}

template <typename Predicate>
bool WaitUntil(Predicate predicate, i64 timeoutMs) {
    const Clock::time_point start = Clock::now();
    while (!predicate()) {
        if (ElapsedMs(start) > timeoutMs) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

struct EchoCtx {
    std::atomic<u64> WorkerAccepts[4];
    std::atomic<u64> WorkerRequests[4];
    std::atomic<u64> Closes{0};
    std::atomic<u64> Rejects{0};
    std::atomic<int> LastReason{0};

    EchoCtx() {
        for (int i = 0; i < 4; ++i) {
            WorkerAccepts[i].store(0, std::memory_order_relaxed);
            WorkerRequests[i].store(0, std::memory_order_relaxed);
        }
    }
};

struct EchoCtxHandler {
    EchoCtx* ContextOf(WorkerContext& worker) noexcept {
        return static_cast<EchoCtx*>(worker.Config().Context);
    }
    void OnOpen(WorkerContext& worker, Connection&) noexcept {
        EchoCtx* context = ContextOf(worker);
        context->WorkerAccepts[worker.Id() & 3u].fetch_add(
            1, std::memory_order_relaxed);
    }
    usize OnData(WorkerContext& worker, Connection& conn,
                 ByteSpan data) noexcept {
        EchoCtx* context = ContextOf(worker);
        context->WorkerRequests[worker.Id() & 3u].fetch_add(
            data.Length, std::memory_order_relaxed);
        conn.MarkRequestComplete();
        (void)conn.Send(data);
        return data.Length;
    }
    void OnClose(WorkerContext& worker, Connection&, CloseReason reason) noexcept {
        EchoCtx* context = ContextOf(worker);
        context->Closes.fetch_add(1, std::memory_order_relaxed);
        context->LastReason.store(static_cast<int>(reason),
                                  std::memory_order_relaxed);
    }
    void OnReject(WorkerContext& worker, Socket& socket) noexcept {
        EchoCtx* context = ContextOf(worker);
        context->Rejects.fetch_add(1, std::memory_order_relaxed);
        (void)socket.Close();
    }
};

ServerConfig BaseConfig(u32 workers, usize maxConnections) {
    ServerConfig config;
    config.BindAddress = Address::LoopbackIpv4(0);
    config.Port = 0;
    config.Workers = workers;
    config.Backlog = 128;
    config.MaxConnectionsPerWorker = maxConnections;
    config.BufferBlockSize = 512;
    config.BufferPoolBlocks = maxConnections * 2u + 32u;
    config.MaxInputBytes = 512;
    config.MaxOutputBytes = 4096;
    config.TcpNoDelay = true;
    config.ReusePort = true;
    return config;
}

void TestBackendDetection() {
    const ReactorBackendKind kind = DetectBestBackend();
    CHECK(kind != ReactorBackendKind::None);
    CHECK(ReactorBackendKindName(kind) != nullptr);
    std::printf("[INFO] DetectBestBackend=%s\n",
                ReactorBackendKindName(kind));
}

void TestMultiWorkerAcceptAndEcho() {
    EchoCtx context;
    ServerConfig config = BaseConfig(2, 128);
    config.Context = &context;
    HighloadServer<EchoCtxHandler> server(config);
    CHECK(server.WorkerCount() == 2);
    CHECK(server.Start() == ReactorError::None);
    CHECK(server.IsRunning());
    CHECK(server.Port() != 0);
    const Address target = Address::LoopbackIpv4(server.Port());
    constexpr int kConnections = 256;
    for (int i = 0; i < kConnections; ++i) {
        TcpStream stream;
        CHECK(TcpStream::Connect(target, &stream, 2000).Ok());
        (void)stream.SetNoDelay(true);
        const u8 sendByte = static_cast<u8>((i * 7 + 1) & 0xFF);
        CHECK(stream.SendAll(&sendByte, 1, 2000).Ok());
        u8 received = 0;
        CHECK(stream.RecvExact(&received, 1, 2000).Ok());
        CHECK(received == sendByte);
        CHECK(stream.Close().Ok());
    }
    const bool closed = WaitUntil(
        [&] {
            return server.Stats().Closed >= static_cast<u64>(kConnections) &&
                   server.Stats().Active == 0;
        },
        3000);
    CHECK(closed);
    const ServerStats stats = server.Stats();
    CHECK(stats.Accepted >= static_cast<u64>(kConnections));
    CHECK(stats.Requests >= static_cast<u64>(kConnections));
    CHECK(stats.BytesRead >= static_cast<u64>(kConnections));
    CHECK(stats.BytesWritten >= static_cast<u64>(kConnections));
    CHECK(stats.Workers == 2);
    CHECK(context.WorkerAccepts[0].load() > 0);
    CHECK(context.WorkerAccepts[1].load() > 0);
    CHECK(server.WorkerStatsFor(0).Accepted > 0);
    CHECK(server.WorkerStatsFor(1).Accepted > 0);
    CHECK(context.Closes.load() >= static_cast<u64>(kConnections));
    CHECK(server.WakeWorker(0) == ReactorError::None);
    CHECK(server.WakeAll() == ReactorError::None);
    CHECK(server.Stop() == ReactorError::None);
    CHECK(!server.IsRunning());
    CHECK(server.Stats().Workers == 2);
    std::printf("[ OK ] multi-worker SO_REUSEPORT accept/echo (%llu w0 / %llu w1)\n",
                static_cast<unsigned long long>(
                    context.WorkerAccepts[0].load()),
                static_cast<unsigned long long>(
                    context.WorkerAccepts[1].load()));
}

template <typename Backend>
void TestExplicitBackendEcho(const char* name) {
    EchoCtx context;
    ServerConfig config = BaseConfig(1, 32);
    config.Context = &context;
    HighloadServer<EchoCtxHandler, Backend> server(config);
    CHECK(server.Start() == ReactorError::None);
    const Address target = Address::LoopbackIpv4(server.Port());
    for (int i = 0; i < 16; ++i) {
        TcpStream stream;
        CHECK(TcpStream::Connect(target, &stream, 2000).Ok());
        CHECK(stream.SendAll("ping", 4, 2000).Ok());
        char reply[4] = {};
        CHECK(stream.RecvExact(reply, 4, 2000).Ok());
        CHECK(std::memcmp(reply, "ping", 4) == 0);
        (void)stream.Close();
    }
    CHECK(WaitUntil([&] { return server.Stats().Closed >= 16; }, 2000));
    CHECK(server.Stop() == ReactorError::None);
    std::printf("[ OK ] explicit backend echo %s\n", name);
}

struct LineCtx {
    std::atomic<u64> Lines{0};
    std::atomic<int> Closes{0};
    std::atomic<int> LastReason{0};
};

struct LineHandler {
    LineCtx* ContextOf(WorkerContext& worker) noexcept {
        return static_cast<LineCtx*>(worker.Config().Context);
    }
    usize OnData(WorkerContext& worker, Connection& conn,
                 ByteSpan data) noexcept {
        usize consumed = 0;
        usize start = 0;
        LineCtx* context = ContextOf(worker);
        while (start < data.Length) {
            usize end = start;
            while (end < data.Length && data.Data[end] != '\n') {
                ++end;
            }
            if (end >= data.Length) {
                break;
            }
            const usize length = end + 1u - start;
            context->Lines.fetch_add(1, std::memory_order_relaxed);
            conn.MarkRequestComplete();
            (void)conn.Send(ByteSpan(data.Data + start, length));
            start = end + 1u;
            consumed = start;
        }
        return consumed;
    }
    void OnClose(WorkerContext& worker, Connection&, CloseReason reason) noexcept {
        LineCtx* context = ContextOf(worker);
        context->Closes.fetch_add(1, std::memory_order_relaxed);
        context->LastReason.store(static_cast<int>(reason),
                                  std::memory_order_relaxed);
    }
};

struct MultiCtx {
    std::atomic<u64> Closes{0};
    std::atomic<u64> Requests{0};
    std::atomic<int> LastReason{0};
    std::atomic<u64> Rejects{0};
};

struct PhaseHandler {
    MultiCtx* ContextOf(WorkerContext& worker) noexcept {
        return static_cast<MultiCtx*>(worker.Config().Context);
    }
    void OnOpen(WorkerContext& worker, Connection& conn) noexcept {
        if (worker.Config().HeaderTimeoutMs == 0) {
            conn.SetPhase(ConnectionPhase::Idle);
        }
    }
    usize OnData(WorkerContext& worker, Connection& conn,
                 ByteSpan data) noexcept {
        MultiCtx* context = ContextOf(worker);
        if (data.Length > 0 && data.Data[0] == 'H') {
            conn.SetPhase(ConnectionPhase::Body);
            return 1;
        }
        if (data.Length > 0 && data.Data[data.Length - 1u] == '\n') {
            context->Requests.fetch_add(1, std::memory_order_relaxed);
            conn.MarkRequestComplete();
            (void)conn.Send(data);
            return data.Length;
        }
        return 0;
    }
    void OnClose(WorkerContext& worker, Connection&, CloseReason reason) noexcept {
        MultiCtx* context = ContextOf(worker);
        context->Closes.fetch_add(1, std::memory_order_relaxed);
        context->LastReason.store(static_cast<int>(reason),
                                  std::memory_order_relaxed);
    }
};

void TestKeepAliveAndMaxRequests() {
    {
        LineCtx context;
        ServerConfig config = BaseConfig(1, 16);
        config.Context = &context;
        HighloadServer<LineHandler> server(config);
        CHECK(server.Start() == ReactorError::None);
        const Address target = Address::LoopbackIpv4(server.Port());
        TcpStream stream;
        CHECK(TcpStream::Connect(target, &stream, 2000).Ok());
        for (int i = 0; i < 5; ++i) {
            char request[8];
            request[0] = static_cast<char>('a' + i);
            request[1] = '\n';
            CHECK(stream.SendAll(request, 2, 2000).Ok());
            char reply[2] = {};
            CHECK(stream.RecvExact(reply, 2, 2000).Ok());
            CHECK(reply[0] == request[0] && reply[1] == '\n');
        }
        CHECK(context.Lines.load() == 5);
        CHECK(server.Stats().Requests == 5);
        CHECK(server.Stats().Active == 1);
        (void)stream.Close();
        CHECK(WaitUntil([&] { return context.Closes.load() >= 1; }, 2000));
        CHECK(server.Stop() == ReactorError::None);
    }
    {
        LineCtx context;
        ServerConfig config = BaseConfig(1, 16);
        config.Context = &context;
        config.KeepAliveMaxRequests = 3;
        HighloadServer<LineHandler> server(config);
        CHECK(server.Start() == ReactorError::None);
        const Address target = Address::LoopbackIpv4(server.Port());
        TcpStream stream;
        CHECK(TcpStream::Connect(target, &stream, 2000).Ok());
        for (int i = 0; i < 3; ++i) {
            CHECK(stream.SendAll("q\n", 2, 2000).Ok());
            char reply[2] = {};
            CHECK(stream.RecvExact(reply, 2, 2000).Ok());
        }
        char extra[2] = {};
        const SocketIoResult readAfter = stream.RecvSome(extra, 2, 500);
        CHECK(readAfter.Error != SocketError::None || readAfter.Bytes == 0);
        CHECK(WaitUntil([&] { return context.Closes.load() >= 1; }, 2000));
        CHECK(context.LastReason.load() ==
              static_cast<int>(CloseReason::LocalClose));
        CHECK(server.Stats().Requests == 3);
        CHECK(server.Stop() == ReactorError::None);
    }
    std::printf("[ OK ] keep-alive and max-requests\n");
}

void TestTimeouts() {
    {
        LineCtx context;
        ServerConfig config = BaseConfig(1, 16);
        config.Context = &context;
        config.HeaderTimeoutMs = 180;
        config.IdleTimeoutMs = 0;
        HighloadServer<LineHandler> server(config);
        CHECK(server.Start() == ReactorError::None);
        const Address target = Address::LoopbackIpv4(server.Port());
        TcpStream stream;
        CHECK(TcpStream::Connect(target, &stream, 2000).Ok());
        const Clock::time_point start = Clock::now();
        CHECK(stream.SendAll("slow", 4, 2000).Ok());
        char byte = 0;
        const SocketIoResult closed = stream.RecvSome(&byte, 1, 2000);
        const i64 elapsed = ElapsedMs(start);
        CHECK(closed.Error != SocketError::None || closed.Bytes == 0);
        CHECK(elapsed >= 120);
        CHECK(elapsed < 1500);
        CHECK(WaitUntil([&] { return context.Closes.load() >= 1; }, 2000));
        CHECK(context.LastReason.load() ==
              static_cast<int>(CloseReason::HeaderTimeout));
        CHECK(server.Stats().Timeouts >= 1);
        CHECK(server.Stop() == ReactorError::None);
    }
    {
        MultiCtx context;
        ServerConfig config = BaseConfig(1, 16);
        config.Context = &context;
        config.HeaderTimeoutMs = 0;
        config.IdleTimeoutMs = 100;
        HighloadServer<PhaseHandler> server(config);
        CHECK(server.Start() == ReactorError::None);
        const Address target = Address::LoopbackIpv4(server.Port());
        TcpStream stream;
        CHECK(TcpStream::Connect(target, &stream, 2000).Ok());
        const Clock::time_point start = Clock::now();
        char byte = 0;
        const SocketIoResult closed = stream.RecvSome(&byte, 1, 2000);
        const i64 elapsed = ElapsedMs(start);
        CHECK(closed.Error != SocketError::None || closed.Bytes == 0);
        CHECK(elapsed >= 60);
        CHECK(elapsed < 1200);
        CHECK(WaitUntil([&] { return context.Closes.load() >= 1; }, 2000));
        CHECK(context.LastReason.load() ==
              static_cast<int>(CloseReason::IdleTimeout));
        CHECK(server.Stop() == ReactorError::None);
    }
    {
        MultiCtx context;
        ServerConfig config = BaseConfig(1, 16);
        config.Context = &context;
        config.HeaderTimeoutMs = 0;
        config.BodyTimeoutMs = 120;
        HighloadServer<PhaseHandler> server(config);
        CHECK(server.Start() == ReactorError::None);
        const Address target = Address::LoopbackIpv4(server.Port());
        TcpStream stream;
        CHECK(TcpStream::Connect(target, &stream, 2000).Ok());
        const Clock::time_point start = Clock::now();
        CHECK(stream.SendAll("H", 1, 2000).Ok());
        char byte = 0;
        const SocketIoResult closed = stream.RecvSome(&byte, 1, 2000);
        const i64 elapsed = ElapsedMs(start);
        CHECK(closed.Error != SocketError::None || closed.Bytes == 0);
        CHECK(elapsed >= 70);
        CHECK(elapsed < 1500);
        CHECK(WaitUntil([&] { return context.Closes.load() >= 1; }, 2000));
        CHECK(context.LastReason.load() ==
              static_cast<int>(CloseReason::BodyTimeout));
        CHECK(server.Stop() == ReactorError::None);
    }
    std::printf("[ OK ] slowloris/header, idle and body timeouts\n");
}

struct FloodHandler {
    MultiCtx* ContextOf(WorkerContext& worker) noexcept {
        return static_cast<MultiCtx*>(worker.Config().Context);
    }
    usize OnData(WorkerContext& worker, Connection& conn,
                 ByteSpan data) noexcept {
        (void)worker;
        u8 payload[256];
        for (usize i = 0; i < sizeof(payload); ++i) {
            payload[i] = static_cast<u8>(i);
        }
        const bool ok = conn.Send(ByteSpan(payload, sizeof(payload)));
        (void)conn.MarkRequestComplete();
        (void)ok;
        return data.Length;
    }
    void OnClose(WorkerContext& worker, Connection&, CloseReason reason) noexcept {
        MultiCtx* context = ContextOf(worker);
        context->Closes.fetch_add(1, std::memory_order_relaxed);
        context->LastReason.store(static_cast<int>(reason),
                                  std::memory_order_relaxed);
    }
    void OnReject(WorkerContext& worker, Socket& socket) noexcept {
        MultiCtx* context = ContextOf(worker);
        context->Rejects.fetch_add(1, std::memory_order_relaxed);
        (void)socket.Close();
    }
};

void TestBackpressure() {
    {
        MultiCtx context;
        ServerConfig config = BaseConfig(1, 16);
        config.Context = &context;
        config.MaxOutputBytes = 64;
        HighloadServer<FloodHandler> server(config);
        CHECK(server.Start() == ReactorError::None);
        const Address target = Address::LoopbackIpv4(server.Port());
        TcpStream stream;
        CHECK(TcpStream::Connect(target, &stream, 2000).Ok());
        CHECK(stream.SendAll("go", 2, 2000).Ok());
        char buffer[64] = {};
        const SocketIoResult result = stream.RecvSome(buffer, sizeof(buffer), 1000);
        CHECK(result.Error != SocketError::None || result.Bytes == 0);
        CHECK(WaitUntil([&] { return context.Closes.load() >= 1; }, 2000));
        CHECK(context.LastReason.load() ==
              static_cast<int>(CloseReason::OutputBackpressure));
        const ServerStats stats = server.Stats();
        CHECK(stats.BackpressureHits >= 1);
        CHECK(server.Stop() == ReactorError::None);
    }
    {
        MultiCtx context;
        ServerConfig config = BaseConfig(1, 1);
        config.Context = &context;
        HighloadServer<FloodHandler> server(config);
        CHECK(server.Start() == ReactorError::None);
        const Address target = Address::LoopbackIpv4(server.Port());
        TcpStream first;
        CHECK(TcpStream::Connect(target, &first, 2000).Ok());
        CHECK(first.SendAll("1", 1, 2000).Ok());
        char byte = 0;
        CHECK(first.RecvSome(&byte, 1, 1000).Bytes <= 1);
        TcpStream second;
        CHECK(TcpStream::Connect(target, &second, 2000).Ok());
        const SocketIoResult secondRead = second.RecvSome(&byte, 1, 1000);
        CHECK(secondRead.Error != SocketError::None || secondRead.Bytes == 0);
        CHECK(WaitUntil([&] { return context.Rejects.load() >= 1; }, 2000));
        const ServerStats stats = server.Stats();
        CHECK(stats.Dropped >= 1);
        CHECK(stats.BackpressureHits >= 1);
        (void)first.Close();
        (void)second.Close();
        CHECK(server.Stop() == ReactorError::None);
    }
    {
        MultiCtx context;
        ServerConfig config = BaseConfig(1, 4);
        config.Context = &context;
        config.BufferPoolBlocks = 1;
        HighloadServer<FloodHandler> server(config);
        CHECK(server.Start() == ReactorError::None);
        const Address target = Address::LoopbackIpv4(server.Port());
        TcpStream first;
        CHECK(TcpStream::Connect(target, &first, 2000).Ok());
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        char byte = 0;
        TcpStream second;
        CHECK(TcpStream::Connect(target, &second, 2000).Ok());
        const SocketIoResult secondRead = second.RecvSome(&byte, 1, 1000);
        CHECK(secondRead.Error != SocketError::None || secondRead.Bytes == 0);
        CHECK(WaitUntil([&] { return context.Rejects.load() >= 1; }, 2000));
        const ServerStats stats = server.Stats();
        CHECK(stats.PoolExhausted >= 1);
        CHECK(stats.BackpressureHits >= 1);
        (void)first.Close();
        (void)second.Close();
        CHECK(server.Stop() == ReactorError::None);
    }
    std::printf("[ OK ] backpressure output/max-connections/pool\n");
}

struct FrameCtx {
    std::atomic<u64> Frames[4];
    std::atomic<u64> Accepts[4];
    std::atomic<u64> BadPayloads{0};
    FrameCtx() {
        for (int i = 0; i < 4; ++i) {
            Frames[i].store(0, std::memory_order_relaxed);
            Accepts[i].store(0, std::memory_order_relaxed);
        }
    }
};

struct FrameEchoHandler {
    FrameCtx* ContextOf(WorkerContext& worker) noexcept {
        return static_cast<FrameCtx*>(worker.Config().Context);
    }
    void OnOpen(WorkerContext& worker, Connection&) noexcept {
        ContextOf(worker)->Accepts[worker.Id() & 3u].fetch_add(
            1, std::memory_order_relaxed);
    }
    void OnFrame(WorkerContext& worker, Connection& conn,
                 const FrameView& frame) noexcept {
        FrameCtx* context = ContextOf(worker);
        context->Frames[worker.Id() & 3u].fetch_add(1, std::memory_order_relaxed);
        if (frame.Payload.Data == nullptr && frame.Payload.Length != 0) {
            context->BadPayloads.fetch_add(1, std::memory_order_relaxed);
        }
        for (usize i = 0; i < frame.Payload.Length; ++i) {
            if (frame.Payload.Data[i] !=
                static_cast<u8>((i + frame.Type) & 0xFF)) {
                context->BadPayloads.fetch_add(1, std::memory_order_relaxed);
                break;
            }
        }
        (void)conn.SendFrame(frame.Type, frame.Flags, frame.Payload);
    }
};

void TestFrameCodecAcrossWorkers() {
    {
        alignas(16) u8 external[256];
        FrameDecoder decoder(128);
        CHECK(decoder.BindExternal(MutableByteSpan(external, sizeof(external)), 128));
        CHECK(decoder.IsExternal());
        u8 wire[64];
        usize written = 0;
        u8 payloadOne[4] = {1, 2, 3, 4};
        CHECK(EncodeFrame(11, 2, ByteSpan(payloadOne, 4),
                          MutableByteSpan(wire, sizeof(wire)), &written, 128) ==
              NetError::None);
        usize firstLen = written;
        u8 payloadTwo[3] = {9, 8, 7};
        CHECK(EncodeFrame(22, 5, ByteSpan(payloadTwo, 3),
                          MutableByteSpan(wire + firstLen,
                                          sizeof(wire) - firstLen),
                          &written, 128) == NetError::None);
        const usize secondLen = written;
        const usize total = firstLen + secondLen;
        CHECK(decoder.Append(wire, total) == NetError::None);
        FrameView view{};
        NetError error = NetError::None;
        CHECK(decoder.NextFrame(&view, &error));
        CHECK(error == NetError::None);
        CHECK(view.Type == 11 && view.Flags == 2 && view.Payload.Length == 4);
        CHECK(view.Payload.Data == external + 16u);
        CHECK(decoder.NextFrame(&view, &error));
        CHECK(view.Type == 22 && view.Flags == 5 && view.Payload.Length == 3);
        CHECK(view.Payload.Data == external + 16u + firstLen);
        CHECK(!decoder.NextFrame(&view, &error));
        CHECK(error == NetError::NeedMoreData);
        decoder.Reset();
        CHECK(decoder.Buffered() == 0);
        CHECK(decoder.Commit(3) == NetError::None);
        CHECK(decoder.Buffered() == 3);
        CHECK(decoder.Append(wire, 5) == NetError::None);
        CHECK(decoder.Buffered() == 8);
    }
    FrameCtx context;
    ServerConfig config = BaseConfig(2, 64);
    config.Context = &context;
    config.BufferBlockSize = 1024;
    config.BufferPoolBlocks = 256;
    config.MaxInputBytes = 1024;
    config.MaxOutputBytes = 8192;
    config.EnableFrameCodec = true;
    config.MaxFramePayload = 512;
    HighloadServer<FrameEchoHandler> server(config);
    CHECK(server.Start() == ReactorError::None);
    const Address target = Address::LoopbackIpv4(server.Port());
    constexpr int kClients = 64;
    for (int c = 0; c < kClients; ++c) {
        TcpStream stream;
        CHECK(TcpStream::Connect(target, &stream, 2000).Ok());
        const u16 type = static_cast<u16>(1 + (c % 17));
        u8 payload[32];
        for (usize i = 0; i < sizeof(payload); ++i) {
            payload[i] = static_cast<u8>((i + type) & 0xFF);
        }
        u8 wire[128];
        usize written = 0;
        CHECK(EncodeFrame(type, static_cast<u8>(c & 0x7F),
                          ByteSpan(payload, sizeof(payload)),
                          MutableByteSpan(wire, sizeof(wire)), &written, 512) ==
              NetError::None);
        CHECK(stream.SendAll(wire, 5, 2000).Ok());
        CHECK(stream.SendAll(wire + 5, written - 5, 2000).Ok());
        u8 echoed[128];
        CHECK(stream.RecvExact(echoed, written, 2000).Ok());
        FrameView echoView{};
        usize consumed = 0;
        CHECK(TryDecodeFrame(ByteSpan(echoed, written), &echoView, &consumed,
                             512) == NetError::None);
        CHECK(consumed == written);
        CHECK(echoView.Type == type);
        CHECK(echoView.Flags == static_cast<u8>(c & 0x7F));
        CHECK(echoView.Payload.Length == sizeof(payload));
        CHECK(std::memcmp(echoView.Payload.Data, payload, sizeof(payload)) == 0);
        (void)stream.Close();
    }
    CHECK(WaitUntil([&] { return server.Stats().Closed >= kClients; }, 2000));
    const ServerStats stats = server.Stats();
    CHECK(stats.Requests >= static_cast<u64>(kClients));
    CHECK(context.BadPayloads.load() == 0);
    u64 frameTotal = 0;
    for (int i = 0; i < 4; ++i) {
        frameTotal += context.Frames[i].load();
    }
    CHECK(frameTotal == static_cast<u64>(kClients));
    CHECK(context.Frames[0].load() > 0);
    CHECK(context.Frames[1].load() > 0);
    CHECK(server.Stop() == ReactorError::None);
    std::printf("[ OK ] frame codec zero-copy across workers\n");
}

void TestGracefulStopRestartAndInvalidConfig() {
    {
        EchoCtx context;
        ServerConfig config = BaseConfig(2, 32);
        config.Context = &context;
        HighloadServer<EchoCtxHandler> server(config);
        CHECK(server.Start() == ReactorError::None);
        const Address firstTarget = Address::LoopbackIpv4(server.Port());
        TcpStream client;
        CHECK(TcpStream::Connect(firstTarget, &client, 2000).Ok());
        CHECK(client.SendAll("z", 1, 2000).Ok());
        char byte = 0;
        CHECK(client.RecvExact(&byte, 1, 2000).Ok());
        CHECK(byte == 'z');
        CHECK(server.Stop() == ReactorError::None);
        const SocketIoResult closed = client.RecvSome(&byte, 1, 1000);
        CHECK(closed.Error != SocketError::None || closed.Bytes == 0);
        const ServerStats stoppedStats = server.Stats();
        CHECK(stoppedStats.Active == 0);
        CHECK(stoppedStats.Closed >= 1);
        CHECK(server.Stop() == ReactorError::None);
        CHECK(server.Start() == ReactorError::None);
        CHECK(server.IsRunning());
        const Address secondTarget = Address::LoopbackIpv4(server.Port());
        TcpStream second;
        CHECK(TcpStream::Connect(secondTarget, &second, 2000).Ok());
        CHECK(second.SendAll("r", 1, 2000).Ok());
        CHECK(second.RecvExact(&byte, 1, 2000).Ok());
        CHECK(byte == 'r');
        (void)second.Close();
        CHECK(server.Stop() == ReactorError::None);
    }
    {
        ServerConfig config = BaseConfig(1, 8);
        config.BufferBlockSize = 8;
        HighloadServer<EchoCtxHandler> server(config);
        CHECK(server.Start() == ReactorError::InvalidArgument);
        CHECK(!server.IsRunning());
        config = BaseConfig(1, 8);
        config.MaxConnectionsPerWorker = 0;
        HighloadServer<EchoCtxHandler> invalidConnections(config);
        CHECK(invalidConnections.Start() == ReactorError::InvalidArgument);
        config = BaseConfig(1, 8);
        config.Backlog = 0;
        HighloadServer<EchoCtxHandler> invalidBacklog(config);
        CHECK(invalidBacklog.Start() == ReactorError::InvalidArgument);
        config = BaseConfig(257, 8);
        HighloadServer<EchoCtxHandler> invalidWorkers(config);
        CHECK(invalidWorkers.Start() == ReactorError::InvalidArgument);
        config = BaseConfig(1, 8);
        config.BufferBlockSize = 16;
        config.EnableFrameCodec = true;
        HighloadServer<EchoCtxHandler> invalidFrame(config);
        CHECK(invalidFrame.Start() == ReactorError::InvalidArgument);
    }
    {
        EchoCtx context;
        ServerConfig config = BaseConfig(1, 8);
        config.Context = &context;
        HighloadServer<EchoCtxHandler> server(config);
        CHECK(server.Start() == ReactorError::None);
        CHECK(server.Start() == ReactorError::Busy);
        CHECK(server.Stop() == ReactorError::None);
    }
    std::printf("[ OK ] graceful stop/restart and invalid config\n");
}



template <typename Backend>
void RunHalfCloseStream(const char* name) {
    LineCtx context;
    ServerConfig config = BaseConfig(1, 16);
    config.Context = &context;
    HighloadServer<LineHandler, Backend> server(config);
    CHECK(server.Start() == ReactorError::None);
    const Address target = Address::LoopbackIpv4(server.Port());
    TcpStream stream;
    CHECK(TcpStream::Connect(target, &stream, 2000).Ok());
    CHECK(stream.SendAll("half\n", 5, 2000).Ok());
    CHECK(stream.ShutdownSend().Ok());
    char reply[8] = {};
    CHECK(stream.RecvExact(reply, 5, 2000).Ok());
    CHECK(std::memcmp(reply, "half\n", 5) == 0);
    char extra = 0;
    const SocketIoResult after = stream.RecvSome(&extra, 1, 1000);
    CHECK(after.Error != SocketError::None || after.Bytes == 0);
    CHECK(WaitUntil([&] {
        return context.Lines.load() == 1 && context.Closes.load() >= 1;
    }, 2000));
    CHECK(context.LastReason.load() ==
          static_cast<int>(CloseReason::PeerClosed));
    CHECK(server.Stop() == ReactorError::None);
    std::printf("[ OK ] half-close stream %s\n", name);
}

template <typename Backend>
void RunHalfCloseFrame(const char* name) {
    FrameCtx context;
    ServerConfig config = BaseConfig(1, 16);
    config.Context = &context;
    config.BufferBlockSize = 1024;
    config.BufferPoolBlocks = 128;
    config.MaxInputBytes = 1024;
    config.MaxOutputBytes = 8192;
    config.EnableFrameCodec = true;
    config.MaxFramePayload = 512;
    HighloadServer<FrameEchoHandler, Backend> server(config);
    CHECK(server.Start() == ReactorError::None);
    const Address target = Address::LoopbackIpv4(server.Port());
    TcpStream stream;
    CHECK(TcpStream::Connect(target, &stream, 2000).Ok());
    u8 payload[3] = {7, 8, 9};
    u8 wire[64];
    usize written = 0;
    CHECK(EncodeFrame(37, 4, ByteSpan(payload, 3),
                      MutableByteSpan(wire, sizeof(wire)), &written, 512) ==
          NetError::None);
    CHECK(stream.SendAll(wire, written, 2000).Ok());
    CHECK(stream.ShutdownSend().Ok());
    u8 echoed[64];
    CHECK(stream.RecvExact(echoed, written, 2000).Ok());
    FrameView view{};
    usize consumed = 0;
    CHECK(TryDecodeFrame(ByteSpan(echoed, written), &view, &consumed, 512) ==
          NetError::None);
    CHECK(view.Type == 37 && view.Flags == 4);
    CHECK(view.Payload.Length == 3 && view.Payload.Data[2] == 9);
    char extra = 0;
    const SocketIoResult after = stream.RecvSome(&extra, 1, 1000);
    CHECK(after.Error != SocketError::None || after.Bytes == 0);
    CHECK(WaitUntil([&] {
        u64 frames = 0;
        for (int i = 0; i < 4; ++i) {
            frames += context.Frames[i].load();
        }
        return frames == 1;
    }, 2000));
    CHECK(server.Stop() == ReactorError::None);
    std::printf("[ OK ] half-close frame %s\n", name);
}

struct OneLineCtx {
    std::atomic<u64> Lines{0};
};

struct OneLineHandler {
    OneLineCtx* ContextOf(WorkerContext& worker) noexcept {
        return static_cast<OneLineCtx*>(worker.Config().Context);
    }
    usize OnData(WorkerContext& worker, Connection& conn,
                 ByteSpan data) noexcept {
        usize end = 0;
        while (end < data.Length && data.Data[end] != '\n') {
            ++end;
        }
        if (end >= data.Length) {
            return 0;
        }
        const usize length = end + 1u;
        ContextOf(worker)->Lines.fetch_add(1, std::memory_order_relaxed);
        conn.MarkRequestComplete();
        (void)conn.Send(ByteSpan(data.Data, length));
        return length;
    }
};

template <typename Backend>
void RunPartialConsumePipeline(const char* name) {
    OneLineCtx context;
    ServerConfig config = BaseConfig(1, 16);
    config.Context = &context;
    HighloadServer<OneLineHandler, Backend> server(config);
    CHECK(server.Start() == ReactorError::None);
    const Address target = Address::LoopbackIpv4(server.Port());
    TcpStream stream;
    CHECK(TcpStream::Connect(target, &stream, 2000).Ok());
    CHECK(stream.SendAll("Oone\nOtwo\n", 10, 2000).Ok());
    char reply[16] = {};
    CHECK(stream.RecvExact(reply, 10, 2000).Ok());
    CHECK(std::memcmp(reply, "Oone\nOtwo\n", 10) == 0);
    CHECK(context.Lines.load() == 2);
    CHECK(server.Stats().Requests == 2);
    (void)stream.Close();
    CHECK(server.Stop() == ReactorError::None);
    std::printf("[ OK ] partial-consume pipeline %s\n", name);
}

struct LargeSendCtx {
    std::atomic<u64> Closes{0};
    std::atomic<int> LastReason{0};
};

struct LargeSendHandler {
    LargeSendCtx* ContextOf(WorkerContext& worker) noexcept {
        return static_cast<LargeSendCtx*>(worker.Config().Context);
    }
    usize OnData(WorkerContext&, Connection& conn, ByteSpan data) noexcept {
        u8 block[16384];
        for (usize i = 0; i < sizeof(block); ++i) {
            block[i] = static_cast<u8>((i * 17u + 5u) & 0xFFu);
        }
        for (usize i = 0; i < 512; ++i) {
            if (!conn.Send(ByteSpan(block, sizeof(block)))) {
                break;
            }
        }
        conn.MarkRequestComplete();
        return data.Length;
    }
    void OnClose(WorkerContext& worker, Connection&, CloseReason reason) noexcept {
        LargeSendCtx* context = ContextOf(worker);
        context->Closes.fetch_add(1, std::memory_order_relaxed);
        context->LastReason.store(static_cast<int>(reason),
                                  std::memory_order_relaxed);
    }
};

void TestWriteTimeout() {
    LargeSendCtx context;
    ServerConfig config = BaseConfig(1, 4);
    config.Context = &context;
    config.BufferBlockSize = 16384;
    config.BufferPoolBlocks = 600;
    config.MaxInputBytes = 16384;
    config.MaxOutputBytes = 16u * 1024u * 1024u;
    config.WriteTimeoutMs = 200;
    HighloadServer<LargeSendHandler> server(config);
    CHECK(server.Start() == ReactorError::None);
    const Address target = Address::LoopbackIpv4(server.Port());
    TcpStream stream;
    CHECK(TcpStream::Connect(target, &stream, 2000).Ok());
    const int smallBuffer = 1024;
    CHECK(::setsockopt(stream.Native(), SOL_SOCKET, SO_RCVBUF, &smallBuffer,
                       static_cast<socklen_t>(sizeof(smallBuffer))) == 0);
    CHECK(stream.SendAll("go", 2, 2000).Ok());
    const bool closed = WaitUntil(
        [&] {
            return context.Closes.load() >= 1 &&
                   server.Stats().Active == 0;
        },
        2500);
    CHECK(closed);
    CHECK(context.LastReason.load() ==
          static_cast<int>(CloseReason::WriteTimeout));
    CHECK(server.Stats().Timeouts >= 1);
    (void)stream.Close();
    CHECK(server.Stop() == ReactorError::None);
    std::printf("[ OK ] write timeout non-reading client\n");
}

struct ProcessingCtx {
    std::atomic<u64> Closes{0};
    std::atomic<int> LastReason{0};
};

struct ProcessingHandler {
    ProcessingCtx* ContextOf(WorkerContext& worker) noexcept {
        return static_cast<ProcessingCtx*>(worker.Config().Context);
    }
    void OnOpen(WorkerContext&, Connection& conn) noexcept {
        conn.SetPhase(ConnectionPhase::Processing);
    }
    void OnClose(WorkerContext& worker, Connection&, CloseReason reason) noexcept {
        ProcessingCtx* context = ContextOf(worker);
        context->Closes.fetch_add(1, std::memory_order_relaxed);
        context->LastReason.store(static_cast<int>(reason),
                                  std::memory_order_relaxed);
    }
};

void TestSlowlorisAndProcessingTimeouts() {
    {
        LineCtx context;
        ServerConfig config = BaseConfig(1, 16);
        config.Context = &context;
        config.SlowlorisTimeoutMs = 150;
        HighloadServer<LineHandler> server(config);
        CHECK(server.Start() == ReactorError::None);
        const Address target = Address::LoopbackIpv4(server.Port());
        TcpStream stream;
        CHECK(TcpStream::Connect(target, &stream, 2000).Ok());
        const Clock::time_point start = Clock::now();
        CHECK(stream.SendAll("slow", 4, 2000).Ok());
        char byte = 0;
        const SocketIoResult closed = stream.RecvSome(&byte, 1, 2000);
        const i64 elapsed = ElapsedMs(start);
        CHECK(closed.Error != SocketError::None || closed.Bytes == 0);
        CHECK(elapsed >= 90);
        CHECK(elapsed < 1500);
        CHECK(WaitUntil([&] { return context.Closes.load() >= 1; }, 2000));
        CHECK(context.LastReason.load() ==
              static_cast<int>(CloseReason::SlowlorisTimeout));
        CHECK(server.Stats().Timeouts >= 1);
        CHECK(server.Stop() == ReactorError::None);
    }
    {
        ProcessingCtx context;
        ServerConfig config = BaseConfig(1, 16);
        config.Context = &context;
        config.ProcessingTimeoutMs = 150;
        HighloadServer<ProcessingHandler> server(config);
        CHECK(server.Start() == ReactorError::None);
        const Address target = Address::LoopbackIpv4(server.Port());
        TcpStream stream;
        CHECK(TcpStream::Connect(target, &stream, 2000).Ok());
        const Clock::time_point start = Clock::now();
        char byte = 0;
        const SocketIoResult closed = stream.RecvSome(&byte, 1, 2000);
        const i64 elapsed = ElapsedMs(start);
        CHECK(closed.Error != SocketError::None || closed.Bytes == 0);
        CHECK(elapsed >= 80);
        CHECK(elapsed < 1500);
        CHECK(WaitUntil([&] { return context.Closes.load() >= 1; }, 2000));
        CHECK(context.LastReason.load() ==
              static_cast<int>(CloseReason::ProcessingTimeout));
        CHECK(server.Stats().Timeouts >= 1);
        CHECK(server.Stop() == ReactorError::None);
    }
    std::printf("[ OK ] slowloris and processing timeouts\n");
}

struct OpenDrainCtx {
    std::atomic<u64> BytesWritten{0};
};

struct OpenDrainHandler {
    OpenDrainCtx* ContextOf(WorkerContext& worker) noexcept {
        return static_cast<OpenDrainCtx*>(worker.Config().Context);
    }
    void OnOpen(WorkerContext&, Connection& conn) noexcept {
        u8 block[16384];
        for (usize i = 0; i < sizeof(block); ++i) {
            block[i] = static_cast<u8>((i * 17u + 5u) & 0xFFu);
        }
        for (usize i = 0; i < 512; ++i) {
            if (!conn.Send(ByteSpan(block, sizeof(block)))) {
                break;
            }
        }
    }
    usize OnData(WorkerContext&, Connection& conn, ByteSpan data) noexcept {
        conn.MarkRequestComplete();
        (void)conn.Send(data);
        return data.Length;
    }
};

void TestOnOpenLargeSendDrain() {
    OpenDrainCtx context;
    ServerConfig config = BaseConfig(1, 4);
    config.Context = &context;
    config.BufferBlockSize = 16384;
    config.BufferPoolBlocks = 600;
    config.MaxInputBytes = 16384;
    config.MaxOutputBytes = 16u * 1024u * 1024u;
    config.WriteTimeoutMs = 5000;
    HighloadServer<OpenDrainHandler> server(config);
    CHECK(server.Start() == ReactorError::None);
    const Address target = Address::LoopbackIpv4(server.Port());
    TcpStream stream;
    CHECK(TcpStream::Connect(target, &stream, 2000).Ok());
    u8 chunk[16384];
    u8 expected[16384];
    for (usize i = 0; i < sizeof(expected); ++i) {
        expected[i] = static_cast<u8>((i * 17u + 5u) & 0xFFu);
    }
    constexpr usize kChunks = 512;
    for (usize c = 0; c < kChunks; ++c) {
        CHECK(stream.RecvExact(chunk, sizeof(chunk), 5000).Ok());
        CHECK(std::memcmp(chunk, expected, sizeof(chunk)) == 0);
    }
    CHECK(stream.SendAll("ping", 4, 2000).Ok());
    char reply[4] = {};
    CHECK(stream.RecvExact(reply, 4, 2000).Ok());
    CHECK(std::memcmp(reply, "ping", 4) == 0);
    (void)stream.Close();
    CHECK(WaitUntil([&] {
        return server.Stats().BytesWritten >= 512ull * 16384ull + 4ull;
    }, 2000));
    CHECK(server.Stop() == ReactorError::None);
    std::printf("[ OK ] OnOpen large-send full drain\n");
}

struct EnterFaultCtx {
    int Mode;
    int Calls;
};

long HookEnterFault(void* raw, long fd, u32 toSubmit, u32 minComplete,
                    u32 flags, long arg, long argSize) noexcept {
    EnterFaultCtx* context = static_cast<EnterFaultCtx*>(raw);
    if (toSubmit != 0 && context->Calls == 0) {
        context->Calls = 1;
        if (context->Mode == 2) {
            return 0;
        }
        if (context->Mode == 1 && toSubmit > 1) {
            return ftl::sys::RawSyscall(
                ftl::sf::net::reactor_detail::kSysIoUringEnter, fd, 1,
                static_cast<long>(minComplete), static_cast<long>(flags), arg,
                argSize);
        }
    }
    return ftl::sys::RawSyscall(
        ftl::sf::net::reactor_detail::kSysIoUringEnter, fd,
        static_cast<long>(toSubmit), static_cast<long>(minComplete),
        static_cast<long>(flags), arg, argSize);
}

long HookSetupEperm(void*, u32, void*) noexcept {
    return -1;
}

bool HookFailPollAddOnce(void* raw) noexcept {
    bool* consumed = static_cast<bool*>(raw);
    if (*consumed) {
        return false;
    }
    *consumed = true;
    return true;
}

void TestIoUringFaultInjection() {
    {
        IoUringBackend<16> probe;
        const ReactorError error = probe.Init();
        const bool native =
            error == ReactorError::None && probe.IsValid() &&
            !probe.UsingFallback();
        (void)probe.Close();
        if (!native) {
            std::printf("[SKIP] io_uring fault injection unavailable\n");
            return;
        }
    }
    for (int mode = 1; mode <= 2; ++mode) {
        int pipes[3][2] = {{-1, -1}, {-1, -1}, {-1, -1}};
        for (int p = 0; p < 3; ++p) {
            CHECK(::pipe(pipes[p]) == 0);
        }
        CHECK(::write(pipes[0][1], "AAAA", 4) == 4);
        CHECK(::write(pipes[1][1], "BBBB", 4) == 4);
        IoUringBackend<32> ring;
        CHECK(ring.Init() == ReactorError::None);
        CHECK(!ring.UsingFallback());
        char b0[4] = {};
        char b1[4] = {};
        CHECK(ring.SubmitRead(pipes[0][0], b0, 4, 0x101u) ==
              ReactorError::None);
        CHECK(ring.SubmitRead(pipes[1][0], b1, 4, 0x102u) ==
              ReactorError::None);
        CHECK(ring.SubmitWrite(pipes[2][1], "CCCC", 4, 0x103u) ==
              ReactorError::None);
        EnterFaultCtx fault{mode, 0};
        reactor_detail::IoUringTestHooks hooks{};
        hooks.Context = &fault;
        hooks.Enter = &HookEnterFault;
        reactor_detail::gIoUringTestHooks = &hooks;
        u32 seen = 0;
        for (int c = 0; c < 3; ++c) {
            const Result<IoUringBackend<32>::Completion> completion =
                ring.WaitCompletion(1000);
            CHECK(completion.error == ReactorError::None);
            CHECK(completion.value.Result == 4);
            if (completion.value.UserData == 0x101u) {
                seen |= 1u;
            } else if (completion.value.UserData == 0x102u) {
                seen |= 2u;
            } else if (completion.value.UserData == 0x103u) {
                seen |= 4u;
            }
        }
        reactor_detail::gIoUringTestHooks = nullptr;
        CHECK(seen == 7u);
        CHECK(std::memcmp(b0, "AAAA", 4) == 0);
        CHECK(std::memcmp(b1, "BBBB", 4) == 0);
        CHECK(ring.Close() == ReactorError::None);
        for (int p = 0; p < 3; ++p) {
            (void)::close(pipes[p][0]);
            (void)::close(pipes[p][1]);
        }
    }
    {
        int pipeFds[2] = {-1, -1};
        CHECK(::pipe(pipeFds) == 0);
        IoUringBackend<16> ring;
        CHECK(ring.Init() == ReactorError::None);
        CHECK(!ring.UsingFallback());
        Event events[4];
        CHECK(ring.Add(pipeFds[0], Interest::Readable, ReactorToken(42)) ==
              ReactorError::None);
        const char byte = 'a';
        CHECK(::write(pipeFds[1], &byte, 1) == 1);
        Result<ReadyEvents> ready = ring.Wait(Span<Event>(events, 4), 1000);
        CHECK(ready.error == ReactorError::None);
        CHECK(ready.value.Count == 1);
        CHECK(ready.value[0].Token.UserData == 42);
        char drain = 0;
        CHECK(::read(pipeFds[0], &drain, 1) == 1);
        bool failOnce = false;
        reactor_detail::IoUringTestHooks hooks{};
        hooks.Context = &failOnce;
        hooks.FailQueuePollAdd = &HookFailPollAddOnce;
        reactor_detail::gIoUringTestHooks = &hooks;
        ready = ring.Wait(Span<Event>(events, 4), 100);
        reactor_detail::gIoUringTestHooks = nullptr;
        CHECK(ready.error == ReactorError::Busy);
        CHECK(::write(pipeFds[1], &byte, 1) == 1);
        ready = ring.Wait(Span<Event>(events, 4), 1000);
        CHECK(ready.error == ReactorError::None);
        CHECK(ready.value.Count == 1);
        CHECK(ready.value[0].Token.UserData == 42);
        CHECK(ring.Close() == ReactorError::None);
        (void)::close(pipeFds[0]);
        (void)::close(pipeFds[1]);
    }
    std::printf("[ OK ] io_uring partial/zero submit and rearm retry\n");
}

void TestBackendFallbackReporting() {
    if (std::strcmp(BestReactorBackend::Name(), "io_uring") != 0) {
        std::printf("[SKIP] io_uring fallback reporting (non-io_uring platform)\n");
        return;
    }
    EchoCtx context;
    ServerConfig config = BaseConfig(1, 16);
    config.Context = &context;
    reactor_detail::IoUringTestHooks hooks{};
    hooks.Setup = &HookSetupEperm;
    reactor_detail::gIoUringTestHooks = &hooks;
    const ReactorBackendKind detected = DetectBestBackend();
    HighloadServer<EchoCtxHandler, BestReactorBackend> server(config);
    const ReactorError startError = server.Start();
    bool worked = false;
    if (startError == ReactorError::None) {
        const Address target = Address::LoopbackIpv4(server.Port());
        TcpStream stream;
        if (TcpStream::Connect(target, &stream, 2000).Ok()) {
            char byte = 'q';
            if (stream.SendAll(&byte, 1, 2000).Ok() &&
                stream.RecvExact(&byte, 1, 2000).Ok() && byte == 'q') {
                worked = true;
            }
            (void)stream.Close();
        }
    }
    const bool fallback = server.BackendUsingFallback();
    const char* activeName = server.ActiveBackendName();
    reactor_detail::gIoUringTestHooks = nullptr;
    if (startError == ReactorError::None) {
        CHECK(server.Stop() == ReactorError::None);
    }
    CHECK(detected != ReactorBackendKind::IoUring);
    CHECK(startError == ReactorError::None);
    CHECK(worked);
    CHECK(fallback);
    CHECK(activeName != nullptr);
    CHECK(std::strcmp(activeName, "epoll") == 0 ||
          std::strcmp(activeName, "poll") == 0);
    std::printf("[ OK ] io_uring EPERM fallback reporting (%s)\n", activeName);
}

class FlakyEpollBackend {
public:
    static constexpr const char* Name() noexcept { return "flaky_epoll"; }
    ReactorError Init() noexcept { return Inner_.Init(); }
    ReactorError Close() noexcept { return Inner_.Close(); }
    bool IsValid() const noexcept { return Inner_.IsValid(); }
    ReactorError LastError() const noexcept { return Inner_.LastError(); }
    ReactorError Add(ReactorFd fd, Interest interest,
                     ReactorToken token) noexcept {
        return Inner_.Add(fd, interest, token);
    }
    ReactorError Modify(ReactorFd fd, Interest interest,
                        ReactorToken token) noexcept {
        return Inner_.Modify(fd, interest, token);
    }
    ReactorError Remove(ReactorFd fd) noexcept { return Inner_.Remove(fd); }
    Result<ReadyEvents> Wait(Span<Event> out, i32 timeoutMs) noexcept {
        if (failWaits_ > 0) {
            --failWaits_;
            return Result<ReadyEvents>(ReactorError::Busy);
        }
        return Inner_.Wait(out, timeoutMs);
    }
    ReactorError Wake() noexcept { return Inner_.Wake(); }
    ReactorError DrainWake() noexcept { return Inner_.DrainWake(); }
    const char* ActiveBackendName() const noexcept { return Name(); }
    bool UsingFallback() const noexcept { return false; }

private:
    EpollBackend Inner_;
    u32 failWaits_ = 3;
};

static_assert(ReactorBackend<FlakyEpollBackend>);

void TestWorkerWaitErrorResilience() {
    EchoCtx context;
    ServerConfig config = BaseConfig(1, 16);
    config.Context = &context;
    HighloadServer<EchoCtxHandler, FlakyEpollBackend> server(config);
    CHECK(server.Start() == ReactorError::None);
    const Address target = Address::LoopbackIpv4(server.Port());
    TcpStream stream;
    CHECK(TcpStream::Connect(target, &stream, 2000).Ok());
    CHECK(stream.SendAll("ok", 2, 2000).Ok());
    char reply[2] = {};
    CHECK(stream.RecvExact(reply, 2, 2000).Ok());
    CHECK(std::memcmp(reply, "ok", 2) == 0);
    CHECK(std::strcmp(server.ActiveBackendName(), "flaky_epoll") == 0);
    (void)stream.Close();
    CHECK(WaitUntil([&] { return server.Stats().Closed >= 1; }, 2000));
    CHECK(server.Stop() == ReactorError::None);
    std::printf("[ OK ] worker retries transient Wait errors\n");
}

int CountOpenFds() {
    DIR* dir = ::opendir("/proc/self/fd");
    if (dir == nullptr) {
        return -1;
    }
    int count = 0;
    for (;;) {
        struct dirent* entry = ::readdir(dir);
        if (entry == nullptr) {
            break;
        }
        if (std::strcmp(entry->d_name, ".") == 0 ||
            std::strcmp(entry->d_name, "..") == 0) {
            continue;
        }
        ++count;
    }
    (void)::closedir(dir);
    return count;
}

void TestFdCleanup() {
    const int before = CountOpenFds();
    {
        EchoCtx context;
        ServerConfig config = BaseConfig(1, 16);
        config.Context = &context;
        HighloadServer<EchoCtxHandler> server(config);
        CHECK(server.Start() == ReactorError::None);
        CHECK(server.Stop() == ReactorError::None);
    }
    {
        EchoCtx context;
        ServerConfig config = BaseConfig(1, 16);
        config.Context = &context;
        HighloadServer<EchoCtxHandler> server(config);
        CHECK(server.Start() == ReactorError::None);
        CHECK(server.Stop() == ReactorError::None);
    }
    {
        TcpListener occupied;
        CHECK(occupied.BindAndListen(Address::LoopbackIpv4(0), 8, true).Ok());
        Address local;
        CHECK(occupied.LocalAddress(&local).Ok());
        EchoCtx context;
        ServerConfig config = BaseConfig(1, 16);
        config.Context = &context;
        config.BindAddress = Address::LoopbackIpv4(local.Port());
        config.Port = local.Port();
        config.ReusePort = false;
        HighloadServer<EchoCtxHandler> server(config);
        const ReactorError error = server.Start();
        CHECK(error != ReactorError::None);
        CHECK(!server.IsRunning());
        CHECK(server.Stop() == ReactorError::None);
        (void)occupied.Close();
    }
    const int after = CountOpenFds();
    CHECK(before > 0 && after > 0);
    CHECK(after == before);
    std::printf("[ OK ] fd cleanup across start/stop/failure (%d fds)\n", after);
}

void TestThousandConnections() {
    EchoCtx context;
    ServerConfig config = BaseConfig(2, 1024);
    config.Context = &context;
    config.BufferBlockSize = 256;
    config.MaxInputBytes = 256;
    config.BufferPoolBlocks = 2200;
    HighloadServer<EchoCtxHandler> server(config);
    CHECK(server.Start() == ReactorError::None);
    const Address target = Address::LoopbackIpv4(server.Port());
    std::vector<TcpStream> clients;
    clients.reserve(1000);
    constexpr int kConnections = 1000;
    for (int i = 0; i < kConnections; ++i) {
        TcpStream stream;
        CHECK(TcpStream::Connect(target, &stream, 2000).Ok());
        const u8 value = static_cast<u8>((i * 13 + 3) & 0x7F);
        CHECK(stream.SendAll(&value, 1, 2000).Ok());
        u8 echo = 0;
        CHECK(stream.RecvExact(&echo, 1, 2000).Ok());
        CHECK(echo == value);
        clients.push_back(static_cast<TcpStream&&>(stream));
    }
    const bool activeOk = WaitUntil(
        [&] { return server.Stats().Active == static_cast<u64>(kConnections); },
        2000);
    CHECK(activeOk);
    CHECK(server.Stats().Accepted >= static_cast<u64>(kConnections));
    clients.clear();
    const bool closedOk = WaitUntil(
        [&] { return server.Stats().Active == 0 && server.Stats().Closed >=
                     static_cast<u64>(kConnections); },
        3000);
    CHECK(closedOk);
    CHECK(server.Stop() == ReactorError::None);
    std::printf("[ OK ] 1000 concurrent connections sanity\n");
}

} // namespace

int main() {
    TestBackendDetection();
    TestMultiWorkerAcceptAndEcho();
    TestExplicitBackendEcho<EpollBackend>("epoll");
    TestExplicitBackendEcho<PollBackend<1024>>("poll");
    TestKeepAliveAndMaxRequests();
    TestTimeouts();
    TestBackpressure();
    TestFrameCodecAcrossWorkers();
    TestGracefulStopRestartAndInvalidConfig();
    TestFdCleanup();
    TestThousandConnections();
    RunHalfCloseStream<BestReactorBackend>("io_uring/best");
    RunHalfCloseStream<EpollBackend>("epoll");
    RunHalfCloseStream<PollBackend<1024>>("poll");
    RunHalfCloseFrame<BestReactorBackend>("io_uring/best");
    RunHalfCloseFrame<EpollBackend>("epoll");
    RunHalfCloseFrame<PollBackend<1024>>("poll");
    RunPartialConsumePipeline<BestReactorBackend>("io_uring/best");
    RunPartialConsumePipeline<EpollBackend>("epoll");
    RunPartialConsumePipeline<PollBackend<1024>>("poll");
    TestWriteTimeout();
    TestSlowlorisAndProcessingTimeouts();
    TestOnOpenLargeSendDrain();
    TestIoUringFaultInjection();
    TestBackendFallbackReporting();
    TestWorkerWaitErrorResilience();
    std::printf("[ OK ] HighloadTest passed %d checks\n", gChecks);
    std::fflush(stdout);
    return 0;
}
