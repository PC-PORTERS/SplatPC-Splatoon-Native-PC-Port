#pragma once

#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <volk.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace SplatPortEngine::Renderer::Vulkan {

void SetShaderCacheDir(const std::string& Directory);
const std::string& GetShaderCacheDir();

bool CompileGlslToSpirv(VkShaderStageFlagBits Stage, const std::string& Source, std::vector<uint32_t>& OutSpirv,
                        std::string* OutLog = nullptr);

VkShaderModule GetOrCreateShaderModule(VkShaderStageFlagBits Stage, const std::string& Source);
VkPipelineCache GetPipelineCache();
void FlushShaderCache();
void ShutdownShaderCache();

uint64_t GetShaderCompileCount();
uint64_t GetShaderDiskHits();
uint64_t GetShaderModuleCount();

uint64_t StableContentHash(const void* Data, size_t Bytes, uint64_t Seed = 0xCBF29CE484222325ull);

// Hook injected by device module once VkDevice/cache callbacks are bound.
struct ShaderDeviceHooks {
    VkDevice (*GetDevice)(){nullptr};
    std::string (*GetCacheTag)(){nullptr};
};

void SetShaderDeviceHooks(const ShaderDeviceHooks& Hooks);

} // namespace SplatPortEngine::Renderer::Vulkan
