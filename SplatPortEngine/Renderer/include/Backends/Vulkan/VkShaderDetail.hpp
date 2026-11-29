#pragma once

#include "Backends/Vulkan/VkShader.hpp"

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

namespace SplatPortEngine::Renderer::Vulkan::Detail {

struct ShaderModuleKey {
    uint64_t A{0};
    uint64_t B{0};
    uint64_t Size{0};
    uint32_t Stage{0};

    bool operator==(const ShaderModuleKey& Other) const {
        return A == Other.A && B == Other.B && Size == Other.Size && Stage == Other.Stage;
    }
};

struct ShaderModuleKeyHash {
    size_t operator()(const ShaderModuleKey& Key) const noexcept {
        return static_cast<size_t>(Key.A ^ (Key.B * 0x9E3779B97F4A7C15ull) ^ Key.Stage);
    }
};

extern std::string GlobalCacheDir;
extern ShaderDeviceHooks DeviceHooks;
extern std::atomic<uint64_t> CompileCount;
extern std::atomic<uint64_t> DiskHitCount;

ShaderModuleKey MakeModuleKey(VkShaderStageFlagBits Stage, const std::string& Source);
bool CompileGlslCached(VkShaderStageFlagBits Stage, const std::string& Source, const ShaderModuleKey& Key,
                       std::vector<uint32_t>& OutSpirv, std::string* OutLog);
void FinalizeGlslangIfNeeded();

} // namespace SplatPortEngine::Renderer::Vulkan::Detail
