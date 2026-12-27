// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// cc -std=c11 tools/target_pick_test.c -o target_pick_test
#undef NDEBUG
#include <assert.h>
#include "../src/target_pick.h"

int main(void) {
    // the near blur: a half-size texture over a newer full-size target means the half-size one
    assert(!target_newest_fits(2560, 2560, 1440, 1280, 1280, 720, 1));
    assert(!target_newest_fits(1920, 1920, 1080, 960, 960, 540, 0));
    // a part of a larger target shares its row length
    assert(target_newest_fits(256, 256, 128, 256, 160, 90, 0));
    // same size, other row length: the target of a copy
    assert(target_newest_fits(1280, 1280, 720, 1344, 1280, 720, 0));
    // the old size at a raised resolution means the whole target; at the normal one it does not
    assert(target_newest_fits(2560, 2560, 1440, 2048, 2048, 1152, 1));
    assert(!target_newest_fits(2560, 2560, 1440, 2048, 2048, 1152, 0));
    return 0;
}
