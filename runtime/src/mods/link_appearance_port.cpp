// SPDX-License-Identifier: MPL-2.0
// Link's appearance in the port (link_appearance.h): the look shown, Link's recoloured textures, the save's
// records, the colour page with its close camera, and test aids.
//
// Textures. Link.bfres stays in the game's memory for the whole session (the 3D pack's) and its textures are
// drawn from it in place. Its first 64 bytes (from the masks, link_masks.h) find it (a scan on a worker thread,
// as player_models.cpp finds it); each texture with a mask is its FTEX object at the mask's offset. For a look,
// a copy of the texture's bytes is tinted (link_masks::tint per part) and the FTEX's surface pointers (image,
// mips) aimed at the copy; with no look they point at the game's own bytes again. The copies are host memory
// (not in save states): after a state load each pointer is checked and one that is not the game's own nor a
// copy of this session is put back from the FTEX's own data offset. Nothing shown and nothing changed: service()
// returns at once and neither the masks nor the game's memory are touched.
//
// Test aids (not settings): WWHD_LINK_APPEARANCE=<look text> (link_appearance::from_text) is the look of every
// save file at the start, as if saved; WWHD_LINK_APPEARANCE_PAGE=<n> asks for the colour page at TV frame n
// (tried until Link can stand still for it); WWHD_LINK_APPEARANCE_KEYS=<frame>:<buttons hex>[,...] presses buttons on
// the page (each for 4 reads), for scripted runs.
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../guest_reads.h"
#include "../input.h"
#include "../runtime.h"
#include "../savestate.h"
#include "console_language.h"
#include "game_look.h"
#include "aspect.h"
#include "game_lights.h"
#include "game_settings_text.h"
#include "guest_builtin.h"
#include "mod_json.h"
#include "guest_addr.h"
#include "guest_hud.h"
#include "link_appearance.h"
#include "link_appearance_page.h"
#include "link_masks.h"
#include "link_model.h"
#include "guest_png.h"
#include "ui_skin.h"
#include "../platform/host.h"
#include "../screenshot.h"
#include "../gfx/renderer.h"
#include "../aspect.h"
#include "../shadow_switch.h"  // (build 19) the sun's shadow map left out while the page is open
#include "../tev_hook.h"  // (build 20) Link's own light while the page is open
#include "../shadow_hook.h"  // (build 21) the shadows cast from Link's light while the page is open
#include "../sun_hook.h"  // (build 26) the sun moved to Link's light's direction where the game places it
#include "story_notebook_game.h"
#include "story_notebook_page.h"
#include "story_scenes.h"

namespace game_progress {
// (this fork) the save data in play, 0 on the title screen, in the file select or with no file loaded: upstream's
// game_progress::save_address() (game_progress.cpp), kept here because this fork has no Game progress mod yet
static uint32_t save_address() {
    const uint32_t sv = ld32(GD(0x101F84DC));  // dComIfGs save area (dSv_info_c - 0x20)
    if ((sv & 3) || sv < mem::kMem2Start || sv > mem::kMem2End - 0x2000) return 0;
    const uint32_t s = sv + 0x20;
    char stage[9] = {};
    std::memcpy(stage, mem::ptr(GD(0x1046F0B0) + 0x5134), 8);  // the stage in play (as savestate.cpp)
    if (!stage[0] || !std::strcmp(stage, "sea_T") || !std::strcmp(stage, "Name")) return 0;
    const uint16_t max = ld16(s), life = ld16(s + 2);
    if (max < 12 || max > 80 || life > max || ld8(s + 0x12) > 2) return 0;
    return s;
}
}  // namespace game_progress

namespace story_actors {
uint32_t actor_address(Cpu*, const std::string& mod, const std::string& id);  // story_actors.cpp
void set_look_deny(bool (*deny)(uint32_t actor));                             // story_actors.cpp (build 36d)
}
namespace link_appearance {
namespace {

using game_settings_page::Command;
using game_settings_page::Input;
using game_settings_page::Sound;

bool trace() {
    static const bool on = getenv("WWHD_LINK_APPEARANCE_TRACE") != nullptr;
    return on;
}

uint32_t be32(uint32_t ea) { return ld32(ea); }

// ---------------------------------------------------------------- the save file played
constexpr uint32_t kDataNum = 0x1290;  // dSv_info_c::mDataNum (as player_models.cpp)
constexpr uint32_t kEvents = 0x624;    // the save's event bits
constexpr uint32_t kScanStep = 0x100;  // Link.bfres starts on a 256-byte boundary in the heap (as player_models_core.h scans)
// a new game in the save file played: no event of the story done yet (the game's two set from the start excepted),
// as player_models_core.h tells it
bool new_game(const uint8_t* events /* save + kEvents, 0x100 bytes */) {
    for (int i = 0; i < 0x100; i++)
        if (events[i] && i != 0x7E && i != 0xBE) return false;
    return true;
}

int read_file() {
    const uint32_t save = game_progress::save_address();
    if (!save) return -1;
    const int f = int(ld8(save + kDataNum));
    return f >= 0 && f < 3 ? f : -1;
}


// ---------------------------------------------------------------- textures
struct Tex {
    const link_masks::Mask* m = nullptr;
    const link_model::Labels* parts = nullptr;  // (Dec 21 2026) a custom Link model's own parts in this texture
    uint32_t game_img = 0, game_mip = 0;    // the game's own bytes
    static constexpr int kRing = 3;
    uint32_t img[kRing] = {}, mip[kRing] = {};
    int next = 0;
    uint32_t worn_img = 0, worn_mip = 0;    // the copy pointed at now (0: the game's own)
    Look made;                               // the look of that copy
    int wait = 0;                            // frames until its bytes are looked at again (not Link's own: another model)
};
std::vector<Tex> g_tex;                      // game thread
std::atomic<uint32_t> g_base{0};
std::atomic<int> g_scan{0};  // 0 to do, 1 running, 2 found, 3 not found
uint64_t g_loads = ~0ull;

void scan(std::array<uint8_t, 64> head) {
    // (Dec 21 2026) keeps out of memory a file is being read into: on the Switch only looking there ends the game
    const uint32_t found = guest_reads::find(mem::ptr(0), mem::kMem2Start, mem::kMem2End, kScanStep, head.data(), head.size());
    if (found) LOG("[appearance] Link.bfres at %08X", found);
    g_base = found;
    g_scan.store(found ? 2 : 3, std::memory_order_release);
}

// the texture's FTEX in memory, its GX2Surface at +4 (+4 width, +8 height, +0x14 format, +0x20 image size,
// +0x24 image, +0x28 mip size, +0x2C mips, +0x38 alignment), the data offsets as in the file at +0xB0 / +0xB4
bool ftex_ok(uint32_t ftex, const link_masks::Mask& m) {
    if (ftex < mem::kMem2Start || ftex + 0xC0 > mem::kMem2End) return false;
    const uint8_t* p = mem::ptr(ftex);
    if (memcmp(p, "FTEX", 4)) return false;
    const uint32_t gx = ftex + 4;
    return be32(gx + 4) == m.width && be32(gx + 8) == m.height && be32(gx + 0x14) == m.format && be32(gx + 0x20) == m.image_size &&
           be32(gx + 0x28) == m.mip_size;
}
bool in_mem2(uint32_t a, uint32_t n) { return a >= mem::kMem2Start && n <= mem::kMem2End - a; }
bool is_copy(const Tex& t, uint32_t img) {
    for (uint32_t c : t.img)
        if (c && c == img) return true;
    return false;
}
// the game's own data of a texture: its pointer when it is no copy of ours, else the FTEX's data offsets
bool game_bytes(uint32_t ftex, const link_masks::Mask& m, uint32_t& img, uint32_t& mip) {
    const uint32_t gx = ftex + 4;
    img = be32(gx + 0x24), mip = be32(gx + 0x2C);
    auto ok = [&](uint32_t i, uint32_t p) {
        return in_mem2(i, m.image_size) && (!m.mip_size || in_mem2(p, m.mip_size)) &&
               link_masks::find(mem::ptr(i), m.image_size, m.mip_size ? mem::ptr(p) : nullptr, m.mip_size) == &m;
    };
    if (ok(img, mip)) return true;
    // (a pointer of another session's copy, from a save state: the file's own offsets)
    const uint32_t ri = ftex + 0xB0 + be32(ftex + 0xB0), rm = m.mip_size ? ftex + 0xB4 + be32(ftex + 0xB4) : 0;
    if (ok(ri, rm)) return img = ri, mip = rm, true;
    return false;
}

bool relevant(const link_masks::Mask& m, const Look& l, Slot s) {
    if (!l.has(s)) return false;
    for (uint8_t p : parts_of(s))
        if (p < link_masks::kParts && m.base_rgb[p]) return true;
    return false;
}
// a look restricted to what this texture shows (so a change of eyes doesn't remake the clothes)
Look for_texture(const Tex& t, const Look& l) {
    const link_masks::Mask& m = *t.m;
    Look o;
    if (t.parts) {
        for (int i = 0; i < kMaxSlots; i++)
            if (l.has(Slot(i)) && (t.parts->slots >> i & 1)) o.put(Slot(i), l.colour(Slot(i)));
        return o;
    }
    for (int i = 0; i < kSlots; i++)
        if (relevant(m, l, Slot(i))) o.put(Slot(i), l.colour(Slot(i)));
    return o;
}

void put_back(Tex& t, uint32_t ftex) {
    if (!t.worn_img) return;
    st32(ftex + 4 + 0x24, t.game_img);
    if (t.m->mip_size) st32(ftex + 4 + 0x2C, t.game_mip);
    t.worn_img = t.worn_mip = 0;
    t.made = Look{};
}

void wear(Tex& t, uint32_t ftex, const Look& look) {
    const link_masks::Mask& m = *t.m;
    const int k = t.next;
    t.next = (t.next + 1) % Tex::kRing;
    const uint32_t align = std::max<uint32_t>(be32(ftex + 4 + 0x38), 0x100);
    if (!t.img[k]) t.img[k] = mem::host_alloc(m.image_size, align), t.mip[k] = m.mip_size ? mem::host_alloc(m.mip_size, align) : 0;
    memcpy(mem::ptr(t.img[k]), mem::ptr(t.game_img), m.image_size);
    if (m.mip_size) memcpy(mem::ptr(t.mip[k]), mem::ptr(t.game_mip), m.mip_size);
    const link_model::Model* const model = link_model::active();
    if (model && !link_model::labels_failed()) {  // (Dec 21 2026) a custom Link model: by its author's masks
        link_masks::tint_labels(m.format, m.image_size, m.mip_size, t.parts ? t.parts->endpoints : m.endpoints,
                                t.parts ? t.parts->mixed : std::vector<link_masks::Mixed>{}, link_model::moves_of(look, *model, t.parts, m), mem::ptr(t.img[k]), m.mip_size ? mem::ptr(t.mip[k]) : nullptr);
    } else
    for (int i = 0; i < kSlots; i++)
        if (look.has(Slot(i)))
            for (uint8_t p : parts_of(Slot(i)))
                link_masks::tint(m, link_masks::Part(p), look.colour(Slot(i)), mem::ptr(t.img[k]), m.mip_size ? mem::ptr(t.mip[k]) : nullptr);
    // (this fork) the renderer keeps a texture it drew by its address: a reused copy of the ring holds new colours
    // the GPU's copy doesn't have (on the Switch the hair went back to an older colour after 3 changes), so the
    // copy's bytes are invalidated as the game does with GX2Invalidate (texture flag 2) after writing a texture
    render::invalidate(2, t.img[k], m.image_size);
    if (m.mip_size) render::invalidate(2, t.mip[k], m.mip_size);
    st32(ftex + 4 + 0x24, t.img[k]);
    if (m.mip_size) st32(ftex + 4 + 0x2C, t.mip[k]);
    t.worn_img = t.img[k], t.worn_mip = t.mip[k], t.made = look;
    if (trace()) LOG("[appearance] %s: %s (copy %08X)", m.texture.c_str(), to_text(look).c_str(), t.img[k]);
}

// all textures back to the game's own (the look cleared, Link.bfres gone or another model in it)
bool g_worn_any = false;
int g_wanted = 0;  // frames left that another part wants Link's textures found (want_textures)
void put_all_back() {
    const uint32_t base = g_base.load();
    for (Tex& t : g_tex)
        if (t.worn_img && base && ftex_ok(base + t.m->ftex, *t.m)) put_back(t, base + t.m->ftex);
        else t.worn_img = t.worn_mip = 0, t.made = Look{};
    if (g_worn_any) LOG("[appearance] Link's own colours");
    g_worn_any = false;
}

void apply(const Look& look) {
    // nothing to show and nothing shown: nothing at all (the masks are not even made)
    if (look.empty() && !g_worn_any && !g_wanted) return;
    if (g_tex.empty()) {
        static const char* const kNames[] = {"linktexS3TC", "linktexbci4", "katsuraS3TC", "hitomi"};
        bool all = true;
        for (const char* n : kNames) all &= link_masks::get(n) != nullptr;  // (starts the masks' worker)
        if (!all) return;  // (not ready yet)
        const std::vector<link_model::Labels>* parts = nullptr;
        if (link_model::active() && !(parts = link_model::labels()) && !link_model::labels_failed()) return;  // (likewise)
        for (const char* n : kNames) g_tex.push_back(Tex{link_masks::get(n)});
        // (this fork) the skin's other textures, where the masks have them (the same worker made them): the hands and
        // the mouths of the face's expressions (mouthS3TC.1-9; the tenth is in a format the masks don't read)
        for (const char* n : link_masks::kSkinTextures)
            if (const link_masks::Mask* m = link_masks::get(n)) g_tex.push_back(Tex{m});
        if (parts)
            for (const link_model::Labels& l : *parts) {
                bool used = false;
                for (Tex& t : g_tex)
                    if (l.texture == t.m->texture && l.endpoints.size() == t.m->endpoints.size()) t.parts = &l, used = true;
                if (!used) LOG("[appearance] %s: its masks don't fit the texture the game has; the automatic areas are used for it", l.texture.c_str());
            }
    }
    // Link.bfres in memory
    int s = g_scan.load(std::memory_order_acquire);
    if (s == 1) return;
    const uint32_t base = g_base.load();
    if (s == 2 && !guest_reads::same(mem::ptr(0), base, g_tex[0].m->file_head, sizeof g_tex[0].m->file_head)) s = 0;
    static int frame = 0, last_scan = -100000;
    frame++;
    if (s != 2) {
        for (Tex& t : g_tex) t.worn_img = t.worn_mip = 0, t.made = Look{};
        if (frame - last_scan < 120) return;
        last_scan = frame;
        g_scan = 1;
        std::array<uint8_t, 64> head;
        memcpy(head.data(), g_tex[0].m->file_head, 64);
        std::thread(scan, head).detach();
        return;
    }
    // after a save state: each texture's pointer checked again
    const uint64_t lc = ss::last_load_frame() ^ (ss::last_arrival_frame() << 32);
    const bool loaded = lc != g_loads;
    g_loads = lc;
    bool any = false;
    for (Tex& t : g_tex) {
        const uint32_t ftex = base + t.m->ftex;
        if (!ftex_ok(ftex, *t.m)) {  // (another model in Link.bfres: a GameCube player model)
            t.worn_img = t.worn_mip = 0, t.made = Look{};
            continue;
        }
        const uint32_t now = be32(ftex + 4 + 0x24);
        if (t.wait > 0 && !loaded) { t.wait--; continue; }
        if (loaded || (now != t.worn_img && now != t.game_img)) {
            uint32_t img, mip;
            if (!game_bytes(ftex, *t.m, img, mip)) { t.wait = 60; continue; }  // (not Link's own bytes: left as they are)
            if (!is_copy(t, now) || img != now) {
                if (now != img) {  // a pointer of another session's copy: the game's own again
                    st32(ftex + 4 + 0x24, img);
                    if (t.m->mip_size) st32(ftex + 4 + 0x2C, mip);
                    LOG("[appearance] %s: its texture pointer put back (save state)", t.m->texture.c_str());
                }
                t.worn_img = t.worn_mip = 0, t.made = Look{};
            }
            t.game_img = img, t.game_mip = mip;
        } else if (!t.game_img) {
            uint32_t img, mip;
            if (!game_bytes(ftex, *t.m, img, mip)) { t.wait = 60; continue; }
            t.game_img = img, t.game_mip = mip;
        }
        const Look want = for_texture(t, look);
        if (want.empty()) put_back(t, ftex);
        else if (!t.worn_img || t.made != want) wear(t, ftex, want);
        any |= t.worn_img != 0;
    }
    if (any && !g_worn_any) LOG("[appearance] Link's look: %s", to_text(look).c_str());
    g_worn_any = any;
}

// ---------------------------------------------------------------- the colour page
const uint32_t kPlayFn = GC(0x025200D4), kCameraFn = GC(0x024F8044), kStopCamera = GC(0x02514F2C), kStartCamera = GC(0x02514F38),
               kSetCamera = GC(0x02514F50), kResetCamera = GC(0x02515048),
               kHideHud = GC(0x025916C4), kShowHud = GC(0x0259169C);
constexpr uint32_t kMode = 0x5292, kOrderCount = 0x5290, kPlayer = 0x5B34, kHudShown = 0x5C22;
constexpr uint32_t kCenter = 0x10, kEye = 0x1C, kActive = 0x4;  // dCamera_c
constexpr uint32_t kPos = 0x314, kAngleY = 0x32A;                // fopAc_ac_c (shape_angle.y, savestate.cpp)
constexpr uint32_t kCurrentAngleY = 0x322;                       // (Dec 7 2026) current.angle.y: pos +0x314, angle +0x320
constexpr float kOrbitLimit = 0.785f;                            // 45 degrees (the camera's turn, when Link's can't be)
// (build 18) Link's facing, the way WWHD_LINK_WARP and the editor's fly camera set it: current.angle.y, shape_angle.y
// and the HD's retained copies of his heading, which 0240D130 writes back over him each update (build 17d wrote only
// the first two: the game put them back, log wwhd_2026-12-07_18-07-11)
void set_facing(uint32_t link, int16_t a) {
    st16(link + kCurrentAngleY, uint16_t(a)), st16(link + kAngleY, uint16_t(a));
    st16(GD(0x1046CD12), uint16_t(a)), st16(GD(0x1046CD0A), uint16_t(a));
}
const uint32_t kIngameUi = GD(0x101F8344);
constexpr uint32_t kUiItemScreen = 0x17C;

uint32_t call(Cpu* c, uint32_t fn, std::initializer_list<uint32_t> args = {}) {
    Cpu k = *c;
    return guest_call(&k, fn, args);
}

const std::string kOwner = "port:link-appearance";
game_look::Look g_look(kOwner, "appearance");
uint32_t g_art_menu = 0;
float measure(const std::string& text, float size) { return g_look.measure(text, size); }

page::Page g_page;
std::atomic<int> g_want{0};          // frames left to open the asked-for page (0: none)
std::atomic<bool> g_has_pad{false};  // the page has the controller
// (Dec 4 2026) buttons held when the page closes reach the game only after their release, as with the settings page:
// the A that pressed "Done" no longer also talks to the dyer, the B that cancelled no longer draws the sword
std::atomic<uint32_t> g_swallow{0};
void swallow(input::PadState& p) {
    const uint32_t s = g_swallow.load(std::memory_order_relaxed);
    if (!s) return;
    g_swallow.store(s & p.buttons, std::memory_order_relaxed);  // a released button is the game's again
    p.buttons &= ~s;
}
std::atomic<int> g_close{0};         // the page closed at a controller read: 1 put back, 2 kept (the logic pass ends it)
std::atomic<uint32_t> g_reads_without_pad{0};
struct Stage {
    bool on = false;
    uint32_t play = 0, camera = 0, scratch = 0;
    uint8_t saved[24] = {};
    bool camera_was_active = false, hud = false;
    float link[3] = {};
    int16_t heading = 0;
    float orbit = 0;      // the camera's turn around Link from his heading (radians)
    float turn = 0;       // the page's turn input
    // (Dec 7 2026) Link's color picker mode: the spot and the shot from Alec's Blender markers (the dyer's
    // "appearance_spot" in the manifest). Link walks there, the camera glides to the shot, then the page opens
    bool spot = false;    // a spot is used this time (else the close camera around Link, as before)
    enum Phase { kPage, kWalk, kTurn, kSettle } phase = kPage;
    float target[3] = {}, facing = 0;          // the spot (game units) and the way he faces there (radians)
    float shot_eye[3] = {}, shot_look[3] = {};  // the shot (world)
    float shot_fovy = 0, game_fovy = 0;        // the shot's zoom (LinkCamera's lens, vertical degrees) and the game's
    float from_eye[3] = {}, from_look[3] = {};  // the game's camera when the walk began
    float glide = 0;                           // 0..1 from the game's camera to the shot
    // (build 19) the camera's glide takes a set time (WWHD_APPEARANCE_GLIDE seconds, default 1.6), whatever the walk
    // does (build 18 tied it to his progress: with his run it took about a third of a second, Alec's video 18:40)
    int glide_passes = 48, glide_done = 0;
    int frames = 0, stuck = 0;
    float best = 0;                            // the nearest he has been to the spot
    float last[2] = {};                        // Link's x / z at the last pass
    // (build 19) the way there: points round the places Link keeps out of (the manifest's "avoid": Alec's NoLinkZone
    // ring around the Fdai), the spot last
    struct Zone {
        float x = 0, z = 0, r = 0;
        std::string name;
    };
    std::vector<Zone> zones;
    float way[8][2] = {};
    int ways = 0, way_at = 0;
    bool easing = false;                       // near the spot: the stick let go, he is eased onto it
    int easing_frames = 0;
    // (Dec 7 2026, build 17d) on the page the right stick turns Link himself where he stands (his facing written
    // each pass), the camera stays on the shot. If the game puts his facing back, the camera turns instead, at
    // most kOrbitLimit either way
    bool turn_link = true;
    float link_yaw = 0;                        // the facing written (radians)
    int16_t written = 0;
    int undone = 0;                            // passes in a row the game had changed it back
} g_stage;
std::atomic<bool> g_walking{false};             // the walk has the controller
std::atomic<float> g_steer_x{0}, g_steer_y{0};  // its stick
std::mutex g_page_mu;  // g_page between the controller reads and the logic passes

std::string tr(const std::string& english) { return game_settings_text::tr(english, console_language()); }

// (this fork) the Outfit row's outfits: the Link's look mod's assets/outfits.json (built into the NRO, or its edit
// folder's copy; guest_builtin.h), read each time the page opens so an edited file applies at the next talk:
//   {"outfits": [{"name": "Teal Hero", "colours": {"hair": "FFB45A", "skin": "FCC49C", "tunic": "4A8C6E", ...}}, ...]}
// Colours are RRGGBB for the areas' ids (hair, skin, eyes, tunic, undershirt, pants, boots, buckle); an area left
// out keeps the game's own colour. Up to 16 outfits, names up to 24 characters; a bad entry is left out with a line.
// (Dec 6 2026) Outfits made, saved over, renamed or deleted on the page are the player's own list, kept on the card
// as mods/link-appearance/my-outfits.json (the same format): once it is there it is read instead of outfits.json
// (outfits.json's outfits are its first entries, so every one can be changed). Written whole after each change
// (a temporary file, then renamed over the old one).
std::string my_outfits_path() { return host::config_dir() + "/mods/link-appearance/my-outfits.json"; }

// (Dec 21 2026) read and written by link_model.cpp: the 8 areas, and each custom Link model's other parts beside them
std::vector<page::Outfit> read_outfits() {
    {
        std::ifstream f(my_outfits_path(), std::ios::binary);
        if (f) {
            const std::string text{std::istreambuf_iterator<char>(f), {}};
            return link_model::parse_outfits(text, "my-outfits.json", link_model::active());
        }
    }
    std::span<const uint8_t> bytes;
    if (!guestbuiltin::package_file("builtin:link-appearance", "assets/outfits.json", bytes)) return {};
    return link_model::parse_outfits(std::string(bytes.begin(), bytes.end()), "outfits.json", link_model::active());
}

void save_outfits(const std::vector<page::Outfit>& all) {
    const std::string text = link_model::outfits_text(all, link_model::active());
    const std::string path = my_outfits_path(), temporary = path + ".new";
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(path).parent_path(), ec);
    {
        std::ofstream f(temporary, std::ios::binary | std::ios::trunc);
        f << text;
        if (!f) {
            LOG("[appearance] my-outfits.json could not be written (%s)", temporary.c_str());
            return;
        }
    }
    std::filesystem::rename(temporary, path, ec);
    if (ec) {
        // (a rename over an existing file can fail on the card: the old one goes first)
        std::filesystem::remove(path, ec);
        std::filesystem::rename(temporary, path, ec);
    }
    if (ec) LOG("[appearance] my-outfits.json could not be saved: %s", ec.message().c_str());
    else LOG("[appearance] my-outfits.json saved: %td outfit(s)", std::count_if(all.begin(), all.end(), [](const page::Outfit& o) { return !o.fixed; }));
}

// (Dec 6 2026) the name for a new or renamed outfit: the console's own keyboard (input::prompt_text: the Switch's
// software keyboard; a cancel or a keyboard that can't open answers "not given"), its answer kept here until the
// page's next read gives it to the page
std::mutex g_name_mu;
bool g_name_ready = false, g_name_ok = false;
std::string g_name_text;
std::u16string to_utf16(const std::string& s) {
    std::u16string out;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = (unsigned char)s[i];
        uint32_t cp = c;
        int n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
        if (n > 1 && i + size_t(n) <= s.size()) {
            cp = c & (0x7F >> n);
            for (int k = 1; k < n; k++) cp = (cp << 6) | ((unsigned char)s[i + size_t(k)] & 0x3F);
        }
        i += size_t(n);
        if (cp >= 0x10000) {
            cp -= 0x10000;
            out.push_back(char16_t(0xD800 + (cp >> 10))), out.push_back(char16_t(0xDC00 + (cp & 0x3FF)));
        } else {
            out.push_back(char16_t(cp));
        }
    }
    return out;
}
std::string to_utf8(const std::u16string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); i++) {
        uint32_t cp = s[i];
        if (cp >= 0xD800 && cp < 0xDC00 && i + 1 < s.size()) cp = 0x10000 + ((cp - 0xD800) << 10) + (s[++i] - 0xDC00);
        if (cp < 0x80) out += char(cp);
        else if (cp < 0x800) out += char(0xC0 | (cp >> 6)), out += char(0x80 | (cp & 0x3F));
        else if (cp < 0x10000) out += char(0xE0 | (cp >> 12)), out += char(0x80 | ((cp >> 6) & 0x3F)), out += char(0x80 | (cp & 0x3F));
        else out += char(0xF0 | (cp >> 18)), out += char(0x80 | ((cp >> 12) & 0x3F)), out += char(0x80 | ((cp >> 6) & 0x3F)), out += char(0x80 | (cp & 0x3F));
    }
    return out;
}
void ask_name(const std::string& initial) {
    input::prompt_text(to_utf16(initial), int(page::kNameMax), [](bool ok, std::u16string text) {
        std::lock_guard lock(g_name_mu);
        g_name_ok = ok, g_name_text = to_utf8(text), g_name_ready = true;
    });
    LOG("[appearance] outfit name asked for (\"%s\")", initial.c_str());
}

