#pragma once

// Outgoing packet builder and frame encoding helper for ftl::net.
// Payload bytes are owned by an allocator-backed Buffer; encode and send
// operate without allocating.

#include "network.hpp"
#include "../traits.hpp"
#include "../cstr.hpp"

namespace ftl::net {

class PacketBuilder {
public:
    explicit PacketBuilder(usize reserveBytes = 128) noexcept
        : Payload_(), Type_(0), Flags_(0),
          MaxPayload_(detail::kDefaultMaxPayload), Endian_(Endian::Big),
          Ok_(true), Error_(NetError::None) {
        if (reserveBytes != 0 && !Payload_.Reserve(reserveBytes)) {
            Fail(NetError::OutOfMemory);
        }
    }

    ~PacketBuilder() noexcept = default;
    PacketBuilder(const PacketBuilder&) = delete;
    PacketBuilder& operator=(const PacketBuilder&) = delete;
    PacketBuilder(PacketBuilder&&) noexcept = default;
    PacketBuilder& operator=(PacketBuilder&&) noexcept = default;

    PacketBuilder& type(ftl::Uint16 value) noexcept {
        Type_ = value;
        return *this;
    }
    PacketBuilder& flags(ftl::Uint8 value) noexcept {
        Flags_ = value;
        return *this;
    }
    PacketBuilder& maxPayload(ftl::Uint32 value) noexcept {
        MaxPayload_ = value;
        return *this;
    }
    PacketBuilder& endian(Endian value) noexcept {
        Endian_ = value;
        return *this;
    }

    // Clears payload and error state; frame metadata and endianness are kept.
    PacketBuilder& clear() noexcept {
        Payload_.Clear();
        Ok_ = true;
        Error_ = NetError::None;
        return *this;
    }

    PacketBuilder& reset(ftl::Uint16 typeValue = 0, ftl::Uint8 flagsValue = 0) noexcept {
        Payload_.Clear();
        Type_ = typeValue;
        Flags_ = flagsValue;
        MaxPayload_ = detail::kDefaultMaxPayload;
        Endian_ = Endian::Big;
        Ok_ = true;
        Error_ = NetError::None;
        return *this;
    }

    PacketBuilder& reserve(usize capacity) noexcept {
        if (!Ok_) {
            return *this;
        }
        if (!Payload_.Reserve(capacity)) {
            Fail(NetError::OutOfMemory);
        }
        return *this;
    }

    PacketBuilder& payload(ByteSpan span) noexcept {
        return bytes(span.Data, span.Length);
    }

    PacketBuilder& bytes(const void* data, usize count) noexcept {
        if (!Ok_ || count == 0) {
            return *this;
        }
        if (data == nullptr) {
            Fail(NetError::InvalidArgument);
            return *this;
        }
        const usize limit = static_cast<usize>(MaxPayload_);
        if (count > limit || Payload_.Size() > limit - count) {
            Fail(NetError::MessageTooLarge);
            return *this;
        }
        if (!Payload_.Append(data, count)) {
            Fail(NetError::OutOfMemory);
        }
        return *this;
    }

    PacketBuilder& cstr(const char* value) noexcept {
        return text(value);
    }

    PacketBuilder& text(const char* value) noexcept {
        if (!Ok_) {
            return *this;
        }
        if (value == nullptr) {
            Fail(NetError::InvalidArgument);
            return *this;
        }
        return bytes(value, ftl::cstr::Len(value));
    }

    PacketBuilder& u8(ftl::Uint8 value) noexcept {
        return bytes(&value, 1);
    }

    PacketBuilder& u16(ftl::Uint16 value) noexcept {
        ftl::Uint8 encoded[2];
        detail::StoreU16(encoded, value, Endian_ == Endian::Big);
        return bytes(encoded, 2);
    }

    PacketBuilder& u32(ftl::Uint32 value) noexcept {
        ftl::Uint8 encoded[4];
        detail::StoreU32(encoded, value, Endian_ == Endian::Big);
        return bytes(encoded, 4);
    }

    PacketBuilder& u64(ftl::Uint64 value) noexcept {
        ftl::Uint8 encoded[8];
        detail::StoreU64(encoded, value, Endian_ == Endian::Big);
        return bytes(encoded, 8);
    }

    PacketBuilder& i16(ftl::Int16 value) noexcept {
        return u16(static_cast<ftl::Uint16>(value));
    }

    PacketBuilder& i32(ftl::Int32 value) noexcept {
        return u32(static_cast<ftl::Uint32>(value));
    }

    PacketBuilder& i64(ftl::Int64 value) noexcept {
        return u64(static_cast<ftl::Uint64>(value));
    }

    PacketBuilder& varU64(ftl::Uint64 value) noexcept {
        if (!Ok_) {
            return *this;
        }
        ftl::Uint8 encoded[10];
        usize count = 0;
        do {
            ftl::Uint8 byte = static_cast<ftl::Uint8>(value & 0x7Fu);
            value >>= 7;
            if (value != 0) {
                byte = static_cast<ftl::Uint8>(byte | 0x80u);
            }
            encoded[count++] = byte;
        } while (value != 0);
        return bytes(encoded, count);
    }

    PacketBuilder& lengthPrefixed(
        ByteSpan span,
        usize maxLength = detail::kDefaultMaxPayload) noexcept {
        if (!Ok_) {
            return *this;
        }
        if (span.Length != 0 && span.Data == nullptr) {
            Fail(NetError::InvalidArgument);
            return *this;
        }
        if (span.Length > maxLength ||
            span.Length > static_cast<usize>(0xFFFFFFFFu)) {
            Fail(NetError::MessageTooLarge);
            return *this;
        }
        const usize limit = static_cast<usize>(MaxPayload_);
        if (limit < 4u || span.Length > limit - 4u ||
            Payload_.Size() > limit - 4u - span.Length) {
            Fail(NetError::MessageTooLarge);
            return *this;
        }
        const usize total = span.Length + 4u;
        const ftl::Uint8* source = span.Data;
        usize sourceOffset = 0;
        bool aliased = false;
        if (span.Length != 0 && Payload_.Data() != nullptr) {
            const uptr sourceAddress = reinterpret_cast<uptr>(span.Data);
            const uptr baseAddress =
                reinterpret_cast<uptr>(Payload_.Data());
            if (sourceAddress >= baseAddress &&
                sourceAddress - baseAddress < Payload_.Capacity()) {
                sourceOffset = static_cast<usize>(sourceAddress - baseAddress);
                if (sourceOffset > Payload_.Size() ||
                    span.Length > Payload_.Size() - sourceOffset) {
                    Fail(NetError::InvalidArgument);
                    return *this;
                }
                aliased = true;
            }
        }
        if (!Payload_.Reserve(Payload_.Size() + total)) {
            Fail(NetError::OutOfMemory);
            return *this;
        }
        ftl::Uint8 lengthBytes[4];
        detail::StoreU32(lengthBytes, static_cast<ftl::Uint32>(span.Length),
                         Endian_ == Endian::Big);
        if (!Payload_.Append(lengthBytes, 4)) {
            Fail(NetError::OutOfMemory);
            return *this;
        }
        if (span.Length != 0) {
            const ftl::Uint8* sourceData =
                aliased ? Payload_.Data() + sourceOffset : source;
            if (!Payload_.Append(sourceData, span.Length)) {
                Fail(NetError::OutOfMemory);
                return *this;
            }
        }
        return *this;
    }

    template <typename T>
    PacketBuilder& add(T value) noexcept {
        static_assert(ftl::IsIntegralV<T>,
                      "PacketBuilder::add supports integral types");
        if constexpr (ftl::IsIntegralV<T>) {
            if constexpr (sizeof(T) == 1) {
                return u8(static_cast<ftl::Uint8>(value));
            } else if constexpr (sizeof(T) == 2) {
                return u16(static_cast<ftl::Uint16>(value));
            } else if constexpr (sizeof(T) == 4) {
                return u32(static_cast<ftl::Uint32>(value));
            } else if constexpr (sizeof(T) == 8) {
                return u64(static_cast<ftl::Uint64>(value));
            }
        }
        return *this;
    }

    [[nodiscard]] ftl::Uint16 type() const noexcept { return Type_; }
    [[nodiscard]] ftl::Uint8 flags() const noexcept { return Flags_; }
    [[nodiscard]] ftl::Uint32 maxPayload() const noexcept { return MaxPayload_; }
    [[nodiscard]] Endian endian() const noexcept { return Endian_; }
    [[nodiscard]] ByteSpan data() const noexcept { return Payload_.View(); }
    [[nodiscard]] usize size() const noexcept { return Payload_.Size(); }
    [[nodiscard]] bool empty() const noexcept { return Payload_.Empty(); }
    [[nodiscard]] bool ok() const noexcept { return Ok_; }
    [[nodiscard]] NetError error() const noexcept { return Error_; }

    [[nodiscard]] usize encodedSize() const noexcept {
        if (!Ok_) {
            return 0;
        }
        const usize payloadSize = Payload_.Size();
        if (payloadSize > static_cast<usize>(MaxPayload_) ||
            payloadSize > 0xFFFFFFFFu ||
            payloadSize > static_cast<usize>(-1) - detail::kFrameHeaderSize) {
            return 0;
        }
        return detail::kFrameHeaderSize + payloadSize;
    }

    NetError encode(MutableByteSpan output, usize* written) const noexcept {
        if (written == nullptr) {
            return NetError::InvalidArgument;
        }
        *written = 0;
        if (!Ok_) {
            return Error_ != NetError::None ? Error_ : NetError::InvalidArgument;
        }
        return EncodeFrame(Type_, Flags_, data(), output, written, MaxPayload_);
    }

    bool send(Connection& conn) const noexcept {
        if (!Ok_ || Payload_.Size() > static_cast<usize>(MaxPayload_)) {
            return false;
        }
        return conn.sendFrame(Type_, Flags_, data());
    }

    bool sendRaw(Connection& conn) const noexcept {
        if (!Ok_) {
            return false;
        }
        return conn.send(data());
    }

private:
    void Fail(NetError error) noexcept {
        if (Ok_) {
            Ok_ = false;
            Error_ = error;
        }
    }

    Buffer Payload_;
    ftl::Uint16 Type_;
    ftl::Uint8 Flags_;
    ftl::Uint32 MaxPayload_;
    Endian Endian_;
    bool Ok_;
    NetError Error_;
};

} // namespace ftl::net
