// SPDX-License-Identifier: MPL-2.0
// (Dec 7 2026, build 19) The Story Notebook page's own pictures and colours (story_notebook_skin.h). The same
// work the colour page does for its pictures (link_appearance_port.cpp, ui_skin.h), with the notebook's own
// folders: the card's ui-export/story-notebook for the export, the notebook's assets/ui (its edit folder) for the
// player's pictures and colors.json. Never shared with the colour page's.
#include "story_notebook_skin.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "../platform/host.h"
#include "../runtime.h"
#include "../screenshot.h"
#include "guest_builtin.h"
#include "guest_png.h"
#include "mod_json.h"
#include "story_notebook_page.h"
#include "story_notebook_style.h"
#include "ui_skin.h"

namespace story_notebook_skin {
namespace {

using guestmods::hud::Command;
namespace style = story_notebook::style;
namespace page = story_notebook;  // (the page's colours, story_notebook_page.h)

const std::string kPackage = "builtin:story-notebook";
constexpr float kScale = 1.5f;  // picture pixels per page unit, as the colour page's

std::string bare(const std::string& n) { return n.rfind("nb:", 0) == 0 ? n.substr(3) : n; }

// ---- the player's pictures (read once a session; null: none)
std::map<std::string, std::shared_ptr<guestmods::hud::Pixels>> g_files;
std::map<std::string, std::set<std::pair<int, int>>> g_sizes;  // the sizes each box was drawn at
std::shared_ptr<guestmods::hud::Pixels> file(const std::string& name) {
    auto it = g_files.find(name);
    if (it != g_files.end()) return it->second;
    std::shared_ptr<guestmods::hud::Pixels> px;
    std::span<const uint8_t> bytes;
    if (guestbuiltin::package_file(kPackage, "assets/ui/" + name, bytes)) {
        try {
            px = std::make_shared<guestmods::hud::Pixels>(guestmods::hud::decode_png(bytes));
            LOG("[notebook] your picture assets/ui/%s (%ux%u) is drawn instead of the game's", name.c_str(), px->width, px->height);
        } catch (const std::exception& e) {
            LOG("[notebook] assets/ui/%s is not used: %s", name.c_str(), e.what());
            px.reset();
        }
    }
    g_files[name] = px;
    return px;
}
// the player's picture for a box drawn at w x h picture pixels: the one of that size first; then (build 22) the
// player's sized picture of this box nearest that size, when within 12 % each way; then <name>.png; then any sized one.
// Alec (23:20): builds 19 to 21 exported some boxes during the page's opening animation (at 96.5 % of their size:
// tab_261x69 for a 270 x 72 tab), so the names he painted never matched the size the page asks for, and those boxes
// were not drawn at all (the cursor's sizes were never looked up either). The sizes come from g_sizes (every size a
// box was drawn at this session, its laid-out one and the animation's)
std::set<std::string> g_told_near;
std::shared_ptr<guestmods::hud::Pixels> for_box(const std::string& name, int w, int h) {
    if (auto p = file(ui_skin::file_name(name, w, h))) return p;
    std::shared_ptr<guestmods::hud::Pixels> best;
    std::pair<int, int> best_size{0, 0};
    float best_off = 1e9f;
    for (const auto& [fw, fh] : g_sizes[name]) {
        if (fw == w && fh == h) continue;
        const float off = std::fabs(std::log(float(fw) / float(w))) + std::fabs(std::log(float(fh) / float(h)));
        if (off >= best_off) continue;
        if (auto p = file(ui_skin::file_name(name, fw, fh))) best = p, best_off = off, best_size = {fw, fh};
    }
    const bool near = best && std::fabs(std::log(float(best_size.first) / float(w))) < 0.12f &&
                      std::fabs(std::log(float(best_size.second) / float(h))) < 0.12f;
    auto told = [&](const char* how) {
        const std::string key = name + ":" + std::to_string(w) + "x" + std::to_string(h);
        if (g_told_near.insert(key).second)
            LOG("[notebook] %s (%dx%d) has no picture of its size: your %s is drawn %s", name.c_str(), w, h,
                ui_skin::file_name(name, best_size.first, best_size.second).c_str(), how);
    };
    if (near) {
        told("stretched to it");
        return best;
    }
    if (auto p = file(name + ".png")) return p;
    if (best) told("stretched to it (more than 12 % off its size)");
    return best;
}
bool has(const std::string& box) {
    const std::string name = bare(box);
    if (file(name + ".png")) return true;
    for (const auto& [w, h] : g_sizes[name])
        if (file(ui_skin::file_name(name, w, h))) return true;
    return false;
}
// pictures scaled whole (faces and pictures with a shape of their own); the others stretched as nine pieces
bool whole(const std::string& name) { return name == "linkface" || name == "ship" || name == "pill" || name == "header" || name == "card"; }
// the notebook's own rule (story_notebook.cpp load_glyphs): the game's art at 75 %, its painted pieces at full size
float notebook_resolution(const std::string& n) {
    return n == "nb:window" || n == "nb:panel" || n == "nb:info" || n.rfind("nb:plate", 0) == 0 || n.rfind("nb:tab", 0) == 0 ? 0.75f : 1.0f;
}

// ---- colors.json: a colour the game draws text or lines in, swapped for the player's
struct ColorKey {
    const char* key;
    uint32_t game;  // the game's colour (RRGGBBAA, as story_notebook_page.h has it)
};
const ColorKey kColorKeys[] = {
    {"text", page::kInk},           {"text-soft", page::kInkSoft}, {"text-light", page::kInkLight},
    {"plate-text", page::kPlateInk}, {"new", page::kNew},           {"in-progress", page::kProgress},
    {"locked", page::kLocked},      {"stamp", page::kStamp},       {"ring-back", page::kRingBack},
    {"line", page::kRule},          {"white", page::kWhite},       {"paper", page::kSeal},
    {"shade", page::kShade},
};
std::map<uint32_t, uint32_t> g_swap;  // the game's RRGGBB -> the player's RRGGBBAA
uint32_t g_outline_light = 0x2C3A2E, g_outline_dark = 0xFFFFFF;  // (Dec 8 2026) the notebook's own text outlines
void read_colors() {
    static bool read = false;
    if (read) return;
    read = true;
    std::span<const uint8_t> bytes;
    if (!guestbuiltin::package_file(kPackage, "assets/ui/colors.json", bytes)) return;
    mods::json::Value v;
    try {
        v = mods::json::parse(std::string(bytes.begin(), bytes.end()));
    } catch (const std::exception& e) {
        LOG("[notebook] assets/ui/colors.json is not read: %s", e.what());
        return;
    }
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
            (key == "outline-light-text" ? g_outline_light : g_outline_dark) = rgb;
            continue;
        }
        if (!k || !ok) {
            LOG("[notebook] colors.json: \"%s\": \"%s\" is not used (a known name and RRGGBB or RRGGBBAA)", key.c_str(), value.string().c_str());
            continue;
        }
        const uint32_t n = uint32_t(strtoul(hex.c_str(), nullptr, 16));
        g_swap[k->game >> 8] = hex.size() == 6 ? (n << 8) | 0xFF : n;
    }
    LOG("[notebook] colors.json: %zu colour(s) of yours", g_swap.size());
}
// text, boxes, rings and lines drawn in a swapped colour (pictures keep theirs: their colour tints them); the
// command's own alpha (fades) is kept, times the player's alpha against the game's
void swap_colors(std::vector<Command>& cmds) {
    if (g_swap.empty()) return;
    for (Command& c : cmds) {
        if (c.kind == Command::Picture || c.kind == Command::ClipPush || c.kind == Command::ClipPop) continue;
        auto it = g_swap.find(c.rgba >> 8);
        if (it == g_swap.end()) continue;
        uint32_t game_a = 0xFF;
        for (const ColorKey& k : kColorKeys)
            if (k.game >> 8 == it->first) game_a = k.game & 0xFF;
        const uint32_t a = std::min<uint32_t>(255, (c.rgba & 0xFF) * (it->second & 0xFF) / std::max<uint32_t>(1, game_a));
        c.rgba = (it->second & 0xFFFFFF00u) | a;
    }
}

