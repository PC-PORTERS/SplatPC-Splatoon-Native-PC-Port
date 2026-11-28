#include "Gx2/Pm4State.hpp"

namespace SplatPortEngine::Renderer::Gx2 {

namespace Detail {

inline constexpr uint32_t OpcodeNop = 0x10u;

static uint32_t ReadBe32(const uint8_t* Ptr) {
    return (uint32_t(Ptr[0]) << 24) | (uint32_t(Ptr[1]) << 16) | (uint32_t(Ptr[2]) << 8) | uint32_t(Ptr[3]);
}

static bool GetRegisterBase(uint32_t Opcode, uint32_t& OutBase) {
    switch (Opcode) {
    case 0x68u: OutBase = 0x2000u; return true;
    case 0x69u: OutBase = 0xA000u; return true;
    case 0x6Au: OutBase = 0xC000u; return true;
    case 0x6Cu: OutBase = 0xF880u; return true;
    case 0x6Du: OutBase = 0xE000u; return true;
    case 0x6Eu: OutBase = 0xF000u; return true;
    case 0x6Fu: OutBase = 0xF3FCu; return true;
    default: return false;
    }
}

} // namespace Detail

StaticListState DecodeStaticDisplayList(const uint8_t* Bytes, uint32_t Size) {
    StaticListState Out;
    if (!Bytes || (Size % 4u) != 0u) return Out;

    const uint32_t Count = Size / 4u;
    for (uint32_t Index = 0u; Index < Count;) {
        const uint32_t Header = Detail::ReadBe32(Bytes + Index * 4u);
        const uint32_t Type = Header >> 30;
        if (Type == 2u) {
            ++Index;
            continue;
        }
        if (Type != 3u) return Out;

        const uint32_t Opcode = (Header >> 8) & 0xFFu;
        const uint32_t Payload = ((Header >> 16) & 0x3FFFu) + 1u;
        if (Payload > Count - Index - 1u) return Out;

        const uint8_t* Data = Bytes + (Index + 1u) * 4u;
        uint32_t Base = 0u;
        if (Detail::GetRegisterBase(Opcode, Base)) {
            const uint32_t First = Base + Detail::ReadBe32(Data);
            if (uint64_t(First) + (Payload - 1u) > LatteRegisterCount) return Out;
            for (uint32_t K = 1u; K < Payload; ++K) {
                Out.Writes.push_back({First + K - 1u, Detail::ReadBe32(Data + K * 4u)});
            }
        } else if (Opcode != Detail::OpcodeNop) {
            Out.OtherOpcodes.push_back(Opcode);
        }
        Index += 1u + Payload;
    }
    Out.Ok = true;
    return Out;
}

} // namespace SplatPortEngine::Renderer::Gx2
