#include "Cli/Audit.hpp"
#include "Core/ElfConstants.hpp"
#include "Ppc/Semantics.hpp"
#include <fstream>
#include <map>
#include <nlohmann/json.hpp>
#include <set>

namespace SplatPortEngine::Recompiler::Cli {

bool AuditInventory::Write(const Core::Rpx::RpxModule& Rpx, const Ir::IrModule& Module, const Analysis::CfgBuilder& Cfg,
                           const std::filesystem::path& Output) const {
    using nlohmann::json;
    json J;
    J["schema"] = 1;
    J["module"] = Rpx.Name;
    J["entry"] = Rpx.EntryPoint;
    J["scope"] = "Static candidates, not runtime reachability. Linear text sweep may contain data.";
    J["functions"] = json::array();
    J["frames"] = json::array();
    J["indirect"] = json::array();
    J["references"] = json::array();
    J["imports"] = json::array();
    J["semantics"] = json::array();
    J["backward_leaf_thunks"] = json::array();

    std::set<uint32_t> Entries, Reachable;
    std::map<unsigned, std::pair<unsigned, unsigned>> Histogram;

    for (const auto& F : Module.Functions) {
        Entries.insert(F.EntryAddr);
        json Ranges = json::array();
        for (const auto& B : F.Blocks) {
            Ranges.push_back({B.GuestStart, B.GuestEnd});
            for (uint32_t Pc = B.GuestStart; Pc < B.GuestEnd; Pc += 4) Reachable.insert(Pc);
        }
        J["functions"].push_back({{"entry", F.EntryAddr}, {"ranges", Ranges}});
    }

    for (const auto& F : Frames) {
        const auto Word = Rpx.ReadWord(F.Pc);
        const auto Insn = Word ? Ppc::Decode(*Word, F.Pc) : std::nullopt;
        J["frames"].push_back({{"entry", F.Entry},
                               {"stack", F.Stack},
                               {"pc", F.Pc},
                               {"reason", F.Reason},
                               {"accepted", F.Accepted},
                               {"mnemonic", Insn ? unsigned(Insn->MnemonicKind) : 0}});
    }

    for (const auto& F : Thunks) {
        J["backward_leaf_thunks"].push_back({{"entry", F.Entry},
                                             {"pointer_pc", F.PointerPc},
                                             {"pc", F.Pc},
                                             {"reason", F.Reason},
                                             {"accepted", F.Accepted}});
    }

    for (const auto& S : Rpx.Sections) {
        if (!S.IsAllocated()) continue;
        for (uint32_t Off = 0; uint64_t(Off) + 4 <= S.Data.size(); Off += 4) {
            const uint32_t Pc = S.Address + Off;
            const auto Word = Rpx.ReadWord(Pc);
            if (!Word) continue;
            if (!S.IsExecutable()) {
                if ((*Word & 3u) == 0 && Rpx.IsCodeAddr(*Word)) {
                    J["references"].push_back({{"source", Pc},
                                               {"target", *Word},
                                               {"kind", "data_word"},
                                               {"discovered", Entries.contains(*Word)}});
                }
                continue;
            }
            const auto Insn = Ppc::Decode(*Word, Pc);
            const unsigned MnemonicId = Insn ? unsigned(Insn->MnemonicKind) : 0;
            auto& Hist = Histogram[MnemonicId];
            ++Hist.first;
            if (Reachable.contains(Pc)) ++Hist.second;
            if (!Insn) {
                if (Reachable.contains(Pc))
                    J["semantics"].push_back({{"pc", Pc}, {"mnemonic", 0}, {"reason", "decode_unknown_reachable"}});
                continue;
            }
            if (Insn->MnemonicKind == Ppc::Mnemonic::Bctr || Insn->MnemonicKind == Ppc::Mnemonic::BctrL) {
                const auto Proof = Cfg.AuditInlineBranch(Pc);
                json Site = {{"pc", Pc},
                             {"link", Insn->Lk},
                             {"reachable", Reachable.contains(Pc)},
                             {"reason", Insn->Lk ? "dynamic_call_requires_runtime_target" : Proof.Reason},
                             {"local_targets", Proof.Targets}};
                auto DecodeAt = [&](uint32_t A) {
                    const auto W = Rpx.ReadWord(A);
                    return W ? Ppc::Decode(*W, A) : std::nullopt;
                };
                if (Pc >= 12 && Proof.Targets.empty()) {
                    const auto High = DecodeAt(Pc - 12), Low = DecodeAt(Pc - 8), Mt = DecodeAt(Pc - 4);
                    if (High && Low && Mt && High->MnemonicKind == Ppc::Mnemonic::Lis && High->Rd != 0 &&
                        Low->MnemonicKind == Ppc::Mnemonic::AddI && Low->Rd == High->Rd && Low->Ra == High->Rd &&
                        Mt->MnemonicKind == Ppc::Mnemonic::MtCtr && Mt->Rd == High->Rd) {
                        Site["constant_target"] = (uint32_t(High->Imm) << 16) + uint32_t(Low->Imm);
                    }
                }
                J["indirect"].push_back(std::move(Site));
            }
            if (!Reachable.contains(Pc)) continue;
            Ir::IrFunction Probe;
            auto& B = Probe.AddBlock(Pc);
            Ir::IrBuilder Builder(Probe);
            Builder.SetInsertPoint(B);
            const bool Ok = Ppc::LowerToIr(*Insn, Builder, Probe);
            bool OnlyNop = !B.Instrs.empty(), Undefined = false;
            for (const auto& Op : B.Instrs) {
                OnlyNop &= Op.Op == Ir::Opcode::Nop;
                Undefined |= Op.Op == Ir::Opcode::Undefined;
            }
            if (!Ok || Undefined || (OnlyNop && Insn->MnemonicKind != Ppc::Mnemonic::Nop)) {
                J["semantics"].push_back({{"pc", Pc},
                                          {"mnemonic", MnemonicId},
                                          {"reason", !Ok         ? "lowering_returns_false"
                                                     : Undefined ? "undefined_ir"
                                                                 : "nop_lowering_review"}});
            }
        }
    }

    for (const auto& R : Rpx.Relocations) {
        if (R.Type != Core::Elf::RPpcAddr32 && R.Type != Core::Elf::RPpcAddr16Lo && R.Type != Core::Elf::RPpcAddr16Ha &&
            R.Type != Core::Elf::RPpcAddr16Hi)
            continue;
        const auto Val =
            R.SymIndex < Rpx.Symbols.size() ? std::optional<uint32_t>(Rpx.Symbols[R.SymIndex].Address) : R.SymValue;
        if (!Val) continue;
        const uint32_t Target = *Val + static_cast<uint32_t>(R.Addend);
        if ((Target & 3u) == 0 && Rpx.IsCodeAddr(Target)) {
            J["references"].push_back({{"source", R.Offset},
                                       {"target", Target},
                                       {"kind", "relocation"},
                                       {"type", R.Type},
                                       {"discovered", Entries.contains(Target)}});
        }
    }

    J["histogram"] = json::array();
    for (const auto& [Id, Count] : Histogram)
        J["histogram"].push_back({{"mnemonic", Id}, {"linear", Count.first}, {"cfg_reachable", Count.second}});
    for (const auto& Imp : Rpx.Imports)
        J["imports"].push_back(
            {{"name", Imp.Name}, {"module", Imp.FromModule}, {"stub", Imp.StubAddress}, {"data", Imp.IsData}});

    std::filesystem::create_directories(Output);
    std::ofstream Stream(Output / "inventory.json");
    Stream << J.dump(2) << '\n';
    return bool(Stream);
}

} // namespace SplatPortEngine::Recompiler::Cli
