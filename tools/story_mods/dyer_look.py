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
(texture lightness / render lightness), so the part draws as the edit shows. The dress and the apron share one
colour, so the apron draws as a continuous part of the top.

usage: dyer_look.py --game <game dir with content/> [--out build/sd/switch/wwhd/dyer_look.bin] [--preview DIR]
"""
import argparse
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import game_piece_model as gp  # noqa: E402
import island_texture  # noqa: E402
import npc_textures  # noqa: E402

VERSION = 1
MAGIC = b"DYE1"
ARCHIVE = "Uw"

# part: (texture colour, render colour now, render colour wanted); None as the wanted colour keeps the part
PARTS = {
    "dress":    (0x10699C, 0x0E5177, 0x7D9421),
    "apron":    (0xC5D4E6, 0x95A2AF, None),      # the dress's colour (see SHARED)
    "under":    (0xCD4429, 0x95331E, 0x197A7C),  # the undershirt: sleeves and the skirt's slit
    "hem":      (0x104062, 0x0D314B, 0x401344),
    "skin":     (0xEEDEB4, 0xAFA98A, 0x784825),
    "shoes":    (0x5A4010, 0x3F320B, 0x3A0C0E),
    "bracelet": (0xB48929, 0xBEA344, 0x3C1102),
    "button":   (0xEEE6BD, 0xEEE6BD, None),      # kept as they are
    "hair":     (0xC5A120, 0x967B1A, 0x190C00),
}
SHARED = {"apron": "dress"}  # a part drawn in another part's colour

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


def part_of(texture, x, y, c):
    spec = TEXTURES[texture]
    allowed = spec["parts"]
    for (x0, y0, x1, y1), parts in spec["areas"]:
        if x0 <= x < x1 and y0 <= y < y1:
            allowed = parts
            break
    return min(allowed, key=lambda p: distance(c, rgb(PARTS[p][0])))


def recolour(part, c):
    """a colour of `part` moved to its wanted colour, its lightness against the part's own colour kept"""
    target = TARGET[part]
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
    for by in range(hb):
        for bx in range(wb):
            at = gp.tiled_address(bx, by, p, 128, mode, swizzle) + 8
            c0, c1 = struct.unpack_from("<HH", image, at)
            new = []
            for e in (c0, c1):
                part = part_of(name, bx * 4 + 2, by * 4 + 2, from565(e))
                counts[part] = counts.get(part, 0) + 1
                seen.setdefault(e, {}).setdefault(part, 0)
                seen[e][part] += 1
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
            "game_image": bytes(src.b[data:data + image_size]), "counts": counts}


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
        out += struct.pack("<32sIIIII Q", name.encode(), made["width"], made["height"], made["format"],
                           len(made["image"]), len(made["mip"]), fnv1a64(made["game_image"]))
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
