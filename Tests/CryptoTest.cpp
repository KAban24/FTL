#include "crypto/crypto.hpp"

#include <cstdio>
#include <cstdlib>

using namespace ftl::sf;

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

usize StrLen(const char* s) {
    usize n = 0;
    while (s[n] != '\0') {
        ++n;
    }
    return n;
}

bool StrEq(const char* a, const char* b) {
    usize i = 0;
    while (a[i] != '\0' && b[i] != '\0') {
        if (a[i] != b[i]) {
            return false;
        }
        ++i;
    }
    return a[i] == b[i];
}

bool BytesEqual(const u8* a, const u8* b, usize len) {
    for (usize i = 0; i < len; ++i) {
        if (a[i] != b[i]) {
            return false;
        }
    }
    return true;
}

bool AllBytesEqual(const u8* a, u8 value, usize len) {
    for (usize i = 0; i < len; ++i) {
        if (a[i] != value) {
            return false;
        }
    }
    return true;
}

bool IsConstantBytes(const u8* a, usize len) {
    if (len == 0) {
        return true;
    }
    for (usize i = 1; i < len; ++i) {
        if (a[i] != a[0]) {
            return false;
        }
    }
    return true;
}

void FillTestData(u8* data, usize len, u32 seed) {
    u32 state = seed != 0 ? seed : 1u;
    for (usize i = 0; i < len; ++i) {
        state = static_cast<u32>(state * 1664525u + 1013904223u);
        data[i] = static_cast<u8>(state >> 24);
    }
}

usize HexToBytes(const char* hex, u8* out, usize cap) {
    usize len = 0;
    CHECK(HexDecode(hex, StrLen(hex), out, cap, &len));
    return len;
}

void CheckBytesHex(const u8* actual, usize actualLen, const char* expectedHex) {
    u8 expected[512];
    usize expectedLen = HexToBytes(expectedHex, expected, sizeof(expected));
    CHECK(expectedLen == actualLen);
    CHECK(BytesEqual(actual, expected, actualLen));
}

void TestConstantTime() {
    u8 a[4] = {1, 2, 3, 4};
    u8 b[4] = {1, 2, 3, 4};
    u8 c[4] = {1, 2, 3, 5};
    u8 d[4] = {0, 0, 0, 0};
    CHECK(ConstantTimeEqual(a, b, 4));
    CHECK(!ConstantTimeEqual(a, c, 4));
    CHECK(ConstantTimeEqual(a, c, 3));
    CHECK(ConstantTimeEqual(nullptr, nullptr, 0));
    CHECK(!ConstantTimeEqual(nullptr, b, 4));
    CHECK(!ConstantTimeEqual(a, nullptr, 1));
    CHECK(ConstantTimeIsZero(d, 4));
    CHECK(!ConstantTimeIsZero(a, 4));
    CHECK(ConstantTimeIsZero(nullptr, 0));
    CHECK(!ConstantTimeIsZero(nullptr, 1));
}

