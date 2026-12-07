#pragma once
#include <cstdint>
struct ImDrawData;
struct ImDrawList;
struct ImDrawCmd;
namespace overlay::guesthud {
bool active(); // includes renderer texture retirement work
// physical presentation pixels: the TV picture (the file select's quit button) and the game's picture
// (gfx::game_picture_box: the code mods' TV layer; the GamePad picture in One screen mode's Off-TV Play)
void set_regions(float tv_x,float tv_y,float tv_width,float tv_height,bool tv_visible,
                 float x,float y,float width,float height,bool visible);
// (Dec 6 2026) renderers that never call set_regions (deko3d: the TV layer over the whole window): the window's
// pixels per TV unit for the lists' text (0 before), and whether the TV layer covers the same picture as the GamePad
// layer (the GamePad picture filling the window): then a list for both screens (screen 2) is drawn once, by the TV layer
void set_window_tv(float pixels_per_unit,bool tv_covers_gamepad);
void blend_callback(const ImDrawList*,const ImDrawCmd*); // backend-recognized alpha/additive marker
bool image_texture(uint64_t id); // PNG samples are display-encoded
void backend_destroyed(); // after the backend releases registered GPU textures
void frame();  // after ImGui::NewFrame(), before ImGui::Render()
ImDrawData* gamepad_frame(float width,float height); // copied draw data, valid until next call
ImDrawData* gamepad_region(float target_width,float target_height,float x,float y,float width,float height,float opacity);
}
