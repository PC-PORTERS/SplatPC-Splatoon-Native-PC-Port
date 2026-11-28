layout(location = 0) in vec2 dropUV;
layout(location = 1) in vec3 dropWorld;
layout(location = 2) flat in float roofHeight;
layout(location = 3) flat in float dropAlpha;
layout(location = 4) flat in int splash;
layout(location = 0) out vec4 outColor;
void main() {
    if (dropAlpha <= 0.001 || dropWorld.y < roofHeight - 0.01) discard;
    vec2 uv = gl_FragCoord.xy / vec2(textureSize(sceneDepth, 0));
    float d = textureLod(sceneDepth, uv, 0.0).r;
    float z = -dot(vec3(p.cam0.z, p.cam1.z, p.cam2.z), dropWorld - eye());
    if (z > viewDistance(d) + 0.03) discard;
    float opacity;
    if (splash == 0) {
        opacity = (1.0 - smoothstep(0.1, 1.0, abs(dropUV.x))) * (1.0 - smoothstep(0.45, 1.0, abs(dropUV.y))) * 0.34;
    } else {
        float r = length(dropUV), width = max(fwidth(r), 0.10);
        opacity = (1.0 - smoothstep(width, width * 2.0, abs(r - 0.72))) * 0.26;
    }
    float daylight = smoothstep(-0.1, 0.25, p.sun.y);
    vec3 light = mix(vec3(0.02, 0.03, 0.05) + cityGlow(vec3(0.0)) * 0.6, vec3(0.42, 0.5, 0.62), daylight);
    light += transmittance(Rg + viewHeight, max(p.sun.y, 0.0)) * sunIlluminance() *
             hgPhase(dot(normalize(dropWorld - eye()), p.sun.xyz), 0.65) * 1.5 * p.wind.w;
    outColor = vec4(light, opacity * dropAlpha);
}
