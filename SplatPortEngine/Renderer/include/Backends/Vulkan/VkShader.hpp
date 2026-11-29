#pragma once

#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <volk.h>

#include <cstdint>
#include <string>
#include <vector>

namespace SplatPortEngine::Renderer::Vulkan {

void SetShaderCacheDir(const std::string& Directory);
const std::string& GetShaderCacheDir();

bool CompileGlslToSpirv(VkShaderStageFlagBits Stage, const std::string& Source, std::vector<uint32_t>& OutSpirv,
                        std::string* OutLog = nullptr);

uint64_t GetShaderCompileCount();
uint64_t GetShaderDiskHits();

} // namespace SplatPortEngine::Renderer::Vulkan
