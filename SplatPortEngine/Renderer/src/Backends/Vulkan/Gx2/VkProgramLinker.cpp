#include "Gx2/ShaderKey.hpp"
#include "Gx2/ShaderProgram.hpp"
#include "MemoryLayout.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Utils.hpp"
#include "Backends/Vulkan/Gx2/VkProgramLinkerDetail.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkShader.hpp"

#include <algorithm>
#include <mutex>
#include <string>
#include <thread>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

namespace LinkerDetail {

std::mutex& LayoutMutex() {
    static std::mutex M;
    return M;
}
std::mutex& LinkerMutex() {
    static std::mutex M;
    return M;
}
std::unordered_map<std::string, std::shared_ptr<ProgramLayouts>>& ProgramLayoutCache() {
    static std::unordered_map<std::string, std::shared_ptr<ProgramLayouts>> M;
    return M;
}
std::vector<std::unique_ptr<Program>>& OwnedPrograms() {
    static std::vector<std::unique_ptr<Program>> V;
    return V;
}
std::unordered_map<uint64_t, Program*>& ProgramsBySource() {
    static std::unordered_map<uint64_t, Program*> M;
    return M;
}
std::unordered_map<uint64_t, Program*>& ProgCache() {
    static std::unordered_map<uint64_t, Program*> M;
    return M;
}
std::unique_ptr<::SplatPortEngine::Renderer::Vulkan::CompileQueue>& QueueSlot() {
    static std::unique_ptr<::SplatPortEngine::Renderer::Vulkan::CompileQueue> Q;
    return Q;
}
uint32_t& NextProgramId() {
    static uint32_t Id = 1;
    return Id;
}
::SplatPortEngine::Renderer::Vulkan::CompileQueue& GetQueue() {
    auto& Queue = QueueSlot();
    if (!Queue)
        Queue = std::make_unique<::SplatPortEngine::Renderer::Vulkan::CompileQueue>(
            std::clamp(std::thread::hardware_concurrency(), 2u, 12u));
    return *Queue;
}

bool CreateProgramLayouts(Program& P) {
    const auto& Caps = ::SplatPortEngine::Renderer::Vulkan::GetCaps();
    P.AttributeSemantics.clear();
    for (unsigned Sem = 0; Sem < P.Info[0].AttributeLocations.size(); ++Sem) {
        if (P.Info[0].AttributeLocations[Sem] >= 0) P.AttributeSemantics.push_back(static_cast<uint8_t>(Sem));
    }

    auto& Bindings = P.Bindings;
    Bindings.clear();
    for (unsigned Stage = 0; Stage < 2; ++Stage) {
        const auto& Vk = P.Info[Stage].Vk;
        const VkShaderStageFlags Flags = (Stage == 0) ? VK_SHADER_STAGE_VERTEX_BIT : VK_SHADER_STAGE_FRAGMENT_BIT;
        P.LiveBanks[Stage] = P.LiveTextures[Stage] = P.TexScaleMask[Stage] = 0;
        for (unsigned B = 0; B < 16; ++B) {
            if (Vk.UniformBufferBindings[B] >= 0) P.LiveBanks[Stage] |= 1u << B;
        }
        for (unsigned T = 0; T < 18; ++T) {
            if (Vk.TextureBindings[T] >= 0) P.LiveTextures[Stage] |= 1u << T;
            if (Vk.OffsetTexScale[T] >= 0) P.TexScaleMask[Stage] |= 1u << T;
        }
        if (Vk.UniformVarsBinding >= 0) {
            Bindings.push_back({uint32_t(Vk.UniformVarsBinding), VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, Flags, nullptr});
        }
        for (unsigned B = 0; B < 16; ++B) {
            if (Vk.UniformBufferBindings[B] >= 0)
                Bindings.push_back(
                    {uint32_t(Vk.UniformBufferBindings[B]), VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, Flags, nullptr});
        }
        for (unsigned T = 0; T < 18; ++T) {
            if (Vk.TextureBindings[T] >= 0)
                Bindings.push_back(
                    {uint32_t(Vk.TextureBindings[T]), VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, Flags, nullptr});
        }
    }

    static const bool NoPushDesc = Utils::GetEnvFlag("SPLAT_NO_PUSH_DESC");
    P.Push = Caps.PushDescriptor && !NoPushDesc && Bindings.size() <= Caps.MaxPushDescriptors;
    P.DynamicUniformBindings.clear();
    P.DynamicOffsetIndex.fill(-1);
    if (!P.Push) {
        for (auto& Binding : Bindings) {
            if (Binding.descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER &&
                P.DynamicUniformBindings.size() < Caps.Limits.maxDescriptorSetUniformBuffersDynamic) {
                Binding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
                P.DynamicUniformBindings.push_back(static_cast<uint8_t>(Binding.binding));
            }
        }
        std::sort(P.DynamicUniformBindings.begin(), P.DynamicUniformBindings.end());
        for (size_t I = 0; I < P.DynamicUniformBindings.size(); ++I) {
            if (P.DynamicUniformBindings[I] < P.DynamicOffsetIndex.size()) {
                P.DynamicOffsetIndex[P.DynamicUniformBindings[I]] = static_cast<int8_t>(I);
            }
        }
    }

    VkDescriptorSetLayoutCreateInfo DsInfo{};
    DsInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    DsInfo.flags = P.Push ? VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR : 0;
    DsInfo.bindingCount = uint32_t(Bindings.size());
    DsInfo.pBindings = Bindings.data();

    auto Ordered = Bindings;
    std::sort(Ordered.begin(), Ordered.end(), [](const auto& A, const auto& B) { return A.binding < B.binding; });
    std::string Key;
    auto Append = [&](const auto& V) { Key.append(reinterpret_cast<const char*>(&V), sizeof(V)); };
    Append(DsInfo.flags);
    Append(DsInfo.bindingCount);
    for (const auto& B : Ordered) {
        Append(B.binding);
        Append(B.descriptorType);
        Append(B.stageFlags);
    }

    std::lock_guard Lock(LayoutMutex());
    if (const auto It = ProgramLayoutCache().find(Key); It != ProgramLayoutCache().end()) {
        P.SharedLayouts = It->second;
        P.SetLayout = It->second->Set;
        P.Layout = It->second->Pipeline;
        return true;
    }

    auto Shared = std::make_shared<ProgramLayouts>();
    Shared->Device = ::SplatPortEngine::Renderer::Vulkan::GetDevice();
    if (vkCreateDescriptorSetLayout(Shared->Device, &DsInfo, nullptr, &Shared->Set) != VK_SUCCESS) return false;
    const VkPushConstantRange PushRange{VK_SHADER_STAGE_VERTEX_BIT, 0, 4};
    VkPipelineLayoutCreateInfo PipeInfo{};
    PipeInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    PipeInfo.setLayoutCount = 1;
    PipeInfo.pSetLayouts = &Shared->Set;
    PipeInfo.pushConstantRangeCount = 1;
    PipeInfo.pPushConstantRanges = &PushRange;
    if (vkCreatePipelineLayout(Shared->Device, &PipeInfo, nullptr, &Shared->Pipeline) != VK_SUCCESS) return false;

    ProgramLayoutCache().emplace(std::move(Key), Shared);
    P.SharedLayouts = std::move(Shared);
    P.SetLayout = P.SharedLayouts->Set;
    P.Layout = P.SharedLayouts->Pipeline;
    return true;
}

} // namespace LinkerDetail

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal

namespace SplatPortEngine::Renderer::Backends::Gx2 {
ProgramLayouts::~ProgramLayouts() {
    if (!Device) return;
    if (Pipeline) vkDestroyPipelineLayout(Device, Pipeline, nullptr);
    if (Set) vkDestroyDescriptorSetLayout(Device, Set, nullptr);
}
} // namespace SplatPortEngine::Renderer::Backends::Gx2
