// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// D1_SANDBOX (#1150): the host's `sandbox` control lines for a running mission, as the `sandbox` message
// (PROTOCOL.md). Each command does what a script or a client report would do through BullShcript's own
// entry points (the debugger's jump to a phase and its row actions), so the rows that follow go out the usual way.
// Bad input changes nothing and logs one line saying why; nothing here throws. `scale` is the host's own
// (script_bridge.rs) and never arrives.

import { pathToFileURL } from "node:url";
import { join } from "node:path";

// A squad row's cells hold 16-bit counts (row_encoders.rs).
export const MAX_COUNT = 0x7fff;

// BullShcript's debugger entry points, or undefined when this checkout lacks them (the commands then say so).
export async function loadSandboxApi(bs) {
  try {
    const at = (file) => import(pathToFileURL(join(bs.dir, file)).href);
    const [reset, world] = await Promise.all([at("dist/host/schedule/phase_reset.js"), at("dist/debug/world.js")]);
    return { jumpToPhase: reset.jumpToPhase, runRowAction: world.runRowAction };
  } catch {
    return undefined;
  }
}

const NAMES_PER_LINE = 12;

// A row is named by its script name with the phase in front (as `list` shows); the bare name works when one row has it.
// The rows of one type by name, from the session's bundles: [{ bundle, typeId, typeIndex, name }].
function rowsOf(session, typeId) {
  const out = [];
  for (const tag of session.bundles) {
    for (const row of tag.rows) {
      if (row.typeId === typeId && row.name) out.push({ bundle: tag.bundle, name: row.name, typeId, typeIndex: row.typeIndex });
    }
  }
  return out;
}

function find(session, typeId, name, what, say) {
  const hits = rowsOf(session, typeId).filter((r) => r.name === name || r.name.endsWith(`.${name}`));
  if (hits.length === 0) return say(`no ${what} named ${name} (try: sandbox list)`);
  if (hits.length > 1) return say(`${what} ${name} is ambiguous: ${hits.length} rows carry it (use PHASE.NAME)`);
  return hits[0];
}

const integer = (text) => (/^\d{1,9}$/.test(text ?? "") ? Number(text) : undefined);

// Runs one command. `args` are the words after `sandbox`.
export function runSandbox(session, args) {
  const say = (text) => {
    session.log(`sandbox: ${text}`);
    return undefined;
  };
  try {
    const api = session.sandboxApi;
    const r = session.runtime;
    const [cmd, ...rest] = args.map(String);
    switch (cmd) {
      case "phase": {
        const index = integer(rest[0]);
        const count = session.activity.phases.length;
        if (rest.length !== 1 || index === undefined || index >= count) {
          return say(`phase wants a number from 0 to ${count - 1} (got ${rest.join(" ") || "nothing"})`);
        }
        if (!api) return say("this BullShcript checkout has no phase jump");
        api.jumpToPhase(r, index);
        return say(`phase ${index} (${session.activity.phases[index].name}) started`);
      }
      case "place": {
        const count = rest[1] === undefined ? undefined : integer(rest[1]);
        if (rest.length < 1 || rest.length > 2 || (rest[1] !== undefined && (count === undefined || count < 1))) {
          return say("place wants a squad name and optionally a member count of 1 or more");
        }
        const row = find(session, session.types.Squad, rest[0], "squad", say);
        if (!row) return undefined;
        if (!api) return say("this BullShcript checkout has no row actions");
        api.runRowAction(r, row.bundle, row.typeId, row.typeIndex, "place", []);
        if (count !== undefined) {
          const n = Math.min(count, MAX_COUNT);
          r.writer.bodies(row, n);
          // the handle that placed it measures its alive count against the bodies asked for
          const handle = r.objects.find((o) => o.row?.bundle === row.bundle && o.row.typeId === row.typeId && o.row.typeIndex === row.typeIndex);
          if (handle?.squad) handle.squad.desiredBodies = n;
          if (n !== count) say(`${count} is more than a squad row holds; ${n} placed`);
        }
        return say(`placed ${row.name}${count === undefined ? "" : ` with ${Math.min(count, MAX_COUNT)}`}`);
      }
      case "clear": {
        if (rest.length !== 1) return say("clear wants a squad name or all");
        if (!api) return say("this BullShcript checkout has no row actions");
        const squads = rest[0] === "all"
          ? rowsOf(session, session.types.Squad).filter((q) => (r.itemState.squad({ bundle: q.bundle, typeId: q.typeId, typeIndex: q.typeIndex }).bodies ?? 0) > 0)
          : [find(session, session.types.Squad, rest[0], "squad", say)].filter(Boolean);
        for (const q of squads) api.runRowAction(r, q.bundle, q.typeId, q.typeIndex, "remove", []);
        if (squads.length > 0 || rest[0] === "all") say(`cleared ${rest[0] === "all" ? `${squads.length} placed squads` : rest[0]}`);
        return undefined;
      }
      case "kill": {
        // As if the party killed the squad: its client reports none left in combat (a test shortcut; the
        // script's own waits then run as after a fight).
        if (rest.length !== 1) return say("kill wants a squad name");
        const row = find(session, session.types.Squad, rest[0], "squad", say);
        if (!row) return undefined;
        // The client's own report of a squad going down: alive at its placed size (at least 1), then 0.
        const at = { bundle: row.bundle, type_index: row.typeIndex };
        const placed = r.itemState.squad({ bundle: row.bundle, typeId: row.typeId, typeIndex: row.typeIndex }).bodies ?? 0;
        session.handle({ type: "squad_alive", ...at, count: Math.max(1, placed) });
        session.handle({ type: "squad_alive", ...at, count: 0 });
        return say(`killed ${row.name}`);
      }
      case "trigger": {
        if (rest.length !== 1) return say("trigger wants a player trigger name");
        const row = find(session, session.types.PlayerTrigger, rest[0], "player trigger", say);
        if (!row) return undefined;
        const item = { bundle: row.bundle, typeIndex: row.typeIndex };
        session.earlyTriggers?.fired(session.api.itemKey(item.bundle, item.typeIndex));
        r.reportTriggerFired(item);
        return say(`trigger ${row.name} fired`);
      }
      case "list": {
        const phases = session.activity.phases.map((p, i) => `${i}=${p.name}`);
        say(`phases (running: ${r.phaseIndex}): ${phases.join(" ")}`);
        for (const [what, typeId] of [["squads", session.types.Squad], ["triggers", session.types.PlayerTrigger]]) {
          const names = [...new Set(rowsOf(session, typeId).map((x) => x.name))].sort();
          for (let i = 0; i < names.length; i += NAMES_PER_LINE) say(`${what}: ${names.slice(i, i + NAMES_PER_LINE).join(" ")}`);
          if (names.length === 0) say(`${what}: none`);
        }
        return undefined;
      }
      default:
        return say(`unknown command ${cmd ?? "(none)"} (want phase, place, clear, kill, trigger, scale or list)`);
    }
  } catch (error) {
    return say(`${args.join(" ")} failed: ${error?.message ?? error}`);
  }
}
