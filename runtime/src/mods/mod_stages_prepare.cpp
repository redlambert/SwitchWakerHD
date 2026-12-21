// SPDX-License-Identifier: MPL-2.0
// (this fork) A mod stage's checks, its recipe, its packed pictures and the stage builder's run (from upstream's
// mod_stages.cpp), apart from the game so that runtime/tools/mod_prepare.cpp uses the same code on the PC.
#include "mod_stages_prepare.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <span>

#include "../platform/host.h"
#include "guest_png.h"
#include "mod_stages_pictures.h"
#include "picture_packer.h"
#include "prebuilt_tools.h"

namespace mod_stages::stage_prepare {
namespace fs = std::filesystem;
using mods::json::Value;

static std::string read_file(const fs::path& p, size_t limit) {
    std::ifstream f(p, std::ios::binary);
    std::string s(limit + 1, '\0');
    f.read(s.data(), std::streamsize(s.size()));
    s.resize(size_t(f.gcount()));
    return s.size() > limit ? std::string() : s;
}
static bool write_file(const fs::path& p, const std::string& body) {
    const fs::path temp = p.string() + ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out.write(body.data(), std::streamsize(body.size()));
        if (!out) return false;
    }
    return host::replace_file(temp.string(), p.string());
}

// one stage's checks against the player's game files and its recipe in its stage cache folder `dir`; false with a reason
bool prepare(const Game& game, const Stage& s, const std::string& name, const std::map<std::string, std::string>& names, const std::string& package_dir,
             const std::string& data_dir, const std::vector<std::string>& python, const std::string& tool, std::string& why, fs::path& dir) {
    // what the player's game files must have: the template's archives, every kit room, the entrance and the
    // game rooms the exits and entries name (a missing archive stops the game)
    if (!game.stages.count(s.template_stage)) return why = "the game has no stage " + s.template_stage, false;
    for (const auto& r : s.rooms)
        if (!game.room(r.kit_stage.empty() ? s.template_stage : r.kit_stage, r.kit))
            return why = "the kit room " + (r.kit_stage.empty() ? s.template_stage : r.kit_stage) + " room " + std::to_string(r.kit) + " is not in the game", false;
    if (!game.room(s.entrance.stage, s.entrance.room))
        return why = "the entrance " + s.entrance.stage + " room " + std::to_string(s.entrance.room) + " is not in the game", false;
    for (const auto& r : s.rooms)
        for (const auto& e : r.exits)
            if (!e.to.own && !game.room(e.to.stage, e.to.room))
                return why = "exit " + e.id + " leads to " + e.to.stage + " room " + std::to_string(e.to.room) + ", which is not in the game", false;
    for (const auto& w : s.warps)
        if (!w.to.own && !game.room(w.to.stage, w.to.room))
            return why = "warp " + w.id + " leads to " + w.to.stage + " room " + std::to_string(w.to.room) + ", which is not in the game", false;
    for (const auto& e : s.entries)
        if (!game.room(e.stage, e.room)) return why = "entry " + e.id + " is in " + e.stage + " room " + std::to_string(e.room) + ", which is not in the game", false;
    if (python.empty() || tool.empty() || data_dir.empty()) return why = "the stage builder is unavailable", false;
    dir = fs::path(data_dir).parent_path() / ".mod-stages" / name;
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (ec || fs::is_symlink(dir) || fs::is_symlink(dir.parent_path())) return why = "the stage cache folder is unavailable", false;
    std::string ground_error;
    auto ground = [&](const std::string& path) {
        fs::path p = package_dir;
        for (const auto& part : fs::path(path)) {
            p /= part;
            if (fs::is_symlink(p)) ground_error = "the package file " + path + " uses a symlink";
        }
        if (!fs::is_regular_file(p)) ground_error = (path.size() > 4 && path.substr(path.size() - 4) == ".png" ? "the texture picture " : "the ground model ") + path + " is missing";
        return p.string();
    };
    const Value recipe_value = recipe(s, name, names, ground);
    if (!ground_error.empty()) return why = ground_error, false;
    const fs::path recipe_path = dir / "recipe.json";
    if (!write_file(recipe_path, mods::json::dump(recipe_value))) return why = "the stage recipe could not be written", false;
    return true;
}

