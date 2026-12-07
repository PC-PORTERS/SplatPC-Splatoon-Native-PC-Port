#pragma once

// Pure GLSL to SPIR-V compilation shipped by the Vulkan backend. No disk,
// no cache, no device objects: takes source text, returns SPIR-V words.
#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <volk.h>

#include <cstdint>
#include <string>
#include <vector>

namespace SplatPortEngine::Renderer::Vulkan {

struct SpirvCompileResult {
    std::vector<uint32_t> Words;
    std::string Log;
    bool Ok{false};
};

SpirvCompileResult CompileGlslToSpirv(VkShaderStageFlagBits Stage, const std::string& Source);
void ShutdownSpirvCompiler();

} // namespace SplatPortEngine::Renderer::Vulkan
