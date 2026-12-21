// SPDX-License-Identifier: MPL-2.0
// (this fork) Prepares a mod's models, character clips and stages on the PC for the Switch, which has no Python to make them
// when the game starts. It runs the game's own code (actor_model_cache, mod_stages_prepare) with the real tools and keeps
// each tool's answer beside what it made; the Switch reads those answers (runtime/src/mods/prebuilt_tools.h).
// tools/switch/mod_prepare.py compiles and runs it.
//
// usage: mod_prepare MOD_ID PACKAGE_DIR DATA_DIR GAME_DIR TOOLS_DIR PYTHON [PYTHON_ARGUMENT ...]
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

#include "editor/stage_files.h"
#include "mods/actor_model_cache.h"
#include "mods/game_archive_copies.h"
#include "mods/mod_json.h"
#include "mods/mod_stages_prepare.h"
#include "mods/prebuilt_tools.h"
#include "mods/story_manifest.h"

namespace fs = std::filesystem;
using mods::json::Value;

// mod_archive.cpp's (the rest of that file reads .zip packages and needs zlib)
namespace mods::archive {
bool relative_path(const std::string& name) {
    if (name.empty() || name.size() > 512 || name.find('\\') != std::string::npos || name.find(':') != std::string::npos ||
        name.find('\0') != std::string::npos)
        return false;
    const fs::path p(name);
    if (p.is_absolute()) return false;
    for (const auto& part : p)
        if (part == ".." || part == "." || part.empty()) return false;
    return true;
}
}  // namespace mods::archive

