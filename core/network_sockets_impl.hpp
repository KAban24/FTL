#pragma once

// Core socket backend implementation (POSIX/Winsock/Emscripten/lwIP).

namespace ftl::net {
namespace sockets_detail {

inline void SetSystemError(i32* outSystem, i32 code) noexcept {
    if (outSystem != nullptr) {
        *outSystem = code;
    }
}

inline SocketResult MakeResult(SocketError error, i32 systemError = 0,
                        usize bytes = 0) noexcept {
    if (error == SocketError::None) {
        return SocketResult::SuccessBytes(bytes);
    }
    return SocketResult::Failure(error, systemError, bytes);
}

class Deadline {
public:
    explicit Deadline(i32 timeoutMs) noexcept
        : infinite_(timeoutMs < 0), endNs_(0) {
        if (!infinite_) {
            endNs_ = ftl::sys::MonotonicNs() +
                     static_cast<Int64>(timeoutMs) * 1000000ll;
        }
    }

    [[nodiscard]] bool Infinite() const noexcept { return infinite_; }

    // Returns remaining milliseconds; at least 1 while not yet expired.
    i32 RemainingMs() const noexcept {
        if (infinite_) {
            return kTimeoutInfinite;
        }
        const Int64 nowNs = ftl::sys::MonotonicNs();
        if (nowNs >= endNs_) {
            return 0;
        }
        const Int64 diffNs = endNs_ - nowNs;
        const Int64 diff = diffNs / 1000000ll;
        if (diff <= 0) {
            return 1;
        }
        if (diff > static_cast<i64>(ftl::NumericLimits<i32>::max())) {
            return ftl::NumericLimits<i32>::max();
        }
        return static_cast<i32>(diff);
    }

private:
    bool infinite_ = true;
    Int64 endNs_ = 0;
};

// Switches a blocking socket to non-blocking for poll-driven I/O with a
// finite timeout and restores blocking mode on scope exit.
// Временно переводит сокет в неблокирующий режим на время операции.
class TemporaryNonBlocking {
public:
    TemporaryNonBlocking() noexcept = default;
    ~TemporaryNonBlocking() noexcept { Restore(); }
    TemporaryNonBlocking(const TemporaryNonBlocking&) = delete;
    TemporaryNonBlocking& operator=(const TemporaryNonBlocking&) = delete;

    SocketResult Prepare(Socket& socket, i32 timeoutMs) noexcept {
        if (timeoutMs < 0 || socket.IsNonBlocking()) {
            return SocketResult::Success();
        }
        const SocketResult result = socket.SetNonBlocking(true);
        if (result.Ok()) {
            socket_ = &socket;
        }
        return result;
    }

