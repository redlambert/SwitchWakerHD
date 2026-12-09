#!/usr/bin/env python3
"""(Dec 8 2026) The game's shader archives, packed into one zip in Downloads to send to Claude.

  py D:\\SwitchWaking\\SwitchWakerHD\\tools\\pc\\shader_export.py

Every SHARCFB shader archive in your game files (build\\sd-game, as build.py stages them), standalone or inside the
.szs/.pack/.sarc archives, each kept once (same bytes: once), with its program names. For reading how the game draws
and applies its shadows; the zip holds game data: for your own use, don't share it. Read-only: nothing on the PC changes
but the new zip.
"""
import hashlib
import os
import sys
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import shaderprep  # noqa: E402  (its Yaz0/SARC walker)


def main():
    game = os.path.join(ROOT, "build", "sd-game")
    if not os.path.isdir(game):
        print("No game files at %s: run build.py once first." % game)
        return 1
    files = shaderprep.archive_files(game)
    downloads = os.path.join(os.path.expanduser("~"), "Downloads")
    out = os.path.join(downloads, "wwhd-shaders.zip")
    seen = set()
    kept = total = 0
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        index = []
        for n, f in enumerate(files, 1):
            with open(f, "rb") as s:
                data = s.read()
            try:
                for path, b in shaderprep.walk(data, os.path.relpath(f, game)):
                    if b[:4] != b"BAHS":
                        continue
                    total += 1
                    h = hashlib.sha1(b).hexdigest()
                    if h in seen:
                        index.append("%s  same as %s" % (path, h[:12]))
                        continue
                    seen.add(h)
                    kept += 1
                    name = path.replace("\\", "/").replace(":", "_")
                    z.writestr("shaders/" + name, b)
                    index.append("%s  %s  %d bytes" % (path, h[:12], len(b)))
            except Exception as e:  # one bad archive doesn't stop the rest
                index.append("%s  could not be read: %s" % (os.path.relpath(f, game), e))
            if n % 50 == 0 or n == len(files):
                print("  %d of %d game files looked at, %d shader archives kept" % (n, len(files), kept))
        z.writestr("index.txt", "\n".join(index) + "\n")
    print("\nDone: %d shader archives (%d found, copies left out) in %s (%.1f MB)" %
          (kept, total, out, os.path.getsize(out) / 1e6))
    return 0


if __name__ == "__main__":
    sys.exit(main())
