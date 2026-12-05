// SPDX-License-Identifier: MPL-2.0
// Effect sizes for game objects whose fire ignores the actor's scale (Dec 4 2026): the bonbori flame (game:flame)
// starts its fire through the shared particle factory (dPa, 025A847C, hooked in aspect.cpp) at its own size. A
// game:flame placed with a scale below 1 registers its position here (story_actors.cpp, every frame while it is
// there); the factory hook scales any effect started within kEffectScaleReach units of it. Header-only, so the hook's
// translation unit needs nothing else linked.
#pragma once
#include <cmath>
#include <cstdint>
#include <mutex>
#include <vector>

namespace effect_scale {
struct Point { float x = 0, y = 0, z = 0, scale = 1; };
inline constexpr float kEffectScaleReach = 60.0f;  // game units (0.6 m)
inline std::mutex& mu() { static std::mutex m; return m; }
inline std::vector<Point>& points() { static std::vector<Point> p; return p; }
// 16 bytes of guest memory for the scale vector handed to the factory (guest_mods.cpp allocates it at setup)
inline uint32_t& vector() { static uint32_t v = 0; return v; }
inline void set(std::vector<Point> p) { std::lock_guard<std::mutex> l(mu()); points().swap(p); }
// the scale for an effect started at (x, y, z), and how far it is from the nearest point (any distance)
inline bool at(float x, float y, float z, float& scale, float& distance) {
    std::lock_guard<std::mutex> l(mu());
    distance = INFINITY;
    for (const auto& p : points()) {
        const float d = std::sqrt((x - p.x) * (x - p.x) + (y - p.y) * (y - p.y) + (z - p.z) * (z - p.z));
        if (d < distance) distance = d, scale = p.scale;
    }
    return distance <= kEffectScaleReach;
}
// (Dec 4 2026, a probe) emitters made near a small game:flame by the low-level emitter maker (02821448), whatever
// called it: their first calc logs which of their fields hold the size the particles get (interp_fx.cpp)
inline std::vector<uint32_t>& watched() { static std::vector<uint32_t> w; return w; }
inline void watch(uint32_t emitter) { std::lock_guard<std::mutex> l(mu()); if (watched().size() < 8) watched().push_back(emitter); }
inline bool take(uint32_t emitter) {
    std::lock_guard<std::mutex> l(mu());
    for (auto it = watched().begin(); it != watched().end(); ++it)
        if (*it == emitter) { watched().erase(it); return true; }
    return false;
}
}  // namespace effect_scale
