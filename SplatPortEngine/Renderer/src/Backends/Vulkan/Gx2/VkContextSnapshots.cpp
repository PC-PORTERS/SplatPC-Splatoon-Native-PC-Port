#include "Gx2/RenderApi.hpp"
#include "MemoryLayout.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"

#include <cstring>
#include <utility>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

void SaveContextState(uint32_t ContextState) {
    auto& S = Internal::State();
    NativeContextSnapshot Snap{};
    Snap.ColorTargets = S.ColorTargets;
    Snap.DepthTargetPtr = S.DepthTargetPtr;
    Snap.ColorTargetKeys = S.ColorTargetKeys;
    Snap.DepthTargetKey = S.DepthTargetKey;
    Snap.BoundTextures = S.BoundTextures;
    for (unsigned Slot = 0; Slot < 32; ++Slot) {
        Snap.AttribBuffers[Slot] = {S.Attrib[Slot].GuestAddr, S.Attrib[Slot].Size, S.Attrib[Slot].Stride};
    }
    for (unsigned Stage = 0; Stage < 2; ++Stage) {
        for (unsigned Bank = 0; Bank < 16; ++Bank) {
            Snap.UniformBlocks[Stage][Bank] = {S.UniformBlocks[Stage][Bank].Address, S.UniformBlocks[Stage][Bank].Size};
        }
    }
    Snap.VertexShader = S.CurVs;
    Snap.PixelShader = S.CurPs;
    Snap.FetchShader = S.ActiveFetch;
    Snap.CurVsAttribs = S.CurVsAttribs;
    Snap.VertexFromRegs = S.VsFromRegs;
    Snap.PixelFromRegs = S.PsFromRegs;
    S.ContextSnapshots[ContextState] = std::move(Snap);
}

void RestoreContextState(uint32_t ContextState, uint8_t* Mem) {
    auto& S = Internal::State();
    const auto It = S.ContextSnapshots.find(ContextState);
    if (It == S.ContextSnapshots.end()) return;
    const auto Snap = It->second;
    S.ColorTargets = Snap.ColorTargets;
    S.DepthTargetPtr = Snap.DepthTargetPtr;
    S.ColorTargetKeys = Snap.ColorTargetKeys;
    S.DepthTargetKey = Snap.DepthTargetKey;
    S.CurVs = Snap.VertexShader;
    S.CurPs = Snap.PixelShader;
    S.CurVsInfo = (!Snap.VertexFromRegs && Snap.VertexShader && Mem)
                      ? Renderer::Gx2::ReadShaderProgramInfo({Mem, ::SplatPortEngine::Common::MemoryLayout::ArenaEnd},
                                                             Snap.VertexShader, false)
                      : Renderer::Gx2::ShaderProgramInfo{};
    S.CurPsInfo = (!Snap.PixelFromRegs && Snap.PixelShader && Mem)
                      ? Renderer::Gx2::ReadShaderProgramInfo({Mem, ::SplatPortEngine::Common::MemoryLayout::ArenaEnd},
                                                             Snap.PixelShader, true)
                      : Renderer::Gx2::ShaderProgramInfo{};
    S.CurVsAttribs = Snap.CurVsAttribs;
    S.VsFromRegs = Snap.VertexFromRegs;
    S.PsFromRegs = Snap.PixelFromRegs;
    ++S.RegGeneration;
    ++S.PipelineRegGen;
    ++S.FramebufferGen;
    ++S.UfRegGeneration;
    ++S.VsImportRegGen;
    ++S.TranslatorRegGen;
    ++S.TranslatorTexGen;
    ++S.AttribGen;
    ++S.TextureGen[0];
    ++S.TextureGen[1];
    ++S.SamplerGen[0];
    ++S.SamplerGen[1];
    ++S.ShaderGeneration;
    const auto PrevTextures = S.BoundTextures;
    S.BoundTextures = Snap.BoundTextures;
    for (unsigned Slot = 0; Slot < 32; ++Slot) {
        S.Attrib[Slot] = {Snap.AttribBuffers[Slot][0], Snap.AttribBuffers[Slot][1], Snap.AttribBuffers[Slot][2]};
    }
    for (unsigned Stage = 0; Stage < 2; ++Stage) {
        for (unsigned Bank = 0; Bank < 16; ++Bank) {
            S.UniformBlocks[Stage][Bank].Address = Snap.UniformBlocks[Stage][Bank][0];
            S.UniformBlocks[Stage][Bank].Size = Snap.UniformBlocks[Stage][Bank][1];
        }
    }
    S.ActiveFetch = Snap.FetchShader;
    S.BoundAliasMemoEntries.fill({});
    for (unsigned Slot = 0; Slot < S.BoundTextures.size(); ++Slot) {
        const auto& B = Snap.BoundTextures[Slot];
        if (!B.Address) {
            S.Units[Slot].fill(nullptr);
            S.TextureEntries[Slot] = nullptr;
            continue;
        }
        if (PrevTextures[Slot].Address != B.Address ||
            std::memcmp(PrevTextures[Slot].Descriptor.data(), B.Descriptor.data(), B.Descriptor.size()) != 0) {
            S.Units[Slot].fill(nullptr);
            S.TextureEntries[Slot] = nullptr;
            UploadTexture(B.Address, Slot, Mem, B.Descriptor.data());
        }
    }
    Internal::BindTargetFramebuffer();
    ++S.UniformGeneration[0];
    ++S.UniformGeneration[1];
    ++S.UniformRegGen[0];
    ++S.UniformRegGen[1];
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2