// The pictures the builder misses (its answer's "pack") packed into the stage cache folder (picture_packer.h): a few
// tenths of a second each, kept until the stage no longer uses them. `progress`: the file the overlay's line reads, or empty.
static bool pack_pictures(const fs::path& dir, const Value& list, const std::string& progress, std::string& why) {
    std::error_code ec;
    const fs::path folder = dir / ".pictures";
    fs::create_directories(folder, ec);
    if (ec || fs::is_symlink(folder)) return why = "the folder for packed pictures is unavailable", false;
    const auto started = std::chrono::steady_clock::now();
    size_t done = 0, before = 0, after = 0;
    for (const auto& v : list.array) {
        const fs::path picture = fs::path(v.get("picture").string());
        const std::string file = v.get("file").string();
        if (file.empty() || file.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789.-") != std::string::npos || file.front() == '.')
            return why = "the stage builder asked for an unexpected picture", false;
        if (!progress.empty()) {
            Value p;
            p["picture"] = Value(double(++done));
            p["pictures"] = Value(double(list.array.size()));
            write_file(progress, mods::json::dump(p));
        }
        try {
            const std::string png = read_file(picture, guestmods::hud::kMaxRoomPictureFile);
            const auto pixels = guestmods::hud::decode_room_png(std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(png.data()), png.size()));
            const auto packed = picture_packer::pack(pixels.rgba, pixels.width, pixels.height, v.get("srgb").boolean);
            if (!packed.levels) return why = picture.filename().string() + " can't be packed: its size", false;
            const auto bytes = picture_packer::file(packed, picture_packer::loss(pixels.rgba, packed));
            if (!write_file(folder / file, std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size())))
                return why = "the packed " + picture.filename().string() + " could not be written", false;
            before += override_bytes(pixels.width, pixels.height), after += bytes.size();
        } catch (const std::exception& e) {
            return why = picture.filename().string() + " can't be packed: " + e.what(), false;
        }
    }
    fprintf(stderr, "[mod-stages] %zu pictures packed for %s in %.1f s: %.1f MiB instead of %.1f\n", list.array.size(), dir.filename().string().c_str(),
        std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count(), double(after) / 1048576, double(before) / 1048576);
    return true;
}

// the builder on the stage's recipe (prepare): its result line; false with a reason. `extra`: more of its options
// (--cached-only: the stage cache's result or {"ok": false, "stale": true}; --progress FILE)
bool run_builder(const std::string& game_dir, const std::vector<std::string>& python, const std::string& tool, const fs::path& dir, const std::vector<std::string>& extra,
                 Value& result, std::string& why) {
    auto command = python;
    command.insert(command.end(), {tool, "--game", game_dir, "--recipe", (dir / "recipe.json").string(), "--out", dir.string()});
    command.insert(command.end(), extra.begin(), extra.end());
    host::ProcessResult process;
    for (bool packed = false;; packed = true) {
        process = prebuilt_tools::run(command);
        const auto end = process.output.find_last_not_of("\r\n");
        result = Value();
        if (end != std::string::npos) {
            const auto line = process.output.rfind('\n', end);
            const auto begin = line == std::string::npos ? 0 : line + 1;
            try {
                result = mods::json::parse(process.output.substr(begin, end - begin + 1));
            } catch (...) {
            }
        }
        if (packed || result.get("pack").type != Value::Array) break;
        const auto progress = std::find(extra.begin(), extra.end(), "--progress");
        if (!pack_pictures(dir, result.get("pack"), progress == extra.end() ? std::string() : progress[1], why)) return false;
    }
    if (!process.error.empty() || result.get("ok").type != Value::Bool || process.code ||
        !(result.get("ok").boolean || (result.get("stale").type == Value::Bool && result.get("stale").boolean)))
        return why = "the stage builder failed: " + result.get("error").string(process.error.empty() ? "no result" : process.error), false;
    return true;
}

}  // namespace mod_stages::stage_prepare