// (Dec 6 2026) the page's colours from the player's assets/ui/colors.json (the edit folder; read each time the page
// opens, so an edited file applies at the next talk):
//   {"title": "003800", "text": "003800", "cursor": "FFFFFF", "cursor-outline": "5A3A1C", ...}
// RRGGBB or RRGGBBAA (a # in front is fine); a key left out keeps the game's colour. The keys are in kColorKeys.
struct ColorKey {
    const char* key;
    uint32_t page::Page::Colors::*field;
};
const ColorKey kColorKeys[] = {
    {"title", &page::Page::Colors::title},           {"text", &page::Page::Colors::text},
    {"text-soft", &page::Page::Colors::text_soft},   {"tab", &page::Page::Colors::tab},
    {"tab-off", &page::Page::Colors::tab_off},       {"color-label", &page::Page::Colors::label},
    {"color-label-original", &page::Page::Colors::label_off},
    {"button", &page::Page::Colors::button},         {"prompt", &page::Page::Colors::prompt},
    {"hint", &page::Page::Colors::hint},             {"hex", &page::Page::Colors::hex},
    {"arrows", &page::Page::Colors::arrows},         {"line", &page::Page::Colors::line},
    {"cursor", &page::Page::Colors::cursor},         {"cursor-outline", &page::Page::Colors::cursor_outline},
    {"button-letter", &page::Page::Colors::button_letter},
    // (Dec 9 2026, Custom Looks) each tab's name, shown and not; a bold text's own border (0 or left out: the usual);
    // the value box's hex code is "color-label"; the right stick's knob and letter when there is no stick.png
    {"tab-colors", &page::Page::Colors::tab_colors},           {"tab-colors-off", &page::Page::Colors::tab_colors_off},
    {"tab-outfits", &page::Page::Colors::tab_outfits},         {"tab-outfits-off", &page::Page::Colors::tab_outfits_off},
    {"title-outline", &page::Page::Colors::title_outline},     {"tab-colors-outline", &page::Page::Colors::tab_colors_outline},
    {"tab-colors-off-outline", &page::Page::Colors::tab_colors_off_outline},
    {"tab-outfits-outline", &page::Page::Colors::tab_outfits_outline},
    {"tab-outfits-off-outline", &page::Page::Colors::tab_outfits_off_outline},
    {"color-label-outline", &page::Page::Colors::label_outline}, {"hint-outline", &page::Page::Colors::hint_outline},
    {"button-outline", &page::Page::Colors::button_outline},
    {"stick", &page::Page::Colors::stick},                     {"stick-letter", &page::Page::Colors::stick_letter},
    {"outfit-plate", &page::Page::Colors::outfit_plate},
    // (Dec 20 2026) the Now Editing banner's words, and Reset's word when there is nothing to reset
    {"editing-label", &page::Page::Colors::editing_label}, {"editing-label-outline", &page::Page::Colors::editing_label_outline},
    {"editing-name", &page::Page::Colors::editing_name},   {"button-off", &page::Page::Colors::button_off},
    {"worn-name", &page::Page::Colors::worn_name},         {"unsaved", &page::Page::Colors::unsaved},  // (Dec 20 2026)
};
void list_sized_files();
void read_colors() {
    list_sized_files();  // (build 30) the size-named pictures, listed once per page open
    g_page.colors = page::Page::Colors{};
    story_notebook::font::g_outline_light_text = 0x2C3A2E, story_notebook::font::g_outline_dark_text = 0xFFFFFF;  // (Dec 8) defaults
    std::span<const uint8_t> bytes;
    if (!guestbuiltin::package_file("builtin:link-appearance", "assets/ui/colors.json", bytes)) return;
    mods::json::Value v;
    try {
        v = mods::json::parse(std::string(bytes.begin(), bytes.end()));
    } catch (const std::exception& e) {
        LOG("[appearance] assets/ui/colors.json is not read: %s", e.what());
        return;
    }
    int set = 0;
    for (const auto& [key, value] : v.object) {
        std::string hex = value.string();
        if (!hex.empty() && hex[0] == '#') hex.erase(0, 1);
        const ColorKey* k = nullptr;
        for (const ColorKey& c : kColorKeys)
            if (key == c.key) k = &c;
        const bool ok = (hex.size() == 6 || hex.size() == 8) && hex.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos;
        // (Dec 8 2026) the bold text's outline: around light letters, around dark letters (RRGGBB; alpha ignored)
        if (ok && (key == "outline-light-text" || key == "outline-dark-text")) {
            const uint32_t rgb = uint32_t(strtoul(hex.substr(0, 6).c_str(), nullptr, 16));
            (key == "outline-light-text" ? story_notebook::font::g_outline_light_text : story_notebook::font::g_outline_dark_text) = rgb;
            set++;
            continue;
        }
        if (key == "colors-version") continue;  // (Dec 20 2026) build.py's mark: the overhaul's colours are in
        if (!k || !ok) {
            LOG("[appearance] colors.json: \"%s\": \"%s\" is not used (a known name and RRGGBB or RRGGBBAA)", key.c_str(), value.string().c_str());
            continue;
        }
        const uint32_t n = uint32_t(strtoul(hex.c_str(), nullptr, 16));
        g_page.colors.*(k->field) = hex.size() == 6 ? (n << 8) | 0xFF : n;
        set++;
    }
    static int told = -1;
    if (set != told) LOG("[appearance] colors.json: %d colour(s) of yours", told = set);
}

// (Dec 6 2026) each area's own colour in the game, for the page's colour circles and the mixer's start: the
// masks' base colour of its part (the hero's clothes, linktexS3TC; the irises, hitomi). Unknown until the masks
// are ready (they are made when the game loads Link)
void read_originals() {
    const link_masks::Mask* clothes = link_masks::get("linktexS3TC");
    const link_masks::Mask* eyes = link_masks::get("hitomi");
    static bool told = false;
    std::string line;
    for (int i = 0; i < kSlots; i++) {
        const link_masks::Mask* m = Slot(i) == Slot::kEyes ? eyes : clothes;
        uint32_t rgb = page::Page::kUnknown;
        for (uint8_t p : parts_of(Slot(i)))
            if (m && p < link_masks::kParts && m->base_rgb[p]) {
                rgb = m->base_rgb[p];
                break;
            }
        g_page.originals[size_t(i)] = rgb;
        char one[40];
        if (rgb == page::Page::kUnknown) snprintf(one, sizeof one, "%s%s=?", i ? "," : "", slot_id(Slot(i)));
        else snprintf(one, sizeof one, "%s%s=%06X", i ? "," : "", slot_id(Slot(i)), unsigned(rgb));
        line += one;
    }
    if (!told && clothes && eyes) {
        told = true;
        LOG("[appearance] the game's own colours: %s", line.c_str());
    }
}

// (Dec 9 2026, Custom Looks) the page's places, sizes and words from the player's assets/ui/layout.json (the edit
// folder; read each time the page opens, like colors.json): {"window-x": 795, "title-size": 26, "text-title":
// "Custom Looks", "area-hair": "Hair", ...}. A number key left out keeps the build's own (the mockup's); every key
// and its value now is written to ui-export/link-appearance/layout-defaults.json each time the page opens, and
// build.py makes the PC's assets\ui\layout.json from it when there is none yet
struct TextKey {
    const char* key;
    std::string page::Page::Texts::*field;
};
const TextKey kTextKeys[] = {
    {"text-title", &page::Page::Texts::title},     {"text-colors", &page::Page::Texts::colors},
    {"text-outfits", &page::Page::Texts::outfits}, {"text-reset", &page::Page::Texts::reset},
    {"text-save", &page::Page::Texts::done},       {"text-rotate", &page::Page::Texts::turn},
    {"text-original", &page::Page::Texts::original}, {"text-mix", &page::Page::Texts::mix},
    {"text-mix-hint", &page::Page::Texts::mix_hint}, {"text-ok", &page::Page::Texts::ok},
    {"text-put-back", &page::Page::Texts::put_back}, {"text-no-outfits", &page::Page::Texts::no_outfit},
    {"text-new-outfit", &page::Page::Texts::new_outfit},
    {"text-heros-clothes", &page::Page::Texts::heros_clothes},
    // (Dec 21 2026) the exit popup (names of their own: a layout.json may still hold the old question's words)
    {"text-unsaved-ask", &page::Page::Texts::exit_unsaved}, {"text-save-and-exit", &page::Page::Texts::save_and_exit},
    {"text-stay", &page::Page::Texts::exit_stay}, {"text-back", &page::Page::Texts::back},  // (back: B's word in a popup)
    // (Dec 20 2026) the Now Editing banner and the button hints
    {"text-now-editing", &page::Page::Texts::now_editing}, {"text-new-look", &page::Page::Texts::new_look},
    {"text-pick", &page::Page::Texts::pick},               {"text-exit", &page::Page::Texts::exit},
    // (Dec 20 2026) the Outfits tab: its banner, the unsaved count, Recolor
    {"text-now-wearing", &page::Page::Texts::now_wearing}, {"text-unsaved-one", &page::Page::Texts::unsaved_one},
    {"text-unsaved", &page::Page::Texts::unsaved},         {"text-recolor", &page::Page::Texts::save_look},
};
std::string json_quote(const std::string& v) {
    std::string o = "\"";
    for (char ch : v) {
        if (ch == '"' || ch == '\\') o += '\\';
        o += ch;
    }
    return o + "\"";
}
void write_layout_defaults() {
    const page::Layout& L = page::layout();
    std::string j = "{\n";
    char b[96];
    for (const page::LayoutKey& k : page::layout_keys()) {
        std::snprintf(b, sizeof b, "  \"%s\": %g,\n", k.key, double(L.*(k.field)));
        j += b;
    }
    for (const TextKey& k : kTextKeys) j += "  \"" + std::string(k.key) + "\": " + json_quote(g_page.texts.*(k.field)) + ",\n";
    for (int i = 0; i < kSlots; i++)
        j += "  \"area-" + std::string(slot_id(Slot(i))) + "\": " +
             json_quote(size_t(i) < g_page.area_names.size() ? g_page.area_names[size_t(i)] : std::string(slot_label(Slot(i)))) +
             (i + 1 < kSlots ? ",\n" : "\n");
    j += "}\n";
    // written on a thread of its own (the card is slow: never on the game's thread)
    std::thread([j] {
        const std::string dir = host::config_dir() + "/ui-export/link-appearance";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        std::ofstream(dir + "/layout-defaults.json") << j;
    }).detach();
}
void read_layout() {
    page::Layout& L = page::layout();
    L = page::Layout{};
    std::span<const uint8_t> bytes;
    int numbers = 0, words = 0;
    if (guestbuiltin::package_file("builtin:link-appearance", "assets/ui/layout.json", bytes)) {
        mods::json::Value v;
        bool ok = true;
        try {
            v = mods::json::parse(std::string(bytes.begin(), bytes.end()));
        } catch (const std::exception& e) {
            LOG("[appearance] assets/ui/layout.json is not read: %s (the build's own layout is used)", e.what());
            ok = false;
        }
        // (Dec 20 2026) a layout.json from before the overhaul (no layout-version, or an older one): not used, so
        // the new layout shows (build.py keeps it as layout-before-overhaul.json and makes a new one)
        if (ok) {
            double version = 0;
            for (const auto& [key, value] : v.object)
                if (key == "layout-version" && value.type == mods::json::Value::Number) version = value.number;
            if (version + 0.001 < double(page::Layout{}.layout_version)) {
                static bool told_old = false;
                if (!told_old) LOG("[appearance] layout.json is from an older layout (layout-version %g): not used, the build's own layout is", version);
                told_old = true, ok = false;
                bytes = {};
            }
        }
        if (ok) {
            for (const auto& [key, value] : v.object) {
                bool used = false;
                for (const page::LayoutKey& k : page::layout_keys())
                    if (key == k.key && value.type == mods::json::Value::Number && std::isfinite(value.number)) {
                        L.*(k.field) = float(value.number), used = true, numbers++;
                    }
                for (const TextKey& k : kTextKeys)
                    if (key == k.key && value.type == mods::json::Value::String) g_page.texts.*(k.field) = value.string(), used = true, words++;
                for (int i = 0; i < kSlots && !used; i++)
                    if (key == "area-" + std::string(slot_id(Slot(i))) && value.type == mods::json::Value::String && size_t(i) < g_page.area_names.size())
                        g_page.area_names[size_t(i)] = value.string(), used = true, words++;
                if (key == "text-exit-ask" || key == "text-exit-save" || key == "text-exit-no-save" || key == "text-exit-stay") continue;  // (Dec 21 2026) the old exit question's
                if (key == "popup-flip-row") continue;  // (Dec 21 2026) replaced: the popup's side follows the row's place in the list
                if (!used) LOG("[appearance] layout.json: \"%s\" is not used (not a known name, or a number / text where the other is wanted)", key.c_str());
            }
        }
    }
    L.derive();
    static int told = -1;
    if (numbers * 1000 + words != told) {
        told = numbers * 1000 + words;
        LOG("[appearance] layout.json: %d number(s) and %d word(s) of yours%s", numbers, words,
            bytes.empty() ? " (no layout.json: the build's own layout)" : "");
    }
    write_layout_defaults();
}
void texts(bool casual) {
    read_colors();
    read_originals();
    auto& t = g_page.texts;
    t.no_outfit = tr("No outfits"), t.colors = tr("Colors"), t.outfits = tr("Outfits"), t.wear = tr("Wear"), t.worn = tr("Wearing");
    t.mix = tr("Mix color"), t.ok = tr("OK"), t.put_back = tr("Put back"), t.mix_hint = tr("Left/Right: change   L/R: 10 at a time");
    t.channels[0] = tr("Color Hue"), t.channels[1] = tr("Saturation"), t.channels[2] = tr("Brightness");
    t.new_outfit = tr("Add new outfit"), t.save_look = tr("Recolor"), t.rename = tr("Rename"), t.remove = tr("Delete");
    t.keep = tr("Keep"), t.delete_ask = tr("Delete this outfit?"), t.select = tr("Choose"), t.outfit = tr("Outfit");
    g_page.outfits = read_outfits();
    g_page.outfits.insert(g_page.outfits.begin(), page::Page::heros_clothes());  // (Dec 13 2026) always first
    t.heros_clothes = tr("Hero's Clothes");
    // (Dec 9 2026, Custom Looks) the mockup's words
    t.title = tr("Custom Looks"), t.original = tr("Original"), t.custom = tr("Custom"), t.reset = tr("Reset"), t.done = tr("Save");
    t.back = tr("Back"), t.choose = tr("Change"), t.turn = tr("Rotate"), t.colors = tr("COLORS"), t.outfits = tr("OUTFITS");  // (Dec 20 2026) COLORS: his Outfits mockups
    // (Dec 20 2026) the overhaul's words
    t.now_editing = tr("NOW EDITING"), t.new_look = tr("New Outfit"), t.pick = tr("Pick"), t.exit = tr("Exit");
    g_page.area_names.clear(), g_page.colour_names.clear();
    for (int i = 0; i < kSlots; i++) {
        g_page.area_names.push_back(tr(slot_label(Slot(i))));
        std::vector<std::string> names;
        for (const Preset& p : presets(Slot(i))) names.push_back(tr(p.name));
        g_page.colour_names.push_back(names);
    }
    // (Dec 9 2026) the mockup's names for two areas
    if (size_t(Slot::kTunic) < g_page.area_names.size()) g_page.area_names[size_t(Slot::kTunic)] = tr("Tunic + Cap");
    for (int i = 0; i < kSlots; i++)
        if (std::string(slot_id(Slot(i))) == "buckle" || std::string(slot_id(Slot(i))) == "belt") g_page.area_names[size_t(i)] = tr("Belt Buckle");
    read_layout();  // (Dec 9 2026) the player's layout.json: places, sizes and words
    // (Dec 21 2026) a custom Link model: its own parts in the clothes he wears, by the author's names and colors
    g_page.areas = page::Page::default_areas(), g_page.model_areas = false;
    if (const link_model::Model* m = link_model::active()) {
        g_page.areas.clear(), g_page.model_areas = true;
        g_page.area_names.assign(kMaxSlots, std::string());
        for (int i = 0; i < kMaxSlots; i++) {
            uint32_t rgb = page::Page::kUnknown;
            g_page.originals[size_t(i)] = m->original(Slot(i), casual, rgb) ? rgb : page::Page::kUnknown;
        }
        for (const link_model::Row& r : m->rows[casual ? 1 : 0]) g_page.areas.push_back(r.slot), g_page.area_names[size_t(r.slot)] = r.label;
        LOG("[appearance] %s: %zu parts of the %s clothes", m->name.c_str(), g_page.areas.size(), casual ? "casual" : "hero's");
    }
}
// (Dec 21 2026) whether Link wears the casual clothes: daPyFlg1_CASUAL_CLOTHES, bit 0x8 of Link + 0x3BC (the QoL mod's
// "Link's clothes" option flips the same bit)
int worn_clothes(Cpu* c) {  // 1 the casual ones, 0 the hero's, -1 no Link now
    const uint32_t play = call(c, kPlayFn), link = play ? ld32(play + kPlayer) : 0;
    if (link < mem::kMem2Start || link >= mem::kMem2End - 0x400 || (link & 3)) return -1;
    return ld32(link + 0x3BC) & 8 ? 1 : 0;
}
bool casual_clothes(Cpu* c) { return worn_clothes(c) == 1; }

void sound(Cpu* c, Sound s) {
    const char* label = nullptr;
    switch (s) {
    case Sound::Cursor: label = "SE_MENU_CURSOR"; break;
    case Sound::Change: label = "SE_MENU_OPTION_SWITCH"; break;
    case Sound::Decide: label = "SE_MENU_DECIDE_S"; break;
    case Sound::Cancel: case Sound::Blocked: label = "SE_MENU_CANCEL"; break;
    case Sound::Open: label = "SE_MENU_OPTION_IN"; break;
    default: break;
    }
    const auto& ui = story_notebook::game_ui();
    if (label && c && ui.sound) ui.sound(c, label);
}

