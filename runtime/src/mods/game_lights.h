// SPDX-License-Identifier: MPL-2.0
// Lights of the port's own (Dec 5 2026): an actor with "lights" in its manifest entry gets point lights of the game's
// own kind next to it, registered with the game's environment like a flame's or a torch's: each light's record
// (LIGHT_INFLUENCE: position, colour, power, flicker) is handed to dKy_plight_set (025564B4) and taken back with
// dKy_plight_cut (0255A374). The game then lights models and ground near it with its own cel-shaded light code,
// flicker included (story_actors.cpp service_lights).
//
// The record's layout is the GameCube decompilation's (unconfirmed for HD): position f32 x3 at +0x00, colour s16
// r,g,b,a at +0x0C, power f32 at +0x14, fluctuation (flicker) f32 at +0x18, index at +0x1C. The port's records live
// in guest memory (kSlots of kRecordBytes, guest_mods.cpp allocates them) and are built by the game's own constructor
// (LIGHT_INFLUENCE ct, 025637D4) before the fields are set.
//
// Every record the game itself registers is noted here too (the hooks in true60_test.cpp), so the game log shows what
// the game's own lights hold ("[lights] the game's ... light" lines): that confirms the layout and gives numbers that
// match the game's own lamps. Header-only, so the hooks' translation unit needs nothing else linked.
#pragma once
#include <cstdint>
#include <mutex>
#include <vector>

namespace game_lights {
inline constexpr uint32_t kRecordBytes = 0x40, kSlots = 8;
inline constexpr uint32_t kPos = 0x00, kColor = 0x0C, kPower = 0x14, kFlicker = 0x18;
// kSlots * kRecordBytes of guest memory (guest_mods.cpp)
inline uint32_t& memory() {
    static uint32_t m = 0;
    return m;
}
inline bool own(uint32_t record) {
    return memory() && record >= memory() && record < memory() + kSlots * kRecordBytes;
}

// The game's own registrations: kind 0 a point light (dKy_plight_set), 1 an effect light (dKy_efplight_set)
struct Seen {
    uint32_t record = 0, caller = 0;
    int kind = 0;
    int age = 0, logs = 0;
};
inline std::mutex& mu() {
    static std::mutex m;
    return m;
}
inline std::vector<Seen>& seen() {
    static std::vector<Seen> s;
    return s;
}
inline void note_set(uint32_t record, uint32_t caller, int kind) {
    if (!record || own(record)) return;
    std::lock_guard<std::mutex> l(mu());
    for (auto& s : seen())
        if (s.record == record && s.kind == kind) {
            s.caller = caller;
            return;
        }
    if (seen().size() < 64) seen().push_back({record, caller, kind});
}
inline void note_cut(uint32_t record, int kind) {
    std::lock_guard<std::mutex> l(mu());
    for (auto it = seen().begin(); it != seen().end(); ++it)
        if (it->record == record && it->kind == kind) {
            seen().erase(it);
            return;
        }
}
// every seen record ages by one each frame; returns those to log now (just registered, and again 150 frames later),
// 96 log lines at most in all
inline std::vector<Seen> due() {
    std::lock_guard<std::mutex> l(mu());
    std::vector<Seen> out;
    static int total = 0;
    for (auto& s : seen()) {
        ++s.age;
        if (total < 96 && ((s.logs == 0 && s.age >= 2) || (s.logs == 1 && s.age >= 150))) {
            ++s.logs;
            ++total;
            out.push_back(s);
        }
    }
    return out;
}
}  // namespace game_lights
