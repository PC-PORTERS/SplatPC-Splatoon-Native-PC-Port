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

struct ShaderModuleKey {
    uint64_t A{0};
    uint64_t B{0};
    uint64_t Size{0};
    uint32_t Stage{0};

    bool operator==(const ShaderModuleKey& Other) const {
        return A == Other.A && B == Other.B && Size == Other.Size && Stage == Other.Stage;
    }
};

void SetShaderCacheDir(const std::string& Directory);
const std::string& GetShaderCacheDir();

ShaderModuleKey ComputeShaderModuleKey(VkShaderStageFlagBits Stage, const std::string& Source);
bool HasCachedSpirvOnDisk(const ShaderModuleKey& Key);

bool CompileGlslToSpirv(VkShaderStageFlagBits Stage, const std::string& Source, std::vector<uint32_t>& OutSpirv,
                        std::string* OutLog = nullptr);

VkShaderModule GetOrCreateShaderModule(VkShaderStageFlagBits Stage, const std::string& Source);
VkShaderModule GetOrCreateShaderModuleByKey(const ShaderModuleKey& Key);
VkPipelineCache GetPipelineCache();
void FlushShaderCache();
void ShutdownShaderCache();

uint64_t GetShaderCompileCount();
uint64_t GetShaderDiskHits();
uint64_t GetShaderModuleCount();
void AdjustPendingShaderCompileCount(int64_t Delta);
uint64_t GetPendingShaderCompileCount();
void RecordAsyncSkippedDraw();
uint64_t GetAsyncSkippedDrawCount();

// Hook injected by device module once VkDevice/cache callbacks are bound.
struct ShaderDeviceHooks {
    VkDevice (*GetDevice)(){nullptr};
    std::string (*GetCacheTag)(){nullptr};
};

void SetShaderDeviceHooks(const ShaderDeviceHooks& Hooks);

} // namespace SplatPortEngine::Renderer::Vulkan
