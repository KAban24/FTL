#pragma once

// FTL network packet/frame codec layer built on ftl::sf::net checked buffers.
// Слой пакетного/кадрового кодека сети FTL поверх проверенных буферов ftl::sf::net.
//
// Wire format (all integers are big-endian / network byte order):
//   offset  size  field
//   0       4     magic = 0x46544C4E ("FTLN")
//   4       1     version = 1
//   5       2     typeId
//   7       4     payloadLen (u32)
//   11      8     seq (u64, starts at 1, never 0)
//   19      N     payload (plain) or ciphertext (encrypted)
//   19+N    16    Poly1305 tag (encrypted only, RFC 8439 ChaCha20-Poly1305)
//
// Encrypted frames use HKDF-SHA256 directional subkeys derived from the
// session key. The 96-bit AEAD nonce is 4 zero bytes followed by the 64-bit
// sequence number in big-endian. The 19-byte header is the AEAD AAD. Send
// sequence numbers are strictly monotonic and exhausting 2^64-1 fails with
// SequenceOverflow instead of wrapping. Receive uses a 64-bit sliding replay
// window: duplicates and sequences older than the window are rejected.
// The caller must supply a fresh session key per connection; reinitializing
// a connection with the same key restarts sequence numbers at 1.
//
// Security caveat / Предупреждение по безопасности:
// This is an experimental library codec using experimental crypto primitives;
// it has not been independently audited. Do not treat it as production TLS
// without external cryptographic review and a real key-exchange protocol.
// Это экспериментальный кодек на экспериментальной криптографии без
// независимого аудита; не заменяет production TLS без внешней проверки.
//
// No exceptions, no RTTI, no virtual calls. Hot paths allocate only through
// the bound ftl::sf::net::BufferPool; no hidden global state or mutexes.

#include "network.hpp"
#include "crypto/chacha20.hpp"

#include "concepts.hpp"
#include "traits.hpp"
#include "utility.hpp"

namespace ftl {
namespace nw {

using ftl::sf::u8;
using ftl::sf::u16;
using ftl::sf::u32;
using ftl::sf::u64;
using ftl::sf::usize;

inline constexpr u32 kWireMagic = 0x46544C4Eu; // "FTLN" big-endian
inline constexpr u8 kWireVersion = 1u;
inline constexpr usize kPacketHeaderSize = 19;
inline constexpr usize kAeadTagSize = 16;
inline constexpr usize kKeySize = 32;
inline constexpr usize kNonceSize = 12;
inline constexpr u32 kDefaultMaxPayload = 1u << 20;
inline constexpr u64 kFirstSequence = 1;

enum class CodecError : u32 {
    None = 0,
    InvalidArgument,
    NotInitialized,
    NotConnected,
    OutOfMemory,
    BufferFull,
    WouldBlock,
    NeedMoreData,
    Closed,
    Timeout,
    MessageTooLarge,
    BadMagic,
    BadVersion,
    BadType,
    BadFrame,
    AuthFailed,
    Replay,
    Overflow,
    SequenceOverflow,
    EncodeFailed,
    DecodeFailed,
    PoolExhausted,
    TransportError
};

inline const char* CodecErrorName(CodecError error) noexcept {
    switch (error) {
        case CodecError::None: return "None";
        case CodecError::InvalidArgument: return "InvalidArgument";
        case CodecError::NotInitialized: return "NotInitialized";
        case CodecError::NotConnected: return "NotConnected";
        case CodecError::OutOfMemory: return "OutOfMemory";
        case CodecError::BufferFull: return "BufferFull";
        case CodecError::WouldBlock: return "WouldBlock";
        case CodecError::NeedMoreData: return "NeedMoreData";
        case CodecError::Closed: return "Closed";
        case CodecError::Timeout: return "Timeout";
        case CodecError::MessageTooLarge: return "MessageTooLarge";
        case CodecError::BadMagic: return "BadMagic";
        case CodecError::BadVersion: return "BadVersion";
        case CodecError::BadType: return "BadType";
        case CodecError::BadFrame: return "BadFrame";
        case CodecError::AuthFailed: return "AuthFailed";
        case CodecError::Replay: return "Replay";
        case CodecError::Overflow: return "Overflow";
        case CodecError::SequenceOverflow: return "SequenceOverflow";
        case CodecError::EncodeFailed: return "EncodeFailed";
        case CodecError::DecodeFailed: return "DecodeFailed";
        case CodecError::PoolExhausted: return "PoolExhausted";
        case CodecError::TransportError: return "TransportError";
    }
    return "Unknown";
}

constexpr ftl::sf::net::NetError ToNetError(CodecError error) noexcept {
    switch (error) {
        case CodecError::None: return ftl::sf::net::NetError::None;
        case CodecError::InvalidArgument: return ftl::sf::net::NetError::InvalidArgument;
        case CodecError::NotInitialized: return ftl::sf::net::NetError::InvalidArgument;
        case CodecError::NotConnected: return ftl::sf::net::NetError::Closed;
        case CodecError::OutOfMemory: return ftl::sf::net::NetError::OutOfMemory;
        case CodecError::BufferFull: return ftl::sf::net::NetError::BufferFull;
        case CodecError::WouldBlock: return ftl::sf::net::NetError::WouldBlock;
        case CodecError::NeedMoreData: return ftl::sf::net::NetError::NeedMoreData;
        case CodecError::Closed: return ftl::sf::net::NetError::Closed;
        case CodecError::Timeout: return ftl::sf::net::NetError::Timeout;
        case CodecError::MessageTooLarge: return ftl::sf::net::NetError::MessageTooLarge;
        case CodecError::BadMagic: return ftl::sf::net::NetError::BadMagic;
        case CodecError::BadVersion: return ftl::sf::net::NetError::BadVersion;
        case CodecError::BadType: return ftl::sf::net::NetError::BadFrame;
        case CodecError::BadFrame: return ftl::sf::net::NetError::BadFrame;
        case CodecError::AuthFailed: return ftl::sf::net::NetError::ChecksumMismatch;
        case CodecError::Replay: return ftl::sf::net::NetError::BadFrame;
        case CodecError::Overflow: return ftl::sf::net::NetError::Overflow;
        case CodecError::SequenceOverflow: return ftl::sf::net::NetError::Overflow;
        case CodecError::EncodeFailed: return ftl::sf::net::NetError::InvalidArgument;
        case CodecError::DecodeFailed: return ftl::sf::net::NetError::BadFrame;
        case CodecError::PoolExhausted: return ftl::sf::net::NetError::PoolExhausted;
        case CodecError::TransportError: return ftl::sf::net::NetError::Closed;
    }
    return ftl::sf::net::NetError::BadFrame;
}

inline CodecError FromNetError(ftl::sf::net::NetError error) noexcept {
    switch (error) {
        case ftl::sf::net::NetError::None: return CodecError::None;
        case ftl::sf::net::NetError::InvalidArgument: return CodecError::InvalidArgument;
        case ftl::sf::net::NetError::OutOfMemory: return CodecError::OutOfMemory;
        case ftl::sf::net::NetError::BufferFull: return CodecError::BufferFull;
        case ftl::sf::net::NetError::BufferEmpty: return CodecError::NeedMoreData;
        case ftl::sf::net::NetError::NeedMoreData: return CodecError::NeedMoreData;
        case ftl::sf::net::NetError::MessageTooLarge: return CodecError::MessageTooLarge;
        case ftl::sf::net::NetError::ChecksumMismatch: return CodecError::AuthFailed;
        case ftl::sf::net::NetError::BadMagic: return CodecError::BadMagic;
        case ftl::sf::net::NetError::BadVersion: return CodecError::BadVersion;
        case ftl::sf::net::NetError::BadFrame: return CodecError::BadFrame;
        case ftl::sf::net::NetError::Overflow: return CodecError::Overflow;
        case ftl::sf::net::NetError::WouldBlock: return CodecError::WouldBlock;
        case ftl::sf::net::NetError::Closed: return CodecError::Closed;
        case ftl::sf::net::NetError::Timeout: return CodecError::Timeout;
        case ftl::sf::net::NetError::PoolExhausted: return CodecError::PoolExhausted;
    }
    return CodecError::TransportError;
}

template <typename T>
struct Result {
    CodecError Error = CodecError::None;
    T Value{};

