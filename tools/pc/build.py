#!/usr/bin/env python3
"""(this fork) The whole PC side in one command: get the latest code from GitHub, build, and copy to the SD card.

  py D:\\SwitchWaking\\SwitchWakerHD\\tools\\pc\\build.py --card E:

  1. saves the newest game log from the card into D:\\SwitchWaking\\SwitchWakerHD\\logs (the last playthrough's), and
     the colour page's pictures the game wrote into D:\\SwitchWaking\\SwitchWakerHD\\ui-export\\link-appearance (the
     Story Notebook page's into ui-export\\story-notebook)
  2. stops if GitHub's Switch check already failed on the latest commit (never waits for it)
  3. brings the latest commit from GitHub onto the PC. A PC file it replaces is copied to D:\\SwitchWaking\\SwitchWakerHD\\backups
     first. It stops instead if a PC file is newer than GitHub and was never uploaded (sync_to_github.py sends it)
  4. the game build (make_sd.py), only when something that goes into wwhd.nro changed since the last one
  5. stops if the Blender export report is older than the PC's export script (re-run it in Blender first), then
     the props' cache files (kit_models.py) and, with your painting in wwhd-mods\\dyer-paint, the dyer's colours
     (dyer_look.py)
  6. copies it all to the card: wwhd.nro, dyer_look.bin, the mod's manifest.json, props, your pictures and layout.json (assets\\ui)
     and the .kit-models files. The card must be in the PC (--card E:). Then the Story Notebook's model and townspeople's names
     (story_cache.py), which the Switch can't build itself
Everything it prints also goes to D:\\SwitchWaking\\SwitchWakerHD\\logs\\build-<date>.txt: that file is what to send when anything fails.

options: --card E:      the SD card (a drive letter or a folder): needed. The last game log and the colour page's
                        pictures are saved from it first (step 1), then the build is copied onto it (step 6)
         --rebuild      run the game build even if nothing in the code changed
         --card-only    only copy what is already built onto the card
         --zip-only     only pack what is already built into a zip in Downloads (no card needed)
         --no-wait      (kept so older commands still work; it never waits now)
         --mods-off     only switch off every mod on the card except the Story Notebook and Link's look (for a game that no
                        longer starts); the game's Mods tab turns them on again
         --force        bring GitHub's files over newer, never-uploaded PC files (they still go to backups first)
"""
import argparse
import datetime
import glob
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import time
import urllib.request
import zipfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import github_copy as g  # noqa: E402
import mod_text  # noqa: E402

