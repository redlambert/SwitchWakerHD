#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""kit_models.py: the recipe and identity must match the game's (story_kit_models_meta.cpp) byte for byte, or the
console doesn't find the models built for it. The expected identity was printed by the runtime's own
story_kit_models::recipe and identity for this model and a file holding b"hello glb bytes"."""
import hashlib
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kit_models  # noqa: E402

MODEL = {"id": "pfigure0", "kind": "kit", "source": "assets/props/pfigure0.glb", "kit": {"stage": "Pfigure", "room": 0}}


class Identity(unittest.TestCase):
    def test_recipe_text(self):
        self.assertEqual(kit_models.recipe_text(MODEL, MODEL["source"]),
                         '{"kit_model_format": 1, "id": "pfigure0", "glb": "assets/props/pfigure0.glb", '
                         '"kit": {"stage": "Pfigure", "room": 0}}\n')

    def test_identity_matches_the_runtime(self):
        digest = hashlib.sha256(b"hello glb bytes").hexdigest()
        recipe = kit_models.recipe_text(MODEL, MODEL["source"])
        self.assertEqual(kit_models.identity("link-appearance", "pfigure0", recipe + digest), "gkfb9043bed623f90bcaa0a6d185eac")

    def test_optional_fields(self):
        model = dict(MODEL, material="m_b", materials={"z": "k2", "a": "k1"})
        self.assertTrue(kit_models.recipe_text(model, "/x.glb", True).endswith(
            ', "material": "m_b", "materials": {"a": "k1", "z": "k2"}, "far": true}\n'))

    def test_quote(self):
        self.assertEqual(kit_models.quote('a"b\\c\n'), '"a\\"b\\\\c\\u000a"')


if __name__ == "__main__":
    unittest.main()
