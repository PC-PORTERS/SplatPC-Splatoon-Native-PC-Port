#pragma once

#include "Types.hpp"
#include "Gx2/R700VulkanInterface.hpp"
#include "Backends/Vulkan/VkShader.hpp"

#include <array>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace SplatPortEngine::Tools::CachePrepare {

struct CollectorStats {
    size_t FshaModels{0};
    size_t FshaPrograms{0};
    size_t BahsPairs{0};
    size_t Gfx2Pairs{0};
    size_t MigratedV2{0};
    size_t TranslatedPrograms{0};
    size_t TranslationFailures{0};
    size_t VsFailures{0};
    size_t PsFailures{0};
    size_t FshaFailures{0};
    size_t BahsFailures{0};
    size_t Gfx2Failures{0};
    size_t UniqueSpirvStages{0};
    size_t SpirvFailures{0};
};

struct PretranslatedVs {
    bool Valid{false};
    std::string Glsl;
    Renderer::Gx2::R700TranslationInfo Info{};
};

class AotCollector {
public:
    explicit AotCollector(AotCacheMode Mode = AotCacheMode::Both) : Mode(Mode) {}

    bool SubmitProgram(std::span<const uint8_t> VsBc, std::span<const uint8_t> PsBc,
                       const std::array<uint32_t, 0x10000>& Regs,
                       const std::vector<Renderer::Gx2::R700FetchAttribute>& Attributes, uint32_t NumAttribs,
                       uint32_t Rect, uint32_t Points, const char* Origin = "unknown", std::string_view Label = {},
                       PretranslatedVs* CachedVs = nullptr);

    void ImportExistingV2Blob(uint64_t Key, std::span<const uint8_t> Blob, uint32_t Rect, uint32_t Points,
                              bool RecordWarm);
    void ImportV1GlslForSpirv(std::span<const uint8_t> Blob);
    void AddMask(uint64_t Base, const ExactReads& Reads);
    bool CompileAllSpirv();
    bool WriteOutputs(const std::filesystem::path& TranslatedDir) const;

    AotCacheMode Mode{AotCacheMode::Both};
    CollectorStats Stats{};
    std::vector<std::vector<uint8_t>> Bodies;
    std::unordered_map<uint64_t, uint32_t> KeyToBody;

private:
    std::vector<uint8_t> BuildProgramBlob(const std::string& VsGlsl, const std::string& PsGlsl,
                                          const std::array<Renderer::Gx2::R700TranslationInfo, 2>& Info, uint32_t Rect);
    uint32_t InternBody(std::vector<uint8_t>&& Blob);
    void AddSpirvStage(VkShaderStageFlagBits Stage, const std::string& Glsl);

    std::unordered_map<uint64_t, std::vector<uint32_t>> BodyIntern;
    std::unordered_map<uint64_t, uint32_t> CanonToBody;
    std::unordered_map<uint64_t, ExactReads> Masks;
    std::vector<WarmProgramRecord> WarmPrograms;
    std::unordered_set<uint64_t> WarmDedup;
    std::vector<std::pair<VkShaderStageFlagBits, std::string>> SpirvStages;
    std::unordered_map<uint64_t, std::vector<size_t>> SpirvSeen;
};

void InitDefaultTextureRegisters(std::array<uint32_t, 0x10000>& Regs);
void SetSamplerRegisters(std::array<uint32_t, 0x10000>& Regs, uint32_t StageBase, uint32_t Unit,
                         uint32_t SamplerVarType);
bool VarTypeToFetch(uint32_t VarType, uint32_t Semantic, Renderer::Gx2::R700FetchAttribute& Out);

void ExtractFresShaders(std::span<const uint8_t> Data, AotCollector& Collector);
void ExtractBahsShaders(std::span<const uint8_t> Data, std::string_view NameHint, AotCollector& Collector);
void ExtractGfx2Shaders(std::span<const uint8_t> Data, std::string_view NameHint, AotCollector& Collector);
void ProcessRomBlob(std::string_view Name, std::span<const uint8_t> Data, AotCollector& Collector);
void HarvestExistingCache(const std::filesystem::path& TranslatedDir, AotCollector& Collector);

} // namespace SplatPortEngine::Tools::CachePrepare