    Result() noexcept = default;
    Result(const Result&) = default;
    Result(Result&&) noexcept = default;
    Result& operator=(const Result&) = default;
    Result& operator=(Result&&) noexcept = default;

    [[nodiscard]] bool Ok() const noexcept {
        return Error == CodecError::None;
    }
    explicit operator bool() const noexcept { return Ok(); }
    [[nodiscard]] ftl::sf::net::NetError ErrorCode() const noexcept {
        return ToNetError(Error);
    }

    static Result Success(T value) noexcept {
        Result result;
        result.Error = CodecError::None;
        result.Value = static_cast<T&&>(value);
        return result;
    }
    static Result Failure(CodecError error) noexcept {
        Result result;
        result.Error = error;
        return result;
    }
};

template <>
struct Result<void> {
    CodecError Error = CodecError::None;

    [[nodiscard]] bool Ok() const noexcept {
        return Error == CodecError::None;
    }
    explicit operator bool() const noexcept { return Ok(); }
    [[nodiscard]] ftl::sf::net::NetError ErrorCode() const noexcept {
        return ToNetError(Error);
    }

    static Result Success() noexcept {
        Result result;
        result.Error = CodecError::None;
        return result;
    }
    static Result Failure(CodecError error) noexcept {
        Result result;
        result.Error = error;
        return result;
    }
};

using Status = Result<void>;

struct PacketHeader {
    u32 Magic = kWireMagic;
    u8 Version = kWireVersion;
    u16 TypeId = 0;
    u32 PayloadLength = 0;
    u64 Sequence = 0;
};

struct PacketGuard {
    u8 Version = kWireVersion;
    u16 MinTypeId = 1;
    u16 MaxTypeId = 0xFFFFu;
    u32 MaxPayload = kDefaultMaxPayload;
    bool (*TypeAllowedFn)(u16 typeId, void* context) noexcept = nullptr;
    void* TypeContext = nullptr;

    [[nodiscard]] bool AllowsType(u16 typeId) const noexcept {
        if (typeId == 0) {
            return false;
        }
        const u16 minimum = MinTypeId == 0 ? static_cast<u16>(1) : MinTypeId;
        if (typeId < minimum || typeId > MaxTypeId) {
            return false;
        }
        if (TypeAllowedFn != nullptr &&
            !TypeAllowedFn(typeId, TypeContext)) {
            return false;
        }
        return true;
    }

    [[nodiscard]] CodecError Validate(const PacketHeader& header) const noexcept {
        if (header.Magic != kWireMagic) {
            return CodecError::BadMagic;
        }
        if (header.Version != kWireVersion || header.Version != Version) {
            return CodecError::BadVersion;
        }
        if (header.TypeId == 0 || !AllowsType(header.TypeId)) {
            return CodecError::BadType;
        }
        if (header.PayloadLength > MaxPayload) {
            return CodecError::MessageTooLarge;
        }
        if (header.Sequence == 0) {
            return CodecError::BadFrame;
        }
        return CodecError::None;
    }
};

inline constexpr usize TextLength(const char* text) noexcept {
    usize length = 0;
    while (text[length] != '\0') {
        ++length;
    }
    return length;
}

inline constexpr bool AddSize(usize left, usize right, usize* out) noexcept {
    if (out == nullptr) {
        return false;
    }
    if (right > static_cast<usize>(-1) - left) {
        return false;
    }
    *out = left + right;
    return true;
}

inline CodecError EncodeHeader(const PacketHeader& header,
                               ftl::sf::net::MutableByteSpan output) noexcept {
    if (output.Data == nullptr) {
        return CodecError::InvalidArgument;
    }
    if (output.Length < kPacketHeaderSize) {
        return CodecError::BufferFull;
    }
    ftl::sf::net::ByteWriter writer(output, ftl::sf::net::Endian::Big);
    const bool ok = writer.WriteU32(header.Magic) &&
                    writer.WriteU8(header.Version) &&
                    writer.WriteU16(header.TypeId) &&
                    writer.WriteU32(header.PayloadLength) &&
                    writer.WriteU64(header.Sequence);
    return ok ? CodecError::None : CodecError::InvalidArgument;
}

inline Result<PacketHeader> DecodeHeader(
    ftl::sf::net::ByteSpan input, const PacketGuard& guard = PacketGuard{},
    usize* consumed = nullptr) noexcept {
    if (consumed != nullptr) {
        *consumed = 0;
    }
    if (input.Data == nullptr) {
        if (input.Length != 0) {
            return Result<PacketHeader>::Failure(CodecError::InvalidArgument);
        }
        return Result<PacketHeader>::Failure(CodecError::NeedMoreData);
    }
    if (input.Length < kPacketHeaderSize) {
        return Result<PacketHeader>::Failure(CodecError::NeedMoreData);
    }
    ftl::sf::net::ByteReader reader(input, ftl::sf::net::Endian::Big);
    PacketHeader header{};
    u8 version = 0;
    const bool ok = reader.ReadU32(&header.Magic) &&
                    reader.ReadU8(&version) &&
                    reader.ReadU16(&header.TypeId) &&
                    reader.ReadU32(&header.PayloadLength) &&
                    reader.ReadU64(&header.Sequence);
    if (!ok) {
        return Result<PacketHeader>::Failure(CodecError::NeedMoreData);
    }
    header.Version = version;
    const CodecError error = guard.Validate(header);
    if (error != CodecError::None) {
        return Result<PacketHeader>::Failure(error);
    }
    if (consumed != nullptr) {
        *consumed = kPacketHeaderSize;
    }
    return Result<PacketHeader>::Success(header);
}

struct DecodedFrame {
    PacketHeader Header{};
    ftl::sf::net::ByteSpan Payload{};
    usize WireSize = 0;
};

class SequenceCounter {
public:
    static constexpr u64 kFirst = kFirstSequence;
    static constexpr u64 kLast = 0xFFFFFFFFFFFFFFFFull;

    constexpr SequenceCounter() noexcept = default;
    explicit constexpr SequenceCounter(u64 next) noexcept : Next_(next) {}

    void Reset() noexcept { Next_ = kFirst; }
    [[nodiscard]] bool Exhausted() const noexcept { return Next_ == 0; }
    [[nodiscard]] u64 Peek() const noexcept { return Next_; }

    CodecError Take(u64* sequence) noexcept {
        if (sequence == nullptr) {
            return CodecError::InvalidArgument;
        }
        if (Next_ == 0) {
            return CodecError::SequenceOverflow;
        }
        *sequence = Next_;
        Next_ = Next_ == kLast ? 0 : Next_ + 1;
        return CodecError::None;
    }

private:
    u64 Next_ = kFirst;
};

class ReplayWindow {
public:
    static constexpr u64 kWidth = 64;

    void Reset() noexcept {
        Highest_ = 0;
        Bitmap_ = 0;
    }

