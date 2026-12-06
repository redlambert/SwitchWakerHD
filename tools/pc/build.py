#!/usr/bin/env python3
"""(this fork) The whole PC side in one command: get the latest code from GitHub, build, and copy to the SD card.

  py D:\\SwitchWaking\\SwitchWakerHD\\tools\\pc\\build.py --card E:

  1. saves the newest game log from the card into D:\\SwitchWaking\\SwitchWakerHD\\logs (the last playthrough's), and
     the colour page's pictures the game wrote into D:\\SwitchWaking\\SwitchWakerHD\\ui-export\\link-appearance
  2. stops if GitHub's Switch check already failed on the latest commit (never waits for it)
  3. brings the latest commit from GitHub onto the PC. A PC file it replaces is copied to D:\\SwitchWaking\\SwitchWakerHD\\backups
     first. It stops instead if a PC file is newer than GitHub and was never uploaded (sync_to_github.py sends it)
  4. the game build (make_sd.py), only when something that goes into wwhd.nro changed since the last one
  5. the props' cache files (kit_models.py) and, with your painting in wwhd-mods\\dyer-paint, the dyer's colours
     (dyer_look.py)
  6. copies to the card: wwhd.nro, dyer_look.bin, the mod's manifest.json and props, and the .kit-models files
Everything it prints also goes to D:\\SwitchWaking\\SwitchWakerHD\\logs\\build-<date>.txt: that file is what to send when anything fails.

options: --card E:      the SD card (a drive letter or a folder); without it nothing is copied to the card
         --rebuild      run the game build even if nothing in the code changed
         --card-only    only copy what is already built to the card
         --no-wait      (kept so older commands still work; it never waits now)
         --force        bring GitHub's files over newer, never-uploaded PC files (they still go to backups first)
"""
import argparse
import datetime
import glob
import json
import os
import shutil
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import github_copy as g  # noqa: E402

LOGS = os.path.join(g.ROOT, "logs")
GUEST_MOD = os.path.join(g.MODS, "link-appearance-wall-spot.zip")
PAINT = os.path.join(g.MODS, "dyer-paint")
SD_OUT = os.path.join(g.ROOT, "build", "sd", "switch", "wwhd")
KIT_OUT = os.path.join(g.ROOT, "build", "sd-edit", "switch", "wwhd", "mods", g.MOD_ID, ".kit-models")
LAST = os.path.join(g.ROOT, "build", "pc-last-build.json")
STAMP = datetime.datetime.now().strftime("%Y-%m-%d_%H-%M-%S")


class Tee:
    def __init__(self, path):
        os.makedirs(os.path.dirname(path), exist_ok=True)
        self.f = open(path, "w", encoding="utf-8")
        self.out = sys.stdout

    def write(self, s):
        self.out.write(s)
        self.f.write(s)
        self.f.flush()

    def flush(self):
        self.out.flush()


def card_root(arg):
    c = arg.strip().strip('"')
    if len(c) == 1:
        c += ":"
    if len(c) == 2 and c[1] == ":":
        c += "\\"
    wwhd = os.path.join(c, "switch", "wwhd")
    if not os.path.isdir(wwhd):
        g.fail("%s has no switch\\wwhd folder. Is %s the SD card?" % (c, arg))
    return wwhd


def save_card_log(wwhd):
    logs = glob.glob(os.path.join(wwhd, "logs", "*.log"))
    if not logs:
        print("No game log on the card yet.")
        return
    newest = max(logs, key=os.path.getmtime)
    os.makedirs(LOGS, exist_ok=True)
    dst = os.path.join(LOGS, os.path.basename(newest))
    shutil.copy2(newest, dst)
    print("Last playthrough's game log saved: %s" % dst)


def save_ui_export(wwhd):
    """(Dec 5 2026) the colour page's pictures the game wrote to the card (ui-export\\link-appearance: one PNG per box
    and layout-<view>.json) copied to SwitchWakerHD\\ui-export\\link-appearance, to paint over"""
    src = os.path.join(wwhd, "ui-export", "link-appearance")
    if not os.path.isdir(src):
        return
    dst = os.path.join(g.ROOT, "ui-export", "link-appearance")
    os.makedirs(dst, exist_ok=True)
    n = 0
    for f in sorted(os.listdir(src)):
        if os.path.isfile(os.path.join(src, f)):
            shutil.copy2(os.path.join(src, f), os.path.join(dst, f))
            n += 1
    print("The colour page's pictures (%d files) saved: %s" % (n, dst))


