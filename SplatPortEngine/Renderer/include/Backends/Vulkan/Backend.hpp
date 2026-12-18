#pragma once

#include "Gx2/Pm4State.hpp"
#include "Gx2/R700Types.hpp"
#include "Gx2/RenderApi.hpp"

#include <cstdint>
#include <vector>

namespace SplatPortEngine::Renderer::Backends {

class Backend {
public:
    static Renderer::Gx2::HostMemoryStats QueryHostMemoryStats();
    static bool SetDisplayResolution(uint32_t Width, uint32_t Height);
    static void InitRenderer();
    static void FinishGpuWork();
    static void ShutdownRenderer();
    static void StartupWarmup(void (*Progress)(double));
    static void StartSplashWarmup();
    static void WaitCacheWrites(uint32_t TimeoutMs = 1000);

    static void InitDebugUi(void* SdlWindow);
    static void BeginDebugUiFrame();
    static void RenderDebugUi();
    static void ShutdownDebugUi();

    static void Init(uint32_t InitAttribsAddr, uint8_t* Mem);
    static void Shutdown();
    static void ResetGpu(uint32_t Flags);
    static uint32_t GetMainCoreId();
    static void Flush();
    static bool DrawDone();
    static bool IsVideoOutReady();
    static void PrintGPUStatus();
    static void LogSetMisc(uint32_t Param, uint32_t Value);
    static void SetVerifyCallback(uint32_t CallbackAddr, uint8_t* Mem);
    static void SetVerifyLevel(uint32_t Level);
    static void SetDebugMode(uint32_t Mode);
    static void SetDefaultAllocator(uint32_t AllocatorAddr, uint8_t* Mem);
    static uint32_t GetDefaultAllocator(uint8_t* Mem);
    static void NotifyMemAlloc(uint32_t Addr, uint32_t Size, uint8_t* Mem);
    static void NotifyMemFree(uint32_t Addr, uint32_t Size, uint8_t* Mem);
    static uint32_t AllocateTilingApertureEx(uint32_t Size, uint8_t* Mem);
    static void FreeTilingAperture(uint32_t Aperture);
    static uint64_t GetGPUSystemClock();
    static uint64_t CpuTimeToGpuTime(uint64_t CpuTime);
    static uint64_t GpuTimeToCpuTime(uint64_t GpuTime);
    static uint64_t GetLastSubmittedTimeStamp();
    static uint64_t GetRetiredTimeStamp();
    static void SubmitUserTimeStamp(uint64_t TimeStamp);
    static uint64_t SampleTopGpuCycle();
    static uint64_t SampleBottomGpuCycle();
    static void WaitTimeStamp(uint64_t TimeStamp);
    static uint32_t GetGpuTimeout();
    static void SetGpuTimeout(uint32_t TimeoutMs);
    static uint32_t GetMiscParam(uint32_t Param, uint8_t* Mem);
    static void SetMiscParam(uint32_t Param, uint32_t Value, uint8_t* Mem);
    static void SetInterruptCountLimit(uint32_t Limit);
    static void SetSemaphore(uint32_t SemaphoreAddr, uint8_t* Mem);
    static void SetGpuFence(uint32_t FenceAddr, uint8_t* Mem);
    static void InsertGpuTask(uint32_t TaskAddr, uint8_t* Mem);
    static void BeginGpuTask(uint32_t TaskAddr, uint8_t* Mem);
    static void EndGpuTask(uint32_t TaskAddr, uint8_t* Mem);

