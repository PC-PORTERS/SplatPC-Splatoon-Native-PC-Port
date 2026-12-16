#include "Backends/Vulkan/Gx2/Gx2EngineApi.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkShader.hpp"
#include "Core/MemoryAccess.hpp"
#include "Gx2/Perf.hpp"
#include "Gx2/RenderApi.hpp"
#include "Gx2/ShaderTranslator.hpp"
#include "Gx2/Surface.hpp"
#include "Gx2/WriteWatch.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

namespace SplatPortEngine::Tests {

namespace Gx2VulkanRegressionTestsDetail {

void WriteBe32(std::vector<uint8_t>& Mem, uint32_t Addr, uint32_t Value) {
    Runtime::Write32(Mem.data(), Addr, Value);
}

void InitRgbaColorBufferDesc(std::vector<uint8_t>& Mem, uint32_t CbAddr, uint32_t ImageAddr, uint32_t W, uint32_t H) {
    using namespace Renderer::Gx2::SurfaceOffset;
    using namespace Renderer::Gx2::ColorBufferOffset;
    WriteBe32(Mem, CbAddr + Dim, 1u);
    WriteBe32(Mem, CbAddr + Width, W);
    WriteBe32(Mem, CbAddr + Height, H);
    WriteBe32(Mem, CbAddr + Depth, 1u);
    WriteBe32(Mem, CbAddr + MipLevels, 1u);
    WriteBe32(Mem, CbAddr + Format, Renderer::Gx2::SurfaceFormat::UnormR8G8B8A8);
    WriteBe32(Mem, CbAddr + Aa, 0u);
    WriteBe32(Mem, CbAddr + Use, 2u);
    WriteBe32(Mem, CbAddr + ImageSize, W * H * 4u);
    WriteBe32(Mem, CbAddr + Image, ImageAddr);
    WriteBe32(Mem, CbAddr + TileMode, 0u);
    WriteBe32(Mem, CbAddr + Pitch, W);
    WriteBe32(Mem, CbAddr + ViewMip, 0u);
    WriteBe32(Mem, CbAddr + ViewFirstSlice, 0u);
    WriteBe32(Mem, CbAddr + ViewNumSlices, 1u);
}

} // namespace Gx2VulkanRegressionTestsDetail

using namespace Gx2VulkanRegressionTestsDetail;

TEST_CASE("GX2 vertex translator keeps all non-contiguous fetch semantics when NumAttribs is 1", "[renderer][shader]") {
    using namespace Renderer::Gx2;

    std::array<uint32_t, 0x10000> Regs{};
    std::fill(Regs.begin() + 0xA0E0u, Regs.begin() + 0xA100u, 0xFFu);
    const std::array<uint32_t, 5> Sems{0u, 1u, 2u, 8u, 9u};
    for (size_t I = 0; I < Sems.size(); ++I) Regs[0xA0E0u + I] = Sems[I];

    const uint32_t Words[2] = {(1u << 13) | 60u, (0x28u << 23) | (1u << 21) | (5u << 9) | (4u << 6) | (4u << 3) | 4u};
    std::array<uint8_t, 8> VsBytes{};
    std::memcpy(VsBytes.data(), Words, sizeof(VsBytes));

    std::vector<R700FetchAttribute> Attrs;
    for (uint32_t I = 0; I < Sems.size(); ++I) {
        R700FetchAttribute A{};
        A.Semantic = Sems[I];
        A.Buffer = 0u;
        A.Offset = I * 16u;
        A.Format = 0x0Au;
        Attrs.push_back(A);
    }

    const auto Res = TranslateGx2VertexShader(VsBytes, Regs, Attrs, 1u);
    REQUIRE(Res.Ok);
    for (uint32_t Sem : Sems) {
        REQUIRE(Res.Info.AttributeLocations[Sem] >= 0);
    }
}

TEST_CASE("Vulkan SPIR-V cache uses bumped revision and rejects stale revision 1 blobs", "[renderer][vulkan][cache]") {
    using namespace Renderer::Vulkan;
    namespace Fs = std::filesystem;

    const Fs::path TempDir = Fs::temp_directory_path() / "splatport_spirv_rev_test";
    std::error_code Ec;
    Fs::remove_all(TempDir, Ec);
    const std::string PrevDir = GetShaderCacheDir();
    SetShaderCacheDir(TempDir.string());

    const std::string Src = "#version 450\nvoid main() { gl_Position = vec4(0.0, 0.0, 0.0, 1.0); }\n";
    std::vector<uint32_t> Spirv;
    std::string Log;
    REQUIRE(CompileGlslToSpirv(VK_SHADER_STAGE_VERTEX_BIT, Src, Spirv, &Log));
    REQUIRE_FALSE(Spirv.empty());

    const Fs::path SpirvDir = TempDir / "spirv";
    Fs::path Written;
    for (const auto& Entry : Fs::directory_iterator(SpirvDir)) {
        if (Entry.path().extension() == ".spv") Written = Entry.path();
    }
    REQUIRE_FALSE(Written.empty());

    uint64_t Header[2]{};
    {
        std::ifstream In(Written, std::ios::binary);
        REQUIRE(In.read(reinterpret_cast<char*>(Header), sizeof(Header)).good());
    }
    REQUIRE((Header[0] & 0xFFFFFFFFull) == 2u);

    Header[0] = (0x52425350ull << 32) | 1u;
    {
        std::fstream Out(Written, std::ios::binary | std::ios::in | std::ios::out);
        Out.seekp(0);
        Out.write(reinterpret_cast<const char*>(Header), sizeof(Header));
    }
    const uint64_t CompilesBefore = GetShaderCompileCount();
    const uint64_t HitsBefore = GetShaderDiskHits();
    std::vector<uint32_t> Reloaded;
    REQUIRE(CompileGlslToSpirv(VK_SHADER_STAGE_VERTEX_BIT, Src, Reloaded, &Log));
    REQUIRE(GetShaderCompileCount() == CompilesBefore + 1u);
    REQUIRE(GetShaderDiskHits() == HitsBefore);

    SetShaderCacheDir(PrevDir);
    Fs::remove_all(TempDir, Ec);
}

TEST_CASE("Vulkan GX2 register state, viewport clip, and context snapshot isolation", "[renderer][vulkan][gx2]") {
    using namespace Renderer::Backends::Gx2;

    if (!Renderer::Vulkan::IsDeviceReady() && !Renderer::Vulkan::InitDevice(nullptr, true)) {
        SKIP("No Vulkan ICD available");
    }
    InitRenderer();

    std::vector<uint8_t> Mem(0x40000u, 0u);
    InitRgbaColorBufferDesc(Mem, 0x1000u, 0x10000u, 16u, 16u);
    SetColorBuffer(0x1000u, Mem.data(), nullptr, 0u);
    SetTargetChannelMasks(0u);
    ClearColorBuffer(0x1000u, Mem.data(), 0.25f, 0.5f, 0.75f, 1.0f);
    SetTargetChannelMasks(0xFFFFFFFFu);

    SetViewport(0.0f, 0.0f, 1280.0f, 720.0f, 0.0f, 1.0f);
    const std::array<Renderer::Gx2::RegisterWrite, 4> Regs{{
        {0xA202u, 0x170u},
        {0xA1E0u, 4u | (5u << 8)},
        {0xA204u, 1u << 19},
        {0xA205u, 0x280003u},
    }};
    Renderer::Backends::Gx2::ApplyRegisters(Regs.data(), Regs.size());

    const auto& R = Internal::State().Raster;
    REQUIRE(R.Blend);
    REQUIRE(R.ClipUpperLeft);
    REQUIRE(R.Cull);
    REQUIRE((GetRegister(0xA204u) & (1u << 19)) != 0u);
    REQUIRE(R.Viewport[2] == 1280);
    REQUIRE(R.Viewport[3] == 720);

    // Context save/restore preserves attribute buffers and uniform bindings independently.
    SetAttribBuffer(2u, 0x2000u, 512u, 32u);
    SaveContextState(0x3000u);
    SetAttribBuffer(2u, 0x4000u, 128u, 16u);
    RestoreContextState(0x3000u, Mem.data());
    REQUIRE(Internal::State().Attrib[2].GuestAddr == 0x2000u);
    REQUIRE(Internal::State().Attrib[2].Size == 512u);
    REQUIRE(Internal::State().Attrib[2].Stride == 32u);
    REQUIRE(Renderer::Vulkan::GetValidationErrorCount() == 0u);
}

TEST_CASE("WriteWatch batch IDs bracket Linux batches and clear after end", "[renderer][writewatch]") {
    using namespace Renderer::Gx2;

    WriteWatchEndBatch();
    REQUIRE(WriteWatchBatchId() == 0u);
    WriteWatchBeginBatch();
    const uint64_t Batch1 = WriteWatchBatchId();
    REQUIRE(Batch1 != 0u);
    WriteWatchEndBatch();
    REQUIRE(WriteWatchBatchId() == 0u);
    WriteWatchBeginBatch();
    REQUIRE(WriteWatchBatchId() > Batch1);
    WriteWatchEndBatch();
}

TEST_CASE("Guest write tracking skips static VBO rehash until notified", "[renderer][writewatch][vbo]") {
    using namespace Renderer::Gx2;
    namespace Gx2Bk = Renderer::Backends::Gx2;
    struct TrackingGuard {
        bool Prev = GuestWriteTrackingEnabled();
        ~TrackingGuard() { EnableGuestWriteTracking(Prev); }
    } Guard;

    if (!Renderer::Vulkan::IsDeviceReady() && !Renderer::Vulkan::InitDevice(nullptr, true)) {
        SKIP("No Vulkan ICD available");
    }
    Gx2Bk::InitRenderer();
    Gx2Bk::Internal::ResetVertexBufferCache();
    EnableGuestWriteTracking(true);
    std::vector<uint8_t> Mem(0x40000, 0x11);
    constexpr uint32_t Addr = 0x12000u, Size = 256u;

    const uint64_t BaseUploads = Gx2Bk::Internal::Counters().VertexUploads;
    const auto First =
        Gx2Bk::Internal::CachedVertexBufferSlice(Mem.data(), Addr, Size, Renderer::Gx2::WriteUntracked, 16u);
    REQUIRE(First.Buffer != VK_NULL_HANDLE);
    REQUIRE(!First.StaticTrusted);
    REQUIRE(Gx2Bk::Internal::Counters().VertexUploads == BaseUploads + 1u);

    Renderer::Gx2::FrameEpoch.fetch_add(1u, std::memory_order_relaxed);
    const auto Second =
        Gx2Bk::Internal::CachedVertexBufferSlice(Mem.data(), Addr, Size, Renderer::Gx2::WriteUntracked, 16u);
    REQUIRE(!Second.StaticTrusted);
    Renderer::Gx2::FrameEpoch.fetch_add(1u, std::memory_order_relaxed);
    const auto Third =
        Gx2Bk::Internal::CachedVertexBufferSlice(Mem.data(), Addr, Size, Renderer::Gx2::WriteUntracked, 16u);
    REQUIRE(Third.StaticTrusted);
    REQUIRE(Gx2Bk::Internal::Counters().VertexUploads == BaseUploads + 1u);

    Mem[Addr] = 0x5Au;
    Renderer::Gx2::FrameEpoch.fetch_add(1u, std::memory_order_relaxed);
    const auto Skipped =
        Gx2Bk::Internal::CachedVertexBufferSlice(Mem.data(), Addr, Size, Renderer::Gx2::WriteUntracked, 16u);
    REQUIRE(Skipped.StaticTrusted);
    REQUIRE(Gx2Bk::Internal::Counters().VertexUploads == BaseUploads + 1u);

    NotifyGuestRegionWrite(Addr, Size);
    Renderer::Gx2::FrameEpoch.fetch_add(1u, std::memory_order_relaxed);
    const auto Reuploaded =
        Gx2Bk::Internal::CachedVertexBufferSlice(Mem.data(), Addr, Size, Renderer::Gx2::WriteUntracked, 16u);
    REQUIRE(Reuploaded.Buffer != VK_NULL_HANDLE);
    REQUIRE(!Reuploaded.StaticTrusted);
    REQUIRE(Gx2Bk::Internal::Counters().VertexUploads == BaseUploads + 2u);

    Gx2Bk::Internal::ResetVertexBufferCache();
}

} // namespace SplatPortEngine::Tests
