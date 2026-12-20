#pragma once

// ChaCha20, Poly1305 and ChaCha20-Poly1305 AEAD (RFC 8439).
// ChaCha20, Poly1305 и AEAD ChaCha20-Poly1305 по RFC 8439.

#include "crypto_detail.hpp"
#include "sha256.hpp"

namespace ftl::sf {

namespace detail {

inline void ChaChaQuarterRound(u32& a, u32& b, u32& c, u32& d) noexcept {
    a = static_cast<u32>(a + b);
    d = CryptoRotl32(static_cast<u32>(d ^ a), 16);
    c = static_cast<u32>(c + d);
    b = CryptoRotl32(static_cast<u32>(b ^ c), 12);
    a = static_cast<u32>(a + b);
    d = CryptoRotl32(static_cast<u32>(d ^ a), 8);
    c = static_cast<u32>(c + d);
    b = CryptoRotl32(static_cast<u32>(b ^ c), 7);
}

inline void Poly1305Block(u32 h[5], const u32 r[5], const u8* block,
                          u32 hibit) noexcept {
    const u32 mask26 = 0x3ffffffu;
    u32 h0 = static_cast<u32>(h[0] + (CryptoLoadLE32(block) & mask26));
    u32 h1 = static_cast<u32>(h[1] +
                              ((CryptoLoadLE32(block + 3) >> 2) & mask26));
    u32 h2 = static_cast<u32>(h[2] +
                              ((CryptoLoadLE32(block + 6) >> 4) & mask26));
    u32 h3 = static_cast<u32>(h[3] +
                              ((CryptoLoadLE32(block + 9) >> 6) & mask26));
    u32 h4 = static_cast<u32>(h[4] + ((CryptoLoadLE32(block + 12) >> 8) |
                                      hibit));
    u32 r0 = r[0];
    u32 r1 = r[1];
    u32 r2 = r[2];
    u32 r3 = r[3];
    u32 r4 = r[4];
    u32 s1 = static_cast<u32>(r1 * 5u);
    u32 s2 = static_cast<u32>(r2 * 5u);
    u32 s3 = static_cast<u32>(r3 * 5u);
    u32 s4 = static_cast<u32>(r4 * 5u);

    u64 d0 = static_cast<u64>(h0) * r0 + static_cast<u64>(h1) * s4 +
             static_cast<u64>(h2) * s3 + static_cast<u64>(h3) * s2 +
             static_cast<u64>(h4) * s1;
    u64 d1 = static_cast<u64>(h0) * r1 + static_cast<u64>(h1) * r0 +
             static_cast<u64>(h2) * s4 + static_cast<u64>(h3) * s3 +
             static_cast<u64>(h4) * s2;
    u64 d2 = static_cast<u64>(h0) * r2 + static_cast<u64>(h1) * r1 +
             static_cast<u64>(h2) * r0 + static_cast<u64>(h3) * s4 +
             static_cast<u64>(h4) * s3;
    u64 d3 = static_cast<u64>(h0) * r3 + static_cast<u64>(h1) * r2 +
             static_cast<u64>(h2) * r1 + static_cast<u64>(h3) * r0 +
             static_cast<u64>(h4) * s4;
    u64 d4 = static_cast<u64>(h0) * r4 + static_cast<u64>(h1) * r3 +
             static_cast<u64>(h2) * r2 + static_cast<u64>(h3) * r1 +
             static_cast<u64>(h4) * r0;

    u64 c = d0 >> 26;
    u64 w0 = d0 & mask26;
    d1 += c;
    c = d1 >> 26;
    u64 w1 = d1 & mask26;
    d2 += c;
    c = d2 >> 26;
    u64 w2 = d2 & mask26;
    d3 += c;
    c = d3 >> 26;
    u64 w3 = d3 & mask26;
    d4 += c;
    c = d4 >> 26;
    u64 w4 = d4 & mask26;
    w0 += c * 5u;
    c = w0 >> 26;
    w0 &= mask26;
    w1 += c;

    h[0] = static_cast<u32>(w0);
    h[1] = static_cast<u32>(w1);
    h[2] = static_cast<u32>(w2);
    h[3] = static_cast<u32>(w3);
    h[4] = static_cast<u32>(w4);
}

} // namespace detail

inline bool ChaCha20Block(const u8* key, u32 counter, const u8* nonce,
                          u8* out) noexcept {
    if (key == nullptr || nonce == nullptr || out == nullptr) {
        return false;
    }
    u32 state[16];
    state[0] = 0x61707865u;
    state[1] = 0x3320646eu;
    state[2] = 0x79622d32u;
    state[3] = 0x6b206574u;
    for (usize i = 0; i < 8; ++i) {
        state[4 + i] = detail::CryptoLoadLE32(key + i * 4);
    }
    state[12] = counter;
    for (usize i = 0; i < 3; ++i) {
        state[13 + i] = detail::CryptoLoadLE32(nonce + i * 4);
    }
    u32 x[16];
    for (usize i = 0; i < 16; ++i) {
        x[i] = state[i];
    }
    for (usize round = 0; round < 10; ++round) {
        detail::ChaChaQuarterRound(x[0], x[4], x[8], x[12]);
        detail::ChaChaQuarterRound(x[1], x[5], x[9], x[13]);
        detail::ChaChaQuarterRound(x[2], x[6], x[10], x[14]);
        detail::ChaChaQuarterRound(x[3], x[7], x[11], x[15]);
        detail::ChaChaQuarterRound(x[0], x[5], x[10], x[15]);
        detail::ChaChaQuarterRound(x[1], x[6], x[11], x[12]);
        detail::ChaChaQuarterRound(x[2], x[7], x[8], x[13]);
        detail::ChaChaQuarterRound(x[3], x[4], x[9], x[14]);
    }
    for (usize i = 0; i < 16; ++i) {
        detail::CryptoStoreLE32(out + i * 4,
                                static_cast<u32>(x[i] + state[i]));
    }
    detail::CryptoSecureZero(state, sizeof(state));
    detail::CryptoSecureZero(x, sizeof(x));
    return true;
}

inline bool ChaCha20Xor(const u8* key, u32 counter, const u8* nonce,
                        const u8* in, u8* out, usize len) noexcept {
    if (key == nullptr || nonce == nullptr) {
        return false;
    }
    if (len == 0) {
        return true;
    }
    if (in == nullptr || out == nullptr) {
        return false;
    }
    u64 blocks = static_cast<u64>(len / 64);
    if (len % 64 != 0) {
        ++blocks;
    }
    u64 capacity = static_cast<u64>(0xFFFFFFFFu) -
                   static_cast<u64>(counter) + 1u;
    if (blocks > capacity) {
        return false;
    }
    u8 block[64];
    usize offset = 0;
    u32 ctr = counter;
    while (offset < len) {
        if (!ChaCha20Block(key, ctr, nonce, block)) {
            detail::CryptoSecureZero(block, sizeof(block));
            return false;
        }
        usize remaining = len - offset;
        usize take = remaining < 64 ? remaining : 64;
        for (usize i = 0; i < take; ++i) {
            out[offset + i] = static_cast<u8>(in[offset + i] ^ block[i]);
        }
        offset += take;
        ++ctr;
    }
    detail::CryptoSecureZero(block, sizeof(block));
    return true;
}

class ChaCha20 {
public:
    static constexpr usize kKeySize = 32;
    static constexpr usize kNonceSize = 12;
    static constexpr usize kBlockSize = 64;

