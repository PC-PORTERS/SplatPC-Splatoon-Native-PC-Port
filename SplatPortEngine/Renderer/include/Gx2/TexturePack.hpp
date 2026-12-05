#pragma once

#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <vulkan/vulkan_core.h>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace SplatPortEngine::Renderer::Gx2::TexturePack {

struct HdTexture {
    uint32_t Width{0};
    uint32_t Height{0};
    VkFormat Format{VK_FORMAT_UNDEFINED};
    std::vector<std::vector<uint8_t>> Levels;
};

bool Dumping();
void Dump(uint64_t Hash, VkFormat Format, uint32_t Width, uint32_t Height, const uint8_t* Level0, size_t Bytes);
bool Replacing();
bool Replacement(uint64_t Hash, VkFormat Format, uint32_t Width, uint32_t Height, size_t Bytes,
                 std::vector<uint8_t>& OutLevel0);
bool HdReplacement(uint64_t Hash, VkFormat Format, uint32_t Width, uint32_t Height, HdTexture& OutTexture);

} // namespace SplatPortEngine::Renderer::Gx2::TexturePack
