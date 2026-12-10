# Link's look, build 35: the shadows fade with the camera's swing (Dec 8 2026)

Base: redlambert/SwitchWakerHD commit 85d7da34 (the build in Alec's 21:51 log, wwhd_2026-12-08_21-51-23.log).

## Goal (Alec's, unchanged)

Shadows on the colour page cast from his Blender LinkLight by Link, the Fdai and whatever is placed in the Fdai, not
by the buildings. Link lit 3/4 with the right cel-shaded bright colour, time of day and game settings not broken, no
stutter. This build: the building shadows fade out with the rest of the transition instead of vanishing in one frame.

## What his 21:52 video showed

The building shadows dropped out in one frame as the dyer's talk closed, before the camera moved. Build 34 turned
depth clipping in the shadow maps on (surface + 0x278, an on/off switch) at the first frame of the 1.6 s swing; the
game fits each cascade around the view and relies on clipping being off for anything nearer the light (the
buildings), so they were all cut at once. Build 34's other part, the light starting 100000 units back and coming in,
changed nothing visible.

## What changed

- `runtime/src/mods/link_appearance_port.cpp`
  - `shadow_lift_for(e)`: the fade on the swing (ease_now, 0..1): the shadows lighten to nothing up to 0.44, stay
    lifted from 0.44 to 0.56, darken back in from 0.56 to 1. The margin covers the renderer drawing a frame or two
    behind the game's shadow setup
  - `lobj_turn`: the sun's light (the game's own, depth clipping as the game has it) below 0.5 of the swing, YOUR
    LinkLight (position, near plane at it, clipping on) from 0.5. No more direction ease or 100000-unit approach.
    Closing runs the same way back (build 34 held LinkLight until the very end of the close)
  - `aim_before` (each updateShadowSurface) sets `shadow_switch::lift` from the same moment of the swing as the light
  - log: `[appearance] shadows: faded ...` (first steps), `faded out at swing ...`, `now cast from YOUR LinkLight /
    the sun ...` (with the renderer's tallies) and `the fade done ...` when the page has closed
- `runtime/src/shadow_switch.h`: `lift` (0 = the game's shadows, 1 = none) and the renderer's tallies
- `runtime/src/gfx/deko/draw.cpp`: the agl shadow prepass recognised by its pixel program (the 40 variants in the
  game's `agl_technique_shdw.sharcfb` that sample texDynamicShadowCascade, size + hash as `is_occlusion`; the
  occlusion pass's two known hashes come out of the same archive, programs 58 and 59, which checks the hashing).
  Right after its draw, while `lift > 0`: `shadow_lift_fill`. A draw that samples a shadow map with any other program
  is counted and logged ("not in the prepass list"), not changed
- `runtime/src/gfx/deko/backend.cpp`: `shadow_lift_fill`: one full-screen triangle (text_vsh + text_fsh with no glyphs,
  so its background colour everywhere) into colour target 0, green only, MAX blend: green becomes at least `lift`
- `runtime/src/gfx/deko/dk_draw.h`: its declaration

## What the shaders say (decompiled from Alec's wwhd-shaders.zip with the vendored Cemu decompiler)

The prepass writes the screen-space shadow buffer: red = the ambient occlusion it copies from cAoBuffer, green =
the shadow (PCF taps of the cascade array, 1 = lit), blue/alpha = 1 or a copy. Half the variants add the agl far
fade (`clamp((-z - cFarFadeStart) * cFarFadeMulParam)`, Common block floats 120 and 122) to green, which pushes
toward lit the same way the lift does. So every shadow from the cascades fades together: buildings', trees', Link's
and the Fdai's.

## Log leads from the 21:51 log

- `its cascades (not written)`: a read-only scan by design since build 32 (the game makes the cascades from the
  shadow surface's light object itself; writing them too made the maps and the shadow test disagree in builds 27b-31)
- `the cascades after updateShadowSurface: 0 vector(s) of Link's light, 9 of the sun's` on the first frames: build
  34 started the turn at the sun's direction (swing 0). In build 35 the first half is the sun's on purpose

## Build

Changes wwhd.nro: the full game build (make_sd.py through tools/pc/build.py).

## Build 35b: the slow shader step of the game build (tools only, no change to wwhd.nro)

Alec (22:12): `shader_manifest.py from-template` "always takes a thousand years". Its log line said
`shaderprep: native Yaz0 helper unavailable; using portable Python decoder`: his PC has no C compiler on PATH, so
every .szs/.pack in the game (Yaz0) was unpacked byte by byte in Python, twice per game build (from-template, then
speculate), one archive at a time, with no progress shown.

- `tools/lib/libyaz0.dll`: the repo's own `tools/yaz0.c` built for 64-bit Windows (zig cc -target
  x86_64-windows-gnu -O2 -shared; exports yaz0_decompress; needs only the Windows C runtime). shaderprep loads it
  when it can't compile the C file itself (its existing PACKAGED_YAZ0 path)
- `tools/switch/shader_manifest.py` `scan_game`: both scans use shaderprep's scan threads (default_jobs) and print
  `[MiB done/MiB total] the game's shaders: ...` lines
- `tools/pc/build.py` `run`: each run of `[n/total]` lines is its own bar with its own time left (the shader scans and
  ninja's compile steps no longer share one clock)
- `tools/switch/make_sd.py`:
  - `shader_cache`: skipped when nothing it's made from changed (`build/shader-cache/stamp.txt`: the template, the
    scripts, the translator's and compiler's sources (runtime/src/gfx/deko, gx2, cemu, uam, dksh_cache), the game
    files' names and sizes, the code budget)
  - `extract_wua`: the same .wua (path, size, time) already extracted whole: kept (`build/sd-game.stamp`)
- `tools/shaderprep.py`: the fallback message says what is missing and that it is slow

## Build 35c: the prepass list (Dec 8 2026, 22:34 log and video)

Alec's 22:34 video: the building shadows still cut in one frame, now at the middle of the swing. The log says why:
`the renderer: 0 prepass draw(s) lifted` and `a draw sampled a shadow map with a pixel program not in the prepass list
(2112 bytes, c2b1a9c7373ba668) into F415B800 640x360 format 1A: NOT lifted`. Build 35's list held only 40 of the
archive's prepass programs (its listing was cut off at 40 lines); Windfall runs program 587. The light switch itself
ran as written (`faded out at swing 0.47`, `now cast from YOUR LinkLight (swing 0.50)`), so with nothing lifted the
cut simply moved to the middle.

- `draw.cpp` `kShadowPrepass`: all 512 pixel programs of agl_technique_shdw.sharcfb that sample a shadow map
  (texDynamicShadowCascade, texDynamicShadow, texStaticDepthShadow), sorted by hash, binary search. All 512 decompiled:
  every one writes color 0, green = the shadow (program 587 the same: two cascade taps 0.8/0.2 plus the far fade)
- Other draws that sample the shadow map directly, seen in that log and NOT lifted (on purpose: they draw into the
  picture itself, where green is colour): `sgondor.sharcfb` program 13 (szs_permanent0.pack/Skanran.szs, 1280 bytes,
  into the TV picture) and particles (`particle/wii_pipeline.sharcfb` programs 289/305/321/337, 704 bytes)

## Build 35d: the angle turns through the whole swing (Dec 8 2026, 22:36)

Alec (22:35): other lights in the game swing their shadows round gradually; why does this one jump. The angle never
needed to jump: only the buildings' leaving (depth clipping) is an on/off switch.

- `lobj_turn`: the shadow light's direction turns from the sun's to LinkLight's with the whole swing (k = the eased
  swing, as build 34). LinkLight's position, the near/far planes and depth clipping on only from the middle (0.5),
  inside the faded-out frames (shadow_lift_for unchanged). Closing: the same back, depth clipping given back to the game
  when the swing passes the middle
- every frame is turned from the game's own words (kept in g_lobj.saved, or the game's new ones when it rewrote them),
  never from the previous frame's turned words; skipped when the swing hasn't moved and the game hasn't rewritten them

## Build 36: a night light for the colour page (Dec 8 2026, 23:13)

Alec: 35d "looks excellent" in the day. At night there is no sun, so Link isn't lit on the page. He wants something
simple: "enough light that it's not stupid to try and change colors at this time of day", no particular shadows or
cel look, faded in slowly like the rest.

- `night_light_on` (from `light_on`, before 6:00 or from 18:00 by the game's clock, g_env_light +0x1020): one point
  light of the game's own kind in the light test's record (slot 7 of the port's lights), at YOUR LinkLight's position
  when within 1500 units of Link, else 120 toward the camera and 160 up; reach (power) max(1200, 2.5 x its distance),
  colour 1000 920 780 at full, no flicker
- `night_light_service` (each logic pass, page open or closing): its colour = full x the ease (the same ease as the
  camera swing, Link's light and the shadow fade); cut once the closing ease is back at 0, or at once when the scene
  goes (light_off at_once)
- the light test (WWHD_APPEARANCE_LIGHT=1) leaves the record alone while the night light holds it
- log: `[appearance] night light on at HH:MM ...`, `night light at 0.50 / 1.00`, `night light off (faded out)`, or
  `night light NOT on ...` with the reason

## Build 36b: Link stops looking at the dyer during the page (Dec 8 2026, 23:25)

Alec: from the moment the dyer's dialogue box closes until the colour page closes, Link keeps turning his head to the
dyer unless turned nearly away from her.

- `look_guard` (each logic pass, which runs after every actor has executed, while the page's stage is on or the page
  is open): the dyer's actor (story_actors::actor_address "link-appearance", "dyer") and process id are found once;
  every word in the first 0x400 bytes of Link's attention (dAttention_c, pointer at Link +0x6894) that holds her
  process id is set to 0xFFFFFFFF ("no process"). Based on the GameCube decompilation: an NPC asks each frame to be
  looked at (dAttLook_c::request) and the attention keeps the looked-at actor as a process id. Unconfirmed for HD
- `look_guard_finish` when the page has closed: one line with how often and at which offsets her id was cleared
  ("nowhere" means the look is kept somewhere else: the next lead). Words holding her address (not her id) are only
  logged, not changed

## Build 36c: the dyer cleared right before Link runs (Dec 9 2026, 15:31 log)

Alec: Link still looks at the dyer with 36b. The log: `her id (00000184) cleared 2281 time(s) at: +50 x1 +60 x1140
+E8 x1140`: Link's attention (104748B4) held her id at +60 and +E8 again in 1140 of the 1621 passes after each clearing,
so the game sets them again each frame before Link reads them, and clearing only after every actor has run is too late.

- `before_link_execute` (called from climb.cpp's hook on daPy_lk_c::execute 0240CDD0, before the game's own): the
  same clearing of Link's attention right before Link runs, plus a search of Link's own record (0x8284 bytes) for her
  id and her address, logged with offsets, not changed
- the page-close line now adds `right before Link's execute: N time(s), her id found and cleared M time(s); Link's own
  record held her id at ...; her address at ...`

## Build 36d: the look requests refused (Dec 9 2026, 16:09 log and video)

Alec: 36c still turned Link's head to the dyer. The log has the dyer's id cleared at attention +50/+60/+E8 again and
no `Link (...) holds the dyer's id/address` line at all (Link's own record never held either before his execute); the
page wasn't closed in that session, so the close lines are missing.

- `story_actors.cpp`: hooks on dAttLook_c::request (024EBD80) and requestF (024EBF40), the functions an NPC calls each
  frame to be looked at (names and signatures from runtime/guest/include/wwhd/functions.h and bindings.h; r4 = the
  asking actor). Installed with the other world-actor hooks, only when no other mod holds them (otherwise one log line,
  nothing else turned off). While `set_look_deny`'s callback answers true: return 0, nothing recorded
- `link_appearance_port.cpp` `look_denied`: true for every asker while the page's look guard is on (from the dyer's
  talk's end until the page closes); the clearing of her id from 36b/36c stays
- log: `the dyer's look request ... refused` the first time, and at the close `N look request(s) refused while the
  page was up, M of them the dyer's`

## Build 36e: back to safe, and the game's code for Link's head (Dec 9 2026, 16:23 crash)

36d crashed on the first frame after the dyer's talk ended: a null read inside daPy_lk_c::execute (lr 0240D314,
r3 0, fault at guest 0x000000FA), right after the first refused look request. The same log: Link +0x65B4 and +0x65B8
hold the dyer's address.

- the look requests are no longer refused (the hooks stay in and pass everything on), and Link's attention is no
  longer cleared: the look guard only logs what holds the dyer (`left as it is`)
- `tools/pc/look_code_report.py`: dumps daPy_lk_c::execute and setNeckAngle (and their callees), the dAttLook_c
  functions and their callers, and every function naming Link's +0x65B0/+0x65B4/+0x65B8, from build\gen, into
  build\look_code_report.txt, for the next attempt at keeping Link's head off the dyer

## Where things stand for the next chat (Dec 9 2026, 16:40)

Alec is moving to a fresh chat because this one got long. This zip is build 36e unchanged, with these notes added.

### Done and confirmed by Alec
- 35d: building shadows fade out on entering the page, the shadow angle turns gradually with the camera swing,
  LinkLight's position and depth clipping switch at the middle while no shadows show. Alec: "the newest build looks
  excellent"
- 35b: the full game build is now very short (shader step skipped when unchanged, .wua not re-extracted)

### Not yet tested
- 36: the night light (before 6:00 or from 18:00 game time). Colour and reach may need tuning once he tries it

### Open request (Alec's words)
"From the MINUTE the dialogue box with the dyer closes, up until the color picker mode is closed, can Link's
'auto-look at the nearest npc' be disabled?" He keeps looking at the dyer unless turned nearly the opposite way.

- 36b/36c (clearing her process id 0x184 at Link's attention +50/+60/+E8, after all actors and right before Link's
  execute): no effect, the game sets it again every frame
- 36d (refusing dAttLook_c::request/requestF): crashed, null read in daPy_lk_c::execute, lr 0240D314, fault at
  guest 0xFA
- 36e: safe, observe-only. Waiting on `build\look_code_report.txt` from Alec's PC

### Next step
Read look_code_report.txt: how daPy_lk_c::execute (0240CDD0) and setNeckAngle (02400C4C) choose the look target,
what reads Link +0x65B0/+0x65B4/+0x65B8 (+0x65B4 and +0x65B8 hold the dyer's address), and what at 0240D314 read
null when requests were refused. Then a real fix that keeps Link's head off the dyer (or any NPC) during the page
without crashing, for example overriding the neck target inside a setNeckAngle hook or giving the code at 0240D314
a valid "no target" instead of null.

### Key addresses
- dAttLook_c::request 024EBD80 (r4 = asking actor), requestF 024EBF40, convPId 024EBD10, proc 024EBD64
- daPy_lk_c::setNeckAngle 02400C4C, daPy_lk_c::execute 0240CDD0 (hooked in climb.cpp, calls
  link_appearance::before_link_execute first)
- Link's attention pointer: Link +0x6894 (was 104748B4 in the logs)
- Function names: runtime/guest/include/wwhd/functions.h and bindings.h

### How Alec builds
1. Extract the zip
2. Upload the extracted folders to https://github.com/redlambert/SwitchWakerHD/upload/main and commit
3. `py D:\SwitchWaking\SwitchWakerHD\tools\pc\build.py --card E:` (full game build when wwhd.nro changes)

The repo is public (redlambert/SwitchWakerHD); start from its main branch plus anything in this zip not yet uploaded.

### Standing goal (keep as he stated it)
Shadows on the colour page cast from his Blender LinkLight by Link, the Fdai and whatever is placed in the Fdai, not
by the buildings. Link lit 3/4 with the right cel-shaded bright colour, time of day and game settings not broken, no
stutter.

## Build 37: nobody for Link's head to look at during the page (Dec 9 2026, from look_code_report.txt)

Alec's look_code_report.txt (build\gen) shows how the game picks Link's head target. daPy_lk_c::setNeckAngle
(02400C4C, called only from daPy_lk_c::execute) takes the first it finds of:
- the talk partner (process id gameInfo +0x529C, while gameInfo +0x5CD8 & 0x10), else Link +0x65B0, else the camera's
  target (process id at camera +0x378, camera = gameInfo +0x5AF8; 024F8044 / 024FA018)
- the event's look actor (gameInfo +0x5B38, when Link +0x65F0 == 2)
- the kept look request: dAttLook_c at gameInfo +0x594C, process id at +0x5958 (what NPCs fill with request; proc
  moves +0x0 to +0xC each frame)
- checkLook (02400B14: skips anyone more than 0x6000 off Link's facing, which is Alec's "unless turned nearly away")
  on the lock-on list's first actor (attention +0xD4 = count, 024EE058), Link +0x65B4 (the dyer's address in the 16:23
  log), +0x65BC, +0x65C0, +0x65C4
- the second look slot (gameInfo +0x595C, process id at +0x5968; 0252A068)
gameInfo = GD(0x1046F0B0). 36b/36c cleared ids in the attention record, which setNeckAngle never reads; 36d emptied the
kept request but +0x65B4 still pointed at her (and it crashed, cause not found: 0207A9A0 called from 0240D310 read null)

- `tools/recomp/hooks_climb.txt`: 02400C4C hooked (needs the full game build: the recompiled code changes)
- `runtime/src/mods/climb.cpp` `hook_02400C4C`: `link_appearance::neck_before`, the game's setNeckAngle, `neck_after`.
  The 36c call in execute's hook (before_link_execute) is gone
- `runtime/src/mods/link_appearance_port.cpp`:
  - `neck_before` (only while the page holds Link's look, `g_look_guard.on`: from the dyer's talk's end until the page
    closes): each of the 11 slots above that holds someone gets "nobody" (0 for addresses and the lock-on count,
    0xFFFFFFFF for process ids), for the dyer and anyone else
  - `neck_after`: puts back exactly what was there (only where the word still holds what was written)
  - the 36b/36c/36e scans of Link's attention and Link's record are gone (they cost a 33 KB scan per frame for logging)
  - log: `[appearance] Link's head: no one to look at from now ...` when the guard starts, `... held XXXXXXXX (the dyer /
    someone else): hidden from setNeckAngle ...` the first time each slot holds someone, and at the close one line with
    the passes, setNeckAngle's calls and each slot's count (`it NEVER ran` means the hook is not reached: a lead)
- `runtime/src/mods/link_appearance.h`: `neck_before` / `neck_after` in place of `before_link_execute`
- `tools/switch/hot_sections.ld`: setNeckAngle's place in the hot order now names f_02400C4C_orig
- `story_actors.cpp`'s request hooks (36d) stay in and pass everything on, as in 36e

### Confirmed by Alec (Dec 9 2026, 17:34)
- 37: "link no longer looks at the dyer, we did it"

### Build
Changes wwhd.nro: the full game build.

## Build 38: the night light as the lamps light Link at the talk (Dec 9 2026, 17:34)

Alec tested build 36's night light: "way too bright, like comically too bright" (colour 1000 920 780, reach 1200 or
more: the whole yard washed lime and Link blown out). His reference screenshot is Link at night while the dyer's
dialogue is up: lit only by the lamps around him, warm, a moderate pool of light on the ground.

- `runtime/src/mods/link_appearance_port.cpp`
  - `night_reference` (from look_guard, the dyer's talk's end): every point light registered (the port's 7 lamp slots
    and the game's own, game_lights::seen) measured at Link (+50 up): colour x (1 - distance / power), the GameCube
    point-light falloff (unconfirmed for HD). Kept: the summed colour on Link and the strongest lamp's colour and power
  - `night_light_on`: the strongest lamp's colour and power (the same size of pool); placed toward YOUR LinkLight (or
    toward the camera and up) at distance power x (1 - need), where need = what Link had at the talk minus what the
    lamps still give him at the page's spot. Not on at all when the lamps already give him as much
  - fallback with no lamp near: colour 600 400 120 (the port's lamps), power 400, level 0.5
  - `WWHD_APPEARANCE_NIGHT_LEVEL` in settings.ini [dev]: scales `need` (default 1.0) without a new build
  - log: `night light reference: lamp ... gives Link ...` per lamp, `night light on at ...` with Link's light at the
    talk and at the spot, the level and the scale, or `night light NOT on ...` with why
  - the reference is cleared when the page closes and measured again at the next talk's end

### Build
Changes wwhd.nro: the full game build.

## Build 39: Custom Looks, the colour page redesign (Dec 9 2026, 20:05)

Alec's mockup (New_UI_sidebyside.png, his own; not in game) to make the page look like the game's other menus. His
answers: every row gets its colour circle and a hex box (the mockup's white rows were unfinished); the value box
always shows the hex code and Left / Right do nothing on the rows (A opens the mixer); the art is his own PNGs; every
place, size, text size and word comes from a file on the SD card. 20:08: the Outfits tab looks like the mockup's
OUTFITS while Colors is shown; on R its own teal banner (same as the blue one) turns on and the blue one goes away.

- `runtime/src/mods/link_appearance_page.h`
  - `Layout` (every number of the page, defaults measured from the mockup at 0.987 mockup pixels a page unit: window
    795,15 471x687; paper 824,155 413x410; title centred, size 26; tabs 807 / 1057, y 86, 195x86, text 42; L / R
    43x23 centred above each tab; rows from y 173.4, 46.6 apart, from x 840, 378 wide; circle at +20 r 12; name at
    +45 size 21; value box at +208, 165x35, hex size 22; buttons 824 / 1043, y 587, 194x45, text 25 plain; Rotate
    line at y 653-680), `layout_keys()` its names in layout.json; the old k* names follow it
  - the shown tab: its own picture `tab-colors-on` / `tab-outfits-on` (else the game's `tab-on`); the other tab its
    name only (or `tab-colors` / `tab-outfits` if he has a picture for it). The mixer's header: the Colors banner
    across both tabs' places with the area's circle and name
  - value box: `hex-box` tinted with the colour (white where the colour goes, greys stay darker) and `hex-frame`
    over it; without pictures a box in the colour with a border 62% as bright; the hex code bold white (an area on
    the game's own colour shows that colour; "Original" while it isn't known)
  - "< R > Rotate": the arrow pictures (or lines), `stick` (or a grey knob with R), the word; centred in the window
  - no B / A prompts (B still closes; nothing to tap for Back); no lines between rows (`row-lines` 1 brings them)
  - Colors defaults from the mockup (text 262626, title / Rotate D9D9D9, tab shown FFFFFF, Colors off 1E2C6E,
    Outfits off 1E5A5C, hex FFFFFF, buttons 24331A) and each bold text's own border colour (*_outline)
  - Left / Right on a Colors row: nothing; a tap on the value box opens the mixer
- `runtime/src/mods/story_notebook_font.h`: a bold line's own border colour (kOutlineColour U+E0F3 + six digits
  U+E0E0-E0EF appended; `outlined()`); style codes now U+E0E0-E0FF
- `runtime/src/mods/ui_skin.h`: tab-colors-on, tab-outfits-on, tab-colors, tab-outfits, hex-box, hex-frame, stick
  (his own pictures only; stick scaled whole)
- `runtime/src/mods/link_appearance_port.cpp`: `read_layout` (assets/ui/layout.json each page open: numbers, "text-*"
  words, "area-<id>" names; unknown keys logged), `write_layout_defaults` (ui-export/link-appearance/
  layout-defaults.json, off the game's thread); colors.json's new names (tab-colors, tab-colors-off, tab-outfits,
  tab-outfits-off, title-outline, tab-colors-outline, tab-colors-off-outline, tab-outfits-outline,
  tab-outfits-off-outline, color-label-outline, hint-outline, button-outline, stick, stick-letter); words: Custom
  Looks, COLORS, OUTFITS, Reset, Save, Rotate, Tunic + Cap, Belt Buckle
- `tools/pc/build.py`: makes wwhd-mods\link-appearance-edit\assets\ui\layout.json from the game's
  layout-defaults.json when there is none (then copied to the card with the pictures). Once it exists, the build's
  own defaults no longer reach the keys it holds
- `runtime/tools/link_appearance_test.cpp`: updated to the new page (1081 checks pass)

His colors.json still applies on top: a "text", "title", "tab", "color-label" or "button" set for the old grey page
wins over the mockup's colours.

Picture sizes at 1.5 pixels a page unit (1080p): window 707x1031, panel 620x615, tab banners 293x129, hex-box
248x53, buttons 291x68, shoulder 65x35, stick 48x41 (layout-colors.json lists each box's size as drawn)

### Build
Changes wwhd.nro: the full game build.

### Build 39b: the Outfits tab from his outfits mockup (Dec 9 2026, 20:30)

His second mockup (outfits_mockup.png): OUTFITS on its teal banner, COLORS dark blue text only; each outfit's name at
the row's left, its 8 colours as circles on a dark plate with pointed / round ends, wider than the Colors value box
(from row +170, 200 x 30, circles 8.5 radius, 22 in from each end); "+ Add new outfit" in grey at the names' place.
"Shadow Link" with no plate in the mockup is taken as unfinished, like the first mockup's white rows.
- Layout keys: outfit-name-x, outfit-plate-x, outfit-plate-y, outfit-plate-w, outfit-plate-h, outfit-chip-r,
  outfit-chip-inset; colors.json: outfit-plate (the plate drawn without his outfit-colors.png, 161616)
- the worn outfit's plate: outfit-colors-on.png, else outfit-colors.png, else the dark plate
- outfit-colors.png size at 1.5: 300 x 45
- tests: 1097 checks pass

### Build 39c: the game's message font (RocknRoll) for everything but the tab headers (Dec 9 2026, 21:25)

Alec: the mod's menus should use the game's other font, the one of NPC text, buttons and non-headers (RocknRoll One
in the HD game). The port already draws a line in the game's message font (CKingMsg) when it starts with kMessage
(story_notebook_font.h; the Story Notebook uses it), and measures it in that font. 21:26: his mockups use it for
everything except the two tab headers.
- Layout keys title-font, tab-font, label-font, value-font, button-font, hint-font, mix-font: 1 the message font,
  0 the menu font. Defaults: all 1 except tab-font 0 (COLORS, OUTFITS, and the mixer's area name on the banner)
- 21:27: "+ Add new outfit": the "+" is a character in the same font as the words, never the plus picture
- also his colors.json from the mockups' pixels (sent at 21:23, not in the repo): title C5CDCC / 283C3A, text 030303,
  text-soft 7C7B7B, COLORS 00117C and OUTFITS 094656 (both with F6F3E1 borders, the same shown or not), hex codes
  FFFFFF / 000000, buttons 1E2806, Rotate BABCB9 / 101C0A (the border a guess), outfit-plate 030303

### Build 39d: the cursor's brackets drawn at their own size (Dec 9 2026, 21:30)

Alec: the cursor is a bit bugged; his cursor.png is 603 x 84 with 34 x 34 pixel brackets in its corners. It was drawn
stretched as nine pieces to each pulsing size (game_look.cpp rounds the player's cursor to 16 pixel steps, then
stretches it to the box): nine pieces keep a third of the smaller side, 28 pixels, so his brackets were cut and
stretched. Now (with cursor.png, or his first size-named cursor picture) each quarter's drawn pixels are cut out
(cursor_corners: the box around them) and drawn as cursor-tl / -tr / -bl / -br at their own size (pixels / 1.5),
as far from their corner as in the picture, moving with the pulse. Logged once: "cursor.png (WxH): its brackets ...".
Without cursor.png the brackets drawn as shapes, as before. tests: 1100 checks pass

### Build 40: the mixer's bars are Hue, Saturation and Brightness (Dec 10 2026, 11:00)

Alec (10:54): is there a faster, more intuitive way to pick colours with a controller than red / green / blue bars.
Chosen: Hue, Saturation and Brightness bars, the same page and controls. 11:00, his art plan: hue and brightness are
static pictures he makes; saturation is a picture he makes, white where the colour goes, tinted live with the colour
being mixed.
- `link_appearance_page.h`: the mixer keeps its own hue (0..359), saturation and brightness (0..100) (`hsb_`, set
  from the area's colour when the mixer opens), so a hue isn't lost at saturation or brightness 0; each change makes
  the area's colour from them (`hsb_rgb`; `rgb_hsb` the other way). Hue wraps round (359 -> 0, both ways, also with
  L / R and held); saturation and brightness stop at 0 and 100 (Blocked sound). Held Left / Right: hue 1, 5, 17 a
  step; saturation and brightness 1, 2, 5. L / R: 10. A tap on a bar sets it where tapped
- draw: bar names fitted to the space before the track. With his pictures: `bar-hue` and `bar-brightness` drawn
  whole as they are, `bar-saturation` drawn whole tinted with the colour (rgba = colour), `bar-knob` centred on each
  value (layout keys mix-knob-w / mix-knob-h, default 12 x 36). The value runs between the bar picture's first and
  last column that isn't transparent (fill_span), as the old fills did. Without pictures: drawn gradients (hue round
  the rainbow; saturation grey to full at this hue and brightness; brightness black to full) and the old knob
- `ui_skin.h`: bar-red / -green / -blue and bar-track / bar-track-red / -green / -blue gone; bar-hue,
  bar-saturation, bar-brightness, bar-knob added, drawn whole (scaled to the size drawn, never as nine pieces)
- `link_appearance_port.cpp`: the bar names' words Hue, Saturation, Brightness
- picture sizes at 1.5: the bars 324 x 42 (track 216 x 28 page units: mix-track-x / mix-track-right /
  mix-art-track-h), bar-knob 18 x 54
- tests: 1147 checks pass (the mixer's rewritten for HSB, the conversions both ways)

