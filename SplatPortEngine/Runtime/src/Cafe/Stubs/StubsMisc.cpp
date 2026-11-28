#include "Addresses/StubsAddrs.hpp"
#include "Cafe/Stubs.hpp"
#include "Core/MemoryAccess.hpp"
#include "Core/OsCommon.hpp"
#include "Online/OnlineIdentity.hpp"

#include <cstring>
#include <stdexcept>

namespace SplatPortEngine::Runtime {

void Stub(CPUState* Cpu) {
    (void)Cpu;
}

namespace Cafe {

// nn_olv stubs (Miiverse unavailable).
static void OLVInit(CPUState* Cpu) {
    Ret(Cpu) = static_cast<uint32_t>(-2146435072u);
}
static void OLVCalculatePostListParam(CPUState* Cpu) {
    Ret(Cpu) = static_cast<uint32_t>(-2146435072u);
}
static void OLVDownloadPostListParam(CPUState* Cpu) {
    Ret(Cpu) = static_cast<uint32_t>(-2146435072u);
}
static void OLVGetIsInitialized(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}

// nn_boss stubs.
static void BOSSInit(CPUState* Cpu) {
    Ret(Cpu) = static_cast<uint32_t>(-1);
}
static void BOSSGetStorageInfo(CPUState* Cpu) {
    Ret(Cpu) = static_cast<uint32_t>(-1);
}
static void BOSSGetTaskIdList(CPUState* Cpu) {
    Ret(Cpu) = static_cast<uint32_t>(-1);
}

static void BOSSDataNameCtor(CPUState* Cpu) {
    const uint32_t Self = Arg(Cpu, 0);
    if (!Self) throw std::runtime_error("nn::boss::DataName::DataName(nullptr): nn_boss allocator not implemented");
    if (!MemoryAccessible(Cpu->mem, Self, 0x20u)) {
        throw std::runtime_error("nn::boss::DataName::DataName: object outside guest memory");
    }
    std::memset(Cpu->mem + Self, 0, 0x20u);
    Ret(Cpu) = Self;
}

// nn_fp stubs.
static void FPInit(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}
static void FPIsInitialized(CPUState* Cpu) {
    Ret(Cpu) = 1u;
}
static void FPGetFriendList(CPUState* Cpu) {
    if (Arg(Cpu, 2)) Write32(Cpu->mem, Arg(Cpu, 2), 0u);
    Ret(Cpu) = 0u;
}
static void FPGetFriendCount(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}
static void FPIsOnlineOffline(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}
static void FPIsOnlineOnline(CPUState* Cpu) {
    Ret(Cpu) = 1u;
}
static void FPFinalize(CPUState* Cpu) {
    (void)Cpu;
}

// Completes login asynchronously on the caller stack frame so the loader never stalls.
static void FPLoginAsync(CPUState* Cpu) {
    const uint32_t Callback = Arg(Cpu, 0);
    const uint32_t UserParam = Arg(Cpu, 1);
    if (Callback) {
        CPUState Call = *Cpu;
        Call.r[1] = (Cpu->r[1] - 0x40u) & ~0xFu;
        const uint32_t ResultAddr = Call.r[1] + 0x10u;
        Write32(Cpu->mem, Call.r[1], Cpu->r[1]);
        Write32(Cpu->mem, ResultAddr, 0u);
        Call.r[3] = ResultAddr;
        Call.r[4] = UserParam;
        Dispatch(&Call, Callback);
    }
    Ret(Cpu) = 0u;
}

// sysapp stubs.
static void SYSRelaunchTitle(CPUState* Cpu) {
    (void)Cpu;
}
static void SYSGetTitleLoc(CPUState* Cpu) {
    if (Arg(Cpu, 0)) Write8(Cpu->mem, Arg(Cpu, 0), 0u);
}
static void SYSLaunchTitle(CPUState* Cpu) {
    (void)Cpu;
}
static void SYSLaunchMenu(CPUState* Cpu) {
    (void)Cpu;
}
static void SYSCheckTitleExists(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}

// mic stubs.
static void MICInit(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}
static void MICOpen(CPUState* Cpu) {
    Ret(Cpu) = static_cast<uint32_t>(-1);
}
static void MICClose(CPUState* Cpu) {
    (void)Cpu;
}

// nn_ac stubs.
static void ACInitialize(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}
static void ACConnect(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}
static void ACIsApplicationConnected(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}
static void ACGetStatus(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}

// nn_acp stubs.
static void ACPCheckTitleLaunchByTitleListType(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}
static void ACPGetTitleMetaXml(CPUState* Cpu) {
    Ret(Cpu) = static_cast<uint32_t>(-1);
}

// nn_ndm stubs.
static void NDMEnterExclusiveMode(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}
static void NDMExitExclusiveMode(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}
static void NDMGetCurrentState(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}

static void RegisterOnlineStubs(CPUState* Cpu) {
    RegisterZlibBridge(Cpu);
    RegisterBossLocal(Cpu);
    RegisterAcpNetworkTime(Cpu);
#ifdef ADDR_IsOnline__Q2_2nn2fpFv
    OsRegister(Cpu, ADDR_IsOnline__Q2_2nn2fpFv, FPIsOnlineOnline);
#endif
    RegisterFpLab(Cpu);
}

void RegisterStubs(CPUState* Cpu) {
    RegisterStubsSave(Cpu);
    RegisterStubsProcUi(Cpu);

#ifdef ADDR_LoginAsync__Q2_2nn2fpFPFQ2_2nn6ResultPv_vPv
    OsRegister(Cpu, ADDR_LoginAsync__Q2_2nn2fpFPFQ2_2nn6ResultPv_vPv, FPLoginAsync);
#endif
#ifdef ADDR___ct__Q3_2nn4boss8DataNameFv
    OsRegister(Cpu, ADDR___ct__Q3_2nn4boss8DataNameFv, BOSSDataNameCtor);
#endif
#ifdef ADDR_SYSRelaunchTitle
    OsRegister(Cpu, ADDR_SYSRelaunchTitle, SYSRelaunchTitle);
#endif
#ifdef ADDR_SYSLaunchMenu
    OsRegister(Cpu, ADDR_SYSLaunchMenu, SYSLaunchMenu);
#endif
#ifdef ADDR_MICInit
    OsRegister(Cpu, ADDR_MICInit, MICInit);
#endif
#ifdef ADDR_MICOpen
    OsRegister(Cpu, ADDR_MICOpen, MICOpen);
#endif
#ifdef ADDR_MICClose
    OsRegister(Cpu, ADDR_MICClose, MICClose);
#endif

    // Suppress unused stub helpers that may become active on other manifests.
    (void)OLVInit;
    (void)OLVCalculatePostListParam;
    (void)OLVDownloadPostListParam;
    (void)OLVGetIsInitialized;
    (void)BOSSInit;
    (void)BOSSGetStorageInfo;
    (void)BOSSGetTaskIdList;
    (void)FPInit;
    (void)FPIsInitialized;
    (void)FPGetFriendList;
    (void)FPGetFriendCount;
    (void)FPIsOnlineOffline;
    (void)FPFinalize;
    (void)SYSGetTitleLoc;
    (void)SYSLaunchTitle;
    (void)SYSCheckTitleExists;
    (void)ACInitialize;
    (void)ACConnect;
    (void)ACIsApplicationConnected;
    (void)ACGetStatus;
    (void)ACPCheckTitleLaunchByTitleListType;
    (void)ACPGetTitleMetaXml;
    (void)NDMEnterExclusiveMode;
    (void)NDMExitExclusiveMode;
    (void)NDMGetCurrentState;

    if (Online::GetOnlineConfig().Online) RegisterOnlineStubs(Cpu);
}

} // namespace Cafe

} // namespace SplatPortEngine::Runtime
