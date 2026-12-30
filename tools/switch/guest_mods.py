#!/usr/bin/env python3
"""SwitchWakerHD: guest mods (Mod SDK v2, docs/mod-sdk-v2.md) built into the Switch NRO.

The console cannot compile or load a mod's module, so the mods are chosen when the NRO is built: this script
runs each mod's setup on this computer, translates its PowerPC code to C (tools/guestmod/guestmod.py) and writes
what the build and the SD card need (docs/guest-mods-switch-plan.md):

  OUT/hooks.txt                 the game functions the mods hook (canonical addresses): the recompile's
                                WWHD_RECOMP_MOD_HOOKS_ONLY, so only those get the mods' check
  OUT/registry.c, OUT/mod_*.c   compiled into the NRO when OUT is build/guest-mods (cmake/SwitchPort.cmake): each
                                mod's code, its package files (manifest, images, notices) and its default settings
  DATA/<id>/                    the mod's setup output (sdmc:/switch/wwhd/mods/<id>/data/): outside the checkout, since a
                                mod's files derived from your games must not land in a Git repository; DATA is
                                --data, by default a per-user folder (user_data_root)
  OUT/guest-mods.json           what was built (each mod's data folder too)
  DATA/.kit-models/<id>/        (this fork, with --game) a mod's kit models, built from your game files
                                (kit_models.py): sdmc:/switch/wwhd/mods/<id>/.kit-models, where the console finds them
                                (story_kit_models::cache_directory: next to the mod's data folder)

usage: guest_mods.py PACKAGE [PACKAGE ...] [--out build/guest-mods] [--data DIR] [--build USA|EU]
                     [--gc-game PATH] [--game GAME_DIR] [--option ID.KEY=VALUE ...] [--off ID ...]
       guest_mods.py --clear [--out build/guest-mods]          (no mods: the NRO as without this script)
       guest_mods.py --check PACKAGE [...] [--gc-game PATH]    only what would stop the build (make_sd.py runs it
                                                               first): the packages, the GameCube disc, its Python

PACKAGE is a mod's .zip from the catalogue or its folder (manifest.json with kind "guest" and its mod.elf), or a
catalogue id (e.g. gc-minimap): its .zip is downloaded from the mod catalogue (CATALOGUE) and its SHA-256 checked.
--gc-game is your GameCube Wind Waker (.iso, .gcm, .rvz or an extracted folder) for mods whose setup reads it.
A Zstandard .rvz (Dolphin's default) needs Python 3.14 or newer for the mods' readers (standard-library
compression.zstd): an older Python here looks for one (setup_python).
After this, the game code must be translated again with the hook list (make_sd.py --guest-mod does both):
  WWHD_RECOMP_MOD_HOOKS_ONLY=build/guest-mods/hooks.txt python3 tools/recomp/recomp.py cking.rpx build/gen
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import urllib.request
import zipfile

sys.dont_write_bytecode = True
ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "guestmod"))
import build_guest_mod  # noqa: E402
import guestmod  # noqa: E402
from builds import by_name, canonical_build  # noqa: E402

DEFAULT_HEAP = 256 * 1024  # packages.cpp: guest.heap_size when the manifest gives none
# what the console's copy of a package keeps: the HUD loads package images only from these folders
# (guest_mods.cpp svc_hud_texture); the code is in the NRO
PACKAGE_DIRS = ("assets", "textures")
# the module's runtime entry points (guestmod.py's prelude): defined once per module, so renamed per mod
MODULE_SYMBOLS = ("ppc_dispatch", "ppc_unimplemented", "ppc_trap", "ppc_timebase", "ppc_fres", "ppc_frsqrte")
# a write of a paired-single quantization register: the game code assumes the GQRs it never writes keep their
# values (fork_passes.py, static GQRs), so a mod must not write any
GQR_WRITE = re.compile(r"c->gqr\[\d\]\s*=(?!=)")


# the mod catalogue (upstream's, as the Mods tab's mods_tab.h kDefaultCatalogue)
CATALOGUE = "https://raw.githubusercontent.com/ZeldaWWHDRecomp/ZeldaWWHDMods/main/index.json"
CATALOGUE_ID = re.compile(r"[a-z0-9][a-z0-9_.-]*")


class Fail(Exception):
    pass


def user_data_root():
    """The per-user folder for the mods' setup output (macOS Application Support, Windows LOCALAPPDATA, XDG)."""
    home = os.path.expanduser("~")
    if sys.platform == "darwin":
        base = os.path.join(home, "Library", "Application Support")
    elif os.name == "nt":
        base = os.environ.get("LOCALAPPDATA") or os.path.join(home, "AppData", "Local")
    else:
        base = os.environ.get("XDG_DATA_HOME") or os.path.join(home, ".local", "share")
    return os.path.join(base, "SwitchWakerHD", "guest-mods")


