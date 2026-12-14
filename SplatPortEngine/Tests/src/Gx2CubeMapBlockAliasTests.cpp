#include "Backends/Vulkan/Gx2/Gx2EngineApi.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Core/MemoryAccess.hpp"
#include "Gx2/RenderApi.hpp"
#include "Gx2/Surface.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>
#include <vector>

namespace SplatPortEngine::Tests {

TEST_CASE("Vulkan BC3 TextureCubeArray binds all 72 subresources and caches alias binds",
          "[renderer][vulkan][cache][cubemap]") {
    using namespace Renderer::Backends::Gx2;
    using namespace Renderer::Backends::Gx2::Internal;
    namespace Surf = Renderer::Gx2::SurfaceOffset;
    namespace CbOff = Renderer::Gx2::ColorBufferOffset;
    namespace TexOff = Renderer::Gx2::TextureOffset;

    if (!Renderer::Vulkan::IsDeviceReady() && !Renderer::Vulkan::InitDevice(nullptr, true)) {
        SKIP("No Vulkan ICD available");
    }
    InitRenderer();

    std::vector<uint8_t> Mem(0x200000u, 0u);
    auto WriteBe32 = [&](uint32_t Addr, uint32_t Value) { Runtime::Write32(Mem.data(), Addr, Value); };

    constexpr uint32_t ImgAddr = 0x40000u;
    constexpr uint32_t MipAddr = 0x80000u;
    constexpr uint32_t TexDesc = 0x20000u;
    uint32_t CbDescAddr = 0x1000u;

    auto SetAndClearCb = [&](uint32_t DescAddr, uint32_t Mip, uint32_t Slice, float R, float G, float B) {
        const uint32_t BlockW = std::max(1u, 64u >> Mip);
        const uint32_t BlockH = std::max(1u, 64u >> Mip);
        const uint32_t Addr = (Mip == 0u) ? ImgAddr : (MipAddr + (Mip - 1u) * 0x10000u);
        WriteBe32(DescAddr + Surf::Dim, 1u);
        WriteBe32(DescAddr + Surf::Width, BlockW);
        WriteBe32(DescAddr + Surf::Height, BlockH);
        WriteBe32(DescAddr + Surf::Depth, 12u);
        WriteBe32(DescAddr + Surf::MipLevels, 1u);
        WriteBe32(DescAddr + Surf::Format, 0x0122u);
        WriteBe32(DescAddr + Surf::Pitch, BlockW);
        WriteBe32(DescAddr + Surf::Image, Addr);
        WriteBe32(DescAddr + CbOff::ViewMip, 0u);
        WriteBe32(DescAddr + CbOff::ViewFirstSlice, Slice);
        WriteBe32(DescAddr + CbOff::ViewNumSlices, 1u);
        SetColorBuffer(DescAddr, Mem.data(), nullptr, 0u);
        ClearColorBuffer(DescAddr, Mem.data(), R, G, B, 1.0f);
    };

    uint32_t Slice7Mip0Desc = 0u;
    for (uint32_t Slice = 0u; Slice < 12u; ++Slice) {
        for (uint32_t Mip = 0u; Mip < 6u; ++Mip) {
            if (Slice == 7u && Mip == 0u) Slice7Mip0Desc = CbDescAddr;
            SetAndClearCb(CbDescAddr, Mip, Slice, float(10u + Slice * 100u + Mip), 200.0f + float(Mip), 3000.0f);
            CbDescAddr += 0x100u;
        }
    }

    WriteBe32(TexDesc + Surf::Dim, 3u); // TextureCubeArray
    WriteBe32(TexDesc + Surf::Width, 256u);
    WriteBe32(TexDesc + Surf::Height, 256u);
    WriteBe32(TexDesc + Surf::Depth, 12u);
    WriteBe32(TexDesc + Surf::MipLevels, 6u);
    WriteBe32(TexDesc + Surf::Format, 0x0033u); // BC3_UNORM
    WriteBe32(TexDesc + Surf::Pitch, 64u);
    WriteBe32(TexDesc + Surf::ImageSize, 0x10000u);
    WriteBe32(TexDesc + Surf::Image, ImgAddr);
    WriteBe32(TexDesc + Surf::MipmapSize, 0x50000u);
    WriteBe32(TexDesc + Surf::Mipmaps, MipAddr);
    for (uint32_t Mip = 2u; Mip < 6u; ++Mip) {
        WriteBe32(TexDesc + Surf::MipOffsets + 4u * (Mip - 1u), (Mip - 1u) * 0x10000u);
    }
    WriteBe32(TexDesc + TexOff::ViewMip, 0u);
    WriteBe32(TexDesc + TexOff::ViewNumMips, 6u);
    WriteBe32(TexDesc + TexOff::ViewFirstSlice, 0u);
    WriteBe32(TexDesc + TexOff::ViewNumSlices, 12u);
    WriteBe32(TexDesc + TexOff::CompMap, 0x00010203u);

    UploadTexture(TexDesc, 0u, Mem.data());

    TexObject* Cube = State().Units[0][static_cast<size_t>(TexTarget::TextureCubeArray)];
    REQUIRE(Cube != nullptr);
    REQUIRE(Cube->CompleteStorage);
    REQUIRE(Cube->Layers == 12u);
    REQUIRE(Cube->Levels == 6u);
    TextureEntry* Entry = State().TextureEntries[0];
    REQUIRE(Entry != nullptr);
    REQUIRE(Entry->AliasWatchesValid);
    REQUIRE(Entry->AliasWatches.size() == 72u);

    const std::array<std::pair<uint32_t, uint32_t>, 6> SampleTargets{{
        {0u, 0u},
        {1u, 5u},
        {2u, 5u},
        {6u, 0u},
        {9u, 3u},
        {11u, 5u},
    }};
    for (auto [Slice, Mip] : SampleTargets) {
        const uint32_t Extent = 256u >> Mip;
        std::vector<uint8_t> Readback;
        REQUIRE(Renderer::Vulkan::ReadImageSubresource(*Cube->ImagePtr, VK_IMAGE_ASPECT_COLOR_BIT, Mip, Slice, Extent,
                                                       Extent, Readback));
        REQUIRE(std::any_of(Readback.begin(), Readback.end(), [](uint8_t Byte) { return Byte != 0u; }));
    }

    // Rebinding without any render target write hits the alias memo fast path.
    UploadTexture(TexDesc, 0u, Mem.data());
    REQUIRE(State().BoundAliasMemoEntries[0].Image == ImgAddr);
    REQUIRE_FALSE(State().BoundAliasMemoEntries[0].IsPlain);
    RefreshBoundRenderTexture(0u, Mem.data());
    REQUIRE(State().BoundAliasMemoEntries[0].Image == ImgAddr);

    // Updating one slice selectively updates only that target while keeping other slices intact.
    std::vector<uint8_t> Slice0Before;
    std::vector<uint8_t> Slice7Before;
    REQUIRE(Renderer::Vulkan::ReadImageSubresource(*Cube->ImagePtr, VK_IMAGE_ASPECT_COLOR_BIT, 0u, 0u, 256u, 256u,
                                                   Slice0Before));
    REQUIRE(Renderer::Vulkan::ReadImageSubresource(*Cube->ImagePtr, VK_IMAGE_ASPECT_COLOR_BIT, 0u, 7u, 256u, 256u,
                                                   Slice7Before));

    SetColorBuffer(Slice7Mip0Desc, Mem.data(), nullptr, 0u);
    ClearColorBuffer(Slice7Mip0Desc, Mem.data(), 9000.0f, 12000.0f, 15000.0f, 2.0f);
    UploadTexture(TexDesc, 0u, Mem.data());

    std::vector<uint8_t> Slice0After;
    std::vector<uint8_t> Slice7After;
    REQUIRE(Renderer::Vulkan::ReadImageSubresource(*Cube->ImagePtr, VK_IMAGE_ASPECT_COLOR_BIT, 0u, 0u, 256u, 256u,
                                                   Slice0After));
    REQUIRE(Renderer::Vulkan::ReadImageSubresource(*Cube->ImagePtr, VK_IMAGE_ASPECT_COLOR_BIT, 0u, 7u, 256u, 256u,
                                                   Slice7After));
    REQUIRE(Slice0After == Slice0Before);
    REQUIRE(Slice7After != Slice7Before);

    FinishRenderer();
    REQUIRE(Renderer::Vulkan::GetValidationErrorCount() == 0u);
}

} // namespace SplatPortEngine::Tests
