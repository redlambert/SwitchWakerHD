import bmesh
import bpy
import json
import math
import os
import re
import struct
from mathutils import Vector
from mathutils.bvhtree import BVHTree

VERSION = "v49"
# v49, Dec 21 2026: (1) the lamp's glass by day can be YOUR painting too (GLASS_DAY_TEXTURE, beso_light_day.png beside
# the night one): the beso_glass group draws it in place of the game's beso_light.0. Without the file, the game's as
# before. (2) A port light left white in Blender gets the colour of your new night glass's light (Dec 21: the glass is
# lit at hue 59, the old light was 35, orange): 600 510 90, hue 49, saturation 0.85 (was 0.80). Not plain yellow, as
# Alec asked. A light given a colour in Blender keeps its own colour
# v48, Dec 13 2026: the pot's pieces are found by the names the objects export gave them too (Polygon0.003 the body,
# Ituhu and moefuta the lids), so they need no renaming; Polygon0.003 is no longer an outset name (it was an Outset
# piece's name before; now it's the pot's body, material lambert5_v, which Outset's room doesn't have)
# v47, Dec 13 2026: the brewing pot (pot_body, pot_lid, pot_lid2, from the Ltubw object) gets its own group, pot,
# drawn with Ltubw's own textures like the lamp on the post; before, as pieces in no group, they went to outset and
# Outset's room has neither of their materials (huta, lambert5_v), so the cache build stopped (Dec 13 18:17 build log)
# v46, Dec 13 2026: Dragon Roost Cavern's moving lava for the pot: pieces drawn only with E3mYOGAN_v (its lava, which
# the cavern's rooms animate) go in the group lava, drawn with M_NewD2 room 11 (its oval pool, the
# smallest lava in the game's moving-lava rooms at 10 x 7 m) and its texture animation, like the
# Diamond Steppe stream (v43). The port's lava bubbles were no use there: they rise 13 to 27 m round their spot
# v45, Dec 12 2026: the windfall group gets "ignore_doors" (the port's new setting, same build): its wall pieces sunk into
# the wall beside the door TGDR:KNOB00D:7 were inside the game's door space (3 m round the door, 0.5 to 4.5 m up),
# so the game left the whole group out (Dec 12 16:05 game log); the doorway itself stays open. The report says so
# v44, Dec 10 2026: a mod may have 16 models (the port's limit, raised from 8 in the same build). Over it, the script
# writes no manifest.json (the port would refuse the whole mod: the dyer and every prop gone, Dec 10 20:35 game log)
# v43, Dec 10 2026: pieces cut from another room's export are found by their materials (KIT_BY_MATERIAL) and drawn
# with that room: Diamond Steppe's waterfall and stream (SC_Water_HS_v... materials, sea room 36) go in the group
# steppe_water, whatever their names (a name like Polygon1.001 used to put them in outset, a room without those
# materials). The room's texture animation of those materials comes along. No collision (Link passes through)
# v41, Dec 8 2026: the light on Link while the page is open comes from YOUR Sun light named LinkLight (its rotation:
# the way its light travels, its -Z; where it stands doesn't matter). Written to "appearance_spot" as "light": the
# direction from Link toward the light, in the game's axes. Without it the port's own (45 degrees to the camera's
# right, 40 up). Lines are cast from Link (feet, chest, head) toward the light through your scene and the first thing
# each hits is reported: that is what would shade his front once the shadows follow his light.
# v40, Dec 7 2026: places Link keeps out of on his way to LinkSpot ("avoid" in "appearance_spot"; build 18 ran him into
# the Fdai behind his spot). Every object whose name starts with NoLinkZone (your ring around the Fdai) is written as a
# circle Link's middle stays out of: its middle and its widest half-width seen from above (an Empty: its display size).
# Without a NoLinkZone, the island's things in KEEP_CLEAR within 5 m of LinkSpot are written instead, each its body
# (THING_BODY) plus Link's (LinkSize's radius, else LINK_BODY). The port walks him round them.
# v39, Dec 7 2026: Link's color picker mode. An Empty named LinkSpot (its origin on the floor where Link stands, its
# green Y arrow pointing the way he faces) and a Camera named LinkCamera (the shot while the page is open) are written to
# the dyer's entry as "appearance_spot": after her talk Link walks to the spot, turns that way, the camera glides from
# the game's camera to the shot, then the page opens. The camera looks along its view to the point nearest Link's chest
# (LINK_CHEST above the spot). Its lens is used too ("fovy": the vertical field of view at the Switch's 16:9, from the
# lens, sensor and sensor fit): the game draws the shot at that zoom and glides to it from its own. No LinkSpot: the
# page opens where Link stands, as before; LinkSpot without LinkCamera: the old close camera, from the spot.
# v38, Dec 6 2026: the folded clothes (vfuku) and the lamp (beso, its glass and the glass's night copy) looked shiny,
# like an item Link can pick up: their own textures were drawn with the game's object material. Now "background":
# true in their groups: kit_models.py draws each with one of Windfall's own background materials (lit as the island's
# ground, with the pieces' vertex colours) carrying the object's texture (or your painted one). The glow layer is as v37.
# v37, Dec 6 2026: the lamp's glass glows at night. v36's night copy with your painting was lit as an object, so the
# night darkened it (it looked like the day glass). Now a second copy of the glass, 2 mm further out, is drawn with
# Windfall's lit-window material (model3, which Windfall lights at night: GLOW_MODEL) and YOUR painting in place of
# that material's texture (kit_models.py's sidecar "kit_files"), so the glass shines where your painting is bright and
# the swirl stays darker. The painted copy stays under it. Without Windfall's window glows in the scene, as v36.
# v36, Dec 5 2026: (1) the lamp's glass lights up at night: a piece named Vbeso_ramp_glass (the glass faces separated
# from the lamp) is drawn by day as it is (group beso_glass, the Apzl textures), and at night a copy of it takes its
# place (group beso_glow) drawn with YOUR painted texture (GLASS_NIGHT_TEXTURE: a copy of the game's beso_light.0
# with the glass painted lit; kit_models.py's sidecar "files"). Without that file the glass stays as it is day and
# night. (Alec: game textures or his own, never generated ones.) (2) Port
# lights are on at night only unless the light's custom property "time" says day or always (LIGHT_TIME). (3) The
# dyer's yes/no is taken out again (Alec: the scene's pause felt worse than no question): her talks open the colour
# page straight away as before v35, her last lines put back, the dyer-ask scenes removed. (4) Collision of your own:
# any mesh whose name starts with "Blocker" (a cube scaled and placed where Link shouldn't go) is never drawn, and its
# faces are added to the outset model's collision (col_wood, or a custom property "surface" of stone or wood), so
# Link can't get behind the rope and the boards.
# v35, Dec 5 2026: (1) the lamp: Vbeso_ramp_model (from the game's Apzl archive) is a group of its own, "beso",
# drawn with that archive's textures. (2) The port light matches the game's own lamps (the Dec 5 game log: Windfall's
# lamps hold colour 600 400 120, power 120 to 168, flicker 250): a light left white in Blender gets that colour, any
# other Blender colour is used as before (x 255); LIGHT_POWER 165. (3) The dyer asks first: each of her talks that
# opens the colour page straight away gets a yes/no instead (a scene "dyer-ask-<time>": its last line becomes the
# question, Yes opens the page, No ends with ASK_NO_LINE). Done once; scenes already in the manifest are kept as they are.
# v34, Dec 5 2026: (1) Link can go into the water. The outset model gets collision of its own (a mesh "outset_col"):
# every piece's faces as before (the house wood as col_wood, the rest col_stone), but the water no longer as stone:
# deep water (WATER_SWIM_DEPTH or more over the floor under it) is col_water at its surface, so Link swims; shallow
# water is col_shallow laid on the floor under it, so Link wades with the water drawn over his legs. The other water
# layers (the rings, the dark under-surface) get no collision. (2) Lights: every Blender Point Light whose name starts
# with PortLight (up to 4) is written to the dyer's entry as a port light ("lights"): its colour from the light's
# colour, its power and flicker from custom properties "power" and "flicker" (defaults LIGHT_POWER, LIGHT_FLICKER),
# "time" day or night to keep it to that time. The report's first line is the script's version.
# v33, Dec 4 2026: the wooden planks Alec took from Windfall (polySurface4323.6124/.6125) went out as one flat square
# each, which the game draws from one side only: flat Windfall pieces now get a back side. Modifiers are also applied.
# v32, Dec 4 2026: the bowl (VktSD*) is a group of its own, "bowl", with the Ep archive's texture (in outset the
# cache build stopped: VktSD_v is not a material of Outset's room).
# v31, Dec 4 2026: the dyer's flame sits in the mini torch bowl (an object whose name starts with VktSD, or a lamp
# piece as before): at the Empty LampFlame1 if there is one, otherwise at the top middle of the bowl. The fire is
# the game's one size, so the flame keeps scale 1. Test rows off. Old files in assets\props are deleted.
# v30, Dec 4 2026: v29 had 21 objects in Windfall's room and the port refused the manifest (16 per room): 8 tests
# now, and the script stops with a message rather than write a manifest over the limit.
# v29, Dec 4 2026: a test row of the game's flame types (TEST_FLAME_VARIANTS) and the cafe lamp with the lanterns.
# v28, Dec 4 2026: a test row of the Poe's lantern (game:lantern-poe / lantern-poe-b), full size and lamp size.
# v26, Dec 4 2026: FLAME_KIND "game" again: the port now shrinks the fire of a game:flame placed below scale 1 (its
# effect is started at the game's own size, so the port scales it where it starts). Test flame row off.
# v25, Dec 4 2026: the flame row was all one size (the fire ignores the size it's given); one game:flame stays, for
# the port's probe of the fire's particle emitter.
# v23, Dec 4 2026: the test Lamp is off (its flame is the game:flame's fire); a test row of game:flame at scales 1,
# 0.5, 0.25 and 0.1 beside your lamp, always lit, to see whether the fire follows the size (port floor now 0.1).
# v22, Dec 4 2026: a test actor, the game's own Lamp (game:lamp) 0.8 m beside your lamp, to see its own small flame,
# light and moth (TEST_GAME_LAMP = False takes it out again).
# v21, Dec 4 2026: the lamp's moth (everything under the Empty l_ga) is exported with the lamp; the old skip by
# the names Polygon0 / Polygon0.002 is gone.
# v20, Dec 4 2026: Outset's water (SC_01_mizu... materials) within 5 m of the dyer is exported wherever it sits in
# the scene, with a "water:" line per piece in the report (the rings layer, SC_01_mizu_v, never reached the game).
# v19, Dec 4 2026: she faces the small cylinder in front of her (any other object named Cylinder...), never exported.
# A mesh in no group that isn't Windfall-only (Outset's single prefab, whatever its name) goes in the outset group.
# v18, Dec 3 2026 (late night): the blue water (SC_01_mizu) is back; the black band is Outset's shoreline shadow strip
# (SC_01_mizu_v_x_2_, Txa_umi_kage_01), now the one left out. The folded clothes' texture is set to 60%.
# v17, Dec 3 2026 (late): faces drawn with Outset's SC_01_mizu (an untextured surface the game colours black, under
# its sea water) are left out of every group: they were the dark border around the water. The folded clothes
# (vfuku) are lit as Windfall's ground is, not as an object (they glowed): "light" in the group's spec, written to
# its sidecar for kit_models.py.
# v16, Dec 3 2026 (night): props drawn only with Windfall's own materials that no group names (the Windfall wall
# and grass liner bits that replaced Outset's rock) go in their own group "windfall" (Windfall's room), allowed into
# Windfall's walls like the Outset pieces. Copies of Windfall's pieces left parented under its export count as props
# when they are in the "Dye Stand" collection.
# v15, Dec 3 2026 (evening): the lamp's flame is no longer the game's game:flame (far too big: the port takes it no
# smaller than 0.5). It is a small flame of our own, made by this script at LampFlame1 (FLAME_GLOW_SIZE), drawn with
# Windfall's own lit-window material (its "model3", lit as Windfall lights its windows at night) and there at night
# only. If the scene has no Windfall window glow, the game:flame stays as before. The report also lists Windfall's
# models and their materials, and each group's GLB data (second UV map, vertex colours).
# v14, Dec 3 2026: fixes v12/v13 stopping at the start (a count named "under" hid the function under()); flames
# no smaller than 0.5, the smallest the port accepts (0.25 made the game drop game:flame altogether).
# v13: the mod files now live in the repository folder (SwitchWakerHD\wwhd-mods).
# v12: adds the Lamp (one lamp, its flame scaled to it) and ignore_walls for outset. Run in Blender's Scripting tab with the scene open.
# It exports the prop groups, writes the texture sidecars, checks the scene against Windfall's villager routes
# and the island's things near the stall, measures the tiles against the grass, and updates manifest.json:
# the dyer's spot (from the Cylinder stand-in), the two lamp flames, and "ignore_villagers" on the groups that
# come into a villager route. Everything it finds goes to the report.
#
# ANCHOR is the point every prop group is exported relative to and placed at in manifest.json:
# game (3252.1, 447.2, -201336.4) in sea room 11. It stays put even when the dyer moves.
ANCHOR = Vector((32.5214, 13.3636, 4.4718))
BASE = r"D:\SwitchWaking\SwitchWakerHD\wwhd-mods"
EDIT = BASE + r"\link-appearance-edit"
OUT = EDIT + r"\assets\props"
MANIFEST = EDIT + r"\manifest.json"
REPORT = BASE + r"\dyer-props-report.txt"
COLLECTIONS = ("Collection", "Dye Stand")
ROOM_ROOT = "sea_room11"        # Windfall's own export: never exported, used as the ground for the checks
ROOM_GROUND = "sea_room11_col"   # Windfall's collision (the largest object whose name starts so): what the game checks against

