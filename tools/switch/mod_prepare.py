#!/usr/bin/env python3
"""SwitchWakerHD (this fork): a mod's models, character clips and levels, made on the PC.

On a PC the game makes them with Python when it starts. The Switch has no Python, so this compiles
runtime/tools/mod_prepare.cpp (the game's own code for it) with Zig's C++ compiler and runs it once per mod, with your
game files. The compiler is the "ziglang" Python package; it is installed for this Python if it is missing. Nothing is
made again when the mod, the tools and the game are the same.

usage: mod_prepare.py --package DIR --id MOD --out DIR --game GAME_DIR
  OUT/data/          the models (sdmc:/switch/wwhd/mods/<id>/data/)
  OUT/.mod-stages/   the levels (sdmc:/switch/wwhd/mods/<id>/.mod-stages/)
"""
import argparse
import hashlib
import os
import subprocess
import sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
CEMU = os.path.join(ROOT, "runtime", "third_party", "cemu")
SOURCES = [
    "runtime/tools/mod_prepare.cpp",
    "runtime/src/editor/stage_files.cpp",
    "runtime/src/mods/actor_model_cache.cpp",
    "runtime/src/mods/actor_textures_bc.cpp",
    "runtime/src/mods/guest_png.cpp",
    "runtime/src/mods/mod_stages_prepare.cpp",
    "runtime/src/mods/skinned_model_textures.cpp",
    "runtime/src/mods/story_world_collision_mesh.cpp",
]
CEMU_SOURCES = [
    "runtime/src/mods/picture_packer.cpp",
    "runtime/third_party/cemu/gx2_surface_calc.cpp",
    "runtime/third_party/cemu/Cafe/HW/Latte/LatteAddrLib/LatteAddrLib.cpp",
    "runtime/third_party/cemu/Cafe/HW/Latte/LatteAddrLib/LatteAddrLib_Coord.cpp",
]
ZIG = "ziglang==0.17.1"


class Fail(Exception):
    pass


