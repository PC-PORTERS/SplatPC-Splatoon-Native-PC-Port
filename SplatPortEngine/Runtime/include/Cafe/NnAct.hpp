#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

struct CPUState;

namespace SplatPortEngine::Runtime::Cafe {

inline constexpr uint32_t ActSlotCount = 12u;
inline constexpr uint8_t ActSlotCurrent = 0xFEu;
inline constexpr uint32_t ActResultAccountDoesNotExist = 0xA071F480u;
inline constexpr uint32_t ActResultNexUnavailable = 0xA071F500u;
inline constexpr uint32_t ActMiiNameMax = 10u;

using FflStoreData = std::array<uint8_t, 0x60>;

// Computes FFL store-data CRC16 (CCITT polynomial 0x1021, zero seed, CRC appended).
uint16_t FflCrc16(const uint8_t* Data, size_t Length);

// Builds a CRC-valid default FFLStoreData Mii for the given UTF-16 name (1..10 units).
FflStoreData ActDefaultMii(std::u16string_view Name);

// Resolves the active account's Mii name from online pseudo, environment, or settings.ini.
std::u16string ActActiveMiiName();

// Registers nn::act guest imports in the dispatch table.
void RegisterNnAct(CPUState* Cpu);

// Resets Initialize/Finalize state for unit tests.
void ActResetForTests();

} // namespace SplatPortEngine::Runtime::Cafe
