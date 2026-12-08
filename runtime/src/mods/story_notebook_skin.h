// SPDX-License-Identifier: MPL-2.0
// (Dec 7 2026, build 19) The Story Notebook page's own pictures and colours, kept apart from the colour page's
// (story_notebook_skin.cpp; ui_skin.h does the picture work for both):
//   - export: every box the notebook page draws is written once a session to the card's ui-export/story-notebook as
//     <name>_<w>x<h>.png (1.5 picture pixels per page unit), with layout-<view>.json (list, detail, caption);
//     build.py copies the folder to the PC's ui-export\story-notebook
//   - override: a PNG named <name>.png (or <name>_<w>x<h>.png for one size) in the notebook's assets/ui (the PC's
//     wwhd-mods\story-notebook-edit\assets\ui, which build.py copies to the card's edit folder) is drawn instead of
//     the game's piece
//   - assets/ui/colors.json: the page's text and line colours, each by what the game draws in it (kColorKeys)
// story_notebook.cpp calls `hook` with the page's commands before they are drawn; the hook is set when
// story_notebook_skin.cpp is in the program (its host tests leave it out).
#pragma once
#include <vector>

#include "game_look.h"
#include "guest_hud.h"

namespace story_notebook_skin {
// `view`: "list", "detail" or "caption"
inline void (*hook)(game_look::Look& look, std::vector<guestmods::hud::Command>& cmds, const char* view) = nullptr;
}  // namespace story_notebook_skin
