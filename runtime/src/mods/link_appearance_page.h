// SPDX-License-Identifier: MPL-2.0
// Link's appearance: the colour page (pure: input in, draw commands out; link_appearance_page_test). The
// driver (link_appearance_port.cpp) holds Link still in a close camera on the left of the screen, plays the
// menu sounds, shows each change on Link at once and draws the commands with the game's menu font and window
// art (game_look.h), as the settings page of the item menu does.
//
//   (Dec 5 2026, the tabbed page) A window on the right side of the screen: the title with the prompts at its
//   right (B Back, A and what it does, as the game's menus show them), two tabs, "Colors" and "Outfits" (L / R),
//   the chosen tab's list, and two buttons at the bottom, "Original look" and "Done". The camera turns around
//   Link with the right stick.
//   Colors: one row per area (hair, skin, eyes, tunic and hat, undershirt, trousers, boots, belt buckle): its
//   colour chip, its name and its colour's name on a plate; Left / Right step through the area's colours (the
//   first is "Original": the game's own colour), A opens the colour mixer (below).
//   Outfits: one row per outfit of the mod (outfits): its name and its colours as chips (the plate of the one worn
//   is lit). An area changed after an outfit makes the look the outfit's no more. (Dec 6 2026) A on an outfit opens
//   its options in the list's place: Wear, Save current look (the look on Link becomes the outfit's), Rename and
//   Delete (asks first, Keep chosen); B goes back. The last row, "New outfit" (up to kMaxOutfits), saves the look on
//   Link as a new outfit. A name is asked for (Action::ask_name: the driver shows the keyboard and gives the answer
//   to named()); every change says so (Action::outfits_changed: the driver saves the list).
//   Up / Down move through the list and the buttons, wrapping around (the last row goes to the buttons, the
//   buttons to the first row); Left / Right choose a button there. Done (or +) closes and keeps the look.
//   (Dec 13 2026) Reset puts back the colours Link had when the page opened (no longer the game's own: the Outfits
//   tab's first row, "Hero's Clothes", is those). Hero's Clothes is always there and can't be changed, renamed or
//   deleted: A wears it at once (no options), it isn't saved in my-outfits.json and doesn't count toward kMaxOutfits.
//   (Dec 21 2026, his Links_Look_UI_EXIT.png) B on the Colors or Outfits list closes the page, keeping the look; with
//   changes made this visit that Save would keep, a popup asks first: "You have unsaved changes!", "Save & Exit" (Save,
//   then closes) and "Stay" (the cursor starts there; B chooses it too). Out without saving: Reset, then B. Touch: the tabs, rows, plates' halves, buttons and Back.
//
//   (Dec 5 2026) The colour mixer: the title says so and the tabs give way to the area being mixed; a swatch of
//   the colour and its hex code; three bars, red, green and blue, 0 to 255 each. Up / Down choose a bar (wrapping),
//   Left / Right move it by 1, faster the longer it is held (5, then 17 a step); (Dec 6 2026) L / R move it by 10.
//   Link shows the colour at once. Below the blue bar Up / Down also reach the two buttons, Put back and OK
//   (Left / Right choose one, A presses it). A on a bar (or +, or the OK button) keeps the colour and goes back to
//   the rows, B (or Put back) puts back the area's colour from before the mixer. A tap on a bar sets it where it was tapped.
//   (Dec 10 2026) Alec: the bars are Hue (0..359, wrapping round), Saturation and Brightness (0..100 each) instead of
//   red, green and blue, so one bar is one change (which colour, how strong, how light). The mixer keeps its own
//   three numbers (a hue isn't lost when saturation or brightness reaches 0); the area's colour is made from them.
//   Pictures (his): bar-hue and bar-brightness drawn as they are, bar-saturation tinted with the colour being mixed
//   (white where the colour goes), bar-knob at each bar's value. Without them: drawn gradients and the old knob.
//   (Dec 14 2026) Alec: the mixer is a popup over the Colors list, like the item menu's spoils / bait / delivery bag
//   popups. The list stays drawn under darkness-overlay.png (the window darkened), and his hex-panel-popup.png opens
//   on the chosen row: its pill sits on the row (the row's colour circle and name drawn on it, his hex-box-popup tinted
//   with the colour and hex-frame-popup over it at the pill's right end, the hex code on them) and the three bars sit
//   on its panel. Rows from popup-flip-row on (Undershirt and below) use hex-panel-above-popup.png, the panel above
//   the row. (Dec 21 2026: by the row's place in the list as shown, not a fixed row.) Every popup picture is drawn at its own size (1.5 picture pixels a page unit), placed by its pill, which
//   is found from the picture itself (the narrow stem splits it into the pill and the panel). B, A and + close the
//   popup keeping the colour (Alec, Dec 14: B saves); Up / Down wrap round the three bars (no Put back / OK buttons,
//   no swatch). Reset still puts back the look the page was opened with.
// Coordinates: a 1280 x 720 page.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "game_settings_page.h"
#include "link_appearance.h"

