#include "core/network.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <type_traits>
#include <unistd.h>
#include <vector>

using namespace ftl::net;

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

template <typename T>
inline constexpr bool IsPolymorphicV = std::is_polymorphic_v<T>;

struct DummyHandler {
    usize OnData(WorkerContext&, Connection&, ByteSpan data) noexcept {
        return data.Length;
    }
};

static_assert(!IsPolymorphicV<Event>);
static_assert(!IsPolymorphicV<ReactorToken>);
static_assert(!IsPolymorphicV<EpollBackend>);
static_assert(!IsPolymorphicV<PollBackend<8>>);
static_assert(!IsPolymorphicV<SelectBackend<8>>);
static_assert(!IsPolymorphicV<IoUringBackend<8>>);
static_assert(!IsPolymorphicV<Connection>);
static_assert(!IsPolymorphicV<WorkerContext>);
static_assert(!IsPolymorphicV<HighloadServer<DummyHandler>>);
static_assert(ftl::IsTriviallyCopyableV<ReactorToken>);
static_assert(ftl::IsTriviallyCopyableV<Event>);
static_assert(sizeof(ReactorToken) == 8);
static_assert(sizeof(Event) == 16);
static_assert(ReactorBackend<BestReactorBackend>);
static_assert(ReactorBackend<EpollBackend>);
static_assert(ReactorBackend<PollBackend<1024>>);
static_assert(ReactorBackend<SelectBackend<1024>>);
static_assert(ReactorBackend<IoUringBackend<1024>>);
static_assert(HighloadHandler<DummyHandler>);

template <typename ReactorType>
Result<ReadyEvents> WaitWithRetry(ReactorType& reactor, ftl::span<Event> output,
                                  i32 timeoutMs) {
    const Clock::time_point start = Clock::now();
    for (;;) {
        Result<ReadyEvents> result = reactor.Wait(output, timeoutMs);
        if (result.error != ReactorError::Interrupted) {
            return result;
        }
        if (timeoutMs <= 0) {
            continue;
        }
        const i64 elapsed = ElapsedMs(start);
        if (elapsed >= static_cast<i64>(timeoutMs)) {
            return Result<ReadyEvents>(ReadyEvents(output, 0));
        }
        const i64 remaining = static_cast<i64>(timeoutMs) - elapsed;
        timeoutMs = static_cast<i32>(remaining > 0 ? remaining : 1);
    }
}

template <typename Backend>
void TestReactorBackend(const char* name) {
    Reactor<Backend> reactor;
    if (!reactor.IsValid()) {
        std::printf("[SKIP] reactor backend %s unavailable\n", name);
        return;
    }
    Event events[8];
    const ftl::span<Event> output(events, 8);

    const Result<ReadyEvents> emptyResult =
        reactor.Wait(ftl::span<Event>(), 10);
    CHECK(!emptyResult);
    CHECK(emptyResult.error == ReactorError::InvalidArgument);

    const Clock::time_point start = Clock::now();
    Result<ReadyEvents> result = WaitWithRetry(reactor, output, 20);
    CHECK(result.error == ReactorError::None);
    CHECK(result.value.Count == 0);
    CHECK(ElapsedMs(start) >= 5);

    int pipeFds[2] = {-1, -1};
    CHECK(::pipe(pipeFds) == 0);
    CHECK(reactor.Add(pipeFds[0], Interest::Readable, ReactorToken(100)) ==
          ReactorError::None);
    CHECK(reactor.Add(pipeFds[0], Interest::Readable, ReactorToken(101)) ==
          ReactorError::AlreadyExists);
    CHECK(reactor.Add(-1, Interest::Readable, ReactorToken(102)) !=
          ReactorError::None);

    const char byte = 'x';
    CHECK(::write(pipeFds[1], &byte, 1) == 1);
    result = WaitWithRetry(reactor, output, 200);
    CHECK(result.error == ReactorError::None);
    CHECK(result.value.Count == 1);
    CHECK(result.value[0].Token.UserData == 100);
    CHECK(HasEvent(result.value[0].Ready, EventMask::Readable));
    char received = 0;
    CHECK(::read(pipeFds[0], &received, 1) == 1);
    CHECK(received == byte);

    CHECK(reactor.Modify(pipeFds[0], Interest::Readable, ReactorToken(200)) ==
          ReactorError::None);
    CHECK(::write(pipeFds[1], &byte, 1) == 1);
    result = WaitWithRetry(reactor, output, 200);
    CHECK(result.error == ReactorError::None);
    CHECK(result.value.Count == 1);
    CHECK(result.value[0].Token.UserData == 200);
    CHECK(::read(pipeFds[0], &received, 1) == 1);

    CHECK(reactor.Wake() == ReactorError::None);
    result = WaitWithRetry(reactor, output, 200);
    CHECK(result.error == ReactorError::None);
    CHECK(result.value.Count == 0);
    CHECK(reactor.DrainWake() == ReactorError::None);

    CHECK(reactor.Remove(pipeFds[0]) == ReactorError::None);
    CHECK(reactor.Remove(pipeFds[0]) != ReactorError::None);
    CHECK(reactor.Close() == ReactorError::None);
    CHECK(::close(pipeFds[0]) == 0);
    CHECK(::close(pipeFds[1]) == 0);
    std::printf("[ OK ] reactor %s (%s)\n", name, Backend::Name());
}

