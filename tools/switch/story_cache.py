#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""SwitchWakerHD (this fork, Dec 6 2026): the Story Notebook's files that the game builds from your game files, built
on the PC for the Switch.

On a computer the game builds these itself when the Story Notebook package loads (guest_mods.cpp notebook_model and
prepare_npc_catalogue). The Switch can't run the build tools ("Guest mod build tools are unavailable" in its log), so
without them the notebook showed the stand-in item's model and its quests couldn't name townspeople or show where
they stand. This builds both, under the same file names the game looks for, straight onto the SD card:

  mods/story-notebook/data/notebook_model-<hash>.szs   the notebook's 3D model (tools/story_mods/notebook_model.py);
                                                       <hash> of the package's .glb, as the game computes it
  ModManager/story/npc_catalogue-<hash>.json           the townspeople's names and spots (tools/story_mods/npc_catalogue.py);
                                                       <hash> of the port's NPC recipes (runtime/assets/npc_catalogue)

The .glb and manifest are read from the card's copy of the package (mods/story-notebook/package, written by the
game when it first runs). Both outputs are kept on the PC too (build/story-cache) and only rebuilt when their
input changes. <hash> is libstdc++'s std::hash<std::string> (_Hash_bytes, 64-bit, seed 0xc70f6907): the Switch
build's, which is what names the files the console looks for.

usage: story_cache.py --card E:\\switch\\wwhd --game build\\sd-game
"""
import argparse
import glob
import json
import os
import shutil
import subprocess
import sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
STORY = os.path.join(ROOT, "tools", "story_mods")
RECIPES = os.path.join(ROOT, "runtime", "assets", "npc_catalogue")
CACHE = os.path.join(ROOT, "build", "story-cache")
MASK = (1 << 64) - 1


def std_hash(data):
    """libstdc++ std::hash<std::string> on a 64-bit target (libsupc++ hash_bytes.cc, _Hash_bytes)"""
    mul = (0xC6A4A793 << 32) + 0x5BD1E995

    def shift_mix(v):
        return v ^ (v >> 47)
    n = len(data)
    aligned = n & ~7
    h = (0xC70F6907 ^ (n * mul)) & MASK
    for i in range(0, aligned, 8):
        d = (shift_mix((int.from_bytes(data[i:i + 8], "little") * mul) & MASK) * mul) & MASK
        h = ((h ^ d) * mul) & MASK
    if n & 7:
        h = ((h ^ int.from_bytes(data[aligned:], "little")) * mul) & MASK
    h = (shift_mix(h) * mul) & MASK
    return shift_mix(h)


def tag(data):
    return "%016x" % std_hash(data)


def put(src, dst, label):
    """copies a built file onto the card unless the card already has the same file"""
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    if os.path.isfile(dst) and os.path.getsize(dst) == os.path.getsize(src):
        with open(src, "rb") as a, open(dst, "rb") as b:
            if a.read() == b.read():
                print("  %s: already on the card" % label)
                return
    shutil.copyfile(src, dst)
    print("  %s: copied to the card" % label)


def run_tool(cmd, what):
    p = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if p.returncode != 0:
        print("  %s NOT built (the game shows it as before): %s" % (what, (p.stdout + p.stderr).strip()[-600:]))
        return False
    return True


def notebook_model(wwhd, game):
    pkg = os.path.join(wwhd, "mods", "story-notebook", "package")
    try:
        with open(os.path.join(pkg, "manifest.json"), encoding="utf-8") as f:
            model = json.load(f).get("notebook", {}).get("model", "")
    except (OSError, ValueError):
        print("  the notebook's model: the card has no Story Notebook package yet (start the game once first)")
        return
    glb = os.path.join(pkg, *model.split("/")) if model else ""
    if not model or not os.path.isfile(glb):
        print("  the notebook's model: the package names none (%s)" % (model or "no \"notebook\" model"))
        return
    with open(glb, "rb") as f:
        name = "notebook_model-%s.szs" % tag(f.read())
    built = os.path.join(CACHE, name)
    if not os.path.isfile(built):
        os.makedirs(CACHE, exist_ok=True)
        if not run_tool([sys.executable, os.path.join(STORY, "notebook_model.py"), "--game", game, "--glb", glb,
                         "--out", built + ".tmp"], "the notebook's model"):
            return
        os.replace(built + ".tmp", built)
        print("  the notebook's model: built from %s" % model)
    put(built, os.path.join(wwhd, "mods", "story-notebook", "data", name), "mods\\story-notebook\\data\\" + name)


def npc_catalogue(wwhd, game):
    files = sorted(glob.glob(os.path.join(RECIPES, "*.recipe.json")))  # EmbedNpcRecipes.cmake: sorted, in that order
    if not files:
        print("  the townspeople's names: no recipes in %s" % RECIPES)
        return
    texts = []
    for p in files:
        with open(p, "rb") as f:
            texts.append(f.read().replace(b"\r\n", b"\n"))  # as the compiler reads the raw strings
    name = "npc_catalogue-%s.json" % tag(b"".join(texts))
    built = os.path.join(CACHE, name)
    if not os.path.isfile(built):
        work = os.path.join(CACHE, "recipes")
        os.makedirs(work, exist_ok=True)
        cmd = [sys.executable, os.path.join(STORY, "npc_catalogue.py"), "--game", game, "--out", built + ".tmp", "--json"]
        for i, t in enumerate(texts):  # the game's own recipe files: <index>.recipe.json (story_notebook.cpp npc_recipes)
            r = os.path.join(work, "%d.recipe.json" % i)
            with open(r, "wb") as f:
                f.write(t)
            cmd += ["--recipe", r]
        if not run_tool(cmd, "the townspeople's names"):
            return
        os.replace(built + ".tmp", built)
        print("  the townspeople's names: built from %d recipe(s)" % len(texts))
    put(built, os.path.join(wwhd, "ModManager", "story", name), "ModManager\\story\\" + name)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--card", required=True, help="the card's switch\\wwhd folder")
    ap.add_argument("--game", required=True, help="the game folder (with content/), build\\sd-game")
    a = ap.parse_args()
    game = os.path.abspath(a.game)
    if not os.path.isdir(os.path.join(game, "content")):
        print("  the Story Notebook's files: no game folder at %s (the game build makes it)" % game)
        return 0
    notebook_model(a.card, game)
    npc_catalogue(a.card, game)
    return 0


if __name__ == "__main__":
    sys.exit(main())
