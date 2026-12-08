#include "Cafe/Vpad/VpadDetail.hpp"
#include "Core/ScreenMode.hpp"
#include "Hooks/CameraAutoPitch.hpp"
#include "Hooks/MouseCamera.hpp"
#include "Mods/ModLoader.hpp"
#include "Ui/ImGuiOverlay.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>

namespace SplatPortEngine::Runtime::Cafe::VpadDetail {

static constexpr float MouseDegreesPerCount = 0.035f;

static uint32_t StickEmulation(float X, float Y, uint32_t Left, uint32_t Right, uint32_t Up, uint32_t Down) {
    constexpr float Threshold = 0.5f;
    uint32_t Bits = 0;
    if (X <= -Threshold) Bits |= Left;
    if (X >= Threshold) Bits |= Right;
    if (Y >= Threshold) Bits |= Up;
    if (Y <= -Threshold) Bits |= Down;
    return Bits;
}

static uint32_t UpdateEdges(uint32_t Hold, uint32_t& Trigger, uint32_t& Release) {
    static std::atomic<uint32_t> PreviousHold{0};
    const uint32_t Previous = PreviousHold.exchange(Hold);
    Trigger = Hold & ~Previous;
    Release = Previous & ~Hold;
    return Previous;
}

#if defined(SPLATPORT_HAVE_SDL3)

static void PollControllerInput(uint32_t& Buttons, float& Lx, float& Ly, float& Rx, float& Ry, float* PhysGyro,
                                float* PhysAccel, bool& HasPhysGyro, bool& HasPhysAccel) {
    ControllerDevice* Dev = GetController(0);
    if (!Dev || !Dev->Gc) return;

    SDL_Gamepad* Gc = Dev->Gc;
    if (Dev->HasGyro && SDL_GetGamepadSensorData(Gc, SDL_SENSOR_GYRO, PhysGyro, 3)) HasPhysGyro = true;
    if (Dev->HasAccel && SDL_GetGamepadSensorData(Gc, SDL_SENSOR_ACCEL, PhysAccel, 3)) HasPhysAccel = true;

    auto IsPressed = [&](int Binding) {
        if (Binding == Settings::PadTriggerLeft) {
            return SDL_GetGamepadAxis(Gc, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 8000;
        }
        if (Binding == Settings::PadTriggerRight) {
            return SDL_GetGamepadAxis(Gc, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 8000;
        }
        return Binding >= 0 && SDL_GetGamepadButton(Gc, static_cast<SDL_GamepadButton>(Binding));
    };

    for (int Act = 0; Act < Settings::FirstMoveAction; ++Act) {
        if (IsPressed(Settings::GPad[Act].load(std::memory_order_relaxed))) Buttons |= ActionButtons[Act];
    }

    Lx = SDL_GetGamepadAxis(Gc, SDL_GAMEPAD_AXIS_LEFTX) / 32767.0f;
    Ly = -SDL_GetGamepadAxis(Gc, SDL_GAMEPAD_AXIS_LEFTY) / 32767.0f;
    Rx = SDL_GetGamepadAxis(Gc, SDL_GAMEPAD_AXIS_RIGHTX) / 32767.0f;
    Ry = -SDL_GetGamepadAxis(Gc, SDL_GAMEPAD_AXIS_RIGHTY) / 32767.0f;
    ShapeStick(Lx, Ly);
    ShapeStick(Rx, Ry);
}

static void PollKeyboardMouseInput(uint32_t& Buttons, float& Lx, float& Ly, float& Rx, float& Ry, bool& MouseAims) {
    if (CurrentScreenMode.load(std::memory_order_relaxed) != ScreenMode::Tv && !Mods::IsRelativeMouseInGamepad()) {
        return;
    }

    const bool* Keys = SDL_GetKeyboardState(nullptr);
    float MxDummy = 0.0f;
    float MyDummy = 0.0f;
    const uint32_t MouseState = static_cast<uint32_t>(SDL_GetMouseState(&MxDummy, &MyDummy));

    auto IsBound = [&](int Act) {
        const int Binding = Settings::GKeys[Act].load(std::memory_order_relaxed);
        if (Binding >= Settings::MouseBase) {
            return (MouseState & SDL_BUTTON_MASK(Binding - Settings::MouseBase)) != 0;
        }
        return Binding >= 0 && Binding < SDL_SCANCODE_COUNT && Keys[Binding];
    };

    float KbLx = 0.0f;
    float KbLy = 0.0f;
    if (IsBound(static_cast<int>(Settings::Action::MoveRight))) KbLx += 1.0f;
    if (IsBound(static_cast<int>(Settings::Action::MoveLeft))) KbLx -= 1.0f;
    if (IsBound(static_cast<int>(Settings::Action::MoveUp))) KbLy += 1.0f;
    if (IsBound(static_cast<int>(Settings::Action::MoveDown))) KbLy -= 1.0f;

    if (KbLx != 0.0f && KbLy != 0.0f) {
        KbLx *= 0.7071f;
        KbLy *= 0.7071f;
    }
    if (KbLx != 0.0f || KbLy != 0.0f) {
        Lx = KbLx;
        Ly = KbLy;
    }

    float Mdx = 0.0f;
    float Mdy = 0.0f;
    SDL_GetRelativeMouseState(&Mdx, &Mdy);
    const bool MouseForUi =
        Renderer::Ui::IsMenuOpen() || Renderer::Ui::IsStartupModalActive() || Renderer::Ui::DoesMenuBlockInput(false);
    if (MouseForUi) {
        // Keep SDL's relative counter drained above while discarding cursor movement
        // so moving the UI cursor (or closing the menu) never rotates the camera.
        Mdx = 0.0f;
        Mdy = 0.0f;
        MouseAims = false;
        ResetMouseMotion();
    } else {
        if (Mdx != 0.0f || Mdy != 0.0f)
            MouseAims = true;
        else if (std::fabs(Rx) > 0.25f || std::fabs(Ry) > 0.25f)
            MouseAims = false;

        const float MouseScale = Settings::GMouseScale.load(std::memory_order_relaxed);
        if (Settings::GMouseDirect.load(std::memory_order_relaxed)) {
            AccumulateMouseMotion(-Mdx * MouseDegreesPerCount * MouseScale, Mdy * MouseDegreesPerCount * MouseScale);
        } else {
            const float Mrx = std::clamp(Mdx * KbmMouseSensitivity * MouseScale, -1.0f, 1.0f);
            const float Mry = std::clamp(-Mdy * KbmMouseSensitivity * MouseScale, -1.0f, 1.0f);
            Rx = std::clamp(Rx + Mrx, -1.0f, 1.0f);
            Ry = std::clamp(Ry + Mry, -1.0f, 1.0f);
        }
    }

    for (int Act = 0; Act < Settings::FirstMoveAction; ++Act) {
        if (IsBound(Act)) Buttons |= ActionButtons[Act];
    }
}

#endif

void VPADRead(CPUState* Cpu) {
    const uint32_t Buf = Arg(Cpu, 1);
    const uint32_t Count = Arg(Cpu, 2);
    const uint32_t ErrPtr = Arg(Cpu, 3);

    if (ErrPtr) Write32(Cpu->mem, ErrPtr, 0u);
    ApplyMotionPolicy(Cpu->mem);
    Mods::OnVpadRead(Cpu->mem);

    if (!Buf || Count == 0u || !MemoryAccessible(Cpu->mem, Buf, VpadStatusSize)) {
        Ret(Cpu) = 0u;
        return;
    }

    static constexpr uint8_t ZeroStatus[VpadStatusSize]{};
    WriteMemory(Cpu->mem, Buf, ZeroStatus, VpadStatusSize);

    uint32_t Buttons = 0u;
    float Lx = 0.0f, Ly = 0.0f;
    float Rx = 0.0f, Ry = 0.0f;
    float PhysGyro[3]{};
    float PhysAccel[3]{};
    bool HasPhysGyro = false;
    bool HasPhysAccel = false;
    bool AutoTouched = false;
    uint16_t AutoTx = 0u;
    uint16_t AutoTy = 0u;
    static bool MouseAims = false;

#if defined(SPLATPORT_HAVE_SDL3)
    PollControllerInput(Buttons, Lx, Ly, Rx, Ry, PhysGyro, PhysAccel, HasPhysGyro, HasPhysAccel);
    PollKeyboardMouseInput(Buttons, Lx, Ly, Rx, Ry, MouseAims);
#endif
    ApplyAutoInput(Buttons, Lx, Ly, Rx, Ry);

    const bool Replayed =
        ApplyScriptedInput(Cpu->mem, Buttons, Lx, Ly, Rx, Ry, HasPhysGyro, HasPhysAccel, AutoTouched, AutoTx, AutoTy);
    if (Replayed && Renderer::Ui::IsMenuOpen()) {
        Renderer::Ui::FeedReplayVpadButtons(Buttons);
        Renderer::Ui::DoesMenuBlockInput(Buttons != 0u);
        Buttons = 0u;
        Lx = Ly = Rx = Ry = 0.0f;
        HasPhysGyro = HasPhysAccel = false;
        AutoTouched = false;
        CurrentTouchState.Touched = false;
        MouseAims = false;
        ResetMouseMotion();
    } else {
        Renderer::Ui::FeedReplayVpadButtons(0u);
        if (Renderer::Ui::DoesMenuBlockInput(Buttons != 0u)) {
            Buttons = 0u;
            Lx = Ly = Rx = Ry = 0.0f;
            HasPhysGyro = HasPhysAccel = false;
            AutoTouched = false;
            CurrentTouchState.Touched = false;
            MouseAims = false;
            ResetMouseMotion();
        }
    }

    const bool Touched = CurrentTouchState.Touched || AutoTouched;
    const uint16_t Tx = Touched ? (AutoTouched ? AutoTx : TouchRawX(CurrentTouchState.X)) : 0u;
    const uint16_t Ty = Touched ? (AutoTouched ? AutoTy : TouchRawY(CurrentTouchState.Y)) : 0u;
    const uint16_t Validity = Touched ? VpadTpValid : VpadTpInvalidXy;
    WriteTouchData(Cpu->mem, Buf + VpadTpNormalOffset, Tx, Ty, Touched ? 1u : 0u, Validity);
    WriteTouchData(Cpu->mem, Buf + VpadTpFiltered1Offset, Tx, Ty, Touched ? 1u : 0u, Validity);
    WriteTouchData(Cpu->mem, Buf + VpadTpFiltered2Offset, Tx, Ty, Touched ? 1u : 0u, Validity);

    Buttons |= StickEmulation(Lx, Ly, VpadStickLEmulationLeft, VpadStickLEmulationRight, VpadStickLEmulationUp,
                              VpadStickLEmulationDown);
    Buttons |= StickEmulation(Rx, Ry, VpadStickREmulationLeft, VpadStickREmulationRight, VpadStickREmulationUp,
                              VpadStickREmulationDown);
    WriteF32(Cpu->mem, Buf + 0x0Cu, Lx);
    WriteF32(Cpu->mem, Buf + 0x10u, Ly);
    WriteF32(Cpu->mem, Buf + 0x14u, Rx);
    WriteF32(Cpu->mem, Buf + 0x18u, Ry);

    if (Buttons & VpadButtonY) Hooks::CameraAutoPitch::NoteReset();
    if (std::fabs(Ry) > 0.05f) Hooks::CameraAutoPitch::NoteVerticalInput();
    Hooks::SetCameraFollowRate(Cpu->mem, MouseAims || Settings::GDisableAutoPitch.load(std::memory_order_relaxed));
    UpdateVpadMotion(Cpu->mem, Buf, Rx, Ry, MeasureMotionSeconds(), HasPhysGyro ? PhysGyro : nullptr,
                     HasPhysAccel ? PhysAccel : nullptr);
    Write8(Cpu->mem, Buf + VpadSlideVolumeOffset, 0xFFu);
    Write8(Cpu->mem, Buf + VpadSlideVolumeExOffset, 0xFFu);
    Write8(Cpu->mem, Buf + VpadBatteryOffset, 0xC0u);

    uint32_t Trigger = 0u;
    uint32_t Release = 0u;
    UpdateEdges(Buttons, Trigger, Release);
    Write32(Cpu->mem, Buf + 0x00u, Buttons);
    Write32(Cpu->mem, Buf + 0x04u, Trigger);
    Write32(Cpu->mem, Buf + 0x08u, Release);

    LogControllerInput(0, Buttons, Lx, Ly, Rx, Ry, HasPhysGyro, PhysGyro);
    Ret(Cpu) = 1u;
}

} // namespace SplatPortEngine::Runtime::Cafe::VpadDetail