void TestCoreReactor() {
    CHECK(NativeReactorBackendName() != nullptr);
    CHECK(DetectBestBackend() != ReactorBackendKind::None);
    CHECK(ReactorBackendKindName(DetectBestBackend()) != nullptr);
    TestReactorBackend<EpollBackend>("epoll");
    TestReactorBackend<PollBackend<1024>>("poll");
    TestReactorBackend<SelectBackend<1024>>("select");
    TestReactorBackend<BestReactorBackend>("best");
}

void TestBufferAndCodecs() {
    BufferPool pool(256, 3);
    Buffer first = pool.Acquire();
    Buffer second = pool.Acquire();
    Buffer third = pool.Acquire();
    CHECK(first.Data() != nullptr && second.Data() != nullptr &&
          third.Data() != nullptr);
    CHECK(pool.Acquire().Data() == nullptr);
    BufferPoolCore::Stats stats = pool.GetStats();
    CHECK(stats.Allocated == 3 && stats.InUse == 3 && stats.Exhausted == 1);
    pool.Release(static_cast<Buffer&&>(first));
    stats = pool.GetStats();
    CHECK(stats.InUse == 2 && stats.Cached == 1);
    Buffer reused = pool.Acquire();
    CHECK(reused.Data() != nullptr);
    stats = pool.GetStats();
    CHECK(stats.Hits == 1 && stats.InUse == 3);
    pool.Release(static_cast<Buffer&&>(reused));
    pool.Release(static_cast<Buffer&&>(second));
    pool.Release(static_cast<Buffer&&>(third));
    stats = pool.GetStats();
    CHECK(stats.InUse == 0 && stats.Cached == 3);

    Buffer buffer;
    CHECK(buffer.Append("hello", 5));
    CHECK(buffer.Size() == 5 && buffer.View().Length == 5);
    CHECK(buffer.Consume(2));
    CHECK(buffer.Size() == 3);
    CHECK(std::memcmp(buffer.Data(), "llo", 3) == 0);
    CHECK(buffer.Append(buffer.View()));
    CHECK(buffer.Size() == 6);
    CHECK(std::memcmp(buffer.Data(), "llollo", 6) == 0);

    u8 storage[64] = {};
    ByteWriter writer(MutableByteSpan(storage, sizeof(storage)), Endian::Big);
    CHECK(writer.WriteU16(0x1234));
    CHECK(writer.WriteU32(0x89ABCDEFu));
    CHECK(writer.WriteU64(0x0102030405060708ull));
    CHECK(writer.WriteBytes("ok", 2));
    CHECK(writer.Written() == 16);
    ByteReader reader(ByteSpan(storage, writer.Written()), Endian::Big);
    u16 u16Value = 0;
    u32 u32Value = 0;
    u64 u64Value = 0;
    CHECK(reader.ReadU16(&u16Value) && u16Value == 0x1234);
    CHECK(reader.ReadU32(&u32Value) && u32Value == 0x89ABCDEFu);
    CHECK(reader.ReadU64(&u64Value) && u64Value == 0x0102030405060708ull);
    char text[3] = {};
    CHECK(reader.ReadBytes(text, 2));
    CHECK(text[0] == 'o' && text[1] == 'k');
    CHECK(reader.Empty());
    CHECK(!reader.ReadU16(&u16Value));

    u8 wire[128] = {};
    usize written = 0;
    const u8 payload[5] = {1, 2, 3, 4, 5};
    CHECK(EncodeFrame(42, 7, ByteSpan(payload, sizeof(payload)),
                      MutableByteSpan(wire, sizeof(wire)), &written, 64) ==
          NetError::None);
    CHECK(written == detail::kFrameHeaderSize + sizeof(payload));
    FrameView view{};
    usize consumed = 0;
    CHECK(TryDecodeFrame(ByteSpan(wire, written), &view, &consumed, 64) ==
          NetError::None);
    CHECK(consumed == written);
    CHECK(view.Type == 42 && view.Flags == 7 &&
          view.Payload.Length == sizeof(payload));
    CHECK(view.Payload.Data == wire + detail::kFrameHeaderSize);
    CHECK(std::memcmp(view.Payload.Data, payload, sizeof(payload)) == 0);

    u8 badChecksum[128];
    std::memcpy(badChecksum, wire, written);
    badChecksum[written - 1] = static_cast<u8>(badChecksum[written - 1] ^ 0xFFu);
    CHECK(TryDecodeFrame(ByteSpan(badChecksum, written), &view, &consumed, 64) ==
          NetError::ChecksumMismatch);
    CHECK(TryDecodeFrame(ByteSpan(wire, 4), &view, &consumed, 64) ==
          NetError::NeedMoreData);
    u8 badMagic[128];
    std::memcpy(badMagic, wire, written);
    badMagic[0] = static_cast<u8>(badMagic[0] ^ 0xFFu);
    CHECK(TryDecodeFrame(ByteSpan(badMagic, written), &view, &consumed, 64) ==
          NetError::BadMagic);

    usize secondWritten = 0;
    const u8 payloadTwo[3] = {9, 8, 7};
    CHECK(EncodeFrame(43, 1, ByteSpan(payloadTwo, sizeof(payloadTwo)),
                      MutableByteSpan(wire + written, sizeof(wire) - written),
                      &secondWritten, 64) == NetError::None);
    const usize total = written + secondWritten;
    alignas(16) u8 external[256] = {};
    FrameDecoder decoder(64);
    CHECK(decoder.BindExternal(MutableByteSpan(external, sizeof(external)), 64));
    CHECK(decoder.IsExternal());
    CHECK(decoder.Append(wire, 7) == NetError::None);
    CHECK(decoder.Append(wire + 7, total - 7) == NetError::None);
    NetError error = NetError::None;
    CHECK(decoder.NextFrame(&view, &error));
    CHECK(error == NetError::None);
    CHECK(view.Type == 42 && view.Payload.Data == external + 16);
    CHECK(std::memcmp(view.Payload.Data, payload, sizeof(payload)) == 0);
    CHECK(decoder.NextFrame(&view, &error));
    CHECK(view.Type == 43 && view.Payload.Data == external + 16 + written);
    CHECK(view.Payload.Length == sizeof(payloadTwo));
    CHECK(!decoder.NextFrame(&view, &error));
    CHECK(error == NetError::NeedMoreData);
    CHECK(decoder.Buffered() == 0);
}

