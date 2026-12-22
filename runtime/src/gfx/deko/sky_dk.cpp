// SPDX-License-Identifier: MPL-2.0
// SwitchWakerHD (this fork, Dec 21 2026): the sky passes of the Picture tab on deko3d: horizon haze, cloud shadows and
// toon clouds, after gfx/vulkan/clouds.cpp (the same shaders, the same places in the frame; cloud_proto.cpp has the
// game's side). All three are off by default; with all off the draw path asks one flag a draw and nothing else runs.
//
//   the game starts drawing its sky clouds (OP_CLOUDS_BEGIN)   haze: a full-screen pass over the sky buffer (half size)
//   its cloud cards (draws until OP_CLOUDS_END)                toon clouds: left out; Lite: ours into the sky buffer there
//   the draw that puts the sky buffer into the picture         noted; High: our clouds after it, behind everything nearer
//   the first read of the picture (the post effects)           cloud shadows: a full-screen pass over the picture before it
#include "sky_dk.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>

#include "../../cloud_noise.h"
#include "../../cloud_proto.h"
#include "../../cloud_scene.h"
#include "Cafe/HW/Latte/ISA/LatteReg.h"
#include "Cafe/HW/Latte/ISA/RegDefines.h"
#include "dk.h"
#include "dk_draw.h"
#include "dk_shaders.h"
#include "dk_surfaces.h"
#include "dk_sync.h"
#include "gfx/renderer.h"
#include "runtime.h"

