#pragma once
// (Dec 7 2026, build 20) Called after each dScnKy_env_light_c::settingTevStruct (025626A4; true60_test.cpp's hook)
// with its type, position and tevstr arguments, so a mod can change a drawn thing's light state after the game
// set it and before the model is lit with it (setLightTevColorType). Link's color picker mode uses it for a light
// of Link's own (mods/link_appearance_port.cpp). Null: nothing.
#include <cstdint>

namespace tev_hook {
inline void (*after)(uint32_t type, uint32_t pos, uint32_t tevstr) = nullptr;
}  // namespace tev_hook
