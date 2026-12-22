# Handoff: SwitchWakerHD, Link's look colour page ("Custom Looks"), Dec 20 2026 (build 47: the menu overhaul)

Repo: redlambert/SwitchWakerHD (public; read it from GitHub, no need to ask for a zip). State: main at 5094a7b
(Dec 9 21:48) holds everything up to build 39d; builds 40 to 41 are on main (23dca76, Dec 10); build 42 (Dec 12) is in this zip, to upload. Full history of every build: docs/link-look-build35-handoff.md.

## How Alec works (read before replying)
- He uploads changed files on GitHub's upload page (https://github.com/redlambert/SwitchWakerHD/upload/main) and builds
  on his PC: `py D:\SwitchWaking\SwitchWakerHD\tools\pc\build.py --card E:`. The full game build is 10-15 min; build.py
  skips it when nothing that goes into wwhd.nro changed (pictures, colors.json, layout.json are copied only)
- Always say before the steps whether a build needs the full game build or not
- One zip per build: every changed file at its repo path plus this handoff doc updated; steps as one short numbered
  list, every command in full, no manual file moving (a command must put files in place)
- No em dashes, no periods at the ends of bullet points, his words for things
- Never set expectations about what a build will do; say what changed and the goals. Call something working only
  after he has seen it or a log shows it. Say clearly when something is a guess
- He makes all art himself (PNGs). Never generate pictures without asking several times
- Every build a real attempt at his goal; batch as much as possible per build; fixes that add stutter are not fixes
- Log lines saying skipped / not written / didn't match are leads: explain them before the next build

## Custom Link models (Dec 21 2026, sent, not confirmed in game)
A model mod (content package `tp-link`, `young-link`) can carry `content/Common/Pack/link-masks/`: `parts.json` and the
author's mask PNGs (made by `tools/pc/link_model_masks.py <mod folder> <id> <name> <out folder>`). With one on:
- Colors tab: the model's own parts for the clothes worn (Link + 0x3BC bit 0x8 = casual), read when the page opens. Parts
  named like one of the 8 areas come first and take its slot (stay linked in every outfit); the rest take slots 8 to 31
- `link_model.h/.cpp` (pure: parts.json, names, labels, outfit and look files), `link_model_port.cpp` (files, worker, cache in
  `link_masks/*-parts.bin`). `link_masks`: `raw_texture`, `label_by_place` (mips by place, not color: parts share colors),
  `tint_labels` (all parts in one pass, `exchange_painted` keeps dark shading and black pupils, `Mixed` blocks texel by texel)
- `my-outfits.json`: `colours` as before, plus `models: {"tp-link": {"gloves": "RRGGBB"}}`. Default Link never drops them
- Looks per save file: `switch/wwhd/mods/link-appearance/looks/<model>-file<N>.json`, written at once; cleared when a new game is
  SAVED over the file. Default Link's look stays in cking.sav, untouched. build.py backs up both (`card-link-looks`)
- Scrolling: `list-fade`, `list-fade-top`, `list-scroll` in layout.json. `popup-flip-row` is gone: the popup's side follows the
  row's place among the rows shown
- Alec's decisions: no Young Link color presets as outfits; eyebrows not dyed (on any Link); quick Left / Right colors stay off
- Default Link checked identical to before (random play on the page, all 14 textures). His dyer still recolors one part after
  another, so an edge block holding two recolored parts can come out wrong (fixed for models only; offered, not asked for)

### TP Link's black pieces (Dec 21 2026, 23:40, sent, not confirmed in game)
His capture (21:48): Ordon-only pieces solid black on the tunic, and the tunic's buckles, second strap, collar and sleeves missing
- The see-through trick of the GameCube mods can't work in HD: the pixel shaders of Link's clothes (cl.sharcfb, decompiled) export
  alpha 1 and read only the texture's rgb, so a material's alpha test does nothing. TP Link 004 / 005 relied on it
