#include "IdleLookAroundState.hpp"
#include "Utils.hpp"

namespace SplatPortEngine::Mods::IdleLookAround {

static bool ParseEnvEnabled(const char* EnvName, bool DefaultValue) {
    const std::string Value = Utils::GetEnv(EnvName);
    if (Value.empty()) return DefaultValue;
    return Value[0] != '0';
}

static int DrawMenuPage(const SplatModUi* Ui, void*) {
    ModState& State = GetModState();
    Ui->separator_text(Ui->user, "Idle Look-Around");

    if (!State.Addrs.Supported) {
        Ui->text_wrapped(Ui->user, "Disabled: these animation hooks are only validated for Splatoon v16.");
        return SPLATMOD_MENU_STAY;
    }

    bool Enabled = State.LookAroundEnabled.load(std::memory_order_relaxed);
    if (Ui->checkbox(Ui->user, "Play WaitHold_Nrml_LookAround when idle", &Enabled)) {
        if (Enabled && !State.HooksArmed) ArmGuestHooks();
        State.LookAroundEnabled.store(Enabled, std::memory_order_relaxed);
    }

    size_t TrackedControllers = 0u;
    size_t TrackedMotions = 0u;
    {
        std::lock_guard Lock(State.IdleMutex);
        TrackedControllers = State.WaitHoldMap.size();
        TrackedMotions = State.IdleMap.size();
    }

    char InfoBuf[128];
    std::snprintf(InfoBuf, sizeof(InfoBuf), "Controllers tracked: %zu | Motions: %zu", TrackedControllers,
                  TrackedMotions);
    Ui->text(Ui->user, InfoBuf);
    Ui->text(Ui->user, State.LogFile ? "Trace log: active (SPLATPORT_ANIM_LOG)" : "Trace log: off");
    return SPLATMOD_MENU_STAY;
}

static const char* MenuStatus(void*) {
    const ModState& State = GetModState();
    if (!State.Addrs.Supported) return "Unsupported (v288)";
    return State.LookAroundEnabled.load(std::memory_order_relaxed) ? "On" : "Off";
}

} // namespace SplatPortEngine::Mods::IdleLookAround

SPLATMOD_EXPORT const SplatModInfo* splatmod_info(void) {
    static const SplatModInfo Info = {
        SPLATMOD_ABI_VERSION, "splatport.idle_lookaround", "Idle Look-Around", "1.0.0", "SplatPortEngine",
    };
    return &Info;
}

SPLATMOD_EXPORT bool splatmod_init(const SplatModHost* Host) {
    using namespace SplatPortEngine::Mods::IdleLookAround;
    if (!Host || Host->abi_version != SPLATMOD_ABI_VERSION) return false;

    ModState& State = GetModState();
    State.Host = Host;
    State.Addrs = ResolveAddresses(Host->game_revision);

    const bool Enabled = ParseEnvEnabled("SPLATPORT_IDLE_LOOKAROUND", true);
    State.LookAroundEnabled.store(State.Addrs.Supported && Enabled, std::memory_order_relaxed);

    if (Host->add_menu_page) {
        State.MenuHandle = Host->add_menu_page("Idle Look-Around", &DrawMenuPage, &MenuStatus, nullptr);
    }

    if (!State.Addrs.Supported) {
        if (Host->log) {
            Host->log(SPLATMOD_LOG_INFO, "idle_lookaround",
                      "Skipping player animation hooks on game revision %u (validated for v16 only)",
                      Host->game_revision);
        }
        return true;
    }

    if (const std::string Path = SplatPortEngine::Utils::GetEnv("SPLATPORT_ANIM_LOG"); !Path.empty()) {
        std::lock_guard Lock(State.LogMutex);
        State.LogFile = std::fopen(Path.c_str(), "w");
    }

    if (Enabled || State.LogFile) ArmGuestHooks();
    return true;
}

SPLATMOD_EXPORT void splatmod_shutdown(void) {
    using namespace SplatPortEngine::Mods::IdleLookAround;
    ModState& State = GetModState();

    if (State.Host && State.Host->unhook_extension && State.MenuHandle) {
        State.Host->unhook_extension(State.MenuHandle);
        State.MenuHandle = 0;
    }

    UnhookAnimHooks();

    {
        std::lock_guard Lock(State.IdleMutex);
        State.WaitHoldMap.clear();
        State.IdleMap.clear();
    }

    {
        std::lock_guard Lock(State.LogMutex);
        if (State.LogFile) {
            std::fclose(State.LogFile);
            State.LogFile = nullptr;
        }
        State.LogLines = 0u;
    }

    State.Host = nullptr;
}
