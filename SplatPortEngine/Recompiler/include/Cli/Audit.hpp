#pragma once

#include "Analysis/CfgBuilder.hpp"
#include "Analysis/FunctionDiscovery.hpp"
#include "Core/RpxModule.hpp"
#include "Ir/IrModule.hpp"
#include <filesystem>
#include <vector>

namespace SplatPortEngine::Recompiler::Cli {

struct AuditInventory {
    std::vector<Analysis::FrameAudit> Frames;
    std::vector<Analysis::ThunkAudit> Thunks;

    void AddFrame(const Analysis::FrameAudit& Finding) { Frames.push_back(Finding); }
    void AddThunk(const Analysis::ThunkAudit& Finding) { Thunks.push_back(Finding); }

    bool Write(const Core::Rpx::RpxModule& Rpx, const Ir::IrModule& Module, const Analysis::CfgBuilder& Cfg,
               const std::filesystem::path& Output) const;
};

} // namespace SplatPortEngine::Recompiler::Cli
