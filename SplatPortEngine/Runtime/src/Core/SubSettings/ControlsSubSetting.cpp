#include "Core/SubSettings/ControlsSubSetting.hpp"
#include "Core/Settings.hpp"
#include "Ui/ImGuiOverlay.hpp"

namespace SplatPortEngine::Runtime::Detail {

std::string_view ControlsSubSetting::Title() const {
    return "Controls";
}

int ControlsSubSetting::SortOrder() const {
    return 100;
}

Renderer::Ui::SubSettingAction ControlsSubSetting::Draw(const Renderer::Ui::SubSettingContext& Context) {
    const SplatModUi* Ui = Context.ModUi;
    if (!Ui) return Renderer::Ui::SubSettingAction::Stay;

    auto V = Settings::Get();
    bool Dirty = false;

    Ui->separator_text(Ui->user, "Mouse & Gyro");
    Dirty |= Ui->checkbox(Ui->user, "Direct Mouse Aim (1:1)", &V.MouseDirect);
    Dirty |= Ui->slider_int(Ui->user, "Mouse Sensitivity", &V.MouseSensitivity, 25, 400, "%d %%");
    Dirty |= Ui->checkbox(Ui->user, "Controller Gyro", &V.Gyro);
    Dirty |= Ui->slider_int(Ui->user, "Gyro Sensitivity", &V.GyroSensitivity, 25, 300, "%d %%");
    Dirty |= Ui->checkbox(Ui->user, "Invert Gyro Pitch", &V.GyroInvertPitch);
    Dirty |= Ui->checkbox(Ui->user, "Disable auto downward tilt", &V.DisableAutoPitch);

    Ui->separator_text(Ui->user, "Audio & General");
    Dirty |= Ui->slider_int(Ui->user, "Master Volume", &V.Volume, 0, 100, "%d %%");
    Dirty |= Ui->checkbox(Ui->user, "Controller Rumble", &V.Rumble);
    Dirty |= Ui->checkbox(Ui->user, "Confirm on Quit", &V.ConfirmQuit);

    Ui->separator(Ui->user);
    if (Ui->button(Ui->user, "Edit Key & Controller Bindings...", 0.0f)) {
        Renderer::Ui::OpenSettingsTab("Keybinds");
    }
    if (Ui->button(Ui->user, "Reset Key & Pad Bindings to Defaults", 0.0f)) {
        Settings::DefaultBindings(V.Keys, V.Pad);
        Dirty = true;
    }
    if (Dirty) Settings::Set(V);
    Ui->text_wrapped(Ui->user, "Customize bindings in the Keybinds menu; changes are persisted in settings.ini.");
    return Renderer::Ui::SubSettingAction::Stay;
}

} // namespace SplatPortEngine::Runtime::Detail