namespace gfxdk {
bool g_skyOn = false;

namespace {
// the last draw's targets, kept while a sky pass is on (sky_after_draw)
struct Target {
    Surface* color = nullptr;
    uint32_t slice = 0;
    bool srgb = false;
    Surface* depth = nullptr;
    uint32_t depthSlice = 0;
    uint64_t frame = ~0ull;
    bool now() const { return color && frame == R.frame && color->img.valid; }
} g_last, g_picture, g_composite;
uint32_t g_skyAddr = 0, g_skySeq = 0, g_cloudsWanted = 0, g_shadowSeq = 0, g_cloudsSeq = 0;
uint64_t g_skyFrame = ~0ull;

constexpr uint32_t kUboAlign = DK_UNIFORM_BUF_ALIGNMENT;
constexpr uint32_t kNoiseSamplerId = 3;  // a reserved sampler (dk_surfaces.h): linear, repeating
constexpr uint32_t kMaxInstances = 320;  // cloud_vsh / cloud_fsh.glsl

bool upload_ubo(const void* data, uint32_t size, uint32_t bound, DkBufExtents& out) {
    StreamAlloc a = stream_alloc(bound, kUboAlign);
    if (!a) return false;
    memcpy(a.cpu, data, size);
    if (bound > size) memset(static_cast<uint8_t*>(a.cpu) + size, 0, bound - size);
    out = {a.gpu, bound};
    return true;
}

void set_view(uint32_t w, uint32_t h) {
    const DkViewport vp = {0.0f, 0.0f, float(w), float(h), 0.0f, 1.0f};
    const DkScissor sc = {0, 0, w, h};
    dkCmdBufSetViewports(R.cmd, 0, &vp, 1);
    dkCmdBufSetScissors(R.cmd, 0, &sc, 1);
}

// blending into the picture's colors only (its alpha stays): premultiplied, or multiplied by the shader's color
enum class Blend { Premultiplied, Multiply };
void pass_state(Blend blend, bool depthTest) {
    static const DkViewportSwizzle kIdentity = {DkSwizzle_PositiveX, DkSwizzle_PositiveY, DkSwizzle_PositiveZ, DkSwizzle_PositiveW};
    dkCmdBufSetViewportSwizzles(R.cmd, 0, &kIdentity, 1);
    dkCmdBufSetPrimitiveRestart(R.cmd, false, 0);
    DkRasterizerState rs;
    dkRasterizerStateDefaults(&rs);
    rs.cullMode = DkFace_None;
    dkCmdBufBindRasterizerState(R.cmd, &rs);
    DkColorState cs;
    dkColorStateDefaults(&cs);
    dkColorStateSetBlendEnable(&cs, 0, true);
    dkCmdBufBindColorState(R.cmd, &cs);
    DkColorWriteState cw;
    dkColorWriteStateDefaults(&cw);
    dkColorWriteStateSetMask(&cw, 0, DkColorMask_R | DkColorMask_G | DkColorMask_B);
    dkCmdBufBindColorWriteState(R.cmd, &cw);
    DkBlendState bs;
    dkBlendStateDefaults(&bs);
    if (blend == Blend::Premultiplied)
        dkBlendStateSetFactors(&bs, DkBlendFactor_One, DkBlendFactor_InvSrcAlpha, DkBlendFactor_Zero, DkBlendFactor_One);
    else
        dkBlendStateSetFactors(&bs, DkBlendFactor_Zero, DkBlendFactor_SrcColor, DkBlendFactor_Zero, DkBlendFactor_One);
    dkCmdBufBindBlendStates(R.cmd, 0, &bs, 1);
    DkDepthStencilState ds;
    dkDepthStencilStateDefaults(&ds);
    ds.depthTestEnable = depthTest;
    ds.depthWriteEnable = false;
    ds.depthCompareOp = DkCompareOp_Lequal;
    dkCmdBufBindDepthStencilState(R.cmd, &ds);
}

// the barriers a draw into `t` sampling `sampled` needs, then the targets
void begin_pass(const char* what, const Target& t, bool withDepth, Surface* sampled) {
    if (g_traceFrame) trace_event("%s into %08X %ux%u", what, t.color->addr, t.color->img.pw, t.color->img.ph);
    gpu_pass_mark(what, t.color, withDepth ? t.depth : nullptr);
    forget_state();  // the game's next draw binds its targets, shaders and state again
    std::array<Surface*, 8> colors{};
    colors[0] = t.color;
    before_write(t.color);
    sync_draw_begin();
    if (sampled) sync_draw_sample(sampled);
    sync_draw_check(colors, withDepth ? t.depth : nullptr, false, false);
    commit_descriptors();
    DkImageView color, depth;
    target_view(t.color, 0, t.slice, &color, t.srgb);
    const DkImageView* views[] = {&color};
    if (withDepth) {
        target_view(t.depth, 0, t.depthSlice, &depth);
        if (sync_zcull_bind(t.depth, t.depthSlice)) {
            sync_zcull_dropped();
            dkCmdBufBarrier(R.cmd, DkBarrier_None, DkInvalidateFlags_Zcull);
        }
    }
    dkCmdBufBindRenderTargets(R.cmd, views, 1, withDepth ? &depth : nullptr);
    sync_draw_mark(colors, withDepth ? t.depth : nullptr, false);
    set_view(t.color->img.pw, t.color->img.ph);
    dkCmdBufBindVtxAttribState(R.cmd, nullptr, 0);
    dkCmdBufBindVtxBufferState(R.cmd, nullptr, 0);
}
void end_pass(const Target& t) {
    mark_gpu_written(t.color);
    forget_state();
}

bool full_screen_shaders(ShaderId fs) {
    const DkShader *v = present_vertex_shader(), *f = shader(fs);
    if (!v || !f) return false;
    const DkShader* sh[] = {v, f};
    dkCmdBufBindShaders(R.cmd, DkStageFlag_GraphicsMask, sh, 2);
    return true;
}

// ---------------------------------------------------------------- horizon haze
void haze(uint32_t seq, float reduce) {
    static uint64_t missed = 0;
    if (!g_last.now()) {
        if (missed++ % 600 == 0) LOG("[sky] horizon haze: the sky's target is not known (%llu times)", (unsigned long long)missed);
        return;
    }
    if (!present_vertex_shader() || !shader(kHazeFs)) return;
    cloud_proto::SkyFrame g;
    cloud_proto::sky_frame(*cloud_proto::snapshot(seq), float(g_last.color->width) / float(g_last.color->height), reduce, g);
    DkBufExtents ubo;
    if (!upload_ubo(&g, sizeof g, 256, ubo)) return;
    begin_pass("horizon haze", g_last, false, nullptr);
    pass_state(Blend::Premultiplied, false);
    full_screen_shaders(kHazeFs);
    dkCmdBufBindUniformBuffers(R.cmd, DkStage_Fragment, 0, &ubo, 1);
    dkCmdBufDraw(R.cmd, DkPrimitive_Triangles, 3, 1, 0, 0);
    end_pass(g_last);
    static bool said = false;
    if (!said) said = true, LOG("[sky] horizon haze drawn into %08X %ux%u (%.0f%% kept)", g_last.color->addr, g_last.color->img.pw, g_last.color->img.ph, 100.0 * (1.0 - reduce));
}

// ---------------------------------------------------------------- cloud shadows
struct ShadowGlobals { float view[12], proj[4], sun[4], layer[4], look[4]; };
void shadows_now() {
    const uint32_t seq = g_shadowSeq;
    g_shadowSeq = 0;
    const Target& t = g_picture;
    if (!t.now() || !t.depth || !t.depth->img.valid || !t.depth->fmt.depth || !present_vertex_shader() || !shader(kCloudShadowFs)) return;
    const cloud_proto::Snapshot& s = *cloud_proto::snapshot(seq);
    ShadowGlobals g{};
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++) g.view[c * 4 + r] = s.viewRot[r * 4 + c];
    const float aspect = float(t.color->width) / float(t.color->height);
    const float f = 1.0f / std::tan(s.fovy * 0.5f * 3.14159265f / 180.0f);
    g.proj[0] = f / aspect, g.proj[1] = f, g.proj[2] = s.viewNear, g.proj[3] = s.viewFar;
    cloud_proto::SkyFrame sf;
    cloud_proto::sky_frame(s, aspect, 0, sf);
    for (int i = 0; i < 4; i++) g.sun[i] = sf.sun[i];
    const int n = std::clamp(s.nShadow, 0, 100);
    if (!n || sf.sun[3] <= 0.0f) return;  // no cloud to cast one, or night
    g.layer[0] = 6000.0f, g.layer[1] = 24000.0f, g.layer[2] = s.eye[1], g.layer[3] = float(n);
    static const float dark = [] { const char* e = getenv("WWHD_CLOUD_SHADOW_DARKNESS"); return e && *e ? float(atof(e)) : 0.35f; }();
    g.look[0] = dark * (1.0f - 0.7f * sf.lit[3]) * std::clamp(1.0f - 0.6f * s.strength, 0.3f, 1.0f);
    g.look[1] = 0.04f;
    DkBufExtents ubo[2];
    if (!upload_ubo(&g, sizeof g, 256, ubo[0]) || !upload_ubo(s.shadow, uint32_t(n) * 16, 1792, ubo[1])) return;  // (100 vec4 = 1600)
    begin_pass("cloud shadows", t, false, t.depth);
    pass_state(Blend::Multiply, false);
    full_screen_shaders(kCloudShadowFs);
    dkCmdBufBindUniformBuffers(R.cmd, DkStage_Fragment, 0, ubo, 2);
    const DkResHandle tex = dkMakeTextureHandle(t.depth->img.imageId, kPresentNearestSamplerId);
    dkCmdBufBindTextures(R.cmd, DkStage_Fragment, 0, &tex, 1);
    dkCmdBufDraw(R.cmd, DkPrimitive_Triangles, 3, 1, 0, 0);
    end_pass(t);
    static bool said = false;
    if (!said) said = true, LOG("[sky] cloud shadows drawn into %08X %ux%u (depth %08X, %d clouds)", t.color->addr, t.color->img.pw, t.color->img.ph, t.depth->addr, n);
}

// ---------------------------------------------------------------- toon clouds
// their 64 x 64 x 64 noise: made on a thread of its own (it takes a while), then copied in once, a part a frame
struct Noise {
    std::atomic<int> state{0};  // 0 nothing, 1 being made, 2 made, 3 on the GPU, 4 no memory for it
    std::vector<uint8_t> data;
    DkImage image{};
    uint32_t imageId = 0, slices = 0;
} g_noise;
bool noise_ready() {
    const int state = g_noise.state.load(std::memory_order_acquire);
    if (state == 3) return true;
    if (state == 0) {
        g_noise.state.store(1, std::memory_order_relaxed);
        std::thread([] {
            g_noise.data = cloud_noise::rg8();
            g_noise.state.store(2, std::memory_order_release);
        }).detach();
        return false;
    }
    if (state == 1 || state == 4) return false;
    constexpr uint32_t N = cloud_noise::kSize, kPart = 16;
    static ImageAlloc mem;
    if (!g_noise.imageId) {
        DkImageLayoutMaker m;
        dkImageLayoutMakerDefaults(&m, R.device);
        m.type = DkImageType_3D;
        m.format = DkImageFormat_RG8_Unorm;
        m.dimensions[0] = m.dimensions[1] = m.dimensions[2] = N;
        DkImageLayout layout;
        dkImageLayoutInitialize(&layout, &m);
        try {
            mem = image_alloc(uint32_t(dkImageLayoutGetSize(&layout)), dkImageLayoutGetAlignment(&layout));
        } catch (const std::exception& e) {  // (the image heap full: the game's own clouds stay)
            LOG("[clouds] no memory for the toon clouds' noise: %s", e.what());
            g_noise.state.store(4, std::memory_order_relaxed);
            return false;
        }
        dkImageInitialize(&g_noise.image, &layout, mem.block, mem.offset);
        g_noise.imageId = image_descriptor_alloc();
        DkImageView v;
        dkImageViewDefaults(&v, &g_noise.image);
        image_descriptor_write(g_noise.imageId, v);
        DkSampler s;
        dkSamplerDefaults(&s);
        s.minFilter = s.magFilter = DkFilter_Linear;
        s.wrapMode[0] = s.wrapMode[1] = s.wrapMode[2] = DkWrapMode_Repeat;
        DkSamplerDescriptor d;
        dkSamplerDescriptorInitialize(&d, &s);
        dkCmdBufPushData(R.cmd, sampler_descriptors() + kNoiseSamplerId * sizeof(DkSamplerDescriptor), &d, sizeof d);
        dkCmdBufBarrier(R.cmd, DkBarrier_None, DkInvalidateFlags_Descriptors);
    }
    static uint64_t partFrame = ~0ull;
    if (partFrame == R.frame) return false;
    partFrame = R.frame;
    const uint32_t bytes = N * N * kPart * 2;
    StreamAlloc a = stream_alloc(bytes, 256);
    if (!a) return false;
    memcpy(a.cpu, g_noise.data.data() + size_t(g_noise.slices) * N * N * 2, bytes);
    sync_transfer_begin(true);
    DkImageView v;
    dkImageViewDefaults(&v, &g_noise.image);
    const DkCopyBuf src = {a.gpu, N * 2, N * N * 2};  // bytes a row, bytes a layer
    const DkImageRect rect = {0, 0, g_noise.slices, N, N, kPart};
    dkCmdBufCopyBufferToImage(R.cmd, &src, &v, &rect, 0);
    sync_transfer_end();
    forget_state();
    if ((g_noise.slices += kPart) < N) return false;
    std::vector<uint8_t>().swap(g_noise.data);
    g_noise.state.store(3, std::memory_order_release);
    LOG("[clouds] the toon clouds' noise is on the GPU");
    return true;
}

void draw_clouds(uint32_t seq, const Target& t, bool depthTested) {
    if (!t.now() || !shader(kCloudVs) || !shader(kCloudFs)) return;
    const bool withDepth = depthTested && t.depth && t.depth->img.valid && t.depth->img.pw >= t.color->img.pw && t.depth->img.ph >= t.color->img.ph;
    if (depthTested && !withDepth) return;  // (without the depth test they would be drawn over everything)
    static cloud_scene::Globals g;
    static std::vector<cloud_scene::Inst> inst;
    cloud_scene::build(*cloud_proto::snapshot(seq), float(t.color->width) / float(t.color->height), cloud_proto::mode(), withDepth, R.frame, g, inst);
    if (inst.empty()) return;
    if (inst.size() > kMaxInstances) inst.erase(inst.begin(), inst.end() - kMaxInstances);  // the nearest kept
    DkBufExtents ubo[2];
    if (!upload_ubo(&g, sizeof g, 256, ubo[0]) ||
        !upload_ubo(inst.data(), uint32_t(inst.size() * sizeof(cloud_scene::Inst)), uint32_t(sizeof(cloud_scene::Inst)) * kMaxInstances, ubo[1]))
        return;
    begin_pass("toon clouds", t, withDepth, nullptr);
    pass_state(Blend::Premultiplied, withDepth);
    const DkShader* sh[] = {shader(kCloudVs), shader(kCloudFs)};
    dkCmdBufBindShaders(R.cmd, DkStageFlag_GraphicsMask, sh, 2);
    dkCmdBufBindUniformBuffers(R.cmd, DkStage_Vertex, 0, ubo, 2);
    dkCmdBufBindUniformBuffers(R.cmd, DkStage_Fragment, 0, ubo, 2);
    const DkResHandle tex = dkMakeTextureHandle(g_noise.imageId, kNoiseSamplerId);
    dkCmdBufBindTextures(R.cmd, DkStage_Fragment, 0, &tex, 1);
    dkCmdBufDraw(R.cmd, DkPrimitive_TriangleStrip, 4, uint32_t(inst.size()), 0, 0);
    end_pass(t);
    static int said = 0;
    if (const int tier = cloud_proto::tier(); said != tier)
        said = tier, LOG("[clouds] toon clouds (%s) drawn into %08X %ux%u: %zu", depthTested ? "High" : "Lite", t.color->addr, t.color->img.pw, t.color->img.ph, inst.size());
}
}  // namespace