# "names": exact object names; "prefixes": every mesh whose name starts with one of them.
# "archive": the group's textures come from that game object (sidecar <group>.glb.textures.json).
GROUPS = {
    "pfigure0": {"prefixes": ("hude", "palette", "pentate", "bin", "toryou", "nuno1")},
    "obshop1": {"prefixes": ("rope1", "sentakumono", "buhin")},
    # the folded clothes on the table; (v17) "light": 1, lit as Windfall's ground rather than as an object (they glowed);
    # (v18) still glowing: their texture also at 60% ("brightness"), a set value since their pieces have no shading
    # (v38) "background": drawn with Windfall's own background materials (not shiny); "light"/"brightness" only matter
    # if the room has no fitting background material
    "vfuku": {"names": ("Polygon0.001",), "archive": "Vfuku", "light": 1, "brightness": 0.6, "background": True},
    # (Dec 2 night layout) the house wood, rock and water cut from Outset's export (A_ materials): Outset's room.
    # ie.1597 lies 175 m away, outside Windfall's square (a stray piece): left out, it would take the group with it
    "outset": {"prefixes": ("ie.", "iwa.", "Polygon1.", "Polygon4.", "Polygon7."),
               "exclude": ("ie.1597",), "kit": ("sea", 44)},
    # the Lamp Empty's pieces under lamp_00 (lamp, lamp.004 ... lamp.010), drawn with the Lamp object's own textures
    # (v21) and the moth under the Empty l_ga, now exported with it ("parents": every mesh under that Empty)
    "lamp": {"prefixes": ("lamp",), "parents": ("l_ga",), "archive": "Lamp"},
    # (v32) the mini torch bowl, cut from the top of the Ep torch: drawn with the Ep object's own texture (VktSD_v)
    "bowl": {"prefixes": ("VktSD",), "archive": "Ep"},
    # (v35) the lamp on the stand's post: the game's Vbeso_ramp_model, drawn with the Apzl object's own textures
    "beso": {"prefixes": ("Vbeso_ramp_model",), "archive": "Apzl", "background": True},
    # (v36) the lamp's glass, separated from it in Blender: dark by day (the Apzl texture); at night the script's lit
    # copy (beso_glow) takes its place
    "beso_glass": {"prefixes": ("Vbeso_ramp_glass",), "archive": "Apzl", "background": True},
    # (v47) the brewing pot by the dyer (the lava inside it is the lava group): the Ltubw object's own textures
    "pot": {"prefixes": ("pot",), "names": ("Polygon0.003", "Ituhu", "moefuta"), "archive": "Ltubw", "background": True},
}
# (v44) the port's limit on a mod's models (story_world_manifest.h parse_models); more and the whole mod is refused
MAX_MODELS = 16
# groups that may sit into Windfall's walls on purpose (the Outset pieces stay clipped into the wall behind them)
IGNORE_WALLS = {"outset"}
# (v45) groups allowed beside the island's doors: the game leaves their doors out of the placement check (the windfall
# group, added when it is made; its pieces sit in the wall next to a doorway, not in it)
IGNORE_DOORS = set()
# (v43) pieces cut from another room's export, found by their materials: a mesh whose every material starts with one
# of these goes in that group, drawn with that room (its materials, textures and texture animation), whatever its
# name and whichever group its name would have put it in. Dec 10: Diamond Steppe's waterfall and stream (sea room 36)
KIT_BY_MATERIAL = {
    "SC_Water_HS_v": ("steppe_water", ("sea", 36)),
    # (v46) Dec 13: Dragon Roost Cavern's lava (moving in M_NewD2 rooms 2, 7, 8, 10 to 13 and 15), for the pot
    "E3mYOGAN_v": ("lava", ("M_NewD2", 11)),  # its 10 x 7 m oval pool, the cavern's smallest, scaled down
}
# meshes that are never exported: the dyer stand-in (and every Cylinder, v19) and a stray Outset piece far away
LEFT_OUT = {"Cylinder", "ie.1597"}
# which lamp each flame belongs to; an Empty named LampFlame1 / LampFlame2 sets the flame's spot exactly,
# otherwise the flame goes to the middle of the lamp's box
# (the flame is the game's own game:flame, at night only; its scale follows the lamp's size)
FLAMES = {"dyer-lamp-flame-1": ("lamp", "LampFlame1")}
# (v31) what the flame sits in: the first object whose name starts with one of these (the mini torch bowl first)
FLAME_HOLDER_PREFIXES = ("VktSD", "lamp")
FLAME_SCALE_RANGE = (0.1, 1.0)   # what volcanic.recipe.json allows (v23: the port's floor lowered from 0.5 to 0.1)
# (v15) the flame of our own: "glow" (a small flame drawn with Windfall's lit-window material, night only) or "game"
# (the game's game:flame, as v14). Its width and height in metres (Blender units); its foot is at LampFlame1.
FLAME_KIND = "game"   # (v26) the game's own fire again, now shrunk by the port to the lamp's size (it lights too)
# (v22) a test, for one look: the game's own Lamp (game:lamp) placed this far beside your lamp (Blender x, y, z
# metres), always there. It burns its own small flame and lights a point light; the game draws it at its own size
TEST_GAME_LAMP = False   # (v23) seen Dec 4: its flame is the same fire as the game:flame
# (v23) a test, for one look: the game's flame (game:flame) at these sizes in a row beside your lamp, always lit (day
# too), to see whether its fire shrinks with the size it's given. () takes them out
TEST_FLAME_SCALES = ()   # (v25) the Dec 4 test: all four the same size, the game ignores it; one stays for the
                              # port's emitter probe ([effects] lines in the game log)
TEST_FLAME_SPACING = 0.6   # metres between them, along Blender x
# (v28) a test: the Poe's lantern (catalogue ids lantern-poe / lantern-poe-b: the game's name for it guessed as
# "Kantera" / "kantera"), each at full size and at the lamp's size, in a row on the other side of your lamp, always there
# (v30) the port allows 16 objects per room and the shop uses 8: 8 test objects at most
TEST_LANTERNS = ()   # (v31) off; v30 Dec 4: the lantern burns the same fire, the cafe lamp gives no light
# (v29) a test: the game's flame (bonbori) with each low byte the game itself uses in its stages (stage-lights.txt),
# always lit, 4 to a row beside your lamp (rows 0.8 m apart): C2 sits with the wall lamps in Obshop and Pnezumi
TEST_FLAME_VARIANTS = ()   # (v31) off; v30 Dec 4: every variant burns the same fire
TEST_GAME_LAMP_OFFSET = (0.8, 0.0, 0.0)
FLAME_GLOW_SIZE = (0.04, 0.10)
FLAME_GLOW_OBJECT = "dyer_flame_glow"   # made by the script for the export, removed again afterwards
GLASS_GLOW_OBJECT = "beso_glass_glow"   # (v36) the lamp glass's lit copy, made for the export, removed afterwards
GLASS_SHINE_OBJECT = "beso_glass_shine"   # (v37) its glowing copy (Windfall's lit-window material), made and removed the same way
GLASS_SHINE_OFFSET = 0.002   # (v37) metres the glowing copy sits outside the glass (away from its middle), so the two never flicker
# (v36) your painting of the lamp's texture with its glass lit: the game's beso_light.0 (256 x 256, the frame on the
# left half, the glass on the right), the glass painted as it should look at night. Kept on the PC only
GLASS_NIGHT_TEXTURE = BASE + r"\dyer-textures\beso_light_night.png"
# (v49) your painting of the same texture with the glass unlit, for the day (and for the night too without the night one)
GLASS_DAY_TEXTURE = BASE + r"\dyer-textures\beso_light_day.png"
GLASS_MATERIAL = "Vbeso_light_v"
GLASS_PREFIX = "Vbeso_ramp_glass"
# (v36) invisible collision placed by hand: meshes whose name starts with this, added to the outset model's collision
BLOCKER_PREFIX = "Blocker"
BLOCKER_SURFACES = {"wood": "col_wood", "stone": "col_stone"}
GLOW_MODEL = "model3"                    # Windfall's model of window glows (kit_materials.py: model3, "window glows")
DYER_STAND_IN = "Cylinder"
# (v19) she faces the small cylinder in front of her: any other object whose name starts with "Cylinder" (the
# smallest, if there are several). Never exported. Without it she faces the rug's front, as before
FACE_TARGET_PREFIX = "Cylinder"
# she faces the rug's front: the side of the rug opposite the one Blender's Front view looks at. Set on Dec 2 at
# night from the game: with the rug at 103.8 degrees she faced 13.8 and was to turn a quarter to her right (a right
# turn takes the game's angle down), so 283.8 (it was -90 before, from the screenshot with the rug at 41)
RUG = "nuno1.001"
RUG_FRONT_OFFSET = -180
OWN_TEXTURE_LIMIT = (4096, 8192)   # vertices, triangles of a group drawn with an object's own textures

# Windfall's villager routes that come within 8 m of the stall (from windfall-routes.glb: the middle of each
# ribbon), Blender metres. RPAT:1 may be a loop: its last point is 3.1 m from its first, so that closing stretch
# is checked as well, under its own name.
ROUTES = {
    "RPAT:1": [(29.8764, 11.8919, 4.7344), (26.5937, 8.9472, 4.7343), (23.6175, 5.0923, 4.4920), (21.3545, 1.3186, 4.3925), (16.7986, -2.0230, 4.2998), (11.6869, -6.5917, 1.1727), (5.1415, -10.2186, 1.1723), (1.3819, -9.3444, 1.1721), (-2.7100, -5.6195, 1.2755), (-5.6971, -2.6486, 4.3108), (-11.2926, 2.8478, 6.2428), (-19.2598, 15.2719, 7.4613), (-18.3305, 16.6347, 7.6890), (-15.8732, 16.0073, 7.9681), (-12.6046, 9.8116, 11.1032), (-10.6070, 10.6337, 10.9352), (-7.9273, 13.9600, 10.7124), (-6.4276, 16.4747, 10.6898), (-3.3049, 16.4450, 10.6703), (3.7829, 10.1378, 10.6813), (8.8854, 8.3745, 10.6814), (13.0282, 11.8075, 9.7180), (17.0274, 19.0989, 7.8712), (18.6452, 22.8505, 6.9794), (19.0901, 30.1434, 6.9803), (20.9777, 32.5492, 6.9797), (22.6704, 34.6733, 6.9793), (21.5983, 36.4094, 6.9789), (18.3867, 39.4628, 6.9785), (16.2075, 41.9064, 6.9786), (14.7740, 43.1389, 6.9787), (13.1972, 44.5355, 6.9789), (8.7705, 48.0194, 6.9790), (13.1965, 44.5689, 6.9795), (14.7365, 43.1641, 6.9775), (16.2043, 41.8367, 6.9771), (18.4341, 39.4781, 6.9766), (21.5595, 36.4030, 6.9694), (22.6532, 34.7081, 6.9644), (20.9842, 32.5734, 6.9598), (20.3692, 28.4067, 6.9594), (23.7179, 22.2672, 6.9583), (23.7063, 19.2845, 5.7322), (25.4431, 15.5627, 4.7336), (26.9642, 13.0866, 4.7342)],
    "RPAT:1 closing stretch (only if it is a loop)": [(26.9642, 13.0866, 4.7342), (29.8764, 11.8919, 4.7344)],
    "RPAT:8": [(18.7408, -2.5373, 2.0211), (24.2031, 5.5102, 4.3980), (26.4176, 9.6906, 4.5042), (25.4267, 14.7319, 4.5040), (23.5063, 23.3489, 6.7308), (20.1455, 28.8703, 6.7310), (10.6622, 36.3223, 6.7491), (1.3371, 34.3211, 7.4977), (-1.7857, 29.7048, 8.4579), (-3.0507, 17.9038, 10.4489), (-10.5530, 10.4253, 10.4655), (-12.6991, 9.6900, 10.6876), (-16.4311, 15.7200, 7.5602), (-18.4089, 19.0208, 8.1022), (-20.2097, 18.1342, 7.9679), (-18.4993, 14.2717, 7.4605), (-11.0184, 2.6731, 5.2501), (-5.9147, -3.7603, 3.2969), (-1.1446, -8.6253, 1.4788), (5.5810, -10.1475, 0.9422)],
    "RPAT:9": [(-8.9578, -15.4194, 1.4044), (-13.9002, -18.9483, 3.3703), (-15.6722, -22.9723, 3.6118), (-19.8545, -25.0439, 3.8895), (-21.4420, -22.4897, 4.2226), (-23.9735, -22.4594, 4.7525), (-25.1618, -19.2933, 5.0655), (-17.7272, -13.4042, 4.1820), (-11.5570, -9.2389, 3.2518), (-2.8630, -7.5456, 2.9306), (1.4031, -9.3150, 1.5573), (6.6851, -9.2123, 1.1422), (13.5147, -6.9284, 1.1429), (18.5860, -2.4108, 2.2456), (23.2335, 4.0589, 4.0505), (26.1495, 10.6872, 4.7047), (23.3883, 23.8888, 6.9305), (20.2391, 29.5573, 6.9302), (10.8368, 37.1753, 6.9491), (0.9164, 35.0091, 6.9479), (-2.3706, 29.8402, 10.1538), (-3.5310, 17.9664, 10.6433), (-7.6086, 14.4631, 10.6559), (-10.7024, 10.6097, 10.6682), (-12.7068, 9.8284, 10.7689), (-16.4560, 15.5916, 7.7536), (-18.4292, 18.9228, 8.2280), (-20.1764, 18.0164, 8.0696), (-18.6488, 14.0258, 7.6336), (-15.0710, 7.1066, 6.4330), (-10.6252, 2.2355, 5.0731), (-5.9364, -4.0856, 3.4447), (-0.1930, -11.7183, 1.2326), (-2.3341, -15.5955, 1.1419)],
    "RPAT:35": [(-7.5424, 19.1500, 10.8725), (-5.2521, 20.5028, 10.8660), (-3.5610, 24.1730, 10.8579), (-3.4684, 30.1327, 8.8694), (0.3968, 36.4780, 7.1527), (7.5187, 38.8913, 7.1538), (12.4191, 37.3947, 7.1551), (21.1623, 29.5206, 7.1466), (24.1995, 23.2484, 5.8351), (27.0487, 10.4648, 4.9089), (23.2808, 2.9283, 4.9094), (18.0514, -3.9236, 4.2095), (11.9172, -7.5347, 1.3475), (8.2385, -10.4184, 1.3470), (7.4857, -12.5603, 1.3471), (7.6631, -13.4317, 1.3473), (8.0838, -13.8730, 1.3477)],
    "RPAT:36": [(-12.7462, 9.8883, 10.4894), (-16.1839, 15.6713, 7.4196), (-17.9663, 15.8058, 7.7930), (-18.8290, 14.3191, 7.5128), (-13.8066, 6.5752, 6.4454), (-6.4826, -1.2880, 4.2831), (4.3414, -8.7308, 1.3767), (8.3900, -7.9367, 1.3771), (16.1985, -3.5275, 1.6268), (20.4633, 2.8956, 3.8153), (24.3303, 10.7769, 4.9386), (22.8400, 22.0041, 7.1838), (21.6547, 23.9561, 7.1728), (20.2703, 24.3741, 7.1778), (19.1009, 23.6869, 7.1849), (12.9675, 11.4716, 10.2516), (10.6531, 9.8977, 10.8019), (8.1784, 10.6373, 10.8118), (6.5835, 12.8006, 10.8280), (3.6545, 13.6956, 10.8521), (0.6926, 14.0931, 10.8865), (-4.4548, 13.8363, 10.8876), (-8.4780, 12.8039, 10.8911), (-10.6243, 10.5089, 10.9000)],
}
# the game's rule (story_world_placement.cpp): a route keeps 60 units to each side clear plus 50 clearance (1.10 m),
# from 30 above the route (ground flush with it is fine) up to a villager's 300 plus 50 (3.50 m)
ROUTE_REACH, ROUTE_LOW, ROUTE_HIGH = 1.10, 0.30, 3.50
NEAR_MISS = 0.25   # a group this close to a route's reach still gets ignore_villagers
# the island's things near the stall that props must keep clear of: (reach, height above its floor), metres
KEEP_CLEAR = {
    "Fdai FFFFFF08": (1.10, 3.00),            # a small prop of the island (60 + 50 clearance, 250 + 50 high)
    "KNOB00D 007FF0FF.001": (3.00, 5.00),     # a door (250 + 50, 450 + 50 high)
    "KNOB00D 002FF0FF.004": (3.00, 5.00),
}
FLUSH = 0.30   # ground at most 30 units above the island's ground counts as flush
# groups that always get ignore_villagers: the lamps hang 3.2 m over the villager Kk1, who stands in one of the
# island's story layers and so isn't in the scene (Dec 2 log: "a villager of the island ... ACT5:Kk1:1")
ALWAYS_IGNORE_VILLAGERS = {"lamp": "the villager Kk1 under the stall, who isn't in the scene",
                           "bowl": "the villager Kk1 under the stall, who isn't in the scene",
                           "flame": "the villager Kk1 under the stall, who isn't in the scene"}