def fetch(url, limit):
    """url's bytes (at most limit): urllib, or curl when this Python has no certificates (python.org's macOS Python
    before its Install Certificates step); what is fetched is checked by its caller."""
    try:
        with urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "wwhd-guest-mods"}),
                                    timeout=60) as r:
            data = r.read(limit + 1)
    except OSError as e:
        curl = shutil.which("curl")
        if "CERTIFICATE_VERIFY_FAILED" not in str(e) or not curl:
            raise Fail("cannot download %s: %s" % (url, e))
        try:
            data = subprocess.run([curl, "-fsSL", "--max-time", "120", url], stdout=subprocess.PIPE,
                                  stderr=subprocess.PIPE, check=True).stdout
        except (OSError, subprocess.CalledProcessError) as e2:
            raise Fail("cannot download %s: %s" % (url, getattr(e2, "stderr", b"").decode(errors="replace").strip() or e2))
    if len(data) > limit:
        raise Fail("%s is larger than expected" % url)
    return data


def from_catalogue(mod_id, cache):
    """A catalogue id: the mod's .zip, downloaded into cache (kept while its SHA-256 matches the catalogue's)."""
    try:
        index = json.loads(fetch(CATALOGUE, 16 << 20))
    except ValueError as e:
        raise Fail("the mod catalogue is not readable: %s" % e)
    entry = next((m for m in index.get("mods", []) if isinstance(m, dict) and m.get("id") == mod_id), None)
    if entry is None:
        raise Fail("%s: not a file or folder, and the mod catalogue has no mod with that id" % mod_id)
    if entry.get("kind") != "guest":
        raise Fail("%s is not a code mod (kind %r); only code mods go into the NRO" % (mod_id, entry.get("kind")))
    dl = entry.get("downloads", {}).get("all")
    if not isinstance(dl, dict) or not dl.get("url") or not re.fullmatch(r"[0-9a-f]{64}", str(dl.get("sha256", ""))):
        raise Fail("%s: the catalogue gives no single download for it" % mod_id)
    os.makedirs(cache, exist_ok=True)
    path = os.path.join(cache, "%s-%s.zip" % (mod_id, re.sub(r"[^0-9A-Za-z_.-]", "_", str(entry.get("version", "")))))
    if os.path.isfile(path):
        with open(path, "rb") as f:
            if hashlib.sha256(f.read()).hexdigest() == dl["sha256"]:
                print("  %s %s: %s" % (mod_id, entry.get("version", ""), path), flush=True)
                return path
    print("  %s %s: downloading %s" % (mod_id, entry.get("version", ""), dl["url"]), flush=True)
    data = fetch(dl["url"], int(dl.get("size") or 0) or (64 << 20))
    if hashlib.sha256(data).hexdigest() != dl["sha256"]:
        raise Fail("%s: the download does not match the catalogue's SHA-256" % mod_id)
    with open(path + ".part", "wb") as f:
        f.write(data)
    os.replace(path + ".part", path)
    return path


def resolve(packages, data):
    """The packages as paths: a catalogue id (no such file or folder) becomes its downloaded .zip."""
    cache = os.path.join(os.path.abspath(data), "downloads")
    out = []
    for p in packages:
        if not os.path.exists(p) and CATALOGUE_ID.fullmatch(p):
            p = from_catalogue(p, cache)
        out.append(p)
    return out


def c_name(mod_id):
    return re.sub(r"[^a-z0-9_]", "_", mod_id)


