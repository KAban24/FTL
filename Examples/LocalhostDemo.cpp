#include "network.hpp"
#include "scheduler.hpp"
#include "parallel.hpp"
#include "clock.hpp"
#include "console.hpp"
#include "diagnostics.hpp"

#include "sys.hpp"
#include "cstr.hpp"
#include "utility.hpp"

#include <signal.h>

using namespace ftl::sf;
using namespace ftl::sf::net;

namespace {

constexpr u32 kMaxClients = 8;
constexpr u16 kEchoRequest = 1;
constexpr u16 kEchoReply = 2;
constexpr usize kPayloadDataBytes = 64;
constexpr usize kPayloadBytes = 4 + kPayloadDataBytes;
constexpr usize kMaxPayloadCopy = 128;
constexpr usize kOutputBufferBytes = 16384;

volatile sig_atomic_t gStopFlag = 0;

void HandleStopSignal(int) {
    gStopFlag = 1;
}

bool ParseUnsignedLocal(const char* text, u64 maxValue, u64* out) noexcept {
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

struct PendingJob {
    int ConnIndex;
    u64 Generation;
    u16 Length;
    u8 Payload[kMaxPayloadCopy];
};

struct Completion {
    int ConnIndex;
    u64 Generation;
    u8* Data;
    usize Length;
    Completion* Next;
};

struct CompletionQueue {
    ftl::mt::Mutex Lock;
    Completion* Head;
    Completion* Tail;

    CompletionQueue() noexcept : Lock(), Head(nullptr), Tail(nullptr) {}

    void Push(Completion* completion) noexcept {
        if (completion == nullptr) {
            return;
        }
        completion->Next = nullptr;
        ftl::mt::LockGuard<ftl::mt::Mutex> guard(Lock);
        if (Tail == nullptr) {
            Head = completion;
            Tail = completion;
        } else {
            Tail->Next = completion;
            Tail = completion;
        }
    }

    Completion* Drain() noexcept {
        ftl::mt::LockGuard<ftl::mt::Mutex> guard(Lock);
        Completion* head = Head;
        Head = nullptr;
        Tail = nullptr;
        return head;
    }

    bool IsEmpty() noexcept {
        ftl::mt::LockGuard<ftl::mt::Mutex> guard(Lock);
        return Head == nullptr;
    }
};

struct ServerConnection {
    TcpStream Stream;
    bool Active;
    u64 Generation;
    FrameDecoder Decoder;
    u8 Output[kOutputBufferBytes];
    usize OutputLength;
    usize OutputSent;
    int Slot;
};

struct DemoServer {
    TcpListener Listener;
    u16 Port;
    ServerConnection Connections[kMaxClients];
    CompletionQueue Queue;
    Scheduler* Pool;
    ftl::mt::Atomic<u32> StopFlag;
    ftl::mt::Atomic<u64> RequestsHandled;
    u64 NextGeneration;
};

struct ClientResult {
    bool Ok;
    u64 Messages;
    u64 BytesSent;
    u64 TotalNs;
    u64 MaxRoundNs;
};

void FreeJob(PendingJob* job) noexcept {
    if (job != nullptr) {
        ftl::mt::dealloc(job);
    }
}

void FreeCompletion(Completion* completion) noexcept {
    if (completion == nullptr) {
        return;
    }
    if (completion->Data != nullptr) {
        ftl::mt::dealloc(completion->Data);
    }
    ftl::mt::dealloc(completion);
}

void ProcessEchoJob(DemoServer* server, PendingJob* job) noexcept {
    Completion* completion = static_cast<Completion*>(
        ftl::mt::alloc(sizeof(Completion)));
    if (completion == nullptr) {
        FreeJob(job);
        return;
    }
    const usize frameBytes = 16u + static_cast<usize>(job->Length);
    u8* data = static_cast<u8*>(ftl::mt::alloc(frameBytes));
    if (data == nullptr) {
        ftl::mt::dealloc(completion);
        FreeJob(job);
        return;
    }
    usize written = 0;
    if (EncodeFrame(kEchoReply, 0, ByteSpan(job->Payload, job->Length),
                    MutableByteSpan(data, frameBytes), &written, 256) !=
        NetError::None) {
        ftl::mt::dealloc(data);
        ftl::mt::dealloc(completion);
        FreeJob(job);
        return;
    }
    completion->ConnIndex = job->ConnIndex;
    completion->Generation = job->Generation;
    completion->Data = data;
    completion->Length = written;
    completion->Next = nullptr;
    server->Queue.Push(completion);
    server->RequestsHandled.fetch_add(1u, ftl::mt::MemoryOrder::Relaxed);
    FreeJob(job);
}

void CloseServerConnection(ServerConnection& connection) noexcept {
    if (connection.Active) {
        (void)connection.Stream.Close();
    }
    connection.Active = false;
    connection.OutputLength = 0;
    connection.OutputSent = 0;
    connection.Decoder.Reset();
    ++connection.Generation;
}

bool FlushConnection(ServerConnection& connection) noexcept {
    while (connection.Active && connection.OutputSent < connection.OutputLength) {
        const SocketIoResult sent = connection.Stream.Handle().Send(
            connection.Output + connection.OutputSent,
            connection.OutputLength - connection.OutputSent);
        if (sent.Bytes > 0) {
            connection.OutputSent += sent.Bytes;
            if (sent.Error == SocketError::None) {
                continue;
            }
        }
        if (sent.Error == SocketError::WouldBlock) {
            return true;
        }
        CloseServerConnection(connection);
        return false;
    }
    if (connection.Active && connection.OutputSent >= connection.OutputLength) {
        connection.OutputLength = 0;
        connection.OutputSent = 0;
    }
    return connection.Active;
}

void AppendOutput(ServerConnection& connection, const u8* data, usize size) noexcept {
    if (!connection.Active || size == 0) {
        return;
    }
    if (connection.OutputSent != 0) {
        const usize remaining = connection.OutputLength - connection.OutputSent;
        if (remaining != 0) {
            ftl::mem::Move(connection.Output, connection.Output + connection.OutputSent,
                         remaining);
        }
        connection.OutputLength = remaining;
        connection.OutputSent = 0;
    }
    if (size > sizeof(connection.Output) - connection.OutputLength) {
        CloseServerConnection(connection);
        return;
    }
    ftl::mem::Copy(connection.Output + connection.OutputLength, data, size);
    connection.OutputLength += size;
}

void SubmitDecodedFrames(DemoServer& server, ServerConnection& connection,
                         const u8* incoming, usize incomingSize) noexcept {
    if (connection.Decoder.Append(incoming, incomingSize) != NetError::None) {
        CloseServerConnection(connection);
        return;
    }
    for (;;) {
        FrameView frame{};
        NetError error = NetError::None;
        if (!connection.Decoder.NextFrame(&frame, &error)) {
            if (error != NetError::NeedMoreData && error != NetError::None) {
                CloseServerConnection(connection);
            }
            break;
        }
        if (frame.Type != kEchoRequest || frame.Payload.Length > kMaxPayloadCopy) {
            CloseServerConnection(connection);
            break;
        }
        PendingJob* job = static_cast<PendingJob*>(ftl::mt::alloc(sizeof(PendingJob)));
        if (job == nullptr) {
            CloseServerConnection(connection);
            break;
        }
        job->ConnIndex = connection.Slot;
        job->Generation = connection.Generation;
        job->Length = static_cast<u16>(frame.Payload.Length);
        if (frame.Payload.Length != 0) {
            ftl::mem::Copy(job->Payload, frame.Payload.Data, frame.Payload.Length);
        }
        if (!server.Pool->Submit([&server, job]() noexcept {
                ProcessEchoJob(&server, job);
            })) {
            FreeJob(job);
            CloseServerConnection(connection);
            break;
        }
    }
}

void RunDemoServer(DemoServer* server) noexcept {
    while (gStopFlag == 0 && server->StopFlag.load(ftl::mt::MemoryOrder::Acquire) == 0u) {
        Completion* completed = server->Queue.Drain();
        while (completed != nullptr) {
            Completion* next = completed->Next;
            if (completed->ConnIndex >= 0 &&
                completed->ConnIndex < static_cast<int>(kMaxClients)) {
                ServerConnection& connection = server->Connections[completed->ConnIndex];
                if (connection.Active &&
                    connection.Generation == completed->Generation) {
                    AppendOutput(connection, completed->Data, completed->Length);
                    if (connection.Active) {
                        (void)FlushConnection(connection);
                    }
                }
            }
            FreeCompletion(completed);
            completed = next;
        }
        PollFd fds[kMaxClients + 1];
        int map[kMaxClients + 1];
        usize count = 0;
        fds[count].Handle = server->Listener.Native();
        fds[count].Events = PollEvent::Readable;
        fds[count].Revents = PollEvent::None;
        map[count] = -1;
        ++count;
        for (usize i = 0; i < kMaxClients; ++i) {
            const ServerConnection& connection = server->Connections[i];
            if (!connection.Active) {
                continue;
            }
            fds[count].Handle = connection.Stream.Native();
            PollEvent events = PollEvent::Readable;
            if (connection.OutputSent < connection.OutputLength) {
                events |= PollEvent::Writable;
            }
            fds[count].Events = events;
            fds[count].Revents = PollEvent::None;
            map[count] = static_cast<int>(i);
            ++count;
        }
        i32 ready = 0;
        if (!Poll(fds, count, 5, &ready).Ok()) {
            break;
        }
        if (ready <= 0) {
            continue;
        }
        if (HasEvent(fds[0].Revents, PollEvent::Readable)) {
            Socket child;
            if (server->Listener.Handle().Accept(nullptr, &child).Ok()) {
                TcpStream stream(ftl::Move(child));
                (void)stream.SetNonBlocking(true);
                (void)stream.SetNoDelay(true);
                usize slot = kMaxClients;
                for (usize i = 0; i < kMaxClients; ++i) {
                    if (!server->Connections[i].Active) {
                        slot = i;
                        break;
                    }
                }
                if (slot == kMaxClients) {
                    (void)stream.Close();
                } else {
                    ServerConnection& connection = server->Connections[slot];
                    connection.Stream = ftl::Move(stream);
                    connection.Active = true;
                    connection.Generation = server->NextGeneration++;
                    connection.Slot = static_cast<int>(slot);
                    connection.OutputLength = 0;
                    connection.OutputSent = 0;
                    connection.Decoder.Reset();
                }
            }
        }
        for (usize k = 1; k < count; ++k) {
            const int index = map[k];
            if (index < 0 || index >= static_cast<int>(kMaxClients)) {
                continue;
            }
            ServerConnection& connection = server->Connections[index];
            if (!connection.Active) {
                continue;
            }
            const PollEvent events = fds[k].Revents;
            if (HasEvent(events, PollEvent::Error) ||
                HasEvent(events, PollEvent::Invalid)) {
                CloseServerConnection(connection);
                continue;
            }
            if (HasEvent(events, PollEvent::Writable) &&
                connection.OutputSent < connection.OutputLength) {
                if (!FlushConnection(connection)) {
                    continue;
                }
            }
            if (HasEvent(events, PollEvent::Readable)) {
                u8 buffer[2048];
                const SocketIoResult received =
                    connection.Stream.Handle().Recv(buffer, sizeof(buffer));
                if (received.Error == SocketError::WouldBlock) {
                    continue;
                }
                if (received.Error != SocketError::None || received.Bytes == 0) {
                    CloseServerConnection(connection);
                    continue;
                }
                SubmitDecodedFrames(*server, connection, buffer, received.Bytes);
            } else if (HasEvent(events, PollEvent::HangUp)) {
                CloseServerConnection(connection);
            }
        }
    }
    Completion* remaining = server->Queue.Drain();
    while (remaining != nullptr) {
        Completion* next = remaining->Next;
        FreeCompletion(remaining);
        remaining = next;
    }
    for (usize i = 0; i < kMaxClients; ++i) {
        if (server->Connections[i].Active) {
            CloseServerConnection(server->Connections[i]);
        }
    }
}

bool RecvExact(Socket& socket, u8* out, usize need, u64 deadlineNs) noexcept {
    usize got = 0;
    while (got < need) {
        const u64 now = ftl::sf::time::NowNs();
        if (now >= deadlineNs) {
            return false;
        }
        const u64 remainingNs = deadlineNs - now;
        u64 waitMs = remainingNs / 1000000ull;
        if (waitMs > 1000ull) {
            waitMs = 1000ull;
        }
        if (waitMs == 0ull) {
            waitMs = 1ull;
        }
        PollFd fd;
        fd.Handle = socket.Native();
        fd.Events = PollEvent::Readable;
        fd.Revents = PollEvent::None;
        i32 ready = 0;
        if (!Poll(&fd, 1, static_cast<i32>(waitMs), &ready).Ok() || ready <= 0) {
            continue;
        }
        const SocketIoResult received = socket.Recv(out + got, need - got);
        if (received.Error == SocketError::WouldBlock) {
            continue;
        }
        if (received.Error != SocketError::None || received.Bytes == 0) {
            return false;
        }
        got += received.Bytes;
    }
    return true;
}

void BuildPatternPayload(u8* payload, u32 sequence) noexcept {
    ByteWriter writer(MutableByteSpan(payload, kPayloadBytes), Endian::Big);
    (void)writer.WriteU32(sequence);
    for (usize i = 0; i < kPayloadDataBytes; ++i) {
        payload[4 + i] = static_cast<u8>((sequence * 31u + static_cast<u32>(i) * 7u) & 0xFFu);
    }
}

bool VerifyPatternPayload(ByteSpan payload, u32 expectedSequence) noexcept {
    if (payload.Length != kPayloadBytes) {
        return false;
    }
    ByteReader reader(payload, Endian::Big);
    u32 sequence = 0;
    if (!reader.ReadU32(&sequence) || sequence != expectedSequence) {
        return false;
    }
    for (usize i = 0; i < kPayloadDataBytes; ++i) {
        const u8 expected =
            static_cast<u8>((sequence * 31u + static_cast<u32>(i) * 7u) & 0xFFu);
        if (payload.Data[4 + i] != expected) {
            return false;
        }
    }
    return true;
}

void RunPipelineClient(const Address& address, u32 rounds, u32 batch,
                       ClientResult* result) noexcept {
    *result = ClientResult{};
    TcpStream stream;
    if (!TcpStream::Connect(address, &stream, 1500).Ok()) {
        return;
    }
    (void)stream.SetNoDelay(true);
    const usize maxBatchBytes = 128u * 256u;
    u8* sendBuffer = static_cast<u8*>(ftl::mt::alloc(maxBatchBytes));
    u8* recvBuffer = static_cast<u8*>(ftl::mt::alloc(maxBatchBytes));
    bool* seen = static_cast<bool*>(ftl::mt::alloc(sizeof(bool) * 128u));
    if (sendBuffer == nullptr || recvBuffer == nullptr || seen == nullptr) {
        if (sendBuffer != nullptr) {
            ftl::mt::dealloc(sendBuffer);
        }
        if (recvBuffer != nullptr) {
            ftl::mt::dealloc(recvBuffer);
        }
        if (seen != nullptr) {
            ftl::mt::dealloc(seen);
        }
        return;
    }
    bool ok = true;
    u64 totalNs = 0;
    u64 maxRoundNs = 0;
    u64 messages = 0;
    u64 bytesSent = 0;
    const u64 globalDeadline = ftl::sf::time::NowNs() + 12000000000ull;
    for (u32 round = 0; round < rounds && ok; ++round) {
        usize offset = 0;
        for (u32 i = 0; i < batch; ++i) {
            const u32 sequence = round * batch + i;
            u8 payload[kPayloadBytes];
            BuildPatternPayload(payload, sequence);
            usize written = 0;
            if (EncodeFrame(kEchoRequest, 0, ByteSpan(payload, kPayloadBytes),
                            MutableByteSpan(sendBuffer + offset, maxBatchBytes - offset),
                            &written, 256) != NetError::None) {
                ok = false;
                break;
            }
            offset += written;
        }
        if (!ok) {
            break;
        }
        const usize expectedResponseBytes = offset;
        const u64 startNs = ftl::sf::time::NowNs();
        if (!stream.SendAll(sendBuffer, offset, 1000).Ok()) {
            ok = false;
            break;
        }
        if (!RecvExact(stream.Handle(), recvBuffer, expectedResponseBytes,
                       globalDeadline > startNs + 3000000000ull
                           ? startNs + 3000000000ull
                           : globalDeadline)) {
            ok = false;
            break;
        }
        const u64 elapsed = ftl::sf::time::NowNs() - startNs;
        totalNs += elapsed;
        if (elapsed > maxRoundNs) {
            maxRoundNs = elapsed;
        }
        for (u32 i = 0; i < batch; ++i) {
            seen[i] = false;
        }
        usize consumedTotal = 0;
        for (u32 i = 0; i < batch; ++i) {
            FrameView frame{};
            usize consumed = 0;
            if (TryDecodeFrame(ByteSpan(recvBuffer + consumedTotal,
                                        expectedResponseBytes - consumedTotal),
                               &frame, &consumed, 256, true) != NetError::None) {
                ok = false;
                break;
            }
            if (frame.Type != kEchoReply) {
                ok = false;
                break;
            }
            ByteReader reader(frame.Payload, Endian::Big);
            u32 sequence = 0;
            if (!reader.ReadU32(&sequence) || sequence < round * batch ||
                sequence >= (round + 1u) * batch) {
                ok = false;
                break;
            }
            const u32 localIndex = sequence - round * batch;
            if (seen[localIndex]) {
                ok = false;
                break;
            }
            seen[localIndex] = true;
            if (!VerifyPatternPayload(frame.Payload, sequence)) {
                ok = false;
                break;
            }
            consumedTotal += consumed;
        }
        if (!ok || consumedTotal != expectedResponseBytes) {
            ok = false;
            break;
        }
        for (u32 i = 0; i < batch; ++i) {
            if (!seen[i]) {
                ok = false;
                break;
            }
        }
        messages += batch;
        bytesSent += offset;
    }
    (void)stream.Close();
    ftl::mt::dealloc(sendBuffer);
    ftl::mt::dealloc(recvBuffer);
    ftl::mt::dealloc(seen);
    result->Ok = ok;
    result->Messages = messages;
    result->BytesSent = bytesSent;
    result->TotalNs = totalNs;
    result->MaxRoundNs = maxRoundNs;
}

u32 Mix32(u32 value) noexcept {
    u32 mixed = value * 2654435761u;
    mixed ^= mixed >> 15;
    mixed *= 2246822519u;
    mixed ^= mixed >> 13;
    mixed *= 3266489917u;
    mixed ^= mixed >> 16;
    return mixed;
}

u64 ComputeScalar(const u32* input, u32* output, usize count) noexcept {
    u64 checksum = 1469598103934665603ull;
    for (usize i = 0; i < count; ++i) {
        u32 value = input[i];
        for (u32 round = 0; round < 8; ++round) {
            value = Mix32(value + round);
        }
        output[i] = value;
        checksum ^= static_cast<u64>(value);
        checksum *= 1099511628211ull;
    }
    return checksum;
}

struct ComputeOutput {
    u64 ScalarNs;
    u64 ParallelNs;
    u64 ScalarChecksum;
    u64 ParallelChecksum;
    bool Ok;
};

void RunComputeBenchmark(Scheduler& pool, usize count, ComputeOutput* out) noexcept {
    u32* input = new u32[count];
    u32* scalarOut = new u32[count];
    u32* parallelOut = new u32[count];
    u32 state = 0x12345678u;
    for (usize i = 0; i < count; ++i) {
        state = state * 1664525u + 1013904223u;
        input[i] = state;
    }
    const u64 scalarStart = ftl::sf::time::NowNs();
    const u64 scalarChecksum = ComputeScalar(input, scalarOut, count);
    const u64 scalarNs = ftl::sf::time::NowNs() - scalarStart;
    const u64 parallelStart = ftl::sf::time::NowNs();
    ftl::mt::ParallelOptions options;
    options.mode = ftl::mt::ExecMode::Static;
    options.elementBytes = 4;
    options.minParallelCount = 1;
    (void)ftl::mt::ParallelFor(
        pool, parallelOut, count,
        [input, parallelOut](usize index) noexcept {
            u32 value = input[index];
            for (u32 round = 0; round < 8; ++round) {
                value = Mix32(value + round);
            }
            parallelOut[index] = value;
        },
        options);
    const u64 parallelNs = ftl::sf::time::NowNs() - parallelStart;
    u64 parallelChecksum = 1469598103934665603ull;
    for (usize i = 0; i < count; ++i) {
        parallelChecksum ^= static_cast<u64>(parallelOut[i]);
        parallelChecksum *= 1099511628211ull;
    }
    bool equal = scalarChecksum == parallelChecksum;
    for (usize i = 0; i < count && equal; ++i) {
        if (scalarOut[i] != parallelOut[i]) {
            equal = false;
        }
    }
    out->ScalarNs = scalarNs;
    out->ParallelNs = parallelNs;
    out->ScalarChecksum = scalarChecksum;
    out->ParallelChecksum = parallelChecksum;
    out->Ok = equal;
    delete[] input;
    delete[] scalarOut;
    delete[] parallelOut;
}

struct Options {
    bool Smoke;
    bool Help;
    u32 Clients;
    u32 Rounds;
    u32 Batch;
    u32 Threads;
    u32 ComputeCount;
};

bool ParseOptions(int argc, char** argv, Options* options) noexcept {
    options->Smoke = false;
    options->Help = false;
    options->Clients = 4;
    options->Rounds = 40;
    options->Batch = 64;
    options->Threads = 4;
    options->ComputeCount = 1000000;
    for (int i = 1; i < argc; ++i) {
        const char* arg = argv[i];
        if (ftl::cstr::Cmp(arg, "--smoke") == 0) {
            options->Smoke = true;
        } else if (ftl::cstr::Cmp(arg, "--help") == 0) {
            options->Help = true;
        } else if (ftl::cstr::Cmp(arg, "--clients") == 0 && i + 1 < argc) {
            u64 value = 0;
            if (!ParseUnsignedLocal(argv[++i], kMaxClients, &value) || value == 0) {
                return false;
            }
            options->Clients = static_cast<u32>(value);
        } else if (ftl::cstr::Cmp(arg, "--rounds") == 0 && i + 1 < argc) {
            u64 value = 0;
            if (!ParseUnsignedLocal(argv[++i], 100000, &value) || value == 0) {
                return false;
            }
            options->Rounds = static_cast<u32>(value);
        } else if (ftl::cstr::Cmp(arg, "--batch") == 0 && i + 1 < argc) {
            u64 value = 0;
            if (!ParseUnsignedLocal(argv[++i], 128, &value) || value == 0) {
                return false;
            }
            options->Batch = static_cast<u32>(value);
        } else if (ftl::cstr::Cmp(arg, "--threads") == 0 && i + 1 < argc) {
            u64 value = 0;
            if (!ParseUnsignedLocal(argv[++i], 32, &value) || value == 0) {
                return false;
            }
            options->Threads = static_cast<u32>(value);
        } else if (ftl::cstr::Cmp(arg, "--compute") == 0 && i + 1 < argc) {
            u64 value = 0;
            if (!ParseUnsignedLocal(argv[++i], 50000000, &value) || value == 0) {
                return false;
            }
            options->ComputeCount = static_cast<u32>(value);
        } else {
            return false;
        }
    }
    if (options->Smoke) {
        if (options->Rounds == 40) {
            options->Rounds = 15;
        }
        if (options->ComputeCount == 1000000) {
            options->ComputeCount = 200000;
        }
    }
    return true;
}

void WatchdogMain(ftl::mt::Atomic<u32>* done) noexcept {
    for (u32 i = 0; i < 150u; ++i) {
        if (done->load(ftl::mt::MemoryOrder::Acquire) != 0u || gStopFlag != 0) {
            return;
        }
        ftl::mt::ThisThread::sleep_for(100000000ull);
    }
    ftl::print("LocalhostDemo timeout: aborting");
    ftl::sys::ExitProcess(3);
}

}

int main(int argc, char** argv) {
    Options options{};
    if (!ParseOptions(argc, argv, &options)) {
        ftl::print("usage: localhost_demo [--smoke] [--clients n] [--rounds n] [--batch n] [--threads n]");
        return 2;
    }
    if (options.Help) {
        ftl::print("usage: localhost_demo [--smoke] [--clients n] [--rounds n] [--batch n] [--threads n]");
        return 0;
    }
    ftl::sf::diag::SetEnabled(false);
    static_cast<void>(::signal(SIGINT, HandleStopSignal));
    static_cast<void>(::signal(SIGTERM, HandleStopSignal));
#ifdef SIGPIPE
    static_cast<void>(::signal(SIGPIPE, SIG_IGN));
#endif
    gStopFlag = 0;

    Scheduler pool(options.Threads, 4096);
    if (!pool.Start()) {
        ftl::print("LocalhostDemo failed to start scheduler");
        return 1;
    }
    DemoServer server;
    server.Pool = &pool;
    server.StopFlag.store(0u);
    server.RequestsHandled.store(0ull);
    server.NextGeneration = 1;
    for (usize i = 0; i < kMaxClients; ++i) {
        server.Connections[i].Active = false;
        server.Connections[i].Generation = 0;
        server.Connections[i].OutputLength = 0;
        server.Connections[i].OutputSent = 0;
        server.Connections[i].Slot = static_cast<int>(i);
    }
    bool initOk = server.Listener.OpenIpv4().Ok();
    if (initOk) {
        initOk = server.Listener.SetNonBlocking(true).Ok();
    }
    if (initOk) {
        initOk = server.Listener.BindAndListen(Address::LoopbackIpv4(0), 32, true).Ok();
    }
    Address localAddress;
    if (initOk) {
        initOk = server.Listener.LocalAddress(&localAddress).Ok();
    }
    if (!initOk) {
        ftl::print("LocalhostDemo failed to bind listener");
        (void)pool.Stop(true);
        return 1;
    }
    server.Port = localAddress.Port();
    ftl::print("LocalhostDemo tcp", server.Port, "clients", options.Clients,
               "workers", options.Threads, "batch", options.Batch,
               "rounds", options.Rounds, options.Smoke ? "smoke" : "live");

    Address target = Address::LoopbackIpv4(server.Port);
    ClientResult clientResults[kMaxClients];
    for (u32 i = 0; i < kMaxClients; ++i) {
        clientResults[i] = ClientResult{};
    }
    ftl::mt::Atomic<u32> watchdogDone(0u);
    ftl::mt::Thread serverThread([&server]() noexcept {
        RunDemoServer(&server);
    });
    ftl::mt::Thread clientThreads[kMaxClients];
    for (u32 i = 0; i < options.Clients; ++i) {
        clientThreads[i] = ftl::mt::Thread(
            [&target, &options, &clientResults, i]() noexcept {
                RunPipelineClient(target, options.Rounds, options.Batch,
                                  &clientResults[i]);
            });
    }
    ftl::mt::Thread watchdog([&watchdogDone]() noexcept {
        WatchdogMain(&watchdogDone);
    });
    for (u32 i = 0; i < options.Clients; ++i) {
        clientThreads[i].join();
    }
    (void)pool.Stop(true);
    server.StopFlag.store(1u, ftl::mt::MemoryOrder::Release);
    serverThread.join();
    const u64 serverHandled =
        server.RequestsHandled.load(ftl::mt::MemoryOrder::Acquire);
    const bool queueEmpty = server.Queue.IsEmpty();
    (void)server.Listener.Close();

    bool clientsOk = true;
    u64 totalMessages = 0;
    u64 totalBytes = 0;
    u64 totalNs = 0;
    u64 maxRoundNs = 0;
    for (u32 i = 0; i < options.Clients; ++i) {
        clientsOk = clientsOk && clientResults[i].Ok;
        totalMessages += clientResults[i].Messages;
        totalBytes += clientResults[i].BytesSent;
        if (clientResults[i].TotalNs > totalNs) {
            totalNs = clientResults[i].TotalNs;
        }
        if (clientResults[i].MaxRoundNs > maxRoundNs) {
            maxRoundNs = clientResults[i].MaxRoundNs;
        }
    }
    const double elapsedSeconds =
        totalNs > 0 ? static_cast<double>(totalNs) / 1e9 : 0.0;
    const double messagesPerSecond =
        elapsedSeconds > 0.0 ? static_cast<double>(totalMessages) / elapsedSeconds : 0.0;
    const double megabytesPerSecond =
        elapsedSeconds > 0.0
            ? static_cast<double>(totalBytes) / (1024.0 * 1024.0) / elapsedSeconds
            : 0.0;
    const double averageRoundUs =
        options.Clients > 0 && options.Rounds > 0
            ? static_cast<double>(totalNs) /
                  (1000.0 * static_cast<double>(options.Clients) *
                   static_cast<double>(options.Rounds))
            : 0.0;
    ftl::print("pipeline", "messages", totalMessages,
               "serverHandled", serverHandled,
               "queueEmpty", queueEmpty,
               "msgsPerSec", messagesPerSecond, "mibPerSec", megabytesPerSecond,
               "avgRoundUs", averageRoundUs,
               "maxRoundUs", static_cast<double>(maxRoundNs) / 1000.0);

    const bool poolRestarted = pool.Start();
    ComputeOutput compute{};
    if (poolRestarted) {
        RunComputeBenchmark(pool, static_cast<usize>(options.ComputeCount), &compute);
        (void)pool.Stop(true);
    }
    watchdogDone.store(1u, ftl::mt::MemoryOrder::Release);
    watchdog.join();
    const double scalarMs = static_cast<double>(compute.ScalarNs) / 1e6;
    const double parallelMs = static_cast<double>(compute.ParallelNs) / 1e6;
    const double speedup = compute.ParallelNs > 0
                               ? static_cast<double>(compute.ScalarNs) /
                                     static_cast<double>(compute.ParallelNs)
                               : 0.0;
    ftl::print("compute", "elements", options.ComputeCount,
               "scalarMs", scalarMs, "parallelMs", parallelMs,
               "speedup", speedup, "checksumMatch", compute.Ok);

    if (options.Smoke) {
        const bool ok = clientsOk && totalMessages > 0 &&
                        serverHandled == totalMessages && queueEmpty &&
                        compute.Ok && messagesPerSecond > 0.0;
        if (!ok) {
            ftl::print("LocalhostDemo smoke FAILED");
            return 1;
        }
        ftl::print("LocalhostDemo smoke OK", "messages", totalMessages,
                   "msgsPerSec", messagesPerSecond, "avgRoundUs", averageRoundUs,
                   "speedup", speedup);
        return 0;
    }
    if (!clientsOk || !compute.Ok) {
        ftl::print("LocalhostDemo finished with errors");
        return 1;
    }
    return 0;
}
