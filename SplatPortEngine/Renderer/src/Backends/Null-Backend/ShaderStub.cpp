#include "Backends/Vulkan/VkShader.hpp"

namespace SplatPortEngine::Renderer::Vulkan {

void SetShaderCacheDir(const std::string&) {}

ShaderModuleKey ComputeShaderModuleKey(VkShaderStageFlagBits, const std::string&) {
    return {};
}

bool HasCachedSpirvOnDisk(const ShaderModuleKey&) {
    return false;
}

bool CompileGlslToSpirv(VkShaderStageFlagBits, const std::string&, std::vector<uint32_t>&, std::string*) {
    return false;
}

VkShaderModule GetOrCreateShaderModuleByKey(const ShaderModuleKey&) {
    return VK_NULL_HANDLE;
}

uint64_t GetShaderDiskHits() {
    return 0;
}

uint64_t GetShaderCompileCount() {
    return 0;
}

void AdjustPendingShaderCompileCount(int64_t) {}

uint64_t GetPendingShaderCompileCount() {
    return 0;
}

void RecordAsyncSkippedDraw() {}

uint64_t GetAsyncSkippedDrawCount() {
    return 0;
}

} // namespace SplatPortEngine::Renderer::Vulkan
