// GLSL post-processors for Vulkan integer color outputs and transform-feedback capture.
//
// Both transforms are pattern-based and return the input unchanged when their
// patterns are absent, so they stay safe if the translator output evolves.

#include "Backends/Vulkan/Gx2/Gx2EngineApi.hpp"

#include <string>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

std::string TransformVulkanIntegerOutputs(const std::string& PixelSource, uint32_t UintMask, uint32_t SintMask) {
    std::string Source = PixelSource;
    std::string Epilogue;
    for (unsigned I = 0u; I < 8u; ++I) {
        const bool IsUint = ((UintMask >> I) & 1u) != 0u;
        const bool IsSint = ((SintMask >> I) & 1u) != 0u;
        if (!IsUint && !IsSint) continue;
        const std::string Decl =
            "layout(location = " + std::to_string(I) + ") out vec4 passPixelColor" + std::to_string(I) + ";";
        const auto At = Source.find(Decl);
        if (At == std::string::npos) continue;

        const std::string OutName = "splat_pixel_color" + std::to_string(I);
        Source.replace(At, Decl.size(),
                       "vec4 passPixelColor" + std::to_string(I) + " = vec4(0.0);\nlayout(location = " +
                           std::to_string(I) + ") out " + (IsUint ? "uvec4 " : "ivec4 ") + OutName + ";");
        Epilogue += OutName + " = " + (IsUint ? "floatBitsToUint(" : "floatBitsToInt(") + "passPixelColor" +
                    std::to_string(I) + ");\n";
    }
    if (Epilogue.empty()) return Source;
    const auto MainPos = Source.find("void main()");
    if (MainPos == std::string::npos) return Source;
    Source.replace(MainPos, 11u, "void splat_main()");
    Source += "\nvoid main()\n{\nsplat_main();\n" + Epilogue + "}\n";
    return Source;
}

std::string TransformVulkanCapturePosition(const std::string& Input) {
    std::string Source = Input;
    const auto Block = Source.find("out gl_PerVertex");
    if (Block == std::string::npos) return Source;
    const auto Position = Source.find("vec4 gl_Position;", Block);
    if (Position == std::string::npos) return Source;
    Source.insert(Position, "layout(xfb_offset = 0) ");
    Source.insert(Block, "layout(xfb_buffer = 0, xfb_stride = 16) ");

    const auto Version = Source.find("#version");
    if (Version != std::string::npos) {
        const auto Eol = Source.find('\n', Version);
        if (Eol != std::string::npos) Source.insert(Eol + 1u, "#extension GL_ARB_enhanced_layouts : require\n");
    }
    return Source;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2
