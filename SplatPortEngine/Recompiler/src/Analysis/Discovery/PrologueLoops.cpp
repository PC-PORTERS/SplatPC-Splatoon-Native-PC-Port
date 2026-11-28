#include "Analysis/DiscoveryDetail.hpp"
#include <algorithm>
#include <map>

namespace SplatPortEngine::Recompiler::Analysis::Detail {

using Ppc::Mnemonic;

bool AnalyzeSentinelBackedge(const FrameProofContext& Ctx, const Ppc::Instruction& Branch) {
    if (!Ctx.EntryReferences.contains(Ctx.Start) || Branch.MnemonicKind != Mnemonic::Bc || Branch.Lk ||
        (Branch.Bo & ~1u) != 4 || Branch.Bi % 4 != 2 || Branch.Target < Ctx.Body + 12 ||
        Branch.Target >= Branch.Addr - 12)
        return false;

    const auto Advance = Ctx.DecodeAt(Branch.Addr - 4);
    const auto Test = Ctx.DecodeAt(Branch.Addr - 8);
    const auto Move = Ctx.DecodeAt(Branch.Addr - 12);
    const auto Guard = Ctx.DecodeAt(Branch.Target - 4);
    const auto Prefetch = Ctx.DecodeAt(Branch.Target - 8);
    const auto Initial = Ctx.DecodeAt(Branch.Target - 12);
    if (!Advance || !Test || !Move || !Guard || !Prefetch || !Initial || Test->MnemonicKind != Mnemonic::CmpL ||
        Initial->MnemonicKind != Mnemonic::CmpL || Test->Rd != Initial->Rd || (Test->Rd & 3) ||
        (Test->Rd >> 2) != Branch.Bi / 4 || Test->Ra != Initial->Ra || Test->Rb != Initial->Rb ||
        Guard->MnemonicKind != Mnemonic::Bc || Guard->Lk || (Guard->Bo & ~1u) != 12 || Guard->Bi != Branch.Bi ||
        Guard->Target != Branch.Addr + 4 || Move->MnemonicKind != Mnemonic::Mr || Move->Ra != Test->Ra ||
        Advance->MnemonicKind != Mnemonic::Lwz || Advance->Rd != Move->Rd || Advance->Ra != Move->Rd ||
        Advance->Imm < 0 || (Advance->Imm & 3) || Prefetch->MnemonicKind != Mnemonic::Lwz || Prefetch->Rd != Move->Rd ||
        Prefetch->Ra != Test->Ra || Prefetch->Imm != Advance->Imm)
        return false;

    const unsigned Current = Test->Ra, Next = Move->Rd, Sentinel = Test->Rb;
    if (Current == 1 || Current == 2 || Current >= 13 || Next < 14 || Sentinel < 14 || Next == Sentinel ||
        !(Ctx.SavedMask & (uint32_t{1} << Next)) || !(Ctx.SavedMask & (uint32_t{1} << Sentinel)))
        return false;

    for (uint32_t Pc = Branch.Target; Pc < Branch.Addr - 12; Pc += 4) {
        const auto Op = Ctx.DecodeAt(Pc);
        if (!Op || Ctx.EntryReferences.contains(Pc)) return false;
        const bool Call = Op->MnemonicKind == Mnemonic::Bl || Op->MnemonicKind == Mnemonic::Bla ||
                          Op->MnemonicKind == Mnemonic::BctrL;
        if (Call) continue;
        if (Op->IsBranch()) {
            if (Op->Lk || (Op->MnemonicKind != Mnemonic::Bc && Op->MnemonicKind != Mnemonic::B) || Op->Target <= Pc ||
                Op->Target > Branch.Addr - 12)
                return false;
            continue;
        }
        if (Op->MnemonicKind == Mnemonic::MtCtr) continue;
        const bool Store =
            Op->MnemonicKind == Mnemonic::Stw || Op->MnemonicKind == Mnemonic::Sth || Op->MnemonicKind == Mnemonic::Stb;
        auto Reg = SimpleDestinationReg(*Op);
        if (Op->MnemonicKind == Mnemonic::Lbz) Reg = Op->Rd;
        if (Reg) {
            if (*Reg == 1 || *Reg == 2 || *Reg == 13 || *Reg == Next || *Reg == Sentinel) return false;
            if (Op->Ra == 1 || (Op->MnemonicKind == Mnemonic::Mr && Op->Rd == 1) ||
                ((Op->MnemonicKind == Mnemonic::LwzX || Op->MnemonicKind == Mnemonic::Add) && Op->Rb == 1))
                return false;
        } else if (Store) {
            if (Op->Ra == 1) return false;
        } else if (Op->MnemonicKind != Mnemonic::Nop && !IsCompareMnemonic(Op->MnemonicKind)) {
            return false;
        }
    }
    return true;
}

std::optional<CountedLoopProof> AnalyzeCountedLoop(const FrameProofContext& Ctx, const Ppc::Instruction& Latch) {
    std::map<uint32_t, std::vector<uint32_t>> Edges;
    std::vector<uint32_t> Todo{Latch.Target};
    while (!Todo.empty()) {
        const uint32_t Pc = Todo.back();
        Todo.pop_back();
        if (Pc < Ctx.Body || uint64_t(Pc) >= uint64_t(Ctx.Start) + 512 || (Pc & 3) || Edges.contains(Pc)) continue;
        const auto Op = Ctx.DecodeAt(Pc);
        if (!Op || Op->MnemonicKind == Mnemonic::Unknown) return std::nullopt;
        auto& Successors = Edges[Pc];
        if (Edges.size() > 128) return std::nullopt;
        if (Pc == Latch.Addr) continue;
        if (Op->MnemonicKind == Mnemonic::B || Op->MnemonicKind == Mnemonic::Ba) {
            Successors.push_back(Op->Target);
        } else if (Op->MnemonicKind == Mnemonic::Bc || Op->MnemonicKind == Mnemonic::Bca) {
            Successors.push_back(Op->Target);
            Successors.push_back(Pc + 4);
        } else if (!Op->IsBranch() || Op->MnemonicKind == Mnemonic::Bl || Op->MnemonicKind == Mnemonic::Bla ||
                   Op->MnemonicKind == Mnemonic::BctrL) {
            Successors.push_back(Pc + 4);
        }
        for (uint32_t T : Successors) Todo.push_back(T);
    }
    if (!Edges.contains(Latch.Addr)) return std::nullopt;

    std::map<uint32_t, std::vector<uint32_t>> Preds;
    for (const auto& [Pc, Successors] : Edges) {
        for (uint32_t T : Successors) Preds[T].push_back(Pc);
    }
    std::set<uint32_t> Members;
    Todo = {Latch.Addr};
    while (!Todo.empty()) {
        const uint32_t Pc = Todo.back();
        Todo.pop_back();
        if (!Members.insert(Pc).second) continue;
        for (uint32_t Src : Preds[Pc]) Todo.push_back(Src);
    }
    if (!Members.contains(Latch.Target)) return std::nullopt;

    CountedLoopProof Proof{};
    auto Protected = [](unsigned R) { return R == 1 || R == 2 || R == 13; };
    auto Write = [&](unsigned R) {
        if (Protected(R) || R >= 14) return false;
        Proof.Changed |= uint32_t{1} << R;
        return true;
    };

    for (uint32_t Pc : Members) {
        if (Pc != Latch.Addr) {
            const auto Op = Ctx.DecodeAt(Pc);
            if (Ctx.EntryReferences.contains(Pc)) return std::nullopt;
            if (Op->IsBranch()) {
                const bool Direct = Op->MnemonicKind == Mnemonic::B || Op->MnemonicKind == Mnemonic::Ba;
                const bool Cond = (Op->MnemonicKind == Mnemonic::Bc || Op->MnemonicKind == Mnemonic::Bca) &&
                                  ((Op->Bo & ~1u) == 4 || (Op->Bo & ~1u) == 12);
                if (Op->Lk || (!Direct && !Cond) || Op->Target <= Pc + 4) return std::nullopt;
            } else {
                const bool Load = Op->MnemonicKind == Mnemonic::Lwz || Op->MnemonicKind == Mnemonic::LwzX ||
                                  Op->MnemonicKind == Mnemonic::Lbz || Op->MnemonicKind == Mnemonic::LbzX;
                const bool LoadUpd = Op->MnemonicKind == Mnemonic::LwzU || Op->MnemonicKind == Mnemonic::LbzU;
                const bool StoreUpd = Op->MnemonicKind == Mnemonic::StbU || Op->MnemonicKind == Mnemonic::SthU ||
                                      Op->MnemonicKind == Mnemonic::StwU;
                const bool Store = StoreUpd || Op->MnemonicKind == Mnemonic::Stw || Op->MnemonicKind == Mnemonic::Sth ||
                                   Op->MnemonicKind == Mnemonic::Stb;
                const bool Indexed = Op->MnemonicKind == Mnemonic::LwzX || Op->MnemonicKind == Mnemonic::LbzX;
                if (Load || LoadUpd || Store) {
                    if (Protected(Op->Ra) || (Indexed && Protected(Op->Rb))) return std::nullopt;
                    if (LoadUpd && (!Op->Ra || Op->Ra == Op->Rd)) return std::nullopt;
                    if (StoreUpd && !Op->Ra) return std::nullopt;
                    if ((Load || LoadUpd) && !Write(Op->Rd)) return std::nullopt;
                    if ((LoadUpd || StoreUpd) && !Write(Op->Ra)) return std::nullopt;
                    if (Store && Protected(Op->Rd)) return std::nullopt;
                } else if (Op->MnemonicKind == Mnemonic::Lfs || Op->MnemonicKind == Mnemonic::Lfd ||
                           Op->MnemonicKind == Mnemonic::Stfs || Op->MnemonicKind == Mnemonic::Stfd ||
                           Op->MnemonicKind == Mnemonic::LfsU || Op->MnemonicKind == Mnemonic::LfdU ||
                           Op->MnemonicKind == Mnemonic::StfsU || Op->MnemonicKind == Mnemonic::StfdU) {
                    const bool FpLoad = Op->MnemonicKind == Mnemonic::Lfs || Op->MnemonicKind == Mnemonic::Lfd ||
                                        Op->MnemonicKind == Mnemonic::LfsU || Op->MnemonicKind == Mnemonic::LfdU;
                    const bool FpUpd = Op->MnemonicKind == Mnemonic::LfsU || Op->MnemonicKind == Mnemonic::LfdU ||
                                       Op->MnemonicKind == Mnemonic::StfsU || Op->MnemonicKind == Mnemonic::StfdU;
                    if (Protected(Op->Ra) || (FpLoad && Op->Rd >= 14)) return std::nullopt;
                    if (FpUpd && (!Op->Ra || !Write(Op->Ra))) return std::nullopt;
                } else if (auto Reg = SimpleDestinationReg(*Op)) {
                    const bool Move = Op->MnemonicKind == Mnemonic::Mr || Op->MnemonicKind == Mnemonic::Rlwinm;
                    const bool ImmOp = Op->MnemonicKind == Mnemonic::Li || Op->MnemonicKind == Mnemonic::Lis;
                    const bool BinOp = Op->MnemonicKind == Mnemonic::Add;
                    if (!Write(*Reg) || (!ImmOp && Protected(Move ? Op->Rd : Op->Ra)) || (BinOp && Protected(Op->Rb)))
                        return std::nullopt;
                } else if (Op->MnemonicKind != Mnemonic::Nop && !IsCompareMnemonic(Op->MnemonicKind)) {
                    return std::nullopt;
                }
            }
        }
        for (uint32_t T : Edges[Pc]) {
            if (!Members.contains(T)) Proof.Exits.insert(T);
        }
    }
    Proof.Exits.insert(Latch.Addr + 4);
    return Proof;
}

} // namespace SplatPortEngine::Recompiler::Analysis::Detail