void sky_frame_start() {
    g_skyOn = render::horizon_haze() < 1.0f || render::cloud_shadows() || cloud_proto::mode() == cloud_proto::kSdf;
}

void sky_clouds_begin(const uint32_t* regs, uint32_t seq) {
    if (!g_skyOn || !frame_open()) return;
    // (the sky buffer is the last draw's target, as the pass open on the other renderers; the bound one is logged if not)
    static int odd = 0;
    if (const uint32_t bound = regs[mmCB_COLOR0_BASE] << 8; g_last.now() && bound != g_last.color->addr && odd++ < 6)
        LOG("[sky] the sky's target: last drawn %08X, bound %08X", g_last.color->addr, bound);
    if (g_last.now()) g_skyAddr = g_last.color->addr, g_skySeq = seq, g_skyFrame = R.frame;
    // (the game's own cards stay until the noise is there)
    g_cloudsWanted = cloud_proto::mode() == cloud_proto::kSdf && noise_ready() ? seq : 0;
    if (const float reduce = 1.0f - render::horizon_haze(); reduce > 0.0f) haze(seq, reduce);
}

bool sky_before_draw(const uint32_t* r, const Shader* ps, Surface* color, uint32_t slice, bool srgb, Surface* depth, uint32_t depthSlice) {
    if (g_skyFrame != R.frame) return false;
    if (g_cloudsSeq) {  // the draw before this one put the sky into the picture
        const uint32_t seq = g_cloudsSeq;
        g_cloudsSeq = 0;
        draw_clouds(seq, g_composite, true);
    }
    // the game's own cloud cards, left out while toon clouds take their place
    if (cloud_proto::g_active_seq && cloud_proto::mode() == cloud_proto::kSdf && g_noise.state.load(std::memory_order_relaxed) == 3) {
        if (cloud_proto::tier() == 1 && g_cloudsWanted && color && color->addr == g_skyAddr) {  // Lite: into the half-size sky
            const uint32_t seq = g_cloudsWanted;
            g_cloudsWanted = 0;
            draw_clouds(seq, {color, slice, srgb, nullptr, 0, R.frame}, false);
        }
        return true;
    }
    if (!g_cloudsWanted && !render::cloud_shadows()) return false;
    bool samplesSky = false, readsPicture = false;
    if (ps)
        for (uint32_t i = 0; i < ps->texCount; i++) {
            const uint32_t addr = r[Latte::REGADDR::SQ_TEX_RESOURCE_WORD0_N_PS + ps->texUnit[i] * 7 + 2] << 8;
            if (addr && addr == g_skyAddr) samplesSky = true;
            if (g_shadowSeq && addr && g_picture.color && addr == g_picture.color->addr) readsPicture = true;
        }
    // (a depth-only draw into the picture's depth buffer rewrites what the shadows read)
    if (g_shadowSeq && !color && depth && g_picture.depth && depth->addr == g_picture.depth->addr) readsPicture = true;
    if (readsPicture) shadows_now();
    if (samplesSky && color) {
        const Target t{color, slice, srgb, depth, depthSlice, R.frame};
        if (g_cloudsWanted) g_cloudsSeq = g_cloudsWanted, g_composite = t, g_cloudsWanted = 0;
        if (render::cloud_shadows() && depth && g_skySeq) g_picture = t, g_shadowSeq = g_skySeq, g_skySeq = 0;
    }
    return false;
}

void sky_after_draw(Surface* color, uint32_t slice, bool srgb, Surface* depth, uint32_t depthSlice) {
    g_last = {color, slice, srgb, depth, depthSlice, R.frame};
}
}  // namespace gfxdk
