#include "environment.hpp"

// Platform selection / Выбор платформы.
#if defined(__STDC_HOSTED__) && (__STDC_HOSTED__ == 0)
#ifndef FTL_OS_FREESTANDING
#define FTL_OS_FREESTANDING 1
#endif
#endif
#ifndef FTL_OS_FREESTANDING
#define FTL_OS_FREESTANDING 0
#endif

#if !FTL_OS_FREESTANDING
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "sys.hpp"
#include "sys.hpp"
#else
#include "sys.hpp"
#include "sys.hpp"
#if defined(__APPLE__)
#include <crt_externs.h>
#endif
#endif
#endif

#if !FTL_OS_FREESTANDING && !defined(_WIN32) && !defined(__APPLE__)
extern "C" char** environ;
#endif

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__) && !FTL_OS_FREESTANDING
extern "C" int setenv(const char* name, const char* value, int overwrite) noexcept;
extern "C" int unsetenv(const char* name) noexcept;
#endif

namespace ftl {
namespace os {

namespace {

#if !FTL_OS_FREESTANDING
#if defined(_WIN32)
Error MapCrtError(int code) noexcept {
    switch (code) {
        case 0:
            return Error::None;
        case ftl::sys::EINVAL:
            return Error::InvalidArgument;
        case ftl::sys::ENOMEM:
            return Error::OutOfMemory;
        case ftl::sys::EACCES:
            return Error::PermissionDenied;
        case ftl::sys::ENOENT:
            return Error::NotFound;
        case ftl::sys::EEXIST:
            return Error::AlreadyExists;
        case ftl::sys::ERANGE:
        case ftl::sys::EOVERFLOW:
            return Error::Overflow;
        default:
            return Error::IoError;
    }
}

Error MapWin32Error(DWORD code) noexcept {
    switch (code) {
        case ERROR_SUCCESS:
            return Error::None;
        case ERROR_ENVVAR_NOT_FOUND:
        case ERROR_FILE_NOT_FOUND:
        case ERROR_PATH_NOT_FOUND:
            return Error::NotFound;
        case ERROR_ACCESS_DENIED:
            return Error::PermissionDenied;
        case ERROR_NOT_ENOUGH_MEMORY:
        case ERROR_OUTOFMEMORY:
            return Error::OutOfMemory;
        case ERROR_INVALID_PARAMETER:
            return Error::InvalidArgument;
        case ERROR_INSUFFICIENT_BUFFER:
        case ERROR_BUFFER_OVERFLOW:
            return Error::Overflow;
        case ERROR_BROKEN_PIPE:
            return Error::BrokenPipe;
        default:
            return Error::IoError;
    }
}
#else
Error MapErrno(int code) noexcept {
    switch (code) {
        case 0:
            return Error::None;
        case ftl::sys::EINVAL:
        case ftl::sys::EFAULT:
            return Error::InvalidArgument;
        case ftl::sys::EPERM:
        case ftl::sys::EACCES:
            return Error::PermissionDenied;
        case ftl::sys::ENOENT:
        case ftl::sys::ESRCH:
            return Error::NotFound;
        case ftl::sys::EEXIST:
            return Error::AlreadyExists;
        case ftl::sys::ENOMEM:
            return Error::OutOfMemory;
        case ftl::sys::ENOSYS:
#if 1
        case ftl::sys::ENOTSUP:
#endif
#if 0
        case ftl::sys::EOPNOTSUPP:
#endif
            return Error::NotSupported;
        case ftl::sys::EOVERFLOW:
        case ftl::sys::ERANGE:
        case ftl::sys::ENAMETOOLONG:
            return Error::Overflow;
        case ftl::sys::EINTR:
            return Error::Interrupted;
        case ftl::sys::EAGAIN:
#if 0
        case ftl::sys::EWOULDBLOCK:
#endif
            return Error::WouldBlock;
        case ftl::sys::EIO:
        default:
            return Error::IoError;
    }
}

#if defined(__APPLE__)
char* const* GetEnvironmentArray() noexcept {
    return *_NSGetEnviron();
}
#else
char* const* GetEnvironmentArray() noexcept {
    return environ;
}
#endif
#endif
#endif

} // namespace

Error ValidateEnvName(const char* name) noexcept {
    if (name == nullptr || name[0] == '\0') {
        return Error::InvalidArgument;
    }
    for (Size i = 0; name[i] != '\0'; ++i) {
        if (name[i] == '=') {
            return Error::InvalidArgument;
        }
    }
    return Error::None;
}

bool IsValidEnvName(const char* name) noexcept {
    return ValidateEnvName(name) == Error::None;
}

// ---------------------------------------------------------------------------
// Public API: freestanding / Публичный API: freestanding
// ---------------------------------------------------------------------------
#if FTL_OS_FREESTANDING

Error GetEnv(const char* key, char* buffer, Size bufferSize, Size* outLength) noexcept {
    if (outLength != nullptr) {
        *outLength = 0;
    }
    const Error keyError = ValidateEnvName(key);
    if (keyError != Error::None) {
        if (buffer != nullptr && bufferSize > 0) {
            buffer[0] = '\0';
        }
        return keyError;
    }
    if (buffer == nullptr || bufferSize == 0) {
        return Error::InvalidArgument;
    }
    buffer[0] = '\0';
    return Error::NotSupported;
}

Error SetEnv(const char* key, const char* value) noexcept {
    const Error keyError = ValidateEnvName(key);
    if (keyError != Error::None) {
        return keyError;
    }
    if (value == nullptr) {
        return Error::InvalidArgument;
    }
    return Error::NotSupported;
}

Error UnsetEnv(const char* key) noexcept {
    const Error keyError = ValidateEnvName(key);
    if (keyError != Error::None) {
        return keyError;
    }
    return Error::NotSupported;
}

bool HasEnv(const char* key) noexcept {
    (void)key;
    return false;
}

Error ForEachEnv(EnvEntryCallback callback, void* user) noexcept {
    (void)user;
    if (callback == nullptr) {
        return Error::InvalidArgument;
    }
    return Error::NotSupported;
}

// ---------------------------------------------------------------------------
// Public API: Windows / Публичный API: Windows
// ---------------------------------------------------------------------------
#elif defined(_WIN32)

Error GetEnv(const char* key, char* buffer, Size bufferSize, Size* outLength) noexcept {
    if (outLength != nullptr) {
        *outLength = 0;
    }
    const Error keyError = ValidateEnvName(key);
    if (keyError != Error::None) {
        if (buffer != nullptr && bufferSize > 0) {
            buffer[0] = '\0';
        }
        return keyError;
    }
    if (buffer == nullptr || bufferSize == 0) {
        return Error::InvalidArgument;
    }
    buffer[0] = '\0';
    if (bufferSize > static_cast<Size>(0xFFFFFFFFu)) {
        return Error::Overflow;
    }
    ::SetLastError(ERROR_SUCCESS);
    const DWORD result = ::GetEnvironmentVariableA(
        key, buffer, static_cast<DWORD>(bufferSize));
    if (result == 0) {
        const DWORD lastError = ::GetLastError();
        if (lastError == ERROR_ENVVAR_NOT_FOUND) {
            return Error::NotFound;
        }
        if (lastError == ERROR_SUCCESS) {
            return Error::None;
        }
        return MapWin32Error(lastError);
    }
    if (result >= static_cast<DWORD>(bufferSize)) {
        if (outLength != nullptr) {
            *outLength = static_cast<Size>(result - 1u);
        }
        buffer[0] = '\0';
        return Error::Overflow;
    }
    if (outLength != nullptr) {
        *outLength = static_cast<Size>(result);
    }
    return Error::None;
}

Error SetEnv(const char* key, const char* value) noexcept {
    const Error keyError = ValidateEnvName(key);
    if (keyError != Error::None) {
        return keyError;
    }
    if (value == nullptr) {
        return Error::InvalidArgument;
    }
    const errno_t status = ::_putenv_s(key, value);
    if (status != 0) {
        return MapCrtError(static_cast<int>(status));
    }
    return Error::None;
}

Error UnsetEnv(const char* key) noexcept {
    const Error keyError = ValidateEnvName(key);
    if (keyError != Error::None) {
        return keyError;
    }
    const errno_t status = ::_putenv_s(key, "");
    if (status != 0) {
        return MapCrtError(static_cast<int>(status));
    }
    return Error::None;
}

bool HasEnv(const char* key) noexcept {
    if (ValidateEnvName(key) != Error::None) {
        return false;
    }
    ::SetLastError(ERROR_SUCCESS);
    const DWORD size = ::GetEnvironmentVariableA(key, nullptr, 0);
    return size != 0;
}

Error ForEachEnv(EnvEntryCallback callback, void* user) noexcept {
    if (callback == nullptr) {
        return Error::InvalidArgument;
    }
    LPCH block = ::GetEnvironmentStringsA();
    if (block == nullptr) {
        return MapWin32Error(::GetLastError());
    }
    const char* cursor = block;
    for (;;) {
        Size length = 0;
        while (cursor[length] != '\0') {
            ++length;
        }
        if (length == 0) {
            break;
        }
        const char* const entry = cursor;
        cursor += length + 1;
        if (entry[0] == '=') {
            continue;
        }
        bool hasEquals = false;
        for (Size i = 0; i < length; ++i) {
            if (entry[i] == '=') {
                hasEquals = true;
                break;
            }
        }
        if (!hasEquals) {
            continue;
        }
        callback(entry, user);
    }
    (void)::FreeEnvironmentStringsA(block);
    return Error::None;
}

// ---------------------------------------------------------------------------
// Public API: POSIX / Публичный API: POSIX
// ---------------------------------------------------------------------------
#else

Error GetEnv(const char* key, char* buffer, Size bufferSize, Size* outLength) noexcept {
    if (outLength != nullptr) {
        *outLength = 0;
    }
    const Error keyError = ValidateEnvName(key);
    if (keyError != Error::None) {
        if (buffer != nullptr && bufferSize > 0) {
            buffer[0] = '\0';
        }
        return keyError;
    }
    if (buffer == nullptr || bufferSize == 0) {
        return Error::InvalidArgument;
    }
    buffer[0] = '\0';
    const char* const value = ftl::sys::Getenv(key);
    if (value == nullptr) {
        return Error::NotFound;
    }
    Size length = 0;
    while (value[length] != '\0') {
        ++length;
    }
    if (length >= bufferSize) {
        if (outLength != nullptr) {
            *outLength = length;
        }
        return Error::Overflow;
    }
    for (Size i = 0; i <= length; ++i) {
        buffer[i] = value[i];
    }
    if (outLength != nullptr) {
        *outLength = length;
    }
    return Error::None;
}

Error SetEnv(const char* key, const char* value) noexcept {
    const Error keyError = ValidateEnvName(key);
    if (keyError != Error::None) {
        return keyError;
    }
    if (value == nullptr) {
        return Error::InvalidArgument;
    }
    if (::setenv(key, value, 1) != 0) {
        return MapErrno(ftl::sys::Errno());
    }
    return Error::None;
}

Error UnsetEnv(const char* key) noexcept {
    const Error keyError = ValidateEnvName(key);
    if (keyError != Error::None) {
        return keyError;
    }
    if (::unsetenv(key) != 0) {
        return MapErrno(ftl::sys::Errno());
    }
    return Error::None;
}

bool HasEnv(const char* key) noexcept {
    if (ValidateEnvName(key) != Error::None) {
        return false;
    }
    return ftl::sys::Getenv(key) != nullptr;
}

Error ForEachEnv(EnvEntryCallback callback, void* user) noexcept {
    if (callback == nullptr) {
        return Error::InvalidArgument;
    }
    char* const* const env = GetEnvironmentArray();
    if (env == nullptr) {
        return Error::None;
    }
    for (Size i = 0; env[i] != nullptr; ++i) {
        const char* entry = env[i];
        if (entry[0] == '\0' || entry[0] == '=') {
            continue;
        }
        bool hasEquals = false;
        for (Size j = 0; entry[j] != '\0'; ++j) {
            if (entry[j] == '=') {
                hasEquals = true;
                break;
            }
        }
        if (!hasEquals) {
            continue;
        }
        callback(entry, user);
    }
    return Error::None;
}

#endif

// ---------------------------------------------------------------------------
// Cross-platform helpers / Кроссплатформенные помощники
// ---------------------------------------------------------------------------
Result<OsString> GetEnv(const char* key) noexcept {
    OsString out;
    Size length = 0;
    const Error err = GetEnv(key, out.MutableData(), OsString::Capacity(), &length);
    if (err != Error::None) {
        return Result<OsString>(err);
    }
    const Error commit = out.SetLength(length);
    if (commit != Error::None) {
        return Result<OsString>(commit);
    }
    return Result<OsString>(static_cast<OsString&&>(out));
}

} // namespace os
} // namespace ftl
