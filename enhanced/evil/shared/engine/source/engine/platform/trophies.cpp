// P0097: trophies on the PC: kept in the player's data folder, and shown when they are earned (native_trophies.h). The
// engine's own part is unchanged: it still asks what is earned when a player signs in and reports each new one once.
#include "engine/platform/trophies.h"

#include "native_trophies.h"

namespace d1::engine::platform {

D1_GAME_ABI void trophies_init_enhanced(void* interface) { trophies_make(interface); }
D1_ENHANCED(002f1fe0, trophies_init_enhanced);

D1_GAME_ABI void trophies_shutdown_enhanced() { trophies_drop(); }
D1_ENHANCED(002f2160, trophies_shutdown_enhanced);

D1_GAME_ABI uint8_t trophies_register_enhanced(TrophyRegister* job, int32_t* error) {
    job->result = 0;
    if (error) *error = 0;
    return 1;
}
D1_ENHANCED(002f2860, trophies_register_enhanced);

D1_GAME_ABI uint8_t trophies_report_enhanced(TrophyReport*, int32_t* error) {
    if (error) *error = 0;
    return 1;
}
D1_ENHANCED(002f2920, trophies_report_enhanced);

D1_GAME_ABI uint8_t trophies_earned_enhanced(TrophyEnumerate* job, int32_t* error) {
    native_trophies_earned(job->earned);
    if (error) *error = 0;
    return 1;
}
D1_ENHANCED(002f28a0, trophies_earned_enhanced);

D1_GAME_ABI uint8_t trophy_unlock_enhanced(TrophyUnlock* job, int32_t* error) {
    const bool known = native_trophy_unlock(job->trophy, job->platinum);
    if (error) *error = known ? 0 : -1;
    return known;
}
D1_ENHANCED(002f29a0, trophy_unlock_enhanced);

}  // namespace d1::engine::platform
