#include "Cafe/Gx2/Gx2DisplayListDetail.hpp"
#include "Core/BenchmarkInput.hpp"
#include "Core/MemoryAccess.hpp"
#include "Gx2/Pm4State.hpp"
#include "Gx2/WriteWatch.hpp"
#include "Utils.hpp"

#include <atomic>
#include <cstring>
#include <memory>
#include <mutex>
#include <unordered_map>

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

struct ListQueryInfo {
    std::vector<uint32_t> Begins;
    std::vector<std::pair<uint32_t, uint32_t>> Calls;
};

static CommandFn ListCallFns[2]{};
static std::mutex ListQueryMutex;
static std::unordered_map<uint32_t, std::shared_ptr<const ListQueryInfo>> ListQueries;
static std::atomic<bool> AnyListQueries{false};

void SetListCallFunctions(CommandFn CallList, CommandFn DirectCallList) {
    ListCallFns[0] = CallList;
    ListCallFns[1] = DirectCallList;
}

bool IsListCallFunction(CommandFn Fn) {
    return Fn && (Fn == ListCallFns[0] || Fn == ListCallFns[1]);
}

static void CountListQueries(uint8_t* Mem, uint32_t List, uint32_t Size, unsigned Depth) {
    if (Depth > 8u || !List) return;
    const uint32_t Id = FindRecordedListId(Mem, List, Size);
    std::shared_ptr<const ListQueryInfo> Info;
    if (Id != UINT32_MAX) {
        std::lock_guard Guard(ListQueryMutex);
        const auto It = ListQueries.find(Id);
        if (It != ListQueries.end()) Info = It->second;
    }
    if (!Info) return;
    for (uint32_t Addr : Info->Begins) QueryListIssued(Addr);
    for (const auto& [Inner, InnerSize] : Info->Calls) CountListQueries(Mem, Inner, InnerSize, Depth + 1u);
}

void ScanAndStoreListQueries(uint32_t Id, const std::vector<RecordedCommand>& Commands) {
    const CommandFn Begin = QueryBeginCommand();
    ListQueryInfo Found;
    for (const auto& C : Commands) {
        if (!C.Fn) continue;
        if (C.Fn == Begin)
            Found.Begins.push_back(C.R[1]);
        else if (IsListCallFunction(C.Fn))
            Found.Calls.emplace_back(C.R[0], C.R[1]);
    }
    if (Found.Begins.empty() && Found.Calls.empty()) return;
    std::lock_guard QGuard(ListQueryMutex);
    ListQueries[Id] = std::make_shared<const ListQueryInfo>(std::move(Found));
    AnyListQueries.store(true, std::memory_order_relaxed);
}

void RemoveListQueries(uint32_t Id) {
    if (!AnyListQueries.load(std::memory_order_relaxed)) return;
    std::lock_guard QGuard(ListQueryMutex);
    ListQueries.erase(Id);
}

void MaybeCountListQueries(uint8_t* Mem, CommandFn Fn, uint32_t List, uint32_t Size) {
    if (IsListCallFunction(Fn) && AnyListQueries.load(std::memory_order_relaxed) && QueryListCounting()) {
        CountListQueries(Mem, List, Size, 0u);
    }
}

bool ReplayBakedList(CPUState* Cpu, const BakedList& Baked, unsigned Depth) {
    if (Depth > 16u) return false;
    uint32_t DrawsDone = 0;
    const auto* Ops = Baked.Ops.data();
    const size_t Count = Baked.Ops.size();
    for (size_t I = 0; I < Count; ++I) {
        if ((I & 511u) == 511u) Renderer::Gx2::QueryPollCompleted();
        const auto& Op = Ops[I];
        switch (Op.Kind) {
        case BakedOpKind::DrawIndexedEx:
            ++DrawsDone;
            Renderer::Gx2::DrawIndexed(Op.Arg0, Op.Arg1, Op.Arg2, Op.Arg3, Op.Arg4, Cpu->mem, Op.Arg5);
            break;
        case BakedOpKind::DrawIndexedEx2:
            ++DrawsDone;
            Renderer::Gx2::DrawIndexed(Op.Arg0, Op.Arg1, Op.Arg2, Op.Arg3, Op.Arg4, Cpu->mem, Op.Arg5, Op.Arg6);
            break;
        case BakedOpKind::DrawEx:
            ++DrawsDone;
            Renderer::Gx2::DrawArrays(Op.Arg0, Op.Arg1, Op.Arg2, Cpu->mem, Op.Arg3);
            break;
        case BakedOpKind::UniformWords:
            Renderer::Gx2::SetUniformWords(Op.IsPixel != 0u, Op.Arg0, Baked.WordPool.data() + Op.Arg6, Op.WordCount);
            break;
        case BakedOpKind::SetAttribBuffer: Renderer::Gx2::SetAttribBuffer(Op.Arg0, Op.Arg3, Op.Arg1, Op.Arg2); break;
        case BakedOpKind::SetUniformBlock:
            Renderer::Gx2::SetUniformBlock(Op.IsPixel != 0u, Op.Arg0, Op.Arg2, Op.Arg1, Cpu->mem);
            break;
        case BakedOpKind::SetShader:
            if (Op.IsPixel)
                Renderer::Gx2::SetPixelShader(Op.Arg0, Cpu->mem);
            else
                Renderer::Gx2::SetVertexShader(Op.Arg0, Cpu->mem);
            break;
        case BakedOpKind::SetSampler: {
            const Renderer::Gx2::RegisterWrite W[] = {
                {Op.Arg0, Op.Arg1}, {Op.Arg0 + 1u, Op.Arg2}, {Op.Arg0 + 2u, Op.Arg3}};
            Renderer::Gx2::ApplyRegisters(W, 3u);
            break;
        }
        case BakedOpKind::SetFetchShader: ApplyFetchShaderFromAddr(Cpu->mem, Op.Arg0); break;
        case BakedOpKind::RegWrite: {
            std::array<Renderer::Gx2::RegisterWrite, 16> RegBatch{};
            size_t RegCount = 0u;
            RegBatch[RegCount++] = {Op.Arg0, Op.Arg1};
            while (RegCount < RegBatch.size() && I + 1u < Count && Ops[I + 1u].Kind == BakedOpKind::RegWrite) {
                ++I;
                RegBatch[RegCount++] = {Ops[I].Arg0, Ops[I].Arg1};
            }
            Renderer::Gx2::ApplyRegisters(RegBatch.data(), RegCount);
            break;
        }
        case BakedOpKind::SetTexture:
            if (Op.IsPixel)
                Renderer::Gx2::UploadTexture(Op.Arg0, Op.Arg1, Cpu->mem, Baked.DescPool.data() + Op.Arg6);
            else
                Renderer::Gx2::BindTexture(Op.Arg0, Op.Arg1 + 32u, Cpu->mem, Baked.DescPool.data() + Op.Arg6);
            break;
        case BakedOpKind::CallDisplayList: ExecuteDisplayListCall(Cpu, Op.Arg0, Op.Arg1, Depth + 1u); break;
        case BakedOpKind::Descriptor: {
            const auto& Bc = Baked.CallPool[Op.Arg0];
            std::memcpy(&Cpu->r[3], Bc.R.data(), sizeof(Bc.R));
            if (Op.IsPixel) std::memcpy(&Cpu->f[1], Bc.F.data(), sizeof(Bc.F));
            Bc.DescFn(Cpu, Bc.Descriptor.data());
            break;
        }
        case BakedOpKind::Generic: {
            const auto& Bc = Baked.CallPool[Op.Arg0];
            std::memcpy(&Cpu->r[3], Bc.R.data(), sizeof(Bc.R));
            if (Op.IsPixel) std::memcpy(&Cpu->f[1], Bc.F.data(), sizeof(Bc.F));
            Bc.Fn(Cpu);
            break;
        }
        }
    }
    if (DrawsDone) Benchmark::GuestDraws.fetch_add(DrawsDone, std::memory_order_relaxed);
    return true;
}

