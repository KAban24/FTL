#include "network.hpp"
#include "sys.hpp"
#include "fmt.hpp"
#include "cstr.hpp"
#include "placement.hpp"
#include "clock.hpp"

using namespace ftl::sf;
using namespace ftl::sf::net;

namespace {

constexpr u64 kDefaultMeasureMs = 3000;
constexpr u64 kConnectDeadlineMs = 15000;
constexpr u32 kMaxClientThreads = 8;
constexpr usize kEventBatch = 512;
constexpr usize kFineBucketCount = 65536;
constexpr usize kCoarseBucketCount = 131072;
constexpr u64 kCoarseBucketUs = 32;

constexpr char kRequestText[] =
    "GET / HTTP/1.1\r\nHost: x\r\nConnection: keep-alive\r\n\r\n";
constexpr char kResponseText[] =
    "HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: keep-alive\r\n\r\nok";
constexpr usize kRequestLen = sizeof(kRequestText) - 1u;
constexpr usize kResponseLen = sizeof(kResponseText) - 1u;

u32 gFine[kMaxClientThreads][kFineBucketCount];
u32 gCoarse[kMaxClientThreads][kCoarseBucketCount];

inline u64 BenchNowNs() noexcept {
    return ftl::sf::HwClock::Instance().NowNs();
}

inline u64 BenchNowMs() noexcept {
    return BenchNowNs() / static_cast<u64>(1000000);
}

struct ProcStatus {
    u64 RssKb = 0;
    u64 Threads = 0;
};

bool FindLabelValue(const char* buffer, const char* label, u64* out) noexcept {
    const usize length = ftl::cstr::Len(buffer);
    const usize labelLength = ftl::cstr::Len(label);
    for (usize i = 0; i + labelLength <= length; ++i) {
        if (i != 0 && buffer[i - 1u] != '\n') {
            continue;
        }
        bool matches = true;
        for (usize j = 0; j < labelLength; ++j) {
            if (buffer[i + j] != label[j]) {
                matches = false;
                break;
            }
        }
        if (!matches) {
            continue;
        }
        usize pos = i + labelLength;
        while (pos < length &&
               (buffer[pos] == ' ' || buffer[pos] == '\t')) {
            ++pos;
        }
        bool digits = false;
        u64 value = 0;
        while (pos < length && buffer[pos] >= '0' && buffer[pos] <= '9') {
            digits = true;
            value = value * 10u +
                    static_cast<u64>(static_cast<unsigned char>(buffer[pos] - '0'));
            ++pos;
        }
        if (digits) {
            *out = value;
            return true;
        }
    }
    return false;
}

ProcStatus ReadProcStatus() noexcept {
    ProcStatus status{};
    const long rawFd = ftl::sys::OpenAt(ftl::sys::AtFdcwd, "/proc/self/status",
                                        ftl::sys::OpenReadOnly, 0);
    if (rawFd < 0) {
        return status;
    }
    const int fd = static_cast<int>(rawFd);
    char buffer[8192];
    usize length = 0;
    while (length + 1u < sizeof(buffer)) {
        const long got = ftl::sys::ReadFd(fd, buffer + length,
                                          sizeof(buffer) - 1u - length);
        if (got > 0) {
            length += static_cast<usize>(got);
            continue;
        }
        if (got < 0 && got == -ftl::sys::EINTR) {
            continue;
        }
        break;
    }
    (void)ftl::sys::CloseFd(fd);
    buffer[length] = '\0';
    u64 value = 0;
    if (FindLabelValue(buffer, "VmRSS:", &value)) {
        status.RssKb = value;
    }
    value = 0;
    if (FindLabelValue(buffer, "Threads:", &value)) {
        status.Threads = value;
    }
    return status;
}

struct RLimitAbi {
    u64 Current;
    u64 Maximum;
};

u64 RaiseOpenFileLimit(usize needed) noexcept {
#if defined(__linux__) && defined(__x86_64__)
    constexpr long kSysGetrlimit = 97;
    constexpr long kSysSetrlimit = 160;
#elif defined(__linux__) && defined(__aarch64__)
    constexpr long kSysGetrlimit = 163;
    constexpr long kSysSetrlimit = 164;
#else
    (void)needed;
    return 0;
#endif
#if (defined(__linux__) && defined(__x86_64__)) || \
    (defined(__linux__) && defined(__aarch64__))
    RLimitAbi limit{};
    if (ftl::sys::RawSyscall(
            kSysGetrlimit, 7,
            static_cast<long>(reinterpret_cast<ftl::IntPtr>(&limit))) < 0) {
        return 0;
    }
    if (limit.Current < static_cast<u64>(needed)) {
        const u64 target = static_cast<u64>(needed) <= limit.Maximum
                               ? static_cast<u64>(needed)
                               : limit.Maximum;
        RLimitAbi next{target, limit.Maximum};
        if (ftl::sys::RawSyscall(
                kSysSetrlimit, 7,
                static_cast<long>(reinterpret_cast<ftl::IntPtr>(&next))) == 0) {
            limit.Current = target;
        }
    }
    return limit.Current;
#endif
}

u64 CpuTimeNs() noexcept {
    ftl::sys::Timespec timestamp{};
    if (ftl::sys::ClockGettimeRaw(2, &timestamp) < 0) {
        return 0;
    }
    if (timestamp.Seconds < 0 || timestamp.Nanoseconds < 0) {
        return 0;
    }
    return static_cast<u64>(timestamp.Seconds) * static_cast<u64>(1000000000) +
           static_cast<u64>(timestamp.Nanoseconds);
}

void AppendKey(ftl::fmt::TextBuilder& builder, const char* key,
               const char* value) noexcept {
    builder.AppendChar(' ');
    builder.Append(key);
    builder.AppendChar('=');
    builder.Append(value);
}

void AppendU64(ftl::fmt::TextBuilder& builder, const char* key,
               u64 value) noexcept {
    builder.AppendChar(' ');
    builder.Append(key);
    builder.AppendChar('=');
    builder.AppendUint(value);
}

void PrintBuilder(const ftl::fmt::TextBuilder& builder) noexcept {
    (void)ftl::fmt::WriteAllFd(1, builder.Data(), builder.Length());
    (void)ftl::fmt::WriteAllFd(1, "\n", 1);
}

u64 ParseMillis(const char* text) noexcept {
    if (text == nullptr || *text == '\0') {
        return kDefaultMeasureMs;
    }
    u64 value = 0;
    for (const char* cursor = text; *cursor != '\0'; ++cursor) {
        if (*cursor < '0' || *cursor > '9') {
            return kDefaultMeasureMs;
        }
        value = value * 10u + static_cast<u64>(*cursor - '0');
        if (value > 60000u) {
            return kDefaultMeasureMs;
        }
    }
    if (value < 100u) {
        return kDefaultMeasureMs;
    }
    return value;
}

u64 PercentileUs(u64 total, u64 numerator, u64 denominator,
                 u32 threads) noexcept {
    if (total == 0) {
        return 0;
    }
    const u64 target = (total * numerator + denominator - 1u) / denominator;
    u64 cumulative = 0;
    for (usize i = 0; i < kFineBucketCount; ++i) {
        for (u32 t = 0; t < threads; ++t) {
            cumulative += gFine[t][i];
        }
        if (cumulative >= target) {
            return static_cast<u64>(i);
        }
    }
    for (usize i = 0; i < kCoarseBucketCount; ++i) {
        for (u32 t = 0; t < threads; ++t) {
            cumulative += gCoarse[t][i];
        }
        if (cumulative >= target) {
            return static_cast<u64>(kFineBucketCount) +
                   static_cast<u64>(i) * kCoarseBucketUs;
        }
    }
    return static_cast<u64>(kFineBucketCount) +
           static_cast<u64>(kCoarseBucketCount - 1u) * kCoarseBucketUs;
}

struct BenchHandler {
    usize OnData(WorkerContext&, Connection& conn, ByteSpan data) noexcept {
        bool found = false;
        usize headerEnd = 0;
        for (usize i = 0; i + 3u < data.Length; ++i) {
            if (data.Data[i] == '\r' && data.Data[i + 1u] == '\n' &&
                data.Data[i + 2u] == '\r' && data.Data[i + 3u] == '\n') {
                headerEnd = i + 4u;
                found = true;
                break;
            }
        }
        if (!found) {
            return 0;
        }
        conn.MarkRequestComplete();
        (void)conn.Send(ByteSpan(kResponseText, kResponseLen));
        return headerEnd;
    }
};

struct ClientConn {
    Socket Sock;
    bool Active = false;
    u8 State = 0;
    u8 Padding = 0;
    u16 ReqSent = 0;
    u16 RespLen = 0;
    u64 StartNs = 0;
    Interest Current = Interest::None;
};

struct ClientThreadState {
    u64 Connected = 0;
    u64 Errors = 0;
    u64 Completed = 0;
    u64 EndNs = 0;
    u64 StartNs = 0;
};

struct SharedState {
    ftl::Atomic<u32> ReadyCount{0};
    ftl::Atomic<u64> ConnectedCount{0};
    ftl::Atomic<u64> ConnectErrors{0};
    ftl::Atomic<u32> Go{0};
    ftl::Atomic<u32> Stop{0};
};

struct ClientThreadArg {
    u32 Index = 0;
    u32 Count = 0;
    Address Target{};
    SharedState* Shared = nullptr;
    ClientThreadState* State = nullptr;
    u64* ConnectMs = nullptr;
};

inline void RecordLatency(u32 threadIndex, u64 latencyNs) noexcept {
    const u64 latencyUs = latencyNs / static_cast<u64>(1000);
    if (latencyUs < static_cast<u64>(kFineBucketCount)) {
        ++gFine[threadIndex][static_cast<usize>(latencyUs)];
    } else {
        u64 coarse =
            (latencyUs - static_cast<u64>(kFineBucketCount)) / kCoarseBucketUs;
        if (coarse >= static_cast<u64>(kCoarseBucketCount - 1u)) {
            coarse = static_cast<u64>(kCoarseBucketCount - 1u);
        }
        ++gCoarse[threadIndex][static_cast<usize>(coarse)];
    }
}

void CloseClientConnection(Reactor<EpollBackend>& reactor, ClientConn& conn,
                           u32 index) noexcept {
    if (!conn.Active) {
        return;
    }
    (void)reactor.Remove(conn.Sock.Native());
    (void)conn.Sock.Close();
    conn.Active = false;
    conn.State = 0;
    conn.Current = Interest::None;
    (void)index;
}

bool SetClientInterest(Reactor<EpollBackend>& reactor, ClientConn& conn,
                       u32 index, Interest interest) noexcept {
    if (!conn.Active || conn.Current == interest) {
        return true;
    }
    if (reactor.Modify(conn.Sock.Native(), interest,
                       ReactorToken(static_cast<u64>(index) + 1u)) ==
        ReactorError::None) {
        conn.Current = interest;
        return true;
    }
    return false;
}

void StartNextRequest(Reactor<EpollBackend>& reactor, ClientConn& conn,
                      u32 index, u64 threadIndex, u64* completed,
                      u64* errors) noexcept {
    conn.RespLen = 0;
    conn.ReqSent = 0;
    conn.StartNs = BenchNowNs();
    const SocketIoResult sent = conn.Sock.Send(kRequestText, kRequestLen);
    if (sent.Bytes > 0) {
        conn.ReqSent = static_cast<u16>(sent.Bytes);
    }
    if (sent.Error == SocketError::None ||
        sent.Error == SocketError::WouldBlock) {
        if (conn.ReqSent >= kRequestLen) {
            conn.State = 4;
            if (!SetClientInterest(reactor, conn, index, Interest::Readable)) {
                ++(*errors);
                CloseClientConnection(reactor, conn, index);
            }
        } else {
            conn.State = 3;
            if (!SetClientInterest(reactor, conn, index, Interest::Writable)) {
                ++(*errors);
                CloseClientConnection(reactor, conn, index);
            }
        }
    } else {
        ++(*errors);
        CloseClientConnection(reactor, conn, index);
    }
    (void)threadIndex;
    (void)completed;
}

void RunClientThread(ClientThreadArg* arg) noexcept {
    SharedState* shared = arg->Shared;
    ClientThreadState* state = arg->State;
    const u32 threadIndex = arg->Index;
    const u32 count = arg->Count;
    const Address target = arg->Target;
    Reactor<EpollBackend> reactor;
    if (!reactor.IsValid()) {
        state->Errors = count;
        shared->ConnectErrors.fetch_add(count, ftl::MemoryOrder::SeqCst);
        shared->ReadyCount.fetch_add(1, ftl::MemoryOrder::SeqCst);
        return;
    }
    ClientConn* conns = nullptr;
    void* raw = nullptr;
    if (count != 0) {
        raw = ftl::mt::alloc(sizeof(ClientConn) * count, alignof(ClientConn));
    }
    if (count != 0 && raw == nullptr) {
        state->Errors = count;
        shared->ConnectErrors.fetch_add(count, ftl::MemoryOrder::SeqCst);
        shared->ReadyCount.fetch_add(1, ftl::MemoryOrder::SeqCst);
        return;
    }
    conns = static_cast<ClientConn*>(raw);
    for (u32 i = 0; i < count; ++i) {
        ::new (ftl::Place, conns + i) ClientConn();
    }

    Event events[kEventBatch];
    u64 localErrors = 0;
    usize cursor = 0;
    u32 pending = 0;
    bool connectStopped = false;
    const u64 connectStartNs = BenchNowNs();
    while (true) {
        if ((BenchNowNs() - connectStartNs) / static_cast<u64>(1000000) >=
            kConnectDeadlineMs) {
            ++localErrors;
            connectStopped = true;
            break;
        }
        if (!connectStopped && cursor < static_cast<usize>(count)) {
            const u32 remaining = count - static_cast<u32>(cursor);
            const u32 burst = remaining < 64u ? remaining : 64u;
            for (u32 b = 0; b < burst; ++b) {
                const u32 index = static_cast<u32>(cursor);
                ++cursor;
                ClientConn& conn = conns[index];
                if (!conn.Sock.Open(AddressFamily::Ipv4, SOCK_STREAM, 0).Ok()) {
                    ++localErrors;
                    connectStopped = true;
                    break;
                }
                if (!conn.Sock.SetNonBlocking(true).Ok()) {
                    (void)conn.Sock.Close();
                    ++localErrors;
                    connectStopped = true;
                    break;
                }
                (void)conn.Sock.SetNoDelay(true);
                const SocketResult connected = conn.Sock.Connect(target);
                if (!connected.Ok() &&
                    connected.Error != SocketError::InProgress &&
                    connected.Error != SocketError::WouldBlock) {
                    (void)conn.Sock.Close();
                    ++localErrors;
                    connectStopped = true;
                    break;
                }
                conn.Active = true;
                conn.State = 1;
                conn.Current = Interest::Writable;
                if (reactor.Add(conn.Sock.Native(), Interest::Writable,
                                ReactorToken(static_cast<u64>(index) + 1u)) !=
                    ReactorError::None) {
                    (void)conn.Sock.Close();
                    conn.Active = false;
                    conn.State = 0;
                    conn.Current = Interest::None;
                    ++localErrors;
                    connectStopped = true;
                    break;
                }
                ++pending;
            }
        }
        if ((connectStopped || cursor >= static_cast<usize>(count)) &&
            pending == 0) {
            break;
        }
        const Result<ReadyEvents> ready = reactor.Wait(
            Span<Event>(events, kEventBatch), 1);
        if (!ready) {
            if (ready.error == ReactorError::Interrupted) {
                continue;
            }
            ++localErrors;
            break;
        }
        for (usize e = 0; e < ready.value.Count; ++e) {
            const u64 token = ready.value.Buffer[e].Token.UserData;
            if (token == 0) {
                continue;
            }
            const u32 index = static_cast<u32>(token - 1u);
            if (index >= count) {
                continue;
            }
            ClientConn& conn = conns[index];
            if (!conn.Active || conn.State != 1) {
                continue;
            }
            if (HasEvent(ready.value.Buffer[e].Ready, EventMask::Error) ||
                HasEvent(ready.value.Buffer[e].Ready, EventMask::Invalid) ||
                HasEvent(ready.value.Buffer[e].Ready, EventMask::HangUp)) {
                if (pending > 0) {
                    --pending;
                }
                ++localErrors;
                CloseClientConnection(reactor, conn, index);
                continue;
            }
            if (HasEvent(ready.value.Buffer[e].Ready, EventMask::Writable)) {
                i32 systemError = 0;
                const SocketError se = conn.Sock.GetSocketError(&systemError);
                const bool ok = se == SocketError::None ||
                                se == SocketError::NotSupported;
                if (pending > 0) {
                    --pending;
                }
                if (ok) {
                    conn.State = 2;
                    if (!SetClientInterest(reactor, conn, index,
                                           Interest::None)) {
                        ++localErrors;
                        CloseClientConnection(reactor, conn, index);
                    }
                } else {
                    ++localErrors;
                    CloseClientConnection(reactor, conn, index);
                }
            }
        }
    }
    if (arg->ConnectMs != nullptr) {
        *arg->ConnectMs =
            (BenchNowNs() - connectStartNs) / static_cast<u64>(1000000);
    }
    u64 connected = 0;
    for (u32 i = 0; i < count; ++i) {
        if (conns[i].Active && conns[i].State == 2) {
            ++connected;
        }
    }
    state->Connected = connected;
    shared->ConnectedCount.fetch_add(connected, ftl::MemoryOrder::SeqCst);
    shared->ConnectErrors.fetch_add(localErrors, ftl::MemoryOrder::SeqCst);
    shared->ReadyCount.fetch_add(1, ftl::MemoryOrder::SeqCst);
    localErrors = 0;

    while (shared->Go.Load(ftl::MemoryOrder::SeqCst) == 0 &&
           shared->Stop.Load(ftl::MemoryOrder::SeqCst) == 0) {
        ftl::sys::SleepNs(1000000);
    }
    if (shared->Stop.Load(ftl::MemoryOrder::SeqCst) != 0) {
        state->EndNs = BenchNowNs();
        for (u32 i = 0; i < count; ++i) {
            CloseClientConnection(reactor, conns[i], i);
        }
        for (u32 i = 0; i < count; ++i) {
            conns[i].~ClientConn();
        }
        ftl::mt::dealloc(raw);
        return;
    }

    for (u32 i = 0; i < count; ++i) {
        ClientConn& conn = conns[i];
        if (!conn.Active || conn.State != 2) {
            continue;
        }
        conn.State = 3;
        StartNextRequest(reactor, conn, i, threadIndex, &state->Completed,
                         &localErrors);
    }
    const u64 trafficStartNs = BenchNowNs();
    state->StartNs = trafficStartNs;
    u64 completed = 0;
    while (shared->Stop.Load(ftl::MemoryOrder::SeqCst) == 0) {
        const Result<ReadyEvents> ready = reactor.Wait(
            Span<Event>(events, kEventBatch), 5);
        if (!ready) {
            if (ready.error == ReactorError::Interrupted) {
                continue;
            }
            ++localErrors;
            break;
        }
        if (shared->Stop.Load(ftl::MemoryOrder::SeqCst) != 0) {
            break;
        }
        for (usize e = 0; e < ready.value.Count; ++e) {
            const Event event = ready.value.Buffer[e];
            const u64 token = event.Token.UserData;
            if (token == 0) {
                continue;
            }
            const u32 index = static_cast<u32>(token - 1u);
            if (index >= count) {
                continue;
            }
            ClientConn& conn = conns[index];
            if (!conn.Active) {
                continue;
            }
            if (HasEvent(event.Ready, EventMask::Error) ||
                HasEvent(event.Ready, EventMask::Invalid)) {
                ++localErrors;
                CloseClientConnection(reactor, conn, index);
                continue;
            }
            if (conn.State == 3 &&
                HasEvent(event.Ready, EventMask::Writable)) {
                const SocketIoResult sent = conn.Sock.Send(
                    kRequestText + conn.ReqSent, kRequestLen - conn.ReqSent);
                if (sent.Bytes > 0) {
                    conn.ReqSent = static_cast<u16>(
                        conn.ReqSent + sent.Bytes);
                }
                if (sent.Error == SocketError::None ||
                    sent.Error == SocketError::WouldBlock) {
                    if (conn.ReqSent >= kRequestLen) {
                        conn.State = 4;
                        if (!SetClientInterest(reactor, conn, index,
                                               Interest::Readable)) {
                            ++localErrors;
                            CloseClientConnection(reactor, conn, index);
                        }
                    }
                } else {
                    ++localErrors;
                    CloseClientConnection(reactor, conn, index);
                }
                continue;
            }
            if (conn.State == 4 &&
                HasEvent(event.Ready, EventMask::Readable)) {
                bool responseDone = false;
                for (;;) {
                    if (conn.RespLen >= kResponseLen) {
                        responseDone = true;
                        break;
                    }
                    u8 temp[128];
                    const SocketIoResult received = conn.Sock.Recv(
                        temp, kResponseLen - conn.RespLen);
                    if (received.Bytes > 0) {
                        conn.RespLen = static_cast<u16>(
                            conn.RespLen + received.Bytes);
                        if (conn.RespLen >= kResponseLen) {
                            if (received.Error == SocketError::None ||
                                received.Error == SocketError::WouldBlock) {
                                responseDone = true;
                            } else {
                                ++localErrors;
                                CloseClientConnection(reactor, conn, index);
                            }
                            break;
                        }
                        if (received.Error == SocketError::WouldBlock) {
                            break;
                        }
                        if (received.Error == SocketError::None) {
                            continue;
                        }
                        ++localErrors;
                        CloseClientConnection(reactor, conn, index);
                        break;
                    }
                    if (received.Error == SocketError::WouldBlock) {
                        break;
                    }
                    ++localErrors;
                    CloseClientConnection(reactor, conn, index);
                    break;
                }
                if (!conn.Active) {
                    continue;
                }
                if (responseDone) {
                    const u64 latencyNs = BenchNowNs() - conn.StartNs;
                    RecordLatency(threadIndex, latencyNs);
                    ++completed;
                    StartNextRequest(reactor, conn, index, threadIndex,
                                     &completed, &localErrors);
                }
            }
        }
    }
    state->Completed = completed;
    state->EndNs = BenchNowNs();
    for (u32 i = 0; i < count; ++i) {
        CloseClientConnection(reactor, conns[i], i);
    }
    for (u32 i = 0; i < count; ++i) {
        conns[i].~ClientConn();
    }
    if (raw != nullptr) {
        ftl::mt::dealloc(raw);
    }
    state->Errors = localErrors;
}

template <typename BackendSpec>
void RunCase(const char* caseName, const char* backendLabel, usize target,
             u32 workers, u32 clientThreads, u64 measureMs) noexcept {
    const ProcStatus rssBefore = ReadProcStatus();
    char line[2048];
    using Backend = ftl::sf::net::detail::ReactorBackendT<BackendSpec>;
    const usize perWorkerCap =
        workers <= 1
            ? target
            : (((target + static_cast<usize>(workers) - 1u) /
                static_cast<usize>(workers)) *
                   2u +
               256u);
    ServerConfig config;
    config.BindAddress = Address::LoopbackIpv4(0);
    config.Port = 0;
    config.Workers = workers;
    config.Backlog = 4096;
    config.MaxConnectionsPerWorker = perWorkerCap;
    config.BufferBlockSize = 512;
    config.BufferPoolBlocks = perWorkerCap * 2u + 64u;
    config.MaxInputBytes = 512;
    config.MaxOutputBytes = 2048;
    config.HeaderTimeoutMs = 0;
    config.BodyTimeoutMs = 0;
    config.ReadTimeoutMs = 0;
    config.WriteTimeoutMs = 0;
    config.ProcessingTimeoutMs = 0;
    config.IdleTimeoutMs = 0;
    config.SlowlorisTimeoutMs = 0;
    config.KeepAliveMaxRequests = 0;
    config.ReusePort = true;
    config.TcpNoDelay = true;
    config.EnableFrameCodec = false;
    config.Context = nullptr;

    HighloadServer<BenchHandler, BackendSpec> server(config);
    const ReactorError startError = server.Start();
    if (startError != ReactorError::None) {
        ftl::fmt::TextBuilder builder(line, sizeof(line));
        builder.Append("REACTOR_BENCH");
        AppendKey(builder, "case", caseName);
        AppendKey(builder, "backend", Backend::Name());
        AppendKey(builder, "configured_backend", backendLabel);
        AppendU64(builder, "fallback", 0u);
        AppendU64(builder, "workers", workers);
        AppendKey(builder, "status", "start_failed");
        PrintBuilder(builder);
        return;
    }
    const char* actualBackend = server.ActiveBackendName();
    const bool usingFallback = server.BackendUsingFallback();
    const Address clientTarget = Address::LoopbackIpv4(server.Port());
    if (clientThreads > target) {
        clientThreads = static_cast<u32>(target);
    }
    if (clientThreads == 0) {
        clientThreads = 1;
    }
    if (clientThreads > kMaxClientThreads) {
        clientThreads = kMaxClientThreads;
    }
    for (u32 t = 0; t < clientThreads; ++t) {
        for (usize i = 0; i < kFineBucketCount; ++i) {
            gFine[t][i] = 0;
        }
        for (usize i = 0; i < kCoarseBucketCount; ++i) {
            gCoarse[t][i] = 0;
        }
    }

    SharedState shared;
    ClientThreadState states[kMaxClientThreads];
    ClientThreadArg args[kMaxClientThreads];
    ftl::mt::Thread threads[kMaxClientThreads];
    u64 connectMsValues[kMaxClientThreads];
    const usize targetConnections = target;
    const u32 baseCount =
        static_cast<u32>(targetConnections / static_cast<usize>(clientThreads));
    const u32 extraCount =
        static_cast<u32>(targetConnections % static_cast<usize>(clientThreads));
    u32 spawned = 0;
    for (u32 t = 0; t < clientThreads; ++t) {
        states[t] = ClientThreadState{};
        connectMsValues[t] = 0;
        args[t].Index = t;
        args[t].Count = baseCount + (t < extraCount ? 1u : 0u);
        args[t].Target = clientTarget;
        args[t].Shared = &shared;
        args[t].State = &states[t];
        args[t].ConnectMs = &connectMsValues[t];
        ClientThreadArg* argPtr = &args[t];
        threads[t] = ftl::mt::Thread([argPtr]() noexcept {
            RunClientThread(argPtr);
        });
        if (threads[t].joinable()) {
            ++spawned;
        } else {
            shared.ConnectErrors.fetch_add(static_cast<u64>(args[t].Count),
                                           ftl::MemoryOrder::SeqCst);
        }
    }
    const u64 waitStart = BenchNowMs();
    while (shared.ReadyCount.Load(ftl::MemoryOrder::SeqCst) < spawned &&
           (BenchNowMs() - waitStart) < kConnectDeadlineMs) {
        ftl::sys::SleepNs(1000000);
    }
    const u64 connectedBefore =
        shared.ConnectedCount.Load(ftl::MemoryOrder::SeqCst);
    const u64 acceptStart = BenchNowMs();
    u64 acceptedBefore = server.Stats().Accepted;
    while (acceptedBefore < connectedBefore &&
           (BenchNowMs() - acceptStart) < 1000) {
        ftl::sys::SleepNs(1000000);
        acceptedBefore = server.Stats().Accepted;
    }
    const u64 startNs = BenchNowNs();
    const u64 cpuStartNs = CpuTimeNs();
    shared.Go.Store(1, ftl::MemoryOrder::SeqCst);
    const u64 totalSleepNs =
        measureMs * static_cast<u64>(1000000);
    const u64 halfSleepNs = totalSleepNs / static_cast<u64>(2);
    ftl::sys::SleepNs(static_cast<ftl::Int64>(halfSleepNs));
    const ProcStatus rssDuring = ReadProcStatus();
    ftl::sys::SleepNs(static_cast<ftl::Int64>(totalSleepNs - halfSleepNs));
    const u64 mainEndNs = BenchNowNs();
    shared.Stop.Store(1, ftl::MemoryOrder::SeqCst);
    for (u32 t = 0; t < clientThreads; ++t) {
        if (threads[t].joinable()) {
            threads[t].join();
        }
    }
    u64 endNs = mainEndNs;
    u64 completed = 0;
    u64 trafficErrors = 0;
    u64 maxConnectMs = 0;
    for (u32 t = 0; t < clientThreads; ++t) {
        completed += states[t].Completed;
        trafficErrors += states[t].Errors;
        if (states[t].EndNs > endNs) {
            endNs = states[t].EndNs;
        }
        if (connectMsValues[t] > maxConnectMs) {
            maxConnectMs = connectMsValues[t];
        }
    }
    const u64 cpuEndNs = CpuTimeNs();
    const ServerStats statsBeforeStop = server.Stats();
    (void)server.Stop();
    const u64 durationNs =
        endNs > startNs ? endNs - startNs : static_cast<u64>(1);
    const u64 elapsedNs =
        mainEndNs > startNs ? mainEndNs - startNs : static_cast<u64>(1);
    const double seconds =
        static_cast<double>(durationNs) / 1000000000.0;
    const double rps =
        seconds > 0.0 ? static_cast<double>(completed) / seconds : 0.0;
    const u64 p50 = PercentileUs(completed, 50, 100, clientThreads);
    const u64 p99 = PercentileUs(completed, 99, 100, clientThreads);
    const u64 p999 = PercentileUs(completed, 999, 1000, clientThreads);
    const double cpuPct =
        cpuEndNs > cpuStartNs
            ? static_cast<double>(cpuEndNs - cpuStartNs) * 100.0 /
                  static_cast<double>(elapsedNs)
            : 0.0;
    const u64 rssDelta = rssDuring.RssKb > rssBefore.RssKb
                             ? rssDuring.RssKb - rssBefore.RssKb
                             : 0;
    const u64 connected = shared.ConnectedCount.Load(ftl::MemoryOrder::SeqCst);
    const u64 connectErrors = shared.ConnectErrors.Load(ftl::MemoryOrder::SeqCst);
    const u64 accepted = statsBeforeStop.Accepted;
    const u64 established =
        accepted < connected ? accepted : connected;
    const bool limited = established < static_cast<u64>(target) ||
                         connectErrors != 0 || trafficErrors != 0 ||
                         spawned != clientThreads;
    const bool failed = completed == 0;
    const char* status = failed ? "failed" : (limited ? "limited" : "ok");

    ftl::fmt::TextBuilder builder(line, sizeof(line));
    builder.Append("REACTOR_BENCH");
    AppendKey(builder, "case", caseName);
    AppendKey(builder, "backend", actualBackend);
    AppendKey(builder, "configured_backend", backendLabel);
    AppendU64(builder, "fallback", usingFallback ? 1u : 0u);
    AppendKey(builder, "backend_mode", usingFallback ? "fallback" : "native");
    builder.Append(" mode=keepalive_small_request");
    AppendU64(builder, "workers", server.WorkerCount());
    AppendU64(builder, "client_threads", clientThreads);
    AppendU64(builder, "requested", static_cast<u64>(target));
    AppendU64(builder, "accepted", accepted);
    AppendU64(builder, "connected", connected);
    AppendU64(builder, "established", established);
    AppendU64(builder, "connections", established);
    AppendU64(builder, "connect_ms", maxConnectMs);
    AppendU64(builder, "duration_ms",
              elapsedNs / static_cast<u64>(1000000));
    AppendU64(builder, "completed_requests", completed);
    AppendU64(builder, "server_requests", statsBeforeStop.Requests);
    AppendU64(builder, "errors", connectErrors + trafficErrors);
    AppendU64(builder, "rps",
              static_cast<u64>(rps > 0.0 ? rps + 0.5 : 0.0));
    AppendU64(builder, "p50_us", p50);
    AppendU64(builder, "p99_us", p99);
    AppendU64(builder, "p999_us", p999);
    AppendU64(builder, "rss_baseline_kb", rssBefore.RssKb);
    AppendU64(builder, "rss_kb", rssDuring.RssKb);
    AppendU64(builder, "rss_delta_kb", rssDelta);
    AppendU64(builder, "cpu_pct",
              static_cast<u64>(cpuPct > 0.0 ? cpuPct + 0.5 : 0.0));
    AppendU64(builder, "threads", rssDuring.Threads);
    AppendKey(builder, "status", status);
    PrintBuilder(builder);
}

} // namespace

