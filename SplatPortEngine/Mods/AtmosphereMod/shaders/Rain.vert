layout(location = 0) out vec2 dropUV;
layout(location = 1) out vec3 dropWorld;
layout(location = 2) flat out float roofHeight;
layout(location = 3) flat out float dropAlpha;
layout(location = 4) flat out int splash;
vec2 coverUv(vec3 at) { return (at.xz + at.y * vec2(18.0, 5.0) / 140.0 - p.cover.xy) * p.cover.zw; }
float coverHeight(vec3 at) {
    vec2 uv = coverUv(at);
    if (p.cover.z <= 0.0 || any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) return -100000.0;
    return textureLod(rainCover, uv, 0.0).r;
}
void main() {
    const vec2 corners[6] = vec2[6](vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1), vec2(1, 1), vec2(-1, 1));
    vec2 corner = corners[gl_VertexIndex % 6];
    splash = gl_VertexIndex >= 6 ? 1 : 0;
    int grid = int(p.effects.z), index = gl_InstanceIndex;
    vec2 wind = vec2(18, 5), drift = wind * p.sun.w;
    vec2 cell = floor((eye().xz - drift) / 6.0) + vec2(index % grid, index / grid) - float(grid / 2);
    float seed = hash13(vec3(cell, 19.3));
    vec2 jitter = vec2(hash13(vec3(cell, 2.1)), hash13(vec3(cell, 7.3))) * 6.0;
    float y = floor(eye().y / 128.0) * 128.0 - 128.0 + mod(seed * 512.0 - p.sun.w * 140.0, 512.0);
    vec3 at = vec3(cell.x * 6.0 + jitter.x + drift.x, y, cell.y * 6.0 + jitter.y + drift.y);
    roofHeight = coverHeight(at);
    vec3 velocity = vec3(18, -140, 5), axis = normalize(velocity);
    vec3 right = cross(axis, normalize(eye() - at));
    right = length(right) > 0.001 ? normalize(right) : vec3(1, 0, 0);
    float opacity = smoothstep(0.0, 0.15, p.clouds.y - seed * 0.65);
    if (splash == 0) {
        dropWorld = at + right * corner.x * (0.018 + seed * 0.015) + axis * corner.y * (0.5 + seed * 0.4);
        opacity *= float(dropWorld.y >= roofHeight && roofHeight > -99999.0);
    } else {
        float age = (roofHeight - y) / 140.0;
        vec2 invariant = at.xz + wind * y / 140.0;
        vec2 impact = invariant - wind * roofHeight / 140.0;
        float radius = 0.15 + clamp(age, 0.0, 0.18) * 5.0;
        dropWorld = vec3(impact.x + corner.x * radius, roofHeight + 0.04, impact.y + corner.y * radius);
        opacity *= float(age >= 0.0 && age < 0.18 && roofHeight > -99999.0) * (1.0 - clamp(age / 0.18, 0.0, 1.0));
    }
    dropUV = corner;
    dropAlpha = opacity;
    vec3 q = dropWorld - eye();
    vec3 v = vec3(dot(vec3(p.cam0.x, p.cam1.x, p.cam2.x), q),
                  dot(vec3(p.cam0.y, p.cam1.y, p.cam2.y), q),
                  dot(vec3(p.cam0.z, p.cam1.z, p.cam2.z), q));
    float z = -v.z, a = p.proj.w / (p.proj.w - p.proj.z);
    gl_Position = vec4(v.x * p.proj.x, -v.y * p.proj.y, a * z - a * p.proj.z, z);
    if (opacity <= 0.001 || z <= p.proj.z) gl_Position = vec4(2, 2, 2, 1);
}