    static void CalcSurfaceSizeAndAlignment(uint32_t SurfaceAddr, uint8_t* Mem);
    static void CalcColorBufferAuxInfo(uint32_t ColorBufferAddr, uint8_t* Mem, uint32_t* OutSize,
                                       uint32_t* OutAlignment);
    static void CalcDepthBufferHizInfo(uint32_t DepthBufferAddr, uint8_t* Mem, uint32_t* OutSize,
                                       uint32_t* OutAlignment);
    static void CalcDrcSize(uint32_t RenderMode, uint32_t SurfaceFormat, uint32_t BufferingMode, uint32_t* OutSize,
                            uint32_t* OutUnknown);
    static void CalcTvSize(uint32_t RenderMode, uint32_t SurfaceFormat, uint32_t BufferingMode, uint32_t* OutSize,
                           uint32_t* OutUnknown);
    static bool CheckSurfaceUseVsFormat(uint32_t SurfaceAddr, uint32_t Format, uint8_t* Mem);
    static bool SurfaceIsCompressed(uint32_t SurfaceAddr, uint8_t* Mem);
    static uint32_t GetSurfaceFormatBits(uint32_t Format);
    static uint32_t GetSurfaceMipPitch(uint32_t SurfaceAddr, uint32_t Mip, uint8_t* Mem);
    static uint32_t GetSurfaceMipSliceSize(uint32_t SurfaceAddr, uint32_t Mip, uint32_t Slice, uint8_t* Mem);
    static uint32_t GetSurfaceSwizzle(uint32_t SurfaceAddr, uint8_t* Mem);
    static void SetSurfaceSwizzle(uint32_t SurfaceAddr, uint32_t Swizzle, uint8_t* Mem);
    static uint32_t GetSurfaceSwizzleOffset(uint32_t SurfaceAddr, uint8_t* Mem);
    static void SetColorBuffer(uint32_t CbAddr, uint8_t* Mem, const uint8_t* Descriptor, uint32_t Target);
    static void SetDepthBuffer(uint32_t DbAddr, uint8_t* Mem, const uint8_t* Descriptor);
    static void InitColorBufferRegs(uint32_t ColorBufferAddr, uint8_t* Mem);
    static void InitDepthBufferRegs(uint32_t DepthBufferAddr, uint8_t* Mem);
    static void InitDepthBufferHizEnable(uint32_t DepthBufferAddr, bool Enable, uint8_t* Mem);
    static void InitDepthBufferRangeBase(uint32_t DepthBufferAddr, uint32_t Base, uint8_t* Mem);
    static void CopySurface(const uint8_t* Src, uint32_t SrcMip, uint32_t SrcSlice, const uint8_t* Dst, uint32_t DstMip,
                            uint32_t DstSlice, uint8_t* Mem);
    static void CopySurfaceEx(uint32_t SrcAddr, uint32_t SrcMip, uint32_t SrcSlice, uint32_t DstAddr, uint32_t DstMip,
                              uint32_t DstSlice, uint8_t* Mem);
    static void ConvertDepthBufferToTextureSurface(uint32_t DepthBufferAddr, uint32_t TextureAddr, uint8_t* Mem);
    static void ExpandAaColorBuffer(uint32_t ColorBufferAddr, uint8_t* Mem);
    static void ExpandDepthBuffer(uint32_t DepthBufferAddr, uint8_t* Mem);
    static void ResolveAaColorBuffer(uint32_t ColorBufferAddr, uint8_t* Mem);
    static void SaveContextState(uint32_t ContextState);
    static void RestoreContextState(uint32_t ContextState, uint8_t* Mem);
    static void SetContextState(uint32_t ContextStateAddr, uint8_t* Mem);
    static void SetupContextStateEx(uint32_t ContextStateAddr, uint8_t* Mem);
    static uint32_t GetContextStateDisplayList(uint32_t ContextStateAddr, uint8_t* Mem);
    static void SetDefaultState();

    static void ClearColor(float R, float G, float B, float A);
    static void ClearDepthStencilEx(float Depth, uint8_t Stencil, uint32_t ClearMode);
    static void ClearBuffersEx(uint32_t ColorBufferAddr, uint32_t DepthBufferAddr, uint8_t* Mem);
    static void ClearColorBuffer(uint32_t CbAddr, uint8_t* Mem, float R, float G, float B, float A,
                                 const uint8_t* Descriptor = nullptr);
    static void ClearDepthBuffer(uint32_t DbAddr, uint8_t* Mem, float Depth, uint8_t Stencil, uint32_t ClearMode,
                                 const uint8_t* Descriptor = nullptr);
    static void ClearBuffers(float R, float G, float B, float A, float Depth, uint8_t Stencil);
    static void SetClearDepth(float Depth);
    static void SetClearDepthStencil(float Depth, uint8_t Stencil);
    static void SetClearStencil(uint8_t Stencil);

    static void SetViewport(float X, float Y, float W, float H, float NearZ, float FarZ);
    static void SetScissor(uint32_t X, uint32_t Y, uint32_t W, uint32_t H);
    static void SetDepthStencilControl(bool DepthTest, bool DepthWrite, uint32_t Gx2Cmp);
    static void SetPolygonControl(uint32_t FrontFace, bool CullFront, bool CullBack);
    static void SetBlendControl(bool BlendEnable, uint32_t SrcColor, uint32_t DstColor, uint32_t ColorCombine,
                                uint32_t SrcAlpha, uint32_t DstAlpha, uint32_t AlphaCombine);
    static void SetColorWrite(bool Enable);
    static void SetColorControl(uint32_t Target, uint32_t Mode);
    static void SetTargetChannelMasks(uint32_t Masks);
    static void SetSpecialState(uint32_t State, bool Enable);
    static void SetCullOnlyControl(uint32_t Mode);
    static void SetDepthOnlyControl(bool Enable);
    static void SetPolygonOffset(float Factor, float Units);
    static void SetLineWidth(float Width);
    static void SetPointSize(float Size);
    static void SetPointLimits(float MinSize, float MaxSize);
    static void SetStencilMask(uint8_t FrontMask, uint8_t BackMask);
    static void SetRasterizerClipControl(bool ClipHalfZ, bool RasterizeHalfZ);
    static void SetRasterizerClipControlEx(bool ClipHalfZ, bool RasterizeHalfZ, uint32_t Extra);
    static void SetRasterizerClipControlHalfZ(bool Enable);
    static void SetPrimitiveRestartIndex(uint32_t Index);
    static void SetMaxTessellationLevel(float Level);
    static void SetMinTessellationLevel(float Level);
    static void SetTessellation(uint32_t Mode);
    static void SetAaMask(uint8_t UpperLeft, uint8_t UpperRight, uint8_t LowerLeft, uint8_t LowerRight);
    static void SetAaMode(uint32_t Mode);
    static void SetAaModeEx(uint32_t Mode, uint32_t Extra);
    static void SetAlphaToMask(bool Enable);
    static void SetAlphaTest(bool Enable, uint32_t Func, float Ref);
    static void SetSamplerComparison(uint32_t NativeSlot, bool Compare);
    static void ApplyRegisters(const Renderer::Gx2::RegisterWrite* Writes, size_t Count);
    static uint32_t GetRegister(uint32_t Index);

