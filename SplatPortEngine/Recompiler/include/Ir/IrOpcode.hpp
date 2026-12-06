#pragma once

#include <cstdint>

namespace SplatPortEngine::Recompiler::Ir {

enum class Opcode : uint16_t {
    // Control flow
    Jump,
    Branch,
    IndirectJump,
    Call,
    ConditionalCall,
    IndirectCall,
    Return,
    ConditionalReturn,
    // Fused compare-and-branch: pred = kind<<4 | cr_bit<<1 | sense.
    BranchCmp,
    ConditionalReturnCmp,
    ConditionalCallCmp,

    // Integer arithmetic
    Add,
    Sub,
    Mul,
    MulHigh,
    MulHighU,
    Div,
    DivU,
    Neg,
    Abs,

    // Bitwise
    And,
    Or,
    Xor,
    Not,
    Shl,
    Shr,
    Sar,
    RotLeft,
    RotRight,
    CountLeadingZeros,
    CountLeadingOnes,
    PopCount,
    ExtractBits,

    // Comparison
    CmpSigned,
    CmpUnsigned,
    CmpFloat,

    // Memory
    Load8,
    Load8S,
    Load16,
    Load16S,
    Load32,
    LoadReserve32,
    Load64,
    LoadFloat32,
    LoadFloat64,
    Load16Reversed,
    Load32Reversed,
    Store8,
    Store16,
    Store32,
    StoreConditional32,
    Store64,
    StoreFloat32,
    StoreFloat64,
    StoreFloatInteger32,
    Store16Reversed,
    Store32Reversed,
    Zero32Bytes,
    PairedSingle,
    PairedFill,
    Trap,

    // Register transfer & carry helpers
    Move,
    ZeroExtend,
    SignExtend,
    AddCarryIn,
    CarryFromAdd,
    SarResult,
    SarCarryOut,

    // Floating point
    FSelect,
    FAdd,
    FSub,
    FMul,
    FDiv,
    FNeg,
    FAbs,
    FSqrt,
    FRound,
    FMadd,
    FMsub,
    FNmadd,
    FNmsub,
    FCvtToInt,
    FCvtToIntZero,
    FCvtFromInt,
    FCvtPrecision,

    // Misc
    Nop,
    Phi,
    Undefined,
};

} // namespace SplatPortEngine::Recompiler::Ir
