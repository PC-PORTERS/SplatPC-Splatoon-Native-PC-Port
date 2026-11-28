#include "Addresses/StubsAddrs.hpp"
#include "Cafe/NnAct.hpp"
#include "Core/MemoryAccess.hpp"
#include "Core/OsCommon.hpp"
#include "Online/OnlineBoot.hpp"
#include "Online/OnlineIdentity.hpp"
#include "Utils.hpp"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>

namespace SplatPortEngine::Runtime::Cafe {

static std::atomic<uint32_t> ActInitializeCount{0u};
static constexpr char ActCountryCode[] = "NN";

static void RequireGuestRange(const CPUState* Cpu, uint32_t Address, uint64_t Length, const char* What) {
    if (!Address || uint64_t(Address) + Length > Cpu->guest_memory_size ||
        !MemoryAccessible(Cpu->mem, Address, Length)) {
        throw std::runtime_error(std::string("nn::act ") + What + " is outside accessible guest memory");
    }
}

static bool IsSlotOccupied(uint32_t RawSlot) {
    const uint8_t Slot = static_cast<uint8_t>(RawSlot);
    if (Slot == ActSlotCurrent || Slot == 1u) return true;
    if (Slot <= ActSlotCount) return false;
    throw std::runtime_error("nn::act slot number is outside the proven range");
}

static void WriteMiiOutput(CPUState* Cpu, uint32_t Address) {
    RequireGuestRange(Cpu, Address, 0x60u, "FFLStoreData output");
    const FflStoreData Mii = ActDefaultMii(ActActiveMiiName());
    for (uint32_t I = 0; I < Mii.size(); ++I) Write8(Cpu->mem, Address + I, Mii[I]);
}

static void Initialize(CPUState* Cpu) {
    ++ActInitializeCount;
    Ret(Cpu) = 0u;
}

static void Finalize(CPUState* Cpu) {
    uint32_t Count = ActInitializeCount.load();
    while (Count && !ActInitializeCount.compare_exchange_weak(Count, Count - 1u)) {}
    Ret(Cpu) = 0u;
}

static void GetSlotNo(CPUState* Cpu) {
    Ret(Cpu) = 1u;
}
static void IsSlotOccupied(CPUState* Cpu) {
    Ret(Cpu) = IsSlotOccupied(Arg(Cpu, 0)) ? 1u : 0u;
}
static void IsNetworkAccount(CPUState* Cpu) {
    Ret(Cpu) = Online::GetOnlineConfig().Online ? 1u : 0u;
}
static void HasNfsAccount(CPUState* Cpu) {
    Ret(Cpu) = 1u;
}

static void GetPrincipalId(CPUState* Cpu) {
    Ret(Cpu) = Online::GetOnlineConfig().Online ? Online::GetLocalIdentity().Pid : 0u;
}

static void GetSimpleAddressId(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}

static void GetUuidEx(CPUState* Cpu) {
    const bool Common = static_cast<uint8_t>(Arg(Cpu, 1)) == 0xFFu;
    if (!Common && !IsSlotOccupied(Arg(Cpu, 1))) {
        Ret(Cpu) = ActResultAccountDoesNotExist;
        return;
    }

    const uint32_t Out = Arg(Cpu, 0);
    RequireGuestRange(Cpu, Out, 16u, "UUID output");
    static constexpr uint8_t Uuid[16] = {0x53, 0x50, 0x4C, 0x41, 0x54, 0x4F, 0x40, 0x4E,
                                         0x80, 0x43, 0x50, 0x4F, 0x52, 0x54, 0x30, 0x31};
    for (uint32_t I = 0; I < 16u; ++I) Write8(Cpu->mem, Out + I, Common && I == 15u ? 0u : Uuid[I]);
    Ret(Cpu) = 0u;
}

static void GetMii(CPUState* Cpu) {
    WriteMiiOutput(Cpu, Arg(Cpu, 0));
    Ret(Cpu) = 0u;
}

static void GetMiiEx(CPUState* Cpu) {
    if (!IsSlotOccupied(Arg(Cpu, 1))) {
        Ret(Cpu) = ActResultAccountDoesNotExist;
        return;
    }
    WriteMiiOutput(Cpu, Arg(Cpu, 0));
    Ret(Cpu) = 0u;
}

static void GetParentalControlSlotNoEx(CPUState* Cpu) {
    if (!IsSlotOccupied(Arg(Cpu, 1))) {
        Ret(Cpu) = ActResultAccountDoesNotExist;
        return;
    }
    RequireGuestRange(Cpu, Arg(Cpu, 0), 1u, "parental slot output");
    Write8(Cpu->mem, Arg(Cpu, 0), 1u);
    Ret(Cpu) = 0u;
}

static void GetMiiName(CPUState* Cpu) {
    const uint32_t Out = Arg(Cpu, 0);
    const std::u16string Name = ActActiveMiiName();
    RequireGuestRange(Cpu, Out, (Name.size() + 1u) * 2u, "Mii name output");
    for (size_t I = 0; I < Name.size(); ++I) {
        Write16(Cpu->mem, Out + static_cast<uint32_t>(I * 2u), static_cast<uint16_t>(Name[I]));
    }
    Write16(Cpu->mem, Out + static_cast<uint32_t>(Name.size() * 2u), 0u);
    Ret(Cpu) = 0u;
}

static void GetCountry(CPUState* Cpu) {
    const uint32_t Out = Arg(Cpu, 0);
    RequireGuestRange(Cpu, Out, sizeof(ActCountryCode), "country output");
    for (uint32_t I = 0; I < sizeof(ActCountryCode); ++I) {
        Write8(Cpu->mem, Out + I, static_cast<uint8_t>(ActCountryCode[I]));
    }
    Ret(Cpu) = 0u;
}

static void GetAccountId(CPUState* Cpu) {
    char Id[17] = {};
    if (Online::GetOnlineConfig().Online) std::snprintf(Id, sizeof(Id), "rb%08x", Online::GetLocalIdentity().Pid);
    const size_t Length = std::strlen(Id);
    RequireGuestRange(Cpu, Arg(Cpu, 0), Length + 1u, "account id output");
    for (size_t I = 0; I <= Length; ++I) {
        Write8(Cpu->mem, Arg(Cpu, 0) + static_cast<uint32_t>(I), static_cast<uint8_t>(Id[I]));
    }
    Ret(Cpu) = 0u;
}

static void AcquireNexServiceToken(CPUState* Cpu) {
    static const bool StubMode = [] {
        const char* Value = std::getenv("SPLATPORT_NEX_TOKEN");
        return Value && std::string_view(Value) == "stub";
    }();
    if (StubMode) return;

    const Online::OnlineConfig Cfg = Online::GetOnlineConfig();
    if (!Cfg.Online) {
        Ret(Cpu) = ActResultNexUnavailable;
        return;
    }

    const uint32_t Out = Arg(Cpu, 0);
    const uint32_t GameServer = Arg(Cpu, 1);
    RequireGuestRange(Cpu, Out, Online::NexTokenSize, "NEX token output");
    const Online::Identity& Id = Online::GetLocalIdentity();
    uint8_t Buffer[Online::NexTokenSize]{};

    if (Cfg.Account) {
        Online::NexToken Nex;
        std::string Error;
        if (!Online::FetchAccountNexToken(Cfg.AccountUrl, GameServer, Id.Pid, Id.Password, Nex, Error)) {
            Utils::TraceLog(Utils::LogLevel::Warning, "nn_act", "nex token account FAILED: %s", Error.c_str());
            Ret(Cpu) = ActResultNexUnavailable;
            return;
        }
        Online::FillNexToken(Buffer, Nex.Token, Nex.NexPassword, Nex.Host, Nex.Port);
        Utils::TraceLog(Utils::LogLevel::Info, "nn_act", "nex token account game_server=%08x pid=%08x -> %s:%u",
                        GameServer, Id.Pid, Nex.Host.c_str(), Nex.Port);
    } else {
        char Token[48]{};
        std::snprintf(Token, sizeof(Token), "rbrew1:%08x:%08x", Id.Pid, GameServer);
        Online::FillNexToken(Buffer, Token, Id.Password, Cfg.Host, Cfg.Port);
        Utils::TraceLog(Utils::LogLevel::Info, "nn_act", "nex token game_server=%08x pid=%08x -> %s:%u", GameServer,
                        Id.Pid, Cfg.Host.c_str(), Cfg.Port);
    }

    for (uint32_t I = 0; I < Online::NexTokenSize; ++I) Write8(Cpu->mem, Out + I, Buffer[I]);
    Ret(Cpu) = 0u;
}

void ActResetForTests() {
    ActInitializeCount = 0u;
}

void RegisterNnAct(CPUState* Cpu) {
#ifdef ADDR_GetUuidEx__Q2_2nn3actFP7ACTUuidUc
    if (Online::GetOnlineConfig().Online) OsRegister(Cpu, ADDR_GetUuidEx__Q2_2nn3actFP7ACTUuidUc, GetUuidEx);
#endif
#ifdef ADDR_Initialize__Q2_2nn3actFv
    OsRegister(Cpu, ADDR_Initialize__Q2_2nn3actFv, Initialize);
#endif
#ifdef ADDR_Finalize__Q2_2nn3actFv
    OsRegister(Cpu, ADDR_Finalize__Q2_2nn3actFv, Finalize);
#endif
#ifdef ADDR_GetSlotNo__Q2_2nn3actFv
    OsRegister(Cpu, ADDR_GetSlotNo__Q2_2nn3actFv, GetSlotNo);
#endif
#ifdef ADDR_IsSlotOccupied__Q2_2nn3actFUc
    OsRegister(Cpu, ADDR_IsSlotOccupied__Q2_2nn3actFUc, IsSlotOccupied);
#endif
#ifdef ADDR_IsNetworkAccount__Q2_2nn3actFv
    OsRegister(Cpu, ADDR_IsNetworkAccount__Q2_2nn3actFv, IsNetworkAccount);
#endif
#ifdef ADDR_HasNfsAccount__Q2_2nn3actFv
    OsRegister(Cpu, ADDR_HasNfsAccount__Q2_2nn3actFv, HasNfsAccount);
#endif
#ifdef ADDR_GetPrincipalId__Q2_2nn3actFv
    OsRegister(Cpu, ADDR_GetPrincipalId__Q2_2nn3actFv, GetPrincipalId);
#endif
#ifdef ADDR_GetSimpleAddressId__Q2_2nn3actFv
    OsRegister(Cpu, ADDR_GetSimpleAddressId__Q2_2nn3actFv, GetSimpleAddressId);
#endif
#ifdef ADDR_GetMii__Q2_2nn3actFP12FFLStoreData
    OsRegister(Cpu, ADDR_GetMii__Q2_2nn3actFP12FFLStoreData, GetMii);
#endif
#ifdef ADDR_GetMiiEx__Q2_2nn3actFP12FFLStoreDataUc
    OsRegister(Cpu, ADDR_GetMiiEx__Q2_2nn3actFP12FFLStoreDataUc, GetMiiEx);
#endif
#ifdef ADDR_GetMiiName__Q2_2nn3actFPw
    OsRegister(Cpu, ADDR_GetMiiName__Q2_2nn3actFPw, GetMiiName);
#endif
#ifdef ADDR_GetCountry__Q2_2nn3actFPc
    OsRegister(Cpu, ADDR_GetCountry__Q2_2nn3actFPc, GetCountry);
#endif
#ifdef ADDR_GetAccountId__Q2_2nn3actFPc
    OsRegister(Cpu, ADDR_GetAccountId__Q2_2nn3actFPc, GetAccountId);
#endif
#ifdef ADDR_GetParentalControlSlotNoEx__Q2_2nn3actFPUcUc
    OsRegister(Cpu, ADDR_GetParentalControlSlotNoEx__Q2_2nn3actFPUcUc, GetParentalControlSlotNoEx);
#endif
#ifdef ADDR_AcquireNexServiceToken__Q2_2nn3actFP26ACTNexAuthenticationResultUi
    OsRegister(Cpu, ADDR_AcquireNexServiceToken__Q2_2nn3actFP26ACTNexAuthenticationResultUi, AcquireNexServiceToken);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe
