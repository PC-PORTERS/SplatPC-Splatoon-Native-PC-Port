#include "Core/HostBridgeWiring.hpp"
#include "Core/SubSettings/AmiiboSubSetting.hpp"
#include "Core/SubSettings/ControlsSubSetting.hpp"
#include "Core/SubSettings/FriendsSubSetting.hpp"
#include "Core/SubSettings/KeybindsSubSetting.hpp"
#include "Core/SubSettings/OnlineAccountSubSetting.hpp"
#include "Online/OnlineManager.hpp"
#include "Ui/ImGuiOverlay.hpp"
#include "Ui/SubSettingRegistry.hpp"

#include <mutex>

namespace SplatPortEngine::Runtime {

void RegisterRuntimeSubSettings(Renderer::Ui::SubSettingRegistry& Registry) {
    Registry.Register<Detail::ControlsSubSetting>();
    Registry.Register<Detail::KeybindsSubSetting>();
    Registry.Register<Detail::FriendsSubSetting>();
    Registry.Register<Detail::OnlineAccountSubSetting>();
    Registry.Register<Detail::AmiiboSubSetting>();
}

void RegisterDefaultMenuTabs() {
    static std::once_flag Registered;
    std::call_once(Registered, []() {
        auto& Registry = Renderer::Ui::GetSubSettingRegistry();
        Registry.EnsureBuiltInsRegistered();
        RegisterRuntimeSubSettings(Registry);
    });
}

void SyncStartupLoginModal() {
    if (Online::OnlineManager::NeedsStartupPrompt()) {
        Renderer::Ui::SetStartupModal(&Detail::DrawOnlineStartupModal, nullptr, true);
    }
}

} // namespace SplatPortEngine::Runtime