    static void InitAaMaskReg(uint32_t RegAddr, uint8_t UpperLeft, uint8_t UpperRight, uint8_t LowerLeft,
                              uint8_t LowerRight, uint8_t* Mem);
    static void GetAaMaskReg(uint32_t RegAddr, uint8_t* Mem);
    static void SetAaMaskReg(uint32_t RegAddr, uint8_t* Mem);
    static void InitAlphaTestReg(uint32_t RegAddr, bool Enable, uint32_t Func, float Ref, uint8_t* Mem);
    static void GetAlphaTestReg(uint32_t RegAddr, uint8_t* Mem);
    static void SetAlphaTestReg(uint32_t RegAddr, uint8_t* Mem);
    static void InitAlphaToMaskReg(uint32_t RegAddr, bool Enable, uint8_t* Mem);
    static void GetAlphaToMaskReg(uint32_t RegAddr, uint8_t* Mem);
    static void SetAlphaToMaskReg(uint32_t RegAddr, uint8_t* Mem);
    static void InitBlendConstantColorReg(uint32_t RegAddr, float R, float G, float B, float A, uint8_t* Mem);
    static void GetBlendConstantColorReg(uint32_t RegAddr, uint8_t* Mem);
    static void SetBlendConstantColorReg(uint32_t RegAddr, uint8_t* Mem);
    static void SetBlendConstantColor(float R, float G, float B, float A);
    static void InitBlendControlReg(uint32_t RegAddr, uint32_t Target, uint32_t SrcColor, uint32_t DstColor,
                                    uint32_t ColorCombine, uint32_t SrcAlpha, uint32_t DstAlpha, uint32_t AlphaCombine,
                                    uint8_t* Mem);
    static void GetBlendControlReg(uint32_t RegAddr, uint8_t* Mem);
    static void SetBlendControlReg(uint32_t RegAddr, uint8_t* Mem);
    static void InitColorControlReg(uint32_t RegAddr, uint32_t Target, uint32_t Mode, uint8_t* Mem);
    static void GetColorControlReg(uint32_t RegAddr, uint8_t* Mem);
    static void SetColorControlReg(uint32_t RegAddr, uint8_t* Mem);
    static void InitDepthStencilControlReg(uint32_t RegAddr, bool DepthTest, bool DepthWrite, uint32_t Func,
                                           uint8_t* Mem);
    static void GetDepthStencilControlReg(uint32_t RegAddr, uint8_t* Mem);
    static void SetDepthStencilControlReg(uint32_t RegAddr, uint8_t* Mem);
    static void InitLineWidthReg(uint32_t RegAddr, float Width, uint8_t* Mem);
    static void GetLineWidthReg(uint32_t RegAddr, uint8_t* Mem);
    static void SetLineWidthReg(uint32_t RegAddr, uint8_t* Mem);
    static void InitPointLimitsReg(uint32_t RegAddr, float MinSize, float MaxSize, uint8_t* Mem);
    static void GetPointLimitsReg(uint32_t RegAddr, uint8_t* Mem);
    static void SetPointLimitsReg(uint32_t RegAddr, uint8_t* Mem);
    static void InitPointSizeReg(uint32_t RegAddr, float Size, uint8_t* Mem);
    static void GetPointSizeReg(uint32_t RegAddr, uint8_t* Mem);
    static void SetPointSizeReg(uint32_t RegAddr, uint8_t* Mem);
    static void InitPolygonControlReg(uint32_t RegAddr, uint32_t FrontFace, bool CullFront, bool CullBack,
                                      uint8_t* Mem);
    static void GetPolygonControlReg(uint32_t RegAddr, uint8_t* Mem);
    static void SetPolygonControlReg(uint32_t RegAddr, uint8_t* Mem);
    static void InitPolygonOffsetReg(uint32_t RegAddr, float Factor, float Units, uint8_t* Mem);
    static void GetPolygonOffsetReg(uint32_t RegAddr, uint8_t* Mem);
    static void SetPolygonOffsetReg(uint32_t RegAddr, uint8_t* Mem);
    static void InitScissorReg(uint32_t RegAddr, uint32_t X, uint32_t Y, uint32_t W, uint32_t H, uint8_t* Mem);
    static void GetScissorReg(uint32_t RegAddr, uint8_t* Mem);
    static void SetScissorReg(uint32_t RegAddr, uint8_t* Mem);
    static void InitStencilMaskReg(uint32_t RegAddr, uint8_t FrontMask, uint8_t BackMask, uint8_t* Mem);
    static void GetStencilMaskReg(uint32_t RegAddr, uint8_t* Mem);
    static void SetStencilMaskReg(uint32_t RegAddr, uint8_t* Mem);
    static void InitTargetChannelMasksReg(uint32_t RegAddr, uint32_t Masks, uint8_t* Mem);
    static void GetTargetChannelMasksReg(uint32_t RegAddr, uint8_t* Mem);
    static void SetTargetChannelMasksReg(uint32_t RegAddr, uint8_t* Mem);
    static void InitViewportReg(uint32_t RegAddr, float X, float Y, float W, float H, float NearZ, float FarZ,
                                uint8_t* Mem);
    static void GetViewportReg(uint32_t RegAddr, uint8_t* Mem);
    static void SetViewportReg(uint32_t RegAddr, uint8_t* Mem);
    static uint32_t GetAttribFormatBits(uint32_t Format);

