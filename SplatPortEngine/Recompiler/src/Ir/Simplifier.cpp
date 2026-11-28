#include "Ir/OptimizerDetail.hpp"
#include <unordered_map>

namespace SplatPortEngine::Recompiler::Ir {
namespace Detail {

struct VRegHash {
    size_t operator()(const VReg& V) const { return (size_t(V.Kind) << 32) ^ size_t(V.Index); }
};

struct OperandKey {
    Opcode Op;
    std::vector<IrOperand> Operands;
    bool operator==(const OperandKey& O) const { return Op == O.Op && Operands == O.Operands; }
    bool References(const VReg& R) const {
        for (const auto& Opnd : Operands) {
            if (const auto* RegVal = std::get_if<RegOp>(&Opnd)) {
                if (RegVal->Reg == R) return true;
            }
        }
        return false;
    }
};

struct OperandKeyHash {
    size_t operator()(const OperandKey& K) const {
        size_t H = size_t(K.Op) * 0x9E3779B97F4A7C15ull;
        for (const auto& Opnd : K.Operands) {
            if (const auto* ImmVal = std::get_if<ImmOp>(&Opnd))
                H ^= std::hash<uint64_t>{}(ImmVal->Value + 0x9E3779B97F4A7C15ull + (H << 6) + (H >> 2));
            else if (const auto* RegVal = std::get_if<RegOp>(&Opnd))
                H ^= std::hash<uint64_t>{}((uint64_t(RegVal->Reg.Kind) << 32 | RegVal->Reg.Index) +
                                           0x9E3779B97F4A7C15ull + (H << 6) + (H >> 2));
            else if (const auto* Lbl = std::get_if<LabelOp>(&Opnd))
                H ^= std::hash<uint64_t>{}(Lbl->BlockId + 0x9E3779B97F4A7C15ull + (H << 6) + (H >> 2));
        }
        return H;
    }
};

struct Canon {
    enum class Kind { Self, Alias, Const } KindValue{Kind::Self};
    IrOperand Value{};
};

class Simplifier {
public:
    explicit Simplifier(IrFunction& InFunc) : Func(InFunc) {}

    void Run() {
        for (const auto& Block : Func.Blocks) {
            for (const auto& Instr : Block.Instrs) {
                for (const auto& Opnd : Instr.Operands) {
                    if (const auto* R = std::get_if<RegOp>(&Opnd)) ++TotalUses[R->Reg];
                }
            }
        }
        for (auto& Block : Func.Blocks) RewriteBlock(Block);
        DropDead();
    }

private:
    IrOperand Resolve(const IrOperand& Opnd) const {
        const auto* R = std::get_if<RegOp>(&Opnd);
        if (!R || R->Reg.Kind != RegKind::Temp) return Opnd;
        auto It = CanonMap.find(R->Reg);
        if (It == CanonMap.end() || It->second.KindValue == Canon::Kind::Self) return Opnd;
        return Resolve(It->second.Value);
    }

    static void MakeNop(IrInstr& Instr) {
        Instr.Op = Opcode::Nop;
        Instr.Result.reset();
        Instr.Operands.clear();
    }

    void RewriteBlock(BasicBlock& Block) {
        std::unordered_map<OperandKey, VReg, OperandKeyHash> Available;
        std::unordered_map<VReg, uint32_t, VRegHash> BlockUses;
        for (const auto& Instr : Block.Instrs) {
            for (const auto& Opnd : Instr.Operands) {
                if (const auto* R = std::get_if<RegOp>(&Opnd)) ++BlockUses[R->Reg];
            }
        }
        auto BlockLocal = [&](VReg V) { return BlockUses[V] == TotalUses[V]; };

        for (auto& Instr : Block.Instrs) {
            for (auto& Opnd : Instr.Operands) Opnd = Resolve(Opnd);
            if (!IsDroppable(Instr.Op) && Instr.Op != Opcode::Nop) Available.clear();

            if (Instr.Result && Instr.Result->Kind != RegKind::Temp) {
                for (auto It = Available.begin(); It != Available.end();)
                    It = It->first.References(*Instr.Result) ? Available.erase(It) : std::next(It);
            }
            if (!Instr.Result || Instr.Result->Kind != RegKind::Temp) continue;
            const VReg Result = *Instr.Result;

            if (IsFoldable(Instr.Op) && !Instr.Operands.empty()) {
                std::vector<uint64_t> Consts;
                for (const auto& Opnd : Instr.Operands) {
                    const auto* ImmVal = std::get_if<ImmOp>(&Opnd);
                    if (!ImmVal) {
                        Consts.clear();
                        break;
                    }
                    Consts.push_back(ImmVal->Value);
                }
                if (Consts.size() == Instr.Operands.size()) {
                    if (auto Value = FoldConstants(Instr.Op, Consts)) {
                        CanonMap[Result] = {Canon::Kind::Const, Imm(*Value)};
                        MakeNop(Instr);
                        continue;
                    }
                }
            }

            if (IsFoldable(Instr.Op) && !Instr.Operands.empty()) {
                auto AliasTo = [&](const IrOperand& Val) {
                    const bool IsConst = std::get_if<ImmOp>(&Val) != nullptr;
                    const bool IsTemp = std::get_if<RegOp>(&Val) && std::get<RegOp>(Val).Reg.Kind == RegKind::Temp;
                    if (IsConst)
                        CanonMap[Result] = {Canon::Kind::Const, Val};
                    else if (IsTemp && BlockLocal(Result))
                        CanonMap[Result] = {Canon::Kind::Alias, Val};
                    else {
                        CanonMap[Result] = {Canon::Kind::Self, Reg(Result)};
                        return;
                    }
                    MakeNop(Instr);
                };
                if (Instr.Op == Opcode::Move) {
                    AliasTo(Instr.Operands[0]);
                    continue;
                }
                auto ImmIs = [&](size_t I, uint64_t V) {
                    const auto* ImmVal = std::get_if<ImmOp>(&Instr.Operands[I]);
                    return ImmVal && ImmVal->Value == V;
                };
                if (Instr.Operands.size() == 2 &&
                    (Instr.Op == Opcode::Add || Instr.Op == Opcode::Sub || Instr.Op == Opcode::Or ||
                     Instr.Op == Opcode::Shl || Instr.Op == Opcode::Shr || Instr.Op == Opcode::Sar) &&
                    ImmIs(1, 0)) {
                    AliasTo(Instr.Operands[0]);
                    continue;
                }
                if (Instr.Op == Opcode::Add && Instr.Operands.size() == 2 && ImmIs(0, 0)) {
                    AliasTo(Instr.Operands[1]);
                    continue;
                }
                if (Instr.Op == Opcode::And && Instr.Operands.size() == 2 && ImmIs(1, 0xFFFFFFFFu)) {
                    AliasTo(Instr.Operands[0]);
                    continue;
                }
            }

            if (IsShareable(Instr.Op) && BlockLocal(Result)) {
                OperandKey Key{Instr.Op, Instr.Operands};
                auto It = Available.find(Key);
                if (It != Available.end()) {
                    CanonMap[Result] = {Canon::Kind::Alias, Reg(It->second)};
                    MakeNop(Instr);
                    continue;
                }
                Available.emplace(std::move(Key), Result);
            }
            CanonMap[Result] = {Canon::Kind::Self, Reg(Result)};
        }
    }

    void DropDead() {
        std::unordered_map<VReg, uint32_t, VRegHash> Uses;
        for (const auto& Block : Func.Blocks) {
            for (const auto& Instr : Block.Instrs) {
                for (const auto& Opnd : Instr.Operands) {
                    if (const auto* R = std::get_if<RegOp>(&Opnd)) ++Uses[R->Reg];
                }
            }
        }
        for (auto& Block : Func.Blocks) {
            for (auto& Instr : Block.Instrs) {
                if (Instr.Result && Instr.Result->Kind == RegKind::Temp && IsDroppable(Instr.Op) &&
                    Uses[*Instr.Result] == 0) {
                    MakeNop(Instr);
                }
            }
        }
    }

    IrFunction& Func;
    std::unordered_map<VReg, Canon, VRegHash> CanonMap;
    std::unordered_map<VReg, uint32_t, VRegHash> TotalUses;
};

void RunSimplifier(IrFunction& Func) {
    Simplifier(Func).Run();
}

} // namespace Detail

void OptimizeFunction(IrFunction& Func) {
    Detail::RunSimplifier(Func);
    Detail::FuseCompareBranches(Func);
    Detail::RunSimplifier(Func);
}

} // namespace SplatPortEngine::Recompiler::Ir