    [[nodiscard]] bool CanAccept(u64 sequence) const noexcept {
        if (sequence == 0) {
            return false;
        }
        if (sequence > Highest_) {
            return true;
        }
        const u64 delta = Highest_ - sequence;
        if (delta >= kWidth) {
            return false;
        }
        return ((Bitmap_ >> static_cast<unsigned>(delta)) & 1ull) == 0;
    }

    bool Mark(u64 sequence) noexcept {
        if (sequence == 0) {
            return false;
        }
        if (sequence > Highest_) {
            const u64 shift = sequence - Highest_;
            if (shift >= kWidth) {
                Bitmap_ = 1ull;
            } else {
                Bitmap_ = (Bitmap_ << static_cast<unsigned>(shift)) | 1ull;
            }
            Highest_ = sequence;
            return true;
        }
        const u64 delta = Highest_ - sequence;
        if (delta >= kWidth) {
            return false;
        }
        const u64 bit = 1ull << static_cast<unsigned>(delta);
        if ((Bitmap_ & bit) != 0) {
            return false;
        }
        Bitmap_ |= bit;
        return true;
    }

    [[nodiscard]] u64 Highest() const noexcept { return Highest_; }
    [[nodiscard]] u64 Bitmap() const noexcept { return Bitmap_; }

private:
    u64 Highest_ = 0;
    u64 Bitmap_ = 0;
};

enum class Role : u8 {
    Initiator = 0,
    Responder = 1
};

class EncryptedCodec {
public:
    static constexpr bool kEncrypted = true;
    static constexpr usize kOverhead = kPacketHeaderSize + kAeadTagSize;

    EncryptedCodec() noexcept : TxKey_{}, RxKey_{}, Ready_(false) {}
    ~EncryptedCodec() noexcept { Clear(); }

    EncryptedCodec(const EncryptedCodec&) = delete;
    EncryptedCodec& operator=(const EncryptedCodec&) = delete;

    EncryptedCodec(EncryptedCodec&& other) noexcept
        : TxKey_{}, RxKey_{}, Ready_(other.Ready_) {
        for (usize i = 0; i < kKeySize; ++i) {
            TxKey_[i] = other.TxKey_[i];
            RxKey_[i] = other.RxKey_[i];
        }
        other.Clear();
    }

    EncryptedCodec& operator=(EncryptedCodec&& other) noexcept {
        if (this != &other) {
            Clear();
            for (usize i = 0; i < kKeySize; ++i) {
                TxKey_[i] = other.TxKey_[i];
                RxKey_[i] = other.RxKey_[i];
            }
            Ready_ = other.Ready_;
            other.Clear();
        }
        return *this;
    }

    void Clear() noexcept {
        ftl::sf::detail::CryptoSecureZero(TxKey_, sizeof(TxKey_));
        ftl::sf::detail::CryptoSecureZero(RxKey_, sizeof(RxKey_));
        Ready_ = false;
    }

    [[nodiscard]] bool Ready() const noexcept { return Ready_; }

    CodecError Init(const u8 key[kKeySize], Role role) noexcept {
        if (key == nullptr) {
            return CodecError::InvalidArgument;
        }
        Clear();
        const char* sendInfo = role == Role::Initiator
                                   ? "ftl-nw/v1 initiator->responder"
                                   : "ftl-nw/v1 responder->initiator";
        const char* recvInfo = role == Role::Initiator
                                   ? "ftl-nw/v1 responder->initiator"
                                   : "ftl-nw/v1 initiator->responder";
        static constexpr char kSalt[] = "ftl-nw/v1";
        const bool sendOk = ftl::sf::HkdfSha256(
            kSalt, sizeof(kSalt) - 1, key, kKeySize, sendInfo,
            TextLength(sendInfo), TxKey_, kKeySize);
        const bool recvOk = ftl::sf::HkdfSha256(
            kSalt, sizeof(kSalt) - 1, key, kKeySize, recvInfo,
            TextLength(recvInfo), RxKey_, kKeySize);
        if (!sendOk || !recvOk) {
            Clear();
            return CodecError::EncodeFailed;
        }
        Ready_ = true;
        return CodecError::None;
    }

    // Nonce = 4 zero bytes || big-endian 64-bit sequence.
    static void MakeNonce(u64 sequence, u8 nonce[kNonceSize]) noexcept {
        if (nonce == nullptr) {
            return;
        }
        nonce[0] = 0;
        nonce[1] = 0;
        nonce[2] = 0;
        nonce[3] = 0;
        u64 value = sequence;
        for (usize i = 0; i < 8; ++i) {
            nonce[11 - i] = static_cast<u8>(value & 0xFFu);
            value >>= 8;
        }
    }

    CodecError Seal(const PacketHeader& header, ftl::sf::net::ByteSpan plaintext,
                    ftl::sf::net::MutableByteSpan output,
                    usize* written = nullptr) const noexcept {
        if (written != nullptr) {
            *written = 0;
        }
        if (!Ready_) {
            return CodecError::NotInitialized;
        }
        if (header.Magic != kWireMagic || header.Version != kWireVersion ||
            header.TypeId == 0 || header.Sequence == 0) {
            return CodecError::InvalidArgument;
        }
        if (header.PayloadLength != plaintext.Length) {
            return CodecError::InvalidArgument;
        }
        if (plaintext.Length != 0 && plaintext.Data == nullptr) {
            return CodecError::InvalidArgument;
        }
        usize total = 0;
        if (!AddSize(kPacketHeaderSize, plaintext.Length, &total) ||
            !AddSize(total, kAeadTagSize, &total)) {
            return CodecError::Overflow;
        }
        if (output.Data == nullptr) {
            return CodecError::InvalidArgument;
        }
        if (output.Length < total) {
            return CodecError::BufferFull;
        }
        const CodecError headerError = EncodeHeader(
            header, ftl::sf::net::MutableByteSpan(output.Data, kPacketHeaderSize));
        if (headerError != CodecError::None) {
            return headerError;
        }
        u8 nonce[kNonceSize];
        MakeNonce(header.Sequence, nonce);
        u8* ciphertext = output.Data + kPacketHeaderSize;
        u8* tag = ciphertext + plaintext.Length;
        const bool ok = ftl::sf::ChaCha20Poly1305::SealWithKey(
            TxKey_, kKeySize, nonce, output.Data, kPacketHeaderSize,
            plaintext.Data, plaintext.Length, ciphertext, tag);
        ftl::sf::detail::CryptoSecureZero(nonce, sizeof(nonce));
        if (!ok) {
            return CodecError::EncodeFailed;
        }
        if (written != nullptr) {
            *written = total;
        }
        return CodecError::None;
    }

    // Decrypts and authenticates a header already validated by PacketGuard.
    // The frame buffer must be mutable because plaintext overwrites ciphertext.
    CodecError OpenInPlaceParsed(const PacketHeader& header,
                                 ftl::sf::net::MutableByteSpan frame) const noexcept {
        if (!Ready_) {
            return CodecError::NotInitialized;
        }
        if (header.Magic != kWireMagic || header.Version != kWireVersion ||
            header.TypeId == 0 || header.Sequence == 0) {
            return CodecError::InvalidArgument;
        }
        usize total = 0;
        if (!AddSize(kPacketHeaderSize,
                     static_cast<usize>(header.PayloadLength), &total) ||
            !AddSize(total, kAeadTagSize, &total)) {
            return CodecError::Overflow;
        }
        if (frame.Data == nullptr) {
            return CodecError::InvalidArgument;
        }
        if (frame.Length < total) {
            return CodecError::NeedMoreData;
        }
        u8 nonce[kNonceSize];
        MakeNonce(header.Sequence, nonce);
        u8* payload = frame.Data + kPacketHeaderSize;
        const u8* tag = payload + header.PayloadLength;
        const bool ok = ftl::sf::ChaCha20Poly1305::OpenWithKey(
            RxKey_, kKeySize, nonce, frame.Data, kPacketHeaderSize, payload,
            static_cast<usize>(header.PayloadLength), tag, payload);
        ftl::sf::detail::CryptoSecureZero(nonce, sizeof(nonce));
        if (!ok) {
            return CodecError::AuthFailed;
        }
        return CodecError::None;
    }

