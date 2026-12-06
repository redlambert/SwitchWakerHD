#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""SwitchWakerHD (this fork): a guest mod's kit models, built on the PC for the Switch.

A kit model (docs/world-objects.md "Kit models") is built when the game starts, by tools/story_mods/kit_model.py
from the player's own game files. The Switch has no Python, so guest_mods.py calls prepare() for each --guest-mod
while the NRO is made: every kit model of the mod's manifest is built here, with the same recipe and identity the
game computes (story_kit_models_meta.cpp: recipe, identity), into the mod's model cache folder that make_sd.py copies
to sdmc:/switch/wwhd/mods/<id>/.kit-models (next to the mod's data folder: story_kit_models::cache_directory). On the console, story_kit_models::build finds each model there by its identity
and reads its metadata (<identity>.szs.json) instead of running the converter.

Two things the game's converter can't do on its own, done here before it runs:

  Object textures   a kit model's materials are a room's. A material of a game object instead (a table, a stool:
                    the archive of a stage actor, such as Okmono) is named in a file next to the model,
                    <model>.glb.textures.json: {"archive": "Okmono"}. Its texture is read from the player's game
                    files and added to a copy of the model in the player's cache as one of the model's own
                    textures (drawn with an object's light), so the package itself never carries it.
  Too many parts    a kit model draws the materials of at most two of its room's models. A model whose materials
                    come from more of them is split into several kit models of at most two each (the package's
                    copy is changed: the model's .glb into <id>.glb, <id>-p2.glb ..., the manifest's model and the
                    world objects placing it, one per part, at the same place). A mod has up to 8 models.

usage (as guest_mods.py calls it): prepare(pkg, manifest, mod_id, game_dir, cache_dir)
"""
import hashlib
import json
import os
import re
import struct
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
STORY = os.path.join(ROOT, "tools", "story_mods")
if STORY not in sys.path:
    sys.path.insert(0, STORY)

MAX_MODELS = 8                    # story_world_manifest.h parse_models
OWN_TEXTURE_SIDE = 512            # kit_model.py: own textures up to 512 a side, 1 MiB together
BLENDER_COPY = re.compile(r"\.\d{3}$")
SIDECAR = ".textures.json"


class Fail(Exception):
    pass


# ---- the game's recipe and identity (story_kit_models_meta.cpp) ------------------------------------------------

def quote(text):
    """mods::json::quote: '"' and '\\' escaped, control characters as \\u00XX, everything else as it is"""
    out = ['"']
    for ch in text:
        if ch in '"\\':
            out.append("\\" + ch)
        elif ord(ch) < 32:
            out.append("\\u00%02x" % ord(ch))
        else:
            out.append(ch)
    out.append('"')
    return "".join(out)


def recipe_text(model, glb, distant_only=False):
    """story_kit_models::recipe, byte for byte (materials in key order: the manifest's object is a std::map)"""
    kit = model["kit"]
    out = ('{"kit_model_format": 1, "id": ' + quote(model["id"]) + ', "glb": ' + quote(glb) + ', "kit": {"stage": ' +
           quote(kit["stage"]) + ', "room": ' + str(int(kit["room"])) + "}")
    if model.get("material"):
        out += ', "material": ' + quote(model["material"])
    mapping = model.get("materials") or {}
    if mapping:
        out += ', "materials": {' + ", ".join(
            quote(k) + ": " + quote(mapping[k]) for k in sorted(mapping, key=lambda s: s.encode("utf-8"))) + "}"
    if distant_only:
        out += ', "far": true'
    return out + "}\n"


def identity(mod_id, model_id, recipe):
    """story_kit_models::identity: "gk" and 29 hex digits"""
    text = mod_id + "\0" + model_id + "\0" + recipe
    return "gk" + hashlib.sha256(text.encode("utf-8")).hexdigest()[:29]


def file_sha256(path):
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


# ---- GLB files ---------------------------------------------------------------------------------------------------

def read_glb(path):
    with open(path, "rb") as f:
        b = f.read()
    if len(b) < 20 or b[:4] != b"glTF":
        raise Fail("%s is not a GLB file" % path)
    jlen, kind = struct.unpack_from("<I4s", b, 12)
    if kind != b"JSON":
        raise Fail("%s: invalid GLB" % path)
    doc = json.loads(b[20:20 + jlen])
    binary = b""
    if 20 + jlen + 8 <= len(b):
        blen, kind = struct.unpack_from("<I4s", b, 20 + jlen)
        if kind == b"BIN\0":
            binary = b[28 + jlen:28 + jlen + blen]
    return doc, bytearray(binary)


def write_glb(path, doc, binary):
    js = json.dumps(doc, separators=(",", ":")).encode("utf-8")
    js += b" " * (-len(js) % 4)
    body = bytes(binary) + b"\0" * (-len(binary) % 4)
    if doc.get("buffers"):
        doc["buffers"][0]["byteLength"] = len(binary)
        js = json.dumps(doc, separators=(",", ":")).encode("utf-8")
        js += b" " * (-len(js) % 4)
    total = 12 + 8 + len(js) + (8 + len(body) if body else 0)
    out = struct.pack("<4sII", b"glTF", 2, total) + struct.pack("<I4s", len(js), b"JSON") + js
    if body:
        out += struct.pack("<I4s", len(body), b"BIN\0") + body
    with open(path, "wb") as f:
        f.write(out)


def plain(name):
    """a material name without Blender's copy suffix (.001)"""
    return BLENDER_COPY.sub("", name or "")


# ---- object textures ---------------------------------------------------------------------------------------------

def archive_textures(game, archive):
    """{material name: (PNG bytes, alphaMode, doubleSided)} of a game object's archive, from the player's files"""
    import export_glb as eg
    try:
        body, _ = eg.export_archive(game, archive, OWN_TEXTURE_SIDE)
    except eg.BuildError as exc:
        raise Fail("the textures of %s: %s" % (archive, exc))
    with tempfile.TemporaryDirectory() as tmp:
        path = os.path.join(tmp, "a.glb")
        with open(path, "wb") as f:
            f.write(body)
        doc, binary = read_glb(path)
    out = {}
    for m in doc.get("materials", []):
        colour = m.get("pbrMetallicRoughness", {}).get("baseColorTexture")
        if not colour:
            continue
        image = doc["images"][doc["textures"][colour["index"]]["source"]]
        view = doc["bufferViews"][image["bufferView"]]
        start = view.get("byteOffset", 0)
        png = bytes(binary[start:start + view["byteLength"]])
        out[m["name"]] = (png, m.get("alphaMode", "OPAQUE"), bool(m.get("doubleSided", False)))
    return out


def own_name(name):
    """the model's own name for an object material (never a game material's or a game texture's name)"""
    return "own_" + re.sub(r"[^A-Za-z0-9_]", "_", plain(name))[:56]


def accessor_values(doc, binary, index):
    """a GLB accessor's values as tuples of floats (normalized integers as 0..1); None when unreadable"""
    try:
        a = doc["accessors"][index]
        if "bufferView" not in a or "sparse" in a:
            return None
        v = doc["bufferViews"][a["bufferView"]]
        n = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[a["type"]]
        fmt = {5126: "f", 5125: "I", 5123: "H", 5121: "B"}[a["componentType"]]
        size = struct.calcsize("<" + fmt)
        stride = v.get("byteStride", n * size)
        at = v.get("byteOffset", 0) + a.get("byteOffset", 0)
        scale = {"f": 1.0, "I": 1.0, "H": 65535.0, "B": 255.0}[fmt] if a.get("normalized") or fmt == "f" else 1.0
        return [tuple(x / scale for x in struct.unpack_from("<%d%s" % (n, fmt), binary, at + k * stride))
                for k in range(a["count"])]
    except (KeyError, IndexError, struct.error, TypeError):
        return None


def material_shading(doc, binary):
    """{material index: (average COLOR_0 red, green, blue, vertices)} of the materials whose primitives all have
    COLOR_0 (the game's own vertex-colour shading, when the pieces came from an export_glb with it)"""
    sums, missing = {}, set()
    for mesh in doc.get("meshes", []):
        for prim in mesh.get("primitives", []):
            mi = prim.get("material")
            if mi is None:
                continue
            index = prim.get("attributes", {}).get("COLOR_0")
            values = accessor_values(doc, binary, index) if index is not None else None
            if not values:
                missing.add(mi)
                continue
            s = sums.setdefault(mi, [0.0, 0.0, 0.0, 0])
            for c in values:
                s[0] += c[0]
                s[1] += c[1]
                s[2] += c[2]
                s[3] += 1
    return {mi: (s[0] / s[3], s[1] / s[3], s[2] / s[3], s[3]) for mi, s in sums.items() if s[3] and mi not in missing}


SHADING_FLOOR = 0.5   # the darkest an object texture is made by its pieces' shading (a guess, Dec 3 2026)


def shaded_png(png, factor):
    """the PNG with its red, green and blue multiplied by factor (r, g, b); its alpha kept"""
    import notebook_model
    import export_glb as eg
    w, h, rgba = notebook_model.decode_png(png)
    px = bytearray(rgba)
    for i in range(0, len(px), 4):
        for c in range(3):
            px[i + c] = max(0, min(255, int(round(px[i + c] * factor[c]))))
    return eg.png(w, h, bytes(px))


def embed_object_textures(doc, binary, textures, brightness=None, log=None, files=None):
    """the materials named after an object material get its texture as their own; returns how many.

    An object's own textures are drawn as an object's (light 0, no vertex colours), so the game's vertex-colour
    shading of the pieces is lost and they draw brighter than the game draws them (Dec 3 2026). Each texture is
    therefore multiplied by its pieces' average COLOR_0 (no darker than SHADING_FLOOR), or by `brightness` (the
    sidecar's "brightness": a number, the same for every texture; "off": unchanged)."""
    done = 0
    first, remap = {}, {}
    shading = material_shading(doc, binary)
    for i, m in enumerate(doc.get("materials", [])):
        source = textures.get(plain(m.get("name")))
        if source is None:
            continue
        name = own_name(m["name"])
        if name in first:
            # a Blender copy of the same object material (lambert10_v.003 and .004 on two torches): it draws with
            # the first one. kit_model gives each shape its own copy of a shared material.
            remap[i] = first[name]
            continue
        first[name] = i
        png, mode, double = source
        # (Dec 5 2026) the sidecar's "files": {material: PNG path}: a texture painted by you, used as it is instead of the
        # object's own (same size and layout as the game's texture it replaces)
        own = (files or {}).get(plain(m.get("name")))
        if own:
            if not os.path.isfile(own):
                raise Fail("%s: your texture %s is missing" % (plain(m.get("name")), own))
            with open(own, "rb") as f:
                png = f.read()
            if log:
                log("      %s: your texture %s, as painted" % (plain(m["name"]), os.path.basename(own)))
            brightness_here = "off"
        else:
            brightness_here = brightness
        factor, why = None, ""
        if isinstance(brightness_here, (int, float)) and not isinstance(brightness_here, bool):
            b = max(0.2, min(1.5, float(brightness_here)))
            factor, why = (b, b, b), "the sidecar's brightness %.2f" % b
        elif brightness_here != "off" and i in shading:
            r, g, b, n = shading[i]
            if min(r, g, b) < 0.97:
                factor = tuple(max(SHADING_FLOOR, min(1.0, x)) for x in (r, g, b))
                why = "its pieces' average shading %.2f %.2f %.2f over %d vertices" % (r, g, b, n)
        if factor is not None:
            try:
                png = shaded_png(png, factor)
            except Exception as exc:  # noqa: BLE001 (the texture stays as the game has it)
                why += " (NOT applied: %s)" % exc
                factor = None
        if log:
            if factor is not None:
                log("      %s: texture x %.2f %.2f %.2f (%s)" % (plain(m["name"]), factor[0], factor[1], factor[2], why))
            elif own:
                pass
            elif brightness_here == "off":
                log("      %s: texture as the game has it (brightness off)" % plain(m["name"]))
            elif i in shading:
                log("      %s: texture as the game has it (%s)" % (plain(m["name"]), why or "its pieces' shading is about white"))
            else:
                log("      %s: texture as the game has it (its pieces have no COLOR_0: no game shading to go by)" % plain(m["name"]))
        binary.extend(b"\0" * (-len(binary) % 4))
        view = len(doc.setdefault("bufferViews", []))
        doc["bufferViews"].append({"buffer": 0, "byteOffset": len(binary), "byteLength": len(png)})
        binary.extend(png)
        name = own_name(m["name"])
        image = len(doc.setdefault("images", []))
        doc["images"].append({"name": name, "mimeType": "image/png", "bufferView": view})
        texture = len(doc.setdefault("textures", []))
        doc["textures"].append({"source": image})
        pbr = m.setdefault("pbrMetallicRoughness", {})
        pbr["baseColorTexture"] = {"index": texture, "texCoord": 0}
        pbr["baseColorFactor"] = [1, 1, 1, 1]
        m["name"] = name
        m["alphaMode"] = "MASK" if mode in ("MASK", "BLEND") else "OPAQUE"
        if m["alphaMode"] == "MASK":
            m["alphaCutoff"] = 0.5
        else:
            m.pop("alphaCutoff", None)
        m["doubleSided"] = double
        m.pop("extras", None)
        done += 1
    if remap:
        keep = [i for i in range(len(doc["materials"])) if i not in remap]
        index = {old: new for new, old in enumerate(keep)}
        for old, to in remap.items():
            index[old] = index[to]
        doc["materials"] = [doc["materials"][i] for i in keep]
        for mesh in doc.get("meshes", []):
            for prim in mesh.get("primitives", []):
                if "material" in prim:
                    prim["material"] = index[prim["material"]]
    if done and not doc.get("buffers"):
        doc["buffers"] = [{"byteLength": len(binary)}]
    return done


# ---- splitting a model by the kit room's models ------------------------------------------------------------------

def room_model_materials(game, stage, room):
    """[(BG model name, {material names})] of a kit room, in the room's order"""
    import kit_materials as kmat
    _, src = kmat.room_model(game, stage, room)
    out = []
    for name, at in src.dict(src.rel(0x20)):
        out.append((name, {n for n, _ in src.dict(src.rel(at + 0x18))}))
    return out


def split_groups(doc, room_models):
    """the model's materials in groups of at most two of the kit room's models: [[material names]]"""
    owner = {}
    for m in doc.get("materials", []):
        name = m.get("name", "")
        if m.get("pbrMetallicRoughness", {}).get("baseColorTexture"):
            owner[name] = "(own)"
            continue
        for model, names in room_models:
            if plain(name) in names:
                owner[name] = model
                break
        else:
            owner[name] = room_models[0][0] if room_models else "(none)"
    order = []
    for model, _ in room_models:
        if model in owner.values() and model not in order:
            order.append(model)
    if "(own)" in owner.values():
        order.insert(0, "(own)")
    chunks = [order[i:i + 2] for i in range(0, len(order), 2)]
    return [[n for n, o in owner.items() if o in chunk] for chunk in chunks]


def keep_materials(doc, names):
    """a copy of the document drawing only the primitives of these materials (collision meshes are kept)"""
    out = json.loads(json.dumps(doc))
    index = {i for i, m in enumerate(out.get("materials", [])) if m.get("name") in names}
    for mesh in out.get("meshes", []):
        mesh["primitives"] = [p for p in mesh["primitives"] if p.get("material") in index or mesh.get("name", "").endswith("_col")]
    keep = {i for i, mesh in enumerate(out.get("meshes", [])) if mesh["primitives"]}
    for node in out.get("nodes", []):
        if "mesh" in node and node["mesh"] not in keep:
            del node["mesh"]
    return out


# ---- object textures drawn as the island's background (Dec 6 2026) ---------------------------------------------
#
# An object's own textures are drawn with the template object material (multi_material.py): the game's object shading,
# its highlights, so a prop looks like an item Link can pick up next to the island's dull background props. With the
# sidecar's "background": true each of the model's object materials is drawn instead with one of the kit room's own
# background materials (a "carrier": one colour texture, not animated, in the room's main BG model, lit with its light
# set 1 and the pieces' own vertex colours, as the island's ground is), with the object's texture in place of the
# carrier's own (kit_model.build's kit_files). A carrier is picked from the player's room by what it is: alpha mask for a
# cut-out texture, opaque otherwise. Without a fitting carrier the model is drawn as before (an object's light).

RENDER_MODE_OF = {"OPAQUE": 1, "MASK": 2}


def background_carriers(game, stage, room):
    """the kit room's materials that can carry an object's texture: [{name, mode, cull, triangles}], the most used
    first (names starting with "test" last). Each has one texture with plain channels (r, g, b, a), no texture
    animation, vertex colours, and is in the room's BG model "model" (light set 1)"""
    import kit_materials as kmat
    import game_piece_model as gp
    _, src = kmat.room_model(game, stage, room)
    textures = dict(src.dict(src.rel(0x24)))
    models = dict(src.dict(src.rel(0x20)))
    if "model" not in models:
        return []
    _, shapes, materials = gp.read_model(src, "model")
    triangles, colours = {}, {}
    for sh in shapes:
        triangles[sh.material] = triangles.get(sh.material, 0) + len(sh.tris)
        attrs = src.rel(sh.vertex + 0x10)
        names = {src.cstr(src.rel(attrs + i * 12)) for i in range(sh.nattr)}
        colours[sh.material] = colours.get(sh.material, True) and "_c0" in names and "_u0" in names
    out = []
    for name, mat in materials:
        if name not in triangles or not colours.get(name):
            continue
        if src.b[mat + 0x10] != 1 or kmat.animated(src, "model", [name]):
            continue
        refs = src.rel(mat + 0x28)
        texture = textures.get(src.cstr(src.rel(refs)))
        if texture is None or bytes(src.b[texture + 0x88:texture + 0x8C]) != bytes([0, 1, 2, 3]):
            continue
        rs = src.rel(mat + 0x20)
        if not rs:
            continue
        out.append({"name": name, "mode": src.u32(rs) & 3, "cull": src.u32(rs + 4) & 3, "triangles": triangles[name]})
    out.sort(key=lambda c: (c["name"].lower().startswith("test"), -c["triangles"], c["name"]))
    return out


def double_indices(doc, binary, material_indices):
    """each triangle of these materials' primitives drawn a second time facing the other way (a double-sided
    texture on a material the room draws from one side only); returns how many primitives"""
    done = 0
    for mesh in doc.get("meshes", []):
        for prim in mesh.get("primitives", []):
            if prim.get("material") not in material_indices or prim.get("mode", 4) != 4 or "indices" not in prim:
                continue
            values = accessor_values(doc, binary, prim["indices"])
            if not values:
                raise Fail("a primitive's triangles could not be read")
            idx = [int(v[0]) for v in values]
            both = idx + [i for k in range(0, len(idx) - 2, 3) for i in (idx[k], idx[k + 2], idx[k + 1])]
            binary.extend(b"\0" * (-len(binary) % 4))
            view = len(doc["bufferViews"])
            doc["bufferViews"].append({"buffer": 0, "byteOffset": len(binary), "byteLength": 4 * len(both)})
            binary.extend(struct.pack("<%dI" % len(both), *both))
            prim["indices"] = len(doc["accessors"])
            doc["accessors"].append({"bufferView": view, "componentType": 5125, "count": len(both), "type": "SCALAR"})
            done += 1
    return done


def background_materials(doc, binary, textures, carriers, files=None, log=None):
    """the model's object materials renamed to carriers (texture-free, so the kit room's material draws them), each
    with its object texture (or your painted one, the sidecar's "files") to go in place of the carrier's: returns
    {carrier: PNG bytes}, or None (nothing changed) when a material has no carrier of its kind"""
    plan, used = {}, set()
    for m in doc.get("materials", []):
        key = plain(m.get("name"))
        if key not in textures or key in plan:
            continue
        png, mode, double = textures[key]
        own = (files or {}).get(key)
        if own:
            if not os.path.isfile(own):
                raise Fail("%s: your texture %s is missing" % (key, own))
            with open(own, "rb") as f:
                png = f.read()
        want = RENDER_MODE_OF.get(mode)
        pick = next((c for c in carriers if c["mode"] == want and c["name"] not in used), None)
        if pick is None:
            if log:
                log("      %s (%s): the room has no free %s background material to draw it with, so the model is drawn as "
                    "an object, as before" % (key, mode.lower(), "alpha-mask" if want == 2 else "opaque"))
            return None
        used.add(pick["name"])
        plan[key] = (pick, png, double, bool(own))
    if not plan:
        return None
    kit_files, doubled = {}, set()
    for i, m in enumerate(doc.get("materials", [])):
        key = plain(m.get("name"))
        if key not in plan:
            continue
        pick, png, double, own = plan[key]
        doc["materials"][i] = {"name": pick["name"], "doubleSided": False, "pbrMetallicRoughness": {"baseColorFactor": [1, 1, 1, 1]}}
        if double and pick["cull"]:
            doubled.add(i)
        kit_files[pick["name"]] = png
    if doubled:
        double_indices(doc, binary, doubled)
    if log:
        for key, (pick, png, double, own) in sorted(plan.items()):
            log("      %s: drawn as the island's background with its material %s (%s), %s in place of its texture%s" % (
                key, pick["name"], RENDER_MODES.get(pick["mode"], "?"), "your painted texture" if own else "the object's own texture",
                ", both sides" if double and pick["cull"] else ""))
    return kit_files


# ---- preparing a mod ---------------------------------------------------------------------------------------------

def uses(manifest, model_id):
    """(placed, collision, distant) uses of a model by the manifest's actors, as guest_mods.cpp counts them"""
    actors = manifest.get("actors", [])
    placed = any(a.get("kind") == "mod" and a.get("model") == model_id for a in actors)
    collision = any(a.get("collision", {}).get("mesh") == model_id for a in actors if isinstance(a.get("collision"), dict))
    distant = any(isinstance(a.get("distant"), dict) and a["distant"].get("model") == model_id for a in actors)
    return placed, collision, distant


def build_one(pkg, manifest, model, mod_id, game, cache_dir, work, log):
    """builds one kit model into cache_dir; returns its identity. Raises Fail (a split is needed: Fail.parts)"""
    import kit_model
    source = os.path.join(pkg, *model["source"].split("/"))
    if not os.path.isfile(source):
        raise Fail("model %s: %s is not in the package" % (model["id"], model["source"]))
    placed, collision, distant = uses(manifest, model["id"])
    distant_only = distant and not placed and not collision
    ident = identity(mod_id, model["id"], recipe_text(model, model["source"], distant_only) + file_sha256(source))
    glb = source
    own_light = 0
    kit_files = {}
    textures = None
    sidecar = source + SIDECAR
    if os.path.isfile(sidecar):
        with open(sidecar, encoding="utf-8") as f:
            side = json.load(f)
        # (Dec 6 2026) "kit_files": {game material: PNG path}: that game material (its shader, light and blending the
        # game's) drawn with a picture painted by you in place of its texture, in this model only
        for kit_name, path in sorted((side.get("kit_files") or {}).items()):
            if not os.path.isfile(path):
                raise Fail("model %s: your picture %s for %s is missing" % (model["id"], path, kit_name))
            with open(path, "rb") as f:
                kit_files[kit_name] = f.read()
            log("      %s (a game material): your picture %s in place of its texture" % (kit_name, os.path.basename(path)))
        archive = side.get("archive", "")
        doc, binary = read_glb(source)
        textures = archive_textures(game, archive)
        # (Dec 6 2026) "background": true: drawn with the kit room's background materials, as the island's props are
        if side.get("background"):
            carried = background_materials(doc, binary, textures, background_carriers(game, model["kit"]["stage"], int(model["kit"]["room"])),
                                           side.get("files"), log)
            if carried is not None:
                kit_files.update(carried)
                glb = os.path.join(work, model["id"] + ".glb")
                write_glb(glb, doc, binary)
                log("    %s: %d material(s) of %s drawn as the island's background (in your cache only)" % (model["id"], len(carried), archive))
                textures = None
            else:
                doc, binary = read_glb(source)
    if textures is not None:
        n = embed_object_textures(doc, binary, textures, side.get("brightness"), log, side.get("files"))
        # (Dec 3 2026) "light": the own textures' light set: 1 to 4 lights them as the island's background is
        # (1: Windfall's ground), not as an object; absent or 0, as before
        if side.get("light") in (1, 2, 3, 4):
            own_light = int(side["light"])
            log("      own textures lit with background light set %d (the sidecar's light)" % own_light)
        if not n:
            raise Fail("model %s: none of its materials is a material of %s" % (model["id"], archive))
        glb = os.path.join(work, model["id"] + ".glb")
        write_glb(glb, doc, binary)
        log("    %s: %d material(s) with %s's own texture (in your cache only)" % (model["id"], n, archive))
    recipe_path = os.path.join(work, model["id"] + ".recipe.json")
    with open(recipe_path, "w", encoding="utf-8", newline="") as f:
        f.write(recipe_text(model, os.path.abspath(glb), distant_only))
    out = os.path.join(cache_dir, ident + ".szs")
    try:
        meta = kit_model.build(game, recipe_path, ident, out, own_light, kit_files)
    except kit_model.BuildError as exc:
        error = Fail("model %s: %s" % (model["id"], exc))
        error.parts = str(exc).startswith("the model is drawn in")
        raise error
    log("    %s: %d triangles, %d part(s) -> %s" % (model["id"], meta.get("triangles", 0), len(meta.get("models", [])), ident))
    try:
        describe(game, model, glb, meta, log)
    except Exception as exc:  # noqa: BLE001 (the report never stops a build)
        log("      (no details: %s: %s)" % (type(exc).__name__, exc))
    return ident


# ---- what each kit model is made of, for the build log (Dec 3 2026) ---------------------------------------------

RENDER_MODES = {0: "custom", 1: "opaque", 2: "alpha mask", 3: "translucent"}


def material_details(src, material):
    """a kit material's textures, samplers, render state and shader assignments, as text"""
    import export_glb as eg
    out = []
    samplers, info = eg.material_info(src, material)
    out.append("samplers " + ", ".join("%s=%s" % (n, t) for n, t in samplers))
    rs = src.rel(material + 0x20)
    if rs:
        flags = src.u32(rs)
        out.append("render state %s (flags %08X, polygon %08X, depth %08X, alpha %08X ref %.2f, blend %08X)" % (
            RENDER_MODES.get(flags & 3, "?"), flags, src.u32(rs + 4), src.u32(rs + 8), src.u32(rs + 12),
            struct.unpack_from(">f", src.b, rs + 16)[0], src.u32(rs + 20)))
    keep = {k: v for k, v in info.items() if any(w in k.lower() for w in ("render_state", "blend", "alpha", "cull", "display", "depth"))}
    if keep:
        out.append("render info " + ", ".join("%s=%s" % (k, "/".join(str(x) for x in v)) for k, v in sorted(keep.items())))
    sa = src.rel(material + 0x24)
    if sa:
        out.append("shader %s/%s" % (src.cstr(src.rel(sa)), src.cstr(src.rel(sa + 4))))
        for label, off in (("attributes", 0x10), ("samplers", 0x14), ("options", 0x18)):
            d = src.rel(sa + off)
            if not d:
                continue
            pairs = []
            for name, value in src.dict(d):
                try:
                    pairs.append("%s=%s" % (name, src.cstr(value)))
                except Exception:  # noqa: BLE001
                    pairs.append(name)
            if label == "options":
                pairs = [x for x in pairs if not x.endswith("=0") and not x.endswith("=")] + \
                    ["(%d set to 0)" % sum(1 for x in pairs if x.endswith("=0"))]
            out.append("%s: %s" % (label, ", ".join(pairs)))
    return out


def describe(game, model, glb, meta, log):
    """the build log's account of one kit model: per part its light set and texture animation; per game material
    where each vertex attribute came from, the pieces' average shading (COLOR_0) and the material's render state"""
    import kit_materials as kmat
    import kit_model
    import stage_builder as sb
    prims = sb.read_glb(glb)
    visible = [p for p in prims if not p["collision"]]
    sets = sorted({"TEXCOORD_1" if p.get("uvs1") else "no TEXCOORD_1" for p in visible} |
                  {"COLOR_0" if p["colors"] else "no COLOR_0" for p in visible})
    log("      the GLB's pieces: %d primitive(s), %s" % (len(visible), ", ".join(sets)))
    for part in meta.get("pieces", [{}])[0].get("parts", []):
        log("      part %s: %s, light set %s%s, materials %s" % (
            part.get("model"), ("your own textures (lit as an object)" if not part.get("light") else "your own textures (lit as the island's background)") if part.get("kind") == "own" else "the kit room's " + str(part.get("kit_model")),
            part.get("light"), ", plays the room's texture animation" if part.get("animation") else "", ", ".join(part.get("materials", []))))
    kit = model["kit"]
    files, src = kmat.room_model(game, kit["stage"], int(kit["room"]))
    names = kmat.Names(src, kit["stage"], int(kit["room"]), model.get("materials", {}), model.get("material"))
    if names.default is None:
        names.default = kmat.main_material(src)
    all_textures = dict(src.dict(src.rel(0x24)))
    recipe = {"material": model.get("material")}
    kinds = kit_model.classify(prims, kit_model.glb_materials(glb), names, recipe, all_textures)
    kit_prims = [p for p in visible if kinds[p["material"]][0] == "kit"]
    if not kit_prims:
        return
    by_model, _ = kmat.kit_shapes(src, names.materials, kit_prims, lambda p: kinds[p["material"]][1])
    import game_piece_model as gp
    for kit_name_model, shapes in by_model.items():
        materials = dict(gp.read_model(src, kit_name_model)[2])
        for sh in shapes:
            mine = [p for p in kit_prims if kinds[p["material"]][1] == sh.material]
            cols = [c for p in mine if p["colors"] for c in p["colors"]]
            shade = ("average COLOR_0 %.2f %.2f %.2f, alpha %.2f..%.2f (average %.2f)" % (
                tuple(sum(c[i] for c in cols) / len(cols) for i in range(3)) +
                (min(c[3] for c in cols), max(c[3] for c in cols), sum(c[3] for c in cols) / len(cols)))) if cols else "no COLOR_0"
            uvs = [u for p in mine for u in p["uvs"]]
            if uvs:
                shade += ", UVs %.2f..%.2f, %.2f..%.2f" % (min(u[0] for u in uvs), max(u[0] for u in uvs), min(u[1] for u in uvs), max(u[1] for u in uvs))
            log("      %s (%s, %s%s): %d triangles, %s" % (
                sh.material, kit_name_model, "animated" if kmat.animated(src, kit_name_model, [sh.material]) else "still",
                "", len(sh.tris), shade))
            log("        vertex data: " + ", ".join("%s %s" % (k, v) for k, v in sorted(getattr(sh, "filled", {}).items())))
            if sh.material in materials:
                for line in material_details(src, materials[sh.material]):
                    log("        " + line)


def split_model(pkg, manifest, model, game, log):
    """splits a model in the package into kit models of at most two of its room's models; returns the new models"""
    source = os.path.join(pkg, *model["source"].split("/"))
    doc, binary = read_glb(source)
    groups = split_groups(doc, room_model_materials(game, model["kit"]["stage"], int(model["kit"]["room"])))
    if len(groups) < 2:
        raise Fail("model %s: its materials can't be split by the kit room's models" % model["id"])
    models = manifest["models"]
    if len(models) - 1 + len(groups) > MAX_MODELS:
        raise Fail("model %s needs %d parts, more than the %d models a mod may have" % (model["id"], len(groups), MAX_MODELS))
    folder, name = os.path.split(model["source"])
    new_models = []
    for k, names in enumerate(groups):
        mid = model["id"] if k == 0 else "%s-p%d" % (model["id"], k + 1)
        rel = model["source"] if k == 0 else (folder + "/" if folder else "") + name[:-4] + "-p%d.glb" % (k + 1)
        write_glb(os.path.join(pkg, *rel.split("/")), keep_materials(doc, set(names)), binary)
        entry = dict(model, id=mid, source=rel)
        new_models.append(entry)
    position = models.index(model)
    manifest["models"] = models[:position] + new_models + models[position + 1:]
    actors = []
    for a in manifest.get("actors", []):
        actors.append(a)
        if a.get("kind") == "mod" and a.get("model") == model["id"]:
            for entry in new_models[1:]:
                copy = json.loads(json.dumps(a))
                copy["id"] = "%s-%s" % (a["id"], entry["id"].rsplit("-", 1)[1])
                copy["model"] = entry["id"]
                if isinstance(copy.get("collision"), dict) and copy["collision"].get("mesh") == model["id"]:
                    copy["collision"]["mesh"] = entry["id"]
                actors.append(copy)
    manifest["actors"] = actors
    log("    %s: split into %s (its materials come from more than two of %s room %s's models)" % (
        model["id"], ", ".join(m["id"] for m in new_models), model["kit"]["stage"], model["kit"]["room"]))
    return new_models


def prepare(pkg, manifest, mod_id, game, cache_dir, log=print):
    """builds the mod's kit models into cache_dir (splitting any that need it; the package's manifest.json is then
    rewritten). Returns the identities built."""
    kits = [m for m in manifest.get("models", []) if isinstance(m, dict) and m.get("kind") == "kit"]
    if not kits:
        return []
    os.makedirs(cache_dir, exist_ok=True)
    log("  %s: building %d kit model(s) from your game files for the Switch" % (mod_id, len(kits)))
    built, changed, split = [], False, set()
    with tempfile.TemporaryDirectory() as work:
        queue = list(kits)
        while queue:
            model = queue.pop(0)
            if not model["source"].split("/")[0] in ("assets", "textures"):
                raise Fail("model %s: %s must be under assets/ to reach the Switch" % (model["id"], model["source"]))
            try:
                built.append(build_one(pkg, manifest, model, mod_id, game, cache_dir, work, log))
            except Fail as exc:
                if not getattr(exc, "parts", False) or model["id"] in split:
                    raise
                parts = split_model(pkg, manifest, model, game, log)
                split.update(m["id"] for m in parts)
                queue = parts + queue
                changed = True
    if changed:
        with open(os.path.join(pkg, "manifest.json"), "w", encoding="utf-8") as f:
            json.dump(manifest, f, indent=2)
            f.write("\n")
    return built


# ---- the command: a mod's kit models for the SD card, without building the NRO ----------------------------------

def merged_package(mod, edit, work):
    """the mod's package (its .zip or folder) with the edit folder's files over it, in `work`"""
    import shutil
    import zipfile
    if os.path.isdir(mod):
        shutil.copytree(mod, work, dirs_exist_ok=True)
    else:
        with zipfile.ZipFile(mod) as z:
            for info in z.infolist():
                name = info.filename.replace("\\", "/")
                if info.is_dir() or name.startswith("/") or ".." in name.split("/"):
                    continue
                target = os.path.join(work, *name.split("/"))
                os.makedirs(os.path.dirname(target), exist_ok=True)
                with z.open(info) as src, open(target, "wb") as dst:
                    shutil.copyfileobj(src, dst)
        tops = [n for n in os.listdir(work) if not n.startswith(".")]
        if not os.path.isfile(os.path.join(work, "manifest.json")) and len(tops) == 1 and \
                os.path.isfile(os.path.join(work, tops[0], "manifest.json")):
            inner = os.path.join(work, tops[0])
            for n in os.listdir(inner):
                shutil.move(os.path.join(inner, n), os.path.join(work, n))
            os.rmdir(inner)
    if edit:
        shutil.copytree(edit, work, dirs_exist_ok=True)
    if not os.path.isfile(os.path.join(work, "manifest.json")):
        raise Fail("%s has no manifest.json" % mod)


def snapshot(folder):
    out = {}
    for root, _, names in os.walk(folder):
        for n in names:
            path = os.path.join(root, n)
            out[os.path.relpath(path, folder).replace(os.sep, "/")] = file_sha256(path)
    return out


def main():
    import argparse
    import shutil
    ap = argparse.ArgumentParser(description="Builds a mod's kit models for the SD card (no NRO build): "
                                             "the mod's package with its edit folder over it, as the console reads it")
    ap.add_argument("--mod", required=True, help="the mod's .zip or folder (as built into the NRO)")
    ap.add_argument("--edit", help="the mod's edit folder (what you copy to sdmc:/switch/wwhd/mods/<id>/edit)")
    ap.add_argument("--game", default=os.path.join(ROOT, "build", "sd-game"), help="the extracted game")
    ap.add_argument("--out", default=os.path.join(ROOT, "build", "sd-edit"),
                    help="where the SD card's files go: OUT/switch/wwhd/mods/...")
    args = ap.parse_args()
    with tempfile.TemporaryDirectory() as work:
        pkg = os.path.join(work, "package")
        os.makedirs(pkg)
        merged_package(os.path.abspath(args.mod), os.path.abspath(args.edit) if args.edit else None, pkg)
        with open(os.path.join(pkg, "manifest.json"), encoding="utf-8") as f:
            manifest = json.load(f)
        mod_id = manifest.get("id", "")
        if not re.fullmatch(r"[a-z0-9][a-z0-9_.-]*", mod_id):
            raise Fail("the manifest has no valid id")
        wwhd = os.path.join(os.path.abspath(args.out), "switch", "wwhd", "mods")
        before = snapshot(pkg)
        built = prepare(pkg, manifest, mod_id, os.path.abspath(args.game), os.path.join(wwhd, mod_id, ".kit-models"))
        # a model split into parts changed the package: those files go into the edit folder on the card too
        after = snapshot(pkg)
        changed = sorted(n for n, h in after.items() if before.get(n) != h)
        for n in changed:
            target = os.path.join(wwhd, mod_id, "edit", *n.split("/"))
            os.makedirs(os.path.dirname(target), exist_ok=True)
            shutil.copyfile(os.path.join(pkg, *n.split("/")), target)
    print("%d kit model(s) in %s" % (len(built), os.path.join(wwhd, mod_id, ".kit-models")))
    if changed:
        print("the split changed %d package file(s): copy %s too" % (len(changed), os.path.join(wwhd, mod_id, "edit")))


if __name__ == "__main__":
    try:
        main()
    except Fail as e:
        sys.exit("kit_models: %s" % e)