// ---- (Dec 5 2026) the page's pictures: exported for painting, and the player's own drawn instead (ui_skin.h) ----
// Every box the page draws is written once a session to the card's ui-export/link-appearance folder as
// <name>_<w>x<h>.png at kSkinScale picture pixels per page unit, with layout-<view>.json (colors, outfits, mixer);
// build.py copies the folder to the PC. A picture in the mod's assets/ui (the edit folder on the card) named <name>.png,
// or <name>_<w>x<h>.png for that size only, is drawn instead of the game's piece, at the same scale. Read once a session.
constexpr float kSkinScale = 1.5f;  // a 1080p screen's pixels per page unit
std::map<std::string, std::shared_ptr<guestmods::hud::Pixels>> g_skin_files;  // by file name (null: none)
std::map<std::string, std::set<std::pair<int, int>>> g_skin_sizes;              // the sizes each box was drawn at
std::set<std::string> g_exported_views, g_exported_files;
// (build 18) the player's pictures read and decoded on a thread of their own as soon as the dyer's talk ends, so the
// page's first frame doesn't (log wwhd_2026-12-07_18-07-11: 608 ms and 170 ms frames as the page opened)
std::mutex g_preload_mu;
std::map<std::string, std::shared_ptr<guestmods::hud::Pixels>> g_preloaded;  // by file name (null: none)
void preload_skins() {
    static bool started = false;
    if (started) return;
    started = true;
    std::thread([] {
        const auto t0 = std::chrono::steady_clock::now();
        unsigned n = 0;
        for (const std::string& name : ui_skin::names()) {
            if (ui_skin::flipped(name)) continue;
            const std::string file = name + ".png";
            std::shared_ptr<guestmods::hud::Pixels> px;
            std::span<const uint8_t> bytes;
            if (guestbuiltin::package_file("builtin:link-appearance", "assets/ui/" + file, bytes)) {
                try {
                    px = std::make_shared<guestmods::hud::Pixels>(guestmods::hud::decode_png(bytes));
                    n++;
                } catch (const std::exception&) {
                    px.reset();  // (said when the page asks for it)
                }
            }
            std::lock_guard<std::mutex> l(g_preload_mu);
            g_preloaded.emplace(file, px);
        }
        LOG("[appearance] %u of your pictures read ahead in %lld ms", n,
            (long long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
    }).detach();
}
std::shared_ptr<guestmods::hud::Pixels> skin_file(const std::string& file) {
    auto it = g_skin_files.find(file);
    if (it != g_skin_files.end()) return it->second;
    {
        std::lock_guard<std::mutex> l(g_preload_mu);
        auto pre = g_preloaded.find(file);
        if (pre != g_preloaded.end() && pre->second) {
            LOG("[appearance] your picture assets/ui/%s (%ux%u) is drawn instead of the game's (read ahead)", file.c_str(), pre->second->width,
                pre->second->height);
            return g_skin_files[file] = pre->second;
        }
    }
    std::shared_ptr<guestmods::hud::Pixels> px;
    std::span<const uint8_t> bytes;
    if (guestbuiltin::package_file("builtin:link-appearance", "assets/ui/" + file, bytes)) {
        try {
            px = std::make_shared<guestmods::hud::Pixels>(guestmods::hud::decode_png(bytes));
            LOG("[appearance] your picture assets/ui/%s (%ux%u) is drawn instead of the game's", file.c_str(), px->width, px->height);
        } catch (const std::exception& e) {
            LOG("[appearance] assets/ui/%s is not used: %s", file.c_str(), e.what());
            px.reset();
        }
    }
    g_skin_files[file] = px;
    return px;
}
// the player's picture for a box drawn at w x h picture pixels: the one of that size first; then (Dec 8 2026) the
// player's size-named picture of this box nearest that size, within 12 % each way (so cursor_603x108.png serves the
// mixer's pulsing cursor, 597x102 to 609x114, and never the colors view's, about 603x84); then <name>.png.
// (build 30) The size-named files come from ONE listing of assets/ui (the NRO's and the edit folder's), made when the
// page opens: build 29 tried every size within 6 pixels by name, 169 lookups on the SD card for each new size (the
// cursor pulses through dozens), which was the massive stutter as the page's pictures appeared
std::set<std::string> g_told_near;
std::map<std::string, std::vector<std::pair<int, int>>> g_sized_files;  // box name -> sizes it has a file for
bool g_sized_listed = false;
void list_sized_files() {
    g_sized_files.clear();
    for (const std::string& f : guestbuiltin::package_names("builtin:link-appearance", "assets/ui")) {
        const size_t us = f.rfind('_'), dot = f.rfind(".png");
        if (us == std::string::npos || dot == std::string::npos || dot != f.size() - 4 || us > dot) continue;
        int w = 0, h = 0;
        if (sscanf(f.substr(us + 1).c_str(), "%dx%d", &w, &h) != 2 || w <= 0 || h <= 0) continue;
        g_sized_files[f.substr(0, us)].push_back({w, h});
    }
    g_sized_listed = true;
    size_t n = 0;
    for (const auto& [k, v] : g_sized_files) n += v.size();
    LOG("[appearance] your size-named pictures: %zu file(s) for %zu picture(s)", n, g_sized_files.size());
}
std::shared_ptr<guestmods::hud::Pixels> skin_for(const std::string& name, int w, int h) {
    if (!ui_skin::skinnable(name)) return nullptr;
    if (!g_sized_listed) list_sized_files();
    std::shared_ptr<guestmods::hud::Pixels> best;
    std::pair<int, int> best_size{0, 0};
    float best_off = 1e9f;
    auto it = g_sized_files.find(name);
    if (it != g_sized_files.end())
        for (const auto& [fw, fh] : it->second) {
            if (fw == w && fh == h) {
                if (auto p = skin_file(ui_skin::file_name(name, w, h))) return p;
                continue;
            }
            if (std::fabs(std::log(float(fw) / float(w))) >= 0.12f || std::fabs(std::log(float(fh) / float(h))) >= 0.12f) continue;
            const float off = std::fabs(std::log(float(fw) / float(w))) + std::fabs(std::log(float(fh) / float(h)));
            if (off >= best_off) continue;
            if (auto p = skin_file(ui_skin::file_name(name, fw, fh))) best = p, best_off = off, best_size = {fw, fh};
        }
    if (best) {
        const std::string key = name + ":" + std::to_string(best_size.first) + "x" + std::to_string(best_size.second);
        if (g_told_near.insert(key).second)
            LOG("[appearance] %s drawn at %dx%d: your %s is used (the nearest size within 12%%)", name.c_str(), w, h,
                ui_skin::file_name(name, best_size.first, best_size.second).c_str());
        return best;
    }
    return skin_file(name + ".png");
}
std::shared_ptr<guestmods::hud::Pixels> cursor_picture();
// (Dec 20 2026) the colour popup's fill pictures, made here at the size drawn: "bar-gen-rainbow" (hue 0 to 359 left
// to right, solid) and "bar-gen-ramp" (white, see-through at the left to solid at the right: tinted with a colour
// over another it blends straight from one to the other)
bool generated_bar(const std::string& box) {
    return box == "nb:bar-gen-rainbow" || box == "nb:bar-gen-ramp" || box == "bar-gen-rainbow" || box == "bar-gen-ramp";
}
std::shared_ptr<guestmods::hud::Image> generated_bar_picture(const std::string& name, int w, int h) {
    w = std::clamp(w, 2, 4096), h = std::clamp(h, 1, 4096);
    auto out = std::make_shared<guestmods::hud::Image>();
    out->width = uint32_t(w), out->height = uint32_t(h);
    out->rgba.assign(size_t(w) * h * 4, 0);
    const bool rainbow = name == "bar-gen-rainbow";
    for (int x = 0; x < w; x++) {
        const float t = float(x) / float(w - 1);
        uint8_t px[4] = {255, 255, 255, uint8_t(std::lround(t * 255))};
        if (rainbow) {
            const uint32_t rgb = page::Page::hsb_rgb(int(std::lround(t * 359)), 100, 100);
            px[0] = uint8_t(rgb >> 16), px[1] = uint8_t(rgb >> 8), px[2] = uint8_t(rgb), px[3] = 255;
        }
        for (int y = 0; y < h; y++) std::copy_n(px, 4, &out->rgba[(size_t(y) * w + x) * 4]);
    }
    static bool logged[2] = {false, false};
    if (!logged[rainbow]) {
        logged[rainbow] = true;
        LOG("[appearance] %s made at %dx%d (the colour popup's bar fill)", name.c_str(), w, h);
    }
    return out;
}
bool has_skin(const std::string& box) {
    if (generated_bar(box)) return true;  // (Dec 20 2026)
    // (Dec 9 2026) the cursor's brackets come from cursor.png (any of its size-named ones too)
    if (box.rfind("nb:cursor-", 0) == 0 || box.rfind("cursor-", 0) == 0) return cursor_picture() != nullptr;
    const std::string name = ui_skin::flip_source(box.rfind("nb:", 0) == 0 ? box.substr(3) : box);
    if (!ui_skin::skinnable(name)) return false;
    if (skin_file(name + ".png")) return true;
    if (!g_sized_listed) list_sized_files();  // (build 30) from the one listing, not a lookup per size drawn
    auto it = g_sized_files.find(name);
    return it != g_sized_files.end() && !it->second.empty();
}
// (Dec 6 2026) the fill picture's first and last column that isn't transparent, as parts of its width (the bar's
// value runs between them: the fill sits inside the track's frame)
bool fill_span(const std::string& box, float& from, float& to) {
    const std::string name = box.rfind("nb:", 0) == 0 ? box.substr(3) : box;
    static std::map<std::string, std::pair<float, float>> spans;
    auto it = spans.find(name);
    if (it == spans.end()) {
        std::pair<float, float> span{0.0f, 1.0f};
        if (const auto p = skin_file(name + ".png"); p && p->width) {
            int first = -1, last = -1;
            for (uint32_t x = 0; x < p->width; x++)
                for (uint32_t y = 0; y < p->height; y++)
                    if (p->rgba[(size_t(y) * p->width + x) * 4 + 3]) {
                        if (first < 0) first = int(x);
                        last = int(x);
                        break;
                    }
            if (first >= 0) span = {float(first) / float(p->width), float(last + 1) / float(p->width)};
            LOG("[appearance] %s.png: the fill runs from %.1f%% to %.1f%% of its width", name.c_str(), 100 * span.first, 100 * span.second);
        }
        it = spans.emplace(name, span).first;
    }
    from = it->second.first, to = it->second.second;
    return true;
}
// (Dec 14 2026) a picture of the player's: its size on the page, and for the colour popup's panel its pill and panel
// (rows of its drawn pixels: the narrow stem splits it in two; the pill is the smaller band). Worked out once a picture
std::shared_ptr<guestmods::hud::Pixels> any_skin(const std::string& name) {
    if (auto p = skin_file(name + ".png")) return p;
    if (!g_sized_listed) list_sized_files();
    auto it = g_sized_files.find(name);
    if (it != g_sized_files.end())
        for (const auto& [w, h] : it->second)
            if (auto p = skin_file(ui_skin::file_name(name, w, h))) return p;
    return nullptr;
}
bool picture_shape(const std::string& box, page::Page::PictureShape& out) {
    const std::string name = box.rfind("nb:", 0) == 0 ? box.substr(3) : box;
    static std::map<const guestmods::hud::Pixels*, page::Page::PictureShape> known;
    const auto p = any_skin(name);
    if (!p || !p->width || !p->height) return false;
    auto it = known.find(p.get());
    if (it != known.end()) {
        out = it->second;
        return true;
    }
    page::Page::PictureShape s;
    const int w = int(p->width), h = int(p->height);
    s.w = float(w) / kSkinScale, s.h = float(h) / kSkinScale;
    if (name == "hex-panel-popup" || name == "hex-panel-above-popup") {
        // each row's drawn width (alpha over half)
        std::vector<int> across(size_t(h), 0);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) across[size_t(y)] += p->rgba[(size_t(y) * w + x) * 4 + 3] > 128;
        const int narrow = std::max(2, w / 10);
        // the bands of wide rows, in order
        std::vector<std::pair<int, int>> bands;
        for (int y = 0; y < h; y++) {
            if (across[size_t(y)] < narrow) continue;
            if (!bands.empty() && bands.back().second == y - 1) bands.back().second = y;
            else bands.push_back({y, y});
        }
        if (bands.size() == 2) {
            const auto tall = [](const std::pair<int, int>& b) { return b.second - b.first; };
            const bool top_pill = tall(bands[0]) < tall(bands[1]);
            const auto pill = top_pill ? bands[0] : bands[1], panel = top_pill ? bands[1] : bands[0];
            int x0 = w, x1 = -1;
            for (int y = pill.first; y <= pill.second; y++)
                for (int x = 0; x < w; x++)
                    if (p->rgba[(size_t(y) * w + x) * 4 + 3] > 128) x0 = std::min(x0, x), x1 = std::max(x1, x);
            if (x1 >= x0) {
                s.bands = true;
                s.pill_x0 = float(x0) / kSkinScale, s.pill_x1 = float(x1 + 1) / kSkinScale;
                s.pill_y0 = float(pill.first) / kSkinScale, s.pill_y1 = float(pill.second + 1) / kSkinScale;
                s.panel_y0 = float(panel.first) / kSkinScale, s.panel_y1 = float(panel.second + 1) / kSkinScale;
            }
        }
        if (s.bands)
            LOG("[appearance] %s (%dx%d): pill x %.0f-%.0f y %.0f-%.0f, panel y %.0f-%.0f (picture pixels)", name.c_str(), w, h,
                s.pill_x0 * kSkinScale, s.pill_x1 * kSkinScale, s.pill_y0 * kSkinScale, s.pill_y1 * kSkinScale, s.panel_y0 * kSkinScale,
                s.panel_y1 * kSkinScale);
        else
            LOG("[appearance] %s (%dx%d): no pill and panel found (wanted two wide bands joined by a narrow stem): the built-in "
                "places are used", name.c_str(), w, h);
    }
    known[p.get()] = s;
    out = s;
    return true;
}
// (Dec 9 2026) the cursor's picture: cursor.png, else the player's first size-named cursor picture
std::shared_ptr<guestmods::hud::Pixels> cursor_picture() {
    if (auto p = skin_file("cursor.png")) return p;
    if (!g_sized_listed) list_sized_files();
    auto it = g_sized_files.find("cursor");
    if (it != g_sized_files.end())
        for (const auto& [w, h] : it->second)
            if (auto p = skin_file(ui_skin::file_name("cursor", w, h))) return p;
    return nullptr;
}
// each bracket of it: the box around the drawn (not transparent) pixels in its quarter of the picture
struct CursorCorner {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;  // picture pixels, x1 / y1 past the last
    bool ok = false;
};
std::array<CursorCorner, 4> cursor_corners(const guestmods::hud::Pixels& p) {
    static const guestmods::hud::Pixels* seen = nullptr;
    static std::array<CursorCorner, 4> c;
    if (seen == &p) return c;
    seen = &p;
    const int w = int(p.width), h = int(p.height), hw = w / 2, hh = h / 2;
    for (int q = 0; q < 4; q++) {
        const int ax = (q & 1) ? hw : 0, bx = (q & 1) ? w : hw, ay = (q & 2) ? hh : 0, by = (q & 2) ? h : hh;
        CursorCorner k{bx, by, ax, ay, false};
        for (int y = ay; y < by; y++)
            for (int x = ax; x < bx; x++)
                if (p.rgba[(size_t(y) * w + x) * 4 + 3]) k.x0 = std::min(k.x0, x), k.y0 = std::min(k.y0, y), k.x1 = std::max(k.x1, x + 1), k.y1 = std::max(k.y1, y + 1), k.ok = true;
        c[size_t(q)] = k;
    }
    LOG("[appearance] cursor.png (%ux%u): its brackets %dx%d, %dx%d, %dx%d, %dx%d pixels, drawn at their own size", p.width, p.height,
        c[0].x1 - c[0].x0, c[0].y1 - c[0].y0, c[1].x1 - c[1].x0, c[1].y1 - c[1].y0, c[2].x1 - c[2].x0, c[2].y1 - c[2].y0,
        c[3].x1 - c[3].x0, c[3].y1 - c[3].y0);
    return c;
}
bool cursor_corner(int q, float& w, float& h, float& dx, float& dy) {
    const auto p = cursor_picture();
    if (!p || q < 0 || q > 3) return false;
    const CursorCorner k = cursor_corners(*p)[size_t(q)];
    if (!k.ok) return false;
    w = float(k.x1 - k.x0) / kSkinScale, h = float(k.y1 - k.y0) / kSkinScale;
    dx = float((q & 1) ? int(p->width) - k.x1 : k.x0) / kSkinScale, dy = float((q & 2) ? int(p->height) - k.y1 : k.y0) / kSkinScale;
    return true;
}
// one bracket's pixels, scaled whole to w x h
std::shared_ptr<guestmods::hud::Image> cursor_piece(const std::string& name, int w, int h) {
    const auto p = cursor_picture();
    const int q = name == "cursor-tl" ? 0 : name == "cursor-tr" ? 1 : name == "cursor-bl" ? 2 : 3;
    if (!p) return nullptr;
    const CursorCorner k = cursor_corners(*p)[size_t(q)];
    if (!k.ok) return nullptr;
    const int cw = k.x1 - k.x0, ch = k.y1 - k.y0;
    std::vector<uint8_t> cut(size_t(cw) * ch * 4);
    for (int y = 0; y < ch; y++)
        std::copy_n(&p->rgba[(size_t(k.y0 + y) * p->width + k.x0) * 4], size_t(cw) * 4, &cut[size_t(y) * cw * 4]);
    return ui_skin::scaled(cut.data(), cw, ch, w, h);
}
void hook_skins() {
    static bool done = false;
    if (done) return;
    done = true;
    g_look.has_custom = has_skin;
    page::Page::has_picture = has_skin;  // (Dec 6 2026) the mixer's bars
    page::Page::fill_span = fill_span;
    page::Page::cursor_corner = cursor_corner;  // (Dec 9 2026) the cursor's brackets
    page::Page::picture_shape = picture_shape;  // (Dec 14 2026) the colour popup's pictures at their own size
    g_look.box_resolution = [](const std::string& box) { return has_skin(box) ? kSkinScale : 0.75f; };
    g_look.custom = [](const std::string& box, int w, int h) -> std::shared_ptr<guestmods::hud::Image> {
        const std::string name = box.rfind("nb:", 0) == 0 ? box.substr(3) : box;
        if (name.rfind("cursor-", 0) == 0) return cursor_piece(name, w, h);  // (Dec 9 2026)
        if (generated_bar(name)) return generated_bar_picture(name, w, h);  // (Dec 20 2026)
        bool left_right = true;
        const auto p = skin_for(ui_skin::flip_source(name, &left_right), w, h);
        if (!p) return nullptr;
        // (Dec 6 2026) the L shoulder button, the left arrow, the upper scroll arrow: the picture turned round here
        if (const int q = ui_skin::quarter_turn(name)) {  // (Dec 21 2026) the scroll arrows
            const auto turned = ui_skin::turn(p->rgba.data(), int(p->width), int(p->height), q > 0);
            return ui_skin::scaled(turned.data(), int(p->height), int(p->width), w, h);
        }
        if (ui_skin::flipped(name)) {
            const auto turned = ui_skin::flip(p->rgba.data(), int(p->width), int(p->height), left_right);
            return ui_skin::scaled(turned.data(), int(p->width), int(p->height), w, h);
        }
        // (Dec 6 2026) round and pointed pictures scaled whole, the others as nine pieces
        if (ui_skin::whole(name)) return ui_skin::scaled(p->rgba.data(), int(p->width), int(p->height), w, h);
        return ui_skin::nine_slice(p->rgba.data(), int(p->width), int(p->height), w, h);
    };
}
// the boxes of this view, written once a session (the cursor once a view: it pulses)
void export_skins(const std::vector<Command>& cmds) {
    namespace style = story_notebook::style;
    const std::string view = g_page.mixing() ? "mixer" : g_page.tab() == page::kColorsTab ? "colors" : "outfits";
    std::vector<ui_skin::Placed> placed;
    for (const Command& c : cmds) {
        if (!style::marker(c)) continue;
        const std::string name = style::box_name(c.text).substr(3);
        if (!ui_skin::skinnable(name)) continue;  // (Dec 8 2026) the player-only pictures too: their sizes go into layout-*.json
        const int pw = int(std::lround(c.w * kSkinScale)), ph = int(std::lround(c.h * kSkinScale));
        if (name != "cursor") g_skin_sizes[name].insert({pw, ph});
        placed.push_back({name, c.x, c.y, c.w, c.h, pw, ph});
    }
    if (g_exported_views.count(view) || !g_look.art_ok) return;
    g_exported_views.insert(view);
    // (Dec 5 2026) composed and written on a worker thread, and only the pictures not on the card yet: the page opens
    // without a pause (written on the game's thread, the first open of each view stalled the game)
    const std::string dir = host::config_dir() + "/ui-export/link-appearance";
    std::vector<ui_skin::Placed> jobs;
    bool cursor = false;
    std::error_code ec;
    for (const ui_skin::Placed& b : placed) {
        if (ui_skin::player_only(b.name)) continue;  // no game art to export for them (their size is in the layout file)
        if (b.name == "cursor" && cursor) continue;
        cursor |= b.name == "cursor";
        const std::string file = ui_skin::file_name(b.name, b.pw, b.ph);
        if (g_exported_files.count(file)) continue;
        g_exported_files.insert(file);
        if (std::filesystem::exists(dir + "/" + file, ec)) continue;
        jobs.push_back(b);
    }
    auto art = std::make_shared<const story_notebook::style::Art>(g_look.art);
    std::thread([jobs, placed, view, dir, art] {
        namespace style = story_notebook::style;
        std::error_code ec2;
        std::filesystem::create_directories(dir, ec2);
        unsigned written = 0;
        for (const ui_skin::Placed& b : jobs) {
            std::shared_ptr<guestmods::hud::Image> img;
            if (b.name == "cursor") {
                Command m;
                m.kind = Command::Picture, m.text = "nb:cursor@" + std::to_string(int(b.w)) + "x" + std::to_string(int(b.h));
                m.x = b.x, m.y = b.y, m.w = b.w, m.h = b.h, m.rgba = 0xFFFFFFFF;
                std::vector<Command> shapes;
                style::shapes(m, shapes);
                img = ui_skin::paint_rects(shapes, b.x, b.y, kSkinScale, b.pw, b.ph);
            } else {
                img = style::compose(*art, "nb:" + b.name, b.pw, b.ph);
            }
            if (!img) continue;
            std::vector<uint8_t> png;
            if (!screenshot::encode_png_rgba(img->width, img->height, img->rgba.data(), png)) continue;
            std::ofstream f(dir + "/" + ui_skin::file_name(b.name, b.pw, b.ph), std::ios::binary);
            f.write(reinterpret_cast<const char*>(png.data()), std::streamsize(png.size()));
            written += f.good();
        }
        std::ofstream(dir + "/layout-" + view + ".json") << ui_skin::layout_json(view, placed);
        LOG("[appearance] the %s view's pictures: %u new ones written to ui-export/link-appearance (and layout-%s.json)", view.c_str(), written,
            view.c_str());
    }).detach();
}

// the menu art from the item screen (built with the stage; plain boxes when it can't be read); (build 18) also asked for
// as the walk to Link's spot begins, so the page's first frame needn't
void read_menu_art() {
    const auto& ui = story_notebook::game_ui();
    g_look.ui = &ui;
    const uint32_t ingame = ld32(kIngameUi);
    const uint32_t items = (ingame & 3) == 0 && ingame >= mem::kMem2Start && ingame < mem::kMem2End - 0x24C ? ld32(ingame + kUiItemScreen) : 0;
    if (ui.art && items && items != g_art_menu) {
        g_art_menu = items;
        std::string why;
        g_look.art_ok = ui.art(items, g_look.art, why);
        if (g_look.art_ok) story_notebook::style::trim_plates(g_look.art);
        g_look.forget_boxes();
        LOG("[appearance] menu art %s%s%s", g_look.art_ok ? "read" : "not read (plain boxes)", why.empty() ? "" : ": ", why.c_str());
    }
}

void publish(Cpu* c, std::vector<Command> cmds) {
    auto& store = guestmods::hud::store();
    if (cmds.empty()) {
        store.drop(kOwner);
        return;
    }
    const auto t0 = std::chrono::steady_clock::now();
    read_menu_art();
    const auto& ui = story_notebook::game_ui();
    if (ui.prompts) g_look.prompts = ui.prompts();
    hook_skins();
    export_skins(cmds);
    const auto t1 = std::chrono::steady_clock::now();
    g_look.load_glyphs(c, story_notebook::font::texts_of(cmds));
    const auto t2 = std::chrono::steady_clock::now();
    const uint32_t screen = 0;  // the TV: the page goes with Link in play
    const guestmods::hud::Handle list = store.begin(kOwner, screen);
    if (!list) return;
    std::vector<guestmods::hud::Handle> images;
    cmds = g_look.render(std::move(cmds), images, screen);
    {  // (build 18) where a slow frame of the page goes (the first ones after it opens)
        static int told = 0;
        const auto ms = [](auto a, auto b) { return (long long)std::chrono::duration_cast<std::chrono::milliseconds>(b - a).count(); };
        const auto t3 = std::chrono::steady_clock::now();
        if (ms(t0, t3) > 30 && told < 8) {
            told++;
            LOG("[appearance] a slow page frame: %lld ms (art and pictures %lld, glyphs %lld, composing %lld)", ms(t0, t3), ms(t0, t1), ms(t1, t2),
                ms(t2, t3));
        }
    }
    for (Command& k : cmds) k.anchor = guestmods::hud::Anchor::Right;  // (the page keeps to the picture's right edge: 4:3 to 32:9)
    g_look.append(list, cmds, images);
    // (Dec 7 2026) a page the HUD refused is not drawn at all: said once, so an invisible page shows in the log
    static bool told_refused = false;
    if (!store.commit(kOwner, list)) {
        if (!told_refused) LOG("[appearance] the page was not drawn: %s", store.error(kOwner).c_str());
        told_refused = true;
    } else {
        told_refused = false;
    }
}

// the close camera: in front of Link, a little to his side at first (the character he just talked to stands right in
// front of him; (this fork) mirrored, so it shows his left side), looking at his chest from a little above; the look point
// moved to the camera's right so Link stands
// left of the window. The right stick or L / R turn it around him (front and back); near his front it comes closer, so
// it passes between him and that character rather than behind her.
constexpr float kStartOrbit = -0.9f;  // radians from his heading ((this fork) his left side: mirrored)
constexpr double kPi = 3.14159265358979;
void place_camera(Cpu* c) {
    const double a = double(g_stage.heading) * kPi / 32768.0 + g_stage.orbit;
    const double fx = std::sin(a), fz = std::cos(a);
    const double off = std::fabs(std::remainder(double(g_stage.orbit), 2 * kPi));  // 0: straight in front of him
    const double dist = off >= 1.0 ? 205 : 95 + 110 * off;
    const double eye_up = 66, look_up = 44, shift = 50 * dist / 205;
    const double rx = fz, rz = -fx;  // the camera's right (it looks along -f)
    const double eye[3] = {g_stage.link[0] + fx * dist, g_stage.link[1] + eye_up, g_stage.link[2] + fz * dist};
    const double ctr[3] = {g_stage.link[0] + rx * shift, g_stage.link[1] + look_up, g_stage.link[2] + rz * shift};
    for (int i = 0; i < 3; i++) stf32(g_stage.scratch + 4 * i, float(ctr[i])), stf32(g_stage.scratch + 12 + 4 * i, float(eye[i]));
    call(c, kSetCamera, {g_stage.camera, g_stage.scratch, g_stage.scratch + 12});
}

// (build 18) the light test: while the page is open at Link's spot, a white point light of the port's own (the game's
// LIGHT_INFLUENCE, game_lights.h: the kind the lamps and the dyer's PortLight1 are) just above Link, in front of him,
// to see whether such a light gives him the bright cel-shading band. WWHD_APPEARANCE_LIGHT=0 in settings.ini [dev]
// leaves it out; WWHD_APPEARANCE_LIGHT_POWER (default 400) and WWHD_APPEARANCE_LIGHT_COLOUR (r,g,b, default
// 800,800,800; the lamps hold 600,400,120) change it. The game's environment-light words it changes are logged.
const uint32_t kPlightSet = GC(0x025564B4), kPlightCut = GC(0x0255A374), kLightCt = GC(0x025637D4);
const uint32_t kEnvLight = GD(0x10475A68);  // g_env_light (cloud_proto.cpp)
constexpr uint32_t kEnvBytes = 0x2000;
// (build 19) Alec (18:42): the point light lit Link brightly but not with the sun's cel band. The game turns an
// actor's toon light toward a point light near it (settingTevStruct_plightcol_plus moves the tevstr's light position,
// interp_fx.cpp) and adds its colour: from in front and above, every side the camera sees was lit and washed out. The
// band in his sunlit screenshot is the sun's, where the HD's shadow map doesn't cover him; his spot is in the tree's
// shadow. So now, while the page is open at the spot, the sun's shadow map is left out (shadow_switch.h:
// WWHD_APPEARANCE_SHADOWS=1 in settings.ini [dev] keeps it), and the point light is off unless WWHD_APPEARANCE_LIGHT=1.
// Where the sun stands against the shot is logged, for turning his light next.
struct LightTest {
    bool on = false;        // the point light
    bool shadows = false;   // the shadow map left out
    int passes = 0;
    std::vector<uint32_t> before;
} g_light;
uint32_t light_record() { return game_lights::memory() ? game_lights::memory() + (game_lights::kSlots - 1) * game_lights::kRecordBytes : 0; }
void key_off();
void aim_off();
void key_finish();
void aim_finish();
std::atomic<float> g_glide_light{-1.0f};  // (build 34) see ease_raw_locked
void ease_begin(int dir);
void ease_stop();
void ease_set_secs(float s);
void light_on(Cpu* c, uint32_t play, uint32_t link);
// (build 26) the page closing: the light eases back (key_after and dKyr_sun_move carry it on after the page and let
// go at the end); `at_once` when the scene itself goes (the stage stopped without the page's own close)
void night_light_cut(Cpu* c, const char* why);
void light_off(Cpu* c, bool at_once = false) {
    g_glide_light.store(-1.0f, std::memory_order_relaxed);  // (build 34) the next opening starts its own
    if (at_once) night_light_cut(c, "the scene went");  // (build 36) else it fades out with the ease (night_light_service)
    if (at_once) {
        ease_stop();
        key_finish();
        aim_finish();
    } else {
        ease_begin(-1);
        key_off();
        aim_off();
    }
    if (g_light.shadows) {
        shadow_switch::off = false;
        g_light.shadows = false;
        LOG("[appearance] light test: the sun's shadow map is back (%u of its draws were left out)", shadow_switch::left_out.load());
    }
    if (!g_light.on) return;
    call(c, kPlightCut, {light_record()});
    g_light.on = false;
    LOG("[appearance] light test: the light over Link off");
}
float wrap_pi(float a) { return float(std::remainder(double(a), 2 * kPi)); }
// where the sun (or the moon) stands against the shot and Link: the sun packet's position (g_env_light +0xA34, its
// +0x98: 8000 units from the camera's eye toward it, interp.cpp) from the drawn eye (the camera at play +0x5AF8, +0xDC)
void log_sun(uint32_t play, uint32_t link) {
    const uint32_t cam = ld32(play + 0x5AF8);
    const float t = float(ldf32(kEnvLight + 0x1020));  // the clock in degrees (15 an hour)
    const int minutes = std::isfinite(t) ? int(std::fmod(std::fmod(t, 360.0f) + 360.0f, 360.0f) * 4) : 0;
    const uint32_t sun = ld32(kEnvLight + 0xA34);
    if (!cam || !sun) {
        LOG("[appearance] light test: no sun to measure (time %02d:%02d)", minutes / 60, minutes % 60);
        return;
    }
    float d[3];
    for (int i = 0; i < 3; i++) d[i] = float(ldf32(sun + 0x98 + 4 * uint32_t(i))) - float(ldf32(cam + 0xDC + 4 * uint32_t(i)));
    const float up = std::atan2(d[1], std::hypot(d[0], d[2])) * 180 / float(kPi), az = std::atan2(d[0], d[2]);
    const float view = std::atan2(g_stage.shot_look[0] - g_stage.shot_eye[0], g_stage.shot_look[2] - g_stage.shot_eye[2]);
    const float heading = float(int16_t(ld16(link + kAngleY))) * float(kPi) / 32768.0f;
    LOG("[appearance] light test: the sun (or moon) is %.0f degrees up, %.0f degrees round from where the camera looks "
        "(0: behind Link, 180: behind the camera, plus: to the right), %.0f from where Link faces (0: in front of him); time %02d:%02d",
        up, wrap_pi(az - view) * 180 / kPi, wrap_pi(az - heading) * 180 / kPi, minutes / 60, minutes % 60);
}
// (build 20) Link's own light while the page is open at his spot. Alec (19:22): turning the tree's shadow off is
// not enough (at 12:00 the sun was 57 degrees up and 17 degrees from where the camera looks: behind Link, log
// wwhd_2026-12-07_19-25-26); he wants it from slightly to the camera's right, about 3/4 of Link lit and 1/4 in
// shade (19:30). Each actor's light state (dKy_tevstr_c, actor +0x110, interp.cpp) holds the world position its
// toon light comes from (+0x84, which settingTevStruct_plightcol_plus eases toward a near point light, interp_fx.cpp).
// After settingTevStruct sets Link's (tev_hook.h), that position is put far off in the wanted direction, so only his
// light changes: the sun's colour, the time and everything else stay the game's. The game's copy in camera space
// (+0x0) is written too when the first call shows it is the world one turned by the view matrix (view +0x1E4).
// WWHD_APPEARANCE_KEY=<round>,<up> in degrees (default 45,40: round from the camera to its right; negative: its
// left); WWHD_APPEARANCE_KEY=0 leaves Link's light alone.
constexpr uint32_t kTevstr = 0x110, kTevLightWorld = 0x84, kTevLightView = 0x0;
// (build 26) Alec (Dec 8 15:05): the change of light must not snap; the scene's light shifts smoothly to the page's
// light and back. One ease for both Link's light and the sun: 0 = the game's, 1 = the page's, eased in and out
// (smoothstep) over WWHD_APPEARANCE_LIGHT_EASE seconds (default 1.6, the camera's swing). light_on starts it toward
// 1, light_off back toward 0 (from wherever it is); at 0 the page's light lets go (key_finish, aim_finish)
struct LightEase {
    std::mutex m;
    std::chrono::steady_clock::time_point start{};
    float from = 0, secs = 1.6f;
    int dir = 0;  // +1 toward the page's light, -1 back to the game's, 0 still
} g_ease;
// (build 34) while the page opens, the light follows the camera's swing itself (glide_pass sets this, 0..1; -1 = the
// clock as before): Alec's 20:04 video showed every shadow switching in one frame as the dyer's talk ended, before
// Link moved. Now the light and the shadows change step by step with the camera, done when it arrives
float ease_raw_locked() {
    if (g_ease.dir > 0) {
        const float g = g_glide_light.load(std::memory_order_relaxed);
        if (g >= 0) return std::clamp(g, 0.0f, 1.0f);
    }
    if (g_ease.dir == 0) return g_ease.from;
    const float el = std::chrono::duration<float>(std::chrono::steady_clock::now() - g_ease.start).count();
    return std::clamp(g_ease.from + float(g_ease.dir) * el / std::max(0.05f, g_ease.secs), 0.0f, 1.0f);
}
void ease_begin(int dir) {
    std::lock_guard<std::mutex> lock(g_ease.m);
    const float now = ease_raw_locked();
    if (const char* e = getenv("WWHD_APPEARANCE_LIGHT_EASE")) g_ease.secs = std::max(0.0f, float(atof(e)));
    g_ease.from = g_ease.secs <= 0 ? (dir > 0 ? 1.0f : 0.0f) : now;
    g_ease.start = std::chrono::steady_clock::now();
    g_ease.dir = dir;
}
void ease_set_secs(float s) {
    std::lock_guard<std::mutex> lock(g_ease.m);
    if (!getenv("WWHD_APPEARANCE_LIGHT_EASE")) g_ease.secs = std::max(0.05f, s);
}
void ease_stop() {
    std::lock_guard<std::mutex> lock(g_ease.m);
    g_ease.from = 0, g_ease.dir = 0;
}
// the eased amount of the page's light (0..1) and whether it is on its way back to the game's
float ease_now(bool* closing = nullptr) {
    std::lock_guard<std::mutex> lock(g_ease.m);
    const float r = ease_raw_locked();
    if (closing) *closing = g_ease.dir < 0;
    return r * r * (3 - 2 * r);
}
// (build 27, v41 export) YOUR Sun light LinkLight: the direction from Link toward the light, game axes (read_spot)
struct SpotLight { bool has = false, has_at = false; float dir[3] = {}, at[3] = {}; } g_spot_light;  // (build 33) at: where LinkLight stands
struct KeyLight {
    std::atomic<bool> on{false};
    uint32_t link = 0, play = 0;
    float world[3] = {};
    int calls = 0, view_calls = 0;
    bool checked = false, view_too = false;
} g_key;
// (build 24) Link's light in the copy his shading reads. Builds 20 to 23 wrote only the world copy (+0x84): the camera
// copy (+0x0) never matched play +0x5FA4's matrix (+0x1E4), so it was left as the game's, and in Alec's 01:00 video
// nothing on Link's front changed in any test. The log's numbers: the camera copy is the world one seen from the
// shot's eye ((23841, 77782, -155024) less the eye (3135, 508, -201388) turned about the up axis is (-15079, 77274,
// -48488): same length, same height). So now, at each call, the matrix that turns the game's own world copy into its
// camera copy is found (j3dSys's view matrix GD 104B45F8, then play's +0x1E4, each as it is and transposed; else
// the turn about the up axis that maps them, from the camera's eye play +0x5AF8 +0xDC) and Link's light goes into
// both copies through it. Logged once: which one matched and how close
const uint32_t kJ3dView = GD(0x104B45F8);
bool key_view(uint32_t tevstr, const float w[3], float out[3], int& how) {
    float gw[3], gv[3];
    for (int i = 0; i < 3; i++)
        gw[i] = float(ldf32(tevstr + kTevLightWorld + 4 * uint32_t(i))), gv[i] = float(ldf32(tevstr + kTevLightView + 4 * uint32_t(i)));
    const float size = std::hypot(std::hypot(gv[0], gv[1]), gv[2]);
    if (!(size > 1)) return false;
    auto close = [&](const float t[3]) { return std::hypot(std::hypot(t[0] - gv[0], t[1] - gv[1]), t[2] - gv[2]) < size * 0.02f; };
    const uint32_t pv = ld32(g_key.play + 0x5FA4);
    const uint32_t mats[2] = {kJ3dView, pv ? pv + 0x1E4 : 0};
    for (int k = 0; k < 4; k++) {
        const uint32_t a = mats[k / 2];
        if (!a) continue;
        float m[12];
        for (int i = 0; i < 12; i++) m[i] = float(ldf32(a + 4 * uint32_t(i)));
        const bool tr = k % 2;
        auto turn = [&](const float v[3], float o[3]) {
            for (int r = 0; r < 3; r++)
                o[r] = (tr ? m[r] * v[0] + m[4 + r] * v[1] + m[8 + r] * v[2] : m[r * 4] * v[0] + m[r * 4 + 1] * v[1] + m[r * 4 + 2] * v[2]) + m[r * 4 + 3];
        };
        float t[3];
        turn(gw, t);
        if (!close(t)) continue;
        turn(w, out);
        how = k;
        return true;
    }
    // the turn about the up axis from the eye
    const uint32_t cam = ld32(g_key.play + 0x5AF8);
    if (!cam) return false;
    float e[3], u[3];
    for (int i = 0; i < 3; i++) e[i] = float(ldf32(cam + 0xDC + 4 * uint32_t(i))), u[i] = gw[i] - e[i];
    const float uh = std::hypot(u[0], u[2]), vh = std::hypot(gv[0], gv[2]);
    if (!(uh > 1) || std::fabs(uh - vh) > size * 0.02f || std::fabs(u[1] - gv[1]) > size * 0.02f) return false;
    const float a = std::atan2(u[2], u[0]) - std::atan2(gv[2], gv[0]);
    const float c = std::cos(a), s = std::sin(a);
    const float d[3] = {w[0] - e[0], w[1] - e[1], w[2] - e[2]};
    out[0] = d[0] * c + d[2] * s, out[1] = d[1], out[2] = -d[0] * s + d[2] * c;
    // (the same turn on the game's own: it must give its camera copy back)
    const float t[3] = {u[0] * c + u[2] * s, u[1], -u[0] * s + u[2] * c};
    if (!close(t)) return false;
    how = 4;
    return true;
}
void key_finish();
void key_after(uint32_t /*type*/, uint32_t pos, uint32_t tevstr) {
    if (!g_key.on.load(std::memory_order_relaxed)) return;
    const uint32_t link = g_key.link;
    if (!link || (tevstr != link + kTevstr && pos != link + kPos)) return;
    // (build 26) eased: the game's light (as settingTevStruct just set it) moved toward Link's light by the ease
    bool closing = false;
    const float e = ease_now(&closing);
    if (closing && e <= 0) {
        key_finish();
        return;
    }
    float w[3];
    for (int i = 0; i < 3; i++) {
        const float gw = float(ldf32(tevstr + kTevLightWorld + 4 * uint32_t(i)));
        w[i] = std::isfinite(gw) ? gw + (g_key.world[i] - gw) * e : g_key.world[i];
    }
    float v[3];
    int how = -1;
    const bool view = key_view(tevstr, w, v, how);
    if (!g_key.checked) {
        g_key.checked = true;
        float w[3], gv[3];
        for (int i = 0; i < 3; i++)
            w[i] = float(ldf32(tevstr + kTevLightWorld + 4 * uint32_t(i))), gv[i] = float(ldf32(tevstr + kTevLightView + 4 * uint32_t(i)));
        static const char* const kHow[] = {"j3dSys's view matrix", "j3dSys's view matrix, transposed", "play's +0x1E4 matrix",
                                           "play's +0x1E4 matrix, transposed", "the turn about the up axis from the camera's eye"};
        LOG("[appearance] Link's light: his light state at %08X (%s); the game's light at world (%.0f, %.0f, %.0f), camera (%.0f, %.0f, %.0f); %s",
            tevstr, tevstr == link + kTevstr ? "Link +0x110" : "found by his position", w[0], w[1], w[2], gv[0], gv[1], gv[2],
            view ? (std::string("the camera copy written too, through ") + kHow[how]).c_str()
                 : "NO way found from the world copy to the camera copy: only the world one written");
        if (view) LOG("[appearance] Link's light: written at world (%.0f, %.0f, %.0f), camera (%.0f, %.0f, %.0f)", g_key.world[0], g_key.world[1],
                      g_key.world[2], v[0], v[1], v[2]);
    }
    for (int i = 0; i < 3; i++) stf32(tevstr + kTevLightWorld + 4 * uint32_t(i), w[i]);
    if (view) {
        for (int i = 0; i < 3; i++) stf32(tevstr + kTevLightView + 4 * uint32_t(i), v[i]);
        g_key.view_calls++;
    }
    g_key.calls++;
}
void key_on(uint32_t play, uint32_t link) {
    float round_deg = 45, up_deg = 40;
    if (const char* e = getenv("WWHD_APPEARANCE_KEY")) {
        if (std::strcmp(e, "0") == 0) {
            LOG("[appearance] Link's light: the game's (WWHD_APPEARANCE_KEY=0)");
            return;
        }
        sscanf(e, "%f,%f", &round_deg, &up_deg);
    }
    // from Link toward the camera (the shot's eye), turned toward the camera's right (place_camera: looking along -f,
    // its right is (f.z, -f.x))
    const float lx = float(ldf32(link + kPos)), ly = float(ldf32(link + kPos + 4)), lz = float(ldf32(link + kPos + 8));
    float fx = g_stage.shot_eye[0] - lx, fz = g_stage.shot_eye[2] - lz;
    const float d = std::hypot(fx, fz);
    if (d < 1) return;
    fx /= d, fz /= d;
    const float a = round_deg * float(kPi) / 180, u = up_deg * float(kPi) / 180;
    const float hx = fx * std::cos(a) + fz * std::sin(a), hz = fz * std::cos(a) - fx * std::sin(a);
    constexpr float kFar = 10000;  // far off, as the sun's is (a near point would light him unevenly from head to feet)
    g_key.world[0] = lx + hx * std::cos(u) * kFar, g_key.world[1] = ly + 44 + std::sin(u) * kFar, g_key.world[2] = lz + hz * std::cos(u) * kFar;
    if (g_spot_light.has) {  // (build 27) YOUR LinkLight wins
        for (int i = 0; i < 3; i++) g_key.world[i] = (i == 0 ? lx : i == 1 ? ly + 44 : lz) + g_spot_light.dir[i] * kFar;
        const float t[3] = {fx, 0, fz};
        const float upd = std::asin(std::clamp(g_spot_light.dir[1], -1.0f, 1.0f)) * 180 / float(kPi);
        const float fl = std::hypot(g_spot_light.dir[0], g_spot_light.dir[2]);
        const float to_cam = fl > 1e-4f ? std::acos(std::clamp((g_spot_light.dir[0] * t[0] + g_spot_light.dir[2] * t[2]) / fl, -1.0f, 1.0f)) * 180 / float(kPi) : 0.0f;
        LOG("[appearance] Link's light: from your LinkLight (%.3f, %.3f, %.3f): %.0f degrees up, %.0f degrees round from the camera's side%s", g_spot_light.dir[0],
            g_spot_light.dir[1], g_spot_light.dir[2], upd, to_cam, to_cam > 90 ? " (BEHIND Link as the camera sees him)" : "");
    }
    g_key.link = link, g_key.play = play, g_key.calls = 0, g_key.view_calls = 0, g_key.checked = false;
    tev_hook::after = key_after;
    g_key.on = true;
    if (!g_spot_light.has)
    LOG("[appearance] Link's light: from %.0f degrees round to the camera's %s, %.0f degrees up (no LinkLight; WWHD_APPEARANCE_KEY=<round>,<up>)",
        std::fabs(round_deg), round_deg >= 0 ? "right" : "left", up_deg);
}
// (build 26) at the end of the ease back (or at once when the scene goes): the game's light again
void key_finish() {
    if (!g_key.on.exchange(false)) return;
    LOG("[appearance] Link's light: back to the game's (%d of his light settings changed, %d with the camera copy too)", g_key.calls, g_key.view_calls);
}
void key_off() {
    if (g_key.on) LOG("[appearance] Link's light: easing back to the game's");
}
// (build 21) The shadows cast from Link's light. Alec (22:18): shadows on (Link, the Fdai and what else stands
// there cast them), his light on about 3/4 of him with the cel band, and the time and the game's settings untouched.
// (build 24) What the 01:00 log and video (build 23's five tests) showed: three objects 0x860 apart next to the
// layer (3B5B17B0, 3B5B2010, 3B5B2810) hold the shadows' light orientation: three rows at +0x74, +0x84, +0x94 (a 3x4
// rotation, no translation; the last row the sun's direction). The shadow cascades ("shadow_unit_0", 3B5A6C18, from
// the surface's +0x2C0) carry the same rows, worked out from it. Writing only the last row (tests 2 and 3) made the
// background's shadows change and flicker: half a rotation, and the game rewriting it. So now the whole orientation
// is turned: the rotation that takes the sun's direction to Link's light's is applied to the game's own three rows
// (kept from the last time they held the sun's), each pass of the page (place_shot) and before every shadow call:
// updateShadowSurface 027987BC, uploadShadowEnvironment 027FB678 and (build 24: no longer left out on the Switch) the
// cascade job's setup 027C93A8, which fits the cascades around the view. Written only while the rows still form a
// rotation holding the sun's direction or ours (an object since freed is left alone). After each updateShadowSurface
// the cascades are read: how many frames they follow Link's light, the sun's, or neither, logged at close.
// WWHD_APPEARANCE_SHADOW_AIM=off: the sun's shadows; =leave: the shadow map left out (builds 19, 20)
struct ShadowAim {
    std::atomic<bool> on{false};
    bool turning = true;
    float dir[3] = {}, sun[3] = {};  // toward Link's light; toward the sun when the page opened
    float q[9] = {};                 // the rotation taking sun to dir
    std::mutex m;
    struct Spot { uint32_t addr; float sign, deg; };
    std::vector<Spot> spots;  // every match found so far (each address once)
    std::set<uint32_t> scanned, spot_addrs;
    std::map<uint32_t, std::array<float, 9>> game_rows;  // per orientation (its last row's address): the game's rows
    std::map<uint32_t, uint32_t> saved;   // written words: the game's word before the first write
    std::map<uint32_t, uint32_t> written; // and the word written
    uint64_t calls = 0, writes = 0, kept = 0;
    uint64_t casc_ours = 0, casc_sun = 0, casc_none = 0, casc_mixed = 0;
    uint64_t unit_ours = 0, unit_sun = 0, unit_none = 0, unit_mixed = 0;
    int logged = 0, dumps = 0, casc_logged = 0, unit_logged = 0;
    unsigned objects = 0;
    // (build 26) the sun moved where the game places it (sun_hook.h)
    uint32_t play = 0;
    uint32_t sun_saved[3] = {}, sun_ours[3] = {};  // the game's last position words, and ours
    bool sun_held = false;
    uint64_t moves = 0, tick_moves = 0, dir_calls = 0, dir_turned = 0;
    int move_logged = 0, dir_logged = 0;
    unsigned ticks = 0;
} g_aim;
bool aim_guest(uint32_t a) { return a >= 0x10000000 && a < 0x4FFFF000; }
float aim_dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
// unit vectors in [a, a + n) near the sun's direction (within 14 degrees, or its opposite): returned; logged when
// there are any (or `always`), at most 60 lines a session
void aim_scan(const char* what, uint32_t a, uint32_t n, bool always, std::vector<ShadowAim::Spot>* out) {
    if (!aim_guest(a) || !aim_guest(a + n)) return;
    int units = 0, near = 0;
    std::string list;
    for (uint32_t o = 0; o + 12 <= n; o += 4) {
        float v[3];
        for (int i = 0; i < 3; i++) v[i] = float(ldf32(a + o + 4 * uint32_t(i)));
        if (!std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[2])) continue;
        const float len = std::sqrt(aim_dot(v, v));
        if (std::fabs(len - 1) > 0.01f) continue;
        units++;
        const float d = aim_dot(v, g_aim.sun);
        if (std::fabs(d) < 0.97f) continue;
        near++;
        const float deg = std::acos(std::min(1.0f, std::fabs(d))) * 180 / float(kPi);
        if (near <= 8) {
            char t[96];
            snprintf(t, sizeof t, " +%X (%.3f, %.3f, %.3f) %s%.0f deg", o, v[0], v[1], v[2], d > 0 ? "" : "opposite, ", deg);
            list += t;
        }
        if (out) out->push_back({a + o, d > 0 ? 1.0f : -1.0f, deg});
    }
    if ((near || always) && g_aim.logged < 60) {
        g_aim.logged++;
        LOG("[appearance] shadows: %s at %08X (%X bytes): %d unit vector(s), %d near the sun's direction%s", what, a, n, units, near, list.c_str());
    }
    if (near && g_aim.dumps < 4) {  // the object around its first match, to tell what it is
        g_aim.dumps++;
        std::string hex;
        const uint32_t start = out && !out->empty() ? std::max(a, out->back().addr - 0x40) : a;
        for (uint32_t i = 0; i < 0x100 && start + i + 4 <= a + n; i += 4) {
            char t[12];
            snprintf(t, sizeof t, "%s%08X", i % 32 ? " " : (i ? " | " : ""), ld32(start + i));
            hex += t;
        }
        LOG("[appearance] shadows: words of %08X from %08X: %s", a, start, hex.c_str());
    }
}
// (under g_aim.m) a persistent write: the game's word kept the first time
void aim_hold(uint32_t addr, float v) {
    if (!g_aim.saved.count(addr)) g_aim.saved[addr] = ld32(addr);
    stf32(addr, v);
    g_aim.written[addr] = ld32(addr);
    g_aim.writes++;
}
// (under g_aim.m) the writes put back (a word the game changed since keeps the game's)
void aim_release() {
    for (const auto& [addr, old] : g_aim.saved)
        if (ld32(addr) == g_aim.written[addr]) st32(addr, old);
        else g_aim.kept++;
    g_aim.saved.clear(), g_aim.written.clear();
}
// the rotation (row-major 3x3) taking unit a to unit b
void aim_rotation(const float a[3], const float b[3], float r[9]) {
    const float v[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    const float c = aim_dot(a, b), k = 1.0f / std::max(1e-6f, 1.0f + c);
    const float vx[9] = {0, -v[2], v[1], v[2], 0, -v[0], -v[1], v[0], 0};
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) {
            float vv = 0;
            for (int t = 0; t < 3; t++) vv += vx[i * 3 + t] * vx[t * 3 + j];
            r[i * 3 + j] = (i == j ? 1.0f : 0.0f) + vx[i * 3 + j] + vv * k;
        }
}
// (build 27b) build 24's working light, back: the three light-orientation objects (3B5B17B0 and the two 0x860 after it,
// rows +0x74/+0x84/+0x94, found by the scans of updateShadowSurface and uploadShadowEnvironment) turned from the sun's
// direction to Link's light's, eased. Build 24 lit Link this way ("The light works now"); the shadow maps themselves
// stay the sun's, which is the occasional flicker it showed. The shadow units (the cascade job's) are NOT written
// (build 25 did, and Link went flat). The real fix waits on the code report (tools/pc/code_report.py)
void aim_apply() {
    if (!g_aim.turning) return;
    const float k = 1.0f;  // (build 30) at once, as lobj_turn
    float target[3];
    for (int i = 0; i < 3; i++) target[i] = g_aim.sun[i] * (1 - k) + g_aim.dir[i] * k;
    const float tl = std::sqrt(aim_dot(target, target));
    if (!(tl > 1e-3f)) return;
    for (int i = 0; i < 3; i++) target[i] /= tl;
    aim_rotation(g_aim.sun, target, g_aim.q);
    for (const auto& sp : g_aim.spots) {
        if (sp.deg >= 3 || sp.addr < 0x10000020) continue;
        float r[3][3];
        for (int kk = 0; kk < 3; kk++)
            for (int i = 0; i < 3; i++) r[kk][i] = float(ldf32(sp.addr - 0x20 + 0x10 * uint32_t(kk) + 4 * uint32_t(i)));
        bool rot = true;
        for (int kk = 0; kk < 3 && rot; kk++) {
            if (!std::isfinite(r[kk][0]) || !std::isfinite(r[kk][1]) || !std::isfinite(r[kk][2]) || std::fabs(aim_dot(r[kk], r[kk]) - 1) > 0.02f) rot = false;
            for (int l = kk + 1; l < 3 && rot; l++)
                if (std::fabs(aim_dot(r[kk], r[l])) > 0.02f) rot = false;
        }
        if (!rot) continue;
        const float sun_d = aim_dot(r[2], g_aim.sun) * sp.sign;
        auto& game = g_aim.game_rows[sp.addr];
        if (sun_d > 0.999f) {  // the game's own this frame: kept (the sun moves with the clock)
            for (int kk = 0; kk < 3; kk++)
                for (int i = 0; i < 3; i++) game[kk * 3 + i] = r[kk][i];
        } else if (std::fabs(game[8]) + std::fabs(game[7]) + std::fabs(game[6]) == 0) {
            continue;  // never seen holding the sun's: not ours to write
        }
        for (int kk = 0; kk < 3; kk++)
            for (int i = 0; i < 3; i++) {
                float v = 0;
                for (int t = 0; t < 3; t++) v += g_aim.q[i * 3 + t] * game[kk * 3 + t];
                const uint32_t a = sp.addr - 0x20 + 0x10 * uint32_t(kk) + 4 * uint32_t(i);
                uint32_t bits;
                std::memcpy(&bits, &v, 4);
                if (ld32(a) != bits) aim_hold(a, v);
            }
    }
}
// (under g_aim.m) after the cascade job's setup: does the shadow unit now hold Link's light, the sun's, or both?
void aim_check_unit(uint32_t unit) {
    if (!aim_guest(unit) || !aim_guest(unit + 0x5B4)) return;
    int ours = 0, sun = 0;
    std::string where;
    for (uint32_t o = 0; o + 12 <= 0x5B4; o += 4) {
        float v[3];
        for (int i = 0; i < 3; i++) v[i] = float(ldf32(unit + o + 4 * uint32_t(i)));
        if (!std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[2]) || std::fabs(aim_dot(v, v) - 1) > 0.02f) continue;
        const bool o_ = std::fabs(aim_dot(v, g_aim.dir)) > 0.999f, s_ = std::fabs(aim_dot(v, g_aim.sun)) > 0.999f;
        if (o_) ours++;
        if (s_) {
            sun++;
            if (where.size() < 120) where += " +" + [&] { char t[8]; snprintf(t, sizeof t, "%X", o); return std::string(t); }();
        }
    }
    if (ours && !sun) g_aim.unit_ours++;
    else if (sun && !ours) g_aim.unit_sun++;
    else if (ours && sun) g_aim.unit_mixed++;
    else g_aim.unit_none++;
    if (g_aim.unit_logged < 6) {
        g_aim.unit_logged++;
        LOG("[appearance] shadows: shadow unit %08X after the cascade job: %d vector(s) of Link's light, %d of the sun's%s%s", unit, ours, sun,
            sun ? " at" : "", where.c_str());
    }
}
// (under g_aim.m) after updateShadowSurface: do the cascades follow Link's light, the sun's, or neither?
void aim_check_cascades(uint32_t surface) {
    const uint32_t n = ld32(surface + 0x254), casc = ld32(surface + 0x2C0);
    if (n == 0 || n > 8 || !aim_guest(casc) || !aim_guest(casc + n * 0x5B4)) return;
    int ours = 0, sun = 0;
    for (uint32_t o = 0; o + 12 <= n * 0x5B4; o += 4) {
        float v[3];
        for (int i = 0; i < 3; i++) v[i] = float(ldf32(casc + o + 4 * uint32_t(i)));
        if (!std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[2]) || std::fabs(aim_dot(v, v) - 1) > 0.02f) continue;
        if (std::fabs(aim_dot(v, g_aim.dir)) > 0.999f) ours++;
        else if (std::fabs(aim_dot(v, g_aim.sun)) > 0.999f) sun++;
    }
    if (ours && !sun) g_aim.casc_ours++;
    else if (sun && !ours) g_aim.casc_sun++;
    else if (ours && sun) g_aim.casc_mixed++;
    else g_aim.casc_none++;
    if (g_aim.casc_logged < 3) {
        g_aim.casc_logged++;
        LOG("[appearance] shadows: the cascades after updateShadowSurface: %d vector(s) of Link's light, %d of the sun's", ours, sun);
    }
}
// (build 29) THE SHADOWS' SOURCE, from the game's own code (gen.zip, Dec 8): updateShadowSurface (027987BC) calls the
// cascade job (027C93A8) once per shadow unit with r4 = the shadow surface + 0xEAC, and the job's first call (0278D668)
// copies that object's 48 bytes (three rows of four floats) into the unit (+0x134 on): the units' sun direction
// (+0x154, +0x274) and their light view matrices are all made from it. The object is built once with the surface
// (02797EEC -> 0278D81C). So the shadow maps follow whatever that object holds while updateShadowSurface runs.
// Turned here for the length of each updateShadowSurface call (eased, the same rotation as the rest) and put back
// after it, so nothing outside that call ever sees it changed. Written only when its rows are a rotation with one row
// within 3 degrees of the sun's direction (or its opposite); the first three times it is logged either way
// (build 33) THE LIGHT NEXT TO LINK. Checked in the game's code (Dec 8): the shadow surface's light is a 3x4 light view
// (surface +0xEAC: rows = its axes, the last row toward the light, the 4th column its position, 0 = the world's origin)
// followed by its 4x4 projection (+0xEDC, copied whole into every cascade by 0278D668 -> 028E8970), and the cascades
// are drawn with depth clipping switched OFF (02798B0C: GX2SetRasterizerClipControl(1, 0) while surface +0x278 is set),
// so anything toward the light, however far (Windfall's buildings), still casts. While the page is open: the light's
// position is YOUR LinkLight's (v42 export "light_at"; without it, 3 m from Link toward the light), its projection's
// near plane right at it and its far plane 30 m past Link, and depth clipping on: only what is between LinkLight and
// the ground (Link, the Fdai, what is placed there) casts. GX2's clip space here is OpenGL's (-1..1, gx2_state.cpp)
constexpr uint32_t kLobjWords = 28;  // 12 (view) + 16 (projection)
// (build 35) the fade between the sun's shadows and LinkLight's, on the camera's swing (ease_now, 0 .. 1): the sun's
// shadows lighten to nothing over the first part, every shadow stays lifted for a few frames around the middle, where
// the light switches (kShadowSwitchAt), then LinkLight's darken in. The few frames of margin cover the renderer drawing
// a frame or two behind the game's shadow setup. 0 = the game's shadows, 1 = none
constexpr float kShadowSwitchAt = 0.5f, kShadowHold = 0.06f;
float shadow_lift_for(float e) {
    const float a = kShadowSwitchAt - kShadowHold, b = kShadowSwitchAt + kShadowHold;
    if (!(e > 0.0f)) return 0.0f;
    if (e < a) return e / a;
    if (e <= b) return 1.0f;
    if (e < 1.0f) return (1.0f - e) / (1.0f - b);
    return 0.0f;
}
struct LightObj {
    uint32_t addr = 0, saved[kLobjWords] = {}, written[kLobjWords] = {};
    uint32_t clip_addr = 0;
    uint8_t clip_saved = 0;
    bool clip_held = false;
    bool held = false;
    int logged = 0;
    uint64_t turned = 0, refused = 0, rewritten = 0;
    float last_fade = -1;  // (build 35d) the swing the words were last turned for
} g_lobj;
void lobj_restore();
void lobj_turn(uint32_t surface) {
    const uint32_t o = surface + 0xEAC;
    if (!aim_guest(o) || !aim_guest(o + 4 * kLobjWords)) return;
    // (build 31) held turned for the whole time the page is open (put back by aim_finish): build 29 put it back after
    // each updateShadowSurface, and the 18:37 video shows NO shadows on the ground at all while the page was open
    // (Link's own path shadow, a crisp map shadow, proves he is in the shadow maps): the maps were drawn from LinkLight
    // but whatever reads the object later in the frame (the shadow test's setup) got the sun's again, so every lookup
    // missed. Already ours (the game hasn't rewritten it since): nothing to do
    // (build 35) the light is the sun's for the first half of the camera's swing and YOUR LinkLight's for the second,
    // switched in the middle while every shadow is faded out (shadow_lift_for, applied by the renderer): Alec's 21:52
    // video showed the building shadows dropping out in one frame as the dyer's talk closed, because build 34 turned
    // depth clipping on (an on/off switch) at the first frame of the swing. Closing runs the same way back
    // (build 35d) Alec (22:35): other lights in the game swing their shadows round gradually, so why not this one. The
    // direction now turns from the sun's to LinkLight's through the whole swing (as build 34 did, the way the sun's
    // shadows turn through the day); only the buildings' leaving (LinkLight's position and depth clipping, an on/off
    // switch) waits for the middle, where the shadows are faded out. Each frame is turned from the game's own words
    // (saved), never from what this wrote the frame before
    const float fade = std::clamp(ease_now(), 0.0f, 1.0f);
    const bool placed = fade >= kShadowSwitchAt;  // LinkLight's position, near plane and depth clipping
    uint32_t base[kLobjWords];
    bool ours = g_lobj.held && g_lobj.addr == o;
    for (uint32_t w = 0; w < kLobjWords && ours; w++) ours = ld32(o + 4 * w) == g_lobj.written[w];
    if (ours) {
        if (g_lobj.last_fade == fade) return;  // (the same as last time)
        memcpy(base, g_lobj.saved, sizeof base);
    } else {
        if (g_lobj.held && g_lobj.addr == o) g_lobj.rewritten++;  // the game wrote it again: its new words are the game's
        for (uint32_t w = 0; w < kLobjWords; w++) base[w] = ld32(o + 4 * w);
    }
    if (!placed && g_lobj.clip_held) {  // the game's own depth clipping again (closing past the middle)
        st8(g_lobj.clip_addr, g_lobj.clip_saved);
        g_lobj.clip_held = false;
    }
    auto basef = [&](uint32_t w) {
        float f;
        memcpy(&f, &base[w], 4);
        return f;
    };
    float r[3][4];
    for (int k = 0; k < 3; k++)
        for (int i = 0; i < 4; i++) r[k][i] = basef(uint32_t(k * 4 + i));
    int row = -1;
    bool ortho = true;
    for (int k = 0; k < 3; k++) {
        if (!std::isfinite(r[k][0]) || !std::isfinite(r[k][1]) || !std::isfinite(r[k][2]) || std::fabs(aim_dot(r[k], r[k]) - 1) > 0.02f) ortho = false;
        for (int l = k + 1; l < 3; l++)
            if (std::fabs(aim_dot(r[k], r[l])) > 0.02f) ortho = false;
        if (std::fabs(aim_dot(r[k], g_aim.sun)) > 0.9986f) row = k;
    }
    if (g_lobj.logged < 3) {
        g_lobj.logged++;
        LOG("[appearance] shadows: the shadow surface's light (surface %08X + 0xEAC): rows (%.3f %.3f %.3f | %.1f) (%.3f %.3f %.3f | %.1f) (%.3f %.3f %.3f | "
            "%.1f); %s; the sun's direction %s",
            surface, r[0][0], r[0][1], r[0][2], r[0][3], r[1][0], r[1][1], r[1][2], r[1][3], r[2][0], r[2][1], r[2][2], r[2][3],
            ortho ? "a rotation" : "NOT a rotation", row >= 0 ? ("in row " + std::to_string(row)).c_str() : "in NO row (not written)");
    }
    if (!ortho || row < 0) {
        g_lobj.refused++;
        return;
    }
    // (build 30) the shadows' direction is not eased: build 29's 18:37 session showed terrible shadow flicker while it
    // eased (every shadow in the scene swinging 105 degrees in 1.6 s, the maps and the shadow test turned at slightly
    // different moments of the ease). (build 34 eased it with the camera's swing; build 35: no longer, the switch is
    // hidden by the fade instead) Link's own light still eases
    const float k = fade;  // (build 35d) the turn follows the swing again
    float target[3], q[9];
    for (int i = 0; i < 3; i++) target[i] = g_aim.sun[i] * (1 - k) + g_aim.dir[i] * k;
    const float tl = std::sqrt(aim_dot(target, target));
    if (!(tl > 1e-3f)) return;
    for (int i = 0; i < 3; i++) target[i] /= tl;
    aim_rotation(g_aim.sun, target, q);
    // the projection: an orthographic one, row-major (row 3 = 0 0 0 1) or column-major; else the light only turns
    float pm[16];
    for (int i = 0; i < 16; i++) pm[i] = basef(12 + uint32_t(i));
    auto near0 = [](float a) { return std::fabs(a) < 1e-5f; };
    const bool rowmaj = near0(pm[12]) && near0(pm[13]) && near0(pm[14]) && std::fabs(pm[15] - 1) < 1e-4f && near0(pm[8]) && near0(pm[9]);
    const bool colmaj = !rowmaj && near0(pm[3]) && near0(pm[7]) && near0(pm[11]) && std::fabs(pm[15] - 1) < 1e-4f && near0(pm[2]) && near0(pm[6]);
    const int i22 = 10, i23 = rowmaj ? 11 : 14;
    // where the light stands: YOUR LinkLight, else 3 m from Link toward the light
    float at[3];
    for (int i = 0; i < 3; i++)
        at[i] = g_spot_light.has_at ? g_spot_light.at[i] : g_stage.link[i] + (i == 1 ? 44.0f : 0.0f) + target[i] * 300.0f;
    // (build 34 started the light 100000 units back and brought it in with the swing; build 35: always at LinkLight,
    // the change hidden by the fade)
    const float back = 0.0f;
    for (int i = 0; i < 3; i++) at[i] += target[i] * back;
    const float reach = std::sqrt((at[0] - g_stage.link[0]) * (at[0] - g_stage.link[0]) + (at[1] - g_stage.link[1]) * (at[1] - g_stage.link[1]) +
                                  (at[2] - g_stage.link[2]) * (at[2] - g_stage.link[2]));
    static bool placeLogged = false;  // (build 35d) once a session, the first time the light is placed
    if (placed && !placeLogged) {
        placeLogged = true;
        float zl = 0;  // Link's depth along the game's own light, to see how the game's near and far sit
        for (int t = 0; t < 3; t++) zl += r[row][t] * g_stage.link[t];
        zl += r[row][3];
        const float m22 = pm[i22], m23 = pm[i23];
        LOG("[appearance] shadows: the light's projection (surface + 0xEDC): %s; %.6g %.6g %.6g %.6g | %.6g %.6g %.6g %.6g | %.6g %.6g %.6g %.6g | "
            "%.6g %.6g %.6g %.6g; the game's near/far along its light: %.0f / %.0f (Link at %.0f); depth clipping in the shadow maps %s",
            rowmaj ? "orthographic, row-major" : colmaj ? "orthographic, column-major" : "NOT a plain orthographic one (only the light turns)",
            pm[0], pm[1], pm[2], pm[3], pm[4], pm[5], pm[6], pm[7], pm[8], pm[9], pm[10], pm[11], pm[12], pm[13], pm[14], pm[15],
            std::fabs(m22) > 1e-12f ? (-1 - m23) / m22 : 0.0f, std::fabs(m22) > 1e-12f ? (1 - m23) / m22 : 0.0f, zl,
            ld8(surface + 0x278) ? "OFF (anything toward the light casts, however far)" : "on");
        LOG("[appearance] shadows: the light placed at (%.0f, %.0f, %.0f), %s, %.0f units from Link; near plane there, far plane %.0f units past him",
            at[0], at[1], at[2], g_spot_light.has_at ? "YOUR LinkLight" : "3 m from Link toward the light (no light_at: export v42 not run yet)", reach,
            3000.0f);
    }
    g_lobj.addr = o;
    memcpy(g_lobj.saved, base, sizeof base);
    for (uint32_t w = 0; w < kLobjWords; w++) st32(o + 4 * w, base[w]);  // the game's words, then the turn on top
    float nr[3][3];
    for (int kk = 0; kk < 3; kk++)
        for (int i = 0; i < 3; i++) {
            float v = 0;
            for (int t = 0; t < 3; t++) v += q[i * 3 + t] * r[kk][t];
            nr[kk][i] = v;
            stf32(o + 0x10 * uint32_t(kk) + 4 * uint32_t(i), v);
        }
    if (placed && (rowmaj || colmaj)) {
        for (int kk = 0; kk < 3; kk++)  // the light's position: view = R * (p - at)
            stf32(o + 0x10 * uint32_t(kk) + 12, -(nr[kk][0] * at[0] + nr[kk][1] * at[1] + nr[kk][2] * at[2]));
        const float N = 1.0f, F = reach + back + 3000.0f;  // in front of the light along -z (OpenGL's -1..1)
        stf32(o + 0x30 + 4 * i22, -2.0f / (F - N));
        stf32(o + 0x30 + 4 * uint32_t(i23), -(F + N) / (F - N));
        if (!g_lobj.clip_held) {  // depth clipping on in the shadow maps: what is behind the light is cut, not flattened
            g_lobj.clip_addr = surface + 0x278;
            g_lobj.clip_saved = ld8(g_lobj.clip_addr);
            g_lobj.clip_held = true;
        }
        st8(g_lobj.clip_addr, 0);
    }
    for (uint32_t w = 0; w < kLobjWords; w++) g_lobj.written[w] = ld32(o + 4 * w);
    g_lobj.held = true;
    g_lobj.last_fade = fade;
    g_lobj.turned++;
}
void lobj_restore() {
    if (!g_lobj.held) return;
    bool ours = true;  // put back only if it still holds what was written (else the game's newer rows stay)
    for (uint32_t w = 0; w < kLobjWords && ours; w++) ours = ld32(g_lobj.addr + 4 * w) == g_lobj.written[w];
    if (ours)
        for (uint32_t w = 0; w < kLobjWords; w++) st32(g_lobj.addr + 4 * w, g_lobj.saved[w]);
    if (g_lobj.clip_held) st8(g_lobj.clip_addr, g_lobj.clip_saved);  // (build 33) the game's depth clipping setting back
    g_lobj.clip_held = false;
    g_lobj.held = false;
    g_lobj.last_fade = -1;
}
void aim_finish();
// (build 35) the fade's log: its first steps, the light's switch each way and the renderer's tallies
struct LiftLog {
    int steps = 0;
    bool full = false, ours = false;
    float peak = 0;
} g_lift_log;
void shadow_lift_note(float e, float lift, float was, bool closing) {
    LiftLog& l = g_lift_log;
    l.peak = std::max(l.peak, lift);
    if (l.steps < 6 && lift != was) {
        l.steps++;
        LOG("[appearance] shadows: faded %.2f (swing %.2f%s; 0 = the game's shadows, 1 = none); the renderer has lifted %llu "
            "shadow prepass draw(s), %llu not done, %llu other draws sampled a shadow map",
            double(lift), double(e), closing ? ", closing" : "", (unsigned long long)shadow_switch::lift_fills.load(),
            (unsigned long long)shadow_switch::lift_failed.load(), (unsigned long long)shadow_switch::lift_unknown.load());
    }
    if (lift >= 1.0f && !l.full) {
        l.full = true;
        LOG("[appearance] shadows: faded out at swing %.2f%s: LinkLight's position and depth clipping (the buildings leaving) switch at %.2f while none show; the angle turns all the way", double(e),
            closing ? " (closing)" : "", double(kShadowSwitchAt));
    }
    if (lift < 1.0f) l.full = false;
    const bool ours = e >= kShadowSwitchAt;
    if (ours != l.ours) {
        l.ours = ours;
        const uint32_t sz = shadow_switch::lift_last_size.load();
        LOG("[appearance] shadows: now placed at %s (swing %.2f, fade %.2f); the renderer: %llu prepass draw(s) lifted (the last "
            "into %ux%u pixels, format %X), %llu not done, %llu other draws sampled a shadow map (the last %u bytes, hash ..%08X)",
            ours ? "YOUR LinkLight, depth clipping on" : "the game's own position and depth clipping", double(e), double(lift), (unsigned long long)shadow_switch::lift_fills.load(),
            sz >> 16, sz & 0xFFFF, shadow_switch::lift_last_format.load(), (unsigned long long)shadow_switch::lift_failed.load(),
            (unsigned long long)shadow_switch::lift_unknown.load(), shadow_switch::lift_unknown_size.load(),
            shadow_switch::lift_unknown_hash.load());
    }
}
void aim_before(int kind, uint32_t obj) {
    if (!g_aim.on.load(std::memory_order_acquire)) return;
    bool closing = false;
    const float e = ease_now(&closing);
    if (e <= 0 && closing) {  // (build 27b) eased all the way back
        aim_finish();
        return;
    }
    std::lock_guard<std::mutex> lock(g_aim.m);
    if (kind == 0) {  // (build 35) the fade, from the same moment of the swing as this frame's light (lobj_turn)
        const float lift = g_aim.turning ? shadow_lift_for(e) : 0.0f;
        const float was = shadow_switch::lift.exchange(lift, std::memory_order_relaxed);
        shadow_lift_note(e, lift, was, closing);
    }
    g_aim.calls++;
    if (g_aim.scanned.size() < 20000 && g_aim.scanned.insert(obj).second) {
        g_aim.objects++;
        std::vector<ShadowAim::Spot> found;
        if (kind == 0) {
            aim_scan("the shadow surface", obj, 0x2C0, true, &found);
            const uint32_t n = ld32(obj + 0x254), casc = ld32(obj + 0x2C0);
            if (n > 0 && n <= 8) aim_scan("its cascades (not written)", casc, n * 0x5B4, true, nullptr);
        } else if (kind == 1) {
            // (build 32) not scanned: the rows found this way were only for aim_apply, no longer used (no work on the
            // render threads for nothing)
        } else {
            aim_scan("a shadow unit (the cascade job's r3)", obj, 0x5B4, true, nullptr);  // read only (build 27b)
        }
        for (const auto& sp : found)
            if (sp.deg < 3 && g_aim.spot_addrs.insert(sp.addr).second) g_aim.spots.push_back(sp);
    }
    // (build 32) aim_apply no longer called: the shadow surface's light (lobj_turn) is the one source; the game works out the
    // cascades, the shadow pass's matrices and its light vector from it itself. Turning the three other objects' rows on
    // top (builds 27b-31) could leave the shadow pass and the maps disagreeing: no shadows anywhere while the page was open
    if (kind == 0 && g_aim.turning) lobj_turn(obj);  // (build 29) the shadow maps' own source, for this call
}
void aim_after(int kind, uint32_t obj) {
    if (kind == 1 || !g_aim.on.load(std::memory_order_relaxed)) return;
    std::lock_guard<std::mutex> lock(g_aim.m);
    if (kind == 0) {
        aim_check_cascades(obj);  // (build 31) the light object stays turned until the page closes (aim_finish)
    } else {
        aim_check_unit(obj);
    }
}
// (build 26, under g_aim.m) the sun put at Link's light's direction, as far from the eye as the game put it.
// The game's position kept (it moves with the clock) to put back when the page closes
bool aim_sun_place(const char* when) {
    const uint32_t sun = ld32(kEnvLight + 0xA34), cam = g_aim.play ? ld32(g_aim.play + 0x5AF8) : 0;
    if (!aim_guest(sun) || !aim_guest(cam)) return false;
    float p[3], e[3], s[3];
    for (int i = 0; i < 3; i++) {
        p[i] = float(ldf32(sun + 0x98 + 4 * uint32_t(i)));
        e[i] = float(ldf32(cam + 0xDC + 4 * uint32_t(i)));
        s[i] = p[i] - e[i];
    }
    const float dist = std::sqrt(aim_dot(s, s));
    if (!(dist > 1) || !std::isfinite(dist)) return false;
    bool ours_already = g_aim.sun_held;
    for (int i = 0; i < 3 && ours_already; i++) ours_already = ld32(sun + 0x98 + 4 * uint32_t(i)) == g_aim.sun_ours[i];
    if (!ours_already)  // the game's own placement: kept
        for (int i = 0; i < 3; i++) g_aim.sun_saved[i] = ld32(sun + 0x98 + 4 * uint32_t(i));
    // (build 26) eased: from the game's direction toward Link's light's
    const float k = ease_now();
    float gd[3], to[3];
    for (int i = 0; i < 3; i++) {
        float w;
        std::memcpy(&w, &g_aim.sun_saved[i], 4);
        gd[i] = w - e[i];
    }
    const float gdl = std::sqrt(aim_dot(gd, gd));
    for (int i = 0; i < 3; i++) to[i] = (gdl > 0 ? gd[i] / gdl : g_aim.dir[i]) * (1 - k) + g_aim.dir[i] * k;
    const float tl = std::sqrt(aim_dot(to, to));
    if (!(tl > 1e-3f)) return false;
    for (int i = 0; i < 3; i++) {
        stf32(sun + 0x98 + 4 * uint32_t(i), e[i] + to[i] / tl * dist);
        g_aim.sun_ours[i] = ld32(sun + 0x98 + 4 * uint32_t(i));
    }
    g_aim.sun_held = true;
    if (g_aim.move_logged < 3) {
        g_aim.move_logged++;
        float g[3];
        for (int i = 0; i < 3; i++) std::memcpy(&g[i], &g_aim.sun_saved[i], 4), g[i] -= e[i];
        const float gl = std::sqrt(aim_dot(g, g));
        LOG("[appearance] shadows: the sun moved %s: the game's at (%.2f, %.2f, %.2f) from the eye, now Link's light's (%.2f, %.2f, %.2f), %.0f units out "
            "(%s)", when, gl > 0 ? g[0] / gl : 0.0f, gl > 0 ? g[1] / gl : 0.0f, gl > 0 ? g[2] / gl : 0.0f, g_aim.dir[0], g_aim.dir[1], g_aim.dir[2], dist,
            ours_already ? "it still held ours: the game did not place it since" : "the game had just placed it");
    }
    return true;
}
// (build 26) right after dKyr_sun_move places the sun (logic thread, sun_hook.h)
void aim_finish();
void aim_after_move() {
    if (!g_aim.on.load(std::memory_order_acquire)) return;
    bool closing = false;
    if (ease_now(&closing) <= 0 && closing) {  // eased all the way back: the game's sun, as it just placed it
        {
            std::lock_guard<std::mutex> lock(g_aim.m);
            g_aim.sun_held = false;
        }
        aim_finish();
        return;
    }
    std::lock_guard<std::mutex> lock(g_aim.m);
    if (!g_aim.turning) return;
    if (aim_sun_place("right after the game placed it (dKyr_sun_move)")) g_aim.moves++;
}
// (build 26) set_light_direction (02527FE0): logged; a direction it is handed that is the sun's (within 3 degrees,
// or the opposite) is turned to Link's light's for the call and put back after
struct DirSwap { uint32_t value = 0; uint32_t words[3] = {}; bool on = false; };
thread_local DirSwap t_dir;
void aim_light_dir(uint32_t light, uint32_t value, uint32_t lr, bool before) {
    if (!g_aim.on.load(std::memory_order_acquire)) return;
    std::lock_guard<std::mutex> lock(g_aim.m);
    if (!before) {
        if (t_dir.on && t_dir.value == value)
            for (int i = 0; i < 3; i++) st32(value + 4 * uint32_t(i), t_dir.words[i]);
        t_dir.on = false;
        return;
    }
    g_aim.dir_calls++;
    float v[3] = {0, 0, 0};
    const bool ptr = aim_guest(value) && aim_guest(value + 12);
    if (ptr)
        for (int i = 0; i < 3; i++) v[i] = float(ldf32(value + 4 * uint32_t(i)));
    const float len = ptr ? std::sqrt(aim_dot(v, v)) : 0.0f;
    float sd = 0, od = 0;
    if (len > 0 && std::isfinite(len)) {
        for (int i = 0; i < 3; i++) v[i] /= len;
        sd = aim_dot(v, g_aim.sun), od = aim_dot(v, g_aim.dir);
    }
    const bool turn = g_aim.turning && std::fabs(sd) > 0.9986f && std::fabs(od) < 0.999f;
    if (g_aim.dir_logged < 12) {
        g_aim.dir_logged++;
        LOG("[appearance] shadows: set_light_direction(light %08X, %08X) from %08X: %s (%.3f, %.3f, %.3f) length %.3f, %.0f degrees from the sun's, %.0f "
            "from Link's light's%s", light, value, lr, ptr ? "a direction" : "not an address:", v[0], v[1], v[2], len,
            std::acos(std::clamp(std::fabs(sd), 0.0f, 1.0f)) * 180 / float(kPi), std::acos(std::clamp(std::fabs(od), 0.0f, 1.0f)) * 180 / float(kPi),
            turn ? ": turned to Link's light's" : "");
    }
    if (!turn) return;
    const float sign = sd > 0 ? 1.0f : -1.0f, k = ease_now();
    float to[3];
    for (int i = 0; i < 3; i++) to[i] = v[i] * (1 - k) + sign * g_aim.dir[i] * k;  // (build 26) eased
    const float tl = std::sqrt(aim_dot(to, to));
    if (!(tl > 1e-3f)) return;
    t_dir.value = value, t_dir.on = true;
    for (int i = 0; i < 3; i++) {
        t_dir.words[i] = ld32(value + 4 * uint32_t(i));
        stf32(value + 4 * uint32_t(i), to[i] / tl * len);
    }
    g_aim.dir_turned++;
}
// each pass while the page is open (place_shot): only when dKyr_sun_move has not run for 30 passes is the sun moved
// from here (the build 23 way, which races the game's own placement: logged)
void aim_tick() {
    if (!g_aim.on.load(std::memory_order_relaxed)) return;
    std::lock_guard<std::mutex> lock(g_aim.m);
    g_aim.ticks++;
    if (!g_aim.turning || g_aim.moves || g_aim.ticks < 30 || !sun_hook::after_move) return;
    if (g_aim.tick_moves == 0)
        LOG("[appearance] shadows: dKyr_sun_move has not run in 30 passes of the page: the sun moved from the page's pass instead (this can flicker)");
    if (aim_sun_place("from the page's pass")) g_aim.tick_moves++;
}
void aim_on(uint32_t play, uint32_t link) {
    const char* e = getenv("WWHD_APPEARANCE_SHADOW_AIM");
    const std::string mode = e ? e : "";
    // (build 32) the build 19 "leave" mode (the sun's shadow map emptied while the page is open) removed
    if (!g_key.on) {
        LOG("[appearance] shadows: the sun's own (Link's light is off)");
        return;
    }
    const uint32_t sun = ld32(kEnvLight + 0xA34), cam = ld32(play + 0x5AF8);
    if (!aim_guest(sun) || !aim_guest(cam)) {
        LOG("[appearance] shadows: no sun to measure; the sun's own shadows");
        return;
    }
    std::lock_guard<std::mutex> lock(g_aim.m);
    const float lx = float(ldf32(link + kPos)), ly = float(ldf32(link + kPos + 4)) + 44, lz = float(ldf32(link + kPos + 8));
    float d[3] = {g_key.world[0] - lx, g_key.world[1] - ly, g_key.world[2] - lz}, s[3];
    for (int i = 0; i < 3; i++) s[i] = float(ldf32(sun + 0x98 + 4 * uint32_t(i))) - float(ldf32(cam + 0xDC + 4 * uint32_t(i)));
    const float dl = std::sqrt(aim_dot(d, d)), sl = std::sqrt(aim_dot(s, s));
    if (!(dl > 0) || !(sl > 0)) return;
    for (int i = 0; i < 3; i++) g_aim.dir[i] = d[i] / dl, g_aim.sun[i] = s[i] / sl;
    aim_rotation(g_aim.sun, g_aim.dir, g_aim.q);
    g_aim.turning = mode != "off" && mode != "0";
    g_aim.spots.clear(), g_aim.spot_addrs.clear(), g_aim.scanned.clear(), g_aim.saved.clear(), g_aim.written.clear(), g_aim.game_rows.clear();
    g_aim.calls = g_aim.writes = g_aim.kept = 0;
    g_aim.casc_ours = g_aim.casc_sun = g_aim.casc_none = g_aim.casc_mixed = 0;
    g_aim.unit_ours = g_aim.unit_sun = g_aim.unit_none = g_aim.unit_mixed = 0;
    g_aim.objects = 0, g_aim.casc_logged = 0, g_aim.unit_logged = 0;
    g_aim.play = play, g_aim.sun_held = false, g_aim.moves = g_aim.tick_moves = g_aim.dir_calls = g_aim.dir_turned = 0;
    g_aim.move_logged = g_aim.dir_logged = 0, g_aim.ticks = 0;
    shadow_hook::before = aim_before;
    shadow_hook::after = aim_after;
    // (build 27) off unless WWHD_APPEARANCE_SUN_MOVE=1: build 26's log showed the shadows don't follow the sun's position
    // (moved 818 times, the shadow units held the sun's direction every time)
    if (const char* sm = getenv("WWHD_APPEARANCE_SUN_MOVE"); sm && *sm == '1') sun_hook::after_move = aim_after_move;
    else sun_hook::after_move = nullptr;
    sun_hook::light_dir = aim_light_dir;
    g_aim.on.store(true, std::memory_order_release);
    LOG("[appearance] shadows: %s Link's light (%.2f, %.2f, %.2f) while the page is open; the sun's direction (%.2f, %.2f, %.2f), %.0f degrees apart",
        g_aim.turning ? "cast from" : "the sun's (WWHD_APPEARANCE_SHADOW_AIM=off), not", g_aim.dir[0], g_aim.dir[1], g_aim.dir[2], g_aim.sun[0],
        g_aim.sun[1], g_aim.sun[2], std::acos(std::clamp(aim_dot(g_aim.dir, g_aim.sun), -1.0f, 1.0f)) * 180 / float(kPi));
}
// (build 26) the page closed: the sun eases back to the game's (aim_after_move), then aim_finish lets go
void aim_off() {
    if (g_aim.on.load()) LOG("[appearance] shadows: the shadows' light easing back to the sun's");
}
void aim_finish() {
    if (!g_aim.on.exchange(false)) return;
    shadow_switch::lift.store(0.0f, std::memory_order_relaxed);  // (build 35) the game's shadows as they are
    LOG("[appearance] shadows: the fade done (peak %.2f): the renderer lifted %llu shadow prepass draw(s), %llu not done, %llu "
        "other draws sampled a shadow map while it ran", double(g_lift_log.peak), (unsigned long long)shadow_switch::lift_fills.exchange(0),
        (unsigned long long)shadow_switch::lift_failed.exchange(0), (unsigned long long)shadow_switch::lift_unknown.exchange(0));
    std::lock_guard<std::mutex> lock(g_aim.m);
    g_lift_log = LiftLog{};
    lobj_restore();
    LOG("[appearance] shadows: the shadow surface's light turned %llu time(s) and held until the page closed, the game rewrote it %llu "
        "time(s) meanwhile, refused %llu",
        (unsigned long long)g_lobj.turned, (unsigned long long)g_lobj.rewritten, (unsigned long long)g_lobj.refused);
    g_lobj.turned = g_lobj.refused = g_lobj.rewritten = 0, g_lobj.logged = 0;
    aim_release();
    // (build 26) the game's own sun put back (the next dKyr_sun_move places it anyway), unless the game moved it since
    if (g_aim.sun_held) {
        const uint32_t sun = ld32(kEnvLight + 0xA34);
        bool ours = aim_guest(sun);
        for (int i = 0; i < 3 && ours; i++) ours = ld32(sun + 0x98 + 4 * uint32_t(i)) == g_aim.sun_ours[i];
        if (ours)
            for (int i = 0; i < 3; i++) st32(sun + 0x98 + 4 * uint32_t(i), g_aim.sun_saved[i]);
        g_aim.sun_held = false;
    }
    LOG("[appearance] shadows: the sun moved to Link's light's direction %llu time(s) right after the game placed it, %llu from the page's pass; "
        "set_light_direction called %llu time(s), %llu of them handed the sun's direction and turned",
        (unsigned long long)g_aim.moves, (unsigned long long)g_aim.tick_moves, (unsigned long long)g_aim.dir_calls, (unsigned long long)g_aim.dir_turned);
    LOG("[appearance] shadows: back to the sun's (%llu shadow call(s) on %u object(s); %zu light orientation(s) turned, %llu word(s) written, %llu the "
        "game had changed meanwhile; the cascades after updateShadowSurface: Link's light %llu time(s), the sun's %llu, both %llu, neither %llu; the "
        "shadow units after the cascade job: Link's light %llu, the sun's %llu, both %llu, neither %llu)",
        (unsigned long long)g_aim.calls, g_aim.objects, g_aim.game_rows.size(), (unsigned long long)g_aim.writes, (unsigned long long)g_aim.kept,
        (unsigned long long)g_aim.casc_ours, (unsigned long long)g_aim.casc_sun, (unsigned long long)g_aim.casc_mixed,
        (unsigned long long)g_aim.casc_none, (unsigned long long)g_aim.unit_ours, (unsigned long long)g_aim.unit_sun,
        (unsigned long long)g_aim.unit_mixed, (unsigned long long)g_aim.unit_none);
}
// (build 36) Alec (23:13): at night the page has no sun to light Link. A plain night light instead, nothing more
// particular: "enough light that it's not stupid to try and change colors at this time of day", faded in and out with
// the same ease as everything else. One point light of the game's own kind (the light test's record, slot 7 of the
// port's lights), at YOUR LinkLight's position when it is within kNightNear of Link, else above Link toward the camera.
// Night: before 6:00 or from 18:00 by the game's clock (as the port's own lamps decide day and night)
//
// (build 38) Alec (17:34): build 36's light was "comically too bright" (colour 1000 920 780, reach 1200 or more: the
// whole yard washed lime). His reference is how Link looks while talking to the dyer at night: lit by the lamps around
// him only. So the night light now copies that: when the dyer's talk ends (look_guard), the light each lamp near Link
// gives him is measured (every point light the game and the port have registered: colour x (1 - distance / power),
// the GameCube's point-light falloff, unconfirmed for HD); the strongest lamp's colour and power (its pool's size) are
// used, and the light is placed so it gives Link at the page's spot what the lamps gave him at the talk, minus what
// they still give him there. WWHD_APPEARANCE_NIGHT_LEVEL in settings.ini [dev] scales it (default 1.0; 0.5 half as
// bright, 2 twice) without a new build
constexpr float kNightNear = 1500.0f;
constexpr int kNightFallbackColour[3] = {600, 400, 120};  // the port's lamps (when no lamp is near Link)
constexpr float kNightFallbackPower = 400.0f, kNightFallbackLevel = 0.5f;
struct NightLight {
    bool on = false, rose = false;
    float full[3] = {};
    float last = -1;
} g_night;
// the lamps' light on Link at the dyer's talk's end (look_guard): measured once per page
struct NightRef {
    bool taken = false, found = false;
    float level = 0;           // the strongest lamp's (1 - d / power) at Link
    float rgb[3] = {};         // the lamps' summed colour on Link (colour x level)
    int colour[3] = {};        // the strongest lamp's colour
    float power = 0;           // and its power
    uint32_t record = 0;
} g_night_ref;
struct LampSeen { uint32_t rec; float pos[3]; int colour[3]; float power; };
std::vector<LampSeen> lamps_now() {
    std::vector<LampSeen> out;
    std::vector<uint32_t> recs;
    if (const uint32_t m = game_lights::memory())
        for (uint32_t i = 0; i + 1 < game_lights::kSlots; i++) recs.push_back(m + i * game_lights::kRecordBytes);
    {
        std::lock_guard<std::mutex> l(game_lights::mu());
        for (const auto& sn : game_lights::seen())
            if (sn.kind == 0) recs.push_back(sn.record);
    }
    for (uint32_t r : recs) {
        if (!r || (r & 3) || !aim_guest(r) || !aim_guest(r + game_lights::kRecordBytes)) continue;
        LampSeen L{r, {}, {}, float(ldf32(r + game_lights::kPower))};
        for (int i = 0; i < 3; i++) L.pos[i] = float(ldf32(r + game_lights::kPos + 4 * uint32_t(i)));
        for (int i = 0; i < 3; i++) L.colour[i] = int(int16_t(ld16(r + game_lights::kColor + 2 * uint32_t(i))));
        if (!std::isfinite(L.power) || L.power <= 1 || (L.colour[0] <= 0 && L.colour[1] <= 0 && L.colour[2] <= 0)) continue;
        if (!std::isfinite(L.pos[0]) || !std::isfinite(L.pos[1]) || !std::isfinite(L.pos[2])) continue;
        out.push_back(L);
    }
    return out;
}
float lamp_level(const LampSeen& L, const float p[3]) {
    const float d = std::sqrt((L.pos[0] - p[0]) * (L.pos[0] - p[0]) + (L.pos[1] - p[1]) * (L.pos[1] - p[1]) + (L.pos[2] - p[2]) * (L.pos[2] - p[2]));
    return std::max(0.0f, 1.0f - d / L.power);
}
void night_reference(uint32_t link) {
    NightRef& R = g_night_ref;
    R = NightRef{};
    R.taken = true;
    if (!link || !aim_guest(link + kPos + 12)) return;
    const float p[3] = {float(ldf32(link + kPos)), float(ldf32(link + kPos + 4)) + 50.0f, float(ldf32(link + kPos + 8))};
    for (const LampSeen& L : lamps_now()) {
        if (L.rec == light_record()) continue;  // ours
        const float k = lamp_level(L, p);
        if (k <= 0) continue;
        for (int i = 0; i < 3; i++) R.rgb[i] += float(L.colour[i]) * k;
        if (k > R.level) {
            R.found = true, R.level = k, R.power = L.power, R.record = L.rec;
            for (int i = 0; i < 3; i++) R.colour[i] = L.colour[i];
        }
        LOG("[appearance] night light reference: lamp %08X colour %d %d %d power %.0f gives Link %.2f at the talk's end", L.rec,
            L.colour[0], L.colour[1], L.colour[2], double(L.power), double(k));
    }
    if (!R.found) LOG("[appearance] night light reference: no lamp reaches Link at the talk's end (the fallback: colour %d %d %d, power %.0f, level %.2f)",
                      kNightFallbackColour[0], kNightFallbackColour[1], kNightFallbackColour[2], double(kNightFallbackPower), double(kNightFallbackLevel));
}
bool night_now(int* minutesOut = nullptr) {
    const float t = float(ldf32(kEnvLight + 0x1020));  // the clock in degrees (15 an hour)
    const int minutes = std::isfinite(t) ? int(std::fmod(std::fmod(t, 360.0f) + 360.0f, 360.0f) * 4) : 12 * 60;
    if (minutesOut) *minutesOut = minutes;
    return minutes < 6 * 60 || minutes >= 18 * 60;
}
void night_light_cut(Cpu* c, const char* why) {
    if (!g_night.on) return;
    if (const uint32_t rec = light_record()) call(c, kPlightCut, {rec});
    g_night = NightLight{};
    LOG("[appearance] night light off (%s)", why);
}
void night_light_on(Cpu* c, uint32_t link) {
    int minutes = 0;
    const bool night = night_now(&minutes);
    const uint32_t rec = light_record();
    if (!night || !rec || g_light.on) {
        if (night) LOG("[appearance] night light NOT on at %02d:%02d: %s", minutes / 60, minutes % 60,
                       !rec ? "the port's light records are not there" : "the light test's point light holds its record");
        return;
    }
    if (g_night.on) {  // opened again while it was fading out: it carries on from where it is
        LOG("[appearance] night light: on again while fading (%02d:%02d)", minutes / 60, minutes % 60);
        return;
    }
    if (!g_night_ref.taken) {
        LOG("[appearance] night light: the talk's end was not measured (the page opened another way): measured now");
        night_reference(link);
    }
    const NightRef& R = g_night_ref;
    const float lx = float(ldf32(link + kPos)), ly = float(ldf32(link + kPos + 4)), lz = float(ldf32(link + kPos + 8));
    const float p[3] = {lx, ly + 50.0f, lz};
    // what the lamps still give Link at the page's spot (the same lamps, measured the same way)
    float there[3] = {};
    for (const LampSeen& L : lamps_now()) {
        if (L.rec == rec) continue;
        const float k = lamp_level(L, p);
        for (int i = 0; i < 3; i++) there[i] += float(L.colour[i]) * k;
    }
    const int* colour = R.found ? R.colour : kNightFallbackColour;
    const float power = R.found ? R.power : kNightFallbackPower;
    float want[3], need = 0;  // the light Link had at the talk, what is missing of it now (in units of `colour`)
    for (int i = 0; i < 3; i++) want[i] = R.found ? R.rgb[i] : float(kNightFallbackColour[i]) * kNightFallbackLevel;
    {
        float best = 0;
        for (int i = 0; i < 3; i++)
            if (colour[i] > 0 && float(colour[i]) > best) best = float(colour[i]), need = (want[i] - there[i]) / float(colour[i]);
    }
    float scale = 1.0f;
    if (const char* e = getenv("WWHD_APPEARANCE_NIGHT_LEVEL"); e && *e) {
        const float v = float(atof(e));
        if (std::isfinite(v) && v >= 0) scale = v;
    }
    need = std::clamp(need * scale, 0.0f, 0.95f);
    if (need <= 0.01f) {
        LOG("[appearance] night light NOT on at %02d:%02d: the lamps give Link at the page's spot %.0f %.0f %.0f, as much as at the talk's end "
            "(%.0f %.0f %.0f) x %.2f", minutes / 60, minutes % 60, double(there[0]), double(there[1]), double(there[2]),
            double(want[0]), double(want[1]), double(want[2]), double(scale));
        return;
    }
    // where: toward YOUR LinkLight when it is set and near, else toward the camera and up; at the distance where the
    // falloff gives Link `need` (d = power x (1 - need)), 40 units at the nearest
    float dir[3];
    const char* where = "toward YOUR LinkLight";
    float dl = 0;
    if (g_spot_light.has_at) dl = std::sqrt((g_spot_light.at[0] - lx) * (g_spot_light.at[0] - lx) + (g_spot_light.at[1] - p[1]) * (g_spot_light.at[1] - p[1]) +
                                            (g_spot_light.at[2] - lz) * (g_spot_light.at[2] - lz));
    if (g_spot_light.has_at && dl > 1 && dl <= kNightNear) {
        for (int i = 0; i < 3; i++) dir[i] = (g_spot_light.at[i] - p[i]) / dl;
    } else {
        where = g_spot_light.has_at ? "toward the camera and up (LinkLight is too far)" : "toward the camera and up (no LinkLight position)";
        float dx = g_stage.shot_eye[0] - lx, dz = g_stage.shot_eye[2] - lz;
        const float h = std::hypot(dx, dz);
        if (h > 1) dx /= h, dz /= h;
        dir[0] = dx * 0.6f, dir[1] = 0.8f, dir[2] = dz * 0.6f;
    }
    const float d = std::max(40.0f, power * (1.0f - need));
    const float at[3] = {p[0] + dir[0] * d, p[1] + dir[1] * d, p[2] + dir[2] * d};
    call(c, kPlightCut, {rec});
    std::memset(mem::ptr(rec), 0, game_lights::kRecordBytes);
    call(c, kLightCt, {rec});
    stf32(rec + game_lights::kPos, at[0]), stf32(rec + game_lights::kPos + 4, at[1]), stf32(rec + game_lights::kPos + 8, at[2]);
    for (int i = 0; i < 3; i++) st16(rec + game_lights::kColor + 2 * uint32_t(i), 0), g_night.full[i] = float(colour[i]);
    st16(rec + game_lights::kColor + 6, 255);
    stf32(rec + game_lights::kPower, power), stf32(rec + game_lights::kFlicker, 0.0f);
    call(c, kPlightSet, {rec});
    g_night.on = true, g_night.rose = false, g_night.last = -1;
    LOG("[appearance] night light on at %02d:%02d: point light %08X at %.0f %.0f %.0f (%s, %.0f units from Link), colour %d %d %d power %.0f "
        "(%s); Link had %.0f %.0f %.0f from the lamps at the talk's end and has %.0f %.0f %.0f at the page's spot; level %.2f (x %.2f), "
        "fading in with the camera's swing", minutes / 60, minutes % 60, rec, at[0], at[1], at[2], where, d, colour[0], colour[1], colour[2],
        double(power), R.found ? "the strongest lamp's at the talk" : "the fallback", double(want[0]), double(want[1]), double(want[2]),
        double(there[0]), double(there[1]), double(there[2]), double(need), double(scale));
}
// each logic pass: the colour follows the ease (0 = dark, 1 = full); cut once it has eased back to nothing
void night_light_service(Cpu* c) {
    if (!g_night.on) return;
    bool closing = false;
    const float e = std::clamp(ease_now(&closing), 0.0f, 1.0f);
    if (e > 0.02f) g_night.rose = true;
    if (g_night.rose && e <= 0.0f) {
        night_light_cut(c, "faded out");
        return;
    }
    if (e == g_night.last) return;
    const uint32_t rec = light_record();
    for (int i = 0; i < 3; i++) st16(rec + game_lights::kColor + 2 * uint32_t(i), uint16_t(int(g_night.full[i] * e + 0.5f)));
    static int logged = 0;
    if ((g_night.last < 0.5f && e >= 0.5f) || (g_night.last < 1.0f && e >= 1.0f) || (closing && g_night.last >= 1.0f && e < 1.0f)) {
        if (logged++ < 24) LOG("[appearance] night light at %.2f%s", double(e), closing ? " (fading out)" : "");
    }
    g_night.last = e;
}
void light_on(Cpu* c, uint32_t play, uint32_t link) {
    ease_begin(+1);  // (build 26) from wherever the ease is (a page opened again while easing back carries on)
    key_on(play, link);
    // (build 21) the shadow map kept, cast from Link's light (aim_on); WWHD_APPEARANCE_SHADOW_AIM=leave leaves it out as
    // builds 19 and 20 did (WWHD_APPEARANCE_SHADOWS is no longer read)
    if (!g_light.shadows && !g_aim.on) aim_on(play, link);
    log_sun(play, link);
    night_light_on(c, link);  // (build 36) only at night
    const char* e = getenv("WWHD_APPEARANCE_LIGHT");
    const uint32_t rec = light_record();
    if (!(e && *e == '1') || !rec || g_light.on || g_night.on) return;  // (build 36: the night light holds the record)
    const char* pw = getenv("WWHD_APPEARANCE_LIGHT_POWER");
    const float power = pw && *pw ? float(atof(pw)) : 400.0f;
    int rgb[3] = {800, 800, 800};
    if (const char* col = getenv("WWHD_APPEARANCE_LIGHT_COLOUR")) sscanf(col, "%d,%d,%d", &rgb[0], &rgb[1], &rgb[2]);
    // above his head, a little toward the camera
    const float lx = float(ldf32(link + kPos)), ly = float(ldf32(link + kPos + 4)), lz = float(ldf32(link + kPos + 8));
    float dx = g_stage.shot_eye[0] - lx, dz = g_stage.shot_eye[2] - lz;
    const float d = std::hypot(dx, dz);
    if (d > 1) dx /= d, dz /= d;
    const float x = lx + dx * 50, y = ly + 90, z = lz + dz * 50;
    g_light.before.assign(kEnvBytes / 4, 0);
    for (uint32_t i = 0; i < kEnvBytes / 4; i++) g_light.before[i] = ld32(kEnvLight + 4 * i);
    call(c, kPlightCut, {rec});
    std::memset(mem::ptr(rec), 0, game_lights::kRecordBytes);
    call(c, kLightCt, {rec});
    stf32(rec + game_lights::kPos, x), stf32(rec + game_lights::kPos + 4, y), stf32(rec + game_lights::kPos + 8, z);
    for (int i = 0; i < 3; i++) st16(rec + game_lights::kColor + 2 * uint32_t(i), uint16_t(rgb[i]));
    st16(rec + game_lights::kColor + 6, 255);
    stf32(rec + game_lights::kPower, power), stf32(rec + game_lights::kFlicker, 0.0f);
    call(c, kPlightSet, {rec});
    g_light.on = true, g_light.passes = 0;
    LOG("[appearance] light test: a point light over Link at %.1f %.1f %.1f, colour %d %d %d, power %.0f", x, y, z, rgb[0], rgb[1], rgb[2], power);
}
// 10 passes after it came on: the environment-light words that changed (some change with the time of day anyway)
void light_tick() {
    if (!g_light.on && !g_light.shadows) return;
    if (++g_light.passes != 10) return;
    if (g_light.shadows)  // 0 here: the map isn't the 1024 x 1024 target the renderer looks for
        LOG("[appearance] light test: %u shadow-map draws left out in 10 passes", shadow_switch::left_out.load());
    if (!g_light.on || g_light.before.empty()) return;
    std::string out;
    int n = 0;
    for (uint32_t i = 0; i < kEnvBytes / 4; i++) {
        const uint32_t now = ld32(kEnvLight + 4 * i);
        if (now == g_light.before[i]) continue;
        if (++n > 48) continue;
        char b[64];
        std::snprintf(b, sizeof b, " +%X %08X>%08X (%g>%g)", 4 * i, g_light.before[i], now, double(u32_as_f32(g_light.before[i])), double(u32_as_f32(now)));
        out += b;
    }
    LOG("[appearance] light test: %d environment-light word(s) changed:%s", n, out.c_str());
}

