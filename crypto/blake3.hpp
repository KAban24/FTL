#pragma once

// BLAKE3 cryptographic hash: streaming/one-shot, XOF, keyed hash and
// derive_key modes. Portable scalar implementation, no SIMD required.
// BLAKE3: потоковый/одноразовый хеш, XOF, ключевой режим и derive_key.
// Internal key material/state is wiped on destruction and by Zeroize();
// caller-owned key buffers are not modified or wiped.

#include "crypto_detail.hpp"

namespace ftl::sf {

namespace detail {

inline constexpr u32 kBlake3Iv[8] = {
    0x6A09E667u, 0xBB67AE85u, 0x3C6EF372u, 0xA54FF53Au,
    0x510E527Fu, 0x9B05688Cu, 0x1F83D9ABu, 0x5BE0CD19u
};

inline constexpr u8 kBlake3Permutation[16] = {
    2, 6, 3, 10, 7, 0, 4, 13, 1, 11, 12, 5, 9, 14, 15, 8
};

inline constexpr u32 kBlake3ChunkStart = 1u;
inline constexpr u32 kBlake3ChunkEnd = 2u;
inline constexpr u32 kBlake3Parent = 4u;
inline constexpr u32 kBlake3Root = 8u;
inline constexpr u32 kBlake3KeyedHash = 16u;
inline constexpr u32 kBlake3DeriveKeyContext = 32u;
inline constexpr u32 kBlake3DeriveKeyMaterial = 64u;

inline void Blake3G(u32& a, u32& b, u32& c, u32& d, u32 mx,
                    u32 my) noexcept {
    a = static_cast<u32>(a + b + mx);
    d = CryptoRotr32(static_cast<u32>(d ^ a), 16);
    c = static_cast<u32>(c + d);
    b = CryptoRotr32(static_cast<u32>(b ^ c), 12);
    a = static_cast<u32>(a + b + my);
    d = CryptoRotr32(static_cast<u32>(d ^ a), 8);
    c = static_cast<u32>(c + d);
    b = CryptoRotr32(static_cast<u32>(b ^ c), 7);
}

inline void Blake3Round(u32 state[16], const u32 m[16]) noexcept {
    Blake3G(state[0], state[4], state[8], state[12], m[0], m[1]);
    Blake3G(state[1], state[5], state[9], state[13], m[2], m[3]);
    Blake3G(state[2], state[6], state[10], state[14], m[4], m[5]);
    Blake3G(state[3], state[7], state[11], state[15], m[6], m[7]);
    Blake3G(state[0], state[5], state[10], state[15], m[8], m[9]);
    Blake3G(state[1], state[6], state[11], state[12], m[10], m[11]);
    Blake3G(state[2], state[7], state[8], state[13], m[12], m[13]);
    Blake3G(state[3], state[4], state[9], state[14], m[14], m[15]);
}

inline void Blake3PermuteMessage(u32 m[16]) noexcept {
    u32 permuted[16];
    for (usize i = 0; i < 16; ++i) {
        permuted[i] = m[kBlake3Permutation[i]];
    }
    for (usize i = 0; i < 16; ++i) {
        m[i] = permuted[i];
    }
    CryptoSecureZero(permuted, sizeof(permuted));
}

inline void Blake3Compress(const u32 cv[8], const u8 block[64], u64 counter,
                           u32 blockLen, u32 flags, u32 out[16]) noexcept {
    u32 m[16];
    for (usize i = 0; i < 16; ++i) {
        m[i] = CryptoLoadLE32(block + i * 4);
    }
    u32 state[16];
    for (usize i = 0; i < 8; ++i) {
        state[i] = cv[i];
        state[i + 8] = kBlake3Iv[i];
    }
    state[12] = static_cast<u32>(counter);
    state[13] = static_cast<u32>(counter >> 32);
    state[14] = blockLen;
    state[15] = flags;
    for (usize round = 0; round < 7; ++round) {
        Blake3Round(state, m);
        if (round != 6) {
            Blake3PermuteMessage(m);
        }
    }
    for (usize i = 0; i < 8; ++i) {
        state[i] = static_cast<u32>(state[i] ^ state[i + 8]);
    }
    for (usize i = 0; i < 8; ++i) {
        state[i + 8] = static_cast<u32>(state[i + 8] ^ cv[i]);
    }
    for (usize i = 0; i < 16; ++i) {
        out[i] = state[i];
    }
    CryptoSecureZero(m, sizeof(m));
    CryptoSecureZero(state, sizeof(state));
}

struct Blake3Output {
    u32 inputCv[8];
    u8 block[64];
    u64 counter;
    u32 blockLen;
    u32 flags;
};

inline void Blake3OutputCv(const Blake3Output& output, u32 cv[8]) noexcept {
    u32 words[16];
    Blake3Compress(output.inputCv, output.block, output.counter,
                   output.blockLen, output.flags, words);
    for (usize i = 0; i < 8; ++i) {
        cv[i] = words[i];
    }
    CryptoSecureZero(words, sizeof(words));
}

inline void Blake3OutputRootBytes(const Blake3Output& output,
                                  u64 outputBlockCounter,
                                  u8 bytes[64]) noexcept {
    u32 words[16];
    Blake3Compress(output.inputCv, output.block, outputBlockCounter,
                   output.blockLen, output.flags | kBlake3Root, words);
    for (usize i = 0; i < 16; ++i) {
        CryptoStoreLE32(bytes + i * 4, words[i]);
    }
    CryptoSecureZero(words, sizeof(words));
}

inline void Blake3ParentOutput(const u32 leftCv[8], const u32 rightCv[8],
                               const u32 keyWords[8], u32 modeFlags,
                               Blake3Output& output) noexcept {
    for (usize i = 0; i < 8; ++i) {
        output.inputCv[i] = keyWords[i];
    }
    for (usize i = 0; i < 8; ++i) {
        CryptoStoreLE32(output.block + i * 4, leftCv[i]);
        CryptoStoreLE32(output.block + 32 + i * 4, rightCv[i]);
    }
    output.counter = 0;
    output.blockLen = 64;
    output.flags = static_cast<u32>(modeFlags | kBlake3Parent);
}

} // namespace detail

class Blake3 {
public:
    static constexpr usize kDigestSize = 32;
    static constexpr usize kKeySize = 32;
    static constexpr usize kBlockSize = 64;
    static constexpr usize kChunkSize = 1024;
    static constexpr usize kContextMaxSize = 0xFFFFFFFFu;
    static constexpr usize kMaxDepth = 54;

