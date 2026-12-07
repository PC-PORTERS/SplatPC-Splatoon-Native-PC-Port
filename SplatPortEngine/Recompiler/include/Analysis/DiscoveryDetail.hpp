#pragma once

#include "Analysis/FunctionDiscovery.hpp"
#include "Ppc/Decoder.hpp"
#include <array>
#include <optional>
#include <set>
#include <vector>

namespace SplatPortEngine::Recompiler::Analysis {

struct DiscoveryAccessor {
    static const Core::Rpx::RpxModule& GetModule(const FunctionDiscovery& D) { return D.Module; }
    static const DiscoveryConfig& GetConfig(const FunctionDiscovery& D) { return D.Config; }
    static std::set<uint32_t>& GetCandidates(FunctionDiscovery& D) { return D.Candidates; }
    static const std::set<uint32_t>& GetCandidates(const FunctionDiscovery& D) { return D.Candidates; }
    static std::set<uint32_t>& GetCrossFunctionTails(FunctionDiscovery& D) { return D.CrossFunctionTails; }
    static DiscoveryStats& GetStats(FunctionDiscovery& D) { return D.StatsValue; }
    static void AddCandidate(FunctionDiscovery& D, uint32_t Addr, std::string Name, bool Force = false) {
        D.AddCandidate(Addr, std::move(Name), Force);
    }
    static bool IsValidCodeAddr(const FunctionDiscovery& D, uint32_t Addr) { return D.IsValidCodeAddr(Addr); }
    static bool IsIsolatedLeaf(const FunctionDiscovery& D, uint32_t Addr, const std::set<uint32_t>& BranchTargets) {
        return D.IsIsolatedLeaf(Addr, BranchTargets);
    }
};

namespace Detail {

struct FrameProofContext {
    const Core::Rpx::RpxModule& Module;
    const Core::Rpx::RpxSection& Section;
    const DiscoveryConfig& Config;
    const std::set<uint32_t>& EntryReferences;
    const std::set<uint32_t>& LocalTargets;
    uint32_t Start{0};
    uint32_t StackPc{0};
    uint32_t Body{0};
    int32_t Frame{0};
    int32_t LrSlot{0};
    uint32_t SavedMask{0};
    std::array<int32_t, 32> Slots{};

    std::optional<Ppc::Instruction> DecodeAt(uint32_t Pc) const;
};

struct CountedLoopProof {
    uint32_t Changed{0};
    std::set<uint32_t> Exits;
};

std::optional<uint32_t> RelocTarget(const Core::Rpx::RpxModule& Module, const Core::Rpx::RpxReloc& Reloc);
std::optional<Ppc::Instruction> DecodeCodeInsn(const Core::Rpx::RpxModule& Module, uint32_t Pc);
bool IsCompareMnemonic(Ppc::Mnemonic M);
bool IsFpArithmeticMnemonic(Ppc::Mnemonic M);
std::optional<uint8_t> SimpleDestinationReg(const Ppc::Instruction& Insn);
std::optional<uint8_t> BodyDestinationReg(const Ppc::Instruction& Insn);

uint32_t VerifyPostStackPrologue(const FrameProofContext& CtxSeed, uint8_t CaptureReg);
bool AnalyzeSentinelBackedge(const FrameProofContext& Ctx, const Ppc::Instruction& Branch);
std::optional<CountedLoopProof> AnalyzeCountedLoop(const FrameProofContext& Ctx, const Ppc::Instruction& Latch);

bool VerifyFpFrameTailCallback(const Core::Rpx::RpxModule& Module, const std::set<uint32_t>& Candidates, uint32_t Addr,
                               const Ppc::Instruction& First, std::set<uint32_t>& OutBody, bool& OutConditional,
                               bool& OutPlainReturn);
bool VerifyFramelessTailCallback(const Core::Rpx::RpxModule& Module, const std::set<uint32_t>& Candidates,
                                 const std::set<uint32_t>& Callable, const std::set<uint32_t>& ImportStubs,
                                 const std::unordered_map<uint32_t, std::vector<uint32_t>>& Incoming, uint32_t Addr,
                                 std::set<uint32_t>& OutBody, std::set<uint32_t>& OutTails, bool& OutConditional,
                                 bool& OutGuardedReturn, bool& OutPlainReturn, bool& OutIndirectTail,
                                 bool& OutUpdateLoad, bool& OutUnprovedUpdateArith);

} // namespace Detail

} // namespace SplatPortEngine::Recompiler::Analysis
