// SPDX-License-Identifier: MPL-2.0
// Link's appearance: each save file's look, as cking.sav's story block has it and as it is now
// (link_appearance.h). Kept apart from the port's textures and page so the save tests link it alone.
#include <array>
#include <atomic>
#include <cstdlib>
#include <mutex>

#include "../runtime.h"
#include "link_appearance.h"
#include "story_block.h"

namespace link_appearance {
namespace {
std::mutex g_mu;
std::array<Look, 3> g_saved;         // each save file's look as cking.sav has it
std::array<Look, 3> g_live;          // ... and as it is now (changed since the last save)
std::array<bool, 3> g_fresh_seen{};  // a new game seen in that file (its saved look let go once)
std::atomic<int> g_file{-1};         // the save file played
bool g_preview_on = false;           // the colour page is open: its look is shown
Look g_preview;
// (Dec 21 2026) a custom Link model in use (store::use_model): its looks as their files have them and as they are now
store::ModelFiles g_files;
bool g_model_on = false;
std::array<Look, 3> g_model_saved, g_model_live;
std::array<bool, 3> g_model_fresh{};  // a new game seen in that file: its model looks go when that game is saved
std::array<bool, 3> g_model_clear{};
std::array<Look, 3>& live() { return g_model_on ? g_model_live : g_live; }
}  // namespace

void loaded(const uint8_t* payload) {
    std::lock_guard<std::mutex> lk(g_mu);
    for (size_t f = 0; f < 3; f++) {
        g_saved[f] = payload ? read_area(payload + f * story_block::kAreaSize) : Look{};
        g_live[f] = g_saved[f];
        g_fresh_seen[f] = false;
        g_model_live[f] = g_model_saved[f], g_model_fresh[f] = g_model_clear[f] = false;  // (a new game left unsaved)
        if (!g_saved[f].empty()) LOG("[appearance] save file %zu: %s", f + 1, to_text(g_saved[f]).c_str());
    }
    if (const char* env = getenv("WWHD_LINK_APPEARANCE")) {  // test aid: as if every file had it saved
        Look l;
        if (from_text(env, l)) {
            for (size_t f = 0; f < 3; f++) g_saved[f] = g_live[f] = l;
            LOG("[appearance] test look for every save file: %s", to_text(l).c_str());
        } else {
            LOG("[appearance] WWHD_LINK_APPEARANCE: not a look (\"hair=FFEF10,tunic=E52B36\")");
        }
    }
}

void written(uint8_t* areas) {
    std::lock_guard<std::mutex> lk(g_mu);
    // (Dec 21 2026) a new game saved over a file: the models' looks of the game before go (the one in use keeps what was
    // chosen in the new game)
    if (const int f = g_file.load(); f >= 0 && g_model_clear[size_t(f)]) {
        g_model_clear[size_t(f)] = false;
        if (g_files.clear) g_files.clear(f);
        g_model_saved[size_t(f)] = g_model_live[size_t(f)];
        if (g_model_on && g_files.save && !g_model_live[size_t(f)].empty()) g_files.save(f, g_model_live[size_t(f)]);
    }
    for (size_t f = 0; f < 3; f++) {
        if (!write_area(areas + f * story_block::kAreaSize, g_live[f])) {
            if (!g_live[f].empty()) LOG("[appearance] save file %zu: no room in the story block for Link's look", f + 1);
            continue;  // (an area of data this port did not write: left alone)
        }
        if (g_live[f] != g_saved[f])
            LOG("[appearance] save file %zu saved with %s", f + 1, g_live[f].empty() ? "Link's own colours" : to_text(g_live[f]).c_str());
        g_saved[f] = g_live[f];
    }
}

int current_file() { return g_file.load(); }

Look current() {
    std::lock_guard<std::mutex> lk(g_mu);
    const int f = g_file.load();
    return f >= 0 ? live()[size_t(f)] : Look{};
}

Look shown() {
    std::lock_guard<std::mutex> lk(g_mu);
    if (g_preview_on) return g_preview;
    const int f = g_file.load();
    return f >= 0 ? live()[size_t(f)] : Look{};
}

bool set_current(const Look& l, std::string& why) {
    std::lock_guard<std::mutex> lk(g_mu);
    const int f = g_file.load();
    if (f < 0) return why = "no save file is played", false;
    if (g_model_on) {  // (kept in its own file at once)
        if (g_model_live[size_t(f)] == l) return true;
        g_model_live[size_t(f)] = g_model_saved[size_t(f)] = l;
        if (g_files.save) g_files.save(f, l);
        return true;
    }
    if (g_live[size_t(f)] != l) LOG("[appearance] save file %d: %s (kept when the game saves)", f + 1, l.empty() ? "Link's own colours" : to_text(l).c_str());
    g_live[size_t(f)] = l;
    return true;
}

namespace store {
Look frame(int file, bool fresh_game) {
    std::lock_guard<std::mutex> lk(g_mu);
    g_file = file;
    // back on the title screen or in the file select for a second: a new game left unsaved cleared nothing
    static int away = 0;
    away = file >= 0 ? 0 : away + 1;
    if (away == 30)
        for (size_t f = 0; f < 3; f++)
            if (g_model_clear[f]) g_model_clear[f] = g_model_fresh[f] = false, g_model_live[f] = g_model_saved[f];
    if (file >= 0) {
        const size_t f = size_t(file);
        // a new game over a file whose look came from the save: Link's own colours (once; a look chosen in the
        // new game stays)
        if (fresh_game && !g_saved[f].empty() && g_live[f] == g_saved[f] && !g_fresh_seen[f]) {
            g_fresh_seen[f] = true;
            g_live[f] = Look{};
            LOG("[appearance] save file %d: a new game, Link's own colours", file + 1);
        } else if (!fresh_game) {
            g_fresh_seen[f] = false;
        }
        if (!fresh_game) g_model_fresh[f] = false;
        else if (!g_model_fresh[f]) g_model_fresh[f] = g_model_clear[f] = true, g_model_live[f] = Look{};
    }
    return g_preview_on ? g_preview : file >= 0 ? live()[size_t(file)] : Look{};
}

void preview(bool on, const Look& l) {
    std::lock_guard<std::mutex> lk(g_mu);
    g_preview_on = on;
    g_preview = on ? l : Look{};
}

void model_files(const ModelFiles& f) {
    std::lock_guard<std::mutex> lk(g_mu);
    g_files = f;
}

void use_model(const std::array<Look, 3>& looks) {
    std::lock_guard<std::mutex> lk(g_mu);
    g_model_on = true, g_model_saved = g_model_live = looks;
    for (size_t f = 0; f < 3; f++)
        if (g_model_clear[f]) g_model_live[f] = Look{};
}
}  // namespace store

}  // namespace link_appearance
