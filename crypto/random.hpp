#pragma once

// OS cryptographic randomness. Never falls back to weak generators.
// Криптостойкий генератор ОС; слабые источники не используются.

#include "crypto_detail.hpp"

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <bcrypt.h>
#  if defined(_MSC_VER)
#    pragma comment(lib, "bcrypt.lib")
#  endif
#elif defined(__EMSCRIPTEN__)
// Emscripten builds must define SF_CRYPTO_EMSCRIPTEN_RANDOM as a function-like
// macro: SF_CRYPTO_EMSCRIPTEN_RANDOM(buffer, size) -> non-zero on success
// (typically bridges to crypto.getRandomValues). A plain function declaration
// with that name is not detected; without the macro Fill() fails explicitly
// instead of using a weaker source.
#else
#  include "sys.hpp"
#endif

namespace ftl::sf {

namespace detail {

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
inline bool CryptoFillPosix(void* buffer, usize size) noexcept {
    u8* out = static_cast<u8*>(buffer);
    usize filled = 0;
    while (filled < size) {
        const usize remaining = size - filled;
        const usize chunk = remaining > 0x100000u ? 0x100000u : remaining;
        const long result =
            ftl::sys::GetrandomRaw(out + filled, chunk, 0u);
        if (result > 0) {
            filled += static_cast<usize>(result);
            continue;
        }
        if (result == -ftl::sys::EINTR) {
            continue;
        }
        break;
    }
    if (filled < size) {
        const long fd = ftl::sys::OpenAt(
            ftl::sys::AtFdcwd, "/dev/urandom",
            ftl::sys::OpenReadOnly | ftl::sys::OpenCloseOnExec);
        if (fd < 0) {
            return false;
        }
        const int descriptor = static_cast<int>(fd);
        while (filled < size) {
            const usize remaining = size - filled;
            const usize chunk = remaining > 0x100000u ? 0x100000u : remaining;
            const long count = ftl::sys::ReadFd(descriptor, out + filled, chunk);
            if (count > 0) {
                filled += static_cast<usize>(count);
                continue;
            }
            if (count == -ftl::sys::EINTR) {
                continue;
            }
            (void)ftl::sys::CloseFd(descriptor);
            return false;
        }
        (void)ftl::sys::CloseFd(descriptor);
    }
    return filled == size;
}
#endif

} // namespace detail

class SecureRandom {
public:
    static bool Fill(void* buffer, usize size) noexcept {
        if (size == 0) {
            return true;
        }
        if (buffer == nullptr) {
            return false;
        }
#if defined(_WIN32)
        u8* out = static_cast<u8*>(buffer);
        usize filled = 0;
        while (filled < size) {
            usize remaining = size - filled;
            usize chunk = remaining > 0x100000u ? 0x100000u : remaining;
            NTSTATUS status = ::BCryptGenRandom(
                nullptr, static_cast<PUCHAR>(out + filled),
                static_cast<ULONG>(chunk), BCRYPT_USE_SYSTEM_PREFERRED_RNG);
            if (status < 0) {
                return false;
            }
            filled += chunk;
        }
        return true;
#elif defined(__EMSCRIPTEN__)
// SF_CRYPTO_EMSCRIPTEN_RANDOM must be a function-like macro (see top of file).
#  if defined(SF_CRYPTO_EMSCRIPTEN_RANDOM)
        return SF_CRYPTO_EMSCRIPTEN_RANDOM(buffer, size) != 0;
#  else
        return false;
#  endif
#else
        return detail::CryptoFillPosix(buffer, size);
#endif
    }

    static bool Bytes(void* buffer, usize size) noexcept {
        return Fill(buffer, size);
    }

    static bool U32(u32* out) noexcept {
        if (out == nullptr) {
            return false;
        }
        u8 bytes[4];
        if (!Fill(bytes, sizeof(bytes))) {
            detail::CryptoSecureZero(bytes, sizeof(bytes));
            return false;
        }
        *out = detail::CryptoLoadLE32(bytes);
        detail::CryptoSecureZero(bytes, sizeof(bytes));
        return true;
    }

    static bool U64(u64* out) noexcept {
        if (out == nullptr) {
            return false;
        }
        u8 bytes[8];
        if (!Fill(bytes, sizeof(bytes))) {
            detail::CryptoSecureZero(bytes, sizeof(bytes));
            return false;
        }
        *out = detail::CryptoLoadLE64(bytes);
        detail::CryptoSecureZero(bytes, sizeof(bytes));
        return true;
    }
};

inline bool SecureRandomFill(void* buffer, usize size) noexcept {
    return SecureRandom::Fill(buffer, size);
}

} // namespace ftl::sf
