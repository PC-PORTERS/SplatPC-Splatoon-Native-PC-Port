#pragma once

#include "Ui/SubSetting.hpp"

namespace SplatPortEngine::Renderer::Ui::Detail {

class DisplaySubSetting final : public SubSetting {
public:
    std::string_view Title() const override;
    int SortOrder() const override;
    SubSettingAction Draw(const SubSettingContext& Context) override;

private:
    float PendingImGuiScale{1.0f};
    bool EditingImGuiScale{false};
};

} // namespace SplatPortEngine::Renderer::Ui::Detail
