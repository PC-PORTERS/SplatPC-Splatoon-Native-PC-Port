#pragma once

#include "Core/RpxModule.hpp"
#include "Manifest/ManifestDocument.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace SplatPortEngine::Recompiler::Patches {

struct EncodedPatch {
    uint32_t Address{};
    uint32_t Word{};
    std::string Instruction;
};

bool Encode(const Manifest::ManifestDocument& Doc, std::vector<EncodedPatch>& OutEncoded,
            std::vector<std::string>& OutErrors);

bool Validate(const Manifest::ManifestDocument& Doc, const Core::Rpx::RpxModule& Image,
              std::vector<std::string>& OutErrors);

bool Apply(const Manifest::ManifestDocument& Doc, Core::Rpx::RpxModule& Image, std::vector<std::string>& OutErrors);

} // namespace SplatPortEngine::Recompiler::Patches
