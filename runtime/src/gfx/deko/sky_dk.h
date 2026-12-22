// SwitchWakerHD (this fork, Dec 21 2026): horizon haze, cloud shadows and toon clouds on deko3d (sky_dk.cpp)
#pragma once
#include <cstdint>

namespace gfxdk {
struct Surface;
struct Shader;
extern bool g_skyOn;     // one of them is on in this frame (render thread)
void sky_frame_start();  // once a frame
void sky_clouds_begin(const uint32_t* regs, uint32_t seq);  // the game begins its sky clouds (render table)
// draw.cpp, with g_skyOn only. Once a draw's targets are known, before its textures are bound: true: the draw is one of
// the game's cloud cards and toon clouds take its place. Then after a recorded draw, its targets
bool sky_before_draw(const uint32_t* regs, const Shader* ps, Surface* color, uint32_t slice, bool srgb, Surface* depth, uint32_t depthSlice);
void sky_after_draw(Surface* color, uint32_t slice, bool srgb, Surface* depth, uint32_t depthSlice);
}  // namespace gfxdk
