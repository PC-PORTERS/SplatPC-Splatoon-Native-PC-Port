#include "CameraHooks.hpp"
#include "CameraSearch.hpp"
#include "CameraState.hpp"
#include "CinemaMenu.hpp"
#include "FlyController.hpp"
#include "SplatModApi.hpp"

namespace SplatPortEngine::Mods::CinemaCamera {

static SplatModHookHandle MenuHandle = 0;
static SplatModHookHandle SdlEventHandle = 0;
static SplatModHookHandle FrameSwapHandle = 0;

static const SplatModInfo ModMeta = {
    SPLATMOD_ABI_VERSION, "splatport.cinema_camera", "Cinema Camera", "1.0.0", "SplatPortEngine",
};

} // namespace SplatPortEngine::Mods::CinemaCamera

SPLATMOD_EXPORT const SplatModInfo* splatmod_info(void) {
    return &SplatPortEngine::Mods::CinemaCamera::ModMeta;
}

SPLATMOD_EXPORT bool splatmod_init(const SplatModHost* Host) {
    using namespace SplatPortEngine::Mods::CinemaCamera;

    if (!Host || Host->abi_version != SPLATMOD_ABI_VERSION) return false;
    SetHost(Host);
    LoadSettingsFromEnv();

    if (!InstallCameraHooks(Host)) {
        if (Host->log) Host->log(SPLATMOD_LOG_WARN, "camera", "one or more camera guest hooks failed to install");
    }

    if (Host->add_sdl_event_hook) {
        SdlEventHandle = Host->add_sdl_event_hook(&OnCinemaSdlEvent, nullptr);
    }
    if (Host->add_frame_swap_hook) {
        FrameSwapHandle = Host->add_frame_swap_hook(&OnCinemaFrameSwap, nullptr);
    }
    if (Host->add_menu_page) {
        MenuHandle = Host->add_menu_page("Cinema Camera", &DrawCinemaMenuPage, &CinemaMenuStatus, nullptr);
    }

    if (Host->log) Host->log(SPLATMOD_LOG_INFO, "camera", "CinemaCameraMod initialized (rev %u)", Host->game_revision);
    return true;
}

SPLATMOD_EXPORT void splatmod_shutdown(void) {
    using namespace SplatPortEngine::Mods::CinemaCamera;

    const SplatModHost* Host = GetHost();
    if (Host) {
        if (Host->set_suppress_cinema_hud) Host->set_suppress_cinema_hud(false);
        if (Host->set_relative_mouse_in_gamepad) Host->set_relative_mouse_in_gamepad(false);

        if (Host->unhook_extension) {
            if (MenuHandle) Host->unhook_extension(MenuHandle);
            if (FrameSwapHandle) Host->unhook_extension(FrameSwapHandle);
            if (SdlEventHandle) Host->unhook_extension(SdlEventHandle);
        }
        UninstallCameraHooks(Host);
    }

    MenuHandle = 0;
    FrameSwapHandle = 0;
    SdlEventHandle = 0;
    ResetFlyInputState();
    ResetSearchTrackers();
    SetHost(nullptr);
}
