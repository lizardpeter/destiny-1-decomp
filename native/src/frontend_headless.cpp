// Explicit headless PC frontend for development and server-side testing.
#include "pc_frontend.h"
#include "settings.h"
#include <cstdio>
namespace d1::render {
bool window_active() { return false; }
bool read_controller(controller::State&) { return false; }
void controller_feedback(float, float, float, float, float) {}
void bound_input(BoundInput& out) { out = {}; }
void step_input(int64_t, bool, BoundInput& out, int32_t& dx, int32_t& dy) { out = {}, dx = dy = 0; }
bool pending_mouse_motion(int32_t&, int32_t&) { return false; }
bool menu_pointer(float, float, float&, float&) { return false; }
WeaponRequest weapon_keys() { return {}; }
// headless testing: D1_PROMPTS=keyboard labels every glyph "[#<code>]"
bool keyboard_prompts() { return d1::settings().prompts == "keyboard"; }
int prompt_label(uint32_t glyph, char16_t* out, int max) {
    char text[16];
    const int n = std::snprintf(text, sizeof text, "[#%X]", unsigned(glyph));
    int k = 0;
    for (; k < n && k < max - 1; ++k) out[k] = char16_t(text[k]);
    out[k] = 0;
    return k;
}
void run_window_loop() {}

} // namespace d1::render
namespace d1::frontend {
void drawable_size(uint32_t& w, uint32_t& h) { w = 1920, h = 1080; }  // (no window: what the frames are)
void set_status(const char*) {}  // (no title to show it in)
bool show_progress(const char*, const char*) { return true; }
}
