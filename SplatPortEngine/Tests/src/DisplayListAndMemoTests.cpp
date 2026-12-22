#include "Backends/Vulkan/Gx2/GuestCachePrune.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkSync.hpp"
#include "Cafe/Gx2/Gx2DisplayListDetail.hpp"
#include "Core/MemoryAccess.hpp"
#include "Gx2/Perf.hpp"
#include "Gx2/WriteWatch.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>
#include <vector>

namespace SplatPortEngine::Tests {

TEST_CASE("Baked archive preserves empty and StillAtOrigin lists without rotating static archive",
          "[runtime][gx2][dl]") {
    using namespace Runtime::Cafe::Gx2Detail;

    ResetDisplayListStoreForTest();
    SetDisplayListLimitsForTest(4u, 64ull << 20);
    SetArchiveGenerationLimitForTest(512u);

    std::vector<uint8_t> Mem(0x40000u, 0u);
    auto TagAt = [&](uint32_t Addr, uint32_t Id) {
        Runtime::Write32(Mem.data(), Addr, DlTagNop);
        Runtime::Write32(Mem.data(), Addr + 4u, DlTagMagic);
        Runtime::Write32(Mem.data(), Addr + 8u, Id);
    };

    auto EmptyBaked = std::make_shared<BakedList>();
    const uint32_t EmptyId = PublishRecording(Mem.data(), 0x1000u, true, false, 0u, 0ull, {}, EmptyBaked);
    TagAt(0x1000u, EmptyId);
    uint32_t ReusedEmpty = UINT32_MAX;
    REQUIRE(TryReuseEmpty(ReusedEmpty));
    REQUIRE(ReusedEmpty == EmptyId);

    constexpr uint32_t CopiedAddr = 0x18000u;
    auto CopiedBaked = std::make_shared<BakedList>();
    CopiedBaked->Ops.push_back(BakedOp{BakedOpKind::SetShader, 1u, 0u, 0x12345678u});
    const uint32_t CopiedId = PublishRecording(Mem.data(), 0x2000u, true, false, 0u, 0ull, {}, CopiedBaked);
    TagAt(CopiedAddr, CopiedId);
    Runtime::Write32(Mem.data(), 0x2000u + 8u, CopiedId + 99u); // Overwrite staging buffer -> !StillAtOrigin

    // Publishing 12 StillAtOrigin Baked lists at separate buffers must drop Commands without flooding StaticTier.
    for (uint32_t I = 0u; I < 12u; ++I) {
        const uint32_t Buf = 0x3000u + I * 0x100u;
        auto Baked = std::make_shared<BakedList>();
        for (uint32_t K = 0u; K < 8u; ++K) Baked->Ops.push_back(BakedOp{BakedOpKind::SetShader, 0u, 0u, K + I});
        auto Cmds = std::make_shared<std::vector<RecordedCommand>>(2);
        const uint32_t LiveId = PublishRecording(Mem.data(), Buf, true, false, 0u, 0x2000ull + I, Cmds, Baked);
        TagAt(Buf, LiveId);
    }

    // Churning transient SetUniformBlock-only lists past TransientTier's 2x512B cap must NOT rotate StaticTier.
    for (uint32_t I = 0u; I < 40u; ++I) {
        auto TransBaked = std::make_shared<BakedList>();
        for (uint32_t K = 0u; K < 6u; ++K) {
            TransBaked->Ops.push_back(BakedOp{BakedOpKind::SetUniformBlock, 0u, 0u, K, 0x1000u + I, 64u});
        }
        const uint32_t Tid = PublishRecording(Mem.data(), 0x8000u, true, false, 0u, 0ull, {}, TransBaked);
        TagAt(0x8000u, Tid);
    }

    SharedCommands FoundCmds;
    SharedBaked FoundBaked;
    REQUIRE(FindRecordedList(Mem.data(), CopiedAddr, 32u, FoundCmds, FoundBaked));
    REQUIRE(FoundBaked != nullptr);
    REQUIRE(FoundBaked->Ops.size() == 1u);
    REQUIRE(FoundBaked->Ops[0].Arg0 == 0x12345678u);

    // Restored list re-archives cleanly into a live generation even if StaticTier later rotates past gen 0.
    SetDisplayListLimitsForTest(4u, 2048u);
    for (uint32_t I = 0u; I < 20u; ++I) {
        auto StBaked = std::make_shared<BakedList>();
        for (uint32_t K = 0u; K < 6u; ++K) StBaked->Ops.push_back(BakedOp{BakedOpKind::SetShader, 1u, 0u, K + I});
        const uint32_t Sid = PublishRecording(Mem.data(), 0x9000u, true, false, 0u, 0ull, {}, StBaked);
        TagAt(0x9000u, Sid);
    }
    REQUIRE(FindRecordedList(Mem.data(), CopiedAddr, 32u, FoundCmds, FoundBaked));
    REQUIRE(FoundBaked != nullptr);
    REQUIRE(FoundBaked->Ops[0].Arg0 == 0x12345678u);

    // Copied per-frame lists executed at a ring address and then overwritten must route to Dynamic, not Static.
    constexpr uint32_t PermCopyAddr = 0x1A000u;
    auto PermStaticBaked = std::make_shared<BakedList>();
    PermStaticBaked->Ops.push_back(BakedOp{BakedOpKind::SetShader, 0u, 0u, 0xDEADBEEFu});
    const uint32_t PermId = PublishRecording(Mem.data(), 0xA000u, true, false, 0u, 0ull, {}, PermStaticBaked);
    TagAt(PermCopyAddr, PermId);
    Runtime::Write32(Mem.data(), 0xA000u + 8u, PermId + 55u);
    for (uint32_t I = 0u; I < 30u; ++I) {
        auto RingBaked = std::make_shared<BakedList>();
        for (uint32_t K = 0u; K < 12u; ++K) RingBaked->Ops.push_back(BakedOp{BakedOpKind::SetShader, 0u, 0u, K + I});
        const uint32_t Rid = PublishRecording(Mem.data(), 0xB000u, true, false, 0u, 0ull, {}, RingBaked);
        TagAt(0xC000u, Rid);
        SharedBaked RingKeep;
        REQUIRE(FindBakedListFast(Mem.data(), 0xC000u, 32u, RingKeep) == RingBaked.get());
        Runtime::Write32(Mem.data(), 0xB000u + 8u, Rid + 11u);
        Runtime::Write32(Mem.data(), 0xC000u + 8u, Rid + 22u);
    }
    REQUIRE(FindRecordedList(Mem.data(), PermCopyAddr, 32u, FoundCmds, FoundBaked));
    REQUIRE(FoundBaked != nullptr);
    REQUIRE(FoundBaked->Ops[0].Arg0 == 0xDEADBEEFu);

    // Reused staging buffer lists must survive advancing-address Static churn past gen=2.
    constexpr uint32_t StagingCopyAddr = 0x1C000u;
    REQUIRE(PublishRecording(Mem.data(), 0xD000u, true, false, 0u, 0ull, {}, PermStaticBaked) != UINT32_MAX);
    auto StagedBaked = std::make_shared<BakedList>();
    StagedBaked->Ops.push_back(BakedOp{BakedOpKind::SetShader, 0u, 0u, 0xCAFE1234u});
    const uint32_t StagedId = PublishRecording(Mem.data(), 0xD000u, true, false, 0u, 0ull, {}, StagedBaked);
    TagAt(StagingCopyAddr, StagedId);
    Runtime::Write32(Mem.data(), 0xD000u + 8u, StagedId + 99u);
    for (uint32_t I = 0u; I < 64u; ++I) {
        auto Churn = std::make_shared<BakedList>();
        for (uint32_t K = 0u; K < 120u; ++K)
            Churn->Ops.push_back(BakedOp{BakedOpKind::SetShader, 0u, 0u, (K + I * 97u) * 0x9E3779B1u});
        const uint32_t Addr = 0x10000u + (I & 31u) * 0x100u;
        const uint32_t Cid = PublishRecording(Mem.data(), Addr, true, false, 0u, 0ull, {}, Churn);
        Runtime::Write32(Mem.data(), Addr + 8u, Cid + 1u);
    }
    REQUIRE(FindRecordedList(Mem.data(), StagingCopyAddr, 32u, FoundCmds, FoundBaked));
    REQUIRE(FoundBaked != nullptr);
    REQUIRE(FoundBaked->Ops[0].Arg0 == 0xCAFE1234u);

    ResetDisplayListStoreForTest();
    SetDisplayListLimitsForTest(0u, 0u);
}

TEST_CASE("TLS Baked cache hits preserve StillAtOrigin lists and PinnedOrigin survives Static and snapshot churn",
          "[runtime][gx2][dl]") {
    using namespace Runtime::Cafe::Gx2Detail;

    ResetDisplayListStoreForTest();
    SetDisplayListLimitsForTest(4u, 64u << 10);
    SetArchiveGenerationLimitForTest(65536u);

    std::vector<uint8_t> Mem(0x80000u, 0u);
    auto TagAt = [&](uint32_t Addr, uint32_t Id) {
        Runtime::Write32(Mem.data(), Addr, DlTagNop);
        Runtime::Write32(Mem.data(), Addr + 4u, DlTagMagic);
        Runtime::Write32(Mem.data(), Addr + 8u, Id);
    };

    // Hot StillAtOrigin entry queried repeatedly through FindBakedListFast (TLS TaggedCache hit).
    auto HotBaked = std::make_shared<BakedList>();
    for (uint32_t K = 0u; K < 12u; ++K) HotBaked->Ops.push_back(BakedOp{BakedOpKind::SetShader, 0u, 0u, 0xA000u + K});
    const uint32_t HotId = PublishRecording(Mem.data(), 0x1000u, true, false, 0u, 0ull, {}, HotBaked);
    TagAt(0x1000u, HotId);

    // Cold StillAtOrigin entry (~15 KB) left untouched -> evicted to PinnedOrigin once Snap + St push > 64 KB.
    auto ColdBaked = std::make_shared<BakedList>();
    for (uint32_t K = 0u; K < 450u; ++K) ColdBaked->Ops.push_back(BakedOp{BakedOpKind::SetShader, 1u, 0u, 0xB000u + K});
    const uint32_t ColdId = PublishRecording(Mem.data(), 0x2000u, true, false, 0u, 0ull, {}, ColdBaked);
    TagAt(0x2000u, ColdId);

    // Copied staging list executed via FindBakedListFast at CopiedAddr before staging tag is overwritten.
    constexpr uint32_t CopiedAddr = 0x30000u;
    auto CopiedBaked = std::make_shared<BakedList>();
    CopiedBaked->Ops.push_back(BakedOp{BakedOpKind::SetShader, 1u, 0u, 0xCAFEBABEu});
    const uint32_t CopiedId = PublishRecording(Mem.data(), 0x3000u, true, false, 0u, 0ull, {}, CopiedBaked);
    TagAt(CopiedAddr, CopiedId);
    SharedBaked Keep;
    REQUIRE(FindBakedListFast(Mem.data(), 0x1000u, 32u, Keep) == HotBaked.get());
    REQUIRE(FindBakedListFast(Mem.data(), CopiedAddr, 32u, Keep) == CopiedBaked.get());
    Runtime::Write32(Mem.data(), 0x3000u + 8u, CopiedId + 77u);

    // Flood 40 KB Descriptor context snapshots + Static non-origin lists well past gen=2.
    for (uint32_t I = 0u; I < 96u; ++I) {
        auto SnapBaked = std::make_shared<BakedList>();
        RecordedCommand DescCmd;
        DescCmd.Descriptor.assign(0x9800u, static_cast<uint8_t>(I));
        SnapBaked->CallPool.push_back(std::move(DescCmd));
        SnapBaked->Ops.push_back(BakedOp{BakedOpKind::Descriptor, 0u, 0u, 0u});
        const uint32_t SnapId = PublishRecording(Mem.data(), 0x4000u, true, false, 0u, 0ull, {}, SnapBaked);
        TagAt(0x4000u, SnapId);
        REQUIRE(FindBakedListFast(Mem.data(), 0x1000u, 32u, Keep) == HotBaked.get());
        REQUIRE(FindBakedListFast(Mem.data(), CopiedAddr, 32u, Keep) == CopiedBaked.get());

        auto StaticBaked = std::make_shared<BakedList>();
        for (uint32_t K = 0u; K < 450u; ++K)
            StaticBaked->Ops.push_back(BakedOp{BakedOpKind::SetShader, 0u, 0u, (K + I * 131u) * 0x9E3779B1u});
        const uint32_t StId = PublishRecording(Mem.data(), 0x5000u, true, false, 0u, 0ull, {}, StaticBaked);
        TagAt(0x5000u, StId);
        REQUIRE(FindBakedListFast(Mem.data(), 0x1000u, 32u, Keep) == HotBaked.get());
        REQUIRE(FindBakedListFast(Mem.data(), CopiedAddr, 32u, Keep) == CopiedBaked.get());
    }

    // Both HotId (in RAM) and ColdId (in PinnedOrigin archive) and CopiedId (promoted) must remain intact.
    SharedCommands DummyCmds;
    SharedBaked OutBaked;
    REQUIRE(FindBakedListFast(Mem.data(), 0x1000u, 32u, Keep) == HotBaked.get());
    REQUIRE(FindBakedListFast(Mem.data(), CopiedAddr, 32u, Keep) == CopiedBaked.get());
    REQUIRE(FindRecordedList(Mem.data(), 0x2000u, 32u, DummyCmds, OutBaked));
    REQUIRE(OutBaked != nullptr);
    REQUIRE(OutBaked->Ops.size() == 450u);
    REQUIRE(OutBaked->Ops[0].Arg0 == 0xB000u);

    ResetDisplayListStoreForTest();
    SetDisplayListLimitsForTest(0u, 0u);
}

TEST_CASE("Display list archive promotes overwritten tagged buffers and retires expired tokens", "[runtime][gx2][dl]") {
    using namespace Runtime::Cafe::Gx2Detail;

    ResetDisplayListStoreForTest();
    SetDisplayListLimitsForTest(2u, 2048u);
    SetArchiveGenerationLimitForTest(512u);

    std::vector<uint8_t> Mem(0x80000u, 0u);
    auto TagAt = [&](uint32_t Addr, uint32_t Id) {
        Runtime::Write32(Mem.data(), Addr, DlTagNop);
        Runtime::Write32(Mem.data(), Addr + 4u, DlTagMagic);
        Runtime::Write32(Mem.data(), Addr + 8u, Id);
    };

    // First use of staging buffer 0x2000 copied to 0x30000 before being overwritten by another tagged list.
    auto FirstBaked = std::make_shared<BakedList>();
    for (uint32_t K = 0u; K < 12u; ++K) FirstBaked->Ops.push_back(BakedOp{BakedOpKind::SetShader, 0u, 0u, 0xF00Du + K});
    const uint32_t FirstId = PublishRecording(Mem.data(), 0x2000u, true, false, 0u, 0ull, {}, FirstBaked);
    TagAt(0x30000u, FirstId);

    // Overwrite 0x2000 immediately with a second tagged list (marks FirstId as StagingOrigin on first reuse).
    auto OverwriteBaked = std::make_shared<BakedList>();
    OverwriteBaked->Ops.push_back(BakedOp{BakedOpKind::SetShader, 1u, 0u, 0xBEEFu});
    const uint32_t SecondId = PublishRecording(Mem.data(), 0x2000u, true, false, 0u, 0ull, {}, OverwriteBaked);
    TagAt(0x2000u, SecondId);

    // Flood unique non-reused Static addresses past 4x256B rotations; FirstId must survive in Staging.
    for (uint32_t I = 0u; I < 32u; ++I) {
        auto StaticChurn = std::make_shared<BakedList>();
        for (uint32_t K = 0u; K < 24u; ++K) {
            StaticChurn->Ops.push_back(BakedOp{BakedOpKind::SetShader, 0u, 0u, (K + I * 53u) * 0x9E3779B1u});
        }
        const uint32_t Addr = 0x10000u + I * 0x100u;
        const uint32_t Cid = PublishRecording(Mem.data(), Addr, true, false, 0u, 0ull, {}, StaticChurn);
        Runtime::Write32(Mem.data(), Addr + 8u, Cid + 1u);
    }

    SharedCommands Cmds;
    SharedBaked OutBaked;
    REQUIRE(FindRecordedList(Mem.data(), 0x30000u, 32u, Cmds, OutBaked));
    REQUIRE(OutBaked != nullptr);
    REQUIRE(OutBaked->Ops.size() == 12u);
    REQUIRE(OutBaked->Ops[0].Arg0 == 0xF00Du);

    // Verify 4-slot rolling retention and expired_gen diagnostics.
    const uint64_t ExpiredToken = ArchiveBaked(*FirstBaked, false, false, false);
    REQUIRE(ExpiredToken != NotArchivedOffset());
    for (uint32_t I = 0u; I < 20u; ++I) {
        auto Churn = std::make_shared<BakedList>();
        for (uint32_t K = 0u; K < 24u; ++K) {
            Churn->Ops.push_back(BakedOp{BakedOpKind::SetShader, 0u, 0u, (K + I * 97u) * 0x85EBCA6Bu});
        }
        REQUIRE(ArchiveBaked(*Churn, false, false, false) != NotArchivedOffset());
    }
    const char* Reason = nullptr;
    REQUIRE(RestoreArchivedBaked(ExpiredToken, &Reason) == nullptr);
    REQUIRE(Reason != nullptr);
    REQUIRE(std::string(Reason) == "expired_gen");

    ResetDisplayListStoreForTest();
    SetDisplayListLimitsForTest(0u, 0u);
}

TEST_CASE("Vulkan vertex cache preserves touched slices and invalidates fast memo generation on prune",
          "[renderer][vulkan][cache]") {
    using namespace Renderer::Backends::Gx2;
    using namespace Renderer::Backends::Gx2::Internal;
    namespace Vk = Renderer::Vulkan;

    if (!Vk::IsDeviceReady() && !Vk::InitDevice(nullptr, true)) SKIP("No Vulkan ICD available");
    InitRenderer();
    ResetVertexBufferCache();
    REQUIRE(Vk::FinishCommands());

    std::vector<uint8_t> Guest(0x80000u, 0x3Cu);
    const uint64_t BaseEpoch = Renderer::Gx2::FrameEpoch.load(std::memory_order_relaxed);
    const auto KeepSlice = CachedVertexBufferSlice(Guest.data(), 0x100u, 64u, Renderer::Gx2::WriteUntracked, 16u);
    for (uint32_t I = 1u; I < 2060u; ++I) {
        const auto S = CachedVertexBufferSlice(Guest.data(), 0x100u + I * 64u, 64u, Renderer::Gx2::WriteUntracked, 16u);
        REQUIRE(S.Buffer != VK_NULL_HANDLE);
    }
    const uint64_t LaterEpoch = BaseEpoch + GuestCacheStaleEpochs + 200u;
    TouchVertexBufferSlice(Guest.data(), 0x100u, 64u, LaterEpoch, Vk::GetRecordingSerial());

    const uint64_t GenBefore = State().VertexInvalidationGen;
    Renderer::Gx2::FrameEpoch.store(LaterEpoch, std::memory_order_relaxed);
    const auto Trigger = CachedVertexBufferSlice(Guest.data(), 0x70000u, 64u, Renderer::Gx2::WriteUntracked, 16u);
    REQUIRE(Trigger.Buffer != VK_NULL_HANDLE);
    REQUIRE(State().VertexInvalidationGen > GenBefore);
    const auto After = CachedVertexBufferSlice(Guest.data(), 0x100u, 64u, Renderer::Gx2::WriteUntracked, 16u);
    REQUIRE(After.Buffer == KeepSlice.Buffer);
    REQUIRE(After.Offset == KeepSlice.Offset);
    REQUIRE(Vk::GetCommandBuffer() != VK_NULL_HANDLE);
    REQUIRE(Vk::FinishCommands());
    ResetVertexBufferCache();
    REQUIRE(Vk::GetCommandBuffer() != VK_NULL_HANDLE);
    REQUIRE(Vk::FinishCommands());
    Renderer::Gx2::FrameEpoch.store(BaseEpoch, std::memory_order_relaxed);
}

} // namespace SplatPortEngine::Tests