    void Restore() noexcept {
        if (socket_ != nullptr) {
            (void)socket_->SetNonBlocking(false);
            socket_ = nullptr;
        }
    }

private:
    Socket* socket_ = nullptr;
};

#if defined(_WIN32)
inline SocketError MapPlatformError(i32 code) noexcept {
    switch (code) {
        case 0: return SocketError::None;
        case WSAEWOULDBLOCK: return SocketError::WouldBlock;
        case WSAEINTR: return SocketError::System;
        case WSAEINPROGRESS:
        case WSAEALREADY: return SocketError::InProgress;
        case WSAETIMEDOUT: return SocketError::Timeout;
        case WSAECONNREFUSED: return SocketError::ConnectionRefused;
        case WSAECONNRESET: return SocketError::ConnectionReset;
        case WSAEADDRINUSE: return SocketError::AddressInUse;
        case WSAEADDRNOTAVAIL: return SocketError::AddressNotAvailable;
        case WSAENOTCONN: return SocketError::NotConnected;
        case WSAEISCONN: return SocketError::AlreadyConnected;
        case WSAEACCES: return SocketError::PermissionDenied;
        case WSAEAFNOSUPPORT:
        case WSAEPROTONOSUPPORT:
        case WSAEOPNOTSUPP: return SocketError::NotSupported;
        case WSAENETUNREACH: return SocketError::NetworkUnreachable;
        case WSAEHOSTUNREACH: return SocketError::HostUnreachable;
        case WSAEMSGSIZE: return SocketError::MessageTooLarge;
        case WSAENOTSOCK:
        case WSAESHUTDOWN:
        case WSAECONNABORTED: return SocketError::Closed;
        case WSAEINVAL:
        case WSAEFAULT: return SocketError::InvalidArgument;
        default: return SocketError::System;
    }
}
#else
inline SocketError MapPlatformError(i32 code) noexcept {
    switch (code) {
        case 0: return SocketError::None;
        case ftl::sys::EAGAIN:
#if 0
        case ftl::sys::EWOULDBLOCK:
#endif
            return SocketError::WouldBlock;
#if 1
        case ftl::sys::EINTR: return SocketError::System;
#endif
#if 1
        case ftl::sys::EINPROGRESS: return SocketError::InProgress;
#endif
#if 1
        case ftl::sys::EALREADY: return SocketError::InProgress;
#endif
#if 1
        case ftl::sys::ETIMEDOUT: return SocketError::Timeout;
#endif
#if 1
        case ftl::sys::ECONNREFUSED: return SocketError::ConnectionRefused;
#endif
#if 1
        case ftl::sys::ECONNRESET: return SocketError::ConnectionReset;
#endif
#if 1
        case ftl::sys::EPIPE: return SocketError::BrokenPipe;
#endif
#if 1
        case ftl::sys::EADDRINUSE: return SocketError::AddressInUse;
#endif
#if 1
        case ftl::sys::EADDRNOTAVAIL: return SocketError::AddressNotAvailable;
#endif
#if 1
        case ftl::sys::ENOTCONN: return SocketError::NotConnected;
#endif
#if 1
        case ftl::sys::EISCONN: return SocketError::AlreadyConnected;
#endif
#if 1
        case ftl::sys::EACCES: return SocketError::PermissionDenied;
#endif
#if 1
        case ftl::sys::EPERM: return SocketError::PermissionDenied;
#endif
#if 1
        case ftl::sys::EAFNOSUPPORT: return SocketError::NotSupported;
#endif
#if 1
        case ftl::sys::EPROTONOSUPPORT: return SocketError::NotSupported;
#endif
#if 1
        case ftl::sys::EOPNOTSUPP: return SocketError::NotSupported;
#endif
#if 1
        case ftl::sys::ENOSYS: return SocketError::NotSupported;
#endif
#if 1
        case ftl::sys::ENETUNREACH: return SocketError::NetworkUnreachable;
#endif
#if 1
        case ftl::sys::EHOSTUNREACH: return SocketError::HostUnreachable;
#endif
#if 1
        case ftl::sys::EMSGSIZE: return SocketError::MessageTooLarge;
#endif
#if 1
        case ftl::sys::EBADF: return SocketError::Closed;
#endif
#if 1
        case ftl::sys::ENOTSOCK: return SocketError::Closed;
#endif
        case ftl::sys::EINVAL:
#if 1
        case ftl::sys::EFAULT:
#endif
#if 1
        case ftl::sys::EDESTADDRREQ:
#endif
            return SocketError::InvalidArgument;
        default: return SocketError::System;
    }
}
#endif

#if !defined(_WIN32)
#  if defined(FTL_SOCKET_LWIP) || defined(__EMSCRIPTEN__)
inline bool SetCloexecNative(NativeSocket handle) noexcept {
    static_cast<void>(handle);
    return true;
}
#  else
inline bool SetCloexecNative(NativeSocket handle) noexcept {
    int flags = 0;
    for (;;) {
        flags = ::fcntl(handle, F_GETFD);
        if (flags >= 0) {
            break;
        }
        if (ftl::sys::Errno() != ftl::sys::EINTR) {
            return false;
        }
    }
    for (;;) {
        if (::fcntl(handle, F_SETFD, flags | FD_CLOEXEC) == 0) {
            return true;
        }
        if (ftl::sys::Errno() != ftl::sys::EINTR) {
            return false;
        }
    }
}
#  endif

inline void SetNoSigPipeNative(NativeSocket handle) noexcept {
#if defined(SO_NOSIGPIPE)
    int one = 1;
    (void)::setsockopt(handle, SOL_SOCKET, SO_NOSIGPIPE, &one,
                       static_cast<socklen_t>(sizeof(one)));
#else
    static_cast<void>(handle);
#endif
}
#endif

// ---------------------------------------------------------------------------
// Default OS backend / Бэкенд по умолчанию
// ---------------------------------------------------------------------------
#if defined(_WIN32)

struct WinsockInit {
    i32 error = 0;
    WinsockInit() noexcept {
        WSADATA data{};
        error = ::WSAStartup(MAKEWORD(2, 2), &data);
    }
};

inline i32 EnsureWinsock() noexcept {
    // Thread-safe one-time startup; process teardown releases Winsock state.
    static WinsockInit init;
    return init.error;
}

inline SocketError OsOpen(int family, int type, int protocol, NativeSocket* outHandle,
                   i32* outSystem) noexcept {
    if (outHandle == nullptr) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
    *outHandle = kInvalidSocket;
    const i32 startup = EnsureWinsock();
    if (startup != 0) {
        SetSystemError(outSystem, startup);
        return SocketError::System;
    }
    SOCKET handle = ::WSASocketW(family, type, protocol, nullptr, 0,
                                 WSA_FLAG_OVERLAPPED);
    if (handle == INVALID_SOCKET) {
        const i32 error = ::WSAGetLastError();
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
    if (!::SetHandleInformation(reinterpret_cast<HANDLE>(handle),
                                HANDLE_FLAG_INHERIT, 0)) {
        const i32 error = static_cast<i32>(::GetLastError());
        (void)::closesocket(handle);
        SetSystemError(outSystem, error);
        return SocketError::System;
    }
    *outHandle = handle;
    SetSystemError(outSystem, 0);
    return SocketError::None;
}

inline SocketError OsClose(NativeSocket handle) noexcept {
    if (::closesocket(handle) == 0) {
        return SocketError::None;
    }
    return MapPlatformError(::WSAGetLastError());
}

inline SocketError OsBind(NativeSocket handle, const sockaddr* address,
                   SocketLength length, i32* outSystem) noexcept {
    if (address == nullptr) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
    for (;;) {
        if (::bind(handle, address, length) == 0) {
            SetSystemError(outSystem, 0);
            return SocketError::None;
        }
        const i32 error = ::WSAGetLastError();
        if (error == WSAEINTR) {
            continue;
        }
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
}

inline SocketError OsListen(NativeSocket handle, int backlog, i32* outSystem) noexcept {
    for (;;) {
        if (::listen(handle, backlog) == 0) {
            SetSystemError(outSystem, 0);
            return SocketError::None;
        }
        const i32 error = ::WSAGetLastError();
        if (error == WSAEINTR) {
            continue;
        }
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
}

inline SocketError OsAccept(NativeSocket handle, sockaddr* address,
                     SocketLength* length, NativeSocket* outHandle,
                     i32* outSystem) noexcept {
    if (outHandle == nullptr) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
    *outHandle = kInvalidSocket;
    for (;;) {
        const SOCKET accepted = ::accept(handle, address, length);
        if (accepted != INVALID_SOCKET) {
            if (!::SetHandleInformation(reinterpret_cast<HANDLE>(accepted),
                                        HANDLE_FLAG_INHERIT, 0)) {
                const i32 error = static_cast<i32>(::GetLastError());
                (void)::closesocket(accepted);
                SetSystemError(outSystem, error);
                return SocketError::System;
            }
            *outHandle = accepted;
            SetSystemError(outSystem, 0);
            return SocketError::None;
        }
        const i32 error = ::WSAGetLastError();
        if (error == WSAEINTR) {
            continue;
        }
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
}

inline SocketError OsConnect(NativeSocket handle, const sockaddr* address,
                      SocketLength length, i32* outSystem) noexcept {
    if (address == nullptr) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
    for (;;) {
        if (::connect(handle, address, length) == 0) {
            SetSystemError(outSystem, 0);
            return SocketError::None;
        }
        const i32 error = ::WSAGetLastError();
        if (error == WSAEINTR) {
            continue;
        }
        if (error == WSAEISCONN) {
            SetSystemError(outSystem, 0);
            return SocketError::None;
        }
        if (error == WSAEWOULDBLOCK || error == WSAEINPROGRESS ||
            error == WSAEALREADY) {
            SetSystemError(outSystem, error);
            return SocketError::InProgress;
        }
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
}

inline SocketError OsSend(NativeSocket handle, const void* data, usize size,
                   int flags, usize* outSent, i32* outSystem) noexcept {
    if (outSent != nullptr) {
        *outSent = 0;
    }
    if (size > 0 && data == nullptr) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
    if (size == 0 && data == nullptr) {
        SetSystemError(outSystem, 0);
        return SocketError::None;
    }
    const usize maxNative = static_cast<usize>(ftl::NumericLimits<int>::max());
    const int length = static_cast<int>(size > maxNative ? maxNative : size);
    const char* bytes = static_cast<const char*>(data);
    for (;;) {
        const int sent = ::send(handle, bytes, length, flags);
        if (sent != SOCKET_ERROR) {
            if (outSent != nullptr) {
                *outSent = static_cast<usize>(sent);
            }
            SetSystemError(outSystem, 0);
            return SocketError::None;
        }
        const i32 error = ::WSAGetLastError();
        if (error == WSAEINTR) {
            continue;
        }
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
}

inline SocketError OsRecv(NativeSocket handle, void* data, usize size, int flags,
                   usize* outReceived, i32* outSystem) noexcept {
    if (outReceived != nullptr) {
        *outReceived = 0;
    }
    if (size > 0 && data == nullptr) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
    if (size == 0) {
        SetSystemError(outSystem, 0);
        return SocketError::None;
    }
    const usize maxNative = static_cast<usize>(ftl::NumericLimits<int>::max());
    const int length = static_cast<int>(size > maxNative ? maxNative : size);
    char* bytes = static_cast<char*>(data);
    for (;;) {
        const int received = ::recv(handle, bytes, length, flags);
        if (received > 0) {
            if (outReceived != nullptr) {
                *outReceived = static_cast<usize>(received);
            }
            SetSystemError(outSystem, 0);
            return SocketError::None;
        }
        if (received == 0) {
            SetSystemError(outSystem, 0);
            return SocketError::Closed;
        }
        const i32 error = ::WSAGetLastError();
        if (error == WSAEINTR) {
            continue;
        }
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
}

inline SocketError OsSendTo(NativeSocket handle, const void* data, usize size,
                     int flags, const sockaddr* destination,
                     SocketLength destinationLength, usize* outSent,
                     i32* outSystem) noexcept {
    if (outSent != nullptr) {
        *outSent = 0;
    }
    if (destination == nullptr || (size > 0 && data == nullptr)) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
    if (size == 0 && data == nullptr) {
        SetSystemError(outSystem, 0);
        return SocketError::None;
    }
    const usize maxNative = static_cast<usize>(ftl::NumericLimits<int>::max());
    const int length = static_cast<int>(size > maxNative ? maxNative : size);
    const char* bytes = static_cast<const char*>(data);
    for (;;) {
        const int sent =
            ::sendto(handle, bytes, length, flags, destination, destinationLength);
        if (sent != SOCKET_ERROR) {
            if (outSent != nullptr) {
                *outSent = static_cast<usize>(sent);
            }
            SetSystemError(outSystem, 0);
            return SocketError::None;
        }
        const i32 error = ::WSAGetLastError();
        if (error == WSAEINTR) {
            continue;
        }
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
}

inline SocketError OsRecvFrom(NativeSocket handle, void* data, usize size, int flags,
                       sockaddr* sender, SocketLength* senderLength,
                       usize* outReceived, i32* outSystem) noexcept {
    if (outReceived != nullptr) {
        *outReceived = 0;
    }
    if (size > 0 && data == nullptr) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
    if (size == 0) {
        SetSystemError(outSystem, 0);
        return SocketError::None;
    }
    const usize maxNative = static_cast<usize>(ftl::NumericLimits<int>::max());
    const int length = static_cast<int>(size > maxNative ? maxNative : size);
    char* bytes = static_cast<char*>(data);
    for (;;) {
        const int received =
            ::recvfrom(handle, bytes, length, flags, sender, senderLength);
        if (received >= 0) {
            if (outReceived != nullptr) {
                *outReceived = static_cast<usize>(received);
            }
            SetSystemError(outSystem, 0);
            return SocketError::None;
        }
        const i32 error = ::WSAGetLastError();
        if (error == WSAEINTR) {
            continue;
        }
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
}

inline SocketError OsShutdown(NativeSocket handle, ShutdownMode mode,
                       i32* outSystem) noexcept {
    int how = SD_BOTH;
    if (mode == ShutdownMode::Receive) {
        how = SD_RECEIVE;
    } else if (mode == ShutdownMode::Send) {
        how = SD_SEND;
    } else if (mode != ShutdownMode::Both) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
    for (;;) {
        if (::shutdown(handle, how) == 0) {
            SetSystemError(outSystem, 0);
            return SocketError::None;
        }
        const i32 error = ::WSAGetLastError();
        if (error == WSAEINTR) {
            continue;
        }
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
}

inline SocketError OsSetNonBlocking(NativeSocket handle, bool enabled,
                             i32* outSystem) noexcept {
    u_long mode = enabled ? 1ul : 0ul;
    if (::ioctlsocket(handle, static_cast<long>(FIONBIO), &mode) == 0) {
        SetSystemError(outSystem, 0);
        return SocketError::None;
    }
    const i32 error = ::WSAGetLastError();
    SetSystemError(outSystem, error);
    return MapPlatformError(error);
}

inline SocketError SetIntOption(NativeSocket handle, int level, int option,
                         bool enabled, i32* outSystem) noexcept {
    int value = enabled ? 1 : 0;
    for (;;) {
        if (::setsockopt(handle, level, option,
                         reinterpret_cast<const char*>(&value),
                         static_cast<int>(sizeof(value))) == 0) {
            SetSystemError(outSystem, 0);
            return SocketError::None;
        }
        const i32 error = ::WSAGetLastError();
        if (error == WSAEINTR) {
            continue;
        }
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
}

inline SocketError OsSetNoDelay(NativeSocket handle, bool enabled,
                         i32* outSystem) noexcept {
#if defined(TCP_NODELAY)
    return SetIntOption(handle, IPPROTO_TCP, TCP_NODELAY, enabled, outSystem);
#else
    static_cast<void>(handle);
    static_cast<void>(enabled);
    SetSystemError(outSystem, 0);
    return SocketError::NotSupported;
#endif
}

inline SocketError OsSetReuseAddress(NativeSocket handle, bool enabled,
                              i32* outSystem) noexcept {
    return SetIntOption(handle, SOL_SOCKET, SO_REUSEADDR, enabled, outSystem);
}

inline SocketError OsSetBroadcast(NativeSocket handle, bool enabled,
                           i32* outSystem) noexcept {
    return SetIntOption(handle, SOL_SOCKET, SO_BROADCAST, enabled, outSystem);
}

inline SocketError OsGetLocalAddress(NativeSocket handle, Address* out,
                              i32* outSystem) noexcept {
    if (out == nullptr) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
    sockaddr_storage storage{};
    SocketLength length = static_cast<SocketLength>(sizeof(storage));
    for (;;) {
        if (::getsockname(handle, reinterpret_cast<sockaddr*>(&storage),
                          &length) == 0) {
            break;
        }
        const i32 error = ::WSAGetLastError();
        if (error == WSAEINTR) {
            continue;
        }
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
    if (!Address::FromSockaddr(reinterpret_cast<const sockaddr*>(&storage),
                               length, out)) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
    SetSystemError(outSystem, 0);
    return SocketError::None;
}

inline SocketError OsGetPeerAddress(NativeSocket handle, Address* out,
                             i32* outSystem) noexcept {
    if (out == nullptr) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
    sockaddr_storage storage{};
    SocketLength length = static_cast<SocketLength>(sizeof(storage));
    for (;;) {
        if (::getpeername(handle, reinterpret_cast<sockaddr*>(&storage),
                          &length) == 0) {
            break;
        }
        const i32 error = ::WSAGetLastError();
        if (error == WSAEINTR) {
            continue;
        }
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
    if (!Address::FromSockaddr(reinterpret_cast<const sockaddr*>(&storage),
                               length, out)) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
    SetSystemError(outSystem, 0);
    return SocketError::None;
}

inline SocketError OsGetSocketError(NativeSocket handle, i32* outSystem) noexcept {
#if defined(SO_ERROR)
    int soError = 0;
    int length = static_cast<int>(sizeof(soError));
    for (;;) {
        if (::getsockopt(handle, SOL_SOCKET, SO_ERROR,
                         reinterpret_cast<char*>(&soError), &length) == 0) {
            break;
        }
        const i32 error = ::WSAGetLastError();
        if (error == WSAEINTR) {
            continue;
        }
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
    if (soError == 0) {
        SetSystemError(outSystem, 0);
        return SocketError::None;
    }
    SetSystemError(outSystem, soError);
    return MapPlatformError(soError);
#else
    static_cast<void>(handle);
    SetSystemError(outSystem, 0);
    return SocketError::None;
#endif
}

#  if !defined(_WIN32_WINNT) || (_WIN32_WINNT < 0x0600)
inline SocketError OsPollSelect(PollFd* fds, usize count, int timeoutMs,
                         i32* outReady, i32* outSystem) noexcept {
    // Fallback for targets older than Windows Vista.
#    if defined(FD_SETSIZE)
    if (count > static_cast<usize>(FD_SETSIZE)) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
#  endif
    fd_set readSet;
    fd_set writeSet;
    fd_set exceptSet;
    FD_ZERO(&readSet);
    FD_ZERO(&writeSet);
    FD_ZERO(&exceptSet);
    bool anyValid = false;
    int invalidReady = 0;
    for (usize i = 0; i < count; ++i) {
        fds[i].Revents = PollEvent::None;
        if (fds[i].Handle == kInvalidSocket) {
            fds[i].Revents = PollEvent::Invalid;
            ++invalidReady;
            continue;
        }
        anyValid = true;
        if (HasEvent(fds[i].Events, PollEvent::Readable)) {
            FD_SET(fds[i].Handle, &readSet);
        }
        if (HasEvent(fds[i].Events, PollEvent::Writable)) {
            FD_SET(fds[i].Handle, &writeSet);
        }
        FD_SET(fds[i].Handle, &exceptSet);
    }
    if (invalidReady > 0) {
        if (outReady != nullptr) {
            *outReady = invalidReady;
        }
        SetSystemError(outSystem, 0);
        return SocketError::None;
    }
    if (!anyValid) {
        if (outReady != nullptr) {
            *outReady = 0;
        }
        SetSystemError(outSystem, 0);
        return SocketError::None;
    }
    Deadline deadline(timeoutMs);
    for (;;) {
        fd_set readCopy = readSet;
        fd_set writeCopy = writeSet;
        fd_set exceptCopy = exceptSet;
        timeval tv{};
        timeval* tvPtr = nullptr;
        if (timeoutMs == 0) {
            tvPtr = &tv;
        } else if (timeoutMs > 0) {
            const i32 remaining = deadline.RemainingMs();
            if (remaining <= 0) {
                if (outReady != nullptr) {
                    *outReady = 0;
                }
                SetSystemError(outSystem, 0);
                return SocketError::None;
            }
            tv.tv_sec = static_cast<long>(remaining / 1000);
            tv.tv_usec = static_cast<long>((remaining % 1000) * 1000);
            tvPtr = &tv;
        }
        const int selected = ::select(0, &readCopy, &writeCopy, &exceptCopy, tvPtr);
        if (selected == SOCKET_ERROR) {
            const i32 error = ::WSAGetLastError();
            if (error == WSAEINTR) {
                if (timeoutMs == 0) {
                    continue;
                }
                if (timeoutMs > 0 && deadline.RemainingMs() <= 0) {
                    if (outReady != nullptr) {
                        *outReady = 0;
                    }
                    SetSystemError(outSystem, 0);
                    return SocketError::None;
                }
                continue;
            }
            SetSystemError(outSystem, error);
            return MapPlatformError(error);
        }
        if (selected == 0) {
            if (outReady != nullptr) {
                *outReady = 0;
            }
            SetSystemError(outSystem, 0);
            return SocketError::None;
        }
        int ready = 0;
        for (usize i = 0; i < count; ++i) {
            if (fds[i].Handle == kInvalidSocket) {
                continue;
            }
            PollEvent events = PollEvent::None;
            if (FD_ISSET(fds[i].Handle, &readCopy)) {
                events |= PollEvent::Readable;
            }
            if (FD_ISSET(fds[i].Handle, &writeCopy)) {
                events |= PollEvent::Writable;
            }
            if (FD_ISSET(fds[i].Handle, &exceptCopy)) {
                events |= PollEvent::Error;
            }
            fds[i].Revents = events;
            if (events != PollEvent::None) {
                ++ready;
            }
        }
        if (outReady != nullptr) {
            *outReady = ready;
        }
        SetSystemError(outSystem, 0);
        return SocketError::None;
    }
}
#  endif

inline SocketError OsPoll(PollFd* fds, usize count, int timeoutMs, i32* outReady,
                   i32* outSystem) noexcept {
    if (count > 0 && fds == nullptr) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
    if (outReady != nullptr) {
        *outReady = 0;
    }
#  if defined(_WIN32_WINNT) && (_WIN32_WINNT >= 0x0600)
    for (usize i = 0; i < count; ++i) {
        fds[i].Revents = PollEvent::None;
    }
    WSAPOLLFD stackBuffer[64];
    WSAPOLLFD* native = stackBuffer;
    WSAPOLLFD* heap = nullptr;
    if (count > 64) {
        heap = static_cast<WSAPOLLFD*>(ftl::mt::alloc(
            count * sizeof(WSAPOLLFD), alignof(WSAPOLLFD)));
        if (heap == nullptr) {
            SetSystemError(outSystem, 0);
            return SocketError::System;
        }
        native = heap;
    }
    for (usize i = 0; i < count; ++i) {
        native[i].fd = fds[i].Handle;
        short events = 0;
        if (HasEvent(fds[i].Events, PollEvent::Readable)) {
            events = static_cast<short>(events | POLLRDNORM);
        }
        if (HasEvent(fds[i].Events, PollEvent::Writable)) {
            events = static_cast<short>(events | POLLWRNORM);
        }
        native[i].events = events;
        native[i].revents = 0;
    }
    Deadline deadline(timeoutMs);
    int result = 0;
    for (;;) {
        int waitMs = -1;
        if (timeoutMs == 0) {
            waitMs = 0;
        } else if (timeoutMs > 0) {
            const i32 remaining = deadline.RemainingMs();
            if (remaining <= 0) {
                result = 0;
                break;
            }
            waitMs = static_cast<int>(remaining);
        }
        result = ::WSAPoll(native, static_cast<ULONG>(count), waitMs);
        if (result == SOCKET_ERROR) {
            const i32 error = ::WSAGetLastError();
            if (error == WSAEINTR) {
                if (timeoutMs == 0) {
                    continue;
                }
                if (timeoutMs > 0 && deadline.RemainingMs() <= 0) {
                    result = 0;
                    break;
                }
                continue;
            }
            if (heap != nullptr) {
                ftl::mt::dealloc(heap);
            }
            SetSystemError(outSystem, error);
            return MapPlatformError(error);
        }
        break;
    }
    int ready = 0;
    for (usize i = 0; i < count; ++i) {
        const short revents = native[i].revents;
        PollEvent events = PollEvent::None;
        if ((revents & POLLRDNORM) != 0) {
            events |= PollEvent::Readable;
        }
        if ((revents & POLLWRNORM) != 0) {
            events |= PollEvent::Writable;
        }
        if ((revents & POLLERR) != 0) {
            events |= PollEvent::Error;
        }
        if ((revents & POLLHUP) != 0) {
            events |= PollEvent::HangUp;
        }
        if ((revents & POLLNVAL) != 0) {
            events |= PollEvent::Invalid;
        }
        fds[i].Revents = events;
        if (events != PollEvent::None) {
            ++ready;
        }
    }
    if (heap != nullptr) {
        ftl::mt::dealloc(heap);
    }
    if (outReady != nullptr) {
        *outReady = ready;
    }
    SetSystemError(outSystem, 0);
    return SocketError::None;
#  else
    return OsPollSelect(fds, count, timeoutMs, outReady, outSystem);
#  endif
}

#else // !_WIN32

inline SocketError OsOpen(int family, int type, int protocol, NativeSocket* outHandle,
                   i32* outSystem) noexcept {
    if (outHandle == nullptr) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
    *outHandle = kInvalidSocket;
    NativeSocket fd = kInvalidSocket;
#if defined(FTL_SOCKET_LWIP)
    fd = ::socket(family, type, protocol);
#elif defined(SOCK_CLOEXEC)
    fd = ::socket(family, type | SOCK_CLOEXEC, protocol);
    if (fd >= 0) {
        // close-on-exec set atomically by SOCK_CLOEXEC
    } else if (ftl::sys::Errno() == ftl::sys::EINVAL) {
        fd = ::socket(family, type, protocol);
        if (fd >= 0 && !SetCloexecNative(fd)) {
            const i32 error = ftl::sys::Errno();
            (void)::close(fd);
            SetSystemError(outSystem, error);
            return MapPlatformError(error);
        }
    }
#else
    fd = ::socket(family, type, protocol);
    if (fd >= 0 && !SetCloexecNative(fd)) {
        const i32 error = ftl::sys::Errno();
        (void)::close(fd);
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
#endif
    if (fd < 0) {
        const i32 error = ftl::sys::Errno();
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
    SetNoSigPipeNative(fd);
    *outHandle = fd;
    SetSystemError(outSystem, 0);
    return SocketError::None;
}

inline SocketError OsClose(NativeSocket handle) noexcept {
    // Do not retry close() on EINTR: the descriptor may already be released.
    for (;;) {
        if (::close(handle) == 0) {
            return SocketError::None;
        }
        const i32 error = ftl::sys::Errno();
        if (error == ftl::sys::EINTR) {
            return SocketError::None;
        }
        return MapPlatformError(error);
    }
}

inline SocketError OsBind(NativeSocket handle, const sockaddr* address,
                   SocketLength length, i32* outSystem) noexcept {
    if (address == nullptr) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
    for (;;) {
        if (::bind(handle, address, length) == 0) {
            SetSystemError(outSystem, 0);
            return SocketError::None;
        }
        const i32 error = ftl::sys::Errno();
        if (error == ftl::sys::EINTR) {
            continue;
        }
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
}

inline SocketError OsListen(NativeSocket handle, int backlog, i32* outSystem) noexcept {
    for (;;) {
        if (::listen(handle, backlog) == 0) {
            SetSystemError(outSystem, 0);
            return SocketError::None;
        }
        const i32 error = ftl::sys::Errno();
        if (error == ftl::sys::EINTR) {
            continue;
        }
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
}

inline SocketError OsAccept(NativeSocket handle, sockaddr* address,
                     SocketLength* length, NativeSocket* outHandle,
                     i32* outSystem) noexcept {
    if (outHandle == nullptr) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
    *outHandle = kInvalidSocket;
    for (;;) {
        NativeSocket fd = kInvalidSocket;
#if defined(__linux__) && !defined(FTL_SOCKET_LWIP) && \
    defined(SOCK_CLOEXEC) && defined(_GNU_SOURCE) && \
    (!defined(__ANDROID__) || \
     (defined(__ANDROID_API__) && (__ANDROID_API__ >= 21)))
        bool needCloexec = false;
        fd = ::accept4(handle, address, length, SOCK_CLOEXEC);
        if (fd < 0 && ftl::sys::Errno() == ftl::sys::ENOSYS) {
            fd = ::accept(handle, address, length);
            needCloexec = true;
        }
        if (fd >= 0 && needCloexec && !SetCloexecNative(fd)) {
            const i32 error = ftl::sys::Errno();
            (void)::close(fd);
            SetSystemError(outSystem, error);
            return MapPlatformError(error);
        }
#else
        fd = ::accept(handle, address, length);
        if (fd >= 0 && !SetCloexecNative(fd)) {
            const i32 error = ftl::sys::Errno();
            (void)::close(fd);
            SetSystemError(outSystem, error);
            return MapPlatformError(error);
        }
#endif
        if (fd < 0) {
            const i32 error = ftl::sys::Errno();
            if (error == ftl::sys::EINTR) {
                continue;
            }
            SetSystemError(outSystem, error);
            return MapPlatformError(error);
        }
        SetNoSigPipeNative(fd);
        *outHandle = fd;
        SetSystemError(outSystem, 0);
        return SocketError::None;
    }
}

inline SocketError OsConnect(NativeSocket handle, const sockaddr* address,
                      SocketLength length, i32* outSystem) noexcept {
    if (address == nullptr) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
    for (;;) {
        if (::connect(handle, address, length) == 0) {
            SetSystemError(outSystem, 0);
            return SocketError::None;
        }
        const i32 error = ftl::sys::Errno();
        if (error == ftl::sys::EINTR) {
            continue;
        }
#if 1
        if (error == ftl::sys::EISCONN) {
            SetSystemError(outSystem, 0);
            return SocketError::None;
        }
#endif
#if 1
        if (error == ftl::sys::EINPROGRESS) {
            SetSystemError(outSystem, error);
            return SocketError::InProgress;
        }
#endif
#if 1
        if (error == ftl::sys::EALREADY) {
            SetSystemError(outSystem, error);
            return SocketError::InProgress;
        }
#endif
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
}

inline SocketError OsSend(NativeSocket handle, const void* data, usize size,
                   int flags, usize* outSent, i32* outSystem) noexcept {
    if (outSent != nullptr) {
        *outSent = 0;
    }
    if (size > 0 && data == nullptr) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
    if (size == 0 && data == nullptr) {
        SetSystemError(outSystem, 0);
        return SocketError::None;
    }
    int sendFlags = flags;
#if defined(MSG_NOSIGNAL)
    sendFlags |= MSG_NOSIGNAL;
#endif
    const usize maxNative = static_cast<usize>(ftl::NumericLimits<isize>::max());
    const usize length = size > maxNative ? maxNative : size;
    for (;;) {
        const isize sent = ::send(handle, data, length, sendFlags);
        if (sent >= 0) {
            if (outSent != nullptr) {
                *outSent = static_cast<usize>(sent);
            }
            SetSystemError(outSystem, 0);
            return SocketError::None;
        }
        const i32 error = ftl::sys::Errno();
        if (error == ftl::sys::EINTR) {
            continue;
        }
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
}

inline SocketError OsRecv(NativeSocket handle, void* data, usize size, int flags,
                   usize* outReceived, i32* outSystem) noexcept {
    if (outReceived != nullptr) {
        *outReceived = 0;
    }
    if (size > 0 && data == nullptr) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
    if (size == 0) {
        SetSystemError(outSystem, 0);
        return SocketError::None;
    }
    const usize maxNative = static_cast<usize>(ftl::NumericLimits<isize>::max());
    const usize length = size > maxNative ? maxNative : size;
    for (;;) {
        const isize received = ::recv(handle, data, length, flags);
        if (received > 0) {
            if (outReceived != nullptr) {
                *outReceived = static_cast<usize>(received);
            }
            SetSystemError(outSystem, 0);
            return SocketError::None;
        }
        if (received == 0) {
            SetSystemError(outSystem, 0);
            return SocketError::Closed;
        }
        const i32 error = ftl::sys::Errno();
        if (error == ftl::sys::EINTR) {
            continue;
        }
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
}

inline SocketError OsSendTo(NativeSocket handle, const void* data, usize size,
                     int flags, const sockaddr* destination,
                     SocketLength destinationLength, usize* outSent,
                     i32* outSystem) noexcept {
    if (outSent != nullptr) {
        *outSent = 0;
    }
    if (destination == nullptr || (size > 0 && data == nullptr)) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
    if (size == 0 && data == nullptr) {
        SetSystemError(outSystem, 0);
        return SocketError::None;
    }
    int sendFlags = flags;
#if defined(MSG_NOSIGNAL)
    sendFlags |= MSG_NOSIGNAL;
#endif
    const usize maxNative = static_cast<usize>(ftl::NumericLimits<isize>::max());
    const usize length = size > maxNative ? maxNative : size;
    for (;;) {
        const isize sent = ::sendto(handle, data, length, sendFlags, destination,
                                    destinationLength);
        if (sent >= 0) {
            if (outSent != nullptr) {
                *outSent = static_cast<usize>(sent);
            }
            SetSystemError(outSystem, 0);
            return SocketError::None;
        }
        const i32 error = ftl::sys::Errno();
        if (error == ftl::sys::EINTR) {
            continue;
        }
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
}

inline SocketError OsRecvFrom(NativeSocket handle, void* data, usize size, int flags,
                       sockaddr* sender, SocketLength* senderLength,
                       usize* outReceived, i32* outSystem) noexcept {
    if (outReceived != nullptr) {
        *outReceived = 0;
    }
    if (size > 0 && data == nullptr) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
    if (size == 0) {
        SetSystemError(outSystem, 0);
        return SocketError::None;
    }
    const usize maxNative = static_cast<usize>(ftl::NumericLimits<isize>::max());
    const usize length = size > maxNative ? maxNative : size;
    for (;;) {
        const isize received = ::recvfrom(handle, data, length, flags, sender,
                                          senderLength);
        if (received >= 0) {
            if (outReceived != nullptr) {
                *outReceived = static_cast<usize>(received);
            }
            SetSystemError(outSystem, 0);
            return SocketError::None;
        }
        const i32 error = ftl::sys::Errno();
        if (error == ftl::sys::EINTR) {
            continue;
        }
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
}

inline SocketError OsShutdown(NativeSocket handle, ShutdownMode mode,
                       i32* outSystem) noexcept {
    int how = SHUT_RDWR;
    if (mode == ShutdownMode::Receive) {
        how = SHUT_RD;
    } else if (mode == ShutdownMode::Send) {
        how = SHUT_WR;
    } else if (mode != ShutdownMode::Both) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
    for (;;) {
        if (::shutdown(handle, how) == 0) {
            SetSystemError(outSystem, 0);
            return SocketError::None;
        }
        const i32 error = ftl::sys::Errno();
        if (error == ftl::sys::EINTR) {
            continue;
        }
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
}

inline SocketError OsSetNonBlocking(NativeSocket handle, bool enabled,
                             i32* outSystem) noexcept {
#if defined(FTL_SOCKET_LWIP)
    int mode = enabled ? 1 : 0;
    for (;;) {
        if (::ioctlsocket(handle, static_cast<long>(FIONBIO), &mode) == 0) {
            SetSystemError(outSystem, 0);
            return SocketError::None;
        }
        const i32 error = ftl::sys::Errno();
        if (error == ftl::sys::EINTR) {
            continue;
        }
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
#else
    int flags = 0;
    for (;;) {
        flags = ::fcntl(handle, F_GETFL);
        if (flags >= 0) {
            break;
        }
        const i32 error = ftl::sys::Errno();
        if (error == ftl::sys::EINTR) {
            continue;
        }
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
    const int newFlags =
        enabled ? (flags | O_NONBLOCK) : (flags & ~O_NONBLOCK);
    for (;;) {
        if (::fcntl(handle, F_SETFL, newFlags) == 0) {
            SetSystemError(outSystem, 0);
            return SocketError::None;
        }
        const i32 error = ftl::sys::Errno();
        if (error == ftl::sys::EINTR) {
            continue;
        }
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
#endif
}

inline SocketError SetIntOption(NativeSocket handle, int level, int option,
                         bool enabled, i32* outSystem) noexcept {
    int value = enabled ? 1 : 0;
    for (;;) {
        if (::setsockopt(handle, level, option, &value,
                         static_cast<socklen_t>(sizeof(value))) == 0) {
            SetSystemError(outSystem, 0);
            return SocketError::None;
        }
        const i32 error = ftl::sys::Errno();
        if (error == ftl::sys::EINTR) {
            continue;
        }
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
}

inline SocketError OsSetNoDelay(NativeSocket handle, bool enabled,
                         i32* outSystem) noexcept {
#if defined(TCP_NODELAY)
    return SetIntOption(handle, IPPROTO_TCP, TCP_NODELAY, enabled, outSystem);
#else
    static_cast<void>(handle);
    static_cast<void>(enabled);
    SetSystemError(outSystem, 0);
    return SocketError::NotSupported;
#endif
}

inline SocketError OsSetReuseAddress(NativeSocket handle, bool enabled,
                              i32* outSystem) noexcept {
    return SetIntOption(handle, SOL_SOCKET, SO_REUSEADDR, enabled, outSystem);
}

inline SocketError OsSetBroadcast(NativeSocket handle, bool enabled,
                           i32* outSystem) noexcept {
    return SetIntOption(handle, SOL_SOCKET, SO_BROADCAST, enabled, outSystem);
}

inline SocketError OsGetLocalAddress(NativeSocket handle, Address* out,
                              i32* outSystem) noexcept {
    if (out == nullptr) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
    sockaddr_storage storage{};
    SocketLength length = static_cast<SocketLength>(sizeof(storage));
    for (;;) {
        if (::getsockname(handle, reinterpret_cast<sockaddr*>(&storage),
                          &length) == 0) {
            break;
        }
        const i32 error = ftl::sys::Errno();
        if (error == ftl::sys::EINTR) {
            continue;
        }
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
    if (!Address::FromSockaddr(reinterpret_cast<const sockaddr*>(&storage),
                               length, out)) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
    SetSystemError(outSystem, 0);
    return SocketError::None;
}

inline SocketError OsGetPeerAddress(NativeSocket handle, Address* out,
                             i32* outSystem) noexcept {
    if (out == nullptr) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
    sockaddr_storage storage{};
    SocketLength length = static_cast<SocketLength>(sizeof(storage));
    for (;;) {
        if (::getpeername(handle, reinterpret_cast<sockaddr*>(&storage),
                          &length) == 0) {
            break;
        }
        const i32 error = ftl::sys::Errno();
        if (error == ftl::sys::EINTR) {
            continue;
        }
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
    if (!Address::FromSockaddr(reinterpret_cast<const sockaddr*>(&storage),
                               length, out)) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
    SetSystemError(outSystem, 0);
    return SocketError::None;
}

inline SocketError OsGetSocketError(NativeSocket handle, i32* outSystem) noexcept {
#if defined(SO_ERROR)
    int soError = 0;
    socklen_t length = static_cast<socklen_t>(sizeof(soError));
    for (;;) {
        if (::getsockopt(handle, SOL_SOCKET, SO_ERROR, &soError, &length) == 0) {
            break;
        }
        const i32 error = ftl::sys::Errno();
        if (error == ftl::sys::EINTR) {
            continue;
        }
        SetSystemError(outSystem, error);
        return MapPlatformError(error);
    }
    if (soError == 0) {
        SetSystemError(outSystem, 0);
        return SocketError::None;
    }
    SetSystemError(outSystem, soError);
    return MapPlatformError(soError);
#else
    static_cast<void>(handle);
    SetSystemError(outSystem, 0);
    return SocketError::None;
#endif
}

#if defined(FTL_SOCKET_LWIP) || defined(__EMSCRIPTEN__)
inline SocketError OsPollSelect(PollFd* fds, usize count, int timeoutMs,
                         i32* outReady, i32* outSystem) noexcept {
#  if defined(FD_SETSIZE)
    if (count > static_cast<usize>(FD_SETSIZE)) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
#  endif
    fd_set readSet;
    fd_set writeSet;
    fd_set exceptSet;
    FD_ZERO(&readSet);
    FD_ZERO(&writeSet);
    FD_ZERO(&exceptSet);
    bool anyValid = false;
    int invalidReady = 0;
    NativeSocket maxHandle = 0;
    for (usize i = 0; i < count; ++i) {
        fds[i].Revents = PollEvent::None;
        if (fds[i].Handle == kInvalidSocket) {
            fds[i].Revents = PollEvent::Invalid;
            ++invalidReady;
            continue;
        }
        anyValid = true;
        if (fds[i].Handle > maxHandle) {
            maxHandle = fds[i].Handle;
        }
        if (HasEvent(fds[i].Events, PollEvent::Readable)) {
            FD_SET(fds[i].Handle, &readSet);
        }
        if (HasEvent(fds[i].Events, PollEvent::Writable)) {
            FD_SET(fds[i].Handle, &writeSet);
        }
        FD_SET(fds[i].Handle, &exceptSet);
    }
    if (invalidReady > 0) {
        if (outReady != nullptr) {
            *outReady = invalidReady;
        }
        SetSystemError(outSystem, 0);
        return SocketError::None;
    }
    if (!anyValid) {
        if (outReady != nullptr) {
            *outReady = 0;
        }
        SetSystemError(outSystem, 0);
        return SocketError::None;
    }
    const int nfds = static_cast<int>(maxHandle + 1);
    Deadline deadline(timeoutMs);
    for (;;) {
        fd_set readCopy = readSet;
        fd_set writeCopy = writeSet;
        fd_set exceptCopy = exceptSet;
        timeval tv{};
        timeval* tvPtr = nullptr;
        if (timeoutMs == 0) {
            tvPtr = &tv;
        } else if (timeoutMs > 0) {
            const i32 remaining = deadline.RemainingMs();
            if (remaining <= 0) {
                if (outReady != nullptr) {
                    *outReady = 0;
                }
                SetSystemError(outSystem, 0);
                return SocketError::None;
            }
            tv.tv_sec = static_cast<decltype(tv.tv_sec)>(remaining / 1000);
            tv.tv_usec =
                static_cast<decltype(tv.tv_usec)>((remaining % 1000) * 1000);
            tvPtr = &tv;
        }
        const int selected =
            ::select(nfds, &readCopy, &writeCopy, &exceptCopy, tvPtr);
        if (selected < 0) {
            const i32 error = ftl::sys::Errno();
            if (error == ftl::sys::EINTR) {
                if (timeoutMs == 0) {
                    continue;
                }
                if (timeoutMs > 0 && deadline.RemainingMs() <= 0) {
                    if (outReady != nullptr) {
                        *outReady = 0;
                    }
                    SetSystemError(outSystem, 0);
                    return SocketError::None;
                }
                continue;
            }
            SetSystemError(outSystem, error);
            return MapPlatformError(error);
        }
        if (selected == 0) {
            if (outReady != nullptr) {
                *outReady = 0;
            }
            SetSystemError(outSystem, 0);
            return SocketError::None;
        }
        int ready = 0;
        for (usize i = 0; i < count; ++i) {
            if (fds[i].Handle == kInvalidSocket) {
                continue;
            }
            PollEvent events = PollEvent::None;
            if (FD_ISSET(fds[i].Handle, &readCopy)) {
                events |= PollEvent::Readable;
            }
            if (FD_ISSET(fds[i].Handle, &writeCopy)) {
                events |= PollEvent::Writable;
            }
            if (FD_ISSET(fds[i].Handle, &exceptCopy)) {
                events |= PollEvent::Error;
            }
            fds[i].Revents = events;
            if (events != PollEvent::None) {
                ++ready;
            }
        }
        if (outReady != nullptr) {
            *outReady = ready;
        }
        SetSystemError(outSystem, 0);
        return SocketError::None;
    }
}

inline SocketError OsPoll(PollFd* fds, usize count, int timeoutMs, i32* outReady,
                   i32* outSystem) noexcept {
    if (count > 0 && fds == nullptr) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
    return OsPollSelect(fds, count, timeoutMs, outReady, outSystem);
}
#else
inline SocketError OsPoll(PollFd* fds, usize count, int timeoutMs, i32* outReady,
                   i32* outSystem) noexcept {
    if (count > 0 && fds == nullptr) {
        SetSystemError(outSystem, 0);
        return SocketError::InvalidArgument;
    }
    for (usize i = 0; i < count; ++i) {
        fds[i].Revents = PollEvent::None;
    }
    pollfd stackBuffer[64];
    pollfd* native = stackBuffer;
    pollfd* heap = nullptr;
    if (count > 64) {
        heap = static_cast<pollfd*>(ftl::mt::alloc(
            count * sizeof(pollfd), alignof(pollfd)));
        if (heap == nullptr) {
            SetSystemError(outSystem, 0);
            return SocketError::System;
        }
        native = heap;
    }
    for (usize i = 0; i < count; ++i) {
        native[i].fd = fds[i].Handle;
        short events = 0;
        if (HasEvent(fds[i].Events, PollEvent::Readable)) {
            events = static_cast<short>(events | POLLIN);
        }
        if (HasEvent(fds[i].Events, PollEvent::Writable)) {
            events = static_cast<short>(events | POLLOUT);
        }
        native[i].events = events;
        native[i].revents = 0;
    }
    Deadline deadline(timeoutMs);
    int result = 0;
    for (;;) {
        int waitMs = -1;
        if (timeoutMs == 0) {
            waitMs = 0;
        } else if (timeoutMs > 0) {
            const i32 remaining = deadline.RemainingMs();
            if (remaining <= 0) {
                result = 0;
                break;
            }
            waitMs = static_cast<int>(remaining);
        }
        result = ::poll(native, static_cast<nfds_t>(count), waitMs);
        if (result < 0) {
            const i32 error = ftl::sys::Errno();
            if (error == ftl::sys::EINTR) {
                if (timeoutMs == 0) {
                    continue;
                }
                if (timeoutMs > 0 && deadline.RemainingMs() <= 0) {
                    result = 0;
                    break;
                }
                continue;
            }
            if (heap != nullptr) {
                ftl::mt::dealloc(heap);
            }
            SetSystemError(outSystem, error);
            return MapPlatformError(error);
        }
        break;
    }
    int ready = 0;
    for (usize i = 0; i < count; ++i) {
        const short revents = native[i].revents;
        int inMask = POLLIN;
        int outMask = POLLOUT;
#if defined(POLLRDNORM)
        inMask |= POLLRDNORM;
#endif
#if defined(POLLRDBAND)
        inMask |= POLLRDBAND;
#endif
#if defined(POLLPRI)
        inMask |= POLLPRI;
#endif
#if defined(POLLWRNORM)
        outMask |= POLLWRNORM;
#endif
#if defined(POLLWRBAND)
        outMask |= POLLWRBAND;
#endif
        PollEvent events = PollEvent::None;
        if ((static_cast<int>(revents) & inMask) != 0) {
            events |= PollEvent::Readable;
        }
        if ((static_cast<int>(revents) & outMask) != 0) {
            events |= PollEvent::Writable;
        }
        if ((static_cast<int>(revents) & POLLERR) != 0) {
            events |= PollEvent::Error;
        }
        if ((static_cast<int>(revents) & POLLHUP) != 0) {
            events |= PollEvent::HangUp;
        }
        if ((static_cast<int>(revents) & POLLNVAL) != 0) {
            events |= PollEvent::Invalid;
        }
        fds[i].Revents = events;
        if (events != PollEvent::None) {
            ++ready;
        }
    }
    if (heap != nullptr) {
        ftl::mt::dealloc(heap);
    }
    if (outReady != nullptr) {
        *outReady = ready;
    }
    SetSystemError(outSystem, 0);
    return SocketError::None;
}
#endif

#endif // _WIN32

inline SocketBackendHooks MakeDefaultHooks() noexcept {
    SocketBackendHooks hooks{};
#if defined(_WIN32)
    hooks.Name = "winsock2";
#elif defined(FTL_SOCKET_LWIP)
    hooks.Name = "lwip";
#elif defined(__EMSCRIPTEN__)
    hooks.Name = "emscripten";
#else
    hooks.Name = "posix";
#endif
    hooks.Open = &OsOpen;
    hooks.Close = &OsClose;
    hooks.Bind = &OsBind;
    hooks.Listen = &OsListen;
    hooks.Accept = &OsAccept;
    hooks.Connect = &OsConnect;
    hooks.Send = &OsSend;
    hooks.Recv = &OsRecv;
    hooks.Poll = &OsPoll;
    hooks.Shutdown = &OsShutdown;
    hooks.SetNonBlocking = &OsSetNonBlocking;
    hooks.GetLocalAddress = &OsGetLocalAddress;
    hooks.GetPeerAddress = &OsGetPeerAddress;
    hooks.SetNoDelay = &OsSetNoDelay;
    hooks.SetReuseAddress = &OsSetReuseAddress;
    hooks.SetBroadcast = &OsSetBroadcast;
    hooks.GetSocketError = &OsGetSocketError;
    hooks.SendTo = &OsSendTo;
    hooks.RecvFrom = &OsRecvFrom;
    return hooks;
}

inline const SocketBackendHooks& DefaultHooks() noexcept {
    static const SocketBackendHooks hooks = MakeDefaultHooks();
    return hooks;
}

inline ftl::Atomic<const SocketBackendHooks*> gCustomHooks{nullptr};
inline SocketBackendHooks gInstalledHooks{};

inline const SocketBackendHooks* ActiveHooks() noexcept {
    const SocketBackendHooks* custom =
        gCustomHooks.load(ftl::MemoryOrder::Acquire);
    return custom != nullptr ? custom : &DefaultHooks();
}

inline bool HasRequiredHooks(const SocketBackendHooks& hooks) noexcept {
    return hooks.Open != nullptr && hooks.Close != nullptr &&
           hooks.Bind != nullptr && hooks.Listen != nullptr &&
           hooks.Accept != nullptr && hooks.Connect != nullptr &&
           hooks.Send != nullptr && hooks.Recv != nullptr &&
           hooks.Poll != nullptr && hooks.Shutdown != nullptr &&
           hooks.SetNonBlocking != nullptr;
}

inline char HexDigit(u16 value) noexcept {
    return static_cast<char>(value < 10u ? ('0' + static_cast<int>(value))
                                         : ('a' + static_cast<int>(value - 10u)));
}

inline usize FormatU8Decimal(u8 value, char* out) noexcept {
    const int number = static_cast<int>(value);
    usize length = 0;
    if (number >= 100) {
        out[length++] = static_cast<char>('0' + (number / 100));
    }
    if (number >= 10) {
        out[length++] = static_cast<char>('0' + ((number / 10) % 10));
    }
    out[length++] = static_cast<char>('0' + (number % 10));
    return length;
}

inline usize FormatU16Decimal(u16 value, char* out) noexcept {
    char digits[5];
    usize count = 0;
    u16 number = value;
    do {
        digits[count++] = static_cast<char>('0' + (number % 10u));
        number = static_cast<u16>(number / 10u);
    } while (number != 0);
    for (usize i = 0; i < count; ++i) {
        out[i] = digits[count - 1 - i];
    }
    return count;
}

inline int HexValue(char c) noexcept {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

inline bool ParsePortText(const char* text, usize length, u16* out) noexcept {
    if (text == nullptr || out == nullptr || length == 0 || length > 5) {
        return false;
    }
    u32 value = 0;
    for (usize i = 0; i < length; ++i) {
        const char c = text[i];
        if (c < '0' || c > '9') {
            return false;
        }
        value = value * 10u + static_cast<u32>(c - '0');
    }
    if (value > 65535u) {
        return false;
    }
    *out = static_cast<u16>(value);
    return true;
}

} // namespace sockets_detail

using namespace sockets_detail;

// ---------------------------------------------------------------------------
// Backend registry / Регистрация бэкендов
// ---------------------------------------------------------------------------
inline bool InstallSocketBackendHooks(const SocketBackendHooks* hooks) noexcept {
    if (hooks == nullptr) {
        gCustomHooks.store(nullptr, ftl::MemoryOrder::Release);
        return true;
    }
    if (!HasRequiredHooks(*hooks)) {
        return false;
    }
    gInstalledHooks = *hooks;
    gCustomHooks.store(&gInstalledHooks, ftl::MemoryOrder::Release);
    return true;
}

inline BackendKind GetBackendKind() noexcept {
    if (gCustomHooks.load(ftl::MemoryOrder::Acquire) != nullptr) {
        return BackendKind::Custom;
    }
#if defined(_WIN32)
    return BackendKind::Winsock;
#elif defined(FTL_SOCKET_LWIP)
    return BackendKind::Lwip;
#elif defined(__EMSCRIPTEN__)
    return BackendKind::Emscripten;
#else
    return BackendKind::Os;
#endif
}

inline const char* GetBackendName(BackendKind kind) noexcept {
    switch (kind) {
        case BackendKind::Os: return "posix";
        case BackendKind::Winsock: return "winsock2";
        case BackendKind::Emscripten: return "emscripten";
        case BackendKind::Lwip: return "lwip";
        case BackendKind::Custom: return "custom";
    }
    return "unknown";
}

inline const char* GetBackendName() noexcept {
    const SocketBackendHooks* custom =
        gCustomHooks.load(ftl::MemoryOrder::Acquire);
    if (custom != nullptr) {
        return custom->Name != nullptr ? custom->Name : "custom";
    }
    return GetBackendName(GetBackendKind());
}

// ---------------------------------------------------------------------------
// Error names / Имена ошибок
// ---------------------------------------------------------------------------
inline const char* SocketErrorName(SocketError error) noexcept {
    switch (error) {
        case SocketError::None: return "None";
        case SocketError::InvalidArgument: return "InvalidArgument";
        case SocketError::WouldBlock: return "WouldBlock";
        case SocketError::Timeout: return "Timeout";
        case SocketError::Closed: return "Closed";
        case SocketError::ConnectionRefused: return "ConnectionRefused";
        case SocketError::ConnectionReset: return "ConnectionReset";
        case SocketError::AddressInUse: return "AddressInUse";
        case SocketError::AddressNotAvailable: return "AddressNotAvailable";
        case SocketError::NotConnected: return "NotConnected";
        case SocketError::AlreadyConnected: return "AlreadyConnected";
        case SocketError::InProgress: return "InProgress";
        case SocketError::PermissionDenied: return "PermissionDenied";
        case SocketError::NotSupported: return "NotSupported";
        case SocketError::NetworkUnreachable: return "NetworkUnreachable";
        case SocketError::HostUnreachable: return "HostUnreachable";
        case SocketError::MessageTooLarge: return "MessageTooLarge";
        case SocketError::BrokenPipe: return "BrokenPipe";
        case SocketError::System: return "System";
    }
    return "Unknown";
}

// ---------------------------------------------------------------------------
// Address / Адрес
// ---------------------------------------------------------------------------
inline Address Address::AnyIpv4(u16 port) noexcept {
    Address address;
    address.Family_ = AddressFamily::Ipv4;
    address.Port_ = port;
    return address;
}

inline Address Address::AnyIpv6(u16 port) noexcept {
    Address address;
    address.Family_ = AddressFamily::Ipv6;
    address.Port_ = port;
    return address;
}

inline Address Address::LoopbackIpv4(u16 port) noexcept {
    Address address = AnyIpv4(port);
    address.Bytes_[0] = 127;
    address.Bytes_[3] = 1;
    return address;
}

inline Address Address::LoopbackIpv6(u16 port) noexcept {
    Address address = AnyIpv6(port);
    address.Bytes_[15] = 1;
    return address;
}

inline Address Address::Any(AddressFamily family, u16 port) noexcept {
    if (family == AddressFamily::Ipv4) {
        return AnyIpv4(port);
    }
    if (family == AddressFamily::Ipv6) {
        return AnyIpv6(port);
    }
    return Address{};
}

inline Address Address::Loopback(AddressFamily family, u16 port) noexcept {
    if (family == AddressFamily::Ipv4) {
        return LoopbackIpv4(port);
    }
    if (family == AddressFamily::Ipv6) {
        return LoopbackIpv6(port);
    }
    return Address{};
}

inline bool Address::FromIpv4Bytes(const u8 bytes[4], u16 port,
                            Address* out) noexcept {
    if (bytes == nullptr || out == nullptr) {
        return false;
    }
    Address address;
    address.Family_ = AddressFamily::Ipv4;
    address.Port_ = port;
    ftl::mem::Copy(address.Bytes_, bytes, 4);
    *out = address;
    return true;
}

inline bool Address::FromIpv6Bytes(const u8 bytes[16], u16 port, u32 scopeId,
                            Address* out) noexcept {
    if (bytes == nullptr || out == nullptr) {
        return false;
    }
    Address address;
    address.Family_ = AddressFamily::Ipv6;
    address.Port_ = port;
    address.ScopeId_ = scopeId;
    ftl::mem::Copy(address.Bytes_, bytes, 16);
    *out = address;
    return true;
}

inline int Address::NativeFamily() const noexcept {
    if (Family_ == AddressFamily::Ipv4) {
        return AF_INET;
    }
#if FTL_SOCKET_HAS_IPV6
    if (Family_ == AddressFamily::Ipv6) {
        return AF_INET6;
    }
#endif
    return static_cast<int>(AF_UNSPEC);
}

inline bool Address::SetPort(u16 port) noexcept {
    if (!Valid()) {
        return false;
    }
    Port_ = port;
    return true;
}

inline bool Address::SetScopeId(u32 scopeId) noexcept {
    if (Family_ != AddressFamily::Ipv6) {
        return false;
    }
    ScopeId_ = scopeId;
    return true;
}

inline bool Address::IsAny() const noexcept {
    if (Family_ == AddressFamily::Ipv4) {
        for (usize i = 0; i < 4; ++i) {
            if (Bytes_[i] != 0) {
                return false;
            }
        }
        return true;
    }
    if (Family_ == AddressFamily::Ipv6) {
        for (usize i = 0; i < 16; ++i) {
            if (Bytes_[i] != 0) {
                return false;
            }
        }
        return true;
    }
    return false;
}

inline bool Address::IsLoopback() const noexcept {
    if (Family_ == AddressFamily::Ipv4) {
        return Bytes_[0] == 127;
    }
    if (Family_ == AddressFamily::Ipv6) {
        for (usize i = 0; i < 15; ++i) {
            if (Bytes_[i] != 0) {
                return false;
            }
        }
        return Bytes_[15] == 1;
    }
    return false;
}

inline usize Address::AddressSize() const noexcept {
    if (Family_ == AddressFamily::Ipv4) {
        return 4;
    }
    if (Family_ == AddressFamily::Ipv6) {
        return 16;
    }
    return 0;
}

inline SocketLength Address::NativeSize() const noexcept {
    if (Family_ == AddressFamily::Ipv4) {
        return static_cast<SocketLength>(sizeof(sockaddr_in));
    }
#if FTL_SOCKET_HAS_IPV6
    if (Family_ == AddressFamily::Ipv6) {
        return static_cast<SocketLength>(sizeof(sockaddr_in6));
    }
#endif
    return 0;
}

inline bool Address::ToSockaddr(sockaddr_storage* out,
                         SocketLength* outLength) const noexcept {
    if (outLength != nullptr) {
        *outLength = 0;
    }
    if (out == nullptr) {
        return false;
    }
    ftl::mem::Zero(out, sizeof(sockaddr_storage));
    if (Family_ == AddressFamily::Ipv4) {
        sockaddr_in storage{};
        storage.sin_family = AF_INET;
        storage.sin_port = htons(Port_);
        ftl::mem::Copy(&storage.sin_addr, Bytes_, 4);
        ftl::mem::Copy(out, &storage, sizeof(storage));
        if (outLength != nullptr) {
            *outLength = static_cast<SocketLength>(sizeof(storage));
        }
        return true;
    }
#if FTL_SOCKET_HAS_IPV6
    if (Family_ == AddressFamily::Ipv6) {
        sockaddr_in6 storage{};
        storage.sin6_family = AF_INET6;
        storage.sin6_port = htons(Port_);
        storage.sin6_flowinfo = 0;
        ftl::mem::Copy(&storage.sin6_addr, Bytes_, 16);
        storage.sin6_scope_id = ScopeId_;
        ftl::mem::Copy(out, &storage, sizeof(storage));
        if (outLength != nullptr) {
            *outLength = static_cast<SocketLength>(sizeof(storage));
        }
        return true;
    }
#endif
    return false;
}

inline bool Address::ToSockaddr(sockaddr* out, SocketLength capacity,
                         SocketLength* outLength) const noexcept {
    if (outLength != nullptr) {
        *outLength = 0;
    }
    if (out == nullptr) {
        return false;
    }
    sockaddr_storage storage{};
    SocketLength length = 0;
    if (!ToSockaddr(&storage, &length)) {
        return false;
    }
    if (capacity < length) {
        return false;
    }
    ftl::mem::Copy(out, &storage, static_cast<usize>(length));
    if (outLength != nullptr) {
        *outLength = length;
    }
    return true;
}

inline bool Address::FromSockaddr(const sockaddr* address, SocketLength length,
                           Address* out) noexcept {
    if (address == nullptr || out == nullptr) {
        return false;
    }
    if (address->sa_family == AF_INET) {
        if (length < static_cast<SocketLength>(sizeof(sockaddr_in))) {
            return false;
        }
        sockaddr_in storage{};
        ftl::mem::Copy(&storage, address, sizeof(storage));
        Address result;
        result.Family_ = AddressFamily::Ipv4;
        result.Port_ = ntohs(storage.sin_port);
        ftl::mem::Copy(result.Bytes_, &storage.sin_addr, 4);
        *out = result;
        return true;
    }
#if FTL_SOCKET_HAS_IPV6
    if (address->sa_family == AF_INET6) {
        if (length < static_cast<SocketLength>(sizeof(sockaddr_in6))) {
            return false;
        }
        sockaddr_in6 storage{};
        ftl::mem::Copy(&storage, address, sizeof(storage));
        Address result;
        result.Family_ = AddressFamily::Ipv6;
        result.Port_ = ntohs(storage.sin6_port);
        result.ScopeId_ = storage.sin6_scope_id;
        ftl::mem::Copy(result.Bytes_, &storage.sin6_addr, 16);
        *out = result;
        return true;
    }
#endif
    return false;
}

inline bool Address::FormatIp(char* out, usize capacity) const noexcept {
    if (out == nullptr || capacity == 0) {
        return false;
    }
    out[0] = '\0';
    char temp[64];
    usize length = 0;
    if (Family_ == AddressFamily::Ipv4) {
        for (usize i = 0; i < 4; ++i) {
            if (i != 0) {
                temp[length++] = '.';
            }
            length += FormatU8Decimal(Bytes_[i], temp + length);
        }
    } else if (Family_ == AddressFamily::Ipv6) {
        u16 groups[8];
        for (usize i = 0; i < 8; ++i) {
            groups[i] = static_cast<u16>(
                (static_cast<unsigned>(Bytes_[2 * i]) << 8) |
                static_cast<unsigned>(Bytes_[2 * i + 1]));
        }
        int bestStart = -1;
        int bestLength = 0;
        int index = 0;
        while (index < 8) {
            if (groups[index] == 0) {
                const int start = index;
                while (index < 8 && groups[index] == 0) {
                    ++index;
                }
                const int runLength = index - start;
                if (runLength >= 2 && runLength > bestLength) {
                    bestStart = start;
                    bestLength = runLength;
                }
            } else {
                ++index;
            }
        }
        for (int group = 0; group < 8; ++group) {
            if (bestLength >= 2 && group == bestStart) {
                temp[length++] = ':';
                temp[length++] = ':';
                group += bestLength - 1;
                continue;
            }
            if (length > 0 && temp[length - 1] != ':') {
                temp[length++] = ':';
            }
            u16 value = groups[group];
            if (value == 0) {
                temp[length++] = '0';
            } else {
                char digits[4];
                usize count = 0;
                while (value != 0) {
                    digits[count++] = HexDigit(static_cast<u16>(value & 0xFu));
                    value = static_cast<u16>(value >> 4);
                }
                while (count > 0) {
                    temp[length++] = digits[--count];
                }
            }
        }
    } else {
        return false;
    }
    if (length + 1 > capacity) {
        return false;
    }
    ftl::mem::Copy(out, temp, length);
    out[length] = '\0';
    return true;
}

inline bool Address::Format(char* out, usize capacity) const noexcept {
    if (out == nullptr || capacity == 0) {
        return false;
    }
    out[0] = '\0';
    char ip[64];
    if (!FormatIp(ip, sizeof(ip))) {
        return false;
    }
    usize ipLength = 0;
    while (ip[ipLength] != '\0') {
        ++ipLength;
    }
    char temp[80];
    usize length = 0;
    if (Family_ == AddressFamily::Ipv6) {
        temp[length++] = '[';
        ftl::mem::Copy(temp + length, ip, ipLength);
        length += ipLength;
        temp[length++] = ']';
    } else {
        ftl::mem::Copy(temp + length, ip, ipLength);
        length += ipLength;
    }
    temp[length++] = ':';
    length += FormatU16Decimal(Port_, temp + length);
    if (length + 1 > capacity) {
        return false;
    }
    ftl::mem::Copy(out, temp, length);
    out[length] = '\0';
    return true;
}

inline AddressString Address::ToString() const noexcept {
    AddressString result;
    if (!Format(result.Data, sizeof(result.Data))) {
        result.Data[0] = '\0';
        result.Length = 0;
        return result;
    }
    usize length = 0;
    while (result.Data[length] != '\0') {
        ++length;
    }
    result.Length = length;
    return result;
}

inline bool Address::operator==(const Address& other) const noexcept {
    if (Family_ != other.Family_ || Port_ != other.Port_ ||
        ScopeId_ != other.ScopeId_) {
        return false;
    }
    return ftl::mem::Compare(Bytes_, other.Bytes_, sizeof(Bytes_)) == 0;
}

inline bool ParseIpv4(const char* text, Address* out, u16 port) noexcept {
    if (text == nullptr || out == nullptr) {
        return false;
    }
    u8 bytes[4] = {};
    usize position = 0;
    for (int part = 0; part < 4; ++part) {
        if (text[position] < '0' || text[position] > '9') {
            return false;
        }
        const char first = text[position];
        int value = 0;
        int digits = 0;
        while (text[position] >= '0' && text[position] <= '9') {
            if (digits >= 3) {
                return false;
            }
            value = value * 10 + (text[position] - '0');
            ++digits;
            ++position;
        }
        if (digits == 0 || value > 255) {
            return false;
        }
        if (digits > 1 && first == '0') {
            return false;
        }
        bytes[part] = static_cast<u8>(value);
        if (part < 3) {
            if (text[position] != '.') {
                return false;
            }
            ++position;
        }
    }
    if (text[position] != '\0') {
        return false;
    }
    return Address::FromIpv4Bytes(bytes, port, out);
}

inline bool ParseIpv6(const char* text, Address* out, u16 port) noexcept {
    if (text == nullptr || out == nullptr || text[0] == '\0') {
        return false;
    }
    u16 groups[8] = {};
    int count = 0;
    bool compressed = false;
    int compressAt = -1;
    const char* p = text;
    if (p[0] == ':') {
        if (p[1] != ':') {
            return false;
        }
        compressed = true;
        compressAt = 0;
        p += 2;
        if (*p == '\0') {
            u8 zero[16] = {};
            return Address::FromIpv6Bytes(zero, port, 0, out);
        }
    }
    while (*p != '\0') {
        if (count >= 8) {
            return false;
        }
        bool isIpv4 = false;
        for (const char* q = p; *q != '\0' && *q != ':'; ++q) {
            if (*q == '.') {
                isIpv4 = true;
                break;
            }
        }
        if (isIpv4) {
            Address v4;
            if (!ParseIpv4(p, &v4, 0)) {
                return false;
            }
            if (count + 2 > 8) {
                return false;
            }
            const u8* bytes = v4.AddressBytes();
            groups[count++] = static_cast<u16>(
                (static_cast<unsigned>(bytes[0]) << 8) |
                static_cast<unsigned>(bytes[1]));
            groups[count++] = static_cast<u16>(
                (static_cast<unsigned>(bytes[2]) << 8) |
                static_cast<unsigned>(bytes[3]));
            break;
        }
        int digits = 0;
        unsigned value = 0;
        while (*p != ':' && *p != '\0') {
            const int digit = HexValue(*p);
            if (digit < 0 || digits >= 4) {
                return false;
            }
            value = (value << 4) | static_cast<unsigned>(digit);
            ++digits;
            ++p;
        }
        if (digits == 0) {
            return false;
        }
        groups[count++] = static_cast<u16>(value);
        if (*p == '\0') {
            break;
        }
        ++p;
        if (*p == ':') {
            if (compressed) {
                return false;
            }
            compressed = true;
            compressAt = count;
            ++p;
            if (*p == '\0') {
                break;
            }
        } else if (*p == '\0') {
            return false;
        }
    }
    if (compressed) {
        if (count > 7) {
            return false;
        }
    } else if (count != 8) {
        return false;
    }
    u16 full[8] = {};
    if (compressed) {
        const int zeros = 8 - count;
        for (int i = 0; i < compressAt; ++i) {
            full[i] = groups[i];
        }
        const int tailStart = compressAt + zeros;
        for (int i = compressAt; i < count; ++i) {
            full[tailStart + (i - compressAt)] = groups[i];
        }
    } else {
        for (int i = 0; i < 8; ++i) {
            full[i] = groups[i];
        }
    }
    u8 bytes[16];
    for (int i = 0; i < 8; ++i) {
        bytes[2 * i] = static_cast<u8>((full[i] >> 8) & 0xFFu);
        bytes[2 * i + 1] = static_cast<u8>(full[i] & 0xFFu);
    }
    return Address::FromIpv6Bytes(bytes, port, 0, out);
}

inline bool ParseAddress(const char* text, Address* out, u16 defaultPort) noexcept {
    if (text == nullptr || out == nullptr || text[0] == '\0') {
        return false;
    }
    if (text[0] == '[') {
        char host[64];
        usize count = 0;
        const char* p = text + 1;
        while (*p != '\0' && *p != ']') {
            if (count + 1 >= sizeof(host)) {
                return false;
            }
            host[count++] = *p++;
        }
        if (*p != ']') {
            return false;
        }
        host[count] = '\0';
        ++p;
        u16 port = defaultPort;
        if (*p == ':') {
            ++p;
            const char* portStart = p;
            while (*p != '\0') {
                ++p;
            }
            if (!ParsePortText(portStart,
                               static_cast<usize>(p - portStart), &port)) {
                return false;
            }
        } else if (*p != '\0') {
            return false;
        }
        Address parsed;
        if (!ParseIpv6(host, &parsed, port)) {
            return false;
        }
        *out = parsed;
        return true;
    }
    int colons = 0;
    usize length = 0;
    const char* firstColon = nullptr;
    for (const char* p = text; *p != '\0'; ++p) {
        if (*p == ':') {
            if (colons == 0) {
                firstColon = p;
            }
            ++colons;
        }
        ++length;
        if (length > 128) {
            return false;
        }
    }
    if (colons == 0) {
        Address parsed;
        if (!ParseIpv4(text, &parsed, defaultPort)) {
            return false;
        }
        *out = parsed;
        return true;
    }
    if (colons == 1) {
        const usize hostLength = static_cast<usize>(firstColon - text);
        if (hostLength == 0 || hostLength >= 64) {
            return false;
        }
        char host[64];
        ftl::mem::Copy(host, text, hostLength);
        host[hostLength] = '\0';
        Address parsed;
        if (!ParseIpv4(host, &parsed, 0)) {
            return false;
        }
        const char* portStart = firstColon + 1;
        usize portLength = 0;
        while (portStart[portLength] != '\0') {
            ++portLength;
        }
        u16 port = 0;
        if (!ParsePortText(portStart, portLength, &port)) {
            return false;
        }
        (void)parsed.SetPort(port);
        *out = parsed;
        return true;
    }
    Address parsed;
    if (!ParseIpv6(text, &parsed, defaultPort)) {
        return false;
    }
    *out = parsed;
    return true;
}

// ---------------------------------------------------------------------------
// Poll / Опрос
// ---------------------------------------------------------------------------
inline SocketResult Poll(PollFd* fds, usize count, i32 timeoutMs,
                  i32* outReady) noexcept {
    if (outReady != nullptr) {
        *outReady = 0;
    }
    if (count > 0 && fds == nullptr) {
        return SocketResult::Failure(SocketError::InvalidArgument);
    }
    if (timeoutMs < 0) {
        timeoutMs = kTimeoutInfinite;
    }
    if (count == 0) {
        if (timeoutMs > 0) {
            ftl::sys::SleepNs(static_cast<Int64>(timeoutMs) * 1000000ll);
        }
        return SocketResult::Success();
    }
    for (usize i = 0; i < count; ++i) {
        fds[i].Revents = PollEvent::None;
    }
    const SocketBackendHooks* hooks = ActiveHooks();
    i32 ready = 0;
    i32 systemError = 0;
    const SocketError error = hooks->Poll(
        fds, count, static_cast<int>(timeoutMs), &ready, &systemError);
    if (error != SocketError::None) {
        return SocketResult::Failure(error, systemError);
    }
    if (outReady != nullptr) {
        *outReady = ready;
    }
    return SocketResult::Success();
}

// ---------------------------------------------------------------------------
// Socket / RAII-дескриптор
// ---------------------------------------------------------------------------
inline Socket::~Socket() noexcept {
    (void)Close();
}

inline Socket::Socket(Socket&& other) noexcept
    : Handle_(other.Handle_), NonBlocking_(other.NonBlocking_) {
    other.Handle_ = kInvalidSocket;
    other.NonBlocking_ = false;
}

inline Socket& Socket::operator=(Socket&& other) noexcept {
    if (this != &other) {
        (void)Close();
        Handle_ = other.Handle_;
        NonBlocking_ = other.NonBlocking_;
        other.Handle_ = kInvalidSocket;
        other.NonBlocking_ = false;
    }
    return *this;
}

inline SocketResult Socket::Open(AddressFamily family, int type,
                          int protocol) noexcept {
    if (IsOpen()) {
        return SocketResult::Failure(SocketError::AlreadyConnected);
    }
    int nativeFamily = 0;
    if (family == AddressFamily::Ipv4) {
        nativeFamily = AF_INET;
    } else if (family == AddressFamily::Ipv6) {
#if FTL_SOCKET_HAS_IPV6
        nativeFamily = AF_INET6;
#else
        return SocketResult::Failure(SocketError::NotSupported);
#endif
    } else {
        return SocketResult::Failure(SocketError::InvalidArgument);
    }
    NativeSocket handle = kInvalidSocket;
    i32 systemError = 0;
    const SocketBackendHooks* hooks = ActiveHooks();
    const SocketError error =
        hooks->Open(nativeFamily, type, protocol, &handle, &systemError);
    if (error != SocketError::None) {
        return SocketResult::Failure(error, systemError);
    }
    if (handle == kInvalidSocket) {
        return SocketResult::Failure(SocketError::System, systemError);
    }
    Handle_ = handle;
    NonBlocking_ = false;
    return SocketResult::Success();
}

inline SocketResult Socket::OpenIpv4(int type, int protocol) noexcept {
    return Open(AddressFamily::Ipv4, type, protocol);
}

inline SocketResult Socket::OpenIpv6(int type, int protocol) noexcept {
    return Open(AddressFamily::Ipv6, type, protocol);
}

inline SocketResult Socket::Adopt(NativeSocket handle) noexcept {
    if (handle == kInvalidSocket) {
        return SocketResult::Failure(SocketError::InvalidArgument);
    }
    if (IsOpen()) {
        return SocketResult::Failure(SocketError::AlreadyConnected);
    }
    Handle_ = handle;
    NonBlocking_ = false;
    return SocketResult::Success();
}

inline NativeSocket Socket::Release() noexcept {
    const NativeSocket handle = Handle_;
    Handle_ = kInvalidSocket;
    NonBlocking_ = false;
    return handle;
}

inline SocketResult Socket::Close() noexcept {
    if (Handle_ == kInvalidSocket) {
        return SocketResult::Success();
    }
    const NativeSocket handle = Handle_;
    Handle_ = kInvalidSocket;
    NonBlocking_ = false;
    const SocketBackendHooks* hooks = ActiveHooks();
    return MakeResult(hooks->Close(handle));
}

inline SocketResult Socket::Bind(const Address& address) noexcept {
    if (!IsOpen()) {
        return SocketResult::Failure(SocketError::NotConnected);
    }
    if (!address.Valid()) {
        return SocketResult::Failure(SocketError::InvalidArgument);
    }
    sockaddr_storage storage{};
    SocketLength length = 0;
    if (!address.ToSockaddr(&storage, &length)) {
        return SocketResult::Failure(SocketError::InvalidArgument);
    }
    const SocketBackendHooks* hooks = ActiveHooks();
    i32 systemError = 0;
    const SocketError error = hooks->Bind(
        Handle_, reinterpret_cast<const sockaddr*>(&storage), length,
        &systemError);
    return MakeResult(error, systemError);
}

inline SocketResult Socket::Listen(int backlog) noexcept {
    if (!IsOpen()) {
        return SocketResult::Failure(SocketError::NotConnected);
    }
    if (backlog < 0) {
        return SocketResult::Failure(SocketError::InvalidArgument);
    }
    const SocketBackendHooks* hooks = ActiveHooks();
    i32 systemError = 0;
    const SocketError error = hooks->Listen(Handle_, backlog, &systemError);
    return MakeResult(error, systemError);
}

inline SocketResult Socket::Accept(Address* peer, Socket* outSocket) noexcept {
    if (!IsOpen()) {
        return SocketResult::Failure(SocketError::NotConnected);
    }
    if (outSocket == nullptr || outSocket == this) {
        return SocketResult::Failure(SocketError::InvalidArgument);
    }
    if (outSocket->IsOpen()) {
        return SocketResult::Failure(SocketError::AlreadyConnected);
    }
    sockaddr_storage storage{};
    SocketLength length = static_cast<SocketLength>(sizeof(storage));
    NativeSocket accepted = kInvalidSocket;
    i32 systemError = 0;
    const SocketBackendHooks* hooks = ActiveHooks();
    const SocketError error = hooks->Accept(
        Handle_,
        peer != nullptr ? reinterpret_cast<sockaddr*>(&storage) : nullptr,
        peer != nullptr ? &length : nullptr, &accepted, &systemError);
    if (error != SocketError::None) {
        return SocketResult::Failure(error, systemError);
    }
    if (accepted == kInvalidSocket) {
        return SocketResult::Failure(SocketError::System, systemError);
    }
    Address peerAddress;
    if (peer != nullptr) {
        if (!Address::FromSockaddr(reinterpret_cast<const sockaddr*>(&storage),
                                   length, &peerAddress)) {
            (void)hooks->Close(accepted);
            return SocketResult::Failure(SocketError::InvalidArgument, systemError);
        }
    }
    outSocket->Handle_ = accepted;
    outSocket->NonBlocking_ = false;
    if (peer != nullptr) {
        *peer = peerAddress;
    }
    return SocketResult::Success();
}

inline SocketResult Socket::Connect(const Address& address) noexcept {
    if (!IsOpen()) {
        return SocketResult::Failure(SocketError::NotConnected);
    }
    if (!address.Valid()) {
        return SocketResult::Failure(SocketError::InvalidArgument);
    }
    sockaddr_storage storage{};
    SocketLength length = 0;
    if (!address.ToSockaddr(&storage, &length)) {
        return SocketResult::Failure(SocketError::InvalidArgument);
    }
    const SocketBackendHooks* hooks = ActiveHooks();
    i32 systemError = 0;
    const SocketError error = hooks->Connect(
        Handle_, reinterpret_cast<const sockaddr*>(&storage), length,
        &systemError);
    return MakeResult(error, systemError);
}

inline SocketResult Socket::Shutdown(ShutdownMode mode) noexcept {
    if (!IsOpen()) {
        return SocketResult::Failure(SocketError::NotConnected);
    }
    const SocketBackendHooks* hooks = ActiveHooks();
    i32 systemError = 0;
    const SocketError error = hooks->Shutdown(Handle_, mode, &systemError);
    return MakeResult(error, systemError);
}

inline SocketResult Socket::SetNonBlocking(bool enabled) noexcept {
    if (!IsOpen()) {
        return SocketResult::Failure(SocketError::NotConnected);
    }
    const SocketBackendHooks* hooks = ActiveHooks();
    i32 systemError = 0;
    const SocketError error =
        hooks->SetNonBlocking(Handle_, enabled, &systemError);
    if (error == SocketError::None) {
        NonBlocking_ = enabled;
    }
    return MakeResult(error, systemError);
}

inline SocketResult Socket::SetNoDelay(bool enabled) noexcept {
    if (!IsOpen()) {
        return SocketResult::Failure(SocketError::NotConnected);
    }
    const SocketBackendHooks* hooks = ActiveHooks();
    if (hooks->SetNoDelay == nullptr) {
        return SocketResult::Failure(SocketError::NotSupported);
    }
    i32 systemError = 0;
    const SocketError error =
        hooks->SetNoDelay(Handle_, enabled, &systemError);
    return MakeResult(error, systemError);
}

inline SocketResult Socket::SetReuseAddress(bool enabled) noexcept {
    if (!IsOpen()) {
        return SocketResult::Failure(SocketError::NotConnected);
    }
    const SocketBackendHooks* hooks = ActiveHooks();
    if (hooks->SetReuseAddress == nullptr) {
        return SocketResult::Failure(SocketError::NotSupported);
    }
    i32 systemError = 0;
    const SocketError error =
        hooks->SetReuseAddress(Handle_, enabled, &systemError);
    return MakeResult(error, systemError);
}

inline SocketResult Socket::SetBroadcast(bool enabled) noexcept {
    if (!IsOpen()) {
        return SocketResult::Failure(SocketError::NotConnected);
    }
    const SocketBackendHooks* hooks = ActiveHooks();
    if (hooks->SetBroadcast == nullptr) {
        return SocketResult::Failure(SocketError::NotSupported);
    }
    i32 systemError = 0;
    const SocketError error =
        hooks->SetBroadcast(Handle_, enabled, &systemError);
    return MakeResult(error, systemError);
}

inline SocketResult Socket::GetLocalAddress(Address* out) const noexcept {
    if (!IsOpen()) {
        return SocketResult::Failure(SocketError::NotConnected);
    }
    if (out == nullptr) {
        return SocketResult::Failure(SocketError::InvalidArgument);
    }
    const SocketBackendHooks* hooks = ActiveHooks();
    if (hooks->GetLocalAddress == nullptr) {
        return SocketResult::Failure(SocketError::NotSupported);
    }
    i32 systemError = 0;
    const SocketError error =
        hooks->GetLocalAddress(Handle_, out, &systemError);
    return MakeResult(error, systemError);
}

inline SocketResult Socket::GetPeerAddress(Address* out) const noexcept {
    if (!IsOpen()) {
        return SocketResult::Failure(SocketError::NotConnected);
    }
    if (out == nullptr) {
        return SocketResult::Failure(SocketError::InvalidArgument);
    }
    const SocketBackendHooks* hooks = ActiveHooks();
    if (hooks->GetPeerAddress == nullptr) {
        return SocketResult::Failure(SocketError::NotSupported);
    }
    i32 systemError = 0;
    const SocketError error =
        hooks->GetPeerAddress(Handle_, out, &systemError);
    return MakeResult(error, systemError);
}

inline SocketIoResult Socket::Send(const void* data, usize size, int flags) noexcept {
    if (!IsOpen()) {
        return SocketIoResult::Failure(SocketError::NotConnected);
    }
    if (size > 0 && data == nullptr) {
        return SocketIoResult::Failure(SocketError::InvalidArgument);
    }
    if (size == 0 && data == nullptr) {
        return SocketIoResult::Success(0);
    }
    const SocketBackendHooks* hooks = ActiveHooks();
    usize sent = 0;
    i32 systemError = 0;
    const SocketError error =
        hooks->Send(Handle_, data, size, flags, &sent, &systemError);
    if (error != SocketError::None) {
        return SocketIoResult::Failure(error, systemError, sent);
    }
    return SocketIoResult::Success(sent);
}

inline SocketIoResult Socket::Recv(void* data, usize size, int flags) noexcept {
    if (!IsOpen()) {
        return SocketIoResult::Failure(SocketError::NotConnected);
    }
    if (size > 0 && data == nullptr) {
        return SocketIoResult::Failure(SocketError::InvalidArgument);
    }
    if (size == 0) {
        return SocketIoResult::Success(0);
    }
    const SocketBackendHooks* hooks = ActiveHooks();
    usize received = 0;
    i32 systemError = 0;
    const SocketError error =
        hooks->Recv(Handle_, data, size, flags, &received, &systemError);
    if (error != SocketError::None) {
        return SocketIoResult::Failure(error, systemError, received);
    }
    return SocketIoResult::Success(received);
}

inline SocketIoResult Socket::SendTo(const void* data, usize size, const Address& destination,
                        int flags) noexcept {
    if (!IsOpen()) {
        return SocketIoResult::Failure(SocketError::NotConnected);
    }
    if ((size > 0 && data == nullptr) || !destination.Valid()) {
        return SocketIoResult::Failure(SocketError::InvalidArgument);
    }
    if (size == 0 && data == nullptr) {
        return SocketIoResult::Success(0);
    }
    sockaddr_storage storage{};
    SocketLength length = 0;
    if (!destination.ToSockaddr(&storage, &length)) {
        return SocketIoResult::Failure(SocketError::InvalidArgument);
    }
    const SocketBackendHooks* hooks = ActiveHooks();
    if (hooks->SendTo == nullptr) {
        return SocketIoResult::Failure(SocketError::NotSupported);
    }
    usize sent = 0;
    i32 systemError = 0;
    const SocketError error = hooks->SendTo(
        Handle_, data, size, flags,
        reinterpret_cast<const sockaddr*>(&storage), length, &sent,
        &systemError);
    if (error != SocketError::None) {
        return SocketIoResult::Failure(error, systemError, sent);
    }
    return SocketIoResult::Success(sent);
}

inline SocketIoResult Socket::RecvFrom(void* data, usize size, Address* sender,
                          int flags) noexcept {
    if (!IsOpen()) {
        return SocketIoResult::Failure(SocketError::NotConnected);
    }
    if (size > 0 && data == nullptr) {
        return SocketIoResult::Failure(SocketError::InvalidArgument);
    }
    const SocketBackendHooks* hooks = ActiveHooks();
    if (hooks->RecvFrom == nullptr) {
        return SocketIoResult::Failure(SocketError::NotSupported);
    }
    sockaddr_storage storage{};
    SocketLength length = static_cast<SocketLength>(sizeof(storage));
    usize received = 0;
    i32 systemError = 0;
    const SocketError error = hooks->RecvFrom(
        Handle_, data, size, flags,
        sender != nullptr ? reinterpret_cast<sockaddr*>(&storage) : nullptr,
        sender != nullptr ? &length : nullptr, &received, &systemError);
    if (error != SocketError::None) {
        return SocketIoResult::Failure(error, systemError, received);
    }
    if (sender != nullptr) {
        if (!Address::FromSockaddr(reinterpret_cast<const sockaddr*>(&storage),
                                   length, sender)) {
            return SocketIoResult::Failure(SocketError::InvalidArgument, systemError,
                                     received);
        }
    }
    return SocketIoResult::Success(received);
}

inline SocketError Socket::GetSocketError(i32* outSystem) const noexcept {
    if (!IsOpen()) {
        return SocketError::NotConnected;
    }
    const SocketBackendHooks* hooks = ActiveHooks();
    if (hooks->GetSocketError == nullptr) {
        SetSystemError(outSystem, 0);
        return SocketError::NotSupported;
    }
    i32 systemError = 0;
    const SocketError error = hooks->GetSocketError(Handle_, &systemError);
    SetSystemError(outSystem, systemError);
    return error;
}

// ---------------------------------------------------------------------------
// TcpListener / TCP-слушатель
// ---------------------------------------------------------------------------
inline SocketResult TcpListener::Open(AddressFamily family) noexcept {
    if (Socket_.IsOpen()) {
        return SocketResult::Failure(SocketError::AlreadyConnected);
    }
    return Socket_.Open(family, SOCK_STREAM, 0);
}

inline SocketResult TcpListener::OpenIpv4() noexcept {
    return Open(AddressFamily::Ipv4);
}

inline SocketResult TcpListener::OpenIpv6() noexcept {
    return Open(AddressFamily::Ipv6);
}

inline SocketResult TcpListener::SetReuseAddress(bool enabled) noexcept {
    return Socket_.SetReuseAddress(enabled);
}

inline SocketResult TcpListener::SetNonBlocking(bool enabled) noexcept {
    return Socket_.SetNonBlocking(enabled);
}

inline SocketResult TcpListener::Bind(const Address& local,
                               bool reuseAddress) noexcept {
    if (!Socket_.IsOpen()) {
        return SocketResult::Failure(SocketError::NotConnected);
    }
    if (!local.Valid()) {
        return SocketResult::Failure(SocketError::InvalidArgument);
    }
    if (reuseAddress) {
        const SocketResult option = Socket_.SetReuseAddress(true);
        if (!option.Ok() && option.Error != SocketError::NotSupported) {
            return option;
        }
    }
    return Socket_.Bind(local);
}

inline SocketResult TcpListener::Listen(int backlog) noexcept {
    return Socket_.Listen(backlog);
}

inline SocketResult TcpListener::BindAndListen(const Address& local, int backlog,
                                        bool reuseAddress) noexcept {
    if (!local.Valid()) {
        return SocketResult::Failure(SocketError::InvalidArgument);
    }
    if (!Socket_.IsOpen()) {
        const SocketResult opened = Open(local.Family());
        if (!opened.Ok()) {
            return opened;
        }
    }
    const SocketResult bound = Bind(local, reuseAddress);
    if (!bound.Ok()) {
        return bound;
    }
    return Listen(backlog);
}

inline SocketResult TcpListener::LocalAddress(Address* out) const noexcept {
    return Socket_.GetLocalAddress(out);
}

inline SocketResult TcpListener::LocalPort(u16* outPort) const noexcept {
    if (outPort == nullptr) {
        return SocketResult::Failure(SocketError::InvalidArgument);
    }
    Address local;
    const SocketResult result = Socket_.GetLocalAddress(&local);
    if (result.Ok()) {
        *outPort = local.Port();
    }
    return result;
}

inline SocketResult TcpListener::Accept(Address* peer, TcpStream* out,
                                 i32 timeoutMs) noexcept {
    if (!Socket_.IsOpen()) {
        return SocketResult::Failure(SocketError::NotConnected);
    }
    if (out == nullptr) {
        return SocketResult::Failure(SocketError::InvalidArgument);
    }
    if (timeoutMs < 0) {
        timeoutMs = kTimeoutInfinite;
    }
    TemporaryNonBlocking nonBlockingGuard;
    const SocketResult prepared = nonBlockingGuard.Prepare(Socket_, timeoutMs);
    if (!prepared.Ok()) {
        return prepared;
    }
    Deadline deadline(timeoutMs);
    for (;;) {
        i32 waitMs = kTimeoutInfinite;
        if (timeoutMs == 0) {
            waitMs = 0;
        } else if (timeoutMs > 0) {
            waitMs = deadline.RemainingMs();
            if (waitMs <= 0) {
                return SocketResult::Failure(SocketError::Timeout);
            }
        }
        PollFd fd;
        fd.Handle = Socket_.Native();
        fd.Events = PollEvent::Readable;
        fd.Revents = PollEvent::None;
        i32 ready = 0;
        const SocketResult polled = Poll(&fd, 1, waitMs, &ready);
        if (!polled.Ok()) {
            return polled;
        }
        if (ready == 0) {
            return SocketResult::Failure(timeoutMs == 0 ? SocketError::WouldBlock
                                                        : SocketError::Timeout);
        }
        Socket child;
        Address peerAddress;
        const SocketResult accepted =
            Socket_.Accept(peer != nullptr ? &peerAddress : nullptr, &child);
        if (accepted.Error == SocketError::WouldBlock ||
            accepted.Error == SocketError::InProgress) {
            if (timeoutMs == 0) {
                return SocketResult::Failure(SocketError::WouldBlock);
            }
            continue;
        }
        if (!accepted.Ok()) {
            return accepted;
        }
        if (peer != nullptr) {
            *peer = peerAddress;
        }
        *out = TcpStream(ftl::Move(child));
        return SocketResult::Success();
    }
}

inline SocketResult TcpListener::Close() noexcept {
    return Socket_.Close();
}

// ---------------------------------------------------------------------------
// TcpStream / TCP-поток
// ---------------------------------------------------------------------------
inline TcpStream::TcpStream(Socket&& socket) noexcept
    : Socket_(ftl::Move(socket)),
      SendTimeoutMs_(kTimeoutInfinite),
      RecvTimeoutMs_(kTimeoutInfinite) {}

inline SocketResult TcpStream::Connect(const Address& address, TcpStream* out,
                                i32 timeoutMs, bool keepNonBlocking) noexcept {
    if (out == nullptr || !address.Valid()) {
        return SocketResult::Failure(SocketError::InvalidArgument);
    }
    if (timeoutMs < 0) {
        timeoutMs = kTimeoutInfinite;
    }
    Socket socket;
    SocketResult result = socket.Open(address.Family(), SOCK_STREAM, 0);
    if (!result.Ok()) {
        return result;
    }
    result = socket.SetNonBlocking(true);
    if (!result.Ok()) {
        return result;
    }
    result = socket.Connect(address);
    bool connected = false;
    if (result.Ok()) {
        connected = true;
    } else if (result.Error == SocketError::InProgress ||
               result.Error == SocketError::WouldBlock) {
        Deadline deadline(timeoutMs);
        for (;;) {
            i32 waitMs = kTimeoutInfinite;
            if (timeoutMs == 0) {
                waitMs = 0;
            } else if (timeoutMs > 0) {
                waitMs = deadline.RemainingMs();
                if (waitMs <= 0) {
                    return SocketResult::Failure(SocketError::Timeout);
                }
            }
            PollFd fd;
            fd.Handle = socket.Native();
            fd.Events = PollEvent::Writable;
            fd.Revents = PollEvent::None;
            i32 ready = 0;
            const SocketResult polled = Poll(&fd, 1, waitMs, &ready);
            if (!polled.Ok()) {
                return polled;
            }
            if (ready == 0) {
                return SocketResult::Failure(SocketError::Timeout);
            }
            i32 systemError = 0;
            const SocketError pending = socket.GetSocketError(&systemError);
            const bool writable = HasEvent(fd.Revents, PollEvent::Writable);
            const bool failed = HasEvent(fd.Revents, PollEvent::Error) ||
                                HasEvent(fd.Revents, PollEvent::HangUp) ||
                                HasEvent(fd.Revents, PollEvent::Invalid);
            if (pending == SocketError::NotSupported) {
                if (failed) {
                    return SocketResult::Failure(SocketError::ConnectionRefused,
                                                 systemError);
                }
                if (writable) {
                    connected = true;
                    break;
                }
            } else if (pending != SocketError::None) {
                return SocketResult::Failure(pending, systemError);
            } else if (writable) {
                connected = true;
                break;
            } else if (failed) {
                return SocketResult::Failure(SocketError::ConnectionRefused,
                                             systemError);
            }
            if (timeoutMs == 0) {
                return SocketResult::Failure(SocketError::Timeout);
            }
        }
    } else {
        return result;
    }
    if (!connected) {
        return SocketResult::Failure(SocketError::System);
    }
    if (!keepNonBlocking) {
        result = socket.SetNonBlocking(false);
        if (!result.Ok()) {
            return result;
        }
    }
    *out = TcpStream(ftl::Move(socket));
    return SocketResult::Success();
}

inline SocketResult TcpStream::Close() noexcept {
    return Socket_.Close();
}

inline SocketResult TcpStream::Shutdown(ShutdownMode mode) noexcept {
    return Socket_.Shutdown(mode);
}

inline SocketResult TcpStream::ShutdownSend() noexcept {
    return Socket_.Shutdown(ShutdownMode::Send);
}

inline SocketResult TcpStream::ShutdownReceive() noexcept {
    return Socket_.Shutdown(ShutdownMode::Receive);
}

inline SocketResult TcpStream::SetNoDelay(bool enabled) noexcept {
    return Socket_.SetNoDelay(enabled);
}

inline SocketResult TcpStream::SetNonBlocking(bool enabled) noexcept {
    return Socket_.SetNonBlocking(enabled);
}

inline SocketResult TcpStream::LocalAddress(Address* out) const noexcept {
    return Socket_.GetLocalAddress(out);
}

inline SocketResult TcpStream::PeerAddress(Address* out) const noexcept {
    return Socket_.GetPeerAddress(out);
}

inline SocketResult TcpStream::SetSendTimeoutMs(i32 timeoutMs) noexcept {
    SendTimeoutMs_ = timeoutMs < 0 ? kTimeoutInfinite : timeoutMs;
    return SocketResult::Success();
}

inline SocketResult TcpStream::SetRecvTimeoutMs(i32 timeoutMs) noexcept {
    RecvTimeoutMs_ = timeoutMs < 0 ? kTimeoutInfinite : timeoutMs;
    return SocketResult::Success();
}

inline SocketResult TcpStream::SendAll(const void* data, usize size) noexcept {
    return SendAll(data, size, SendTimeoutMs_);
}

inline SocketResult TcpStream::SendAll(const void* data, usize size,
                                i32 timeoutMs) noexcept {
    if (!Socket_.IsOpen()) {
        return SocketResult::Failure(SocketError::NotConnected);
    }
    if (size > 0 && data == nullptr) {
        return SocketResult::Failure(SocketError::InvalidArgument);
    }
    if (size == 0) {
        return SocketResult::Success();
    }
    if (timeoutMs < 0) {
        timeoutMs = kTimeoutInfinite;
    }
    TemporaryNonBlocking nonBlockingGuard;
    const SocketResult prepared = nonBlockingGuard.Prepare(Socket_, timeoutMs);
    if (!prepared.Ok()) {
        return SocketResult::Failure(prepared.Error, prepared.SystemError);
    }
    const u8* bytes = static_cast<const u8*>(data);
    usize total = 0;
    Deadline deadline(timeoutMs);
    while (total < size) {
        if (timeoutMs >= 0) {
            i32 waitMs = 0;
            if (timeoutMs == 0) {
                waitMs = 0;
            } else {
                waitMs = deadline.RemainingMs();
                if (waitMs <= 0) {
                    return SocketResult::Failure(SocketError::Timeout, 0, total);
                }
            }
            PollFd fd;
            fd.Handle = Socket_.Native();
            fd.Events = PollEvent::Writable;
            fd.Revents = PollEvent::None;
            i32 ready = 0;
            const SocketResult polled = Poll(&fd, 1, waitMs, &ready);
            if (!polled.Ok()) {
                return SocketResult::Failure(polled.Error, polled.SystemError,
                                             total);
            }
            if (ready == 0) {
                return SocketResult::Failure(
                    timeoutMs == 0 ? SocketError::WouldBlock : SocketError::Timeout,
                    0, total);
            }
        }
        const SocketIoResult io = Socket_.Send(bytes + total, size - total, 0);
        if (io.Ok()) {
            if (io.Bytes == 0) {
                return SocketResult::Failure(SocketError::Closed,
                                             io.SystemError, total);
            }
            total += io.Bytes;
            continue;
        }
        if (io.Error == SocketError::WouldBlock) {
            if (timeoutMs == 0) {
                return SocketResult::Failure(SocketError::WouldBlock,
                                             io.SystemError, total);
            }
            if (timeoutMs == kTimeoutInfinite) {
                PollFd fd;
                fd.Handle = Socket_.Native();
                fd.Events = PollEvent::Writable;
                fd.Revents = PollEvent::None;
                i32 ready = 0;
                const SocketResult polled = Poll(&fd, 1, kTimeoutInfinite, &ready);
                if (!polled.Ok()) {
                    return SocketResult::Failure(polled.Error,
                                                 polled.SystemError, total);
                }
            }
            continue;
        }
        return SocketResult::Failure(io.Error, io.SystemError, total);
    }
    return SocketResult::SuccessBytes(total);
}

inline SocketIoResult TcpStream::RecvSome(void* data, usize size) noexcept {
    return RecvSome(data, size, RecvTimeoutMs_);
}

inline SocketIoResult TcpStream::RecvSome(void* data, usize size, i32 timeoutMs) noexcept {
    if (!Socket_.IsOpen()) {
        return SocketIoResult::Failure(SocketError::NotConnected);
    }
    if (size > 0 && data == nullptr) {
        return SocketIoResult::Failure(SocketError::InvalidArgument);
    }
    if (size == 0) {
        return SocketIoResult::Success(0);
    }
    if (timeoutMs < 0) {
        timeoutMs = kTimeoutInfinite;
    }
    TemporaryNonBlocking nonBlockingGuard;
    const SocketResult prepared = nonBlockingGuard.Prepare(Socket_, timeoutMs);
    if (!prepared.Ok()) {
        return SocketIoResult::Failure(prepared.Error, prepared.SystemError);
    }
    u8* bytes = static_cast<u8*>(data);
    Deadline deadline(timeoutMs);
    for (;;) {
        if (timeoutMs >= 0) {
            i32 waitMs = 0;
            if (timeoutMs == 0) {
                waitMs = 0;
            } else {
                waitMs = deadline.RemainingMs();
                if (waitMs <= 0) {
                    return SocketIoResult::Failure(SocketError::Timeout);
                }
            }
            PollFd fd;
            fd.Handle = Socket_.Native();
            fd.Events = PollEvent::Readable;
            fd.Revents = PollEvent::None;
            i32 ready = 0;
            const SocketResult polled = Poll(&fd, 1, waitMs, &ready);
            if (!polled.Ok()) {
                return SocketIoResult::Failure(polled.Error, polled.SystemError);
            }
            if (ready == 0) {
                return SocketIoResult::Failure(
                    timeoutMs == 0 ? SocketError::WouldBlock : SocketError::Timeout);
            }
        }
        const SocketIoResult io = Socket_.Recv(bytes, size, 0);
        if (io.Ok()) {
            if (io.Bytes == 0) {
                return SocketIoResult::Failure(SocketError::Closed);
            }
            return SocketIoResult::Success(io.Bytes);
        }
        if (io.Error == SocketError::WouldBlock) {
            if (timeoutMs == 0) {
                return SocketIoResult::Failure(SocketError::WouldBlock,
                                         io.SystemError);
            }
            if (timeoutMs == kTimeoutInfinite) {
                PollFd fd;
                fd.Handle = Socket_.Native();
                fd.Events = PollEvent::Readable;
                fd.Revents = PollEvent::None;
                i32 ready = 0;
                const SocketResult polled = Poll(&fd, 1, kTimeoutInfinite, &ready);
                if (!polled.Ok()) {
                    return SocketIoResult::Failure(polled.Error, polled.SystemError);
                }
            }
            continue;
        }
        return io;
    }
}

inline SocketResult TcpStream::RecvExact(void* data, usize size) noexcept {
    return RecvExact(data, size, RecvTimeoutMs_);
}

inline SocketResult TcpStream::RecvExact(void* data, usize size,
                                  i32 timeoutMs) noexcept {
    if (!Socket_.IsOpen()) {
        return SocketResult::Failure(SocketError::NotConnected);
    }
    if (size > 0 && data == nullptr) {
        return SocketResult::Failure(SocketError::InvalidArgument);
    }
    if (size == 0) {
        return SocketResult::Success();
    }
    if (timeoutMs < 0) {
        timeoutMs = kTimeoutInfinite;
    }
    u8* bytes = static_cast<u8*>(data);
    usize total = 0;
    Deadline deadline(timeoutMs);
    while (total < size) {
        i32 waitMs = kTimeoutInfinite;
        if (timeoutMs == 0) {
            waitMs = 0;
        } else if (timeoutMs > 0) {
            waitMs = deadline.RemainingMs();
            if (waitMs <= 0) {
                return SocketResult::Failure(SocketError::Timeout, 0, total);
            }
        }
        const SocketIoResult io = RecvSome(bytes + total, size - total, waitMs);
        if (io.Ok()) {
            if (io.Bytes == 0) {
                return SocketResult::Failure(SocketError::Closed, 0, total);
            }
            total += io.Bytes;
            continue;
        }
        if (io.Error == SocketError::WouldBlock && timeoutMs == 0) {
            return SocketResult::Failure(SocketError::WouldBlock,
                                         io.SystemError, total);
        }
        return SocketResult::Failure(io.Error, io.SystemError, total);
    }
    return SocketResult::SuccessBytes(total);
}

// ---------------------------------------------------------------------------
// UdpSocket / UDP-сокет
// ---------------------------------------------------------------------------
inline SocketResult UdpSocket::Open(AddressFamily family) noexcept {
    if (Socket_.IsOpen()) {
        return SocketResult::Failure(SocketError::AlreadyConnected);
    }
    return Socket_.Open(family, SOCK_DGRAM, 0);
}

inline SocketResult UdpSocket::OpenIpv4() noexcept {
    return Open(AddressFamily::Ipv4);
}

inline SocketResult UdpSocket::OpenIpv6() noexcept {
    return Open(AddressFamily::Ipv6);
}

inline SocketResult UdpSocket::Bind(const Address& local,
                             bool reuseAddress) noexcept {
    if (!Socket_.IsOpen()) {
        return SocketResult::Failure(SocketError::NotConnected);
    }
    if (!local.Valid()) {
        return SocketResult::Failure(SocketError::InvalidArgument);
    }
    if (reuseAddress) {
        const SocketResult option = Socket_.SetReuseAddress(true);
        if (!option.Ok() && option.Error != SocketError::NotSupported) {
            return option;
        }
    }
    return Socket_.Bind(local);
}

inline SocketResult UdpSocket::Connect(const Address& remote) noexcept {
    return Socket_.Connect(remote);
}

inline SocketResult UdpSocket::SetReuseAddress(bool enabled) noexcept {
    return Socket_.SetReuseAddress(enabled);
}

inline SocketResult UdpSocket::SetBroadcast(bool enabled) noexcept {
    return Socket_.SetBroadcast(enabled);
}

inline SocketResult UdpSocket::SetNonBlocking(bool enabled) noexcept {
    return Socket_.SetNonBlocking(enabled);
}

inline SocketResult UdpSocket::LocalAddress(Address* out) const noexcept {
    return Socket_.GetLocalAddress(out);
}

inline SocketResult UdpSocket::PeerAddress(Address* out) const noexcept {
    return Socket_.GetPeerAddress(out);
}

inline SocketIoResult UdpSocket::SendTo(const void* data, usize size,
                           const Address& destination,
                           i32 timeoutMs) noexcept {
    if (!Socket_.IsOpen()) {
        return SocketIoResult::Failure(SocketError::NotConnected);
    }
    if ((size > 0 && data == nullptr) || !destination.Valid()) {
        return SocketIoResult::Failure(SocketError::InvalidArgument);
    }
    if (timeoutMs < 0) {
        timeoutMs = kTimeoutInfinite;
    }
    TemporaryNonBlocking nonBlockingGuard;
    const SocketResult prepared = nonBlockingGuard.Prepare(Socket_, timeoutMs);
    if (!prepared.Ok()) {
        return SocketIoResult::Failure(prepared.Error, prepared.SystemError);
    }
    Deadline deadline(timeoutMs);
    for (;;) {
        if (timeoutMs >= 0) {
            i32 waitMs = 0;
            if (timeoutMs == 0) {
                waitMs = 0;
            } else {
                waitMs = deadline.RemainingMs();
                if (waitMs <= 0) {
                    return SocketIoResult::Failure(SocketError::Timeout);
                }
            }
            PollFd fd;
            fd.Handle = Socket_.Native();
            fd.Events = PollEvent::Writable;
            fd.Revents = PollEvent::None;
            i32 ready = 0;
            const SocketResult polled = Poll(&fd, 1, waitMs, &ready);
            if (!polled.Ok()) {
                return SocketIoResult::Failure(polled.Error, polled.SystemError);
            }
            if (ready == 0) {
                return SocketIoResult::Failure(
                    timeoutMs == 0 ? SocketError::WouldBlock
                                   : SocketError::Timeout);
            }
        }
        const SocketIoResult io = Socket_.SendTo(data, size, destination, 0);
        if (io.Ok()) {
            return io;
        }
        if (io.Error == SocketError::WouldBlock) {
            if (timeoutMs == 0) {
                return io;
            }
            if (timeoutMs == kTimeoutInfinite) {
                PollFd fd;
                fd.Handle = Socket_.Native();
                fd.Events = PollEvent::Writable;
                fd.Revents = PollEvent::None;
                i32 ready = 0;
                const SocketResult polled = Poll(&fd, 1, kTimeoutInfinite, &ready);
                if (!polled.Ok()) {
                    return SocketIoResult::Failure(polled.Error, polled.SystemError);
                }
            }
            continue;
        }
        return io;
    }
}

inline SocketIoResult UdpSocket::Send(const void* data, usize size,
                         i32 timeoutMs) noexcept {
    if (!Socket_.IsOpen()) {
        return SocketIoResult::Failure(SocketError::NotConnected);
    }
    if (size > 0 && data == nullptr) {
        return SocketIoResult::Failure(SocketError::InvalidArgument);
    }
    if (timeoutMs < 0) {
        timeoutMs = kTimeoutInfinite;
    }
    TemporaryNonBlocking nonBlockingGuard;
    const SocketResult prepared = nonBlockingGuard.Prepare(Socket_, timeoutMs);
    if (!prepared.Ok()) {
        return SocketIoResult::Failure(prepared.Error, prepared.SystemError);
    }
    Deadline deadline(timeoutMs);
    for (;;) {
        if (timeoutMs >= 0) {
            i32 waitMs = 0;
            if (timeoutMs == 0) {
                waitMs = 0;
            } else {
                waitMs = deadline.RemainingMs();
                if (waitMs <= 0) {
                    return SocketIoResult::Failure(SocketError::Timeout);
                }
            }
            PollFd fd;
            fd.Handle = Socket_.Native();
            fd.Events = PollEvent::Writable;
            fd.Revents = PollEvent::None;
            i32 ready = 0;
            const SocketResult polled = Poll(&fd, 1, waitMs, &ready);
            if (!polled.Ok()) {
                return SocketIoResult::Failure(polled.Error, polled.SystemError);
            }
            if (ready == 0) {
                return SocketIoResult::Failure(
                    timeoutMs == 0 ? SocketError::WouldBlock
                                   : SocketError::Timeout);
            }
        }
        const SocketIoResult io = Socket_.Send(data, size, 0);
        if (io.Ok()) {
            return io;
        }
        if (io.Error == SocketError::WouldBlock) {
            if (timeoutMs == 0) {
                return io;
            }
            if (timeoutMs == kTimeoutInfinite) {
                PollFd fd;
                fd.Handle = Socket_.Native();
                fd.Events = PollEvent::Writable;
                fd.Revents = PollEvent::None;
                i32 ready = 0;
                const SocketResult polled = Poll(&fd, 1, kTimeoutInfinite, &ready);
                if (!polled.Ok()) {
                    return SocketIoResult::Failure(polled.Error, polled.SystemError);
                }
            }
            continue;
        }
        return io;
    }
}

inline SocketIoResult UdpSocket::RecvFrom(void* data, usize size, Address* sender,
                             i32 timeoutMs) noexcept {
    if (!Socket_.IsOpen()) {
        return SocketIoResult::Failure(SocketError::NotConnected);
    }
    if (size > 0 && data == nullptr) {
        return SocketIoResult::Failure(SocketError::InvalidArgument);
    }
    if (timeoutMs < 0) {
        timeoutMs = kTimeoutInfinite;
    }
    TemporaryNonBlocking nonBlockingGuard;
    const SocketResult prepared = nonBlockingGuard.Prepare(Socket_, timeoutMs);
    if (!prepared.Ok()) {
        return SocketIoResult::Failure(prepared.Error, prepared.SystemError);
    }
    Deadline deadline(timeoutMs);
    for (;;) {
        if (timeoutMs >= 0) {
            i32 waitMs = 0;
            if (timeoutMs == 0) {
                waitMs = 0;
            } else {
                waitMs = deadline.RemainingMs();
                if (waitMs <= 0) {
                    return SocketIoResult::Failure(SocketError::Timeout);
                }
            }
            PollFd fd;
            fd.Handle = Socket_.Native();
            fd.Events = PollEvent::Readable;
            fd.Revents = PollEvent::None;
            i32 ready = 0;
            const SocketResult polled = Poll(&fd, 1, waitMs, &ready);
            if (!polled.Ok()) {
                return SocketIoResult::Failure(polled.Error, polled.SystemError);
            }
            if (ready == 0) {
                return SocketIoResult::Failure(
                    timeoutMs == 0 ? SocketError::WouldBlock
                                   : SocketError::Timeout);
            }
        }
        const SocketIoResult io = Socket_.RecvFrom(data, size, sender, 0);
        if (io.Ok()) {
            return io;
        }
        if (io.Error == SocketError::WouldBlock) {
            if (timeoutMs == 0) {
                return io;
            }
            if (timeoutMs == kTimeoutInfinite) {
                PollFd fd;
                fd.Handle = Socket_.Native();
                fd.Events = PollEvent::Readable;
                fd.Revents = PollEvent::None;
                i32 ready = 0;
                const SocketResult polled = Poll(&fd, 1, kTimeoutInfinite, &ready);
                if (!polled.Ok()) {
                    return SocketIoResult::Failure(polled.Error, polled.SystemError);
                }
            }
            continue;
        }
        return io;
    }
}

inline SocketIoResult UdpSocket::Recv(void* data, usize size, i32 timeoutMs) noexcept {
    return RecvFrom(data, size, nullptr, timeoutMs);
}

inline SocketResult UdpSocket::Close() noexcept {
    return Socket_.Close();
}

inline SocketResult SetReusePort(Socket& socket, bool enabled) noexcept {
    if (!socket.IsOpen()) {
        return SocketResult::Failure(SocketError::NotConnected);
    }
#if !defined(_WIN32) && defined(SO_REUSEPORT)
    const int value = enabled ? 1 : 0;
    if (::setsockopt(socket.Native(), SOL_SOCKET, SO_REUSEPORT, &value,
                     static_cast<socklen_t>(sizeof(value))) != 0) {
        const i32 error = ftl::sys::Errno();
        return SocketResult::Failure(MapPlatformError(error), error);
    }
    return SocketResult::Success();
#else
    (void)enabled;
    return SocketResult::Failure(SocketError::NotSupported);
#endif
}

} // namespace ftl::net
