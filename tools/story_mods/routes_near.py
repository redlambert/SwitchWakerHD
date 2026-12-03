#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""SwitchWakerHD (this fork): the walking routes of the game's villagers near a spot.

A mod's world object is left out when it stands in a villager's way: within 110 units of a route of the room's
or stage's layout (RPAT / PATH), rising more than 30 above it (story_world_placement.cpp). This tool reads those
routes from the player's own game files and prints every route with a point or segment within --radius of the
spot (in game units, x and z), each point's place, and how far the route passes from the spot.

With --glb FILE it writes every route of the room (and the stage's within the room's square) as a red strip for
Blender: 110 units to either side of the route, the space a model may not stand in, a little above the route, in
the coordinates of export_glb.py --stage sea --room N (room-local metres), so it lines up with an exported room.

With --props (a folder of a mod's kit model .glb files placed at --x --y --z, rotation 0) it also prints, for each
model, its footprint in game units and how close the nearest route passes to it, so a shop can be moved clear.

usage: routes_near.py --game GAME --x X --z Z [--y Y] [--stage sea] [--room 11] [--radius 400] [--props FOLDER] [--glb FILE]
example: routes_near.py --game build/sd-game --x 717.2 --y 671.7 --z -203465 --props D:/WWHD-mods/dyer-props
"""
import argparse
import glob
import json
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import notebook_model as base  # noqa: E402
import game_piece_model as gp  # noqa: E402
import export_glb as eg  # noqa: E402

CLEAR = 110.0  # the route's half width and the margin (story_world_placement.cpp: kRouteHalfWidth + margin)
SEA_LEVEL = 20.0  # story_world_placement.cpp kSeaLevel: a route all at or below it is the sea's (boats, swimmers)


def sea_route(pts):
    """the game's rule (sea_route): every point at or below sea level; only a model reaching down to it is in its way"""
    return bool(pts) and all(p[1] <= SEA_LEVEL for p in pts)


def layouts(files):
    """the .dzr / .dzs files of an archive: loose members, or embedded in its BFRES"""
    out = {}
    for name, data in files.items():
        if name.endswith(('.dzr', '.dzs')):
            out[name] = data
        elif name.endswith('.bfres'):
            src = base.Bfres(data)
            for n in ('room.dzr', 'stage.dzs'):
                d = eg.embedded(src, n)
                if d:
                    out[n] = d
    return out


def chunks(b):
    n = struct.unpack_from('>I', b, 0)[0]
    return [(b[4 + i * 12:8 + i * 12].decode('latin-1'),) + struct.unpack_from('>II', b, 8 + i * 12) for i in range(n)]


def routes(b, where):
    cs = chunks(b)
    out = []
    for tag, count, offset in cs:
        if tag not in ('RPAT', 'PATH'):
            continue
        points_tag = 'RPPN' if tag == 'RPAT' else 'PPNT'
        pts = [c for c in cs if c[0] == points_tag]
        if not pts:
            continue
        pbase = pts[0][2]
        for j in range(count):
            at = offset + j * 12
            n = struct.unpack_from('>H', b, at)[0]
            first = struct.unpack_from('>I', b, at + 8)[0]
            points = [struct.unpack_from('>3f', b, pbase + first + k * 16 + 4) for k in range(n)]
            if points:
                out.append(('%s %s:%d' % (where, tag, j), points))
    return out


def seg_dist(px, pz, a, b):
    ax, az, bx, bz = a[0], a[2], b[0], b[2]
    dx, dz = bx - ax, bz - az
    L = dx * dx + dz * dz
    t = 0.0 if L == 0 else max(0.0, min(1.0, ((px - ax) * dx + (pz - az) * dz) / L))
    return math.hypot(px - (ax + t * dx), pz - (az + t * dz))


def rect_seg_dist(x0, z0, x1, z1, a, b):
    """distance in x/z from a segment to a rectangle (0 when they meet)"""
    if any(x0 <= p[0] <= x1 and z0 <= p[2] <= z1 for p in (a, b)):
        return 0.0
    corners = [(x0, z0), (x1, z0), (x1, z1), (x0, z1)]
    best = min(seg_dist(cx, cz, a, b) for cx, cz in corners)
    for k in range(4):
        c, d = corners[k], corners[(k + 1) % 4]
        for p in (a, b):
            best = min(best, seg_dist(p[0], p[2], (c[0], 0, c[1]), (d[0], 0, d[1])))
    return best


def glb_bounds(path):
    with open(path, 'rb') as f:
        data = f.read()
    jlen = struct.unpack_from('<I', data, 12)[0]
    doc = json.loads(data[20:20 + jlen])
    lo, hi = [1e30] * 3, [-1e30] * 3
    for m in doc.get('meshes', []):
        for p in m['primitives']:
            a = doc['accessors'][p['attributes']['POSITION']]
            lo = [min(x, y) for x, y in zip(lo, a['min'])]
            hi = [max(x, y) for x, y in zip(hi, a['max'])]
    return [v * 100 for v in lo], [v * 100 for v in hi]


def strip(pts, half, lift):
    """a flat ribbon `half` to either side of a route's points (x/z), each point `lift` above it: vertices, triangles"""
    verts, tris = [], []
    for k, p in enumerate(pts):
        a = pts[max(k - 1, 0)]
        b = pts[min(k + 1, len(pts) - 1)]
        dx, dz = b[0] - a[0], b[2] - a[2]
        n = math.hypot(dx, dz) or 1.0
        nx, nz = -dz / n * half, dx / n * half
        verts += [(p[0] + nx, p[1] + lift, p[2] + nz), (p[0] - nx, p[1] + lift, p[2] - nz)]
        if k:
            i = 2 * k
            tris += [(i - 2, i - 1, i), (i - 1, i + 1, i)]
    return verts, tris


def write_strips(path, named, origin):
    """a GLB: one red mesh per route strip, in room-local metres (game units / 100, minus the room's origin)"""
    binary = bytearray()
    doc = {'asset': {'version': '2.0', 'generator': 'routes_near.py'}, 'scene': 0, 'scenes': [{'nodes': []}], 'nodes': [],
           'meshes': [], 'accessors': [], 'bufferViews': [], 'buffers': [],
           'materials': [{'name': 'route_keep_clear', 'doubleSided': True,
                          'pbrMetallicRoughness': {'baseColorFactor': [0.9, 0.1, 0.1, 1.0], 'metallicFactor': 0, 'roughnessFactor': 1}}]}
    for name, (verts, tris) in named:
        pos = [((v[0] - origin[0]) / 100.0, (v[1] - origin[1]) / 100.0, (v[2] - origin[2]) / 100.0) for v in verts]
        pb = b''.join(struct.pack('<3f', *v) for v in pos)
        ib = b''.join(struct.pack('<3I', *t) for t in tris)
        views = []
        for data, target in ((pb, 34962), (ib, 34963)):
            binary.extend(b'\0' * (-len(binary) % 4))
            views.append(len(doc['bufferViews']))
            doc['bufferViews'].append({'buffer': 0, 'byteOffset': len(binary), 'byteLength': len(data), 'target': target})
            binary.extend(data)
        lo = [min(v[j] for v in pos) for j in range(3)]
        hi = [max(v[j] for v in pos) for j in range(3)]
        acc = len(doc['accessors'])
        doc['accessors'] += [{'bufferView': views[0], 'componentType': 5126, 'count': len(pos), 'type': 'VEC3', 'min': lo, 'max': hi},
                             {'bufferView': views[1], 'componentType': 5125, 'count': 3 * len(tris), 'type': 'SCALAR'}]
        doc['meshes'].append({'name': name, 'primitives': [{'attributes': {'POSITION': acc}, 'indices': acc + 1, 'material': 0}]})
        doc['scenes'][0]['nodes'].append(len(doc['nodes']))
        doc['nodes'].append({'name': name, 'mesh': len(doc['meshes']) - 1})
    doc['buffers'].append({'byteLength': len(binary)})
    js = json.dumps(doc).encode()
    js += b' ' * (-len(js) % 4)
    binary.extend(b'\0' * (-len(binary) % 4))
    with open(path, 'wb') as f:
        f.write(struct.pack('<4sII', b'glTF', 2, 12 + 8 + len(js) + 8 + len(binary)))
        f.write(struct.pack('<I4s', len(js), b'JSON') + js)
        f.write(struct.pack('<I4s', len(binary), b'BIN\0') + bytes(binary))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--game', required=True)
    ap.add_argument('--x', type=float, required=True)
    ap.add_argument('--z', type=float, required=True)
    ap.add_argument('--y', type=float, default=0.0)
    ap.add_argument('--stage', default='sea')
    ap.add_argument('--room', type=int, default=11)
    ap.add_argument('--radius', type=float, default=400.0)
    ap.add_argument('--props', help='a folder of the kit model .glb files placed at the spot')
    ap.add_argument('--glb', help='write the room\'s routes as red keep-clear strips for Blender (room-local metres)')
    args = ap.parse_args()

    found = []
    for archive, where in (('%s_Room%d.szs' % (args.stage, args.room), 'room'), ('%s_Stage.szs' % args.stage, 'stage')):
        try:
            files = gp.room_files(args.game, archive)
        except Exception as exc:
            print('%s: not read (%s)' % (archive, exc))
            continue
        for name, data in layouts(files).items():
            found += routes(data, where)
    near = []
    for name, pts in found:
        d = min([math.hypot(p[0] - args.x, p[2] - args.z) for p in pts] +
                [seg_dist(args.x, args.z, pts[k], pts[k + 1]) for k in range(len(pts) - 1)])
        if d <= args.radius:
            near.append((d, name, pts))
    print('%d route(s) within %.0f of x %.0f z %.0f' % (len(near), args.radius, args.x, args.z))
    for d, name, pts in sorted(near):
        print('\n%s: passes %.0f from the spot, %d points%s' % (name, d, len(pts),
              ' (a sea route: every point at or below sea level, so only what reaches down to the water is in its way)'
              if sea_route(pts) else ''))
        for k, p in enumerate(pts):
            dd = math.hypot(p[0] - args.x, p[2] - args.z)
            if dd <= args.radius * 2:
                print('  point %d: x %.0f y %.0f z %.0f (%.0f from the spot)' % (k, p[0], p[1], p[2], dd))
    if args.glb:
        origin = eg.sea_origin(args.stage, args.room)
        half_x = 50000.0  # a sea room's square: the stage's routes inside it
        keep = [(n, p) for n, p in found if not sea_route(p) and
                (n.startswith('room') or any(abs(q[0] - origin[0]) <= half_x and abs(q[2] - origin[2]) <= half_x for q in p))]
        named = [(n.replace(' ', '_').replace(':', '_'), strip(p, CLEAR, 5.0)) for n, p in keep if len(p) > 1]
        write_strips(args.glb, named, origin)
        print('\n%d route strip(s) -> %s (import it into the Blender file with the exported room)' % (len(named), args.glb))
    if args.props:
        print('\nmodels at the spot (footprint in game units, nearest route; in the way when nearer than %.0f):' % CLEAR)
        for path in sorted(glob.glob(os.path.join(args.props, '*.glb'))):
            lo, hi = glb_bounds(path)
            x0, x1, z0, z1 = args.x + lo[0], args.x + hi[0], args.z + lo[2], args.z + hi[2]
            best, which = 1e30, ''
            for d, name, pts in near:
                if sea_route(pts) and args.y + lo[1] > SEA_LEVEL:
                    continue  # (the game skips a sea route for a model above the water, as here)
                for k in range(len(pts) - 1):
                    dd = rect_seg_dist(x0, z0, x1, z1, pts[k], pts[k + 1])
                    if dd < best:
                        best, which = dd, name
            print('  %-14s x %.0f..%.0f  z %.0f..%.0f  height %.0f..%.0f  nearest land route %s%s' % (
                os.path.basename(path), x0, x1, z0, z1, args.y + lo[1], args.y + hi[1],
                ('%s %.0f' % (which, best)) if which else 'none within the radius', '  IN THE WAY' if best < CLEAR else ''))


if __name__ == '__main__':
    main()
