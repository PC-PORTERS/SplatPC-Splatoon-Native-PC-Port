#include "Backends/Vulkan/Gx2/Gx2EngineApi.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Core/MemoryAccess.hpp"
#include "Gx2/RenderApi.hpp"
#include "Gx2/Surface.hpp"
#include "Gx2/WriteWatch.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace SplatPortEngine::Tests {

namespace TextureInvalidationTestDetail {

void InitPlainRgba8Texture(std::vector<uint8_t>& Mem, uint32_t TexAddr, uint32_t ImgAddr, uint32_t Size) {
    namespace Surf = Renderer::Gx2::SurfaceOffset;
    namespace Tex = Renderer::Gx2::TextureOffset;
    auto WriteBe32 = [&](uint32_t Addr, uint32_t Value) { Runtime::Write32(Mem.data(), Addr, Value); };

    WriteBe32(TexAddr + Surf::Dim, 1u);
    WriteBe32(TexAddr + Surf::Width, 16u);
    WriteBe32(TexAddr + Surf::Height, 16u);
    WriteBe32(TexAddr + Surf::Depth, 1u);
    WriteBe32(TexAddr + Surf::MipLevels, 1u);
    WriteBe32(TexAddr + Surf::Format, Renderer::Gx2::SurfaceFormat::UnormR8G8B8A8);
    WriteBe32(TexAddr + Surf::Use, 1u);
    WriteBe32(TexAddr + Surf::ImageSize, Size);
    WriteBe32(TexAddr + Surf::Image, ImgAddr);
    WriteBe32(TexAddr + Surf::TileMode, 1u);
    WriteBe32(TexAddr + Surf::Pitch, 16u);
    WriteBe32(TexAddr + Tex::ViewNumMips, 1u);
    WriteBe32(TexAddr + Tex::ViewNumSlices, 1u);
    WriteBe32(TexAddr + Tex::CompMap, 0x00010203u);
}

} // namespace TextureInvalidationTestDetail

TEST_CASE("Cached texture reuploads on guest write notifications and blanket invalidations",
          "[renderer][vulkan][gx2][texture]") {
    using namespace Renderer::Backends::Gx2;
    using namespace Renderer::Backends::Gx2::Internal;
    struct TrackingGuard {
        bool Prev = Renderer::Gx2::GuestWriteTrackingEnabled();
        ~TrackingGuard() { Renderer::Gx2::EnableGuestWriteTracking(Prev); }
    } Guard;

    if (!Renderer::Vulkan::IsDeviceReady() && !Renderer::Vulkan::InitDevice(nullptr, true)) {
        SKIP("No Vulkan ICD available");
    }
    InitRenderer();
    ResetTextureInvalidations();
    Renderer::Gx2::EnableGuestWriteTracking(true);

    std::vector<uint8_t> Mem(0x60000u, 0u);
    constexpr uint32_t TexAddr = 0x1000u;
    constexpr uint32_t ImgAddr = 0x20000u;
    constexpr uint32_t UnrelatedAddr = 0x40000u;
    constexpr uint32_t ImgSize = 16u * 16u * 4u;

    std::fill_n(Mem.data() + ImgAddr, ImgSize, 0x22u);
    TextureInvalidationTestDetail::InitPlainRgba8Texture(Mem, TexAddr, ImgAddr, ImgSize);

    const uint64_t Uploads0 = Counters().TextureUploads;
    const uint64_t Hashes0 = Counters().TextureHashes;
    UploadTexture(TexAddr, 0u, Mem.data());
    REQUIRE(Counters().TextureUploads == Uploads0 + 1u);
    const uint64_t HashesAfterInit = Counters().TextureHashes;
    REQUIRE(HashesAfterInit == Hashes0 + 1u);

    // Unrelated guest page writes must not force texture re-hash or re-upload.
    Renderer::Gx2::NotifyGuestRegionWrite(UnrelatedAddr, 256u);
    UploadTexture(TexAddr, 0u, Mem.data());
    REQUIRE(Counters().TextureUploads == Uploads0 + 1u);
    REQUIRE(Counters().TextureHashes == HashesAfterInit);

    // Guest write covering the texture image page must trigger re-hash and re-upload.
    std::fill_n(Mem.data() + ImgAddr, ImgSize, 0x55u);
    Renderer::Gx2::NotifyGuestRegionWrite(ImgAddr, ImgSize);
    UploadTexture(TexAddr, 0u, Mem.data());
    REQUIRE(Counters().TextureUploads == Uploads0 + 2u);
    REQUIRE(Counters().TextureHashes == HashesAfterInit + 1u);

    // Same content hash after a notification skips the GPU upload.
    Renderer::Gx2::NotifyGuestRegionWrite(ImgAddr, ImgSize);
    UploadTexture(TexAddr, 0u, Mem.data());
    REQUIRE(Counters().TextureUploads == Uploads0 + 2u);
    REQUIRE(Counters().TextureHashes == HashesAfterInit + 2u);

    // Blanket GX2Invalidate(CPU_TEXTURE, 0, 0xFFFFFFFF) must invalidate cached textures in O(1).
    std::fill_n(Mem.data() + ImgAddr, ImgSize, 0x99u);
    Invalidate(0x42u, 0u, 0xFFFFFFFFu);
    UploadTexture(TexAddr, 0u, Mem.data());
    REQUIRE(Counters().TextureUploads == Uploads0 + 3u);
    REQUIRE(Counters().TextureHashes == HashesAfterInit + 3u);

    FinishRenderer();
    REQUIRE(Renderer::Vulkan::GetValidationErrorCount() == 0u);
}

} // namespace SplatPortEngine::Tests
