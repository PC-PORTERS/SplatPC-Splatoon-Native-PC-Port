#include "Cafe/Nsysnet/NsysnetDetail.hpp"
#include "Core/MemoryAccess.hpp"
#include "Online/OnlineIdentity.hpp"

#include <algorithm>
#include <cstring>
#include <vector>

namespace SplatPortEngine::Runtime::Cafe {

namespace NsysnetDetail {

static thread_local uint32_t GuestSocketError = 0;

FdTable<HostSocket, InvalidHostSocket>& GetFdTable() {
    static FdTable<HostSocket, InvalidHostSocket> Table;
    return Table;
}

std::mutex& SocketIoMutex() {
    static std::mutex Mtx;
    return Mtx;
}

std::array<SocketMode, 32>& SocketModes() {
    static std::array<SocketMode, 32> Modes{};
    return Modes;
}

uint32_t GetGuestSocketError() {
    return GuestSocketError;
}
void SetGuestSocketError(uint32_t Err) {
    GuestSocketError = Err;
}

const Policy& GetNetPolicy() {
    static const Policy Instance = [] {
        const auto Cfg = Online::GetOnlineConfig();
        uint32_t Server = 0;
        const bool IsOnline = Cfg.Online && Policy::ParseIpv4(Cfg.Host, Server) && !Policy::IsLoopback(Server);
        const std::string DnsOverride = Online::ResolveDnsOverride(Cfg);

        std::vector<uint32_t> Announced;
        if (IsOnline) {
            Announced.push_back(Server);
            Policy Overrides(DnsOverride.c_str());
            for (uint32_t Address : Overrides.Addresses()) {
                if (!Policy::IsLoopback(Address)) Announced.push_back(Address);
            }
            if (const char* List = GetNetEnv("SPLATPORT_PEERS", "RBREW_PEERS")) {
                const std::string Text(List);
                for (size_t Start = 0; Start <= Text.size();) {
                    const size_t End = Text.find(',', Start);
                    const std::string Item =
                        Text.substr(Start, End == std::string::npos ? std::string::npos : End - Start);
                    uint32_t Address = 0;
                    if (Policy::ParseIpv4(Item, Address)) Announced.push_back(Address);
                    if (End == std::string::npos) break;
                    Start = End + 1;
                }
            }
        }

        return Policy(DnsOverride.c_str(), IsOnline, SteadySeconds, Announced);
    }();
    return Instance;
}

HostSocket GetHostSocket(uint32_t GuestFd) {
    const HostSocket S = GetFdTable().Get(static_cast<int>(GuestFd));
    if (S == InvalidHostSocket) SetHostSocketError(ErrBadFd);
    return S;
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

void NetFail(CPUState* Cpu, int Err) {
    SetHostSocketError(Err);
    GuestSocketError = SocketError(Err);
    Ret(Cpu) = ~0u;
}

void NetResult(CPUState* Cpu, int Rc) {
    const int Err = Rc < 0 ? LastHostSocketError() : 0;
    GuestSocketError = SocketError(Err);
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

} // namespace NsysnetDetail

void AllowNetPeer(uint32_t Address) {
    NsysnetDetail::GetNetPolicy().AddPeer(Address);
}

} // namespace SplatPortEngine::Runtime::Cafe
