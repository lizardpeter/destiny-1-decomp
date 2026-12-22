// The brightness setting at the display. Its level (0 to 6, 3 the default) is the settings record's field +0x0c
// (026e43e0, kept in step with the player's choice by 007da6b0); when it changes, 007ed680 has display_gamma_apply
// (007e0d70) set the display's gamma from it. On the PC (P0088) the presenter draws the frame through that gamma.
// Names and layout are made up (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"
#include "engine/gfx/device_context.h"

namespace d1::engine::gfx {

struct DisplaySettings {
    uint8_t unknown_00[0xc];
    uint32_t brightness;  // +0x0c
};
static_assert(offsetof(DisplaySettings, brightness) == 0xc);

// The exponent the display raises a colour to: 1 / the level's gamma (018dcc10: 0.6 to 1.6), in 0.1 .. 2.
D1_GAME_ABI float display_gamma(const DisplaySettings* settings);
D1_GAME_ABI void display_gamma_apply(GfxDevice* device, const DisplaySettings* settings);

}  // namespace d1::engine::gfx
