#pragma once

#include "Gx2/RenderApi.hpp"
#include "Gx2/Surface.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"

#include <cstring>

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

inline void SyncSlotTexRegs(RenderState& S, uint32_t Slot, const uint8_t* Data, const TextureEntryCache* Meta) {
    const unsigned RegStage = Slot / 32u, RegSlot = Slot % 32u;
    if (RegStage < 2u && RegSlot < 18u) {
        const unsigned Base = (RegStage == 0u ? 0xE000u : 0xE460u) + RegSlot * 7u;
        const uint32_t Prev0 = S.Regs[Base], Prev4 = S.Regs[Base + 4u];
        if (Meta && Meta->HasMeta)
            std::memcpy(&S.Regs[Base], Meta->TexRegs.data(), sizeof(Meta->TexRegs));
        else
            ExtractTextureRegisters(S.Regs.data(), Data, Slot);
        if (((S.Regs[Base] ^ Prev0) & 7u) != 0u || ((S.Regs[Base + 4u] ^ Prev4) & 0x300u) != 0u) ++S.TranslatorTexGen;
    } else {
        ExtractTextureRegisters(S.Regs.data(), Data, Slot);
    }
}

inline TextureEntry& LookupOrCreateTexEntry(uint8_t* Mem, const uint8_t* Data, uint32_t Slot, uint32_t TexAddr,
                                            bool HasDesc, TextureEntryCache*& OutMru) {
    auto& S = State();
    auto& Cached = S.TextureEntries[Slot];
    if (Cached.Entry && Cached.Mem == Mem && std::memcmp(Cached.Layout.data(), Data, Cached.Layout.size()) == 0) {
        Cached.Entry->Tex.OwnerEntry = Cached.Entry;
        OutMru = nullptr;
        return *Cached.Entry;
    }
    auto& Mru = S.TextureEntryMru[(TexAddr >> 4) & (S.TextureEntryMru.size() - 1u)];
    if (!HasDesc && Mru.Entry && Mru.Mem == Mem && Mru.TexAddr == TexAddr &&
        std::memcmp(Mru.Layout.data(), Data, Mru.Layout.size()) == 0) {
        Cached = Mru;
        Cached.Entry->Tex.OwnerEntry = Cached.Entry;
        OutMru = &Mru;
        return *Cached.Entry;
    }
    TextureEntryIndexKey IdxKey{Mem};
    std::memcpy(IdxKey.Layout.data(), Data, IdxKey.Layout.size());
    auto [It, Inserted] = S.TextureEntryIndex.try_emplace(IdxKey, nullptr);
    if (Inserted) {
        ++Counters().TextureEntrySearches;
        It->second = &S.TexMap[BuildTextureImageKey(Mem, Data)];
    }
    Cached = {Mem, IdxKey.Layout, It->second, TexAddr, 0u, {}, false};
    if (!Cached.Entry->Tex.Id) Cached.Entry->Tex.Id = S.NextObjectId++;
    Cached.Entry->Tex.OwnerEntry = Cached.Entry;
    if (!HasDesc) Mru = Cached;
    OutMru = HasDesc ? nullptr : &Mru;
    return *Cached.Entry;
}

inline void PopulateTexMruMeta(RenderState& S, uint32_t Slot, uint32_t Word4, TextureEntryCache* Mru) {
    if (!Mru || Mru->HasMeta || (Slot / 32u) >= 2u || (Slot % 32u) >= 18u) return;
    const unsigned Base = ((Slot / 32u) == 0u ? 0xE000u : 0xE460u) + (Slot % 32u) * 7u;
    Mru->Word4 = Word4;
    std::memcpy(Mru->TexRegs.data(), &S.Regs[Base], sizeof(Mru->TexRegs));
    Mru->HasMeta = true;
    S.TextureEntries[Slot] = *Mru;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
