#include "Core/KeybindMenu.hpp"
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

} // namespace SplatPortEngine::Runtime::Detail
