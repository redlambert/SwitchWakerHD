// Toon clouds (Picture tab; sky_dk.cpp): each cloud raymarched against a few smooth-joined spheres, shaded in hard toon
// bands. As gfx/vulkan/clouds.cpp kCloudFragment, without an early return from main (uam)
#version 460
layout(std140, binding = 0) uniform Globals {
    vec4 view0, view1, view2, proj, sun, lit, sky, params, tune, extra;
} g;
struct Inst { vec4 center, shape, base; };
layout(std140, binding = 1) uniform Instances { Inst i[320]; } inst;
layout(binding = 0) uniform sampler3D noiseTex;
layout(location=0) in vec3 vWorld;
layout(location=1) flat in int vInst;
layout(location=0) out vec4 outColor;
float sat1(float x) { return clamp(x, 0.0, 1.0); }
float hash1(float n) { return fract(sin(n) * 43758.5453); }
float smin(float a, float b, float k) {
    float h = clamp(0.5 + 0.5 * (b - a) / k, 0.0, 1.0);
    return mix(b, a, h) - k * h * (1.0 - h);
}

// ---- shared toon shading: 3 hard bands, warm lit / cool shadow with a height-gradient ambient
// (sky above, sea bounce below: Cumulus' ambient idea), sun-side rim and a forward-scatter silver lining
struct Shade { vec3 lit, mid, shadow, rim; };
Shade palette(vec3 base, float far) {
    Shade s;
    float storm = g.sky.w, warm = g.lit.w;
    float luma = dot(base, vec3(0.3, 0.59, 0.11));
    // whiter at noon, the palette's own colour (gold, pink) when the sun is low
    float sat = mix(g.tune.y, 1.0, warm);
    vec3 lit = mix(vec3(luma), base, sat);
    // full brightness by day; at night the palette's own (dark) level
    float mx = max(max(base.r, max(base.g, base.b)), 1e-3);
    lit = lit / max(max(lit.r, max(lit.g, lit.b)), 1e-3) * mix(min(mx * 1.15, 1.0), 1.0, g.sun.w);
    lit *= 1.0 - 0.45 * storm;
    vec3 skyAmb = mix(g.sky.rgb, vec3(1.0), 0.42 * g.sun.w);  // no white ambient at night
    s.lit = lit;
    s.shadow = mix(lit * g.tune.z, skyAmb * mix(0.95, 0.55, storm), 0.48);
    s.mid = mix(lit * g.tune.w, skyAmb, 0.10);
    // low sun: golden-pink lit side, lavender shadows (warm/cool contrast)
    s.lit = mix(s.lit, s.lit * vec3(1.0, 0.82, 0.62) + vec3(0.0, 0.02, 0.04), warm * 0.8);
    s.shadow = mix(s.shadow, s.shadow * vec3(0.80, 0.66, 0.92), warm);
    s.mid = mix(s.mid, s.mid * vec3(0.95, 0.80, 0.82), warm * 0.5);
    s.mid = mix(s.mid, s.mid * vec3(1.0, 0.86, 0.80), warm * 0.8);
    s.rim = min(mix(lit * 1.08 + 0.04, vec3(1.0, 0.86, 0.55), warm), vec3(1.0));
    vec3 haze = mix(g.sky.rgb, vec3(1.0), 0.55 * g.sun.w);
    float f = far * 0.32;
    s.lit = mix(s.lit, haze, f), s.mid = mix(s.mid, haze, f), s.shadow = mix(s.shadow, haze, f), s.rim = mix(s.rim, haze, f * 0.5);
    return s;
}
vec3 toon(Shade c, vec3 n, vec3 nDetail, vec3 rd, float height, float shadowTerm) {
    vec3 L = g.sun.xyz;
    float ndl = dot(n, L) * 0.5 + 0.5;
    float hw = 0.4 * (1.0 - 0.75 * g.lit.w);  // a low sun lights the sides it faces, not every top
    float lightv = (ndl * (1.0 - hw) + height * hw) * mix(0.45, 1.0, shadowTerm);
    float sw = g.params.x;
    vec3 col = mix(c.shadow, c.mid, smoothstep(0.26 - sw, 0.26 + sw, lightv));
    col = mix(col, c.lit, smoothstep(0.40 - sw, 0.40 + sw, lightv));
    // sea bounce under the base: cooler, a little lighter than the side shadow
    float down = smoothstep(-0.3, -0.8, n.y);
    col = mix(col, c.shadow * vec3(0.94, 1.0, 1.06), down * 0.7);
    // rim and silver lining: silhouette x light side; much stronger looking toward a low sun
    // silhouette from the smooth normal (outer edges only), nudged by the detail normal for a frayed line
    float facing = sat1(dot(normalize(mix(n, nDetail, 0.25)), -rd));
    float toward = sat1(dot(rd, L));
    float fwd = 0.5 + 3.0 * pow(toward, 2.0) * (0.3 + 0.7 * g.lit.w);
    float rim = pow(1.0 - facing, 2.5) * sat1(dot(n, L) + 0.55) * fwd * g.sun.w;
    col = mix(col, c.rim, smoothstep(0.32 - sw, 0.32 + sw, rim));
    return col;
}