    static void InvalidateTextures(uint32_t Addr, uint32_t Size);
    static void UploadTexture(uint32_t TexAddr, uint32_t Slot, uint8_t* Mem, const uint8_t* Descriptor = nullptr);
    static void BindTexture(uint32_t TexAddr, uint32_t Slot, uint8_t* Mem, const uint8_t* Descriptor = nullptr);
    static void Invalidate(uint32_t Type, uint32_t BufferAddr, uint32_t Size, uint8_t* Mem);
    static void SetPixelTexture(uint32_t TexAddr, uint32_t Unit, uint8_t* Mem, const uint8_t* Descriptor = nullptr);
    static void SetVertexTexture(uint32_t TexAddr, uint32_t Unit, uint8_t* Mem, const uint8_t* Descriptor = nullptr);
    static void SetGeometryTexture(uint32_t TexAddr, uint32_t Unit, uint8_t* Mem, const uint8_t* Descriptor = nullptr);
    static void SetComputeTexture(uint32_t TexAddr, uint32_t Unit, uint8_t* Mem, const uint8_t* Descriptor = nullptr);
    static void SetPixelSampler(uint32_t Unit, uint32_t SamplerAddr, uint8_t* Mem);
    static void SetVertexSampler(uint32_t Unit, uint32_t SamplerAddr, uint8_t* Mem);
    static void SetGeometrySampler(uint32_t Unit, uint32_t SamplerAddr, uint8_t* Mem);
    static void SetComputeSampler(uint32_t Unit, uint32_t SamplerAddr, uint8_t* Mem);
    static void SetPixelSamplerBorderColor(uint32_t Unit, uint32_t ColorAddr, uint8_t* Mem);
    static void SetVertexSamplerBorderColor(uint32_t Unit, uint32_t ColorAddr, uint8_t* Mem);
    static void SetGeometrySamplerBorderColor(uint32_t Unit, uint32_t ColorAddr, uint8_t* Mem);
    static void SetComputeSamplerBorderColor(uint32_t Unit, uint32_t ColorAddr, uint8_t* Mem);
    static void InitSampler(uint32_t SamplerAddr, uint8_t* Mem);
    static void InitSamplerBorderType(uint32_t SamplerAddr, uint32_t BorderType, uint8_t* Mem);
    static void InitSamplerClamping(uint32_t SamplerAddr, uint32_t ClampX, uint32_t ClampY, uint32_t ClampZ,
                                    uint8_t* Mem);
    static void InitSamplerDepthCompare(uint32_t SamplerAddr, uint32_t Func, uint8_t* Mem);
    static void InitSamplerFilterAdjust(uint32_t SamplerAddr, uint32_t Filter, uint8_t* Mem);
    static void InitSamplerLod(uint32_t SamplerAddr, float MinLod, float MaxLod, uint8_t* Mem);
    static void InitSamplerLodAdjust(uint32_t SamplerAddr, float LodBias, uint8_t* Mem);
    static void InitSamplerRoundingMode(uint32_t SamplerAddr, uint32_t Mode, uint8_t* Mem);
    static void InitSamplerXyFilter(uint32_t SamplerAddr, uint32_t MagFilter, uint32_t MinFilter, uint8_t* Mem);
    static void InitSamplerZmFilter(uint32_t SamplerAddr, uint32_t ZFilter, uint32_t MipFilter, uint8_t* Mem);
    static void InitTextureRegs(uint32_t TextureAddr, uint8_t* Mem);

