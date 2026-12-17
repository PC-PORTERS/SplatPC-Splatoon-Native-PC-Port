#pragma once

// Forward declarations of the restored Vulkan GX2 engine entry points.
//
// Mirrors the pre-rewrite Gx2 render API 1:1 so translation units inside the
// engine can call entry points defined in other engine translation units.
// The Backend implementation layer delegates to these functions.

#include "Backends/Vulkan/Gx2/Gx2Compat.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

// Reuses the public Renderer::Gx2::HostMemoryStats (see Gx2Compat.hpp).

HostMemoryStats QueryHostMemoryStats();

bool SetDisplayResolution(uint32_t Width, uint32_t Height);
void InitRenderer();
void FinishGpuWork();
void ShutdownRenderer();
void StartupWarmup(void (*Progress)(double));
void StartSplashWarmup();
void WaitCacheWrites(uint32_t TimeoutMs = 1000);

void SetColorBuffer(uint32_t CbAddr, uint8_t* Mem, const uint8_t* Descriptor, uint32_t Target);
void SetDepthBuffer(uint32_t DbAddr, uint8_t* Mem, const uint8_t* Descriptor);
void SetTargetChannelMasks(uint32_t Masks);
void SetSpecialState(uint32_t State, bool Enable);

void ClearColor(float R, float G, float B, float A);
void ClearDepthStencil(float Depth, uint8_t Stencil, uint32_t ClearMode);
void ClearBuffers(float R, float G, float B, float A, float Depth, uint8_t Stencil);
void ClearColorBuffer(uint32_t CbAddr, uint8_t* Mem, float R, float G, float B, float A,
                      const uint8_t* Descriptor = nullptr);
void ClearDepthBuffer(uint32_t DbAddr, uint8_t* Mem, float Depth, uint8_t Stencil, uint32_t ClearMode,
                      const uint8_t* Descriptor = nullptr);

void SetViewport(float X, float Y, float W, float H, float NearZ, float FarZ);
void SetScissor(uint32_t X, uint32_t Y, uint32_t W, uint32_t H);
void SetDepthStencilControl(bool DepthTest, bool DepthWrite, uint32_t Gx2Cmp);
void SetPolygonControl(uint32_t FrontFace, bool CullFront, bool CullBack);
void SetBlendControl(bool BlendEnable, uint32_t SrcColor, uint32_t DstColor, uint32_t ColorCombine, uint32_t SrcAlpha,
                     uint32_t DstAlpha, uint32_t AlphaCombine);
void SetColorWrite(bool Enable);
void SetSamplerComparison(uint32_t NativeSlot, bool Compare);
void ApplyRegisters(const RegisterWrite* Writes, size_t Count);
uint32_t GetRegister(uint32_t Index);

void InvalidateTextures(uint32_t Addr, uint32_t Size);
void Invalidate(uint32_t Mode, uint32_t Addr, uint32_t Size);
void UploadTexture(uint32_t TexAddr, uint32_t Slot, uint8_t* Mem, const uint8_t* Descriptor = nullptr);
void BindTexture(uint32_t TexAddr, uint32_t Slot, uint8_t* Mem, const uint8_t* Descriptor = nullptr);

void SaveContextState(uint32_t ContextState);
void RestoreContextState(uint32_t ContextState, uint8_t* Mem);
void CopySurface(const uint8_t* Src, uint32_t SrcMip, uint32_t SrcSlice, const uint8_t* Dst, uint32_t DstMip,
                 uint32_t DstSlice, uint8_t* Mem);

void SetScanFormat(bool Gamepad, uint32_t Format);
void CopyToScanBuffer(uint32_t CbAddr, uint32_t ScanTarget, uint8_t* Mem, const uint8_t* Descriptor = nullptr);
void PresentFrame(void* SdlWindow, bool GamepadMode);
void RequestPhoto();
uint32_t GetScanDrcSourceId();
uint64_t GetCompletedSerial();

void SaveFetchShader(uint32_t FsAddr, uint32_t AttribCount, uint32_t StreamsGuestAddr, uint8_t* Mem);
void SetActiveFetchShader(uint32_t FsAddr);
uint32_t GetActiveFetchShader();
void StoreFetchAttributes(uint32_t Program, const std::vector<R700FetchAttribute>& Attributes);
void StoreFetchAttributes(uint32_t Program, const std::vector<R700FetchAttribute>& Attributes, const uint8_t* Bytes,
                          uint32_t Size);
bool IsFetchProgramCurrent(uint32_t Program, const uint8_t* Bytes, uint32_t Size);
uint32_t GetActiveFetchAttributeCount();
void SetAttribBuffer(uint32_t Slot, uint32_t GuestAddr, uint32_t Size, uint32_t Stride);
void SetVertexShader(uint32_t VsAddr, uint8_t* Mem);
void SetPixelShader(uint32_t PsAddr, uint8_t* Mem);
void SetUniformReg(bool IsPixel, uint32_t Index, uint32_t SrcAddr, uint32_t Count, uint8_t* Mem);
void SetUniformWords(bool IsPixel, uint32_t Index, const uint32_t* Words, uint32_t Count);
uint32_t GetUniformWord(bool IsPixel, uint32_t Index);
void SetUniformBlock(bool IsPixel, uint32_t BlockIndex, uint32_t SrcAddr, uint32_t Size, uint8_t* Mem);

void DrawArrays(uint32_t PrimType, uint32_t Count, uint32_t FirstVertex, uint8_t* Mem, uint32_t Instances = 1,
                uint32_t FirstInstance = 0);
void DrawIndexed(uint32_t PrimType, uint32_t Count, uint32_t IndexType, uint32_t IdxGuestAddr, uint32_t FirstVertex,
                 uint8_t* Mem, uint32_t Instances = 1, uint32_t FirstInstance = 0);

void QueryBegin(uint32_t Type, uint32_t Address, uint8_t* Mem);
void QueryEnd(uint32_t Type, uint32_t Address, uint8_t* Mem);
bool QueryResult(uint32_t Address, uint32_t Output, uint8_t* Mem);
void QueryPoll();
void QueryPollCompleted();
void QueryServiceWaiter();
void ConditionalBegin(uint32_t Type, uint32_t Address, bool NoWait, bool PixelsPass, uint8_t* Mem);
void ConditionalEnd();

void FlushRenderer();
bool FinishRenderer();

// Legacy GLSL post-processors (pattern-based, no-op when patterns are absent).
std::string TransformVulkanIntegerOutputs(const std::string& PixelSource, uint32_t UintMask, uint32_t SintMask);
std::string TransformVulkanCapturePosition(const std::string& Source);
void FlushPendingStreamouts(uint8_t* Mem);

} // namespace SplatPortEngine::Renderer::Backends::Gx2
