#include "CinemaMenu.hpp"
#include "CameraSearch.hpp"
#include "CameraState.hpp"

#include <cstdio>

namespace SplatPortEngine::Mods::CinemaCamera {

static int SelectedFlySlot = 0;
static int SelectedSpawnSlot = 0;

static void DrawSlotSelector(const SplatModUi* Ui, const char* Prefix, int& SelectedSlot, bool (*IsSavedFn)(int)) {
    for (int Slot = 0; Slot < 3; ++Slot) {
        if (Slot > 0) Ui->same_line(Ui->user);
        char Label[40]{};
        const bool Active = (SelectedSlot == Slot);
        const bool Saved = IsSavedFn(Slot);
        std::snprintf(Label, sizeof(Label), "%s %s %d%s", Active ? ">" : " ", Prefix, Slot + 1, Saved ? " *" : "");
        if (Ui->button(Ui->user, Label, 0.0f)) SelectedSlot = Slot;
    }
}

const char* CinemaMenuStatus(void*) {
    if (CopySettings().CinemaMode) return "Cinema";
    if (IsFlyCameraActive()) return "Fly";
    return nullptr;
}

int DrawCinemaMenuPage(const SplatModUi* Ui, void*) {
    if (!Ui) return SPLATMOD_MENU_STAY;

    MarkSpawnWanted();

    CameraSettings Settings = CopySettings();
    bool Dirty = false;

    const uint32_t Field = State().FovField.load(std::memory_order_relaxed);
    if (Field != 0u) {
        char Buf[48]{};
        std::snprintf(Buf, sizeof(Buf), "Camera locked (0x%08X)", Field);
        Ui->text_colored(Ui->user, 0.45f, 0.90f, 0.55f, 1.0f, Buf);
    } else {
        Ui->text_colored(Ui->user, 0.85f, 0.75f, 0.45f, 1.0f, "Waiting for a 3D scene camera...");
    }

    Ui->separator_text(Ui->user, "Cinema & Photo");
    bool CinemaOn = Settings.CinemaMode;
    if (Ui->checkbox(Ui->user, "Cinema mode (no HUD, free camera)", &CinemaOn)) {
        Settings.CinemaMode = CinemaOn;
        Dirty = true;
        PushRequest(CameraRequestKind::CinemaMode, CinemaOn ? 1 : 0);
    }
    if (Ui->button(Ui->user, "Take a photo (F12)", 0.0f)) {
        PushRequest(CameraRequestKind::Photo, 0);
    }

    Ui->separator_text(Ui->user, "Camera Overrides");
    Dirty |= Ui->slider_int(Ui->user, "Field of view", &Settings.CameraFov, 40, 90, "%d deg");
    Dirty |= Ui->slider_int(Ui->user, "Camera distance", &Settings.CameraDistance, 50, 250, "%d %%");
    Dirty |= Ui->slider_int(Ui->user, "Camera height", &Settings.CameraHeight, -20, 60, "%d");
    Dirty |= Ui->checkbox(Ui->user, "Camera wiggle", &Settings.CameraMotion);
    Ui->begin_disabled(Ui->user, !Settings.CameraMotion);
    Dirty |= Ui->slider_int(Ui->user, "Wiggle strength", &Settings.SwayStrength, 25, 300, "%d %%");
    Ui->end_disabled(Ui->user);

    if (Ui->button(Ui->user, "Reset camera to original", 0.0f)) {
        Settings.CameraFov = 55;
        Settings.CameraDistance = 100;
        Settings.CameraHeight = 0;
        Settings.CameraMotion = false;
        Settings.SwayStrength = 100;
        Dirty = true;
    }

    Ui->separator_text(Ui->user, "Free Fly Camera");
    bool FlyOn = IsFlyCameraActive();
    if (Ui->checkbox(Ui->user, "Free fly camera (F7)", &FlyOn)) {
        PushRequest(CameraRequestKind::FlyCamera, FlyOn ? 1 : 0);
    }
    int FlyFovInt = static_cast<int>(GetFlyFov() + 0.5f);
    if (Ui->slider_int(Ui->user, "Free camera field of view", &FlyFovInt, 15, 110, "%d deg")) {
        PushRequest(CameraRequestKind::FlyZoom, FlyFovInt);
    }
    Dirty |= Ui->slider_int(Ui->user, "Fly mouse sensitivity", &Settings.MouseSensitivity, 25, 400, "%d %%");

    DrawSlotSelector(Ui, "Fly Spot", SelectedFlySlot, &IsFlySpotSaved);
    if (Ui->button(Ui->user, "Save this view", 0.0f)) {
        PushRequest(CameraRequestKind::SaveFlySpot, SelectedFlySlot);
    }
    Ui->same_line(Ui->user);
    Ui->begin_disabled(Ui->user, !IsFlySpotSaved(SelectedFlySlot));
    if (Ui->button(Ui->user, "Fly there", 0.0f)) {
        PushRequest(CameraRequestKind::GoFlySpot, SelectedFlySlot);
    }
    Ui->end_disabled(Ui->user);
    Ui->text_wrapped(Ui->user,
                     "Controls: WASD / Arrows move, Space/Ctrl or PgUp/PgDn up/down, Shift fast, Wheel or Q/E zoom.");

    Ui->separator_text(Ui->user, "Spawn Teleport");
    DrawSlotSelector(Ui, "Spawn", SelectedSpawnSlot, &IsSpawnSpotSaved);
    if (Ui->button(Ui->user, "Save player position", 0.0f)) {
        PushRequest(CameraRequestKind::SaveSpawn, SelectedSpawnSlot);
    }
    Ui->same_line(Ui->user);
    Ui->begin_disabled(Ui->user, !IsSpawnSpotSaved(SelectedSpawnSlot));
    if (Ui->button(Ui->user, "Spawn at spot", 0.0f)) {
        PushRequest(CameraRequestKind::SpawnAt, SelectedSpawnSlot);
    }
    Ui->end_disabled(Ui->user);
    Ui->same_line(Ui->user);
    if (Ui->button(Ui->user, "Spawn at camera", 0.0f)) {
        PushRequest(CameraRequestKind::SpawnAtCamera, 0);
    }

    if (Dirty) ApplySettings(Settings);
    return SPLATMOD_MENU_STAY;
}

} // namespace SplatPortEngine::Mods::CinemaCamera
