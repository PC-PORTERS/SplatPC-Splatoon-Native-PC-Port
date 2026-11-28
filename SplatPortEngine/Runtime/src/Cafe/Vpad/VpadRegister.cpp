#include "Addresses/VpadAddrs.hpp"
#include "Cafe/Vpad/VpadDetail.hpp"
#include "Core/BenchmarkInput.hpp"
#include "Core/ControlDefaults.hpp"

#include <algorithm>
#include <cmath>

namespace SplatPortEngine::Runtime::Cafe {

uint16_t TouchRawX(uint16_t ScreenX) {
    return static_cast<uint16_t>(std::lround(ScreenX * VpadDetail::TpRangeX / 854.0f + VpadDetail::TpOffsetX));
}

uint16_t TouchRawY(uint16_t ScreenY) {
    return static_cast<uint16_t>(
        std::lround(4095.0f - VpadDetail::TpOffsetY - ScreenY * VpadDetail::TpRangeY / 480.0f));
}

void CalibrateTouchPoint(uint16_t RawX, uint16_t RawY, uint16_t& OutX, uint16_t& OutY) {
    const float Fx = std::fmax(0.0f, RawX - VpadDetail::TpOffsetX) * (1280.0f / VpadDetail::TpRangeX);
    const float Fy = std::fmax(0.0f, 4095.0f - RawY - VpadDetail::TpOffsetY) * (720.0f / VpadDetail::TpRangeY);
    OutX = static_cast<uint16_t>(std::fmin(1279.0f, std::round(Fx)));
    OutY = static_cast<uint16_t>(std::fmin(719.0f, std::round(Fy)));
}

namespace VpadDetail {

static bool RumbleEnabled() {
    const char* Env = EnvWithFallback("SPLATPORT_RUMBLE", "RBREW_RUMBLE");
    if (Env && (Env[0] == '0' || Env[0] == '1')) return Env[0] == '1';
    return Settings::GRumble.load(std::memory_order_relaxed);
}

void VPADGetTPCalibratedPoint(CPUState* Cpu) {
    const uint32_t OutPtr = Arg(Cpu, 1);
    const uint32_t InPtr = Arg(Cpu, 2);
    if (OutPtr && InPtr && MemoryAccessible(Cpu->mem, InPtr, 8u) && MemoryAccessible(Cpu->mem, OutPtr, 8u)) {
        uint16_t X = 0u;
        uint16_t Y = 0u;
        CalibrateTouchPoint(Read16(Cpu->mem, InPtr), Read16(Cpu->mem, InPtr + 2u), X, Y);
        const uint16_t Touched = Read16(Cpu->mem, InPtr + 4u);
        const uint16_t Validity = Read16(Cpu->mem, InPtr + 6u);
        WriteTouchData(Cpu->mem, OutPtr, X, Y, Touched, Validity);
    }
    Ret(Cpu) = 0u;
}

void VPADControlMotor(CPUState* Cpu) {
    Ret(Cpu) = 0u;
    const uint32_t Pattern = Arg(Cpu, 1);
    const uint32_t Bits = std::min<uint32_t>(Arg(Cpu, 2) & 0xFFu, 120u);
    if (!RumbleEnabled() || !Bits || !MemoryAccessible(Cpu->mem, Pattern, (Bits + 7u) / 8u)) return;

    uint32_t On = 0u;
    for (uint32_t I = 0; I < Bits; ++I) {
        On += (Cpu->mem[Pattern + I / 8u] >> (7u - (I % 8u))) & 1u;
    }
    const uint16_t Strength = static_cast<uint16_t>(0xFFFFu * On / Bits);
    RumbleController(0, Strength, Strength, (Bits * 1000u + 119u) / 120u);
}

void VPADStopMotor(CPUState* Cpu) {
    Ret(Cpu) = 0u;
    RumbleController(0, 0u, 0u, 0u);
}

void ApplyAutoInput(uint32_t& Buttons, float& Lx, float& Ly, float& Rx, float& Ry) {
    static const bool AutoInputEnabled = EnvWithFallback("SPLATPORT_AUTO_INPUT", "RBREW_AUTO_INPUT") != nullptr;
    if (!AutoInputEnabled) return;

    static uint32_t AutoFrame = 0;
    ++AutoFrame;

    if (AutoFrame < 300u) {
        if ((AutoFrame % 30u) < 15u) Buttons |= (VpadButtonZr | VpadButtonZl);
    } else if (AutoFrame < 600u) {
        if ((AutoFrame % 40u) < 15u) {
            Buttons |= VpadButtonLeft | VpadStickLEmulationLeft;
            Lx = -1.0f;
        } else if ((AutoFrame % 40u) >= 20u && (AutoFrame % 40u) < 35u) {
            Buttons |= VpadButtonA;
        }
    } else if (AutoFrame < 900u) {
        if ((AutoFrame % 40u) < 15u)
            Buttons |= VpadButtonPlus;
        else if ((AutoFrame % 40u) >= 20u && (AutoFrame % 40u) < 35u)
            Buttons |= VpadButtonA;
    } else if (AutoFrame < 1300u) {
        if ((AutoFrame % 40u) < 15u) {
            Buttons |= VpadButtonLeft | VpadStickLEmulationLeft;
            Lx = -1.0f;
        } else if ((AutoFrame % 40u) >= 20u && (AutoFrame % 40u) < 35u) {
            Buttons |= VpadButtonA;
        }
    } else {
        Ly = 1.0f;
        Rx = std::sin(static_cast<float>(AutoFrame) * 0.05f) * 0.8f;
        Ry = std::cos(static_cast<float>(AutoFrame) * 0.03f) * 0.3f;
        const uint32_t Act = (AutoFrame / 90u) % 4u;
        if (Act == 0u)
            Buttons |= VpadButtonZr;
        else if (Act == 1u)
            Buttons |= VpadButtonZl;
        else if (Act == 2u)
            Buttons |= VpadButtonB | VpadButtonZr;
        else
            Buttons |= VpadButtonR;
    }
}

void ApplyScriptedInput(uint8_t* Mem, uint32_t& Buttons, float& Lx, float& Ly, float& Rx, float& Ry, bool& HasPhysGyro,
                        bool& HasPhysAccel, bool& AutoTouched, uint16_t& AutoTx, uint16_t& AutoTy) {
    Benchmark::ScriptInput Scripted{};
    if (!Benchmark::QueryScriptedInput(Scripted)) return;

    Buttons = Scripted.Buttons;
    Lx = Scripted.Lx;
    Ly = Scripted.Ly;
    Rx = Scripted.Rx;
    Ry = Scripted.Ry;
    HasPhysGyro = false;
    HasPhysAccel = false;
    AutoTouched = Scripted.Touched != 0u;
    AutoTx = TouchRawX(static_cast<uint16_t>(Scripted.X));
    AutoTy = TouchRawY(static_cast<uint16_t>(Scripted.Y));

    static const bool Actions = EnvWithFallback("SPLATPORT_BENCHMARK_ACTIONS", "RBREW_BENCHMARK_ACTIONS") != nullptr;
    if (Actions && ControlDefaults::ActiveSceneType(Mem) == 6) {
        static const uint32_t First = Benchmark::FrameCounter.load();
        const uint32_t Age = Benchmark::FrameCounter.load() - First;
        Lx = 0.0f;
        Ly = 0.6f;
        Rx = 0.35f * std::sin(static_cast<float>(Age) * 0.01f);
        Ry = 0.12f * std::sin(static_cast<float>(Age) * 0.007f);
        Buttons = ((Age / 120u) % 3u == 1u) ? VpadButtonZl : VpadButtonZr;
        if ((Age / 60u) % 4u == 3u) Buttons |= VpadButtonB;
        AutoTouched = false;
    }
}

} // namespace VpadDetail

void RegisterVpad(CPUState* Cpu) {
#ifdef ADDR_VPADRead
    OsRegister(Cpu, ADDR_VPADRead, VpadDetail::VPADRead);
#endif
#ifdef ADDR_VPADControlMotor
    OsRegister(Cpu, ADDR_VPADControlMotor, VpadDetail::VPADControlMotor);
#endif
#ifdef ADDR_VPADStopMotor
    OsRegister(Cpu, ADDR_VPADStopMotor, VpadDetail::VPADStopMotor);
#endif
#ifdef ADDR_VPADGetTPCalibratedPoint
    OsRegister(Cpu, ADDR_VPADGetTPCalibratedPoint, VpadDetail::VPADGetTPCalibratedPoint);
#endif
#ifdef ADDR_VPADSetGyroDirection
    OsRegister(Cpu, ADDR_VPADSetGyroDirection, VpadDetail::VPADSetGyroDirection);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe
