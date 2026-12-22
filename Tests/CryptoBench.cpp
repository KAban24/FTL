// Crypto throughput benchmark for the core release crypto facade.
// Measures one-shot hash/stream/AEAD primitives on deterministic buffers.

#include "ftl.hpp"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {

using namespace ftl;
using Clock = std::chrono::steady_clock;

constexpr Size kMaxBytes = 1u << 20;

volatile Uint64 gSink = 0;
alignas(64) Uint8 gInput[kMaxBytes];
alignas(64) Uint8 gOutput[kMaxBytes + 64];
alignas(64) Uint8 gRestored[kMaxBytes + 64];

double SecondsSince(Clock::time_point start) {
    return std::chrono::duration<double>(Clock::now() - start).count();
}

template <typename Fn>
void Bench(const char* name, Size bytes, Fn&& fn) {
    constexpr double kTargetSeconds = 0.12;
    int batch = 1;
    for (int i = 0; i < 2; ++i) {
        gSink ^= static_cast<Uint64>(fn());
    }
    Clock::time_point start = Clock::now();
    Uint64 acc = 0;
    for (int i = 0; i < batch; ++i) {
        acc ^= static_cast<Uint64>(fn());
    }
    double elapsed = SecondsSince(start);
    while (elapsed < kTargetSeconds && batch < (1 << 20)) {
        batch *= 2;
        start = Clock::now();
        for (int i = 0; i < batch; ++i) {
            acc ^= static_cast<Uint64>(fn());
        }
        elapsed = SecondsSince(start);
    }
    gSink ^= acc;
    const double totalBytes =
        static_cast<double>(bytes) * static_cast<double>(batch);
    const double gbs = totalBytes / elapsed / 1.0e9;
    std::printf("CRYPTO_BENCH alg=%-22s size=%8zu gbps=%8.3f ns_per_byte=%8.3f\n",
                name, bytes, gbs, elapsed * 1.0e9 / totalBytes);
}

Uint8 Hash(Size bytes, int kind) {
    Uint8 digest[64] = {};
    switch (kind) {
    case 0:
        (void)crypto::Sha256Digest(gInput, bytes, digest);
        break;
    case 1:
        (void)crypto::Sha512Digest(gInput, bytes, digest);
        break;
    case 2:
        (void)crypto::Sha3_256Digest(gInput, bytes, digest);
        break;
    case 3:
        (void)crypto::Blake2bDigest(gInput, bytes, digest, 64);
        break;
    case 4:
        (void)crypto::Blake2sDigest(gInput, bytes, digest, 32);
        break;
    default:
        (void)crypto::Blake3Hash(gInput, bytes, digest, 32);
        break;
    }
    return digest[0];
}

} // namespace

