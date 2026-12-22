// SPDX-License-Identifier: MPL-2.0
// Link's appearance (runtime/src/mods/link_appearance.h): the record, the presets, the save's story block
// records, each save file's look (load, change, save, a new game, the page's preview), the colour page's
// input, and the irises' endpoint labels on synthetic BC blocks. Nothing of the game is used.
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "link_appearance.h"
#include "link_appearance_page.h"
#include "ui_skin.h"
#include "game_look.h"
#include "link_masks.h"
#include "link_model.h"
#include "story_block.h"
#include "story_mail_book.h"

void log_msg(const char* fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vfprintf(stdout, fmt, a);
    va_end(a);
    fputc('\n', stdout);
}

namespace la = link_appearance;
using la::Look;
using la::Slot;
using game_settings_page::Sound;

static int g_checks = 0;
#define CHECK(x) (g_checks++, (x) ? (void)0 : (fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x), std::abort()))

static void record() {
    Look empty;
    auto e = la::encode(empty);
    CHECK(e.size() == 3 && e[0] == 1 && e[1] == 0 && e[2] == 0);
    Look back;
    CHECK(la::decode(e.data(), e.size(), back) && back.empty());

    Look l;
    l.put(Slot::kHair, 0x2B2A30), l.put(Slot::kTunic, 0xE52B36), l.put(Slot::kBuckle, 0xC8CCD4);
    auto r = la::encode(l);
    CHECK(r.size() == 3 + 9);
    CHECK(la::decode(r.data(), r.size(), back) && back == l);
    // every slot: the largest record
    Look all;
    for (int i = 0; i < la::kSlots; i++) all.put(Slot(i), 0x010203u * uint32_t(i + 1));
    r = la::encode(all);
    CHECK(r.size() == la::kMaxRecord);
    CHECK(la::decode(r.data(), r.size(), back) && back == all);
    // refused: another version, an unknown slot bit, short or long records, null
    std::vector<uint8_t> bad = la::encode(l);
    bad[0] = 2;
    CHECK(!la::decode(bad.data(), bad.size(), back) && back.empty());
    bad = la::encode(l), bad[1] |= 0x80;
    CHECK(!la::decode(bad.data(), bad.size(), back));
    bad = la::encode(l), bad.pop_back();
    CHECK(!la::decode(bad.data(), bad.size(), back));
    bad = la::encode(l), bad.push_back(0);
    CHECK(!la::decode(bad.data(), bad.size(), back));
    CHECK(!la::decode(nullptr, 0, back));
    // equality ignores the colours of slots that are not set
    Look a, b;
    a.put(Slot::kSkin, 0x123456), a.clear(Slot::kSkin);
    CHECK(a == b && a.empty());
    // text
    CHECK(la::to_text(l) == "hair=2B2A30,tunic=E52B36,buckle=C8CCD4");
    Look t;
    CHECK(la::from_text("tunic=e52b36, hair=2B2A30", t) == false);  // (no spaces)
    CHECK(la::from_text("tunic=e52b36,hair=2B2A30,buckle=C8CCD4", t) && t == l);
    CHECK(!la::from_text("cape=FFFFFF", t));
    CHECK(!la::from_text("hair=FFF", t));
    CHECK(la::from_text("", t) && t.empty());
}

static void presets() {
    std::set<std::string> ids;
    for (int i = 0; i < la::kSlots; i++) {
        const Slot s = Slot(i);
        Slot back;
        CHECK(la::slot_of(la::slot_id(s), back) && back == s);
        ids.insert(la::slot_id(s));
        const auto& p = la::presets(s);
        CHECK(p.size() >= 5 && std::string(p[0].name) == "Original" && p[0].rgb == 0);
        std::set<uint32_t> colours;
        for (size_t k = 1; k < p.size(); k++) {
            CHECK(p[k].rgb && p[k].rgb <= 0xFFFFFF);
            CHECK(colours.insert(p[k].rgb).second);  // each colour once per area
            Look l;
            l.put(s, p[k].rgb);
            CHECK(la::preset_index(l, s) == int(k));
        }
        Look custom;
        custom.put(s, 0x010203);
        CHECK(la::preset_index(custom, s) == -1 && la::preset_index(Look{}, s) == 0);
        CHECK(!la::parts_of(s).empty());
        for (uint8_t part : la::parts_of(s)) CHECK(part > 0 && part < link_masks::kParts);
    }
    CHECK(ids.size() == size_t(la::kSlots));
}

static void areas() {
    std::vector<uint8_t> area(story_block::kAreaSize, 0);
    CHECK(la::read_area(area.data()).empty());
    // other records stay: two quest steps around ours (this fork has no long name records)
    story_mail::Book book(area.data(), story_block::kAreaRecords);
    CHECK(book.set(story_mail::kRecordQuest, 0x1234, 3));
    CHECK(book.set(story_mail::kRecordQuest, 0x1235, 9));
    Look l;
    l.put(Slot::kEyes, 0x2F6FD8), l.put(Slot::kSkin, 0xE2B07A);
    CHECK(la::write_area(area.data(), l));
    CHECK(la::read_area(area.data()) == l);
    CHECK(book.get(story_mail::kRecordQuest, 0x1234) == 3 && book.get(story_mail::kRecordQuest, 0x1235) == 9);
    // another look over it; then none: our records go, the others stay
    Look m;
    m.put(Slot::kTunic, 0x34343C);
    CHECK(la::write_area(area.data(), m) && la::read_area(area.data()) == m);
    CHECK(la::write_area(area.data(), Look{}) && la::read_area(area.data()).empty());
    unsigned ours = 0;
    for (unsigned r = 0; r < story_block::kAreaRecords; r++) ours += book.record_kind(r) == story_mail::kRecordAppearance;
    CHECK(ours == 0 && book.get(story_mail::kRecordQuest, 0x1234) == 3);
    // no room: false and nothing half written
    std::vector<uint8_t> full(story_block::kAreaSize, 0);
    story_mail::Book fb(full.data(), story_block::kAreaRecords);
    for (unsigned k = 0; fb.free_records() > 3; k++) CHECK(fb.set(story_mail::kRecordQuest, uint16_t(k + 1), 1));
    CHECK(!la::write_area(full.data(), l));
    CHECK(la::read_area(full.data()).empty());
    // data this port did not write (no header): left alone
    std::vector<uint8_t> foreign(story_block::kAreaSize, 0);
    foreign[0] = 0x77, foreign[9] = 1;
    CHECK(!la::write_area(foreign.data(), l) && foreign[0] == 0x77);
    // a damaged record (a byte missing): no look
    CHECK(la::write_area(area.data(), l));
    CHECK(book.erase(story_mail::kRecordAppearance, 4));
    CHECK(la::read_area(area.data()).empty());
}

static void save_files() {
    // cking.sav's block: file 1 with a look, file 2 without
    std::vector<uint8_t> payload(story_block::kPayloadSize, 0);
    Look one;
    one.put(Slot::kHair, 0x6E4626);
    CHECK(la::write_area(payload.data(), one));
    la::loaded(payload.data());
    CHECK(la::store::frame(0, false) == one && la::current() == one && la::current_file() == 0);
    CHECK(la::store::frame(1, false).empty());
    CHECK(la::store::frame(-1, false).empty() && la::current().empty());
    std::string why;
    CHECK(!la::set_current(one, why) && !why.empty());
    // a change in file 2, kept in the save when the game writes it
    la::store::frame(1, false);
    Look two;
    two.put(Slot::kTunic, 0xE52B36), two.put(Slot::kEyes, 0x3FA34D);
    CHECK(la::set_current(two, why) && la::current() == two);
    std::vector<uint8_t> areas(story_block::kPayloadSize, 0);
    la::written(areas.data());
    CHECK(la::read_area(areas.data()) == one);
    CHECK(la::read_area(areas.data() + story_block::kAreaSize) == two);
    CHECK(la::read_area(areas.data() + 2 * story_block::kAreaSize).empty());
    // read back (another session)
    la::loaded(nullptr);
    CHECK(la::store::frame(1, false).empty());
    la::loaded(areas.data());
    CHECK(la::store::frame(1, false) == two);
    // the page's preview is shown, the file's look stays until the page keeps it
    Look pv;
    pv.put(Slot::kBoots, 0x2E2A28);
    la::store::preview(true, pv);
    CHECK(la::store::frame(1, false) == pv && la::shown() == pv && la::current() == two);
    la::store::preview(false, {});
    CHECK(la::store::frame(1, false) == two && la::shown() == two);
    // a new game in file 1 (its saved look): Link's own colours, once; a look chosen then stays
    CHECK(la::store::frame(0, true).empty());
    CHECK(la::set_current(pv, why));
    CHECK(la::store::frame(0, true) == pv);
    // the new game saved: written with its new look
    la::written(areas.data());
    CHECK(la::read_area(areas.data()) == pv);
    // no save file: nothing written that wasn't there; a file without a look keeps no record
    la::loaded(nullptr);
    std::vector<uint8_t> none(story_block::kPayloadSize, 0);
    la::written(none.data());
    CHECK(story_block::all_zero(none.data(), none.size()));
}

static void mixer();
static void outfit_edits();
static void skins();
static void own_pictures();
// a press and its release on the page
static void in_page(link_appearance::page::Page& p, uint32_t button) {
    game_settings_page::Input in;
    in.dt = 1.0f / 60;
    in.buttons = button;
    p.input(in);
    in.buttons = 0;
    p.input(in);
}
// (Dec 13 2026) Hero's Clothes: always the first outfit, the game's own colours; A wears it at once (no options to
// change, rename or delete it); it doesn't count toward the 16, and its name is the page's text
static void heros_clothes() {
    namespace gsp = game_settings_page;
    namespace pg = la::page;
    pg::Page p;
    Look teal;
    teal.put(Slot::kTunic, 0x4A8C6E);
    p.outfits = {pg::Page::heros_clothes(), {"Teal", teal}};
    CHECK(p.outfits[0].fixed && p.outfits[0].look.empty() && !p.outfits[1].fixed);
    CHECK(p.own_outfits() == 1 && p.can_add());
    gsp::Input in;
    in.dt = 1.0f / 60;
    auto press = [&](uint32_t b) {
        in.buttons = b;
        pg::Action a = p.input(in);
        in.buttons = 0;
        pg::Action r = p.input(in);
        if (r.closed) a = r;
        return a;
    };
    p.open(teal);
    in.buttons = 0, p.input(in);
    press(gsp::kPadR);
    CHECK(p.tab() == pg::kOutfitsTab && p.row() == 1);  // the worn outfit's row
    press(gsp::kPadUp);
    CHECK(p.row() == 0);
    // (Dec 20 2026) A: its options, only Wear enabled; A on Wear puts it on
    pg::Action a = press(gsp::kPadA);
    CHECK(!a.changed && p.menu() == 0 && p.option() == pg::kWearOption);
    a = press(gsp::kPadA);
    CHECK(a.changed && p.look().empty() && p.menu() == -1 && p.outfit_index() == 0 && p.worn() == 0);
    // again: already worn, Wear disabled
    press(gsp::kPadA);
    a = press(gsp::kPadA);
    CHECK(a.sound == Sound::Blocked && p.menu() == 0);
    press(gsp::kPadB);
    // its row shows the page's name for it (layout.json's text-heros-clothes) and a plate of colour dots
    p.texts.heros_clothes = "Hero Garb";
    {
        bool named = false;
        size_t dots = 0;
        for (const auto& c : p.draw()) {
            named |= c.text.find("Hero Garb") != std::string::npos;
            dots += c.kind == gsp::Command::Circle || c.kind == gsp::Command::CircleOutline;
        }
        CHECK(named && dots >= size_t(la::kSlots));
    }
    // the player's outfit still has its options
    press(gsp::kPadDown);
    press(gsp::kPadA);
    CHECK(p.menu() == 1);
    press(gsp::kPadB);
    // 16 of the player's own: Hero's Clothes doesn't count
    while (p.own_outfits() < la::page::kMaxOutfits) p.outfits.push_back({"X", teal});
    CHECK(int(p.outfits.size()) == la::page::kMaxOutfits + 1 && !p.can_add());
}

// (Dec 20 2026) the button hints: each word centred under its glyph (hint-text-x moves them all); hint-r-x moves Rotate
static void hint_shift() {
    namespace pg = la::page;
    pg::Page p;
    p.open(Look{});
    auto word_x = [&](const std::string& w) {
        for (const auto& c : p.draw())
            if (c.kind == game_settings_page::Command::Text && c.text.find(w) != std::string::npos) return c.x;
        return -1.0f;
    };
    const float before = word_x(p.texts.turn);
    CHECK(before > 0 && word_x(p.texts.pick) > 0 && word_x(p.texts.exit) > 0);
    auto& L = pg::layout();
    bool found = false;
    for (const auto& k : pg::layout_keys()) found |= std::string(k.key) == "hint-r-x";
    CHECK(found);
    L.hint_r_x += 12;
    CHECK(std::fabs(word_x(p.texts.turn) - (before + 12)) < 0.01f);
    L.hint_r_x -= 12;
}

