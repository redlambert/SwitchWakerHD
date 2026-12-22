// SPDX-License-Identifier: MPL-2.0
// (Dec 5 2026) Pictures of a page's boxes the player can replace with their own (the colour page's "skin"). Pure
// code (link_appearance_test covers it): the pictures as PNGs are read and written by the driver
// (link_appearance_port.cpp).
//
//   - export: every box the page draws (window, panel, plate, plate-on, tab, tab-on, cursor) is written once a
//     session as <name>_<w>x<h>.png at the size it is drawn, plus layout.json (where each box sits on the page), so
//     they can be painted over;
//   - override: a PNG named <name>.png (or <name>_<w>x<h>.png for one size) in the mod's assets/ui is drawn instead
//     of the game's piece. A picture of another size is stretched as nine pieces: its corners keep their size (a
//     third of its smaller side each way, less when the box is smaller), its edges stretch along, its middle both ways.
//
// The cursor has no picture of the game's: its brackets are drawn as shapes (story_notebook_style.h), so its export
// is those shapes painted into a picture (paint_rects).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "guest_hud.h"

namespace ui_skin {

using guestmods::hud::Command;
using guestmods::hud::Image;

// the boxes the page may draw (their names without "nb:")
inline const std::vector<std::string>& names() {
    // (Dec 6 2026) the mixer's bars, and (later that day) the colour name's plate, the plate behind an outfit's colour
    // circles, the line between rows and the mixer's preview circle: drawn only when the player has their pictures,
    // never exported (player_only)
    static const std::vector<std::string> n = {"window", "panel",     "plate",     "plate-on",   "tab",     "tab-on",
                                               "cursor",
                                               // (Dec 10 2026) the mixer's Hue / Saturation / Brightness bars (the
                                               // saturation one tinted with the colour mixed) and the knob on them
                                               "bar-hue", "bar-saturation", "bar-brightness", "bar-knob",
                                               "color-label", "color-label-on", "outfit-colors", "outfit-colors-on",
                                               "row-line", "swatch-shape", "swatch-frame", "arrow", "scroll-arrow",
                                               "chip", "plus", "button", "shoulder",
                                               "arrow-left", "scroll-arrow-up", "scroll-arrow-down", "shoulder-left",
                                               // (Dec 9 2026, Custom Looks) each tab's own banner when it is the one
                                               // shown (and when not: drawn only if you have a picture for it), the
                                               // value box (tinted with the area's colour) and a frame over it, and
                                               // the right stick of the Rotate line
                                               "tab-colors-on", "tab-outfits-on", "tab-colors", "tab-outfits",
                                               "hex-box", "hex-frame", "stick",
                                               // (Dec 9 2026) the cursor's four brackets, cut from cursor.png
                                               "cursor-tl", "cursor-tr", "cursor-bl", "cursor-br",
                                               // (Dec 14 2026) the colour popup: the window darkened under it, its
                                               // panel opening below or above the row, its hex badge and frame
                                               "darkness-overlay", "hex-panel-popup", "hex-panel-above-popup",
                                               "hex-box-popup", "hex-frame-popup",
                                               // (Dec 20 2026) the overhaul: the Now Editing banner, and the plate of a
                                               // button with nothing to do (Reset with no change)
                                               "now-editing", "plate-disabled",
                                               // (Dec 20 2026) the colour popup's three bar tracks (his, drawn as they
                                               // are; the game draws the fill in them)
                                               "bar-track-hue", "bar-track-sat", "bar-track-bright",
                                               // (Dec 20 2026) the Outfits tab: the worn row's strip, the options panel
                                               "worn-row", "options-panel",
                                               // (Dec 21 2026) the exit popup's two buttons (on options-panel)
                                               "exit-plate", "exit-plate-on"};
    return n;
}
inline bool skinnable(const std::string& name) {
    for (const auto& n : names())
        if (n == name) return true;
    return false;
}
// (Dec 6 2026) a box drawn as another one's picture turned round (the HUD refuses flipped texture coordinates: a
// refused picture drops the whole page): its source picture's name, and whether it is mirrored left-right (else
// upside down). Not one of them: the name itself
inline std::string flip_source(const std::string& name, bool* left_right = nullptr) {
    if (left_right) *left_right = true;
    if (name == "arrow-left") return "arrow";
    if (name == "shoulder-left") return "shoulder";
    if (name == "scroll-arrow-up" || name == "scroll-arrow-down") return "scroll-arrow";
    return name;
}
// (Dec 21 2026) the list's scroll arrows: his scroll-arrow picture points right, like the arrow next to it; the box
// under the list has it turned a quarter to point down, the one over it to point up. 0: not one of them
inline int quarter_turn(const std::string& name) { return name == "scroll-arrow-down" ? 1 : name == "scroll-arrow-up" ? -1 : 0; }
inline bool flipped(const std::string& name) { return flip_source(name) != name; }
// (Dec 14 2026) the colour popup's pictures (drawn at their own size)
inline bool popup(const std::string& n) {
    return n == "darkness-overlay" || n == "hex-panel-popup" || n == "hex-panel-above-popup" || n == "hex-box-popup" || n == "hex-frame-popup";
}
// (Dec 6 2026) pictures scaled whole to the size drawn (round or pointed shapes: nine pieces would bend them)
inline bool whole(const std::string& name) {
    const std::string n = flip_source(name);
    return n == "arrow" || n == "scroll-arrow" || n == "chip" || n == "plus" || n == "button" || n == "shoulder" || n == "stick" || n.rfind("cursor-", 0) == 0 ||
           n.rfind("swatch-", 0) == 0 || n.rfind("tab-colors", 0) == 0 || n.rfind("tab-outfits", 0) == 0 || n == "now-editing" ||
           n == "bar-hue" || n == "bar-saturation" || n == "bar-brightness" || n == "bar-knob" || n.rfind("bar-track-", 0) == 0 || n == "worn-row" || n == "options-panel" ||
           n == "exit-plate" || n == "exit-plate-on" ||
           popup(n);
}
// a picture (straight RGBA) turned round: mirrored left-right, or upside down
inline std::vector<uint8_t> flip(const uint8_t* src, int w, int h, bool left_right) {
    std::vector<uint8_t> out(size_t(w) * h * 4);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const int sx = left_right ? w - 1 - x : x, sy = left_right ? y : h - 1 - y;
            std::copy_n(src + (size_t(sy) * w + sx) * 4, 4, &out[(size_t(y) * w + x) * 4]);
        }
    return out;
}
// a picture turned a quarter: clockwise (right becomes down) or the other way (right becomes up); h x w pixels
inline std::vector<uint8_t> turn(const uint8_t* src, int w, int h, bool clockwise) {
    std::vector<uint8_t> out(size_t(w) * h * 4);
    for (int y = 0; y < w; y++)
        for (int x = 0; x < h; x++) {
            const int sx = clockwise ? y : w - 1 - y, sy = clockwise ? h - 1 - x : x;
            std::copy_n(src + (size_t(sy) * w + sx) * 4, 4, &out[(size_t(y) * h + x) * 4]);
        }
    return out;
}
// (Dec 6 2026) the player's own pictures only: nothing of the game's to export
inline bool player_only(const std::string& name) {
    return name.rfind("bar-", 0) == 0 || name.rfind("color-label", 0) == 0 || name.rfind("outfit-colors", 0) == 0 ||
           name.rfind("tab-colors", 0) == 0 || name.rfind("tab-outfits", 0) == 0 || name.rfind("hex-", 0) == 0 ||
           name.rfind("cursor-", 0) == 0 ||
           name == "row-line" || name.rfind("swatch-", 0) == 0 || whole(name) ||
           name == "now-editing" || name == "plate-disabled";
}
// the file name of a box's picture at one size
inline std::string file_name(const std::string& name, int w, int h) {
    return name + "_" + std::to_string(w) + "x" + std::to_string(h) + ".png";
}

