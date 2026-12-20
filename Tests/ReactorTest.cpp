#include "reactor.hpp"
#include "network.hpp"
#include "sys.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <type_traits>
#include <unistd.h>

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

static_assert(!IsPolymorphicV<Event>);
static_assert(!IsPolymorphicV<ReactorToken>);
static_assert(!IsPolymorphicV<EpollBackend>);
static_assert(!IsPolymorphicV<PollBackend<8>>);
static_assert(!IsPolymorphicV<SelectBackend<8>>);
static_assert(!IsPolymorphicV<KqueueBackend>);
static_assert(!IsPolymorphicV<IoUringBackend<8>>);
static_assert(!IsPolymorphicV<Reactor<EpollBackend>>);
static_assert(!IsPolymorphicV<Reactor<PollBackend<8>>>);
static_assert(!IsPolymorphicV<Reactor<SelectBackend<8>>>);
static_assert(ftl::IsTriviallyCopyableV<ReactorToken>);
static_assert(ftl::IsTriviallyCopyableV<Event>);
static_assert(sizeof(ReactorToken) == 8);
static_assert(sizeof(Event) == 16);
static_assert(ReactorBackend<EpollBackend>);
static_assert(ReactorBackend<PollBackend<8>>);
static_assert(ReactorBackend<SelectBackend<8>>);
static_assert(ReactorBackend<KqueueBackend>);
static_assert(ReactorBackend<IoUringBackend<8>>);
static_assert(NativeReactor::BackendName() != nullptr);

using Clock = std::chrono::steady_clock;

i64 ElapsedMs(Clock::time_point start) noexcept {
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                             Clock::now() - start)
                             .count();
    return static_cast<i64>(elapsed);
}

template <typename ReactorType>
Result<ReadyEvents> WaitWithRetry(ReactorType& reactor, Span<Event> output,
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
void RunBackendCore(const char* name) {
    Reactor<Backend> reactor;
    if (!reactor.IsValid()) {
        std::printf("[SKIP] reactor backend %s unavailable: %s\n", name,
                    ftl::os::ErrorName(reactor.LastError()));
        std::fflush(stdout);
        return;
    }
    Event events[8];
    const Span<Event> output(events, 8);

    const Result<ReadyEvents> emptyResult =
        reactor.Wait(Span<Event>(), 1037);
    CHECK(!emptyResult);
    CHECK(emptyResult.error == ReactorError::InvalidArgument);

    const Clock::time_point waitStart = Clock::now();
    Result<ReadyEvents> result = WaitWithRetry(reactor, output, 40);
    const i64 waited = ElapsedMs(waitStart);
    CHECK(result.error == ReactorError::None);
    CHECK(result.value.Count == 0);
    CHECK(waited >= 20);
    CHECK(waited < 1000);

    int pipeFds[2] = {-1, -1};
    CHECK(::pipe(pipeFds) == 0);
    CHECK(pipeFds[0] >= 0 && pipeFds[1] >= 0);
    CHECK(reactor.Add(pipeFds[0], Interest::Readable, ReactorToken(100)) ==
          ReactorError::None);
    CHECK(reactor.Add(pipeFds[0], Interest::Readable, ReactorToken(101)) ==
          ReactorError::AlreadyExists);
    CHECK(reactor.Add(-1, Interest::Readable, ReactorToken(102)) !=
          ReactorError::None);

    result = WaitWithRetry(reactor, output, 25);
    CHECK(result.error == ReactorError::None);
    CHECK(result.value.Count == 0);

    char byte = 'a';
    CHECK(::write(pipeFds[1], &byte, 1) == 1);
    result = WaitWithRetry(reactor, output, 200);
    CHECK(result.error == ReactorError::None);
    CHECK(result.value.Count == 1);
    CHECK(result.value[0].Token.UserData == 100);
    CHECK(HasEvent(result.value[0].Ready, EventMask::Readable));
    char received = 0;
    CHECK(::read(pipeFds[0], &received, 1) == 1);
    CHECK(received == 'a');

    CHECK(reactor.Modify(pipeFds[0], Interest::Readable, ReactorToken(200)) ==
          ReactorError::None);
    CHECK(reactor.Modify(-5, Interest::Readable, ReactorToken(201)) !=
          ReactorError::None);
    CHECK(::write(pipeFds[1], &byte, 1) == 1);
    result = WaitWithRetry(reactor, output, 200);
    CHECK(result.error == ReactorError::None);
    CHECK(result.value.Count == 1);
    CHECK(result.value[0].Token.UserData == 200);
    CHECK(::read(pipeFds[0], &received, 1) == 1);

    CHECK(reactor.Modify(pipeFds[0],
                         Interest::Readable | Interest::EdgeTriggered,
                         ReactorToken(300)) == ReactorError::None);
    char two = 'b';
    CHECK(::write(pipeFds[1], &two, 1) == 1);
    result = WaitWithRetry(reactor, output, 200);
    CHECK(result.error == ReactorError::None);
    CHECK(result.value.Count == 1);
    CHECK(result.value[0].Token.UserData == 300);
    CHECK(::read(pipeFds[0], &received, 1) == 1);
    result = WaitWithRetry(reactor, output, 25);
    CHECK(result.error == ReactorError::None);
    CHECK(result.value.Count == 0);
    char next = 'c';
    CHECK(::write(pipeFds[1], &next, 1) == 1);
    result = WaitWithRetry(reactor, output, 200);
    CHECK(result.error == ReactorError::None);
    CHECK(result.value.Count == 1);
    CHECK(result.value[0].Token.UserData == 300);
    CHECK(::read(pipeFds[0], &received, 1) == 1);
    CHECK(received == 'c');

    const Clock::time_point wakeStart = Clock::now();
    CHECK(reactor.Wake() == ReactorError::None);
    result = WaitWithRetry(reactor, output, 300);
    CHECK(result.error == ReactorError::None);
    CHECK(result.value.Count == 0);
    CHECK(ElapsedMs(wakeStart) < 150);
    const Clock::time_point quietStart = Clock::now();
    result = WaitWithRetry(reactor, output, 30);
    CHECK(result.error == ReactorError::None);
    CHECK(result.value.Count == 0);
    CHECK(ElapsedMs(quietStart) >= 15);

    CHECK(reactor.Wake() == ReactorError::None);
    CHECK(reactor.DrainWake() == ReactorError::None);
    result = WaitWithRetry(reactor, output, 40);
    CHECK(result.error == ReactorError::None);
    CHECK(result.value.Count == 0);
    const Clock::time_point drainedStart = Clock::now();
    result = WaitWithRetry(reactor, output, 30);
    CHECK(result.error == ReactorError::None);
    CHECK(result.value.Count == 0);
    CHECK(ElapsedMs(drainedStart) >= 15);

    CHECK(reactor.Remove(pipeFds[0]) == ReactorError::None);
    CHECK(reactor.Remove(pipeFds[0]) != ReactorError::None);
    CHECK(::write(pipeFds[1], &byte, 1) == 1);
    result = WaitWithRetry(reactor, output, 25);
    CHECK(result.error == ReactorError::None);
    CHECK(result.value.Count == 0);
    CHECK(::read(pipeFds[0], &received, 1) == 1);

    CHECK(reactor.Close() == ReactorError::None);
    CHECK(!reactor.IsValid());
    CHECK(reactor.Add(pipeFds[1], Interest::Readable, ReactorToken(9)) !=
          ReactorError::None);
    const Result<ReadyEvents> closedWait = WaitWithRetry(reactor, output, 0);
    CHECK(!closedWait);
    CHECK(closedWait.error != ReactorError::None);
    CHECK(reactor.Remove(pipeFds[1]) != ReactorError::None);
    CHECK(reactor.Wake() != ReactorError::None);
    CHECK(reactor.DrainWake() != ReactorError::None);
    CHECK(reactor.Close() == ReactorError::None);
    (void)::close(pipeFds[0]);
    (void)::close(pipeFds[1]);
    std::printf("[ OK ] reactor core %s\n", name);
    std::fflush(stdout);
}

template <typename Backend>
void RunFixedCapacity(const char* name) {
    Reactor<Backend> reactor;
    if (!reactor.IsValid()) {
        std::printf("[SKIP] reactor capacity %s unavailable: %s\n", name,
                    ftl::os::ErrorName(reactor.LastError()));
        std::fflush(stdout);
        return;
    }
    int first[2] = {-1, -1};
    int second[2] = {-1, -1};
    CHECK(::pipe(first) == 0);
    CHECK(::pipe(second) == 0);
    CHECK(reactor.Add(first[0], Interest::Readable, ReactorToken(1)) ==
          ReactorError::None);
    CHECK(reactor.Add(second[0], Interest::Readable, ReactorToken(2)) ==
          ReactorError::None);
    CHECK(reactor.Add(first[1], Interest::Readable, ReactorToken(3)) ==
          ReactorError::Overflow);
    CHECK(reactor.Remove(first[0]) == ReactorError::None);
    CHECK(reactor.Add(first[1], Interest::Readable, ReactorToken(4)) ==
          ReactorError::None);
    CHECK(reactor.Close() == ReactorError::None);
    (void)::close(first[0]);
    (void)::close(first[1]);
    (void)::close(second[0]);
    (void)::close(second[1]);
    std::printf("[ OK ] reactor capacity %s\n", name);
    std::fflush(stdout);
}

constexpr usize kEchoClients = 4;
constexpr usize kEchoPayload = 4096;
constexpr int kEchoSlots = 8;

struct EchoConn {
    Socket Sock;
    bool Active = false;
    bool PeerClosed = false;
    u8 Data[kEchoPayload];
    usize Len = 0;
    usize Sent = 0;
    Interest Current = Interest::None;
};

template <typename Backend>
void RunEcho(const char* name) {
    Reactor<Backend> reactor;
    if (!reactor.IsValid()) {
        std::printf("[SKIP] reactor echo %s unavailable: %s\n", name,
                    ftl::os::ErrorName(reactor.LastError()));
        std::fflush(stdout);
        return;
    }
    TcpListener listener;
    CHECK(listener.BindAndListen(Address::LoopbackIpv4(0), 64, true).Ok());
    CHECK(listener.SetNonBlocking(true).Ok());
    Address local;
    CHECK(listener.LocalAddress(&local).Ok());
    const Address target = Address::LoopbackIpv4(local.Port());
    CHECK(reactor.Add(listener.Native(), Interest::Readable, ReactorToken(1)) ==
          ReactorError::None);

    EchoConn conns[kEchoSlots];
    int activeCount = 0;
    int accepted = 0;
    std::atomic<int> clientsDone{0};
    std::atomic<int> clientSuccesses{0};

    auto CloseConn = [&](int slot) {
        EchoConn& conn = conns[slot];
        if (!conn.Active) {
            return;
        }
        (void)reactor.Remove(conn.Sock.Native());
        (void)conn.Sock.Close();
        conn.Active = false;
        conn.PeerClosed = false;
        conn.Len = 0;
        conn.Sent = 0;
        conn.Current = Interest::None;
        if (activeCount > 0) {
            --activeCount;
        }
    };
    auto SetInterest = [&](int slot, Interest interest) {
        EchoConn& conn = conns[slot];
        if (!conn.Active || conn.Current == interest) {
            return;
        }
        if (reactor.Modify(conn.Sock.Native(), interest,
                           ReactorToken(100 + static_cast<u64>(slot))) ==
            ReactorError::None) {
            conn.Current = interest;
        }
    };
    auto FlushWrites = [&](int slot) {
        EchoConn& conn = conns[slot];
        while (conn.Sent < conn.Len) {
            const SocketIoResult sent =
                conn.Sock.Send(conn.Data + conn.Sent, conn.Len - conn.Sent);
            if (sent.Bytes > 0) {
                conn.Sent += sent.Bytes;
                if (sent.Error == SocketError::WouldBlock) {
                    SetInterest(slot, Interest::Writable);
                    return;
                }
                if (sent.Error == SocketError::None) {
                    continue;
                }
                CloseConn(slot);
                return;
            }
            if (sent.Error == SocketError::WouldBlock) {
                SetInterest(slot, Interest::Writable);
                return;
            }
            CloseConn(slot);
            return;
        }
        conn.Len = 0;
        conn.Sent = 0;
        if (conn.PeerClosed) {
            CloseConn(slot);
            return;
        }
        SetInterest(slot, Interest::Readable);
    };
    auto HandleReadable = [&](int slot) {
        EchoConn& conn = conns[slot];
        u8 temp[1024];
        for (;;) {
            const SocketIoResult recv = conn.Sock.Recv(temp, sizeof(temp));
            if (recv.Error == SocketError::WouldBlock) {
                break;
            }
            if (recv.Error != SocketError::None) {
                conn.PeerClosed = true;
                break;
            }
            if (recv.Bytes == 0) {
                conn.PeerClosed = true;
                break;
            }
            if (conn.Sent == conn.Len) {
                conn.Sent = 0;
                conn.Len = 0;
            }
            if (recv.Bytes > sizeof(conn.Data) - conn.Len) {
                conn.PeerClosed = true;
                break;
            }
            for (usize i = 0; i < recv.Bytes; ++i) {
                conn.Data[conn.Len + i] = temp[i];
            }
            conn.Len += recv.Bytes;
            FlushWrites(slot);
            if (!conn.Active) {
                return;
            }
            if (conn.Current == Interest::Writable) {
                return;
            }
            if (conn.PeerClosed) {
                break;
            }
        }
        if (conn.Active) {
            if (conn.PeerClosed && conn.Sent == conn.Len) {
                CloseConn(slot);
            } else if (conn.PeerClosed) {
                SetInterest(slot, Interest::Writable);
            }
        }
    };
    auto HandleWritable = [&](int slot) {
        FlushWrites(slot);
    };

    std::thread threads[kEchoClients];
    for (usize i = 0; i < kEchoClients; ++i) {
        threads[i] = std::thread([target, &clientsDone, &clientSuccesses]() {
            bool ok = false;
            TcpStream stream;
            if (TcpStream::Connect(target, &stream, 3000).Ok()) {
                (void)stream.SetNoDelay(true);
                u8 sendBuffer[kEchoPayload];
                u8 recvBuffer[kEchoPayload];
                for (usize b = 0; b < kEchoPayload; ++b) {
                    sendBuffer[b] =
                        static_cast<u8>((b * 31u + 7u) & 0xFFu);
                }
                if (stream.SendAll(sendBuffer, kEchoPayload, 3000).Ok() &&
                    stream.RecvExact(recvBuffer, kEchoPayload, 3000).Ok() &&
                    std::memcmp(sendBuffer, recvBuffer, kEchoPayload) == 0) {
                    ok = true;
                }
                (void)stream.Close();
            }
            if (ok) {
                clientSuccesses.fetch_add(1, std::memory_order_relaxed);
            }
            clientsDone.fetch_add(1, std::memory_order_relaxed);
        });
    }

    Event events[16];
    const Clock::time_point loopStart = Clock::now();
    while (ElapsedMs(loopStart) < 8000) {
        if (clientsDone.load(std::memory_order_acquire) ==
                static_cast<int>(kEchoClients) &&
            activeCount == 0) {
            break;
        }
        const Result<ReadyEvents> ready =
            reactor.Wait(Span<Event>(events, 16), 20);
        if (!ready) {
            if (ready.error == ReactorError::Interrupted) {
                continue;
            }
            CHECK(false);
            break;
        }
        for (usize e = 0; e < ready.value.Count; ++e) {
            const Event event = ready.value.Buffer[e];
            if (event.Token.UserData == 1) {
                if (!HasEvent(event.Ready, EventMask::Readable)) {
                    continue;
                }
                for (;;) {
                    Socket child;
                    const SocketResult acceptResult =
                        listener.Handle().Accept(nullptr, &child);
                    if (!acceptResult.Ok()) {
                        break;
                    }
                    (void)child.SetNonBlocking(true);
                    (void)child.SetNoDelay(true);
                    int slot = -1;
                    for (int s = 0; s < kEchoSlots; ++s) {
                        if (!conns[s].Active) {
                            slot = s;
                            break;
                        }
                    }
                    if (slot < 0) {
                        (void)child.Close();
                        continue;
                    }
                    EchoConn& conn = conns[slot];
                    conn.Sock = static_cast<Socket&&>(child);
                    conn.Active = true;
                    conn.PeerClosed = false;
                    conn.Len = 0;
                    conn.Sent = 0;
                    conn.Current = Interest::Readable;
                    ++accepted;
                    ++activeCount;
                    if (reactor.Add(
                            conn.Sock.Native(), Interest::Readable,
                            ReactorToken(100 + static_cast<u64>(slot))) !=
                        ReactorError::None) {
                        CloseConn(slot);
                    }
                }
                continue;
            }
            if (event.Token.UserData < 100) {
                continue;
            }
            const int slot =
                static_cast<int>(event.Token.UserData - 100);
            if (slot < 0 || slot >= kEchoSlots || !conns[slot].Active) {
                continue;
            }
            if (HasEvent(event.Ready, EventMask::Error) ||
                HasEvent(event.Ready, EventMask::Invalid)) {
                CloseConn(slot);
                continue;
            }
            if (HasEvent(event.Ready, EventMask::Writable)) {
                HandleWritable(slot);
                if (!conns[slot].Active) {
                    continue;
                }
            }
            if (HasEvent(event.Ready, EventMask::Readable)) {
                HandleReadable(slot);
            }
            if (conns[slot].Active &&
                HasEvent(event.Ready, EventMask::HangUp) &&
                conns[slot].Sent == conns[slot].Len) {
                CloseConn(slot);
            }
        }
    }
    for (usize i = 0; i < kEchoClients; ++i) {
        if (threads[i].joinable()) {
            threads[i].join();
        }
    }
    CHECK(clientSuccesses.load(std::memory_order_relaxed) ==
          static_cast<int>(kEchoClients));
    CHECK(accepted == static_cast<int>(kEchoClients));
    CHECK(activeCount == 0);
    for (int s = 0; s < kEchoSlots; ++s) {
        if (conns[s].Active) {
            CloseConn(s);
        }
    }
    (void)listener.Close();
    (void)reactor.Close();
    std::printf("[ OK ] reactor echo %s\n", name);
    std::fflush(stdout);
}

void RunUringDirect() {
    IoUringBackend<32> ring;
    const ReactorError initError = ring.Init();
    if (initError != ReactorError::None || !ring.IsValid()) {
        std::printf("[SKIP] io_uring direct unavailable: %s\n",
                    ftl::os::ErrorName(initError));
        std::fflush(stdout);
        return;
    }
    if (ring.UsingFallback()) {
        std::printf("[SKIP] io_uring direct unavailable, epoll fallback active (%s)\n",
                    ftl::os::ErrorName(ring.FallbackReason()));
        std::fflush(stdout);
        return;
    }
    int pipeFds[2] = {-1, -1};
    CHECK(::pipe(pipeFds) == 0);
    CHECK(ring.SubmitWrite(pipeFds[1], "hello", 5, 0x111u) ==
          ReactorError::None);
    Result<IoUringBackend<32>::Completion> completion =
        ring.WaitCompletion(500);
    CHECK(completion.error == ReactorError::None);
    CHECK(completion.value.UserData == 0x111u);
    CHECK(completion.value.Result == 5);
    char buffer[8] = {};
    CHECK(ring.SubmitRead(pipeFds[0], buffer, 5, 0x222u) ==
          ReactorError::None);
    completion = ring.WaitCompletion(500);
    CHECK(completion.error == ReactorError::None);
    CHECK(completion.value.UserData == 0x222u);
    CHECK(completion.value.Result == 5);
    CHECK(std::memcmp(buffer, "hello", 5) == 0);
    CHECK(ring.SubmitPoll(pipeFds[0], 0x0001u, 0x333u) ==
          ReactorError::None);
    const char marker = 'z';
    CHECK(::write(pipeFds[1], &marker, 1) == 1);
    completion = ring.WaitCompletion(500);
    CHECK(completion.error == ReactorError::None);
    CHECK(completion.value.UserData == 0x333u);
    CHECK((completion.value.Result & 0x0001) != 0);
    char drained = 0;
    CHECK(::read(pipeFds[0], &drained, 1) == 1);
    (void)::close(pipeFds[0]);
    (void)::close(pipeFds[1]);
    (void)ring.Close();

    IoUringBackend<32> acceptRing;
    CHECK(acceptRing.Init() == ReactorError::None);
    if (acceptRing.UsingFallback()) {
        std::printf("[SKIP] io_uring accept/direct socket, epoll fallback active\n");
        std::fflush(stdout);
        return;
    }
    TcpListener listener;
    CHECK(listener.BindAndListen(Address::LoopbackIpv4(0), 8, true).Ok());
    Address local;
    CHECK(listener.LocalAddress(&local).Ok());
    const Address target = Address::LoopbackIpv4(local.Port());
    std::atomic<int> clientState{0};
    std::thread client([target, &clientState]() {
        TcpStream stream;
        if (!TcpStream::Connect(target, &stream, 3000).Ok()) {
            clientState.store(-1, std::memory_order_relaxed);
            return;
        }
        char pong[4] = {};
        if (stream.SendAll("ping", 4, 3000).Ok() &&
            stream.RecvExact(pong, 4, 3000).Ok() &&
            std::memcmp(pong, "pong", 4) == 0) {
            clientState.store(1, std::memory_order_relaxed);
        } else {
            clientState.store(-2, std::memory_order_relaxed);
        }
        (void)stream.Close();
    });
    alignas(8) u8 addressBuffer[128] = {};
    u32 addressLength = sizeof(addressBuffer);
    CHECK(acceptRing.SubmitAccept(listener.Native(), addressBuffer,
                                  &addressLength, 0, 0x444u) ==
          ReactorError::None);
    completion = acceptRing.WaitCompletion(1500);
    CHECK(completion.error == ReactorError::None);
    CHECK(completion.value.UserData == 0x444u);
    CHECK(completion.value.Result >= 0);
    const int acceptedFd = completion.value.Result;
    char ping[8] = {};
    CHECK(acceptRing.SubmitRead(acceptedFd, ping, 4, 0x555u) ==
          ReactorError::None);
    completion = acceptRing.WaitCompletion(1000);
    CHECK(completion.error == ReactorError::None);
    CHECK(completion.value.UserData == 0x555u);
    CHECK(completion.value.Result == 4);
    CHECK(std::memcmp(ping, "ping", 4) == 0);
    CHECK(acceptRing.SubmitWrite(acceptedFd, "pong", 4, 0x666u) ==
          ReactorError::None);
    completion = acceptRing.WaitCompletion(1000);
    CHECK(completion.error == ReactorError::None);
    CHECK(completion.value.UserData == 0x666u);
    CHECK(completion.value.Result == 4);
    client.join();
    CHECK(clientState.load(std::memory_order_relaxed) == 1);
    (void)ftl::sys::CloseFd(acceptedFd);
    (void)listener.Close();
    (void)acceptRing.Close();
    std::printf("[ OK ] io_uring direct poll/read/write/accept\n");
    std::fflush(stdout);
}

void CheckKqueueStub() {
    if (KqueueBackend::kAvailable) {
        return;
    }
    KqueueBackend backend;
    const ReactorError initError = backend.Init();
    CHECK(initError == ReactorError::NotSupported);
    CHECK(!backend.IsValid());
    Event events[1];
    const Result<ReadyEvents> ready =
        backend.Wait(Span<Event>(events, 1), 0);
    CHECK(!ready);
    CHECK(ready.error != ReactorError::None);
    CHECK(backend.Add(0, Interest::Readable, ReactorToken(1)) !=
          ReactorError::None);
    std::printf("[SKIP] kqueue unavailable on this platform (stub verified)\n");
    std::fflush(stdout);
}

} // namespace

int main() {
    {
        IoUringBackend<16> probe;
        const ReactorError error = probe.Init();
        if (probe.IsValid() && !probe.UsingFallback()) {
            std::printf("[INFO] io_uring native backend active\n");
        } else if (probe.IsValid()) {
            std::printf("[INFO] io_uring runtime fallback active: %s\n",
                        ftl::os::ErrorName(probe.FallbackReason()));
        } else {
            std::printf("[SKIP] io_uring unavailable: %s\n",
                        ftl::os::ErrorName(error));
        }
        std::fflush(stdout);
    }
    RunBackendCore<EpollBackend>("epoll");
    RunBackendCore<PollBackend<64>>("poll");
    RunBackendCore<SelectBackend<64>>("select");
    RunBackendCore<IoUringBackend<64>>("io_uring");
    RunBackendCore<KqueueBackend>("kqueue");
    RunFixedCapacity<PollBackend<2>>("poll");
    RunFixedCapacity<SelectBackend<2>>("select");
    RunEcho<EpollBackend>("epoll");
    RunEcho<PollBackend<64>>("poll");
    RunEcho<SelectBackend<64>>("select");
    RunEcho<IoUringBackend<64>>("io_uring");
    RunUringDirect();
    CheckKqueueStub();
    std::printf("[ OK ] ReactorTest passed %d checks\n", gChecks);
    std::fflush(stdout);
    return 0;
}