static void page() {
    namespace gsp = game_settings_page;
    namespace pg = la::page;
    pg::Page p;
    Look start;
    start.put(Slot::kTunic, 0xE52B36);  // a preset (Red)
    gsp::Input in;
    in.dt = 1.0f / 60;
    auto press = [&](uint32_t b) {
        in.buttons = b;
        pg::Action a = p.input(in);
        in.buttons = 0;
        pg::Action r = p.input(in);  // (released)
        if (r.closed) a = r;
        return a;
    };
    // A held from the talk: ignored until released
    in.buttons = gsp::kPadA;
    p.open(start);
    CHECK(p.is_open() && p.input(in).sound == Sound::None && p.look() == start);
    in.buttons = 0, p.input(in);
    // (Dec 5 2026) the Colors tab first, on hair
    CHECK(p.tab() == pg::kColorsTab && p.row() == int(Slot::kHair));
    // (Dec 9 2026, Custom Looks) Left / Right do nothing on the rows
    pg::Action a = press(gsp::kPadRight);
    CHECK(!a.changed && !p.look().has(Slot::kHair));
    press(gsp::kPadLeft);
    CHECK(!p.look().has(Slot::kHair));
    // the mixer changes the tunic: A, Right, A keeps it
    while (p.row() != int(Slot::kTunic)) press(gsp::kPadDown);
    press(gsp::kPadA);
    CHECK(p.mixing());
    press(gsp::kPadRight);
    press(gsp::kPadA);
    CHECK(!p.mixing() && p.look().colour(Slot::kTunic) != 0xE52B36);
    // (Dec 21 2026) B with changes unsaved asks first: "You have unsaved changes!", "Stay" chosen; nothing changes yet
    const Look mixed = p.look();
    a = press(gsp::kPadB);
    CHECK(p.quitting() && p.quit_option() == pg::Page::kQuitStay && !a.closed && !a.changed && p.is_open());
    CHECK(a.sound == Sound::Decide && p.look() == mixed);
    {
        // the page stays drawn, darkened; the hints, the panel, the words and both buttons over the darkness
        const auto d = p.draw();
        size_t dim = 0, ask = 0, save = 0, stay = 0, hint = 0, hints = 0, areas = 0;
        for (size_t i = 0; i < d.size(); i++) {
            const auto& c = d[i];
            if (c.kind == gsp::Command::Rect && c.rgba == 0x00000080) dim = i;
            if (c.kind != gsp::Command::Text) continue;
            if (c.text.find("You have unsaved changes!") != std::string::npos) ask = i;
            if (c.text.find("Save & Exit") != std::string::npos) save = i;
            if (c.text.find("Stay") != std::string::npos) stay = i;
            if (c.text.find(p.texts.turn) != std::string::npos) hint = i, hints++;
            areas += c.text.find("Trousers") != std::string::npos;
        }
        CHECK(p.a_word() == "Pick" && p.b_word() == "Stay");  // (what A and B do now)
        CHECK(dim && hint > dim && ask > hint && save > ask && stay > save && hints == 1 && areas == 1);
    }
    // B in the popup is "Stay": the colours stay, the page open on the same row
    a = press(gsp::kPadB);
    CHECK(!p.quitting() && !a.closed && p.is_open() && p.look() == mixed && p.row() == int(Slot::kTunic));
    CHECK(a.sound == Sound::Cancel);
    // A on "Stay" too
    press(gsp::kPadB);
    a = press(gsp::kPadA);
    CHECK(!p.quitting() && !a.closed && p.look() == mixed);
    CHECK(p.a_word() == "Pick" && p.b_word() == "Exit");
    // Left / Right go between the two; Up / Down and L / R do nothing, the list underneath doesn't move
    press(gsp::kPadB);
    press(gsp::kPadLeft);
    CHECK(p.quit_option() == pg::Page::kQuitSave && p.row() == int(Slot::kTunic));
    press(gsp::kPadLeft);
    CHECK(p.quit_option() == pg::Page::kQuitStay);
    press(gsp::kPadUp), press(gsp::kPadR);
    CHECK(p.quit_option() == pg::Page::kQuitStay && p.tab() == pg::kColorsTab && p.quitting());
    // Save & Exit with none worn: the name is asked; cancelled: the popup again, nothing saved
    CHECK(p.worn() < 0);
    press(gsp::kPadRight);
    a = press(gsp::kPadA);
    CHECK(a.ask_name && !a.closed && p.asking());
    a = p.named(false, "");
    CHECK(!a.closed && !a.outfits_changed && p.quitting() && !p.asking() && p.is_open() && p.look() == mixed);
    // named: a new outfit, and out with the look kept
    press(gsp::kPadA);
    a = p.named(true, "Mixed");
    CHECK(a.closed && a.keep && a.outfits_changed && !a.changed && !p.is_open() && !p.quitting());
    CHECK(p.look() == mixed && p.outfits.back().name == "Mixed" && p.outfits.back().look == mixed);
    // his outfit worn and changed: Save & Exit writes over it, no name asked
    p.open(mixed);
    in.buttons = 0, p.input(in);
    CHECK(p.worn() == int(p.outfits.size()) - 1);
    press(gsp::kPadA), press(gsp::kPadRight), press(gsp::kPadA);
    const Look again = p.look();
    CHECK(again != mixed && p.asks_on_exit());
    press(gsp::kPadB), press(gsp::kPadLeft);
    a = press(gsp::kPadA);
    CHECK(a.closed && a.keep && a.outfits_changed && !a.ask_name && p.outfits.back().look == again && p.look() == again);
    // nothing changed: B closes at once, the look kept
    p.open(again);
    in.buttons = 0, p.input(in);
    a = press(gsp::kPadB);
    CHECK(a.closed && a.keep && !a.changed && !p.quitting() && p.look() == again);
    // out without saving: Reset, then B
    p.open(again);
    in.buttons = 0, p.input(in);
    press(gsp::kPadA), press(gsp::kPadRight), press(gsp::kPadA);
    CHECK(p.asks_on_exit());
    press(gsp::kPadUp);
    CHECK(p.button() == pg::kResetButton);
    press(gsp::kPadA);
    a = press(gsp::kPadB);
    CHECK(a.closed && p.look() == again && p.outfits.back().look == again);
    // a full list and none worn: nothing Save could do, so B closes at once and the colours stay on Link
    p.outfits.clear();
    while (int(p.outfits.size()) < pg::kMaxOutfits) p.outfits.push_back({"More", again});
    p.open(start);
    in.buttons = 0, p.input(in);
    press(gsp::kPadA), press(gsp::kPadRight), press(gsp::kPadA);
    const Look full = p.look();
    CHECK(full != start);
    a = press(gsp::kPadB);
    CHECK(a.closed && a.keep && p.look() == full);
    // touch: a tap on Save & Exit
    p.outfits.clear();
    p.open(start);
    in.buttons = 0, p.input(in);
    press(gsp::kPadA), press(gsp::kPadRight), press(gsp::kPadA), press(gsp::kPadB);
    CHECK(p.quitting());
    in.touch = true, in.x = pg::Page::quit_bx(0) + 20, in.y = pg::Page::quit_by() + 10;
    p.input(in);
    in.touch = false;
    a = p.input(in);
    CHECK(a.ask_name && p.quit_option() == pg::Page::kQuitSave);
    p.named(false, "");
    p.outfits.clear();
    // the question is gone when the page opens again
    p.open(start);
    CHECK(!p.quitting());
    // (Dec 20 2026) wrapping: Save above Reset above the list. Up from the first row: Reset, then Save; Down from
    // Save: Reset, then the first row; the last area's Down: Save
    p.open(start);
    in.buttons = 0, p.input(in);
    press(gsp::kPadUp);
    CHECK(p.row() == pg::kButtonsRow && p.button() == pg::kResetButton);
    press(gsp::kPadUp);
    CHECK(p.row() == pg::kButtonsRow && p.button() == pg::kDoneButton);
    press(gsp::kPadDown);
    CHECK(p.row() == pg::kButtonsRow && p.button() == pg::kResetButton);
    press(gsp::kPadDown);
    CHECK(p.row() == 0);
    for (int i = 0; i < la::kSlots; i++) press(gsp::kPadDown);
    CHECK(p.row() == pg::kButtonsRow && p.button() == pg::kDoneButton);
    // Left / Right do nothing on the buttons now
    press(gsp::kPadLeft);
    CHECK(p.button() == pg::kDoneButton);
    press(gsp::kPadDown);
    CHECK(p.button() == pg::kResetButton && !p.can_reset());
    // (Dec 13 2026) Reset with nothing changed since the page opened: refused
    a = press(gsp::kPadA);
    CHECK(a.sound == Sound::Blocked && !a.changed && p.look() == start);
    // after a change, Reset puts back the colours the page opened with (not the game's own); again: refused
    press(gsp::kPadDown);
    CHECK(p.row() == 0);
    press(gsp::kPadA), press(gsp::kPadRight), press(gsp::kPadA);
    CHECK(p.look() != start && p.look().has(Slot::kHair) && p.can_reset());
    press(gsp::kPadUp);
    CHECK(p.row() == pg::kButtonsRow && p.button() == pg::kResetButton);
    a = press(gsp::kPadA);
    CHECK(a.changed && a.sound == Sound::Change && p.look() == start && !p.look().empty());
    a = press(gsp::kPadA);
    CHECK(a.sound == Sound::Blocked);
    // (Dec 20 2026) Save no longer closes the page: it keeps the look as a new outfit (the keyboard asks its name),
    // the page staying on its tab; the Now Editing banner then shows the name
    {
        const size_t had = p.outfits.size();
        CHECK(p.editing_name() == p.texts.new_look);  // `start` is no outfit
        press(gsp::kPadUp);
        CHECK(p.button() == pg::kDoneButton);
        a = press(gsp::kPadA);
        CHECK(!a.closed && a.ask_name && p.asking());
        a = p.named(true, "Mine");
        CHECK(a.outfits_changed && p.outfits.size() == had + 1 && p.tab() == pg::kColorsTab && p.row() == pg::kButtonsRow);
        CHECK(p.editing_name() == "Mine");
        a = press(gsp::kPadA);  // already an outfit: nothing to save
        CHECK(a.sound == Sound::Blocked && !a.ask_name);
        p.outfits.resize(had);
    }
    // the Now Editing name: Hero's Clothes for the game's own colours; (Dec 20 2026) still Hero's Clothes after a
    // change, the change counted as unsaved; Save keeps it as a new outfit (never over Hero's Clothes)
    {
        const auto keep = p.outfits;
        p.outfits = {pg::Page::heros_clothes()};
        p.open(Look{});
        CHECK(p.editing_name() == p.texts.heros_clothes && !p.can_save() && !p.can_reset() && p.unsaved() == 0);
        in.buttons = 0, p.input(in);
        press(gsp::kPadA), press(gsp::kPadRight), press(gsp::kPadA);
        CHECK(p.editing_name() == p.texts.heros_clothes && p.can_save() && !p.save_over() && p.can_reset() && p.unsaved() == 1);
        p.outfits = keep;
    }
    // turning: the right stick only (L / R are the tabs)
    p.open(Look{});
    in.buttons = 0, p.input(in);
    p.set_right_stick(-0.9f);
    CHECK(p.input(in).turn < -0.8f);
    p.set_right_stick(0.1f);  // (dead zone)
    in.buttons = gsp::kPadR;
    a = p.input(in);
    CHECK(a.turn == 0.0f && p.tab() == pg::kOutfitsTab);
    in.buttons = 0, p.input(in);
    in.buttons = gsp::kPadL, p.input(in);
    in.buttons = 0, p.input(in);
    CHECK(p.tab() == pg::kColorsTab);
    // touch: a tap on hair's value box opens the mixer (B puts it back)
    in.touch = true, in.x = pg::kValueX + pg::kValueW - 10, in.y = pg::list_y(0) + 10;
    p.input(in);
    in.touch = false;
    a = p.input(in);
    CHECK(p.mixing() && p.look().has(Slot::kHair));
    press(gsp::kPadA);
    CHECK(!p.mixing());
    // drawing: the window, the tabs, a row per area, the buttons, the prompts at the top right, the cursor
    {
        const auto cmds = p.draw();
        unsigned texts = 0, tabs = 0, plates = 0;
        bool window = false, cursor = false, colors = false, outfits_tab = false, done = false, back_right = false;
        for (const auto& c : cmds) {
            texts += c.kind == gsp::Command::Text;
            window |= c.kind == gsp::Command::Picture && c.text.rfind("nb:window@", 0) == 0;
            cursor |= c.kind == gsp::Command::Picture && c.text.rfind("nb:cursor@", 0) == 0;
            tabs += c.kind == gsp::Command::Picture && c.text.rfind("nb:tab", 0) == 0 && c.y < pg::kListY;
            plates += c.kind == gsp::Command::Picture && c.text.rfind("nb:plate", 0) == 0 && c.y < pg::kListY;
            colors |= c.kind == gsp::Command::Text && c.text.find("COLORS") != std::string::npos;  // (Dec 20 2026) COLORS
            outfits_tab |= c.kind == gsp::Command::Text && c.text.find("OUTFITS") != std::string::npos;
            done |= c.kind == gsp::Command::Text && c.text.find("Save") != std::string::npos && c.y < pg::kListY;
            back_right |= c.kind == gsp::Command::Text && c.text.find("Back") != std::string::npos;  // (Dec 9 2026: no prompts)
            CHECK(c.x >= pg::kWinX - 10 && c.x <= 1280);  // all on the right side
            CHECK(c.y >= pg::kWinY - 30 && c.y <= pg::kWinY + pg::kWinH + 10);  // (Dec 20 2026) the tabs reach above the top
        }
        // (Dec 20 2026) both tabs' banners; Save and Reset beside the Now Editing banner (above the list)
        CHECK(window && cursor && tabs == 2 && plates == 2 && colors && outfits_tab && done && !back_right);
        CHECK(texts >= unsigned(la::kSlots) * 2 + 6);
    }
    // (Dec 9 2026, Custom Looks) no Back prompt to tap: B (Dec 21 2026: nothing changed, straight out)
    p.open(Look{});
    in.buttons = 0, p.input(in);
    CHECK(!p.asks_on_exit());
    a = press(gsp::kPadB);
    CHECK(a.closed && a.keep);
    // (this fork) outfits on their own tab: A wears one (refused when already worn), its plate lit; the tab opens on
    // the outfit worn; a changed area makes the look no outfit's
    pg::Outfit teal{"Teal", {}}, shadow{"Shadow", {}};
    for (int i = 0; i < la::kSlots; i++) teal.look.put(Slot(i), 0x4A8C6E), shadow.look.put(Slot(i), 0x3A3A3A);
    p.outfits = {teal, shadow};
    p.open(Look{});
    in.buttons = 0, p.input(in);
    press(gsp::kPadR);
    CHECK(p.tab() == pg::kOutfitsTab && p.row() == 0 && p.rows() == 3 && p.new_row() == 2);
    // (Dec 6 2026) A opens the outfit's options (Wear first); A again wears it and goes back to the list
    a = press(gsp::kPadA);
    CHECK(p.menu() == 0 && p.option() == pg::kWearOption && !a.changed);
    a = press(gsp::kPadA);
    CHECK(a.changed && p.look() == teal.look && p.outfit_index() == 0 && p.menu() == -1);
    press(gsp::kPadA);
    a = press(gsp::kPadA);
    CHECK(!a.changed && a.sound == Sound::Blocked && p.menu() == 0);
    a = press(gsp::kPadB);
    CHECK(p.menu() == -1 && a.sound == Sound::Cancel && !a.closed);
    press(gsp::kPadDown), press(gsp::kPadA), press(gsp::kPadA);
    CHECK(p.look() == shadow.look && p.outfit_index() == 1);
    press(gsp::kPadDown);
    CHECK(p.row() == p.new_row());
    press(gsp::kPadDown);
    CHECK(p.row() == pg::kButtonsRow && p.button() == pg::kDoneButton);
    press(gsp::kPadDown), press(gsp::kPadDown);  // (Dec 20 2026) Save, Reset, then the first row
    CHECK(p.row() == 0);
    // Left / Right do nothing on an outfit row
    a = press(gsp::kPadRight);
    CHECK(!a.changed && p.look() == shadow.look);
    {
        bool named = false, lit = false;
        unsigned chips = 0;
        for (const auto& c : p.draw()) {
            named |= c.kind == gsp::Command::Text && c.text.find("Teal") != std::string::npos;
            // (Dec 20 2026, his Outfits mockup) no pictures: the worn row's green strip; circles only on the chosen row
            // (Teal) and the worn row (Shadow), no plates
            lit |= c.kind == gsp::Command::Rect && c.rgba == 0xACD869FF && c.y > p.row_y(1) - 10 && c.y < p.row_y(2);
            chips += c.kind == gsp::Command::Circle && c.y >= p.row_y(0) && c.y < p.row_y(2);  // (the rows', not the hints')
        }
        CHECK(named && lit && chips == unsigned(la::kSlots) * 2 * 2);  // (each circle: its shade and itself)
    }
    press(gsp::kPadL);
    press(gsp::kPadA), press(gsp::kPadRight), press(gsp::kPadA);  // hair mixed (Dec 9 2026: the mixer, not Right)
    CHECK(p.outfit_index() == -1 && p.look().colour(Slot::kTunic) == 0x3A3A3A);
    press(gsp::kPadR);
    CHECK(p.row() == 1 && p.worn() == 1 && p.unsaved() == 1 && p.save_over() && p.can_save());  // (Dec 20 2026) Shadow still worn, a change unsaved
    // a tap on the Outfits tab's first row wears it
    press(gsp::kPadL);
    in.touch = true, in.x = pg::tab_box(1, false).x + 20, in.y = 20;  // (Dec 20 2026) the not-shown tab, its top above the screen
    p.input(in);
    in.touch = false, p.input(in);
    CHECK(p.tab() == pg::kOutfitsTab);
    in.touch = true, in.x = pg::kRowX + 30, in.y = p.row_y(0) + 20;
    p.input(in);
    in.touch = false;
    a = p.input(in);
    CHECK(p.menu() == 0);
    in.touch = true, in.x = p.option_bx(pg::kWearOption) + 10, in.y = p.option_by() + 10;  // (Dec 20 2026) the Wear button
    p.input(in);
    in.touch = false;
    a = p.input(in);
    CHECK(a.changed && p.look() == teal.look && p.menu() == -1);
    a = press(gsp::kPadB);  // (Dec 21 2026) an outfit put on is nothing unsaved: straight out, wearing it
    CHECK(a.closed && a.keep && p.look() == teal.look);
    outfit_edits();
    // many outfits scroll: the 10th is reachable and drawn, the 1st no longer
    p.outfits.clear();
    for (int i = 0; i < 10; i++) {
        pg::Outfit o{"Outfit " + std::to_string(i + 1), {}};
        o.look.put(Slot::kHair, uint32_t(0x101010 * (i + 1)));
        p.outfits.push_back(o);
    }
    p.open(Look{});
    in.buttons = 0, p.input(in);
    press(gsp::kPadR);
    for (int i = 0; i < 9; i++) press(gsp::kPadDown);
    CHECK(p.row() == 9 && p.rows() == 11);
    {
        bool tenth = false, first = false;
        for (const auto& c : p.draw()) {
            tenth |= c.kind == gsp::Command::Text && c.text.find("Outfit 10") != std::string::npos;
            first |= c.kind == gsp::Command::Text && c.text.find("Outfit 1") != std::string::npos && c.text.find("Outfit 10") == std::string::npos;
            CHECK(c.y <= pg::kWinY + pg::kWinH + 10);
        }
        CHECK(tenth && !first);
    }
    // no outfits: only "New outfit"; with the game's own look (nothing to keep) A is refused
    p.outfits.clear();
    p.open(Look{});
    in.buttons = 0, p.input(in);
    press(gsp::kPadR);
    CHECK(p.rows() == 1 && p.new_row() == 0);
    a = press(gsp::kPadA);
    CHECK(a.sound == Sound::Blocked && !a.ask_name);
    {
        bool row = false;
        for (const auto& c : p.draw()) row |= c.kind == gsp::Command::Text && c.text.find("+ Add new outfit") != std::string::npos;
        CHECK(row);
    }
    mixer();
    skins();
}

