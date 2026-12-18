#include "Gx2/RenderApi.hpp"
#include "Gx2/AsyncContext.hpp"
#include "Gx2/FrameInterp.hpp"
#include "Gx2/Surface.hpp"
#include "HostBridge.hpp"
#include "MemoryLayout.hpp"
#include "ModRenderBridge.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Ui/DisplaySettings.hpp"
#include "Utils.hpp"
#include "Utils/Binary.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkShader.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#if defined(__linux__)
#include <sys/sysinfo.h>
#include <unistd.h>
#endif

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

RenderState& State() {
    static RenderState S;
    return S;
}

RenderCounters& Counters() {
    static RenderCounters C;
    return C;
}

bool MemoryAccessible(const uint8_t* Mem, uint32_t Addr, uint64_t Size) {
    if (!Mem) return false;
    const auto& Host = GetHostCallbacks();
    if (Host.MemoryAccessible) return Host.MemoryAccessible(Mem, Addr, Size, Host.User);
    return uint64_t(Addr) + Size <= Common::MemoryLayout::ArenaEnd;
}

void WriteGuestMemory(uint8_t* Mem, uint32_t Addr, const void* Bytes, uint32_t Size) {
    if (!Mem || !Size) return;
    const auto& Host = GetHostCallbacks();
    if (Host.WriteGuestMemory) {
        Host.WriteGuestMemory(Mem, Addr, Bytes, Size, Host.User);
        return;
    }
    if (uint64_t(Addr) + Size <= Common::MemoryLayout::ArenaEnd) std::memcpy(Mem + Addr, Bytes, Size);
}

uint32_t ReadDescriptorWord(const uint8_t* Data, uint32_t Offset) {
    return Utils::ReadBe32(Data + Offset);
}

uint32_t ReadGuestU32(const uint8_t* Mem, uint32_t Addr) {
    return ReadDescriptorWord(Mem + Addr, 0);
}

uint64_t ReadGuestU64(const uint8_t* Mem, uint32_t Addr) {
    return Utils::ReadBe64(Mem + Addr);
}

ColorImageKey BuildColorImageKey(uint32_t Addr, uint8_t* Mem, const uint8_t* Descriptor) {
    const auto* Data = Descriptor ? Descriptor : (Mem + Addr);
    return {ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Image),
            ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Format),
            ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Width),
            ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Height),
            ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Pitch),
            ReadDescriptorWord(Data, Renderer::Gx2::ColorBufferOffset::ViewMip),
            ReadDescriptorWord(Data, Renderer::Gx2::ColorBufferOffset::ViewFirstSlice),
            ReadDescriptorWord(Data, Renderer::Gx2::ColorBufferOffset::ViewNumSlices),
            ReadDescriptorWord(Data, Renderer::Gx2::SurfaceOffset::Aa)};
}

