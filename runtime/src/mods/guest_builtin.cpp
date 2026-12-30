// SwitchWakerHD (this fork): guest mods built into the NRO (guest_builtin.h, docs/guest-mods-switch-plan.md).
#include "guest_builtin.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <span>
#include <filesystem>
#include <iterator>
#include <map>
#include <set>
#include <memory>
#include <mutex>
#include <vector>

#include "mod_json.h"
#include "packages.h"
#include "runtime.h"
#include "wwhd_guest_builtin.h"
#include "../platform/host.h"

// WWHD_RECOMP_MOD_HOOKS_ONLY game code registers the functions that have the check (fork_passes.py
// fork_mod_table); --mod-hooks code (every function) and code without mod hooks register nothing
static unsigned g_checked_count = 0;
static const uint32_t* g_checked = nullptr;
extern "C" void ppc_mod_checked(unsigned count, const uint32_t* addrs) {
    g_checked_count = count;
    g_checked = addrs;
}
extern "C" unsigned g_mod_hook_count;

namespace guestbuiltin {

static std::map<std::string, std::string> g_status;  // load()'s outcome per mod: "" loaded or switched off
static std::vector<std::string> g_loaded;             // the mods load() installed

static std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return in ? std::string{std::istreambuf_iterator<char>(in), {}} : std::string();
}
static std::string mods_dir() { return host::config_dir() + "/mods"; }
static std::string mod_dir(const char* id) { return mods_dir() + "/" + id; }  // its prepared data (data/)

#if WWHD_GUEST_BUILTIN
static const WWHDGuestBuiltin* begin() { return g_guest_builtin; }
static const WWHDGuestBuiltin* end() { return g_guest_builtin + g_guest_builtin_count; }
#else
static const WWHDGuestBuiltin* begin() { return nullptr; }
static const WWHDGuestBuiltin* end() { return nullptr; }
#endif
static const WWHDGuestBuiltin* find(const std::string& id) {
    for (const WWHDGuestBuiltin* b = begin(); b != end(); ++b)
        if (id == b->id) return b;
    return nullptr;
}

