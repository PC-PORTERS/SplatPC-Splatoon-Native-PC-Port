#include "Analysis/JumpTable.hpp"
#include "Ppc/Decoder.hpp"

namespace SplatPortEngine::Recompiler::Analysis {

JumpTableAnalyzer::JumpTableAnalyzer(const Core::Rpx::RpxModule& Module) : Module(Module) {}

std::vector<JumpTable> JumpTableAnalyzer::Analyze(const Ir::IrFunction& Func) {
    std::vector<JumpTable> Result;
    for (const auto& Blk : Func.Blocks) {
        if (Blk.Instrs.empty()) continue;
        if (Blk.Instrs.back().Op == Ir::Opcode::IndirectJump) {
            const uint32_t BctrAddr = Blk.GuestEnd > 0 ? Blk.GuestEnd - 4 : 0;
            if (auto Jt = TryResolve(BctrAddr, Func)) Result.push_back(std::move(*Jt));
        }
    }
    return Result;
}

std::optional<JumpTable> JumpTableAnalyzer::TryResolve(uint32_t IndirectBranchAddr, const Ir::IrFunction&) {
    JumpTable Jt{};
    if (ScanPattern(IndirectBranchAddr, Jt)) return Jt;
    return std::nullopt;
}

bool JumpTableAnalyzer::ScanPattern(uint32_t BctrAddr, JumpTable& Out) {
    if (BctrAddr == 0) return false;

    constexpr int WindowSize = 32;
    const uint32_t ScanStart = (BctrAddr >= static_cast<uint32_t>(WindowSize * 4)) ? (BctrAddr - WindowSize * 4) : 0;

    struct DecodedInsn {
        uint32_t Addr;
        Ppc::Instruction Insn;
    };
    std::vector<DecodedInsn> Window;
    Window.reserve(WindowSize + 1);

    for (uint32_t Pc = ScanStart; Pc <= BctrAddr; Pc += 4) {
        const auto W = ReadWord(Pc);
        if (!W) continue;
        if (auto Di = Ppc::Decode(*W, Pc)) Window.push_back({Pc, *Di});
    }
    if (Window.empty()) return false;

    uint32_t TableBase = 0;
    uint32_t IndexReg = 0xFF;
    uint32_t BaseReg = 0xFF;
    uint32_t TargetReg = 0xFF;
    bool FoundMtctr = false;
    bool FoundLwzx = false;
    bool FoundTable = false;

    for (int I = static_cast<int>(Window.size()) - 1; I >= 0; --I) {
        const auto& Di = Window[I].Insn;
        if (Di.MnemonicKind == Ppc::Mnemonic::Bctr) continue;

        if (Di.MnemonicKind == Ppc::Mnemonic::MtCtr && !FoundMtctr) {
            TargetReg = Di.Rd;
            FoundMtctr = true;
            continue;
        }

        if (Di.MnemonicKind == Ppc::Mnemonic::LwzX && !FoundLwzx && FoundMtctr && Di.Rd == TargetReg) {
            BaseReg = Di.Ra;
            IndexReg = Di.Rb;
            FoundLwzx = true;
            continue;
        }

        if ((Di.MnemonicKind == Ppc::Mnemonic::Lis || Di.MnemonicKind == Ppc::Mnemonic::AddIS) && FoundLwzx &&
            !FoundTable && Di.Rd == BaseReg) {
            const uint32_t HiPart = static_cast<uint32_t>(Di.Imm) << 16;
            for (int J = I + 1; J < static_cast<int>(Window.size()); ++J) {
                const auto& Adj = Window[J].Insn;
                if ((Adj.MnemonicKind == Ppc::Mnemonic::AddI || Adj.MnemonicKind == Ppc::Mnemonic::OrI) &&
                    Adj.Rd == BaseReg && Adj.Ra == BaseReg) {
                    TableBase = HiPart + static_cast<uint32_t>(Adj.Imm);
                    FoundTable = true;
                    break;
                }
                if (Adj.Rd == BaseReg) break;
            }
            if (FoundTable) break;
        }
    }

    if (!FoundMtctr || !FoundLwzx || !FoundTable || !IsRodataAddr(TableBase)) return false;

    std::vector<JumpTableEntry> Entries;
    for (uint32_t Off = 0;; Off += 4) {
        const auto W = ReadWord(TableBase + Off);
        if (!W || !Module.IsCodeAddr(*W)) break;
        Entries.push_back({Off, *W});
        if (Entries.size() >= 512) break;
    }
    if (Entries.empty()) return false;

    Out.DispatchAddr = BctrAddr;
    Out.TableAddr = TableBase;
    Out.NumEntries = static_cast<uint32_t>(Entries.size());
    Out.Entries = std::move(Entries);
    Out.IndexReg = IndexReg;
    Out.BaseReg = BaseReg;
    return true;
}

std::optional<uint32_t> JumpTableAnalyzer::ReadWord(uint32_t Addr) const noexcept {
    return Module.ReadWord(Addr);
}

bool JumpTableAnalyzer::IsRodataAddr(uint32_t Addr) const noexcept {
    const auto* Sec = Module.SectionAtAddr(Addr);
    return Sec && (Sec->Name == ".rodata" || Sec->Name == ".data");
}

} // namespace SplatPortEngine::Recompiler::Analysis
