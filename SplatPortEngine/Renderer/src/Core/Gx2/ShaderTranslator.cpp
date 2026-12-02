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

        std::array<uint32_t, 0x10000> Regs{};
        std::copy_n(ContextRegisters.data(), Regs.size(), Regs.data());

        LatteShader_CreatePSInputTable(LatteSHRC_GetPSInputTable(), Regs.data());

        LatteDecompilerOptions Options{};
        Options.strictMul = true;
        Options.nativeVulkan = true;
        Options.nativeVulkanNegativeOneToOne = NativeNegativeOneToOne;

        LatteDecompilerOutput_t Result{};
        if (IsPixel) {
            LatteDecompiler_DecompilePixelShader(0, Regs.data(), reinterpret_cast<uint8_t*>(Words.get()),
                                                 static_cast<uint32_t>(Bytecode.size()), Options, &Result);
        } else {
            if (!Fetch) return Out;
            LatteDecompiler_DecompileVertexShader(0, Regs.data(), reinterpret_cast<uint8_t*>(Words.get()),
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
        // Name matches LatteDecompilerEmitGLSLHeader.hpp (rbrew_base_instance).
        static constexpr std::string_view PushDecl =
            "layout(push_constant) uniform RbrewPushConstants { int rbrew_base_instance; };\n";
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

struct OutputDeclaration {
    std::string_view Location;
    std::string_view Qualifiers;
    std::string_view Name;
};

std::vector<OutputDeclaration> ExtractVertexOutputs(std::string_view Source) {
    std::vector<OutputDeclaration> Outputs;
    auto IsSpace = [](char C) { return C == ' ' || C == '\t' || C == '\r' || C == '\n' || C == '\f' || C == '\v'; };
    auto IsWord = [](char C) {
        return (C >= 'a' && C <= 'z') || (C >= 'A' && C <= 'Z') || (C >= '0' && C <= '9') || C == '_';
    };

    size_t Search = 0u;
    while ((Search = Source.find("layout", Search)) != std::string_view::npos) {
        size_t At = Search + 6u;
        ++Search;
        auto SkipWs = [&] {
            const size_t Begin = At;
            while (At < Source.size() && IsSpace(Source[At])) ++At;
            return At != Begin;
        };
        auto Consume = [&](std::string_view Token) {
            if (Source.substr(At, Token.size()) != Token) return false;
            At += Token.size();
            return true;
        };

        SkipWs();
        if (!Consume("(location")) continue;
        SkipWs();
        if (!Consume("=")) continue;
        SkipWs();

        const size_t LocStart = At;
        while (At < Source.size() && Source[At] >= '0' && Source[At] <= '9') ++At;
        const std::string_view Loc = Source.substr(LocStart, At - LocStart);
        if (Loc.empty() || !Consume(")")) continue;
        SkipWs();

        const size_t QualStart = At;
        while (Consume("flat") || Consume("noperspective")) SkipWs();
        const std::string_view Quals = Source.substr(QualStart, At - QualStart);
        if (!Consume("out") || !SkipWs() || !Consume("vec4") || !SkipWs()) continue;

        const size_t NameStart = At;
        while (At < Source.size() && IsWord(Source[At])) ++At;
        const std::string_view Ident = Source.substr(NameStart, At - NameStart);
        SkipWs();
        if (Ident.empty() || !Consume(";")) continue;

        Outputs.push_back({Loc, Quals, Ident});
        Search = At;
    }
    return Outputs;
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

std::string BuildRectGeometryShader(const char* VertexSource, bool Quad) {
    const std::string_view Vs = VertexSource ? VertexSource : "";
    const bool HasPoint = Vs.find("gl_PointSize;") != std::string::npos;
    std::string Gs = std::string("#version 430\nlayout(") + (Quad ? "lines_adjacency" : "triangles") +
                     ") in;layout(triangle_strip,max_vertices=4) out;\nin gl_PerVertex{vec4 gl_Position;";
    if (HasPoint) Gs += "float gl_PointSize;";
    Gs += "}gl_in[];out gl_PerVertex{vec4 gl_Position;};\n";

    struct Varying {
        std::string Name;
        std::string Input;
        bool Flat{false};
    };
    std::vector<Varying> Varyings;
    for (const auto& Output : Detail::ExtractVertexOutputs(Vs)) {
        const std::string Name(Output.Name);
        const std::string Location(Output.Location);
        const std::string Qualifiers(Output.Qualifiers);
        const std::string Input = "splat_rect_" + Name;
        Gs += "layout(location=" + Location + ") " + Qualifiers + "in vec4 " + Input + "[];\n";
        Gs += "layout(location=" + Location + ") " + Qualifiers + "out vec4 " + Name + ";\n";
        Varyings.push_back({Name, Input, Qualifiers.find("flat") != std::string::npos});
    }

    Gs += "void emitCorner(int a,int b,int c,bool generated){\n";
    for (const auto& V : Varyings) {
        Gs += V.Name + "=" +
              (V.Flat ? V.Input + (Quad ? "[3]" : "[2]")
                      : ("generated?" + V.Input + "[b]+" + V.Input + "[c]-" + V.Input + "[a]:" + V.Input + "[a]")) +
              ";\n";
    }
    Gs += "gl_Position=generated?gl_in[b].gl_Position+gl_in[c].gl_Position-gl_in[a].gl_Position:gl_in[a].gl_Position;"
          "EmitVertex();}\n";
    if (Quad) {
        Gs += "void main(){emitCorner(1,0,0,false);emitCorner(2,0,0,false);emitCorner(0,0,0,false);"
              "emitCorner(3,0,0,false);EndPrimitive();}\n";
    } else {
        Gs += "void main(){float d01=length(gl_in[0].gl_Position.xy-gl_in[1].gl_Position.xy);"
              "float d02=length(gl_in[0].gl_Position.xy-gl_in[2].gl_Position.xy);"
              "float d12=length(gl_in[1].gl_Position.xy-gl_in[2].gl_Position.xy);int a=0,b=1,c=2;"
              "if(d01>d02&&d01>d12){a=2;b=1;c=0;}else if(d02>d01&&d02>d12){a=1;b=2;c=0;}"
              "emitCorner(a,b,c,false);emitCorner(b,a,c,false);emitCorner(c,a,b,false);"
              "emitCorner(a,b,c,true);EndPrimitive();}\n";
    }
    return Gs;
}

} // namespace SplatPortEngine::Renderer::Gx2

LatteFetchShader::~LatteFetchShader() = default;
