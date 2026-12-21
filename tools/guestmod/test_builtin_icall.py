#!/usr/bin/env python3
"""(this fork) A mod built into the Switch NRO calls one of its functions through a pointer, twice at the same place, with the
module's symbols renamed as tools/switch/guest_mods.py does and the host's call-site cache as in runtime/src/core.cpp.
Needs a C compiler for PowerPC (clang) and one for this computer; no game data."""
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(ROOT / "tools" / "switch"))
import build_guest_mod  # noqa: E402
import guest_mods  # noqa: E402

CC = os.environ.get("CC") or shutil.which("clang")
MOD = r'''
#include "wwhd_guest.h"
static volatile int total;
static __attribute__((noinline)) void add_one(void) { total += 1; }
static __attribute__((noinline)) void add_ten(void) { total += 10; }
static void (*volatile table[4])(void) = {add_one, add_ten, add_one, add_ten};
WWHD_HOOK(0x02000000, step, (void)) { for (int i = 0; i < 4; i++) table[i](); wwhd_log_int("total", total); }
'''
HOST = r'''
#include "wwhd_guest_abi.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
int g_ppc_trace; uint8_t* g_mod_hook_flags; static int total = -1;
static const WWHDGuestModuleV1* module;
static PpcFunc lookup(uint32_t a) {
    for (uint32_t i = 0; i < module->func_count; i++) if (module->funcs[i].addr == a) return module->funcs[i].fn;
    fprintf(stderr, "no function at %08X\n", a); exit(3);
}
void ppc_dispatch(Cpu* c) { lookup(c->pc)(c); }
void ppc_icall_miss(Cpu* c, uint64_t* slot) {
    PpcFunc f = lookup(c->pc);
    slot[1] = slot[0]; slot[0] = (uint64_t)c->pc << 32 | (uint32_t)(int32_t)((intptr_t)f - (intptr_t)&ppc_dispatch);
    f(c);
}
PpcFunc ppc_ijump_resolve(Cpu* c, uint64_t* slot) { (void)slot; return lookup(c->pc); }
static void log_int(Cpu* c) { total = (int)c->r[4]; }
static PpcFunc service(const char* name) { return strcmp(name, "wwhd_log_int") ? 0 : log_int; }
static void preempt(Cpu* c) { (void)c; }
extern const WWHDGuestModuleV1* wwhd_guest_builtin_test(const WWHDGuestHostV1*);
int main(void) {
    static WWHDGuestHostV1 host; static Cpu cpu;
    host.size = sizeof host; host.abi_version = WWHD_GUEST_ABI_VERSION; host.dispatch = ppc_dispatch;
    host.service = service; host.preempt = preempt;
    if (!(module = wwhd_guest_builtin_test(&host))) return 4;
    mmap(ppc_ptr(0x20000000), 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    mmap(ppc_ptr(module->mem_base), 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    memcpy(ppc_ptr(module->mem_base), module->image, module->image_size);
    cpu.r[1] = 0x20008000;
    module->hooks[0].fn(&cpu);
    printf("%d\n", total);
    return total == 22 ? 0 : 5;
}
'''


@unittest.skipUnless(CC and sys.platform.startswith("linux"), "needs clang on Linux")
class Icall(unittest.TestCase):
    def test_a_call_site_used_again_reaches_the_same_function(self):
        with tempfile.TemporaryDirectory() as d:
            d = Path(d)
            (d / "mod.c").write_text(MOD)
            flags = ["--target=powerpc-unknown-eabi", "-mcpu=750", "-O2", "-ffreestanding", "-fno-builtin", "-nostdlib",
                     "-fno-jump-tables", "-fno-inline", "-fno-unroll-loops", "-msoft-float", "-I", str(ROOT / "runtime/guest/include")]
            subprocess.run([CC, *flags, "-c", str(d / "mod.c"), "-o", str(d / "mod.o")], check=True)
            source = build_guest_mod.translator_for((d / "mod.o").read_bytes(), 0x7F000000).emit("test")
            self.assertIn("PPC_ICALL(c, t)", source.split("static const uint8_t k_image")[0].split("static void mf_")[-1] + source)
            renames = "".join("#define %s gm_test_%s\n" % (s, s) for s in guest_mods.MODULE_SYMBOLS)
            (d / "builtin.c").write_text(renames + "#define wwhd_guest_module_v1 wwhd_guest_builtin_test\n" + source)
            (d / "host.c").write_text(HOST)
            include = ["-I", str(ROOT / "runtime/include")]
            subprocess.run([CC, "-std=gnu11", "-O1", "-w", *include, str(d / "builtin.c"), str(d / "host.c"), "-lm",
                            "-Wl,--unresolved-symbols=ignore-all", "-o", str(d / "run")], check=True)
            r = subprocess.run([str(d / "run")], capture_output=True, text=True)
            self.assertEqual((r.returncode, r.stdout.strip()), (0, "22"), r.stderr)


if __name__ == "__main__":
    unittest.main()