// (Dec 6 2026) outfits made, saved over, renamed and deleted on the page
static void outfit_edits() {
    namespace gsp = game_settings_page;
    namespace pg = la::page;
    pg::Page p;
    gsp::Input in;
    in.dt = 1.0f / 60;
    auto press = [&](uint32_t b) {
        in.buttons = b;
        pg::Action a = p.input(in);
        in.buttons = 0;
        p.input(in);
        return a;
    };
    Look red, blue;
    red.put(Slot::kTunic, 0xC03030), blue.put(Slot::kTunic, 0x3030C0);
    p.outfits = {{"Outfit 1", red}};
    p.open(blue);
    in.buttons = 0, p.input(in);
    press(gsp::kPadR);
    // New outfit: asks for a name ("Outfit 2": the first free one); the page waits for the answer
    press(gsp::kPadDown);
    CHECK(p.row() == 1 && p.row() == p.new_row());
    pg::Action a = press(gsp::kPadA);
    CHECK(a.ask_name && a.name_initial == "Outfit 2" && p.asking());
    a = press(gsp::kPadDown);
    CHECK(a.sound == Sound::None && p.row() == 1);  // nothing while asking
    a = p.named(true, "  Blue Hero  ");
    CHECK(a.outfits_changed && !p.asking() && p.outfits.size() == 2 && p.outfits[1].name == "Blue Hero" && p.outfits[1].look == blue);
    CHECK(p.row() == 1 && p.outfit_index() == 1);
    // a cancelled or empty name changes nothing
    press(gsp::kPadDown), a = press(gsp::kPadA);
    CHECK(a.ask_name && a.name_initial == "Outfit 2");
    a = p.named(false, "x");
    CHECK(!a.outfits_changed && p.outfits.size() == 2 && !p.asking());
    press(gsp::kPadA), a = p.named(true, "   ");
    CHECK(!a.outfits_changed && p.outfits.size() == 2);
    // a long name is cut to 14 characters (UTF-8 counted as characters)
    press(gsp::kPadA), a = p.named(true, "\xC3\xA9" + std::string(30, 'a'));
    CHECK(a.outfits_changed && p.outfits.size() == 3 && pg::utf8_length(p.outfits[2].name) == pg::kNameMax);
    // (Dec 20 2026) the new outfit is the one worn
    CHECK(p.row() == 2 && p.worn() == 2 && p.editing_name() == p.outfits[2].name && p.unsaved() == 0 && !p.can_save());
    // Recolor on "Outfit 1": worn at once, the Colors tab shown (Left / Right choose the buttons)
    press(gsp::kPadUp), press(gsp::kPadUp);
    CHECK(p.row() == 0);
    press(gsp::kPadA), press(gsp::kPadRight);
    CHECK(p.menu() == 0 && p.option() == pg::kRecolorOption);
    a = press(gsp::kPadA);
    CHECK(a.changed && p.look() == red && p.worn() == 0 && p.menu() == -1 && p.tab() == pg::kColorsTab && p.row() == 0);
    // a change on the Colors tab: still "Outfit 1", one change unsaved; Save writes it over Outfit 1 (no name asked)
    press(gsp::kPadA), press(gsp::kPadRight), press(gsp::kPadA);  // hair mixed
    CHECK(p.worn() == 0 && p.editing_name() == "Outfit 1" && p.unsaved() == 1 && p.save_over() && p.can_save());
    {
        bool count = false;
        for (const auto& c : p.draw()) count |= c.kind == gsp::Command::Text && c.text.find("1 color change") != std::string::npos;
        CHECK(count);
    }
    press(gsp::kPadUp), press(gsp::kPadUp);
    CHECK(p.row() == pg::kButtonsRow && p.button() == pg::kDoneButton);
    a = press(gsp::kPadA);
    CHECK(a.outfits_changed && !a.ask_name && p.outfits[0].look == p.look() && p.unsaved() == 0 && !p.can_save() && p.outfits.size() == 3);
    // on the Outfits tab (from Save: Down past Reset to the first row); Wear on the worn outfit, as it is, does nothing
    press(gsp::kPadR), press(gsp::kPadDown), press(gsp::kPadDown);
    CHECK(p.tab() == pg::kOutfitsTab && p.row() == 0);
    press(gsp::kPadA);
    CHECK(!p.option_enabled(pg::kWearOption) && p.option_enabled(pg::kRecolorOption));
    a = press(gsp::kPadA);
    CHECK(a.sound == Sound::Blocked && !a.changed && p.menu() == 0);
    press(gsp::kPadB);
    // Rename: asks with its name in the field
    press(gsp::kPadA), press(gsp::kPadRight), press(gsp::kPadRight);
    CHECK(p.option() == pg::kRenameOption);
    a = press(gsp::kPadA);
    CHECK(a.ask_name && a.name_initial == "Outfit 1" && p.menu() == -1);
    a = p.named(true, "Navy");
    CHECK(a.outfits_changed && p.outfits[0].name == "Navy" && p.outfits.size() == 3 && p.editing_name() == "Navy");
    // Delete: asks first, Keep chosen; Keep changes nothing, Delete removes it (Left from Wear wraps to Delete)
    press(gsp::kPadA), press(gsp::kPadLeft);
    CHECK(p.option() == pg::kDeleteOption);
    a = press(gsp::kPadA);
    CHECK(p.confirming() && p.option() == pg::kConfirmKeep && !a.outfits_changed);
    {
        bool ask = false, panel = false, dim = false;
        for (const auto& c : p.draw()) {
            ask |= c.kind == gsp::Command::Text && c.text.find("Delete this outfit?") != std::string::npos;
            panel |= c.kind == gsp::Command::Rect && c.rgba == 0xD3C2A4FF;  // (no options-panel.png here: its stand-in)
            dim |= c.kind == gsp::Command::Rect && c.rgba == 0x00000080;
        }
        CHECK(ask && panel && dim);
    }
    a = press(gsp::kPadA);
    CHECK(!p.confirming() && p.outfits.size() == 3 && !a.outfits_changed && p.menu() == 0);
    press(gsp::kPadA), press(gsp::kPadRight);
    CHECK(p.confirming() && p.option() == pg::kConfirmDelete);
    a = press(gsp::kPadA);
    CHECK(a.outfits_changed && p.outfits.size() == 2 && p.outfits[0].name == "Blue Hero" && p.menu() == -1);
    // the worn one deleted: none worn, the look stays on Link ("New Outfit"); Save then keeps it as a new outfit
    CHECK(p.worn() == -1 && p.editing_name() == p.texts.new_look && p.unsaved() == 0 && p.can_save() && !p.save_over());
    // the list is full at kMaxOutfits: no "New outfit" row
    while (int(p.outfits.size()) < pg::kMaxOutfits) p.outfits.push_back({"More", red});
    CHECK(p.new_row() == -1 && p.rows() == pg::kMaxOutfits);
    CHECK(p.named(true, "x").sound == Sound::Cancel);  // (nothing asked)
    // B on the delete question goes back to the options, B again to the list; the page itself stays open
    p.open(blue);
    in.buttons = 0, p.input(in);
    press(gsp::kPadR), press(gsp::kPadA), press(gsp::kPadLeft), press(gsp::kPadA);
    CHECK(p.confirming() && p.b_word() == "Back");
    a = press(gsp::kPadB);
    CHECK(!p.confirming() && p.menu() == 0 && !a.closed && p.a_word() == "Pick" && p.b_word() == "Back");
    a = press(gsp::kPadB);
    CHECK(p.menu() == -1 && !a.closed && p.is_open());
    // (Dec 20 2026) Hero's Clothes: its options too, only Wear enabled (Recolor, Rename and Delete disabled)
    {
        p.outfits = {pg::Page::heros_clothes(), {"Red", red}};
        p.open(red);
        in.buttons = 0, p.input(in);
        CHECK(p.worn() == 1);
        press(gsp::kPadR), press(gsp::kPadUp);
        CHECK(p.row() == 0);
        a = press(gsp::kPadA);
        CHECK(p.menu() == 0 && !a.changed && p.option_enabled(pg::kWearOption) && !p.option_enabled(pg::kRecolorOption) &&
              !p.option_enabled(pg::kRenameOption) && !p.option_enabled(pg::kDeleteOption));
        {
            unsigned off = 0;
            for (const auto& c : p.draw()) off += c.kind == gsp::Command::Text && c.rgba == p.colors.button_off && c.y > p.option_by() - 1;
            CHECK(off == 3);
        }
        press(gsp::kPadRight);
        a = press(gsp::kPadA);
        CHECK(a.sound == Sound::Blocked && p.menu() == 0 && p.tab() == pg::kOutfitsTab);
        press(gsp::kPadLeft);
        a = press(gsp::kPadA);
        CHECK(a.changed && p.look().empty() && p.worn() == 0 && p.menu() == -1 && p.editing_name() == p.texts.heros_clothes);
        // Reset puts back the look and the outfit worn when the page opened
        press(gsp::kPadUp);  // (Up from the first row: Reset)
        CHECK(p.row() == pg::kButtonsRow && p.button() == pg::kResetButton);
        a = press(gsp::kPadA);
        CHECK(a.changed && p.look() == red && p.worn() == 1);
        // the worn outfit is kept to the next opening while the look left on Link is still the same
        p.outfits[0] = pg::Page::heros_clothes();
        press(gsp::kPadDown);  // back to the list
        press(gsp::kPadL), press(gsp::kPadA), press(gsp::kPadRight), press(gsp::kPadA);  // hair mixed: Red, changed
        CHECK(p.worn() == 1 && p.unsaved() == 1);
        in.buttons = gsp::kPadPlus, p.input(in), in.buttons = 0, p.input(in);
        CHECK(!p.is_open());
        const Look left = p.look();
        p.open(left);
        CHECK(p.worn() == 1 && p.unsaved() == 1 && p.editing_name() == "Red");
        p.open(blue);
        CHECK(p.worn() == -1);
    }
}

