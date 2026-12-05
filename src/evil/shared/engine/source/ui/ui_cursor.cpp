// ui_cursor_update (00a7e060): one frame of the menu cursor. The stick events (00a7de40) add to the cursor's
// velocity; here the velocity is slowed by the tuning's curves (by direction, and by the stick's magnitude),
// the moving state advances (still, started, moving, stopped), and the position moves by velocity x dt x the
// screen size, kept inside the cursor's area, with the normalized position (-1 to 1) beside it.
// The file path is a proposal (docs/source-tree.md); the names are made up (records/names.tsv).
#include "ui/ui_cursor.h"

#include <cmath>

namespace d1::ui {

namespace {
// A curve's value at x (00237710: curve, the input splatted, 0, the output).
float curve(const uint8_t* def, float x) {
    alignas(16) float in[4] = {x, x, x, x};
    alignas(16) float out[4];
    game_function<D1_GAME_ABI void(const uint8_t*, const float*, int32_t, float*)>(0x00237710)(def + 8, in, 0, out);
    return out[0];
}

// One axis slowed toward its curve's value: v - damping x (v - sign(v) x curve(|v|)) (sign(0) is v itself).
float slow(float v, int32_t handle, float damping) {
    if (handle == -1) return v;
    const uint8_t* def = tag_data(handle);
    if (!def) return v;
    const float c = curve(def, std::fabs(v));
    float s;
    if (!(v >= 0.0f)) s = -1.0f;
    else if (-0.0f >= v) s = v;
    else s = 1.0f;
    return v - damping * (v - s * c);
}

__m128 xy(__m128 v) { return _mm_and_ps(v, _mm_castsi128_ps(_mm_setr_epi32(-1, -1, -1, 0))); }
__m128 w_one(__m128 v) { return _mm_or_ps(xy(v), _mm_setr_ps(0.0f, 0.0f, 0.0f, 1.0f)); }
}  // namespace

void ui_cursor_state(UiCursor* c) {
    int8_t st = c->state;
    if (st == 3) c->state = 0, st = 0;
    else if (st == 1) c->state = 2, st = 2;
    const __m128 v = c->velocity;
    const float vx = std::fabs(_mm_cvtss_f32(v));
    const float vy = std::fabs(_mm_cvtss_f32(_mm_shuffle_ps(v, v, 1)));
    if (0.0001f > vx && 0.0001f > vy) {
        if (st == 2) c->state = 3;
    } else if (st == 0) {
        c->state = 1;
    }
}

void ui_cursor_place(UiCursor* c, __m128 p, __m128 two) {
    p = w_one(p);
    const __m128 lo = c->region_min, size = c->region_size;
    const __m128 q = w_one(_mm_min_ps(_mm_max_ps(p, lo), _mm_add_ps(lo, size)));
    c->position = q;
    const __m128 n = _mm_div_ps(_mm_sub_ps(q, xy(lo)), size);
    c->normalized = w_one(_mm_add_ps(_mm_mul_ps(two, n), _mm_set1_ps(-1.0f)));
}

void ui_cursor_move(float dt, UiCursor* c, __m128 two) {
    ui_cursor_state(c);
    if (dt + -0.034f >= 0.0f) dt = 0.034f;
    c->velocity = xy(_mm_mul_ps(_mm_set1_ps(dt), c->velocity));
    float w = 0.0f, h = 0.0f;
    game_function<D1_GAME_ABI void(float*, float*)>(0x008b6c60)(&w, &h);
    const __m128 screen = _mm_setr_ps(w, h, 0.0f, 0.0f);
    ui_cursor_place(c, _mm_add_ps(_mm_mul_ps(screen, c->velocity), c->position), two);
}

D1_GAME_ABI void ui_cursor_update(float dt, UiCursor* c, const UiCursorTuning* t) {
    const __m128 two = image_global<__m128>(0x01ac63d0);  // (data the engine fills; 2 in each lane)
    if (t) {
        float damping = 1.0f;
        __m128 v = c->velocity;
        if (t->damping != -1) {
            if (const uint8_t* def = tag_data(t->damping)) {
                const float mag = std::sqrt(c->stick[0] * c->stick[0] + c->stick[1] * c->stick[1]);
                damping = curve(def, mag);
            }
        }
        float x = _mm_cvtss_f32(v);
        float y = _mm_cvtss_f32(_mm_shuffle_ps(v, v, 1));
        x = slow(x, 0.0f > x ? t->slow_left : t->slow_right, damping);
        y = slow(y, 0.0f > y ? t->slow_down : t->slow_up, damping);
        c->velocity = _mm_setr_ps(x, y, 0.0f, 0.0f);
    }
    ui_cursor_move(dt, c, two);
}
D1_FAITHFUL(00a7e060, ui_cursor_update);

}  // namespace d1::ui
