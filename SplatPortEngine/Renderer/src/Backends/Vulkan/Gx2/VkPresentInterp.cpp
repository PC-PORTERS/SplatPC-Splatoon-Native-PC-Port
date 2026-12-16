#include "Gx2/RenderApi.hpp"
#include "Gx2/FrameInterp.hpp"
#include "HostBridge.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Utils.hpp"
#include "Backends/Vulkan/VkHazardTracker.hpp"
#include "Backends/Vulkan/VkInternal.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Backends/Vulkan/VkSwapchain.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2::PresentDetail {

::SplatPortEngine::Renderer::Vulkan::Image InterpHeld{};
uint32_t HeldW{0};
uint32_t HeldH{0};
::SplatPortEngine::Renderer::Vulkan::Image InterpMid{};
uint32_t MidW{0};
uint32_t MidH{0};
::SplatPortEngine::Renderer::Vulkan::Image PresentRaw{};

void CopyScanImage(::SplatPortEngine::Renderer::Vulkan::Image& Source,
                   ::SplatPortEngine::Renderer::Vulkan::Image& Target) {
    const VkFormat Fmt =
        (Source.Desc.Format == VK_FORMAT_R8G8B8A8_SRGB) ? VK_FORMAT_R8G8B8A8_UNORM : Source.Desc.Format;
    if (!Target.Handle || Target.Desc.Width != Source.Desc.Width || Target.Desc.Height != Source.Desc.Height ||
        Target.Desc.Format != Fmt) {
        ::SplatPortEngine::Renderer::Vulkan::DestroyImage(Target);
        ::SplatPortEngine::Renderer::Vulkan::ImageDesc Desc{};
        Desc.Width = Source.Desc.Width;
        Desc.Height = Source.Desc.Height;
        Desc.Format = Fmt;
        Desc.Usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        if (!::SplatPortEngine::Renderer::Vulkan::CreateImage(Target, Desc)) return;
    }
    ::SplatPortEngine::Renderer::Vulkan::SyncImageForRead(Source, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                                          VK_ACCESS_2_TRANSFER_READ_BIT);
    ::SplatPortEngine::Renderer::Vulkan::SyncImageForWrite(Target, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                                                           VK_ACCESS_2_TRANSFER_WRITE_BIT, true);
    VkImageCopy Copy{};
    Copy.srcSubresource = Copy.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    Copy.extent = {Source.Desc.Width, Source.Desc.Height, 1};
    vkCmdCopyImage(::SplatPortEngine::Renderer::Vulkan::GetCommandBuffer(), Source.Handle, VK_IMAGE_LAYOUT_GENERAL,
                   Target.Handle, VK_IMAGE_LAYOUT_GENERAL, 1, &Copy);
    ::SplatPortEngine::Renderer::Vulkan::NoteImageTransferWrite(Target);
}

void SavePhotoPpm(const std::vector<uint8_t>& Rgba, uint32_t W, uint32_t H) {
    if (Rgba.size() < size_t(W) * H * 4u) return;
    std::filesystem::path Dir = "Screenshots";
    const auto& Host = GetHostCallbacks();
    if (Host.ResolveRuntimeDir) {
        if (const char* Base = Host.ResolveRuntimeDir("screenshots", Host.User); Base && *Base) Dir = Base;
    }
    std::error_code Ec;
    std::filesystem::create_directories(Dir, Ec);
    const std::time_t Now = std::time(nullptr);
    std::tm Tm{};
#if defined(_WIN32)
    localtime_s(&Tm, &Now);
#else
    localtime_r(&Now, &Tm);
#endif
    char Name[64]{};
    std::snprintf(Name, sizeof(Name), "Splatoon_%04d-%02d-%02d_%02d-%02d-%02d.ppm", Tm.tm_year + 1900, Tm.tm_mon + 1,
                  Tm.tm_mday, Tm.tm_hour, Tm.tm_min, Tm.tm_sec);
    const std::filesystem::path OutPath = Dir / Name;
    if (std::ofstream File(OutPath, std::ios::binary); File) {
        char Header[64]{};
        const int HeaderLen = std::snprintf(Header, sizeof(Header), "P6\n%u %u\n255\n", W, H);
        if (HeaderLen > 0) File.write(Header, HeaderLen);
        std::vector<uint8_t> Rgb(size_t(W) * H * 3u);
        for (size_t I = 0, J = 0; I < size_t(W) * H * 4u; I += 4u, J += 3u) std::memcpy(&Rgb[J], &Rgba[I], 3u);
        File.write(reinterpret_cast<const char*>(Rgb.data()), std::streamsize(Rgb.size()));
        Utils::TraceLog(Utils::LogLevel::Info, "photo", "Saved screenshot %s (%ux%u)\n", OutPath.string().c_str(), W,
                        H);
    }
}

