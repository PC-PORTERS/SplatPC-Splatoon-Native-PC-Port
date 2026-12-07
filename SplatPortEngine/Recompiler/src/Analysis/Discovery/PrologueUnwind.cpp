#include "Analysis/DiscoveryDetail.hpp"
#include <algorithm>
#include <array>
#include <map>
#include <tuple>
#include <vector>

namespace SplatPortEngine::Recompiler::Analysis::Detail {

using Ppc::Mnemonic;

namespace UnwindInternal {

struct State {
    uint32_t Pc{0};
    uint32_t LoadedLr{0};
    uint32_t Restored{0};
    bool LrRestored{false};
    std::array<uint32_t, 32> Constants{};
    uint32_t Known{0};
    uint32_t CtrCount{0};

    void Forget(unsigned Reg) {
        const uint32_t Bit = uint32_t{1} << Reg;
        LoadedLr &= ~Bit;
        Restored &= ~Bit;
        Known &= ~Bit;
        Constants[Reg] = 0;
    }
};

} // namespace UnwindInternal

bool CheckTailReturn(const FrameProofContext& Ctx, uint32_t EpiloguePc);
bool ScanPrologueSavesAndBody(FrameProofContext& Ctx, uint8_t CaptureReg, uint32_t& OutProofPc);

uint32_t VerifyPostStackPrologue(const FrameProofContext& Seed, uint8_t CaptureReg) {
    FrameProofContext Ctx = Seed;
    uint32_t ProofPc = Ctx.Start;
    auto Rejected = [&](std::string Reason, uint32_t Pc) {
        if (Ctx.Config.FrameAuditCallback)
            Ctx.Config.FrameAuditCallback({Ctx.Start, Ctx.StackPc, Pc, std::move(Reason), false});
        return Ctx.StackPc;
    };

    if (!ScanPrologueSavesAndBody(Ctx, CaptureReg, ProofPc)) return Rejected("frame_structure_or_unwind", ProofPc);

    using FrameKey = std::tuple<uint32_t, uint32_t, uint32_t, bool>;
    std::vector<UnwindInternal::State> Pending{{Ctx.Body, 0, 0, false}};
    std::map<FrameKey, UnwindInternal::State> Visited;
    bool Returned = false;

    while (!Pending.empty()) {
        auto S = Pending.back();
        Pending.pop_back();
        if (uint64_t(S.Pc) >= uint64_t(Ctx.Start) + 512 || S.Pc < Ctx.Body || (S.Pc & 3))
            return Rejected("frame_structure_or_unwind", ProofPc);

        const FrameKey Key{S.Pc, S.LoadedLr, S.Restored, S.LrRestored};
        if (auto [Found, Inserted] = Visited.emplace(Key, S); !Inserted) {
            auto Joined = Found->second;
            Joined.Known &= S.Known;
            for (unsigned Reg = 0; Reg < 32; ++Reg) {
                const uint32_t Bit = uint32_t{1} << Reg;
                if (Joined.Constants[Reg] != S.Constants[Reg]) Joined.Known &= ~Bit;
                if (!(Joined.Known & Bit)) Joined.Constants[Reg] = 0;
            }
            if (Joined.CtrCount != S.CtrCount) Joined.CtrCount = 0;
            if (Joined.Known == Found->second.Known && Joined.Constants == Found->second.Constants &&
                Joined.CtrCount == Found->second.CtrCount)
                continue;
            Found->second = Joined;
            S = Joined;
        }
        if (Visited.size() > 128) return Rejected("frame_structure_or_unwind", ProofPc);

        ProofPc = S.Pc;
        const auto Insn = Ctx.DecodeAt(S.Pc);
        if (!Insn || Insn->MnemonicKind == Mnemonic::Unknown) return Rejected("frame_structure_or_unwind", ProofPc);

        if (Insn->MnemonicKind == Mnemonic::AddI && Insn->Rd == 1 && Insn->Ra == 1) {
            if (Insn->Imm != Ctx.Frame || !S.LrRestored || S.Restored != Ctx.SavedMask || !CheckTailReturn(Ctx, S.Pc))
                return Rejected("frame_structure_or_unwind", ProofPc);
            Returned = true;
            continue;
        }

        if (Insn->MnemonicKind == Mnemonic::MtCtr) {
            const uint32_t Val = S.Constants[Insn->Rd];
            S.CtrCount = (S.Known & (uint32_t{1} << Insn->Rd)) && Val && Val <= 0x7FFFFFFFu ? Val : 0;
        } else if (Insn->MnemonicKind == Mnemonic::MtLr) {
            if (!(S.LoadedLr & (uint32_t{1} << Insn->Rd))) return Rejected("frame_structure_or_unwind", ProofPc);
            S.LrRestored = true;
        } else if (Insn->MnemonicKind == Mnemonic::Bl || Insn->MnemonicKind == Mnemonic::Bla ||
                   Insn->MnemonicKind == Mnemonic::BctrL) {
            S.LoadedLr = 0;
            S.LrRestored = false;
            S.CtrCount = 0;
            for (unsigned R = 0; R < 13; ++R) {
                if (R != 1 && R != 2) S.Forget(R);
            }
        } else if (Insn->MnemonicKind == Mnemonic::B || Insn->MnemonicKind == Mnemonic::Ba ||
                   Insn->MnemonicKind == Mnemonic::Bc || Insn->MnemonicKind == Mnemonic::Bca) {
            if (Insn->Target <= S.Pc) {
                if (AnalyzeSentinelBackedge(Ctx, *Insn)) {
                    if (S.LoadedLr || S.Restored || S.LrRestored) return Rejected("frame_structure_or_unwind", ProofPc);
                    auto Repeat = S;
                    Repeat.Pc = Insn->Target;
                    Pending.push_back(Repeat);
                    S.Pc += 4;
                    Pending.push_back(S);
                    continue;
                }
                if ((Insn->MnemonicKind != Mnemonic::Bc && Insn->MnemonicKind != Mnemonic::Bca) ||
                    (Insn->Bo & ~1u) != 16 || !S.CtrCount || Insn->Target < Ctx.Body || Insn->Target == S.Pc)
                    return Rejected("frame_structure_or_unwind", ProofPc);
                const auto Loop = AnalyzeCountedLoop(Ctx, *Insn);
                if (!Loop) return Rejected("counted_loop_effect_or_control", ProofPc);
                for (unsigned R = 0; R < 32; ++R) {
                    if (Loop->Changed & (uint32_t{1} << R)) S.Forget(R);
                }
                S.CtrCount = 0;
                for (uint32_t Target : Loop->Exits) {
                    auto Exit = S;
                    Exit.Pc = Target;
                    Pending.push_back(Exit);
                }
                continue;
            }
            if (!(Insn->Bo & 4u) && (Insn->MnemonicKind == Mnemonic::Bc || Insn->MnemonicKind == Mnemonic::Bca))
                S.CtrCount = 0;
            auto BranchState = S;
            BranchState.Pc = Insn->Target;
            Pending.push_back(BranchState);
            if (Insn->MnemonicKind == Mnemonic::B || Insn->MnemonicKind == Mnemonic::Ba) continue;
        } else if (Insn->MnemonicKind == Mnemonic::Stw || Insn->MnemonicKind == Mnemonic::Sth ||
                   Insn->MnemonicKind == Mnemonic::Stb || Insn->MnemonicKind == Mnemonic::StbU ||
                   Insn->MnemonicKind == Mnemonic::SthU || Insn->MnemonicKind == Mnemonic::StwU) {
            const bool Upd = Insn->MnemonicKind == Mnemonic::StbU || Insn->MnemonicKind == Mnemonic::SthU ||
                             Insn->MnemonicKind == Mnemonic::StwU;
            if (Upd) {
                if (Insn->Ra == 0 || Insn->Ra == 1 || Insn->Ra == 2 || Insn->Ra == 13 ||
                    (Insn->Ra >= 14 && !(Ctx.SavedMask & (uint32_t{1} << Insn->Ra))))
                    return Rejected("frame_structure_or_unwind", ProofPc);
                S.Forget(Insn->Ra);
            } else if (Insn->Ra == 1) {
                const int32_t Width = Insn->MnemonicKind == Mnemonic::Stw   ? 4
                                      : Insn->MnemonicKind == Mnemonic::Sth ? 2
                                                                            : 1;
                auto Overlaps = [&](int32_t Slot) {
                    return Slot != -1 && Insn->Imm < Slot + 4 && Insn->Imm + Width > Slot;
                };
                if (Overlaps(Ctx.LrSlot) || std::any_of(Ctx.Slots.begin(), Ctx.Slots.end(), Overlaps))
                    return Rejected("frame_structure_or_unwind", ProofPc);
            }
        } else if (Insn->MnemonicKind == Mnemonic::Lmw) {
            if (Insn->Ra != 1 || Insn->Rd < 14) return Rejected("frame_structure_or_unwind", ProofPc);
            for (unsigned R = Insn->Rd; R < 32; ++R) {
                if (Ctx.Slots[R] != Insn->Imm + int32_t(4 * (R - Insn->Rd)))
                    return Rejected("frame_structure_or_unwind", ProofPc);
                S.Forget(R);
                S.Restored |= uint32_t{1} << R;
            }
        } else if (Insn->MnemonicKind == Mnemonic::Lfs || Insn->MnemonicKind == Mnemonic::Lfd) {
            if (Insn->Rd >= 14) return Rejected("unsaved_fpr_write", ProofPc);
        } else if (Insn->MnemonicKind == Mnemonic::LfsU || Insn->MnemonicKind == Mnemonic::LfdU ||
                   Insn->MnemonicKind == Mnemonic::StfsU || Insn->MnemonicKind == Mnemonic::StfdU) {
            const bool Load = Insn->MnemonicKind == Mnemonic::LfsU || Insn->MnemonicKind == Mnemonic::LfdU;
            if (Load && Insn->Rd >= 14) return Rejected("unsaved_fpr_write", ProofPc);
            if (Insn->Ra < 3 || Insn->Ra > 12) return Rejected("frame_structure_or_unwind", ProofPc);
            S.Forget(Insn->Ra);
        } else if (Insn->MnemonicKind == Mnemonic::Stfs || Insn->MnemonicKind == Mnemonic::Stfd) {
            if (Insn->Ra == 1) {
                const int32_t Width = Insn->MnemonicKind == Mnemonic::Stfd ? 8 : 4;
                auto Overlaps = [&](int32_t Slot) {
                    return Slot != -1 && Insn->Imm < Slot + 4 && Insn->Imm + Width > Slot;
                };
                if (Overlaps(Ctx.LrSlot) || std::any_of(Ctx.Slots.begin(), Ctx.Slots.end(), Overlaps))
                    return Rejected("fp_store_save_slot_overlap", ProofPc);
            }
        } else if (Insn->MnemonicKind == Mnemonic::StwX || Insn->MnemonicKind == Mnemonic::SthX ||
                   Insn->MnemonicKind == Mnemonic::StbX) {
            if (Insn->Ra == 1 || Insn->Rb == 1) return Rejected("frame_structure_or_unwind", ProofPc);
        } else if (Insn->MnemonicKind == Mnemonic::FCmpU || Insn->MnemonicKind == Mnemonic::FCmpO) {
        } else if (IsFpArithmeticMnemonic(Insn->MnemonicKind)) {
            if (Insn->Rd >= 14) return Rejected("unsaved_fpr_write", ProofPc);
        } else if (Insn->MnemonicKind == Mnemonic::Lbz || Insn->MnemonicKind == Mnemonic::LbzX) {
            if (Insn->Rd == 1 || Insn->Rd == 2 || Insn->Rd == 13 ||
                (Insn->Rd >= 14 && !(Ctx.SavedMask & (uint32_t{1} << Insn->Rd))))
                return Rejected("frame_structure_or_unwind", ProofPc);
            S.Forget(Insn->Rd);
        } else if (Insn->MnemonicKind == Mnemonic::LwzU || Insn->MnemonicKind == Mnemonic::LbzU) {
            auto Writable = [&](unsigned R) {
                return R != 1 && R != 2 && R != 13 && (R < 14 || (Ctx.SavedMask & (uint32_t{1} << R)));
            };
            if (!Insn->Ra || Insn->Ra == Insn->Rd || !Writable(Insn->Ra) || !Writable(Insn->Rd))
                return Rejected("frame_structure_or_unwind", ProofPc);
            S.Forget(Insn->Rd);
            S.Forget(Insn->Ra);
        } else if (Insn->MnemonicKind != Mnemonic::Nop && !IsCompareMnemonic(Insn->MnemonicKind)) {
            const auto Reg = BodyDestinationReg(*Insn);
            if (!Reg) return Rejected("body_instruction_unmodelled", ProofPc);
            if (*Reg == 1 || (*Reg >= 14 && !(Ctx.SavedMask & (uint32_t{1} << *Reg))))
                return Rejected("unsafe_gpr_write", ProofPc);
            const uint32_t Bit = uint32_t{1} << *Reg;
            std::optional<uint32_t> Val;
            if (Insn->MnemonicKind == Mnemonic::Li)
                Val = uint32_t(Insn->Imm);
            else if (Insn->MnemonicKind == Mnemonic::Lis)
                Val = uint32_t(Insn->Imm) << 16;
            else if (Insn->MnemonicKind == Mnemonic::Mr && (S.Known & (uint32_t{1} << Insn->Rd)))
                Val = S.Constants[Insn->Rd];
            else if ((Insn->MnemonicKind == Mnemonic::AddI || Insn->MnemonicKind == Mnemonic::AddIS ||
                      Insn->MnemonicKind == Mnemonic::AddIC) &&
                     (S.Known & (uint32_t{1} << Insn->Ra)))
                Val = S.Constants[Insn->Ra] +
                      (Insn->MnemonicKind == Mnemonic::AddIS ? uint32_t(Insn->Imm) << 16 : uint32_t(Insn->Imm));
            else if ((Insn->MnemonicKind == Mnemonic::OrI || Insn->MnemonicKind == Mnemonic::OrIS) &&
                     (S.Known & (uint32_t{1} << Insn->Rd)))
                Val = S.Constants[Insn->Rd] |
                      (Insn->MnemonicKind == Mnemonic::OrIS ? uint32_t(Insn->Uimm) << 16 : uint32_t(Insn->Uimm));
            S.Forget(*Reg);
            if (Val) {
                S.Known |= Bit;
                S.Constants[*Reg] = *Val;
            }
            if (Insn->MnemonicKind == Mnemonic::Lwz && Insn->Ra == 1) {
                if (Insn->Imm == Ctx.LrSlot) S.LoadedLr |= Bit;
                if (Ctx.Slots[*Reg] != -1 && Ctx.Slots[*Reg] == Insn->Imm) S.Restored |= Bit;
            }
        }
        S.Pc += 4;
        Pending.push_back(S);
    }

    if (!Returned) return Rejected("no_proved_return", ProofPc);
    if (Ctx.Config.FrameAuditCallback)
        Ctx.Config.FrameAuditCallback({Ctx.Start, Ctx.StackPc, ProofPc, "frame_safe", true});
    return Ctx.Start;
}

} // namespace SplatPortEngine::Recompiler::Analysis::Detail
