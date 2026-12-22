#pragma once

#include "Cafe/Gx2/Gx2DisplayListDetail.hpp"

#include <array>
#include <atomic>
#include <deque>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>
#include <vector>

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

struct AtomicFlag {
    std::atomic<uint8_t> Value{0};
    AtomicFlag() = default;
    AtomicFlag(AtomicFlag&& Other) noexcept : Value(Other.Value.load(std::memory_order_relaxed)) {}
    AtomicFlag& operator=(AtomicFlag&& Other) noexcept {
        Value.store(Other.Value.load(std::memory_order_relaxed), std::memory_order_relaxed);
        return *this;
    }
    bool Load() const noexcept { return Value.load(std::memory_order_relaxed) != 0u; }
    void Set() noexcept { Value.store(1u, std::memory_order_relaxed); }
    void Clear() noexcept { Value.store(0u, std::memory_order_relaxed); }
};

struct RecordingEntry {
    SharedCommands Commands;
    SharedBaked Baked;
    uint64_t ArchiveOffset{NotArchivedOffset()};
    size_t Bytes{0};
    uint32_t Buffer{0};
    uint8_t Flags{0};
    AtomicFlag ExecutedAtOrigin;
    AtomicFlag Touched;
    static constexpr uint8_t FlagTagged = 1u;
    static constexpr uint8_t FlagDead = 2u;
    static constexpr uint8_t FlagInBakedLru = 4u;
    static constexpr uint8_t FlagStagingOrigin = 8u;
};

struct RecordingChunkTable {
    static constexpr size_t ChunkSize = 256u;
    std::vector<std::unique_ptr<std::array<RecordingEntry, ChunkSize>>> Chunks;
    size_t Count{0};

    RecordingEntry* Find(uint32_t Id) {
        const size_t Chunk = Id / ChunkSize;
        if (Id >= Count || Chunk >= Chunks.size() || !Chunks[Chunk]) return nullptr;
        return &(*Chunks[Chunk])[Id % ChunkSize];
    }

    RecordingEntry& Insert(uint32_t Id, RecordingEntry Entry) {
        while (Count <= Id) {
            if ((Count % ChunkSize) == 0u) Chunks.push_back(nullptr);
            ++Count;
        }
        auto& C = Chunks[Id / ChunkSize];
        if (!C) C = std::make_unique<std::array<RecordingEntry, ChunkSize>>();
        (*C)[Id % ChunkSize] = std::move(Entry);
        return (*C)[Id % ChunkSize];
    }
};

struct ContentSlot {
    uint64_t Hash{0};
    uint32_t Id{0};
    bool Used{false};
};

struct SnapshotEntry {
    DescriptorFn Fn{nullptr};
    uint64_t Hash{0};
    uint32_t Id{0};
    uint32_t Size{0};
};

struct DisplayListStoreState {
    std::shared_mutex Mutex;
    RecordingChunkTable Recordings;
    std::unordered_map<uint32_t, uint32_t> ListByBuffer;
    std::array<ContentSlot, 16384> ContentSlots{};
    std::array<uint32_t, 256> RecentTaggedBuffers{};
    size_t RecentTaggedCursor{0};
    std::unordered_map<uint32_t, std::array<SnapshotEntry, 8>> SnapshotsByBuffer;
    std::deque<uint32_t> ResidentLru;
    std::deque<uint32_t> LiveBakedLru;
    uint32_t EmptyListId{UINT32_MAX};
    uint32_t NextRecordingId{0};
    size_t TotalResidentBytes{0};
    size_t MaxResidentEntries{16384u};
    size_t MaxResidentBytes{128ull << 20};
    size_t NextGcChunk{0};
    std::atomic<uint64_t> TaggedPruneEpoch{1};
    std::atomic<uint64_t> UntaggedPruneEpoch{1};
    std::atomic<uint64_t> UntaggedPublishEpoch{1};
};

DisplayListStoreState& GetStoreState();
bool ReadTagId(uint8_t* Mem, uint32_t ListAddr, uint32_t Size, uint32_t& OutId);
bool FindRecordedListWithTag(uint8_t* Mem, uint32_t ListAddr, uint32_t Size, bool HasTag, uint32_t Id,
                             SharedCommands& OutCmds, SharedBaked& OutBaked);
size_t EstimateRecordingBytes(const RecordingEntry& Entry);
void UpdateEntryBytesLocked(DisplayListStoreState& S, RecordingEntry& Entry);
void ReleaseEntryPayloadsLocked(DisplayListStoreState& S, uint32_t Id, RecordingEntry& Entry, bool DropBaked);
void ClearBufferMappingLocked(DisplayListStoreState& S, uint32_t Id, uint32_t Buffer);
bool IsTagMatchAtOrigin(uint8_t* Mem, uint32_t Buffer, uint32_t Id);
void ReclaimDeadChunksLocked(DisplayListStoreState& S, uint8_t* Mem);
void PruneResidentLocked(DisplayListStoreState& S, uint8_t* Mem, uint32_t ExcludeId = UINT32_MAX,
                         uint32_t PendingBuffer = 0u);
void ClearAllRecordingsLocked(DisplayListStoreState& S);

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail
