import bpy
import json
import math

# Writes every object's name, type, collection, parent, position, rotation, scale, size and materials to
# OUT. Run it in Blender's Scripting tab; it changes nothing in the scene.
OUT = r"D:\SwitchWaking\SwitchWakerHD\wwhd-mods\blender_layout.json"

objects = []
for o in bpy.data.objects:
    loc = o.matrix_world.translation
    rot = o.matrix_world.to_euler()
    scale = o.matrix_world.to_scale()
    objects.append({
        "name": o.name,
        "type": o.type,
        "collection": o.users_collection[0].name if o.users_collection else "",
        "parent": o.parent.name if o.parent else "",
        "hidden": o.hide_get() if o.name in bpy.context.view_layer.objects else True,
        "location_m": [round(loc.x, 4), round(loc.y, 4), round(loc.z, 4)],
        "rotation_deg": [round(math.degrees(rot.x), 3), round(math.degrees(rot.y), 3), round(math.degrees(rot.z), 3)],
        "scale": [round(scale.x, 4), round(scale.y, 4), round(scale.z, 4)],
        "size_m": [round(v, 4) for v in o.dimensions],
        "materials": sorted({s.material.name for s in o.material_slots if s.material}),
    })

with open(OUT, "w", encoding="utf-8") as f:
    json.dump({"file": bpy.data.filepath, "unit_scale": bpy.context.scene.unit_settings.scale_length, "objects": objects}, f, indent=1)
print("wrote %s (%d objects)" % (OUT, len(objects)))
