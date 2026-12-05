#include "EnvLight.hpp"
#include "Log.hpp"
#include "MenuUi.hpp"
#include "Settings.hpp"
#include "SplatModApi.hpp"
#include "WeatherRenderer.hpp"

#include <string>

namespace SplatPortEngine::Mods::Atmosphere {

static const SplatModInfo ModMetadata = {
    SPLATMOD_ABI_VERSION, "splatport.atmosphere", "Atmosphere & Weather", "1.0.0", "SplatPortEngine",
};

static SplatModHookHandle FrameSwapHandle = 0;
static SplatModHookHandle RenderHandle = 0;
static SplatModHookHandle MenuHandle = 0;

static void OnFrameSwapCallback(uint8_t* Mem, uint64_t SwapCount, void*) {
    EnvLightEngine::OnFrameSwap(Mem, SwapCount);
}

static bool InitMod(const SplatModHost* Host) {
    if (!Host || Host->abi_version != SPLATMOD_ABI_VERSION) return false;
    SetHostHandle(Host);

    const std::string ModsDir = (Host->mods_dir && Host->mods_dir()) ? Host->mods_dir() : "";
    SettingsStore::Load(ModsDir);

    if (Host->add_frame_swap_hook) {
        FrameSwapHandle = Host->add_frame_swap_hook(&OnFrameSwapCallback, nullptr);
    }

    if (Host->set_render_hook) {
        SplatModRenderCallbacks Callbacks{};
        Callbacks.on_init = &WeatherRenderer::OnInit;
        Callbacks.on_pre_draw = &WeatherRenderer::OnPreDraw;
        Callbacks.on_post_draw = &WeatherRenderer::OnPostDraw;
        Callbacks.on_post_process = &WeatherRenderer::OnPostProcess;
        Callbacks.on_shutdown = &WeatherRenderer::OnShutdown;
        RenderHandle = Host->set_render_hook(&Callbacks, nullptr);
    }

    if (Host->add_menu_page) {
        MenuHandle = Host->add_menu_page("Atmosphere & Weather", &DrawMenuPage, &GetMenuStatus, nullptr);
    }

    LogInfo("atmosphere", "AtmosphereMod initialized (quality=%d)", SettingsStore::ActiveShaderQuality());
    return true;
}

static void ShutdownMod() {
    const SplatModHost* Host = GetHostHandle();
    if (Host && Host->unhook_extension) {
        if (MenuHandle) Host->unhook_extension(MenuHandle);
        if (RenderHandle) Host->unhook_extension(RenderHandle);
        if (FrameSwapHandle) Host->unhook_extension(FrameSwapHandle);
    }
    MenuHandle = 0;
    RenderHandle = 0;
    FrameSwapHandle = 0;
    WeatherRenderer::OnShutdown(nullptr);
    EnvLightEngine::Shutdown();
    SetHostHandle(nullptr);
}

} // namespace SplatPortEngine::Mods::Atmosphere

SPLATMOD_EXPORT const SplatModInfo* splatmod_info(void) {
    return &SplatPortEngine::Mods::Atmosphere::ModMetadata;
}

SPLATMOD_EXPORT bool splatmod_init(const SplatModHost* Host) {
    return SplatPortEngine::Mods::Atmosphere::InitMod(Host);
}

SPLATMOD_EXPORT void splatmod_shutdown(void) {
    SplatPortEngine::Mods::Atmosphere::ShutdownMod();
}
