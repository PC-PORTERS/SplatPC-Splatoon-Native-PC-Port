#include "Online/Backends/SplatPcServer/SplatPcServerBackend.hpp"

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer {

namespace BackendNetDetail {

int NoSockets(uint32_t& OutGuestErr) {
    OutGuestErr = SocketErr::Blocked;
    return -1;
}

} // namespace BackendNetDetail

int SplatPcServerBackend::Socket(int Domain, int Type, int Protocol, uint32_t& OutGuestErr) {
    return Sockets ? Sockets->Socket(Domain, Type, Protocol, OutGuestErr) : BackendNetDetail::NoSockets(OutGuestErr);
}

int SplatPcServerBackend::Close(uint32_t Fd, uint32_t& OutGuestErr) {
    return Sockets ? Sockets->Close(Fd, OutGuestErr) : BackendNetDetail::NoSockets(OutGuestErr);
}

int SplatPcServerBackend::Bind(uint32_t Fd, const SocketEndpoint& Local, uint32_t& OutGuestErr) {
    return Sockets ? Sockets->Bind(Fd, Local, OutGuestErr) : BackendNetDetail::NoSockets(OutGuestErr);
}

int SplatPcServerBackend::Connect(uint32_t Fd, const SocketEndpoint& Remote, uint32_t& OutGuestErr) {
    return Sockets ? Sockets->Connect(Fd, Remote, OutGuestErr) : BackendNetDetail::NoSockets(OutGuestErr);
}

int SplatPcServerBackend::ShutdownSocket(uint32_t Fd, int How, uint32_t& OutGuestErr) {
    return Sockets ? Sockets->ShutdownSocket(Fd, How, OutGuestErr) : BackendNetDetail::NoSockets(OutGuestErr);
}

int SplatPcServerBackend::GetSockName(uint32_t Fd, SocketEndpoint& OutLocal, uint32_t& OutGuestErr) {
    return Sockets ? Sockets->GetSockName(Fd, OutLocal, OutGuestErr) : BackendNetDetail::NoSockets(OutGuestErr);
}

int SplatPcServerBackend::SetSockOpt(uint32_t Fd, int GuestLevel, uint32_t GuestOpt, uint32_t Word0, uint32_t Word1,
                                     uint32_t ValLen, uint32_t& OutGuestErr) {
    return Sockets ? Sockets->SetSockOpt(Fd, GuestLevel, GuestOpt, Word0, Word1, ValLen, OutGuestErr)
                   : BackendNetDetail::NoSockets(OutGuestErr);
}

int SplatPcServerBackend::Select(int Nfds, uint32_t& ReadBits, uint32_t& WriteBits, uint32_t& ExceptBits,
                                 int64_t TimeoutUs, uint32_t& OutGuestErr) {
    return Sockets ? Sockets->Select(Nfds, ReadBits, WriteBits, ExceptBits, TimeoutUs, OutGuestErr)
                   : BackendNetDetail::NoSockets(OutGuestErr);
}

int SplatPcServerBackend::Send(uint32_t Fd, const uint8_t* Data, size_t Length, uint32_t Flags, uint32_t& OutGuestErr) {
    return Sockets ? Sockets->Send(Fd, Data, Length, Flags, OutGuestErr) : BackendNetDetail::NoSockets(OutGuestErr);
}

int SplatPcServerBackend::Recv(uint32_t Fd, uint8_t* Data, size_t Capacity, uint32_t Flags, uint32_t& OutGuestErr) {
    return Sockets ? Sockets->Recv(Fd, Data, Capacity, Flags, OutGuestErr) : BackendNetDetail::NoSockets(OutGuestErr);
}

int SplatPcServerBackend::SendTo(uint32_t Fd, const uint8_t* Data, size_t Length, uint32_t Flags,
                                 const SocketEndpoint& Dest, uint32_t& OutGuestErr) {
    return Sockets ? Sockets->SendTo(Fd, Data, Length, Flags, Dest, OutGuestErr)
                   : BackendNetDetail::NoSockets(OutGuestErr);
}

int SplatPcServerBackend::RecvFrom(uint32_t Fd, uint8_t* Data, size_t Capacity, uint32_t Flags, SocketEndpoint* OutSrc,
                                   uint32_t& OutGuestErr) {
    return Sockets ? Sockets->RecvFrom(Fd, Data, Capacity, Flags, OutSrc, OutGuestErr)
                   : BackendNetDetail::NoSockets(OutGuestErr);
}

bool SplatPcServerBackend::AllowPeer(uint32_t) {
    // Full router is mandatory: direct P2P peer addresses are never allowed.
    return false;
}

std::optional<uint32_t> SplatPcServerBackend::ResolveHost(const std::string& Name) const {
    if (!Sockets) return std::nullopt;
    return Sockets->Policy().Resolve(Name);
}

uint32_t SplatPcServerBackend::AssignedAddress() const {
    if (!IsOnline() || !LocalIdentity.Pid) return 0u;
    return Net::VirtualEndpointForPid(LocalIdentity.Pid).AddressHost;
}

uint32_t SplatPcServerBackend::AssignedSubnet() const {
    return IsOnline() ? 0xFF000000u : 0u;
}

uint16_t SplatPcServerBackend::VirtualLocalPort() const {
    if (!IsOnline() || !LocalIdentity.Pid) return 0u;
    return Net::VirtualEndpointForPid(LocalIdentity.Pid).PortHost;
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer
