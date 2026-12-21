// SPDX-License-Identifier: MPL-2.0
// (this fork) What a mod stage needs before the game can use it (mod_stages_prepare.cpp).
#pragma once
#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "mod_stages_manifest.h"

namespace mod_stages::stage_prepare {
// the player's game files: the names of the game's stages, and whether a stage has a room
struct Game {
    const std::set<std::string>& stages;
    std::function<bool(const std::string& stage, unsigned room)> room;
};
bool prepare(const Game& game, const Stage& s, const std::string& name, const std::map<std::string, std::string>& names,
             const std::string& package_dir, const std::string& data_dir, const std::vector<std::string>& python, const std::string& tool,
             std::string& why, std::filesystem::path& dir);
bool run_builder(const std::string& game_dir, const std::vector<std::string>& python, const std::string& tool, const std::filesystem::path& dir,
                 const std::vector<std::string>& extra, mods::json::Value& result, std::string& why);
}  // namespace mod_stages::stage_prepare
