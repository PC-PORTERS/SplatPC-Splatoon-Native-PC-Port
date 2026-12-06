#pragma once

#include "Core/ModuleGraph.hpp"
#include "Core/RplModule.hpp"
#include "Core/RpxModule.hpp"
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace SplatPortEngine::Recompiler::Core::Linker {

struct ResolvedSymbol {
    std::string FromModule{};
    std::string ToModule{};
    std::string Name{};
    uint32_t Address{0};
    bool IsData{false};
};

struct LinkerConfig {
    bool AllowUnresolved{false};
    std::vector<std::filesystem::path> SearchPaths{};
};

class Linker {
public:
    explicit Linker(LinkerConfig Config = {}) noexcept;

    void AddRpl(std::shared_ptr<Rpl::RplModule> Module);
    void AddSearchPath(const std::filesystem::path& Path);
    bool Link(Rpx::RpxModule& Rpx);

    std::optional<uint32_t> Resolve(const std::string& ModuleName, const std::string& SymName) const noexcept;
    std::optional<ResolvedSymbol> ResolveAny(const std::string& SymName) const noexcept;
    std::optional<std::string> ModuleForAddr(uint32_t Addr) const noexcept;
    const ModuleGraph& Graph() const noexcept { return DepGraph; }
    const std::vector<ResolvedSymbol>& ResolvedSymbols() const noexcept { return ResolvedList; }

    std::function<std::optional<uint32_t>(const std::string&, const std::string&)> MakeResolver() const;

private:
    bool ResolveModuleImports(Rpx::RpxModule& Rpx);

    LinkerConfig Config;
    ModuleGraph DepGraph;
    std::vector<ResolvedSymbol> ResolvedList{};
};

} // namespace SplatPortEngine::Recompiler::Core::Linker
