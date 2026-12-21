# Handoff: the catalogue mods on the Switch (Dec 21 2026, mod build 1)

Goal (Alec): all 17 mods of ZeldaWWHDMods playable in this fork. Sent, not tested in game yet.

## In this build
- `tools/pc/mods.json`: the 16 mods build.py builds in, their fixed versions, and which start on
- Function replacement: `guest_mods.py` writes `mod-calls.txt` (what mods call or replace), `make_sd.py` passes it as
  `WWHD_RECOMP_MOD_CALLS`, `fork_passes.py` reads it, `singleflow.py` assumes nothing about those functions
- `guestmod.py` 0.4 from upstream (play object offsets), with this fork's `PPC_ENTER`
- QoL extras replaces the postbox's nextMsg (023A55BC), which made `story_mail::install` switch off every mod text
  (letters, probably the dyer's lines): its function now runs under the port's (`chain_next_msg`)
- build.py: backs up the card's saves, restarts itself when it was updated, `--mods-off`

## Checked here
- 15 of the 16 translated with guest_mods.py and compiled with clang; the GameCube Minimap translated only (no disc here)
- `guest_mods.cpp`, `story_mail.cpp` compile-checked; `story_mail_test` (plain and `chained`), `test_mod_calls.py`
- Not possible here: the devkitPro build (GitHub's Switch check does it) and anything with game code

## Look at first in the log
- `[guestmods] loaded ...` or `not loaded: ...` per mod; `[mail] qol's nextMsg runs for everything but mod letters`
- `[mail] ... letters from mods are not delivered this session` must not appear

## Next
- Sky Island: 19 services this fork lacks (list: compare its imports with guest_mods.cpp), 47 MB package against
  `MAX_PACKAGE_BYTES` 16 MB, stages and models. It replaces 023CC070 and 023C9994, which story_enemies.cpp hooks too
- Unused in the dyer page: `aim_apply`, `put_all_back` (link_appearance_port.cpp)
