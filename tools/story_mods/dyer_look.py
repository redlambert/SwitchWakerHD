#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""SwitchWakerHD (this fork): the dyer's own colours, made from the player's own game files.

Link's look places the dyer as a copy of the bar worker (resident uw1). Her textures (uw01_body, uw01_face in
Uw.bfres) are shared by every copy, so the port gives her the dyer's colours only while Link is outdoors (stage
"sea", where the dyer stands) and puts the game's own colours back everywhere else, the bar included
(runtime/src/mods/dyer_look.cpp).

This tool reads the two textures from the player's game files, recolours a copy of each (the BC colour endpoints
of every block, the way link_masks.h tints Link: a part's painted shading is kept, only its colour moves) and
writes them to --out (dyer_look.bin, copied next to wwhd.nro on the SD card). Nothing from the game is committed:
the file is the player's own build output. --preview also writes the recoloured textures as PNGs to look at.

The scheme: each part's colour as the game draws it (a render of the bar worker) and as wanted (the player's
edit of that render). The texture colour wanted is the render colour scaled by the part's own light factor
(texture lightness / render lightness), so the part draws as the edit shows. The dress, the apron and the buttons
share one colour (the robe), so the apron draws as a continuous part of it.

The trim: the robe's texels within a few texels of the undershirt or the hem, in the right half of uw01_body (the
robe's front opening from the collar past the slit, and the skirt above the hem; the undershirt elsewhere is the
sleeves, which have none), and a strip down the top's front over its buttons, are drawn in the trim's colour, texel by texel: the blocks the band touches are decoded,
painted and packed again. Only the full-size level gets the band; the smaller mip levels (the dyer seen from far
away) keep the robe's colour.

Your own painting: --original DIR writes the game's own textures (the bar worker as she is) as PNGs to start from.
--paint DIR takes <texture>.png from DIR (uw01_body.png, uw01_face.png: an --original or --preview PNG painted over, 8-bit RGB or RGBA, the same size) as that texture's full-size level, packed block by block;
its transparency is the game's, whatever the PNG's alpha. A texture with no PNG there is made from the scheme. The
smaller mip levels (the dyer seen from far away) are your painting too, shrunk: each level's place in the file is
worked out and checked against the game's own texture first (its own smaller levels must match its full-size level
shrunk the same way), and only a level that checks out is replaced. A level that doesn't keeps a simpler stand-in:
each part takes the average colour you painted it. The output says which each level got.

usage: dyer_look.py --game <game dir with content/> [--out build/sd/switch/wwhd/dyer_look.bin] [--preview DIR]
                    [--original DIR] [--paint DIR]