void TestSocketsAndAddresses() {
    CHECK(std::strcmp(SocketErrorName(SocketError::None), "None") == 0);
    CHECK(std::strcmp(SocketErrorName(SocketError::Timeout), "Timeout") == 0);
    CHECK(GetBackendKind() != BackendKind::Custom);
    CHECK(GetBackendName() != nullptr);

    Address parsed;
    CHECK(ParseAddress("127.0.0.1:8080", &parsed));
    CHECK(parsed == Address::LoopbackIpv4(8080));
    CHECK(parsed.Port() == 8080);
    char text[64] = {};
    CHECK(parsed.Format(text, sizeof(text)));
    CHECK(std::strcmp(text, "127.0.0.1:8080") == 0);
    Address parsed6;
    CHECK(ParseAddress("[::1]:443", &parsed6));
    CHECK(parsed6 == Address::LoopbackIpv6(443));
    CHECK(parsed6.Format(text, sizeof(text)));

    TcpListener listener;
    CHECK(listener.OpenIpv4().Ok());
    CHECK(listener.SetReuseAddress(true).Ok());
    CHECK(listener.Bind(Address::LoopbackIpv4(0)).Ok());
    CHECK(listener.Listen(16).Ok());
    u16 port = 0;
    CHECK(listener.LocalPort(&port).Ok());
    CHECK(port != 0);

    TcpStream client;
    CHECK(TcpStream::Connect(Address::LoopbackIpv4(port), &client, 2000).Ok());
    CHECK(client.SetNoDelay(true).Ok());
    Address peer;
    TcpStream accepted;
    CHECK(listener.Accept(&peer, &accepted, 2000).Ok());
    CHECK(peer.Port() != 0);
    CHECK(client.SendAll("socket", 6, 2000).Ok());
    char received[8] = {};
    CHECK(accepted.RecvExact(received, 6, 2000).Ok());
    CHECK(std::strcmp(received, "socket") == 0);
    CHECK(accepted.SendAll("back", 4, 2000).Ok());
    char reply[5] = {};
    CHECK(client.RecvExact(reply, 4, 2000).Ok());
    CHECK(std::memcmp(reply, "back", 4) == 0);
    CHECK(accepted.ShutdownSend().Ok());
    char eof = 0;
    const SocketIoResult afterShutdown = client.RecvSome(&eof, 1, 2000);
    CHECK(afterShutdown.Error != SocketError::None || afterShutdown.Bytes == 0);
    CHECK(accepted.Close().Ok());
    CHECK(client.Close().Ok());
    CHECK(listener.Close().Ok());

    UdpSocket receiver;
    UdpSocket sender;
    CHECK(receiver.OpenIpv4().Ok());
    CHECK(sender.OpenIpv4().Ok());
    CHECK(receiver.Bind(Address::LoopbackIpv4(0)).Ok());
    Address receiverAddress;
    CHECK(receiver.LocalAddress(&receiverAddress).Ok());
    CHECK(sender.SendTo("udp", 3, receiverAddress, 2000).Ok());
    char datagram[8] = {};
    Address senderAddress;
    const SocketIoResult datagramResult =
        receiver.RecvFrom(datagram, sizeof(datagram), &senderAddress, 2000);
    CHECK(datagramResult.Ok() && datagramResult.Bytes == 3);
    CHECK(std::memcmp(datagram, "udp", 3) == 0);
    CHECK(senderAddress.Port() != 0);

    PollFd pollFd;
    pollFd.Handle = receiver.Native();
    pollFd.Events = PollEvent::Readable;
    i32 ready = 0;
    CHECK(Poll(&pollFd, 1, 100, &ready).Ok());
    CHECK(ready == 0);
    CHECK(sender.SendTo("x", 1, receiverAddress, 2000).Ok());
    CHECK(Poll(&pollFd, 1, 1000, &ready).Ok());
    CHECK(ready == 1 && HasEvent(pollFd.Revents, PollEvent::Readable));
    CHECK(sender.Close().Ok());
    CHECK(receiver.Close().Ok());
}

