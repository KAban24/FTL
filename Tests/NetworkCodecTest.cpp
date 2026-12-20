#include "network_codec.hpp"
#include <utility>

#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace ftl;
using namespace ftl::nw;

namespace {

struct ByteQueue;
struct EndpointCtx;
struct LoopbackHub;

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

int gTripwireDecodes = 0;

struct PingPacket {
    static constexpr ftl::sf::u16 kTypeId = 1;
    ftl::sf::u32 id = 0;
    ftl::sf::u64 timestamp = 0;

    bool Encode(ftl::sf::net::ByteWriter& writer) const noexcept {
        if (!writer.WriteU32(id)) {
            return false;
        }
        return writer.WriteU64(timestamp);
    }
    bool Decode(ftl::sf::net::ByteReader& reader) noexcept {
        if (!reader.ReadU32(&id)) {
            return false;
        }
        return reader.ReadU64(&timestamp);
    }
};

struct ChatPacket {
    static constexpr ftl::sf::u16 kTypeId = 2;
    ftl::sf::u8 length = 0;
    char text[32] = {};

    void SetText(const char* source, ftl::sf::usize count) noexcept {
        if (count > sizeof(text)) {
            count = sizeof(text);
        }
        length = static_cast<ftl::sf::u8>(count);
        for (ftl::sf::usize i = 0; i < count; ++i) {
            text[i] = source[i];
        }
    }

    bool Encode(ftl::sf::net::ByteWriter& writer) const noexcept {
        if (length > sizeof(text)) {
            return false;
        }
        if (!writer.WriteU8(length)) {
            return false;
        }
        return writer.WriteBytes(text, length);
    }
    bool Decode(ftl::sf::net::ByteReader& reader) noexcept {
        if (!reader.ReadU8(&length)) {
            return false;
        }
        if (length > sizeof(text)) {
            return false;
        }
        return reader.ReadBytes(text, length);
    }
};

struct TripwirePacket {
    static constexpr ftl::sf::u16 kTypeId = 3;
    ftl::sf::u32 value = 0;

    bool Encode(ftl::sf::net::ByteWriter& writer) const noexcept {
        return writer.WriteU32(value);
    }
    bool Decode(ftl::sf::net::ByteReader& reader) noexcept {
        ++gTripwireDecodes;
        return reader.ReadU32(&value);
    }
};

struct BigPacket {
    static constexpr ftl::sf::u16 kTypeId = 5;
    ftl::sf::u8 bytes[64] = {};

