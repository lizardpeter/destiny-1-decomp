// A weapon barrel's rate of fire and the recovery after a burst, both counted in whole simulation ticks.
// The file path is a proposal (docs/source-tree.md); the names are made up (records/names.tsv).
#include "omaha/weapons/weapon_barrel.h"

namespace d1::omaha {

bool weapon_barrel_mode(WeaponBarrel* barrel) {
    void* weapon = game_function<D1_GAME_ABI void*(WeaponBarrel*)>(0x007068d0)(barrel);
    const int32_t user = game_function<D1_GAME_ABI int32_t(void*)>(0x006f7a70)(weapon);
    return user != -1 && *reinterpret_cast<const float*>(tag_data(user) + 0x88) > 0.5f;
}

bool weapon_barrel_no_wait(WeaponBarrel* barrel) {
    void* weapon = game_function<D1_GAME_ABI void*(WeaponBarrel*)>(0x007068d0)(barrel);
    return game_function<D1_GAME_ABI bool(void*)>(0x006f8400)(weapon);
}

bool weapon_barrel_burst(WeaponBarrel* barrel, bool ready, uint8_t* can_stop, uint8_t* over) {
    const bool mode = weapon_barrel_mode(barrel);
    const int32_t most = int32_t(weapon_mode_value(barrel->burst_most, mode));
    const int32_t least = int32_t(weapon_mode_value(barrel->burst_least, mode));
    if (least != 0 && barrel->burst_shots < least) {
        *can_stop = 0;
        *over = 0;
    } else if (most != 0 && barrel->burst_shots >= most) {
        *can_stop = 0;
        *over = 1;
        ready = false;
    } else {
        *can_stop = 1;
        *over = 0;
    }
    if (barrel->flags & 4) {
        *over = 1;
        ready = false;
    }
    return ready;
}

D1_GAME_ABI bool weapon_barrel_can_fire(WeaponBarrel* barrel, uint8_t* can_stop, uint8_t* over) {
    const float rate = game_function<D1_GAME_ABI float(WeaponBarrel*)>(0x00700480)(barrel);  // shots per second
    // The ticks between two shots: a shot waits for the first whole tick after them (B0266).
    float ticks = rate >= 0.0001f ? float(game_function<D1_GAME_ABI int32_t()>(0x00591bf0)()) / rate : -1.0f;
    if (weapon_barrel_no_wait(barrel)) ticks = 0.0f;
    const int32_t now = game_function<D1_GAME_ABI int32_t()>(0x005916f0)();
    const bool ready =
        ticks >= 0.0f && (barrel->burst_shots == 0 || float(int32_t(uint32_t(now) - uint32_t(barrel->last_shot_tick))) >= ticks);
    return weapon_barrel_burst(barrel, ready, can_stop, over);
}
D1_FAITHFUL(006feef0, weapon_barrel_can_fire);

D1_GAME_ABI void weapon_barrel_recovery_ticks(WeaponBarrel* barrel, int32_t* all, int32_t* first_part) {
    const auto to_ticks = game_function<D1_GAME_ABI float(float)>(0x00591c60);
    const bool mode = weapon_barrel_mode(barrel);
    const float seconds = weapon_mode_value(barrel->recovery_seconds, mode);
    const float all_ticks = to_ticks(seconds);
    const float first_ticks = to_ticks(seconds * (1.0f - weapon_mode_value(barrel->recovery_second_part, mode)));
    const bool none = weapon_barrel_no_wait(barrel);
    *all = none ? 0 : int32_t(all_ticks);  // (cut off to whole ticks: B0267)
    *first_part = none ? 0 : int32_t(first_ticks);
}
D1_FAITHFUL(007007c0, weapon_barrel_recovery_ticks);

}  // namespace d1::omaha
