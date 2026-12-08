#pragma once
// (Dec 7 2026, build 21) Called around the HD's shadow map setup, so a mod can change what the shadows are cast from
// for the length of those calls only (everything it writes is put back when the call returns). Kinds:
//   0  updateShadowSurface (027987BC, interp_fx.cpp): obj = the layer's shadow surface (its cascades are built here)
//   1  uploadShadowEnvironment (027FB678, interp_fx.cpp): obj = the shadow environment (uploaded for drawing)
//   2  the culling cascade job's setup (027C93A8, interp.cpp, a worker thread): obj = its r3. Never on the Switch:
//      027C93A8 stays in tools/recomp/switch_skip_hooks.txt (0 and 1 were taken out of it in build 22; build 21 had
//      all three left out there, so none ran: `0 shadow setup call(s)` in Alec's 23:12 log)
// Link's color picker mode (mods/link_appearance_port.cpp) uses it to cast the shadows from Link's own light while
// its page is open. Null: nothing. Runs on the render threads and the worker: the callbacks must be thread safe.
#include <cstdint>

namespace shadow_hook {
inline void (*before)(int kind, uint32_t obj) = nullptr;
inline void (*after)(int kind, uint32_t obj) = nullptr;
struct Scope {
    int kind;
    uint32_t obj;
    Scope(int k, uint32_t o) : kind(k), obj(o) {
        if (auto b = before) b(kind, obj);
    }
    ~Scope() {
        if (auto a = after) a(kind, obj);
    }
};
}  // namespace shadow_hook
