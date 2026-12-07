#include "Ppc/AssemblerDetail.hpp"

namespace SplatPortEngine::Recompiler::Ppc::Detail {

static bool EncodeBranch(const ParsedAsm& P, uint32_t Target, bool Absolute, bool Link, uint32_t& OutWord) {
    if (Target & 3u) return P.Fail("branch target is not 4-byte aligned");
    if (!Absolute) {
        const int32_t Delta = static_cast<int32_t>(Target - P.Address);
        if (Delta < -(1 << 25) || Delta > (1 << 25) - 4)
            return P.Fail("branch target is out of range; use ba/bla for an absolute branch");
        const uint32_t LiBits = (static_cast<uint32_t>(Delta) >> 2) & 0xFFFFFFu;
        OutWord = (18u << 26) | (LiBits << 2) | (Link ? 1u : 0u);
        return true;
    }
    // 24-bit LI only covers low/high sign-extended segments without wrapping.
    if (Target > 0x01FFFFFCu && Target < 0xFE000000u)
        return P.Fail("absolute branch target does not fit the 24-bit LI word field");
    const uint32_t LiBits = (Target >> 2) & 0xFFFFFFu;
    OutWord = (18u << 26) | (LiBits << 2) | 2u | (Link ? 1u : 0u);
    return true;
}

static bool EncodeConditionalBranch(const ParsedAsm& P, uint32_t Bo, uint32_t Bi, uint32_t Target, bool Absolute,
                                    bool Link, uint32_t& OutWord) {
    if (Target & 3u) return P.Fail("branch target is not 4-byte aligned");
    if (!Absolute) {
        const int32_t Delta = static_cast<int32_t>(Target - P.Address);
        if (Delta < -32768 || Delta > 32764)
            return P.Fail("branch target is out of range; use bca/bcla for an absolute branch");
        const uint32_t BdBits = (static_cast<uint32_t>(Delta) >> 2) & 0x3FFFu;
        OutWord = (16u << 26) | ((Bo & 31u) << 21) | ((Bi & 31u) << 16) | (BdBits << 2) | (Link ? 1u : 0u);
        return true;
    }
    if (Target > 0x7FFCu && Target < 0xFFFF8000u)
        return P.Fail("absolute conditional branch target does not fit the 14-bit BD word field");
    const uint32_t BdBits = (Target >> 2) & 0x3FFFu;
    OutWord = (16u << 26) | ((Bo & 31u) << 21) | ((Bi & 31u) << 16) | (BdBits << 2) | 2u | (Link ? 1u : 0u);
    return true;
}

bool AssembleBranch(const ParsedAsm& P, uint32_t& OutWord) {
    if (P.MnemonicText == "blr" || P.MnemonicText == "blrl" || P.MnemonicText == "bctr" || P.MnemonicText == "bctrl") {
        if (!P.OperandCount(0)) return P.Fail(P.MnemonicText + " takes no operands");
        const bool Link = P.MnemonicText.back() == 'l';
        const uint32_t Xo = P.MnemonicText.starts_with("bc") ? 528 : 16;
        OutWord = EncodeXl(20, 0, Xo, Link);
        return true;
    }

    if (P.MnemonicText == "b" || P.MnemonicText == "bl" || P.MnemonicText == "ba" || P.MnemonicText == "bla") {
        if (!P.OperandCount(1)) return P.Fail(P.MnemonicText + " needs a target address");
        uint32_t Target = 0;
        if (!P.U32(0, Target)) return P.Fail("bad branch target '" + P.Operands[0] + "'");
        return EncodeBranch(P, Target, P.MnemonicText == "ba" || P.MnemonicText == "bla",
                            P.MnemonicText == "bl" || P.MnemonicText == "bla", OutWord);
    }

    std::string MnemonicText = P.MnemonicText;
    bool Link = false;
    if (MnemonicText.size() > 1 && MnemonicText.back() == 'l') {
        MnemonicText.pop_back();
        Link = true;
    }

    if (MnemonicText == "bc" || MnemonicText == "bca") {
        if (!P.OperandCount(3)) return P.Fail(P.MnemonicText + " needs BO, BI and a target");
        uint32_t Bo = 0, Bi = 0, Target = 0;
        if (!P.U32(0, Bo) || Bo > 31) return P.Fail("bad BO '" + P.Operands[0] + "'");
        if (!P.U32(1, Bi) || Bi > 31) return P.Fail("bad BI '" + P.Operands[1] + "'");
        if (!P.U32(2, Target)) return P.Fail("bad branch target '" + P.Operands[2] + "'");
        return EncodeConditionalBranch(P, Bo, Bi, Target, MnemonicText == "bca", Link, OutWord);
    }

    if (MnemonicText == "bclr") {
        if (!P.OperandCount(2)) return P.Fail(P.MnemonicText + " needs BO and BI");
        uint32_t Bo = 0, Bi = 0;
        if (!P.U32(0, Bo) || Bo > 31) return P.Fail("bad BO '" + P.Operands[0] + "'");
        if (!P.U32(1, Bi) || Bi > 31) return P.Fail("bad BI '" + P.Operands[1] + "'");
        OutWord = EncodeXl(Bo, Bi, 16, Link);
        return true;
    }

    static constexpr struct {
        const char* Name;
        uint32_t Bo;
        uint32_t Bi;
    } Conditions[] = {
        {"beq", 12, 2}, {"bne", 4, 2},  {"blt", 12, 0}, {"bgt", 12, 1},  {"ble", 4, 1},
        {"bge", 4, 0},  {"bso", 12, 3}, {"bns", 4, 3},  {"bdnz", 16, 0}, {"bdz", 18, 0},
    };
    for (const auto& Cond : Conditions) {
        if (MnemonicText != Cond.Name) continue;
        const bool HasCr = P.OperandCount(2);
        if (!HasCr && !P.OperandCount(1)) return P.Fail(P.MnemonicText + " needs a target address");
        uint32_t Cr = 0, Target = 0;
        if (HasCr && !ParseCrField(P.Operands[0], Cr)) return P.Fail("bad condition register '" + P.Operands[0] + "'");
        if (!P.U32(HasCr ? 1u : 0u, Target)) return P.Fail("bad branch target '" + P.Operands[HasCr ? 1u : 0u] + "'");
        const uint32_t Bi = Cond.Name[1] == 'd' ? 0 : Cr * 4 + Cond.Bi;
        return EncodeConditionalBranch(P, Cond.Bo, Bi, Target, false, Link, OutWord);
    }
    return false;
}

} // namespace SplatPortEngine::Recompiler::Ppc::Detail
