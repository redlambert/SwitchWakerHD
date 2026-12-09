#pragma once
// (Dec 7 2026, build 19) The sun's shadow map left out while a mod asks for it: Link's color picker mode (mods/
// link_appearance_port.cpp) sets `off` while its page is open at Link's spot, so the tree's shadow there doesn't keep
// the sunlight (and the cel-shading band it gives him) off Link. The renderer (gfx/deko/draw.cpp) then skips the draws
// into the map (a depth-only 1024 x 1024 target); its clears still run, so the map is empty: nothing is shadowed.
//
// (Dec 8 2026, build 35) `lift`: how far every shadow on screen is lightened toward lit, 0 (the game's shadows) .. 1
// (no shadows), for the fade between the sun's shadows and the ones cast from LinkLight. Set by the colour page with
// the camera's swing; the renderer applies it right after each draw of the agl shadow prepass (the screen-space
// shadow buffer, green = lit), so every shadow fades the same way, buildings', trees', Link's and the Fdai's
#include <atomic>
#include <cstdint>

namespace shadow_switch {
inline std::atomic<bool> off{false};
inline std::atomic<unsigned> left_out{0};  // draws left out since `off` was last set (for the log)
inline std::atomic<float> lift{0.0f};
// the renderer's tallies while lift > 0 (read and logged by the colour page)
inline std::atomic<uint64_t> lift_fills{0};      // shadow prepass draws lightened
inline std::atomic<uint64_t> lift_failed{0};     // prepass draws that could not be (no color target 0 / stream full)
inline std::atomic<uint64_t> lift_unknown{0};    // draws that sampled a shadow map with a program not in the list
inline std::atomic<uint32_t> lift_last_size{0};  // the last prepass target's pixels (w << 16 | h), its format
inline std::atomic<uint32_t> lift_last_format{0};
inline std::atomic<uint32_t> lift_unknown_size{0};    // the last unknown program's size and hash (low 32 bits)
inline std::atomic<uint32_t> lift_unknown_hash{0};
}  // namespace shadow_switch