    ChaCha20() noexcept
        : key_{}, nonce_{}, stream_{}, counter_(0), used_(kBlockSize),
          exhausted_(false), initialized_(false) {}

    ~ChaCha20() noexcept { Zeroize(); }

    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }

    bool Init(const u8* key, const u8* nonce, u32 counter = 0) noexcept {
        Zeroize();
        initialized_ = false;
        if (key == nullptr || nonce == nullptr) {
            return false;
        }
        detail::CryptoCopy(key_, key, kKeySize);
        detail::CryptoCopy(nonce_, nonce, kNonceSize);
        counter_ = counter;
        used_ = kBlockSize;
        exhausted_ = false;
        detail::CryptoZero(stream_, sizeof(stream_));
        initialized_ = true;
        return true;
    }

    bool SetCounter(u32 counter) noexcept {
        if (!initialized_) {
            return false;
        }
        counter_ = counter;
        used_ = kBlockSize;
        exhausted_ = false;
        detail::CryptoSecureZero(stream_, sizeof(stream_));
        return true;
    }

    bool Seek(u64 blockIndex) noexcept {
        if (!initialized_ || blockIndex > 0xFFFFFFFFull) {
            return false;
        }
        return SetCounter(static_cast<u32>(blockIndex));
    }

    u32 Counter() const noexcept { return counter_; }

    // Generates one block at the current position and advances the counter.
    bool Block(u8* out) noexcept {
        if (!initialized_ || out == nullptr || exhausted_) {
            return false;
        }
        if (!ChaCha20Block(key_, counter_, nonce_, out)) {
            return false;
        }
        if (counter_ == 0xFFFFFFFFu) {
            exhausted_ = true;
        } else {
            ++counter_;
        }
        return true;
    }

    // XORs an arbitrary-length chunk; leftover keystream is kept for next call.
    bool Xor(const u8* in, u8* out, usize len) noexcept {
        if (!initialized_) {
            return false;
        }
        if (len == 0) {
            return true;
        }
        if (in == nullptr || out == nullptr) {
            return false;
        }
        u64 prefetched = used_ < kBlockSize ? kBlockSize - used_ : 0;
        if (static_cast<u64>(len) > prefetched) {
            u64 bytesAfter = static_cast<u64>(len) - prefetched;
            u64 blocksNeeded = bytesAfter / kBlockSize +
                               ((bytesAfter % kBlockSize) != 0 ? 1u : 0u);
            u64 available = exhausted_
                                ? 0u
                                : static_cast<u64>(0xFFFFFFFFu) -
                                      static_cast<u64>(counter_) + 1u;
            if (blocksNeeded > available) {
                return false;
            }
        }
        usize offset = 0;
        if (used_ < kBlockSize) {
            usize available = kBlockSize - used_;
            usize take = len < available ? len : available;
            for (usize i = 0; i < take; ++i) {
                out[i] = static_cast<u8>(in[i] ^ stream_[used_ + i]);
            }
            used_ += take;
            offset += take;
        }
        while (offset < len) {
            if (!ChaCha20Block(key_, counter_, nonce_, stream_)) {
                detail::CryptoSecureZero(stream_, sizeof(stream_));
                return false;
            }
            if (counter_ == 0xFFFFFFFFu) {
                exhausted_ = true;
            } else {
                ++counter_;
            }
            usize remaining = len - offset;
            usize take = remaining < kBlockSize ? remaining : kBlockSize;
            for (usize i = 0; i < take; ++i) {
                out[offset + i] =
                    static_cast<u8>(in[offset + i] ^ stream_[i]);
            }
            used_ = take;
            offset += take;
        }
        return true;
    }

private:
    u8 key_[kKeySize];
    u8 nonce_[kNonceSize];
    u8 stream_[kBlockSize];
    u32 counter_;
    usize used_;
    bool exhausted_;
    bool initialized_;
};

class Poly1305 {
public:
    static constexpr usize kKeySize = 32;
    static constexpr usize kTagSize = 16;
    static constexpr usize kBlockSize = 16;

    Poly1305() noexcept
        : r_{}, h_{}, pad_{}, buffer_{}, leftover_(0), initialized_(false),
          finalized_(false) {}

