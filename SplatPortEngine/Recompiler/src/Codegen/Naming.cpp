#include "Codegen/Naming.hpp"
#include <cctype>
#include <cstdio>

namespace SplatPortEngine::Recompiler::Codegen {

NamingContext::NamingContext(std::string_view ModuleName) : ModulePrefix(ModuleName) {}

std::string NamingContext::Sanitize(std::string_view Name) {
    std::string Out;
    Out.reserve(Name.size());
    for (char C : Name) {
        if (std::isalnum(static_cast<unsigned char>(C)) || C == '_')
            Out += C;
        else
            Out += '_';
    }
    if (!Out.empty() && std::isdigit(static_cast<unsigned char>(Out[0]))) Out = "_" + Out;
    return Out;
}

std::string NamingContext::FunctionName(uint32_t Addr, std::string_view Hint) const {
    if (auto It = Overrides.find(Addr); It != Overrides.end()) return It->second;
    if (auto CIt = Cache.find(Addr); CIt != Cache.end()) return CIt->second;

    std::string Name;
    if (!Hint.empty()) {
        Name = ModulePrefix + "_" + Sanitize(Hint);
    } else {
        char Buf[32];
        std::snprintf(Buf, sizeof(Buf), "%s_fn_%08X", ModulePrefix.c_str(), Addr);
        Name = Buf;
    }
    UsedNames.insert(Name);
    Cache[Addr] = Name;
    return Name;
}

std::string NamingContext::BlockLabel(uint32_t, uint32_t BlockAddr) const {
    char Buf[24];
    std::snprintf(Buf, sizeof(Buf), "L_%08X", BlockAddr);
    return Buf;
}

std::string NamingContext::DataName(uint32_t Addr, std::string_view Hint) const {
    if (auto It = Overrides.find(Addr); It != Overrides.end()) return It->second;
    if (!Hint.empty()) return ModulePrefix + "_" + Sanitize(Hint);

    char Buf[32];
    std::snprintf(Buf, sizeof(Buf), "%s_data_%08X", ModulePrefix.c_str(), Addr);
    return Buf;
}

void NamingContext::SetName(uint32_t Addr, std::string Name) {
    Overrides[Addr] = std::move(Name);
}

bool NamingContext::IsNameUsed(std::string_view Name) const {
    return UsedNames.find(std::string(Name)) != UsedNames.end();
}

} // namespace SplatPortEngine::Recompiler::Codegen
