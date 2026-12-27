// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
import { useEffect, useRef, useState } from "react";
import type { ClientAction, KeysState } from "@/bridge/messages";
import { Button } from "@/components/ui/button";
import { keyNameFromButton, keyNameFromKey, keyNameFromWheel } from "./keyNames";
import { SaveRow, SettingsFrame, type SettingsNav } from "./settingsParts";

interface KeysScreenProps {
  state: KeysState | null;  // null until the host answers settings/get-keys
  onAction: (action: ClientAction) => void;
  nav: SettingsNav;
}

type Keys = Record<string, string>;  // action id -> key name
const UNMAPPED = "unmapped";  // a shortcut that lost its key
const KEYBOARD_ONLY = ["panel", "teleport"];  // the emulator takes no mouse button or wheel for these
const ONE_KEY = "The settings panel and the teleport take a keyboard key, not a mouse button or the wheel. Press another.";
const NO_KEY = "Not changed: the settings panel or an action would be left without a key. Change that one first.";
const HINT = "Choose a key to change it, then press the new one, Mouse 4 or 5, or turn the wheel.";
const WAITING = "Press the key, Mouse 4 or 5, or turn the wheel. Esc cancels.";
const REFUSED = "That key cannot be used (Esc, F2 to F6, F9, Delete, keypad + and - and the left, right and middle mouse buttons are reserved). Press another.";

const keysOf = (s: KeysState, field: "key" | "defaultKey" = "key"): Keys => Object.fromEntries(s.actions.map((a) => [a.id, a[field]]));
// The rule of bindings.cpp's assignKey. Whoever had the key: a game action takes the replaced one, a shortcut is left unmapped, the settings panel
// goes back to F10. null when that cannot be done (the panel would have no key, or a game action none).
function assign(state: KeysState, keys: Keys, id: string, name: string): Keys | null {
  const next = { ...keys, [id]: name };
  const panel = state.actions.find((a) => a.id === "panel");
  const fromPanel = panel !== undefined && id !== panel.id && keys[panel.id] === name;
  if (fromPanel && name === panel.defaultKey) return null;
  for (const taken of fromPanel ? [name, panel.defaultKey] : [name]) {
    for (const a of state.actions) {
      if (a.id === id || a.id === panel?.id || keys[a.id] !== taken) continue;
      if (!a.shortcut && keys[id] === UNMAPPED) return null;
      next[a.id] = a.shortcut ? UNMAPPED : keys[id];
    }
  }
  if (fromPanel) next[panel.id] = panel.defaultKey;
  return next;
}
const same = (a: Keys, b: Keys) => Object.keys(a).every((id) => a[id] === b[id]);

export function KeysScreen({ state, onAction, nav }: KeysScreenProps) {
  const [draft, setDraft] = useState<Keys | null>(state && keysOf(state));
  const [waiting, setWaiting] = useState<string | null>(null);  // the action whose new key is awaited
  const [hint, setHint] = useState(HINT);
  const pressed = useRef(false);  // the side button that was just bound: its release must not go back a page
  const reset = () => { setDraft(state && keysOf(state)); setHint(HINT); };
  // What the host has replaces what is shown, except after a save that failed: the choices stay, to try again.
  useEffect(() => { if (state && !state.error) reset(); }, [state]);

  useEffect(() => {
    if (!state || waiting === null) return undefined;
    const names = state.names;
    const take = (event: Event, name: string) => {
      event.preventDefault();
      event.stopPropagation();
      if (!Object.hasOwn(names, name)) { setHint(REFUSED); return; }
      if (KEYBOARD_ONLY.includes(waiting) && /button|^mousewheel/.test(name)) { setHint(ONE_KEY); return; }
      const next = draft && assign(state, draft, waiting, name);  // a key does one thing
      setWaiting(null);
      if (!next) { setHint(NO_KEY); return; }
      setDraft(next);
      // The PC layout itself presses reload for Mouse 4 and crouch for Mouse 5 as well, whatever is bound here.
      setHint(name === "sidebuttonback" && waiting !== "reload" && waiting !== "interact" ? "In the game, Mouse 4 also reloads (part of the PC layout)."
        : name === "sidebuttonforward" && waiting !== "crouch" ? "In the game, Mouse 5 also crouches (part of the PC layout)." : HINT);
    };
    const onKey = (e: KeyboardEvent) => {
      if (e.repeat) { e.preventDefault(); return; }  // the Enter that chose this action, still held
      if (e.key !== "Escape") { take(e, keyNameFromKey(e)); return; }
      e.preventDefault();
      e.stopPropagation();
      setWaiting(null);
      setHint(HINT);
    };
    const onMouse = (e: MouseEvent) => {
      const name = keyNameFromButton(e.button);
      if (name) { pressed.current = true; take(e, name); }
      else if (e.button === 0) { setWaiting(null); setHint(HINT); }  // a click elsewhere is a change of mind
    };
    const onWheel = (e: WheelEvent) => take(e, keyNameFromWheel(e));
    window.addEventListener("keydown", onKey, true);
    window.addEventListener("mousedown", onMouse, true);
    window.addEventListener("wheel", onWheel, { capture: true, passive: false });
    return () => {
      window.removeEventListener("keydown", onKey, true);
      window.removeEventListener("mousedown", onMouse, true);
      window.removeEventListener("wheel", onWheel, true);
    };
  }, [state, waiting, draft]);
  useEffect(() => {
    const release = (e: MouseEvent) => { if (pressed.current && keyNameFromButton(e.button)) { pressed.current = false; e.preventDefault(); } };
    window.addEventListener("mouseup", release, true);
    return () => window.removeEventListener("mouseup", release, true);
  }, []);

  const dirty = state !== null && draft !== null && !same(draft, keysOf(state));
  const save = () => { if (draft && dirty) onAction({ type: "settings/save-keys", payload: { keys: draft } }); };
  const unused = !state ? "" : state.native ? "The game runs without the emulator now (Game settings) and has its own keys there: its settings panel (F10 unless you changed it) changes them."
    : !state.pcLayout ? "These keys are not in use now: they need the PC layout (Controls settings)." : "";

  return (
    <SettingsFrame tab="keys" dirty={dirty} ready={state !== null && draft !== null} nav={nav} onSave={save}>
      {state && draft ? (
        <>
          {unused ? <p className="mb-4 rounded-md border border-accent px-3 py-2 text-sm">{unused}</p> : null}
          {[false, true].map((shortcuts) => (
          <section key={String(shortcuts)} aria-label={shortcuts ? "Shortcuts" : "Game keys"}>
          {shortcuts ? <h3 className="mb-2 text-sm font-semibold text-accent">Shortcuts</h3> : null}
          <ul className="mb-4 grid gap-x-10 gap-y-2 sm:grid-cols-2">
            {state.actions.filter((a) => !!a.shortcut === shortcuts).map((a) => (
              <li key={a.id} className="flex items-center justify-between gap-3">
                <span className="text-sm font-semibold">{a.label}</span>
                <Button
                  size="sm"
                  className="w-32"
                  variant={waiting === a.id ? "default" : "outline"}
                  aria-label={`${a.label}: ${waiting === a.id ? "press a key" : state.names[draft[a.id]]}`}
                  onClick={() => { setWaiting(a.id); setHint(WAITING); }}
                >
                  {waiting === a.id ? "Press a key..." : state.names[draft[a.id]]}
                </Button>
              </li>
            ))}
          </ul>
          </section>
          ))}
          <p role="note" aria-live="polite" className="mb-4 text-xs text-muted">{hint}</p>
          <Button size="sm" variant="outline" className="mb-4" disabled={same(draft, keysOf(state, "defaultKey"))} onClick={() => { setDraft(keysOf(state, "defaultKey")); setHint(HINT); }}>
            Use the default keys
          </Button>
          <p className="mb-5 text-xs text-muted">
            Keys changed here are used instead of the ones from the game's settings panel. With all of them at their defaults, the panel's are used.
          </p>
          <SaveRow dirty={dirty} valid={waiting === null} state={state} onCancel={() => { setWaiting(null); reset(); }} onBack={nav.onBack} />
        </>
      ) : null}
    </SettingsFrame>
  );
}
