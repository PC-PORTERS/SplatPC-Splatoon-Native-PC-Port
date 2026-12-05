#pragma once

#include <cstdint>

namespace SplatPortEngine::Mods::CinemaCamera {

bool ApplyFlyOrDistanceOverride(uint8_t* Mem, uint32_t Cam, uint32_t Eye, const float Pos[3], const float At[3]);
bool ApplyCameraWiggle(uint8_t* Mem, uint32_t Cam);

} // namespace SplatPortEngine::Mods::CinemaCamera
