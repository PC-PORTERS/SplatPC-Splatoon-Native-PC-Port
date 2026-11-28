#pragma once

#include "Gx2/R700Types.hpp"
#include "Gx2/R700VulkanInterface.hpp"

#include <cstdint>
#include <span>
#include <string>

namespace SplatPortEngine::Renderer::Gx2 {

struct R700TranslateInput {
    const uint8_t* Data{nullptr};
    uint32_t Size{0};
    bool IsPixel{false};
    uint32_t NumAttribs{0};
    const uint32_t* ContextRegisters{nullptr};
    std::span<const R700FetchAttribute> Attributes{};
    R700TranslationInfo* Info{nullptr};
    bool Vulkan{false};
    bool VulkanNegativeOneToOne{false};
};

std::string TranslateR700ToGlsl(const R700TranslateInput& Input);

void ExtractShaderRegisters(uint32_t* Regs, const uint8_t* Descriptor, bool Pixel);
void ExtractTextureRegisters(uint32_t* Regs, const uint8_t* Texture, uint32_t NativeSlot);
R700TranslationReads ScanShaderReads(const uint8_t* Data, uint32_t Size, bool IsPixel);

std::string BuildRectGeometryShader(const char* VertexSource, bool Quad = false);
std::string TransformVulkanIntegerOutputs(const std::string& PixelSource, uint32_t UintMask, uint32_t SintMask);
std::string TransformVulkanCapturePosition(const std::string& Source);

} // namespace SplatPortEngine::Renderer::Gx2
