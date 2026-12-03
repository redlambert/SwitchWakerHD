import bpy
import os

# Shows the island's own objects where the game places them, as a reference while you lay out the stall.
# Windfall's export put an Empty at every object of the room ("Fdai FFFFFF08" ...), with no model. For each
# archive in ARCHIVES this finds its exported model (<archive>*.glb, anywhere under SEARCH), imports it once and
# puts a linked copy on each of that archive's Empties, in the collection "Island reference".
# export_dyer_props.py only exports the collections "Collection" and "Dye Stand", so nothing here goes in your mod.
# Run it again after changing ARCHIVES: the old reference copies are replaced.
ARCHIVES = ["Fdai"]
SEARCH = r"D:\SwitchWaking\SwitchWakerHD"
REFERENCE = "Island reference"

ref = bpy.data.collections.get(REFERENCE)
if ref is None:
    ref = bpy.data.collections.new(REFERENCE)
    bpy.context.scene.collection.children.link(ref)
for o in list(ref.objects):
    bpy.data.objects.remove(o, do_unlink=True)


def find_glb(archive):
    hits = []
    for root, _, files in os.walk(SEARCH):
        for f in files:
            if f.lower().endswith(".glb") and f.lower().startswith(archive.lower()):
                hits.append(os.path.join(root, f))
    # the exact name first (Fdai.glb before Fdai_something.glb)
    hits.sort(key=lambda p: (os.path.splitext(os.path.basename(p))[0].lower() != archive.lower(), len(p)))
    return hits


for archive in ARCHIVES:
    spots = [o for o in bpy.data.objects if o.type == "EMPTY" and o.name.split(" ")[0] == archive]
    if not spots:
        print("%s: no Empty of that name in the scene" % archive)
        continue
    hits = find_glb(archive)
    if not hits:
        print("%s: no %s*.glb under %s; export the object first" % (archive, archive, SEARCH))
        continue
    before = set(bpy.data.objects)
    bpy.ops.import_scene.gltf(filepath=hits[0])
    imported = [o for o in bpy.data.objects if o not in before]
    for o in imported:
        for c in list(o.users_collection):
            c.objects.unlink(o)
        ref.objects.link(o)
    roots = [o for o in imported if o.parent is None]
    base = {r: r.matrix_basis.copy() for r in roots}  # the model as imported, about its own origin
    for i, spot in enumerate(spots):
        if i == 0:
            placed = {r: r for r in roots}  # the imported model itself on the first spot
        else:
            copies = {}
            for o in imported:
                c = o.copy()  # a linked copy: the mesh is shared
                ref.objects.link(c)
                copies[o] = c
            for o, c in copies.items():
                if o.parent in copies:
                    c.parent = copies[o.parent]
            placed = {r: copies[r] for r in roots}
        for r, obj in placed.items():
            obj.matrix_world = spot.matrix_world @ base[r]
    print("%s: %s on %d spot(s): %s" % (archive, os.path.basename(hits[0]), len(spots), ", ".join(s.name for s in spots)))