void TestSha256() {
    u8 digest[32];
    CHECK(Sha256::kDigestSize == 32);
    CHECK(Sha256::kBlockSize == 64);
    CHECK(Sha256Digest(nullptr, 0, digest));
    CheckBytesHex(digest, 32,
                  "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(Sha256Digest("abc", 3, digest));
    CheckBytesHex(digest, 32,
                  "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    const char* twoBlock =
        "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    CHECK(Sha256Digest(twoBlock, StrLen(twoBlock), digest));
    CheckBytesHex(digest, 32,
                  "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");

    Sha256 million;
    u8 thousand[1000];
    for (usize i = 0; i < sizeof(thousand); ++i) {
        thousand[i] = static_cast<u8>('a');
    }
    for (int i = 0; i < 1000; ++i) {
        CHECK(million.Update(thousand, sizeof(thousand)));
    }
    CHECK(million.Final(digest));
    CheckBytesHex(digest, 32,
                  "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");

    char hex[65];
    CHECK(Sha256DigestHex("abc", 3, hex, sizeof(hex)));
    CHECK(StrEq(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    CHECK(!Sha256DigestHex("abc", 3, hex, 64));
    CHECK(Sha256ToHex(digest, 32, hex, sizeof(hex)));
    CHECK(StrLen(hex) == 64);

    u8 data[300];
    FillTestData(data, sizeof(data), 7u);
    const usize lengths[] = {0, 1, 55, 56, 57, 63, 64, 65, 119, 120, 128, 129, 255, 300};
    for (usize li = 0; li < sizeof(lengths) / sizeof(lengths[0]); ++li) {
        usize len = lengths[li];
        u8 oneShot[32];
        CHECK(Sha256Digest(data, len, oneShot));
        for (usize chunk = 1; chunk <= 19; chunk += 3) {
            Sha256 h;
            usize offset = 0;
            while (offset < len) {
                usize remaining = len - offset;
                usize take = remaining < chunk ? remaining : chunk;
                CHECK(h.Update(data + offset, take));
                offset += take;
            }
            u8 streamed[32];
            CHECK(h.Final(streamed));
            CHECK(BytesEqual(oneShot, streamed, 32));
            // Final is idempotent and returns the cached digest.
            u8 again[32];
            CHECK(h.Final(again));
            CHECK(BytesEqual(oneShot, again, 32));
            CHECK(!h.Update(data, 1));
            h.Reset();
            CHECK(h.Update(data, len));
            CHECK(h.Final(again));
            CHECK(BytesEqual(oneShot, again, 32));
        }
    }

    Sha256 nullCheck;
    CHECK(nullCheck.Update(nullptr, 0));
    CHECK(!nullCheck.Update(nullptr, 1));
    CHECK(!Sha256Digest("abc", 3, nullptr));
    CHECK(!Sha256Digest(nullptr, 3, digest));
    CHECK(!nullCheck.Final(nullptr));
}

void TestSha512And384() {
    u8 digest[64];
    CHECK(Sha512::kDigestSize == 64);
    CHECK(Sha512::kBlockSize == 128);
    CHECK(Sha384::kDigestSize == 48);
    CHECK(Sha512Digest(nullptr, 0, digest));
    CheckBytesHex(digest, 64,
                  "cf83e1357eefb8bdf1542850d66d8007d620e4050b5715dc83f4a921d36ce9ce"
                  "47d0d13c5d85f2b0ff8318d2877eec2f63b931bd47417a81a538327af927da3e");
    CHECK(Sha512Digest("abc", 3, digest));
    CheckBytesHex(digest, 64,
                  "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a"
                  "2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f");
    const char* twoBlock =
        "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmno"
        "ijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu";
    usize twoBlockLen = StrLen(twoBlock);
    CHECK(Sha512Digest(twoBlock, twoBlockLen, digest));
    CheckBytesHex(digest, 64,
                  "8e959b75dae313da8cf4f72814fc143f8f7779c6eb9f7fa17299aeadb6889018"
                  "501d289e4900f7e4331b99dec4b5433ac7d329eeb6dd26545e96e55b874be909");

    Sha512 million;
    u8 thousand[1000];
    for (usize i = 0; i < sizeof(thousand); ++i) {
        thousand[i] = static_cast<u8>('a');
    }
    for (int i = 0; i < 1000; ++i) {
        CHECK(million.Update(thousand, sizeof(thousand)));
    }
    CHECK(million.Final(digest));
    CheckBytesHex(digest, 64,
                  "e718483d0ce769644e2e42c7bc15b4638e1f98b13b2044285632a803afa973eb"
                  "de0ff244877ea60a4cb0432ce577c31beb009c5c2c49aa2e4eadb217ad8cc09b");

    CHECK(Sha384Digest(nullptr, 0, digest));
    CheckBytesHex(digest, 48,
                  "38b060a751ac96384cd9327eb1b1e36a21fdb71114be0743"
                  "4c0cc7bf63f6e1da274edebfe76f65fbd51ad2f14898b95b");
    CHECK(Sha384Digest("abc", 3, digest));
    CheckBytesHex(digest, 48,
                  "cb00753f45a35e8bb5a03d699ac65007272c32ab0eded1631a8b605a43ff5bed"
                  "8086072ba1e7cc2358baeca134c825a7");
    CHECK(Sha384Digest(twoBlock, twoBlockLen, digest));
    CheckBytesHex(digest, 48,
                  "09330c33f71147e83d192fc782cd1b4753111b173b3b05d22fa08086e3b0f712"
                  "fcc7c71a557e2db966c3e9fa91746039");

    u8 data[300];
    FillTestData(data, sizeof(data), 11u);
    const usize lengths[] = {0, 1, 111, 112, 113, 127, 128, 129, 239, 240, 255, 300};
    for (usize li = 0; li < sizeof(lengths) / sizeof(lengths[0]); ++li) {
        usize len = lengths[li];
        u8 oneShot512[64];
        u8 oneShot384[48];
        CHECK(Sha512Digest(data, len, oneShot512));
        CHECK(Sha384Digest(data, len, oneShot384));
        for (usize chunk = 1; chunk <= 23; chunk += 5) {
            Sha512 h512;
            Sha384 h384;
            usize offset = 0;
            while (offset < len) {
                usize remaining = len - offset;
                usize take = remaining < chunk ? remaining : chunk;
                CHECK(h512.Update(data + offset, take));
                CHECK(h384.Update(data + offset, take));
                offset += take;
            }
            u8 got512[64];
            u8 got384[48];
            CHECK(h512.Final(got512));
            CHECK(h384.Final(got384));
            CHECK(BytesEqual(oneShot512, got512, 64));
            CHECK(BytesEqual(oneShot384, got384, 48));
            CHECK(h512.Final(got512));
            CHECK(h384.Final(got384));
            CHECK(BytesEqual(oneShot512, got512, 64));
            CHECK(BytesEqual(oneShot384, got384, 48));
            CHECK(!h512.Update(data, 1));
            CHECK(!h384.Update(data, 1));
            h512.Reset();
            h384.Reset();
            CHECK(h512.Update(data, len));
            CHECK(h384.Update(data, len));
            CHECK(h512.Final(got512));
            CHECK(h384.Final(got384));
            CHECK(BytesEqual(oneShot512, got512, 64));
            CHECK(BytesEqual(oneShot384, got384, 48));
        }
    }

    Sha512 h512;
    CHECK(h512.Update(nullptr, 0));
    CHECK(!h512.Update(nullptr, 1));
    CHECK(!h512.Final(nullptr));
    Sha384 h384;
    CHECK(h384.Update(nullptr, 0));
    CHECK(!h384.Update(nullptr, 1));
    CHECK(!h384.Final(nullptr));
    CHECK(!Sha512Digest(nullptr, 1, digest));
    CHECK(!Sha384Digest(nullptr, 1, digest));
    CHECK(!Sha512Digest(nullptr, 0, nullptr));
    CHECK(!Sha384Digest(nullptr, 0, nullptr));
}

void CheckHmacSha256Vector(const u8* key, usize keyLen, const u8* data,
                           usize dataLen, const char* expectedHex) {
    u8 mac[32];
    CHECK(HmacSha256Digest(key, keyLen, data, dataLen, mac));
    CheckBytesHex(mac, 32, expectedHex);
    CHECK(HmacSha256::Compute(key, keyLen, data, dataLen, mac));
    CheckBytesHex(mac, 32, expectedHex);

    HmacSha256 streamed;
    CHECK(streamed.Init(key, keyLen));
    usize offset = 0;
    usize chunk = 1;
    while (offset < dataLen) {
        usize remaining = dataLen - offset;
        usize take = remaining < chunk ? remaining : chunk;
        CHECK(streamed.Update(data + offset, take));
        offset += take;
        chunk = chunk % 7 + 1;
    }
    u8 streamedMac[32];
    CHECK(streamed.Final(streamedMac));
    CHECK(BytesEqual(mac, streamedMac, 32));
    CHECK(!streamed.Update(data, 0));
    CHECK(!streamed.Final(streamedMac));
    streamed.Reset();
    CHECK(streamed.Update(data, dataLen));
    CHECK(streamed.Final(streamedMac));
    CHECK(BytesEqual(mac, streamedMac, 32));
}

void TestHmacSha256() {
    u8 key1[20];
    for (usize i = 0; i < sizeof(key1); ++i) {
        key1[i] = 0x0bu;
    }
    const char* data1 = "Hi There";
    CheckHmacSha256Vector(key1, sizeof(key1),
                          reinterpret_cast<const u8*>(data1), StrLen(data1),
                          "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7");

    const char* key2 = "Jefe";
    const char* data2 = "what do ya want for nothing?";
    CheckHmacSha256Vector(reinterpret_cast<const u8*>(key2), StrLen(key2),
                          reinterpret_cast<const u8*>(data2), StrLen(data2),
                          "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");

    u8 key3[20];
    for (usize i = 0; i < sizeof(key3); ++i) {
        key3[i] = 0xaau;
    }
    u8 data3[50];
    for (usize i = 0; i < sizeof(data3); ++i) {
        data3[i] = 0xddu;
    }
    CheckHmacSha256Vector(key3, sizeof(key3), data3, sizeof(data3),
                          "773ea91e36800e46854db8ebd09181a72959098b3ef8c122d9635514ced565fe");

    u8 key4[25];
    for (usize i = 0; i < sizeof(key4); ++i) {
        key4[i] = static_cast<u8>(i + 1);
    }
    u8 data4[50];
    for (usize i = 0; i < sizeof(data4); ++i) {
        data4[i] = 0xcdu;
    }
    CheckHmacSha256Vector(key4, sizeof(key4), data4, sizeof(data4),
                          "82558a389a443c0ea4cc819899f2083a85f0faa3e578f8077a2e3ff46729665b");

    u8 key67[131];
    for (usize i = 0; i < sizeof(key67); ++i) {
        key67[i] = 0xaau;
    }
    const char* data6 = "Test Using Larger Than Block-Size Key - Hash Key First";
    CheckHmacSha256Vector(
        key67, sizeof(key67), reinterpret_cast<const u8*>(data6), StrLen(data6),
        "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54");
    const char* data7 =
        "This is a test using a larger than block-size key and a larger than "
        "block-size data. The key needs to be hashed before being used by the "
        "HMAC algorithm.";
    CheckHmacSha256Vector(
        key67, sizeof(key67), reinterpret_cast<const u8*>(data7), StrLen(data7),
        "9b09ffa71b942fcb27635fbcd5b0e944bfdc63644f0713938a7f51535c3a35e2");

    HmacSha256 hmac;
    CHECK(!hmac.Update("abc", 3));
    CHECK(!hmac.Final(key1));
    CHECK(!hmac.Init(nullptr, 1));
    CHECK(hmac.Init(nullptr, 0));
    CHECK(!hmac.Final(nullptr));
    HmacSha256 hmac2;
    CHECK(hmac2.Init(key1, sizeof(key1)));
    CHECK(hmac2.Update(nullptr, 0));
    CHECK(!hmac2.Update(nullptr, 1));
    CHECK(!HmacSha256Digest(key1, sizeof(key1), "a", 1, nullptr));
    CHECK(!HmacSha256Digest(nullptr, 1, "a", 1, key1));
}

void CheckHmacSha512Vector(const u8* key, usize keyLen, const u8* data,
                           usize dataLen, const char* expectedHex) {
    u8 mac[64];
    CHECK(HmacSha512Digest(key, keyLen, data, dataLen, mac));
    CheckBytesHex(mac, 64, expectedHex);
    CHECK(HmacSha512::Compute(key, keyLen, data, dataLen, mac));
    CheckBytesHex(mac, 64, expectedHex);
    HmacSha512 streamed;
    CHECK(streamed.Init(key, keyLen));
    usize offset = 0;
    usize chunk = 3;
    while (offset < dataLen) {
        usize remaining = dataLen - offset;
        usize take = remaining < chunk ? remaining : chunk;
        CHECK(streamed.Update(data + offset, take));
        offset += take;
        chunk = chunk % 11 + 1;
    }
    u8 streamedMac[64];
    CHECK(streamed.Final(streamedMac));
    CHECK(BytesEqual(mac, streamedMac, 64));
    streamed.Reset();
    CHECK(streamed.Update(data, dataLen));
    CHECK(streamed.Final(streamedMac));
    CHECK(BytesEqual(mac, streamedMac, 64));
}

void TestHmacSha512() {
    u8 key1[20];
    for (usize i = 0; i < sizeof(key1); ++i) {
        key1[i] = 0x0bu;
    }
    const char* data1 = "Hi There";
    CheckHmacSha512Vector(
        key1, sizeof(key1), reinterpret_cast<const u8*>(data1), StrLen(data1),
        "87aa7cdea5ef619d4ff0b4241a1d6cb02379f4e2ce4ec2787ad0b30545e17cde"
        "daa833b7d6b8a702038b274eaea3f4e4be9d914eeb61f1702e696c203a126854");

    const char* key2 = "Jefe";
    const char* data2 = "what do ya want for nothing?";
    CheckHmacSha512Vector(
        reinterpret_cast<const u8*>(key2), StrLen(key2),
        reinterpret_cast<const u8*>(data2), StrLen(data2),
        "164b7a7bfcf819e2e395fbe73b56e0a387bd64222e831fd610270cd7ea250554"
        "9758bf75c05a994a6d034f65f8f0e6fdcaeab1a34d4a6b4b636e070a38bce737");

    u8 key3[20];
    for (usize i = 0; i < sizeof(key3); ++i) {
        key3[i] = 0xaau;
    }
    u8 data3[50];
    for (usize i = 0; i < sizeof(data3); ++i) {
        data3[i] = 0xddu;
    }
    CheckHmacSha512Vector(
        key3, sizeof(key3), data3, sizeof(data3),
        "fa73b0089d56a284efb0f0756c890be9b1b5dbdd8ee81a3655f83e33b2279d39"
        "bf3e848279a722c806b485a47e67c807b946a337bee8942674278859e13292fb");

    u8 key4[25];
    for (usize i = 0; i < sizeof(key4); ++i) {
        key4[i] = static_cast<u8>(i + 1);
    }
    u8 data4[50];
    for (usize i = 0; i < sizeof(data4); ++i) {
        data4[i] = 0xcdu;
    }
    CheckHmacSha512Vector(
        key4, sizeof(key4), data4, sizeof(data4),
        "b0ba465637458c6990e5a8c5f61d4af7e576d97ff94b872de76f8050361ee3db"
        "a91ca5c11aa25eb4d679275cc5788063a5f19741120c4f2de2adebeb10a298dd");

    u8 key67[131];
    for (usize i = 0; i < sizeof(key67); ++i) {
        key67[i] = 0xaau;
    }
    const char* data6 = "Test Using Larger Than Block-Size Key - Hash Key First";
    CheckHmacSha512Vector(
        key67, sizeof(key67), reinterpret_cast<const u8*>(data6), StrLen(data6),
        "80b24263c7c1a3ebb71493c1dd7be8b49b46d1f41b4aeec1121b013783f8f352"
        "6b56d037e05f2598bd0fd2215d6a1e5295e64f73f63f0aec8b915a985d786598");
    const char* data7 =
        "This is a test using a larger than block-size key and a larger than "
        "block-size data. The key needs to be hashed before being used by the "
        "HMAC algorithm.";
    CheckHmacSha512Vector(
        key67, sizeof(key67), reinterpret_cast<const u8*>(data7), StrLen(data7),
        "e37b6a775dc87dbaa4dfa9f96e5e3ffddebd71f8867289865df5a32d20cdc944"
        "b6022cac3c4982b10d5eeb55c3e4de15134676fb6de0446065c97440fa8c6a58");

    HmacSha512 hmac;
    CHECK(!hmac.Update("abc", 3));
    CHECK(!hmac.Final(key1));
    CHECK(!hmac.Init(nullptr, 1));
    CHECK(hmac.Init(nullptr, 0));
    CHECK(!hmac.Final(nullptr));
    CHECK(!HmacSha512Digest(nullptr, 1, "a", 1, key1));
    CHECK(!HmacSha512::Compute(key1, sizeof(key1), "a", 1, nullptr));
}

void TestHkdf() {
    // RFC 5869 Test Case 1.
    u8 ikm1[22];
    for (usize i = 0; i < sizeof(ikm1); ++i) {
        ikm1[i] = 0x0bu;
    }
    u8 salt1[13];
    for (usize i = 0; i < sizeof(salt1); ++i) {
        salt1[i] = static_cast<u8>(i);
    }
    u8 info1[10];
    for (usize i = 0; i < sizeof(info1); ++i) {
        info1[i] = static_cast<u8>(0xf0u + i);
    }
    u8 prk[32];
    u8 okm[82];
    CHECK(HkdfSha256Extract(salt1, sizeof(salt1), ikm1, sizeof(ikm1), prk));
    CheckBytesHex(prk, 32,
                  "077709362c2e32df0ddc3f0dc47bba6390b6c73bb50f9c3122ec844ad7c2b3e5");
    CHECK(HkdfSha256Expand(prk, sizeof(prk), info1, sizeof(info1), okm, 42));
    CheckBytesHex(okm, 42,
                  "3cb25f25faacd57a90434f64d0362f2a2d2d0a90cf1a5a4c5db02d56ecc4c5bf"
                  "34007208d5b887185865");
    u8 combined[42];
    CHECK(HkdfSha256(salt1, sizeof(salt1), ikm1, sizeof(ikm1), info1,
                     sizeof(info1), combined, sizeof(combined)));
    CHECK(BytesEqual(okm, combined, 42));

    // RFC 5869 Test Case 2: 80-byte salt, IKM, info; output 82 bytes.
    u8 salt2[80];
    u8 ikm2[80];
    u8 info2[80];
    for (usize i = 0; i < 80; ++i) {
        salt2[i] = static_cast<u8>(0x60u + i);
        ikm2[i] = static_cast<u8>(i);
        info2[i] = static_cast<u8>(0xb0u + i);
    }
    CHECK(HkdfSha256Extract(salt2, sizeof(salt2), ikm2, sizeof(ikm2), prk));
    CheckBytesHex(prk, 32,
                  "06a6b88c5853361a06104c9ceb35b45cef760014904671014a193f40c15fc244");
    CHECK(HkdfSha256Expand(prk, sizeof(prk), info2, sizeof(info2), okm, 82));
    CheckBytesHex(okm, 82,
                  "b11e398dc80327a1c8e7f78c596a49344f012eda2d4efad8a050cc4c19afa97c"
                  "59045a99cac7827271cb41c65e590e09da3275600c2f09b8367793a9aca3db71"
                  "cc30c58179ec3e87c14c01d5c1f3434f1d87");

    // RFC 5869 Test Case 3: empty salt and info.
    CHECK(HkdfSha256Extract(nullptr, 0, ikm1, sizeof(ikm1), prk));
    CheckBytesHex(prk, 32,
                  "19ef24a32c717b167f33a91d6f648bdf96596776afdb6377ac434c1c293ccb04");
    CHECK(HkdfSha256Expand(prk, sizeof(prk), nullptr, 0, okm, 42));
    CheckBytesHex(okm, 42,
                  "8da4e775a563c18f715f802a063c5a31b8a11f5c5ee1879ec3454e5f3c738d2d"
                  "9d201395faa4b61a96c8");
    u8 zeroSalt[32];
    for (usize i = 0; i < sizeof(zeroSalt); ++i) {
        zeroSalt[i] = 0;
    }
    u8 prkEmptySalt[32];
    CHECK(HkdfSha256Extract(zeroSalt, sizeof(zeroSalt), ikm1, sizeof(ikm1),
                            prkEmptySalt));
    CHECK(BytesEqual(prk, prkEmptySalt, 32));

    CHECK(HkdfSha256Expand(prk, 32, nullptr, 0, nullptr, 0));
    CHECK(!HkdfSha256Expand(prk, 31, nullptr, 0, okm, 1));
    CHECK(!HkdfSha256Expand(nullptr, 32, nullptr, 0, okm, 1));
    CHECK(!HkdfSha256Expand(prk, 32, nullptr, 0, nullptr, 1));
    CHECK(!HkdfSha256Expand(prk, 32, nullptr, 0, okm, 255u * 32u + 1u));
    CHECK(!HkdfSha256Expand(prk, 32, nullptr, 1, okm, 1));
    CHECK(!HkdfSha256Extract(nullptr, 1, ikm1, sizeof(ikm1), prk));
    CHECK(!HkdfSha256Extract(salt1, sizeof(salt1), nullptr, 1, prk));
    CHECK(!HkdfSha256Extract(salt1, sizeof(salt1), ikm1, sizeof(ikm1), nullptr));
}

void TestPbkdf2() {
    // RFC 6070 defines PBKDF2 with HMAC-SHA1; the SHA-256 vectors below are
    // from RFC 7914 section 11 plus common password/salt parameters.
    u8 out[64];
    CHECK(Pbkdf2HmacSha256("passwd", 6, "salt", 4, 1, out, 64));
    CheckBytesHex(out, 64,
                  "55ac046e56e3089fec1691c22544b605f94185216dde0465e68b9d57c20dacbc"
                  "49ca9cccf179b645991664b39d77ef317c71b845b1e30bd509112041d3a19783");
    CHECK(Pbkdf2HmacSha256("Password", 8, "NaCl", 4, 80000, out, 64));
    CheckBytesHex(out, 64,
                  "4ddcd8f60b98be21830cee5ef22701f9641a4418d04c0414aeff08876b34ab56"
                  "a1d425a1225833549adb841b51c9b3176a272bdebba1d078478f62b397f33c8d");
    CHECK(Pbkdf2HmacSha256("password", 8, "salt", 4, 1, out, 32));
    CheckBytesHex(out, 32,
                  "120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b");
    CHECK(Pbkdf2HmacSha256("password", 8, "salt", 4, 2, out, 32));
    CheckBytesHex(out, 32,
                  "ae4d0c95af6b46d32d0adff928f06dd02a303f8ef3c251dfd6e2d85a95474c43");
    CHECK(Pbkdf2HmacSha256("password", 8, "salt", 4, 4096, out, 32));
    CheckBytesHex(out, 32,
                  "c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a");
    CHECK(Pbkdf2HmacSha256("password", 8, "salt", 4, 1, out, 40));
    CheckBytesHex(out, 40,
                  "120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b"
                  "4dbf3a2f3dad3377");
    CHECK(Pbkdf2HmacSha256(nullptr, 0, nullptr, 0, 1, out, 32));
    CheckBytesHex(out, 32,
                  "f7ce0b653d2d72a4108cf5abe912ffdd777616dbbb27a70e8204f3ae2d0f6fad");

    CHECK(Pbkdf2HmacSha256("password", 8, "salt", 4, 0, out, 32) == false);
    CHECK(Pbkdf2HmacSha256("password", 8, "salt", 4, 1, nullptr, 0));
    CHECK(!Pbkdf2HmacSha256("password", 8, "salt", 4, 1, nullptr, 1));
    CHECK(!Pbkdf2HmacSha256(nullptr, 1, "salt", 4, 1, out, 32));
    CHECK(!Pbkdf2HmacSha256("password", 8, nullptr, 1, 1, out, 32));
}

void TestBlake2() {
    u8 out[64];
    CHECK(Blake2bDigest(nullptr, 0, out, 64));
    CheckBytesHex(out, 64,
                  "786a02f742015903c6c6fd852552d272912f4740e15847618a86e217f71f5419"
                  "d25e1031afee585313896444934eb04b903a685b1448b755d56f701afe9be2ce");
    CHECK(Blake2bDigest("abc", 3, out, 64));
    CheckBytesHex(out, 64,
                  "ba80a53f981c4d0d6a2797b69f12f6e94c212f14685ac4b74b12bb6fdbffa2d1"
                  "7d87c5392aab792dc252d5de4533cc9518d38aa8dbf1925ab92386edd4009923");
    CHECK(Blake2bDigest("abc", 3, out, 32));
    CheckBytesHex(out, 32,
                  "bddd813c634239723171ef3fee98579b94964e3bb1cb3e427262c8c068d52319");

    u8 msg300[300];
    for (usize i = 0; i < sizeof(msg300); ++i) {
        msg300[i] = static_cast<u8>('a');
    }
    CHECK(Blake2bDigest(msg300, sizeof(msg300), out, 64));
    CheckBytesHex(out, 64,
                  "a2ff3040eda405b929c2fc2fd93e8add6ac3bb5369b679bae170ac6956863ca0"
                  "06285f132a868000fc3fae5bc696e5d17fe3fddfb4a342876c40451184742986");

    u8 key64[64];
    for (usize i = 0; i < sizeof(key64); ++i) {
        key64[i] = static_cast<u8>(i);
    }
    CHECK(Blake2bKeyedDigest(key64, sizeof(key64), msg300, sizeof(msg300), out,
                             64));
    CheckBytesHex(out, 64,
                  "8136e0185753cbb6e7a41cb3818d12113055ab530f2b75ba109f2bfaa2e4211e"
                  "889c7b53926fcb56c0e099ac12d24ab3f20e4c6902c100967b0a7c75c940161c");
    const char* fox = "The quick brown fox jumps over the lazy dog";
    usize foxLen = StrLen(fox);
    CHECK(Blake2bKeyedDigest(key64, sizeof(key64),
                             reinterpret_cast<const u8*>(fox), foxLen, out, 64));
    CheckBytesHex(out, 64,
                  "1d58d71414d24752db3274afdc483fc0f4c68317c4c2f6a31e09de9437ba02cc"
                  "ab8c8585790a52b0d476f7920c0e1397d1aec9e52f3df3feae76f7d6223ce5cf");

    u8 data[300];
    FillTestData(data, sizeof(data), 21u);
    const usize lengths[] = {0, 1, 63, 64, 65, 127, 128, 129, 255, 300};
    for (usize li = 0; li < sizeof(lengths) / sizeof(lengths[0]); ++li) {
        usize len = lengths[li];
        u8 oneShot[64];
        CHECK(Blake2bDigest(data, len, oneShot, 64));
        Blake2b h;
        CHECK(h.Init(64, nullptr, 0));
        usize offset = 0;
        while (offset < len) {
            usize remaining = len - offset;
            usize take = remaining < 7 ? remaining : 7;
            CHECK(h.Update(data + offset, take));
            offset += take;
        }
        u8 streamed[64];
        CHECK(h.Final(streamed));
        CHECK(BytesEqual(oneShot, streamed, 64));
        CHECK(h.DigestSize() == 64);
        h.Reset();
        CHECK(h.Update(data, len));
        CHECK(h.Final(streamed));
        CHECK(BytesEqual(oneShot, streamed, 64));
    }

    Blake2b keyed;
    CHECK(keyed.Init(64, key64, sizeof(key64)));
    CHECK(keyed.Update(fox, foxLen));
    u8 keyedMac[64];
    CHECK(keyed.Final(keyedMac));
    CHECK(BytesEqual(out, keyedMac, 64));
    keyed.Reset();
    CHECK(keyed.Update("The quick ", 10));
    CHECK(keyed.Update("brown fox jumps over the lazy dog", foxLen - 10));
    CHECK(keyed.Final(keyedMac));
    CHECK(BytesEqual(out, keyedMac, 64));

    CHECK(!Blake2bDigest(nullptr, 0, out, 0));
    CHECK(!Blake2bDigest(nullptr, 0, out, 65));
    CHECK(!Blake2bDigest(nullptr, 1, out, 64));
    CHECK(!Blake2bKeyedDigest(key64, 65, data, 1, out, 64));
    CHECK(!Blake2bKeyedDigest(nullptr, 1, data, 1, out, 64));
    CHECK(!Blake2bDigest(data, 1, nullptr, 64));
    Blake2b bad;
    CHECK(!bad.Init(0));
    CHECK(!bad.Update(data, 1));
    CHECK(!bad.Final(out));

    // BLAKE2s.
    CHECK(Blake2sDigest(nullptr, 0, out, 32));
    CheckBytesHex(out, 32,
                  "69217a3079908094e11121d042354a7c1f55b6482ca1a51e1b250dfd1ed0eef9");
    CHECK(Blake2sDigest("abc", 3, out, 32));
    CheckBytesHex(out, 32,
                  "508c5e8c327c14e2e1a72ba34eeb452f37458b209ed63a294d999b4c86675982");
    CHECK(Blake2sDigest("abc", 3, out, 16));
    CheckBytesHex(out, 16, "aa4938119b1dc7b87cbad0ffd200d0ae");
    CHECK(Blake2sDigest(msg300, sizeof(msg300), out, 32));
    CheckBytesHex(out, 32,
                  "68dbd8479e93231473bd1069a3ea7429461c0f9637759070ec4027882c478735");

    u8 key32[32];
    for (usize i = 0; i < sizeof(key32); ++i) {
        key32[i] = static_cast<u8>(i);
    }
    CHECK(Blake2sKeyedDigest(key32, sizeof(key32),
                             reinterpret_cast<const u8*>(fox), foxLen, out, 32));
    CheckBytesHex(out, 32,
                  "96b9463f887ba8eb7444074245f3b2f838d6ee5a659490adcf7ae80cc97bc67f");
    CHECK(Blake2sKeyedDigest(key32, sizeof(key32), nullptr, 0, out, 32));
    CheckBytesHex(out, 32,
                  "48a8997da407876b3d79c0d92325ad3b89cbb754d86ab71aee047ad345fd2c49");
    CHECK(Blake2sKeyedDigest(key32, sizeof(key32), msg300, sizeof(msg300), out,
                             32));
    CheckBytesHex(out, 32,
                  "15bdc30b50b674cb093cd26693b44a9c1accdc2da7cf258666416a6adbe7b855");

    for (usize li = 0; li < sizeof(lengths) / sizeof(lengths[0]); ++li) {
        usize len = lengths[li];
        u8 oneShot[32];
        CHECK(Blake2sDigest(data, len, oneShot, 32));
        Blake2s h;
        CHECK(h.Init(32, nullptr, 0));
        usize offset = 0;
        while (offset < len) {
            usize remaining = len - offset;
            usize take = remaining < 5 ? remaining : 5;
            CHECK(h.Update(data + offset, take));
            offset += take;
        }
        u8 streamed[32];
        CHECK(h.Final(streamed));
        CHECK(BytesEqual(oneShot, streamed, 32));
        CHECK(h.DigestSize() == 32);
        h.Reset();
        CHECK(h.Update(data, len));
        CHECK(h.Final(streamed));
        CHECK(BytesEqual(oneShot, streamed, 32));
    }

    CHECK(!Blake2sDigest(nullptr, 0, out, 0));
    CHECK(!Blake2sDigest(nullptr, 0, out, 33));
    CHECK(!Blake2sDigest(nullptr, 1, out, 32));
    CHECK(!Blake2sKeyedDigest(key32, 33, data, 1, out, 32));
    CHECK(!Blake2sDigest(data, 1, nullptr, 32));
    Blake2s badS;
    CHECK(!badS.Init(0));
    CHECK(!badS.Update(data, 1));
    CHECK(!badS.Final(out));
}

void TestChaCha20() {
    u8 key[32];
    for (usize i = 0; i < sizeof(key); ++i) {
        key[i] = static_cast<u8>(i);
    }
    u8 nonceBlock[12];
    HexToBytes("000000090000004a00000000", nonceBlock, sizeof(nonceBlock));
    u8 block[64];
    CHECK(ChaCha20Block(key, 1, nonceBlock, block));
    CheckBytesHex(block, 64,
                  "10f1e7e4d13b5915500fdd1fa32071c4c7d1f4c733c068030422aa9ac3d46c4e"
                  "d2826446079faa0914c2d705d98b02a2b5129cd1de164eb9cbd083e8a2503c4e");

    u8 nonce[12];
    HexToBytes("000000000000004a00000000", nonce, sizeof(nonce));
    const char* plaintext =
        "Ladies and Gentlemen of the class of '99: If I could offer you only "
        "one tip for the future, sunscreen would be it.";
    usize ptLen = StrLen(plaintext);
    u8 expected[128];
    HexToBytes(
        "6e2e359a2568f98041ba0728dd0d6981e97e7aec1d4360c20a27afccfd9fae0b"
        "f91b65c5524733ab8f593dabcd62b3571639d624e65152ab8f530c359f0861d8"
        "07ca0dbf500d6a6156a38e088a22b65e52bc514d16ccf806818ce91ab7793736"
        "5af90bbf74a35be6b40b8eedf2785e42874d",
        expected, sizeof(expected));
    CHECK(ptLen == 114);
    u8 out[128];
    CHECK(ChaCha20Xor(key, 1, nonce, reinterpret_cast<const u8*>(plaintext), out,
                      ptLen));
    CHECK(BytesEqual(out, expected, ptLen));

    u8 inPlace[128];
    for (usize i = 0; i < ptLen; ++i) {
        inPlace[i] = static_cast<u8>(plaintext[i]);
    }
    CHECK(ChaCha20Xor(key, 1, nonce, inPlace, inPlace, ptLen));
    CHECK(BytesEqual(inPlace, expected, ptLen));

    ChaCha20 stream;
    CHECK(stream.Init(key, nonce, 1));
    CHECK(stream.Counter() == 1);
    usize offset = 0;
    const usize chunks[] = {1, 6, 57, 64, 200};
    for (usize ci = 0; ci < sizeof(chunks) / sizeof(chunks[0]); ++ci) {
        usize take = chunks[ci] < ptLen - offset ? chunks[ci] : ptLen - offset;
        CHECK(stream.Xor(reinterpret_cast<const u8*>(plaintext) + offset,
                         inPlace + offset, take));
        offset += take;
    }
    CHECK(offset == ptLen);
    CHECK(BytesEqual(inPlace, expected, ptLen));

    ChaCha20 seekStream;
    CHECK(seekStream.Init(key, nonce, 0));
    CHECK(seekStream.Seek(1));
    CHECK(seekStream.Xor(reinterpret_cast<const u8*>(plaintext), out, ptLen));
    CHECK(BytesEqual(out, expected, ptLen));
    CHECK(!seekStream.Seek(0x100000000ull));

    ChaCha20 blockStream;
    CHECK(blockStream.Init(key, nonceBlock, 1));
    u8 streamBlock[64];
    CHECK(blockStream.Block(streamBlock));
    CHECK(BytesEqual(streamBlock, block, 64));
    CHECK(blockStream.Counter() == 2);

    u8 maxKey[32];
    for (usize i = 0; i < sizeof(maxKey); ++i) {
        maxKey[i] = static_cast<u8>(i + 1);
    }
    u8 maxNonce[12];
    for (usize i = 0; i < sizeof(maxNonce); ++i) {
        maxNonce[i] = static_cast<u8>(i + 0x40);
    }
    u8 oneBlock[64];
    CHECK(ChaCha20Xor(maxKey, 0xFFFFFFFFu, maxNonce, nullptr, oneBlock, 0));
    u8 zeros[64];
    for (usize i = 0; i < sizeof(zeros); ++i) {
        zeros[i] = 0;
    }
    CHECK(ChaCha20Xor(maxKey, 0xFFFFFFFFu, maxNonce, zeros, oneBlock, 64));
    u8 overflowOut[65];
    for (usize i = 0; i < sizeof(overflowOut); ++i) {
        overflowOut[i] = 0x5au;
    }
    CHECK(!ChaCha20Xor(maxKey, 0xFFFFFFFFu, maxNonce, zeros, overflowOut, 65));
    CHECK(AllBytesEqual(overflowOut, 0x5au, sizeof(overflowOut)));

    ChaCha20 maxStream;
    CHECK(maxStream.Init(maxKey, maxNonce, 0xFFFFFFFFu));
    CHECK(maxStream.Xor(zeros, oneBlock, 64));
    CHECK(!maxStream.Xor(zeros, oneBlock, 1));
    CHECK(!ChaCha20Block(nullptr, 0, maxNonce, oneBlock));
    CHECK(!ChaCha20Block(maxKey, 0, nullptr, oneBlock));
    CHECK(!ChaCha20Block(maxKey, 0, maxNonce, nullptr));
    CHECK(!ChaCha20Xor(maxKey, 0, maxNonce, nullptr, oneBlock, 1));
    CHECK(!ChaCha20Block(maxKey, 0, maxNonce, nullptr));
}

void TestPoly1305() {
    u8 key[32];
    HexToBytes("85d6be7857556d337f4452fe42d506a80103808afb0db2fd4abff6af4149f51b",
               key, sizeof(key));
    const char* msg = "Cryptographic Forum Research Group";
    usize msgLen = StrLen(msg);
    u8 tag[16];
    CHECK(Poly1305Mac(key, sizeof(key), msg, msgLen, tag));
    CheckBytesHex(tag, 16, "a8061dc1305136c6c22b8baf0c0127a9");

    Poly1305 poly;
    CHECK(poly.Init(key, sizeof(key)));
    for (usize i = 0; i < msgLen; i += 3) {
        usize take = msgLen - i < 3 ? msgLen - i : 3;
        CHECK(poly.Update(msg + i, take));
    }
    u8 streamed[16];
    CHECK(poly.Final(streamed));
    CHECK(BytesEqual(tag, streamed, 16));
    CHECK(!poly.Update("a", 1));
    poly.Reset();
    CHECK(poly.Update(msg, msgLen));
    CHECK(poly.Final(streamed));
    CHECK(BytesEqual(tag, streamed, 16));

    u8 emptyKey[32];
    for (usize i = 0; i < sizeof(emptyKey); ++i) {
        emptyKey[i] = static_cast<u8>(i);
    }
    CHECK(Poly1305Mac(emptyKey, sizeof(emptyKey), nullptr, 0, tag));
    CHECK(BytesEqual(tag, emptyKey + 16, 16));

    CHECK(!Poly1305Mac(key, 31, msg, msgLen, tag));
    CHECK(!Poly1305Mac(key, 33, msg, msgLen, tag));
    CHECK(!Poly1305Mac(nullptr, 32, msg, msgLen, tag));
    CHECK(!Poly1305Mac(key, 32, msg, msgLen, nullptr));
    CHECK(!Poly1305Mac(key, 32, nullptr, 1, tag));
    Poly1305 bad;
    CHECK(!bad.Init(key, 31));
    CHECK(!bad.Update(msg, 1));
    CHECK(!bad.Final(tag));
}

void TestChaCha20Poly1305() {
    u8 key[32];
    HexToBytes("808182838485868788898a8b8c8d8e8f909192939495969798999a9b9c9d9e9f",
               key, sizeof(key));
    u8 nonce[12];
    HexToBytes("070000004041424344454647", nonce, sizeof(nonce));
    u8 aad[12];
    HexToBytes("50515253c0c1c2c3c4c5c6c7", aad, sizeof(aad));
    const char* pt =
        "Ladies and Gentlemen of the class of '99: If I could offer you only "
        "one tip for the future, sunscreen would be it.";
    usize ptLen = StrLen(pt);
    u8 expectedCt[128];
    HexToBytes(
        "d31a8d34648e60db7b86afbc53ef7ec2a4aded51296e08fea9e2b5a736ee62d6"
        "3dbea45e8ca9671282fafb69da92728b1a71de0a9e060b2905d6a5b67ecd3b36"
        "92ddbd7f2d778b8c9803aee328091b58fab324e4fad675945585808b4831d7bc"
        "3ff4def08e4b7a9de576d26586cec64b6116",
        expectedCt, sizeof(expectedCt));
    u8 expectedTag[16];
    HexToBytes("1ae10b594f09e26a7e902ecbd0600691", expectedTag,
               sizeof(expectedTag));

    u8 ct[256];
    u8 tag[16];
    ChaCha20Poly1305 aead;
    CHECK(aead.Init(key, sizeof(key)));
    CHECK(aead.Seal(nonce, aad, sizeof(aad), reinterpret_cast<const u8*>(pt),
                    ptLen, ct, tag));
    CHECK(BytesEqual(ct, expectedCt, ptLen));
    CHECK(BytesEqual(tag, expectedTag, 16));
    CHECK(ChaCha20Poly1305Seal(key, sizeof(key), nonce, aad, sizeof(aad),
                               reinterpret_cast<const u8*>(pt), ptLen, ct,
                               tag));
    CHECK(BytesEqual(ct, expectedCt, ptLen));
    CHECK(BytesEqual(tag, expectedTag, 16));

    u8 recovered[256];
    CHECK(aead.Open(nonce, aad, sizeof(aad), ct, ptLen, tag, recovered));
    CHECK(BytesEqual(recovered, reinterpret_cast<const u8*>(pt), ptLen));
    CHECK(ChaCha20Poly1305Open(key, sizeof(key), nonce, aad, sizeof(aad), ct,
                               ptLen, tag, recovered));
    CHECK(BytesEqual(recovered, reinterpret_cast<const u8*>(pt), ptLen));

    // In-place seal and open.
    u8 inPlace[256];
    for (usize i = 0; i < ptLen; ++i) {
        inPlace[i] = static_cast<u8>(pt[i]);
    }
    CHECK(aead.Seal(nonce, aad, sizeof(aad), inPlace, ptLen, inPlace, tag));
    CHECK(BytesEqual(inPlace, expectedCt, ptLen));
    CHECK(BytesEqual(tag, expectedTag, 16));
    CHECK(aead.Open(nonce, aad, sizeof(aad), inPlace, ptLen, tag, inPlace));
    CHECK(BytesEqual(inPlace, reinterpret_cast<const u8*>(pt), ptLen));

    // Tamper detection and output isolation on failure.
    u8 untouched[256];
    for (usize i = 0; i < sizeof(untouched); ++i) {
        untouched[i] = 0xa5u;
    }
    u8 badTag[16];
    for (usize i = 0; i < 16; ++i) {
        badTag[i] = tag[i];
    }
    badTag[0] = static_cast<u8>(badTag[0] ^ 0x01u);
    CHECK(!aead.Open(nonce, aad, sizeof(aad), ct, ptLen, badTag, untouched));
    CHECK(AllBytesEqual(untouched, 0xa5u, sizeof(untouched)));

    for (usize i = 0; i < 16; i += 5) {
        for (usize j = 0; j < 16; ++j) {
            badTag[j] = tag[j];
        }
        badTag[i] = static_cast<u8>(badTag[i] ^ 0x01u);
        CHECK(!aead.Open(nonce, aad, sizeof(aad), ct, ptLen, badTag, untouched));
        CHECK(AllBytesEqual(untouched, 0xa5u, sizeof(untouched)));
    }
    u8 badCt[256];
    for (usize i = 0; i < ptLen; ++i) {
        badCt[i] = ct[i];
    }
    badCt[0] = static_cast<u8>(badCt[0] ^ 0x01u);
    CHECK(!aead.Open(nonce, aad, sizeof(aad), badCt, ptLen, tag, untouched));
    CHECK(AllBytesEqual(untouched, 0xa5u, sizeof(untouched)));
    badCt[0] = ct[0];
    badCt[ptLen - 1] = static_cast<u8>(badCt[ptLen - 1] ^ 0x80u);
    CHECK(!aead.Open(nonce, aad, sizeof(aad), badCt, ptLen, tag, untouched));
    CHECK(AllBytesEqual(untouched, 0xa5u, sizeof(untouched)));

    u8 badAad[12];
    for (usize i = 0; i < sizeof(badAad); ++i) {
        badAad[i] = aad[i];
    }
    badAad[0] = static_cast<u8>(badAad[0] ^ 0x01u);
    CHECK(!aead.Open(nonce, badAad, sizeof(badAad), ct, ptLen, tag, untouched));
    CHECK(AllBytesEqual(untouched, 0xa5u, sizeof(untouched)));

    u8 badNonce[12];
    for (usize i = 0; i < sizeof(badNonce); ++i) {
        badNonce[i] = nonce[i];
    }
    badNonce[11] = static_cast<u8>(badNonce[11] ^ 0x01u);
    CHECK(!aead.Open(badNonce, aad, sizeof(aad), ct, ptLen, tag, untouched));
    CHECK(AllBytesEqual(untouched, 0xa5u, sizeof(untouched)));

    // Empty / zero-key vectors cross-checked with OpenSSL EVP.
    u8 zeroKey[32];
    u8 zeroNonce[12];
    for (usize i = 0; i < sizeof(zeroKey); ++i) {
        zeroKey[i] = 0;
    }
    for (usize i = 0; i < sizeof(zeroNonce); ++i) {
        zeroNonce[i] = 0;
    }
    CHECK(ChaCha20Poly1305Seal(zeroKey, 32, zeroNonce, nullptr, 0, nullptr, 0,
                               nullptr, tag));
    CheckBytesHex(tag, 16, "4eb972c9a8fb3a1b382bb4d36f5ffad1");
    CHECK(ChaCha20Poly1305Open(zeroKey, 32, zeroNonce, nullptr, 0, nullptr, 0,
                               tag, nullptr));
    u8 msg31[31];
    for (usize i = 0; i < sizeof(msg31); ++i) {
        msg31[i] = static_cast<u8>(i + 1);
    }
    CHECK(ChaCha20Poly1305Seal(zeroKey, 32, zeroNonce, nullptr, 0, msg31, 31,
                               ct, tag));
    CheckBytesHex(ct, 31,
                  "9e05e4ba50573f7291b09c707e23071dda1d3ab45df572710bdc48222ff065");
    CheckBytesHex(tag, 16, "32a956753ced6ef1817b09d77ec56e98");

    // Roundtrip over varied lengths and AAD sizes.
    u8 roundKey[32];
    FillTestData(roundKey, sizeof(roundKey), 101u);
    u8 roundNonce[12];
    FillTestData(roundNonce, sizeof(roundNonce), 202u);
    u8 roundAad[40];
    FillTestData(roundAad, sizeof(roundAad), 303u);
    u8 plain[260];
    FillTestData(plain, sizeof(plain), 404u);
    CHECK(aead.Init(roundKey, sizeof(roundKey)));
    const usize lens[] = {0, 1, 15, 16, 17, 63, 64, 65, 127, 128, 129, 255, 256};
    for (usize li = 0; li < sizeof(lens) / sizeof(lens[0]); ++li) {
        usize len = lens[li];
        usize aadLen = (li * 7u) % 33u;
        u8 sealed[260];
        u8 opened[260];
        CHECK(aead.Seal(roundNonce, roundAad, aadLen, plain, len, sealed, tag));
        CHECK(aead.Open(roundNonce, roundAad, aadLen, sealed, len, tag, opened));
        CHECK(BytesEqual(plain, opened, len));
    }

    // Argument validation.
    CHECK(!aead.Init(nullptr, 32));
    CHECK(!aead.Init(roundKey, 31));
    CHECK(!aead.Init(roundKey, 16));
    ChaCha20Poly1305 fresh;
    CHECK(!fresh.Seal(nonce, aad, sizeof(aad), ct, 1, ct, tag));
    CHECK(!aead.Seal(nullptr, aad, sizeof(aad), ct, 1, ct, tag));
    CHECK(!aead.Seal(nonce, aad, sizeof(aad), ct, 1, ct, nullptr));
    CHECK(!aead.Seal(nonce, nullptr, 1, ct, 1, ct, tag));
    CHECK(!aead.Seal(nonce, aad, sizeof(aad), nullptr, 1, ct, tag));
    CHECK(!aead.Seal(nonce, aad, sizeof(aad), ct, 1, nullptr, tag));
    CHECK(!aead.Open(nonce, nullptr, 1, ct, 1, tag, recovered));
    CHECK(!aead.Open(nonce, aad, sizeof(aad), nullptr, 1, tag, recovered));
    CHECK(!aead.Open(nonce, aad, sizeof(aad), ct, 1, nullptr, recovered));
    CHECK(!aead.Open(nonce, aad, sizeof(aad), ct, 1, tag, nullptr));
}

void CheckAesBlocks(const u8* key, usize keyLen, const u8* pt, const u8* ct,
                    usize totalLen) {
    if (keyLen == 16) {
        Aes128 aes;
        CHECK(aes.Init(key, keyLen));
        CHECK(aes.IsInitialized());
        for (usize off = 0; off + 16 <= totalLen; off += 16) {
            u8 enc[16];
            u8 dec[16];
            u8 inPlace[16];
            CHECK(aes.EncryptBlock(pt + off, enc));
            CHECK(BytesEqual(enc, ct + off, 16));
            CHECK(aes.DecryptBlock(ct + off, dec));
            CHECK(BytesEqual(dec, pt + off, 16));
            for (usize i = 0; i < 16; ++i) {
                inPlace[i] = pt[off + i];
            }
            CHECK(aes.EncryptBlock(inPlace, inPlace));
            CHECK(BytesEqual(inPlace, ct + off, 16));
            CHECK(aes.DecryptBlock(inPlace, inPlace));
            CHECK(BytesEqual(inPlace, pt + off, 16));
        }
    } else {
        Aes256 aes;
        CHECK(aes.Init(key, keyLen));
        CHECK(aes.IsInitialized());
        for (usize off = 0; off + 16 <= totalLen; off += 16) {
            u8 enc[16];
            u8 dec[16];
            u8 inPlace[16];
            CHECK(aes.EncryptBlock(pt + off, enc));
            CHECK(BytesEqual(enc, ct + off, 16));
            CHECK(aes.DecryptBlock(ct + off, dec));
            CHECK(BytesEqual(dec, pt + off, 16));
            for (usize i = 0; i < 16; ++i) {
                inPlace[i] = pt[off + i];
            }
            CHECK(aes.EncryptBlock(inPlace, inPlace));
            CHECK(BytesEqual(inPlace, ct + off, 16));
            CHECK(aes.DecryptBlock(inPlace, inPlace));
            CHECK(BytesEqual(inPlace, pt + off, 16));
        }
    }
}

void TestAesBlockAndCtr() {
    u8 pt[64];
    HexToBytes(
        "6bc1bee22e409f96e93d7e117393172aae2d8a571e03ac9c9eb76fac45af8e51"
        "30c81c46a35ce411e5fbc1191a0a52eff69f2445df4f9b17ad2b417be66c3710",
        pt, sizeof(pt));
    u8 key128[16];
    u8 key256[32];
    HexToBytes("2b7e151628aed2a6abf7158809cf4f3c", key128, sizeof(key128));
    HexToBytes("603deb1015ca71be2b73aef0857d77811f352c073b6108d72d9810a30914dff4",
               key256, sizeof(key256));
    u8 ecb128[64];
    HexToBytes(
        "3ad77bb40d7a3660a89ecaf32466ef97f5d3d58503b9699de785895a96fdbaaf"
        "43b1cd7f598ece23881b00e3ed0306887b0c785e27e8ad3f8223207104725dd4",
        ecb128, sizeof(ecb128));
    u8 ecb256[64];
    HexToBytes(
        "f3eed1bdb5d2a03c064b5a7e3db181f8591ccb10d410ed26dc5ba74a31362870"
        "b6ed21b99ca6f4f9f153e7b1beafed1d23304b7a39f9f3ff067d8d8f9e24ecc7",
        ecb256, sizeof(ecb256));
    CheckAesBlocks(key128, sizeof(key128), pt, ecb128, sizeof(pt));
    CheckAesBlocks(key256, sizeof(key256), pt, ecb256, sizeof(pt));

    Aes128 aes128;
    CHECK(!aes128.Init(key128, 15));
    CHECK(!aes128.Init(key128, 17));
    CHECK(!aes128.Init(nullptr, 16));
    u8 blockOut[16];
    CHECK(!aes128.EncryptBlock(pt, blockOut));
    CHECK(!aes128.DecryptBlock(pt, blockOut));
    CHECK(aes128.Init(key128));
    CHECK(!aes128.EncryptBlock(nullptr, blockOut));
    CHECK(!aes128.EncryptBlock(pt, nullptr));
    CHECK(!aes128.Init(key128, 15));
    CHECK(!aes128.IsInitialized());
    CHECK(!aes128.EncryptBlock(pt, blockOut));
    CHECK(aes128.Init(key128));
    Aes256 aes256;
    CHECK(!aes256.Init(key256, 16));
    CHECK(!aes256.Init(key256, 31));
    CHECK(aes256.Init(key256));

    u8 iv[16];
    HexToBytes("f0f1f2f3f4f5f6f7f8f9fafbfcfdfeff", iv, sizeof(iv));
    u8 ctr128[64];
    HexToBytes(
        "874d6191b620e3261bef6864990db6ce9806f66b7970fdff8617187bb9fffdff"
        "5ae4df3edbd5d35e5b4f09020db03eab1e031dda2fbe03d1792170a0f3009cee",
        ctr128, sizeof(ctr128));
    u8 ctr256[64];
    HexToBytes(
        "601ec313775789a5b7a7f504bbf3d228f443e3ca4d62b59aca84e990cacaf5c5"
        "2b0930daa23de94ce87017ba2d84988ddfc9c58db67aada613c2dd08457941a6",
        ctr256, sizeof(ctr256));
    u8 out[64];
    CHECK(Aes128CtrXor(aes128, iv, pt, out, 64));
    CHECK(BytesEqual(out, ctr128, 64));
    CHECK(Aes256CtrXor(aes256, iv, pt, out, 64));
    CHECK(BytesEqual(out, ctr256, 64));
    CHECK(Aes128Ctr(aes128, iv, pt, out, 64));
    CHECK(BytesEqual(out, ctr128, 64));

    u8 inPlace[64];
    for (usize i = 0; i < 64; ++i) {
        inPlace[i] = pt[i];
    }
    CHECK(Aes128CtrXor(aes128, iv, inPlace, inPlace, 64));
    CHECK(BytesEqual(inPlace, ctr128, 64));
    u8 back[64];
    CHECK(Aes128CtrXor(aes128, iv, inPlace, back, 64));
    CHECK(BytesEqual(back, pt, 64));
    for (usize i = 0; i < 64; ++i) {
        inPlace[i] = pt[i];
    }
    CHECK(Aes256CtrXor(aes256, iv, inPlace, inPlace, 64));
    CHECK(BytesEqual(inPlace, ctr256, 64));
    CHECK(Aes256CtrXor(aes256, iv, inPlace, back, 64));
    CHECK(BytesEqual(back, pt, 64));

    const usize prefixLens[] = {1, 15, 16, 17, 31, 32, 63};
    for (usize li = 0; li < sizeof(prefixLens) / sizeof(prefixLens[0]); ++li) {
        usize len = prefixLens[li];
        CHECK(Aes128CtrXor(aes128, iv, pt, out, len));
        CHECK(BytesEqual(out, ctr128, len));
        CHECK(Aes256CtrXor(aes256, iv, pt, out, len));
        CHECK(BytesEqual(out, ctr256, len));
    }
    CHECK(Aes128CtrXor(aes128, iv, nullptr, nullptr, 0));
    CHECK(!Aes128CtrXor(aes128, nullptr, pt, out, 0));
    CHECK(!Aes128CtrXor(aes128, iv, nullptr, out, 1));
    CHECK(!Aes128CtrXor(aes128, iv, pt, nullptr, 1));

    u8 ffIv[16];
    for (usize i = 0; i < 16; ++i) {
        ffIv[i] = 0xffu;
    }
    u8 ffBlock[16];
    CHECK(aes128.EncryptBlock(ffIv, ffBlock));
    u8 zeroBlock[16];
    for (usize i = 0; i < sizeof(zeroBlock); ++i) {
        zeroBlock[i] = 0;
    }
    CHECK(Aes128CtrXor(aes128, ffIv, zeroBlock, out, 16));
    CHECK(BytesEqual(out, ffBlock, 16));
    u8 guarded[32];
    for (usize i = 0; i < sizeof(guarded); ++i) {
        guarded[i] = 0x77u;
    }
    CHECK(!Aes128CtrXor(aes128, ffIv, pt, guarded, 17));
    CHECK(AllBytesEqual(guarded, 0x77u, sizeof(guarded)));
}

void CheckGcmVector(const char* label, const char* keyHex, const char* nonceHex,
                    const char* aadHex, const char* ptHex, const char* ctHex,
                    const char* tagHex) {
    (void)label;
    u8 key[32];
    usize keyLen = HexToBytes(keyHex, key, sizeof(key));
    u8 nonce[80];
    usize nonceLen = HexToBytes(nonceHex, nonce, sizeof(nonce));
    u8 aad[64];
    usize aadLen = HexToBytes(aadHex, aad, sizeof(aad));
    u8 pt[256];
    usize ptLen = HexToBytes(ptHex, pt, sizeof(pt));
    u8 expectedCt[256];
    usize ctLen = HexToBytes(ctHex, expectedCt, sizeof(expectedCt));
    u8 expectedTag[16];
    HexToBytes(tagHex, expectedTag, sizeof(expectedTag));
    CHECK(ptLen == ctLen);

    AesGcm gcm;
    CHECK(gcm.Init(key, keyLen));
    u8 ct[256];
    u8 tag[16];
    CHECK(gcm.Seal(nonce, nonceLen, aadLen == 0 ? nullptr : aad, aadLen,
                   ptLen == 0 ? nullptr : pt, ptLen,
                   ptLen == 0 ? nullptr : ct, tag));
    CHECK(BytesEqual(ct, expectedCt, ptLen));
    CHECK(BytesEqual(tag, expectedTag, 16));
    u8 opened[256];
    CHECK(gcm.Open(nonce, nonceLen, aadLen == 0 ? nullptr : aad, aadLen,
                   ptLen == 0 ? nullptr : ct, ptLen, tag,
                   ptLen == 0 ? nullptr : opened));
    CHECK(BytesEqual(opened, pt, ptLen));

    if (ptLen != 0) {
        u8 buffer[256];
        for (usize i = 0; i < ptLen; ++i) {
            buffer[i] = pt[i];
        }
        CHECK(gcm.Seal(nonce, nonceLen, aadLen == 0 ? nullptr : aad, aadLen,
                       buffer, ptLen, buffer, tag));
        CHECK(BytesEqual(buffer, expectedCt, ptLen));
        CHECK(BytesEqual(tag, expectedTag, 16));
        CHECK(gcm.Open(nonce, nonceLen, aadLen == 0 ? nullptr : aad, aadLen,
                       buffer, ptLen, tag, buffer));
        CHECK(BytesEqual(buffer, pt, ptLen));
    }

    if (keyLen == 16) {
        Aes128Gcm g128;
        CHECK(g128.Init(key));
        CHECK(g128.Seal(nonce, nonceLen, aadLen == 0 ? nullptr : aad, aadLen,
                        ptLen == 0 ? nullptr : pt, ptLen,
                        ptLen == 0 ? nullptr : ct, tag));
        CHECK(BytesEqual(tag, expectedTag, 16));
        CHECK(BytesEqual(ct, expectedCt, ptLen));
    } else {
        Aes256Gcm g256;
        CHECK(g256.Init(key, keyLen));
        CHECK(g256.Seal(nonce, nonceLen, aadLen == 0 ? nullptr : aad, aadLen,
                        ptLen == 0 ? nullptr : pt, ptLen,
                        ptLen == 0 ? nullptr : ct, tag));
        CHECK(BytesEqual(tag, expectedTag, 16));
        CHECK(BytesEqual(ct, expectedCt, ptLen));
    }
}

void TestAesGcm() {
    // NIST GCM test cases 1, 2, 4, 5, 6 (AES-128) and 13, 14 (AES-256).
    CheckGcmVector(
        "tc1", "00000000000000000000000000000000", "000000000000000000000000",
        "", "", "", "58e2fccefa7e3061367f1d57a4e7455a");
    CheckGcmVector(
        "tc2", "00000000000000000000000000000000", "000000000000000000000000",
        "", "00000000000000000000000000000000",
        "0388dace60b6a392f328c2b971b2fe78",
        "ab6e47d42cec13bdf53a67b21257bddf");
    CheckGcmVector(
        "tc4", "feffe9928665731c6d6a8f9467308308", "cafebabefacedbaddecaf888",
        "",
        "d9313225f88406e5a55909c5aff5269a86a7a9531534f7da2e4c303d8a318a72"
        "1c3c0c95956809532fcf0e2449a6b525b16aedf5aa0de657ba637b391aafd255",
        "42831ec2217774244b7221b784d0d49ce3aa212f2c02a4e035c17e2329aca12e"
        "21d514b25466931c7d8f6a5aac84aa051ba30b396a0aac973d58e091473f5985",
        "4d5c2af327cd64a62cf35abd2ba6fab4");
    CheckGcmVector(
        "tc5", "feffe9928665731c6d6a8f9467308308", "cafebabefacedbad",
        "feedfacedeadbeeffeedfacedeadbeefabaddad2",
        "d9313225f88406e5a55909c5aff5269a86a7a9531534f7da2e4c303d8a318a72"
        "1c3c0c95956809532fcf0e2449a6b525b16aedf5aa0de657ba637b39",
        "61353b4c2806934a777ff51fa22a4755699b2a714fcdc6f83766e5f97b6c7423"
        "73806900e49f24b22b097544d4896b424989b5e1ebac0f07c23f4598",
        "3612d2e79e3b0785561be14aaca2fccb");
    CheckGcmVector(
        "tc6", "feffe9928665731c6d6a8f9467308308",
        "9313225df88406e555909c5aff5269aa6a7a9538534f7da1e4c303d2a318a728"
        "c3c0c95156809539fcf0e2429a6b525416aedbf5a0de6a57a637b39b",
        "feedfacedeadbeeffeedfacedeadbeefabaddad2",
        "d9313225f88406e5a55909c5aff5269a86a7a9531534f7da2e4c303d8a318a72"
        "1c3c0c95956809532fcf0e2449a6b525b16aedf5aa0de657ba637b39",
        "8ce24998625615b603a033aca13fb894be9112a5c3a211a8ba262a3cca7e2ca7"
        "01e4a9a4fba43c90ccdcb281d48c7c6fd62875d2aca417034c34aee5",
        "619cc5aefffe0bfa462af43c1699d050");
    CheckGcmVector(
        "tc13", "0000000000000000000000000000000000000000000000000000000000000000",
        "000000000000000000000000", "", "", "",
        "530f8afbc74536b9a963b4f1c4cb738b");
    CheckGcmVector(
        "tc14", "0000000000000000000000000000000000000000000000000000000000000000",
        "000000000000000000000000", "", "00000000000000000000000000000000",
        "cea7403d4d606b6e074ec5d3baf39d18",
        "d0d1c8a799996bf0265b98b5d48ab919");
    CheckGcmVector(
        "aes256-nist",
        "feffe9928665731c6d6a8f9467308308feffe9928665731c6d6a8f9467308308",
        "cafebabefacedbaddecaf888", "feedfacedeadbeeffeedfacedeadbeefabaddad2",
        "d9313225f88406e5a55909c5aff5269a86a7a9531534f7da2e4c303d8a318a72"
        "1c3c0c95956809532fcf0e2449a6b525b16aedf5aa0de657ba637b39",
        "522dc1f099567d07f47f37a32a84427d643a8cdcbfe5c0c97598a2bd2555d1aa"
        "8cb08e48590dbb3da7b08b1056828838c5f61e6393ba7a0abcc9f662",
        "76fc6ece0f4e1768cddf8853bb2d551b");

    // Tamper detection and failure isolation.
    u8 key[16];
    HexToBytes("feffe9928665731c6d6a8f9467308308", key, sizeof(key));
    u8 nonce[12];
    HexToBytes("cafebabefacedbaddecaf888", nonce, sizeof(nonce));
    u8 aad[20];
    HexToBytes("feedfacedeadbeeffeedfacedeadbeefabaddad2", aad, sizeof(aad));
    u8 pt[60];
    HexToBytes(
        "d9313225f88406e5a55909c5aff5269a86a7a9531534f7da2e4c303d8a318a72"
        "1c3c0c95956809532fcf0e2449a6b525b16aedf5aa0de657ba637b39",
        pt, sizeof(pt));
    Aes128Gcm gcm;
    CHECK(gcm.Init(key));
    u8 ct[64];
    u8 tag[16];
    CHECK(gcm.Seal(nonce, sizeof(nonce), aad, sizeof(aad), pt, sizeof(pt), ct,
                   tag));
    u8 untouched[64];
    for (usize i = 0; i < sizeof(untouched); ++i) {
        untouched[i] = 0xa5u;
    }
    u8 badTag[16];
    for (usize i = 0; i < 16; ++i) {
        badTag[i] = static_cast<u8>(tag[i] ^ (i == 0 ? 0x01u : 0u));
    }
    CHECK(!gcm.Open(nonce, sizeof(nonce), aad, sizeof(aad), ct, sizeof(pt),
                    badTag, untouched));
    CHECK(AllBytesEqual(untouched, 0xa5u, sizeof(untouched)));
    badTag[0] = tag[0];
    badTag[15] = static_cast<u8>(badTag[15] ^ 0x80u);
    CHECK(!gcm.Open(nonce, sizeof(nonce), aad, sizeof(aad), ct, sizeof(pt),
                    badTag, untouched));
    CHECK(AllBytesEqual(untouched, 0xa5u, sizeof(untouched)));
    u8 badCt[64];
    for (usize i = 0; i < sizeof(pt); ++i) {
        badCt[i] = ct[i];
    }
    badCt[5] = static_cast<u8>(badCt[5] ^ 0x04u);
    CHECK(!gcm.Open(nonce, sizeof(nonce), aad, sizeof(aad), badCt, sizeof(pt),
                    tag, untouched));
    CHECK(AllBytesEqual(untouched, 0xa5u, sizeof(untouched)));
    u8 badAad[20];
    for (usize i = 0; i < sizeof(aad); ++i) {
        badAad[i] = aad[i];
    }
    badAad[19] = static_cast<u8>(badAad[19] ^ 0x01u);
    CHECK(!gcm.Open(nonce, sizeof(nonce), badAad, sizeof(badAad), ct, sizeof(pt),
                    tag, untouched));
    CHECK(AllBytesEqual(untouched, 0xa5u, sizeof(untouched)));
    u8 badNonce[12];
    for (usize i = 0; i < sizeof(nonce); ++i) {
        badNonce[i] = nonce[i];
    }
    badNonce[0] = static_cast<u8>(badNonce[0] ^ 0x01u);
    CHECK(!gcm.Open(badNonce, sizeof(badNonce), aad, sizeof(aad), ct,
                    sizeof(pt), tag, untouched));
    CHECK(AllBytesEqual(untouched, 0xa5u, sizeof(untouched)));

    u8 wrongKey[16];
    for (usize i = 0; i < sizeof(wrongKey); ++i) {
        wrongKey[i] = 0;
    }
    Aes128Gcm wrongGcm;
    CHECK(wrongGcm.Init(wrongKey));
    CHECK(!wrongGcm.Open(nonce, sizeof(nonce), aad, sizeof(aad), ct,
                         sizeof(pt), tag, untouched));
    CHECK(AllBytesEqual(untouched, 0xa5u, sizeof(untouched)));

    // Argument validation.
    AesGcm generic;
    CHECK(!generic.Init(key, 15));
    CHECK(!generic.Init(key, 17));
    CHECK(!generic.Init(key, 24));
    CHECK(!generic.Init(nullptr, 16));
    CHECK(!generic.IsInitialized());
    CHECK(generic.Init(key, 16));
    CHECK(!generic.Init(key, 15));
    CHECK(!generic.IsInitialized());
    CHECK(generic.Init(key, 16));
    CHECK(!generic.Seal(nullptr, 12, nullptr, 0, nullptr, 0, nullptr, tag));
    CHECK(!generic.Seal(nonce, 0, nullptr, 0, nullptr, 0, nullptr, tag));
    CHECK(!generic.Seal(nonce, 12, nullptr, 0, nullptr, 0, nullptr, nullptr));
    CHECK(!generic.Seal(nonce, 12, nullptr, 1, nullptr, 0, nullptr, tag));
    CHECK(!generic.Seal(nonce, 12, nullptr, 0, nullptr, 1, ct, tag));
    CHECK(!generic.Seal(nonce, 12, nullptr, 0, pt, 1, nullptr, tag));
    CHECK(!generic.Open(nonce, 12, nullptr, 0, nullptr, 0, nullptr, nullptr));
    CHECK(!generic.Open(nonce, 12, nullptr, 0, nullptr, 1, tag, untouched));
    CHECK(!generic.Open(nonce, 12, nullptr, 0, ct, 1, tag, nullptr));
    CHECK(!Aes128Gcm().Seal(nonce, 12, nullptr, 0, nullptr, 0, nullptr, tag));
    Aes128Gcm badKeySize;
    CHECK(!badKeySize.Init(key, 32));
    Aes256Gcm badKeySize256;
    CHECK(!badKeySize256.Init(key, 16));
}

void TestBase64AndHex() {
    const char* encoded[] = {"", "Zg==", "Zm8=", "Zm9v", "Zm9vYg==",
                             "Zm9vYmE=", "Zm9vYmFy"};
    const char* decoded[] = {"", "f", "fo", "foo", "foob", "fooba", "foobar"};
    for (usize i = 0; i < 7; ++i) {
        usize inLen = StrLen(decoded[i]);
        usize outLen = 99;
        char buf[64];
        CHECK(Base64Encode(decoded[i], inLen, buf, sizeof(buf), &outLen));
        CHECK(outLen == StrLen(encoded[i]));
        CHECK(StrLen(encoded[i]) == outLen);
        CHECK(BytesEqual(reinterpret_cast<const u8*>(buf),
                         reinterpret_cast<const u8*>(encoded[i]), outLen));

        u8 dec[64];
        usize decLen = 99;
        CHECK(Base64Decode(encoded[i], StrLen(encoded[i]), dec, sizeof(dec),
                           &decLen));
        CHECK(decLen == inLen);
        CHECK(BytesEqual(dec, reinterpret_cast<const u8*>(decoded[i]), inLen));
    }

    u8 data[300];
    FillTestData(data, sizeof(data), 31u);
    const usize lengths[] = {0, 1, 2, 3, 4, 5, 10, 255, 300};
    for (usize li = 0; li < sizeof(lengths) / sizeof(lengths[0]); ++li) {
        usize len = lengths[li];
        char encodedBuf[512];
        usize encodedLen = 0;
        CHECK(Base64Encode(data, len, encodedBuf, sizeof(encodedBuf),
                           &encodedLen));
        CHECK(encodedLen == ((len + 2u) / 3u) * 4u);
        u8 round[300];
        usize roundLen = 0;
        CHECK(Base64Decode(encodedBuf, encodedLen, round, sizeof(round),
                           &roundLen));
        CHECK(roundLen == len);
        CHECK(BytesEqual(round, data, len));

        char urlBuf[512];
        usize urlLen = 0;
        CHECK(Base64UrlEncode(data, len, urlBuf, sizeof(urlBuf), &urlLen));
        usize expectedUrlLen = (len / 3u) * 4u;
        if (len % 3u == 1) {
            expectedUrlLen += 2;
        } else if (len % 3u == 2) {
            expectedUrlLen += 3;
        }
        CHECK(urlLen == expectedUrlLen);
        usize urlRoundLen = 0;
        CHECK(Base64UrlDecode(urlBuf, urlLen, round, sizeof(round),
                              &urlRoundLen));
        CHECK(urlRoundLen == len);
        CHECK(BytesEqual(round, data, len));

        char paddedUrl[512];
        usize paddedUrlLen = 0;
        CHECK(Base64Encode(data, len, paddedUrl, sizeof(paddedUrl),
                           &paddedUrlLen, true, true));
        CHECK(paddedUrlLen == encodedLen);
        CHECK(Base64UrlDecode(paddedUrl, paddedUrlLen, round, sizeof(round),
                              &urlRoundLen));
        CHECK(urlRoundLen == len);
        CHECK(BytesEqual(round, data, len));
    }

    char small[2];
    usize lengthProbe = 9;
    CHECK(!Base64Encode("abc", 3, small, sizeof(small), &lengthProbe));
    CHECK(lengthProbe == 0);
    CHECK(Base64Encode(nullptr, 0, nullptr, 0, &lengthProbe));
    CHECK(lengthProbe == 0);
    CHECK(!Base64Encode(nullptr, 1, small, sizeof(small), &lengthProbe));
    CHECK(!Base64Encode("abc", 3, nullptr, 4, &lengthProbe));

    const char* invalidBase64[] = {
        "Zg=", "Zg", "Zg===", "====", "A===", "Zh==", "Zm9=", "Zm9v=",
        "Z m9v", "Zm9v\n", "Zm9v!", "Zm9vYg", "A", "AA=A", "Zm9vYg==="};
    u8 out[64];
    for (usize i = 0; i < sizeof(invalidBase64) / sizeof(invalidBase64[0]); ++i) {
        usize outLen = 77;
        CHECK(!Base64Decode(invalidBase64[i], StrLen(invalidBase64[i]), out,
                            sizeof(out), &outLen));
        CHECK(outLen == 0);
    }
    usize smallOutLen = 0;
    CHECK(Base64Decode("Zm9v", 4, out, 2, &smallOutLen) == false);
    CHECK(Base64Decode(nullptr, 0, nullptr, 0, &smallOutLen));
    CHECK(!Base64Decode(nullptr, 1, out, sizeof(out), &smallOutLen));
    CHECK(!Base64Decode("Zm9v", 4, nullptr, 4, &smallOutLen));

    // Base64URL vectors and strict differences.
    u8 urlBytes[4];
    HexToBytes("fbffbf00", urlBytes, sizeof(urlBytes));
    char urlText[32];
    usize urlLen = 0;
    CHECK(Base64Encode(urlBytes, 4, urlText, sizeof(urlText), &urlLen, true,
                       true));
    CHECK(urlLen == 8);
    CHECK(BytesEqual(reinterpret_cast<const u8*>(urlText),
                     reinterpret_cast<const u8*>("-_-_AA=="), 8));
    CHECK(Base64UrlEncode(urlBytes, 4, urlText, sizeof(urlText), &urlLen));
    CHECK(urlLen == 6);
    CHECK(BytesEqual(reinterpret_cast<const u8*>(urlText),
                     reinterpret_cast<const u8*>("-_-_AA"), 6));
    u8 urlOut[16];
    usize urlOutLen = 0;
    CHECK(Base64UrlDecode("-_-_AA", 6, urlOut, sizeof(urlOut), &urlOutLen));
    CHECK(urlOutLen == 4);
    CHECK(BytesEqual(urlOut, urlBytes, 4));
    CHECK(Base64UrlDecode("-_-_AA==", 8, urlOut, sizeof(urlOut), &urlOutLen));
    CHECK(urlOutLen == 4);
    CHECK(BytesEqual(urlOut, urlBytes, 4));
    CHECK(Base64UrlDecode("AA", 2, urlOut, sizeof(urlOut), &urlOutLen));
    CHECK(urlOutLen == 1 && urlOut[0] == 0);
    CHECK(Base64UrlDecode("AA==", 4, urlOut, sizeof(urlOut), &urlOutLen));
    CHECK(urlOutLen == 1 && urlOut[0] == 0);
    CHECK(!Base64UrlDecode("AB", 2, urlOut, sizeof(urlOut), &urlOutLen));
    CHECK(!Base64UrlDecode("AB==", 4, urlOut, sizeof(urlOut), &urlOutLen));
    const char* subj = "subjects?_d=1";
    char subjUrl[32];
    CHECK(Base64UrlEncode(subj, StrLen(subj), subjUrl, sizeof(subjUrl),
                          &urlLen));
    CHECK(urlLen == 18);
    CHECK(BytesEqual(reinterpret_cast<const u8*>(subjUrl),
                     reinterpret_cast<const u8*>("c3ViamVjdHM_X2Q9MQ"), 18));
    CHECK(Base64UrlDecode(subjUrl, urlLen, urlOut, sizeof(urlOut),
                          &urlOutLen));
    CHECK(urlOutLen == StrLen(subj));
    CHECK(BytesEqual(urlOut, reinterpret_cast<const u8*>(subj), urlOutLen));
    CHECK(!Base64UrlDecode(subjUrl, urlLen, urlOut, 12, &urlOutLen));
    CHECK(!Base64UrlDecode("+/", 2, urlOut, sizeof(urlOut), &urlOutLen));
    CHECK(!Base64Decode("-_-_", 4, urlOut, sizeof(urlOut), &urlOutLen));

    // Hex codec.
    char hexText[32];
    usize hexLen = 0;
    CHECK(HexEncode("Hello", 5, hexText, sizeof(hexText), &hexLen));
    CHECK(hexLen == 10);
    CHECK(BytesEqual(reinterpret_cast<const u8*>(hexText),
                     reinterpret_cast<const u8*>("48656c6c6f"), 10));
    CHECK(HexEncode("Hello", 5, hexText, sizeof(hexText), &hexLen, true));
    CHECK(hexLen == 10);
    CHECK(BytesEqual(reinterpret_cast<const u8*>(hexText),
                     reinterpret_cast<const u8*>("48656C6C6F"), 10));
    CHECK(HexDecode("48656C6c6F", 10, out, sizeof(out), &hexLen));
    CHECK(hexLen == 5);
    CHECK(BytesEqual(out, reinterpret_cast<const u8*>("Hello"), 5));
    CHECK(HexEncode(nullptr, 0, nullptr, 0, &hexLen));
    CHECK(hexLen == 0);
    CHECK(HexDecode(nullptr, 0, nullptr, 0, &hexLen));
    CHECK(hexLen == 0);

    const char* invalidHex[] = {"4", "4g", "zz", "0x12", " 00", "00 "};
    for (usize i = 0; i < sizeof(invalidHex) / sizeof(invalidHex[0]); ++i) {
        usize badLen = 55;
        CHECK(!HexDecode(invalidHex[i], StrLen(invalidHex[i]), out, sizeof(out),
                         &badLen));
        CHECK(badLen == 0);
    }
    CHECK(!HexDecode("00", 2, out, 0, &hexLen));
    CHECK(!HexEncode("a", 1, hexText, 1, &hexLen));
    CHECK(!HexEncode(nullptr, 1, hexText, sizeof(hexText), &hexLen));
    CHECK(!HexDecode(nullptr, 2, out, sizeof(out), &hexLen));

    u8 allBytes[256];
    for (usize i = 0; i < 256; ++i) {
        allBytes[i] = static_cast<u8>(i);
    }
    char allHex[512];
    CHECK(HexEncode(allBytes, 256, allHex, sizeof(allHex), &hexLen));
    CHECK(hexLen == 512);
    u8 back[256];
    CHECK(HexDecode(allHex, hexLen, back, sizeof(back), &hexLen));
    CHECK(hexLen == 256);
    CHECK(BytesEqual(back, allBytes, 256));
}

void TestSecureRandom() {
    u8 a[64];
    u8 b[64];
    for (usize i = 0; i < sizeof(a); ++i) {
        a[i] = 0xffu;
        b[i] = 0xffu;
    }
    CHECK(SecureRandom::Fill(a, sizeof(a)));
    CHECK(SecureRandom::Bytes(b, sizeof(b)));
    CHECK(!AllBytesEqual(a, 0xffu, sizeof(a)));
    CHECK(!IsConstantBytes(a, sizeof(a)));
    CHECK(!AllBytesEqual(b, 0x00u, sizeof(b)));
    CHECK(!BytesEqual(a, b, sizeof(a)));
    CHECK(SecureRandom::Fill(nullptr, 0));
    CHECK(!SecureRandom::Fill(nullptr, 1));

    u8 one[1] = {0x00};
    bool sawDifferent = false;
    for (int i = 0; i < 16; ++i) {
        CHECK(SecureRandom::Fill(one, 1));
        if (one[0] != 0x00) {
            sawDifferent = true;
        }
    }
    CHECK(sawDifferent);

    u32 word = 0;
    u32 firstWord = 0;
    CHECK(SecureRandom::U32(&word));
    firstWord = word;
    bool wordChanged = false;
    for (int i = 0; i < 8; ++i) {
        CHECK(SecureRandom::U32(&word));
        if (word != firstWord) {
            wordChanged = true;
        }
    }
    CHECK(wordChanged);
    CHECK(!SecureRandom::U32(nullptr));
    u64 wide = 0;
    u64 firstWide = 0;
    CHECK(SecureRandom::U64(&wide));
    firstWide = wide;
    bool wideChanged = false;
    for (int i = 0; i < 8; ++i) {
        CHECK(SecureRandom::U64(&wide));
        if (wide != firstWide) {
            wideChanged = true;
        }
    }
    CHECK(wideChanged);
    CHECK(!SecureRandom::U64(nullptr));
    CHECK(SecureRandomFill(a, sizeof(a)));
}

} // namespace

int main() {
    TestConstantTime();
    TestSha256();
    TestSha512And384();
    TestHmacSha256();
    TestHmacSha512();
    TestHkdf();
    TestPbkdf2();
    TestBlake2();
    TestChaCha20();
    TestPoly1305();
    TestChaCha20Poly1305();
    TestAesBlockAndCtr();
    TestAesGcm();
    TestBase64AndHex();
    TestSecureRandom();
    std::printf("CryptoTest: %d checks passed\n", gChecks);
    return 0;
}
