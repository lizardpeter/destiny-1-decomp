// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// @vitest-environment jsdom
import { cleanup, fireEvent, render, screen } from "@testing-library/react";
import { afterEach, describe, expect, it, vi } from "vitest";
import type { KeysState } from "@/bridge/messages";
import { keyNameFromKey, keyNameFromWheel } from "./keyNames";
import { KeysScreen } from "./KeysScreen";

afterEach(cleanup);

const action = (id: string, label: string, key: string, defaultKey = key, shortcut = false) => ({ id, label, key, defaultKey, shortcut });
const saved: KeysState = {
  actions: [action("jump", "Jump", "space"), action("reload", "Reload", "r"), action("melee", "Melee", "v", "c")],
  names: { space: "Space", r: "R", v: "V", c: "C", q: "Q", enter: "Enter", sidebuttonback: "Mouse 4", mousewheelup: "Wheel Up" },
  pcLayout: true, native: false, saved: false, error: "",
};
const nav = { servers: true, onTab: vi.fn(), onBack: vi.fn(), onOther: vi.fn() };
const button = (name: string) => screen.getByRole<HTMLButtonElement>("button", { name });
const show = (part: Partial<KeysState> = {}) => {
  const onAction = vi.fn();
  const view = render(<KeysScreen state={{ ...saved, ...part }} onAction={onAction} nav={nav} />);
  return { onAction, again: (next: Partial<KeysState>) => view.rerender(<KeysScreen state={{ ...saved, ...next }} onAction={onAction} nav={nav} />) };
};

describe("KeysScreen", () => {
  it("binds the next key, swaps with the action that had it, and saves every action", () => {
    const { onAction, again } = show();
    expect(button("Save").disabled).toBe(true);
    fireEvent.click(button("Jump: Space"));
    expect(button("Save").disabled).toBe(true);
    fireEvent.keyDown(window, { code: "KeyR", key: "r" });
    expect([button("Jump: R"), button("Reload: Space")]).toHaveLength(2);
    fireEvent.click(button("Save"));
    const keys = { jump: "r", reload: "space", melee: "v" };
    expect(onAction.mock.calls).toEqual([[{ type: "settings/save-keys", payload: { keys } }]]);
    again({ error: "The key bindings could not be written." });
    expect(button("Jump: R")).toBeTruthy();  // the choices stay, to try again
    fireEvent.click(button("Cancel"));
    expect(button("Jump: Space")).toBeTruthy();
  });

  it("refuses the reserved keys, ignores a held one, and Esc or a click elsewhere cancels", () => {
    show();
    fireEvent.click(button("Jump: Space"));
    fireEvent.keyDown(window, { code: "Enter", key: "Enter", repeat: true });
    fireEvent.keyDown(window, { code: "F4", key: "F4" });
    expect(screen.getByRole("note").textContent).toContain("cannot be used");
    expect(fireEvent.keyDown(window, { code: "Escape", key: "Escape" })).toBe(false);
    expect(button("Jump: Space")).toBeTruthy();
    fireEvent.click(button("Jump: Space"));
    fireEvent.mouseDown(document.body, { button: 0 });
    fireEvent.keyDown(window, { code: "KeyQ", key: "q" });
    expect(button("Jump: Space")).toBeTruthy();
  });

  it("takes the side buttons and the wheel, and says what the PC layout does with Mouse 4 as well", () => {
    show();
    fireEvent.click(button("Jump: Space"));
    fireEvent.mouseDown(window, { button: 3 });
    expect(button("Jump: Mouse 4")).toBeTruthy();
    expect(screen.getByRole("note").textContent).toContain("also reloads");
    expect(fireEvent.mouseUp(window, { button: 3 })).toBe(false);  // does not go back a page
    fireEvent.click(button("Reload: R"));
    expect(fireEvent.wheel(window, { deltaY: -120 })).toBe(false);
    expect(button("Reload: Wheel Up")).toBeTruthy();
  });

  it("puts the default keys back, and says when the keys are not in use", () => {
    const { onAction, again } = show();
    fireEvent.click(button("Use the default keys"));
    fireEvent.click(button("Save"));
    expect(onAction.mock.calls[0][0].payload.keys).toEqual({ jump: "space", reload: "r", melee: "c" });
    again({ pcLayout: false });
    expect(screen.getByText(/need the PC layout/)).toBeTruthy();
    again({ native: true });
    expect(screen.getByText(/F10 unless you changed it/)).toBeTruthy();
  });
});

