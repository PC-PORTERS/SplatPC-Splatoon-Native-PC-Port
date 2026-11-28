#include "CollectorDetail.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <memory>
#include <string_view>
#include <thread>

namespace SplatPortEngine::Tools::CachePrepare {

bool AotCollector::SubmitProgram(std::span<const uint8_t> VsBc, std::span<const uint8_t> PsBc,
                                 const std::array<uint32_t, 0x10000>& Regs,
                                 const std::vector<Renderer::Gx2::R700FetchAttribute>& Attributes, uint32_t NumAttribs,
                                 uint32_t Rect, uint32_t Points, const char* Origin, std::string_view Label,
                                 PretranslatedVs* CachedVs) {
    if (VsBc.empty() || PsBc.empty() || (VsBc.size() & 7u) != 0u || (PsBc.size() & 7u) != 0u) return false;
    const auto Keys = Detail::ComputeProgramKeys(VsBc, PsBc, Regs, Attributes, NumAttribs, Rect, Points);
    if (Keys.Reads.VsParameterMask || Keys.Reads.VsTextureMask || Keys.Reads.PsTextureMask) {
        Masks.try_emplace(Keys.ExactBase, Keys.Reads);
    }
    if (CanonToBody.find(Keys.CanonKey) != CanonToBody.end()) return true;

    std::unique_ptr<std::array<uint32_t, 0x10000>> PointRegs;
    const uint32_t* ActiveRegs = Regs.data();
    if (Points != 0u && Regs[0x2256u] != 1u) {
        PointRegs = std::make_unique<std::array<uint32_t, 0x10000>>(Regs);
        (*PointRegs)[0x2256u] = 1u;
        ActiveRegs = PointRegs->data();
    }

    std::array<Renderer::Gx2::R700TranslationInfo, 2> Info{};
    std::string VsGlsl;
    if (CachedVs && CachedVs->Valid) {
        VsGlsl = CachedVs->Glsl;
        Info[0] = CachedVs->Info;
    } else {
        Renderer::Gx2::R700TranslateInput Vi{};
        Vi.Data = VsBc.data();
        Vi.Size = static_cast<uint32_t>(VsBc.size());
        Vi.IsPixel = false;
        Vi.NumAttribs = NumAttribs;
        Vi.ContextRegisters = ActiveRegs;
        Vi.Attributes = Attributes;
        Vi.Info = &Info[0];
        Vi.Vulkan = true;
        Vi.VulkanNegativeOneToOne = true;
        VsGlsl = Renderer::Gx2::TranslateR700ToGlsl(Vi);
        if (!VsGlsl.empty() && CachedVs) {
            CachedVs->Valid = true;
            CachedVs->Glsl = VsGlsl;
            CachedVs->Info = Info[0];
        }
    }

    std::string PsGlsl;
    if (!VsGlsl.empty()) {
        Renderer::Gx2::R700TranslateInput Pi{};
        Pi.Data = PsBc.data();
        Pi.Size = static_cast<uint32_t>(PsBc.size());
        Pi.IsPixel = true;
        Pi.ContextRegisters = ActiveRegs;
        Pi.Info = &Info[1];
        Pi.Vulkan = true;
        PsGlsl = Renderer::Gx2::TranslateR700ToGlsl(Pi);
    }

    if (VsGlsl.empty() || PsGlsl.empty()) {
        if (VsGlsl.empty())
            ++Stats.VsFailures;
        else
            ++Stats.PsFailures;
        if (std::string_view(Origin) == "FSHA")
            ++Stats.FshaFailures;
        else if (std::string_view(Origin) == "BAHS")
            ++Stats.BahsFailures;
        else if (std::string_view(Origin) == "Gfx2")
            ++Stats.Gfx2Failures;
        if (Stats.TranslationFailures < 16u) {
            Utils::TraceLog(Utils::LogLevel::Error, "aot",
                            "Translation failed (%s %.*s): stage=%s vs_sz=%zu ps_sz=%zu attribs=%u rect=%u", Origin,
                            int(Label.size()), Label.data(), VsGlsl.empty() ? "VS" : "PS", VsBc.size(), PsBc.size(),
                            NumAttribs, Rect);
        }
        ++Stats.TranslationFailures;
        return false;
    }

    ++Stats.TranslatedPrograms;
    AddSpirvStage(VK_SHADER_STAGE_VERTEX_BIT, VsGlsl);
    AddSpirvStage(VK_SHADER_STAGE_FRAGMENT_BIT, PsGlsl);
    if (Rect != 0u) {
        AddSpirvStage(VK_SHADER_STAGE_GEOMETRY_BIT, Renderer::Gx2::BuildRectGeometryShader(VsGlsl.c_str(), Rect == 2u));
    }

    std::vector<uint8_t> Blob = SerializeTranslationBlob(0u, VsGlsl, PsGlsl, Info);
    const uint32_t BodyId = InternBody(std::move(Blob));
    CanonToBody.emplace(Keys.CanonKey, BodyId);
    KeyToBody.try_emplace(Keys.CanonKey, BodyId);

    const uint64_t WarmDedupKey = BytesHash(&Keys.CanonKey, 8u) ^ (uint64_t(Rect) << 1) ^ Points;
    if (WarmDedup.insert(WarmDedupKey).second) WarmPrograms.push_back(WarmProgramRecord{Keys.CanonKey, Rect, Points});
    return true;
}

void AotCollector::ImportExistingV2Blob(uint64_t Key, std::span<const uint8_t> Blob, uint32_t Rect, uint32_t Points,
                                        bool RecordWarm) {
    std::string Vs, Ps;
    std::array<Renderer::Gx2::R700TranslationInfo, 2> Info{};
    const bool Preloaded = Blob.size() >= 16u && std::memcmp(Blob.data() + 8u, "\0\0\0\0\0\0\0\0", 8u) == 0;
    if (!ParseTranslationBlob(Blob, Key, Preloaded, Vs, Ps, Info)) return;
    AddSpirvStage(VK_SHADER_STAGE_VERTEX_BIT, Vs);
    AddSpirvStage(VK_SHADER_STAGE_FRAGMENT_BIT, Ps);
    if (Rect != 0u) {
        AddSpirvStage(VK_SHADER_STAGE_GEOMETRY_BIT, Renderer::Gx2::BuildRectGeometryShader(Vs.c_str(), Rect == 2u));
    }

    std::vector<uint8_t> Zeroed(Blob.begin(), Blob.end());
    if (Zeroed.size() >= 16u) std::memset(Zeroed.data() + 8u, 0, 8u);
    const uint32_t BodyId = InternBody(std::move(Zeroed));
    if (KeyToBody.try_emplace(Key, BodyId).second) ++Stats.MigratedV2;
    if (RecordWarm) {
        const uint64_t WarmDedupKey = Key ^ (uint64_t(Rect) << 1) ^ Points;
        if (WarmDedup.insert(WarmDedupKey).second) WarmPrograms.push_back(WarmProgramRecord{Key, Rect, Points});
    }
}

void AotCollector::ImportV1GlslForSpirv(std::span<const uint8_t> Blob) {
    std::string Vs, Ps;
    std::array<Renderer::Gx2::R700TranslationInfo, 2> Info{};
    const bool Preloaded = Blob.size() >= 16u && std::memcmp(Blob.data() + 8u, "\0\0\0\0\0\0\0\0", 8u) == 0;
    if (!ParseTranslationBlob(Blob, 0u, Preloaded, Vs, Ps, Info)) return;
    AddSpirvStage(VK_SHADER_STAGE_VERTEX_BIT, Vs);
    AddSpirvStage(VK_SHADER_STAGE_FRAGMENT_BIT, Ps);
}

void AotCollector::AddMask(uint64_t Base, const ExactReads& Reads) {
    Masks.try_emplace(Base, Reads);
}

bool AotCollector::CompileAllSpirv() {
    Stats.UniqueSpirvStages = SpirvStages.size();
    const uint64_t InitHits = Renderer::Vulkan::GetShaderDiskHits();
    const uint64_t InitCompiles = Renderer::Vulkan::GetShaderCompileCount();
    std::atomic<size_t> Next{0u};
    std::atomic<size_t> Done{0u};
    std::atomic<size_t> Failed{0u};
    const unsigned Workers = std::clamp(std::thread::hardware_concurrency(), 2u, 16u);
    std::vector<std::thread> Pool;
    Pool.reserve(Workers);
    {
        ProgressReporter Progress("Compiling SPIR-V", Done, SpirvStages.size());
        for (unsigned W = 0u; W < Workers; ++W) {
            Pool.emplace_back([&] {
                for (size_t Idx = 0u; (Idx = Next.fetch_add(1u, std::memory_order_relaxed)) < SpirvStages.size();) {
                    const auto& Item = SpirvStages[Idx];
                    std::vector<uint32_t> Spirv;
                    std::string Log;
                    if (!Renderer::Vulkan::CompileGlslToSpirv(Item.first, Item.second, Spirv, &Log)) {
                        const size_t N = Failed.fetch_add(1u, std::memory_order_relaxed);
                        if (N < 16u)
                            Utils::TraceLog(Utils::LogLevel::Error, "aot", "SPIR-V failed (stage %d): %s",
                                            int(Item.first), Log.c_str());
                    }
                    Done.fetch_add(1u, std::memory_order_relaxed);
                }
            });
        }
        for (auto& T : Pool) T.join();
        Progress.Stop();
    }
    Stats.SpirvFailures = Failed.load();
    Utils::TraceLog(Utils::LogLevel::Info, "aot", "SPIR-V summary: compiled=%llu cached=%llu failed=%zu",
                    static_cast<unsigned long long>(Renderer::Vulkan::GetShaderCompileCount() - InitCompiles),
                    static_cast<unsigned long long>(Renderer::Vulkan::GetShaderDiskHits() - InitHits),
                    Stats.SpirvFailures);
    return Stats.SpirvFailures == 0u;
}

uint32_t AotCollector::InternBody(std::vector<uint8_t>&& Blob) {
    const uint64_t Hash = TranslationBodyHash(Blob);
    auto& Bucket = BodyIntern[Hash];
    for (uint32_t Idx : Bucket) {
        if (Bodies[Idx] == Blob) return Idx;
    }
    const uint32_t Idx = static_cast<uint32_t>(Bodies.size());
    Bodies.push_back(std::move(Blob));
    Bucket.push_back(Idx);
    return Idx;
}

void AotCollector::AddSpirvStage(VkShaderStageFlagBits Stage, const std::string& Glsl) {
    const uint64_t H = BytesHash(Glsl.data(), Glsl.size()) ^ (uint64_t(Stage) << 32);
    auto& Bucket = SpirvSeen[H];
    for (size_t Idx : Bucket) {
        if (SpirvStages[Idx].first == Stage && SpirvStages[Idx].second == Glsl) return;
    }
    const size_t Idx = SpirvStages.size();
    SpirvStages.emplace_back(Stage, Glsl);
    Bucket.push_back(Idx);
}

} // namespace SplatPortEngine::Tools::CachePrepare
