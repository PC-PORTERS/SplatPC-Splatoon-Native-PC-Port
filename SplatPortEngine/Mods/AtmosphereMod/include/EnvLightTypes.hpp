#pragma once

#include "EnvLightInternal.hpp"
#include "SkyModel.hpp"

#include <future>
#include <utility>
#include <vector>

namespace SplatPortEngine::Mods::Atmosphere {

struct EnvLightEntry {
    const EnvObject* Object{nullptr};
    EnvParam Dir{};
    EnvParam Intensity{};
    EnvParam Diffuse{};
    EnvParam Specular{};
    EnvParam Backside{};
    Vec3 Dir0{};
    float Intensity0{0.0f};
    Vec3 Diffuse0{};
    Vec3 Specular0{};
    Vec3 Backside0{};
};

struct EnvHemiEntry {
    const EnvObject* Object{nullptr};
    EnvParam Sky{};
    EnvParam Ground{};
    EnvParam Intensity{};
    Vec3 Sky0{};
    Vec3 Ground0{};
    float Intensity0{0.0f};
};

struct EnvFogEntry {
    const EnvObject* Object{nullptr};
    EnvParam Color{};
    EnvParam Start{};
    EnvParam End{};
    Vec3 Color0{};
    float Alpha0{0.0f};
    float Start0{0.0f};
    float End0{0.0f};
};

} // namespace SplatPortEngine::Mods::Atmosphere
