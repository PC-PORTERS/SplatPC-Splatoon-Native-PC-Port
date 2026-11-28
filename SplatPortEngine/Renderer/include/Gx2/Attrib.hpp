#pragma once

#include <cstdint>

namespace SplatPortEngine::Renderer::Gx2 {

namespace AttribFormat {
inline constexpr uint32_t Unorm8 = 0x00000000u;
inline constexpr uint32_t Unorm8x2 = 0x00000004u;
inline constexpr uint32_t Unorm8x4 = 0x0000000Au;
inline constexpr uint32_t Unorm10_10_10_2 = 0x0000000Bu;
inline constexpr uint32_t Uint8 = 0x00000100u;
inline constexpr uint32_t Uint8x2 = 0x00000104u;
inline constexpr uint32_t Uint8x4 = 0x0000010Au;
inline constexpr uint32_t Snorm8 = 0x00000200u;
inline constexpr uint32_t Snorm8x2 = 0x00000204u;
inline constexpr uint32_t Snorm8x4 = 0x0000020Au;
inline constexpr uint32_t Snorm10_10_10_2 = 0x0000020Bu;
inline constexpr uint32_t Sint8 = 0x00000300u;
inline constexpr uint32_t Sint8x2 = 0x00000304u;
inline constexpr uint32_t Sint8x4 = 0x0000030Au;
inline constexpr uint32_t Float16 = 0x00000803u;
inline constexpr uint32_t Float16x2 = 0x00000808u;
inline constexpr uint32_t Float16x4 = 0x0000080Du;
inline constexpr uint32_t Float32 = 0x00000806u;
inline constexpr uint32_t Float32x2 = 0x00000813u;
inline constexpr uint32_t Float32x3 = 0x00000817u;
inline constexpr uint32_t Float32x4 = 0x0000081Bu;
} // namespace AttribFormat

namespace EndianSwapMode {
inline constexpr uint32_t Default = 0u;
inline constexpr uint32_t EightIn16 = 1u;
inline constexpr uint32_t EightIn32 = 2u;
inline constexpr uint32_t None = 3u;
} // namespace EndianSwapMode

namespace IndexFormat {
inline constexpr uint32_t Uint16Le = 0u;
inline constexpr uint32_t Uint32Le = 1u;
inline constexpr uint32_t Uint16Be = 4u;
inline constexpr uint32_t Uint32Be = 9u;
} // namespace IndexFormat

} // namespace SplatPortEngine::Renderer::Gx2