struct EchoCtx {
    std::atomic<u64> workerAccepts[4];
    std::atomic<u64> closes{0};
    std::atomic<int> lastReason{0};

    EchoCtx() {
        for (int i = 0; i < 4; ++i) {
            workerAccepts[i].store(0, std::memory_order_relaxed);
        }
    }
};

struct EchoHandler {
    EchoCtx* ContextOf(WorkerContext& worker) noexcept {
        return static_cast<EchoCtx*>(worker.Config().Context);
    }
    void OnOpen(WorkerContext& worker, Connection&) noexcept {
        ContextOf(worker)->workerAccepts[worker.Id() & 3u].fetch_add(
            1, std::memory_order_relaxed);
    }
    usize OnData(WorkerContext& worker, Connection& conn,
                 ByteSpan data) noexcept {
        (void)worker;
        conn.MarkRequestComplete();
        (void)conn.Send(data);
        return data.Length;
    }
    void OnClose(WorkerContext& worker, Connection&, CloseReason reason) noexcept {
        EchoCtx* context = ContextOf(worker);
        context->closes.fetch_add(1, std::memory_order_relaxed);
        context->lastReason.store(static_cast<int>(reason),
                                  std::memory_order_relaxed);
    }
    void OnReject(WorkerContext& worker, Socket& socket) noexcept {
        (void)worker;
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
    config.MaxInputBytes = 512;
    config.MaxOutputBytes = 4096;
    config.TcpNoDelay = true;
    config.ReusePort = true;
    return config;
}

void TestMultiWorkerEcho() {
    EchoCtx context;
    ServerConfig config = BaseConfig(2, 128);
    config.Context = &context;
    HighloadServer<EchoHandler> server(config);
    CHECK(server.WorkerCount() == 2);
    CHECK(server.Start() == ReactorError::None);
    CHECK(server.IsRunning());
    CHECK(server.Port() != 0);
    CHECK(server.ActiveBackendName() != nullptr);

    const Address target = Address::LoopbackIpv4(server.Port());
    constexpr int kConnections = 128;
    for (int i = 0; i < kConnections; ++i) {
        TcpStream stream;
        CHECK(TcpStream::Connect(target, &stream, 2000).Ok());
        const u8 sendByte = static_cast<u8>((i * 7 + 1) & 0xFF);
        CHECK(stream.SendAll(&sendByte, 1, 2000).Ok());
        u8 received = 0;
        CHECK(stream.RecvExact(&received, 1, 2000).Ok());
        CHECK(received == sendByte);
        CHECK(stream.Close().Ok());
    }
    CHECK(WaitUntil([&] {
        return server.Stats().Closed >= static_cast<u64>(kConnections) &&
               server.Stats().Active == 0;
    }, 5000));
    const ServerStats stats = server.Stats();
    CHECK(stats.Accepted >= static_cast<u64>(kConnections));
    CHECK(stats.Requests >= static_cast<u64>(kConnections));
    CHECK(stats.BytesRead >= static_cast<u64>(kConnections));
    CHECK(stats.BytesWritten >= static_cast<u64>(kConnections));
    CHECK(stats.Workers == 2);
    CHECK(context.workerAccepts[0].load() > 0);
    CHECK(context.workerAccepts[1].load() > 0);
    CHECK(server.WorkerStatsFor(0).Accepted > 0);
    CHECK(server.WorkerStatsFor(1).Accepted > 0);
    CHECK(server.WakeWorker(0) == ReactorError::None);
    CHECK(server.WakeAll() == ReactorError::None);
    CHECK(server.Stop() == ReactorError::None);
    CHECK(!server.IsRunning());
    CHECK(server.Stats().Workers == 2);
    std::printf("[ OK ] multi-worker echo %llu/%llu workers\n",
                static_cast<unsigned long long>(context.workerAccepts[0].load()),
                static_cast<unsigned long long>(context.workerAccepts[1].load()));
}

template <typename Backend>
void TestExplicitBackend(const char* name) {
    EchoCtx context;
    ServerConfig config = BaseConfig(1, 16);
    config.Context = &context;
    HighloadServer<EchoHandler, Backend> server(config);
    CHECK(server.Start() == ReactorError::None);
    const Address target = Address::LoopbackIpv4(server.Port());
    for (int i = 0; i < 8; ++i) {
        TcpStream stream;
        CHECK(TcpStream::Connect(target, &stream, 2000).Ok());
        CHECK(stream.SendAll("ping", 4, 2000).Ok());
        char reply[4] = {};
        CHECK(stream.RecvExact(reply, 4, 2000).Ok());
        CHECK(std::memcmp(reply, "ping", 4) == 0);
        (void)stream.Close();
    }
    CHECK(WaitUntil([&] { return server.Stats().Closed >= 8; }, 3000));
    CHECK(server.Stop() == ReactorError::None);
    std::printf("[ OK ] explicit backend echo %s\n", name);
}

struct LineCtx {
    std::atomic<u64> lines{0};
    std::atomic<u64> closes{0};
    std::atomic<int> lastReason{0};
};

struct LineHandler {
    LineCtx* ContextOf(WorkerContext& worker) noexcept {
        return static_cast<LineCtx*>(worker.Config().Context);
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
        const usize consumed = end + 1;
        ContextOf(worker)->lines.fetch_add(1, std::memory_order_relaxed);
        conn.MarkRequestComplete();
        (void)conn.Send(ByteSpan(data.Data, consumed));
        return consumed;
    }
    void OnClose(WorkerContext& worker, Connection&, CloseReason reason) noexcept {
        LineCtx* context = ContextOf(worker);
        context->closes.fetch_add(1, std::memory_order_relaxed);
        context->lastReason.store(static_cast<int>(reason),
                                  std::memory_order_relaxed);
    }
};

void TestKeepAliveHalfCloseAndPartialConsume() {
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
            CHECK(reply[0] == 'q' && reply[1] == '\n');
        }
        char extra = 0;
        const SocketIoResult closed = stream.RecvSome(&extra, 1, 1000);
        CHECK(closed.Error != SocketError::None || closed.Bytes == 0);
        CHECK(WaitUntil([&] { return context.closes.load() >= 1; }, 2000));
        CHECK(context.lastReason.load() ==
              static_cast<int>(CloseReason::LocalClose));
        CHECK(server.Stats().Requests == 3);
        CHECK(server.Stop() == ReactorError::None);
    }
    {
        LineCtx context;
        ServerConfig config = BaseConfig(1, 16);
        config.Context = &context;
        HighloadServer<LineHandler> server(config);
        CHECK(server.Start() == ReactorError::None);
        const Address target = Address::LoopbackIpv4(server.Port());
        TcpStream stream;
        CHECK(TcpStream::Connect(target, &stream, 2000).Ok());
        CHECK(stream.SetNoDelay(true).Ok());
        CHECK(stream.SendAll("part", 4, 2000).Ok());
        CHECK(WaitUntil([&] { return server.Stats().BytesRead >= 4; }, 2000));
        CHECK(stream.SendAll("ial\n", 4, 2000).Ok());
        char reply[8] = {};
        CHECK(stream.RecvExact(reply, 8, 2000).Ok());
        CHECK(std::memcmp(reply, "partial\n", 8) == 0);
        CHECK(context.lines.load() == 1);
        CHECK(stream.ShutdownSend().Ok());
        char extra = 0;
        const SocketIoResult after = stream.RecvSome(&extra, 1, 2000);
        CHECK(after.Error != SocketError::None || after.Bytes == 0);
        CHECK(WaitUntil([&] { return context.closes.load() >= 1; }, 2000));
        CHECK(context.lastReason.load() ==
              static_cast<int>(CloseReason::PeerClosed));
        CHECK(server.Stop() == ReactorError::None);
    }
    std::printf("[ OK ] keepalive max-requests, partial consume, half-close\n");
}