// (Dec 5 2026) the colour mixer: A on an area opens it; (Dec 10 2026) hue 0..359 (wrapping), saturation and
// brightness 0..100; hold speeds up; B puts back
static void mixer() {
    namespace gsp = game_settings_page;
    namespace pg = la::page;
    using PP = pg::Page;
    // the conversions: known colours both ways, and every hue / saturation / brightness survives the round trip
    {
        CHECK(PP::hsb_rgb(0, 100, 100) == 0xFF0000 && PP::hsb_rgb(120, 100, 100) == 0x00FF00 && PP::hsb_rgb(240, 100, 100) == 0x0000FF);
        CHECK(PP::hsb_rgb(0, 0, 100) == 0xFFFFFF && PP::hsb_rgb(77, 40, 0) == 0x000000 && PP::hsb_rgb(60, 100, 50) == 0x808000);
        int h[3];
        PP::rgb_hsb(0xFF8000, h);
        CHECK(h[0] == 30 && h[1] == 100 && h[2] == 100);
        PP::rgb_hsb(0x808080, h);
        CHECK(h[0] == 0 && h[1] == 0 && h[2] == 50);
        bool same = true;
        for (uint32_t c : {0x102030u, 0xE52B36u, 0x4A8C6Eu, 0xFCC49Cu, 0x2E2A28u, 0x000000u, 0xFFFFFFu}) {
            PP::rgb_hsb(c, h);
            const uint32_t back = PP::hsb_rgb(h[0], h[1], h[2]);
            for (int k = 0; k < 3; k++) same &= std::abs(int(back >> (16 - 8 * k) & 0xFF) - int(c >> (16 - 8 * k) & 0xFF)) <= 3;
        }
        CHECK(same);
    }
    pg::Page p;
    Look start;
    start.put(Slot::kTunic, 0x102030);
    gsp::Input in;
    in.dt = 1.0f / 60;
    auto press = [&](uint32_t b) {
        in.buttons = b;
        pg::Action a = p.input(in);
        in.buttons = 0;
        p.input(in);
        return a;
    };
    auto shown = [&]() { return PP::hsb_rgb(p.mix_value(0), p.mix_value(1), p.mix_value(2)); };
    p.open(start);
    in.buttons = 0, p.input(in);
    while (p.row() != int(Slot::kTunic)) press(gsp::kPadDown);
    bool mix_prompt = false;
    for (const auto& c : p.draw()) mix_prompt |= c.kind == gsp::Command::Text && c.text.find("Mix color") != std::string::npos;
    CHECK(!mix_prompt);  // (Dec 9 2026, Custom Looks: no prompts)
    pg::Action a = press(gsp::kPadA);
    int h0[3];
    PP::rgb_hsb(0x102030, h0);
    CHECK(p.mixing() && p.is_open() && !a.closed && p.mix_bar() == 0 && p.look() == start);
    CHECK(p.mix_value(0) == h0[0] && p.mix_value(1) == h0[1] && p.mix_value(2) == h0[2]);
    // Right: hue + 1, shown at once
    a = press(gsp::kPadRight);
    CHECK(a.sound == Sound::Change && p.mix_value(0) == h0[0] + 1 && p.look().colour(Slot::kTunic) == shown());
    // Down to saturation, Left three times
    press(gsp::kPadDown);
    CHECK(p.mix_bar() == 1);
    press(gsp::kPadLeft), press(gsp::kPadLeft), press(gsp::kPadLeft);
    CHECK(p.mix_value(1) == h0[1] - 3 && p.look().colour(Slot::kTunic) == shown());
    // Up from saturation wraps: hue, then brightness (Dec 14 2026: no buttons in the popup)
    press(gsp::kPadUp), press(gsp::kPadUp);
    CHECK(p.mix_bar() == 2);
    // L / R move the bar by 10, the tab stays
    a = press(gsp::kPadR);
    CHECK(p.mixing() && p.tab() == pg::kColorsTab && a.changed && p.mix_value(2) == h0[2] + 10 && p.look().colour(Slot::kTunic) == shown());
    a = press(gsp::kPadL);
    CHECK(a.changed && p.mix_value(2) == h0[2]);
    // (Dec 20 2026) his three tracks drawn as they are at the bar's place; the game's fill at popup-fill-* in each:
    // the rainbow for hue, the left colour and the ramp tinted with the right one for saturation and brightness;
    // bar-knob at each value across the fill, centred on it
    {
        PP::has_picture = [](const std::string& box) { return box.rfind("nb:bar-", 0) == 0; };
        int tracks = 0, rainbows = 0, ramps = 0, knobs = 0, rect_knobs = 0;
        uint32_t ramp_tint[2] = {};
        bool places = true, track_places = true;
        const int h = p.mix_value(0), sv = p.mix_value(1), bv = p.mix_value(2);
        for (const auto& c : p.draw()) {
            for (int k = 0; k < 3; k++)
                if (c.kind == gsp::Command::Picture && c.text.rfind(std::string(PP::kTrackBoxes[k]) + "@", 0) == 0) {
                    track_places &= std::fabs(c.x - p.track_x()) < 0.01f && std::fabs(c.y - p.bar_top(k)) < 0.01f &&
                                    std::fabs(c.w - p.track_w()) < 0.01f && std::fabs(c.h - p.bar_h()) < 0.01f;
                    tracks++;
                }
            if (c.kind == gsp::Command::Picture && c.text.rfind(std::string(PP::kRainbowBox) + "@", 0) == 0) {
                places &= std::fabs(c.x - p.fill_x()) < 0.01f && std::fabs(c.y - p.fill_y(0)) < 0.01f && std::fabs(c.w - p.fill_w()) < 0.01f;
                rainbows++;
            }
            if (c.kind == gsp::Command::Picture && c.text.rfind(std::string(PP::kRampBox) + "@", 0) == 0 && ramps < 2) {
                places &= std::fabs(c.y - p.fill_y(ramps + 1)) < 0.01f && std::fabs(c.h - p.fill_h()) < 0.01f;
                ramp_tint[ramps++] = c.rgba;
            }
            if (c.kind == gsp::Command::Picture && c.text.rfind("nb:bar-knob@", 0) == 0) {
                const float want = p.fill_x() + p.fill_w() * float(p.mix_value(knobs)) / float(PP::kHsbMax[knobs]);
                places &= std::fabs(c.x + c.w / 2 - want) < 0.01f && std::fabs(c.y + c.h / 2 - (p.fill_y(knobs) + p.fill_h() / 2)) < 0.01f;
                knobs++;
            }
            rect_knobs += c.kind == gsp::Command::Rect && c.rgba == 0xFFFFFFFF && c.w <= 4;
        }
        CHECK(tracks == 3 && track_places && rainbows == 1 && ramps == 2 && knobs == 3 && rect_knobs == 0 && places);
        CHECK(ramp_tint[0] == ((PP::hsb_rgb(h, 100, bv) << 8) | 0xFF) && ramp_tint[1] == ((PP::hsb_rgb(h, sv, 100) << 8) | 0xFF));
        // the fill sits where his example has it: 15 x 18 pixels into a 450 x 53 track, 420 x 17
        CHECK(std::fabs((p.fill_x() - p.track_x()) * 1.5f - 15) < 0.01f && std::fabs((p.fill_y(0) - p.bar_top(0)) * 1.5f - 18) < 0.01f &&
              std::fabs(p.fill_w() * 1.5f - 420) < 0.01f && std::fabs(p.fill_h() * 1.5f - 17) < 0.02f &&
              std::fabs(p.track_w() * 1.5f - 450) < 0.01f && std::fabs(p.bar_h() * 1.5f - 53) < 0.02f);
        // the bars without bar-knob: the black and white knobs
        PP::has_picture = [](const std::string& box) { return box.rfind("nb:bar-", 0) == 0 && box != "nb:bar-knob"; };
        rect_knobs = 0;
        for (const auto& c : p.draw()) rect_knobs += c.kind == gsp::Command::Rect && c.rgba == 0xFFFFFFFF && c.w <= 4;
        CHECK(rect_knobs == 3);
        // a tap at the fill's right edge: the last hue; at its left edge: 0
        in.touch = true, in.x = p.fill_x() + p.fill_w(), in.y = p.bar_top(0) + p.bar_h() / 2;
        p.input(in);
        in.touch = false;
        p.input(in);
        CHECK(p.mix_bar() == 0 && p.mix_value(0) == 359);
        in.touch = true, in.x = p.fill_x() + 0.5f * p.fill_w(), in.y = p.bar_top(0) + p.bar_h() / 2;
        p.input(in);
        in.touch = false;
        p.input(in);
        CHECK(p.mix_value(0) == 180);
        press(gsp::kPadDown), press(gsp::kPadDown);
        PP::has_picture = nullptr;
        PP::fill_span = nullptr;
        CHECK(ui_skin::skinnable("bar-hue") && ui_skin::skinnable("bar-saturation") && ui_skin::skinnable("bar-brightness") && ui_skin::skinnable("bar-knob"));
        CHECK(ui_skin::skinnable("worn-row") && ui_skin::whole("worn-row") && ui_skin::skinnable("options-panel") && ui_skin::whole("options-panel"));
        CHECK(ui_skin::skinnable("bar-track-hue") && ui_skin::skinnable("bar-track-sat") && ui_skin::skinnable("bar-track-bright") &&
              ui_skin::whole("bar-track-sat") && ui_skin::player_only("bar-track-hue"));
        CHECK(!ui_skin::skinnable("bar-red") && ui_skin::player_only("bar-knob") && ui_skin::whole("bar-saturation") && !ui_skin::player_only("plate"));
    }
    // brightness at 2 stops at 0, then refused; Left on hue wraps round
    {
        pg::Page q;
        Look l;
        l.put(Slot::kHair, 0x050505);
        q.open(l);
        q.input(in);
        auto qpress = [&](uint32_t b) { in.buttons = b; pg::Action r = q.input(in); in.buttons = 0; q.input(in); return r; };
        qpress(gsp::kPadA);
        CHECK(q.mixing() && q.mix_value(2) == 2 && q.a_word() == "OK" && q.b_word() == "Back");
        CHECK(qpress(gsp::kPadLeft).sound == Sound::Change && q.mix_value(0) == 359);  // grey: the hue moves, the colour doesn't
        CHECK(q.look().colour(Slot::kHair) == 0x050505);
        qpress(gsp::kPadDown), qpress(gsp::kPadDown);
        qpress(gsp::kPadL);
        CHECK(q.mix_value(2) == 0 && q.look().colour(Slot::kHair) == 0x000000);
        CHECK(qpress(gsp::kPadL).sound == Sound::Blocked);
        // (Dec 14 2026) Down past brightness wraps to hue; B closes the popup and keeps the colour (Alec)
        qpress(gsp::kPadDown);
        CHECK(q.mix_bar() == 0);
        pg::Action r = qpress(gsp::kPadB);
        CHECK(!q.mixing() && q.is_open() && !r.closed && r.sound == Sound::Decide && q.look().colour(Slot::kHair) == 0x000000);
        // A closes it keeping the colour too; Up from hue wraps to brightness
        qpress(gsp::kPadA);
        qpress(gsp::kPadUp);
        CHECK(q.mix_bar() == 2);
        r = qpress(gsp::kPadA);
        CHECK(!q.mixing() && q.is_open() && !r.closed && q.look().colour(Slot::kHair) == 0x000000);
    }
    // hue held Right: the step grows to 17 and goes round past 359
    while (p.mix_bar() != 0) press(gsp::kPadUp);
    in.buttons = gsp::kPadRight;
    int before = p.mix_value(0), biggest = 0;
    bool wrapped = false;
    for (int f = 0; f < 600; f++) {
        p.input(in);
        const int now = p.mix_value(0);
        if (now < before) wrapped = true;
        else biggest = std::max(biggest, now - before);
        before = now;
    }
    in.buttons = 0, p.input(in);
    CHECK(biggest == 17 && wrapped && p.look().colour(Slot::kTunic) == shown());
    // brightness held Right: the step grows to 5, it stops at 100, then a fresh Right is refused
    press(gsp::kPadDown), press(gsp::kPadDown);
    in.buttons = gsp::kPadRight;
    before = p.mix_value(2), biggest = 0;
    for (int f = 0; f < 600; f++) {
        p.input(in);
        biggest = std::max(biggest, p.mix_value(2) - before), before = p.mix_value(2);
    }
    in.buttons = 0, p.input(in);
    CHECK(biggest == 5 && p.mix_value(2) == 100);
    a = press(gsp::kPadRight);
    CHECK(!a.changed && a.sound == Sound::Blocked);
    // drawing (Dec 14 2026, the popup): the page under it (the title, both tabs, every row), the window darkened, the
    // area's name and hex code on the pill, the three bars with their names and numbers; no Mix color, OK or Put back
    unsigned rects = 0, hexes = 0;
    bool names = false, title = false, mix_title = false, ok = false, put_back = false, dim = false, area_after_dim = false;
    char want_hex[8];
    snprintf(want_hex, sizeof want_hex, "#%06X", p.look().colour(Slot::kTunic));
    bool hue = false, sat = false, bri = false;
    {
        const auto d = p.draw();
        for (const auto& c : d) {
            rects += c.kind == gsp::Command::Rect;
            hexes += c.kind == gsp::Command::Text && c.text.find(want_hex) != std::string::npos;
            hue |= c.kind == gsp::Command::Text && c.text.find("Hue") != std::string::npos;
            sat |= c.kind == gsp::Command::Text && c.text.find("Saturation") != std::string::npos;
            bri |= c.kind == gsp::Command::Text && c.text.find("Brightness") != std::string::npos;
            ok |= c.kind == gsp::Command::Text && c.text.find("OK") != std::string::npos && c.y < pg::layout().hint_a_y;  // (not A's hint)
            put_back |= c.kind == gsp::Command::Text && c.text.find("Put back") != std::string::npos;
            title |= c.kind == gsp::Command::Text && c.text.find("Custom Looks") != std::string::npos;
            mix_title |= c.kind == gsp::Command::Text && c.text.find("Mix color") != std::string::npos;
            if (c.kind == gsp::Command::Rect && c.rgba == 0x00000080 && c.x == pg::kWinX) dim = true;
            else if (dim && c.kind == gsp::Command::Text && c.text.find(la::slot_label(Slot::kTunic)) != std::string::npos) area_after_dim = true;
            CHECK(c.x >= pg::kWinX - 10 && c.x <= 1280);
        }
    }
    names = hue && sat && bri;
    // (Dec 20 2026) no "Custom Looks" title any more
    CHECK(rects >= 3 * 36 && hexes == 2 && names && !title && !mix_title && !ok && !put_back && dim && area_after_dim);
    // the popup on the Tunic row (row 3) opens above it (Dec 21 2026), clear of the A hint, its pill centred on the row
    {
        const auto pop = p.popup();
        const float row_cy = pg::list_y(int(Slot::kTunic)) + pg::kRowH / 2;
        CHECK(pop.above && std::fabs((pop.pill_t + pop.pill_b) / 2 - row_cy) < 0.01f && pop.panel_b < pop.pill_t);
        CHECK(std::string(pop.box) == PP::kPopupAbove && p.bar_top(0) > pop.panel_t && p.bar_top(2) + p.bar_h() < pop.panel_b);
    }
    // drawn bars: the hue bar round the rainbow (its first step a red), saturation from grey, brightness from black
    {
        const uint32_t hue_first = (PP::hsb_rgb(int(std::lround(0.5f / 36 * 359)), 100, 100) << 8) | 0xFF;
        const uint32_t sat_first = (PP::hsb_rgb(p.mix_value(0), int(std::lround(0.5f / 36 * 100)), p.mix_value(2)) << 8) | 0xFF;
        const uint32_t bri_first = (PP::hsb_rgb(p.mix_value(0), p.mix_value(1), int(std::lround(0.5f / 36 * 100))) << 8) | 0xFF;
        bool a1 = false, a2 = false, a3 = false;
        for (const auto& c : p.draw()) {
            if (c.kind != gsp::Command::Rect) continue;
            a1 |= c.rgba == hue_first, a2 |= c.rgba == sat_first, a3 |= c.rgba == bri_first;
        }
        CHECK(a1 && a2 && a3);
    }
    // B (Dec 14 2026): the popup closes, the mixed tunic kept, the page still open on the rows
    {
        const uint32_t kept = p.look().colour(Slot::kTunic);
        a = press(gsp::kPadB);
        CHECK(!p.mixing() && p.is_open() && !a.closed && !a.changed && p.look().colour(Slot::kTunic) == kept && p.row() == int(Slot::kTunic));
    }
    // again, a tap on the hue bar at its middle, then a tap off the popup keeps it
    press(gsp::kPadA);
    while (p.mix_bar() != 0) press(gsp::kPadUp);
    in.touch = true, in.x = p.track_x() + p.track_w() / 2, in.y = p.bar_top(0) + p.bar_h() / 2;
    p.input(in);
    in.touch = false;
    a = p.input(in);
    CHECK(a.changed && p.mix_value(0) == 180 && p.look().colour(Slot::kTunic) == shown());
    const uint32_t mixed = p.look().colour(Slot::kTunic);
    in.touch = true, in.x = 100, in.y = 100;
    p.input(in);
    in.touch = false;
    a = p.input(in);
    CHECK(!p.mixing() && p.is_open() && p.look().colour(Slot::kTunic) == mixed);
    // an area with no colour starts from its first preset; B keeps it (Dec 14 2026), Reset takes it off again
    press(gsp::kPadUp);
    CHECK(p.row() == int(Slot::kEyes));
    press(gsp::kPadA);
    CHECK(p.mixing() && p.look().colour(Slot::kEyes) == la::presets(Slot::kEyes)[1].rgb);
    press(gsp::kPadB);
    CHECK(!p.mixing() && p.look().colour(Slot::kEyes) == la::presets(Slot::kEyes)[1].rgb);
    // the Undershirt row's popup opens above it, its pill on the row
    while (p.row() != int(Slot::kUndershirt)) press(gsp::kPadDown);
    press(gsp::kPadA);
    {
        const auto pop = p.popup();
        const float row_cy = pg::list_y(int(Slot::kUndershirt)) + pg::kRowH / 2;
        CHECK(p.mixing() && pop.above && std::string(pop.box) == PP::kPopupAbove && pop.panel_b < pop.pill_t &&
              std::fabs((pop.pill_t + pop.pill_b) / 2 - row_cy) < 0.01f);
    }
    press(gsp::kPadB);
    p.open(p.look());
    in.buttons = 0, p.input(in);
    // + (and "Yes, save colors") keeps the mixed tunic; (Dec 20 2026) Save no longer closes
    CHECK(p.look().colour(Slot::kTunic) == mixed);
    a = press(gsp::kPadPlus);
    CHECK(a.closed && a.keep && p.look().colour(Slot::kTunic) == mixed);
}

