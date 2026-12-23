// SPDX-FileCopyrightText: Copyright 2026 D1 Reimagined contributors
// SPDX-License-Identifier: GPL-2.0-or-later
import { useState } from "react";
import { Button } from "@/components/ui/button";
import type { ClientAction, FriendsOp } from "@/bridge/messages";

export interface FriendsView {
  loaded: boolean;
  friends: { name: string; online: boolean }[];
  incoming: string[];
  outgoing: string[];
  error: string;
}

export const noFriends: FriendsView = { loaded: false, friends: [], incoming: [], outgoing: [], error: "" };

// Friends on Our servers; the game's roster shows the same list. Every answer (and error text) comes from the host.
export function FriendsPanel({ view, onAction }: { view: FriendsView; onAction: (action: ClientAction) => void }) {
  const [name, setName] = useState("");
  const send = (op: FriendsOp, who?: string) => onAction({ type: "friends/action", payload: who ? { op, name: who } : { op } });
  const row = (who: string, label: string, buttons: [string, FriendsOp][]) => (
    <li key={`${label}-${who}`} className="flex items-center justify-between gap-2 py-1">
      <span>{who} <span className="text-xs text-muted">{label}</span></span>
      <span className="flex gap-1">
        {buttons.map(([text, op]) => (
          <Button key={op} size="sm" variant="outline" aria-label={`${text} ${who}`} onClick={() => send(op, who)}>{text}</Button>
        ))}
      </span>
    </li>
  );
  const empty = view.loaded && !view.friends.length && !view.incoming.length && !view.outgoing.length;
  return (
    <section aria-labelledby="friends-title" className="rounded-lg border border-border bg-card p-4">
      <h2 id="friends-title" className="mb-2 text-sm font-semibold">Friends (Our servers)</h2>
      <form
        className="mb-2 flex gap-2"
        onSubmit={(e) => { e.preventDefault(); if (name.trim()) { send("request", name.trim()); setName(""); } }}
      >
        <label className="sr-only" htmlFor="friend-name">Guardian name</label>
        <input
          id="friend-name"
          value={name}
          maxLength={32}
          onChange={(e) => setName(e.target.value)}
          placeholder="Guardian name"
          className="h-8 min-w-0 flex-1 rounded-md border border-border bg-background px-2 text-sm focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-accent"
        />
        <Button size="sm" type="submit">Add friend</Button>
      </form>
      {view.error ? <p role="alert" className="mb-2 text-sm text-[#f0a8a8]">{view.error}</p> : null}
      {!view.loaded && !view.error ? <p className="text-sm text-muted">Loading...</p> : null}
      <ul className="text-sm">
        {view.incoming.map((who) => row(who, "wants to be friends", [["Accept", "accept"], ["Decline", "decline"]]))}
        {view.friends.map((f) => row(f.name, f.online ? "online" : "offline", [["Remove", "remove"]]))}
        {view.outgoing.map((who) => <li key={`out-${who}`} className="py-1 text-muted">{who} <span className="text-xs">request sent</span></li>)}
      </ul>
      {empty ? <p className="text-sm text-muted">No friends yet.</p> : null}
    </section>
  );
}
