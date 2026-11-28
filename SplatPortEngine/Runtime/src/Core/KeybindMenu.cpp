#include "Core/KeybindMenu.hpp"
#include "Cafe/Vpad.hpp"
#include "Ui/ImGuiOverlay.hpp"

#include <imgui.h>

#if defined(SPLATPORT_HAVE_SDL3)
#include <SDL3/SDL.h>
#endif

#include <algorithm>
#include <cstring>

namespace SplatPortEngine::Runtime::Detail {

namespace {

enum class CaptureMode { None, Key, Pad };

struct KeybindUiState {
    CaptureMode Mode{CaptureMode::None};
    Settings::Action Target{Settings::Action::A};
    int ActiveSubTab{0};
    std::string StatusMessage;
    bool StatusIsWarning{false};
};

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

void DrawBindingsTable(KeybindUiState& State, Settings::Values& Values, bool ControllerMode) {
    const float FooterHeight = ImGui::GetFrameHeightWithSpacing() * 3.0f;
    const float TableHeight = std::max(180.0f, ImGui::GetContentRegionAvail().y - FooterHeight);

    const ImGuiTableFlags Flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_ScrollY |
                                  ImGuiTableFlags_SizingFixedFit;
    if (!ImGui::BeginTable(ControllerMode ? "##pad_bindings_table" : "##key_bindings_table", 3, Flags,
                           ImVec2(0.0f, TableHeight))) {
        return;
    }

    ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthStretch, 1.0f);
    ImGui::TableSetupColumn("Binding", ImGuiTableColumnFlags_WidthFixed, 195.0f);
    ImGui::TableSetupColumn("Clear", ImGuiTableColumnFlags_WidthFixed, 56.0f);
    ImGui::TableHeadersRow();

    const char* CurrentSection = nullptr;
    const CaptureMode ExpectedMode = ControllerMode ? CaptureMode::Pad : CaptureMode::Key;
    const bool CapturingAny = State.Mode != CaptureMode::None;

    for (const auto& Entry : KeybindActionOrder()) {
        const int Idx = static_cast<int>(Entry.Act);
        if (ControllerMode && Idx >= Settings::FirstMoveAction) continue;

        if (!CurrentSection || std::strcmp(CurrentSection, Entry.Section) != 0) {
            CurrentSection = Entry.Section;
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextDisabled("%s", CurrentSection);
        }

        ImGui::PushID(Idx);
        ImGui::TableNextRow();

        ImGui::TableSetColumnIndex(0);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(Entry.Label);

        const int Binding = ControllerMode ? Values.Pad[Idx] : Values.Keys[Idx];
        const bool IsCapturingThis = (State.Mode == ExpectedMode && State.Target == Entry.Act);

        ImGui::TableSetColumnIndex(1);
        std::string BtnText;
        if (IsCapturingThis) {
            BtnText = ControllerMode ? "Press button... (Esc)" : "Press key / click...";
        } else {
            BtnText = ControllerMode ? FormatPadBinding(Binding) : FormatKeyBinding(Binding);
        }

        bool PushedColor = false;
        if (IsCapturingThis) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.72f, 0.48f, 0.12f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.82f, 0.56f, 0.16f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.65f, 0.42f, 0.10f, 1.0f));
            PushedColor = true;
        } else if (Binding == Settings::Unbound) {
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        }

        ImGui::BeginDisabled(CapturingAny && !IsCapturingThis);
        if (ImGui::Button((BtnText + "##bind").c_str(), ImVec2(-1.0f, 0.0f))) {
            if (IsCapturingThis) {
                StopCapture(State);
                State.StatusMessage = "Rebind cancelled.";
                State.StatusIsWarning = false;
            } else {
                StartCapture(State, ExpectedMode, Entry.Act);
            }
        }
        ImGui::EndDisabled();

        if (PushedColor) {
            ImGui::PopStyleColor(3);
        } else if (Binding == Settings::Unbound) {
            ImGui::PopStyleColor(1);
        }

        ImGui::TableSetColumnIndex(2);
        ImGui::BeginDisabled(CapturingAny || Binding == Settings::Unbound);
        if (ImGui::Button("Clear##clr", ImVec2(-1.0f, 0.0f))) {
            if (ControllerMode)
                AssignPadBinding(Values, Entry.Act, Settings::Unbound);
            else
                AssignKeyBinding(Values, Entry.Act, Settings::Unbound);
            Settings::Set(Values);
            State.StatusMessage = std::string("Cleared '") + Entry.Label + "'.";
            State.StatusIsWarning = false;
        }
        ImGui::EndDisabled();

        ImGui::PopID();
    }

    ImGui::EndTable();
}

} // namespace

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

