#include "Cafe/Gx2/Gx2DisplayListDetail.hpp"
#include "Core/MemoryAccess.hpp"
#include "Utils.hpp"

#include <array>
#include <atomic>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>
#include <vector>

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

struct RecordingEntry {
    SharedCommands Commands;
    SharedBaked Baked;
    uint64_t ArchiveOffset{NotArchivedOffset()};
    uint32_t Buffer{0};
    uint8_t Flags{0};
    static constexpr uint8_t FlagTagged = 1u;
    static constexpr uint8_t FlagDead = 2u;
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

static std::shared_mutex DlMutex;
static RecordingChunkTable Recordings;
static std::unordered_map<uint32_t, uint32_t> ListByBuffer;
static std::array<ContentSlot, 16384> ContentSlots{};
static std::unordered_map<uint32_t, std::array<SnapshotEntry, 8>> SnapshotsByBuffer;
static std::deque<uint32_t> TaggedLru;
static uint32_t NextRecordingId = 0;
static std::atomic<uint64_t> TaggedPruneEpoch{1};
static std::atomic<uint64_t> UntaggedPublishEpoch{1};

static bool ReadTagId(uint8_t* Mem, uint32_t ListAddr, uint32_t Size, uint32_t& OutId) {
    if (Size < 12u || !MemoryAccessible(Mem, ListAddr, 12u)) return false;
    if (Read32(Mem, ListAddr) != DlTagNop || Read32(Mem, ListAddr + 4u) != DlTagMagic) return false;
    OutId = Read32(Mem, ListAddr + 8u);
    return true;
}

bool FindRecordedList(uint8_t* Mem, uint32_t ListAddr, uint32_t Size, SharedCommands& OutCmds, SharedBaked& OutBaked) {
    uint32_t Id = 0;
    const bool HasTag = ReadTagId(Mem, ListAddr, Size, Id);
    {
        std::shared_lock Guard(DlMutex);
        if (!HasTag) {
            const auto It = ListByBuffer.find(ListAddr);
            if (It == ListByBuffer.end()) return false;
            Id = It->second;
        }
        RecordingEntry* E = Recordings.Find(Id);
        if (!E || (E->Flags & RecordingEntry::FlagDead)) return false;
        if (E->Commands || E->Baked) {
            OutCmds = E->Commands;
            OutBaked = E->Baked;
            return true;
        }
        if (E->ArchiveOffset == NotArchivedOffset()) return false;
    }
    std::unique_lock WriteGuard(DlMutex);
    RecordingEntry* E = Recordings.Find(Id);
    if (!E || (E->Flags & RecordingEntry::FlagDead)) return false;
    if (!E->Commands && !E->Baked && E->ArchiveOffset != NotArchivedOffset()) {
        SharedCommands Restored = RestoreArchivedCommands(E->ArchiveOffset);
        if (!Restored) return false;
        E->Commands = std::move(Restored);
        if (E->Flags & RecordingEntry::FlagTagged) TaggedLru.push_back(Id);
        static unsigned RestoreLogs = 0;
        if (RestoreLogs < 16u) {
            ++RestoreLogs;
            Utils::TraceLog(Utils::LogLevel::Info, "vkdbg", "DL restored copied/cold id=%u cmds=%zu", Id,
                            E->Commands->size());
        }
    }
    if (!E->Commands && !E->Baked) return false;
    OutCmds = E->Commands;
    OutBaked = E->Baked;
    return true;
}

const BakedList* FindBakedListFast(uint8_t* Mem, uint32_t ListAddr, uint32_t Size, SharedBaked& OutKeepAlive) {
    struct FastSlot {
        uint32_t Key{UINT32_MAX};
        uint64_t Epoch{0};
        const BakedList* Ptr{nullptr};
        SharedBaked Keep;
    };
    static thread_local std::array<FastSlot, 1024> TaggedCache{};
    static thread_local std::array<FastSlot, 128> UntaggedCache{};
    uint32_t Id = 0;
    if (ReadTagId(Mem, ListAddr, Size, Id)) {
        const uint64_t Ep = TaggedPruneEpoch.load(std::memory_order_acquire);
        auto& S = TaggedCache[Id & (TaggedCache.size() - 1u)];
        if (S.Key == Id && S.Epoch == Ep && S.Ptr) return S.Ptr;
        std::shared_lock Guard(DlMutex);
        RecordingEntry* E = Recordings.Find(Id);
        if (E && !(E->Flags & RecordingEntry::FlagDead) && E->Baked) {
            S = {Id, Ep, E->Baked.get(), E->Baked};
            return S.Ptr;
        }
        return nullptr;
    }
    const uint64_t UEp = UntaggedPublishEpoch.load(std::memory_order_acquire);
    auto& US = UntaggedCache[(ListAddr >> 2) & (UntaggedCache.size() - 1u)];
    if (ListAddr && US.Key == ListAddr && US.Epoch == UEp && US.Ptr) return US.Ptr;
    SharedCommands DummyCmds;
    if (!FindRecordedList(Mem, ListAddr, Size, DummyCmds, OutKeepAlive) || !OutKeepAlive) return nullptr;
    if (ListAddr) US = {ListAddr, UEp, OutKeepAlive.get(), OutKeepAlive};
    return OutKeepAlive.get();
}

uint32_t FindRecordedListId(uint8_t* Mem, uint32_t ListAddr, uint32_t Size) {
    uint32_t Id = 0;
    if (ReadTagId(Mem, ListAddr, Size, Id)) return Id;
    std::shared_lock Guard(DlMutex);
    const auto It = ListByBuffer.find(ListAddr);
    return It == ListByBuffer.end() ? UINT32_MAX : It->second;
}

bool TryReuseContent(uint64_t Hash, SharedCommands& OutCmds, uint32_t& OutId) {
    std::shared_lock Guard(DlMutex);
    const auto& Slot = ContentSlots[Hash & (ContentSlots.size() - 1u)];
    if (!Slot.Used || Slot.Hash != Hash) return false;
    const RecordingEntry* R = Recordings.Find(Slot.Id);
    if (!R || (R->Flags & RecordingEntry::FlagDead) || !R->Commands) return false;
    OutCmds = R->Commands;
    OutId = Slot.Id;
    return true;
}

bool TryReuseSnapshot(uint8_t* Mem, uint32_t Buffer, uint32_t Capacity, DescriptorFn Fn,
                      std::span<const uint8_t> Snapshot, uint64_t Hash, uint32_t& OutSize) {
    std::lock_guard Guard(DlMutex);
    const auto It = SnapshotsByBuffer.find(Buffer);
    if (It == SnapshotsByBuffer.end()) return false;
    for (const auto& Slot : It->second) {
        if (Slot.Fn != Fn || Slot.Hash != Hash) continue;
        const RecordingEntry* R = Recordings.Find(Slot.Id);
        if (!R || (R->Flags & RecordingEntry::FlagDead) || !R->Commands || R->Commands->size() != 1u) continue;
        const auto& C = (*R->Commands)[0];
        if (C.DescFn != Fn || C.Fn || C.Descriptor.size() != Snapshot.size() ||
            std::memcmp(C.Descriptor.data(), Snapshot.data(), Snapshot.size()) != 0) {
            continue;
        }
        ListByBuffer[Buffer] = Slot.Id;
        UntaggedPublishEpoch.fetch_add(1u, std::memory_order_release);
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
    std::lock_guard Guard(DlMutex);
    auto& Ring = SnapshotsByBuffer[Buffer];
    for (size_t I = Ring.size() - 1u; I > 0u; --I) Ring[I] = Ring[I - 1u];
    Ring[0] = {Fn, Hash, Id, 32u};
}

static void PruneDeadTaggedLocked(uint8_t* Mem) {
    constexpr size_t MaxResident = 131072u;
    size_t Checked = 0;
    while (TaggedLru.size() > MaxResident && Checked < 256u) {
        const uint32_t OldId = TaggedLru.front();
        TaggedLru.pop_front();
        ++Checked;
        RecordingEntry* R = Recordings.Find(OldId);
        if (!R || (R->Flags & RecordingEntry::FlagDead)) continue;
        if (Mem && R->Buffer && MemoryAccessible(Mem, R->Buffer, 12u) && Read32(Mem, R->Buffer) == DlTagNop &&
            Read32(Mem, R->Buffer + 4u) == DlTagMagic && Read32(Mem, R->Buffer + 8u) == OldId) {
            TaggedLru.push_back(OldId);
            continue;
        }
        // Copied display lists reuse staging buffers; archive commands rather than marking dead.
        if (R->ArchiveOffset == NotArchivedOffset() && R->Commands) R->ArchiveOffset = ArchiveCommands(*R->Commands);
        if (R->ArchiveOffset != NotArchivedOffset()) {
            TaggedPruneEpoch.fetch_add(1u, std::memory_order_release);
            R->Commands.reset();
            R->Baked.reset();
        }
    }
}

uint32_t PublishRecording(uint8_t* Mem, uint32_t Buffer, bool Tagged, bool Reuse, uint32_t ReuseId, uint64_t Hash,
                          SharedCommands Commands, SharedBaked Baked) {
    std::lock_guard Guard(DlMutex);
    uint32_t Id = Reuse ? ReuseId : NextRecordingId++;
    if (!Reuse) {
        RecordingEntry Entry;
        Entry.Commands = std::move(Commands);
        Entry.Baked = std::move(Baked);
        Entry.Buffer = Buffer;
        Entry.Flags = Tagged ? RecordingEntry::FlagTagged : 0u;
        Recordings.Insert(Id, std::move(Entry));
        ContentSlots[Hash & (ContentSlots.size() - 1u)] = {Hash, Id, true};
        if (Tagged) TaggedLru.push_back(Id);
        PruneDeadTaggedLocked(Mem);
    }
    ListByBuffer[Buffer] = Id;
    UntaggedPublishEpoch.fetch_add(1u, std::memory_order_release);
    return Id;
}

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail
