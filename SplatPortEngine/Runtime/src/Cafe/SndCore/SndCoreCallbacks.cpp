#include "Addresses/SndCoreAddrs.hpp"
#include "Cafe/SndCore/SndCoreDetail.hpp"
#include "Core/Dispatch.hpp"
#include "Core/MemoryAccess.hpp"

#include <algorithm>

namespace SplatPortEngine::Runtime::Cafe::SndCoreDetail {

static std::mutex CallbackStateMutex;
static std::array<uint32_t, 64> AppCallbackList{};
static std::array<uint32_t, 2> FinalCallbackList{};
static uint32_t ExceedCallbackAddr = 0;
static AuxState AuxStateTable[3][4][3]{};

std::mutex& CallbackMutex() {
    return CallbackStateMutex;
}
std::array<uint32_t, 64>& AppCallbacks() {
    return AppCallbackList;
}
std::array<uint32_t, 2>& FinalCallbacks() {
    return FinalCallbackList;
}
uint32_t& ExceedCallback() {
    return ExceedCallbackAddr;
}
AuxState (&AuxStates())[3][4][3] {
    return AuxStateTable;
}

void ResetCallbackState() {
    AppCallbackList.fill(0u);
    FinalCallbackList.fill(0u);
    ExceedCallbackAddr = 0u;
    for (auto& Device : AuxStateTable) {
        for (auto& Id : Device) {
            for (auto& Bus : Id) Bus = AuxState{};
        }
    }
}

void RunAppFrameCallbacks() {
    CPUState& Cpu = CallbackCpu();
    for (unsigned I = 0; I < AppCallbackList.size(); ++I) {
        uint32_t Callback = 0;
        {
            std::lock_guard Lock(CallbackStateMutex);
            Callback = AppCallbackList[I];
        }
        if (Callback) {
            Cpu.lr = 0u;
            Dispatch(&Cpu, Callback);
        }
    }
}

static void AXRegisterAppFrameCallback(CPUState* Cpu) {
    const uint32_t Callback = Arg(Cpu, 0);
    if (!Callback) {
        Ret(Cpu) = static_cast<uint32_t>(-17);
        return;
    }

    std::unique_lock Lock(CallbackStateMutex, std::try_to_lock);
    if (!Lock.owns_lock()) {
        Ret(Cpu) = static_cast<uint32_t>(-14);
        return;
    }

    auto Slot = std::find(AppCallbackList.begin(), AppCallbackList.end(), 0u);
    if (Slot == AppCallbackList.end()) {
        Ret(Cpu) = static_cast<uint32_t>(-15);
        return;
    }
    *Slot = Callback;
    Ret(Cpu) = 0u;
}

static void AXDeregisterAppFrameCallback(CPUState* Cpu) {
    const uint32_t Callback = Arg(Cpu, 0);
    if (!Callback) {
        Ret(Cpu) = static_cast<uint32_t>(-17);
        return;
    }

    std::unique_lock Lock(CallbackStateMutex, std::try_to_lock);
    if (!Lock.owns_lock()) {
        Ret(Cpu) = static_cast<uint32_t>(-14);
        return;
    }

    auto Slot = std::find(AppCallbackList.begin(), AppCallbackList.end(), Callback);
    if (Slot == AppCallbackList.end()) {
        Ret(Cpu) = static_cast<uint32_t>(-16);
        return;
    }
    *Slot = 0u;
    Ret(Cpu) = 0u;
}

static void AXRegisterDeviceFinalMixCallback(CPUState* Cpu) {
    const uint32_t Device = Arg(Cpu, 0);
    const uint32_t Callback = Arg(Cpu, 1);
    std::lock_guard Lock(CallbackStateMutex);
    if (Device >= 2u) {
        Ret(Cpu) = static_cast<uint32_t>(-1);
        return;
    }
    FinalCallbackList[Device] = Callback;
    Ret(Cpu) = 0u;
}

static void AXGetDeviceFinalMixCallback(CPUState* Cpu) {
    const uint32_t Device = Arg(Cpu, 0);
    const uint32_t Out = Arg(Cpu, 1);
    std::lock_guard Lock(CallbackStateMutex);
    if (Device >= 2u) {
        Ret(Cpu) = static_cast<uint32_t>(-1);
        return;
    }
    Write32(Cpu->mem, Out, FinalCallbackList[Device]);
    Ret(Cpu) = 0u;
}

static void AXRegisterExceedCallback(CPUState* Cpu) {
    std::lock_guard Lock(CallbackStateMutex);
    ExceedCallbackAddr = Arg(Cpu, 0);
}

[[maybe_unused]] static void AXRegisterFrameCallback(CPUState* Cpu) {
    (void)Cpu;
}
[[maybe_unused]] static void AXDeregisterFrameCallback(CPUState* Cpu) {
    (void)Cpu;
}

static int AuxIndexError(uint32_t Device, uint32_t Id, uint32_t Bus) {
    if (Device > 2u) return -1;
    if (Id >= (Device == 0u ? 1u : Device == 1u ? 2u : 4u)) return -2;
    return Bus > 2u ? -5 : 0;
}

static void AXRegisterAuxCallback(CPUState* Cpu) {
    const uint32_t Device = Arg(Cpu, 0);
    const uint32_t Id = Arg(Cpu, 1);
    const uint32_t Bus = Arg(Cpu, 2);
    if (const int Error = AuxIndexError(Device, Id, Bus)) {
        Ret(Cpu) = static_cast<uint32_t>(Error);
        return;
    }

    std::lock_guard Lock(CallbackStateMutex);
    AuxStateTable[Device][Id][Bus].Callback = Arg(Cpu, 3);
    AuxStateTable[Device][Id][Bus].Context = Arg(Cpu, 4);
    Ret(Cpu) = 0u;
}

static void AXGetAuxCallback(CPUState* Cpu) {
    const uint32_t Device = Arg(Cpu, 0);
    const uint32_t Id = Arg(Cpu, 1);
    const uint32_t Bus = Arg(Cpu, 2);
    const uint32_t CallbackOut = Arg(Cpu, 3);
    const uint32_t ContextOut = Arg(Cpu, 4);
    if (const int Error = AuxIndexError(Device, Id, Bus)) {
        Ret(Cpu) = static_cast<uint32_t>(Error);
        return;
    }
    if (!CallbackOut || !ContextOut || !AudioBytes(CallbackOut, 4u) || !AudioBytes(ContextOut, 4u)) {
        Ret(Cpu) = static_cast<uint32_t>(-3);
        return;
    }

    std::lock_guard Lock(CallbackStateMutex);
    Write32(Cpu->mem, CallbackOut, AuxStateTable[Device][Id][Bus].Callback);
    Write32(Cpu->mem, ContextOut, AuxStateTable[Device][Id][Bus].Context);
    Ret(Cpu) = 0u;
}

static void AXSetAuxReturnVolume(CPUState* Cpu) {
    const uint32_t Device = Arg(Cpu, 0);
    const uint32_t Id = Arg(Cpu, 1);
    const uint32_t Bus = Arg(Cpu, 2);
    const uint32_t Volume = Arg(Cpu, 3);
    if (const int Error = AuxIndexError(Device, Id, Bus)) {
        Ret(Cpu) = static_cast<uint32_t>(Error);
        return;
    }

    std::lock_guard Lock(CallbackStateMutex);
    AuxStateTable[Device][Id][Bus].Volume = static_cast<float>(static_cast<uint16_t>(Volume)) / 32768.0f;
    Ret(Cpu) = 0u;
}

void RegisterCallbacks(CPUState* Cpu) {
#ifdef ADDR_AXRegisterAppFrameCallback
    OsRegister(Cpu, ADDR_AXRegisterAppFrameCallback, AXRegisterAppFrameCallback);
#endif
#ifdef ADDR_AXDeregisterAppFrameCallback
    OsRegister(Cpu, ADDR_AXDeregisterAppFrameCallback, AXDeregisterAppFrameCallback);
#endif
#ifdef ADDR_AXRegisterDeviceFinalMixCallback
    OsRegister(Cpu, ADDR_AXRegisterDeviceFinalMixCallback, AXRegisterDeviceFinalMixCallback);
#endif
#ifdef ADDR_AXGetDeviceFinalMixCallback
    OsRegister(Cpu, ADDR_AXGetDeviceFinalMixCallback, AXGetDeviceFinalMixCallback);
#endif
#ifdef ADDR_AXRegisterExceedCallback
    OsRegister(Cpu, ADDR_AXRegisterExceedCallback, AXRegisterExceedCallback);
#endif
#ifdef ADDR_AXRegisterFrameCallback
    OsRegister(Cpu, ADDR_AXRegisterFrameCallback, AXRegisterFrameCallback);
#endif
#ifdef ADDR_AXDeregisterFrameCallback
    OsRegister(Cpu, ADDR_AXDeregisterFrameCallback, AXDeregisterFrameCallback);
#endif
#ifdef ADDR_AXGetAuxCallback
    OsRegister(Cpu, ADDR_AXGetAuxCallback, AXGetAuxCallback);
#endif
#ifdef ADDR_AXRegisterAuxCallback
    OsRegister(Cpu, ADDR_AXRegisterAuxCallback, AudioVoiceCall<AXRegisterAuxCallback>);
#endif
#ifdef ADDR_AXSetAuxReturnVolume
    OsRegister(Cpu, ADDR_AXSetAuxReturnVolume, AudioVoiceCall<AXSetAuxReturnVolume>);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::SndCoreDetail
