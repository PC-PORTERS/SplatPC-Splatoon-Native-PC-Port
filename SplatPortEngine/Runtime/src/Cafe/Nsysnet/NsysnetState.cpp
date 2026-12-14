#include "Cafe/Nsysnet/NsysnetDetail.hpp"
#include "Core/MemoryAccess.hpp"
#include "Online/OnlineManager.hpp"

#include <algorithm>
#include <cstring>

namespace SplatPortEngine::Runtime::Cafe {

namespace NsysnetDetail {

static thread_local uint32_t GuestSocketError = 0;

uint32_t GetGuestSocketError() {
    return GuestSocketError;
}

void SetGuestSocketError(uint32_t Err) {
    GuestSocketError = Err;
}

bool GuestBuffer(const CPUState* Cpu, uint32_t Addr, uint32_t Size) {
    return Cpu && Cpu->mem && (!Size || Addr) && uint64_t(Addr) + Size <= Cpu->guest_memory_size &&
           MemoryAccessible(Cpu->mem, Addr, Size);
}

bool GuestString(const CPUState* Cpu, uint32_t Addr, char* Out, size_t Cap) {
    if (!Addr || !Cap) return false;
    for (size_t I = 0; I + 1 < Cap; ++I) {
        if (!GuestBuffer(Cpu, Addr + static_cast<uint32_t>(I), 1u)) return false;
        const char C = static_cast<char>(Cpu->mem[Addr + static_cast<uint32_t>(I)]);
        Out[I] = C;
        if (!C) return true;
    }
    Out[Cap - 1] = '\0';
    return true;
}

void NetFailGuest(CPUState* Cpu, uint32_t GuestErr) {
    GuestSocketError = GuestErr;
    Ret(Cpu) = ~0u;
}

void NetResultGuest(CPUState* Cpu, int Rc, uint32_t GuestErr) {
    GuestSocketError = GuestErr;
    Ret(Cpu) = static_cast<uint32_t>(Rc);
}

void GuestToHostSockaddr(const uint8_t* Mem, uint32_t Ptr, sockaddr_in* Out) {
    std::memset(Out, 0, sizeof(*Out));
    if (!Ptr) return;
    Out->sin_family = static_cast<sa_family_t>((uint16_t(Mem[Ptr]) << 8) | Mem[Ptr + 1]);
    std::memcpy(&Out->sin_port, Mem + Ptr + 2, 2);
    std::memcpy(&Out->sin_addr.s_addr, Mem + Ptr + 4, 4);
}

void HostToGuestSockaddr(uint8_t* Mem, uint32_t Ptr, const sockaddr_in* In, uint32_t Capacity) {
    uint8_t Bytes[16]{};
    Bytes[1] = static_cast<uint8_t>(In->sin_family);
    std::memcpy(Bytes + 2, &In->sin_port, 2);
    std::memcpy(Bytes + 4, &In->sin_addr.s_addr, 4);
    if (Ptr) std::memcpy(Mem + Ptr, Bytes, std::min(Capacity, 16u));
}

void EndpointToGuestSockaddr(uint8_t* Mem, uint32_t Ptr, const Online::Backends::SocketEndpoint& Ep,
                             uint32_t Capacity) {
    sockaddr_in Sa{};
    Sa.sin_family = AF_INET;
    Sa.sin_port = htons(Ep.PortHost);
    Sa.sin_addr.s_addr = htonl(Ep.AddressHost);
    HostToGuestSockaddr(Mem, Ptr, &Sa, Capacity);
}

} // namespace NsysnetDetail

void AllowNetPeer(uint32_t Address) {
    Online::OnlineManager::ActiveBackend().AllowPeer(Address);
}

} // namespace SplatPortEngine::Runtime::Cafe
