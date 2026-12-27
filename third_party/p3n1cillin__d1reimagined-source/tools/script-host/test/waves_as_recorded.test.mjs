// A group arrives when the original sent it (tools/strike-gen/waves.tsv). This walks the shipped scripts: every followed row's later group is
// placed after the last member of the earlier one with nothing between but placements and the row's own limit, a full kill wait on the whole
// earlier group still follows, the block has no more squads standing at once than the row allows, and every limit the step wrote belongs to a
// followed row. A row the scripts do not follow names one of the reasons below. Offline: it reads script text only and says nothing about how a
// fight plays in game.

import assert from "node:assert/strict";
import { cpSync, mkdtempSync, readFileSync, readdirSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, resolve, dirname } from "node:path";
import { describe, it } from "node:test";
import { fileURLToPath } from "node:url";
import { applyRows, applyWaves, locate, mostStanding, parse, rows, scriptDir, spacing } from "../tools/strike-gen/waves.mjs";

const SCRIPTS = resolve(dirname(fileURLToPath(import.meta.url)), "../../../ps4/scripts/56578");

// Why a row is not followed.
const LEFT = new Set([
  "a boss or the last fight", // never moved
  "a trigger stands between", // a placement never crosses a trigger or area wait
  "a step between the two groups", // a named major's fall, an objective, a door, dialogue, a flag or another wait
  "the earlier group is waited on elsewhere", // by another thread or block
  "the earlier group is not placed at once",
  "placed by the script's own helper, loop or branch",
  "placed more than once",
  "our script has no trigger between them",
  "its own wait stands between",
  "part of an array placed by one loop",
  "no wait instance to count what is left",
  "the group's wait already has another limit",
  "more at once than any recording shows",
  "no full wait on the whole earlier group",
  "our script already places it with the earlier group", // without the row's limit
  "chain: not recorded standing together with a group before it",
  "Prison of Elders: a round's waves follow its lines",
  "arena: the recording is of another level",
  "arena: a squad is used in an earlier round, its recorded birth is that one",
  "raid scripts changed on another branch", // moon_raid_1, raid_promise
  "the recording does not show the group's arrival", // no time to follow
  "the recording shows another order or time than together",
]);

const read = (file) => readFileSync(file, "utf8").replace(/\r\n/g, "\n");
const all = rows();
const followed = all.filter((r) => !r.left);
const places = (items, squad) => items.some((it) => it.kind === "place" && it.squads.includes(squad));
// each followed row with the block that places its later group
const cache = new Map();
const parsed = (file) => cache.get(file) ?? cache.set(file, parse(read(file))).get(file);
const placed = followed.map((r) => {
  const file = join(scriptDir(SCRIPTS, r.world, r.script), r.script);
  const found = parsed(file).blocks.filter((b) => (b.items ?? []).some((it) => it.kind === "place" && it.squads.includes(r.later)));
  return { r, name: `${r.world}/${r.script} ${r.later}`, items: found.length === 1 ? found[0].items : null };
});

describe("waves arrive when the original sent them", () => {
  it("every row that is not followed names a listed reason", () => {
    assert.deepEqual([...new Set(all.filter((r) => r.left && !LEFT.has(r.left)).map((r) => r.left))], []);
    assert.ok(followed.length >= 100, `${followed.length} rows followed`);
  });

  it("every followed row stands in its script: its order, its limit and a full wait on the earlier group", () => {
    const bad = placed.flatMap(({ r, name, items }) => {
      const at = items ? locate(items, r) : { why: "not placed by one block" };
      return at.done ? [] : [`${name}: ${at.why ?? "the full kill wait still stands in front of it"}`];
    });
    assert.deepEqual(bad, []);
  });

  it("no followed block has more squads standing at once than its rows allow", () => {
    const bad = placed.filter(({ r, items }) => items && !(mostStanding(items) <= r.most)).map(({ r, name, items }) => `${name}: ${mostStanding(items)} > ${r.most}`);
    assert.deepEqual(bad, []);
  });

  it("every limit the step wrote belongs to a followed row", () => {
    const bad = [];
    for (const f of readdirSync(SCRIPTS, { recursive: true }).map(String).filter((f) => f.endsWith(".es"))) {
      for (const b of parsed(join(SCRIPTS, f)).blocks) {
        // limits on the same group count up: each step must end on the seconds of a row
        const waited = new Map();
        for (const it of b.items ?? []) {
          if (it.kind !== "eased") continue;
          const id = `${it.how} ${it.squads.join()}`;
          waited.set(id, (waited.get(id) ?? 0) + (it.seconds ?? 0));
          const owned = placed.some(({ r, items }) => items === b.items && r.how === it.how && r.earlier.every((s) => it.squads.includes(s))
            && (it.how !== "time" || r.seconds === waited.get(id)));
          if (!owned) bad.push(`${f}: ${id} ${waited.get(id)}`);
        }
      }
    }
    assert.deepEqual(bad, []);
  });

  it("every limit on a group is followed by the full wait on it", () => {
    const bad = [];
    for (const f of readdirSync(SCRIPTS, { recursive: true }).map(String).filter((f) => f.endsWith(".es"))) {
      for (const b of parse(read(join(SCRIPTS, f))).blocks) {
        (b.items ?? []).forEach((it, i) => {
          if (it.kind === "eased" && !it.squads.every((s) => b.items.slice(i + 1).some((w) => w.kind === "wait" && w.squads.includes(s)))) bad.push(`${f} ${b.head.at(-1)}`);
        });
      }
    }
    assert.deepEqual(bad, []);
  });

  it("every squad helper a script calls is one it defines", () => {
    const bad = [];
    for (const f of readdirSync(SCRIPTS, { recursive: true }).map(String).filter((f) => f.endsWith(".es"))) {
      const text = read(join(SCRIPTS, f));
      for (const helper of ["place_group", "place_squads", "group_dead", "squads_dead", "squads_low", "squad_gone", "fight"]) {
        if (new RegExp(`^ .*(?<![\\w.])${helper}\\(`, "m").test(text) && !new RegExp(`^def ${helper}\\(`, "m").test(text)) bad.push(`${f}: ${helper}`);
      }
    }
    assert.deepEqual(bad, []);
  });

  it("a placement written squad by squad moves with its task", () => {
    const text = `def place_group(squads):
    pass

script sc_fight():
    place_group([sq_a])
    sleep_until(group_dead([sq_a]))
    arm_squad(sq_b)
    sq_b.set_task("0x1")
    sq_b.place()
    sleep_until(group_dead([sq_b]))`;
    const out = applyRows(text, [{ later: "sq_b", earlier: ["sq_a"], how: "together", seconds: 0, left: "" }]).text;
    assert.ok(out.includes(`    place_group([sq_a])
    arm_squad(sq_b)
    sq_b.set_task("0x1")
    sq_b.place()
    sleep_until(group_dead([sq_a]))`), out);
  });

  it("a placement crosses kill waits in a row on the earlier group only", () => {
    const text = (second) => `def place_group(squads):
    pass

script sc_fight():
    place_group([sq_a])
    place_group([sq_b])
    sleep_until(group_dead([sq_a]))
    sleep_until(group_dead([${second}]))
    place_group([sq_c])
    sleep_until(group_dead([sq_c]))`;
    const row = [{ later: "sq_c", earlier: ["sq_a", "sq_b"], how: "together", seconds: 0, left: "" }];
    const out = applyRows(text("sq_b"), row).text;
    assert.ok(out.includes("    place_group([sq_c])\n    sleep_until(group_dead([sq_a]))"), out);
    // a wait on another group is a step: nothing moves
    assert.equal(applyRows(text("sq_other"), row).text, text("sq_other"));
  });

  it("a row recorded arriving one after the other has that spacing in front of it", () => {
    const bad = placed.filter(({ r, items }) => r.how === "together" && r.seconds && items).flatMap(({ r, name, items }) => {
      const p = items.findIndex((it) => it.kind === "place" && it.squads.includes(r.later));
      const n = spacing(items, r.earlier, p);
      return n >= r.seconds ? [] : [`${name}: ${n} s of ${r.seconds}`];
    });
    assert.deepEqual(bad, []);
  });

  it("every spacing the step wrote belongs to a followed row", () => {
    const bad = [];
    for (const f of readdirSync(SCRIPTS, { recursive: true }).map(String).filter((f) => f.endsWith(".es"))) {
      for (const b of parsed(join(SCRIPTS, f)).blocks) {
        (b.items ?? []).forEach((it, i) => {
          if (it.gap && !placed.some(({ r, items }) => items === b.items && r.how === "together" && r.seconds >= it.gap && items.slice(i).some((x) => x.kind === "place" && x.squads.includes(r.later)))) bad.push(`${f}: ${it.gap}`);
        });
      }
    }
    assert.deepEqual(bad, []);
  });

  it("the Kraken swarm arrives one by one: the dialogue waiting on its 13th squad comes about 12 s in", () => {
    const { items } = placed.find(({ r }) => r.world === "mission_destroyer" && r.later === "swarm_s13_squad");
    const at = (squad) => items.findIndex((it) => it.kind === "place" && it.squads.includes(squad));
    const between = items.slice(at("swarm_s01_squad"), at("swarm_s13_squad"));
    const sum = between.reduce((n, it) => n + (it.gap ?? 0), 0);
    assert.ok(sum >= 10 && sum <= 12, `${sum} s`);
    assert.ok(!between.some((it) => it.kind === "wait"));
  });

  it("applying the rows again changes nothing", () => {
    const copy = mkdtempSync(join(tmpdir(), "waves-"));
    try {
      cpSync(SCRIPTS, copy, { recursive: true });
      const why = applyWaves(copy, all);
      assert.deepEqual([...why].filter(([, w]) => w).map(([r, w]) => `${r.world} ${r.later}: ${w}`), []);
      const changed = readdirSync(SCRIPTS, { recursive: true }).map(String)
        .filter((f) => /\.(es|esu|esp)$/.test(f) && read(join(SCRIPTS, f)) !== read(join(copy, f)));
      assert.deepEqual(changed, []);
    } finally {
      rmSync(copy, { recursive: true, force: true });
    }
  });
});
