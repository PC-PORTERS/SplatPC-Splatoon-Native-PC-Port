#include "Core/KeybindMenu.hpp"
#include "Cafe/Vpad.hpp"
#include "Ui/ImGuiOverlay.hpp"
#include <imgui.h>
#if defined(SPLATPORT_HAVE_SDL3)
#include <SDL3/SDL.h>
#endif
#include <algorithm>
#include <cstring>
#include "Core/KeybindMenuDetail.hpp"

namespace SplatPortEngine::Runtime::Detail {
const std::array<KeybindActionInfo, Settings::ActionCount>& KeybindActionOrder() {
    static constexpr std::array<KeybindActionInfo, Settings::ActionCount> Order{{
        {Settings::Action::MoveUp, "Move Forward", "Movement"},
        {Settings::Action::MoveDown, "Move Backward", "Movement"},
        {Settings::Action::MoveLeft, "Move Left", "Movement"},
        {Settings::Action::MoveRight, "Move Right", "Movement"},
        {Settings::Action::Zr, "ZR (Shoot)", "Actions & Combat"},
        {Settings::Action::Zl, "ZL (Squid Form)", "Actions & Combat"},
        {Settings::Action::R, "R (Sub Weapon)", "Actions & Combat"},
        {Settings::Action::L, "L", "Actions & Combat"},
        {Settings::Action::X, "X (Jump)", "Actions & Combat"},
        {Settings::Action::Y, "Y (Reset Camera)", "Actions & Combat"},
        {Settings::Action::A, "A (Confirm)", "Actions & Combat"},
        {Settings::Action::B, "B (Cancel)", "Actions & Combat"},
        {Settings::Action::StickL, "L3 (Left Stick)", "Actions & Combat"},
        {Settings::Action::StickR, "R3 (Special)", "Actions & Combat"},
        {Settings::Action::Up, "D-Pad Up", "D-Pad & System"},
        {Settings::Action::Down, "D-Pad Down", "D-Pad & System"},
        {Settings::Action::Left, "D-Pad Left", "D-Pad & System"},
        {Settings::Action::Right, "D-Pad Right", "D-Pad & System"},
        {Settings::Action::Plus, "+ (Map / Start)", "D-Pad & System"},
        {Settings::Action::Minus, "- (Options)", "D-Pad & System"},
        {Settings::Action::Home, "HOME", "D-Pad & System"},
    }};
    return Order;
}

const char* ActionDisplayLabel(Settings::Action Act) {
    for (const auto& Entry : KeybindActionOrder()) {
        if (Entry.Act == Act) return Entry.Label;
    }
    return "Unknown";
}

bool IsValidKeyBinding(int Binding) {
    if (Binding == Settings::Unbound) return true;
    if (Binding > 0 && Binding < 512) return true;
    return Binding >= Settings::MouseBase + 1 && Binding <= Settings::MouseBase + 5;
}

bool IsValidPadBinding(int Binding) {
    if (Binding == Settings::Unbound) return true;
    if (Binding == Settings::PadTriggerLeft || Binding == Settings::PadTriggerRight) return true;
    return Binding >= 0 && Binding < Settings::PadTouchpad;
}

std::string FormatKeyBinding(int Binding) {
    if (Binding == Settings::Unbound) return "Unbound";
    switch (Binding) {
    case Settings::MouseBase + 1: return "Mouse Left";
    case Settings::MouseBase + 2: return "Mouse Middle";
    case Settings::MouseBase + 3: return "Mouse Right";
    case Settings::MouseBase + 4: return "Mouse X1";
    case Settings::MouseBase + 5: return "Mouse X2";
    default: break;
    }
    if (Binding > 0 && Binding < 512) {
#if defined(SPLATPORT_HAVE_SDL3)
        if (const char* Name = SDL_GetScancodeName(static_cast<SDL_Scancode>(Binding)); Name && *Name) {
            return Name;
        }
#endif
        return "Key #" + std::to_string(Binding);
    }
    return "Unbound";
}

std::string FormatPadBinding(int Binding) {
    if (Binding == Settings::Unbound) return "Unbound";
    switch (Binding) {
    case 0: return "A / Cross";
    case 1: return "B / Circle";
    case 2: return "X / Square";
    case 3: return "Y / Triangle";
    case 4: return "Back / Share";
    case 5: return "Guide / Home";
    case 6: return "Start / Options";
    case 7: return "Left Stick (L3)";
    case 8: return "Right Stick (R3)";
    case 9: return "LB / L1";
    case 10: return "RB / R1";
    case 11: return "D-Pad Up";
    case 12: return "D-Pad Down";
    case 13: return "D-Pad Left";
    case 14: return "D-Pad Right";
    case 15: return "Misc / Capture";
    case 16: return "Paddle 1";
    case 17: return "Paddle 2";
    case 18: return "Paddle 3";
    case 19: return "Paddle 4";
    case Settings::PadTriggerLeft: return "Left Trigger (LT / L2)";
    case Settings::PadTriggerRight: return "Right Trigger (RT / R2)";
    default: return "Unbound";
    }
}

bool AssignKeyBinding(Settings::Values& Values, Settings::Action Target, int NewBinding,
                      Settings::Action* OutSwappedWith) {
    if (OutSwappedWith) *OutSwappedWith = Settings::Action::Count;
    const int TargetIdx = static_cast<int>(Target);
    if (TargetIdx < 0 || TargetIdx >= Settings::ActionCount || !IsValidKeyBinding(NewBinding)) return false;

    const int OldBinding = Values.Keys[TargetIdx];
    if (OldBinding == NewBinding) return false;

    if (NewBinding != Settings::Unbound) {
        for (int I = 0; I < Settings::ActionCount; ++I) {
            if (I == TargetIdx) continue;
            if (Values.Keys[I] == NewBinding) {
                Values.Keys[I] = OldBinding;
                if (OutSwappedWith) *OutSwappedWith = static_cast<Settings::Action>(I);
                break;
            }
        }
    }
    Values.Keys[TargetIdx] = NewBinding;
    return true;
}

bool AssignPadBinding(Settings::Values& Values, Settings::Action Target, int NewBinding,
                      Settings::Action* OutSwappedWith) {
    if (OutSwappedWith) *OutSwappedWith = Settings::Action::Count;
    const int TargetIdx = static_cast<int>(Target);
    if (TargetIdx < 0 || TargetIdx >= Settings::FirstMoveAction || !IsValidPadBinding(NewBinding)) return false;

    const int OldBinding = Values.Pad[TargetIdx];
    if (OldBinding == NewBinding) return false;

    if (NewBinding != Settings::Unbound) {
        for (int I = 0; I < Settings::FirstMoveAction; ++I) {
            if (I == TargetIdx) continue;
            if (Values.Pad[I] == NewBinding) {
                Values.Pad[I] = OldBinding;
                if (OutSwappedWith) *OutSwappedWith = static_cast<Settings::Action>(I);
                break;
            }
        }
    }
    Values.Pad[TargetIdx] = NewBinding;
    return true;
}

} // namespace SplatPortEngine::Runtime::Detail
