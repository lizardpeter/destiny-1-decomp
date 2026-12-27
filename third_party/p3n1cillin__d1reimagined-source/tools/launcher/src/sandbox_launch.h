// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Destiny.exe - the "Mission sandbox" test tool: starts tools/script-host/tools/launch.mjs with the release's own Node,
// hidden. The script serves the page on this computer, opens it, sets itself up from the player's copy and says there
// what it is doing; a second start only opens the page again. It ends when the launcher does.
#pragma once

#include <string>

namespace d1sandbox {

// "" when started; else one plain sentence why not. `game`: the player's game folder ("" lets the page say so).
std::wstring open(const std::wstring& game);

}  // namespace d1sandbox
