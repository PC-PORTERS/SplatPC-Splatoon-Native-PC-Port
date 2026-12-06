#include "Addresses/Gx2Addrs.hpp"
#include "Cafe/Gx2/Gx2DisplayListDetail.hpp"
#include "Core/BenchmarkInput.hpp"
#include "Core/MemoryAccess.hpp"
#include "Gx2/Pm4State.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <iterator>
#include <memory>
#include <mutex>
#include <vector>

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

struct OpenListBuilder {
    bool Active{false};
    uint32_t Buffer{0};
    uint32_t Capacity{0};
    std::vector<RecordedCommand> Commands;
};

static std::array<OpenListBuilder, 4> OpenBuilders{};
static std::array<std::mutex, 4> OpenMutexes{};
static std::array<std::atomic<bool>, 4> OpenActiveFlags{};
static thread_local bool TlsStreamReplay = false;
static thread_local bool TlsPrivateBuilder = false;

static CommandFn DrawIndexedFn = nullptr;
static CommandFn DrawIndexed2Fn = nullptr;
static CommandFn DrawExFn = nullptr;
static BakedHotCommands HotCommands{};

static unsigned BuilderSlot() {
    return TlsPrivateBuilder ? 3u : (CurrentCore() % 3u);
}

void SetPrivateDisplayListBuilder(bool Enable) {
    TlsPrivateBuilder = Enable;
}

struct StreamCommand final : Renderer::Gx2::AsyncWork {
    RecordedCommand Cmd;
    uint8_t* Mem;
    uint32_t Lr;
    StreamCommand(RecordedCommand&& C, uint8_t* M, uint32_t L) : Cmd(std::move(C)), Mem(M), Lr(L) {}
    void Run() override {
        CPUState& Call = ScratchReplayCpu(Mem, Lr);
        TlsStreamReplay = true;
        ExecuteRecordedCommand(&Call, Cmd);
        TlsStreamReplay = false;
    }
};

struct ListCallWork final : Renderer::Gx2::AsyncWork {
    SharedCommands Commands;
    SharedBaked Baked;
    uint8_t* Mem;
    uint32_t Lr;
    ListCallWork(SharedCommands C, SharedBaked B, uint8_t* M, uint32_t L)
        : Commands(std::move(C)), Baked(std::move(B)), Mem(M), Lr(L) {}
    void Run() override {
        Renderer::Gx2::PerfScope Scope(Renderer::Gx2::PerfSlot::DisplayList);
        CPUState& Call = ScratchReplayCpu(Mem, Lr);
        TlsStreamReplay = true;
        if (Baked)
            ReplayBakedList(&Call, *Baked, 1u);
        else if (Commands) {
            for (const auto& C : *Commands) ExecuteRecordedCommand(&Call, C);
        }
        TlsStreamReplay = false;
    }
};

void PushRecordedCommand(RecordedCommand&& C, uint8_t* Mem, uint32_t Lr) {
    const unsigned Slot = BuilderSlot();
    if (OpenActiveFlags[Slot].load(std::memory_order_acquire) || !Renderer::Gx2::IsAsyncQueueActive()) {
        std::lock_guard Guard(OpenMutexes[Slot]);
        OpenBuilders[Slot].Commands.push_back(std::move(C));
        return;
    }
    if (IsListCallFunction(C.Fn)) {
        SharedCommands Cmds;
        SharedBaked Baked;
        if (FindRecordedList(Mem, C.R[0], C.R[1], Cmds, Baked)) {
            Renderer::Gx2::PostAsyncWork(std::make_unique<ListCallWork>(std::move(Cmds), std::move(Baked), Mem, Lr),
                                         ThreadCoreSlot);
            return;
        }
    }
    Renderer::Gx2::PostAsyncWork(std::make_unique<StreamCommand>(std::move(C), Mem, Lr), ThreadCoreSlot);
}

static void CallDisplayListImpl(CPUState* Cpu) {
    ExecuteDisplayListCall(Cpu, Arg(Cpu, 0), Arg(Cpu, 1), 1u);
}

static void GX2BeginDisplayListEx(CPUState* Cpu) {
    BeginOpenDisplayList(Cpu);
}
static void GX2EndDisplayList(CPUState* Cpu) {
    EndOpenDisplayList(Cpu);
}

void BeginOpenDisplayList(CPUState* Cpu) {
    const unsigned Slot = BuilderSlot();
    std::lock_guard Guard(OpenMutexes[Slot]);
    auto& B = OpenBuilders[Slot];
    B.Active = true;
    B.Buffer = Arg(Cpu, 0);
    B.Capacity = Arg(Cpu, 1) & ~3u;
    B.Commands.clear();
    OpenActiveFlags[Slot].store(true, std::memory_order_release);
}

void EndOpenDisplayList(CPUState* Cpu) {
    const unsigned Slot = BuilderSlot();
    std::lock_guard Guard(OpenMutexes[Slot]);
    auto& B = OpenBuilders[Slot];
    if (!B.Active) {
        Ret(Cpu) = 0u;
        return;
    }
    const uint64_t RawBytes = uint64_t(B.Commands.empty() ? 1u : B.Commands.size()) * 32ull;
    Ret(Cpu) = static_cast<uint32_t>(RawBytes < B.Capacity ? RawBytes : B.Capacity);

    const uint32_t Buffer = B.Buffer, Capacity = B.Capacity;
    const bool Tagged = Capacity >= 12u && MemoryAccessible(Cpu->mem, Buffer, 12u);
    const bool Empty = B.Commands.empty();
    const bool Hashable = !Empty && B.Commands.size() <= 512u;
    const uint64_t Hash = Hashable ? HashCommands(B.Commands) : 0ull;
    SharedCommands Candidate;
    uint32_t ReuseId = 0;
    const bool Reuse =
        Empty ? (Tagged && TryReuseEmpty(ReuseId))
              : (Hashable && TryReuseContent(Hash, Candidate, ReuseId) && EqualCommands(*Candidate, B.Commands));
    std::shared_ptr<std::vector<RecordedCommand>> Owned;
    SharedBaked Baked;
    bool NeedPostScan = false;
    if (!Reuse) {
        Baked = BakeCommandList(B.Commands, HotCommands, DrawIndexedFn, DrawIndexed2Fn, DrawExFn);
        const bool LargeSnapshotOnly = B.Commands.size() == 1u && Baked && Baked->Ops.size() == 1u &&
                                       Baked->Ops[0].Kind == BakedOpKind::Descriptor && Baked->CallPool.size() == 1u &&
                                       B.Commands[0].Descriptor.size() >= 0x9000u;
        if (!Empty && (Tagged || Hashable || !Baked) && !LargeSnapshotOnly) {
            Owned = std::make_shared<std::vector<RecordedCommand>>(std::make_move_iterator(B.Commands.begin()),
                                                                   std::make_move_iterator(B.Commands.end()));
        } else if (!Empty) {
            NeedPostScan = true;
        }
    }
    const uint32_t Id = PublishRecording(Cpu->mem, Buffer, Tagged, Reuse, ReuseId, Hash, Owned, std::move(Baked));
    if (Owned)
        ScanAndStoreListQueries(Id, *Owned);
    else if (NeedPostScan)
        ScanAndStoreListQueries(Id, B.Commands);

    B.Active = false;
    B.Buffer = B.Capacity = 0u;
    B.Commands.clear();
    if (B.Commands.capacity() > 16384u) {
        std::vector<RecordedCommand>{}.swap(B.Commands);
        B.Commands.reserve(4096u);
    }
    OpenActiveFlags[Slot].store(false, std::memory_order_release);
    if (Tagged) {
        Write32(Cpu->mem, Buffer, DlTagNop);
        Write32(Cpu->mem, Buffer + 4u, DlTagMagic);
        Write32(Cpu->mem, Buffer + 8u, Id);
    }
}

