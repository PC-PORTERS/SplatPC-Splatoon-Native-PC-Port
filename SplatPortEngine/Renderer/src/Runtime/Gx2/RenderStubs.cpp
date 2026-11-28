#include "Gx2/AsyncContext.hpp"
#include "Gx2/RenderApi.hpp"
#include "HostBridge.hpp"
#include "MemoryLayout.hpp"
#include "Utils.hpp"
#include "Vulkan/VkDevice.hpp"
#include "Vulkan/VkImages.hpp"
#include "Vulkan/VkSwapchain.hpp"
#include "Vulkan/VkSync.hpp"

#include <SDL3/SDL.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#if defined(__linux__)
#include <sys/sysinfo.h>
#include <unistd.h>
#endif

namespace SplatPortEngine::Renderer::Gx2::Internal {

void PresentSplash(double Progress);
void DestroySplash();

} // namespace SplatPortEngine::Renderer::Gx2::Internal

namespace SplatPortEngine::Renderer::Gx2 {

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
    return Width > 0u && Height > 0u;
}

void InitRenderer() {
    if (!Vulkan::IsDeviceReady() && !Vulkan::InitDevice(static_cast<SDL_Window*>(GetAsyncWindow()), true)) {
        Utils::TraceLog(Utils::LogLevel::Fatal, "gx2_render", "Vulkan initialization failed\n");
        std::exit(3);
    }
    SetRenderSyncHooks(FlushRenderer, FinishRenderer, QueryPoll, QueryServiceWaiter);
    Utils::TraceLog(Utils::LogLevel::Info, "gx2_render", "Minimal ImGui/splash Vulkan backend initialized (%s)\n",
                    Vulkan::GetCaps().DeviceName.c_str());
}

void ShutdownRenderer() {
    if (!Vulkan::IsDeviceReady()) return;
    Vulkan::FinishCommands();
    Internal::DestroySplash();
    Vulkan::ShutdownDevice();
}

void StartupWarmup(void (*Progress)(double)) {
    if (Progress) Progress(0.05);
    if (Progress) Progress(1.0);
}

void StartSplashWarmup() {
    class SplashWork final : public AsyncWork {
    public:
        void Run() override {
            Internal::PresentSplash(0.0);
            StartupWarmup(Internal::PresentSplash);
            Internal::PresentSplash(1.0);
            Internal::DestroySplash();
        }
    };
    PostAsyncWork(std::make_unique<SplashWork>());
}

void WaitCacheWrites(uint32_t) {}

void SetColorBuffer(uint32_t, uint8_t*, const uint8_t*, uint32_t) {}
void SetDepthBuffer(uint32_t, uint8_t*, const uint8_t*) {}
void SetTargetChannelMasks(uint32_t) {}
void SetSpecialState(uint32_t, bool) {}

void ClearColor(float, float, float, float) {}
void ClearDepthStencil(float, uint8_t, uint32_t) {}
void ClearBuffers(float, float, float, float, float, uint8_t) {}
void ClearColorBuffer(uint32_t, uint8_t*, float, float, float, float, const uint8_t*) {}
void ClearDepthBuffer(uint32_t, uint8_t*, float, uint8_t, uint32_t, const uint8_t*) {}

void SetViewport(float, float, float, float, float, float) {}
void SetScissor(uint32_t, uint32_t, uint32_t, uint32_t) {}
void SetDepthStencilControl(bool, bool, uint32_t) {}
void SetPolygonControl(uint32_t, bool, bool) {}
void SetBlendControl(bool, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t) {}
void SetColorWrite(bool) {}
void SetSamplerComparison(uint32_t, bool) {}
void ApplyRegisters(const RegisterWrite*, size_t) {}
uint32_t GetRegister(uint32_t) {
    return 0;
}

void InvalidateTextures(uint32_t, uint32_t) {}
void UploadTexture(uint32_t, uint32_t, uint8_t*, const uint8_t*) {}
void BindTexture(uint32_t, uint32_t, uint8_t*, const uint8_t*) {}

void SaveContextState(uint32_t) {}
void RestoreContextState(uint32_t, uint8_t*) {}
void CopySurface(const uint8_t*, uint32_t, uint32_t, const uint8_t*, uint32_t, uint32_t, uint8_t*) {}

void SetScanFormat(bool, uint32_t) {}
void CopyToScanBuffer(uint32_t, uint32_t, uint8_t*, const uint8_t*) {}

void PresentFrame(void*, bool) {
    if (!Vulkan::IsDeviceReady()) return;
    if (Vulkan::HasSwapchainSurface()) {
        static Vulkan::Image Empty{};
        Vulkan::PresentImage(Empty, 0u, 0u);
    } else {
        Vulkan::SubmitCommands(false);
    }
}

