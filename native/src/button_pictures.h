// The interface's pictures of controller buttons (package 0151: Square, Triangle, the D-pad, the sticks; the Ghost's "summon
// vehicle" and "go to orbit" among them) as keys, while the keyboard and mouse are in use (P0241). Text has its glyphs replaced
// where it is made (hooks.cpp); these are textures, and get other contents as the engine loads them.
#pragma once
#include <cstdint>

namespace d1::button_pictures {

// A texture tag is bound to the memory with its contents, or that moved: where its contents are to be taken from.
uint64_t bound(uint32_t handle, uint64_t address);
void released(uint32_t handle);
// Once a frame, on the game's thread: fills the loaded ones again when the player went from one device to the other.
void frame();

}  // namespace d1::button_pictures
