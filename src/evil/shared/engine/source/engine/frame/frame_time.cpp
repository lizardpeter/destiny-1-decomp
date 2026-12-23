// frame_time_publish (00591d40), include/engine/frame/frame_time.h. Verified by tests/replay/verify_frame_time.py.
// The file path is a proposal (docs/source-tree.md); the names are made up (records/names.tsv).
#include "engine/frame/frame_time.h"

#include <immintrin.h>

#include "engine/frame/game_time.h"

namespace d1::engine {
namespace {

float seconds(int64_t us) { return float(us) * 1e-06f; }
bool stopped() { return game_function<D1_GAME_ABI bool()>(0x00001490)(); }
uint8_t& stopped_flag() { return reinterpret_cast<uint8_t*>(game_time_control())[2]; }

}  // namespace

D1_GAME_ABI void frame_time_publish(int32_t previous, int32_t next) {
    FrameInfo* const last = frame_info(previous);
    FrameInfo* const now = frame_info(next);
    stopped_flag() = stopped();
    int64_t elapsed = 0;
    if (!stopped() && !stopped_flag()) {
        elapsed = now->start - last->start;
        if (elapsed >= 10000000) elapsed = 10000000;
        else if (elapsed < 0) elapsed = 0;
    }
    now->measured = now->elapsed = elapsed;
    now->real_total = elapsed + last->real_total;

    float game = 0.0f, real = 0.0f;
    int32_t ticks = 0, real_ticks = 0;
    const bool first = last->passes_left == 0;
    if (!first) {
        ticks = 1;
        now->step = now->extra_step;
        now->passes_left = last->passes_left - 1;
        now->start = last->start;
        now->real_total = last->real_total;
        now->measured = last->measured;
        now->elapsed = last->elapsed;
        now->game = last->game;
    } else if (game_function<D1_GAME_ABI bool()>(0x00b9ff20)()) {
        game_function<D1_GAME_ABI void(float, float*, int32_t*, float*, int32_t*)>(0x00591710)(
            seconds(now->elapsed), &game, &ticks, &real, &real_ticks);
        now->game = _mm_cvttss_si64(_mm_set_ss(game * 1000000.0f));
        now->passes_left = ticks > 0 ? ticks - 1 : 0;
        now->step = now->game - now->extra_step * now->passes_left;
    } else {
        now->passes_left = 0;
        now->game = now->step = 0;
    }
    now->game_total = now->step + last->game_total;

    uint32_t& index = image_global<uint32_t>(0x026c7048);
    FrameTime& out = (&image_global<FrameTime>(0x026c6fd8))[int64_t(int32_t(index)) ^ 1];
    out.info = uint32_t(next);
    out.elapsed = seconds(now->elapsed);
    out.measured = seconds(now->measured);
    out.step = seconds(now->step);
    out.seconds = seconds(now->game);
    out.ticks = ticks;
    out.real_seconds = real;
    out.real_ticks = real_ticks;
    out.has_tick = ticks > 0;
    out.ticked = 0;
    out.first_pass = first;
    out.last_pass = now->passes_left == 0;
    out.last_pass_too = now->passes_left == 0;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    *reinterpret_cast<uint8_t*>(&index) ^= 1;
    *last = *now;
}
D1_FAITHFUL(00591d40, frame_time_publish);

}  // namespace d1::engine
