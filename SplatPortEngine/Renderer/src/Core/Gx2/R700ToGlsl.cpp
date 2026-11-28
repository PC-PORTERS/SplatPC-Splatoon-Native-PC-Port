#include "Gx2/R700ToGlsl.hpp"
#include "Standalone.h"
#include "Utils.hpp"
#include "Cafe/HW/Latte/Core/FetchShader.h"
#include "Cafe/HW/Latte/Core/LatteShader.h"
#include "Cafe/HW/Latte/Core/LatteShaderAssembly.h"
#include "Cafe/HW/Latte/LegacyShaderDecompiler/LatteDecompiler.h"
#include "util/helpers/StringBuf.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string_view>

namespace SplatPortEngine::Renderer::Gx2 {

const uint32_t* FetchHardwareFormatTable();

namespace Detail {

thread_local R700TranslationReads LastReads{};

static uint32_t ReadLe32(const uint8_t* Data, uint64_t Offset) {
    uint32_t Word = 0u;
    std::memcpy(&Word, Data + Offset, sizeof(Word));
    return Word;
}

void PopulateTranslationInfo(const R700TranslateInput& In, const LatteDecompilerOutput_t& Out) {
    if (!In.Info) return;
    auto& Info = *In.Info;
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

} // namespace Detail

R700TranslationReads LastTranslationReads() {
    return Detail::LastReads;
}

R700TranslationReads ScanShaderReads(const uint8_t* Data, uint32_t Size, bool IsPixel) {
    R700TranslationReads Reads{};
    if (!Data || Size == 0u || (Size & 7u) != 0u) return Reads;

    const uint32_t CfCount = Size / 8u;
    bool EndOfProgram = false;
    for (uint32_t I = 0u; I < CfCount; ++I) {
        const uint32_t CfWord0 = Detail::ReadLe32(Data, uint64_t(I) * 8u);
        const uint32_t CfWord1 = Detail::ReadLe32(Data, uint64_t(I) * 8u + 4u);
        const uint32_t CfInst = (CfWord1 >> 23) & 0x7Fu;
        if (CfInst < 0x40u) {
            EndOfProgram = ((CfWord1 >> 21) & 1u) != 0u;
            if (!IsPixel && (CfInst == GPU7_CF_INST_EXPORT || CfInst == GPU7_CF_INST_EXPORT_DONE)) {
                const uint32_t EdType = (CfWord0 >> 13) & 3u;
                const uint32_t Base = CfWord0 & 0x1FFFu;
                const uint32_t Burst = (CfWord1 >> 17) & 0xFu;
                if (EdType == 2u && Base < 32u) {
                    const uint32_t EndParam = std::min(31u, Base + Burst);
                    for (uint32_t P = Base; P <= EndParam; ++P) Reads.VsParameterMask |= 1u << P;
                }
            } else if (CfInst == GPU7_CF_INST_TEX) {
                const uint32_t Addr = CfWord0;
                uint32_t Count = (CfWord1 >> 10) & 7u;
                if (((CfWord1 >> 19) & 1u) != 0u) Count |= 0x8u;
                ++Count;
                for (uint32_t K = 0u; K < Count; ++K) {
                    const uint64_t TexOff = uint64_t(Addr) * 8ull + uint64_t(K) * 16ull;
                    if (TexOff + 16ull > Size) return R700TranslationReads{};
                    const uint32_t Word0 = Detail::ReadLe32(Data, TexOff);
                    const uint32_t Op = Word0 & 0x1Fu;
                    if (Op == GPU7_TEX_INST_SAMPLE || Op == GPU7_TEX_INST_SAMPLE_L || Op == GPU7_TEX_INST_SAMPLE_LB ||
                        Op == GPU7_TEX_INST_SAMPLE_LZ || Op == GPU7_TEX_INST_SAMPLE_C ||
                        Op == GPU7_TEX_INST_SAMPLE_C_L || Op == GPU7_TEX_INST_SAMPLE_C_LZ ||
                        Op == GPU7_TEX_INST_FETCH4 || Op == GPU7_TEX_INST_SAMPLE_G || Op == GPU7_TEX_INST_LD ||
                        Op == GPU7_TEX_INST_GET_COMP_TEX_LOD || Op == GPU7_TEX_INST_GET_TEXTURE_RESINFO) {
                        const uint32_t Unit = (Word0 >> 8) & 0xFFu;
                        if (Unit < LATTE_NUM_MAX_TEX_UNITS && Unit < 32u) Reads.TextureUnitMask |= 1u << Unit;
                    }
                }
            }
            if (EndOfProgram) break;
        }
    }
    Reads.Valid = EndOfProgram;
    return Reads;
}

std::string TranslateR700ToGlsl(const R700TranslateInput& In) {
    Detail::LastReads = {};
    if (!In.Data || In.Size == 0u || (In.Size & 7u) != 0u) return {};

    LatteDecompilerOutput_t Out{};
    try {
        auto Words = std::make_unique_for_overwrite<uint32_t[]>(In.Size / 4u);
        std::memcpy(Words.get(), In.Data, In.Size);

        std::array<uint32_t, 0x10000> Regs{};
        if (In.ContextRegisters) std::copy_n(In.ContextRegisters, Regs.size(), Regs.data());

        LatteShader_CreatePSInputTable(LatteSHRC_GetPSInputTable(), Regs.data());
        LatteFetchShader Fetch;
        std::vector<LatteParsedFetchShaderAttribute> Attrs;
        Attrs.reserve(In.Attributes.size());
        const uint32_t* FormatTable = FetchHardwareFormatTable();
        for (const auto& A : In.Attributes) {
            if (A.Semantic >= 256u || A.Buffer >= 16u) throw std::runtime_error("Invalid GX2 attribute");
            if ((A.Format & 0x3Fu) >= 20u) throw std::runtime_error("Unsupported GX2 attribute format");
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
            for (unsigned I = 0u; I < 4u; ++I) Attr.ds[I] = static_cast<uint8_t>(A.DestinationSelect >> (24u - I * 8u));
            Attrs.push_back(Attr);
        }
        for (auto& Attr : Attrs) {
            LatteParsedFetchShaderBufferGroup Group{};
            Group.attributeBufferIndex = Attr.attributeBufferIndex;
            Group.attribCount = 1u;
            Group.attrib = &Attr;
            Fetch.bufferGroups.push_back(Group);
        }

        LatteDecompilerOptions Options{};
        Options.strictMul = true;
        Options.nativeVulkan = true;
        Options.nativeVulkanNegativeOneToOne = In.VulkanNegativeOneToOne;

        if (In.IsPixel) {
            LatteDecompiler_DecompilePixelShader(0, Regs.data(), reinterpret_cast<uint8_t*>(Words.get()), In.Size,
                                                 Options, &Out);
        } else {
            LatteDecompiler_DecompileVertexShader(0, Regs.data(), reinterpret_cast<uint8_t*>(Words.get()), In.Size,
                                                  &Fetch, Options, &Out);
        }
        auto ShaderDeleter = [](LatteDecompilerShader* Shader) {
            if (!Shader) return;
            delete Shader->strBuf_shaderSource;
            delete Shader;
        };
        std::unique_ptr<LatteDecompilerShader, decltype(ShaderDeleter)> ShaderGuard(Out.shader, ShaderDeleter);
        if (!Out.shader || Out.shader->hasError || !Out.shader->strBuf_shaderSource) {
            throw std::runtime_error("Latte shader translation failed");
        }

        Detail::PopulateTranslationInfo(In, Out);
        Detail::LastReads.Valid = true;
        Detail::LastReads.VsParameterMask = In.IsPixel ? 0u : Out.shader->outputParameterMask;
        for (unsigned T = 0u; T < LATTE_NUM_MAX_TEX_UNITS && T < 32u; ++T) {
            if (Out.textureUnitMask[T]) Detail::LastReads.TextureUnitMask |= 1u << T;
        }

        const std::string_view Src(Out.shader->strBuf_shaderSource->c_str(), Out.shader->strBuf_shaderSource->size());
        // Name matches LatteDecompilerEmitGLSLHeader.hpp (rbrew_base_instance).
        static constexpr std::string_view PushDecl =
            "layout(push_constant) uniform RbrewPushConstants { int rbrew_base_instance; };\n";

        std::string Result;
        if (!In.IsPixel) {
            const size_t Newline = Src.find('\n');
            const size_t Prefix = (Newline != std::string_view::npos) ? Newline + 1u : 0u;
            Result.reserve(Src.size() + PushDecl.size());
            Result.append(Src.substr(0u, Prefix));
            Result.append(PushDecl);
            Result.append(Src.substr(Prefix));
        } else {
            Result.assign(Src);
        }

        return Result;
    } catch (const std::exception& Error) {
        Utils::TraceLog(Utils::LogLevel::Info, "shader", "%s", Error.what());
        return {};
    }
}

} // namespace SplatPortEngine::Renderer::Gx2

LatteFetchShader::~LatteFetchShader() = default;
