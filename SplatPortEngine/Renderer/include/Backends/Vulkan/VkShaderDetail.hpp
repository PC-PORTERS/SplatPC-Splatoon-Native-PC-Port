#pragma once

#include "Backends/Vulkan/VkShader.hpp"

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

namespace SplatPortEngine::Renderer::Vulkan::Detail {

using ShaderModuleKey = ::SplatPortEngine::Renderer::Vulkan::ShaderModuleKey;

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
bool LoadCachedSpirv(const ShaderModuleKey& Key, std::vector<uint32_t>& OutSpirv);
bool CompileGlslCached(VkShaderStageFlagBits Stage, const std::string& Source, const ShaderModuleKey& Key,
                       std::vector<uint32_t>& OutSpirv, std::string* OutLog);

} // namespace SplatPortEngine::Renderer::Vulkan::Detail
