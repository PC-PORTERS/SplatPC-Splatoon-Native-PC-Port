#include "PresentFxState.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace SplatPortEngine::Mods::PresentFx {

static std::filesystem::path ResolveConfigPath() {
    const ModState& State = GetModState();
    if (State.Host && State.Host->mods_dir) {
        if (const char* Dir = State.Host->mods_dir(); Dir && *Dir) {
            return std::filesystem::path(Dir) / "present_fx.ini";
        }
    }
    return {};
}

int ParseAaMode(const std::string& Value) {
    const std::string Lower = Utils::ToLower(Utils::Trim(Value));
    if (Lower == "0" || Lower == "off") return static_cast<int>(AntiAliasingMode::Off);
    if (Lower == "1" || Lower == "fxaa") return static_cast<int>(AntiAliasingMode::Fxaa);
    if (Lower == "2" || Lower == "smaa") return static_cast<int>(AntiAliasingMode::Smaa);
    return -1;
}

int ParseUpscalerMode(const std::string& Value) {
    const std::string Lower = Utils::ToLower(Utils::Trim(Value));
    if (Lower == "0" || Lower == "off") return static_cast<int>(UpscalerMode::Off);
    if (Lower == "1" || Lower == "fsr" || Lower == "fsr1") return static_cast<int>(UpscalerMode::Fsr);
    if (Lower == "2" || Lower == "anime4k") return static_cast<int>(UpscalerMode::Anime4K);
    return -1;
}

struct ConfigValues {
    int Aa{static_cast<int>(AntiAliasingMode::Fxaa)};
    int Up{static_cast<int>(UpscalerMode::Off)};
    int Sharp{70};
};

static void ApplyConfigEntry(ConfigValues& Values, const std::string& Key, const std::string& Val) {
    if (Key == "aa_mode") {
        if (const int Parsed = ParseAaMode(Val); Parsed >= 0) Values.Aa = Parsed;
    } else if (Key == "upscaler") {
        if (const int Parsed = ParseUpscalerMode(Val); Parsed >= 0) Values.Up = Parsed;
    } else if (Key == "upscaler_sharpness") {
        Values.Sharp = std::clamp(std::atoi(Val.c_str()), 0, 100);
    }
}

static void ReadConfigFile(ConfigValues& Values) {
    const std::filesystem::path Path = ResolveConfigPath();
    if (Path.empty()) return;
    const auto Text = Utils::ReadTextFile(Path.string());
    if (!Text) return;
    std::istringstream Stream(*Text);
    std::string Line;
    while (std::getline(Stream, Line)) {
        const auto Eq = Line.find('=');
        if (Eq == std::string::npos) continue;
        ApplyConfigEntry(Values, Utils::Trim(std::string_view(Line).substr(0u, Eq)),
                         Utils::Trim(std::string_view(Line).substr(Eq + 1u)));
    }
}

static void ApplyLegacyAaEnv(ConfigValues& Values, const std::string& Env) {
    const std::string Lower = Utils::ToLower(Env);
    if (Lower == "0" || Lower == "false" || Lower == "off" || Lower == "no") {
        Values.Aa = static_cast<int>(AntiAliasingMode::Off);
    } else if (Values.Aa == static_cast<int>(AntiAliasingMode::Off)) {
        Values.Aa = static_cast<int>(AntiAliasingMode::Fxaa);
    }
}

static void ApplyEnvOverrides(ConfigValues& Values) {
    if (const std::string Env = Utils::GetEnv({"SPLATPORT_AA_MODE", "RBREW_AA_MODE"}); !Env.empty()) {
        ApplyConfigEntry(Values, "aa_mode", Env);
    }
    if (const std::string Env = Utils::GetEnv({"SPLATPORT_ANTIALIASING", "RBREW_ANTIALIASING"}); !Env.empty()) {
        ApplyLegacyAaEnv(Values, Env);
    }
    if (const std::string Env = Utils::GetEnv({"SPLATPORT_UPSCALER", "RBREW_UPSCALER"}); !Env.empty()) {
        ApplyConfigEntry(Values, "upscaler", Env);
    }
    if (const std::string Env = Utils::GetEnv({"SPLATPORT_UPSCALER_SHARPNESS", "RBREW_UPSCALER_SHARPNESS"});
        !Env.empty()) {
        ApplyConfigEntry(Values, "upscaler_sharpness", Env);
    }
}

void LoadConfig() {
    ModState& State = GetModState();
    ConfigValues Values;
    ReadConfigFile(Values);
    ApplyEnvOverrides(Values);
    const int Aa = Values.Aa;
    const int Up = Values.Up;
    const int Sharp = Values.Sharp;

    State.AaMode.store(Aa, std::memory_order_relaxed);
    State.Upscaler.store(Up, std::memory_order_relaxed);
    State.Sharpness.store(Sharp, std::memory_order_relaxed);
}

bool SaveConfig() {
    const std::filesystem::path Path = ResolveConfigPath();
    if (Path.empty()) return false;
    const ModState& State = GetModState();
    static constexpr const char* AaNames[3] = {"off", "fxaa", "smaa"};
    static constexpr const char* UpNames[3] = {"off", "fsr", "anime4k"};
    const int Aa = std::clamp(State.AaMode.load(std::memory_order_relaxed), 0, 2);
    const int Up = std::clamp(State.Upscaler.load(std::memory_order_relaxed), 0, 2);
    const int Sharp = std::clamp(State.Sharpness.load(std::memory_order_relaxed), 0, 100);
    std::ostringstream Out;
    Out << "aa_mode=" << AaNames[Aa] << '\n';
    Out << "upscaler=" << UpNames[Up] << '\n';
    Out << "upscaler_sharpness=" << Sharp << '\n';
    std::error_code Ec;
    if (!Path.parent_path().empty()) std::filesystem::create_directories(Path.parent_path(), Ec);
    return Utils::WriteTextFile(Path.string(), Out.str());
}

} // namespace SplatPortEngine::Mods::PresentFx
