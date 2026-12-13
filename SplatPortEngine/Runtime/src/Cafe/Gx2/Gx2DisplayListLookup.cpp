#include "Cafe/Gx2/Gx2DisplayListDetail.hpp"
#include "Cafe/Gx2/Gx2DisplayListStoreDetail.hpp"

#include <array>
#include <mutex>

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

namespace Gx2DisplayListLookupDetail {

struct TaggedSlot {
    uint32_t Key{UINT32_MAX};
    uint64_t Epoch{0};
    const BakedList* Ptr{nullptr};
    SharedBaked Keep;
};

struct TaggedSet {
    TaggedSlot Ways[2]{};
};

struct UntaggedSlot {
    uint32_t Key{0};
    uint8_t* Mem{nullptr};
    uint64_t PruneEpoch{0};
    uint64_t PublishEpoch{0};
    const BakedList* Ptr{nullptr};
    SharedBaked Keep;
    bool NegativeMiss{false};
};

struct UntaggedSet {
    UntaggedSlot Ways[2]{};
};

} // namespace Gx2DisplayListLookupDetail

using namespace Gx2DisplayListLookupDetail;

DisplayListCallTarget ResolveDisplayListCall(uint8_t* Mem, uint32_t ListAddr, uint32_t Size, SharedCommands& OutCmds,
                                             SharedBaked& OutBaked) {
    static thread_local std::array<TaggedSet, 512> TaggedCache{};
    static thread_local std::array<UntaggedSet, 128> UntaggedCache{};

    auto& Store = GetStoreState();
    uint32_t Id = 0;
    if (ReadTagId(Mem, ListAddr, Size, Id)) {
        const uint64_t Ep = Store.TaggedPruneEpoch.load(std::memory_order_acquire);
        auto& Set = TaggedCache[Id & (TaggedCache.size() - 1u)];
        for (int W = 0; W < 2; ++W) {
            auto& Slot = Set.Ways[W];
            if (Slot.Key == Id && Slot.Epoch == Ep && Slot.Ptr) {
                MarkBakedTouched(*Slot.Ptr, ListAddr);
                OutBaked = Slot.Keep;
                return DisplayListCallTarget::Baked;
            }
        }

        auto StoreTagged = [&](const SharedBaked& Baked) {
            const int Dest = (Set.Ways[0].Epoch != Ep) ? 0 : (Set.Ways[1].Epoch != Ep) ? 1 : -1;
            if (Dest >= 0) {
                Set.Ways[Dest] = {Id, Ep, Baked.get(), Baked};
            } else {
                Set.Ways[1] = std::move(Set.Ways[0]);
                Set.Ways[0] = {Id, Ep, Baked.get(), Baked};
            }
        };

        {
            std::shared_lock Guard(Store.Mutex);
            RecordingEntry* E = Store.Recordings.Find(Id);
            if (E && !(E->Flags & RecordingEntry::FlagDead) && E->Baked) {
                if (ListAddr && ListAddr == E->Buffer) E->ExecutedAtOrigin.Set();
                E->Touched.Set();
                MarkBakedTouched(*E->Baked, ListAddr);
                OutBaked = E->Baked;
                StoreTagged(OutBaked);
                return DisplayListCallTarget::Baked;
            }
        }

        if (FindRecordedListWithTag(Mem, ListAddr, Size, true, Id, OutCmds, OutBaked)) {
            if (OutBaked) {
                StoreTagged(OutBaked);
                return DisplayListCallTarget::Baked;
            }
            if (OutCmds) return DisplayListCallTarget::Commands;
        }
        return DisplayListCallTarget::NotFound;
    }

    const uint64_t UPruneEp = Store.UntaggedPruneEpoch.load(std::memory_order_acquire);
    const uint64_t UEp = Store.UntaggedPublishEpoch.load(std::memory_order_acquire);
    auto& USet = UntaggedCache[(ListAddr >> 2) & (UntaggedCache.size() - 1u)];
    if (ListAddr) {
        for (int W = 0; W < 2; ++W) {
            auto& Slot = USet.Ways[W];
            if (Slot.Key == ListAddr && Slot.Mem == Mem && Slot.PruneEpoch == UPruneEp && Slot.PublishEpoch == UEp) {
                if (Slot.NegativeMiss) return DisplayListCallTarget::NotFound;
                if (Slot.Ptr) {
                    MarkBakedTouched(*Slot.Ptr, 0u);
                    OutBaked = Slot.Keep;
                    return DisplayListCallTarget::Baked;
                }
            }
        }
    }

    auto StoreUntagged = [&](const SharedBaked& Baked, bool NegativeMiss) {
        if (!ListAddr) return;
        auto IsStale = [&](const UntaggedSlot& S) { return S.PruneEpoch != UPruneEp || S.PublishEpoch != UEp; };
        const int Dest = IsStale(USet.Ways[0]) ? 0 : IsStale(USet.Ways[1]) ? 1 : -1;
        if (Dest >= 0) {
            USet.Ways[Dest] = {ListAddr, Mem, UPruneEp, UEp, Baked.get(), Baked, NegativeMiss};
        } else {
            USet.Ways[1] = std::move(USet.Ways[0]);
            USet.Ways[0] = {ListAddr, Mem, UPruneEp, UEp, Baked.get(), Baked, NegativeMiss};
        }
    };

    if (FindRecordedListWithTag(Mem, ListAddr, Size, false, 0u, OutCmds, OutBaked)) {
        if (OutBaked) {
            StoreUntagged(OutBaked, false);
            return DisplayListCallTarget::Baked;
        }
        if (OutCmds) return DisplayListCallTarget::Commands;
    }
    StoreUntagged({}, true);
    return DisplayListCallTarget::NotFound;
}

const BakedList* FindBakedListFast(uint8_t* Mem, uint32_t ListAddr, uint32_t Size, SharedBaked& OutKeepAlive) {
    SharedCommands DummyCmds;
    if (ResolveDisplayListCall(Mem, ListAddr, Size, DummyCmds, OutKeepAlive) == DisplayListCallTarget::Baked) {
        return OutKeepAlive.get();
    }
    OutKeepAlive.reset();
    return nullptr;
}

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail
