// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// OPT-IN (D1_SCRIPTS_EARLY_TRIGGERS=1): a trigger the player crossed before its script first armed it still counts.
//
// The client reports a trigger volume on entry, armed or not. BullShcript forgets a report older than 10 s when the script arms the
// trigger, so a player who ran ahead had to walk back through the volume. With this on, a trigger's FIRST arm keeps an earlier report
// of any age. Every later arm asks for a new entry, as before, and so does a trigger crossed before a hard wipe.

export const earlyTriggersEnv = (env = process.env) => (env.D1_SCRIPTS_EARLY_TRIGGERS ?? "").trim() === "1";

// Installed on one runtime. `fired(key)` notes a report; `wiped()` ends the grace of every trigger reported so far.
export function keepEarlyTriggers(runtime, log = () => undefined) {
  const forget = runtime.forgetStaleTriggerFire?.bind(runtime);
  if (!forget) {
    log("early triggers: this BullShcript has no forgetStaleTriggerFire; nothing changes");
    return undefined;
  }
  const reported = new Set();
  const spent = new Set();
  runtime.forgetStaleTriggerFire = (key) => {
    if (spent.has(key)) return forget(key);
    spent.add(key);
    if (reported.has(key)) log(`early triggers: ${key} was crossed before its first arm; it counts`);
  };
  return {
    fired: (key) => reported.add(key),
    wiped: () => {
      for (const key of reported) spent.add(key);
    },
  };
}
