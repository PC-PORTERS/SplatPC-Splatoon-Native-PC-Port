#pragma once

#include "Gx2/RenderApi.hpp"
#include "Gx2/Surface.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkImages.hpp"

#include <cstring>
#include <optional>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

inline uint32_t ComputeTexWord4(const uint8_t* Data) {
    uint32_t W4 = ReadDescriptorWord(Data, 0x90u);
    if (W4 == 0u) {
        const uint32_t Comp = ReadDescriptorWord(Data, TextureOffset::CompMap);
        const uint32_t Encoded = Comp ? Comp : 0x00010203u;
        W4 = 0x8000u;
        for (unsigned C = 0u; C < 4u; ++C) W4 |= ((Encoded >> (24u - C * 8u)) & 7u) << (16u + C * 3u);
    }
    return W4;
}

inline void SyncSlotTexRegs(RenderState& S, uint32_t Slot, const uint8_t* Data, TextureEntry& Entry,
                            bool& OutMetaValid) {
    OutMetaValid =
        Entry.HasMeta && std::memcmp(Entry.CachedRegsSlice.data(), Data + 0x88, Entry.CachedRegsSlice.size()) == 0;
    const unsigned RegStage = Slot / 32u, RegSlot = Slot % 32u;
    if (RegStage < 2u && RegSlot < 18u) {
        const unsigned Base = (RegStage == 0u ? 0xE000u : 0xE460u) + RegSlot * 7u;
        const uint32_t Prev0 = S.Regs[Base], Prev4 = S.Regs[Base + 4u];
        if (OutMetaValid)
            std::memcpy(&S.Regs[Base], Entry.CachedTexRegs.data(), sizeof(Entry.CachedTexRegs));
        else
            ExtractTextureRegisters(S.Regs.data(), Data, Slot);
        if (((S.Regs[Base] ^ Prev0) & 7u) != 0u || ((S.Regs[Base + 4u] ^ Prev4) & 0x300u) != 0u) ++S.TranslatorTexGen;
    } else {
        ExtractTextureRegisters(S.Regs.data(), Data, Slot);
    }
}

inline TextureEntry& LookupOrCreateTexEntry(uint8_t* Mem, const uint8_t* Data, uint32_t Slot, uint32_t TexAddr,
                                            bool HasDesc) {
    (void)HasDesc;
    auto& S = State();
    auto& Mru = S.TextureEntryMru[(TexAddr >> 4) & (S.TextureEntryMru.size() - 1u)];
    if (Mru.Entry && Mru.Mem == Mem && Mru.TexAddr == TexAddr &&
        std::memcmp(Mru.Layout.data(), Data, Mru.Layout.size()) == 0) {
        Mru.Entry->Tex.OwnerEntry = Mru.Entry;
        S.TextureEntries[Slot] = Mru.Entry;
        return *Mru.Entry;
    }
    TextureEntryIndexKey IdxKey{Mem};
    std::memcpy(IdxKey.Layout.data(), Data, IdxKey.Layout.size());
    auto [It, Inserted] = S.TextureEntryIndex.try_emplace(IdxKey, nullptr);
    if (Inserted) {
        ++Counters().TextureEntrySearches;
        It->second = &S.TexMap[BuildTextureImageKey(Mem, Data)];
    }
    TextureEntry* Entry = It->second;
    if (!Entry->Tex.Id) Entry->Tex.Id = S.NextObjectId++;
    Entry->Tex.OwnerEntry = Entry;
    Mru = {Mem, IdxKey.Layout, Entry, TexAddr};
    S.TextureEntries[Slot] = Entry;
    return *Entry;
}

inline void PopulateTexEntryMeta(RenderState& S, uint32_t Slot, const uint8_t* Data, uint32_t Word4,
                                 TextureEntry& Entry, bool MetaValid) {
    if (MetaValid || (Slot / 32u) >= 2u || (Slot % 32u) >= 18u) return;
    const unsigned Base = ((Slot / 32u) == 0u ? 0xE000u : 0xE460u) + (Slot % 32u) * 7u;
    Entry.CachedWord4 = Word4;
    std::memcpy(Entry.CachedRegsSlice.data(), Data + 0x88, Entry.CachedRegsSlice.size());
    std::memcpy(Entry.CachedTexRegs.data(), &S.Regs[Base], sizeof(Entry.CachedTexRegs));
    Entry.HasMeta = true;
}

inline bool AliasWatchesChanged(const TextureEntry& Entry) {
    for (const auto& Watch : Entry.AliasWatches) {
        if (Watch.Img->ContentGeneration != Watch.Gen || (Watch.PendingA && *Watch.PendingA) ||
            (Watch.PendingB && *Watch.PendingB)) {
            return true;
        }
    }
    return false;
}

inline bool TryBindCachedTexEntry(RenderState& S, uint32_t Slot, const uint8_t* Data, TextureEntry& Entry,
                                  std::optional<uint32_t> CachedWord4) {
    if (IsTextureVerifyDirty(S, Entry, Data)) return false;
    const uint64_t EffDepthRev = S.EffectiveDepthRevision();
    const uint64_t EffColorRev = S.EffectiveColorRevision();
    if (Entry.DepthRevision != EffDepthRev || Entry.ColorRevision != EffColorRev) return false;
    if (OverlapsPendingStreamout(Entry.ImageAddr, Entry.ImageSize)) return false;

    const bool PlainHit =
        Entry.Img.Handle && Entry.Tex.CompleteStorage && Entry.HashValid && Entry.NoDepthAlias && Entry.NoColorAlias;
    const uint32_t ImgPtr = ReadDescriptorWord(Data, SurfaceOffset::Image);
    const bool DirectAliasHit = !PlainHit && Entry.AliasWatchesValid && Entry.AliasImageAddr == ImgPtr &&
                                Entry.DirectAlias != DirectAliasKind::None && Entry.DirectAliasTex != nullptr &&
                                !AliasWatchesChanged(Entry);
    const bool CopyAliasHit = !PlainHit && !DirectAliasHit && Entry.AliasWatchesValid &&
                              Entry.AliasImageAddr == ImgPtr && Entry.DirectAlias == DirectAliasKind::None &&
                              Entry.Img.Handle && Entry.Tex.CompleteStorage && !AliasWatchesChanged(Entry);
    if (!PlainHit && !DirectAliasHit && !CopyAliasHit) return false;

    uint32_t Word4 = 0u;
    if (CachedWord4) {
        Word4 = *CachedWord4;
    } else {
        bool MetaValid = false;
        SyncSlotTexRegs(S, Slot, Data, Entry, MetaValid);
        Word4 = MetaValid ? Entry.CachedWord4 : ComputeTexWord4(Data);
        PopulateTexEntryMeta(S, Slot, Data, Word4, Entry, MetaValid);
    }
    if (DirectAliasHit && Entry.DirectAliasSwizzle != Word4) return false;

    TexObject* BoundTex = DirectAliasHit ? Entry.DirectAliasTex : &Entry.Tex;
    BoundTex->Swizzle = Word4;
    BindUnit(Slot, BoundTex);
    const uint32_t MemoAddr = PlainHit ? Entry.ImageAddr : Entry.AliasImageAddr;
    S.BoundAliasMemoEntries[Slot] = {MemoAddr, EffColorRev, EffDepthRev,
                                     ::SplatPortEngine::Renderer::Vulkan::GetImageWriteGeneration(), PlainHit};
    return true;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
