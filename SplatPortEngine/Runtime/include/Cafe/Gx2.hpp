#pragma once

#include <cstdint>

struct CPUState;

namespace SplatPortEngine::Runtime::Cafe {

void RegisterGx2(CPUState* Cpu);
void Gx2QueryRenderBegin(uint32_t Address);
void Gx2QueryRenderEnd(uint32_t Address, uint64_t Serial);
void Gx2QueryRenderPublished(uint32_t Address, uint64_t Samples);

} // namespace SplatPortEngine::Runtime::Cafe
