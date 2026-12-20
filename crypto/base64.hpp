#pragma once

// Strict Base64 (RFC 4648), Base64URL and hex codecs.
// Строгие Base64, Base64URL и hex без исключений.
//
// Encoders write raw bytes and report the length; they do not append NUL.
// Decoders reject whitespace, non-alphabet symbols, bad padding and
// non-canonical trailing bits. Base64UrlEncode omits padding; Base64UrlDecode
// accepts canonical padded or unpadded input.

#include "crypto_detail.hpp"

namespace ftl::sf {

namespace detail {

inline constexpr char kBase64Std[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
inline constexpr char kBase64Url[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

inline int Base64Symbol(char c, bool urlSafe) noexcept {
    if (c >= 'A' && c <= 'Z') {
        return static_cast<int>(c - 'A');
    }
    if (c >= 'a' && c <= 'z') {
        return static_cast<int>(c - 'a') + 26;
    }
    if (c >= '0' && c <= '9') {
        return static_cast<int>(c - '0') + 52;
    }
    if (urlSafe) {
        if (c == '-') {
            return 62;
        }
        if (c == '_') {
            return 63;
        }
    } else {
        if (c == '+') {
            return 62;
        }
        if (c == '/') {
            return 63;
        }
    }
    return -1;
}

inline int HexNibble(char c) noexcept {
    if (c >= '0' && c <= '9') {
        return static_cast<int>(c - '0');
    }
    if (c >= 'a' && c <= 'f') {
        return static_cast<int>(c - 'a') + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return static_cast<int>(c - 'A') + 10;
    }
    return -1;
}

} // namespace detail

inline bool Base64Encode(const void* data, usize dataLen, char* out,
                         usize outCap, usize* outLen, bool urlSafe = false,
                         bool padded = true) noexcept {
    if (outLen != nullptr) {
        *outLen = 0;
    }
    if (data == nullptr && dataLen != 0) {
        return false;
    }
    usize fullGroups = dataLen / 3;
    usize rem = dataLen % 3;
    usize remChars = 0;
    if (rem == 1) {
        remChars = padded ? 4 : 2;
    } else if (rem == 2) {
        remChars = padded ? 4 : 3;
    }
    const usize kMax = static_cast<usize>(-1);
    if (fullGroups > (kMax - remChars) / 4) {
        return false;
    }
    usize encodedLen = fullGroups * 4 + remChars;
    if (outCap < encodedLen) {
        return false;
    }
    if (encodedLen != 0 && out == nullptr) {
        return false;
    }
    const char* alphabet = urlSafe ? detail::kBase64Url : detail::kBase64Std;
    const u8* input = static_cast<const u8*>(data);
    usize inPos = 0;
    usize outPos = 0;
    while (dataLen - inPos >= 3) {
        u32 v = static_cast<u32>(
            (static_cast<u32>(input[inPos]) << 16) |
            (static_cast<u32>(input[inPos + 1]) << 8) |
            static_cast<u32>(input[inPos + 2]));
        out[outPos] = alphabet[static_cast<usize>((v >> 18) & 0x3Fu)];
        out[outPos + 1] = alphabet[static_cast<usize>((v >> 12) & 0x3Fu)];
        out[outPos + 2] = alphabet[static_cast<usize>((v >> 6) & 0x3Fu)];
        out[outPos + 3] = alphabet[static_cast<usize>(v & 0x3Fu)];
        inPos += 3;
        outPos += 4;
    }
    usize left = dataLen - inPos;
    if (left == 1) {
        u32 v = static_cast<u32>(static_cast<u32>(input[inPos]) << 16);
        out[outPos] = alphabet[static_cast<usize>((v >> 18) & 0x3Fu)];
        out[outPos + 1] = alphabet[static_cast<usize>((v >> 12) & 0x3Fu)];
        outPos += 2;
        if (padded) {
            out[outPos++] = '=';
            out[outPos++] = '=';
        }
    } else if (left == 2) {
        u32 v = static_cast<u32>(
            (static_cast<u32>(input[inPos]) << 16) |
            (static_cast<u32>(input[inPos + 1]) << 8));
        out[outPos] = alphabet[static_cast<usize>((v >> 18) & 0x3Fu)];
        out[outPos + 1] = alphabet[static_cast<usize>((v >> 12) & 0x3Fu)];
        out[outPos + 2] = alphabet[static_cast<usize>((v >> 6) & 0x3Fu)];
        outPos += 3;
        if (padded) {
            out[outPos++] = '=';
        }
    }
    if (outLen != nullptr) {
        *outLen = outPos;
    }
    return true;
}

inline bool Base64UrlEncode(const void* data, usize dataLen, char* out,
                            usize outCap, usize* outLen) noexcept {
    return Base64Encode(data, dataLen, out, outCap, outLen, true, false);
}

inline bool Base64DecodeEx(const char* in, usize inLen, u8* out, usize outCap,
                           usize* outLen, bool urlSafe,
                           bool allowUnpadded) noexcept {
    if (outLen != nullptr) {
        *outLen = 0;
    }
    if (in == nullptr && inLen != 0) {
        return false;
    }
    if (inLen == 0) {
        return true;
    }
    if (in == nullptr) {
        return false;
    }
    usize padCount = 0;
    while (padCount < inLen && in[inLen - 1 - padCount] == '=') {
        ++padCount;
    }
    if (padCount > 2) {
        return false;
    }
    usize dataChars = inLen - padCount;
    if (padCount > 0) {
        if (inLen % 4 != 0) {
            return false;
        }
        if ((dataChars % 4) + padCount != 4) {
            return false;
        }
    } else {
        usize rem = dataChars % 4;
        if (rem == 1) {
            return false;
        }
        if (!allowUnpadded && rem != 0) {
            return false;
        }
    }
    for (usize i = 0; i < dataChars; ++i) {
        if (detail::Base64Symbol(in[i], urlSafe) < 0) {
            return false;
        }
    }
    usize rem = dataChars % 4;
    if (rem == 2) {
        int c1 = detail::Base64Symbol(in[dataChars - 1], urlSafe);
        if ((c1 & 0x0F) != 0) {
            return false;
        }
    } else if (rem == 3) {
        int c2 = detail::Base64Symbol(in[dataChars - 1], urlSafe);
        if ((c2 & 0x03) != 0) {
            return false;
        }
    }
    usize groups = dataChars / 4;
    usize extraBytes = 0;
    if (rem == 2) {
        extraBytes = 1;
    } else if (rem == 3) {
        extraBytes = 2;
    }
    const usize kMax = static_cast<usize>(-1);
    if (groups > (kMax - extraBytes) / 3) {
        return false;
    }
    usize needed = groups * 3 + extraBytes;
    if (outCap < needed) {
        return false;
    }
    if (needed != 0 && out == nullptr) {
        return false;
    }
    usize inPos = 0;
    usize outPos = 0;
    while (dataChars - inPos >= 4) {
        u32 c0 = static_cast<u32>(detail::Base64Symbol(in[inPos], urlSafe));
        u32 c1 = static_cast<u32>(detail::Base64Symbol(in[inPos + 1], urlSafe));
        u32 c2 = static_cast<u32>(detail::Base64Symbol(in[inPos + 2], urlSafe));
        u32 c3 = static_cast<u32>(detail::Base64Symbol(in[inPos + 3], urlSafe));
        u32 v = static_cast<u32>((c0 << 18) | (c1 << 12) | (c2 << 6) | c3);
        out[outPos] = static_cast<u8>(v >> 16);
        out[outPos + 1] = static_cast<u8>(v >> 8);
        out[outPos + 2] = static_cast<u8>(v);
        inPos += 4;
        outPos += 3;
    }
    if (rem == 2) {
        u32 c0 = static_cast<u32>(detail::Base64Symbol(in[inPos], urlSafe));
        u32 c1 = static_cast<u32>(detail::Base64Symbol(in[inPos + 1], urlSafe));
        u32 v = static_cast<u32>((c0 << 18) | (c1 << 12));
        out[outPos] = static_cast<u8>(v >> 16);
        ++outPos;
    } else if (rem == 3) {
        u32 c0 = static_cast<u32>(detail::Base64Symbol(in[inPos], urlSafe));
        u32 c1 = static_cast<u32>(detail::Base64Symbol(in[inPos + 1], urlSafe));
        u32 c2 = static_cast<u32>(detail::Base64Symbol(in[inPos + 2], urlSafe));
        u32 v = static_cast<u32>((c0 << 18) | (c1 << 12) | (c2 << 6));
        out[outPos] = static_cast<u8>(v >> 16);
        out[outPos + 1] = static_cast<u8>(v >> 8);
        outPos += 2;
    }
    if (outLen != nullptr) {
        *outLen = outPos;
    }
    return true;
}

inline bool Base64Decode(const char* in, usize inLen, u8* out, usize outCap,
                         usize* outLen) noexcept {
    return Base64DecodeEx(in, inLen, out, outCap, outLen, false, false);
}

inline bool Base64UrlDecode(const char* in, usize inLen, u8* out, usize outCap,
                            usize* outLen) noexcept {
    return Base64DecodeEx(in, inLen, out, outCap, outLen, true, true);
}

inline bool HexEncode(const void* data, usize dataLen, char* out, usize outCap,
                      usize* outLen, bool uppercase = false) noexcept {
    if (outLen != nullptr) {
        *outLen = 0;
    }
    if (data == nullptr && dataLen != 0) {
        return false;
    }
    const usize kMax = static_cast<usize>(-1);
    if (dataLen > kMax / 2) {
        return false;
    }
    usize needed = dataLen * 2;
    if (outCap < needed) {
        return false;
    }
    if (needed != 0 && out == nullptr) {
        return false;
    }
    static constexpr char kLower[] = "0123456789abcdef";
    static constexpr char kUpper[] = "0123456789ABCDEF";
    const char* digits = uppercase ? kUpper : kLower;
    const u8* input = static_cast<const u8*>(data);
    for (usize i = 0; i < dataLen; ++i) {
        out[i * 2] = digits[static_cast<usize>(input[i] >> 4)];
        out[i * 2 + 1] = digits[static_cast<usize>(input[i] & 0x0Fu)];
    }
    if (outLen != nullptr) {
        *outLen = needed;
    }
    return true;
}

inline bool HexDecode(const char* in, usize inLen, u8* out, usize outCap,
                      usize* outLen) noexcept {
    if (outLen != nullptr) {
        *outLen = 0;
    }
    if (in == nullptr && inLen != 0) {
        return false;
    }
    if (inLen % 2 != 0) {
        return false;
    }
    usize needed = inLen / 2;
    if (outCap < needed) {
        return false;
    }
    if (needed != 0 && out == nullptr) {
        return false;
    }
    for (usize i = 0; i < inLen; ++i) {
        if (detail::HexNibble(in[i]) < 0) {
            return false;
        }
    }
    for (usize i = 0; i < needed; ++i) {
        int high = detail::HexNibble(in[i * 2]);
        int low = detail::HexNibble(in[i * 2 + 1]);
        out[i] = static_cast<u8>((high << 4) | low);
    }
    if (outLen != nullptr) {
        *outLen = needed;
    }
    return true;
}

} // namespace ftl::sf