    ~Poly1305() noexcept { Zeroize(); }

    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }

    bool Init(const void* key, usize keyLen = kKeySize) noexcept {
        Zeroize();
        initialized_ = false;
        finalized_ = false;
        if (key == nullptr || keyLen != kKeySize) {
            return false;
        }
        const u8* k = static_cast<const u8*>(key);
        u32 t0 = detail::CryptoLoadLE32(k);
        u32 t1 = detail::CryptoLoadLE32(k + 4);
        u32 t2 = detail::CryptoLoadLE32(k + 8);
        u32 t3 = detail::CryptoLoadLE32(k + 12);
        r_[0] = t0 & 0x3ffffffu;
        r_[1] = static_cast<u32>(((t0 >> 26) | (t1 << 6)) & 0x3ffff03u);
        r_[2] = static_cast<u32>(((t1 >> 20) | (t2 << 12)) & 0x3ffc0ffu);
        r_[3] = static_cast<u32>(((t2 >> 14) | (t3 << 18)) & 0x3f03fffu);
        r_[4] = static_cast<u32>((t3 >> 8) & 0x00fffffu);
        pad_[0] = detail::CryptoLoadLE32(k + 16);
        pad_[1] = detail::CryptoLoadLE32(k + 20);
        pad_[2] = detail::CryptoLoadLE32(k + 24);
        pad_[3] = detail::CryptoLoadLE32(k + 28);
        initialized_ = true;
        Reset();
        return true;
    }

    void Reset() noexcept {
        if (!initialized_) {
            return;
        }
        detail::CryptoSecureZero(h_, sizeof(h_));
        detail::CryptoSecureZero(buffer_, sizeof(buffer_));
        leftover_ = 0;
        finalized_ = false;
    }

    bool Update(const void* data, usize size) noexcept {
        if (!initialized_ || finalized_) {
            return false;
        }
        if (size == 0) {
            return true;
        }
        if (data == nullptr) {
            return false;
        }
        const u8* input = static_cast<const u8*>(data);
        if (leftover_ != 0) {
            usize need = kBlockSize - leftover_;
            usize take = size < need ? size : need;
            detail::CryptoCopy(buffer_ + leftover_, input, take);
            leftover_ += take;
            input += take;
            size -= take;
            if (leftover_ == kBlockSize) {
                detail::Poly1305Block(h_, r_, buffer_, 1u << 24);
                leftover_ = 0;
            }
        }
        while (size >= kBlockSize) {
            detail::Poly1305Block(h_, r_, input, 1u << 24);
            input += kBlockSize;
            size -= kBlockSize;
        }
        if (size != 0) {
            detail::CryptoCopy(buffer_, input, size);
            leftover_ = size;
        }
        return true;
    }

    bool Final(u8* tag) noexcept {
        if (!initialized_ || finalized_ || tag == nullptr) {
            return false;
        }
        if (leftover_ != 0) {
            buffer_[leftover_] = 1u;
            detail::CryptoZero(buffer_ + leftover_ + 1, kBlockSize - leftover_ - 1);
            detail::Poly1305Block(h_, r_, buffer_, 0);
            leftover_ = 0;
        }
        const u64 mask26 = 0x3ffffffu;
        u64 h0 = h_[0];
        u64 h1 = h_[1];
        u64 h2 = h_[2];
        u64 h3 = h_[3];
        u64 h4 = h_[4];
        u64 c = h0 >> 26;
        h0 &= mask26;
        h1 += c;
        c = h1 >> 26;
        h1 &= mask26;
        h2 += c;
        c = h2 >> 26;
        h2 &= mask26;
        h3 += c;
        c = h3 >> 26;
        h3 &= mask26;
        h4 += c;
        c = h4 >> 26;
        h4 &= mask26;
        h0 += c * 5u;
        c = h0 >> 26;
        h0 &= mask26;
        h1 += c;

        u64 g0 = h0 + 5u;
        c = g0 >> 26;
        g0 &= mask26;
        u64 g1 = h1 + c;
        c = g1 >> 26;
        g1 &= mask26;
        u64 g2 = h2 + c;
        c = g2 >> 26;
        g2 &= mask26;
        u64 g3 = h3 + c;
        c = g3 >> 26;
        g3 &= mask26;
        u64 g4 = h4 + c - (1ull << 26);
        u64 selectMask = (g4 >> 63) - 1u;
        u64 keepMask = ~selectMask;
        h0 = (h0 & keepMask) | (g0 & selectMask);
        h1 = (h1 & keepMask) | (g1 & selectMask);
        h2 = (h2 & keepMask) | (g2 & selectMask);
        h3 = (h3 & keepMask) | (g3 & selectMask);
        h4 = (h4 & keepMask) | (g4 & selectMask);

        u64 word0 = (h0 | (h1 << 26)) & 0xFFFFFFFFull;
        u64 word1 = ((h1 >> 6) | (h2 << 20)) & 0xFFFFFFFFull;
        u64 word2 = ((h2 >> 12) | (h3 << 14)) & 0xFFFFFFFFull;
        u64 word3 = ((h3 >> 18) | (h4 << 8)) & 0xFFFFFFFFull;

        u64 carry = word0 + static_cast<u64>(pad_[0]);
        u32 out0 = static_cast<u32>(carry);
        carry = word1 + static_cast<u64>(pad_[1]) + (carry >> 32);
        u32 out1 = static_cast<u32>(carry);
        carry = word2 + static_cast<u64>(pad_[2]) + (carry >> 32);
        u32 out2 = static_cast<u32>(carry);
        carry = word3 + static_cast<u64>(pad_[3]) + (carry >> 32);
        u32 out3 = static_cast<u32>(carry);
        detail::CryptoStoreLE32(tag, out0);
        detail::CryptoStoreLE32(tag + 4, out1);
        detail::CryptoStoreLE32(tag + 8, out2);
        detail::CryptoStoreLE32(tag + 12, out3);
        detail::CryptoSecureZero(h_, sizeof(h_));
        detail::CryptoSecureZero(buffer_, sizeof(buffer_));
        finalized_ = true;
        return true;
    }

    static bool Compute(const void* key, usize keyLen, const void* msg,
                        usize msgLen, u8* tag) noexcept {
        Poly1305 poly;
        if (!poly.Init(key, keyLen)) {
            return false;
        }
        if (!poly.Update(msg, msgLen)) {
            return false;
        }
        return poly.Final(tag);
    }

