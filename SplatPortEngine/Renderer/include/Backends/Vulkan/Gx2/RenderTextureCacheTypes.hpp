#pragma once

#include "Backends/Vulkan/Gx2/RenderTargetTypes.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

struct TextureEntryCache {
    const uint8_t* Mem{nullptr};
    std::array<uint8_t, 0x88> Layout{};
    TextureEntry* Entry{nullptr};
    uint32_t TexAddr{0};
    uint32_t Word4{0};
    std::array<uint32_t, 7> TexRegs{};
    bool HasMeta{false};
};

struct TextureEntryIndexKey {
    const uint8_t* Mem{nullptr};
    std::array<uint8_t, 0x88> Layout{};

    bool operator==(const TextureEntryIndexKey&) const = default;
};

struct TextureEntryIndexHash {
    static uint64_t Round(uint64_t Acc, uint64_t Value) {
        Acc += Value * 0xC2B2AE3D27D4EB4Full;
        Acc = (Acc << 31) | (Acc >> 33);
        return Acc * 0x9E3779B185EBCA87ull;
    }

    size_t operator()(const TextureEntryIndexKey& Key) const noexcept {
        uint64_t A = reinterpret_cast<uintptr_t>(Key.Mem);
        uint64_t B = 0x61C8864E7A143579ull;
        for (size_t I = 0; I + 16 <= Key.Layout.size(); I += 16) {
            uint64_t X = 0;
            uint64_t Y = 0;
            std::memcpy(&X, Key.Layout.data() + I, 8);
            std::memcpy(&Y, Key.Layout.data() + I + 8, 8);
            A = Round(A, X);
            B = Round(B, Y);
        }
        uint32_t Tail = 0;
        std::memcpy(&Tail, Key.Layout.data() + Key.Layout.size() - 4, 4);
        uint64_t H = Round(A ^ ((B << 27) | (B >> 37)), Tail);
        H ^= H >> 33;
        H *= 0xFF51AFD7ED558CCDull;
        H ^= H >> 33;
        H *= 0xC4CEB9FE1A85EC53ull;
        H ^= H >> 33;
        return static_cast<size_t>(H);
    }
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2