// ---- the export: the boxes of this view, written once a session (the cursor once a view: it pulses)
std::set<std::string> g_views, g_written;
void export_view(const game_look::Look& look, const std::vector<Command>& cmds, const std::string& view) {
    std::vector<ui_skin::Placed> placed;
    bool animating = false;
    for (const Command& c : cmds) {
        if (!style::marker(c)) continue;
        const std::string name = bare(style::box_name(c.text));
        const int pw = int(std::lround(c.w * kScale)), ph = int(std::lround(c.h * kScale));
        if (pw <= 0 || ph <= 0) continue;
        // (build 22) the size the box was laid out at (the opening animation scales only the picture): the size the
        // page asks the player's pictures for, so the one the export names them by
        int bw = 0, bh = 0;
        style::box_size(c.text, bw, bh);
        const int lw = bw > 0 ? int(std::lround(bw * kScale)) : pw, lh = bh > 0 ? int(std::lround(bh * kScale)) : ph;
        g_sizes[name].insert({pw, ph});
        g_sizes[name].insert({lw, lh});
        if (name != "cursor" && (lw != pw || lh != ph)) animating = true;
        placed.push_back({name, c.x, c.y, c.w, c.h, lw, lh});
    }
    // (build 22) not exported while the page is still opening (its boxes drawn smaller than laid out): the next
    // frame's are
    if (placed.empty() || animating || g_views.count(view) || !look.art_ok) return;
    g_views.insert(view);
    // composed and written on a thread of its own, only the pictures not on the card yet (the page opens without a pause)
    const std::string dir = host::config_dir() + "/ui-export/story-notebook";
    std::vector<ui_skin::Placed> jobs;
    bool cursor = false;
    std::error_code ec;
    for (const ui_skin::Placed& b : placed) {
        if (b.name == "cursor" && cursor) continue;
        cursor |= b.name == "cursor";
        const std::string f = ui_skin::file_name(b.name, b.pw, b.ph);
        if (g_written.count(f)) continue;
        g_written.insert(f);
        if (std::filesystem::exists(dir + "/" + f, ec)) continue;
        jobs.push_back(b);
    }
    auto art = std::make_shared<const style::Art>(look.art);
    std::thread([jobs, placed, view, dir, art] {
        std::error_code ec2;
        std::filesystem::create_directories(dir, ec2);
        unsigned written = 0, none = 0;
        for (const ui_skin::Placed& b : jobs) {
            std::shared_ptr<guestmods::hud::Image> img;
            if (b.name == "cursor") {
                Command m;
                m.kind = Command::Picture, m.text = "nb:cursor@" + std::to_string(int(b.w)) + "x" + std::to_string(int(b.h));
                m.x = b.x, m.y = b.y, m.w = b.w, m.h = b.h, m.rgba = 0xFFFFFFFF;
                std::vector<Command> shapes;
                style::shapes(m, shapes);
                img = ui_skin::paint_rects(shapes, b.x, b.y, kScale, b.pw, b.ph);
            } else {
                img = style::compose(*art, "nb:" + b.name, b.pw, b.ph);
            }
            if (!img) {
                none++;  // (no art of the game's for it: drawn as shapes, nothing to export)
                continue;
            }
            std::vector<uint8_t> png;
            if (!screenshot::encode_png_rgba(img->width, img->height, img->rgba.data(), png)) continue;
            std::ofstream f(dir + "/" + ui_skin::file_name(b.name, b.pw, b.ph), std::ios::binary);
            f.write(reinterpret_cast<const char*>(png.data()), std::streamsize(png.size()));
            written += f.good();
        }
        std::ofstream(dir + "/layout-" + view + ".json") << ui_skin::layout_json(view, placed);
        LOG("[notebook] the %s view's pictures: %u new ones written to ui-export/story-notebook (and layout-%s.json)%s", view.c_str(), written,
            view.c_str(), none ? (", " + std::to_string(none) + " box(es) without art of the game's left out").c_str() : "");
    }).detach();
}

