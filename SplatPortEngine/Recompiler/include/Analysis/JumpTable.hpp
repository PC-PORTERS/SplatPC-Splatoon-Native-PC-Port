#pragma once

#include "Core/RpxModule.hpp"
#include "Ir/IrModule.hpp"
#include <cstdint>
#include <optional>
#include <vector>

namespace SplatPortEngine::Recompiler::Analysis {

struct JumpTableEntry {
    uint32_t OffsetFromBase{0};
    uint32_t TargetAddr{0};
};

struct JumpTable {
    uint32_t DispatchAddr{0};
    uint32_t TableAddr{0};
    uint32_t NumEntries{0};
    std::vector<JumpTableEntry> Entries{};
    uint32_t IndexReg{0};
    uint32_t BaseReg{0};
};

class JumpTableAnalyzer {
public:
    explicit JumpTableAnalyzer(const Core::Rpx::RpxModule& Module);

    std::vector<JumpTable> Analyze(const Ir::IrFunction& Func);
    std::optional<JumpTable> TryResolve(uint32_t IndirectBranchAddr, const Ir::IrFunction& Func);

private:
    bool ScanPattern(uint32_t IndirectBranchAddr, JumpTable& Out);
    std::optional<uint32_t> ReadWord(uint32_t Addr) const noexcept;
    bool IsRodataAddr(uint32_t Addr) const noexcept;

    const Core::Rpx::RpxModule& Module;
};

} // namespace SplatPortEngine::Recompiler::Analysis
