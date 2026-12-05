#pragma once

#include <array>
#include <chrono>
#include <cstdint>

namespace SplatPortEngine::Mods::IdleLookAround {

using SteadyClock = std::chrono::steady_clock;
using SlotArray = std::array<uint32_t, 6>;

inline constexpr uint32_t WaitHoldSlot = 57u;
inline constexpr unsigned LookAroundFrames = 330u; // FSKA frame count in Player00/01_anim
inline constexpr double BlendFrames = 10.0;
inline constexpr double IdleSeconds = 5.0;
inline constexpr unsigned MaxLogLines = 60000u;
inline constexpr size_t ControllerFuncCount = 8u;
inline constexpr const char* LookAroundClipName = "WaitHold_Nrml_LookAround";
inline constexpr const char* WaitHoldClipName = "WaitHold_Nrml";

inline constexpr std::array<uint32_t, 6> SlotFieldOffsets = {0xCu, 0x10u, 0x14u, 0x18u, 0x1Cu, 0x20u};

// Guest addresses validated for the base AGMP01 v16 RPX (not mapped for v288).
struct AnimHookAddresses {
    bool Supported{false};
    uint32_t AnimTable{0};
    uint32_t AnimCount{0};
    uint32_t MotionCtor{0};
    uint32_t MotionUpdate{0};
    uint32_t RegisterSlot{0};
    uint32_t PlaySlot{0};
    uint32_t CtorRegisterReturn{0};
    std::array<uint32_t, ControllerFuncCount> ControllerFuncs{};
};

struct WaitHoldRegistration {
    SlotArray Normal{};
    uint32_t Skeletal{0xFFFFFFFFu};
    uint32_t Alternate{0xFFFFFFFFu};
    bool Prepared{false};
    bool Available{false};
};

struct IdleState {
    SteadyClock::time_point Since{};
    unsigned Frames{0};
    bool Idle{false};
    bool Playing{false};
    bool Played{false};
};

inline AnimHookAddresses ResolveAddresses(uint32_t GameRevision) {
    if (GameRevision == 288u) {
        return {};
    }

    AnimHookAddresses Addrs{};
    Addrs.Supported = true;
    Addrs.AnimTable = 0x100D9AC0u;
    Addrs.AnimCount = 193u;
    Addrs.MotionCtor = 0x026227C8u;
    Addrs.MotionUpdate = 0x0262304Cu;
    Addrs.RegisterSlot = 0x025CFB18u;
    Addrs.PlaySlot = 0x025D06A4u;
    Addrs.CtorRegisterReturn = 0x0262297Cu;
    Addrs.ControllerFuncs = {
        0x025CF3A0u, 0x025CFB18u, 0x025D0BF8u, 0x025CFFC4u, 0x025D06A4u, 0x025D0750u, 0x025D07F8u, 0x025D08B0u,
    };
    return Addrs;
}

} // namespace SplatPortEngine::Mods::IdleLookAround