namespace link_appearance::page {

using game_settings_page::Command;
using game_settings_page::Input;
using game_settings_page::Sound;
namespace gsp = game_settings_page;

// (Dec 9 2026, Custom Looks) Alec's redesign (New_UI_sidebyside.png): every place, size and text size of the page in
// one Layout, read from the mod's assets/ui/layout.json (link_appearance_port.cpp; each time the page opens) and
// written with its values to ui-export/link-appearance/layout-defaults.json. The defaults are measured from his
// mockup: a bigger window, the title centred ("Custom Looks"), the tabs as banners with L / R above them (the shown
// tab's own picture, tab-colors-on blue, tab-outfits-on teal; the other one its text only), the list on the paper,
// each row's colour circle, name and a box in its colour with its hex code, Reset and Save, "< R > Rotate" below.
// No B / A prompts. Page units (1280 x 720)
struct Layout {
    // (Dec 20 2026) the overhaul, measured from Alec's Links_Look_UI.png (1920 x 1080 / 1.5): window.png at 1109,0,
    // panel.png at 1276,132, now-editing.png at 1258,141, the shown tab at 1229,-34, the other one 88% at 1588,-37.
    // Text sizes and text tops are estimates (the fonts' letter heights read from the mockup)
    // layout-version: a layout.json without it (or older) is from before the overhaul and is not used
    float layout_version = 2;
    float window_x = 739.33f, window_y = 0, window_w = 540.67f, window_h = 720;
    // (Dec 20 2026) his new panel.png (601 x 772) at 1274,186 in Links_Look_UI_OUTFITS.png (under the banner)
    float panel_x = 849.33f, panel_y = 124, panel_w = 400.67f, panel_h = 514.67f;
    float title_size = 26, title_y = 37, title_x = 0;  // (Dec 20 2026: no title drawn)
    // the tabs: the shown one full size at tab-y and in front, the other one tab-off-scale of it at tab-off-y, behind.
    // tab-x: the left tab's left edge, tab2-right: the right tab's right edge (each keeps its edge at either size)
    float tab_x = 819.33f, tab2_x = 1029.33f, tab2_right = 1275.33f, tab_y = -22.67f, tab_off_y = -24.67f, tab_w = 246, tab_h = 126.67f;
    float tab_off_scale = 0.88f;
    float tab_text_size = 37, tab_text_y = 49, tab_text_x = -1.67f;  // tab_text_x: from the tab's centre (all scaled with the tab)
    float shoulder_w = 43, shoulder_h = 23, shoulder_y = -4, shoulder_letter_size = 16;  // (Dec 20 2026: no L / R drawn)
    // (Dec 20 2026) the Now Editing banner: now-editing.png, "NOW EDITING" (the tab font) and the outfit's name (the
    // message font), each from the banner's top left; the name smaller when wider than editing-name-w
    float editing_x = 838.67f, editing_y = 94, editing_w = 344.67f, editing_h = 95.33f;
    float editing_label_x = 26.67f, editing_label_y = 23.4f, editing_label_size = 16, editing_label_font = 0;
    float editing_name_x = 26.67f, editing_name_y = 45, editing_name_size = 25, editing_name_w = 290, editing_name_font = 1;
    float list_x = 862, list_w = 372, list_y = 219.9f, row_h = 47.52f, list_rows = 8;
    float cursor_inset_y = 2.76f;  // (Dec 20 2026) the rows' cursor this much shorter at the top and bottom
    float chip_x = 29, chip_r = 12;  // from the row's left
    float label_x = 50.5f, label_y = 15.57f, label_size = 21, label_bold_selected = 0;
    float value_x = 194.17f, value_w = 165, value_y = 7.76f, value_h = 35, value_text_size = 22, value_text_y = 14.76f;
    float row_lines = 0;  // 1: a line between rows
    // (Dec 9 2026, the Outfits mockup) an outfit's name, and its colours as circles on a dark plate (from the row's left)
    float outfit_name_x = 12, outfit_plate_x = 170, outfit_plate_y = 8.3f, outfit_plate_w = 200, outfit_plate_h = 30;
    float outfit_chip_r = 8.5f, outfit_chip_inset = 22;
    // (Dec 20 2026) his Outfits mockups (Links_Look_UI_OUTFITS / _SELECTED.png, 1920 x 1080 / 1.5): the Outfits list's
    // own rows (outfit-list-y: the first row's top; the names at label-y in them, from outfit-name-x), the colour
    // circles (no plate) on the chosen row and the worn row only (outfit-dot-x: the first circle's centre from the
    // row's left, -step to the next, -y: the centres from the row's top, -r)
    float outfit_list_y = 221.87f, outfit_row_h = 45.6f, outfit_rows = 8;
    float outfit_dot_x = 188.67f, outfit_dot_step = 21.43f, outfit_dot_y = 21.07f, outfit_dot_r = 12.67f;
    // the worn row: worn-row.png (its arrow in it) at its own size, its left at worn-row-x, its top worn-row-y from the
    // row's top; the name in colors.json's worn-name
    float worn_row_x = 834.67f, worn_row_y = -6.53f;
    // an outfit's options: options-panel.png at its own size over its row (options-x; options-y from the row's top),
    // the page darkened under it, the outfit's name and circles where they are in the row; the four buttons (his Save /
    // Reset plates) from the panel's top left, option-step apart
    float options_x = 854, options_y = -19.2f, option_x = 20.67f, option_y = 74.67f, option_w = 77.33f, option_h = 32,
          option_step = 89.56f;
    // (Dec 21 2026) the exit popup, measured from his Links_Look_UI_EXIT.png (1920 x 1080 / 1.5): options-panel.png at
    // exit-x / -y at its own size; from its top left: the words, and the first button (exit-plate.png's own size), the
    // second exit-button-step further right; a button's word from its middle (x) and its top (y). exit-cursor 1: the
    // cursor's brackets round the chosen button too (0, his mockup: exit-plate-on.png alone shows it)
    float exit_x = 854, exit_y = 84, exit_text_x = 23.33f, exit_text_y = 32.2f, exit_text_size = 21;
    float exit_button_x = 22.67f, exit_button_y = 73.33f, exit_button_w = 162.67f, exit_button_h = 38.67f, exit_button_step = 178.67f;
    float exit_button_text_size = 16, exit_button_text_x = -1.33f, exit_button_text_y = 10.75f, exit_cursor = 0;
    // the unsaved changes count in the banner: right-aligned at unsaved-right, two lines from unsaved-y, unsaved-line apart
    float unsaved_right = 1144.67f, unsaved_y = 119.33f, unsaved_size = 13.5f, unsaved_line = 11.33f;
    // (Dec 9 2026) which font each group of texts is drawn in: 0 the game's menu (header) font, 1 its message font
    // (CKingMsg: the talks', the item menu Info box's; RocknRoll in the HD game). Alec (21:26): the mockups use it for
    // everything except the two tab headers (COLORS, OUTFITS)
    float title_font = 1, tab_font = 0, label_font = 1, value_font = 1, button_font = 1, hint_font = 1, mix_font = 1;
    float hint_x = 0;  // (Dec 13 2026) the hints' (Rotate, the mixer's) shift from the window's centre, like title_x
    float hint_y = 659.5f, hint_size = 15, stick_w = 38, stick_h = 26, stick_y = 653, hint_arrow = 8, hint_gap = 8, hint_text_gap = 14;
    // (Dec 20 2026) the button hints at the bottom, as the game shows them: each glyph's centre, its word centred
    // under it (hint-*-text-y: the word's top from the glyph's centre; hint-text-x: all words moved right). R: the
    // stick (stick.png at its own size, else stick-w x stick-h); B and A: the game's round button (button.png at its
    // own size, else hint-button-size) with the letter
    // (Dec 21 2026) R: his bigger stick.png (78 x 74), its knob where Links_Look_UI_EXIT.png has it; hint-r-text-x: its
    // word moved from the picture's middle (the knob is left of it)
    float hint_r_x = 1052.67f, hint_r_y = 666.33f, hint_r_text_x = -1.67f, hint_r_text_y = 11.47f;
    float hint_b_x = 1203.67f, hint_b_y = 657.33f, hint_b_text_y = 7.53f;
    float hint_a_x = 1235, hint_a_y = 629.33f, hint_a_text_y = 6.87f;
    float hint_text_x = 0, hint_button_size = 40.67f, hint_letter_size = 18, hint_letter_y = -2;  // hint-letter-y: the letter from the glyph's centre
    // (Dec 20 2026) Save above Reset, beside the Now Editing banner: button-x / -y Reset's, button2-x / -y Save's, the
    // size of his plate pictures (152 x 56); button-text-x: the word moved from the plate's centre (its shadow is right)
    // (Dec 21 2026) where Links_Look_UI_panel_no_nowwearstrip.png has them: 1730,226 and 1730,166
    float button_x = 1153.33f, button2_x = 1153.33f, button_y = 150.67f, button2_y = 110.67f, button_w = 101.33f, button_h = 37.33f;
    float button_text_size = 16, button_text_y = 9.41f, button_text_bold = 0, button_text_x = -2.67f;
    float mix_swatch_y = 58, mix_swatch_r = 40, mix_bars_y = 150, mix_bar_h = 60;  // from list_y
    float mix_track_x = 92, mix_track_right = 70, mix_track_h = 20, mix_art_track_h = 28, mix_text_size = 22, mix_hex_size = 21;
    float mix_knob_w = 12, mix_knob_h = 36;  // (Dec 10 2026) bar-knob.png's size on the page, centred on the bar's value
    // (Dec 14 2026) the colour popup, measured from Alec's mockups (After_HEX_overlay_normal / _above, 1920 x 1080 / 1.5,
    // with list-x 845): popup-x: the pill's left edge from list-x; popup-y: the pill's centre from the row's centre;
    // (Dec 21 2026) which side the popup opens on follows the row's place in the list as shown: below in its top half,
    // above in its bottom half (popup-flip-row is gone)
    float popup_x = 9.67f, popup_y = 0;
    // (Dec 21 2026) a Colors list longer than its rows (a custom Link model's) scrolls: a row past the list's bottom /
    // top fades to nothing over list-fade / list-fade-top; list-scroll: how fast it glides (higher: faster)
    // Alec: every listed item starts below the paper's shaded top (panel.png's first 128 pixels, under the Now Editing
    // strip: down to 209.3 on the page). So the list starts there (list-y), a row scrolling off the top is gone before
    // it reaches the shade, and one past the bottom before the paper ends
    float list_fade = 34, list_fade_top = 18, list_scroll = 18;
    // the hex badge: its right edge on the pill's right edge, its top on the pill's top, moved by popup-hex-x / -y; the
    // hex code where the row's own hex code is (the row's box centre, value-text-y), moved by popup-hex-text-x / -y;
    // popup-hex-text-size 0: value-text-size
    float popup_hex_x = 2, popup_hex_y = -1.33f, popup_hex_text_x = 0, popup_hex_text_y = 0, popup_hex_text_size = 0;
    // the bars on the panel: the first bar's top from the panel's top (popup-bars-y below the row, popup-above-bars-y
    // above it: his two mockups differ), the step to the next bar, each bar's place from the pill's left (x) and its
    // size; the bar's name from the pill's left and from the bar's top (above: negative); the number's right edge from
    // the pill's left (centred on the bar); the text sizes; the cursor's top and bottom from the chosen bar's top and
    // bottom (its left and right are the rows' cursor's)
    float popup_bars_y = 36, popup_above_bars_y = 30.67f, popup_bar_step = 64.33f, popup_bar_x = 13.33f, popup_bar_w = 300, popup_bar_h = 35.33f;
    // (Dec 20 2026) his bar tracks (bar-track-hue / -sat / -bright, 450 x 53) and the fill the game draws in them: from the
    // track's top left, his hex_bar_example_size.png (420 x 17 pixels, 15 in, 18 down)
    float popup_fill_x = 10, popup_fill_y = 12, popup_fill_w = 280, popup_fill_h = 11.33f;
    float popup_label_x = 14.67f, popup_label_y = -21.5f, popup_label_size = 16, popup_value_right = 354.67f, popup_value_size = 21;
    float popup_cursor_top = -22, popup_cursor_bottom = 18;
    // worked out from the above (derive)
    float value_abs_x = 0, swatch_abs_y = 0, bars_abs_y = 0, track_abs_x = 0, track_abs_w = 0, swatch_box = 0;
    float tab_w_ref = 0, button_w_ref = 0, title_ref_y = 0, prompt_ref_y = 0, hint_ref_y = 0, button_pic = 28;
    float line_h = 6, plus_box = 20;
    int rows = 8, o_rows = 8;
    void derive() {
        o_rows = std::clamp(int(std::lround(outfit_rows)), 1, 16);
        value_abs_x = list_x + value_x;
        swatch_abs_y = list_y + mix_swatch_y, bars_abs_y = list_y + mix_bars_y;
        track_abs_x = list_x + mix_track_x, track_abs_w = list_w - mix_track_x - mix_track_right;
        swatch_box = 2 * (mix_swatch_r + 3);
        tab_w_ref = tab_w, button_w_ref = button_w, title_ref_y = title_y, prompt_ref_y = title_y, hint_ref_y = hint_y;
        rows = std::clamp(int(std::lround(list_rows)), 1, 16);
    }
    Layout() { derive(); }
};
inline Layout& layout() {
    static Layout l;
    return l;
}
// every number of the Layout by its name in layout.json
struct LayoutKey {
    const char* key;
    float Layout::*field;
};
inline const std::vector<LayoutKey>& layout_keys() {
    static const std::vector<LayoutKey> k = {
        {"layout-version", &Layout::layout_version},
        {"window-x", &Layout::window_x}, {"window-y", &Layout::window_y}, {"window-w", &Layout::window_w}, {"window-h", &Layout::window_h},
        {"panel-x", &Layout::panel_x}, {"panel-y", &Layout::panel_y}, {"panel-w", &Layout::panel_w}, {"panel-h", &Layout::panel_h},
        {"tab-x", &Layout::tab_x}, {"tab2-right", &Layout::tab2_right}, {"tab-y", &Layout::tab_y}, {"tab-off-y", &Layout::tab_off_y},
        {"tab-w", &Layout::tab_w}, {"tab-h", &Layout::tab_h}, {"tab-off-scale", &Layout::tab_off_scale},
        {"tab-text-size", &Layout::tab_text_size}, {"tab-text-y", &Layout::tab_text_y}, {"tab-text-x", &Layout::tab_text_x},
        {"editing-x", &Layout::editing_x}, {"editing-y", &Layout::editing_y}, {"editing-w", &Layout::editing_w}, {"editing-h", &Layout::editing_h},
        {"editing-label-x", &Layout::editing_label_x}, {"editing-label-y", &Layout::editing_label_y},
        {"editing-label-size", &Layout::editing_label_size}, {"editing-label-font", &Layout::editing_label_font},
        {"editing-name-x", &Layout::editing_name_x}, {"editing-name-y", &Layout::editing_name_y}, {"editing-name-size", &Layout::editing_name_size},
        {"editing-name-w", &Layout::editing_name_w}, {"editing-name-font", &Layout::editing_name_font},
        {"list-x", &Layout::list_x}, {"list-w", &Layout::list_w}, {"list-y", &Layout::list_y}, {"row-h", &Layout::row_h},
        {"list-rows", &Layout::list_rows}, {"cursor-inset-y", &Layout::cursor_inset_y},
        {"chip-x", &Layout::chip_x}, {"chip-r", &Layout::chip_r},
        {"label-x", &Layout::label_x}, {"label-y", &Layout::label_y}, {"label-size", &Layout::label_size},
        {"label-bold-selected", &Layout::label_bold_selected},
        {"value-x", &Layout::value_x}, {"value-w", &Layout::value_w}, {"value-y", &Layout::value_y}, {"value-h", &Layout::value_h},
        {"value-text-size", &Layout::value_text_size}, {"value-text-y", &Layout::value_text_y},
        {"row-lines", &Layout::row_lines},
        {"outfit-name-x", &Layout::outfit_name_x}, {"outfit-plate-x", &Layout::outfit_plate_x}, {"outfit-plate-y", &Layout::outfit_plate_y},
        {"outfit-plate-w", &Layout::outfit_plate_w}, {"outfit-plate-h", &Layout::outfit_plate_h}, {"outfit-chip-r", &Layout::outfit_chip_r},
        {"outfit-chip-inset", &Layout::outfit_chip_inset},
        {"outfit-list-y", &Layout::outfit_list_y}, {"outfit-row-h", &Layout::outfit_row_h}, {"outfit-rows", &Layout::outfit_rows},
        {"outfit-dot-x", &Layout::outfit_dot_x}, {"outfit-dot-step", &Layout::outfit_dot_step}, {"outfit-dot-y", &Layout::outfit_dot_y},
        {"outfit-dot-r", &Layout::outfit_dot_r}, {"worn-row-x", &Layout::worn_row_x}, {"worn-row-y", &Layout::worn_row_y},
        {"options-x", &Layout::options_x}, {"options-y", &Layout::options_y}, {"option-x", &Layout::option_x},
        {"option-y", &Layout::option_y}, {"option-w", &Layout::option_w}, {"option-h", &Layout::option_h},
        {"option-step", &Layout::option_step},
        {"exit-x", &Layout::exit_x}, {"exit-y", &Layout::exit_y}, {"exit-text-x", &Layout::exit_text_x},
        {"exit-text-y", &Layout::exit_text_y}, {"exit-text-size", &Layout::exit_text_size},
        {"exit-button-x", &Layout::exit_button_x}, {"exit-button-y", &Layout::exit_button_y},
        {"exit-button-w", &Layout::exit_button_w}, {"exit-button-h", &Layout::exit_button_h},
        {"exit-button-step", &Layout::exit_button_step}, {"exit-button-text-size", &Layout::exit_button_text_size},
        {"exit-button-text-x", &Layout::exit_button_text_x}, {"exit-button-text-y", &Layout::exit_button_text_y},
        {"exit-cursor", &Layout::exit_cursor}, {"unsaved-right", &Layout::unsaved_right}, {"unsaved-y", &Layout::unsaved_y},
        {"unsaved-size", &Layout::unsaved_size}, {"unsaved-line", &Layout::unsaved_line},
        {"tab-font", &Layout::tab_font}, {"label-font", &Layout::label_font},
        {"value-font", &Layout::value_font}, {"button-font", &Layout::button_font}, {"hint-font", &Layout::hint_font},
        {"mix-font", &Layout::mix_font},
        {"hint-size", &Layout::hint_size}, {"stick-w", &Layout::stick_w}, {"stick-h", &Layout::stick_h},
        {"hint-r-x", &Layout::hint_r_x}, {"hint-r-y", &Layout::hint_r_y}, {"hint-r-text-x", &Layout::hint_r_text_x}, {"hint-r-text-y", &Layout::hint_r_text_y},
        {"hint-b-x", &Layout::hint_b_x}, {"hint-b-y", &Layout::hint_b_y}, {"hint-b-text-y", &Layout::hint_b_text_y},
        {"hint-a-x", &Layout::hint_a_x}, {"hint-a-y", &Layout::hint_a_y}, {"hint-a-text-y", &Layout::hint_a_text_y},
        {"hint-text-x", &Layout::hint_text_x}, {"hint-button-size", &Layout::hint_button_size}, {"hint-letter-size", &Layout::hint_letter_size},
        {"hint-letter-y", &Layout::hint_letter_y}, {"button-text-x", &Layout::button_text_x},
        {"button-x", &Layout::button_x}, {"button2-x", &Layout::button2_x}, {"button-y", &Layout::button_y}, {"button2-y", &Layout::button2_y},
        {"button-w", &Layout::button_w}, {"button-h", &Layout::button_h}, {"button-text-size", &Layout::button_text_size},
        {"button-text-y", &Layout::button_text_y}, {"button-text-bold", &Layout::button_text_bold},
        {"mix-swatch-y", &Layout::mix_swatch_y}, {"mix-swatch-r", &Layout::mix_swatch_r}, {"mix-bars-y", &Layout::mix_bars_y},
        {"mix-bar-h", &Layout::mix_bar_h}, {"mix-track-x", &Layout::mix_track_x}, {"mix-track-right", &Layout::mix_track_right},
        {"mix-track-h", &Layout::mix_track_h}, {"mix-art-track-h", &Layout::mix_art_track_h}, {"mix-text-size", &Layout::mix_text_size},
        {"mix-hex-size", &Layout::mix_hex_size}, {"mix-knob-w", &Layout::mix_knob_w}, {"mix-knob-h", &Layout::mix_knob_h},
        {"popup-x", &Layout::popup_x}, {"popup-y", &Layout::popup_y},
        {"list-fade", &Layout::list_fade}, {"list-fade-top", &Layout::list_fade_top}, {"list-scroll", &Layout::list_scroll},
        {"popup-hex-x", &Layout::popup_hex_x}, {"popup-hex-y", &Layout::popup_hex_y}, {"popup-hex-text-x", &Layout::popup_hex_text_x},
        {"popup-hex-text-y", &Layout::popup_hex_text_y}, {"popup-hex-text-size", &Layout::popup_hex_text_size},
        {"popup-bars-y", &Layout::popup_bars_y}, {"popup-above-bars-y", &Layout::popup_above_bars_y}, {"popup-bar-step", &Layout::popup_bar_step}, {"popup-bar-x", &Layout::popup_bar_x},
        {"popup-bar-w", &Layout::popup_bar_w}, {"popup-bar-h", &Layout::popup_bar_h},
        {"popup-fill-x", &Layout::popup_fill_x}, {"popup-fill-y", &Layout::popup_fill_y},
        {"popup-fill-w", &Layout::popup_fill_w}, {"popup-fill-h", &Layout::popup_fill_h}, {"popup-label-x", &Layout::popup_label_x},
        {"popup-label-y", &Layout::popup_label_y}, {"popup-label-size", &Layout::popup_label_size},
        {"popup-value-right", &Layout::popup_value_right}, {"popup-value-size", &Layout::popup_value_size},
        {"popup-cursor-top", &Layout::popup_cursor_top}, {"popup-cursor-bottom", &Layout::popup_cursor_bottom},
    };
    return k;
}
// (the names the page used before the Layout, kept: they follow it)
inline float& kWinX = layout().window_x;
inline float& kWinY = layout().window_y;
inline float& kWinW = layout().window_w;
inline float& kWinH = layout().window_h;
inline float& kRowX = layout().list_x;
inline float& kRowW = layout().list_w;
inline float& kRowH = layout().row_h;
inline float& kValueW = layout().value_w;
inline float& kValueX = layout().value_abs_x;
inline float& kTitleY = layout().title_ref_y;
inline float& kPromptY = layout().prompt_ref_y;
inline float& kTabY = layout().tab_y;
inline float& kTabH = layout().tab_h;
inline float& kTabW = layout().tab_w_ref;
inline float& kListY = layout().list_y;
inline int& kListRows = layout().rows;  // rows shown at once (more outfits scroll)
inline float& kHintY = layout().hint_ref_y;
inline float& kButtonY = layout().button_y;
inline float& kButtonH = layout().button_h;
inline float& kButtonW = layout().button_w_ref;
// (Dec 20 2026) a tab's banner: full size when shown, tab-off-scale of it when not; the left tab keeps its left
// edge, the right one its right edge
struct TabBox { float x, y, w, h, scale; };
inline TabBox tab_box(int t, bool shown) {
    const Layout& L = layout();
    const float sc = shown ? 1.0f : L.tab_off_scale, w = L.tab_w * sc, h = L.tab_h * sc;
    return {t ? L.tab2_right - w : L.tab_x, shown ? L.tab_y : L.tab_off_y, w, h, sc};
}
inline float tab_x(int t) { return tab_box(t, true).x; }
inline float button_x(int b) { return b ? layout().button2_x : layout().button_x; }
inline float button_y(int b) { return b ? layout().button2_y : layout().button_y; }
inline float list_y(int shown) { return kListY + kRowH * float(shown); }
// the tabs, and where the cursor is: a list row, or the bottom buttons (Original look, Done)
inline constexpr int kColorsTab = 0, kOutfitsTab = 1, kButtonsRow = -1, kResetButton = 0, kDoneButton = 1;
// (kept for the driver's log and older callers) the area rows of the Colors tab: slot = row
inline constexpr int kFirstArea = 0;
// (Dec 6 2026) the outfits a player may keep, and an outfit name's length (characters)
inline constexpr int kMaxOutfits = 16;
inline constexpr size_t kNameMax = 14;  // (Dec 20 2026) his limit: 14, the length of "Hero's Clothes"
// an outfit's options (the order they are listed in), and the delete question's two answers
// (Dec 20 2026) Recolor in Save current look's place: wear it and go to the Colors tab
inline constexpr int kWearOption = 0, kRecolorOption = 1, kSaveOption = kRecolorOption, kRenameOption = 2, kDeleteOption = 3, kOptions = 4;
inline constexpr int kConfirmDelete = 0, kConfirmKeep = 1;
// characters in UTF-8 text, and the text cut to at most `n` of them
inline size_t utf8_length(const std::string& s) {
    size_t n = 0;
    for (char c : s) n += (c & 0xC0) != 0x80;
    return n;
}
inline std::string utf8_prefix(const std::string& s, size_t n) {
    size_t seen = 0, i = 0;
    for (; i < s.size(); i++) {
        if ((s[i] & 0xC0) != 0x80) {
            if (seen == n) break;
            seen++;
        }
    }
    return s.substr(0, i);
}

// (this fork) an outfit: a name and a colour for each area it sets (link_appearance_port.cpp reads them from the
// mod's assets/outfits.json)
struct Outfit {
    std::string name;
    Look look;
    bool fixed = false;  // (Dec 13 2026) Hero's Clothes: always first, never changed, never saved
    // (Dec 21 2026) each custom Link model's other parts as my-outfits.json has them, by the model's id (link_model.h)
    std::map<std::string, std::map<std::string, uint32_t>> models;
};

struct Action {
    Sound sound = Sound::None;
    bool changed = false;  // the look changed (show it on Link)
    bool closed = false;
    bool keep = false;     // closed with Done: the look is kept (else the opening look is back)
    float turn = 0;        // camera turn this read, -1..1 (left / right)
    // (Dec 6 2026) the outfits changed (the driver saves them); a name is wanted (the driver shows the keyboard
    // with name_initial in it and gives the answer to named())
    bool outfits_changed = false;
    bool ask_name = false;
    std::string name_initial;
};

class Page {
public:
    float (*measure)(const std::string& text, float size) = nullptr;
    struct Texts {
        std::string title = "Custom Looks", original = "Original", custom = "Custom", reset = "Reset", done = "Save",
                    back = "Back", choose = "Change", turn = "Rotate", no_outfit = "No outfits",
                    mix = "Mix color", ok = "OK", mix_hint = "Left/Right: change   L/R: 10 at a time",
                    colors = "COLORS", outfits = "OUTFITS", wear = "Wear", worn = "Wearing", put_back = "Put back",
                    new_outfit = "Add new outfit", save_look = "Recolor", rename = "Rename", remove = "Delete",
                    keep = "Keep", delete_ask = "Delete this outfit?", select = "Choose", outfit = "Outfit";
        std::string heros_clothes = "Hero's Clothes";  // (Dec 13 2026) the fixed first outfit's name
        // (Dec 20 2026) the Now Editing banner (its name when the look is no outfit) and the button hints' words
        std::string now_editing = "NOW EDITING", new_look = "New Outfit", pick = "Pick", exit = "Exit";
        // (Dec 20 2026) the Outfits tab's banner, and the unsaved changes count ("|" breaks the line; %d the count)
        std::string now_wearing = "NOW WEARING", unsaved_one = "1 color change|is unsaved", unsaved = "%d color changes|are unsaved";
        // (Dec 21 2026) the exit popup's words and its two buttons (his Links_Look_UI_EXIT.png)
        std::string exit_unsaved = "You have unsaved changes!", save_and_exit = "Save & Exit", exit_stay = "Stay";
        std::string channels[3] = {"Color Hue", "Saturation", "Brightness"};  // (Dec 14 2026) "Color Hue": his mockup
    } texts;
    // (Dec 6 2026) the page's colours (RRGGBBAA): the player's assets/ui/colors.json sets them (link_appearance_port.cpp);
    // the defaults are the game's menu colours. cursor / cursor_outline 0: the game's brackets (or cursor.png)
    // (Dec 9 2026, Custom Looks) the defaults are the mockup's: dark letters on the paper, the title and Rotate light
    // grey, the shown tab's name white, the other one dark blue (Colors) or dark teal (Outfits), the hex codes white.
    // The *_outline ones are a bold text's border (RRGGBBAA; 0: the page's usual, colors.json's outline-light-text /
    // outline-dark-text); the tab_colors* / tab_outfits* ones 0: tab / tab_off
    struct Colors {
        uint32_t title = 0xD9D9D9FF, text = 0x262626FF, text_soft = 0x8A8A8AFF, tab = 0xFFFFFFFF, tab_off = 0x1E5A5CFF,
                 label = 0xFFFFFFFF, label_off = 0xFFFFFFFF, button = 0x152904FF, prompt = gsp::kInk, hint = 0xDEDEE2FF,
                 hex = gsp::kInkSoft, arrows = 0xD9D9D9FF, line = gsp::kRule, cursor = 0, cursor_outline = 0,
                 button_letter = 0x3C3C3CFF;  // (Dec 6 2026) the letter on the game's button pictures
        // (Dec 20 2026) the mockup's: CURRENT blue, OUTFITS green, both with a cream border, shown or not
        uint32_t tab_colors = 0x2143B8FF, tab_colors_off = 0x2143B8FF, tab_outfits = 0x386E09FF, tab_outfits_off = 0x386E09FF;
        uint32_t title_outline = 0x333333FF, tab_colors_outline = 0xF6F3E1FF, tab_colors_off_outline = 0xF6F3E1FF,
                 tab_outfits_outline = 0xF6F3E1FF, tab_outfits_off_outline = 0xF6F3E1FF, label_outline = 0x2A2A2AFF,
                 hint_outline = 0x1F378CFF, button_outline = 0;
        uint32_t stick = 0xCFCFCFFF, stick_letter = 0x3C3C3CFF;  // the right stick when there is no stick.png
        uint32_t outfit_plate = 0x161616FF;  // (Dec 9 2026) an outfit's plate when there is no outfit-colors.png
        // (Dec 20 2026) the Now Editing banner's words, and a button's word when it has nothing to do (Reset with no
        // change); the mockup's colours
        uint32_t editing_label = 0xFFFFFFFF, editing_label_outline = 0x468E3AFF, editing_name = 0x4B612BFF, button_off = 0x676B63FF;
        uint32_t worn_name = 0x3B4B22FF, unsaved = 0x386E09FF;  // (Dec 20 2026) the worn row's name, the unsaved count
    } colors;
    std::vector<Outfit> outfits;  // (this fork) the Outfits tab's rows, in order
    // (Dec 6 2026) each area's own colour in the game (0xRRGGBB; kUnknown: not known yet), from Link's textures
    // (link_masks: each part's commonest texel colour, the colour tint() starts from). An area left as the game's own
    // shows it in its colour circle, and the mixer starts from it
    static constexpr uint32_t kUnknown = 0xFFFFFFFF;
    std::array<uint32_t, kMaxSlots> originals = [] {
        std::array<uint32_t, kMaxSlots> a;
        a.fill(kUnknown);
        return a;
    }();
    // (Dec 21 2026) the Colors tab's rows: the 8 areas, or a custom Link model's own parts in the clothes he wears
    std::vector<Slot> areas = default_areas();
    bool model_areas = false;  // the rows are a model's: a long part name is drawn smaller, to stay clear of its box
    static std::vector<Slot> default_areas() {
        std::vector<Slot> a;
        for (int i = 0; i < kSlots; i++) a.push_back(Slot(i));
        return a;
    }
    Slot area(int row) const { return row >= 0 && size_t(row) < areas.size() ? areas[size_t(row)] : Slot::kHair; }
    // the area names and colour names (translated by the driver); empty: the English ones
    std::vector<std::string> area_names;
    std::vector<std::vector<std::string>> colour_names;

