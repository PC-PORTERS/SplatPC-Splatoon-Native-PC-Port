#include "Gx2/ShaderTranslator.hpp"

#include "Standalone.h"
#include "Cafe/HW/Latte/Core/FetchShader.h"
#include "Cafe/HW/Latte/Core/LatteShader.h"
#include "Cafe/HW/Latte/Core/LatteShaderAssembly.h"
#include "Cafe/HW/Latte/LegacyShaderDecompiler/LatteDecompiler.h"
#include "util/helpers/StringBuf.h"

#include <array>
#include <cstring>
#include <memory>
#include <string_view>
#include <vector>

namespace SplatPortEngine::Renderer::Gx2 {

namespace Detail {

void FillTranslationInfo(const LatteDecompilerOutput_t& Out, R700TranslationInfo& Info) {
    Info.Remapped.clear();
    for (const auto& Entry : Out.shader->list_remappedUniformEntries) {
        Info.Remapped.push_back({Entry.isRegister, Entry.kcacheBankId, Entry.index, Entry.mappedIndex});
    }
    std::copy_n(Out.sourceMapping.attributeMapping, 256, Info.AttributeLocations.begin());
    std::copy_n(Out.sourceMapping.uniformBuffersBindingPoint, 16, Info.BufferBindings.begin());
    Info.UniformMode = Out.shader->uniformMode;
    Info.RegisterCount = Out.uniformOffsetsVK.count_uniformRegister;
    std::copy_n(Out.shader->textureUsesDepthCompare, 18, Info.TextureCompare.begin());
    Info.StreamoutMask = static_cast<uint32_t>(Out.streamoutBufferWriteMask.to_ulong());
    std::copy_n(Out.streamoutBufferStride, 4, Info.StreamoutStrides.begin());
    Info.StreamoutWrittenWords = Out.streamoutWrittenWords;

    auto& Vk = Info.Vk;
    const auto& Map = Out.resourceMappingVK;
    const auto& Offsets = Out.uniformOffsetsVK;
    Vk = R700VulkanInterface{};
    Vk.Set = Map.setIndex;
    Vk.UniformVarsBinding = Map.uniformVarsBufferBindingPoint;
    std::copy_n(Map.uniformBuffersBindingPoint, 16, Vk.UniformBufferBindings.begin());
    for (const auto& Entry : Out.shader->list_quickBufferList) {
        if (Entry.index < 16u) Vk.UniformBufferVec4s[Entry.index] = Entry.size / 16u;
    }
    for (unsigned T = 0u; T < 18u; ++T) {
        Vk.OffsetTexScale[T] = Offsets.offset_texScale[T];
        Vk.TextureBindings[T] = Out.textureUnitMask[T] ? Map.textureUnitToBindingPoint[T] : -1;
        if (!Out.textureUnitMask[T]) continue;
        const auto Dim = Out.shader->textureUnitDim[T];
        Vk.TextureDim[T] = Dim == Latte::E_DIM::DIM_1D                                       ? 1u
                           : Dim == Latte::E_DIM::DIM_2D || Dim == Latte::E_DIM::DIM_2D_MSAA ? 2u
                           : Dim == Latte::E_DIM::DIM_2D_ARRAY                               ? 3u
                           : Dim == Latte::E_DIM::DIM_CUBEMAP                                ? 4u
                           : Dim == Latte::E_DIM::DIM_3D                                     ? 5u
                                                                                             : 0u;
        Vk.TextureInteger[T] = Out.shader->textureIsIntegerFormat[T];
        Vk.TextureShadow[T] = Out.shader->textureUsesDepthCompare[T];
    }
    Vk.OffsetRemapped = Offsets.offset_remapped;
    Vk.OffsetRegisters = Offsets.offset_uniformRegister;
    Vk.RegisterVec4s = Offsets.count_uniformRegister;
    Vk.OffsetAlphaRef = Offsets.offset_alphaTestRef;
    Vk.OffsetPointSize = Offsets.offset_pointSize;
    Vk.OffsetFragCoordScale = Offsets.offset_fragCoordScale;
    Vk.OffsetWindowToClip = Offsets.offset_windowSpaceToClipSpaceTransform;
    Vk.UniformBlockBytes = static_cast<uint32_t>(std::max(0, Offsets.offset_endOfBlock));
    Vk.PixelOutputs = Out.shader->pixelColorOutputMask;
}

struct FetchBundle {
    LatteFetchShader Fetch{};
    std::vector<LatteParsedFetchShaderAttribute> Attrs{};
    bool Valid{false};
};

FetchBundle BuildFetchShader(std::span<const R700FetchAttribute> Attributes, const uint32_t* FormatTable) {
    FetchBundle Bundle{};
    Bundle.Attrs.reserve(Attributes.size());
    for (const auto& A : Attributes) {
        if (A.Semantic >= 256u || A.Buffer >= 16u) return FetchBundle{};
        if ((A.Format & 0x3Fu) >= 20u) return FetchBundle{};
        LatteParsedFetchShaderAttribute Attr{};
        Attr.semanticId = static_cast<uint8_t>(A.Semantic);
        Attr.attributeBufferIndex = static_cast<uint8_t>(A.Buffer);
        Attr.offset = A.Offset;
        Attr.format = static_cast<Latte::E_HWFMT>(FormatTable[A.Format & 0x3Fu]);
        Attr.nfa = (A.Format & 0x800u) ? 2 : (A.Format & 0x100u) ? 1 : 0;
        Attr.isSigned = (A.Format & 0x200u) != 0u;
        const unsigned Endian = A.Endian == 3u ? GetNativeAttribute(A.Format).DefaultEndian : A.Endian;
        Attr.endianSwap = static_cast<LatteConst::VertexFetchEndianMode>(Endian);
        Attr.fetchType = A.PerInstance ? LatteConst::INSTANCE_DATA : LatteConst::VERTEX_DATA;
        Attr.aluDivisor = A.Divisor;
        for (unsigned C = 0u; C < 4u; ++C) Attr.ds[C] = static_cast<uint8_t>(A.DestinationSelect >> (24u - C * 8u));
        Bundle.Attrs.push_back(Attr);
    }
    for (auto& Attr : Bundle.Attrs) {
        LatteParsedFetchShaderBufferGroup Group{};
        Group.attributeBufferIndex = Attr.attributeBufferIndex;
        Group.attribCount = 1u;
        Group.attrib = &Attr;
        Bundle.Fetch.bufferGroups.push_back(Group);
    }
    Bundle.Valid = true;
    return Bundle;
}

ShaderStageGlsl DecompileStage(std::span<const uint8_t> Bytecode, std::span<const uint32_t> ContextRegisters,
                               const LatteFetchShader* Fetch, bool IsPixel, bool NativeNegativeOneToOne) {
    ShaderStageGlsl Out;
    if (Bytecode.empty() || (Bytecode.size() & 7u) != 0u) return Out;
    if (ContextRegisters.size() < 0x10000u) return Out;

    try {
        auto Words = std::make_unique_for_overwrite<uint32_t[]>(Bytecode.size() / 4u);
        std::memcpy(Words.get(), Bytecode.data(), Bytecode.size());

        auto Regs = std::make_unique_for_overwrite<uint32_t[]>(0x10000u);
        std::copy_n(ContextRegisters.data(), 0x10000u, Regs.get());

        LatteShader_CreatePSInputTable(LatteSHRC_GetPSInputTable(), Regs.get());

        LatteDecompilerOptions Options{};
        Options.strictMul = true;
        Options.nativeVulkan = true;
        Options.nativeVulkanNegativeOneToOne = NativeNegativeOneToOne;

        LatteDecompilerOutput_t Result{};
        if (IsPixel) {
            LatteDecompiler_DecompilePixelShader(0, Regs.get(), reinterpret_cast<uint8_t*>(Words.get()),
                                                 static_cast<uint32_t>(Bytecode.size()), Options, &Result);
        } else {
            if (!Fetch) return Out;
            LatteDecompiler_DecompileVertexShader(0, Regs.get(), reinterpret_cast<uint8_t*>(Words.get()),
                                                  static_cast<uint32_t>(Bytecode.size()),
                                                  const_cast<LatteFetchShader*>(Fetch), Options, &Result);
        }

        auto ShaderDeleter = [](LatteDecompilerShader* Shader) {
            if (!Shader) return;
            delete Shader->strBuf_shaderSource;
            delete Shader;
        };
        std::unique_ptr<LatteDecompilerShader, decltype(ShaderDeleter)> ShaderGuard(Result.shader, ShaderDeleter);
        if (!Result.shader || Result.shader->hasError || !Result.shader->strBuf_shaderSource) return Out;

        FillTranslationInfo(Result, Out.Info);

        const std::string_view Src(Result.shader->strBuf_shaderSource->c_str(),
                                   Result.shader->strBuf_shaderSource->size());
        // Name matches LatteDecompilerEmitGLSLHeader.hpp (splatport_base_instance).
        static constexpr std::string_view PushDecl =
            "layout(push_constant) uniform SplatPortPushConstants { int splatport_base_instance; };\n";
        if (!IsPixel) {
            const size_t Newline = Src.find('\n');
            const size_t Prefix = (Newline != std::string_view::npos) ? Newline + 1u : 0u;
            Out.Source.reserve(Src.size() + PushDecl.size());
            Out.Source.append(Src.substr(0u, Prefix));
            Out.Source.append(PushDecl);
            Out.Source.append(Src.substr(Prefix));
        } else {
            Out.Source.assign(Src);
        }
        Out.Ok = true;
    } catch (...) {
        return ShaderStageGlsl{};
    }
    return Out;
}

} // namespace Detail

ShaderStageGlsl TranslateGx2VertexShader(std::span<const uint8_t> Bytecode, std::span<const uint32_t> ContextRegisters,
                                         std::span<const R700FetchAttribute> Attributes, uint32_t /*NumAttribs*/,
                                         bool NativeNegativeOneToOne) {
    const Detail::FetchBundle Bundle = Detail::BuildFetchShader(Attributes, FetchHardwareFormatTable());
    if (!Bundle.Valid) return {};
    return Detail::DecompileStage(Bytecode, ContextRegisters, &Bundle.Fetch, false, NativeNegativeOneToOne);
}

ShaderStageGlsl TranslateGx2PixelShader(std::span<const uint8_t> Bytecode, std::span<const uint32_t> ContextRegisters,
                                        bool NativeNegativeOneToOne) {
    return Detail::DecompileStage(Bytecode, ContextRegisters, nullptr, true, NativeNegativeOneToOne);
}

ShaderProgramGlsl TranslateGx2Program(std::span<const uint8_t> VertexBytecode, std::span<const uint8_t> PixelBytecode,
                                      std::span<const uint32_t> ContextRegisters,
                                      std::span<const R700FetchAttribute> Attributes, uint32_t NumAttribs,
                                      bool NativeNegativeOneToOne) {
    ShaderProgramGlsl Out;
    Out.Vertex =
        TranslateGx2VertexShader(VertexBytecode, ContextRegisters, Attributes, NumAttribs, NativeNegativeOneToOne);
    if (!Out.Vertex.Ok) return Out;
    Out.Pixel = TranslateGx2PixelShader(PixelBytecode, ContextRegisters, NativeNegativeOneToOne);
    return Out;
}

} // namespace SplatPortEngine::Renderer::Gx2

LatteFetchShader::~LatteFetchShader() = default;
