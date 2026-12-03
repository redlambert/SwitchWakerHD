"""List every game archive and flag likely light sources (lamps, torches, lanterns, candles).

Reads only. No build, no Pillow. Works on any folder of extracted WWHD files.

    py D:\\SwitchWaking\\SwitchWakerHD\\tools\\switch\\list_objects.py "<folder with the game files>"

Writes object_catalog.html and object_catalog.csv to D:\\SwitchWaking\\WWHD-mods\\object-catalog\\
(or the folder given with --out).
"""
import argparse
import json
import csv
import html
import os
import re
import struct
import sys
import time

# Japanese romaji and English words that point at a light source. Order matters for the
# glossary column only.
LIGHT_WORDS = [
    ("taimatsu", "torch"), ("taimatu", "torch"), ("tmatsu", "torch"),
    ("rousoku", "candle"), ("rosoku", "candle"), ("rousok", "candle"),
    ("shokudai", "candlestick / candle stand"), ("syokudai", "candlestick / candle stand"),
    ("chouchin", "paper lantern"), ("chochin", "paper lantern"), ("tyoutin", "paper lantern"),
    ("tourou", "lantern (often stone)"), ("touro", "lantern (often stone)"), ("toro", "lantern (often stone)"),
    ("bonbori", "paper lamp on a stand"),
    ("kantera", "hand lantern"), ("ranpu", "lamp"), ("ranp", "lamp"),
    ("kagaribi", "brazier / bonfire"), ("kagari", "brazier / bonfire"),
    ("gaitou", "street lamp"), ("gaito", "street lamp"), ("dentou", "electric lamp"),
    ("akari", "light"), ("hikari", "light"), ("honoo", "flame"), ("hono", "flame"),
    ("lamp", "lamp"), ("lantern", "lantern"), ("torch", "torch"), ("candle", "candle"),
    ("light", "light"), ("lght", "light"), ("lit", "light"), ("fire", "fire"), ("flame", "flame"),
    ("brazier", "brazier"), ("glow", "glow"), ("emit", "glow (emissive)"), ("emis", "glow (emissive)"),
]

# Other common shorthand, so the names read in English
OTHER_WORDS = [
    ("furo", "bath"), ("huro", "bath"), ("okioke", "placed tub / bucket"), ("oke", "tub / bucket"), ("baketsu", "bucket"),
    ("tarai", "washtub"), ("ike", "pond"), ("numa", "pond / swamp"), ("funsui", "fountain"), ("izumi", "spring"),
    ("ido", "well"), ("taki", "waterfall"), ("kawa", "river"), ("umi", "sea"), ("kame", "jar"), ("kotubo", "small pot"),
    ("ootubo", "large pot"), ("hachi", "bowl / flowerpot"), ("ueki", "potted plant"), ("kibako", "wooden box"),
    ("sentaku", "laundry"), ("hasigo", "ladder"), ("hashigo", "ladder"), ("nawa", "rope"), ("himo", "string"),
    ("nuno", "cloth"), ("beddo", "bed"), ("kasa", "umbrella"), ("hon", "book"), ("tokei", "clock"), ("kagami", "mirror"),
    ("mon", "gate"), ("yashi", "palm"), ("toudai", "lighthouse"), ("ikada", "raft"), ("ami", "net"), ("sakana", "fish"),
    ("yasai", "vegetable"), ("kudamono", "fruit"), ("sara", "plate"), ("bin", "bottle"), ("roten", "stall"),
    ("komono", "small items / clutter"), ("ki", "tree / wood"),
    ("tsukue", "desk"), ("tukue", "desk"), ("isu", "chair"), ("tana", "shelf"), ("taru", "barrel"),
    ("hako", "box"), ("kanban", "sign"), ("hashira", "pillar"), ("hasira", "pillar"),
    ("kabe", "wall"), ("mado", "window"), ("tobira", "door"), ("door", "door"), ("yane", "roof"),
    ("hata", "flag"), ("tsubo", "pot"), ("tubo", "pot"), ("kago", "basket"), ("hana", "flower"), ("kusa", "grass"), ("ishi", "stone"), ("isi", "stone"), ("iwa", "rock"),
    ("hashi", "bridge"), ("hasi", "bridge"), ("fune", "boat"), ("okimono", "ornament"),
    ("okmono", "ornament / furniture"), ("mono", "thing"), ("ie", "house"), ("mise", "shop"),
    ("sakaba", "bar / tavern"), ("fusha", "windmill"), ("husya", "windmill"), ("kaze", "wind"),
    ("mizu", "water"), ("hei", "fence"), ("saku", "fence"), ("kaidan", "stairs"),
]

