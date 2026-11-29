#include "PlazaSixtyFpsState.hpp"

#include <cstdlib>
#include <cstring>

namespace SplatPortEngine::Mods::PlazaSixtyFps {

ModState& GetModState() {
    static ModState Instance;
    return Instance;
}

int ReadEnvMode() {
    const char* Value = std::getenv("SPLATPORT_PLAZA_60FPS");
    if (!Value || !*Value) Value = std::getenv("RBREW_PLAZA_60FPS");
    if (!Value || !*Value) return 2;
    if (Value[0] == '0') return 0;
    if (Value[0] == '1') return 1;
    return 2;
}

uint32_t ReadGuestWord(const uint8_t* Mem, uint32_t Address, bool& Ok) {
    const ModState& State = GetModState();
    Ok = false;
    if (!Mem || Address == 0u || !State.Host || !State.Host->memory_accessible) return 0u;
    if (!State.Host->memory_accessible(Mem, Address, 4u)) return 0u;
    Ok = true;
    return splatmod_read32(Mem, Address);
}

int QuerySceneType(uint8_t* Mem, int& SceneId) {
    const ModState& State = GetModState();
    SceneId = -1;
    if (!Mem || !State.Host || !State.Host->active_scene_type) return -1;
    return State.Host->active_scene_type(Mem, &SceneId);
}

bool ArmPlazaHooks();
void UnhookPlazaHooks();

int DrawPlazaTab(const SplatModUi* Ui, void*) {
    ModState& State = GetModState();
    if (!State.Addrs.Supported) {
        Ui->text_wrapped(Ui->user, "Disabled: these hooks are only validated for Splatoon v288.");
        return SPLATMOD_MENU_STAY;
    }

    bool Enabled = State.Enabled.load(std::memory_order_relaxed);
    if (Ui->checkbox(Ui->user, "60 FPS Inkopolis Plaza", &Enabled)) {
        State.Enabled.store(Enabled, std::memory_order_relaxed);
    }
    Ui->text_wrapped(Ui->user, "Skips the plaza half-rate gate and doubles sim steps to hold 60 FPS in the plaza.");
    return SPLATMOD_MENU_STAY;
}

const char* PlazaTabStatus(void*) {
    const ModState& State = GetModState();
    if (!State.Addrs.Supported) return "Unsupported (not v288)";
    return State.Enabled.load(std::memory_order_relaxed) ? "On" : "Off";
}

} // namespace SplatPortEngine::Mods::PlazaSixtyFps

SPLATMOD_EXPORT const SplatModInfo* splatmod_info(void) {
    static const SplatModInfo Info = {
        SPLATMOD_ABI_VERSION, "splatport.plaza_sixty_fps", "Plaza 60 FPS", "1.0.0", "SplatPortEngine",
    };
    return &Info;
}

SPLATMOD_EXPORT bool splatmod_init(const SplatModHost* Host) {
    using namespace SplatPortEngine::Mods::PlazaSixtyFps;
    if (!Host || Host->abi_version != SPLATMOD_ABI_VERSION) return false;

    ModState& State = GetModState();
    State.Host = Host;
    State.Addrs = ResolveAddresses(Host->game_revision);
    State.EnvMode = ReadEnvMode();
    State.Enabled.store(State.Addrs.Supported && State.EnvMode != 0, std::memory_order_relaxed);

    if (Host->add_menu_page) {
        State.MenuHandle = Host->add_menu_page("Plaza 60 FPS", &DrawPlazaTab, &PlazaTabStatus, nullptr);
    }

    if (!State.Addrs.Supported) {
        if (Host->log) {
            Host->log(SPLATMOD_LOG_INFO, "plaza_60fps", "Skipping plaza hooks on game revision %u (v288 only)",
                      Host->game_revision);
        }
        return true;
    }

    ArmPlazaHooks();
    return true;
}

SPLATMOD_EXPORT void splatmod_shutdown(void) {
    using namespace SplatPortEngine::Mods::PlazaSixtyFps;
    ModState& State = GetModState();

    UnhookPlazaHooks();

    if (State.Host && State.Host->unhook_extension && State.MenuHandle != 0) {
        State.Host->unhook_extension(State.MenuHandle);
        State.MenuHandle = 0;
    }
    State.Host = nullptr;
}