static void InterpHoldScan(unsigned ScanIndex) {
    Internal::EndRendering();
    auto& S = Internal::State();
    ::SplatPortEngine::Renderer::Vulkan::Image* Img = S.ScanImage[ScanIndex & 1u];
    HeldW = HeldH = 0;
    if (!Img || !Img->Handle) return;
    CopyScanImage(*Img, InterpHeld);
    HeldW = S.ScanW[ScanIndex & 1u];
    HeldH = S.ScanH[ScanIndex & 1u];
}

static void InterpPresentScan(unsigned ScanIndex) {
    Internal::EndRendering();
    auto& S = Internal::State();
    ::SplatPortEngine::Renderer::Vulkan::Image* Img = S.ScanImage[ScanIndex & 1u];
    const uint32_t W = S.ScanW[ScanIndex & 1u], H = S.ScanH[ScanIndex & 1u];
    if (!Img || !Img->Handle || !W || !H) return;
    ::SplatPortEngine::Renderer::Vulkan::Image* Src = Img;
    if (Img->Desc.Format == VK_FORMAT_R8G8B8A8_SRGB &&
        !::SplatPortEngine::Renderer::Vulkan::Detail::CanPresentDraw(*Img)) {
        CopyScanImage(*Img, PresentRaw);
        Src = &PresentRaw;
    }
    ::SplatPortEngine::Renderer::Vulkan::PresentImage(*Src, W, H);
}

static void InterpPresentHeld() {
    Internal::EndRendering();
    if (InterpHeld.Handle && HeldW && HeldH)
        ::SplatPortEngine::Renderer::Vulkan::PresentImage(InterpHeld, HeldW, HeldH);
}

static void InterpKeepMid(unsigned ScanIndex) {
    Internal::EndRendering();
    auto& S = Internal::State();
    ::SplatPortEngine::Renderer::Vulkan::Image* Img = S.ScanImage[ScanIndex & 1u];
    MidW = MidH = 0;
    if (!Img || !Img->Handle) return;
    CopyScanImage(*Img, InterpMid);
    MidW = S.ScanW[ScanIndex & 1u];
    MidH = S.ScanH[ScanIndex & 1u];
}

static void InterpPresentMid() {
    Internal::EndRendering();
    if (InterpMid.Handle && MidW && MidH) ::SplatPortEngine::Renderer::Vulkan::PresentImage(InterpMid, MidW, MidH);
}

void RegisterInterpHooks() {
    Renderer::Gx2::FrameInterp::SetScanHoldHooks(InterpHoldScan, InterpPresentScan, InterpPresentHeld, InterpKeepMid,
                                                 InterpPresentMid);
}

void DestroyInterpImages() {
    ::SplatPortEngine::Renderer::Vulkan::DestroyImage(PresentRaw);
    ::SplatPortEngine::Renderer::Vulkan::DestroyImage(InterpHeld);
    ::SplatPortEngine::Renderer::Vulkan::DestroyImage(InterpMid);
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::PresentDetail
