// The engine's trophy jobs on the console's trophy library (include/engine/platform/trophies.h). Verified by
// tests/replay/verify_trophies.py. The names are made up (records/names.tsv).
#include "engine/platform/trophies.h"

namespace d1::engine::platform {
namespace {
template <class F>
F* call(uint64_t va) { return game_function<F>(va); }
TrophyGlobals& globals() { return *image_global<TrophyGlobals*>(kTrophyGlobals); }
uint8_t told(int32_t result, int32_t* error) {
    if (error) *error = result;
    return result == 0;
}
}  // namespace

D1_GAME_ABI void trophies_init(void* interface) {
    trophies_make(interface);
    int32_t user = -1;
    call<D1_GAME_ABI int32_t(int32_t*)>(0x012aac40)(&user);  // sceUserServiceGetInitialUser
    call<D1_GAME_ABI int32_t(int32_t*, int32_t, uint32_t, uint64_t)>(0x012ab910)(&globals().context, user, 0, 0);  // sceNpTrophyCreateContext
    call<D1_GAME_ABI int32_t(int32_t*)>(0x012ab920)(&globals().handle);  // sceNpTrophyCreateHandle
}
D1_FAITHFUL(002f1fe0, trophies_init);

D1_GAME_ABI void trophies_shutdown() {
    call<D1_GAME_ABI int32_t(int32_t)>(0x012ab930)(globals().handle);   // sceNpTrophyDestroyHandle
    call<D1_GAME_ABI int32_t(int32_t)>(0x012ab940)(globals().context);  // sceNpTrophyDestroyContext
    trophies_drop();
}
D1_FAITHFUL(002f2160, trophies_shutdown);

D1_GAME_ABI uint8_t trophies_register(TrophyRegister* job, int32_t* error) {
    job->result = 0;
    const TrophyGlobals& g = globals();
    return told(call<D1_GAME_ABI int32_t(int32_t, int32_t, uint64_t)>(0x012ab950)(g.context, g.handle, 0), error);  // sceNpTrophyRegisterContext
}
D1_FAITHFUL(002f2860, trophies_register);

D1_GAME_ABI uint8_t trophies_report(TrophyReport* job, int32_t* error) {
    uint64_t counts[4] = {sizeof counts};
    const TrophyGlobals& g = globals();
    call<D1_GAME_ABI int32_t(int32_t, int32_t, uint64_t*, uint64_t*)>(0x012ab970)(g.context, g.handle, job->info, counts);  // sceNpTrophyGetGameInfo
    return told(0, error);
}
D1_FAITHFUL(002f2920, trophies_report);

D1_GAME_ABI uint8_t trophies_earned(TrophyEnumerate* job, int32_t* error) {
    for (uint32_t& word : job->earned) word = 0;
    uint32_t count = 0;
    const TrophyGlobals& g = globals();
    return told(call<D1_GAME_ABI int32_t(int32_t, int32_t, uint32_t*, uint32_t*)>(0x012ab960)(g.context, g.handle, job->earned, &count),  // sceNpTrophyGetTrophyUnlockState
                error);
}
D1_FAITHFUL(002f28a0, trophies_earned);

D1_GAME_ABI uint8_t trophy_unlock(TrophyUnlock* job, int32_t* error) {
    const TrophyGlobals& g = globals();
    return told(call<D1_GAME_ABI int32_t(int32_t, int32_t, int32_t, int32_t*)>(0x012ab980)(g.context, g.handle, job->trophy, &job->platinum),  // sceNpTrophyUnlockTrophy
                error);
}
D1_FAITHFUL(002f29a0, trophy_unlock);

}  // namespace d1::engine::platform
