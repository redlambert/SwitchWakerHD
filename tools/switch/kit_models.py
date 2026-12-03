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


def embed_object_textures(doc, binary, textures):
    """the materials named after an object material get its texture as their own; returns how many"""
    done = 0
    first, remap = {}, {}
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
    sidecar = source + SIDECAR
    if os.path.isfile(sidecar):
        with open(sidecar, encoding="utf-8") as f:
            archive = json.load(f).get("archive", "")
        doc, binary = read_glb(source)
        n = embed_object_textures(doc, binary, archive_textures(game, archive))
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
        meta = kit_model.build(game, recipe_path, ident, out)
    except kit_model.BuildError as exc:
        error = Fail("model %s: %s" % (model["id"], exc))
        error.parts = str(exc).startswith("the model is drawn in")
        raise error
    log("    %s: %d triangles, %d part(s) -> %s" % (model["id"], meta.get("triangles", 0), len(meta.get("models", [])), ident))
    return ident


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
