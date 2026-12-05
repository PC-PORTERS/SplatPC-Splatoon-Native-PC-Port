#version 450
layout(std140, binding = 0) uniform Params {
    vec4 cam0, cam1, cam2;   // inverse view rows (xyz rotation, w translation), game units
    vec4 proj;               // x/y projection scale, near, far
    vec4 depthRange;         // depth of near and far planes, bloom scale, AO strength
    vec4 sun;                // xyz towards the sun, w seconds
    vec4 moon;               // xyz towards the moon, w moonlight illuminance
    vec4 pole;               // xyz celestial pole, w star rotation (radians)
    vec4 exposure;           // x day scale, y adaptation reference, z city glow, w quality 1..3
    vec4 clouds;             // x coverage, y rain, z frame, w dome phase (0..15)
    vec4 wind;               // xy cloud offset (km), z cirrus amount, w sun visibility
    vec4 target;             // xy size, zw 1/size
    vec4 dome;               // xy size, zw 1/size
    vec4 effects;            // x sun rays, y wetness, z rain grid, w lamps
    vec4 cover;              // rain collision cover mapping
    vec4 storm;              // x lightning flash, y bolt seed, zw bolt azimuth (cos, sin)
    vec4 post;               // x FXAA, y film grain, z lens fringes, w frame noise seed
    vec4 sway;               // xy offset (uv), z roll (radians), w zoom
    vec4 look;               // x strength of realistic look, y curve active, z curve valid, w DOF radius
    vec4 prev0, prev1, prev2; // previous frame's inverse view rows (temporal AA)
    vec4 taa;                // x history valid, y blend, z disable haze, w motion blur shutter
    vec4 hero;               // big cumulus: x density, yz ground position (km), w spatial scale
    vec4 picture;            // x saturation, y contrast, z exposure (stops), w fog
    vec4 extra;              // x broken-cloud ray boost, yz second cumulus pos, w second cumulus density
    vec4 prevProj;           // previous frame's projection scale, near/far
    vec4 cinema;             // x focus blur radius (px), y vignette, z white balance (-1 cool..1 warm)
    vec4 cloudControl;       // x cloud evolution time, y post-only sky preserve, z clarity, w unorm srgb flag
    vec4 gradeTools;         // gamma, shadow lift, highlight softness, sharpening
} p;
layout(binding = 1) uniform sampler2D transmittanceLut;
layout(binding = 2) uniform sampler2D multiScatterLut;
layout(binding = 3) uniform sampler2D skyViewLut;      // top half: sun, bottom half: moon
layout(binding = 4) uniform sampler3D shapeNoise;
layout(binding = 5) uniform sampler3D detailNoise;
layout(binding = 6) uniform sampler2D cloudDome;
layout(binding = 7) uniform sampler2D sceneDepth;
layout(binding = 8) uniform sampler2D sceneColor;
layout(binding = 9) uniform sampler2D rainCover;

const float PI = 3.14159265;
const float Rg = 6360.0, Rt = 6460.0;
const vec3 rayleighScattering = vec3(5.802, 13.558, 33.1) * 1e-3;
const float mieScattering = 3.996e-3 * 0.85;    // clear air after rain
const float mieAbsorption = 4.40e-3 * 0.85;
const vec3 ozoneAbsorption = vec3(0.650, 1.881, 0.085) * 1e-3 * 1.6;
const vec3 groundAlbedo = vec3(0.25);
const float viewHeight = 0.08;                  // km above ground
const float cloudBottom = 1.4, cloudTop = 4.2;  // km

