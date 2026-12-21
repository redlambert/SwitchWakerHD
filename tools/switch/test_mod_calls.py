#!/usr/bin/env python3
"""(this fork) What the recompiler assumes around guest mods that call or replace game functions
(WWHD_RECOMP_MOD_CALLS, singleflow.py). Synthetic code only: no game data."""
import os
import sys
import tempfile
import unittest
from types import SimpleNamespace

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "recomp"))
import builds  # noqa: E402
import fork_passes  # noqa: E402
import singleflow  # noqa: E402

CALLER, CALLEE = 0x02EEEE00, 0x02EEEE10  # (not addresses the runtime names: those are open already)
F1 = 3 << 2  # both halves of f1
F31 = 3 << 62


def words():
    bl = (18 << 26) | ((CALLEE - (CALLER + 8)) & 0x3FFFFFC) | 1
    return {
        CALLER: 0xC0230000,       # lfs f1, 0(r3)
        CALLER + 4: 0xC3E30004,   # lfs f31, 4(r3)
        CALLER + 8: bl,
        CALLER + 12: 0x4E800020,  # blr
        CALLEE: 0xEC21082A,       # fadds f1, f1, f1
        CALLEE + 4: 0x4E800020,   # blr
    }


def solve(called=(), replaced=()):
    code = words()
    ends = {CALLER: CALLEE, CALLEE: CALLEE + 8}
    program = SimpleNamespace(word=code.__getitem__, import_calls=set(), undef_calls=set(), jump_tables={},
                              addr_taken=set(), entry=0)
    rc = SimpleNamespace(p=program, hooks=set(), sites=set(), entries=set(ends), sorted_entries=sorted(ends),
                         func_end=ends.__getitem__, saved_clobbers=set(), build_code=lambda a: a,
                         mod_called=frozenset(called), mod_replaced=frozenset(replaced))
    return singleflow.Solver(rc).solve()


class SinglePrecision(unittest.TestCase):
    def after_call(self, solver):
        return solver.states(CALLER)[3]

    def test_without_mods_the_game_code_is_trusted(self):
        s = solve()
        self.assertEqual(s.entry[CALLEE] & F1, F1)
        self.assertEqual(self.after_call(s) & (F1 | F31), F1 | F31)

    def test_a_function_a_mod_calls_starts_with_nothing_known(self):
        s = solve(called=[CALLEE])
        self.assertEqual(s.entry[CALLEE], 0)
        self.assertEqual(self.after_call(s) & F31, F31)

    def test_a_replaced_function_returns_only_the_calling_convention(self):
        s = solve(called=[CALLEE], replaced=[CALLEE])
        self.assertEqual(self.after_call(s) & F1, 0)
        self.assertEqual(self.after_call(s) & F31, F31)


class List(unittest.TestCase):
    def read(self, text, checked):
        c = fork_passes.ForkPasses()
        c.build = builds.canonical_build()
        c.mod_checked = set(checked)
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "mod-calls.txt")
            with open(path, "w") as f:
                f.write(text)
            c.fork_mod_calls(path)
        return c

    def test_calls_and_replacements(self):
        c = self.read("# note\n02EEEE10 replace  # a, b\n02EEEE00  # a\n", [CALLEE])
        self.assertEqual(c.mod_called, {CALLER, CALLEE})
        self.assertEqual(c.mod_replaced, {CALLEE})

    def test_a_replacement_without_the_check_stops_the_build(self):
        with self.assertRaises(SystemExit):
            self.read("02EEEE10 replace\n", [])


if __name__ == "__main__":
    unittest.main()