CPUState& ScratchReplayCpu(uint8_t* Mem, uint32_t Lr) {
    static thread_local CPUState Scratch{};
    Scratch.mem = Mem;
    Scratch.lr = Lr;
    return Scratch;
}

void ExecuteDisplayListCall(CPUState* Cpu, uint32_t ListAddr, uint32_t Size, unsigned Depth) {
    if (Depth > 16u || !ListAddr) return;
    SharedBaked Keep;
    if (const BakedList* Fast = FindBakedListFast(Cpu->mem, ListAddr, Size, Keep)) {
        ReplayBakedList(Cpu, *Fast, Depth);
        return;
    }
    SharedCommands Cmds;
    SharedBaked Baked;
    if (FindRecordedList(Cpu->mem, ListAddr, Size, Cmds, Baked)) {
        if (Baked)
            ReplayBakedList(Cpu, *Baked, Depth);
        else if (Cmds) {
            for (const auto& C : *Cmds) ExecuteRecordedCommand(Cpu, C);
        }
        return;
    }
    if (!Size || !MemoryAccessible(Cpu->mem, ListAddr, Size)) return;
    struct StaticSlot {
        uint8_t* Mem{nullptr};
        uint32_t Addr{0};
        uint32_t Size{0};
        uint64_t Hash{0};
        uint64_t WriteGen{Renderer::Gx2::WriteUntracked};
        std::vector<Renderer::Gx2::RegisterWrite> Writes;
    };
    static thread_local std::array<StaticSlot, 512> StaticCache{};
    auto& Slot = StaticCache[((ListAddr >> 4) ^ (Size >> 2)) & (StaticCache.size() - 1u)];
    const uint64_t Gen = Renderer::Gx2::WriteGeneration(Cpu->mem, ListAddr, Size);
    const bool SameHeader = (Slot.Mem == Cpu->mem && Slot.Addr == ListAddr && Slot.Size == Size);
    const bool FastHit = SameHeader && Gen != Renderer::Gx2::WriteUntracked && Gen <= Slot.WriteGen;
    if (!FastHit) {
        const uint64_t Hash = Utils::HashBytes(Cpu->mem + ListAddr, Size);
        if (!SameHeader || Slot.Hash != Hash) {
            const auto Decoded = Renderer::Gx2::DecodeStaticDisplayList(Cpu->mem + ListAddr, Size);
            if (!Decoded.Ok) return;
            Slot = {Cpu->mem, ListAddr, Size, Hash, Gen, Decoded.Writes};
        } else {
            Slot.WriteGen = Gen;
        }
    }
    if (!Slot.Writes.empty()) Renderer::Gx2::ApplyRegisters(Slot.Writes.data(), Slot.Writes.size());
}

void ExecuteRecordedCommand(CPUState* Cpu, const RecordedCommand& C) {
    if (!C.Fn && !C.DescFn) {
        Renderer::Gx2::SetUniformWords(C.R[0] != 0u, C.R[1], C.Words.data(), static_cast<uint32_t>(C.Words.size()));
        return;
    }
    for (unsigned I = 0; I < 8u; ++I) {
        Cpu->r[3u + I] = C.R[I];
        Cpu->f[1u + I] = C.F[I];
    }
    if (C.DescFn)
        C.DescFn(Cpu, C.Descriptor.data());
    else
        C.Fn(Cpu);
}

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail
