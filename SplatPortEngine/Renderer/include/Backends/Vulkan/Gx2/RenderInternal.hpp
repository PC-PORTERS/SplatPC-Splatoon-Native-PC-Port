#pragma once

#include "Backends/Vulkan/Gx2/Gx2EngineApi.hpp"
#include "Backends/Vulkan/Gx2/RenderProgramTypes.hpp"
#include "Backends/Vulkan/Gx2/RenderState.hpp"
#include "Backends/Vulkan/Resolution.hpp"
#include "Backends/Vulkan/VkImages.hpp"
#include "Gx2/AsyncContext.hpp"
#include "Gx2/Attrib.hpp"
#include "Gx2/Detile.hpp"
#include "Gx2/FrameInterp.hpp"
#include "Gx2/Perf.hpp"
#include "Gx2/R700VulkanInterface.hpp"
#include "Gx2/ShaderKey.hpp"
#include "Gx2/ShaderKeyCompute.hpp"
#include "Gx2/ShaderTranslator.hpp"
#include "Gx2/Surface.hpp"
#include "Gx2/SurfaceLayout.hpp"
#include "Gx2/WriteWatch.hpp"

#include <cstdint>
#include <span>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

struct IndexStream {
    ::SplatPortEngine::Renderer::Vulkan::UploadSpan Span{};
    VkIndexType Type{VK_INDEX_TYPE_UINT16};
    uint32_t Count{0};
    bool Indexed{false};
    bool Restart{false};
};

struct StageDescriptors {
    static constexpr uint32_t MaxStageWrites = 1 + 16 + 18;
    static constexpr uint32_t MaxStageBuffers = 1 + 16;
    static constexpr uint32_t MaxStageImages = 18;
    static constexpr uint32_t MaxWrites = MaxStageWrites * 2;
    static constexpr uint32_t MaxBuffers = MaxStageBuffers * 2;
    static constexpr uint32_t MaxImages = MaxStageImages * 2;

    std::array<VkWriteDescriptorSet, MaxWrites> Writes;
    std::array<VkDescriptorBufferInfo, MaxBuffers> Buffers;
    std::array<VkDescriptorImageInfo, MaxImages> Images;
    std::array<::SplatPortEngine::Renderer::Vulkan::Image*, MaxImages> ReadImages;
    std::array<VkPipelineStageFlags2, MaxImages> ReadStages;
    uint32_t WriteCount{0};
    uint32_t BufferCount{0};
    uint32_t ImageCount{0};
    uint32_t ReadImageCount{0};
    std::array<uint64_t, 2> StageBuildId{0, 0};
    std::array<uint64_t, 2> TexBuildId{0, 0};
};

RenderState& State();
RenderCounters& Counters();

struct VboSlice {
    VkBuffer Buffer{VK_NULL_HANDLE};
    VkDeviceSize Offset{0};
    uint32_t Size{0};
    uint64_t ChunkId{0};
    bool StaticTrusted{false};
};

VboSlice CachedVertexBufferSlice(uint8_t* Mem, uint32_t Addr, uint32_t Size, uint64_t Written, uint32_t Stride);
void TouchVertexBufferSlice(const uint8_t* Mem, uint32_t Addr, uint32_t Size, uint64_t Epoch, uint64_t Serial);
void InvalidateVertexCache(uint32_t Addr, uint32_t Size);
void InvalidateIndexCache(uint32_t Addr, uint32_t Size);
void InvalidateShaderCache(uint32_t Addr, uint32_t Size);
void ResetVertexBufferCache();

inline void WatchAliasImage(TextureEntry& Entry, const ::SplatPortEngine::Renderer::Vulkan::Image& Img,
                            const bool* PendingA, const bool* PendingB) {
    for (auto& W : Entry.AliasWatches) {
        if (W.Img == &Img) {
            W.PendingA = PendingA;
            W.PendingB = PendingB;
            W.Gen = Img.ContentGeneration;
            return;
        }
    }
    Entry.AliasWatches.push_back({&Img, PendingA, PendingB, Img.ContentGeneration});
}
inline void WatchAliasColorTarget(TextureEntry& Entry, const ColorTarget& Cb) {
    WatchAliasImage(Entry, Cb.Img, &Cb.PendingClear, nullptr);
}
inline void WatchAliasDepthTarget(TextureEntry& Entry, const DepthTarget& D) {
    WatchAliasImage(Entry, D.Img, &D.PendingDepthClear, &D.PendingStencilClear);
}
void CopySwappedIndices(uint8_t* Dst, const uint8_t* Src, uint32_t Count, bool IsU32);
bool ExpandPrimitiveIndices(const uint8_t* Src, uint32_t Count, bool IsU32, bool NeedSwap, unsigned Mode,
                            VkPrimitiveTopology Topology, bool RestartOn, uint32_t Restart, std::vector<uint32_t>& Out,
                            bool& OutVkRestart);

bool MemoryAccessible(const uint8_t* Mem, uint32_t Addr, uint64_t Size);
void WriteGuestMemory(uint8_t* Mem, uint32_t Addr, const void* Bytes, uint32_t Size);
uint32_t ReadDescriptorWord(const uint8_t* Data, uint32_t Offset);
uint32_t ReadGuestU32(const uint8_t* Mem, uint32_t Addr);
uint64_t ReadGuestU64(const uint8_t* Mem, uint32_t Addr);

VkFormatInfo GetVkFormat(uint32_t Gx2Format);
VkCompareOp Gx2CompareToVk(uint32_t Gx2Cmp);
VkBlendFactor Gx2BlendFactorToVk(uint32_t Factor);
VkBlendOp Gx2BlendOpToVk(uint32_t Eq);
VkStencilOp StencilOpToVk(uint32_t Op);
VkPrimitiveTopology PrimitiveToVk(uint32_t Prim);
bool IsListTopology(VkPrimitiveTopology Topology);
VkFormat AttributeFormatToVk(uint32_t NativeType, uint32_t Components);

ColorImageKey BuildColorImageKey(uint32_t Addr, uint8_t* Mem, const uint8_t* Descriptor);
TextureKey BuildTextureImageKey(uint8_t* Mem, const uint8_t* Descriptor);

void UploadImageLevel(::SplatPortEngine::Renderer::Vulkan::Image& Image, uint32_t Level, uint32_t FirstLayer,
                      uint32_t Layers, uint32_t Width, uint32_t Height, uint32_t Depth, const void* Data, size_t Bytes,
                      VkImageAspectFlags Aspect = 0);
void UploadImageSpan(::SplatPortEngine::Renderer::Vulkan::Image& Image, uint32_t Level, uint32_t FirstLayer,
                     uint32_t Layers, uint32_t Width, uint32_t Height, uint32_t Depth,
                     const ::SplatPortEngine::Renderer::Vulkan::UploadSpan& Span);
void ClearImageColor(::SplatPortEngine::Renderer::Vulkan::Image& Image, const VkClearColorValue& Value);
void ClearImageDepth(::SplatPortEngine::Renderer::Vulkan::Image& Image, float Depth, uint32_t Stencil);
void FlushPendingColorClear(ColorTarget& Target);
void FlushPendingDepthClear(DepthTarget& Target);
void FlushAllPendingClears();
void BindTargetFramebuffer();
void ApplyChannelMasks();
void ApplyNativeRasterRegisters(const Renderer::Gx2::RegisterWrite* Writes, size_t Count);
void CaptureColorAsDepthKey(const ColorImageKey& Key);

bool IsRenderingActive();
bool ActiveRenderingMatches(const FramebufferState& Fb, bool StreamoutOnly);
VkRect2D GetRenderArea();
bool EnsureRendering(bool StreamoutOnly = false);
void EndRendering();
void NoteActiveRenderPassWrite(uint8_t ColorMask, bool DepthWritten);
uint8_t ActiveRenderPassColorWriteMask();
bool ActiveRenderPassDepthWritten();
void PrepareRenderPassTargetHazards(const FramebufferState& Fb, bool StreamoutOnly);
void RecordEndedRenderPassWrites(const FramebufferState& Fb, uint8_t ColorMask, bool DepthWritten, bool StreamoutOnly);
void SyncDrawTextureHazards(::SplatPortEngine::Renderer::Vulkan::Image* const* Images,
                            const VkPipelineStageFlags2* Stages, size_t Count, bool StreamoutOnly,
                            VkImageAspectFlags& OutFeedbackAspects);
void ApplyFeedbackLoopState(VkCommandBuffer Cb, VkImageAspectFlags Aspects);
void ResetCommandTracking();
void BeforeSubmit();
bool ApplyDynamicState(VkCommandBuffer Cb, VkPrimitiveTopology Topology, bool IndexedRestart);
uint64_t CurrentTrackingEpoch();
uint64_t CurrentDynamicSerial();

