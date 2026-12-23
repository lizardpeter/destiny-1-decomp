// Enhanced weapon_barrel_can_fire (006feef0) and weapon_barrel_recovery_ticks (007007c0), P0132: a weapon's rate of
// fire is the console's at any tick rate (B0266, B0267).
//
// The original waits for the first whole tick after the time between two shots, and cuts a burst's recovery off to
// whole ticks. At 30 ticks a second a weapon tuned to 12 shots a second therefore fires every third tick, 10 a
// second; at 60 it would fire every fifth, 12 a second. Here both are counted in whole 30 Hz ticks, then in the
// game's. At 30 the results are the original's.
//
// Not covered: more than 30 shots a second. There the original fires several shots a tick (006fe1c0, which adds up
// their fractions when a shot takes less than a tick); at 60 one shot every two ticks is left, 30 a second.
#include <cmath>

#include "omaha/main/tick_rate.h"
#include "omaha/weapons/weapon_barrel.h"

namespace d1::omaha {

D1_GAME_ABI bool weapon_barrel_can_fire_enhanced(WeaponBarrel* barrel, uint8_t* can_stop, uint8_t* over) {
    const float rate = game_function<D1_GAME_ABI float(WeaponBarrel*)>(0x00700480)(barrel);
    const float authored = ticks_per_authored_tick();
    float ticks = -1.0f;
    if (rate >= 0.0001f)
        ticks = std::ceil(float(game_function<D1_GAME_ABI int32_t()>(0x00591bf0)()) / authored / rate) * authored;
    if (weapon_barrel_no_wait(barrel)) ticks = 0.0f;
    const int32_t now = game_function<D1_GAME_ABI int32_t()>(0x005916f0)();
    const bool ready =
        ticks >= 0.0f && (barrel->burst_shots == 0 || float(int32_t(uint32_t(now) - uint32_t(barrel->last_shot_tick))) >= ticks);
    return weapon_barrel_burst(barrel, ready, can_stop, over);
}
D1_ENHANCED(006feef0, weapon_barrel_can_fire_enhanced);

D1_GAME_ABI void weapon_barrel_recovery_ticks_enhanced(WeaponBarrel* barrel, int32_t* all, int32_t* first_part) {
    const auto to_ticks = game_function<D1_GAME_ABI float(float)>(0x00591c60);
    const float authored = ticks_per_authored_tick();
    const auto whole = [&](float ticks) { return int32_t(std::lrint(float(int32_t(ticks / authored)) * authored)); };
    const bool mode = weapon_barrel_mode(barrel);
    const float seconds = weapon_mode_value(barrel->recovery_seconds, mode);
    const float all_ticks = to_ticks(seconds);
    const float first_ticks = to_ticks(seconds * (1.0f - weapon_mode_value(barrel->recovery_second_part, mode)));
    const bool none = weapon_barrel_no_wait(barrel);
    *all = none ? 0 : whole(all_ticks);
    *first_part = none ? 0 : whole(first_ticks);
}
D1_ENHANCED(007007c0, weapon_barrel_recovery_ticks_enhanced);

}  // namespace d1::omaha
