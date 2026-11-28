#include "Addresses/SndCoreAddrs.hpp"
#include "Cafe/SndCore/SndCoreDetail.hpp"
#include "Core/Dispatch.hpp"
#include "Core/MemoryAccess.hpp"

#include <algorithm>
#include <cstring>

namespace SplatPortEngine::Runtime::Cafe::SndCoreDetail {

static AxVoiceState VoicePoolStorage[AxVoiceCount];
static uint8_t* MemPtr = nullptr;
static uint64_t MemSize = 0;
static uint32_t VoiceBaseAddr = 0;
static uint32_t DroppedVoiceCount = 0;
static std::recursive_mutex VoiceAudioMutex;

AxVoiceState* VoicePool() {
    return VoicePoolStorage;
}
uint8_t*& GuestMemory() {
    return MemPtr;
}
uint64_t& GuestMemorySize() {
    return MemSize;
}
uint32_t& VoiceBase() {
    return VoiceBaseAddr;
}
uint32_t& DroppedVoices() {
    return DroppedVoiceCount;
}
std::recursive_mutex& AudioMutex() {
    return VoiceAudioMutex;
}

int VoiceIndex(uint32_t Handle) {
    if (!VoiceBaseAddr || Handle < VoiceBaseAddr || (Handle - VoiceBaseAddr) % AxVoiceHandleStride) return -1;
    const uint32_t Index = (Handle - VoiceBaseAddr) / AxVoiceHandleStride;
    return Index < AxVoiceCount ? static_cast<int>(Index) : -1;
}

uint32_t VoiceHandle(uint32_t Index) {
    return VoiceBaseAddr + Index * AxVoiceHandleStride;
}

bool AudioBytes(uint64_t Address, uint64_t Count) {
    return Address <= MemSize && Count <= MemSize - Address &&
           MemoryAccessible(MemPtr, static_cast<uint32_t>(Address), Count);
}

void PublishVoice(unsigned Index) {
    auto& Voice = VoicePoolStorage[Index];
    const uint32_t Handle = VoiceHandle(Index);
    Write32(MemPtr, Handle + 4u, Voice.Playing.load() ? 1u : 0u);
    Write16(MemPtr, Handle + 0x34u, static_cast<uint16_t>(Voice.Format));
    Write16(MemPtr, Handle + 0x36u, Voice.Loop ? 1u : 0u);
    Write32(MemPtr, Handle + 0x38u, Voice.LoopOffs);
    Write32(MemPtr, Handle + 0x3Cu, Voice.EndOffs);
    Write32(MemPtr, Handle + 0x40u, Voice.PosInt.load());
    Write32(MemPtr, Handle + 0x44u, Voice.PcmAddr);
}

void ResetVoice(unsigned Index) {
    auto& Voice = VoicePoolStorage[Index];
    Voice.Playing = false;
    Voice.Format = 0;
    Voice.PcmAddr = 0;
    Voice.LoopOffs = 0;
    Voice.EndOffs = 0;
    Voice.PosInt = 0;
    Voice.PosFrac = 0.0f;
    Voice.SrcRatio = 1.0f;
    Voice.SrcType = 1;
    Voice.Type = 0;
    Voice.Vol = 1.0f;
    Voice.VolDelta = 0.0f;
    Voice.MixL = Voice.MixR = 0.0f;
    Voice.MixDeltaL = Voice.MixDeltaR = 0.0f;
    Voice.Loop = false;
    Voice.LoopCount = 0;
    Voice.AdpcmSampleValid = false;
    Voice.AdpcmCoefsValid = false;
    std::memset(Voice.DeviceGain, 0, sizeof(Voice.DeviceGain));
    std::memset(Voice.DeviceDelta, 0, sizeof(Voice.DeviceDelta));
    std::fill_n(Voice.AdpcmCoefs, 16, int16_t(0));
    Voice.AdpcmHist1 = Voice.AdpcmHist2 = Voice.AdpcmLoopHist1 = Voice.AdpcmLoopHist2 = 0;
    Voice.AdpcmPredScale = Voice.AdpcmLoopPredScale = 0;
    Voice.LpfOn = false;
    Voice.LpfA0 = 1.0f;
    Voice.LpfB0 = 0.0f;
    Voice.LpfY1 = 0.0f;
    Voice.BiquadOn = false;
    Voice.BqB0 = 1.0f;
    Voice.BqB1 = Voice.BqB2 = Voice.BqA1 = Voice.BqA2 = 0.0f;
    Voice.BqX1 = Voice.BqX2 = Voice.BqY1 = Voice.BqY2 = 0.0f;

    std::memset(MemPtr + VoiceHandle(Index), 0, AxVoiceHandleStride);
    Write32(MemPtr, VoiceHandle(Index), Index);
}

uint32_t AxAcquireVoice(CPUState* Cpu, uint32_t Priority, uint32_t Callback, uint32_t Context) {
    std::unique_lock VoiceLock(VoiceAudioMutex);
    int Index = -1;
    for (unsigned I = 0; I < AxVoiceCount; ++I) {
        if (!VoicePoolStorage[I].Active.load() && !VoicePoolStorage[I].Reserved) {
            Index = static_cast<int>(I);
            break;
        }
    }

    if (Index < 0) {
        for (unsigned I = 0; I < AxVoiceCount; ++I) {
            if (!VoicePoolStorage[I].Reserved && VoicePoolStorage[I].Priority < Priority &&
                (Index < 0 || VoicePoolStorage[I].Priority < VoicePoolStorage[Index].Priority)) {
                Index = static_cast<int>(I);
            }
        }
        if (Index < 0) return 0u;

        auto& Previous = VoicePoolStorage[Index];
        ++DroppedVoiceCount;
        if (Previous.Callback) {
            const uint32_t DisplacedCallback = Previous.Callback;
            const uint32_t DisplacedContext = Previous.UserContext;
            Previous.Reserved = true;
            Previous.Playing = false;
            Write32(MemPtr, VoiceHandle(static_cast<unsigned>(Index)) + 4u, 0u);

            const uint32_t SavedA = Cpu->r[3];
            const uint32_t SavedB = Cpu->r[4];
            const uint32_t SavedC = Cpu->r[5];
            const uint32_t SavedLr = Cpu->lr;
            Cpu->r[3] = VoiceHandle(static_cast<unsigned>(Index));
            Cpu->r[4] = DisplacedContext;
            Cpu->r[5] = 0u;

            VoiceLock.unlock();
            try {
                Dispatch(Cpu, DisplacedCallback);
            } catch (...) {
                VoiceLock.lock();
                Previous.Reserved = false;
                throw;
            }
            VoiceLock.lock();
            Previous.Reserved = false;
            Cpu->r[3] = SavedA;
            Cpu->r[4] = SavedB;
            Cpu->r[5] = SavedC;
            Cpu->lr = SavedLr;
        }
    }

    ResetVoice(static_cast<unsigned>(Index));
    auto& Voice = VoicePoolStorage[Index];
    Voice.Active = true;
    Voice.Priority = Priority;
    Voice.Callback = Callback;
    Voice.UserContext = Context;

    const uint32_t Handle = VoiceHandle(static_cast<unsigned>(Index));
    Write32(MemPtr, Handle + 0x1Cu, Priority);
    Write32(MemPtr, Handle + 0x24u, Context);
    Write32(MemPtr, Handle + 0x48u, Callback);
    return Handle;
}

} // namespace SplatPortEngine::Runtime::Cafe::SndCoreDetail
