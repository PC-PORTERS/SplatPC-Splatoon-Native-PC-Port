#include "Cafe/SndCore/SndCoreDetail.hpp"

#include <algorithm>
#include <climits>
#include <cstring>

namespace SplatPortEngine::Runtime::Cafe {
namespace SndCoreDetail {

static std::array<float, AxFrameSamples * 2> FrameOutputBuffer{};
static float DeviceOutputBuffer[3][4][6][AxFrameSamples]{};
static float AuxInputBuffer[3][4][3][6][AxFrameSamples]{};
static float AuxPreviousBuffer[3][4][3][6][AxFrameSamples]{};
static uint32_t FrameCursor = AxFrameSamples;

float (&DeviceOutput())[3][4][6][AxFrameSamples] {
    return DeviceOutputBuffer;
}
float (&AuxInput())[3][4][3][6][AxFrameSamples] {
    return AuxInputBuffer;
}
float (&AuxPrevious())[3][4][3][6][AxFrameSamples] {
    return AuxPreviousBuffer;
}

void ResetMixerState() {
    std::memset(AuxPreviousBuffer, 0, sizeof(AuxPreviousBuffer));
    FrameCursor = AxFrameSamples;
}

int32_t MixPcm(float Sample) {
    return static_cast<int32_t>(std::clamp(double(Sample) * 32768.0, double(INT32_MIN), double(INT32_MAX)));
}

static void MixVoices(float* Out, uint32_t Frames) {
    std::fill_n(Out, Frames * 2u, 0.0f);
    std::memset(DeviceOutputBuffer, 0, sizeof(DeviceOutputBuffer));
    std::memset(AuxInputBuffer, 0, sizeof(AuxInputBuffer));
    if (!GuestMemory()) return;

    struct Route {
        float* Output;
        float* Gain;
        float Delta;
    };

    AxVoiceState* Voices = VoicePool();
    for (unsigned Index = 0; Index < AxVoiceCount; ++Index) {
        auto& Voice = Voices[Index];
        if (!Voice.Active.load(std::memory_order_relaxed) || !Voice.Playing.load(std::memory_order_relaxed) ||
            !Voice.PcmAddr) {
            continue;
        }

        std::array<Route, 72> Routes{};
        unsigned RouteCount = 0;
        for (unsigned Device = 0; Device < 3u; ++Device) {
            const unsigned Count = Device == 0u ? 1u : Device == 1u ? 2u : 4u;
            const unsigned Channels = Device == 0u ? 6u : Device == 1u ? 4u : 1u;
            for (unsigned Id = 0; Id < Count; ++Id) {
                for (unsigned C = 0; C < Channels; ++C) {
                    for (unsigned Bus = 0; Bus < 4u; ++Bus) {
                        float& Gain = Voice.DeviceGain[Device][Id][C][Bus];
                        const float Delta = Voice.DeviceDelta[Device][Id][C][Bus];
                        if (Gain != 0.0f || Delta != 0.0f) {
                            Routes[RouteCount++] = {Bus ? AuxInputBuffer[Device][Id][Bus - 1u][C]
                                                        : DeviceOutputBuffer[Device][Id][C],
                                                    &Gain, Delta};
                        }
                    }
                }
            }
        }

        for (unsigned F = 0; F < Frames && Voice.Playing.load(std::memory_order_relaxed); ++F) {
            const float Current = SampleAt(Voice);
            const float Raw = (Voice.SrcType && Voice.PosFrac > 0.0f)
                                  ? Current + (NextSample(Voice, Current) - Current) * Voice.PosFrac
                                  : Current;
            const float Sample = ApplyVoiceFilters(Voice, Raw);

            for (unsigned R = 0; R < RouteCount; ++R) {
                auto& Entry = Routes[R];
                Entry.Output[F] += Sample * Voice.Vol * (*Entry.Gain);
                *Entry.Gain = std::clamp(*Entry.Gain + Entry.Delta, 0.0f, 65535.0f / 32768.0f);
            }

            Voice.Vol = std::clamp(Voice.Vol + Voice.VolDelta, 0.0f, 65535.0f / 32768.0f);
            Voice.MixL = std::clamp(Voice.MixL + Voice.MixDeltaL, 0.0f, 1.0f);
            Voice.MixR = std::clamp(Voice.MixR + Voice.MixDeltaR, 0.0f, 1.0f);
            Voice.PosFrac += Voice.SrcRatio;
            while (Voice.PosFrac >= 1.0f && Voice.Playing.load(std::memory_order_relaxed)) {
                Voice.PosFrac -= 1.0f;
                AdvanceSample(Voice);
            }
        }
        PublishVoice(Index);
    }

    for (unsigned F = 0; F < Frames; ++F) {
        Out[F * 2u] = std::clamp(DeviceOutputBuffer[0][0][0][F], -1.0f, 1.0f);
        Out[F * 2u + 1u] = std::clamp(DeviceOutputBuffer[0][0][1][F], -1.0f, 1.0f);
    }
}

} // namespace SndCoreDetail

// Shared by the host audio device and deterministic tests so callback boundaries
// do not depend on the driver's buffer size.
void SndCoreRenderFrames(float* Output, uint32_t Frames) {
    Renderer::Gx2::PerfScope AudioScope(Renderer::Gx2::PerfSlot::AudioRender);
    // Hold the voice-state mutex only for mixing, never across guest execution.
    std::lock_guard RenderLock(SndCoreDetail::RenderAudioMutex());
    if (!SndCoreDetail::AxInited().load()) {
        std::fill_n(Output, Frames * 2u, 0.0f);
        return;
    }

    struct CallbackScope {
        uint32_t Thread{SystemThreadId};
        std::atomic<uint32_t>* Core{ThreadCoreSlot};
        CallbackScope() {
            SystemThreadId = SndCoreDetail::AudioStorage();
            ThreadCoreSlot = &SndCoreDetail::AudioCore();
        }
        ~CallbackScope() {
            SystemThreadId = Thread;
            ThreadCoreSlot = Core;
        }
    } Scope;

    while (Frames) {
        if (SndCoreDetail::FrameCursor == SndCoreDetail::AxFrameSamples) {
            {
                Renderer::Gx2::PerfScope CbScope(Renderer::Gx2::PerfSlot::AudioCallbacks);
                SndCoreDetail::RunAppFrameCallbacks();
            }
            if (!SndCoreDetail::AxInited().load()) {
                std::fill_n(Output, Frames * 2u, 0.0f);
                return;
            }
            {
                std::lock_guard VoiceLock(SndCoreDetail::AudioMutex());
                Renderer::Gx2::PerfScope MixScope(Renderer::Gx2::PerfSlot::AudioMix);
                SndCoreDetail::MixVoices(SndCoreDetail::FrameOutputBuffer.data(), SndCoreDetail::AxFrameSamples);
            }
            {
                Renderer::Gx2::PerfScope CbScope(Renderer::Gx2::PerfSlot::AudioCallbacks);
                SndCoreDetail::RunAuxCallbacks();
                SndCoreDetail::RunFinalMixCallbacks(SndCoreDetail::FrameOutputBuffer.data());
            }
            SndCoreDetail::FrameCursor = 0u;
        }

        const uint32_t Count = std::min(Frames, SndCoreDetail::AxFrameSamples - SndCoreDetail::FrameCursor);
        std::copy_n(SndCoreDetail::FrameOutputBuffer.data() + SndCoreDetail::FrameCursor * 2u, Count * 2u, Output);
        Output += Count * 2u;
        Frames -= Count;
        SndCoreDetail::FrameCursor += Count;
    }
}

} // namespace SplatPortEngine::Runtime::Cafe