# groups there at night only
NIGHT_ONLY = {"flame", "beso_glow"}
# (v36) groups there by day only (beso_glass, while its lit copy takes its place at night)
DAY_ONLY = set()
# faces drawn with these materials are left out of every group. (v18) SC_01_mizu_v_x_2_: Outset's shoreline shadow
# strip (texture Txa_umi_kage_01, "sea shadow"), the black band around the vat's water. (v17 left out SC_01_mizu
# instead: that was the blue water itself, so it is back)
LEAVE_OUT_MATERIALS = {"SC_01_mizu_v_x_2_"}
# (v34) groups that get collision of their own (a "<group>_col" mesh in the GLB) instead of the game taking every
# drawn face as stone: their water lets Link in
COLLISION_GROUPS = {"outset"}
# the water material Link goes into (the blue surface); the other water materials (rings, the dark under-surface)
# get no collision. If no piece has it, the water material with the most area is used
WATER_SURFACE = "SC_01_mizu"
# water at least this deep over the floor under it (metres) is swum in (col_water at its surface); shallower water is
# waded through (col_shallow on its floor). The game's own swimming needs about 2 m (docs/world-objects.md "Water")
WATER_SWIM_DEPTH = 1.5
SHALLOW_LIFT = 0.01   # col_shallow lies this far above the floor under the water (metres)
# a piece's faces whose material name has one of these parts are wood (col_wood); everything else is col_stone
WOOD_PARTS = ("_ie_", "iehasira", "hasira", "_ita", "taru", "hako", "wood", "ki_")
# (v34) port lights: Blender Point Lights whose name starts with this, written to the dyer's entry (at most 4)
LIGHT_PREFIX = "PortLight"
LIGHT_POWER = 165.0     # the light's reach (the game's own unit; Windfall's lamps settle at 120 to 168, Dec 5 game log)
# (v35) a light left white in Blender gets the game's own lamp colour (Windfall's lamps: 600 400 120, above 255 is brighter)
# (v49) now the colour of the lamp's lit glass: 600 510 90 (hue 49, a little more saturated than the game's 600 400 120,
# hue 35)
LIGHT_GAME_COLOUR = (600, 510, 90)
# (v36) v35's yes/no taken out: a question v35 put in place of her own last line, and that line, to put it back
ASK_REPLACED = {"So... shall we pick today's look?": "So... what's today's look?"}
LIGHT_FLICKER = 250.0   # how much the game makes it flicker (0: steady)
# (v36) when a port light is on unless the light has a custom property "time" (day, night or always): night, as a lamp
LIGHT_TIME = "night"
# (v20) Outset's water materials, and how near the dyer (metres) a piece with one is always exported
WATER_PREFIX = "SC_01_mizu"
WATER_REACH = 5.0
# (v16) pieces drawn only with Windfall's own materials and in no group above (Windfall wall and grass liner bits)
# go in this group, drawn with Windfall's room; a piece a prefix put in another kit room's group moves here too
WINDFALL_GROUP = "windfall"
LINK_SPOT = "LinkSpot"      # (v39) Link's color picker mode: where he stands (an Empty) and the shot (a Camera)
LINK_CAMERA = "LinkCamera"
LINK_LIGHT = "LinkLight"    # (v41) a Sun light: the light on Link while the page is open
LINK_CHEST = 0.44           # metres above the spot the camera's aim is measured at
NO_LINK_ZONE = "NoLinkZone"  # (v40) objects named so (and .001 ...): circles Link's middle stays out of on his way
LINK_SIZE = "LinkSize"      # (v40) its radius is Link's body, for the island's things below
LINK_BODY = 0.35            # Link's body radius without a LinkSize (metres, an estimate)
THING_BODY = {"Fdai FFFFFF08": 0.60}  # (v40) the island's things' own radius (metres), for when there's no NoLinkZone
AVOID_NEAR = 5.0            # island things this near LinkSpot are written (metres)
STAND_COLLECTION = "Dye Stand"


def game(v):
    return (round(v.x * 100, 1), round(v.z * 100, 1), round(-200000 - v.y * 100, 1))


def under(o, name):
    p = o.parent
    while p:
        if p.name == name:
            return True
        p = p.parent
    return False


def in_room(o):
    p = o.parent
    while p:
        if p.name.startswith(ROOM_ROOT):
            return True
        p = p.parent
    return False


def candidates():
    """the scene's props: meshes in COLLECTIONS outside Windfall's own export, and (v16) copies of Windfall's pieces
    still parented under its export but put in the "Dye Stand" collection (when the export itself isn't in it)"""
    root = next((o for o in bpy.data.objects if o.name.startswith(ROOM_ROOT) and o.parent is None), None)
    root_in_stand = root is not None and any(c.name == STAND_COLLECTION for c in root.users_collection)
    return [o for o in bpy.data.objects if o.type == "MESH" and not o.name.startswith(BLOCKER_PREFIX)
            and any(c.name in COLLECTIONS for c in o.users_collection)
            and (not in_room(o) or (not root_in_stand and not o.name.startswith(ROOM_GROUND)
                                    and any(c.name == STAND_COLLECTION for c in o.users_collection)))]


def in_stand(o):
    """(v16) a copy of Windfall's pieces put in the "Dye Stand" collection: a prop, not part of Windfall's export"""
    return any(c.name == STAND_COLLECTION for c in o.users_collection)


def material_names(o):
    return {plain(s.material.name) for s in o.material_slots if s.material}


def world_triangles(o, depsgraph):
    ev = o.evaluated_get(depsgraph)
    me = ev.to_mesh()
    me.calc_loop_triangles()
    m = o.matrix_world
    verts = [m @ v.co for v in me.vertices]
    tris = [tuple(t.vertices) for t in me.loop_triangles]
    ev.to_mesh_clear()
    return verts, tris


def glb_counts(path):
    with open(path, "rb") as f:
        data = f.read()
    length = struct.unpack_from("<I", data, 12)[0]
    j = json.loads(data[20:20 + length])
    verts = tris = prims = 0
    doubled = set()
    materials = j.get("materials", [])
    attributes = {}
    collision = {}
    for mesh in j.get("meshes", []):
        if mesh.get("name", "").endswith("_col"):
            # (v34) the collision mesh: not drawn, counted on its own (triangles per col_ material)
            for p in mesh["primitives"]:
                name = materials[p["material"]].get("name", "?") if "material" in p else "?"
                t = j["accessors"][p["indices"]]["count"] // 3 if "indices" in p else j["accessors"][p["attributes"]["POSITION"]]["count"] // 3
                collision[name] = collision.get(name, 0) + t
            continue
        for p in mesh["primitives"]:
            prims += 1
            for a in p["attributes"]:
                attributes[a] = attributes.get(a, 0) + 1
            n = j["accessors"][p["attributes"]["POSITION"]]["count"]
            t = j["accessors"][p["indices"]]["count"] // 3 if "indices" in p else n // 3
            two = "material" in p and materials[p["material"]].get("doubleSided", False)
            if two:
                doubled.add(materials[p["material"]].get("name", "?"))
            verts += n * (2 if two else 1)
            tris += t * (2 if two else 1)
    glb_counts.attributes = attributes
    glb_counts.collision = collision
    return verts, tris, sorted(doubled), prims


def plain(name):
    """a name without Blender's copy suffix (.001)"""
    return re.sub(r"\.\d{3}$", "", name or "")


def room_model_of(o):
    """the model node of Windfall's export an object hangs under ("model", "model1", "model3" ...), or None"""
    last, p = None, o.parent
    while p:
        if p.name.startswith(ROOM_ROOT):
            return plain(last.name) if last else None
        last, p = p, p.parent
    return None


def windfall_materials():
    """{Windfall model: {material: faces}} of the objects of Windfall's own export in the scene"""
    out = {}
    for o in bpy.data.objects:
        if o.type != "MESH" or not in_room(o) or o.name.startswith(ROOM_GROUND) or in_stand(o):
            continue
        model = room_model_of(o) or "?"
        slots = [s.material for s in o.material_slots]
        for poly in o.data.polygons:
            m = slots[poly.material_index] if poly.material_index < len(slots) else None
            if m is not None:
                d = out.setdefault(model, {})
                d[plain(m.name)] = d.get(plain(m.name), 0) + 1
    return out


def uv_bounds(material):
    """(u min, v min, u max, v max) of the UVs Windfall's own pieces give that material, or None"""
    lo, hi = [1e9, 1e9], [-1e9, -1e9]
    for o in bpy.data.objects:
        if o.type != "MESH" or not in_room(o) or not o.data.uv_layers or in_stand(o):
            continue
        slots = [plain(s.material.name) if s.material else "" for s in o.material_slots]
        uv = (o.data.uv_layers.active or o.data.uv_layers[0]).data
        for poly in o.data.polygons:
            if poly.material_index < len(slots) and slots[poly.material_index] == material:
                for li in poly.loop_indices:
                    u, v = uv[li].uv
                    lo = [min(lo[0], u), min(lo[1], v)]
                    hi = [max(hi[0], u), max(hi[1], v)]
    return (lo[0], lo[1], hi[0], hi[1]) if lo[0] <= hi[0] else None


