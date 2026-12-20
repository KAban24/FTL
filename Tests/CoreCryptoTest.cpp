#include "core/crypto.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace ftl::crypto;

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

usize StrLen(const char* text) {
    usize length = 0;
    while (text[length] != '\0') {
        ++length;
    }
    return length;
}

void CheckHex(const u8* bytes, usize length, const char* expected) {
    CHECK(StrLen(expected) == length * 2u);
    for (usize i = 0; i < length; ++i) {
        const char* pair = expected + i * 2u;
        u8 value = 0;
        if (HexDecode(pair, 2, &value, 1, nullptr)) {
            CHECK(bytes[i] == value);
        }
    }
}

void TestDigests() {
    static_assert(ftl::crypto::Sha256::kDigestSize == 32);
    static_assert(ftl::crypto::Sha512::kDigestSize == 64);
    static_assert(ftl::crypto::ChaCha20Poly1305::kTagSize == 16);
    static_assert(ftl::crypto::Aes256Gcm::kKeySize == 32);

    u8 digest[64] = {};
    CHECK(Sha256Digest("abc", 3, digest));
    CheckHex(digest, 32,
             "ba7816bf8f01cfea414140de5dae2223"
             "b00361a396177a9cb410ff61f20015ad");

    Sha256 streaming;
    CHECK(streaming.Update("a", 1));
    CHECK(streaming.Update("bc", 2));
    u8 streamDigest[32] = {};
    CHECK(streaming.Final(streamDigest));
    CHECK(ConstantTimeEqual(digest, streamDigest, 32));

    char hex[65] = {};
    CHECK(Sha256DigestHex("abc", 3, hex, sizeof(hex)));
    CHECK(std::strcmp(hex, "ba7816bf8f01cfea414140de5dae2223"
                           "b00361a396177a9cb410ff61f20015ad") == 0);

    CHECK(Sha512Digest("abc", 3, digest));
    CheckHex(digest, 64,
             "ddaf35a193617abacc417349ae204131"
             "12e6fa4e89a97ea20a9eeee64b55d39a"
             "2192992a274fc1a836ba3c23a3feebbd"
             "454d4423643ce80e2a9ac94fa54ca49f");

    CHECK(Sha3_256Digest("abc", 3, digest));
    CheckHex(digest, 32,
             "3a985da74fe225b2045c172d6bd390bd"
             "855f086e3e9d525b46bfe24511431532");

    CHECK(Blake3Hash("abc", 3, digest));
    CheckHex(digest, 32,
             "6437b3ac38465133ffb63b75273a8db5"
             "48c558465d79db03fd359c6cd5bd9d85");

    u8 mac[32] = {};
    const u8 key20[20] = {
        0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b,
        0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b, 0x0b};
    CHECK(HmacSha256Digest(key20, sizeof(key20), "Hi There", 8, mac));
    CheckHex(mac, 32,
             "b0344c61d8db38535ca8afceaf0bf12b"
             "881dc200c9833da726e9376c2e32cff7");

    const u8 siphashKey[16] = {1, 2, 3, 4, 5, 6, 7, 8,
                               9, 10, 11, 12, 13, 14, 15, 16};
    u8 tag[8] = {};
    CHECK(SipHash24Mac(siphashKey, sizeof(siphashKey), "message", 7, tag));
    CHECK(SipHash24Verify(siphashKey, sizeof(siphashKey), "message", 7, tag));
    tag[0] = static_cast<u8>(tag[0] ^ 1u);
    CHECK(!SipHash24Verify(siphashKey, sizeof(siphashKey), "message", 7, tag));

    CHECK(ConstantTimeEqual("abc", "abc", 3));
    CHECK(!ConstantTimeEqual("abc", "abd", 3));
    CHECK(ConstantTimeEqual(nullptr, nullptr, 0));
    CHECK(!ConstantTimeEqual(nullptr, "a", 1));
    CHECK(ConstantTimeIsZero("\0\0\0", 3));
    CHECK(!ConstantTimeIsZero("\0\1\0", 3));

    u8 secret[16];
    for (u8& byte : secret) {
        byte = 0x5Au;
    }
    detail::CryptoSecureZero(secret, sizeof(secret));
    CHECK(ConstantTimeIsZero(secret, sizeof(secret)));
}

