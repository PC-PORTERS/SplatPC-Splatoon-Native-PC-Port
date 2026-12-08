#include "Runtime/Ui/SubSettings/SubSettingRegistrar.hpp"
#include "Runtime/Ui/SubSettings/DisplaySubSetting.hpp"
#include "Runtime/Ui/SubSettings/ModsSubSetting.hpp"

namespace SplatPortEngine::Renderer::Ui::Detail {

void RegisterBuiltInSubSettings(SubSettingRegistrar& Registrar) {
    Registrar.Add<DisplaySubSetting>();
    Registrar.Add<ModsSubSetting>();
}

} // namespace SplatPortEngine::Renderer::Ui::Detail
