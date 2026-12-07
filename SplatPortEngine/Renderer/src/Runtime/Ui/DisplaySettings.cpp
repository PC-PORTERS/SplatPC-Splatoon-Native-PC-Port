#include "Ui/DisplaySettings.hpp"
#include "Ui/ImGuiOverlay.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>

namespace SplatPortEngine::Renderer::Ui {

namespace Detail {

std::mutex ConfigFileMutex;

} // namespace Detail

DisplayConfig& GetDisplayConfig() {
    static DisplayConfig Config;
    return Config;
}

void LoadDisplayConfig(const std::string& Path) {
    if (Path.empty()) return;
    std::lock_guard Lock(Detail::ConfigFileMutex);
    const auto Text = Utils::ReadTextFile(Path);
    if (!Text) return;

    auto& Cfg = GetDisplayConfig();
    std::istringstream Stream(*Text);
    std::string Line;
    bool SawTargetW = false;
    bool SawTargetH = false;
    bool SawAaMode = false;
    bool LegacyAa = true;
    while (std::getline(Stream, Line)) {
        const auto Eq = Line.find('=');
        if (Eq == std::string::npos) continue;
        const std::string Key = Utils::Trim(std::string_view(Line).substr(0u, Eq));
        const std::string Val = Utils::Trim(std::string_view(Line).substr(Eq + 1u));
        const bool BoolVal = (Val == "1" || Utils::ToLower(Val) == "true");
        if (Key == "fullscreen")
            Cfg.Fullscreen.store(BoolVal, std::memory_order_relaxed);
        else if (Key == "borderless")
            Cfg.Borderless.store(BoolVal, std::memory_order_relaxed);
        else if (Key == "gsync")
            Cfg.Gsync.store(BoolVal, std::memory_order_relaxed);
        else if (Key == "fps120")
            Cfg.Fps120.store(BoolVal, std::memory_order_relaxed);
        else if (Key == "fps180")
            Cfg.Fps180.store(BoolVal, std::memory_order_relaxed);
        else if (Key == "force_native_aspect")
            Cfg.ForceNativeAspect.store(BoolVal, std::memory_order_relaxed);
        else if (Key == "max_anisotropy")
            Cfg.MaxAnisotropy.store(std::atoi(Val.c_str()), std::memory_order_relaxed);
        else if (Key == "anisotropic_filtering")
            Cfg.AnisotropicFiltering.store(SanitizeAnisotropy(std::atoi(Val.c_str())), std::memory_order_relaxed);
        else if (Key == "antialiasing")
            LegacyAa = BoolVal;
        else if (Key == "aa_mode") {
            if (const int Parsed = ParseAaMode(Utils::ToLower(Val)); Parsed >= 0) {
                Cfg.AaMode.store(Parsed, std::memory_order_relaxed);
                SawAaMode = true;
            }
        } else if (Key == "upscaler") {
            if (const int Parsed = ParseUpscalerMode(Utils::ToLower(Val)); Parsed >= 0) {
                Cfg.Upscaler.store(Parsed, std::memory_order_relaxed);
            }
        } else if (Key == "upscaler_sharpness")
            Cfg.UpscalerSharpness.store(std::clamp(std::atoi(Val.c_str()), 0, 100), std::memory_order_relaxed);
        else if (Key == "target_width") {
            Cfg.TargetWidth.store(static_cast<uint32_t>(std::strtoul(Val.c_str(), nullptr, 10)),
                                  std::memory_order_relaxed);
            SawTargetW = true;
        } else if (Key == "target_height") {
            Cfg.TargetHeight.store(static_cast<uint32_t>(std::strtoul(Val.c_str(), nullptr, 10)),
                                   std::memory_order_relaxed);
            SawTargetH = true;
        } else if (Key == "simple_overlay") {
            Cfg.ShowSimpleOverlay.store(BoolVal, std::memory_order_relaxed);
            SetSimpleOverlayVisible(BoolVal);
        } else if (Key == "fps_overlay") {
            Cfg.ShowPerfOverlay.store(BoolVal, std::memory_order_relaxed);
            SetPerfOverlayVisible(BoolVal);
        }
    }
    if (!SawAaMode) {
        Cfg.AaMode.store(static_cast<int>(LegacyAa ? AntiAliasingMode::Fxaa : AntiAliasingMode::Off),
                         std::memory_order_relaxed);
    }
    if (SawTargetW && SawTargetH) {
        Cfg.HasExplicitTargetSize.store(true, std::memory_order_relaxed);
    }
}

void SaveDisplayConfig(const std::string& Path) {
    if (Path.empty()) return;
    std::lock_guard Lock(Detail::ConfigFileMutex);
    const auto& Cfg = GetDisplayConfig();
    static constexpr const char* AaNames[static_cast<int>(AntiAliasingMode::Count)] = {"off", "fxaa", "smaa"};
    static constexpr const char* UpNames[static_cast<int>(UpscalerMode::Count)] = {"off", "fsr", "anime4k"};
    const int AaIdx =
        std::clamp(Cfg.AaMode.load(std::memory_order_relaxed), 0, static_cast<int>(AntiAliasingMode::Count) - 1);
    const int UpIdx =
        std::clamp(Cfg.Upscaler.load(std::memory_order_relaxed), 0, static_cast<int>(UpscalerMode::Count) - 1);
    std::ostringstream Out;
    Out << "fullscreen=" << (Cfg.Fullscreen.load(std::memory_order_relaxed) ? 1 : 0) << '\n';
    Out << "borderless=" << (Cfg.Borderless.load(std::memory_order_relaxed) ? 1 : 0) << '\n';
    Out << "gsync=" << (Cfg.Gsync.load(std::memory_order_relaxed) ? 1 : 0) << '\n';
    Out << "fps120=" << (Cfg.Fps120.load(std::memory_order_relaxed) ? 1 : 0) << '\n';
    Out << "fps180=" << (Cfg.Fps180.load(std::memory_order_relaxed) ? 1 : 0) << '\n';
    Out << "force_native_aspect=" << (Cfg.ForceNativeAspect.load(std::memory_order_relaxed) ? 1 : 0) << '\n';
    Out << "max_anisotropy=" << Cfg.MaxAnisotropy.load(std::memory_order_relaxed) << '\n';
    Out << "anisotropic_filtering=" << Cfg.AnisotropicFiltering.load(std::memory_order_relaxed) << '\n';
    Out << "antialiasing=" << (AaIdx != static_cast<int>(AntiAliasingMode::Off) ? 1 : 0) << '\n';
    Out << "aa_mode=" << AaNames[AaIdx] << '\n';
    Out << "upscaler=" << UpNames[UpIdx] << '\n';
    Out << "upscaler_sharpness=" << Cfg.UpscalerSharpness.load(std::memory_order_relaxed) << '\n';
    Out << "target_width=" << Cfg.TargetWidth.load(std::memory_order_relaxed) << '\n';
    Out << "target_height=" << Cfg.TargetHeight.load(std::memory_order_relaxed) << '\n';
    Out << "simple_overlay=" << (IsSimpleOverlayVisible() ? 1 : 0) << '\n';
    Out << "fps_overlay=" << (IsPerfOverlayVisible() ? 1 : 0) << '\n';
    std::error_code Error;
    const auto Parent = std::filesystem::path(Path).parent_path();
    if (!Parent.empty()) std::filesystem::create_directories(Parent, Error);
    Utils::WriteTextFile(Path, Out.str());
}

} // namespace SplatPortEngine::Renderer::Ui
