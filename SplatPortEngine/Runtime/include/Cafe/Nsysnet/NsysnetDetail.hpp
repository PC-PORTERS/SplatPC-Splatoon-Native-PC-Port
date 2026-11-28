#pragma once

#include "Cafe/Nsysnet.hpp"
#include "Cafe/Nsysnet/NetPolicy.hpp"
#include "Cafe/Nsysnet/SocketAbi.hpp"
#include "Core/OsCommon.hpp"
#include "Core/RuntimeApi.hpp"

#if defined(_WIN32)
#include <mstcpip.h>
#include <ws2tcpip.h>
#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif
#ifndef SIO_UDP_NETRESET
#define SIO_UDP_NETRESET _WSAIOW(IOC_VENDOR, 15)
#endif
using socklen_t = int;
using sa_family_t = unsigned short;
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <unistd.h>
#endif

#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <thread>

namespace SplatPortEngine::Runtime::Cafe::NsysnetDetail {

#if defined(_WIN32)
using HostSocket = SOCKET;
inline constexpr HostSocket InvalidHostSocket = INVALID_SOCKET;
inline int CloseHostSocket(HostSocket S) {
    return closesocket(S);
}
inline int LastHostSocketError() {
    return WSAGetLastError();
}
inline void SetHostSocketError(int Code) {
    WSASetLastError(Code);
}
inline constexpr int ErrBlocked = WSAEACCES;
inline constexpr int ErrBadFd = WSAENOTSOCK;
inline constexpr int ErrFault = WSAEFAULT;
inline constexpr int ErrInvalid = WSAEINVAL;
inline constexpr int ErrFamily = WSAEAFNOSUPPORT;
inline constexpr int ErrFull = WSAEMFILE;
#else
using HostSocket = int;
inline constexpr HostSocket InvalidHostSocket = -1;
inline int CloseHostSocket(HostSocket S) {
    return close(S);
}
inline int LastHostSocketError() {
    return errno;
}
inline void SetHostSocketError(int Code) {
    errno = Code;
}
inline constexpr int ErrBlocked = EACCES;
inline constexpr int ErrBadFd = ENOTSOCK;
inline constexpr int ErrFault = EFAULT;
inline constexpr int ErrInvalid = EINVAL;
inline constexpr int ErrFamily = EAFNOSUPPORT;
inline constexpr int ErrFull = EMFILE;
#endif

struct SocketMode {
    bool Nonblocking{false};
    uint64_t Generation{0};
};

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

const Policy& GetNetPolicy();
FdTable<HostSocket, InvalidHostSocket>& GetFdTable();
std::mutex& SocketIoMutex();
std::array<SocketMode, 32>& SocketModes();
uint32_t GetGuestSocketError();
void SetGuestSocketError(uint32_t Err);
HostSocket GetHostSocket(uint32_t GuestFd);

bool GuestBuffer(const CPUState* Cpu, uint32_t Addr, uint32_t Size);
bool GuestString(const CPUState* Cpu, uint32_t Addr, char* Out, size_t Cap);
void NetFail(CPUState* Cpu, int Err);
void NetResult(CPUState* Cpu, int Rc);
void GuestToHostSockaddr(const uint8_t* Mem, uint32_t Ptr, sockaddr_in* Out);
void HostToGuestSockaddr(uint8_t* Mem, uint32_t Ptr, const sockaddr_in* In, uint32_t Capacity = 16u);

const char* GetNetEnv(const char* Primary, const char* Legacy);
FILE* NetTraceFile();
std::mutex& NetTraceMutex();
double NetTraceTime();
void NetPacketLog(const char* Dir, uint32_t Fd, uint32_t AddrHost, uint16_t PortHost, const uint8_t* Data, int Len);
void NetTraceCall(const char* Name, CPUState* Cpu, uint32_t A0, uint32_t A1, uint32_t A2);
void InstallErrProbe();
void InstallIdleKick();

template <class F> int SocketIo(uint32_t Fd, uint32_t Flags, F&& Call) {
    int HostFlags = 0;
    if (!MessageFlags(Flags, HostFlags)) {
        SetHostSocketError(ErrInvalid);
        SetGuestSocketError(SocketError(ErrInvalid));
        return -1;
    }

    uint64_t Generation = 0;
    bool First = true;
    for (;;) {
        {
            std::lock_guard Lock(SocketIoMutex());
            const HostSocket Handle = GetFdTable().Get(static_cast<int>(Fd));
            if (Handle == InvalidHostSocket || (!First && Generation != SocketModes()[Fd].Generation)) {
                SetHostSocketError(ErrBadFd);
                SetGuestSocketError(SocketError(ErrBadFd));
                return -1;
            }
            Generation = SocketModes()[Fd].Generation;
            First = false;

            const int Rc = Call(Handle, HostFlags);
            const int Err = Rc < 0 ? LastHostSocketError() : 0;
            SetGuestSocketError(SocketError(Err));
            if (Rc >= 0 || GetGuestSocketError() != 6u || SocketModes()[Fd].Nonblocking || (Flags & GuestMsgDontWait)) {
                return Rc;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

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
