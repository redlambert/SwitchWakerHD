"""(this fork) Shared parts of tools/pc/sync_to_github.py and tools/pc/build.py: the latest commit on GitHub, its files,
and comparing them with the PC's copy.

Everything on the PC is in one folder, D:\\SwitchWaking\\SwitchWakerHD (ROOT): the repository, the game file in rom\\,
the build in build\\, and the mod's own files in wwhd-mods\\ (MODS). Of wwhd-mods, only the scripts and text files go
to GitHub; its props, textures, painting and .blend never do. to-github\\, logs\\ and backups\\ are the PC tools' own.
Nothing from the game is ever sent: see may_upload().
"""
import calendar
import fnmatch
import hashlib
import io
import json
import os
import sys
import time
import urllib.error
import urllib.request
import zipfile

REPO = "redlambert/SwitchWakerHD"
BRANCH = "main"
# overridable only for testing
API = os.environ.get("WWHD_PC_API", "https://api.github.com")
WEB = os.environ.get("WWHD_PC_WEB", "https://github.com")

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
MODS = os.path.join(ROOT, "wwhd-mods")
MOD_ID = "link-appearance"
EDIT = os.path.join(MODS, "link-appearance-edit")
MODS_IN_REPO = "wwhd-mods"  # the repository folder that holds WWHD-mods' scripts and text files

# never in the repository: build output, the game, other checkouts
SKIP_TOP = {".git", "build", "rom", "Rom", "game", "out", "ref", "cemu", "save", "tww", "captures", ".cache", ".vs",
            ".vscode", "save-data", "to-github", "logs", "backups"}
SKIP_ANY_DIR = {".git", "__pycache__", ".cache", "node_modules", "build", "bin", "obj", "CMakeFiles"}
# never sent as a new file: game files, models and pictures made from the game, binaries, archives
RISKY_EXT = {".wua", ".wux", ".wud", ".rpx", ".rpl", ".key", ".keys", ".szs", ".sarc", ".bfres", ".bflim", ".bntx",
             ".pack", ".glb", ".gltf", ".fbx", ".obj", ".dae", ".png", ".jpg", ".jpeg", ".dds", ".tga", ".bmp", ".gtx",
             ".bin", ".blend", ".blend1", ".zip", ".7z", ".rar", ".nro", ".nsp", ".elf", ".o", ".a", ".exe", ".dll",
             ".pyc", ".log", ".mp4", ".mkv", ".wav", ".ogg", ".bfstm", ".bfwav"}
MAX_BYTES = 5 * 1024 * 1024
# WWHD-mods files that go to the repository (wwhd-mods/...): scripts, notes and the mod's text settings only
MODS_UPLOAD = ["*.py", "*.md", "*.txt", "*.json", "link-appearance-edit/*.json"]
# of those, the ones that come FROM the repository to the PC (the rest belong to the PC: Blender writes them)
MODS_DOWNLOAD = ["*.py", "*.md"]


def fail(msg):
    print("\nSTOPPED: " + msg, flush=True)
    sys.exit(1)


def _get(url, accept="application/vnd.github+json"):
    req = urllib.request.Request(url, headers={"User-Agent": "SwitchWakerHD-pc-tools", "Accept": accept})
    try:
        with urllib.request.urlopen(req, timeout=120) as r:
            return r.read()
    except urllib.error.HTTPError as e:
        if e.code == 403 and "rate limit" in e.read().decode("utf-8", "replace").lower():
            fail("GitHub's limit for downloads without an account was reached (60 an hour). Wait a few minutes and run "
                 "this again.")
        fail("GitHub answered %d for %s" % (e.code, url))
    except urllib.error.URLError as e:
        fail("could not reach GitHub (%s). Check the internet connection and run this again." % e.reason)


def latest_commit():
    """(sha, first line of its message, commit time as a Unix time)"""
    c = json.loads(_get("%s/repos/%s/commits/%s" % (API, REPO, BRANCH)))
    when = c["commit"]["committer"]["date"]  # 2026-12-03T19:01:02Z
    t = calendar.timegm(time.strptime(when, "%Y-%m-%dT%H:%M:%SZ"))
    return c["sha"], c["commit"]["message"].splitlines()[0], t


def check_runs(sha):
    """[(name, status, conclusion, url)] of the GitHub checks on this commit"""
    d = json.loads(_get("%s/repos/%s/commits/%s/check-runs?per_page=100" % (API, REPO, sha)))
    return [(r["name"], r["status"], r.get("conclusion"), r.get("html_url", "")) for r in d.get("check_runs", [])]


