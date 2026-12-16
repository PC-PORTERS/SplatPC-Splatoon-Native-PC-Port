#include "Backends/Vulkan/Backend.hpp"
#include "Backends/Vulkan/Gx2/Gx2EngineApi.hpp"

namespace SplatPortEngine::Renderer::Backends {

uint32_t Backend::GetAttribFormatBits(uint32_t) {
    return 0;
}

void Backend::InvalidateTextures(uint32_t Addr, uint32_t Size) {
    Backends::Gx2::InvalidateTextures(Addr, Size);
}
void Backend::UploadTexture(uint32_t TexAddr, uint32_t Slot, uint8_t* Mem, const uint8_t* Descriptor) {
    Backends::Gx2::UploadTexture(TexAddr, Slot, Mem, Descriptor);
}
void Backend::BindTexture(uint32_t TexAddr, uint32_t Slot, uint8_t* Mem, const uint8_t* Descriptor) {
    Backends::Gx2::BindTexture(TexAddr, Slot, Mem, Descriptor);
}
void Backend::Invalidate(uint32_t Type, uint32_t BufferAddr, uint32_t Size, uint8_t*) {
    Backends::Gx2::Invalidate(Type, BufferAddr, Size);
}
void Backend::SetPixelTexture(uint32_t, uint32_t, uint8_t*, const uint8_t*) {}
void Backend::SetVertexTexture(uint32_t, uint32_t, uint8_t*, const uint8_t*) {}
void Backend::SetGeometryTexture(uint32_t, uint32_t, uint8_t*, const uint8_t*) {}
void Backend::SetComputeTexture(uint32_t, uint32_t, uint8_t*, const uint8_t*) {}
void Backend::SetPixelSampler(uint32_t, uint32_t, uint8_t*) {}
void Backend::SetVertexSampler(uint32_t, uint32_t, uint8_t*) {}
void Backend::SetGeometrySampler(uint32_t, uint32_t, uint8_t*) {}
void Backend::SetComputeSampler(uint32_t, uint32_t, uint8_t*) {}
void Backend::SetPixelSamplerBorderColor(uint32_t, uint32_t, uint8_t*) {}
void Backend::SetVertexSamplerBorderColor(uint32_t, uint32_t, uint8_t*) {}
void Backend::SetGeometrySamplerBorderColor(uint32_t, uint32_t, uint8_t*) {}
void Backend::SetComputeSamplerBorderColor(uint32_t, uint32_t, uint8_t*) {}
void Backend::InitSampler(uint32_t, uint8_t*) {}
void Backend::InitSamplerBorderType(uint32_t, uint32_t, uint8_t*) {}
void Backend::InitSamplerClamping(uint32_t, uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::InitSamplerDepthCompare(uint32_t, uint32_t, uint8_t*) {}
void Backend::InitSamplerFilterAdjust(uint32_t, uint32_t, uint8_t*) {}
void Backend::InitSamplerLod(uint32_t, float, float, uint8_t*) {}
void Backend::InitSamplerLodAdjust(uint32_t, float, uint8_t*) {}
void Backend::InitSamplerRoundingMode(uint32_t, uint32_t, uint8_t*) {}
void Backend::InitSamplerXyFilter(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::InitSamplerZmFilter(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::InitTextureRegs(uint32_t, uint8_t*) {}

void Backend::SaveFetchShader(uint32_t FsAddr, uint32_t AttribCount, uint32_t StreamsGuestAddr, uint8_t* Mem) {
    Backends::Gx2::SaveFetchShader(FsAddr, AttribCount, StreamsGuestAddr, Mem);
}
void Backend::SetActiveFetchShader(uint32_t FsAddr) {
    Backends::Gx2::SetActiveFetchShader(FsAddr);
}
uint32_t Backend::GetActiveFetchShader() {
    return Backends::Gx2::GetActiveFetchShader();
}
void Backend::StoreFetchAttributes(uint32_t Program, const std::vector<Renderer::Gx2::R700FetchAttribute>& Attributes,
                                   const uint8_t* Bytes, uint32_t Size) {
    Backends::Gx2::StoreFetchAttributes(Program, Attributes, Bytes, Size);
}
void Backend::StoreFetchAttributes(uint32_t Program, const std::vector<Renderer::Gx2::R700FetchAttribute>& Attributes) {
    Backends::Gx2::StoreFetchAttributes(Program, Attributes);
}
bool Backend::IsFetchProgramCurrent(uint32_t Program, const uint8_t* Bytes, uint32_t Size) {
    return Backends::Gx2::IsFetchProgramCurrent(Program, Bytes, Size);
}
uint32_t Backend::GetActiveFetchAttributeCount() {
    return Backends::Gx2::GetActiveFetchAttributeCount();
}
void Backend::SetFetchShader(uint32_t, uint8_t*) {}
void Backend::InitFetchShaderEx(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint8_t*) {}
uint32_t Backend::CalcFetchShaderSizeEx(uint32_t, uint32_t, uint32_t) {
    return 0;
}
void Backend::SetAttribBuffer(uint32_t Slot, uint32_t GuestAddr, uint32_t Size, uint32_t Stride) {
    Backends::Gx2::SetAttribBuffer(Slot, GuestAddr, Size, Stride);
}
void Backend::SetVertexShader(uint32_t VsAddr, uint8_t* Mem) {
    Backends::Gx2::SetVertexShader(VsAddr, Mem);
}
void Backend::SetPixelShader(uint32_t PsAddr, uint8_t* Mem) {
    Backends::Gx2::SetPixelShader(PsAddr, Mem);
}
void Backend::SetGeometryShader(uint32_t, uint8_t*) {}
void Backend::SetComputeShader(uint32_t, uint8_t*) {}
void Backend::SetVertexUniformReg(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::SetPixelUniformReg(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::SetUniformReg(bool IsPixel, uint32_t Index, uint32_t SrcAddr, uint32_t Count, uint8_t* Mem) {
    Backends::Gx2::SetUniformReg(IsPixel, Index, SrcAddr, Count, Mem);
}
void Backend::SetUniformWords(bool IsPixel, uint32_t Index, const uint32_t* Words, uint32_t Count) {
    Backends::Gx2::SetUniformWords(IsPixel, Index, Words, Count);
}
uint32_t Backend::GetUniformWord(bool IsPixel, uint32_t Index) {
    return Backends::Gx2::GetUniformWord(IsPixel, Index);
}
void Backend::SetVertexUniformBlock(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::SetPixelUniformBlock(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::SetGeometryUniformBlock(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::SetComputeUniformBlock(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::SetUniformBlock(bool IsPixel, uint32_t BlockIndex, uint32_t SrcAddr, uint32_t Size, uint8_t* Mem) {
    Backends::Gx2::SetUniformBlock(IsPixel, BlockIndex, SrcAddr, Size, Mem);
}
void Backend::SetGeometryShaderInputRingBuffer(uint32_t, uint32_t, uint8_t*) {}
void Backend::SetGeometryShaderOutputRingBuffer(uint32_t, uint32_t, uint8_t*) {}
uint32_t Backend::CalcGeometryShaderInputRingBufferSize(uint32_t) {
    return 0;
}
uint32_t Backend::CalcGeometryShaderOutputRingBufferSize(uint32_t) {
    return 0;
}
void Backend::SetShaderModeEx(uint32_t) {}
void Backend::SetShaderExportBuffer(uint32_t, uint32_t, uint8_t*) {}
void Backend::SetStreamOutBuffer(uint32_t, uint32_t, uint32_t, uint8_t*) {}
void Backend::SetStreamOutContext(uint32_t, uint8_t*) {}
void Backend::SetStreamOutEnable(bool) {}
void Backend::SaveStreamOutContext(uint32_t, uint8_t*) {}
uint32_t Backend::GetVertexShaderGprs(uint32_t, uint8_t*) {
    return 0;
}
uint32_t Backend::GetVertexShaderStackEntries(uint32_t, uint8_t*) {
    return 0;
}
uint32_t Backend::GetPixelShaderGprs(uint32_t, uint8_t*) {
    return 0;
}
uint32_t Backend::GetPixelShaderStackEntries(uint32_t, uint8_t*) {
    return 0;
}
uint32_t Backend::GetGeometryShaderGprs(uint32_t, uint8_t*) {
    return 0;
}
uint32_t Backend::GetGeometryShaderStackEntries(uint32_t, uint8_t*) {
    return 0;
}
void Backend::SetHiStencilInfo(uint32_t, uint8_t*) {}
void Backend::InitHiStencilInfoRegs(uint32_t, uint8_t*) {}

} // namespace SplatPortEngine::Renderer::Backends
