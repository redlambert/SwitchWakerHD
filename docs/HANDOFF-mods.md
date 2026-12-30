# Handoff: the catalogue mods on the Switch (Dec 21 2026, evening)

Goal (Alec): all 17 mods of ZeldaWWHDMods playable in this fork, tested together in one session. All 17 build in; the
game starts with them (after the crash fix). Next likely job: the spoiler-free dialogue pass (last section).

## Working with Alec (most important)
- No em dashes, no periods at the ends of bullets, his words for things, short direct answers, a firm recommendation
- Every delivery: a zip with the repo folder tree, only files changed in that delivery, every file's repo path and every
  SD card file replaced listed, full self-contained install steps (GitHub upload, then `py D:\SwitchWaking\SwitchWakerHD\tools\pc\build.py --card E:`)
- Code goes through GitHub (https://github.com/redlambert/SwitchWakerHD/upload/main), never copied by hand. Exception:
  pictures (`.png` never uploads), which he places by hand
- "Sent, not confirmed" until a log or screenshot shows it. Get the log before fixing; read it all
- Never generate textures or PNGs
- The two lamp textures (`wwhd-mods\dyer-textures\beso_light_day.png`, `beso_light_night.png`) are Hypatia's, from her
  GCN Wind Waker texture mod, used without permission: local only, never in the repo or anything shared. If builds are
  ever shared, they and the lamp models built from them come out

## Status
| What | State |
|---|---|
| Crash at start-up (QoL extras' indirect call jumped to a bad address) | Fixed in `tools/guestmod/guestmod.py` (built-in modules look indirect targets up each time). Confirmed: the game ran (log 10-55-22) |
| Letters held up as a green rupee | Normal: every game letter carries an item, mod letters the smallest |
| Notebook opens with nothing drawn | Fixed, sent 14:57, not confirmed. Cause: Sky Island declares an item, so the Delivery Bag's extra-pages layout is a layout client; `story_notebook_layout::update()` took any client as the notebook's own and skipped the HUD page. Now `g_configured`. Test in `story_notebook_layout_test` fails without the fix |
| Valoo panel (Call of the Sky) | Removed, then found to have held more than the notebook got: Medli's four conversations, the notes each chime teaches, how to open the Wind Waker, climb/dive, Deku Leaf, sending Valoo away. All put back, sent 16:15, not confirmed (next row). Left out by Alec's choice: the height number |
| Medli's talks | Sent 16:15, not confirmed. Package 0.3.2: actor "medli" (an unseen talk spot, as Sky Island's stand-in) with talks and scenes; "learned" plays before Valoo comes (`dragon_quest_talking`). Without the talk spot A beside her still accepts. Alec has seen only her letter: NEVER show him the rest |
| Notebook notes page | Sent 16:15, not confirmed. `story_notebook_page.h`: Right turns to the notes when what is known needs more than 4 lines, Left/B back |
| Song instructions named the wrong stick | Fixed: LEFT stick right for 6 beats, notes on the right stick |
| Dyer lamp | Sent 14:57, not confirmed. `export_dyer_props.py` v49: day glass texture (GLASS_DAY_TEXTURE), white PortLight now 600 510 90 (hue 49, was 35). He must re-run the export in Blender, then build.py again |
| Full test of all mods | In progress on his side |
| Menu for the mods and the port's settings | Sent Dec 21, not confirmed. Section "The settings menu" below |
| One-press spin on a button | Sent Dec 21, not confirmed. D-pad Right with the sword out. Same section |
| Horizon haze, toon clouds, cloud shadows, full-size torchlight | Sent Dec 21, not confirmed, off by default. Section "The four extras" |
| Color page's scroll arrows pointed right | Sent Dec 21, not confirmed. His picture points right; `ui_skin.h` turns it down / up |

Rebuild the Valoo package: source from the zip, then
`clang --target=powerpc-unknown-eabi -mcpu=750 -mstackrealign -O2 -ffreestanding -fno-builtin -nostdlib -fno-jump-tables -ffunction-sections -fdata-sections -I<upstream>/runtime/guest/include -Isrc -c src/mod.c -o mod.o && ld.lld -m elf32ppc -r mod.o -o mod.elf`,
zip manifest.json, README.md, LICENSE, assets/, src/, mod.elf. Its tests: the catalogue's `dragon/tests/test_*.py` (not the
HUD test; test_persistence's stub needs `wwhd_quest_known`)

## How it works
- `tools/pc/mods.json`: the mods build.py builds in, fixed versions, on/off. `"repo"`: a package kept in the repository;
  `"local"`: in the PC's wwhd-mods folder. GameCube Minimap skipped without a GameCube disc in `rom\`
- Function replacement: `guest_mods.py` writes `mod-calls.txt`, `make_sd.py` passes it as `WWHD_RECOMP_MOD_CALLS`,
  `fork_passes.py` reads it
- QoL's nextMsg (023A55BC) runs under the port's (`story_mail::chain_next_msg`)
- Mod system merged from upstream 0ba6a4bc (base bfd7dd6f); this fork keeps its camera, climbing, jumping, settings
  pages, HUD fading, packages, item ring, play context, saves, true60 and all Link's look files. Upstream's `kLetters` is U+E0F4
- Sky Island's models, clips and levels are prepared on the PC (`tools/switch/mod_prepare.py`, ziglang), replayed on the
  Switch through `prebuilt_tools.h`; its package lives on the card (`mods/sky-island/package`)
- Mods on/off in game: the settings menu's Mods tab, or Minus > Mods > Built-in (after a restart). `build.py --mods-off` switches all but the notebook and Link's look off

## The settings menu (Dec 21 2026)
He approved the layout from a sketch, in the game's green style for now: he will redesign this menu and the notebook himself.
+ opens the item menu, Left on the left column shows the arrow, Left again (or A) turns to it. On by default on the Switch
(`WWHD_GAME_SETTINGS=0` turns it off).
- Files: `mods/game_settings_switch.cpp` (the Switch's rows), `game_settings.*` (the list of rows), `game_settings_page.*` (page)
- His rule: the finer version of every setting (bloom 0 to 200%, not on / off). Rows that did nothing on the Switch are gone
- Mods tab: On / Off for each, A opens the options. SPOILERS: story mods show On / Off only, help texts are the page's own
  (`kAbout`), never a manifest's. A new mod needs a line there. The Minus menu still shows every option of Sky Island
- Stutter between rows (log Dec 21 21:47, 0.06 to 0.3 s a new help text): `story_notebook_font.h` keeps each drawn letter now.
  Sent, not confirmed
- New keys in settings.ini: switchBloomStrength, switchDynamicResMin, switchHorizonHaze, switchCloudShadows, switchCloudStyle,
  switchFullLight. The old switchBloom=0 is read as 0%
- Bloom strength: `is_bloom_extract` in `gfx/deko/draw.cpp`, scaled in `pack_uniforms`
- Spin: `tools/pc/mods/enhanced-controls-spin.zip` (1.0.2), option `spin-button` right / left / down / none. The press is
  taken only while the sword is out and hidden from other mods then (`g_dpad_taken` in `guest_mods.cpp`; HD Minimap's size
  is on Right too). Built with the command above, include path `runtime/guest/include`

## The four extras (Dec 21 2026)
All off (the original) by default, in the Picture tab. The PC version's effects, written for the Switch's renderer.
- `gfx/deko/sky_dk.cpp`, `sky_dk.h`, shaders `haze_fsh`, `cloud_shadow_fsh`, `cloud_vsh`, `cloud_fsh`: hooks in `draw_impl`
  before a draw's textures (`sky_before_draw`) and after it (`sky_after_draw`)
- Torchlight: `claim_light` / `light_program` in `draw.cpp`, `wanted_scale` in `surfaces.cpp`, `LightGrid` in `shaders_dk.cpp`
- Log lines: `[sky]`, `[clouds]`, `[dk] torchlight`. Each says once what it drew into and at what size; `[sky] the sky's
  target: last drawn X, bound Y` means the haze may be in the wrong picture
- Compile a shader on a PC: build `runtime/third_party/uam` (target `uam_tool`), then `uam -s frag -o out.dksh file.glsl`
- Not measured: how much speed each costs

## Known, not from this work
- `tools/recomp/test_coverage.py` failed already at build 49; `story_notebook_layout_test` line 551 (D_Body text) and the
  host `editor_test` link (editor::marks) fail without our changes
- Dyer page cleanup offered, not asked for: unused `aim_apply`, `put_all_back`, heavy logging

## Prepared graphics (Dec 21 2026)
- `tools/switch/dksh_cache/build.py` failed since the repository moved to D:\SwitchWaking (its CMake folder named the old
  place), so shadercache_dksh.bin was never made; such a folder is now renamed to `-old<n>` and made again
- build.py copies shadercache_dksh.bin to the card (it never did), runs the step again when it did not finish, and warns
  when it fails. The console's own shadercache_dksh_local.bin is never touched

## From upstream v0.6.3 (Dec 30 2026, sent, not confirmed in game)
Picked by hand out of ZeldaWWHDRecomp v0.6.3; the rest of the port is still upstream bfd7dd6f (Nov 3), the mod system 0ba6a4bc.
- Sound: `hle/ax_resample.h` (upstream 9add5573), the voices' 4-tap filter and the 32 to 48 kHz step. The old way for one
  run: `[dev] WWHD_AX_LINEAR=1`
- Volumes: `audio_mix.*`, `hooks_audio_mix.cpp`, `hooks_audio_mix.txt` (ade441bb). Rows in the settings page's new Sound tab
  (`register_switch_sound`) and the Minus menu's Audio tab. Keys audioMusicVolume, audioEffectsVolume, audioVoicesVolume,
  audioAmbienceVolume
- "Fix original game bugs" (Game tab, on by default): `link_demo_archive.*` (#707) and the pause menu's lost cursor
  (`menu_cursor.h`, hook in `hud_gate.cpp`; #336 without upstream's focus safety net)
- `shop_ship.*`: the way out of Beedle's ship and the submarines after a save state. Moon jump stops in damage, lava and events
- Not taken: Skip cutscenes. It runs extra whole steps per frame, and the Switch's main thread is already 57 to 75% busy at 30 fps
  (log Dec 29), so little is gained; it also needs upstream's instant text, `threads::loads_wait` and a frame blend for deko3d

## The spoiler-free dialogue pass: done, sent 16:50, not confirmed in game
Alec plays these mods and must not be spoiled, so he has seen only three texts: Medli's letter, the storyteller's letter and
the sailor's letter (Old Map). All else was written, tested and checked by a separate agent without showing him. "Letter from
a storyteller" was skipped: he turns that mod off himself.

How it is kept: `tools/pc/mods/text/<mod>.json` (old and new texts, SPOILERS) named by `"text"` in `mods.json`;
`tools/pc/mod_text.py` applies them to the checked download while build.py runs (a copy in `build/mod-downloads/text`). Only
manifest texts change, and a text that is not there exactly as often as expected stops the build (Link's look, the PC's own,
is only changed where it still has the old text). The Valoo mod's text is in its repo package. mod.elf texts are not changed:
Sky Island's code repeats three quest step texts, so those three must stay as they are in its manifest.

Voices, from his `permanent_2d_UsEnglish.pack` (speaker: ATR1 byte 0): Medli 4A, King of Red Lions 0E, Kreeb 78,
Windfall sailors 7A to 7E and 1B. (Sky Island's base game character is not named here on purpose: Alec reads this file.)

Never show him: any line of mod text, quoted or paraphrased; quest names, steps, characters' names he hasn't met; which
mod a fix was in if that gives away content. In chat only counts and kinds ("41 fixes in 6 mods: 18 spelling, 12
punctuation, 11 tone"). Delivery file names reveal nothing. A sealed changelog (`docs/dialogue-audit-sealed.md`, old and
new text) goes in the zip for after he has played: say plainly not to open it.

Rules used: fix every mistake and rewrite story lines that don't sound like Wind Waker, meaning, hints and button names kept;
menu text only gets mistakes and unclear wording fixed; US spelling; IDs, keys, flags and file names never.

Approved texts: the storyteller's letter ("Dear Link,\nA storm took my lantern and my mast,\nso I can't tell my tales on
Windfall\nthis year. I've enclosed a notebook to\nkeep this story in, and a sealed letter\nfor my old friend who
watches over\nWindfall's lighthouse.", signed "The Storyteller", capitalised wherever it is his name) and Medli's letter (in the package).

Method for a base game character: his `permanent_2d_UsEnglish.pack` (content\Common\Pack, never in the repo) tags every
message with its speaker (MSBT ATR1 byte 0; Medli 4A). Compare the character's lines with the other speakers', write from
that. Byte 10 is the voice clip: `"voice": {"opening": n}` on a scene's say.
Medli, first half of the game: unsure of herself, "please", "really", opens with "Oh", contractions, "..." and "!" in turn, no
dashes or semicolons, "the great Valoo", "Prince Komali", asks gently, promises.

Rules to research first (cite sources in the plan, not mod text): the game's English localisation style (short lines, the
box's line length, exclamations, the narrator-free voice, how characters talk: Rito, Tetra's pirates, Windfall's people),
the game's text codes the port keeps.

Where the text lives (find all; nothing in the catalogue release zips can be edited in place):
- Manifests: quests (title, start, steps' text and where, reward), letters, items, scenes, actors' talks
- Code: strings in mods' C sources (e.g. sky-island, dragon's letter and `dragon_quest_known`, qol), compiled into mod.elf.
  Changing them means a repo package per mod, as dragon-no-panel.zip, built from source
- The port's own text: the notebook UI, captions (`runtime/src/mods/story_*`), the dyer (`link-appearance-edit/manifest.json`)

Checks that replace his review (all must pass before delivery):
- Byte limits (title 48, next 120, where 48, reward 96, known 600, talk lines 240 in 3 lines, the carrier's kMaxUnits),
  and that each line still fits its box (the page's `wrap`, the message box's width)
- Text codes, placeholders and line breaks kept exactly; nothing but text changed (diff of everything else empty)
- Manifests still parse, mods still translate and compile together, the mods' own tests pass
- A second, separate pass (a fresh agent, if he allows it) reads each change against the rules for mistakes
- Known risk he accepted: tone calls and a changed word that a quest checks elsewhere can't be seen in game by him first
