#include "Gx2/RenderApi.hpp"
#include "Backends/Backend.hpp"

namespace SplatPortEngine::Renderer::Gx2 {

HostMemoryStats QueryHostMemoryStats() {
    return Backends::Backend::QueryHostMemoryStats();
}

bool SetDisplayResolution(uint32_t Width, uint32_t Height) {
    return Backends::Backend::SetDisplayResolution(Width, Height);
}

void InitRenderer() {
    Backends::Backend::InitRenderer();
}

void ShutdownRenderer() {
    Backends::Backend::ShutdownRenderer();
}

void StartupWarmup(void (*Progress)(double)) {
    Backends::Backend::StartupWarmup(Progress);
}

void StartSplashWarmup() {
    Backends::Backend::StartSplashWarmup();
}

void WaitCacheWrites(uint32_t TimeoutMs) {
    Backends::Backend::WaitCacheWrites(TimeoutMs);
}

void SetColorBuffer(uint32_t CbAddr, uint8_t* Mem, const uint8_t* Descriptor, uint32_t Target) {
    Backends::Backend::SetColorBuffer(CbAddr, Mem, Descriptor, Target);
}

void SetDepthBuffer(uint32_t DbAddr, uint8_t* Mem, const uint8_t* Descriptor) {
    Backends::Backend::SetDepthBuffer(DbAddr, Mem, Descriptor);
}

void SetTargetChannelMasks(uint32_t Masks) {
    Backends::Backend::SetTargetChannelMasks(Masks);
}

void SetSpecialState(uint32_t State, bool Enable) {
    Backends::Backend::SetSpecialState(State, Enable);
}

void ClearColor(float R, float G, float B, float A) {
    Backends::Backend::ClearColor(R, G, B, A);
}

void ClearDepthStencil(float Depth, uint8_t Stencil, uint32_t ClearMode) {
    Backends::Backend::ClearDepthStencilEx(Depth, Stencil, ClearMode);
}

void ClearBuffers(float R, float G, float B, float A, float Depth, uint8_t Stencil) {
    Backends::Backend::ClearBuffers(R, G, B, A, Depth, Stencil);
}

void ClearColorBuffer(uint32_t CbAddr, uint8_t* Mem, float R, float G, float B, float A, const uint8_t* Descriptor) {
    Backends::Backend::ClearColorBuffer(CbAddr, Mem, R, G, B, A, Descriptor);
}

void ClearDepthBuffer(uint32_t DbAddr, uint8_t* Mem, float Depth, uint8_t Stencil, uint32_t ClearMode,
                      const uint8_t* Descriptor) {
    Backends::Backend::ClearDepthBuffer(DbAddr, Mem, Depth, Stencil, ClearMode, Descriptor);
}

void SetViewport(float X, float Y, float W, float H, float NearZ, float FarZ) {
    Backends::Backend::SetViewport(X, Y, W, H, NearZ, FarZ);
}

void SetScissor(uint32_t X, uint32_t Y, uint32_t W, uint32_t H) {
    Backends::Backend::SetScissor(X, Y, W, H);
}

void SetDepthStencilControl(bool DepthTest, bool DepthWrite, uint32_t Gx2Cmp) {
    Backends::Backend::SetDepthStencilControl(DepthTest, DepthWrite, Gx2Cmp);
}

void SetPolygonControl(uint32_t FrontFace, bool CullFront, bool CullBack) {
    Backends::Backend::SetPolygonControl(FrontFace, CullFront, CullBack);
}

void SetBlendControl(bool BlendEnable, uint32_t SrcColor, uint32_t DstColor, uint32_t ColorCombine, uint32_t SrcAlpha,
                     uint32_t DstAlpha, uint32_t AlphaCombine) {
    Backends::Backend::SetBlendControl(BlendEnable, SrcColor, DstColor, ColorCombine, SrcAlpha, DstAlpha, AlphaCombine);
}

void SetColorWrite(bool Enable) {
    Backends::Backend::SetColorWrite(Enable);
}

void SetSamplerComparison(uint32_t NativeSlot, bool Compare) {
    Backends::Backend::SetSamplerComparison(NativeSlot, Compare);
}

void ApplyRegisters(const RegisterWrite* Writes, size_t Count) {
    Backends::Backend::ApplyRegisters(Writes, Count);
}

uint32_t GetRegister(uint32_t Index) {
    return Backends::Backend::GetRegister(Index);
}

void InvalidateTextures(uint32_t Addr, uint32_t Size) {
    Backends::Backend::InvalidateTextures(Addr, Size);
}

void UploadTexture(uint32_t TexAddr, uint32_t Slot, uint8_t* Mem, const uint8_t* Descriptor) {
    Backends::Backend::UploadTexture(TexAddr, Slot, Mem, Descriptor);
}

void BindTexture(uint32_t TexAddr, uint32_t Slot, uint8_t* Mem, const uint8_t* Descriptor) {
    Backends::Backend::BindTexture(TexAddr, Slot, Mem, Descriptor);
}

void SaveContextState(uint32_t ContextState) {
    Backends::Backend::SaveContextState(ContextState);
}

void RestoreContextState(uint32_t ContextState, uint8_t* Mem) {
    Backends::Backend::RestoreContextState(ContextState, Mem);
}

void CopySurface(const uint8_t* Src, uint32_t SrcMip, uint32_t SrcSlice, const uint8_t* Dst, uint32_t DstMip,
                 uint32_t DstSlice, uint8_t* Mem) {
    Backends::Backend::CopySurface(Src, SrcMip, SrcSlice, Dst, DstMip, DstSlice, Mem);
}

void SetScanFormat(bool Gamepad, uint32_t Format) {
    Backends::Backend::SetScanFormat(Gamepad, Format);
}

void CopyToScanBuffer(uint32_t CbAddr, uint32_t ScanTarget, uint8_t* Mem, const uint8_t* Descriptor) {
    Backends::Backend::CopyColorBufferToScanBuffer(CbAddr, ScanTarget, Mem, Descriptor);
}

void PresentFrame(void* SdlWindow, bool GamepadMode) {
    Backends::Backend::PresentFrame(SdlWindow, GamepadMode);
}

void RequestPhoto() {
    Backends::Backend::RequestPhoto();
}

uint32_t GetScanDrcSourceId() {
    return Backends::Backend::GetScanDrcSourceId();
}

uint64_t GetCompletedSerial() {
    return Backends::Backend::GetCompletedSerial();
}

void SaveFetchShader(uint32_t FsAddr, uint32_t AttribCount, uint32_t StreamsGuestAddr, uint8_t* Mem) {
    Backends::Backend::SaveFetchShader(FsAddr, AttribCount, StreamsGuestAddr, Mem);
}

void SetActiveFetchShader(uint32_t FsAddr) {
    Backends::Backend::SetActiveFetchShader(FsAddr);
}

uint32_t GetActiveFetchShader() {
    return Backends::Backend::GetActiveFetchShader();
}

void StoreFetchAttributes(uint32_t Program, const std::vector<R700FetchAttribute>& Attributes) {
    Backends::Backend::StoreFetchAttributes(Program, Attributes);
}

void StoreFetchAttributes(uint32_t Program, const std::vector<R700FetchAttribute>& Attributes, const uint8_t* Bytes,
                          uint32_t Size) {
    Backends::Backend::StoreFetchAttributes(Program, Attributes, Bytes, Size);
}

bool IsFetchProgramCurrent(uint32_t Program, const uint8_t* Bytes, uint32_t Size) {
    return Backends::Backend::IsFetchProgramCurrent(Program, Bytes, Size);
}

uint32_t GetActiveFetchAttributeCount() {
    return Backends::Backend::GetActiveFetchAttributeCount();
}

void SetAttribBuffer(uint32_t Slot, uint32_t GuestAddr, uint32_t Size, uint32_t Stride) {
    Backends::Backend::SetAttribBuffer(Slot, GuestAddr, Size, Stride);
}

void SetVertexShader(uint32_t VsAddr, uint8_t* Mem) {
    Backends::Backend::SetVertexShader(VsAddr, Mem);
}

void SetPixelShader(uint32_t PsAddr, uint8_t* Mem) {
    Backends::Backend::SetPixelShader(PsAddr, Mem);
}

void SetUniformReg(bool IsPixel, uint32_t Index, uint32_t SrcAddr, uint32_t Count, uint8_t* Mem) {
    Backends::Backend::SetUniformReg(IsPixel, Index, SrcAddr, Count, Mem);
}

void SetUniformWords(bool IsPixel, uint32_t Index, const uint32_t* Words, uint32_t Count) {
    Backends::Backend::SetUniformWords(IsPixel, Index, Words, Count);
}

uint32_t GetUniformWord(bool IsPixel, uint32_t Index) {
    return Backends::Backend::GetUniformWord(IsPixel, Index);
}

void SetUniformBlock(bool IsPixel, uint32_t BlockIndex, uint32_t SrcAddr, uint32_t Size, uint8_t* Mem) {
    Backends::Backend::SetUniformBlock(IsPixel, BlockIndex, SrcAddr, Size, Mem);
}

void DrawArrays(uint32_t PrimType, uint32_t Count, uint32_t FirstVertex, uint8_t* Mem, uint32_t Instances,
                uint32_t FirstInstance) {
    Backends::Backend::DrawArrays(PrimType, Count, FirstVertex, Mem, Instances, FirstInstance);
}

void DrawIndexed(uint32_t PrimType, uint32_t Count, uint32_t IndexType, uint32_t IdxGuestAddr, uint32_t FirstVertex,
                 uint8_t* Mem, uint32_t Instances, uint32_t FirstInstance) {
    Backends::Backend::DrawIndexed(PrimType, Count, IndexType, IdxGuestAddr, FirstVertex, Mem, Instances,
                                   FirstInstance);
}

void QueryBegin(uint32_t Type, uint32_t Address, uint8_t* Mem) {
    Backends::Backend::QueryBegin(Type, Address, Mem);
}

void QueryEnd(uint32_t Type, uint32_t Address, uint8_t* Mem) {
    Backends::Backend::QueryEnd(Type, Address, Mem);
}

bool QueryResult(uint32_t Address, uint32_t Output, uint8_t* Mem) {
    return Backends::Backend::QueryGetOcclusionResult(Address, Output, Mem);
}

void QueryPoll() {
    Backends::Backend::QueryPoll();
}

void QueryPollCompleted() {
    Backends::Backend::QueryPollCompleted();
}

void QueryServiceWaiter() {
    Backends::Backend::QueryServiceWaiter();
}

void ConditionalBegin(uint32_t Type, uint32_t Address, bool NoWait, bool PixelsPass, uint8_t* Mem) {
    Backends::Backend::QueryBeginConditionalRender(Type, Address, NoWait, PixelsPass, Mem);
}

void ConditionalEnd() {
    Backends::Backend::QueryEndConditionalRender();
}

void FlushRenderer() {
    Backends::Backend::Flush();
}

bool FinishRenderer() {
    return Backends::Backend::DrawDone();
}

void FlushPendingStreamouts(uint8_t* Mem) {
    Backends::Backend::FlushPendingStreamouts(Mem);
}

} // namespace SplatPortEngine::Renderer::Gx2