TexObject* DummyTexture(uint32_t Dim, bool Integer, bool Sint, bool Shadow);
VkImageView TextureObjectView(TexObject& Tex, uint32_t Dim, bool IntegerSampler, bool SintSampler);
VkSampler TextureObjectSampler(const TexParams& Params, bool Shadow, bool Integer);
TexObject* EnsureShadowDepthCopy(TexObject& Source);
void CopyBlockEncodedImage(::SplatPortEngine::Renderer::Vulkan::Image& Src, uint32_t SrcLevel, uint32_t SrcLayer,
                           uint32_t SrcW, uint32_t SrcH, ::SplatPortEngine::Renderer::Vulkan::Image& Dst,
                           uint32_t DstLevel, uint32_t DstLayer, uint32_t DstW, uint32_t DstH, uint32_t Block);
bool TryBindCompressedColorAlias(TextureEntry& Entry, uint32_t Slot, const uint8_t* Data, TexTarget Target, uint32_t W,
                                 uint32_t H, uint32_t Layers, uint32_t MipLevels, uint32_t Fmt, uint32_t Word4);
void ShutdownTexViewsAndSamplers();
void ShutdownAliasStaging();
void ShutdownDescriptorPools();
void ShutdownVertexBuffers();
::SplatPortEngine::Renderer::Vulkan::UploadSpan UploadProgramUfBlock(Program& Prog, unsigned Stage, std::string& Block,
                                                                     VkDeviceSize BlockSize, VkDeviceSize Align);
::SplatPortEngine::Renderer::Vulkan::UploadSpan BuildAndUploadProgramUfBlock(uint8_t* Mem, Program& Prog,
                                                                             unsigned Stage, VkDeviceSize Align);
VkClearColorValue MakeTargetClearColor(const ColorTarget& Target, const std::array<float, 4>& Color);
void ClearBoundTargets(bool Color, bool Depth, bool Stencil);
void RecordDrawTargetWrites(const std::array<VkPipelineColorBlendAttachmentState, 8>& Blend);
::SplatPortEngine::Renderer::Vulkan::UploadSpan UploadGuestUniformBlock(uint8_t* Mem, uint32_t Addr, uint32_t Size,
                                                                        VkDeviceSize Bytes, VkDeviceSize Align,
                                                                        const uint8_t* OverrideSrc);
void InvalidateUniformCache(uint32_t Addr, uint32_t Size);
void ResetUniformSpanCache();

std::vector<ColorTarget*> FindColorViews(uint32_t ImageAddr);
std::vector<DepthTarget*> FindDepthViews(uint32_t ImageAddr);
void BindUnit(uint32_t Unit, TexObject* Obj);
bool TextureContentHash(uint8_t* Mem, const uint8_t* Data, uint64_t& OutHash);
uint64_t TextureWriteGeneration(uint8_t* Mem, const uint8_t* Data);
uint64_t TextureRegionInvalidateStamp(uint32_t ImgAddr, uint32_t ImgSize, uint32_t MipAddr, uint32_t MipSize);
uint64_t TextureRegionGuestWriteGen(uint32_t ImgAddr, uint32_t ImgSize, uint32_t MipAddr, uint32_t MipSize);
bool IsTextureVerifyDirty(const RenderState& S, TextureEntry& Entry, const uint8_t* Data);
void ResetTextureInvalidations();
bool EnsureTextureStorage(TextureEntry& Entry, TexTarget Target, VkFormat Format, uint32_t W, uint32_t H,
                          uint32_t Layers, uint32_t Levels, bool DepthFormat);
void RefreshBoundRenderTexture(uint32_t Unit, uint8_t* Mem);
std::array<float, 2> FramebufferCoordinateScale();
void ShutdownScanImages();

struct TranslationSpirvKeys {
    bool Valid{false};
    ::SplatPortEngine::Renderer::Vulkan::ShaderModuleKey Vs{};
    ::SplatPortEngine::Renderer::Vulkan::ShaderModuleKey Ps{};
    ::SplatPortEngine::Renderer::Vulkan::ShaderModuleKey Gs{};
};

std::string TranslationCacheDir();
bool LoadTranslation(uint64_t Key, std::string& OutVs, std::string& OutPs,
                     std::array<Renderer::Gx2::R700TranslationInfo, 2>& OutInfo,
                     TranslationSpirvKeys* OutSpirvKeys = nullptr);
void StoreTranslation(uint64_t Key, const std::string& Vs, const std::string& Ps,
                      const std::array<Renderer::Gx2::R700TranslationInfo, 2>& Info, uint64_t CanonKey = 0);
bool PreloadedTranslationLookup(uint64_t Key, std::array<Renderer::Gx2::R700TranslationInfo, 2>& OutInfo,
                                std::string& OutVs, std::string& OutPs);

