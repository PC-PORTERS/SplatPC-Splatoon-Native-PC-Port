#include "Addresses/StubsAddrs.hpp"
#include "Cafe/Nsysnet/NsysnetDetail.hpp"
#include "Core/MemoryAccess.hpp"
#include "Online/OnlineManager.hpp"

namespace SplatPortEngine::Runtime::Cafe::NsysnetDetail {

static void SocketSelect(CPUState* Cpu) {
    const int Nfds = static_cast<int>(Arg(Cpu, 0));
    const uint32_t ReadPtr = Arg(Cpu, 1);
    const uint32_t WritePtr = Arg(Cpu, 2);
    const uint32_t ExceptPtr = Arg(Cpu, 3);
    const uint32_t TimePtr = Arg(Cpu, 4);

    if (Nfds < 0 || Nfds > 32) {
        NetFailGuest(Cpu, Online::Backends::SocketErr::Invalid);
        return;
    }
    for (uint32_t Ptr : {ReadPtr, WritePtr, ExceptPtr}) {
        if (Ptr && !GuestBuffer(Cpu, Ptr, 4u)) {
            NetFailGuest(Cpu, Online::Backends::SocketErr::Fault);
            return;
        }
    }
    if (TimePtr && !GuestBuffer(Cpu, TimePtr, 8u)) {
        NetFailGuest(Cpu, Online::Backends::SocketErr::Fault);
        return;
    }

    int64_t TimeoutUs = -1;
    if (TimePtr) {
        const int32_t Sec = static_cast<int32_t>(Read32(Cpu->mem, TimePtr));
        const int32_t Us = static_cast<int32_t>(Read32(Cpu->mem, TimePtr + 4u));
        if (Sec < 0 || Us < 0 || Us >= static_cast<int32_t>(MicrosPerSecond)) {
            NetFailGuest(Cpu, Online::Backends::SocketErr::Invalid);
            return;
        }
        TimeoutUs = int64_t(Sec) * static_cast<int64_t>(MicrosPerSecond) + Us;
    }

    uint32_t ReadBits = ReadPtr ? Read32(Cpu->mem, ReadPtr) : 0u;
    uint32_t WriteBits = WritePtr ? Read32(Cpu->mem, WritePtr) : 0u;
    uint32_t ExceptBits = ExceptPtr ? Read32(Cpu->mem, ExceptPtr) : 0u;

    uint32_t GuestErr = 0u;
    const int Rc =
        Online::OnlineManager::ActiveBackend().Select(Nfds, ReadBits, WriteBits, ExceptBits, TimeoutUs, GuestErr);
    if (Rc >= 0) {
        if (ReadPtr) Write32(Cpu->mem, ReadPtr, ReadBits);
        if (WritePtr) Write32(Cpu->mem, WritePtr, WriteBits);
        if (ExceptPtr) Write32(Cpu->mem, ExceptPtr, ExceptBits);
    }
    NetResultGuest(Cpu, Rc, GuestErr);
}

static void SocketSetSockOpt(CPUState* Cpu) {
    const uint32_t Fd = Arg(Cpu, 0);
    const int GuestLevel = static_cast<int>(Arg(Cpu, 1));
    const uint32_t GuestOpt = Arg(Cpu, 2);
    const uint32_t ValPtr = Arg(Cpu, 3);
    const uint32_t ValLen = Arg(Cpu, 4);

    if (ValLen && !GuestBuffer(Cpu, ValPtr, ValLen)) {
        NetFailGuest(Cpu, Online::Backends::SocketErr::Invalid);
        return;
    }

    const uint32_t Word0 = ValLen >= 4u ? Read32(Cpu->mem, ValPtr) : 0u;
    const uint32_t Word1 = ValLen >= 8u ? Read32(Cpu->mem, ValPtr + 4u) : 0u;
    uint32_t GuestErr = 0u;
    const int Rc =
        Online::OnlineManager::ActiveBackend().SetSockOpt(Fd, GuestLevel, GuestOpt, Word0, Word1, ValLen, GuestErr);
    NetResultGuest(Cpu, Rc, GuestErr);
}

void RegisterSelect(CPUState* Cpu) {
#ifdef ADDR_select
    SPLAT_NET_REG(Cpu, ADDR_select, "select", SocketSelect);
#endif
#ifdef ADDR_setsockopt
    SPLAT_NET_REG(Cpu, ADDR_setsockopt, "setsockopt", SocketSetSockOpt);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::NsysnetDetail
