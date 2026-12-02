#include "Gx2/RenderApi.hpp"
#include "Gx2/FrameInterp.hpp"
#include "Gx2/Perf.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkDebugDiag.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkMemory.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

namespace DescriptorDetail {
::SplatPortEngine::Renderer::Vulkan::UploadSpan ZeroUbo{};
static ::SplatPortEngine::Renderer::Vulkan::UploadSpan GetZeroUbo() {
    if (!::SplatPortEngine::Renderer::Vulkan::KeepUploadSpanAlive(ZeroUbo)) {
        ZeroUbo = ::SplatPortEngine::Renderer::Vulkan::AllocateUpload(65536, 256);
        if (ZeroUbo.Data) std::memset(ZeroUbo.Data, 0, 65536);
    }
    return ZeroUbo;
}
} // namespace DescriptorDetail

void ResetZeroUboCache() {
    DescriptorDetail::ZeroUbo = {};
    ResetUniformSpanCache();
}

bool StageBuildUniformsAndTextures(uint8_t* Mem, Program& Prog, unsigned Stage, StageDescriptors& D) {
    auto& S = State();
    const auto& Info = Prog.Info[Stage];
    const auto& Vk = Info.Vk;
    if (Stage == 0) D.WriteCount = D.BufferCount = D.ImageCount = 0;
    const VkDeviceSize Align = std::max<VkDeviceSize>(
        ::SplatPortEngine::Renderer::Vulkan::GetCaps().Limits.minUniformBufferOffsetAlignment, 16);

    for (unsigned Slot = 0; Slot < 18u; ++Slot) {
        if (S.SamplerCompare[(Stage == 0 ? 18u : 0u) + Slot] != Info.TextureCompare[Slot])
            SetSamplerComparison((Stage == 0 ? 32u : 0u) + Slot, Info.TextureCompare[Slot]);
    }
    for (uint32_t M = Prog.LiveTextures[Stage]; M != 0u; M &= M - 1u) {
        RefreshBoundRenderTexture((Stage == 0 ? 32u : 0u) + static_cast<unsigned>(std::countr_zero(M)), Mem);
    }

    if (Vk.UniformVarsBinding >= 0) {
        auto& Block = Prog.UfBlockScratch[Stage];
        const size_t BlockSize = std::max<uint32_t>(Vk.UniformBlockBytes, 16u);
        Block.assign(BlockSize, '\0');
        auto Put = [&](int32_t Offset, const void* Data, size_t Bytes) {
            if (Offset >= 0 && size_t(Offset) + Bytes <= Block.size()) std::memcpy(Block.data() + Offset, Data, Bytes);
        };
        if (Info.UniformMode == 1u && Vk.OffsetRemapped >= 0 &&
            size_t(Vk.OffsetRemapped) + Info.Remapped.size() * 16u <= Block.size()) {
            char* Values = Block.data() + Vk.OffsetRemapped;
            for (const auto& Entry : Info.Remapped) {
                if (Entry.MappedIndex >= Info.Remapped.size()) continue;
                char* Dst = Values + Entry.MappedIndex * 16u;
                if (Entry.IsRegister) {
                    std::memcpy(Dst, S.UniformWords[Stage].data() + Entry.Index * 4u, 16);
                } else {
                    const auto& Blk = S.UniformBlocks[Stage][Entry.Bank];
                    const uint32_t Off = Entry.Index * 16u;
                    if (Blk.Address && Off + 16u <= Blk.Size && MemoryAccessible(Mem, Blk.Address + Off, 16u)) {
                        std::memcpy(Dst, Mem + Blk.Address + Off, 16u);
                    }
                }
            }
        } else if (Info.UniformMode == 2u && Vk.OffsetRegisters >= 0) {
            Put(Vk.OffsetRegisters, S.UniformWords[Stage].data(), size_t(std::min(Vk.RegisterVec4s, 256)) * 16u);
        }
        if (Vk.OffsetAlphaRef >= 0) {
            const uint32_t AlphaRef = S.Regs[0xA10Eu];
            Put(Vk.OffsetAlphaRef, &AlphaRef, 4u);
        }
        if (Vk.OffsetPointSize >= 0) Put(Vk.OffsetPointSize, &S.Raster.PointSize, 4);
        if (Vk.OffsetWindowToClip >= 0) {
            float Xs = 0.0f, Ys = 0.0f;
            std::memcpy(&Xs, &S.Regs[0xA10Fu], 4);
            std::memcpy(&Ys, &S.Regs[0xA111u], 4);
            const float T[2] = {Xs != 0.0f ? 1.0f / Xs : 0.0f, Ys != 0.0f ? -1.0f / Ys : 0.0f};
            Put(Vk.OffsetWindowToClip, T, 8);
        }
        if (Vk.OffsetFragCoordScale >= 0) {
            const auto FbScale = FramebufferCoordinateScale();
            const float Fcs[4] = {1.0f / FbScale[0], 1.0f / FbScale[1], 0.0f, 0.0f};
            Put(Vk.OffsetFragCoordScale, Fcs, 16);
        }
        for (uint32_t M = Prog.TexScaleMask[Stage]; M != 0u; M &= M - 1u) {
            const unsigned T = static_cast<unsigned>(std::countr_zero(M));
            const uint8_t Dim = Vk.TextureDim[T];
            const unsigned Idx = (Dim == 1u) ? 4u : (Dim == 3u) ? 1u : (Dim == 5u) ? 2u : (Dim == 4u) ? 3u : 0u;
            const TexObject* Tex = (Dim == 0u) ? nullptr : S.Units[(Stage == 0 ? 32u : 0u) + T][Idx];
            const auto Scale = Tex ? Tex->CoordinateScale : std::array<float, 2>{1.0f, 1.0f};
            Put(Vk.OffsetTexScale[T], Scale.data(), 8);
        }

        if (FrameInterp::IsReplaying())
            FrameInterp::ReplayUniformWords(Stage, Block.data(), Block.size());
        else if (FrameInterp::IsCapturing())
            FrameInterp::RecordUniformWords(Stage, Block.data(), Block.size());

        const ::SplatPortEngine::Renderer::Vulkan::UploadSpan Span =
            UploadProgramUfBlock(Prog, Stage, Block, BlockSize, Align);
        if (!Span.Data) return false;

        auto& Buf = D.Buffers[D.BufferCount++];
        Buf = {Span.BufferHandle, Span.Offset, BlockSize};
        auto& W = D.Writes[D.WriteCount++];
        W = {};
        W.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        W.dstBinding = static_cast<uint32_t>(Vk.UniformVarsBinding);
        W.descriptorCount = 1;
        W.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        W.pBufferInfo = &Buf;
    }

    for (uint32_t M = Prog.LiveBanks[Stage]; M != 0u; M &= M - 1u) {
        const unsigned Bank = static_cast<unsigned>(std::countr_zero(M));
        const int GlBind = Info.BufferBindings[Bank];
        auto& Blk = S.UniformBlocks[Stage][Bank];
        ::SplatPortEngine::Renderer::Vulkan::UploadSpan Span{};
        if (GlBind >= 0 && GlBind < 48 && Blk.Address && Blk.Size && MemoryAccessible(Mem, Blk.Address, Blk.Size)) {
            if (HasPendingStreamouts()) FlushStreamoutsIfOverlaps(Mem, Blk.Address, Blk.Size);
            const VkDeviceSize Declared = VkDeviceSize(Vk.UniformBufferVec4s[Bank]) * 16u;
            const VkDeviceSize Bytes = std::max<VkDeviceSize>(std::max<VkDeviceSize>(Blk.Size, Declared), 16u);
            const uint8_t* Src = nullptr;
            if (FrameInterp::IsReplaying())
                Src = FrameInterp::ReplayUniformBank(Stage, Bank, Blk.Size);
            else if (FrameInterp::IsCapturing())
                FrameInterp::RecordUniformBank(Stage, Bank, Mem + Blk.Address, Blk.Size);

            Span = UploadGuestUniformBlock(Mem, Blk.Address, Blk.Size, Bytes, Align, Src);
            if (!Span.Data) return false;
            S.UboBindingPoints[GlBind] = Span;
        } else if (GlBind >= 0 && GlBind < 48 &&
                   ::SplatPortEngine::Renderer::Vulkan::KeepUploadSpanAlive(S.UboBindingPoints[GlBind])) {
            Span = S.UboBindingPoints[GlBind];
        } else {
            const char* Reason = (GlBind < 0 || GlBind >= 48)  ? "bad_bind"
                                 : (!Blk.Address || !Blk.Size) ? "empty_blk"
                                                               : "bad_mem";
            ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteZeroUbo(Prog.Id, Stage, Bank, Blk.Address, Blk.Size,
                                                                        Reason);
            Span = DescriptorDetail::GetZeroUbo();
        }
        if (!Span.BufferHandle) return false;
        const VkDeviceSize Range =
            std::min<VkDeviceSize>(std::max<VkDeviceSize>(Span.Size, 16u),
                                   ::SplatPortEngine::Renderer::Vulkan::GetCaps().Limits.maxUniformBufferRange);
        auto& Buf = D.Buffers[D.BufferCount++];
        Buf = {Span.BufferHandle, Span.Offset, Range};
        auto& W = D.Writes[D.WriteCount++];
        W = {};
        W.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        W.dstBinding = static_cast<uint32_t>(Vk.UniformBufferBindings[Bank]);
        W.descriptorCount = 1;
        W.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        W.pBufferInfo = &Buf;
    }

    for (uint32_t M = Prog.LiveTextures[Stage]; M != 0u; M &= M - 1u) {
        const unsigned T = static_cast<unsigned>(std::countr_zero(M));
        const uint32_t Unit = (Stage == 0 ? 32u : 0u) + T;
        const uint32_t Dim = Vk.TextureDim[T];
        const bool Integer = Vk.TextureInteger[T], Shadow = Vk.TextureShadow[T];
        const uint32_t TargetIdx = (Dim == 1u) ? 4u : (Dim == 3u) ? 1u : (Dim == 5u) ? 2u : (Dim == 4u) ? 3u : 0u;
        TexObject* Tex = (Dim == 0u) ? nullptr : S.Units[Unit][TargetIdx];
        const auto& Samp = S.Samplers[(Stage == 0 ? 18u : 0u) + T];
        TexParams Params = Tex ? Tex->Params : TexParams{};
        if (Tex && Samp.Valid) Params = Samp.Params;
        const char* DummyReason = nullptr;
        bool Ok = Tex && Tex->ImagePtr && Tex->ImagePtr->Handle && Tex->CompleteStorage;
        if (!Ok) DummyReason = !Tex ? "no_tex" : (!Tex->ImagePtr || !Tex->ImagePtr->Handle) ? "no_img" : "incomplete";
        if (Ok && Shadow && !Tex->Depth) {
            if (TexObject* Copy = EnsureShadowDepthCopy(*Tex))
                Tex = Copy;
            else {
                Ok = false;
                DummyReason = "shadow_copy";
            }
        }
        if (Ok && Integer != Tex->Integer && (Tex->Compressed || !Integer)) {
            Ok = false;
            DummyReason = "int_mismatch";
        }
        if (!Ok) {
            ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteDummyTexture(
                Prog.Id, Stage, Unit, Dim, Integer, Shadow, S.BoundTextures[Unit].Address, Tex ? Tex->Gx2Format : 0u,
                (Tex && Tex->ImagePtr) ? Tex->ImagePtr->Desc.Width : 0u,
                (Tex && Tex->ImagePtr) ? Tex->ImagePtr->Desc.Height : 0u, DummyReason);
            Tex = DummyTexture(Dim ? Dim : 2u, Integer, false, Shadow);
            Params = Tex->Params;
        }
        VkImageView View = TextureObjectView(*Tex, Dim ? Dim : 2u, Integer, false);
        if (!View) {
            ::SplatPortEngine::Renderer::Vulkan::DebugDiag::NoteDummyTexture(
                Prog.Id, Stage, Unit, Dim, Integer, Shadow, S.BoundTextures[Unit].Address, Tex ? Tex->Gx2Format : 0u,
                (Tex && Tex->ImagePtr) ? Tex->ImagePtr->Desc.Width : 0u,
                (Tex && Tex->ImagePtr) ? Tex->ImagePtr->Desc.Height : 0u, "null_view");
            Tex = DummyTexture(Dim ? Dim : 2u, Integer, false, Shadow);
            Params = Tex->Params;
            View = TextureObjectView(*Tex, Dim ? Dim : 2u, Integer, false);
        }
        if (IsRenderingActive() && Tex->ImagePtr) {
            for (const ColorTarget* Color : S.Framebuffer.Colors) {
                if (Color && &Color->Img == Tex->ImagePtr) {
                    D.ReadsActiveAttachment = true;
                    break;
                }
            }
            if (!D.ReadsActiveAttachment && S.Framebuffer.Depth && &S.Framebuffer.Depth->Img == Tex->ImagePtr)
                D.ReadsActiveAttachment = true;
        }
        const VkSampler Sampler = TextureObjectSampler(Params, Shadow, Integer || Tex->Integer);
        auto& Img = D.Images[D.ImageCount++];
        Img = {Sampler, View, VK_IMAGE_LAYOUT_GENERAL};
        auto& W = D.Writes[D.WriteCount++];
        W = {};
        W.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        W.dstBinding = static_cast<uint32_t>(Vk.TextureBindings[T]);
        W.descriptorCount = 1;
        W.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        W.pImageInfo = &Img;
    }
    return true;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
