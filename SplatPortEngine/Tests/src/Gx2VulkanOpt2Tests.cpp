#include "Backends/Vulkan/Gx2/Gx2EngineApi.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkBufferSlab.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Backends/Vulkan/VkSync.hpp"
#include "Cafe/Gx2/Gx2DisplayListDetail.hpp"
#include "Core/MemoryAccess.hpp"
#include "Gx2/RenderApi.hpp"
#include "Gx2/Surface.hpp"
#include "Gx2/WriteWatch.hpp"
#include "Ui/DisplaySettings.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstring>
#include <vector>

namespace SplatPortEngine::Tests {

namespace Gx2VulkanOpt2TestsDetail {

void WriteBe32Opt2(std::vector<uint8_t>& Mem, uint32_t Addr, uint32_t Value) {
    Runtime::Write32(Mem.data(), Addr, Value);
}

void WriteLe32Opt2(std::vector<uint8_t>& Mem, uint32_t Addr, uint32_t Value) {
    std::memcpy(Mem.data() + Addr, &Value, 4u);
}

void SetupQuadTestRender(std::vector<uint8_t>& Mem) {
    using namespace Renderer::Backends::Gx2;
    auto WriteDesc = [&](uint32_t Addr, uint32_t ImgAddr, bool Depth) {
        WriteBe32Opt2(Mem, Addr + Renderer::Gx2::SurfaceOffset::Dim, 1u);
        WriteBe32Opt2(Mem, Addr + Renderer::Gx2::SurfaceOffset::Width, 32u);
        WriteBe32Opt2(Mem, Addr + Renderer::Gx2::SurfaceOffset::Height, 32u);
        WriteBe32Opt2(Mem, Addr + Renderer::Gx2::SurfaceOffset::Depth, 1u);
        WriteBe32Opt2(Mem, Addr + Renderer::Gx2::SurfaceOffset::MipLevels, 1u);
        WriteBe32Opt2(Mem, Addr + Renderer::Gx2::SurfaceOffset::Format,
                      Depth ? Renderer::Gx2::SurfaceFormat::FloatD24S8 : Renderer::Gx2::SurfaceFormat::UnormR8G8B8A8);
        WriteBe32Opt2(Mem, Addr + Renderer::Gx2::SurfaceOffset::Use, Depth ? 4u : 2u);
        WriteBe32Opt2(Mem, Addr + Renderer::Gx2::SurfaceOffset::ImageSize, 4096u);
        WriteBe32Opt2(Mem, Addr + Renderer::Gx2::SurfaceOffset::Image, ImgAddr);
        WriteBe32Opt2(Mem, Addr + Renderer::Gx2::SurfaceOffset::Pitch, 32u);
        WriteBe32Opt2(Mem,
                      Addr + (Depth ? Renderer::Gx2::DepthBufferOffset::ViewNumSlices
                                    : Renderer::Gx2::ColorBufferOffset::ViewNumSlices),
                      1u);
    };
    WriteDesc(0x1000u, 0x10000u, false);
    WriteDesc(0x1200u, 0x14000u, true);

    WriteLe32Opt2(Mem, 0x3000u, (1u << 15) | (1u << 13) | 60u);
    WriteLe32Opt2(Mem, 0x3004u, (0x28u << 23) | (1u << 21) | (3u << 9) | (2u << 6) | (1u << 3));
    WriteBe32Opt2(Mem, 0x200Cu, 1u);
    WriteBe32Opt2(Mem, 0x2040u, 1u);
    WriteBe32Opt2(Mem, 0x2044u, 1u);
    WriteBe32Opt2(Mem, 0x20D0u, 8u);
    WriteBe32Opt2(Mem, 0x20D4u, 0x3000u);
    WriteBe32Opt2(Mem, 0x2104u, 1u);

    WriteLe32Opt2(Mem, 0x5000u, 2u);
    WriteLe32Opt2(Mem, 0x5004u, (8u << 26) | (3u << 18));
    WriteLe32Opt2(Mem, 0x500Cu, (0x28u << 23) | (1u << 21) | (3u << 9) | (2u << 6) | (1u << 3));
    for (uint32_t C = 0u; C < 4u; ++C) {
        WriteLe32Opt2(Mem, 0x5010u + C * 8u, 128u | (C << 10) | (C == 3u ? 0x80000000u : 0u));
        WriteLe32Opt2(Mem, 0x5014u + C * 8u, (1u << 4) | (0x19u << 7) | (C << 29));
    }
    WriteBe32Opt2(Mem, 0x4000u, 1u);
    WriteBe32Opt2(Mem, 0x4004u, 2u);
    WriteBe32Opt2(Mem, 0x4094u, 0xFu);
    WriteBe32Opt2(Mem, 0x40A4u, 48u);
    WriteBe32Opt2(Mem, 0x40A8u, 0x5000u);

    const std::array<std::pair<uint32_t, uint32_t>, 6> Fetch{
        {{0u, 1u}, {4u, 0u}, {8u, 0u}, {12u, 0x813u}, {24u, 0x00010203u}, {28u, 3u}}};
    for (const auto [Off, Val] : Fetch) WriteBe32Opt2(Mem, 0x6100u + Off, Val);
    SaveFetchShader(0x6000u, 1u, 0x6100u, Mem.data());
    SetActiveFetchShader(0x6000u);
    for (uint32_t I = 0u; I < 16u; ++I) {
        float V = (I & 3u) == 3u ? 1.0f : 0.25f * float(I & 3u);
        uint32_t Bits = 0u;
        std::memcpy(&Bits, &V, 4u);
        WriteBe32Opt2(Mem, 0x8000u + I * 4u, Bits);
    }
    SetAttribBuffer(0u, 0x8000u, 64u, 16u);
    SetVertexShader(0x2000u, Mem.data());
    SetPixelShader(0x4000u, Mem.data());
    SetColorBuffer(0x1000u, Mem.data(), nullptr, 0u);
    SetDepthBuffer(0x1200u, Mem.data(), nullptr);
    SetTargetChannelMasks(0xFFFFFFFFu);
    SetViewport(0.f, 0.f, 32.f, 32.f, 0.f, 1.f);
    SetScissor(0u, 0u, 32u, 32u);
    SetPolygonControl(0u, false, false);
    SetBlendControl(false, 1u, 0u, 0u, 1u, 0u, 0u);
}

} // namespace Gx2VulkanOpt2TestsDetail

using namespace Gx2VulkanOpt2TestsDetail;

TEST_CASE("GPU streamout mirror resolves VBO subranges and ignores GPU_STREAM_OUT invalidation",
          "[renderer][vulkan][streamout]") {
    using namespace Renderer::Vulkan;
    using namespace Renderer::Backends::Gx2;
    using namespace Renderer::Backends::Gx2::Internal;

    if (!IsDeviceReady() && !InitDevice(nullptr, true)) SKIP("No Vulkan ICD available");
    InitRenderer();
    FinishCommands();

    std::vector<uint8_t> Mem(0x40000u, 0x11u);
    Buffer Src = CreateBuffer(256u, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, MemoryUse::Upload);
    REQUIRE(Src.Handle != VK_NULL_HANDLE);
    std::memset(Src.Memory.Mapped, 0x7Eu, 256u);
    FlushMappedMemory(Src.Memory, 0u, 256u);

    {
        CommandBatchScope Batch;
        VkCommandBuffer Cb = GetCommandBuffer();
        REQUIRE(Cb != VK_NULL_HANDLE);
        CopyStreamoutToGpuMirror(Cb, Mem.data(), 0x10000u, 256u, 0u, 128u, Src.Handle);
    }
    REQUIRE(FinishCommands());

    VkBuffer OutBuf = VK_NULL_HANDLE;
    VkDeviceSize OutOff = 999u;
    REQUIRE(TryResolveGpuStreamoutBuffer(Mem.data(), 0x10000u, 256u, OutBuf, OutOff));
    REQUIRE(OutBuf != VK_NULL_HANDLE);
    REQUIRE(OutOff == 0u);

    VkBuffer SubBuf = VK_NULL_HANDLE;
    VkDeviceSize SubOff = 0u;
    REQUIRE(TryResolveGpuStreamoutBuffer(Mem.data(), 0x10040u, 64u, SubBuf, SubOff));
    REQUIRE(SubBuf == OutBuf);
    REQUIRE(SubOff == 0x40u);

    // GX2 GPU_STREAM_OUT | GPU_ATTRIB (0x81) must preserve the GPU mirror.
    Invalidate(0x81u, 0x10000u, 256u);
    REQUIRE(TryResolveGpuStreamoutBuffer(Mem.data(), 0x10000u, 128u, OutBuf, OutOff));

    // GX2 CPU | GPU_ATTRIB (0x41) invalidates the mirror so updated guest bytes are read.
    Invalidate(0x41u, 0x10000u, 256u);
    REQUIRE_FALSE(TryResolveGpuStreamoutBuffer(Mem.data(), 0x10000u, 128u, OutBuf, OutOff));

    ShutdownGpuStreamoutMirrors();
    DestroyBuffer(Src);
    REQUIRE(GetValidationErrorCount() == 0u);
}

TEST_CASE("Texture content hash detects mutations on large compressed surfaces", "[renderer][vulkan][texture]") {
    using namespace Renderer::Backends::Gx2::Internal;
    std::vector<uint8_t> Mem(0x200000u, 0x22u);
    const uint32_t Desc = 0x1000u;
    WriteBe32Opt2(Mem, Desc + Renderer::Gx2::SurfaceOffset::Dim, 1u);
    WriteBe32Opt2(Mem, Desc + Renderer::Gx2::SurfaceOffset::Width, 1024u);
    WriteBe32Opt2(Mem, Desc + Renderer::Gx2::SurfaceOffset::Height, 1024u);
    WriteBe32Opt2(Mem, Desc + Renderer::Gx2::SurfaceOffset::MipLevels, 2u);
    WriteBe32Opt2(Mem, Desc + Renderer::Gx2::SurfaceOffset::Format, 0x33u);
    WriteBe32Opt2(Mem, Desc + Renderer::Gx2::SurfaceOffset::ImageSize, 0x100000u);
    WriteBe32Opt2(Mem, Desc + Renderer::Gx2::SurfaceOffset::Image, 0x20000u);
    WriteBe32Opt2(Mem, Desc + Renderer::Gx2::SurfaceOffset::MipmapSize, 0x40000u);
    WriteBe32Opt2(Mem, Desc + Renderer::Gx2::SurfaceOffset::Mipmaps, 0x120000u);

    uint64_t H0 = 0u, H1 = 0u;
    REQUIRE(TextureContentHash(Mem.data(), Mem.data() + Desc, H0));
    REQUIRE(TextureContentHash(Mem.data(), Mem.data() + Desc, H1));
    REQUIRE(H0 == H1);

    Mem[0x20000u] ^= 0xFFu;
    uint64_t H2 = 0u;
    REQUIRE(TextureContentHash(Mem.data(), Mem.data() + Desc, H2));
    REQUIRE(H2 != H0);
}

TEST_CASE("Quad DrawArrays caches static index slabs and continued draws emit zero errors",
          "[renderer][vulkan][draw]") {
    using namespace Renderer::Backends::Gx2;
    using namespace Renderer::Backends::Gx2::Internal;

    if (!Renderer::Vulkan::IsDeviceReady() && !Renderer::Vulkan::InitDevice(nullptr, true))
        SKIP("No Vulkan ICD available");
    InitRenderer();
    const bool PrevAsync = Renderer::Ui::GetDisplayConfig().AsyncShaderCompile.exchange(false);
    struct RestoreAsyncGuard {
        bool Prev;
        ~RestoreAsyncGuard() { Renderer::Ui::GetDisplayConfig().AsyncShaderCompile.store(Prev); }
    } RestoreAsync{PrevAsync};
    Renderer::Gx2::WriteWatchEndBatch();

    std::vector<uint8_t> Mem(0x40000u, 0u);
    SetupQuadTestRender(Mem);
    FinishRenderer();

    const uint64_t DrawsBefore = Counters().Draws;
    const std::array<uint32_t, 4> U0{1u, 2u, 3u, 4u};
    const std::array<uint32_t, 4> U1{5u, 6u, 7u, 8u};
    SetUniformWords(false, 0u, U0.data(), 4u);
    DrawArrays(0x13u, 4u, 0u, Mem.data(), 1u, 0u);
    SetUniformWords(false, 0u, U1.data(), 4u);
    DrawArrays(0x13u, 4u, 0u, Mem.data(), 1u, 0u);
    DrawArrays(0x13u, 4u, 0u, Mem.data(), 1u, 0u);
    EndRendering();

    REQUIRE(Counters().Draws == DrawsBefore + 3u);
    FinishRenderer();
    REQUIRE(Renderer::Vulkan::GetValidationErrorCount() == 0u);
}

TEST_CASE("Baked display list batches consecutive RegWrite ops and SetFetchShader without copies",
          "[runtime][gx2][displaylist]") {
    using namespace Runtime::Cafe::Gx2Detail;
    using namespace Renderer::Backends::Gx2;

    if (!Renderer::Vulkan::IsDeviceReady() && !Renderer::Vulkan::InitDevice(nullptr, true))
        SKIP("No Vulkan ICD available");
    Renderer::Backends::Gx2::InitRenderer();

    std::vector<uint8_t> Mem(0x20000u, 0u);
    CPUState Cpu{};
    Cpu.mem = Mem.data();
    Cpu.r[3] = 0x5000u;

    const auto DummyFetch = ShaderHotSetFetchShader();
    BakedHotCommands Hot{};
    Hot.SetFetchShader = DummyFetch;
    Hot.RegWrite = DisplayListRegWriteFn();

    std::vector<RecordedCommand> Cmds(3);
    Cmds[0].Fn = Hot.RegWrite;
    Cmds[0].R = {0xA205u, 0x280241u};
    Cmds[1].Fn = Hot.RegWrite;
    Cmds[1].R = {0xA200u, 0x49749717u};
    Cmds[2].Fn = Hot.SetFetchShader;
    Cmds[2].R = {0u};

    const SharedBaked Baked = BakeCommandList(Cmds, Hot, nullptr, nullptr, nullptr);
    REQUIRE(Baked->Ops.size() == 3u);
    REQUIRE(Baked->Ops[0].Kind == BakedOpKind::RegWrite);
    REQUIRE(Baked->Ops[1].Kind == BakedOpKind::RegWrite);
    REQUIRE(Baked->Ops[2].Kind == BakedOpKind::SetFetchShader);
    REQUIRE(Baked->CallPool.empty());

    REQUIRE(ReplayBakedList(&Cpu, *Baked, 1u));
    const auto& S = Internal::State();
    REQUIRE(S.Regs[0xA205u] == 0x280241u);
    REQUIRE(S.Regs[0xA200u] == 0x49749717u);
    REQUIRE(Renderer::Vulkan::GetValidationErrorCount() == 0u);
}

} // namespace SplatPortEngine::Tests
