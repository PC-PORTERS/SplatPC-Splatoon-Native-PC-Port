#pragma once

#include <cstddef>
#include <cstdint>

namespace SplatPortEngine::Runtime {

struct OverlayHostMapping {
    uint8_t* Arena{nullptr};
};

uint8_t* AllocateGuestArena(size_t Size);
void FreeGuestArena(uint8_t* Ptr, size_t Size);
bool MapOverlayArena(void* User, uint32_t Base, uint32_t Size, bool Enable);

} // namespace SplatPortEngine::Runtime