    bool Encode(ftl::sf::net::ByteWriter& writer) const noexcept {
        return writer.WriteBytes(bytes, sizeof(bytes));
    }
    bool Decode(ftl::sf::net::ByteReader& reader) noexcept {
        return reader.ReadBytes(bytes, sizeof(bytes));
    }
};

struct NotPacket {
    static constexpr ftl::sf::u16 kTypeId = 9;
};

struct WrongTypeIdPacket {
    static constexpr ftl::sf::u32 kTypeId = 9;
    bool Encode(ftl::sf::net::ByteWriter&) const noexcept { return true; }
    bool Decode(ftl::sf::net::ByteReader&) noexcept { return true; }
};

static_assert(Packet<PingPacket>);
static_assert(Packet<ChatPacket>);
static_assert(Packet<TripwirePacket>);
static_assert(Packet<BigPacket>);
static_assert(!Packet<NotPacket>);
static_assert(!Packet<WrongTypeIdPacket>);

const ftl::sf::u8 kTestKey[kKeySize] = {
    0x10, 0x21, 0x32, 0x43, 0x54, 0x65, 0x76, 0x87,
    0x98, 0xA9, 0xBA, 0xCB, 0xDC, 0xED, 0xFE, 0x0F,
    0x01, 0x12, 0x23, 0x34, 0x45, 0x56, 0x67, 0x78,
    0x89, 0x9A, 0xAB, 0xBC, 0xCD, 0xDE, 0xEF, 0xF0};

ftl::sf::usize BuildPlainPingFrame(ftl::sf::u8* out, ftl::sf::usize capacity,
                              ftl::sf::u16 typeId, ftl::sf::u64 sequence,
                              ftl::sf::u32 id) {
    PingPacket ping;
    ping.id = id;
    ping.timestamp = 0x1122334455667788ull;
    ftl::sf::u8 payload[32] = {};
    ftl::sf::net::ByteWriter writer(
        ftl::sf::net::MutableByteSpan(payload, sizeof(payload)), ftl::sf::net::Endian::Big);
    CHECK(ping.Encode(writer));
    PacketHeader header;
    header.Magic = kWireMagic;
    header.Version = kWireVersion;
    header.TypeId = typeId;
    header.PayloadLength = static_cast<ftl::sf::u32>(writer.Written());
    header.Sequence = sequence;
    ftl::sf::usize written = 0;
    CHECK(PlainCodec::EncodeFrame(
              header, ftl::sf::net::ByteSpan(payload, writer.Written()),
              ftl::sf::net::MutableByteSpan(out, capacity), &written) ==
          CodecError::None);
    return written;
}

void TestConceptAndPlainRoundTrip() {
    PingPacket ping;
    ping.id = 0xDEADBEEFu;
    ping.timestamp = 0x0102030405060708ull;
    ftl::sf::net::Buffer buffer(64);
    CHECK(buffer.Capacity() >= 64);
    WirePipeline sender;
    CHECK(sender.InitPlain() == CodecError::None);
    CHECK(sender.EncodePacket(buffer, ping) == CodecError::None);
    CHECK(buffer.Size() == kPacketHeaderSize + 12);
    CHECK(std::memcmp(buffer.Data(), "FTLN", 4) == 0);
    CHECK(buffer.Data()[4] == kWireVersion);
    CHECK(buffer.Data()[5] == 0 && buffer.Data()[6] == 1);
    CHECK(buffer.Data()[7] == 0 && buffer.Data()[8] == 0 &&
          buffer.Data()[9] == 0 && buffer.Data()[10] == 12);
    CHECK(buffer.Data()[18] == 1);

    WirePipeline receiver;
    CHECK(receiver.InitPlain() == CodecError::None);
    PingPacket decoded;
    const Result<PacketHeader> result = DecodePacket<PingPacket>(
        receiver, ftl::sf::net::MutableByteSpan(buffer.Data(), buffer.Size()),
        &decoded);
    CHECK(result.Ok());
    CHECK(result.Value.TypeId == PingPacket::kTypeId);
    CHECK(result.Value.Sequence == 1);
    CHECK(decoded.id == ping.id);
    CHECK(decoded.timestamp == ping.timestamp);

    Result<PingPacket> typed = Result<PingPacket>::Success(decoded);
    CHECK(typed.Ok());
    CHECK(typed.Value.id == ping.id);
    Status status = Status::Success();
    CHECK(status.Ok());
    status = Status::Failure(CodecError::BadFrame);
    CHECK(!status.Ok());
    CHECK(status.Error == CodecError::BadFrame);
    CHECK(status.ErrorCode() == ftl::sf::net::NetError::BadFrame);
    CHECK(ToNetError(CodecError::AuthFailed) ==
          ftl::sf::net::NetError::ChecksumMismatch);
    CHECK(ToNetError(CodecError::Replay) == ftl::sf::net::NetError::BadFrame);
    CHECK(std::strcmp(CodecErrorName(CodecError::Replay), "Replay") == 0);
}

void TestPlainStandalone() {
    ftl::sf::u8 payload[12];
    for (ftl::sf::usize i = 0; i < sizeof(payload); ++i) {
        payload[i] = static_cast<ftl::sf::u8>(0xA0u + i);
    }
    PacketHeader header;
    header.Magic = kWireMagic;
    header.Version = kWireVersion;
    header.TypeId = 7;
    header.PayloadLength = static_cast<ftl::sf::u32>(sizeof(payload));
    header.Sequence = 7;
    ftl::sf::u8 wire[64] = {};
    ftl::sf::usize written = 0;
    CHECK(PlainCodec::EncodeFrame(
              header, ftl::sf::net::ByteSpan(payload, sizeof(payload)),
              ftl::sf::net::MutableByteSpan(wire, sizeof(wire)), &written) ==
          CodecError::None);
    CHECK(written == kPacketHeaderSize + sizeof(payload));

    PacketGuard guard;
    guard.MinTypeId = 1;
    guard.MaxTypeId = 10;
    guard.MaxPayload = 32;
    const Result<DecodedFrame> decoded =
        PlainCodec::DecodeFrame(ftl::sf::net::ByteSpan(wire, written), guard);
    CHECK(decoded.Ok());
    CHECK(decoded.Value.Header.TypeId == 7);
    CHECK(decoded.Value.Header.Sequence == 7);
    CHECK(decoded.Value.Payload.Length == sizeof(payload));
    CHECK(decoded.Value.Payload.Data == wire + kPacketHeaderSize);
    CHECK(std::memcmp(decoded.Value.Payload.Data, payload, sizeof(payload)) ==
          0);
    CHECK(decoded.Value.WireSize == written);

    // Truncation at every header and body boundary.
    for (ftl::sf::usize length = 0; length < written; ++length) {
        const Result<DecodedFrame> truncated =
            PlainCodec::DecodeFrame(ftl::sf::net::ByteSpan(wire, length), guard);
        CHECK(!truncated.Ok());
        CHECK(truncated.Error == CodecError::NeedMoreData);
    }

    ftl::sf::u8 small[8] = {};
    CHECK(PlainCodec::EncodeFrame(
              header, ftl::sf::net::ByteSpan(payload, sizeof(payload)),
              ftl::sf::net::MutableByteSpan(small, sizeof(small)), &written) ==
          CodecError::BufferFull);
    CHECK(written == 0);
    CHECK(PlainCodec::EncodeFrame(
              header, ftl::sf::net::ByteSpan(payload, sizeof(payload)),
              ftl::sf::net::MutableByteSpan(static_cast<ftl::sf::u8*>(nullptr), 64),
              &written) == CodecError::InvalidArgument);

    PacketHeader zeroSequence = header;
    zeroSequence.Sequence = 0;
    CHECK(PlainCodec::EncodeFrame(
              zeroSequence, ftl::sf::net::ByteSpan(payload, sizeof(payload)),
              ftl::sf::net::MutableByteSpan(wire, sizeof(wire)), &written) ==
          CodecError::InvalidArgument);
    CHECK(PlainCodec::EncodeFrame(
              header, ftl::sf::net::ByteSpan(payload, 4),
              ftl::sf::net::MutableByteSpan(wire, sizeof(wire)), &written) ==
          CodecError::InvalidArgument);

    // Guard rejects size/type/version before returning payload.
    PacketGuard tinyGuard = guard;
    tinyGuard.MaxPayload = 4;
    CHECK(PlainCodec::DecodeFrame(ftl::sf::net::ByteSpan(wire, decoded.Value.WireSize),
                                  tinyGuard)
              .Error == CodecError::MessageTooLarge);
    PacketGuard typeGuard = guard;
    typeGuard.MaxTypeId = 6;
    CHECK(PlainCodec::DecodeFrame(ftl::sf::net::ByteSpan(wire, decoded.Value.WireSize),
                                  typeGuard)
              .Error == CodecError::BadType);
}

void TestEncryptedRoundTripAndTamper() {
    ftl::sf::u8 nonce[kNonceSize] = {};
    EncryptedCodec::MakeNonce(0x0102030405060708ull, nonce);
    CHECK(nonce[0] == 0 && nonce[1] == 0 && nonce[2] == 0 && nonce[3] == 0);
    CHECK(nonce[4] == 0x01 && nonce[5] == 0x02 && nonce[6] == 0x03 &&
          nonce[7] == 0x04 && nonce[8] == 0x05 && nonce[9] == 0x06 &&
          nonce[10] == 0x07 && nonce[11] == 0x08);

    EncryptedCodec sender;
    EncryptedCodec receiver;
    CHECK(sender.Init(kTestKey, Role::Initiator) == CodecError::None);
    CHECK(receiver.Init(kTestKey, Role::Responder) == CodecError::None);
    CHECK(sender.Ready() && receiver.Ready());

    const ftl::sf::u8 plaintext[12] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
    PacketHeader header;
    header.Magic = kWireMagic;
    header.Version = kWireVersion;
    header.TypeId = 5;
    header.PayloadLength = sizeof(plaintext);
    header.Sequence = 5;
    ftl::sf::u8 frame[96] = {};
    ftl::sf::usize written = 0;
    CHECK(sender.Seal(header, ftl::sf::net::ByteSpan(plaintext, sizeof(plaintext)),
                      ftl::sf::net::MutableByteSpan(frame, sizeof(frame)),
                      &written) == CodecError::None);
    CHECK(written == kPacketHeaderSize + sizeof(plaintext) + kAeadTagSize);
    CHECK(std::memcmp(frame + kPacketHeaderSize, plaintext, sizeof(plaintext)) !=
          0);

    PacketGuard guard;
    guard.MaxPayload = 64;
    ftl::sf::u8 copy[96] = {};
    std::memcpy(copy, frame, written);
    const Result<DecodedFrame> opened = receiver.OpenInPlace(
        ftl::sf::net::MutableByteSpan(copy, written), guard);
    CHECK(opened.Ok());
    CHECK(opened.Value.Header.Sequence == 5);
    CHECK(opened.Value.Payload.Length == sizeof(plaintext));
    CHECK(std::memcmp(opened.Value.Payload.Data, plaintext, sizeof(plaintext)) ==
          0);

    // Out-of-place Open also works.
    std::memcpy(copy, frame, written);
    ftl::sf::u8 outPlain[32] = {};
    const Result<DecodedFrame> openedOut = receiver.Open(
        ftl::sf::net::ByteSpan(copy, written),
        ftl::sf::net::MutableByteSpan(outPlain, sizeof(outPlain)), guard);
    CHECK(openedOut.Ok());
    CHECK(std::memcmp(outPlain, plaintext, sizeof(plaintext)) == 0);

    // Wrong key is rejected by constant-time tag verification.
    ftl::sf::u8 otherKey[kKeySize];
    for (ftl::sf::usize i = 0; i < kKeySize; ++i) {
        otherKey[i] = static_cast<ftl::sf::u8>(kTestKey[i] ^ 0x5Au);
    }
    EncryptedCodec wrong;
    CHECK(wrong.Init(otherKey, Role::Responder) == CodecError::None);
    std::memcpy(copy, frame, written);
    CHECK(wrong.OpenInPlace(ftl::sf::net::MutableByteSpan(copy, written), guard)
              .Error == CodecError::AuthFailed);

    // Every header byte is validated or authenticated.
    for (ftl::sf::usize offset = 0; offset < kPacketHeaderSize; ++offset) {
        std::memcpy(copy, frame, written);
        copy[offset] ^= 0x01u;
        const Result<DecodedFrame> tampered = receiver.OpenInPlace(
            ftl::sf::net::MutableByteSpan(copy, written), guard);
        CHECK(!tampered.Ok());
    }
    std::memcpy(copy, frame, written);
    copy[4] = 2;
    CHECK(receiver.OpenInPlace(ftl::sf::net::MutableByteSpan(copy, written), guard)
              .Error == CodecError::BadVersion);
    std::memcpy(copy, frame, written);
    copy[5] = 0;
    copy[6] = 0;
    CHECK(receiver.OpenInPlace(ftl::sf::net::MutableByteSpan(copy, written), guard)
              .Error == CodecError::BadType);
    std::memcpy(copy, frame, written);
    copy[6] = 7; // allowed type changed; AAD mismatch
    CHECK(receiver.OpenInPlace(ftl::sf::net::MutableByteSpan(copy, written), guard)
              .Error == CodecError::AuthFailed);

    // Payload and tag bit flips.
    for (ftl::sf::usize i = 0; i < 3; ++i) {
        std::memcpy(copy, frame, written);
        copy[kPacketHeaderSize + i * 4 + 1] ^= 0x80u;
        CHECK(receiver.OpenInPlace(ftl::sf::net::MutableByteSpan(copy, written), guard)
                  .Error == CodecError::AuthFailed);
        std::memcpy(copy, frame, written);
        copy[written - 1 - i * 3] ^= 0x40u;
        CHECK(receiver.OpenInPlace(ftl::sf::net::MutableByteSpan(copy, written), guard)
                  .Error == CodecError::AuthFailed);
    }

    // Truncation.
    for (ftl::sf::usize length = 0; length < written; ++length) {
        std::memcpy(copy, frame, written);
        const Result<DecodedFrame> truncated = receiver.OpenInPlace(
            ftl::sf::net::MutableByteSpan(copy, length), guard);
        CHECK(!truncated.Ok());
    }

    PacketHeader bad = header;
    bad.Sequence = 0;
    CHECK(sender.Seal(bad, ftl::sf::net::ByteSpan(plaintext, sizeof(plaintext)),
                      ftl::sf::net::MutableByteSpan(frame, sizeof(frame)),
                      &written) == CodecError::InvalidArgument);
    PacketGuard smallGuard = guard;
    smallGuard.MaxPayload = 4;
    // Reconstruct a valid encrypted frame then decode with a smaller guard.
    header.Sequence = 6;
    CHECK(sender.Seal(header, ftl::sf::net::ByteSpan(plaintext, sizeof(plaintext)),
                      ftl::sf::net::MutableByteSpan(frame, sizeof(frame)),
                      &written) == CodecError::None);
    std::memcpy(copy, frame, written);
    CHECK(receiver.OpenInPlace(ftl::sf::net::MutableByteSpan(copy, written), smallGuard)
              .Error == CodecError::MessageTooLarge);
}

void TestReplayAndSlidingWindow() {
    WirePipeline receiver;
    CHECK(receiver.InitPlain() == CodecError::None);
    PacketGuard guard;
    guard.MaxPayload = 32;

    auto decodeSeq = [&](ftl::sf::u64 sequence, CodecError expected) {
        ftl::sf::u8 frame[64] = {};
        ftl::sf::usize size = 0;
        if (sequence == 0) {
            PacketHeader header;
            header.TypeId = PingPacket::kTypeId;
            header.PayloadLength = 12;
            header.Sequence = 0;
            CHECK(EncodeHeader(header, ftl::sf::net::MutableByteSpan(
                                           frame, sizeof(frame))) ==
                  CodecError::None);
            size = kPacketHeaderSize;
        } else {
            size = BuildPlainPingFrame(
                frame, sizeof(frame), PingPacket::kTypeId, sequence,
                static_cast<ftl::sf::u32>(sequence));
        }
        DecodedFrame decoded{};
        const CodecError error = receiver.DecodeFrame(
            ftl::sf::net::MutableByteSpan(frame, size), &decoded);
        CHECK(error == expected);
        if (expected == CodecError::None) {
            CHECK(decoded.Header.Sequence == sequence);
        }
    };

    decodeSeq(3, CodecError::None);
    decodeSeq(1, CodecError::None);
    decodeSeq(2, CodecError::None);
    decodeSeq(3, CodecError::Replay);
    decodeSeq(2, CodecError::Replay);
    decodeSeq(5, CodecError::None);
    decodeSeq(4, CodecError::None);
    decodeSeq(1, CodecError::Replay);
    decodeSeq(70, CodecError::None);
    decodeSeq(2, CodecError::Replay);
    decodeSeq(6, CodecError::Replay);
    decodeSeq(69, CodecError::None);
    decodeSeq(70, CodecError::Replay);
    decodeSeq(0, CodecError::BadFrame);

    // Direct window checks.
    ReplayWindow window;
    CHECK(!window.CanAccept(0));
    CHECK(window.CanAccept(1));
    CHECK(window.Mark(1));
    CHECK(!window.Mark(1));
    CHECK(window.Mark(64));
    CHECK(!window.CanAccept(1));
    CHECK(!window.Mark(1));
    CHECK(!window.CanAccept(0));
    CHECK(window.Mark(2));
    CHECK(!window.CanAccept(2));
    CHECK(window.Highest() == 64);
    CHECK(window.Bitmap() != 0);
    CHECK(window.Mark(128));
    CHECK(!window.CanAccept(64));
    CHECK(window.CanAccept(65));

    // Encrypted pipeline replay and out-of-order delivery.
    ftl::sf::net::BufferPool pool(128, 8);
    WirePipeline tx;
    WirePipeline rx;
    CHECK(tx.InitEncrypted(kTestKey, Role::Initiator) == CodecError::None);
    CHECK(rx.InitEncrypted(kTestKey, Role::Responder) == CodecError::None);
    ftl::sf::net::Buffer frames[3];
    for (int i = 0; i < 3; ++i) {
        PingPacket packet;
        packet.id = static_cast<ftl::sf::u32>(100 + i);
        packet.timestamp = static_cast<ftl::sf::u64>(i + 1);
        frames[i] = pool.Acquire();
        CHECK(frames[i].Capacity() == 128);
        CHECK(tx.EncodePacket(frames[i], packet) == CodecError::None);
        ftl::sf::usize consumed = 0;
        const Result<PacketHeader> headerResult = DecodeHeader(
            ftl::sf::net::ByteSpan(frames[i].Data(), frames[i].Size()), guard,
            &consumed);
        CHECK(headerResult.Ok());
        CHECK(headerResult.Value.Sequence == static_cast<ftl::sf::u64>(i + 1));
        CHECK(consumed == kPacketHeaderSize);
    }
    DecodedFrame decoded{};
    CHECK(rx.DecodeFrame(
              ftl::sf::net::MutableByteSpan(frames[1].Data(), frames[1].Size()),
              &decoded) == CodecError::None);
    CHECK(decoded.Header.Sequence == 2);
    CHECK(rx.DecodeFrame(
              ftl::sf::net::MutableByteSpan(frames[0].Data(), frames[0].Size()),
              &decoded) == CodecError::None);
    CHECK(decoded.Header.Sequence == 1);
    CHECK(rx.DecodeFrame(
              ftl::sf::net::MutableByteSpan(frames[1].Data(), frames[1].Size()),
              &decoded) == CodecError::Replay);
    CHECK(rx.DecodeFrame(
              ftl::sf::net::MutableByteSpan(frames[2].Data(), frames[2].Size()),
              &decoded) == CodecError::None);
    CHECK(decoded.Header.Sequence == 3);
}

void TestNonceMonotonicityAndWrap() {
    SequenceCounter counter;
    CHECK(counter.Peek() == SequenceCounter::kFirst);
    ftl::sf::u64 sequence = 0;
    CHECK(counter.Take(&sequence) == CodecError::None && sequence == 1);
    CHECK(counter.Take(&sequence) == CodecError::None && sequence == 2);
    CHECK(!counter.Exhausted());
    SequenceCounter last(SequenceCounter::kLast);
    CHECK(last.Take(&sequence) == CodecError::None);
    CHECK(sequence == SequenceCounter::kLast);
    CHECK(last.Exhausted());
    CHECK(last.Take(&sequence) == CodecError::SequenceOverflow);
    CHECK(last.Take(nullptr) == CodecError::InvalidArgument);

    ftl::sf::net::BufferPool pool(128, 8);
    WirePipeline tx;
    CHECK(tx.InitEncrypted(kTestKey, Role::Initiator) == CodecError::None);
    WirePipeline rx;
    CHECK(rx.InitEncrypted(kTestKey, Role::Responder) == CodecError::None);

    PingPacket packet;
    packet.id = 77;
    packet.timestamp = 99;
    ftl::sf::net::Buffer frames[3];
    for (ftl::sf::usize i = 0; i < 3; ++i) {
        frames[i] = pool.Acquire();
        CHECK(tx.EncodePacket(frames[i], packet) == CodecError::None);
        ftl::sf::usize consumed = 0;
        const Result<PacketHeader> result = DecodeHeader(
            ftl::sf::net::ByteSpan(frames[i].Data(), frames[i].Size()), PacketGuard{},
            &consumed);
        CHECK(result.Ok());
        CHECK(result.Value.Sequence == static_cast<ftl::sf::u64>(i + 1));
    }
    // Ciphertexts differ because sequence-derived nonces differ.
    CHECK(frames[0].Size() == frames[1].Size());
    CHECK(std::memcmp(frames[0].Data() + kPacketHeaderSize,
                      frames[1].Data() + kPacketHeaderSize,
                      frames[0].Size() - kPacketHeaderSize) != 0);
    ftl::sf::u8 nonceA[kNonceSize] = {};
    ftl::sf::u8 nonceB[kNonceSize] = {};
    EncryptedCodec::MakeNonce(1, nonceA);
    EncryptedCodec::MakeNonce(2, nonceB);
    CHECK(std::memcmp(nonceA, nonceB, kNonceSize) != 0);

    DecodedFrame decoded{};
    for (ftl::sf::usize i = 0; i < 3; ++i) {
        CHECK(rx.DecodeFrame(
                  ftl::sf::net::MutableByteSpan(frames[i].Data(), frames[i].Size()),
                  &decoded) == CodecError::None);
        CHECK(decoded.Header.Sequence == static_cast<ftl::sf::u64>(i + 1));
    }

    // Last usable sequence succeeds; next send fails instead of wrapping.
    WirePipeline edge;
    CHECK(edge.InitEncrypted(kTestKey, Role::Initiator) == CodecError::None);
    edge.Tx = SequenceCounter(SequenceCounter::kLast);
    ftl::sf::net::Buffer edgeFrame = pool.Acquire();
    CHECK(edge.EncodePacket(edgeFrame, packet) == CodecError::None);
    CHECK(DecodeHeader(ftl::sf::net::ByteSpan(edgeFrame.Data(), edgeFrame.Size()),
                       PacketGuard{}, nullptr)
              .Value.Sequence == SequenceCounter::kLast);
    ftl::sf::net::Buffer edgeFrame2 = pool.Acquire();
    CHECK(edge.EncodePacket(edgeFrame2, packet) ==
          CodecError::SequenceOverflow);
    CHECK(edge.Tx.Exhausted());
}

void TestGuardBeforeDecode() {
    gTripwireDecodes = 0;
    ftl::sf::net::BufferPool pool(128, 8);
    WirePipeline sender;
    CHECK(sender.InitPlain() == CodecError::None);
    TripwirePacket tripwire;
    tripwire.value = 1234;
    ftl::sf::net::Buffer frame = pool.Acquire();
    CHECK(sender.EncodePacket(frame, tripwire) == CodecError::None);

    WirePipeline receiver;
    CHECK(receiver.InitPlain() == CodecError::None);
    TripwirePacket decoded;
    Result<PacketHeader> result = DecodePacket<TripwirePacket>(
        receiver, ftl::sf::net::MutableByteSpan(frame.Data(), frame.Size()), &decoded);
    CHECK(result.Ok());
    CHECK(decoded.value == 1234);
    CHECK(gTripwireDecodes == 1);

    // Packet type mismatch rejects before Decode().
    PingPacket ping;
    ping.id = 9;
    ftl::sf::net::Buffer pingFrame = pool.Acquire();
    CHECK(sender.EncodePacket(pingFrame, ping) == CodecError::None);
    result = DecodePacket<TripwirePacket>(
        receiver, ftl::sf::net::MutableByteSpan(pingFrame.Data(), pingFrame.Size()),
        &decoded);
    CHECK(result.Error == CodecError::BadType);
    CHECK(gTripwireDecodes == 1);

    // PacketGuard rejects disallowed type before Decode().
    WirePipeline sender2;
    CHECK(sender2.InitPlain() == CodecError::None);
    ftl::sf::net::Buffer tripFrame2 = pool.Acquire();
    CHECK(sender2.EncodePacket(tripFrame2, tripwire) == CodecError::None);
    PacketGuard typeGuard;
    typeGuard.MaxTypeId = 1;
    WirePipeline receiver2;
    CHECK(receiver2.InitPlain(typeGuard) == CodecError::None);
    result = DecodePacket<TripwirePacket>(
        receiver2, ftl::sf::net::MutableByteSpan(tripFrame2.Data(), tripFrame2.Size()),
        &decoded);
    CHECK(result.Error == CodecError::BadType);
    CHECK(gTripwireDecodes == 1);

    // Version is validated before Decode().
    ftl::sf::net::Buffer badVersion = pool.Acquire();
    CHECK(sender2.EncodePacket(badVersion, tripwire) == CodecError::None);
    badVersion.Data()[4] = 2;
    WirePipeline receiver3;
    CHECK(receiver3.InitPlain() == CodecError::None);
    result = DecodePacket<TripwirePacket>(
        receiver3, ftl::sf::net::MutableByteSpan(badVersion.Data(), badVersion.Size()),
        &decoded);
    CHECK(result.Error == CodecError::BadVersion);
    CHECK(gTripwireDecodes == 1);

    // Payload length limit is validated before Decode().
    PacketGuard smallGuard;
    smallGuard.MaxPayload = 3;
    WirePipeline receiver4;
    CHECK(receiver4.InitPlain(smallGuard) == CodecError::None);
    WirePipeline sender3;
    CHECK(sender3.InitPlain() == CodecError::None);
    ftl::sf::net::Buffer tripFrame3 = pool.Acquire();
    CHECK(sender3.EncodePacket(tripFrame3, tripwire) == CodecError::None);
    result = DecodePacket<TripwirePacket>(
        receiver4, ftl::sf::net::MutableByteSpan(tripFrame3.Data(), tripFrame3.Size()),
        &decoded);
    CHECK(result.Error == CodecError::MessageTooLarge);
    CHECK(gTripwireDecodes == 1);

    // Type zero is always rejected, even when MinTypeId is configured to 0.
    PacketGuard zeroMinGuard;
    zeroMinGuard.MinTypeId = 0;
    zeroMinGuard.MaxTypeId = 1;
    CHECK(!zeroMinGuard.AllowsType(0));
    CHECK(zeroMinGuard.AllowsType(1));
    PacketHeader zeroTypeHeader;
    zeroTypeHeader.TypeId = 0;
    zeroTypeHeader.PayloadLength = 0;
    zeroTypeHeader.Sequence = 1;
    CHECK(zeroMinGuard.Validate(zeroTypeHeader) == CodecError::BadType);
    ftl::sf::u8 zeroHeaderBytes[kPacketHeaderSize] = {};
    CHECK(EncodeHeader(zeroTypeHeader,
                       ftl::sf::net::MutableByteSpan(zeroHeaderBytes,
                                                sizeof(zeroHeaderBytes))) ==
          CodecError::None);
    const Result<PacketHeader> zeroParsed = DecodeHeader(
        ftl::sf::net::ByteSpan(zeroHeaderBytes, sizeof(zeroHeaderBytes)),
        zeroMinGuard);
    CHECK(zeroParsed.Error == CodecError::BadType);
    zeroTypeHeader.TypeId = 1;
    CHECK(zeroMinGuard.Validate(zeroTypeHeader) == CodecError::None);
}

struct ByteQueue {
    static constexpr ftl::sf::usize kCapacity = 8192;
    ftl::sf::u8 data[kCapacity] = {};
    ftl::sf::usize readPos = 0;
    ftl::sf::usize writePos = 0;