// (Dec 5 2026) the page's own pictures: nine pieces, the cursor's shapes painted, the layout file
static void skins() {
    using game_settings_page::Command;
    // a 30 x 30 picture: a red 10-pixel border, blue inside
    std::vector<uint8_t> src(30 * 30 * 4);
    for (int y = 0; y < 30; y++)
        for (int x = 0; x < 30; x++) {
            const bool edge = x < 10 || y < 10 || x >= 20 || y >= 20;
            uint8_t* p = &src[(size_t(y) * 30 + x) * 4];
            p[0] = edge ? 255 : 0, p[1] = 0, p[2] = edge ? 0 : 255, p[3] = 255;
        }
    auto same = ui_skin::nine_slice(src.data(), 30, 30, 30, 30);
    CHECK(same->width == 30 && same->rgba == src);
    // stretched to 120 x 60: the corners keep their 10 pixels, the middle is blue
    auto big = ui_skin::nine_slice(src.data(), 30, 30, 120, 60);
    auto px = [&](int x, int y, int c) { return int(big->rgba[(size_t(y) * 120 + x) * 4 + c]); };
    CHECK(big->width == 120 && big->height == 60);
    CHECK(px(2, 2, 0) == 255 && px(8, 8, 0) == 255 && px(117, 57, 0) == 255);
    CHECK(px(60, 30, 2) == 255 && px(60, 30, 0) == 0);
    CHECK(px(60, 4, 0) == 255 && px(4, 30, 0) == 255);  // the edges stretch along
    // the cursor's shapes painted at 1.5 pixels a unit
    std::vector<Command> shapes;
    Command r;
    r.kind = Command::Rect, r.x = 100, r.y = 50, r.w = 10, r.h = 4, r.rgba = 0x5A3A1CFF;
    shapes.push_back(r);
    auto cur = ui_skin::paint_rects(shapes, 100, 50, 1.5f, 30, 30);
    CHECK(cur->rgba[3] == 255 && cur->rgba[0] == 0x5A && cur->rgba[(size_t(10) * 30 + 10) * 4 + 3] == 0);
    CHECK(ui_skin::skinnable("plate-on") && !ui_skin::skinnable("frame") && ui_skin::file_name("plate", 330, 78) == "plate_330x78.png");
    const std::string j = ui_skin::layout_json("colors", {{"window", 800, 30, 450, 660, 675, 990}});
    CHECK(j.find("\"window_675x990.png\"") != std::string::npos && j.find("\"view\": \"colors\"") != std::string::npos);
    // every box the page draws can be painted over
    la::page::Page p;
    p.open(Look{});
    for (const auto& c : p.draw())
        if (c.kind == Command::Picture && c.text.rfind("nb:", 0) == 0) CHECK(ui_skin::skinnable(c.text.substr(3, c.text.find('@') - 3)));
    own_pictures();
}