float saturate(float x) { return clamp(x, 0.0, 1.0); }
vec3 saturate(vec3 x) { return clamp(x, vec3(0.0), vec3(1.0)); }
float remap(float v, float a, float b, float c, float d) { return c + (v - a) / (b - a) * (d - c); }
float hash13(vec3 v) { v = fract(v * 0.1031); v += dot(v, v.zyx + 31.32); return fract((v.x + v.y) * v.z); }
float hash12(vec2 v) { vec3 q = fract(vec3(v.xyx) * 0.1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
float luminance(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }

float raySphere(vec3 o, vec3 d, float r) {
    float b = dot(o, d), c = dot(o, o) - r * r, disc = b * b - c;
    if (disc < 0.0) return -1.0;
    return -b + sqrt(disc);
}
float raySphereNear(vec3 o, vec3 d, float r) {
    float b = dot(o, d), c = dot(o, o) - r * r, disc = b * b - c;
    if (disc < 0.0) return -1.0;
    float s = sqrt(disc), t0 = -b - s, t1 = -b + s;
    return t0 > 0.0 ? t0 : t1;
}
void medium(float h, out vec3 scatterR, out float scatterM, out vec3 extinction) {
    float dR = exp(-h / 8.0), dM = exp(-h / 1.2), dO = max(0.0, 1.0 - abs(h - 25.0) / 15.0);
    scatterR = rayleighScattering * dR;
    scatterM = mieScattering * dM;
    extinction = scatterR + vec3(scatterM + mieAbsorption * dM) + ozoneAbsorption * dO;
}
float rayleighPhase(float c) { return 3.0 / (16.0 * PI) * (1.0 + c * c); }
float hgPhase(float c, float g) {
    float g2 = g * g;
    return (1.0 - g2) / (4.0 * PI * pow(max(1.0 + g2 - 2.0 * g * c, 1e-4), 1.5));
}
float miePhase(float c) {
    const float g = 0.8;
    float g2 = g * g;
    return 3.0 / (8.0 * PI) * (1.0 - g2) * (1.0 + c * c) / ((2.0 + g2) * pow(max(1.0 + g2 - 2.0 * g * c, 1e-4), 1.5));
}

vec2 transmittanceUv(float r, float mu) {
    float H = sqrt(Rt * Rt - Rg * Rg), rho = sqrt(max(r * r - Rg * Rg, 0.0));
    float disc = r * r * (mu * mu - 1.0) + Rt * Rt;
    float d = max(0.0, -r * mu + sqrt(max(disc, 0.0)));
    float dMin = Rt - r, dMax = rho + H;
    return vec2((d - dMin) / max(dMax - dMin, 1e-4), rho / H);
}
vec3 transmittance(float r, float mu) { return textureLod(transmittanceLut, transmittanceUv(r, mu), 0.0).rgb; }
vec3 multiScatter(float r, float mu) {
    vec2 uv = vec2(mu * 0.5 + 0.5, (r - Rg) / (Rt - Rg));
    return textureLod(multiScatterLut, clamp(uv, vec2(0.5 / 32.0), vec2(1.0 - 0.5 / 32.0)), 0.0).rgb;
}

vec2 skyViewUv(vec3 d, vec3 light) {
    float r = Rg + viewHeight;
    float horizon = PI - acos(sqrt(r * r - Rg * Rg) / r);
    float zenith = acos(clamp(d.y, -1.0, 1.0));
    float v;
    if (zenith < horizon) {
        float c = zenith / horizon;
        v = 0.5 * (1.0 - sqrt(1.0 - c));
    } else {
        float c = (zenith - horizon) / (PI - horizon);
        v = 0.5 + 0.5 * sqrt(c);
    }
    vec2 dh = normalize(vec2(d.x, d.z) + vec2(1e-6, 0.0)), lh = normalize(vec2(light.x, light.z) + vec2(1e-6, 0.0));
    float az = acos(clamp(dot(dh, lh), -1.0, 1.0)) / PI;
    return vec2(az, v);
}
vec3 skyView(vec3 d, bool moonHalf) {
    vec2 uv = skyViewUv(d, moonHalf ? p.moon.xyz : p.sun.xyz);
    const vec2 size = vec2(192.0, 108.0);
    uv = clamp(uv, 0.5 / size, 1.0 - 0.5 / size);
    uv.y = (uv.y + (moonHalf ? 1.0 : 0.0)) * 0.5;
    return textureLod(skyViewLut, uv, 0.0).rgb;
}

vec2 domeUv(vec3 d) { return vec2(atan(d.z, d.x) / (2.0 * PI) + 0.5, sqrt(max(d.y, 0.0))); }
vec3 domeDirection(vec2 uv) {
    float phi = (uv.x - 0.5) * 2.0 * PI, s = uv.y * uv.y, c = sqrt(max(1.0 - s * s, 0.0));
    return vec3(c * cos(phi), s, c * sin(phi));
}
vec4 cloudsAt(vec3 d) {
    vec4 c = textureLod(cloudDome, domeUv(d), 0.0);
    float horizon = smoothstep(-0.03, 0.01, d.y);
    return vec4(c.rgb * horizon, mix(1.0, c.a, horizon));
}

vec3 sunIlluminance() { return vec3(1.0) * smoothstep(-0.12, 0.0, p.sun.y); }
vec3 moonIlluminance() { return vec3(0.62, 0.72, 1.0) * p.moon.w * smoothstep(-0.05, 0.05, p.moon.y); }
vec3 cityGlow(vec3 d) {
    float h = max(d.y, 0.0);
    return p.exposure.z * vec3(1.0, 0.62, 0.36) * (0.25 * exp(-h * 9.0) + 0.04 * exp(-h * 2.0));
}

bool hasDepthBuffer() { return abs(p.depthRange.y - p.depthRange.x) > 1e-5; }
vec3 eye() { return vec3(p.cam0.w, p.cam1.w, p.cam2.w); }
vec3 worldDirection(vec3 v) { return vec3(dot(p.cam0.xyz, v), dot(p.cam1.xyz, v), dot(p.cam2.xyz, v)); }
vec3 viewDirection(vec2 uv) { return vec3((uv.x * 2.0 - 1.0) / p.proj.x, (1.0 - uv.y * 2.0) / p.proj.y, -1.0); }
float normalizedDepth(float d) {
    float span = p.depthRange.y - p.depthRange.x;
    if (abs(span) < 1e-5) return 1.0;
    return clamp((d - p.depthRange.x) / span, 0.0, 1.0);
}
float skyMask(float d) { return step(0.99999, normalizedDepth(d)); }
float viewDistance(float d) { return p.proj.z * p.proj.w / max(p.proj.w - normalizedDepth(d) * (p.proj.w - p.proj.z), 0.001); }
float airOpacity(float distance, float density) { return 1.0 - exp(-max(distance - 300.0, 0.0) * max(density, 0.0)); }
float cloudHeightProfile(float height, float rain) {
    return smoothstep(0.0, 0.06, height) * (1.0 - smoothstep(mix(0.25, 0.7, clamp(rain, 0.0, 1.0)), 1.0, height));
}
vec3 wetSurfaceNormal(vec3 surface, vec2 grain, vec2 ripple, float puddle, float footprint) {
    float water = clamp(puddle, 0.0, 1.0);
    float filtered = 1.0 / (1.0 + max(footprint, 0.0) * 11.2);
    vec2 slope = clamp(grain, vec2(-0.5), vec2(0.5)) * 0.04 * filtered * (1.0 - water)
               + clamp(ripple, vec2(-3.0), vec2(3.0)) * 0.006 * water;
    return normalize(surface + vec3(slope.x, 0.0, slope.y));
}
float wetReflectionAmount(float wet, float fresnel, float puddle) {
    return clamp(wet * fresnel * mix(0.065, 0.95, clamp(puddle, 0.0, 1.0)), 0.0, 0.6);
}
float cloudScattering(float cosine, float opticalDepth, float extinction) {
    float od = max(opticalDepth, 0.0) * max(extinction, 0.0);
    float direct = 0.82 * hgPhase(cosine, 0.76) + 0.12 * hgPhase(cosine, 0.92) + 0.06 * hgPhase(cosine, -0.25);
    float scattered = direct * exp(-od), weight = 0.35, attenuation = 0.5, anisotropy = 0.5;
    for (int i = 0; i < 2; ++i) {
        float phase = 0.85 * hgPhase(cosine, 0.76 * anisotropy) + 0.15 * hgPhase(cosine, -0.25 * anisotropy);
        scattered += weight * phase * exp(-od * attenuation);
        weight *= 0.35;
        attenuation *= 0.5;
        anisotropy *= 0.5;
    }
    return scattered;
}
vec3 exposedCloud(vec3 radiance, float exposure) {
    vec3 c = max(radiance * exposure, vec3(0.0));
    return c / (1.0 + luminance(c) * 0.12);
}
float starVisibility(float sunHeight, float skyBrightness) {
    return (1.0 - smoothstep(-0.20, -0.035, sunHeight)) * (1.0 - saturate(skyBrightness * 12.0));
}
vec3 pictureTools(vec3 c, vec4 tools) {
    c = max(c + tools.y * (1.0 - smoothstep(0.02, 0.3, luminance(c))), vec3(0.0));
    float y = luminance(c), soft = 0.5 + max(y - 0.5, 0.0) / (1.0 + max(y - 0.5, 0.0) * clamp(tools.z, 0.0, 1.0) * 2.0);
    if (y > 0.5) c *= soft / y;
    return pow(c, vec3(1.0 / clamp(tools.x, 0.5, 1.5)));
}
float sunDiscVisibility(vec2 center, vec2 radius) {
    if (any(lessThan(center, vec2(0.0))) || any(greaterThan(center, vec2(1.0)))) return 0.0;
    const vec2 offsets[5] = vec2[5](vec2(0.0), vec2(0.6, 0.0), vec2(-0.6, 0.0), vec2(0.0, 0.6), vec2(0.0, -0.6));
    float visible = 0.0;
    for (int i = 0; i < 5; ++i) {
        vec2 uv = center + offsets[i] * radius;
        if (all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0))))
            visible += skyMask(textureLod(sceneDepth, uv, 0.0).r) * 0.2;
    }
    return visible;
}
vec3 worldPoint(vec2 uv, float d) { return eye() + worldDirection(viewDirection(uv)) * viewDistance(d); }
vec2 projectDirection(vec3 rd) {
    vec3 v = vec3(dot(vec3(p.cam0.x, p.cam1.x, p.cam2.x), rd), dot(vec3(p.cam0.y, p.cam1.y, p.cam2.y), rd),
                  dot(vec3(p.cam0.z, p.cam1.z, p.cam2.z), rd));
    if (v.z >= -0.001) return vec2(-10.0);
    return vec2(v.x * p.proj.x / (-v.z) * 0.5 + 0.5, 0.5 - v.y * p.proj.y / (-v.z) * 0.5);
}
vec3 linearColor(vec3 c) { return mix(c / 12.92, pow(max((c + 0.055) / 1.055, vec3(0.0)), vec3(2.4)), step(vec3(0.04045), c)); }
vec3 displayColor(vec3 c) { return mix(c * 12.92, 1.055 * pow(max(c, vec3(0.0)), vec3(1.0 / 2.4)) - 0.055, step(vec3(0.0031308), c)); }