    Result<DecodedFrame> OpenInPlace(
        ftl::sf::net::MutableByteSpan frame,
        const PacketGuard& guard = PacketGuard{}) const noexcept {
        if (!Ready_) {
            return Result<DecodedFrame>::Failure(CodecError::NotInitialized);
        }
        const Result<PacketHeader> parsed = DecodeHeader(
            ftl::sf::net::ByteSpan(frame.Data, frame.Length), guard);
        if (!parsed.Ok()) {
            return Result<DecodedFrame>::Failure(parsed.Error);
        }
        usize total = 0;
        if (!AddSize(kPacketHeaderSize,
                     static_cast<usize>(parsed.Value.PayloadLength), &total) ||
            !AddSize(total, kAeadTagSize, &total)) {
            return Result<DecodedFrame>::Failure(CodecError::Overflow);
        }
        if (frame.Length < total) {
            return Result<DecodedFrame>::Failure(CodecError::NeedMoreData);
        }
        const CodecError error = OpenInPlaceParsed(
            parsed.Value, ftl::sf::net::MutableByteSpan(frame.Data, total));
        if (error != CodecError::None) {
            return Result<DecodedFrame>::Failure(error);
        }
        DecodedFrame decoded;
        decoded.Header = parsed.Value;
        decoded.Payload = ftl::sf::net::ByteSpan(
            frame.Data + kPacketHeaderSize,
            static_cast<usize>(parsed.Value.PayloadLength));
        decoded.WireSize = total;
        return Result<DecodedFrame>::Success(decoded);
    }

    Result<DecodedFrame> Open(
        ftl::sf::net::ByteSpan frame, ftl::sf::net::MutableByteSpan plaintextOut,
        const PacketGuard& guard = PacketGuard{}) const noexcept {
        if (!Ready_) {
            return Result<DecodedFrame>::Failure(CodecError::NotInitialized);
        }
        const Result<PacketHeader> parsed = DecodeHeader(frame, guard);
        if (!parsed.Ok()) {
            return Result<DecodedFrame>::Failure(parsed.Error);
        }
        usize total = 0;
        if (!AddSize(kPacketHeaderSize,
                     static_cast<usize>(parsed.Value.PayloadLength), &total) ||
            !AddSize(total, kAeadTagSize, &total)) {
            return Result<DecodedFrame>::Failure(CodecError::Overflow);
        }
        if (frame.Length < total) {
            return Result<DecodedFrame>::Failure(CodecError::NeedMoreData);
        }
        const usize payloadLength =
            static_cast<usize>(parsed.Value.PayloadLength);
        if (plaintextOut.Data == nullptr && payloadLength != 0) {
            return Result<DecodedFrame>::Failure(CodecError::InvalidArgument);
        }
        if (plaintextOut.Length < payloadLength) {
            return Result<DecodedFrame>::Failure(CodecError::BufferFull);
        }
        u8 nonce[kNonceSize];
        MakeNonce(parsed.Value.Sequence, nonce);
        const u8* ciphertext = frame.Data + kPacketHeaderSize;
        const u8* tag = ciphertext + payloadLength;
        const bool ok = ftl::sf::ChaCha20Poly1305::OpenWithKey(
            RxKey_, kKeySize, nonce, frame.Data, kPacketHeaderSize,
            ciphertext, payloadLength, tag, plaintextOut.Data);
        ftl::sf::detail::CryptoSecureZero(nonce, sizeof(nonce));
        if (!ok) {
            return Result<DecodedFrame>::Failure(CodecError::AuthFailed);
        }
        DecodedFrame decoded;
        decoded.Header = parsed.Value;
        decoded.Payload = ftl::sf::net::ByteSpan(plaintextOut.Data, payloadLength);
        decoded.WireSize = total;
        return Result<DecodedFrame>::Success(decoded);
    }

private:
    u8 TxKey_[kKeySize];
    u8 RxKey_[kKeySize];
    bool Ready_;
};

struct PlainCodec {
    static constexpr bool kEncrypted = false;
    static constexpr usize kOverhead = kPacketHeaderSize;

    static CodecError EncodeFrame(const PacketHeader& header,
                                  ftl::sf::net::ByteSpan payload,
                                  ftl::sf::net::MutableByteSpan output,
                                  usize* written = nullptr) noexcept {
        if (written != nullptr) {
            *written = 0;
        }
        if (header.Magic != kWireMagic || header.Version != kWireVersion ||
            header.TypeId == 0 || header.Sequence == 0) {
            return CodecError::InvalidArgument;
        }
        if (header.PayloadLength != payload.Length) {
            return CodecError::InvalidArgument;
        }
        if (payload.Length != 0 && payload.Data == nullptr) {
            return CodecError::InvalidArgument;
        }
        usize total = 0;
        if (!AddSize(kPacketHeaderSize, payload.Length, &total)) {
            return CodecError::Overflow;
        }
        if (output.Data == nullptr) {
            return CodecError::InvalidArgument;
        }
        if (output.Length < total) {
            return CodecError::BufferFull;
        }
        const CodecError headerError = EncodeHeader(
            header, ftl::sf::net::MutableByteSpan(output.Data, kPacketHeaderSize));
        if (headerError != CodecError::None) {
            return headerError;
        }
        if (payload.Length != 0) {
            ftl::mem::Move(output.Data + kPacketHeaderSize, payload.Data,
                           payload.Length);
        }
        if (written != nullptr) {
            *written = total;
        }
        return CodecError::None;
    }

    static Result<DecodedFrame> DecodeFrame(
        ftl::sf::net::ByteSpan input,
        const PacketGuard& guard = PacketGuard{}) noexcept {
        const Result<PacketHeader> parsed = DecodeHeader(input, guard);
        if (!parsed.Ok()) {
            return Result<DecodedFrame>::Failure(parsed.Error);
        }
        usize total = 0;
        if (!AddSize(kPacketHeaderSize,
                     static_cast<usize>(parsed.Value.PayloadLength), &total)) {
            return Result<DecodedFrame>::Failure(CodecError::Overflow);
        }
        if (input.Length < total) {
            return Result<DecodedFrame>::Failure(CodecError::NeedMoreData);
        }
        DecodedFrame decoded;
        decoded.Header = parsed.Value;
        decoded.Payload = ftl::sf::net::ByteSpan(
            input.Data + kPacketHeaderSize,
            static_cast<usize>(parsed.Value.PayloadLength));
        decoded.WireSize = total;
        return Result<DecodedFrame>::Success(decoded);
    }
};

// C++20 packet contract: static constexpr u16 kTypeId plus Encode/Decode
// methods over ftl::sf::net byte codecs. No virtual dispatch or RTTI.
template <typename T>
concept Packet =
    requires {
        requires ftl::SameAs<ftl::RemoveCvT<decltype(T::kTypeId)>, ftl::sf::u16>;
        requires ftl::DefaultInitializable<T>;
        requires ftl::IsMoveAssignableV<T>;
    } &&
    requires(const T& packet, ftl::sf::net::ByteWriter& writer) {
        { packet.Encode(writer) } noexcept -> ftl::SameAs<bool>;
    } &&
    requires(T& packet, ftl::sf::net::ByteReader& reader) {
        { packet.Decode(reader) } noexcept -> ftl::SameAs<bool>;
    };

struct WirePipeline {
    PacketGuard Guard{};
    EncryptedCodec Cipher{};
    SequenceCounter Tx{};
    ReplayWindow Rx{};
    bool Encrypted = false;
    bool Ready = false;

    WirePipeline() noexcept = default;
    ~WirePipeline() noexcept { Clear(); }

    WirePipeline(const WirePipeline&) = delete;
    WirePipeline& operator=(const WirePipeline&) = delete;

    WirePipeline(WirePipeline&& other) noexcept
        : Guard(other.Guard), Cipher(ftl::Move(other.Cipher)),
          Tx(other.Tx), Rx(other.Rx), Encrypted(other.Encrypted),
          Ready(other.Ready) {
        other.Clear();
    }

    WirePipeline& operator=(WirePipeline&& other) noexcept {
        if (this != &other) {
            Clear();
            Guard = other.Guard;
            Cipher = ftl::Move(other.Cipher);
            Tx = other.Tx;
            Rx = other.Rx;
            Encrypted = other.Encrypted;
            Ready = other.Ready;
            other.Clear();
        }
        return *this;
    }

    void Clear() noexcept {
        Cipher.Clear();
        Tx.Reset();
        Rx.Reset();
        Guard = PacketGuard{};
        Encrypted = false;
        Ready = false;
    }

    CodecError InitPlain(const PacketGuard& guard = PacketGuard{}) noexcept {
        Clear();
        Guard = guard;
        Ready = true;
        return CodecError::None;
    }

    CodecError InitEncrypted(const u8 key[kKeySize],
                             Role role,
                             const PacketGuard& guard = PacketGuard{}) noexcept {
        if (key == nullptr) {
            return CodecError::InvalidArgument;
        }
        Clear();
        const CodecError error = Cipher.Init(key, role);
        if (error != CodecError::None) {
            return error;
        }
        Guard = guard;
        Encrypted = true;
        Ready = true;
        return CodecError::None;
    }

    [[nodiscard]] usize Overhead() const noexcept {
        return Encrypted ? EncryptedCodec::kOverhead : PlainCodec::kOverhead;
    }

    [[nodiscard]] bool IsReady() const noexcept { return Ready; }

    CodecError PrepareHeader(ftl::sf::net::ByteSpan headerBytes,
                             PacketHeader* outHeader,
                             usize* outWireSize) const noexcept {
        if (!Ready) {
            return CodecError::NotInitialized;
        }
        if (outHeader == nullptr || outWireSize == nullptr) {
            return CodecError::InvalidArgument;
        }
        usize consumed = 0;
        const Result<PacketHeader> parsed = DecodeHeader(
            ftl::sf::net::ByteSpan(headerBytes.Data, headerBytes.Length), Guard,
            &consumed);
        if (!parsed.Ok()) {
            return parsed.Error;
        }
        usize total = 0;
        if (!AddSize(kPacketHeaderSize,
                     static_cast<usize>(parsed.Value.PayloadLength), &total)) {
            return CodecError::Overflow;
        }
        if (Encrypted && !AddSize(total, kAeadTagSize, &total)) {
            return CodecError::Overflow;
        }
        *outHeader = parsed.Value;
        *outWireSize = total;
        return CodecError::None;
    }

    CodecError EncodeFrame(ftl::sf::net::Buffer& storage, u16 typeId,
                           ftl::sf::net::ByteSpan payload) noexcept {
        if (!Ready) {
            return CodecError::NotInitialized;
        }
        if (typeId == 0 || !Guard.AllowsType(typeId)) {
            return CodecError::BadType;
        }
        if (payload.Length > static_cast<usize>(Guard.MaxPayload)) {
            return CodecError::MessageTooLarge;
        }
        if (payload.Length != 0 && payload.Data == nullptr) {
            return CodecError::InvalidArgument;
        }
        usize total = 0;
        if (!AddSize(kPacketHeaderSize, payload.Length, &total)) {
            return CodecError::Overflow;
        }
        if (Encrypted && !AddSize(total, kAeadTagSize, &total)) {
            return CodecError::Overflow;
        }
        if (storage.Data() == nullptr || total > storage.Capacity()) {
            return CodecError::BufferFull;
        }
        if (payload.Length != 0) {
            ftl::mem::Move(storage.Data() + kPacketHeaderSize, payload.Data,
                           payload.Length);
        }
        u64 sequence = 0;
        const CodecError sequenceError = Tx.Take(&sequence);
        if (sequenceError != CodecError::None) {
            return sequenceError;
        }
        PacketHeader header{};
        header.Magic = kWireMagic;
        header.Version = kWireVersion;
        header.TypeId = typeId;
        header.PayloadLength = static_cast<u32>(payload.Length);
        header.Sequence = sequence;
        const CodecError error =
            FinishEncode(storage, header, payload.Length, total);
        if (error != CodecError::None) {
            return error;
        }
        if (!storage.Commit(total)) {
            return CodecError::BufferFull;
        }
        return CodecError::None;
    }

    template <Packet P>
    CodecError EncodePacket(ftl::sf::net::Buffer& storage,
                            const P& packet) noexcept {
        static_assert(P::kTypeId != 0, "Packet::kTypeId must be non-zero");
        if (!Ready) {
            return CodecError::NotInitialized;
        }
        if (!Guard.AllowsType(P::kTypeId)) {
            return CodecError::BadType;
        }
        if (storage.Data() == nullptr ||
            storage.Capacity() < Overhead()) {
            return CodecError::BufferFull;
        }
        const usize available = storage.Capacity() - Overhead();
        usize limit = available;
        const bool guardLimited =
            static_cast<usize>(Guard.MaxPayload) < available;
        if (guardLimited) {
            limit = static_cast<usize>(Guard.MaxPayload);
        }
        ftl::sf::net::ByteWriter writer(
            ftl::sf::net::MutableByteSpan(storage.Data() + kPacketHeaderSize, limit),
            ftl::sf::net::Endian::Big);
        if (!packet.Encode(writer)) {
            if (writer.LastError() == ftl::sf::net::NetError::BufferFull) {
                return guardLimited ? CodecError::MessageTooLarge
                                    : CodecError::BufferFull;
            }
            return CodecError::EncodeFailed;
        }
        const usize payloadLength = writer.Written();
        if (payloadLength > static_cast<usize>(Guard.MaxPayload)) {
            return CodecError::MessageTooLarge;
        }
        usize total = 0;
        if (!AddSize(kPacketHeaderSize, payloadLength, &total)) {
            return CodecError::Overflow;
        }
        if (Encrypted && !AddSize(total, kAeadTagSize, &total)) {
            return CodecError::Overflow;
        }
        if (total > storage.Capacity()) {
            return CodecError::BufferFull;
        }
        u64 sequence = 0;
        const CodecError sequenceError = Tx.Take(&sequence);
        if (sequenceError != CodecError::None) {
            return sequenceError;
        }
        PacketHeader header{};
        header.Magic = kWireMagic;
        header.Version = kWireVersion;
        header.TypeId = P::kTypeId;
        header.PayloadLength = static_cast<u32>(payloadLength);
        header.Sequence = sequence;
        const CodecError error =
            FinishEncode(storage, header, payloadLength, total);
        if (error != CodecError::None) {
            return error;
        }
        if (!storage.Commit(total)) {
            return CodecError::BufferFull;
        }
        return CodecError::None;
    }

    CodecError DecodeFrame(ftl::sf::net::MutableByteSpan frame,
                           DecodedFrame* out) noexcept {
        if (!Ready) {
            return CodecError::NotInitialized;
        }
        if (out == nullptr) {
            return CodecError::InvalidArgument;
        }
        *out = DecodedFrame{};
        PacketHeader header{};
        usize wireSize = 0;
        const CodecError headerError = PrepareHeader(
            ftl::sf::net::ByteSpan(frame.Data, frame.Length), &header, &wireSize);
        if (headerError != CodecError::None) {
            return headerError;
        }
        if (frame.Length < wireSize) {
            return CodecError::NeedMoreData;
        }
        if (!Rx.CanAccept(header.Sequence)) {
            return CodecError::Replay;
        }
        if (Encrypted) {
            const CodecError authError = Cipher.OpenInPlaceParsed(
                header, ftl::sf::net::MutableByteSpan(frame.Data, wireSize));
            if (authError != CodecError::None) {
                return authError;
            }
        }
        if (!Rx.Mark(header.Sequence)) {
            return CodecError::Replay;
        }
        out->Header = header;
        out->Payload = ftl::sf::net::ByteSpan(
            frame.Data + kPacketHeaderSize,
            static_cast<usize>(header.PayloadLength));
        out->WireSize = wireSize;
        return CodecError::None;
    }

private:
    CodecError FinishEncode(ftl::sf::net::Buffer& storage,
                            const PacketHeader& header,
                            usize payloadLength, usize total) noexcept {
        if (Encrypted) {
            usize written = 0;
            return Cipher.Seal(
                header,
                ftl::sf::net::ByteSpan(storage.Data() + kPacketHeaderSize,
                                  payloadLength),
                ftl::sf::net::MutableByteSpan(storage.Data(), total), &written);
        }
        return EncodeHeader(
            header,
            ftl::sf::net::MutableByteSpan(storage.Data(), kPacketHeaderSize));
    }
};

template <Packet P>
Result<ftl::sf::net::Buffer> EncodePacket(WirePipeline& wire,
                                     ftl::sf::net::BufferPool& pool,
                                     const P& packet) noexcept {
    ftl::sf::net::Buffer buffer = pool.Acquire();
    if (buffer.Capacity() == 0) {
        return Result<ftl::sf::net::Buffer>::Failure(CodecError::PoolExhausted);
    }
    const CodecError error = wire.EncodePacket(buffer, packet);
    if (error != CodecError::None) {
        return Result<ftl::sf::net::Buffer>::Failure(error);
    }
    return Result<ftl::sf::net::Buffer>::Success(ftl::Move(buffer));
}

template <Packet P>
Result<PacketHeader> DecodePacket(WirePipeline& wire,
                                  ftl::sf::net::MutableByteSpan frame,
                                  P* out) noexcept {
    if (out == nullptr) {
        return Result<PacketHeader>::Failure(CodecError::InvalidArgument);
    }
    DecodedFrame decoded{};
    const CodecError error = wire.DecodeFrame(frame, &decoded);
    if (error != CodecError::None) {
        return Result<PacketHeader>::Failure(error);
    }
    if (decoded.Header.TypeId != P::kTypeId) {
        return Result<PacketHeader>::Failure(CodecError::BadType);
    }
    ftl::sf::net::ByteReader reader(decoded.Payload, ftl::sf::net::Endian::Big);
    P value{};
    if (!value.Decode(reader)) {
        return Result<PacketHeader>::Failure(CodecError::DecodeFailed);
    }
    if (!reader.Empty()) {
        return Result<PacketHeader>::Failure(CodecError::BadFrame);
    }
    *out = static_cast<P&&>(value);
    return Result<PacketHeader>::Success(decoded.Header);
}

struct ReceivedFrame {
    ftl::sf::net::Buffer Storage{};
    PacketHeader Header{};
    ftl::sf::net::ByteSpan Payload{};
    usize WireSize = 0;

    ReceivedFrame() noexcept = default;
    ReceivedFrame(const ReceivedFrame&) = delete;
    ReceivedFrame& operator=(const ReceivedFrame&) = delete;
    ReceivedFrame(ReceivedFrame&&) noexcept = default;
    ReceivedFrame& operator=(ReceivedFrame&&) noexcept = default;
};

inline ftl::sf::net::NetError SocketErrorToNetError(
    ftl::sf::net::SocketError error) noexcept {
    switch (error) {
        case ftl::sf::net::SocketError::None: return ftl::sf::net::NetError::None;
        case ftl::sf::net::SocketError::WouldBlock:
            return ftl::sf::net::NetError::WouldBlock;
        case ftl::sf::net::SocketError::Timeout: return ftl::sf::net::NetError::Timeout;
        case ftl::sf::net::SocketError::MessageTooLarge:
            return ftl::sf::net::NetError::MessageTooLarge;
        case ftl::sf::net::SocketError::InvalidArgument:
            return ftl::sf::net::NetError::InvalidArgument;
        case ftl::sf::net::SocketError::Closed:
        case ftl::sf::net::SocketError::ConnectionRefused:
        case ftl::sf::net::SocketError::ConnectionReset:
        case ftl::sf::net::SocketError::AddressInUse:
        case ftl::sf::net::SocketError::AddressNotAvailable:
        case ftl::sf::net::SocketError::NotConnected:
        case ftl::sf::net::SocketError::AlreadyConnected:
        case ftl::sf::net::SocketError::InProgress:
        case ftl::sf::net::SocketError::PermissionDenied:
        case ftl::sf::net::SocketError::NetworkUnreachable:
        case ftl::sf::net::SocketError::HostUnreachable:
        case ftl::sf::net::SocketError::BrokenPipe:
        case ftl::sf::net::SocketError::NotSupported:
        case ftl::sf::net::SocketError::System:
            return ftl::sf::net::NetError::Closed;
    }
    return ftl::sf::net::NetError::Closed;
}

inline ftl::sf::net::IoResult StreamReadThunk(
    void* context, ftl::sf::net::MutableByteSpan output) noexcept {
    if (context == nullptr || output.Data == nullptr || output.Length == 0) {
        return ftl::sf::net::IoResult{ftl::sf::net::NetError::InvalidArgument, 0};
    }
    ftl::sf::net::TcpStream* stream = static_cast<ftl::sf::net::TcpStream*>(context);
    const ftl::sf::net::SocketIoResult result =
        stream->RecvSome(output.Data, output.Length);
    if (result.Ok()) {
        return ftl::sf::net::IoResult{ftl::sf::net::NetError::None, result.Bytes};
    }
    return ftl::sf::net::IoResult{SocketErrorToNetError(result.Error), result.Bytes};
}

inline ftl::sf::net::IoResult StreamWriteThunk(
    void* context, ftl::sf::net::ByteSpan input) noexcept {
    if (context == nullptr) {
        return ftl::sf::net::IoResult{ftl::sf::net::NetError::InvalidArgument, 0};
    }
    if (input.Length != 0 && input.Data == nullptr) {
        return ftl::sf::net::IoResult{ftl::sf::net::NetError::InvalidArgument, 0};
    }
    ftl::sf::net::TcpStream* stream = static_cast<ftl::sf::net::TcpStream*>(context);
    const ftl::sf::net::SocketResult result =
        stream->SendAll(input.Data, input.Length);
    if (result.Ok()) {
        return ftl::sf::net::IoResult{ftl::sf::net::NetError::None, result.Bytes};
    }
    return ftl::sf::net::IoResult{SocketErrorToNetError(result.Error), result.Bytes};
}

// The pool, transport context and (for BindStream) TcpStream are non-owning
// and must outlive the Connection and any ReceivedFrame from it.
// Send returns WouldBlock with a retained pending frame; call Flush to finish.
struct Connection {
    ftl::sf::net::BufferPool* Pool = nullptr;
    WirePipeline Wire{};
    ftl::sf::net::TransportOps Transport{};
    bool TransportBound = false;