// a picture (straight RGBA, `sw` x `sh`) stretched to w x h as nine pieces: corners of `c` pixels each way keep
// their size (fewer when w or h is under twice that), edges stretch along, the middle both ways; nearest sampling
// at the same size, bilinear otherwise
inline std::shared_ptr<Image> nine_slice(const uint8_t* src, int sw, int sh, int w, int h) {
    auto out = std::make_shared<Image>();
    w = std::clamp(w, 1, 4096), h = std::clamp(h, 1, 4096);
    out->width = uint32_t(w), out->height = uint32_t(h);
    out->rgba.assign(size_t(w) * h * 4, 0);
    if (!src || sw <= 0 || sh <= 0) return out;
    if (sw == w && sh == h) {
        std::copy(src, src + size_t(w) * h * 4, out->rgba.begin());
        return out;
    }
    const int c = std::max(1, std::min(sw, sh) / 3);
    const int cx = std::min(c, w / 2), cy = std::min(c, h / 2);
    // where a target coordinate falls in the source, one axis
    auto map = [&](int t, int tn, int sn, int edge) -> float {
        const float tc = float(t) + 0.5f;
        if (tc < edge) return tc * float(c) / float(edge);                                   // the first corner
        if (tc >= tn - edge) return float(sn) - (float(tn) - tc) * float(c) / float(edge);   // the last corner
        const float mid_t = float(tn - 2 * edge), mid_s = float(sn - 2 * c);
        return float(c) + (tc - edge) * (mid_s > 0 ? mid_s : 0.0f) / (mid_t > 0 ? mid_t : 1.0f);
    };
    for (int y = 0; y < h; y++) {
        const float v = std::clamp(map(y, h, sh, cy) - 0.5f, 0.0f, float(sh - 1));
        const int y0 = int(v), y1 = std::min(y0 + 1, sh - 1);
        const float fy = v - float(y0);
        for (int x = 0; x < w; x++) {
            const float u = std::clamp(map(x, w, sw, cx) - 0.5f, 0.0f, float(sw - 1));
            const int x0 = int(u), x1 = std::min(x0 + 1, sw - 1);
            const float fx = u - float(x0);
            // premultiplied while mixing, so a transparent texel's colour doesn't bleed
            float acc[4] = {0, 0, 0, 0};
            const int xs[2] = {x0, x1}, ys[2] = {y0, y1};
            const float wx[2] = {1 - fx, fx}, wy[2] = {1 - fy, fy};
            for (int j = 0; j < 2; j++)
                for (int i = 0; i < 2; i++) {
                    const uint8_t* p = src + (size_t(ys[j]) * sw + xs[i]) * 4;
                    const float k = wx[i] * wy[j], a = p[3] / 255.0f;
                    acc[0] += p[0] * a * k, acc[1] += p[1] * a * k, acc[2] += p[2] * a * k, acc[3] += a * k;
                }
            uint8_t* d = &out->rgba[(size_t(y) * w + x) * 4];
            if (acc[3] > 0) {
                for (int i = 0; i < 3; i++) d[i] = uint8_t(std::clamp(acc[i] / acc[3] + 0.5f, 0.0f, 255.0f));
            }
            d[3] = uint8_t(std::clamp(acc[3] * 255.0f + 0.5f, 0.0f, 255.0f));
        }
    }
    return out;
}

