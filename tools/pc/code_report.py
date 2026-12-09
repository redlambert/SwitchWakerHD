#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""(this fork, Dec 8 2026) A report of the game's own code on the light and shadow path, for working out where the
shadows' light direction is made (Link's color picker mode). Reads the recompiled code the PC build leaves in
build\\gen and writes ONE text file: nothing is changed, nothing is built.

  py D:\\SwitchWaking\\SwitchWakerHD\\tools\\pc\\code_report.py

writes D:\\SwitchWaking\\SwitchWakerHD\\build\\light_code_report.txt (send that file).

What it holds
  1. the functions named below (the shadow setup, the cascade job, the environment upload, the light setters, Link's
     light state), whole
  2. what they call, two calls deep, and who calls the shadow ones (one call up), whole, up to a size limit
  3. every function that stores to the offsets where the sun's direction sits in the shadow units (+0x154, +0x274,
     +0x4C0) or in the three light-orientation objects (+0x74, +0x84, +0x94 together), named and ranked; the top
     ones whole
  4. every function that names the environment light (10475A68), the shadow render manager (101F95D0) or the
     j3dSys view (104B45F8)
The file is your own game's code, made on your PC from your copy: for working on this mod, not for sharing.
"""
import argparse
import glob
import os
import re
import sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))

TARGETS = {
    "027C93A8": "the shadow cascade job's setup (worker; r3 = a shadow unit)",
    "027987BC": "updateShadowSurface",
    "027FB678": "uploadShadowEnvironment",
    "02736C10": "hdLayerShadow drawShadowPass",
    "02565E0C": "dKyr_sun_move (places the sun's sprite: NOT the shadows' source, build 26)",
    "0255E854": "dKy_setLight (per-frame child 8)",
    "02558C40": "dScnKy_env_light_c::setLight",
    "025626A4": "dScnKy_env_light_c::settingTevStruct (an actor's light state)",
    "025615B8": "settingTevStruct_plightcol_plus",
    "02527FE0": "set_light_direction (an HD light; called 0 times in build 26's session)",
    "02527F88": "set_light_position",
    "02527EF4": "light_ctor",
    "023D8454": "daPy_lk_c::updateDLSetLight (Link)",
    "023D8DF0": "daPy_lk_c::entryDLSetLight (Link)",
}
CALLERS_OF = ("027C93A8", "027987BC", "027FB678", "02736C10", "02527FE0")
GLOBALS = {"10475A68": "g_env_light", "101F95D0": "the shadow render manager", "104B45F8": "j3dSys's view"}
UNIT_OFFSETS = ((340, 0x154), (628, 0x274), (1216, 0x4C0))
ORIENT_OFFSETS = ((116, 0x74), (132, 0x84), (148, 0x94))

HEAD = re.compile(r"^void f_([0-9A-F]{8})(_orig)?\(Cpu\* __restrict c\) \{(.*)$")
CALL = re.compile(r"\b(?:f|hook)_([0-9A-F]{8})(?:_orig)?\(")
MAX_TOTAL = 6 * 1024 * 1024   # the whole report
MAX_FUNC_LINES = 1500         # one function's body (longer ones are cut, said so)


def read_functions(gen):
    funcs = {}  # "XXXXXXXX" or "XXXXXXXX_orig" -> (file, lines)
    files = sorted(glob.glob(os.path.join(gen, "**", "*.c"), recursive=True))
    for path in files:
        try:
            with open(path, encoding="utf-8", errors="replace") as f:
                lines = f.read().split("\n")
        except OSError:
            continue
        i = 0
        while i < len(lines):
            m = HEAD.match(lines[i])
            if not m:
                i += 1
                continue
            key = m.group(1) + (m.group(2) or "")
            if m.group(3).rstrip().endswith("}"):  # a one-line function (a hook's entry)
                funcs.setdefault(key, (path, [lines[i]]))
                i += 1
                continue
            j = i + 1
            while j < len(lines) and lines[j] != "}":
                j += 1
            funcs.setdefault(key, (path, lines[i:j + 1]))
            i = j + 1
    return funcs, len(files)


def body_of(funcs, addr):
    """the real code: f_X_orig when X is hooked (f_X only forwards to the hook)"""
    if addr + "_orig" in funcs:
        return funcs[addr + "_orig"]
    return funcs.get(addr)


def calls_in(lines, self_addr):
    out = []
    for ln in lines[1:]:
        for a in CALL.findall(ln):
            if a != self_addr and a not in out:
                out.append(a)
    return out


def offset_hits(lines, pairs):
    found = []
    text = "\n".join(lines)
    for dec, hx in pairs:
        if re.search(r"(?<![0-9A-Za-z_])(?:%d|0x0*%X|0x0*%x)u?(?![0-9A-Za-z_])" % (dec, hx, hx), text):
            found.append("+0x%X" % hx)
    return found


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--gen", default=os.path.join(ROOT, "build", "gen"))
    ap.add_argument("--out", default=os.path.join(ROOT, "build", "light_code_report.txt"))
    a = ap.parse_args()
    if not os.path.isdir(a.gen):
        sys.exit("No recompiled code at %s: run the PC build once first:\n  py %s --card E:" % (
            a.gen, os.path.join(ROOT, "tools", "pc", "build.py")))
    print("Reading the recompiled code in %s ..." % a.gen)
    funcs, nfiles = read_functions(a.gen)
    addrs = sorted({k[:8] for k in funcs})
    print("  %d files, %d functions" % (nfiles, len(addrs)))

    # the call graph
    calls = {}
    for ad in addrs:
        b = body_of(funcs, ad)
        calls[ad] = calls_in(b[1], ad) if b else []
    callers = {}
    for ad, cs in calls.items():
        for t in cs:
            callers.setdefault(t, []).append(ad)

    out, size = [], 0
    written = set()

    def emit(text):
        nonlocal size
        out.append(text)
        size += len(text) + 1

    def emit_func(ad, why):
        if ad in written:
            emit("== f_%s: %s (already above)" % (ad, why))
            return
        b = body_of(funcs, ad)
        if not b:
            emit("== f_%s: %s: NOT FOUND in build\\gen" % (ad, why))
            return
        if size > MAX_TOTAL:
            emit("== f_%s: %s: left out (the report's size limit)" % (ad, why))
            return
        written.add(ad)
        path, lines = b
        emit("")
        emit("=" * 100)
        emit("== f_%s: %s   [%s, %d lines; calls %s; called by %s]" % (
            ad, why, os.path.relpath(path, a.gen), len(lines), " ".join(calls.get(ad, [])[:40]) or "nothing",
            " ".join(callers.get(ad, [])[:40]) or "nothing found"))
        emit("=" * 100)
        for ln in lines[:MAX_FUNC_LINES]:
            emit(ln)
        if len(lines) > MAX_FUNC_LINES:
            emit("    ... (%d more lines cut)" % (len(lines) - MAX_FUNC_LINES))

    emit("Light and shadow code report (code_report.py, Dec 8 2026): %d functions in %d files of %s" % (len(addrs), nfiles, a.gen))
    emit("")

    # 3 and 4 first, as a summary
    unit_rank, orient_rank, glob_hits = [], [], {g: [] for g in GLOBALS}
    for ad in addrs:
        b = body_of(funcs, ad)
        if not b:
            continue
        u = offset_hits(b[1], UNIT_OFFSETS)
        o = offset_hits(b[1], ORIENT_OFFSETS)
        if len(u) >= 2:
            unit_rank.append((len(u), ad, u))
        if len(o) == 3:
            orient_rank.append((3, ad, o))
        text = "\n".join(b[1])
        low = text.lower()
        for g in GLOBALS:
            hi, lo = int(g[:4], 16), int(g[4:], 16)
            if lo >= 0x8000:
                hi += 1  # addi's sign
            if g.lower() in low or (re.search(r"0x0*%x0000u" % hi, low) and re.search(r"0x0*%xu" % lo, low)):
                glob_hits[g].append(ad)
    unit_rank.sort(key=lambda t: (-t[0], t[1]))
    orient_rank.sort(key=lambda t: t[1])
    emit("-- functions naming two or more of the shadow unit's sun offsets (+0x154 +0x274 +0x4C0): %d" % len(unit_rank))
    for n, ad, u in unit_rank[:200]:
        emit("   f_%s  %s  (%d lines)" % (ad, " ".join(u), len(body_of(funcs, ad)[1])))
    emit("-- functions naming all of the light orientation's rows (+0x74 +0x84 +0x94): %d" % len(orient_rank))
    for n, ad, o in orient_rank[:200]:
        emit("   f_%s  (%d lines)" % (ad, len(body_of(funcs, ad)[1])))
    for g, name in GLOBALS.items():
        emit("-- functions naming %s (%s): %d: %s" % (g, name, len(glob_hits[g]), " ".join(glob_hits[g][:300])))
    for t in CALLERS_OF:
        emit("-- callers of f_%s (%s): %s" % (t, TARGETS[t], " ".join(callers.get(t, [])) or "none found"))
    emit("")

    # 1: the named functions
    for ad, why in TARGETS.items():
        emit_func(ad, why)
    # 2: two calls deep from the shadow ones, and one up
    for t in ("027C93A8", "027987BC", "027FB678", "02736C10"):
        for c1 in calls.get(t, []):
            emit_func(c1, "called by f_%s" % t)
            for c2 in calls.get(c1, []):
                b = body_of(funcs, c2)
                if b and len(b[1]) <= 600:
                    emit_func(c2, "called by f_%s (from f_%s)" % (c1, t))
    for t in CALLERS_OF:
        for c in callers.get(t, [])[:12]:
            emit_func(c, "calls f_%s" % t)
    # 3: the top writers of the unit's offsets
    for n, ad, u in unit_rank[:25]:
        emit_func(ad, "names the shadow unit's sun offsets %s" % " ".join(u))
    for n, ad, o in orient_rank[:15]:
        emit_func(ad, "names the light orientation's rows")

    os.makedirs(os.path.dirname(a.out), exist_ok=True)
    with open(a.out, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out) + "\n")
    print("Wrote %s (%.1f MB, %d functions whole)" % (a.out, size / 1048576.0, len(written)))
    print("Send that file.")


if __name__ == "__main__":
    main()