- Now: `parts.json` "casual_only" lists those triangles (last in each shape's list); `link_model::clothes` (each logic frame) blanks
  them in the hero's clothes and restores them in the casual ones (Link + 0x3BC bit 0x8). Every pass, shadows too. Log line:
  `[appearance] TP Link: hero's clothes, 374 casual-only triangles hidden`
- The buckle set (`ear_8_`): each material has its own program with a fixed vtx_skin_count; `ear_8_`'s is 0 (Shp / cShpMtx), so
  the bending geometry was placed by cl_back's matrix. Now its material uses `ear_4_`'s program (3 bones, MdlMtx), and the
  program named `ear_8_` in cl.sharcfb is a copy of it. Its culling box covers the whole body
- Model builder: `tools/pc/link_model_build.py` and `sharc.py` (no game data in them). They run in /home/claude/s beside the other
  scripts of Handoff_LinkModels_Dyer_dec21.zip (build_tp.py there is the old one). Use them for Malon and the other TP Link
- Crash while loading (23:49 and 23:50, both logs): data abort at guest 2B176000 in `link_model::clothes`'s search thread. On the
  Switch the kernel takes a read's destination pages away until the read is done, and the search looked at a file being read.
  Fixed (sent, not confirmed): `runtime/src/guest_reads.h`. Every host read into guest memory is inside `guest_reads::Reading`
  (FSReadFile, the mods' file and asset reads) and whole-memory searches use `guest_reads::find` / `same`, also the older one in
  link_appearance_port.cpp. NEVER loop over MEM2 from another thread without it. Test: `runtime/tools/guest_reads_test.cpp`
  (`plain` shows the crash). The model is also not written to before Link is in the game (it may still be being unpacked)
- Package 006 needs this nro; an older nro shows the black pieces as before. The pack is a game file: SD zip only, never here

### TP Link's shadow hair (Dec 22 2026, sent, not confirmed in game)
The hair under his bangs was near black on the tunic (the mod's own texture has 392908 there, 6B5231 on Ordon Link)
- Alec's pick: 6B5231 in both outfits. With Hair recolored: the chosen color at 62% (6B against AD), no row of its own
- `parts.json` "shades": part, texture, its own color, and the spot (size, area; whole 4x4 blocks). `link_model.h` Shade /
  LabelShade: an extra label code after the slots, `shade_of` darkens, labels cache version 2
- `tools/pc/link_model_build.py <Link.arc> <out> <parts.json>` paints the spot. Package 007 (1.3.0); only that spot differs from 006
- An older nro ignores "shades" (the spot then follows Hair a little warmer)

## The exit popup (Dec 21 2026, sent, not confirmed in game)
His mockup Links_Look_UI_EXIT.png (1920 x 1080): replaces the three-answer exit question of build 43
- The page stays drawn with its cursor, darkness-overlay over it, the button hints over the darkness, options-panel.png at
  1281,126, exit-plate.png / exit-plate-on.png (244 x 58, the chosen one -on) at 1315,236 and 1583,236. "You have unsaved
  changes!", "Save & Exit", "Stay"
- B asks only when a color changed this visit and Save would keep it (Page::asks_on_exit); else B closes, the look kept
- Save & Exit: what Save does (over the worn outfit; with Hero's Clothes or none worn the keyboard asks a name, cancel goes
  back to the popup), then closes. Stay is chosen first; B is Stay. Left / Right choose. + is unchanged (closes, keeps)
- "Don't save" is gone from the popup (his mockup has two buttons): Reset, then B
- stick.png is bigger (78 x 74; the mockup has a 76 x 71 one, the knob kept in its place): hint-r-x 1052.67, hint-r-y
  666.33, hint-r-text-x -1.67 (new), hint-r-text-y 11.47
- His rule (18:56): the words under A and B always say what they do right now (Page::a_word / b_word): lists Pick / Exit, the
  exit popup Pick / Stay, an outfit's options and Delete's question Pick / Back, the color popup OK / Back. Any new popup needs its own
- layout.json: exit-* and text-unsaved-ask / text-save-and-exit / text-stay, added to his file once by build.py (the file
  before: layout-before-exit.json); text-exit-ask / -save / -no-save / -stay are no longer read. exit-cursor 1 draws brackets
  round the chosen button. build.py warns when one of the three pictures is missing
- His rule (19:01): panel.png's top 128 pixels are shaded because they sit under the Now Editing / Now Wearing strip; every
  listed item starts BELOW the shaded part (his Links_Look_UI_panel_no_nowwearstrip.png shows the page without the strip)
- The Colors list moved down to his place: list-y 195.24 -> 219.9; Save / Reset too: button2 1153.33,110.67, button
  1153.33,150.67. list-fade-top 34 -> 18: a row scrolling up is gone before the shade. list-fade 68 -> 34, so a custom model's scrolling list fades out before the paper ends: the next row no longer peeks at the
  bottom, the scroll arrow shows there is more. The color popup opens above from Tunic on (was Undershirt), so it stays clear of A / B
- The button hints are drawn over the darkness and on top of the color popup and the outfit options too

## Confirmed working (by Alec)
- Build 37: Link no longer looks at the dyer from the moment her dialogue closes until the colour page closes
  (hook on daPy_lk_c::setNeckAngle 02400C4C in climb.cpp, link_appearance::neck_before / neck_after)
- Daytime shadow transition on the page (Dec 8): "looks excellent"

## Built, NOT yet tested in game
- Build 38: the night light measured from the lamps that light Link at the dyer's talk's end (the first night light
  was "comically too bright"). His goal at night: intensity and coverage like Link lit by the lamps while talking to
  the dyer at night, with the same slow elegant fade in. WWHD_APPEARANCE_NIGHT_LEVEL in settings.ini [dev] scales it.
  The falloff formula (colour x (1 - distance / power)) is a guess for HD
- Builds 39 to 39d: the Custom Looks redesign (below)
- Build 40: the mixer's bars are Hue (0..359, wraps), Saturation and Brightness (0..100) instead of red, green and
  blue (below)

## Custom Looks redesign (his mockups: New_UI_sidebyside.png and outfits_mockup.png; ask him for them if needed)
Goal: the colour page looks much more like the game's other menus, every place, size, text size and word editable
from the SD card, art as his own PNGs.

His decisions:
- Title "Custom Looks" centred; tabs as banners with L / R above them: the shown tab has its own picture
  (tab-colors-on blue, tab-outfits-on teal), the other tab is its text only; R switches which banner shows
- Colors rows: colour circle, name, a box in the area's colour with its hex code, for every row. Left / Right do
  nothing on rows; A (or a tap on the box) opens the mixer
- Outfits rows: name, then the outfit's 8 colours as circles on a dark plate; "+ Add new outfit" in grey with the "+"
  as a text character in the same font (never the plus picture)
- Buttons Reset and Save; "< (R stick) > Rotate" at the bottom; no B / A prompts at the top
- The game's message font (CKingMsg, the NPC text / button font, RocknRoll in HD) for everything except the two tab
  headers (COLORS, OUTFITS)
- Tab text colours do not change between shown and not shown

Code (all in runtime/src/mods unless noted):
- link_appearance_page.h: `Layout` (every number, defaults measured from the mockup), `layout_keys()` (its names in
  layout.json), the draw (title, tabs, value_box, outfit_row, rotate_hint, bottom_button, cursor), *-font switches
- link_appearance_port.cpp: `read_layout` (assets/ui/layout.json each time the page opens; numbers, "text-*" words,
  "area-<id>" names; unknown keys logged), `write_layout_defaults` (ui-export/link-appearance/layout-defaults.json),
  colors.json names, `cursor_corner` / `cursor_piece` (39d), the words (tr)
- story_notebook_font.h: a bold line's own outline colour (`outlined()`, U+E0F3 + six U+E0E0-E0EF digits)
- ui_skin.h: new picture names tab-colors-on, tab-outfits-on, tab-colors, tab-outfits, hex-box (tinted with the
  colour), hex-frame, stick, cursor-tl / -tr / -bl / -br (cut from cursor.png)
- tools/pc/build.py: makes his `wwhd-mods\link-appearance-edit\assets\ui\layout.json` from the game's
  layout-defaults.json when he has none (once it exists, later default changes no longer reach the keys it holds)
- runtime/tools/link_appearance_test.cpp: 1100 checks pass (not run by the Switch build)

His colors.json (sent Dec 9 21:23, made from the mockups' pixels; lives in his edit folder, not the repo):
title C5CDCC / title-outline 283C3A, text 030303, text-soft 7C7B7B, tab-colors and -off 00117C, tab-outfits and -off
094656, all four tab outlines F6F3E1, color-label FFFFFF / color-label-outline 000000, button 1E2806, hint and
arrows BABCB9 / hint-outline 101C0A (a guess), hex 030303, button-letter 5C5D5C, stick D0D4CE, stick-letter 5C5D5C,
outfit-plate 030303, outline-light-text 0C0C0C, outline-dark-text FFFFFF

Picture sizes at 1.5 pixels a page unit (blank templates sent as custom-looks-blank-pngs.zip): window 707x1031,
panel 620x615, tab banners 293x129, hex-box / hex-frame 248x53, buttons (plate, plate-on) 291x68, shoulder 65x35,
stick 48x41, outfit-colors / -on 300x45. cursor.png: any size; its four brackets are cut out and drawn unstretched
(his is 603x84 with 34x34 brackets; the old stretching bent them: likely the "bit bugged" cursor, unconfirmed)

## The colour mixer (build 40, his decisions Dec 10)
- Bars: Hue, Saturation, Brightness. Same controls as before (Up / Down a bar, Left / Right by 1 and faster held,
  L / R by 10, tap to set)
- His pictures in wwhd-mods\link-appearance-edit\assets\ui: bar-hue.png and bar-brightness.png (static, drawn as
  they are), bar-saturation.png (white where the colour goes: tinted live with the colour being mixed), bar-knob.png
  (optional; else the black and white knob). Sizes at 1.5: bars 324 x 42, knob 18 x 54. Each drawn whole, scaled
  to its place. The value runs between each bar picture's first and last non-transparent column
- His old bar-red / -green / -blue and bar-track* pictures are no longer used
- Without his bar pictures: drawn gradients in their place

## Export script v43 (Dec 10)
- Diamond Steppe's waterfall and stream (sea room 36, SC_Water_HS_v... materials), shrunk into the dyer scene by him
  to see how other running water works, go in their own group steppe_water drawn with sea room 36, found by
  material (KIT_BY_MATERIAL) rather than name. No collision. In Blender their textures are mostly see-through
  streaks (Txa_test_nagare_j cut away, faint white spray); how they look in the game hasn't been seen yet
- Smoke for his "brewing pot" idea (apothecary vibe): the warp pot's smoke (0x8161/0x8162), Fire Mountain's
  (MINIKAZANSMOKE00) and the steam vents' are scene-specific effects, absent at Windfall; the always-loaded death
  cloud and bomb smoke are one-time bursts (he rejected looping them). Rooms 20 and 36 animate only water. Offered
  next: the lava bubbles game object in the pot (not built, he hasn't chosen)

## Build 41 (Dec 10 evening): a mod may have 16 models
- Build 40b's export (v43) wrote 9 models (steppe_water the 9th); the port refused the whole manifest ("World
  manifest link-appearance: models must be a list of up to 8", game log 20:35): the dyer and every prop gone
- story_world_manifest.h parse_models: up to 16 models (mod_actor.cpp already takes a model index up to 16 and piece
  sets of up to 16 models); the editor's water check says 16 too; docs mod-editor.md and world-objects.md updated
- export_dyer_props.py v44: MAX_MODELS = 16; over it the script writes no manifest.json (report says STOPPED), so
  the mod is never refused for this again
- Not checked: whether anything else in the port assumes 8 (the parse check was the only 8 found)
- He asked whether the steppe water could use Outset's water instead (one model fewer): Outset's water materials in
  his scene are SC_01_mizu, _v (swirl test_mizu_uzu_c) and _v_x (foam Txa_umi_kiwa_01), pond water; no falling
  stream texture among them. Kept as its own model

## Build 42 (Dec 12): ignore_doors for the windfall group
- Confirmed by him in game (Dec 12): build 41 works (props and dyer back, 9 of 16 models); Diamond Steppe's stream
  and waterfall "look great"
- He replaced parts of the Outset bath prefab with copies of Windfall's archway and wall pieces (the windfall group
  grew from 38 to 49 pieces). The game then left the whole windfall group out: "placement rejected
  link-appearance:dyer-shop-windfall (a door of the island (the model rises 239 units above its floor within 300 of
  it ...))", door TGDR:KNOB00D:7 (game logs 15:36 and 16:05). The door space (story_world_placement.cpp
  building_extent: Keep::Door 250 + 50 clearance, 50 to 450 above the door's floor) is a circle that walls don't
  stop: his pieces sunk into the wall beside the doorway were inside it. He made the closest piece smaller (the
  model went 294 to 275 triangles); still refused at 239. He promised nothing comes near the doorway itself
- The port: `"ignore_doors": true` on a static world object leaves the room's doors (conflict kind "door") out of
  placement, logged once per door as "[world_collision] <mod>:<id> ignore_doors: placed beside door ..."
  (story_world_manifest.h, mod_actor.cpp world_object_query; docs world-objects.md). Door start points (PLYR,
  "start point") still count
- export_dyer_props.py v45: the windfall group gets ignore_doors (IGNORE_DOORS); when the door Empties
  (KNOB00D 007FF0FF.001, KNOB00D 002FF0FF.004) are in the scene, its pieces near them are reported "allowed"
- His Blender scene lacks those door Empties (every report: "not in the scene, not checked"). sea_room11_col is back
  in his scene since Dec 12, so the wall checks run again
- Leads not yet looked into: "[runtime error] Guest mod build tools are unavailable; run setup again" once per kit
  model at start-up (every model still loads from its cache); the first colour page frame takes 133 to 141 ms
  (composing about 101 ms), then 32 to 51 ms frames: stutter he'd count as a bug

## Liquid textures export (Dec 12 evening, no game build)
- He confirmed build 42 works (the windfall group placed; dialogue edited by him in the manifest: JSON commas fixed)
- He asked for every water, lava, poison / swamp / bog texture in the game. tools/story_mods/export_liquids.py
  walks every archive under content/ (rooms, stages, objects, pack members), sorts materials by words in their own
  and their textures' names (water: mizu, umi, nagare, taki, sibuki, kiwa, awa ...; lava: yogan, magma; poison:
  doku, numa, doro, hedoro ...; "moving": no such word but the file's texture SRT animation moves it) and saves each
  distinct texture once as a full-size PNG in ui-export\liquids\<kind>\, with index.csv (kind, file, size,
  animated, materials, archives) and problems.txt. Tests: test_export_liquids.py (names, saving, walking; synthetic).
  Not yet run on his game files
- Dec 13: he wants the game's exact water blue for a water-themed Custom Looks window. He says the water textures
  are only the white swirl accents, so the export now also writes materials.csv: each sorted material's shader
  parameters (mat_color0, amb_color0, konst0 ...) with a hex code for each colour. Whether the blue is there or in
  the stage's lighting is unchecked
- Dec 13: window-x 780, window-y 0, window-w 500, window-h 720 in his layout.json, so the window reaches the top,
  right and bottom edges; his window.png is to be 500 x 720 (an exact size is drawn without nine-piece stretching)

## Build 43 (Dec 13): the exit question
- He asked for a yes/no box when B is pressed on the Colors / Outfits list, since B closed the page and put back the
  opening look without saving. B there now asks "Exit the custom looks menu?" with "Yes, save colors" (closes,
  keeps), "Yes, don't save colors" (closes, puts back) and "No, keep customizing" (the cursor starts on it; B in
  the question chooses it). Drawn in the list's place like the outfit delete question (plates, the game's brackets).
  + still closes and keeps; B in the mixer and in an outfit's options is unchanged. Text keys in layout.json:
  text-exit-ask, text-exit-save, text-exit-no-save, text-exit-stay (link_appearance_page.h, link_appearance_port.cpp;
  link_appearance_test: 1161 checks). The host test build needs game_look.cpp linked too (CMake has it elsewhere)

## Build 44 (Dec 13): Hero's Clothes, Reset reverts
- His idea: drop the "reset to the game's colours" use of Reset and add a permanent "Hero's Clothes" outfit. Reset
  now puts back the colours Link had when the page opened (refused when nothing changed). Hero's Clothes is
  Outfit::fixed (an empty look: the game's own colours, shown as the usual plate of colour dots): the driver puts
  it first each time the page opens and save_outfits leaves it out of my-outfits.json; A wears it at once (no
  options: never saved over, renamed or deleted); it doesn't count toward the 16. layout.json text-heros-clothes.
  He'll make a "special outfit" picture later; no new pictures for now (link_appearance_test: 1174 checks)

## Build 45 (Dec 13): his final Custom Looks mockup measured (UI_Mockup_FINAL.png)
- Pictures are drawn at kSkinScale 1.5 picture pixels per page unit (the export's <name>_<w>x<h>.png sizes):
  a box W x H wants a W*1.5 x H*1.5 picture to be drawn as-is (else nine pieces). (I wrongly told him 500 x 720 for
  the window first; corrected)
- From the mockup: window 760,0 520x720 (its white wave reaches x 760) -> window.png 780x1080; panel 828,166
  406x391 -> panel.png 609x587; tabs at 813 / 1060, y 94 (size unchanged, 293x129 pictures); list-x 845, list-y
  179, row-h 46, value-x 205; buttons 828 / 1048, y 591, 190x40 -> plate.png 285x60, button-text-y 10,
  button-text-bold 1 (white text, navy outline); title-x 7; the new hint-x 12 (Rotate and the mixer's hint, from
  the window's centre, like title-x). Colours sampled: title / Rotate BABBC5 on 070C29; buttons FFFFFF on 040013;
  COLORS 60004F on F6F3E1; OUTFITS (not shown) 25485E on A9ACAB; the water is the game's #0F1A4F
- Not in the mockup yet: the Outfits view, the mixer, the shown Outfits tab and the not-shown Colors tab's colours

## Export v46 (Dec 13): lava in the pot
- He placed a big pot in the dyer scene for a "brewing" effect. The lava bubbles I'd recommended (Dec 10) don't fit:
  volcanic.recipe.json says they rise 13 to 27 m round their spot, at one size. Instead: Dragon Roost Cavern's lava
  material E3mYOGAN_v (texture mag_edge), which its rooms animate (materials.csv: M_NewD2 rooms 2, 7, 8, 10 to 13,
  15). KIT_BY_MATERIAL "E3mYOGAN_v" -> group lava, kit room M_NewD2 11, like steppe_water. Measured every lava
  spot in those rooms (he sent the .szs files): none under 7 m; the smallest are M_NewD2 room 11's oval pool
  (10 x 7 m) and room 12's (10.6 x 7.4 m). He got the room 11 pool as its own GLB to scale into the pot's mouth. Like steppe_water and windfall it has no collision
  mesh of its own, so its faces are solid stone (a lid on the pot). Untested: kit models from a dungeon stage

## Export v47 (Dec 13): the pot's own group
- His pot (pot_body, pot_lid, pot_lid2; materials lambert5_v, huta) is the Ltubw object. As pieces in no group
  they went to outset (Polygon0.003, the body's old name, is even in outset's "names"), and the cache build
  stopped: "material huta ... is not a material of the kit room (sea room 44)". GROUPS "pot": prefix pot, archive
  Ltubw, background like beso. 11 of 16 models with it
- v48: his pieces kept their export names (the objects sit deep in the import's hierarchy), so pot also takes
  the names Polygon0.003, Ituhu, moefuta, and Polygon0.003 left outset's names

## Build 46 (Dec 14): the colour popup
- His design (mockups After_HEX_overlay_normal.png, After_HEX_overlay_above.png, Before_HEX_overlay.png; the item
  menu's spoils / bait / delivery bag popups are the inspiration): A on a Colors row no longer replaces the page with
  the mixer. The page stays drawn, darkness-overlay.png goes over the window, and the popup opens on the row
- His pictures (assets/ui, drawn at their own size, 1.5 picture pixels a page unit): darkness-overlay (780x1080, at
  window-x / -y), hex-panel-popup (611x455, rows Hair to Tunic + Cap: pill on top, panel below), hex-panel-above-popup
  (611x455, Undershirt to Belt Buckle: panel above, pill at the bottom), hex-box-popup (261x72, tinted with the colour),
  hex-frame-popup (261x72, over it). The rows' hex-box / hex-frame are now 215x59: drawn at their own size, centred
  where value-x / -y / -w / -h put the box
- The pill and panel are found from the panel picture itself (port: picture_shape; rows of drawn pixels, the narrow
  stem splits them, the pill is the smaller band; logged once as "hex-panel-popup (611x455): pill x ... panel y ...").
  The pill is centred on the row; the row's colour circle and name drawn on it at their row places; the badge's right
  edge on the pill's right edge; the hex code where the row's own hex code is
- Bars on the panel at his mockups' places (labels above the bars, numbers at the right, centred on the bar); his
  two mockups put the bars 54 px below the panel top (below) and 46 px (above), so two keys. "Color Hue" replaces
  "Hue". The chosen bar's name is not bold (his mockups). Cursor as wide as the rows' cursor
- Controls: B, A and + close the popup keeping the colour (his decision); Up / Down wrap round the three bars; no Put
  back / OK buttons, no swatch, no "Left/Right: change" hint, title stays Custom Looks. Touch: a tap on a bar sets
  it, a tap off the popup closes it (keeping). Reset still puts back the opening look
- layout.json keys (page units, defaults measured with list-x 845): popup-x 9.67, popup-y 0, popup-flip-row 4,
  popup-hex-x 2, popup-hex-y -1.33, popup-hex-text-x / -y 0, popup-hex-text-size 0 (= value-text-size), popup-bars-y
  36, popup-above-bars-y 30.67, popup-bar-step 64.33, popup-bar-x 13.33, popup-bar-w 300, popup-bar-h 30,
  popup-label-x 14.67, popup-label-y -21.5, popup-label-size 16, popup-value-right 354.67, popup-value-size 21,
  popup-cursor-top -22, popup-cursor-bottom 18. The old mix-swatch-* / mix-track-* keys are still read, unused
- link_appearance_test: 1236 checks. Not yet seen in game

## Build 47 (Dec 20 2026): the menu overhaul (his mockup Links_Look_UI.png, updated at 15:40)
- His pictures (assets/ui, at 1.5 picture pixels a page unit): window 811x1080, panel 597x769, now-editing 517x143,
  tab-colors-on / tab-outfits-on 369x190, plate / plate-on / plate-disabled 152x56, button 61x62, darkness-overlay
  811x1080 (drawn at window-x / -y at its own size: no code change). Everything else
  unchanged. Found in the mockup by matching each picture's pixels (exact for panel, banner, window, plates): window
  1109,0; panel 1276,132; now-editing 1258,141; shown tab 1229,-34; the other tab 88% at 1588,-37; Save's plate
  1747,156; Reset's plate-disabled 1745,210; B 1775,955; A 1822,913
- His decisions: the COLORS tab is now CURRENT; no "Custom Looks" title, no L / R; both tab banners drawn, the shown
  one full size in front and lower, the other 88% behind and higher; R / L makes them trade places (the left tab
  keeps its left edge, the right one its right edge). Outfits tab rows unchanged: his Outfits mockup is coming
- Now Editing banner: "NOW EDITING" (tab font, white, outline 468E3A) and the name (message font, 4B612B): the outfit
  the look is (Hero's Clothes for the game's own colours), else "New Outfit": any change makes it a new outfit until
  it is saved (his choice). The mockup's 16 W's are the width the name fits in (editing-name-w 290; longer: smaller)
- Save and Reset beside the banner, Save above. Save no longer closes the page: it keeps the look as a new outfit
  (the keyboard asks the name), the page staying where it is (Page::save_look, save_ask_). Reset puts back the
  opening colours. Disabled (plate-disabled, word in button-off 676B63) when there is nothing to do: his rule (15:56)
  "Disabled is for things like Hero's Clothes, where at the get go neither should be enabled". Save: can_save() (the
  look is no outfit yet, room for one, not the game's own); Reset: can_reset(). Cursor: Up from Hair is Reset, then
  Save; Down from the last row is Save; Left / Right do nothing on them. B (exit question) and + still close
- Button hints at the bottom like the game's: R stick over "Rotate", B over "Exit", A over "Pick" (words in DEDEE2
  outlined 1F378C; letters 0C0E16). stick.png and button.png drawn at their own size, centred on hint-*-x / -y
- layout.json: layout-version 2. A layout.json without it (all of his before) is not used by the game (logged once)
  and build.py keeps it as layout-before-overhaul.json, then makes a new one from the new layout-defaults.json once
  the game has written it (after the page's first opening). New keys: tab2-right, tab-off-y, tab-off-scale,
  editing-*, cursor-inset-y, hint-r / -b / -a -x / -y / -text-y, hint-text-x, hint-button-size, hint-letter-size,
  hint-letter-y, button2-y, button-text-x; text-now-editing, text-new-look, text-pick, text-exit. Gone: title-*,
  shoulder-*, tab2-x, hint-x / -y, stick-y, hint-arrow / -gap / -text-gap, title-font
- colors.json: build.py sets the mockup's colours in his file once (colors-version 2; the file before kept as
  colors-before-overhaul.json): tab-colors(-off) 2143B8, tab-outfits(-off) 386E09, all four tab outlines F6F3E1,
  button 152904, button-off 676B63, hint DEDEE2, hint-outline 1F378C, editing-label FFFFFF, editing-label-outline
  468E3A, editing-name 4B612B, button-letter 0C0E16. His other keys stay
- Estimates (fonts not available here): every text size and text top was read from letter heights in the mockup
  (cap height about 0.67 of the size in the message font, 0.72 in the tab font, the top about 0.12 of the size
  above the capitals). Expect him to tune them in layout.json (no game build)
- link_appearance_test: 1247 checks. Rendered the page's commands over his pictures beside the mockup (substitute
  font): pictures, rows, boxes and buttons sit on the mockup's places

## Open / next
- He tests build 47: the overhaul (places and text sizes against Links_Look_UI.png); his Outfits mockup next
- He tests build 46: the colour popup (placement against his mockups, the bar pictures' size, the row hex boxes)
- He tests build 42: the windfall group placed (game log: ignore_doors line, dyer-shop-windfall in the actors list)
- Custom Looks: he wants placement of text over the button pictures and sizes refined; he'll send specifics. He
  hasn't looked at the HSB bars yet (next build)
- Brewing pot: lava bubbles paused while he reworks the dyer scene
- Night light (38), the whole redesign (39-39d) and the HSB mixer (40) still need his test
- Sun light idea he raised Dec 10 (not built): Link's toon light at LinkLight's real position (a point for the cel
  band) instead of 10000 units out along its direction; shadows would stay sun-style (parallel). He hasn't chosen
- Possible follow-ups he may raise: positions / sizes that don't match the mockup in game (fix in layout.json
  first: no game build), font sizes in the message font (they were measured from the mockup in the menu font)
- Longer term: custom Link models from old GameCube Wind Waker modding, to work with the dyer mod

## Build 47b (Dec 20 2026): outfit names at most 14 characters
- His limit: 14 (the length of "Hero's Clothes"). kNameMax 24 -> 14 (link_appearance_page.h); the Switch keyboard
  takes at most 14 (input::prompt_text gets kNameMax)
- A name in my-outfits.json longer than 14 (saved before) is cut to 14 when read, logged as "outfit name ... cut
  to ...", instead of the outfit being left out (left out, the next save would have dropped it from the file)
- Not compiled here (the host test needs headers not in this zip); the test's long-name check uses kNameMax

## Build 48 (Dec 20 2026): his bar tracks, the game's fill
- His decision: three tracks of his own (bar-track-hue.png, bar-track-sat.png, bar-track-bright.png, 450 x 53 each,
  semi-transparent black, in his edit folder's assets\ui), drawn as they are; the game draws the fill in them, no
  picture of his over it. The fill is exactly his hex_bar_example_size.png: 420 x 17 pixels, 15 in and 18 down from
  the track's top left. bar-knob.png (18 x 54) on the fill at the value, centred on it
- bar-hue / bar-saturation / bar-brightness pictures are no longer drawn (span() and fill_span stay, unused)
- The fill: hue a rainbow picture; saturation (grey at this brightness to full) and brightness (black to full) are
  straight blends, drawn as a rect in the left colour with a ramp picture (white, alpha 0 to 255 left to right)
  tinted with the right colour over it. Both pictures made by the port at the drawn size ("bar-gen-rainbow",
  "bar-gen-ramp": generated_bar_picture, logged once each "made at WxH"). No banding, 2 commands a bar (the HUD's
  1024 commands a list ruled out a rect per column)
- The value runs across the fill: 0 at its left edge, the top at its right (taps too)
- layout.json: popup-bar-h default 35.33 (53 px); new popup-fill-x 10, -y 12, -w 280, -h 11.33. build.py adds the fill
  keys to his layout.json once (right after popup-bar-h) and turns popup-bar-h 30 into 35.33; the file before kept as
  layout-before-bar-tracks.json
- Not yet seen: whether the taller tracks need popup-bars-y / popup-bar-step / popup-label-y moved against his mockup
- link_appearance_test: 1250 checks (the popup view with the 6 bar pictures stays within the HUD's images, none
  refused); link_appearance_port.cpp syntax-checked
- Also Dec 20: his layout.json and colors.json checked against build 47 and Links_Look_UI.png: all keys valid, values
  match. The mockup's hint words have a second outer edge 0C143E the game doesn't draw (offered, not chosen)

## Build 49 (Dec 20 2026): the Outfits tab from his mockups (holds build 48 too; neither tested yet)
His mockups: Links_Look_UI_OUTFITS.png (the list) and Links_Look_UI_OUTFITS_SELECTED.png (an outfit's options); his
new pictures worn-row.png (604 x 92, the arrow baked in), options-panel.png (587 x 204), panel.png (601 x 772, now at
1274,186), window.png (811 x 1080, unchanged place). Option buttons: his Save / Reset plates (plate / plate-on /
plate-disabled). Measured places in Layout (outfit-*, worn-row-*, options-*, option-*, unsaved-*).
His decisions (Dec 20):
- The outfit worn (Page::worn_) stays worn when colours change; the banner keeps its name and shows "N color changes
  are unsaved" (unsaved(): areas whose shown colour differs from the worn outfit's). Save writes over the worn outfit
  (save_over); on Hero's Clothes or with none worn Save asks a name and keeps a new outfit (which becomes worn)
- Wear: put it on. Recolor (in Save current look's place): put it on and flip to the Colors tab
- "+ Add new outfit" stays at the bottom (his second mockup)
- Hero's Clothes first; A opens its options too, only Wear enabled (Recolor / Rename / Delete disabled)
- The cursor sits on the chosen option button; Left / Right move it (wrapping)
My choices (told him): Delete asks on the same panel (the question in the name's place, Delete and Keep buttons, Keep
first); the worn one deleted leaves none worn ("New Outfit"); Reset and "don't save colors" put back the outfit worn
at opening too; the worn outfit carries to the next opening while the look left on Link is unchanged (worn_name_,
left_look_), else it is the outfit the look exactly is; the banner says NOW WEARING on Outfits, NOW EDITING on Colors;
circles (no plate) only on the chosen row and the worn row; outfit-colors(-on) pictures no longer drawn
- Texts: text-now-wearing, text-unsaved-one ("1 color change|is unsaved"), text-unsaved ("%d color changes|are
  unsaved"; "|" breaks the line), text-recolor; text-colors default COLORS. Colours: worn-name 3B4B22, unsaved 386E09
- build.py, once (no "outfit-list-y" in his layout.json): panel-x/-y/-w/-h and text-colors still at the old values take
  the new ones, the Outfits keys added after outfit-chip-inset; the file before kept as layout-before-outfits.json
- link_appearance_test: 1188 checks (the options popup through the HUD's images too); port syntax-checked
- Not seen in game yet: text sizes on the option buttons (button-text-size, fit to option-w) and the unsaved lines
