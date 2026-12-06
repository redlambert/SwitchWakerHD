#pragma once
// (Dec 6 2026) A trace tag the mods set around their draw passes, read by the renderer to log where those draws
// go (WWHD_NOTEBOOK_TRACE: gfx/deko/draw.cpp, mods/story_lyt_screen.cpp). 0: no tag.
#include <atomic>

namespace draw_tag {
enum : int {
    kNone = 0,
    kPrimaryPass = 1,  // the game's drawPrimaryScreens (the item menu on the GamePad)
    kHudPass = 2,      // the game's drawHudScreens (the TV)
    kOurLayout = 3,    // a mod layout drawn after one of them (story_lyt_screen draw_after)
};
inline std::atomic<int> current{kNone};
inline std::atomic<bool> tracing{false};
inline const char* name(int t) {
    switch (t) {
    case kPrimaryPass: return "game GamePad pass";
    case kHudPass: return "game TV pass";
    case kOurLayout: return "mod layout";
    default: return "?";
    }
}
}  // namespace draw_tag
