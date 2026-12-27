// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: the mods' side of the game (d1mods.c). The runtime itself is ../../mods/runtime.
#pragma once
#include <stdbool.h>

#include "d1.h"

void d1_mods_start(void);   // the input thread, once the window is there; nothing without a mods folder
int d1_mods_find(const char* program_dir, char* out, size_t cap); // that folder; 0 when there is none
void d1_mods_stop(void);    // on the way out
int d1_mods_on(void);       // the runtime is running (a mods file was given)
int d1_mods_captured(void); // a mod's text box has the keyboard: the game gets no keys or mouse
// a key from the window (sdl_mod: SDL's modifier bits); 1: the game must not see it
int d1_mods_key(u16 scancode, int down, int repeat, u16 sdl_mod);
void d1_mods_focus(int focused); // the window got or lost the keyboard
// takes the consumed keys out of the keyboard state the game is given
void d1_mods_mask(bool* held, int n);
void d1_mods_text(const char* utf8);
int d1_mods_wheel(float dy);
void d1_mods_frame(int win_w, int win_h); // once per presented picture, before its overlay
// the shadNet connection (shadnet.c)
void d1_mods_net(const u8* json, size_t n);
void d1_mods_net_state(int up);
void d1_mods_unavailable(void);
// what the game prints (hle_kernel.c): its state names tell where the player is
void d1_mods_game_log(const void* text, size_t n);
