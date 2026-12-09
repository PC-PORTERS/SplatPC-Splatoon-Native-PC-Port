#pragma once

#include "Online/Backends/OnlineBackend.hpp"

#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>

namespace SplatPortEngine::Runtime::Online {

// Coordinates the active OnlineBackend, lock-free active pointer, and startup selection persistence.
class OnlineManager {
public:
    static void Boot(const std::filesystem::path& SettingsPathOverride = {});
    static void Shutdown();
    static void ResetForTests();

    // Hot-path queries (single atomic read, no mutex).
    static bool IsOnline() { return OnlineFlag().load(std::memory_order_acquire); }
    static Backends::OnlineBackend& ActiveBackend();
    static std::string ActiveBackendId();

    static bool HasSavedBackendSelection();
    static bool PromptOnLaunch();
    static bool SetPromptOnLaunch(bool Enabled);
    static bool NeedsStartupPrompt();

    static bool SaveStartupSelection(std::string_view BackendId, Backends::OnlineBackend& ConfigSource,
                                     bool PromptAtLaunch);
    static std::filesystem::path ActiveSettingsPath();

private:
    struct State {
        std::mutex Mutex;
        std::unique_ptr<Backends::OnlineBackend> Active;
        std::unique_ptr<Backends::OnlineBackend> Fallback;
        std::filesystem::path SettingsPath;
        bool HasSavedBackend{false};
        bool PromptOnLaunch{false};
        bool EnvForced{false};
    };

    static State& SharedState();
    static std::atomic<bool>& OnlineFlag();
    static std::atomic<Backends::OnlineBackend*>& BackendPtr();
    static Backends::OnlineBackend& EnsureFallbackLocked(State& S);
    static void PublishBackendPointers(Backends::OnlineBackend& Backend);
};

} // namespace SplatPortEngine::Runtime::Online
