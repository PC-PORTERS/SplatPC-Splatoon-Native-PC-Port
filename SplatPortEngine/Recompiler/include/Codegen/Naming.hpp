#pragma once

#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>

namespace SplatPortEngine::Recompiler::Codegen {

class NamingContext {
public:
    explicit NamingContext(std::string_view ModuleName);

    std::string FunctionName(uint32_t Addr, std::string_view Hint = "") const;
    std::string BlockLabel(uint32_t FuncAddr, uint32_t BlockAddr) const;
    std::string DataName(uint32_t Addr, std::string_view Hint = "") const;
    void SetName(uint32_t Addr, std::string Name);

    static std::string Sanitize(std::string_view Name);
    bool IsNameUsed(std::string_view Name) const;

private:
    std::string ModulePrefix;
    std::unordered_map<uint32_t, std::string> Overrides;
    mutable std::unordered_map<uint32_t, std::string> Cache;
    mutable std::set<std::string> UsedNames;
};

} // namespace SplatPortEngine::Recompiler::Codegen
