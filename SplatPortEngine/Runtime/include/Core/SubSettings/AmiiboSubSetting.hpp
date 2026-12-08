#pragma once

#include "Ui/SubSetting.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace SplatPortEngine::Runtime::Detail {

struct AmiiboUiState {
    std::filesystem::path Dir{"amiibo"};
    std::vector<std::filesystem::path> Folders;
    std::vector<std::filesystem::path> Dumps;
    bool Listed{false};
    char PathInput[1024]{};
    std::string Error;
};

class AmiiboSubSetting final : public Renderer::Ui::SubSetting {
public:
    std::string_view Title() const override;
    int SortOrder() const override;
    Renderer::Ui::SubSettingAction Draw(const Renderer::Ui::SubSettingContext& Context) override;

private:
    AmiiboUiState State{};
};

} // namespace SplatPortEngine::Runtime::Detail
