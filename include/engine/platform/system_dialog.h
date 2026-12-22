// The messages the engine leaves to the console's own message window: what the player's online account doesn't allow
// (shown one after the other while signing in), and what went wrong when the game stops itself. On the PC (P0095) they
// are windows of the PC's. Names and layouts are made up (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine::platform {

// (the console's SceMsgDialogParam, its base included)
struct MessageDialog {
    uint64_t base_size;  // 0x30
    uint8_t reserved_08[0x24];
    uint32_t base_check;  // +0x2c: 0xc0d1a109 + the low half of the base's address
    uint64_t size;        // +0x30: 0x88
    int32_t mode;         // +0x38
    uint32_t pad_3c;
    const void* text;     // +0x40: a MessageText (mode 1)
    const void* bar;      // +0x48
    const void* system;   // +0x50: a SystemMessage (mode 3)
    int32_t user;         // +0x58
    uint8_t reserved_5c[0x2c];
};
static_assert(sizeof(MessageDialog) == 0x88 && offsetof(MessageDialog, user) == 0x58);
struct MessageText {
    int32_t buttons;  // 0 OK, 2 none
    uint32_t pad_04;
    const char* text;
    uint8_t rest[0x20];
};
static_assert(sizeof(MessageText) == 0x30);
struct SystemMessage {
    int32_t type;  // 1 the account may not chat, 2 nor see what other players made
    uint8_t rest[0x20];
};
constexpr int32_t kDialogText = 1, kDialogSystem = 3, kDialogFinished = 3;

// The sign-in screen that shows them.
struct MessageScreen {
    uint8_t unknown_00[0x38];
    int32_t state;  // +0x38: 0 done, 1 the next one, 2 one is open
    uint32_t count;  // +0x3c
    const SystemMessage* messages[2];  // +0x40
};
static_assert(offsetof(MessageScreen, messages) == 0x40);

D1_GAME_ABI void message_screen_tick(MessageScreen* screen);  // 0079eec0
D1_GAME_ABI void message_screen_show(MessageScreen* screen);  // 0079ef50: its last message
// The game's own stop (RELEASE_VHALT, 009489d0): what the player is told. closable: with a button.
D1_GAME_ABI void stop_message_show(const char* text, uint8_t closable);  // 00b40660
D1_GAME_ABI uint8_t stop_message_closed();                               // 00b40770

// The stop's end: it doesn't return. (The console's build runs into an illegal instruction, for the crash report.)
D1_GAME_ABI void stop_end();  // 00b40790
constexpr uint64_t kStopReason = 0x0274412c;  // [0x400]: what 009489d0 stopped the game for

// How far the report of a crash or stop is: shown on a screen of its own, logged, and written to a file if one is open.
struct CrashProgress {
    uint8_t unknown_00[8];
    uint8_t drawing;       // +0x08
    uint8_t on_screen;     // +0x09
    uint8_t for_players;   // +0x0a: an apology instead of the phase
    uint8_t unknown_0b;
    uint32_t background;   // +0x0c (ARGB)
    uint8_t unknown_10[4];
    uint32_t phase;        // +0x14: kCrashPhases' index
    uint8_t failed;        // +0x18
    uint8_t unknown_19[0xc33];
    uint32_t text;         // +0xc4c
    uint8_t unknown_c50[0xc10];
    int32_t waiting;       // +0x1860
    uint8_t unknown_1864[0x74];
    uint8_t file[1];       // +0x18d8
};
static_assert(offsetof(CrashProgress, text) == 0xc4c && offsetof(CrashProgress, waiting) == 0x1860 && offsetof(CrashProgress, file) == 0x18d8);
constexpr uint64_t kCrashPhases = 0x019048e0;  // "....", Misc, Video, Dump, Compress, Upload, Done
constexpr uint64_t kCrashScreen = 0x018dab40;
D1_GAME_ABI void crash_progress(CrashProgress* p, int32_t percent, const char* what);  // 0005b0e0

inline const char* crash_phase(const CrashProgress* p) {
    if (p->phase == 6 && p->failed) return &image_global<const char>(0x0160f8c8);  // "Done with errors"
    return (&image_global<const char*>(kCrashPhases))[p->phase];
}
// crash_progress's log line, and the file's.
inline void crash_progress_note(CrashProgress* p, const char* phase, int32_t percent, const char* what) {
    game_function<D1_GAME_ABI void(int32_t, const char*, ...)>(0x0005a6f0)(5, &image_global<const char>(0x0160f7ac), phase, percent, what);
    if (!game_function<D1_GAME_ABI uint8_t(void*)>(0x0008b0d0)(p->file)) return;
    char time[0x20];
    game_function<D1_GAME_ABI void(int32_t, char*, int32_t)>(0x00069340)(0, time, sizeof time);
    game_function<D1_GAME_ABI void(void*, const char*, ...)>(0x0008b890)(p->file, &image_global<const char>(0x0160f7c1), time, phase, percent, what);
    game_function<D1_GAME_ABI void(void*)>(0x0008b5f0)(p->file);
}

// message_screen_tick, with the open message's end asked for by `finished` (it also ends it).
template <class Finished>
inline void message_screen_step(MessageScreen* screen, Finished finished) {
    if (!game_function<D1_GAME_ABI uint8_t()>(0x00788e50)()) return;
    int32_t state = screen->state;
    if (state == 2) {
        if (finished()) {
            screen->state = 1;
            return;
        }
        state = screen->state;
    } else if (state == 1) {
        if (screen->count == 0) {
            screen->state = state = 0;
        } else {
            if (game_function<D1_GAME_ABI int32_t()>(0x00788e30)() == 8)
                game_function<D1_GAME_ABI void(MessageScreen*)>(0x0079ef50)(screen);
            else
                game_function<D1_GAME_ABI void(int32_t)>(0x00788e10)(8);
            state = screen->state;
        }
    }
    if (state == 0) game_function<D1_GAME_ABI void(int32_t)>(0x00783ed0)(7);
}

}  // namespace d1::engine::platform
