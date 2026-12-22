// Toon clouds (Picture tab; sky_dk.cpp): one quad per cloud, facing the camera. As gfx/vulkan/clouds.cpp kCloudVertex
#version 460
layout(std140, binding = 0) uniform Globals {
    vec4 view0, view1, view2, proj, sun, lit, sky, params, tune, extra;
} g;
struct Inst { vec4 center, shape, base; };
layout(std140, binding = 1) uniform Instances { Inst i[320]; } inst;
layout(location=0) out vec3 vWorld;
layout(location=1) flat out int vInst;
void main() {
    Inst c = inst.i[gl_InstanceID];
    vec2 corner = vec2((gl_VertexID & 1) != 0 ? 1.0 : -1.0, (gl_VertexID & 2) != 0 ? 1.0 : -1.0);
    float r = c.center.w * max(1.0, c.shape.x) * 1.6;
    vec3 mid = c.center.xyz + vec3(0, c.center.w * c.shape.x * 0.6, 0);
    vec3 right = vec3(g.view0.x, g.view1.x, g.view2.x);
    vec3 up = vec3(g.view0.y, g.view1.y, g.view2.y);
    vec3 p = mid + (corner.x * right + corner.y * up) * r;
    vec3 q = g.view0.xyz * p.x + g.view1.xyz * p.y + g.view2.xyz * p.z;
    float w = -q.z;
    gl_Position = vec4(q.x * g.proj.x, q.y * g.proj.y, g.extra.z * w, w);  // (deko3d's clip y points up)
    vWorld = p;
    vInst = gl_InstanceID;
}
