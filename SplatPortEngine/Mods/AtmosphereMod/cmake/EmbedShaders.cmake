# Generates ShaderSources.hpp from text GLSL files under shaders/ at build time.
file(MAKE_DIRECTORY "${OUT_DIR}")

set(_OutFile "${OUT_DIR}/ShaderSources.hpp")
set(_Content "#pragma once\n\nnamespace SplatPortEngine::Mods::Atmosphere::Shaders {\n\n")

set(_ShaderList
    "Common.glsl:CommonGlsl"
    "Transmittance.comp:TransmittanceComp"
    "MultiScatter.comp:MultiScatterComp"
    "SkyView.comp:SkyViewComp"
    "CloudNoise.comp:CloudNoiseComp"
    "CloudDensity.glsl:CloudDensityGlsl"
    "CloudDome.comp:CloudDomeComp"
    "Sky.vert:SkyVert"
    "Sky.frag:SkyFrag"
    "LightShafts.comp:LightShaftsComp"
    "AmbientOcclusion.comp:AmbientOcclusionComp"
    "Bloom.comp:BloomComp"
    "Histogram.comp:HistogramComp"
    "ToneCurve.comp:ToneCurveComp"
    "TemporalAa.comp:TemporalAaComp"
    "Composite.comp:CompositeComp"
    "Rain.vert:RainVert"
    "Rain.frag:RainFrag"
)

foreach(_Entry IN LISTS _ShaderList)
    string(REPLACE ":" ";" _Parts "${_Entry}")
    list(GET _Parts 0 _FileName)
    list(GET _Parts 1 _VarName)
    file(READ "${SHADER_DIR}/${_FileName}" _ShaderText)
    string(APPEND _Content "inline constexpr const char* ${_VarName} = R\"SPLATSHADER(${_ShaderText})SPLATSHADER\";\n\n")
endforeach()

string(APPEND _Content "} // namespace SplatPortEngine::Mods::Atmosphere::Shaders\n")
file(WRITE "${_OutFile}" "${_Content}")
