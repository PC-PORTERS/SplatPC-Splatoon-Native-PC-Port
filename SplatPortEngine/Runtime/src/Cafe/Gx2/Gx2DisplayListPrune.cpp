#include "Cafe/Gx2/Gx2DisplayListStoreDetail.hpp"
#include "Core/MemoryAccess.hpp"

#include <algorithm>
#include <mutex>

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

static size_t EstimateCommandsBytes(const std::vector<RecordedCommand>& Commands) {
    size_t Total = Commands.capacity() * sizeof(RecordedCommand);
    for (const auto& Cmd : Commands) {
        Total += Cmd.Words.capacity() * sizeof(uint32_t) + Cmd.Descriptor.capacity();
    }
    return Total;
}

static size_t EstimateBakedBytes(const BakedList& Baked) {
    size_t Total = sizeof(BakedList) + Baked.Ops.capacity() * sizeof(BakedOp) +
                   Baked.CallPool.capacity() * sizeof(RecordedCommand) + Baked.WordPool.capacity() * sizeof(uint32_t) +
                   Baked.DescPool.capacity();
    for (const auto& Cmd : Baked.CallPool) {
        Total += Cmd.Words.capacity() * sizeof(uint32_t) + Cmd.Descriptor.capacity();
    }
    return Total;
}

size_t EstimateRecordingBytes(const RecordingEntry& Entry) {
    size_t Total = 0u;
    if (Entry.Commands) Total += EstimateCommandsBytes(*Entry.Commands);
    if (Entry.Baked) Total += EstimateBakedBytes(*Entry.Baked);
    return Total;
}

void UpdateEntryBytesLocked(DisplayListStoreState& S, RecordingEntry& Entry) {
    const size_t NewBytes = EstimateRecordingBytes(Entry);
    if (S.TotalResidentBytes >= Entry.Bytes)
        S.TotalResidentBytes -= Entry.Bytes;
    else
        S.TotalResidentBytes = 0u;
    Entry.Bytes = NewBytes;
    S.TotalResidentBytes += NewBytes;
}

void ClearBufferMappingLocked(DisplayListStoreState& S, uint32_t Id, uint32_t Buffer) {
    if (!Buffer) return;
    if (const auto It = S.ListByBuffer.find(Buffer); It != S.ListByBuffer.end() && It->second == Id) {
        S.ListByBuffer.erase(It);
    }
}

void ReleaseEntryPayloadsLocked(DisplayListStoreState& S, uint32_t Id, RecordingEntry& Entry, bool DropBaked) {
    Entry.Commands.reset();
    if (DropBaked) {
        Entry.Baked.reset();
        if (S.TotalResidentBytes >= Entry.Bytes)
            S.TotalResidentBytes -= Entry.Bytes;
        else
            S.TotalResidentBytes = 0u;
        Entry.Bytes = 0u;
        RemoveListQueries(Id);
    } else {
        UpdateEntryBytesLocked(S, Entry);
    }
}

bool IsTagMatchAtOrigin(uint8_t* Mem, uint32_t Buffer, uint32_t Id) {
    return Mem && Buffer && MemoryAccessible(Mem, Buffer, 12u) && Read32(Mem, Buffer) == DlTagNop &&
           Read32(Mem, Buffer + 4u) == DlTagMagic && Read32(Mem, Buffer + 8u) == Id;
}

static uint64_t ArchiveEntryPayload(const RecordingEntry& R, bool StillAtOrigin) {
    const bool Exec =
        R.ExecutedAtOrigin.Load() || (R.Baked && R.Baked->LastExecAddr.load(std::memory_order_relaxed) != 0u);
    const bool Staging = (R.Flags & RecordingEntry::FlagStagingOrigin) != 0u;
    if (R.Baked) return ArchiveBaked(*R.Baked, Exec, StillAtOrigin, Staging);
    if (R.Commands) return ArchiveCommands(*R.Commands, Exec, StillAtOrigin, Staging);
    return NotArchivedOffset();
}

static bool ResolveOriginAddressLocked(DisplayListStoreState& S, uint8_t* Mem, uint32_t Id, RecordingEntry& R,
                                       uint32_t PendingBuffer) {
    if (!(R.Flags & RecordingEntry::FlagTagged)) return false;
    if (R.Buffer && R.Buffer != PendingBuffer && IsTagMatchAtOrigin(Mem, R.Buffer, Id)) return true;
    const uint32_t ExecAddr = R.Baked ? R.Baked->LastExecAddr.load(std::memory_order_relaxed) : 0u;
    if (!ExecAddr || ExecAddr == PendingBuffer || ExecAddr == R.Buffer || !IsTagMatchAtOrigin(Mem, ExecAddr, Id))
        return false;
    ClearBufferMappingLocked(S, Id, R.Buffer);
    R.Buffer = ExecAddr;
    S.ListByBuffer[ExecAddr] = Id;
    R.Touched.Set();
    return true;
}

