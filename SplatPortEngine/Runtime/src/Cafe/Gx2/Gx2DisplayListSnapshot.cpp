#include "Cafe/Gx2/Gx2DisplayListStoreDetail.hpp"
#include "Core/MemoryAccess.hpp"

#include <cstring>
#include <mutex>

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

static const RecordedCommand* SnapshotCommandOf(const RecordingEntry& R) {
    if (R.Commands && R.Commands->size() == 1u) return &(*R.Commands)[0];
    if (R.Baked && R.Baked->Ops.size() == 1u && R.Baked->Ops[0].Kind == BakedOpKind::Descriptor &&
        R.Baked->CallPool.size() == 1u) {
        return &R.Baked->CallPool[0];
    }
    return nullptr;
}

bool TryReuseSnapshot(uint8_t* Mem, uint32_t Buffer, uint32_t Capacity, DescriptorFn Fn,
                      std::span<const uint8_t> Snapshot, uint64_t Hash, uint32_t& OutSize) {
    auto& S = GetStoreState();
    std::lock_guard Guard(S.Mutex);
    const auto It = S.SnapshotsByBuffer.find(Buffer);
    if (It == S.SnapshotsByBuffer.end()) return false;
    for (const auto& Slot : It->second) {
        if (Slot.Fn != Fn || Slot.Hash != Hash) continue;
        const RecordingEntry* R = S.Recordings.Find(Slot.Id);
        if (!R || (R->Flags & RecordingEntry::FlagDead)) continue;
        const RecordedCommand* C = SnapshotCommandOf(*R);
        if (!C || C->DescFn != Fn || C->Fn || C->Descriptor.size() != Snapshot.size() ||
            std::memcmp(C->Descriptor.data(), Snapshot.data(), Snapshot.size()) != 0) {
            continue;
        }
        S.ListByBuffer[Buffer] = Slot.Id;
        S.UntaggedPublishEpoch.fetch_add(1u, std::memory_order_release);
        if (Capacity >= 12u && MemoryAccessible(Mem, Buffer, 12u)) {
            Write32(Mem, Buffer, DlTagNop);
            Write32(Mem, Buffer + 4u, DlTagMagic);
            Write32(Mem, Buffer + 8u, Slot.Id);
        }
        OutSize = Slot.Size;
        return true;
    }
    return false;
}

void RememberSnapshotEntry(uint32_t Buffer, DescriptorFn Fn, uint64_t Hash, uint32_t Id) {
    auto& S = GetStoreState();
    std::lock_guard Guard(S.Mutex);
    auto& Ring = S.SnapshotsByBuffer[Buffer];
    for (size_t I = Ring.size() - 1u; I > 0u; --I) Ring[I] = Ring[I - 1u];
    Ring[0] = {Fn, Hash, Id, 32u};
}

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