// (Dec 7 2026) the camera at a center and an eye
void set_camera(Cpu* c, const float look[3], const float eye[3]) {
    for (int i = 0; i < 3; i++) stf32(g_stage.scratch + 4 * i, look[i]), stf32(g_stage.scratch + 12 + 4 * i, eye[i]);
    call(c, kSetCamera, {g_stage.camera, g_stage.scratch, g_stage.scratch + 12});
}

// (Dec 7 2026) Link's color picker mode: the dyer's "appearance_spot" in the manifest (wwhd-mods\export_dyer_props.py
// writes it from the Blender markers LinkSpot and LinkCamera; the edit folder's manifest is read each time):
//   "appearance_spot": {"position": {"x", "y", "z"}, "facing": <degrees, the game's angle>,
//                       "camera": {"eye": {"x", "y", "z"}, "look": {"x", "y", "z"}, "fovy"},
//                       "avoid": [{"name", "x", "z", "r"}, ...]}   ((build 19, v40 export) places Link keeps out of)
// No camera: today's close camera, from the spot. False: no spot (the page opens where Link stands, as before)
bool read_spot(float pos[3], float& facing, bool& has_shot, float eye[3], float look[3], float& fovy,
               std::vector<Stage::Zone>& zones) {
    zones.clear();
    std::span<const uint8_t> bytes;
    if (!guestbuiltin::package_file("builtin:link-appearance", "manifest.json", bytes)) return false;
    mods::json::Value v;
    try {
        v = mods::json::parse(std::string(bytes.begin(), bytes.end()));
    } catch (const std::exception& e) {
        LOG("[appearance] the manifest can't be read for Link's spot: %s", e.what());
        return false;
    }
    const mods::json::Value* spot = nullptr;
    for (const auto& a : v.get("actors").array)
        if (a.get("id").string() == "dyer" && a.get("appearance_spot").type == mods::json::Value::Object) spot = &a.get("appearance_spot");
    if (!spot) return false;
    auto xyz = [](const mods::json::Value& o, float out[3]) {
        const char* k[3] = {"x", "y", "z"};
        for (int i = 0; i < 3; i++) {
            const auto& n = o.get(k[i]);
            if (n.type != mods::json::Value::Number || !std::isfinite(n.number)) return false;
            out[i] = float(n.number);
        }
        return true;
    };
    if (!xyz(spot->get("position"), pos)) {
        LOG("[appearance] appearance_spot: no position: the page opens where Link stands");
        return false;
    }
    facing = float(spot->get("facing").number * kPi / 180.0);
    const auto& cam = spot->get("camera");
    has_shot = cam.type == mods::json::Value::Object && xyz(cam.get("eye"), eye) && xyz(cam.get("look"), look);
    const auto& f = cam.get("fovy");  // (v39 export: LinkCamera's lens)
    fovy = has_shot && f.type == mods::json::Value::Number && f.number > 5 && f.number < 120 ? float(f.number) : 0.0f;
    // (build 27, v41 export) "light": YOUR Sun light LinkLight, the direction from Link toward it
    g_spot_light.has = false;
    g_spot_light.has_at = false;
    // (build 33, v42 export) "light_at": where LinkLight stands, game units: the shadows start there
    if (float a[3]; spot->get("light_at").type == mods::json::Value::Object && xyz(spot->get("light_at"), a)) {
        g_spot_light.has_at = true;
        for (int i = 0; i < 3; i++) g_spot_light.at[i] = a[i];
    }
    if (float d[3]; spot->get("light").type == mods::json::Value::Object && xyz(spot->get("light"), d)) {
        const float l = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (l > 0.5f && l < 1.5f) {
            g_spot_light.has = true;
            for (int i = 0; i < 3; i++) g_spot_light.dir[i] = d[i] / l;
        }
    }
    // (build 19, v40 export) places Link's middle keeps out of on his way: {"x", "z", "r", "name"}, game units
    const auto& avoid = spot->get("avoid");
    if (avoid.type == mods::json::Value::Array)
        for (const auto& a : avoid.array) {
            const auto &x = a.get("x"), &z = a.get("z"), &r = a.get("r");
            if (x.type != mods::json::Value::Number || z.type != mods::json::Value::Number || r.type != mods::json::Value::Number ||
                !(r.number > 1 && r.number < 2000) || zones.size() >= 8)
                continue;
            Stage::Zone zn;
            zn.x = float(x.number), zn.z = float(z.number), zn.r = float(r.number);
            zn.name = a.get("name").type == mods::json::Value::String ? a.get("name").string() : "a zone";
            zones.push_back(zn);
        }
    return true;
}

// (build 19) the way from (x, z) to the spot round the zones. The first zone the straight way crosses is gone round:
// along a tangent from Link to a ring a little wider than the zone, along that ring on its shorter side (a point every
// 45 degrees at most), and along a tangent to the spot. A zone Link starts in, or that the spot is in, is shrunk to
// leave them outside it (logged).
void plan_way(float x, float z) {
    auto& s = g_stage;
    for (auto& zn : s.zones) {
        const float to_spot = std::hypot(s.target[0] - zn.x, s.target[2] - zn.z);
        if (to_spot < zn.r) {
            LOG("[appearance] your spot is inside %s (%.0f units from its middle, %.0f round it): kept %.0f units round its "
                "middle this time; move LinkSpot out of it",
                zn.name.c_str(), to_spot, zn.r, std::max(0.0f, to_spot - 5));
            zn.r = std::max(0.0f, to_spot - 5);
        }
        const float from_link = std::hypot(x - zn.x, z - zn.z);
        if (from_link < zn.r) {
            LOG("[appearance] Link starts inside %s (%.0f units from its middle): kept %.0f units round its middle this time",
                zn.name.c_str(), from_link, std::max(0.0f, from_link - 5));
            zn.r = std::max(0.0f, from_link - 5);
        }
    }
    s.ways = 0, s.way_at = 0;
    const float bx = s.target[0], bz = s.target[2];
    for (const auto& zn : s.zones) {
        if (zn.r < 1) continue;
        const float dx = bx - x, dz = bz - z, len = std::hypot(dx, dz);
        if (len < 1) break;
        const float ux = dx / len, uz = dz / len;
        const float t = std::clamp((zn.x - x) * ux + (zn.z - z) * uz, 0.0f, len);
        if (std::hypot(zn.x - (x + ux * t), zn.z - (z + uz * t)) >= zn.r) continue;
        const double two_pi = 2 * kPi;
        auto wrap2 = [&](double a) { a = std::fmod(a, two_pi); return a < 0 ? a + two_pi : a; };
        const double ring = zn.r * 1.15 + 10;
        const double da = std::hypot(x - zn.x, z - zn.z), db = std::hypot(bx - zn.x, bz - zn.z);
        const double ta = std::atan2(x - zn.x, z - zn.z), tb = std::atan2(bx - zn.x, bz - zn.z);
        const double aa = std::acos(std::min(1.0, ring / std::max(da, ring))), ab = std::acos(std::min(1.0, ring / std::max(db, ring)));
        const double ccw = wrap2((tb - ab) - (ta + aa)), cw = wrap2((ta - aa) - (tb + ab));
        const double from = ccw <= cw ? ta + aa : ta - aa, arc = std::min(ccw, cw), dir = ccw <= cw ? 1.0 : -1.0;
        const int n = std::clamp(int(std::ceil(arc / (kPi / 4))), 1, 4);
        for (int i = 0; i <= n && s.ways < 7; i++) {
            const double a = from + dir * arc * i / n;
            s.way[s.ways][0] = float(zn.x + std::sin(a) * ring), s.way[s.ways][1] = float(zn.z + std::cos(a) * ring);
            s.ways++;
        }
        std::string list;
        for (int i = 0; i < s.ways; i++) list += " (" + std::to_string(int(s.way[i][0])) + ", " + std::to_string(int(s.way[i][1])) + ")";
        LOG("[appearance] Link's way goes round %s (%.0f units round its middle) on its %s side, through%s", zn.name.c_str(), zn.r,
            dir > 0 ? "one" : "other", list.c_str());
        break;
    }
    if (s.ways == 0 && !s.zones.empty()) LOG("[appearance] Link's way: straight to the spot (clear of your %zu zone(s))", s.zones.size());
    s.way[s.ways][0] = bx, s.way[s.ways][1] = bz, s.ways++;
}

// the shot turned `orbit` radians around Link (where he stands now)
void place_shot(Cpu* c, uint32_t link) {
    aim_tick();  // (build 23) the shadow tests while the page is open
    aspect::set_shot_fovy(g_stage.shot_fovy);
    const float px = float(ldf32(link + kPos)), pz = float(ldf32(link + kPos + 8));
    const float cs = std::cos(g_stage.orbit), sn = std::sin(g_stage.orbit);
    float eye[3], look[3];
    auto turn = [&](const float in[3], float out[3]) {
        const float dx = in[0] - px, dz = in[2] - pz;
        out[0] = px + dx * cs + dz * sn, out[1] = in[1], out[2] = pz - dx * sn + dz * cs;
    };
    turn(g_stage.shot_eye, eye), turn(g_stage.shot_look, look);
    set_camera(c, look, eye);
}

// the game's camera to the shot, eased (glide 0..1). (build 19) The eye swings round the spot (its direction,
// distance and height from the spot each eased) instead of a straight line, so it passes round Link rather than
// through him or the tree; eased in and out more gently (smootherstep)
void place_glide(Cpu* c) {
    const float t = std::clamp(g_stage.glide, 0.0f, 1.0f), e = t * t * t * (t * (t * 6 - 15) + 10);
    if (g_stage.shot_fovy > 0)  // the zoom too, from the game's to LinkCamera's
        aspect::set_shot_fovy(g_stage.game_fovy > 0 ? g_stage.game_fovy + (g_stage.shot_fovy - g_stage.game_fovy) * e : g_stage.shot_fovy);
    float eye[3], look[3];
    for (int i = 0; i < 3; i++) look[i] = g_stage.from_look[i] + (g_stage.shot_look[i] - g_stage.from_look[i]) * e;
    const float px = g_stage.target[0], pz = g_stage.target[2];
    const float r0 = std::hypot(g_stage.from_eye[0] - px, g_stage.from_eye[2] - pz), r1 = std::hypot(g_stage.shot_eye[0] - px, g_stage.shot_eye[2] - pz);
    if (r0 > 30 && r1 > 30) {
        const float a0 = std::atan2(g_stage.from_eye[0] - px, g_stage.from_eye[2] - pz);
        const float a1 = std::atan2(g_stage.shot_eye[0] - px, g_stage.shot_eye[2] - pz);
        const float a = a0 + float(std::remainder(double(a1 - a0), 2 * 3.14159265358979)) * e, r = r0 + (r1 - r0) * e;
        eye[0] = px + std::sin(a) * r, eye[2] = pz + std::cos(a) * r;
        eye[1] = g_stage.from_eye[1] + (g_stage.shot_eye[1] - g_stage.from_eye[1]) * e;
    } else {
        for (int i = 0; i < 3; i++) eye[i] = g_stage.from_eye[i] + (g_stage.shot_eye[i] - g_stage.from_eye[i]) * e;
    }
    set_camera(c, look, eye);
}
// (build 19) the glide one pass further (its set time)
void glide_pass() {
    g_stage.glide_done = std::min(g_stage.glide_done + 1, g_stage.glide_passes);
    g_stage.glide = float(g_stage.glide_done) / float(std::max(1, g_stage.glide_passes));
    g_glide_light.store(g_stage.glide, std::memory_order_relaxed);  // (build 34) the light's fade with the swing
}

// (build 19) Link moved to (x, z) where he stands, as the editor's fly camera and WWHD_LINK_WARP move him (his
// position's copies and the HD's retained copy, which 0240D130 writes back over him each update)
void set_place(uint32_t link, float x, float z) {
    const float y = float(ldf32(link + kPos + 4));
    for (uint32_t off : {0x2ECu, 0x300u, 0x314u}) stf32(link + off, x), stf32(link + off + 4, y), stf32(link + off + 8, z);
    stf32(GD(0x1046CD48), x), stf32(GD(0x1046CD4C), y), stf32(GD(0x1046CD50), z);
}

// (Dec 7 2026) the walk: a stick toward the next point. (build 19) The stick's left and right as the game has them
// (the "mirrored" guess of builds 17 and 18 is gone: near the spot his steps slid along the Fdai, it guessed wrong
// and steered him away, log wwhd_2026-12-07_18-38-27; the run that reached the spot steered plain). His facing is
// turned to his way as he goes (as the right stick turns him on the page), so he sets off at once instead of turning
// slowly on the spot first and doesn't circle round the spot. Near the spot the stick lets go; once he has nearly
// stopped he is eased onto it (his position moved a little each pass). Returns true when he is there (or gave up)
constexpr float kRunStick = 1.0f;     // (build 18, Alec: he walked comically slowly) a run
constexpr float kWalkStick = 0.5f;    // the rest after his stop, when it leaves him short
constexpr float kSlideFrom = 12.0f;   // this near, the rest is a short slide (game units)
constexpr float kTurnRate = 0.6f;     // his facing turned at most this far a pass toward his way (radians, about 34 degrees)
constexpr float kNextPoint = 30.0f;   // a point of the way passed this near (game units)
constexpr int kWalkFrames = 240;      // at most 8 s
bool walk_step(uint32_t link) {
    auto& s = g_stage;
    const float x = float(ldf32(link + kPos)), z = float(ldf32(link + kPos + 8));
    const float step = std::hypot(x - s.last[0], z - s.last[1]);
    s.last[0] = x, s.last[1] = z;
    s.frames++;
    const float to_spot = std::hypot(s.target[0] - x, s.target[2] - z);
    while (s.way_at < s.ways - 1 && std::hypot(s.way[s.way_at][0] - x, s.way[s.way_at][1] - z) < kNextPoint) s.way_at++;
    // how much of the way is left (round the zones, his distance to the spot itself can grow for a while)
    float left = std::hypot(s.way[s.way_at][0] - x, s.way[s.way_at][1] - z);
    for (int i = s.way_at; i + 1 < s.ways; i++) left += std::hypot(s.way[i + 1][0] - s.way[i][0], s.way[i + 1][1] - s.way[i][1]);
    if (left < s.best - 2) s.best = left, s.stuck = 0;
    else s.stuck++;
    const bool last_leg = s.way_at >= s.ways - 1;
    const float heading = float(int16_t(ld16(link + kAngleY))) * float(kPi) / 32768.0f;
    // the end: the stick let go about where his run's stop carries him to the spot, then eased onto it
    if (!s.easing && last_leg && to_spot < 24 + step * 2.5f) {
        s.easing = true, s.easing_frames = 0;
        LOG("[appearance] walk: %.0f units from the spot at %.1f a pass: the stick lets go", to_spot, step);
    }
    if (s.easing) {
        g_steer_x = 0, g_steer_y = 0;
        s.easing_frames++;
        if (to_spot < 1.5f || s.easing_frames > 60) return true;
        const float want = std::atan2(s.target[0] - x, s.target[2] - z);
        if (to_spot > kSlideFrom) {
            // his stop left him short: once he has slowed, he walks the rest (a 0.5 stick: about 5 units a pass, log
            // wwhd_2026-12-07_18-38-27), still turned to it
            if (step < 6) {
                const float next = heading + std::clamp(wrap_pi(want - heading), -kTurnRate, kTurnRate);
                set_facing(link, int16_t(std::lround(wrap_pi(next) * 32768.0f / float(kPi))));
                const float cam = std::atan2(float(ldf32(s.camera + kCenter)) - float(ldf32(s.camera + kEye)),
                                             float(ldf32(s.camera + kCenter + 8)) - float(ldf32(s.camera + kEye + 8)));
                const float a = wrap_pi(cam - want);
                g_steer_x = std::sin(a) * kWalkStick, g_steer_y = std::cos(a) * kWalkStick;
            }
        } else if (step < 3 || s.easing_frames > 20) {  // the last few units: a short slide (at most 4 units a pass)
            const float move = std::min(to_spot, std::clamp(to_spot * 0.35f, 1.0f, 4.0f));
            set_place(link, x + (s.target[0] - x) / to_spot * move, z + (s.target[2] - z) / to_spot * move);
            s.last[0] = float(ldf32(link + kPos)), s.last[1] = float(ldf32(link + kPos + 8));
        }
        return false;
    }
    if (s.frames >= kWalkFrames || s.stuck >= 45) {
        g_steer_x = 0, g_steer_y = 0;
        LOG("[appearance] Link didn't reach his spot (%.0f units away after %.1f s%s): the page opens where he stands", to_spot,
            s.frames / 30.0f, s.stuck >= 45 ? ", he stopped getting closer" : "");
        return true;
    }
    const float tx = s.way[s.way_at][0], tz = s.way[s.way_at][1];
    const float want = std::atan2(tx - x, tz - z);  // the game's angle: 0 looks along +z
    // his facing turned toward his way (kTurnRate a pass)
    const float next = heading + std::clamp(wrap_pi(want - heading), -kTurnRate, kTurnRate);
    set_facing(link, int16_t(std::lround(wrap_pi(next) * 32768.0f / float(kPi))));
    // the camera's direction (from its eye to its center, as set this pass); stick angle a (0: up, positive: right)
    // moves him along cam - a
    const float cam = std::atan2(float(ldf32(s.camera + kCenter)) - float(ldf32(s.camera + kEye)),
                                 float(ldf32(s.camera + kCenter + 8)) - float(ldf32(s.camera + kEye + 8)));
    const float a = wrap_pi(cam - want);
    if (s.frames % 10 == 1)  // how the walk goes, to tune it
        LOG("[appearance] walk: %.0f units from the spot, %.1f a pass, heading %.0f (way %.0f), point %d of %d", to_spot, step,
            heading * 180 / kPi, want * 180 / kPi, s.way_at + 1, s.ways);
    g_steer_x = std::sin(a) * kRunStick, g_steer_y = std::cos(a) * kRunStick;
    return false;
}

bool stage_start(Cpu* c, std::string& why) {
    if (!(why = ss::control_problem()).empty()) return false;
    if (story_scenes::active()) return why = "a mod scene is running", false;
    const uint32_t play = call(c, kPlayFn), camera = call(c, kCameraFn);
    const uint32_t link = play ? ld32(play + kPlayer) : 0;
    if (!play || !camera || !link) return why = "Link is not in the scene", false;
    if (ld8(play + kMode) || ld8(play + kOrderCount)) return why = "an event is running", false;
    // (this fork) no event: the game gets an idle controller while the page is open (pad), so Link stays where he is
    // and plays his own standing animations (breathing, looking about) instead of freezing as he did in the
    // compulsory event the page used to start. If the game starts an event meanwhile, the page closes (logic_service).
    if (!g_stage.scratch) g_stage.scratch = mem::host_alloc(32, 16);
    g_stage.on = true, g_stage.play = play, g_stage.camera = camera;
    memcpy(g_stage.saved, mem::ptr(camera + kCenter), 24);
    g_stage.camera_was_active = ld8(camera + kActive) != 0;
    g_stage.hud = ld8(play + kHudShown) != 0;
    for (int i = 0; i < 3; i++) g_stage.link[i] = float(ldf32(link + kPos + 4 * uint32_t(i)));
    g_stage.heading = int16_t(ld16(link + kAngleY));
    g_stage.orbit = kStartOrbit, g_stage.turn = 0;
    // (Dec 7 2026) Link's color picker mode: a spot of Alec's near enough (15 m): he walks there first
    float pos[3], facing = 0, eye[3], look[3], fovy = 0;
    bool has_shot = false;
    g_stage.spot = false, g_stage.phase = Stage::kPage;
    // the game's own zoom (view_class mFovy, as cloud_proto.cpp reads it): logged, and where the shot's glides from
    {
        const uint32_t view = ld32(play + 0x5FA4);
        const float f = view ? float(ldf32(view + 0xD4)) : 0.0f;
        g_stage.game_fovy = f > 5 && f < 120 ? f : 0.0f;
        LOG("[appearance] the game's camera zoom: vertical FOV %.1f degrees", f);
    }
    if (read_spot(pos, facing, has_shot, eye, look, fovy, g_stage.zones)) {
        const float away = std::hypot(pos[0] - g_stage.link[0], pos[2] - g_stage.link[2]);
        if (away > 1500 || std::fabs(pos[1] - g_stage.link[1]) > 300) {
            LOG("[appearance] Link's spot is %.0f units away: the page opens where he stands", away);
        } else {
            g_stage.spot = true, g_stage.phase = Stage::kWalk;
            for (int i = 0; i < 3; i++) g_stage.target[i] = pos[i];
            g_stage.facing = facing;
            g_stage.shot_fovy = fovy;
            if (!has_shot) {  // today's close camera, around the spot
                const double a = facing + kStartOrbit, fx = std::sin(a), fz = std::cos(a), dist = 95 + 110 * std::fabs(kStartOrbit);
                const double shift = 50 * dist / 205;
                eye[0] = float(pos[0] + fx * dist), eye[1] = pos[1] + 66, eye[2] = float(pos[2] + fz * dist);
                look[0] = float(pos[0] + fz * shift), look[1] = pos[1] + 44, look[2] = float(pos[2] - fx * shift);
            }
            for (int i = 0; i < 3; i++) {
                g_stage.shot_eye[i] = eye[i], g_stage.shot_look[i] = look[i];
                g_stage.from_look[i] = ldf32(camera + kCenter + 4 * uint32_t(i)), g_stage.from_eye[i] = ldf32(camera + kEye + 4 * uint32_t(i));
            }
            // (Dec 7 2026, build 17b) to the spot, then he turns on it (kTurn). (build 19) Round the manifest's zones
            // (Alec's NoLinkZone around the Fdai he puts behind the spot: build 18 ran him into it)
            g_stage.glide = 0, g_stage.glide_done = 0, g_stage.frames = 0, g_stage.stuck = 0;
            g_stage.easing = false, g_stage.easing_frames = 0;
            g_stage.best = 1e9f;
            g_stage.turn_link = true, g_stage.written = 0, g_stage.undone = 0;
            g_stage.last[0] = g_stage.link[0], g_stage.last[1] = g_stage.link[2];
            g_stage.orbit = 0;
            {
                const char* gs = getenv("WWHD_APPEARANCE_GLIDE");
                const float secs = gs && *gs ? float(atof(gs)) : 1.6f;
                g_stage.glide_passes = std::clamp(int(std::lround(secs * 30)), 1, 300);
            }
            plan_way(g_stage.link[0], g_stage.link[2]);
            LOG("[appearance] Link runs to his spot (%.1f, %.1f, %.1f), %.0f units away, facing %.0f; %s over %.1f s, zoom %s", pos[0], pos[1],
                pos[2], away, facing * 180 / kPi, has_shot ? "the camera swings to your LinkCamera shot" : "no LinkCamera: the close camera at the spot",
                g_stage.glide_passes / 30.0f, fovy > 0 ? (std::to_string(int(fovy + 0.5f)) + " degrees (LinkCamera's lens)").c_str() : "the game's own");
            // (Dec 8 2026, build 28) Alec: the light must be fully in place by the time Link and the camera are. It now
            // starts with the camera's swing and eases in over the same time (WWHD_APPEARANCE_LIGHT_EASE still wins)
            ease_set_secs(g_stage.glide_passes / 30.0f);
            g_glide_light.store(has_shot ? 0.0f : -1.0f, std::memory_order_relaxed);  // (build 34) starts at the game's light
            light_on(c, play, link);
            LOG("[appearance] Link's light: easing in with the camera's swing (%.1f s)", g_stage.glide_passes / 30.0f);
        }
    }
    call(c, kStopCamera, {camera});
    call(c, kHideHud);
    if (g_stage.spot) {
        preload_skins();   // (build 18) the page's pictures, on a thread
        read_menu_art();   // and the menu art, now (the camera's glide starts slowly) instead of in the page's first frame
        place_glide(c);
        g_steer_x = 0, g_steer_y = 0;
        g_walking = true;
    } else {
        place_camera(c);
    }
    return true;
}

void stage_stop(Cpu* c, bool ours) {
    if (!g_stage.on) return;
    if (ours) {
        memcpy(mem::ptr(g_stage.camera + kCenter), g_stage.saved, 24);
        call(c, kResetCamera, {g_stage.camera});
        if (g_stage.camera_was_active) call(c, kStartCamera, {g_stage.camera});
        call(c, g_stage.hud ? kShowHud : kHideHud);
    }
    g_stage.on = false;
    g_walking = false, g_steer_x = 0, g_steer_y = 0;
    aspect::set_shot_fovy(0);  // the game's own zoom again
    // (Dec 8 2026, build 28) Alec: every light change drops the moment the page closes (no ease back)
    light_off(c, true);
}

void close_page(Cpu* c, bool keep, bool ours) {
    Look kept;
    {
        std::lock_guard<std::mutex> lk(g_page_mu);
        kept = g_page.look();
    }
    stage_stop(c, ours);
    publish(c, {});
    store::preview(false, {});
    if (keep) {
        std::string why;
        set_current(kept, why);
    }
    g_has_pad = false;
    LOG("[appearance] colour page closed (%s): %s", keep ? "kept" : "put back", keep ? (kept.empty() ? "Link's own colours" : to_text(kept).c_str()) : "-");
}

