#include "Core/ModuleGraph.hpp"
#include <algorithm>

namespace SplatPortEngine::Recompiler::Core::Linker {

void ModuleGraph::AddModule(const std::string& Name) {
    if (!Contains(Name)) {
        ModuleNode Node;
        Node.Name = Name;
        NodeList.push_back(std::move(Node));
    }
}

void ModuleGraph::AddModule(std::shared_ptr<Rpl::RplModule> Module) {
    if (!Module) return;
    if (auto* Existing = Find(Module->Name)) {
        Existing->Module = std::move(Module);
        return;
    }
    ModuleNode Node;
    Node.Name = Module->Name;
    Node.Module = std::move(Module);
    NodeList.push_back(std::move(Node));
}

void ModuleGraph::AddDependency(const std::string& Importer, const std::string& Exporter) {
    AddModule(Importer);
    AddModule(Exporter);
    auto* Imp = Find(Importer);
    auto* Exp = Find(Exporter);
    if (Imp && std::find(Imp->DependsOn.begin(), Imp->DependsOn.end(), Exporter) == Imp->DependsOn.end()) {
        Imp->DependsOn.push_back(Exporter);
    }
    if (Exp && std::find(Exp->DependedBy.begin(), Exp->DependedBy.end(), Importer) == Exp->DependedBy.end()) {
        Exp->DependedBy.push_back(Importer);
    }
}

ModuleNode* ModuleGraph::Find(const std::string& Name) noexcept {
    for (auto& Node : NodeList) {
        if (Node.Name == Name) return &Node;
    }
    return nullptr;
}

const ModuleNode* ModuleGraph::Find(const std::string& Name) const noexcept {
    for (const auto& Node : NodeList) {
        if (Node.Name == Name) return &Node;
    }
    return nullptr;
}

bool ModuleGraph::Contains(const std::string& Name) const noexcept {
    return Find(Name) != nullptr;
}

bool ModuleGraph::TopoVisit(const std::string& Name, std::unordered_map<std::string, int>& State,
                            std::vector<std::string>& Order) const {
    const auto It = State.find(Name);
    if (It != State.end()) return It->second != 1;
    State[Name] = 1;
    if (const auto* Node = Find(Name)) {
        for (const auto& Dep : Node->DependsOn) {
            if (!TopoVisit(Dep, State, Order)) return false;
        }
    }
    State[Name] = 2;
    Order.push_back(Name);
    return true;
}

std::vector<std::string> ModuleGraph::TopoSort() const {
    std::unordered_map<std::string, int> State;
    std::vector<std::string> Order;
    for (const auto& Node : NodeList) {
        if (!State.contains(Node.Name) && !TopoVisit(Node.Name, State, Order)) return {};
    }
    return Order;
}

std::vector<std::string> ModuleGraph::DependentsOf(const std::string& Name) const {
    std::vector<std::string> Result;
    const auto* Root = Find(Name);
    if (!Root) return Result;
    std::vector<std::string> Queue = Root->DependedBy;
    std::unordered_map<std::string, bool> Visited;
    Visited[Name] = true;
    while (!Queue.empty()) {
        auto Cur = std::move(Queue.back());
        Queue.pop_back();
        if (Visited[Cur]) continue;
        Visited[Cur] = true;
        Result.push_back(Cur);
        if (const auto* Node = Find(Cur)) {
            for (const auto& Dep : Node->DependedBy) Queue.push_back(Dep);
        }
    }
    return Result;
}

std::vector<std::string> ModuleGraph::DependenciesOf(const std::string& Name) const {
    std::vector<std::string> Result;
    const auto* Root = Find(Name);
    if (!Root) return Result;
    std::vector<std::string> Queue = Root->DependsOn;
    std::unordered_map<std::string, bool> Visited;
    Visited[Name] = true;
    while (!Queue.empty()) {
        auto Cur = std::move(Queue.back());
        Queue.pop_back();
        if (Visited[Cur]) continue;
        Visited[Cur] = true;
        Result.push_back(Cur);
        if (const auto* Node = Find(Cur)) {
            for (const auto& Dep : Node->DependsOn) Queue.push_back(Dep);
        }
    }
    return Result;
}

} // namespace SplatPortEngine::Recompiler::Core::Linker