// (#121) a built-in mod's settings, one file on the SD card: mods/<id>-options.json, {"enabled": bool, "options": {...}}.
// The game writes it the first time from the NRO's defaults (guest_mods.py: the manifest's, the Switch's, --option and
// --guest-mod-off), so a new build never overwrites what the player chose. Settings of earlier builds (mods/<id>/
// options.json and enabled) are taken over once. An option the file lacks (a newer mod) takes the NRO's default.
static std::string settings_path(const std::string& id) { return mods_dir() + "/" + id + "-options.json"; }
struct Settings {
    bool enabled = true;
    bool build_enabled = true;  // the switch of the build that wrote the file (the installer's "Turn it on now")
    mods::json::Value options;
};
static bool build_enabled(const WWHDGuestBuiltin& b);
static const WWHDGuestBuiltin* find(const std::string& id);
static mods::json::Value parse_or_null(const std::string& text) {
    try {
        return text.empty() ? mods::json::Value() : mods::json::parse(text);
    } catch (const std::exception&) {
        return {};
    }
}
static bool write_settings(const std::string& id, const Settings& s, std::string& error) {
    std::error_code ec;
    std::filesystem::create_directories(mods_dir(), ec);
    mods::json::Value all;
    all["enabled"] = mods::json::Value(s.enabled);
    all["build_enabled"] = mods::json::Value(s.build_enabled);
    all["options"] = s.options;
    if (s.options.type != mods::json::Value::Object) all["options"].type = mods::json::Value::Object;
    const std::string path = settings_path(id), tmp = path + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        f << mods::json::dump(all) << '\n';
        f.close();
        if (!f) {
            error = "cannot write " + tmp;
            return false;
        }
    }
    if (!host::replace_file(tmp, path)) {
        error = "cannot save " + path;
        return false;
    }
    return true;
}
// the build's switch: on unless built with --guest-mod-off (the installer's "Turn it on now" unticked)
static bool build_enabled(const WWHDGuestBuiltin& b) {
    const mods::json::Value defaults = parse_or_null(b.defaults ? b.defaults : "");
    return defaults.get("enabled").type != mods::json::Value::Bool || defaults.get("enabled").boolean;
}
// The switch: the player's (the Mods tab), except when this build's switch differs from the one of the build that
// wrote the file: the installer's box was changed, and that choice wins (PR 142 review). An earlier build's folder
// (mods/<id>/options.json, enabled) is taken over once; its mod was running unless its enabled file said 0.
static Settings read_settings(const WWHDGuestBuiltin& b) {
    const mods::json::Value defaults = parse_or_null(b.defaults ? b.defaults : "");
    // the options the build decides ("fixed", guest_mods.py): never an earlier build's value from the card
    const auto keep_fixed = [&defaults](Settings& to) {
        for (const auto& id : defaults.get("fixed").array)
            if (id.type == mods::json::Value::String) to.options[id.text] = defaults.get("options").get(id.text);
    };
    Settings s;
    s.build_enabled = s.enabled = build_enabled(b);
    s.options = defaults.get("options");
    if (s.options.type != mods::json::Value::Object) s.options.type = mods::json::Value::Object;
    const mods::json::Value saved = parse_or_null(read_file(settings_path(b.id)));
    std::string why;
    if (saved.type == mods::json::Value::Object) {
        for (const auto& [k, v] : saved.get("options").object) s.options[k] = v;
        keep_fixed(s);
        const mods::json::Value& on = saved.get("enabled");
        const mods::json::Value& last = saved.get("build_enabled");
        if (on.type == mods::json::Value::Bool) s.enabled = on.boolean;
        if (last.type == mods::json::Value::Bool && last.boolean == s.build_enabled) return s;  // the player's choice
        if (last.type == mods::json::Value::Bool) {
            s.enabled = s.build_enabled;  // the installer's box changed since the build that wrote the file
            why = s.enabled ? "this build switches it on" : "this build switches it off";
        } else {
            why = "the build's switch recorded";  // a file of a build before the record: the player's switch kept
        }
    } else {
        // the first start of this build: an earlier build's settings, else the defaults
        const std::string old = mod_dir(b.id);
        const mods::json::Value old_options = parse_or_null(read_file(old + "/options.json"));
        for (const auto& [k, v] : old_options.object) s.options[k] = v;
        keep_fixed(s);
        const std::string old_switch = read_file(old + "/enabled");
        if (!old_switch.empty()) s.enabled = old_switch[0] != '0';
        else if (old_options.type == mods::json::Value::Object) s.enabled = true;  // it was running (main had no switch)
        why = old_options.type == mods::json::Value::Object ? "taken over from the earlier build's folder" : "the defaults";
    }
    std::string error;
    if (!write_settings(b.id, s, error)) LOG("[guestmods] %s: %s", b.id, error.c_str());
    else LOG("[guestmods] %s: settings written to %s (%s; %s)", b.id, settings_path(b.id).c_str(), why.c_str(),
             s.enabled ? "on" : "off");
    return s;
}
// (this fork) a built-in mod's edit folder (sdmc:/switch/wwhd/mods/<id>/edit): a file there is used instead of the
// NRO's copy of the same package path (the manifest, a model, an image), and a file only there is part of the package
// too, so the mod's data changes without building the NRO again. Only package paths: relative, no "..", no symlinks.
static std::filesystem::path edit_dir(const char* id) { return std::filesystem::path(mod_dir(id)) / "edit"; }
static bool edit_path(const char* id, const std::string& relative, std::filesystem::path& out) {
    if (relative.empty() || relative.front() == '/' || relative.find('\\') != std::string::npos || relative.find(':') != std::string::npos)
        return false;
    std::filesystem::path p = edit_dir(id);
    std::error_code ec;
    for (const auto& part : std::filesystem::path(relative)) {
        if (part == ".." || part == "." || part.empty()) return false;
        p /= part;
        if (std::filesystem::is_symlink(p, ec)) return false;
    }
    if (!std::filesystem::is_regular_file(p, ec) || std::filesystem::file_size(p, ec) > 32u * 1024 * 1024) return false;
    out = p;
    return true;
}
static std::mutex g_edit_mutex;
static std::map<std::string, std::shared_ptr<const std::vector<uint8_t>>> g_edit_files;  // read once per session

