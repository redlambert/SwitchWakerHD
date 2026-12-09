#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""(this fork, Dec 9 2026) A report of the game's own code on Link's head turning toward people (Link's look build
36e), the same way code_report.py does the light: reads the recompiled code the PC build leaves in build\\gen and writes
ONE text file. Nothing is changed, nothing is built.

  py D:\\SwitchWaking\\SwitchWakerHD\\tools\\pc\\look_code_report.py

writes D:\\SwitchWaking\\SwitchWakerHD\\build\\look_code_report.txt (send that file).

What it holds
  1. daPy_lk_c::execute and setNeckAngle whole, and what setNeckAngle calls (two deep)
  2. dAttLook_c (convPId, init, proc, request, requestF) whole, and who calls request/requestF (listed; the first few
     whole)
  3. every function naming Link's +0x65B0, +0x65B4, +0x65B8 (the lock-on and the two actor pointers that held the
     dyer's address in build 36d's 16:23 log) or the attention's +0x60 / +0xE8 together with dAttLook (listed; the
     ones in Link's code whole)
The file is your own game's code, made on your PC from your copy: for working on this mod, not for sharing.
"""
import argparse
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import code_report as cr  # noqa: E402

TARGETS = {
    "0240CDD0": "daPy_lk_c::execute (the 16:23 crash returned into it at 0240D314)",
    "02400C4C": "daPy_lk_c::setNeckAngle",
    "024EBD10": "dAttLook_c::convPId",
    "024EBD4C": "dAttLook_c::init",
    "024EBD64": "dAttLook_c::proc",
    "024EBD80": "dAttLook_c::request",
    "024EBF40": "dAttLook_c::requestF",
}
LINK_OFFSETS = ((0x65B0 + 0, 0x65B0), (0x65B4, 0x65B4), (0x65B8, 0x65B8))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--gen", default=os.path.join(cr.ROOT, "build", "gen"))
    ap.add_argument("--out", default=os.path.join(cr.ROOT, "build", "look_code_report.txt"))
    a = ap.parse_args()
    if not os.path.isdir(a.gen):
        sys.exit("No recompiled code at %s: run the PC build once first:\n  py %s --card E:" % (
            a.gen, os.path.join(cr.ROOT, "tools", "pc", "build.py")))
    print("Reading the recompiled code in %s ..." % a.gen, flush=True)
    funcs, nfiles = cr.read_functions(a.gen)
    addrs = sorted({k[:8] for k in funcs})
    print("  %d files, %d functions" % (nfiles, len(addrs)), flush=True)
    calls, callers = {}, {}
    for i, ad in enumerate(addrs):
        b = cr.body_of(funcs, ad)
        calls[ad] = cr.calls_in(b[1], ad) if b else []
        for t in calls[ad]:
            callers.setdefault(t, []).append(ad)
        if i % 5000 == 0:
            print("[%d/%d] the call graph" % (i, len(addrs)), flush=True)

    out, written, size = [], set(), [0]

    def emit(t):
        out.append(t)
        size[0] += len(t) + 1

    def emit_func(ad, why):
        if ad in written:
            emit("== f_%s: %s (already above)" % (ad, why))
            return
        b = cr.body_of(funcs, ad)
        if not b:
            emit("== f_%s: %s: NOT FOUND in build\\gen" % (ad, why))
            return
        if size[0] > cr.MAX_TOTAL:
            emit("== f_%s: %s: left out (the report's size limit)" % (ad, why))
            return
        written.add(ad)
        path, lines = b
        emit("")
        emit("=" * 100)
        emit("== f_%s: %s   [%s, %d lines; calls %s; called by %s]" % (
            ad, why, os.path.relpath(path, a.gen), len(lines), " ".join(calls.get(ad, [])[:60]) or "nothing",
            " ".join(callers.get(ad, [])[:60]) or "nothing found"))
        emit("=" * 100)
        for ln in lines[:4000]:
            emit(ln)
        if len(lines) > 4000:
            emit("    ... (%d more lines cut)" % (len(lines) - 4000))

    emit("Link's look code report (look_code_report.py, Dec 9 2026): %d functions in %d files of %s" % (len(addrs), nfiles, a.gen))
    hits = []
    for ad in addrs:
        b = cr.body_of(funcs, ad)
        if b:
            h = cr.offset_hits(b[1], LINK_OFFSETS)
            if h:
                hits.append((ad, h, len(b[1])))
    emit("-- functions naming Link's +0x65B0/+0x65B4/+0x65B8: %d" % len(hits))
    for ad, h, n in hits[:400]:
        emit("   f_%s  %s  (%d lines)" % (ad, " ".join(h), n))
    for t in ("024EBD80", "024EBF40", "024EBD10", "02400C4C"):
        emit("-- callers of f_%s (%s): %s" % (t, TARGETS[t], " ".join(callers.get(t, [])) or "none found"))
    emit("")
    for ad, why in TARGETS.items():
        emit_func(ad, why)
    for c1 in calls.get("02400C4C", []):
        emit_func(c1, "called by setNeckAngle")
        for c2 in calls.get(c1, []):
            b = cr.body_of(funcs, c2)
            if b and len(b[1]) <= 800:
                emit_func(c2, "called by f_%s (from setNeckAngle)" % c1)
    for t in ("024EBD80", "024EBF40", "024EBD10"):
        for c in callers.get(t, [])[:8]:
            emit_func(c, "calls f_%s (%s)" % (t, TARGETS[t]))
    for ad, h, n in hits:
        if "023" <= ad[:3] <= "0241" and n <= 3000:  # Link's own code (d_a_player_*: 023xxxxx..0241xxxx)
            emit_func(ad, "names Link's %s" % " ".join(h))
    os.makedirs(os.path.dirname(a.out), exist_ok=True)
    with open(a.out, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out) + "\n")
    print("Wrote %s (%.1f MB, %d functions whole)" % (a.out, size[0] / 1048576.0, len(written)))
    print("Send that file.")


if __name__ == "__main__":
    main()