def wait_for_check(sha, no_wait):
    """stops only if GitHub's check already failed on this commit; never waits for it (the PC build is the real
    check, and waiting doubled the time of every build)"""
    runs = [r for r in g.check_runs(sha) if r[0].startswith(("Switch build", "Mod tool tests"))]
    bad = [r for r in runs if r[1] == "completed" and r[2] not in ("success", "skipped", "neutral", "cancelled")]
    if bad:
        g.fail("GitHub's Switch check already failed on this commit, so the PC build would fail too:\n" +
               "\n".join("  %s: %s  %s" % (r[0], r[2], r[3]) for r in bad) +
               "\nSend me that link (or a screenshot of the page). Nothing was changed on the PC.")
    if any(r[1] != "completed" for r in runs):
        print("GitHub's Switch check is still running; not waiting for it.")
    elif runs:
        print("GitHub's Switch check passed on this commit.")


def bring_from_github(sha, when, force):
    gh = g.github_files(sha)
    updates, unsent = [], []
    for rel in sorted(gh):
        if rel.split("/")[0] in g.SKIP_TOP:
            continue
        if rel.startswith(g.MODS_IN_REPO + "/") and \
                not g._matches(rel[len(g.MODS_IN_REPO) + 1:], g.MODS_DOWNLOAD):
            continue  # the manifest, reports and layouts belong to the PC (Blender writes them)
        p = g.pc_path(rel)
        if os.path.isfile(p):
            if g.same(g.read(p), gh[rel]):
                continue
            if os.path.getmtime(p) > when + 60 and not force:
                unsent.append(rel)
                continue
        updates.append(rel)
    if unsent:
        g.fail("these PC files are newer than GitHub's latest commit and were never uploaded:\n" +
               "\n".join("  " + r for r in unsent[:40]) + ("\n  ... and %d more" % (len(unsent) - 40)
                                                           if len(unsent) > 40 else "") +
               "\nRun sync_to_github.py and upload them first, so nothing is lost. Nothing was changed on the PC.")
    backup = os.path.join(g.ROOT, "backups", STAMP)
    replaced = 0
    for rel in updates:
        p = g.pc_path(rel)
        if os.path.isfile(p):
            b = os.path.join(backup, *rel.split("/"))
            os.makedirs(os.path.dirname(b), exist_ok=True)
            shutil.copy2(p, b)
            replaced += 1
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f:
            f.write(gh[rel])
    if updates:
        print("Brought %d file(s) from GitHub onto the PC (%d replaced; the old copies are in %s)" %
              (len(updates), replaced, backup))
        for rel in updates[:30]:
            print("  " + rel)
        if len(updates) > 30:
            print("  ... and %d more" % (len(updates) - 30))
    else:
        print("The PC already has everything from GitHub.")


def run(cmd, what):
    print("\n> " + " ".join('"%s"' % c if " " in c else c for c in cmd), flush=True)
    p = subprocess.Popen(cmd, cwd=g.ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                         encoding="utf-8", errors="replace")
    for line in p.stdout:
        sys.stdout.write(line)
    if p.wait() != 0:
        g.fail("%s failed (exit code %d). Send me %s" % (what, p.returncode, sys.stdout.f.name))


def build(rebuild):
    wua = sorted(glob.glob(os.path.join(g.ROOT, "rom", "*.wua")))
    if not wua:
        g.fail("no .wua game file in %s" % os.path.join(g.ROOT, "rom"))
    if not os.path.isfile(GUEST_MOD):
        g.fail("the mod package %s is missing" % GUEST_MOD)
    fingerprint = g.code_hash([GUEST_MOD])
    last = {}
    if os.path.isfile(LAST):
        with open(LAST) as f:
            last = json.load(f)
    nro = os.path.join(SD_OUT, "wwhd.nro")
    game_built = False
    if rebuild or last.get("code") != fingerprint or not os.path.isfile(nro):
        print("\n=== Game build (10 to 15 minutes) ===")
        run([sys.executable, os.path.join("tools", "switch", "make_sd.py"), "--wua", wua[0],
             "--guest-mod", "story-notebook", "--guest-mod", GUEST_MOD], "The game build")
        with open(LAST, "w") as f:
            json.dump({"code": fingerprint, "when": STAMP}, f)
        game_built = True
    else:
        print("\n=== Game build skipped: nothing that goes into wwhd.nro changed since %s ===" % last.get("when"))

    print("\n=== Props' cache files ===")
    run([sys.executable, os.path.join("tools", "switch", "kit_models.py"), "--mod", g.EDIT, "--edit", g.EDIT],
        "The cache build")
    if os.path.isdir(PAINT):
        print("\n=== The dyer's colours from your painting ===")
        run([sys.executable, os.path.join("tools", "story_mods", "dyer_look.py"), "--game",
             os.path.join("build", "sd-game"), "--paint", PAINT], "dyer_look.py")
    else:
        print("\nNo %s folder, so dyer_look.bin isn't made (the card keeps its own)." % PAINT)
    return game_built