// the package's files built into the NRO, under the package path "builtin:<id>" (load()); false for another path.
// (this fork) a file in the mod's edit folder comes first
bool package_file(const std::string& package_path, const std::string& relative, std::span<const uint8_t>& out) {
    if (package_path.rfind("builtin:", 0) != 0) return false;
    const WWHDGuestBuiltin* b = find(package_path.substr(8));
    if (!b) return false;
    {
        std::lock_guard guard(g_edit_mutex);
        const std::string key = std::string(b->id) + "/" + relative;
        auto it = g_edit_files.find(key);
        if (it == g_edit_files.end()) {
            std::shared_ptr<const std::vector<uint8_t>> bytes;
            std::filesystem::path p;
            if (edit_path(b->id, relative, p)) {
                std::ifstream in(p, std::ios::binary);
                auto v = std::make_shared<std::vector<uint8_t>>(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
                if (in || in.eof()) {
                    LOG("[guestmods] %s: %s from the edit folder (%zu bytes) instead of the NRO's", b->id, relative.c_str(), v->size());
                    bytes = v;
                }
            }
            it = g_edit_files.emplace(key, bytes).first;
        }
        if (it->second) {
            out = std::span<const uint8_t>(it->second->data(), it->second->size());
            return true;
        }
    }
    for (uint32_t i = 0; i < b->file_count; i++)
        if (relative == b->files[i].path) {
            out = std::span<const uint8_t>(b->files[i].data, b->files[i].size);
            return true;
        }
    // a package too large for the NRO (Sky Island) has only its manifest there; tools/pc/build.py puts the rest in
    // mods/<id>/package on the SD card
    std::filesystem::path p = std::filesystem::path(mod_dir(b->id)) / "package";
    for (const auto& part : std::filesystem::path(relative)) {
        if (part == ".." || part == "." || part.empty() || part.is_absolute()) return false;
        p /= part;
    }
    std::error_code ec;
    if (!std::filesystem::is_regular_file(p, ec) || std::filesystem::file_size(p, ec) > 32u * 1024 * 1024) return false;
    std::ifstream in(p, std::ios::binary);
    auto bytes = std::make_shared<const std::vector<uint8_t>>(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    std::lock_guard guard(g_edit_mutex);
    auto& kept = g_edit_files[std::string(b->id) + "/" + relative];
    kept = bytes;
    out = std::span<const uint8_t>(kept->data(), kept->size());
    return true;
}

std::vector<std::string> package_names(const std::string& package_path, const std::string& dir) {
    std::vector<std::string> out;
    if (package_path.rfind("builtin:", 0) != 0) return out;
    const WWHDGuestBuiltin* b = find(package_path.substr(8));
    if (!b) return out;
    const std::string prefix = dir.empty() ? std::string() : dir + "/";
    std::set<std::string> seen;
    for (uint32_t i = 0; i < b->file_count; i++) {
        const std::string path = b->files[i].path;
        if (path.rfind(prefix, 0) != 0) continue;
        const std::string name = path.substr(prefix.size());
        if (!name.empty() && name.find('/') == std::string::npos && seen.insert(name).second) out.push_back(name);
    }
    std::error_code ec;
    std::filesystem::path p = edit_dir(b->id);
    if (!dir.empty()) p /= dir;
    for (std::filesystem::directory_iterator it(p, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        const std::string name = it->path().filename().string();
        if (seen.insert(name).second) out.push_back(name);
    }
    return out;
}

// writes `size` bytes to `out` unless it already holds them; false when it can't be written
static bool unpack_one(const std::filesystem::path& out, const char* data, size_t size, bool& written) {
    std::error_code ec;
    std::filesystem::create_directories(out.parent_path(), ec);
    std::vector<char> have;
    {
        std::ifstream in(out, std::ios::binary);
        if (in) have.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    written = false;
    if (have.size() == size && std::equal(have.begin(), have.end(), data)) return true;
    std::ofstream o(out, std::ios::binary | std::ios::trunc);
    o.write(data, std::streamsize(size));
    o.close();
    written = true;
    return bool(o);
}

std::string files_path(const std::string& package_path) {
    if (package_path.rfind("builtin:", 0) != 0) return package_path;
    static std::map<std::string, std::string> unpacked;  // filled while the mods load (start-up), read afterwards
    if (auto it = unpacked.find(package_path); it != unpacked.end()) return it->second;
    const WWHDGuestBuiltin* b = find(package_path.substr(8));
    if (!b) return package_path;
    const std::filesystem::path root = std::filesystem::path(mod_dir(b->id)) / "package";
    unsigned written = 0, kept = 0, edited = 0;
    // the NRO's files, then (this fork) the edit folder's over them: a file of the edit folder replaces the NRO's copy
    // in package/, and one the NRO doesn't have is added; a file taken out of the edit folder is the NRO's again
    for (uint32_t i = 0; i < b->file_count; i++) {
        const WWHDGuestBuiltinFile& f = b->files[i];
        std::filesystem::path edited_copy;
        if (edit_path(b->id, f.path, edited_copy)) continue;
        bool w = false;
        if (!unpack_one(root / f.path, reinterpret_cast<const char*>(f.data), f.size, w)) {
            LOG("[guestmods] %s: %s could not be unpacked to %s: its files are read from the NRO only", b->id,
                f.path, (root / f.path).string().c_str());
            return unpacked[package_path] = package_path;
        }
        (w ? written : kept)++;
    }
    std::error_code ec;
    const std::filesystem::path edit = edit_dir(b->id);
    if (std::filesystem::is_directory(edit, ec) && !std::filesystem::is_symlink(edit, ec)) {
        for (auto it = std::filesystem::recursive_directory_iterator(edit, ec); !ec && it != std::filesystem::recursive_directory_iterator();
             it.increment(ec)) {
            // (each entry's checks have their own error code: one failing must not end the walk; the path relative to
            // the edit folder is worked out from the text alone, as std::filesystem::relative resolves the real path,
            // which the Switch's SD card did not give: the edit folder's files were never copied, "0 from the edit folder")
            std::error_code entry_ec;
            if (it->is_symlink(entry_ec)) {
                if (it->is_directory(entry_ec)) it.disable_recursion_pending();
                continue;
            }
            if (!it->is_regular_file(entry_ec)) continue;
            const std::string relative = it->path().lexically_relative(edit).generic_string();
            std::filesystem::path src;
            if (relative.empty() || relative.rfind("..", 0) == 0 || !edit_path(b->id, relative, src)) {
                LOG("[guestmods] %s: the edit folder's %s is not used (not a package path)", b->id, it->path().string().c_str());
                continue;
            }
            const std::string bytes = read_file(src.string());
            bool w = false;
            if (!unpack_one(root / relative, bytes.data(), bytes.size(), w)) {
                LOG("[guestmods] %s: the edit folder's %s could not be copied to %s", b->id, relative.c_str(), (root / relative).string().c_str());
                continue;
            }
            edited++;
            if (w) written++;
        }
        if (ec) LOG("[guestmods] %s: reading the edit folder stopped early (%s)", b->id, ec.message().c_str());
    }
    LOG("[guestmods] %s: %u package files in %s (%u written, %u unchanged, %u from the edit folder)", b->id,
        written + kept + (edited - std::min(edited, written)), root.string().c_str(), written, kept, edited);
    return unpacked[package_path] = root.string();
}

Region memory() {
    Region r;
    uint32_t lo = UINT32_MAX, hi = 0;
    for (const WWHDGuestBuiltin* b = begin(); b != end(); ++b) {
        lo = std::min(lo, b->base);
        hi = std::max(hi, b->base + b->region_size);
    }
    if (hi > lo) r = {lo, hi - lo};
    return r;
}

bool hooks_checked(const WWHDGuestModuleV1& m, std::string& error) {
    if (!g_checked) return true;  // every function has the check (or none, and the mod manager refuses mods)
    for (uint32_t i = 0; i < m.hook_count; i++) {
        uint32_t t = m.hooks[i].target;
        if (!std::binary_search(g_checked, g_checked + g_checked_count, t)) {
            char text[160];
            snprintf(text, sizeof text, "the game code has no mod check in %08X: translate it again with this "
                                        "NRO's build/guest-mods/hooks.txt (WWHD_RECOMP_MOD_HOOKS_ONLY)", t);
            error = text;
            return false;
        }
    }
    return true;
}

bool function_checked(uint32_t addr) {
    if (!g_checked) return true;
    return std::binary_search(g_checked, g_checked + g_checked_count, addr);
}

void load(const Install& install) {
    if (begin() == end()) return;
    if (!g_mod_hook_count) {
        LOG("[guestmods] the NRO has guest mods but its game code no mod hooks: translate the game again with "
            "build/guest-mods/hooks.txt (WWHD_RECOMP_MOD_HOOKS_ONLY); no guest mod loaded");
        return;
    }
    for (const WWHDGuestBuiltin* b = begin(); b != end(); ++b) {
        const Settings settings = read_settings(*b);
        if (!settings.enabled) {  // (#121) built in, switched off by the player (Mods tab) or the installer
            LOG("[guestmods] %s %s (built into the NRO) switched off: not loaded", b->id, b->version);
            g_status[b->id] = "";
            continue;
        }
        mods::packages::GuestPackage pkg;
        pkg.id = b->id;
        pkg.name = b->name;
        pkg.version = b->version;
        pkg.path = std::string("builtin:") + b->id;  // (#121) its package files are in the NRO (package_file)
        pkg.data_path = mod_dir(b->id) + "/data";
        pkg.heap_size = b->heap_size;
        pkg.options = settings.options;
        std::string error;
        if (!install(pkg, b->base, b->region_size, b->init, error)) {
            LOG("[guestmods] %s %s (built into the NRO) not loaded: %s", b->id, b->version, error.c_str());
            g_status[b->id] = error.empty() ? "not loaded" : error;
        } else {
            g_status[b->id] = "";
            g_loaded.push_back(b->id);
        }
    }
    list();  // (Dec 21 2026) read now, at the start: the settings page asks for it on the game's thread
}

std::recursive_mutex& list_mutex() {
    static std::recursive_mutex m;
    return m;
}
static std::function<void(const std::string&, const std::string&, const mods::json::Value&)> g_observer;
void set_option_observer(std::function<void(const std::string&, const std::string&, const mods::json::Value&)> fn) {
    std::lock_guard lock(list_mutex());
    g_observer = std::move(fn);
}

std::vector<Mod>& list() {
    std::lock_guard lock(list_mutex());
    static std::vector<Mod> mods_;
    static bool read = false;
    if (read) return mods_;
    read = true;
    for (const WWHDGuestBuiltin* b = begin(); b != end(); ++b) {
        Mod m;
        m.id = b->id;
        m.name = b->name;
        m.version = b->version;
        auto st = g_status.find(b->id);
        m.status = st == g_status.end() ? "not loaded: the game code has no mod hooks (see wwhd.log)" : st->second;
        const Settings settings = read_settings(*b);
        m.enabled = settings.enabled;
        m.loaded = std::find(g_loaded.begin(), g_loaded.end(), m.id) != g_loaded.end();
        mods::json::Value man;
        std::span<const uint8_t> bytes;
        if (package_file(std::string("builtin:") + b->id, "manifest.json", bytes))
            man = parse_or_null(std::string(bytes.begin(), bytes.end()));
        const mods::json::Value& values = settings.options;
        m.description = man.get("description").string();
        for (const auto& o : man.get("options").array) {
            Option op;
            op.id = o.get("id").string();
            if (op.id.empty()) continue;
            op.name = o.get("name").string(op.id);
            op.type = o.get("type").string();
            op.description = o.get("description").string();
            if (op.type == "boolean") op.type = "bool";
            const auto& lo = o.get("min");
            const auto& hi = o.get("max");
            const auto& step = o.get("step");
            if (lo.type == mods::json::Value::Number) op.minimum = lo.number;
            if (hi.type == mods::json::Value::Number) op.maximum = hi.number;
            if (step.type == mods::json::Value::Number) op.step = step.number;
            for (const auto& c : o.get("choices").array) if (c.type == mods::json::Value::String) op.choices.push_back(c.text);
            const auto& live = o.get("live");
            const auto& menu = o.get("menu");
            op.live = live.type == mods::json::Value::Bool && live.boolean;
            op.hidden = menu.type == mods::json::Value::Bool && !menu.boolean;
            op.section = o.get("section").string();
            op.value = values.get(op.id);
            if (op.value.type == mods::json::Value::Null) op.value = o.get("default");
            m.options.push_back(std::move(op));
        }
        mods_.push_back(std::move(m));
    }
    return mods_;
}

// (the file is written after the lock is let go: the SD card is slow and the settings page reads the list on the game's
// thread)
static Settings settings_now(const Mod& mod) {
    Settings st;
    st.enabled = mod.enabled;
    if (const WWHDGuestBuiltin* b = find(mod.id)) st.build_enabled = build_enabled(*b);
    st.options.type = mods::json::Value::Object;
    for (const auto& o : mod.options)
        if (o.value.type != mods::json::Value::Null) st.options[o.id] = o.value;
    return st;
}
bool set_option(Mod& mod, Option& option, const mods::json::Value& value, bool save, std::string& error) {
    mods::json::Value v = value;
    if (option.type == "number" && v.type == mods::json::Value::Number) {
        double x = std::clamp(v.number, option.minimum, option.maximum);
        if (option.step > 0) x = std::clamp(option.minimum + std::round((x - option.minimum) / option.step) * option.step,
                                            option.minimum, option.maximum);
        v.number = x;
    }
    Settings st;
    {
        std::lock_guard lock(list_mutex());
        option.value = v;
        if (option.live && mod.loaded && g_observer) g_observer(mod.id, option.id, v);
        if (!save) return true;
        if (!option.live || !mod.loaded) mod.changed = true;  // (a live one has applied)
        st = settings_now(mod);
    }
    return write_settings(mod.id, st, error);
}

bool set_enabled(Mod& mod, bool on, std::string& error) {
    Settings st;
    {
        std::lock_guard lock(list_mutex());
        st = settings_now(mod);
    }
    st.enabled = on;
    if (!write_settings(mod.id, st, error)) return false;
    std::lock_guard lock(list_mutex());
    mod.enabled = on;
    return true;
}

}  // namespace guestbuiltin
