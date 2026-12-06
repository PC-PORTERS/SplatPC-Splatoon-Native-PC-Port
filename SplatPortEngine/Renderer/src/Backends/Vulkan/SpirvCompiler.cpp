#include "Backends/Vulkan/SpirvCompiler.hpp"

#include <glslang/Include/glslang_c_interface.h>
#include <glslang/Public/resource_limits_c.h>

#include <atomic>
#include <cstring>
#include <mutex>

namespace SplatPortEngine::Renderer::Vulkan {

namespace Detail {

std::atomic<bool> GlslangReady{false};
std::mutex GlslangLock;

glslang_stage_t ToGlslangStage(VkShaderStageFlagBits Stage) {
    switch (Stage) {
    case VK_SHADER_STAGE_VERTEX_BIT: return GLSLANG_STAGE_VERTEX;
    case VK_SHADER_STAGE_GEOMETRY_BIT: return GLSLANG_STAGE_GEOMETRY;
    case VK_SHADER_STAGE_FRAGMENT_BIT: return GLSLANG_STAGE_FRAGMENT;
    case VK_SHADER_STAGE_COMPUTE_BIT: return GLSLANG_STAGE_COMPUTE;
    default: return GLSLANG_STAGE_VERTEX;
    }
}

bool EnsureGlslang() {
    if (GlslangReady.load(std::memory_order_acquire)) return true;
    std::lock_guard Lock(GlslangLock);
    if (GlslangReady.load(std::memory_order_relaxed)) return true;
    if (!glslang_initialize_process()) return false;
    GlslangReady.store(true, std::memory_order_release);
    return true;
}

} // namespace Detail

SpirvCompileResult CompileGlslToSpirv(VkShaderStageFlagBits Stage, const std::string& Source) {
    SpirvCompileResult Out;
    if (Source.empty() || !Detail::EnsureGlslang()) return Out;

    glslang_input_t Input{};
    Input.language = GLSLANG_SOURCE_GLSL;
    Input.stage = Detail::ToGlslangStage(Stage);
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
        Out.Words.resize(glslang_program_SPIRV_get_size(Program));
        glslang_program_SPIRV_get(Program, Out.Words.data());
        Ok = !Out.Words.empty();
    }
    if (!Ok) {
        Out.Log = Shader ? glslang_shader_get_info_log(Shader) : "glslang_shader_create failed";
        if (Program) Out.Log += glslang_program_get_info_log(Program);
    }
    if (Program) glslang_program_delete(Program);
    if (Shader) glslang_shader_delete(Shader);

    Out.Ok = Ok;
    return Out;
}

void ShutdownSpirvCompiler() {
    std::lock_guard Lock(Detail::GlslangLock);
    if (Detail::GlslangReady.load(std::memory_order_relaxed)) {
        glslang_finalize_process();
        Detail::GlslangReady.store(false, std::memory_order_relaxed);
    }
}

} // namespace SplatPortEngine::Renderer::Vulkan
