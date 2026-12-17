#pragma once

#include "Gx2/ShaderProgram.hpp"
#include "Backends/Vulkan/CompileQueue.hpp"
#include "Backends/Vulkan/VkShader.hpp"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal::LinkerDetail {

struct DemandCompileGuard {
    std::atomic<uint8_t>* State{nullptr};

    ~DemandCompileGuard() {
        if (!State) return;
        if (State->exchange(2u, std::memory_order_acq_rel) == 1u) {
            ::SplatPortEngine::Renderer::Vulkan::AdjustPendingShaderCompileCount(-1);
        }
    }
};

inline void MarkDemandCompile(std::atomic<uint8_t>& State) {
    uint8_t Expected = 0u;
    if (State.compare_exchange_strong(Expected, 1u, std::memory_order_acq_rel)) {
        ::SplatPortEngine::Renderer::Vulkan::AdjustPendingShaderCompileCount(1);
    }
}

std::mutex& LayoutMutex();
std::mutex& LinkerMutex();
std::unordered_map<std::string, std::shared_ptr<ProgramLayouts>>& ProgramLayoutCache();
std::vector<std::unique_ptr<Program>>& OwnedPrograms();
std::unordered_map<uint64_t, Program*>& ProgramsBySource();
std::unordered_map<uint64_t, Program*>& ProgCache();
std::unique_ptr<::SplatPortEngine::Renderer::Vulkan::CompileQueue>& QueueSlot();
uint32_t& NextProgramId();
::SplatPortEngine::Renderer::Vulkan::CompileQueue& GetQueue();
bool CreateProgramLayouts(Program& P);

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal::LinkerDetail