struct PhaseCtx {
    std::atomic<u64> closes{0};
    std::atomic<int> lastReason{0};
};

struct PhaseHandler {
    PhaseCtx* ContextOf(WorkerContext& worker) noexcept {
        return static_cast<PhaseCtx*>(worker.Config().Context);
    }
    void OnOpen(WorkerContext& worker, Connection& conn) noexcept {
        if (worker.Config().HeaderTimeoutMs == 0) {
            conn.SetPhase(ConnectionPhase::Idle);
        }
    }
    usize OnData(WorkerContext& worker, Connection& conn,
                 ByteSpan data) noexcept {
        (void)worker;
        if (data.Length > 0 && data.Data[0] == 'H') {
            conn.SetPhase(ConnectionPhase::Body);
            return 1;
        }
        return data.Length;
    }
    void OnClose(WorkerContext& worker, Connection&, CloseReason reason) noexcept {
        PhaseCtx* context = ContextOf(worker);
        context->closes.fetch_add(1, std::memory_order_relaxed);
        context->lastReason.store(static_cast<int>(reason),
                                  std::memory_order_relaxed);
    }
};

void TestTimeouts() {
    {
        LineCtx context;
        ServerConfig config = BaseConfig(1, 16);
        config.Context = &context;
        config.HeaderTimeoutMs = 160;
        HighloadServer<LineHandler> server(config);
        CHECK(server.Start() == ReactorError::None);
        TcpStream stream;
        CHECK(TcpStream::Connect(Address::LoopbackIpv4(server.Port()), &stream,
                                 2000).Ok());
        const Clock::time_point start = Clock::now();
        CHECK(stream.SendAll("slow", 4, 2000).Ok());
        char byte = 0;
        const SocketIoResult closed = stream.RecvSome(&byte, 1, 2000);
        const i64 elapsed = ElapsedMs(start);
        CHECK(closed.Error != SocketError::None || closed.Bytes == 0);
        CHECK(elapsed >= 80 && elapsed < 1500);
        CHECK(WaitUntil([&] { return context.closes.load() >= 1; }, 2000));
        CHECK(context.lastReason.load() ==
              static_cast<int>(CloseReason::HeaderTimeout));
        CHECK(server.Stats().Timeouts >= 1);
        CHECK(server.Stop() == ReactorError::None);
    }
    {
        PhaseCtx context;
        ServerConfig config = BaseConfig(1, 16);
        config.Context = &context;
        config.HeaderTimeoutMs = 0;
        config.BodyTimeoutMs = 120;
        HighloadServer<PhaseHandler> server(config);
        CHECK(server.Start() == ReactorError::None);
        TcpStream stream;
        CHECK(TcpStream::Connect(Address::LoopbackIpv4(server.Port()), &stream,
                                 2000).Ok());
        const Clock::time_point start = Clock::now();
        CHECK(stream.SendAll("H", 1, 2000).Ok());
        char byte = 0;
        const SocketIoResult closed = stream.RecvSome(&byte, 1, 2000);
        const i64 elapsed = ElapsedMs(start);
        CHECK(closed.Error != SocketError::None || closed.Bytes == 0);
        CHECK(elapsed >= 60 && elapsed < 1500);
        CHECK(WaitUntil([&] { return context.closes.load() >= 1; }, 2000));
        CHECK(context.lastReason.load() ==
              static_cast<int>(CloseReason::BodyTimeout));
        CHECK(server.Stats().Timeouts >= 1);
        CHECK(server.Stop() == ReactorError::None);
    }
    {
        PhaseCtx context;
        ServerConfig config = BaseConfig(1, 16);
        config.Context = &context;
        config.HeaderTimeoutMs = 0;
        config.IdleTimeoutMs = 100;
        HighloadServer<PhaseHandler> server(config);
        CHECK(server.Start() == ReactorError::None);
        TcpStream stream;
        CHECK(TcpStream::Connect(Address::LoopbackIpv4(server.Port()), &stream,
                                 2000).Ok());
        char byte = 0;
        const SocketIoResult closed = stream.RecvSome(&byte, 1, 2000);
        CHECK(closed.Error != SocketError::None || closed.Bytes == 0);
        CHECK(WaitUntil([&] { return context.closes.load() >= 1; }, 2000));
        CHECK(context.lastReason.load() ==
              static_cast<int>(CloseReason::IdleTimeout));
        CHECK(server.Stop() == ReactorError::None);
    }
    std::printf("[ OK ] header/body/idle timeouts\n");
}

