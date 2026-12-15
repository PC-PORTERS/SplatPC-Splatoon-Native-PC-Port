#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/Gx2/SamplerAnisotropy.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Ui/DisplaySettings.hpp"

#include <algorithm>
#include <array>
#include <cstring>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

struct LastSamplerEntry {
    TexParams Params{};
    VkSampler Sampler{VK_NULL_HANDLE};
    bool Shadow{false};
    bool Integer{false};
    int ForcedAf{0};
};

namespace SamplerDetail {
std::array<LastSamplerEntry, 256> SamplerMru{};
} // namespace SamplerDetail

VkSampler TextureObjectSampler(const TexParams& P, bool Shadow, bool Integer) {
    const int ForcedAf =
        Ui::SanitizeAnisotropy(Ui::GetDisplayConfig().AnisotropicFiltering.load(std::memory_order_relaxed));
    uint32_t BiasBits = 0, MinBits = 0;
    std::memcpy(&BiasBits, &P.LodBias, 4);
    std::memcpy(&MinBits, &P.MinLod, 4);
    uint32_t H = uint32_t(P.MinFilter) * 2654435761u ^ uint32_t(P.MagFilter) * 2246822519u ^ (uint32_t(P.WrapS) << 6) ^
                 (uint32_t(P.WrapT) << 12) ^ (P.MaxLevel << 3) ^ BiasBits ^ (MinBits << 1) ^ (uint32_t(Shadow) << 18) ^
                 (uint32_t(Integer) << 19) ^ (uint32_t(ForcedAf) << 20);
    H ^= H >> 16;
    auto& Slot = SamplerDetail::SamplerMru[H & (SamplerDetail::SamplerMru.size() - 1u)];
    if (Slot.Sampler && Slot.Shadow == Shadow && Slot.Integer == Integer && Slot.ForcedAf == ForcedAf &&
        Slot.Params == P) {
        return Slot.Sampler;
    }

    const auto& Caps = ::SplatPortEngine::Renderer::Vulkan::GetCaps();
    VkSamplerCreateInfo Info{};
    Info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    Info.magFilter = Integer ? VK_FILTER_NEAREST : P.MagFilter;
    Info.minFilter = Integer ? VK_FILTER_NEAREST : P.MinFilter;
    const bool LinearFilter = Info.minFilter == VK_FILTER_LINEAR && Info.magFilter == VK_FILTER_LINEAR;
    const float Aniso = Anisotropy::EffectiveAnisotropy(P.Anisotropy, P.Mipmapped, LinearFilter, Shadow, Integer,
                                                        ForcedAf, Caps.Anisotropy, Caps.MaxAnisotropy);
    Info.mipmapMode = Integer ? VK_SAMPLER_MIPMAP_MODE_NEAREST
                              : ((P.MipmapMode == VK_SAMPLER_MIPMAP_MODE_LINEAR || (ForcedAf > 1 && Aniso > 1.0f))
                                     ? VK_SAMPLER_MIPMAP_MODE_LINEAR
                                     : VK_SAMPLER_MIPMAP_MODE_NEAREST);
    auto SafeWrap = [&Caps](VkSamplerAddressMode M) {
        return (M == VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE && !Caps.MirrorClampToEdge)
                   ? VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT
                   : M;
    };
    Info.addressModeU = SafeWrap(P.WrapS);
    Info.addressModeV = SafeWrap(P.WrapT);
    Info.addressModeW = SafeWrap(P.WrapR);
    const float MaxBias = Caps.Limits.maxSamplerLodBias;
    Info.mipLodBias = std::clamp(P.LodBias, -MaxBias, MaxBias);
    Info.anisotropyEnable = Aniso > 1.0f ? VK_TRUE : VK_FALSE;
    Info.maxAnisotropy = Aniso;
    Info.compareEnable = Shadow ? VK_TRUE : VK_FALSE;
    Info.compareOp = Shadow ? P.CompareOp : VK_COMPARE_OP_NEVER;
    Info.minLod = P.Mipmapped ? std::max(-1000.0f, P.MinLod) : 0.0f;
    Info.maxLod = P.Mipmapped ? std::max(Info.minLod, std::min(1000.0f, P.MaxLod)) : 0.25f;

    const auto& B = P.Border;
    if (B[0] == 0.0f && B[1] == 0.0f && B[2] == 0.0f && B[3] == 0.0f) {
        Info.borderColor = Integer ? VK_BORDER_COLOR_INT_TRANSPARENT_BLACK : VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
    } else if (B[0] == 0.0f && B[1] == 0.0f && B[2] == 0.0f && B[3] == 1.0f) {
        Info.borderColor = Integer ? VK_BORDER_COLOR_INT_OPAQUE_BLACK : VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK;
    } else if (B[0] == 1.0f && B[1] == 1.0f && B[2] == 1.0f && B[3] == 1.0f) {
        Info.borderColor = Integer ? VK_BORDER_COLOR_INT_OPAQUE_WHITE : VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
    } else if (::SplatPortEngine::Renderer::Vulkan::GetCaps().CustomBorderColor) {
        Info.borderColor = Integer ? VK_BORDER_COLOR_INT_CUSTOM_EXT : VK_BORDER_COLOR_FLOAT_CUSTOM_EXT;
    } else {
        Info.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
    }

    VkSampler Result = VK_NULL_HANDLE;
    if (Info.borderColor == VK_BORDER_COLOR_FLOAT_CUSTOM_EXT || Info.borderColor == VK_BORDER_COLOR_INT_CUSTOM_EXT) {
        VkClearColorValue Color{};
        std::memcpy(Color.float32, P.Border.data(), 16);
        Result = ::SplatPortEngine::Renderer::Vulkan::GetSampler(Info, &Color);
    } else {
        Result = ::SplatPortEngine::Renderer::Vulkan::GetSampler(Info);
    }
    Slot = {P, Result, Shadow, Integer, ForcedAf};
    return Result;
}

void ResetSamplerMruCache() {
    SamplerDetail::SamplerMru.fill({});
    for (auto& Samp : State().Samplers) Samp.CachedSampler = VK_NULL_HANDLE;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