int main() {
    for (Size i = 0; i < kMaxBytes; ++i) {
        gInput[i] = static_cast<Uint8>((i * 131u + 17u) & 0xFFu);
    }
    Uint8 key[64];
    Uint8 nonce[24];
    Uint8 aad[64];
    for (Size i = 0; i < sizeof(key); ++i) {
        key[i] = static_cast<Uint8>(i * 7u + 1u);
    }
    for (Size i = 0; i < sizeof(nonce); ++i) {
        nonce[i] = static_cast<Uint8>(i * 5u + 3u);
    }
    for (Size i = 0; i < sizeof(aad); ++i) {
        aad[i] = static_cast<Uint8>(i * 3u + 5u);
    }
    Uint8 tag[16] = {};
    Uint8 counter[16] = {};

    const Size sizes[] = {64u, 1024u, 65536u, 1048576u};
    for (Size size : sizes) {
        Bench("sha256", size, [&]() { return Hash(size, 0); });
        Bench("sha512", size, [&]() { return Hash(size, 1); });
        Bench("blake2b-512", size, [&]() { return Hash(size, 3); });
        Bench("blake3", size, [&]() { return Hash(size, 5); });
    }
    Bench("sha3-256", 65536u, [&]() { return Hash(65536u, 2); });
    Bench("blake2s-256", 65536u, [&]() { return Hash(65536u, 4); });

    for (Size size : {static_cast<Size>(65536u), static_cast<Size>(1048576u)}) {
        Bench("chacha20", size, [&]() {
            (void)crypto::ChaCha20Xor(key, 1u, nonce, gInput, gOutput, size);
            return gOutput[0] ^ gOutput[size - 1];
        });
        Bench("poly1305", size, [&]() {
            (void)crypto::Poly1305Mac(key, 32u, gInput, size, tag);
            return tag[0];
        });
        Bench("chacha20-poly1305-seal", size, [&]() {
            (void)crypto::ChaCha20Poly1305Seal(key, 32u, nonce, aad,
                                               sizeof(aad), gInput, size,
                                               gOutput, tag);
            return static_cast<Uint8>(tag[0] ^ gOutput[0]);
        });
        Bench("chacha20-poly1305-open", size, [&]() {
            (void)crypto::ChaCha20Poly1305Open(key, 32u, nonce, aad,
                                               sizeof(aad), gOutput, size, tag,
                                               gRestored);
            return gRestored[0];
        });
        Bench("xchacha20-poly1305-seal", size, [&]() {
            (void)crypto::XChaCha20Poly1305Seal(key, 32u, nonce, aad,
                                                sizeof(aad), gInput, size,
                                                gOutput, tag);
            return static_cast<Uint8>(tag[0] ^ gOutput[0]);
        });
    }

    crypto::Aes128 aes128;
    crypto::Aes256 aes256;
    crypto::Aes128Gcm gcm128;
    crypto::Aes256Gcm gcm256;
    (void)aes128.Init(key, 16u);
    (void)aes256.Init(key, 32u);
    (void)gcm128.Init(key, 16u);
    (void)gcm256.Init(key, 32u);
    for (Size size : {static_cast<Size>(64u), static_cast<Size>(1024u),
                       static_cast<Size>(65536u), static_cast<Size>(1048576u)}) {
        Bench("aes128-ctr", size, [&]() {
            (void)crypto::Aes128CtrXor(aes128, counter, gInput, gOutput, size);
            return gOutput[0] ^ gOutput[size - 1];
        });
        Bench("aes256-ctr", size, [&]() {
            (void)crypto::Aes256CtrXor(aes256, counter, gInput, gOutput, size);
            return gOutput[0] ^ gOutput[size - 1];
        });
        Bench("aes128-gcm-seal", size, [&]() {
            (void)gcm128.Seal(nonce, 12u, aad, sizeof(aad), gInput, size,
                              gOutput, tag);
            return static_cast<Uint8>(tag[0] ^ gOutput[0]);
        });
        Bench("aes128-gcm-open", size, [&]() {
            const bool ok = gcm128.Open(nonce, 12u, aad, sizeof(aad), gOutput,
                                        size, tag, gRestored);
            if (!ok) {
                std::fprintf(stderr, "FAIL: aes128-gcm-open auth failed\n");
                std::abort();
            }
            return gRestored[0];
        });
        Bench("aes256-gcm-seal", size, [&]() {
            (void)gcm256.Seal(nonce, 12u, aad, sizeof(aad), gInput, size,
                              gOutput, tag);
            return static_cast<Uint8>(tag[0] ^ gOutput[0]);
        });
        Bench("aes256-gcm-open", size, [&]() {
            const bool ok = gcm256.Open(nonce, 12u, aad, sizeof(aad), gOutput,
                                        size, tag, gRestored);
            if (!ok) {
                std::fprintf(stderr, "FAIL: aes256-gcm-open auth failed\n");
                std::abort();
            }
            return gRestored[0];
        });
    }

    Bench("pbkdf2-hmac-sha256-1000", 1000u, [&]() {
        u8 out[32];
        (void)crypto::Pbkdf2HmacSha256(key, 32u, nonce, 12u, 1000u, out,
                                       sizeof(out));
        return out[0];
    });

    crypto::AsconAead128 ascon;
    (void)ascon.Init(key, 16u);
    for (Size size : {static_cast<Size>(65536u), static_cast<Size>(1048576u)}) {
        Bench("ascon-aead128-seal", size, [&]() {
            (void)ascon.Seal(nonce, aad, sizeof(aad), gInput, size, gOutput,
                             tag);
            return static_cast<Uint8>(tag[0] ^ gOutput[0]);
        });
        Bench("siphash24", size, [&]() {
            (void)crypto::SipHash24Mac(key, 16u, gInput, size, tag);
            return tag[0];
        });
    }
    return static_cast<int>(gSink & 1u);
}
