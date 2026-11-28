#include "Addresses/StubsAddrs.hpp"
#include "Cafe/Nsysnet/NsysnetDetail.hpp"
#include "Core/MemoryAccess.hpp"
#include "GameRevision.hpp"
#include "Online/OnlineIdentity.hpp"

#include <cstdio>
#include <cstring>
#include <string>

namespace SplatPortEngine::Runtime::Cafe::NsysnetDetail {

static constexpr uint32_t AcResultNotConnected = 0xA0D1F400u;

static bool AcOnline() {
    return Online::GetOnlineConfig().Online;
}

static void AcInitialize(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}

static void AcConnect(CPUState* Cpu) {
    static const bool ForceOk = [] {
        const char* Value = GetNetEnv("SPLATPORT_AC_CONNECT", "RBREW_AC_CONNECT");
        return Value && std::strcmp(Value, "ok") == 0;
    }();
    Ret(Cpu) = (ForceOk || AcOnline()) ? 0u : AcResultNotConnected;
}

static void AcClose(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}

static void AcGetLastErrorCode(CPUState* Cpu) {
    if (Arg(Cpu, 0)) Write32(Cpu->mem, Arg(Cpu, 0), 0u);
    Ret(Cpu) = 0u;
}

static uint32_t AssignedAddress() {
    static const uint32_t Address = [] {
        if (!GetNetPolicy().IsOnline()) return LoopbackAddr;
        const auto Cfg = Online::GetOnlineConfig();
        uint32_t Server = 0;
        if (!Policy::ParseIpv4(Cfg.Host, Server)) return LoopbackAddr;

#if defined(_WIN32)
        WSADATA Wd;
        WSAStartup(MAKEWORD(2, 2), &Wd);
#endif
        uint32_t Found = LoopbackAddr;
        const HostSocket S = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (S != InvalidHostSocket) {
            sockaddr_in To{};
            To.sin_family = AF_INET;
            To.sin_port = htons(Cfg.Port);
            To.sin_addr.s_addr = htonl(Server);
            sockaddr_in Local{};
            socklen_t Size = sizeof(Local);
            if (::connect(S, reinterpret_cast<sockaddr*>(&To), sizeof(To)) == 0 &&
                ::getsockname(S, reinterpret_cast<sockaddr*>(&Local), &Size) == 0 && Local.sin_addr.s_addr != 0) {
                Found = ntohl(Local.sin_addr.s_addr);
            }
            CloseHostSocket(S);
        }
        return Found;
    }();
    return Address;
}

static void AcGetAssignedAddress(CPUState* Cpu) {
    if (Arg(Cpu, 0)) Write32(Cpu->mem, Arg(Cpu, 0), AcOnline() ? AssignedAddress() : 0u);
    Ret(Cpu) = 0u;
}

static void AcGetAssignedSubnet(CPUState* Cpu) {
    if (Arg(Cpu, 0)) {
        const uint32_t Subnet = !AcOnline() ? 0u : (Policy::IsLoopback(AssignedAddress()) ? 0xFF000000u : 0xFFFFFF00u);
        Write32(Cpu->mem, Arg(Cpu, 0), Subnet);
    }
    Ret(Cpu) = 0u;
}

static void LogOnlineInputs(CPUState* Cpu) {
#if SPLATPORT_GAME_REVISION == 288
    if (!NetTraceFile()) return;

    auto InRange = [&](uint64_t Ptr, uint32_t Size) {
        return Ptr && Ptr + Size <= Cpu->guest_memory_size &&
               MemoryAccessible(Cpu->mem, static_cast<uint32_t>(Ptr), Size);
    };
    auto ReadObj = [&](uint32_t Global) { return InRange(Global, 4u) ? Read32(Cpu->mem, Global) : 0u; };
    auto ReadByteField = [&](uint32_t Base, uint32_t Off) {
        return (Base && InRange(uint64_t(Base) + Off, 1u)) ? static_cast<int>(Cpu->mem[Base + Off]) : -1;
    };
    auto ReadWordField = [&](uint32_t Base, uint32_t Off) {
        return (Base && InRange(uint64_t(Base) + Off, 4u)) ? static_cast<int32_t>(Read32(Cpu->mem, Base + Off)) : -1;
    };

    // Splatoon v288 singleton global pointers used strictly for online-state diagnostics.
    constexpr uint32_t AddrNetTimeSingleton = 0x101DD324u;
    constexpr uint32_t AddrVsMatchSingleton = 0x101E0AA8u;
    constexpr uint32_t AddrGameConfigSingleton = 0x101E567Cu;
    constexpr uint32_t AddrSaveMgrSingleton = 0x101E675Cu;
    constexpr uint32_t AddrFesMgrSingleton = 0x101E0A60u;

    const uint32_t NetTime = ReadObj(AddrNetTimeSingleton);
    const uint32_t Vs = ReadObj(AddrVsMatchSingleton);
    const int32_t OtherRaw = ReadWordField(ReadObj(AddrGameConfigSingleton), 0x268u);
    const uint32_t Other = OtherRaw < 0 ? 0u : static_cast<uint32_t>(OtherRaw);
    const int32_t SaveBlock = ReadWordField(ReadObj(AddrSaveMgrSingleton), 0xCu);
    const int FestState = SaveBlock > 0 ? ReadWordField(static_cast<uint32_t>(SaveBlock), 0x10u + 0x1Cu) : -1;
    const uint32_t Fest = ReadObj(AddrFesMgrSingleton);
    const int FestBits = (Fest && InRange(uint64_t(Fest) + 0x1Cu, 2u)) ? int(Read16(Cpu->mem, Fest + 0x1Cu)) : -1;

    char Text[220];
    std::snprintf(
        Text, sizeof(Text),
        "nettime=%d vs_parsed=%d vs_done=%d phase=%d turf_maps=%d other19=%d save_fest=%d fest_on=%d fest_bits=0x%X",
        ReadByteField(NetTime, 0x15Du), ReadByteField(Vs, 0x18u), ReadByteField(Vs, 0x19u), ReadWordField(Vs, 0x2C40u),
        ReadWordField(Vs, 0x2C48u), ReadByteField(Other, 0x19u), FestState, ReadByteField(Fest, 0x1Eu),
        unsigned(FestBits));

    static std::string Last;
    std::lock_guard Guard(NetTraceMutex());
    if (Last == Text) return;
    Last = Text;
    std::fprintf(NetTraceFile(), "%9.3f %-24s %s\n", NetTraceTime(), "online inputs", Text);
    std::fflush(NetTraceFile());
#else
    (void)Cpu;
#endif
}

static void AcIsApplicationConnected(CPUState* Cpu) {
    const uint32_t OutPtr = Arg(Cpu, 0);
    if (OutPtr && MemoryAccessible(Cpu->mem, OutPtr, 1u)) Cpu->mem[OutPtr] = AcOnline() ? 1u : 0u;
    LogOnlineInputs(Cpu);
    Ret(Cpu) = 0u;
}

void RegisterAc(CPUState* Cpu) {
#ifdef ADDR_Initialize__Q2_2nn2acFv
    SPLAT_NET_REG(Cpu, ADDR_Initialize__Q2_2nn2acFv, "nn_ac::Initialize", AcInitialize);
#endif
#ifdef ADDR_Connect__Q2_2nn2acFv
    SPLAT_NET_REG(Cpu, ADDR_Connect__Q2_2nn2acFv, "nn_ac::Connect", AcConnect);
#endif
#ifdef ADDR_Close__Q2_2nn2acFv
    SPLAT_NET_REG(Cpu, ADDR_Close__Q2_2nn2acFv, "nn_ac::Close", AcClose);
#endif
#ifdef ADDR_GetLastErrorCode__Q2_2nn2acFPUi
    SPLAT_NET_REG(Cpu, ADDR_GetLastErrorCode__Q2_2nn2acFPUi, "nn_ac::GetLastErrorCode", AcGetLastErrorCode);
#endif
#ifdef ADDR_GetAssignedAddress__Q2_2nn2acFPUl
    SPLAT_NET_REG(Cpu, ADDR_GetAssignedAddress__Q2_2nn2acFPUl, "nn_ac::GetAssignedAddress", AcGetAssignedAddress);
#endif
#ifdef ADDR_GetAssignedSubnet__Q2_2nn2acFPUl
    SPLAT_NET_REG(Cpu, ADDR_GetAssignedSubnet__Q2_2nn2acFPUl, "nn_ac::GetAssignedSubnet", AcGetAssignedSubnet);
#endif
#ifdef ADDR_IsApplicationConnected__Q2_2nn2acFPb
    SPLAT_NET_REG(Cpu, ADDR_IsApplicationConnected__Q2_2nn2acFPb, "nn_ac::IsApplicationConnected",
                  AcIsApplicationConnected);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::NsysnetDetail
