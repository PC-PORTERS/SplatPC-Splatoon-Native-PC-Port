layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColor;
vec3 rotateAbout(vec3 v, vec3 axis, float a) {
    float c = cos(a), s = sin(a);
    return v * c + cross(axis, v) * s + axis * dot(axis, v) * (1.0 - c);
}
vec3 stars(vec3 d, float pixel) {
    vec3 q = rotateAbout(d, p.pole.xyz, -p.pole.w);
    const float scale = 260.0;
    vec3 g = q * scale, cell = floor(g), f = fract(g);
    vec3 result = vec3(0.0);
    float h = hash13(cell);
    if (h > 0.955) {
        vec3 center = vec3(hash13(cell + 1.7), hash13(cell + 4.1), hash13(cell + 8.3)) * 0.7 + 0.15;
        vec3 dv = f - center;
        dv -= q * dot(dv, q);
        float dist = length(dv) / scale;
        float sigma = max(pixel * 0.5, 0.0002);
        float mag = pow(hash13(cell + 12.9), 22.0) * 9.0 + 0.04;
        float twinkle = 0.85 + 0.15 * sin(p.sun.w * (2.0 + 5.0 * hash13(cell + 3.3)) + h * 50.0);
        vec3 tint = mix(vec3(1.0, 0.82, 0.66), vec3(0.78, 0.86, 1.0), hash13(cell + 6.6));
        result += tint * mag * twinkle * exp(-dist * dist / (2.0 * sigma * sigma));
    }
    vec3 galaxyPole = normalize(vec3(0.35, 0.45, 0.82));
    float band = exp(-pow(dot(q, galaxyPole) * 4.5, 2.0));
    float dust = textureLod(detailNoise, q * 0.9 + 0.5, 0.0).r;
    result += vec3(0.55, 0.6, 0.8) * band * smoothstep(0.35, 0.8, dust) * 0.012;
    return result;
}
vec3 moonDisc(vec3 d, float pixel) {
    const float radius = 0.0046;
    vec3 m = p.moon.xyz;
    float dist = acos(clamp(dot(d, m), -1.0, 1.0));
    float visible = smoothstep(-0.03, 0.02, m.y);
    vec3 halo = vec3(0.75, 0.82, 1.0) * (exp(-dist * 70.0) * 0.06 + exp(-dist * 14.0) * 0.012) * visible;
    if (dist > radius * 1.5) return halo;
    vec3 tx = normalize(cross(m, vec3(0.0, 1.0, 0.0))), ty = cross(tx, m);
    vec2 xy = vec2(dot(d - m, tx), dot(d - m, ty)) / radius;
    float rr = dot(xy, xy);
    float edge = 1.0 - smoothstep(1.0 - pixel / radius * 1.5, 1.0, sqrt(rr));
    vec3 n = normalize(xy.x * tx + xy.y * ty + sqrt(max(1.0 - rr, 0.0)) * m);
    float lit = saturate(dot(n, normalize(p.sun.xyz - m * 0.02)) * 1.4 + 0.03);
    float maria = 0.68 + 0.32 * smoothstep(0.3, 0.7, textureLod(detailNoise, vec3(xy * 0.22 + 0.5, 0.4), 0.0).r);
    return vec3(1.0, 0.97, 0.92) * lit * maria * edge * 0.65 * visible + halo * 0.35;
}
void main() {
    vec2 st = gl_FragCoord.xy * p.target.zw;
    vec3 d = normalize(worldDirection(viewDirection(st)));
    vec3 dSky = d;
    if (dSky.y < 0.004) {
        dSky.y = 0.004 + (-d.y) * 0.04;
        dSky = normalize(dSky);
    }
    float pixel = 2.0 / (p.proj.y * p.target.y);
    vec3 sunE = sunIlluminance(), moonE = moonIlluminance();
    float r = Rg + viewHeight;
    vec3 sky = skyView(dSky, false) * sunE + skyView(dSky, true) * moonE;
    float zenith = luminance(skyView(vec3(0.0, 1.0, 0.0), false) * sunE);
    float adapt = clamp(pow(p.exposure.y / max(zenith, 1e-7), 0.42), 1.0, 40.0);
    float scale = p.exposure.x * adapt;
    vec3 celestial = vec3(0.0);
    float cs = dot(d, p.sun.xyz), sunRadius = 0.0047;
    float sd = acos(clamp(cs, -1.0, 1.0));
    if (sd < sunRadius * 1.6 && d.y > -0.02) {
        float x = saturate(sd / sunRadius);
        float limb = 1.0 - 0.6 * (1.0 - sqrt(max(1.0 - x * x, 0.0)));
        float disc = 1.0 - smoothstep(1.0 - pixel / sunRadius, 1.0 + pixel / sunRadius, x);
        celestial += transmittance(r, d.y) * limb * disc * 60.0 / scale * sunE * p.wind.w;
    }
    float night = starVisibility(p.sun.y, luminance(sky) * scale);
    vec3 nightSky = vec3(0.0026, 0.0038, 0.0085) + cityGlow(d) * 0.35;
    vec3 backdrop = sky + celestial +
                    (moonDisc(d, pixel) +
                     stars(d, pixel) * night * smoothstep(0.03, 0.35, d.y) * transmittance(r, max(d.y, 0.02)) + nightSky) /
                        scale;
    if (d.y > 0.0 && p.wind.z > 0.0) {
        vec2 c = d.xz / (d.y + 0.08) * 0.35 + p.wind.xy * 0.004;
        float n = textureLod(detailNoise, vec3(c * vec2(0.6, 0.25), 0.15), 0.0).r * 0.6 +
                  textureLod(detailNoise, vec3(c * vec2(1.7, 0.6) + 0.3, 0.55), 0.0).g * 0.4;
        float veil = saturate(remap(n, 0.55, 0.95, 0.0, 1.0)) * p.wind.z * smoothstep(0.0, 0.2, d.y);
        vec3 lightCol = sunE * transmittance(Rg + 9.0, p.sun.y) * hgPhase(dot(d, p.sun.xyz), 0.6) * 1.6 +
                        skyView(vec3(0.0, 1.0, 0.0), false) * sunE * 0.8 + moonE * 0.02;
        backdrop = backdrop * (1.0 - veil * 0.35) + lightCol * veil * 0.5;
    }
    vec4 cl = cloudsAt(dSky);
    vec3 color = backdrop * cl.a * scale + exposedCloud(cl.rgb, scale);
    float lowSky = saturate(1.0 - p.sun.y * 4.5) * smoothstep(-0.1, 0.02, p.sun.y);
    if (p.storm.x > 0.001) {
        vec2 boltDir = p.storm.zw;
        vec2 dh = normalize(d.xz + vec2(1e-5, 0.0));
        float az = atan(dh.x * boltDir.y - dh.y * boltDir.x, dot(dh, boltDir));
        float el = asin(clamp(d.y, -1.0, 1.0));
        float top = 0.20, h = saturate(el / top);
        float path = 0.0, amp = 0.012;
        for (int o = 0; o < 4; ++o) {
            path += (hash12(vec2(floor(h * 6.0 * exp2(float(o))), p.storm.y + float(o))) - 0.5) * amp;
            amp *= 0.55;
        }
        float dist = abs(az - path) * cos(el);
        float core = exp(-dist * dist / (2.0 * pixel * pixel * 1.5)) * step(0.0, el) * step(el, top);
        float glow = exp(-dist * 40.0) * 0.15 * step(el, top + 0.05);
        vec3 boltColor = vec3(0.82, 0.86, 1.0);
        float inCloud = exp(-abs(az) * 2.0) * (1.0 - cl.a);
        color += boltColor * p.storm.x * (core * 30.0 + glow * 3.0 + inCloud * 2.5 + (1.0 - cl.a) * 0.6);
    }
    color = max(mix(vec3(luminance(color)), color, mix(1.0, 0.9, lowSky)), vec3(0.0));
    outColor = vec4(max(color, vec3(0.0)), 1.0);
}
