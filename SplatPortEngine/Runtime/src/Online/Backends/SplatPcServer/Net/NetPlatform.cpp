#include "Online/Backends/SplatPcServer/Net/NetPlatform.hpp"
#include "Utils.hpp"

#include <mutex>
#include <utility>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net {

void EnsureSocketLibrary() {
#if defined(_WIN32)
    static std::once_flag Started;
    std::call_once(Started, [] {
        WSADATA Data;
        if (WSAStartup(MAKEWORD(2, 2), &Data) != 0)
            Utils::TraceLog(Utils::LogLevel::Error, "online", "WSAStartup failed (error %d)", WSAGetLastError());
    });
#endif
}

uint32_t DetectLocalAddress(uint32_t Server, uint16_t Port) {
    EnsureSocketLibrary();

    const HostSocket Handle = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (Handle == InvalidHostSocket) return 0u;

    sockaddr_in Remote{};
    Remote.sin_family = AF_INET;
    Remote.sin_port = htons(Port);
    Remote.sin_addr.s_addr = htonl(Server);

    uint32_t Found = 0u;
    sockaddr_in Local{};
#if defined(_WIN32)
    int Size = sizeof(Local);
#else
    socklen_t Size = sizeof(Local);
#endif
    if (::connect(Handle, reinterpret_cast<sockaddr*>(&Remote), sizeof(Remote)) == 0 &&
        ::getsockname(Handle, reinterpret_cast<sockaddr*>(&Local), &Size) == 0 && Local.sin_addr.s_addr != 0) {
        Found = ntohl(Local.sin_addr.s_addr);
    }

    CloseHostSocket(Handle);
    return Found;
}

void IgnoreUdpIcmpErrors(HostSocket Socket) {
#if defined(_WIN32)
    static constexpr std::pair<DWORD, const char*> Controls[] = {
        {SIO_UDP_CONNRESET, "SIO_UDP_CONNRESET"},
        {SIO_UDP_NETRESET, "SIO_UDP_NETRESET"},
    };

    for (const auto& [Control, Name] : Controls) {
        BOOL Off = FALSE;
        DWORD Bytes = 0;
        if (WSAIoctl(Socket, Control, &Off, sizeof(Off), nullptr, 0, &Bytes, nullptr, nullptr) != 0) {
            Utils::TraceLog(Utils::LogLevel::Warning, "online",
                            "%s could not be turned off (error %d): ICMP errors may break P2P", Name,
                            WSAGetLastError());
        }
    }
#else
    (void)Socket;
#endif
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net