    ftl::sf::usize Available() const noexcept { return writePos - readPos; }
    ftl::sf::usize Free() const noexcept { return kCapacity - Available(); }

    bool Push(const ftl::sf::u8* source, ftl::sf::usize length) noexcept {
        if (length == 0) {
            return true;
        }
        if (length > Free()) {
            return false;
        }
        if (writePos + length > kCapacity) {
            const ftl::sf::usize remaining = Available();
            if (remaining != 0) {
                ftl::mem::Move(data, data + readPos, remaining);
            }
            readPos = 0;
            writePos = remaining;
        }
        for (ftl::sf::usize i = 0; i < length; ++i) {
            data[writePos + i] = source[i];
        }
        writePos += length;
        return true;
    }

    ftl::sf::usize Pop(ftl::sf::u8* destination, ftl::sf::usize length) noexcept {
        const ftl::sf::usize available = Available();
        const ftl::sf::usize take = length < available ? length : available;
        for (ftl::sf::usize i = 0; i < take; ++i) {
            destination[i] = data[readPos + i];
        }
        readPos += take;
        if (readPos == writePos) {
            readPos = 0;
            writePos = 0;
        }
        return take;
    }
};

struct EndpointCtx {
    ByteQueue* Rx = nullptr;
    ByteQueue* Tx = nullptr;
    ftl::sf::usize MaxChunk = 0;
    int WriteBudget = -1;
    bool ReadClosed = false;
    bool WriteClosed = false;
};

ftl::sf::net::IoResult TestRead(void* context,
                           ftl::sf::net::MutableByteSpan output) noexcept {
    EndpointCtx* endpoint = static_cast<EndpointCtx*>(context);
    if (endpoint == nullptr || endpoint->Rx == nullptr ||
        output.Data == nullptr || output.Length == 0) {
        return ftl::sf::net::IoResult{ftl::sf::net::NetError::InvalidArgument, 0};
    }
    const ftl::sf::usize available = endpoint->Rx->Available();
    if (available == 0) {
        if (endpoint->ReadClosed) {
            return ftl::sf::net::IoResult{ftl::sf::net::NetError::Closed, 0};
        }
        return ftl::sf::net::IoResult{ftl::sf::net::NetError::WouldBlock, 0};
    }
    ftl::sf::usize want = output.Length;
    if (endpoint->MaxChunk != 0 && want > endpoint->MaxChunk) {
        want = endpoint->MaxChunk;
    }
    if (want > available) {
        want = available;
    }
    const ftl::sf::usize got = endpoint->Rx->Pop(output.Data, want);
    return ftl::sf::net::IoResult{ftl::sf::net::NetError::None, got};
}

ftl::sf::net::IoResult TestWrite(void* context,
                            ftl::sf::net::ByteSpan input) noexcept {
    EndpointCtx* endpoint = static_cast<EndpointCtx*>(context);
    if (endpoint == nullptr || endpoint->Tx == nullptr ||
        (input.Length != 0 && input.Data == nullptr)) {
        return ftl::sf::net::IoResult{ftl::sf::net::NetError::InvalidArgument, 0};
    }
    if (endpoint->WriteClosed) {
        return ftl::sf::net::IoResult{ftl::sf::net::NetError::Closed, 0};
    }
    if (endpoint->WriteBudget == 0) {
        return ftl::sf::net::IoResult{ftl::sf::net::NetError::WouldBlock, 0};
    }
    ftl::sf::usize want = input.Length;
    if (endpoint->MaxChunk != 0 && want > endpoint->MaxChunk) {
        want = endpoint->MaxChunk;
    }
    if (endpoint->WriteBudget > 0) {
        const ftl::sf::usize budget =
            static_cast<ftl::sf::usize>(endpoint->WriteBudget);
        if (want > budget) {
            want = budget;
        }
    }
    if (want > endpoint->Tx->Free()) {
        want = endpoint->Tx->Free();
    }
    if (want == 0) {
        return ftl::sf::net::IoResult{ftl::sf::net::NetError::WouldBlock, 0};
    }
    if (!endpoint->Tx->Push(input.Data, want)) {
        return ftl::sf::net::IoResult{ftl::sf::net::NetError::WouldBlock, 0};
    }
    if (endpoint->WriteBudget > 0) {
        endpoint->WriteBudget -= static_cast<int>(want);
    }
    return ftl::sf::net::IoResult{ftl::sf::net::NetError::None, want};
}

struct LoopbackHub {
    ByteQueue AB;
    ByteQueue BA;
    EndpointCtx A;
    EndpointCtx B;

