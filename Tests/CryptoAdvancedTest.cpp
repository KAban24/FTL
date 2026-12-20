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

usize HexToBytes(const char* hex, u8* out, usize cap) {
    usize len = 0;
    CHECK(HexDecode(hex, StrLen(hex), out, cap, &len));
    return len;
}

void CheckHex(const u8* actual, usize actualLen, const char* expectedHex) {
    u8 expected[512];
    usize expectedLen = HexToBytes(expectedHex, expected, sizeof(expected));
    CHECK(expectedLen == actualLen);
    CHECK(BytesEqual(actual, expected, actualLen));
}

void FillPattern251(u8* data, usize len) {
    for (usize i = 0; i < len; ++i) {
        data[i] = static_cast<u8>(i % 251u);
    }
}

void FillSequential(u8* data, usize len) {
    for (usize i = 0; i < len; ++i) {
        data[i] = static_cast<u8>(i);
    }
}

void FillLcg(u8* data, usize len, u32 seed) {
    u32 state = seed != 0 ? seed : 1u;
    for (usize i = 0; i < len; ++i) {
        state = static_cast<u32>(state * 1664525u + 1013904223u);
        data[i] = static_cast<u8>(state >> 24);
    }
}

// ---------------------------------------------------------------------------
// SipHash-2-4 and SipHash-1-3

void TestSipHash() {
    u8 key[16];
    u8 message[64];
    FillSequential(key, sizeof(key));
    FillSequential(message, sizeof(message));

    struct SipVector {
        usize len;
        const char* tag;
    };
    // Official SipHash-2-4 vectors (veorq/SipHash vectors.h): key 00..0f,
    // message bytes 00 01 02 ...
    const SipVector vectors24[] = {
        {0, "310e0edd47db6f72"},
        {1, "fd67dc93c539f874"},
        {2, "5a4fa9d909806c0d"},
        {3, "2d7efbd796666785"},
        {7, "37d1018bf50002ab"},
        {8, "6224939a79f5f593"},
        {9, "b0e4a90bdf82009e"},
        {15, "e545be4961ca29a1"},
        {16, "db9bc2577fcc2a3f"},
        {31, "42c341d8fa92d832"},
        {32, "ce7cf2722f512771"},
        {63, "724506eb4c328a95"}
    };
    for (usize i = 0; i < sizeof(vectors24) / sizeof(vectors24[0]); ++i) {
        usize len = vectors24[i].len;
        u8 tag[8];
        CHECK(SipHash24::Compute(key, sizeof(key), message, len, tag));
        CheckHex(tag, sizeof(tag), vectors24[i].tag);
        CHECK(SipHash24Verify(key, sizeof(key), message, len, tag));
        tag[7] = static_cast<u8>(tag[7] ^ 0x01u);
        CHECK(!SipHash24Verify(key, sizeof(key), message, len, tag));
        CHECK(!SipHashVerify(tag, reinterpret_cast<const u8*>(
                                      "0000000000000000"),
                             8));

        SipHash24 stream;
        CHECK(stream.Init(key, sizeof(key)));
        usize first = len / 3;
        usize second = len - first;
        CHECK(stream.Update(message, first));
        CHECK(stream.Update(message + first, second));
        u8 streamTag[8];
        CHECK(stream.Final(streamTag));
        CHECK(!stream.Update(message, 1));
        CheckHex(streamTag, sizeof(streamTag), vectors24[i].tag);
        stream.Reset();
        CHECK(stream.Update(message, len));
        CHECK(stream.Final(streamTag));
        CheckHex(streamTag, sizeof(streamTag), vectors24[i].tag);
    }

    // SipHash-1-3 vectors generated with the reference siphash.c
    // compiled with -DcROUNDS=1 -DdROUNDS=3 (same key/message pattern).
    const SipVector vectors13[] = {
        {0, "dcc40f055801acab"},
        {1, "93ca577df39bf4c9"},
        {2, "4dd4c74d029bcb82"},
        {7, "4011b19b987d92d3"},
        {8, "8e9a298d11959036"},
        {9, "e43d066cb38ea425"},
        {15, "5699512a6dd820d3"},
        {16, "668b907d1add4fcc"},
        {32, "0db6a7166c7b1581"},
        {63, "a8b3bbb76290199d"}
    };
    for (usize i = 0; i < sizeof(vectors13) / sizeof(vectors13[0]); ++i) {
        usize len = vectors13[i].len;
        u8 tag[8];
        CHECK(SipHash13::Compute(key, sizeof(key), message, len, tag));
        CheckHex(tag, sizeof(tag), vectors13[i].tag);
        CHECK(SipHash13Verify(key, sizeof(key), message, len, tag));
        SipHash13 stream;
        CHECK(stream.Init(key, sizeof(key)));
        for (usize pos = 0; pos < len; ++pos) {
            CHECK(stream.Update(message + pos, 1));
        }
        u8 streamTag[8];
        CHECK(stream.Final(streamTag));
        CheckHex(streamTag, sizeof(streamTag), vectors13[i].tag);
    }

    u8 tag24[8];
    u8 tag13[8];
    CHECK(SipHash24::Compute(key, 16, message, 37, tag24));
    CHECK(SipHash13::Compute(key, 16, message, 37, tag13));
    CHECK(!BytesEqual(tag24, tag13, 8));

    // Unaligned message buffer.
    u8 unaligned[65];
    for (usize i = 0; i < 64; ++i) {
        unaligned[i + 1] = message[i];
    }
    CHECK(SipHash24::Compute(key, 16, unaligned + 1, 64, tag24));
    u8 expected[8];
    CHECK(SipHash24::Compute(key, 16, message, 64, expected));
    CHECK(BytesEqual(tag24, expected, 8));

    // Invalid parameters and misuse.
    CHECK(!SipHash24::Compute(nullptr, 16, message, 8, tag24));
    CHECK(!SipHash24::Compute(key, 15, message, 8, tag24));
    CHECK(!SipHash24::Compute(key, 16, message, 8, nullptr));
    CHECK(!SipHash24::Compute(key, 16, nullptr, 1, tag24));
    SipHash24 bad;
    CHECK(!bad.Init(nullptr, 16));
    CHECK(!bad.Init(key, 8));
    CHECK(!bad.Update(message, 1));
    CHECK(!bad.Final(tag24));
    CHECK(!SipHashVerify(nullptr, expected, 8));
    CHECK(!SipHashVerify(tag24, expected, 0));
}

// ---------------------------------------------------------------------------
// SHA-3 / SHAKE / HMAC-SHA3

void TestSha3AndShake() {
    u8 digest[64];

    CHECK(Sha3_224::kDigestSize == 28);
    CHECK(Sha3_256::kDigestSize == 32);
    CHECK(Sha3_384::kDigestSize == 48);
    CHECK(Sha3_512::kDigestSize == 64);

    // FIPS 202 known answers: empty and "abc".
    CHECK(Sha3_224::Compute("", 0, digest));
    CheckHex(digest, 28,
             "6b4e03423667dbb73b6e15454f0eb1abd4597f9a1b078e3f5b5a6bc7");
    CHECK(Sha3_256::Compute("", 0, digest));
    CheckHex(digest, 32,
             "a7ffc6f8bf1ed76651c14756a061d662f580ff4de43b49fa82d80a4b80f8434a");
    CHECK(Sha3_384::Compute("", 0, digest));
    CheckHex(digest, 48,
             "0c63a75b845e4f7d01107d852e4c2485c51a50aaaa94fc61995e71bbee983a2a"
             "c3713831264adb47fb6bd1e058d5f004");
    CHECK(Sha3_512::Compute("", 0, digest));
    CheckHex(digest, 64,
             "a69f73cca23a9ac5c8b567dc185a756e97c982164fe25859e0d1dcc1475c80a6"
             "15b2123af1f5f94c11e3e9402c3ac558f500199d95b6d3e301758586281dcd26");

    CHECK(Sha3_224::Compute("abc", 3, digest));
    CheckHex(digest, 28,
             "e642824c3f8cf24ad09234ee7d3c766fc9a3a5168d0c94ad73b46fdf");
    CHECK(Sha3_256::Compute("abc", 3, digest));
    CheckHex(digest, 32,
             "3a985da74fe225b2045c172d6bd390bd855f086e3e9d525b46bfe24511431532");
    CHECK(Sha3_384::Compute("abc", 3, digest));
    CheckHex(digest, 48,
             "ec01498288516fc926459f58e2c6ad8df9b473cb0fc08c2596da7cf0e49be4b2"
             "98d88cea927ac7f539f1edf228376d25");
    CHECK(Sha3_512::Compute("abc", 3, digest));
    CheckHex(digest, 64,
             "b751850b1a57168a5693cd924b6b096e08f621827444f70d884f5d0240d2712e"
             "10e116e9192af3c91a7ec57647e3934057340b4cf408d5a56592f8274eec53f0");

    const char* msg448 =
        "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    usize len448 = StrLen(msg448);
    CHECK(Sha3_256::Compute(msg448, len448, digest));
    CheckHex(digest, 32,
             "41c0dba2a9d6240849100376a8235e2c82e1b9998a999e21db32dd97496d3376");
    CHECK(Sha3_512::Compute(msg448, len448, digest));
    CheckHex(digest, 64,
             "04a371e84ecfb5b8b77cb48610fca8182dd457ce6f326a0fd3d7ec2f1e91636d"
             "ee691fbe0c985302ba1b0d8dc78c086346b533b49c030d99a27daf1139d6e75e");

    const char* msg896 =
        "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmno"
        "ijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu";
    usize len896 = StrLen(msg896);
    CHECK(Sha3_256::Compute(msg896, len896, digest));
    CheckHex(digest, 32,
             "916f6061fe879741ca6469b43971dfdb28b1a32dc36cb3254e812be27aad1d18");
    CHECK(Sha3_512::Compute(msg896, len896, digest));
    CheckHex(digest, 64,
             "afebb2ef542e6579c50cad06d2e578f9f8dd6881d7dc824d26360feebf18a4fa"
             "73e3261122948efcfd492e74e82e2189ed0fb440d187f382270cb455f21dd185");

    // Streaming, byte-at-a-time, reset and misuse.
    Sha3_256 s256;
    for (usize i = 0; i < len896; ++i) {
        CHECK(s256.Update(msg896 + i, 1));
    }
    CHECK(s256.Final(digest));
    CheckHex(digest, 32,
             "916f6061fe879741ca6469b43971dfdb28b1a32dc36cb3254e812be27aad1d18");
    CHECK(!s256.Update("x", 1));
    CHECK(!s256.Final(digest));
    s256.Reset();
    CHECK(s256.Update(msg896, 100));
    CHECK(s256.Update(msg896 + 100, len896 - 100));
    CHECK(s256.Final(digest));
    CheckHex(digest, 32,
             "916f6061fe879741ca6469b43971dfdb28b1a32dc36cb3254e812be27aad1d18");
    CHECK(!Sha3_256::Compute(msg896, len896, nullptr));
    CHECK(!s256.Update(nullptr, 1));

    // Messages whose length is an exact multiple of the sponge rate.
    u8 rateMsg[272];
    for (usize i = 0; i < sizeof(rateMsg); ++i) {
        rateMsg[i] = static_cast<u8>('a');
    }
    CHECK(Sha3_224::Compute(rateMsg, 144, digest));
    CheckHex(digest, 28,
             "f9019111996dcf160e284e320fd6d8825cabcd41a5ffdc4c5e9d64b6");
    CHECK(Sha3_256::Compute(rateMsg, 136, digest));
    CheckHex(digest, 32,
             "3fc5559f14db8e453a0a3091edbd2bc25e11528d81c66fa570a4efdcc2695ee1");
    CHECK(Sha3_384::Compute(rateMsg, 104, digest));
    CheckHex(digest, 48,
             "3a4f3b6284e571238884e95655e8c8a60e068e4059a9734abc08823a900d1615"
             "92860243f00619ae699a29092ed91a16");
    CHECK(Sha3_512::Compute(rateMsg, 72, digest));
    CheckHex(digest, 64,
             "a8ae722a78e10cbbc413886c02eb5b369a03f6560084aff566bd597bb7ad8c1c"
             "cd86e81296852359bf2faddb5153c0a7445722987875e74287adac21adebe952");
    CHECK(Sha3_256::Compute(rateMsg, 272, digest));
    CheckHex(digest, 32,
             "a490357b9b3fb39d0a89a117734e5b020b1f33c7bf3fa3575c396425432003d3");
    Sha3_256 rateStream;
    for (usize i = 0; i < 272; ++i) {
        CHECK(rateStream.Update(rateMsg + i, 1));
    }
    CHECK(rateStream.Final(digest));
    CheckHex(digest, 32,
             "a490357b9b3fb39d0a89a117734e5b020b1f33c7bf3fa3575c396425432003d3");
    u8 rateXof[64];
    CHECK(Shake128Xof(rateMsg, 168, rateXof, 32));
    CheckHex(rateXof, 32,
             "c22e11586c22b713bde373fce93314d76829de2c21d940a28eb659b8dec953a2");
    CHECK(Shake256Xof(rateMsg, 136, rateXof, 64));
    CheckHex(rateXof, 64,
             "8fcc5a08f0a1f6827c9cf64ee8d16e0443106359ca6c8efd230759256f44996a"
             "703c7fa566b8308f7050f4c717418c5ef75f512d1ba01f4f1ff5984e1bc89efd");
    u8 rateHmacKey[20];
    for (usize i = 0; i < sizeof(rateHmacKey); ++i) {
        rateHmacKey[i] = 0x0bu;
    }
    CHECK(HmacSha3_256::Compute(rateHmacKey, sizeof(rateHmacKey), nullptr, 0,
                                digest));
    CheckHex(digest, 32,
             "b55e797f7ee8110da3217be6b2a033b242a7d4e0bf0ca42bcafe3706fb519556");

    // Unaligned input pointer.
    u8 unaligned[64];
    for (usize i = 0; i < 63; ++i) {
        unaligned[i + 1] = static_cast<u8>(i);
    }
    u8 aligned[63];
    FillSequential(aligned, sizeof(aligned));
    CHECK(Sha3_256::Compute(aligned, 63, digest));
    u8 digestUnaligned[32];
    CHECK(Sha3_256::Compute(unaligned + 1, 63, digestUnaligned));
    CHECK(BytesEqual(digest, digestUnaligned, 32));

    // SHAKE128/SHAKE256 known answers.
    u8 xof[256];
    u8 xofStream[256];
    CHECK(Shake128Xof("", 0, xof, 32));
    CheckHex(xof, 32,
             "7f9c2ba4e88f827d616045507605853ed73b8093f6efbc88eb1a6eacfa66ef26");
    CHECK(Shake256Xof("", 0, xof, 64));
    CheckHex(xof, 64,
             "46b9dd2b0ba88d13233b3feb743eeb243fcd52ea62b81b82b50c27646ed5762f"
             "d75dc4ddd8c0f200cb05019d67b592f6fc821c49479ab48640292eacb3b7c4be");
    CHECK(Shake128Xof("abc", 3, xof, 32));
    CheckHex(xof, 32,
             "5881092dd818bf5cf8a3ddb793fbcba74097d5c526a6d35f97b83351940f2cc8");
    CHECK(Shake256Xof("abc", 3, xof, 64));
    CheckHex(xof, 64,
             "483366601360a8771c6863080cc4114d8db44530f8f1e1ee4f94ea37e78b5739"
             "d5a15bef186a5386c75744c0527e1faa9f8726e462a12a4feb06bd8801e751e4");

    Shake128 shake128;
    CHECK(shake128.Update("abc", 3));
    CHECK(shake128.Finalize());
    CHECK(!shake128.Finalize());
    CHECK(!shake128.Update("x", 1));
    const usize shakeChunks[] = {1, 7, 13, 3, 40, 100, 92};
    usize offset = 0;
    for (usize i = 0; i < sizeof(shakeChunks) / sizeof(shakeChunks[0]); ++i) {
        usize chunk = shakeChunks[i];
        CHECK(shake128.Squeeze(xofStream + offset, chunk));
        offset += chunk;
    }
    CHECK(offset == 256);
    CHECK(Shake128Xof("abc", 3, xof, 256));
    CHECK(BytesEqual(xof, xofStream, 256));

    Shake256 shake256;
    CHECK(shake256.Update("abc", 3));
    CHECK(shake256.Final(xofStream, 64));
    CHECK(shake256.Squeeze(xofStream + 64, 64));
    CHECK(Shake256Xof("abc", 3, xof, 128));
    CHECK(BytesEqual(xof, xofStream, 128));
    CHECK(!Shake128Xof("", 0, nullptr, 1));
    CHECK(Shake128Xof("", 0, xof, 16));

    // HMAC-SHA3 (key 0x0b * 20, message "Hi There").
    u8 hmacKey[20];
    for (usize i = 0; i < sizeof(hmacKey); ++i) {
        hmacKey[i] = 0x0bu;
    }
    CHECK(HmacSha3_224::Compute(hmacKey, 20, "Hi There", 8, digest));
    CheckHex(digest, 28,
             "3b16546bbc7be2706a031dcafd56373d9884367641d8c59af3c860f7");
    CHECK(HmacSha3_256::Compute(hmacKey, 20, "Hi There", 8, digest));
    CheckHex(digest, 32,
             "ba85192310dffa96e2a3a40e69774351140bb7185e1202cdcc917589f95e16bb");
    CHECK(HmacSha3_384::Compute(hmacKey, 20, "Hi There", 8, digest));
    CheckHex(digest, 48,
             "68d2dcf7fd4ddd0a2240c8a437305f61fb7334cfb5d0226e1bc27dc10a2e723a"
             "20d370b47743130e26ac7e3d532886bd");
    CHECK(HmacSha3_512::Compute(hmacKey, 20, "Hi There", 8, digest));
    CheckHex(digest, 64,
             "eb3fbd4b2eaab8f5c504bd3a41465aacec15770a7cabac531e482f860b5ec7ba"
             "47ccb2c6f2afce8f88d22b6dc61380f23a668fd3888bb80537c0a0b86407689e");

    u8 longKey[131];
    for (usize i = 0; i < sizeof(longKey); ++i) {
        longKey[i] = 0xaau;
    }
    const char* longMsg = "Test Using Larger Than Block-Size Key - Hash Key First";
    CHECK(HmacSha3_256::Compute(longKey, sizeof(longKey), longMsg,
                                StrLen(longMsg), digest));
    CheckHex(digest, 32,
             "ed73a374b96c005235f948032f09674a58c0ce555cfc1f223b02356560312c3b");
    HmacSha3_256 hmacStream;
    CHECK(hmacStream.Init(hmacKey, sizeof(hmacKey)));
    CHECK(hmacStream.Update("Hi ", 3));
    CHECK(hmacStream.Update("There", 5));
    CHECK(hmacStream.Final(digest));
    CheckHex(digest, 32,
             "ba85192310dffa96e2a3a40e69774351140bb7185e1202cdcc917589f95e16bb");
    hmacStream.Reset();
    CHECK(hmacStream.Update("Hi There", 8));
    CHECK(hmacStream.Final(digest));
    CheckHex(digest, 32,
             "ba85192310dffa96e2a3a40e69774351140bb7185e1202cdcc917589f95e16bb");
    CHECK(!HmacSha3_256::Compute(nullptr, 1, "x", 1, digest));
    CHECK(!HmacSha3_256::Compute(hmacKey, 20, "x", 1, nullptr));
}

// ---------------------------------------------------------------------------
// BLAKE3

