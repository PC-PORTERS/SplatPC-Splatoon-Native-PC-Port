#pragma once

#include <cstdint>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#else
#include <cerrno>
#include <sys/socket.h>
#endif

namespace SplatPortEngine::Runtime::Cafe::NsysnetDetail {

// nsysnet numbering confirmed by devkitPro/wut, wut_socket_common.c.
inline uint32_t SocketError(int Value) {
    if (!Value) return 0u;
#if defined(_WIN32)
#define SPLAT_MAP_SOCK_ERR(Posix, Win, Guest)                                                                          \
    if (Value == (Win)) return (Guest)
#else
#define SPLAT_MAP_SOCK_ERR(Posix, Win, Guest)                                                                          \
    if (Value == (Posix)) return (Guest)
#endif
    SPLAT_MAP_SOCK_ERR(ENOBUFS, WSAENOBUFS, 1u);
    SPLAT_MAP_SOCK_ERR(ETIMEDOUT, WSAETIMEDOUT, 2u);
    SPLAT_MAP_SOCK_ERR(EISCONN, WSAEISCONN, 3u);
    SPLAT_MAP_SOCK_ERR(EOPNOTSUPP, WSAEOPNOTSUPP, 4u);
    SPLAT_MAP_SOCK_ERR(ECONNABORTED, WSAECONNABORTED, 5u);
    SPLAT_MAP_SOCK_ERR(EWOULDBLOCK, WSAEWOULDBLOCK, 6u);
    SPLAT_MAP_SOCK_ERR(ECONNREFUSED, WSAECONNREFUSED, 7u);
    SPLAT_MAP_SOCK_ERR(ECONNRESET, WSAECONNRESET, 8u);
    SPLAT_MAP_SOCK_ERR(ENOTCONN, WSAENOTCONN, 9u);
    SPLAT_MAP_SOCK_ERR(EALREADY, WSAEALREADY, 10u);
    SPLAT_MAP_SOCK_ERR(EINVAL, WSAEINVAL, 11u);
    SPLAT_MAP_SOCK_ERR(EMSGSIZE, WSAEMSGSIZE, 12u);
    SPLAT_MAP_SOCK_ERR(EDESTADDRREQ, WSAEDESTADDRREQ, 14u);
    SPLAT_MAP_SOCK_ERR(ESHUTDOWN, WSAESHUTDOWN, 15u);
    SPLAT_MAP_SOCK_ERR(ENOPROTOOPT, WSAENOPROTOOPT, 16u);
    SPLAT_MAP_SOCK_ERR(EADDRNOTAVAIL, WSAEADDRNOTAVAIL, 19u);
    SPLAT_MAP_SOCK_ERR(EADDRINUSE, WSAEADDRINUSE, 20u);
    SPLAT_MAP_SOCK_ERR(EAFNOSUPPORT, WSAEAFNOSUPPORT, 21u);
    SPLAT_MAP_SOCK_ERR(EINPROGRESS, WSAEINPROGRESS, 22u);
    SPLAT_MAP_SOCK_ERR(ENOTSOCK, WSAENOTSOCK, 24u);
    SPLAT_MAP_SOCK_ERR(EFAULT, WSAEFAULT, 29u);
    SPLAT_MAP_SOCK_ERR(ENETUNREACH, WSAENETUNREACH, 30u);
    SPLAT_MAP_SOCK_ERR(EPROTONOSUPPORT, WSAEPROTONOSUPPORT, 31u);
    SPLAT_MAP_SOCK_ERR(EPROTOTYPE, WSAEPROTOTYPE, 32u);
    SPLAT_MAP_SOCK_ERR(EMFILE, WSAEMFILE, 51u);
#if !defined(_WIN32)
    if (Value == EAGAIN) return 6u;
    if (Value == EPIPE) return 13u;
    if (Value == ENOMEM) return 18u;
    if (Value == EBADF) return 49u;
#endif
#undef SPLAT_MAP_SOCK_ERR
    return 41u; // Generic nsysnet error; never leak a host errno value.
}

inline constexpr uint32_t GuestMsgDontWait = 0x20u;

inline bool MessageFlags(uint32_t Guest, int& Host) {
    if (Guest & ~uint32_t(1u | 2u | 4u | GuestMsgDontWait)) return false;
    Host = 0;
    if (Guest & 1u) Host |= MSG_OOB;
    if (Guest & 2u) Host |= MSG_PEEK;
    if (Guest & 4u) Host |= MSG_DONTROUTE;
#if !defined(_WIN32) && defined(MSG_NOSIGNAL)
    Host |= MSG_NOSIGNAL;
#endif
    return true;
}

} // namespace SplatPortEngine::Runtime::Cafe::NsysnetDetail
