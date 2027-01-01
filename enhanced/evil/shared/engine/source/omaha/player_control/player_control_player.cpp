// Enhanced player_control_update_player (0091b500), P0020: mouse look through the engine's own look path.
//
// The enhanced input_abstraction_update (P0019) gives player 0's mouse look as the per-frame look deltas
// (look_per_frame set, axes 2 and 4), the way Bungie's keyboard section did. The faithful function already
// turns them into the look action: no stick curves, snap or acceleration ramp, the zoom slowdown, the camera
// kick, moving platforms and the recoil bookkeeping, all in the engine's order. Three changes for the mouse
// (owner's decision, docs/native-input.md):
// - no aim friction (the console's aim assist slowdown near targets): mouse look is counts x sensitivity,
//   as on Destiny 2 PC. The controller (stick mode) keeps it;
// - the zoom slowdown raised to mouse_zoom_scale (1, the default, is the game's own slowdown).
// - no slowing by movement: the console turns slower the faster the unit runs, right for a stick; a mouse lost up to
//   60% of its motion in a sprint, and the late look (P0083), which didn't know, turned the view too far and back (P0233).
// - the mouse's turn is a turn, not a speed: the engine divides it by the frame's length and multiplies it back, and leaves
//   it out in a frame of (nearly) no length. Such a frame keeps it for the next one (P0238, B0406).
// And P0005: a field of view changed in the settings panel is seen at once (refresh_zoom).
// Everything else is the faithful code (include/omaha/player_control/player_control_player.h).
#include <emmintrin.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../../engine/input/control_steps.h"
#include "engine/tag/tag_object.h"
#include "late_look.h"
#include "omaha/player_control/player_control_player.h"
#include "pc_frontend.h"

