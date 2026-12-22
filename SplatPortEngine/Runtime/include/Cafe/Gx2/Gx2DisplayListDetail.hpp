#pragma once

#include "Cafe/Gx2/Gx2Detail.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

inline constexpr uint32_t DlTagNop = 0xC0011000u;
inline constexpr uint32_t DlTagMagic = 0x5242444Cu; // 'RBDL'

enum class BakedOpKind : uint8_t {
    Generic = 0,
    Descriptor,
    DrawIndexedEx,
    DrawIndexedEx2,
    DrawEx,
    UniformWords,
    SetAttribBuffer,
    SetUniformBlock,
    SetShader,
    SetFetchShader,
    SetSampler,
    SetTexture,
    RegWrite,
    CallDisplayList
};

struct RecordedCommand {
    CommandFn Fn{nullptr};
    DescriptorFn DescFn{nullptr};
    std::array<uint32_t, 8> R{};
    std::array<double, 8> F{};
    std::vector<uint32_t> Words;
    std::vector<uint8_t> Descriptor;
};

struct BakedOp {
    BakedOpKind Kind{BakedOpKind::Generic};
    uint8_t IsPixel{0};
    uint16_t WordCount{0};
    uint32_t Arg0{0};
    uint32_t Arg1{0};
    uint32_t Arg2{0};
    uint32_t Arg3{0};
    uint32_t Arg4{0};
    uint32_t Arg5{0};
    uint32_t Arg6{0};
};

struct BakedList {
    mutable std::atomic<uint8_t> Touched{0};
    mutable std::atomic<uint32_t> LastExecAddr{0};
    std::vector<BakedOp> Ops;
    std::vector<RecordedCommand> CallPool;
    std::vector<uint32_t> WordPool;
    std::vector<uint8_t> DescPool;
};

inline void MarkBakedTouched(const BakedList& Baked, uint32_t ExecAddr) {
    if (!Baked.Touched.load(std::memory_order_relaxed)) Baked.Touched.store(1u, std::memory_order_relaxed);
    if (ExecAddr && Baked.LastExecAddr.load(std::memory_order_relaxed) != ExecAddr)
        Baked.LastExecAddr.store(ExecAddr, std::memory_order_relaxed);
}

using SharedCommands = std::shared_ptr<const std::vector<RecordedCommand>>;
using SharedBaked = std::shared_ptr<const BakedList>;

uint64_t HashCommands(const std::vector<RecordedCommand>& Commands);
bool EqualCommands(const std::vector<RecordedCommand>& A, const std::vector<RecordedCommand>& B);
uint64_t HashSnapshot(std::span<const uint8_t> Bytes);

SharedBaked BakeCommandList(const std::vector<RecordedCommand>& Commands, const BakedHotCommands& Hot,
                            CommandFn DrawIndexed, CommandFn DrawIndexed2, CommandFn DrawEx);

uint64_t ArchiveCommands(const std::vector<RecordedCommand>& Commands, bool ExecutedAtOrigin = false,
                         bool StillAtOrigin = false, bool StagingOrigin = false);
SharedCommands RestoreArchivedCommands(uint64_t Offset, const char** OutReason = nullptr);
uint64_t ArchiveBaked(const BakedList& Baked, bool ExecutedAtOrigin = false, bool StillAtOrigin = false,
                      bool StagingOrigin = false);
SharedBaked RestoreArchivedBaked(uint64_t Offset, const char** OutReason = nullptr);
uint64_t NotArchivedOffset();
bool IsArchiveTokenLive(uint64_t Token);
bool IsArchiveTokenPinned(uint64_t Token);
bool IsArchiveTokenCurrentGen(uint64_t Token);
struct ArchiveTokenStatus {
    uint32_t Tier{0};
    uint64_t Gen{0};
    uint64_t MinLiveGen{0};
    uint64_t LatestGen{0};
    uint64_t Offset{0};
};
ArchiveTokenStatus InspectArchiveToken(uint64_t Token);
void SetArchiveGenerationLimitForTest(size_t MaxGenBytes);

enum class DisplayListCallTarget : uint8_t { NotFound = 0, Baked, Commands };

bool FindRecordedList(uint8_t* Mem, uint32_t ListAddr, uint32_t Size, SharedCommands& OutCmds, SharedBaked& OutBaked);
DisplayListCallTarget ResolveDisplayListCall(uint8_t* Mem, uint32_t ListAddr, uint32_t Size, SharedCommands& OutCmds,
                                             SharedBaked& OutBaked);
const BakedList* FindBakedListFast(uint8_t* Mem, uint32_t ListAddr, uint32_t Size, SharedBaked& OutKeepAlive);
void ExecuteDisplayListCall(CPUState* Cpu, uint32_t ListAddr, uint32_t Size, unsigned Depth);
CPUState& ScratchReplayCpu(uint8_t* Mem, uint32_t Lr);
uint32_t FindRecordedListId(uint8_t* Mem, uint32_t ListAddr, uint32_t Size);
bool TryReuseEmpty(uint32_t& OutId);
bool TryReuseContent(uint64_t Hash, SharedCommands& OutCmds, uint32_t& OutId);
bool TryReuseSnapshot(uint8_t* Mem, uint32_t Buffer, uint32_t Capacity, DescriptorFn Fn,
                      std::span<const uint8_t> Snapshot, uint64_t Hash, uint32_t& OutSize);
void RememberSnapshotEntry(uint32_t Buffer, DescriptorFn Fn, uint64_t Hash, uint32_t Id);
uint32_t PublishRecording(uint8_t* Mem, uint32_t Buffer, bool Tagged, bool Reuse, uint32_t ReuseId, uint64_t Hash,
                          SharedCommands Commands, SharedBaked Baked);
void SetDisplayListLimitsForTest(size_t MaxEntries, size_t MaxBytes);
void ResetDisplayListStoreForTest();
size_t DisplayListResidentBytes();
size_t DisplayListResidentCount();
SharedBaked RebakeRecordedCommands(const std::vector<RecordedCommand>& Commands);

void PushRecordedCommand(RecordedCommand&& Command, uint8_t* Mem, uint32_t Lr);
void RegisterDisplayListPatch(CPUState* Cpu);
void SetListCallFunctions(CommandFn CallList, CommandFn DirectCallList);
bool IsListCallFunction(CommandFn Fn);
bool ReplayBakedList(CPUState* Cpu, const BakedList& Baked, unsigned Depth);
void ExecuteRecordedCommand(CPUState* Cpu, const RecordedCommand& Command);
void ScanAndStoreListQueries(uint32_t Id, const std::vector<RecordedCommand>& Commands);
void RemoveListQueries(uint32_t Id);
void MaybeCountListQueries(uint8_t* Mem, CommandFn Fn, uint32_t List, uint32_t Size);
void BeginOpenDisplayList(CPUState* Cpu);
void EndOpenDisplayList(CPUState* Cpu);
void SetPrivateDisplayListBuilder(bool Enable);

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail
