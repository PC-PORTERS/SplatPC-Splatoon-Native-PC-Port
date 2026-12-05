#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace SplatPortEngine::Mods::Atmosphere {

struct Point3 {
    float X{0.0f};
    float Y{0.0f};
    float Z{0.0f};
};

struct RoofTriangle {
    Point3 A{};
    Point3 B{};
    Point3 C{};
};

struct RainCover {
    std::vector<float> Heights;
    std::array<float, 4> Mapping{};
    unsigned Size{0};
};

bool UnpackYaz0(std::span<const uint8_t> Source, std::vector<uint8_t>& Out);
std::span<const uint8_t> FindSarcMember(std::span<const uint8_t> Bytes, std::string_view Name);
bool ParseCollisionTriangles(std::span<const uint8_t> Bytes, std::vector<RoofTriangle>& Out);
RainCover BuildRainCover(std::span<const RoofTriangle> Triangles, unsigned Size = 1024);
RainCover LoadPlazaRainCover();

} // namespace SplatPortEngine::Mods::Atmosphere
