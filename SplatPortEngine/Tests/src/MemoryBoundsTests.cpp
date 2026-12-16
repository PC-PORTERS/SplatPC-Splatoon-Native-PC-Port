#include "Backends/Vulkan/Gx2/GuestCachePrune.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkBufferSlab.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkSync.hpp"
#include "Cafe/CoreInit.hpp"
#include "Cafe/Gx2/Gx2DisplayListDetail.hpp"
#include "Core/Dispatch.hpp"
#include "Core/MemoryAccess.hpp"
#include "Core/MemoryArena.hpp"
#include "Gx2/Perf.hpp"
#include "Gx2/WriteWatch.hpp"
#include "MemoryLayout.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>
#include <vector>

namespace SplatPortEngine::Tests {

namespace MemTestDetail {
void DummyCmd(::CPUState* Cpu) {
    if (Cpu) ++Cpu->r[3];
}
void DummyDesc(::CPUState*, const uint8_t*) {}
} // namespace MemTestDetail

TEST_CASE("Display list store enforces resident caps and bounded archive generations", "[runtime][gx2][dl]") {
    using namespace Runtime::Cafe::Gx2Detail;

    ResetDisplayListStoreForTest();
    SetDisplayListLimitsForTest(4u, 8192u);
    SetArchiveGenerationLimitForTest(2048u);

    std::vector<uint8_t> Mem(0x20000u, 0u);
    constexpr uint32_t StagingBuf = 0x1000u;
    constexpr uint32_t CopyBuf = 0x8000u;
    constexpr uint32_t ColdCopyBuf = 0xC000u;

    auto MakeCmd = [](uint32_t Tag, size_t PayloadBytes) {
        auto Cmds = std::make_shared<std::vector<RecordedCommand>>(1);
        (*Cmds)[0].Fn = MemTestDetail::DummyCmd;
        (*Cmds)[0].R[0] = Tag;
        (*Cmds)[0].Descriptor.assign(PayloadBytes, static_cast<uint8_t>(Tag & 0xFFu));
        return Cmds;
    };

    const uint32_t CopiedId =
        PublishRecording(Mem.data(), StagingBuf, true, false, 0u, 0x1001ull, MakeCmd(1u, 32u), {});
    Runtime::Write32(Mem.data(), StagingBuf, DlTagNop);
    Runtime::Write32(Mem.data(), StagingBuf + 4u, DlTagMagic);
    Runtime::Write32(Mem.data(), StagingBuf + 8u, CopiedId);
    Runtime::Write32(Mem.data(), CopyBuf, DlTagNop);
    Runtime::Write32(Mem.data(), CopyBuf + 4u, DlTagMagic);
    Runtime::Write32(Mem.data(), CopyBuf + 8u, CopiedId);

    const uint32_t ColdId = PublishRecording(Mem.data(), StagingBuf, true, false, 0u, 0x1002ull, MakeCmd(2u, 64u), {});
    Runtime::Write32(Mem.data(), StagingBuf + 8u, ColdId);
    Runtime::Write32(Mem.data(), ColdCopyBuf, DlTagNop);
    Runtime::Write32(Mem.data(), ColdCopyBuf + 4u, DlTagMagic);
    Runtime::Write32(Mem.data(), ColdCopyBuf + 8u, ColdId);

    for (uint32_t I = 3u; I <= 10u; ++I) {
        const uint32_t NewId =
            PublishRecording(Mem.data(), StagingBuf, true, false, 0u, 0x1000ull + I, MakeCmd(I, 64u), {});
        Runtime::Write32(Mem.data(), StagingBuf + 8u, NewId);
    }

    REQUIRE(DisplayListResidentCount() <= 4u);
    REQUIRE(DisplayListResidentBytes() <= 8192u);

    SharedCommands FoundCmds;
    SharedBaked FoundBaked;
    REQUIRE(FindRecordedList(Mem.data(), CopyBuf, 32u, FoundCmds, FoundBaked));
    REQUIRE(FoundCmds != nullptr);
    REQUIRE((*FoundCmds)[0].R[0] == 1u);

    // Push past 2 archive generations (~2KB each) to verify bounded archive discards oldest un-restored cold entries
    // while active restored CopyBuf remains resident.
    for (uint32_t I = 11u; I <= 64u; ++I) {
        const uint32_t NewId =
            PublishRecording(Mem.data(), StagingBuf, true, false, 0u, 0x1000ull + I, MakeCmd(I, 64u), {});
        Runtime::Write32(Mem.data(), StagingBuf + 8u, NewId);
    }
    REQUIRE(FindRecordedList(Mem.data(), CopyBuf, 32u, FoundCmds, FoundBaked));
    SharedCommands ExpiredCmds;
    SharedBaked ExpiredBaked;
    REQUIRE_FALSE(FindRecordedList(Mem.data(), ColdCopyBuf, 32u, ExpiredCmds, ExpiredBaked));

    ResetDisplayListStoreForTest();
    SetDisplayListLimitsForTest(0u, 0u);
}

TEST_CASE("Snapshot reuse succeeds from baked CallPool without keeping duplicate Commands", "[runtime][gx2][dl]") {
    using namespace Runtime::Cafe::Gx2Detail;

    ResetDisplayListStoreForTest();
    std::vector<uint8_t> Mem(0x10000u, 0u);
    constexpr uint32_t SnapBuf = 0x2000u;
    const std::vector<uint8_t> Bytes = {0xAAu, 0xBBu, 0xCCu, 0xDDu};

    auto Baked = std::make_shared<BakedList>();
    Baked->Ops.push_back(BakedOp{BakedOpKind::Descriptor, 0u, 0u, 0u});
    RecordedCommand Cmd;
    Cmd.DescFn = MemTestDetail::DummyDesc;
    Cmd.Descriptor = Bytes;
    Baked->CallPool.push_back(std::move(Cmd));

    const uint64_t Hash = HashSnapshot(Bytes);
    const uint32_t Id = PublishRecording(Mem.data(), SnapBuf, true, false, 0u, 0ull, {}, std::move(Baked));
    RememberSnapshotEntry(SnapBuf, MemTestDetail::DummyDesc, Hash, Id);

    uint32_t OutSize = 0u;
    REQUIRE(TryReuseSnapshot(Mem.data(), SnapBuf, 0x100u, MemTestDetail::DummyDesc, Bytes, Hash, OutSize));
    REQUIRE(OutSize == 32u);
    REQUIRE(Runtime::Read32(Mem.data(), SnapBuf + 8u) == Id);

    ResetDisplayListStoreForTest();
}

TEST_CASE("Lazy dispatch table and virgin guest heap zeroing work cleanly", "[runtime][memory]") {
    using namespace Runtime;

    HostFunc* Table = AllocateDispatchTable(DispatchEntries);
    REQUIRE(Table != nullptr);
    REQUIRE(Table[0x02000100u >> 2] == nullptr);

    CPUState Cpu{};
    Cpu.dispatch_table = Table;
    Cpu.dispatch_size = DispatchEntries;
    RegisterFunc(&Cpu, 0x02000100u, &MemTestDetail::DummyCmd);
    Cpu.r[3] = 10u;
    Dispatch(&Cpu, 0x02000100u);
    REQUIRE(Cpu.r[3] == 11u);
    FreeDispatchTable(Table, DispatchEntries);

    const size_t ArenaSize = size_t(Common::MemoryLayout::ArenaEnd);
    uint8_t* Arena = AllocateGuestArena(ArenaSize);
    REQUIRE(Arena != nullptr);
    Cafe::CoreInitMemoryInit(Arena, true);
    const uint32_t A = Cafe::CoreInitAllocSystemBlock(0x2000u);
    const uint32_t B = Cafe::CoreInitAllocSystemBlock(0x2000u);
    REQUIRE(A >= Common::MemoryLayout::ApplicationHeapBase);
    REQUIRE(B >= A + 0x2000u);
    REQUIRE(Arena[A] == 0u);
    REQUIRE(Arena[B + 0x1FFFu] == 0u);
    Cafe::CoreInitMemoryInit(nullptr, false);
    FreeGuestArena(Arena, ArenaSize);
}

TEST_CASE("Vulkan vertex cache evicts stale slab allocations after epoch advances", "[renderer][vulkan][cache]") {
    using namespace Renderer::Backends::Gx2;
    using namespace Renderer::Backends::Gx2::Internal;
    namespace Vk = Renderer::Vulkan;

    if (!Vk::IsDeviceReady() && !Vk::InitDevice(nullptr, true)) SKIP("No Vulkan ICD available");
    InitRenderer();
    ResetVertexBufferCache();
    REQUIRE(Vk::FinishCommands());

    std::vector<uint8_t> Guest(0x80000u, 0x5Au);
    const uint64_t BaseEpoch = Renderer::Gx2::FrameEpoch.load(std::memory_order_relaxed);
    for (uint32_t I = 0u; I < 2060u; ++I) {
        const auto Slice =
            CachedVertexBufferSlice(Guest.data(), 0x100u + I * 64u, 64u, Renderer::Gx2::WriteUntracked, 16u);
        REQUIRE(Slice.Buffer != VK_NULL_HANDLE);
    }
    REQUIRE(Vk::GetBufferSlabAllocatedBytes() > 0u);

    Renderer::Gx2::FrameEpoch.store(BaseEpoch + GuestCacheStaleEpochs + 200u, std::memory_order_relaxed);
    const auto Trigger = CachedVertexBufferSlice(Guest.data(), 0x70000u, 64u, Renderer::Gx2::WriteUntracked, 16u);
    REQUIRE(Trigger.Buffer != VK_NULL_HANDLE);
    REQUIRE(Vk::GetCommandBuffer() != VK_NULL_HANDLE);
    REQUIRE(Vk::FinishCommands());

    // All 2060 stale 80B+ slabs were evicted; only the 1 new entry (~80-96B aligned) remains allocated.
    REQUIRE(Vk::GetBufferSlabAllocatedBytes() <= 256u);
    REQUIRE(Vk::GetValidationErrorCount() == 0u);
    ResetVertexBufferCache();
    REQUIRE(Vk::GetCommandBuffer() != VK_NULL_HANDLE);
    REQUIRE(Vk::FinishCommands());
    Renderer::Gx2::FrameEpoch.store(BaseEpoch, std::memory_order_relaxed);
}

} // namespace SplatPortEngine::Tests
