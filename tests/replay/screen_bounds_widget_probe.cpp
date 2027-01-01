// The probe for verify_screen_bounds_widget.py: the reconstruction and the enhanced update (P0250), with recorders for what
// they call: the widget's base update 00999750, the stored preferences 009496e0, the screen's setting 0097fbf0 and the
// showing 0098ae60.
#include <cstring>

#include "pc_frontend.h"
#include "ui/screen_bounds_widget.h"

namespace {
uint64_t g_log[64];
uint32_t g_n;
float g_stored[4];
bool g_has, g_base_loads;
uint64_t g_mode;
float g_right, g_up;
void log(uint64_t v) { if (g_n < 64) g_log[g_n++] = v; }
uint64_t bits(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }

D1_GAME_ABI void base(uint8_t* w) { log(1), log(uint64_t(w)); if (g_base_loads) w[0x140] = 1; }
D1_GAME_ABI const float* stored(uint32_t player) { log(2), log(player); return g_has ? g_stored : nullptr; }
D1_GAME_ABI uint64_t mode() { log(3); return g_mode; }
D1_GAME_ABI void show(float x, float y, uint8_t* w) { log(4), log(bits(x)), log(bits(y)), log(uint64_t(w)); }
}  // namespace

bool d1::render::direction_keys(float& right, float& up) {
    right = g_right, up = g_up;
    return right != 0.0f || up != 0.0f;
}
namespace d1::ui {
D1_GAME_ABI void screen_bounds_widget_update_enhanced(ScreenBoundsWidget* w);
}

extern "C" {
uint64_t probe_hook(int i) {
    void* const f[] = {reinterpret_cast<void*>(base), reinterpret_cast<void*>(stored), reinterpret_cast<void*>(mode), reinterpret_cast<void*>(show)};
    return uint64_t(f[i]);
}
void probe_case(int has, int base_loads, uint64_t m, const float* v) {
    g_n = 0, g_has = has != 0, g_base_loads = base_loads != 0, g_mode = m;
    std::memcpy(g_stored, v, sizeof g_stored);
}
void probe_keys(float right, float up) { g_right = right, g_up = up; }
uint32_t probe_log(uint64_t* out) { std::memcpy(out, g_log, g_n * 8); return g_n; }
void recon(void* w) { d1::ui::screen_bounds_widget_update(static_cast<d1::ui::ScreenBoundsWidget*>(w)); }
void recon_enhanced(void* w) { d1::ui::screen_bounds_widget_update_enhanced(static_cast<d1::ui::ScreenBoundsWidget*>(w)); }
}
