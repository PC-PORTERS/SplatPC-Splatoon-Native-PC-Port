#pragma once

#include "Core/KeybindMenu.hpp"

#include <string>

namespace SplatPortEngine::Runtime::Detail {

enum class CaptureMode { None, Key, Pad };

struct KeybindUiState {
    CaptureMode Mode{CaptureMode::None};
    Settings::Action Target{Settings::Action::A};
    int ActiveSubTab{0};
    std::string StatusMessage;
    bool StatusIsWarning{false};
};

void StartCapture(KeybindUiState& State, CaptureMode Mode, Settings::Action Target);
void StopCapture(KeybindUiState& State);
std::string FormatBoundMessage(Settings::Action Target, const std::string& BindingName, Settings::Action Swapped);
void ProcessCapturedEvents(KeybindUiState& State, Settings::Values& Values);
void DrawBindingsTable(KeybindUiState& State, Settings::Values& Values, bool ControllerMode);
bool AssignKeyBinding(Settings::Values& Values, Settings::Action Target, int NewBinding,
                      Settings::Action* OutSwappedWith);
bool AssignPadBinding(Settings::Values& Values, Settings::Action Target, int NewBinding,
                      Settings::Action* OutSwappedWith);

} // namespace SplatPortEngine::Runtime::Detail
