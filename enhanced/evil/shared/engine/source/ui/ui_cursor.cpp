// Enhanced ui_cursor_update (00a7e060), P0022: the menu cursor is a mouse pointer.
//
// The console's cursor is moved by the stick: the stick events (00a7de40) add to its velocity, and each frame
// the velocity is slowed by the tuning's curves and added to the position. Here, while the mouse moves, the
// cursor goes exactly where the mouse is in the window (render::menu_pointer: the window position as a
// fraction of its size, in the cursor's screen space), kept in the cursor's area like any position. The
// moving state (still, started, moving, stopped) follows the pointer's motion, so hover and selection work as
// with the stick, and the stick keeps working when the mouse is still. While this runs, the frontend releases
// the mouse from look capture so its position is the OS pointer's.
#include "ui/ui_cursor.h"
#include "pc_frontend.h"

namespace d1::ui {

D1_GAME_ABI void ui_cursor_update_enhanced(float dt, UiCursor* c, const UiCursorTuning* t) {
    const __m128 two = image_global<__m128>(0x01ac63d0);
    float w = 0.0f, h = 0.0f;
    game_function<D1_GAME_ABI void(float*, float*)>(0x008b6c60)(&w, &h);
    float px = 0.0f, py = 0.0f;
    const float cx = w > 0.0f ? _mm_cvtss_f32(c->position) / w : 0.5f;
    const float cy = h > 0.0f ? _mm_cvtss_f32(_mm_shuffle_ps(c->position, c->position, 1)) / h : 0.5f;
    if (w > 0.0f && h > 0.0f && render::menu_pointer(cx, cy, px, py)) {  // P0022
        const __m128 target = _mm_setr_ps(px * w, py * h, 0.0f, 1.0f);
        // this frame's move in screen fractions, for the moving state only
        const __m128 screen = _mm_setr_ps(w, h, 1.0f, 1.0f);
        const __m128 move = _mm_div_ps(_mm_sub_ps(target, c->position), screen);
        c->velocity = _mm_and_ps(move, _mm_castsi128_ps(_mm_setr_epi32(-1, -1, 0, 0)));
        ui_cursor_state(c);
        ui_cursor_place(c, target, two);
        c->velocity = _mm_setzero_ps();  // (the stick's integration must not carry the pointer's move on)
        return;
    }
    ui_cursor_update(dt, c, t);
}
D1_ENHANCED(00a7e060, ui_cursor_update_enhanced);

}  // namespace d1::ui
