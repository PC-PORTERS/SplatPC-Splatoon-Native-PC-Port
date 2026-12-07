#include "Addresses/CoreInitAddrs.hpp"
#include "Cafe/CoreInit/CoreInitDetail.hpp"

namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail {

static void MEMCreateExpHeapEx(CPUState* Cpu) {
    Ret(Cpu) = CreateExpHeap(Arg(Cpu, 0), Arg(Cpu, 1), Arg(Cpu, 2));
    TraceMemOperation(Cpu, "MEMCreateExpHeapEx", Arg(Cpu, 0), Arg(Cpu, 1), Arg(Cpu, 2));
}
static void MEMDestroyExpHeap(CPUState* Cpu) {
    if (!DestroyExpHeapHandle(Arg(Cpu, 0))) Ret(Cpu) = 0u;
}
static void MEMAllocFromExpHeapEx(CPUState* Cpu) {
    Ret(Cpu) = AllocFromExpHeapHandle(Arg(Cpu, 0), Arg(Cpu, 1), Arg(Cpu, 2));
    TraceMemOperation(Cpu, "MEMAllocFromExpHeapEx", Arg(Cpu, 0), Arg(Cpu, 1), Arg(Cpu, 2));
}
static void MEMFreeToExpHeap(CPUState* Cpu) {
    FreeToExpHeapHandle(Arg(Cpu, 0), Arg(Cpu, 1));
}
static void MEMGetAllocatableSizeForExpHeapEx(CPUState* Cpu) {
    Ret(Cpu) = ExpHeapAllocatableSize(Arg(Cpu, 0), Arg(Cpu, 1));
}
void AllocatableExpHeapFallback(CPUState* Cpu) {
    MEMGetAllocatableSizeForExpHeapEx(Cpu);
}

void RegisterMemoryHeaps(CPUState* Cpu) {
    RegisterMemoryFrmHeaps(Cpu);
#ifdef ADDR_MEMCreateExpHeapEx
    OsRegister(Cpu, ADDR_MEMCreateExpHeapEx, MEMCreateExpHeapEx);
#endif
#ifdef ADDR_MEMDestroyExpHeap
    OsRegister(Cpu, ADDR_MEMDestroyExpHeap, MEMDestroyExpHeap);
#endif
#ifdef ADDR_MEMAllocFromExpHeapEx
    OsRegister(Cpu, ADDR_MEMAllocFromExpHeapEx, MEMAllocFromExpHeapEx);
#endif
#ifdef ADDR_MEMFreeToExpHeap
    OsRegister(Cpu, ADDR_MEMFreeToExpHeap, MEMFreeToExpHeap);
#endif
#ifdef ADDR_MEMGetAllocatableSizeForExpHeapEx
    OsRegister(Cpu, ADDR_MEMGetAllocatableSizeForExpHeapEx, MEMGetAllocatableSizeForExpHeapEx);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail
