// The map tab's chart grid moves the pause menu's focus only from one of its own squares (mods/menu_cursor.h;
// the cases of upstream v0.6.3's menu_cursor_test).
#include "mods/menu_cursor.h"
#include <cassert>
int main() {
    using mods::menu_cursor::grid_may_move_focus;
    uint32_t squares[49];
    for (uint32_t i = 0; i < 49; i++) squares[i] = 0x1986ED7C + 0x230 * i;
    // the map shown with its cursor on the chart (a square has the focus): the game's move runs
    assert(grid_may_move_focus(squares[0], squares, 49));
    assert(grid_may_move_focus(squares[48], squares, 49));
    // the map not shown: the focus is on the menu's tab button or an item, and the square doesn't take it
    assert(!grid_may_move_focus(0x19701AFC, squares, 49));
    assert(!grid_may_move_focus(0x1985B450, squares, 49));
    // no focus (a sub window, an opening menu): left alone too
    assert(!grid_may_move_focus(0, squares, 49));
    // cells without an element (0) never match a focus
    uint32_t empty[49] = {};
    assert(!grid_may_move_focus(0x19701AFC, empty, 49));
    // "Fix original game bugs" off: the game's move always runs, as in the original
    assert(grid_may_move_focus(0x19701AFC, squares, 49, false));
    assert(grid_may_move_focus(0, squares, 49, false));
}