    void open(const Look& now) {
        before_ = look_ = now, open_ = true, tab_ = kColorsTab, row_ = 0, button_ = kDoneButton, top_ = 0, glide_ = 0;
        held_ = ~0u, prev_ = 0, touch_ = false, time_ = 0;
        mixing_ = false, mix_bar_ = 0, mix_button_ = kOkButton, accel_ = 0;
        menu_ = -1, option_ = 0, confirm_ = false, asking_ = kAskNone, ask_index_ = -1;
        quitting_ = false, quit_option_ = kQuitStay, save_ask_ = quit_save_ = false;
        // (Dec 20 2026) the outfit worn: kept from the last time when the look is still what it was then (changes to
        // it unsaved), else the outfit the look is (-1: none, "New Outfit")
        const bool same = worn_ >= 0 && size_t(worn_) < outfits.size() && worn_name_ == outfits[size_t(worn_)].name && now == left_look_;
        if (!same) worn_ = outfit_index();
        open_worn_ = worn_;
    }
    // (Dec 20 2026) the outfit worn (-1: none). Changing colours keeps it worn, the changes unsaved; Save writes them
    // over it (Hero's Clothes, or none: Save keeps the look as a new outfit)
    int worn() const { return worn_ >= 0 && size_t(worn_) < outfits.size() ? worn_ : -1; }
    // (Dec 20 2026) the list's rows: the Outfits tab has its own (outfit-list-y, -row-h, -rows)
    float row_y(int shown) const {
        return tab_ == kOutfitsTab ? layout().outfit_list_y + layout().outfit_row_h * float(shown) : list_y(shown);
    }
    float row_h() const { return tab_ == kOutfitsTab ? layout().outfit_row_h : kRowH; }
    int shown_rows() const { return tab_ == kOutfitsTab ? layout().o_rows : kListRows; }
    // the colour an area shows in a look (the game's own when the look leaves it)
    uint32_t shown_colour(const Look& l, Slot s) const {
        if (l.has(s)) return l.colour(s);
        const uint32_t o = size_t(s) < originals.size() ? originals[size_t(s)] : kUnknown;
        return o == kUnknown ? 0xFF000000u : o;
    }
    // how many areas differ from the worn outfit (0 with none worn: the banner says New Outfit)
    int unsaved() const {
        const int w = worn();
        if (w < 0) return 0;
        int n = 0;
        for (int k = 0; k < kMaxSlots; k++) n += shown_colour(look_, Slot(k)) != shown_colour(outfits[size_t(w)].look, Slot(k));
        return n;
    }
    // (Dec 21 2026) the exit popup (B on the list): shown, which button is chosen, and where button k is
    static constexpr int kQuitSave = 0, kQuitStay = 1, kQuitOptions = 2;
    static float quit_bx(int k) { return layout().exit_x + layout().exit_button_x + layout().exit_button_step * float(k); }
    static float quit_by() { return layout().exit_y + layout().exit_button_y; }
    // (Dec 21 2026, Alec: always what the button does right now) the words under A and B: the lists Pick / Exit, the exit
    // popup Pick / Stay, an outfit's options and the delete question Pick / Back, the colour popup OK / Back
    const std::string& a_word() const { return mixing_ ? texts.ok : texts.pick; }
    const std::string& b_word() const { return quitting_ ? texts.exit_stay : mixing_ || menu_ >= 0 ? texts.back : texts.exit; }
    // whether B asks: a colour shown changed since the page opened, the worn outfit doesn't have it, and Save would keep
    // it (a colour set to what it already was is no change, as in the banner's count)
    bool asks_on_exit() const {
        bool changed = false;
        for (int k = 0; k < kMaxSlots && !changed; k++) changed = shown_colour(look_, Slot(k)) != shown_colour(before_, Slot(k));
        return changed && can_save() && (worn() < 0 || unsaved() > 0);
    }
    bool quitting() const { return quitting_; }
    int quit_option() const { return quit_option_; }
    // (Dec 5 2026) the colour mixer: open, which bar (0 red, 1 green, 2 blue; (Dec 6 2026) kMixButtons: the buttons
    // below them) and which button there (kPutBackButton, kOkButton)
    static constexpr int kMixButtons = 3, kPutBackButton = 0, kOkButton = 1;
    bool mixing() const { return mixing_; }
    int mix_bar() const { return mix_bar_; }
    int mix_value(int b) const { return hsb_[std::clamp(b, 0, 2)]; }
    int mix_button() const { return mix_button_; }
    bool is_open() const { return open_; }
    const Look& look() const { return look_; }
    const Look& before() const { return before_; }
    // where the cursor is: the tab, the list row (kButtonsRow: the bottom buttons) and which button
    int tab() const { return tab_; }
    int row() const { return row_; }
    int button() const { return button_; }
    // (for the driver's log) one number: the list row, or 100 + the button
    int selected() const { return row_ == kButtonsRow ? 100 + button_ : row_; }
    int rows() const { return tab_ == kColorsTab ? int(areas.size()) : std::max(1, int(outfits.size()) + (can_add() ? 1 : 0)); }
    // (Dec 6 2026) the outfit whose options show (-1: the list), the option chosen, the delete question, a name asked for
    int menu() const { return menu_; }
    int option() const { return option_; }
    bool confirming() const { return confirm_; }
    bool asking() const { return asking_ != kAskNone; }
    // (Dec 13 2026) the player's own outfits (Hero's Clothes left out): at most kMaxOutfits
    int own_outfits() const { return int(std::count_if(outfits.begin(), outfits.end(), [](const Outfit& o) { return !o.fixed; })); }
    bool can_add() const { return own_outfits() < kMaxOutfits; }
    // (Dec 13 2026) the fixed first outfit: the game's own colours (an empty look); the driver puts it first
    static Outfit heros_clothes() {
        Outfit o;
        o.name = "Hero's Clothes", o.fixed = true;
        return o;
    }
    // the row of "New outfit" (-1: the list is full)
    int new_row() const { return can_add() ? int(outfits.size()) : -1; }
    // the keyboard's answer to ask_name: the name (spaces around it dropped, at most kNameMax characters); a
    // cancel or an empty name changes nothing
    Action named(bool ok, const std::string& text) {
        Action act;
        const int asked = asking_, index = ask_index_;
        asking_ = kAskNone, ask_index_ = -1;
        struct Clear { bool &a, &b; ~Clear() { a = b = false; } } clear{save_ask_, quit_save_};
        const size_t a = text.find_first_not_of(' '), b = text.find_last_not_of(' ');
        const std::string name = a == std::string::npos ? std::string() : utf8_prefix(text.substr(a, b - a + 1), kNameMax);
        if (!open_ || !ok || name.empty() || asked == kAskNone) {
            act.sound = Sound::Cancel;
            return act;
        }
        if (asked == kAskNew) {
            if (!can_add() || look_.empty()) { act.sound = Sound::Blocked; return act; }
            Outfit made;
            made.name = name, made.look = look_;
            outfits.push_back(std::move(made));
            worn_ = int(outfits.size()) - 1;  // (Dec 20 2026) the look is now this outfit, worn
            // (Dec 20 2026) from Save: the page stays as it is (the banner now shows the name); from the Outfits
            // tab's "Add new outfit": the cursor on the new outfit
            if (!save_ask_) tab_ = kOutfitsTab, row_ = int(outfits.size()) - 1, menu_ = -1;
            scroll();
        } else {
            if (index < 0 || size_t(index) >= outfits.size()) { act.sound = Sound::Blocked; return act; }
            outfits[size_t(index)].name = name;
        }
        act.outfits_changed = true, act.sound = Sound::Decide;
        if (quit_save_) quitting_ = false, close(act, true);  // (Dec 21 2026) Save & Exit: saved, now out
        return act;
    }

    void tick(float dt) {
        time_ += dt;
        // the Colors list glides to its place
        const float to = float(top_), step = 1 - std::exp(-dt * std::max(1.0f, layout().list_scroll));
        glide_ += (to - glide_) * step;
        if (std::fabs(to - glide_) < 0.01f) glide_ = to;
    }

    Action input(const Input& in) {
        Action act;
        if (!open_) return act;
        uint32_t stick = 0;
        if (in.ly > 0.5f) stick |= gsp::kPadUp;
        if (in.ly < -0.5f) stick |= gsp::kPadDown;
        if (in.lx < -0.5f) stick |= gsp::kPadLeft;
        if (in.lx > 0.5f) stick |= gsp::kPadRight;
        held_ &= in.buttons | stick;  // held at the opening (the talk's A): ignored until released
        const uint32_t live = in.buttons & ~held_;
        const uint32_t pressed = live & ~prev_;
        prev_ = live;
        uint32_t dirs = (live | (stick & ~held_)) & (gsp::kPadUp | gsp::kPadDown | gsp::kPadLeft | gsp::kPadRight);
        uint32_t fire = dirs & ~dirs_;
        const bool again = dirs && dirs == dirs_;
        if (dirs && dirs == dirs_) {
            repeat_ += in.dt;
            if (repeat_ >= 0.35f) fire = dirs, repeat_ -= 0.12f;
        } else {
            repeat_ = 0;
        }
        dirs_ = dirs;
        // (Dec 5 2026) turning: the right stick only (L / R switch the tabs)
        act.turn = rx_;
        if (asking_ != kAskNone) return act;  // (Dec 6 2026) the keyboard shows: nothing else until its answer
        if (mixing_) return mix_input(act, in, pressed, fire, again);
        if (menu_ >= 0) return menu_input(act, in, pressed, fire);
        if (quitting_) return quit_input(act, in, pressed, fire);
        if (pressed & gsp::kPadB) return ask_quit(act);
        if (pressed & gsp::kPadPlus) return close(act, true);
        if (pressed & (gsp::kPadL | gsp::kPadR)) {
            switch_tab(act, (pressed & gsp::kPadL) ? kColorsTab : kOutfitsTab);
        } else if (fire & gsp::kPadUp) {
            move(act, -1);
        } else if (fire & gsp::kPadDown) {
            move(act, +1);
        } else if (fire & (gsp::kPadLeft | gsp::kPadRight)) {
            const int d = (fire & gsp::kPadLeft) ? -1 : +1;
            (void)d;
            // (Dec 9 2026, Custom Looks) Left / Right do nothing on the rows (the colour is chosen in the mixer, A);
            // (Dec 20 2026) nor on Save / Reset (one above the other: Up / Down)
        } else if (pressed & gsp::kPadA) {
            if (row_ == kButtonsRow) {
                if (button_ == kResetButton) reset(act);
                else save_look(act);
            } else if (tab_ == kColorsTab) {
                start_mix(act);
            } else {
                choose_outfit(act, row_);
            }
        }
        // touch: a tap (released near where it began)
        if (in.touch && !touch_) down_x_ = in.x, down_y_ = in.y;
        if (in.touch) at_x_ = in.x, at_y_ = in.y;
        const bool tap = !in.touch && touch_ && gsp::near(at_x_, at_y_, down_x_, down_y_, gsp::kTapSlop);
        touch_ = in.touch;
        if (tap) return tap_rows(act);
        return act;
    }
    // the right stick's x for the turn (the driver reads it with the buttons)
    void set_right_stick(float rx) { rx_ = std::fabs(rx) > 0.2f ? rx : 0.0f; }

    // the colour name an area shows
    std::string colour_name(Slot s) const {
        const int i = preset_index(look_, s);
        if (i < 0) return texts.custom;
        if (size_t(s) < colour_names.size() && size_t(i) < colour_names[size_t(s)].size()) return colour_names[size_t(s)][size_t(i)];
        return i == 0 ? texts.original : presets(s)[size_t(i)].name;
    }
    std::string area_name(Slot s) const { return size_t(s) < area_names.size() ? area_names[size_t(s)] : slot_label(s); }
    // (this fork) the outfit the look is, exactly (-1: none of them)
    int outfit_index() const {
        for (size_t i = 0; i < outfits.size(); i++)
            if (outfits[i].look == look_) return int(i);
        return -1;
    }
    // (Dec 20 2026) the Now Editing banner's name: the outfit the look is (Hero's Clothes when it is the game's own
    // colours), else "New Outfit": any change from an outfit makes it a new one until it is saved
    // (Dec 20 2026) now: the outfit worn, changed or not (his Outfits mockup: "Shadow Link", 3 changes unsaved)
    std::string editing_name() const {
        const int i = worn();
        if (i < 0) return texts.new_look;
        return outfits[size_t(i)].fixed ? texts.heros_clothes : outfits[size_t(i)].name;
    }
    // (Dec 20 2026) whether Reset and Save have anything to do (else drawn disabled): Reset when the look changed
    // since the page opened; Save when the look is no outfit yet (never over Hero's Clothes or an outfit as it is)
    // and there is room for one more
    bool can_reset() const { return look_ != before_; }
    // (Dec 20 2026) Save: over the worn outfit when it is one of his and changed; else (Hero's Clothes or none worn) as
    // a new outfit, when the look is none of them yet and there is room
    bool save_over() const { const int w = worn(); return w >= 0 && !outfits[size_t(w)].fixed; }
    bool can_save() const {
        if (save_over()) return look_ != outfits[size_t(worn())].look;
        return outfit_index() < 0 && can_add() && !look_.empty();
    }

    std::vector<Command> draw() const {
        using P = gsp::Page;
        const Layout& L = layout();
        std::vector<Command> out;
        if (!open_) return out;
        out.push_back(P::box("nb:window", L.window_x, L.window_y, L.window_w, L.window_h));
        out.push_back(P::box("nb:panel", L.panel_x, L.panel_y, L.panel_w, L.panel_h));
        // (Dec 20 2026) the tabs: both banners drawn (tab-colors-on / tab-outfits-on; tab-colors / tab-outfits for the
        // one not shown when there are such pictures), the other one first (behind), smaller and higher; each with its
        // name in the tab font, scaled with it. No title, no L / R
        for (int pass = 0; pass < 2; pass++) {
            const int t = pass == 0 ? 1 - tab_ : tab_;
            const bool on = t == tab_;
            const TabBox b = tab_box(t, on);
            std::string name = t == kColorsTab ? "nb:tab-colors-on" : "nb:tab-outfits-on";
            const std::string off = t == kColorsTab ? "nb:tab-colors" : "nb:tab-outfits";
            if (!on && picture(off.c_str())) name = off;
            if (picture(name.c_str())) out.push_back(P::box(name.c_str(), b.x, b.y, b.w, b.h));
            else out.push_back(P::box(on ? "nb:tab-on" : "nb:tab", b.x, b.y, b.w, b.h));
            const std::string& label = t == kColorsTab ? texts.colors : texts.outfits;
            uint32_t ink = t == kColorsTab ? (on ? colors.tab_colors : colors.tab_colors_off) : (on ? colors.tab_outfits : colors.tab_outfits_off);
            if (!ink) ink = on ? colors.tab : colors.tab_off;
            const uint32_t edge = t == kColorsTab ? (on ? colors.tab_colors_outline : colors.tab_colors_off_outline)
                                                  : (on ? colors.tab_outfits_outline : colors.tab_outfits_off_outline);
            const std::string text = face(edged(gsp::bold(label), edge), L.tab_font);
            const float want = L.tab_text_size * b.scale, size = fit(text, want, b.w - 12 * b.scale);
            const float cx = b.x + b.w / 2 + L.tab_text_x * b.scale;
            out.push_back(P::text(cx - width(text, size) / 2, b.y + L.tab_text_y * b.scale + (want - size) / 2, size, ink, text));
        }
        // a scrolling Colors list is drawn first: its rows slide under the banner
        const bool scrolls = tab_ == kColorsTab && rows() > shown_rows();
        if (scrolls) draw_colors(out, mixing_);
        editing_banner(out);
        if (scrolls) {}
        else if (tab_ == kColorsTab) draw_colors(out, mixing_);
        else draw_outfits(out);
        const bool options = tab_ == kOutfitsTab && menu_ >= 0 && size_t(menu_) < outfits.size() && !quitting_;
        if (!quitting_ && !mixing_ && !options) button_hints(out);  // (a popup draws them over its darkness)
        // Save and Reset (Dec 20 2026: beside the Now Editing banner, Save above)
        for (int b = 0; b < 2; b++) {
            const bool on = !mixing_ && row_ == kButtonsRow && button_ == b;
            bottom_button(out, b, on, b == kResetButton ? texts.reset : texts.done);
        }
        // (Dec 14 2026) the colour popup over the page, the page darkened under it
        if (mixing_) {
            draw_popup(out);
            button_hints(out);
            return out;
        }
        // (Dec 20 2026) an outfit's options: likewise, with their own cursor
        if (options) {
            draw_options(out);
            button_hints(out);
            return out;
        }
        // the cursor: the game's brackets around the row or button chosen
        const float k = 4 + 2.0f + 2.0f * std::sin(time_ * 6.2831853f * 0.9f);
        if (row_ == kButtonsRow)
            cursor(out, button_x(button_) - k, button_y(button_) - k, kButtonW + 2 * k, kButtonH + 2 * k);
        else
            cursor(out, kRowX - k, row_y(row_ - top_) + L.cursor_inset_y - k, kRowW + 2 * k, row_h() - 2 * L.cursor_inset_y + 2 * k);
        if (quitting_) draw_quit(out);  // (Dec 21 2026) over it all
        return out;
    }
    // (Dec 9 2026) the hex code of a colour, "#RRGGBB"
    static std::string hex_code(uint32_t rgb) {
        static const char* digits = "0123456789ABCDEF";
        std::string h = "#";
        for (int i = 0; i < 6; i++) h += digits[rgb >> (20 - 4 * i) & 0xF];
        return h;
    }

    // (Dec 14 2026) the colour popup's pictures, and what is found in the panel picture (page units): its size, and
    // its pill and panel bands (the pill: the wide band on the far side of the narrow stem from the bigger band)
    static constexpr const char* kPopupBelow = "nb:hex-panel-popup";
    static constexpr const char* kPopupAbove = "nb:hex-panel-above-popup";
    static constexpr const char* kPopupDim = "nb:darkness-overlay";
    static constexpr const char* kPopupHexBox = "nb:hex-box-popup";
    static constexpr const char* kPopupHexFrame = "nb:hex-frame-popup";
    struct PictureShape {
        float w = 0, h = 0;  // the picture's size on the page
        bool bands = false;  // the pill and panel found
        float pill_x0 = 0, pill_x1 = 0, pill_y0 = 0, pill_y1 = 0, panel_y0 = 0, panel_y1 = 0;
    };
    // the driver's (link_appearance_port.cpp): a player picture's size and bands. Unset or false: the defaults below
    static inline bool (*picture_shape)(const std::string& box, PictureShape& s) = nullptr;
    // where the popup is drawn for the chosen row
    struct Popup {
        const char* box = kPopupBelow;
        bool above = false, art = false;
        float x = 0, y = 0, w = 0, h = 0;
        float pill_l = 0, pill_r = 0, pill_t = 0, pill_b = 0, panel_t = 0, panel_b = 0;
    };
    Popup popup() const {
        const Layout& L = layout();
        Popup p;
        // (Dec 21 2026) one row earlier than half way (Tunic too): below it the panel now ends over the A hint
        p.above = 2 * (row_ - top_) + 2 >= std::min(shown_rows(), rows());
        p.box = p.above ? kPopupAbove : kPopupBelow;
        p.art = picture(p.box);
        // the defaults: Alec's hex-panel-popup.png (611 x 455) at 1.5
        PictureShape s;
        s.w = 611 / 1.5f, s.h = 455 / 1.5f, s.bands = true;
        s.pill_x0 = 32 / 1.5f, s.pill_x1 = 590 / 1.5f;
        if (p.above) s.pill_y0 = 371 / 1.5f, s.pill_y1 = 439 / 1.5f, s.panel_y0 = 16 / 1.5f, s.panel_y1 = 338 / 1.5f;
        else s.pill_y0 = 16 / 1.5f, s.pill_y1 = 84 / 1.5f, s.panel_y0 = 117 / 1.5f, s.panel_y1 = 439 / 1.5f;
        PictureShape got;
        if (p.art && picture_shape && picture_shape(p.box, got) && got.w > 0 && got.h > 0) {
            if (got.bands) s = got;
            else s.w = got.w, s.h = got.h;
        }
        const float row_cy = list_y(row_ - top_) + kRowH / 2;
        const float pill_l = kRowX + L.popup_x, pill_cy = row_cy + L.popup_y;
        p.w = s.w, p.h = s.h;
        p.x = pill_l - s.pill_x0, p.y = pill_cy - (s.pill_y0 + s.pill_y1) / 2;
        p.pill_l = p.x + s.pill_x0, p.pill_r = p.x + s.pill_x1, p.pill_t = p.y + s.pill_y0, p.pill_b = p.y + s.pill_y1;
        p.panel_t = p.y + s.panel_y0, p.panel_b = p.y + s.panel_y1;
        return p;
    }
    // each bar's place in the popup
    float track_x() const { return popup().pill_l + layout().popup_bar_x; }
    float track_w() const { return layout().popup_bar_w; }
    float bar_h() const { return layout().popup_bar_h; }
    float bar_top(int b) const {
        const Popup p = popup();
        return p.panel_t + (p.above ? layout().popup_above_bars_y : layout().popup_bars_y) + layout().popup_bar_step * float(b);
    }
    // (Dec 10 2026) the player's own bar pictures (bar-hue, bar-saturation, bar-brightness): (Dec 20 2026) no longer
    // drawn; his tracks (kTrackBoxes) are, with the game's fill in them and bar-knob at the value across the fill
    static inline float& kArtTrackH = layout().mix_art_track_h;
    static constexpr const char* kBarBoxes[3] = {"nb:bar-hue", "nb:bar-saturation", "nb:bar-brightness"};
    // (Dec 20 2026) his three tracks, drawn as they are under the fill; the fill is the game's: the rainbow picture
    // for hue, and for saturation / brightness its left colour with the ramp picture (white, see-through at the left
    // to solid at the right) tinted with its right colour over it. Both made by the port at the fill's own size
    static constexpr const char* kTrackBoxes[3] = {"nb:bar-track-hue", "nb:bar-track-sat", "nb:bar-track-bright"};
    static constexpr const char* kRainbowBox = "nb:bar-gen-rainbow";
    static constexpr const char* kRampBox = "nb:bar-gen-ramp";
    // the fill's place in bar b's track
    float fill_x() const { return track_x() + layout().popup_fill_x; }
    float fill_w() const { return layout().popup_fill_w; }
    float fill_y(int b) const { return bar_top(b) + layout().popup_fill_y; }
    float fill_h() const { return layout().popup_fill_h; }
    static constexpr const char* kKnobBox = "nb:bar-knob";
    static constexpr int kHsbMax[3] = {359, 100, 100};
    // (Dec 10 2026) hue 0..359, saturation and brightness 0..100 to RRGGBB, and back
    static uint32_t hsb_rgb(int h, int s, int v) {
        const float hf = float(((h % 360) + 360) % 360) / 60.0f, sf = float(std::clamp(s, 0, 100)) / 100.0f, vf = float(std::clamp(v, 0, 100)) / 100.0f;
        const int i = int(hf) % 6;
        const float f = hf - std::floor(hf), p = vf * (1 - sf), q = vf * (1 - sf * f), t = vf * (1 - sf * (1 - f));
        float r = vf, g = t, b = p;
        if (i == 1) r = q, g = vf, b = p;
        else if (i == 2) r = p, g = vf, b = t;
        else if (i == 3) r = p, g = q, b = vf;
        else if (i == 4) r = t, g = p, b = vf;
        else if (i == 5) r = vf, g = p, b = q;
        auto c = [](float x) { return uint32_t(std::clamp(int(std::lround(x * 255.0f)), 0, 255)); };
        return c(r) << 16 | c(g) << 8 | c(b);
    }
    static void rgb_hsb(uint32_t rgb, int out[3]) {
        const float r = float(rgb >> 16 & 0xFF) / 255.0f, g = float(rgb >> 8 & 0xFF) / 255.0f, b = float(rgb & 0xFF) / 255.0f;
        const float mx = std::max({r, g, b}), mn = std::min({r, g, b}), d = mx - mn;
        float h = 0;
        if (d > 0) {
            if (mx == r) h = 60.0f * std::fmod((g - b) / d, 6.0f);
            else if (mx == g) h = 60.0f * ((b - r) / d + 2);
            else h = 60.0f * ((r - g) / d + 4);
        }
        if (h < 0) h += 360;
        out[0] = int(std::lround(h)) % 360;
        out[1] = mx > 0 ? int(std::lround(d / mx * 100)) : 0;
        out[2] = int(std::lround(mx * 100));
    }
    static inline bool (*has_picture)(const std::string& box) = nullptr;
    // (Dec 6 2026) the player's own pictures for more of the page (each drawn only when its picture is there, else
    // the page as before): the colour name's plate on the Colors tab ("-on": the area has a colour), the plate behind
    // an outfit's colour circles ("-on": the outfit worn), the line between rows. (Dec 14 2026: the mixer's swatch is
    // gone with the popup)
    static inline float& kLineH = layout().line_h;
    static inline float& kPlusBox = layout().plus_box;
    // (Dec 6 2026) the game's button pictures (CommandGuide_00): the round A / B / X / Y one (52 x 52) and the R
    // shoulder one (68 x 38), at their own shape on the page
    static inline float& kButtonPic = layout().button_pic;
    static inline float& kShoulderW = layout().shoulder_w;
    static inline float& kShoulderH = layout().shoulder_h;
    bool picture(const char* box) const { return has_picture && has_picture(box); }
    // (Dec 6 2026) where a fill picture's fill is, as parts of its width (its first and last column that isn't
    // transparent): the value runs from one to the other. Unset or false: the whole width
    static inline bool (*fill_span)(const std::string& box, float& from, float& to) = nullptr;
    // (Dec 9 2026) a bracket of the player's cursor.png (q: 0 top left, 1 top right, 2 bottom left, 3 bottom right):
    // its size and how far it sits from its corner, in page units. Unset or false: the cursor as before
    static inline bool (*cursor_corner)(int q, float& w, float& h, float& dx, float& dy) = nullptr;

private:
    bool open_ = false;
    Look before_, look_;
    int tab_ = kColorsTab, row_ = 0, button_ = kDoneButton, top_ = 0;
    uint32_t prev_ = 0, held_ = 0, dirs_ = 0;
    float repeat_ = 0, time_ = 0, rx_ = 0;
    bool touch_ = false;
    float down_x_ = 0, down_y_ = 0, at_x_ = 0, at_y_ = 0;
    // (Dec 5 2026) the colour mixer
    bool mixing_ = false;
    int mix_bar_ = 0, mix_button_ = kOkButton, accel_ = 0;
    int hsb_[3] = {0, 0, 0};  // (Dec 10 2026) the mixer's hue, saturation and brightness
    Look mix_before_;
    // (Dec 6 2026) an outfit's options, the delete question, the name asked for (a new outfit, or a rename)
    static constexpr int kAskNone = 0, kAskNew = 1, kAskRename = 2;
    int menu_ = -1, option_ = 0, asking_ = kAskNone, ask_index_ = -1;
    bool confirm_ = false;
    bool quitting_ = false;
    int quit_option_ = kQuitStay;
    bool save_ask_ = false;  // (Dec 20 2026) the name asked for came from Save
    bool quit_save_ = false;  // (Dec 21 2026) from Save & Exit: the page closes once it is named
    // (Dec 20 2026) the outfit worn, the one worn when the page opened, and (from the last closing) its name and the look
    // left on Link, to know at the next opening whether it is still worn
    int worn_ = -1, open_worn_ = -1;
    std::string worn_name_;
    float glide_ = 0;  // (Dec 21 2026) the row at the Colors list's top as drawn, on its way to top_
    Look left_look_;