STRING_RE = re.compile(rb"[A-Za-z0-9_.\-]{3,48}")
ARCHIVE_EXT = {".glb", ".szs", ".arc", ".sarc", ".bfres", ".sbfres", ".pack", ".rarc", ".bin", ".zs"}


def yaz0_decompress(data, start=0):
    out_size = struct.unpack_from(">I", data, start + 4)[0]
    out = bytearray(out_size)
    src = start + 16
    dst = 0
    n = len(data)
    while dst < out_size and src < n:
        code = data[src]
        src += 1
        for bit in range(7, -1, -1):
            if dst >= out_size or src >= n:
                break
            if code & (1 << bit):
                out[dst] = data[src]
                dst += 1
                src += 1
            else:
                b1 = data[src]
                b2 = data[src + 1]
                src += 2
                dist = ((b1 & 0x0F) << 8 | b2) + 1
                length = b1 >> 4
                if length == 0:
                    length = data[src] + 0x12
                    src += 1
                else:
                    length += 2
                pos = dst - dist
                if dist >= length:
                    out[dst:dst + length] = out[pos:pos + length]
                    dst += length
                else:
                    for _ in range(length):
                        out[dst] = out[pos]
                        dst += 1
                        pos += 1
    return bytes(out)


def unpack_all(data, depth=0):
    """Return the decompressed archive plus any Yaz0 blobs nested inside it."""
    blobs = []
    if data[:4] == b"Yaz0":
        try:
            data = yaz0_decompress(data)
        except Exception:
            return [data]
    blobs.append(data)
    if depth < 2:
        for m in re.finditer(b"Yaz0", data):
            off = m.start()
            if off == 0 or off + 16 > len(data):
                continue
            size = struct.unpack_from(">I", data, off + 4)[0]
            if 0 < size < 64 * 1024 * 1024:
                try:
                    inner = yaz0_decompress(data, off)
                    blobs.extend(unpack_all(inner, depth + 1))
                except Exception:
                    pass
    return blobs


def read_glb(raw, stem, thumbs_dir, max_images=4):
    """Names from a .glb's JSON, plus its first few textures saved as image files."""
    if raw[:4] != b"glTF":
        return [], []
    jlen = struct.unpack_from("<I", raw, 12)[0]
    doc = json.loads(raw[20:20 + jlen].decode("utf-8", "replace"))
    bin_start = 20 + jlen + 8
    names = []
    for key in ("nodes", "meshes", "materials", "images", "textures"):
        for item in doc.get(key, []):
            n = item.get("name") or item.get("uri")
            if n and n not in names and not n.startswith("data:"):
                names.append(n)
    pics = []
    views = doc.get("bufferViews", [])
    for i, img in enumerate(doc.get("images", [])[:max_images]):
        mime = img.get("mimeType", "")
        ext = {"image/png": ".png", "image/jpeg": ".jpg", "image/webp": ".webp"}.get(mime)
        if ext is None or "bufferView" not in img:
            continue
        v = views[img["bufferView"]]
        off = bin_start + v.get("byteOffset", 0)
        data = raw[off:off + v["byteLength"]]
        fn = f"{stem}_{i}{ext}"
        with open(os.path.join(thumbs_dir, fn), "wb") as f:
            f.write(data)
        pics.append(fn)
    return names, pics


def decode(name):
    low = name.lower()
    hits = []
    for word, meaning in LIGHT_WORDS + OTHER_WORDS:
        if len(word) <= 3:
            # Short words only count as whole pieces of the name
            if re.search(r"(^|[^a-z])" + word + r"($|[^a-z])", low):
                hits.append(f"{word} = {meaning}")
        elif word in low:
            hits.append(f"{word} = {meaning}")
    return hits


