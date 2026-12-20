// Deterministic randomized smoke/property tests for SF network decoders and
// containers. Runs without a fuzzer driver and is sanitizer-friendly.
// Детерминированные случайные smoke/property-тесты декодеров сети и
// контейнеров SF. Работают без fuzzer-драйвера и дружат с санитайзерами.

#include "containers.hpp"
#include "network.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

using namespace ftl::sf;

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

struct Rng {
    u64 State;
    explicit Rng(u64 seed) noexcept : State(seed != 0 ? seed : 1) {}
    u64 Next() noexcept {
        u64 x = State;
        x ^= x << 13;
        x ^= x >> 7;
        x ^= x << 17;
        State = x;
        return x;
    }
    u32 Below(u32 bound) noexcept { return bound == 0 ? 0 : static_cast<u32>(Next() % bound); }
    u8 Byte() noexcept { return static_cast<u8>(Next() & 0xFFu); }
};

void TestRandomFraming() {
    Rng rng(0xC0FFEE123456789ull);
    u8 bytes[512];
    for (int round = 0; round < 20000; ++round) {
        const usize length = static_cast<usize>(rng.Below(static_cast<u32>(sizeof(bytes) + 1)));
        for (usize i = 0; i < length; ++i) {
            bytes[i] = rng.Byte();
        }
        // Direct decoder must never read out of bounds on random input.
        net::FrameView view{};
        usize consumed = 0;
        const net::NetError error = net::TryDecodeFrame(
            net::ByteSpan(bytes, length), &view, &consumed, 256, true);
        if (error == net::NetError::None) {
            CHECK(consumed <= length);
            CHECK(view.Payload.Length <= 256);
            CHECK(view.Payload.Length <= consumed);
        } else {
            CHECK(consumed == 0);
        }

        // Streaming decoder with random fragmentation and resets on error.
        net::FrameDecoder decoder(256);
        usize offset = 0;
        int guard = 0;
        while (offset < length && guard++ < 1000) {
            const usize chunk = static_cast<usize>(
                1 + rng.Below(static_cast<u32>(length - offset)));
            const net::NetError appendError =
                decoder.Append(bytes + offset, chunk);
            offset += chunk;
            if (appendError != net::NetError::None) {
                CHECK(appendError == net::NetError::MessageTooLarge ||
                      appendError == net::NetError::OutOfMemory);
                decoder.Reset();
                break;
            }
            for (;;) {
                net::FrameView streamView{};
                net::NetError streamError = net::NetError::None;
                if (!decoder.NextFrame(&streamView, &streamError)) {
                    if (streamError == net::NetError::None ||
                        streamError == net::NetError::NeedMoreData) {
                        break;
                    }
                    decoder.Reset();
                    break;
                }
                CHECK(streamView.Payload.Length <= 256);
                CHECK(decoder.Buffered() <= 256 + 16);
            }
        }
        decoder.Reset();
    }
}

void TestRandomCodecs() {
    Rng rng(0xDEADBEEFCAFEBABEull);
    u8 bytes[128];
    for (int round = 0; round < 50000; ++round) {
        const usize length = static_cast<usize>(rng.Below(static_cast<u32>(sizeof(bytes) + 1)));
        for (usize i = 0; i < length; ++i) {
            bytes[i] = rng.Byte();
        }
        net::ByteReader reader(net::ByteSpan(bytes, length), net::Endian::Big);
        for (int op = 0; op < 8; ++op) {
            const u32 kind = rng.Below(4);
            bool ok = false;
            if (kind == 0) {
                u32 value = 0;
                ok = reader.ReadU32(&value);
            } else if (kind == 1) {
                u64 value = 0;
                ok = reader.ReadVarU64(&value);
            } else if (kind == 2) {
                net::ByteSpan span;
                ok = reader.ReadLengthPrefixedSpan(64, &span);
                if (ok) {
                    CHECK(span.Length <= 64);
                }
            } else {
                i16 value = 0;
                ok = reader.ReadI16(&value);
            }
            CHECK(ok || reader.LastError() != net::NetError::None ||
                  reader.Position() <= length);
            CHECK(reader.Position() <= length);
        }
    }

    // Round-trip random varints and endian values through bounded writers.
    for (int round = 0; round < 20000; ++round) {
        u8 storage[64];
        net::ByteWriter writer(net::MutableByteSpan(storage, sizeof(storage)),
                               net::Endian::Big);
        const u64 v1 = rng.Next();
        const u32 v2 = static_cast<u32>(rng.Next());
        const i64 v3 = static_cast<i64>(rng.Next());
        CHECK(writer.WriteVarU64(v1));
        CHECK(writer.WriteU32(v2));
        CHECK(writer.WriteI64(v3));
        u8 raw[3];
        for (u8& b : raw) {
            b = rng.Byte();
        }
        CHECK(writer.WriteBytes(raw, sizeof(raw)));
        net::ByteReader reader(net::ByteSpan(storage, writer.Written()),
                               net::Endian::Big);
        u64 r1 = 0;
        u32 r2 = 0;
        i64 r3 = 0;
        u8 readRaw[3] = {};
        CHECK(reader.ReadVarU64(&r1) && r1 == v1);
        CHECK(reader.ReadU32(&r2) && r2 == v2);
        CHECK(reader.ReadI64(&r3) && r3 == v3);
        CHECK(reader.ReadBytes(readRaw, sizeof(readRaw)));
        CHECK(std::memcmp(raw, readRaw, sizeof(raw)) == 0);
        CHECK(reader.Empty());
    }
}