// (Dec 6 2026) the player's pictures for more of the page, and colors.json's colours
static void own_pictures() {
    using game_settings_page::Command;
    namespace gsp = game_settings_page;
    namespace pg = la::page;
    auto boxes = [](const std::vector<Command>& cmds, const std::string& name) {
        int n = 0;
        for (const auto& c : cmds) n += c.kind == Command::Picture && c.text.rfind(name + "@", 0) == 0;
        return n;
    };
    pg::Page p;
    Look look;
    look.put(Slot::kHair, 0x112233);
    pg::Outfit o;
    o.name = "Blue";
    o.look = look;
    p.outfits = {o, {"Red", Look{}}};
    p.outfits[1].look.put(Slot::kTunic, 0xAA0000);
    p.open(look);
    in_page(p, 0);  // (the buttons held at the opening are let go)
    // (Dec 9 2026, Custom Looks) no pictures: the shown tab's banner the game's tab-on, each row's value box drawn
    // in its colour (a border and a fill), no lines between rows (row-lines 0)
    auto d = p.draw();
    int fills = 0;
    for (const auto& c : d) fills += c.kind == Command::Rect && c.rgba == 0x112233FF;
    // (Dec 20 2026) both tabs drawn: the shown one tab-on, the other tab
    CHECK(boxes(d, "nb:tab-on") == 1 && boxes(d, "nb:tab") == 1 && boxes(d, "nb:hex-box") == 0 && fills == 1 && boxes(d, "nb:cursor") == 1);
    int lines = 0;
    for (const auto& c : d) lines += c.kind == Command::Line && c.rgba == gsp::kRule;
    CHECK(lines == 0);
    // the pictures: each tab its own banner, the value boxes tinted with their colour, the frame over them
    pg::Page::has_picture = [](const std::string& box) {
        return box == "nb:tab-colors-on" || box == "nb:tab-outfits-on" || box == "nb:hex-box" || box == "nb:hex-frame" ||
               box == "nb:outfit-colors" || box == "nb:outfit-colors-on" || box == "nb:swatch-shape" || box == "nb:swatch-frame" ||
               box == "nb:worn-row" || box == "nb:options-panel" || box == "nb:plate" || box == "nb:plate-on" || box == "nb:plate-disabled";
    };
    d = p.draw();
    uint32_t hair_tint = 0;
    for (const auto& c : d)
        if (c.kind == Command::Picture && c.text.rfind("nb:hex-box@", 0) == 0 && !hair_tint) hair_tint = c.rgba;
    // (Dec 20 2026) both banners: the other one its -on picture too (smaller, behind: drawn first)
    CHECK(boxes(d, "nb:tab-colors-on") == 1 && boxes(d, "nb:tab-outfits-on") == 1 && boxes(d, "nb:tab-on") == 0 &&
          boxes(d, "nb:hex-box") == la::kSlots && boxes(d, "nb:hex-frame") == la::kSlots && hair_tint == 0x112233FF);
    // (Dec 20 2026) the outfits: the worn one on worn-row.png (no outfit-colors plates any more)
    in_page(p, gsp::kPadR);
    d = p.draw();
    CHECK(p.tab() == pg::kOutfitsTab && boxes(d, "nb:worn-row") == 1 && boxes(d, "nb:outfit-colors-on") == 0 && boxes(d, "nb:outfit-colors") == 0 &&
          boxes(d, "nb:tab-outfits-on") == 1 && boxes(d, "nb:tab-colors-on") == 1);
    // the options: options-panel.png, the four buttons on the plates (the worn one's Wear disabled), the cursor on Wear
    in_page(p, gsp::kPadA);
    d = p.draw();
    CHECK(p.menu() == 0 && boxes(d, "nb:options-panel") == 1 && boxes(d, "nb:plate-on") == 1 && boxes(d, "nb:plate") + 2 >= 3 &&
          boxes(d, "nb:cursor") == 1);
    for (const auto& c : d)
        if (c.kind == Command::Picture && c.text.rfind("nb:plate-on@", 0) == 0)
            CHECK(std::fabs(c.x - p.option_bx(pg::kWearOption)) < 0.01f && std::fabs(c.w - pg::layout().option_w) < 0.01f);
    in_page(p, gsp::kPadB);
    {
        // (Dec 20 2026) they trade places: Outfits full size in front (drawn second), Current smaller behind
        float first_w = 0, second_w = 0;
        int seen = 0;
        for (const auto& c : d)
            if (c.kind == Command::Picture && c.text.rfind("nb:tab-", 0) == 0) (seen++ ? second_w : first_w) = c.w;
        CHECK(seen == 2 && first_w < second_w && std::fabs(second_w - pg::layout().tab_w) < 0.01f);
    }
    // (Dec 14 2026) the colour popup: his darkness over the window, then his panel, the badge tinted with the colour and
    // the frame over it, each at its own size (the shape hook's); no swatch
    pg::Page::has_picture = [](const std::string& box) {
        return box == "nb:tab-colors-on" || box == "nb:hex-box" || box == "nb:hex-frame" || box == "nb:darkness-overlay" ||
               box == "nb:hex-panel-popup" || box == "nb:hex-panel-above-popup" || box == "nb:hex-box-popup" || box == "nb:hex-frame-popup" ||
               box == "nb:swatch-shape" || box == "nb:swatch-frame";
    };
    pg::Page::picture_shape = [](const std::string& box, pg::Page::PictureShape& s) {
        s = {};
        if (box == "nb:darkness-overlay") s.w = 520, s.h = 720;
        else if (box == "nb:hex-box-popup" || box == "nb:hex-frame-popup") s.w = 174, s.h = 48;
        else if (box == "nb:hex-box" || box == "nb:hex-frame") s.w = 215 / 1.5f, s.h = 59 / 1.5f;
        else if (box == "nb:hex-panel-popup") s.w = 400, s.h = 300, s.bands = true, s.pill_x0 = 20, s.pill_x1 = 390, s.pill_y0 = 10, s.pill_y1 = 56, s.panel_y0 = 78, s.panel_y1 = 292;
        else return false;
        return true;
    };
    in_page(p, gsp::kPadL);
    d = p.draw();
    {
        // the rows' hex boxes at their own size, centred where the layout's box is
        bool sized = false;
        const float want_cx = pg::kValueX + pg::layout().value_w / 2;
        for (const auto& c : d)
            if (c.kind == Command::Picture && c.text.rfind("nb:hex-box@", 0) == 0)
                sized = std::fabs(c.w - 215 / 1.5f) < 0.01f && std::fabs(c.x + c.w / 2 - want_cx) < 0.01f;
        CHECK(sized && boxes(d, "nb:darkness-overlay") == 0 && boxes(d, "nb:hex-panel-popup") == 0);
    }
    in_page(p, gsp::kPadA);
    CHECK(p.mixing());
    d = p.draw();
    uint32_t tint = 0;
    size_t dim_at = 0, panel_at = 0, badge_at = 0, frame_at = 0;
    float panel_x = 0, panel_w = 0, badge_r = 0, frame_r = 0;
    for (size_t i = 0; i < d.size(); i++) {
        if (d[i].kind != Command::Picture) continue;
        if (d[i].text.rfind("nb:darkness-overlay@", 0) == 0) dim_at = i, CHECK(d[i].w == 520 && d[i].x == pg::kWinX);
        if (d[i].text.rfind("nb:hex-panel-popup@", 0) == 0) panel_at = i, panel_x = d[i].x, panel_w = d[i].w;
        if (d[i].text.rfind("nb:hex-box-popup@", 0) == 0) badge_at = i, tint = d[i].rgba, badge_r = d[i].x + d[i].w;
        if (d[i].text.rfind("nb:hex-frame-popup@", 0) == 0) frame_at = i, frame_r = d[i].x + d[i].w;
    }
    const auto pop = p.popup();
    CHECK(dim_at > 0 && panel_at > dim_at && badge_at > panel_at && frame_at > badge_at && tint == 0x112233FF);
    CHECK(panel_w == 400 && std::fabs(panel_x + 20 - (pg::kRowX + pg::layout().popup_x)) < 0.01f && std::fabs(badge_r - pop.pill_r - pg::layout().popup_hex_x) < 0.01f &&
          std::fabs(frame_r - badge_r) < 0.01f && boxes(d, "nb:swatch-shape") == 0 && boxes(d, "nb:swatch-frame") == 0);
    pg::Page::picture_shape = nullptr;
    // colors.json's colours: the title, the text, the cursor drawn as brackets in its colours
    p.colors.title = 0x123456FF, p.colors.text = 0x654321FF, p.colors.cursor = 0xFF0000FF;
    d = p.draw();
    bool title = false, text = false;
    int red = 0, outline = 0;
    for (const auto& c : d) {
        title |= c.kind == Command::Text && c.rgba == 0x123456FF;
        text |= c.kind == Command::Text && c.rgba == 0x654321FF;
        red += c.kind == Command::Rect && c.rgba == 0xFF0000FF;
        outline += c.kind == Command::Rect && c.rgba == 0x5A3A1CFF;
    }
    CHECK(!title && text && red == 8 && outline == 8 && boxes(d, "nb:cursor") == 0);  // (Dec 20 2026: no title)
    // a cursor picture of the player's wins over the colours
    pg::Page::has_picture = [](const std::string& box) { return box == "nb:cursor"; };
    CHECK(boxes(p.draw(), "nb:cursor") == 1);
    // (Dec 9 2026) with the driver's brackets: four pieces at their own size, the same size however the cursor pulses
    pg::Page::cursor_corner = [](int, float& w, float& h, float& dx, float& dy) { return w = 22, h = 22, dx = 1, dy = 1, true; };
    {
        auto d1 = p.draw();
        p.tick(0.3f);
        auto d2 = p.draw();
        int n1 = 0;
        bool same = true;
        for (const auto& c : d1) n1 += c.kind == Command::Picture && c.text.rfind("nb:cursor-", 0) == 0;
        for (const auto& c : d2)
            if (c.kind == Command::Picture && c.text.rfind("nb:cursor-", 0) == 0) same &= c.w == 22 && c.h == 22;
        CHECK(n1 == 4 && same && boxes(d1, "nb:cursor") == 0);
    }
    pg::Page::cursor_corner = nullptr;
    pg::Page::has_picture = nullptr;
    for (const char* n : {"color-label", "color-label-on", "outfit-colors", "outfit-colors-on", "row-line", "swatch-shape", "swatch-frame",
                          "cursor-tl", "cursor-br"})
        CHECK(ui_skin::skinnable(n) && ui_skin::player_only(n));
    CHECK(!ui_skin::player_only("tab") && !ui_skin::player_only("cursor"));
    // the arrows (the left one mirrored), the colour circles (tinted; an area left as the game's own in its game colour) and the plus
    pg::Page q;
    q.outfits = p.outfits;
    q.open(look);
    in_page(q, 0);
    pg::Page::has_picture = [](const std::string& box) {
        return box == "nb:arrow" || box == "nb:chip" || box == "nb:plus";
    };
    q.originals.fill(0x445566);
    d = q.draw();
    int left = 0, right = 0, circles = 0, tinted = 0, plain = 0;
    for (const auto& c : d) {
        right += c.kind == Command::Picture && c.text.rfind("nb:arrow@", 0) == 0;
        left += c.kind == Command::Picture && c.text.rfind("nb:arrow-left@", 0) == 0;
        circles += c.kind == Command::Circle || c.kind == Command::CircleOutline;
        tinted += c.kind == Command::Picture && c.text.rfind("nb:chip@", 0) == 0 && c.rgba == 0x112233FF;
        plain += c.kind == Command::Picture && c.text.rfind("nb:chip@", 0) == 0 && c.rgba == 0x445566FF;
    }
    // (Dec 20 2026) no arrows any more (the hints are the game's glyphs); the R stick two circles (no stick.png)
    CHECK(left == 0 && right == 0 && circles == 2 && tinted == 1 && plain == 7);
    for (const char* n : {"now-editing", "plate-disabled"})
        CHECK(ui_skin::skinnable(n) && ui_skin::player_only(n));
    CHECK(ui_skin::whole("tab-colors-on") && ui_skin::whole("tab-outfits-on"));
    in_page(q, gsp::kPadR);
    while (q.row() != q.new_row()) in_page(q, gsp::kPadDown);
    d = q.draw();
    int lines2 = 0;
    circles = 0;
    for (const auto& c : d) lines2 += c.kind == Command::Line && c.thickness == 3.5f, circles += c.kind == Command::Circle || c.kind == Command::CircleOutline;
    CHECK(boxes(d, "nb:plus") == 0 && lines2 == 0 && circles == 2);  // (Dec 9 2026: the "+" is text; the stick's 2. Dec 20 2026: no outfit plates)
    pg::Page::has_picture = nullptr;
    // the game's own colours: an area left alone shows its colour as a filled circle, the mixer starts from it
    {
        pg::Page m;
        m.originals.fill(pg::Page::kUnknown);
        m.originals[size_t(Slot::kHair)] = 0xF0C040;
        m.open(Look{});
        in_page(m, 0);
        int gold = 0, rings = 0;
        for (const auto& c : m.draw()) gold += c.kind == Command::Circle && c.rgba == 0xF0C040FF, rings += c.kind == Command::CircleOutline;
        CHECK(gold == 1 && rings == 7);  // the others not known: rings
        in_page(m, gsp::kPadA);
        CHECK(m.mixing() && m.look().colour(Slot::kHair) == 0xF0C040);
    }
    // (Dec 6 2026) the game's button pictures: A and B on the round one, L (mirrored) and R on the shoulder one
    {
        pg::Page m;
        m.open(Look{});
        in_page(m, 0);
        pg::Page::has_picture = [](const std::string& box) { return box == "nb:button" || box == "nb:shoulder"; };
        int discs = 0, mirrored = 0, plain = 0, glyphs = 0, letters = 0;
        for (const auto& c : m.draw()) {
            discs += c.kind == Command::Picture && c.text.rfind("nb:button@", 0) == 0;
            plain += c.kind == Command::Picture && c.text.rfind("nb:shoulder@", 0) == 0;
            mirrored += c.kind == Command::Picture && c.text.rfind("nb:shoulder-left@", 0) == 0;
            glyphs += c.kind == Command::Text && (c.text == story_notebook::font::kGlyphA || c.text == story_notebook::font::kGlyphB);
            letters += c.kind == Command::Text && c.rgba == 0x3C3C3CFF;
        }
        // (Dec 20 2026) no L / R; the hints' B and A on the round picture with their letters, the stick's R
        CHECK(discs == 2 && mirrored == 0 && plain == 0 && glyphs == 0 && letters == 3);
        pg::Page::has_picture = nullptr;
    }
    // (Dec 7 2026) every command of every view, with every picture of the player's, is one the HUD store takes (a
    // refused one drops the whole page: build 15's mirrored arrows made the page invisible)
    {
        pg::Page::has_picture = [](const std::string& box) { return box.rfind("nb:", 0) == 0; };
        pg::Page m;
        m.outfits = p.outfits;
        for (int k = 0; k < 9; k++) m.outfits.push_back({"Extra " + std::to_string(k), m.outfits[0].look});
        m.originals.fill(0x445566);
        m.open(look);
        in_page(m, 0);
        auto takes = [](const std::vector<Command>& cmds) {
            bool ok = true;
            for (const auto& c : cmds)
                ok &= c.u0 >= 0 && c.v0 >= 0 && c.u1 <= 1 && c.v1 <= 1 && c.u1 >= c.u0 && c.v1 >= c.v0 &&
                      (c.kind == Command::Line || (c.w >= 0 && c.h >= 0));
            return ok;
        };
        CHECK(takes(m.draw()));
        in_page(m, gsp::kPadR);
        for (int k = 0; k < 9; k++) in_page(m, gsp::kPadDown);
        bool both = false;
        {
            int up = 0, down = 0;
            for (const auto& c : m.draw()) {
                up += c.kind == Command::Picture && c.text.rfind("nb:scroll-arrow-up@", 0) == 0;
                down += c.kind == Command::Picture && c.text.rfind("nb:scroll-arrow-down@", 0) == 0;
            }
            both = up == 1 && down == 1;
        }
        CHECK(both && takes(m.draw()));
        in_page(m, gsp::kPadA);
        CHECK(m.menu() >= 0 && takes(m.draw()));
        in_page(m, gsp::kPadB), in_page(m, gsp::kPadL), in_page(m, gsp::kPadA);
        CHECK(m.mixing() && takes(m.draw()));
        pg::Page::has_picture = nullptr;
        CHECK(ui_skin::flip_source("arrow-left") == "arrow" && ui_skin::flipped("shoulder-left") && !ui_skin::flipped("arrow"));
        std::vector<uint8_t> two(2 * 1 * 4, 0);
        two[0] = 9;
        CHECK(ui_skin::flip(two.data(), 2, 1, true)[4] == 9);
    }
    // round pictures scaled whole: a 4 x 4 picture to 8 x 8 keeps its corner pixel's colour
    std::vector<uint8_t> dot(4 * 4 * 4, 0);
    dot[0] = 200, dot[3] = 255;
    auto big = ui_skin::scaled(dot.data(), 4, 4, 8, 8);
    CHECK(big->width == 8 && big->rgba[0] == 200 && big->rgba[3] == 255 && big->rgba[(size_t(7) * 8 + 7) * 4 + 3] == 0);
    CHECK(ui_skin::whole("chip") && ui_skin::whole("swatch-shape") && !ui_skin::whole("row-line") && ui_skin::player_only("arrow"));
}

static void irises() {
    // BC3 blocks (16 bytes, colour half at +8): white, iris teal, black pupil, half iris half white
    auto block = [](uint16_t c0, uint16_t c1) {
        std::vector<uint8_t> b(16, 0);
        b[0] = 255, b[1] = 255;
        b[8] = uint8_t(c0), b[9] = uint8_t(c0 >> 8), b[10] = uint8_t(c1), b[11] = uint8_t(c1 >> 8);
        return b;
    };
    auto rgb565 = [](int r, int g, int b) { return uint16_t((r * 31 / 255) << 11 | (g * 63 / 255) << 5 | (b * 31 / 255)); };
    const uint16_t white = rgb565(250, 250, 250), teal = rgb565(26, 90, 74), black = rgb565(0, 0, 0);
    std::vector<uint8_t> img;
    for (auto b : {block(white, white), block(teal, teal), block(teal, black), block(white, teal)}) img.insert(img.end(), b.begin(), b.end());
    const auto e = link_masks::label_endpoints_by_colour(3, img.data(), uint32_t(img.size()), nullptr, 0, link_masks::Part::kEyes);
    const uint8_t E = uint8_t(link_masks::Part::kEyes), N = 0;
    CHECK((e == std::vector<uint8_t>{N, N, E, E, E, N, N, E}));
    CHECK(link_masks::iris_colour(26, 90, 74) && !link_masks::iris_colour(250, 250, 250) && !link_masks::iris_colour(0, 0, 0) &&
          !link_masks::iris_colour(128, 128, 128));
    // tint moves the iris endpoints only: the pupil's black and the white stay
    link_masks::Mask m;
    m.texture = "hitomi", m.width = 8, m.height = 8, m.format = 0x433, m.image_size = uint32_t(img.size());
    m.endpoints = e;
    m.base_rgb[E] = 0x1A5A4A;
    std::vector<uint8_t> out = img;
    link_masks::tint(m, link_masks::Part::kEyes, 0x2F6FD8, out.data(), nullptr);
    auto c = [&](int blk, int k) { return uint16_t(out[16 * blk + 8 + 2 * k] | out[16 * blk + 9 + 2 * k] << 8); };
    CHECK(c(0, 0) == white && c(0, 1) == white);
    CHECK(c(1, 0) != teal && (c(1, 0) & 31) > ((c(1, 0) >> 11) & 31));  // blue now
    CHECK(c(2, 1) == black);
    CHECK(c(3, 0) == white && c(3, 1) != teal);
}

