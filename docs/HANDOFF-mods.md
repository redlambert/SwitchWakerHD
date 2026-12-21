# Handoff: the catalogue mods on the Switch (Dec 21 2026, mod build 2: all 17)

Goal (Alec): all 17 mods of ZeldaWWHDMods playable in this fork, tested together in one session. Sent, not tested in game.

## How it works
- `tools/pc/mods.json`: the mods build.py builds in, their fixed versions, which start on. The GameCube Minimap is skipped
  without a GameCube disc in `rom\\`
- Function replacement: `guest_mods.py` writes `mod-calls.txt`, `make_sd.py` passes it as `WWHD_RECOMP_MOD_CALLS`,
  `fork_passes.py` reads it, `singleflow.py` assumes nothing about those functions
- QoL's nextMsg (023A55BC) runs under the port's (`story_mail::chain_next_msg`): before, QoL switched all mod text off
- The mod system (`runtime/src/mods`, `runtime/src/editor`, `runtime/guest`, `tools/story_mods`) is merged from upstream
  0ba6a4bc (base bfd7dd6f). Left as this fork's: camera, climbing, jumping, settings pages, HUD fading, packages, item ring,
  play context, saves, true60 (upstream's t60, long names, walk-through doors, player models and achievements are not in).
  Link's look's files are untouched. Upstream's `kLetters` text code is U+E0F4 here (U+E0F3 is `kOutlineColour`)
- Sky Island's models, clips and levels: a PC makes them with Python at start-up; the Switch can't.
  `tools/switch/mod_prepare.py` compiles `runtime/tools/mod_prepare.cpp` (the game's own code) with the pip package ziglang
  and runs it with the game files; each tool's answer is kept as `*.result.json` and read by `prebuilt_tools.h`. Kept in
  `%LOCALAPPDATA%\\SwitchWakerHD\\guest-mods\\.prepared\\sky-island`, made again only when something changed
- Sky Island's package is over 16 MB: only its manifest is in the NRO, the rest is in `mods/sky-island/package` on the card
- `port_hooks.py` finds two more hooks (025D4C70, 027F50F8)

## Checked here
- The whole program links on Linux with placeholder game code; the changed files also pass GCC
- 16 of the 17 translated together and compiled (the GameCube Minimap translated only: no disc)
- mod_prepare: built for Windows and Linux; all 19 Sky Island models and 3 levels pass every check up to the game files;
  the PC to Switch hand-over with stand-in converters
- link_appearance_test, story_mail_test (plain and chained), actor_model_cache_test, the tool tests
- Not possible here: the devkitPro build (GitHub's Switch check), the real converters, anything in game

## Look at first in the log
- `[guestmods] loaded ...` or `not loaded: ...` per mod; `[mail] qol's nextMsg runs for everything but mod letters`
- `[mod-stages] sky-island: stage ...` and `[world] sky-island: ... not ready` (then: was it prepared on the PC?)
- `has no mod check`: a hook port_hooks.py missed

## Known, not from this work
- `tools/recomp/test_coverage.py` already failed at build 49 (link_appearance_port.cpp)
- Unused in the dyer page: `aim_apply`, `put_all_back`

## Prepared graphics (Dec 21 2026)
- `tools/switch/dksh_cache/build.py` failed since the repository moved to D:\SwitchWaking (its CMake folder named the old
  place), so shadercache_dksh.bin was never made; such a folder is now renamed to `-old<n>` and made again
- build.py copies shadercache_dksh.bin to the card (it never did), runs the step again when it did not finish, and warns
  when it fails. The console's own shadercache_dksh_local.bin is never touched