    // (Dec 21 2026) B on the list: straight out when nothing this visit changed is unsaved, else the exit popup, "Stay" chosen
    Action& ask_quit(Action& act) {
        if (!asks_on_exit()) {
            close(act, true), act.sound = Sound::Cancel;
            return act;
        }
        quitting_ = true, quit_option_ = kQuitStay, act.sound = Sound::Decide;
        return act;
    }
    void stay(Action& act) { quitting_ = false, act.sound = Sound::Cancel; }
    // Save & Exit: what Save does, then the page closes. With his own outfit worn, written over it; with Hero's Clothes or
    // none worn, a new outfit: the keyboard asks its name first (named() closes; cancelled: back to the popup)
    Action& pick_quit(Action& act) {
        if (quit_option_ != kQuitSave) {
            stay(act);
            return act;
        }
        save_look(act);
        if (asking_ != kAskNone) {
            quit_save_ = true;
            return act;
        }
        quitting_ = false;
        return close(act, true);
    }
    Action& quit_input(Action& act, const Input& in, uint32_t pressed, uint32_t fire) {
        if (pressed & gsp::kPadB) {
            stay(act);  // B never loses the colours: it is "Stay"
            return act;
        }
        if (pressed & gsp::kPadA) return pick_quit(act);
        if (fire & (gsp::kPadLeft | gsp::kPadRight)) quit_option_ = 1 - quit_option_, act.sound = Sound::Cursor;
        if (in.touch && !touch_) down_x_ = in.x, down_y_ = in.y;
        if (in.touch) at_x_ = in.x, at_y_ = in.y;
        const bool tap = !in.touch && touch_ && gsp::near(at_x_, at_y_, down_x_, down_y_, gsp::kTapSlop);
        touch_ = in.touch;
        if (tap)
            for (int k = 0; k < kQuitOptions; k++)
                if (gsp::inside(at_x_, at_y_, quit_bx(k), quit_by(), layout().exit_button_w, layout().exit_button_h)) {
                    quit_option_ = k;
                    return pick_quit(act);
                }
        return act;
    }
    // darkness-overlay.png over the window (without it: half black)
    void darken(std::vector<Command>& out) const {
        const Layout& L = layout();
        PictureShape dim;
        if (picture(kPopupDim) && picture_shape && picture_shape(kPopupDim, dim) && dim.w > 0 && dim.h > 0)
            out.push_back(gsp::Page::box(kPopupDim, L.window_x, L.window_y, dim.w, dim.h));
        else
            out.push_back(gsp::Page::rect(L.window_x, L.window_y, L.window_w, L.window_h, 0x00000080));
    }
    // (Dec 21 2026) the exit popup (his Links_Look_UI_EXIT.png): the page as it was with its cursor, darkened; the button
    // hints over the darkness; options-panel.png at exit-x / -y at its own size with the words and the two buttons on
    // exit-plate / exit-plate-on (the chosen one; without them plate / plate-on)
    void draw_quit(std::vector<Command>& out) const {
        using P = gsp::Page;
        const Layout& L = layout();
        darken(out);
        button_hints(out);
        float pw = 587 / 1.5f, ph = 204 / 1.5f;
        PictureShape got;
        if (picture("nb:options-panel")) {
            if (picture_shape && picture_shape("nb:options-panel", got) && got.w > 0 && got.h > 0) pw = got.w, ph = got.h;
            out.push_back(P::box("nb:options-panel", L.exit_x, L.exit_y, pw, ph));
        } else {
            out.push_back(P::rect(L.exit_x, L.exit_y, pw, ph, 0xD3C2A4FF));
        }
        const std::string ask = face(texts.exit_unsaved, L.label_font);
        const float as = fit(ask, L.exit_text_size, pw - 2 * L.exit_text_x);
        out.push_back(P::text(L.exit_x + L.exit_text_x, L.exit_y + L.exit_text_y + (L.exit_text_size - as) / 2, as, colors.text, ask));
        for (int k = 0; k < kQuitOptions; k++) {
            const bool on = k == quit_option_;
            const char* pic = on ? (picture("nb:exit-plate-on") ? "nb:exit-plate-on" : "nb:plate-on")
                                 : (picture("nb:exit-plate") ? "nb:exit-plate" : "nb:plate");
            out.push_back(P::box(pic, quit_bx(k), quit_by(), L.exit_button_w, L.exit_button_h));
            const std::string& word = k == kQuitSave ? texts.save_and_exit : texts.exit_stay;
            const std::string t = face(L.button_text_bold > 0.5f ? edged(gsp::bold(word), colors.button_outline) : word, L.button_font);
            const float size = fit(t, L.exit_button_text_size, L.exit_button_w - 16);
            out.push_back(P::text(quit_bx(k) + (L.exit_button_w - width(t, size)) / 2 + L.exit_button_text_x,
                                  quit_by() + L.exit_button_text_y + (L.exit_button_text_size - size) / 2, size, colors.button, t));
        }
        if (L.exit_cursor > 0.5f) {
            const float k = 4 + 2.0f + 2.0f * std::sin(time_ * 6.2831853f * 0.9f);
            cursor(out, quit_bx(quit_option_) - k, quit_by() - k, L.exit_button_w + 2 * k, L.exit_button_h + 2 * k);
        }
    }

    // A on an Outfits row: the outfit's options, or "New outfit"
    void choose_outfit(Action& act, int r) {
        // (Dec 20 2026) Hero's Clothes too: its options, only Wear enabled
        if (r >= 0 && size_t(r) < outfits.size()) {
            menu_ = r, option_ = kWearOption, confirm_ = false, act.sound = Sound::Decide;
        } else if (r == new_row()) {
            new_outfit(act);
        } else {
            act.sound = Sound::Blocked;
        }
    }
    // "New outfit": the look on Link, under a name the player gives (an "Original" look has nothing to keep)
    void new_outfit(Action& act) {
        if (!can_add() || look_.empty()) { act.sound = Sound::Blocked; return; }
        asking_ = kAskNew, ask_index_ = -1;
        act.ask_name = true, act.name_initial = free_name(), act.sound = Sound::Decide;
    }
    std::string free_name() const {
        for (int n = 1;; n++) {
            const std::string name = texts.outfit + " " + std::to_string(n);
            if (std::none_of(outfits.begin(), outfits.end(), [&](const Outfit& o) { return o.name == name; })) return name;
        }
    }
    int options() const { return confirm_ ? 2 : kOptions; }
    void close_menu(Action& act, Sound s) { menu_ = -1, confirm_ = false, act.sound = s; }
    void pick_option(Action& act) {
        const size_t i = size_t(menu_);
        if (i >= outfits.size()) { close_menu(act, Sound::Blocked); return; }
        if (!option_enabled(option_)) { act.sound = Sound::Blocked; return; }
        if (confirm_) {
            if (option_ == kConfirmKeep) {
                confirm_ = false, option_ = kDeleteOption, act.sound = Sound::Cancel;
                return;
            }
            outfits.erase(outfits.begin() + std::ptrdiff_t(i));
            // (Dec 20 2026) the worn one deleted: none worn (the look stays on Link, "New Outfit"); one after it moves up
            if (worn_ == int(i)) worn_ = -1;
            else if (worn_ > int(i)) worn_--;
            if (open_worn_ == int(i)) open_worn_ = -1;
            else if (open_worn_ > int(i)) open_worn_--;
            row_ = std::min(row_, rows() - 1), top_ = std::min(top_, std::max(0, rows() - shown_rows()));
            scroll(), close_menu(act, Sound::Decide), act.outfits_changed = true;
            return;
        }
        switch (option_) {
        case kWearOption:
            wear(act, menu_);
            close_menu(act, Sound::Decide);
            break;
        case kRecolorOption:
            // (Dec 20 2026) put it on and flip to the Colors tab (the cursor on the first area)
            if (can_wear(menu_)) wear(act, menu_);
            close_menu(act, Sound::Decide);
            tab_ = kColorsTab, row_ = 0, top_ = 0;
            break;
        case kRenameOption:
            asking_ = kAskRename, ask_index_ = menu_;
            act.ask_name = true, act.name_initial = outfits[i].name;
            close_menu(act, Sound::Decide);
            break;
        default:
            confirm_ = true, option_ = kConfirmKeep, act.sound = Sound::Decide;  // Keep first: a stray A loses nothing
            break;
        }
    }
    // (Dec 20 2026) the options popup (his Links_Look_UI_OUTFITS_SELECTED.png): options-panel.png over the outfit's row,
    // the outfit's name and circles in their places, the buttons in a row below them. Left / Right choose a button
public:
    // (Dec 20 2026) whether option k does anything for the outfit whose options show (else drawn disabled, blocked):
    // Hero's Clothes only Wear; Wear not on the outfit already worn as it is
    bool option_enabled(int k) const {
        if (confirm_) return true;
        if (menu_ < 0 || size_t(menu_) >= outfits.size()) return false;
        if (k == kWearOption) return can_wear(menu_);
        return !outfits[size_t(menu_)].fixed;
    }
    struct OptionsBox { float x, y, w, h; };
    OptionsBox options_box() const {
        const Layout& L = layout();
        OptionsBox b{L.options_x, row_y(menu_ - top_) + L.options_y, 587 / 1.5f, 204 / 1.5f};
        PictureShape got;
        if (picture("nb:options-panel") && picture_shape && picture_shape("nb:options-panel", got) && got.w > 0 && got.h > 0)
            b.w = got.w, b.h = got.h;
        return b;
    }
    float option_bx(int k) const { return options_box().x + layout().option_x + layout().option_step * float(k); }
    float option_by() const { return options_box().y + layout().option_y; }

private:
    Action& menu_input(Action& act, const Input& in, uint32_t pressed, uint32_t fire) {
        if (pressed & gsp::kPadB) {
            if (confirm_) confirm_ = false, option_ = kDeleteOption, act.sound = Sound::Cancel;
            else close_menu(act, Sound::Cancel);
        } else if (pressed & gsp::kPadA) {
            pick_option(act);
        } else if (fire & (gsp::kPadLeft | gsp::kPadRight)) {
            const int n = options();
            option_ = (option_ + ((fire & gsp::kPadLeft) ? n - 1 : 1)) % n, act.sound = Sound::Cursor;
        }
        if (in.touch && !touch_) down_x_ = in.x, down_y_ = in.y;
        if (in.touch) at_x_ = in.x, at_y_ = in.y;
        const bool tap = !in.touch && touch_ && gsp::near(at_x_, at_y_, down_x_, down_y_, gsp::kTapSlop);
        touch_ = in.touch;
        if (tap) {
            const OptionsBox b = options_box();
            if (!gsp::inside(at_x_, at_y_, b.x, b.y, b.w, b.h)) {
                close_menu(act, Sound::Cancel);
                return act;
            }
            for (int k = 0; k < options(); k++)
                if (gsp::inside(at_x_, at_y_, option_bx(k), option_by(), layout().option_w, layout().option_h)) {
                    option_ = k;
                    pick_option(act);
                    break;
                }
        }
        return act;
    }