// (Dec 7 2026) The page's HUD images through game_look::Look, with every picture of Alec's (blank stand-ins) and 12
// images held as the text pages: Colors, Outfits, back to Colors, then Mix color. Build 15 kept every box it ever
// drew; with the Mix color view's bars and swatch the owner passed its 32 images, so the bars, the swatch frame and
// the text pages went missing (log wwhd_2026-12-07_00-17-24). Every picture is drawn a few frames into each view
static void look_images() {
    namespace pg = la::page;
    namespace gsp = game_settings_page;
    namespace hud = guestmods::hud;
    static const std::set<std::string> his = {"window", "panel", "tab-on", "tab", "plate-on", "plate", "cursor", "button",
                                              "shoulder", "chip", "color-label-on", "color-label", "arrow", "row-line",
                                              "outfit-colors", "outfit-colors-on", "plus", "hex-box", "hex-frame",
                                              "tab-colors-on", "tab-outfits-on", "stick",
                                              "bar-hue", "bar-saturation", "bar-brightness", "bar-knob",
                                              // (Dec 20 2026) his tracks, and the port's fill pictures
                                              "bar-track-hue", "bar-track-sat", "bar-track-bright", "bar-gen-rainbow", "bar-gen-ramp",
                                              "worn-row", "options-panel", "plate-disabled", "now-editing", "exit-plate", "exit-plate-on",
                                              // (Dec 14 2026) the colour popup
                                              "darkness-overlay", "hex-panel-popup", "hex-panel-above-popup", "hex-box-popup",
                                              "hex-frame-popup"};
    static auto has = [](const std::string& box) {
        const std::string n = ui_skin::flip_source(box.rfind("nb:", 0) == 0 ? box.substr(3) : box);
        return his.count(n) != 0;
    };
    game_look::Look look("test:look-images", "test");
    look.has_custom = [](const std::string& box) { return has(box); };
    look.box_resolution = [](const std::string& box) { return has(box) ? 1.5f : 0.75f; };
    look.custom = [](const std::string&, int w, int h) {
        auto i = std::make_shared<hud::Image>();
        i->width = uint32_t(w), i->height = uint32_t(h), i->rgba.assign(size_t(w) * size_t(h) * 4, 255);
        return i;
    };
    pg::Page::has_picture = [](const std::string& box) { return has(box); };
    auto& store = hud::store();
    // the text pages' stand-ins (the atlas pages a real game font makes: 4 to 6 seen in the logs)
    store.raise_image_quota(look.owner, hud::kMaxPortImages);
    const uint8_t px[4] = {0, 0, 0, 0};
    for (int i = 0; i < 12; i++) CHECK(store.create_image(look.owner, 1, 1, 4, px, 4) != 0);
    pg::Page p;
    p.originals.fill(0x808080);
    p.outfits = {{"A", Look{}}, {"B", Look{}}, {"C", Look{}}};
    p.open(Look{});
    in_page(p, 0);
    auto run = [&](int frames) {
        int missing = 0, refused = 0;
        for (int f = 0; f < frames; f++) {
            p.tick(1.0f / 30);
            auto cmds = p.draw();
            const hud::Handle list = store.begin(look.owner, 0);
            std::vector<hud::Handle> images;
            cmds = look.render(std::move(cmds), images, 0);
            missing = 0;
            for (size_t i = 0; i < cmds.size(); i++) missing += cmds[i].kind == hud::Command::Picture && !images[i];
            look.append(list, cmds, images);
            refused += !store.commit(look.owner, list);
        }
        CHECK(refused == 0);
        return missing;  // in the last frame
    };
    CHECK(run(40) == 0);  // Colors
    in_page(p, gsp::kPadR);
    CHECK(run(40) == 0);  // Outfits
    in_page(p, gsp::kPadA);
    CHECK(p.menu() == 0 && run(10) == 0);  // (Dec 20 2026) an outfit's options over the list
    in_page(p, gsp::kPadB);
    in_page(p, gsp::kPadL);
    CHECK(run(10) == 0);
    in_page(p, gsp::kPadDown);
    in_page(p, gsp::kPadA);
    CHECK(p.mixing());
    CHECK(run(10) == 0);  // (Dec 14 2026) the popup over the Colors list: the list's pictures and the popup's
    size_t bars = 0;
    for (const auto& [key, box] : look.boxes) bars += key.rfind("nb:bar-", 0) == 0 && box.handle;
    CHECK(bars == 6);  // (Dec 20 2026) the three tracks, the rainbow, the ramp (one size for both bars) and the knob
    size_t popup = 0, held = 0;
    for (const auto& [key, box] : look.boxes) {
        popup += (key.rfind("nb:hex-panel-", 0) == 0 || key.rfind("nb:darkness-", 0) == 0 || key.find("-popup:") != std::string::npos) && box.handle;
        held += box.handle != 0;
    }
    CHECK(popup == 4);  // the darkness, the panel, the badge and its frame
    CHECK(held + 12 <= hud::kMaxPortImages);  // with the 12 text pages: within the port's images
    // long in one view: the others' images let go (the cursor's sizes aside, at most this view's boxes kept)
    CHECK(run(int(game_look::Look::kBoxIdle) + 5) == 0);
    size_t kept = 0;
    for (const auto& [key, box] : look.boxes) kept += box.handle != 0;
    CHECK(kept < look.boxes.size());
    in_page(p, gsp::kPadB);
    CHECK(run(10) == 0);
    // (Dec 21 2026) the exit popup over the Colors list
    in_page(p, gsp::kPadA), in_page(p, gsp::kPadUp), in_page(p, gsp::kPadLeft), in_page(p, gsp::kPadA), in_page(p, gsp::kPadB);  // (brightness: hue shows nothing on grey)
    CHECK(p.quitting() && run(40) == 0);
    in_page(p, gsp::kPadLeft);
    CHECK(run(10) == 0);
    {
        int plate = 0, on = 0, panel = 0;
        for (const auto& c : p.draw())
            plate += c.text.rfind("nb:exit-plate@", 0) == 0, on += c.text.rfind("nb:exit-plate-on@", 0) == 0, panel += c.text.rfind("nb:options-panel@", 0) == 0;
        CHECK(plate == 1 && on == 1 && panel == 1);
    }
    CHECK(ui_skin::skinnable("exit-plate") && ui_skin::whole("exit-plate-on"));
    // new menu art: the boxes' images go back to the store
    look.forget_boxes();
    CHECK(look.boxes.empty());
    store.drop(look.owner);  // (the lists that drew them)
    for (int i = 0; i < int(hud::kMaxPortImages) - 12; i++) CHECK(store.create_image(look.owner, 1, 1, 4, px, 4) != 0);
    CHECK(store.create_image(look.owner, 1, 1, 4, px, 4) == 0);
    pg::Page::has_picture = nullptr;
    // the store: an owner raised has kMaxPortImages, others kMaxImages
    CHECK(store.image_limit(look.owner) == hud::kMaxPortImages && store.image_limit("test:other") == hud::kMaxImages);
}

// (Dec 21 2026) a custom Link model's own parts (link_model.h)
static const char* kModelJson = R"({"format":1,"id":"tp-link","name":"TP Link","clothes":{
 "hero":[{"name":"Skin","color":"F7DE9C"},{"name":"Eyes","color":"08467D"},{"name":"Eye White","color":"FFFFFF"},{"name":"Hair","color":"AD9442"},
  {"name":"Tunic","color":"4A5A39"},{"name":"Boots","color":"523100"},{"name":"Buckles","color":"DEB56B"},{"name":"Gloves","color":"6B4A21"},
  {"name":"Arm Guard","color":"422900"},{"name":"Earrings","color":"214A7B"}],
 "casual":[{"name":"Skin","color":"F7DE9C"},{"name":"Hair","color":"AD9442"},{"name":"Neck Stitch","color":"000000"},{"name":"Gloves","color":"6B4A21"},{"name":"Upper Tunic","color":"FFF7CE"}]},
 "masks":{"linktexS3TC":[{"part":"Tunic","file":"hero_Tunic.png"},{"part":"Gloves","file":"hero_Gloves.png"}],
  "linktexbci4":[{"part":"Neck Stitch","file":"casual_Neck Stitch.png"}]}})";
static std::vector<std::string> g_calls;

