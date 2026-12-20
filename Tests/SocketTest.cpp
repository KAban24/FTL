#include "network.hpp"
#include <utility>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

using namespace ftl::sf;
using namespace ftl::sf::net;

namespace {

std::atomic<int> gChecks{0};

#define CHECK(condition)                                                        \
    do {                                                                        \
        gChecks.fetch_add(1, std::memory_order_relaxed);                       \
        if (!(condition)) {                                                     \
            std::fprintf(stderr, "CHECK failed %s:%d: %s\n", __FILE__, __LINE__, \
                         #condition);                                           \
            std::abort();                                                       \
        }                                                                       \
    } while (false)

i32 ElapsedMs(std::chrono::steady_clock::time_point start) noexcept {
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now() - start)
                             .count();
    return static_cast<i32>(elapsed);
}

void TestAddress() {
    Address invalid;
    CHECK(!invalid.Valid());
    CHECK(invalid.Family() == AddressFamily::Unspecified);
    CHECK(invalid.NativeFamily() == AF_UNSPEC);
    CHECK(invalid.AddressSize() == 0);
    CHECK(invalid.NativeSize() == 0);
    char small[4];
    CHECK(!invalid.Format(small, sizeof(small)));
    CHECK(!invalid.SetPort(80));
    CHECK(invalid.ToString().Length == 0);

    Address any4 = Address::AnyIpv4(8080);
    CHECK(any4.Valid());
    CHECK(any4.IsIpv4());
    CHECK(!any4.IsIpv6());
    CHECK(any4.Port() == 8080);
    CHECK(any4.IsAny());
    CHECK(!any4.IsLoopback());
    CHECK(any4.Family() == AddressFamily::Ipv4);
    CHECK(any4.NativeFamily() == AF_INET);
    CHECK(any4.AddressSize() == 4);
    CHECK(any4.NativeSize() == static_cast<SocketLength>(sizeof(sockaddr_in)));
    CHECK(any4.ToString().Length > 0);
    CHECK(std::strcmp(any4.ToString().CStr(), "0.0.0.0:8080") == 0);

    Address loop4 = Address::LoopbackIpv4(1234);
    CHECK(loop4.IsLoopback());
    CHECK(!loop4.IsAny());
    CHECK(loop4.AddressBytes()[0] == 127);
    CHECK(loop4.AddressBytes()[1] == 0);
    CHECK(loop4.AddressBytes()[2] == 0);
    CHECK(loop4.AddressBytes()[3] == 1);
    CHECK(std::strcmp(loop4.ToString().CStr(), "127.0.0.1:1234") == 0);
    CHECK(loop4 == Address::Loopback(AddressFamily::Ipv4, 1234));
    CHECK(loop4 != any4);

    Address any6 = Address::AnyIpv6(0);
    CHECK(any6.IsIpv6());
    CHECK(any6.IsAny());
    CHECK(!any6.IsLoopback());
    CHECK(any6.AddressSize() == 16);
    CHECK(std::strcmp(any6.ToString().CStr(), "[::]:0") == 0);

    Address loop6 = Address::LoopbackIpv6(443);
    CHECK(loop6.IsLoopback());
    CHECK(!loop6.IsAny());
    CHECK(std::strcmp(loop6.ToString().CStr(), "[::1]:443") == 0);
    CHECK(loop6 == Address::Loopback(AddressFamily::Ipv6, 443));
    CHECK(!loop6.SetPort(0) || loop6.Port() == 0);
    CHECK(loop6.SetScopeId(7));
    CHECK(loop6.ScopeId() == 7);
    CHECK(!loop4.SetScopeId(9));

    Address parsed;
    CHECK(ParseIpv4("127.0.0.1", &parsed, 443));
    CHECK(parsed == Address::LoopbackIpv4(443));
    CHECK(ParseIpv4("0.0.0.0", &parsed, 0));
    CHECK(parsed == Address::AnyIpv4(0));
    CHECK(ParseIpv4("192.168.1.255", &parsed, 65535));
    CHECK(parsed.AddressBytes()[0] == 192);
    CHECK(parsed.AddressBytes()[1] == 168);
    CHECK(parsed.AddressBytes()[2] == 1);
    CHECK(parsed.AddressBytes()[3] == 255);
    CHECK(parsed.Port() == 65535);
    CHECK(ParseIpv4("255.255.255.255", &parsed, 1));
    CHECK(parsed.AddressBytes()[0] == 255);
    CHECK(parsed.AddressBytes()[3] == 255);

    CHECK(!ParseIpv4(nullptr, &parsed, 0));
    CHECK(!ParseIpv4("127.0.0.1", nullptr, 0));
    CHECK(!ParseIpv4("", &parsed, 0));
    CHECK(!ParseIpv4("1.2.3", &parsed, 0));
    CHECK(!ParseIpv4("1.2.3.4.5", &parsed, 0));
    CHECK(!ParseIpv4("256.1.1.1", &parsed, 0));
    CHECK(!ParseIpv4("1.2.3.-1", &parsed, 0));
    CHECK(!ParseIpv4("1.2.3.4:80", &parsed, 0));
    CHECK(!ParseIpv4(" 1.2.3.4", &parsed, 0));
    CHECK(!ParseIpv4("1.2.3.4 ", &parsed, 0));
    CHECK(!ParseIpv4("1..2.3", &parsed, 0));
    CHECK(!ParseIpv4("01.2.3.4", &parsed, 0));
    CHECK(!ParseIpv4("1.2.3.4abc", &parsed, 0));
    CHECK(!ParseIpv4("1.2.3.1000", &parsed, 0));

    CHECK(ParseIpv6("::", &parsed, 0));
    CHECK(parsed == Address::AnyIpv6(0));
    CHECK(ParseIpv6("::1", &parsed, 8080));
    CHECK(parsed == Address::LoopbackIpv6(8080));
    CHECK(ParseIpv6("2001:db8::1", &parsed, 80));
    CHECK(std::strcmp(parsed.ToString().CStr(), "[2001:db8::1]:80") == 0);
    const u8* v6 = parsed.AddressBytes();
    CHECK(v6[0] == 0x20 && v6[1] == 0x01 && v6[2] == 0x0d && v6[3] == 0xb8);
    CHECK(v6[15] == 0x01);
    CHECK(ParseIpv6("2001:0db8:0000:0000:0000:ff00:0042:8329", &parsed, 1));
    CHECK(std::strcmp(parsed.ToString().CStr(),
                      "[2001:db8::ff00:42:8329]:1") == 0);
    CHECK(ParseIpv6("::ffff:192.0.2.128", &parsed, 0));
    CHECK(parsed.AddressBytes()[10] == 0xff);
    CHECK(parsed.AddressBytes()[11] == 0xff);
    CHECK(parsed.AddressBytes()[12] == 192);
    CHECK(parsed.AddressBytes()[13] == 0);
    CHECK(parsed.AddressBytes()[14] == 2);
    CHECK(parsed.AddressBytes()[15] == 128);
    CHECK(std::strcmp(parsed.ToString().CStr(), "[::ffff:c000:280]:0") == 0);
    CHECK(ParseIpv6("1::", &parsed, 0));
    CHECK(std::strcmp(parsed.ToString().CStr(), "[1::]:0") == 0);
    CHECK(ParseIpv6("1:2:3:4:5:6:7:8", &parsed, 0));
    CHECK(std::strcmp(parsed.ToString().CStr(), "[1:2:3:4:5:6:7:8]:0") == 0);
    CHECK(ParseIpv6("fe80::1", &parsed, 0));
    CHECK(parsed.AddressBytes()[0] == 0xfe);
    CHECK(parsed.AddressBytes()[1] == 0x80);

    CHECK(!ParseIpv6(nullptr, &parsed, 0));
    CHECK(!ParseIpv6("::1", nullptr, 0));
    CHECK(!ParseIpv6("", &parsed, 0));
    CHECK(!ParseIpv6(":", &parsed, 0));
    CHECK(!ParseIpv6(":::", &parsed, 0));
    CHECK(!ParseIpv6("1::2::3", &parsed, 0));
    CHECK(!ParseIpv6("1:2:3:4:5:6:7", &parsed, 0));
    CHECK(!ParseIpv6("1:2:3:4:5:6:7:8:9", &parsed, 0));
    CHECK(!ParseIpv6("1:2:3:4:5:6:7:8::", &parsed, 0));
    CHECK(!ParseIpv6("::1:2:3:4:5:6:7:8", &parsed, 0));
    CHECK(!ParseIpv6("gggg::1", &parsed, 0));
    CHECK(!ParseIpv6("12345::1", &parsed, 0));
    CHECK(!ParseIpv6("1:2:3:4:5:6:7:8:", &parsed, 0));
    CHECK(!ParseIpv6(":1", &parsed, 0));
    CHECK(!ParseIpv6("1:", &parsed, 0));
    CHECK(!ParseIpv6("::1%eth0", &parsed, 0));
    CHECK(!ParseIpv6("[::1]", &parsed, 0));
    CHECK(!ParseIpv6("1.2.3.4", &parsed, 0));
    CHECK(!ParseIpv6("::ffff:999.1.1.1", &parsed, 0));
    CHECK(!ParseIpv6("2001:db8::/32", &parsed, 0));

    CHECK(ParseAddress("127.0.0.1:8080", &parsed, 1));
    CHECK(parsed == Address::LoopbackIpv4(8080));
    CHECK(ParseAddress("127.0.0.1", &parsed, 80));
    CHECK(parsed == Address::LoopbackIpv4(80));
    CHECK(ParseAddress("[::1]:9000", &parsed, 1));
    CHECK(parsed == Address::LoopbackIpv6(9000));
    CHECK(ParseAddress("[2001:db8::1]", &parsed, 53));
    CHECK(parsed.IsIpv6());
    CHECK(parsed.Port() == 53);
    CHECK(ParseAddress("::1", &parsed, 443));
    CHECK(parsed == Address::LoopbackIpv6(443));
    CHECK(ParseAddress("2001:db8::5", &parsed, 0));
    CHECK(parsed.IsIpv6());
    CHECK(parsed.Port() == 0);
    CHECK(ParseAddress("127.0.0.1:65535", &parsed, 0));
    CHECK(parsed.Port() == 65535);
    CHECK(ParseAddress("127.0.0.1:0", &parsed, 99));
    CHECK(parsed.Port() == 0);

    CHECK(!ParseAddress(nullptr, &parsed, 0));
    CHECK(!ParseAddress("", &parsed, 0));
    CHECK(!ParseAddress("[::1", &parsed, 0));
    CHECK(!ParseAddress("[::1]x", &parsed, 0));
    CHECK(!ParseAddress("[::1]:", &parsed, 0));
    CHECK(!ParseAddress("[::1]:70000", &parsed, 0));
    CHECK(!ParseAddress("127.0.0.1:", &parsed, 0));
    CHECK(!ParseAddress("127.0.0.1:abc", &parsed, 0));
    CHECK(!ParseAddress("127.0.0.1:-1", &parsed, 0));
    CHECK(!ParseAddress("127.0.0.1:65536", &parsed, 0));
    CHECK(!ParseAddress(":80", &parsed, 0));
    CHECK(!ParseAddress("[127.0.0.1]:80", &parsed, 0));
    CHECK(!ParseAddress("1.2.3.4:5:6", &parsed, 0));
    CHECK(!ParseAddress("[::1]:123456", &parsed, 0));

    char buffer[64];
    CHECK(loop4.FormatIp(buffer, sizeof(buffer)));
    CHECK(std::strcmp(buffer, "127.0.0.1") == 0);
    CHECK(!loop4.FormatIp(buffer, 4));
    CHECK(!loop4.Format(nullptr, sizeof(buffer)));
    CHECK(!loop4.Format(buffer, 0));

    sockaddr_storage storage{};
    SocketLength length = 0;
    CHECK(loop4.ToSockaddr(&storage, &length));
    CHECK(length == loop4.NativeSize());
    Address roundtrip;
    CHECK(Address::FromSockaddr(reinterpret_cast<const sockaddr*>(&storage),
                                length, &roundtrip));
    CHECK(roundtrip == loop4);
    sockaddr_storage storage6{};
    SocketLength length6 = 0;
    if (FTL_SOCKET_HAS_IPV6) {
        CHECK(loop6.ToSockaddr(&storage6, &length6));
        CHECK(length6 == loop6.NativeSize());
        Address roundtrip6;
        CHECK(Address::FromSockaddr(reinterpret_cast<const sockaddr*>(&storage6),
                                    length6, &roundtrip6));
        CHECK(roundtrip6 == loop6);
        CHECK(roundtrip6.ScopeId() == 7);
    }
    sockaddr raw{};
    SocketLength rawLength = 0;
    CHECK(loop4.ToSockaddr(&raw, static_cast<SocketLength>(sizeof(raw)),
                           &rawLength));
    CHECK(rawLength == loop4.NativeSize());
    CHECK(!loop4.ToSockaddr(&raw, 1, &rawLength));
    CHECK(!Address::FromSockaddr(nullptr, 0, &roundtrip));
    CHECK(!Address::FromSockaddr(reinterpret_cast<const sockaddr*>(&storage),
                                 1, &roundtrip));
    sockaddr_storage unknown{};
    CHECK(!Address::FromSockaddr(reinterpret_cast<const sockaddr*>(&unknown),
                                 static_cast<SocketLength>(sizeof(unknown)),
                                 &roundtrip));
}

void TestBackendNames() {
    const BackendKind kind = GetBackendKind();
    CHECK(GetBackendName(kind) != nullptr);
    CHECK(GetBackendName() != nullptr);
    CHECK(std::strlen(GetBackendName()) > 0);
    CHECK(GetBackendName(BackendKind::Os) != nullptr);
    CHECK(GetBackendName(BackendKind::Winsock) != nullptr);
    CHECK(GetBackendName(BackendKind::Emscripten) != nullptr);
    CHECK(GetBackendName(BackendKind::Lwip) != nullptr);
    CHECK(GetBackendName(BackendKind::Custom) != nullptr);
    CHECK(std::strcmp(SocketErrorName(SocketError::None), "None") == 0);
    CHECK(std::strcmp(SocketErrorName(SocketError::ConnectionRefused),
                      "ConnectionRefused") == 0);
    CHECK(std::strcmp(SocketErrorName(SocketError::NotSupported),
                      "NotSupported") == 0);
}

void EchoWorker(TcpListener* listener, int clientCount,
                std::atomic<int>* handled) {
    for (int i = 0; i < clientCount; ++i) {
        Address peer;
        TcpStream stream;
        const SocketResult accepted = listener->Accept(&peer, &stream, 5000);
        CHECK(accepted.Ok());
        CHECK(peer.Valid());
        CHECK(peer.IsLoopback());
        CHECK(peer.Port() != 0);

        Address local;
        Address remote;
        CHECK(stream.LocalAddress(&local).Ok());
        CHECK(stream.PeerAddress(&remote).Ok());
        CHECK(remote == peer);
        CHECK(local.Port() != 0);

        u8 buffer[4096];
        for (;;) {
            const SocketIoResult io = stream.RecvSome(buffer, sizeof(buffer), 5000);
            if (io.Ok()) {
                CHECK(io.Bytes > 0);
                const SocketResult sent = stream.SendAll(buffer, io.Bytes, 5000);
                CHECK(sent.Ok());
                CHECK(sent.Bytes == io.Bytes);
                continue;
            }
            CHECK(io.Error == SocketError::Closed);
            break;
        }
        CHECK(stream.ShutdownSend().Ok());
        CHECK(stream.Close().Ok());
        handled->fetch_add(1, std::memory_order_relaxed);
    }
}

void TestTcpEchoMultipleClients() {
    TcpListener listener;
    CHECK(listener.OpenIpv4().Ok());
    CHECK(listener.SetReuseAddress(true).Ok());
    CHECK(listener.Bind(Address::LoopbackIpv4(0)).Ok());
    CHECK(listener.Listen(16).Ok());

    Address local;
    CHECK(listener.LocalAddress(&local).Ok());
    CHECK(local.Port() != 0);
    CHECK(local == Address::LoopbackIpv4(local.Port()));
    u16 localPort = 0;
    CHECK(listener.LocalPort(&localPort).Ok());
    CHECK(localPort == local.Port());

    std::atomic<int> handled{0};
    constexpr int kClients = 3;
    std::thread worker(EchoWorker, &listener, kClients, &handled);

    TcpStream clients[kClients];
    for (int i = 0; i < kClients; ++i) {
        const SocketResult connected =
            TcpStream::Connect(local, &clients[i], 3000);
        CHECK(connected.Ok());
        CHECK(clients[i].IsOpen());
        CHECK(clients[i].SetNoDelay(true).Ok());
    }

    for (int i = 0; i < kClients; ++i) {
        Address peer;
        CHECK(clients[i].PeerAddress(&peer).Ok());
        CHECK(peer.Port() == local.Port());
        CHECK(clients[i].LocalAddress(&peer).Ok());
        CHECK(peer.Port() != 0);
        CHECK(clients[i].SetSendTimeoutMs(4000).Ok());
        CHECK(clients[i].SetRecvTimeoutMs(4000).Ok());
        CHECK(clients[i].SendTimeoutMs() == 4000);
        CHECK(clients[i].RecvTimeoutMs() == 4000);

        u8 payload[512];
        for (usize j = 0; j < sizeof(payload); ++j) {
            payload[j] = static_cast<u8>((j * 37u + static_cast<usize>(i) * 11u) & 0xFFu);
        }
        payload[0] = 0;
        payload[1] = 0xFF;
        payload[2] = static_cast<u8>(i);

        const SocketResult sent = clients[i].SendAll(payload, sizeof(payload));
        CHECK(sent.Ok());
        CHECK(sent.Bytes == sizeof(payload));
        CHECK(clients[i].Shutdown(ShutdownMode::Send).Ok());

        u8 echoed[512];
        std::memset(echoed, 0, sizeof(echoed));
        const SocketResult received =
            clients[i].RecvExact(echoed, sizeof(echoed));
        CHECK(received.Ok());
        CHECK(received.Bytes == sizeof(echoed));
        CHECK(std::memcmp(payload, echoed, sizeof(payload)) == 0);

        CHECK(clients[i].Close().Ok());
        CHECK(clients[i].Close().Ok());
        CHECK(!clients[i].IsOpen());
    }

    worker.join();
    CHECK(handled.load() == kClients);
    CHECK(listener.Close().Ok());
    CHECK(listener.Close().Ok());
}

struct LargeWorkerResult {
    bool ok = false;
    u32 checksum = 0;
};

void LargeWorker(TcpListener* listener, usize size, LargeWorkerResult* result) {
    Address peer;
    TcpStream stream;
    const SocketResult accepted = listener->Accept(&peer, &stream, 5000);
    if (!accepted.Ok()) {
        return;
    }
    u8 buffer[4096];
    usize total = 0;
    u32 hash = 2166136261u;
    while (total < size) {
        usize chunk = size - total;
        if (chunk > sizeof(buffer)) {
            chunk = sizeof(buffer);
        }
        const SocketIoResult io = stream.RecvSome(buffer, chunk, 5000);
        if (!io.Ok() || io.Bytes == 0) {
            return;
        }
        for (usize i = 0; i < io.Bytes; ++i) {
            hash ^= static_cast<u32>(buffer[i]);
            hash *= 16777619u;
        }
        total += io.Bytes;
    }
    if (total != size) {
        return;
    }
    result->checksum = hash;
    u8 ack[4] = {
        static_cast<u8>(hash & 0xFFu),
        static_cast<u8>((hash >> 8) & 0xFFu),
        static_cast<u8>((hash >> 16) & 0xFFu),
        static_cast<u8>((hash >> 24) & 0xFFu)
    };
    const SocketResult sent = stream.SendAll(ack, sizeof(ack), 5000);
    if (!sent.Ok()) {
        return;
    }
    (void)stream.ShutdownSend();
    (void)stream.Close();
    result->ok = true;
}

void TestLargePartialIo() {
    constexpr usize kSize = 1024 * 1024;
    u8* data = static_cast<u8*>(std::malloc(kSize));
    CHECK(data != nullptr);
    u32 rng = 0x12345678u;
    u32 expectedHash = 2166136261u;
    for (usize i = 0; i < kSize; ++i) {
        rng = rng * 1664525u + 1013904223u;
        data[i] = static_cast<u8>(rng >> 24);
        expectedHash ^= static_cast<u32>(data[i]);
        expectedHash *= 16777619u;
    }

    TcpListener listener;
    CHECK(listener.BindAndListen(Address::LoopbackIpv4(0), 8).Ok());
    Address local;
    CHECK(listener.LocalAddress(&local).Ok());
    CHECK(local.Port() != 0);

    LargeWorkerResult result;
    std::thread worker(LargeWorker, &listener, kSize, &result);

    TcpStream client;
    CHECK(TcpStream::Connect(local, &client, 3000).Ok());
    CHECK(client.SetNonBlocking(true).Ok());
    const SocketResult sent = client.SendAll(data, kSize, 5000);
    CHECK(sent.Ok());
    CHECK(sent.Bytes == kSize);
    CHECK(client.SetNonBlocking(false).Ok());
    CHECK(client.ShutdownSend().Ok());

    u8 ack[4] = {};
    const SocketResult received = client.RecvExact(ack, sizeof(ack), 5000);
    CHECK(received.Ok());
    CHECK(received.Bytes == sizeof(ack));
    const u32 gotHash =
        static_cast<u32>(ack[0]) |
        (static_cast<u32>(ack[1]) << 8) |
        (static_cast<u32>(ack[2]) << 16) |
        (static_cast<u32>(ack[3]) << 24);
    CHECK(gotHash == expectedHash);

    worker.join();
    CHECK(result.ok);
    CHECK(result.checksum == expectedHash);
    CHECK(client.Close().Ok());
    CHECK(listener.Close().Ok());
    std::free(data);
}

void TestSendTimeout() {
    constexpr usize kSize = 16 * 1024 * 1024;
    u8* data = static_cast<u8*>(std::malloc(kSize));
    CHECK(data != nullptr);
    std::memset(data, 0x5A, kSize);

    TcpListener listener;
    CHECK(listener.BindAndListen(Address::LoopbackIpv4(0), 4).Ok());
    Address local;
    CHECK(listener.LocalAddress(&local).Ok());

    TcpStream client;
    CHECK(TcpStream::Connect(local, &client, 1000).Ok());
    Address peer;
    TcpStream serverSide;
    CHECK(listener.Accept(&peer, &serverSide, 1000).Ok());

    // The server does not read: the finite timeout must fire even when the
    // socket was blocking before the call.
    const auto start = std::chrono::steady_clock::now();
    const SocketResult sent = client.SendAll(data, kSize, 50);
    const i32 elapsed = ElapsedMs(start);
    CHECK(sent.Error == SocketError::Timeout);
    CHECK(sent.Bytes < kSize);
    CHECK(elapsed >= 20);
    CHECK(elapsed < 2000);

    CHECK(client.Close().Ok());
    CHECK(serverSide.Close().Ok());
    CHECK(listener.Close().Ok());
    std::free(data);
}

void TestAcceptTimeout() {
    TcpListener listener;
    CHECK(listener.BindAndListen(Address::LoopbackIpv4(0), 8).Ok());
    Address peer;
    TcpStream accepted;

    const auto start0 = std::chrono::steady_clock::now();
    SocketResult result = listener.Accept(&peer, &accepted, 0);
    CHECK(result.Error == SocketError::WouldBlock);
    CHECK(ElapsedMs(start0) < 500);
    CHECK(!accepted.IsOpen());

    const auto start1 = std::chrono::steady_clock::now();
    result = listener.Accept(&peer, &accepted, 40);
    const i32 elapsed = ElapsedMs(start1);
    CHECK(result.Error == SocketError::Timeout);
    CHECK(elapsed >= 20);
    CHECK(elapsed < 2000);
    CHECK(!accepted.IsOpen());

    CHECK(listener.SetNonBlocking(true).Ok());
    result = listener.Accept(&peer, &accepted, 0);
    CHECK(result.Error == SocketError::WouldBlock);
    CHECK(listener.Accept(&peer, nullptr, 0).Error ==
          SocketError::InvalidArgument);
    CHECK(listener.Close().Ok());
}

void TestConnectRefused() {
    TcpListener boundOnly;
    CHECK(boundOnly.OpenIpv4().Ok());
    CHECK(boundOnly.Bind(Address::LoopbackIpv4(0), false).Ok());
    Address local;
    CHECK(boundOnly.LocalAddress(&local).Ok());
    CHECK(local.Port() != 0);

    TcpStream client;
    const auto start = std::chrono::steady_clock::now();
    const SocketResult result =
        TcpStream::Connect(local, &client, 1000);
    const i32 elapsed = ElapsedMs(start);
    CHECK(!result.Ok());
    CHECK(result.Error == SocketError::ConnectionRefused);
    CHECK(elapsed < 2000);
    CHECK(!client.IsOpen());
    CHECK(boundOnly.Close().Ok());
}

void TestUdpLoopback() {
    UdpSocket receiver;
    UdpSocket sender;
    CHECK(receiver.OpenIpv4().Ok());
    CHECK(receiver.SetReuseAddress(true).Ok());
    CHECK(receiver.Bind(Address::LoopbackIpv4(0)).Ok());
    Address receiverAddress;
    CHECK(receiver.LocalAddress(&receiverAddress).Ok());
    CHECK(receiverAddress.Port() != 0);
    CHECK(receiverAddress.IsLoopback());

    CHECK(sender.OpenIpv4().Ok());
    CHECK(sender.SetBroadcast(true).Ok());
    CHECK(sender.Bind(Address::LoopbackIpv4(0)).Ok());
    Address senderAddress;
    CHECK(sender.LocalAddress(&senderAddress).Ok());

    u8 payload[64];
    for (usize i = 0; i < sizeof(payload); ++i) {
        payload[i] = static_cast<u8>((i * 13u + 7u) & 0xFFu);
    }
    payload[0] = 0;
    payload[1] = 0xFF;

    const SocketIoResult sent =
        sender.SendTo(payload, sizeof(payload), receiverAddress, 1000);
    CHECK(sent.Ok());
    CHECK(sent.Bytes == sizeof(payload));

    u8 buffer[128];
    std::memset(buffer, 0, sizeof(buffer));
    Address from;
    const SocketIoResult received =
        receiver.RecvFrom(buffer, sizeof(buffer), &from, 1000);
    CHECK(received.Ok());
    CHECK(received.Bytes == sizeof(payload));
    CHECK(std::memcmp(buffer, payload, sizeof(payload)) == 0);
    CHECK(from.IsLoopback());
    CHECK(from.Port() == senderAddress.Port());

    u8 dummy = 0;
    const SocketIoResult zeroSent =
        sender.SendTo(&dummy, 0, receiverAddress, 1000);
    CHECK(zeroSent.Ok());
    CHECK(zeroSent.Bytes == 0);
    const SocketIoResult zeroReceived =
        receiver.RecvFrom(buffer, sizeof(buffer), nullptr, 1000);
    CHECK(zeroReceived.Ok());
    CHECK(zeroReceived.Bytes == 0);

    const auto start = std::chrono::steady_clock::now();
    const SocketIoResult timedOut =
        receiver.RecvFrom(buffer, sizeof(buffer), nullptr, 40);
    const i32 elapsed = ElapsedMs(start);
    CHECK(timedOut.Error == SocketError::Timeout);
    CHECK(elapsed >= 20);
    CHECK(elapsed < 2000);

    const SocketIoResult immediate =
        receiver.RecvFrom(buffer, sizeof(buffer), nullptr, 0);
    CHECK(immediate.Error == SocketError::WouldBlock);

    CHECK(sender.Connect(receiverAddress).Ok());
    Address peer;
    CHECK(sender.PeerAddress(&peer).Ok());
    CHECK(peer == receiverAddress);
    const SocketIoResult connectedSent = sender.Send(payload, 32, 1000);
    CHECK(connectedSent.Ok());
    CHECK(connectedSent.Bytes == 32);
    Address fromConnected;
    const SocketIoResult connectedReceived =
        receiver.RecvFrom(buffer, sizeof(buffer), &fromConnected, 1000);
    CHECK(connectedReceived.Ok());
    CHECK(connectedReceived.Bytes == 32);
    CHECK(std::memcmp(buffer, payload, 32) == 0);
    CHECK(fromConnected.Port() == senderAddress.Port());

    CHECK(sender.Close().Ok());
    CHECK(receiver.Close().Ok());
    CHECK(sender.Close().Ok());
}

void TestPollReadiness() {
    TcpListener listener;
    CHECK(listener.BindAndListen(Address::LoopbackIpv4(0), 8).Ok());
    Address local;
    CHECK(listener.LocalAddress(&local).Ok());
    CHECK(local.Port() != 0);

    PollFd fd;
    fd.Handle = listener.Native();
    fd.Events = PollEvent::Readable;
    i32 ready = -1;
    SocketResult result = Poll(&fd, 1, 20, &ready);
    CHECK(result.Ok());
    CHECK(ready == 0);
    CHECK(fd.Revents == PollEvent::None);

    TcpStream client;
    CHECK(TcpStream::Connect(local, &client, 1000).Ok());
    fd.Events = PollEvent::Readable;
    fd.Revents = PollEvent::None;
    ready = 0;
    result = Poll(&fd, 1, 1000, &ready);
    CHECK(result.Ok());
    CHECK(ready == 1);
    CHECK(HasEvent(fd.Revents, PollEvent::Readable));

    Address peer;
    TcpStream serverSide;
    CHECK(listener.Accept(&peer, &serverSide, 1000).Ok());
    CHECK(peer.IsLoopback());

    TcpStream movedClient(std::move(client));
    CHECK(!client.IsOpen());
    CHECK(movedClient.IsOpen());

    PollFd clientFd;
    clientFd.Handle = movedClient.Native();
    clientFd.Events = PollEvent::Writable;
    ready = 0;
    result = Poll(&clientFd, 1, 1000, &ready);
    CHECK(result.Ok());
    CHECK(ready == 1);
    CHECK(HasEvent(clientFd.Revents, PollEvent::Writable));

    const u8 byte = 0x42;
    CHECK(movedClient.SendAll(&byte, 1, 1000).Ok());
    PollFd serverFd;
    serverFd.Handle = serverSide.Native();
    serverFd.Events = PollEvent::Readable;
    ready = 0;
    result = Poll(&serverFd, 1, 1000, &ready);
    CHECK(result.Ok());
    CHECK(ready == 1);
    CHECK(HasEvent(serverFd.Revents, PollEvent::Readable));
    u8 received = 0;
    CHECK(serverSide.RecvExact(&received, 1, 1000).Ok());
    CHECK(received == 0x42);

    CHECK(Poll(nullptr, 1, 0).Error == SocketError::InvalidArgument);
    const auto start = std::chrono::steady_clock::now();
    CHECK(Poll(nullptr, 0, 20).Ok());
    CHECK(ElapsedMs(start) >= 10);
    CHECK(movedClient.Close().Ok());
    CHECK(serverSide.Close().Ok());
    CHECK(listener.Close().Ok());
}

void TestMoveAndValidation() {
    Socket raw;
    CHECK(!raw.IsOpen());
    CHECK(raw.Native() == kInvalidSocket);
    CHECK(raw.Close().Ok());
    CHECK(raw.Close().Ok());
    u8 byte = 1;
    CHECK(raw.Send(&byte, 1, 0).Error == SocketError::NotConnected);
    CHECK(raw.Recv(&byte, 1, 0).Error == SocketError::NotConnected);
    CHECK(raw.Bind(Address::LoopbackIpv4(0)).Error ==
          SocketError::NotConnected);
    CHECK(raw.SetNonBlocking(true).Error == SocketError::NotConnected);
    CHECK(raw.SetNoDelay(true).Error == SocketError::NotConnected);
    CHECK(raw.SetReuseAddress(true).Error == SocketError::NotConnected);
    CHECK(raw.SetBroadcast(true).Error == SocketError::NotConnected);
    CHECK(raw.Open(AddressFamily::Unspecified, SOCK_STREAM).Error ==
          SocketError::InvalidArgument);

    CHECK(raw.OpenIpv4(SOCK_STREAM, 0).Ok());
    CHECK(raw.OpenIpv4(SOCK_STREAM, 0).Error ==
          SocketError::AlreadyConnected);
    const NativeSocket handle = raw.Native();
    CHECK(handle != kInvalidSocket);
    CHECK(raw.Adopt(handle).Error == SocketError::AlreadyConnected);

    Socket other;
    CHECK(other.Adopt(kInvalidSocket).Error == SocketError::InvalidArgument);

    Socket moved(std::move(raw));
    CHECK(!raw.IsOpen());
    CHECK(raw.Native() == kInvalidSocket);
    CHECK(moved.IsOpen());
    CHECK(moved.Native() == handle);
    CHECK(raw.Close().Ok());

    Socket target;
    CHECK(target.OpenIpv4(SOCK_DGRAM, 0).Ok());
    const NativeSocket oldTarget = target.Native();
    CHECK(oldTarget != kInvalidSocket);
    target = std::move(moved);
    CHECK(!moved.IsOpen());
    CHECK(target.IsOpen());
    CHECK(target.Native() == handle);
    CHECK(target.Close().Ok());
    CHECK(target.Close().Ok());

    TcpListener listener;
    CHECK(listener.BindAndListen(Address::LoopbackIpv4(0), 4).Ok());
    const NativeSocket listenerHandle = listener.Native();
    TcpListener movedListener(std::move(listener));
    CHECK(!listener.IsOpen());
    CHECK(movedListener.IsOpen());
    CHECK(movedListener.Native() == listenerHandle);
    CHECK(listener.Close().Ok());
    CHECK(movedListener.Close().Ok());

    TcpStream noStream;
    CHECK(noStream.SendAll(&byte, 1).Error == SocketError::NotConnected);
    CHECK(noStream.SendAll(&byte, 1, 10).Error ==
          SocketError::NotConnected);
    CHECK(noStream.RecvSome(&byte, 1).Error == SocketError::NotConnected);
    CHECK(noStream.RecvExact(&byte, 1).Error == SocketError::NotConnected);
    CHECK(noStream.SetNoDelay(true).Error == SocketError::NotConnected);
    CHECK(noStream.ShutdownSend().Error == SocketError::NotConnected);

    Address invalidAddress;
    TcpStream refused;
    CHECK(TcpStream::Connect(invalidAddress, &refused, 100).Error ==
          SocketError::InvalidArgument);
    CHECK(TcpStream::Connect(Address::LoopbackIpv4(1), nullptr, 100).Error ==
          SocketError::InvalidArgument);

    UdpSocket udp;
    CHECK(udp.Open(AddressFamily::Unspecified).Error ==
          SocketError::InvalidArgument);
    CHECK(udp.SendTo(&byte, 1, invalidAddress, 0).Error ==
          SocketError::NotConnected);
    CHECK(udp.OpenIpv6().Ok() || !FTL_SOCKET_HAS_IPV6);
    (void)udp.Close();
}

SocketError StubOpen(int, int, int, NativeSocket* outHandle,
                     i32* outSystem) noexcept {
    if (outHandle != nullptr) {
        *outHandle = kInvalidSocket;
    }
    if (outSystem != nullptr) {
        *outSystem = 0;
    }
    return SocketError::NotSupported;
}

SocketError StubClose(NativeSocket) noexcept {
    return SocketError::None;
}

SocketError StubBind(NativeSocket, const sockaddr*, SocketLength,
                     i32*) noexcept {
    return SocketError::NotSupported;
}

SocketError StubListen(NativeSocket, int, i32*) noexcept {
    return SocketError::NotSupported;
}

SocketError StubAccept(NativeSocket, sockaddr*, SocketLength*,
                       NativeSocket*, i32*) noexcept {
    return SocketError::NotSupported;
}

SocketError StubConnect(NativeSocket, const sockaddr*, SocketLength,
                        i32*) noexcept {
    return SocketError::NotSupported;
}

SocketError StubSend(NativeSocket, const void*, usize, int, usize* outSent,
                     i32*) noexcept {
    if (outSent != nullptr) {
        *outSent = 0;
    }
    return SocketError::NotSupported;
}

SocketError StubRecv(NativeSocket, void*, usize, int, usize* outReceived,
                     i32*) noexcept {
    if (outReceived != nullptr) {
        *outReceived = 0;
    }
    return SocketError::NotSupported;
}

SocketError StubPoll(PollFd*, usize, int, i32* outReady, i32*) noexcept {
    if (outReady != nullptr) {
        *outReady = 0;
    }
    return SocketError::NotSupported;
}

SocketError StubShutdown(NativeSocket, ShutdownMode, i32*) noexcept {
    return SocketError::NotSupported;
}

SocketError StubSetNonBlocking(NativeSocket, bool, i32*) noexcept {
    return SocketError::NotSupported;
}

void TestCustomHooks() {
    SocketBackendHooks hooks{};
    hooks.Name = "test-hooks";
    hooks.Open = &StubOpen;
    hooks.Close = &StubClose;
    hooks.Bind = &StubBind;
    hooks.Listen = &StubListen;
    hooks.Accept = &StubAccept;
    hooks.Connect = &StubConnect;
    hooks.Send = &StubSend;
    hooks.Recv = &StubRecv;
    hooks.Poll = &StubPoll;
    hooks.Shutdown = &StubShutdown;
    hooks.SetNonBlocking = &StubSetNonBlocking;

    SocketBackendHooks broken = hooks;
    broken.Open = nullptr;
    CHECK(!InstallSocketBackendHooks(&broken));
    CHECK(GetBackendKind() != BackendKind::Custom);

    CHECK(InstallSocketBackendHooks(&hooks));
    CHECK(GetBackendKind() == BackendKind::Custom);
    CHECK(std::strcmp(GetBackendName(), "test-hooks") == 0);
    CHECK(std::strcmp(GetBackendName(BackendKind::Custom), "custom") == 0);

    Socket socket;
    const SocketResult opened = socket.OpenIpv4(SOCK_STREAM, 0);
    CHECK(opened.Error == SocketError::NotSupported);
    CHECK(!socket.IsOpen());

    CHECK(!InstallSocketBackendHooks(&broken));
    CHECK(GetBackendKind() == BackendKind::Custom);
    CHECK(std::strcmp(GetBackendName(), "test-hooks") == 0);

    CHECK(InstallSocketBackendHooks(nullptr));
    CHECK(GetBackendKind() != BackendKind::Custom);
}

} // namespace

int main() {
    TestAddress();
    TestBackendNames();
    TestTcpEchoMultipleClients();
    TestLargePartialIo();
    TestSendTimeout();
    TestAcceptTimeout();
    TestConnectRefused();
    TestUdpLoopback();
    TestPollReadiness();
    TestMoveAndValidation();
    TestCustomHooks();
    std::printf("SocketTest passed: %d checks\n",
                gChecks.load(std::memory_order_relaxed));
    return 0;
}
