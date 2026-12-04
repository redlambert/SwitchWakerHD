// SPDX-License-Identifier: MPL-2.0
// SwitchWakerHD (this fork): the dyer's own colours (dyer_look.h).
//
// dyer_look.bin (tools/story_mods/dyer_look.py): "DYE1", version, count; per texture its name (32 bytes), width,
// height, GX2 format, image size, mip size (little-endian u32), the FNV-1a 64 hash of the game's own image bytes,
// (version 2) how many levels to draw (0: all; dyer_look.py sets it when a smaller level kept average colours),
// then the recoloured image and mip bytes.
//
// A texture is found through the game's own records, never by searching memory (a search of all of MEM2 crashed on
// the Switch: a page of it could not be read). The resource control (*101F4F28) keeps the loaded object archives
// in a pool of 128 nodes (+0x28, 0x20 each, the dRes_info_c at node+0x18; as dsweep.cpp and
// story_native_people_model_graph.cpp read it): its name at +0x1C, the archive at +0x5C, whose +0x14 is the
// archive's BFRES in memory (Wii U BFRES version 3, big-endian). The BFRES's texture index group (relative offset at
// +0x24, count at +0x52; entries of 16 bytes after the group's 8-byte head and its root entry, name and data as
// relative offsets at +8 and +0xC) gives each texture's FTEX by name. Every address is checked to lie in MEM2
// before it is read.
//
// Every 10 frames the texture is looked up again (a few dozen reads): the archive can be released and loaded again
// elsewhere, and nothing is written to an archive that is gone. The FTEX's pointers are swapped on the game thread:
// the copy outdoors, the game's own bytes elsewhere. A pointer that is neither (a save state of another session) is
// taken as the game's own when its bytes have the hash, else the FTEX's own data offsets (+0xB0, +0xB4) are tried.
#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "../platform/host.h"
#include "../runtime.h"
#include "dyer_look.h"
#include "guest_addr.h"
#include "mods.h"

