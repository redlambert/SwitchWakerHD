#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""SwitchWakerHD (this fork): a game character's textures and their colours, from the player's own game files.

For recolouring a mod's resident (a placed copy of a Windfall townsperson): finds the character's archive (for
example Uw, the bar worker and the man from the bar), decodes the first level of every texture in its models,
writes each one as a PNG into --out (the player's build folder: never commit these, they are the game's art) and
prints, per model, its materials with the textures they sample, and per texture its size, format and main
colours. The colour list is what a recolour needs: which parts of the outfit are separate colours in the texture.

usage: npc_textures.py --game <game dir with content/> [--archive Uw] [--out build/npc-textures]
example: npc_textures.py --game build/sd-game --archive Uw
"""
import argparse
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import game_piece_model as gp  # noqa: E402
import island_texture  # noqa: E402
import notebook_model as base  # noqa: E402

shaderprep = base.shaderprep
FORMATS = {0x31: "BC1", 0x33: "BC3", 0x1A: "RGBA8"}


class Reader:
    """A BFRES read in place (any version the textures decode from; nothing is changed or written back)."""

    def __init__(self, data):
        self.b = bytes(data)

    def u32(self, o): return struct.unpack_from(">I", self.b, o)[0]
    def s32(self, o): return struct.unpack_from(">i", self.b, o)[0]
    def u16(self, o): return struct.unpack_from(">H", self.b, o)[0]

    def rel(self, o):
        v = self.s32(o)
        return o + v if v else 0

    def cstr(self, o): return self.b[o:self.b.index(b"\0", o)].decode(errors="replace")

    def dict(self, o):
        out = []
        if not o:
            return out
        for i in range(1, self.s32(o + 4) + 1):
            e = o + 8 + 16 * i
            out.append((self.cstr(self.rel(e + 8)), self.rel(e + 12)))
        return out


def unpack(raw):
    """the files of an archive (Yaz0-compressed or not): name -> bytes"""
    if raw[:4] == b"Yaz0":
        raw = shaderprep.yaz0(raw)
    if raw[:4] != b"SARC":
        return {}
    return dict(shaderprep.sarc(raw))


def find_archive(game, name):
    """the bytes of the archive named `name` (any extension, any case): a loose file under content/, else a pack member"""
    want = name.lower()
    content = os.path.join(game, "content")
    if not os.path.isdir(content):
        raise SystemExit("no content/ folder in %s" % game)
    packs = []
    for root, _, files in os.walk(content):
        for f in sorted(files):
            stem = f.split(".")[0].lower()
            path = os.path.join(root, f)
            if stem == want and not f.lower().endswith(".pack"):
                with open(path, "rb") as h:
                    return path, h.read()
            if f.lower().endswith(".pack"):
                packs.append(path)
    for path in packs:
        with open(path, "rb") as h:
            members = unpack(h.read())
        for member, data in members.items():
            if os.path.basename(member).split(".")[0].lower() == want:
                return "%s : %s" % (path, member), data
    raise SystemExit("the archive %s is not in your game files" % name)


def main_colours(width, height, rgba, top=10):
    """the texture's most used colours (opaque texels, 4 bits a channel), as (hex, percent)"""
    counts = {}
    total = 0
    for i in range(0, width * height * 4, 4):
        if rgba[i + 3] < 128:
            continue
        key = (rgba[i] >> 4, rgba[i + 1] >> 4, rgba[i + 2] >> 4)
        counts[key] = counts.get(key, 0) + 1
        total += 1
    out = []
    for key, n in sorted(counts.items(), key=lambda kv: -kv[1])[:top]:
        out.append(("%02X%02X%02X" % tuple(c * 17 for c in key), 100.0 * n / max(total, 1)))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--game", required=True, help="the game folder with content/ (for example build/sd-game)")
    ap.add_argument("--archive", default="Uw", help="the character's archive (Uw: the bar worker)")
    ap.add_argument("--out", default=os.path.join("build", "npc-textures"))
    args = ap.parse_args()

    where, raw = find_archive(args.game, args.archive)
    files = unpack(raw)
    print("archive: %s (%d files)" % (where, len(files)))
    out_dir = os.path.join(args.out, args.archive)
    os.makedirs(out_dir, exist_ok=True)
    for fname in sorted(files):
        data = files[fname]
        if data[:4] != b"FRES":
            continue
        src = Reader(data)
        print("\n%s (BFRES %08X)" % (fname, src.u32(4)))
        for model, at in src.dict(src.rel(0x20)):
            try:
                materials = gp.read_model(src, model)[2]
            except Exception as e:  # noqa: BLE001 (a listing tool: report and go on)
                print("  model %s: materials not read (%s)" % (model, e))
                continue
            print("  model %s" % model)
            for mname, mat in materials:
                refs = src.rel(mat + 0x28)
                tex = [src.cstr(src.rel(refs + 8 * i)) for i in range(src.b[mat + 0x10])]
                print("    material %-24s textures: %s" % (mname, ", ".join(tex) or "(none)"))
        for tname, tex in src.dict(src.rel(0x24)):
            fmt = src.u32(tex + 4 + 0x14) & 0xFF
            try:
                width, height, rgba = island_texture.decode(src, tex)
            except Exception as e:  # noqa: BLE001
                print("  texture %s: %s, not decoded (%s)" % (tname, FORMATS.get(fmt, hex(fmt)), e))
                continue
            png_path = os.path.join(out_dir, "%s.png" % tname)
            with open(png_path, "wb") as h:
                h.write(island_texture.png(width, height, rgba))
            print("  texture %s: %dx%d %s -> %s" % (tname, width, height, FORMATS.get(fmt, hex(fmt)), png_path))
            for hexc, pct in main_colours(width, height, rgba):
                print("      %s %5.1f%%" % (hexc, pct))
    print("\nThe PNGs are your game's own art: keep them in your build folder and never commit them.")


if __name__ == "__main__":
    main()
