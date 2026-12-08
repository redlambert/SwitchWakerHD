#pragma once
// (Dec 7 2026, build 19) The sun's shadow map left out while a mod asks for it: Link's color picker mode (mods/
// link_appearance_port.cpp) sets `off` while its page is open at Link's spot, so the tree's shadow there doesn't keep
// the sunlight (and the cel-shading band it gives him) off Link. The renderer (gfx/deko/draw.cpp) then skips the draws
// into the map (a depth-only 1024 x 1024 target); its clears still run, so the map is empty: nothing is shadowed.
#include <atomic>

namespace shadow_switch {
inline std::atomic<bool> off{false};
inline std::atomic<unsigned> left_out{0};  // draws left out since `off` was last set (for the log)
}  // namespace shadow_switch