std::vector<int> number_list(const char* env) {
    std::vector<int> v;
    for (const char* p = env; p && *p;) {
        char* end;
        const long n = strtol(p, &end, 10);
        if (end == p) break;
        v.push_back(int(n));
        p = *end == ',' ? end + 1 : end;
    }
    return v;
}
// test aid: the page's HUD list as the TV overlay draws it, into a PNG of the TV picture's shape (screenshots hold the
// game's picture only; the guest HUD is drawn over it in the window). Pictures (text, menu art) sampled nearest,
// rectangles, circles and lines blended over a transparent picture.
void test_overlay(const std::string& path) {
    const float h = 720, w = std::round(h * aspect::game());
    std::vector<float> px(size_t(w) * size_t(h) * 4, 0.0f);
    auto blend = [&](int x, int y, float r, float g, float b, float a) {
        if (x < 0 || y < 0 || x >= int(w) || y >= int(h) || a <= 0) return;
        float* d = &px[(size_t(y) * size_t(w) + size_t(x)) * 4];
        d[0] = r * a + d[0] * (1 - a), d[1] = g * a + d[1] * (1 - a), d[2] = b * a + d[2] * (1 - a), d[3] = a + d[3] * (1 - a);
    };
    for (const auto& list : guestmods::hud::store().snapshot(0)) {
        if (list->owner != kOwner) continue;
        for (const Command& c : list->commands) {
            const auto a = guestmods::hud::anchored(c.x, c.y, c.anchor, w, h, 1280, 720), b = guestmods::hud::anchored(c.x + c.w, c.y + c.h, c.anchor, w, h, 1280, 720);
            const float cr = float(c.rgba >> 24) / 255, cg = float(c.rgba >> 16 & 255) / 255, cb = float(c.rgba >> 8 & 255) / 255, ca = float(c.rgba & 255) / 255;
            switch (c.kind) {
            case Command::Rect:
                for (int y = int(a.y); y < int(b.y); y++)
                    for (int x = int(a.x); x < int(b.x); x++) blend(x, y, cr, cg, cb, ca);
                break;
            case Command::Circle: case Command::CircleOutline:
                for (int y = int(a.y - c.size - 2); y <= int(a.y + c.size + 2); y++)
                    for (int x = int(a.x - c.size - 2); x <= int(a.x + c.size + 2); x++) {
                        const float d = std::hypot(x + 0.5f - a.x, y + 0.5f - a.y);
                        const bool in = c.kind == Command::Circle ? d <= c.size : std::fabs(d - c.size) <= c.thickness / 2;
                        if (in) blend(x, y, cr, cg, cb, ca);
                    }
                break;
            case Command::Line: {
                const float dx = b.x - a.x, dy = b.y - a.y, len2 = std::max(1e-6f, dx * dx + dy * dy);
                for (int y = int(std::min(a.y, b.y) - c.thickness); y <= int(std::max(a.y, b.y) + c.thickness); y++)
                    for (int x = int(std::min(a.x, b.x) - c.thickness); x <= int(std::max(a.x, b.x) + c.thickness); x++) {
                        const float t = std::clamp(((x + 0.5f - a.x) * dx + (y + 0.5f - a.y) * dy) / len2, 0.0f, 1.0f);
                        if (std::hypot(x + 0.5f - (a.x + t * dx), y + 0.5f - (a.y + t * dy)) <= c.thickness / 2) blend(x, y, cr, cg, cb, ca);
                    }
                break;
            }
            case Command::Picture: {
                if (!c.image || !c.image->width) break;
                const auto& im = *c.image;
                for (int y = int(a.y); y < int(b.y); y++)
                    for (int x = int(a.x); x < int(b.x); x++) {
                        const float u = c.u0 + (c.u1 - c.u0) * ((x + 0.5f - a.x) / std::max(1.0f, b.x - a.x));
                        const float v = c.v0 + (c.v1 - c.v0) * ((y + 0.5f - a.y) / std::max(1.0f, b.y - a.y));
                        const uint32_t sx = std::min(im.width - 1, uint32_t(std::max(0.0f, u * float(im.width))));
                        const uint32_t sy = std::min(im.height - 1, uint32_t(std::max(0.0f, v * float(im.height))));
                        const uint8_t* t = &im.rgba[(size_t(sy) * im.width + sx) * 4];
                        blend(x, y, t[0] / 255.f * cr, t[1] / 255.f * cg, t[2] / 255.f * cb, t[3] / 255.f * ca);
                    }
                break;
            }
            default: break;
            }
        }
    }
    std::vector<uint8_t> out(px.size());
    for (size_t i = 0; i < px.size(); i += 4) {
        const float al = px[i + 3];
        for (int k = 0; k < 3; k++) out[i + size_t(k)] = uint8_t(std::lround(std::clamp(al > 0 ? px[i + size_t(k)] / al : 0.0f, 0.0f, 1.0f) * 255));
        out[i + 3] = uint8_t(std::lround(std::clamp(al, 0.0f, 1.0f) * 255));
    }
    std::vector<uint8_t> png;
    if (!screenshot::encode_png_rgba(uint32_t(w), uint32_t(h), out.data(), png)) return;
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(png.data()), std::streamsize(png.size()));
    LOG("[appearance] test: page overlay %s", path.c_str());
}

// test aid: scripted presses on the page, and screenshots at page reads (WWHD_LINK_APPEARANCE_SHOTS=<read>,...)
// with the page's overlay (page_<read>.png in the screenshot folder)
int g_test_reads = 0;
void test_shot() {
    static const std::vector<int> at = number_list(getenv("WWHD_LINK_APPEARANCE_SHOTS"));
    if (std::find(at.begin(), at.end(), g_test_reads) == at.end()) return;
    screenshot::request();
    test_overlay(screenshot::dir() + "/page_" + std::to_string(g_test_reads) + ".png");
    LOG("[appearance] test: screenshot at page read %d", g_test_reads);
}
uint32_t test_buttons() {
    static const char* env = getenv("WWHD_LINK_APPEARANCE_KEYS");
    static std::vector<std::pair<int, uint32_t>> keys = [] {
        std::vector<std::pair<int, uint32_t>> v;
        if (!env) return v;
        std::string s(env);
        size_t at = 0;
        while (at < s.size()) {
            size_t end = s.find(',', at);
            if (end == std::string::npos) end = s.size();
            const std::string it = s.substr(at, end - at);
            const size_t colon = it.find(':');
            if (colon != std::string::npos) v.push_back({atoi(it.c_str()), uint32_t(strtoul(it.c_str() + colon + 1, nullptr, 16))});
            at = end + 1;
        }
        return v;
    }();
    if (keys.empty() || !g_page.is_open()) return 0;
    for (const auto& [at, b] : keys)
        if (g_test_reads >= at && g_test_reads < at + 4) return b;
    return 0;
}

void open_page_now(Cpu* c) {
    texts(casual_clothes(c));
    {
        const Look now = current();
        store::preview(true, now);
        std::lock_guard<std::mutex> pk(g_page_mu);
        g_page.open(now);
    }
    g_reads_without_pad = 0;
    g_has_pad = true;
    sound(c, Sound::Open);
    if (g_stage.spot) LOG("[appearance] colour page open at Link's spot (Link held by an idle controller, no event)");
    else LOG("[appearance] colour page open (camera on Link's left, Link held by an idle controller, no event)");
}

}  // namespace

bool request_page(std::string& why) {
    if (current_file() < 0) return why = "no save file is played", false;
    if (g_page.is_open()) return why = "the colour page is open", false;
    g_want = 150;  // (5 s at 30 Hz for the talk's event to end)
    return true;
}

bool page_open() { return g_has_pad.load(std::memory_order_relaxed); }

void service() {
    static bool model_seen = false;
    if (!model_seen && !link_masks::pack_path().empty()) {  // (Dec 21 2026) once: the content mods' files are in place
        model_seen = true;
        store::model_files({link_model::save_look, link_model::clear_looks});
        if (const link_model::Model* m = link_model::active()) store::use_model(link_model::read_looks(*m));
    }
    const int f = read_file();
    bool fresh = false;
    if (f >= 0)
        if (const uint32_t save = game_progress::save_address())
            fresh = new_game(static_cast<const uint8_t*>(mem::ptr(save + kEvents)));
    const Look look = store::frame(f, fresh);
    if (g_wanted) g_wanted--;
    if (look.empty() && !g_worn_any && !g_wanted) return;
    apply(look);
}

void want_textures() { g_wanted = 4; }

std::vector<GameTexture> game_textures() {
    std::vector<GameTexture> out;
    const uint32_t base = g_base.load();
    if (g_scan.load(std::memory_order_acquire) != 2 || !base) return out;
    for (const Tex& t : g_tex)
        if (t.game_img && ftex_ok(base + t.m->ftex, *t.m)) out.push_back({base + t.m->ftex, t.game_img, t.game_mip, t.m});
    return out;
}

// (build 36b) Alec (23:25): from the moment the dyer's talk ends until the page closes, Link keeps turning his head to
// the dyer (the game's "look at the nearest person"), unless turned nearly away from her.
//
// (build 37) The game's own code (Alec's look_code_report.txt from build\gen, Dec 9 2026): daPy_lk_c::setNeckAngle
// (02400C4C, called only from daPy_lk_c::execute) picks who Link's head turns to, first found wins:
//   - the talk partner (process id at gameInfo +0x529C, while the talk status bit gameInfo +0x5CD8 & 0x10 is up),
//     else Link +0x65B0, else the camera's target (process id at camera +0x378: 024F8044 / 024FA018)
//   - the event's look actor (gameInfo +0x5B38)
//   - the kept look request (dAttLook_c at gameInfo +0x594C, process id at +0x5958; the one NPCs fill with request)
//   - checkLook (02400B14, which skips anyone more than 0x6000 off his facing: "unless turned nearly away") on the
//     lock-on list's first actor (attention +0xD4 holds the list's count), Link +0x65B4 (where the dyer's address sat
//     in the 16:23 log), +0x65BC, +0x65C0, +0x65C4
//   - the second look slot (gameInfo +0x595C, process id at +0x5968)
// Each of these is checked for "nobody" (0 / 0xFFFFFFFF) by the game itself, the normal state with no one around.
// While the page holds Link's look, the hook on setNeckAngle (climb.cpp) shows it "nobody" in every one of them for that
// call only, and puts back exactly what was there right after (nothing else in the game sees the change): his head
// goes back to straight ahead the game's own way, for the dyer and anyone else who walks by
constexpr uint32_t kLinkAttention = 0x6894;
enum class SlotKind { Address, Pid, Count };
struct NeckSlot {
    const char* name;
    SlotKind kind;
    uint64_t hidden = 0, dyer = 0;  // calls it held someone / held the dyer
};
NeckSlot g_neck_slots[] = {
    {"the talk partner (gameInfo +529C)", SlotKind::Pid},
    {"Link +65B0", SlotKind::Address},
    {"the camera's target (camera +378)", SlotKind::Pid},
    {"the event's look actor (gameInfo +5B38)", SlotKind::Address},
    {"the kept look request (gameInfo +5958)", SlotKind::Pid},
    {"the lock-on list (attention +D4, its count)", SlotKind::Count},
    {"Link +65B4", SlotKind::Address},
    {"Link +65BC", SlotKind::Address},
    {"Link +65C0", SlotKind::Address},
    {"Link +65C4", SlotKind::Address},
    {"the second look slot (gameInfo +5968)", SlotKind::Pid},
};
constexpr size_t kNeckSlots = sizeof g_neck_slots / sizeof g_neck_slots[0];
struct LookGuard {
    bool on = false;
    uint32_t dyer = 0, pid = 0;
    uint64_t passes = 0, neck_calls = 0, neck_skipped = 0;
    // the call in progress: which words were swapped, what they held, what was written
    struct Swap { uint32_t at = 0, held = 0, wrote = 0; };
    std::array<Swap, kNeckSlots> swaps{};
    bool in_call = false;
    uint64_t restore_kept = 0;  // words the game changed during the call (theirs kept, ours not put back)
} g_look_guard;
void look_guard_finish(const char* why) {
    LookGuard& g = g_look_guard;
    if (!g.on) return;
    std::string where;
    for (NeckSlot& s : g_neck_slots) {
        if (!s.hidden) continue;
        char b[160];
        std::snprintf(b, sizeof b, "; %s x%llu (the dyer x%llu)", s.name, (unsigned long long)s.hidden, (unsigned long long)s.dyer);
        where += b;
        s.hidden = s.dyer = 0;
    }
    LOG("[appearance] Link's head: the page held his look for %llu pass(es) (%s); setNeckAngle ran %llu time(s) with "
        "nobody to look at, %llu not guarded (Link's record unreadable)%s; hidden from it:%s",
        (unsigned long long)g.passes, why, (unsigned long long)g.neck_calls, (unsigned long long)g.neck_skipped,
        g.neck_calls ? "" : " (it NEVER ran while the page was up: the hook on 02400C4C is not reached)",
        where.empty() ? " nothing (no one was in any slot)" : where.c_str());
    g_night_ref = NightRef{};  // (build 38) measured again at the next talk's end
    if (g.restore_kept)
        LOG("[appearance] Link's head: %llu word(s) were changed by the game during setNeckAngle: the game's value kept",
            (unsigned long long)g.restore_kept);
    g = LookGuard{};
}
void look_guard(Cpu* c, uint32_t play) {
    LookGuard& g = g_look_guard;
    if (!g.on) {
        g.dyer = story_actors::actor_address(c, "link-appearance", "dyer");
        g.pid = g.dyer ? ld32(g.dyer + 4) : 0;
        g.on = true;
        night_reference(play ? ld32(play + kPlayer) : 0);  // (build 38) the lamps' light on Link at the talk's end
        LOG("[appearance] Link's head: no one to look at from now until the page closes (the dyer %08X, process %08X%s)",
            g.dyer, g.pid, g.dyer ? "" : ", not found: everyone is still hidden from his head");
    }
    g.passes++;
}
// the word each slot reads, 0 when it can't be read this call
uint32_t neck_slot_at(size_t i, uint32_t link) {
    const uint32_t gi = GD(0x1046F0B0);  // g_dComIfG_gameInfo.play (dComIfG_getGameInfo 025200D4)
    auto ok = [](uint32_t a) { return a && !(a & 3) && aim_guest(a) && aim_guest(a + 4); };
    uint32_t a = 0;
    switch (i) {
    case 0: a = gi + 0x529C; break;
    case 1: a = link + 0x65B0; break;
    case 2: {
        const uint32_t cam = ld32(gi + 0x5AF8);
        a = ok(cam) && ok(cam + 0x378) ? cam + 0x378 : 0;
        break;
    }
    case 3: a = gi + 0x5B38; break;
    case 4: a = gi + 0x5958; break;
    case 5: {
        const uint32_t att = ld32(link + kLinkAttention);
        a = ok(att) && ok(att + 0xD4) ? att + 0xD4 : 0;
        break;
    }
    case 6: a = link + 0x65B4; break;
    case 7: a = link + 0x65BC; break;
    case 8: a = link + 0x65C0; break;
    case 9: a = link + 0x65C4; break;
    case 10: a = gi + 0x5968; break;
    }
    return ok(a) ? a : 0;
}

// (build 37) climb.cpp's hook on daPy_lk_c::setNeckAngle (02400C4C): before and after the game's own
bool neck_before(Cpu* c, uint32_t link) {
    (void)c;
    LookGuard& g = g_look_guard;
    if (!g.on) return false;
    if (!link || (link & 3) || !aim_guest(link) || !aim_guest(link + 0x7000)) {
        g.neck_skipped++;
        return false;
    }
    g.neck_calls++;
    for (size_t i = 0; i < kNeckSlots; i++) {
        LookGuard::Swap& w = g.swaps[i];
        w = {};
        const uint32_t at = neck_slot_at(i, link);
        if (!at) continue;
        const uint32_t held = ld32(at);
        const SlotKind kind = g_neck_slots[i].kind;
        const uint32_t nobody = kind == SlotKind::Pid ? 0xFFFFFFFFu : 0u;
        if (held == nobody || (kind == SlotKind::Pid && held == 0)) continue;
        NeckSlot& s = g_neck_slots[i];
        const bool her = g.dyer && (kind == SlotKind::Pid ? held == g.pid : kind == SlotKind::Address ? held == g.dyer : false);
        if (s.hidden++ == 0)
            LOG("[appearance] Link's head: %s held %s%08X (%s): hidden from setNeckAngle while the page is up", s.name,
                kind == SlotKind::Count ? "a count of " : "", held, her ? "the dyer" : kind == SlotKind::Count ? "locked-on actors" : "someone else");
        if (her) s.dyer++;
        w = {at, held, nobody};
        st32(at, nobody);
    }
    g.in_call = true;
    return true;
}
void neck_after(Cpu* c, uint32_t link) {
    (void)c;
    (void)link;
    LookGuard& g = g_look_guard;
    if (!g.in_call) return;
    g.in_call = false;
    for (LookGuard::Swap& w : g.swaps) {
        if (!w.at) continue;
        if (ld32(w.at) == w.wrote) st32(w.at, w.held);
        else g.restore_kept++;
        w = {};
    }
}
void logic_service(Cpu* c, bool logic_pass) {
    // test aid: the page asked for at that TV frame (and tried until Link can stand still for it)
    if (static const uint64_t at = getenv("WWHD_LINK_APPEARANCE_PAGE") ? strtoull(getenv("WWHD_LINK_APPEARANCE_PAGE"), nullptr, 10) : 0; at && logic_pass) {
        static bool asked = false;
        if (!asked && render::frame_count() >= at) {
            asked = true;
            g_want = 1 << 20;
            LOG("[appearance] test: colour page asked for");
        }
    }
    if (!logic_pass) return;
    if (const link_model::Model* m = link_model::active(); m && !m->casual_only.empty()) link_model::clothes(worn_clothes(c));  // (Dec 21 2026)
    night_light_service(c);  // (build 36) the night light's fade, page open or closing
    if (g_stage.on || g_page.is_open()) look_guard(c, call(c, kPlayFn));  // (build 36b) from the dyer's talk's end
    else look_guard_finish("the page closed");
    if (const int closed = g_close.exchange(0)) {
        const uint32_t play = g_stage.on ? call(c, kPlayFn) : 0;
        close_page(c, closed == 2, g_stage.on && play == g_stage.play && call(c, kCameraFn) == g_stage.camera);
        return;
    }
    if (!g_page.is_open() && !g_stage.on) {
        const int want = g_want.load();
        if (!want) return;
        std::string why;
        if (!stage_start(c, why)) {
            if (g_want.fetch_sub(1) == 1) LOG("[appearance] colour page not opened: %s", why.c_str());
            return;
        }
        g_want = 0;
        if (!g_stage.spot) open_page_now(c);
        return;
    }
    if (!g_stage.on) return;
    const uint32_t play = call(c, kPlayFn);
    const bool ours = play == g_stage.play && call(c, kCameraFn) == g_stage.camera;
    // (this fork) the game started an event of its own (no event holds Link now): the page closes, the look put back,
    // and the camera and HUD are given back to the game
    if (ours && (ld8(play + kMode) || ld8(play + kOrderCount))) {
        LOG("[appearance] colour page closed: the game started an event (mode %u)", unsigned(ld8(play + kMode)));
        {
            std::lock_guard<std::mutex> pk(g_page_mu);
            g_page = page::Page{};
        }
        close_page(c, false, true);
        return;
    }
    if (!ours) {  // a stage change, a state load: the page goes
        {
            std::lock_guard<std::mutex> pk(g_page_mu);
            g_page = page::Page{};
        }
        close_page(c, false, false);
        return;
    }
    if (g_stage.spot) {
        const uint32_t link = ld32(play + kPlayer);
        if (!link) return;
        if (g_stage.phase == Stage::kWalk) {
            const bool done = walk_step(link);
            const float x = float(ldf32(link + kPos)), z = float(ldf32(link + kPos + 8));
            const float left = std::hypot(g_stage.target[0] - x, g_stage.target[2] - z);
            glide_pass();  // (build 19) the camera on its own clock
            if (done) {
                g_steer_x = 0, g_steer_y = 0;
                g_stage.phase = Stage::kTurn, g_stage.frames = 0;
                const float heading = float(int16_t(ld16(link + kAngleY))) * float(kPi) / 32768.0f;
                LOG("[appearance] Link at his spot: %.1f units from it, facing %.0f (wanted %.0f)", left, heading * 180 / kPi,
                    g_stage.facing * 180 / kPi);
            }
            place_glide(c);
            return;
        }
        if (g_stage.phase == Stage::kTurn) {  // (build 18) turned to his way where he stands, about 20 degrees a pass
            g_stage.frames++;
            g_steer_x = 0, g_steer_y = 0;
            glide_pass();
            const float heading = float(int16_t(ld16(link + kAngleY))) * float(kPi) / 32768.0f;
            const float off = wrap_pi(g_stage.facing - heading);
            if (std::fabs(off) < 0.03f || g_stage.frames > 12) {
                g_walking = false;
                g_stage.phase = Stage::kSettle, g_stage.frames = 0;
                LOG("[appearance] Link turned on his spot: facing %.0f (wanted %.0f), %.1f units from it", heading * 180 / kPi,
                    g_stage.facing * 180 / kPi,
                    std::hypot(g_stage.target[0] - float(ldf32(link + kPos)), g_stage.target[2] - float(ldf32(link + kPos + 8))));
            } else {
                const float next = heading + std::clamp(off, -0.35f, 0.35f);
                set_facing(link, int16_t(std::lround(wrap_pi(next) * 32768.0f / float(kPi))));
            }
            place_glide(c);
            return;
        }
        if (g_stage.phase == Stage::kSettle) {  // he stands while the camera finishes its glide
            g_stage.frames++;
            glide_pass();
            place_glide(c);
            if (g_stage.glide >= 1 && g_stage.frames >= 2) g_stage.phase = Stage::kPage, open_page_now(c), light_on(c, play, link);
            return;
        }
        light_tick();
        // the page: the right stick turns Link where he stands (right: his front toward the screen's right); the
        // camera holds the shot
        if (g_stage.turn_link) {
            const int16_t now = int16_t(ld16(link + kAngleY));
            if (g_stage.written != 0 || g_stage.undone != 0) {
                if (std::abs(int(int16_t(now - g_stage.written))) > 64) g_stage.undone++;
                else g_stage.undone = 0;
            }
            if (g_stage.undone >= 3) {
                g_stage.turn_link = false;
                LOG("[appearance] Link's facing is put back by the game (%d, written %d): the right stick turns the camera instead, "
                    "45 degrees each way", now, g_stage.written);
            } else {
                if (std::fabs(g_stage.turn) > 0) {
                    if (g_stage.written == 0 && g_stage.undone == 0) {
                        g_stage.link_yaw = float(now) * float(kPi) / 32768.0f;
                        LOG("[appearance] the right stick turns Link (from facing %.0f)", g_stage.link_yaw * 180 / kPi);
                    }
                    g_stage.link_yaw = wrap_pi(g_stage.link_yaw + g_stage.turn * 2.6f / 30.0f);  // a full turn in about 2.4 s
                }
                if (g_stage.written != 0 || std::fabs(g_stage.turn) > 0) {  // once turned, held there
                    const int16_t a = int16_t(std::lround(g_stage.link_yaw * 32768.0f / float(kPi)));
                    set_facing(link, a);
                    g_stage.written = a ? a : 1;
                }
                g_stage.orbit = 0;
                place_shot(c, link);
                return;
            }
        }
        // the camera turns around him instead (at most 45 degrees either way); let go, it eases back to the shot
        if (std::fabs(g_stage.turn) > 0) g_stage.orbit = std::clamp(g_stage.orbit + g_stage.turn * 2.6f / 30.0f, -kOrbitLimit, kOrbitLimit);
        else g_stage.orbit *= 0.82f;
        place_shot(c, link);
        return;
    }
    g_stage.orbit = std::fmod(g_stage.orbit + g_stage.turn * 2.6f / 30.0f, float(2 * kPi));  // a full turn in about 2.4 s
    place_camera(c);
}

void pad(input::PadState& p, Cpu* c) {
    if (g_walking.load(std::memory_order_relaxed)) {  // (Dec 7 2026) Link walking to the spot: the port steers
        p = input::PadState{};
        p.lx = g_steer_x.load(std::memory_order_relaxed), p.ly = g_steer_y.load(std::memory_order_relaxed);
        return;
    }
    if (!g_has_pad.load(std::memory_order_relaxed)) return swallow(p);
    g_reads_without_pad = 0;
    g_test_reads++;
    test_shot();
    static auto last = std::chrono::steady_clock::now();
    const auto now = std::chrono::steady_clock::now();
    const float dt = std::min(0.1f, std::chrono::duration<float>(now - last).count());
    last = now;
    Input in;
    in.buttons = p.buttons | test_buttons(), in.lx = p.lx, in.ly = p.ly, in.touch = p.touch, in.dt = dt;
    in.x = p.tx * 1280.0f, in.y = p.ty * 720.0f;
    page::Action act;
    std::vector<Command> cmds;
    std::vector<page::Outfit> outfits;
    Look look;
    {
        std::lock_guard<std::mutex> pk(g_page_mu);
        g_page.measure = g_look.font_ready() ? measure : nullptr;
        g_page.set_right_stick(p.rx);
        g_page.tick(dt);
        bool answered = false, answer_ok = false;
        std::string answer;
        {
            std::lock_guard nl(g_name_mu);
            if (g_name_ready) answered = true, answer_ok = g_name_ok, answer = g_name_text, g_name_ready = false;
        }
        act = answered ? g_page.named(answer_ok, answer) : g_page.input(in);
        look = g_page.look();
        cmds = g_page.draw();
        if (act.outfits_changed) outfits = g_page.outfits;
    }
    if (act.outfits_changed) save_outfits(outfits);
    if (act.ask_name) ask_name(act.name_initial);
    g_stage.turn = act.turn;
    if (trace() && (act.sound != Sound::None || act.closed))
        LOG("[appearance] page read %d: buttons %04X, row %d, %s%s", g_test_reads, unsigned(in.buttons), g_page.selected(), to_text(look).c_str(),
            act.closed ? (act.keep ? " (closed: kept)" : " (closed: put back)") : "");
    if (act.changed) store::preview(true, look);
    if (act.sound != Sound::None) sound(c, act.sound);
    if (act.closed) {
        g_swallow.store(p.buttons, std::memory_order_relaxed);  // the press that closed it stays ours until released
        g_close = act.keep ? 2 : 1, publish(c, {});
    }
    else publish(c, std::move(cmds));
    p = input::PadState{};  // the game gets an idle controller while the page is open
}

void mute(input::PadState& p) {
    if (g_walking.load(std::memory_order_relaxed)) {
        p = input::PadState{};
        return;
    }
    if (!g_has_pad.load(std::memory_order_relaxed)) return swallow(p);
    if (g_reads_without_pad.fetch_add(1, std::memory_order_relaxed) < 90) p = input::PadState{};
}

}  // namespace link_appearance
