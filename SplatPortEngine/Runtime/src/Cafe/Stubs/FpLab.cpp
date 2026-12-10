#include "Addresses/StubsAddrs.hpp"
#include "Cafe/NnAct.hpp"
#include "Cafe/Stubs.hpp"
#include "Core/MemoryAccess.hpp"
#include "Core/OsCommon.hpp"
#include "Online/OnlineManager.hpp"
#include "Utils.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <system_error>
#include <vector>

namespace SplatPortEngine::Runtime::Cafe {

static constexpr uint32_t FpGameModeSize = 0x2Cu;
static constexpr uint32_t FpPresenceSize = 0x34u;

struct FpFriendEntry {
    uint32_t Pid{0};
    std::string Name;
    std::vector<uint8_t> Mode;
};

static std::filesystem::path FpFriendsDir;
static std::vector<uint8_t> FpLocalMode(FpGameModeSize, 0u);

static bool GuestRange(const CPUState* Cpu, uint32_t Address, uint64_t Length) {
    return Address && uint64_t(Address) + Length <= Cpu->guest_memory_size &&
           MemoryAccessible(Cpu->mem, Address, Length);
}

static void PublishLocalPresence() {
    const uint32_t LocalPid = Online::OnlineManager::ActiveBackend().GetPrincipalId();
    char Name[16]{};
    std::snprintf(Name, sizeof(Name), "%08x", LocalPid);
    std::string Hex;
    for (uint8_t Byte : FpLocalMode) {
        char Pair[3]{};
        std::snprintf(Pair, sizeof(Pair), "%02x", Byte);
        Hex += Pair;
    }

    const std::filesystem::path Tmp = FpFriendsDir / (std::string(Name) + ".tmp");
    {
        std::ofstream Out(Tmp, std::ios::trunc);
        Out << "pid=" << Name << "\nname=" << Online::OnlineManager::ActiveBackend().GetMiiNameUtf8()
            << "\nmode=" << Hex << "\n";
    }
    std::error_code Ec;
    std::filesystem::rename(Tmp, FpFriendsDir / (std::string(Name) + ".txt"), Ec);
}

static std::map<uint32_t, FpFriendEntry> LoadFriends() {
    std::map<uint32_t, FpFriendEntry> Result;
    std::error_code Ec;
    for (const auto& Entry : std::filesystem::directory_iterator(FpFriendsDir, Ec)) {
        if (Entry.path().extension() != ".txt") continue;
        std::ifstream In(Entry.path());
        FpFriendEntry Friend;
        for (std::string Line; std::getline(In, Line);) {
            const size_t Eq = Line.find('=');
            if (Eq == std::string::npos) continue;
            const std::string Key = Line.substr(0, Eq);
            const std::string Value = Line.substr(Eq + 1);
            if (Key == "pid") {
                Friend.Pid = static_cast<uint32_t>(std::strtoul(Value.c_str(), nullptr, 16));
            } else if (Key == "name") {
                Friend.Name = Value;
            } else if (Key == "mode" && Value.size() == FpGameModeSize * 2u) {
                for (uint32_t I = 0; I < FpGameModeSize; ++I) {
                    Friend.Mode.push_back(
                        static_cast<uint8_t>(std::strtoul(Value.substr(I * 2u, 2u).c_str(), nullptr, 16)));
                }
            }
        }
        if (Friend.Pid && Friend.Pid != Online::OnlineManager::ActiveBackend().GetPrincipalId())
            Result[Friend.Pid] = Friend;
    }
    return Result;
}

template <typename FillFn>
static void ForEachFriend(CPUState* Cpu, uint32_t Out, uint32_t Pids, uint32_t Count, uint32_t Size, FillFn Fill) {
    if (Count > 100u || !GuestRange(Cpu, Out, uint64_t(Size) * Count) || !GuestRange(Cpu, Pids, 4ull * Count)) {
        Ret(Cpu) = 0u;
        return;
    }

    const auto All = LoadFriends();
    for (uint32_t I = 0; I < Count; ++I) {
        const uint32_t EntryAddr = Out + I * Size;
        for (uint32_t Byte = 0; Byte < Size; ++Byte) Write8(Cpu->mem, EntryAddr + Byte, 0u);
        const auto It = All.find(Read32(Cpu->mem, Pids + 4u * I));
        if (It != All.end()) Fill(EntryAddr, It->second);
    }
    Ret(Cpu) = 0u;
}

static std::u16string FriendDisplayName(const FpFriendEntry& Friend) {
    return Utils::ToMiiName(Friend.Name, u"Ami");
}

static void GetFriendList(CPUState* Cpu) {
    const uint32_t Out = Arg(Cpu, 0);
    const uint32_t CountOut = Arg(Cpu, 1);
    const uint32_t Offset = Arg(Cpu, 2);
    const uint32_t MaxCount = Arg(Cpu, 3);
    uint32_t Written = 0u;
    uint32_t Index = 0u;

    if (Online::OnlineManager::IsOnline() && GuestRange(Cpu, Out, 4ull * MaxCount)) {
        for (const auto& [Pid, Friend] : LoadFriends()) {
            (void)Friend;
            if (Index++ >= Offset && Written < MaxCount) Write32(Cpu->mem, Out + 4u * Written++, Pid);
        }
    }
    if (GuestRange(Cpu, CountOut, 4u)) Write32(Cpu->mem, CountOut, Written);
    Ret(Cpu) = 0u;
}

static void GetFriendAccountId(CPUState* Cpu) {
    ForEachFriend(Cpu, Arg(Cpu, 0), Arg(Cpu, 1), Arg(Cpu, 2), 17u, [&](uint32_t Entry, const FpFriendEntry& Friend) {
        char Id[17]{};
        std::snprintf(Id, sizeof(Id), "rb%08x", Friend.Pid);
        for (uint32_t I = 0; Id[I]; ++I) Write8(Cpu->mem, Entry + I, static_cast<uint8_t>(Id[I]));
    });
}

static void GetFriendScreenName(CPUState* Cpu) {
    ForEachFriend(Cpu, Arg(Cpu, 0), Arg(Cpu, 1), Arg(Cpu, 2), 22u, [&](uint32_t Entry, const FpFriendEntry& Friend) {
        const std::u16string Name = FriendDisplayName(Friend);
        for (uint32_t I = 0; I < Name.size() && I < 10u; ++I) {
            Write16(Cpu->mem, Entry + 2u * I, static_cast<uint16_t>(Name[I]));
        }
    });
}

static void GetFriendMii(CPUState* Cpu) {
    ForEachFriend(Cpu, Arg(Cpu, 0), Arg(Cpu, 1), Arg(Cpu, 2), 0x60u, [&](uint32_t Entry, const FpFriendEntry& Friend) {
        const FflStoreData Mii = ActDefaultMii(FriendDisplayName(Friend));
        for (uint32_t I = 0; I < Mii.size(); ++I) Write8(Cpu->mem, Entry + I, Mii[I]);
    });
}

static void GetFriendProfile(CPUState* Cpu) {
    ForEachFriend(Cpu, Arg(Cpu, 0), Arg(Cpu, 1), Arg(Cpu, 2), 4u, [](uint32_t, const FpFriendEntry&) {});
}

static void GetFriendApprovalTime(CPUState* Cpu) {
    ForEachFriend(Cpu, Arg(Cpu, 0), Arg(Cpu, 1), Arg(Cpu, 2), 8u, [](uint32_t, const FpFriendEntry&) {});
}

static void GetFriendPresence(CPUState* Cpu) {
    ForEachFriend(Cpu, Arg(Cpu, 0), Arg(Cpu, 1), Arg(Cpu, 2), FpPresenceSize,
                  [&](uint32_t Entry, const FpFriendEntry& Friend) {
                      for (uint32_t I = 0; I < Friend.Mode.size(); ++I) {
                          Write8(Cpu->mem, Entry + I, Friend.Mode[I]);
                      }
                      Write8(Cpu->mem, Entry + 0x2Cu, 1u);
                      Write8(Cpu->mem, Entry + 0x30u, 1u);
                      Write8(Cpu->mem, Entry + 0x31u, 1u);
                  });
}

static void UpdateGameMode(CPUState* Cpu) {
    if (GuestRange(Cpu, Arg(Cpu, 0), FpGameModeSize)) {
        for (uint32_t I = 0; I < FpGameModeSize; ++I) FpLocalMode[I] = Read8(Cpu->mem, Arg(Cpu, 0) + I);
        Utils::TraceLog(Utils::LogLevel::Info, "fp_lab",
                        "UpdateGameMode flags=%08x type=%08x game=%08x mode=%08x host=%08x group=%08x",
                        Read32(Cpu->mem, Arg(Cpu, 0)), Read32(Cpu->mem, Arg(Cpu, 0) + 4u),
                        Read32(Cpu->mem, Arg(Cpu, 0) + 8u), Read32(Cpu->mem, Arg(Cpu, 0) + 12u),
                        Read32(Cpu->mem, Arg(Cpu, 0) + 16u), Read32(Cpu->mem, Arg(Cpu, 0) + 20u));
        PublishLocalPresence();
    }
    Ret(Cpu) = 0u;
}

void RegisterFpLab(CPUState* Cpu) {
    const auto& Backend = Online::OnlineManager::ActiveBackend();
    if (!Backend.IsOnline() || !Backend.SupportsFriends()) return;
    const std::filesystem::path Dir = Backend.GetFriendsDirectory();
    if (Dir.empty()) return;

    FpFriendsDir = Dir;
    std::error_code Ec;
    std::filesystem::create_directories(FpFriendsDir, Ec);
    PublishLocalPresence();

#ifdef ADDR_GetFriendList__Q2_2nn2fpFPUiT1UiT3
    OsRegister(Cpu, ADDR_GetFriendList__Q2_2nn2fpFPUiT1UiT3, GetFriendList);
#endif
#ifdef ADDR_GetFriendAccountId__Q2_2nn2fpFPA17_cPCUiUi
    OsRegister(Cpu, ADDR_GetFriendAccountId__Q2_2nn2fpFPA17_cPCUiUi, GetFriendAccountId);
#endif
#ifdef ADDR_GetFriendScreenName__Q2_2nn2fpFPA11_wPCUiUibPUc
    OsRegister(Cpu, ADDR_GetFriendScreenName__Q2_2nn2fpFPA11_wPCUiUibPUc, GetFriendScreenName);
#endif
#ifdef ADDR_GetFriendMii__Q2_2nn2fpFP12FFLStoreDataPCUiUi
    OsRegister(Cpu, ADDR_GetFriendMii__Q2_2nn2fpFP12FFLStoreDataPCUiUi, GetFriendMii);
#endif
#ifdef ADDR_GetFriendProfile__Q2_2nn2fpFPQ3_2nn2fp7ProfilePCUiUi
    OsRegister(Cpu, ADDR_GetFriendProfile__Q2_2nn2fpFPQ3_2nn2fp7ProfilePCUiUi, GetFriendProfile);
#endif
#ifdef ADDR_GetFriendApprovalTime__Q2_2nn2fpFPQ3_2nn2fp8DateTimePCUiUi
    OsRegister(Cpu, ADDR_GetFriendApprovalTime__Q2_2nn2fpFPQ3_2nn2fp8DateTimePCUiUi, GetFriendApprovalTime);
#endif
#ifdef ADDR_GetFriendPresence__Q2_2nn2fpFPQ3_2nn2fp14FriendPresencePCUiUi
    OsRegister(Cpu, ADDR_GetFriendPresence__Q2_2nn2fpFPQ3_2nn2fp14FriendPresencePCUiUi, GetFriendPresence);
#endif
#ifdef ADDR_UpdateGameMode__Q2_2nn2fpFPCQ3_2nn2fp8GameModePCwUi
    OsRegister(Cpu, ADDR_UpdateGameMode__Q2_2nn2fpFPCQ3_2nn2fp8GameModePCwUi, UpdateGameMode);
#endif
    Utils::TraceLog(Utils::LogLevel::Info, "fp_lab", "friends folder %s, pid %08x", FpFriendsDir.string().c_str(),
                    Backend.GetPrincipalId());
}

} // namespace SplatPortEngine::Runtime::Cafe