void PruneResidentLocked(DisplayListStoreState& S, uint8_t* Mem, uint32_t ExcludeId, uint32_t PendingBuffer) {
    const size_t Budget = std::min<size_t>(S.ResidentLru.size(), 1024u);
    size_t Checked = 0u;
    while ((S.ResidentLru.size() > S.MaxResidentEntries || S.TotalResidentBytes > S.MaxResidentBytes) &&
           Checked < Budget && !S.ResidentLru.empty()) {
        if (S.ResidentLru.front() == ExcludeId) break;
        const uint32_t OldId = S.ResidentLru.front();
        S.ResidentLru.pop_front();
        ++Checked;
        if (OldId == S.EmptyListId) continue;

        RecordingEntry* R = S.Recordings.Find(OldId);
        if (!R || (R->Flags & RecordingEntry::FlagDead) || (!R->Commands && !R->Baked)) {
            RemoveListQueries(OldId);
            continue;
        }
        const bool IsTagged = (R->Flags & RecordingEntry::FlagTagged) != 0u;
        const bool StillAtOrigin = ResolveOriginAddressLocked(S, Mem, OldId, *R, PendingBuffer);
        if (!StillAtOrigin) {
            if (IsTagged) {
                // Copied display lists reuse staging buffers; archive into bounded cold storage.
                const bool Live = IsArchiveTokenLive(R->ArchiveOffset);
                if (!Live || !IsArchiveTokenCurrentGen(R->ArchiveOffset)) {
                    const uint64_t NewToken = ArchiveEntryPayload(*R, false);
                    if (NewToken != NotArchivedOffset() || !Live) R->ArchiveOffset = NewToken;
                }
                ReleaseEntryPayloadsLocked(S, OldId, *R, true);
                ClearBufferMappingLocked(S, OldId, R->Buffer);
                if (R->ArchiveOffset == NotArchivedOffset()) R->Flags |= RecordingEntry::FlagDead;
                S.TaggedPruneEpoch.fetch_add(1u, std::memory_order_release);
            } else {
                R->Flags |= RecordingEntry::FlagDead;
                ReleaseEntryPayloadsLocked(S, OldId, *R, true);
                ClearBufferMappingLocked(S, OldId, R->Buffer);
                S.UntaggedPruneEpoch.fetch_add(1u, std::memory_order_release);
            }
            continue;
        }

        if (R->Commands && R->Baked) ReleaseEntryPayloadsLocked(S, OldId, *R, false);
        if (R->Baked) {
            if (!(R->Flags & RecordingEntry::FlagInBakedLru)) {
                R->Flags |= RecordingEntry::FlagInBakedLru;
                S.LiveBakedLru.push_back(OldId);
            }
        } else {
            S.ResidentLru.push_back(OldId);
        }
    }

    const size_t HardLiveEntryCap = std::min<size_t>(S.MaxResidentEntries * 32u, 131072u);
    const size_t BakedBudget = std::min<size_t>(S.LiveBakedLru.size(), 256u);
    size_t BakedChecked = 0u;
    while ((S.TotalResidentBytes > S.MaxResidentBytes || S.LiveBakedLru.size() > HardLiveEntryCap) &&
           BakedChecked < BakedBudget && !S.LiveBakedLru.empty()) {
        const uint32_t OldId = S.LiveBakedLru.front();
        S.LiveBakedLru.pop_front();
        ++BakedChecked;
        RecordingEntry* R = S.Recordings.Find(OldId);
        if (!R || (R->Flags & RecordingEntry::FlagDead) || (!R->Commands && !R->Baked)) {
            if (R) R->Flags &= ~RecordingEntry::FlagInBakedLru;
            RemoveListQueries(OldId);
            continue;
        }
        R->Flags &= ~RecordingEntry::FlagInBakedLru;
        const bool StillAtOrigin = ResolveOriginAddressLocked(S, Mem, OldId, *R, PendingBuffer);
        const bool WasTouched =
            R->Touched.Load() || (R->Baked && R->Baked->Touched.load(std::memory_order_relaxed) != 0u);
        if (StillAtOrigin && WasTouched) {
            R->Touched.Clear();
            if (R->Baked) R->Baked->Touched.store(0u, std::memory_order_relaxed);
            R->Flags |= RecordingEntry::FlagInBakedLru;
            S.LiveBakedLru.push_back(OldId);
            continue;
        }
        const bool Live = IsArchiveTokenLive(R->ArchiveOffset);
        const bool NeedPromote = !Live || !IsArchiveTokenCurrentGen(R->ArchiveOffset) ||
                                 (StillAtOrigin && !IsArchiveTokenPinned(R->ArchiveOffset));
        if (NeedPromote) {
            const uint64_t NewToken = ArchiveEntryPayload(*R, StillAtOrigin);
            if (NewToken != NotArchivedOffset() || !Live) R->ArchiveOffset = NewToken;
        }
        ReleaseEntryPayloadsLocked(S, OldId, *R, true);
        if (!StillAtOrigin) {
            ClearBufferMappingLocked(S, OldId, R->Buffer);
            if (R->ArchiveOffset == NotArchivedOffset()) R->Flags |= RecordingEntry::FlagDead;
        }
        S.TaggedPruneEpoch.fetch_add(1u, std::memory_order_release);
    }
    ReclaimDeadChunksLocked(S, Mem);
}

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail
