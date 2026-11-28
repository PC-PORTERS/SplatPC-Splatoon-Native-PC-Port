#pragma once

#include "Gx2/R700Types.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace SplatPortEngine::Renderer::Gx2 {

struct R700VulkanInterface {
    int8_t Set{-1};
    int8_t UniformVarsBinding{-1};
    std::array<int8_t, 16> UniformBufferBindings{};
    std::array<uint32_t, 16> UniformBufferVec4s{};
    std::array<int8_t, 18> TextureBindings{};
    std::array<uint8_t, 18> TextureDim{};
    std::array<bool, 18> TextureInteger{};
    std::array<bool, 18> TextureShadow{};
    int32_t OffsetRemapped{-1};
    int32_t OffsetRegisters{-1};
    int32_t RegisterVec4s{0};
    int32_t OffsetAlphaRef{-1};
    int32_t OffsetPointSize{-1};
    int32_t OffsetFragCoordScale{-1};
    int32_t OffsetWindowToClip{-1};
    std::array<int32_t, 18> OffsetTexScale{};
    uint32_t UniformBlockBytes{0};
    uint32_t PixelOutputs{0};
};

struct R700TranslationInfo {
    std::vector<R700UniformEntry> Remapped;
    std::array<int8_t, 256> AttributeLocations{};
    std::array<int8_t, 16> BufferBindings{};
    uint32_t UniformMode{0};
    uint32_t RegisterCount{0};
    std::array<bool, 18> TextureCompare{};
    uint32_t StreamoutMask{0};
    std::array<uint32_t, 4> StreamoutStrides{};
    std::array<std::vector<uint8_t>, 4> StreamoutWrittenWords{};
    R700VulkanInterface Vk{};
};

struct R700TranslationReads {
    bool Valid{false};
    uint32_t VsParameterMask{0};
    uint32_t TextureUnitMask{0};
};

R700TranslationReads LastTranslationReads();

} // namespace SplatPortEngine::Renderer::Gx2
