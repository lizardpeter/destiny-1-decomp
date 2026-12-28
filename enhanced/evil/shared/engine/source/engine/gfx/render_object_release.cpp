// P0226: a render object is freed a frame after the game gave it up, not a tick after. The renderer still draws the
// frame before while the game works on the next one. On the console a frame has one tick, so both are the same; with
// several ticks in a frame the second one freed what the first gave up, under the renderer. The ring moves on in a
// frame's last pass and is freed in its first (docs/frame-scheduler.md, "Once a frame or once a tick").
#include "engine/gfx/render_object_release.h"

#include "engine/frame/tick_stage.h"

namespace d1::engine {

D1_GAME_ABI void free_released_render_objects_enhanced() {
    if (frame_time_now().first_pass) free_released_render_objects();
}
D1_ENHANCED(008046a0, free_released_render_objects_enhanced);

D1_GAME_ABI void advance_released_render_objects_enhanced() {
    if (frame_time_now().last_pass) advance_released_render_objects();
}
D1_ENHANCED(00803cc0, advance_released_render_objects_enhanced);

}  // namespace d1::engine
