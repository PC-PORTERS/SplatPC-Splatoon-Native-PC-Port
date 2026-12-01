#pragma once

// Compatibility shim for the restored Vulkan GX2 engine.
//
// The engine implementation lives in `Backends::Gx2` while the public
// GX2 API it was written against lives in `Renderer::Gx2`. These imports
// re-expose exactly the public names the engine uses but does not define
// itself (helpers, types and nested namespaces). Engine-defined entry points
// are forward-declared separately in `Gx2EngineApi.hpp` and must not be
// imported here.

#include "Backends/Vulkan/Resolution.hpp"
#include "Gx2/AsyncContext.hpp"
#include "Gx2/Attrib.hpp"
#include "Gx2/Detile.hpp"
#include "Gx2/FrameInterp.hpp"
#include "Gx2/Perf.hpp"
#include "Gx2/Pm4State.hpp"
#include "Gx2/R700Types.hpp"
#include "Gx2/R700VulkanInterface.hpp"
#include "Gx2/RenderApi.hpp"
#include "Gx2/ShaderKey.hpp"
#include "Gx2/ShaderKeyCompute.hpp"
#include "Gx2/ShaderProgram.hpp"
#include "Gx2/ShaderTranslator.hpp"
#include "Gx2/Surface.hpp"
#include "Gx2/SurfaceLayout.hpp"
#include "Gx2/TexturePack.hpp"
#include "Gx2/WriteWatch.hpp"

#include <cstdint>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

// Nested namespaces used unqualified by the engine.
namespace FrameInterp = ::SplatPortEngine::Renderer::Gx2::FrameInterp;
namespace SurfaceOffset = ::SplatPortEngine::Renderer::Gx2::SurfaceOffset;
namespace TextureOffset = ::SplatPortEngine::Renderer::Gx2::TextureOffset;
namespace DepthBufferOffset = ::SplatPortEngine::Renderer::Gx2::DepthBufferOffset;
namespace ColorBufferOffset = ::SplatPortEngine::Renderer::Gx2::ColorBufferOffset;
namespace SurfaceFormat = ::SplatPortEngine::Renderer::Gx2::SurfaceFormat;
namespace BlendMode = ::SplatPortEngine::Renderer::Gx2::BlendMode;
namespace TexturePack = ::SplatPortEngine::Renderer::Gx2::TexturePack;
namespace IndexFormat = ::SplatPortEngine::Renderer::Gx2::IndexFormat;
namespace ClearFlag = ::SplatPortEngine::Renderer::Gx2::ClearFlag;

// Public types reused by the engine state and helpers.
using ::SplatPortEngine::Renderer::Gx2::AsyncWork;
using ::SplatPortEngine::Renderer::Gx2::DetileDesc;
using ::SplatPortEngine::Renderer::Gx2::ExactKeyRegisterCount;
using ::SplatPortEngine::Renderer::Gx2::ExactKeyRegisters;
using ::SplatPortEngine::Renderer::Gx2::ExactWordIndex;
using ::SplatPortEngine::Renderer::Gx2::FrameEpoch;
using ::SplatPortEngine::Renderer::Gx2::FrontFaceMode;
using ::SplatPortEngine::Renderer::Gx2::HostMemoryStats;
using ::SplatPortEngine::Renderer::Gx2::LatteRegisterCount;
using ::SplatPortEngine::Renderer::Gx2::PerfBytes;
using ::SplatPortEngine::Renderer::Gx2::PerfScope;
using ::SplatPortEngine::Renderer::Gx2::PerfSlot;
using ::SplatPortEngine::Renderer::Gx2::R700FetchAttribute;
using ::SplatPortEngine::Renderer::Gx2::R700NativeAttribute;
using ::SplatPortEngine::Renderer::Gx2::R700TranslationInfo;
using ::SplatPortEngine::Renderer::Gx2::R700UniformEntry;
using ::SplatPortEngine::Renderer::Gx2::RegisterWrite;
using ::SplatPortEngine::Renderer::Gx2::ShaderProgramInfo;
using ::SplatPortEngine::Renderer::Gx2::ShaderProgramKeys;
using ::SplatPortEngine::Renderer::Gx2::SurfaceDesc;
using ::SplatPortEngine::Renderer::Gx2::SurfaceLayout;
using ::SplatPortEngine::Renderer::Gx2::TranslatorTextureBases;
using ::SplatPortEngine::Renderer::Gx2::WriteRange;
using ::SplatPortEngine::Renderer::Gx2::WriteUntracked;

// Public helpers called by the engine.
using ::SplatPortEngine::Renderer::Gx2::ApplySemanticClear;
using ::SplatPortEngine::Renderer::Gx2::BuildRectGeometryShader;
using ::SplatPortEngine::Renderer::Gx2::CalcSurfaceLayout;
using ::SplatPortEngine::Renderer::Gx2::ComputeShaderKeys;
using ::SplatPortEngine::Renderer::Gx2::CountGpuDraw;
using ::SplatPortEngine::Renderer::Gx2::DetileMip0;
using ::SplatPortEngine::Renderer::Gx2::ExtractShaderRegisters;
using ::SplatPortEngine::Renderer::Gx2::ExtractTextureRegisters;
using ::SplatPortEngine::Renderer::Gx2::GetAsyncWindow;
using ::SplatPortEngine::Renderer::Gx2::GetNativeAttribute;
using ::SplatPortEngine::Renderer::Gx2::ImageCoordinateScale;
using ::SplatPortEngine::Renderer::Gx2::PostAsyncWork;
using ::SplatPortEngine::Renderer::Gx2::ReadShaderProgramInfo;
using ::SplatPortEngine::Renderer::Gx2::RecordPerfBytes;
using ::SplatPortEngine::Renderer::Gx2::ResizeTexels;
using ::SplatPortEngine::Renderer::Gx2::ResolutionScissor;
using ::SplatPortEngine::Renderer::Gx2::ResolutionViewport;
using ::SplatPortEngine::Renderer::Gx2::RetileMip0;
using ::SplatPortEngine::Renderer::Gx2::ScreenTargetExtent;
using ::SplatPortEngine::Renderer::Gx2::SetRenderSyncHooks;
using ::SplatPortEngine::Renderer::Gx2::WriteGeneration;
using ::SplatPortEngine::Renderer::Gx2::WriteGenerations;
using ::SplatPortEngine::Renderer::Gx2::WriteWatchBatchId;

} // namespace SplatPortEngine::Renderer::Backends::Gx2
