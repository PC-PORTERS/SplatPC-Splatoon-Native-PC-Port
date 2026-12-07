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

void StartCapture(KeybindUiState& State, CaptureMode Mode, Settings::Action Target) {
    State.Mode = Mode;
    State.Target = Target;
    State.StatusMessage.clear();
    State.StatusIsWarning = false;
    Renderer::Ui::SetInputCaptureActive(true);
}

void StopCapture(KeybindUiState& State) {
    State.Mode = CaptureMode::None;
    Renderer::Ui::SetInputCaptureActive(false);
}

std::string FormatBoundMessage(Settings::Action Target, const std::string& BindingName, Settings::Action Swapped) {
    std::string Msg = std::string("Bound '") + ActionDisplayLabel(Target) + "' to " + BindingName;
    if (Swapped != Settings::Action::Count) {
        Msg += std::string(" (swapped with '") + ActionDisplayLabel(Swapped) + "')";
    }
    Msg += ".";
    return Msg;
}

void ProcessCapturedEvents(KeybindUiState& State, Settings::Values& Values) {
    if (State.Mode == CaptureMode::None) return;
    if (!Renderer::Ui::IsInputCaptureActive()) {
        State.Mode = CaptureMode::None;
        return;
    }

#if defined(SPLATPORT_HAVE_SDL3)
    SDL_Event Ev{};
    while (Renderer::Ui::PollCapturedSdlEvent(Ev)) {
        if (State.Mode == CaptureMode::Key) {
            if (Ev.type == SDL_EVENT_KEY_DOWN) {
                if (Ev.key.scancode == SDL_SCANCODE_ESCAPE) {
                    StopCapture(State);
                    State.StatusMessage = "Rebind cancelled.";
                    State.StatusIsWarning = false;
                    break;
                }
                const int Code = static_cast<int>(Ev.key.scancode);
                if (IsValidKeyBinding(Code)) {
                    Settings::Action Swapped = Settings::Action::Count;
                    if (AssignKeyBinding(Values, State.Target, Code, &Swapped)) {
                        Settings::Set(Values);
                        State.StatusMessage = FormatBoundMessage(State.Target, FormatKeyBinding(Code), Swapped);
                    } else {
                        State.StatusMessage = "Binding unchanged.";
                    }
                    State.StatusIsWarning = false;
                    StopCapture(State);
                    break;
                }
            } else if (Ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
                const int Code = Settings::MouseBase + static_cast<int>(Ev.button.button);
                if (IsValidKeyBinding(Code)) {
                    Settings::Action Swapped = Settings::Action::Count;
                    if (AssignKeyBinding(Values, State.Target, Code, &Swapped)) {
                        Settings::Set(Values);
                        State.StatusMessage = FormatBoundMessage(State.Target, FormatKeyBinding(Code), Swapped);
                    } else {
                        State.StatusMessage = "Binding unchanged.";
                    }
                    State.StatusIsWarning = false;
                    StopCapture(State);
                    break;
                }
            }
        } else if (State.Mode == CaptureMode::Pad) {
            if ((Ev.type == SDL_EVENT_KEY_DOWN && Ev.key.scancode == SDL_SCANCODE_ESCAPE) ||
                Ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
                StopCapture(State);
                State.StatusMessage = "Rebind cancelled.";
                State.StatusIsWarning = false;
                break;
            }
            if (Ev.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
                const int Btn = static_cast<int>(Ev.gbutton.button);
                if (Btn == Settings::PadTouchpad) {
                    State.StatusMessage = "Touchpad is reserved for the Settings menu.";
                    State.StatusIsWarning = true;
                    continue;
                }
                if (IsValidPadBinding(Btn)) {
                    Settings::Action Swapped = Settings::Action::Count;
                    if (AssignPadBinding(Values, State.Target, Btn, &Swapped)) {
                        Settings::Set(Values);
                        State.StatusMessage = FormatBoundMessage(State.Target, FormatPadBinding(Btn), Swapped);
                    } else {
                        State.StatusMessage = "Binding unchanged.";
                    }
                    State.StatusIsWarning = false;
                    StopCapture(State);
                    break;
                }
            } else if (Ev.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
                int Btn = Settings::Unbound;
                if (Ev.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER && Ev.gaxis.value > 16384) {
                    Btn = Settings::PadTriggerLeft;
                } else if (Ev.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER && Ev.gaxis.value > 16384) {
                    Btn = Settings::PadTriggerRight;
                }
                if (Btn != Settings::Unbound) {
                    Settings::Action Swapped = Settings::Action::Count;
                    if (AssignPadBinding(Values, State.Target, Btn, &Swapped)) {
                        Settings::Set(Values);
                        State.StatusMessage = FormatBoundMessage(State.Target, FormatPadBinding(Btn), Swapped);
                    } else {
                        State.StatusMessage = "Binding unchanged.";
                    }
                    State.StatusIsWarning = false;
                    StopCapture(State);
                    break;
                }
            }
        }
    }
#endif
}

} // namespace SplatPortEngine::Runtime::Detail
