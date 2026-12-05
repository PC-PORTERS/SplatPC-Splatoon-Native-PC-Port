#pragma once

#include "Gx2/R700Types.hpp"

#include <cstdint>
#include <vector>

namespace SplatPortEngine::Renderer::Gx2 {

// Decodes a pre-compiled Latte fetch shader into attribute stream records.
bool DecodeFetchProgram(const uint8_t* Program, uint32_t Size, std::vector<R700FetchAttribute>& OutAttributes,
                        const uint32_t* Divisors = nullptr);

} // namespace SplatPortEngine::Renderer::Gx2
