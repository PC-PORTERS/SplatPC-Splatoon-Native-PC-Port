#include "Addresses/PadScoreAddrs.hpp"
#include "Cafe/PadScore.hpp"
#include "Cafe/Vpad.hpp"
#include "Core/MemoryAccess.hpp"
#include "Core/OsCommon.hpp"
#include "Mods/ModLoader.hpp"
#include "Ui/ImGuiOverlay.hpp"

#if defined(SPLATPORT_HAVE_SDL3)
#include <SDL3/SDL.h>
#endif

namespace SplatPortEngine::Runtime::Cafe {
namespace PadScoreDetail {

inline constexpr uint32_t KpadStatusSize = 0xF0u;
inline constexpr uint32_t WpadExtProController = 31u;
inline constexpr uint32_t WpadFmtProController = 22u;
inline constexpr int32_t KpadOk = 0;
inline constexpr int32_t KpadInvalidController = -2;
inline constexpr int16_t TriggerDigitalThreshold = 16384; // Half travel on SDL [0, 32767] triggers.
inline constexpr float AxisMaxScale = 32767.0f;

static void WriteKpadProStatus(uint8_t* Mem, uint32_t Buf, uint32_t ProHold, float Lx, float Ly, float Rx, float Ry,
                               uint32_t& PrevHold) {
    for (uint32_t Off = 0; Off < KpadStatusSize; Off += 4u) Write32(Mem, Buf + Off, 0u);

    constexpr float Threshold = 0.5f;
    if (Rx <= -Threshold) ProHold |= WpadProMask::RightStickLeft;
    if (Rx >= Threshold) ProHold |= WpadProMask::RightStickRight;
    if (Ry >= Threshold) ProHold |= WpadProMask::RightStickUp;
    if (Ry <= -Threshold) ProHold |= WpadProMask::RightStickDown;
    if (Lx <= -Threshold) ProHold |= WpadProMask::LeftStickLeft;
    if (Lx >= Threshold) ProHold |= WpadProMask::LeftStickRight;
    if (Ly >= Threshold) ProHold |= WpadProMask::LeftStickUp;
    if (Ly <= -Threshold) ProHold |= WpadProMask::LeftStickDown;

    const uint32_t ProTrigger = ProHold & ~PrevHold;
    const uint32_t ProRelease = PrevHold & ~ProHold;
    PrevHold = ProHold;

    Write32(Mem, Buf + 0x00u, ProHold);
    Write32(Mem, Buf + 0x04u, ProTrigger);
    Write32(Mem, Buf + 0x08u, ProRelease);

    Write8(Mem, Buf + 0x5Cu, static_cast<uint8_t>(WpadExtProController));
    Write8(Mem, Buf + 0x5Du, 0u);
    Write8(Mem, Buf + 0x5Eu, 1u);
    Write8(Mem, Buf + 0x5Fu, static_cast<uint8_t>(WpadFmtProController));

    Write32(Mem, Buf + 0x60u, ProHold);
    Write32(Mem, Buf + 0x64u, ProTrigger);
    Write32(Mem, Buf + 0x68u, ProRelease);
    WriteF32(Mem, Buf + 0x6Cu, Lx);
    WriteF32(Mem, Buf + 0x70u, Ly);
    WriteF32(Mem, Buf + 0x74u, Rx);
    WriteF32(Mem, Buf + 0x78u, Ry);
    Write32(Mem, Buf + 0x7Cu, 0u); // charging
    Write32(Mem, Buf + 0x80u, 0u); // wired
}

static void KPADInitEx(CPUState* Cpu) {
    (void)Cpu;
}
static void KPADEnableDPD(CPUState* Cpu) {
    (void)Cpu;
}
static void KPADDisableDPD(CPUState* Cpu) {
    (void)Cpu;
}
static void WPADGetBatteryLevel(CPUState* Cpu) {
    Ret(Cpu) = 4u;
}
static void WPADIsMplsAttached(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}

static void WPADControlMotor(CPUState* Cpu) {
    const uint32_t Chan = Arg(Cpu, 0);
    const uint32_t Command = Arg(Cpu, 1);
    const uint16_t Strength = Command ? 0xFFFFu : 0u;
    RumbleController(Chan == 0u ? 1 : 0, Strength, Strength, 200u);
}

static void WPADProbe(CPUState* Cpu) {
    const uint32_t Chan = Arg(Cpu, 0);
    const uint32_t TypePtr = Arg(Cpu, 1);
    auto WriteType = [&](uint32_t Value) {
        if (TypePtr && MemoryAccessible(Cpu->mem, TypePtr, 4u)) Write32(Cpu->mem, TypePtr, Value);
    };

    if (Mods::HasKpadProviders()) {
        SplatModProPad ModPad{};
        if (Mods::PollKpadProvider(Chan, &ModPad)) {
            WriteType(WpadExtProController);
            Ret(Cpu) = 0u;
            return;
        }
    }

#if defined(SPLATPORT_HAVE_SDL3)
    if (Chan == 0u) {
        ControllerDevice* Dev = GetController(1);
        if (Dev && Dev->Gc && SDL_GamepadConnected(Dev->Gc)) {
            WriteType(WpadExtProController);
            Ret(Cpu) = 0u;
            return;
        }
    }
#endif

    WriteType(0u);
    Ret(Cpu) = static_cast<uint32_t>(-1);
}

static void KPADReadEx(CPUState* Cpu) {
    const uint32_t Chan = Arg(Cpu, 0);
    const uint32_t Buf = Arg(Cpu, 1);
    const uint32_t Count = Arg(Cpu, 2);
    const uint32_t ErrorPtr = Arg(Cpu, 3);
    auto SetError = [&](int32_t Error) {
        if (ErrorPtr && MemoryAccessible(Cpu->mem, ErrorPtr, 4u)) Write32(Cpu->mem, ErrorPtr, uint32_t(Error));
    };

    if (!Buf || Count == 0u || !MemoryAccessible(Cpu->mem, Buf, KpadStatusSize)) {
        SetError(KpadInvalidController);
        Ret(Cpu) = 0u;
        return;
    }

    if (Mods::HasKpadProviders()) {
        SplatModProPad ModPad{};
        if (Mods::PollKpadProvider(Chan, &ModPad)) {
            if (Renderer::Ui::IsMenuOpen() || Renderer::Ui::IsStartupModalActive()) {
                ModPad = {};
            }
            static uint32_t ModPrevHold[4]{};
            uint32_t DummyPrev = 0u;
            uint32_t& PrevHold = (Chan < 4u) ? ModPrevHold[Chan] : DummyPrev;
            WriteKpadProStatus(Cpu->mem, Buf, ModPad.hold, ModPad.lx, ModPad.ly, ModPad.rx, ModPad.ry, PrevHold);
            SetError(KpadOk);
            Ret(Cpu) = 1u;
            return;
        }
    }

    if (Chan != 0u) {
        for (uint32_t Off = 0; Off < KpadStatusSize; Off += 4u) Write32(Cpu->mem, Buf + Off, 0u);
        SetError(KpadInvalidController);
        Ret(Cpu) = 0u;
        return;
    }

#if defined(SPLATPORT_HAVE_SDL3)
    ControllerDevice* Dev = GetController(1);
    if (Dev && Dev->Gc && SDL_GamepadConnected(Dev->Gc)) {
        SDL_Gamepad* Gc = Dev->Gc;
        constexpr struct {
            SDL_GamepadButton Button;
            uint32_t Mask;
        } SdlButtonMap[] = {
            {SDL_GAMEPAD_BUTTON_DPAD_UP, WpadProMask::DpadUp},
            {SDL_GAMEPAD_BUTTON_DPAD_LEFT, WpadProMask::DpadLeft},
            {SDL_GAMEPAD_BUTTON_DPAD_DOWN, WpadProMask::DpadDown},
            {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, WpadProMask::DpadRight},
            {SDL_GAMEPAD_BUTTON_NORTH, WpadProMask::BtnY},
            {SDL_GAMEPAD_BUTTON_EAST, WpadProMask::BtnB},
            {SDL_GAMEPAD_BUTTON_WEST, WpadProMask::BtnX},
            {SDL_GAMEPAD_BUTTON_SOUTH, WpadProMask::BtnA},
            {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, WpadProMask::TriggerR},
            {SDL_GAMEPAD_BUTTON_START, WpadProMask::Plus},
            {SDL_GAMEPAD_BUTTON_GUIDE, WpadProMask::Home},
            {SDL_GAMEPAD_BUTTON_BACK, WpadProMask::Minus},
            {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, WpadProMask::TriggerL},
            {SDL_GAMEPAD_BUTTON_RIGHT_STICK, WpadProMask::StickR},
            {SDL_GAMEPAD_BUTTON_LEFT_STICK, WpadProMask::StickL},
        };

        uint32_t ProHold = 0u;
        for (const auto& Entry : SdlButtonMap) {
            if (SDL_GetGamepadButton(Gc, Entry.Button)) ProHold |= Entry.Mask;
        }

        if (SDL_GetGamepadAxis(Gc, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > TriggerDigitalThreshold) {
            ProHold |= WpadProMask::TriggerZl;
        }
        if (SDL_GetGamepadAxis(Gc, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > TriggerDigitalThreshold) {
            ProHold |= WpadProMask::TriggerZr;
        }

        float Lx = SDL_GetGamepadAxis(Gc, SDL_GAMEPAD_AXIS_LEFTX) / AxisMaxScale;
        float Ly = -SDL_GetGamepadAxis(Gc, SDL_GAMEPAD_AXIS_LEFTY) / AxisMaxScale;
        float Rx = SDL_GetGamepadAxis(Gc, SDL_GAMEPAD_AXIS_RIGHTX) / AxisMaxScale;
        float Ry = -SDL_GetGamepadAxis(Gc, SDL_GAMEPAD_AXIS_RIGHTY) / AxisMaxScale;
        ShapeStick(Lx, Ly);
        ShapeStick(Rx, Ry);

        static uint32_t Player2PrevHold = 0u;
        if (Renderer::Ui::IsMenuOpen() || Renderer::Ui::IsStartupModalActive()) {
            ProHold = 0u;
            Lx = Ly = Rx = Ry = 0.0f;
        }
        WriteKpadProStatus(Cpu->mem, Buf, ProHold, Lx, Ly, Rx, Ry, Player2PrevHold);
        SetError(KpadOk);
        Ret(Cpu) = 1u;
        return;
    }
#endif

    for (uint32_t Off = 0; Off < KpadStatusSize; Off += 4u) Write32(Cpu->mem, Buf + Off, 0u);
    SetError(KpadInvalidController);
    Ret(Cpu) = 0u;
}

} // namespace PadScoreDetail

void RegisterPadScore(CPUState* Cpu) {
#ifdef ADDR_KPADInitEx
    OsRegister(Cpu, ADDR_KPADInitEx, PadScoreDetail::KPADInitEx);
#endif
#ifdef ADDR_KPADReadEx
    OsRegister(Cpu, ADDR_KPADReadEx, PadScoreDetail::KPADReadEx);
#endif
#ifdef ADDR_WPADProbe
    OsRegister(Cpu, ADDR_WPADProbe, PadScoreDetail::WPADProbe);
#endif
#ifdef ADDR_WPADGetBatteryLevel
    OsRegister(Cpu, ADDR_WPADGetBatteryLevel, PadScoreDetail::WPADGetBatteryLevel);
#endif
#ifdef ADDR_WPADControlMotor
    OsRegister(Cpu, ADDR_WPADControlMotor, PadScoreDetail::WPADControlMotor);
#endif
#ifdef ADDR_WPADIsMplsAttached
    OsRegister(Cpu, ADDR_WPADIsMplsAttached, PadScoreDetail::WPADIsMplsAttached);
#endif
#ifdef ADDR_KPADEnableDPD
    OsRegister(Cpu, ADDR_KPADEnableDPD, PadScoreDetail::KPADEnableDPD);
#endif
#ifdef ADDR_KPADDisableDPD
    OsRegister(Cpu, ADDR_KPADDisableDPD, PadScoreDetail::KPADDisableDPD);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe
