#pragma once

#include "Core/RelocationConfig.hpp"
#include "Core/RpxModule.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace SplatPortEngine::Recompiler::Core::Relocation {

using SymbolResolver = std::function<std::optional<uint32_t>(const std::string&, const std::string&)>;

class RelocationProcessor {
public:
    using Config = RelocConfig;
    using Stats = RelocStats;

    explicit RelocationProcessor(SymbolResolver Resolver) noexcept
        : RelocationProcessor(std::move(Resolver), Config{}) {}
    RelocationProcessor(SymbolResolver Resolver, Config Cfg) noexcept;

    bool Process(Rpx::RpxModule& Module);
    RelocResult Apply(uint32_t Type, uint32_t Offset, uint32_t SymValue, int32_t Addend,
                      std::vector<uint8_t>& SectionData, uint32_t SectionBaseAddr);
    Stats GetStats() const noexcept { return StatCounts; }

private:
    void PatchBe32(std::vector<uint8_t>& Data, uint32_t Offset, uint32_t Value);
    void PatchBe16(std::vector<uint8_t>& Data, uint32_t Offset, uint16_t Value);

    SymbolResolver Resolver;
    Config Cfg;
    Stats StatCounts{};
};

const char* RelocTypeName(uint32_t Type) noexcept;

} // namespace SplatPortEngine::Recompiler::Core::Relocation