namespace {
std::string g_mod, g_package, g_data, g_game;
fs::path g_tools;
std::vector<std::string> g_python;
unsigned g_failed = 0, g_made = 0;

std::string last_line(const std::string& text) {
    const auto end = text.find_last_not_of("\r\n");
    if (end == std::string::npos) return {};
    const auto start = text.rfind('\n', end);
    const auto begin = start == std::string::npos ? 0 : start + 1;
    return text.substr(begin, end - begin + 1);
}
void keep_answer(const fs::path& out, const std::string& line) {
    std::ofstream f(prebuilt_tools::answer(out), std::ios::binary | std::ios::trunc);
    f << line << '\n';
    if (!f) throw std::runtime_error("the answer for " + out.string() + " could not be written");
}
template <class Work>
void item(const std::string& what, Work&& work) {
    const auto start = std::chrono::steady_clock::now();
    try {
        work();
        g_made++;
        std::printf("  %s: ready (%.1f s)\n", what.c_str(), std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
    } catch (const std::exception& e) {
        g_failed++;
        std::printf("  %s: FAILED: %s\n", what.c_str(), e.what());
    }
    std::fflush(stdout);
}

// as guest_mods.cpp load_world: the models something places, with what they are used for
void models(const Value& manifest) {
    std::string why;
    std::vector<story_notebook::ManifestActor> actors;
    std::vector<story_notebook::ManifestModel> list;
    std::vector<story_notebook::ManifestItem> items;
    if (!story_notebook::parse_actors(manifest, actors, why) || !story_notebook::parse_models(manifest, list, why) ||
        !story_notebook::parse_items(manifest, items, why))
        throw std::runtime_error("the manifest: " + why);
    for (const auto& model : list) {
        if (model.kind == "kit") continue;  // tools/switch/kit_models.py makes those
        if (model.kind == "game_clips") {
            item("clips " + model.id, [&] {
                const std::string name = game_archive_copies::copy_name(model.game_archive);
                if (name.empty()) throw std::runtime_error("the archive name " + model.game_archive + " is too long for its copy");
                const auto out = fs::path(g_data) / "game_copies" / (name + ".szs");
                fs::create_directories(out.parent_path());
                auto command = g_python;
                command.insert(command.end(), {(g_tools / "game_clips.py").string(), "--game", g_game, "--archive", model.game_archive, "--glb",
                                               (fs::path(g_package) / model.source).string(), "--out", out.string()});
                if (!model.game_model.empty()) command.insert(command.end(), {"--game-model", model.game_model});
                const auto process = host::run_process(command);
                const std::string line = last_line(process.output);
                if (!process.error.empty() || process.code) throw std::runtime_error(process.error.empty() ? line : process.error);
                mods::json::parse(line);
                keep_answer(out, line);
            });
            continue;
        }
        const auto any = [&](auto&& test) { return std::any_of(actors.begin(), actors.end(), test); };
        const bool placed = any([&](const auto& a) { return a.kind == "mod" && a.model == model.id; });
        const bool held = std::any_of(items.begin(), items.end(), [&](const auto& i) { return i.held_model == model.id; });
        const bool collision = any([&](const auto& a) { return a.collision_mesh == model.id; });
        const bool shoreline = any([&](const auto& a) { return a.shoreline.model == model.id; });
        const bool distant = any([&](const auto& a) { return a.distant.model == model.id; });
        if (!placed && !held && !collision && !shoreline && !distant) continue;
        std::string material;
        for (const auto& a : actors)
            if (a.shoreline.model == model.id) {
                material = a.shoreline.material;
                break;
            }
        item("model " + model.id, [&] {
            const auto tool = g_tools / (model.kind == "skinned" ? "skinned_actor_model.py" : "actor_model.py");
            // (actor_model_cache::prepare keeps the converter's answer: WWHD_MOD_PREPARE, actor_model_cache.cpp)
            actor_model_cache::prepare(g_mod, model, g_package, g_data, g_python, tool.string(), g_game, collision, shoreline, material);
        });
    }
}

// as mod_stages.cpp declare_stages
void stages(const Value& manifest) {
    std::vector<mod_stages::Stage> list;
    std::string why;
    if (!mod_stages::parse(manifest, list, why)) throw std::runtime_error("the stages: " + why);
    if (list.empty()) return;
    std::set<std::string> names_in_game;
    const auto game_rooms = editor::game_stage_rooms(g_game);
    for (const auto& [stage, rooms] : game_rooms) names_in_game.insert(stage);
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(fs::path(g_game) / "content" / "Common" / "Stage", ec)) {
        const std::string f = e.path().filename().string();
        const size_t at = f.find('_');
        if (at != std::string::npos && at > 0) names_in_game.insert(f.substr(0, at));
    }
    const auto room = [&](const std::string& stage, unsigned number) {
        for (const auto& [s, rooms] : game_rooms)
            if (s == stage) return std::find(rooms.begin(), rooms.end(), int(number)) != rooms.end();
        return false;
    };
    std::map<std::string, std::string> names;
    for (const auto& s : list) {
        const std::string name = mod_stages::allocate_name(g_mod, s.id, [&](const std::string& n) {
            return names_in_game.count(n) != 0 || std::any_of(names.begin(), names.end(), [&](const auto& o) { return o.second == n; });
        });
        if (name.empty()) throw std::runtime_error("no free stage name");
        names[s.id] = name;
    }
    for (const auto& s : list)
        item("level " + s.id, [&] {
            fs::path dir;
            Value result;
            std::string reason;
            const auto tool = (g_tools / "stage_builder.py").string();
            if (!mod_stages::stage_prepare::prepare({names_in_game, room}, s, names.at(s.id), names, g_package, g_data, g_python, tool, reason, dir) ||
                !mod_stages::stage_prepare::run_builder(g_game, g_python, tool, dir, {}, result, reason))
                throw std::runtime_error(reason);
            if (!result.get("ok").boolean) throw std::runtime_error("the stage builder gave no stage");
            keep_answer(dir, mods::json::dump(result));
        });
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 7) {
        std::fprintf(stderr, "usage: mod_prepare MOD_ID PACKAGE_DIR DATA_DIR GAME_DIR TOOLS_DIR PYTHON [ARGUMENT ...]\n");
        return 2;
    }
    g_mod = argv[1], g_package = argv[2], g_data = argv[3], g_game = argv[4], g_tools = argv[5];
    g_python.assign(argv + 6, argv + argc);
    try {
        std::ifstream f(fs::path(g_package) / "manifest.json", std::ios::binary);
        const Value manifest = mods::json::parse(std::string(std::istreambuf_iterator<char>(f), {}));
        fs::create_directories(g_data);
        models(manifest);
        stages(manifest);
    } catch (const std::exception& e) {
        std::printf("  FAILED: %s\n", e.what());
        return 1;
    }
    std::printf("  %u ready, %u failed\n", g_made, g_failed);
    return g_failed ? 1 : 0;
}