describe("the shortcuts", () => {
  const teleport = action("teleport", "Teleport", "f1", "f1", true);
  const panel = action("panel", "Panel", "f10", "f10", true);
  const actions = [...saved.actions, teleport, panel];
  const names = { ...saved.names, f1: "F1", f10: "F10", f12: "F12", unmapped: "Not set" };

  it("are a group of their own that takes function keys; a shortcut whose key is taken is left unmapped", () => {
    const { onAction } = show({ actions, names });
    expect(screen.getByRole("region", { name: "Shortcuts" }).textContent).toContain("Teleport");
    fireEvent.click(button("Jump: Space"));
    fireEvent.keyDown(window, { code: "F1", key: "F1" });
    expect([button("Jump: F1"), button("Teleport: Not set")]).toHaveLength(2);
    fireEvent.click(button("Save"));
    expect(onAction.mock.calls[0][0].payload.keys).toEqual({ jump: "f1", reload: "r", melee: "v", teleport: "unmapped", panel: "f10" });
  });

  it("takes only a keyboard key for the panel and the teleport", () => {
    show({ actions, names: { ...names, sidebuttonback: "Mouse 4", mousewheelup: "Wheel Up" } });
    fireEvent.click(button("Panel: F10"));
    fireEvent.mouseDown(window, { button: 3 });
    expect(screen.getByRole("note").textContent).toContain("keyboard key");
    fireEvent.wheel(window, { deltaY: -120 });
    expect(screen.getByRole("button", { name: "Panel: press a key" })).toBeTruthy();
  });

  it("never leaves the panel without a key", () => {
    const { onAction } = show({ actions, names });
    fireEvent.click(button("Jump: Space"));
    fireEvent.keyDown(window, { code: "F10", key: "F10" });
    expect(screen.getByRole("note").textContent).toContain("without a key");
    fireEvent.click(button("Panel: F10"));
    fireEvent.keyDown(window, { code: "F12", key: "F12" });
    fireEvent.click(button("Teleport: F1"));
    fireEvent.keyDown(window, { code: "F12", key: "F12" });  // taken from the panel: it goes back to F10
    fireEvent.click(button("Save"));
    expect(onAction.mock.calls[0][0].payload.keys).toEqual({ jump: "space", reload: "r", melee: "v", teleport: "f12", panel: "f10" });
  });
});

describe("the key names", () => {
  it("follow the keyboard's layout, except the digits", () => {
    const names = ([["KeyQ", "a"], ["KeyA", "A"], ["KeyZ", "\u044f"], ["Digit1", "&"], ["Numpad7", "Home"], ["Semicolon", "m"], ["Backquote", "`"], ["ShiftRight", "Shift"], ["KeyA", "\u00e4"], ["BracketLeft", "\u00fc"], ["Delete", "Delete"], ["F5", "F5"], ["NumpadAdd", "+"], ["Backquote", "Dead"]] as const).map(([code, key]) => keyNameFromKey({ code, key }));
    expect(names).toEqual(["a", "a", "z", "1", "kp7", "m", "grave", "rshift", "", "", "", "", "", ""]);
    expect([{ deltaX: 0, deltaY: 3 }, { deltaX: -9, deltaY: 1 }, { deltaX: 0, deltaY: 0 }].map(keyNameFromWheel)).toEqual(["mousewheeldown", "mousewheelleft", ""]);
  });
});
