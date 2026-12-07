#include "Analysis/DiscoveryDetail.hpp"
#include "Core/ElfConstants.hpp"
#include "Ppc/Decoder.hpp"

namespace SplatPortEngine::Recompiler::Analysis {
namespace Detail {

using Ppc::Mnemonic;

static uint32_t FindPreStackPrefix(const FrameProofContext& Ctx, uint32_t StackPc) {
    for (uint32_t Distance = 8; Distance <= 32 && Distance <= StackPc - Ctx.Section.Address; Distance += 4) {
        const uint32_t Start = StackPc - Distance;
        const auto First = Ctx.DecodeAt(Start);
        if (!First || First->MnemonicKind != Mnemonic::MfLr || First->Rd == 1) continue;
        const auto Prev = Start >= Ctx.Section.Address + 4 ? Ctx.DecodeAt(Start - 4) : std::nullopt;
        if (Start != Ctx.Section.Address && !Ctx.EntryReferences.contains(Start) &&
            (!Prev || Prev->MnemonicKind != Mnemonic::Blr || Prev->Lk))
            continue;

        bool Saved = false, Valid = true;
        for (uint32_t Pc = Start + 4; Pc < StackPc; Pc += 4) {
            const auto Insn = Ctx.DecodeAt(Pc);
            if (!Insn) {
                Valid = false;
                break;
            }
            if (Insn->MnemonicKind == Mnemonic::Stw && Insn->Rd == First->Rd && Insn->Ra == 1 && Insn->Imm == 4 &&
                !Saved) {
                Saved = true;
                continue;
            }
            if (Insn->MnemonicKind == Mnemonic::Nop || IsCompareMnemonic(Insn->MnemonicKind)) continue;
            const bool Move = Insn->MnemonicKind == Mnemonic::Mr;
            const bool ImmOp = Insn->MnemonicKind == Mnemonic::Li || Insn->MnemonicKind == Mnemonic::Lis ||
                               Insn->MnemonicKind == Mnemonic::AddI || Insn->MnemonicKind == Mnemonic::AddIS;
            const uint8_t Dst = Move ? Insn->Ra : Insn->Rd;
            if ((!Move && !ImmOp) || Dst == 1 || (!Saved && Dst == First->Rd)) {
                Valid = false;
                break;
            }
        }
        if (Valid && Saved) return Start;
    }
    return StackPc;
}

static uint32_t ResolveStackEntry(FunctionDiscovery& Discovery, const Core::Rpx::RpxSection& Section,
                                  const std::set<uint32_t>& EntryRefs, const std::set<uint32_t>& LocalTargets,
                                  uint32_t StackPc) {
    FrameProofContext Ctx{DiscoveryAccessor::GetModule(Discovery), Section, DiscoveryAccessor::GetConfig(Discovery),
                          EntryRefs, LocalTargets};
    Ctx.StackPc = StackPc;

    if (StackPc >= Section.Address + 4) {
        const auto Capture = Ctx.DecodeAt(StackPc - 4);
        const auto Alloc = Ctx.DecodeAt(StackPc);
        if (Capture && Capture->MnemonicKind == Mnemonic::MfLr && Capture->Rd != 1 && Capture->Rd != 2 &&
            Capture->Rd < 13 && Alloc) {
            Ctx.Start = StackPc - 4;
            Ctx.Frame = -Alloc->Imm;
            Ctx.LrSlot = Ctx.Frame + 4;
            Ctx.Slots.fill(-1);
            const uint32_t PostEntry = VerifyPostStackPrologue(Ctx, Capture->Rd);
            if (PostEntry != StackPc) {
                ++DiscoveryAccessor::GetStats(Discovery).PostStackPrologues;
                return PostEntry;
            }
        }
    }
    return FindPreStackPrefix(Ctx, StackPc);
}

} // namespace Detail

void FunctionDiscovery::ScanPrologues() {
    std::set<uint32_t> EntryReferences = Candidates;
    for (const auto& Reloc : Module.Relocations) {
        if (Reloc.Type != Core::Elf::RPpcAddr32 && Reloc.Type != Core::Elf::RPpcAddr16Lo &&
            Reloc.Type != Core::Elf::RPpcAddr16Hi && Reloc.Type != Core::Elf::RPpcAddr16Ha)
            continue;
        if (Reloc.SymIndex >= Module.Symbols.size()) continue;
        const uint32_t Value = Module.Symbols[Reloc.SymIndex].Address + static_cast<uint32_t>(Reloc.Addend);
        if (IsValidCodeAddr(Value)) EntryReferences.insert(Value);
    }

    std::set<uint32_t> LocalTargets;
    for (const auto& Section : Module.Sections) {
        if (!Section.IsExecutable()) continue;
        for (size_t Off = 0; Off + 4 <= Section.Data.size(); Off += 4) {
            const uint32_t Word = (uint32_t(Section.Data[Off]) << 24) | (uint32_t(Section.Data[Off + 1]) << 16) |
                                  (uint32_t(Section.Data[Off + 2]) << 8) | Section.Data[Off + 3];
            if ((Word & 1u) || (Word >> 26 != 18 && Word >> 26 != 16)) continue;
            if (auto Branch = Ppc::Decode(Word, Section.Address + static_cast<uint32_t>(Off)))
                LocalTargets.insert(Branch->Target);
        }
    }

    for (const auto& Sec : Module.Sections) {
        if (!Sec.IsExecutable() || Sec.Data.empty()) continue;
        const uint32_t Base = Sec.Address;
        const uint32_t ByteCount = static_cast<uint32_t>(Sec.Data.size());

        for (uint32_t Off = 0; Off + 4 <= ByteCount; Off += 4) {
            const uint32_t Word = (uint32_t(Sec.Data[Off]) << 24) | (uint32_t(Sec.Data[Off + 1]) << 16) |
                                  (uint32_t(Sec.Data[Off + 2]) << 8) | Sec.Data[Off + 3];

            if ((Word & 0xFFFF8000u) == 0x94218000u) {
                const uint32_t Addr = Detail::ResolveStackEntry(*this, Sec, EntryReferences, LocalTargets, Base + Off);
                if (IsValidCodeAddr(Addr)) {
                    AddCandidate(Addr, {});
                    ++StatsValue.FromPrologues;
                    if (Addr != Base + Off && Base + Off - Addr > 4) ++StatsValue.PreStackPrologues;
                }
                continue;
            }

            // Large-frame prologue: lis rX,-N / [mflr r0] / addi|ori rX,rX,imm / stwux r1,r1,rX.
            if ((Word & 0xFFFF07FFu) == 0x7C21016Eu && Off >= 12) {
                const uint32_t Reg = (Word >> 11) & 31u;
                auto At = [&](uint32_t O) {
                    return (uint32_t(Sec.Data[O]) << 24) | (uint32_t(Sec.Data[O + 1]) << 16) |
                           (uint32_t(Sec.Data[O + 2]) << 8) | Sec.Data[O + 3];
                };
                const uint32_t AddWord = At(Off - 4);
                const bool Low = Reg != 0 && ((AddWord >> 26) == 14 || (AddWord >> 26) == 24) &&
                                 ((AddWord >> 21) & 31u) == Reg && ((AddWord >> 16) & 31u) == Reg;
                uint32_t Entry = Off - 4;
                bool High = false;
                for (unsigned I = 0; I < 2 && Entry >= 4; ++I) {
                    const uint32_t Prev = At(Entry - 4);
                    if (Prev == 0x7C0802A6u) {
                        Entry -= 4;
                        continue;
                    }
                    if ((Prev >> 16) == ((0x3C000000u | (Reg << 21)) >> 16) && (Prev & 0x8000u)) {
                        Entry -= 4;
                        High = true;
                        continue;
                    }
                    break;
                }
                if (Low && High && Entry >= 4) {
                    const uint32_t Before = At(Entry - 4);
                    const bool Terminator =
                        Before == 0x4E800020u || Before == 0x4E800420u || ((Before >> 26) == 18 && !(Before & 1u));
                    const uint32_t Addr = Base + Entry;
                    if (Terminator && IsValidCodeAddr(Addr)) {
                        AddCandidate(Addr, {});
                        ++StatsValue.FromPrologues;
                    }
                }
                continue;
            }

            if ((Word >> 26) == 18 && (Word & 1u)) {
                const bool Aa = (Word & 2u) != 0;
                const int32_t LiBits = static_cast<int32_t>((Word >> 2) & 0xFFFFFFu) << 8 >> 8;
                const uint32_t Target =
                    Aa ? static_cast<uint32_t>(LiBits << 2) : (Base + Off) + static_cast<uint32_t>(LiBits << 2);
                if (IsValidCodeAddr(Target) && Candidates.find(Target) == Candidates.end()) {
                    AddCandidate(Target, {});
                    ++StatsValue.FromPrologues;
                }
            }
        }
    }
}

} // namespace SplatPortEngine::Recompiler::Analysis
