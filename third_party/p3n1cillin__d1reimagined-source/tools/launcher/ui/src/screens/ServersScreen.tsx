// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
import { useEffect, useRef, useState } from "react";
import { Button } from "@/components/ui/button";
import { guardianNameOk, type ClientAction, type GuardianServer, type ServersState } from "@/bridge/messages";
import { Choices, SettingsFrame, type Option, type SettingsNav } from "./settingsParts";

interface ServersScreenProps {
  state: ServersState | null;  // null until the host answers settings/get-servers
  onAction: (action: ClientAction) => void;
  nav: SettingsNav;
}

const GUARDIANS: (Option<GuardianServer> & { where: string })[] = [
  { value: "this-pc", label: "My Guardian on This PC", where: "This PC" },
  { value: "ours", label: "My Guardian on Our servers", where: "Our servers" },
  { value: "test", label: "My Guardian on the Test server", where: "the Test server" },
];

const SERVERS: Option<ServersState["servers"]>[] = [
  { value: "hosted", label: "Our servers (recommended)" },
  { value: "local", label: "This PC" },
];

export function ServersScreen({ state, onAction, nav }: ServersScreenProps) {
  const [name, setName] = useState(state?.guardian ?? "");
  const [sure, setSure] = useState(false);      // "Start over" was pressed: are you sure?
  const [asking, setAsking] = useState(false);  // a new name is with the servers
  const [key, setKey] = useState("");           // the typed or pasted tester key, until it is sent
  const [changeKey, setChangeKey] = useState(false);  // "Change key" was pressed: the box is there although a key is saved
  const saved = state?.guardian ?? "";
  // Which Guardian "Start over" is about: the one picked, else the one of the servers Setup prepares.
  const [chosen, setChosen] = useState<GuardianServer | null>(null);
  const picked = chosen ?? (state?.servers === "local" ? "this-pc" : "ours");
  const guardian: GuardianServer = (picked === "this-pc" && state?.thisPcWhy) || (picked === "test" && !state?.keySaved) ? "ours" : picked;
  const where = GUARDIANS.find((g) => g.value === guardian)!.where;
  // Every answer ends the wait. Only a new name on the host replaces the box: a refused one stays, to correct it, and so does one half typed
  // while the servers are switched.
  useEffect(() => { setAsking(false); setSure(false); }, [state]);
  useEffect(() => { setName(saved); }, [saved]);
  // Where the keyboard goes once the key's box or button has changed: "Change key..." after a save, the box after an error.
  const keyInput = useRef<HTMLInputElement>(null);
  const keyButton = useRef<HTMLButtonElement>(null);
  const keySent = useRef(false);
  const [focusKey, setFocusKey] = useState(0);
  useEffect(() => { if (focusKey) (keyInput.current ?? keyButton.current)?.focus(); }, [focusKey]);
  useEffect(() => {
    if (state && !state.error) setChangeKey(false);  // a refused key leaves the box there
    if (keySent.current) { keySent.current = false; setFocusKey((n) => n + 1); }
  }, [state]);

  const changed = state !== null && saved !== "" && name !== saved;
  const keyBox = state !== null && (!state.keySaved || changeKey);
  const dirty = changed || key !== "";
  // The box is emptied as the key is sent: from then on only the host has it.
  const saveKey = () => { if (key.trim() !== "") { keySent.current = true; onAction({ type: "settings/save-key", payload: { key } }); setKey(""); } };
  const canSave = changed && guardianNameOk(name) && !asking;
  const rename = () => { if (canSave) { setAsking(true); onAction({ type: "settings/rename-guardian", payload: { name } }); } };

  return (
    <SettingsFrame tab="servers" dirty={dirty} ready={state !== null} nav={nav} onSave={rename} note="These apply at once.">
      {state ? (
        <>
          <Choices
            title="Servers"
            options={state.thisPcWhy ? SERVERS.filter((s) => s.value === "hosted" || s.value === state.servers) : SERVERS}
            value={state.servers}
            onChange={(servers) => onAction({ type: "settings/set-servers", payload: { servers } })}
          />
          <p className="-mt-3 mb-5 text-xs text-muted">
            {state.thisPcWhy || "\"This PC\" needs prepared game data. Nothing in Windows is changed."} Setup prepares what is chosen here. Each Play button on the home
            screen chooses its own servers.
          </p>
          <div className="mb-5">
            {keyBox ? (
              <>
                <label htmlFor="tester-key" className="mb-2 block text-sm font-semibold">Tester key</label>
                <div className="flex flex-wrap items-center gap-3">
                  <input
                    id="tester-key"
                    ref={keyInput}
                    type="password"
                    value={key}
                    maxLength={200}
                    autoFocus={changeKey}
                    autoComplete="off"
                    spellCheck={false}
                    aria-describedby="key-note"
                    onChange={(e) => setKey(e.target.value)}
                    onKeyDown={(e) => { if (e.key === "Enter") { e.preventDefault(); saveKey(); } }}
                    className="h-9 w-96 max-w-full rounded-md border border-border bg-background px-3 text-sm focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-accent"
                  />
                  <Button disabled={key.trim() === ""} onClick={saveKey}>Save key</Button>
                  {key !== "" || changeKey ? <Button variant="outline" onClick={() => { setKey(""); setChangeKey(false); setFocusKey((n) => n + 1); }}>Cancel</Button> : null}
                </div>
              </>
            ) : (
              <>
                <h2 className="mb-2 text-sm font-semibold">Tester key</h2>
                <div className="flex flex-wrap items-center gap-3">
                  <p className="text-sm">A key is saved on this computer.</p>
                  <Button ref={keyButton} variant="outline" onClick={() => setChangeKey(true)}>Change key...</Button>
                </div>
              </>
            )}
            <p id="key-note" className="mt-1 text-xs text-muted">Our servers ask for it. Type /tester-key in our Discord to get one, and keep it to yourself.</p>
          </div>
          <div className="mb-5">
            <label htmlFor="guardian" className="mb-2 block text-sm font-semibold">Guardian name</label>
            {saved === "" ? (
              <p className="text-sm text-muted">You choose a name the first time you play on our servers.</p>
            ) : (
              <>
                <div className="flex flex-wrap items-center gap-3">
                  <input
                    id="guardian"
                    value={name}
                    maxLength={16}
                    autoComplete="off"
                    spellCheck={false}
                    disabled={asking || state.renameWhy !== ""}
                    aria-invalid={changed && !guardianNameOk(name)}
                    aria-describedby="guardian-note"
                    onChange={(e) => setName(e.target.value.trim())}
                    className="h-9 w-56 rounded-md border border-border bg-background px-3 text-sm focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-accent disabled:opacity-50"
                  />
                  <Button type="submit" disabled={!canSave}>Change name</Button>
                  {changed ? <Button variant="outline" disabled={asking} onClick={() => setName(saved)}>Cancel</Button> : null}
                </div>
                <p id="guardian-note" className={changed && !guardianNameOk(name) ? "mt-1 text-xs text-accent" : "mt-1 text-xs text-muted"}>
                  {state.renameWhy || "The name other players see on our servers. 3 to 16 letters, digits, _ or -."}
                </p>
              </>
            )}
          </div>
          <section aria-label="New Guardian" className="mb-5">
            <Choices
              title="New Guardian"
              options={GUARDIANS.filter((g) => (g.value !== "this-pc" || state.thisPcWhy === "") && (g.value !== "test" || state.keySaved))}
              value={guardian}
              onChange={(g) => { setSure(false); setChosen(g); }}
            />
            {sure ? (
              <div role="alertdialog" aria-labelledby="sure" aria-describedby="sure-text" className="rounded-md border border-accent p-4">
                <h3 id="sure" className="text-sm font-semibold">Start over on {where}?</h3>
                <p id="sure-text" className="mb-3 mt-1 text-sm text-muted">
                  {guardian === "this-pc" ? (
                    <>Your This PC Guardian (gear and progress) is set aside, and the next Play on This PC opens character creation. Nothing is deleted, and your Guardian on our servers stays as it is.</>
                  ) : (
                    <>Your Guardian's level, gear and progress on {where} start again, and the next Play there opens character creation. Your name and friends stay. An operator can undo this.</>
                  )}
                </p>
                <div className="flex flex-wrap gap-3">
                  <Button autoFocus onClick={() => setSure(false)}>Keep my Guardian</Button>
                  <Button variant="outline" onClick={() => { setSure(false); onAction({ type: "settings/start-over", payload: { confirmed: true, server: guardian } }); }}>Start over</Button>
                </div>
              </div>
            ) : (
              <Button variant="outline" disabled={state.resetWhy !== ""} aria-describedby={state.resetWhy ? "reset-why" : undefined} onClick={() => setSure(true)}>
                Start over on {where}...
              </Button>
            )}
            {state.resetWhy ? <p id="reset-why" className="mt-1 text-xs text-muted">{state.resetWhy}</p> : null}
          </section>
          <div className="flex flex-wrap items-center gap-3">
            <Button variant="outline" onClick={nav.onBack}>Back</Button>
            <p role="status" className="text-sm">{asking ? "Asking the servers..." : state.error || (dirty ? "" : state.notice)}</p>
          </div>
        </>
      ) : null}
    </SettingsFrame>
  );
}
