#include "HostBridge.hpp"
#include "Runtime/Gx2/RenderInternal.hpp"
#include "Vulkan/VkDevice.hpp"
#include "Vulkan/VkImages.hpp"
#include "Vulkan/VkMemory.hpp"
#include "Vulkan/VkSwapchain.hpp"
#include "Vulkan/VkSync.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace SplatPortEngine::Renderer::Gx2::Internal {

namespace SplashDetail {
constexpr uint32_t SplashWidth = 1280u;
constexpr uint32_t SplashHeight = 720u;
constexpr uint32_t SplashBarArea = 80u;

struct SplashState {
    bool Ready{false};
    std::vector<uint8_t> Base;
    Vulkan::Image Img{};
};

SplashState State;

static bool ReadFileBytes(const std::filesystem::path& Path, std::vector<uint8_t>& Out) {
    std::ifstream In(Path, std::ios::binary | std::ios::ate);
    if (!In.is_open()) return false;
    const auto Size = In.tellg();
    if (Size < 18) return false;
    Out.resize(static_cast<size_t>(Size));
    In.seekg(0);
    return static_cast<bool>(In.read(reinterpret_cast<char*>(Out.data()), Size));
}

static bool DecodeTgaRgba(const std::filesystem::path& Path, std::vector<uint8_t>& OutRgba, uint32_t& OutW,
                          uint32_t& OutH) {
    std::vector<uint8_t> Raw;
    if (!ReadFileBytes(Path, Raw) || Raw.size() < 18u) return false;
    const uint8_t IdLen = Raw[0];
    const uint8_t ColorMap = Raw[1];
    const uint8_t ImageType = Raw[2];
    const uint16_t Width = static_cast<uint16_t>(Raw[12]) | (static_cast<uint16_t>(Raw[13]) << 8);
    const uint16_t Height = static_cast<uint16_t>(Raw[14]) | (static_cast<uint16_t>(Raw[15]) << 8);
    const uint8_t Bpp = Raw[16];
    const uint8_t Desc = Raw[17];
    if (ColorMap != 0 || (ImageType != 2u && ImageType != 10u) || (Bpp != 24u && Bpp != 32u)) return false;
    if (Width == 0u || Height == 0u || Width > 8192u || Height > 8192u) return false;

    size_t Pos = 18u + IdLen;
    if (Pos > Raw.size()) return false;
    const size_t BytesPerPx = Bpp / 8u;
    const size_t TotalPx = static_cast<size_t>(Width) * Height;
    OutRgba.assign(TotalPx * 4u, 255u);

    const bool TopOrigin = (Desc & 0x20u) != 0;
    auto WritePixel = [&](size_t Index, const uint8_t* Src) {
        const size_t X = Index % Width;
        const size_t Row = Index / Width;
        const size_t Y = TopOrigin ? Row : (Height - 1u - Row);
        uint8_t* Dst = &OutRgba[(Y * Width + X) * 4u];
        Dst[0] = Src[2];
        Dst[1] = Src[1];
        Dst[2] = Src[0];
        Dst[3] = (BytesPerPx == 4u) ? Src[3] : 255u;
    };

    if (ImageType == 2u) {
        if (Pos + TotalPx * BytesPerPx > Raw.size()) return false;
        for (size_t I = 0u; I < TotalPx; ++I) WritePixel(I, Raw.data() + Pos + I * BytesPerPx);
    } else {
        for (size_t Px = 0u; Px < TotalPx && Pos < Raw.size();) {
            const uint8_t Header = Raw[Pos++];
            const size_t Run = static_cast<size_t>(Header & 0x7Fu) + 1u;
            if (Header & 0x80u) {
                if (Pos + BytesPerPx > Raw.size()) return false;
                for (size_t K = 0u; K < Run && Px < TotalPx; ++K, ++Px) WritePixel(Px, Raw.data() + Pos);
                Pos += BytesPerPx;
            } else {
                if (Pos + Run * BytesPerPx > Raw.size()) return false;
                for (size_t K = 0u; K < Run && Px < TotalPx; ++K, ++Px) {
                    WritePixel(Px, Raw.data() + Pos);
                    Pos += BytesPerPx;
                }
            }
        }
    }
    OutW = Width;
    OutH = Height;
    return true;
}

static bool LoadSplashSource(std::vector<uint8_t>& Rgba, uint32_t& W, uint32_t& H) {
    for (const char* Name : {"SPLATPORT_LOADING_IMAGE", "RBREW_LOADING_IMAGE"}) {
        if (const char* Env = std::getenv(Name); Env && *Env && DecodeTgaRgba(Env, Rgba, W, H)) return true;
    }
    if (const auto& Host = GetHostCallbacks(); Host.ResolveRuntimeDir) {
        if (const char* Meta = Host.ResolveRuntimeDir("meta", Host.User); Meta && *Meta) {
            if (DecodeTgaRgba(std::filesystem::path(Meta) / "bootTvTex.tga", Rgba, W, H)) return true;
        }
        if (const char* Root = Host.ResolveRuntimeDir(".", Host.User); Root && *Root) {
            if (DecodeTgaRgba(std::filesystem::path(Root) / "loading.tga", Rgba, W, H)) return true;
        }
    }
    return false;
}

static void BuildSplashBase() {
    auto& Base = State.Base;
    Base.assign(size_t(SplashWidth) * SplashHeight * 4u, 0u);
    for (size_t I = 3u; I < Base.size(); I += 4u) Base[I] = 255u;

    std::vector<uint8_t> Source;
    uint32_t Sw = 0u, Sh = 0u;
    if (!LoadSplashSource(Source, Sw, Sh) || Sw == 0u || Sh == 0u) return;

    const uint32_t Area = SplashHeight - SplashBarArea;
    const double Scale = std::min(double(SplashWidth) / Sw, double(Area) / Sh);
    const uint32_t Dw = std::max(1u, static_cast<uint32_t>(Sw * Scale));
    const uint32_t Dh = std::max(1u, static_cast<uint32_t>(Sh * Scale));
    const uint32_t X0 = (SplashWidth - Dw) / 2u;
    const uint32_t Y0 = (Area - Dh) / 2u + SplashBarArea / 4u;

    for (uint32_t Y = 0u; Y < Dh; ++Y) {
        const double Fy = std::clamp((Y + 0.5) / Scale - 0.5, 0.0, double(Sh - 1u));
        const uint32_t Y1 = static_cast<uint32_t>(Fy), Y2 = std::min(Y1 + 1u, Sh - 1u);
        const double Ty = Fy - Y1;
        for (uint32_t X = 0u; X < Dw; ++X) {
            const double Fx = std::clamp((X + 0.5) / Scale - 0.5, 0.0, double(Sw - 1u));
            const uint32_t X1 = static_cast<uint32_t>(Fx), X2 = std::min(X1 + 1u, Sw - 1u);
            const double Tx = Fx - X1;
            auto Texel = [&](uint32_t Px, uint32_t Py, unsigned C) {
                return double(Source[(size_t(Py) * Sw + Px) * 4u + C]);
            };
            const double Alpha = ((Texel(X1, Y1, 3) * (1.0 - Tx) + Texel(X2, Y1, 3) * Tx) * (1.0 - Ty) +
                                  (Texel(X1, Y2, 3) * (1.0 - Tx) + Texel(X2, Y2, 3) * Tx) * Ty) /
                                 255.0;
            uint8_t* Out = &Base[(size_t(Y0 + Y) * SplashWidth + X0 + X) * 4u];
            for (unsigned C = 0u; C < 3u; ++C) {
                const double Val = (Texel(X1, Y1, C) * (1.0 - Tx) + Texel(X2, Y1, C) * Tx) * (1.0 - Ty) +
                                   (Texel(X1, Y2, C) * (1.0 - Tx) + Texel(X2, Y2, C) * Tx) * Ty;
                Out[C] = static_cast<uint8_t>(std::clamp(Val * Alpha + 0.5, 0.0, 255.0));
            }
        }
    }
}

} // namespace SplashDetail