struct FloodCtx {
    std::atomic<u64> closes{0};
    std::atomic<int> lastReason{0};
};

struct FloodHandler {
    FloodCtx* ContextOf(WorkerContext& worker) noexcept {
        return static_cast<FloodCtx*>(worker.Config().Context);
    }
    usize OnData(WorkerContext& worker, Connection& conn,
                 ByteSpan data) noexcept {
        (void)worker;
        u8 payload[256];
        for (usize i = 0; i < sizeof(payload); ++i) {
            payload[i] = static_cast<u8>(i);
        }
        (void)conn.Send(ByteSpan(payload, sizeof(payload)));
        return data.Length;
    }
    void OnClose(WorkerContext& worker, Connection&, CloseReason reason) noexcept {
        FloodCtx* context = ContextOf(worker);
        context->closes.fetch_add(1, std::memory_order_relaxed);
        context->lastReason.store(static_cast<int>(reason),
                                  std::memory_order_relaxed);
    }
};

void TestBackpressure() {
    FloodCtx context;
    ServerConfig config = BaseConfig(1, 16);
    config.Context = &context;
    config.MaxOutputBytes = 64;
    HighloadServer<FloodHandler> server(config);
    CHECK(server.Start() == ReactorError::None);
    TcpStream stream;
    CHECK(TcpStream::Connect(Address::LoopbackIpv4(server.Port()), &stream,
                             2000).Ok());
    CHECK(stream.SendAll("go", 2, 2000).Ok());
    char buffer[64] = {};
    const SocketIoResult result = stream.RecvSome(buffer, sizeof(buffer), 1000);
    CHECK(result.Error != SocketError::None || result.Bytes == 0);
    CHECK(WaitUntil([&] { return context.closes.load() >= 1; }, 2000));
    CHECK(context.lastReason.load() ==
          static_cast<int>(CloseReason::OutputBackpressure));
    CHECK(server.Stats().BackpressureHits >= 1);
    CHECK(server.Stop() == ReactorError::None);
    std::printf("[ OK ] output backpressure close\n");
}

