#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""SwitchWakerHD (this fork): export every game object of the player's own game to GLB files for Blender.

Walks the game's content/ folder for object archives (loose .szs/.sarc files and the members of every .pack, the
stage rooms left out: export_glb.py --stage exports those), and writes each archive that holds an unskinned model
to <out>/<archive>.glb with export_glb.export_archive_data: its models in the object's own coordinates, with their
textures. Animated characters (skinned models) have nothing to export and are listed as skipped.

It also writes <out>/index.csv: one row per archive (name, result, triangles, models, where it came from), so the
exports can be sorted and searched in a spreadsheet.

The output is the player's own copy of the game's models and textures: for looking at in Blender, never for sharing
or committing (keep it in build/).

usage: export_all_objects.py --game GAME_DIR [--out build/props/all] [--max-texture 256] [--only TEXT]
example: export_all_objects.py --game build/sd-game
"""
import argparse
import csv
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import export_glb as eg  # noqa: E402
import npc_textures as npc  # noqa: E402

ARCHIVE_EXTENSIONS = (".szs", ".sarc")


def stage_folder(path):
    """True for the stage rooms folder (content/Common/Stage): rooms are exported by export_glb.py --stage"""
    parts = [p.lower() for p in os.path.normpath(path).split(os.sep)]
    return "stage" in parts


def archives(game):
    """(name, where, bytes) of every object archive: loose files first, then pack members; each name once"""
    content = os.path.join(game, "content")
    if not os.path.isdir(content):
        raise SystemExit("no content/ folder in %s" % game)
    seen = set()
    packs = []
    for root, _, files in os.walk(content):
        for f in sorted(files):
            path = os.path.join(root, f)
            low = f.lower()
            if low.endswith(".pack"):
                packs.append(path)
                continue
            if not low.endswith(ARCHIVE_EXTENSIONS) or stage_folder(root):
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


def safe_name(name):
    """a file name for the archive name (letters, digits, _ . - kept)"""
    return re.sub(r"[^A-Za-z0-9_.-]", "_", name) or "unnamed"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--game", required=True, help="the game folder with content/ (for example build/sd-game)")
    ap.add_argument("--out", default=os.path.join("build", "props", "all"))
    ap.add_argument("--max-texture", type=int, default=256,
                    help="halve textures larger than this many texels a side (0: full size; larger files)")
    ap.add_argument("--only", help="only archives whose name contains this text (any case)")
    args = ap.parse_args()

    os.makedirs(args.out, exist_ok=True)
    rows = []
    exported = skipped = failed = 0
    for name, where, data in archives(args.game):
        if args.only and args.only.lower() not in name.lower():
            continue
        row = {"archive": name, "result": "", "triangles": "", "models": "", "source": where}
        try:
            body, summary = eg.export_archive_data(name, where, data, args.max_texture)
            eg.publish(os.path.join(args.out, safe_name(name) + ".glb"), body)
            row.update(result="exported", triangles=summary["triangles"], models=" ".join(summary["models"]))
            exported += 1
        except eg.BuildError as exc:
            text = str(exc)
            row["result"] = "skipped: " + text
            skipped += 1
        except Exception as exc:  # one odd archive must not stop the rest
            row["result"] = "failed: %s: %s" % (type(exc).__name__, exc)
            failed += 1
        rows.append(row)
        print("%-24s %s" % (name, row["result"] if row["result"] != "exported" else
                            "exported (%s triangles)" % row["triangles"]))

    index = os.path.join(args.out, "index.csv")
    with open(index, "w", newline="", encoding="utf-8") as h:
        w = csv.DictWriter(h, fieldnames=["archive", "result", "triangles", "models", "source"])
        w.writeheader()
        w.writerows(rows)
    print("\n%d exported, %d skipped (no models, or only animated characters), %d failed" % (exported, skipped, failed))
    print("files and index.csv in %s" % os.path.abspath(args.out))


if __name__ == "__main__":
    main()
