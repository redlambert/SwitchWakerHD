// Horizon haze (Picture tab; sky_dk.cpp): pulls the pale band low in the sky back toward the sky's own color, keeping
// a warm glow around a low sun. The same grade as gfx/vulkan/clouds.cpp kGradeFragment. Drawn with present_vsh.glsl
#version 460
layout(location = 0) in vec2 uv;  // row 0 at the top
layout(location = 0) out vec4 color;
layout(std140, binding = 0) uniform Sky {
    vec4 view0, view1, view2, proj, sun, lit, sky, params;
} g;
void main() {
    vec2 ndc = vec2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
    vec3 dc = normalize(vec3(ndc.x / g.proj.x, ndc.y / g.proj.y, -1.0));
    vec3 rd = vec3(dot(g.view0.xyz, dc), dot(g.view1.xyz, dc), dot(g.view2.xyz, dc));  // transpose(view) * dc
    float band = (1.0 - smoothstep(0.0, 0.32, rd.y)) * step(-0.02, rd.y);
    vec3 skyc = g.sky.rgb * mix(0.95, 1.12, clamp(rd.y * 4.0, 0.0, 1.0));
    float aroundSun = pow(clamp(dot(rd, g.sun.xyz), 0.0, 1.0), 6.0) * g.lit.w;
    float a = clamp(g.params.z, 0.0, 1.0) * band * (1.0 - aroundSun);
    color = vec4(skyc * a, a);
}