private:
    u32 r_[5];
    u32 h_[5];
    u32 pad_[4];
    u8 buffer_[kBlockSize];
    usize leftover_;
    bool initialized_;
    bool finalized_;
};

inline bool Poly1305Mac(const void* key, usize keyLen, const void* msg,
                        usize msgLen, u8* tag) noexcept {
    return Poly1305::Compute(key, keyLen, msg, msgLen, tag);
}

namespace detail {

inline bool ChaCha20Poly1305Tag(const u8* key, const u8* nonce,
                                const u8* aad, usize aadLen,
                                const u8* ciphertext, usize ctLen,
                                u8* tag) noexcept {
    u8 block[64];
    if (!ChaCha20Block(key, 0, nonce, block)) {
        CryptoSecureZero(block, sizeof(block));
        return false;
    }
    Poly1305 poly;
    if (!poly.Init(block, 32)) {
        CryptoSecureZero(block, sizeof(block));
        return false;
    }
    CryptoSecureZero(block, sizeof(block));
    static constexpr u8 kZeros[16] = {0};
    bool ok = poly.Update(aad, aadLen);
    usize pad = (16u - (aadLen % 16u)) % 16u;
    if (ok && pad != 0) {
        ok = poly.Update(kZeros, pad);
    }
    if (ok) {
        ok = poly.Update(ciphertext, ctLen);
    }
    pad = (16u - (ctLen % 16u)) % 16u;
    if (ok && pad != 0) {
        ok = poly.Update(kZeros, pad);
    }
    // RFC 8439 encodes AAD/ciphertext lengths in bytes, not bits.
    u8 lengths[16];
    CryptoStoreLE64(lengths, static_cast<u64>(aadLen));
    CryptoStoreLE64(lengths + 8, static_cast<u64>(ctLen));
    if (ok) {
        ok = poly.Update(lengths, sizeof(lengths));
    }
    if (ok) {
        ok = poly.Final(tag);
    }
    return ok;
}

} // namespace detail

// RFC 8439 AEAD with a 96-bit nonce and 128-bit tag. Seal/Open support exact
// in-place buffers (in == out) or disjoint buffers, but not partial overlap.
class ChaCha20Poly1305 {
public:
    static constexpr usize kKeySize = 32;
    static constexpr usize kNonceSize = 12;
    static constexpr usize kTagSize = 16;

