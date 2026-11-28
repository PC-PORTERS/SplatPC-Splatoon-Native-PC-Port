#include "Gx2/R700ToGlsl.hpp"
#include "Standalone.h"
#include "Cafe/HW/Latte/Core/LatteShader.h"
#include "Cafe/HW/Latte/LegacyShaderDecompiler/LatteDecompiler.h"

#include <algorithm>

namespace SplatPortEngine::Renderer::Gx2 {

namespace Detail {

inline constexpr uint32_t FetchFormats[20] = {1u,    2u,    5u,    6u,    7u,    0xDu,  0xEu,  0xFu,  0x10u, 0x16u,
                                              0x1Au, 0x19u, 0x1Du, 0x1Eu, 0x1Fu, 0x20u, 0x2Fu, 0x30u, 0x22u, 0x23u};

static uint32_t ReadBe32(const uint8_t* Ptr) {
    return (uint32_t(Ptr[0]) << 24) | (uint32_t(Ptr[1]) << 16) | (uint32_t(Ptr[2]) << 8) | Ptr[3];
}

} // namespace Detail

const uint32_t* FetchHardwareFormatTable() {
    return Detail::FetchFormats;
}

R700NativeAttribute GetNativeAttribute(uint32_t Gx2Format) {
    const unsigned Raw = Gx2Format & 0x3Fu;
    if (Raw >= 20u) return {};

    static constexpr uint32_t Types[20] = {0x1401u, 0x1401u, 0x1403u, 0x1403u, 0x1401u, 0x1405u, 0x1405u,
                                           0x1403u, 0x1403u, 0x1405u, 0x1401u, 0x1405u, 0x1405u, 0x1405u,
                                           0x1403u, 0x1403u, 0x1405u, 0x1405u, 0x1405u, 0x1405u};
    static constexpr uint32_t Counts[20] = {1u, 1u, 1u, 1u, 2u, 1u, 1u, 2u, 2u, 1u,
                                            4u, 1u, 2u, 2u, 4u, 4u, 3u, 3u, 4u, 4u};
    static constexpr uint32_t Endian[20] = {0u, 0u, 1u, 1u, 0u, 2u, 2u, 1u, 1u, 2u,
                                            0u, 2u, 2u, 2u, 1u, 1u, 2u, 2u, 2u, 2u};
    return {Types[Raw], Counts[Raw], Endian[Raw]};
}

void ExtractShaderRegisters(uint32_t* Regs, const uint8_t* Descriptor, bool Pixel) {
    if (!Regs || !Descriptor) return;
    if (Pixel) {
        Regs[mmSQ_PGM_RESOURCES_PS] = Detail::ReadBe32(Descriptor + 0u);
        Regs[mmSQ_PGM_EXPORTS_PS] = Detail::ReadBe32(Descriptor + 4u);
        Regs[mmSPI_PS_IN_CONTROL_0] = Detail::ReadBe32(Descriptor + 8u);
        Regs[mmSPI_PS_IN_CONTROL_1] = Detail::ReadBe32(Descriptor + 12u);
        const unsigned Count = std::min(Detail::ReadBe32(Descriptor + 16u), 32u);
        for (unsigned I = 0u; I < Count; ++I) {
            Regs[mmSPI_PS_INPUT_CNTL_0 + I] = Detail::ReadBe32(Descriptor + 20u + I * 4u);
        }
        Regs[mmCB_SHADER_MASK] = Detail::ReadBe32(Descriptor + 0x94u);
        Regs[mmCB_SHADER_CONTROL] = Detail::ReadBe32(Descriptor + 0x98u);
        Regs[mmDB_SHADER_CONTROL] = Detail::ReadBe32(Descriptor + 0x9Cu);
        Regs[mmSPI_INPUT_Z] = Detail::ReadBe32(Descriptor + 0xA0u);
    } else {
        Regs[mmSQ_PGM_RESOURCES_VS] = Detail::ReadBe32(Descriptor + 0u);
        Regs[mmVGT_PRIMITIVEID_EN] = Detail::ReadBe32(Descriptor + 4u);
        Regs[mmSPI_VS_OUT_CONFIG] = Detail::ReadBe32(Descriptor + 8u);
        const unsigned OutCount = std::min(Detail::ReadBe32(Descriptor + 12u), 10u);
        for (unsigned I = 0u; I < OutCount; ++I) {
            Regs[mmSPI_VS_OUT_ID_0 + I] = Detail::ReadBe32(Descriptor + 16u + I * 4u);
        }
        Regs[mmPA_CL_VS_OUT_CNTL] = Detail::ReadBe32(Descriptor + 0x38u);
        Regs[mmSQ_VTX_SEMANTIC_CLEAR] = Detail::ReadBe32(Descriptor + 0x3Cu);
        const unsigned SemCount = std::min(Detail::ReadBe32(Descriptor + 0x40u), 32u);
        for (unsigned I = 0u; I < 32u; ++I) {
            Regs[mmSQ_VTX_SEMANTIC_0 + I] = I < SemCount ? Detail::ReadBe32(Descriptor + 0x44u + I * 4u) : 0xFFu;
        }
        Regs[mmVGT_STRMOUT_BUFFER_EN] = Detail::ReadBe32(Descriptor + 0xC4u);
        if (Detail::ReadBe32(Descriptor + 0xD8u) != 2u && Detail::ReadBe32(Descriptor + 0x110u) != 0u) {
            for (unsigned I = 0u; I < 4u; ++I) {
                Regs[mmVGT_STRMOUT_VTX_STRIDE_0 + I * 4u] = Detail::ReadBe32(Descriptor + 0x114u + I * 4u) >> 2;
            }
        }
    }
}

void ExtractTextureRegisters(uint32_t* Regs, const uint8_t* Texture, uint32_t NativeSlot) {
    if (!Regs || !Texture) return;
    const unsigned Stage = NativeSlot / 32u;
    const unsigned Slot = NativeSlot % 32u;
    if (Stage > 2u || Slot >= 18u) return;

    const unsigned Base = (Stage == 0u ? 0xE000u : Stage == 1u ? 0xE460u : 0xE930u) + Slot * 7u;
    Regs[Base] = Detail::ReadBe32(Texture + 0x88u);
    Regs[Base + 1u] = Detail::ReadBe32(Texture + 0x8Cu);
    Regs[Base + 2u] = Detail::ReadBe32(Texture + 0x24u) >> 8;
    const uint32_t Mips = Detail::ReadBe32(Texture + 0x2Cu);
    Regs[Base + 3u] = (Mips != 0u ? Mips : Detail::ReadBe32(Texture + 0x24u)) >> 8;
    Regs[Base + 4u] = Detail::ReadBe32(Texture + 0x90u);
    Regs[Base + 5u] = Detail::ReadBe32(Texture + 0x94u);
    Regs[Base + 6u] = Detail::ReadBe32(Texture + 0x98u);
}

} // namespace SplatPortEngine::Renderer::Gx2
