#include "Ppc/Assembler.hpp"
#include "Ppc/AssemblerDetail.hpp"
#include "Utils.hpp"

namespace SplatPortEngine::Recompiler::Ppc {
namespace Detail {

struct DFormSpec {
    const char* Name;
    uint32_t Opcode;
    bool Floating;
};

constexpr DFormSpec DForms[] = {
    {"lbz", 34, false},  {"lbzu", 35, false}, {"lhz", 40, false},  {"lhzu", 41, false}, {"lha", 42, false},
    {"lhau", 43, false}, {"lwz", 32, false},  {"lwzu", 33, false}, {"stb", 38, false},  {"stbu", 39, false},
    {"sth", 44, false},  {"sthu", 45, false}, {"stw", 36, false},  {"stwu", 37, false}, {"lmw", 46, false},
    {"stmw", 47, false}, {"lfs", 48, true},   {"lfsu", 49, true},  {"lfd", 50, true},   {"lfdu", 51, true},
    {"stfs", 52, true},  {"stfsu", 53, true}, {"stfd", 54, true},  {"stfdu", 55, true},
};

constexpr DFormSpec ImmediateForms[] = {
    {"mulli", 7, false},   {"subfic", 8, false}, {"addic", 12, false},
    {"addic.", 13, false}, {"addi", 14, false},  {"addis", 15, false},
};

static bool AssembleSystem(const ParsedAsm& P, uint32_t& OutWord) {
    if (P.MnemonicText == "nop") {
        OutWord = 0x60000000u;
        return true;
    }
    if (P.MnemonicText == "eieio") {
        OutWord = EncodeX(31, 0, 0, 0, 854);
        return true;
    }
    if (P.MnemonicText == "sync") {
        OutWord = 0x7C0004ACu;
        return true;
    }
    if (P.MnemonicText == "isync") {
        OutWord = 0x4C00012Cu;
        return true;
    }
    if (P.MnemonicText == "sc") {
        OutWord = 0x44000002u;
        return true;
    }
    if (P.MnemonicText == "rfi") {
        OutWord = 0x4C000064u;
        return true;
    }
    if (P.MnemonicText == "tlbsync") {
        OutWord = 0x7C00046Cu;
        return true;
    }
    return false;
}

static bool AssembleDForm(const ParsedAsm& P, uint32_t& OutWord) {
    for (const auto& Spec : DForms) {
        if (P.MnemonicText != Spec.Name) continue;
        if (!P.OperandCount(2)) return P.Fail(P.MnemonicText + " needs a register and a memory operand");
        uint32_t Reg = 0;
        if (!(Spec.Floating ? P.Fpr(0, Reg) : P.Gpr(0, Reg))) return P.Fail("bad register '" + P.Operands[0] + "'");
        int32_t Disp = 0;
        uint32_t Base = 0;
        if (!ParseMemory(P.Operands[1], Disp, Base)) return P.Fail("bad memory operand '" + P.Operands[1] + "'");
        OutWord = EncodeD(Spec.Opcode, Reg, Base, Disp);
        return true;
    }
    return false;
}

static bool AssembleImmediate(const ParsedAsm& P, uint32_t& OutWord) {
    if (P.MnemonicText == "li" || P.MnemonicText == "lis") {
        if (!P.OperandCount(2)) return P.Fail(P.MnemonicText + " needs a register and an immediate");
        uint32_t Reg = 0;
        int64_t Imm = 0;
        if (!P.Gpr(0, Reg)) return P.Fail("bad register '" + P.Operands[0] + "'");
        if (!P.Integer(1, Imm) || !FitsImmediate16(Imm)) return P.Fail("bad 16-bit immediate");
        OutWord = EncodeD(P.MnemonicText == "li" ? 14 : 15, Reg, 0, Imm);
        return true;
    }

    if (P.MnemonicText == "ori" || P.MnemonicText == "oris" || P.MnemonicText == "xori" || P.MnemonicText == "xoris" ||
        P.MnemonicText == "andi." || P.MnemonicText == "andis.") {
        if (!P.OperandCount(3)) return P.Fail(P.MnemonicText + " needs a destination, a source and an immediate");
        uint32_t Dst = 0, Src = 0;
        int64_t Imm = 0;
        if (!P.Gpr(0, Dst)) return P.Fail("bad register '" + P.Operands[0] + "'");
        if (!P.Gpr(1, Src)) return P.Fail("bad register '" + P.Operands[1] + "'");
        if (!P.Integer(2, Imm) || !FitsUnsigned(Imm, 16)) return P.Fail("bad 16-bit immediate");
        uint32_t Op = 24;
        if (P.MnemonicText == "oris")
            Op = 25;
        else if (P.MnemonicText == "xori")
            Op = 26;
        else if (P.MnemonicText == "xoris")
            Op = 27;
        else if (P.MnemonicText == "andi.")
            Op = 28;
        else if (P.MnemonicText == "andis.")
            Op = 29;
        OutWord = EncodeD(Op, Src, Dst, Imm);
        return true;
    }

    if (P.MnemonicText == "cmpwi" || P.MnemonicText == "cmpi" || P.MnemonicText == "cmplwi" ||
        P.MnemonicText == "cmpli") {
        const bool HasCr = P.OperandCount(3);
        if (!HasCr && !P.OperandCount(2)) return P.Fail(P.MnemonicText + " needs a register and an immediate");
        uint32_t Cr = 0, Reg = 0;
        int64_t Imm = 0;
        if (HasCr && !ParseCrField(P.Operands[0], Cr)) return P.Fail("bad condition register '" + P.Operands[0] + "'");
        if (!P.Gpr(HasCr ? 1u : 0u, Reg)) return P.Fail("bad register");
        if (!P.Integer(HasCr ? 2u : 1u, Imm) || !FitsImmediate16(Imm)) return P.Fail("bad 16-bit immediate");
        const uint32_t Op = (P.MnemonicText == "cmplwi" || P.MnemonicText == "cmpli") ? 10 : 11;
        OutWord = (Op << 26) | (Cr << 23) | (Reg << 16) | (static_cast<uint32_t>(Imm) & 0xFFFFu);
        return true;
    }

    for (const auto& Spec : ImmediateForms) {
        if (P.MnemonicText != Spec.Name) continue;
        if (!P.OperandCount(3)) return P.Fail(P.MnemonicText + " needs a register, a base register and an immediate");
        uint32_t Reg = 0, Base = 0;
        int64_t Imm = 0;
        if (!P.Gpr(0, Reg)) return P.Fail("bad register '" + P.Operands[0] + "'");
        if (!P.Gpr(1, Base)) return P.Fail("bad register '" + P.Operands[1] + "'");
        if (!P.Integer(2, Imm) || !FitsImmediate16(Imm)) return P.Fail("bad 16-bit immediate");
        OutWord = EncodeD(Spec.Opcode, Reg, Base, Imm);
        return true;
    }
    return false;
}

static bool AssembleCompare(const ParsedAsm& P, uint32_t& OutWord) {
    if (P.MnemonicText != "cmpw" && P.MnemonicText != "cmp" && P.MnemonicText != "cmplw" && P.MnemonicText != "cmpl")
        return false;
    const bool HasCr = P.OperandCount(3);
    if (!HasCr && !P.OperandCount(2)) return P.Fail(P.MnemonicText + " needs two registers");
    uint32_t Cr = 0, Ra = 0, Rb = 0;
    if (HasCr && !ParseCrField(P.Operands[0], Cr)) return P.Fail("bad condition register '" + P.Operands[0] + "'");
    if (!P.Gpr(HasCr ? 1u : 0u, Ra) || !P.Gpr(HasCr ? 2u : 1u, Rb)) return P.Fail("bad register");
    const uint32_t Xo = (P.MnemonicText == "cmplw" || P.MnemonicText == "cmpl") ? 32 : 0;
    OutWord = EncodeX(31, Cr << 2, Ra, Rb, Xo);
    return true;
}

static bool AssembleRaw(const ParsedAsm& P, uint32_t& OutWord) {
    if (P.MnemonicText != ".word" && P.MnemonicText != ".long" && P.MnemonicText != "word") return false;
    if (!P.OperandCount(1)) return P.Fail(P.MnemonicText + " needs one 32-bit value");
    if (!P.U32(0, OutWord)) return P.Fail("bad word value '" + P.Operands[0] + "'");
    return true;
}

} // namespace Detail

bool Assemble(std::string_view Text, uint32_t Address, uint32_t& OutWord, std::string* OutError) {
    const std::string Source = Utils::Trim(Text);
    const auto Split = Source.find_first_of(" \t");
    Detail::ParsedAsm Parser;
    Parser.MnemonicText = Utils::ToLower(Source.substr(0, Split));
    Parser.Operands = Split == std::string::npos ? std::vector<std::string>{}
                                                 : Detail::SplitOperands(std::string_view(Source).substr(Split + 1));
    Parser.Address = Address;
    Parser.Error = OutError;
    if (OutError) OutError->clear();
    if (Parser.MnemonicText.empty()) return Parser.Fail("empty instruction");

    const auto Failed = [OutError] { return OutError && !OutError->empty(); };
    if (Detail::AssembleRaw(Parser, OutWord) || Failed()) return !Failed();
    if (Detail::AssembleSystem(Parser, OutWord) || Failed()) return !Failed();
    if (Detail::AssembleBranch(Parser, OutWord) || Failed()) return !Failed();
    if (Detail::AssembleDForm(Parser, OutWord) || Failed()) return !Failed();
    if (Detail::AssembleImmediate(Parser, OutWord) || Failed()) return !Failed();
    if (Detail::AssembleCompare(Parser, OutWord) || Failed()) return !Failed();
    if (Detail::AssembleXForm(Parser, OutWord) || Failed()) return !Failed();
    if (Detail::AssembleRotate(Parser, OutWord) || Failed()) return !Failed();
    if (Detail::AssembleSpr(Parser, OutWord) || Failed()) return !Failed();
    if (Detail::AssembleFloat(Parser, OutWord) || Failed()) return !Failed();

    if (OutError) *OutError = "unsupported instruction '" + Source + "'";
    return false;
}

} // namespace SplatPortEngine::Recompiler::Ppc
