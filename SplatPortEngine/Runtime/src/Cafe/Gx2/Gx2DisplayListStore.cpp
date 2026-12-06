#include "Cafe/Gx2/Gx2DisplayListDetail.hpp"
#include "Cafe/Gx2/Gx2DisplayListStoreDetail.hpp"
#include "Core/MemoryAccess.hpp"
#include "Utils.hpp"

#include <cstring>
#include <mutex>

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

DisplayListStoreState& GetStoreState() {
    static DisplayListStoreState State;
    return State;
}

static bool ReadTagId(uint8_t* Mem, uint32_t ListAddr, uint32_t Size, uint32_t& OutId) {
    if (Size < 12u || !MemoryAccessible(Mem, ListAddr, 12u)) return false;
    if (Read32(Mem, ListAddr) != DlTagNop || Read32(Mem, ListAddr + 4u) != DlTagMagic) return false;
    OutId = Read32(Mem, ListAddr + 8u);
    return true;
}

bool FindRecordedList(uint8_t* Mem, uint32_t ListAddr, uint32_t Size, SharedCommands& OutCmds, SharedBaked& OutBaked) {
    auto& S = GetStoreState();
    uint32_t Id = 0;
    const bool HasTag = ReadTagId(Mem, ListAddr, Size, Id);
    {
        std::shared_lock Guard(S.Mutex);
        if (!HasTag) {
            const auto It = S.ListByBuffer.find(ListAddr);
            if (It == S.ListByBuffer.end()) return false;
            Id = It->second;
        }
        RecordingEntry* E = S.Recordings.Find(Id);
        if (!E || (E->Flags & RecordingEntry::FlagDead)) {
            if (HasTag) {
                static unsigned DeadLogs = 0;
                if (DeadLogs < 16u) {
                    ++DeadLogs;
                    Utils::TraceLog(Utils::LogLevel::Warning, "vkdbg", "DL dead/reclaimed id=%u addr=0x%08X found=%d",
                                    Id, ListAddr, E != nullptr);
                }
            }
            return false;
        }
        if (E->Commands || E->Baked) {
            if (HasTag && ListAddr && ListAddr == E->Buffer) E->ExecutedAtOrigin.Set();
            E->Touched.Set();
            if (E->Baked) MarkBakedTouched(*E->Baked, HasTag ? ListAddr : 0u);
            OutCmds = E->Commands;
            OutBaked = E->Baked;
            return true;
        }
        if (E->ArchiveOffset == NotArchivedOffset()) return false;
    }

    std::unique_lock WriteGuard(S.Mutex);
    RecordingEntry* E = S.Recordings.Find(Id);
    if (!E || (E->Flags & RecordingEntry::FlagDead)) return false;
    if (!E->Commands && !E->Baked && E->ArchiveOffset != NotArchivedOffset()) {
        SharedBaked RestoredBaked = RestoreArchivedBaked(E->ArchiveOffset);
        SharedCommands RestoredCmds = RestoredBaked ? nullptr : RestoreArchivedCommands(E->ArchiveOffset);
        if (!RestoredBaked && !RestoredCmds) {
            static unsigned MissLogs = 0;
            if (MissLogs < 16u) {
                ++MissLogs;
                Utils::TraceLog(Utils::LogLevel::Warning, "vkdbg",
                                "DL archive MISS id=%u token=0x%llx addr=0x%08X orig=0x%08X", Id,
                                static_cast<unsigned long long>(E->ArchiveOffset), ListAddr, E->Buffer);
            }
            return false;
        }
        const uint32_t OrigBuffer = E->Buffer;
        if (HasTag && ListAddr) {
            if (ListAddr == OrigBuffer) E->ExecutedAtOrigin.Set();
            E->Buffer = ListAddr;
            S.ListByBuffer[ListAddr] = Id;
        }
        if (RestoredBaked) {
            E->Baked = std::move(RestoredBaked);
        } else {
            E->Commands = std::move(RestoredCmds);
            E->Baked = RebakeRecordedCommands(*E->Commands);
        }
        E->Touched.Set();
        if (E->Baked) MarkBakedTouched(*E->Baked, HasTag ? ListAddr : 0u);
        UpdateEntryBytesLocked(S, *E);
        S.ResidentLru.push_back(Id);
        PruneResidentLocked(S, Mem, Id);
        E = S.Recordings.Find(Id);
        if (!E || (!E->Commands && !E->Baked)) return false;
    }
    if (!E->Commands && !E->Baked) return false;
    E->Touched.Set();
    if (E->Baked) MarkBakedTouched(*E->Baked, HasTag ? ListAddr : 0u);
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
    static thread_local uint64_t TaggedCacheEpoch = 0;
    static thread_local std::array<FastSlot, 128> UntaggedCache{};
    static thread_local uint64_t UntaggedCachePruneEpoch = 0;

    auto& Store = GetStoreState();
    uint32_t Id = 0;
    if (ReadTagId(Mem, ListAddr, Size, Id)) {
        const uint64_t Ep = Store.TaggedPruneEpoch.load(std::memory_order_acquire);
        if (TaggedCacheEpoch != Ep) {
            TaggedCache.fill({});
            TaggedCacheEpoch = Ep;
        }
        auto& S = TaggedCache[Id & (TaggedCache.size() - 1u)];
        if (S.Key == Id && S.Epoch == Ep && S.Ptr) {
            MarkBakedTouched(*S.Ptr, ListAddr);
            OutKeepAlive = S.Keep;
            return S.Ptr;
        }
        std::shared_lock Guard(Store.Mutex);
        RecordingEntry* E = Store.Recordings.Find(Id);
        if (E && !(E->Flags & RecordingEntry::FlagDead) && E->Baked) {
            if (ListAddr && ListAddr == E->Buffer) E->ExecutedAtOrigin.Set();
            E->Touched.Set();
            MarkBakedTouched(*E->Baked, ListAddr);
            S = {Id, Ep, E->Baked.get(), E->Baked};
            OutKeepAlive = S.Keep;
            return S.Ptr;
        }
        return nullptr;
    }

    const uint64_t UPruneEp = Store.UntaggedPruneEpoch.load(std::memory_order_acquire);
    if (UntaggedCachePruneEpoch != UPruneEp) {
        UntaggedCache.fill({});
        UntaggedCachePruneEpoch = UPruneEp;
    }
    const uint64_t UEp = Store.UntaggedPublishEpoch.load(std::memory_order_acquire);
    auto& US = UntaggedCache[(ListAddr >> 2) & (UntaggedCache.size() - 1u)];
    if (ListAddr && US.Key == ListAddr && US.Epoch == UEp && US.Ptr) {
        MarkBakedTouched(*US.Ptr, 0u);
        OutKeepAlive = US.Keep;
        return US.Ptr;
    }
    SharedCommands DummyCmds;
    if (!FindRecordedList(Mem, ListAddr, Size, DummyCmds, OutKeepAlive) || !OutKeepAlive) return nullptr;
    if (ListAddr) US = {ListAddr, UEp, OutKeepAlive.get(), OutKeepAlive};
    return OutKeepAlive.get();
}

