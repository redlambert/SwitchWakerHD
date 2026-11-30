// SPDX-License-Identifier: MPL-2.0
// SwitchWakerHD (this fork): the dyer's own colours (dyer_look.h).
//
// dyer_look.bin (tools/story_mods/dyer_look.py): "DYE1", version, count; per texture its name (32 bytes), width,
// height, GX2 format, image size, mip size (little-endian u32), the FNV-1a 64 hash of the game's own image bytes,
// then the recoloured image and mip bytes. A texture is found once, by a scan of MEM2 on a worker thread: an FTEX
// object of that size and format whose image bytes have that hash. Its pointers are then swapped on the game
// thread: the copy outdoors, the game's own bytes elsewhere. A pointer that is neither (a save state of another
// session) is taken as the game's own when its bytes have the hash, else the texture is looked for again.
#include <atomic>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#include "../platform/host.h"
#include "../runtime.h"
#include "dyer_look.h"
#include "mods.h"

namespace dyer_look {
namespace {

struct Tex {
    std::string name;
    uint32_t width = 0, height = 0, format = 0, image_size = 0, mip_size = 0;
    uint64_t hash = 0;
    std::vector<uint8_t> image, mip;  // the dyer's bytes
    uint32_t ftex = 0;                // the texture in memory (0: not found)
    uint32_t game_img = 0, game_mip = 0;
    uint32_t copy_img = 0, copy_mip = 0;
    bool worn = false;
};

std::vector<Tex> g_tex;
std::atomic<int> g_scan{0};  // 0 to do, 1 running, 2 done
int g_tries = 0;
unsigned g_frames = 0, g_wait = 0;
constexpr int kMaxTries = 6;
constexpr unsigned kRetryFrames = 600;  // 10 seconds between scans while a texture is missing

uint32_t be32(uint32_t ea) {
    const uint8_t* p = mem::ptr(ea);
    return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}
void st_be32(uint32_t ea, uint32_t v) {
    uint8_t* p = mem::ptr(ea);
    p[0] = uint8_t(v >> 24), p[1] = uint8_t(v >> 16), p[2] = uint8_t(v >> 8), p[3] = uint8_t(v);
}
uint64_t fnv1a64(const uint8_t* p, size_t n) {
    uint64_t h = 0xCBF29CE484222325ull;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 0x100000001B3ull;
    return h;
}
bool in_mem2(uint32_t a, uint32_t n) { return a >= mem::kMem2Start && n <= mem::kMem2End - a; }

uint32_t rd32(const std::vector<uint8_t>& b, size_t at) {
    return uint32_t(b[at]) | uint32_t(b[at + 1]) << 8 | uint32_t(b[at + 2]) << 16 | uint32_t(b[at + 3]) << 24;
}

bool load() {
    const std::string path = host::config_dir() + "/dyer_look.bin";
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        LOG("[dyer] %s not found: the dyer keeps the bar worker's colours", path.c_str());
        return false;
    }
    const std::vector<uint8_t> b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (b.size() < 12 || memcmp(b.data(), "DYE1", 4) || rd32(b, 4) != 1) {
        LOG("[dyer] %s is not a dyer_look.bin of this version: not used", path.c_str());
        return false;
    }
    const uint32_t count = rd32(b, 8);
    size_t at = 12;
    for (uint32_t i = 0; i < count && i < 8; i++) {
        if (at + 60 > b.size()) return g_tex.clear(), false;
        Tex t;
        t.name.assign(reinterpret_cast<const char*>(&b[at]), strnlen(reinterpret_cast<const char*>(&b[at]), 32));
        t.width = rd32(b, at + 32), t.height = rd32(b, at + 36), t.format = rd32(b, at + 40);
        t.image_size = rd32(b, at + 44), t.mip_size = rd32(b, at + 48);
        t.hash = uint64_t(rd32(b, at + 52)) | uint64_t(rd32(b, at + 56)) << 32;
        at += 60;
        if (!t.image_size || t.image_size > (16u << 20) || t.mip_size > (16u << 20) ||
            at + t.image_size + t.mip_size > b.size()) {
            LOG("[dyer] %s is damaged: not used", path.c_str());
            g_tex.clear();
            return false;
        }
        t.image.assign(b.begin() + at, b.begin() + at + t.image_size);
        at += t.image_size;
        t.mip.assign(b.begin() + at, b.begin() + at + t.mip_size);
        at += t.mip_size;
        g_tex.push_back(std::move(t));
    }
    LOG("[dyer] %s: %zu texture(s) to recolour outdoors", path.c_str(), g_tex.size());
    return !g_tex.empty();
}

// the FTEX object at `ftex` is this texture's kind ("FTEX", then the GX2Surface: +4 width, +8 height, +0x14
// format, +0x20 image size, +0x24 image, +0x28 mip size, +0x2C mips, +0x38 alignment; big-endian)
bool shape_ok(const Tex& t, uint32_t ftex) {
    if (!in_mem2(ftex, 0xC0) || memcmp(mem::ptr(ftex), "FTEX", 4)) return false;
    const uint32_t gx = ftex + 4;
    return be32(gx + 4) == t.width && be32(gx + 8) == t.height && be32(gx + 0x14) == t.format &&
           be32(gx + 0x20) == t.image_size && be32(gx + 0x28) == t.mip_size;
}
bool game_bytes(const Tex& t, uint32_t img) {
    return in_mem2(img, t.image_size) && fnv1a64(mem::ptr(img), t.image_size) == t.hash;
}

void scan() {  // worker thread: reads guest memory only; writes each Tex's find, published by g_scan
    const uint8_t* base = mem::ptr(mem::kMem2Start);
    const uint8_t* const end = base + (mem::kMem2End - mem::kMem2Start) - 0xC0;
    for (const uint8_t* p = base; p < end; p += 4) {  // (FTEX objects are 4-byte aligned)
        if (p[0] != 'F' || p[1] != 'T' || p[2] != 'E' || p[3] != 'X') continue;
        const uint32_t ftex = mem::guest(p);
        for (Tex& t : g_tex) {
            if (t.ftex || !shape_ok(t, ftex)) continue;
            const uint32_t img = be32(ftex + 4 + 0x24), mip = be32(ftex + 4 + 0x2C);
            if (!game_bytes(t, img) || (t.mip_size && !in_mem2(mip, t.mip_size))) continue;
            t.game_img = img, t.game_mip = mip, t.ftex = ftex;
            break;
        }
    }
    g_scan.store(2, std::memory_order_release);
}

void wear(Tex& t) {
    if (!t.copy_img) {
        const uint32_t align = std::max<uint32_t>(be32(t.ftex + 4 + 0x38), 0x100);
        t.copy_img = mem::host_alloc(t.image_size, align);
        memcpy(mem::ptr(t.copy_img), t.image.data(), t.image_size);
        if (t.mip_size) {
            t.copy_mip = mem::host_alloc(t.mip_size, align);
            memcpy(mem::ptr(t.copy_mip), t.mip.data(), t.mip_size);
        }
    }
    st_be32(t.ftex + 4 + 0x24, t.copy_img);
    if (t.mip_size) st_be32(t.ftex + 4 + 0x2C, t.copy_mip);
    t.worn = true;
}
void put_back(Tex& t) {
    st_be32(t.ftex + 4 + 0x24, t.game_img);
    if (t.mip_size) st_be32(t.ftex + 4 + 0x2C, t.game_mip);
    t.worn = false;
}

// still the texture found, pointing at the game's bytes or our copy (a save state may have changed either)
bool still_there(Tex& t) {
    if (!shape_ok(t, t.ftex)) return false;
    const uint32_t img = be32(t.ftex + 4 + 0x24);
    if (img == t.game_img) return t.worn = false, true;
    if (t.copy_img && img == t.copy_img) return t.worn = true, true;
    if (game_bytes(t, img)) {  // (a save state of another session: the game's bytes elsewhere)
        t.game_img = img, t.game_mip = be32(t.ftex + 4 + 0x2C), t.worn = false;
        return true;
    }
    return false;
}

}  // namespace

