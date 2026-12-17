#pragma once

#include "Backends/Vulkan/Gx2/RenderInternal.hpp"

#include <cstdint>
#include <span>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

bool CanAsyncSkipDraw(const RenderState& S);
uint64_t ComputeProgramSourceHash(const char* VsGlsl, const char* PsGlsl,
                                  const std::array<Renderer::Gx2::R700TranslationInfo, 2>& Info, uint32_t Rect,
                                  uint32_t Points, const TranslationSpirvKeys* SpirvKeys);

bool CompileProgramStages(Program& P, bool ParallelPixel);

Program* EnqueueProgramAsync(const RenderState& S, const uint8_t* Mem, const Renderer::Gx2::ShaderProgramInfo& Vs,
                             const Renderer::Gx2::ShaderProgramInfo& Ps,
                             std::span<const Renderer::Gx2::R700FetchAttribute> Attrs, uint32_t Rect, uint32_t Points,
                             const Renderer::Gx2::ShaderProgramKeys& Keys, bool& OutReused);

bool EnsureProgramPixelGlslAsync(uint8_t* Mem, Program& Prog, bool AllowAsync);
void PromoteProgramCompile(Program& Prog);
Program* StoreCachedProgramIfAbsent(uint64_t Key, Program* Prog);
void ShutdownProgramAsync();

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
