#!/usr/bin/env python3
"""(this fork, Dec 21 2026) The mods' player-facing text, changed on the PC while the game is built.

A mod of mods.json with "text" names a file in tools/pc/mods/text. The mod's own package stays the fixed, checked
download; build.py builds a copy of it with the new text (build/mod-downloads/text). Only texts of its manifest.json change:

  {"manifest": [{"old": ..., "new": ..., "count": 1}]}   a text of manifest.json, replaced where it is exactly this
  {"set": [{"path": ["stages", {"id": "cave"}, "music_like"], "old": ..., "new": ...}]}   (Dec 30 2026) one value of
      manifest.json that isn't a text: the way to it (a key, or the list entry with these values), what it is now and
      what it becomes. An "old" of null adds a value that isn't there yet

SPOILERS: the files in tools/pc/mods/text hold the mods' dialogue.
"""
import hashlib
import io
import json
import os
import zipfile


class TextError(Exception):
    pass


def replace_values(node, edits, done):
    """node with every string that is an edit's old text replaced; done counts them (by the edit's index)"""
    if isinstance(node, dict):
        return {key: replace_values(value, edits, done) for key, value in node.items()}
    if isinstance(node, list):
        return [replace_values(value, edits, done) for value in node]
    if isinstance(node, str) and node in edits:
        index, new = edits[node]
        done[index] += 1
        return new
    return node


def set_value(manifest, change, number):
    """one "set" change, made in manifest"""
    node = manifest
    for step in change["path"][:-1]:
        if isinstance(step, dict):
            found = [e for e in node if isinstance(e, dict) and all(e.get(k) == v for k, v in step.items())] if isinstance(node, list) else []
            if len(found) != 1:
                raise TextError("value number %d: %d list entries fit its path, not 1" % (number, len(found)))
            node = found[0]
        elif isinstance(node, dict) and step in node:
            node = node[step]
        else:
            raise TextError("value number %d: its path isn't in the manifest" % number)
    key = change["path"][-1]
    if not isinstance(node, dict) or node.get(key) != change["old"]:
        raise TextError("value number %d isn't what it was" % number)
    node[key] = change["new"]


def change_manifest(data, changes, strict=True, values=()):
    """manifest.json's bytes with the new texts and values. strict: each old text must be there as often as the change
    says. The values are always strict"""
    edits = {}
    for index, change in enumerate(changes):
        if change["old"] in edits:
            raise TextError("a text is changed twice (number %d)" % (index + 1))
        edits[change["old"]] = (index, change["new"])
    done = [0] * len(changes)
    manifest = replace_values(json.loads(data.decode("utf-8")), edits, done)
    for index, change in enumerate(changes):
        if strict and done[index] != change.get("count", 1):
            raise TextError("text number %d is there %d time(s), not %d" % (index + 1, done[index], change.get("count", 1)))
    for index, change in enumerate(values):
        set_value(manifest, change, index + 1)
    if not any(done) and not values:
        return data
    return (json.dumps(manifest, indent=1, ensure_ascii=False) + "\n").encode("utf-8")


def load(path):
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def package(source, text, out, strict=True):
    """the package `source` with the text file's changes, written to `out`; returns `out`"""
    changes = load(text)
    result = io.BytesIO()
    with zipfile.ZipFile(source) as old, zipfile.ZipFile(result, "w", zipfile.ZIP_DEFLATED, compresslevel=1) as new:
        names = old.namelist()
        top = min((n for n in names if n.split("/")[-1] == "manifest.json"), key=len)[:-len("manifest.json")]
        for item in old.infolist():
            if item.is_dir():
                continue
            data = old.read(item.filename)
            if item.filename == top + "manifest.json":
                data = change_manifest(data, changes.get("manifest", []), strict, changes.get("set", []))
            info = zipfile.ZipInfo(item.filename, (2026, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = item.external_attr
            new.writestr(info, data)
    data = result.getvalue()
    if os.path.isfile(out):
        with open(out, "rb") as f:
            if hashlib.sha256(f.read()).digest() == hashlib.sha256(data).digest():
                return out
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out, "wb") as f:
        f.write(data)
    return out