def unpack(src, work):
    """A package folder: as it is; a .zip: extracted into work/<name> (paths inside it only, no links)."""
    if os.path.isdir(src):
        return os.path.abspath(src)
    if not zipfile.is_zipfile(src):
        raise Fail("%s: not a mod folder or .zip" % src)
    dst = os.path.join(work, os.path.splitext(os.path.basename(src))[0])
    shutil.rmtree(dst, ignore_errors=True)
    os.makedirs(dst)
    with zipfile.ZipFile(src) as z:
        for info in z.infolist():
            name = info.filename
            parts = name.replace("\\", "/").split("/")
            if name.startswith("/") or ":" in name or ".." in parts or (info.external_attr >> 28) == 0xA:
                raise Fail("%s: unsafe path in the archive: %s" % (src, name))
            if info.is_dir():
                continue
            out = os.path.join(dst, *parts)
            os.makedirs(os.path.dirname(out), exist_ok=True)
            with z.open(info) as i, open(out, "wb") as o:
                shutil.copyfileobj(i, o)
    return dst


# the Switch's own defaults for some mods' options, over their manifests' (an option the manifest no longer declares,
# or a value of another type or outside its range, is left to the manifest). hd-minimap (#121): "Smooth island maps"
# off. The island maps are the game's 100 x 100 GamePad art; smoothed (enlarged 3x with sharpening and a hardened
# outline) their edges came out stair-stepped on the console's 720p screen, while the art itself drawn with the
# overlay's linear filtering keeps the soft outline the game gives it (compared on the console, 2026-11-08).
SWITCH_DEFAULTS = {"hd-minimap": {"smooth": False}}


def option_values(man, given):
    """The manifest's option defaults (SWITCH_DEFAULTS over them), with --option values checked against their
    declarations."""
    decl = {o["id"]: o for o in man.get("options", []) if isinstance(o, dict) and isinstance(o.get("id"), str)}
    values = {k: o["default"] for k, o in decl.items() if "default" in o}
    for key, v in SWITCH_DEFAULTS.get(man.get("id"), {}).items():
        o = decl.get(key)
        if not o:
            continue
        if o.get("type") in ("bool", "boolean") and isinstance(v, bool):
            values[key] = v
        elif o.get("type") == "number" and not isinstance(v, bool) and o.get("min", v) <= v <= o.get("max", v):
            values[key] = v
    for key, text in given.items():
        o = decl.get(key)
        if o is None:
            raise Fail("%s: no option %r (it has: %s)" % (man["id"], key, ", ".join(sorted(decl)) or "none"))
        kind = o.get("type")
        if kind == "number":
            try:
                v = float(text)
            except ValueError:
                raise Fail("%s.%s: not a number: %s" % (man["id"], key, text))
            if ("min" in o and v < o["min"]) or ("max" in o and v > o["max"]):
                raise Fail("%s.%s: %s is outside %s-%s" % (man["id"], key, text, o.get("min"), o.get("max")))
            values[key] = int(v) if v == int(v) else v
        elif kind == "enum":
            if text not in o.get("choices", []):
                raise Fail("%s.%s: %s is not one of %s" % (man["id"], key, text, ", ".join(o.get("choices", []))))
            values[key] = text
        elif kind in ("bool", "boolean"):
            if text not in ("0", "1", "true", "false"):
                raise Fail("%s.%s: 0/1 or true/false" % (man["id"], key))
            values[key] = text in ("1", "true")
        else:
            values[key] = text
    return values


# (#121) what of a package goes into the NRO: its manifest, the image folders the HUD reads (PACKAGE_DIRS) and the
# package's licence and notice files (the images' licences ask for their notice to travel with them)
NOTICE_FILES = re.compile(r"(LICEN[CS]E|NOTICE|COPYING)(\.[A-Za-z]+)?", re.I)
MAX_PACKAGE_BYTES = 16 << 20  # (Story Notebook 0.6.2 is about 5.6 MiB with its notebook art)


# (this fork) manifest fields that make a package use the port's story system (letters, quests, charts, items, the
# notebook, placed actors, scenes, its own stages); the Story Notebook package is the system itself
STORY_FIELDS = ("actors", "letters", "quests", "charts", "items", "notebook", "scenes", "stages", "story")


def uses_story(man):
    """whether a package's manifest uses the port's story system (port_hooks.py)"""
    return man.get("id") == "story-notebook" or any(man.get(k) for k in STORY_FIELDS) or any(
        d.get("id") == "story-notebook" for d in man.get("dependencies", []) if isinstance(d, dict))