Program* ResolveActiveProgram(uint8_t* Mem);
Program* LinkProgram(const char* VsGlsl, const char* PsGlsl,
                     const std::array<Renderer::Gx2::R700TranslationInfo, 2>& Info, uint32_t Rect, uint32_t Points,
                     bool CountStats, bool& OutReused, bool Background = false,
                     const TranslationSpirvKeys* SpirvKeys = nullptr);
void EnsureProgramPixelGlsl(uint8_t* Mem, Program& Prog);
Program* FindCachedProgram(uint64_t Key);
void StoreCachedProgram(uint64_t Key, Program* Prog);
VkPipeline GetPipeline(Program& Prog, VkPrimitiveTopology Topology, const std::array<VkFormat, 8>& Colors,
                       const std::array<VkPipelineColorBlendAttachmentState, 8>& Blend, VkFormat Depth, bool Stencil,
                       uint32_t PsUintMask, uint32_t PsSintMask, uint32_t InputCount, const void* InputAttrs,
                       bool Xfb = false, bool AllowAsync = true);
void EnqueueWarmPipeline(const WarmPipelineSpec& Spec);
void WarmStart(void (*Progress)(double) = nullptr);
void WarmPoll();
void WarmRecordProgram(uint64_t Key, uint32_t Rect, uint32_t Points);
void WarmRecordPipeline(const WarmPipelineSpec& Spec);
void ShutdownShadersAndPipelines();
void PresentSplash(double Progress);
void DestroySplash();

bool HasPendingStreamouts();
bool OverlapsPendingStreamout(uint32_t Address, uint64_t Size);
bool HasGpuStreamouts();
bool CopyStreamoutToGpuMirror(VkCommandBuffer Cb, uint8_t* Mem, uint32_t Addr, uint32_t Size, uint32_t Off,
                              uint32_t CopyBytes, VkBuffer SrcBuffer, VkDeviceSize SrcBaseOffset = 0u);
void EmitStreamoutMirrorBarrier(VkCommandBuffer Cb);
bool TryResolveGpuStreamoutBuffer(uint8_t* Mem, uint32_t Addr, uint32_t Size, VkBuffer& OutBuf,
                                  VkDeviceSize& OutOffset);
void InvalidateGpuStreamoutRange(uint32_t Addr, uint32_t Size);
void WritebackStreamoutEntry(uint8_t* Mem, uint32_t Addr, uint32_t Offset, uint32_t End, uint32_t Stride,
                             const std::vector<uint8_t>& Words, const uint8_t* Mapped);
void ShutdownGpuStreamoutMirrors();
void FlushStreamouts(uint8_t* Mem);
void FlushCompletedStreamouts(uint8_t* Mem);
void FlushStreamoutsIfOverlaps(uint8_t* Mem, uint32_t Address, uint64_t Size);
bool DrawWithStreamout(VkCommandBuffer Cb, uint8_t* Mem, Program& Prog, VkPrimitiveTopology Topology, uint32_t Vertices,
                       uint32_t Instances, const IndexStream& Indices, uint32_t FirstVertex, bool Xfb);
void ShutdownStreamouts();
bool StageBuildUniformsAndTextures(uint8_t* Mem, Program& Prog, unsigned Stage, StageDescriptors& Desc);
bool BindStageDescriptors(VkCommandBuffer Cb, Program& Prog, const StageDescriptors& Desc);
bool BindVertexInputs(uint8_t* Mem, Program& Prog, uint32_t& OutCount, void* OutAttrsBytes,
                      std::array<VkBuffer, 32>& OutBuffers, std::array<VkDeviceSize, 32>& OutOffsets);
void BindPushInstance(VkCommandBuffer Cb, VkPipelineLayout Layout, int32_t Instance);
void BindVertexStream(VkCommandBuffer Cb, uint32_t Count, const VkBuffer* Buffers, const VkDeviceSize* Offsets);
void BindIndexStream(VkCommandBuffer Cb, VkBuffer Buffer, VkDeviceSize Offset, VkIndexType Type);

bool HasOpenQueries();
bool HasActiveQuerySegment();
bool HasEndedUnsubmittedQueries();
void QueryRenderingBegin(VkCommandBuffer Cb);
void QueryRenderingEnd(VkCommandBuffer Cb);
void ShutdownQueries();
void ShutdownDrawEngine();

bool DepthToColorPass(DepthTarget& Source, ColorTarget& Destination, uint32_t Width, uint32_t Height);
bool DepthToDepthPass(DepthTarget& Source, ::SplatPortEngine::Renderer::Vulkan::Image& Destination, uint32_t Level,
                      uint32_t Layer);

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal
