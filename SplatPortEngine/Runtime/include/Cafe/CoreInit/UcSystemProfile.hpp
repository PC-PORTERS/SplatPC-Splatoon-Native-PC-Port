#pragma once

#include <cstdint>

namespace SplatPortEngine::Runtime::Cafe {

struct UcSystemProfile {
    uint32_t Language{1};
    uint32_t CountryRegistration{49};
    bool operator==(const UcSystemProfile&) const = default;
};

} // namespace SplatPortEngine::Runtime::Cafe
