#pragma once

#include "Core/RpxModule.hpp"
#include "Ir/IrModule.hpp"
#include "Ppc/Decoder.hpp"
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace SplatPortEngine::Recompiler::Analysis {

struct CfgConfig {
    uint32_t MaxInstructionsPerFunction{50000};
    bool StrictMode{false};
};

struct InlineTableAudit {
    std::vector<uint32_t> Targets;
    std::string Reason;
};

class CfgBuilder {
public:
    explicit CfgBuilder(const Core::Rpx::RpxModule& Module, CfgConfig Config = {});

    std::optional<Ir::IrFunction> Build(uint32_t EntryAddr, std::string_view Name = "");
    InlineTableAudit AuditInlineBranch(uint32_t Pc) const;
    std::string_view LastError() const noexcept { return LastErrorText; }

private:
    std::set<uint32_t> FindLeaders(uint32_t Entry, uint32_t TextEnd, Ir::IrFunction& Func);
    std::vector<uint32_t> InlineBranchTargets(uint32_t BranchPc) const;
    void BuildBlocks(Ir::IrFunction& Func, const std::set<uint32_t>& Leaders, uint32_t TextEnd);
    void ResolveEdges(Ir::IrFunction& Func);

    std::optional<uint32_t> ReadWord(uint32_t Addr) const noexcept;
    bool IsCodeAddr(uint32_t Addr) const noexcept;

    const Core::Rpx::RpxModule& Module;
    CfgConfig Config;
    std::string LastErrorText;
    std::vector<std::pair<uint32_t, uint32_t>> DirectBranches;
};

} // namespace SplatPortEngine::Recompiler::Analysis