namespace dyer_look {
namespace {

constexpr const char* kArchive = "Uw";  // the bar worker's archive (the dyer is a copy of her)

struct Tex {
    std::string name;
    uint32_t width = 0, height = 0, format = 0, image_size = 0, mip_size = 0;
    uint64_t hash = 0;
    std::vector<uint8_t> image, mip;  // the dyer's bytes
    uint32_t ftex = 0;                // the texture in memory (0: not found)
    uint32_t game_img = 0, game_mip = 0;
    uint32_t copy_img = 0, copy_mip = 0;  // host memory, made once and kept (host_alloc is never freed)
    uint32_t game_word5 = 0;              // the texture's own SQ_TEX_RESOURCE_WORD5 (its LAST_LEVEL), put back with it
    uint32_t draw_levels = 0;             // levels drawn while worn (0: all of them)
    bool worn = false;
    int said = -1;  // the last state logged (0 not in the archive, 1 found, 2 bytes not the game's), to log changes once
};

std::vector<Tex> g_tex;
unsigned g_frames = 0;

bool in_mem2(uint32_t a, uint32_t n) { return a >= mem::kMem2Start && a < mem::kMem2End && n <= mem::kMem2End - a; }
uint32_t be32(uint32_t ea) {
    const uint8_t* p = mem::ptr(ea);
    return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}
uint16_t be16(uint32_t ea) {
    const uint8_t* p = mem::ptr(ea);
    return uint16_t(p[0] << 8 | p[1]);
}
void st_be32(uint32_t ea, uint32_t v) {
    uint8_t* p = mem::ptr(ea);
    p[0] = uint8_t(v >> 24), p[1] = uint8_t(v >> 16), p[2] = uint8_t(v >> 8), p[3] = uint8_t(v);
}
// a pointer word (0 when the word itself is outside MEM2)
uint32_t word(uint32_t ea) { return in_mem2(ea, 4) ? be32(ea) : 0; }
// a self-relative offset field: the address it points at (0: none or outside MEM2)
uint32_t rel(uint32_t at) {
    if (!in_mem2(at, 4)) return 0;
    const uint32_t v = be32(at);
    if (!v) return 0;
    const uint32_t to = at + v;
    return in_mem2(to, 4) ? to : 0;
}
bool text_is(uint32_t ea, const std::string& s) {
    if (!in_mem2(ea, uint32_t(s.size()) + 1)) return false;
    return !memcmp(mem::ptr(ea), s.data(), s.size()) && mem::ptr(ea)[s.size()] == 0;
}
uint64_t fnv1a64(const uint8_t* p, size_t n) {
    uint64_t h = 0xCBF29CE484222325ull;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 0x100000001B3ull;
    return h;
}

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
    const uint32_t version = b.size() >= 12 ? rd32(b, 4) : 0;
    if (b.size() < 12 || memcmp(b.data(), "DYE1", 4) || (version != 1 && version != 2)) {
        LOG("[dyer] %s is not a dyer_look.bin of this version: not used", path.c_str());
        return false;
    }
    const uint32_t count = rd32(b, 8);
    size_t at = 12;
    for (uint32_t i = 0; i < count && i < 8; i++) {
        const size_t head = version >= 2 ? 64 : 60;
        if (at + head > b.size()) return g_tex.clear(), false;
        Tex t;
        t.name.assign(reinterpret_cast<const char*>(&b[at]), strnlen(reinterpret_cast<const char*>(&b[at]), 32));
        t.width = rd32(b, at + 32), t.height = rd32(b, at + 36), t.format = rd32(b, at + 40);
        t.image_size = rd32(b, at + 44), t.mip_size = rd32(b, at + 48);
        t.hash = uint64_t(rd32(b, at + 52)) | uint64_t(rd32(b, at + 56)) << 32;
        t.draw_levels = version >= 2 ? rd32(b, at + 60) : 0;
        at += head;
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
    LOG("[dyer] %s: %zu texture(s) to recolour outdoors, found through the %s archive when it is loaded", path.c_str(),
        g_tex.size(), kArchive);
    return !g_tex.empty();
}

// ---------------------------------------------------------------- the game's records
// the BFRES of the loaded object archive `name` (0: not loaded)
uint32_t archive_bfres(const char* name) {
    const uint32_t control = word(GD(0x101F4F28));
    if (!in_mem2(control, 0x28 + 128 * 0x20)) return 0;
    for (unsigned i = 0; i < 128; ++i) {
        const uint32_t info = word(control + 0x28 + i * 0x20 + 0x18);
        if (!in_mem2(info, 0x8C) || !text_is(info + 0x1C, name)) continue;
        const uint32_t archive = word(info + 0x5C);
        const uint32_t fres = in_mem2(archive, 0x18) ? word(archive + 0x14) : 0;
        if (in_mem2(fres, 0x60) && !memcmp(mem::ptr(fres), "FRES", 4)) return fres;
    }
    return 0;
}
// the FTEX named `name` in a BFRES (0: none)
uint32_t bfres_texture(uint32_t fres, const std::string& name) {
    const uint32_t group = rel(fres + 0x24);
    const uint32_t count = be16(fres + 0x52);
    if (!group || !in_mem2(group, 8 + (count + 1) * 16) || count > 1024) return 0;
    for (uint32_t j = 1; j <= count; ++j) {
        const uint32_t entry = group + 8 + j * 16;
        if (!text_is(rel(entry + 8), name)) continue;
        const uint32_t ftex = rel(entry + 0xC);
        return in_mem2(ftex, 0xC0) && !memcmp(mem::ptr(ftex), "FTEX", 4) ? ftex : 0;
    }
    return 0;
}

// the FTEX is this texture's kind (its GX2Surface at +4: +4 width, +8 height, +0x14 format, +0x20 image size,
// +0x24 image, +0x28 mip size, +0x2C mips, +0x38 alignment)
bool shape_ok(const Tex& t, uint32_t ftex) {
    const uint32_t gx = ftex + 4;
    return be32(gx + 4) == t.width && be32(gx + 8) == t.height && be32(gx + 0x14) == t.format &&
           be32(gx + 0x20) == t.image_size && be32(gx + 0x28) == t.mip_size;
}
bool game_bytes(const Tex& t, uint32_t img) {
    return in_mem2(img, t.image_size) && fnv1a64(mem::ptr(img), t.image_size) == t.hash;
}
bool mip_ok(const Tex& t, uint32_t mip) { return !t.mip_size || in_mem2(mip, t.mip_size); }

// the texture's FTEX and the game's own bytes now, or 0 (its archive not loaded, or not the texture of this file)
uint32_t locate(Tex& t, uint32_t fres) {
    const uint32_t ftex = fres ? bfres_texture(fres, t.name) : 0;
    if (!ftex || !shape_ok(t, ftex)) {
        if (fres && t.said != 0) LOG("[dyer] %s: not in the %s archive with this size and format", t.name.c_str(), kArchive);
        if (fres) t.said = 0;
        return 0;
    }
    const uint32_t img = be32(ftex + 4 + 0x24), mip = be32(ftex + 4 + 0x2C);
    if (ftex == t.ftex) {  // the same texture: ours or the game's, unless a save state changed it
        if (img == t.game_img) return t.worn = false, ftex;
        if (t.copy_img && img == t.copy_img) return t.worn = true, ftex;
    }
    // first seen here, or its pointers are neither ours nor the game's of before
    uint32_t gi = img, gm = mip;
    if (!game_bytes(t, gi) || !mip_ok(t, gm)) {
        gi = rel(ftex + 0xB0), gm = t.mip_size ? rel(ftex + 0xB4) : 0;  // the file's own data
        if (!game_bytes(t, gi) || !mip_ok(t, gm)) {
            if (t.said != 2)
                LOG("[dyer] %s: found at %08X, but its bytes are not the ones dyer_look.bin was made from: left alone",
                    t.name.c_str(), ftex);
            t.said = 2;
            return 0;
        }
        if (img != gi) {  // (a copy of another session's: the game's own put back)
            st_be32(ftex + 4 + 0x24, gi);
            if (t.mip_size) st_be32(ftex + 4 + 0x2C, gm);
        }
    }
    t.game_img = gi, t.game_mip = gm, t.worn = false;
    if (t.said != 1) LOG("[dyer] %s: found in the %s archive (FTEX %08X)", t.name.c_str(), kArchive, ftex);
    t.said = 1;
    return ftex;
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
    // (Dec 3 2026) when dyer_look.py could not repaint a smaller level (it keeps average colours, so her painted face
    // showed only close up, on the talk camera), only the levels above it are drawn: draw_levels. The GX2Texture's
    // word 5 (+0x94) holds LAST_LEVEL in its low 4 bits; the renderer takes the texture's level count from it
    // (gfx/deko/surfaces.cpp texture_desc), and GX2SetPixelTexture copies the word at every bind (set_texture).
    const uint32_t w5 = be32(t.ftex + 4 + 0x94);
    if (t.draw_levels) {
        if ((w5 & 0xF) >= t.draw_levels) t.game_word5 = w5;  // (a word already cut is this copy's own from before)
        if (t.game_word5) st_be32(t.ftex + 4 + 0x94, (t.game_word5 & ~0xFu) | (t.draw_levels - 1));
    }
    t.worn = true;
}
void put_back(Tex& t) {
    st_be32(t.ftex + 4 + 0x24, t.game_img);
    if (t.mip_size) st_be32(t.ftex + 4 + 0x2C, t.game_mip);
    if (t.game_word5) st_be32(t.ftex + 4 + 0x94, t.game_word5);
    t.worn = false;
}

}  // namespace

void service() {
    static int state = -1;  // -1 to load, 0 off, 1 on
    static bool had_archive = false;
    if (state < 0) state = load() ? 1 : 0;
    if (state == 0 || ++g_frames % 10) return;
    const uint32_t fres = archive_bfres(kArchive);
    if (bool(fres) != had_archive) {
        if (fres) LOG("[dyer] the %s archive is loaded (BFRES %08X)", kArchive, fres);
        else LOG("[dyer] the %s archive is not loaded", kArchive);
        had_archive = bool(fres);
    }
    const bool outdoors = mods::current_stage() == "sea";
    for (Tex& t : g_tex) {
        t.ftex = locate(t, fres);
        if (!t.ftex) {
            t.worn = false;  // (nothing to put back: the archive is gone, or the texture left alone)
            continue;
        }
        if (outdoors && !t.worn) {
            wear(t);
            if (t.draw_levels)
                LOG("[dyer] %s: the dyer's colours (outdoors), its %u largest level(s) drawn (the texture's own last level %u)",
                    t.name.c_str(), t.draw_levels, unsigned(t.game_word5 & 0xF));
            else
                LOG("[dyer] %s: the dyer's colours (outdoors), every level", t.name.c_str());
        } else if (!outdoors && t.worn) {
            put_back(t);
            LOG("[dyer] %s: the game's own colours (stage %s)", t.name.c_str(), mods::current_stage().c_str());
        }
    }
}

}  // namespace dyer_look
