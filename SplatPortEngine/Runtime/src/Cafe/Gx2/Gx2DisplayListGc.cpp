#include "Cafe/Gx2/Gx2DisplayListStoreDetail.hpp"

#include <mutex>

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

void ReclaimDeadChunksLocked(DisplayListStoreState& S, uint8_t* Mem) {
    const size_t ChunkCount = S.Recordings.Chunks.size();
    if (!ChunkCount) return;
    constexpr size_t ScanLimit = 8u;
    for (size_t Step = 0u; Step < ScanLimit; ++Step) {
        if (S.NextGcChunk >= ChunkCount) S.NextGcChunk = 0u;
        const size_t ChunkIdx = S.NextGcChunk++;
        if ((ChunkIdx + 1u) * RecordingChunkTable::ChunkSize > S.NextRecordingId) continue;
        auto& ChunkPtr = S.Recordings.Chunks[ChunkIdx];
        if (!ChunkPtr) continue;

        bool AllDead = true;
        for (size_t Offset = 0u; Offset < RecordingChunkTable::ChunkSize; ++Offset) {
            const uint32_t Id = static_cast<uint32_t>(ChunkIdx * RecordingChunkTable::ChunkSize + Offset);
            const auto& Entry = (*ChunkPtr)[Offset];
            if (Id == S.EmptyListId || Entry.Commands || Entry.Baked) {
                AllDead = false;
                break;
            }
            if (Entry.Flags & RecordingEntry::FlagDead) continue;
            if (IsArchiveTokenLive(Entry.ArchiveOffset)) {
                AllDead = false;
                break;
            }
            if ((Entry.Flags & RecordingEntry::FlagTagged) && IsTagMatchAtOrigin(Mem, Entry.Buffer, Id)) {
                AllDead = false;
                break;
            }
        }
        if (!AllDead) continue;
        for (size_t Offset = 0u; Offset < RecordingChunkTable::ChunkSize; ++Offset) {
            const uint32_t Id = static_cast<uint32_t>(ChunkIdx * RecordingChunkTable::ChunkSize + Offset);
            ClearBufferMappingLocked(S, Id, (*ChunkPtr)[Offset].Buffer);
        }
        ChunkPtr.reset();
    }
}

void ClearAllRecordingsLocked(DisplayListStoreState& S) {
    for (uint32_t Id = 0u; Id < S.NextRecordingId; ++Id) RemoveListQueries(Id);
    S.Recordings = {};
    S.ListByBuffer.clear();
    S.ContentSlots.fill({});
    S.RecentTaggedBuffers.fill(0u);
    S.RecentTaggedCursor = 0u;
    S.SnapshotsByBuffer.clear();
    S.ResidentLru.clear();
    S.LiveBakedLru.clear();
    S.EmptyListId = UINT32_MAX;
    S.NextRecordingId = 0u;
    S.TotalResidentBytes = 0u;
    S.NextGcChunk = 0u;
    S.TaggedPruneEpoch.fetch_add(1u, std::memory_order_release);
    S.UntaggedPruneEpoch.fetch_add(1u, std::memory_order_release);
    S.UntaggedPublishEpoch.fetch_add(1u, std::memory_order_release);
}

void SetDisplayListLimitsForTest(size_t MaxEntries, size_t MaxBytes) {
    auto& S = GetStoreState();
    std::unique_lock Guard(S.Mutex);
    S.MaxResidentEntries = MaxEntries ? MaxEntries : 16384u;
    S.MaxResidentBytes = MaxBytes ? MaxBytes : (128ull << 20);
}

void ResetDisplayListStoreForTest() {
    auto& S = GetStoreState();
    std::unique_lock Guard(S.Mutex);
    ClearAllRecordingsLocked(S);
    SetArchiveGenerationLimitForTest(0u);
}

size_t DisplayListResidentBytes() {
    auto& S = GetStoreState();
    std::shared_lock Guard(S.Mutex);
    return S.TotalResidentBytes;
}

size_t DisplayListResidentCount() {
    auto& S = GetStoreState();
    std::shared_lock Guard(S.Mutex);
    return S.ResidentLru.size();
}

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail
