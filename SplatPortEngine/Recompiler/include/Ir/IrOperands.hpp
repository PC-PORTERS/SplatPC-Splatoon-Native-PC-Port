#pragma once

#include "Ir/VReg.hpp"
#include <cstdint>
#include <variant>

namespace SplatPortEngine::Recompiler::Ir {

struct ImmOp {
    uint64_t Value;
    bool operator==(const ImmOp&) const noexcept = default;
};

struct RegOp {
    VReg Reg;
    bool operator==(const RegOp&) const noexcept = default;
};

struct LabelOp {
    uint32_t BlockId;
    bool operator==(const LabelOp&) const noexcept = default;
};

using IrOperand = std::variant<ImmOp, RegOp, LabelOp>;

inline IrOperand Imm(uint64_t Val) {
    return ImmOp{Val};
}
inline IrOperand Reg(VReg R) {
    return RegOp{R};
}
inline IrOperand Label(uint32_t BlockId) {
    return LabelOp{BlockId};
}

} // namespace SplatPortEngine::Recompiler::Ir
