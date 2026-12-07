#pragma once

#include "Cafe/SndCore.hpp"
#include "Core/OsCommon.hpp"
#include "Gx2/Perf.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>

namespace SplatPortEngine::Runtime::Cafe::SndCoreDetail {

enum class VoiceFormat : uint32_t {
    Adpcm = 0x00u,
    Pcm16 = 0x0Au,
    Pcm8 = 0x19u,
};

inline constexpr uint32_t AxVoiceStateStopped = 0u;
inline constexpr uint32_t AxVoiceStateRunning = 1u;

inline constexpr uint32_t AxVoiceCount = 96u;
inline constexpr uint32_t AxVoiceHandleStride = 0x80u;
inline constexpr uint32_t AxSampleRate = 32000u;
inline constexpr uint32_t AxFrameSamples = 96u;

struct AxVoiceState {
    std::atomic<bool> Active{false};
    std::atomic<bool> Playing{false};
    bool Reserved{false};

    uint32_t Format{0};
    uint32_t PcmAddr{0};
    uint32_t LoopOffs{0};
    uint32_t EndOffs{0};

    std::atomic<uint32_t> PosInt{0};
    float PosFrac{0.0f};

    float SrcRatio{1.0f};
    float Vol{1.0f};
    float VolDelta{0.0f};
    float MixL{0.0f};
    float MixR{0.0f};
    float MixDeltaL{0.0f};
    float MixDeltaR{0.0f};
    uint32_t Priority{0};
    uint32_t Callback{0};
    uint32_t UserContext{0};
    uint32_t LoopCount{0};
    uint32_t SrcType{1};
    uint32_t Type{0};
    float DeviceGain[3][4][6][4]{};
    float DeviceDelta[3][4][6][4]{};
    bool Loop{false};

    // Nintendo DSP ADPCM state.
    int16_t AdpcmCoefs[16]{};
    int16_t AdpcmHist1{0};
    int16_t AdpcmHist2{0};
    int16_t AdpcmLoopHist1{0};
    int16_t AdpcmLoopHist2{0};
    bool AdpcmCoefsValid{false};

    uint16_t AdpcmPredScale{0};
    uint16_t AdpcmLoopPredScale{0};
    float AdpcmSample{0.0f};
    bool AdpcmSampleValid{false};

    // Per-voice filters applied after sample-rate conversion, before volume.
    bool LpfOn{false};
    float LpfA0{1.0f};
    float LpfB0{0.0f};
    float LpfY1{0.0f};
    bool BiquadOn{false};
    float BqB0{1.0f};
    float BqB1{0.0f};
    float BqB2{0.0f};
    float BqA1{0.0f};
    float BqA2{0.0f};
    float BqX1{0.0f};
    float BqX2{0.0f};
    float BqY1{0.0f};
    float BqY2{0.0f};
};

struct AuxState {
    uint32_t Callback{0};
    uint32_t Context{0};
    float Volume{1.0f};
};

AxVoiceState* VoicePool();
uint8_t*& GuestMemory();
uint64_t& GuestMemorySize();
uint32_t& VoiceBase();
uint32_t& DroppedVoices();
std::atomic<bool>& AxInited();
std::recursive_mutex& AudioMutex();
std::recursive_mutex& RenderAudioMutex();
std::mutex& CallbackMutex();
CPUState& CallbackCpu();
uint32_t& AudioStorage();
std::atomic<uint32_t>& AudioCore();

std::array<uint32_t, 64>& AppCallbacks();
std::array<uint32_t, 2>& FinalCallbacks();
uint32_t& ExceedCallback();
AuxState (&AuxStates())[3][4][3];

float (&DeviceOutput())[3][4][6][AxFrameSamples];
float (&AuxInput())[3][4][3][6][AxFrameSamples];
float (&AuxPrevious())[3][4][3][6][AxFrameSamples];

int VoiceIndex(uint32_t Handle);
uint32_t VoiceHandle(uint32_t Index);
bool AudioBytes(uint64_t Address, uint64_t Count);
void PublishVoice(unsigned Index);
void ResetVoice(unsigned Index);

uint32_t SampleAddress(const AxVoiceState& Voice, uint32_t Pos);
uint32_t NextOffset(const AxVoiceState& Voice, uint32_t Pos);
float DecodeAdpcm(const AxVoiceState& Voice, uint32_t Pos, int16_t& Hist1, int16_t& Hist2, uint16_t& Predictor);
float SampleAt(AxVoiceState& Voice);
float NextSample(AxVoiceState& Voice, float Current);
void AdvanceSample(AxVoiceState& Voice);

float ApplyVoiceFilters(AxVoiceState& Voice, float Sample);

int32_t MixPcm(float Sample);
void ResetCallbackState();
void ResetMixerState();
void RunAppFrameCallbacks();
void RunAuxCallbacks();
void RunFinalMixCallbacks(float* Output);
bool OpenAudioDevice();
void CloseAudioDevice();
void StartAudioRing();
void StopAudioRing();
void ReadAudioRing(float* Out, uint32_t Frames);
uint32_t AxAcquireVoice(CPUState* Cpu, uint32_t Priority, uint32_t Callback, uint32_t Context);

void RegisterDevice(CPUState* Cpu);
void RegisterCallbacks(CPUState* Cpu);
void RegisterVoices(CPUState* Cpu);
void RegisterVoiceOffsets(CPUState* Cpu);
void RegisterVoiceParams(CPUState* Cpu);
void RegisterAdpcm(CPUState* Cpu);
void RegisterFilters(CPUState* Cpu);
void RegisterRemote(CPUState* Cpu);

template <HostFunc Function> void AudioVoiceCall(CPUState* Cpu) {
    Renderer::Gx2::PerfScope Wait(Renderer::Gx2::PerfSlot::AudioVoiceWait);
    std::lock_guard Lock(AudioMutex());
    Wait.Stop();
    Function(Cpu);
}

} // namespace SplatPortEngine::Runtime::Cafe::SndCoreDetail