def make_glow_flame(spot, material_name, bounds):
    """the flame of our own: three crossed teardrops (each face twice, one per side) of FLAME_GLOW_SIZE with its foot
    at `spot`, its UVs in the middle half of the window glow's own UV range, drawn with a texture-free material of the
    window glow's name (the game draws its own texture), in the "Dye Stand" collection for the export"""
    w, h = FLAME_GLOW_SIZE
    r = w / 2
    outline = [(0.0, h), (-r * 0.75, r + (h - r) * 0.40), (-r, r), (-r * 0.707, r - r * 0.707), (0.0, 0.0),
               (r * 0.707, r - r * 0.707), (r, r), (r * 0.75, r + (h - r) * 0.40)]
    centre = (0.0, r * 1.1)
    u0, v0, u1, v1 = bounds
    du, dv = (u1 - u0), (v1 - v0)
    uv_of = lambda x, z: (u0 + du * (0.25 + 0.5 * (x / w + 0.5)), v0 + dv * (0.25 + 0.5 * (z / h)))
    bm = bmesh.new()
    uv_layer = bm.loops.layers.uv.new("UVMap")
    for k in range(3):
        a = math.radians(60 * k)
        ca, sa = math.cos(a), math.sin(a)
        for side in (1, -1):
            pts = [centre] + outline
            verts = [bm.verts.new((spot.x + x * ca, spot.y + x * sa, spot.z + z)) for x, z in pts]
            for i in range(len(outline)):
                tri = [verts[0], verts[1 + i], verts[1 + (i + 1) % len(outline)]]
                if side < 0:
                    tri.reverse()
                f = bm.faces.new(tri)
                for loop, v in zip(f.loops, tri):
                    x, z = pts[verts.index(v)]
                    loop[uv_layer].uv = uv_of(x, z)
    me = bpy.data.meshes.new(FLAME_GLOW_OBJECT)
    bm.to_mesh(me)
    bm.free()
    mat = bpy.data.materials.new(material_name)   # Blender names it <name>.001: the kit model ignores the suffix
    me.materials.append(mat)
    ob = bpy.data.objects.new(FLAME_GLOW_OBJECT, me)
    coll = bpy.data.collections.get("Dye Stand") or bpy.data.collections.get("Collection") or bpy.context.scene.collection
    coll.objects.link(ob)
    return ob, mat


def remove_glow_flame():
    ob = bpy.data.objects.get(FLAME_GLOW_OBJECT)
    if ob:
        me = ob.data
        mats = [m for m in me.materials if m]
        bpy.data.objects.remove(ob, do_unlink=True)
        if me.users == 0:
            bpy.data.meshes.remove(me)
        for m in mats:
            if m.users == 0:
                bpy.data.materials.remove(m)


def make_glass_glow(glass):
    """(v36) the lamp glass's lit copy: one object per glass piece, sharing its mesh (same faces, materials and UVs) at
    the same place, in the Dye Stand collection, named beso_glass_glow, beso_glass_glow.1 ..."""
    coll = bpy.data.collections.get("Dye Stand") or bpy.data.collections.get("Collection") or bpy.context.scene.collection
    made = []
    for i, o in enumerate(glass):
        ob = bpy.data.objects.new(GLASS_GLOW_OBJECT if i == 0 else "%s.%d" % (GLASS_GLOW_OBJECT, i), o.data)
        ob.matrix_world = o.matrix_world.copy()
        coll.objects.link(ob)
        made.append(ob)
    return made


def make_glass_shine(glass, material_name):
    """(v37) the lamp glass's glowing copy: every glass piece's faces in world space, each point moved
    GLASS_SHINE_OFFSET away from the middle of all the glass, the same UVs, each face twice (one per side), every face
    drawn with a texture-free material
    of the window glow's name (the kit model draws it with Windfall's material and your picture), one object named
    beso_glass_shine in the Dye Stand collection"""
    corners = [o.matrix_world @ Vector(c) for o in glass for c in o.bound_box]
    middle = Vector((sum(c.x for c in corners) / len(corners), sum(c.y for c in corners) / len(corners),
                     sum(c.z for c in corners) / len(corners)))
    bm = bmesh.new()
    for o in glass:
        part = bmesh.new()
        part.from_mesh(o.data)
        for v in part.verts:
            v.co = o.matrix_world @ v.co
        tmp = bpy.data.meshes.new(GLASS_SHINE_OBJECT + "_part")
        part.to_mesh(tmp)
        part.free()
        bm.from_mesh(tmp)
        bpy.data.meshes.remove(tmp)
    for v in bm.verts:
        away = v.co - middle
        if away.length > 1e-6:
            v.co = v.co + away.normalized() * GLASS_SHINE_OFFSET
    # each face twice, one per side (the window material is drawn from its front only, as the glow flame's faces are)
    back = bmesh.ops.duplicate(bm, geom=list(bm.faces))
    bmesh.ops.reverse_faces(bm, faces=[g for g in back["geom"] if isinstance(g, bmesh.types.BMFace)])
    for f in bm.faces:
        f.material_index = 0
    me = bpy.data.meshes.new(GLASS_SHINE_OBJECT)
    bm.to_mesh(me)
    bm.free()
    mat = bpy.data.materials.new(material_name)   # Blender may name it <name>.001: the kit model ignores the suffix
    me.materials.append(mat)
    ob = bpy.data.objects.new(GLASS_SHINE_OBJECT, me)
    coll = bpy.data.collections.get("Dye Stand") or bpy.data.collections.get("Collection") or bpy.context.scene.collection
    coll.objects.link(ob)
    return ob


def remove_glass_glow():
    """the lit copies (their meshes are the glass pieces' own and stay) and (v37) the glowing copy with its mesh and
    material"""
    for ob in [o for o in bpy.data.objects if o.name.startswith(GLASS_GLOW_OBJECT)]:
        bpy.data.objects.remove(ob, do_unlink=True)
    for ob in [o for o in bpy.data.objects if o.name.startswith(GLASS_SHINE_OBJECT)]:
        me = ob.data
        mats = [m for m in me.materials if m]
        bpy.data.objects.remove(ob, do_unlink=True)
        if me.users == 0:
            bpy.data.meshes.remove(me)
        for m in mats:
            if m.users == 0:
                bpy.data.materials.remove(m)


def collision_material(name):
    """(v34) the col_ material of that name, made if the file has none (returns it and whether it was made)"""
    m = bpy.data.materials.get(name)
    if m is not None:
        return m, False
    return bpy.data.materials.new(name), True


def build_collision(group, copies, origin, room_tree):
    """(v34) the group's collision as one mesh object "<group>_col" (anchor-relative, like the copies): every face as
    col_wood or col_stone, except water. The water surface (WATER_SURFACE) becomes col_water at its level when it is
    WATER_SWIM_DEPTH or more over the floor under it (Link swims), else col_shallow laid on that floor (Link wades);
    the floor is the highest of Windfall's ground and the group's own faces under it. Returns (object, made materials)"""
    solid = {"col_stone": [], "col_wood": []}
    water = {}
    surfaces = {}
    for c in copies:
        me = c.data
        me.calc_loop_triangles()
        slots = [plain(sl.material.name) if sl.material else "" for sl in c.material_slots]
        for lt in me.loop_triangles:
            mat = slots[lt.material_index] if lt.material_index < len(slots) else ""
            pts = [me.vertices[i].co.copy() for i in lt.vertices]
            if mat.startswith(WATER_PREFIX):
                water.setdefault(mat, []).append(pts)
                continue
            low = "_" + mat.lower() + "_"
            kind = "col_wood" if any(w in low for w in WOOD_PARTS) else "col_stone"
            solid[kind].append(pts)
            surfaces.setdefault(mat or "(no material)", kind)
    for mat, kind in sorted(surfaces.items()):
        say("    collision: %s faces are %s" % (mat, kind))
    pick = WATER_SURFACE if WATER_SURFACE in water else None
    if pick is None and water:
        def area_of(tris):
            return sum(((b - a).cross(cc - a)).length / 2 for a, b, cc in tris)
        pick = max(sorted(water), key=lambda m: area_of(water[m]))
    for mat in sorted(water):
        if mat != pick:
            say("    collision: %s (water, %d faces): no collision (only %s is the water Link goes into)" % (mat, len(water[mat]), pick))
    # the floor under the water: Windfall's ground and the group's own solid faces
    flat = [t for k in solid.values() for t in k]
    own_tree = None
    if flat:
        vs, fs = [], []
        for t in flat:
            fs.append((len(vs), len(vs) + 1, len(vs) + 2))
            vs.extend(v + ANCHOR for v in t)
        own_tree = BVHTree.FromPolygons(vs, fs)

    def floor_under(p):
        best = None
        start = Vector((p.x, p.y, p.z - 0.005))
        for tr in (room_tree, own_tree):
            if tr is None:
                continue
            hit = tr.ray_cast(start, Vector((0, 0, -1)), 50)
            if hit[0] is not None and (best is None or hit[0].z > best):
                best = hit[0].z
        return best

    wet = []
    kind = None
    if pick:
        tris = water[pick]
        depths, missing = [], 0
        for t in tris:
            for v in t:
                f = floor_under(v + ANCHOR)
                if f is None:
                    missing += 1
                else:
                    depths.append(v.z + ANCHOR.z - f)
        deepest = max(depths) if depths else 0.0
        kind = "col_water" if deepest >= WATER_SWIM_DEPTH else "col_shallow"
        say("    water: %s, %d faces, %.0f to %.0f cm deep over the floor under it%s" % (
            pick, len(tris), (min(depths) if depths else 0) * 100, deepest * 100,
            "; NO FLOOR found under %d point(s)" % missing if missing else ""))
        if kind == "col_water":
            say("    water: %s (%.0f cm or deeper): col_water at its surface, Link swims in it" % (pick, WATER_SWIM_DEPTH * 100))
            for t in tris:
                wet.append(list(t))
        else:
            say("    water: under %.0f cm: col_shallow laid %.0f cm over the floor under it, Link wades through it" % (WATER_SWIM_DEPTH * 100, SHALLOW_LIFT * 100))
            for t in tris:
                laid = []
                for v in t:
                    f = floor_under(v + ANCHOR)
                    z = (f - ANCHOR.z + SHALLOW_LIFT) if f is not None else v.z - 0.3
                    laid.append(Vector((v.x, v.y, z)))
                wet.append(laid)
        # ground faces face up
        for t in wet:
            if (t[1] - t[0]).cross(t[2] - t[0]).z < 0:
                t[1], t[2] = t[2], t[1]
    elif water:
        say("    water: none of the water materials is in the group")
    # (v36) the blockers placed by hand (never drawn): their faces as they sit in the scene, modifiers left out
    for o in sorted((o for o in bpy.data.objects if o.type == "MESH" and o.name.startswith(BLOCKER_PREFIX)), key=lambda o: o.name):
        surface = str(o.get("surface", "wood")).strip().lower() if hasattr(o, "get") else "wood"
        kind_b = BLOCKER_SURFACES.get(surface, "col_wood")
        bme = o.data
        bme.calc_loop_triangles()
        n = 0
        for lt in bme.loop_triangles:
            solid[kind_b].append([o.matrix_world @ bme.vertices[i].co - ANCHOR for i in lt.vertices])
            n += 1
        say("    collision: %s, placed by hand: %d triangles of %s" % (o.name, n, kind_b))
    bm = bmesh.new()
    names = []
    made = []
    obj_me = bpy.data.meshes.new(group + "_col")
    for kind_name, tris in list(solid.items()) + ([(kind, wet)] if kind else []):
        if not tris:
            continue
        mat, new = collision_material(kind_name)
        if new:
            made.append(mat)
        obj_me.materials.append(mat)
        index = len(names)
        names.append(kind_name)
        for t in tris:
            vs = [bm.verts.new(v) for v in t]
            try:
                f = bm.faces.new(vs)
                f.material_index = index
            except ValueError:
                pass
    bm.to_mesh(obj_me)
    bm.free()
    ob = bpy.data.objects.new(group + "_col", obj_me)
    bpy.context.scene.collection.objects.link(ob)
    counts = {}
    for poly in obj_me.polygons:
        counts[names[poly.material_index]] = counts.get(names[poly.material_index], 0) + 1
    say("    collision: %s" % ", ".join("%d %s" % (n, k) for k, n in sorted(counts.items())))
    return ob, made


def seg_xy(p, a, b):
    dx, dy = b[0] - a[0], b[1] - a[1]
    l2 = dx * dx + dy * dy
    t = 0.0 if l2 == 0 else max(0.0, min(1.0, ((p.x - a[0]) * dx + (p.y - a[1]) * dy) / l2))
    return math.hypot(p.x - a[0] - t * dx, p.y - a[1] - t * dy), a[2] + (b[2] - a[2]) * t


report = ["Export script %s (Dec 7 2026)" % VERSION]
say = report.append