def package_files(pkg):
    """[(path in the package, bytes)]: manifest.json, the files under PACKAGE_DIRS, licence/notice files at the top"""
    out = [("manifest.json", open(os.path.join(pkg, "manifest.json"), "rb").read())]
    for name in sorted(os.listdir(pkg)):
        if NOTICE_FILES.fullmatch(name) and os.path.isfile(os.path.join(pkg, name)):
            out.append((name, open(os.path.join(pkg, name), "rb").read()))
    for d in PACKAGE_DIRS:
        top = os.path.join(pkg, d)
        for root, dirs, names in os.walk(top):
            dirs.sort()
            for n in sorted(names):
                path = os.path.join(root, n)
                if os.path.islink(path):
                    continue
                out.append((os.path.relpath(path, pkg).replace(os.sep, "/"), open(path, "rb").read()))
    return out


def split_package(files):
    """(the files for the NRO, the files for the SD card): everything in the NRO, or for a package over
    MAX_PACKAGE_BYTES (Sky Island) only its manifest and notices; the rest goes to mods/<id>/package on the card"""
    if sum(len(b) for _, b in files) <= MAX_PACKAGE_BYTES:
        return files, []
    inside = [f for f in files if "/" not in f[0]]
    return inside, [f for f in files if "/" in f[0]]


def needs_preparing(man):
    """whether the package has models or levels that a PC makes with Python when the game starts (mod_prepare.py)"""
    return bool(man.get("stages")) or any(isinstance(m, dict) and m.get("kind") != "kit" for m in man.get("models", []))


def c_string(text):
    """a C string literal of text's UTF-8 bytes (printable ASCII as is, the rest as three-digit octal escapes)"""
    out = []
    for b in text.encode("utf-8"):
        out.append(chr(b) if 32 <= b < 127 and chr(b) not in '"\\?' else "\\%03o" % b)
    return '"' + "".join(out) + '"'


def write_package(f, cn, files, defaults):
    """the package's files and the default settings, in the mod's C file (wwhd_guest_builtin.h WWHDGuestBuiltinFile)"""
    f.write('\n#include "wwhd_guest_builtin.h"\n')
    for i, (_, data) in enumerate(files):
        f.write("static const unsigned char gm_%s_file%d[%d] = {" % (cn, i, max(1, len(data))))
        for j in range(0, len(data), 24):
            f.write("\n    " + ",".join(str(b) for b in data[j:j + 24]) + ",")
        f.write("\n};\n")
    f.write("const WWHDGuestBuiltinFile wwhd_guest_builtin_files_%s[] = {\n" % cn)
    for i, (name, data) in enumerate(files):
        f.write("    {%s, gm_%s_file%d, %du},\n" % (c_string(name), cn, i, len(data)))
    f.write("};\n")
    f.write("const char wwhd_guest_builtin_defaults_%s[] = %s;\n" % (cn, c_string(json.dumps(defaults, ensure_ascii=False))))


def rvz_codec(path):
    """A WIA/RVZ image's compression (the disc struct after the 0x48-byte header: 5 is Zstandard); None for others."""
    try:
        with open(path, "rb") as f:
            head = f.read(0x50)
    except OSError:
        return None
    if len(head) < 0x50 or head[:4] not in (b"RVZ\x01", b"WIA\x01"):
        return None
    return int.from_bytes(head[0x4C:0x50], "big")


def setup_python(gc_game):
    """The Python that runs the mods' setup tools: this one, unless the disc is a Zstandard RVZ and this Python has
    no compression.zstd (before 3.14); then a Python 3.14 or newer from PATH (Windows: the py launcher)."""
    if not gc_game or rvz_codec(gc_game) != 5 or sys.version_info >= (3, 14):
        return [sys.executable]
    candidates = [["py", "-3.%d" % v] for v in range(20, 13, -1)] if os.name == "nt" else []
    candidates += [["python3.%d" % v] for v in range(20, 13, -1)] + [["python3"], ["python"]]
    for cmd in candidates:
        if not shutil.which(cmd[0]):
            continue
        try:
            if subprocess.call(cmd + ["-I", "-c", "import compression.zstd"], stdout=subprocess.DEVNULL,
                               stderr=subprocess.DEVNULL, timeout=60) == 0:
                return cmd
        except (OSError, subprocess.TimeoutExpired):
            continue
    raise Fail("%s is a Zstandard .rvz (Dolphin's default): reading it needs Python 3.14 or newer, and this computer "
               "has Python %d.%d. Install Python 3.14 (python.org), or turn the disc into an .iso in Dolphin "
               "(right-click the game > Convert File..., format ISO) and give that" % (
                   os.path.basename(gc_game), sys.version_info[0], sys.version_info[1]))