namespace d1::omaha {

namespace {
using namespace player_control;

// Section 5b for mouse look: the zoom slowdown (the same calls and arithmetic as zoom_rates) raised to the power
// mouse_zoom_scale, clamped to 0.02-1 when the power isn't 1 (and the magnification is a real one, above 0.01).
// scale: the two factors.
void mouse_zoom_rates(uint8_t* pc, float rate[2], float scale[2]) {
    const int32_t unit = *reinterpret_cast<int32_t*>(pc);
    const int16_t zoom = *reinterpret_cast<int16_t*>(pc + 0x4e);
    if (unit == -1 || zoom == -1) return;
    const float mag = fn<D1_GAME_ABI float(int32_t, int32_t)>(0x00bd3740)(unit, zoom);
    float y, p;
    fn<D1_GAME_ABI void(int32_t, float*, float*)>(0x00bd3a50)(unit, &y, &p);
    float py = p / mag, fy = y / mag;
    if (const float e = render::mouse_zoom_exponent(); e != 1.0f && mag > 0.01f) {  // (else as the game does)
        fy = std::pow(std::clamp(fy, 0.02f, 1.0f), e);
        py = std::pow(std::clamp(py, 0.02f, 1.0f), e);
    }
    const float ads = render::mouse_ads_sensitivity();
    if (ads != 1.0f) fy *= ads, py *= ads;
    rate[0] = fy * rate[0];
    rate[1] = py * rate[1];
    scale[0] = fy, scale[1] = py;
}

// P0005: the unit's zoom record (handle at +0x7b0 of the object its weapon is on) holds the view angles it moves
// between, and works them out (006befb0) only while a zoom is under way. When the player zooms in or out the game does
// so at once and marks the record's object as changed (the ends of 006beba0 and 006bfad0); a field of view changed
// while playing does the same.
void refresh_zoom(int32_t unit) {
    static float seen = render::field_of_view();
    const float now = render::field_of_view();
    if (now == seen || unit == -1) return;
    const uint8_t* held = object_datum(uint32_t(def_i32(object_datum(uint32_t(unit)), 0x68)));
    const int32_t zoom = def_i32(held, 0x7b0);
    if (zoom == -1) return;
    uint8_t* record = engine::tag_object(uint32_t(zoom));
    fn<D1_GAME_ABI bool(float, uint8_t*)>(0x006befb0)(fn<D1_GAME_ABI float()>(0x00591b80)(), record);
    if (def_i32(record, 0x2c) != -1) fn<D1_GAME_ABI void(int32_t)>(0x002d94f0)(def_i32(record, 0x24));
    seen = now;
}
}  // namespace

// Radians a second, from the turns of the last steps: the faster of the last one's and the last four's.
static float turning(float turn, int64_t now) {
    static struct { int64_t at; float turn; } last[5];
    static uint32_t n = 0;
    last[n % 5] = {now, turn};
    float fastest = 0, sum = 0;
    for (uint32_t i = 0; i < 4 && i < n; ++i) {
        sum += last[(n - i) % 5].turn;
        const float seconds = float(now - last[(n - i - 1) % 5].at) * 1e-6f;
        if (i == 0 || i == 3) fastest = std::max(fastest, sum / std::max(seconds, 0.001f));
    }
    ++n;
    return fastest;
}

D1_GAME_ABI void player_control_update_player_enhanced(float dt, float f2, int32_t slot, uint32_t player,
                                                       InputAbstractionPlayer* state, uint8_t* control, float* action) {
    late_look::Look late;  // P0083: for the camera's late mouse look
    late.slot = slot;
    // P0238: (00928670 and 00920b90 turn nothing in a frame this short)
    static float owed[2];  // in units of the turn speeds, like the axes
    const bool mouse = state->look_per_frame && player == 0;
    const float given[2] = {state->axes[2], state->axes[4]};
    const bool too_short = mouse && !(dt > 0.0001f);
    if (too_short) {
        owed[0] += given[0], owed[1] += given[1];
        state->axes[2] = state->axes[4] = 0.0f;
    } else {
        if (mouse) state->axes[2] += owed[0], state->axes[4] += owed[1];
        owed[0] = owed[1] = 0.0f;
    }
    std::memcpy(late.before, control + 0x18, sizeof late.before);
    const int32_t id0 = fn<D1_GAME_ABI int32_t(int32_t)>(0x009230f0)(slot);
    LookFrame f;
    if (!state->look_per_frame) stick_look(slot, player, *state, f.o);
    kick_and_sway(f2, slot, *state, control, f);
    f.kicked = recoil(f2, control, f) || f.kicked;
    const int32_t unit = control_unit(control);
    const int32_t weapon = unit != -1 ? fn<D1_GAME_ABI int32_t(int32_t)>(0x00bd3540)(unit) : -1;
    alignas(16) float platform_q[4];
    const bool on_platform = fn<D1_GAME_ABI bool(int32_t, float*)>(0x00bc99e0)(weapon, platform_q);
    float speeds[2];
    fn<D1_GAME_ABI void(uint32_t, float*)>(0x00928590)(player, speeds);
    const float own_speeds[2] = {speeds[0], speeds[1]};
    fn<D1_GAME_ABI void(int32_t, uint8_t, void*, float*, InputAbstractionPlayer*, uint8_t*, float*)>(0x0091da30)(
        id0, uint8_t(f.kicked), f.kick_block, speeds, state, control, action);
    // P0233: it slowed the turn speeds by how fast the unit moves (the look tag of what it does: a curve over its speed;
    // sprinting, to 0.4 of them) and by what is done to it. The mouse's turn was divided by the speeds before (P0019).
    if (state->look_per_frame) std::memcpy(speeds, own_speeds, sizeof speeds);
    const uint8_t* tuning = fn<D1_GAME_ABI const uint8_t*()>(0x00526f80)();
    uint8_t* globals = image_global<uint8_t*>(0x0273eb28);
    const int32_t id = fn<D1_GAME_ABI int32_t(int32_t)>(0x009230f0)(slot);
    if (player <= 3) {
        uint8_t* pc = globals + 0x20 + int64_t(slot) * 0x1a0;
        if (player == 0) refresh_zoom(*reinterpret_cast<int32_t*>(pc));  // P0005
        InputAbstractionPlayer* look = fn<D1_GAME_ABI InputAbstractionPlayer*(uint32_t)>(0x00928560)(player);
        const bool locked = (image_global<uint8_t*>(0x0273eb28)[0xc] & 1) || fn<D1_GAME_ABI bool()>(0x00591b30)();
        if (locked) {
            action[5] = 0.0f, action[6] = 0.0f;
            owed[0] = owed[1] = 0.0f;  // (no look: the motion is nobody's)
            action[11] = 0.0f;
        } else {
            float rate[2];
            fn<D1_GAME_ABI void(float, InputAbstractionPlayer*, float*, int32_t, float*)>(0x00928670)(dt, look, speeds, 0, rate);
            if (!look->look_per_frame) {
                float k[2];
                look_ramp(dt, slot, player, f, k);
                rate[0] = k[0] * rate[0];
                rate[1] = k[1] * rate[1];
                limit_rates(slot, player, rate);
            }
            apply_kick(dt, slot, player, f);
            if (look->look_per_frame) {
                mouse_zoom_rates(pc, rate, late.scale);  // P0020
                // P0238: motion the last camera showed keeps the scale it was shown with: aiming begins or ends here at once
                // (the scale halves), and the view went back by half of it.
                const late_look::Shown shown = late_look::shown();  // (that no step has had yet)
                for (int i = 0; mouse && !too_short && i < 2; ++i)
                    if (shown.turn[i] != 0.0f && shown.scale[i] != late.scale[i]) rate[i] += shown.turn[i] * (shown.scale[i] - late.scale[i]) / dt;
                if (mouse && !too_short) {
                    const float had[2] = {state->axes[2] * own_speeds[0], state->axes[4] * own_speeds[1]};
                    late_look::shown_had(had, engine::control_steps::until());
                }
            } else {
                zoom_rates(pc, rate);
            }
            alignas(16) uint8_t basis_out[16];
            fn<D1_GAME_ABI void(float, float, int32_t, void*)>(0x00914460)(control_float(pc, 0x1c), control_float(pc, 0x18), id, basis_out);
            __m128 basis = fn<D1_GAME_ABI __m128(const void*)>(0x00090ae0)(basis_out);
            if (on_platform && *reinterpret_cast<int32_t*>(pc) != -1) {
                alignas(16) float own_q[8];  // (008e7990 gives the rotation and the place)
                fn<D1_GAME_ABI void(float*, int32_t, int32_t)>(0x008e7990)(own_q, *reinterpret_cast<int32_t*>(pc), 0);
                basis = platform_basis(basis, _mm_load_ps(platform_q), own_q);
            }
            alignas(16) float basis_v[4];
            _mm_store_ps(basis_v, basis);
            alignas(16) float move[4];
            fn<D1_GAME_ABI void(int32_t, uint8_t*, int32_t, float*, float*, float*, float*)>(0x00901580)(
                slot, pc + 0x10, 1, basis_v, move, action + 0xc, action + 0x1c);
            bool friction;
            if (fn<D1_GAME_ABI bool(int32_t)>(0x006167a0)(*reinterpret_cast<int32_t*>(pc))) {
                move[2] = 0.0f, move[3] = 0.0f;
                friction = false;
            } else {
                friction = move[2] > 0.0f || move[3] > 0.0f;
            }
            pc[0x140] = friction;
            if (friction && !look->look_per_frame) aim_friction(dt, f2, tuning, move, rate, action);  // P0020: not the mouse
            action[5] = rate[0] * dt;
            action[6] = rate[1] * dt;
            action[11] = look->axes[5];
            late.live = look->look_per_frame;
            if (too_short) late.owed[0] = owed[0] * own_speeds[0], late.owed[1] = owed[1] * own_speeds[1];
        }
        platform_turn(pc, action);
    }
    if (mouse) state->axes[2] = given[0], state->axes[4] = given[1];
    recoil_bookkeeping(control, action);
    state->axes[0] = action[0];
    state->axes[1] = action[1];
    late.turn[0] = action[5], late.turn[1] = action[6];
    late.rate = turning(std::max(std::fabs(late.turn[0]), std::fabs(late.turn[1])), engine::control_steps::until());
    late_look::set(late);
}

D1_ENHANCED(0091b500, player_control_update_player_enhanced);

}  // namespace d1::omaha
