#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace SplatPortEngine::Recompiler::Ppc {

// Assembles one Espresso instruction at `Address`; returns false and populates
// `OutError` if the mnemonic or operands are invalid.
bool Assemble(std::string_view Text, uint32_t Address, uint32_t& OutWord, std::string* OutError);

} // namespace SplatPortEngine::Recompiler::Ppc
