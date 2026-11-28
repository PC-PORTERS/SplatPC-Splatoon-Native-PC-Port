#include "Cafe/Nsysnet/NsysnetDetail.hpp"
#include "Core/MemoryAccess.hpp"
#include "GameRevision.hpp"

#include <array>
#include <charconv>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>

namespace SplatPortEngine::Runtime::Cafe {
namespace NsysnetDetail {

const char* GetNetEnv(const char* Primary, const char* Legacy) {
    if (const char* Value = std::getenv(Primary); Value && *Value) return Value;
    if (Legacy) {
        if (const char* Value = std::getenv(Legacy); Value && *Value) return Value;
    }
    return nullptr;
}

FILE* NetTraceFile() {
    static FILE* const File = [] {
        const char* Path = GetNetEnv("SPLATPORT_NET_TRACE", "RBREW_NET_TRACE");
        return Path ? std::fopen(Path, "w") : nullptr;
    }();
    return File;
}

std::mutex& NetTraceMutex() {
    static std::mutex Mtx;
    return Mtx;
}

double NetTraceTime() {
    static const auto Start = std::chrono::steady_clock::now();
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - Start).count();
}

void NetPacketLog(const char* Dir, uint32_t Fd, uint32_t AddrHost, uint16_t PortHost, const uint8_t* Data, int Len) {
    FILE* File = NetTraceFile();
    if (!File || Len < 0) return;

    char Text[320];
    int Pos = std::snprintf(Text, sizeof(Text), "fd=%u %u.%u.%u.%u:%u len=%d ", Fd, AddrHost >> 24,
                            (AddrHost >> 16) & 255u, (AddrHost >> 8) & 255u, AddrHost & 255u, PortHost, Len);
    // PIA packets (magic 32AB9864) carry station locations past byte 32.
    const int Shown = (Len >= 4 && Data[0] == 0x32 && Data[1] == 0xAB && Data[2] == 0x98 && Data[3] == 0x64) ? 128 : 32;
    for (int I = 0; I < Len && I < Shown && Pos < int(sizeof(Text)) - 3; ++I) {
        Pos += std::snprintf(Text + Pos, sizeof(Text) - size_t(Pos), "%02X", Data[I]);
    }
    NetNote(Dir, Text);
}

void NetTraceCall(const char* Name, CPUState* Cpu, uint32_t A0, uint32_t A1, uint32_t A2) {
    FILE* const File = NetTraceFile();
    if (!File) return;

    const int Err = LastHostSocketError();
    if (Ret(Cpu) == 0xFFFFFFFFu && SocketError(Err) == 6u) return;

    std::lock_guard Guard(NetTraceMutex());
    std::fprintf(File, "%9.3f %-24s %08X %08X %08X -> %08X err=%d\n", NetTraceTime(), Name, A0, A1, A2, Ret(Cpu), Err);
    if (!std::strcmp(Name, "shutdown") || !std::strcmp(Name, "socketclose")) {
        std::fprintf(File, "%9s   stack lr=%08X", "", Cpu->lr);
        uint32_t Frame = Cpu->r[1];
        for (int Depth = 0; Depth < 16 && Frame && MemoryAccessible(Cpu->mem, Frame, 8u); ++Depth) {
            Frame = Read32(Cpu->mem, Frame);
            if (!Frame || !MemoryAccessible(Cpu->mem, Frame, 8u)) break;
            std::fprintf(File, " %08X", Read32(Cpu->mem, Frame + 4u));
        }
        std::fputc('\n', File);
    }
    std::fflush(File);
}

struct NetProbeSlot {
    uint32_t Address{0};
    HostFunc Original{nullptr};
};

inline constexpr unsigned MaxNetProbes = 16;
static std::array<NetProbeSlot, MaxNetProbes> NetProbeSlots{};

template <unsigned I> static void NetProbeEntry(CPUState* Cpu) {
    const NetProbeSlot& Slot = NetProbeSlots[I];
    char Text[96];
    std::snprintf(Text, sizeof(Text), "%08X r3=%08X r4=%08X r5=%08X lr=%08X", Slot.Address, Cpu->r[3], Cpu->r[4],
                  Cpu->r[5], Cpu->lr);
    NetNote("probe enter", Text);
    Slot.Original(Cpu);
    std::snprintf(Text, sizeof(Text), "%08X -> r3=%08X", Slot.Address, Cpu->r[3]);
    NetNote("probe leave", Text);
}

template <unsigned... I>
constexpr std::array<HostFunc, sizeof...(I)> MakeNetProbeEntries(std::integer_sequence<unsigned, I...>) {
    return {&NetProbeEntry<I>...};
}

#if SPLATPORT_GAME_REVISION == 288
static constexpr uint32_t ErrSetCodeAddr = 0x02B38E98u;
static constexpr uint32_t ErrSetDetailAddr = 0x02B38ED4u;
static constexpr uint32_t ErrPollAddr = 0x02B38D70u;
static constexpr uint32_t ErrSilentAddr = 0x027B09A4u;
static constexpr uint32_t IdleKickAddr = 0x02753D9Cu;

static uint32_t ReadWordSafe(CPUState* Cpu, uint32_t Addr) {
    return MemoryAccessible(Cpu->mem, Addr, 4u) ? Read32(Cpu->mem, Addr) : 0xFFFFFFFFu;
}

static std::string ErrFields(CPUState* Cpu) {
    const uint32_t Net = ReadWordSafe(Cpu, 0x101E80A8u);
    const uint32_t Mgr = (Net && Net != 0xFFFFFFFFu) ? ReadWordSafe(Cpu, Net + 0x18u) : 0u;
    if (!Mgr || Mgr == 0xFFFFFFFFu || !MemoryAccessible(Cpu->mem, Mgr, 0xC0u)) return "manager=?";

    char Text[200];
    std::snprintf(Text, sizeof(Text), "state=%X/%X/%X/%X pending=%X/%X/%X/%X session=%u:%X nex=%u:%08X",
                  ReadWordSafe(Cpu, Mgr), ReadWordSafe(Cpu, Mgr + 4u), ReadWordSafe(Cpu, Mgr + 8u),
                  ReadWordSafe(Cpu, Mgr + 0xCu), ReadWordSafe(Cpu, Mgr + 0x10u), ReadWordSafe(Cpu, Mgr + 0x14u),
                  ReadWordSafe(Cpu, Mgr + 0x18u), ReadWordSafe(Cpu, Mgr + 0x1Cu), Read8(Cpu->mem, Mgr + 0x5Cu),
                  ReadWordSafe(Cpu, Mgr + 0x60u), Read8(Cpu->mem, Mgr + 0xB0u), ReadWordSafe(Cpu, Mgr + 0xB4u));
    return Text;
}

static std::string ErrStack(CPUState* Cpu) {
    std::string Text = " stack";
    char Item[12];
    std::snprintf(Item, sizeof(Item), " %08X", Cpu->lr);
    Text += Item;
    for (uint32_t Frame = Cpu->r[1], Depth = 0; Depth < 16; ++Depth) {
        Frame = ReadWordSafe(Cpu, Frame);
        if (!Frame || Frame == 0xFFFFFFFFu || !MemoryAccessible(Cpu->mem, Frame + 4u, 4u)) break;
        std::snprintf(Item, sizeof(Item), " %08X", Read32(Cpu->mem, Frame + 4u));
        Text += Item;
    }
    return Text;
}

static void ErrSetCodeHook(CPUState* Cpu, uint32_t, HostFunc Original) {
    char Head[48];
    std::snprintf(Head, sizeof(Head), "code=%X ->", ReadWordSafe(Cpu, Arg(Cpu, 1)));
    const std::string Where = ErrStack(Cpu);
    Original(Cpu);
    NetNote("err set code", (std::string(Head) + " " + ErrFields(Cpu) + Where).c_str());
}

static void ErrSetDetailHook(CPUState* Cpu, uint32_t, HostFunc Original) {
    char Head[64];
    std::snprintf(Head, sizeof(Head), "detail=%X category=%X code=%X ->", ReadWordSafe(Cpu, Arg(Cpu, 1)),
                  ReadWordSafe(Cpu, Arg(Cpu, 2)), ReadWordSafe(Cpu, Cpu->r[6]));
    const std::string Where = ErrStack(Cpu);
    Original(Cpu);
    NetNote("err set detail", (std::string(Head) + " " + ErrFields(Cpu) + Where).c_str());
}

static void ErrPollHook(CPUState* Cpu, uint32_t, HostFunc Original) {
    Original(Cpu);
    static std::mutex Lock;
    static std::string Last;
    const std::string Now = ErrFields(Cpu);
    std::lock_guard Guard(Lock);
    if (Now == Last) return;
    Last = Now;
    NetNote("err changed", Now.c_str());
}

static void ErrSilentHook(CPUState* Cpu, uint32_t, HostFunc Original) {
    NetNote("err cSilentError", (ErrFields(Cpu) + ErrStack(Cpu)).c_str());
    Original(Cpu);
}

static void IdleKickSkip(CPUState*, uint32_t, HostFunc) {}
#endif

void InstallErrProbe() {
#if SPLATPORT_GAME_REVISION == 288
    if (!NetTraceFile()) return;
    const bool Ok = SetGuestHook(ErrSetCodeAddr, ErrSetCodeHook) && SetGuestHook(ErrSetDetailAddr, ErrSetDetailHook) &&
                    SetGuestHook(ErrPollAddr, ErrPollHook) && SetGuestHook(ErrSilentAddr, ErrSilentHook);
    NetNote("err probe", Ok ? "installed" : "hook table full");
#endif
}

void InstallIdleKick() {
#if SPLATPORT_GAME_REVISION == 288
    const char* Value = GetNetEnv("SPLATPORT_DUO_NO_AFK", "RBREW_DUO_NO_AFK");
    if (!Value || std::strcmp(Value, "1") != 0) return;
    NetNote("duo test", SetGuestHook(IdleKickAddr, IdleKickSkip) ? "idle kick off" : "hook table full");
#endif
}

} // namespace NsysnetDetail

