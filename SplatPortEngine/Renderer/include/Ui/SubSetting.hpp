#pragma once

#include "SplatModApi.hpp"

#include <string>
#include <string_view>

namespace SplatPortEngine::Renderer::Ui {

enum class SubSettingAction {
    Stay,
    Back,
    CloseMenu,
    RequestQuit,
};

inline SubSettingAction SubSettingActionFromModResult(int Result) {
    switch (Result) {
    case SPLATMOD_MENU_BACK: return SubSettingAction::Back;
    case SPLATMOD_MENU_QUIT: return SubSettingAction::RequestQuit;
    case SPLATMOD_MENU_CLOSE: return SubSettingAction::CloseMenu;
    default: return SubSettingAction::Stay;
    }
}

struct SubSettingContext {
    const SplatModUi* ModUi{nullptr};
};

class SubSetting {
public:
    virtual ~SubSetting() = default;

    SubSetting(const SubSetting&) = delete;
    SubSetting& operator=(const SubSetting&) = delete;
    SubSetting(SubSetting&&) = delete;
    SubSetting& operator=(SubSetting&&) = delete;

    virtual std::string_view Title() const = 0;
    virtual SubSettingAction Draw(const SubSettingContext& Context) = 0;

    virtual std::string HeaderTitle() const { return std::string(Title()); }
    virtual const char* StatusBadge() const { return nullptr; }
    virtual int SortOrder() const { return 500; }
    virtual bool IsVisible() const { return true; }
    virtual void OnActivate() {}
    virtual void OnDeactivate() {}
    virtual void OnMenuClosed() {}

    SplatModHookHandle Handle() const { return RegistrationHandle; }

protected:
    SubSetting() = default;

private:
    friend class SubSettingRegistry;
    SplatModHookHandle RegistrationHandle{0u};
};

} // namespace SplatPortEngine::Renderer::Ui
