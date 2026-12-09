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