    ChaCha20Poly1305() noexcept : key_{}, initialized_(false) {}
    ~ChaCha20Poly1305() noexcept { Zeroize(); }

    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }

    bool Init(const void* key, usize keyLen = kKeySize) noexcept {
        Zeroize();
        initialized_ = false;
        if (key == nullptr || keyLen != kKeySize) {
            return false;
        }
        detail::CryptoCopy(key_, static_cast<const u8*>(key), kKeySize);
        initialized_ = true;
        return true;
    }

    bool IsInitialized() const noexcept { return initialized_; }

    bool Seal(const u8* nonce, const u8* aad, usize aadLen,
              const u8* plaintext, usize plaintextLen, u8* ciphertext,
              u8* tag) const noexcept {
        if (!initialized_) {
            return false;
        }
        if (nonce == nullptr || tag == nullptr) {
            return false;
        }
        if (aadLen != 0 && aad == nullptr) {
            return false;
        }
        if (plaintextLen != 0 &&
            (plaintext == nullptr || ciphertext == nullptr)) {
            return false;
        }
        if (ciphertext == nullptr && plaintextLen == 0) {
            // Empty plaintext: ChaCha20Xor does not touch the pointers.
        }
        if (plaintextLen != 0 &&
            !ChaCha20Xor(key_, 1u, nonce, plaintext, ciphertext,
                         plaintextLen)) {
            return false;
        }
        return detail::ChaCha20Poly1305Tag(key_, nonce, aad, aadLen,
                                           ciphertext, plaintextLen, tag);
    }

    bool Open(const u8* nonce, const u8* aad, usize aadLen,
              const u8* ciphertext, usize ciphertextLen, const u8* tag,
              u8* plaintext) const noexcept {
        if (!initialized_) {
            return false;
        }
        if (nonce == nullptr || tag == nullptr) {
            return false;
        }
        if (aadLen != 0 && aad == nullptr) {
            return false;
        }
        if (ciphertextLen != 0 &&
            (ciphertext == nullptr || plaintext == nullptr)) {
            return false;
        }
        u8 expected[kTagSize];
        if (!detail::ChaCha20Poly1305Tag(key_, nonce, aad, aadLen, ciphertext,
                                         ciphertextLen, expected)) {
            return false;
        }
        bool valid = ConstantTimeEqual(expected, tag, kTagSize);
        detail::CryptoSecureZero(expected, sizeof(expected));
        if (!valid) {
            return false;
        }
        if (ciphertextLen != 0 &&
            !ChaCha20Xor(key_, 1u, nonce, ciphertext, plaintext,
                         ciphertextLen)) {
            return false;
        }
        return true;
    }

    static bool SealWithKey(const void* key, usize keyLen, const u8* nonce,
                            const u8* aad, usize aadLen, const u8* plaintext,
                            usize plaintextLen, u8* ciphertext,
                            u8* tag) noexcept {
        ChaCha20Poly1305 aead;
        if (!aead.Init(key, keyLen)) {
            return false;
        }
        bool ok = aead.Seal(nonce, aad, aadLen, plaintext, plaintextLen,
                            ciphertext, tag);
        aead.Zeroize();
        return ok;
    }

    static bool OpenWithKey(const void* key, usize keyLen, const u8* nonce,
                            const u8* aad, usize aadLen,
                            const u8* ciphertext, usize ciphertextLen,
                            const u8* tag, u8* plaintext) noexcept {
        ChaCha20Poly1305 aead;
        if (!aead.Init(key, keyLen)) {
            return false;
        }
        bool ok = aead.Open(nonce, aad, aadLen, ciphertext, ciphertextLen, tag,
                            plaintext);
        aead.Zeroize();
        return ok;
    }

private:
    u8 key_[kKeySize];
    bool initialized_;
};

inline bool ChaCha20Poly1305Seal(const void* key, usize keyLen,
                                 const u8* nonce, const u8* aad, usize aadLen,
                                 const u8* plaintext, usize plaintextLen,
                                 u8* ciphertext, u8* tag) noexcept {
    return ChaCha20Poly1305::SealWithKey(key, keyLen, nonce, aad, aadLen,
                                         plaintext, plaintextLen, ciphertext,
                                         tag);
}

inline bool ChaCha20Poly1305Open(const void* key, usize keyLen,
                                 const u8* nonce, const u8* aad, usize aadLen,
                                 const u8* ciphertext, usize ciphertextLen,
                                 const u8* tag, u8* plaintext) noexcept {
    return ChaCha20Poly1305::OpenWithKey(key, keyLen, nonce, aad, aadLen,
                                         ciphertext, ciphertextLen, tag,
                                         plaintext);
}

} // namespace ftl::sf
