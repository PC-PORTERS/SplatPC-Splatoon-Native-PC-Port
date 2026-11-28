#pragma once

#define VK_NO_PROTOTYPES
#include <volk.h>

#include <string>

namespace SplatPortEngine::Mods::Atmosphere {

VkShaderModule CompileGlslShaderModule(VkDevice Device, VkShaderStageFlagBits Stage, const std::string& Source);
void FinalizeShaderCompiler();

} // namespace SplatPortEngine::Mods::Atmosphere