SharedBaked RebakeRecordedCommands(const std::vector<RecordedCommand>& Commands) {
    return BakeCommandList(Commands, HotCommands, DrawIndexedFn, DrawIndexed2Fn, DrawExFn);
}

static void GX2GetCurrentDisplayList(CPUState* Cpu) {
    const unsigned Slot = BuilderSlot();
    std::lock_guard Guard(OpenMutexes[Slot]);
    const auto& B = OpenBuilders[Slot];
    if (!B.Active) {
        Ret(Cpu) = 0u;
        return;
    }
    if (Arg(Cpu, 0)) Write32(Cpu->mem, Arg(Cpu, 0), B.Buffer);
    if (Arg(Cpu, 1)) Write32(Cpu->mem, Arg(Cpu, 1), B.Capacity);
    Ret(Cpu) = 1u;
}

static void GX2CallDisplayList(CPUState* Cpu) {
    Benchmark::GuestDraws.fetch_add(1u, std::memory_order_relaxed);
    CallDisplayListImpl(Cpu);
}
static void GX2DirectCallDisplayList(CPUState* Cpu) {
    Benchmark::GuestDraws.fetch_add(1u, std::memory_order_relaxed);
    CallDisplayListImpl(Cpu);
}

bool DisplayListRecording() {
    return !TlsStreamReplay &&
           (OpenActiveFlags[BuilderSlot()].load(std::memory_order_acquire) || Renderer::Gx2::IsAsyncQueueActive());
}

bool DisplayListOpen() {
    return !TlsStreamReplay && OpenActiveFlags[BuilderSlot()].load(std::memory_order_acquire);
}

void DisplayListCall(CPUState* Cpu, uint32_t List, uint32_t Size) {
    const uint32_t S0 = Cpu->r[3], S1 = Cpu->r[4];
    Cpu->r[3] = List;
    Cpu->r[4] = Size;
    CallDisplayListImpl(Cpu);
    Cpu->r[3] = S0;
    Cpu->r[4] = S1;
}

void RegisterDrawCommands(CommandFn DrawIndexed, CommandFn DrawIndexed2, CommandFn DrawEx) {
    DrawIndexedFn = DrawIndexed;
    DrawIndexed2Fn = DrawIndexed2;
    DrawExFn = DrawEx;
}

void RegisterHotCommands(const BakedHotCommands& Hot) {
    HotCommands = Hot;
}

void RegisterDisplayList(CPUState* Cpu) {
    SetListCallFunctions(GX2CallDisplayList, GX2DirectCallDisplayList);
#ifdef ADDR_GX2BeginDisplayListEx
    OsRegister(Cpu, ADDR_GX2BeginDisplayListEx, Gx2Call<GX2BeginDisplayListEx, false, false, true, false>);
#endif
#ifdef ADDR_GX2EndDisplayList
    OsRegister(Cpu, ADDR_GX2EndDisplayList, Gx2Call<GX2EndDisplayList, false, false, true, false>);
#endif
#ifdef ADDR_GX2GetCurrentDisplayList
    OsRegister(Cpu, ADDR_GX2GetCurrentDisplayList, Gx2Call<GX2GetCurrentDisplayList, false, false, true, false>);
#endif
#ifdef ADDR_GX2CallDisplayList
    OsRegister(Cpu, ADDR_GX2CallDisplayList, Gx2Call<GX2CallDisplayList, true, false, false, false>);
#endif
#ifdef ADDR_GX2DirectCallDisplayList
    OsRegister(Cpu, ADDR_GX2DirectCallDisplayList, Gx2Call<GX2DirectCallDisplayList, true, false, false, false>);
#endif
    RegisterDisplayListPatch(Cpu);
}

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail
