#pragma once

#include "Ui/SubSetting.hpp"

namespace SplatPortEngine::Runtime::Detail {

class ControlsSubSetting final : public Renderer::Ui::SubSetting {
public:
    std::string_view Title() const override;
    int SortOrder() const override;
    Renderer::Ui::SubSettingAction Draw(const Renderer::Ui::SubSettingContext& Context) override;
};

} // namespace SplatPortEngine::Runtime::Detail
