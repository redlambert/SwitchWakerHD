#!/usr/bin/env python3
"""(this fork) Put every file your PC has changed, compared with GitHub, into D:\\SwitchWaking\\SwitchWakerHD\\to-github, ready to drag
onto GitHub's upload page. Nothing is uploaded by this script and nothing on the PC is changed.

  py D:\\SwitchWaking\\SwitchWakerHD\\tools\\pc\\sync_to_github.py              files changed on the PC since GitHub's
                                                                            latest commit
  py D:\\SwitchWaking\\SwitchWakerHD\\tools\\pc\\sync_to_github.py --pc-wins    every file that differs: the PC's copy is
                                                                            the right one (the first sync)

What it sends: the repository's files (runtime, tools, docs, ...) and, from wwhd-mods, only the scripts, notes and
text settings. Never game files, models, pictures, .blend files or
anything over 5 MB: those are listed as left out. GitHub's upload page takes 100 files at a time, so more than that
are split into part1, part2, ...
"""
import argparse
import os
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import github_copy as g  # noqa: E402

OUT = os.path.join(g.ROOT, "to-github")
PER_PART = 100


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--pc-wins", action="store_true",
                    help="send every file that differs from GitHub, also ones older than GitHub's latest commit")
    a = ap.parse_args()
    if not os.path.isfile(os.path.join(g.ROOT, "tools", "switch", "make_sd.py")):
        g.fail("this script must stay in SwitchWakerHD\\tools\\pc (it found no tools\\switch\\make_sd.py next to it)")

    sha, msg, when = g.latest_commit()
    print("GitHub's latest commit: %s \"%s\"" % (sha[:7], msg))
    gh = g.github_files(sha)

    send, github_newer, left_out, only_github = [], [], [], []
    for rel in sorted(gh):
        p = g.pc_path(rel)
        if rel.startswith(g.MODS_IN_REPO + "/"):
            if not g._matches(rel[len(g.MODS_IN_REPO) + 1:], g.MODS_UPLOAD):
                continue
        elif rel.split("/")[0] in g.SKIP_TOP:
            continue
        if set(rel.split("/")[:-1]) & g.SKIP_ANY_DIR or rel.endswith(".pyc"):
            continue
        if not os.path.isfile(p):
            only_github.append(rel)
            continue
        if g.same(g.read(p), gh[rel]):
            continue
        if a.pc_wins or os.path.getmtime(p) > when + 60:
            send.append(rel)
        else:
            github_newer.append(rel)
    for rel in g.pc_new_files(gh):
        ok, why = g.may_upload(rel)
        if ok:
            send.append(rel)
        else:
            left_out.append((rel, why))

    if os.path.isdir(OUT):
        shutil.rmtree(OUT)
    os.makedirs(OUT)
    parts = [send[i:i + PER_PART] for i in range(0, len(send), PER_PART)]
    for n, part in enumerate(parts, 1):
        for rel in part:
            dst = os.path.join(OUT, "part%d" % n, *rel.split("/"))
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            shutil.copy2(g.pc_path(rel), dst)

    with open(os.path.join(OUT, "list.txt"), "w", encoding="utf-8") as f:
        f.write("Compared with GitHub commit %s \"%s\"\n\n" % (sha[:7], msg))
        for n, part in enumerate(parts, 1):
            f.write("part%d (%d files):\n" % (n, len(part)))
            f.writelines("  %s\n" % r for r in part)
        if github_newer:
            f.write("\nNot sent: GitHub has a newer version (build.py brings it to the PC):\n")
            f.writelines("  %s\n" % r for r in github_newer)
        if left_out:
            f.write("\nNot sent, never uploaded:\n")
            f.writelines("  %s (%s)\n" % r for r in left_out)
        if only_github:
            f.write("\nOn GitHub but not on the PC (nothing done):\n")
            f.writelines("  %s\n" % r for r in only_github)

    print()
    if not send:
        print("GitHub already has everything from your PC. Nothing to upload.")
    else:
        print("%d file(s) to upload, in %s" % (len(send), OUT))
        for n, part in enumerate(parts, 1):
            print("  part%d: %d file(s)" % (n, len(part)))
    if github_newer:
        print("%d file(s) are newer on GitHub and were not sent (listed in list.txt)." % len(github_newer))
    if left_out:
        print("%d file(s) were left out because they must never go to GitHub (listed in list.txt)." % len(left_out))
    print("The full list is in %s" % os.path.join(OUT, "list.txt"))
    if send:
        print("""
To upload:
  1. Open %s/%s/upload/%s
  2. Open %s, select everything inside it and drag it onto the page
  3. Press "Commit changes" and wait for the page to finish""" % (g.WEB, g.REPO, g.BRANCH, os.path.join(OUT, "part1")))
        if len(parts) > 1:
            print("  4. Do the same for %s" % ", ".join("part%d" % n for n in range(2, len(parts) + 1)))


if __name__ == "__main__":
    main()
