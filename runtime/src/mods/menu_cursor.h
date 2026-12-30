// SPDX-License-Identifier: MPL-2.0
// The pause menu that opens without its selection cursor (upstream issue #336, from upstream v0.6.3's menu_cursor.h):
// when the map tab's chart grid may take the menu's focus. Pure, so menu_cursor_test checks it without the game;
// hud_gate.cpp has the hook.
#pragma once
#include <cstdint>

namespace mods::menu_cursor {

// Issue #336, the cause: the map tab's chart grid (hdSeaChartGrid_c, 49 cells) moves the selected square to Link's
// square when he is somewhere else than the last time the map ran (transferPendingFocus, 026828B4: the square
// zoomed in on with A gets cancelled, Link's gets selected) and gives the menu event manager's focus to that
// square's element (cking::ui::input::EventMgr::setModeDefault). After a scene change it runs while the map is
// not shown: the pause menu is closed or on another tab, and the game has just put the focus on its own
// element (the menu's tab button). The square's element is not linked into the menu, so the next item menu has
// no selection cursor and takes no input. The grid moves the focus only among its own squares: while the focus
// is on one of them (the map shown, its cursor on the chart) the move runs as the game has it; otherwise the
// selection still moves to Link's square, and the focus stays where the game put it (hud_gate.cpp).
//   focus    the event manager's focused element (sEventMgr +0x70), 0 none
//   squares  the grid's cells' elements (hdSeaChartCell_c +0x9C mTouchWidget)
//   fix      the "Fix original game bugs" setting (game_fixes.cpp): off, the game's move always runs (the original)
inline bool grid_may_move_focus(uint32_t focus, const uint32_t* squares, int count, bool fix = true) {
    if (!fix) return true;
    if (!focus) return false;
    for (int i = 0; i < count; i++)
        if (squares[i] == focus) return true;
    return false;
}

}  // namespace mods::menu_cursor