    LoopbackHub() noexcept {
        A.Rx = &BA;
        A.Tx = &AB;
        B.Rx = &AB;
        B.Tx = &BA;
    }

    ftl::sf::net::TransportOps OpsA() noexcept {
        return ftl::sf::net::TransportOps{&A, &TestRead, &TestWrite, nullptr};
    }
    ftl::sf::net::TransportOps OpsB() noexcept {
        return ftl::sf::net::TransportOps{&B, &TestRead, &TestWrite, nullptr};
    }
};

void TestMalformedAndTruncated() {
    PacketHeader header;
    header.TypeId = 1;
    header.PayloadLength = 4;
    header.Sequence = 9;
    ftl::sf::u8 headerBytes[kPacketHeaderSize] = {};
    CHECK(EncodeHeader(header, ftl::sf::net::MutableByteSpan(
                                   headerBytes, sizeof(headerBytes))) ==
          CodecError::None);
    ftl::sf::usize consumed = 0;
    const Result<PacketHeader> parsed = DecodeHeader(
        ftl::sf::net::ByteSpan(headerBytes, sizeof(headerBytes)), PacketGuard{},
        &consumed);
    CHECK(parsed.Ok());
    CHECK(consumed == kPacketHeaderSize);
    CHECK(parsed.Value.TypeId == 1 && parsed.Value.Sequence == 9);

    for (ftl::sf::usize length = 0; length < kPacketHeaderSize; ++length) {
        CHECK(DecodeHeader(ftl::sf::net::ByteSpan(headerBytes, length), PacketGuard{})
                  .Error == CodecError::NeedMoreData);
    }
    CHECK(DecodeHeader(ftl::sf::net::ByteSpan(
                           static_cast<const ftl::sf::u8*>(nullptr), 5),
                       PacketGuard{})
              .Error == CodecError::InvalidArgument);
    PacketGuard smallGuard;
    smallGuard.MaxPayload = 64;
    ftl::sf::u8 mutated[kPacketHeaderSize] = {};
    std::memcpy(mutated, headerBytes, sizeof(mutated));
    mutated[0] ^= 0xFFu;
    CHECK(DecodeHeader(ftl::sf::net::ByteSpan(mutated, sizeof(mutated)), PacketGuard{})
              .Error == CodecError::BadMagic);
    std::memcpy(mutated, headerBytes, sizeof(mutated));
    mutated[4] = 2;
    CHECK(DecodeHeader(ftl::sf::net::ByteSpan(mutated, sizeof(mutated)), PacketGuard{})
              .Error == CodecError::BadVersion);
    std::memcpy(mutated, headerBytes, sizeof(mutated));
    mutated[5] = 0;
    mutated[6] = 0;
    CHECK(DecodeHeader(ftl::sf::net::ByteSpan(mutated, sizeof(mutated)), PacketGuard{})
              .Error == CodecError::BadType);
    std::memcpy(mutated, headerBytes, sizeof(mutated));
    mutated[10] = 100;
    CHECK(DecodeHeader(ftl::sf::net::ByteSpan(mutated, sizeof(mutated)), smallGuard)
              .Error == CodecError::MessageTooLarge);
    std::memcpy(mutated, headerBytes, sizeof(mutated));
    for (ftl::sf::usize i = 11; i < kPacketHeaderSize; ++i) {
        mutated[i] = 0;
    }
    CHECK(DecodeHeader(ftl::sf::net::ByteSpan(mutated, sizeof(mutated)), PacketGuard{})
              .Error == CodecError::BadFrame);

    // Connection rejects malformed/oversized headers before pool acquire.
    LoopbackHub hub;
    ftl::sf::net::BufferPool pool(128, 2);
    Connection receiver;
    CHECK(receiver.InitPlain(pool).Ok());
    CHECK(receiver.BindTransport(hub.OpsB()).Ok());
    ftl::sf::u8 badMagic[kPacketHeaderSize] = {};
    std::memcpy(badMagic, headerBytes, sizeof(badMagic));
    badMagic[0] ^= 0xAAu;
    CHECK(hub.AB.Push(badMagic, sizeof(badMagic)));
    ReceivedFrame frame;
    CHECK(Recv(receiver, &frame).Error == CodecError::BadMagic);
    CHECK(pool.GetStats().InUse == 0);

    ftl::sf::u8 tooLarge[kPacketHeaderSize] = {};
    std::memcpy(tooLarge, headerBytes, sizeof(tooLarge));
    tooLarge[7] = 0x01;
    tooLarge[8] = 0;
    tooLarge[9] = 0;
    tooLarge[10] = 0;
    CHECK(hub.AB.Push(tooLarge, sizeof(tooLarge)));
    CHECK(Recv(receiver, &frame).Error == CodecError::MessageTooLarge);
    CHECK(pool.GetStats().InUse == 0);

    // Closed/truncated stream releases any acquired pool buffer.
    ftl::sf::u8 wire[64] = {};
    const ftl::sf::usize wireSize =
        BuildPlainPingFrame(wire, sizeof(wire), PingPacket::kTypeId, 1, 5);
    CHECK(hub.AB.Push(wire, wireSize - 3));
    hub.B.ReadClosed = true;
    CHECK(Recv(receiver, &frame).Error == CodecError::Closed);
    CHECK(pool.GetStats().InUse == 0);
    CHECK(pool.GetStats().Cached == pool.GetStats().Allocated);
}

void TestConnectionPlainAndEncrypted() {
    LoopbackHub hub;
    ftl::sf::net::BufferPool pool(256, 8);
    Connection a;
    Connection b;
    CHECK(a.InitPlain(pool).Ok());
    CHECK(b.InitPlain(pool).Ok());
    CHECK(a.BindTransport(hub.OpsA()).Ok());
    CHECK(b.BindTransport(hub.OpsB()).Ok());
    CHECK(!a.BindTransport(ftl::sf::net::TransportOps{}).Ok());

    PingPacket ping;
    ping.id = 42;
    ping.timestamp = 123456789ull;
    CHECK(Send(a, ping).Ok());
    PingPacket gotPing;
    Result<PacketHeader> rx = Recv<PingPacket>(b, &gotPing);
    CHECK(rx.Ok());
    CHECK(rx.Value.Sequence == 1);
    CHECK(rx.Value.TypeId == PingPacket::kTypeId);
    CHECK(gotPing.id == 42 && gotPing.timestamp == 123456789ull);

    ChatPacket chat;
    chat.SetText("hello codec", 11);
    CHECK(Send(b, chat).Ok());
    ChatPacket gotChat;
    rx = Recv<ChatPacket>(a, gotChat);
    CHECK(rx.Ok());
    CHECK(rx.Value.Sequence == 1);
    CHECK(gotChat.length == 11);
    CHECK(std::memcmp(gotChat.text, "hello codec", 11) == 0);

    // Typed mismatch consumes the frame but rejects before packet Decode().
    ping.id = 7;
    CHECK(Send(a, ping).Ok());
    gTripwireDecodes = 0;
    TripwirePacket tripOut;
    CHECK(Recv<TripwirePacket>(b, &tripOut).Error == CodecError::BadType);
    CHECK(gTripwireDecodes == 0);
    ping.id = 9;
    CHECK(Send(a, ping).Ok());
    gotPing = PingPacket{};
    CHECK(Recv<PingPacket>(b, gotPing).Ok());
    CHECK(gotPing.id == 9);

    // Failed packet encode does not consume a sequence number.
    LoopbackHub guardedHub;
    Connection guarded;
    Connection guardedRx;
    PacketGuard smallGuard;
    smallGuard.MaxPayload = 12;
    CHECK(guarded.InitPlain(pool, smallGuard).Ok());
    CHECK(guardedRx.InitPlain(pool).Ok());
    CHECK(guarded.BindTransport(guardedHub.OpsA()).Ok());
    CHECK(guardedRx.BindTransport(guardedHub.OpsB()).Ok());
    BigPacket big;
    CHECK(Send(guarded, big).Error == CodecError::MessageTooLarge);
    ping.id = 55;
    CHECK(Send(guarded, ping).Ok());
    CHECK(Recv<PingPacket>(guardedRx, &gotPing).Ok());
    CHECK(gotPing.id == 55);
    CHECK(RecvFrame(b).Error == CodecError::WouldBlock);

    // ReceivedFrame payload view and raw frame send.
    LoopbackHub rawHub;
    Connection rawSender;
    Connection rawReceiver;
    CHECK(rawSender.InitPlain(pool).Ok());
    CHECK(rawReceiver.InitPlain(pool).Ok());
    CHECK(rawSender.BindTransport(rawHub.OpsA()).Ok());
    CHECK(rawReceiver.BindTransport(rawHub.OpsB()).Ok());
    const ftl::sf::u8 rawBytes[6] = {1, 2, 3, 4, 5, 6};
    CHECK(Send(rawSender, 7, ftl::sf::net::ByteSpan(rawBytes, sizeof(rawBytes))).Ok());
    ReceivedFrame frame;
    CHECK(Recv(rawReceiver, &frame).Ok());
    CHECK(frame.Header.TypeId == 7);
    CHECK(frame.Payload.Length == sizeof(rawBytes));
    CHECK(frame.Payload.Data == frame.Storage.Data() + kPacketHeaderSize);
    CHECK(frame.WireSize == kPacketHeaderSize + sizeof(rawBytes));
    CHECK(frame.Storage.Size() == frame.WireSize);
    CHECK(std::memcmp(frame.Payload.Data, rawBytes, sizeof(rawBytes)) == 0);

    // Connection PacketGuard rejects disallowed type before packet Decode().
    LoopbackHub guardHub;
    Connection guardSender;
    Connection guardReceiver;
    PacketGuard strictGuard;
    strictGuard.MaxTypeId = 1;
    CHECK(guardSender.InitPlain(pool).Ok());
    CHECK(guardReceiver.InitPlain(pool, strictGuard).Ok());
    CHECK(guardSender.BindTransport(guardHub.OpsA()).Ok());
    CHECK(guardReceiver.BindTransport(guardHub.OpsB()).Ok());
    TripwirePacket tripwire;
    tripwire.value = 321;
    CHECK(Send(guardSender, tripwire).Ok());
    gTripwireDecodes = 0;
    TripwirePacket tripwireOut;
    CHECK(Recv<TripwirePacket>(guardReceiver, &tripwireOut).Error ==
          CodecError::BadType);
    CHECK(gTripwireDecodes == 0);

    // Encrypted connection path, both directions.
    LoopbackHub encHub;
    Connection encA;
    Connection encB;
    CHECK(encA.InitEncrypted(pool, kTestKey, Role::Initiator).Ok());
    CHECK(encB.InitEncrypted(pool, kTestKey, Role::Responder).Ok());
    CHECK(encA.BindTransport(encHub.OpsA()).Ok());
    CHECK(encB.BindTransport(encHub.OpsB()).Ok());
    ChatPacket secret;
    secret.SetText("secret packet", 13);
    CHECK(Send(encA, secret).Ok());
    ChatPacket gotSecret;
    CHECK(Recv<ChatPacket>(encB, gotSecret).Ok());
    CHECK(gotSecret.length == 13);
    CHECK(std::memcmp(gotSecret.text, "secret packet", 13) == 0);
    ping.id = 88;
    CHECK(Send(encB, ping).Ok());
    CHECK(Recv<PingPacket>(encA, gotPing).Ok());
    CHECK(gotPing.id == 88);

    // Uninitialized / unbound diagnostics.
    Connection empty;
    CHECK(Send(empty, ping).Error == CodecError::NotInitialized);
    CHECK(Recv(empty, &frame).Error == CodecError::NotInitialized);
    Connection noTransport;
    CHECK(noTransport.InitPlain(pool).Ok());
    CHECK(Send(noTransport, ping).Error == CodecError::NotConnected);
    ReceivedFrame unused;
    CHECK(Recv(noTransport, &unused).Error == CodecError::NotConnected);
}

void TestBackpressureAndPartialIo() {
    // Send pool exhaustion.
    LoopbackHub hub;
    ftl::sf::net::BufferPool senderPool(128, 2);
    Connection sender;
    CHECK(sender.InitPlain(senderPool).Ok());
    CHECK(sender.BindTransport(hub.OpsA()).Ok());
    ftl::sf::net::Buffer hold1 = senderPool.Acquire();
    ftl::sf::net::Buffer hold2 = senderPool.Acquire();
    CHECK(hold1.Capacity() == 128 && hold2.Capacity() == 128);
    PingPacket ping;
    ping.id = 1;
    CHECK(Send(sender, ping).Error == CodecError::PoolExhausted);
    CHECK(senderPool.GetStats().Exhausted == 1);
    senderPool.Release(std::move(hold1));
    CHECK(Send(sender, ping).Ok());
    CHECK(Send(sender, ping).Ok());
    CHECK(senderPool.GetStats().InUse == 1); // hold2 still held
    senderPool.Release(std::move(hold2));
    CHECK(senderPool.GetStats().InUse == 0);

    // Receive pool exhaustion preserves parsed header and resumes.
    LoopbackHub rxHub;
    ftl::sf::net::BufferPool sendPool(128, 2);
    ftl::sf::net::BufferPool recvPool(128, 2);
    Connection tx;
    Connection rx;
    CHECK(tx.InitPlain(sendPool).Ok());
    CHECK(rx.InitPlain(recvPool).Ok());
    CHECK(tx.BindTransport(rxHub.OpsA()).Ok());
    CHECK(rx.BindTransport(rxHub.OpsB()).Ok());
    ping.id = 2;
    CHECK(Send(tx, ping).Ok());
    ftl::sf::net::Buffer rHold1 = recvPool.Acquire();
    ftl::sf::net::Buffer rHold2 = recvPool.Acquire();
    ReceivedFrame frame;
    CHECK(Recv(rx, &frame).Error == CodecError::PoolExhausted);
    CHECK(rx.RxHeaderReady);
    CHECK(recvPool.GetStats().Exhausted == 1);
    recvPool.Release(std::move(rHold1));
    PingPacket got;
    CHECK(Recv<PingPacket>(rx, &got).Ok());
    CHECK(got.id == 2);
    CHECK(recvPool.GetStats().InUse == 1); // rHold2 still held
    recvPool.Release(std::move(rHold2));
    CHECK(recvPool.GetStats().InUse == 0);

    // Partial reads with None progress, and WouldBlock mid-frame resume.
    LoopbackHub partialHub;
    ftl::sf::net::BufferPool pool(256, 4);
    Connection pa;
    Connection pb;
    CHECK(pa.InitPlain(pool).Ok());
    CHECK(pb.InitPlain(pool).Ok());
    CHECK(pa.BindTransport(partialHub.OpsA()).Ok());
    CHECK(pb.BindTransport(partialHub.OpsB()).Ok());
    partialHub.B.MaxChunk = 5;
    partialHub.A.MaxChunk = 3;
    ping.id = 3;
    CHECK(Send(pa, ping).Ok());
    CHECK(Recv<PingPacket>(pb, &got).Ok());
    CHECK(got.id == 3);

    LoopbackHub slowHub;
    ftl::sf::u8 wire[64] = {};
    const ftl::sf::usize wireSize =
        BuildPlainPingFrame(wire, sizeof(wire), PingPacket::kTypeId, 1, 44);
    CHECK(slowHub.AB.Push(wire, 10));
    Connection slowRx;
    CHECK(slowRx.InitPlain(pool).Ok());
    CHECK(slowRx.BindTransport(slowHub.OpsB()).Ok());
    slowHub.B.MaxChunk = 3;
    ReceivedFrame slowFrame;
    CHECK(Recv(slowRx, &slowFrame).Error == CodecError::WouldBlock);
    CHECK(slowRx.RxHeaderLen == 10);
    CHECK(slowHub.AB.Push(wire + 10, wireSize - 10));
    ping = PingPacket{};
    CHECK(Recv<PingPacket>(slowRx, &ping).Ok());
    CHECK(ping.id == 44);
    CHECK(RecvFrame(slowRx).Error == CodecError::WouldBlock);

    // Partial write then WouldBlock keeps pending Tx buffer; Flush completes.
    LoopbackHub writeHub;
    Connection writer;
    Connection reader;
    CHECK(writer.InitPlain(pool).Ok());
    CHECK(reader.InitPlain(pool).Ok());
    CHECK(writer.BindTransport(writeHub.OpsA()).Ok());
    CHECK(reader.BindTransport(writeHub.OpsB()).Ok());
    writeHub.A.MaxChunk = 4;
    writeHub.A.WriteBudget = 6;
    ping.id = 45;
    CHECK(Send(writer, ping).Error == CodecError::WouldBlock);
    CHECK(writer.TxActive);
    CHECK(writer.TxOffset == 6);
    CHECK(writeHub.AB.Available() == 6);
    CHECK(Send(writer, ping).Error == CodecError::WouldBlock);
    CHECK(writer.TxOffset == 6);
    writeHub.A.WriteBudget = -1;
    CHECK(Flush(writer).Ok());
    CHECK(!writer.TxActive);
    CHECK(Recv<PingPacket>(reader, &ping).Ok());
    CHECK(ping.id == 45);
    CHECK(Flush(writer).Ok());
}

void TestZeroExtraAllocationHotPath() {
    LoopbackHub hub;
    ftl::sf::net::BufferPool pool(128, 4);
    Connection a;
    Connection b;
    CHECK(a.InitEncrypted(pool, kTestKey, Role::Initiator).Ok());
    CHECK(b.InitEncrypted(pool, kTestKey, Role::Responder).Ok());
    CHECK(a.BindTransport(hub.OpsA()).Ok());
    CHECK(b.BindTransport(hub.OpsB()).Ok());

    PingPacket ping;
    ping.id = 1;
    ping.timestamp = 2;
    ReceivedFrame warm;
    CHECK(Send(a, ping).Ok());
    CHECK(Recv(b, &warm).Ok());
    CHECK(warm.Payload.Data == warm.Storage.Data() + kPacketHeaderSize);
    void* const blockAddress = static_cast<void*>(warm.Storage.Data());
    warm = ReceivedFrame{};
    const ftl::sf::net::BufferPool::Stats before = pool.GetStats();
    CHECK(before.InUse == 0);
    CHECK(before.Allocated == 1);
    CHECK(before.Misses == 1);
    CHECK(before.Exhausted == 0);

    constexpr int kIterations = 500;
    for (int i = 0; i < kIterations; ++i) {
        PingPacket outgoing;
        outgoing.id = static_cast<ftl::sf::u32>(1000 + i);
        outgoing.timestamp = static_cast<ftl::sf::u64>(i);
        CHECK(Send(a, outgoing).Ok());
        ReceivedFrame incoming;
        CHECK(Recv(b, &incoming).Ok());
        CHECK(incoming.Storage.Data() == blockAddress);
        CHECK(incoming.Payload.Data ==
              incoming.Storage.Data() + kPacketHeaderSize);
        ftl::sf::net::ByteReader reader(incoming.Payload, ftl::sf::net::Endian::Big);
        PingPacket decoded;
        CHECK(decoded.Decode(reader));
        CHECK(reader.Empty());
        CHECK(decoded.id == outgoing.id);
        CHECK(decoded.timestamp == outgoing.timestamp);
    }

    const ftl::sf::net::BufferPool::Stats after = pool.GetStats();
    CHECK(after.Allocated == before.Allocated);
    CHECK(after.Misses == before.Misses);
    CHECK(after.Exhausted == 0);
    CHECK(after.InUse == 0);
    CHECK(after.Cached == 1);
    CHECK(after.Hits ==
          before.Hits + static_cast<ftl::sf::u64>(2 * kIterations));

    // BufferPool exhaustion in standalone EncodePacket returns cleanly.
    ftl::sf::net::BufferPool smallPool(64, 1);
    WirePipeline wire;
    CHECK(wire.InitPlain() == CodecError::None);
    ftl::sf::net::Buffer only = smallPool.Acquire();
    CHECK(EncodePacket(wire, smallPool, ping).Error ==
          CodecError::PoolExhausted);
    CHECK(smallPool.GetStats().InUse == 1);
    smallPool.Release(std::move(only));
    CHECK(EncodePacket(wire, smallPool, ping).Ok());
    CHECK(smallPool.GetStats().InUse == 0);
}

void TestTcpLoopback() {
    ftl::sf::net::TcpListener listener;
    CHECK(listener.BindAndListen(ftl::sf::net::Address::LoopbackIpv4(0), 4).Ok());
    ftl::sf::net::Address local;
    CHECK(listener.LocalAddress(&local).Ok());
    ftl::sf::net::TcpStream client;
    CHECK(ftl::sf::net::TcpStream::Connect(local, &client, 2000).Ok());
    ftl::sf::net::Address peer;
    ftl::sf::net::TcpStream server;
    CHECK(listener.Accept(&peer, &server, 2000).Ok());
    CHECK(client.SetSendTimeoutMs(2000).Ok());
    CHECK(client.SetRecvTimeoutMs(2000).Ok());
    CHECK(server.SetSendTimeoutMs(2000).Ok());
    CHECK(server.SetRecvTimeoutMs(2000).Ok());

    ftl::sf::net::BufferPool pool(256, 4);
    Connection a;
    Connection b;
    CHECK(a.InitEncrypted(pool, kTestKey, Role::Initiator).Ok());
    CHECK(b.InitEncrypted(pool, kTestKey, Role::Responder).Ok());
    CHECK(a.BindStream(client).Ok());
    CHECK(b.BindStream(server).Ok());

    ChatPacket chat;
    chat.SetText("tcp loopback", 12);
    CHECK(Send(a, chat).Ok());
    ChatPacket gotChat;
    Result<PacketHeader> result = Recv<ChatPacket>(b, gotChat);
    CHECK(result.Ok());
    CHECK(result.Value.Sequence == 1);
    CHECK(gotChat.length == 12);
    CHECK(std::memcmp(gotChat.text, "tcp loopback", 12) == 0);

    PingPacket ping;
    ping.id = 31337;
    ping.timestamp = 42424242ull;
    CHECK(Send(b, ping).Ok());
    PingPacket gotPing;
    result = Recv<PingPacket>(a, gotPing);
    CHECK(result.Ok());
    CHECK(result.Value.Sequence == 1);
    CHECK(gotPing.id == 31337 && gotPing.timestamp == 42424242ull);

    a.UnbindTransport();
    b.UnbindTransport();
    CHECK(client.Close().Ok());
    CHECK(server.Close().Ok());
    CHECK(listener.Close().Ok());
    CHECK(pool.GetStats().InUse == 0);
}

void TestMoveAndLifetime() {
    ftl::sf::net::BufferPool pool(128, 4);
    LoopbackHub hub;
    Connection a;
    Connection b;
    CHECK(a.InitPlain(pool).Ok());
    CHECK(b.InitPlain(pool).Ok());
    CHECK(a.BindTransport(hub.OpsA()).Ok());
    CHECK(b.BindTransport(hub.OpsB()).Ok());

    PingPacket ping;
    ping.id = 11;
    CHECK(Send(a, ping).Ok());
    ReceivedFrame frame;
    CHECK(Recv(b, &frame).Ok());
    const void* payloadAddress = frame.Payload.Data;
    ftl::sf::u8 saved[12] = {};
    std::memcpy(saved, frame.Payload.Data, 12);
    ReceivedFrame moved(std::move(frame));
    CHECK(frame.Storage.Data() == nullptr);
    CHECK(frame.Storage.Size() == 0);
    CHECK(moved.Storage.Data() != nullptr);
    CHECK(moved.Payload.Data == payloadAddress);
    CHECK(moved.Payload.Length == 12);
    CHECK(std::memcmp(moved.Payload.Data, saved, 12) == 0);
    ReceivedFrame movedTo;
    movedTo = std::move(moved);
    CHECK(moved.Storage.Data() == nullptr);
    CHECK(movedTo.Payload.Data == payloadAddress);
    CHECK(std::memcmp(movedTo.Payload.Data, saved, 12) == 0);
    CHECK(pool.GetStats().InUse == 1);
    movedTo = ReceivedFrame{};
    CHECK(pool.GetStats().InUse == 0);

    // Connection move transfers transport, pool, keys and sequence state.
    Connection movedA(std::move(a));
    CHECK(a.Pool == nullptr);
    CHECK(!a.Wire.IsReady());
    CHECK(Send(a, ping).Error == CodecError::NotInitialized);
    CHECK(movedA.Pool == &pool);
    CHECK(movedA.Wire.IsReady());
    CHECK(Send(movedA, ping).Ok());
    PingPacket gotPing;
    CHECK(Recv<PingPacket>(b, &gotPing).Ok());
    CHECK(gotPing.id == 11);

    // Move assignment releases the destination's pending receive buffer.
    LoopbackHub pendingHub;
    ftl::sf::net::BufferPool pendingPool(128, 2);
    Connection pending;
    CHECK(pending.InitPlain(pendingPool).Ok());
    CHECK(pending.BindTransport(pendingHub.OpsB()).Ok());
    ftl::sf::u8 wire[64] = {};
    const ftl::sf::usize wireSize =
        BuildPlainPingFrame(wire, sizeof(wire), PingPacket::kTypeId, 1, 8);
    CHECK(pendingHub.AB.Push(wire, wireSize - 4));
    ReceivedFrame pendingFrame;
    CHECK(Recv(pending, &pendingFrame).Error == CodecError::WouldBlock);
    CHECK(pendingPool.GetStats().InUse == 1);
    Connection target;
    target = std::move(movedA);
    CHECK(movedA.Pool == nullptr);
    CHECK(target.Pool == &pool);
    CHECK(target.Wire.IsReady());

    pending = std::move(target);
    CHECK(pendingPool.GetStats().InUse == 0);
    CHECK(pending.Pool == &pool);
    CHECK(target.Pool == nullptr);
    CHECK(target.Wire.IsReady() == false);
    CHECK(Send(pending, ping).Ok());
    CHECK(Recv<PingPacket>(b, &gotPing).Ok());
    CHECK(gotPing.id == 11);

    // EncryptedCodec and WirePipeline move preserve keys and wipe source state.
    EncryptedCodec codec;
    CHECK(codec.Init(kTestKey, Role::Initiator) == CodecError::None);
    EncryptedCodec movedCodec(std::move(codec));
    CHECK(!codec.Ready());
    CHECK(movedCodec.Ready());
    PacketHeader header;
    header.TypeId = 1;
    header.PayloadLength = 4;
    header.Sequence = 1;
    const ftl::sf::u8 plain[4] = {1, 2, 3, 4};
    ftl::sf::u8 sealed[64] = {};
    ftl::sf::usize written = 0;
    CHECK(codec.Seal(header, ftl::sf::net::ByteSpan(plain, 4),
                     ftl::sf::net::MutableByteSpan(sealed, sizeof(sealed)),
                     &written) == CodecError::NotInitialized);
    CHECK(movedCodec.Seal(header, ftl::sf::net::ByteSpan(plain, 4),
                          ftl::sf::net::MutableByteSpan(sealed, sizeof(sealed)),
                          &written) == CodecError::None);
    EncryptedCodec decryptor;
    CHECK(decryptor.Init(kTestKey, Role::Responder) == CodecError::None);
    CHECK(decryptor.OpenInPlace(ftl::sf::net::MutableByteSpan(sealed, written),
                                PacketGuard{})
              .Ok());
    WirePipeline pipeline;
    CHECK(pipeline.InitEncrypted(kTestKey, Role::Initiator) == CodecError::None);
    WirePipeline movedPipeline(std::move(pipeline));
    CHECK(!pipeline.IsReady());
    CHECK(movedPipeline.IsReady());
    ftl::sf::net::Buffer emptyBuffer;
    CHECK(pipeline.EncodePacket(emptyBuffer, ping) ==
          CodecError::NotInitialized);

    // Reset releases pending buffers and wipes state.
    LoopbackHub resetHub;
    ftl::sf::net::BufferPool resetPool(128, 2);
    Connection resetConn;
    CHECK(resetConn.InitPlain(resetPool).Ok());
    CHECK(resetConn.BindTransport(resetHub.OpsB()).Ok());
    CHECK(resetHub.AB.Push(wire, wireSize - 4));
    CHECK(Recv(resetConn, &pendingFrame).Error == CodecError::WouldBlock);
    CHECK(resetPool.GetStats().InUse == 1);
    resetConn.Reset();
    CHECK(resetPool.GetStats().InUse == 0);
    CHECK(resetConn.Pool == nullptr);
    CHECK(!resetConn.Wire.IsReady());
    CHECK(pool.GetStats().InUse == 0);
}

void TestPoolLifetimeWithFrames() {
    LoopbackHub hub;
    ftl::sf::net::BufferPool* pool = new ftl::sf::net::BufferPool(128, 2);
    Connection receiver;
    CHECK(receiver.InitPlain(*pool).Ok());
    CHECK(receiver.BindTransport(hub.OpsB()).Ok());
    ftl::sf::u8 wire[64] = {};
    const ftl::sf::usize wireSize =
        BuildPlainPingFrame(wire, sizeof(wire), PingPacket::kTypeId, 1, 777);
    CHECK(hub.AB.Push(wire, wireSize));
    ReceivedFrame frame;
    CHECK(Recv(receiver, &frame).Ok());
    CHECK(frame.Storage.Capacity() == 128);
    delete pool;
    // Frame and its pool-backed storage survive pool destruction.
    CHECK(frame.Header.TypeId == PingPacket::kTypeId);
    CHECK(frame.Payload.Length == 12);
    CHECK(frame.Payload.Data == frame.Storage.Data() + kPacketHeaderSize);
    PingPacket decoded;
    ftl::sf::net::ByteReader reader(frame.Payload, ftl::sf::net::Endian::Big);
    CHECK(decoded.Decode(reader));
    CHECK(decoded.id == 777);
    frame = ReceivedFrame{};

    // Pending receive buffer in a Connection also survives pool destruction.
    ftl::sf::net::BufferPool* pendingPool = new ftl::sf::net::BufferPool(128, 2);
    LoopbackHub pendingHub;
    Connection pending;
    CHECK(pending.InitPlain(*pendingPool).Ok());
    CHECK(pending.BindTransport(pendingHub.OpsB()).Ok());
    CHECK(pendingHub.AB.Push(wire, wireSize - 4));
    ReceivedFrame partial;
    CHECK(Recv(pending, &partial).Error == CodecError::WouldBlock);
    CHECK(pending.RxActive);
    delete pendingPool;
    pending.Reset();
    CHECK(!pending.RxActive);
}

} // namespace

void SilentAllocError(const ftl::AllocErrorInfo&) noexcept {}

int main() {
    ftl::mt::set_alloc_error_hook(&SilentAllocError);
    TestConceptAndPlainRoundTrip();
    TestPlainStandalone();
    TestEncryptedRoundTripAndTamper();
    TestReplayAndSlidingWindow();
    TestNonceMonotonicityAndWrap();
    TestGuardBeforeDecode();
    TestMalformedAndTruncated();
    TestConnectionPlainAndEncrypted();
    TestBackpressureAndPartialIo();
    TestZeroExtraAllocationHotPath();
    TestTcpLoopback();
    TestMoveAndLifetime();
    TestPoolLifetimeWithFrames();
    std::printf("NetworkCodecTest passed: %d checks\n", gChecks);
    return 0;
}
