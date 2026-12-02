#pragma once

#include "Backends/Vulkan/VkImages.hpp"

#include <array>
#include <cstdint>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

enum class TexTarget : uint32_t {
    Texture2D = 0,
    Texture2DArray = 1,
    Texture3D = 2,
    TextureCubeArray = 3,
    Texture1D = 4,
};

struct VkFormatInfo {
    VkFormat Format{VK_FORMAT_UNDEFINED};
    VkFormat Attachment{VK_FORMAT_UNDEFINED};
    uint32_t Bpp{0};
    bool Compressed{false};
    uint32_t Block{0};
    bool Depth{false};
    bool Integer{false};
    bool Srgb{false};
};

struct TexParams {
    VkFilter MagFilter{VK_FILTER_LINEAR};
    VkFilter MinFilter{VK_FILTER_LINEAR};
    VkSamplerMipmapMode MipmapMode{VK_SAMPLER_MIPMAP_MODE_NEAREST};
    bool Mipmapped{false};
    VkSamplerAddressMode WrapS{VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE};
    VkSamplerAddressMode WrapT{VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE};
    VkSamplerAddressMode WrapR{VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE};
    float MinLod{0.0f};
    float MaxLod{0.0f};
    float LodBias{0.0f};
    float Anisotropy{1.0f};
    VkCompareOp CompareOp{VK_COMPARE_OP_NEVER};
    bool CompareEnable{false};
    std::array<float, 4> Border{};
    uint32_t BaseLevel{0};
    uint32_t MaxLevel{1000};

    bool operator==(const TexParams& Other) const = default;
};

struct TexObject {
    uint32_t Id{0};
    ::SplatPortEngine::Renderer::Vulkan::Image* ImagePtr{nullptr};
    TexTarget Target{TexTarget::Texture2D};
    uint32_t Gx2Format{0};
    VkFormat ViewFormat{VK_FORMAT_UNDEFINED};
    uint32_t Levels{1};
    uint32_t Layers{1};
    uint32_t Swizzle{0x06880000u};
    bool Integer{false};
    bool Depth{false};
    bool Compressed{false};
    bool CompleteStorage{true};
    uint64_t ContentHash{0};
    TexParams Params{};
    std::array<float, 2> CoordinateScale{1.0f, 1.0f};

    VkImageView CachedView{VK_NULL_HANDLE};
    uint64_t CachedImageSerial{0};
    uint32_t CachedGx2Format{0};
    VkFormat CachedViewFormat{VK_FORMAT_UNDEFINED};
    uint32_t CachedSwizzle{0};
    uint32_t CachedBaseLevel{0};
    uint32_t CachedMaxLevel{0};
    uint32_t CachedLevels{0};
    uint32_t CachedLayers{0};
    uint8_t CachedViewFlags{0};
    void* OwnerEntry{nullptr};
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2
