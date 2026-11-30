// SPDX-License-Identifier: MPL-2.0
// SwitchWakerHD (this fork): the dyer's own colours (Link's look places the dyer as a copy of the bar worker).
//
// Her textures (uw01_body, uw01_face in Uw.bfres) stay in the game's memory for the whole session and are shared
// by every copy of the bar worker, so they cannot differ per copy. Instead the dyer's colours are shown while
// Link is outdoors (stage "sea", where the dyer stands) and the game's own everywhere else, the bar included.
// The recoloured textures are made on the player's PC from their own game files
// (tools/story_mods/dyer_look.py) into dyer_look.bin next to wwhd.nro; without that file nothing happens.
// Like Link's look, a texture is recoloured by aiming its FTEX's image and mip pointers at a copy.
#pragma once

namespace dyer_look {
// once a frame on the game thread (interp.cpp, beside link_appearance::service)
void service();
}  // namespace dyer_look