    Blake3() noexcept
        : keyWords_{}, modeFlags_(0), cvStack_{}, stackLen_(0),
          chunk_{}, chunkLen_(0), chunkCounter_(0), initialized_(false),
          finalized_(false) {
        Init();
    }
    ~Blake3() noexcept { Zeroize(); }

    bool Init() noexcept {
        Invalidate();
        u32 keyWords[8];
        for (usize i = 0; i < 8; ++i) {
            keyWords[i] = detail::kBlake3Iv[i];
        }
        bool ok = InitWithKeyWords(keyWords, 0);
        detail::CryptoSecureZero(keyWords, sizeof(keyWords));
        if (!ok) {
            Invalidate();
        }
        return ok;
    }

    bool InitKeyed(const void* key, usize keyLen = kKeySize) noexcept {
        Invalidate();
        if (key == nullptr || keyLen != kKeySize) {
            return false;
        }
        const u8* k = static_cast<const u8*>(key);
        u32 keyWords[8];
        for (usize i = 0; i < 8; ++i) {
            keyWords[i] = detail::CryptoLoadLE32(k + i * 4);
        }
        bool ok = InitWithKeyWords(keyWords, detail::kBlake3KeyedHash);
        detail::CryptoSecureZero(keyWords, sizeof(keyWords));
        if (!ok) {
            Invalidate();
        }
        return ok;
    }

    // ctx is an application/version context string; contextLen is in bytes.
    bool InitDeriveKey(const void* context, usize contextLen) noexcept {
        Invalidate();
        if (contextLen != 0 && context == nullptr) {
            return false;
        }
        if (static_cast<u64>(contextLen) > 0xFFFFFFFFull) {
            return false;
        }
        bool ok = false;
        u8 contextKey[32];
        u32 keyWords[8];
        detail::CryptoSecureZero(keyWords, sizeof(keyWords));
        Blake3 contextHasher;
        if (contextHasher.InitWithKeyWords(detail::kBlake3Iv,
                                            detail::kBlake3DeriveKeyContext) &&
            contextHasher.Update(context, contextLen) &&
            contextHasher.Final(contextKey, sizeof(contextKey))) {
            for (usize i = 0; i < 8; ++i) {
                keyWords[i] = detail::CryptoLoadLE32(contextKey + i * 4);
            }
            ok = InitWithKeyWords(keyWords, detail::kBlake3DeriveKeyMaterial);
        }
        contextHasher.Zeroize();
        detail::CryptoSecureZero(contextKey, sizeof(contextKey));
        detail::CryptoSecureZero(keyWords, sizeof(keyWords));
        if (!ok) {
            Invalidate();
        }
        return ok;
    }

    // Restores the initial hashing state of the configured mode and key.
    void Reset() noexcept {
        if (initialized_) {
            InitWithKeyWords(keyWords_, modeFlags_);
        }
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
        while (size != 0) {
            if (chunkLen_ == kChunkSize) {
                u32 chunkCv[8];
                ComputeChunkCv(chunk_, kChunkSize, chunkCounter_, chunkCv);
                if (chunkCounter_ == 0xFFFFFFFFFFFFFFFFull) {
                    detail::CryptoSecureZero(chunkCv, sizeof(chunkCv));
                    return false;
                }
                if (!PushChunkCv(chunkCv, chunkCounter_ + 1)) {
                    detail::CryptoSecureZero(chunkCv, sizeof(chunkCv));
                    return false;
                }
                ++chunkCounter_;
                chunkLen_ = 0;
                detail::CryptoSecureZero(chunkCv, sizeof(chunkCv));
            }
            usize space = kChunkSize - chunkLen_;
            usize take = size < space ? size : space;
            detail::CryptoCopy(chunk_ + chunkLen_, input, take);
            chunkLen_ += take;
            input += take;
            size -= take;
        }
        return true;
    }

    // Produces outLen bytes (default 32); outLen may be arbitrary for XOF use.
    bool Final(u8* out, usize outLen = kDigestSize) noexcept {
        if (!initialized_ || finalized_) {
            return false;
        }
        if (outLen != 0 && out == nullptr) {
            return false;
        }
        detail::Blake3Output root;
        FinalizeRoot(root);
        u64 blockCounter = 0;
        usize offset = 0;
        while (offset < outLen) {
            u8 blockBytes[64];
            detail::Blake3OutputRootBytes(root, blockCounter, blockBytes);
            usize remaining = outLen - offset;
            usize take = remaining < 64 ? remaining : 64;
            detail::CryptoCopy(out + offset, blockBytes, take);
            detail::CryptoSecureZero(blockBytes, sizeof(blockBytes));
            offset += take;
            ++blockCounter;
        }
        detail::CryptoSecureZero(&root, sizeof(root));
        finalized_ = true;
        return true;
    }

    // Wipes key material and buffered input of this object.
    void Zeroize() noexcept { detail::CryptoSecureZero(this, sizeof(*this)); }

    bool IsInitialized() const noexcept { return initialized_; }

    static bool Hash(const void* data, usize size, u8* out,
                     usize outLen = kDigestSize) noexcept {
        Blake3 hasher;
        const bool ok = hasher.Update(data, size) && hasher.Final(out, outLen);
        hasher.Zeroize();
        return ok;
    }

    static bool HashKeyed(const void* key, usize keyLen, const void* data,
                          usize size, u8* out,
                          usize outLen = kDigestSize) noexcept {
        Blake3 hasher;
        const bool ok = hasher.InitKeyed(key, keyLen) &&
                        hasher.Update(data, size) && hasher.Final(out, outLen);
        hasher.Zeroize();
        return ok;
    }

    static bool HashDeriveKey(const void* context, usize contextLen,
                              const void* data, usize size, u8* out,
                              usize outLen = kDigestSize) noexcept {
        Blake3 hasher;
        const bool ok = hasher.InitDeriveKey(context, contextLen) &&
                        hasher.Update(data, size) && hasher.Final(out, outLen);
        hasher.Zeroize();
        return ok;
    }

private:
    void Invalidate() noexcept {
        detail::CryptoSecureZero(this, sizeof(*this));
        initialized_ = false;
        finalized_ = false;
    }

    bool InitWithKeyWords(const u32 keyWordsIn[8], u32 modeFlags) noexcept {
        u32 localKey[8];
        for (usize i = 0; i < 8; ++i) {
            localKey[i] = keyWordsIn[i];
        }
        for (usize i = 0; i < 8; ++i) {
            keyWords_[i] = localKey[i];
        }
        detail::CryptoSecureZero(localKey, sizeof(localKey));
        modeFlags_ = modeFlags;
        stackLen_ = 0;
        chunkLen_ = 0;
        chunkCounter_ = 0;
        detail::CryptoSecureZero(cvStack_, sizeof(cvStack_));
        detail::CryptoSecureZero(chunk_, sizeof(chunk_));
        finalized_ = false;
        initialized_ = true;
        return true;
    }

    void ComputeChunkOutput(const u8* data, usize len, u64 chunkCounter,
                            detail::Blake3Output& output) const noexcept {
        u32 cv[8];
        for (usize i = 0; i < 8; ++i) {
            cv[i] = keyWords_[i];
        }
        usize blocks = (len == 0) ? 1 : (len + kBlockSize - 1) / kBlockSize;
        for (usize blockIndex = 0; blockIndex + 1 < blocks; ++blockIndex) {
            u32 flags = modeFlags_;
            if (blockIndex == 0) {
                flags = static_cast<u32>(flags | detail::kBlake3ChunkStart);
            }
            u32 words[16];
            detail::Blake3Compress(cv, data + blockIndex * kBlockSize,
                                   chunkCounter, 64, flags, words);
            for (usize i = 0; i < 8; ++i) {
                cv[i] = words[i];
            }
            detail::CryptoSecureZero(words, sizeof(words));
        }
        usize lastIndex = blocks - 1;
        usize lastOffset = lastIndex * kBlockSize;
        usize lastLen = len > lastOffset ? len - lastOffset : 0;
        for (usize i = 0; i < 8; ++i) {
            output.inputCv[i] = cv[i];
        }
        detail::CryptoSecureZero(cv, sizeof(cv));
        detail::CryptoSecureZero(output.block, sizeof(output.block));
        if (lastLen != 0) {
            detail::CryptoCopy(output.block, data + lastOffset, lastLen);
        }
        output.counter = chunkCounter;
        output.blockLen = static_cast<u32>(lastLen);
        u32 flags = modeFlags_;
        if (lastIndex == 0) {
            flags = static_cast<u32>(flags | detail::kBlake3ChunkStart);
        }
        flags = static_cast<u32>(flags | detail::kBlake3ChunkEnd);
        output.flags = flags;
    }

    void ComputeChunkCv(const u8* data, usize len, u64 chunkCounter,
                        u32 cvOut[8]) const noexcept {
        detail::Blake3Output output;
        ComputeChunkOutput(data, len, chunkCounter, output);
        detail::Blake3OutputCv(output, cvOut);
        detail::CryptoSecureZero(&output, sizeof(output));
    }

    bool PushChunkCv(const u32 cv[8], u64 totalChunks) noexcept {
        u32 newCv[8];
        for (usize i = 0; i < 8; ++i) {
            newCv[i] = cv[i];
        }
        u64 total = totalChunks;
        while ((total & 1u) == 0) {
            if (stackLen_ == 0) {
                detail::CryptoSecureZero(newCv, sizeof(newCv));
                return false;
            }
            u32 leftCv[8];
            --stackLen_;
            for (usize i = 0; i < 8; ++i) {
                leftCv[i] = cvStack_[stackLen_][i];
            }
            detail::Blake3Output parent;
            detail::Blake3ParentOutput(leftCv, newCv, keyWords_, modeFlags_,
                                       parent);
            detail::Blake3OutputCv(parent, newCv);
            total >>= 1;
            detail::CryptoSecureZero(leftCv, sizeof(leftCv));
            detail::CryptoSecureZero(&parent, sizeof(parent));
        }
        if (stackLen_ >= kMaxDepth) {
            detail::CryptoSecureZero(newCv, sizeof(newCv));
            return false;
        }
        for (usize i = 0; i < 8; ++i) {
            cvStack_[stackLen_][i] = newCv[i];
        }
        ++stackLen_;
        detail::CryptoSecureZero(newCv, sizeof(newCv));
        return true;
    }

    void FinalizeRoot(detail::Blake3Output& root) const noexcept {
        ComputeChunkOutput(chunk_, chunkLen_, chunkCounter_, root);
        for (usize level = stackLen_; level > 0; --level) {
            u32 rightCv[8];
            detail::Blake3OutputCv(root, rightCv);
            u32 leftCv[8];
            for (usize i = 0; i < 8; ++i) {
                leftCv[i] = cvStack_[level - 1][i];
            }
            detail::Blake3Output parent;
            detail::Blake3ParentOutput(leftCv, rightCv, keyWords_, modeFlags_,
                                       parent);
            root = parent;
            detail::CryptoSecureZero(rightCv, sizeof(rightCv));
            detail::CryptoSecureZero(leftCv, sizeof(leftCv));
            detail::CryptoSecureZero(&parent, sizeof(parent));
        }
    }

    u32 keyWords_[8];
    u32 modeFlags_;
    u32 cvStack_[kMaxDepth][8];
    usize stackLen_;
    u8 chunk_[kChunkSize];
    usize chunkLen_;
    u64 chunkCounter_;
    bool initialized_;
    bool finalized_;
};

inline bool Blake3Hash(const void* data, usize size, u8* out,
                       usize outLen = 32) noexcept {
    return Blake3::Hash(data, size, out, outLen);
}

inline bool Blake3KeyedHash(const void* key, usize keyLen, const void* data,
                            usize size, u8* out, usize outLen = 32) noexcept {
    return Blake3::HashKeyed(key, keyLen, data, size, out, outLen);
}

inline bool Blake3DeriveKey(const void* context, usize contextLen,
                            const void* data, usize size, u8* out,
                            usize outLen = 32) noexcept {
    return Blake3::HashDeriveKey(context, contextLen, data, size, out, outLen);
}

} // namespace ftl::sf