    static void SaveFetchShader(uint32_t FsAddr, uint32_t AttribCount, uint32_t StreamsGuestAddr, uint8_t* Mem);
    static void SetActiveFetchShader(uint32_t FsAddr);
    static uint32_t GetActiveFetchShader();
    static void StoreFetchAttributes(uint32_t Program,
                                     const std::vector<Renderer::Gx2::R700FetchAttribute>& Attributes);
    static void StoreFetchAttributes(uint32_t Program, const std::vector<Renderer::Gx2::R700FetchAttribute>& Attributes,
                                     const uint8_t* Bytes, uint32_t Size);
    static bool IsFetchProgramCurrent(uint32_t Program, const uint8_t* Bytes, uint32_t Size);
    static uint32_t GetActiveFetchAttributeCount();
    static void SetFetchShader(uint32_t FetchShaderAddr, uint8_t* Mem);
    static void InitFetchShaderEx(uint32_t FetchShaderAddr, uint32_t BufferAddr, uint32_t AttribCount,
                                  uint32_t AttribsAddr, uint32_t Type, uint32_t TessMode, uint8_t* Mem);
    static uint32_t CalcFetchShaderSizeEx(uint32_t AttribCount, uint32_t Type, uint32_t TessMode);
    static void SetAttribBuffer(uint32_t Slot, uint32_t GuestAddr, uint32_t Size, uint32_t Stride);
    static void SetVertexShader(uint32_t VsAddr, uint8_t* Mem);
    static void SetPixelShader(uint32_t PsAddr, uint8_t* Mem);
    static void SetGeometryShader(uint32_t GsAddr, uint8_t* Mem);
    static void SetComputeShader(uint32_t CsAddr, uint8_t* Mem);
    static void SetVertexUniformReg(uint32_t Offset, uint32_t Count, uint32_t ValuesAddr, uint8_t* Mem);
    static void SetPixelUniformReg(uint32_t Offset, uint32_t Count, uint32_t ValuesAddr, uint8_t* Mem);
    static void SetUniformReg(bool IsPixel, uint32_t Index, uint32_t SrcAddr, uint32_t Count, uint8_t* Mem);
    static void SetUniformWords(bool IsPixel, uint32_t Index, const uint32_t* Words, uint32_t Count);
    static uint32_t GetUniformWord(bool IsPixel, uint32_t Index);
    static void SetVertexUniformBlock(uint32_t BlockIndex, uint32_t SrcAddr, uint32_t Size, uint8_t* Mem);
    static void SetPixelUniformBlock(uint32_t BlockIndex, uint32_t SrcAddr, uint32_t Size, uint8_t* Mem);
    static void SetGeometryUniformBlock(uint32_t BlockIndex, uint32_t SrcAddr, uint32_t Size, uint8_t* Mem);
    static void SetComputeUniformBlock(uint32_t BlockIndex, uint32_t SrcAddr, uint32_t Size, uint8_t* Mem);
    static void SetUniformBlock(bool IsPixel, uint32_t BlockIndex, uint32_t SrcAddr, uint32_t Size, uint8_t* Mem);
    static void SetGeometryShaderInputRingBuffer(uint32_t BufferAddr, uint32_t Size, uint8_t* Mem);
    static void SetGeometryShaderOutputRingBuffer(uint32_t BufferAddr, uint32_t Size, uint8_t* Mem);
    static uint32_t CalcGeometryShaderInputRingBufferSize(uint32_t RingItemSize);
    static uint32_t CalcGeometryShaderOutputRingBufferSize(uint32_t RingItemSize);
    static void SetShaderModeEx(uint32_t Mode);
    static void SetShaderExportBuffer(uint32_t BufferAddr, uint32_t Size, uint8_t* Mem);
    static void SetStreamOutBuffer(uint32_t Index, uint32_t BufferAddr, uint32_t Size, uint8_t* Mem);
    static void SetStreamOutContext(uint32_t ContextAddr, uint8_t* Mem);
    static void SetStreamOutEnable(bool Enable);
    static void SaveStreamOutContext(uint32_t ContextAddr, uint8_t* Mem);
    static uint32_t GetVertexShaderGprs(uint32_t ShaderAddr, uint8_t* Mem);
    static uint32_t GetVertexShaderStackEntries(uint32_t ShaderAddr, uint8_t* Mem);
    static uint32_t GetPixelShaderGprs(uint32_t ShaderAddr, uint8_t* Mem);
    static uint32_t GetPixelShaderStackEntries(uint32_t ShaderAddr, uint8_t* Mem);
    static uint32_t GetGeometryShaderGprs(uint32_t ShaderAddr, uint8_t* Mem);
    static uint32_t GetGeometryShaderStackEntries(uint32_t ShaderAddr, uint8_t* Mem);
    static void SetHiStencilInfo(uint32_t InfoAddr, uint8_t* Mem);
    static void InitHiStencilInfoRegs(uint32_t InfoAddr, uint8_t* Mem);

