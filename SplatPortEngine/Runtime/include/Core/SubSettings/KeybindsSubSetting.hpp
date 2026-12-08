#pragma once

#include "Core/KeybindMenuDetail.hpp"
#include "Ui/SubSetting.hpp"

namespace SplatPortEngine::Runtime::Detail {

class KeybindsSubSetting final : public Renderer::Ui::SubSetting {
public:
    std::string_view Title() const override;
    int SortOrder() const override;
    Renderer::Ui::SubSettingAction Draw(const Renderer::Ui::SubSettingContext& Context) override;
    void OnDeactivate() override;
    void OnMenuClosed() override;

private:
    KeybindUiState State{};
};

} // namespace SplatPortEngine::Runtime::Detail