    ftl::sf::net::Buffer TxStorage{};
    usize TxOffset = 0;
    bool TxActive = false;

    u8 RxHeaderBuf[kPacketHeaderSize] = {};
    usize RxHeaderLen = 0;
    bool RxHeaderReady = false;
    PacketHeader RxHeader{};
    usize RxWireSize = 0;
    ftl::sf::net::Buffer RxStorage{};
    usize RxOffset = 0;
    bool RxActive = false;

    Connection() noexcept = default;
    ~Connection() noexcept { Reset(); }

    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;

    Connection(Connection&& other) noexcept
        : Pool(other.Pool), Wire(ftl::Move(other.Wire)),
          Transport(other.Transport), TransportBound(other.TransportBound),
          TxStorage(ftl::Move(other.TxStorage)), TxOffset(other.TxOffset),
          TxActive(other.TxActive), RxHeaderBuf{},
          RxHeaderLen(other.RxHeaderLen),
          RxHeaderReady(other.RxHeaderReady), RxHeader(other.RxHeader),
          RxWireSize(other.RxWireSize),
          RxStorage(ftl::Move(other.RxStorage)), RxOffset(other.RxOffset),
          RxActive(other.RxActive) {
        for (usize i = 0; i < kPacketHeaderSize; ++i) {
            RxHeaderBuf[i] = other.RxHeaderBuf[i];
        }
        other.Reset();
    }

    Connection& operator=(Connection&& other) noexcept {
        if (this != &other) {
            Reset();
            Pool = other.Pool;
            Wire = ftl::Move(other.Wire);
            Transport = other.Transport;
            TransportBound = other.TransportBound;
            TxStorage = ftl::Move(other.TxStorage);
            TxOffset = other.TxOffset;
            TxActive = other.TxActive;
            for (usize i = 0; i < kPacketHeaderSize; ++i) {
                RxHeaderBuf[i] = other.RxHeaderBuf[i];
            }
            RxHeaderLen = other.RxHeaderLen;
            RxHeaderReady = other.RxHeaderReady;
            RxHeader = other.RxHeader;
            RxWireSize = other.RxWireSize;
            RxStorage = ftl::Move(other.RxStorage);
            RxOffset = other.RxOffset;
            RxActive = other.RxActive;
            other.Reset();
        }
        return *this;
    }

    void Reset() noexcept {
        TxStorage = ftl::sf::net::Buffer{};
        RxStorage = ftl::sf::net::Buffer{};
        TxOffset = 0;
        TxActive = false;
        for (usize i = 0; i < kPacketHeaderSize; ++i) {
            RxHeaderBuf[i] = 0;
        }
        RxHeaderLen = 0;
        RxHeaderReady = false;
        RxHeader = PacketHeader{};
        RxWireSize = 0;
        RxOffset = 0;
        RxActive = false;
        Wire.Clear();
        Transport = ftl::sf::net::TransportOps{};
        TransportBound = false;
        Pool = nullptr;
    }

    Status BindPool(ftl::sf::net::BufferPool& pool) noexcept {
        Pool = &pool;
        return Status::Success();
    }

    Status BindTransport(const ftl::sf::net::TransportOps& ops) noexcept {
        if (!ops.Valid()) {
            return Status::Failure(CodecError::InvalidArgument);
        }
        Transport = ops;
        TransportBound = true;
        return Status::Success();
    }

    Status BindStream(ftl::sf::net::TcpStream& stream) noexcept {
        Transport.Context = &stream;
        Transport.Read = &StreamReadThunk;
        Transport.Write = &StreamWriteThunk;
        Transport.Close = nullptr;
        TransportBound = true;
        return Status::Success();
    }

    void UnbindTransport() noexcept {
        Transport = ftl::sf::net::TransportOps{};
        TransportBound = false;
    }

    Status InitPlain(ftl::sf::net::BufferPool& pool,
                     const PacketGuard& guard = PacketGuard{}) noexcept {
        Reset();
        Pool = &pool;
        const CodecError error = Wire.InitPlain(guard);
        if (error != CodecError::None) {
            Pool = nullptr;
            return Status::Failure(error);
        }
        return Status::Success();
    }