uint32_t FindRecordedListId(uint8_t* Mem, uint32_t ListAddr, uint32_t Size) {
    uint32_t Id = 0;
    if (ReadTagId(Mem, ListAddr, Size, Id)) return Id;
    auto& S = GetStoreState();
    std::shared_lock Guard(S.Mutex);
    const auto It = S.ListByBuffer.find(ListAddr);
    return It == S.ListByBuffer.end() ? UINT32_MAX : It->second;
}

bool TryReuseEmpty(uint32_t& OutId) {
    auto& S = GetStoreState();
    std::shared_lock Guard(S.Mutex);
    if (S.EmptyListId == UINT32_MAX) return false;
    const RecordingEntry* R = S.Recordings.Find(S.EmptyListId);
    if (!R || (R->Flags & RecordingEntry::FlagDead) || !R->Baked) return false;
    OutId = S.EmptyListId;
    return true;
}

bool TryReuseContent(uint64_t Hash, SharedCommands& OutCmds, uint32_t& OutId) {
    if (!Hash) return false;
    auto& S = GetStoreState();
    std::shared_lock Guard(S.Mutex);
    const auto& Slot = S.ContentSlots[Hash & (S.ContentSlots.size() - 1u)];
    if (!Slot.Used || Slot.Hash != Hash) return false;
    const RecordingEntry* R = S.Recordings.Find(Slot.Id);
    if (!R || (R->Flags & RecordingEntry::FlagDead) || !R->Commands) return false;
    OutCmds = R->Commands;
    OutId = Slot.Id;
    return true;
}

uint32_t PublishRecording(uint8_t* Mem, uint32_t Buffer, bool Tagged, bool Reuse, uint32_t ReuseId, uint64_t Hash,
                          SharedCommands Commands, SharedBaked Baked) {
    auto& S = GetStoreState();
    std::lock_guard Guard(S.Mutex);
    const uint32_t Id = Reuse ? ReuseId : S.NextRecordingId++;
    if (Buffer) {
        if (const auto PrevIt = S.ListByBuffer.find(Buffer); PrevIt != S.ListByBuffer.end() && PrevIt->second != Id) {
            const uint32_t PrevId = PrevIt->second;
            RecordingEntry* Prev = S.Recordings.Find(PrevId);
            if (Prev && !(Prev->Flags & RecordingEntry::FlagDead) && !(Prev->Flags & RecordingEntry::FlagTagged)) {
                Prev->Flags |= RecordingEntry::FlagDead;
                ReleaseEntryPayloadsLocked(S, PrevId, *Prev, true);
                S.UntaggedPruneEpoch.fetch_add(1u, std::memory_order_release);
            }
        }
    }

    if (!Reuse) {
        const bool IsEmpty =
            Tagged && (!Commands || Commands->empty()) && Baked && Baked->Ops.empty() && S.EmptyListId == UINT32_MAX;
        RecordingEntry Entry;
        Entry.Commands = std::move(Commands);
        Entry.Baked = std::move(Baked);
        Entry.Buffer = Buffer;
        Entry.Flags = Tagged ? RecordingEntry::FlagTagged : 0u;
        Entry.Bytes = EstimateRecordingBytes(Entry);
        S.TotalResidentBytes += Entry.Bytes;
        S.Recordings.Insert(Id, std::move(Entry));
        if (Hash) S.ContentSlots[Hash & (S.ContentSlots.size() - 1u)] = {Hash, Id, true};
        if (IsEmpty) {
            S.EmptyListId = Id;
        } else {
            S.ResidentLru.push_back(Id);
            PruneResidentLocked(S, Mem, Id, Tagged ? Buffer : 0u);
        }
    }
    S.ListByBuffer[Buffer] = Id;
    S.UntaggedPublishEpoch.fetch_add(1u, std::memory_order_release);
    return Id;
}

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail
