#include "Gx2/RenderApi.hpp"
#include "Gx2/AsyncContext.hpp"
#include "Gx2/FrameInterp.hpp"
#include "Gx2/Surface.hpp"
#include "HostBridge.hpp"
#include "MemoryLayout.hpp"
#include "ModRenderBridge.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/PresentFx.hpp"
#include "Ui/DisplaySettings.hpp"
#include "Utils.hpp"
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
    return (uint32_t(Data[Offset]) << 24) | (uint32_t(Data[Offset + 1]) << 16) | (uint32_t(Data[Offset + 2]) << 8) |
           uint32_t(Data[Offset + 3]);
}

uint32_t ReadGuestU32(const uint8_t* Mem, uint32_t Addr) {
    return ReadDescriptorWord(Mem + Addr, 0);
}

uint64_t ReadGuestU64(const uint8_t* Mem, uint32_t Addr) {
    return (uint64_t(ReadGuestU32(Mem, Addr)) << 32) | ReadGuestU32(Mem, Addr + 4);
}

ColorImageKey BuildColorImageKey(uint32_t Addr, uint8_t* Mem, const uint8_t* Descriptor) {
    const auto* Data = Descriptor ? Descriptor : (Mem + Addr);
    return {ReadDescriptorWord(Data, SurfaceOffset::Image),
            ReadDescriptorWord(Data, SurfaceOffset::Format),
            ReadDescriptorWord(Data, SurfaceOffset::Width),
            ReadDescriptorWord(Data, SurfaceOffset::Height),
            ReadDescriptorWord(Data, SurfaceOffset::Pitch),
            ReadDescriptorWord(Data, ColorBufferOffset::ViewMip),
            ReadDescriptorWord(Data, ColorBufferOffset::ViewFirstSlice),
            ReadDescriptorWord(Data, ColorBufferOffset::ViewNumSlices),
            ReadDescriptorWord(Data, SurfaceOffset::Aa)};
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

HostMemoryStats QueryHostMemoryStats() {
    HostMemoryStats Stats{};
#if defined(__linux__)
    struct sysinfo Info{};
    if (sysinfo(&Info) == 0) {
        Stats.TotalBytes = uint64_t(Info.totalram) * Info.mem_unit;
        Stats.AvailableBytes = uint64_t(Info.freeram) * Info.mem_unit;
    }
    if (FILE* File = std::fopen("/proc/self/statm", "r")) {
        unsigned long long SizePages = 0, ResidentPages = 0;
        if (std::fscanf(File, "%llu %llu", &SizePages, &ResidentPages) == 2) {
            const uint64_t Page = static_cast<uint64_t>(sysconf(_SC_PAGESIZE));
            Stats.WorkingSetBytes = ResidentPages * Page;
            Stats.PrivateBytes = SizePages * Page;
        }
        std::fclose(File);
    }
#endif
    return Stats;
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

static void ConfigureResolutionAndBridge(const Ui::DisplayConfig& Cfg) {
    auto& S = Internal::State();
    const uint32_t CfgW = Cfg.TargetWidth.load();
    const uint32_t CfgH = Cfg.TargetHeight.load();
    uint32_t TargetW = CfgW;
    uint32_t TargetH = CfgH;
    auto ResolveNative = [&]() {
        if (const SDL_DisplayMode* Mode = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay());
            Mode && Mode->w > 0 && Mode->h > 0) {
            TargetW = static_cast<uint32_t>(Mode->w);
            TargetH = static_cast<uint32_t>(Mode->h);
        } else {
            TargetW = 1280u;
            TargetH = 720u;
        }
    };
    if (TargetW == 0u || TargetH == 0u) ResolveNative();

    const std::string Env = Utils::GetEnv({"SPLATPORT_RENDER_RESOLUTION", "RBREW_RENDER_RESOLUTION"});
    if (!Env.empty()) {
        uint32_t Pw = 0, Ph = 0;
        if (std::strcmp(Env.c_str(), "720p") == 0) {
            TargetW = 1280u;
            TargetH = 720u;
        } else if (std::strcmp(Env.c_str(), "1080p") == 0) {
            TargetW = 1920u;
            TargetH = 1080u;
        } else if (std::strcmp(Env.c_str(), "1440p") == 0) {
            TargetW = 2560u;
            TargetH = 1440u;
        } else if (std::strcmp(Env.c_str(), "4k") == 0 || std::strcmp(Env.c_str(), "4K") == 0 ||
                   std::strcmp(Env.c_str(), "2160p") == 0) {
            TargetW = 3840u;
            TargetH = 2160u;
        } else if (std::strcmp(Env.c_str(), "8k") == 0 || std::strcmp(Env.c_str(), "8K") == 0 ||
                   std::strcmp(Env.c_str(), "4320p") == 0) {
            TargetW = 7680u;
            TargetH = 4320u;
        } else if (std::strcmp(Env.c_str(), "native") == 0) {
            ResolveNative();
        } else if (std::sscanf(Env.c_str(), "%ux%u", &Pw, &Ph) == 2 && Pw > 0 && Ph > 0) {
            TargetW = Pw;
            TargetH = Ph;
        }
    }
    if (!SetDisplayResolution(TargetW, TargetH)) {
        const auto& Limits = ::SplatPortEngine::Renderer::Vulkan::GetCaps().Limits;
        const uint32_t MaxDim =
            ::SplatPortEngine::Renderer::Vulkan::IsDeviceReady()
                ? std::min({Limits.maxImageDimension2D, Limits.maxFramebufferWidth, Limits.maxFramebufferHeight})
                : 0u;
        Utils::TraceLog(Utils::LogLevel::Warning, "gx2_render",
                        "requested render resolution %ux%u exceeds GPU limits (max %u); falling back", TargetW, TargetH,
                        MaxDim);
        bool Selected = false;
        static constexpr std::pair<uint32_t, uint32_t> kFallbacks[] = {
            {3840u, 2160u}, {2560u, 1440u}, {1920u, 1080u}, {1280u, 720u}};
        for (const auto [Fw, Fh] : kFallbacks) {
            if ((Fw < TargetW || Fh < TargetH) && SetDisplayResolution(Fw, Fh)) {
                Selected = true;
                break;
            }
        }
        if (!Selected) SetDisplayResolution(1280u, 720u);
    }
    S.Raster.Viewport = {0, 0, 1280, 720};

    SplatModVulkanContext VkCtx{};
    VkCtx.instance = ::SplatPortEngine::Renderer::Vulkan::GetInstance();
    VkCtx.physical_device = ::SplatPortEngine::Renderer::Vulkan::GetPhysicalDevice();
    VkCtx.device = ::SplatPortEngine::Renderer::Vulkan::GetDevice();
    VkCtx.queue = ::SplatPortEngine::Renderer::Vulkan::GetQueue();
    VkCtx.queue_family = ::SplatPortEngine::Renderer::Vulkan::GetQueueFamily();
    VkCtx.api_version = VK_API_VERSION_1_3;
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
        !::SplatPortEngine::Renderer::Vulkan::InitDevice(static_cast<SDL_Window*>(GetAsyncWindow()), true)) {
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
    SetRenderSyncHooks(FlushRenderer, FinishRenderer, QueryPoll, QueryServiceWaiter);
    FrameInterp::SetQueryPollHook(QueryPollCompleted);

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

void ShutdownRenderer() {
    if (!::SplatPortEngine::Renderer::Vulkan::IsDeviceReady()) return;
    Internal::EndRendering();
    ::SplatPortEngine::Renderer::Vulkan::FinishCommands();
    ::SplatPortEngine::Renderer::Vulkan::PresentFx::Shutdown();
    ModRenderBridge::NotifyShutdown();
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
