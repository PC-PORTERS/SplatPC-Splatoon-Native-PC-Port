#include "Cafe/CoreInit/CoreInitDetail.hpp"
#include "Core/MemoryAccess.hpp"
#include "GameRevision.hpp"

#include <stdexcept>

namespace SplatPortEngine::Runtime::Cafe {
namespace CoreInitDetail {

void ResetHeaps(uint8_t* Mem, bool VirginZero);
void InitDefaultBaseHeaps();
uint32_t GuestHeapAlloc(uint32_t Size, uint32_t Align);
void RegisterMemoryHeaps(CPUState* Cpu);
bool HeapMemoryReady();

static void MEMAllocFromDefaultHeap(CPUState* Cpu) {
    Ret(Cpu) = GuestHeapAlloc(Arg(Cpu, 0), 4u);
}
static void MEMAllocFromDefaultHeapEx(CPUState* Cpu) {
    Ret(Cpu) = GuestHeapAlloc(Arg(Cpu, 0), Arg(Cpu, 1) ? Arg(Cpu, 1) : 4u);
}
static void MEMFreeToDefaultHeap(CPUState* Cpu) {
    (void)Cpu;
}

static void PatchDimports(CPUState* Cpu) {
    if (!Cpu || !Cpu->mem) return;
    namespace Globals = Manifest::Globals;
    auto RegSlot = [&](uint32_t Addr, HostFunc Fn) {
        Write32(Cpu->mem, Addr, Addr);
        OsRegister(Cpu, Addr, Fn);
    };
    RegSlot(Globals::HeapAllocSlot, MEMAllocFromDefaultHeap);
    RegSlot(Globals::HeapAllocExSlot, MEMAllocFromDefaultHeapEx);
    RegSlot(Globals::HeapFreeSlot, MEMFreeToDefaultHeap);
    Write16(Cpu->mem, Globals::FopenMaxSlot, 20u);
}

void RegisterMemory(CPUState* Cpu) {
    RegisterMemoryHeaps(Cpu);
    PatchDimports(Cpu);
}

} // namespace CoreInitDetail

void CoreInitMemoryInit(uint8_t* Mem, bool VirginZero) {
    CoreInitDetail::ResetHeaps(Mem, VirginZero);
    if (Mem) CoreInitDetail::InitDefaultBaseHeaps();
}

void CoreInitDimportRepatch(CPUState* Cpu) {
    CoreInitDetail::PatchDimports(Cpu);
}

uint32_t CoreInitAllocSystemBlock(uint32_t Size) {
    if (!CoreInitDetail::HeapMemoryReady()) throw std::runtime_error("CoreInit memory is not initialized");
    return CoreInitDetail::GuestHeapAlloc(Size, 64u);
}

} // namespace SplatPortEngine::Runtime::Cafe
