#pragma once

// Shared helpers for the Vulkan Backend implementation files.
#include "HostBridge.hpp"
#include "MemoryLayout.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace SplatPortEngine::Renderer::Backends::Detail {

inline void* DebugUiWindow{nullptr};

inline bool GuestMemAccessible(const uint8_t* Mem, uint32_t Addr, uint64_t Size) {
    if (!Mem) return false;
    const auto& Host = GetHostCallbacks();
    if (Host.MemoryAccessible) return Host.MemoryAccessible(Mem, Addr, Size, Host.User);
    return uint64_t(Addr) + Size <= Common::MemoryLayout::ArenaEnd;
}

inline void GuestMemWrite(uint8_t* Mem, uint32_t Addr, const void* Bytes, uint32_t Size) {
    if (!Mem || !Size) return;
    const auto& Host = GetHostCallbacks();
    if (Host.WriteGuestMemory) {
        Host.WriteGuestMemory(Mem, Addr, Bytes, Size, Host.User);
        return;
    }
    if (uint64_t(Addr) + Size <= Common::MemoryLayout::ArenaEnd) std::memcpy(Mem + Addr, Bytes, Size);
}

} // namespace SplatPortEngine::Renderer::Backends::Detail