void ResetKeyBindingsToDefaults(Settings::Values& Values) {
    std::array<int, Settings::ActionCount> DefKeys{};
    std::array<int, Settings::ActionCount> DefPad{};
    Settings::DefaultBindings(DefKeys, DefPad);
    Values.Keys = DefKeys;
}

void ResetPadBindingsToDefaults(Settings::Values& Values) {
    std::array<int, Settings::ActionCount> DefKeys{};
    std::array<int, Settings::ActionCount> DefPad{};
    Settings::DefaultBindings(DefKeys, DefPad);
    Values.Pad = DefPad;
}

int DrawKeybindsTab(const SplatModUi*, void*) {
    static KeybindUiState State;
    Settings::Values Values = Settings::Get();
    ProcessCapturedEvents(State, Values);

    if (ImGui::BeginTabBar("##keybinds_mode_tabs")) {
        if (ImGui::BeginTabItem("Keyboard & Mouse")) {
            if (State.ActiveSubTab != 0) {
                State.ActiveSubTab = 0;
                if (State.Mode != CaptureMode::None) StopCapture(State);
            }
            ImGui::TextWrapped("Click a binding button, then press a key or mouse button (Esc to cancel).");
            ImGui::Spacing();
            DrawBindingsTable(State, Values, false);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Controller")) {
            if (State.ActiveSubTab != 1) {
                State.ActiveSubTab = 1;
                if (State.Mode != CaptureMode::None) StopCapture(State);
            }
            const auto* Ctrl = Cafe::GetController(0);
#if defined(SPLATPORT_HAVE_SDL3)
            if (Ctrl && Ctrl->Name[0] != '\0')
                ImGui::TextColored(ImVec4(0.45f, 0.90f, 0.45f, 1.0f), "Controller: %s", Ctrl->Name);
            else
                ImGui::TextDisabled("No controller connected (analog sticks map automatically).");
#else
            (void)Ctrl;
            ImGui::TextDisabled("Analog sticks map automatically.");
#endif
            ImGui::TextWrapped("Click a binding button, then press a button or trigger (Esc or click to cancel).");
            ImGui::Spacing();
            DrawBindingsTable(State, Values, true);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }

    ImGui::Spacing();
    if (State.Mode == CaptureMode::Key) {
        ImGui::TextColored(ImVec4(0.95f, 0.80f, 0.30f, 1.0f),
                           "Listening for key or mouse button for '%s'... (Esc to cancel)",
                           ActionDisplayLabel(State.Target));
    } else if (State.Mode == CaptureMode::Pad) {
        ImGui::TextColored(ImVec4(0.95f, 0.80f, 0.30f, 1.0f),
                           "Listening for controller button or trigger for '%s'... (Esc / click to cancel)",
                           ActionDisplayLabel(State.Target));
    } else if (!State.StatusMessage.empty()) {
        const ImVec4 Color =
            State.StatusIsWarning ? ImVec4(0.95f, 0.65f, 0.30f, 1.0f) : ImVec4(0.55f, 0.90f, 0.55f, 1.0f);
        ImGui::TextColored(Color, "%s", State.StatusMessage.c_str());
    } else {
        ImGui::TextDisabled("Changes are saved automatically to settings.ini.");
    }

    ImGui::BeginDisabled(State.Mode != CaptureMode::None);
    const char* ResetLabel =
        (State.ActiveSubTab == 0) ? "Reset Keyboard & Mouse to Defaults" : "Reset Controller to Defaults";
    if (ImGui::Button(ResetLabel)) {
        if (State.ActiveSubTab == 0) {
            ResetKeyBindingsToDefaults(Values);
            State.StatusMessage = "Reset Keyboard & Mouse bindings to defaults.";
        } else {
            ResetPadBindingsToDefaults(Values);
            State.StatusMessage = "Reset Controller bindings to defaults.";
        }
        State.StatusIsWarning = false;
        Settings::Set(Values);
    }
    ImGui::EndDisabled();

    return SPLATMOD_MENU_STAY;
}

} // namespace SplatPortEngine::Runtime::Detail
