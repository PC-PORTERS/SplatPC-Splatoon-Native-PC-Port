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
#include <ws2tcpip.h>
#include <mstcpip.h>
#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif
#ifndef SIO_UDP_NETRESET
#define SIO_UDP_NETRESET _WSAIOW(IOC_VENDOR, 15)
#endif
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cerrno>
#endif

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net {

#if defined(_WIN32)
using HostSocket = SOCKET;
inline constexpr HostSocket InvalidHostSocket = INVALID_SOCKET;

inline int CloseHostSocket(HostSocket Socket) {
    return closesocket(Socket);
}

inline int LastHostError() {
    return WSAGetLastError();
}

inline void SetHostError(int Code) {
    WSASetLastError(Code);
}

inline bool SetNonBlocking(HostSocket Socket) {
    u_long Mode = 1;
    return ioctlsocket(Socket, FIONBIO, &Mode) == 0;
}
#else
using HostSocket = int;
inline constexpr HostSocket InvalidHostSocket = -1;

inline int CloseHostSocket(HostSocket Socket) {
    return close(Socket);
}

inline int LastHostError() {
    return errno;
}

inline void SetHostError(int Code) {
    errno = Code;
}

inline bool SetNonBlocking(HostSocket Socket) {
    return fcntl(Socket, F_SETFL, fcntl(Socket, F_GETFL, 0) | O_NONBLOCK) == 0;
}
#endif

// Starts Winsock once; no-op elsewhere. The game also initialises it, but the backend can run before that.
void EnsureSocketLibrary();

// Local IPv4 address (host order) the OS would use to reach Server; 0 when it cannot be determined.
// A connected UDP socket sends nothing: it only asks the routing table.
uint32_t DetectLocalAddress(uint32_t Server, uint16_t Port);

// Windows fails the next recvfrom of a UDP socket after an ICMP error (e.g. TTL exceeded on NAT probes).
void IgnoreUdpIcmpErrors(HostSocket Socket);

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net
