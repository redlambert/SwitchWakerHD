# SPDX-License-Identifier: MPL-2.0
"""export_liquids.py on synthetic data: how game names split into words, which kind a material gets, and that each
picture is saved once with every material and archive that uses it"""
import os
import struct
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import export_liquids as el  # noqa: E402


class Words(unittest.TestCase):
    def test_split(self):
        self.assertEqual(el.words("SC_01_mizu_v_x"), ["sc", "mizu", "v", "x"])
        self.assertEqual(el.words("Txa_test_nagare_j"), ["txa", "test", "nagare", "j"])
        self.assertEqual(el.words("lavaFlow02"), ["lava", "flow"])
        self.assertEqual(el.words(""), [])


class Kinds(unittest.TestCase):
    def test_names_the_game_uses(self):
        self.assertEqual(el.kind_of(["SC_01_mizu", "test_mizu_uzu_c"]), "water")
        self.assertEqual(el.kind_of(["SC_01_umi_v_x", "Txa_umi_kiwa_01"]), "water")
        self.assertEqual(el.kind_of(["SC_Water_HS_v_x", "Txa_test_nagare_j"]), "water")
        self.assertEqual(el.kind_of(["lambert3", "Txa_yogan_a"]), "lava")
        self.assertEqual(el.kind_of(["dokunuma"]), "poison")  # the run-together names are listed too
        self.assertIsNone(el.kind_of(["dokuro"]))  # skull: not a word of the list
        self.assertEqual(el.kind_of(["doku_numa_v"]), "poison")
        self.assertEqual(el.kind_of(["M_Doro_01"]), "poison")

    def test_whole_words_only(self):
        self.assertIsNone(el.kind_of(["lumi_v", "Txa_kumite"]))
        self.assertIsNone(el.kind_of(["lambert84_v_v", "m_kabe33"]))

    def test_moving_only_without_a_word(self):
        self.assertEqual(el.kind_of(["lambert114_v_x", "cloud01"], animated=True), "moving")
        self.assertEqual(el.kind_of(["SC_01_mizu"], animated=True), "water")
        self.assertIsNone(el.kind_of(["lambert114_v_x"], animated=False))

    def test_first_kind_wins(self):
        self.assertEqual(el.kind_of(["yogan_mizu"]), "water")


class Saving(unittest.TestCase):
    def test_once_per_picture(self):
        calls = []

        def picture():
            calls.append(1)
            return 2, 1, bytes([255, 0, 0, 255, 0, 0, 255, 255])

        with tempfile.TemporaryDirectory() as out:
            s = el.Saved(out)
            s.add("water", "Txa_umi_kiwa_01", (64, 1), "sea_Room11", "SC_01_umi_v_x", True, picture)
            s.add("water", "Txa_umi_kiwa_01", (64, 1), "sea_Room44", "SC_01_mizu_v_x", False, picture)
            s.add("water", "Txa_umi_kiwa_01", (64, 2), "sea_Room20", "SC_00_umi", False, picture)  # other pixels
            self.assertEqual(len(calls), 2)
            rows = s.rows()
            self.assertEqual([r["file"] for r in rows],
                             [os.path.join("water", "Txa_umi_kiwa_01.png"), os.path.join("water", "Txa_umi_kiwa_01__2.png")])
            self.assertEqual(rows[0]["archives"], ["sea_Room11", "sea_Room44"])
            self.assertEqual(rows[0]["materials"], ["SC_01_umi_v_x", "SC_01_mizu_v_x"])
            self.assertTrue(rows[0]["animated"])
            with open(os.path.join(out, rows[0]["file"]), "rb") as h:
                self.assertEqual(h.read(8), b"\x89PNG\r\n\x1a\n")

    def test_order_by_kind(self):
        pic = lambda: (1, 1, bytes(4))  # noqa: E731
        with tempfile.TemporaryDirectory() as out:
            s = el.Saved(out)
            s.add("moving", "a", (1, 1), "x", "m", True, pic)
            s.add("lava", "b", (1, 2), "x", "m", False, pic)
            s.add("water", "c", (1, 3), "x", "m", False, pic)
            self.assertEqual([r["kind"] for r in s.rows()], ["water", "lava", "moving"])


class FakeMaterial:
    """the parts of a BFRES material shader_params reads: records at 0x100, names, data at 0x400"""

    def __init__(self, params):
        self.b = bytearray(0x600)
        self.names = []
        data = 0
        struct.pack_into(">H", self.b, 0x16, 0x100)
        for i, (name, values) in enumerate(params):
            rec = 0x100 + 20 * i
            self.b[rec] = 0xC + len(values) - 1
            self.b[rec + 1] = 4 * len(values)
            struct.pack_into(">H", self.b, rec + 2, data)
            struct.pack_into(">%df" % len(values), self.b, 0x400 + data, *values)
            data += 4 * len(values)
            self.names.append((name, rec))

    def rel(self, o):
        return {0x34: 0x100, 0x38: 0x200, 0x3C: 0x400}.get(o, 0)

    def u16(self, o):
        return struct.unpack_from(">H", self.b, o)[0]

    def dict(self, o):
        return self.names


class Colours(unittest.TestCase):
    def test_params_and_hex(self):
        m = FakeMaterial([("mat_color0", [0.0, 0.5, 1.0, 1.0]), ("konst0", [0.2, 0.4, 0.6]), ("scale", [2.0])])
        params = el.shader_params(m, 0)
        self.assertEqual([n for n, _ in params], ["mat_color0", "konst0", "scale"])
        self.assertAlmostEqual(params[1][1][2], 0.6, places=5)
        self.assertEqual(el.colour_hex(params[0][1]), "#0080FF")
        self.assertEqual(el.colour_hex([0.0, 0.0, 0.0, 0.5]), "#00000080")
        self.assertIsNone(el.colour_hex([2.0, 0.0, 0.0]))
        self.assertIsNone(el.colour_hex([0.5]))
        text = el.describe_params(params)
        self.assertIn("mat_color0=0.000,0.500,1.000,1.000 (#0080FF)", text)
        self.assertIn("scale=2.000", text)
        self.assertNotIn("scale=2.000 (", text)


class Walking(unittest.TestCase):
    def test_finds_loose_archives_once(self):
        with tempfile.TemporaryDirectory() as game:
            stage = os.path.join(game, "content", "Common", "Stage")
            obj = os.path.join(game, "content", "Common", "Object")
            os.makedirs(stage)
            os.makedirs(obj)
            for folder, name in ((stage, "sea_Room11.szs"), (obj, "Okmono.szs"), (obj, "sea_Room11.sarc"), (obj, "notes.txt")):
                with open(os.path.join(folder, name), "wb") as h:
                    h.write(b"Yaz0")
            names = [n for n, _, _ in el.archives(game)]
            self.assertEqual(sorted(names), ["Okmono", "sea_Room11"])

    def test_no_content(self):
        with tempfile.TemporaryDirectory() as game:
            with self.assertRaises(SystemExit):
                list(el.archives(game))


if __name__ == "__main__":
    unittest.main()
