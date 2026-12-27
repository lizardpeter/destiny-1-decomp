// SPDX-FileCopyrightText: Copyright 2026 xpbeats00-sudo (Platinum Banner)
// SPDX-License-Identifier: GPL-2.0-or-later
// Project Tiger launcher - keyboard bindings for the PC layout (portable, unit tested).
// The fork reads user\input_config\d1-pc.ini: lines "<pad control> = <key name>". This module
// owns the list of game actions, writes that file from a key per action, and reads it back.
#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace d1l {

struct BindAction {
    const char* id;          // stable name, stored in the file as a "# d1l:<id>" tag
    const char* label;       // shown to the player
    const char* defaultKey;  // the fork's key name, e.g. "lshift"
    // The pad controls this action presses (one or two, e.g. the super is L1 + R1).
    const char* control;
    const char* control2;
};

const std::vector<BindAction>& bindActions();
// A shortcut (the Keys page's second group): its control is a hotkey of the emulator's, not a pad control.
bool isShortcut(const BindAction& a);
// A shortcut that lost its key: written as "unmapped", so the emulator's own default does not fire. Never a game action's or the panel's.
inline constexpr const char* kUnmapped = "unmapped";
// bindableKey(), or "unmapped" where that is allowed. The emulator's panel and teleport keys are keyboard keys only.
bool bindableFor(const BindAction& a, std::string_view key);
// Gives action `id` the key. Whoever had it: a game action takes the replaced one, a shortcut is left unmapped, the settings panel goes back to
// F10. False, and nothing changes, when that cannot be done (the panel would have no key, or a game action none).
bool assignKey(std::map<std::string, std::string>& keys, const std::string& id, const std::string& key);

// action id -> key name. Actions the text does not tag get their default key.
std::map<std::string, std::string> parseBindings(std::string_view ini);

// The whole d1-pc.ini for these bindings (missing actions use their default). The layout's fixed
// extra keys (2, `, mouse wheel, M, Enter, numpad) are left out when a binding uses the same key. A shortcut
// has a line only when it is not at its default, so the emulator's own hotkeys stay as they are.
std::string writeBindingsIni(const std::map<std::string, std::string>& keys);

// user\input_config\d1-kbm-prompts.ini: the labels shown in place of the game's button icons,
// following the bindings (reload, switch weapon, grenade, melee, character screen).
std::string writePromptLabelsIni(const std::map<std::string, std::string>& keys);

// The key names a binding can use (letters, digits, numpad digits and the named keys), and whether `name` is one. Not in it: Esc, F2 to F6
// and F9, Delete, keypad + and -, and the left, right and middle mouse buttons, which the emulator and the game layer keep for themselves.
std::vector<std::string> bindableKeys();
bool bindableKey(std::string_view name);

// The fork's key name for a Windows virtual-key code ("" = cannot be bound: Esc and the
// emulator's hotkeys F2-F12, Delete and keypad + and -). `extended` is the key message's extended-key flag.
std::string keyNameFromVirtualKey(unsigned vk, bool extended);

// The fork's key name for a Windows side-button or wheel message (WM_XBUTTONDOWN/DBLCLK, WM_MOUSEWHEEL, WM_MOUSEHWHEEL); "" for
// anything else: left, right and middle belong to the game layer.
std::string keyNameFromMouse(unsigned message, unsigned long long wParam);

// A readable label for a key name: "lshift" -> "Left Shift", "q" -> "Q".
std::string keyLabel(std::string_view keyName);

}  // namespace d1l
