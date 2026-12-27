// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright 2026 Project Tiger contributors
// The per-user folder under %APPDATA% and %LOCALAPPDATA%, and the one-time move from its old name.
#pragma once

#include <string>

namespace d1l {

// <base>\ProjectTiger if it is a folder that can be opened, else <base>\d1reimagined if anything is there (also a junction that leads
// nowhere today, unless it is our own, to ProjectTiger), else <base>\ProjectTiger. "" when `base` is empty. tests/folder_states.txt
std::wstring userFolder(const std::wstring& base);

enum class FolderMove {
    Nothing,      // nothing to do, or the old name is a link or junction (not ours to move)
    Linked,       // there was no old name: a junction left there, to the new folder (made if neither existed)
    NewUnusable,  // the new name is a file or leads nowhere: the old folder stays in use
    Moved,        // renamed, with a junction left at the old name
    KeptOld,      // it could not be renamed or linked: everything stays under the old name
    MovedNoLink,  // renamed, but neither the junction nor the rename back worked: the new folder is used
    BothExist,    // two real folders: the new one is used, the old one is not touched
};

using MakeLink = bool (*)(const std::wstring& link, const std::wstring& target);
// A directory junction (needs no administrator). False, leaving nothing behind, when it cannot be made or does not lead anywhere.
bool makeJunction(const std::wstring& link, const std::wstring& target);

// Renames <base>\d1reimagined to <base>\ProjectTiger and links the old name to it, so saved paths and an older launcher keep
// working on the same data. Only a rename: nothing is ever copied, merged or deleted. Without an old name, the link is made
// (at every start), so a move cut short before it and a new player's data are found by an older launcher too.
FolderMove moveOldFolder(const std::wstring& base, unsigned retryMs = 5000, MakeLink link = makeJunction);

}  // namespace d1l