LOGS = os.path.join(g.ROOT, "logs")
PAINT = os.path.join(g.MODS, "dyer-paint")
MOD_LIST = os.path.join(os.path.dirname(os.path.abspath(__file__)), "mods.json")
MOD_ZIPS = os.path.join(g.ROOT, "build", "mod-downloads")
MOD_TEXT = os.path.join(MOD_ZIPS, "text")  # (Dec 21 2026) the packages with this fork's text (mod_text.py)
ALWAYS_ON = ("story-notebook", g.MOD_ID)  # --mods-off leaves these alone
SD_OUT = os.path.join(g.ROOT, "build", "sd", "switch", "wwhd")
KIT_OUT = os.path.join(g.ROOT, "build", "sd-edit", "switch", "wwhd", "mods", g.MOD_ID, ".kit-models")
LAST = os.path.join(g.ROOT, "build", "pc-last-build.json")
STAMP = datetime.datetime.now().strftime("%Y-%m-%d_%H-%M-%S")
# (Dec 20 2026) the colour page's overhaul (Links_Look_UI.png): the layout's version (link_appearance_page.h
# Layout::layout_version) and the mockup's colours set once in your colors.json
LAYOUT_VERSION = 2
COLORS_VERSION = 2
OVERHAUL_COLORS = {
    "tab-colors": "2143B8", "tab-colors-off": "2143B8", "tab-colors-outline": "F6F3E1", "tab-colors-off-outline": "F6F3E1",
    "tab-outfits": "386E09", "tab-outfits-off": "386E09", "tab-outfits-outline": "F6F3E1", "tab-outfits-off-outline": "F6F3E1",
    "button": "152904", "button-off": "676B63", "hint": "DEDEE2", "hint-outline": "1F378C",
    "editing-label": "FFFFFF", "editing-label-outline": "468E3A", "editing-name": "4B612B",
    "button-letter": "0C0E16",
}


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
    and layout-<view>.json) copied to SwitchWakerHD\\ui-export\\link-appearance, to paint over. (Dec 7 2026) The
    Story Notebook page's the same way (ui-export\\story-notebook), into their own folder"""
    for folder, what in (("link-appearance", "The colour page's pictures"), ("story-notebook", "The Story Notebook page's pictures")):
        src = os.path.join(wwhd, "ui-export", folder)
        if not os.path.isdir(src):
            continue
        dst = os.path.join(g.ROOT, "ui-export", folder)
        os.makedirs(dst, exist_ok=True)
        n = 0
        for f in sorted(os.listdir(src)):
            if os.path.isfile(os.path.join(src, f)):
                shutil.copy2(os.path.join(src, f), os.path.join(dst, f))
                n += 1
        print("%s (%d files) saved: %s" % (what, n, dst))
    # (Dec 9 2026, Custom Looks) the colour page's layout file for you to edit: made once from the one the game wrote
    # (every place, size and word of the page as the build has them), when you have none yet. Copied to the card with
    # your pictures (step 6); the game reads it each time the page opens
    layout = os.path.join(g.EDIT, "assets", "ui", "layout.json")
    defaults = os.path.join(g.ROOT, "ui-export", "link-appearance", "layout-defaults.json")
    # (Dec 20 2026) the overhaul (Links_Look_UI.png): a layout.json from before it (no "layout-version", or an older
    # one) is kept as layout-before-overhaul.json and no longer used, so the new layout shows; a new layout.json is
    # made from the new game's layout-defaults.json once the game has written one (after the page's first opening)
    def layout_version(path):
        try:
            with open(path, encoding="utf-8") as f:
                return float(json.load(f).get("layout-version", 0))
        except Exception:
            return 0.0
    if os.path.isfile(layout) and layout_version(layout) < LAYOUT_VERSION:
        old = os.path.join(os.path.dirname(layout), "layout-before-overhaul.json")
        if os.path.isfile(old):
            os.remove(old)
        os.rename(layout, old)
        print("Your layout.json is from before the menu overhaul: kept as %s and no longer used" % old)
    if not os.path.isfile(layout) and os.path.isfile(defaults) and layout_version(defaults) >= LAYOUT_VERSION:
        os.makedirs(os.path.dirname(layout), exist_ok=True)
        shutil.copy2(defaults, layout)
        print("The colour page's layout file made for you to edit: %s" % layout)
    # (Dec 20 2026) his bar tracks (450 x 53): once, a layout.json without the fill keys gets them (his example's
    # 420 x 17 fill, 15 in and 18 down) right after popup-bar-h, and popup-bar-h 30 (the old bars) becomes 35.33 so
    # the tracks are drawn at their own size. Nothing else in it changes; the file before is kept as
    # layout-before-bar-tracks.json
    if os.path.isfile(layout):
        try:
            with open(layout, encoding="utf-8") as f:
                have_layout = json.load(f)
        except Exception as e:
            have_layout = None
            print("Your layout.json could not be read (%s): the bar track keys were not added" % e)
        if isinstance(have_layout, dict) and "popup-fill-x" not in have_layout:
            shutil.copy2(layout, os.path.join(os.path.dirname(layout), "layout-before-bar-tracks.json"))
            fill = [("popup-fill-x", 10), ("popup-fill-y", 12), ("popup-fill-w", 280), ("popup-fill-h", 11.33)]
            out = {}
            for k, v in have_layout.items():
                out[k] = 35.33 if k == "popup-bar-h" and v == 30 else v
                if k == "popup-bar-h":
                    out.update(fill)
            for k, v in fill:
                out.setdefault(k, v)
            with open(layout, "w", encoding="utf-8") as f:
                json.dump(out, f, indent=2)
                f.write("\n")
            print("Your layout.json: popup-bar-h %s, popup-fill-x / -y / -w / -h added for the bar tracks (the file before: "
                  "layout-before-bar-tracks.json)" % out.get("popup-bar-h"))
    # (Dec 20 2026) his Outfits mockups and new panel.png (601 x 772): once (a layout.json without "outfit-list-y"),
    # the keys still at the old build's values take the new ones (a value you changed stays yours); the new Outfits keys
    # are added after the old ones. The file before is kept as layout-before-outfits.json
    OUTFITS_UPDATE = [("panel-x", 850.67, 849.33), ("panel-y", 88, 124), ("panel-w", 398, 400.67), ("panel-h", 512.67, 514.67),
                      ("text-colors", "CURRENT", "COLORS")]
    OUTFITS_NEW = [("outfit-list-y", 221.87), ("outfit-row-h", 45.6), ("outfit-rows", 8), ("outfit-dot-x", 188.67),
                   ("outfit-dot-step", 21.43), ("outfit-dot-y", 21.07), ("outfit-dot-r", 12.67), ("worn-row-x", 834.67),
                   ("worn-row-y", -6.53), ("options-x", 854), ("options-y", -19.2), ("option-x", 20.67), ("option-y", 74.67),
                   ("option-w", 77.33), ("option-h", 32), ("option-step", 89.56), ("unsaved-right", 1144.67),
                   ("unsaved-y", 119.33), ("unsaved-size", 13.5), ("unsaved-line", 11.33)]
    if os.path.isfile(layout):
        try:
            with open(layout, encoding="utf-8") as f:
                have_layout = json.load(f)
        except Exception:
            have_layout = None
        if isinstance(have_layout, dict) and "outfit-list-y" not in have_layout:
            shutil.copy2(layout, os.path.join(os.path.dirname(layout), "layout-before-outfits.json"))
            changed = []
            for k, old, new in OUTFITS_UPDATE:
                if k in have_layout and have_layout[k] == old:
                    have_layout[k] = new
                    changed.append(k)
            out = {}
            for k, v in have_layout.items():
                out[k] = v
                if k == "outfit-chip-inset":
                    out.update(OUTFITS_NEW)
            for k, v in OUTFITS_NEW:
                out.setdefault(k, v)
            with open(layout, "w", encoding="utf-8") as f:
                json.dump(out, f, indent=2)
                f.write("\n")
            print("Your layout.json: the Outfits keys added%s (the file before: layout-before-outfits.json)"
                  % ((", and " + ", ".join(changed) + " updated") if changed else ""))
    # (Dec 21 2026) his exit popup and bigger stick.png (Links_Look_UI_EXIT.png): once (a layout.json without
    # "hint-r-text-x"), the R stick's, the Colors list's and Save / Reset's places still at an old build's values take the new ones, the exit popup's keys are added after
    # option-step, and the old exit question's words (no longer read) come out. The file before is kept as
    # layout-before-exit.json
    EXIT_UPDATE = [("hint-r-x", (1048.33, 1051.33), 1052.67), ("hint-r-y", (662.33, 665), 666.33), ("hint-r-text-y", (21.87, 12.8), 11.47),
                   ("list-y", (195.24,), 219.9), ("list-fade", (68,), 34), ("list-fade-top", (34,), 18),
                   ("button-x", (1163.33,), 1153.33), ("button2-x", (1164.67,), 1153.33), ("button-y", (140,), 150.67), ("button2-y", (104,), 110.67)]
    EXIT_NEW = [("exit-x", 854), ("exit-y", 84), ("exit-text-x", 23.33), ("exit-text-y", 32.2), ("exit-text-size", 21),
                ("exit-button-x", 22.67), ("exit-button-y", 73.33), ("exit-button-w", 162.67), ("exit-button-h", 38.67),
                ("exit-button-step", 178.67), ("exit-button-text-size", 16), ("exit-button-text-x", -1.33),
                ("exit-button-text-y", 10.75), ("exit-cursor", 0), ("text-unsaved-ask", "You have unsaved changes!"),
                ("text-save-and-exit", "Save & Exit"), ("text-stay", "Stay"), ("text-back", "Back"), ("hint-r-text-x", -1.67)]
    EXIT_OLD = ("text-exit-ask", "text-exit-save", "text-exit-no-save", "text-exit-stay")
    if os.path.isfile(layout):
        try:
            with open(layout, encoding="utf-8") as f:
                have_layout = json.load(f)
        except Exception:
            have_layout = None
        if isinstance(have_layout, dict) and "hint-r-text-x" not in have_layout:
            shutil.copy2(layout, os.path.join(os.path.dirname(layout), "layout-before-exit.json"))
            changed = []
            for k, old, new in EXIT_UPDATE:
                if k in have_layout and have_layout[k] in old:
                    have_layout[k] = new
                    changed.append(k)
            out = {}
            for k, v in have_layout.items():
                if k in EXIT_OLD:
                    continue
                out[k] = v
                if k == "option-step":
                    out.update((n, x) for n, x in EXIT_NEW if n not in have_layout)
            for k, v in EXIT_NEW:
                out.setdefault(k, v)
            with open(layout, "w", encoding="utf-8") as f:
                json.dump(out, f, indent=2)
                f.write("\n")
            print("Your layout.json: the exit popup's keys added%s (the file before: layout-before-exit.json)"
                  % ((", and " + ", ".join(changed) + " updated") if changed else ""))
    for name in ("exit-plate.png", "exit-plate-on.png", "options-panel.png"):
        if not os.path.isfile(os.path.join(g.EDIT, "assets", "ui", name)):
            print("\nWARNING: %s is not in %s: the exit popup is drawn without it" % (name, os.path.join(g.EDIT, "assets", "ui")))
    # (Dec 20 2026) the overhaul's colours set in your colors.json (only the keys the new mockup sets; the rest of
    # yours stay), once: the file before is kept as colors-before-overhaul.json
    colors = os.path.join(g.EDIT, "assets", "ui", "colors.json")
    try:
        with open(colors, encoding="utf-8") as f:
            have = json.load(f)
    except FileNotFoundError:
        have = None
    except Exception as e:
        have = None
        print("Your colors.json can't be read (%s): the overhaul's colours were not added to it" % e)
    if have is not None and str(have.get("colors-version", "")) < str(COLORS_VERSION):
        old = os.path.join(os.path.dirname(colors), "colors-before-overhaul.json")
        shutil.copy2(colors, old)
        have.update(OVERHAUL_COLORS)
        have["colors-version"] = str(COLORS_VERSION)
        with open(colors, "w", encoding="utf-8") as f:
            json.dump(have, f, indent=2)
            f.write("\n")
        print("The menu overhaul's colours set in %s (%d keys; the file before: %s)" % (colors, len(OVERHAUL_COLORS), old))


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
    return updates


