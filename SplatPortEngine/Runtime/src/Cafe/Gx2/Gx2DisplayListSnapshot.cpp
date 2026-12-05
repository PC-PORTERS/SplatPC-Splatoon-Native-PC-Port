#include "Cafe/Gx2/Gx2DisplayListDetail.hpp"

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

uint32_t DisplayListCreateSnapshot(CPUState* Cpu, uint32_t Buffer, uint32_t Capacity, DescriptorFn Fn,
                                   std::span<const uint8_t> Snapshot) {
    if (!Cpu || !Fn || !Buffer || Capacity < 12u || Snapshot.empty() || DisplayListOpen()) return 0u;
    const uint64_t Hash = HashSnapshot(Snapshot);
    uint32_t ReusedSize = 0;
    if (TryReuseSnapshot(Cpu->mem, Buffer, Capacity, Fn, Snapshot, Hash, ReusedSize)) return ReusedSize;
    const uint32_t S0 = Cpu->r[3], S1 = Cpu->r[4];
    Cpu->r[3] = Buffer;
    Cpu->r[4] = Capacity;
    SetPrivateDisplayListBuilder(true);
    BeginOpenDisplayList(Cpu);
    DisplayListRecordSnapshot(Fn, Cpu, Snapshot);
    EndOpenDisplayList(Cpu);
    SetPrivateDisplayListBuilder(false);
    const uint32_t Size = Cpu->r[3];
    Cpu->r[3] = S0;
    Cpu->r[4] = S1;
    if (Size) {
        const uint32_t Id = FindRecordedListId(Cpu->mem, Buffer, Size);
        if (Id != UINT32_MAX) RememberSnapshotEntry(Buffer, Fn, Hash, Id);
    }
    return Size;
}

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail
