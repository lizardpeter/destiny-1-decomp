// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// The emulator's name for a key, mouse button or wheel turn the page sees ("" for one it has no name for). It names keys by what the player's
// keyboard layout prints on them, with the digits row always digits, as SDL does; so must this.
const BY_CODE: Record<string, string> = {
  Space: "space", Tab: "tab", Enter: "enter", Backspace: "backspace", CapsLock: "capslock", Insert: "insert", Home: "home", End: "end",
  PageUp: "pgup", PageDown: "pgdown", ArrowUp: "up", ArrowDown: "down", ArrowLeft: "left", ArrowRight: "right",
  ShiftLeft: "lshift", ShiftRight: "rshift", ControlLeft: "lctrl", ControlRight: "rctrl", AltLeft: "lalt", AltRight: "ralt",
  F1: "f1", F7: "f7", F8: "f8", F10: "f10", F11: "f11", F12: "f12",  // the other function keys have the emulator's fixed hotkeys
  NumpadEnter: "kpenter", NumpadMultiply: "kpasterisk", NumpadDivide: "kpslash", NumpadDecimal: "kpperiod",
};
const BY_CHARACTER: Record<string, string> = {
  "`": "grave", "-": "minus", "=": "equals", "[": "lbracket", "]": "rbracket", "\\": "backslash", ";": "semicolon", "'": "apostrophe",
  ",": "comma", ".": "period", "/": "slash",
};

export function keyNameFromKey(e: { code: string; key: string }): string {
  if (Object.hasOwn(BY_CODE, e.code)) return BY_CODE[e.code];
  const digit = /^(Digit|Numpad)([0-9])$/.exec(e.code);
  if (digit) return (digit[1] === "Numpad" ? "kp" : "") + digit[2];
  if (/^[a-z]$/i.test(e.key)) return e.key.toLowerCase();
  if (Object.hasOwn(BY_CHARACTER, e.key)) return BY_CHARACTER[e.key];
  // A layout without Latin letters (Russian, Greek): the letter of the key's place.
  const letter = /^Key([A-Z])$/.exec(e.code);
  return letter && e.key.length === 1 && e.key.charCodeAt(0) > 0x17f ? letter[1].toLowerCase() : "";
}

export function keyNameFromButton(button: number): string {
  return button === 3 ? "sidebuttonback" : button === 4 ? "sidebuttonforward" : "";  // left, right and middle belong to the game
}

export function keyNameFromWheel(e: { deltaX: number; deltaY: number }): string {
  if (e.deltaX === 0 && e.deltaY === 0) return "";
  if (Math.abs(e.deltaX) > Math.abs(e.deltaY)) return e.deltaX < 0 ? "mousewheelleft" : "mousewheelright";
  return e.deltaY < 0 ? "mousewheelup" : "mousewheeldown";
}
