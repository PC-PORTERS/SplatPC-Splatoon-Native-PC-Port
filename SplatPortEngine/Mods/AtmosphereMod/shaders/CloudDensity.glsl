float weatherAt(vec2 xz) {
    vec2 w = xz * 0.021 + p.wind.xy * 0.021;
    return textureLod(shapeNoise, vec3(w, 0.31), 0.0).r * 0.65 +
           textureLod(shapeNoise, vec3(w * 2.7 + 0.43, 0.77), 0.0).g * 0.35;
}
float density(vec3 q, float hf, bool detail) {
    float cover = p.clouds.x;
    if (cover <= 0.001) return 0.0;
    float field = weatherAt(q.xz);
    float closing = smoothstep(0.75, 1.0, cover) + p.clouds.y;
    float threshold = 1.0 - cover * mix(0.46, 0.62, saturate(closing)) - (field - 0.5) * (0.42 + 0.35 * cover);
    vec3 w = vec3(p.wind.x, 0.0, p.wind.y);
    vec3 evolve = vec3(0.0, p.cloudControl.x * 0.0009, 0.0);
    vec4 n = textureLod(shapeNoise, (q + w * 1.4) * 0.13 + evolve, 0.0);
    float lowFbm = n.g * 0.625 + n.b * 0.25 + n.a * 0.125;
    float base = remap(n.r, lowFbm - 1.0, 1.0, 0.0, 1.0);
    float rain = p.clouds.y;
    float profile = cloudHeightProfile(hf, rain);
    base = (base * profile - threshold) / max(1.0 - threshold, 0.05);
    if (base <= 0.0) return 0.0;
    if (detail) {
        vec3 dn = textureLod(detailNoise, (q + w * 2.0) * 1.3, 0.0).rgb;
        float highFbm = dn.r * 0.625 + dn.g * 0.25 + dn.b * 0.125;
        float fine = textureLod(detailNoise, (q + w * 2.0) * 3.9 + (dn - 0.5) * 0.35, 0.0).r;
        highFbm = highFbm * 0.72 + fine * 0.28;
        float erode = mix(highFbm, 1.0 - highFbm, saturate(hf * 6.0));
        base = remap(base, erode * 0.62, 1.0, 0.0, 1.0);
    }
    return saturate(base * 2.0) * (0.55 + 0.45 * cover) * mix(1.0, 0.55 + 0.9 * field, cover) * (1.0 + 2.2 * rain);
}

vec2 g_heroCenter = vec2(0.0);
float g_heroAmount = 0.0, g_heroTurn = 0.0;
float heroDensity(vec3 q) {
    float scale = max(p.hero.w, 0.01);
    vec2 d2 = (q.xz - g_heroCenter) / scale;
    d2 = vec2(cos(g_heroTurn) * d2.x - sin(g_heroTurn) * d2.y, sin(g_heroTurn) * d2.x + cos(g_heroTurn) * d2.y);
    float h = q.y / scale;
    if (h < 1.45 || h > 9.6 || dot(d2, d2) > 42.0) return 0.0;
    const vec4 lobes[22] = vec4[22](
        vec4(0.0, 0.0, 2.4, 3.2), vec4(2.6, 0.8, 2.3, 2.5), vec4(-2.7, -0.5, 2.2, 2.4), vec4(0.8, -2.3, 2.3, 2.3),
        vec4(-0.7, 2.2, 2.3, 2.2), vec4(3.6, -1.2, 2.1, 1.8), vec4(-3.4, 1.6, 2.0, 1.7),
        vec4(-2.0, -0.2, 4.1, 2.3), vec4(2.6, 0.3, 4.4, 2.4), vec4(0.0, 1.0, 4.0, 2.2), vec4(-3.6, 1.2, 3.5, 1.7),
        vec4(3.5, -1.0, 3.8, 1.9), vec4(-2.4, -0.4, 5.7, 1.7), vec4(2.0, 0.3, 6.1, 2.0), vec4(0.3, 0.5, 5.4, 1.7),
        vec4(3.0, 1.1, 5.4, 1.6), vec4(-1.2, 1.3, 6.2, 1.5), vec4(1.5, 0.4, 7.0, 1.4), vec4(2.6, 0.5, 6.9, 1.05),
        vec4(-2.7, -0.3, 6.7, 1.1), vec4(-1.3, 0.8, 7.1, 1.1), vec4(0.2, 1.0, 6.9, 1.2));
    vec3 r0 = vec3(d2.x, h, d2.y);
    vec3 w = vec3(p.wind.x, 0.0, p.wind.y) * 0.25 + vec3(0.0, p.cloudControl.x * 0.0006, 0.0);
    vec3 macroWarp = textureLod(detailNoise, (r0 + w) * 0.075 + vec3(0.13, 0.47, 0.71), 0.0).rgb - 0.5;
    vec3 billow = r0 + macroWarp * 1.15;
    float f = 0.0;
    for (int i = 0; i < 22; ++i) {
        vec3 c = vec3(lobes[i].x, lobes[i].z, lobes[i].y);
        f = max(f, 1.0 - length(billow - c) / lobes[i].w);
    }
    f *= smoothstep(1.45, 1.7, h);
    float n = textureLod(shapeNoise, (r0 + w) * 0.30, 0.0).r;
    vec3 detailPos = (r0 + w) * 1.4;
    vec3 warp = textureLod(detailNoise, detailPos * 0.37 + vec3(0.17, 0.43, 0.71), 0.0).rgb - 0.5;
    vec3 dn = textureLod(detailNoise, detailPos + warp * 0.24, 0.0).rgb;
    float fine = textureLod(detailNoise, detailPos * 3.7 + vec3(0.31, 0.67, 0.13), 0.0).b;
    float erosion = (1.0 - dot(dn, vec3(0.625, 0.25, 0.125))) * 0.18 + (1.0 - fine) * 0.065;
    float shape = f - (1.0 - n) * 0.24 - erosion * saturate(f * 4.0);
    return smoothstep(0.015, 0.19, shape) * g_heroAmount;
}
