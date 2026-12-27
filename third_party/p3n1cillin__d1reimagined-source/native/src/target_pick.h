// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>

// With a raised render resolution, a texture the game still describes at about its old size (2048x1152 for a
// 2560x1440 target) means the whole target.
static inline int target_raised_whole(uint32_t w, uint32_t h, uint32_t tw, uint32_t th, int raised) {
    return raised && tw * 10 >= w * 7 && th * 10 >= h * 7;
}
// 1: a tw x th texture with this row length means the newest target (w x h, row length kw) at its address.
static inline int target_newest_fits(uint32_t kw, uint32_t w, uint32_t h, uint32_t pitch, uint32_t tw, uint32_t th, int raised) {
    return kw == pitch || (w == tw && h == th) || target_raised_whole(w, h, tw, th, raised);
}
