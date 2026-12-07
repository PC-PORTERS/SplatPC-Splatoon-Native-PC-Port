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