void PresentSplash(double Progress) {
    if (!Vulkan::IsDeviceReady() || !Vulkan::HasSwapchainSurface()) return;
    if (!SplashDetail::State.Ready) {
        SplashDetail::BuildSplashBase();
        Vulkan::ImageDesc Desc{};
        Desc.Format = VK_FORMAT_R8G8B8A8_UNORM;
        Desc.Width = SplashDetail::SplashWidth;
        Desc.Height = SplashDetail::SplashHeight;
        Desc.Usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        if (!Vulkan::CreateImage(SplashDetail::State.Img, Desc)) return;
        SplashDetail::State.Ready = true;
    }

    const VkDeviceSize Bytes = SplashDetail::State.Base.size();
    const Vulkan::UploadSpan Span = Vulkan::AllocateUpload(Bytes, 16u);
    if (!Span.Data) return;
    std::memcpy(Span.Data, SplashDetail::State.Base.data(), size_t(Bytes));

    constexpr uint32_t BarW = 640u, BarH = 10u;
    const uint32_t Bx = (SplashDetail::SplashWidth - BarW) / 2u;
    const uint32_t By = SplashDetail::SplashHeight - SplashDetail::SplashBarArea / 2u - BarH / 2u;
    const uint32_t Filled = static_cast<uint32_t>(std::clamp(Progress, 0.0, 1.0) * BarW);
    for (uint32_t Y = By; Y < By + BarH; ++Y) {
        for (uint32_t X = Bx; X < Bx + BarW; ++X) {
            uint8_t* P = Span.Data + (size_t(Y) * SplashDetail::SplashWidth + X) * 4u;
            const bool Fill = (X - Bx) < Filled;
            P[0] = Fill ? 140u : 40u;
            P[1] = Fill ? 60u : 40u;
            P[2] = Fill ? 230u : 40u;
            P[3] = 255u;
        }
    }

    EndRendering();
    const VkCommandBuffer Cb = Vulkan::GetCommandBuffer();
    Vulkan::BarrierIfDirty();
    VkBufferImageCopy Region{};
    Region.bufferOffset = Span.Offset;
    Region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    Region.imageExtent = {SplashDetail::SplashWidth, SplashDetail::SplashHeight, 1};
    vkCmdCopyBufferToImage(Cb, Span.BufferHandle, SplashDetail::State.Img.Handle, VK_IMAGE_LAYOUT_GENERAL, 1, &Region);
    Vulkan::NoteImageGpuWrite(SplashDetail::State.Img);
    Vulkan::PresentImage(SplashDetail::State.Img, SplashDetail::SplashWidth, SplashDetail::SplashHeight);
}

void DestroySplash() {
    if (SplashDetail::State.Img.Handle) Vulkan::DestroyImage(SplashDetail::State.Img);
    SplashDetail::State = SplashDetail::SplashState{};
}

} // namespace SplatPortEngine::Renderer::Gx2::Internal
