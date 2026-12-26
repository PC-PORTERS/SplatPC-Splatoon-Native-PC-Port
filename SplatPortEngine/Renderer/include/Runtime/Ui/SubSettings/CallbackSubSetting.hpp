#pragma once

#include "Ui/ImGuiOverlay.hpp"
#include "Ui/SubSetting.hpp"

#include <string>

namespace SplatPortEngine::Renderer::Ui::Detail {

class CallbackSubSetting final : public SubSetting {
public:
    CallbackSubSetting(std::string TitleValue, SplatModMenuPageCallback DrawCb, SettingsTabStatusCallback StatusCb,
                       void* UserPtr, int Order = 500);

    std::string_view Title() const override;
    const char* StatusBadge() const override;
    int SortOrder() const override;
    SubSettingAction Draw(const SubSettingContext& Context) override;

private:
    std::string TitleValue;
    SplatModMenuPageCallback DrawCb{nullptr};
    SettingsTabStatusCallback StatusCb{nullptr};
    void* UserPtr{nullptr};
    int Order{500};
};

} // namespace SplatPortEngine::Renderer::Ui::Detail
