#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""SwitchWakerHD (this fork): every Windfall resident's textures as PNGs, from the player's own game files.

Reads the residents from runtime/assets/npc_catalogue/windfall.recipe.json, finds each one's character archive in
the game files (Uw for Uw1 and Uw2, Rsh1 for the merchant, ...), and writes every texture of its models with
npc_textures.py's decoder into --out, one folder per archive, plus index.html: a page with every resident, what
the recipe says about them, and their textures as pictures. Residents whose archive isn't found are listed at the
end with the names that were tried.

The PNGs are the game's own art: they stay on the PC (wwhd-mods is never sent to GitHub with pictures in it).

  py tools\\story_mods\\windfall_textures.py --game build\\sd-game
  (default output: wwhd-mods\\npc-textures\\windfall, then open index.html in it)
"""
import argparse
import html
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
import island_texture  # noqa: E402
import npc_textures as nt  # noqa: E402

RECIPE = os.path.join(REPO, "runtime", "assets", "npc_catalogue", "windfall.recipe.json")


def archive_index(game):
    """lower-case archive name -> (where, loader) for every loose archive under content/ and every pack member"""
    content = os.path.join(game, "content")
    if not os.path.isdir(content):
        raise SystemExit("no content/ folder in %s (use --game build\\sd-game from the SwitchWakerHD folder)" % game)
    found = {}
    packs = []
    for root, _, files in os.walk(content):
        for f in sorted(files):
            path = os.path.join(root, f)
            if f.lower().endswith(".pack"):
                packs.append(path)
            elif f.lower().endswith((".szs", ".sarc")):
                found.setdefault(f.split(".")[0].lower(), (path, lambda p=path: open(p, "rb").read()))
    for path in packs:
        with open(path, "rb") as h:
            members = nt.unpack(h.read())
        for member, data in members.items():
            found.setdefault(os.path.basename(member).split(".")[0].lower(),
                             ("%s : %s" % (path, member), lambda d=data: d))
    return found


def candidates(actor):
    """archive names to try for an actor code, most likely first (Uw1 -> Uw, P1a -> P1, NpcSo -> So, ...)"""
    names = [actor]
    names.append(re.sub(r"\d+$", "", actor))            # Uw1 -> Uw, Kk1 -> Kk
    names.append(re.sub(r"[a-z]$", "", actor))          # P1a -> P1
    names.append(re.sub(r"\d*[a-zA-Z]?$", "", actor))   # P1a -> P, UkB -> Uk
    names.append(re.sub(r"^Npc", "", actor))            # NpcSo -> So
    names.append(actor[:2])
    out = []
    for n in names:
        if n and n.lower() not in [o.lower() for o in out]:
            out.append(n)
    return out


def actor_codes(npc):
    codes = []
    for a in npc.get("actors", []):
        c = a.get("code") or a.get("actor")
        if c and c not in codes:
            codes.append(c)
    return codes


def export_archive(name, raw, out_dir):
    """write every texture of the archive's BFRES files as PNG; [(texture, width, height, file name)]"""
    files = nt.unpack(raw)
    os.makedirs(out_dir, exist_ok=True)
    written = []
    for fname in sorted(files):
        data = files[fname]
        if data[:4] != b"FRES":
            continue
        src = nt.Reader(data)
        for tname, tex in src.dict(src.rel(0x24)):
            try:
                width, height, rgba = island_texture.decode(src, tex)
            except Exception as e:  # noqa: BLE001 (report and go on)
                print("    %s: not decoded (%s)" % (tname, e))
                continue
            png = "%s.png" % tname
            with open(os.path.join(out_dir, png), "wb") as h:
                h.write(island_texture.png(width, height, rgba))
            written.append((tname, width, height, png))
    return written


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--game", default=os.path.join("build", "sd-game"),
                    help="the game folder with content/ (default build\\sd-game)")
    ap.add_argument("--out", default=os.path.join(REPO, "wwhd-mods", "npc-textures", "windfall"))
    ap.add_argument("--recipe", default=RECIPE)
    a = ap.parse_args()

    with open(a.recipe, encoding="utf-8") as f:
        npcs = json.load(f)["npcs"]
    print("Indexing the game's archives in %s ..." % a.game, flush=True)
    index = archive_index(a.game)
    print("%d archives found" % len(index))

    done = {}       # archive (lower) -> (name, [(texture, w, h, png)])
    rows = []       # (npc, [(actor, archive name or None, tried)])
    for npc in npcs:
        found = []
        for actor in actor_codes(npc):
            tried = candidates(actor)
            hit = next((n for n in tried if n.lower() in index), None)
            found.append((actor, hit, tried))
            if hit and hit.lower() not in done:
                where, load = index[hit.lower()]
                print("%s (%s): %s" % (hit, npc["id"], where), flush=True)
                done[hit.lower()] = (hit, export_archive(hit, load(), os.path.join(a.out, hit)))
        rows.append((npc, found))

    missing = [(npc, actor, tried) for npc, found in rows for actor, hit, tried in found if not hit]
    with open(os.path.join(a.out, "index.html"), "w", encoding="utf-8") as f:
        f.write("<!doctype html><meta charset=utf-8><title>Windfall residents' textures</title><style>"
                "body{font:14px system-ui,sans-serif;margin:24px;background:#1b1b1b;color:#eee}"
                "h2{margin:28px 0 4px;font-size:17px}p{margin:0 0 8px;color:#aaa}"
                ".t{display:inline-block;margin:0 10px 10px 0;vertical-align:top;text-align:center;font-size:12px}"
                ".t img{display:block;max-width:256px;max-height:256px;background:"
                "repeating-conic-gradient(#555 0 25%,#333 0 50%) 0 0/16px 16px;image-rendering:pixelated}"
                "</style><h1>Windfall residents' textures</h1>"
                "<p>From your own game files. These are the game's art: keep them on your PC.</p>")
        shown = set()
        for npc, found in rows:
            f.write("<h2>%s</h2><p>%s. Actor %s</p>" % (
                html.escape(npc["id"]), html.escape(npc.get("description", "")),
                ", ".join("%s (archive %s)" % (html.escape(x), html.escape(h) if h else "not found")
                          for x, h, _ in found)))
            for actor, hit, _ in found:
                if not hit:
                    continue
                name, texs = done[hit.lower()]
                if hit.lower() in shown:
                    f.write("<p>Textures shown above under archive %s.</p>" % html.escape(name))
                    continue
                shown.add(hit.lower())
                for tname, w, h, png in texs:
                    f.write('<div class=t><img src="%s/%s" title="%s"><br>%s<br>%dx%d</div>' % (
                        html.escape(name), html.escape(png), html.escape(tname), html.escape(tname), w, h))
        if missing:
            f.write("<h2>Not found</h2>")
            for npc, actor, tried in missing:
                f.write("<p>%s: actor %s (tried %s)</p>" % (html.escape(npc["id"]), html.escape(actor),
                                                           html.escape(", ".join(tried))))

    total = sum(len(t) for _, t in done.values())
    print("\n%d textures from %d archives for %d residents, in %s" % (total, len(done), len(rows), a.out))
    if missing:
        print("Not found (%d): %s" % (len(missing), ", ".join("%s (%s)" % (actor, npc["id"]) for npc, actor, _ in
                                                              missing)))
    print("Open %s" % os.path.join(a.out, "index.html"))


if __name__ == "__main__":
    main()
