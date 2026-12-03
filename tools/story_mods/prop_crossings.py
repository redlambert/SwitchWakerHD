#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""(this fork) Which pieces of a mod's prop models cross a room's own collision: the game's placement check names
only a triangle ("collision native-triangle-1346"); this names the pieces.

Reads the room's collision (room.dzb in sea_RoomNN.szs, as game_piece_model.py reads it) from the player's game
files, and the mod's static world objects (manifest.json: each actor's model GLB, its position) from the mod's edit
folder. Every room triangle near a piece is tested against the piece's triangles (an edge of one through the other).
A crossing of a wall (steeper than 60 degrees) is what the game refuses; a crossing of ground is listed too, with its
height above the model's lowest point (the game allows ground crossings near the model's feet, not 1.5 m above them).
Positions are given in game units and in Blender metres (the room's Blender export: x / 100, -(z - room z) / 100,
y / 100).

usage: prop_crossings.py --game build/sd-game --mod <edit folder> [--triangle 1346]
"""
import argparse
import json
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import notebook_model as base  # noqa: E402
import game_piece_model as gp  # noqa: E402


def room_collision(game, room):
    files = gp.room_files(game, 'sea_Room%d.szs' % room)
    data = files['Room%d.bfres' % room]
    src = base.Bfres(data)
    externals = dict(src.dict(src.rel(0x20 + 4 * 11))) if src.rel(0x20 + 4 * 11) else {}
    gp.require('room.dzb' in externals, 'the room has no collision')
    at = externals['room.dzb']
    return gp.read_dzb(bytes(data[src.rel(at):src.rel(at) + src.u32(at + 4)]))


def glb_objects(path):
    """[(node name, [triangle as 3 points])] in the GLB's own metres (Y up), node transforms applied"""
    with open(path, 'rb') as f:
        b = f.read()
    n = struct.unpack_from('<I', b, 12)[0]
    doc = json.loads(b[20:20 + n])
    bin_at = 20 + n + 8
    def accessor(i):
        a = doc['accessors'][i]
        v = doc['bufferViews'][a['bufferView']]
        o = bin_at + v.get('byteOffset', 0) + a.get('byteOffset', 0)
        k = {'SCALAR': 1, 'VEC3': 3}[a['type']]
        fmt = {5126: 'f', 5125: 'I', 5123: 'H', 5121: 'B'}[a['componentType']]
        stride = v.get('byteStride') or struct.calcsize('<' + fmt) * k
        return [struct.unpack_from('<%d%s' % (k, fmt), b, o + stride * j) for j in range(a['count'])]
    def matrix(node):
        if 'matrix' in node:
            m = node['matrix']
            return [[m[c * 4 + r] for c in range(4)] for r in range(4)]
        t = node.get('translation', [0, 0, 0]); q = node.get('rotation', [0, 0, 0, 1]); s = node.get('scale', [1, 1, 1])
        x, y, z, w = q
        r = [[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
             [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
             [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]
        return [[r[i][0] * s[0], r[i][1] * s[1], r[i][2] * s[2], t[i]] for i in range(3)] + [[0, 0, 0, 1]]
    def mul(a, c):
        return [[sum(a[i][k] * c[k][j] for k in range(4)) for j in range(4)] for i in range(4)]
    out = []
    def walk(i, parent):
        node = doc['nodes'][i]
        m = mul(parent, matrix(node))
        if 'mesh' in node:
            tris = []
            for p in doc['meshes'][node['mesh']]['primitives']:
                pos = [tuple(m[r][0] * v[0] + m[r][1] * v[1] + m[r][2] * v[2] + m[r][3] for r in range(3)) for v in accessor(p['attributes']['POSITION'])]
                idx = [v[0] for v in accessor(p['indices'])] if 'indices' in p else list(range(len(pos)))
                tris += [(pos[idx[k]], pos[idx[k + 1]], pos[idx[k + 2]]) for k in range(0, len(idx) - 2, 3)]
            out.append((node.get('name', 'mesh %d' % i), tris))
        for c in node.get('children', []):
            walk(c, m)
    ident = [[1, 0, 0, 0], [0, 1, 0, 0], [0, 0, 1, 0], [0, 0, 0, 1]]
    if 'nodes' not in doc:  # (meshes without nodes)
        doc['nodes'] = [{'mesh': i, 'name': m.get('name', 'mesh %d' % i)} for i, m in enumerate(doc.get('meshes', []))]
    for scene in doc.get('scenes', [{'nodes': list(range(len(doc['nodes'])))}]):
        for i in scene['nodes']:
            walk(i, ident)
    return out


def sub(a, b): return (a[0] - b[0], a[1] - b[1], a[2] - b[2])
def cross(a, b): return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])
def dot(a, b): return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def segment_hits(p, q, t, slack=0.25):
    """where segment p-q goes through triangle t (game units), more than `slack` from the triangle's plane at both
    ends (the game's touching tolerance): the point, or None"""
    a, b, c = t
    n = cross(sub(b, a), sub(c, a))
    ln = dot(n, n) ** 0.5
    if ln < 1e-9:
        return None
    dp, dq = dot(sub(p, a), n) / ln, dot(sub(q, a), n) / ln
    if dp * dq > 0 or abs(dp) <= slack or abs(dq) <= slack:
        return None  # both ends on one side, or an end resting on the plane (touching)
    s = dp / (dp - dq)
    x = tuple(p[k] + (q[k] - p[k]) * s for k in range(3))
    for u, v in ((a, b), (b, c), (c, a)):
        if dot(cross(sub(v, u), sub(x, u)), n) < 0:
            return None
    return x


def crosses(t1, t2):
    for tri, other in ((t1, t2), (t2, t1)):
        for i in range(3):
            x = segment_hits(tri[i], tri[(i + 1) % 3], other)
            if x:
                return x
    return None


def box(t):
    return [min(p[k] for p in t) for k in range(3)], [max(p[k] for p in t) for k in range(3)]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--game', required=True)
    ap.add_argument('--mod', required=True, help="the mod's edit folder (manifest.json, assets/props)")
    ap.add_argument('--triangle', type=int, help="the room triangle the game's log names (native-triangle-N)")
    args = ap.parse_args()
    with open(os.path.join(args.mod, 'manifest.json'), encoding='utf-8') as f:
        manifest = json.load(f)
    models = {m['id']: m for m in manifest.get('models', [])}
    rooms = {}
    for actor in manifest.get('actors', []):
        if actor.get('kind') != 'mod' or actor.get('model') not in models or actor.get('stage') != 'sea':
            continue
        room = actor['room']
        if room not in rooms:
            rooms[room] = room_collision(args.game, room)
        verts, tris, names, infos, group_info = rooms[room]
        rz = (((room - 1) // 7) - 3) * 100000.0
        rx = (((room - 1) % 7) - 3) * 100000.0
        blender = lambda p: '(%.2f, %.2f, %.2f)' % ((p[0] - rx) / 100, -(p[2] - rz) / 100, p[1] / 100)
        if args.triangle is not None and room == manifest['actors'][0].get('room'):
            a, b, c, info, group = tris[args.triangle]
            t = [verts[a], verts[b], verts[c]]
            n = cross(sub(t[1], t[0]), sub(t[2], t[0]))
            steep = abs(n[1]) / max(dot(n, n) ** 0.5, 1e-9) <= 0.5
            print('room triangle %d (group %s, a %s): corners in Blender %s' % (args.triangle, names[group], 'wall' if steep else 'floor',
                                                                                ', '.join(blender(p) for p in t)))
        pos = actor['position']
        path = os.path.join(args.mod, models[actor['model']]['source'])
        pieces = glb_objects(path)
        lowest = min(p[1] for _, ts in pieces for t in ts for p in t) * 100 + pos['y']
        print('%s (%s):' % (actor['id'], os.path.basename(path)))
        found = 0
        deepest = {}  # wall triangle -> (depth, Blender direction out of the wall)
        allpts = [tuple((pos['x'] + p[0] * 100, pos['y'] + p[1] * 100, pos['z'] + p[2] * 100)) for _, ts in pieces for t in ts for p in t]
        for name, ts in pieces:
            world = [tuple((pos['x'] + p[0] * 100, pos['y'] + p[1] * 100, pos['z'] + p[2] * 100) for p in t) for t in ts]
            if not world:
                continue
            lo = [min(p[k] for t in world for p in t) - 1 for k in range(3)]
            hi = [max(p[k] for t in world for p in t) + 1 for k in range(3)]
            for ti, (a, b, c, info, group) in enumerate(tris):
                rt = (verts[a], verts[b], verts[c])
                rlo, rhi = box(rt)
                if any(rhi[k] < lo[k] or rlo[k] > hi[k] for k in range(3)):
                    continue
                n = cross(sub(rt[1], rt[0]), sub(rt[2], rt[0]))
                ln = dot(n, n) ** 0.5
                if ln < 1e-9:
                    continue
                steep = abs(n[1]) / ln <= 0.5
                for t in world:
                    x = crosses(t, rt)
                    if x:
                        above = x[1] - lowest
                        if not steep and above <= 150 and ti != args.triangle:
                            break  # ground near the model's feet: the game allows it
                        what = 'a WALL' if steep else 'ground %.0f units above the model\'s lowest point' % above
                        if steep:
                            # how far the piece reaches past the wall: its points on the side away from most of the model
                            u = tuple(v / ln for v in n)
                            side = 1 if sum(dot(sub(q, rt[0]), u) for q in allpts) >= 0 else -1
                            depth = max(-side * dot(sub(q, rt[0]), u) for t2 in world for q in t2)
                            what += ', reaching %.0f cm past it' % depth
                            out_dir = (side * u[0], -side * u[2], side * u[1])
                            if depth > deepest.get(ti, (0, None))[0]:
                                deepest[ti] = (depth, out_dir)
                        mark = '  <- the triangle the log names' if ti == args.triangle else ''
                        print('    %s crosses room triangle %d (%s) at %s in Blender%s' % (name, ti, what, blender(x), mark))
                        found += 1
                        break
        if not found:
            print('    no piece crosses the room\'s collision')
        for ti, (depth, d) in deepest.items():
            print('    to clear wall triangle %d: move the pieces at least %.0f cm (plus a few for safety) straight out of the wall, '
                  'Blender direction (%.2f, %.2f, %.2f)' % (ti, depth, d[0], d[1], d[2]))


if __name__ == '__main__':
    main()