def light_hits(strings):
    found = []
    for s in strings:
        low = s.lower()
        for word, meaning in LIGHT_WORDS:
            ok = (re.search(r"(^|[^a-z])" + word + r"($|[^a-z0-9])", low) if len(word) <= 3
                  else word in low)
            if ok:
                found.append(f"{s} ({meaning})")
                break
    return found


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("folder")
    ap.add_argument("--out", default=r"D:\SwitchWaking\WWHD-mods\object-catalog")
    args = ap.parse_args()

    os.makedirs(args.out, exist_ok=True)
    thumbs_dir = os.path.join(args.out, "textures")
    os.makedirs(thumbs_dir, exist_ok=True)
    rows = []
    started = time.time()
    files = []
    for root, _, names in os.walk(args.folder):
        for n in names:
            if os.path.splitext(n)[1].lower() in ARCHIVE_EXT:
                files.append(os.path.join(root, n))
    print(f"{len(files)} archive files to read")

    for i, path in enumerate(sorted(files), 1):
        if i % 50 == 0:
            print(f"  {i}/{len(files)}  {time.time() - started:.0f}s")
        try:
            with open(path, "rb") as f:
                raw = f.read()
        except OSError:
            continue
        stem = os.path.splitext(os.path.basename(path))[0]
        strings = []
        pics = []
        seen = set()
        if raw[:4] == b"glTF":
            try:
                strings, pics = read_glb(raw, stem, thumbs_dir)
            except Exception as e:
                strings = [f"(could not read: {e})"]
        for blob in ([] if raw[:4] == b"glTF" else unpack_all(raw)):
            for m in STRING_RE.finditer(blob):
                s = m.group().decode("ascii")
                if s not in seen and not s.isdigit():
                    seen.add(s)
                    strings.append(s)
        rows.append({
            "pics": pics,
            "archive": stem,
            "path": os.path.relpath(path, args.folder),
            "kb": len(raw) // 1024,
            "name_decoded": "; ".join(decode(stem)),
            "light": light_hits([stem] + strings),
            "names": strings[:80],
        })

    rows.sort(key=lambda r: (-len(r["light"]), r["archive"].lower()))

    csv_path = os.path.join(args.out, "object_catalog.csv")
    with open(csv_path, "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["archive", "path", "KB", "name decoded", "light source hits", "names inside"])
        for r in rows:
            w.writerow([r["archive"], r["path"], r["kb"], r["name_decoded"],
                        " | ".join(r["light"]), " ".join(r["names"])])

    html_path = os.path.join(args.out, "object_catalog.html")
    lit = sum(1 for r in rows if r["light"])
    with open(html_path, "w", encoding="utf-8") as f:
        f.write("<!DOCTYPE html><meta charset=utf-8><title>WWHD object catalog</title><style>"
                "body{font:14px system-ui;margin:16px;background:#111;color:#ddd}"
                "input{width:100%;padding:8px;font-size:15px;margin-bottom:10px}"
                "table{border-collapse:collapse;width:100%}td,th{border-bottom:1px solid #333;"
                "padding:5px;vertical-align:top;text-align:left}tr.lit td:first-child{color:#ffcc55;"
                "font-weight:bold}.n{color:#888;font-size:12px}</style>")
        f.write(f"<h2>WWHD object catalog</h2><p>{len(rows)} archives, {lit} with light source "
                f"names (gold, listed first). Type to filter by any name or English word.</p>"
                "<input id=q placeholder='filter: lamp, torch, Windfall, okmono...'>"
                "<table><tr><th>Archive</th><th>What the name means</th><th>Light source hits</th><th>Textures</th>"
                "<th>Names inside (models, textures, materials)</th></tr>")
        for r in rows:
            cls = " class=lit" if r["light"] else ""
            f.write(f"<tr{cls}><td>{html.escape(r['archive'])}<div class=n>"
                    f"{html.escape(r['path'])}, {r['kb']} KB</div></td>"
                    f"<td>{html.escape(r['name_decoded'])}</td>"
                    f"<td>{html.escape(' | '.join(r['light']))}</td>"
                    "<td>" + "".join(f"<img loading=lazy src='textures/{html.escape(p)}'>"
                                     for p in r["pics"]) + "</td>"
                    f"<td class=n>{html.escape(' '.join(r['names']))}</td></tr>")
        f.write("</table><script>q.oninput=()=>{const t=q.value.toLowerCase();"
                "for(const r of document.querySelectorAll('tr')){if(!r.querySelector('td'))continue;"
                "r.style.display=r.textContent.toLowerCase().includes(t)?'':'none'}}</script>")

    print(f"Done in {time.time() - started:.0f}s: {lit} of {len(rows)} archives look like light sources")
    print(html_path)
    print(csv_path)


if __name__ == "__main__":
    sys.exit(main())