struct FrameCtx {
    std::atomic<u64> frames{0};
    std::atomic<u64> closes{0};
    std::atomic<int> lastReason{0};
};

struct FrameHandler {
    FrameCtx* ContextOf(WorkerContext& worker) noexcept {
        return static_cast<FrameCtx*>(worker.Config().Context);
    }
    void OnFrame(WorkerContext& worker, Connection& conn,
                 const FrameView& frame) noexcept {
        ContextOf(worker)->frames.fetch_add(1, std::memory_order_relaxed);
        (void)conn.SendFrame(frame.Type, frame.Flags, frame.Payload);
    }
    void OnClose(WorkerContext& worker, Connection&, CloseReason reason) noexcept {
        FrameCtx* context = ContextOf(worker);
        context->closes.fetch_add(1, std::memory_order_relaxed);
        context->lastReason.store(static_cast<int>(reason),
                                  std::memory_order_relaxed);
    }
};

void TestFrameServer() {
    FrameCtx context;
    ServerConfig config = BaseConfig(2, 32);
    config.Context = &context;
    config.BufferBlockSize = 1024;
    config.MaxInputBytes = 1024;
    config.MaxOutputBytes = 8192;
    config.EnableFrameCodec = true;
    config.MaxFramePayload = 512;
    HighloadServer<FrameHandler> server(config);
    CHECK(server.Start() == ReactorError::None);
    const Address target = Address::LoopbackIpv4(server.Port());
    for (int c = 0; c < 16; ++c) {
        TcpStream stream;
        CHECK(TcpStream::Connect(target, &stream, 2000).Ok());
        const u16 type = static_cast<u16>(20 + c);
        u8 payload[32];
        for (usize i = 0; i < sizeof(payload); ++i) {
            payload[i] = static_cast<u8>((i + type) & 0xFF);
        }
        u8 wire[128] = {};
        usize written = 0;
        CHECK(EncodeFrame(type, static_cast<u8>(c & 0x7F),
                          ByteSpan(payload, sizeof(payload)),
                          MutableByteSpan(wire, sizeof(wire)), &written, 512) ==
              NetError::None);
        CHECK(stream.SendAll(wire, 5, 2000).Ok());
        CHECK(stream.SendAll(wire + 5, written - 5, 2000).Ok());
        u8 echoed[128] = {};
        CHECK(stream.RecvExact(echoed, written, 2000).Ok());
        FrameView view{};
        usize consumed = 0;
        CHECK(TryDecodeFrame(ByteSpan(echoed, written), &view, &consumed, 512) ==
              NetError::None);
        CHECK(view.Type == type);
        CHECK(view.Flags == static_cast<u8>(c & 0x7F));
        CHECK(view.Payload.Length == sizeof(payload));
        CHECK(std::memcmp(view.Payload.Data, payload, sizeof(payload)) == 0);
        (void)stream.Close();
    }
    CHECK(WaitUntil([&] { return context.frames.load() == 16; }, 3000));
    CHECK(WaitUntil([&] { return server.Stats().Closed >= 16; }, 3000));
    CHECK(server.Stats().Requests >= 16);

    TcpStream badClient;
    CHECK(TcpStream::Connect(target, &badClient, 2000).Ok());
    u8 payload[2] = {1, 2};
    u8 wire[64] = {};
    usize written = 0;
    CHECK(EncodeFrame(5, 0, ByteSpan(payload, sizeof(payload)),
                      MutableByteSpan(wire, sizeof(wire)), &written, 512) ==
          NetError::None);
    wire[written - 1] = static_cast<u8>(wire[written - 1] ^ 0xFFu);
    CHECK(badClient.SendAll(wire, written, 2000).Ok());
    char byte = 0;
    const SocketIoResult closed = badClient.RecvSome(&byte, 1, 1000);
    CHECK(closed.Error != SocketError::None || closed.Bytes == 0);
    CHECK(WaitUntil([&] { return context.lastReason.load() ==
                                 static_cast<int>(CloseReason::FrameError); },
                    2000));
    CHECK(server.Stop() == ReactorError::None);
    std::printf("[ OK ] frame codec server + malformed frame close\n");
}