    Status InitEncrypted(ftl::sf::net::BufferPool& pool,
                         const u8 key[kKeySize], Role role,
                         const PacketGuard& guard = PacketGuard{}) noexcept {
        if (key == nullptr) {
            return Status::Failure(CodecError::InvalidArgument);
        }
        Reset();
        Pool = &pool;
        const CodecError error = Wire.InitEncrypted(key, role, guard);
        if (error != CodecError::None) {
            Pool = nullptr;
            return Status::Failure(error);
        }
        return Status::Success();
    }
};

inline void ClearTxState(Connection& conn) noexcept {
    conn.TxStorage = ftl::sf::net::Buffer{};
    conn.TxOffset = 0;
    conn.TxActive = false;
}

inline void ResetRxFields(Connection& conn) noexcept {
    for (usize i = 0; i < kPacketHeaderSize; ++i) {
        conn.RxHeaderBuf[i] = 0;
    }
    conn.RxHeaderLen = 0;
    conn.RxHeaderReady = false;
    conn.RxHeader = PacketHeader{};
    conn.RxWireSize = 0;
    conn.RxOffset = 0;
    conn.RxActive = false;
}

inline void ClearRxState(Connection& conn) noexcept {
    conn.RxStorage = ftl::sf::net::Buffer{};
    ResetRxFields(conn);
}

inline Status Flush(Connection& conn) noexcept {
    if (!conn.TxActive) {
        return Status::Success();
    }
    if (!conn.TransportBound || conn.Transport.Write == nullptr) {
        return Status::Failure(CodecError::NotConnected);
    }
    if (conn.TxStorage.Data() == nullptr ||
        conn.TxOffset > conn.TxStorage.Size()) {
        ClearTxState(conn);
        return Status::Failure(CodecError::InvalidArgument);
    }
    while (conn.TxOffset < conn.TxStorage.Size()) {
        const ftl::sf::net::ByteSpan remaining(
            conn.TxStorage.Data() + conn.TxOffset,
            conn.TxStorage.Size() - conn.TxOffset);
        const ftl::sf::net::IoResult io =
            conn.Transport.Write(conn.Transport.Context, remaining);
        if (io.Bytes > remaining.Length) {
            ClearTxState(conn);
            return Status::Failure(CodecError::TransportError);
        }
        if (io.Bytes > 0) {
            conn.TxOffset += io.Bytes;
        }
        if (io.Error != ftl::sf::net::NetError::None) {
            const CodecError mapped = FromNetError(io.Error);
            if (mapped == CodecError::WouldBlock ||
                mapped == CodecError::NeedMoreData) {
                return Status::Failure(mapped);
            }
            ClearTxState(conn);
            return Status::Failure(mapped);
        }
        if (io.Bytes == 0) {
            ClearTxState(conn);
            return Status::Failure(CodecError::Closed);
        }
    }
    ClearTxState(conn);
    return Status::Success();
}

template <Packet P>
Status Send(Connection& conn, const P& packet) noexcept {
    static_assert(P::kTypeId != 0, "Packet::kTypeId must be non-zero");
    if (conn.Pool == nullptr || !conn.Wire.IsReady()) {
        return Status::Failure(CodecError::NotInitialized);
    }
    if (!conn.TransportBound) {
        return Status::Failure(CodecError::NotConnected);
    }
    if (conn.TxActive) {
        return Status::Failure(CodecError::WouldBlock);
    }
    ftl::sf::net::Buffer buffer = conn.Pool->Acquire();
    if (buffer.Capacity() == 0) {
        return Status::Failure(CodecError::PoolExhausted);
    }
    const CodecError error = conn.Wire.EncodePacket(buffer, packet);
    if (error != CodecError::None) {
        return Status::Failure(error);
    }
    conn.TxStorage = ftl::Move(buffer);
    conn.TxOffset = 0;
    conn.TxActive = true;
    return Flush(conn);
}

inline Status Send(Connection& conn, u16 typeId,
                   ftl::sf::net::ByteSpan payload) noexcept {
    if (conn.Pool == nullptr || !conn.Wire.IsReady()) {
        return Status::Failure(CodecError::NotInitialized);
    }
    if (!conn.TransportBound) {
        return Status::Failure(CodecError::NotConnected);
    }
    if (conn.TxActive) {
        return Status::Failure(CodecError::WouldBlock);
    }
    ftl::sf::net::Buffer buffer = conn.Pool->Acquire();
    if (buffer.Capacity() == 0) {
        return Status::Failure(CodecError::PoolExhausted);
    }
    const CodecError error = conn.Wire.EncodeFrame(buffer, typeId, payload);
    if (error != CodecError::None) {
        return Status::Failure(error);
    }
    conn.TxStorage = ftl::Move(buffer);
    conn.TxOffset = 0;
    conn.TxActive = true;
    return Flush(conn);
}

struct ReadStep {
    CodecError Error;
    usize Bytes;
};

inline ReadStep ReadChunk(Connection& conn, u8* dst, usize length) noexcept {
    if (conn.Transport.Read == nullptr) {
        return ReadStep{CodecError::TransportError, 0};
    }
    const ftl::sf::net::IoResult io = conn.Transport.Read(
        conn.Transport.Context, ftl::sf::net::MutableByteSpan(dst, length));
    if (io.Bytes > length) {
        return ReadStep{CodecError::TransportError, 0};
    }
    if (io.Error != ftl::sf::net::NetError::None) {
        return ReadStep{FromNetError(io.Error), io.Bytes};
    }
    if (io.Bytes == 0) {
        return ReadStep{CodecError::Closed, 0};
    }
    return ReadStep{CodecError::None, io.Bytes};
}

inline Status Recv(Connection& conn, ReceivedFrame* out) noexcept {
    if (out == nullptr) {
        return Status::Failure(CodecError::InvalidArgument);
    }
    *out = ReceivedFrame{};
    if (conn.Pool == nullptr || !conn.Wire.IsReady()) {
        return Status::Failure(CodecError::NotInitialized);
    }
    if (!conn.TransportBound) {
        return Status::Failure(CodecError::NotConnected);
    }
    while (!conn.RxHeaderReady &&
           conn.RxHeaderLen < kPacketHeaderSize) {
        const usize need = kPacketHeaderSize - conn.RxHeaderLen;
        const ReadStep step =
            ReadChunk(conn, conn.RxHeaderBuf + conn.RxHeaderLen, need);
        conn.RxHeaderLen += step.Bytes;
        if (step.Error != CodecError::None) {
            if (step.Error == CodecError::WouldBlock ||
                step.Error == CodecError::NeedMoreData) {
                return Status::Failure(step.Error);
            }
            ClearRxState(conn);
            return Status::Failure(step.Error);
        }
    }
    if (!conn.RxHeaderReady) {
        usize wireSize = 0;
        const CodecError headerError = conn.Wire.PrepareHeader(
            ftl::sf::net::ByteSpan(conn.RxHeaderBuf, kPacketHeaderSize),
            &conn.RxHeader, &wireSize);
        if (headerError != CodecError::None) {
            ClearRxState(conn);
            return Status::Failure(headerError);
        }
        if (wireSize > conn.Pool->BlockSize()) {
            ClearRxState(conn);
            return Status::Failure(CodecError::MessageTooLarge);
        }
        conn.RxWireSize = wireSize;
        conn.RxHeaderReady = true;
    }
    if (!conn.RxActive) {
        ftl::sf::net::Buffer buffer = conn.Pool->Acquire();
        if (buffer.Capacity() == 0) {
            return Status::Failure(CodecError::PoolExhausted);
        }
        if (conn.RxWireSize > buffer.Capacity()) {
            return Status::Failure(CodecError::MessageTooLarge);
        }
        ftl::mem::Copy(buffer.Data(), conn.RxHeaderBuf, kPacketHeaderSize);
        conn.RxStorage = ftl::Move(buffer);
        conn.RxOffset = kPacketHeaderSize;
        conn.RxActive = true;
    }
    while (conn.RxOffset < conn.RxWireSize) {
        const usize remaining = conn.RxWireSize - conn.RxOffset;
        const ReadStep step = ReadChunk(
            conn, conn.RxStorage.Data() + conn.RxOffset, remaining);
        conn.RxOffset += step.Bytes;
        if (step.Error != CodecError::None) {
            if (step.Error == CodecError::WouldBlock ||
                step.Error == CodecError::NeedMoreData) {
                return Status::Failure(step.Error);
            }
            ClearRxState(conn);
            return Status::Failure(step.Error);
        }
    }
    if (!conn.RxStorage.Commit(conn.RxWireSize)) {
        ClearRxState(conn);
        return Status::Failure(CodecError::BufferFull);
    }
    DecodedFrame decoded{};
    const CodecError decodeError = conn.Wire.DecodeFrame(
        ftl::sf::net::MutableByteSpan(conn.RxStorage.Data(), conn.RxWireSize),
        &decoded);
    if (decodeError != CodecError::None) {
        ClearRxState(conn);
        return Status::Failure(decodeError);
    }
    out->Storage = ftl::Move(conn.RxStorage);
    out->Header = decoded.Header;
    out->Payload = ftl::sf::net::ByteSpan(
        out->Storage.Data() + kPacketHeaderSize,
        static_cast<usize>(decoded.Header.PayloadLength));
    out->WireSize = decoded.WireSize;
    ResetRxFields(conn);
    return Status::Success();
}

inline Status Recv(Connection& conn, ReceivedFrame& out) noexcept {
    return Recv(conn, &out);
}

inline Result<ReceivedFrame> RecvFrame(Connection& conn) noexcept {
    ReceivedFrame frame;
    const Status status = Recv(conn, &frame);
    if (!status.Ok()) {
        return Result<ReceivedFrame>::Failure(status.Error);
    }
    return Result<ReceivedFrame>::Success(ftl::Move(frame));
}

template <Packet P>
Result<PacketHeader> Recv(Connection& conn, P* out) noexcept {
    if (out == nullptr) {
        return Result<PacketHeader>::Failure(CodecError::InvalidArgument);
    }
    ReceivedFrame frame;
    const Status status = Recv(conn, &frame);
    if (!status.Ok()) {
        return Result<PacketHeader>::Failure(status.Error);
    }
    if (frame.Header.TypeId != P::kTypeId) {
        return Result<PacketHeader>::Failure(CodecError::BadType);
    }
    ftl::sf::net::ByteReader reader(frame.Payload, ftl::sf::net::Endian::Big);
    P value{};
    if (!value.Decode(reader)) {
        return Result<PacketHeader>::Failure(CodecError::DecodeFailed);
    }
    if (!reader.Empty()) {
        return Result<PacketHeader>::Failure(CodecError::BadFrame);
    }
    *out = static_cast<P&&>(value);
    return Result<PacketHeader>::Success(frame.Header);
}

template <Packet P>
Result<PacketHeader> Recv(Connection& conn, P& out) noexcept {
    return Recv<P>(conn, &out);
}

} // namespace nw
} // namespace ftl
