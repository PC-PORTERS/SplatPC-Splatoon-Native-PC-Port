#include "Analysis/CfgBuilder.hpp"
#include "Ppc/Semantics.hpp"
#include "Utils.hpp"
#include <algorithm>

namespace SplatPortEngine::Recompiler::Analysis {

CfgBuilder::CfgBuilder(const Core::Rpx::RpxModule& Module, CfgConfig Config)
    : Module(Module), Config(std::move(Config)) {
    for (const auto& Section : Module.Sections) {
        if (!Section.IsExecutable()) continue;
        for (uint32_t Offset = 0; uint64_t(Offset) + 4 <= Section.Data.size(); Offset += 4) {
            const uint32_t Pc = Section.Address + Offset;
            const auto Word = Module.ReadWord(Pc);
            if (!Word || ((*Word >> 26) != 18 && (*Word >> 26) != 16)) continue;
            if (auto Branch = Ppc::Decode(*Word, Pc)) DirectBranches.emplace_back(Branch->Target, Pc);
        }
    }
    std::sort(DirectBranches.begin(), DirectBranches.end());
}

std::optional<Ir::IrFunction> CfgBuilder::Build(uint32_t EntryAddr, std::string_view Name) {
    if (!IsCodeAddr(EntryAddr)) {
        LastErrorText = "entry address is not in a code section";
        return std::nullopt;
    }

    const auto* Sec = Module.SectionAtAddr(EntryAddr);
    const uint32_t TextEnd = Sec ? Sec->Address + Sec->Size : EntryAddr + 4;

    Ir::IrFunction Func;
    Func.Name = Name.empty() ? ("Fn_" + Utils::FormatHex32(EntryAddr).substr(2)) : std::string(Name);
    Func.EntryAddr = EntryAddr;

    const auto Leaders = FindLeaders(EntryAddr, TextEnd, Func);
    if (Leaders.empty()) {
        LastErrorText = "no leaders found";
        return std::nullopt;
    }

    BuildBlocks(Func, Leaders, TextEnd);
    ResolveEdges(Func);
    return Func;
}

std::set<uint32_t> CfgBuilder::FindLeaders(uint32_t Entry, uint32_t TextEnd, Ir::IrFunction& Func) {
    std::set<uint32_t> Leaders;
    std::set<uint32_t> VisitedStarts;
    std::vector<uint32_t> Worklist;
    uint32_t TotalInstrs = 0;

    auto Enqueue = [&](uint32_t Addr) {
        if (Addr == 0 || !IsCodeAddr(Addr)) return;
        if (VisitedStarts.insert(Addr).second) {
            Leaders.insert(Addr);
            Worklist.push_back(Addr);
        }
    };

    Enqueue(Entry);

    while (!Worklist.empty()) {
        uint32_t Pc = Worklist.back();
        Worklist.pop_back();

        while (Pc < TextEnd && TotalInstrs < Config.MaxInstructionsPerFunction) {
            const auto Word = ReadWord(Pc);
            if (!Word) break;
            const auto Insn = Ppc::Decode(*Word, Pc);
            if (!Insn) {
                Pc += 4;
                ++TotalInstrs;
                continue;
            }
            ++TotalInstrs;

            if (Insn->MnemonicKind == Ppc::Mnemonic::Bctr) {
                const auto Targets = InlineBranchTargets(Pc);
                if (!Targets.empty()) {
                    Func.IndirectJumpTargets[Pc] = Targets;
                    for (uint32_t T : Targets) Enqueue(T);
                }
                break;
            }
            if (Insn->IsReturn()) break;

            if ((Insn->MnemonicKind == Ppc::Mnemonic::B || Insn->MnemonicKind == Ppc::Mnemonic::Ba) && !Insn->Lk) {
                Enqueue(Insn->Target);
                break;
            }
            if (Insn->IsCall()) {
                Pc += 4;
                continue;
            }
            if (Insn->MnemonicKind == Ppc::Mnemonic::Bclr || Insn->MnemonicKind == Ppc::Mnemonic::BclrL) {
                Enqueue(Pc + 4);
                break;
            }
            if (Insn->IsBranch() && !Insn->IsIndirectBranch()) {
                Enqueue(Pc + 4);
                Enqueue(Insn->Target);
                break;
            }
            Pc += 4;
        }
    }
    return Leaders;
}

void CfgBuilder::BuildBlocks(Ir::IrFunction& Func, const std::set<uint32_t>& Leaders, uint32_t TextEnd) {
    const std::vector<uint32_t> LeaderVec(Leaders.begin(), Leaders.end());

    for (size_t Li = 0; Li < LeaderVec.size(); ++Li) {
        const uint32_t BlockStart = LeaderVec[Li];
        if (!IsCodeAddr(BlockStart)) continue;

        const uint32_t BlockEnd = (Li + 1 < LeaderVec.size())
                                      ? LeaderVec[Li + 1]
                                      : std::min(TextEnd, BlockStart + Config.MaxInstructionsPerFunction * 4u);

        auto& Blk = Func.AddBlock(BlockStart);
        if (BlockStart == Func.EntryAddr) Blk.IsEntry = true;

        Ir::IrBuilder Builder(Func);
        Builder.SetInsertPoint(Blk);

        for (uint32_t Pc = BlockStart; Pc < BlockEnd; Pc += 4) {
            const auto Word = ReadWord(Pc);
            if (!Word) break;
            const auto Insn = Ppc::Decode(*Word, Pc);
            if (!Insn) continue;

            Ppc::LowerToIr(*Insn, Builder, Func);

            if ((Insn->IsBranch() && !Insn->IsCall()) || Insn->IsReturn()) {
                Blk.GuestEnd = Pc + 4;
                if (Insn->IsReturn()) Blk.IsExit = true;
                break;
            }
        }
        if (Blk.GuestEnd == 0) Blk.GuestEnd = BlockEnd;
    }
}

void CfgBuilder::ResolveEdges(Ir::IrFunction& Func) {
    auto ResolveOp = [&](const Ir::IrOperand& Op) -> Ir::BasicBlock* {
        if (const auto* La = std::get_if<Ir::LabelOp>(&Op)) return Func.BlockById(La->BlockId);
        if (const auto* Ia = std::get_if<Ir::ImmOp>(&Op)) return Func.BlockAtAddr(static_cast<uint32_t>(Ia->Value));
        return nullptr;
    };

    auto Connect = [&](Ir::BasicBlock& Src, Ir::BasicBlock* Tgt) {
        if (!Tgt) return;
        Src.Successors.push_back(Tgt->Id);
        Tgt->Predecessors.push_back(Src.Id);
    };

    for (auto& Blk : Func.Blocks) {
        if (Blk.Instrs.empty()) continue;
        const auto& Last = Blk.Instrs.back();

        if (Last.Op == Ir::Opcode::Jump) {
            if (!Last.Operands.empty()) Connect(Blk, ResolveOp(Last.Operands[0]));
        } else if (Last.Op == Ir::Opcode::Branch) {
            if (Last.Operands.size() >= 3) {
                Connect(Blk, ResolveOp(Last.Operands[1]));
                Connect(Blk, ResolveOp(Last.Operands[2]));
            }
        } else if (Last.Op == Ir::Opcode::ConditionalReturn) {
            if (Last.Operands.size() >= 2) Connect(Blk, ResolveOp(Last.Operands[1]));
        } else if (Last.Op == Ir::Opcode::IndirectJump) {
            if (auto Targets = Func.IndirectJumpTargets.find(Last.GuestAddr);
                Targets != Func.IndirectJumpTargets.end()) {
                for (uint32_t Target : Targets->second) Connect(Blk, Func.BlockAtAddr(Target));
            }
        }
    }
}

std::optional<uint32_t> CfgBuilder::ReadWord(uint32_t Addr) const noexcept {
    return Module.ReadWord(Addr);
}
bool CfgBuilder::IsCodeAddr(uint32_t Addr) const noexcept {
    return Module.IsCodeAddr(Addr);
}

} // namespace SplatPortEngine::Recompiler::Analysis