int main(int argc, char** argv) {
    const u64 measureMs =
        argc > 1 ? ParseMillis(argv[1]) : kDefaultMeasureMs;
    ftl::sf::EnsureHardwareClock();
    const u64 fdLimit = RaiseOpenFileLimit(40000);
    u32 hardware = ftl::mt::Thread::hardware_concurrency();
    if (hardware == 0) {
        hardware = 1;
    }
    const u32 allWorkers = hardware > 8 ? 8 : hardware;
    const u32 clientThreads = hardware > 8 ? 8 : hardware;
    char header[512];
    ftl::fmt::TextBuilder builder(header, sizeof(header));
    builder.Append("REACTOR_BENCH");
    builder.Append(" event=meta");
    builder.Append(" schema=reactor_bench_v2");
    AppendKey(builder, "native_backend",
              ReactorBackendKindName(DetectBestBackend()));
    AppendU64(builder, "measure_ms", measureMs);
    AppendU64(builder, "fd_limit", fdLimit);
    AppendU64(builder, "hardware_threads", hardware);
    AppendU64(builder, "all_workers", allWorkers);
    AppendU64(builder, "client_threads", clientThreads);
    builder.Append(" latency_unit=us");
    PrintBuilder(builder);

    RunCase<EpollBackend>("c1k_1w_epoll", "epoll", 1024, 1, clientThreads,
                          measureMs);
    RunCase<EpollBackend>("c1k_allw_epoll", "epoll", 1024, allWorkers,
                          clientThreads, measureMs);
    RunCase<PollBackend<4096>>("c1k_1w_poll", "poll", 1024, 1, clientThreads,
                               measureMs);
    RunCase<EpollBackend>("c10k_1w_epoll", "epoll", 10000, 1, clientThreads,
                          measureMs);
    RunCase<EpollBackend>("c10k_allw_epoll", "epoll", 10000, allWorkers,
                          clientThreads, measureMs);
    RunCase<BestReactorBackend>("c10k_allw_best", "best", 10000, allWorkers,
                                clientThreads, measureMs);
    RunCase<IoUringBackend<kHighloadReactorCapacity>>(
        "c10k_allw_io_uring", "io_uring", 10000, allWorkers, clientThreads,
        measureMs);
    return 0;
}
