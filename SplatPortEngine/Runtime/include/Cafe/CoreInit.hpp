#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string_view>

struct CPUState;

namespace SplatPortEngine::Runtime::Cafe {

inline constexpr uint32_t McpRegionMask = 0x77u;
inline constexpr uint32_t McpSysProdSize = 0x46u;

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

struct UcSystemProfile {
    uint32_t Language{1};
    uint32_t CountryRegistration{49};
    bool operator==(const UcSystemProfile&) const = default;
};

struct DynLoadExport {
    enum class Kind : uint32_t { Code = 0, Data = 1 };
    std::string_view Name;
    Kind ExportKind{Kind::Code};
    uint32_t GuestAddress{0};
};

using OverlayMapperFn = bool (*)(void* User, uint32_t Base, uint32_t Size, bool Enable);

void RegisterCoreInit(CPUState* Cpu);
void CoreInitMemoryInit(uint8_t* Mem);
void CoreInitDimportRepatch(CPUState* Cpu);
uint32_t CoreInitAllocSystemBlock(uint32_t Size);
void CoreInitAlarmShutdown();
void CoreInitExitThread(CPUState* Cpu);
void DumpGuestStacks(const CPUState* MainCpu);

void SaveInit(CPUState* Cpu);
void SaveInitDir(CPUState* Cpu);
void SaveOpenFile(CPUState* Cpu);
void SaveFlushQuota(CPUState* Cpu);
void SaveMakeDir(CPUState* Cpu);
void SaveRemove(CPUState* Cpu);
void SaveGetStat(CPUState* Cpu);

void OverlaySetMapper(CPUState* Cpu, OverlayMapperFn Mapper, void* User);
void OverlayForgetArena(const CPUState* Cpu);

void McpConfigureProfile(CPUState* Cpu, const McpSystemProfile& Profile);
void McpOpen(CPUState* Cpu);
void McpClose(CPUState* Cpu);
void McpGetSysProdSettings(CPUState* Cpu);
void McpForgetArena(const CPUState* Cpu);

void UcConfigureProfile(CPUState* Cpu, const UcSystemProfile& Profile);
void UcOpen(CPUState* Cpu);
void UcClose(CPUState* Cpu);
void UcReadSysConfig(CPUState* Cpu);
void UcForgetArena(const CPUState* Cpu);

uint32_t DynLoadRegisterModule(CPUState* Cpu, std::string_view ModuleName, std::span<const DynLoadExport> Exports);
void DynLoadAcquire(CPUState* Cpu);
void DynLoadFindExport(CPUState* Cpu);
void DynLoadRelease(CPUState* Cpu);
void DynLoadForgetArena(const CPUState* Cpu);

} // namespace SplatPortEngine::Runtime::Cafe
