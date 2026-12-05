#include "Addresses/CoreInitAddrs.hpp"
#include "Cafe/CoreInit/CoreInitDetail.hpp"
#include "Core/MemoryAccess.hpp"
#include "MemoryLayout.hpp"

#include <cstring>
#include <stdexcept>
#include <unordered_map>

namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail {

static constexpr uint32_t FrmHeapHeaderSize = 0x4Cu;
static constexpr uint32_t MemHeapFlagZeroClear = 1u;

struct FrmHeap {
    uint32_t Head{0};
    uint32_t Tail{0};
    bool Clear{false};
};

static std::unordered_map<uint32_t, FrmHeap> FrmHeaps;
static uint32_t Mem1Heap = 0;
static uint32_t FgHeap = 0;

void ResetFrmHeaps() {
    std::lock_guard Guard(HeapStateMutex());
    FrmHeaps.clear();
}

static uint32_t CreateFrmHeap(uint32_t Start, uint32_t Size, uint32_t Flags) {
    uint8_t* Mem = HeapMemoryPtr();
    const uint64_t First = (uint64_t(Start) + 3u) & ~uint64_t(3u);
    const uint64_t End = (uint64_t(Start) + Size) & ~uint64_t(3u);
    if (!First || First > End || End - First < FrmHeapHeaderSize) return 0u;
    if (!MemoryAccessible(Mem, static_cast<uint32_t>(First), End - First)) {
        throw std::runtime_error("Frame heap region is outside accessible guest memory");
    }
    std::lock_guard Guard(HeapStateMutex());
    FrmHeaps[static_cast<uint32_t>(First)] = FrmHeap{static_cast<uint32_t>(First + FrmHeapHeaderSize),
                                                     static_cast<uint32_t>(End), (Flags & MemHeapFlagZeroClear) != 0u};
    return static_cast<uint32_t>(First);
}

void InitDefaultBaseHeaps() {
    namespace MemMap = Common::MemoryLayout;
    Mem1Heap = CreateFrmHeap(MemMap::Mem1Base, MemMap::Mem1Size, 0u);
    FgHeap = CreateFrmHeap(MemMap::FgFreeBase, MemMap::FgFreeSize, 0u);
}

static void MEMGetBaseHeapHandle(CPUState* Cpu) {
    const uint32_t Slot = Arg(Cpu, 0);
    Ret(Cpu) = Slot == 0u ? Mem1Heap : (Slot == 1u ? 0x50000001u : (Slot == 8u ? FgHeap : 0u));
    TraceMemOperation(Cpu, "MEMGetBaseHeapHandle", Slot, 0u, 0u);
}

static void MEMCreateFrmHeapEx(CPUState* Cpu) {
    Ret(Cpu) = CreateFrmHeap(Arg(Cpu, 0), Arg(Cpu, 1), Arg(Cpu, 2));
    TraceMemOperation(Cpu, "MEMCreateFrmHeapEx", Arg(Cpu, 0), Arg(Cpu, 1), Arg(Cpu, 2));
}

static void MEMDestroyFrmHeap(CPUState* Cpu) {
    std::lock_guard Guard(HeapStateMutex());
    if (!FrmHeaps.erase(Arg(Cpu, 0))) Ret(Cpu) = 0u;
}

static void MEMAllocFromFrmHeapEx(CPUState* Cpu) {
    const uint32_t H = Arg(Cpu, 0), B = Arg(Cpu, 1), C = Arg(Cpu, 2);
    bool Owned = false, Clear = false;
    uint32_t Result = 0;
    uint64_t ClearBegin = 0, ClearEnd = 0;
    {
        std::lock_guard Guard(HeapStateMutex());
        const auto It = FrmHeaps.find(H);
        if (It != FrmHeaps.end()) {
            Owned = true;
            const uint64_t Alignment = HeapAlignmentStrict(static_cast<int32_t>(C));
            const uint64_t Size = ((B ? uint64_t(B) : 4u) + 3u) & ~uint64_t(3u);
            FrmHeap& F = It->second;
            if (static_cast<int32_t>(C) >= 0) {
                const uint64_t Start = (uint64_t(F.Head) + Alignment - 1u) & ~(Alignment - 1u);
                if (Start + Size <= F.Tail) {
                    ClearBegin = F.Head;
                    ClearEnd = Start + Size;
                    F.Head = static_cast<uint32_t>(Start + Size);
                    Result = static_cast<uint32_t>(Start);
                }
            } else if (Size <= F.Tail) {
                const uint64_t Start = (uint64_t(F.Tail) - Size) & ~(Alignment - 1u);
                if (Start >= F.Head) {
                    ClearBegin = Start;
                    ClearEnd = F.Tail;
                    F.Tail = static_cast<uint32_t>(Start);
                    Result = static_cast<uint32_t>(Start);
                }
            }
            Clear = F.Clear && Result;
        }
    }
    if (Clear) std::memset(HeapMemoryPtr() + ClearBegin, 0, size_t(ClearEnd - ClearBegin));
    Ret(Cpu) = Owned ? Result : HeapAllocRaw(B, C ? C : 4u);
    TraceMemOperation(Cpu, "MEMAllocFromFrmHeapEx", H, B, C);
}

static void MEMGetAllocatableSizeForFrmHeapEx(CPUState* Cpu) {
    {
        std::lock_guard Guard(HeapStateMutex());
        const auto It = FrmHeaps.find(Arg(Cpu, 0));
        if (It != FrmHeaps.end()) {
            const uint64_t Alignment = HeapAlignmentStrict(static_cast<int32_t>(Arg(Cpu, 1)));
            if (static_cast<int32_t>(Arg(Cpu, 1)) < 0)
                throw std::runtime_error("Frame heap allocatable size for tail alignment is unsupported");
            const uint64_t Start = (uint64_t(It->second.Head) + Alignment - 1u) & ~(Alignment - 1u);
            Ret(Cpu) = Start <= It->second.Tail ? static_cast<uint32_t>(It->second.Tail - Start) : 0u;
            return;
        }
    }
    AllocatableExpHeapFallback(Cpu);
}

void RegisterMemoryFrmHeaps(CPUState* Cpu) {
#ifdef ADDR_MEMGetBaseHeapHandle
    OsRegister(Cpu, ADDR_MEMGetBaseHeapHandle, MEMGetBaseHeapHandle);
#endif
#ifdef ADDR_MEMCreateFrmHeapEx
    OsRegister(Cpu, ADDR_MEMCreateFrmHeapEx, MEMCreateFrmHeapEx);
#endif
#ifdef ADDR_MEMDestroyFrmHeap
    OsRegister(Cpu, ADDR_MEMDestroyFrmHeap, MEMDestroyFrmHeap);
#endif
#ifdef ADDR_MEMAllocFromFrmHeapEx
    OsRegister(Cpu, ADDR_MEMAllocFromFrmHeapEx, MEMAllocFromFrmHeapEx);
#endif
#ifdef ADDR_MEMGetAllocatableSizeForFrmHeapEx
    OsRegister(Cpu, ADDR_MEMGetAllocatableSizeForFrmHeapEx, MEMGetAllocatableSizeForFrmHeapEx);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail
