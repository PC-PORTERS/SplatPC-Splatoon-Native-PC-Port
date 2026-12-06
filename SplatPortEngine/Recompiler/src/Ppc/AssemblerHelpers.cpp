#include "Ppc/AssemblerDetail.hpp"
#include "Utils.hpp"
#include <limits>
#include <utility>

namespace SplatPortEngine::Recompiler::Ppc::Detail {

bool ParseInteger(std::string_view Text, int64_t& OutValue) {
    const std::string Raw = Utils::Trim(Text);
    std::size_t Pos = 0;
    bool Negative = false;
    if (!Raw.empty() && (Raw[0] == '+' || Raw[0] == '-')) {
        Negative = Raw[0] == '-';
        Pos = 1;
    }

    int Base = 10;
    if (Pos + 1 < Raw.size() && Raw[Pos] == '0' && (Raw[Pos + 1] == 'x' || Raw[Pos + 1] == 'X')) {
        Base = 16;
        Pos += 2;
    }
    if (Pos >= Raw.size()) return false;

    uint64_t Magnitude = 0;
    for (; Pos < Raw.size(); ++Pos) {
        const char Ch = Raw[Pos];
        int Digit = -1;
        if (Ch >= '0' && Ch <= '9')
            Digit = Ch - '0';
        else if (Base == 16 && Ch >= 'a' && Ch <= 'f')
            Digit = Ch - 'a' + 10;
        else if (Base == 16 && Ch >= 'A' && Ch <= 'F')
            Digit = Ch - 'A' + 10;
        if (Digit < 0) return false;
        if (Magnitude > (std::numeric_limits<uint64_t>::max() - uint64_t(Digit)) / uint64_t(Base)) return false;
        Magnitude = Magnitude * uint64_t(Base) + uint64_t(Digit);
    }

    if (Negative) {
        if (Magnitude > uint64_t(std::numeric_limits<int64_t>::max()) + 1u) return false;
        OutValue = Magnitude == uint64_t(std::numeric_limits<int64_t>::max()) + 1u ? std::numeric_limits<int64_t>::min()
                                                                                   : -static_cast<int64_t>(Magnitude);
    } else {
        if (Magnitude > uint64_t(std::numeric_limits<int64_t>::max())) return false;
        OutValue = static_cast<int64_t>(Magnitude);
    }
    return true;
}

bool ParseU32(std::string_view Text, uint32_t& OutValue) {
    int64_t Parsed = 0;
    if (!ParseInteger(Text, Parsed) || Parsed < 0 || Parsed > std::numeric_limits<uint32_t>::max()) return false;
    OutValue = static_cast<uint32_t>(Parsed);
    return true;
}

bool ParseGpr(const std::string& Text, uint32_t& OutReg) {
    const std::string Value = Utils::ToLower(Utils::Trim(Text));
    if (Value.size() < 2 || Value[0] != 'r') return false;
    int64_t Number = 0;
    if (!ParseInteger(std::string_view(Value).substr(1), Number) || Number < 0 || Number > 31) return false;
    OutReg = static_cast<uint32_t>(Number);
    return true;
}

bool ParseFpr(const std::string& Text, uint32_t& OutReg) {
    const std::string Value = Utils::ToLower(Utils::Trim(Text));
    if (Value.size() < 2 || Value[0] != 'f') return false;
    int64_t Number = 0;
    if (!ParseInteger(std::string_view(Value).substr(1), Number) || Number < 0 || Number > 31) return false;
    OutReg = static_cast<uint32_t>(Number);
    return true;
}

bool ParseCrField(const std::string& Text, uint32_t& OutField) {
    const std::string Value = Utils::ToLower(Utils::Trim(Text));
    if (Value.size() != 3 || Value.compare(0, 2, "cr") != 0 || Value[2] < '0' || Value[2] > '7') return false;
    OutField = static_cast<uint32_t>(Value[2] - '0');
    return true;
}

bool ParseMemory(const std::string& Text, int32_t& OutDisp, uint32_t& OutBase) {
    const std::string Value = Utils::Trim(Text);
    const auto Open = Value.find('(');
    const auto Close = Value.rfind(')');
    if (Open == std::string::npos || Close == std::string::npos || Close < Open) return false;
    if (!Utils::Trim(std::string_view(Value).substr(Close + 1)).empty()) return false;
    if (!ParseGpr(Value.substr(Open + 1, Close - Open - 1), OutBase)) return false;

    const std::string Offset = Utils::Trim(std::string_view(Value).substr(0, Open));
    if (Offset.empty()) {
        OutDisp = 0;
        return true;
    }
    int64_t Parsed = 0;
    if (!ParseInteger(Offset, Parsed) || Parsed < -32768 || Parsed > 32767) return false;
    OutDisp = static_cast<int32_t>(Parsed);
    return true;
}

bool ParseSprName(const std::string& Text, uint32_t& OutSpr) {
    static constexpr std::pair<const char*, uint32_t> Names[] = {
        {"xer", 1},     {"lr", 8},     {"ctr", 9},     {"dsisr", 18},  {"dar", 19},    {"dec", 22},    {"sdr1", 25},
        {"srr0", 26},   {"srr1", 27},  {"tbl", 268},   {"tbu", 269},   {"sprg0", 272}, {"sprg1", 273}, {"sprg2", 274},
        {"sprg3", 275}, {"pvr", 287},  {"hid0", 1008}, {"hid1", 1009}, {"hid2", 920},  {"gqr0", 912},  {"gqr1", 913},
        {"gqr2", 914},  {"gqr3", 915}, {"gqr4", 916},  {"gqr5", 917},  {"gqr6", 918},  {"gqr7", 919},
    };
    const std::string Value = Utils::ToLower(Utils::Trim(Text));
    for (const auto& [Name, Number] : Names) {
        if (Value == Name) {
            OutSpr = Number;
            return true;
        }
    }
    int64_t Number = 0;
    if (!ParseInteger(Value, Number) || Number < 0 || Number > 1023) return false;
    OutSpr = static_cast<uint32_t>(Number);
    return true;
}

std::vector<std::string> SplitOperands(std::string_view Text) {
    std::vector<std::string> Out;
    std::string Current;
    int Depth = 0;
    for (char Ch : Text) {
        if (Ch == '(') {
            ++Depth;
        } else if (Ch == ')' && Depth > 0) {
            --Depth;
        }
        if (Ch == ',' && Depth == 0) {
            Out.push_back(Utils::Trim(Current));
            Current.clear();
            continue;
        }
        Current.push_back(Ch);
    }
    if (!Utils::Trim(Current).empty()) Out.push_back(Utils::Trim(Current));
    return Out;
}

bool FitsUnsigned(int64_t Value, unsigned Bits) {
    return Value >= 0 && Value < (int64_t(1) << Bits);
}
bool FitsImmediate16(int64_t Value) {
    return Value >= -32768 && Value <= 65535;
}

bool ParsedAsm::Fail(const std::string& Message) const {
    if (Error) *Error = Message;
    return false;
}

bool ParsedAsm::OperandCount(std::size_t Expected) const {
    return Operands.size() == Expected;
}

bool ParsedAsm::Gpr(std::size_t Index, uint32_t& OutReg) const {
    return Index < Operands.size() && ParseGpr(Operands[Index], OutReg);
}

bool ParsedAsm::Fpr(std::size_t Index, uint32_t& OutReg) const {
    return Index < Operands.size() && ParseFpr(Operands[Index], OutReg);
}

bool ParsedAsm::Integer(std::size_t Index, int64_t& OutValue) const {
    return Index < Operands.size() && ParseInteger(Operands[Index], OutValue);
}

bool ParsedAsm::U32(std::size_t Index, uint32_t& OutValue) const {
    return Index < Operands.size() && ParseU32(Operands[Index], OutValue);
}

} // namespace SplatPortEngine::Recompiler::Ppc::Detail
