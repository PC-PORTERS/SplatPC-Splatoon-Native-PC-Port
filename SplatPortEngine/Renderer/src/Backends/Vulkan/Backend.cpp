#include "Backends/Vulkan/Backend.hpp"
#include "Gx2/AsyncContext.hpp"
#include "HostBridge.hpp"
#include "MemoryLayout.hpp"
#include "Utils.hpp"
#include "Backends/Vulkan/Overlay.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkSwapchain.hpp"
#include "Backends/Vulkan/VkSync.hpp"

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

namespace SplatPortEngine::Renderer::Backends {

namespace Detail {

void* DebugUiWindow{nullptr};

bool GuestMemAccessible(const uint8_t* Mem, uint32_t Addr, uint64_t Size) {
    if (!Mem) return false;
    const auto& Host = GetHostCallbacks();
    if (Host.MemoryAccessible) return Host.MemoryAccessible(Mem, Addr, Size, Host.User);
    return uint64_t(Addr) + Size <= Common::MemoryLayout::ArenaEnd;
}

void GuestMemWrite(uint8_t* Mem, uint32_t Addr, const void* Bytes, uint32_t Size) {
    if (!Mem || !Size) return;
    const auto& Host = GetHostCallbacks();
    if (Host.WriteGuestMemory) {
        Host.WriteGuestMemory(Mem, Addr, Bytes, Size, Host.User);
        return;
    }
    if (uint64_t(Addr) + Size <= Common::MemoryLayout::ArenaEnd) std::memcpy(Mem + Addr, Bytes, Size);
}

} // namespace Detail

Gx2::HostMemoryStats Backend::QueryHostMemoryStats() {
    Gx2::HostMemoryStats Stats{};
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

bool Backend::SetDisplayResolution(uint32_t Width, uint32_t Height) {
    return Width > 0u && Height > 0u;
}

void Backend::InitRenderer() {
    if (!Vulkan::IsDeviceReady() && !Vulkan::InitDevice(static_cast<SDL_Window*>(Gx2::GetAsyncWindow()), true)) {
        Utils::TraceLog(Utils::LogLevel::Fatal, "gx2_render", "Vulkan initialization failed\n");
        std::exit(3);
    }
    Gx2::SetRenderSyncHooks(FlushRenderer, FinishRenderer, QueryPoll, QueryServiceWaiter);
    InitDebugUi(Gx2::GetAsyncWindow());
    Utils::TraceLog(Utils::LogLevel::Info, "gx2_render", "Minimal ImGui/splash Vulkan backend initialized (%s)\n",
                    Vulkan::GetCaps().DeviceName.c_str());
}

void Backend::ShutdownRenderer() {
    if (!Vulkan::IsDeviceReady()) return;
    Vulkan::FinishCommands();
    Gx2::Internal::DestroySplash();
    Vulkan::ShutdownDevice();
    ShutdownDebugUi();
}

void Backend::StartupWarmup(void (*Progress)(double)) {
    if (Progress) Progress(0.05);
    if (Progress) Progress(1.0);
}

void Backend::StartSplashWarmup() {
    class SplashWork final : public Gx2::AsyncWork {
    public:
        void Run() override {
            Gx2::Internal::PresentSplash(0.0);
            StartupWarmup(Gx2::Internal::PresentSplash);
            Gx2::Internal::PresentSplash(1.0);
            Gx2::Internal::DestroySplash();
        }
    };
    Gx2::PostAsyncWork(std::make_unique<SplashWork>());
}

void Backend::WaitCacheWrites(uint32_t) {}

void Backend::InitDebugUi(void* SdlWindow) {
    Detail::DebugUiWindow = SdlWindow;
}

void Backend::BeginDebugUiFrame() {}

void Backend::RenderDebugUi() {}

void Backend::ShutdownDebugUi() {
    Ui::ShutdownOverlay();
    Detail::DebugUiWindow = nullptr;
}

void Backend::Init(uint32_t, uint8_t*) {}
void Backend::Shutdown() {}
void Backend::ResetGpu(uint32_t) {}
uint32_t Backend::GetMainCoreId() {
    return 0;
}
void Backend::Flush() {
    if (Vulkan::IsDeviceReady()) Vulkan::SubmitCommands(false);
}
bool Backend::DrawDone() {
    return Vulkan::IsDeviceReady() ? Vulkan::FinishCommands() : true;
}
bool Backend::IsVideoOutReady() {
    return false;
}
void Backend::PrintGPUStatus() {}
void Backend::LogSetMisc(uint32_t, uint32_t) {}
void Backend::SetVerifyCallback(uint32_t, uint8_t*) {}
void Backend::SetVerifyLevel(uint32_t) {}
void Backend::SetDebugMode(uint32_t) {}
void Backend::SetDefaultAllocator(uint32_t, uint8_t*) {}
uint32_t Backend::GetDefaultAllocator(uint8_t*) {
    return 0;
}
void Backend::NotifyMemAlloc(uint32_t, uint32_t, uint8_t*) {}
void Backend::NotifyMemFree(uint32_t, uint32_t, uint8_t*) {}
uint32_t Backend::AllocateTilingApertureEx(uint32_t, uint8_t*) {
    return 0;
}
void Backend::FreeTilingAperture(uint32_t) {}
uint64_t Backend::GetGPUSystemClock() {
    return 0;
}
uint64_t Backend::CpuTimeToGpuTime(uint64_t CpuTime) {
    return CpuTime;
}
uint64_t Backend::GpuTimeToCpuTime(uint64_t GpuTime) {
    return GpuTime;
}
uint64_t Backend::GetLastSubmittedTimeStamp() {
    return 0;
}
uint64_t Backend::GetRetiredTimeStamp() {
    return 0;
}
void Backend::SubmitUserTimeStamp(uint64_t) {}
uint64_t Backend::SampleTopGpuCycle() {
    return 0;
}
uint64_t Backend::SampleBottomGpuCycle() {
    return 0;
}
void Backend::WaitTimeStamp(uint64_t) {}
uint32_t Backend::GetGpuTimeout() {
    return 0;
}
void Backend::SetGpuTimeout(uint32_t) {}
uint32_t Backend::GetMiscParam(uint32_t, uint8_t*) {
    return 0;
}
void Backend::SetMiscParam(uint32_t, uint32_t, uint8_t*) {}
void Backend::SetInterruptCountLimit(uint32_t) {}
void Backend::SetSemaphore(uint32_t, uint8_t*) {}
void Backend::SetGpuFence(uint32_t, uint8_t*) {}
void Backend::InsertGpuTask(uint32_t, uint8_t*) {}
void Backend::BeginGpuTask(uint32_t, uint8_t*) {}
void Backend::EndGpuTask(uint32_t, uint8_t*) {}

void Backend::CalcSurfaceSizeAndAlignment(uint32_t, uint8_t*) {}
void Backend::CalcColorBufferAuxInfo(uint32_t, uint8_t*, uint32_t* OutSize, uint32_t* OutAlignment) {
    if (OutSize) *OutSize = 0;
    if (OutAlignment) *OutAlignment = 0;
}
void Backend::CalcDepthBufferHizInfo(uint32_t, uint8_t*, uint32_t* OutSize, uint32_t* OutAlignment) {
    if (OutSize) *OutSize = 0;
    if (OutAlignment) *OutAlignment = 0;
}
void Backend::CalcDrcSize(uint32_t, uint32_t, uint32_t, uint32_t* OutSize, uint32_t* OutUnknown) {
    if (OutSize) *OutSize = 0;
    if (OutUnknown) *OutUnknown = 0;
}
void Backend::CalcTvSize(uint32_t, uint32_t, uint32_t, uint32_t* OutSize, uint32_t* OutUnknown) {
    if (OutSize) *OutSize = 0;
    if (OutUnknown) *OutUnknown = 0;
}
bool Backend::CheckSurfaceUseVsFormat(uint32_t, uint32_t, uint8_t*) {
    return false;
}
bool Backend::SurfaceIsCompressed(uint32_t, uint8_t*) {
    return false;
}
uint32_t Backend::GetSurfaceFormatBits(uint32_t) {
    return 0;
}
uint32_t Backend::GetSurfaceMipPitch(uint32_t, uint32_t, uint8_t*) {
    return 0;
}
uint32_t Backend::GetSurfaceMipSliceSize(uint32_t, uint32_t, uint32_t, uint8_t*) {
    return 0;
}
uint32_t Backend::GetSurfaceSwizzle(uint32_t, uint8_t*) {
    return 0;
}
void Backend::SetSurfaceSwizzle(uint32_t, uint32_t, uint8_t*) {}
uint32_t Backend::GetSurfaceSwizzleOffset(uint32_t, uint8_t*) {
    return 0;
}
void Backend::SetColorBuffer(uint32_t, uint8_t*, const uint8_t*, uint32_t) {}
void Backend::SetDepthBuffer(uint32_t, uint8_t*, const uint8_t*) {}
void Backend::InitColorBufferRegs(uint32_t, uint8_t*) {}
void Backend::InitDepthBufferRegs(uint32_t, uint8_t*) {}
void Backend::InitDepthBufferHizEnable(uint32_t, bool, uint8_t*) {}
void Backend::InitDepthBufferRangeBase(uint32_t, uint32_t, uint8_t*) {}
void Backend::CopySurface(const uint8_t*, uint32_t, uint32_t, const uint8_t*, uint32_t, uint32_t, uint8_t*) {}
void Backend::CopySurfaceEx(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::ConvertDepthBufferToTextureSurface(uint32_t, uint32_t, uint8_t*) {}
void Backend::ExpandAaColorBuffer(uint32_t, uint8_t*) {}
void Backend::ExpandDepthBuffer(uint32_t, uint8_t*) {}
void Backend::ResolveAaColorBuffer(uint32_t, uint8_t*) {}
void Backend::SaveContextState(uint32_t) {}
void Backend::RestoreContextState(uint32_t, uint8_t*) {}
void Backend::SetContextState(uint32_t, uint8_t*) {}
void Backend::SetupContextStateEx(uint32_t, uint8_t*) {}
uint32_t Backend::GetContextStateDisplayList(uint32_t, uint8_t*) {
    return 0;
}
void Backend::SetDefaultState() {}

void Backend::ClearColor(float, float, float, float) {}
void Backend::ClearDepthStencilEx(float, uint8_t, uint32_t) {}
void Backend::ClearBuffersEx(uint32_t, uint32_t, uint8_t*) {}
void Backend::ClearColorBuffer(uint32_t, uint8_t*, float, float, float, float, const uint8_t*) {}
void Backend::ClearDepthBuffer(uint32_t, uint8_t*, float, uint8_t, uint32_t, const uint8_t*) {}
void Backend::ClearBuffers(float, float, float, float, float, uint8_t) {}
void Backend::SetClearDepth(float) {}
void Backend::SetClearDepthStencil(float, uint8_t) {}
void Backend::SetClearStencil(uint8_t) {}

void Backend::SetViewport(float, float, float, float, float, float) {}
void Backend::SetScissor(uint32_t, uint32_t, uint32_t, uint32_t) {}
void Backend::SetDepthStencilControl(bool, bool, uint32_t) {}
void Backend::SetPolygonControl(uint32_t, bool, bool) {}
void Backend::SetBlendControl(bool, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t) {}
void Backend::SetColorWrite(bool) {}
void Backend::SetColorControl(uint32_t, uint32_t) {}
void Backend::SetTargetChannelMasks(uint32_t) {}
void Backend::SetSpecialState(uint32_t, bool) {}
void Backend::SetCullOnlyControl(uint32_t) {}
void Backend::SetDepthOnlyControl(bool) {}
void Backend::SetPolygonOffset(float, float) {}
void Backend::SetLineWidth(float) {}
void Backend::SetPointSize(float) {}
void Backend::SetPointLimits(float, float) {}
void Backend::SetStencilMask(uint8_t, uint8_t) {}
void Backend::SetRasterizerClipControl(bool, bool) {}
void Backend::SetRasterizerClipControlEx(bool, bool, uint32_t) {}
void Backend::SetRasterizerClipControlHalfZ(bool) {}
void Backend::SetPrimitiveRestartIndex(uint32_t) {}
void Backend::SetMaxTessellationLevel(float) {}
void Backend::SetMinTessellationLevel(float) {}
void Backend::SetTessellation(uint32_t) {}
void Backend::SetAaMask(uint8_t, uint8_t, uint8_t, uint8_t) {}
void Backend::SetAaMode(uint32_t) {}
void Backend::SetAaModeEx(uint32_t, uint32_t) {}
void Backend::SetAlphaToMask(bool) {}
void Backend::SetAlphaTest(bool, uint32_t, float) {}
void Backend::SetSamplerComparison(uint32_t, bool) {}
void Backend::ApplyRegisters(const Gx2::RegisterWrite*, size_t) {}
uint32_t Backend::GetRegister(uint32_t) {
    return 0;
}

void Backend::InitAaMaskReg(uint32_t, uint8_t, uint8_t, uint8_t, uint8_t, uint8_t*) {}
void Backend::GetAaMaskReg(uint32_t, uint8_t*) {}
void Backend::SetAaMaskReg(uint32_t, uint8_t*) {}
void Backend::InitAlphaTestReg(uint32_t, bool, uint32_t, float, uint8_t*) {}
void Backend::GetAlphaTestReg(uint32_t, uint8_t*) {}
void Backend::SetAlphaTestReg(uint32_t, uint8_t*) {}
void Backend::InitAlphaToMaskReg(uint32_t, bool, uint8_t*) {}
void Backend::GetAlphaToMaskReg(uint32_t, uint8_t*) {}
void Backend::SetAlphaToMaskReg(uint32_t, uint8_t*) {}
void Backend::InitBlendConstantColorReg(uint32_t, float, float, float, float, uint8_t*) {}
void Backend::GetBlendConstantColorReg(uint32_t, uint8_t*) {}
void Backend::SetBlendConstantColorReg(uint32_t, uint8_t*) {}
void Backend::SetBlendConstantColor(float, float, float, float) {}
void Backend::InitBlendControlReg(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t,
                                  uint8_t*) {}
void Backend::GetBlendControlReg(uint32_t, uint8_t*) {}
void Backend::SetBlendControlReg(uint32_t, uint8_t*) {}
void Backend::InitColorControlReg(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::GetColorControlReg(uint32_t, uint8_t*) {}
void Backend::SetColorControlReg(uint32_t, uint8_t*) {}
void Backend::InitDepthStencilControlReg(uint32_t, bool, bool, uint32_t, uint8_t*) {}
void Backend::GetDepthStencilControlReg(uint32_t, uint8_t*) {}
void Backend::SetDepthStencilControlReg(uint32_t, uint8_t*) {}
void Backend::InitLineWidthReg(uint32_t, float, uint8_t*) {}
void Backend::GetLineWidthReg(uint32_t, uint8_t*) {}
void Backend::SetLineWidthReg(uint32_t, uint8_t*) {}
void Backend::InitPointLimitsReg(uint32_t, float, float, uint8_t*) {}
void Backend::GetPointLimitsReg(uint32_t, uint8_t*) {}
void Backend::SetPointLimitsReg(uint32_t, uint8_t*) {}
void Backend::InitPointSizeReg(uint32_t, float, uint8_t*) {}
void Backend::GetPointSizeReg(uint32_t, uint8_t*) {}
void Backend::SetPointSizeReg(uint32_t, uint8_t*) {}
void Backend::InitPolygonControlReg(uint32_t, uint32_t, bool, bool, uint8_t*) {}
void Backend::GetPolygonControlReg(uint32_t, uint8_t*) {}
void Backend::SetPolygonControlReg(uint32_t, uint8_t*) {}
void Backend::InitPolygonOffsetReg(uint32_t, float, float, uint8_t*) {}
void Backend::GetPolygonOffsetReg(uint32_t, uint8_t*) {}
void Backend::SetPolygonOffsetReg(uint32_t, uint8_t*) {}
void Backend::InitScissorReg(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::GetScissorReg(uint32_t, uint8_t*) {}
void Backend::SetScissorReg(uint32_t, uint8_t*) {}
void Backend::InitStencilMaskReg(uint32_t, uint8_t, uint8_t, uint8_t*) {}
void Backend::GetStencilMaskReg(uint32_t, uint8_t*) {}
void Backend::SetStencilMaskReg(uint32_t, uint8_t*) {}
void Backend::InitTargetChannelMasksReg(uint32_t, uint32_t, uint8_t*) {}
void Backend::GetTargetChannelMasksReg(uint32_t, uint8_t*) {}
void Backend::SetTargetChannelMasksReg(uint32_t, uint8_t*) {}
void Backend::InitViewportReg(uint32_t, float, float, float, float, float, float, uint8_t*) {}
void Backend::GetViewportReg(uint32_t, uint8_t*) {}
void Backend::SetViewportReg(uint32_t, uint8_t*) {}
uint32_t Backend::GetAttribFormatBits(uint32_t) {
    return 0;
}

void Backend::InvalidateTextures(uint32_t, uint32_t) {}
void Backend::UploadTexture(uint32_t, uint32_t, uint8_t*, const uint8_t*) {}
void Backend::BindTexture(uint32_t, uint32_t, uint8_t*, const uint8_t*) {}
void Backend::Invalidate(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::SetPixelTexture(uint32_t, uint32_t, uint8_t*, const uint8_t*) {}
void Backend::SetVertexTexture(uint32_t, uint32_t, uint8_t*, const uint8_t*) {}
void Backend::SetGeometryTexture(uint32_t, uint32_t, uint8_t*, const uint8_t*) {}
void Backend::SetComputeTexture(uint32_t, uint32_t, uint8_t*, const uint8_t*) {}
void Backend::SetPixelSampler(uint32_t, uint32_t, uint8_t*) {}
void Backend::SetVertexSampler(uint32_t, uint32_t, uint8_t*) {}
void Backend::SetGeometrySampler(uint32_t, uint32_t, uint8_t*) {}
void Backend::SetComputeSampler(uint32_t, uint32_t, uint8_t*) {}
void Backend::SetPixelSamplerBorderColor(uint32_t, uint32_t, uint8_t*) {}
void Backend::SetVertexSamplerBorderColor(uint32_t, uint32_t, uint8_t*) {}
void Backend::SetGeometrySamplerBorderColor(uint32_t, uint32_t, uint8_t*) {}
void Backend::SetComputeSamplerBorderColor(uint32_t, uint32_t, uint8_t*) {}
void Backend::InitSampler(uint32_t, uint8_t*) {}
void Backend::InitSamplerBorderType(uint32_t, uint32_t, uint8_t*) {}
void Backend::InitSamplerClamping(uint32_t, uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::InitSamplerDepthCompare(uint32_t, uint32_t, uint8_t*) {}
void Backend::InitSamplerFilterAdjust(uint32_t, uint32_t, uint8_t*) {}
void Backend::InitSamplerLod(uint32_t, float, float, uint8_t*) {}
void Backend::InitSamplerLodAdjust(uint32_t, float, uint8_t*) {}
void Backend::InitSamplerRoundingMode(uint32_t, uint32_t, uint8_t*) {}
void Backend::InitSamplerXyFilter(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::InitSamplerZmFilter(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::InitTextureRegs(uint32_t, uint8_t*) {}

void Backend::SaveFetchShader(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::SetActiveFetchShader(uint32_t) {}
uint32_t Backend::GetActiveFetchShader() {
    return 0;
}
void Backend::StoreFetchAttributes(uint32_t, const std::vector<Gx2::R700FetchAttribute>&) {}
void Backend::StoreFetchAttributes(uint32_t, const std::vector<Gx2::R700FetchAttribute>&, const uint8_t*, uint32_t) {}
bool Backend::IsFetchProgramCurrent(uint32_t, const uint8_t*, uint32_t) {
    return false;
}
uint32_t Backend::GetActiveFetchAttributeCount() {
    return 0;
}
void Backend::SetFetchShader(uint32_t, uint8_t*) {}
void Backend::InitFetchShaderEx(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint8_t*) {}
uint32_t Backend::CalcFetchShaderSizeEx(uint32_t, uint32_t, uint32_t) {
    return 0;
}
void Backend::SetAttribBuffer(uint32_t, uint32_t, uint32_t, uint32_t) {}
void Backend::SetVertexShader(uint32_t, uint8_t*) {}
void Backend::SetPixelShader(uint32_t, uint8_t*) {}
void Backend::SetGeometryShader(uint32_t, uint8_t*) {}
void Backend::SetComputeShader(uint32_t, uint8_t*) {}
void Backend::SetVertexUniformReg(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::SetPixelUniformReg(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::SetUniformReg(bool, uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::SetUniformWords(bool, uint32_t, const uint32_t*, uint32_t) {}
uint32_t Backend::GetUniformWord(bool, uint32_t) {
    return 0;
}
void Backend::SetVertexUniformBlock(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::SetPixelUniformBlock(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::SetGeometryUniformBlock(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::SetComputeUniformBlock(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::SetUniformBlock(bool, uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::SetGeometryShaderInputRingBuffer(uint32_t, uint32_t, uint8_t*) {}
void Backend::SetGeometryShaderOutputRingBuffer(uint32_t, uint32_t, uint8_t*) {}
uint32_t Backend::CalcGeometryShaderInputRingBufferSize(uint32_t) {
    return 0;
}
uint32_t Backend::CalcGeometryShaderOutputRingBufferSize(uint32_t) {
    return 0;
}
void Backend::SetShaderModeEx(uint32_t) {}
void Backend::SetShaderExportBuffer(uint32_t, uint32_t, uint8_t*) {}
void Backend::SetStreamOutBuffer(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::SetStreamOutContext(uint32_t, uint8_t*) {}
void Backend::SetStreamOutEnable(bool) {}
void Backend::SaveStreamOutContext(uint32_t, uint8_t*) {}
uint32_t Backend::GetVertexShaderGprs(uint32_t, uint8_t*) {
    return 0;
}
uint32_t Backend::GetVertexShaderStackEntries(uint32_t, uint8_t*) {
    return 0;
}
uint32_t Backend::GetPixelShaderGprs(uint32_t, uint8_t*) {
    return 0;
}
uint32_t Backend::GetPixelShaderStackEntries(uint32_t, uint8_t*) {
    return 0;
}
uint32_t Backend::GetGeometryShaderGprs(uint32_t, uint8_t*) {
    return 0;
}
uint32_t Backend::GetGeometryShaderStackEntries(uint32_t, uint8_t*) {
    return 0;
}
void Backend::SetHiStencilInfo(uint32_t, uint8_t*) {}
void Backend::InitHiStencilInfoRegs(uint32_t, uint8_t*) {}

void Backend::DrawArrays(uint32_t, uint32_t, uint32_t, uint8_t*, uint32_t, uint32_t) {}
void Backend::DrawIndexed(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint8_t*, uint32_t, uint32_t) {}
void Backend::DrawEx(uint32_t, uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::DrawEx2(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::DrawIndexedEx(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::DrawIndexedEx2(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::DrawIndexedImmediateEx(uint32_t, uint32_t, uint32_t, const uint32_t*, uint32_t, uint32_t) {}
void Backend::DrawStreamOut() {}
void Backend::DispatchCompute(uint32_t, uint32_t, uint32_t) {}
void Backend::RDrawIndexed(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::RDrawIndexedImmediate(uint32_t, uint32_t, uint32_t, const uint32_t*, uint32_t) {}
void Backend::FlushPendingStreamouts(uint8_t*) {}

void Backend::SetScanFormat(bool, uint32_t) {}
void Backend::CopyColorBufferToScanBuffer(uint32_t, uint32_t, uint8_t*, const uint8_t*) {}
void Backend::CopyToScanBuffer(uint32_t CbAddr, uint32_t ScanTarget, uint8_t* Mem, const uint8_t* Descriptor) {
    CopyColorBufferToScanBuffer(CbAddr, ScanTarget, Mem, Descriptor);
}

void Backend::PresentFrame(void*, bool) {
    if (!Vulkan::IsDeviceReady()) return;
    if (Vulkan::HasSwapchainSurface()) {
        static Vulkan::Image Empty{};
        Vulkan::PresentImage(Empty, 0u, 0u);
    } else {
        Vulkan::SubmitCommands(false);
    }
}

void Backend::RequestPhoto() {}
uint32_t Backend::GetScanDrcSourceId() {
    return 0;
}
uint64_t Backend::GetCompletedSerial() {
    return Vulkan::IsDeviceReady() ? Vulkan::GetKnownCompletedSerial() : 0ull;
}
void Backend::SwapScanBuffers() {}
void Backend::WaitForFlip() {}
void Backend::WaitForFreeScanBuffer() {}
void Backend::WaitForVsync() {}
void Backend::SetTvBuffer(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::SetDrcBuffer(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::SetTvEnable(bool) {}
void Backend::SetDrcEnable(bool) {}
void Backend::SetTvScale(uint32_t, uint32_t) {}
void Backend::SetDrcScale(uint32_t, uint32_t) {}
void Backend::SetTvGamma(float) {}
void Backend::SetDrcGamma(float) {}
float Backend::GetTvGamma() {
    return 2.2f;
}
float Backend::GetDrcGamma() {
    return 2.2f;
}
void Backend::GetTvGammaEx(uint32_t, uint8_t*) {}
void Backend::GetDrcGammaEx(uint32_t, uint8_t*) {}
uint32_t Backend::GetSystemTvAspectRatio() {
    return 0;
}
uint32_t Backend::GetSystemTvScanMode() {
    return 4;
}
uint32_t Backend::GetSystemDrcMode() {
    return 0;
}
uint32_t Backend::GetSystemDrcScanMode() {
    return 0;
}
uint32_t Backend::GetSystemTvStereoDisplayCapability() {
    return 0;
}
void Backend::SetTvStereoMode(uint32_t) {}
void Backend::SetVideoEncodingHint(uint32_t) {}
void Backend::SetSwapInterval(uint32_t) {}
uint32_t Backend::GetSwapInterval() {
    return 1;
}
uint32_t Backend::GetSwapStatus() {
    return 0;
}
void Backend::SetDrcConnectCallback(uint32_t, uint32_t, uint8_t*) {}
void Backend::MarkScanBufferCopied(uint32_t) {}
void Backend::ProtectLastFrame(bool) {}
void Backend::GetLastFrame(uint32_t, uint8_t*) {}
void Backend::GetLastFrameGamma(float* OutGamma) {
    if (OutGamma) *OutGamma = 2.2f;
}
uint32_t Backend::GetCurrentScanBuffer(uint32_t) {
    return 0;
}
void Backend::GetDrcVerticalInfo(uint32_t, uint8_t*) {}

bool Backend::BeginDisplayListEx(uint32_t, uint32_t, uint8_t*) {
    return false;
}
bool Backend::EndDisplayList(uint32_t, uint32_t, uint8_t*) {
    return false;
}
void Backend::CallDisplayList(uint32_t, uint32_t, uint8_t*) {}
void Backend::DirectCallDisplayList(uint32_t, uint32_t, uint8_t*) {}
void Backend::CopyDisplayList(uint32_t, uint32_t, uint8_t*) {}
void Backend::PatchDisplayList(uint32_t, uint32_t, uint8_t*) {}
uint32_t Backend::GetCurrentDisplayList(uint8_t*) {
    return 0;
}
uint32_t Backend::GetDisplayListWriteStatus() {
    return 0;
}
bool Backend::RBeginDisplayListEx(uint32_t, uint32_t, uint8_t*) {
    return false;
}
bool Backend::REndDisplayList(uint32_t, uint32_t, uint8_t*) {
    return false;
}
void Backend::RCallDisplayList(uint32_t, uint32_t, uint8_t*) {}
void Backend::RDirectCallDisplayList(uint32_t, uint32_t, uint8_t*) {}

void Backend::QueryBegin(uint32_t Type, uint32_t Address, uint8_t* Mem) {
    if ((Type != 0u && Type != 2u) || !Address || !Detail::GuestMemAccessible(Mem, Address, 64u)) return;
    const std::array<uint8_t, 64> Zero{};
    Detail::GuestMemWrite(Mem, Address, Zero.data(), 64u);
    if (const auto& Host = GetHostCallbacks(); Host.QueryRenderBegin) Host.QueryRenderBegin(Address, Host.User);
}

void Backend::QueryEnd(uint32_t Type, uint32_t Address, uint8_t* Mem) {
    if ((Type != 0u && Type != 2u) || !Address || !Detail::GuestMemAccessible(Mem, Address, 64u)) return;
    std::array<uint8_t, 64> Counters{};
    const uint64_t DoneBit = 1ull << 63;
    for (unsigned Rb = 0; Rb < 4u; ++Rb) {
        for (unsigned Byte = 0; Byte < 8u; ++Byte) {
            Counters[Rb * 16u + Byte] = uint8_t(DoneBit >> (Byte * 8u));
            Counters[Rb * 16u + 8u + Byte] = uint8_t(DoneBit >> (Byte * 8u));
        }
    }
    Detail::GuestMemWrite(Mem, Address, Counters.data(), uint32_t(Counters.size()));
    const auto& Host = GetHostCallbacks();
    if (Host.QueryRenderEnd) Host.QueryRenderEnd(Address, 0ull, Host.User);
    if (Host.QueryRenderPublished) Host.QueryRenderPublished(Address, 0ull, Host.User);
}

bool Backend::QueryGetOcclusionResult(uint32_t, uint32_t Output, uint8_t* Mem) {
    if (Output && Detail::GuestMemAccessible(Mem, Output, 8u)) {
        const std::array<uint8_t, 8> Zero{};
        Detail::GuestMemWrite(Mem, Output, Zero.data(), 8u);
    }
    return true;
}

bool Backend::QueryResult(uint32_t Address, uint32_t Output, uint8_t* Mem) {
    return QueryGetOcclusionResult(Address, Output, Mem);
}

void Backend::QueryPoll() {}
void Backend::QueryPollCompleted() {}
void Backend::QueryServiceWaiter() {}

void Backend::QueryBeginConditionalRender(uint32_t, uint32_t, bool, bool, uint8_t*) {}
void Backend::QueryEndConditionalRender() {}

void Backend::ConditionalBegin(uint32_t Type, uint32_t Address, bool NoWait, bool PixelsPass, uint8_t* Mem) {
    QueryBeginConditionalRender(Type, Address, NoWait, PixelsPass, Mem);
}

void Backend::ConditionalEnd() {
    QueryEndConditionalRender();
}

bool Backend::QueryGetStreamOutStatsResult(uint32_t, uint32_t Output, uint8_t* Mem) {
    if (Output && Detail::GuestMemAccessible(Mem, Output, 16u)) {
        const std::array<uint8_t, 16> Zero{};
        Detail::GuestMemWrite(Mem, Output, Zero.data(), 16u);
    }
    return true;
}

void Backend::PerfInit(uint32_t, uint8_t*) {}
void Backend::PerfFree() {}
void Backend::PerfFrameStart() {}
void Backend::PerfFrameEnd() {}
void Backend::PerfPassStart(uint32_t) {}
void Backend::PerfPassEnd(uint32_t) {}
void Backend::PerfTagStart(uint32_t) {}
void Backend::PerfTagEnd(uint32_t) {}
void Backend::PerfTagEnable(uint32_t) {}
void Backend::PerfTagEnableAll() {}
void Backend::PerfTagDisableAll() {}
bool Backend::PerfTagIsEnabled(uint32_t) {
    return false;
}
void Backend::PerfPrintFrameResults() {}
void Backend::PerfPrintTagResults() {}
void Backend::PerfMetricsClear() {}
uint32_t Backend::PerfGetCollectionMethod() {
    return 0;
}
void Backend::PerfSetCollectionMethod(uint32_t) {}
uint32_t Backend::PerfGetNumPasses() {
    return 0;
}
bool Backend::PerfGetPassCoherEnable() {
    return false;
}
void Backend::PerfSetPassCoherEnable(bool) {}
bool Backend::PerfGetResultByFrame(uint32_t, uint8_t*) {
    return false;
}
bool Backend::PerfGetResultByTagId(uint32_t, uint32_t, uint8_t*) {
    return false;
}
bool Backend::PerfGetResultByTagSequence(uint32_t, uint32_t, uint8_t*) {
    return false;
}
void Backend::PerfMetricEnable(uint32_t) {}
bool Backend::PerfMetricGetEnabled(uint32_t) {
    return false;
}
bool Backend::PerfMetricIsEnabled(uint32_t) {
    return false;
}
void Backend::InitPerfMetric(uint32_t, uint8_t*) {}
float Backend::GetPerfMetricF32(uint32_t) {
    return 0.0f;
}
uint64_t Backend::GetPerfMetricU64(uint32_t) {
    return 0;
}
uint32_t Backend::GetPerfMetricType(uint32_t) {
    return 0;
}
void Backend::SampleCounters(uint32_t, uint8_t*) {}
void Backend::SampleCountersEx(uint32_t, uint8_t*) {}
void Backend::StartCounters() {}
void Backend::StopCounters() {}
void Backend::ResetCounters() {}
void Backend::ResetCounterInfo(uint32_t, uint8_t*) {}
void Backend::InitCounterInfo(uint32_t, uint8_t*) {}
void Backend::SetCounterInfo(uint32_t, uint8_t*) {}
bool Backend::GetCounterResult(uint32_t, uint8_t*) {
    return false;
}
bool Backend::GetCounterResultEx(uint32_t, uint8_t*) {
    return false;
}
uint32_t Backend::GetCounterResultSize(uint32_t) {
    return 0;
}
uint32_t Backend::GetCounterSetting(uint32_t) {
    return 0;
}

void Backend::DebugCaptureStart(uint32_t, uint8_t*) {}
void Backend::DebugCaptureEnd() {}
void Backend::DebugCaptureFrame(uint32_t, uint8_t*) {}
void Backend::DebugCaptureFrames(uint32_t, uint32_t, uint8_t*) {}
void Backend::DebugTagUserString(const char*) {}
void Backend::TempDumpGpuResourceContext(uint32_t, uint8_t*) {}
void Backend::TempDumpResources() {}
uint32_t Backend::TempGetGpuVersion() {
    return 0;
}
uint32_t Backend::TempGetNonUserMemoryResourceCount() {
    return 0;
}
uint32_t Backend::TempGetResourceCount() {
    return 0;
}
uint32_t Backend::UdaGetLastAlert() {
    return 0;
}
void Backend::UdaResetAlertFireCount() {}
void Backend::UdaSetAlertEnable(bool) {}
void Backend::UdaSetAlertLevel(uint32_t) {}

bool Backend::RBufferExists(uint32_t, uint8_t*) {
    return false;
}
bool Backend::RSurfaceExists(uint32_t, uint8_t*) {
    return false;
}
uint32_t Backend::RCreateBuffer(uint32_t, uint32_t, uint8_t*) {
    return 0;
}
uint32_t Backend::RCreateBufferUserMemory(uint32_t, uint32_t, uint8_t*) {
    return 0;
}
uint32_t Backend::RCreateSurface(uint32_t, uint8_t*) {
    return 0;
}
uint32_t Backend::RCreateSurfaceUserMemory(uint32_t, uint8_t*) {
    return 0;
}
void Backend::RDestroyBufferEx(uint32_t, uint8_t*) {}
void Backend::RDestroySurfaceEx(uint32_t, uint8_t*) {}
uint32_t Backend::RGetBufferAlignment(uint32_t, uint8_t*) {
    return 0;
}
uint32_t Backend::RGetBufferAllocationSize(uint32_t, uint8_t*) {
    return 0;
}
uint32_t Backend::RGetBufferGuardBandSize(uint32_t, uint8_t*) {
    return 0;
}
void Backend::RGetBufferName(uint32_t, uint32_t, uint8_t*) {}
void Backend::RSetBufferName(uint32_t, uint32_t, uint8_t*) {}
void Backend::RGetSurfaceName(uint32_t, uint32_t, uint8_t*) {}
void Backend::RSetSurfaceName(uint32_t, uint32_t, uint8_t*) {}
void Backend::RGetDebugOptions(uint32_t, uint8_t*) {}
void Backend::RSetDebugOptions(uint32_t, uint8_t*) {}
void Backend::RSetAllocator(uint32_t, uint8_t*) {}
void Backend::RSetAttributeBuffer(uint32_t, uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::RInitFetchShader(uint32_t, uint8_t*) {}
void Backend::RInvalidateBuffer(uint32_t, uint8_t*) {}
void Backend::RInvalidateMemory(uint32_t, uint32_t, uint8_t*) {}
void Backend::RInvalidateSurface(uint32_t, uint8_t*) {}
bool Backend::RIsUserMemory(uint32_t, uint8_t*) {
    return false;
}
void Backend::RLockBufferEx(uint32_t, uint8_t*) {}
void Backend::RLockBufferRegionEx(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::RLockSurfaceEx(uint32_t, uint8_t*) {}
void Backend::RUnlockBufferEx(uint32_t, uint8_t*) {}
void Backend::RUnlockSurfaceEx(uint32_t, uint8_t*) {}
void Backend::RSetGeometryShaderInputRingBuffer(uint32_t, uint32_t, uint8_t*) {}
void Backend::RSetGeometryShaderOutputRingBuffer(uint32_t, uint32_t, uint8_t*) {}
void Backend::RSetGeometryUniformBlock(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::RSetPixelUniformBlock(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::RSetVertexUniformBlock(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::RSetStreamOutBuffer(uint32_t, uint32_t, uint32_t, uint8_t*) {}

void Backend::FlushRenderer() {
    Flush();
}

bool Backend::FinishRenderer() {
    return DrawDone();
}

} // namespace SplatPortEngine::Renderer::Backends
