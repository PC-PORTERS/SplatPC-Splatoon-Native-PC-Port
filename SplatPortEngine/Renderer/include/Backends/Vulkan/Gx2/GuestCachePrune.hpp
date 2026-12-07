#pragma once

#include "Backends/Vulkan/VkBufferSlab.hpp"
#include "Backends/Vulkan/VkMemory.hpp"

#include <unordered_map>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

inline constexpr uint64_t GuestCacheStaleEpochs = 1200u;

template <typename MapT, typename MruT, typename KeyT, typename EntryPtrT, typename SerialFn>
size_t PruneStaleGuestBufferCache(MapT& Map, MruT& Mru, KeyT& LastKey, EntryPtrT& LastEntry, uint64_t Epoch,
                                  SerialFn&& GetSerial) {
    namespace Vk = ::SplatPortEngine::Renderer::Vulkan;
    size_t FreedSlabs = 0u;
    std::erase_if(Map, [&](auto& Item) {
        auto& Entry = Item.second;
        if (Entry.Slab) {
            if (Epoch <= Entry.Epoch + GuestCacheStaleEpochs) return false;
            Vk::FreeBufferSlab(Entry.Slab, GetSerial(Entry));
            ++FreedSlabs;
            return true;
        }
        return !Vk::IsUploadSpanResident(Entry.Span);
    });
    Mru.fill({});
    LastKey = {};
    LastEntry = nullptr;
    return FreedSlabs;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
