#pragma once

#include <array>
#include <cstdint>

namespace SplatPortEngine::Runtime::Cafe {

struct McpSystemProfile {
    uint32_t ProductArea{2};
    uint16_t EepromVersion{0};
    std::array<uint8_t, 2> Padding06{};
    uint32_t GameRegion{2};
    std::array<uint8_t, 4> Unknown0C{};
    std::array<uint8_t, 5> NtscPal{'N', 'T', 'S', 'C', '\0'};
    std::array<uint8_t, 4> WifiCountry{'U', 'S', '\0', '\0'};
    uint8_t WifiCountryRevision{0};
    std::array<uint8_t, 8> CodeId{};
    std::array<uint8_t, 12> SerialId{};
    std::array<uint8_t, 4> Unknown2E{};
    std::array<uint8_t, 16> ModelNumber{'W', 'U', 'P', '-', '1', '0', '1', '\0'};
    uint32_t Version{0};
    bool operator==(const McpSystemProfile&) const = default;
};

} // namespace SplatPortEngine::Runtime::Cafe