// a picture (straight RGBA) scaled whole to w x h: bilinear, premultiplied while mixing
inline std::shared_ptr<Image> scaled(const uint8_t* src, int sw, int sh, int w, int h) {
    auto out = std::make_shared<Image>();
    w = std::clamp(w, 1, 4096), h = std::clamp(h, 1, 4096);
    out->width = uint32_t(w), out->height = uint32_t(h);
    out->rgba.assign(size_t(w) * h * 4, 0);
    if (!src || sw <= 0 || sh <= 0) return out;
    for (int y = 0; y < h; y++) {
        const float v = std::clamp((float(y) + 0.5f) * float(sh) / float(h) - 0.5f, 0.0f, float(sh - 1));
        const int y0 = int(v), y1 = std::min(y0 + 1, sh - 1);
        const float fy = v - float(y0);
        for (int x = 0; x < w; x++) {
            const float u = std::clamp((float(x) + 0.5f) * float(sw) / float(w) - 0.5f, 0.0f, float(sw - 1));
            const int x0 = int(u), x1 = std::min(x0 + 1, sw - 1);
            const float fx = u - float(x0);
            float acc[4] = {0, 0, 0, 0};
            const int xs[2] = {x0, x1}, ys[2] = {y0, y1};
            const float wx[2] = {1 - fx, fx}, wy[2] = {1 - fy, fy};
            for (int j = 0; j < 2; j++)
                for (int i = 0; i < 2; i++) {
                    const uint8_t* p = src + (size_t(ys[j]) * sw + xs[i]) * 4;
                    const float k = wx[i] * wy[j], a = p[3] / 255.0f;
                    acc[0] += p[0] * a * k, acc[1] += p[1] * a * k, acc[2] += p[2] * a * k, acc[3] += a * k;
                }
            uint8_t* d = &out->rgba[(size_t(y) * w + x) * 4];
            if (acc[3] > 0)
                for (int i = 0; i < 3; i++) d[i] = uint8_t(std::clamp(acc[i] / acc[3] + 0.5f, 0.0f, 255.0f));
            d[3] = uint8_t(std::clamp(acc[3] * 255.0f + 0.5f, 0.0f, 255.0f));
        }
    }
    return out;
}

