#pragma once

#include "Ppc/Decoder.hpp"

namespace SplatPortEngine::Recompiler::Ppc::Detail {

Mnemonic ClassifyPrimary(uint32_t Word, Instruction& Out) noexcept;
Mnemonic DecodeOp19(uint32_t Word, Instruction& Out) noexcept;
Mnemonic DecodeOp31(uint32_t Word, Instruction& Out) noexcept;
Mnemonic DecodeOp59(uint32_t Word, Instruction& Out) noexcept;
Mnemonic DecodeOp63(uint32_t Word, Instruction& Out) noexcept;
Mnemonic DecodePaired(uint32_t Word, uint32_t Op) noexcept;

} // namespace SplatPortEngine::Recompiler::Ppc::Detail