    static void DrawArrays(uint32_t PrimType, uint32_t Count, uint32_t FirstVertex, uint8_t* Mem,
                           uint32_t Instances = 1, uint32_t FirstInstance = 0);
    static void DrawIndexed(uint32_t PrimType, uint32_t Count, uint32_t IndexType, uint32_t IdxGuestAddr,
                            uint32_t FirstVertex, uint8_t* Mem, uint32_t Instances = 1, uint32_t FirstInstance = 0);
    static void DrawEx(uint32_t Mode, uint32_t Count, uint32_t Offset, uint32_t Instances, uint8_t* Mem);
    static void DrawEx2(uint32_t Mode, uint32_t Count, uint32_t Offset, uint32_t Instances, uint32_t BaseInstance,
                        uint8_t* Mem);
    static void DrawIndexedEx(uint32_t Mode, uint32_t Count, uint32_t IndexType, uint32_t IndicesAddr, uint32_t Offset,
                              uint32_t Instances, uint8_t* Mem);
    static void DrawIndexedEx2(uint32_t Mode, uint32_t Count, uint32_t IndexType, uint32_t IndicesAddr, uint32_t Offset,
                               uint32_t Instances, uint32_t BaseInstance, uint8_t* Mem);
    static void DrawIndexedImmediateEx(uint32_t Mode, uint32_t Count, uint32_t IndexType, const uint32_t* Indices,
                                       uint32_t Offset, uint32_t Instances);
    static void DrawStreamOut();
    static void DispatchCompute(uint32_t GroupCountX, uint32_t GroupCountY, uint32_t GroupCountZ);
    static void RDrawIndexed(uint32_t Mode, uint32_t Count, uint32_t IndexType, uint32_t BufferAddr, uint32_t Offset,
                             uint8_t* Mem);
    static void RDrawIndexedImmediate(uint32_t Mode, uint32_t Count, uint32_t IndexType, const uint32_t* Indices,
                                      uint32_t Offset);
    static void FlushPendingStreamouts(uint8_t* Mem);

    static void SetScanFormat(bool Gamepad, uint32_t Format);
    static void CopyColorBufferToScanBuffer(uint32_t CbAddr, uint32_t ScanTarget, uint8_t* Mem,
                                            const uint8_t* Descriptor = nullptr);
    static void CopyToScanBuffer(uint32_t CbAddr, uint32_t ScanTarget, uint8_t* Mem,
                                 const uint8_t* Descriptor = nullptr);
    static void PresentFrame(void* SdlWindow, bool GamepadMode);
    static void RequestPhoto();
    static uint32_t GetScanDrcSourceId();
    static uint64_t GetCompletedSerial();
    static void SwapScanBuffers();
    static void WaitForFlip();
    static void WaitForFreeScanBuffer();
    static void WaitForVsync();
    static void SetTvBuffer(uint32_t BufferAddr, uint32_t Size, uint32_t RenderMode, uint32_t SurfaceFormat,
                            uint32_t BufferingMode, uint8_t* Mem);
    static void SetDrcBuffer(uint32_t BufferAddr, uint32_t Size, uint32_t RenderMode, uint32_t SurfaceFormat,
                             uint32_t BufferingMode, uint8_t* Mem);
    static void SetTvEnable(bool Enable);
    static void SetDrcEnable(bool Enable);
    static void SetTvScale(uint32_t X, uint32_t Y);
    static void SetDrcScale(uint32_t X, uint32_t Y);
    static void SetTvGamma(float Gamma);
    static void SetDrcGamma(float Gamma);
    static float GetTvGamma();
    static float GetDrcGamma();
    static void GetTvGammaEx(uint32_t GammaAddr, uint8_t* Mem);
    static void GetDrcGammaEx(uint32_t GammaAddr, uint8_t* Mem);
    static uint32_t GetSystemTvAspectRatio();
    static uint32_t GetSystemTvScanMode();
    static uint32_t GetSystemDrcMode();
    static uint32_t GetSystemDrcScanMode();
    static uint32_t GetSystemTvStereoDisplayCapability();
    static void SetTvStereoMode(uint32_t Mode);
    static void SetVideoEncodingHint(uint32_t Hint);
    static void SetSwapInterval(uint32_t Interval);
    static uint32_t GetSwapInterval();
    static uint32_t GetSwapStatus();
    static void SetDrcConnectCallback(uint32_t Slot, uint32_t CallbackAddr, uint8_t* Mem);
    static void MarkScanBufferCopied(uint32_t ScanTarget);
    static void ProtectLastFrame(bool Protect);
    static void GetLastFrame(uint32_t FrameAddr, uint8_t* Mem);
    static void GetLastFrameGamma(float* OutGamma);
    static uint32_t GetCurrentScanBuffer(uint32_t Target);
    static void GetDrcVerticalInfo(uint32_t InfoAddr, uint8_t* Mem);

