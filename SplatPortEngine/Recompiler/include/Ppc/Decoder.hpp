#pragma once

#include "Ppc/Fields.hpp"
#include "Ppc/Mnemonics.hpp"
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace SplatPortEngine::Recompiler::Ppc {

struct Instruction {
    uint32_t Addr{0};
    uint32_t Word{0};
    Mnemonic MnemonicKind{Mnemonic::Unknown};
    InstrClass Class{InstrClass::Unknown};

    uint8_t Rd{0}, Ra{0}, Rb{0}, RcReg{0};
    uint8_t Crf{0};
    int32_t Imm{0};
    uint32_t Uimm{0};
    uint32_t Target{0};
    int32_t BranchOffset{0};
    bool Aa{false};
    bool Lk{false};
    bool Oe{false};
    bool Rc{false};
    uint8_t SprNum{0};
    uint8_t Sh{0}, Mb{0}, Me{0};
    uint8_t Bo{0}, Bi{0};

    bool IsBranch() const noexcept { return Class == InstrClass::Branch; }
    bool IsLoad() const noexcept { return Class == InstrClass::Load; }
    bool IsStore() const noexcept { return Class == InstrClass::Store; }
    bool IsFloat() const noexcept { return Class == InstrClass::Float; }
    bool IsNop() const noexcept { return MnemonicKind == Mnemonic::Nop; }

    bool IsUnconditionalBranch() const noexcept {
        return MnemonicKind == Mnemonic::B || MnemonicKind == Mnemonic::Ba || MnemonicKind == Mnemonic::Bl ||
               MnemonicKind == Mnemonic::Bla || MnemonicKind == Mnemonic::Bctr || MnemonicKind == Mnemonic::BctrL ||
               MnemonicKind == Mnemonic::Blr || MnemonicKind == Mnemonic::BlrL;
    }

    bool IsCall() const noexcept { return Lk; }
    bool IsReturn() const noexcept { return MnemonicKind == Mnemonic::Blr || MnemonicKind == Mnemonic::BlrL; }

    bool IsIndirectBranch() const noexcept {
        return MnemonicKind == Mnemonic::Bctr || MnemonicKind == Mnemonic::BctrL || MnemonicKind == Mnemonic::Blr ||
               MnemonicKind == Mnemonic::BlrL || MnemonicKind == Mnemonic::Bclr || MnemonicKind == Mnemonic::BclrL;
    }
};

std::optional<Instruction> Decode(uint32_t Word, uint32_t Pc) noexcept;
std::vector<Instruction> DecodeBlock(std::span<const uint8_t> Bytes, uint32_t BaseAddr);
std::string Disassemble(const Instruction& Insn);

} // namespace SplatPortEngine::Recompiler::Ppc
