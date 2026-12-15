#include "PresentFxPipeline.hpp"
#include "PresentFxState.hpp"

#include <algorithm>
#include <cstdio>

namespace SplatPortEngine::Mods::PresentFx {

ModState& GetModState() {
    static ModState Instance;
    return Instance;
}

static int DrawMenuTab(const SplatModUi* Ui, void*) {
    ModState& State = GetModState();
    bool Dirty = false;

    static constexpr const char* AaLabels[] = {"Off", "FXAA", "SMAA"};
    static constexpr const char* UpLabels[] = {"Off (Bilinear)", "FSR 1.0 (EASU + RCAS)", "Anime4K"};

    int Aa = std::clamp(State.AaMode.load(std::memory_order_relaxed), 0, 2);
    int Up = std::clamp(State.Upscaler.load(std::memory_order_relaxed), 0, 2);
    int Sharp = std::clamp(State.Sharpness.load(std::memory_order_relaxed), 0, 100);

    const bool HasCombo = Ui->ex && Ui->ex->struct_size >= sizeof(SplatModUiEx) && Ui->ex->combo;
    if (HasCombo) {
        if (Ui->ex->combo(Ui->user, "Anti-aliasing", &Aa, AaLabels, 3)) {
            State.AaMode.store(Aa, std::memory_order_relaxed);
            Dirty = true;
        }
        if (Ui->ex->combo(Ui->user, "Upscaler", &Up, UpLabels, 3)) {
            State.Upscaler.store(Up, std::memory_order_relaxed);
            Dirty = true;
        }
    } else {
        if (Ui->button(Ui->user, AaLabels[Aa], 180.0f)) {
            Aa = (Aa + 1) % 3;
            State.AaMode.store(Aa, std::memory_order_relaxed);
            Dirty = true;
        }
        if (Ui->button(Ui->user, UpLabels[Up], 220.0f)) {
            Up = (Up + 1) % 3;
            State.Upscaler.store(Up, std::memory_order_relaxed);
            Dirty = true;
        }
    }

    Ui->begin_disabled(Ui->user, Up == static_cast<int>(UpscalerMode::Off));
    if (Ui->slider_int(Ui->user, "Upscaler sharpness", &Sharp, 0, 100, "%d %%")) {
        State.Sharpness.store(Sharp, std::memory_order_relaxed);
        Dirty = true;
    }
    Ui->end_disabled(Ui->user);

    if (Dirty) State.SaveFailed.store(!SaveConfig(), std::memory_order_relaxed);
    if (State.SaveFailed.load(std::memory_order_relaxed) && Ui->text_colored) {
        Ui->text_colored(Ui->user, 1.0f, 0.45f, 0.45f, 1.0f, "Failed to save Present FX settings.");
    }
    return SPLATMOD_MENU_STAY;
}

static const char* MenuTabStatus(void*) {
    const ModState& State = GetModState();
    static constexpr const char* AaNames[3] = {"Off", "FXAA", "SMAA"};
    static constexpr const char* UpNames[3] = {"", "+FSR", "+Anime4K"};
    const int Aa = std::clamp(State.AaMode.load(std::memory_order_relaxed), 0, 2);
    const int Up = std::clamp(State.Upscaler.load(std::memory_order_relaxed), 0, 2);
    static char StatusBuf[32];
    if (Aa == 0 && Up == 0) return "Off";
    if (Aa == 0) return Up == 1 ? "FSR 1.0" : "Anime4K";
    if (Up == 0) return AaNames[Aa];
    std::snprintf(StatusBuf, sizeof(StatusBuf), "%s%s", AaNames[Aa], UpNames[Up]);
    return StatusBuf;
}

} // namespace SplatPortEngine::Mods::PresentFx

SPLATMOD_EXPORT const SplatModInfo* splatmod_info(void) {
    static const SplatModInfo Info = {
        SPLATMOD_ABI_VERSION, "splatport.present_fx", "Present FX (AA & Upscaler)", "1.0.0", "SplatPortEngine",
    };
    return &Info;
}

SPLATMOD_EXPORT bool splatmod_init(const SplatModHost* Host) {
    using namespace SplatPortEngine::Mods::PresentFx;
    if (!Host || Host->abi_version != SPLATMOD_ABI_VERSION) return false;

    ModState& State = GetModState();
    State.Host = Host;
    LoadConfig();

    if (Host->add_menu_page) {
        State.MenuHandle = Host->add_menu_page("Present FX", &DrawMenuTab, &MenuTabStatus, nullptr);
    }
    if (Host->set_render_hook) {
        SplatModRenderCallbacks Callbacks{};
        Callbacks.on_init = &OnVulkanInit;
        Callbacks.on_present = &OnVulkanPresent;
        Callbacks.on_shutdown = &OnVulkanShutdown;
        State.RenderHandle = Host->set_render_hook(&Callbacks, nullptr);
    }
    return true;
}

SPLATMOD_EXPORT void splatmod_shutdown(void) {
    using namespace SplatPortEngine::Mods::PresentFx;
    ModState& State = GetModState();

    if (State.Host && State.Host->unhook_extension) {
        if (State.RenderHandle != 0) {
            State.Host->unhook_extension(State.RenderHandle);
            State.RenderHandle = 0;
        }
        if (State.MenuHandle != 0) {
            State.Host->unhook_extension(State.MenuHandle);
            State.MenuHandle = 0;
        }
    }
    OnVulkanShutdown(nullptr);
    State.Host = nullptr;
}