    void switch_tab(Action& act, int t) {
        if (t == tab_) { act.sound = Sound::Blocked; return; }
        tab_ = t, top_ = 0, glide_ = 0, act.sound = Sound::Cursor;
        if (row_ != kButtonsRow) row_ = t == kOutfitsTab ? std::max(0, worn()) : 0;
        scroll();
    }
    // Up / Down through the buttons and the list, wrapping around. (Dec 20 2026) Save above Reset above the list: Up
    // from the first row is Reset, then Save; Down from the last row is Save
    void move(Action& act, int d) {
        const int n = rows(), total = n + 2;
        int at = row_ == kButtonsRow ? (button_ == kDoneButton ? 0 : 1) : 2 + row_;
        at = ((at + d) % total + total) % total;
        if (at < 2) row_ = kButtonsRow, button_ = at == 0 ? kDoneButton : kResetButton;
        else row_ = at - 2;
        scroll(), act.sound = Sound::Cursor;
    }
    // (Dec 20 2026) Save: the look on Link kept as a new outfit under a name the player gives (the keyboard), the page
    // staying as it is. Nothing to save when the look already is one of the outfits (Hero's Clothes included), or
    // the outfits are full
    void save_look(Action& act) {
        if (!can_save()) { act.sound = Sound::Blocked; return; }
        if (save_over()) {  // (Dec 20 2026) the changes written over the worn outfit
            outfits[size_t(worn())].look = look_, act.outfits_changed = true, act.sound = Sound::Decide;
            return;
        }
        asking_ = kAskNew, ask_index_ = -1, save_ask_ = true;
        act.ask_name = true, act.name_initial = free_name(), act.sound = Sound::Decide;
    }
    void scroll() {
        if (row_ == kButtonsRow) return;
        if (row_ < top_) top_ = row_;
        if (row_ >= top_ + shown_rows()) top_ = row_ - shown_rows() + 1;
    }
    // (Dec 20 2026) worn: the outfit's colours on Link and it the worn one (nothing to do when it already is, unchanged)
    bool can_wear(int i) const { return i >= 0 && size_t(i) < outfits.size() && !(worn() == i && look_ == outfits[size_t(i)].look); }
    void wear(Action& act, int i) {
        if (!can_wear(i)) { act.sound = Sound::Blocked; return; }
        worn_ = i, act.sound = Sound::Decide;
        if (look_ != outfits[size_t(i)].look) look_ = outfits[size_t(i)].look, act.changed = true;  // same colours: only worn_
    }
    Action& tap_rows(Action& act) {
        // the prompts (top right): Back (the exit question), then the action
        if (on_back(at_x_, at_y_)) return ask_quit(act);
        for (int t = 0; t < 2; t++) {
            const TabBox b = tab_box(t, t == tab_);
            if (gsp::inside(at_x_, at_y_, b.x, std::max(0.0f, b.y), b.w, b.h + std::min(0.0f, b.y))) {
                switch_tab(act, t);
                return act;
            }
        }
        for (int b = 0; b < 2; b++)
            if (gsp::inside(at_x_, at_y_, button_x(b), button_y(b), kButtonW, kButtonH)) {
                row_ = kButtonsRow, button_ = b;
                if (b == kResetButton) reset(act);
                else save_look(act);
                return act;
            }
        for (int i = 0; i < shown_rows() && top_ + i < rows(); i++) {
            if (!gsp::inside(at_x_, at_y_, kRowX, row_y(i), kRowW, row_h())) continue;
            const int r = top_ + i;
            if (r != row_) row_ = r, act.sound = Sound::Cursor;
            if (tab_ == kColorsTab && at_x_ >= kValueX) start_mix(act);  // (Dec 9 2026) the value box: the mixer
            else if (tab_ == kOutfitsTab) choose_outfit(act, r);
        }
        return act;
    }
    void draw_colors(std::vector<Command>& out, bool under_popup = false) const {
        using P = gsp::Page;
        const Layout& L = layout();
        const int n = rows(), shown = shown_rows();
        const float top = list_y(0), bottom = list_y(std::min(n, shown));
        for (int r = 0; r < n; r++) {
            const float y = n > shown ? kListY + kRowH * (float(r) - glide_) : list_y(r);
            // past the list's edges a row fades out
            float alpha = 1;
            if (y < top - 0.1f) alpha = 1 - (top - y) / std::max(1.0f, L.list_fade_top);
            else if (y + kRowH > bottom + 0.1f) alpha = 1 - (y + kRowH - bottom) / std::max(1.0f, L.list_fade);
            if (alpha <= 0.02f) continue;
            const size_t first = out.size();
            const bool sel = r == row_ && !under_popup;
            if (L.row_lines > 0.5f && r && !sel && r != row_ + 1) rule(out, y);
            const Slot s = area(r);
            const bool set = look_.has(s);
            const uint32_t rgb = set ? look_.colour(s) : originals[size_t(s)];
            // the area's colour circle, its name, and a box in its colour with its hex code (Dec 9 2026, Custom Looks)
            chip(out, kRowX + L.chip_x, y + kRowH / 2, L.chip_r, s, set ? look_.colour(s) : kUnknown);
            label(out, kRowX + L.label_x, y, area_name(s), sel, 0, model_areas ? area_room() : 0);
            value_box(out, y, rgb);
            if (alpha < 1)
                for (size_t i = first; i < out.size(); i++) out[i].rgba = (out[i].rgba & 0xFFFFFF00) | uint32_t(std::lround(float(out[i].rgba & 0xFF) * alpha));
        }
        if (n > shown) {  // (between the names and the boxes)
            const float x = kRowX + L.value_x - 10;
            if (top_ > 0) chevron_up(out, x, top + 2, false);
            if (top_ + shown < n) chevron_up(out, x, bottom - 2, true);
        }
    }
    // (Dec 9 2026) a row's name, in the label's size and colour (bold when chosen if label-bold-selected is 1)
    // room: the most width it may take (0: any), drawn smaller to fit
    void label(std::vector<Command>& out, float x, float y, const std::string& name, bool sel, uint32_t ink = 0, float room = 0) const {
        const Layout& L = layout();
        const bool b = sel && L.label_bold_selected > 0.5f;
        const std::string text = face(b ? gsp::bold(name) : name, L.label_font);
        const float size = room > 0 ? fit(text, L.label_size, room) : L.label_size;
        out.push_back(gsp::Page::text(x, y + L.label_y + (L.label_size - size) / 2, size, ink ? ink : colors.text, text));
    }
    // (Dec 9 2026) the value box of a Colors row at y: the player's hex-box picture tinted with the colour (white where
    // the colour goes) and hex-frame over it, else a box in the colour with a darker border; the hex code on it
    static float area_room() { return layout().value_x - layout().label_x - 20; }
    void value_box(std::vector<Command>& out, float y, uint32_t rgb) const {
        using P = gsp::Page;
        const Layout& L = layout();
        float x = kValueX, by = y + L.value_y, w = L.value_w, h = L.value_h;
        const bool known = rgb != kUnknown;
        const uint32_t fill = known ? rgb : 0xFFFFFF;
        // (Dec 14 2026) his hex-box / hex-frame drawn at their own size, centred where value-x / -y / -w / -h put the box
        const float cx = x + w / 2, cy = by + h / 2;
        auto own = [&](const char* box, float& bx, float& bby, float& bw, float& bh) {
            PictureShape s;
            bx = x, bby = by, bw = w, bh = h;
            if (picture(box) && picture_shape && picture_shape(box, s) && s.w > 0 && s.h > 0) bw = s.w, bh = s.h, bx = cx - bw / 2, bby = cy - bh / 2;
        };
        if (picture("nb:hex-box")) {
            own("nb:hex-box", x, by, w, h);
            Command c = P::box("nb:hex-box", x, by, w, h);
            c.rgba = (fill << 8) | 0xFF;
            out.push_back(c);
        } else {
            auto dark = [&](int sh) { return uint32_t(std::lround(float(fill >> sh & 0xFF) * 0.62f)) << sh; };
            const uint32_t edge = dark(16) | dark(8) | dark(0);
            out.push_back(P::rect(x, by, w, h, (edge << 8) | 0xFF));
            out.push_back(P::rect(x + 3, by + 3, w - 6, h - 6, (fill << 8) | 0xFF));
        }
        if (picture("nb:hex-frame")) {
            float fx, fy, fw, fh;
            own("nb:hex-frame", fx, fy, fw, fh);
            out.push_back(P::box("nb:hex-frame", fx, fy, fw, fh));
        }
        const std::string text = face(edged(gsp::bold(known ? hex_code(rgb) : texts.original), colors.label_outline), L.value_font);
        const float size = fit(text, L.value_text_size, w - 12);
        out.push_back(P::text(cx - width(text, size) / 2, y + L.value_text_y + (L.value_text_size - size) / 2, size,
                              colors.label, text));
    }
    // (Dec 20 2026) one outfit's row at y (his Outfits mockup): the worn one on worn-row.png (its arrow in it), its name
    // in worn-name; the name; the colour circles, no plate, only when `dots` (the chosen row, the worn row, the options)
    void outfit_row(std::vector<Command>& out, const Outfit& o, float y, bool bold, bool worn, bool dots) const {
        using P = gsp::Page;
        const Layout& L = layout();
        if (worn) {
            PictureShape got;
            float w = 604 / 1.5f, h = 92 / 1.5f;
            if (picture_shape && picture_shape("nb:worn-row", got) && got.w > 0 && got.h > 0) w = got.w, h = got.h;
            if (picture("nb:worn-row")) out.push_back(P::box("nb:worn-row", L.worn_row_x, y + L.worn_row_y, w, h));
            else out.push_back(P::rect(L.worn_row_x, y + L.worn_row_y + 6, w - 8, h - 14, 0xACD869FF));
        }
        label(out, kRowX + L.outfit_name_x, y, o.fixed ? texts.heros_clothes : o.name, bold, worn ? colors.worn_name : 0);
        if (!dots) return;
        // (Dec 21 2026) the first 8 rows of the Colors tab: the 8 areas, or a custom model's first 8 parts
        for (int k = 0; k < kSlots && size_t(k) < areas.size(); k++) {
            const Slot s = area(k);
            chip(out, kRowX + L.outfit_dot_x + L.outfit_dot_step * float(k), y + L.outfit_dot_y, L.outfit_dot_r, s,
                 o.look.has(s) ? o.look.colour(s) : kUnknown);
        }
    }
    void draw_outfits(std::vector<Command>& out) const {
        using P = gsp::Page;
        const int worn = this->worn(), n = rows(), shown = shown_rows();
        if (outfits.empty() && !can_add()) {
            const std::string t = face(texts.no_outfit, layout().label_font);
            const float w = width(t, layout().label_size);
            out.push_back(P::text(kRowX + (kRowW - w) / 2, row_y(0) + layout().label_y, layout().label_size, colors.text_soft, t));
            return;
        }
        // the worn row first (its strip reaches past the rows), then the others over it
        for (int pass = 0; pass < 2; pass++)
            for (int i = 0; i < shown && top_ + i < n; i++) {
                const int r = top_ + i;
                if ((r == worn) != (pass == 0)) continue;
                const float y = row_y(i);
                const bool sel = r == row_ && menu_ < 0;
                if (r == new_row()) {
                    // (Dec 9 2026, the Outfits mockup) "+ Add new outfit" in the soft colour, at the names' place
                    label(out, kRowX + layout().outfit_name_x, y, "+ " + texts.new_outfit, sel, colors.text_soft);
                    continue;
                }
                outfit_row(out, outfits[size_t(r)], y, sel, r == worn, sel || r == worn);
            }
        if (top_ > 0) chevron_up(out, kRowX + kRowW / 2, row_y(0) - 4, false);
        if (top_ + shown < n) chevron_up(out, kRowX + kRowW / 2, row_y(shown) + 4, true);
    }
    // (Dec 20 2026) an outfit's options over the list (his Links_Look_UI_OUTFITS_SELECTED.png): the page darkened,
    // options-panel.png over the outfit's row, the outfit's name and circles where they are in the list, the four
    // buttons on his Save / Reset plates (plate-on chosen, plate-disabled when it does nothing), the cursor on the
    // chosen one. Delete asks on the same panel: the question in the name's place, Keep and Delete
    void draw_options(std::vector<Command>& out) const {
        using P = gsp::Page;
        const Layout& L = layout();
        darken(out);
        const OptionsBox b = options_box();
        if (picture("nb:options-panel")) out.push_back(P::box("nb:options-panel", b.x, b.y, b.w, b.h));
        else out.push_back(P::rect(b.x, b.y, b.w, b.h, 0xD3C2A4FF));
        const Outfit& o = outfits[size_t(menu_)];
        const float y = row_y(menu_ - top_);
        if (confirm_) label(out, kRowX + L.outfit_name_x, y, texts.delete_ask, false);
        else outfit_row(out, o, y, false, false, true);
        for (int k = 0; k < options(); k++) {
            const std::string& word = confirm_ ? (k == kConfirmDelete ? texts.remove : texts.keep)
                                               : (k == kWearOption ? texts.wear : k == kRecolorOption ? texts.save_look
                                                  : k == kRenameOption ? texts.rename : texts.remove);
            const bool on = k == option_, idle = !option_enabled(k);
            const char* pic = on ? "nb:plate-on" : "nb:plate";
            bool tint = false;
            if (idle && !on) {
                if (picture("nb:plate-disabled")) pic = "nb:plate-disabled";
                else tint = true;
            }
            const float x = option_bx(k), by = option_by();
            Command c = P::box(pic, x, by, L.option_w, L.option_h);
            if (tint) c.rgba = 0xB4B4B4FF;
            out.push_back(c);
            const std::string t = face(L.button_text_bold > 0.5f ? edged(gsp::bold(word), colors.button_outline) : word, L.button_font);
            const float size = fit(t, L.button_text_size, L.option_w - 8);
            const float ty = by + (L.option_h - size) / 2 - 1;
            out.push_back(P::text(x + (L.option_w - width(t, size)) / 2 + L.button_text_x * L.option_w / L.button_w, ty, size,
                                  idle ? colors.button_off : colors.button, t));
        }
        const float k = 4 + 2.0f + 2.0f * std::sin(time_ * 6.2831853f * 0.9f);
        cursor(out, option_bx(option_) - k, option_by() - k, L.option_w + 2 * k, L.option_h + 2 * k);
    }

