// Cloud shadows (Picture tab; sky_dk.cpp): each pixel's place in the world from the depth buffer, the light followed up to
// the cloud layer, the picture darkened by the clouds there in two toon steps. The same as gfx/vulkan/clouds.cpp
// kShadowFragment (without its debug views). Drawn with present_vsh.glsl
#version 460
layout(std140, binding = 0) uniform G { vec4 view0, view1, view2, proj, sun, layer, look; } g;
layout(binding = 0) uniform sampler2D depthTex;
layout(std140, binding = 1) uniform Clouds { vec4 c[100]; } cl;
layout(location = 0) in vec2 uv;  // row 0 at the top
layout(location=0) out vec4 color;
float hash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float vnoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x), mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y);
}
void main() {
    vec2 ndc = vec2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    float d = texture(depthTex, uv).r;  // (nearest)
    if (d >= 0.99999) discard;
    float n = g.proj.z, f = g.proj.w;
    float zlin = n * f / (f - d * (f - n));  // GX2 depth is 0..1
    vec3 dc = vec3(ndc.x / g.proj.x, ndc.y / g.proj.y, -1.0);
    vec3 pc = dc * zlin;
    vec3 p = vec3(dot(g.view0.xyz, pc), dot(g.view1.xyz, pc), dot(g.view2.xyz, pc));  // transpose(view) * pc
    float wy = p.y + g.layer.z;
    vec3 L = g.sun.xyz;
    float t = (g.layer.x - wy) / max(L.y, 0.05);
    vec2 q = p.xz + L.xz * t;
    float cov = 0.0;
    for (int k = 0; k < int(g.layer.w); k++) {
        vec4 c = cl.c[k];
        vec2 dd = (q - c.xy) / c.z;
        float r2 = dot(dd, dd);
        if (r2 < 1.0) cov = max(cov, clamp(c.w * 1.3, 0.0, 1.0) * (1.0 - r2));
    }
    float nz = vnoise(q * 0.0011) * 0.6 + vnoise(q * 0.0034) * 0.4;
    cov = clamp((cov - 0.18 - (0.55 - nz) * 0.45) * 3.0, 0.0, 1.0);
    float sw = g.look.y;
    float shade = 0.45 * smoothstep(0.25 - sw, 0.25 + sw, cov) + 0.55 * smoothstep(0.6 - sw, 0.6 + sw, cov);
    float fade = 1.0 - smoothstep(12000.0, 22000.0, length(p.xz));
    float k = 1.0 - g.look.x * shade * fade * g.sun.w;
    if (k > 0.999) discard;
    color = vec4(k, k, k, 1.0);
}