void NetNote(const char* What, const char* Detail) {
    FILE* File = NsysnetDetail::NetTraceFile();
    if (!File) return;
    std::lock_guard Guard(NsysnetDetail::NetTraceMutex());
    std::fprintf(File, "%9.3f %-24s %s\n", NsysnetDetail::NetTraceTime(), What, Detail);
    std::fflush(File);
}

void InstallNetProbes(CPUState* Cpu) {
    const char* List = NsysnetDetail::GetNetEnv("SPLATPORT_NET_PROBE", "RBREW_NET_PROBE");
    if (!List || !NsysnetDetail::NetTraceFile()) return;

    static constexpr auto Entries =
        NsysnetDetail::MakeNetProbeEntries(std::make_integer_sequence<unsigned, NsysnetDetail::MaxNetProbes>{});
    unsigned Count = 0;
    for (const char* P = List; *P;) {
        const char* End = std::strchr(P, ',');
        if (!End) End = P + std::strlen(P);
        const char* Begin = P;
        if (End - Begin >= 2 && Begin[0] == '0' && (Begin[1] == 'x' || Begin[1] == 'X')) Begin += 2;

        uint32_t Address = 0;
        const auto Parsed = std::from_chars(Begin, End, Address, 16);
        const uint32_t Slot = Address >> 2;
        const char* Reason = nullptr;
        if (Parsed.ec != std::errc{} || Parsed.ptr != End || Begin == End || !Address || (Address & 3u))
            Reason = "invalid address";
        else if (Slot >= Cpu->dispatch_size || !Cpu->dispatch_table[Slot])
            Reason = "no dispatch entry";
        else {
            for (unsigned I = 0; I < Count; ++I) {
                if (NsysnetDetail::NetProbeSlots[I].Address == Address) Reason = "duplicate";
            }
            if (!Reason && Count == NsysnetDetail::MaxNetProbes) Reason = "16-address limit";
        }

        if (Reason) {
            char Text[160];
            std::snprintf(Text, sizeof(Text), "%.*s (%s)", int(End - P), P, Reason);
            NetNote("probe ignored", Text);
        } else {
            NsysnetDetail::NetProbeSlots[Count] = {Address, Cpu->dispatch_table[Slot]};
            Cpu->dispatch_table[Slot] = Entries[Count];
            ++Count;
        }
        P = *End ? End + 1 : End;
    }

    char Text[32];
    std::snprintf(Text, sizeof(Text), "%u functions", Count);
    NetNote("probe installed", Text);
}

} // namespace SplatPortEngine::Runtime::Cafe