def check_gc_game(gc_game):
    if gc_game and not os.path.exists(gc_game):
        raise Fail("--gc-game %s: no such file or folder" % gc_game)
    return setup_python(gc_game)


def run_setup(man, pkg, data, gc_game, python):
    """The manifest's setup steps that run on the computer: game_path, run_tool; build_guest_mod is this script."""
    games = {}
    for st in man.get("setup", []):
        kind = st.get("type")
        if kind == "game_path":
            if st.get("game") != "gc_wind_waker":
                raise Fail("%s: setup needs %s, which this script cannot give" % (man["id"], st.get("game")))
            if not gc_game:
                raise Fail("%s needs your GameCube Wind Waker (.iso, .gcm, .rvz or an extracted folder): --gc-game PATH"
                           % man["id"])
            games["gc_wind_waker"] = os.path.abspath(gc_game)
        elif kind == "run_tool":
            tool = os.path.normpath(os.path.join(pkg, st["tool"]))
            if not tool.startswith(pkg + os.sep) or not os.path.isfile(tool):
                raise Fail("%s: setup tool %s is not in the package" % (man["id"], st["tool"]))

            def arg(a):
                a = a.replace("{data}", data)
                return re.sub(r"\{game:(\w+)\}", lambda m: games[m.group(1)], a)
            print("  %s: %s" % (man["id"], st.get("title", st["tool"])), flush=True)
            # (not -I: the tool imports its own modules from its folder)
            rc = subprocess.call(python + ["-s", "-E", tool] + [arg(a) for a in st.get("arguments", [])], cwd=pkg)
            if rc:
                raise Fail("%s: setup step %s failed (exit code %d)" % (man["id"], st.get("id"), rc))
            for o in st.get("outputs", []):
                if not os.path.isfile(os.path.join(data, o)):
                    raise Fail("%s: setup step %s made no %s" % (man["id"], st.get("id"), o))
        elif kind != "build_guest_mod":
            raise Fail("%s: setup step type %r is not supported for the Switch build" % (man["id"], kind))


