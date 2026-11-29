#include "Backends/Vulkan/VkShaderDetail.hpp"
#include "Utils.hpp"
#include "Utils/Binary.hpp"

#include <glslang/Include/glslang_c_interface.h>
#include <glslang/Public/resource_limits_c.h>

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace SplatPortEngine::Renderer::Vulkan {

namespace Detail {

inline constexpr uint32_t CacheRevision = 1u;
inline constexpr uint64_t MagicHeader = (0x52425350ull << 32) | CacheRevision; // "RBSP" | revision

std::string GlobalCacheDir;
ShaderDeviceHooks DeviceHooks{};
std::atomic<bool> GlslangInitialized{false};
std::mutex GlslangMutex;
std::atomic<uint64_t> CompileCount{0};
std::atomic<uint64_t> DiskHitCount{0};

static glslang_stage_t ToGlslangStage(VkShaderStageFlagBits Stage) {
    switch (Stage) {
    case VK_SHADER_STAGE_VERTEX_BIT: return GLSLANG_STAGE_VERTEX;
    case VK_SHADER_STAGE_GEOMETRY_BIT: return GLSLANG_STAGE_GEOMETRY;
    case VK_SHADER_STAGE_FRAGMENT_BIT: return GLSLANG_STAGE_FRAGMENT;
    case VK_SHADER_STAGE_COMPUTE_BIT: return GLSLANG_STAGE_COMPUTE;
    default: return GLSLANG_STAGE_VERTEX;
    }
}

ShaderModuleKey MakeModuleKey(VkShaderStageFlagBits Stage, const std::string& Source) {
    ShaderModuleKey Key;
    Key.A = Utils::Fnv1a64Basis ^ (uint64_t(Stage) << 32) ^ CacheRevision;
    // Byte-swapped FNV-1a offset basis used as independent second 64-bit hash lane.
    Key.B = 0x84222325CBF29CE4ull + CacheRevision;
    Key.Size = Source.size();
    Key.Stage = static_cast<uint32_t>(Stage);

    auto Feed = [&](uint8_t Byte) {
        Key.A = (Key.A ^ Byte) * Utils::Fnv1a64Prime;
        Key.B = (Key.B ^ Byte) * Utils::Fnv1a64Prime;
    };
    for (unsigned I = 0u; I < 8u; ++I) Feed(static_cast<uint8_t>(Key.Size >> (I * 8u)));
    for (unsigned char Byte : Source) Feed(Byte);
    return Key;
}

static std::string SpirvDiskPath(const ShaderModuleKey& Key) {
    char Name[64];
    std::snprintf(Name, sizeof(Name), "%016llx%016llx.spv", static_cast<unsigned long long>(Key.A),
                  static_cast<unsigned long long>(Key.B));
    return (std::filesystem::path(GlobalCacheDir) / "spirv" / Name).string();
}

static bool LoadSpirvFromDisk(const std::string& Path, size_t SourceSize, std::vector<uint32_t>& OutSpirv) {
    std::ifstream File(Path, std::ios::binary | std::ios::ate);
    if (!File) return false;
    const auto Bytes = File.tellg();
    File.seekg(0, std::ios::beg);
    uint64_t Header[2]{};
    if (!File.read(reinterpret_cast<char*>(Header), sizeof(Header))) return false;
    if (Header[0] != MagicHeader || Header[1] == 0u || (Header[1] >> 32) != SourceSize) return false;

    const auto Words = static_cast<uint32_t>(Header[1]);
    if (Bytes < 0 || static_cast<uint64_t>(Bytes) != sizeof(Header) + uint64_t(Words) * 4u) return false;

    OutSpirv.resize(Words);
    if (!File.read(reinterpret_cast<char*>(OutSpirv.data()), std::streamsize(OutSpirv.size() * 4u))) return false;
    return !OutSpirv.empty() && OutSpirv[0] == 0x07230203u;
}

static void StoreSpirvToDisk(const std::string& Path, size_t SourceSize, const std::vector<uint32_t>& Spirv) {
    std::error_code Error;
    const std::string TempPath = Path + ".tmp";
    {
        std::ofstream File(TempPath, std::ios::binary | std::ios::trunc);
        if (!File) return;
        const uint64_t Header[2] = {MagicHeader, (uint64_t(SourceSize) << 32) | Spirv.size()};
        File.write(reinterpret_cast<const char*>(Header), sizeof(Header));
        File.write(reinterpret_cast<const char*>(Spirv.data()), std::streamsize(Spirv.size() * 4u));
        File.close();
        if (!File) return;
    }
    std::filesystem::rename(TempPath, Path, Error);
}

bool CompileGlslCached(VkShaderStageFlagBits Stage, const std::string& Source, const ShaderModuleKey& Key,
                       std::vector<uint32_t>& OutSpirv, std::string* OutLog) {
    const std::string Path = GlobalCacheDir.empty() ? std::string() : SpirvDiskPath(Key);
    if (!Path.empty() && LoadSpirvFromDisk(Path, Source.size(), OutSpirv)) {
        ++DiskHitCount;
        return true;
    }
    if (!GlslangInitialized.load(std::memory_order_acquire)) {
        std::lock_guard Lock(GlslangMutex);
        if (!GlslangInitialized.load(std::memory_order_relaxed)) {
            if (!glslang_initialize_process()) return false;
            GlslangInitialized.store(true, std::memory_order_release);
        }
    }

    glslang_input_t Input{};
    Input.language = GLSLANG_SOURCE_GLSL;
    Input.stage = ToGlslangStage(Stage);
    Input.client = GLSLANG_CLIENT_VULKAN;
    Input.client_version = GLSLANG_TARGET_VULKAN_1_3;
    Input.target_language = GLSLANG_TARGET_SPV;
    Input.target_language_version = GLSLANG_TARGET_SPV_1_6;
    Input.code = Source.c_str();
    Input.default_version = 450;
    Input.default_profile = GLSLANG_NO_PROFILE;
    Input.messages = static_cast<glslang_messages_t>(GLSLANG_MSG_SPV_RULES_BIT | GLSLANG_MSG_VULKAN_RULES_BIT);
    Input.resource = glslang_default_resource();

    glslang_shader_t* Shader = glslang_shader_create(&Input);
    if (Shader) glslang_shader_set_preprocessed_code(Shader, Source.c_str());
    bool Ok = Shader && glslang_shader_parse(Shader, &Input);
    if (!Ok && Shader && std::strstr(glslang_shader_get_info_log(Shader), "include")) {
        glslang_shader_delete(Shader);
        Shader = glslang_shader_create(&Input);
        Ok = Shader && glslang_shader_preprocess(Shader, &Input) && glslang_shader_parse(Shader, &Input);
    }

    glslang_program_t* Program = nullptr;
    if (Ok) {
        Program = glslang_program_create();
        glslang_program_add_shader(Program, Shader);
        Ok = glslang_program_link(Program, GLSLANG_MSG_SPV_RULES_BIT | GLSLANG_MSG_VULKAN_RULES_BIT) != 0;
    }
    if (Ok) {
        glslang_program_SPIRV_generate(Program, Input.stage);
        OutSpirv.resize(glslang_program_SPIRV_get_size(Program));
        glslang_program_SPIRV_get(Program, OutSpirv.data());
        Ok = !OutSpirv.empty();
    }
    if (!Ok && OutLog) {
        *OutLog = Shader ? glslang_shader_get_info_log(Shader) : "glslang_shader_create failed";
        if (Program) *OutLog += glslang_program_get_info_log(Program);
    }
    if (Program) glslang_program_delete(Program);
    if (Shader) glslang_shader_delete(Shader);

    ++CompileCount;
    if (Ok && !Path.empty()) StoreSpirvToDisk(Path, Source.size(), OutSpirv);
    return Ok;
}

void FinalizeGlslangIfNeeded() {
    if (GlslangInitialized.load(std::memory_order_acquire)) {
        glslang_finalize_process();
        GlslangInitialized.store(false, std::memory_order_release);
    }
}

} // namespace Detail

void SetShaderCacheDir(const std::string& Directory) {
    Detail::GlobalCacheDir = Directory;
    if (!Directory.empty()) {
        std::error_code Ignored;
        std::filesystem::create_directories(std::filesystem::path(Directory) / "spirv", Ignored);
    }
}

const std::string& GetShaderCacheDir() {
    return Detail::GlobalCacheDir;
}

bool CompileGlslToSpirv(VkShaderStageFlagBits Stage, const std::string& Source, std::vector<uint32_t>& OutSpirv,
                        std::string* OutLog) {
    const auto Key = Detail::GlobalCacheDir.empty() ? Detail::ShaderModuleKey{} : Detail::MakeModuleKey(Stage, Source);
    return Detail::CompileGlslCached(Stage, Source, Key, OutSpirv, OutLog);
}

uint64_t GetShaderCompileCount() {
    return Detail::CompileCount.load();
}
uint64_t GetShaderDiskHits() {
    return Detail::DiskHitCount.load();
}

uint64_t StableContentHash(const void* Data, size_t Bytes, uint64_t Seed) {
    uint64_t Hash = Seed;
    const uint64_t Length = Bytes;
    for (unsigned I = 0u; I < 8u; ++I) {
        Hash ^= (Length >> (I * 8u)) & 0xFFu;
        Hash *= 0x100000001B3ull;
    }
    const auto* Ptr = static_cast<const uint8_t*>(Data);
    for (size_t I = 0u; I < Bytes; ++I) {
        Hash ^= Ptr[I];
        Hash *= 0x100000001B3ull;
    }
    return Hash;
}

} // namespace SplatPortEngine::Renderer::Vulkan
