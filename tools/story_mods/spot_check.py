#!/usr/bin/env python3
"""SwitchWakerHD (this fork): which of the game's own characters and objects stand near a spot.

For placing a mod's character (a manifest "actors" entry) without crowding the game's: reads the room actor
lists from the player's own game files (as npc_catalogue.py does) and prints every actor within --radius of
the spot, in every layer. Layer R is always there; layers 0 to B are the game's alternatives for story points
and times of day, so an actor listed only in some layers shows up only at some points of the story.

usage: spot_check.py --game <game dir with content/> --x X --z Z [--stage sea] [--room 11] [--radius 300]
example (Windfall's town square): spot_check.py --game build/sd-game --x 650 --z -201150
"""
import argparse
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import npc_catalogue  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--game", required=True, help="the game folder with content/ (for example build/sd-game)")
    ap.add_argument("--x", type=float, required=True)
    ap.add_argument("--z", type=float, required=True)
    ap.add_argument("--stage", default="sea")
    ap.add_argument("--room", type=int, default=11)
    ap.add_argument("--radius", type=float, default=300.0)
    args = ap.parse_args()

    _, acts = npc_catalogue.read_game(args.game, {args.stage})
    near = {}
    for stage, room, layer, name, x, z in acts:
        if stage != args.stage or room != args.room:
            continue
        dist = math.hypot(x - args.x, z - args.z)
        if dist > args.radius:
            continue
        key = (name, x, z)
        entry = near.setdefault(key, {"dist": dist, "layers": set()})
        entry["layers"].add(layer)

    print("%s room %d, within %d of x %d z %d:" % (args.stage, args.room, args.radius, args.x, args.z))
    if not near:
        print("  nothing: the spot is clear in every layer")
        return
    order = sorted(near.items(), key=lambda kv: kv[1]["dist"])
    for (name, x, z), entry in order:
        layers = sorted(entry["layers"], key=lambda l: (l != "R", l))
        print("  %-8s %5d away  at x %6d z %8d  layers %s" % (name, entry["dist"], x, z, " ".join(layers)))


if __name__ == "__main__":
    main()
