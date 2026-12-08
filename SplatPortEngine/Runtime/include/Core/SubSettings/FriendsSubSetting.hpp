#pragma once

#include "Ui/SubSetting.hpp"

#include <map>
#include <string>
#include <vector>

namespace SplatPortEngine::Runtime::Detail {

struct FriendRow {
    std::string Pid;
    std::string Name;
    bool Online{false};
};

struct FriendRequest {
    std::string Pid;
    std::string Name;
};

struct FriendsUiState {
    std::vector<FriendRow> Rows;
    std::vector<FriendRequest> Requests;
    std::map<std::string, double> Answered;
    std::string Message;
    std::string Result;
    double LastReadSec{-10.0};
    char Input[16]{};
};

class FriendsSubSetting final : public Renderer::Ui::SubSetting {
public:
    std::string_view Title() const override;
    const char* StatusBadge() const override;
    int SortOrder() const override;
    Renderer::Ui::SubSettingAction Draw(const Renderer::Ui::SubSettingContext& Context) override;

private:
    FriendsUiState State{};
};

} // namespace SplatPortEngine::Runtime::Detail
