#include "Analysis/CfgBuilder.hpp"
#include <algorithm>

namespace SplatPortEngine::Recompiler::Analysis {
namespace Detail {

static bool IsSafeNonRecordFpOp(Ppc::Mnemonic M) {
    using Ppc::Mnemonic;
    switch (M) {
    case Mnemonic::FAdd:
    case Mnemonic::FAddS:
    case Mnemonic::FSub:
    case Mnemonic::FSubS:
    case Mnemonic::FMul:
    case Mnemonic::FMulS:
    case Mnemonic::FDiv:
    case Mnemonic::FDivS:
    case Mnemonic::FMAdd:
    case Mnemonic::FMAddS:
    case Mnemonic::FMSub:
    case Mnemonic::FMSubS:
    case Mnemonic::FNMAdd:
    case Mnemonic::FNMAddS:
    case Mnemonic::FNMSub:
    case Mnemonic::FNMSubS:
    case Mnemonic::FMr:
    case Mnemonic::FNeg:
    case Mnemonic::FAbs:
    case Mnemonic::FRsp:
    case Mnemonic::Lfs:
    case Mnemonic::Lfd: return true;
    default: return false;
    }
}

} // namespace Detail

InlineTableAudit CfgBuilder::AuditInlineBranch(uint32_t Pc) const {
    using Ppc::Mnemonic;
    if (Pc < 32) return {{}, "insufficient_prefix"};

    auto DecodeAt = [&](uint32_t A) -> std::optional<Ppc::Instruction> {
        const auto Word = ReadWord(A);
        return Word ? Ppc::Decode(*Word, A) : std::nullopt;
    };

    auto Guard = DecodeAt(Pc - 20);
    auto Scale = DecodeAt(Pc - 16);
    auto High = DecodeAt(Pc - 12);
    auto Low = DecodeAt(Pc - 8);
    auto Mtctr = DecodeAt(Pc - 4);
    auto Branch = DecodeAt(Pc);
    if (!Guard || !Scale || !High || !Low || !Mtctr || !Branch) return {{}, "decode_or_prefix_missing"};
    if (Branch->MnemonicKind != Mnemonic::Bctr || Mtctr->MnemonicKind != Mnemonic::MtCtr ||
        Scale->MnemonicKind != Mnemonic::Rlwinm || Scale->Ra != Scale->Rd || Scale->Sh != 2 || Scale->Mb != 0 ||
        Scale->Me != 29)
        return {{}, "scale_or_ctr_producer"};

    uint32_t CompareDistance = 24, ProducerStart = Pc - 16;
    const bool Combined = High->MnemonicKind == Mnemonic::AddIS && High->Ra == Scale->Ra &&
                          Low->MnemonicKind == Mnemonic::AddI && Low->Rd == High->Rd && Low->Ra == High->Rd &&
                          Mtctr->Rd == High->Rd;
    if (!Combined) {
        Guard = DecodeAt(Pc - 24);
        High = DecodeAt(Pc - 20);
        Low = DecodeAt(Pc - 12);
        const auto Sum = DecodeAt(Pc - 8);
        if (!Guard || !High || !Low || !Sum || High->MnemonicKind != Mnemonic::Lis || High->Rd == Scale->Ra ||
            (Low->MnemonicKind != Mnemonic::AddI && Low->MnemonicKind != Mnemonic::AddIC) || Low->Rd != High->Rd ||
            Low->Ra != High->Rd || (Low->MnemonicKind == Mnemonic::AddI && Low->Ra == 0) ||
            Sum->MnemonicKind != Mnemonic::Add || Mtctr->Rd != Sum->Rd ||
            !((Sum->Ra == Scale->Ra && Sum->Rb == High->Rd) || (Sum->Rb == Scale->Ra && Sum->Ra == High->Rd)))
            return {{}, "separate_base_producer"};
        CompareDistance = 28;
        ProducerStart = Pc - 20;
    }

    if (Guard->MnemonicKind != Mnemonic::Bc && Guard->MnemonicKind != Mnemonic::Bclr && !Combined) {
        bool Proved = false;
        for (uint32_t Back = 12; Back <= 28 && ProducerStart >= Back + 4; Back += 4) {
            const uint32_t GuardPc = ProducerStart - Back;
            const auto Test = DecodeAt(GuardPc - 4), Conditional = DecodeAt(GuardPc);
            const auto Skip = DecodeAt(GuardPc + 4), Fallback = DecodeAt(GuardPc + 8);
            if (!Test || !Conditional || !Skip || !Fallback || Test->MnemonicKind != Mnemonic::CmpLI ||
                Test->Ra != Scale->Ra || Test->Uimm >= 256 || (Test->Rd & 3u) != 0 ||
                Conditional->MnemonicKind != Mnemonic::Bc || (Conditional->Bo & ~1u) != 12 || Conditional->Lk ||
                Conditional->Bi != (Test->Rd >> 2) * 4u + 1u || Skip->MnemonicKind != Mnemonic::B || Skip->Lk ||
                Skip->Target != ProducerStart || Fallback->MnemonicKind != Mnemonic::Li || Fallback->Rd != Scale->Ra ||
                Fallback->Imm < 0 || uint32_t(Fallback->Imm) > Test->Uimm)
                continue;

            bool Safe = true;
            for (uint32_t At = GuardPc + 12; At < ProducerStart; At += 4) {
                const auto Op = DecodeAt(At);
                if (!Op) {
                    Safe = false;
                    break;
                }
                const bool Store = Op->MnemonicKind == Mnemonic::Stw || Op->MnemonicKind == Mnemonic::Sth ||
                                   Op->MnemonicKind == Mnemonic::Stb;
                const bool Load = (Op->MnemonicKind == Mnemonic::Lwz || Op->MnemonicKind == Mnemonic::Lbz ||
                                   Op->MnemonicKind == Mnemonic::Lhz || Op->MnemonicKind == Mnemonic::Lha) &&
                                  Op->Rd != Scale->Ra;
                if (!Store && !Load) {
                    Safe = false;
                    break;
                }
            }
            if (!Safe) continue;

            auto Incoming = std::lower_bound(DirectBranches.begin(), DirectBranches.end(),
                                             std::pair<uint32_t, uint32_t>{GuardPc + 12, 0});
            for (; Incoming != DirectBranches.end() && Incoming->first <= ProducerStart; ++Incoming) {
                if (Incoming->first != ProducerStart || Incoming->second != GuardPc + 4) {
                    Safe = false;
                    break;
                }
            }
            if (!Safe) continue;
            Guard = Conditional;
            CompareDistance = Pc - (GuardPc - 4);
            Proved = true;
            break;
        }
        if (!Proved) return {{}, "guarded_merge_unproven"};
    }

    const bool ReturnGuard = Guard->MnemonicKind == Mnemonic::Bclr;
    if ((!ReturnGuard && Guard->MnemonicKind != Mnemonic::Bc) || (Guard->Bo & ~1u) != 12 || Guard->Lk)
        return {{}, "guard_condition"};
    const uint32_t Table = (static_cast<uint32_t>(High->Imm) << 16) + static_cast<uint32_t>(Low->Imm);
    if (Table != Pc + 4 || Scale->Ra == 0) return {{}, "table_base_or_index"};

    std::optional<Ppc::Instruction> Compare;
    for (uint32_t Distance = CompareDistance; Distance <= CompareDistance + 16; Distance += 4) {
        const auto Cand = DecodeAt(Pc - Distance);
        if (!Cand) return {{}, "guard_intervening_decode"};
        if (Cand->MnemonicKind == Mnemonic::CmpLI) {
            Compare = Cand;
            break;
        }
        if (Cand->MnemonicKind == Mnemonic::Stw || Cand->MnemonicKind == Mnemonic::Sth ||
            Cand->MnemonicKind == Mnemonic::Stb)
            continue;
        if ((Cand->MnemonicKind == Mnemonic::Lwz || Cand->MnemonicKind == Mnemonic::Lbz ||
             Cand->MnemonicKind == Mnemonic::Lhz || Cand->MnemonicKind == Mnemonic::Lha) &&
            Cand->Rd != Scale->Ra)
            continue;
        if (!Cand->Rc && Detail::IsSafeNonRecordFpOp(Cand->MnemonicKind)) continue;
        if (Cand->MnemonicKind == Mnemonic::Mr && Cand->Ra != Scale->Ra) continue;
        if (Cand->MnemonicKind == Mnemonic::Rlwinm && !Cand->Rc && Cand->Ra != Scale->Ra) continue;
        if ((Cand->MnemonicKind == Mnemonic::SubF || Cand->MnemonicKind == Mnemonic::SubFC ||
             Cand->MnemonicKind == Mnemonic::SubFE || Cand->MnemonicKind == Mnemonic::Add ||
             Cand->MnemonicKind == Mnemonic::AddE) &&
            Cand->Rd != Scale->Ra)
            continue;
        if ((Cand->MnemonicKind != Mnemonic::Li && Cand->MnemonicKind != Mnemonic::Lis &&
             Cand->MnemonicKind != Mnemonic::AddI && Cand->MnemonicKind != Mnemonic::AddIS) ||
            Cand->Rd == Scale->Ra)
            return {{}, "guard_intervening_effect"};
    }

    if (!Compare || Compare->Ra != Scale->Ra || (Compare->Rd & 3u) != 0 || Guard->Bi != (Compare->Rd >> 2) * 4u + 1u ||
        Compare->Uimm >= 256)
        return {{}, "compare_bound_or_cr"};
    const uint32_t Count = Compare->Uimm + 1;
    if (!ReturnGuard &&
        (!IsCodeAddr(Guard->Target) || (Guard->Target >= ProducerStart && Guard->Target < Table + Count * 4)))
        return {{}, "default_target"};

    std::vector<uint32_t> Targets;
    for (uint32_t I = 0; I < Count; ++I) {
        const uint32_t Entry = Table + I * 4;
        const auto Stub = DecodeAt(Entry);
        if (!IsCodeAddr(Entry) || !Stub || (Stub->MnemonicKind != Mnemonic::B && Stub->MnemonicKind != Mnemonic::Ba) ||
            !IsCodeAddr(Stub->Target))
            return {{}, "table_slot_not_branch"};
        Targets.push_back(Entry);
    }
    return {std::move(Targets), "accepted"};
}

std::vector<uint32_t> CfgBuilder::InlineBranchTargets(uint32_t Pc) const {
    return AuditInlineBranch(Pc).Targets;
}

} // namespace SplatPortEngine::Recompiler::Analysis