def main():
    if bpy.context.object and bpy.context.object.mode != "OBJECT":
        bpy.ops.object.mode_set(mode="OBJECT")
    os.makedirs(OUT, exist_ok=True)
    depsgraph = bpy.context.evaluated_depsgraph_get()

    # ---- the island's ground, for the tile and flush checks
    named = [o for o in bpy.data.objects if o.type == "MESH" and o.name.startswith(ROOM_GROUND) and in_room(o)]
    ground = max(named, key=lambda o: len(o.data.polygons)) if named else None
    tree = None
    if ground:
        gv, gt = world_triangles(ground, depsgraph)
        tree = BVHTree.FromPolygons(gv, gt)
        probe = tree.ray_cast(Vector((ANCHOR.x, ANCHOR.y, ANCHOR.z + 0.5)), Vector((0, 0, -1)), 50)
        say("Ground: %s, %d triangles; under the anchor at %s" % (
            ground.name, len(gt), "%.3f m" % probe[0].z if probe[0] is not None else "NOTHING FOUND"))
    else:
        say("WARNING: %s (Windfall's ground) is not in the scene: tile and flush checks are skipped" % ROOM_GROUND)


    def ground_below(p):
        if tree is None:
            return None
        hit = tree.ray_cast(Vector((p.x, p.y, p.z + 0.5)), Vector((0, 0, -1)), 50)
        return hit[0].z if hit[0] is not None else None


    # ---- (v15) Windfall's own models and materials, and the flame of our own
    wf = windfall_materials()
    say("Windfall's own export in the scene (%s): %s" % (ROOM_ROOT, "; ".join(
        "%s: %s" % (m, ", ".join("%s (%d faces)" % (n, c) for n, c in sorted(d.items(), key=lambda x: -x[1])))
        for m, d in sorted(wf.items())) if wf else "NOT FOUND"))
    glow = None
    GROUPS.pop("flame", None)
    GROUPS.pop(WINDFALL_GROUP, None)
    IGNORE_WALLS.discard(WINDFALL_GROUP)
    IGNORE_DOORS.discard(WINDFALL_GROUP)
    windfall_names = {n for d in wf.values() for n in d}
    if FLAME_KIND == "glow":
        glows = wf.get(GLOW_MODEL, {})
        lamp = bpy.data.objects.get(FLAMES["dyer-lamp-flame-1"][0])
        empty = bpy.data.objects.get(FLAMES["dyer-lamp-flame-1"][1])
        if not glows:
            say("flame: Windfall's %s (its window glows) is not in the scene, so the game's game:flame stays" % GLOW_MODEL)
        elif not lamp:
            say("flame: the lamp is not in the scene, no flame")
        else:
            name = max(sorted(glows), key=lambda n: glows[n])
            bounds = uv_bounds(name) or (0.0, 0.0, 1.0, 1.0)
            if empty:
                spot, how = empty.matrix_world.translation.copy(), "Empty %s" % empty.name
            else:
                pieces = [o for o in candidates() if o.name.startswith("lamp")] or [lamp]
                corners = [o.matrix_world @ Vector(c) for o in pieces for c in o.bound_box]
                spot = Vector((sum(c.x for c in corners) / len(corners), sum(c.y for c in corners) / len(corners),
                               max(c.z for c in corners)))
                how = "top of the lamp's box (no Empty %s)" % FLAMES["dyer-lamp-flame-1"][1]
            remove_glow_flame()
            make_glow_flame(spot, name, bounds)
            glow = name
            GROUPS["flame"] = {"names": (FLAME_GLOW_OBJECT,), "kit": ("sea", 11)}
            say("flame: our own, %.0f x %.0f cm, at the %s, drawn with Windfall's window glow %s (UVs %.3f..%.3f, %.3f..%.3f), "
                "night only; the game's game:flame is taken out" % (FLAME_GLOW_SIZE[0] * 100, FLAME_GLOW_SIZE[1] * 100, how, name,
                                                                    bounds[0], bounds[2], bounds[1], bounds[3]))
    # (v36) the lamp's glass lit at night: a copy of it drawn with your painted night texture (GLASS_NIGHT_TEXTURE)
    GROUPS.pop("beso_glow", None)
    # (v49) the glass by day: your painting, else the game's texture
    if "beso_glass" in GROUPS:
        GROUPS["beso_glass"].pop("files", None)
        if os.path.isfile(GLASS_DAY_TEXTURE):
            GROUPS["beso_glass"]["files"] = {GLASS_MATERIAL: GLASS_DAY_TEXTURE}
            say("lamp glass: by day drawn with your %s" % os.path.basename(GLASS_DAY_TEXTURE))
        else:
            say("lamp glass: your day texture %s is not there, so by day the glass has the game's texture" % GLASS_DAY_TEXTURE)
    DAY_ONLY.discard("beso_glass")
    remove_glass_glow()
    glass = [o for o in bpy.data.objects if o.type == "MESH" and o.name.startswith(GLASS_PREFIX)]
    if not glass:
        say("lamp glass: no piece named %s (the glass faces separated from the lamp), so the glass stays as it is day and night" % GLASS_PREFIX)
    elif not os.path.isfile(GLASS_NIGHT_TEXTURE):
        say("lamp glass: your night texture %s is not there yet, so the glass stays as it is day and night" % GLASS_NIGHT_TEXTURE)
    else:
        made = make_glass_glow(glass)
        GROUPS["beso_glow"] = {"prefixes": (GLASS_GLOW_OBJECT,), "archive": "Apzl", "files": {GLASS_MATERIAL: GLASS_NIGHT_TEXTURE},
                               "background": True}
        DAY_ONLY.add("beso_glass")
        say("lamp glass: %s by day; at night a copy (%d piece(s)) drawn with your %s takes its place" % (
            ", ".join(o.name for o in glass), len(made), os.path.basename(GLASS_NIGHT_TEXTURE)))
        # (v37) and a glowing copy over it: Windfall's lit-window material with your painting
        glows = wf.get(GLOW_MODEL, {})
        if not glows:
            say("lamp glass: Windfall's %s (its window glows) is not in the scene, so the night glass doesn't glow (lit as an object, as v36)"
                % GLOW_MODEL)
        else:
            window = max(sorted(glows), key=lambda n: glows[n])
            make_glass_shine(glass, window)
            GROUPS["beso_glow"]["prefixes"] = (GLASS_GLOW_OBJECT, GLASS_SHINE_OBJECT)
            GROUPS["beso_glow"]["kit_files"] = {window: GLASS_NIGHT_TEXTURE}
            say("lamp glass: at night it also glows: a copy %.0f mm further out drawn with Windfall's window glow %s and your %s in "
                "place of its texture" % (GLASS_SHINE_OFFSET * 1000, window, os.path.basename(GLASS_NIGHT_TEXTURE)))
    say("")

    # (v19) every Cylinder stand-in (the dyer's spot and the one she faces) is never exported
    for o in bpy.data.objects:
        if o.name.startswith(FACE_TARGET_PREFIX):
            LEFT_OUT.add(o.name)

    # ---- which mesh goes in which group
    taken = {}
    for o in candidates():
        if o.name in LEFT_OUT:
            continue
        for group, spec in GROUPS.items():
            if o.name in spec.get("exclude", ()):
                continue
            if (o.name in spec.get("names", ()) or o.name.startswith(spec.get("prefixes", ("\0",)))
                    or any(under(o, p) for p in spec.get("parents", ()))):
                if o.name in taken:
                    say("WARNING: %s matches both %s and %s; it goes in %s" % (o.name, taken[o.name], group, taken[o.name]))
                    continue
                taken[o.name] = group
    # (v16) Windfall-only pieces: in no group, or put by a prefix in a group drawn with another kit room
    moved = []
    for o in candidates():
        if o.name in LEFT_OUT or o.name in (FLAME_GLOW_OBJECT, GLASS_GLOW_OBJECT, GLASS_SHINE_OBJECT):
            continue
        mats = material_names(o)
        if not mats or not mats <= windfall_names:
            continue
        g = taken.get(o.name)
        if g is None:
            taken[o.name] = WINDFALL_GROUP
            moved.append(o.name)
        elif "archive" not in GROUPS[g] and tuple(GROUPS[g].get("kit", ("sea", 11))) != ("sea", 11):
            say("%s: drawn only with Windfall's materials (%s), so it moves from %s to %s" % (
                o.name, ", ".join(sorted(mats)), g, WINDFALL_GROUP))
            taken[o.name] = WINDFALL_GROUP
            moved.append(o.name)
    # (v43) pieces whose materials all come from another room's export (KIT_BY_MATERIAL) go in that room's group,
    # even when a name prefix put them elsewhere (Diamond Steppe's pieces can be named Polygon1.001, an outset prefix)
    by_kit = {}
    for o in candidates():
        if o.name in LEFT_OUT:
            continue
        mats = material_names(o)
        if not mats:
            continue
        for prefix, (group, kit) in KIT_BY_MATERIAL.items():
            if all(m.startswith(prefix) for m in mats):
                was = taken.get(o.name)
                if was and was != group:
                    say("%s: drawn only with %s... materials (%s), so it moves from %s to %s" % (
                        o.name, prefix, ", ".join(sorted(mats)), was, group))
                taken[o.name] = group
                by_kit.setdefault(group, (kit, []))[1].append(o.name)
                break
        else:
            hits = sorted(m for m in mats if any(m.startswith(p) for p in KIT_BY_MATERIAL))
            if hits:
                say("WARNING: %s mixes %s with other materials (%s); a group is drawn with one room, so split it in Blender" % (
                    o.name, ", ".join(hits), ", ".join(sorted(mats - set(hits)))))
    for group, (kit, names) in by_kit.items():
        GROUPS[group] = {"names": tuple(sorted(names)), "kit": kit}
        IGNORE_WALLS.add(group)
        say("%s: %d piece(s) drawn with %s room %d: %s" % (group, len(names), kit[0], kit[1], ", ".join(sorted(names))))
    # (v19) a mesh in no group and not drawn only with Windfall's materials (Outset's single prefab, whatever its
    # name) goes in the outset group, drawn with Outset's room
    for o in candidates():
        if o.name in taken or o.name in LEFT_OUT or o.name == FLAME_GLOW_OBJECT or "outset" not in GROUPS:
            continue
        taken[o.name] = "outset"
        say("%s: in no group by name, so it goes in outset (materials %s)" % (o.name, ", ".join(sorted(material_names(o))) or "none"))
    # (v20) Outset's water (SC_01_mizu... materials) near the dyer is always exported in the outset group, wherever
    # the piece sits in the scene: outside the collections above, or under a name left out on purpose (Dec 4: the
    # rings layer, SC_01_mizu_v, showed in Blender but never reached the game). Each one's way in is reported
    stand = bpy.data.objects.get(DYER_STAND_IN)
    if "outset" in GROUPS and stand:
        sc = [stand.matrix_world @ Vector(v) for v in stand.bound_box]
        here = Vector((sum(v.x for v in sc) / 8, sum(v.y for v in sc) / 8, 0))
        for o in bpy.data.objects:
            if o.type != "MESH" or in_room(o) or o.name.startswith(FACE_TARGET_PREFIX) or o.name == FLAME_GLOW_OBJECT:
                continue
            water = sorted(m for m in material_names(o) if m.startswith(WATER_PREFIX))
            if not water:
                continue
            c = [o.matrix_world @ Vector(v) for v in o.bound_box]
            mid = Vector((sum(v.x for v in c) / 8, sum(v.y for v in c) / 8, 0))
            far = math.hypot(mid.x - here.x, mid.y - here.y)
            colls = ", ".join(sorted(x.name for x in o.users_collection)) or "no collection"
            if far > WATER_REACH:
                say("water: %s (%s) is %.1f m from the dyer, not exported" % (o.name, ", ".join(water), far))
                continue
            was = taken.get(o.name)
            if was == "outset":
                say("water: %s (%s) in outset (collection %s)" % (o.name, ", ".join(water), colls))
                continue
            why = ("its name was left out on purpose" if o.name in LEFT_OUT else
                   "it was in the group %s" % was if was else
                   "its collection (%s) isn't one the script reads" % colls if o not in candidates() else "no group took it")
            LEFT_OUT.discard(o.name)
            taken[o.name] = "outset"
            say("water: %s (%s) now goes in outset; before, %s" % (o.name, ", ".join(water), why))
    if moved:
        GROUPS[WINDFALL_GROUP] = {"names": tuple(sorted(moved)), "kit": ("sea", 11)}
        IGNORE_WALLS.add(WINDFALL_GROUP)
        IGNORE_DOORS.add(WINDFALL_GROUP)
        say("%s: %d piece(s) drawn with Windfall's own materials: %s" % (WINDFALL_GROUP, len(moved), ", ".join(sorted(moved))))
    for g in [g for g in GROUPS if g not in (WINDFALL_GROUP, "flame") and not any(v == g for v in taken.values())]:
        say("%s: no pieces left in the scene, so the group is left out" % g)
        GROUPS.pop(g)
    if len(GROUPS) > MAX_MODELS:
        say("STOPPED: %d groups, but a mod has at most %d models; manifest.json is NOT written (the port would refuse the "
            "whole mod). Put fewer groups in the scene, then run the script again" % (len(GROUPS), MAX_MODELS))
    unassigned = sorted(o.name for o in candidates() if o.name not in taken and o.name not in LEFT_OUT)
    say("Groups: %d of %d models (%s)" % (len(GROUPS), MAX_MODELS, ", ".join(GROUPS)))
    if unassigned:
        say("NOT EXPORTED (in no group): " + ", ".join(unassigned))
    say("Left out on purpose: " + ", ".join(sorted(LEFT_OUT)))
    say("")

    # ---- the island's things near the stall, as they are in the scene
    keep = []
    for name, (reach, high) in KEEP_CLEAR.items():
        e = bpy.data.objects.get(name)
        if e:
            keep.append((name, reach, high, e.matrix_world.translation.copy()))
        else:
            say("WARNING: %s is not in the scene, not checked" % name)

    # ---- export
    hits = {g: [] for g in GROUPS}
    for group, spec in GROUPS.items():
        objs = [bpy.data.objects[n] for n, g in taken.items() if g == group]
        if not objs:
            say("%s: NOTHING FOUND, not exported" % group)
            continue
        bpy.ops.object.select_all(action="DESELECT")
        copies = []
        dg = bpy.context.evaluated_depsgraph_get()
        for o in objs:
            c = o.copy()
            if o.type == "MESH" and any(m.show_viewport for m in o.modifiers):
                # (v33) the shape as Blender shows it, modifiers applied (Solidify and the like)
                c.data = bpy.data.meshes.new_from_object(o.evaluated_get(dg), preserve_all_data_layers=True, depsgraph=dg)
                c.modifiers.clear()
                say("%s: modifiers applied (%s)" % (o.name, ", ".join(m.type.title() for m in o.modifiers if m.show_viewport)))
            else:
                c.data = o.data.copy()
            bpy.context.scene.collection.objects.link(c)
            c.parent = None
            c.matrix_world = o.matrix_world.copy()
            c.matrix_world.translation -= ANCHOR
            c.select_set(True)
            copies.append(c)
        bpy.context.view_layer.objects.active = copies[0]
        bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
        # (v17) faces of the left-out materials go
        origin = dict(zip(copies, objs))
        dropped = 0
        for c in list(copies):
            gone = {i for i, slot in enumerate(c.material_slots) if slot.material and plain(slot.material.name) in LEAVE_OUT_MATERIALS}
            if not gone:
                continue
            bm = bmesh.new()
            bm.from_mesh(c.data)
            faces = [f for f in bm.faces if f.material_index in gone]
            dropped += len(faces)
            bmesh.ops.delete(bm, geom=faces, context="FACES")
            bm.to_mesh(c.data)
            bm.free()
            if not c.data.polygons:
                copies.remove(c)
                bpy.data.objects.remove(c, do_unlink=True)
        if dropped:
            say("%s: %d face(s) of %s left out" % (group, dropped, ", ".join(sorted(LEAVE_OUT_MATERIALS))))
        # (v33) a flat piece of Windfall's (a board or card the game draws from one side only, as against a wall) gets
        # a back side, so it shows from behind too
        if group == WINDFALL_GROUP:
            for c in copies:
                ns = [p.normal for p in c.data.polygons]
                if not ns:
                    continue
                flat = all(abs(n.dot(ns[0])) > 0.99 for n in ns)
                if not flat:
                    say("%s: %d face(s), not flat" % (origin[c].name, len(ns)))
                    continue
                bm = bmesh.new()
                bm.from_mesh(c.data)
                dup = bmesh.ops.duplicate(bm, geom=list(bm.faces))
                back = [g for g in dup["geom"] if isinstance(g, bmesh.types.BMFace)]
                bmesh.ops.reverse_faces(bm, faces=back)
                bm.to_mesh(c.data)
                bm.free()
                say("%s: a flat piece (%d face(s), facing one way): back side added so it shows from both sides" % (origin[c].name, len(ns)))
        if not copies:
            say("%s: nothing left to export" % group)
            continue
        # (v34) collision of its own: the water lets Link in
        col_made = []
        col_obj = None
        if group in COLLISION_GROUPS:
            col_obj, col_made = build_collision(group, copies, origin, tree)
        bpy.context.view_layer.objects.active = copies[0]
        facing = {}
        for c in copies:
            o = origin[c]
            n = [p.normal.z for p in c.data.polygons]
            facing[o.name] = (sum(1 for z in n if z > 0.5), sum(1 for z in n if z < -0.5), sum(1 for z in n if -0.5 <= z <= 0.5))
        if "archive" in spec and len(copies) > 1:
            # a group drawn with an object's own textures may have at most 32 primitives, and Blender writes one per
            # object and material: joined, it is one per material
            bpy.ops.object.join()
            copies = [bpy.context.view_layer.objects.active]
        if col_obj is not None:
            col_obj.select_set(True)
        path = os.path.join(OUT, group + ".glb")
        # the game's own shading (vertex colours) goes with the pieces: Blender writes them only when asked, and
        # without them the kit materials draw at full brightness (white), brighter than the island around them
        options = bpy.ops.export_scene.gltf.get_rna_type().properties.keys()
        colours = {}
        if "export_vertex_color" in options:  # Blender 4.2 and later
            colours["export_vertex_color"] = "ACTIVE"
            if "export_active_vertex_color_when_no_material" in options:
                colours["export_active_vertex_color_when_no_material"] = True
        elif "export_colors" in options:
            colours["export_colors"] = True
        bpy.ops.export_scene.gltf(filepath=path, export_format="GLB", use_selection=True,
                                  export_image_format="NONE", export_materials="EXPORT", **colours)
        for c in copies:
            bpy.data.objects.remove(c, do_unlink=True)
        if col_obj is not None:
            col_me = col_obj.data
            bpy.data.objects.remove(col_obj, do_unlink=True)
            bpy.data.meshes.remove(col_me)
            for m in col_made:
                if m.users == 0:
                    bpy.data.materials.remove(m)
        side = path + ".textures.json"
        if "archive" in spec:
            with open(side, "w") as f:
                # "brightness" (optional): the group's own textures times this; without it kit_models.py darkens
                # them by the pieces' own game shading (vertex colours)
                json.dump(dict({"archive": spec["archive"]}, **{k: spec[k] for k in ("brightness", "light", "files", "kit_files", "background") if k in spec}), f)
        elif os.path.exists(side):
            os.remove(side)
        v, t, doubled, prims = glb_counts(path)
        line = "%s: %d objects, %d primitives, %d vertices, %d triangles as drawn%s" % (
            group, len(objs), prims, v, t, " (double-sided, counted twice: %s)" % ", ".join(doubled) if doubled else "")
        if "archive" in spec:
            line += "; textures from %s" % spec["archive"]
            if prims > 32:
                line += "  OVER THE LIMIT of 32 primitives"
            if v > OWN_TEXTURE_LIMIT[0] or t > OWN_TEXTURE_LIMIT[1]:
                line += "  OVER THE LIMIT of %d vertices / %d triangles" % OWN_TEXTURE_LIMIT
        say(line)
        say("    " + ", ".join(sorted(o.name for o in objs)))
        attrs = getattr(glb_counts, "attributes", {})
        say("    GLB data: " + ", ".join("%s in %d of %d primitives" % (a, n, prims) for a, n in sorted(attrs.items())))
        cols = getattr(glb_counts, "collision", {})
        if cols:
            say("    collision in the GLB (%s_col): %s" % (group, ", ".join("%d triangles %s" % (n, k) for k, n in sorted(cols.items()))))
        elif group in COLLISION_GROUPS:
            say("    WARNING: no collision mesh in the GLB: the game takes every drawn face as stone")
        uvmaps = sorted({len(o.data.uv_layers) for o in objs})
        say("    UV maps per piece in Blender: %s" % ", ".join(str(n) for n in uvmaps))
        shaded = [o.name for o in objs if getattr(o.data, "color_attributes", None) and len(o.data.color_attributes)]
        say("    game shading (vertex colours): %d of %d pieces%s" % (len(shaded), len(objs),
            "" if len(shaded) == len(objs) else "; without: " + ", ".join(sorted(set(o.name for o in objs) - set(shaded)))))
        if group == "tiles":
            for name, (u, d, side) in sorted(facing.items()):
                say("    %s: %d faces up, %d faces DOWN, %d sideways" % (name, u, d, side))

        # ---- what each object comes near (its real triangles, world space)
        base = min(v.z for o in objs for v in world_triangles(o, depsgraph)[0])  # the group's lowest point
        for o in objs:
            verts, tris = world_triangles(o, depsgraph)
            found = {}
            for tri in tris:
                a, b, c = (verts[i] for i in tri)
                for p in (a, b, c, (a + b + c) / 3, (a + b) / 2, (b + c) / 2, (c + a) / 2):
                    g = ground_below(p)
                    if g is not None and p.z - g <= FLUSH:
                        continue   # flush with the island's ground: in nobody's way
                    for name, pts in ROUTES.items():
                        for k in range(len(pts) - 1):
                            d, h = seg_xy(p, pts[k], pts[k + 1])
                            rise = p.z - h
                            if d <= ROUTE_REACH + NEAR_MISS and ROUTE_LOW <= rise <= ROUTE_HIGH:
                                key = ("route", name)
                                best = found.get(key, (9e9, -9e9))
                                found[key] = (min(best[0], d), max(best[1], rise))
                    for name, reach, high, q in keep:
                        d = math.hypot(p.x - q.x, p.y - q.y)
                        if d <= reach and q.z + FLUSH < p.z <= q.z + high:
                            key = ("keep", name)
                            best = found.get(key, (9e9, -9e9))
                            found[key] = (min(best[0], d), max(best[1], p.z - q.z))
            # into Windfall's own ground or walls (what refused okmono on Dec 2): a point with the island's ground just
            # above it, or touching one of its walls
            if tree is not None:
                sunk = wall = high = 0
                deepest = 0.0
                for p in verts:
                    hit = tree.ray_cast(p, Vector((0, 0, 1)), 1.0)
                    if hit[0] is not None and hit[1].z > 0.5 and hit[0].z - p.z > 0.0025:
                        sunk += 1
                        deepest = max(deepest, hit[0].z - p.z)
                        # the game lets a part sink into the ground near the group's feet, not 1.5 m above them
                        if p.z - base > 1.5:
                            high += 1
                    near = tree.find_nearest(p, 0.01)
                    if near[0] is not None and abs(near[1].z) < 0.5:
                        wall += 1
                # every edge of the object's triangles traced against the island: a thin pole can pass through a wall
                # or a ledge with no corner near it
                crossings = []
                for tri in tris:
                    for i, j in ((0, 1), (1, 2), (2, 0)):
                        a, b = verts[tri[i]], verts[tri[j]]
                        d = b - a
                        n = (d.x * d.x + d.y * d.y + d.z * d.z) ** 0.5
                        if n < 1e-6:
                            continue
                        hit = tree.ray_cast(a, d / n, n)
                        if hit[0] is None:
                            continue
                        steep = abs(hit[1].z) < 0.5
                        if steep or hit[0].z - base > 1.5:
                            crossings.append((hit[0], "a wall" if steep else "ground 1.5 m above the group's feet"))
                if crossings:
                    where, what = crossings[0]
                    say("    %s: crosses %s of the island (%d edge(s); one at %.2f, %.2f, %.2f in Blender): a hint, the game allows some of these" % (
                        o.name, what.upper(), len(crossings), where.x, where.y, where.z))
                if high:
                    say("    %s: INTO THE ISLAND'S GROUND MORE THAN 1.5 m ABOVE THE GROUP'S FEET: %d point(s), up to %.1f cm deep: "
                        "the game refuses this, move it out" % (o.name, high, deepest * 100))
                elif sunk:
                    say("    %s: sinks into the ground near the group's feet (%d point(s), up to %.1f cm): fine" % (o.name, sunk, deepest * 100))
                if wall:
                    say("    %s: TOUCHES A WALL of the island: %d point(s) within 1 cm of it: move it" % (o.name, wall))
            for (kind, name), (d, rise) in sorted(found.items()):
                if kind == "route":
                    inside = d <= ROUTE_REACH
                    say("    %s: %s %s, %.2f m from it (reach %.2f), %.2f m above it" % (
                        o.name, "IN villager route" if inside else "near miss, villager route", name, d, ROUTE_REACH, rise))
                    hits[group].append(name)
                elif name.startswith("KNOB") and group in IGNORE_DOORS:
                    say("    %s: beside door %s, %.2f m from it, %.2f m above its floor: allowed (ignore_doors)" % (
                        o.name, name, d, rise))
                else:
                    say("    %s: IN THE WAY of %s, %.2f m from it, %.2f m above its floor: move it (no opt-out for this)" % (
                        o.name, name, d, rise))
        if group == "tiles" and tree is not None:
            gaps = []
            for o in objs:
                verts, _ = world_triangles(o, depsgraph)
                for p in verts:
                    g = ground_below(p)
                    if g is not None:
                        gaps.append((p.z - g) * 100)
            if not gaps:
                say("    above the grass: no grass found under any tile point")
            else:
                gaps.sort()
                say("    above the grass: lowest %.1f cm, middle %.1f cm, highest %.1f cm; %d of %d points under the grass, %d more than 30 cm above" % (
                    gaps[0], gaps[len(gaps) // 2], gaps[-1], sum(1 for x in gaps if x < 0), len(gaps), sum(1 for x in gaps if x > 30)))

    # ---- stale files from removed groups
    stale = sorted(f for f in os.listdir(OUT) if f.endswith((".glb", ".textures.json")) and f.split(".glb")[0] not in GROUPS)
    if stale:
        say("")
        gone = []
        for f in stale:
            try:
                os.remove(os.path.join(OUT, f))
                gone.append(f)
            except OSError as err:
                say("Old file %s in assets\\props could not be deleted: %s" % (f, err))
        if gone:
            say("Old files in assets\\props from groups no longer in the scene, deleted: " + ", ".join(gone))

    # ---- manifest: the dyer, the flames, ignore_villagers
    say("")
    try:
        with open(MANIFEST, encoding="utf-8") as f:
            manifest = json.load(f)
    except Exception as e:
        manifest = None
        say("manifest.json not updated: %s" % e)
    if manifest:
        actors = {a["id"]: a for a in manifest.get("actors", [])}
        # groups no longer in the scene: their models and actors out; a lamp flame whose lamp is gone, out
        for m in [m for m in manifest.get("models", []) if m["id"] not in GROUPS]:
            manifest["models"].remove(m)
            say("manifest: model %s removed (no longer in the scene)" % m["id"])
        for a in list(manifest.get("actors", [])):
            gone = a["id"].startswith("dyer-shop-") and a["id"][len("dyer-shop-"):] not in GROUPS
            if gone:
                manifest["actors"].remove(a)
                actors.pop(a["id"], None)
                say("manifest: actor %s removed (its props are no longer in the scene)" % a["id"])
        # a group new in the scene: its model and its actor added, like the others (static, at the anchor, in the
        # dyer-shop composition, before the flames)
        models = manifest.setdefault("models", [])
        for group, spec in GROUPS.items():
            if not any(m["id"] == group for m in models):
                stage, room = spec.get("kit", ("sea", 11))
                models.append({"id": group, "kind": "kit", "source": "assets/props/%s.glb" % group, "kit": {"stage": stage, "room": room}})
                say("manifest: model %s added (kit room %s %d)" % (group, stage, room))
            aid = "dyer-shop-" + group
            if aid not in actors:
                new = {"id": aid, "kind": "mod", "model": group, "behaviour": "static", "group": "dyer-shop", "stage": "sea", "room": 11,
                       "position": {"x": 3252.1, "y": 447.2, "z": -201336.4}, "rotation": {"x": 0, "y": 0, "z": 0},
                       "collision": {"mesh": group}}
                if group in ALWAYS_IGNORE_VILLAGERS or hits.get(group):
                    new["ignore_villagers"] = True
                lst = manifest["actors"]
                at = next((i for i, x in enumerate(lst) if x.get("actor") == "game:flame"), len(lst))
                lst.insert(at, new)
                actors[aid] = new
                say("manifest: actor %s added" % aid)
        # (v36) no yes/no before the colour page: a talk that goes through v35's dyer-ask scene opens the page straight
        # away again, the scene's question back as her last line (her own line where v35 replaced it), the scene removed
        if "dyer" in actors:
            scenes = manifest.get("scenes", [])
            by_id = {sc.get("id"): sc for sc in scenes}
            for talk in actors["dyer"].get("talks", []):
                then = talk.get("then", [])
                if len(then) != 1 or then[0].get("action") != "scene" or not str(then[0].get("id", "")).startswith("dyer-ask-"):
                    continue
                sc = by_id.get(then[0]["id"])
                question = None
                if sc:
                    for st in sc.get("steps", []):
                        if st.get("type") == "choice" and st.get("text"):
                            question = st["text"][0]
                            break
                line = ASK_REPLACED.get(question, question)
                if line and line not in talk.get("lines", []):
                    talk.setdefault("lines", []).append(line)
                talk["then"] = [{"action": "appearance"}]
                say("dyer: her %s talk opens the colour page straight away again (no yes/no)%s" % (
                    talk.get("when", {}).get("time", "any"), ", last line \"%s\" back" % line if line else ""))
            kept = [sc for sc in scenes if not str(sc.get("id", "")).startswith("dyer-ask-")]
            if len(kept) != len(scenes):
                say("manifest: the dyer's yes/no scenes removed (%d)" % (len(scenes) - len(kept)))
                if kept:
                    manifest["scenes"] = kept
                else:
                    manifest.pop("scenes", None)
        stand_in = bpy.data.objects.get(DYER_STAND_IN)
        if stand_in and "dyer" in actors:
            corners = [stand_in.matrix_world @ Vector(c) for c in stand_in.bound_box]
            feet = Vector((sum(c.x for c in corners) / 8, sum(c.y for c in corners) / 8, min(c.z for c in corners)))
            x, y, z = game(feet)
            actors["dyer"]["position"] = {"x": x, "y": y, "z": z}
            rug = bpy.data.objects.get(RUG)
            targets = [o for o in bpy.data.objects if o.name.startswith(FACE_TARGET_PREFIX) and o.name != DYER_STAND_IN]
            if targets:
                def size(o):
                    d = o.dimensions
                    return d.x * d.y * d.z
                t = min(targets, key=size)
                tc = [t.matrix_world @ Vector(c) for c in t.bound_box]
                spot = Vector((sum(c.x for c in tc) / 8, sum(c.y for c in tc) / 8, 0))
                # game x = Blender x, game z = -Blender y (game()); the game's angle 0 looks along +z
                yaw = round(math.degrees(math.atan2(spot.x - feet.x, -(spot.y - feet.y))) % 360, 1)
                actors["dyer"].setdefault("rotation", {"x": 0, "y": 0, "z": 0})["y"] = yaw
                say("dyer: faces %s at (%.4f, %.4f), %.2f m from her feet: game rotation %.1f" % (
                    t.name, spot.x, spot.y, math.hypot(spot.x - feet.x, spot.y - feet.y), yaw))
                if len(targets) > 1:
                    say("dyer: (several Cylinder objects besides %s: %s; the smallest, %s, is the one she faces)" % (
                        DYER_STAND_IN, ", ".join(sorted(o.name for o in targets)), t.name))
            elif rug:
                a, b = rug.matrix_world @ Vector((0, 0, 0)), rug.matrix_world @ Vector((0, -1, 0))
                yaw = round((math.degrees(math.atan2(b.x - a.x, -(b.y - a.y))) + RUG_FRONT_OFFSET) % 360, 1)
                actors["dyer"].setdefault("rotation", {"x": 0, "y": 0, "z": 0})["y"] = yaw
                say("dyer: faces the front of the rug %s: game rotation %.1f" % (RUG, yaw))
            else:
                say("dyer: rug %s is not in the scene, facing left as it was" % RUG)
            say("dyer: %s's feet at (%.4f, %.4f, %.4f) -> game (%.1f, %.1f, %.1f)" % (DYER_STAND_IN, feet.x, feet.y, feet.z, x, y, z))
        # (v34) port lights: Blender Point Lights named PortLight..., written to the dyer's entry (offsets from her spot)
        if "dyer" in actors:
            found = sorted((o for o in bpy.data.objects if o.type == "LIGHT" and o.name.startswith(LIGHT_PREFIX)), key=lambda o: o.name)
            entry = []
            here = actors["dyer"]["position"]
            for o in found:
                if o.data.type != "POINT":
                    say("%s: a %s light, not a Point Light: left out" % (o.name, o.data.type.title()))
                    continue
                if len(entry) == 4:
                    say("%s: left out, the port takes 4 lights per actor" % o.name)
                    continue
                gx, gy, gz = game(o.matrix_world.translation)
                off = {"x": round(gx - here["x"], 1), "y": round(gy - here["y"], 1), "z": round(gz - here["z"], 1)}
                if max(abs(off[k]) for k in off) > 5000:
                    say("%s: more than 50 m from the dyer: left out" % o.name)
                    continue
                if all(ch >= 0.999 for ch in o.data.color[:3]):
                    rgb = list(LIGHT_GAME_COLOUR)  # (v35) left white: the game's own lamp colour
                else:
                    rgb = [max(0, min(1023, int(round(ch * 255)))) for ch in o.data.color[:3]]

                def prop(key, default):
                    for holder in (o, o.data):
                        if key in holder.keys():
                            return holder[key]
                    return default
                power = float(prop("power", LIGHT_POWER))
                flicker = float(prop("flicker", LIGHT_FLICKER))
                when = str(prop("time", LIGHT_TIME)).strip().lower()
                one = {"color": rgb, "power": max(0.0, min(100000.0, power)), "flicker": max(0.0, min(100000.0, flicker)), "offset": off}
                if when in ("day", "night"):
                    one["time"] = when
                entry.append(one)
                say("%s: port light %d at game (%.1f, %.1f, %.1f), colour %d %d %d, power %.0f, flicker %.0f%s" % (
                    o.name, len(entry), gx, gy, gz, rgb[0], rgb[1], rgb[2], one["power"], one["flicker"],
                    ", %s only" % when if "time" in one else ", day and night"))
            if entry:
                actors["dyer"]["lights"] = entry
            else:
                actors["dyer"].pop("lights", None)
                say("port lights: none (no Point Light named %s...)" % LIGHT_PREFIX)
        # (v39) Link's color picker mode: LinkSpot and LinkCamera
        if "dyer" in actors:
            ls = bpy.data.objects.get(LINK_SPOT)
            if not ls:
                actors["dyer"].pop("appearance_spot", None)
                say("Link's spot: no object named %s: the page opens where Link stands" % LINK_SPOT)
            else:
                at = ls.matrix_world.translation.copy()
                ahead = ls.matrix_world.to_3x3() @ Vector((0, 1, 0))  # its green Y arrow
                facing = round(math.degrees(math.atan2(ahead.x, -ahead.y)) % 360, 1)
                gx, gy, gz = game(at)
                spot = {"position": {"x": gx, "y": gy, "z": gz}, "facing": facing}
                say("Link's spot: %s at (%.4f, %.4f, %.4f) -> game (%.1f, %.1f, %.1f), facing %.1f" % (
                    LINK_SPOT, at.x, at.y, at.z, gx, gy, gz, facing))
                if math.hypot(gx - actors["dyer"]["position"]["x"], gz - actors["dyer"]["position"]["z"]) > 1500:
                    say("Link's spot: more than 15 m from the dyer: the port won't walk him there (it opens the page where he stands)")
                cam = bpy.data.objects.get(LINK_CAMERA)
                if cam and cam.type != "CAMERA":
                    say("%s: a %s, not a Camera: not used" % (LINK_CAMERA, cam.type.title()))
                    cam = None
                if cam:
                    eye = cam.matrix_world.translation.copy()
                    view = (cam.matrix_world.to_3x3() @ Vector((0, 0, -1))).normalized()  # a camera looks along its -Z
                    chest = at + Vector((0, 0, LINK_CHEST))
                    depth = max(0.2, (chest - eye).dot(view))
                    look = eye + view * depth
                    ex, ey, ez = game(eye)
                    lx, ly, lz = game(look)
                    # the vertical field of view of a 16:9 picture (the Switch's), whatever the scene's resolution
                    cd = cam.data
                    if cd.sensor_fit == "VERTICAL":
                        fovy = cd.angle_y
                    else:  # AUTO and HORIZONTAL: the sensor's width spans the picture's width
                        fovy = 2 * math.atan(math.tan(cd.angle_x / 2) * 9 / 16)
                    fovy = round(math.degrees(fovy), 2)
                    spot["camera"] = {"eye": {"x": ex, "y": ey, "z": ez}, "look": {"x": lx, "y": ly, "z": lz}, "fovy": fovy}
                    say("Link's camera: lens %.1f mm (sensor %.0f mm, fit %s): vertical field of view %.1f degrees" % (
                        cd.lens, cd.sensor_width, cd.sensor_fit.title(), fovy))
                    miss = (chest - look).length
                    say("Link's camera: %s at game (%.1f, %.1f, %.1f) looking at (%.1f, %.1f, %.1f), %.2f m from the spot%s" % (
                        LINK_CAMERA, ex, ey, ez, lx, ly, lz, (eye - at).length,
                        "" if miss < 0.6 else "; Link is %.2f m to one side of the view's centre (fine if you framed him there)" % miss))
                else:
                    say("Link's camera: no Camera named %s: the old close camera, from the spot" % LINK_CAMERA)
                # (v41) Link's light: YOUR Sun light LinkLight
                ll = bpy.data.objects.get(LINK_LIGHT)
                if ll and not (ll.type == "LIGHT" and ll.data.type == "SUN"):
                    say("%s: a %s, not a Sun light: not used" % (LINK_LIGHT, ll.type.title() if ll.type != "LIGHT" else ll.data.type.title() + " light"))
                    ll = None
                if ll:
                    travel = (ll.matrix_world.to_3x3() @ Vector((0, 0, -1))).normalized()  # a light shines along its -Z
                    toward = -travel                                                       # from Link toward the light
                    dx, dy, dz = toward.x, toward.z, -toward.y                             # game axes (as game())
                    spot["light"] = {"x": round(dx, 5), "y": round(dy, 5), "z": round(dz, 5)}
                    # (v42) where LinkLight stands: the game's shadows start there (nothing behind it casts)
                    lx_, ly_, lz_ = game(ll.matrix_world.translation)
                    spot["light_at"] = {"x": lx_, "y": ly_, "z": lz_}
                    say("Link's light: %s stands at game (%.1f, %.1f, %.1f): only what is between it and the ground casts a shadow on the page" % (
                        LINK_LIGHT, lx_, ly_, lz_))
                    up = math.degrees(math.asin(max(-1.0, min(1.0, toward.z))))
                    face = ls.matrix_world.to_3x3() @ Vector((0, 1, 0))
                    flat_t, flat_f = Vector((toward.x, toward.y)), Vector((face.x, face.y))
                    side = ""
                    if flat_t.length > 1e-4 and flat_f.length > 1e-4:
                        ang = math.degrees(flat_f.angle_signed(flat_t))
                        side = ", %.0f degrees round from where Link faces (%s)" % (abs(ang), "0: straight in front" if abs(ang) < 1 else
                               ("his left" if ang > 0 else "his right") if abs(ang) < 90 else "behind him")
                    say("Link's light: %s, toward the light (%.3f, %.3f, %.3f) in the game, %.0f degrees up%s" % (
                        LINK_LIGHT, dx, dy, dz, up, side))
                    if up < 5:
                        say("Link's light: %s is nearly level or below Link: it lights him from the side or underneath" % LINK_LIGHT)
                    if "camera" in spot:
                        e = spot["camera"]["eye"]
                        to_cam = Vector((e["x"] - gx, e["z"] - gz))
                        if to_cam.length > 1e-3 and Vector((dx, dz)).length > 1e-4 and to_cam.normalized().dot(Vector((dx, dz)).normalized()) < 0:
                            say("Link's light: it comes from BEHIND Link as LinkCamera sees him: his front will be in shade")
                    # what stands between Link and the light (your scene as it is: hidden objects are not hit)
                    dg = bpy.context.evaluated_depsgraph_get()
                    for label, h in (("feet", 0.08), ("chest", LINK_CHEST), ("head", 0.75)):
                        origin = at + Vector((0, 0, h)) + toward * 0.25  # clear of Link's own model
                        hit, where, _n, _i, obj, _m = bpy.context.scene.ray_cast(dg, origin, toward, distance=300.0)
                        if hit:
                            say("Link's light: from his %s toward it, %s is hit %.2f m away: it would shade him there" % (
                                label, obj.name if obj else "something", (where - origin).length + 0.25))
                        else:
                            say("Link's light: from his %s toward it, nothing in the way (300 m)" % label)
                else:
                    say("Link's light: no Sun light named %s: the port's own (45 degrees to the camera's right, 40 up)" % LINK_LIGHT)
                # (v40) the places Link keeps out of on his way
                def half_width(o):
                    if o.type == "EMPTY":
                        return o.empty_display_size * max(abs(o.matrix_world.to_scale().x), abs(o.matrix_world.to_scale().y))
                    corners = [o.matrix_world @ Vector(c) for c in o.bound_box]
                    return max(max(c.x for c in corners) - min(c.x for c in corners),
                               max(c.y for c in corners) - min(c.y for c in corners)) / 2

                def middle(o):
                    if o.type == "EMPTY":
                        return o.matrix_world.translation.copy()
                    corners = [o.matrix_world @ Vector(c) for c in o.bound_box]
                    return Vector(((min(c.x for c in corners) + max(c.x for c in corners)) / 2,
                                   (min(c.y for c in corners) + max(c.y for c in corners)) / 2, at.z))

                avoid = []
                for o in sorted((o for o in bpy.data.objects if o.name.startswith(NO_LINK_ZONE)), key=lambda o: o.name):
                    m, r = middle(o), half_width(o)
                    if r < 0.05:
                        say("%s: too small to use (%.2f m)" % (o.name, r))
                        continue
                    mx, _, mz = game(m)
                    avoid.append({"name": o.name, "x": mx, "z": mz, "r": round(r * 100, 1)})
                    say("Link's way: keeps out of %s, %.2f m round (%.1f, %.1f); LinkSpot is %.2f m from its middle%s" % (
                        o.name, r, mx, mz, (Vector((m.x, m.y)) - Vector((at.x, at.y))).length,
                        "" if (Vector((m.x, m.y)) - Vector((at.x, at.y))).length > r else
                        " (INSIDE it: move LinkSpot out, or the port shrinks the ring)"))
                if not avoid:
                    size = bpy.data.objects.get(LINK_SIZE)
                    body = half_width(size) if size else LINK_BODY
                    for name, (reach, high) in KEEP_CLEAR.items():
                        e = bpy.data.objects.get(name)
                        if not e or name not in THING_BODY:
                            continue
                        m = e.matrix_world.translation
                        if (Vector((m.x, m.y)) - Vector((at.x, at.y))).length > AVOID_NEAR:
                            continue
                        r = THING_BODY[name] + body
                        mx, _, mz = game(m)
                        avoid.append({"name": name, "x": mx, "z": mz, "r": round(r * 100, 1)})
                        say("Link's way: keeps out of %s (no %s object): %.2f m round (%.1f, %.1f), its %.2f m and Link's %.2f m%s" % (
                            name, NO_LINK_ZONE, r, mx, mz, THING_BODY[name], body, "" if size else " (no LinkSize: an estimate)"))
                if avoid:
                    spot["avoid"] = avoid
                else:
                    say("Link's way: nothing to keep out of (no %s object, no island thing near LinkSpot): straight there" % NO_LINK_ZONE)
                actors["dyer"]["appearance_spot"] = spot
        lamp_pieces = [bpy.data.objects[n] for n, g in taken.items() if g == "lamp"]
        for fid, (lamp_name, empty_name) in FLAMES.items():
            if glow and "flame" in GROUPS:
                if fid in actors:
                    manifest["actors"].remove(actors.pop(fid))
                    say("manifest: actor %s (the game's game:flame) removed: the flame of our own takes its place" % fid)
                continue
            e = bpy.data.objects.get(empty_name)
            holder = []
            for pre in FLAME_HOLDER_PREFIXES:
                holder = [o for o in bpy.data.objects if o.type == "MESH" and o.name.startswith(pre)
                          and o.name not in LEFT_OUT]
                if holder:
                    break
            if not holder and not e:
                say("%s: no flame holder in the scene (an object starting with %s) and no Empty %s, no flame" % (
                    fid, " or ".join(FLAME_HOLDER_PREFIXES), empty_name))
                if fid in actors:
                    manifest["actors"].remove(actors.pop(fid))
                continue
            if e:
                spot, how = e.matrix_world.translation.copy(), "Empty %s" % empty_name
            else:
                corners = [o.matrix_world @ Vector(c) for o in holder for c in o.bound_box]
                lo = Vector((min(c.x for c in corners), min(c.y for c in corners), min(c.z for c in corners)))
                hi = Vector((max(c.x for c in corners), max(c.y for c in corners), max(c.z for c in corners)))
                spot = Vector(((lo.x + hi.x) / 2, (lo.y + hi.y) / 2, hi.z))
                how = "top middle of %s (no Empty %s)" % (", ".join(sorted(o.name for o in holder)), empty_name)
            scale = 1.0   # (v31) the game draws its fire at one size whatever the scale
            if fid not in actors:
                new = {"id": fid, "actor": "game:flame", "variant": "flame", "stage": "sea", "room": 11,
                       "position": {}, "rotation": {"x": 0, "y": 0, "z": 0}, "when": {"time": "night"}}
                manifest["actors"].append(new)
                actors[fid] = new
                say("manifest: actor %s added (game:flame, night only)" % fid)
            x, y, z = game(spot)
            actors[fid]["position"] = {"x": x, "y": y, "z": z}
            actors[fid]["scale"] = {"x": scale, "y": scale, "z": scale}
            say("%s: %s -> game (%.1f, %.1f, %.1f)" % (fid, how, x, y, z))
        # (v22) a test: the game's own Lamp (game:lamp, its own flame, light and moth, at the game's fixed size) beside yours
        tid = "dyer-test-game-lamp"
        if TEST_GAME_LAMP and lamp_pieces:
            corners = [o.matrix_world @ Vector(c) for o in lamp_pieces for c in o.bound_box]
            mid = Vector((sum(c.x for c in corners) / len(corners), sum(c.y for c in corners) / len(corners),
                          sum(c.z for c in corners) / len(corners))) + Vector(TEST_GAME_LAMP_OFFSET)
            if tid not in actors:
                new = {"id": tid, "actor": "game:lamp", "variant": "lamp", "stage": "sea", "room": 11,
                       "position": {}, "rotation": {"x": 0, "y": 0, "z": 0}}
                manifest["actors"].append(new)
                actors[tid] = new
            x, y, z = game(mid)
            actors[tid]["position"] = {"x": x, "y": y, "z": z}
            say("%s: the game's own Lamp, %.2f m beside yours -> game (%.1f, %.1f, %.1f) (a test: TEST_GAME_LAMP)" % (
                tid, Vector(TEST_GAME_LAMP_OFFSET).length, x, y, z))
        elif tid in actors:
            manifest["actors"].remove(actors.pop(tid))
            say("manifest: actor %s removed (TEST_GAME_LAMP off)" % tid)
        # (v23) the flame size test row
        wanted = set()
        if (TEST_FLAME_SCALES or TEST_LANTERNS or TEST_FLAME_VARIANTS) and lamp_pieces:
            corners = [o.matrix_world @ Vector(c) for o in lamp_pieces for c in o.bound_box]
            mid = Vector((sum(c.x for c in corners) / len(corners), sum(c.y for c in corners) / len(corners),
                          sum(c.z for c in corners) / len(corners)))
            for i, sc in enumerate(TEST_FLAME_SCALES):
                fid = "dyer-test-flame-%03d" % round(sc * 100)
                wanted.add(fid)
                if fid not in actors:
                    new = {"id": fid, "actor": "game:flame", "variant": "flame", "stage": "sea", "room": 11,
                           "position": {}, "rotation": {"x": 0, "y": 0, "z": 0}}
                    manifest["actors"].append(new)
                    actors[fid] = new
                x, y, z = game(mid + Vector((TEST_FLAME_SPACING * (i + 1), 0, 0)))
                actors[fid]["position"] = {"x": x, "y": y, "z": z}
                actors[fid]["scale"] = {"x": sc, "y": sc, "z": sc}
                actors[fid].pop("when", None)
                say("%s: the game's flame at scale %.2f, %.1f m beside your lamp -> game (%.1f, %.1f, %.1f) (a test: TEST_FLAME_SCALES)" % (
                    fid, sc, TEST_FLAME_SPACING * (i + 1), x, y, z))
        if TEST_FLAME_VARIANTS and lamp_pieces:
            for i, var in enumerate(TEST_FLAME_VARIANTS):
                fid = "dyer-test-%s" % var
                wanted.add(fid)
                if fid not in actors:
                    new = {"id": fid, "actor": "game:flame", "variant": var, "stage": "sea", "room": 11,
                           "position": {}, "rotation": {"x": 0, "y": 0, "z": 0}}
                    manifest["actors"].append(new)
                    actors[fid] = new
                off = Vector((TEST_FLAME_SPACING * (i % 4 + 1), 0.8 * (i // 4), 0))
                x, y, z = game(mid + off)
                actors[fid]["position"] = {"x": x, "y": y, "z": z}
                actors[fid].pop("scale", None)
                actors[fid].pop("when", None)
                say("%s: the game's flame, variant %s, %.1f m along x and %.1f m along y from your lamp -> game (%.1f, %.1f, %.1f) (a test: TEST_FLAME_VARIANTS)" % (
                    fid, var, off.x, off.y, x, y, z))
        if TEST_LANTERNS and lamp_pieces:
            for i, (ref, sc) in enumerate(TEST_LANTERNS):
                fid = "dyer-test-%s-%03d" % (ref, round(sc * 100))
                wanted.add(fid)
                if fid not in actors:
                    new = {"id": fid, "actor": "game:" + ref, "variant": ref, "stage": "sea", "room": 11,
                           "position": {}, "rotation": {"x": 0, "y": 0, "z": 0}}
                    manifest["actors"].append(new)
                    actors[fid] = new
                x, y, z = game(mid + Vector((-TEST_FLAME_SPACING * (i + 1), 0, 0)))
                actors[fid]["position"] = {"x": x, "y": y, "z": z}
                actors[fid]["scale"] = {"x": sc, "y": sc, "z": sc}
                say("%s: test object %s at scale %.2f, %.1f m on the other side of your lamp -> game (%.1f, %.1f, %.1f) (a test: TEST_LANTERNS)" % (
                    fid, ref, sc, TEST_FLAME_SPACING * (i + 1), x, y, z))
        for fid in [k for k in actors if k.startswith("dyer-test-") and k not in wanted]:
            manifest["actors"].remove(actors.pop(fid))
            say("manifest: actor %s removed (not in TEST_FLAME_SCALES)" % fid)
        # (v30) the port refuses the whole manifest when a room has more than 16 objects
        per_room = {}
        for x in manifest["actors"]:
            k = (x.get("stage"), x.get("room"))
            per_room[k] = per_room.get(k, 0) + 1
        for (st, rm), n in sorted(per_room.items(), key=str):
            if n > 16:
                raise RuntimeError("%s room %s has %d objects, the port allows 16: shorten TEST_FLAME_VARIANTS / TEST_LANTERNS" % (st, rm, n))
            say("%s room %s: %d of 16 objects" % (st, rm, n))
        if any(str(x.get("actor", "")).startswith("game:") for x in manifest["actors"]):
            req = manifest.setdefault("requires", {})
            if req.get("game_objects", 0) < 1:
                req["game_objects"] = 1
                say("manifest: requires game_objects 1 (the catalogue version game:lamp and game:flame need)")
        for group in GROUPS:
            a = actors.get("dyer-shop-" + group)
            if not a:
                say("dyer-shop-%s: not in manifest.json" % group)
                continue
            why = sorted(set(hits[group])) + ([ALWAYS_IGNORE_VILLAGERS[group]] if group in ALWAYS_IGNORE_VILLAGERS else [])
            if why:
                a["ignore_villagers"] = True
                say("dyer-shop-%s: ignore_villagers on (%s)" % (group, ", ".join(why)))
            else:
                a.pop("ignore_villagers", None)
            if group in IGNORE_WALLS:
                a["ignore_walls"] = True
                say("dyer-shop-%s: ignore_walls on" % group)
            else:
                a.pop("ignore_walls", None)
            if group in IGNORE_DOORS:
                a["ignore_doors"] = True
                say("dyer-shop-%s: ignore_doors on" % group)
            else:
                a.pop("ignore_doors", None)
            if group in NIGHT_ONLY:
                a["when"] = {"time": "night"}
                say("dyer-shop-%s: night only" % group)
            elif group in DAY_ONLY:
                a["when"] = {"time": "day"}
                say("dyer-shop-%s: day only" % group)
            elif a.get("when") in ({"time": "night"}, {"time": "day"}):
                a.pop("when", None)
        declared = {m["id"] for m in manifest.get("models", [])}
        for group in GROUPS:
            if group not in declared:
                say("WARNING: model %s is not declared in manifest.json" % group)
        for m in sorted(declared - set(GROUPS)):
            say("WARNING: manifest.json declares model %s, which this script doesn't export" % m)
        if len(manifest.get("models", [])) > MAX_MODELS:
            say("STOPPED: manifest.json would declare %d models, over the port's %d: NOT written" % (len(manifest["models"]), MAX_MODELS))
            return
        with open(MANIFEST, "w", encoding="utf-8") as f:
            json.dump(manifest, f, indent=2, ensure_ascii=False)
            f.write("\n")
        say("manifest.json updated")

try:
    main()
except Exception:
    import traceback
    say("")
    say("THE SCRIPT STOPPED HERE:")
    say(traceback.format_exc())
finally:
    try:
        remove_glass_glow()
    except Exception as exc:  # noqa: BLE001
        say("(the lamp glass's helper object %s could not be removed: %s; delete it by hand)" % (GLASS_GLOW_OBJECT, exc))
    try:
        remove_glow_flame()
    except Exception as exc:  # noqa: BLE001
        say("(the flame's helper object %s could not be removed: %s; delete it by hand)" % (FLAME_GLOW_OBJECT, exc))

with open(REPORT, "w", encoding="utf-8") as f:
    f.write("\n".join(report) + "\n")
print("\n".join(report))
