#include "Core/Linker.hpp"
#include "Utils.hpp"

namespace SplatPortEngine::Recompiler::Core::Linker {

Linker::Linker(LinkerConfig ConfigIn) noexcept : Config(std::move(ConfigIn)) {}

void Linker::AddRpl(std::shared_ptr<Rpl::RplModule> Module) {
    if (Module) DepGraph.AddModule(std::move(Module));
}

void Linker::AddSearchPath(const std::filesystem::path& Path) {
    Config.SearchPaths.push_back(Path);
}

bool Linker::Link(Rpx::RpxModule& Rpx) {
    ResolvedList.clear();
    for (const auto& Imp : Rpx.Imports) DepGraph.AddDependency(Rpx.Name, Imp.FromModule);
    return ResolveModuleImports(Rpx);
}

bool Linker::ResolveModuleImports(Rpx::RpxModule& Rpx) {
    bool AllOk = true;
    for (const auto& Imp : Rpx.Imports) {
        const auto* Node = DepGraph.Find(Imp.FromModule);
        if (!Node || !Node->Module) {
            if (!Config.AllowUnresolved) {
                Utils::TraceLog(Utils::LogLevel::Error, "Linker", "RPL not loaded: %s (needed for '%s')",
                                Imp.FromModule.c_str(), Imp.Name.c_str());
                AllOk = false;
            }
            continue;
        }
        const auto* Exp = Node->Module->ExportNamed(Imp.Name);
        if (!Exp) {
            if (!Config.AllowUnresolved) {
                Utils::TraceLog(Utils::LogLevel::Error, "Linker", "Symbol '%s' not found in %s", Imp.Name.c_str(),
                                Imp.FromModule.c_str());
                AllOk = false;
            }
            continue;
        }
        ResolvedList.push_back({Rpx.Name, Imp.FromModule, Imp.Name, Exp->Address, Exp->IsData});
    }
    return AllOk;
}

std::optional<uint32_t> Linker::Resolve(const std::string& ModuleName, const std::string& SymName) const noexcept {
    for (const auto& Rs : ResolvedList) {
        if (Rs.ToModule == ModuleName && Rs.Name == SymName) return Rs.Address;
    }
    if (const auto* Node = DepGraph.Find(ModuleName); Node && Node->Module) {
        if (const auto* Exp = Node->Module->ExportNamed(SymName)) return Exp->Address;
    }
    return std::nullopt;
}

std::optional<ResolvedSymbol> Linker::ResolveAny(const std::string& SymName) const noexcept {
    for (const auto& Rs : ResolvedList) {
        if (Rs.Name == SymName) return Rs;
    }
    return std::nullopt;
}

std::optional<std::string> Linker::ModuleForAddr(uint32_t Addr) const noexcept {
    for (const auto& Node : DepGraph.Nodes()) {
        if (!Node.Module) continue;
        for (const auto& Exp : Node.Module->Exports) {
            if (Exp.Address == Addr) return Node.Name;
        }
    }
    return std::nullopt;
}

std::function<std::optional<uint32_t>(const std::string&, const std::string&)> Linker::MakeResolver() const {
    return [this](const std::string& Mod, const std::string& Sym) { return Resolve(Mod, Sym); };
}

} // namespace SplatPortEngine::Recompiler::Core::Linker
