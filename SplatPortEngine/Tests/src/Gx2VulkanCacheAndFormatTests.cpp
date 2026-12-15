#include "Backends/Vulkan/Gx2/Gx2EngineApi.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Core/MemoryAccess.hpp"
#include "Gx2/Perf.hpp"
#include "Gx2/RenderApi.hpp"
#include "Gx2/Surface.hpp"
#include "Gx2/SurfaceLayout.hpp"
#include "Gx2/WriteWatch.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstring>
#include <vector>

namespace SplatPortEngine::Tests {

namespace Gx2VulkanCacheAndFormatTestsDetail {

void WriteBe32(std::vector<uint8_t>& Mem, uint32_t Addr, uint32_t Value) {
    Runtime::Write32(Mem.data(), Addr, Value);
}

void InitTexDesc(std::vector<uint8_t>& Mem, uint32_t Addr, uint32_t ImgAddr, uint32_t MipAddr, uint32_t W, uint32_t H,
                 uint32_t MipLevels, uint32_t Fmt, uint32_t TileMode) {
    namespace Surf = Renderer::Gx2::SurfaceOffset;
    namespace Cb = Renderer::Gx2::ColorBufferOffset;
    namespace Tex = Renderer::Gx2::TextureOffset;
    Renderer::Gx2::SurfaceDesc Sd{1u, W, H, 1u, MipLevels, Fmt, 0u, 1u, TileMode, 0u};
    const auto Layout = Renderer::Gx2::CalcSurfaceLayout(Sd);
    REQUIRE(Layout.has_value());
    WriteBe32(Mem, Addr + Surf::Dim, 1u);
    WriteBe32(Mem, Addr + Surf::Width, W);
    WriteBe32(Mem, Addr + Surf::Height, H);
    WriteBe32(Mem, Addr + Surf::Depth, 1u);
    WriteBe32(Mem, Addr + Surf::MipLevels, MipLevels);
    WriteBe32(Mem, Addr + Surf::Format, Fmt);
    WriteBe32(Mem, Addr + Surf::Aa, 0u);
    WriteBe32(Mem, Addr + Surf::Use, 1u);
    WriteBe32(Mem, Addr + Surf::ImageSize, Layout->ImageSize);
    WriteBe32(Mem, Addr + Surf::Image, ImgAddr);
    WriteBe32(Mem, Addr + Surf::MipmapSize, Layout->MipSize);
    WriteBe32(Mem, Addr + Surf::Mipmaps, MipAddr);
    WriteBe32(Mem, Addr + Surf::TileMode, TileMode);
    WriteBe32(Mem, Addr + Surf::Swizzle, 0u);
    WriteBe32(Mem, Addr + Surf::Alignment, Layout->Alignment);
    WriteBe32(Mem, Addr + Surf::Pitch, Layout->Pitch);
    WriteBe32(Mem, Addr + Cb::ViewMip, 0u);
    WriteBe32(Mem, Addr + Tex::ViewNumMips, MipLevels);
    WriteBe32(Mem, Addr + Tex::ViewFirstSlice, 0u);
    WriteBe32(Mem, Addr + Tex::ViewNumSlices, 1u);
    WriteBe32(Mem, Addr + Tex::CompMap, 0x00010203u);
}

} // namespace Gx2VulkanCacheAndFormatTestsDetail

using namespace Gx2VulkanCacheAndFormatTestsDetail;

TEST_CASE("Vulkan UBO batch caching and VBO frame-epoch caching reuse and invalidate properly",
          "[renderer][vulkan][cache]") {
    using namespace Renderer::Backends::Gx2;
    using namespace Renderer::Backends::Gx2::Internal;

    if (!Renderer::Vulkan::IsDeviceReady() && !Renderer::Vulkan::InitDevice(nullptr, true)) {
        SKIP("No Vulkan ICD available");
    }
    InitRenderer();
    ResetVertexBufferCache();
    ResetUniformSpanCache();
    Renderer::Gx2::WriteWatchEndBatch();

    std::vector<uint8_t> Mem(0x10000u, 0u);
    constexpr uint32_t UboAddr = 0x1000u;
    constexpr uint32_t VboAddr = 0x2000u;
    std::fill_n(Mem.data() + UboAddr, 64u, uint8_t{0x11u});
    std::fill_n(Mem.data() + VboAddr, 64u, uint8_t{0x22u});

    // Inside a Linux WriteWatch batch, repeated UBO binds hit without re-hashing or uploading.
    Renderer::Gx2::WriteWatchBeginBatch();
    const uint64_t UboBefore = Counters().UniformBufferUploads;
    const auto U1 = UploadGuestUniformBlock(Mem.data(), UboAddr, 64u, 64u, 16u, nullptr);
    REQUIRE(U1.BufferHandle != VK_NULL_HANDLE);
    REQUIRE(Counters().UniformBufferUploads == UboBefore + 1u);

    std::fill_n(Mem.data() + UboAddr, 64u, uint8_t{0x33u});
    const auto U2 = UploadGuestUniformBlock(Mem.data(), UboAddr, 64u, 64u, 16u, nullptr);
    REQUIRE(U2.BufferHandle == U1.BufferHandle);
    REQUIRE(U2.Offset == U1.Offset);
    REQUIRE(Counters().UniformBufferUploads == UboBefore + 1u);

    // Outside a batch, content changes are hashed and re-uploaded cleanly.
    Renderer::Gx2::WriteWatchEndBatch();
    const auto U3 = UploadGuestUniformBlock(Mem.data(), UboAddr, 64u, 64u, 16u, nullptr);
    REQUIRE(U3.BufferHandle != VK_NULL_HANDLE);
    REQUIRE(Counters().UniformBufferUploads == UboBefore + 2u);

    // VBO cache uses FrameEpoch fast path within a frame and revalidates after FlushPerfFrame.
    const uint64_t VboBefore = Counters().VertexUploads;
    const auto V1 = CachedVertexBufferSlice(Mem.data(), VboAddr, 64u, Renderer::Gx2::WriteUntracked, 16u);
    REQUIRE(V1.Buffer != VK_NULL_HANDLE);
    REQUIRE(Counters().VertexUploads == VboBefore + 1u);

    std::fill_n(Mem.data() + VboAddr, 64u, uint8_t{0x44u});
    const auto V2 = CachedVertexBufferSlice(Mem.data(), VboAddr, 64u, Renderer::Gx2::WriteUntracked, 16u);
    REQUIRE(V2.Buffer == V1.Buffer);
    REQUIRE(Counters().VertexUploads == VboBefore + 1u);

    Renderer::Gx2::FlushPerfFrame();
    const auto V3 = CachedVertexBufferSlice(Mem.data(), VboAddr, 64u, Renderer::Gx2::WriteUntracked, 16u);
    REQUIRE(V3.Buffer != VK_NULL_HANDLE);
    REQUIRE(Counters().VertexUploads == VboBefore + 2u);
    REQUIRE(Renderer::Vulkan::GetValidationErrorCount() == 0u);
}

TEST_CASE("Vulkan linear TileMode 0 textures preserve mip addresses and A2B10G10R10 views",
          "[renderer][vulkan][texture]") {
    using namespace Renderer::Backends::Gx2;

    if (!Renderer::Vulkan::IsDeviceReady() && !Renderer::Vulkan::InitDevice(nullptr, true)) {
        SKIP("No Vulkan ICD available");
    }
    InitRenderer();

    std::vector<uint8_t> Mem(0x40000u, 0u);
    constexpr uint32_t TexDescAddr = 0x1000u;
    constexpr uint32_t ImgAddr = 0x10000u;
    constexpr uint32_t MipAddr = 0x12700u; // Intentional non-zero 0x700 bits (must not be stripped).

    for (uint32_t I = 0u; I < 16u; ++I) WriteBe32(Mem, ImgAddr + I * 4u, 0xC00003FFu);
    for (uint32_t I = 0u; I < 4u; ++I) WriteBe32(Mem, MipAddr + I * 4u, 0xC00003FFu);
    InitTexDesc(Mem, TexDescAddr, ImgAddr, MipAddr, 4u, 4u, 2u, 0x0019u, 0u);

    UploadTexture(TexDescAddr, 0u, Mem.data());
    TexObject* Tex = Internal::State().Units[0][0];
    REQUIRE(Tex != nullptr);
    REQUIRE(Tex->CompleteStorage);
    REQUIRE(Tex->Gx2Format == 0x0019u);
    REQUIRE(Tex->ViewFormat == VK_FORMAT_A2B10G10R10_UNORM_PACK32);
    REQUIRE(Tex->Levels == 2u);
    REQUIRE(Internal::TextureObjectView(*Tex, 2u, false, false) != VK_NULL_HANDLE);

    FinishRenderer();
    REQUIRE(Renderer::Vulkan::GetValidationErrorCount() == 0u);
}

TEST_CASE("Vulkan Invalidate resets overlapping buffer caches and binds BC3 cubemap block-encoded slices",
          "[renderer][vulkan][cache]") {
    using namespace Renderer::Backends::Gx2;
    using namespace Renderer::Backends::Gx2::Internal;
    namespace Surf = Renderer::Gx2::SurfaceOffset;
    namespace CbOff = Renderer::Gx2::ColorBufferOffset;
    namespace TexOff = Renderer::Gx2::TextureOffset;

    if (!Renderer::Vulkan::IsDeviceReady() && !Renderer::Vulkan::InitDevice(nullptr, true)) {
        SKIP("No Vulkan ICD available");
    }
    InitRenderer();

    std::vector<uint8_t> Mem(0x100000u, 0u);
    constexpr uint32_t UboAddr = 0x10000u;
    constexpr uint32_t VboAddr = 0x20000u;
    std::fill_n(Mem.data() + UboAddr, 64u, uint8_t{0x1Au});
    std::fill_n(Mem.data() + VboAddr, 64u, uint8_t{0x2Bu});

    Renderer::Gx2::WriteWatchBeginBatch();
    const uint64_t UboBefore = Counters().UniformBufferUploads;
    const auto U1 = UploadGuestUniformBlock(Mem.data(), UboAddr, 64u, 64u, 16u, nullptr);
    REQUIRE(U1.BufferHandle != VK_NULL_HANDLE);
    std::fill_n(Mem.data() + UboAddr, 64u, uint8_t{0x3Cu});
    Invalidate(0x04u, UboAddr, 64u);
    const auto U2 = UploadGuestUniformBlock(Mem.data(), UboAddr, 64u, 64u, 16u, nullptr);
    REQUIRE(U2.BufferHandle != VK_NULL_HANDLE);
    REQUIRE(Counters().UniformBufferUploads == UboBefore + 2u);
    Renderer::Gx2::WriteWatchEndBatch();

    const uint64_t VboBefore = Counters().VertexUploads;
    const auto V1 = CachedVertexBufferSlice(Mem.data(), VboAddr, 64u, Renderer::Gx2::WriteUntracked, 16u);
    REQUIRE(V1.Buffer != VK_NULL_HANDLE);
    std::fill_n(Mem.data() + VboAddr, 64u, uint8_t{0x4Du});
    Invalidate(0x01u, VboAddr, 64u);
    const auto V2 = CachedVertexBufferSlice(Mem.data(), VboAddr, 64u, Renderer::Gx2::WriteUntracked, 16u);
    REQUIRE(V2.Buffer != VK_NULL_HANDLE);
    REQUIRE(Counters().VertexUploads == VboBefore + 2u);

    auto ClearBlockCb = [&](uint32_t DescAddr, uint32_t W, uint32_t H, uint32_t Addr, float R, float G, float B) {
        WriteBe32(Mem, DescAddr + Surf::Dim, 1u);
        WriteBe32(Mem, DescAddr + Surf::Width, W);
        WriteBe32(Mem, DescAddr + Surf::Height, H);
        WriteBe32(Mem, DescAddr + Surf::Depth, 12u);
        WriteBe32(Mem, DescAddr + Surf::MipLevels, 1u);
        WriteBe32(Mem, DescAddr + Surf::Format, 0x0122u);
        WriteBe32(Mem, DescAddr + Surf::Pitch, W);
        WriteBe32(Mem, DescAddr + Surf::Image, Addr);
        WriteBe32(Mem, DescAddr + CbOff::ViewMip, 0u);
        WriteBe32(Mem, DescAddr + CbOff::ViewFirstSlice, 2u);
        WriteBe32(Mem, DescAddr + CbOff::ViewNumSlices, 1u);
        SetColorBuffer(DescAddr, Mem.data(), nullptr, 0u);
        ClearColorBuffer(DescAddr, Mem.data(), R, G, B, 1.0f);
    };
    constexpr uint32_t TexDesc = 0x4000u, ImgAddr = 0x30000u, MipAddr = 0x40000u;
    ClearBlockCb(0x3000u, 64u, 64u, ImgAddr, 1.0f, 0.5f, 0.25f);
    ClearBlockCb(0x3200u, 32u, 32u, MipAddr, 0.25f, 0.75f, 1.0f);

    WriteBe32(Mem, TexDesc + Surf::Dim, 3u); // TextureCubeArray
    WriteBe32(Mem, TexDesc + Surf::Width, 256u);
    WriteBe32(Mem, TexDesc + Surf::Height, 256u);
    WriteBe32(Mem, TexDesc + Surf::Depth, 12u);
    WriteBe32(Mem, TexDesc + Surf::MipLevels, 6u);
    WriteBe32(Mem, TexDesc + Surf::Format, 0x0033u); // BC3_UNORM
    WriteBe32(Mem, TexDesc + Surf::Pitch, 64u);
    WriteBe32(Mem, TexDesc + Surf::Image, ImgAddr);
    WriteBe32(Mem, TexDesc + Surf::Mipmaps, MipAddr);
    WriteBe32(Mem, TexDesc + TexOff::ViewMip, 0u);
    WriteBe32(Mem, TexDesc + TexOff::ViewNumMips, 6u);
    WriteBe32(Mem, TexDesc + TexOff::ViewFirstSlice, 0u);
    WriteBe32(Mem, TexDesc + TexOff::ViewNumSlices, 12u);
    WriteBe32(Mem, TexDesc + TexOff::CompMap, 0x00010203u);
    UploadTexture(TexDesc, 0u, Mem.data());

    TexObject* Cube = State().Units[0][static_cast<size_t>(TexTarget::TextureCubeArray)];
    REQUIRE(Cube != nullptr);
    REQUIRE(Cube->CompleteStorage);
    REQUIRE(Cube->Layers == 12u);
    REQUIRE(Cube->Levels == 6u);
    for (auto [Mip, Extent] : std::array<std::pair<uint32_t, uint32_t>, 2>{{{0u, 256u}, {1u, 128u}}}) {
        std::vector<uint8_t> Readback;
        REQUIRE(Renderer::Vulkan::ReadImageSubresource(*Cube->ImagePtr, VK_IMAGE_ASPECT_COLOR_BIT, Mip, 2u, Extent,
                                                       Extent, Readback));
        REQUIRE(std::any_of(Readback.begin(), Readback.end(), [](uint8_t Byte) { return Byte != 0u; }));
    }

    FinishRenderer();
    REQUIRE(Renderer::Vulkan::GetValidationErrorCount() == 0u);
}

} // namespace SplatPortEngine::Tests