def github_files(sha):
    """{repository path: bytes} of that commit"""
    raw = _get("%s/%s/archive/%s.zip" % (WEB, REPO, sha), accept="application/zip")
    out = {}
    with zipfile.ZipFile(io.BytesIO(raw)) as z:
        for info in z.infolist():
            if info.is_dir():
                continue
            parts = info.filename.split("/", 1)
            if len(parts) == 2 and parts[1]:
                out[parts[1]] = z.read(info)
    if not out:
        fail("the download from GitHub was empty")
    return out


def same(a, b):
    """equal, or equal text apart from Windows line endings"""
    if a == b:
        return True
    if b"\0" in a[:8192] or b"\0" in b[:8192]:
        return False
    return a.replace(b"\r\n", b"\n") == b.replace(b"\r\n", b"\n")


def read(path):
    with open(path, "rb") as f:
        return f.read()


def pc_path(repo_path):
    """where a repository path lives on the PC"""
    if repo_path.startswith(MODS_IN_REPO + "/"):
        return os.path.join(MODS, *repo_path[len(MODS_IN_REPO) + 1:].split("/"))
    return os.path.join(ROOT, *repo_path.split("/"))


def _matches(rel, patterns):
    return any(fnmatch.fnmatchcase(rel, p) for p in patterns)


def mods_repo_paths(patterns):
    """repository paths (wwhd-mods/...) of the WWHD-mods files that match: the folder's own files and the patterns
    with a folder in them; no deeper folders"""
    found = []
    if not os.path.isdir(MODS):
        return found
    for name in sorted(os.listdir(MODS)):
        p = os.path.join(MODS, name)
        if os.path.isfile(p) and _matches(name, patterns):
            found.append(MODS_IN_REPO + "/" + name)
    for pat in patterns:
        if "/" in pat:
            folder = os.path.join(MODS, pat.split("/")[0])
            if os.path.isdir(folder):
                for name in sorted(os.listdir(folder)):
                    rel = pat.split("/")[0] + "/" + name
                    if os.path.isfile(os.path.join(folder, name)) and _matches(rel, [pat]):
                        found.append(MODS_IN_REPO + "/" + rel)
    return found


def pc_new_files(gh):
    """repository paths of files on the PC that GitHub doesn't have, in the folders GitHub has"""
    tops = {p.split("/")[0] for p in gh if "/" in p}
    found = []
    for top in sorted(tops):
        if top in SKIP_TOP or top == MODS_IN_REPO:
            continue
        start = os.path.join(ROOT, top)
        if not os.path.isdir(start):
            continue
        for d, dirs, files in os.walk(start):
            dirs[:] = sorted(x for x in dirs if x not in SKIP_ANY_DIR)
            for name in sorted(files):
                rel = os.path.relpath(os.path.join(d, name), ROOT).replace(os.sep, "/")
                if rel not in gh:
                    found.append(rel)
    for rel in mods_repo_paths(MODS_UPLOAD):
        if rel not in gh:
            found.append(rel)
    return found


def may_upload(rel):
    """(True, "") or (False, why) for a PC file that GitHub doesn't have yet"""
    ext = os.path.splitext(rel)[1].lower()
    if ext in RISKY_EXT:
        return False, "%s files are never sent (game data, models, pictures or binaries)" % ext
    if os.path.getsize(pc_path(rel)) > MAX_BYTES:
        return False, "larger than 5 MB"
    return True, ""


def code_hash(extra_files=()):
    """a fingerprint of everything that goes into wwhd.nro (to skip the game build when none of it changed)"""
    h = hashlib.sha256()
    for f in extra_files:
        h.update(os.path.basename(f).encode())
        h.update(read(f) if os.path.isfile(f) else b"missing")
    parts = ["runtime", "cmake", "decomp", os.path.join("tools", "recomp"), os.path.join("tools", "guestmod"),
             os.path.join("tools", "switch", "build_switch.py"), os.path.join("tools", "switch", "make_sd.py"),
             os.path.join("tools", "switch", "guest_mods.py"), os.path.join("tools", "switch", "mod_prepare.py"),
             os.path.join("tools", "switch", "port_hooks.py"), os.path.join("tools", "story_mods"), "CMakeLists.txt"]
    for part in parts:
        p = os.path.join(ROOT, part)
        files = []
        if os.path.isfile(p):
            files = [p]
        elif os.path.isdir(p):
            for d, dirs, names in os.walk(p):
                dirs[:] = sorted(x for x in dirs if x not in SKIP_ANY_DIR)
                files += [os.path.join(d, n) for n in sorted(names)]
        for f in files:
            if os.path.relpath(f, ROOT).replace(os.sep, "/") == "cmake/version.txt":
                continue  # GitHub's download fills in the commit there, so it changes with every commit
            h.update(os.path.relpath(f, ROOT).replace(os.sep, "/").encode())
            h.update(read(f).replace(b"\r\n", b"\n"))
    return h.hexdigest()
