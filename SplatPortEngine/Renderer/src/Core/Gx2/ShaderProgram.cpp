#include "Gx2/ShaderProgram.hpp"

namespace SplatPortEngine::Renderer::Gx2 {

ShaderProgramInfo ReadShaderProgramInfo(std::span<const uint8_t> Mem, uint32_t Addr, bool Pixel) {
    auto ReadBe32 = [&](uint32_t Off) -> uint32_t {
        const auto* Ptr = Mem.data() + Addr + Off;
        return (uint32_t(Ptr[0]) << 24) | (uint32_t(Ptr[1]) << 16) | (uint32_t(Ptr[2]) << 8) | Ptr[3];
    };
    if (Addr == 0u || uint64_t(Addr) + (Pixel ? 0xE8u : 0x134u) > Mem.size()) return {};

    ShaderProgramInfo Out{};
    const unsigned SizeOffset = Pixel ? 0xA4u : 0xD0u;
    Out.Address = ReadBe32(SizeOffset + 4u);
    uint64_t Size = ReadBe32(SizeOffset);
    if (Out.Address == 0u) {
        const unsigned R = Pixel ? 0xD8u : 0x124u;
        Size = uint64_t(ReadBe32(R + 4u)) * ReadBe32(R + 8u);
        Out.Address = ReadBe32(R + 12u);
    }
    Out.Mode = ReadBe32(SizeOffset + 8u);
    Out.AttributeCount = Pixel ? 0u : ReadBe32(0x104u);
    if (Out.Address == 0u || Size == 0u || (Size & 7u) != 0u || Size > UINT32_MAX ||
        uint64_t(Out.Address) + Size > Mem.size()) {
        return {};
    }
    Out.Size = static_cast<uint32_t>(Size);
    return Out;
}

} // namespace SplatPortEngine::Renderer::Gx2
