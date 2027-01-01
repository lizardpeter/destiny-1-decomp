// The widget of the SET SCREEN BOUNDS page: the part of the screen the interface keeps to, as a fraction of its width
// and height, between 0.85 and 1. Its handler (00ab0680) changes it by the left stick's events and stores it when the
// page is confirmed; each frame 00ab05c0 shows it. Names made up (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::ui {

struct ScreenBoundsWidget {
    uint8_t unknown_000[0xaa];
    uint8_t directions;  // +0x0aa bit 0 the width, bit 1 the height is what it changes
    uint8_t unknown_0ab[0x130 - 0xab];
    uint32_t player;     // +0x130 local player, 0-3
    float speed;         // +0x134 the change by one event of a stick pushed all the way
    float width;         // +0x138
    float height;        // +0x13c
    uint8_t loaded;      // +0x140 width and height were read from the player's preferences
};
static_assert(offsetof(ScreenBoundsWidget, directions) == 0xaa);
static_assert(offsetof(ScreenBoundsWidget, player) == 0x130);
static_assert(offsetof(ScreenBoundsWidget, loaded) == 0x140);

inline constexpr float kSmallestScreenBounds = 0.85f, kLargestScreenBounds = 1.0f;

D1_GAME_ABI void screen_bounds_widget_update(ScreenBoundsWidget* w);

}  // namespace d1::ui