"""
import argparse
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import game_piece_model as gp  # noqa: E402
import notebook_model  # noqa: E402
import island_texture  # noqa: E402
import npc_textures  # noqa: E402

VERSION = 2   # 2 (Dec 3 2026): each texture also says how many of its levels to draw (0: all)
MAGIC = b"DYE1"
ARCHIVE = "Uw"

# part: (texture colour, render colour now, render colour wanted); None as the wanted colour keeps the part
PARTS = {
    "dress":    (0x10699C, 0x0E5177, 0x431755),  # the robe (Dec 1 2026 scheme: TWW_Gillian_Model edit)
    "apron":    (0xC5D4E6, 0x95A2AF, None),      # the robe's colour (see SHARED)
    "under":    (0xCD4429, 0x95331E, 0x7C1A49),  # the undershirt: sleeves and the skirt's slit
    "hem":      (0x104062, 0x0D314B, 0x0E464C),
    "skin":     (0xEEDEB4, 0xAFA98A, 0x844D26),
    "shoes":    (0x5A4010, 0x3F320B, 0x400E12),
    "bracelet": (0xB48929, 0xBEA344, 0x4F1B00),
    "button":   (0xEEE6BD, 0xEEE6BD, None),      # the robe's colour (see SHARED)
    "hair":     (0xC5A120, 0x967B1A, 0x612707),
}
SHARED = {"apron": "dress", "button": "dress"}  # a part drawn in another part's colour

# the trim: the render colour wanted, the parts it is painted on, and how near (in 4x4 blocks) to which parts
TRIM = {
    "colour": 0x68437F,
    "on": ("dress", "apron"),
    "next_to": {"under": 5, "hem": 8},  # band width in texels
    "texture": "uw01_body",
    "area": (128, 0, 256, 256),         # x0, y0, x1, y1: the robe's front and skirt
    # whole strips in the trim's colour (x0, y0, x1, y1): the top's front, over its buttons
    "strips": [(26, 0, 56, 256)],
    "strip_on": ("dress", "apron", "button"),
}

# per texture: the parts its colours may be, and areas (texels, x0, y0, x1, y1) where only some parts are
TEXTURES = {
    "uw01_body": {
        "parts": ["dress", "apron", "under", "hem", "skin", "shoes"],
        "areas": [
            ((24, 160, 56, 236), ["dress", "under", "button"]),  # the dress's buttons (their cream is the skin's)
            ((60, 220, 128, 256), ["bracelet"]),                 # the bracelet (its dark gold is near the shoes' brown)
            ((56, 220, 60, 256), ["dress", "bracelet"]),         # its edge against the dress
        ],
    },
    "uw01_face": {"parts": ["skin", "hair"], "areas": []},
}


def rgb(c):
    return ((c >> 16) & 255, (c >> 8) & 255, c & 255)


def lum(c):
    return 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2]


def lab(c):
    def lin(v):
        v /= 255.0
        return v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4
    r, g, b = (lin(v) for v in c)
    x = (0.4124 * r + 0.3576 * g + 0.1805 * b) / 0.95047
    y = 0.2126 * r + 0.7152 * g + 0.0722 * b
    z = (0.0193 * r + 0.1192 * g + 0.9505 * b) / 1.08883
    f = lambda t: t ** (1 / 3) if t > 0.008856 else 7.787 * t + 16 / 116
    fx, fy, fz = f(x), f(y), f(z)
    return 116 * fy - 16, 500 * (fx - fy), 200 * (fy - fz)


def distance(a, b):
    """parts differ in hue and chroma; painted shading changes lightness, so lightness weighs less"""
    la, lb = lab(a), lab(b)
    return math.sqrt(0.25 * (la[0] - lb[0]) ** 2 + (la[1] - lb[1]) ** 2 + (la[2] - lb[2]) ** 2)


def wanted_texture_colour(part):
    """the texture colour that draws as the wanted render colour (None: the part is kept)"""
    source = SHARED.get(part, part)
    tex, now, want = (rgb(v) if v is not None else None for v in PARTS[source])
    if want is None:
        return None
    k = lum(tex) / max(lum(now), 1.0)
    return tuple(min(255.0, v * k) for v in want)


TARGET = {p: wanted_texture_colour(p) for p in PARTS}


def trim_target(part):
    """the texture colour that draws as the trim's colour on `part` (the robe's light factor)"""
    source = SHARED.get(part, part)
    tex, now = rgb(PARTS[source][0]), rgb(PARTS[source][1])
    k = lum(tex) / max(lum(now), 1.0)
    return tuple(min(255.0, v * k) for v in rgb(TRIM["colour"]))


def part_of(texture, x, y, c):
    spec = TEXTURES[texture]
    allowed = spec["parts"]
    for (x0, y0, x1, y1), parts in spec["areas"]:
        if x0 <= x < x1 and y0 <= y < y1:
            allowed = parts
            break
    return min(allowed, key=lambda p: distance(c, rgb(PARTS[p][0])))


def recolour(part, c, target=None):
    """a colour of `part` moved to its wanted colour (or `target`), its lightness against the part's own colour kept"""
    target = TARGET[part] if target is None else target
    if target is None:
        return c
    ratio = lum(c) / max(lum(rgb(PARTS[part][0])), 1.0)
    return tuple(int(round(min(255.0, v * ratio))) for v in target)


