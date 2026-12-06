#pragma once

#include "Core/Settings.hpp"
#include "SplatModApi.hpp"

#include <array>
#include <string>

namespace SplatPortEngine::Runtime::Detail {

struct KeybindActionInfo {
    Settings::Action Act;
    const char* Label;
    const char* Section;
};

const std::array<KeybindActionInfo, Settings::ActionCount>& KeybindActionOrder();
const char* ActionDisplayLabel(Settings::Action Act);

std::string FormatKeyBinding(int Binding);
std::string FormatPadBinding(int Binding);

bool IsValidKeyBinding(int Binding);
bool IsValidPadBinding(int Binding);

bool AssignKeyBinding(Settings::Values& Values, Settings::Action Target, int NewBinding,
                      Settings::Action* OutSwappedWith = nullptr);
bool AssignPadBinding(Settings::Values& Values, Settings::Action Target, int NewBinding,
                      Settings::Action* OutSwappedWith = nullptr);

void ResetKeyBindingsToDefaults(Settings::Values& Values);
void ResetPadBindingsToDefaults(Settings::Values& Values);

int DrawKeybindsTab(const SplatModUi* Ui, void*);

} // namespace SplatPortEngine::Runtime::Detail