void TestBlake3() {
    static const char* kKeyString = "whats the Elvish word for friend";
    static const char* kContext =
        "BLAKE3 2019-12-27 16:29:52 test vectors context";
    u8 input[10000];
    FillPattern251(input, sizeof(input));
    u8 out[32];
    u8 out64[64];
    CHECK(Blake3Hash("abc", 3, out));
    CheckHex(out, 32,
             "6437b3ac38465133ffb63b75273a8db548c558465d79db03fd359c6cd5bd9d85");
    CHECK(Blake3Hash("abc", 3, out64, 64));
    CheckHex(out64, 64,
             "6437b3ac38465133ffb63b75273a8db548c558465d79db03fd359c6cd5bd9d85"
             "1fb250ae7393f5d02813b65d521a0d492d9ba09cf7ce7f4cffd900f23374bf0b");

    struct Blake3Vector {
        usize len;
        const char* hash;
        const char* keyed;
        const char* derive;
    };
    // Official BLAKE3 test vectors (test_vectors.json), first 32 bytes.
    const Blake3Vector vectors[] = {
        {0, "af1349b9f5f9a1a6a0404dea36dcc9499bcb25c9adc112b7cc9a93cae41f3262",
         "92b2b75604ed3c761f9d6f62392c8a9227ad0ea3f09573e783f1498a4ed60d26",
         "2cc39783c223154fea8dfb7c1b1660f2ac2dcbd1c1de8277b0b0dd39b7e50d7d"},
        {1, "2d3adedff11b61f14c886e35afa036736dcd87a74d27b5c1510225d0f592e213",
         "6d7878dfff2f485635d39013278ae14f1454b8c0a3a2d34bc1ab38228a80c95b",
         "b3e2e340a117a499c6cf2398a19ee0d29cca2bb7404c73063382693bf66cb06c"},
        {2, "7b7015bb92cf0b318037702a6cdd81dee41224f734684c2c122cd6359cb1ee63",
         "5392ddae0e0a69d5f40160462cbd9bd889375082ff224ac9c758802b7a6fd20a",
         "1f166565a7df0098ee65922d7fea425fb18b9943f19d6161e2d17939356168e6"},
        {63, "e9bc37a594daad83be9470df7f7b3798297c3d834ce80ba85d6e207627b7db7b",
         "bb1eb5d4afa793c1ebdd9fb08def6c36d10096986ae0cfe148cd101170ce37ae",
         "b6451e30b953c206e34644c6803724e9d2725e0893039cfc49584f991f451af3"},
        {64, "4eed7141ea4a5cd4b788606bd23f46e212af9cacebacdc7d1f4c6dc7f2511b98",
         "ba8ced36f327700d213f120b1a207a3b8c04330528586f414d09f2f7d9ccb7e6",
         "a5c4a7053fa86b64746d4bb688d06ad1f02a18fce9afd3e818fefaa7126bf73e"},
        {65, "de1e5fa0be70df6d2be8fffd0e99ceaa8eb6e8c93a63f2d8d1c30ecb6b263dee",
         "c0a4edefa2d2accb9277c371ac12fcdbb52988a86edc54f0716e1591b4326e72",
         "51fd05c3c1cfbc8ed67d139ad76f5cf8236cd2acd26627a30c104dfd9d3ff8a8"},
        {1023, "10108970eeda3eb932baac1428c7a2163b0e924c9a9e25b35bba72b28f70bd11",
         "c951ecdf03288d0fcc96ee3413563d8a6d3589547f2c2fb36d9786470f1b9d6e",
         "74a16c1c3d44368a86e1ca6df64be6a2f64cce8f09220787450722d85725dea5"},
        {1024, "42214739f095a406f3fc83deb889744ac00df831c10daa55189b5d121c855af7",
         "75c46f6f3d9eb4f55ecaaee480db732e6c2105546f1e675003687c31719c7ba4",
         "7356cd7720d5b66b6d0697eb3177d9f8d73a4a5c5e968896eb6a689684302706"},
        {1025, "d00278ae47eb27b34faecf67b4fe263f82d5412916c1ffd97c8cb7fb814b8444",
         "357dc55de0c7e382c900fd6e320acc04146be01db6a8ce7210b7189bd664ea69",
         "effaa245f065fbf82ac186839a249707c3bddf6d3fdda22d1b95a3c970379bcb"},
        {2048, "e776b6028c7cd22a4d0ba182a8bf62205d2ef576467e838ed6f2529b85fba24a",
         "879cf1fa2ea0e79126cb1063617a05b6ad9d0b696d0d757cf053439f60a99dd1",
         "7b2945cb4fef70885cc5d78a87bf6f6207dd901ff239201351ffac04e1088a23"}
    };
    for (usize i = 0; i < sizeof(vectors) / sizeof(vectors[0]); ++i) {
        usize len = vectors[i].len;
        CHECK(Blake3Hash(input, len, out));
        CheckHex(out, 32, vectors[i].hash);
        CHECK(Blake3KeyedHash(kKeyString, StrLen(kKeyString), input, len, out));
        CheckHex(out, 32, vectors[i].keyed);
        CHECK(Blake3DeriveKey(kContext, StrLen(kContext), input, len, out));
        CheckHex(out, 32, vectors[i].derive);
    }

    // Extended 131-byte XOF known answers for empty input.
    u8 xof[160];
    CHECK(Blake3Hash(input, 0, xof, 131));
    CheckHex(xof, 131,
             "af1349b9f5f9a1a6a0404dea36dcc9499bcb25c9adc112b7cc9a93cae41f3262"
             "e00f03e7b69af26b7faaf09fcd333050338ddfe085b8cc869ca98b206c08243a"
             "26f5487789e8f660afe6c99ef9e0c52b92e7393024a80459cf91f476f9ffdbda"
             "7001c22e159b402631f277ca96f2defdf1078282314e763699a31c5363165421c"
             "ce14d");
    CHECK(Blake3KeyedHash(kKeyString, StrLen(kKeyString), input, 0, xof, 131));
    CheckHex(xof, 131,
             "92b2b75604ed3c761f9d6f62392c8a9227ad0ea3f09573e783f1498a4ed60d26"
             "b18171a2f22a4b94822c701f107153dba24918c4bae4d2945c20ece13387627d"
             "3b73cbf97b797d5e59948c7ef788f54372df45e45e4293c7dc18c1d41144a975"
             "8be58960856be1eabbe22c2653190de560ca3b2ac4aa692a9210694254c371e8"
             "51bc8f");
    CHECK(Blake3DeriveKey(kContext, StrLen(kContext), input, 0, xof, 131));
    CheckHex(xof, 131,
             "2cc39783c223154fea8dfb7c1b1660f2ac2dcbd1c1de8277b0b0dd39b7e50d7d"
             "905630c8be290dfcf3e6842f13bddd573c098c3f17361f1f206b8cad9d088aa4"
             "a3f746752c6b0ce6a83b0da81d59649257cdf8eb3e9f7d4998e41021fac119de"
             "efb896224ac99f860011f73609e6e0e4540f93b273e56547dfd3aa1a035ba668"
             "9d89a0");
    CHECK(Blake3Hash(input, 2048, xof, 131));
    CheckHex(xof, 131,
             "e776b6028c7cd22a4d0ba182a8bf62205d2ef576467e838ed6f2529b85fba24a"
             "9a60bf80001410ec9eea6698cd537939fad4749edd484cb541aced55cd9bf547"
             "64d063f23f6f1e32e12958ba5cfeb1bf618ad094266d4fc3c968c2088f677454"
             "c288c67ba0dba337b9d91c7e1ba586dc9a5bc2d5e90c14f53a8863ac75655461"
             "cea8f9");

    // Streaming BLAKE3 with odd chunk sizes and byte-at-a-time updates.
    Blake3 hasher;
    CHECK(hasher.Update(input, 1));
    CHECK(hasher.Update(input + 1, 64));
    CHECK(hasher.Update(input + 65, 1000));
    CHECK(hasher.Update(input + 1065, 983));
    CHECK(hasher.Final(xof, 131));
    CheckHex(xof, 131,
             "e776b6028c7cd22a4d0ba182a8bf62205d2ef576467e838ed6f2529b85fba24a"
             "9a60bf80001410ec9eea6698cd537939fad4749edd484cb541aced55cd9bf547"
             "64d063f23f6f1e32e12958ba5cfeb1bf618ad094266d4fc3c968c2088f677454"
             "c288c67ba0dba337b9d91c7e1ba586dc9a5bc2d5e90c14f53a8863ac75655461"
             "cea8f9");
    CHECK(!hasher.Update(input, 1));
    CHECK(!hasher.Final(xof, 32));

    Blake3 keyedStream;
    CHECK(keyedStream.InitKeyed(kKeyString, StrLen(kKeyString)));
    for (usize i = 0; i < 2048; ++i) {
        CHECK(keyedStream.Update(input + i, 1));
    }
    CHECK(keyedStream.Final(xof, 32));
    CheckHex(xof, 32,
             "879cf1fa2ea0e79126cb1063617a05b6ad9d0b696d0d757cf053439f60a99dd1");
    keyedStream.Reset();
    CHECK(keyedStream.Update(input, 2048));
    CHECK(keyedStream.Final(xof, 32));
    CheckHex(xof, 32,
             "879cf1fa2ea0e79126cb1063617a05b6ad9d0b696d0d757cf053439f60a99dd1");

    Blake3 deriveStream;
    CHECK(deriveStream.InitDeriveKey(kContext, StrLen(kContext)));
    for (usize pos = 0; pos < 1024; pos += 7) {
        usize take = 1024 - pos < 7 ? 1024 - pos : 7;
        CHECK(deriveStream.Update(input + pos, take));
    }
    CHECK(deriveStream.Update(input + 1024, 1024));
    CHECK(deriveStream.Final(xof, 32));
    CheckHex(xof, 32,
             "7b2945cb4fef70885cc5d78a87bf6f6207dd901ff239201351ffac04e1088a23");

    // Large input consistency: one-shot vs incremental chunks.
    u8 oneShot[32];
    u8 incremental[32];
    CHECK(Blake3Hash(input, 10000, oneShot));
    Blake3 large;
    usize pos = 0;
    const usize chunkSizes[] = {1, 3, 17, 64, 65, 1024, 1000, 2049, 333, 500};
    usize ci = 0;
    while (pos < 10000) {
        usize chunk = chunkSizes[ci % (sizeof(chunkSizes) /
                                      sizeof(chunkSizes[0]))];
        ++ci;
        if (chunk > 10000 - pos) {
            chunk = 10000 - pos;
        }
        CHECK(large.Update(input + pos, chunk));
        pos += chunk;
    }
    CHECK(large.Final(incremental, 32));
    CHECK(BytesEqual(oneShot, incremental, 32));

    // Unaligned message pointer.
    u8 unaligned[10001];
    for (usize i = 0; i < 10000; ++i) {
        unaligned[i + 1] = input[i];
    }
    CHECK(Blake3Hash(unaligned + 1, 10000, incremental));
    CHECK(BytesEqual(oneShot, incremental, 32));

    // Failed InitKeyed/InitDeriveKey must invalidate any prior state.
    Blake3 failedInit;
    CHECK(failedInit.Update(input, 16));
    CHECK(!failedInit.InitKeyed(nullptr, 32));
    CHECK(!failedInit.IsInitialized());
    CHECK(!failedInit.Update(input, 16));
    CHECK(!failedInit.Final(out, 32));
    failedInit.Reset();
    CHECK(!failedInit.Update(input, 16));
    CHECK(!failedInit.Final(out, 32));
    CHECK(failedInit.Init());
    CHECK(failedInit.Update(input, 16));
    CHECK(failedInit.Final(out, 32));
    CHECK(!failedInit.InitKeyed(kKeyString, 31));
    CHECK(!failedInit.Update(input, 16));
    CHECK(!failedInit.Final(out, 32));
    CHECK(!failedInit.InitDeriveKey(nullptr, 1));
    CHECK(!failedInit.Update(input, 16));
    CHECK(!failedInit.Final(out, 32));
    CHECK(failedInit.InitKeyed(kKeyString, StrLen(kKeyString)));
    CHECK(failedInit.Update(input, 0));
    CHECK(failedInit.Final(out, 32));
    CheckHex(out, 32,
             "92b2b75604ed3c761f9d6f62392c8a9227ad0ea3f09573e783f1498a4ed60d26");
    // Keyed/derive static helpers: failure paths and KAT after failure.
    CHECK(!Blake3::HashKeyed(nullptr, 32, input, 1, out));
    CHECK(!Blake3::HashKeyed(kKeyString, 31, input, 1, out));
    CHECK(!Blake3::HashKeyed(kKeyString, StrLen(kKeyString), nullptr, 1, out));
    CHECK(!Blake3::HashKeyed(kKeyString, StrLen(kKeyString), input, 1,
                             nullptr));
    CHECK(!Blake3::HashDeriveKey(nullptr, 1, input, 1, out));
    CHECK(!Blake3::HashDeriveKey(kContext, StrLen(kContext), nullptr, 1, out));
    CHECK(!Blake3::HashDeriveKey(kContext, StrLen(kContext), input, 1,
                                 nullptr));
    CHECK(Blake3KeyedHash(kKeyString, StrLen(kKeyString), input, 2048, out));
    CheckHex(out, 32,
             "879cf1fa2ea0e79126cb1063617a05b6ad9d0b696d0d757cf053439f60a99dd1");

    // Invalid parameters and misuse.
    CHECK(!Blake3::Hash(input, 1, nullptr));
    CHECK(!Blake3::Hash(nullptr, 1, out));
    Blake3 bad;
    CHECK(!bad.InitKeyed(nullptr, 32));
    CHECK(!bad.InitKeyed(kKeyString, 31));
    CHECK(!bad.InitDeriveKey(nullptr, 4));
    CHECK(!bad.Update(input, 1));
    CHECK(!bad.Final(out));
    CHECK(!Blake3::HashKeyed(kKeyString, 32, input, 1, nullptr));
    CHECK(!Blake3::HashDeriveKey(kContext, StrLen(kContext), input, 1,
                                 nullptr));
    // Keyed mode must differ from unkeyed output.
    u8 unkeyed[32];
    CHECK(Blake3Hash(input, 128, unkeyed));
    CHECK(Blake3KeyedHash(kKeyString, StrLen(kKeyString), input, 128, out));
    CHECK(!BytesEqual(unkeyed, out, 32));
}

