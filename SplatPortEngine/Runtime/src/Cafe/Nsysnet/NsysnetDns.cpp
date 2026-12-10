#include "Addresses/StubsAddrs.hpp"
#include "Cafe/Nsysnet/NsysnetDetail.hpp"
#include "Core/MemoryAccess.hpp"
#include "Online/OnlineManager.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace SplatPortEngine::Runtime::Cafe::NsysnetDetail {

static std::atomic<uint32_t>& NtoaSlot() {
    static std::atomic<uint32_t> Slot{0};
    return Slot;
}

static void GuestHtonl(CPUState* Cpu) {
    Ret(Cpu) = Arg(Cpu, 0);
}
static void GuestHtons(CPUState* Cpu) {
    Ret(Cpu) = Arg(Cpu, 0) & 0xFFFFu;
}
static void GuestNtohl(CPUState* Cpu) {
    Ret(Cpu) = Arg(Cpu, 0);
}
static void GuestNtohs(CPUState* Cpu) {
    Ret(Cpu) = Arg(Cpu, 0) & 0xFFFFu;
}

static void GuestInetNtoa(CPUState* Cpu) {
    const uint32_t Slot = NtoaSlot().fetch_add(1) & 3u;
    const uint32_t GuestPtr = InetNtoaBase + Slot * InetNtoaSlot;
    const uint32_t InAddrPtr = Arg(Cpu, 0);

    // struct in_addr is passed by reference in the GHS ABI.
    if (!MemoryAccessible(Cpu->mem, InAddrPtr, 4u)) {
        Ret(Cpu) = 0u;
        return;
    }
    const uint32_t AddrBe = Read32(Cpu->mem, InAddrPtr);
    char Buf[20];
    const int Len = std::snprintf(Buf, sizeof(Buf), "%u.%u.%u.%u", uint8_t(AddrBe >> 24), uint8_t(AddrBe >> 16),
                                  uint8_t(AddrBe >> 8), uint8_t(AddrBe));
    if (Len > 0 && MemoryAccessible(Cpu->mem, GuestPtr, static_cast<uint64_t>(Len) + 1u)) {
        std::memcpy(Cpu->mem + GuestPtr, Buf, static_cast<size_t>(Len) + 1u);
        Ret(Cpu) = GuestPtr;
    } else {
        Ret(Cpu) = 0u;
    }
}

static void GuestInetPton(CPUState* Cpu) {
    const uint32_t Family = Arg(Cpu, 0);
    const uint32_t SrcPtr = Arg(Cpu, 1);
    const uint32_t DstPtr = Arg(Cpu, 2);
    if (Family != 2u || !SrcPtr || !DstPtr) {
        Ret(Cpu) = 0u;
        return;
    }

    char Buf[64]{};
    if (!GuestString(Cpu, SrcPtr, Buf, sizeof(Buf))) {
        Ret(Cpu) = 0u;
        return;
    }

    in_addr Addr{};
    const int Rc = ::inet_pton(AF_INET, Buf, &Addr);
    if (Rc == 1 && MemoryAccessible(Cpu->mem, DstPtr, 4u)) {
        std::memcpy(Cpu->mem + DstPtr, &Addr.s_addr, 4u);
    }
    Ret(Cpu) = static_cast<uint32_t>(Rc);
}

static void GuestGetHostByName(CPUState* Cpu) {
    const uint32_t NamePtr = Arg(Cpu, 0);
    if (!NamePtr) {
        Ret(Cpu) = 0u;
        return;
    }

    char Hostname[256]{};
    if (!GuestString(Cpu, NamePtr, Hostname, sizeof(Hostname))) {
        Ret(Cpu) = 0u;
        return;
    }

    const auto Resolved = Online::OnlineManager::ActiveBackend().ResolveHost(Hostname);
    NetNote(Resolved ? "dns gethostbyname" : "dns gethostbyname BLOCKED", Hostname);
    if (!Resolved) {
        Ret(Cpu) = 0u;
        return;
    }

    const size_t NameLen = std::min<size_t>(std::strlen(Hostname), 63u);
    std::memcpy(Cpu->mem + HeNameStr, Hostname, NameLen);
    Cpu->mem[HeNameStr + NameLen] = 0;

    const uint32_t AddrBe = htonl(*Resolved);
    std::memcpy(Cpu->mem + HeAddr, &AddrBe, 4u);

    Write32(Cpu->mem, HeAliasesArr, 0u);
    Write32(Cpu->mem, HeAddrListArr + 0u, HeAddr);
    Write32(Cpu->mem, HeAddrListArr + 4u, 0u);

    Write32(Cpu->mem, HeBase + 0x00u, HeNameStr);
    Write32(Cpu->mem, HeBase + 0x04u, HeAliasesArr);
    Write32(Cpu->mem, HeBase + 0x08u, 2u);
    Write32(Cpu->mem, HeBase + 0x0Cu, 4u);
    Write32(Cpu->mem, HeBase + 0x10u, HeAddrListArr);

    Utils::TraceLog(Utils::LogLevel::Info, "nsysnet", "gethostbyname(\"%s\") -> %u.%u.%u.%u", Hostname,
                    Cpu->mem[HeAddr], Cpu->mem[HeAddr + 1], Cpu->mem[HeAddr + 2], Cpu->mem[HeAddr + 3]);
    Ret(Cpu) = HeBase;
}

static void GuestGetAddrInfo(CPUState* Cpu) {
    const uint32_t HostPtr = Arg(Cpu, 0);
    const uint32_t ServPtr = Arg(Cpu, 1);
    const uint32_t HintsPtr = Arg(Cpu, 2);
    const uint32_t ResPtr = Arg(Cpu, 3);
    if (!HostPtr && !ServPtr) {
        Ret(Cpu) = ~0u;
        return;
    }

    char Hostname[256]{};
    if (HostPtr && !GuestString(Cpu, HostPtr, Hostname, sizeof(Hostname))) {
        Ret(Cpu) = 8u;
        return;
    }
    char Servname[64]{};
    if (ServPtr && !GuestString(Cpu, ServPtr, Servname, sizeof(Servname))) {
        Ret(Cpu) = 8u;
        return;
    }

    int HintFamily = 0;
    int HintSocktype = SOCK_STREAM;
    if (HintsPtr && GuestBuffer(Cpu, HintsPtr, 12u)) {
        HintFamily = static_cast<int>(Read32(Cpu->mem, HintsPtr + 0x04u));
        HintSocktype = static_cast<int>(Read32(Cpu->mem, HintsPtr + 0x08u));
    }
    // IPv4-only stack: reject non-AF_INET requests with EAI_FAMILY (5).
    if (HintFamily != 0 && HintFamily != 2) {
        Ret(Cpu) = 5u;
        return;
    }

    const auto Resolved =
        *Hostname ? Online::OnlineManager::ActiveBackend().ResolveHost(Hostname) : std::optional<uint32_t>(0x7F000001u);
    NetNote(Resolved ? "dns getaddrinfo" : "dns getaddrinfo BLOCKED", *Hostname ? Hostname : "(passive)");
    if (!Resolved) {
        Ret(Cpu) = 8u;
        return;
    }

    const uint32_t EntryBase = AiBase;
    const uint32_t SaBase = AiBase + 32u;
    sockaddr_in Sin{};
    Sin.sin_family = AF_INET;
    Sin.sin_port = htons(static_cast<uint16_t>(std::strtoul(Servname, nullptr, 10)));
    Sin.sin_addr.s_addr = htonl(*Resolved);
    HostToGuestSockaddr(Cpu->mem, SaBase, &Sin);

    const size_t CanonLen = std::min<size_t>(std::strlen(Hostname), 63u);
    std::memcpy(Cpu->mem + AiCanonStr, Hostname, CanonLen);
    Cpu->mem[AiCanonStr + CanonLen] = 0;

    const int Socktype = HintSocktype ? HintSocktype : SOCK_STREAM;
    Write32(Cpu->mem, EntryBase + 0x00u, 0u);
    Write32(Cpu->mem, EntryBase + 0x04u, 2u);
    Write32(Cpu->mem, EntryBase + 0x08u, static_cast<uint32_t>(Socktype));
    Write32(Cpu->mem, EntryBase + 0x0Cu,
            Socktype == SOCK_DGRAM ? static_cast<uint32_t>(IPPROTO_UDP) : static_cast<uint32_t>(IPPROTO_TCP));
    Write32(Cpu->mem, EntryBase + 0x10u, 16u);
    Write32(Cpu->mem, EntryBase + 0x14u, AiCanonStr);
    Write32(Cpu->mem, EntryBase + 0x18u, SaBase);
    Write32(Cpu->mem, EntryBase + 0x1Cu, 0u);

    if (ResPtr) Write32(Cpu->mem, ResPtr, AiBase);

    Utils::TraceLog(Utils::LogLevel::Info, "nsysnet", "getaddrinfo(\"%s\",\"%s\") -> 1 entry", Hostname, Servname);
    Ret(Cpu) = 0u;
}

static void GuestFreeAddrInfo(CPUState* Cpu) {
    (void)Cpu;
}

void RegisterDns(CPUState* Cpu) {
#ifdef ADDR_htonl
    SPLAT_NET_REG(Cpu, ADDR_htonl, "htonl", GuestHtonl);
#endif
#ifdef ADDR_htons
    SPLAT_NET_REG(Cpu, ADDR_htons, "htons", GuestHtons);
#endif
#ifdef ADDR_ntohl
    SPLAT_NET_REG(Cpu, ADDR_ntohl, "ntohl", GuestNtohl);
#endif
#ifdef ADDR_ntohs
    SPLAT_NET_REG(Cpu, ADDR_ntohs, "ntohs", GuestNtohs);
#endif
#ifdef ADDR_inet_ntoa
    SPLAT_NET_REG(Cpu, ADDR_inet_ntoa, "inet_ntoa", GuestInetNtoa);
#endif
#ifdef ADDR_inet_pton
    SPLAT_NET_REG(Cpu, ADDR_inet_pton, "inet_pton", GuestInetPton);
#endif
#ifdef ADDR_gethostbyname
    SPLAT_NET_REG(Cpu, ADDR_gethostbyname, "gethostbyname", GuestGetHostByName);
#endif
#ifdef ADDR_getaddrinfo
    SPLAT_NET_REG(Cpu, ADDR_getaddrinfo, "getaddrinfo", GuestGetAddrInfo);
#endif
#ifdef ADDR_freeaddrinfo
    SPLAT_NET_REG(Cpu, ADDR_freeaddrinfo, "freeaddrinfo", GuestFreeAddrInfo);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::NsysnetDetail