def build(args):
    out = os.path.abspath(args.out)
    game_build = by_name(args.build)
    if game_build is None:
        raise Fail("unknown game build %s" % args.build)
    work = os.path.join(out, "work")
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(work)
    given = {}
    for o in args.option:
        m = re.fullmatch(r"([a-z0-9_][a-z0-9_.-]*?)\.([A-Za-z0-9_-]+)=(.*)", o)
        if not m:
            raise Fail("--option %s: ID.KEY=VALUE" % o)
        given.setdefault(m.group(1), {})[m.group(2)] = m.group(3)
    args.package = resolve(args.package, args.data)
    python = check_gc_game(args.gc_game)
    if python[0] != sys.executable:
        print("  the mods' setup runs with %s (the .rvz needs Python 3.14 or newer)" % " ".join(python), flush=True)
    base = guestmod.REGION_START
    mods, hooks = [], {}
    replaced = {}  # the game functions a mod replaces -> its id
    calls = {}     # the game functions the mods call -> their ids
    # (this fork) the mods' kit models, built here for the console (kit_models.py); a new build replaces the folder
    kit_cache = os.path.join(os.path.abspath(args.data), ".kit-models")
    shutil.rmtree(kit_cache, ignore_errors=True)
    story = []  # (this fork) the mods that use the port's story system (port_hooks.py)
    for src in args.package:
        pkg = unpack(src, work)
        man, elf = build_guest_mod.package_elf(pkg)
        mid = man["id"]
        if any(m["id"] == mid for m in mods):
            raise Fail("%s given twice" % mid)
        if uses_story(man):
            story.append(mid)
        heap = man.get("guest", {}).get("heap_size", DEFAULT_HEAP)
        heap = (int(heap) + 15) & ~15
        t = build_guest_mod.translator_for(elf, base, game_build)
        canon = build_guest_mod.translator_for(elf, base, canonical_build())  # the hook targets as the lists name them
        region = (((t.end - base + 0xFFFF) & ~0xFFFF) + heap + 0xFFFF) & ~0xFFFF
        if base + region > guestmod.REGION_END:
            raise Fail("the mods do not fit the guest mod region")
        for kind, target, _, _ in canon.hooks:
            if kind == 1:
                # a replacement changes what callers of the function may assume: mod-calls.txt tells the recompiler
                # (WWHD_RECOMP_MOD_CALLS). The game refuses a second mod's replacement of the same function, so
                # that stops here, before the long build
                if target in replaced:
                    raise Fail("%s and %s both replace the game function %08X: they can't be built in together"
                               % (replaced[target], mid, target))
                replaced[target] = mid
            hooks.setdefault(target, []).append(mid)
        for target in canon.game_calls:
            calls.setdefault(target, []).append(mid)
        source = t.emit(mid)
        if GQR_WRITE.search(source):
            raise Fail("%s writes a GQR (paired-single quantization register): not supported in the Switch build" % mid)
        data = os.path.join(os.path.abspath(args.data), mid)
        shutil.rmtree(data, ignore_errors=True)
        os.makedirs(data)
        run_setup(man, pkg, data, args.gc_game, python)
        # (this fork) the mod's kit models: the console can't build them (no Python), so they are built here from the
        # game files (--game) into the cache make_sd.py copies to the SD card; a model split into parts rewrites the
        # package's manifest.json, read again below
        if args.game and any(isinstance(m, dict) and m.get("kind") == "kit" for m in man.get("models", [])):
            sys.path.insert(0, os.path.join(ROOT, "tools", "switch"))
            import kit_models  # noqa: E402
            try:
                kit_models.prepare(pkg, man, mid, os.path.abspath(args.game), os.path.join(kit_cache, mid))
            except kit_models.Fail as e:
                raise Fail("%s: %s" % (mid, e))
            with open(os.path.join(pkg, "manifest.json"), encoding="utf-8") as f:
                man = json.load(f)
        elif any(isinstance(m, dict) and m.get("kind") == "kit" for m in man.get("models", [])):
            print("  %s: its kit models are not built (no --game): they stay out of the game on the console" % mid, flush=True)
        # (#121) the package's files the console reads (the manifest, its images and their notices) go into the NRO
        # (package_files); the player's switch and options are one file on the SD card, written by the game from these
        # defaults the first time (mods/<id>-options.json, guest_builtin.cpp)
        files, on_card = split_package(package_files(pkg))
        # (this fork) the models, clips and levels the console can't make itself (mod_prepare.py), and a large package's
        # files: kept in DATA/.prepared/<id> between builds, copied to the card's mods/<id> by make_sd.py and build.py
        card = {}
        if on_card or needs_preparing(man):
            sys.path.insert(0, os.path.join(ROOT, "tools", "switch"))
            import mod_prepare  # noqa: E402
            prepared = os.path.join(os.path.abspath(args.data), ".prepared", mid)
            if needs_preparing(man) and not args.game:
                raise Fail("%s: its models and levels are made from your game files: --game" % mid)
            if needs_preparing(man):
                try:
                    mod_prepare.prepare(pkg, mid, prepared, os.path.abspath(args.game))
                except mod_prepare.Fail as e:
                    raise Fail(str(e))
                card.update(mod_prepare.results(prepared))
            for name, content in on_card:
                path = os.path.join(prepared, "package", *name.split("/"))
                if not os.path.isfile(path) or open(path, "rb").read() != content:
                    os.makedirs(os.path.dirname(path), exist_ok=True)
                    with open(path, "wb") as f:
                        f.write(content)
                card["package/" + name] = path
        defaults = {"enabled": mid not in args.off, "options": option_values(man, given.pop(mid, {}))}
        # (this fork) options the build decides ("fixed": true, set by tools/pc/mod_text.py): the game doesn't take them
        # from the card's settings file, where an earlier build wrote its own value (guest_builtin.cpp)
        fixed = [o["id"] for o in man.get("options", []) if isinstance(o, dict) and o.get("fixed") is True and "default" in o]
        if fixed:
            defaults["fixed"] = fixed
        cn = c_name(mid)
        os.makedirs(os.path.join(out, "translated"), exist_ok=True)
        with open(os.path.join(out, "translated", cn + ".c"), "w") as f:
            f.write(source)
        with open(os.path.join(out, "mod_%s.c" % cn), "w") as f:
            f.write("/* Generated by tools/switch/guest_mods.py: guest mod %s %s, built into the NRO. Do not edit. */\n"
                    % (mid, man.get("version", "")))
            for s in MODULE_SYMBOLS:
                f.write("#define %s gm_%s_%s\n" % (s, cn, s))
            f.write("#define wwhd_guest_module_v1 wwhd_guest_builtin_%s\n" % cn)
            f.write('#include "translated/%s.c"\n' % cn)
            write_package(f, cn, files, defaults)
        mods.append({"id": mid, "name": man.get("name", mid), "version": man.get("version", ""), "c_name": cn, "data": data, "card": card,
                     "files": [n for n, _ in files], "defaults": defaults,
                     "base": base, "region": region, "heap": heap, "memory": t.end - base,
                     "hooks": ["%08X" % tg for _, tg, _, _ in canon.hooks], "services": t.services})
        print("  %s %s: %d functions, %d hooks, guest memory %08X-%08X (module %d bytes, heap %d)" % (
            mid, man.get("version", ""), len(t.entries), len(t.hooks), base, base + region, t.end - base, heap), flush=True)
        base += region
    if given:
        raise Fail("--option for mods not given: %s" % ", ".join(sorted(given)))
    unknown = sorted(set(args.off) - {m["id"] for m in mods})
    if unknown:
        raise Fail("--off for mods not given: %s" % ", ".join(unknown))
    shutil.rmtree(work)
    with open(os.path.join(out, "hooks.txt"), "w") as f:
        f.write("# Generated by tools/switch/guest_mods.py: the game functions hooked by the NRO's guest mods\n")
        for tg in sorted(hooks):
            f.write("%08X  # %s\n" % (tg, ", ".join(hooks[tg])))
    with open(os.path.join(out, "mod-calls.txt"), "w") as f:
        f.write("# Generated by tools/switch/guest_mods.py: the game functions the NRO's guest mods call or replace\n"
                "# (WWHD_RECOMP_MOD_CALLS)\n")
        for tg in sorted(set(calls) | set(replaced)):
            f.write("%08X%s  # %s\n" % (tg, " replace" if tg in replaced else "",
                                       ", ".join(sorted(set(calls.get(tg, []) + ([replaced[tg]] if tg in replaced else []))))))
    # (this fork) the port's own story hooks (world actors such as Link's look's dyer, letters, quests, charts,
    # mod items) need the same check in their game functions: WWHD_RECOMP_MOD_HOOKS_PORT (make_sd.py)
    if story:
        sys.path.insert(0, os.path.join(ROOT, "tools", "switch"))  # (run with -I: this folder is not on the path)
        import port_hooks  # noqa: E402
        found = port_hooks.port_hooks()
        port_hooks.write(os.path.join(out, "port-hooks.txt"), found)
        print("  the port's story system (%s): %d game functions get the mods' check" % (", ".join(story), len(found)),
              flush=True)
    with open(os.path.join(out, "registry.c"), "w") as f:
        f.write("/* Generated by tools/switch/guest_mods.py: the guest mods built into the NRO. Do not edit. */\n")
        f.write('#include "wwhd_guest_builtin.h"\n\n')
        for m in mods:
            f.write("const WWHDGuestModuleV1* wwhd_guest_builtin_%s(const WWHDGuestHostV1* host);\n" % m["c_name"])
            f.write("extern const WWHDGuestBuiltinFile wwhd_guest_builtin_files_%s[];\n" % m["c_name"])
            f.write("extern const char wwhd_guest_builtin_defaults_%s[];\n" % m["c_name"])
        f.write("\nconst WWHDGuestBuiltin g_guest_builtin[] = {\n")
        for m in mods:
            f.write('    {"%s", "%s", "%s", wwhd_guest_builtin_%s, 0x%08Xu, 0x%Xu, 0x%Xu,\n'
                    '     wwhd_guest_builtin_files_%s, %du, wwhd_guest_builtin_defaults_%s},\n' % (
                m["id"], m["name"].replace('"', "'"), m["version"], m["c_name"], m["base"], m["region"], m["heap"],
                m["c_name"], len(m["files"]), m["c_name"]))
        f.write("};\nconst unsigned g_guest_builtin_count = %d;\n" % len(mods))
    with open(os.path.join(out, "guest-mods.json"), "w") as f:
        json.dump({"build": game_build.name, "mods": mods,
                   "kit_models": kit_cache if os.path.isdir(kit_cache) and os.listdir(kit_cache) else None}, f, indent=1)
    return mods


