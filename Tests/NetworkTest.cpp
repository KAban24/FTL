#include "network.hpp"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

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
            std::abort();                                                       \
        }                                                                       \
    } while (false)

void TestSpans() {
    u8 bytes[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    ByteSpan view(bytes, 8);
    CHECK(view.Length == 8);
    CHECK(!view.Empty());
    ByteSpan slice;
    CHECK(view.TrySlice(2, 4, &slice));
    CHECK(slice.Length == 4);
    CHECK(slice.Data[0] == 3);
    CHECK(!view.TrySlice(7, 2, &slice));
    CHECK(!view.TrySlice(9, 0, &slice));
    CHECK(!view.TrySlice(0, 0, nullptr));
    MutableByteSpan mutableView(bytes, 8);
    MutableByteSpan mutableSlice;
    CHECK(mutableView.TrySlice(3, 2, &mutableSlice));
    mutableSlice.Data[0] = 99;
    CHECK(bytes[3] == 99);
    CHECK(!mutableView.TrySlice(8, 1, &mutableSlice));
}

void TestBuffer() {
    Buffer buffer;
    CHECK(buffer.Empty());
    CHECK(buffer.Size() == 0);
    CHECK(buffer.Capacity() == 0);
    CHECK(buffer.Valid());
    CHECK(buffer.Append("hello", 5));
    CHECK(buffer.Size() == 5);
    CHECK(std::memcmp(buffer.Data(), "hello", 5) == 0);
    CHECK(buffer.Append(ByteSpan(" world", 6)));
    CHECK(buffer.Size() == 11);
    CHECK(std::memcmp(buffer.Data(), "hello world", 11) == 0);

    Buffer copy;
    CHECK(copy.Append("hello world", 11));
    copy.Clear();
    CHECK(copy.Empty());

    // Reserve preserves existing bytes.
    for (usize i = 0; i < 200; ++i) {
        CHECK(buffer.Push(static_cast<u8>(i)));
    }
    CHECK(buffer.Size() == 211);
    CHECK(std::memcmp(buffer.Data(), "hello world", 11) == 0);
    CHECK(buffer.Data()[11] == 0);

    // Resize zero-fills new bytes.
    CHECK(buffer.Resize(250));
    for (usize i = 211; i < 250; ++i) {
        CHECK(buffer.Data()[i] == 0);
    }
    CHECK(buffer.Resize(10));
    CHECK(buffer.Size() == 10);

    // Move semantics transfer ownership and leave source empty.
    Buffer moved(static_cast<usize>(64));
    CHECK(moved.Capacity() >= 64);
    CHECK(moved.Append("xyz", 3));
    Buffer target;
    target = static_cast<Buffer&&>(moved);
    CHECK(moved.Empty());
    CHECK(moved.Capacity() == 0);
    CHECK(target.Size() == 3);
    CHECK(std::memcmp(target.Data(), "xyz", 3) == 0);

    // Self-append must survive reallocation.
    Buffer selfAppend;
    CHECK(selfAppend.Append("abcd", 4));
    CHECK(selfAppend.Append(selfAppend.View()));
    CHECK(selfAppend.Size() == 8);
    CHECK(std::memcmp(selfAppend.Data(), "abcdabcd", 8) == 0);
    CHECK(selfAppend.Append(selfAppend.View()));
    CHECK(selfAppend.Size() == 16);
    CHECK(std::memcmp(selfAppend.Data(), "abcdabcdabcdabcd", 16) == 0);

    // Consume shifts remaining bytes.
    Buffer consume;
    CHECK(consume.Append("abcdef", 6));
    CHECK(consume.Consume(2));
    CHECK(consume.Size() == 4);
    CHECK(std::memcmp(consume.Data(), "cdef", 4) == 0);
    CHECK(consume.Consume(10) == false);
    CHECK(consume.Consume(4));
    CHECK(consume.Empty());

    // Commit exposes pre-written bytes without clearing them.
    Buffer committed(32);
    committed.Data()[0] = 0x11;
    committed.Data()[1] = 0x22;
    CHECK(committed.Commit(2));
    CHECK(committed.Size() == 2);
    CHECK(committed.Data()[0] == 0x11 && committed.Data()[1] == 0x22);
    CHECK(!committed.Commit(33));
    CHECK(committed.Commit(1));
    CHECK(committed.Size() == 1);

    // Overflow must fail without allocation or UB.
    Buffer overflow;
    CHECK(!overflow.Resize(static_cast<usize>(-1)));
    CHECK(!overflow.Append(nullptr, 1));
    CHECK(overflow.Append(nullptr, 0));
    CHECK(overflow.Valid());

    // An in-buffer source outside committed data is rejected instead of
    // becoming a dangling pointer if the append reallocates.
    Buffer overlap;
    CHECK(overlap.Append("abcd", 4));
    CHECK(overlap.Reserve(64));
    CHECK(!overlap.Append(overlap.Data() + 3, 2));
    CHECK(overlap.Size() == 4);
    CHECK(std::memcmp(overlap.Data(), "abcd", 4) == 0);
}

void TestBufferPool() {
    BufferPool pool(128, 3);
    CHECK(pool.BlockSize() == 128);
    CHECK(pool.Capacity() == 3);

    Buffer a = pool.Acquire();
    Buffer b = pool.Acquire();
    Buffer c = pool.Acquire();
    Buffer d = pool.Acquire();
    CHECK(!a.Empty() || a.Capacity() == 128);
    CHECK(a.Capacity() == 128);
    CHECK(b.Capacity() == 128);
    CHECK(c.Capacity() == 128);
    CHECK(d.Capacity() == 0 && d.Empty());
    CHECK(a.Valid());
    CHECK(a.Append("pool", 4));
    CHECK(a.Size() == 4);

    BufferPool::Stats stats = pool.GetStats();
    CHECK(stats.Allocated == 3);
    CHECK(stats.InUse == 3);
    CHECK(stats.Exhausted == 1);
    CHECK(stats.Misses == 3);

    pool.Release(static_cast<Buffer&&>(a));
    CHECK(a.Empty());
    CHECK(a.Capacity() == 0);
    Buffer reused = pool.Acquire();
    CHECK(reused.Capacity() == 128);
    CHECK(reused.Empty());
    pool.Release(static_cast<Buffer&&>(reused));
    pool.Release(static_cast<Buffer&&>(b));
    pool.Release(static_cast<Buffer&&>(c));

    stats = pool.GetStats();
    CHECK(stats.Cached == 3);
    CHECK(stats.InUse == 0);
    CHECK(stats.Hits == 1);

    // Foreign buffer release is accounted and still freed correctly.
    Buffer foreign(64);
    CHECK(foreign.Append("foreign", 7));
    pool.Release(static_cast<Buffer&&>(foreign));
    CHECK(foreign.Empty());
    stats = pool.GetStats();
    CHECK(stats.ForeignReleases == 1);

    // RAII pool lifetime: dropping an acquired Buffer without Release returns
    // the block to the pool and keeps accounting balanced.
    {
        Buffer temporary = pool.Acquire();
        CHECK(temporary.Capacity() == 128);
        CHECK(temporary.Append("raii", 4));
    }
    stats = pool.GetStats();
    CHECK(stats.InUse == 0);
    CHECK(stats.Cached == 3);
    CHECK(stats.Allocated == 3);
    Buffer reusedAgain = pool.Acquire();
    CHECK(reusedAgain.Capacity() == 128);
    CHECK(reusedAgain.Empty());
    pool.Release(static_cast<Buffer&&>(reusedAgain));
    CHECK(pool.GetStats().InUse == 0);

    // Releasing a pooled buffer into another pool routes it to its owner.
    BufferPool otherPool(128, 2);
    Buffer borrowed = otherPool.Acquire();
    CHECK(borrowed.Capacity() == 128);
    pool.Release(static_cast<Buffer&&>(borrowed));
    CHECK(borrowed.Empty());
    stats = otherPool.GetStats();
    CHECK(stats.InUse == 0);
    CHECK(stats.Cached == 1);
    CHECK(pool.GetStats().ForeignReleases == 2);

    // Buffers may outlive the pool object; owner state stays alive and cached
    // blocks are freed when the pool is destroyed.
    BufferPool* heapPool = new BufferPool(128, 4);
    Buffer live = heapPool->Acquire();
    CHECK(live.Capacity() == 128);
    CHECK(live.Append("live-buffer", 11));
    Buffer cachedBlock = heapPool->Acquire();
    CHECK(cachedBlock.Append("cached", 6));
    heapPool->Release(static_cast<Buffer&&>(cachedBlock));
    CHECK(heapPool->GetStats().Cached == 1);
    delete heapPool;
    CHECK(live.Size() == 11);
    CHECK(std::memcmp(live.Data(), "live-buffer", 11) == 0);
    live = Buffer{};

    // A buffer that outgrew its block drops the pool reference before release.
    BufferPool* growthPool = new BufferPool(64, 1);
    Buffer grown = growthPool->Acquire();
    CHECK(grown.Capacity() == 64);
    char largeText[73] = {};
    for (usize i = 0; i < 72; ++i) {
        largeText[i] = static_cast<char>('a' + (i % 26));
    }
    largeText[72] = '\0';
    CHECK(grown.Append(largeText, 72));
    CHECK(grown.Capacity() >= 72);
    delete growthPool;
    CHECK(grown.Size() == 72);
    CHECK(std::memcmp(grown.Data(), largeText, 72) == 0);
    grown = Buffer{};

    // Concurrent pool validation.
    BufferPool concurrentPool(256, 16);
    std::atomic<int> acquired{0};
    std::atomic<bool> failed{false};
    const auto worker = [&](int id) {
        for (int i = 0; i < 2000; ++i) {
            Buffer buffer = concurrentPool.Acquire();
            if (buffer.Capacity() != 256) {
                failed.store(true);
                return;
            }
            const u8 value = static_cast<u8>((id + i) & 0xFF);
            if (!buffer.Append(&value, 1)) {
                failed.store(true);
                return;
            }
            acquired.fetch_add(1, std::memory_order_relaxed);
            concurrentPool.Release(static_cast<Buffer&&>(buffer));
        }
    };
    ftl::mt::Thread workers[4];
    for (int i = 0; i < 4; ++i) {
        workers[i] = ftl::mt::Thread([&, i] { worker(i); });
    }
    for (int i = 0; i < 4; ++i) {
        workers[i].join();
    }
    CHECK(!failed.load());
    CHECK(acquired.load() == 8000);
    CHECK(concurrentPool.GetStats().InUse == 0);
}

void TestCodecs() {
    u8 buffer[64] = {};
    ByteWriter writer(MutableByteSpan(buffer, sizeof(buffer)), Endian::Big);
    CHECK(writer.WriteU8(0xAB));
    CHECK(writer.WriteU16(0x1234));
    CHECK(writer.WriteU32(0xA1B2C3D4u));
    CHECK(writer.WriteU64(0x0102030405060708ull));
    CHECK(writer.WriteI16(-1234));
    CHECK(writer.WriteI32(-1234567));
    CHECK(writer.WriteI64(-1234567890123ll));
    CHECK(writer.WriteVarU64(0));
    CHECK(writer.WriteVarU64(127));
    CHECK(writer.WriteVarU64(128));
    CHECK(writer.WriteVarU64(0xFFFFFFFFFFFFFFFFull));
    CHECK(writer.WriteBytes("tail", 4));
    CHECK(writer.LastError() == NetError::None);

    ByteReader reader(ByteSpan(buffer, writer.Written()), Endian::Big);
    u8 u8v = 0;
    u16 u16v = 0;
    u32 u32v = 0;
    u64 u64v = 0;
    i16 i16v = 0;
    i32 i32v = 0;
    i64 i64v = 0;
    CHECK(reader.ReadU8(&u8v) && u8v == 0xAB);
    CHECK(reader.ReadU16(&u16v) && u16v == 0x1234);
    CHECK(reader.ReadU32(&u32v) && u32v == 0xA1B2C3D4u);
    CHECK(reader.ReadU64(&u64v) && u64v == 0x0102030405060708ull);
    CHECK(reader.ReadI16(&i16v) && i16v == -1234);
    CHECK(reader.ReadI32(&i32v) && i32v == -1234567);
    CHECK(reader.ReadI64(&i64v) && i64v == -1234567890123ll);
    u64 var = 0;
    CHECK(reader.ReadVarU64(&var) && var == 0);
    CHECK(reader.ReadVarU64(&var) && var == 127);
    CHECK(reader.ReadVarU64(&var) && var == 128);
    CHECK(reader.ReadVarU64(&var) && var == 0xFFFFFFFFFFFFFFFFull);
    ByteSpan tail;
    CHECK(reader.ReadSpan(4, &tail));
    CHECK(std::memcmp(tail.Data, "tail", 4) == 0);
    CHECK(reader.Empty());
    CHECK(!reader.ReadU8(&u8v));
    CHECK(reader.LastError() == NetError::BufferEmpty);

    // Big-endian byte order check.
    CHECK(buffer[0] == 0xAB);
    CHECK(buffer[1] == 0x12 && buffer[2] == 0x34);
    // Little-endian path.
    ByteWriter little(MutableByteSpan(buffer, sizeof(buffer)), Endian::Little);
    CHECK(little.WriteU32(0x11223344u));
    CHECK(buffer[0] == 0x44 && buffer[1] == 0x33 &&
          buffer[2] == 0x22 && buffer[3] == 0x11);

    // Writer overflow reports BufferFull and does not write out of bounds.
    u8 small[3] = {0, 0, 0};
    ByteWriter limited(MutableByteSpan(small, sizeof(small)));
    CHECK(limited.WriteU16(1));
    CHECK(!limited.WriteU32(2));
    CHECK(limited.LastError() == NetError::BufferFull);
    CHECK(limited.Written() == 2);

    // Truncated reads must not move the cursor on failure in ReadVarU64 beyond byte 0.
    u8 truncated[2] = {0x80, 0x80};
    ByteReader badReader(ByteSpan(truncated, 2));
    u64 ignored = 0;
    CHECK(!badReader.ReadVarU64(&ignored));
    CHECK(badReader.LastError() == NetError::BufferEmpty);

    // ReadLengthPrefixedSpan rejects an oversized length before reading payload.
    u8 lengthBytes[4] = {0x00, 0x00, 0x01, 0x00};
    ByteReader lengthReader(ByteSpan(lengthBytes, 4));
    ByteSpan payload;
    CHECK(!lengthReader.ReadLengthPrefixedSpan(16, &payload));
    CHECK(lengthReader.LastError() == NetError::MessageTooLarge);

    // Null output pointers report InvalidArgument without moving the cursor.
    u8 validBytes[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    ByteReader nullOutReader(ByteSpan(validBytes, sizeof(validBytes)));
    CHECK(!nullOutReader.ReadU8(nullptr));
    CHECK(nullOutReader.LastError() == NetError::InvalidArgument);
    CHECK(nullOutReader.Position() == 0);
    CHECK(!nullOutReader.ReadU16(nullptr));
    CHECK(nullOutReader.LastError() == NetError::InvalidArgument);
    CHECK(nullOutReader.Position() == 0);
    CHECK(!nullOutReader.ReadU32(nullptr));
    CHECK(nullOutReader.LastError() == NetError::InvalidArgument);
    CHECK(nullOutReader.Position() == 0);
    CHECK(!nullOutReader.ReadU64(nullptr));
    CHECK(nullOutReader.LastError() == NetError::InvalidArgument);
    CHECK(nullOutReader.Position() == 0);
    CHECK(!nullOutReader.ReadLengthPrefixedSpan(16, nullptr));
    CHECK(nullOutReader.LastError() == NetError::InvalidArgument);
    CHECK(nullOutReader.Position() == 0);
    CHECK(!nullOutReader.ReadI16(nullptr));
    CHECK(nullOutReader.LastError() == NetError::InvalidArgument);
    CHECK(nullOutReader.Position() == 0);

    // A view with null data and non-zero length is rejected everywhere.
    ByteReader nullSpanReader(ByteSpan(static_cast<const u8*>(nullptr), 4));
    u32 nullSpanValue = 0;
    CHECK(!nullSpanReader.ReadU32(&nullSpanValue));
    CHECK(nullSpanReader.LastError() == NetError::InvalidArgument);
    CHECK(nullSpanReader.Position() == 0);
    u8 nullSpanByte = 0;
    CHECK(!nullSpanReader.ReadU8(&nullSpanByte));
    CHECK(nullSpanReader.LastError() == NetError::InvalidArgument);
    CHECK(!nullSpanReader.Skip(1));
    CHECK(nullSpanReader.LastError() == NetError::InvalidArgument);
    CHECK(!nullSpanReader.ReadSpan(1, &payload));
    CHECK(nullSpanReader.LastError() == NetError::InvalidArgument);
    CHECK(!nullSpanReader.ReadBytes(&nullSpanByte, 1));
    CHECK(nullSpanReader.LastError() == NetError::InvalidArgument);

    ByteWriter nullWriter(MutableByteSpan(static_cast<u8*>(nullptr), 4));
    CHECK(!nullWriter.WriteU32(1));
    CHECK(nullWriter.LastError() == NetError::InvalidArgument);
    CHECK(nullWriter.Written() == 0);
    u8 nullWriterStorage[16] = {};
    ByteWriter nullSourceWriter(MutableByteSpan(nullWriterStorage, sizeof(nullWriterStorage)));
    CHECK(!nullSourceWriter.WriteBytes(nullptr, 1));
    CHECK(nullSourceWriter.LastError() == NetError::InvalidArgument);
    CHECK(nullSourceWriter.Written() == 0);
    CHECK(!nullSourceWriter.WriteLengthPrefixed(ByteSpan(static_cast<const u8*>(nullptr), 5)));
    CHECK(nullSourceWriter.LastError() == NetError::InvalidArgument);
    CHECK(nullSourceWriter.Written() == 0);
    // Zero-length null payload is valid and writes only the length prefix.
    CHECK(nullSourceWriter.WriteLengthPrefixed(ByteSpan(static_cast<const u8*>(nullptr), 0)));
    CHECK(nullSourceWriter.Written() == 4);
}

void TestFraming() {
    const char* message = "hello-framing";
    ByteSpan payload(reinterpret_cast<const u8*>(message), 13);
    u8 wide[128] = {};
    usize written = 0;
    CHECK(EncodeFrame(0x1234, 0x5A, payload, MutableByteSpan(wide, sizeof(wide)),
                      &written) == NetError::None);
    CHECK(written == 16 + 13);

    u8 tiny[4] = {};
    usize tinyWritten = 0;
    CHECK(EncodeFrame(1, 0, payload, MutableByteSpan(tiny, sizeof(tiny)),
                      &tinyWritten) == NetError::BufferFull);
    CHECK(tinyWritten == 0);

    FrameView frame{};
    usize consumed = 0;
    CHECK(TryDecodeFrame(ByteSpan(wide, written), &frame, &consumed) == NetError::None);
    CHECK(consumed == written);
    CHECK(frame.Version == 1);
    CHECK(frame.Flags == 0x5A);
    CHECK(frame.Type == 0x1234);
    CHECK(frame.Payload.Length == 13);
    CHECK(std::memcmp(frame.Payload.Data, message, 13) == 0);

    CHECK(TryDecodeFrame(ByteSpan(wide, 15), &frame, &consumed) == NetError::NeedMoreData);
    u8 corrupt[128];
    std::memcpy(corrupt, wide, written);
    corrupt[written - 1] ^= 0xFF;
    CHECK(TryDecodeFrame(ByteSpan(corrupt, written), &frame, &consumed) ==
          NetError::ChecksumMismatch);
    corrupt[0] ^= 0xFF;
    CHECK(TryDecodeFrame(ByteSpan(corrupt, written), &frame, &consumed) ==
          NetError::BadMagic);
    std::memcpy(corrupt, wide, written);
    corrupt[4] = 99;
    CHECK(TryDecodeFrame(ByteSpan(corrupt, written), &frame, &consumed) ==
          NetError::BadVersion);
    std::memcpy(corrupt, wide, written);
    corrupt[9] = 0x20;
    CHECK(TryDecodeFrame(ByteSpan(corrupt, written), &frame, &consumed) ==
          NetError::MessageTooLarge);

    // Every header byte must be authenticated or validated.
    for (usize i = 0; i < 16; ++i) {
        std::memcpy(corrupt, wide, written);
        corrupt[i] ^= 0x01u;
        const NetError tamperError =
            TryDecodeFrame(ByteSpan(corrupt, written), &frame, &consumed);
        CHECK(tamperError != NetError::None);
    }

    // Streaming fragmented input, including two concatenated frames.
    FrameDecoder decoder(64);
    FrameView out{};
    NetError err = NetError::None;
    CHECK(!decoder.NextFrame(&out, &err));
    CHECK(err == NetError::NeedMoreData);
    for (usize i = 0; i < written; ++i) {
        CHECK(decoder.Append(&wide[i], 1) == NetError::None);
        if (i + 1 < written) {
            CHECK(!decoder.NextFrame(&out, &err));
            CHECK(err == NetError::NeedMoreData);
        }
    }
    CHECK(decoder.NextFrame(&out, &err));
    CHECK(err == NetError::None);
    CHECK(out.Type == 0x1234);
    CHECK(std::memcmp(out.Payload.Data, message, 13) == 0);
    CHECK(!decoder.NextFrame(&out, &err));
    CHECK(err == NetError::NeedMoreData);

    // Two frames back-to-back.
    u8 doubleBuffer[256];
    ByteWriter doubleWriter(MutableByteSpan(doubleBuffer, sizeof(doubleBuffer)));
    ByteSpan first = ByteSpan(reinterpret_cast<const u8*>("one"), 3);
    ByteSpan second = ByteSpan(reinterpret_cast<const u8*>("two"), 3);
    usize w1 = 0;
    usize w2 = 0;
    CHECK(EncodeFrame(1, 0, first, MutableByteSpan(doubleBuffer, sizeof(doubleBuffer)),
                      &w1) == NetError::None);
    CHECK(EncodeFrame(2, 0, second,
                      MutableByteSpan(doubleBuffer + w1, sizeof(doubleBuffer) - w1),
                      &w2) == NetError::None);
    FrameDecoder multi(64);
    CHECK(multi.Append(doubleBuffer, w1 + w2) == NetError::None);
    CHECK(multi.NextFrame(&out, &err));
    CHECK(out.Type == 1);
    CHECK(multi.NextFrame(&out, &err));
    CHECK(out.Type == 2);
    CHECK(multi.NextFrame(&out, &err) == false);
    CHECK(err == NetError::NeedMoreData);

    // Max frame limit is enforced by the streaming decoder.
    u8 limitStorage[64] = {};
    usize limitWritten = 0;
    const char* tooLargePayload = "hello";
    CHECK(EncodeFrame(5, 0, ByteSpan(reinterpret_cast<const u8*>(tooLargePayload), 5),
                      MutableByteSpan(limitStorage, sizeof(limitStorage)),
                      &limitWritten) == NetError::None);
    FrameDecoder typeLimit(4);
    CHECK(typeLimit.Append(limitStorage, limitWritten) ==
          NetError::MessageTooLarge);
    CHECK(typeLimit.LastError() == NetError::MessageTooLarge);
    FrameDecoder exactLimit(5);
    CHECK(exactLimit.Append(limitStorage, limitWritten) == NetError::None);
    CHECK(exactLimit.NextFrame(&out, &err));
    CHECK(err == NetError::None && out.Payload.Length == 5);

    // Strict transport checks guard standalone Buffer and pooled blocks.
    if constexpr (ftl::sf::kStrictNetworkChecks) {
        ftl::sf::diag::SetEnabled(false);
        Buffer guarded;
        CHECK(guarded.Reserve(32));
        CHECK(guarded.Valid());
        guarded.Data()[32] = 0x00; // corrupt tail guard
        CHECK(!guarded.Valid());
        guarded.Data()[32] = 0xA5; // restore for clean destruction

        BufferPool guardedPool(64, 2);
        Buffer pooled = guardedPool.Acquire();
        CHECK(pooled.Capacity() == 64);
        CHECK(pooled.Valid());
        pooled.Data()[64] = 0x00;
        guardedPool.Release(static_cast<Buffer&&>(pooled));
        CHECK(guardedPool.GetStats().InUse == 0);
        Buffer fresh = guardedPool.Acquire();
        CHECK(fresh.Valid());
        guardedPool.Release(static_cast<Buffer&&>(fresh));
        ftl::sf::diag::SetEnabled(true);
    }
}

void TestCrcAndTransport() {
    const char* text = "123456789";
    const u32 crc = Crc32(ByteSpan(reinterpret_cast<const u8*>(text), 9));
    CHECK(crc == 0xCBF43926u);
    CHECK(Crc32(ByteSpan()) == 0u);
    CHECK(Crc32(ByteSpan(), 0x12345678u) == 0x12345678u);

    TransportOps ops{};
    CHECK(!ops.Valid());
    ops.Read = [](void*, MutableByteSpan) noexcept -> IoResult {
        return IoResult{NetError::WouldBlock, 0};
    };
    ops.Write = [](void*, ByteSpan) noexcept -> IoResult {
        return IoResult{NetError::None, 0};
    };
    CHECK(ops.Valid());
}

} // namespace

void SilentAllocError(const ftl::AllocErrorInfo&) noexcept {}

int main() {
    ftl::mt::set_alloc_error_hook(&SilentAllocError);
    TestSpans();
    TestBuffer();
    TestBufferPool();
    TestCodecs();
    TestFraming();
    TestCrcAndTransport();
    std::printf("sf net tests passed (%d checks)\n", gChecks);
    return 0;
}