void TestThousandConnections() {
    EchoCtx context;
    ServerConfig config = BaseConfig(2, 1024);
    config.Context = &context;
    config.BufferBlockSize = 256;
    config.MaxInputBytes = 256;
    config.MaxOutputBytes = 1024;
    config.BufferPoolBlocks = 2200;
    HighloadServer<EchoHandler> server(config);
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
    CHECK(WaitUntil([&] {
        return server.Stats().Active == static_cast<u64>(kConnections);
    }, 3000));
    CHECK(server.Stats().Accepted >= static_cast<u64>(kConnections));
    clients.clear();
    CHECK(WaitUntil([&] {
        const ServerStats stats = server.Stats();
        return stats.Active == 0 &&
               stats.Closed >= static_cast<u64>(kConnections);
    }, 5000));
    CHECK(server.Stop() == ReactorError::None);
    std::printf("[ OK ] %d concurrent connections\n", kConnections);
}

} // namespace

int main() {
    TestCoreReactor();
    TestBufferAndCodecs();
    TestSocketsAndAddresses();
    TestMultiWorkerEcho();
    TestExplicitBackend<EpollBackend>("epoll");
    TestExplicitBackend<PollBackend<1024>>("poll");
    TestExplicitBackend<SelectBackend<1024>>("select");
    TestKeepAliveHalfCloseAndPartialConsume();
    TestTimeouts();
    TestBackpressure();
    TestFrameServer();
    TestThousandConnections();
    std::printf("[ OK ] CoreNetworkTest checks=%d\n", gChecks);
    return 0;
}