// ---------------------------------------------------------------------------
// XChaCha20 / XChaCha20-Poly1305

void TestXChaCha20() {
    u8 key[32];
    FillSequential(key, sizeof(key));
    u8 subkey[32];
    u8 hNonce[16];
    HexToBytes("000000090000004a0000000031415927", hNonce, sizeof(hNonce));
    CHECK(HChaCha20(key, hNonce, subkey));
    CheckHex(subkey, 32,
             "82413b4227b27bfed30e42508a877d73a0f9e4d58a74a853c12ec41326d3ecdc");
    CHECK(!HChaCha20(nullptr, hNonce, subkey));
    CHECK(!HChaCha20(key, nullptr, subkey));
    CHECK(!HChaCha20(key, hNonce, nullptr));

    // Draft-irtf-cfrg-xchacha test vectors A.2.1 / A.2.2.
    u8 streamKey[32];
    for (usize i = 0; i < 32; ++i) {
        streamKey[i] = static_cast<u8>(0x80u + i);
    }
    u8 streamNonce[24];
    HexToBytes("404142434445464748494a4b4c4d4e4f5051525354555658", streamNonce,
               sizeof(streamNonce));
    u8 keystream[64];
    CHECK(XChaCha20Block(streamKey, streamNonce, 0, keystream));
    CheckHex(keystream, 64,
             "1131ce9a2a20ae0d67c8935c7789fa1025c9e5bb720fb96f11354fb97af0bd9a"
             "adec0863ba60cac8582c48f86cdfc48edd46a48642c5de62ccf11c7b21bf337d");
    CHECK(XChaCha20Block(streamKey, streamNonce, 1, keystream));
    CheckHex(keystream, 64,
             "29624b4b1b140ace53740e405b2168540fd7d630c1f536fecd722fc3cddba7f4"
             "cca98cf9e47e5e64d115450f9b125b54449ff76141ca620a1f9cfcab2a1a8a25");

    // Draft appendix A.3.2.1 full XChaCha20 stream vector (counter = 0).
    static const char* kStreamPlainHex =
        "5468652064686f6c65202870726f6e6f756e6365642022646f6c652229206973"
        "20616c736f206b6e6f776e2061732074686520417369617469632077696c6420"
        "646f672c2072656420646f672c20616e642077686973746c696e6720646f672e"
        "2049742069732061626f7574207468652073697a65206f662061204765726d61"
        "6e20736865706865726420627574206c6f6f6b73206d6f7265206c696b652061"
        "206c6f6e672d6c656767656420666f782e205468697320686967686c7920656c"
        "757369766520616e6420736b696c6c6564206a756d70657220697320636c6173"
        "736966696564207769746820776f6c7665732c20636f796f7465732c206a6163"
        "6b616c732c20616e6420666f78657320696e20746865207461786f6e6f6d6963"
        "2066616d696c792043616e696461652e";
    static const char* kStreamCipherHex =
        "4559abba4e48c16102e8bb2c05e6947f50a786de162f9b0b7e592a9b53d0d4e9"
        "8d8d6410d540a1a6375b26d80dace4fab52384c731acbf16a5923c0c48d3575d"
        "4d0d2c673b666faa731061277701093a6bf7a158a8864292a41c48e3a9b4c0da"
        "ece0f8d98d0d7e05b37a307bbb66333164ec9e1b24ea0d6c3ffddcec4f68e744"
        "3056193a03c810e11344ca06d8ed8a2bfb1e8d48cfa6bc0eb4e2464b74814240"
        "7c9f431aee769960e15ba8b96890466ef2457599852385c661f752ce20f9da0c"
        "09ab6b19df74e76a95967446f8d0fd415e7bee2a12a114c20eb5292ae7a349ae"
        "577820d5520a1f3fb62a17ce6a7e68fa7c79111d8860920bc048ef43fe84486c"
        "cb87c25f0ae045f0cce1e7989a9aa220a28bdd4827e751a24a6d5c62d790a663"
        "93b93111c1a55dd7421a10184974c7c5";
    u8 streamPlain[512];
    u8 streamExpected[512];
    usize streamLen = HexToBytes(kStreamPlainHex, streamPlain, sizeof(streamPlain));
    usize streamCipherLen =
        HexToBytes(kStreamCipherHex, streamExpected, sizeof(streamExpected));
    CHECK(streamLen == streamCipherLen);
    u8 streamCipher[512];
    CHECK(XChaCha20Xor(streamKey, streamNonce, 0, streamPlain, streamCipher,
                       streamLen));
    CHECK(BytesEqual(streamCipher, streamExpected, streamLen));

    // Streaming XChaCha20 class with odd chunk sizes.
    XChaCha20 stream;
    CHECK(stream.Init(streamKey, streamNonce, 0));
    u8 chunkedCipher[512];
    usize offset = 0;
    const usize chunks[] = {1, 7, 63, 64, 65, 100, 92};
    for (usize i = 0; i < sizeof(chunks) / sizeof(chunks[0]); ++i) {
        usize chunk = chunks[i];
        if (chunk > streamLen - offset) {
            chunk = streamLen - offset;
        }
        CHECK(stream.Xor(streamPlain + offset, chunkedCipher + offset, chunk));
        offset += chunk;
    }
    CHECK(offset == streamLen);
    CHECK(BytesEqual(chunkedCipher, streamExpected, streamLen));

    CHECK(stream.Seek(1));
    CHECK(stream.Counter() == 1);
    CHECK(stream.SetCounter(0));
    CHECK(stream.Xor(streamExpected, chunkedCipher, streamLen));
    CHECK(BytesEqual(chunkedCipher, streamPlain, streamLen));
    CHECK(stream.Xor(streamExpected, chunkedCipher, 0));

    // Unaligned in/out buffer.
    u8 unalignedIn[512 + 1];
    u8 unalignedOut[512 + 1];
    for (usize i = 0; i < streamLen; ++i) {
        unalignedIn[i + 1] = streamPlain[i];
    }
    CHECK(stream.SetCounter(0));
    CHECK(stream.Xor(unalignedIn + 1, unalignedOut + 1, streamLen));
    CHECK(BytesEqual(unalignedOut + 1, streamExpected, streamLen));

    // AEAD draft A.1 vector.
    u8 aeadKey[32];
    for (usize i = 0; i < 32; ++i) {
        aeadKey[i] = static_cast<u8>(0x80u + i);
    }
    u8 aeadNonce[24];
    HexToBytes("404142434445464748494a4b4c4d4e4f5051525354555657", aeadNonce,
               sizeof(aeadNonce));
    u8 aad[12];
    HexToBytes("50515253c0c1c2c3c4c5c6c7", aad, sizeof(aad));
    const char* plaintext =
        "Ladies and Gentlemen of the class of '99: If I could offer you only "
        "one tip for the future, sunscreen would be it.";
    usize plaintextLen = StrLen(plaintext);
    u8 ciphertext[256];
    u8 tag[16];
    u8 decrypted[256];
    CHECK(XChaCha20Poly1305Seal(aeadKey, 32, aeadNonce, aad, sizeof(aad),
                                reinterpret_cast<const u8*>(plaintext),
                                plaintextLen, ciphertext, tag));
    CheckHex(ciphertext, plaintextLen,
             "bd6d179d3e83d43b9576579493c0e939572a1700252bfaccbed2902c21396cbb"
             "731c7f1b0b4aa6440bf3a82f4eda7e39ae64c6708c54c216cb96b72e1213b452"
             "2f8c9ba40db5d945b11b69b982c1bb9e3f3fac2bc369488f76b2383565d3fff9"
             "21f9664c97637da9768812f615c68b13b52e");
    CheckHex(tag, sizeof(tag), "c0875924c1c7987947deafd8780acf49");
    CHECK(XChaCha20Poly1305Open(aeadKey, 32, aeadNonce, aad, sizeof(aad),
                                ciphertext, plaintextLen, tag, decrypted));
    CHECK(BytesEqual(decrypted, reinterpret_cast<const u8*>(plaintext),
                     plaintextLen));

    // Tamper tag, ciphertext, AAD, nonce.
    tag[0] = static_cast<u8>(tag[0] ^ 0x01u);
    CHECK(!XChaCha20Poly1305Open(aeadKey, 32, aeadNonce, aad, sizeof(aad),
                                 ciphertext, plaintextLen, tag, decrypted));
    tag[0] = static_cast<u8>(tag[0] ^ 0x01u);
    ciphertext[10] = static_cast<u8>(ciphertext[10] ^ 0x01u);
    CHECK(!XChaCha20Poly1305Open(aeadKey, 32, aeadNonce, aad, sizeof(aad),
                                 ciphertext, plaintextLen, tag, decrypted));
    ciphertext[10] = static_cast<u8>(ciphertext[10] ^ 0x01u);
    u8 badAad[12];
    for (usize i = 0; i < sizeof(badAad); ++i) {
        badAad[i] = aad[i];
    }
    badAad[0] = static_cast<u8>(badAad[0] ^ 0x01u);
    CHECK(!XChaCha20Poly1305Open(aeadKey, 32, aeadNonce, badAad,
                                 sizeof(badAad), ciphertext, plaintextLen, tag,
                                 decrypted));
    CHECK(!XChaCha20Poly1305Open(aeadKey, 32, streamNonce, aad, sizeof(aad),
                                 ciphertext, plaintextLen, tag, decrypted));

    // Class API, in-place and empty plaintext.
    XChaCha20Poly1305 aead;
    CHECK(aead.Init(aeadKey, 32));
    u8 inPlace[256];
    for (usize i = 0; i < plaintextLen; ++i) {
        inPlace[i] = static_cast<u8>(plaintext[i]);
    }
    u8 tag2[16];
    CHECK(aead.Seal(aeadNonce, aad, sizeof(aad), inPlace, plaintextLen,
                    inPlace, tag2));
    CheckHex(tag2, 16, "c0875924c1c7987947deafd8780acf49");
    CHECK(aead.Open(aeadNonce, aad, sizeof(aad), inPlace, plaintextLen, tag2,
                    inPlace));
    CHECK(BytesEqual(inPlace, reinterpret_cast<const u8*>(plaintext),
                     plaintextLen));
    u8 emptyTag[16];
    CHECK(aead.Seal(aeadNonce, nullptr, 0, nullptr, 0, nullptr, emptyTag));
    CHECK(aead.Open(aeadNonce, nullptr, 0, nullptr, 0, emptyTag, nullptr));

    // Large data roundtrip and invalid parameters.
    static u8 bigPlain[4096];
    static u8 bigCipher[4096];
    static u8 bigDec[4096];
    FillLcg(bigPlain, sizeof(bigPlain), 123u);
    u8 bigTag[16];
    CHECK(aead.Seal(aeadNonce, aad, sizeof(aad), bigPlain, sizeof(bigPlain),
                    bigCipher, bigTag));
    CHECK(aead.Open(aeadNonce, aad, sizeof(aad), bigCipher, sizeof(bigCipher),
                    bigTag, bigDec));
    CHECK(BytesEqual(bigPlain, bigDec, sizeof(bigPlain)));
    CHECK(!aead.Init(nullptr, 32));
    CHECK(!aead.Init(aeadKey, 16));
    XChaCha20Poly1305 uninit;
    CHECK(!uninit.Seal(aeadNonce, nullptr, 0, nullptr, 0, nullptr, emptyTag));
    CHECK(!XChaCha20Poly1305::SealWithKey(aeadKey, 32, nullptr, nullptr, 0,
                                          nullptr, 0, nullptr, emptyTag));
    CHECK(!XChaCha20Poly1305::SealWithKey(aeadKey, 32, aeadNonce, nullptr, 0,
                                          nullptr, 1, ciphertext, emptyTag));
}

