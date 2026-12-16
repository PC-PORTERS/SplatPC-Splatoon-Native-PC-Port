#include "Gx2/RenderApi.hpp"
#include "Gx2/ShaderKey.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkDevice.hpp"

#include <algorithm>
#include <bit>
#include <cstring>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

void ApplyNativeSampler(unsigned SamplerIdx) {
    auto& S = State();
    auto& P = S.Samplers[SamplerIdx].Params;
    const unsigned Stage = SamplerIdx / 18u;
    const unsigned Slot = SamplerIdx % 18u;
    const uint32_t W0 = S.Regs[0xF000u + SamplerIdx * 3u];
    const uint32_t W1 = S.Regs[0xF001u + SamplerIdx * 3u];

    const VkSamplerAddressMode MirrorClamp = ::SplatPortEngine::Renderer::Vulkan::GetCaps().MirrorClampToEdge
                                                 ? VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE
                                                 : VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
    const VkSamplerAddressMode Wraps[8] = {
        VK_SAMPLER_ADDRESS_MODE_REPEAT,          VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT,
        VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,   MirrorClamp,
        VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,   VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
        VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
    };
    P.WrapS = Wraps[W0 & 7u];
    P.WrapT = Wraps[(W0 >> 3) & 7u];
    P.WrapR = Wraps[(W0 >> 6) & 7u];

    const bool LinearMin = ((W0 >> 12) & 3u) != 0u;
    const bool LinearMag = ((W0 >> 9) & 3u) != 0u;
    const unsigned Mip = (W0 >> 17) & 3u;
    P.MagFilter = LinearMag ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    P.MinFilter = LinearMin ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    P.Mipmapped = (Mip != 0u);
    P.MipmapMode = (Mip >= 2u) ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    P.MinLod = float(W1 & 1023u) / 64.0f;
    P.MaxLod = float((W1 >> 10) & 1023u) / 64.0f;
    P.LodBias = float(int32_t(W1) >> 20) / 64.0f;
    P.Anisotropy = S.SamplerMaxAnisotropy > 1.0f
                       ? std::min(S.SamplerMaxAnisotropy, float(1u << std::min((W0 >> 19) & 7u, 4u)))
                       : 1.0f;
    P.Border = {};
    const uint32_t BorderType = (W0 >> 22) & 3u;
    if (BorderType == 1u) {
        P.Border[3] = 1.0f;
    } else if (BorderType == 2u) {
        P.Border.fill(1.0f);
    } else if (BorderType == 3u) {
        for (unsigned I = 0; I < 4; ++I) {
            std::memcpy(&P.Border[I], &S.Regs[0xA400u + Stage * 0x80u + Slot * 4u + I], 4);
        }
    }
    P.CompareOp = Gx2CompareToVk((W0 >> 26) & 7u);
    P.CompareEnable = S.SamplerCompare[SamplerIdx];
    P.BaseLevel = 0;
    P.MaxLevel = 1000;
    ++S.Samplers[SamplerIdx].Generation;
    S.Samplers[SamplerIdx].CachedSampler = VK_NULL_HANDLE;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal

namespace SplatPortEngine::Renderer::Backends::Gx2 {

void SetSamplerComparison(uint32_t NativeSlot, bool Compare) {
    auto& S = Internal::State();
    if (NativeSlot / 32u >= 3u || NativeSlot % 32u >= 18u) return;
    const unsigned SamplerIdx = (NativeSlot / 32u) * 18u + (NativeSlot % 32u);
    if (S.SamplerCompare[SamplerIdx] != Compare) {
        S.SamplerCompare[SamplerIdx] = Compare;
        ++S.Samplers[SamplerIdx].Generation;
        S.Samplers[SamplerIdx].CachedSampler = VK_NULL_HANDLE;
        if (SamplerIdx < 36u) ++S.SamplerGen[SamplerIdx < 18u ? 1u : 0u];
        if (S.Samplers[SamplerIdx].Valid) Internal::ApplyNativeSampler(SamplerIdx);
    }
}

void ApplyRegisters(const Renderer::Gx2::RegisterWrite* Writes, size_t Count) {
    auto& S = Internal::State();
    uint64_t SamplerMask = 0;
    bool AnyChanged = false;
    bool AnyPipelineChanged = false;
    bool AnyUfChanged = false;
    bool AnyTranslatorChanged = false;
    bool AnyRaster = false;
    for (size_t I = 0; I < Count; ++I) {
        const uint32_t Idx = Writes[I].Index;
        if (Idx >= S.Regs.size()) continue;
        const uint32_t Val = Writes[I].Value;
        const bool Changed = S.Regs[Idx] != Val;
        S.Regs[Idx] = Val;
        AnyChanged |= Changed;
        if (Changed && (Idx == 0xA08Eu || (Idx >= 0xA1E0u && Idx <= 0xA1E7u) || Idx == 0xA202u || Idx == 0xA204u ||
                        Idx == 0xA2ACu))
            AnyPipelineChanged = true;
        if (Changed && (Idx == 0xA10Eu || Idx == 0xA10Fu || Idx == 0xA111u || Idx == 0xA280u)) AnyUfChanged = true;
        if (Changed && Idx >= 0xA0E0u && Idx < 0xA100u) ++S.VsImportRegGen;
        if (Changed && ::SplatPortEngine::Renderer::Gx2::TranslatorReadsRegister(Idx)) AnyTranslatorChanged = true;
        if (Idx == 0xA216u) S.VsFromRegs = true;
        if (Idx == 0xA210u) S.PsFromRegs = true;
        if (Idx == 0xA238u) AnyChanged |= Renderer::Gx2::ApplySemanticClear(S.Regs.data(), Val);
        if (Idx >= 0xF000u && Idx < 0xF000u + 54u * 3u) {
            const unsigned SamplerIdx = (Idx - 0xF000u) / 3u;
            if (Changed || !S.Samplers[SamplerIdx].Valid) {
                SamplerMask |= 1ull << SamplerIdx;
                S.Samplers[SamplerIdx].Valid = true;
            }
        } else if (Idx >= 0xA400u && Idx < 0xA400u + 2u * 0x80u + 18u * 4u) {
            const unsigned Off = Idx - 0xA400u;
            const unsigned Stage = Off >> 7;
            const unsigned Rem = Off & 0x7Fu;
            if (Stage < 3u && Rem < 18u * 4u && Changed) SamplerMask |= 1ull << (Stage * 18u + (Rem >> 2));
        } else if (Idx >= 0xA080u && Idx <= 0xA390u) {
            AnyRaster = true;
        }
    }
    if (AnyChanged) ++S.RegGeneration;
    if (AnyPipelineChanged) ++S.PipelineRegGen;
    if (AnyUfChanged) ++S.UfRegGeneration;
    if (AnyTranslatorChanged) ++S.TranslatorRegGen;
    while (SamplerMask != 0u) {
        const unsigned SamplerIdx = static_cast<unsigned>(std::countr_zero(SamplerMask));
        SamplerMask &= SamplerMask - 1u;
        if (SamplerIdx < 36u) ++S.SamplerGen[SamplerIdx < 18u ? 1u : 0u];
        if (S.Samplers[SamplerIdx].Valid) Internal::ApplyNativeSampler(SamplerIdx);
    }
    if (AnyRaster) Internal::ApplyNativeRasterRegisters(Writes, Count);
}

uint32_t GetRegister(uint32_t Index) {
    const auto& S = Internal::State();
    return Index < S.Regs.size() ? S.Regs[Index] : 0u;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2
