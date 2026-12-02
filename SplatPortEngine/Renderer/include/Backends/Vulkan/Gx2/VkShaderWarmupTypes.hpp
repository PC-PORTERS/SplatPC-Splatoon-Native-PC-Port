#pragma once

#include "Backends/Vulkan/Gx2/RenderProgramTypes.hpp"

#include <array>
#include <cstdint>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal::WarmDetail {

constexpr uint32_t WarmMagic = 0x4D574252u;
constexpr uint32_t WarmVersion = 2u;
constexpr uint32_t TagProgram = 1u;
constexpr uint32_t TagPipeline = 2u;

struct WarmProgRec {
    uint64_t Key{0};
    uint32_t Rect{0};
    uint32_t Points{0};
};

struct WarmPipeRec {
    uint64_t ProgramKey{0};
    VkPrimitiveTopology Topology{VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
    uint32_t PsUintMask{0};
    uint32_t PsSintMask{0};
    std::array<VkFormat, 8> Colors{};
    VkFormat Depth{VK_FORMAT_UNDEFINED};
    uint8_t Stencil{0};
    uint8_t Discard{0};
    uint8_t HalfZ{0};
    uint8_t ZClip{1};
    uint8_t LogicOp{0xCCu};
    uint8_t InputCount{0};
    std::array<VertexAttrSlot, 32> Attrs{};
    std::array<VkPipelineColorBlendAttachmentState, 8> Blend{};
};

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal::WarmDetail
