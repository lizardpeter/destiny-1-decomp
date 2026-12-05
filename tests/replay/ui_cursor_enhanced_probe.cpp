// The probe for verify_ui_cursor_enhanced.py: the enhanced ui_cursor_update (P0022) with the faithful test's
// recorders, and the menu pointer set by the test.
#include "ui_cursor_probe.cpp"
#include "pc_frontend.h"

namespace {
bool g_moved;
float g_px, g_py, g_cx, g_cy;
}
bool d1::render::menu_pointer(float cursor_x, float cursor_y, float& x, float& y) {
    g_cx = cursor_x, g_cy = cursor_y;
    if (!g_moved) return false;
    x = g_px, y = g_py;
    return true;
}
namespace d1::ui {
D1_GAME_ABI void ui_cursor_update_enhanced(float dt, UiCursor* c, const UiCursorTuning* t);
}
extern "C" {
void probe_pointer(int moved, float x, float y) { g_moved = moved != 0, g_px = x, g_py = y; }
void probe_pointer_cursor(float* out) { out[0] = g_cx, out[1] = g_cy; }
void recon_enhanced(float dt, void* c, void* t) {
    d1::ui::ui_cursor_update_enhanced(dt, static_cast<d1::ui::UiCursor*>(c), static_cast<const d1::ui::UiCursorTuning*>(t));
}
}