def check(args):
    """What would stop build() later, found before the slow steps: the packages are guest mods, the GameCube disc
    is there when one needs it, and a Python can read it."""
    needs_gc = False
    args.package = resolve(args.package, args.data)
    for src in args.package:
        if not os.path.exists(src):
            raise Fail("%s: no such file or folder" % src)
        if os.path.isdir(src):
            path = os.path.join(src, "manifest.json")
            if not os.path.isfile(path):
                raise Fail("%s: no manifest.json (not a mod folder)" % src)
            with open(path, encoding="utf-8") as f:
                man = json.load(f)
        else:
            if not zipfile.is_zipfile(src):
                raise Fail("%s: not a mod folder or .zip" % src)
            with zipfile.ZipFile(src) as z:
                if "manifest.json" not in z.namelist():
                    raise Fail("%s: no manifest.json at its top (not a mod package)" % src)
                man = json.loads(z.read("manifest.json"))
        if man.get("kind") != "guest":
            raise Fail("%s: %s is not a code mod (kind %r); only code mods go into the NRO" % (
                src, man.get("id"), man.get("kind")))
        needs_gc |= any(st.get("type") == "game_path" for st in man.get("setup", []))
    if needs_gc and not args.gc_game:
        raise Fail("a mod needs your GameCube Wind Waker (.iso, .gcm, .rvz or an extracted folder): --gc-game PATH")
    python = check_gc_game(args.gc_game)
    print("guest mods: %d package(s) OK%s" % (len(args.package), "" if python[0] == sys.executable else
                                                 "; the setup will run with " + " ".join(python)))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("package", nargs="*")
    ap.add_argument("--out", default=os.path.join(ROOT, "build", "guest-mods"))
    ap.add_argument("--data", default=user_data_root(), help="the mods' setup output, outside the checkout")
    ap.add_argument("--build", default="USA", help="the game's build (USA or EU)")
    ap.add_argument("--gc-game", help="your GameCube Wind Waker, for mods whose setup reads it")
    ap.add_argument("--game", help="(this fork) the extracted game (build/sd-game), to build the mods' kit models")
    ap.add_argument("--option", action="append", default=[], help="a mod option: ID.KEY=VALUE")
    ap.add_argument("--off", action="append", default=[], metavar="ID",
                    help="built in switched off (the defaults in the NRO): the game's menu turns it on")
    ap.add_argument("--clear", action="store_true", help="remove OUT: the NRO without guest mods")
    ap.add_argument("--check", action="store_true", help="only check the packages and the GameCube disc")
    args = ap.parse_args()
    if args.clear:
        shutil.rmtree(os.path.abspath(args.out), ignore_errors=True)
        print("no guest mods: %s removed" % args.out)
        return
    if not args.package:
        ap.error("give one or more mod packages (or --clear)")
    if args.check:
        try:
            check(args)
        except (Fail, OSError, KeyError, ValueError) as e:
            sys.exit("guest_mods: %s" % e)
        return
    try:
        mods = build(args)
    except (Fail, guestmod.ModError, OSError, KeyError, ValueError) as e:
        shutil.rmtree(os.path.abspath(args.out), ignore_errors=True)  # no half-made set reaches the build
        sys.exit("guest_mods: %s" % e)
    print("guest mods for the NRO: %s -> %s" % (", ".join(m["id"] for m in mods), args.out))


if __name__ == "__main__":
    main()