static void custom_model() {
    namespace lm = link_model;
    namespace pg = link_appearance::page;
    namespace gsp = game_settings_page;
    // names: case, a plural s, "Belt Buckle"; look-alikes stay their own
    Slot s;
    for (const char* n : {"Buckles", "Belt Buckle", "belt buckles", "BUCKLE"}) CHECK(lm::default_slot(n, s) && s == Slot::kBuckle);
    CHECK(lm::default_slot("Boots", s) && s == Slot::kBoots && lm::default_slot("Pants", s) && s == Slot::kPants && lm::default_slot("Eyes", s) && s == Slot::kEyes);
    for (const char* n : {"Eye White", "Upper Tunic", "Belt", "Boot Cuffs", "Waist Belt", "Gloves", ""}) CHECK(!lm::default_slot(n, s));
    lm::Model m;
    std::string why;
    CHECK(lm::parse(kModelJson, m, why) && m.id == "tp-link");
    CHECK(m.rows[0].size() == 10 && m.rows[1].size() == 5);
    // the default areas first in their order, then the author's order; the same name in both clothes is one slot
    const char* order[] = {"Hair", "Skin", "Eyes", "Tunic", "Boots", "Buckles", "Eye White", "Gloves", "Arm Guard", "Earrings"};
    for (size_t i = 0; i < 10; i++) CHECK(m.rows[0][i].label == order[i]);
    CHECK(m.rows[0][7].slot == m.rows[1][3].slot && m.rows[1][3].label == "Gloves" && int(m.rows[0][7].slot) >= la::kSlots);
    uint32_t rgb = 1;
    CHECK(m.original(m.rows[1][2].slot, true, rgb) && rgb == 0 && !m.original(Slot::kPants, false, rgb));
    for (const char* bad : {"{", "{}", R"({"id":"x","clothes":{"hero":[{"name":"A","color":"zz"}]}})", R"({"id":"x","clothes":{"hero":[{"name":"A","color":"000000"}],"casual":[{"name":"A","color":"000000"}]},"masks":{"t":[{"part":"B","file":"b.png"}]}})",
                            R"({"id":"x","clothes":{"hero":[{"name":"A","color":"000000"}],"casual":[{"name":"A","color":"000000"}]},"masks":{"t":[{"part":"A","file":"../b.png"}]}})"}) {
        lm::Model none;
        CHECK(!lm::parse(bad, none, why) && !why.empty());
    }
    la::set_extra_ids(m.extra_ids);
    const Slot gloves = m.rows[0][7].slot, stitch = m.rows[1][2].slot;
    CHECK(std::string(la::slot_id(gloves)) == "gloves");

    // the save's record holds the 8 areas only
    Look mixed;
    mixed.put(Slot::kTunic, 0xE52B36), mixed.put(gloves, 0x3C6E32);
    {
        const auto r = la::encode(mixed);
        Look back;
        CHECK(r.size() == 6 && la::decode(r.data(), r.size(), back) && back.colour(Slot::kTunic) == 0xE52B36 && !back.has(gloves));
    }
    // outfits: made on default Link, read on the model, colored there, read on default Link again
    const std::string old = R"({"outfits": [{"name": "Shadow Link", "colours": {"hair": "111111", "tunic": "222222", "pants": "333333"}}, {"name": "Teal", "colours": {"tunic": "4A8C6E"}}]})";
    auto on = lm::parse_outfits(old, "test", &m);
    CHECK(on.size() == 2 && on[0].look.colour(Slot::kPants) == 0x333333 && !on[0].look.has(gloves));
    on[0].look.put(gloves, 0xABCDEF), on[0].look.put(Slot::kTunic, 0x777777);
    std::string text = lm::outfits_text(on, &m);
    auto off = lm::parse_outfits(text, "test", nullptr);
    CHECK(off.size() == 2 && off[0].look.colour(Slot::kTunic) == 0x777777 && off[0].look.colour(Slot::kPants) == 0x333333 && !off[0].look.has(gloves));
    CHECK(off[1].look == on[1].look && off[1].models.empty());
    // default Link and another model write the list without losing this model's parts
    off[0].look.put(Slot::kHair, 0x123456);
    lm::Model other = m;
    other.id = "young-link";
    auto third = lm::parse_outfits(lm::outfits_text(off, nullptr), "test", &other);
    CHECK(!third[0].look.has(gloves));
    third[0].look.put(gloves, 0x010101);
    auto again = lm::parse_outfits(lm::outfits_text(third, &other), "test", &m);
    CHECK(again[0].look.colour(gloves) == 0xABCDEF && again[0].look.colour(Slot::kHair) == 0x123456 && again[0].models["young-link"]["gloves"] == 0x010101);
    // a list of default Link's alone is written as before the models
    CHECK(lm::outfits_text(lm::parse_outfits(old, "test", nullptr), nullptr) ==
          "{\n  \"outfits\": [\n    {\"name\": \"Shadow Link\", \"colours\": {\"hair\": \"111111\", \"tunic\": \"222222\", \"pants\": \"333333\"}},\n    {\"name\": \"Teal\", \"colours\": {\"tunic\": \"4A8C6E\"}}\n  ]\n}\n");
    // an outfit of a model's own parts alone stays on default Link
    std::vector<lm::Outfit> only(1);
    only[0].name = "Gloves", only[0].look.put(gloves, 0x445566);
    CHECK(lm::parse_outfits(lm::outfits_text(only, &m), "test", nullptr).size() == 1);
    // a save file's look on the model
    Look l2;
    CHECK(lm::parse_look(lm::look_text(mixed, m, 1), m, l2) && l2 == mixed && !lm::parse_look(lm::look_text(mixed, m, 1), other, l2) && !lm::parse_look("{", m, l2));

    // the store with a model in use: its own looks, saved at once; default Link's untouched
    std::vector<uint8_t> payload(story_block::kPayloadSize, 0);
    Look plain;
    plain.put(Slot::kHair, 0x6E4626);
    CHECK(la::write_area(payload.data(), plain));
    la::loaded(payload.data());
    g_calls.clear();
    la::store::model_files({[](int f, const Look& l) { g_calls.push_back("save " + std::to_string(f) + " " + la::to_text(l)); }, [](int f) { g_calls.push_back("clear " + std::to_string(f)); }});
    std::array<Look, 3> looks;
    looks[0] = mixed;
    la::store::use_model(looks);
    CHECK(la::store::frame(0, false) == mixed && la::current() == mixed);
    Look red;
    red.put(gloves, 0xFF0000);
    CHECK(la::set_current(red, why) && g_calls.size() == 1 && g_calls[0] == "save 0 gloves=FF0000");
    CHECK(la::set_current(red, why) && g_calls.size() == 1);  // (the same again: not written)
    std::vector<uint8_t> areas(story_block::kPayloadSize, 0);
    la::written(areas.data());
    CHECK(la::read_area(areas.data()) == plain && g_calls.size() == 1);  // default Link's look as it was, nothing cleared
    // a new game over the file: nothing cleared until it is saved; left for the title screen, the looks are back
    CHECK(la::store::frame(0, true).empty() && g_calls.size() == 1);
    for (int i = 0; i < 40; i++) la::store::frame(-1, false);
    CHECK(la::store::frame(0, false) == red && g_calls.size() == 1);
    CHECK(la::store::frame(0, true).empty());
    la::store::frame(0, false);  // (its first event done)
    la::written(areas.data());
    CHECK(g_calls.size() == 2 && g_calls[1] == "clear 0" && la::current().empty());
    la::written(areas.data());
    CHECK(g_calls.size() == 2);

    // the page: 18 rows, 8 shown
    pg::Page p;
    p.areas.clear(), p.model_areas = true, p.area_names.assign(la::kMaxSlots, "");
    for (int i = 0; i < 18; i++) p.areas.push_back(Slot(i)), p.area_names[size_t(i)] = i == 9 ? "Belts and Pouches" : "Part " + std::to_string(i), p.originals[size_t(i)] = 0x101010u * uint32_t(i % 15);
    p.outfits = {pg::Page::heros_clothes()};
    p.open({});
    gsp::Input in;
    in.dt = 1 / 30.0f;
    p.input(in);
    auto press = [&](uint32_t b) {
        in.buttons = b;
        const auto a = p.input(in);
        in.buttons = 0, p.input(in);
        for (int i = 0; i < 60; i++) p.tick(1 / 30.0f);
        return a;
    };
    CHECK(p.rows() == 18 && p.row() == 0);
    // which side the popup opens on: by the row's place among those shown, at every scroll position, both ways
    auto side = [&](int from_top) {
        press(gsp::kPadA);
        const auto pop = p.popup();
        const float cy = pg::list_y(from_top) + pg::kRowH / 2;
        CHECK(p.mixing() && pop.above == (from_top >= 3) && std::fabs((pop.pill_t + pop.pill_b) / 2 - cy) < 0.01f && std::string(pop.box) == (pop.above ? pg::Page::kPopupAbove : pg::Page::kPopupBelow));
        CHECK(pop.y > -1 && pop.y + pop.h < 721);
        press(gsp::kPadB);
        CHECK(!p.mixing());
    };
    int top = 0;
    for (int r = 0; r < 18; r++) {
        while (p.row() < r) press(gsp::kPadDown);
        if (r >= top + 8) top = r - 7;
        side(r - top);
    }
    for (int r = 17; r >= 0; r--) {
        while (p.row() > r) press(gsp::kPadUp);
        if (r < top) top = r;
        side(r - top);
    }
    // his example: "Boots" (row 6) at the default scroll opens above; scrolled so it is on top, below
    for (int i = 0; i < 6; i++) press(gsp::kPadDown);
    side(6);
    for (int i = 0; i < 8; i++) press(gsp::kPadDown);  // row 14, rows 7.. shown
    for (int i = 0; i < 8; i++) press(gsp::kPadUp);    // back up to row 6: now the first shown
    side(0);
    // drawn: 8 full rows and nothing past the list (Dec 21 2026: the next one no longer peeks), long names smaller and clear of the box
    auto drawn = [&](const std::string& n) -> const gsp::Command* {
        static std::vector<gsp::Command> d;
        d = p.draw();
        for (const auto& c : d)
            if (c.kind == gsp::Command::Text && c.text.find(n) != std::string::npos && (c.text.size() < n.size() + 1 || c.text[c.text.find(n) + n.size()] < '0' || c.text[c.text.find(n) + n.size()] > '9')) return &c;
        return nullptr;
    };
    CHECK(drawn("Part 6") && (drawn("Part 6")->rgba & 255) == 255 && (drawn("Part 13")->rgba & 255) == 255);
    CHECK(!drawn("Part 14") && !drawn("Part 15") && !drawn("Part 5"));
    // his design: nothing listed in the paper's shaded top (its first 128 of 772 pixels), at rest or scrolling
    auto below_shade = [&] {
        const float shade = pg::layout().panel_y + 128 / 1.5f;
        for (const auto& c : p.draw())
            if (c.kind == gsp::Command::Text && (c.text.find("Part ") != std::string::npos || c.text.find('#') != std::string::npos)) CHECK(c.y >= shade);
        CHECK(pg::layout().list_y > shade && pg::layout().outfit_list_y > shade);
    };
    below_shade();
    const auto* wide = drawn("Belts and Pouches");
    CHECK(wide && wide->size < pg::layout().label_size && wide->x + 17 * wide->size * 0.45f < pg::kValueX);
    // gliding: a row coming in at the top fades in, always below the shade
    in.buttons = gsp::kPadUp, p.input(in), in.buttons = 0, p.input(in);
    for (int i = 0; i < 12; i++) p.tick(1 / 120.0f), below_shade();
    CHECK(drawn("Part 5") && (drawn("Part 5")->rgba & 255) < 255);
    // a mixed colour goes to the row's own part, not the area with the row's number
    p.areas = {Slot(12), Slot(3)};
    p.open({});
    p.input(in);
    press(gsp::kPadA);
    press(gsp::kPadDown), press(gsp::kPadDown), press(gsp::kPadLeft);
    CHECK(p.look().has(Slot(12)) && !p.look().has(Slot(0)));

    // recoloring: the shading's ratios, a black part, two parts in one block
    auto r565 = [](uint32_t c) { return uint16_t(((c >> 16 & 255) * 31 + 127) / 255 << 11 | ((c >> 8 & 255) * 63 + 127) / 255 << 5 | ((c & 255) * 31 + 127) / 255); };
    CHECK(link_masks::exchange_painted(0, 0x08467D, 0xE02020) == 0);               // the pupil stays black
    CHECK(link_masks::exchange_painted(r565(0x4A5A39), 0x4A5A39, 0xE52B36) >> 11 >= 27);
    CHECK(link_masks::exchange_painted(0, 0x000000, 0xFFFFFF) == 0xFFFF);           // a black part can be white
    link_masks::RawTexture t;
    t.width = 8, t.height = 4, t.kind = 1;
    t.image = {0x00, 0xF8, 0x1F, 0x00, 0x05, 0x05, 0x05, 0x05,   // red | blue: texels 1 1 0 0 a row
               0xE0, 0x07, 0x1F, 0x00, 0xA0, 0xA0, 0xA0, 0xA0};  // half of its texels lean on both endpoints
    t.places = {{0, 0}, {0, 1}};
    std::vector<uint8_t> codes(32);
    for (size_t i = 0; i < 32; i++) codes[i] = (i % 8) < 2 ? 1 : (i % 8) < 4 ? 2 : (i % 8) < 6 ? 1 : 2;
    std::vector<link_masks::Mixed> mix;
    const auto e = link_masks::label_by_place(t, codes, 33, &mix);
    CHECK(e.size() == 4 && e[0] == 2 && e[1] == 1 && mix.size() == 1 && mix[0].block == 1 && mix[0].codes[0] == 1 && mix[0].codes[3] == 2);
    std::vector<link_masks::Move> mv(33);
    mv[1] = {true, 0x0000FF, 0xFFFF00}, mv[2] = {true, 0xFF0000, 0x00FF00};
    auto img = t.image;
    link_masks::tint_labels(0x431, 16, 0, e, mix, mv, img.data(), nullptr);
    const auto px = link_masks::decode(1, img.data(), 8, 4);
    CHECK(px[0] == 255 && px[1] == 255 && px[2] == 0 && px[8] == 0 && px[9] == 255 && px[10] == 0);  // both parts right although the block's ends swapped
    // the cache: whole, or refused
    lm::Labels lb;
    lb.texture = "linktexS3TC", lb.endpoints = e, lb.mixed = mix, lb.slots = 6, lb.base[1] = 0x112233;
    auto packed = lm::pack_labels({lb});
    std::vector<lm::Labels> un;
    CHECK(lm::unpack_labels(packed, un) && un.size() == 1 && un[0].endpoints == e && un[0].mixed.size() == 1 && un[0].mixed[0].codes == mix[0].codes && un[0].base[1] == 0x112233);
    for (size_t n = 0; n < packed.size(); n++) CHECK(!lm::unpack_labels({packed.begin(), packed.begin() + long(n)}, un));
}

// (Dec 21 2026) pieces only the casual clothes show: parts.json's "casual_only", put into and taken out of a shape's list
static void casual_only() {
    namespace lm = link_model;
    const std::string start = R"({"id": "m", "name": "M", "clothes": {"hero": [{"name": "Tunic", "color": "102030"}], "casual": [{"name": "Tunic", "color": "102030"}]},
        "masks": {"linktexS3TC": [{"part": "Tunic", "file": "a.png"}]})";
    const std::string head(128, 'a');
    lm::Model m;
    std::string why;
    CHECK(lm::parse(start + "}", m, why) && m.casual_only.empty() && m.file_head.empty());
    auto with = [&](const std::string& h, const std::string& at, const std::string& list) {
        return start + R"(, "casual_only": {"head": ")" + h + R"(", "shapes": [{"shape": "ear", "offset": )" + at + R"(, "vertices": 300, "indices": [)" + list + "]}]}}";
    };
    CHECK(lm::parse(with(head, "4096", "1, 2, 259"), m, why) && m.casual_only.size() == 1 && m.casual_only[0].offset == 4096 && m.file_head.size() == 64 && m.file_head[0] == 0xAA);
    const std::vector<uint8_t> list = {0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 1, 3};
    CHECK(m.casual_only[0].list == list);
    std::vector<uint8_t> mem = list;
    CHECK(!lm::set_casual_only(mem.data(), m.casual_only[0], true) && mem == list);
    CHECK(lm::set_casual_only(mem.data(), m.casual_only[0], false) && mem == std::vector<uint8_t>(12, 0));
    CHECK(!lm::set_casual_only(mem.data(), m.casual_only[0], false));
    CHECK(lm::set_casual_only(mem.data(), m.casual_only[0], true) && mem == list);
    CHECK(!lm::parse(with("aa", "4096", "1, 2, 3"), m, why));      // no head to find the model by
    CHECK(!lm::parse(with(head, "4097", "1, 2, 3"), m, why));     // not on a whole index
    CHECK(!lm::parse(with(head, "4096", "1, 2"), m, why));        // not whole triangles
    CHECK(!lm::parse(with(head, "4096", "1, 2, 300"), m, why));   // past the shape's points
}

// (Dec 22 2026) a spot always a darker shade of a part (parts.json "shades"): its own colour, then the part's darkened
static void shades() {
    namespace lm = link_model;
    auto text = [](const std::string& s) {
        return R"({"id": "m", "name": "M", "clothes": {"hero": [{"name": "Hair", "color": "AD9442"}, {"name": "Tunic", "color": "102030"}], "casual": [{"name": "Hair", "color": "AD9442"}]},
            "masks": {"linktexS3TC": [{"part": "Hair", "file": "a.png"}]}, "shades": [{)" + s + "}]}";
    };
    const std::string good = R"("part": "Hair", "texture": "linktexS3TC", "color": "6B5231", "size": [8, 4], "area": [4, 0, 8, 4])";
    lm::Model m;
    std::string why;
    CHECK(lm::parse(text(good), m, why) && m.textures.size() == 1 && m.textures[0].shades.size() == 1 && m.textures[0].shades[0].slot == Slot::kHair);
    CHECK(m.rows[0].size() == 2 && m.extra_ids.empty());  // no row of its own
    for (const char* bad : {R"("part": "Tunic", "texture": "linktexS3TC", "color": "6B5231", "size": [8, 4], "area": [4, 0, 8, 4])",
                            R"("part": "Hair", "texture": "other", "color": "6B5231", "size": [8, 4], "area": [4, 0, 8, 4])",
                            R"("part": "Hair", "texture": "linktexS3TC", "color": "6B5231", "size": [8, 4], "area": [4, 0, 4, 4])",
                            R"("part": "Hair", "texture": "linktexS3TC", "color": "6B5231", "size": [8, 4], "area": [4, 0, 9, 4])",
                            R"("part": "Hair", "texture": "linktexS3TC", "color": "no", "size": [8, 4], "area": [4, 0, 8, 4])"}) {
        lm::Model none;
        CHECK(!lm::parse(text(bad), none, why));
    }
    CHECK(lm::parse(text(good), m, why));
    CHECK(lm::shade_of(0xAD9442, 0xAD9442, 0x6B5231) == 0x6B5C29 && lm::shade_of(0, 0xAD9442, 0x6B5231) == 0 && lm::shade_of(0xFFFFFF, 0xAD9442, 0x6B5231) == 0x9E9E9E);
    // two blocks of the hair's mask: the first the hair, the second its shade
    link_masks::RawTexture t;
    t.width = 8, t.height = 4, t.kind = 1;
    t.image = {0xA8, 0xAC, 0xA7, 0xAC, 0, 0, 0, 0, 0x86, 0x6A, 0x85, 0x6A, 0, 0, 0, 0};
    t.places = {{0, 0}, {0, 1}};
    const std::vector<lm::MaskPixels> masks = {lm::MaskPixels{8, 4, std::vector<uint8_t>(32, 1)}};
    const lm::Labels made = lm::label(t, m.textures[0], masks);
    CHECK(made.shades.size() == 1 && made.endpoints.size() == 4 && made.endpoints[0] == 1 && made.endpoints[2] == lm::kMaxSlots + 1);
    std::vector<lm::Labels> back;
    CHECK(lm::unpack_labels(lm::pack_labels({made}), back) && back.size() == 1 && back[0].shades.size() == 1 && back[0].shades[0].rgb == 0x6B5231);
    const link_masks::Mask none;
    lm::Look look;
    CHECK(!lm::moves_of(look, m, &back[0], none).back().on);  // no colour chosen: left as it is
    look.put(Slot::kHair, 0x3050D0);
    const auto mv = lm::moves_of(look, m, &back[0], none);
    auto img = t.image;
    link_masks::tint_labels(0x431, 16, 0, back[0].endpoints, back[0].mixed, mv, img.data(), nullptr);
    const auto px = link_masks::decode(1, img.data(), 8, 4);
    CHECK(px[2] > 190 && px[16 + 2] > 115 && px[16 + 2] < 140 && px[16] < px[16 + 1] && px[16 + 1] < px[16 + 2]);  // blue, and a darker blue
}

int main() {
    record();
    casual_only();
    shades();
    presets();
    areas();
    save_files();
    page();
    hint_shift();
    heros_clothes();
    look_images();
    custom_model();
    irises();
    printf("link_appearance_test: %d checks passed\n", g_checks);
    return 0;
}