// ---------------------------------------------------------------------------
// ASCON

void TestAscon() {
    u8 key[16];
    u8 nonce[16];
    for (usize i = 0; i < 16; ++i) {
        key[i] = static_cast<u8>(i);
        nonce[i] = static_cast<u8>(0x10u + i);
    }
    u8 tag[16];
    u8 ciphertext[64];
    u8 plaintext[64];
    u8 decrypted[64];
    u8 aad[64];

    // NIST SP 800-232 Ascon-AEAD128 KAT vectors.
    CHECK(AsconAead128Seal(key, 16, nonce, nullptr, 0, nullptr, 0, nullptr,
                          tag));
    CheckHex(tag, 16, "4F9C278211BEC9316BF68F46EE8B2EC6");
    HexToBytes("30", aad, sizeof(aad));
    CHECK(AsconAead128Seal(key, 16, nonce, aad, 1, nullptr, 0, nullptr, tag));
    CheckHex(tag, 16, "CCCB674FE18A09A285D6AB11B35675C0");

    // KAT Count = 530: AD = 30, PT = 20..2f.
    for (usize i = 0; i < 16; ++i) {
        plaintext[i] = static_cast<u8>(0x20u + i);
    }
    CHECK(AsconAead128Seal(key, 16, nonce, aad, 1, plaintext, 16, ciphertext,
                          tag));
    u8 expected[64];
    usize expectedLen = HexToBytes(
        "96107D8A29A7529A7941BDC7DF1FE3C6"
        "B48691673A22DA04BCC261FEE0FD6A4D",
        expected, sizeof(expected));
    CHECK(expectedLen == 32);
    CHECK(BytesEqual(ciphertext, expected, 16));
    CHECK(BytesEqual(tag, expected + 16, 16));
    CHECK(AsconAead128Open(key, 16, nonce, aad, 1, ciphertext, 16, tag,
                           decrypted));
    CHECK(BytesEqual(decrypted, plaintext, 16));
    for (usize i = 0; i < 16; ++i) {
        decrypted[i] = 0x5au;
    }
    tag[0] = static_cast<u8>(tag[0] ^ 0x01u);
    CHECK(!AsconAead128Open(key, 16, nonce, aad, 1, ciphertext, 16, tag,
                            decrypted));
    CHECK(AllBytesEqual(decrypted, 0x5au, 16));
    tag[0] = static_cast<u8>(tag[0] ^ 0x01u);

    // KAT Count = 563: 17-byte plaintext (partial block after full block).
    for (usize i = 0; i < 17; ++i) {
        plaintext[i] = static_cast<u8>(0x20u + i);
    }
    CHECK(AsconAead128Seal(key, 16, nonce, aad, 1, plaintext, 17, ciphertext,
                          tag));
    expectedLen = HexToBytes(
        "96107D8A29A7529A7941BDC7DF1FE3C6C7EA70D7986E7B59CD0D357239F5D25BF5",
        expected, sizeof(expected));
    CHECK(expectedLen == 33);
    CHECK(BytesEqual(ciphertext, expected, 17));
    CHECK(BytesEqual(tag, expected + 17, 16));
    CHECK(AsconAead128Open(key, 16, nonce, aad, 1, ciphertext, 17, tag,
                           decrypted));
    CHECK(BytesEqual(decrypted, plaintext, 17));

    // KAT Count = 1058: 32-byte plaintext (two full blocks), AD = 30.
    for (usize i = 0; i < 32; ++i) {
        plaintext[i] = static_cast<u8>(0x20u + i);
    }
    CHECK(AsconAead128Seal(key, 16, nonce, aad, 1, plaintext, 32, ciphertext,
                          tag));
    expectedLen = HexToBytes(
        "96107D8A29A7529A7941BDC7DF1FE3C6"
        "C7210336AB5B1EB94CFC067CE2248742"
        "B9E5DBBB767A4AD97D1949F09022CD66",
        expected, sizeof(expected));
    CHECK(expectedLen == 48);
    CHECK(BytesEqual(ciphertext, expected, 32));
    CHECK(BytesEqual(tag, expected + 32, 16));
    CHECK(AsconAead128Open(key, 16, nonce, aad, 1, ciphertext, 32, tag,
                           decrypted));
    CHECK(BytesEqual(decrypted, plaintext, 32));

    // KAT Count = 33 (empty PT, 32-byte AD).
    for (usize i = 0; i < 32; ++i) {
        aad[i] = static_cast<u8>(0x30u + i);
    }
    CHECK(AsconAead128Seal(key, 16, nonce, aad, 32, nullptr, 0, nullptr, tag));
    CheckHex(tag, 16, "EFC3E78B02AD9A80A6F0548C5B0BB5BA");
    CHECK(AsconAead128Open(key, 16, nonce, aad, 32, nullptr, 0, tag,
                           nullptr));

    // Classic Ascon-128 v1.2 KAT vectors (nonce 00..0f).
    for (usize i = 0; i < 16; ++i) {
        nonce[i] = static_cast<u8>(i);
    }
    CHECK(Ascon128Seal(key, 16, nonce, nullptr, 0, nullptr, 0, nullptr, tag));
    CheckHex(tag, 16, "E355159F292911F794CB1432A0103A8A");
    HexToBytes("00", aad, sizeof(aad));
    CHECK(Ascon128Seal(key, 16, nonce, aad, 1, nullptr, 0, nullptr, tag));
    CheckHex(tag, 16, "944DF887CD4901614C5DEDBC42FC0DA0");
    for (usize i = 0; i < 16; ++i) {
        plaintext[i] = static_cast<u8>(i);
    }
    CHECK(Ascon128Seal(key, 16, nonce, aad, 1, plaintext, 16, ciphertext, tag));
    expectedLen = HexToBytes(
        "BD4640C4DA2FFA56DC79F7FDD07369DD"
        "23185CC86B06939E868E420B69A72AEA",
        expected, sizeof(expected));
    CHECK(expectedLen == 32);
    CHECK(BytesEqual(ciphertext, expected, 16));
    CHECK(BytesEqual(tag, expected + 16, 16));
    CHECK(Ascon128Open(key, 16, nonce, aad, 1, ciphertext, 16, tag, decrypted));
    CHECK(BytesEqual(decrypted, plaintext, 16));
    for (usize i = 0; i < 17; ++i) {
        plaintext[i] = static_cast<u8>(i);
    }
    CHECK(Ascon128Seal(key, 16, nonce, aad, 1, plaintext, 17, ciphertext, tag));
    expectedLen = HexToBytes(
        "BD4640C4DA2FFA56DC79F7FDD07369DD"
        "F328827210DAEEF1B00B69D0EE9FC7883E",
        expected, sizeof(expected));
    CHECK(expectedLen == 33);
    CHECK(BytesEqual(ciphertext, expected, 17));
    CHECK(BytesEqual(tag, expected + 17, 16));
    CHECK(Ascon128Open(key, 16, nonce, aad, 1, ciphertext, 17, tag, decrypted));
    CHECK(BytesEqual(decrypted, plaintext, 17));
    for (usize i = 0; i < 32; ++i) {
        aad[i] = static_cast<u8>(i);
    }
    CHECK(Ascon128Seal(key, 16, nonce, aad, 32, nullptr, 0, nullptr, tag));
    CheckHex(tag, 16, "8C74C569E1220E9FE403926E5F9B8956");
    CHECK(Ascon128Open(key, 16, nonce, aad, 32, nullptr, 0, tag, nullptr));

    // Large multi-block AEAD roundtrip and tamper checks.
    static u8 bigPlain[1000];
    static u8 bigCipher[1000];
    static u8 bigDec[1000];
    FillLcg(bigPlain, sizeof(bigPlain), 777u);
    u8 bigAad[50];
    FillLcg(bigAad, sizeof(bigAad), 555u);
    CHECK(AsconAead128Seal(key, 16, nonce, bigAad, sizeof(bigAad), bigPlain,
                           sizeof(bigPlain), bigCipher, tag));
    CHECK(AsconAead128Open(key, 16, nonce, bigAad, sizeof(bigAad), bigCipher,
                           sizeof(bigCipher), tag, bigDec));
    CHECK(BytesEqual(bigPlain, bigDec, sizeof(bigPlain)));
    bigCipher[500] = static_cast<u8>(bigCipher[500] ^ 0x80u);
    CHECK(!AsconAead128Open(key, 16, nonce, bigAad, sizeof(bigAad), bigCipher,
                            sizeof(bigCipher), tag, bigDec));

    // Ascon-Hash256 KAT vectors (SP 800-232), messages 00 01 02 ...
    struct HashVector {
        usize len;
        const char* digest;
    };
    const HashVector hashVectors[] = {
        {0, "0B3BE5850F2F6B98CAF29F8FDEA89B64A1FA70AA249B8F839BD53BAA304D92B2"},
        {1, "0728621035AF3ED2BCA03BF6FDE900F9456F5330E4B5EE23E7F6A1E70291BC80"},
        {2, "6115E7C9C4081C2797FC8FE1BC57A836AFA1C5381E556DD583860CA2DFB48DD2"},
        {15, "6421330DF99C05EB715415EE17B455F2674F862AE3CC5BADFFE43A4A3ED273E1"},
        {16, "3158C1940A2FBADBD68AB661777859B94A689E4EFC375911467ADDD641835C38"},
        {17, "F149E99DD0F429599BB89B8079BF3F4DCA3F298EFEFCF9B1EA16FE84F9B8B6E2"},
        {63, "5072896862F6B9CFE8EF76D80559E156254782A40AC5F64CBF7934AD1F624B30"},
        {64, "A6F241BEA5D16405812C06019D9F72D60132BD7C089C60549B2E56BB01C64F48"},
        {65, "BFF4FA006FE6FEABB5CE9B219492D0D230F4D05F2BAC42DB7189F441B1E83B53"},
        {127, "D968938C7F7849403160E291EA54AD79C0CAF1237C1375A0B553D5C8122F88B3"},
        {128, "CE8C1047063527F52DDDF77DFA8CFF33CAD07EDD981AAE3FE845958209C0EC1F"},
        {129, "434BBAFEF07714653601E735C5BC3EE71D41E59BB5F418A5AAF02FEDDE6F86A2"}
    };
    u8 hashMsg[256];
    FillSequential(hashMsg, sizeof(hashMsg));
    u8 hashOut[32];
    for (usize i = 0; i < sizeof(hashVectors) / sizeof(hashVectors[0]); ++i) {
        usize len = hashVectors[i].len;
        CHECK(AsconHash256Digest(len == 0 ? nullptr : hashMsg, len, hashOut));
        CheckHex(hashOut, 32, hashVectors[i].digest);
        AsconHash256 hashStream;
        for (usize pos = 0; pos < len; ++pos) {
            CHECK(hashStream.Update(hashMsg + pos, 1));
        }
        CHECK(hashStream.Final(hashOut, 32));
        CheckHex(hashOut, 32, hashVectors[i].digest);
    }
    AsconHash256 hashMulti;
    CHECK(hashMulti.Update(hashMsg, 3));
    CHECK(hashMulti.Update(hashMsg + 3, 62));
    CHECK(hashMulti.Update(hashMsg + 65, 64));
    CHECK(hashMulti.Final(hashOut, 32));
    CheckHex(hashOut, 32,
             "434BBAFEF07714653601E735C5BC3EE71D41E59BB5F418A5AAF02FEDDE6F86A2");
    CHECK(!hashMulti.Update(hashMsg, 1));
    CHECK(!AsconHash256Digest(hashMsg, 1, nullptr));

    // Ascon-XOF128 KAT vectors (SP 800-232), 64-byte output.
    u8 xofOut[128];
    CHECK(AsconXof128Xof(nullptr, 0, xofOut, 64));
    CheckHex(xofOut, 64,
             "473D5E6164F58B39DFD84AACDB8AE42EC2D91FED33388EE0D960D9B3993295C6"
             "AD77855A5D3B13FE6AD9E6098988373AF7D0956D05A8F1665D2C67D1A3AD10FF");
    CHECK(AsconXof128Xof(hashMsg, 1, xofOut, 64));
    CheckHex(xofOut, 64,
             "51430E0438ECDF642B393630D977625F5F337656BA58AB1E960784AC32A16E0D"
             "446405551F5469384F8EA283CF12E64FA72C426BFEBAEA3AA1529E2C4AB23A2F");
    AsconXof128 xof;
    CHECK(xof.Update(hashMsg, 100));
    CHECK(xof.Finalize());
    u8 xofChunks[128];
    usize xofOffset = 0;
    const usize xofSizes[] = {1, 7, 8, 9, 31, 32, 40};
    for (usize i = 0; i < sizeof(xofSizes) / sizeof(xofSizes[0]); ++i) {
        CHECK(xof.Squeeze(xofChunks + xofOffset, xofSizes[i]));
        xofOffset += xofSizes[i];
    }
    CHECK(AsconXof128Xof(hashMsg, 100, xofOut, xofOffset));
    CHECK(BytesEqual(xofOut, xofChunks, xofOffset));
    CHECK(!xof.Finalize());
    CHECK(!xof.Update(hashMsg, 1));

    // Invalid parameters.
    CHECK(!AsconAead128::SealWithKey(key, 8, nonce, nullptr, 0, nullptr, 0,
                                     nullptr, tag));
    CHECK(!AsconAead128::SealWithKey(key, 16, nullptr, nullptr, 0, nullptr, 0,
                                     nullptr, tag));
    CHECK(!AsconAead128::SealWithKey(key, 16, nonce, nullptr, 1, nullptr, 0,
                                     nullptr, tag));
    CHECK(!AsconAead128::OpenWithKey(key, 16, nonce, nullptr, 0, nullptr, 0,
                                     nullptr, nullptr));
    CHECK(!Ascon128::SealWithKey(key, 16, nonce, nullptr, 0, nullptr, 1,
                                 ciphertext, tag));
    CHECK(!Ascon128::OpenWithKey(key, 8, nonce, nullptr, 0, nullptr, 0, tag,
                                 nullptr));
}

