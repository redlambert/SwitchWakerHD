#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""SwitchWakerHD (this fork): save every water, lava, poison / swamp and other liquid texture of the player's own
game as PNG files, with a list of where each one is used.

Walks the game's content/ folder: every loose archive (.szs / .sarc: rooms, stages and objects) and every member of
every .pack, each archive name once. In each model file (BFRES) it reads every material's name and the names of the
textures it samples, and sorts a material into a kind when one of those names says what it is:

  water    mizu (water), umi (sea), nagare (current), taki (waterfall), sibuki / shibuki (spray), kiwa (shore edge),
           awa (foam), suimen (water surface), ike (pond), izumi (spring), mizuumi (lake), water, wave, river,
           sea, lake, pond, splash
  lava     yogan / yougan (lava), magma, lava
  poison   doku (poison), numa (swamp), dokunuma, dokumizu, doro (mud), hedoro (sludge), poison, swamp, bog, mud,
           ooze, sludge
  moving   none of those words, but the file's texture SRT animation moves the material: liquids the names don't
           give away, and other moving textures (clouds, light beams), to look through by eye

A word counts only as a whole part of the name (split at _ - . digits and lower-to-upper case changes), so "mizu"
matches SC_01_mizu_v but "umi" doesn't match "lumi". Names are the game's own, so a few matches will be something
else (bin_nami_v is a bottle's wave pattern); the list shows the material each texture came from to judge by.

The colour of most water isn't in a texture (the pictures are the white swirls and foam): it's in each material's
colour settings (shader parameters such as mat_color0, amb_color0, konst0). <out>/materials.csv lists every sorted
material once per archive with all its parameters: their numbers, and a hex code for each that is a colour (3 or 4
numbers from 0 to 1).

Each texture is saved once, at full size, in <out>/<kind>/<texture>.png; the same name with different pixels gets
<texture>__2.png and so on. <out>/index.csv has one row per saved texture: kind, file, size, animated (the room
moves it), the materials that use it and the archives it is in.

The output is the player's own copy of the game's textures: a reference to look at and to use in his own scenes,
never for sharing or committing.

usage: export_liquids.py --game GAME_DIR [--out ui-export/liquids] [--only TEXT]
example: export_liquids.py --game build/sd-game
"""
import argparse
import csv
import os
import re
import struct
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import export_glb as eg  # noqa: E402
import notebook_model as base  # noqa: E402
import npc_textures as npc  # noqa: E402

ARCHIVE_EXTENSIONS = (".szs", ".sarc")

KINDS = (
    ("water", {"mizu", "umi", "nagare", "taki", "sibuki", "shibuki", "kiwa", "awa", "suimen", "ike", "izumi",
               "mizuumi", "water", "wave", "waves", "river", "sea", "lake", "pond", "splash"}),
    ("lava", {"yogan", "yougan", "magma", "lava"}),
    ("poison", {"doku", "numa", "dokunuma", "dokumizu", "doro", "hedoro", "poison", "swamp", "bog", "mud", "ooze", "sludge"}),
)
MOVING = "moving"


def words(name):
    """the lower-case words of a game name: split at _ - . spaces and digits, and where lower case turns to upper"""
    name = re.sub(r"([a-z])([A-Z])", r"\1 \2", name or "")
    return [w for w in re.split(r"[^A-Za-z]+", name.lower()) if w]


def kind_of(names, animated=False):
    """the kind of a material from its own name and its textures' names: water, lava, poison; else moving when the
    room animates it; else None. The first kind any word matches wins, in KINDS order"""
    found = set()
    for n in names:
        found.update(words(n))
    for kind, keys in KINDS:
        if found & keys:
            return kind
    return MOVING if animated else None


def archives(game):
    """(name, where, bytes) of every archive under content/: loose files first (rooms and stages included), then
    every pack's members; each name once"""
    content = os.path.join(game, "content")
    if not os.path.isdir(content):
        raise SystemExit("no content/ folder in %s (the game folder holds content/)" % game)
    seen = set()
    packs = []
    for root, _, files in os.walk(content):
        for f in sorted(files):
            path = os.path.join(root, f)
            low = f.lower()
            if low.endswith(".pack"):
                packs.append(path)
                continue
            if not low.endswith(ARCHIVE_EXTENSIONS):
                continue
            name = f.split(".")[0]
            if name.lower() in seen:
                continue
            seen.add(name.lower())
            with open(path, "rb") as h:
                yield name, path, h.read()
    for path in sorted(packs):
        with open(path, "rb") as h:
            members = npc.unpack(h.read())
        for member, data in sorted(members.items()):
            if not member.lower().endswith(ARCHIVE_EXTENSIONS):
                continue
            name = os.path.basename(member).split(".")[0]
            if name.lower() in seen:
                continue
            seen.add(name.lower())
            yield name, "%s : %s" % (path, member), data


def animated_materials(src):
    """the names of the materials the file's texture SRT animations (FSHU) move"""
    out = set()
    group = src.rel(0x34)
    for _, animation in (src.dict(group) if group else []):
        if src.b[animation:animation + 4] != b"FSHU":
            continue
        rows = src.rel(animation + 0x2C)
        for i in range(src.u16(animation + 0x14)):
            out.add(src.cstr(src.rel(rows + i * 32 + 0x10)))
    return out


def texture_key(src, at):
    """(size, crc) of a texture's first level as stored: the same picture in two rooms gives the same key"""
    surf = at + 4
    data = src.rel(at + 0xB0)
    length = src.u32(surf + 0x20)
    if not data or data + length > len(src.b):
        return None
    return length, zlib.crc32(bytes(src.b[data:data + length]))


def shader_params(src, material):
    """(name, [numbers]) of each of a material's shader parameters, in the file's order: each a 20-byte record (its
    type, its size in bytes, where its value is in the material's parameter data), read as big-endian floats"""
    out = []
    records = src.rel(material + 0x34)
    data = src.rel(material + 0x3C)
    data_size = src.u16(material + 0x16)
    names = src.rel(material + 0x38)
    if not records or not data or not names:
        return out
    for pname, at in src.dict(names):
        size, offset = src.b[at + 1], src.u16(at + 2)
        if size == 0 or size % 4 or offset + size > data_size:
            out.append((pname, []))
            continue
        out.append((pname, list(struct.unpack_from(">%df" % (size // 4), src.b, data + offset))))
    return out


def colour_hex(values):
    """#RRGGBB (and AA when the fourth number isn't 1) of 3 or 4 numbers from 0 to 1; else None"""
    if len(values) not in (3, 4) or any(not (-0.0001 <= v <= 1.0001) for v in values):
        return None
    c = [max(0, min(255, int(round(v * 255)))) for v in values]
    text = "#%02X%02X%02X" % tuple(c[:3])
    return text + ("%02X" % c[3] if len(c) == 4 and c[3] != 255 else "")


def describe_params(params):
    """one text of all parameters: name=1.000,0.500 (#FF8000) ..."""
    parts = []
    for pname, values in params:
        nums = ",".join("%.3f" % v for v in values[:16]) + (",..." if len(values) > 16 else "")
        h = colour_hex(values)
        parts.append("%s=%s%s" % (pname, nums or "?", " (%s)" % h if h else ""))
    return "  ".join(parts)


def liquid_materials(src):
    """(material, kind, animated, [texture names], material offset) of every material in the file's models that
    kind_of sorts"""
    out = []
    moving = animated_materials(src)
    models = src.rel(0x20)
    for _, model in (src.dict(models) if models else []):
        mats = src.rel(model + 0x18)
        for mname, at in (src.dict(mats) if mats else []):
            samplers, _ = eg.material_info(src, at)
            textures = []
            for _, t in samplers:
                if t and t not in textures:
                    textures.append(t)
            anim = mname in moving
            kind = kind_of([mname] + textures, anim)
            if kind:
                out.append((mname, kind, anim, textures, at))
    return out


def safe(name):
    return re.sub(r"[^A-Za-z0-9_.-]", "_", name) or "unnamed"


class Saved:
    """the textures saved so far: one file per distinct picture, with every material and archive that uses it"""

    def __init__(self, out):
        self.out = out
        self.by_key = {}      # (kind, texture name, picture key) -> row
        self.files = set()    # relative paths written

    def add(self, kind, texture, key, archive, material, animated, picture):
        """picture() gives (width, height, RGBA) and is only called for a new picture"""
        row = self.by_key.get((kind, texture, key))
        if row is None:
            width, height, rgba = picture()
            rel = os.path.join(kind, safe(texture) + ".png")
            n = 2
            while rel in self.files:
                rel = os.path.join(kind, "%s__%d.png" % (safe(texture), n))
                n += 1
            os.makedirs(os.path.join(self.out, kind), exist_ok=True)
            with open(os.path.join(self.out, rel), "wb") as h:
                h.write(eg.png(width, height, rgba))
            self.files.add(rel)
            row = {"kind": kind, "texture": texture, "file": rel, "width": width, "height": height,
                   "animated": False, "materials": [], "archives": []}
            self.by_key[(kind, texture, key)] = row
        row["animated"] = row["animated"] or animated
        if material not in row["materials"]:
            row["materials"].append(material)
        if archive not in row["archives"]:
            row["archives"].append(archive)
        return row

    def rows(self):
        order = {k: i for i, (k, _) in enumerate(KINDS)}
        order[MOVING] = len(order)
        return sorted(self.by_key.values(), key=lambda r: (order[r["kind"]], r["texture"].lower(), r["file"]))


def scan_archive(name, data, saved, problems, materials=None):
    """every liquid texture of one archive into `saved`, and (when given) a row per sorted material into
    `materials`; a file it can't read goes into `problems`"""
    files = npc.unpack(data)
    for member in sorted(n for n in files if n.lower().endswith(".bfres")):
        try:
            src = base.Bfres(files[member])
            mats = liquid_materials(src)
            if not mats:
                continue
            textures = dict(src.dict(src.rel(0x24))) if src.rel(0x24) else {}
            for mname, kind, anim, names, at in mats:
                if materials is not None:
                    try:
                        params = describe_params(shader_params(src, at))
                    except Exception as exc:
                        params = "not read: %s" % exc
                    materials.append([kind, name, member, mname, "yes" if anim else "", " ".join(names), params])
                for t in names:
                    if t not in textures:
                        problems.append("%s/%s: material %s samples %s, which is in another file (not saved from here)" % (
                            name, member, mname, t))
                        continue
                    key = texture_key(src, textures[t])
                    if key is None:
                        problems.append("%s/%s: texture %s: its data is outside the file" % (name, member, t))
                        continue
                    saved.add(kind, t, key, name, mname, anim, lambda at=textures[t]: eg.read_texture(src, at))
        except Exception as exc:  # one odd file must not stop the rest
            problems.append("%s/%s: %s: %s" % (name, member, type(exc).__name__, exc))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--game", required=True, help="the game folder with content/ (for example build/sd-game)")
    ap.add_argument("--out", default=os.path.join("ui-export", "liquids"))
    ap.add_argument("--only", help="only archives whose name contains this text (any case), for a quick try")
    args = ap.parse_args()

    os.makedirs(args.out, exist_ok=True)
    saved = Saved(args.out)
    problems = []
    materials = []
    count = 0
    for name, where, data in archives(args.game):
        if args.only and args.only.lower() not in name.lower():
            continue
        count += 1
        before = len(saved.by_key)
        try:
            scan_archive(name, data, saved, problems, materials)
        except Exception as exc:
            problems.append("%s (%s): %s: %s" % (name, where, type(exc).__name__, exc))
        if len(saved.by_key) > before:
            print("%-24s %d new texture(s)" % (name, len(saved.by_key) - before))

    rows = saved.rows()
    with open(os.path.join(args.out, "index.csv"), "w", newline="", encoding="utf-8") as h:
        w = csv.writer(h)
        w.writerow(["kind", "file", "texture", "width", "height", "animated", "materials", "archives"])
        for r in rows:
            w.writerow([r["kind"], r["file"], r["texture"], r["width"], r["height"], "yes" if r["animated"] else "",
                        " ".join(r["materials"]), " ".join(r["archives"])])
    order = {k: i for i, (k, _) in enumerate(KINDS)}
    order[MOVING] = len(order)
    seen = set()
    with open(os.path.join(args.out, "materials.csv"), "w", newline="", encoding="utf-8") as h:
        w = csv.writer(h)
        w.writerow(["kind", "archive", "file", "material", "animated", "textures", "colour settings"])
        for row in sorted(materials, key=lambda r: (order[r[0]], r[3].lower(), r[1].lower())):
            if (row[1], row[3]) in seen:
                continue
            seen.add((row[1], row[3]))
            w.writerow(row)
    if problems:
        with open(os.path.join(args.out, "problems.txt"), "w", encoding="utf-8") as h:
            h.write("\n".join(problems) + "\n")

    totals = {}
    for r in rows:
        totals[r["kind"]] = totals.get(r["kind"], 0) + 1
    print("\n%d archive(s) read; textures saved: %s" % (
        count, ", ".join("%s %d" % (k, totals.get(k, 0)) for k in [k for k, _ in KINDS] + [MOVING])))
    if problems:
        print("%d file(s) or texture(s) not read: see problems.txt" % len(problems))
    print("%d material(s) with their colour settings in materials.csv" % len(seen))
    print("PNGs, index.csv and materials.csv in %s" % os.path.abspath(args.out))


if __name__ == "__main__":
    main()
