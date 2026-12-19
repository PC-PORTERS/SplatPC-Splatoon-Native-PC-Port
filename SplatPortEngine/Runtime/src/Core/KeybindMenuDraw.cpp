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
void DrawBindingsTable(KeybindUiState& State, Settings::Values& Values, bool ControllerMode) {
    const float Scale = std::max(0.5f, ImGui::GetIO().FontGlobalScale);
    const float FooterHeight = ImGui::GetFrameHeightWithSpacing() * 3.0f;
    const float TableHeight = std::max(180.0f * Scale, ImGui::GetContentRegionAvail().y - FooterHeight);

    const ImGuiTableFlags Flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_ScrollY |
                                  ImGuiTableFlags_SizingFixedFit;
    if (!ImGui::BeginTable(ControllerMode ? "##pad_bindings_table" : "##key_bindings_table", 3, Flags,
                           ImVec2(0.0f, TableHeight))) {
        return;
    }

    const float AvailW = ImGui::GetContentRegionAvail().x;
    float BindingW = 195.0f * Scale;
    float ClearW = 56.0f * Scale;
    const float MinActionW = std::min(AvailW * 0.40f, 160.0f * Scale);
    const float MaxFixedW = std::max(0.0f, AvailW - MinActionW);
    if (MaxFixedW > 0.0f && BindingW + ClearW > MaxFixedW) {
        const float Ratio = MaxFixedW / (BindingW + ClearW);
        BindingW *= Ratio;
        ClearW *= Ratio;
    }

    ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthStretch, 1.0f);
    ImGui::TableSetupColumn("Binding", ImGuiTableColumnFlags_WidthFixed, BindingW);
    ImGui::TableSetupColumn("Clear", ImGuiTableColumnFlags_WidthFixed, ClearW);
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

} // namespace SplatPortEngine::Runtime::Detail