void RequestPhoto() {}
uint32_t GetScanDrcSourceId() {
    return 0;
}
uint64_t GetCompletedSerial() {
    return Vulkan::IsDeviceReady() ? Vulkan::GetKnownCompletedSerial() : 0ull;
}

void SaveFetchShader(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void SetActiveFetchShader(uint32_t) {}
uint32_t GetActiveFetchShader() {
    return 0;
}
void StoreFetchAttributes(uint32_t, const std::vector<R700FetchAttribute>&) {}
void StoreFetchAttributes(uint32_t, const std::vector<R700FetchAttribute>&, const uint8_t*, uint32_t) {}
bool IsFetchProgramCurrent(uint32_t, const uint8_t*, uint32_t) {
    return false;
}
uint32_t GetActiveFetchAttributeCount() {
    return 0;
}
void SetAttribBuffer(uint32_t, uint32_t, uint32_t, uint32_t) {}
void SetVertexShader(uint32_t, uint8_t*) {}
void SetPixelShader(uint32_t, uint8_t*) {}
void SetUniformReg(bool, uint32_t, uint32_t, uint32_t, uint8_t*) {}
void SetUniformWords(bool, uint32_t, const uint32_t*, uint32_t) {}
uint32_t GetUniformWord(bool, uint32_t) {
    return 0;
}
void SetUniformBlock(bool, uint32_t, uint32_t, uint32_t, uint8_t*) {}

void DrawArrays(uint32_t, uint32_t, uint32_t, uint8_t*, uint32_t, uint32_t) {}
void DrawIndexed(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint8_t*, uint32_t, uint32_t) {}

static bool GuestMemAccessible(const uint8_t* Mem, uint32_t Addr, uint64_t Size) {
    if (!Mem) return false;
    const auto& Host = GetHostCallbacks();
    if (Host.MemoryAccessible) return Host.MemoryAccessible(Mem, Addr, Size, Host.User);
    return uint64_t(Addr) + Size <= Common::MemoryLayout::ArenaEnd;
}

static void GuestMemWrite(uint8_t* Mem, uint32_t Addr, const void* Bytes, uint32_t Size) {
    if (!Mem || !Size) return;
    const auto& Host = GetHostCallbacks();
    if (Host.WriteGuestMemory) {
        Host.WriteGuestMemory(Mem, Addr, Bytes, Size, Host.User);
        return;
    }
    if (uint64_t(Addr) + Size <= Common::MemoryLayout::ArenaEnd) std::memcpy(Mem + Addr, Bytes, Size);
}

void QueryBegin(uint32_t Type, uint32_t Address, uint8_t* Mem) {
    if ((Type != 0u && Type != 2u) || !Address || !GuestMemAccessible(Mem, Address, 64u)) return;
    const std::array<uint8_t, 64> Zero{};
    GuestMemWrite(Mem, Address, Zero.data(), 64u);
    if (const auto& Host = GetHostCallbacks(); Host.QueryRenderBegin) Host.QueryRenderBegin(Address, Host.User);
}

void QueryEnd(uint32_t Type, uint32_t Address, uint8_t* Mem) {
    if ((Type != 0u && Type != 2u) || !Address || !GuestMemAccessible(Mem, Address, 64u)) return;
    std::array<uint8_t, 64> Counters{};
    const uint64_t DoneBit = 1ull << 63;
    for (unsigned Rb = 0; Rb < 4u; ++Rb) {
        for (unsigned Byte = 0; Byte < 8u; ++Byte) {
            Counters[Rb * 16u + Byte] = uint8_t(DoneBit >> (Byte * 8u));
            Counters[Rb * 16u + 8u + Byte] = uint8_t(DoneBit >> (Byte * 8u));
        }
    }
    GuestMemWrite(Mem, Address, Counters.data(), uint32_t(Counters.size()));
    const auto& Host = GetHostCallbacks();
    if (Host.QueryRenderEnd) Host.QueryRenderEnd(Address, 0ull, Host.User);
    if (Host.QueryRenderPublished) Host.QueryRenderPublished(Address, 0ull, Host.User);
}

bool QueryResult(uint32_t, uint32_t Output, uint8_t* Mem) {
    if (Output && GuestMemAccessible(Mem, Output, 8u)) {
        const std::array<uint8_t, 8> Zero{};
        GuestMemWrite(Mem, Output, Zero.data(), 8u);
    }
    return true;
}

void QueryPoll() {}
void QueryPollCompleted() {}
void QueryServiceWaiter() {}
void ConditionalBegin(uint32_t, uint32_t, bool, bool, uint8_t*) {}
void ConditionalEnd() {}

void FlushRenderer() {
    if (Vulkan::IsDeviceReady()) Vulkan::SubmitCommands(false);
}

bool FinishRenderer() {
    return Vulkan::IsDeviceReady() ? Vulkan::FinishCommands() : true;
}

void FlushPendingStreamouts(uint8_t*) {}

} // namespace SplatPortEngine::Renderer::Gx2
