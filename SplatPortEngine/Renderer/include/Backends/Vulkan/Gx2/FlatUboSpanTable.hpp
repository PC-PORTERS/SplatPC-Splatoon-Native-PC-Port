#pragma once

#include "Backends/Vulkan/Gx2/GuestCachePrune.hpp"
#include "Backends/Vulkan/VkBufferSlab.hpp"
#include "Backends/Vulkan/VkMemory.hpp"
#include "Utils.hpp"
#include "Utils/Binary.hpp"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

struct UniformSpanKey {
    const uint8_t* Mem{nullptr};
    uint32_t Addr{0};
    uint32_t Size{0};
    VkDeviceSize Bytes{0};
    bool operator==(const UniformSpanKey& Other) const = default;
};

struct CachedUboSpan {
    ::SplatPortEngine::Renderer::Vulkan::UploadSpan Span{};
    ::SplatPortEngine::Renderer::Vulkan::SlabAlloc Slab{};
    uint64_t Written{0};
    uint64_t Hash{0};
    uint64_t ReservedSerial{0};
    uint64_t VerifiedBatch{0};
    uint64_t Epoch{0};
    uint64_t InvalidateStamp{0};
    uint64_t WriteGen{0};
    uint16_t StableHits{0};
    uint8_t Reuploads{0};
    uint8_t StableEpochs{0};
    bool Valid{false};
};

// Flat open-addressed hash table with 7-bit tag metadata to avoid std::unordered_map node chasing and double lookups.
class FlatUboSpanTable {
public:
    static inline uint64_t HashKey(const UniformSpanKey& K) noexcept {
        return Utils::Avalanche64((uint64_t(K.Addr) << 32) ^ K.Size ^ (uint64_t(K.Bytes) << 17) ^ uintptr_t(K.Mem));
    }

    size_t Size() const noexcept { return Count; }

    CachedUboSpan* Find(const UniformSpanKey& Key, uint64_t Hash) noexcept {
        if (Cap == 0u) return nullptr;
        const uint32_t Mask = Cap - 1u;
        const uint8_t Tag = uint8_t(0x80u | (Hash & 0x7Fu));
        uint32_t Idx = uint32_t(Hash) & Mask;
        while (true) {
            const uint8_t M = Meta[Idx];
            if (M == Tag && Slots[Idx].Hash == Hash && Slots[Idx].Key == Key) return &Slots[Idx].Entry;
            if (M == 0u) return nullptr;
            Idx = (Idx + 1u) & Mask;
        }
    }

    CachedUboSpan* FindOrInsert(const UniformSpanKey& Key, uint64_t Hash, bool& OutRehashed) noexcept {
        OutRehashed = false;
        if (Cap == 0u) {
            Rehash(2048u);
            OutRehashed = true;
        } else if ((Used + 1u) * 10u >= Cap * 7u) {
            const uint32_t NextCap = (Count * 2u >= Cap) ? (Cap * 2u) : Cap;
            Rehash(NextCap);
            OutRehashed = true;
        }
        const uint32_t Mask = Cap - 1u;
        const uint8_t Tag = uint8_t(0x80u | (Hash & 0x7Fu));
        uint32_t Idx = uint32_t(Hash) & Mask;
        uint32_t FirstTomb = UINT32_MAX;
        while (true) {
            const uint8_t M = Meta[Idx];
            if (M == Tag && Slots[Idx].Hash == Hash && Slots[Idx].Key == Key) return &Slots[Idx].Entry;
            if (M == 0u) {
                const uint32_t Dest = (FirstTomb != UINT32_MAX) ? FirstTomb : Idx;
                if (FirstTomb == UINT32_MAX) ++Used;
                ++Count;
                Meta[Dest] = Tag;
                Slots[Dest].Hash = Hash;
                Slots[Dest].Key = Key;
                Slots[Dest].Entry = {};
                return &Slots[Dest].Entry;
            }
            if (M == 1u && FirstTomb == UINT32_MAX) FirstTomb = Idx;
            Idx = (Idx + 1u) & Mask;
        }
    }

    size_t Prune(uint64_t Epoch) {
        namespace Vk = ::SplatPortEngine::Renderer::Vulkan;
        size_t FreedSlabs = 0u;
        for (uint32_t I = 0u; I < Cap; ++I) {
            if ((Meta[I] & 0x80u) == 0u) continue;
            auto& Entry = Slots[I].Entry;
            bool Remove = false;
            if (Entry.Slab) {
                if (Epoch > Entry.Epoch + GuestCacheStaleEpochs) {
                    Vk::FreeBufferSlab(Entry.Slab, Entry.ReservedSerial);
                    ++FreedSlabs;
                    Remove = true;
                }
            } else if (!Vk::IsUploadSpanResident(Entry.Span)) {
                Remove = true;
            }
            if (Remove) {
                Meta[I] = 1u;
                Slots[I] = {};
                --Count;
            }
        }
        if (Cap > 0u && ((Used - Count) > (Cap / 4u) || (Cap > 4096u && Count * 4u < Cap))) {
            uint32_t Target = 2048u;
            while (Target < Count * 2u) Target *= 2u;
            Rehash(Target);
        }
        return FreedSlabs;
    }

    void Clear() {
        namespace Vk = ::SplatPortEngine::Renderer::Vulkan;
        for (uint32_t I = 0u; I < Cap; ++I) {
            if ((Meta[I] & 0x80u) != 0u) {
                Vk::FreeBufferSlab(Slots[I].Entry.Slab, Slots[I].Entry.ReservedSerial);
            }
        }
        Meta.clear();
        Slots.clear();
        Cap = 0u;
        Count = 0u;
        Used = 0u;
    }

private:
    struct Slot {
        uint64_t Hash{0};
        UniformSpanKey Key{};
        CachedUboSpan Entry{};
    };

    void Rehash(uint32_t NewCap) {
        std::vector<uint8_t> NewMeta(NewCap, 0u);
        std::vector<Slot> NewSlots(NewCap);
        const uint32_t Mask = NewCap - 1u;
        for (uint32_t I = 0u; I < Cap; ++I) {
            if ((Meta[I] & 0x80u) == 0u) continue;
            uint32_t Dest = uint32_t(Slots[I].Hash) & Mask;
            while (NewMeta[Dest] != 0u) Dest = (Dest + 1u) & Mask;
            NewMeta[Dest] = Meta[I];
            NewSlots[Dest] = std::move(Slots[I]);
        }
        Meta = std::move(NewMeta);
        Slots = std::move(NewSlots);
        Cap = NewCap;
        Used = Count;
    }

    std::vector<uint8_t> Meta;
    std::vector<Slot> Slots;
    uint32_t Cap{0};
    uint32_t Count{0};
    uint32_t Used{0};
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
