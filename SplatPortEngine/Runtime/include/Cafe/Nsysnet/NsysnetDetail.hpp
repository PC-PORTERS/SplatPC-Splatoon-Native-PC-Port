#pragma once

#include "Cafe/Nsysnet.hpp"
#include "Cafe/Nsysnet/SocketAbi.hpp"
#include "Core/OsCommon.hpp"
#include "Core/RuntimeApi.hpp"
#include "Online/Backends/OnlineBackend.hpp"

#if defined(_WIN32)
#include <ws2tcpip.h>
using sa_family_t = unsigned short;
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#endif

#include <cstdint>
#include <cstdio>
#include <mutex>

namespace SplatPortEngine::Runtime::Cafe::NsysnetDetail {

// Scratch area below game code (RPX text starts at 0x02000000).
inline constexpr uint32_t NetScratchBase = 0x00100000u;

inline constexpr uint32_t HeBase = NetScratchBase + 0x000u;
inline constexpr uint32_t HeAliasesArr = NetScratchBase + 0x020u;
inline constexpr uint32_t HeAddrListArr = NetScratchBase + 0x028u;
inline constexpr uint32_t HeAddr = NetScratchBase + 0x030u;
inline constexpr uint32_t HeNameStr = NetScratchBase + 0x040u;

inline constexpr uint32_t AiBase = NetScratchBase + 0x100u;
inline constexpr uint32_t AiEntryStride = 48u;
inline constexpr uint32_t AiMaxEntries = 4u;
inline constexpr uint32_t AiCanonStr = NetScratchBase + 0x200u;

inline constexpr uint32_t InetNtoaBase = NetScratchBase + 0x280u;
inline constexpr uint32_t InetNtoaSlot = 20u;

uint32_t GetGuestSocketError();
void SetGuestSocketError(uint32_t Err);

bool GuestBuffer(const CPUState* Cpu, uint32_t Addr, uint32_t Size);
bool GuestString(const CPUState* Cpu, uint32_t Addr, char* Out, size_t Cap);
void NetFailGuest(CPUState* Cpu, uint32_t GuestErr);
void NetResultGuest(CPUState* Cpu, int Rc, uint32_t GuestErr);
void GuestToHostSockaddr(const uint8_t* Mem, uint32_t Ptr, sockaddr_in* Out);
void HostToGuestSockaddr(uint8_t* Mem, uint32_t Ptr, const sockaddr_in* In, uint32_t Capacity = 16u);
void EndpointToGuestSockaddr(uint8_t* Mem, uint32_t Ptr, const Online::Backends::SocketEndpoint& Ep,
                             uint32_t Capacity = 16u);

FILE* NetTraceFile();
std::mutex& NetTraceMutex();
double NetTraceTime();
void NetPacketLog(const char* Dir, uint32_t Fd, uint32_t AddrHost, uint16_t PortHost, const uint8_t* Data, int Len);
void NetTraceCall(const char* Name, CPUState* Cpu, uint32_t A0, uint32_t A1, uint32_t A2);
void InstallErrProbe();
void InstallIdleKick();
void InstallSocketVirtualPortHook(CPUState* Cpu);

#define SPLAT_NET_REG(CpuPtr, Addr, Label, Fn)                                                                         \
    OsRegister((CpuPtr), (Addr), [](CPUState* InnerCpu) {                                                              \
        const uint32_t A0 = Arg(InnerCpu, 0);                                                                          \
        const uint32_t A1 = Arg(InnerCpu, 1);                                                                          \
        const uint32_t A2 = Arg(InnerCpu, 2);                                                                          \
        (Fn)(InnerCpu);                                                                                                \
        NetTraceCall((Label), InnerCpu, A0, A1, A2);                                                                   \
    })

void RegisterSockets(CPUState* Cpu);
void RegisterIo(CPUState* Cpu);
void RegisterSelect(CPUState* Cpu);
void RegisterDns(CPUState* Cpu);
void RegisterAc(CPUState* Cpu);
void RegisterCurl(CPUState* Cpu);

} // namespace SplatPortEngine::Runtime::Cafe::NsysnetDetail
