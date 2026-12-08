#pragma once

#include "Ui/SubSetting.hpp"

#include <string>

namespace SplatPortEngine::Renderer::Ui::Detail {

class ModsSubSetting final : public SubSetting {
public:
    std::string_view Title() const override;
    std::string HeaderTitle() const override;
    int SortOrder() const override;
    SubSettingAction Draw(const SubSettingContext& Context) override;
    void OnDeactivate() override;
    void OnMenuClosed() override;

private:
    void ResetState();

    SplatModHookHandle EmbeddedModPage{0u};
    std::string ModToggleError;
    std::string ConfirmDeleteModId;
};

} // namespace SplatPortEngine::Renderer::Ui::Detail
