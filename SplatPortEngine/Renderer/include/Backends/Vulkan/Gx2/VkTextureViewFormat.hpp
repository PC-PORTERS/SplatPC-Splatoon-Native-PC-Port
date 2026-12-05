#pragma once

#include "Backends/Vulkan/VkDevice.hpp"

#include <cstdint>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

// Adapts GPU7 component swizzle selectors where Vulkan differs from Wii U hardware behavior.
uint32_t AdjustTextureCompSel(uint32_t Gx2Format, uint32_t CompSel);

// Returns true for signed integer Vulkan formats requiring ivec4 fragment outputs.
bool IsSignedIntVkFormat(VkFormat Format);

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
