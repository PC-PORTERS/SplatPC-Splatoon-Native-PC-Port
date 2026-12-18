#include "Backends/Vulkan/Gx2/VkProgramAsync.hpp"
#include "Backends/Vulkan/Gx2/VkProgramLinkerDetail.hpp"
#include "Backends/Vulkan/VkShader.hpp"
#include "Gx2/Surface.hpp"
#include "Ui/DisplaySettings.hpp"
#include "Utils.hpp"

#include <cstring>
#include <future>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

bool CanAsyncSkipDraw(const RenderState& S) {
    // Only skip recurring landscape screen 3D passes (e.g. 1280x720 TV or 854x480 DRC) with depth.
    // Persistent square atlases (1600x1600 ink maps), depth-only masks, precompute LUTs/cubemaps,
    // and depthless UI/composite passes often run once per hit or load and must compile synchronously.
    if ((S.Regs[0xA2ACu] & 1u) || !S.Framebuffer.Valid || !S.Framebuffer.Depth || S.Framebuffer.DepthOnly) return false;
    const ColorTarget* Primary = S.Framebuffer.Colors[0];
    if (!Primary || Primary->Width <= Primary->Height) return false;
    if (Primary->Gx2Format == Renderer::Gx2::SurfaceFormat::UnormR8 ||
        Primary->Gx2Format == Renderer::Gx2::SurfaceFormat::UnormR8G8) {
        return false;
    }
    if (S.Raster.Viewport[2] < 512 || S.Raster.Viewport[3] < 480) return false;
    return ::SplatPortEngine::Renderer::Ui::GetDisplayConfig().AsyncShaderCompile.load(std::memory_order_relaxed);
}

uint64_t ComputeProgramSourceHash(const char* VsGlsl, const char* PsGlsl,
                                  const std::array<Renderer::Gx2::R700TranslationInfo, 2>& Info, uint32_t Rect,
                                  uint32_t Points, const TranslationSpirvKeys* SpirvKeys) {
    const bool HasGlsl = (VsGlsl && *VsGlsl && PsGlsl && *PsGlsl);
    auto Mix = [](uint64_t& Acc, uint64_t Val) { Acc = Utils::HashCombine64(Acc, Val); };
    uint64_t H = 0u;
    if (HasGlsl) {
        H = Utils::HashBytes(VsGlsl, std::strlen(VsGlsl));
        Mix(H, Utils::HashBytes(PsGlsl, std::strlen(PsGlsl)));
    } else if (SpirvKeys) {
        auto MixKey = [&](const ::SplatPortEngine::Renderer::Vulkan::ShaderModuleKey& K) {
            Mix(H, K.A);
            Mix(H, K.B);
            Mix(H, K.Size);
            Mix(H, K.Stage);
        };
        MixKey(SpirvKeys->Vs);
        MixKey(SpirvKeys->Ps);
        if (Rect) MixKey(SpirvKeys->Gs);
    }
    Mix(H, (uint64_t(Rect) << 32) | Points);
    for (const auto& Stage : Info) {
        Mix(H, (uint64_t(Stage.UniformMode) << 16) | Stage.RegisterCount);
        Mix(H, (uint64_t(Stage.StreamoutMask) << 32) | Stage.Vk.PixelOutputs);
        for (const auto& Entry : Stage.Remapped) {
            const uint32_t Words[] = {Entry.IsRegister, Entry.Bank, Entry.Index, Entry.MappedIndex};
            Mix(H, Utils::HashBytes(Words, sizeof(Words)));
        }
        Mix(H, Utils::HashBytes(Stage.AttributeLocations.data(), sizeof(Stage.AttributeLocations)));
        Mix(H, Utils::HashBytes(Stage.BufferBindings.data(), sizeof(Stage.BufferBindings)));
        Mix(H, Utils::HashBytes(Stage.TextureCompare.data(), Stage.TextureCompare.size()));
    }
    return H;
}

bool CompileProgramStages(Program& P, bool ParallelPixel) {
    auto LoadStage = [](VkShaderStageFlagBits Stage, const std::string& Source,
                        const ::SplatPortEngine::Renderer::Vulkan::ShaderModuleKey& Key) {
        return !Source.empty() ? ::SplatPortEngine::Renderer::Vulkan::GetOrCreateShaderModule(Stage, Source)
                               : ::SplatPortEngine::Renderer::Vulkan::GetOrCreateShaderModuleByKey(Key);
    };
    std::future<VkShaderModule> Pixel;
    if (ParallelPixel) {
        Pixel = std::async(std::launch::async, [Prog = &P, LoadStage] {
            return LoadStage(VK_SHADER_STAGE_FRAGMENT_BIT, Prog->PsSource, Prog->PsKey);
        });
    }
    P.Vs = LoadStage(VK_SHADER_STAGE_VERTEX_BIT, P.VsSource, P.VsKey);
    if (P.Rect) P.Gs = LoadStage(VK_SHADER_STAGE_GEOMETRY_BIT, P.GsSource, P.GsKey);
    P.Ps = Pixel.valid() ? Pixel.get() : LoadStage(VK_SHADER_STAGE_FRAGMENT_BIT, P.PsSource, P.PsKey);
    P.Valid = P.Vs && P.Ps && (!P.Rect || P.Gs) && LinkerDetail::CreateProgramLayouts(P);
    if (!P.Valid && !P.VsSource.empty()) {
        Utils::TraceLog(Utils::LogLevel::Warning, "vkdbg", "LinkInvalid id=%u vs=%d ps=%d rect=%u gs=%d", P.Id,
                        P.Vs != VK_NULL_HANDLE, P.Ps != VK_NULL_HANDLE, P.Rect, P.Gs != VK_NULL_HANDLE);
    }
    return P.Valid;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
