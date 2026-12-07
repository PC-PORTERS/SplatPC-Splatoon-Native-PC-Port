#include "Ppc/AssemblerDetail.hpp"
#include <string_view>

namespace SplatPortEngine::Recompiler::Ppc::Detail {

struct XFormSpec {
    const char* Name;
    uint32_t Xo;
    bool Floating;
};

struct XoFormSpec {
    const char* Name;
    uint32_t Xo;
    bool SwapFields;
};

constexpr XFormSpec XForms[] = {
    {"lwzx", 23, false},    {"lwzux", 55, false},  {"lbzx", 87, false},   {"lbzux", 119, false}, {"lhzx", 279, false},
    {"lhzux", 311, false},  {"lhax", 343, false},  {"lhaux", 375, false}, {"stwx", 151, false},  {"stwux", 183, false},
    {"stbx", 215, false},   {"stbux", 247, false}, {"sthx", 407, false},  {"sthux", 439, false}, {"lwarx", 20, false},
    {"lfsx", 535, true},    {"lfsux", 567, true},  {"lfdx", 599, true},   {"lfdux", 631, true},  {"stfsx", 663, true},
    {"stfsux", 695, true},  {"stfdx", 727, true},  {"stfdux", 759, true}, {"stfiwx", 983, true}, {"lwbrx", 534, false},
    {"stwbrx", 662, false}, {"stwcx", 150, false},
};

constexpr XoFormSpec XoForms[] = {
    {"add", 266, false},   {"addc", 10, false},   {"adde", 138, false},  {"addme", 234, false},  {"addze", 202, false},
    {"subf", 40, false},   {"subfc", 8, false},   {"subfe", 136, false}, {"subfme", 232, false}, {"subfze", 200, false},
    {"neg", 104, false},   {"mullw", 235, false}, {"mulhw", 75, false},  {"mulhwu", 11, false},  {"divw", 491, false},
    {"divwu", 459, false}, {"and", 28, true},     {"andc", 60, true},    {"or", 444, true},      {"orc", 412, true},
    {"xor", 316, true},    {"nand", 476, true},   {"nor", 124, true},    {"eqv", 284, true},     {"slw", 24, true},
    {"srw", 536, true},    {"sraw", 792, true},   {"cntlzw", 26, true},  {"extsb", 954, true},   {"extsh", 922, true},
};

bool AssembleXForm(const ParsedAsm& P, uint32_t& OutWord) {
    std::string Name = P.MnemonicText;
    bool Rc = false;
    if (Name.size() > 1 && Name.back() == '.') {
        Name.pop_back();
        Rc = true;
    }

    for (const auto& Spec : XForms) {
        if (Name != Spec.Name) continue;
        if (!P.OperandCount(3)) return P.Fail(P.MnemonicText + " needs three registers");
        uint32_t Dst = 0, Ra = 0, Rb = 0;
        if (!(Spec.Floating ? P.Fpr(0, Dst) : P.Gpr(0, Dst))) return P.Fail("bad register '" + P.Operands[0] + "'");
        if (!P.Gpr(1, Ra)) return P.Fail("bad register '" + P.Operands[1] + "'");
        if (!P.Gpr(2, Rb)) return P.Fail("bad register '" + P.Operands[2] + "'");
        OutWord = EncodeX(31, Dst, Ra, Rb, Spec.Xo, Rc || Name == "stwcx");
        return true;
    }

    if (Name == "dcbz" || Name == "dcbf" || Name == "dcbst" || Name == "icbi") {
        if (!P.OperandCount(2)) return P.Fail(Name + " needs two registers");
        uint32_t Ra = 0, Rb = 0;
        if (!P.Gpr(0, Ra)) return P.Fail("bad register '" + P.Operands[0] + "'");
        if (!P.Gpr(1, Rb)) return P.Fail("bad register '" + P.Operands[1] + "'");
        const uint32_t Xo = Name == "dcbf" ? 86 : Name == "dcbst" ? 54 : Name == "icbi" ? 982 : 1014;
        OutWord = EncodeX(31, 0, Ra, Rb, Xo);
        return true;
    }

    if (Name == "mr" || Name == "not") {
        if (!P.OperandCount(2)) return P.Fail(P.MnemonicText + " needs a destination and a source register");
        uint32_t Dst = 0, Src = 0;
        if (!P.Gpr(0, Dst)) return P.Fail("bad register '" + P.Operands[0] + "'");
        if (!P.Gpr(1, Src)) return P.Fail("bad register '" + P.Operands[1] + "'");
        OutWord = EncodeX(31, Src, Dst, Src, Name == "mr" ? 444 : 124, Rc);
        return true;
    }

    for (const auto& Spec : XoForms) {
        if (Name != Spec.Name) continue;
        const std::string_view View = Spec.Name;
        const bool Unary = View == "neg" || View == "addme" || View == "addze" || View == "subfme" ||
                           View == "subfze" || View == "cntlzw" || View == "extsb" || View == "extsh";
        if (Unary) {
            if (!P.OperandCount(2)) return P.Fail(P.MnemonicText + " needs a destination and a source register");
            uint32_t Dst = 0, Src = 0;
            if (!P.Gpr(0, Dst)) return P.Fail("bad register '" + P.Operands[0] + "'");
            if (!P.Gpr(1, Src)) return P.Fail("bad register '" + P.Operands[1] + "'");
            OutWord =
                Spec.SwapFields ? EncodeX(31, Src, Dst, 0, Spec.Xo, Rc) : EncodeXo(31, Dst, Src, 0, Spec.Xo, false, Rc);
            return true;
        }
        if (!P.OperandCount(3)) return P.Fail(P.MnemonicText + " needs three registers");
        uint32_t Dst = 0, Ra = 0, Rb = 0;
        if (!P.Gpr(0, Dst)) return P.Fail("bad register '" + P.Operands[0] + "'");
        if (!P.Gpr(1, Ra)) return P.Fail("bad register '" + P.Operands[1] + "'");
        if (!P.Gpr(2, Rb)) return P.Fail("bad register '" + P.Operands[2] + "'");
        OutWord =
            Spec.SwapFields ? EncodeX(31, Ra, Dst, Rb, Spec.Xo, Rc) : EncodeXo(31, Dst, Ra, Rb, Spec.Xo, false, Rc);
        return true;
    }
    return false;
}

bool AssembleRotate(const ParsedAsm& P, uint32_t& OutWord) {
    std::string Name = P.MnemonicText;
    bool Rc = false;
    if (Name.size() > 1 && Name.back() == '.') {
        Name.pop_back();
        Rc = true;
    }
    if (Name != "rlwinm" && Name != "rlwimi" && Name != "rlwnm" && Name != "srawi") return false;

    if (Name == "srawi") {
        if (!P.OperandCount(3)) return P.Fail(P.MnemonicText + " needs a destination, a source and a shift");
        uint32_t Dst = 0, Src = 0;
        int64_t Shift = 0;
        if (!P.Gpr(0, Dst)) return P.Fail("bad register '" + P.Operands[0] + "'");
        if (!P.Gpr(1, Src)) return P.Fail("bad register '" + P.Operands[1] + "'");
        if (!P.Integer(2, Shift) || Shift < 0 || Shift > 31) return P.Fail("bad shift amount");
        OutWord = EncodeX(31, Src, Dst, static_cast<uint32_t>(Shift), 824, Rc);
        return true;
    }

    if (!P.OperandCount(5)) return P.Fail(P.MnemonicText + " needs a destination, a source, a shift and two masks");
    uint32_t Dst = 0, Src = 0, ShiftOrReg = 0;
    int64_t Mb = 0, Me = 0;
    if (!P.Gpr(0, Dst)) return P.Fail("bad register '" + P.Operands[0] + "'");
    if (!P.Gpr(1, Src)) return P.Fail("bad register '" + P.Operands[1] + "'");
    if (Name == "rlwnm") {
        if (!P.Gpr(2, ShiftOrReg)) return P.Fail("bad register '" + P.Operands[2] + "'");
    } else {
        int64_t Shift = 0;
        if (!P.Integer(2, Shift) || Shift < 0 || Shift > 31) return P.Fail("bad shift amount");
        ShiftOrReg = static_cast<uint32_t>(Shift);
    }
    if (!P.Integer(3, Mb) || Mb < 0 || Mb > 31) return P.Fail("bad mask begin");
    if (!P.Integer(4, Me) || Me < 0 || Me > 31) return P.Fail("bad mask end");
    const uint32_t Op = Name == "rlwimi" ? 20 : Name == "rlwnm" ? 23 : 21;
    OutWord = (Op << 26) | (Src << 21) | (Dst << 16) | (ShiftOrReg << 11) | (static_cast<uint32_t>(Mb) << 6) |
              (static_cast<uint32_t>(Me) << 1) | (Rc ? 1u : 0u);
    return true;
}

bool AssembleSpr(const ParsedAsm& P, uint32_t& OutWord) {
    for (const char* Alias : {"mflr", "mfctr", "mfxer", "mtlr", "mtctr", "mtxer"}) {
        if (P.MnemonicText != Alias) continue;
        if (!P.OperandCount(1)) return P.Fail(P.MnemonicText + " needs one register");
        uint32_t Reg = 0;
        if (!P.Gpr(0, Reg)) return P.Fail("bad register '" + P.Operands[0] + "'");
        const uint32_t SprNum = P.MnemonicText.ends_with("lr") ? 8 : P.MnemonicText.ends_with("ctr") ? 9 : 1;
        OutWord = EncodeSpr(31, Reg, SprNum, P.MnemonicText[1] == 't' ? 467 : 339);
        return true;
    }

    if (P.MnemonicText == "mfspr") {
        if (!P.OperandCount(2)) return P.Fail("mfspr needs a register and an SPR");
        uint32_t Reg = 0, SprNum = 0;
        if (!P.Gpr(0, Reg) || !ParseSprName(P.Operands[1], SprNum)) return P.Fail("bad mfspr operand");
        OutWord = EncodeSpr(31, Reg, SprNum, 339);
        return true;
    }
    if (P.MnemonicText == "mtspr") {
        if (!P.OperandCount(2)) return P.Fail("mtspr needs an SPR and a register");
        uint32_t SprNum = 0, Reg = 0;
        if (!ParseSprName(P.Operands[0], SprNum) || !P.Gpr(1, Reg)) return P.Fail("bad mtspr operand");
        OutWord = EncodeSpr(31, Reg, SprNum, 467);
        return true;
    }
    if (P.MnemonicText == "mfcr") {
        if (!P.OperandCount(1)) return P.Fail("mfcr needs a register");
        uint32_t Reg = 0;
        if (!P.Gpr(0, Reg)) return P.Fail("bad register '" + P.Operands[0] + "'");
        OutWord = EncodeX(31, Reg, 0, 0, 19);
        return true;
    }
    return false;
}

bool AssembleFloat(const ParsedAsm& P, uint32_t& OutWord) {
    if (P.MnemonicText == "fcmpu" || P.MnemonicText == "fcmpo") {
        const bool HasCr = P.OperandCount(3);
        if (!HasCr && !P.OperandCount(2)) return P.Fail(P.MnemonicText + " needs two floating-point registers");
        uint32_t Cr = 0, Fa = 0, Fb = 0;
        if (HasCr && !ParseCrField(P.Operands[0], Cr)) return P.Fail("bad condition register '" + P.Operands[0] + "'");
        if (!P.Fpr(HasCr ? 1u : 0u, Fa) || !P.Fpr(HasCr ? 2u : 1u, Fb)) return P.Fail("bad floating-point register");
        OutWord = EncodeX(63, Cr << 2, Fa, Fb, P.MnemonicText == "fcmpo" ? 32 : 0);
        return true;
    }

    std::string Name = P.MnemonicText;
    bool Rc = false;
    if (Name.size() > 1 && Name.back() == '.') {
        Name.pop_back();
        Rc = true;
    }

    static constexpr struct {
        const char* Name;
        uint32_t Xo;
    } XFloatForms[] = {{"frsp", 12},  {"fctiw", 14},  {"fctiwz", 15}, {"fneg", 40},
                       {"fabs", 264}, {"fnabs", 136}, {"fmr", 72}};
    for (const auto& Spec : XFloatForms) {
        if (Name != Spec.Name) continue;
        if (!P.OperandCount(2)) return P.Fail(P.MnemonicText + " needs two floating-point registers");
        uint32_t Dst = 0, Src = 0;
        if (!P.Fpr(0, Dst) || !P.Fpr(1, Src)) return P.Fail("bad floating-point register");
        OutWord = EncodeX(63, Dst, 0, Src, Spec.Xo, Rc);
        return true;
    }

    static constexpr struct {
        const char* Name;
        uint32_t Opcode;
        uint32_t Xo;
        bool HasA;
        bool ThirdIsC;
    } AFloatForms[] = {
        {"fdivs", 59, 18, true, false},   {"fsubs", 59, 20, true, false}, {"fadds", 59, 21, true, false},
        {"fsqrts", 59, 22, false, false}, {"fmuls", 59, 25, true, true},  {"fdiv", 63, 18, true, false},
        {"fsub", 63, 20, true, false},    {"fadd", 63, 21, true, false},  {"fsqrt", 63, 22, false, false},
        {"fmul", 63, 25, true, true},
    };
    for (const auto& Spec : AFloatForms) {
        if (Name != Spec.Name) continue;
        const std::size_t Expected = Spec.HasA ? 3 : 2;
        if (!P.OperandCount(Expected)) return P.Fail(P.MnemonicText + " has the wrong number of operands");
        uint32_t Dst = 0, Fa = 0, Third = 0;
        if (!P.Fpr(0, Dst) || !P.Fpr(Expected - 1, Third)) return P.Fail("bad floating-point register");
        if (Spec.HasA && !P.Fpr(1, Fa)) return P.Fail("bad floating-point register");
        const uint32_t Fb = Spec.ThirdIsC ? 0 : Third;
        const uint32_t Fc = Spec.ThirdIsC ? Third : 0;
        OutWord =
            (Spec.Opcode << 26) | (Dst << 21) | (Fa << 16) | (Fb << 11) | (Fc << 6) | (Spec.Xo << 1) | (Rc ? 1u : 0u);
        return true;
    }
    return false;
}

} // namespace SplatPortEngine::Recompiler::Ppc::Detail
