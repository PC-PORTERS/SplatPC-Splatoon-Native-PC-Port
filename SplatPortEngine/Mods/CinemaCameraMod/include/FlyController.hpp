#pragma once

#include "SplatModApi.hpp"

#include <cstdint>

namespace SplatPortEngine::Mods::CinemaCamera {

bool OnCinemaSdlEvent(const void* SdlEvent, void* User);
void OnCinemaFrameSwap(uint8_t* Mem, uint64_t SwapCount, void* User);
void ResetFlyInputState();

} // namespace SplatPortEngine::Mods::CinemaCamera