TextureKey BuildTextureImageKey(uint8_t* Mem, const uint8_t* Descriptor) {
    TextureKey::second_type Layout{};
    for (size_t I = 0; I < Layout.size(); ++I) {
        Layout[I] = ReadDescriptorWord(Descriptor, static_cast<uint32_t>(I * 4));
    }
    return {reinterpret_cast<uintptr_t>(Mem), Layout};
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal

namespace SplatPortEngine::Renderer::Backends::Gx2 {

Renderer::Gx2::HostMemoryStats QueryHostMemoryStats() {
    const Utils::HostMemoryStats Host = Utils::QueryHostMemoryStats();
    return {Host.WorkingSetBytes, Host.PrivateBytes, Host.AvailableBytes, Host.TotalBytes};
}

bool SetDisplayResolution(uint32_t Width, uint32_t Height) {
    auto& S = Internal::State();
    if (!Width || !Height || !S.CbMap.empty() || !S.DepthMap.empty()) return false;
    if (::SplatPortEngine::Renderer::Vulkan::IsDeviceReady()) {
        const auto& Limits = ::SplatPortEngine::Renderer::Vulkan::GetCaps().Limits;
        if (Width > Limits.maxImageDimension2D || Height > Limits.maxImageDimension2D ||
            Width > Limits.maxFramebufferWidth || Height > Limits.maxFramebufferHeight) {
            return false;
        }
    }
    S.DisplayExtent = {Width, Height};
    return true;
}

static bool ModCompileGlsl(uint32_t VkShaderStage, const char* GlslSource, uint32_t** OutWords, size_t* OutWordCount,
                           char* OutLog, size_t OutLogSize) {
    if (!GlslSource || !OutWords || !OutWordCount) return false;
    *OutWords = nullptr;
    *OutWordCount = 0u;
    std::vector<uint32_t> Spirv;
    std::string Log;
    if (!::SplatPortEngine::Renderer::Vulkan::CompileGlslToSpirv(static_cast<VkShaderStageFlagBits>(VkShaderStage),
                                                                 GlslSource, Spirv, &Log)) {
        if (OutLog && OutLogSize > 0u) {
            const size_t CopyLen = std::min(Log.size(), OutLogSize - 1u);
            std::memcpy(OutLog, Log.data(), CopyLen);
            OutLog[CopyLen] = '\0';
        }
        return false;
    }
    if (Spirv.empty()) return false;
    auto* Buf = new uint32_t[Spirv.size()];
    std::memcpy(Buf, Spirv.data(), Spirv.size() * sizeof(uint32_t));
    *OutWords = Buf;
    *OutWordCount = Spirv.size();
    return true;
}

static void ModFreeSpirv(uint32_t* Words) {
    delete[] Words;
}

static void ResolveNativeResolution(uint32_t& OutW, uint32_t& OutH) {
    if (const SDL_DisplayMode* Mode = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay());
        Mode && Mode->w > 0 && Mode->h > 0) {
        OutW = static_cast<uint32_t>(Mode->w);
        OutH = static_cast<uint32_t>(Mode->h);
        return;
    }
    OutW = 1280u;
    OutH = 720u;
}

static void ApplyResolutionEnvOverride(uint32_t& TargetW, uint32_t& TargetH) {
    const std::string Env = Utils::GetEnv("SPLATPORT_RENDER_RESOLUTION");
    if (Env.empty()) return;

    struct NamedRes {
        const char* Name;
        uint32_t W;
        uint32_t H;
    };
    static constexpr NamedRes Presets[] = {
        {"720p", 1280u, 720u}, {"1080p", 1920u, 1080u}, {"1440p", 2560u, 1440u},
        {"4k", 3840u, 2160u},  {"4K", 3840u, 2160u},    {"2160p", 3840u, 2160u},
        {"8k", 7680u, 4320u},  {"8K", 7680u, 4320u},    {"4320p", 7680u, 4320u},
    };
    for (const auto& P : Presets) {
        if (Env == P.Name) {
            TargetW = P.W;
            TargetH = P.H;
            return;
        }
    }
    if (Env == "native") {
        ResolveNativeResolution(TargetW, TargetH);
        return;
    }
    uint32_t Pw = 0u, Ph = 0u;
    if (std::sscanf(Env.c_str(), "%ux%u", &Pw, &Ph) == 2 && Pw > 0u && Ph > 0u) {
        TargetW = Pw;
        TargetH = Ph;
    }
}

static void ApplyDisplayResolutionWithFallback(uint32_t TargetW, uint32_t TargetH) {
    if (SetDisplayResolution(TargetW, TargetH)) return;
    const auto& Limits = ::SplatPortEngine::Renderer::Vulkan::GetCaps().Limits;
    const uint32_t MaxDim =
        ::SplatPortEngine::Renderer::Vulkan::IsDeviceReady()
            ? std::min({Limits.maxImageDimension2D, Limits.maxFramebufferWidth, Limits.maxFramebufferHeight})
            : 0u;
    Utils::TraceLog(Utils::LogLevel::Warning, "gx2_render",
                    "requested render resolution %ux%u exceeds GPU limits (max %u); falling back", TargetW, TargetH,
                    MaxDim);
    static constexpr std::pair<uint32_t, uint32_t> Fallbacks[] = {
        {3840u, 2160u}, {2560u, 1440u}, {1920u, 1080u}, {1280u, 720u}};
    for (const auto [Fw, Fh] : Fallbacks) {
        if ((Fw < TargetW || Fh < TargetH) && SetDisplayResolution(Fw, Fh)) return;
    }
    SetDisplayResolution(1280u, 720u);
}

static void ConfigureResolutionAndBridge(const Ui::DisplayConfig& Cfg) {
    auto& S = Internal::State();
    uint32_t TargetW = Cfg.TargetWidth.load();
    uint32_t TargetH = Cfg.TargetHeight.load();
    if (TargetW == 0u || TargetH == 0u) ResolveNativeResolution(TargetW, TargetH);

    ApplyResolutionEnvOverride(TargetW, TargetH);
    ApplyDisplayResolutionWithFallback(TargetW, TargetH);
    S.Raster.Viewport = {0, 0, 1280, 720};

    SplatModVulkanContext VkCtx{};
    VkCtx.instance = ::SplatPortEngine::Renderer::Vulkan::GetInstance();
    VkCtx.physical_device = ::SplatPortEngine::Renderer::Vulkan::GetPhysicalDevice();
    VkCtx.device = ::SplatPortEngine::Renderer::Vulkan::GetDevice();
    VkCtx.queue = ::SplatPortEngine::Renderer::Vulkan::GetQueue();
    VkCtx.queue_family = ::SplatPortEngine::Renderer::Vulkan::GetQueueFamily();
    VkCtx.api_version = VK_API_VERSION_1_3;
    VkCtx.struct_size = sizeof(SplatModVulkanContext);
    VkCtx.vk_get_instance_proc_addr = reinterpret_cast<void*>(vkGetInstanceProcAddr);
    VkCtx.compile_glsl = &ModCompileGlsl;
    VkCtx.free_spirv = &ModFreeSpirv;
    VkCtx.get_recording_serial = &::SplatPortEngine::Renderer::Vulkan::GetRecordingSerial;
    VkCtx.get_completed_serial = &::SplatPortEngine::Renderer::Vulkan::GetCompletedSerial;
    ModRenderBridge::SetDeferCleanupHook(&::SplatPortEngine::Renderer::Vulkan::QueueDeferredCleanup);
    ModRenderBridge::NotifyInit(VkCtx);
    Utils::TraceLog(Utils::LogLevel::Info, "gx2_render", "Vulkan backend initialized (%s, %ux%u)\n",
                    ::SplatPortEngine::Renderer::Vulkan::GetCaps().DeviceName.c_str(), S.DisplayExtent.width,
                    S.DisplayExtent.height);
}

void InitRenderer() {
    auto& S = Internal::State();
    S.Regs[0xA206u] = 0x43Fu;
    for (uint32_t Unit = 0u; Unit < 18u; ++Unit) {
        S.Regs[0xE000u + Unit * 7u] = (S.Regs[0xE000u + Unit * 7u] & ~7u) | 1u;
        S.Regs[0xE460u + Unit * 7u] = (S.Regs[0xE460u + Unit * 7u] & ~7u) | 1u;
    }
    if (!::SplatPortEngine::Renderer::Vulkan::IsDeviceReady() &&
        !::SplatPortEngine::Renderer::Vulkan::InitDevice(static_cast<SDL_Window*>(Renderer::Gx2::GetAsyncWindow()),
                                                         true)) {
        Utils::TraceLog(Utils::LogLevel::Fatal, "gx2_render", "Vulkan initialization failed\n");
        std::exit(3);
    }
    if (Utils::IsEnv("SPLATPORT_VK_CACHE_DIR")) {
        ::SplatPortEngine::Renderer::Vulkan::SetShaderCacheDir(Utils::GetEnv("SPLATPORT_VK_CACHE_DIR"));
    } else if (const auto& Host = GetHostCallbacks(); Host.ResolveRuntimeDir) {
        if (const char* Resolved = Host.ResolveRuntimeDir("shader_cache", Host.User); Resolved && *Resolved)
            ::SplatPortEngine::Renderer::Vulkan::SetShaderCacheDir(Resolved);
    }
    ::SplatPortEngine::Renderer::Vulkan::SetSubmitHooks(Internal::BeforeSubmit, nullptr);
    ::SplatPortEngine::Renderer::Vulkan::SetLeaveRenderingHook(Internal::EndRendering);
    Renderer::Gx2::SetRenderSyncHooks(FlushRenderer, FinishRenderer, QueryPoll, QueryServiceWaiter);
    Renderer::Gx2::FrameInterp::SetQueryPollHook(QueryPollCompleted);

    const auto& Cfg = Ui::GetDisplayConfig();
    const float MaxDevAniso = ::SplatPortEngine::Renderer::Vulkan::GetCaps().Anisotropy
                                  ? ::SplatPortEngine::Renderer::Vulkan::GetCaps().MaxAnisotropy
                                  : 1.0f;
    S.SamplerMaxAnisotropy = std::min(MaxDevAniso, static_cast<float>(std::max(1, Cfg.MaxAnisotropy.load())));
    S.Raster = RasterState{};
    S.Raster.DepthTest = true;
    S.Raster.DepthWrite = true;
    S.Raster.DepthFunc = VK_COMPARE_OP_LESS_OR_EQUAL;
    S.Raster.Cull = true;
    S.Raster.CullFace = VK_CULL_MODE_BACK_BIT;
    S.Raster.FrontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    ConfigureResolutionAndBridge(Cfg);
}

void FinishGpuWork() {
    if (!::SplatPortEngine::Renderer::Vulkan::IsDeviceReady()) return;
    Internal::EndRendering();
    ::SplatPortEngine::Renderer::Vulkan::FlushQueuedDeferredCleanups();
    ::SplatPortEngine::Renderer::Vulkan::FinishCommands();
    ::SplatPortEngine::Renderer::Vulkan::DrainDeferredCleanups();
}

void ShutdownRenderer() {
    if (!::SplatPortEngine::Renderer::Vulkan::IsDeviceReady()) return;
    FinishGpuWork();
    ModRenderBridge::NotifyShutdown();
    ModRenderBridge::SetDeferCleanupHook(nullptr);
    Internal::ShutdownQueries();
    Internal::ShutdownDrawEngine();
    Internal::DestroySplash();
    Internal::ShutdownShadersAndPipelines();
    Internal::ShutdownTexViewsAndSamplers();
    Internal::ShutdownScanImages();

    auto& S = Internal::State();
    for (auto& [Key, Color] : S.CbMap) ::SplatPortEngine::Renderer::Vulkan::DestroyImage(Color.Img);
    for (auto& [Key, Depth] : S.DepthMap) ::SplatPortEngine::Renderer::Vulkan::DestroyImage(Depth.Img);
    for (auto& [Key, Tex] : S.TexMap) ::SplatPortEngine::Renderer::Vulkan::DestroyImage(Tex.Img);
    Internal::ResetTextureInvalidations();
    S = RenderState{};

    ::SplatPortEngine::Renderer::Vulkan::ShutdownShaderCache();
    ::SplatPortEngine::Renderer::Vulkan::ShutdownDevice();
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2
