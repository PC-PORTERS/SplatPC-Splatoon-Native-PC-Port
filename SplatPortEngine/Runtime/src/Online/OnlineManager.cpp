#include "Online/OnlineManager.hpp"
#include "Online/Backends/Offline/OfflineBackend.hpp"
#include "Online/OnlineBackendRegistry.hpp"
#include "Online/OnlineSettings.hpp"
#include "Utils.hpp"

#include <fstream>

namespace SplatPortEngine::Runtime::Online {

namespace ManagerDetail {

struct StoredLaunchPrefs {
    std::string BackendId;
    bool HasBackendId{false};
    bool PromptOnLaunch{false};
};

StoredLaunchPrefs ReadLaunchPrefs(const std::filesystem::path& SettingsPath) {
    StoredLaunchPrefs Prefs;
    std::ifstream In(SettingsPath, std::ios::binary);
    if (!In) return Prefs;

    const SettingMap Map = ParseSettingsStream(In);
    if (const auto It = Map.find("online_backend"); It != Map.end() && !It->second.empty()) {
        Prefs.BackendId = Utils::ToLower(Utils::Trim(It->second));
        Prefs.HasBackendId = true;
    }
    if (const auto It = Map.find("online_prompt_on_launch"); It != Map.end() && !It->second.empty()) {
        const std::string Lower = Utils::ToLower(Utils::Trim(It->second));
        Prefs.PromptOnLaunch = (Lower == "1" || Lower == "true" || Lower == "on" || Lower == "yes");
    }
    return Prefs;
}

} // namespace ManagerDetail

OnlineManager::State& OnlineManager::SharedState() {
    static State Instance;
    return Instance;
}

std::atomic<bool>& OnlineManager::OnlineFlag() {
    static std::atomic<bool> Flag{false};
    return Flag;
}

std::atomic<Backends::OnlineBackend*>& OnlineManager::BackendPtr() {
    static std::atomic<Backends::OnlineBackend*> Ptr{nullptr};
    return Ptr;
}

Backends::OnlineBackend& OnlineManager::EnsureFallbackLocked(State& S) {
    if (!S.Fallback) {
        S.Fallback = std::make_unique<Backends::Offline::OfflineBackend>();
        if (!S.SettingsPath.empty()) S.Fallback->LoadConfig(S.SettingsPath);
        S.Fallback->Boot(S.SettingsPath.empty() ? std::filesystem::path{} : S.SettingsPath.parent_path());
    }
    return *S.Fallback;
}

void OnlineManager::PublishBackendPointers(Backends::OnlineBackend& Backend) {
    BackendPtr().store(&Backend, std::memory_order_release);
    OnlineFlag().store(Backend.IsOnline(), std::memory_order_release);
}

void OnlineManager::Boot(const std::filesystem::path& SettingsPathOverride) {
    auto& Registry = OnlineBackendRegistry::Instance();
    Registry.EnsureBuiltInsRegistered();

    auto& S = SharedState();
    std::lock_guard Lock(S.Mutex);

    if (S.Active) {
        S.Active->Shutdown();
        S.Active.reset();
    }

    S.SettingsPath = SettingsPathOverride.empty() ? SettingsFilePath() : SettingsPathOverride;
    const ManagerDetail::StoredLaunchPrefs Prefs = ManagerDetail::ReadLaunchPrefs(S.SettingsPath);

    S.HasSavedBackend = Prefs.HasBackendId;
    S.PromptOnLaunch = Prefs.PromptOnLaunch;
    S.EnvForced = false;

    std::string SelectedId = Prefs.HasBackendId ? Prefs.BackendId : std::string("offline");
    if (Utils::GetEnvFlag("SPLATPORT_OFFLINE", false)) {
        SelectedId = "offline";
        S.EnvForced = true;
    } else if (const std::string EnvBackend = Utils::ToLower(Utils::Trim(Utils::GetEnv("SPLATPORT_ONLINE_BACKEND")));
               !EnvBackend.empty()) {
        SelectedId = EnvBackend;
        S.EnvForced = true;
    }

    auto Created = Registry.Create(SelectedId);
    if (!Created) {
        if (SelectedId != "offline") {
            Utils::TraceLog(Utils::LogLevel::Warning, "online",
                            "Online backend '%s' is unavailable, falling back to 'offline'", SelectedId.c_str());
        }
        Created = Registry.Create("offline");
        if (!Created) Created = std::make_unique<Backends::Offline::OfflineBackend>();
    }

    Created->LoadConfig(S.SettingsPath);
    Created->Boot(S.SettingsPath.parent_path());

    S.Active = std::move(Created);
    PublishBackendPointers(*S.Active);

    Utils::TraceLog(Utils::LogLevel::Info, "online", "Active online backend: %.*s (online=%s)",
                    int(S.Active->Describe().DisplayName.size()), S.Active->Describe().DisplayName.data(),
                    S.Active->IsOnline() ? "true" : "false");
}

void OnlineManager::Shutdown() {
    auto& S = SharedState();
    std::lock_guard Lock(S.Mutex);

    if (S.Active) {
        S.Active->Shutdown();
        S.Active.reset();
    }
    PublishBackendPointers(EnsureFallbackLocked(S));
}

void OnlineManager::ResetForTests() {
    auto& S = SharedState();
    std::lock_guard Lock(S.Mutex);

    if (S.Active) {
        S.Active->Shutdown();
        S.Active.reset();
    }
    if (S.Fallback) {
        S.Fallback->Shutdown();
        S.Fallback.reset();
    }
    S.SettingsPath.clear();
    S.HasSavedBackend = false;
    S.PromptOnLaunch = false;
    S.EnvForced = false;
    OnlineFlag().store(false, std::memory_order_release);
    BackendPtr().store(nullptr, std::memory_order_release);
}

Backends::OnlineBackend& OnlineManager::ActiveBackend() {
    if (Backends::OnlineBackend* Ptr = BackendPtr().load(std::memory_order_acquire)) return *Ptr;

    auto& S = SharedState();
    std::lock_guard Lock(S.Mutex);
    if (S.Active) {
        PublishBackendPointers(*S.Active);
        return *S.Active;
    }
    auto& Fallback = EnsureFallbackLocked(S);
    PublishBackendPointers(Fallback);
    return Fallback;
}

std::string OnlineManager::ActiveBackendId() {
    return std::string(ActiveBackend().Describe().Id);
}

bool OnlineManager::HasSavedBackendSelection() {
    auto& S = SharedState();
    std::lock_guard Lock(S.Mutex);
    return S.HasSavedBackend;
}

bool OnlineManager::PromptOnLaunch() {
    auto& S = SharedState();
    std::lock_guard Lock(S.Mutex);
    return S.PromptOnLaunch;
}

bool OnlineManager::SetPromptOnLaunch(bool Enabled) {
    auto& S = SharedState();
    std::lock_guard Lock(S.Mutex);
    S.PromptOnLaunch = Enabled;
    const std::filesystem::path Path = S.SettingsPath.empty() ? SettingsFilePath() : S.SettingsPath;
    return UpdateSettingsFile({{"online_prompt_on_launch", Enabled ? "1" : "0"}}, Path);
}

bool OnlineManager::NeedsStartupPrompt() {
    auto& S = SharedState();
    std::lock_guard Lock(S.Mutex);
    if (S.EnvForced) return false;
    if (!S.HasSavedBackend || S.PromptOnLaunch) return true;
    return S.Active && S.Active->NeedsStartupPrompt();
}

bool OnlineManager::SaveStartupSelection(std::string_view BackendId, Backends::OnlineBackend& ConfigSource,
                                         bool PromptAtLaunch) {
    auto& Registry = OnlineBackendRegistry::Instance();
    Registry.EnsureBuiltInsRegistered();
    if (!Registry.Contains(BackendId)) return false;

    auto& S = SharedState();
    std::lock_guard Lock(S.Mutex);
    const std::filesystem::path Path = S.SettingsPath.empty() ? SettingsFilePath() : S.SettingsPath;
    S.HasSavedBackend = true;
    S.PromptOnLaunch = PromptAtLaunch;

    bool Ok = UpdateSettingsFile(
        {{"online_backend", std::string(BackendId)}, {"online_prompt_on_launch", PromptAtLaunch ? "1" : "0"}}, Path);
    Ok &= ConfigSource.SaveConfig(Path);
    return Ok;
}

std::filesystem::path OnlineManager::ActiveSettingsPath() {
    auto& S = SharedState();
    std::lock_guard Lock(S.Mutex);
    return S.SettingsPath.empty() ? SettingsFilePath() : S.SettingsPath;
}

} // namespace SplatPortEngine::Runtime::Online