    static bool BeginDisplayListEx(uint32_t BufferAddr, uint32_t Size, uint8_t* Mem);
    static bool EndDisplayList(uint32_t ListAddr, uint32_t Size, uint8_t* Mem);
    static void CallDisplayList(uint32_t ListAddr, uint32_t Size, uint8_t* Mem);
    static void DirectCallDisplayList(uint32_t ListAddr, uint32_t Size, uint8_t* Mem);
    static void CopyDisplayList(uint32_t ListAddr, uint32_t Size, uint8_t* Mem);
    static void PatchDisplayList(uint32_t ListAddr, uint32_t Size, uint8_t* Mem);
    static uint32_t GetCurrentDisplayList(uint8_t* Mem);
    static uint32_t GetDisplayListWriteStatus();
    static bool RBeginDisplayListEx(uint32_t BufferAddr, uint32_t Size, uint8_t* Mem);
    static bool REndDisplayList(uint32_t ListAddr, uint32_t Size, uint8_t* Mem);
    static void RCallDisplayList(uint32_t ListAddr, uint32_t Size, uint8_t* Mem);
    static void RDirectCallDisplayList(uint32_t ListAddr, uint32_t Size, uint8_t* Mem);

    static void QueryBegin(uint32_t Type, uint32_t Address, uint8_t* Mem);
    static void QueryEnd(uint32_t Type, uint32_t Address, uint8_t* Mem);
    static bool QueryGetOcclusionResult(uint32_t Address, uint32_t Output, uint8_t* Mem);
    static bool QueryResult(uint32_t Address, uint32_t Output, uint8_t* Mem);
    static void QueryPoll();
    static void QueryPollCompleted();
    static void QueryServiceWaiter();
    static void QueryBeginConditionalRender(uint32_t Type, uint32_t Address, bool NoWait, bool PixelsPass,
                                            uint8_t* Mem);
    static void QueryEndConditionalRender();
    static void ConditionalBegin(uint32_t Type, uint32_t Address, bool NoWait, bool PixelsPass, uint8_t* Mem);
    static void ConditionalEnd();
    static bool QueryGetStreamOutStatsResult(uint32_t Address, uint32_t Output, uint8_t* Mem);

    static void PerfInit(uint32_t InfoAddr, uint8_t* Mem);
    static void PerfFree();
    static void PerfFrameStart();
    static void PerfFrameEnd();
    static void PerfPassStart(uint32_t Pass);
    static void PerfPassEnd(uint32_t Pass);
    static void PerfTagStart(uint32_t TagId);
    static void PerfTagEnd(uint32_t TagId);
    static void PerfTagEnable(uint32_t TagId);
    static void PerfTagEnableAll();
    static void PerfTagDisableAll();
    static bool PerfTagIsEnabled(uint32_t TagId);
    static void PerfPrintFrameResults();
    static void PerfPrintTagResults();
    static void PerfMetricsClear();
    static uint32_t PerfGetCollectionMethod();
    static void PerfSetCollectionMethod(uint32_t Method);
    static uint32_t PerfGetNumPasses();
    static bool PerfGetPassCoherEnable();
    static void PerfSetPassCoherEnable(bool Enable);
    static bool PerfGetResultByFrame(uint32_t ResultAddr, uint8_t* Mem);
    static bool PerfGetResultByTagId(uint32_t TagId, uint32_t ResultAddr, uint8_t* Mem);
    static bool PerfGetResultByTagSequence(uint32_t Sequence, uint32_t ResultAddr, uint8_t* Mem);
    static void PerfMetricEnable(uint32_t Metric);
    static bool PerfMetricGetEnabled(uint32_t Metric);
    static bool PerfMetricIsEnabled(uint32_t Metric);
    static void InitPerfMetric(uint32_t MetricAddr, uint8_t* Mem);
    static float GetPerfMetricF32(uint32_t Metric);
    static uint64_t GetPerfMetricU64(uint32_t Metric);
    static uint32_t GetPerfMetricType(uint32_t Metric);
    static void SampleCounters(uint32_t CountersAddr, uint8_t* Mem);
    static void SampleCountersEx(uint32_t CountersAddr, uint8_t* Mem);
    static void StartCounters();
    static void StopCounters();
    static void ResetCounters();
    static void ResetCounterInfo(uint32_t InfoAddr, uint8_t* Mem);
    static void InitCounterInfo(uint32_t InfoAddr, uint8_t* Mem);
    static void SetCounterInfo(uint32_t InfoAddr, uint8_t* Mem);
    static bool GetCounterResult(uint32_t CounterAddr, uint8_t* Mem);
    static bool GetCounterResultEx(uint32_t CounterAddr, uint8_t* Mem);
    static uint32_t GetCounterResultSize(uint32_t Counter);
    static uint32_t GetCounterSetting(uint32_t Counter);