void install(game_look::Look& look) {
    static bool done = false;
    if (done) return;
    done = true;
    auto base = look.box_resolution;
    look.box_resolution = [base](const std::string& n) { return has(n) ? kScale : base ? base(n) : notebook_resolution(n); };
    look.has_custom = has;
    look.custom = [](const std::string& box, int w, int h) -> std::shared_ptr<guestmods::hud::Image> {
        const std::string name = bare(box);
        const auto p = for_box(name, w, h);
        if (!p || !p->width) return nullptr;
        if (whole(name)) return ui_skin::scaled(p->rgba.data(), int(p->width), int(p->height), w, h);
        return ui_skin::nine_slice(p->rgba.data(), int(p->width), int(p->height), w, h);
    };
    LOG("[notebook] the page's pictures: exported to ui-export/story-notebook; yours from the notebook's assets/ui");
}

void run(game_look::Look& look, std::vector<Command>& cmds, const char* view) {
    install(look);
    read_colors();
    // (Dec 8 2026) the notebook's own outlines each frame (the colour page sets its own when it opens)
    story_notebook::font::g_outline_light_text.store(g_outline_light, std::memory_order_relaxed);
    story_notebook::font::g_outline_dark_text.store(g_outline_dark, std::memory_order_relaxed);
    export_view(look, cmds, view);
    swap_colors(cmds);
}

struct Set {
    Set() { hook = run; }
} g_set;

}  // namespace
}  // namespace story_notebook_skin
