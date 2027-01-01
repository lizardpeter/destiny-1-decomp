// Enhanced screen_bounds_widget_update (00ab05c0), P0250: the move keys and the arrow keys set the screen bounds.
//
// The page is changed by the left stick's events alone (00ab0680), and the keyboard is no stick here (P0019): nothing
// a player without a controller pressed did anything. Here the held keys change the bounds directly, before the frame
// shows them. The original's speed is per event, one a frame at the console's 30 frames a second; the keys go by time,
// so that the speed is the same at any frame rate.
#include <algorithm>
#include <chrono>

#include "pc_frontend.h"
#include "ui/screen_bounds_widget.h"

namespace d1::ui {

namespace {
constexpr float kEventsPerSecond = 30.0f;

float moved(float bound, float by) { return std::clamp(bound + by, kSmallestScreenBounds, kLargestScreenBounds); }
}  // namespace

D1_GAME_ABI void screen_bounds_widget_update_enhanced(ScreenBoundsWidget* w) {
    float right = 0.0f, up = 0.0f;
    const bool held = render::direction_keys(right, up);
    using clock = std::chrono::steady_clock;
    static clock::time_point last;
    const auto now = clock::now();
    const float seconds = std::min(std::chrono::duration<float>(now - last).count(), 0.1f);
    last = now;
    if (held && w->player <= 3 && w->loaded) {
        const float by = w->speed * kEventsPerSecond * seconds;
        if (w->directions & 1) w->width = moved(w->width, by * right);
        if (w->directions & 2) w->height = moved(w->height, by * up);
    }
    screen_bounds_widget_update(w);
}
D1_ENHANCED(00ab05c0, screen_bounds_widget_update_enhanced);

}  // namespace d1::ui