void TestRandomVectorStringMap() {
    Rng rng(0x123456789ABCDEFull);
    Vector<int> vector;
    for (int round = 0; round < 20000; ++round) {
        const u32 op = rng.Below(8);
        if (op == 0 || (op == 1 && vector.size() < 1024)) {
            const int value = static_cast<int>(rng.Next() & 0xFFFFu);
            const bool ok = vector.push_back(value);
            CHECK(ok);
        } else if (op == 2 && !vector.empty()) {
            CHECK(vector.pop_back());
        } else if (op == 3) {
            CHECK(vector.reserve(static_cast<usize>(rng.Below(2048))));
        } else if (op == 4) {
            const usize newSize = static_cast<usize>(rng.Below(1024));
            CHECK(vector.resize(newSize));
            CHECK(vector.size() == newSize);
        } else if (op == 5 && !vector.empty()) {
            const usize index = static_cast<usize>(rng.Below(static_cast<u32>(vector.size())));
            CHECK(vector.at(index) != nullptr);
            CHECK(vector[index] == *vector.at(index));
        } else if (op == 6) {
            Vector<int> copy(vector);
            CHECK(copy.size() == vector.size());
            if (!vector.empty()) {
                CHECK(copy[0] == vector[0]);
                CHECK(copy[vector.size() - 1] == vector[vector.size() - 1]);
            }
        } else if (op == 7) {
            vector.clear();
            CHECK(vector.empty());
        }
        CHECK(vector.size() <= vector.capacity());
    }
    CHECK(vector.at(vector.size()) == nullptr);

    String text;
    for (int round = 0; round < 15000; ++round) {
        const u32 op = rng.Below(6);
        if (op == 0) {
            const char c = static_cast<char>('a' + rng.Below(26));
            CHECK(text.push_back(c));
        } else if (op == 1) {
            const char chunk[5] = {
                static_cast<char>('a' + rng.Below(26)),
                static_cast<char>('a' + rng.Below(26)),
                static_cast<char>('a' + rng.Below(26)),
                static_cast<char>('a' + rng.Below(26)), '\0'};
            CHECK(text.append(chunk));
        } else if (op == 2) {
            CHECK(text.find('z') == kInvalidIndex || text.find('z') < text.size());
        } else if (op == 3) {
            const String copy(text);
            CHECK(copy == text);
            CHECK(copy.size() == text.size());
            CHECK(copy.c_str()[copy.size()] == '\0');
        } else if (op == 4) {
            const String sub = text.substr(static_cast<usize>(rng.Below(static_cast<u32>(text.size() + 1))), 5);
            CHECK(sub.size() <= 5);
        } else if (op == 5 && text.size() > 256) {
            text.clear();
            CHECK(text.empty());
        }
    }

    HashMap<int, int> map;
    for (int round = 0; round < 20000; ++round) {
        const int key = static_cast<int>(rng.Below(512));
        const int value = static_cast<int>(rng.Below(100000));
        const u32 op = rng.Below(5);
        if (op == 0) {
            CHECK(map.insert(key, value));
        } else if (op == 1) {
            const bool inserted = map.try_insert(key, value);
            (void)inserted;
        } else if (op == 2) {
            const int* found = map.find(key);
            if (found != nullptr) {
                CHECK(*found >= 0);
            }
        } else if (op == 3) {
            (void)map.erase(key);
        } else {
            if (!map.empty()) {
                CHECK(map.size() > 0);
            }
            CHECK(map.contains(key) == (map.find(key) != nullptr));
        }
        CHECK(map.size() <= map.capacity());
    }
    // Self-aliasing insert/operator[] must survive rehash.
    HashMap<String, int> aliased;
    CHECK(aliased.insert(String("seed"), 1));
    for (int i = 0; i < 512; ++i) {
        const char name[16] = {'k', static_cast<char>('a' + (i % 26)),
                               static_cast<char>('a' + ((i / 26) % 26)), '\0'};
        CHECK(aliased.insert(String(name), i));
    }
    auto it = aliased.begin();
    if (it != aliased.end()) {
        CHECK(aliased.insert(it->key, 42));
    }
    CHECK(aliased.find_entry(String("seed")) != nullptr);
}

} // namespace

int main() {
    ftl::sf::diag::SetEnabled(false);
    TestRandomFraming();
    TestRandomCodecs();
    TestRandomVectorStringMap();
    std::printf("sf fuzz tests passed (%d checks)\n", gChecks);
    return 0;
}
