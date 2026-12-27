// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Text only, every script folder: no wait that can last for ever on something the game may never report, and no door that only appears as it
// opens. No export and no script runtime needed.

import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { basename, dirname, join, resolve } from "node:path";
import { describe, it } from "node:test";
import { fileURLToPath } from "node:url";

const SCRIPTS = resolve(dirname(fileURLToPath(import.meta.url)), "../../../ps4/scripts/56578");

// Counts that only thin a squad (alive_count() <= n: the next wave of a lane or a mechanic) are not deaths and are not looked at, nor is a
// wait on one named member (a boss).
// A wait for the whole of a squad to be dead: its count at 0, or a loop that says "not yet" while a squad stands.
const DEATH = /\.alive_count\(\) (?:== 0|<= 0|< 1)(?!\d)|\.alive_count\(\) > 0:\s*\n\s*return false|\bnot (?!\w*__|boss\b|guard\b)\w+(?:\[\w+\])?\.is_alive\(\)/; // not a named member (squad__member, or the boss or guard of wait_fall and wait_guard)
// a wait with another way out: the players walking on, or a clock of its own (the never_ flag)
const OTHER_WAY_OUT = /\bor (?:\w+\.was_entered\(\)|\w+\.is_triggered\(\)|across\b)|\bnever_\w+/;
// Waits that read a squad's death themselves instead of through the shared wait (tools/strike-gen/carry.mjs): "file stem:block" -> why.
const OWN_WAITS = {
  // the worlds with a never-reported clock of their own (watch_never_*, tools/story-gen)
  "bundle_7556a7bb:squad_fell": "its own never-reported clock",
  "bundle_b41e2f1d:squad_fell": "its own never-reported clock; the Ultra is a boss and has none",
  "bundle_d53aaa20:wave_fell": "its own never-reported clock",
  "bundle_d53aaa20:sleep_until_boss_dead": "a boss: the ogre",
  "enc_gatehouse_outer_portal2:boss_gone": "a boss: the goliath",
  "enc_tank_portal2:boss_gone": "a boss: the ultra gladiator",
  "arena_champion_defend:_disarm": "an object (a mine), not a squad; the twist has a limit of its own",
  "arena_champion_destroy:_one": "an object, not a squad; the twist has a limit of its own",
  "quest_paper_mission5:group_dead": "in the last fight of this world, before its end",
  "quest_paper_mission5:arrays_dead": "in the last fight of this world, before its end",
  // the raids: bosses, gate keepers, sword bearers and whatever a mechanic counts
  "raid1_lens_bridge:sc_last": "bosses",
  "raid1_lens_council:roused": "gate keepers: either one waking or falling starts the fight, as do the halls",
  "raid1_lens_council:sc_fight": "the boss",
  "raid1_lens_finale:sc_swords": "sword bearer",
  "raid1_lens_finale:sc_boomer_left": "raid mechanic: the boomers come back",
  "raid1_lens_finale:sc_boomer_right": "raid mechanic: the boomers come back",
  "raid1_lens_hall:sc_hall": "raid mechanic: the turrets that hold the walls",
  "raid_epiphany_oryx_boss:first_of_the_taken": "raid mechanic: the two Knights that hold the plates before Oryx goes on",
  "raid_epiphany_ogre_pool:sc_hang": "an object (the sack), not a squad",
  "raid_epiphany_statue_lock:bring": "an object (the Relic), not a squad",
  "enc_raid_bridge_oracle:sc_minotaurs": "raid mechanic: one Minotaur at a time; it holds only its own next one",
  "enc_raid_throne_relic:sc_future": "a gate keeper and his guards",
};

const NO_MEMBERS = new Set(["raid_promise:sq_fallen_spawn_points"]);

