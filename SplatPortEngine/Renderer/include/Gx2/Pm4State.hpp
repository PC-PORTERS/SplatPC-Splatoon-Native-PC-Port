#pragma once

#include <cstdint>
#include <vector>

namespace SplatPortEngine::Renderer::Gx2 {

inline constexpr uint32_t LatteRegisterCount = 0x10000u;

struct RegisterWrite {
    uint32_t Index{0};
    uint32_t Value{0};

    bool operator==(const RegisterWrite& Other) const { return Index == Other.Index && Value == Other.Value; }
};

struct StaticListState {
    bool Ok{false};
    std::vector<RegisterWrite> Writes;
    std::vector<uint32_t> OtherOpcodes;
};

StaticListState DecodeStaticDisplayList(const uint8_t* Bytes, uint32_t Size);

} // namespace SplatPortEngine::Renderer::Gx2