// ---------------------------------------------------------------------------
// Argon2d / Argon2i / Argon2id

alignas(64) u8 gArgon2Workspace[300000];

void TestArgon2() {
    Argon2Params params;
    u8 password[32];
    u8 salt[16];
    u8 secret[8];
    u8 ad[12];
    for (usize i = 0; i < sizeof(password); ++i) {
        password[i] = 0x01u;
    }
    for (usize i = 0; i < sizeof(salt); ++i) {
        salt[i] = 0x02u;
    }
    for (usize i = 0; i < sizeof(secret); ++i) {
        secret[i] = 0x03u;
    }
    for (usize i = 0; i < sizeof(ad); ++i) {
        ad[i] = 0x04u;
    }
    params.password = password;
    params.passwordLen = sizeof(password);
    params.salt = salt;
    params.saltLen = sizeof(salt);
    params.secret = secret;
    params.secretLen = sizeof(secret);
    params.associatedData = ad;
    params.associatedDataLen = sizeof(ad);
    params.timeCost = 3;
    params.memoryKiB = 32;
    params.lanes = 4;
    params.tagLength = 32;

    usize required = 0;
    CHECK(Argon2RequiredMemoryBytes(params, required));
    CHECK(required == 32u * 1024u + 7u);
    CHECK(Argon2RequiredMemoryBytes(params) == required);

    u8 tag[128];
    u8 expected[128];

    // RFC 9106 section 5 test vectors (Argon2d, Argon2i, Argon2id).
    params.type = Argon2Type::D;
    CHECK(Argon2Hash(params, tag, gArgon2Workspace, sizeof(gArgon2Workspace)));
    CheckHex(tag, 32,
             "512b391b6f1162975371d30919734294f868e3be3984f3c1a13a4db9fabe4acb");
    CHECK(Argon2Verify(params, tag, gArgon2Workspace, sizeof(gArgon2Workspace)));

    params.type = Argon2Type::I;
    CHECK(Argon2Hash(params, tag, gArgon2Workspace, sizeof(gArgon2Workspace)));
    CheckHex(tag, 32,
             "c814d9d1dc7f37aa13f0d77f2494bda1c8de6b016dd388d29952a4c4672b6ce8");

    params.type = Argon2Type::ID;
    CHECK(Argon2Hash(params, tag, gArgon2Workspace, sizeof(gArgon2Workspace)));
    CheckHex(tag, 32,
             "0d640df58d78766c08c037a34a8b53c9d01ef0452d75b65eb52520e96b01e659");
    CHECK(Argon2Verify(params, tag, gArgon2Workspace, sizeof(gArgon2Workspace)));
    expected[0] = tag[0];
    tag[0] = static_cast<u8>(tag[0] ^ 0x01u);
    CHECK(!Argon2Verify(params, tag, gArgon2Workspace, sizeof(gArgon2Workspace)));
    tag[0] = expected[0];

    // Parametrised vectors cross-checked against the reference Argon2 CLI
    // (phc-winner-argon2 20190702): password "password", salt "somesalt".
    const char* cliPassword = "password";
    const char* cliSalt = "somesalt";
    Argon2Params cli;
    cli.password = reinterpret_cast<const u8*>(cliPassword);
    cli.passwordLen = StrLen(cliPassword);
    cli.salt = reinterpret_cast<const u8*>(cliSalt);
    cli.saltLen = StrLen(cliSalt);

    struct ArgVector {
        Argon2Type type;
        u32 time;
        u32 memory;
        u32 lanes;
        u32 tagLen;
        const char* hex;
    };
    const ArgVector cliVectors[] = {
        {Argon2Type::I, 2, 64, 1, 32,
         "989da65458e8be1440ae555d0b3c8ac3a6584e0d2290b9dcc915a68a71e41c1e"},
        {Argon2Type::D, 2, 64, 1, 32,
         "f920d95538648465abeeba6ae06ea532ed26df314aff60150237d8fe116f62cd"},
        {Argon2Type::ID, 2, 64, 1, 32,
         "16a1a498734609dd01456da406de9f3d9da93e6c86c300a12fc1465214ce4922"},
        {Argon2Type::I, 2, 100, 3, 65,
         "3725b6420796d8715ce26ebed4a8d09f28fa4203217b262923436b8a9b5fa44e"
         "a7b3ca058eb6e5727274c1621891f79b135d4f96f22c3ddac5b79e805f0b4320f5"},
        {Argon2Type::D, 2, 100, 3, 65,
         "81db5b4773ce848154b0dfe36ec56617cffc9ae459b7e67df1a890b27891f2f7"
         "12311705298edd5cf9b5be0a2daee2db38f5e0324054fb12b5a288bf06d991bad4"},
        {Argon2Type::ID, 2, 100, 3, 65,
         "bad2664cf7d019b9d7bc596d8902a91fa21dd468ac79281492210ea55ec2ffc6"
         "6e3ff76be7f28418f60196690fd84baad8946310da5f0e81e9867ca8b04da8990a"},
        {Argon2Type::ID, 1, 32, 4, 16, "969fb85e2aa70cb3f17766a1ef8b8e46"},
        {Argon2Type::I, 4, 48, 2, 128,
         "cfe9de4e32c3b2fc072a00d32dc976629688afaac22062270d919b4a88aaa6a36"
         "5f19557f511c0ea62a73cc709d1c1b41aa768e973f37c5184d7032bc06398c036"
         "5c54a03c23b8656f2955e5d8812265858bd7c1c7966adb09183ebc4f2bcfb4066"
         "3bf18aeb9a70fdf670947d63f65bc25e49ef728b052cce7330212b71323a4"}
    };
    for (usize i = 0; i < sizeof(cliVectors) / sizeof(cliVectors[0]); ++i) {
        cli.type = cliVectors[i].type;
        cli.timeCost = cliVectors[i].time;
        cli.memoryKiB = cliVectors[i].memory;
        cli.lanes = cliVectors[i].lanes;
        cli.tagLength = cliVectors[i].tagLen;
        usize cliRequired = 0;
        CHECK(Argon2RequiredMemoryBytes(cli, cliRequired));
        CHECK(cliRequired <= sizeof(gArgon2Workspace));
        CHECK(Argon2Hash(cli, tag, gArgon2Workspace, sizeof(gArgon2Workspace)));
        CheckHex(tag, cli.tagLength, cliVectors[i].hex);
        CHECK(Argon2Verify(cli, tag, gArgon2Workspace,
                           sizeof(gArgon2Workspace)));
        CHECK(Argon2Hash(cli, tag, gArgon2Workspace, cliRequired));
        CheckHex(tag, cli.tagLength, cliVectors[i].hex);
    }

    // Parameter sensitivity and deterministic output.
    cli.type = Argon2Type::ID;
    cli.timeCost = 2;
    cli.memoryKiB = 64;
    cli.lanes = 1;
    cli.tagLength = 32;
    u8 first[32];
    u8 second[32];
    CHECK(Argon2Hash(cli, first, gArgon2Workspace, sizeof(gArgon2Workspace)));
    CHECK(Argon2Hash(cli, second, gArgon2Workspace, sizeof(gArgon2Workspace)));
    CHECK(BytesEqual(first, second, 32));
    cli.secret = ad;
    cli.secretLen = 4;
    CHECK(Argon2Hash(cli, second, gArgon2Workspace, sizeof(gArgon2Workspace)));
    CHECK(!BytesEqual(first, second, 32));
    cli.secretLen = 0;
    cli.associatedData = password;
    cli.associatedDataLen = 3;
    CHECK(Argon2Hash(cli, second, gArgon2Workspace, sizeof(gArgon2Workspace)));
    CHECK(!BytesEqual(first, second, 32));
    cli.associatedDataLen = 0;
    cli.passwordLen = 7;
    cli.password = reinterpret_cast<const u8*>(cliPassword);
    CHECK(Argon2Hash(cli, second, gArgon2Workspace, sizeof(gArgon2Workspace)));
    CHECK(!BytesEqual(first, second, 32));

    // Minimal parameters, empty password/salt/secret/AD, unaligned workspace.
    Argon2Params minimal;
    minimal.type = Argon2Type::I;
    minimal.timeCost = 1;
    minimal.memoryKiB = 8;
    minimal.lanes = 1;
    minimal.tagLength = 4;
    usize minimalRequired = Argon2RequiredMemoryBytes(minimal);
    CHECK(minimalRequired == 8u * 1024u + 7u);
    u8 minimalTag[4];
    CHECK(Argon2Hash(minimal, minimalTag, gArgon2Workspace,
                     sizeof(gArgon2Workspace)));
    CHECK(Argon2Verify(minimal, minimalTag, gArgon2Workspace,
                       sizeof(gArgon2Workspace)));
    CHECK(Argon2Hash(minimal, minimalTag, gArgon2Workspace + 1,
                     minimalRequired));
    CHECK(Argon2Verify(minimal, minimalTag, gArgon2Workspace,
                       sizeof(gArgon2Workspace)));

    // Workspace region is cleared on return.
    u8 wipeCheck[16384];
    for (usize i = 0; i < sizeof(wipeCheck); ++i) {
        wipeCheck[i] = 0x55u;
    }
    CHECK(Argon2Hash(minimal, minimalTag, wipeCheck, sizeof(wipeCheck)));
    bool cleared = true;
    for (usize i = 0; i < minimalRequired - 7u; ++i) {
        if (wipeCheck[i] != 0) {
            cleared = false;
        }
    }
    CHECK(cleared);

    // Invalid parameters and workspace errors.
    Argon2Params badParams = params;
    CHECK(Argon2ValidateParams(badParams));
    badParams.lanes = 0;
    CHECK(!Argon2ValidateParams(badParams));
    CHECK(Argon2RequiredMemoryBytes(badParams) == 0);
    badParams = params;
    badParams.lanes = 0x1000000u;
    CHECK(!Argon2ValidateParams(badParams));
    badParams = params;
    badParams.timeCost = 0;
    CHECK(!Argon2ValidateParams(badParams));
    badParams = params;
    badParams.memoryKiB = 31;
    CHECK(!Argon2ValidateParams(badParams));
    badParams = params;
    badParams.tagLength = 3;
    CHECK(!Argon2ValidateParams(badParams));
    badParams = params;
    badParams.type = static_cast<Argon2Type>(3);
    CHECK(!Argon2ValidateParams(badParams));
    badParams = params;
    badParams.password = nullptr;
    CHECK(!Argon2ValidateParams(badParams));
    badParams = params;
    badParams.salt = nullptr;
    CHECK(!Argon2ValidateParams(badParams));
    badParams = params;
    badParams.secret = nullptr;
    CHECK(!Argon2ValidateParams(badParams));
    badParams = params;
    badParams.associatedData = nullptr;
    CHECK(!Argon2ValidateParams(badParams));

    CHECK(!Argon2Hash(params, nullptr, gArgon2Workspace,
                      sizeof(gArgon2Workspace)));
    CHECK(!Argon2Hash(params, tag, nullptr, sizeof(gArgon2Workspace)));
    CHECK(!Argon2Hash(params, tag, gArgon2Workspace, required - 1));
    CHECK(!Argon2Verify(params, nullptr, gArgon2Workspace,
                        sizeof(gArgon2Workspace)));
    CHECK(!Argon2Verify(params, tag, gArgon2Workspace, required - 1));
    Argon2Workspace ws;
    ws.data = gArgon2Workspace;
    ws.size = sizeof(gArgon2Workspace);
    CHECK(Argon2Hash(params, tag, ws));
    CHECK(Argon2Verify(params, tag, ws));
    CHECK(!Argon2Hash(params, tag, Argon2Workspace{nullptr, sizeof(gArgon2Workspace)}));
}

// ---------------------------------------------------------------------------
// AES-SIV (RFC 5297)

void TestAesSiv() {
    u8 key[64];
    u8 tag[16];
    u8 ciphertext[512];
    u8 decrypted[512];
    u8 ad1[64];
    u8 ad2[16];

    // RFC 5297 Appendix A.1 deterministic AEAD vector (32-byte key).
    HexToBytes("fffefdfcfbfaf9f8f7f6f5f4f3f2f1f0"
               "f0f1f2f3f4f5f6f7f8f9fafbfcfdfeff",
               key, sizeof(key));
    usize ad1Len = HexToBytes(
        "101112131415161718191a1b1c1d1e1f2021222324252627", ad1, sizeof(ad1));
    u8 pt[64];
    usize ptLen =
        HexToBytes("112233445566778899aabbccddee", pt, sizeof(pt));
    AesSivAd ads[2] = {{ad1, ad1Len}, {ad2, 10}};
    AesSiv siv;
    CHECK(siv.Init(key, 32));
    CHECK(siv.Seal(ads, 1, pt, ptLen, tag, ciphertext));
    CheckHex(tag, 16, "85632d07c6e8f37f950acd320a2ecc93");
    CheckHex(ciphertext, 14, "40c02b9690c4dc04daef7f6afe5c");
    CHECK(siv.Open(ads, 1, ciphertext, 14, tag, decrypted));
    CHECK(BytesEqual(decrypted, pt, 14));

    u8 combined[64];
    CHECK(siv.SealCombined(ads, 1, pt, 14, combined));
    CheckHex(combined, 30,
             "85632d07c6e8f37f950acd320a2ecc9340c02b9690c4dc04daef7f6afe5c");
    u8 combinedPlain[32];
    CHECK(siv.OpenCombined(ads, 1, combined, 30, combinedPlain));
    CHECK(BytesEqual(combinedPlain, pt, 14));

    // Tampering and failure wiping.
    u8 badTag[16];
    for (usize i = 0; i < 16; ++i) {
        badTag[i] = tag[i];
    }
    badTag[3] = static_cast<u8>(badTag[3] ^ 0x40u);
    for (usize i = 0; i < 14; ++i) {
        decrypted[i] = 0xAAu;
    }
    CHECK(!siv.Open(ads, 1, ciphertext, 14, badTag, decrypted));
    CHECK(AllBytesEqual(decrypted, 0, 14));
    ciphertext[14] = 0; // keep buffer initialized for next checks
    ciphertext[0] = static_cast<u8>(ciphertext[0] ^ 0x01u);
    CHECK(!siv.Open(ads, 1, ciphertext, 14, tag, decrypted));
    ciphertext[0] = static_cast<u8>(ciphertext[0] ^ 0x01u);
    ad1[0] = static_cast<u8>(ad1[0] ^ 0x01u);
    CHECK(!siv.Open(ads, 1, ciphertext, 14, tag, decrypted));
    ad1[0] = static_cast<u8>(ad1[0] ^ 0x01u);
    CHECK(!siv.Open(ads + 1, 1, ciphertext, 14, tag, decrypted));

    // RFC 5297 Appendix A.2 nonce-based AEAD vector.
    HexToBytes("7f7e7d7c7b7a79787776757473727170"
               "404142434445464748494a4b4c4d4e4f",
               key, sizeof(key));
    ad1Len = HexToBytes(
        "00112233445566778899aabbccddeeffdeaddadadeaddada"
        "ffeeddccbbaa99887766554433221100",
        ad1, sizeof(ad1));
    usize ad2Len =
        HexToBytes("102030405060708090a0", ad2, sizeof(ad2));
    CHECK(ad2Len == 10);
    u8 nonce[16];
    HexToBytes("09f911029d74e35bd84156c5635688c0", nonce, sizeof(nonce));
    ptLen = HexToBytes(
        "7468697320697320736f6d6520706c6169"
        "6e7465787420746f20656e6372797074"
        "207573696e67205349562d414553",
        pt, sizeof(pt));
    CHECK(ptLen == 47);
    ads[0].data = ad1;
    ads[0].length = ad1Len;
    CHECK(siv.Init(key, 32));
    CHECK(siv.SealWithNonce(nonce, sizeof(nonce), ads, 2, pt, ptLen, tag,
                            ciphertext));
    CheckHex(tag, 16, "7bdb6e3b432667eb06f4d14bff2fbd0f");
    CheckHex(ciphertext, 47,
             "cb900f2fddbe404326601965c889bf17dba77ceb094fa663b7a3f748ba8af829"
             "ea64ad544a272e9c485b62a3fd5c0d");
    CHECK(siv.OpenWithNonce(nonce, sizeof(nonce), ads, 2, ciphertext, ptLen,
                            tag, decrypted));
    CHECK(BytesEqual(decrypted, pt, ptLen));
    nonce[0] = static_cast<u8>(nonce[0] ^ 0x01u);
    CHECK(!siv.OpenWithNonce(nonce, sizeof(nonce), ads, 2, ciphertext, ptLen,
                             tag, decrypted));
    nonce[0] = static_cast<u8>(nonce[0] ^ 0x01u);

    // Cross-check vectors for 256-, 384- and 512-bit keys generated
    // independently with OpenSSL 4.0 CMAC and AES-CTR primitives.
    struct SivCrossVector {
        usize keyLen;
        const char* keyHex;
        const char* outHex;
    };
    const SivCrossVector crossVectors[] = {
        {32,
         "030a11181f262d343b424950575e656c737a81888f969da4abb2b9c0c7ced5dc",
         "27fe2ea50552e4146ff3a41f74ca5b685f2f1e6fd299d2faf15dd7a296c3d754"
         "6f9d466c2079d2f23a57407e4c21a2c97597757cbd38e9466b85ba880033"},
        {48,
         "030a11181f262d343b424950575e656c737a81888f969da4abb2b9c0c7ced5dc"
         "e3eaf1f8ff060d141b222930373e454c",
         "5da58d0ee60264a05219b1378dfdf7b1aea775aa0fa4b126b11e9a92f1d4519a"
         "17d3a5c4deb7618aa65badc65842b949d72b572f187c41eb7b3e93faf9a7"},
        {64,
         "030a11181f262d343b424950575e656c737a81888f969da4abb2b9c0c7ced5dc"
         "e3eaf1f8ff060d141b222930373e454c535a61686f767d848b9299a0a7aeb5bc",
         "85cdd77649d37c99b84ecf031217479225f538348176a41b0044ea0f9dc7ba74"
         "6c4da930d9f9b0fa4373fc1058e31ea04421aee98dc24bd755726733f2f4"}
    };
    const char* crossAdText = "header-data";
    const char* crossPtText =
        "AES-SIV cross-check vector for key length test";
    u8 crossKey[64];
    u8 crossOut[128];
    u8 crossDec[128];
    for (usize i = 0; i < sizeof(crossVectors) / sizeof(crossVectors[0]); ++i) {
        usize keyLen = crossVectors[i].keyLen;
        usize keyHexLen = HexToBytes(crossVectors[i].keyHex, crossKey,
                                     sizeof(crossKey));
        CHECK(keyHexLen == keyLen);
        CHECK(siv.Init(crossKey, keyLen));
        AesSivAd crossAds[1] = {
            {reinterpret_cast<const u8*>(crossAdText), StrLen(crossAdText)}
        };
        usize crossPtLen = StrLen(crossPtText);
        CHECK(siv.Seal(crossAds, 1, reinterpret_cast<const u8*>(crossPtText),
                       crossPtLen, crossOut, crossOut + 16));
        u8 crossExpected[128];
        usize crossExpectedLen = HexToBytes(crossVectors[i].outHex,
                                            crossExpected,
                                            sizeof(crossExpected));
        usize crossOutLen = 16 + crossPtLen;
        CHECK(crossExpectedLen == crossOutLen);
        CHECK(BytesEqual(crossOut, crossExpected, crossOutLen));
        CHECK(siv.Open(crossAds, 1, crossOut + 16, crossPtLen, crossOut,
                       crossDec));
        CHECK(BytesEqual(crossDec,
                         reinterpret_cast<const u8*>(crossPtText),
                         crossPtLen));
    }

    // Empty/edge/large sizes, in-place mode, 384/512-bit keys.
    static u8 big[300];
    static u8 bigCipher[300];
    static u8 bigDec[300];
    FillLcg(big, sizeof(big), 42u);
    const usize sizes[] = {0, 1, 15, 16, 17, 31, 32, 33, 63, 64, 100, 300};
    const usize keySizes[] = {32, 48, 64};
    for (usize ki = 0; ki < sizeof(keySizes) / sizeof(keySizes[0]); ++ki) {
        for (usize i = 0; i < keySizes[ki]; ++i) {
            key[i] = static_cast<u8>(i * 3u + 1u + ki);
        }
        CHECK(siv.Init(key, keySizes[ki]));
        for (usize si = 0; si < sizeof(sizes) / sizeof(sizes[0]); ++si) {
            usize len = sizes[si];
            const u8* p = len == 0 ? nullptr : big;
            u8* c = len == 0 ? nullptr : bigCipher;
            u8* d = len == 0 ? nullptr : bigDec;
            CHECK(siv.Seal(ads, 2, p, len, tag, c));
            u8 tagRepeat[16];
            u8 ctRepeat[300];
            CHECK(siv.Seal(ads, 2, p, len, tagRepeat,
                           len == 0 ? nullptr : ctRepeat));
            CHECK(BytesEqual(tag, tagRepeat, 16));
            CHECK(len == 0 || BytesEqual(bigCipher, ctRepeat, len));
            CHECK(siv.Open(ads, 2, c, len, tag, d));
            CHECK(len == 0 || BytesEqual(big, bigDec, len));
            if (len != 0) {
                // In-place seal/open.
                for (usize j = 0; j < len; ++j) {
                    bigCipher[j] = big[j];
                }
                u8 inPlaceTag[16];
                CHECK(siv.Seal(ads, 2, bigCipher, len, inPlaceTag, bigCipher));
                CHECK(BytesEqual(inPlaceTag, tag, 16));
                CHECK(siv.Open(ads, 2, bigCipher, len, inPlaceTag, bigCipher));
                CHECK(BytesEqual(bigCipher, big, len));
            }
        }
    }

    // Invalid parameters.
    CHECK(!siv.Init(nullptr, 32));
    CHECK(!siv.Init(key, 16));
    CHECK(!siv.Init(key, 31));
    CHECK(!siv.Seal(ads, 2, pt, 1, nullptr, ciphertext));
    CHECK(!siv.Seal(ads, 2, nullptr, 1, tag, ciphertext));
    CHECK(!siv.Seal(nullptr, 1, pt, 1, tag, ciphertext));
    CHECK(!siv.Open(ads, 2, nullptr, 1, tag, decrypted));
    CHECK(!siv.Open(ads, 2, ciphertext, 1, nullptr, decrypted));
    CHECK(!AesSiv::SealWithKey(key, 16, ads, 2, pt, 1, tag, ciphertext));
    CHECK(!siv.OpenCombined(ads, 2, combined, 8, combinedPlain));
}