const files = readdirSync(SCRIPTS, { recursive: true }).map(String).filter((f) => /\.es[pu]?$/.test(f) && !/_squadwait\.esu$/.test(f)).map((f) => {
  const lines = readFileSync(join(SCRIPTS, f), "utf8").split(/\r?\n/).map((l) => (l.trimStart().startsWith("#") ? "" : l.replace(/\s+#[^"]*$/, "")));
  const blocks = [];
  let cur;
  for (const line of lines) {
    const head = /^\s*(def|script)\s+(\w+)\(([^)]*)\)/.exec(line);
    if (head) blocks.push((cur = { name: head[2], script: head[1] === "script", indent: line.length - line.trimStart().length, params: head[3].split(",").map((p) => p.trim()), lines: [] }));
    else if (cur && line.trim() && line.length - line.trimStart().length <= cur.indent) cur = undefined;
    else cur?.lines.push(line.trim());
  }
  const path = f.replaceAll("\\", "/");
  return { path, world: path.split("/")[0], stem: basename(path).replace(/\.es[pu]?$/, ""), text: lines.join("\n"), blocks };
});

const WAIT = /^(?:sleep_until|while)\b[ (]*(.*)$/; // not sleep_until_timeout: that one ends by itself
const calls = (text, name) => new RegExp(`(?<![\\w.])${name}\\(`).test(text);

// The blocks of a file something runs: its scripts, what another file of the world calls by the file's name, and what those call. (A helper
// every generated file carries but none calls is not a wait.)
const liveBlocks = new Map();
function live(file) {
  if (liveBlocks.has(file)) return liveBlocks.get(file);
  const others = files.filter((f) => f.world === file.world && f !== file).map((f) => f.text).join("\n");
  const out = new Set(file.blocks.filter((b) => b.script || file.path.endsWith(".esu") || others.includes(`.${b.name}(`)));
  for (const b of out) for (const next of file.blocks) if (b.lines.some((l) => calls(l, next.name))) out.add(next);
  liveBlocks.set(file, out);
  return out;
}

// The blocks of one file whose answer an unbounded wait reads: the waiting lines, and the blocks their conditions call.
function waitReads(file) {
  const reads = []; // [block name, text]
  const seen = new Set();
  const follow = (cond) => {
    for (const b of file.blocks) {
      if (seen.has(b) || b.name === "squad_gone" || !calls(cond, b.name)) continue;
      seen.add(b);
      const body = b.lines.join("\n");
      reads.push([b.name, body]);
      follow(body);
    }
  };
  for (const b of file.blocks) for (const line of live(file).has(b) ? b.lines : []) {
    const cond = WAIT.exec(line)?.[1];
    if (cond === undefined) continue;
    reads.push([b.name, cond]);
    follow(cond);
  }
  return reads;
}

// Splits at the commas that are not inside brackets or parentheses.
function split(text) {
  const out = [""];
  let depth = 0;
  for (const c of text) {
    if ("[(".includes(c)) depth += 1;
    if ("])".includes(c)) depth -= 1;
    if (c === "," && !depth) out.push("");
    else out[out.length - 1] += c;
  }
  return out.map((s) => s.trim()).filter(Boolean);
}

// The squads named in a file's group_dead() / fight() / squads_dead() arguments, through list functions, arrays and parameters.
function namedInWaits(file) {
  const out = new Set();
  const arrays = new Map([...file.text.matchAll(/^static_array<squad, (\d+)> (\w+)/gm)].map((m) => [m[2], Number(m[1])]));
  const argsOf = (name) => file.blocks.flatMap((b) => b.lines.flatMap((line) => {
    const out = [];
    for (const m of line.matchAll(new RegExp(`(?<![\\w.])${name}\\(`, "g"))) {
      let depth = 1;
      let i = m.index + m[0].length;
      for (; i < line.length && depth; i += 1) depth += line[i] === "(" ? 1 : line[i] === ")" ? -1 : 0;
      out.push({ block: b, args: split(line.slice(m.index + m[0].length, i - 1)) });
    }
    return out;
  }));
  const done = new Set();
  const add = (expr, block) => {
    let m;
    if (/^\[.*\]$/.test(expr)) return split(expr.slice(1, -1)).forEach((e) => add(e, block));
    if ((m = /^(\w+)\[(.+)\]$/.exec(expr))) {
      if (/^\d+$/.test(m[2])) return out.add(expr);
      return add(m[1], block);
    }
    if ((m = /^(\w+)\(.*\)$/.exec(expr))) return file.blocks.filter((b) => b.name === m[1]).forEach((b) => b.lines.forEach((l) => /^return \[/.test(l) && add(l.slice(7), b)));
    if (arrays.has(expr)) return Array.from({ length: arrays.get(expr) }, (_, i) => out.add(`${expr}[${i}]`));
    const k = block.params.indexOf(expr);
    if (k >= 0) {
      if (done.has(`${block.name}:${k}`)) return undefined;
      done.add(`${block.name}:${k}`);
      return argsOf(block.name).forEach((c) => c.args[k] && add(c.args[k], c.block));
    }
    return /^sq_\w+$/.test(expr) ? out.add(expr) : undefined;
  };
  const HELPER = new Set(["fight", "group_dead", "squads_dead", "arrays_dead"]);
  for (const name of ["group_dead", "fight", "squads_dead"]) for (const c of argsOf(name)) if (!HELPER.has(c.block.name) && c.args[0]) add(c.args[0], c.block);
  return out;
}

describe("no script waits for ever on a squad", () => {
  it("reads a squad's death through the shared wait, or says why not", () => {
    const problems = [];
    const used = new Set();
    for (const file of files) {
      for (const [block, text] of waitReads(file)) {
        // a recorded sequence's cue (tools/strike-gen/sequences.mjs): nothing waits on it, so it may wait for ever
        if (/^seq_cue_\d+$/.test(block) || !DEATH.test(text) || OTHER_WAY_OUT.test(text)) continue;
        const key = `${file.stem}:${block}`;
        if (OWN_WAITS[key]) used.add(key);
        else problems.push(`${file.path} ${block}: ${text.split("\n").find((l) => l.includes("alive_count"))}`);
      }
    }
    assert.deepEqual(problems, []);
    assert.deepEqual(Object.keys(OWN_WAITS).filter((k) => !used.has(k)), [], "exceptions nothing uses");
  });

  it("gives every squad it names in a wait a wait of its own", () => {
    const problems = [];
    let checked = 0;
    for (const file of files) {
      if (!file.blocks.some((b) => b.name === "squad_gone")) continue;
      const slots = new Set([...file.text.matchAll(/^\s+if sq == ([\w[\]]+):/gm)].map((m) => m[1]));
      for (const squad of namedInWaits(file)) {
        checked += 1;
        // a squad the export gives no member archetype is not tracked (carry.mjs hasMembers())
        if (!slots.has(squad) && !NO_MEMBERS.has(`${file.world}:${squad}`)) problems.push(`${file.path}: ${squad}`);
      }
    }
    assert.ok(checked > 2000, `many squads checked (${checked})`);
    assert.deepEqual(problems, []);
  });

  it("asks wait_fall only for a named member", () => {
    const problems = files.flatMap((file) => file.blocks.flatMap((b) => b.lines.filter((l) => /^wait_fall\((?![^)]*__|round_boss\()/.test(l)).map((l) => `${file.path} ${b.name}: ${l}`)));
    assert.deepEqual(problems, []);
  });

  it("never waits without an end on a squad that refills", () => {
    const refills = /sq_\w*(?:infinite|respawn|endless|refill)/;
    const problems = [];
    for (const file of files) for (const [block, text] of waitReads(file)) if (refills.test(text)) problems.push(`${file.path} ${block}: ${text}`);
    assert.deepEqual(problems, []);
  });

  it("never asks a transport to fall", () => {
    const transport = "\\w*(?<![a-z])(?:cloud|dropship|skiff|tombship|tomb_ship|harvester|phantom)\\d*";
    const direct = new RegExp(`(?:wait_fall|wait_squad)\\([^)]*${transport}(?:\\)|,)|${transport}\\.(?:alive_count|is_alive)\\(\\)`);
    const problems = [];
    for (const file of files) {
      for (const b of file.blocks) for (const line of b.lines) if (/^wait_(?:fall|squad)\(/.test(line) && direct.test(line)) problems.push(`${file.path} ${b.name}: ${line}`);
      for (const [block, text] of waitReads(file)) if (direct.test(text)) problems.push(`${file.path} ${block}: ${text}`);
    }
    assert.deepEqual(problems, []);
  });
});

describe("a door a step opens stands shut before it", () => {
  const DOOR = /^(\w+(?:\[\w+\])?)\.create\(\)$/; // whatever its name: what is made and then ordered open is a door
  const SLEEP = /\bsleep(?:_until(?:_timeout)?)?\(/;
  // the players being ready is the start of the first phase, not a step of it
  const waits = (line) => SLEEP.test(line) && !line.includes("all_players_are_ready");

  // made and then moved to 1, but no door: a device that unfolds into view, and one block that rises
  // (King's Fall: the ferry that comes to its dock)
  const NOT_DOORS = /ghost_cage|holo_control|terminal_cage|console_scan|spec_ops|sigil|chalice|^o_block$|^no_canal_cutter_/;
  // King's Fall only: the light the Warpriest stands in, a barrier that rises
  const NOT_DOORS_IN = { raid_epiphany: /^(?:boss_spawner_object|barrier)$/ };

  // made and opened together at the step: the recording has these first at 1, so none of them stood shut before
  const FIRST_AT_1 = new Set(["cosmo_portal_2:o_device_control_invisible", "mars_portal_3_com01:d_door_hypogeum",
    "mars_portal_3_com01:d_door_lowergarden", "mission_topknot:shard_terminal_a"]);

  it("is not made one line before it is ordered open, after a wait", () => {
    const worlds = Map.groupBy(files, (f) => f.world);
    // whether some way into this block waits first: a line before a call of it, in this world
    const lateCall = (file, name, seen = new Set()) => worlds.get(file.world).some((other) => other.blocks.some((b) => {
      let waited = false;
      return b.lines.some((line) => {
        const here = other === file && (calls(line, name) || new RegExp(`\\b${name}\\.(?:wake|restart)\\(`).test(line));
        if (here || line.includes(`${file.stem}.${name}(`)) {
          const key = `${other.path}:${b.name}`;
          if (waited) return true;
          if (!seen.has(key) && seen.add(key) && lateCall(other, b.name, seen)) return true;
        }
        waited ||= waits(line);
        return false;
      });
    }));
    const problems = [];
    for (const file of files) for (const b of file.blocks) {
      let waited = false;
      const lines = b.lines.filter(Boolean);
      lines.forEach((line, i) => {
        const door = DOOR.exec(line)?.[1];
        const opens = door && lines.slice(i + 1, i + 4).some((l) => l.startsWith(`${door}.set_device_position(1`) || l.startsWith(`${door}.open(`));
        // a wait of this block (the players-ready one too: the door is in the world by then), or of a caller of it
        if (opens && !NOT_DOORS.test(door) && !NOT_DOORS_IN[file.world]?.test(door) && !FIRST_AT_1.has(`${file.world}:${door}`) && (waited || lateCall(file, b.name))) problems.push(`${file.path} ${b.name}: ${door}`);
        waited ||= SLEEP.test(line);
      });
    }
    assert.deepEqual(problems, []);
  });
});
