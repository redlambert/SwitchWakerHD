// SPDX-License-Identifier: MPL-2.0
// (build 26) Where a mod can change the sun's direction for the whole frame, at the one place it comes from.
// The shadows (their maps, the cascades, the test of what is in shadow) and the scene's light all follow the sun's
// position that dKyr_sun_move (02565E0C) puts 8000 units from the eye each logic step (g_env_light +0xA34, the sun
// packet, +0x98). Link's color picker mode moves it to Link's light's direction right after the game places it, on
// the same thread, so everything made from it in that frame agrees (builds 21-25 turned copies of the direction
// further down, one at a time, and each copy left alone disagreed with them: the flicker).
// set_light_direction (02527FE0) is watched too: the HD renderer's own lights, logged, and turned when a call hands
// it the sun's direction.
#pragma once
#include <cstdint>

namespace sun_hook {
inline void (*after_move)() = nullptr;  // after dKyr_sun_move, logic thread
// set_light_direction(light r3, value r4): before (true) and after (false) the game's function; lr = the caller
inline void (*light_dir)(uint32_t light, uint32_t value, uint32_t lr, bool before) = nullptr;
}  // namespace sun_hook