// ---------------------------------------------------------------------------
// Threefish-256 / Threefish-512

void TestThreefish() {
    u8 key[64];
    u8 tweak[16];
    u8 plaintext[64];
    u8 ciphertext[64];
    u8 expected[64];
    u8 decrypted[64];

    // Threefish-256 vector 1: zero key/tweak/plaintext.
    for (usize i = 0; i < sizeof(key); ++i) {
        key[i] = 0;
    }
    for (usize i = 0; i < sizeof(tweak); ++i) {
        tweak[i] = 0;
    }
    for (usize i = 0; i < sizeof(plaintext); ++i) {
        plaintext[i] = 0;
    }
    Threefish256 tf256;
    CHECK(tf256.Init(key, 32, tweak, 16));
    CHECK(tf256.EncryptBlock(plaintext, ciphertext));
    CheckHex(ciphertext, 32,
             "84da2a1f8beaee947066ae3e3103f1ad536db1f4a1192495116b9f3ce6133fd8");
    CHECK(tf256.DecryptBlock(ciphertext, decrypted));
    CHECK(BytesEqual(decrypted, plaintext, 32));

    // Threefish-256 vector 2: golden KAT.
    HexToBytes("101112131415161718191a1b1c1d1e1f"
               "202122232425262728292a2b2c2d2e2f",
               key, sizeof(key));
    HexToBytes("000102030405060708090a0b0c0d0e0f", tweak, sizeof(tweak));
    HexToBytes("fffefdfcfbfaf9f8f7f6f5f4f3f2f1f0"
               "efeeedecebeae9e8e7e6e5e4e3e2e1e0",
               plaintext, sizeof(plaintext));
    CHECK(tf256.Init(key, 32, tweak, 16));
    CHECK(tf256.EncryptBlock(plaintext, ciphertext));
    CheckHex(ciphertext, 32,
             "e0d091ff0eea8fdfc98192e62ed80ad59d865d08588df476657056b5955e97df");
    CHECK(tf256.DecryptBlock(ciphertext, decrypted));
    CHECK(BytesEqual(decrypted, plaintext, 32));
    // Zero-tweak overload must match explicit zero tweak.
    u8 zeroTweak[16] = {0};
    u8 ctZero[32];
    u8 ctZeroExplicit[32];
    CHECK(tf256.Init(key, 32));
    CHECK(tf256.EncryptBlock(plaintext, ctZero));
    CHECK(tf256.Init(key, 32, zeroTweak, 16));
    CHECK(tf256.EncryptBlock(plaintext, ctZeroExplicit));
    CHECK(BytesEqual(ctZero, ctZeroExplicit, 32));
    CHECK(!BytesEqual(ctZero, ciphertext, 32));
    CHECK(tf256.Init(key, 32, tweak, 16));

    // Unaligned input/output buffers.
    u8 unalignedIn[33];
    u8 unalignedOut[33];
    for (usize i = 0; i < 32; ++i) {
        unalignedIn[i + 1] = plaintext[i];
    }
    CHECK(tf256.EncryptBlock(unalignedIn + 1, unalignedOut + 1));
    CHECK(BytesEqual(unalignedOut + 1, ciphertext, 32));

    // Threefish-512 vector 1: zero key/tweak/plaintext.
    for (usize i = 0; i < sizeof(key); ++i) {
        key[i] = 0;
    }
    for (usize i = 0; i < sizeof(tweak); ++i) {
        tweak[i] = 0;
    }
    for (usize i = 0; i < sizeof(plaintext); ++i) {
        plaintext[i] = 0;
    }
    Threefish512 tf512;
    CHECK(tf512.Init(key, 64, tweak, 16));
    CHECK(tf512.EncryptBlock(plaintext, ciphertext));
    CheckHex(ciphertext, 64,
             "b1a2bbc6ef6025bc40eb3822161f36e375d1bb0aee3186fbd19e47c5d479947b"
             "7bc2f8586e35f0cff7e7f03084b0b7b1f1ab3961a580a3e97eb41ea14a6d7bbe");
    CHECK(tf512.DecryptBlock(ciphertext, decrypted));
    CHECK(BytesEqual(decrypted, plaintext, 64));

    // Threefish-512 vector 2: golden KAT.
    HexToBytes("101112131415161718191a1b1c1d1e1f"
               "202122232425262728292a2b2c2d2e2f"
               "303132333435363738393a3b3c3d3e3f"
               "404142434445464748494a4b4c4d4e4f",
               key, sizeof(key));
    HexToBytes("000102030405060708090a0b0c0d0e0f", tweak, sizeof(tweak));
    HexToBytes("fffefdfcfbfaf9f8f7f6f5f4f3f2f1f0"
               "efeeedecebeae9e8e7e6e5e4e3e2e1e0"
               "dfdedddcdbdad9d8d7d6d5d4d3d2d1d0"
               "cfcecdcccbcac9c8c7c6c5c4c3c2c1c0",
               plaintext, sizeof(plaintext));
    CHECK(tf512.Init(key, 64, tweak, 16));
    CHECK(tf512.EncryptBlock(plaintext, ciphertext));
    CheckHex(ciphertext, 64,
             "e304439626d45a2cb401cad8d636249a6338330eb06d45dd8b36b90e97254779"
             "272a0a8d99463504784420ea18c9a725af11dffea10162348927673d5c1caf3d");
    CHECK(tf512.DecryptBlock(ciphertext, decrypted));
    CHECK(BytesEqual(decrypted, plaintext, 64));
    tweak[0] = static_cast<u8>(tweak[0] ^ 0x01u);
    CHECK(tf512.Init(key, 64, tweak, 16));
    CHECK(tf512.EncryptBlock(plaintext, expected));
    CHECK(!BytesEqual(expected, ciphertext, 64));

    // Invalid parameters.
    CHECK(!tf256.Init(nullptr, 32, tweak, 16));
    CHECK(!tf256.Init(key, 16, tweak, 16));
    CHECK(!tf256.Init(key, 32, nullptr, 16));
    CHECK(!tf256.Init(key, 32, tweak, 8));
    Threefish256 uninit;
    CHECK(!uninit.EncryptBlock(plaintext, ciphertext));
    CHECK(!uninit.DecryptBlock(plaintext, ciphertext));
    CHECK(!tf256.EncryptBlock(nullptr, ciphertext));
    CHECK(!tf256.EncryptBlock(plaintext, nullptr));
    CHECK(!tf512.DecryptBlock(nullptr, decrypted));
}

} // namespace

int main() {
    TestSipHash();
    TestSha3AndShake();
    TestBlake3();
    TestXChaCha20();
    TestAscon();
    TestArgon2();
    TestAesSiv();
    TestThreefish();
    std::printf("CryptoAdvancedTest: %d checks passed\n", gChecks);
    return 0;
}