def replace_folder(src, dst, label):
    if not os.path.isdir(src):
        g.fail("%s is missing, so %s can't be copied" % (src, label))
    if os.path.isdir(dst):
        shutil.rmtree(dst)
    shutil.copytree(src, dst)
    print("  %s: %d file(s)" % (label, len(os.listdir(dst))))


def copy_to_card(wwhd):
    print("\n=== Copying to the card (%s) ===" % wwhd)
    nro = os.path.join(SD_OUT, "wwhd.nro")
    if not os.path.isfile(nro):
        g.fail("there is no built wwhd.nro yet (%s)" % nro)
    shutil.copyfile(nro, os.path.join(wwhd, "wwhd.nro"))
    print("  wwhd.nro")
    look = os.path.join(SD_OUT, "dyer_look.bin")
    if os.path.isdir(PAINT) and os.path.isfile(look):
        shutil.copyfile(look, os.path.join(wwhd, "dyer_look.bin"))
        print("  dyer_look.bin")
    edit = os.path.join(wwhd, "mods", g.MOD_ID, "edit")
    os.makedirs(edit, exist_ok=True)
    shutil.copyfile(os.path.join(g.EDIT, "manifest.json"), os.path.join(edit, "manifest.json"))
    print("  mods\\%s\\edit\\manifest.json" % g.MOD_ID)
    replace_folder(os.path.join(g.EDIT, "assets", "props"), os.path.join(edit, "assets", "props"),
                   "mods\\%s\\edit\\assets\\props" % g.MOD_ID)
    replace_folder(KIT_OUT, os.path.join(wwhd, "mods", g.MOD_ID, ".kit-models"), "mods\\%s\\.kit-models" % g.MOD_ID)
    # (Dec 5 2026) your own pictures for the colour page (wwhd-mods\\link-appearance-edit\\assets\\ui): on the card as
    # they are on the PC (none on the PC: none on the card, the game's pieces again)
    ui_src = os.path.join(g.EDIT, "assets", "ui")
    ui_dst = os.path.join(edit, "assets", "ui")
    if os.path.isdir(ui_src) and os.listdir(ui_src):
        replace_folder(ui_src, ui_dst, "mods\\%s\\edit\\assets\\ui" % g.MOD_ID)
    elif os.path.isdir(ui_dst):
        shutil.rmtree(ui_dst)
        print("  mods\\%s\\edit\\assets\\ui: removed (no pictures of yours on the PC)" % g.MOD_ID)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--card")
    ap.add_argument("--rebuild", action="store_true")
    ap.add_argument("--card-only", action="store_true")
    ap.add_argument("--no-wait", action="store_true")
    ap.add_argument("--force", action="store_true")
    a = ap.parse_args()
    sys.stdout = Tee(os.path.join(LOGS, "build-%s.txt" % STAMP))
    if not os.path.isfile(os.path.join(g.ROOT, "tools", "switch", "make_sd.py")):
        g.fail("this script must stay in SwitchWakerHD\\tools\\pc")
    wwhd = card_root(a.card) if a.card else None
    if a.card_only:
        if not wwhd:
            g.fail("--card-only needs --card, for example --card E:")
        copy_to_card(wwhd)
        print("\nDone. Copied to the card.")
        return
    if wwhd:
        save_card_log(wwhd)
        save_ui_export(wwhd)

    sha, msg, when = g.latest_commit()
    print("GitHub's latest commit: %s \"%s\"" % (sha[:7], msg))
    wait_for_check(sha, a.no_wait)
    bring_from_github(sha, when, a.force)
    game_built = build(a.rebuild)
    if wwhd:
        copy_to_card(wwhd)
    else:
        print("\nNot copied to the card (no --card). To copy what was just built:\n"
              "  py %s --card E: --card-only" % os.path.abspath(__file__))
    print("\nDone: commit %s, game build %s. This run's log: %s" %
          (sha[:7], "made" if game_built else "skipped (no code changes)", sys.stdout.f.name))


if __name__ == "__main__":
    main()
