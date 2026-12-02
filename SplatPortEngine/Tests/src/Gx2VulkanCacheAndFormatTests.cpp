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

namespace {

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

} // namespace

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

} // namespace SplatPortEngine::Tests
