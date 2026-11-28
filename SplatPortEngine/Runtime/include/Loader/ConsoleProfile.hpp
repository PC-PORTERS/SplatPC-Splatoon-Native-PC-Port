#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string_view>

namespace SplatPortEngine::Runtime::Loader {

struct NativeRegions {
    uint32_t ConsoleRegion{0};
    uint32_t TitleRegions{0};
};

uint32_t ParseTitleRegions(std::string_view Metadata);
NativeRegions SelectNativeRegions(uint32_t TitleRegions, std::optional<uint32_t> ConsoleRegion = std::nullopt);
uint32_t ParseConsoleRegion(std::string_view NumericRegion);
uint32_t ParseNativeUcScalar(std::string_view Value, uint32_t Maximum);
NativeRegions ReadNativeRegions(const std::filesystem::path& Metadata,
                                std::optional<uint32_t> ConsoleRegion = std::nullopt);

} // namespace SplatPortEngine::Runtime::Loader
