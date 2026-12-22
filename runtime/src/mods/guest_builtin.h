// SwitchWakerHD (this fork): guest mods built into the NRO (docs/guest-mods-switch-plan.md). Their modules are
// compiled in (tools/switch/guest_mods.py, build/guest-mods/registry.c, WWHD_GUEST_BUILTIN); guest_mods.cpp
// loads them at the start through load(), the same installation as a module the mod manager built.
#pragma once
#include <cstdint>
#include <functional>
#include <mutex>
#include <span>
#include <string>
#include <vector>
#include "mod_json.h"
#include "wwhd_guest_abi.h"

namespace mods::packages { struct GuestPackage; }
namespace guestbuiltin {
struct Region { uint32_t start = 0, size = 0; };
// the guest memory of every built-in mod (module and heap), for the Switch's guest memory window; empty without mods
Region memory();
// loads each built-in mod with `install` (guest_mods.cpp load_one); a mod that fails is logged and left out
using Install = std::function<bool(const mods::packages::GuestPackage&, uint32_t base, uint32_t reserved,
                                   WWHDGuestInitV1 init, std::string& error)>;
void load(const Install& install);
// a module's hooks are all on functions with the mods' check (WWHD_RECOMP_MOD_HOOKS_ONLY: only the listed ones)
bool hooks_checked(const WWHDGuestModuleV1& m, std::string& error);
// (this fork) whether the game function at `addr` has the mods' check: always true with --mod-hooks code (every
// function) and with code that has no mod hooks at all (the port's own hooks then never run on the Switch anyway)
bool function_checked(uint32_t addr);

// The built-in mods as the Mods tab shows them (overlay/guest_builtin_ui.cpp): each one's options from its
// manifest (built into the NRO) with the values of mods/<id>-options.json, which load() reads at the start.
// The mods read their options once, so a change applies at the next start.
struct Option {
    std::string id, name, type, description;  // type: number, bool, enum or string (the manifest's)
    double minimum = 0, maximum = 1, step = 0;
    std::vector<std::string> choices;
    mods::json::Value value;
    bool live = false;       // (Dec 21 2026) the manifest's "live": the running mod follows a change at once
    bool hidden = false;     // the manifest's "menu": false
    std::string section;     // the manifest's
};
struct Mod {
    std::string id, name, version, description;
    std::string status;   // "" running or switched off, else why not (load()'s error)
    std::vector<Option> options;
    bool changed = false; // an option was saved since the start
    // (#121) switched on or off (mods/<id>-options.json); loaded: running in this session. A change applies at the
    // next start.
    bool enabled = true, loaded = false;
};
std::vector<Mod>& list();  // read on the first call; its entries never move. Hold list_mutex() while using them
// (Dec 21 2026) the Minus menu draws the list on one thread, the item menu's settings page reads it on the game's
std::recursive_mutex& list_mutex();
// told of every option set (guest_mods.cpp: a live one reaches the running mod)
void set_option_observer(std::function<void(const std::string& id, const std::string& option, const mods::json::Value& value)> fn);
// sets an option of a list() mod; save: also writes mods/<id>-options.json (a slider saves when it is let go)
bool set_option(Mod& mod, Option& option, const mods::json::Value& value, bool save, std::string& error);
// switches a list() mod on or off for the next start (mods/<id>-options.json)
bool set_enabled(Mod& mod, bool on, std::string& error);
// (#121) a file of a built-in mod's package, built into the NRO: package_path is the mod's package path
// ("builtin:<id>", load()) and relative a path in the package ("assets/frame.png"). false for any other package path.
bool package_file(const std::string& package_path, const std::string& relative, std::span<const uint8_t>& out);
// (this fork) where a package's files are on disk, for code that opens them by path (the notebook's icon, page
// layout and model, the item icons, mod items, portraits): the package path itself for an installed mod; for a
// built-in mod ("builtin:<id>") its files from the NRO, unpacked into mods/<id>/package at the first call (a file is
// written only when missing or different from the NRO's copy). The package path again when unpacking fails.
std::string files_path(const std::string& package_path);
// (Dec 8 2026) the names of a built-in mod's files directly in folder `dir` of its package ("assets/ui"): the NRO's and
// the edit folder's together, each once. One folder listing: for code that would otherwise try many names one by one
std::vector<std::string> package_names(const std::string& package_path, const std::string& dir);
}  // namespace guestbuiltin
