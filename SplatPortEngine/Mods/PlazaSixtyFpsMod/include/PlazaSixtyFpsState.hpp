#pragma once

// Dedicated home of the former built-in Inkopolis Plaza 60 FPS regulator.
// All guest addresses below are validated for Splatoon v288 (usa/jpn/eur share them).
#include "SplatModApi.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>

namespace SplatPortEngine::Mods::PlazaSixtyFps {

using SteadyClock = std::chrono::steady_clock;

inline constexpr int PlazaSceneType = 2;
inline constexpr int StaffRollSceneType = 10;
inline constexpr uint32_t ManagerFlagsOffset = 0x304u;
inline constexpr uint32_t SurfaceFormatOffset = 0x14u;
inline constexpr uint32_t Bc1EncoderTargetFormat = 0x11Fu;
inline constexpr double ForgiveLimitSteps = 8.0;

// Guest addresses validated for the base v288 RPX (mod stays unloaded otherwise).
struct PlazaAddresses {
    bool Supported{false};
    uint32_t HalfRateFunction{0};
    uint32_t HalfRateReturn{0};
    uint32_t WaitLoopCallerLr{0};
    uint32_t VsyncFunction{0};
    uint32_t SetColorBufferFunction{0};
    uint32_t SetSwapIntervalFunction{0};
    uint32_t RenderManagerGlobal{0};
};

inline PlazaAddresses ResolveAddresses(uint32_t GameRevision) {
    if (GameRevision != 288u) return {};
    PlazaAddresses Addrs{};
    Addrs.Supported = true;
    Addrs.HalfRateFunction = 0x0242A8F8u;
    Addrs.HalfRateReturn = 0x0242B0A0u;
    Addrs.WaitLoopCallerLr = 0x02796D7Cu;
    Addrs.VsyncFunction = 0x02DD18D8u;
    Addrs.SetColorBufferFunction = 0x02DD1570u;
    Addrs.SetSwapIntervalFunction = 0x02DD17A8u;
    Addrs.RenderManagerGlobal = 0x101E7BDCu;
    return Addrs;
}

struct SpeedKeeper {
    double Debt{0.0};

    bool Update(double ElapsedSteps, unsigned StepsDone) {
        Debt += ElapsedSteps - double(StepsDone);
        if (Debt > ForgiveLimitSteps) Debt = 0.0;
        if (Debt < -1.0) Debt = -1.0;
        return Debt >= 1.0;
    }
};

struct EncodeBurst {
    bool InScene{false};
    bool Waiting{false};
    unsigned Left{0};
    unsigned Waited{0};
    static constexpr unsigned GraceFrames = 3u;
    static constexpr unsigned WaitFrames = 300u;

    bool Update(bool Encoded, bool StaffRoll) {
        if (!StaffRoll) {
            InScene = Waiting = false;
            Left = 0;
            return false;
        }
        if (!InScene) {
            InScene = Waiting = true;
            Waited = 0;
        }
        if (Encoded) {
            Waiting = false;
            Left = GraceFrames;
            return true;
        }
        if (Left) {
            --Left;
            return true;
        }
        if (Waiting && ++Waited < WaitFrames) return true;
        Waiting = false;
        return false;
    }
};

struct ModState {
    const SplatModHost* Host{nullptr};
    PlazaAddresses Addrs{};
    std::atomic<bool> Enabled{true};
    int EnvMode{2};
    std::atomic<uint32_t> SwapInterval{1};
    std::atomic<bool> EncodeSeen{false};
    std::atomic<bool> KeeperOwns{false};
    SpeedKeeper Keeper{};
    EncodeBurst Burst{};
    SteadyClock::time_point LastSwap{};
    bool HasLastSwap{false};
    SplatModHookHandle FrameSwapHandle{0};
    SplatModHookHandle MenuHandle{0};
};

ModState& GetModState();

int ReadEnvMode();
uint32_t ReadGuestWord(const uint8_t* Mem, uint32_t Address, bool& Ok);
int QuerySceneType(uint8_t* Mem, int& SceneId);

} // namespace SplatPortEngine::Mods::PlazaSixtyFps
