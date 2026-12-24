// game_time_advance (00591710) and set_current_tick (00591700) and count_tick (00591ba0), include/engine/frame/game_time.h. Verified by tests/replay/verify_game_time.py.
// The file path is a proposal (docs/source-tree.md); the names are made up (records/names.tsv).
#include "engine/frame/game_time.h"

#include <cmath>

namespace d1::engine {
namespace {

bool simulation_ready() { return game_function<D1_GAME_ABI bool()>(0x00906e00)(); }
float tick_period_seconds() { return game_function<D1_GAME_ABI float()>(0x00593890)(); }
float ticks_per_second() { return game_function<D1_GAME_ABI float()>(0x005938b0)(); }

bool paused() { return game_time()->started && (game_time_control()->flags & 2); }
bool real_time(float speed) { return std::isfinite(speed - 1.0f) && std::fabs(speed - 1.0f) < 0.001f; }

// Ticks of another length: fewer or more of them a second, the world's speed the other way round.
void set_tick_length(float length) {
    if (!(length - 0.01f >= 0.0f)) length = 0.01f;
    const int32_t* const usual = game_function<D1_GAME_ABI const int32_t*()>(0x009067e0)();
    const int32_t rate = int32_t(std::lrintf(float(*usual) / length));
    game_time()->tick_rate = rate;
    game_time()->tick_seconds = 1.0f / float(rate);
    game_time_control()->speed = float(*usual) / float(rate);
}

// The most ticks one frame may run.
int32_t most_ticks(bool by_speed) {
    const bool exact = game_function<D1_GAME_ABI bool()>(0x001dad30)();
    int32_t most = game_function<D1_GAME_ABI int32_t()>(0x00b9f400)();
    int32_t queued = 0;
    if (game_function<D1_GAME_ABI bool(int32_t*)>(0x0093e0a0)(&queued) && queued < most) most = queued;
    if (!by_speed) return most;
    const float speed = game_time_control()->speed;
    if (exact) return real_time(speed) || most <= 10 ? most : 10;
    float twice = speed + speed;
    if (!(twice - 2.0f >= 0.0f)) twice = 2.0f;
    if (twice - 10.0f >= 0.0f) twice = 10.0f;
    const int32_t limit = int32_t(std::lrintf(twice));
    return limit < most ? limit : most;
}

}  // namespace

void game_time_advance_as(float elapsed, float* seconds, int32_t* ticks, float* real_seconds, int32_t* real_ticks,
                          bool one_tick_a_frame, bool limit_by_speed) {
    if (game_function<D1_GAME_ABI bool()>(0x00906f70)())
        game_time_control()->speed = game_function<D1_GAME_ABI float()>(0x0093d580)();

    GameTimeControl* const control = game_time_control();
    if (simulation_ready() && control->change_seconds > 0.0f) {
        control->change_elapsed = elapsed + control->change_elapsed;
        if (control->change_seconds > control->change_elapsed) {
            const float part = control->change_elapsed / control->change_seconds;
            set_tick_length((1.0f - part) * control->change_from + part * control->change_to);
        } else {
            set_tick_length(control->change_to);
            control->change_seconds = 0.0f;
        }
    }

    int32_t due = 0;
    float due_seconds = 0.0f, remainder = 0.0f;
    if (simulation_ready() && !paused() && game_time_control()->speed > 0.0f) {
        const int32_t most = most_ticks(limit_by_speed);
        due_seconds = game_time_control()->speed * elapsed;
        const float exact = due_seconds * ticks_per_second() + control->remainder;
        due = int32_t(exact);
        if (due > most) {
            // Too many: the rest of the time is lost.
            due = most;
            due_seconds = float(due) * tick_period_seconds();
            remainder = control->remainder;
        } else {
            remainder = exact - float(due);
        }
    }
    control->remainder = remainder;

    int32_t frame_ticks = due;
    float frame_seconds = due_seconds;
    if (one_tick_a_frame && real_time(game_time_control()->speed) && !paused() && elapsed > 0.0f) {
        frame_seconds = game_time()->tick_seconds;
        frame_ticks = 1;
    }
    if (image_global<uint8_t>(0x026bc890)) {
        due_seconds = tick_period_seconds();
        due = 1;
    }
    *seconds = frame_seconds;
    *ticks = frame_ticks;
    *real_seconds = due_seconds;
    *real_ticks = due;
}

D1_GAME_ABI void set_current_tick(int32_t tick) { game_time()->ticks = uint32_t(tick); }
D1_FAITHFUL(00591700, set_current_tick);

D1_GAME_ABI void count_tick(const TickInput* input) {
    GameTime* const time = game_time();
    time->unknown_10[0] = input->values[0];
    time->unknown_10[1] = input->values[1];
    ++time->ticks;
}
D1_FAITHFUL(00591ba0, count_tick);

D1_GAME_ABI void game_time_advance(float elapsed, float* seconds, int32_t* ticks, float* real_seconds,
                                   int32_t* real_ticks) {
    game_time_advance_as(elapsed, seconds, ticks, real_seconds, real_ticks, image_global<uint8_t>(0x018dcaa4) != 0, true);
}
D1_FAITHFUL(00591710, game_time_advance);

}  // namespace d1::engine
