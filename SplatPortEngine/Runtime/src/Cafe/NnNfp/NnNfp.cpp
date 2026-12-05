#include "Addresses/StubsAddrs.hpp"
#include "Cafe/NnNfp.hpp"
#include "Core/MemoryAccess.hpp"
#include "Core/OsCommon.hpp"
#include "Utils.hpp"

#include <array>
#include <atomic>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>

namespace SplatPortEngine::Runtime::Cafe {

static std::mutex NfpLock;
static bool NfpInitialized = false;
static bool NfpDetecting = false;
static bool NfpMounted = false;
static std::optional<NfpTag> NfpCurrentTag;
static std::atomic<bool> NfpSearchStarted{false};
static NfpState NfpReportedState = NfpState::Uninitialized;

static NfpState NfpStateLocked() {
    if (!NfpInitialized) return NfpState::Uninitialized;
    if (NfpMounted && NfpCurrentTag) return NfpState::Mounted;
    if (NfpDetecting) return NfpCurrentTag ? NfpState::Found : NfpState::Searching;
    return NfpState::Initialized;
}

static void RequireGuestRange(const CPUState* Cpu, uint32_t Address, uint32_t Length, const char* What) {
    if (!Address || uint64_t(Address) + Length > Cpu->guest_memory_size ||
        !MemoryAccessible(Cpu->mem, Address, Length)) {
        throw std::runtime_error(std::string("nn::nfp ") + What + " is outside accessible guest memory");
    }
}

template <size_t N>
static void WriteGuestBytes(CPUState* Cpu, uint32_t Address, const std::array<uint8_t, N>& Data, const char* What) {
    RequireGuestRange(Cpu, Address, static_cast<uint32_t>(N), What);
    for (uint32_t I = 0; I < N; ++I) Write8(Cpu->mem, Address + I, Data[I]);
}

static void Initialize(CPUState* Cpu) {
    std::lock_guard Lock(NfpLock);
    NfpInitialized = true;
    NfpDetecting = false;
    NfpMounted = false;
    NfpCurrentTag.reset();
    Utils::TraceLog(Utils::LogLevel::Info, "nn_nfp", "Initialize");
    Ret(Cpu) = 0u;
}

static void GetNfpState(CPUState* Cpu) {
    std::lock_guard Lock(NfpLock);
    const NfpState Now = NfpStateLocked();
    if (Now != NfpReportedState) {
        Utils::TraceLog(Utils::LogLevel::Info, "nn_nfp", "state %u", static_cast<unsigned>(Now));
        NfpReportedState = Now;
    }
    Ret(Cpu) = static_cast<uint32_t>(Now);
}

static void StartDetection(CPUState* Cpu) {
    std::lock_guard Lock(NfpLock);
    if (!NfpInitialized) {
        Ret(Cpu) = NfpResultInvalidState;
        return;
    }
    NfpDetecting = true;
    NfpMounted = false;
    NfpCurrentTag.reset();
    NfpSearchStarted.store(true, std::memory_order_relaxed);
    Utils::TraceLog(Utils::LogLevel::Info, "nn_nfp", "StartDetection");
    Ret(Cpu) = 0u;
}

static void StopDetection(CPUState* Cpu) {
    std::lock_guard Lock(NfpLock);
    Utils::TraceLog(Utils::LogLevel::Info, "nn_nfp", "StopDetection");
    NfpDetecting = false;
    NfpMounted = false;
    NfpCurrentTag.reset();
    Ret(Cpu) = 0u;
}

static void GetTagInfo(CPUState* Cpu) {
    std::lock_guard Lock(NfpLock);
    if (!NfpCurrentTag) {
        Ret(Cpu) = NfpResultInvalidTag;
        return;
    }
    WriteGuestBytes(Cpu, Arg(Cpu, 0), NfpTagInfo(*NfpCurrentTag), "TagInfo output");
    Ret(Cpu) = 0u;
}

static void Mount(CPUState* Cpu) {
    std::lock_guard Lock(NfpLock);
    if (!NfpDetecting || !NfpCurrentTag) {
        Ret(Cpu) = NfpResultInvalidTag;
        return;
    }
    NfpMounted = true;
    Utils::TraceLog(Utils::LogLevel::Info, "nn_nfp", "Mount");
    Ret(Cpu) = 0u;
}

static void GetNfpCommonInfo(CPUState* Cpu) {
    std::lock_guard Lock(NfpLock);
    if (NfpStateLocked() != NfpState::Mounted) {
        Ret(Cpu) = NfpResultInvalidState;
        return;
    }
    WriteGuestBytes(Cpu, Arg(Cpu, 0), NfpCommonInfo(*NfpCurrentTag), "CommonInfo output");
    Utils::TraceLog(Utils::LogLevel::Info, "nn_nfp", "GetNfpCommonInfo");
    Ret(Cpu) = 0u;
}

static void GetNfpRegisterInfo(CPUState* Cpu) {
    std::lock_guard Lock(NfpLock);
    if (NfpStateLocked() != NfpState::Mounted) {
        Ret(Cpu) = NfpResultInvalidState;
        return;
    }
    WriteGuestBytes(Cpu, Arg(Cpu, 0), NfpRegisterInfo(*NfpCurrentTag), "RegisterInfo output");
    Utils::TraceLog(Utils::LogLevel::Info, "nn_nfp", "GetNfpRegisterInfo");
    Ret(Cpu) = 0u;
}

static void GetErrorCode(CPUState* Cpu) {
    RequireGuestRange(Cpu, Arg(Cpu, 0), 4u, "Result input");
    Ret(Cpu) = NfpErrorCode(Read32(Cpu->mem, Arg(Cpu, 0)));
}

static void InitializeAmiiboSettingsArgsIn(CPUState* Cpu) {
    WriteGuestBytes(Cpu, Arg(Cpu, 0), std::array<uint8_t, NfpSettingsArgsInSize>{}, "AmiiboSettingsArgsIn");
    Ret(Cpu) = 0u;
}

static void SwitchToAmiiboSettings(CPUState* Cpu) {
    Utils::TraceLog(Utils::LogLevel::Info, "nn_nfp", "SwitchToAmiiboSettings");
    Ret(Cpu) = NfpResultSystemError;
}

NfpState NfpGetState() {
    std::lock_guard Lock(NfpLock);
    return NfpStateLocked();
}

bool NfpIsSearching() {
    return NfpGetState() == NfpState::Searching;
}

bool NfpConsumeSearchStarted() {
    return NfpSearchStarted.load(std::memory_order_relaxed) &&
           NfpSearchStarted.exchange(false, std::memory_order_relaxed);
}

bool NfpTouch(const NfpTag& Tag) {
    std::lock_guard Lock(NfpLock);
    if (NfpStateLocked() != NfpState::Searching) {
        Utils::TraceLog(Utils::LogLevel::Info, "nn_nfp", "touch refused");
        return false;
    }
    NfpCurrentTag = Tag;
    Utils::TraceLog(Utils::LogLevel::Info, "nn_nfp", "touch %02X%02X%02X%02X %02X%02X%02X%02X", Tag.Id[0], Tag.Id[1],
                    Tag.Id[2], Tag.Id[3], Tag.Id[4], Tag.Id[5], Tag.Id[6], Tag.Id[7]);
    return true;
}

void NfpResetForTests() {
    std::lock_guard Lock(NfpLock);
    NfpInitialized = false;
    NfpDetecting = false;
    NfpMounted = false;
    NfpCurrentTag.reset();
    NfpSearchStarted = false;
    NfpReportedState = NfpState::Uninitialized;
}

void RegisterNnNfp(CPUState* Cpu) {
#ifdef ADDR_Initialize__Q2_2nn3nfpFv
    OsRegister(Cpu, ADDR_Initialize__Q2_2nn3nfpFv, Initialize);
#endif
#ifdef ADDR_GetNfpState__Q2_2nn3nfpFv
    OsRegister(Cpu, ADDR_GetNfpState__Q2_2nn3nfpFv, GetNfpState);
#endif
#ifdef ADDR_StartDetection__Q2_2nn3nfpFv
    OsRegister(Cpu, ADDR_StartDetection__Q2_2nn3nfpFv, StartDetection);
#endif
#ifdef ADDR_StopDetection__Q2_2nn3nfpFv
    OsRegister(Cpu, ADDR_StopDetection__Q2_2nn3nfpFv, StopDetection);
#endif
#ifdef ADDR_GetTagInfo__Q2_2nn3nfpFPQ3_2nn3nfp7TagInfo
    OsRegister(Cpu, ADDR_GetTagInfo__Q2_2nn3nfpFPQ3_2nn3nfp7TagInfo, GetTagInfo);
#endif
#ifdef ADDR_Mount__Q2_2nn3nfpFv
    OsRegister(Cpu, ADDR_Mount__Q2_2nn3nfpFv, Mount);
#endif
#ifdef ADDR_GetNfpCommonInfo__Q2_2nn3nfpFPQ3_2nn3nfp10CommonInfo
    OsRegister(Cpu, ADDR_GetNfpCommonInfo__Q2_2nn3nfpFPQ3_2nn3nfp10CommonInfo, GetNfpCommonInfo);
#endif
#ifdef ADDR_GetNfpRegisterInfo__Q2_2nn3nfpFPQ3_2nn3nfp12RegisterInfo
    OsRegister(Cpu, ADDR_GetNfpRegisterInfo__Q2_2nn3nfpFPQ3_2nn3nfp12RegisterInfo, GetNfpRegisterInfo);
#endif
#ifdef ADDR_GetErrorCode__Q2_2nn3nfpFRCQ2_2nn6Result
    OsRegister(Cpu, ADDR_GetErrorCode__Q2_2nn3nfpFRCQ2_2nn6Result, GetErrorCode);
#endif
#ifdef ADDR_InitializeAmiiboSettingsArgsIn__Q2_2nn3nfpFPQ3_2nn3nfp20AmiiboSettingsArgsIn
    OsRegister(Cpu, ADDR_InitializeAmiiboSettingsArgsIn__Q2_2nn3nfpFPQ3_2nn3nfp20AmiiboSettingsArgsIn,
               InitializeAmiiboSettingsArgsIn);
#endif
#ifdef ADDR_SwitchToAmiiboSettings__Q2_2nn3nfpFRCQ3_2nn3nfp20AmiiboSettingsArgsInPCcUi
    OsRegister(Cpu, ADDR_SwitchToAmiiboSettings__Q2_2nn3nfpFRCQ3_2nn3nfp20AmiiboSettingsArgsInPCcUi,
               SwitchToAmiiboSettings);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe
