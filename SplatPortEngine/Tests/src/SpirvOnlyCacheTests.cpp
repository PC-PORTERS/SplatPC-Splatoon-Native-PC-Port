#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkShader.hpp"
#include "Gx2/RenderApi.hpp"
#include "Gx2/TranslationBlob.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace SplatPortEngine::Tests {

TEST_CASE("TranslationBlob round-trips SPIR-V-only metadata without GLSL", "[renderer][vulkan][cache]") {
    using namespace Renderer::Gx2;

    std::array<R700TranslationInfo, 2> Info{};
    Info[0].AttributeLocations[0] = 0;
    Info[0].Vk.UniformBufferBindings[0] = 1;
    Info[0].UniformMode = 2u;
    Info[1].Vk.PixelOutputs = 1u;
    Info[1].RegisterCount = 4u;

    const std::string DummyVs = "#version 450\n// " + std::string(1024, 'v') + "\nvoid main() {}\n";
    const std::string DummyPs = "#version 450\n// " + std::string(1024, 'p') + "\nvoid main() {}\n";
    const std::array<SpirvStageKey, 3> Keys{{
        {0x1111222233334444ull, 0x5555666677778888ull, DummyVs.size(), uint32_t(VK_SHADER_STAGE_VERTEX_BIT)},
        {0x9999aaaabbbbccccull, 0xddddeeeeffff0000ull, DummyPs.size(), uint32_t(VK_SHADER_STAGE_FRAGMENT_BIT)},
        {},
    }};

    const std::vector<uint8_t> GlslBlob = SerializeTranslationBlobGlsl(0xABCDEF0123456789ull, DummyVs, DummyPs, Info);
    const std::vector<uint8_t> SpirvBlob = SerializeTranslationBlobSpirvOnly(0xABCDEF0123456789ull, Keys, Info);
    REQUIRE(SpirvBlob.size() < GlslBlob.size() / 2u);

    TranslationBlobData Parsed;
    REQUIRE(ParseTranslationBlob(SpirvBlob, 0xABCDEF0123456789ull, false, Parsed));
    REQUIRE(Parsed.IsSpirvOnly());
    REQUIRE(Parsed.VsGlsl.empty());
    REQUIRE(Parsed.PsGlsl.empty());
    REQUIRE(Parsed.SpirvKeys[0] == Keys[0]);
    REQUIRE(Parsed.SpirvKeys[1] == Keys[1]);
    REQUIRE_FALSE(Parsed.SpirvKeys[2].IsValid());
    REQUIRE(Parsed.Info[0].AttributeLocations[0] == 0);
    REQUIRE(Parsed.Info[0].Vk.UniformBufferBindings[0] == 1);
    REQUIRE(Parsed.Info[1].Vk.PixelOutputs == 1u);
}

TEST_CASE("Vulkan loader resolves and links SPIR-V-only .tl files without GLSL", "[renderer][vulkan][cache]") {
    using namespace Renderer::Vulkan;
    using namespace Renderer::Gx2;
    namespace Gx2Bk = Renderer::Backends::Gx2;
    namespace Fs = std::filesystem;

    if (!IsDeviceReady() && !InitDevice(nullptr, true)) {
        SKIP("No Vulkan ICD available");
    }
    Gx2Bk::InitRenderer();

    const Fs::path TempDir = Fs::temp_directory_path() / "splatport_spirv_only_tl_test";
    std::error_code Ec;
    Fs::remove_all(TempDir, Ec);
    const std::string PrevDir = GetShaderCacheDir();
    SetShaderCacheDir(TempDir.string());

    const std::string VsSrc = "#version 450\nlayout(location = 0) in vec4 pos;\nvoid main() { gl_Position = pos; }\n";
    const std::string PsSrc =
        "#version 450\nlayout(location = 0) out vec4 color;\nvoid main() { color = vec4(1.0); }\n";

    std::vector<uint32_t> SpirvWords;
    std::string Log;
    REQUIRE(CompileGlslToSpirv(VK_SHADER_STAGE_VERTEX_BIT, VsSrc, SpirvWords, &Log));
    REQUIRE(CompileGlslToSpirv(VK_SHADER_STAGE_FRAGMENT_BIT, PsSrc, SpirvWords, &Log));

    const ShaderModuleKey VkVsKey = ComputeShaderModuleKey(VK_SHADER_STAGE_VERTEX_BIT, VsSrc);
    const ShaderModuleKey VkPsKey = ComputeShaderModuleKey(VK_SHADER_STAGE_FRAGMENT_BIT, PsSrc);
    REQUIRE(HasCachedSpirvOnDisk(VkVsKey));
    REQUIRE(HasCachedSpirvOnDisk(VkPsKey));

    constexpr uint64_t ProgramKey = 0x123456789ABCDEF0ull;
    std::array<R700TranslationInfo, 2> Info{};
    Info[0].AttributeLocations[0] = 0;
    Info[1].Vk.PixelOutputs = 1u;

    const std::array<SpirvStageKey, 3> Keys{{
        {VkVsKey.A, VkVsKey.B, VkVsKey.Size, VkVsKey.Stage},
        {VkPsKey.A, VkPsKey.B, VkPsKey.Size, VkPsKey.Stage},
        {},
    }};
    const std::vector<uint8_t> Blob = SerializeTranslationBlobSpirvOnly(ProgramKey, Keys, Info);

    const Fs::path TranslatedDir = TempDir / "translated";
    Fs::create_directories(TranslatedDir, Ec);
    char Name[64];
    std::snprintf(Name, sizeof(Name), "v4_c%d_%016llx.tl", GetCaps().NegativeOneToOne ? 1 : 0,
                  static_cast<unsigned long long>(ProgramKey));
    {
        std::ofstream Out(TranslatedDir / Name, std::ios::binary);
        Out.write(reinterpret_cast<const char*>(Blob.data()), static_cast<std::streamsize>(Blob.size()));
        REQUIRE(Out.good());
    }

    std::string LoadedVs, LoadedPs;
    std::array<R700TranslationInfo, 2> LoadedInfo{};
    Gx2Bk::Internal::TranslationSpirvKeys LoadedKeys{};
    REQUIRE(Gx2Bk::Internal::LoadTranslation(ProgramKey, LoadedVs, LoadedPs, LoadedInfo, &LoadedKeys));
    REQUIRE(LoadedVs.empty());
    REQUIRE(LoadedPs.empty());
    REQUIRE(LoadedKeys.Valid);

    bool Reused = false;
    Gx2Bk::Program* Prog = Gx2Bk::Internal::LinkProgram(LoadedVs.c_str(), LoadedPs.c_str(), LoadedInfo, 0u, 0u, false,
                                                        Reused, false, &LoadedKeys);
    REQUIRE(Prog != nullptr);
    REQUIRE(Prog->Valid);
    REQUIRE(Prog->Vs != VK_NULL_HANDLE);
    REQUIRE(Prog->Ps != VK_NULL_HANDLE);
    REQUIRE(Prog->VsSource.empty());
    REQUIRE(Prog->PsSource.empty());

    // Missing SPIR-V on disk returns null module without crashing.
    const ShaderModuleKey MissingKey{0xDEADull, 0xBEEFull, 42u, uint32_t(VK_SHADER_STAGE_VERTEX_BIT)};
    REQUIRE_FALSE(HasCachedSpirvOnDisk(MissingKey));
    REQUIRE(GetOrCreateShaderModuleByKey(MissingKey) == VK_NULL_HANDLE);

    SetShaderCacheDir(PrevDir);
    Fs::remove_all(TempDir, Ec);
}

} // namespace SplatPortEngine::Tests
