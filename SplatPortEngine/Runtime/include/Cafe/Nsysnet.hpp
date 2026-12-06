#pragma once

#include <cstdint>

struct CPUState;

namespace SplatPortEngine::Runtime::Cafe {

void RegisterNsysnet(CPUState* Cpu);
void InstallNetProbes(CPUState* Cpu);
void AllowNetPeer(uint32_t Address);
void NetNote(const char* What, const char* Detail);

} // namespace SplatPortEngine::Runtime::Cafe
