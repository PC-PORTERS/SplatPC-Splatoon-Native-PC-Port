#pragma once

#include "Gx2/ShaderProgram.hpp"
#include "Vulkan/CompileQueue.hpp"

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace SplatPortEngine::Renderer::Gx2::Internal::LinkerDetail {

std::mutex& LayoutMutex();
std::unordered_map<std::string, std::shared_ptr<ProgramLayouts>>& ProgramLayoutCache();
std::unordered_map<uint64_t, std::unique_ptr<Program>>& ProgramsBySource();
std::unordered_map<uint64_t, Program*>& ProgCache();
std::unique_ptr<Vulkan::CompileQueue>& QueueSlot();
uint32_t& NextProgramId();
Vulkan::CompileQueue& GetQueue();
bool CreateProgramLayouts(Program& P);

} // namespace SplatPortEngine::Renderer::Gx2::Internal::LinkerDetail
