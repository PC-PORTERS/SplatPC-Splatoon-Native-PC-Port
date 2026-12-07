#pragma once

#include <cstddef>
#include <cstdint>

struct CPUState;

namespace SplatPortEngine::Runtime {

// Default no-op stub handler referenced by generated PltAutoRegister.
void Stub(CPUState* Cpu);

namespace Cafe {

inline constexpr uint32_t ZlibGuestStreamSize = 0x38u;

void RegisterStubs(CPUState* Cpu);
void RegisterAcpNetworkTime(CPUState* Cpu);
void RegisterBossLocal(CPUState* Cpu);
void RegisterFpLab(CPUState* Cpu);
void RegisterZlibBridge(CPUState* Cpu);
void RegisterStubsSave(CPUState* Cpu);
void RegisterStubsProcUi(CPUState* Cpu);

size_t ZlibOpenStreams();
void ZlibInflateInit2(CPUState* Cpu);
void ZlibInflateInit(CPUState* Cpu);
void ZlibInflate(CPUState* Cpu);
void ZlibInflateEnd(CPUState* Cpu);
void ZlibDeflateInit2(CPUState* Cpu);
void ZlibDeflate(CPUState* Cpu);
void ZlibDeflateEnd(CPUState* Cpu);
void ZlibDeflateBound(CPUState* Cpu);

} // namespace Cafe

} // namespace SplatPortEngine::Runtime
