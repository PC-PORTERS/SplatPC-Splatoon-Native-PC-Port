#include "Backends/Vulkan/VkShader.hpp"

namespace SplatPortEngine::Renderer::Vulkan {

void SetShaderCacheDir(const std::string&) {}

bool CompileGlslToSpirv(VkShaderStageFlagBits, const std::string&, std::vector<uint32_t>&, std::string*) {
    return false;
}

uint64_t GetShaderDiskHits() {
    return 0;
}

uint64_t GetShaderCompileCount() {
    return 0;
}

} // namespace SplatPortEngine::Renderer::Vulkan