    Slot mix_slot() const { return area(row_); }
    // (Dec 10 2026) where a bar's value runs, as parts of the track's width: its picture's span, else the whole width
    void span(int b, float& from, float& to) const {
        from = 0, to = 1;
        if (picture(kBarBoxes[b]) && fill_span && fill_span(kBarBoxes[b], from, to) && to > from) return;
        from = 0, to = 1;
    }
    static int channel(uint32_t rgb, int b) { return int(rgb >> (16 - 8 * b) & 0xFF); }
    static uint32_t with_channel(uint32_t rgb, int b, int v) {
        const int shift = 16 - 8 * b;
        return (rgb & ~(0xFFu << shift)) | (uint32_t(std::clamp(v, 0, 255)) << shift);
    }
    // the colour the mixer starts from: the area's chosen colour, else (Dec 6 2026) its colour in the game, else (not
    // known yet) its first preset
    uint32_t mix_colour() const {
        const Slot s = mix_slot();
        if (look_.has(s)) return look_.colour(s);
        if (originals[size_t(s)] != kUnknown) return originals[size_t(s)];
        const auto& p = presets(s);
        return p.size() > 1 ? p[1].rgb : 0x808080;
    }
    void start_mix(Action& act) {
        mix_before_ = look_, mixing_ = true, mix_bar_ = 0, mix_button_ = kOkButton, accel_ = 0, act.sound = Sound::Decide;
        if (!look_.has(mix_slot())) look_.put(mix_slot(), mix_colour()), act.changed = true;
        rgb_hsb(mix_colour(), hsb_);
    }
    Action& end_mix(Action& act, bool keep) {
        mixing_ = false, act.sound = keep ? Sound::Decide : Sound::Cancel;
        if (!keep && look_ != mix_before_) look_ = mix_before_, act.changed = true;
        return act;
    }
    // (Dec 10 2026) a bar to v: hue wraps round (359 -> 0), saturation and brightness stop at 0 and 100
    void set_bar(Action& act, int b, int v, bool fresh) {
        const int mx = kHsbMax[b];
        v = b == 0 ? ((v % (mx + 1)) + mx + 1) % (mx + 1) : std::clamp(v, 0, mx);
        if (v == hsb_[b]) {
            if (fresh) act.sound = Sound::Blocked;
            return;
        }
        hsb_[b] = v, act.sound = Sound::Change;
        const uint32_t next = hsb_rgb(hsb_[0], hsb_[1], hsb_[2]);
        if (next != mix_colour()) look_.put(mix_slot(), next), act.changed = true;
    }
    Action& mix_input(Action& act, const Input& in, uint32_t pressed, uint32_t fire, bool again) {
        // (Dec 14 2026) Alec: B closes the popup and keeps the colour, as A and + do
        if (pressed & (gsp::kPadB | gsp::kPadA | gsp::kPadPlus)) return end_mix(act, true);
        if (fire & (gsp::kPadUp | gsp::kPadDown)) {
            // the three bars, wrapping around
            const int next = (mix_bar_ + ((fire & gsp::kPadUp) ? 2 : 1)) % 3;
            if (next != mix_bar_) mix_bar_ = next, act.sound = Sound::Cursor;
            accel_ = 0;
        } else if (pressed & (gsp::kPadL | gsp::kPadR)) {
            // (Dec 6 2026) L / R: the bar by 10
            set_bar(act, mix_bar_, hsb_[mix_bar_] + ((pressed & gsp::kPadL) ? -10 : 10), true);
            accel_ = 0;
        } else if (fire & (gsp::kPadLeft | gsp::kPadRight)) {
            accel_ = again ? accel_ + 1 : 0;
            // held: faster the longer (hue 1, 5, 17 a step; saturation and brightness 1, 2, 5)
            const bool hue = mix_bar_ == 0;
            const int by = accel_ < 8 ? 1 : accel_ < 20 ? (hue ? 5 : 2) : (hue ? 17 : 5);
            set_bar(act, mix_bar_, hsb_[mix_bar_] + ((fire & gsp::kPadLeft) ? -by : by), !again);
        }
        // touch: a tap on a bar sets it there; a tap off the popup closes it (keeping the colour)
        if (in.touch && !touch_) down_x_ = in.x, down_y_ = in.y;
        if (in.touch) at_x_ = in.x, at_y_ = in.y;
        const bool tap = !in.touch && touch_ && gsp::near(at_x_, at_y_, down_x_, down_y_, gsp::kTapSlop);
        touch_ = in.touch;
        if (tap) {
            const Popup pop = popup();
            if (!gsp::inside(at_x_, at_y_, pop.x, pop.y, pop.w, pop.h)) return end_mix(act, true);
            // (Dec 20 2026) the value runs across the fill (popup-fill-*), from its left edge to its right
            const float tx = track_x(), tw = track_w();
            for (int b = 0; b < 3; b++) {
                const float top = bar_top(b) + layout().popup_label_y;
                if (!gsp::inside(at_x_, at_y_, pop.pill_l, top, pop.pill_r - pop.pill_l, bar_top(b) + bar_h() - top)) continue;
                if (b != mix_bar_) mix_bar_ = b, act.sound = Sound::Cursor;
                const float x0 = fill_x(), w = fill_w();
                if (at_x_ >= tx - 10 && at_x_ <= tx + tw + 10 && w > 0)
                    set_bar(act, b, int(std::lround(std::clamp((at_x_ - x0) / w, 0.0f, 1.0f) * float(kHsbMax[b]))), false);
            }
        }
        return act;
    }
    // (Dec 14 2026) the colour popup: the window darkened, then his panel picture on the chosen row with the row's colour
    // circle and name on its pill, the hex badge at the pill's right end, and the three bars on the panel
    void draw_popup(std::vector<Command>& out) const {
        using P = gsp::Page;
        const Layout& L = layout();
        const Slot s = mix_slot();
        const uint32_t rgb = mix_colour();
        if (picture(kPopupDim)) {
            // his darkness at its own size from the window's corner (the window's size without the shape hook)
            PictureShape dim;
            dim.w = L.window_w, dim.h = L.window_h;
            if (picture_shape) {
                PictureShape got;
                if (picture_shape(kPopupDim, got) && got.w > 0 && got.h > 0) dim = got;
            }
            out.push_back(P::box(kPopupDim, L.window_x, L.window_y, dim.w, dim.h));
        } else
            out.push_back(P::rect(L.window_x, L.window_y, L.window_w, L.window_h, 0x00000080));
        const Popup pop = popup();
        if (pop.art) {
            out.push_back(P::box(pop.box, pop.x, pop.y, pop.w, pop.h));
        } else {
            // without his picture: plain paper in the pill's and the panel's places
            out.push_back(P::rect(pop.pill_l, pop.pill_t, pop.pill_r - pop.pill_l, pop.pill_b - pop.pill_t, 0xF7F7F7FF));
            out.push_back(P::rect(pop.x, pop.panel_t, pop.w, pop.panel_b - pop.panel_t, 0xF7F7F7FF));
        }
        // the row on the pill: its colour circle and its name, at the row's own places, centred on the pill
        const float pill_cy = (pop.pill_t + pop.pill_b) / 2;
        chip(out, kRowX + L.chip_x, pill_cy, L.chip_r, s, rgb);
        label(out, kRowX + L.label_x, pill_cy - kRowH / 2, area_name(s), true, 0, model_areas ? area_room() : 0);
        // the hex badge: hex-box-popup tinted with the colour, hex-frame-popup over it (their own sizes), the hex code
        {
            float bw = 174, bh = 48;  // his 261 x 72 at 1.5
            PictureShape got;
            const char* size_from = picture(kPopupHexBox) ? kPopupHexBox : kPopupHexFrame;
            if (picture(size_from) && picture_shape && picture_shape(size_from, got) && got.w > 0 && got.h > 0) bw = got.w, bh = got.h;
            const float bx = pop.pill_r - bw + L.popup_hex_x, by = pop.pill_t + L.popup_hex_y;
            if (picture(kPopupHexBox)) {
                Command c = P::box(kPopupHexBox, bx, by, bw, bh);
                c.rgba = (rgb << 8) | 0xFF;
                out.push_back(c);
            } else {
                out.push_back(P::rect(bx, by, bw, bh, (rgb << 8) | 0xFF));
            }
            if (picture(kPopupHexFrame)) {
                float fw = bw, fh = bh;
                if (picture_shape && picture_shape(kPopupHexFrame, got) && got.w > 0 && got.h > 0) fw = got.w, fh = got.h;
                out.push_back(P::box(kPopupHexFrame, bx + bw - fw, by, fw, fh));
            }
            // the hex code where the row's own is drawn (Alec's mockups: the same place), the row being under the pill
            const std::string text = face(edged(gsp::bold(hex_code(rgb)), colors.label_outline), L.value_font);
            const float want = L.popup_hex_text_size > 0 ? L.popup_hex_text_size : L.value_text_size;
            const float size = fit(text, want, bw - 16);
            const float row_y = pill_cy - kRowH / 2, tcx = kValueX + L.value_w / 2 + L.popup_hex_text_x;
            out.push_back(P::text(tcx - width(text, size) / 2, row_y + L.value_text_y + (want - size) / 2 + L.popup_hex_text_y, size,
                                  colors.label, text));
        }
        // the bars: each one's name above it, the bar (his pictures whole, else drawn), the knob, the number at its right
        const float tx = track_x(), tw = track_w(), bh = bar_h();
        for (int b = 0; b < 3; b++) {
            const float y = bar_top(b);
            {
                const std::string name = face(texts.channels[b], L.mix_font);  // (his mockups: the chosen one not bold)
                out.push_back(P::text(pop.pill_l + L.popup_label_x, y + L.popup_label_y, L.popup_label_size, colors.text, name));
            }
            const int v = hsb_[b];
            const float frac = float(v) / float(kHsbMax[b]);
            // (Dec 20 2026) his track for this bar as it is (bar-track-hue / -sat / -bright), then the game's fill in it at
            // popup-fill-*: hue round the rainbow; saturation grey to full at this hue and brightness (white to the colour
            // at full brightness); brightness black to this hue and saturation at full
            if (picture(kTrackBoxes[b])) out.push_back(P::box(kTrackBoxes[b], tx, y, tw, bh));
            else out.push_back(P::rect(tx, y, tw, bh, 0x000000A0));
            const float fx = fill_x(), fy = fill_y(b), fw = fill_w(), fh = fill_h();
            const uint32_t left = b == 0 ? 0 : b == 1 ? hsb_rgb(hsb_[0], 0, hsb_[2]) : 0x000000;
            const uint32_t right = b == 0 ? 0 : b == 1 ? hsb_rgb(hsb_[0], 100, hsb_[2]) : hsb_rgb(hsb_[0], hsb_[1], 100);
            if (b == 0 && picture(kRainbowBox)) {
                out.push_back(P::box(kRainbowBox, fx, fy, fw, fh));
            } else if (b != 0 && picture(kRampBox)) {
                // a straight blend from left to right: the left colour, the ramp tinted with the right one over it
                out.push_back(P::rect(fx, fy, fw, fh, (left << 8) | 0xFF));
                Command ramp = P::box(kRampBox, fx, fy, fw, fh);
                ramp.rgba = (right << 8) | 0xFF;
                out.push_back(ramp);
            } else {
                constexpr int kSteps = 36;
                for (int i = 0; i < kSteps; i++) {
                    const float t = (float(i) + 0.5f) / float(kSteps);
                    const uint32_t c = b == 0 ? hsb_rgb(int(std::lround(t * 359)), 100, 100)
                                       : b == 1 ? hsb_rgb(hsb_[0], int(std::lround(t * 100)), hsb_[2])
                                                : hsb_rgb(hsb_[0], hsb_[1], int(std::lround(t * 100)));
                    out.push_back(P::rect(fx + fw * float(i) / kSteps, fy, fw / kSteps + 0.5f, fh, (c << 8) | 0xFF));
                }
            }
            // the knob at the value (the fill's left edge 0, its right edge the top), centred on the fill: his bar-knob,
            // else the black and white one
            const float kx = fx + fw * frac, kcy = fy + fh / 2;
            if (picture(kKnobBox)) {
                out.push_back(P::box(kKnobBox, kx - L.mix_knob_w / 2, kcy - L.mix_knob_h / 2, L.mix_knob_w, L.mix_knob_h));
            } else {
                out.push_back(P::rect(kx - 4, kcy - fh / 2 - 7, 8, fh + 14, 0x000000FF));
                out.push_back(P::rect(kx - 2, kcy - fh / 2 - 5, 4, fh + 10, 0xFFFFFFFF));
            }
            const std::string value = face(gsp::bold(std::to_string(v)), L.mix_font);
            out.push_back(P::text(pop.pill_l + L.popup_value_right - width(value, L.popup_value_size), y + (bh - L.popup_value_size) / 2,
                                  L.popup_value_size, colors.text, value));
        }
        {  // the cursor: the game's brackets around the chosen bar and its name, as wide as the rows' cursor
            const float k = 4 + 2.0f + 2.0f * std::sin(time_ * 6.2831853f * 0.9f);
            const float top = bar_top(mix_bar_) + L.popup_cursor_top, bottom = bar_top(mix_bar_) + bh + L.popup_cursor_bottom;
            cursor(out, kRowX - k, top - k, kRowW + 2 * k, bottom - top + 2 * k);
        }
    }

