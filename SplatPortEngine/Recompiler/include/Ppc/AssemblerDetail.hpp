#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace SplatPortEngine::Recompiler::Ppc::Detail {

struct ParsedAsm {
    std::string MnemonicText;
    std::vector<std::string> Operands;
    uint32_t Address{};
    std::string* Error{};

    bool Fail(const std::string& Message) const;
    bool OperandCount(std::size_t Expected) const;
    bool Gpr(std::size_t Index, uint32_t& OutReg) const;
    bool Fpr(std::size_t Index, uint32_t& OutReg) const;
    bool Integer(std::size_t Index, int64_t& OutValue) const;
    bool U32(std::size_t Index, uint32_t& OutValue) const;
};

constexpr uint32_t EncodeD(uint32_t Opcode, uint32_t Reg, uint32_t Base, int64_t Immediate) {
    return (Opcode << 26) | ((Reg & 31u) << 21) | ((Base & 31u) << 16) | (static_cast<uint32_t>(Immediate) & 0xFFFFu);
}

constexpr uint32_t EncodeX(uint32_t Opcode, uint32_t Reg, uint32_t Ra, uint32_t Rb, uint32_t Xo, bool Rc = false) {
    return (Opcode << 26) | ((Reg & 31u) << 21) | ((Ra & 31u) << 16) | ((Rb & 31u) << 11) | ((Xo & 0x3FFu) << 1) |
           (Rc ? 1u : 0u);
}

constexpr uint32_t EncodeXo(uint32_t Opcode, uint32_t Reg, uint32_t Ra, uint32_t Rb, uint32_t Xo, bool Oe, bool Rc) {
    return (Opcode << 26) | ((Reg & 31u) << 21) | ((Ra & 31u) << 16) | ((Rb & 31u) << 11) | ((Xo & 0x1FFu) << 1) |
           (Oe ? (1u << 10) : 0u) | (Rc ? 1u : 0u);
}

constexpr uint32_t EncodeXl(uint32_t Bo, uint32_t Bi, uint32_t Xo, bool Lk) {
    return (19u << 26) | ((Bo & 31u) << 21) | ((Bi & 31u) << 16) | ((Xo & 0x3FFu) << 1) | (Lk ? 1u : 0u);
}

constexpr uint32_t EncodeSpr(uint32_t Opcode, uint32_t Reg, uint32_t SprNum, uint32_t Xo) {
    return (Opcode << 26) | ((Reg & 31u) << 21) | ((SprNum & 31u) << 16) | (((SprNum >> 5) & 31u) << 11) |
           ((Xo & 0x3FFu) << 1);
}

bool ParseInteger(std::string_view Text, int64_t& OutValue);
bool ParseU32(std::string_view Text, uint32_t& OutValue);
bool ParseGpr(const std::string& Text, uint32_t& OutReg);
bool ParseFpr(const std::string& Text, uint32_t& OutReg);
bool ParseCrField(const std::string& Text, uint32_t& OutField);
bool ParseMemory(const std::string& Text, int32_t& OutDisp, uint32_t& OutBase);
bool ParseSprName(const std::string& Text, uint32_t& OutSpr);
std::vector<std::string> SplitOperands(std::string_view Text);

bool FitsUnsigned(int64_t Value, unsigned Bits);
bool FitsImmediate16(int64_t Value);

bool AssembleBranch(const ParsedAsm& P, uint32_t& OutWord);
bool AssembleXForm(const ParsedAsm& P, uint32_t& OutWord);
bool AssembleRotate(const ParsedAsm& P, uint32_t& OutWord);
bool AssembleSpr(const ParsedAsm& P, uint32_t& OutWord);
bool AssembleFloat(const ParsedAsm& P, uint32_t& OutWord);

} // namespace SplatPortEngine::Recompiler::Ppc::Detail
