#pragma once

#include "Core/RplModule.hpp"
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace SplatPortEngine::Recompiler::Core::Linker {

struct ModuleNode {
    std::string Name{};
    std::shared_ptr<Rpl::RplModule> Module{};
    std::vector<std::string> DependsOn{};
    std::vector<std::string> DependedBy{};

    bool IsLoaded() const noexcept { return Module != nullptr; }
};

class ModuleGraph {
public:
    void AddModule(const std::string& Name);
    void AddModule(std::shared_ptr<Rpl::RplModule> Module);
    void AddDependency(const std::string& Importer, const std::string& Exporter);

    ModuleNode* Find(const std::string& Name) noexcept;
    const ModuleNode* Find(const std::string& Name) const noexcept;
    bool Contains(const std::string& Name) const noexcept;

    std::vector<std::string> TopoSort() const;
    std::vector<std::string> DependentsOf(const std::string& Name) const;
    std::vector<std::string> DependenciesOf(const std::string& Name) const;
    const std::vector<ModuleNode>& Nodes() const noexcept { return NodeList; }

private:
    bool TopoVisit(const std::string& Name, std::unordered_map<std::string, int>& State,
                   std::vector<std::string>& Order) const;

    std::vector<ModuleNode> NodeList{};
};

} // namespace SplatPortEngine::Recompiler::Core::Linker
