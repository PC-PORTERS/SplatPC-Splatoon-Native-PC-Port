#pragma once

#include "Backends/Vulkan/VkImages.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace SplatPortEngine::Renderer::Gx2 {

inline VkExtent2D ScreenTargetExtent(uint32_t Width, uint32_t Height, VkExtent2D Display) {
    for (unsigned Level = 0u; Level < 8u; ++Level) {
        if (Width == (1280u >> Level) && Height == (720u >> Level)) {
            return {std::max(1u, Display.width >> Level), std::max(1u, Display.height >> Level)};
        }
    }
    if (Display.width >= 1280u && Display.height >= 720u) {
        static constexpr uint32_t DrcWidths[] = {848u, 854u, 856u, 864u};
        for (unsigned Level = 0u; Level < 4u; ++Level) {
            if (Height != (480u >> Level)) continue;
            const uint32_t Round = (1u << Level) - 1u;
            for (uint32_t Base : DrcWidths) {
                if (Width == (Base >> Level) || Width == ((Base + Round) >> Level)) {
                    return {std::max(1u, Display.width >> Level), std::max(1u, Display.height >> Level)};
                }
            }
        }
    }
    return {Width, Height};
}

inline std::array<float, 2> ImageCoordinateScale(const Vulkan::Image& Image, uint32_t Width, uint32_t Height) {
    return {Width != 0u ? float(Image.Desc.Width) / float(Width) : 1.0f,
            Height != 0u ? float(Image.Desc.Height) / float(Height) : 1.0f};
}

inline std::vector<uint8_t> ResizeTexels(const uint8_t* Source, uint32_t Width, uint32_t Height, uint32_t OutWidth,
                                         uint32_t OutHeight, uint32_t Bytes) {
    std::vector<uint8_t> Out(size_t(OutWidth) * OutHeight * Bytes);
    for (uint32_t Y = 0u; Y < OutHeight; ++Y) {
        const uint32_t Sy = static_cast<uint32_t>((uint64_t(Y) * 2u + 1u) * Height / (uint64_t(OutHeight) * 2u));
        for (uint32_t X = 0u; X < OutWidth; ++X) {
            const uint32_t Sx = static_cast<uint32_t>((uint64_t(X) * 2u + 1u) * Width / (uint64_t(OutWidth) * 2u));
            std::memcpy(Out.data() + (size_t(Y) * OutWidth + X) * Bytes, Source + (size_t(Sy) * Width + Sx) * Bytes,
                        Bytes);
        }
    }
    return Out;
}

inline VkViewport ResolutionViewport(const int32_t* Viewport, bool UpperLeft, const double* Depth,
                                     const std::array<float, 2>& Scale) {
    const float X = float(Viewport[0]) * Scale[0];
    const float Y = float(Viewport[1]) * Scale[1];
    const float W = float(Viewport[2]) * Scale[0];
    const float H = float(Viewport[3]) * Scale[1];
    return {X, UpperLeft ? (Y + H) : Y, W, UpperLeft ? -H : H, float(Depth[0]), float(Depth[1])};
}

inline VkRect2D ResolutionScissor(const int32_t* Rect, VkExtent2D Extent, const std::array<float, 2>& Scale) {
    auto Edge = [](int64_t Value, float Factor, uint32_t Limit, bool End) {
        const double Pos = double(Value) * Factor;
        return static_cast<int32_t>(std::clamp(End ? std::ceil(Pos) : std::floor(Pos), 0.0, double(Limit)));
    };
    if (Rect[2] <= 0 || Rect[3] <= 0) return {};
    const int32_t X0 = Edge(Rect[0], Scale[0], Extent.width, false);
    const int32_t Y0 = Edge(Rect[1], Scale[1], Extent.height, false);
    const int32_t X1 = Edge(int64_t(Rect[0]) + Rect[2], Scale[0], Extent.width, true);
    const int32_t Y1 = Edge(int64_t(Rect[1]) + Rect[3], Scale[1], Extent.height, true);
    return {{X0, Y0}, {static_cast<uint32_t>(std::max(0, X1 - X0)), static_cast<uint32_t>(std::max(0, Y1 - Y0))}};
}

} // namespace SplatPortEngine::Renderer::Gx2
