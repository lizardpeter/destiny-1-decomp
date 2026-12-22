// The stall watch ("block detection"): a thread that every 5 ms looks whether the watched loops still tick. The game
// arms one of the four, the main loop's (00929a80, with the limit of its settings record); a loop's tick is
// 0092b830, and 0092bb00 / 0092bc40 leave out what a loop spends in known long work. On the console a loop past its
// limit is fatal: the thread describes the state for the crash report and stops the game. On the PC (P0092) the
// stall is logged and the game goes on.
// Names, layouts and paths are made up but for the watches' own names and "block detection" (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::omaha {

struct LoopWatch {
    uint8_t report;        // +0x00 describe a stall once
    uint8_t fatal;         // +0x01 a stall stops the game
    uint8_t armed;         // +0x02
    uint8_t unknown_03;
    int32_t limit_ms;      // +0x04 0: not watched
    int64_t last_tick;     // +0x08 (ms, 000694d0)
    int32_t paused;        // +0x10 nested 0092bb00
    uint8_t unknown_14[4];
    int64_t paused_since;  // +0x18
    int64_t paused_ms;     // +0x20 since the last tick, not counted
    uint8_t reported;      // +0x28 this stall was (a tick clears it)
    uint8_t unknown_29[3];
    int32_t stall_number;  // +0x2c of this stall; 0: none
    uint8_t survived;      // +0x30 not fatal after all (nothing sets it)
    uint8_t unknown_31[7];
};
static_assert(offsetof(LoopWatch, last_tick) == 8 && offsetof(LoopWatch, paused_ms) == 0x20);
static_assert(offsetof(LoopWatch, stall_number) == 0x2c && sizeof(LoopWatch) == 0x38);

constexpr int kWatches = 4;
struct BlockDetect {  // 027410d8
    LoopWatch watch[kWatches];
    uint8_t keep_looking;   // +0xe0 (stopping)
    uint8_t unknown_e1[3];
    int32_t stalls;         // +0xe4
    uint8_t unknown_e8[8];
    uint8_t off;            // +0xf0
};
static_assert(offsetof(BlockDetect, keep_looking) == 0xe0 && offsetof(BlockDetect, off) == 0xf0);
constexpr uint64_t kBlockDetect = 0x027410d8;

// The state described for the crash report (0092aea0 fills it).
struct StallReport {
    int64_t now;                // +0x0000
    uint64_t tsc;               // +0x0008
    uint64_t since_cleanup;     // +0x0010 ms
    int32_t world_state;        // +0x0018
    uint8_t unknown_1c[0x650c];
    char job[0x400];            // +0x6528 "job <name> stalled", or empty
    uint64_t job_thread;        // +0x6928
    void* job_record;           // +0x6930
    uint8_t unknown_6938[0x48];
};
static_assert(offsetof(StallReport, job) == 0x6528 && offsetof(StallReport, job_record) == 0x6930);
static_assert(sizeof(StallReport) == 0x6980);

D1_GAME_ABI uint64_t block_detect_thread(void*);

// What both versions share: the event the watch sleeps on until a watch is armed, its lock, its clock.
inline bool block_detect_stopping() { return game_function<D1_GAME_ABI uint8_t()>(0x00933950)() & 1; }
inline void block_detect_wait_armed() {
    game_function<D1_GAME_ABI void(uint32_t)>(0x000f57e0)(image_global<uint32_t>(0x027413ec));
}
inline int64_t block_detect_now() { return game_function<D1_GAME_ABI int64_t()>(0x000694d0)(); }
inline const char* watch_name(int i) { return (&image_global<const char*>(0x0194b5a0))[i]; }
inline const char* world_state_name(int32_t state) {
    return game_function<D1_GAME_ABI const char*(int32_t)>(0x00783940)(state);
}

}  // namespace d1::omaha
