#pragma once

#include "Utils/Binary.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace SplatPortEngine::Mods::Atmosphere {

// Wii U Cafe MEM2 heap bounds and NintendoWare/aglenv parameter vtables in Splatoon v288 .data/.rodata.
inline constexpr uint32_t HeapBase = 0x28000000u;
inline constexpr uint32_t HeapEnd = 0x68000000u;
inline constexpr uint32_t VtBool = 0x10142660u;
inline constexpr uint32_t VtFloat = 0x10143468u;
inline constexpr uint32_t VtableLo = 0x10000000u;
inline constexpr uint32_t VtableHi = 0x10200000u;

struct EnvParam {
    uint32_t At{0};
    uint32_t Hash{0};
    uint32_t Vtable{0};
};

struct EnvObject {
    std::string Name;
    std::string Group;
    std::vector<EnvParam> Params;
};

struct FoundEnvData {
    std::vector<EnvObject> Objects;
    std::vector<EnvParam> BakeIntensity;
    uint32_t Shadow{0};
};

using Utils::Crc32;

const EnvParam* FindEnvParam(const EnvObject& Obj, uint32_t Hash);
bool HasEnvParams(const EnvObject& Obj, const char* First, const char* Second);
FoundEnvData SearchEnvObjects(const uint8_t* Mem, const char* Group);
void RunEnvDiagnostics(const uint8_t* Mem, uint64_t Frame);

uint32_t ReadGuest32(const uint8_t* Mem, uint32_t Addr);
float ReadGuestFloat(const uint8_t* Mem, uint32_t Addr);
void WriteGuestByte(uint8_t* Mem, uint32_t Addr, uint8_t Value);
void WriteGuestFloat(uint8_t* Mem, uint32_t Addr, float Value);

} // namespace SplatPortEngine::Mods::Atmosphere