// ---- C: one impostor per cloud, raymarched against smooth-unioned spheres
float blobs(vec3 p, float hs, float seed) {
    float d = 1e9;
    for (int i = 0; i < 4; i++) {  // base row
        float fi = float(i);
        float x = -0.85 + fi * 0.57 + (hash1(seed + fi) - 0.5) * 0.25;
        float r = 0.42 + hash1(seed + fi + 7.0) * 0.16;
        float z = (hash1(seed + fi + 13.0) - 0.5) * 0.35;
        d = smin(d, length(p - vec3(x, r * 0.75 * hs, z)) - r, 0.12);
    }
    for (int i = 0; i < 3; i++) {  // middle
        float fi = float(i);
        float x = -0.5 + fi * 0.5 + (hash1(seed + fi + 21.0) - 0.5) * 0.3;
        float r = 0.36 + hash1(seed + fi + 29.0) * 0.18;
        float y = (0.55 + hash1(seed + fi + 37.0) * 0.25) * hs;
        d = smin(d, length(p - vec3(x, y, (hash1(seed + fi + 41.0) - 0.5) * 0.3)) - r, 0.1);
    }
    for (int i = 0; i < 2; i++) {  // crown
        float fi = float(i);
        float cx = (hash1(seed + 53.0 + fi) - 0.5) * 0.7;
        d = smin(d, length(p - vec3(cx, (0.95 + hash1(seed + 59.0 + fi) * 0.25) * hs, 0.0)) -
                    (0.26 + hash1(seed + 61.0 + fi) * 0.12), 0.1);
    }
    return max(d, -(p.y - 0.06));  // flat base
}
float sdf(vec3 p, float hs, float seed, float amp, float ero) {
    float d = blobs(p, hs, seed) + ero;
    if (d > 0.35) return d;
    vec3 np = p * 0.8 + vec3(seed * 0.37, 0.0, seed * 0.11);
    float n = texture(noiseTex, np).g * 0.6 + texture(noiseTex, np * 2.7).r * 0.4;
    return d + (0.5 - n) * amp;
}
void main() {
    Inst c = inst.i[vInst];
    float hs = c.shape.x, seed = c.shape.y, amp = g.params.y;
    float ero = (1.0 - sat1(c.shape.z * 1.25)) * 0.55;  // the game's fade erodes the shape
    vec3 rd = normalize(vWorld);
    vec3 ro = -c.center.xyz / c.center.w;
    vec3 bc = vec3(0, 0.6 * hs, 0);
    float br = 1.5 * max(1.0, hs);
    vec3 oc = ro - bc;
    float b = dot(oc, rd), cc = dot(oc, oc) - br * br, h = b * b - cc;
    if (h < 0.0) discard;
    h = sqrt(h);
    float t = max(-b - h, 0.0), t1 = -b + h;
    float dmin = 1e9, tmin = t;
    bool hit = false;
    vec3 p;
    float eps = 0.0015 * t;
    for (int i = 0; i < int(g.extra.x) && t < t1; i++) {
        p = ro + rd * t;
        float d = sdf(p, hs, seed, amp, ero);
        if (d < dmin) { dmin = d; tmin = t; }
        if (d < eps) { hit = true; break; }
        t += max(d * 0.8, 0.008);
    }
    Shade pal = palette(c.base.rgb, c.shape.w);
    if (!hit) {  // frayed fringe just outside the surface
        float fw = g.tune.x;
        if (dmin > fw) discard;
        vec3 q = ro + rd * tmin;
        float n = texture(noiseTex, q * 1.9 + seed).g;
        float a = (1.0 - dmin / fw) * smoothstep(0.4, 0.7, n);
        if (a < 0.05) discard;
        a = sat1(a * 2.0) * sat1(c.shape.z * 4.0);
        vec3 col = mix(pal.mid, pal.lit, sat1(q.y / (1.2 * hs)));
        outColor = vec4(col * a, a);
    } else {
    vec3 nb = normalize(vec3( 1, -1, -1) * blobs(p + vec3( 1, -1, -1) * 0.06, hs, seed) +
                          vec3(-1, -1,  1) * blobs(p + vec3(-1, -1,  1) * 0.06, hs, seed) +
                          vec3(-1,  1, -1) * blobs(p + vec3(-1,  1, -1) * 0.06, hs, seed) +
                          vec3( 1,  1,  1) * blobs(p + vec3( 1,  1,  1) * 0.06, hs, seed));
    vec3 nd = nb;
    if (g.extra.y < 0.5) {
        const float e = 0.01;
        nd = normalize(vec3( 1, -1, -1) * sdf(p + vec3( 1, -1, -1) * e, hs, seed, amp, ero) +
                       vec3(-1, -1,  1) * sdf(p + vec3(-1, -1,  1) * e, hs, seed, amp, ero) +
                       vec3(-1,  1, -1) * sdf(p + vec3(-1,  1, -1) * e, hs, seed, amp, ero) +
                       vec3( 1,  1,  1) * sdf(p + vec3( 1,  1,  1) * e, hs, seed, amp, ero));
    }
    vec3 n = normalize(mix(nb, nd, 0.15));
    float sh = 1.0;
    if (g.params.w > 0.0) {  // self-shadow: soft-shadow march toward the light through the blob field
        float ts = 0.06;
        for (int i = 0; i < int(g.params.w); i++) {
            float dd = blobs(p + g.sun.xyz * ts, hs, seed);
            sh = min(sh, sat1(6.0 * dd / ts + 0.5));
            ts += max(dd, 0.08);
        }
    }
    vec3 col = toon(pal, n, nd, rd, sat1(p.y / (1.1 * hs)), sh);
    float a = sat1(c.shape.z * 6.0);
    outColor = vec4(col * a, a);
    }
}