    static void DebugCaptureStart(uint32_t CaptureAddr, uint8_t* Mem);
    static void DebugCaptureEnd();
    static void DebugCaptureFrame(uint32_t FrameAddr, uint8_t* Mem);
    static void DebugCaptureFrames(uint32_t FramesAddr, uint32_t Count, uint8_t* Mem);
    static void DebugTagUserString(const char* Tag);
    static void TempDumpGpuResourceContext(uint32_t ContextAddr, uint8_t* Mem);
    static void TempDumpResources();
    static uint32_t TempGetGpuVersion();
    static uint32_t TempGetNonUserMemoryResourceCount();
    static uint32_t TempGetResourceCount();
    static uint32_t UdaGetLastAlert();
    static void UdaResetAlertFireCount();
    static void UdaSetAlertEnable(bool Enable);
    static void UdaSetAlertLevel(uint32_t Level);

    static bool RBufferExists(uint32_t BufferAddr, uint8_t* Mem);
    static bool RSurfaceExists(uint32_t SurfaceAddr, uint8_t* Mem);
    static uint32_t RCreateBuffer(uint32_t Size, uint32_t Flags, uint8_t* Mem);
    static uint32_t RCreateBufferUserMemory(uint32_t PtrAddr, uint32_t Size, uint8_t* Mem);
    static uint32_t RCreateSurface(uint32_t SurfaceAddr, uint8_t* Mem);
    static uint32_t RCreateSurfaceUserMemory(uint32_t SurfaceAddr, uint8_t* Mem);
    static void RDestroyBufferEx(uint32_t BufferAddr, uint8_t* Mem);
    static void RDestroySurfaceEx(uint32_t SurfaceAddr, uint8_t* Mem);
    static uint32_t RGetBufferAlignment(uint32_t BufferAddr, uint8_t* Mem);
    static uint32_t RGetBufferAllocationSize(uint32_t BufferAddr, uint8_t* Mem);
    static uint32_t RGetBufferGuardBandSize(uint32_t BufferAddr, uint8_t* Mem);
    static void RGetBufferName(uint32_t BufferAddr, uint32_t NameAddr, uint8_t* Mem);
    static void RSetBufferName(uint32_t BufferAddr, uint32_t NameAddr, uint8_t* Mem);
    static void RGetSurfaceName(uint32_t SurfaceAddr, uint32_t NameAddr, uint8_t* Mem);
    static void RSetSurfaceName(uint32_t SurfaceAddr, uint32_t NameAddr, uint8_t* Mem);
    static void RGetDebugOptions(uint32_t OptionsAddr, uint8_t* Mem);
    static void RSetDebugOptions(uint32_t OptionsAddr, uint8_t* Mem);
    static void RSetAllocator(uint32_t AllocatorAddr, uint8_t* Mem);
    static void RSetAttributeBuffer(uint32_t BufferAddr, uint32_t Index, uint32_t Size, uint32_t Stride, uint8_t* Mem);
    static void RInitFetchShader(uint32_t FetchShaderAddr, uint8_t* Mem);
    static void RInvalidateBuffer(uint32_t BufferAddr, uint8_t* Mem);
    static void RInvalidateMemory(uint32_t Addr, uint32_t Size, uint8_t* Mem);
    static void RInvalidateSurface(uint32_t SurfaceAddr, uint8_t* Mem);
    static bool RIsUserMemory(uint32_t Addr, uint8_t* Mem);
    static void RLockBufferEx(uint32_t BufferAddr, uint8_t* Mem);
    static void RLockBufferRegionEx(uint32_t BufferAddr, uint32_t Offset, uint32_t Size, uint8_t* Mem);
    static void RLockSurfaceEx(uint32_t SurfaceAddr, uint8_t* Mem);
    static void RUnlockBufferEx(uint32_t BufferAddr, uint8_t* Mem);
    static void RUnlockSurfaceEx(uint32_t SurfaceAddr, uint8_t* Mem);
    static void RSetGeometryShaderInputRingBuffer(uint32_t BufferAddr, uint32_t Size, uint8_t* Mem);
    static void RSetGeometryShaderOutputRingBuffer(uint32_t BufferAddr, uint32_t Size, uint8_t* Mem);
    static void RSetGeometryUniformBlock(uint32_t BlockIndex, uint32_t SrcAddr, uint32_t Size, uint8_t* Mem);
    static void RSetPixelUniformBlock(uint32_t BlockIndex, uint32_t SrcAddr, uint32_t Size, uint8_t* Mem);
    static void RSetVertexUniformBlock(uint32_t BlockIndex, uint32_t SrcAddr, uint32_t Size, uint8_t* Mem);
    static void RSetStreamOutBuffer(uint32_t Index, uint32_t BufferAddr, uint32_t Size, uint8_t* Mem);

    static void FlushRenderer();
    static bool FinishRenderer();
};

} // namespace SplatPortEngine::Renderer::Backends
