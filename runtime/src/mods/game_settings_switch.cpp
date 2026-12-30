// SPDX-License-Identifier: MPL-2.0
// SwitchWakerHD (this fork, Dec 21 2026): the item menu's settings page on the Switch (game_settings.h). The desktop's
// graphics and controls rows there did nothing on the console (its renderer has its own settings) or weren't saved, so
// here are the Switch's own: the same values, setters and settings.ini keys as the Minus menu (platform/
// overlay_switch.cpp), whichever of the two versions says more (the bloom in percent, dynamic resolution's lowest
// step), and the mods built into the NRO (guest_builtin.h) with an on / off each and their options behind A.
#ifdef __SWITCH__
#include "game_settings.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "../aspect.h"
#include "../audio_mix.h"
#include "../audio_out.h"
#include "../gfx/renderer.h"
#include "../gfx/switch_renderer.h"
#include "../interp.h"
#include "../motion/motion.h"
#include "../overlay/hostui.h"
#include "../platform/settings_switch.h"
#include "../rumble.h"
#include "guest_builtin.h"
#include "input.h"
#include "input_map.h"
#include "mods.h"
#include "runtime.h"

namespace game_settings {
void register_screen_rows();  // game_settings.cpp: Large Picto Box view, the boost bar

namespace {
namespace sw = switch_settings;
constexpr const char* kPicture = "graphics";

std::string percent(float v) {
    char b[32];
    std::snprintf(b, sizeof b, "%.0f%%", double(v) * 100.0);
    return b;
}
std::string times(float v) {
    char b[32];
    std::snprintf(b, sizeof b, "%.2fx", double(v));
    return b;
}
int nearest(const float* values, int count, float v) {
    int best = 0;
    for (int i = 1; i < count; i++)
        if (std::fabs(values[i] - v) < std::fabs(values[best] - v)) best = i;
    return best;
}
Item toggle(const char* tab, const char* id, const char* label, const char* help, std::function<bool()> get, std::function<void(bool)> set) {
    Item it;
    it.id = id, it.tab = tab, it.label = label, it.help = help, it.kind = Kind::Toggle;
    it.get = [get] { return get() ? 1.0f : 0.0f; };
    it.set = [set](float v) { set(v >= 0.5f); };
    return it;
}
Item choice(const char* tab, const char* id, const char* label, const char* help, std::vector<std::string> names, std::function<int()> get,
            std::function<void(int)> set) {
    Item it;
    it.id = id, it.tab = tab, it.label = label, it.help = help, it.kind = Kind::Choice, it.choices = std::move(names);
    it.get = [get] { return float(get()); };
    it.set = [set](float v) { set(int(std::lround(v))); };
    return it;
}
Item number(const char* tab, const char* id, const char* label, const char* help, float lo, float hi, float step, std::function<float()> get,
            std::function<void(float)> set, std::function<std::string(float)> format = {}) {
    Item it;
    it.id = id, it.tab = tab, it.label = label, it.help = help, it.kind = Kind::Number;
    it.min = lo, it.max = hi, it.step = step, it.get = std::move(get), it.set = std::move(set), it.format = std::move(format);
    return it;
}

void resolution(int mode, const char* id, const char* label, const char* help) {
    static constexpr float kScales[] = {0.75f, 1.0f, 1.25f, 1.5f};
    add(choice(kPicture, id, label, help, {"0.75x (960x540)", "1x (1280x720)", "1.25x (1600x900)", "1.5x (1920x1080)"},
               [mode] { return nearest(kScales, 4, sw::res_profile(mode).scale); },
               [mode](int i) { sw::set_res_profile(mode, {kScales[std::clamp(i, 0, 3)], sw::res_profile(mode).dynamic}); }));
}
void grade(const char* id, const char* label, const char* help, float lo, float hi, float gfxsw::PictureGrade::*field) {
    add(number(kPicture, id, label, help, lo, hi, 0.05f, [field] { return gfxsw::picture_grade_now().*field; },
               [field](float v) {
                   gfxsw::PictureGrade g = gfxsw::picture_grade_now();
                   g.*field = v;
                   gfxsw::set_picture_grade(g);
                   sw::save_picture();
               }));
}
}  // namespace

void register_switch_picture() {
    resolution(sw::kHandheld, "switch.res-handheld", "Handheld resolution", "How sharp the game is drawn in handheld mode. The screen is 1280x720. Higher costs speed.");
    resolution(sw::kDocked, "switch.res-docked", "Docked resolution", "How sharp the game is drawn on the TV. Higher costs speed.");
    add(choice(kPicture, "switch.dynamic-res", "Dynamic resolution",
               "Lowers the resolution while the game can't keep up, and raises it again when there is room.",
               {"Off", "Down to 75%", "Down to 50%"},
               [] { return !sw::res_profile(sw::active_mode()).dynamic ? 0 : gfxsw::dynamic_res_floor() > 0.625f ? 1 : 2; },
               [](int i) { sw::set_dynamic_res(i != 0, i == 2 ? 0.5f : i == 1 ? 0.75f : gfxsw::dynamic_res_floor()); }));
    add(number(kPicture, "graphics.bloom", "Bloom", "Glow around bright areas. 100% is the original; 0% turns it off.", 0.0f, 2.0f, 0.1f,
               [] { return render::bloom_strength(); }, [](float v) { sw::set_bloom_strength(v), sw::save_bloom_strength(); }, percent));
    add(number(kPicture, "screen.fov", "Field of view", "100% is the original. Wider shows more of the world; cutscenes keep theirs.", 0.75f, 2.5f, 0.05f,
               [] { return aspect::fov_scale(); }, [](float v) { set_fov_scale(v); }, percent));
    static constexpr int kAniso[] = {1, 2, 4, 8, 16};
    add(choice(kPicture, "switch.aniso", "Sharper textures at an angle", "Sharper ground and walls seen at a slant or far away. 1x is the original.",
               {"1x", "2x", "4x", "8x", "16x"},
               [] {
                   int at = 0;
                   for (int i = 0; i < 5; i++)
                       if (kAniso[i] <= gfxsw::aniso_level()) at = i;
                   return at;
               },
               [](int i) {
                   const int n = kAniso[std::clamp(i, 0, 4)];
                   gfxsw::set_aniso_level(n);
                   hostui::set(sw::kKeyAnisoLevel, sw::aniso_level_setting(n));
               }));
    static constexpr float kShadows[] = {0.5f, 1.0f, 2.0f};
    add(choice(kPicture, "switch.shadows", "Shadow quality", "How fine the shadows' edges are. High costs speed.", {"Fast", "Original", "High"},
               [] { return nearest(kShadows, 3, gfxsw::shadow_scale()); },
               [](int i) {
                   i = std::clamp(i, 0, 2);
                   gfxsw::set_shadow_scale(kShadows[i]);
                   hostui::set(sw::kKeyShadowScale, i == 0 ? "0.5" : i == 2 ? "2" : "1");
               }));
    // the sky and the lights (gfx/deko/sky_dk.cpp, Full-size torchlight in surfaces.cpp); the original by default
    add(number(kPicture, "graphics.haze", "Horizon haze", "The pale band low in the sky. 100% is the original; less shows more of the sky's own color.", 0.0f, 1.0f, 0.1f,
               [] { return render::horizon_haze(); },
               [](float v) {
                   render::set_horizon_haze(v);
                   char b[16];
                   std::snprintf(b, sizeof b, "%.2f", double(render::horizon_haze()));
                   hostui::set(sw::kKeyHorizonHaze, b);
               }, percent));
    add(choice(kPicture, "graphics.clouds", "Clouds", "Toon clouds are round and shaded instead of flat pictures. High is sharper and costs more speed.",
               {"Original", "Toon Lite", "Toon High"}, [] { return render::cloud_style(); },
               [](int i) { render::set_cloud_style(i), hostui::set(sw::kKeyCloudStyle, std::to_string(render::cloud_style())); }));
    add(toggle(kPicture, "graphics.cloud-shadows", "Cloud shadows", "The clouds cast soft shadows on the sea and the islands. Costs speed.",
               [] { return render::cloud_shadows(); }, [](bool on) { render::set_cloud_shadows(on), hostui::set(sw::kKeyCloudShadows, on ? "1" : "0"); }));
    add(toggle(kPicture, "graphics.full-light", "Full-size torchlight", "Torch and lamp light drawn at full size, for cleaner edges on what it lights. Costs speed in dungeons.",
               [] { return render::full_light(); }, [](bool on) { render::set_full_light(on), hostui::set(sw::kKeyFullLight, on ? "1" : "0"); }));
    grade("switch.exposure", "Exposure", "How bright the picture is. 1.00 is the original.", 0.5f, 1.5f, &gfxsw::PictureGrade::exposure);
    grade("switch.contrast", "Contrast", "The difference between light and dark. 1.00 is the original.", 0.5f, 2.0f, &gfxsw::PictureGrade::contrast);
    grade("switch.saturation", "Saturation", "How strong the colors are. 1.00 is the original.", 0.0f, 2.0f, &gfxsw::PictureGrade::saturation);
    grade("switch.gamma", "Gamma", "Lighter or darker in-between tones. 1.00 is the original.", 0.5f, 2.0f, &gfxsw::PictureGrade::gamma);
    auto saved = [](const char* key, bool on) { hostui::set(key, on ? "1" : "0"); };
    add(toggle(kPicture, "graphics.fxaa", "Edge smoothing (FXAA)", "Softens jagged edges in the 3D world; the HUD stays sharp.", [] { return gfxsw::fxaa(); },
               [saved](bool on) { gfxsw::set_fxaa(on), saved(sw::kKeyFxaa, on); }));
    add(toggle(kPicture, "switch.blur", "Distance blur", "Far places softly out of focus, as on the Wii U.", [] { return gfxsw::distance_blur(); },
               [saved](bool on) { gfxsw::set_distance_blur(on), saved(sw::kKeyDistanceBlur, on); }));
    add(toggle(kPicture, "switch.ao", "Soft corner shadows", "The soft dark corners and creases where surfaces meet. The real shadows stay.",
               [] { return !gfxsw::skip_ao(); }, [saved](bool on) { gfxsw::set_skip_ao(!on), saved(sw::kKeyAmbientOcclusion, on); }));
    add(toggle(kPicture, "switch.fsr", "Sharper upscaling (FSR)", "Sharpens the picture when it is drawn smaller than the screen.", [] { return gfxsw::fsr(); },
               [saved](bool on) { gfxsw::set_fsr(on), saved(sw::kKeyFsr, on); }));
    add(choice(kPicture, "graphics.frame-rate", "Frame rate (experimental)",
               "60 adds in-between frames; True 60 runs the game at 60. Back to 30 at the next start.", {"30 fps", "60 fps", "True 60"},
               [] { return std::clamp(interp::mode(), 0, 2); },
               [](int i) {
                   if (i == 1) interp::set_fps(60);
                   interp::set_mode(std::clamp(i, 0, 2));
               }));
    register_screen_rows();
}

// Master volume and the four kinds of sound (audio_mix.h), each saved as it is changed
void register_switch_sound() {
    constexpr const char* kTab = "sound";
    add(number(kTab, "sound.master", "Master volume", "Everything you hear, on top of the volumes below.", 0.0f, 1.0f, 0.1f,
               [] { return audio::master_volume(); }, [](float v) { audio::set_master_volume(v); }, percent));
    static constexpr struct {
        audio::Sound kind;
        const char* id;
        const char* label;
        const char* help;
    } kSounds[] = {
        {audio::Sound::kMusic, "sound.music", "Music", "The islands, dungeons, battles and cutscenes."},
        {audio::Sound::kEffects, "sound.effects", "Sound effects", "Link's actions, enemies, objects, items and menus."},
        {audio::Sound::kVoices, "sound.voices", "Voices", "Link, the people he meets, enemies and animals."},
        {audio::Sound::kAmbience, "sound.ambience", "Ambience", "The sea, wind, rain, rivers, waterfalls and lava."},
    };
    for (const auto& s : kSounds) {
        const audio::Sound kind = s.kind;
        add(number(kTab, s.id, s.label, s.help, 0.0f, 1.0f, 0.1f, [kind] { return audio::sound_volume(kind); },
                   [kind](float v) { audio::set_sound_volume(kind, v); }, percent));
    }
}

void register_switch_controls() {
    constexpr const char* kTab = "controls";
    add(toggle(kTab, "controls.rumble", "Rumble", "The controller rumbles when the game asks for it.", [] { return rumble::enabled(); }, [](bool on) { set_rumble(on); }));
    add(toggle(kTab, "controls.pad-hold-a", "Hold A to go on in talks", "Keep A held and the text goes on by itself; every question waits for a new press.",
               [] { return mods::pad_hold_a_on(); }, [](bool on) { mods::set_pad_hold_a_on(on); }));
    static constexpr auto change = [](auto fn) {
        motion::Settings g = motion::settings();
        fn(g);
        motion::set_settings(g);
        for (const char* k : motion::kKeys) hostui::set(k, motion::value_of(g, k));
    };
    auto aiming = [] { return motion::settings().source == motion::kController; };
    add(toggle(kTab, "switch.gyro", "Aim by moving the controller", "Tilt the controller or the console to aim in first person.", aiming,
               [](bool on) { change([on](motion::Settings& g) { g.source = on ? motion::kController : motion::kOff; }); }));
    const float lo = motion::Tuning::kMinSensitivity, hi = motion::Tuning::kMaxSensitivity;
    Item x = number(kTab, "switch.gyro-x", "Aiming speed, left and right", "How far the view turns as you turn the controller.", lo, hi, 0.05f,
                    [] { return motion::settings().tuning.sensitivity_x; },
                    [](float v) { change([v](motion::Settings& g) { g.tuning.sensitivity_x = v; }); }, times);
    Item y = number(kTab, "switch.gyro-y", "Aiming speed, up and down", "How far the view tilts as you tilt the controller.", lo, hi, 0.05f,
                    [] { return motion::settings().tuning.sensitivity_y; },
                    [](float v) { change([v](motion::Settings& g) { g.tuning.sensitivity_y = v; }); }, times);
    Item ix = toggle(kTab, "switch.gyro-invert-x", "Aiming: swap left and right", "", [] { return motion::settings().tuning.invert_x; },
                     [](bool on) { change([on](motion::Settings& g) { g.tuning.invert_x = on; }); });
    Item iy = toggle(kTab, "switch.gyro-invert-y", "Aiming: swap up and down", "", [] { return motion::settings().tuning.invert_y; },
                     [](bool on) { change([on](motion::Settings& g) { g.tuning.invert_y = on; }); });
    for (Item* it : {&x, &y, &ix, &iy}) it->enabled = aiming, add(std::move(*it));
}

// ---------------------------------------------------------------- the mods built into the NRO
namespace {
using guestbuiltin::Mod;
using guestbuiltin::Option;
using mods::json::Value;

// What the page says of a mod (never its manifest's own description: the story mods' tell their story)
struct About { const char* id; const char* help; };
constexpr About kAbout[] = {
    {"story-notebook", "A notebook in the Delivery Bag that keeps the story mods' quests."},
    {"link-appearance", "Your dyer in Windfall and Link's colors and outfits."},
    {"enemy-hp-bars", "Health bars and damage numbers over enemies."},
    {"hd-minimap", "A minimap in the corner of the screen."},
    {"gc-minimap", "A minimap in the GameCube version's look."},
    {"sword-wave", "Link's sword throws a wave at full health."},
    {"enhanced-controls", "A one-press spin attack."},
    {"qol", "Small extras: clothes, songs, pictos, combat."},
    {"dark-link", "A gauge that fills as you fight and changes Link into Dark Link."},
    {"auto-tracker", "Tracks a randomizer's items and checks."},
    {"heart-ticker", "Hearts fill back slowly."},
    {"haunted-sea", "Something more on the sea at night."},
    {"phantom-stalker", "Something that follows you."},
    {"chest-test", "A test room for mod items in chests. Reached from the Warp tab."},
    {"sky-island", "A story of its own."}, {"dragon", "A story of its own."}, {"story-chart", "A story of its own."}, {"rito-letter", "A story of its own."},
};
// Options that aren't rows: they do nothing on the Switch (touches on the TV picture never reach a mod there), are for
// bug reports, or are text. A mod listed with "*" has none shown (its options' names tell its story)
struct Hide { const char* mod; const char* option; };
constexpr Hide kHide[] = {
    {"sky-island", "*"}, {"dragon", "*"}, {"story-chart", "*"}, {"rito-letter", "*"}, {"story-notebook", "*"}, {"link-appearance", "*"},
    {"enhanced-controls", "touch-enabled"}, {"enhanced-controls", "editor-visible"}, {"enhanced-controls", "editor-x"}, {"enhanced-controls", "editor-y"},
    {"dark-link", "touch_button"}, {"dark-link", "touch_x"}, {"dark-link", "touch_y"}, {"dark-link", "appearance_diagnostics"},
    {"qol", "song_touch"}, {"qol", "minigame_touch"}, {"auto-tracker", "watch"}, {"hd-minimap", "debug"},
};
bool hidden(const Mod& m, const Option& o) {
    if (o.hidden || (o.type != "bool" && o.type != "enum" && o.type != "number")) return true;
    for (const Hide& h : kHide)
        if (m.id == h.mod && (!std::strcmp(h.option, "*") || o.id == h.option)) return true;
    return false;
}
struct Name { const char* value; const char* shown; };
constexpr Name kNames[] = {{"left", "D-pad Left"}, {"right", "D-pad Right"}, {"up", "D-pad Up"}, {"down", "D-pad Down"}, {"l3", "Left stick click"},
                           {"r3", "Right stick click"}, {"none", "None"}, {"vector", "Vector"}, {"original", "Original"}, {"camera", "Camera"}, {"link", "Link"}};
std::string shown_value(const std::string& v) {
    for (const Name& n : kNames)
        if (v == n.value) return n.shown;
    return v;
}
// a mod's own live switch ("Enable Enemy HP Bars"): with it the page's On / Off applies at once
Option* live_switch(Mod& m) {
    for (Option& o : m.options)
        if (o.id == "enabled" && o.type == "bool" && o.live) return &o;
    return nullptr;
}
bool boolean(const Option& o) { return o.value.type == Value::Bool && o.value.boolean; }
void failed(const Mod& m, const std::string& error) {
    if (!error.empty()) LOG("[game-settings] %s: %s", m.id.c_str(), error.c_str());
}

void option_row(Mod& m, Option& o, const std::string& tab) {
    Item it;
    it.id = "builtin." + m.id + "." + o.id, it.tab = tab, it.owner = m.id;
    it.label = o.name, it.help = o.description;
    it.next_start = !o.live || !m.loaded;
    Mod* mod = &m;  // (list()'s entries never move)
    Option* op = &o;
    auto write = [mod, op](const Value& v) {
        std::string error;
        guestbuiltin::set_option(*mod, *op, v, true, error);
        failed(*mod, error);
    };
    if (o.type == "bool") {
        it.kind = Kind::Toggle;
        it.get = [op] {
            std::lock_guard lock(guestbuiltin::list_mutex());
            return boolean(*op) ? 1.0f : 0.0f;
        };
        it.set = [write](float v) { write(Value(v >= 0.5f)); };
    } else if (o.type == "enum") {
        it.kind = Kind::Choice;
        for (const std::string& c : o.choices) it.choices.push_back(shown_value(c));
        it.get = [op] {
            std::lock_guard lock(guestbuiltin::list_mutex());
            const auto at = std::find(op->choices.begin(), op->choices.end(), op->value.string());
            return at == op->choices.end() ? 0.0f : float(at - op->choices.begin());
        };
        it.set = [op, write](float v) {
            const size_t i = size_t(std::max(0L, std::lround(v)));
            if (i < op->choices.size()) write(Value(op->choices[i]));
        };
    } else {
        it.kind = Kind::Number;
        it.min = float(o.minimum), it.max = float(o.maximum);
        // (a wide range in single steps would take a minute to cross: about 60 steps from end to end at most)
        double step = o.step > 0 ? o.step : (o.maximum - o.minimum) / 20;
        for (const double k : {2.0, 5.0, 10.0, 20.0, 50.0}) {
            if ((o.maximum - o.minimum) / step <= 130) break;
            step = (o.step > 0 ? o.step : 1) * k;
        }
        it.step = float(step);
        it.get = [op] {
            std::lock_guard lock(guestbuiltin::list_mutex());
            return op->value.type == Value::Number ? float(op->value.number) : float(op->minimum);
        };
        it.set = [write](float v) { write(Value(double(v))); };
    }
    add(std::move(it));
}
}  // namespace

void register_switch_mods() {
    std::lock_guard lock(guestbuiltin::list_mutex());
    for (Mod& m : guestbuiltin::list()) {
        const std::string tab = "mod:" + m.id;
        Item it;
        it.id = "builtin." + m.id, it.tab = "mods", it.owner = m.id, it.label = m.name, it.kind = Kind::Toggle, it.opens = tab;
        for (const About& a : kAbout)
            if (m.id == a.id) it.help = a.help;
        Mod* mod = &m;
        Option* own = live_switch(m);
        const bool at_once = own && m.loaded;
        it.next_start = !at_once;
        if (!m.status.empty()) it.help = "Not running: " + m.status + ".";
        it.get = [mod, own] {
            std::lock_guard held(guestbuiltin::list_mutex());
            return mod->enabled && (!own || boolean(*own)) ? 1.0f : 0.0f;
        };
        it.set = [mod, own, at_once](float v) {
            const bool on = v >= 0.5f;
            std::string error;
            if (own && (at_once || on)) guestbuiltin::set_option(*mod, *own, Value(on), true, error);
            if (!at_once || on) guestbuiltin::set_enabled(*mod, on, error);  // (off at once: loaded next time too, doing nothing)
            failed(*mod, error);
            LOG("[game-settings] %s %s%s", mod->id.c_str(), on ? "on" : "off", at_once ? "" : " (from the next start)");
        };
        add(std::move(it));
        // its options, those of one section together in the manifest's order
        std::vector<Option*> rows;
        for (Option& o : m.options)
            if (&o != own && !hidden(m, o)) rows.push_back(&o);
        std::vector<std::string> sections;
        for (Option* o : rows)
            if (std::find(sections.begin(), sections.end(), o->section) == sections.end()) sections.push_back(o->section);
        for (const std::string& s : sections)
            for (Option* o : rows)
                if (o->section == s) option_row(m, *o, tab);
    }
}
}  // namespace game_settings
#endif
