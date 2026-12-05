import bpy
import bmesh
from mathutils import Vector

# Cuts away the parts of your pieces that go into one of Windfall's walls: everything behind the wall's surface (it
# is hidden inside the wall in the game anyway), so the game's placement check finds nothing going through it.
# The wall is the room's collision triangle the game named (native-triangle-1346), its corners in Blender as
# prop_crossings.py printed them. The cut is made 5 mm in front of the wall (the game counts up to 2.5 mm as touching).
# Only the pieces in COLLECTIONS that reach behind the wall within its span are cut. Ctrl+Z undoes it.
WALL = (Vector((37.83, 17.12, 4.41)), Vector((29.44, 14.75, 11.99)), Vector((29.17, 14.67, 4.46)))
COLLECTIONS = ("Collection", "Dye Stand")
GAP = 0.005          # metres in front of the wall
FRONT = "Cylinder"   # something standing in front of the wall (the dyer's stand-in): which side is "in front"

a, b, c = WALL
normal = (b - a).cross(c - a).normalized()
front = bpy.data.objects.get(FRONT)
if front and normal.dot(front.matrix_world.translation - a) < 0:
    normal = -normal
point = a + normal * GAP
# the wall's span along it and up it, to leave alone pieces beyond its ends
along = (a - c).normalized()
span = sorted(along.dot(p - c) for p in WALL)
heights = sorted(p.z for p in WALL)

if bpy.context.object and bpy.context.object.mode != "OBJECT":
    bpy.ops.object.mode_set(mode="OBJECT")
cut = []
for o in bpy.data.objects:
    if o.type != "MESH" or not any(col.name in COLLECTIONS for col in o.users_collection):
        continue
    m = o.matrix_world
    behind = [m @ v.co for v in o.data.vertices
              if normal.dot(m @ v.co - point) < 0
              and span[0] - 0.05 <= along.dot(m @ v.co - c) <= span[-1] + 0.05
              and heights[0] - 0.05 <= (m @ v.co).z <= heights[-1] + 0.05]
    if not behind:
        continue
    if o.data.users > 1:
        o.data = o.data.copy()  # its own mesh, so a linked copy elsewhere isn't cut too
    inv = m.inverted()
    local_point = inv @ point
    local_normal = (m.to_3x3().transposed() @ normal).normalized()
    bm = bmesh.new()
    bm.from_mesh(o.data)
    before = len(bm.verts)
    bmesh.ops.bisect_plane(bm, geom=bm.verts[:] + bm.edges[:] + bm.faces[:], plane_co=local_point,
                           plane_no=local_normal, clear_inner=True)
    bm.to_mesh(o.data)
    o.data.update()
    after = len(bm.verts)
    bm.free()
    cut.append("%s (%d points behind the wall; %d -> %d points)" % (o.name, len(behind), before, after))

print("cut at the wall: %d piece(s)" % len(cut))
for line in cut:
    print("  " + line)
