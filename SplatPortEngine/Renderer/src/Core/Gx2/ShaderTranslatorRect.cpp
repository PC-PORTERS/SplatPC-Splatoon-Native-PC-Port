#include "Gx2/ShaderTranslator.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace SplatPortEngine::Renderer::Gx2 {

namespace Detail {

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
