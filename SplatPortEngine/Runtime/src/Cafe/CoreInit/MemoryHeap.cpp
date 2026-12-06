#include "Addresses/CoreInitAddrs.hpp"
#include "Cafe/CoreInit/CoreInitDetail.hpp"
#include "Core/MemoryAccess.hpp"
#include "MemoryLayout.hpp"
#include "Utils.hpp"

#include <cstring>
#include <iterator>
#include <map>
#include <mutex>
#include <stdexcept>
#include <unordered_map>

namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail {

static constexpr uint32_t ExpHeapHeaderSize = 0x54u;
static constexpr uint32_t ExpMBlockSize = 0x14u;
static constexpr uint32_t ExpMinSplit = 0x18u;
static constexpr uint32_t MemHeapFlagZeroClear = 1u;

struct ExpUsed {
    uint32_t Start{0};
    uint32_t End{0};
};

struct ExpHeap {
    std::map<uint32_t, uint32_t> Free;
    std::map<uint32_t, ExpUsed> Used;
    bool Clear{false};
};

static uint8_t* HeapMem = nullptr;
static bool HeapVirginZero = false;
static uint32_t HeapPtr = Common::MemoryLayout::ApplicationHeapBase;
static uint32_t HeapEnd = Common::MemoryLayout::ApplicationHeapBase + Common::MemoryLayout::ApplicationHeapSize;
static std::mutex HeapMutex;
static std::unordered_map<uint32_t, ExpHeap> ExpHeaps;

uint8_t* HeapMemoryPtr() {
    return HeapMem;
}
std::mutex& HeapStateMutex() {
    return HeapMutex;
}
bool HeapMemoryReady() {
    return HeapMem != nullptr;
}

void TraceMemOperation(const CPUState* Cpu, const char* Name, uint32_t A0, uint32_t A1, uint32_t A2) {
    static const bool Enabled = [] {
        const std::string V = Utils::GetEnv("SPLATPORT_MEM_TRACE");
        return !V.empty() && V[0] != '0';
    }();
    if (Enabled) {
        Utils::TraceLog(Utils::LogLevel::Info, "memtrace", "%s lr=%08X r3=%08X r4=%08X r5=%08X -> %08X", Name, Cpu->lr,
                        A0, A1, A2, Cpu->r[3]);
    }
}

static uint64_t AlignmentMagnitude(uint32_t Alignment) {
    const int64_t Val = static_cast<int32_t>(Alignment);
    uint64_t Mag = Val < 0 ? static_cast<uint64_t>(-Val) : static_cast<uint64_t>(Val);
    if (Mag < 4u) Mag = 4u;
    return (Mag & (Mag - 1u)) ? 0u : Mag;
}

uint64_t HeapAlignmentStrict(int32_t Alignment) {
    const uint64_t Mag = Alignment < 0 ? static_cast<uint64_t>(-int64_t(Alignment)) : static_cast<uint64_t>(Alignment);
    if (!Mag || (Mag & (Mag - 1u))) throw std::runtime_error("Heap alignment must be a nonzero power of two");
    return Mag;
}

uint32_t HeapAllocRaw(uint32_t Size, uint32_t Align) {
    if (!Size) return 0u;
    const uint64_t Alignment = AlignmentMagnitude(Align);
    if (!Alignment) return 0u;
    std::lock_guard Guard(HeapMutex);
    uint64_t Ptr = 0;
    if (static_cast<int32_t>(Align) < 0) {
        if (Size > uint64_t(HeapEnd) - HeapPtr) return 0u;
        Ptr = (uint64_t(HeapEnd) - Size) & ~(Alignment - 1u);
    } else {
        Ptr = (uint64_t(HeapPtr) + Alignment - 1u) & ~(Alignment - 1u);
    }
    if (Ptr < HeapPtr || Ptr + Size > HeapEnd) {
        Utils::TraceLog(Utils::LogLevel::Error, "coreinit", "guest heap OOM (requested 0x%X)", Size);
        return 0u;
    }
    if (static_cast<int32_t>(Align) < 0)
        HeapEnd = static_cast<uint32_t>(Ptr);
    else
        HeapPtr = static_cast<uint32_t>(Ptr + Size);
    if (!HeapVirginZero) std::memset(HeapMem + Ptr, 0, Size);
    return static_cast<uint32_t>(Ptr);
}

uint32_t GuestHeapAlloc(uint32_t Size, uint32_t Align) {
    return HeapAllocRaw(Size, Align);
}

void ResetHeaps(uint8_t* Mem, bool VirginZero) {
    HeapMem = Mem;
    HeapVirginZero = VirginZero;
    HeapPtr = Common::MemoryLayout::ApplicationHeapBase;
    HeapEnd = Common::MemoryLayout::ApplicationHeapBase + Common::MemoryLayout::ApplicationHeapSize;
    {
        std::lock_guard Guard(HeapMutex);
        ExpHeaps.clear();
    }
    ResetFrmHeaps();
}

uint32_t CreateExpHeap(uint32_t Start, uint32_t Size, uint32_t Flags) {
    const uint64_t First = (uint64_t(Start) + 3u) & ~uint64_t(3u);
    const uint64_t End = (uint64_t(Start) + Size) & ~uint64_t(3u);
    if (!First || First > End || End - First < ExpHeapHeaderSize + ExpMBlockSize) return 0u;
    if (!MemoryAccessible(HeapMem, static_cast<uint32_t>(First), End - First)) {
        throw std::runtime_error("Expanded heap region is outside accessible guest memory");
    }
    std::lock_guard Guard(HeapMutex);
    ExpHeap Heap{{}, {}, (Flags & MemHeapFlagZeroClear) != 0u};
    Heap.Free[static_cast<uint32_t>(First + ExpHeapHeaderSize)] = static_cast<uint32_t>(End);
    ExpHeaps[static_cast<uint32_t>(First)] = std::move(Heap);
    return static_cast<uint32_t>(First);
}

static uint32_t AllocFromExpHeap(ExpHeap& Heap, uint32_t Requested, int32_t Alignment) {
    const bool Tail = Alignment < 0;
    const uint64_t Align = HeapAlignmentStrict(Alignment);
    const uint64_t Size = ((Requested ? uint64_t(Requested) : 1u) + 3u) & ~uint64_t(3u);
    auto Fits = [&](uint32_t Header, uint32_t End, uint64_t& MemOut) {
        const uint64_t Data = uint64_t(Header) + ExpMBlockSize;
        if (Tail) {
            if (Size > End - Data) return false;
            MemOut = (uint64_t(End) - Size) & ~(Align - 1u);
            return MemOut >= Data;
        }
        MemOut = (Data + Align - 1u) & ~(Align - 1u);
        return MemOut + Size <= End;
    };
    uint64_t Memory = 0;
    auto Block = Heap.Free.end();
    if (Tail) {
        for (auto It = Heap.Free.rbegin(); It != Heap.Free.rend(); ++It) {
            if (Fits(It->first, It->second, Memory)) {
                Block = std::prev(It.base());
                break;
            }
        }
    } else {
        for (auto It = Heap.Free.begin(); It != Heap.Free.end(); ++It) {
            if (Fits(It->first, It->second, Memory)) {
                Block = It;
                break;
            }
        }
    }
    if (Block == Heap.Free.end()) return 0u;

    const uint32_t RegionStart = Block->first, RegionEnd = Block->second;
    Heap.Free.erase(Block);
    uint64_t UsedStart = RegionStart, UsedEnd = RegionEnd;
    const uint64_t LeftEnd = Memory - ExpMBlockSize, RightStart = Memory + Size;
    if (Tail && LeftEnd - RegionStart >= ExpMinSplit) {
        Heap.Free[RegionStart] = static_cast<uint32_t>(LeftEnd);
        UsedStart = LeftEnd;
    }
    if (!Tail && RegionEnd - RightStart >= ExpMinSplit) {
        Heap.Free[static_cast<uint32_t>(RightStart)] = RegionEnd;
        UsedEnd = RightStart;
    }
    if (Heap.Clear) std::memset(HeapMem + UsedStart, 0, size_t(UsedEnd - UsedStart));
    Heap.Used[static_cast<uint32_t>(Memory)] =
        ExpUsed{static_cast<uint32_t>(UsedStart), static_cast<uint32_t>(UsedEnd)};
    return static_cast<uint32_t>(Memory);
}

static void FreeToExpHeap(ExpHeap& Heap, uint32_t Memory) {
    const auto Used = Heap.Used.find(Memory);
    if (Used == Heap.Used.end()) throw std::runtime_error("MEMFreeToExpHeap block is not allocated from this heap");
    uint32_t Start = Used->second.Start, End = Used->second.End;
    Heap.Used.erase(Used);
    if (const auto Next = Heap.Free.find(End); Next != Heap.Free.end()) {
        End = Next->second;
        Heap.Free.erase(Next);
    }
    auto Prev = Heap.Free.lower_bound(Start);
    if (Prev != Heap.Free.begin() && std::prev(Prev)->second == Start) {
        --Prev;
        Start = Prev->first;
        Heap.Free.erase(Prev);
    }
    if (End - Start >= ExpMBlockSize) Heap.Free[Start] = End;
}

bool DestroyExpHeapHandle(uint32_t Handle) {
    std::lock_guard Guard(HeapMutex);
    return ExpHeaps.erase(Handle) != 0u;
}

uint32_t AllocFromExpHeapHandle(uint32_t Handle, uint32_t Size, uint32_t Align) {
    {
        std::lock_guard Guard(HeapMutex);
        if (const auto It = ExpHeaps.find(Handle); It != ExpHeaps.end()) {
            return AllocFromExpHeap(It->second, Size, static_cast<int32_t>(Align));
        }
    }
    return HeapAllocRaw(Size, Align ? Align : 4u);
}

void FreeToExpHeapHandle(uint32_t Handle, uint32_t Memory) {
    std::lock_guard Guard(HeapMutex);
    if (const auto It = ExpHeaps.find(Handle); It != ExpHeaps.end() && Memory) FreeToExpHeap(It->second, Memory);
}

uint32_t ExpHeapAllocatableSize(uint32_t Handle, uint32_t Align) {
    const uint64_t Alignment = AlignmentMagnitude(Align);
    if (!Alignment) return 0u;
    std::lock_guard Guard(HeapMutex);
    if (const auto It = ExpHeaps.find(Handle); It != ExpHeaps.end()) {
        uint64_t Best = 0;
        for (const auto& [Header, End] : It->second.Free) {
            const uint64_t Aligned = ((uint64_t(Header) + ExpMBlockSize) + Alignment - 1u) & ~(Alignment - 1u);
            if (Aligned < End && End - Aligned > Best) Best = End - Aligned;
        }
        return static_cast<uint32_t>(Best);
    }
    const uint64_t Start = (uint64_t(HeapPtr) + Alignment - 1u) & ~(Alignment - 1u);
    return Start <= HeapEnd ? static_cast<uint32_t>(HeapEnd - Start) : 0u;
}

} // namespace SplatPortEngine::Runtime::Cafe::CoreInitDetail
