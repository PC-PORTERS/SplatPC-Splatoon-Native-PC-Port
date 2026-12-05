#include "ShaderCompiler.hpp"
#include "Log.hpp"

#include <glslang/Include/glslang_c_interface.h>
#include <glslang/Public/resource_limits_c.h>

#include <atomic>
#include <cstring>
#include <mutex>
#include <vector>

namespace SplatPortEngine::Mods::Atmosphere {

static std::atomic<bool> GlslangInitialized{false};
static std::mutex GlslangMutex;

static glslang_stage_t ToGlslangStage(VkShaderStageFlagBits Stage) {
    switch (Stage) {
    case VK_SHADER_STAGE_VERTEX_BIT: return GLSLANG_STAGE_VERTEX;
    case VK_SHADER_STAGE_FRAGMENT_BIT: return GLSLANG_STAGE_FRAGMENT;
    case VK_SHADER_STAGE_COMPUTE_BIT: return GLSLANG_STAGE_COMPUTE;
    default: return GLSLANG_STAGE_VERTEX;
    }
}

VkShaderModule CompileGlslShaderModule(VkDevice Device, VkShaderStageFlagBits Stage, const std::string& Source) {
    if (!Device || Source.empty()) return VK_NULL_HANDLE;

    if (!GlslangInitialized.load(std::memory_order_acquire)) {
        std::lock_guard Lock(GlslangMutex);
        if (!GlslangInitialized.load(std::memory_order_relaxed)) {
            if (!glslang_initialize_process()) {
                LogError("weather", "glslang_initialize_process failed");
                return VK_NULL_HANDLE;
            }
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
    std::vector<uint32_t> Spirv;
    if (Ok) {
        Program = glslang_program_create();
        glslang_program_add_shader(Program, Shader);
        Ok = glslang_program_link(Program, GLSLANG_MSG_SPV_RULES_BIT | GLSLANG_MSG_VULKAN_RULES_BIT) != 0;
    }
    if (Ok) {
        glslang_program_SPIRV_generate(Program, Input.stage);
        Spirv.resize(glslang_program_SPIRV_get_size(Program));
        glslang_program_SPIRV_get(Program, Spirv.data());
        Ok = !Spirv.empty();
    }
    if (!Ok) {
        const char* ShaderLog = Shader ? glslang_shader_get_info_log(Shader) : "glslang_shader_create failed";
        const char* ProgramLog = Program ? glslang_program_get_info_log(Program) : "";
        LogError("weather", "GLSL compile failed: %s %s", ShaderLog ? ShaderLog : "", ProgramLog ? ProgramLog : "");
    }
    if (Program) glslang_program_delete(Program);
    if (Shader) glslang_shader_delete(Shader);
    if (!Ok) return VK_NULL_HANDLE;

    VkShaderModuleCreateInfo ModuleInfo{};
    ModuleInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    ModuleInfo.codeSize = Spirv.size() * sizeof(uint32_t);
    ModuleInfo.pCode = Spirv.data();
    VkShaderModule Module = VK_NULL_HANDLE;
    if (vkCreateShaderModule(Device, &ModuleInfo, nullptr, &Module) != VK_SUCCESS) {
        LogError("weather", "vkCreateShaderModule failed");
        return VK_NULL_HANDLE;
    }
    return Module;
}

void FinalizeShaderCompiler() {
    std::lock_guard Lock(GlslangMutex);
    if (GlslangInitialized.exchange(false, std::memory_order_acq_rel)) {
        glslang_finalize_process();
    }
}

} // namespace SplatPortEngine::Mods::Atmosphere
