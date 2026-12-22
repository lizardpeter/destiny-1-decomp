// Trophies: what the engine asks the platform for. Its own part (002f1110, 002f2230: who is signed in, which achievement
// is which trophy, one job at a time) decides when; these jobs register the title, read what is earned and report a new
// one. On the PC (P0097) trophies are kept in the player's data folder. Names and layouts are made up (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine::platform {

struct TrophyTask {  // a job of the engine's (0023a430: priority, name; 0023af20 starts it)
    const void* functions;
    uint8_t unknown_08[0x10];
};
struct TrophyRegister {
    TrophyTask task;
    uint32_t result;  // +0x18
    uint32_t pad_1c;
};
struct TrophyReport {
    TrophyTask task;
    uint32_t trophies;  // +0x18
    uint32_t pad_1c;
    uint64_t* info;     // +0x20: the title's, 0x4a0 bytes; read by nobody
    void* data;         // +0x28
    uint32_t unknown_30, pad_34;
};
struct TrophyEnumerate {
    TrophyTask task;
    uint32_t earned[4];  // +0x18: a bit for each trophy
    uint32_t unknown_28, pad_2c;
    uint64_t user;       // +0x30
};
struct TrophyUnlock {
    TrophyTask task;
    uint64_t user;      // +0x18
    int32_t trophy;     // +0x20
    int32_t platinum;   // +0x24: the platinum's, if this one earned it too; else -1
};
struct TrophyGlobals {  // 026881b8
    void* interface;        // the game's achievements (01942aa8)
    int32_t context;        // +0x08
    int32_t handle;         // +0x0c
    uint32_t state, result;  // +0x10
    TrophyRegister registering;  // +0x18
    TrophyReport reporting;      // +0x38
    TrophyEnumerate enumerating;  // +0x70
    TrophyUnlock unlocking;       // +0xa8
};
static_assert(offsetof(TrophyGlobals, registering) == 0x18 && offsetof(TrophyGlobals, reporting) == 0x38);
static_assert(offsetof(TrophyGlobals, enumerating) == 0x70 && offsetof(TrophyGlobals, unlocking) == 0xa8 && sizeof(TrophyGlobals) == 0xd0);
constexpr uint64_t kTrophyGlobals = 0x026881b8, kTrophyArena = 0x026881b0;
constexpr int32_t kNoTrophy = -1;

D1_GAME_ABI void trophies_init(void* interface);                          // 002f1fe0
D1_GAME_ABI void trophies_shutdown();                                     // 002f2160
D1_GAME_ABI uint8_t trophies_register(TrophyRegister* job, int32_t* error);  // 002f2860
D1_GAME_ABI uint8_t trophies_report(TrophyReport* job, int32_t* error);      // 002f2920
D1_GAME_ABI uint8_t trophies_earned(TrophyEnumerate* job, int32_t* error);   // 002f28a0
D1_GAME_ABI uint8_t trophy_unlock(TrophyUnlock* job, int32_t* error);        // 002f29a0

// What trophies_init and trophies_shutdown do besides the platform's part.
inline void trophies_make(void* interface) {
    auto*& globals = image_global<TrophyGlobals*>(kTrophyGlobals);
    auto* const g = game_function<D1_GAME_ABI TrophyGlobals*(uint32_t, uint32_t, uint64_t, uint32_t, const char*, void*)>(0x000af600)(
        0xffff, 1, sizeof(TrophyGlobals), 3, &image_global<const char>(0x01629a3a), &image_global<uint8_t>(kTrophyArena));
    if (g) {
        const auto job = [](TrophyTask& t, uint64_t name, uint64_t functions) {
            game_function<D1_GAME_ABI void(TrophyTask*, uint32_t, const char*)>(0x0023a430)(&t, 2, &image_global<const char>(name));
            t.functions = &image_global<const uint8_t>(functions);
        };
        job(g->registering.task, 0x01629a9a, 0x01914380);
        job(g->reporting.task, 0x01629a83, 0x019143e0);
        g->reporting.data = nullptr, g->reporting.info = nullptr;
        job(g->enumerating.task, 0x01629a6a, 0x01914440);
        job(g->unlocking.task, 0x01629a56, 0x019144a0);
        g->unlocking.trophy = -1;
    }
    globals = g;
    g->interface = interface;
    g->state = g->result = 0;
}
inline void trophies_drop() {
    auto*& globals = image_global<TrophyGlobals*>(kTrophyGlobals);
    TrophyGlobals* const g = globals;
    const auto end = game_function<D1_GAME_ABI void(TrophyTask*)>(0x0023a4a0);
    end(&g->unlocking.task), end(&g->enumerating.task), end(&g->reporting.task), end(&g->registering.task);
    globals = nullptr;
    game_function<D1_GAME_ABI void(uint32_t)>(0x000af8f0)(image_global<uint16_t>(kTrophyArena));
}

}  // namespace d1::engine::platform
