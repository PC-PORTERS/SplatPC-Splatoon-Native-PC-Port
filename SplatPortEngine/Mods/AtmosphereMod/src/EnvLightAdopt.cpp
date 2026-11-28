#include "EnvLightClock.hpp"
#include "EnvLightDriverState.hpp"
#include "Log.hpp"

#include <algorithm>

namespace SplatPortEngine::Mods::Atmosphere {

static EnvElevationKey ElevationKeys[] = {
    {25.0f, {0.36f, 0.44f, 0.64f}, {0.46f, 0.40f, 0.32f}, 0.50f, {0.60f, 0.60f, 0.64f}, 0.7f, 260.0f, 3400.0f},
    {10.0f, {0.36f, 0.44f, 0.64f}, {0.46f, 0.40f, 0.32f}, 0.50f, {0.60f, 0.60f, 0.64f}, 0.7f, 260.0f, 3400.0f},
    {3.0f, {0.42f, 0.44f, 0.54f}, {0.36f, 0.30f, 0.24f}, 0.40f, {0.66f, 0.64f, 0.66f}, 0.6f, 400.0f, 4000.0f},
    {-1.0f, {0.38f, 0.36f, 0.46f}, {0.28f, 0.21f, 0.16f}, 0.32f, {0.56f, 0.52f, 0.56f}, 0.66f, 350.0f, 3600.0f},
    {-6.0f, {0.14f, 0.17f, 0.38f}, {0.06f, 0.06f, 0.11f}, 0.34f, {0.12f, 0.13f, 0.30f}, 0.82f, 150.0f, 2600.0f},
    {-12.0f, {0.055f, 0.08f, 0.20f}, {0.022f, 0.028f, 0.06f}, 0.36f, {0.022f, 0.03f, 0.07f}, 0.86f, 120.0f, 2400.0f},
};

EnvElevationKey& DayReferenceKey() {
    return ElevationKeys[0];
}

EnvElevationKey KeyAtElevation(float Elevation) {
    constexpr int Count = static_cast<int>(sizeof(ElevationKeys) / sizeof(ElevationKeys[0]));
    if (Elevation >= ElevationKeys[0].Elevation) return ElevationKeys[0];
    if (Elevation <= ElevationKeys[Count - 1].Elevation) return ElevationKeys[Count - 1];

    int Index = 0;
    while (Elevation < ElevationKeys[Index + 1].Elevation) ++Index;
    const EnvElevationKey& A = ElevationKeys[Index];
    const EnvElevationKey& B = ElevationKeys[Index + 1];
    const float T = Smoothstep(A.Elevation, B.Elevation, Elevation);
    auto MixFloat = [T](float X, float Y) { return X + (Y - X) * T; };
    auto MixVec = [T](const Vec3& X, const Vec3& Y) {
        return Vec3{X[0] + (Y[0] - X[0]) * T, X[1] + (Y[1] - X[1]) * T, X[2] + (Y[2] - X[2]) * T};
    };

    return {Elevation,
            MixVec(A.Sky, B.Sky),
            MixVec(A.Ground, B.Ground),
            MixFloat(A.Intensity, B.Intensity),
            MixVec(A.Fog, B.Fog),
            MixFloat(A.FogAlpha, B.FogAlpha),
            MixFloat(A.FogStart, B.FogStart),
            MixFloat(A.FogEnd, B.FogEnd)};
}

bool EnvDriverState::IsValidParam(const uint8_t* Mem, const EnvParam& Param) const {
    const SplatModHost* Host = GetHostHandle();
    return Mem && Param.At >= HeapBase && Param.At < HeapEnd && Host && Host->memory_accessible &&
           Host->memory_accessible(Mem, Param.At, 28u) && ReadGuest32(Mem, Param.At) == Param.Hash &&
           ReadGuest32(Mem, Param.At + 8u) == Param.Vtable;
}

bool EnvDriverState::AllValid(const uint8_t* Mem) const {
    for (const EnvParam* Param : Written) {
        if (!IsValidParam(Mem, *Param)) return false;
    }
    return true;
}

Vec3 EnvDriverState::GetVec3(const uint8_t* Mem, const EnvParam& Param) const {
    return {ReadGuestFloat(Mem, Param.At + 12u), ReadGuestFloat(Mem, Param.At + 16u),
            ReadGuestFloat(Mem, Param.At + 20u)};
}

void EnvDriverState::PutVec3(uint8_t* Mem, const EnvParam& Param, const Vec3& Vec) {
    for (int I = 0; I < 3; ++I) WriteGuestFloat(Mem, Param.At + 12u + 4u * I, Vec[I]);
}

void EnvDriverState::Reset() {
    Job = {};
    Found = {};
    Ready = false;
    Lights.clear();
    Main = nullptr;
    Hemis.clear();
    Fogs.clear();
    Lamps.clear();
    Bakes.clear();
    Bake0.clear();
    HasBloom = false;
    Flares.clear();
    Applied = false;
    Written.clear();
    AppliedLight = {0.0f, 0.0f, 0.0f};
    Fade = 0.0f;
}

void EnvDriverState::Adopt(const uint8_t* Mem) {
    auto FindOrEmpty = [](const EnvObject& Obj, const char* Name) {
        const EnvParam* Param = FindEnvParam(Obj, Crc32(Name));
        return Param ? *Param : EnvParam{};
    };

    for (const auto& Obj : Found.Objects) {
        if (HasEnvParams(Obj, "Direction", "BacksideColor")) {
            EnvLightEntry Light{&Obj,
                                FindOrEmpty(Obj, "Direction"),
                                FindOrEmpty(Obj, "Intensity"),
                                FindOrEmpty(Obj, "DiffuseColor"),
                                FindOrEmpty(Obj, "SpecularColor"),
                                FindOrEmpty(Obj, "BacksideColor")};
            if (!Light.Dir.At || !Light.Intensity.At || !Light.Diffuse.At || !Light.Specular.At) continue;
            Light.Dir0 = GetVec3(Mem, Light.Dir);
            Light.Intensity0 = ReadGuestFloat(Mem, Light.Intensity.At + 12u);
            Light.Diffuse0 = GetVec3(Mem, Light.Diffuse);
            Light.Specular0 = GetVec3(Mem, Light.Specular);
            Light.Backside0 = Light.Backside.At ? GetVec3(Mem, Light.Backside) : Vec3{0.0f, 0.0f, 0.0f};
            Lights.push_back(Light);
        } else if (HasEnvParams(Obj, "SkyColor", "GroundColor")) {
            EnvHemiEntry Hemi{&Obj, FindOrEmpty(Obj, "SkyColor"), FindOrEmpty(Obj, "GroundColor"),
                              FindOrEmpty(Obj, "Intensity")};
            if (!Hemi.Sky.At || !Hemi.Ground.At || !Hemi.Intensity.At) continue;
            Hemi.Sky0 = GetVec3(Mem, Hemi.Sky);
            Hemi.Ground0 = GetVec3(Mem, Hemi.Ground);
            Hemi.Intensity0 = ReadGuestFloat(Mem, Hemi.Intensity.At + 12u);
            Hemis.push_back(Hemi);
        } else if (HasEnvParams(Obj, "Start", "End") && FindEnvParam(Obj, Crc32("Color"))) {
            EnvFogEntry Fog{&Obj, FindOrEmpty(Obj, "Color"), FindOrEmpty(Obj, "Start"), FindOrEmpty(Obj, "End")};
            Fog.Color0 = GetVec3(Mem, Fog.Color);
            Fog.Alpha0 = ReadGuestFloat(Mem, Fog.Color.At + 24u);
            Fog.Start0 = ReadGuestFloat(Mem, Fog.Start.At + 12u);
            Fog.End0 = ReadGuestFloat(Mem, Fog.End.At + 12u);
            Fogs.push_back(Fog);
        } else if (HasEnvParams(Obj, "Radius", "BonePrefix")) {
            const EnvParam Intensity = FindOrEmpty(Obj, "Intensity");
            const EnvParam Enable = FindOrEmpty(Obj, "enable");
            if (Intensity.At && Enable.At) {
                Lamps.push_back(
                    {Intensity, Enable, ReadGuestFloat(Mem, Intensity.At + 12u), Mem[Enable.At + 12u] != 0});
            }
        } else if (Obj.Name.rfind("OfxLargeLensFlare", 0) == 0 || Obj.Name.rfind("OfxLensFlare", 0) == 0) {
            const EnvParam Enable = FindOrEmpty(Obj, "enable");
            if (Enable.At) Flares.emplace_back(Enable, Mem[Enable.At + 12u] != 0);
        } else if (Obj.Name == "BloomTPS" && FindEnvParam(Obj, Crc32("intensity"))) {
            const EnvParam Enable = FindOrEmpty(Obj, "enable");
            const EnvParam Intensity = FindOrEmpty(Obj, "intensity");
            Bloom = {Enable, Intensity, Mem[Enable.At + 12u] != 0, ReadGuestFloat(Mem, Intensity.At + 12u)};
            HasBloom = true;
        }
    }

    for (auto& Light : Lights) {
        if (Light.Object->Name == "Main" && (!Main || Light.Object->Group == "PlazaDay")) Main = &Light;
    }
    for (const auto& Param : Found.BakeIntensity) {
        const float Val = ReadGuestFloat(Mem, Param.At + 12u);
        if (Val >= 0.0f && Val <= 10.0f) {
            Bakes.push_back(Param);
            Bake0.push_back(Val);
        }
    }
    for (const auto& Hemi : Hemis) {
        if (Hemi.Object->Name == "Amb" && (!Main || Hemi.Object->Group == Main->Object->Group)) {
            ElevationKeys[0].Sky = Hemi.Sky0;
            ElevationKeys[0].Ground = Hemi.Ground0;
            ElevationKeys[0].Intensity = Hemi.Intensity0;
        }
    }
    for (const auto& Fog : Fogs) {
        if (Fog.Object->Name == "FogTPS") {
            ElevationKeys[0].Fog = Fog.Color0;
            ElevationKeys[0].FogAlpha = Fog.Alpha0;
            ElevationKeys[0].FogStart = Fog.Start0;
            ElevationKeys[0].FogEnd = Fog.End0;
        }
    }

    for (auto& L : Lights) {
        Written.push_back(&L.Dir);
        Written.push_back(&L.Intensity);
        Written.push_back(&L.Diffuse);
        Written.push_back(&L.Specular);
        if (L.Backside.At) Written.push_back(&L.Backside);
    }
    for (auto& H : Hemis) {
        Written.push_back(&H.Sky);
        Written.push_back(&H.Ground);
        Written.push_back(&H.Intensity);
    }
    for (auto& F : Fogs) {
        Written.push_back(&F.Color);
        Written.push_back(&F.Start);
        Written.push_back(&F.End);
    }
    for (auto& Lp : Lamps) {
        Written.push_back(&Lp.Intensity);
        Written.push_back(&Lp.Enable);
    }
    for (auto& B : Bakes) Written.push_back(&B);
    if (HasBloom) {
        Written.push_back(&Bloom.Enable);
        Written.push_back(&Bloom.Intensity);
    }
    for (auto& Fl : Flares) Written.push_back(&Fl.first);

    LogInfo("env", "plaza lights: %zu directional, %zu ambient, %zu fog, %zu lamps, bloom %d, bake %zu, shadow %08X",
            Lights.size(), Hemis.size(), Fogs.size(), Lamps.size(), int(HasBloom), Bakes.size(), Found.Shadow);
}

void EnvDriverState::Restore(uint8_t* Mem) {
    if (!Applied || !AllValid(Mem)) {
        Applied = false;
        return;
    }
    for (auto& L : Lights) {
        PutVec3(Mem, L.Dir, L.Dir0);
        WriteGuestFloat(Mem, L.Intensity.At + 12u, L.Intensity0);
        PutVec3(Mem, L.Diffuse, L.Diffuse0);
        PutVec3(Mem, L.Specular, L.Specular0);
        if (L.Backside.At) PutVec3(Mem, L.Backside, L.Backside0);
    }
    for (auto& H : Hemis) {
        PutVec3(Mem, H.Sky, H.Sky0);
        PutVec3(Mem, H.Ground, H.Ground0);
        WriteGuestFloat(Mem, H.Intensity.At + 12u, H.Intensity0);
    }
    for (auto& F : Fogs) {
        PutVec3(Mem, F.Color, F.Color0);
        WriteGuestFloat(Mem, F.Color.At + 24u, F.Alpha0);
        WriteGuestFloat(Mem, F.Start.At + 12u, F.Start0);
        WriteGuestFloat(Mem, F.End.At + 12u, F.End0);
    }
    for (auto& Lp : Lamps) {
        WriteGuestFloat(Mem, Lp.Intensity.At + 12u, Lp.Intensity0);
        WriteGuestByte(Mem, Lp.Enable.At + 12u, Lp.Enable0 ? 1u : 0u);
    }
    for (size_t I = 0; I < Bakes.size(); ++I) WriteGuestFloat(Mem, Bakes[I].At + 12u, Bake0[I]);
    if (HasBloom) {
        WriteGuestByte(Mem, Bloom.Enable.At + 12u, Bloom.Enable0 ? 1u : 0u);
        WriteGuestFloat(Mem, Bloom.Intensity.At + 12u, Bloom.Intensity0);
    }
    for (auto& Fl : Flares) WriteGuestByte(Mem, Fl.first.At + 12u, Fl.second ? 1u : 0u);

    Applied = false;
    AppliedLight = {0.0f, 0.0f, 0.0f};
}

} // namespace SplatPortEngine::Mods::Atmosphere