# ---- BC colour blocks ---------------------------------------------------------------------------------------

def from565(v):
    return (((v >> 11) & 31) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31)


def to565(c):
    r, g, b = (max(0, min(255, int(v))) for v in c)
    return ((r * 31 + 127) // 255) << 11 | ((g * 63 + 127) // 255) << 5 | ((b * 31 + 127) // 255)


def put_block(block, at, c0, c1):
    """new endpoints into a BC colour block, the block's mode (c0 > c1: four colours) and look kept"""
    old0, old1, bits = struct.unpack_from("<HHI", block, at)
    four = old0 > old1
    if four:
        if c0 == c1:
            c1 = c1 - 1 if c1 else c1
            if c0 == c1:
                c0 += 1
        if c0 < c1:  # swap: indices 0 <-> 1 and 2 <-> 3
            c0, c1 = c1, c0
            bits = sum(((((bits >> (2 * i)) & 3) ^ 1) << (2 * i)) for i in range(16))
    elif c0 > c1:  # three colours and transparent: swap, indices 0 <-> 1 (2 the middle, 3 transparent, stay)
        c0, c1 = c1, c0
        out = 0
        for i in range(16):
            v = (bits >> (2 * i)) & 3
            out |= ({0: 1, 1: 0}.get(v, v)) << (2 * i)
        bits = out
    struct.pack_into("<HHI", block, at, c0, c1, bits)


def block_texels(block, at):
    """the 16 colours of a BC3 colour block (always four colours), row by row"""
    c0, c1, bits = struct.unpack_from("<HHI", block, at)
    a, b = from565(c0), from565(c1)
    pal = [a, b, tuple((2 * a[k] + b[k]) / 3 for k in range(3)), tuple((a[k] + 2 * b[k]) / 3 for k in range(3))]
    return [pal[(bits >> (2 * i)) & 3] for i in range(16)]


def pack_block(block, at, texels):
    """16 colours into a BC3 colour block: the two farthest apart as the endpoints, each texel its nearest of four"""
    q = [to565(c) for c in texels]
    cols = [from565(v) for v in q]
    best = (-1, 0, 0)
    for i in range(16):
        for j in range(i + 1, 16):
            dd = sum((cols[i][k] - cols[j][k]) ** 2 for k in range(3))
            if dd > best[0]:
                best = (dd, i, j)
    e0, e1 = q[best[1]], q[best[2]]
    if e0 < e1:
        e0, e1 = e1, e0
    if e0 == e1:
        e1 = e0 - 1 if e0 else e0
        if e0 == e1:
            e0 += 1
    a, b = from565(e0), from565(e1)
    pal = [a, b, tuple((2 * a[k] + b[k]) / 3 for k in range(3)), tuple((a[k] + 2 * b[k]) / 3 for k in range(3))]
    bits = 0
    for i, c in enumerate(texels):
        idx = min(range(4), key=lambda n: sum((pal[n][k] - c[k]) ** 2 for k in range(3)))
        bits |= idx << (2 * i)
    struct.pack_into("<HHI", block, at, e0, e1, bits)


def band_texel(band, x, y):
    return (x, y) in band["texels"]


def trim_band(image, grid, pitch, mode, swizzle, name):
    """the blocks the trim touches ((bx, by) -> [(colour, part)] of their 16 texels) and, under "texels", the
    texels of the band: the robe's texels in TRIM's area within its width of an undershirt or hem texel there"""
    x0, y0, x1, y1 = TRIM["area"]
    inside = lambda bx, by, r: r[0] - 4 < bx * 4 < r[2] and r[1] - 4 < by * 4 < r[3]
    parts = {}
    for (bx, by), (at, _) in grid.items():
        if not (inside(bx, by, TRIM["area"]) or any(inside(bx, by, r) for r in TRIM["strips"])):
            continue
        for i, c in enumerate(block_texels(image, at)):
            x, y = bx * 4 + i % 4, by * 4 + i // 4
            parts[x, y] = (c, part_of(name, x, y, c))
    texels = set()
    for (x, y), (_, part) in parts.items():
        if part in TRIM["strip_on"] and any(r[0] <= x < r[2] and r[1] <= y < r[3] for r in TRIM["strips"]):
            texels.add((x, y))
        if not (x0 <= x < x1 and y0 <= y < y1) or part not in TRIM["next_to"]:
            continue
        # an edge texel of the undershirt or the hem: one of its neighbours is the robe
        if not any(parts.get((x + dx, y + dy), (0, None))[1] in TRIM["on"] for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1))):
            continue
        r = TRIM["next_to"][part]
        for dy in range(-r, r + 1):
            for dx in range(-r, r + 1):
                if dx * dx + dy * dy <= r * r:
                    t = parts.get((x + dx, y + dy))
                    if t and t[1] in TRIM["on"] and x0 <= x + dx < x1 and y0 <= y + dy < y1:
                        texels.add((x + dx, y + dy))
    band = {"texels": texels}
    for (x, y) in texels:
        bx, by = x // 4, y // 4
        if (bx, by) not in band:
            band[bx, by] = [parts[bx * 4 + i % 4, by * 4 + i // 4] for i in range(16)]
    return band


def recolour_texture(src, tex, name):
    """the recoloured image and mip bytes of a BC3 texture, and the counts of endpoints per part"""
    surf = tex + 4
    width, height, fmt, mode, swizzle, pitch = (src.u32(surf + 4), src.u32(surf + 8), src.u32(surf + 0x14),
                                               src.u32(surf + 0x30), src.u32(surf + 0x34), src.u32(surf + 0x3C))
    image_size, mip_size = src.u32(surf + 0x20), src.u32(surf + 0x28)
    gp.require(fmt & 0xFF == 0x33, "%s is not BC3 as expected" % name)
    data, mips = src.rel(tex + 0xB0), src.rel(tex + 0xB4)
    image = bytearray(src.b[data:data + image_size])
    mip = bytearray(src.b[mips:mips + mip_size]) if mip_size and mips else bytearray()
    wb, hb = width // 4, height // 4
    p = pitch if mode == 1 else -(-wb // 32) * 32
    counts = {}
    seen = {}  # level-0 endpoint (565) -> part votes, for the mip levels
    # first the parts of every block's two endpoints, so the trim can look at the blocks around one
    grid = {}
    for by in range(hb):
        for bx in range(wb):
            at = gp.tiled_address(bx, by, p, 128, mode, swizzle) + 8
            c0, c1 = struct.unpack_from("<HH", image, at)
            grid[bx, by] = (at, [(e, part_of(name, bx * 4 + 2, by * 4 + 2, from565(e))) for e in (c0, c1)])

    trimmed = name == TRIM["texture"]
    band = trim_band(image, grid, p, mode, swizzle, name) if trimmed else {}
    targets = {q: trim_target(q) for q in TRIM["strip_on"]}
    for (bx, by), (at, ends) in grid.items():
        for e, part in ends:
            seen.setdefault(e, {}).setdefault(part, 0)
            seen[e][part] += 1
        if (bx, by) in band:
            texels = []
            for i, (c, part) in enumerate(band[bx, by]):
                x, y = bx * 4 + i % 4, by * 4 + i // 4
                if part in TRIM["strip_on"] and band_texel(band, x, y):
                    counts["trim"] = counts.get("trim", 0) + 1
                    texels.append(recolour(part, c, targets[part]))
                else:
                    counts[part] = counts.get(part, 0) + 1
                    texels.append(recolour(part, c))
            pack_block(image, at, texels)
            continue
        new = []
        for e, part in ends:
            counts[part] = counts.get(part, 0) + 1
            new.append(to565(recolour(part, from565(e))))
        put_block(image, at, new[0], new[1])
    level0 = {e: max(v.items(), key=lambda kv: kv[1])[0] for e, v in seen.items()}
    keys = list(level0)
    for at in range(8, len(mip) - 7, 16):  # the mip levels: every block, its part from the nearest level-0 endpoint
        c0, c1 = struct.unpack_from("<HH", mip, at)
        new = []
        for e in (c0, c1):
            if e in level0:
                part = level0[e]
            else:
                ce = from565(e)
                near = min(keys, key=lambda k: sum((a - b) ** 2 for a, b in zip(from565(k), ce)))
                part = level0[near]
            new.append(to565(recolour(part, from565(e))))
        put_block(mip, at, new[0], new[1])
    return {"width": width, "height": height, "format": fmt, "image": bytes(image), "mip": bytes(mip),
            "game_image": bytes(src.b[data:data + image_size]), "counts": counts,
            "game_mip": bytes(src.b[mips:mips + mip_size]) if mip_size and mips else b"", "level0": level0}


def mip_place(x, y, pitch_blocks):
    """a BC block's byte offset in a 1D-tiled (micro-tiled, 8x8 blocks) level: 16 bytes per block"""
    tile = (y // 8) * (pitch_blocks // 8) + x // 8
    i = (x & 1) | ((y & 1) << 1) | (((x >> 1) & 1) << 2) | (((y >> 1) & 1) << 3) | (((x >> 2) & 1) << 4) | (((y >> 2) & 1) << 5)
    return tile * 1024 + i * 16


def shrink(rgb_at, w, h, k):
    """a (w >> k) x (h >> k) picture, each texel the average of its 2^k x 2^k texels of rgb_at(x, y)"""
    n = 1 << k
    lw, lh = max(1, w >> k), max(1, h >> k)
    out = {}
    for y in range(lh):
        for x in range(lw):
            acc = [0.0, 0.0, 0.0]
            for dy in range(n):
                for dx in range(n):
                    c = rgb_at(min(w - 1, x * n + dx), min(h - 1, y * n + dy))
                    for q in range(3):
                        acc[q] += c[q]
            out[x, y] = tuple(v / (n * n) for v in acc)
    return lw, lh, out


def mip_levels(src, tex, made, game_texels):
    """each smaller level's layout in the mip bytes, found by trying the GX2 layouts and keeping the one whose
    decoded game colours match the game's full-size level shrunk: (level, w, h, offset, place(bx, by)) or the
    level with its best error when none matches"""
    surf = tex + 4
    w, h = made["width"], made["height"]
    levels = src.u32(surf + 0x10)
    mode, swizzle = src.u32(surf + 0x30), src.u32(surf + 0x34)
    offsets = [src.u32(surf + 0x40 + 4 * i) for i in range(13)]
    mip = made["game_mip"]
    found = []
    for k in range(1, max(1, levels)):
        lw, lh, ref = shrink(lambda x, y: game_texels[x, y], w, h, k)
        wb, hb = max(1, -(-lw // 4)), max(1, -(-lh // 4))
        starts = sorted({0 if k == 1 else offsets[k - 1], offsets[k - 1]})
        layouts = []
        for align in (32, 16, 8):
            pb = -(-wb // align) * align
            for sw in sorted({swizzle, 0}):
                layouts.append(("2D pitch %d swizzle %X" % (pb, sw), lambda bx, by, pb=pb, sw=sw: gp.tiled_address(bx, by, pb, 128, mode, sw)))
            # (Dec 3 2026) a level narrower than a macro tile (32 blocks) is 1D tiled, its 8x8-block micro tiles in the
            # 128-bit element order (tiled_address mode 2); the older candidate below used another order, so her
            # face's 64, 32 and 16 px levels never matched and kept average colours
            layouts.append(("1D tiled pitch %d" % pb, lambda bx, by, pb=pb: gp.tiled_address(bx, by, pb, 128, 2, 0)))
            layouts.append(("1D pitch %d" % pb, lambda bx, by, pb=pb: mip_place(bx, by, pb)))
        best = (1e9, None)
        for start in starts:
            for name, place in layouts:
                err, n = 0.0, 0
                try:
                    for by in range(hb):
                        for bx in range(wb):
                            at = start + place(bx, by)
                            if at + 16 > len(mip):
                                raise IndexError
                            got = block_texels(mip, at + 8)
                            for i in range(16):
                                x, y = bx * 4 + i % 4, by * 4 + i // 4
                                if (x, y) in ref:
                                    err += sum(abs(got[i][q] - ref[x, y][q]) for q in range(3)) / 3
                                    n += 1
                except (IndexError, Exception):
                    continue
                if n and err / n < best[0]:
                    best = (err / n, (start, name, place))
        found.append((k, lw, lh, wb, hb, best))
    return found


def paint_texture(src, tex, made, path):
    """your PNG as the texture's full-size level: every block's colour packed from its 16 texels, its alpha kept"""
    w, h, rgba = notebook_model.decode_png(open(path, "rb").read())
    gp.require((w, h) == (made["width"], made["height"]), "%s is %dx%d; the texture is %dx%d" % (path, w, h, made["width"], made["height"]))
    surf = tex + 4
    mode, swizzle, pitch = src.u32(surf + 0x30), src.u32(surf + 0x34), src.u32(surf + 0x3C)
    wb, hb = w // 4, h // 4
    p = pitch if mode == 1 else -(-wb // 32) * 32
    image = bytearray(made["image"])
    for by in range(hb):
        for bx in range(wb):
            texels = []
            for i in range(16):
                at = ((by * 4 + i // 4) * w + bx * 4 + i % 4) * 4
                texels.append(tuple(rgba[at:at + 3]))
            pack_block(image, gp.tiled_address(bx, by, p, 128, mode, swizzle) + 8, texels)
    made["image"] = bytes(image)
    made["counts"] = {"painted blocks": wb * hb}
    # the mip levels: each part's average painted colour, the part found on the game's own full-size level
    game = made["game_image"]
    sums = {}
    for by in range(hb):
        for bx in range(wb):
            for i, c in enumerate(block_texels(game, gp.tiled_address(bx, by, p, 128, mode, swizzle) + 8)):
                x, y = bx * 4 + i % 4, by * 4 + i // 4
                part = part_of(made["name"], x, y, c)
                at = (y * w + x) * 4
                s = sums.setdefault(part, [0, 0, 0, 0])
                for k in range(3):
                    s[k] += rgba[at + k]
                s[3] += 1
    painted = {part: tuple(v[k] / v[3] for k in range(3)) for part, v in sums.items() if v[3]}
    level0, keys = made["level0"], list(made["level0"])
    mip = bytearray(made["game_mip"])
    for at in range(8, len(mip) - 7, 16):
        c0, c1 = struct.unpack_from("<HH", mip, at)
        new = []
        for e in (c0, c1):
            if e in level0:
                part = level0[e]
            else:
                ce = from565(e)
                part = level0[min(keys, key=lambda k: sum((a - b) ** 2 for a, b in zip(from565(k), ce)))]
            new.append(to565(recolour(part, from565(e), painted.get(part))))
        put_block(mip, at, new[0], new[1])
    # the levels that check out: your painting shrunk, packed block by block (the game's alpha kept)
    game_texels = {}
    for by in range(hb):
        for bx in range(wb):
            for i, c in enumerate(block_texels(game, gp.tiled_address(bx, by, p, 128, mode, swizzle) + 8)):
                game_texels[bx * 4 + i % 4, by * 4 + i // 4] = c
    paint_at = lambda x, y: tuple(rgba[(y * w + x) * 4 + q] for q in range(3))
    made["levels"] = []
    made["draw_levels"] = 0   # all of them, unless a level keeps average colours: then the levels above it only
    for k, lw, lh, lwb, lhb, (err, layout) in mip_levels(src, tex, made, game_texels):
        if layout is None or err > 12:
            made["levels"].append("level %d (%dx%d): not matched (best error %.1f), average colours" % (k, lw, lh, err))
            if not made["draw_levels"]:
                made["draw_levels"] = k
            continue
        start, name, place = layout
        _, _, small = shrink(paint_at, w, h, k)
        for by in range(lhb):
            for bx in range(lwb):
                texels = [small.get((min(lw - 1, bx * 4 + i % 4), min(lh - 1, by * 4 + i // 4)), (0, 0, 0)) for i in range(16)]
                pack_block(mip, start + place(bx, by) + 8, texels)
        made["levels"].append("level %d (%dx%d): your painting (%s at %d, game's own matched with error %.1f)" % (k, lw, lh, name, start, err))
    made["mip"] = bytes(mip)
    for part, c in sorted(painted.items()):
        made["counts"]["far away %s #%02X%02X%02X" % (part, *(int(round(v)) for v in c))] = sums[part][3]


def fnv1a64(data):
    h = 0xCBF29CE484222325
    for b in data:
        h = ((h ^ b) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


def preview_png(src, tex, made, path):
    """the recoloured level 0 as a PNG (decoded the way the island textures are)"""
    class View:
        pass
    v = npc_textures.Reader(bytearray(src.b))
    data = src.rel(tex + 0xB0)
    b = bytearray(src.b)
    b[data:data + len(made["image"])] = made["image"]
    v.b = bytes(b)
    w, h, rgba = island_texture.decode(v, tex)
    with open(path, "wb") as f:
        f.write(island_texture.png(w, h, rgba))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--game", required=True, help="the game folder with content/ (for example build/sd-game)")
    ap.add_argument("--out", default=os.path.join("build", "sd", "switch", "wwhd", "dyer_look.bin"))
    ap.add_argument("--preview", help="also write the recoloured textures as PNGs into this folder")
    ap.add_argument("--original", help="also write the game's own textures (not recoloured) as PNGs into this folder")
    ap.add_argument("--paint", help="a folder with your own <texture>.png to use instead of the scheme's")
    args = ap.parse_args()

    where, raw = npc_textures.find_archive(args.game, ARCHIVE)
    files = npc_textures.unpack(raw)
    bfres = next((d for n, d in files.items() if d[:4] == b"FRES"), None)
    gp.require(bfres is not None, "no models in %s" % where)
    src = npc_textures.Reader(bfres)
    textures = dict(src.dict(src.rel(0x24)))
    out = bytearray(MAGIC + struct.pack("<II", VERSION, len(TEXTURES)))
    for name in TEXTURES:
        gp.require(name in textures, "%s is not in %s" % (name, where))
        made = recolour_texture(src, textures[name], name)
        made["name"] = name
        if args.original:
            os.makedirs(args.original, exist_ok=True)
            preview_png(src, textures[name], {"image": made["game_image"]}, os.path.join(args.original, name + ".png"))
        painted = os.path.join(args.paint, name + ".png") if args.paint else None
        if painted and os.path.isfile(painted):
            paint_texture(src, textures[name], made, painted)
            print("%s: your painting %s" % (name, painted))
            for line in made.get("levels", []):
                print("    far away, " + line)
        out += struct.pack("<32sIIIII QI", name.encode(), made["width"], made["height"], made["format"],
                           len(made["image"]), len(made["mip"]), fnv1a64(made["game_image"]), made.get("draw_levels", 0))
        if made.get("draw_levels"):
            print("    drawn from its %d largest level(s) only: the next one keeps average colours" % made["draw_levels"])
        elif painted and os.path.isfile(painted):
            print("    every level is your painting: all drawn")
        out += made["image"] + made["mip"]
        parts = ", ".join("%s %d" % kv for kv in sorted(made["counts"].items()))
        print("%s: %dx%d, colour endpoints by part: %s" % (name, made["width"], made["height"], parts))
        if args.preview:
            os.makedirs(args.preview, exist_ok=True)
            preview_png(src, textures[name], made, os.path.join(args.preview, name + ".png"))
    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    with open(args.out, "wb") as f:
        f.write(out)
    print("wrote %s (%d bytes): copy it next to wwhd.nro (switch/wwhd/ on the SD card)" % (args.out, len(out)))


if __name__ == "__main__":
    main()