void service() {
    static int state = -1;  // -1 to load, 0 off, 1 on
    static bool gave_up = false;  // a texture never found: the ones found still switch
    if (state < 0) state = load() ? 1 : 0;
    if (state == 0 || ++g_frames % 10) return;
    if (g_scan.load(std::memory_order_acquire) == 1) return;  // (the worker is writing the finds)
    const bool outdoors = mods::current_stage() == "sea";
    // the textures found are switched; a moved one is looked for again
    bool missing = false;
    for (Tex& t : g_tex) {
        if (t.ftex && !still_there(t)) {
            LOG("[dyer] %s moved or changed: looked for again", t.name.c_str());
            t.ftex = 0, t.worn = false;
            gave_up = false, g_tries = 0;
        }
        if (!t.ftex) {
            missing = true;
            continue;
        }
        if (outdoors && !t.worn) {
            wear(t);
            LOG("[dyer] %s: the dyer's colours (outdoors)", t.name.c_str());
        } else if (!outdoors && t.worn) {
            put_back(t);
            LOG("[dyer] %s: the game's own colours (stage %s)", t.name.c_str(), mods::current_stage().c_str());
        }
    }
    // a missing texture is looked for once Link is outdoors (the game data is up), every 10 seconds, 6 times
    if (!missing || gave_up || !outdoors || g_wait > g_frames) return;
    if (g_tries >= kMaxTries) {
        for (const Tex& t : g_tex)
            if (!t.ftex) LOG("[dyer] %s not found after %d looks: it keeps the game's colours", t.name.c_str(), g_tries);
        gave_up = true;
        return;
    }
    g_tries++;
    g_wait = g_frames + kRetryFrames;
    g_scan.store(1, std::memory_order_relaxed);
    std::thread(scan).detach();
}

}  // namespace dyer_look
