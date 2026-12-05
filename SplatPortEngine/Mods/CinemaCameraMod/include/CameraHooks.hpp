#pragma once

#include "SplatModApi.hpp"

namespace SplatPortEngine::Mods::CinemaCamera {

bool InstallCameraHooks(const SplatModHost* Host);
void UninstallCameraHooks(const SplatModHost* Host);

} // namespace SplatPortEngine::Mods::CinemaCamera
