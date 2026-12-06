#include "Analysis/DiscoveryDetail.hpp"
#include <array>
#include <tuple>

namespace SplatPortEngine::Recompiler::Analysis::Detail {

using Ppc::Mnemonic;

namespace TailFrameInternal {

static bool VolatileReg(uint32_t R) {
    return R == 0 || (R >= 3 && R <= 12);
}

} // namespace TailFrameInternal

bool VerifyFpFrameTailCallback(const Core::Rpx::RpxModule& Module, const std::set<uint32_t>& Candidates, uint32_t Addr,
                               const Ppc::Instruction& First, std::set<uint32_t>& OutBody, bool& OutConditional,
                               bool& OutPlainReturn) {
    const auto FrameHead = DecodeCodeInsn(Module, Addr + 4);
    if (First.MnemonicKind != Mnemonic::FCmpU || First.Rd != 0 || !FrameHead ||
        FrameHead->MnemonicKind != Mnemonic::StwU || FrameHead->Rd != 1 || FrameHead->Ra != 1 || FrameHead->Imm > -8 ||
        FrameHead->Imm < -256 || (FrameHead->Imm & 7) != 0)
        return false;

    const int FrameSize = -FrameHead->Imm;
    using Aliases = std::array<int, 32>;
    using State = std::tuple<uint32_t, int, Aliases>;
    std::set<State> Finished;
    std::set<uint32_t> Visiting;

    std::function<bool(uint32_t, int, Aliases)> Framed = [&](uint32_t Pc, int Frame, Aliases RegAliases) {
        if (Pc < Addr || uint64_t(Pc) - Addr >= 256 || (Pc != Addr && Pc != Addr + 4 && Candidates.contains(Pc)) ||
            Visiting.contains(Pc))
            return false;
        const State S{Pc, Frame, RegAliases};
        if (Finished.contains(S)) return true;
        const auto Op = DecodeCodeInsn(Module, Pc);
        if (!Op || Op->IsCall()) return false;

        const auto& I = *Op;
        Visiting.insert(Pc);
        OutBody.insert(Pc);
        auto Next = [&] { return Framed(Pc + 4, Frame, RegAliases); };
        auto Scratch = [&](int Off, int Width) { return Frame > 0 && Off >= 4 && Off <= FrameSize - Width; };

        bool Ok = false;
        if (Pc == Addr) {
            Ok = Next();
        } else if (Pc == Addr + 4) {
            Ok = Frame == 0 && Framed(Pc + 4, FrameSize, RegAliases);
        } else if (I.MnemonicKind == Mnemonic::AddI && I.Rd == 1 && I.Ra == 1) {
            RegAliases.fill(-1);
            Ok = Frame > 0 && I.Imm == FrameSize && Framed(Pc + 4, -1, RegAliases);
        } else if (I.MnemonicKind == Mnemonic::Blr) {
            Ok = Frame == -1;
            OutPlainReturn |= Ok;
        } else if (I.MnemonicKind == Mnemonic::Bc || I.MnemonicKind == Mnemonic::Bca) {
            OutConditional = true;
            Ok = ((I.Bo & ~1u) == 12 || (I.Bo & ~1u) == 4) && I.Bi < 4 && Framed(I.Target, Frame, RegAliases) && Next();
        } else if (I.MnemonicKind == Mnemonic::FCmpU || I.MnemonicKind == Mnemonic::FCmpO) {
            Ok = I.Rd == 0 && Next();
        } else if (I.MnemonicKind == Mnemonic::AddI && TailFrameInternal::VolatileReg(I.Rd) && I.Ra == 1) {
            RegAliases[I.Rd] = I.Imm;
            Ok = Scratch(I.Imm, 4) && Next();
        } else if (I.MnemonicKind == Mnemonic::StfiwX) {
            Ok = I.Ra == 0 && TailFrameInternal::VolatileReg(I.Rb) && Scratch(RegAliases[I.Rb], 4) && Next();
        } else if (I.MnemonicKind == Mnemonic::Stw && I.Ra == 1) {
            Ok = Scratch(I.Imm, 4) && Next();
        } else if (I.MnemonicKind == Mnemonic::Lwz && I.Ra == 1 && TailFrameInternal::VolatileReg(I.Rd)) {
            RegAliases[I.Rd] = -1;
            Ok = Scratch(I.Imm, 4) && Next();
        } else if (I.MnemonicKind == Mnemonic::Lfs || I.MnemonicKind == Mnemonic::Lfd) {
            const int Width = I.MnemonicKind == Mnemonic::Lfs ? 4 : 8;
            const bool Base = I.Ra == 1 ? Scratch(I.Imm, Width)
                                        : TailFrameInternal::VolatileReg(I.Ra) && (I.Ra == 0 || RegAliases[I.Ra] < 0);
            Ok = I.Rd < 14 && Base && Next();
        } else if (!I.Rc && I.Rd < 14 &&
                   (IsFpArithmeticMnemonic(I.MnemonicKind) || I.MnemonicKind == Mnemonic::FCtiwZ)) {
            Ok = Next();
        } else if (I.MnemonicKind == Mnemonic::Lis || I.MnemonicKind == Mnemonic::Li) {
            RegAliases[I.Rd] = -1;
            Ok = TailFrameInternal::VolatileReg(I.Rd) && Next();
        } else if (I.MnemonicKind == Mnemonic::XorIS) {
            RegAliases[I.Ra] = -1;
            Ok = TailFrameInternal::VolatileReg(I.Ra) && TailFrameInternal::VolatileReg(I.Rd) && Next();
        }

        Visiting.erase(Pc);
        if (Ok) Finished.insert(S);
        return Ok;
    };

    Aliases EmptyAliases;
    EmptyAliases.fill(-1);
    return Framed(Addr, 0, EmptyAliases);
}

bool VerifyFramelessTailCallback(const Core::Rpx::RpxModule& Module, const std::set<uint32_t>& Candidates,
                                 const std::set<uint32_t>& Callable, const std::set<uint32_t>& ImportStubs,
                                 const std::unordered_map<uint32_t, std::vector<uint32_t>>& Incoming, uint32_t Addr,
                                 std::set<uint32_t>& OutBody, std::set<uint32_t>& OutTails, bool& OutConditional,
                                 bool& OutGuardedReturn, bool& OutPlainReturn, bool& OutIndirectTail,
                                 bool& OutUpdateLoad, bool& OutUnprovedUpdateArith) {
    constexpr uint32_t MaxBytes = 128;
    constexpr uint32_t TailExit = 64;
    std::set<std::pair<uint32_t, bool>> Active, Done;

    std::function<bool(uint32_t, bool)> Visit = [&](uint32_t Pc, bool Compared) {
        if (Pc < Addr || uint64_t(Pc) - Addr >= MaxBytes || (Pc != Addr && Candidates.contains(Pc))) return false;
        const auto Key = std::pair(Pc, Compared);
        if (Active.contains(Key)) return false;
        if (Done.contains(Key)) return true;
        const auto I = DecodeCodeInsn(Module, Pc);
        if (!I || I->IsCall()) return false;

        Active.insert(Key);
        OutBody.insert(Pc);
        bool Ok = false;
        if (I->MnemonicKind == Mnemonic::B || I->MnemonicKind == Mnemonic::Ba) {
            Ok = (Callable.contains(I->Target) || ImportStubs.contains(I->Target)) &&
                 (I->Target < Addr || uint64_t(I->Target) - Addr >= TailExit);
            if (Ok) OutTails.insert(I->Target);
        } else if (I->MnemonicKind == Mnemonic::Bclr) {
            Ok = Compared && ((I->Bo & ~1u) == 12 || (I->Bo & ~1u) == 4) && I->Bi < 4 && Visit(Pc + 4, Compared);
            OutConditional = true;
            if (Ok) OutGuardedReturn = true;
        } else if (I->MnemonicKind == Mnemonic::Bc || I->MnemonicKind == Mnemonic::Bca) {
            Ok = Compared && ((I->Bo & ~1u) == 12 || (I->Bo & ~1u) == 4) && I->Bi < 4 && I->Target > Pc &&
                 Visit(I->Target, Compared) && Visit(Pc + 4, Compared);
            OutConditional = true;
        } else if (I->MnemonicKind == Mnemonic::Blr) {
            Ok = true;
            OutPlainReturn = true;
        } else if (I->MnemonicKind == Mnemonic::MtCtr) {
            Ok = TailFrameInternal::VolatileReg(I->Rd) && Visit(Pc + 4, Compared);
        } else if (I->MnemonicKind == Mnemonic::Bctr && !I->Lk && (I->Bo & ~1u) == 20) {
            const auto Producer = DecodeCodeInsn(Module, Pc - 4);
            const auto InIt = Incoming.find(Pc);
            Ok = Producer && Producer->MnemonicKind == Mnemonic::MtCtr &&
                 TailFrameInternal::VolatileReg(Producer->Rd) && (InIt == Incoming.end() || InIt->second.empty());
            OutIndirectTail |= Ok;
        } else if ((I->MnemonicKind == Mnemonic::Lfs || I->MnemonicKind == Mnemonic::Lfd) && I->Rd < 14 && I->Ra != 1 &&
                   TailFrameInternal::VolatileReg(I->Ra)) {
            Ok = Visit(Pc + 4, Compared);
        } else if ((I->MnemonicKind == Mnemonic::Stfs || I->MnemonicKind == Mnemonic::Stfd) && I->Ra != 1 &&
                   TailFrameInternal::VolatileReg(I->Ra)) {
            Ok = Visit(Pc + 4, Compared);
        } else if (I->MnemonicKind == Mnemonic::MullI && TailFrameInternal::VolatileReg(I->Rd) &&
                   TailFrameInternal::VolatileReg(I->Ra)) {
            Ok = Visit(Pc + 4, Compared);
        } else if (I->MnemonicKind == Mnemonic::LwzU && TailFrameInternal::VolatileReg(I->Rd) &&
                   TailFrameInternal::VolatileReg(I->Ra) && I->Ra != 0 && I->Ra != I->Rd) {
            OutUpdateLoad = true;
            Ok = Visit(Pc + 4, Compared);
        } else if (I->MnemonicKind == Mnemonic::Rlwinm && !I->Rc && TailFrameInternal::VolatileReg(I->Ra) &&
                   TailFrameInternal::VolatileReg(I->Rd)) {
            Ok = Visit(Pc + 4, Compared);
        } else if ((I->MnemonicKind == Mnemonic::Stw || I->MnemonicKind == Mnemonic::Sth ||
                    I->MnemonicKind == Mnemonic::Stb) &&
                   I->Ra != 1 && TailFrameInternal::VolatileReg(I->Ra)) {
            Ok = Visit(Pc + 4, Compared);
        } else if (I->MnemonicKind == Mnemonic::CmpI || I->MnemonicKind == Mnemonic::CmpLI) {
            Ok = I->Rd == 0 && TailFrameInternal::VolatileReg(I->Ra) && Visit(Pc + 4, true);
        } else if (I->MnemonicKind == Mnemonic::Cmp || I->MnemonicKind == Mnemonic::CmpL) {
            Ok = I->Rd == 0 && TailFrameInternal::VolatileReg(I->Ra) && TailFrameInternal::VolatileReg(I->Rb) &&
                 Visit(Pc + 4, true);
        } else if (I->MnemonicKind == Mnemonic::AddIC) {
            const bool Record = I->Rc;
            OutUnprovedUpdateArith = true;
            Ok = TailFrameInternal::VolatileReg(I->Rd) && TailFrameInternal::VolatileReg(I->Ra) &&
                 Visit(Pc + 4, Compared || Record);
        } else if (I->MnemonicKind == Mnemonic::Neg && !I->Oe && !I->Rc) {
            Ok = TailFrameInternal::VolatileReg(I->Rd) && TailFrameInternal::VolatileReg(I->Ra) &&
                 Visit(Pc + 4, Compared);
        } else if (I->MnemonicKind == Mnemonic::AndC && !I->Rc) {
            Ok = TailFrameInternal::VolatileReg(I->Ra) && TailFrameInternal::VolatileReg(I->Rd) &&
                 TailFrameInternal::VolatileReg(I->Rb) && Visit(Pc + 4, Compared);
        } else if ((I->MnemonicKind == Mnemonic::ExtSB || I->MnemonicKind == Mnemonic::ExtSH) && !I->Rc) {
            Ok = TailFrameInternal::VolatileReg(I->Ra) && TailFrameInternal::VolatileReg(I->Rd) &&
                 Visit(Pc + 4, Compared);
        } else if (I->MnemonicKind == Mnemonic::MfCr) {
            Ok = Compared && TailFrameInternal::VolatileReg(I->Rd) && Visit(Pc + 4, Compared);
        } else if (I->MnemonicKind == Mnemonic::Rlwinm && I->Rc) {
            Ok = TailFrameInternal::VolatileReg(I->Ra) && TailFrameInternal::VolatileReg(I->Rd) && Visit(Pc + 4, true);
        } else if (I->MnemonicKind == Mnemonic::Mr && !I->Rc && I->Rd == I->Rb) {
            Ok = TailFrameInternal::VolatileReg(I->Ra) && Visit(Pc + 4, Compared);
        } else if ((I->MnemonicKind == Mnemonic::FCmpU || I->MnemonicKind == Mnemonic::FCmpO) && I->Rd == 0) {
            Ok = Visit(Pc + 4, true);
        } else if (!I->Rc && I->Rd < 14 &&
                   (I->MnemonicKind == Mnemonic::FRsp || I->MnemonicKind == Mnemonic::FAdd ||
                    I->MnemonicKind == Mnemonic::FAddS || I->MnemonicKind == Mnemonic::FSub ||
                    I->MnemonicKind == Mnemonic::FSubS || I->MnemonicKind == Mnemonic::FMul ||
                    I->MnemonicKind == Mnemonic::FMulS || I->MnemonicKind == Mnemonic::FSel ||
                    I->MnemonicKind == Mnemonic::FMr || I->MnemonicKind == Mnemonic::FNeg ||
                    I->MnemonicKind == Mnemonic::FAbs)) {
            Ok = Visit(Pc + 4, Compared);
        } else if (I->MnemonicKind == Mnemonic::SubF || I->MnemonicKind == Mnemonic::SubFC ||
                   I->MnemonicKind == Mnemonic::Add) {
            const bool Record = I->Rc;
            OutUnprovedUpdateArith |= I->Oe || (Record && Compared);
            Ok = TailFrameInternal::VolatileReg(I->Rd) && TailFrameInternal::VolatileReg(I->Ra) &&
                 TailFrameInternal::VolatileReg(I->Rb) && Visit(Pc + 4, Compared || Record);
        } else {
            const bool Setup = I->MnemonicKind == Mnemonic::Lis || I->MnemonicKind == Mnemonic::Li ||
                               I->MnemonicKind == Mnemonic::AddI || I->MnemonicKind == Mnemonic::OrI ||
                               I->MnemonicKind == Mnemonic::Lwz || I->MnemonicKind == Mnemonic::Lbz ||
                               I->MnemonicKind == Mnemonic::Lhz || I->MnemonicKind == Mnemonic::Lha;
            Ok = Setup && TailFrameInternal::VolatileReg(I->Rd) && TailFrameInternal::VolatileReg(I->Ra) &&
                 Visit(Pc + 4, Compared);
        }
        Active.erase(Key);
        if (Ok) Done.insert(Key);
        return Ok;
    };

    return Visit(Addr, false);
}

} // namespace SplatPortEngine::Recompiler::Analysis::Detail