    Action& close(Action& act, bool keep) {
        open_ = false, act.closed = true, act.keep = keep, act.sound = keep ? Sound::Decide : Sound::Cancel;
        if (!keep && look_ != before_) look_ = before_, act.changed = true;
        if (!keep) worn_ = open_worn_;
        left_look_ = look_, worn_name_ = worn() >= 0 ? outfits[size_t(worn())].name : std::string();
        return act;
    }
    void step(Action& act, int d) {
        const Slot s = area(row_);
        const auto& p = presets(s);
        int i = preset_index(look_, s);
        if (i < 0) i = 0;  // a custom colour: the next step goes from "Original"
        i = (i + d + int(p.size())) % int(p.size());
        if (i == 0) look_.clear(s);
        else look_.put(s, p[size_t(i)].rgb);
        act.changed = true, act.sound = Sound::Change;
    }
    // (Dec 13 2026) Reset: the colours Link had when the page opened
    void reset(Action& act) {
        if (look_ == before_) { act.sound = Sound::Blocked; return; }
        look_ = before_, worn_ = open_worn_, act.changed = true, act.sound = Sound::Change;
    }
    float width(const std::string& s, float size) const {
        if (measure) return measure(s, size);
        size_t n = 0;
        for (char c : s) n += (c & 0xC0) != 0x80;
        return float(n) * size * 0.45f;
    }
    // (Dec 5 2026) the prompts at the top right, as the game's menus show them: B Back, A and what it does
    const std::string& action_text() const {
        if (mixing_) return texts.ok;
        if (quitting_) return texts.select;
        if (row_ == kButtonsRow) return button_ == kResetButton ? texts.reset : texts.done;
        if (tab_ == kColorsTab) return texts.mix;
        if (menu_ >= 0) return texts.select;
        return row_ == new_row() ? texts.new_outfit : texts.select;
    }
    float a_prompt_x() const { return kWinX + kWinW - 26 - width(gsp::bold(action_text()), 20) - 32; }
    float b_prompt_x() const { return a_prompt_x() - 16 - width(gsp::bold(texts.back), 20) - 32; }
    // (Dec 9 2026, Custom Looks) no B / A prompts on the page: nothing to tap for Back (B closes)
    bool on_back(float, float) const { return false; }
    void prompts(std::vector<Command>& out, const std::string& what) const {
        prompt(out, b_prompt_x(), kPromptY, false, texts.back);
        prompt(out, a_prompt_x(), kPromptY, true, what);
    }
    void prompt(std::vector<Command>& out, float x, float y, bool a, const std::string& what) const {
        if (picture("nb:button")) {
            // (Dec 6 2026) the game's round button picture with its letter on top
            out.push_back(gsp::Page::box("nb:button", x, y, kButtonPic, kButtonPic));
            const std::string letter = a ? "A" : "B";
            out.push_back(gsp::Page::text(x + (kButtonPic - width(gsp::bold(letter), 18)) / 2, y + 4, 18, colors.button_letter, gsp::bold(letter)));
        } else {
            out.push_back(gsp::Page::text(x, y, 28, gsp::kWhite, a ? story_notebook::font::kGlyphA : story_notebook::font::kGlyphB));
        }
        out.push_back(gsp::Page::text(x + 32, y + 4, 20, colors.prompt, gsp::bold(what)));
    }
    // (Dec 9 2026) a text in the game's message font when `message` (a *-font of 1 in layout.json), else as it is
    static std::string face(const std::string& text, float message) {
        return message > 0.5f ? story_notebook::font::kMessage + text : text;
    }
    // (Dec 9 2026, Custom Looks) a bold text with its own border colour (RRGGBBAA; 0: the page's usual)
    static std::string edged(const std::string& text, uint32_t outline) {
        return outline ? story_notebook::font::outlined(text, outline >> 8) : text;
    }
    // the size a text is drawn at: `size`, smaller when it would be wider than `room`
    float fit(const std::string& text, float size, float room) const {
        const float w = width(text, size);
        return w > room && w > 0 ? std::max(8.0f, size * room / w) : size;
    }
    // the title, centred in the window
    void title(std::vector<Command>& out, const std::string& what) const {
        const Layout& L = layout();
        const std::string text = face(edged(gsp::bold(what), colors.title_outline), L.title_font);
        const float size = fit(text, L.title_size, L.window_w - 60);
        out.push_back(gsp::Page::text(L.window_x + (L.window_w - width(text, size)) / 2 + L.title_x, L.title_y, size, colors.title, text));
    }
    // L or R above a tab: the shoulder picture (R; mirrored for L) with its letter, centred at cx, its top at y
    void shoulder(std::vector<Command>& out, int t, float cx, float y) const {
        const Layout& L = layout();
        const std::string key = t == kColorsTab ? "L" : "R";
        const float sz = L.shoulder_letter_size;
        if (picture("nb:shoulder")) {
            out.push_back(gsp::Page::box(t == kColorsTab ? "nb:shoulder-left" : "nb:shoulder", cx - L.shoulder_w / 2, y, L.shoulder_w, L.shoulder_h));
            out.push_back(gsp::Page::text(cx - width(gsp::bold(key), sz) / 2, y + (L.shoulder_h - sz) / 2, sz, colors.button_letter, gsp::bold(key)));
        } else {
            out.push_back(gsp::Page::rect(cx - L.shoulder_w / 2, y, L.shoulder_w, L.shoulder_h, 0xE6E6E6FF));
            out.push_back(gsp::Page::text(cx - width(key, sz) / 2, y + (L.shoulder_h - sz) / 2, sz, colors.button_letter, key));
        }
    }
    // (Dec 20 2026) Save (b 1) or Reset (b 0) on his plates: plate, plate-on with the cursor on it, plate-disabled
    // (its word in button-off) when it has nothing to do, as with Hero's Clothes as the page opens (no
    // plate-disabled: plate tinted grey)
    void bottom_button(std::vector<Command>& out, int b, bool on, const std::string& label) const {
        const Layout& L = layout();
        const bool idle = b == kResetButton ? !can_reset() : !can_save();
        const char* pic = on ? "nb:plate-on" : "nb:plate";
        bool tint = false;
        if (idle && !on) {
            if (picture("nb:plate-disabled")) pic = "nb:plate-disabled";
            else tint = true;
        }
        Command c = gsp::Page::box(pic, button_x(b), button_y(b), kButtonW, kButtonH);
        if (tint) c.rgba = 0xB4B4B4FF;
        out.push_back(c);
        std::string text = face(L.button_text_bold > 0.5f ? edged(gsp::bold(label), colors.button_outline) : label, L.button_font);
        const float size = fit(text, L.button_text_size, kButtonW - 12);
        out.push_back(gsp::Page::text(button_x(b) + (kButtonW - width(text, size)) / 2 + L.button_text_x,
                                      button_y(b) + L.button_text_y + (L.button_text_size - size) / 2, size, idle ? colors.button_off : colors.button, text));
    }
    // (Dec 20 2026) the Now Editing banner: now-editing.png (else a plain green plate), "NOW EDITING", the name
    void editing_banner(std::vector<Command>& out) const {
        using P = gsp::Page;
        const Layout& L = layout();
        if (picture("nb:now-editing")) out.push_back(P::box("nb:now-editing", L.editing_x, L.editing_y, L.editing_w, L.editing_h));
        else out.push_back(P::rect(L.editing_x, L.editing_y, L.editing_w, L.editing_h, 0x8CC152FF));
        // (Dec 20 2026) "NOW WEARING" on the Outfits tab, "NOW EDITING" on the Colors tab
        const std::string head = face(edged(gsp::bold(tab_ == kOutfitsTab ? texts.now_wearing : texts.now_editing), colors.editing_label_outline),
                                      L.editing_label_font);
        const float hs = fit(head, L.editing_label_size, L.editing_w - L.editing_label_x - 8);
        out.push_back(P::text(L.editing_x + L.editing_label_x, L.editing_y + L.editing_label_y, hs, colors.editing_label, head));
        const std::string name = face(editing_name(), L.editing_name_font);
        const float ns = fit(name, L.editing_name_size, L.editing_name_w);
        out.push_back(P::text(L.editing_x + L.editing_name_x, L.editing_y + L.editing_name_y + (L.editing_name_size - ns) / 2, ns, colors.editing_name, name));
        // (Dec 20 2026) the changes not saved to the worn outfit, right-aligned in two lines ("|" breaks the line)
        const int n = unsaved();
        if (n > 0) {
            std::string t = n == 1 ? texts.unsaved_one : texts.unsaved;
            const size_t at = t.find("%d");
            if (at != std::string::npos) t.replace(at, 2, std::to_string(n));
            for (int line = 0; line < 2 && !t.empty(); line++) {
                const size_t bar = t.find('|');
                const std::string part = face(t.substr(0, bar), L.editing_name_font);
                t = bar == std::string::npos ? std::string() : t.substr(bar + 1);
                out.push_back(P::text(L.unsaved_right - width(part, L.unsaved_size), L.unsaved_y + L.unsaved_line * float(line),
                                      L.unsaved_size, colors.unsaved, part));
            }
        }
    }
    // (Dec 20 2026) the button hints at the bottom, as the game's: the R stick over "Rotate", B over "Exit", A over
    // "Pick", each word centred under its glyph and drawn over its bottom
    void button_hints(std::vector<Command>& out) const {
        using P = gsp::Page;
        const Layout& L = layout();
        auto word = [&](float cx, float cy, float dy, const std::string& what) {
            const std::string text = face(edged(gsp::bold(what), colors.hint_outline), L.hint_font);
            out.push_back(P::text(cx + L.hint_text_x - width(text, L.hint_size) / 2, cy + dy, L.hint_size, colors.hint, text));
        };
        // the R stick: stick.png at its own size when there is one
        {
            const float cx = L.hint_r_x, cy = L.hint_r_y;
            PictureShape sh;
            if (picture("nb:stick")) {
                float w = L.stick_w, h = L.stick_h;
                if (picture_shape && picture_shape("nb:stick", sh) && sh.w > 0 && sh.h > 0) w = sh.w, h = sh.h;
                out.push_back(P::box("nb:stick", cx - w / 2, cy - h / 2, w, h));
            } else {
                const float r = std::min(L.stick_w, L.stick_h) / 2;
                out.push_back(P::circle(cx, cy, r, 0x3C3C3CFF, true));
                out.push_back(P::circle(cx, cy, r - 2, colors.stick, true));
                const float sz = r * 1.1f;
                out.push_back(P::text(cx - width(gsp::bold("R"), sz) / 2, cy - sz / 2, sz, colors.stick_letter, gsp::bold("R")));
            }
            word(cx + L.hint_r_text_x, cy, L.hint_r_text_y, texts.turn);
        }
        // B, then A (A is drawn last: its word over B's glyph where they meet)
        for (int a = 0; a < 2; a++) {
            const float cx = a ? L.hint_a_x : L.hint_b_x, cy = a ? L.hint_a_y : L.hint_b_y;
            const std::string letter = a ? "A" : "B";
            if (picture("nb:button")) {
                float w = L.hint_button_size, h = L.hint_button_size;
                PictureShape sh;
                if (picture_shape && picture_shape("nb:button", sh) && sh.w > 0 && sh.h > 0) w = sh.w, h = sh.h;
                out.push_back(P::box("nb:button", cx - w / 2, cy - h / 2, w, h));
                const float ls = L.hint_letter_size;
                out.push_back(P::text(cx - width(gsp::bold(letter), ls) / 2, cy - ls / 2 + L.hint_letter_y, ls, colors.button_letter, gsp::bold(letter)));
            } else {
                const float g = L.hint_button_size;
                out.push_back(P::text(cx - g / 2, cy - g / 2, g, gsp::kWhite, a ? story_notebook::font::kGlyphA : story_notebook::font::kGlyphB));
            }
            word(cx, cy, a ? L.hint_a_text_y : L.hint_b_text_y, a ? a_word() : b_word());
        }
    }
    // (Dec 6 2026) the arrows: the player's arrow picture (it points right; the left one is it mirrored), else lines
    void chevron(std::vector<Command>& out, float cx, float cy, float s, bool right, uint32_t ink = 0) const {
        if (picture("nb:arrow")) {
            out.push_back(gsp::Page::box(right ? "nb:arrow" : "nb:arrow-left", cx - s, cy - s, 2 * s, 2 * s));
            return;
        }
        if (!ink) ink = colors.arrows;
        const float d = right ? 1.0f : -1.0f;
        out.push_back(gsp::Page::line(cx - d * s * 0.5f, cy - s, cx + d * s * 0.5f, cy, ink, 3.5f));
        out.push_back(gsp::Page::line(cx + d * s * 0.5f, cy, cx - d * s * 0.5f, cy + s, ink, 3.5f));
    }
    // the list's scroll arrows: the player's scroll-arrow picture (it points down; the top one is it flipped)
    void chevron_up(std::vector<Command>& out, float cx, float cy, bool down) const {
        const float d = down ? 1.0f : -1.0f, s = 7;
        if (picture("nb:scroll-arrow")) {
            out.push_back(gsp::Page::box(down ? "nb:scroll-arrow" : "nb:scroll-arrow-up", cx - s, cy - s, 2 * s, 2 * s));
            return;
        }
        out.push_back(gsp::Page::line(cx - s, cy - d * s * 0.5f, cx, cy + d * s * 0.5f, colors.arrows, 3.5f));
        out.push_back(gsp::Page::line(cx, cy + d * s * 0.5f, cx + s, cy - d * s * 0.5f, colors.arrows, 3.5f));
    }
    // (Dec 6 2026) a colour circle (the areas', an outfit's, the mixer header's), radius r, in `rgb` (kUnknown: the
    // area's own colour in the game): the player's chip picture tinted with the colour (white where the colour goes),
    // else a filled circle. Only while the game's colour isn't known yet (the masks still being made): an empty ring
    void chip(std::vector<Command>& out, float cx, float cy, float r, Slot s, uint32_t rgb) const {
        if (rgb == kUnknown) rgb = originals[size_t(s)];
        const bool set = rgb != kUnknown;
        const float b = 2 * (r + 2);
        if (set && picture("nb:chip")) {
            Command c = gsp::Page::box("nb:chip", cx - b / 2, cy - b / 2, b, b);
            c.rgba = (rgb << 8) | 0xFF;
            out.push_back(c);
        } else if (set) {
            out.push_back(gsp::Page::circle(cx, cy, r + 2, 0x00000060, true));
            out.push_back(gsp::Page::circle(cx, cy, r, (rgb << 8) | 0xFF, true));
        } else {
            out.push_back(gsp::Page::circle(cx, cy, r, colors.text_soft, false, r >= 10 ? 2.5f : 2.0f));
        }
    }
    // (Dec 6 2026) the line between rows: the player's row-line picture, else a line in colors.line
    void rule(std::vector<Command>& out, float y) const {
        if (picture("nb:row-line")) out.push_back(gsp::Page::box("nb:row-line", kRowX + 8, y - kLineH / 2, kRowW - 16, kLineH));
        else out.push_back(gsp::Page::line(kRowX + 8, y, kRowX + kRowW - 8, y, colors.line, 2));
    }
    // (Dec 6 2026) the cursor: the player's cursor picture, the game's brackets, or the brackets in colors.json's
    // colours (the same shapes as story_notebook_style.h draws, so the notebook's cursor is left alone)
    void cursor(std::vector<Command>& out, float x, float y, float w, float h) const {
        // (Dec 9 2026) the player's cursor.png: its four brackets as four pictures at their own size (cursor-tl, -tr,
        // -bl, -br: cut from it by the driver, cursor_corner), each kept as far from its corner as in the picture and
        // moving with the pulse, never stretched (the whole picture stretched to each pulsing size bent the brackets)
        if (picture("nb:cursor") && cursor_corner) {
            static const char* kNames[4] = {"nb:cursor-tl", "nb:cursor-tr", "nb:cursor-bl", "nb:cursor-br"};
            float cw[4], ch[4], dx[4], dy[4];
            bool ok = true;
            for (int q = 0; q < 4 && ok; q++) ok = cursor_corner(q, cw[q], ch[q], dx[q], dy[q]);
            if (ok) {
                for (int q = 0; q < 4; q++) {
                    const bool right = q & 1, bottom = q & 2;
                    const float px = right ? x + w - dx[q] - cw[q] : x + dx[q], py = bottom ? y + h - dy[q] - ch[q] : y + dy[q];
                    out.push_back(gsp::Page::box(kNames[q], px, py, cw[q], ch[q]));
                }
                return;
            }
        }
        if ((!colors.cursor && !colors.cursor_outline) || picture("nb:cursor")) {
            out.push_back(gsp::Page::box("nb:cursor", x, y, w, h));
            return;
        }
        const uint32_t ink = colors.cursor_outline ? colors.cursor_outline : 0x5A3A1CFF, fill = colors.cursor ? colors.cursor : 0xFFFFFFFF;
        const float len = std::min({22.0f, w / 3, h / 3}), t = 7;
        const float xs[2] = {x, x + w}, ys[2] = {y, y + h};
        for (int cx = 0; cx < 2; cx++)
            for (int cy = 0; cy < 2; cy++) {
                const float px = xs[cx], py = ys[cy], dx = cx ? -1.0f : 1.0f, dy = cy ? -1.0f : 1.0f;
                auto bracket = [&](float bx, float by, float l, float th, uint32_t col) {
                    out.push_back(gsp::Page::rect(std::min(bx, bx + dx * l), std::min(by, by + dy * th), l, th, col));
                    out.push_back(gsp::Page::rect(std::min(bx, bx + dx * th), std::min(by, by + dy * l), th, l, col));
                };
                bracket(px, py, len, t, ink);
                bracket(px + dx * 2, py + dy * 2, len - 4, t - 4, fill);
            }
    }
};

}  // namespace link_appearance::page
