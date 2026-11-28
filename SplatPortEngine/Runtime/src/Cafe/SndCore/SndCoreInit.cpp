#include "Addresses/SndCoreAddrs.hpp"
#include "Cafe/CoreInit.hpp"
#include "Cafe/SndCore/SndCoreDetail.hpp"
#include "Core/MemoryAccess.hpp"
#include "Utils.hpp"

#include <cstdlib>
#include <stdexcept>

namespace SplatPortEngine::Runtime::Cafe {
namespace SndCoreDetail {

static std::atomic<bool> AxInitedFlag{false};
static std::recursive_mutex RenderMutex;
static CPUState CallbackCpuState{};
static uint32_t AudioStorageAddr = 0;
static std::atomic<uint32_t> AudioCoreId{1};

std::atomic<bool>& AxInited() {
    return AxInitedFlag;
}
std::recursive_mutex& RenderAudioMutex() {
    return RenderMutex;
}
CPUState& CallbackCpu() {
    return CallbackCpuState;
}
uint32_t& AudioStorage() {
    return AudioStorageAddr;
}
std::atomic<uint32_t>& AudioCore() {
    return AudioCoreId;
}

static void AXInit(CPUState* Cpu) {
    if (AxInitedFlag.load()) return;

    static bool ShutdownRegistered = false;
    if (!ShutdownRegistered) {
        std::atexit(SndCoreShutdown);
        ShutdownRegistered = true;
    }

    GuestMemory() = Cpu->mem;
    GuestMemorySize() = Cpu->guest_memory_size;
    AudioStorageAddr = CoreInitAllocSystemBlock(0x18000u);
    if (!AudioStorageAddr) throw std::runtime_error("AX callback storage allocation failed");

    VoiceBase() = AudioStorageAddr + 0x5000u;
    DroppedVoices() = 0u;
    if (!AudioBytes(VoiceBase(), AxVoiceCount * AxVoiceHandleStride))
        throw std::runtime_error("AX voice storage exceeds guest arena");

    CallbackCpuState = *Cpu;
    AudioCoreId.store(CurrentCore());
    CallbackCpuState.r[1] = (AudioStorageAddr + 0x18000u - 16u) & ~15u;
    Write32(GuestMemory(), CallbackCpuState.r[1], 0u);
    Write32(GuestMemory(), AudioStorageAddr + 0x10u, 2u); // Native audio thread running.

    ResetCallbackState();
    ResetMixerState();

    AxVoiceState* Voices = VoicePool();
    for (uint32_t I = 0; I < AxVoiceCount; ++I) {
        Voices[I].Active.store(false);
        Voices[I].Playing.store(false);
    }
    AxInitedFlag.store(true);

#ifdef SPLATPORT_HAVE_MINIAUDIO
    OpenAudioDevice();
#else
    Utils::TraceLog(Utils::LogLevel::Info, "snd_core",
                    "AXInit: no audio back-end (build with SPLATPORT_HAVE_MINIAUDIO)");
#endif
}

static void AXQuit(CPUState* Cpu) {
    (void)Cpu;
    SndCoreShutdown();
}

void RegisterDevice(CPUState* Cpu) {
#ifdef ADDR_AXInit
    OsRegister(Cpu, ADDR_AXInit, AXInit);
#endif
#ifdef ADDR_AXQuit
    OsRegister(Cpu, ADDR_AXQuit, AXQuit);
#endif
}

} // namespace SndCoreDetail

void SndCoreShutdown() {
#ifdef SPLATPORT_HAVE_MINIAUDIO
    SndCoreDetail::CloseAudioDevice();
#endif
    std::lock_guard RenderLock(SndCoreDetail::RenderAudioMutex());
    std::lock_guard VoiceLock(SndCoreDetail::AudioMutex());
    SndCoreDetail::AxInited().store(false);
}

} // namespace SplatPortEngine::Runtime::Cafe