void TestAead() {
    const u8 key[32] = {
        0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
        0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f,
        0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17,
        0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f};
    const u8 nonce[12] = {0x40, 0x41, 0x42, 0x43, 0x44, 0x45,
                          0x46, 0x47, 0x48, 0x49, 0x4a, 0x4b};
    const u8 aad[4] = {0x50, 0x51, 0x52, 0x53};
    const char* message = "release core aead payload";
    const usize messageLen = StrLen(message);
    u8 ciphertext[64] = {};
    u8 tag[16] = {};
    u8 plaintext[64] = {};

    CHECK(ChaCha20Poly1305Seal(key, sizeof(key), nonce, aad, sizeof(aad),
                               reinterpret_cast<const u8*>(message), messageLen,
                               ciphertext, tag));
    CHECK(!ConstantTimeEqual(ciphertext, message,
                             messageLen < sizeof(ciphertext)
                                 ? messageLen
                                 : sizeof(ciphertext)));
    CHECK(ChaCha20Poly1305Open(key, sizeof(key), nonce, aad, sizeof(aad),
                               ciphertext, messageLen, tag, plaintext));
    CHECK(std::memcmp(plaintext, message, messageLen) == 0);

    tag[0] = static_cast<u8>(tag[0] ^ 0x80u);
    CHECK(!ChaCha20Poly1305Open(key, sizeof(key), nonce, aad, sizeof(aad),
                                ciphertext, messageLen, tag, plaintext));

    const u8 xnonce[24] = {
        0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
        0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f,
        0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17};
    CHECK(XChaCha20Poly1305Seal(key, sizeof(key), xnonce, aad, sizeof(aad),
                                reinterpret_cast<const u8*>(message), messageLen,
                                ciphertext, tag));
    CHECK(XChaCha20Poly1305Open(key, sizeof(key), xnonce, aad, sizeof(aad),
                                ciphertext, messageLen, tag, plaintext));
    CHECK(std::memcmp(plaintext, message, messageLen) == 0);

    Aes256Gcm aes;
    CHECK(aes.Init(key, sizeof(key)));
    CHECK(aes.Seal(nonce, sizeof(nonce), aad, sizeof(aad),
                   reinterpret_cast<const u8*>(message), messageLen, ciphertext,
                   tag));
    CHECK(aes.Open(nonce, sizeof(nonce), aad, sizeof(aad), ciphertext,
                   messageLen, tag, plaintext));
    CHECK(std::memcmp(plaintext, message, messageLen) == 0);
}

void TestRandomAndEncodings() {
    u8 first[32] = {};
    u8 second[32] = {};
    CHECK(SecureRandomFill(first, sizeof(first)));
    CHECK(SecureRandom::Fill(second, sizeof(second)));
    CHECK(!ConstantTimeEqual(first, second, sizeof(first)));
    CHECK(!ConstantTimeIsZero(first, sizeof(first)));

    u8 randomBytes[4] = {0xfb, 0xff, 0x01, 0x02};
    char encoded[16] = {};
    usize encodedLen = 0;
    CHECK(Base64Encode("abc", 3, encoded, sizeof(encoded), &encodedLen));
    CHECK(encodedLen == 4);
    CHECK(std::memcmp(encoded, "YWJj", 4) == 0);
    u8 decoded[16] = {};
    usize decodedLen = 0;
    CHECK(Base64Decode(encoded, encodedLen, decoded, sizeof(decoded),
                       &decodedLen));
    CHECK(decodedLen == 3 && std::memcmp(decoded, "abc", 3) == 0);
    CHECK(Base64UrlEncode(randomBytes, sizeof(randomBytes), encoded,
                          sizeof(encoded), &encodedLen));
    CHECK(Base64UrlDecode(encoded, encodedLen, decoded, sizeof(decoded),
                          &decodedLen));
    CHECK(decodedLen == sizeof(randomBytes) &&
          std::memcmp(decoded, randomBytes, sizeof(randomBytes)) == 0);

    char hex[16] = {};
    usize hexLen = 0;
    CHECK(HexEncode("Hello", 5, hex, sizeof(hex), &hexLen));
    CHECK(hexLen == 10 && std::memcmp(hex, "48656c6c6f", 10) == 0);
    CHECK(HexDecode(hex, hexLen, decoded, sizeof(decoded), &decodedLen));
    CHECK(decodedLen == 5 && std::memcmp(decoded, "Hello", 5) == 0);
}

void TestArgon2() {
    alignas(64) static u8 workspaceBytes[200000];
    const char* password = "password";
    const char* salt = "somesalt";
    Argon2Params params;
    params.type = Argon2Type::ID;
    params.password = reinterpret_cast<const u8*>(password);
    params.passwordLen = StrLen(password);
    params.salt = reinterpret_cast<const u8*>(salt);
    params.saltLen = StrLen(salt);
    params.timeCost = 2;
    params.memoryKiB = 64;
    params.lanes = 1;
    params.tagLength = 32;
    Argon2Workspace workspace{workspaceBytes, sizeof(workspaceBytes)};
    u8 tag[32] = {};
    CHECK(Argon2Hash(params, tag, workspace));
    CheckHex(tag, 32,
             "16a1a498734609dd01456da406de9f3d"
             "9da93e6c86c300a12fc1465214ce4922");
    CHECK(Argon2Verify(params, tag, workspace));
    tag[0] = static_cast<u8>(tag[0] ^ 1u);
    CHECK(!Argon2Verify(params, tag, workspace));
}

} // namespace

int main() {
    TestDigests();
    TestAead();
    TestRandomAndEncodings();
    TestArgon2();
    std::printf("[ OK ] core crypto checks=%d\n", gChecks);
    return 0;
}