def zig():
    """the command of Zig's C++ compiler, installed with pip when it is missing"""
    command = [sys.executable, "-m", "ziglang"]
    if subprocess.run(command + ["version"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode:
        print("  installing the compiler for the PC tool (%s, about 80 MB, once)" % ZIG, flush=True)
        if subprocess.call([sys.executable, "-m", "pip", "install", "--quiet", "--disable-pip-version-check", ZIG]):
            raise Fail("the compiler could not be installed (pip install %s)" % ZIG)
    return command + ["c++"]


def source_hash():
    h = hashlib.sha256()
    for top in ("runtime/src/mods", "runtime/src/editor", "runtime/src/platform", "runtime/tools/mod_prepare.cpp"):
        path = os.path.join(ROOT, *top.split("/"))
        files = [path] if os.path.isfile(path) else [os.path.join(d, n) for d, _, names in os.walk(path) for n in names
                                                     if n.endswith((".h", ".inc")) or "runtime/src/mods/" + n in SOURCES + CEMU_SOURCES]
        for f in sorted(files):
            h.update(os.path.relpath(f, ROOT).replace(os.sep, "/").encode())
            with open(f, "rb") as r:
                h.update(r.read().replace(b"\r\n", b"\n"))
    h.update(ZIG.encode())
    return h.hexdigest()


def build_tool():
    """the compiled PC tool, in build/mod-prepare"""
    out = os.path.join(ROOT, "build", "mod-prepare")
    exe = os.path.join(out, "mod_prepare" + (".exe" if os.name == "nt" else ""))
    stamp = os.path.join(out, "sources.txt")
    want = source_hash()
    if os.path.isfile(exe) and os.path.isfile(stamp) and open(stamp).read() == want:
        return exe
    os.makedirs(out, exist_ok=True)
    compiler = zig()
    print("  compiling the PC tool that makes the mods' models and levels (a few minutes, only when it changed)", flush=True)
    generated = os.path.join(out, "generated")
    os.makedirs(generated, exist_ok=True)
    embed("game_objects", os.path.join(generated, "game_object_recipes.inc"))
    embed("game_pieces", os.path.join(generated, "game_piece_recipes.inc"))
    flags = ["-std=c++20", "-O2", "-w", "-DWWHD_MOD_PREPARE=1", "-DNOMINMAX", "-I" + generated, "-I" + os.path.join(ROOT, "runtime", "src"),
             "-I" + os.path.join(ROOT, "runtime", "include")]
    cemu = ["-I" + CEMU, "-I" + os.path.join(CEMU, "Cafe"), "-I" + os.path.join(ROOT, "runtime", "third_party", "fmt", "include"),
            "-include", os.path.join(CEMU, "cemu_shim.h")]
    objects = []
    jobs = []
    for src in SOURCES + CEMU_SOURCES:
        obj = os.path.join(out, os.path.basename(src) + ".o")
        objects.append(obj)
        jobs.append(compiler + flags + (cemu if src in CEMU_SOURCES else []) + ["-c", os.path.join(ROOT, *src.split("/")), "-o", obj])
    width = max(1, min(4, (os.cpu_count() or 2) // 2))
    for i in range(0, len(jobs), width):
        running = [subprocess.Popen(j) for j in jobs[i:i + width]]
        if any([p.wait() for p in running]):
            raise Fail("the PC tool could not be compiled")
    if subprocess.call(compiler + ["-o", exe] + objects):
        raise Fail("the PC tool could not be linked")
    with open(stamp, "w") as f:
        f.write(want)
    return exe


def embed(kind, out):
    """as cmake/EmbedGameObjectRecipes.cmake and EmbedGamePieceRecipes.cmake: the recipes as a C++ include"""
    folder = os.path.join(ROOT, "runtime", "assets", kind)
    parts = []
    for name in sorted(n for n in os.listdir(folder) if n.endswith(".recipe.json")):
        with open(os.path.join(folder, name), encoding="utf-8") as f:
            text = f.read()
        if ')wwhd"' in text:
            raise Fail("%s contains the raw string delimiter" % name)
        parts.append('    // %s\n    R"wwhd(%s)wwhd",\n' % (name, text))
    space = "story_" + kind
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write("namespace %s {\ninline const char* const kRecipes[] = {\n%s    \"\",\n};\n}  // namespace %s\n" % (
            space, "".join(parts), space))


def inputs_hash(package, game, exe_stamp):
    """what the results depend on: the package, the tools, the PC tool and which game files there are"""
    h = hashlib.sha256(exe_stamp.encode())
    for top in (package, os.path.join(ROOT, "tools", "story_mods")):
        for d, dirs, names in os.walk(top):
            dirs[:] = sorted(x for x in dirs if x != "__pycache__")
            for n in sorted(names):
                p = os.path.join(d, n)
                h.update(os.path.relpath(p, top).replace(os.sep, "/").encode())
                with open(p, "rb") as f:
                    h.update(hashlib.sha256(f.read()).digest())
    rpx = os.path.join(game, "code", "cking.rpx")
    if os.path.isfile(rpx):
        with open(rpx, "rb") as f:
            h.update(hashlib.sha256(f.read()).digest())
    return h.hexdigest()


def prepare(package, mod_id, out, game):
    """OUT/data and OUT/.mod-stages for the mod; raises Fail when anything of it could not be made"""
    exe = build_tool()
    with open(os.path.join(os.path.dirname(exe), "sources.txt")) as f:
        want = inputs_hash(package, game, f.read())
    done = os.path.join(out, "prepared.txt")
    if os.path.isfile(done) and open(done).read() == want:
        print("  %s: its models and levels are ready (nothing changed)" % mod_id, flush=True)
        return
    data = os.path.join(out, "data")
    os.makedirs(data, exist_ok=True)
    print("  %s: making its models and levels from your game files (several minutes the first time)" % mod_id, flush=True)
    code = subprocess.call([exe, mod_id, package, data, game, os.path.join(ROOT, "tools", "story_mods"), sys.executable, "-s", "-E"])
    if code:
        raise Fail("%s: some of its models or levels could not be made (the FAILED lines)" % mod_id)
    with open(done, "w") as f:
        f.write(want)


def results(out):
    """[(path in the mod's folder on the card, file)]: what the console reads, without the builders' own files"""
    found = []
    for top in ("data", ".mod-stages"):
        for d, dirs, names in os.walk(os.path.join(out, top)):
            dirs[:] = sorted(x for x in dirs if not x.startswith("."))
            for n in sorted(names):
                if n.endswith((".tmp", ".textures")) or ".textures." in n:
                    continue
                p = os.path.join(d, n)
                found.append((os.path.relpath(p, out).replace(os.sep, "/"), p))
    return found


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--package", required=True)
    ap.add_argument("--id", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--game", required=True)
    a = ap.parse_args()
    try:
        prepare(os.path.abspath(a.package), a.id, os.path.abspath(a.out), os.path.abspath(a.game))
    except Fail as e:
        sys.exit("mod_prepare: " + str(e))


if __name__ == "__main__":
    main()