// shapes (Rect commands, as story_notebook_style.h draws a box without art) painted into a w x h picture whose top
// left is the page point (x, y), `scale` picture pixels per page unit
inline std::shared_ptr<Image> paint_rects(const std::vector<Command>& shapes, float x, float y, float scale, int w, int h) {
    auto out = std::make_shared<Image>();
    w = std::clamp(w, 1, 4096), h = std::clamp(h, 1, 4096);
    out->width = uint32_t(w), out->height = uint32_t(h);
    out->rgba.assign(size_t(w) * h * 4, 0);
    for (const Command& c : shapes) {
        if (c.kind != Command::Rect) continue;
        const int x0 = std::max(0, int(std::lround((c.x - x) * scale))), y0 = std::max(0, int(std::lround((c.y - y) * scale)));
        const int x1 = std::min(w, int(std::lround((c.x + c.w - x) * scale))), y1 = std::min(h, int(std::lround((c.y + c.h - y) * scale)));
        const float sa = (c.rgba & 0xFF) / 255.0f;
        const float col[3] = {float(c.rgba >> 24 & 0xFF), float(c.rgba >> 16 & 0xFF), float(c.rgba >> 8 & 0xFF)};
        for (int py = y0; py < y1; py++)
            for (int px = x0; px < x1; px++) {
                uint8_t* d = &out->rgba[(size_t(py) * w + px) * 4];
                const float da = d[3] / 255.0f, oa = sa + da * (1 - sa);
                if (oa <= 0) continue;
                for (int i = 0; i < 3; i++) d[i] = uint8_t(std::clamp((col[i] * sa + d[i] * da * (1 - sa)) / oa + 0.5f, 0.0f, 255.0f));
                d[3] = uint8_t(std::clamp(oa * 255.0f + 0.5f, 0.0f, 255.0f));
            }
    }
    return out;
}

// layout.json: the page's boxes with where they are (page units, 1280 x 720) and the size their picture has
struct Placed {
    std::string name;
    float x = 0, y = 0, w = 0, h = 0;
    int pw = 0, ph = 0;
};
inline std::string layout_json(const std::string& view, const std::vector<Placed>& boxes) {
    std::string s = "{\n  \"view\": \"" + view + "\",\n  \"page\": {\"width\": 1280, \"height\": 720},\n  \"boxes\": [\n";
    char line[256];
    for (size_t i = 0; i < boxes.size(); i++) {
        const Placed& b = boxes[i];
        std::snprintf(line, sizeof line, "    {\"name\": \"%s\", \"x\": %.1f, \"y\": %.1f, \"w\": %.1f, \"h\": %.1f, \"file\": \"%s\"}%s\n", b.name.c_str(),
                      double(b.x), double(b.y), double(b.w), double(b.h), file_name(b.name, b.pw, b.ph).c_str(), i + 1 < boxes.size() ? "," : "");
        s += line;
    }
    return s + "  ]\n}\n";
}

}  // namespace ui_skin
