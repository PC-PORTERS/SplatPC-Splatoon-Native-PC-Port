#include "MenuUi.hpp"
#include "EnvLight.hpp"
#include "Settings.hpp"

#include <cstdio>

namespace SplatPortEngine::Mods::Atmosphere {

static int SelectedLookSlot = 0;

static bool CycleSelector(const SplatModUi* Ui, const char* Label, int& Value, const char* const* Items, int Count) {
    bool Changed = false;
    char PrevBtn[64];
    char NextBtn[64];
    std::snprintf(PrevBtn, sizeof(PrevBtn), "<##%s_prev", Label);
    std::snprintf(NextBtn, sizeof(NextBtn), ">##%s_next", Label);

    if (Ui->button(Ui->user, PrevBtn, 28.0f)) {
        Value = (Value + Count - 1) % Count;
        Changed = true;
    }
    Ui->same_line(Ui->user);
    if (Ui->button(Ui->user, NextBtn, 28.0f)) {
        Value = (Value + 1) % Count;
        Changed = true;
    }
    Ui->same_line(Ui->user);
    char Line[128];
    const char* Current = (Value >= 0 && Value < Count) ? Items[Value] : "Custom";
    std::snprintf(Line, sizeof(Line), "%s: %s", Label, Current);
    Ui->text(Ui->user, Line);
    return Changed;
}

static void DrawPresetSection(const SplatModUi* Ui, AtmosphereSettings& V, bool& Dirty) {
    static const char* const PresetLabels[] = {"Original", "Balanced", "Realistic", "Cinematic"};
    static const char* const QualityLabels[] = {"Off (original)", "Low", "Balanced", "High"};

    const int ActivePreset = SettingsStore::DetectPreset(V);
    char Header[96];
    std::snprintf(Header, sizeof(Header), "Preset: %s", ActivePreset >= 0 ? PresetLabels[ActivePreset] : "Custom");
    Ui->text(Ui->user, Header);

    for (int I = 0; I < static_cast<int>(PresetKind::Count); ++I) {
        if (I > 0) Ui->same_line(Ui->user);
        if (Ui->button(Ui->user, PresetLabels[I], 0.0f)) {
            SettingsStore::ApplyPreset(V, static_cast<PresetKind>(I));
            Dirty = true;
        }
    }

    const int QualityBefore = V.Quality;
    Dirty |= CycleSelector(Ui, "Shader quality", V.Quality, QualityLabels, static_cast<int>(ShaderQuality::Count));
    if (QualityBefore == static_cast<int>(ShaderQuality::Off) && V.Quality != static_cast<int>(ShaderQuality::Off)) {
        SettingsStore::ApplyDayDefaults(V);
    }
}

static void DrawWeatherAndCloudsSection(const SplatModUi* Ui, AtmosphereSettings& V, bool& Dirty) {
    static const char* const WeatherLabels[] = {"Clear",        "Overcast",       "Rain",
                                                "Thunderstorm", "After the rain", "Live (dynamic)"};
    Ui->separator_text(Ui->user, "Weather & Time");
    Dirty |= CycleSelector(Ui, "Weather", V.Weather, WeatherLabels, static_cast<int>(WeatherKind::Count));

    int Quarter = V.TimeOfDay / 15;
    char ClockFmt[32];
    std::snprintf(ClockFmt, sizeof(ClockFmt), "%02d:%02d", V.TimeOfDay / 60, V.TimeOfDay % 60);
    if (Ui->slider_int(Ui->user, "Time of day", &Quarter, 0, 95, ClockFmt)) {
        V.TimeOfDay = Quarter * 15;
        Dirty = true;
    }
    Dirty |= Ui->checkbox(Ui->user, "Day / night cycle", &V.DayCycle);
    Dirty |= Ui->checkbox(Ui->user, "Use PC clock", &V.RealTime);
    Dirty |= Ui->slider_int(Ui->user, "Day length", &V.DayLength, 5, 120, "%d min");

    Ui->separator_text(Ui->user, "Clouds");
    Dirty |= Ui->checkbox(Ui->user, "Volumetric clouds", &V.Clouds);
    Dirty |= Ui->checkbox(Ui->user, "Big cumulus clouds", &V.BigCloud);

    bool CloudAuto = V.CloudAmount < 0;
    if (Ui->checkbox(Ui->user, "Cloud amount from weather", &CloudAuto)) {
        V.CloudAmount = CloudAuto ? -1 : 30;
        Dirty = true;
    }
    if (!CloudAuto) Dirty |= Ui->slider_int(Ui->user, "Cloud amount", &V.CloudAmount, 0, 100, "%d %%");

    bool CumulusAuto = V.CumulusAmount < 0;
    if (Ui->checkbox(Ui->user, "Dense cumulus from weather", &CumulusAuto)) {
        V.CumulusAmount = CumulusAuto ? -1 : 30;
        Dirty = true;
    }
    if (!CumulusAuto) Dirty |= Ui->slider_int(Ui->user, "Dense cumulus coverage", &V.CumulusAmount, 0, 100, "%d %%");

    Dirty |= Ui->slider_int(Ui->user, "Cloud speed", &V.CloudSpeed, 0, 400, "%d %%");
    Dirty |= Ui->slider_int(Ui->user, "Wind direction", &V.WindDirection, 0, 345, "%d deg");
}

static void DrawPictureSection(const SplatModUi* Ui, AtmosphereSettings& V, bool& Dirty) {
    Ui->separator_text(Ui->user, "Sky, Light & Picture");
    Dirty |= Ui->checkbox(Ui->user, "Realistic colours", &V.RealisticLook);
    Dirty |= Ui->checkbox(Ui->user, "Sun rays", &V.SunRays);
    Dirty |= Ui->checkbox(Ui->user, "Edge smoothing (FXAA)", &V.Antialiasing);
    Dirty |= Ui->checkbox(Ui->user, "Film look (grain & fringes)", &V.FilmLook);
    Dirty |= Ui->slider_int(Ui->user, "Glow (bloom)", &V.Bloom, 0, 100, "%d %%");
    Dirty |= Ui->slider_int(Ui->user, "Ground fog", &V.Fog, 0, 100, "%d %%");
    Dirty |= Ui->slider_int(Ui->user, "Saturation", &V.Saturation, 0, 200, "%d %%");
    Dirty |= Ui->slider_int(Ui->user, "Contrast", &V.Contrast, 50, 150, "%d %%");
    Dirty |= Ui->slider_int(Ui->user, "Exposure (1/4 EV)", &V.Exposure, -8, 8, "%+d /4 EV");
    Dirty |= Ui->slider_int(Ui->user, "Gamma / midtones", &V.Gamma, 50, 150, "%d %%");
    Dirty |= Ui->slider_int(Ui->user, "Shadow brightness", &V.ShadowLift, -25, 25, "%d");
    Dirty |= Ui->slider_int(Ui->user, "Highlight softness", &V.HighlightSoftness, 0, 100, "%d %%");
    Dirty |= Ui->slider_int(Ui->user, "Sharpening", &V.Sharpness, 0, 200, "%d %%");
    Dirty |= Ui->slider_int(Ui->user, "Surface clarity", &V.Clarity, 0, 200, "%d %%");
    Dirty |= Ui->slider_int(Ui->user, "Colour warmth", &V.WhiteBalance, -50, 50, "%d");
    Dirty |= Ui->slider_int(Ui->user, "Vignette", &V.Vignette, 0, 100, "%d %%");
    Dirty |= Ui->slider_int(Ui->user, "Focus blur", &V.FocusBlur, 0, 100, "%d %%");

    Ui->separator_text(Ui->user, "Saved Looks");
    static const char* const SlotLabels[] = {"Slot 1", "Slot 2", "Slot 3"};
    CycleSelector(Ui, "Look slot", SelectedLookSlot, SlotLabels, 3);
    Ui->same_line(Ui->user);
    Ui->text(Ui->user, V.Looks[SelectedLookSlot].Saved ? "(saved)" : "(empty)");

    if (Ui->button(Ui->user, "Save look", 0.0f)) {
        SettingsStore::SaveLook(V, SelectedLookSlot);
        Dirty = true;
    }
    Ui->same_line(Ui->user);
    Ui->begin_disabled(Ui->user, !V.Looks[SelectedLookSlot].Saved);
    if (Ui->button(Ui->user, "Load look", 0.0f)) {
        SettingsStore::LoadLook(V, SelectedLookSlot);
        Dirty = true;
    }
    Ui->end_disabled(Ui->user);
    Ui->same_line(Ui->user);
    if (Ui->button(Ui->user, "Reset picture", 0.0f)) {
        SettingsStore::ResetPicture(V);
        Dirty = true;
    }
}

int DrawMenuPage(const SplatModUi* Ui, void*) {
    if (!Ui) return SPLATMOD_MENU_STAY;

    AtmosphereSettings V = SettingsStore::Get();
    bool Dirty = false;

    DrawPresetSection(Ui, V, Dirty);
    DrawWeatherAndCloudsSection(Ui, V, Dirty);
    DrawPictureSection(Ui, V, Dirty);

    if (Dirty) SettingsStore::Set(V);

    Ui->spacing(Ui->user);
    Ui->separator(Ui->user);
    return Ui->button(Ui->user, "Back", 0.0f) ? SPLATMOD_MENU_BACK : SPLATMOD_MENU_STAY;
}

const char* GetMenuStatus(void*) {
    static char Status[96];
    const AtmosphereSettings V = SettingsStore::Get();
    const SkyState Sky = EnvLightEngine::GetSkyState();
    static const char* const Qualities[] = {"Off", "Low", "Balanced", "High"};
    const char* Qual = (V.Quality >= 0 && V.Quality < 4) ? Qualities[V.Quality] : "Custom";
    std::snprintf(Status, sizeof(Status), "%s | %02d:%02d | %s", Qual, int(Sky.Hour),
                  int((Sky.Hour - int(Sky.Hour)) * 60.0), Sky.Active ? "Active" : "Standby");
    return Status;
}

} // namespace SplatPortEngine::Mods::Atmosphere
