#include "Cafe/SndCore/SndCoreDetail.hpp"
#include "Core/Settings.hpp"
#include "Utils.hpp"

#include <filesystem>
#include <fstream>
#include <string>

#ifdef SPLATPORT_HAVE_MINIAUDIO
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"
#endif

namespace SplatPortEngine::Runtime::Cafe {
namespace SndCoreDetail {

#ifdef SPLATPORT_HAVE_MINIAUDIO
static ma_device MaDevice{};
static ma_context MaContext{};
static bool ContextOpen = false;
static bool DeviceOpen = false;
static std::atomic<uint64_t> DeviceFrames{0};
static std::atomic<uint64_t> DeviceSignalFrames{0};

static void AxAudioCallback(ma_device*, void* Output, const void*, ma_uint32 Frames) {
    auto* Out = static_cast<float*>(Output);
    ReadAudioRing(Out, Frames);

    DeviceFrames.fetch_add(Frames, std::memory_order_relaxed);
    uint32_t SignalCount = 0u;
    for (uint32_t N = 0u; N < Frames; ++N) {
        if (Out[N * 2u] != 0.0f || Out[N * 2u + 1u] != 0.0f) ++SignalCount;
    }
    if (SignalCount) DeviceSignalFrames.fetch_add(SignalCount, std::memory_order_relaxed);

    // Apply ESC menu volume on host output only so the guest mix stays unchanged.
    const float Volume = Settings::GVolume.load(std::memory_order_relaxed);
    if (Volume != 1.0f) {
        for (uint32_t N = 0u; N < Frames * 2u; ++N) Out[N] *= Volume;
    }
}

static std::string RequestedDeviceName() {
    if (const std::string Device = Utils::GetEnv("SPLATPORT_AUDIO_DEVICE"); !Device.empty()) return Device;
    std::filesystem::path Folder = std::filesystem::current_path();
#if defined(_WIN32)
    wchar_t Executable[32768]{};
    if (GetModuleFileNameW(nullptr, Executable, 32768)) Folder = std::filesystem::path(Executable).parent_path();
#endif
    std::string Requested;
    std::ifstream SettingsFile(Folder / "audio_device.cfg");
    std::getline(SettingsFile, Requested);
    if (!Requested.empty() && Requested.back() == '\r') Requested.pop_back();
    return Requested;
}

bool OpenAudioDevice() {
    DeviceFrames = 0u;
    DeviceSignalFrames = 0u;
    if (ma_context_init(nullptr, 0, nullptr, &MaContext) != MA_SUCCESS) {
        Utils::TraceLog(Utils::LogLevel::Error, "snd_core", "Failed to initialize playback backend");
        return false;
    }
    ContextOpen = true;

    ma_device_config Config = ma_device_config_init(ma_device_type_playback);
    Config.playback.format = ma_format_f32;
    Config.playback.channels = 2;
    Config.sampleRate = AxSampleRate;
    Config.periodSizeInMilliseconds = 10;
    Config.periods = 3;
    Config.dataCallback = AxAudioCallback;

    const std::string Requested = RequestedDeviceName();
    ma_device_id Selected{};
    if (!Requested.empty()) {
        ma_device_info* Devices = nullptr;
        ma_uint32 Count = 0;
        bool Found = false;
        if (ma_context_get_devices(&MaContext, &Devices, &Count, nullptr, nullptr) == MA_SUCCESS) {
            for (ma_uint32 I = 0; I < Count; ++I) {
                if (Requested == Devices[I].name) {
                    Selected = Devices[I].id;
                    Found = true;
                    break;
                }
            }
        }
        if (!Found) {
            Utils::TraceLog(Utils::LogLevel::Warning, "snd_core", "Requested playback device is unavailable: %s",
                            Requested.c_str());
            ma_context_uninit(&MaContext);
            ContextOpen = false;
            return false;
        }
        Config.playback.pDeviceID = &Selected;
    }

    if (ma_device_init(&MaContext, &Config, &MaDevice) != MA_SUCCESS) {
        Utils::TraceLog(Utils::LogLevel::Error, "snd_core", "miniaudio: failed to open playback device");
        return false;
    }
    if (const std::string Mute = Utils::GetEnv("SPLATPORT_AUDIO_MUTE");
        Mute == "1" && ma_device_set_master_volume(&MaDevice, 0.0f) == MA_SUCCESS) {
        Utils::TraceLog(Utils::LogLevel::Info, "snd_core", "Test playback muted (mixer active)");
    }
    StartAudioRing();

    if (ma_device_start(&MaDevice) != MA_SUCCESS) {
        Utils::TraceLog(Utils::LogLevel::Error, "snd_core", "miniaudio: failed to start playback device");
        StopAudioRing();
        ma_device_uninit(&MaDevice);
        ma_context_uninit(&MaContext);
        ContextOpen = false;
        return false;
    }

    DeviceOpen = true;
    Utils::TraceLog(Utils::LogLevel::Info, "snd_core", "AXInit: miniaudio stereo 32000 Hz, buffered producer (32 ms)");
    Utils::TraceLog(Utils::LogLevel::Info, "snd_core", "Playback device: %s", MaDevice.playback.name);
    return true;
}

void CloseAudioDevice() {
    if (DeviceOpen) {
        ma_device_stop(&MaDevice);
        StopAudioRing();
        ma_device_uninit(&MaDevice);
        DeviceOpen = false;
    }
    StopAudioRing();
    if (ContextOpen) {
        ma_context_uninit(&MaContext);
        ContextOpen = false;
    }
}
#else
bool OpenAudioDevice() {
    return false;
}
void CloseAudioDevice() {}
#endif // SPLATPORT_HAVE_MINIAUDIO

} // namespace SndCoreDetail

int SndCoreListPlaybackDevices() {
#ifdef SPLATPORT_HAVE_MINIAUDIO
    ma_context Context;
    if (ma_context_init(nullptr, 0, nullptr, &Context) != MA_SUCCESS) return 1;
    ma_device_info* Devices = nullptr;
    ma_uint32 Count = 0;
    const auto Result = ma_context_get_devices(&Context, &Devices, &Count, nullptr, nullptr);
    if (Result == MA_SUCCESS) {
        for (ma_uint32 I = 0; I < Count; ++I) {
            Utils::TraceLog(Utils::LogLevel::Info, "snd_core", "%u default=%u %s", I, unsigned(Devices[I].isDefault),
                            Devices[I].name);
        }
    }
    ma_context_uninit(&Context);
    return Result == MA_SUCCESS ? 0 : 2;
#else
    return 1;
#endif
}

bool SndCorePlaybackStatus(uint64_t* Frames, uint64_t* SignalFrames) {
#ifdef SPLATPORT_HAVE_MINIAUDIO
    if (Frames) *Frames = SndCoreDetail::DeviceFrames.load();
    if (SignalFrames) *SignalFrames = SndCoreDetail::DeviceSignalFrames.load();
    return SndCoreDetail::DeviceOpen && SndCoreDetail::MaDevice.pContext->backend != ma_backend_null;
#else
    if (Frames) *Frames = 0u;
    if (SignalFrames) *SignalFrames = 0u;
    return false;
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe
