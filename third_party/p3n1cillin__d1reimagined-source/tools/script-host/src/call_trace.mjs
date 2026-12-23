// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// OPT-IN (D1_SCRIPTS_TRACE_CALLS=1): a short trace of what the scripts did to the world, for a hosted run.
//
// BullShcript already notes every native call as a `lua ...` line, and those lines stay off the wire unless
// D1_SCRIPT_HOST_LOG=lua. With the knob on, the sidecar lets this subset through on the same channel as the `phase` line
// (stderr, printed by the host as `sidecar: script-host: ...`), so a run can answer questions such as "was the squad placed",
// "did the terminal arm" or "what count did the script read" without the full Lua log:
//   - object create / destroy:       `<row> t4#N object present gen G` / `object absent gen G`
//   - interact arm / disarm:         the filter set-up, `interactable set_enabled_player_filter(...)`, `activity flag 0x... set|cleared`,
//                                    and the interactable's `_use:is_active() -> v`
//   - squad place:                   `<squad> t1#N bodies=B` (and a squad placed again)
//   - squad reports and waits:       `squad <bundle>:<index> alive N (reported)`, has_report() and was_reported_alive() (an answer the lab assist made says `(assist)`), and
//                                    `thread <t> has waited 20 ticks on "<condition>"` (the sleep_until a script is held on)
// A value line (a poll or a count) is passed only when it differs from the last one passed for the same subject, so a poll
// that repeats says nothing; the runtime's own notes are already one per change, this is the second guard. There is no line per
// tick, and a session passes at most TRACE_CAP lines. Default off: with the knob unset nothing is passed.

export const callTraceEnv = (env = process.env) => (env.D1_SCRIPTS_TRACE_CALLS ?? "").trim() === "1";

export const TRACE_CAP = 4000;

// A `value` pattern's first group is the subject (the text before the value): the same line twice in a row is dropped.
const PICKS = [
  { re: /^\S+ t\d+#\d+ object (?:present|absent) gen \d+/ },
  { re: /^\S+ t\d+#\d+ interactable set_(?:enabled|disabled)_player_filter\(/ },
  { re: /^\S+ t\d+#\d+ interactable clear\(\)/ },
  { re: /^\S+ t\d+#\d+ add_players_with_activity_flag\(/ },
  { re: /^(\S+ activity flag 0x[0-9A-Fa-f]+) (?:set|cleared)/, value: true },
  { re: /^(\S+:is_active\(\)) -> /, value: true },
  { re: /^(\S+ t1#\d+ bodies=)\d+/, value: true },
  { re: /^\S+ placed again as incarnation / },
  { re: /^(squad \S+ alive) \d+ \(reported\)/, value: true },
  { re: /^(squad \S+:(?:has_report|was_reported_alive)\(\)) -> (?:true|false)(?: \(assist\))?$/, value: true },
  { re: /^thread \S+ has waited \d+ ticks on "/ },
];

export class CallTrace {
  constructor() {
    this.last = new Map();
    this.passed = 0;
    this.capped = false;
  }

  // The trace line for a session log line, or undefined to leave it off.
  pick(text) {
    if (typeof text !== "string" || !text.startsWith("lua ")) return undefined;
    const line = text.slice(4);
    for (const { re, value } of PICKS) {
      const m = re.exec(line);
      if (!m) continue;
      if (value) {
        if (this.last.get(m[1]) === line) return undefined;
        this.last.set(m[1], line);
      }
      if (this.passed >= TRACE_CAP) {
        if (this.capped) return undefined;
        this.capped = true;
        return `trace: ${TRACE_CAP} lines passed, the rest is dropped`;
      }
      this.passed += 1;
      return `trace: ${line}`;
    }
    return undefined;
  }
}