def run(cmd, what):
    print("\n> " + " ".join('"%s"' % c if " " in c else c for c in cmd), flush=True)
    p = subprocess.Popen(cmd, cwd=g.ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                         encoding="utf-8", errors="replace")
    # (Dec 8 2026) the game build's compile steps ("[n/total]" lines from ninja) as one progress bar with the time left;
    # every line still goes to the log file whole, and anything else prints as before
    # (Dec 8 2026) each run of "[n/total]" lines is its own bar: the time left counts from its own first line (the
    # shader scans' "[MiB/MiB]" lines and ninja's steps no longer share one clock)
    started, shown, series = time.time(), False, None
    for line in p.stdout:
        m = re.match(r"\[(\d+)/(\d+)\]", line)
        if m and isinstance(sys.stdout, Tee):
            n, total = int(m.group(1)), max(1, int(m.group(2)))
            sys.stdout.f.write(line)
            if series is None or series[0] != total or n < series[1]:
                started = time.time() - 0.001
                if shown:
                    sys.stdout.out.write("\n")
                rest = line[m.end():].strip()
                label = "compiling" if rest.startswith(("Building", "Linking")) or not rest else rest.split(":")[0]
                sys.stdout.out.write("  %s\n" % label)
                series = [total, n, n]
            series[1] = n
            spent = time.time() - started
            n_since = max(0, n - series[2])
            left = spent / n_since * (total - n) if n_since else 0
            bar = "#" * int(30 * n / total)
            when = "about %d min %02d s left" % (int(left) // 60, int(left) % 60) if n_since else "working out the time left"
            sys.stdout.out.write("\r  [%-30s] %3d%%  %d of %d  %s   " % (bar, 100 * n // total, n, total, when))
            sys.stdout.out.flush()
            shown = True
            continue
        if shown:
            sys.stdout.out.write("\n")
            shown = False
        sys.stdout.write(line)
    if shown:
        sys.stdout.out.write("\n")
    if p.wait() != 0:
        g.fail("%s failed (exit code %d). Send me %s" % (what, p.returncode, sys.stdout.f.name))


def save_card_saves(wwhd):
    """(Dec 21 2026) the Quest Logs on the card copied to backups\\<date>\\card-save before a new game goes on it"""
    src = os.path.join(wwhd, "save")
    if not os.path.isdir(src):
        print("No save folder on the card yet, so there is nothing to back up.")
        return
    dst = os.path.join(g.ROOT, "backups", STAMP, "card-save")
    shutil.copytree(src, dst)
    print("Your saves backed up: %s" % dst)
    # (Dec 21 2026) your outfits, and each save file's colors on a custom Link model
    mine = os.path.join(wwhd, "mods", "link-appearance")
    dst = os.path.join(g.ROOT, "backups", STAMP, "card-link-looks")
    outfits, looks = os.path.join(mine, "my-outfits.json"), os.path.join(mine, "looks")
    if os.path.isfile(outfits):
        os.makedirs(dst, exist_ok=True)
        shutil.copy2(outfits, dst)
    if os.path.isdir(looks):
        shutil.copytree(looks, os.path.join(dst, "looks"))
    if os.path.isdir(dst):
        print("Your outfits and Link model colors backed up: %s" % dst)


def mod_list():
    with open(MOD_LIST, encoding="utf-8") as f:
        return json.load(f)["mods"]


def gamecube_game():
    """your GameCube Wind Waker in rom\\ (.iso, .gcm or .rvz), or None"""
    for ext in ("iso", "gcm", "rvz"):
        found = sorted(glob.glob(os.path.join(g.ROOT, "rom", "*." + ext)))
        if found:
            return found[0]
    return None


def download_mod(mod):
    """the mod's .zip in build\\mod-downloads, downloaded once and checked"""
    path = os.path.join(MOD_ZIPS, "%s-%s.zip" % (mod["id"], mod["version"]))
    if os.path.isfile(path) and hashlib.sha256(g.read(path)).hexdigest() == mod["sha256"]:
        return path
    print("  downloading %s %s" % (mod["name"], mod["version"]))
    try:
        req = urllib.request.Request(mod["url"], headers={"User-Agent": "SwitchWakerHD-pc-tools"})
        with urllib.request.urlopen(req, timeout=180) as r:
            data = r.read()
    except OSError as e:
        g.fail("%s could not be downloaded (%s). Check the internet connection and run this again" % (mod["name"], e))
    if hashlib.sha256(data).hexdigest() != mod["sha256"]:
        g.fail("the download of %s is not the file expected (%s)" % (mod["name"], mod["url"]))
    os.makedirs(MOD_ZIPS, exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)
    return path


def text_file(mod):
    """(Dec 21 2026) the file with this fork's text for the mod, or None"""
    return os.path.join(g.ROOT, *mod["text"].split("/")) if mod.get("text") else None


def with_text(mod, path):
    """the mod's package with this fork's text (mod_text.py), or the package itself. A mod of the PC's own (Link's look)
    may have other text by now: only what is still the old text changes there"""
    if not text_file(mod):
        return path
    try:
        return mod_text.package(path, text_file(mod), os.path.join(MOD_TEXT, "%s.zip" % mod["id"]), not mod.get("local"))
    except (mod_text.TextError, OSError, ValueError, KeyError) as e:
        g.fail("the text of %s could not be changed: %s" % (mod["name"], e))


def look_manifest():
    """Link's look's manifest.json for the card: the PC's own, with this fork's text"""
    path = os.path.join(g.EDIT, "manifest.json")
    mod = next((m for m in mod_list() if m["id"] == g.MOD_ID), {})
    if not text_file(mod):
        return path
    try:
        data = mod_text.change_manifest(g.read(path), mod_text.load(text_file(mod)).get("manifest", []), False)
    except (mod_text.TextError, OSError, ValueError, KeyError) as e:
        g.fail("the text of %s could not be changed: %s" % (mod["name"], e))
    out = os.path.join(MOD_TEXT, g.MOD_ID + "-manifest.json")
    os.makedirs(MOD_TEXT, exist_ok=True)
    with open(out, "wb") as f:
        f.write(data)
    return out


def mods_to_build():
    """(the packages in load order, make_sd.py's arguments for them)"""
    print("\n=== Mods ===")
    gamecube = gamecube_game()
    packages, args = [], []
    for mod in mod_list():
        if mod.get("gamecube") and not gamecube:
            print("  %s left out: it needs your GameCube Wind Waker (.iso, .gcm or .rvz) in %s"
                  % (mod["name"], os.path.join(g.ROOT, "rom")))
            continue
        # "repo": a package kept in the repository (a mod changed for this fork); "local": in the PC's WWHD-mods folder
        if mod.get("repo"):
            path = os.path.join(g.ROOT, *mod["repo"].split("/"))
        elif mod.get("local"):
            path = os.path.join(g.MODS, mod["local"])
        else:
            path = download_mod(mod)
        if not os.path.isfile(path):
            g.fail("the mod package %s is missing" % path)
        path = with_text(mod, path)
        packages.append(path)
        args += ["--guest-mod", path]
        if not mod["on"]:
            args += ["--guest-mod-off", mod["id"]]
        if mod.get("gamecube"):
            args += ["--gc-game", gamecube]
        print("  %s: starts %s" % (mod["name"], "on" if mod["on"] else "off"))
    return packages, args


def mods_off(wwhd):
    """--mods-off: every mod but ALWAYS_ON switched off on the card (mods\\<id>-options.json); its options stay"""
    for mod in mod_list():
        if mod["id"] in ALWAYS_ON:
            continue
        path = os.path.join(wwhd, "mods", mod["id"] + "-options.json")
        settings = {}
        if os.path.isfile(path):
            try:
                with open(path, encoding="utf-8") as f:
                    settings = json.load(f)
            except ValueError:
                print("  %s can't be read: written new" % path)
        if not isinstance(settings, dict):
            settings = {}
        settings["enabled"] = False
        settings.setdefault("build_enabled", mod["on"])  # as the build has it, or the game takes the build's switch
        settings.setdefault("options", {})
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", encoding="utf-8") as f:
            json.dump(settings, f, indent=1)
            f.write("\n")
        print("  %s: off" % mod["name"])


def mod_files():
    """[(path under switch\\wwhd, file)]: what make_sd.py prepared for the mods besides wwhd.nro (the GameCube Minimap's
    maps; Sky Island's levels, models and package files)"""
    found = []
    for mod in mod_list():
        for part in ("data", ".mod-stages", "package"):
            for root, dirs, names in os.walk(os.path.join(SD_OUT, "mods", mod["id"], part)):
                dirs.sort()
                for name in sorted(names):
                    full = os.path.join(root, name)
                    found.append((os.path.relpath(full, SD_OUT), full))
    return found


def copy_mod_files(wwhd):
    """mod_files() onto the card: only the new and changed ones, nothing on the card is removed"""
    files = mod_files()
    copied = 0
    for rel, src in files:
        dst = os.path.join(wwhd, rel)
        if os.path.isfile(dst) and os.path.getsize(dst) == os.path.getsize(src) and \
                abs(os.path.getmtime(dst) - os.path.getmtime(src)) <= 3:
            continue
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copy2(src, dst)
        copied += 1
    if files:
        print("  the mods' levels, models and files: %d (%d new or changed)" % (len(files), copied))


def graphics_file():
    """the graphics make_sd.py prepared (shadercache_dksh.bin), or None when that step did not finish"""
    path = os.path.join(SD_OUT, "shadercache_dksh.bin")
    done = os.path.join(g.ROOT, "build", "shader-cache", "stamp.txt")  # written when the step finishes, removed when it starts
    return path if os.path.isfile(path) and os.path.isfile(done) else None


def build(rebuild):
    wua = sorted(glob.glob(os.path.join(g.ROOT, "rom", "*.wua")))
    if not wua:
        g.fail("no .wua game file in %s" % os.path.join(g.ROOT, "rom"))
    packages, mod_args = mods_to_build()
    fingerprint = g.code_hash([MOD_LIST] + packages)
    last = {}
    if os.path.isfile(LAST):
        with open(LAST) as f:
            last = json.load(f)
    nro = os.path.join(SD_OUT, "wwhd.nro")
    game_built = False
    changed = rebuild or last.get("code") != fingerprint or not os.path.isfile(nro)
    if changed or not graphics_file():
        print("\n=== Game build (10 to 15 minutes) ===" if changed else
              "\n=== The graphics are not prepared yet: that step runs again (the game itself is already built) ===")
        run([sys.executable, os.path.join("tools", "switch", "make_sd.py"), "--wua", wua[0]] + mod_args, "The game build")
        with open(LAST, "w") as f:
            json.dump({"code": fingerprint, "when": STAMP}, f)
        game_built = True
        if not graphics_file():
            print("\nWARNING: the graphics were NOT prepared (the messages above say why). The game works without them, but it "
                  "stutters when something is drawn for the first time. Send me %s" % sys.stdout.f.name)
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


def check_export():
    """(Dec 6 2026) stops when the Blender export report was written by an older export script than the PC now has
    (a new script came from GitHub after the last Blender run), so a build never packs props from the old script"""
    script = os.path.join(g.MODS, "export_dyer_props.py")
    report = os.path.join(g.MODS, "dyer-props-report.txt")
    if not (os.path.isfile(script) and os.path.isfile(report)):
        return
    with open(script, encoding="utf-8", errors="replace") as f:
        have = re.search(r'^VERSION = "v(\d+)"', f.read(), re.M)
    with open(report, encoding="utf-8", errors="replace") as f:
        ran = re.match(r"Export script v(\d+)", f.readline())
    if have and ran and int(ran.group(1)) < int(have.group(1)):
        g.fail("Blender last ran export script v%s, but the PC now has v%s. In Blender: Text > Reload (Alt+R), then Run Script; "
               "then run build.py again" % (ran.group(1), have.group(1)))
    if have and ran:
        print("Blender export: v%s, the PC's script" % ran.group(1))


# (Dec 6 2026) the Story Notebook's own pictures on the PC (wwhd-mods\\story-notebook-edit\\assets)
NOTEBOOK_EDIT = os.path.join(os.path.dirname(g.EDIT), "story-notebook-edit")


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
    copy_mod_files(wwhd)  # (Dec 21 2026)
    # (Dec 21 2026) the graphics prepared on the PC. What the Switch compiled itself is in shadercache_dksh_local.bin, which
    # is never touched
    graphics = graphics_file()
    if graphics:
        dst = os.path.join(wwhd, "shadercache_dksh.bin")
        if os.path.isfile(dst) and os.path.getsize(dst) == os.path.getsize(graphics) and g.read(dst) == g.read(graphics):
            print("  shadercache_dksh.bin: already on the card")
        else:
            shutil.copyfile(graphics, dst)
            print("  shadercache_dksh.bin (the prepared graphics, %.1f MB)" % (os.path.getsize(graphics) / 1e6))
    edit = os.path.join(wwhd, "mods", g.MOD_ID, "edit")
    os.makedirs(edit, exist_ok=True)
    shutil.copyfile(look_manifest(), os.path.join(edit, "manifest.json"))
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
    # (Dec 6 2026) your own pictures for the Story Notebook (wwhd-mods\\story-notebook-edit\\assets, e.g.
    # notebook_icon.png and notebook_icon_open.png): on the card in its own edit folder, used instead of the NRO's
    # copies (guest_builtin.cpp). Kept apart from the colour page's pictures. None on the PC: none on the card
    nb_src = os.path.join(NOTEBOOK_EDIT, "assets")
    nb_dst = os.path.join(wwhd, "mods", "story-notebook", "edit", "assets")
    if os.path.isdir(nb_src) and os.listdir(nb_src):
        replace_folder(nb_src, nb_dst, "mods\\story-notebook\\edit\\assets")
    elif os.path.isdir(nb_dst):
        shutil.rmtree(nb_dst)
        print("  mods\\story-notebook\\edit\\assets: removed (no notebook pictures of yours on the PC)")
    # (Dec 6 2026) the Story Notebook's model and the townspeople's names, which the Switch can't build itself
    # (story_cache.py: built here from your game files, kept in build\\story-cache, copied when new)
    print("\n=== The Story Notebook's files ===")
    run([sys.executable, os.path.join("tools", "switch", "story_cache.py"), "--card", wwhd, "--game",
         os.path.join("build", "sd-game")], "story_cache.py")


def zip_name():
    """the next free SwitchWakerHD_<mon><day>_<nnn>.zip in the Downloads folder (dec5_001, dec5_002 ...)"""
    downloads = os.path.join(os.path.expanduser("~"), "Downloads")
    os.makedirs(downloads, exist_ok=True)
    now = datetime.datetime.now()
    day = "%s%d" % (now.strftime("%b").lower(), now.day)
    n = 1
    while True:
        path = os.path.join(downloads, "SwitchWakerHD_%s_%03d.zip" % (day, n))
        if not os.path.exists(path):
            return path
        n += 1


def make_zip():
    """(Dec 5 2026) everything copy_to_card puts on the card, packed as switch/wwhd/... into a zip in Downloads"""
    print("\n=== Packing for the card ===")
    nro = os.path.join(SD_OUT, "wwhd.nro")
    if not os.path.isfile(nro):
        g.fail("there is no built wwhd.nro yet (%s)" % nro)
    if not os.path.isdir(os.path.join(g.EDIT, "assets", "props")):
        g.fail("%s is missing" % os.path.join(g.EDIT, "assets", "props"))
    mod = "switch/wwhd/mods/%s" % g.MOD_ID
    entries = [(nro, "switch/wwhd/wwhd.nro")]
    look = os.path.join(SD_OUT, "dyer_look.bin")
    if os.path.isdir(PAINT) and os.path.isfile(look):
        entries.append((look, "switch/wwhd/dyer_look.bin"))
    entries.append((look_manifest(), mod + "/edit/manifest.json"))

    def folder(src, arc):
        if not os.path.isdir(src):
            return 0
        n = 0
        for root, _, files in os.walk(src):
            for f in sorted(files):
                full = os.path.join(root, f)
                rel = os.path.relpath(full, src).replace(os.sep, "/")
                entries.append((full, arc + "/" + rel))
                n += 1
        return n
    props = folder(os.path.join(g.EDIT, "assets", "props"), mod + "/edit/assets/props")
    ui = folder(os.path.join(g.EDIT, "assets", "ui"), mod + "/edit/assets/ui")
    ui += folder(os.path.join(NOTEBOOK_EDIT, "assets"), "switch/wwhd/mods/story-notebook/edit/assets")
    kit = folder(KIT_OUT, mod + "/.kit-models")
    if graphics_file():
        entries.append((graphics_file(), "switch/wwhd/shadercache_dksh.bin"))
    for rel, src in mod_files():
        entries.append((src, "switch/wwhd/" + rel.replace(os.sep, "/")))
    path = zip_name()
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        for full, arc in entries:
            z.write(full, arc)
    print("  wwhd.nro, %smanifest.json, %d props file(s), %d picture(s) of yours, %d .kit-models file(s)" % (
        "dyer_look.bin, " if any(a.endswith("dyer_look.bin") for _, a in entries) else "", props, ui, kit))
    print("  -> %s (%.1f MB)" % (path, os.path.getsize(path) / 1e6))
    print("  Copy its switch folder onto the SD card's root and let it replace the files.")
    if not ui:
        print("  (No pictures of yours: if the card still has mods\\%s\\edit\\assets\\ui from before, delete that folder"
              " to see the game's pieces again)" % g.MOD_ID)
    return path


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--card")
    ap.add_argument("--rebuild", action="store_true")
    ap.add_argument("--card-only", action="store_true")
    ap.add_argument("--zip-only", action="store_true")
    ap.add_argument("--mods-off", action="store_true")
    ap.add_argument("--no-wait", action="store_true")
    ap.add_argument("--force", action="store_true")
    a = ap.parse_args()
    sys.stdout = Tee(os.path.join(LOGS, "build-%s.txt" % STAMP))
    if not os.path.isfile(os.path.join(g.ROOT, "tools", "switch", "make_sd.py")):
        g.fail("this script must stay in SwitchWakerHD\\tools\\pc")
    # (Dec 5 2026, later) back to copying straight onto the card: --card is needed again (only --zip-only runs
    # without it, packing what is already built into a zip in Downloads)
    if a.zip_only:
        make_zip()
        print("\nDone. Packed what was already built.")
        return
    if not a.card:
        g.fail("say where the SD card is: build.py --card E:")
    wwhd = card_root(a.card)
    if a.mods_off:
        print("Switching the mods off on the card:")
        mods_off(wwhd)
        print("\nDone. The Story Notebook and Link's look stay as they were.")
        return
    if a.card_only:
        copy_to_card(wwhd)
        print("\nDone. Copied what was already built to the card.")
        return
    save_card_log(wwhd)
    save_card_saves(wwhd)
    save_ui_export(wwhd)

    sha, msg, when = g.latest_commit()
    print("GitHub's latest commit: %s \"%s\"" % (sha[:7], msg))
    wait_for_check(sha, a.no_wait)
    updates = bring_from_github(sha, when, a.force)
    if any(u in ("tools/pc/build.py", "tools/pc/github_copy.py") for u in updates):
        # (Dec 21 2026) this script itself is new: the new one takes over, so one command is always enough
        print("\nbuild.py itself was updated: carrying on with the new one.\n", flush=True)
        sys.exit(subprocess.call([sys.executable, os.path.abspath(__file__)] + sys.argv[1:]))
    check_export()
    game_built = build(a.rebuild)
    copy_to_card(wwhd)
    print("\nDone: commit %s, game build %s, copied to the card. This run's log: %s" %
          (sha[:7], "made" if game_built else "skipped (no code changes)", sys.stdout.f.name))

if __name__ == "__main__":
    main()
