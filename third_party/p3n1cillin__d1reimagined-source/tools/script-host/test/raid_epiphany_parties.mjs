// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// What a made-up party of six does in King's Fall, as plain functions of the made-up client's world (raid_client.mjs). Each maker
// returns a function to call once a tick. How long things take is made up.

// kps enemies a second fall, whichever `pick` allows.
const shoot = (w, kps, pick) => {
  w.acc = (w.acc ?? 0) + kps / 10;
  while (w.acc >= 1) { w.acc -= 1; const all = w.alive(pick ?? (() => true)); if (all.length) w.kill(all[Math.floor(w.random() * all.length)]); }
};

// The Hall of Souls: two fetch the Relics (`pick` seconds until one has it, `walk` seconds back to the statue, where the first waits for the other), the
// others shoot, and a barrier falls `shot` seconds after it rose. alone=1: nobody waits. drop=n: the n-th Relic taken is lost once on the way. late=n: at the n-th statue the second Relic is left lying the
// first time, so its time runs out. After the Portal opens they go through one by one and one of them opens the chest.
export const hall = ({ kps = 1.2, pick = 12, walk = 18, shot = 3, drop = 0, late = 0, alone = 0, stats = {} } = {}) => {
  const fetch = new Map(); let took = 0, tooLate = false, open;
  Object.assign(stats, { lost: 0, order: [], placed: 0 });
  return (w) => {
    if (w.phase !== "ring_of_blood_phase" && !(open && w.now - open <= 90)) return;       // (the chest is opened a moment later, when the ships' part has begun)
    w.gone = /key_object/;
    for (const o of w.objects.values()) if (/_barriers?(\[\d\])?$/.test(o.row?.name ?? "") && o.present && o.alive && w.now - o.madeAt >= shot * 10) w.destroy(o.row.name);
    shoot(w, kps, (n) => !/visage/.test(n));
    for (const o of w.objects.values()) {
      const at = /^epiphany_statue_lock\[(\d)\]\.key_object\[(\d)\]$/.exec(o.row?.name ?? "");
      if (!at) continue;
      const key = o.row.name, statue = Number(at[1]);
      if (!o.present || !o.alive) { fetch.delete(key); continue; }
      const busy = new Set([...fetch.values()].map((f) => f.who));
      if (!fetch.has(key)) {
        const lies = statue + 1 === late && !tooLate && [...fetch.keys()].length > 0;
        const who = ["b", "c"].find((p) => !busy.has(p));
        if (who && !lies) fetch.set(key, { who, at: w.now, spot: Number(at[2]) });
        continue;
      }
      const f = fetch.get(key), t = (w.now - f.at) / 10;
      if (!f.has && t >= pick + (f.who === "c" ? 3 : 0)) { f.has = w.now; f.n = took += 1; w.hold(key, true, f.who); continue; }
      if (!f.has) continue;
      const back = (w.now - f.has) / 10;
      if (drop && f.n === drop && back >= walk / 2 && !stats.lost) { stats.lost += 1; w.hold(key, false); fetch.delete(key); continue; }
      const shut = statue > 0 && ["start", "end"].some((n) => w.up(`o_hallway_${n}_barriers[${f.spot % 2}]`));
      if (back >= walk && !shut) f.there = true;
      const ready = alone || [...fetch.values()].filter((x) => x.there || x.used).length === 2 || (statue + 1 === late && !tooLate);
      if (f.there && ready && !f.used) {
        f.used = [0, 1].some((n) => w.use(`epiphany_statue_lock[${statue}].interact_object[${n}]`, f.who));
        if (f.used) { stats.placed += 1; if (stats.placed % 2 === 0) stats.order.push(statue); }
      }
    }
    if (late && !tooLate && w.said?.includes("04e113cd")) tooLate = true;
    if (w.up("teleporter_source")) {
      open ??= w.now; const t = w.now - open;
      if (t === 60) w.monitor("ring_of_blood_phase.pm_rob_complete", 6, true);
      if (t === 70) w.area(112);
      if (t === 80) w.area(16);
      if (t === 90) w.use("chest_reward.o_chest", "d");
    }
  };
};

// The Hive ships: the party boards the ship at the dock `board` seconds after it can, `late` of them only the next one. `ride` seconds
// after a ship left whoever was aboard is on the deck in the middle (halfway at `half`). Two hold the front plates, the others take the
// ferry and hold the two behind the gate, and the first two follow. slip=1: somebody steps off a plate for a moment.
export const ships = ({ kps = 1.5, board = 3, late = 0, ride = 181, half = 56, plates = 20, slip = 0, stats = {} } = {}) => {
  const at = { dock: 6, way: [], deck: 0, over: 0 }; let docked, sailed, middle, gate, ferry, back, second;
  Object.assign(stats, { rides: 0, shut: 0, ferries: 0 });
  const P = "pm_canal_cutter_";
  return (w) => {
    if (w.phase !== "platforming_phase" || w.over) return;
    shoot(w, kps, (n) => !/far_acolytes|shrieker/.test(n) || at.over > 0);
    const s = (since) => (w.now - since) / 10, dock = w.up("no_canal_cutter_start");
    // the first dock
    if (dock && !dock.dev && at.dock) {
      if (docked?.o !== dock.incarnation) docked = { at: w.now, o: dock.incarnation };
      if (s(docked.at) === board) w.monitor(`${P}start`, stats.rides === 0 ? 6 - late : at.dock);
    } else if (dock?.dev && docked && sailed !== docked.o) {
      sailed = docked.o; const n = stats.rides === 0 ? 6 - late : at.dock;
      at.dock -= n; at.way.push({ n, at: w.now }); stats.rides += 1; w.monitor(`${P}start`, 0);
    }
    const mid = at.way.filter((g) => s(g.at) >= half && s(g.at) < half + 4).reduce((n, g) => n + g.n, 0);
    if (mid !== (at.mid ?? 0)) w.monitor(`${P}start_checkpoint`, at.mid = mid);
    for (const g of at.way.filter((x) => s(x.at) >= ride)) { at.deck += g.n; at.way.splice(at.way.indexOf(g), 1); }
    if (!at.deck) return;
    if (!middle) { middle = w.now; for (const t of ["pt_retreat", "pt_gate_control"]) w.trigger(t); }
    if (s(middle) === 7) w.trigger("pt_canal_b_left_spawns");
    if (s(middle) === plates) w.monitor("pm_door_plate_front_right", 1);
    if (s(middle) === plates + 10) { w.monitor("pm_door_plate_front_left", 1); gate = w.now; }
    if (!gate) return;
    if (slip && s(gate) === 5) w.monitor("pm_door_plate_front_left", 0);
    if (slip && s(gate) === 8) w.monitor("pm_door_plate_front_left", 1);
    // the ferry
    const boat = ["a", "b"].map((x) => w.up(`no_canal_cutter_start_b_${x}`)).find((o) => o && !o.dev), gone = ["a", "b"].some((x) => w.up(`no_canal_cutter_start_b_${x}`)?.dev);
    if (!ferry && s(gate) >= 15 && boat && at.deck + at.over === 6) { ferry = { on: w.now }; w.monitor(`${P}start_b`, at.deck - 2); }
    if (ferry && !ferry.off && gone) { ferry.off = w.now; w.monitor(`${P}start_b`, 0); stats.ferries += 1; }
    if (ferry?.off && !back && s(ferry.off) >= 43) { back = w.now; at.over += at.deck - 2; at.deck = 2; }
    if (back && s(back) === 5) w.monitor("pm_door_plate_back_left", 1);
    if (back && s(back) === 8) w.monitor("pm_door_plate_back_right", 1);
    if (back && s(back) === 10) for (const x of ["left", "right"]) w.monitor(`pm_door_plate_front_${x}`, 0);
    if (back && !second && s(back) >= 20 && boat) { second = { on: w.now }; w.monitor(`${P}start_b`, 2); }
    if (second && !second.off && gone) { second.off = w.now; w.monitor(`${P}start_b`, 0); stats.ferries += 1; }
    if (second?.off && s(second.off) === 43) for (const x of ["left", "right"]) w.monitor(`pm_door_plate_back_${x}`, 0);
    if (second?.off && s(second.off) === 60) { w.monitor("pm_encounter_complete", 1); w.area(64); w.over = true; }
  };
};

// The Annihilator Totems: three a side. The first of them passes the orb, stands at the Totem while the Brand lasts, hands it to the next one
// and goes to the plate in the middle, where he gives back what he has, a stack every second and a half. What the Brand does the made-up
// client plays here. lose=n: the n-th Brand on the dark side ends with its bearer dead and nobody to take it. alone=S: nobody goes to the
// dark Totem before S seconds, in the first `tries` attempts. nameless=1: the client does not say who gives a stack back.
const BRAND = { light: { spent: 0x79695732, passes: 0xf2b08f14 }, dark: { spent: 0x5d397e4a, passes: 0xce842ff6 } };
export const totems = ({ kps = 2, brand = 30.3, run = 6, back = 13, lose = 0, alone = 0, tries = 1, nameless = 0, stats = {} } = {}) => {
  const side = {
    dark: { count: 0, players: ["d", "e", "f"] },
    light: { count: 0, players: ["a", "b", "c"] },
  };
  const owe = []; let began, door;
  Object.assign(stats, { brands: 0, given: 0, lost: 0 });
  const say = (w, name_hash, key) => w.queue.push({ type: "incident", name_hash, ...(key ? { key } : {}) });
  return (w) => {
    if (w.phase !== "control_phase") return;
    began ??= w.now; const s = (since) => (w.now - since) / 10, inside = (name, n, all) => { if (w.told?.[name] !== n) { (w.told ??= {})[name] = n; w.monitor(`control_phase.${name}`, n, all); } };
    if (w.wiped !== (stats.wiped ?? 0)) { stats.wiped = w.wiped; began = w.now; door = undefined; owe.length = 0; w.told = {}; for (const x of Object.values(side)) { x.at = x.who = x.passed = undefined; x.count = 0; } }
    if (w.dead) return;
    if (s(began) === 15) inside("pm_door_to_control", 6, true);
    if (s(began) === 22) { inside("pm_quarantine_control", 6, true); door = w.now; }
    if (!door || !w.said?.some((x) => x.startsWith("2bc9486e"))) return;
    for (const h of w.hopOns.values()) if (/crystal_(dark|light)\.ho_wipe$/.test(h.row?.name ?? "") && h.state?.players) { stats.fired = (stats.fired ?? 0) + 1; w.dead = true; h.state = {}; return; }
    shoot(w, kps);
    for (const [name, x] of Object.entries(side)) {
      const T = BRAND[name], h = [...w.hopOns.values()].find((o) => o.row?.name === `ho_aura_${name}_applier_stacks`);
      const named = h?.state?.once && h.state.filter && h.state !== x.applied && w.filters.get(`${h.state.filter.bundle >>> 0}:${h.state.filter.typeIndex}`)?.find((p) => p.kind === "player");
      const given = named ? named.item?.player : undefined; if (given) x.applied = h.state;
      if (!x.who && w.up(`no_${name}_sphere`)) { x.passed ??= w.now; if (s(x.passed) === 2) say(w, T.passes, x.players[x.count % 3]); }
      if (!x.who && given) { x.who = given; x.at = w.now; x.count += 1; x.kept = false; x.passed = undefined; stats.brands += 1; w.monitor(`pm_aura_${name}_check`, 1); }
      const there = x.who && (s(x.at) >= run || x.kept) && !(name === "dark" && alone && w.wiped < tries && s(door) < alone);
      inside(`epiphany_control_crystal_${name}.pm_sentinel`, there ? 1 : 0);
      if (!x.who || s(x.at) < brand) continue;
      if (name === "dark" && x.count === lose) { x.who = undefined; x.kept = false; stats.lost += 1; w.monitor(`pm_aura_${name}_check`, 0); continue; }
      say(w, T.spent, x.who); owe.push({ at: w.now + back * 10, left: 10, who: x.who });
      x.who = x.players[x.count % 3]; x.at = w.now; x.count += 1; x.kept = true; stats.brands += 1;
    }
    let on = 0;
    for (const o of owe) {
      if (w.now < o.at || !o.left) continue;
      on += 1;
      if ((w.now - o.at) % 15 === 0) { o.left -= 1; stats.given += 1; say(w, 0xb95ef822, nameless ? undefined : o.who); }
    }
    inside("sigil.pm_sigil", on);
  };
};

// The Warpriest: three hold the plates to wake him, `read` seconds from plate to plate when the glyphs are read, and the bearer of the Brand
// kills one every `every` seconds. The Warpriest has `health` seconds under the Brand in him. leave=n: at the n-th sequence somebody goes from
// his plate too soon, and `clumsy` more times; wrong=n: somebody stands on a plate whose turn it is not; idle=n: the n-th bearer kills nobody and
// dies of it; open=n: at the n-th Oculus nobody is behind a pillar; nameless=1: the client does not say who stepped on a plate.
const RUNS = ["ho_drowned_in_blood", "ho_drowned_in_blood_4", "ho_drowned_in_blood_3", "ho_drowned_in_blood_2", "ho_drowned_in_blood_1"];
export const warpriest = ({ kps = 1.2, read = 5, every = 8, health = 95, leave = 0, clumsy = 0, wrong = 0, idle = 0, open = 0, nameless = 0, stats = {} } = {}) => {
  let began, held, at, brand, hurt, hidden, sequence, saw;
  const zero = () => { began = held = at = brand = hidden = saw = undefined; sequence = 0; hurt = 0; stats.eye = 0; };
  Object.assign(stats, { bearers: [], sequences: 0, broken: 0, oculus: 0, died: 0, pillars: [] }); zero();
  const plate = (n) => `monoliths[${n}].pt_glyph`;
  return (w) => {
    if (w.phase !== "knight_boss_phase") return;
    if (w.wiped !== (stats.wiped ?? 0)) { stats.wiped = w.wiped; zero(); w.down = new Set(); }
    if (w.dead) return;
    began ??= w.now; const down = (w.down ??= new Set()), up = () => w.players.filter((k) => !down.has(k)), s = (t) => (w.now - t) / 10;
    const effect = (name) => [...w.hopOns.values()].find((h) => h.row?.name === name)?.state;
    const everybody = (why) => { w.dead = true; stats.why = [...(stats.why ?? []), why]; for (const h of w.hopOns.values()) h.state = {}; };
    if ([0, 1, 2].some((n) => effect(`monoliths[${n}].ho_wipe`)?.players) || effect("ho_wipe")?.players) return everybody("rejected");
    if (s(began) >= 9) w.stands("pt_boss_arena", up().find((k) => k !== brand?.who) ?? "a");
    const dev = (name) => w.up(name)?.dev ?? 0, near = (x, ...y) => y.some((z) => Math.abs(x - z) < 0.02);
    shoot(w, kps, (n) => !/ultra|visage/.test(n) && !(brand && /backfill/.test(n)));
    // the plates that wake him
    if (!held && w.wiped === (stats.wiped ?? 0) && [0, 1, 2].every((n) => near(dev(`monoliths[${n}].o_glyph`), 0.3, 0.1)) && !w.up("boss_spawner_object")) {
      for (const n of [0, 1, 2]) if (s(began) >= 14 + n) w.monitor(`monoliths[${n}].pm_glyph`, 1);
    }
    if (!held && w.up("boss_spawner_object")) { held = w.now; for (const n of [0, 1, 2]) w.monitor(`monoliths[${n}].pm_glyph`, 0); }
    if (!held) return;
    // the glyphs
    const lit = [0, 1, 2].find((n) => near(dev(`monoliths[${n}].monolith.front_indicator_object`), 0.2, 0.7));
    if (lit !== undefined) {
      if (!at) { at = { on: [], since: w.now, lit, slips: 0 }; sequence += 1; stats.sequences += 1; }
      if (at.lit !== lit) { at.lit = lit; at.since = w.now; }
      if (wrong === sequence && !at.wronged && s(at.since) >= 1) { at.wronged = true; const other = [0, 1, 2].find((n) => n !== lit && !at.on.includes(n)); if (other !== undefined) w.stands(plate(other), "f"); }
      if (s(at.since) >= read && !at.on.includes(lit)) {
        at.on.push(lit); w.monitor(`monoliths[${lit}].pm_glyph`, 1);
        w.stands(plate(lit), nameless ? undefined : up()[at.on.length - 1]);
        if (leave === sequence && at.slips <= clumsy && at.on.length === 2) { at.slips += 1; at.go = w.now + 10; }
      }
    }
    if (at?.go === w.now) w.monitor(`monoliths[${at.on[0]}].pm_glyph`, 0);
    const broken = (w.said ?? []).filter((x) => x.startsWith("be1d23f8")).length;
    if (broken !== (stats.broken ?? 0)) { stats.broken = broken; if (at) { at.on = []; at.go = undefined; at.since = w.now + 40; for (const n of [0, 1, 2]) w.monitor(`monoliths[${n}].pm_glyph`, 0); } }
    // the Brand
    for (const [n, name] of RUNS.entries()) {
      const e = effect(name), filter = e?.filter && w.filters.get(`${e.filter.bundle >>> 0}:${e.filter.typeIndex}`);
      const who = filter?.find((p) => p.kind === "player")?.item?.player;
      const there = e?.volume ? "?" : who;
      if (!there || e === saw) continue;
      saw = e; brand = { who: there, since: w.now, left: 5 - n, kills: 0 }; stats.bearers.push(there); w.monitor("pm_boss_arena", 1);
      if (at) { at = undefined; for (const k of [0, 1, 2]) w.monitor(`monoliths[${k}].pm_glyph`, 0); }
    }
    if (brand) {
      hurt += 0.1;
      if (hurt >= health) { w.kill("sq_ultra_knight"); brand = undefined; return; }
      const lazy = stats.bearers.length === idle;
      if (!lazy && s(brand.since) >= every && w.alive((n) => /backfill/.test(n)).length) { w.kill(w.alive((n) => /backfill/.test(n))[0]); brand.since = w.now; brand.left -= 1; if (!brand.left) { brand = undefined; w.monitor("pm_boss_arena", 0); } }
      else if (s(brand.since) >= 10) { const who = brand.who; brand = undefined; w.monitor("pm_boss_arena", 0); w.dying = { who, at: w.now + 12 }; }
    }
    if (w.dying?.at === w.now) { w.dies(w.dying.who); down.add(w.dying.who); stats.died += 1; w.dying = undefined; }
    // the Oculus
    if (w.up("o_alpha_strike") && !hidden) {
      hidden = w.now; stats.oculus += 1; stats.eye += 1; brand = undefined; w.monitor("pm_boss_arena", 0);
      const stand = [0, 1, 2].filter((n) => w.up(`monoliths[${n}].monolith.monolith_object`) && !near(dev(`monoliths[${n}].monolith.monolith_object`), 1));
      hidden = { at: w.now, behind: open === stats.oculus ? undefined : stand[Math.floor(w.random() * stand.length)] };
      if (hidden.behind !== undefined) { w.monitor(`monoliths[${hidden.behind}].pm_monolith_shatter[0]`, up().length); stats.pillars.push(hidden.behind); }
    }
    if (hidden && effect("ho_alpha_strike")?.filter && hidden.behind === undefined) return everybody("the Oculus");
    if (hidden && !w.up("o_alpha_strike") && s(hidden.at) >= 14) { if (hidden.behind !== undefined) w.monitor(`monoliths[${hidden.behind}].pm_monolith_shatter[0]`, 0); hidden = undefined; }
  };
};

// Golgoroth's maze: nobody to fight; they are at its end `walk` seconds later, one after the other. chest: the seconds at which each of the four plates is stepped
// on, by number, before that ("0:5,1:12").
export const maze = ({ walk = 60, chest = "", stats = {} } = {}) => {
  const steps = chest ? String(chest).split(",").map((x) => x.split(":").map(Number)) : []; let began;
  return (w) => {
    if (w.phase !== "chamber_phase") return;
    began ??= w.now; const t = (w.now - began) / 10;
    if (t >= 3) w.area(32);
    for (const [n, at] of steps) { if (t >= at && t < at + 2) w.monitor(`chamber_phase.pm_plate[${n}]`, 1); else if (t >= at + 2) w.monitor(`chamber_phase.pm_plate[${n}]`, 0); }
    const there = Math.min(w.players.length, Math.max(0, Math.floor((t - walk) / 1.5) + 1));
    w.monitor("chamber_phase.pm_chamber_end", there, there === w.players.length); stats.maze = t;
  };
};

// Golgoroth: `first` seconds after the sack over him hangs it is shot; `ready` seconds after the other sacks hang one of them is, and a moment later his back: the
// next of the party has his Gaze. Hurt, he loses 1/`health` of his life a second. chain=n: n more take the Gaze over, each `swap` seconds after the last.
// nameless=1: the client says only that it came to that, not who it was. slow=1: nobody shoots him until the enrage_timer is up. dry=1: no shot reaches a sack.
export const golgoroth = ({ kps = 1.5, first = 8, ready = 14, health = 34, chain = 0, swap = 17, nameless = 0, slow = 0, dry = 0, stats = {} } = {}) => {
  const RAGE = 0x8691556e, BACK = 0x1cc2e75a; let hangs, hurt, looks, took, turn, last;
  const zero = () => { hangs = looks = undefined; hurt = turn = 0; took = 0; last = 1; };
  Object.assign(stats, { gazes: [], pools: 0, looks: 0 }); zero();
  return (w) => {
    if (w.phase !== "ogre_boss_phase") return;
    if (w.wiped !== (stats.wiped ?? 0)) { stats.wiped = w.wiped; zero(); }
    if (w.dead) return;
    const effect = (name) => [...w.hopOns.values()].find((h) => h.row?.name === name)?.state, s = (t) => (w.now - t) / 10;
    if (effect("ho_wipe")?.players) { w.dead = true; stats.why = [...(stats.why ?? []), "the end of the timer"]; for (const h of w.hopOns.values()) h.state = {}; return; }
    shoot(w, kps, (n) => !/ultra|visage/.test(n));
    const sack = w.up("boss_pool.o_poison_sack");
    if (sack && !dry && s(sack.madeAt) >= first) w.destroy("boss_pool.o_poison_sack");
    const boss = w.alive((n) => n === "sq_ultra_ogre").length > 0;
    if (!boss || slow) return;
    const sacks = [0, 1, 2, 3, 4, 5].filter((n) => w.up(`hardmode_pool[${n}].o_poison_sack`));
    if (!sacks.length) hangs = undefined; else hangs ??= w.now;
    const shield = effect("ho_invincibility")?.filter && !effect("ho_invincibility")?.players;
    if (!looks && hangs !== undefined && s(hangs) >= ready && !shield) {
      if (!dry) w.destroy(`hardmode_pool[${sacks[Math.floor(w.random() * sacks.length)]}].o_poison_sack`);
      stats.pools += 1; looks = { at: w.now + 13, left: chain };
    }
    if (looks && w.now === looks.at) {
      const who = w.players[turn++ % w.players.length]; stats.gazes.push(who); looks.on = w.now;
      if (!nameless) w.tells(RAGE, who); w.plays("sq_ultra_ogre__boss", BACK);
      if (looks.left) { looks.left -= 1; looks.at = w.now + swap * 10; }
    }
    if (looks?.on) {
      const held = effect("ho_taunted"), filter = held?.filter && w.filters.get(`${held.filter.bundle >>> 0}:${held.filter.typeIndex}`);
      const on = filter?.some((p) => p.kind === "player" || p.kind === "allPlayers");
      if (on && !stats.lies?.has(looks.on) && [0, 1, 2, 3, 4, 5].some((n) => w.up(`hardmode_pool[${n}].o_ultra_ogre_poison`))) (stats.lies ??= new Set()).add(looks.on);
      if (on) { hurt += 0.1; took = w.now; } else if (took && s(looks.on) > 5) { looks = undefined; stats.looks += 1; took = 0; }
    }
    const left = Math.max(0, 1 - hurt / health);
    if (Math.floor(left * 50) !== Math.floor(last * 50)) { last = left; w.health("sq_ultra_ogre__boss", left); }
    if (left <= 0) w.kill("sq_ultra_ogre");
  };
};

// The Transept: they go by its triggers one after the other, `gap` seconds apart, stand on the first plate from `plate` to `plate` + 8, and are all on the other
// side `walk` seconds after the start.
export const transept = ({ walk = 70, gap = 4, plate = 20, stats = {} } = {}) => {
  const WAY = [["pt_lure[0]", 2], ["pt_lure[1]", 5], ["pt_start_ram_rod_a", 5], ["pt_start_ram_rod_b", 24], ["pt_start_ram_rod_d", 44], ["pt_start_notch_boss", 58], ["pt_lure[2]", 62]]; let began; const past = new Set();
  return (w) => {
    if (w.phase !== "traps_phase") return;
    began ??= w.now; const t = (w.now - began) / 10;
    if (t >= 1) w.area(144);
    w.players.forEach((key, k) => { for (const [name, at] of WAY) if (t >= at + k * gap && !past.has(`${name}/${k}`)) { past.add(`${name}/${k}`); w.trigger(name, key); } });
    w.monitor("pm_ziggurat_0", t >= plate && t < plate + 8 ? 1 : 0);
    const there = Math.min(w.players.length, Math.max(0, Math.floor((t - walk) / gap) + 1));
    w.monitor("traps_phase.pm_door_to_transition_complete", there, there === w.players.length); stats.over = t;
  };
};

// The platform field the Daughters and Oryx share. Three of them step on the plates after the one under the relic, the first at round.stood and the others `gap` seconds
// apart; the torn one takes an orb every `climb` seconds and then the relic (round.has). late, fall and off (true in the round they are for): he does not get to
// the relic; he dies on his way, and whoever is torn then goes on; the first plate is left once, and all of them step on theirs again.
const field = (w, P, round, torn, laid, { gap, climb, late, fall, off }) => {
  const s = (t) => (w.now - t) / 10, plate = (k) => `${P}ziggurat[${(round.r + k) % 4}].pm_sigil`;
  const on = (k) => w.now >= round.stood + (k - 1) * gap * 10 && !(round.left && w.now >= round.left + 10 * k);
  if (off && !round.again && round.orbs === 3) { round.again = true; round.stood = w.now + 20; round.orbs = 0; round.next = undefined; }
  for (const k of [1, 2, 3]) w.monitor(plate(k), on(k) ? 1 : 0);
  const orb = (i) => `${P}floating_platforms[${(round.r + 1 + Math.floor(i / 2)) % 4}].o_orb[${i}]`;
  if (torn && round.orbs < 6 && w.up(orb(round.orbs)) && !(late && round.orbs === 5)) {
    round.next ??= w.now + climb * 10;
    if (fall && !round.fell && round.orbs === 2) { round.fell = true; w.dies(torn); laid.push({ rises: torn, at: w.now + 150 }); }
    else if (w.now >= round.next) { w.tells(0x6f7cf072, torn); laid.push({ orb: orb(round.orbs), at: w.now + 38 }); round.orbs += 1; round.next = w.now + climb * 10; }
  }
  const relic = `${P}o_relic[${round.r}]`, there = w.up(relic);
  if (there && !there.held && s(there.madeAt) >= 2.6 && torn) { w.hold(relic, true, torn); round.has = { who: torn, at: w.now }; round.left = w.now + 20; }
};
const lie = (w, laid) => { for (const l of laid.filter((q) => q.at <= w.now)) { if (l.orb) w.destroy(l.orb); else w.rises(l.rises); } return laid.filter((l) => l.at > w.now); };
const named = (w, name) => (w.filters.get(w.row(33, name).key) ?? []).filter((p) => !p.remove).map((p) => p.item?.player ?? "somebody");

// The Daughters of Oryx: they gather in the room under them for `gather` seconds and go up. In a round three of those who are not torn step on the plates after the one
// under the relic, the first after `first` seconds and the others `gap` seconds apart; the torn one takes an orb every `climb` seconds, then the relic, and `steal`
// seconds later the aura of a Daughter, the one who does not sing if she has hers. Without it she loses 1/`health` of her life a second. When the song ends they live if one of
// them has an aura. late=n: in the n-th round he does not get to the relic. fall=n: in the n-th he dies on his way, and whoever is torn then goes on. off=n: in the n-th
// the first plate is left once, and all of them step on theirs again. nameless=1: the client does not say who took the aura. away=n: n of them never come to the
// door. leave=1: nobody opens the chest.
export const daughters = ({ kps = 1.2, gather = 8, first = 12, gap = 5, climb = 3, steal = 6, health = 22, late = 0, fall = 0, off = 0, nameless = 0, away = 0, leave = 0, stats = {} } = {}) => {
  const STOLEN = [0x048a3cc8, 0xbc2e6fd1], P = "scepter_platforms."; let came, inside, round, seen, hurt, laid, up, opened;
  const zero = () => { came = inside = round = opened = undefined; seen = new Set(); hurt = [0, 0]; laid = []; up = new Set(); };
  Object.assign(stats, { rounds: [], torn: [], stolen: [], songs: 0 }); zero();
  return (w) => {
    if (w.phase !== "scepter_phase") return;
    if (w.wiped !== (stats.wiped ?? 0)) { stats.wiped = w.wiped; zero(); }
    if (w.dead) return;
    const s = (t) => (w.now - t) / 10, all = w.players.length;
    const song = [0, 1].filter((x) => w.hopOns.get(w.row(24, `ho_twin_${"ab"[x]}_wipe`).key)?.state?.players);
    came ??= w.now;
    if (s(came) >= 1) { w.area(120); w.stands("scepter_phase.pt_quarantine_traps", w.players[0]); }
    if (!inside) {
      const n = Math.min(all - away, Math.floor((s(came) * all) / gather)); w.zone("scepter_phase.om_door_to_scepter_inside", n);
      if (n === all - away) inside = w.now;
    }
    if (inside && s(inside) >= 5) { w.zone("scepter_phase.om_door_to_scepter_inside", 0); w.monitor("scepter_phase.pm_door_to_scepter_complete", 1); }
    if (inside && s(inside) >= 7) w.stands("pt_encounter_start", w.players[0]);
    shoot(w, kps, (n) => !/twin/.test(n));
    // a round: where the relic will be
    for (let r = 0; r < 4; r++) {
      const place = w.up(`${P}o_receptacle[${r}]`), id = `${r}/${place?.incarnation}`;
      if (place && !seen.has(id)) { seen.add(id); stats.rounds.push(r); round = { r, at: w.now, orbs: 0, next: undefined, stood: w.now + first * 10 }; }
    }
    const torn = named(w, `${P}of_darkness_mode`)[0], n = stats.rounds.length;
    w.monitor(`${P}pm_darkness_mode`, torn ? 1 : 0);
    if (torn && round && round.torn !== torn) { round.torn = torn; stats.torn.push(torn); round.next = undefined; }
    if (round) {
      field(w, P, round, torn, laid, { gap, climb, late: late === n, fall: fall === n, off: off === n });
      if (round.has && s(round.has.at) >= steal) {
        const has = [0, 1].filter((x) => named(w, `of_twin_aura_${"ab"[x]}`).length && w.alive((q) => q === `sq_twin${x + 1}`).length);
        const sings = (x) => /14b2c8ed/.test(w.squads.get(w.row(1, `sq_twin${x + 1}`).key)?.temps ?? "");
        const x = has.find((q) => !sings(q)) ?? has[0];
        if (x !== undefined) { w.tells(STOLEN[x], nameless ? undefined : round.has.who); stats.stolen.push(x); }
        round.has = undefined;
      }
    }
    laid = lie(w, laid);
    for (const x of [0, 1]) if (inside && w.alive((q) => q === `sq_twin${x + 1}`).length && !named(w, `of_twin_aura_${"ab"[x]}`).length) { hurt[x] += 0.1; if (hurt[x] >= health) w.kill(`sq_twin${x + 1}`); }
    for (const x of song) if (!up.has(x)) {
      up.add(x); stats.songs += 1;
      if (!named(w, "of_player_aura_a").length && !named(w, "of_player_aura_b").length) { w.dead = true; stats.why = [...(stats.why ?? []), "the song"]; return; }
    }
    for (const x of [...up]) if (!song.includes(x)) up.delete(x);
    const chest = w.up("scepter_phase.chest_reward.o_chest");
    if (chest && s(chest.madeAt) >= 3 && !opened && !leave) opened = w.use("scepter_phase.chest_reward.o_chest");
  };
};

// Oryx, with everything his unit does by itself. Somebody goes to the lure after `gather` seconds. He is where he is sent `step` seconds later, and what he does lasts as long as in
// the run of the original; hurt(his chest) is what they take off it a second while it is open: at 0.8 he is stunned, and says so 3.5 seconds later. The first of them steps into the tear once
// his fist is up again; field() does the rest, and `steal` seconds after the relic he takes the Vessel's aura. An ogre dies `kills` seconds after it came and leaves a light, and of those
// that lie there `lights` are detonated in a round once he is stunned; each takes a sixteenth of his health when it bursts, `burst` seconds later. The Shade is dead `shade` seconds
// after the way in was open. weak=n: in the n-th round they do not hurt his chest. dark=n: in the n-th nobody detonates a light. late, fall, off: as with the Daughters. lost=hash: the report
// of that event of his never comes. stuck=1: the Shade never ends an order. unseen=n: the client says that the Shade has no unit the first n times he is
// placed; after=n: and every time after the n-th. mute=n: of his first n last calls no report comes. die=n: all of them die once the Shade has been placed n times. stats.visits: the
// orders the Shade had in each visit to the other world.
export const oryx = ({ kps = 1.2, gather = 6, step = 6.5, hurt = 0.045, kills = 7, steal = 6, lights = 4, burst = 8.5, shade = 30, gap = 4, climb = 3, late = 0, fall = 0, off = 0, weak = 0, dark = 0, nameless = 0, lost = 0, stuck = 0, unseen = 0, after = 0, mute = 0, die = 0, stats = {} } = {}) => {
  const P = "platforms.", HE = "oryx.sq_dead_king__dead_king", SHADE = "oryx.pocket_dimension.sq_oryx_incarnation__boss", A = 0x3cb3c477, B = 0x40038fa5, C = 0x131bacd4, D = 0x1b31d371;
  const F = 0xa5656860, G = 0x8f5dea89, K = 0x0ae22dda, LASTS = { 1: 4.2, 2: 11, 3: 10.6 };
  let came, round, seen, laid, was, plays, chest, health, ogres, lying, lit, inside, shadeAt, down, tears;
  const zero = () => { came = round = shadeAt = down = stats.inc = undefined; seen = new Set(); laid = []; was = {}; plays = []; chest = health = 1; ogres = new Map(); lying = 0; lit = []; inside = 0; tears = new Set(); };
  Object.assign(stats, { rounds: [], torn: [], stolen: 0, calls: 0, bursts: 0, rains: 0, domes: 0, taken: 0, orders: 0, visits: [], placed: 0, lastCalls: 0 }); zero();
  return (w) => {
    if (w.phase !== "oryx_boss_phase") return;
    if (w.wiped !== (stats.wiped ?? 0)) { stats.wiped = w.wiped; zero(); }
    if (w.dead) return;
    if (lost && !w.deaf) { const say = w.plays.bind(w); w.deaf = true; w.plays = (name, hash) => hash !== lost && say(name, hash); }
    const shadeNow = w.actors.get(w.row(2, SHADE).key);
    if (shadeNow?.placed && shadeNow.inc !== stats.inc) { stats.inc = shadeNow.inc; stats.placed += 1; }
    const unitless = (n) => n <= unseen || (after > 0 && n > after);                                  // (n: which placing of the Shade)
    if (unseen || after) w.late = unitless(stats.placed + 1) ? { [SHADE]: 1e9 } : {};
    if ((unseen || after) && !w.blind) { const say = w.report.bind(w), key = w.row(2, SHADE).key; w.blind = true; w.report = (row, m) => say(row, m.type === "actor_state" && row.key === key && unitless(stats.placed + (w.actors.get(key).inc === stats.inc ? 0 : 1)) ? { ...m, failed: true } : m); }
    if (die && !stats.died && stats.placed >= die) { stats.died = stats.rounds.length; w.dead = true; }
    const s = (t) => (w.now - t) / 10, n = stats.rounds.length, all = w.players.length;
    came ??= w.now;
    if (s(came) >= gather) w.stands("pt_start_encounter", w.players[0]);
    // what he does with what his channels say
    const he = w.actors.get(w.row(2, HE).key), ch = he?.channels ?? {}, soon = (t, f) => plays.push({ at: w.now + t * 10, f });
    if (he?.placed && !he.dead) {
      if (ch[F] !== was[F]) {
        plays = plays.filter((x) => x.keep);
        if (ch[F] === 0) soon(8.3, () => { w.plays(HE, A); w.plays(HE, C); }); else soon(was[F] === undefined ? 8 : was[F] === -1 ? 4.5 : step, () => w.plays(HE, A));
      }
      if (ch[G] !== was[G]) {
        plays = plays.filter((x) => x.keep); down = undefined;
        if (!ch[G] && was[G] !== undefined) soon(0.6, () => w.plays(HE, A));
        if (LASTS[ch[G]]) soon(LASTS[ch[G]], () => w.plays(HE, B));
        if (ch[G] === 2) stats.calls += 1;
        if (ch[G] === 4) stats.rains += 1;
        if (ch[G] === 5) { stats.domes += 1; soon(4.5, () => w.plays(HE, D)); }
        if (ch[G] === 6 && ++stats.lastCalls > mute) soon(3.3, () => w.plays(HE, C));
      }
      if (ch[K] === 1 && was[K] !== 1) soon(3.8, () => w.plays(HE, B));
      if (ch[G] === 2 && weak !== n && !down) {
        chest = Math.max(0, chest - hurt / 10);
        if (Math.floor(chest * 15) !== Math.floor((chest + hurt / 10) * 15)) w.shield(HE, Math.round(chest * 15) / 15);
        if (chest <= 0.8) { down = w.now; plays = plays.filter((x) => x.keep); soon(3.5, () => w.plays(HE, C)); if (dark !== n) lit.push({ from: w.now + 60, n: Math.min(lights, lying) }); }
      } else if (ch[G] !== 2 && chest < 1) { chest = 1; w.shield(HE, 1); }
      was = { ...ch };
    }
    for (const x of plays.filter((q) => q.at <= w.now)) x.f();
    plays = plays.filter((x) => x.at > w.now);
    // the ship is there after 18 seconds, and gone 11 after it was told to go
    const ship = w.actors.get(w.row(2, "sq_dropship__pilot").key);
    if (ship?.atoms) ship.len = ship.atoms.some((x) => x.atom === "snap_to") ? 18 : 11;
    // the ogres, the lights and what they do
    for (let i = 0; i < 4; i++) {
      const name = `sq_bomb_ogre[${i}]`, q = w.alive((x) => x === name)[0];
      if (!q) continue;
      const m = q.alive[0]; if (s(m.born) >= kills) { w.kill(name); lying += 1; }
    }
    shoot(w, kps, (x) => !/dead_king|incarnation|bomb_ogre|dropship|aura_knight/.test(x));
    for (const l of lit) if (l.n && w.now >= l.from) { l.n -= 1; l.from = w.now + 10; lying -= 1; w.tells(0xa5875f1f, w.players[1 + (l.n % (all - 1))]); plays.push({ keep: true, at: w.now + burst * 10, f: () => {
      health = Math.max(0, health - 1 / 16); stats.bursts += 1; w.tells(0x6fd17577); w.health(HE, health < 0.01 ? 0 : health); } }); }
    lit = lit.filter((l) => l.n);
    // a round: where the relic will be, and the tear on the plate after it
    for (let r = 0; r < 4; r++) {
      const place = w.up(`${P}o_receptacle[${r}]`), id = `${r}/${place?.incarnation}`;
      if (place && !seen.has(id)) { seen.add(id); stats.rounds.push(r); round = { r, at: w.now, orbs: 0, next: undefined, stood: w.now + 110 }; }
      const tear = w.up(`portal[${r}].o_darkness_object`), of = `${r}/${tear?.incarnation}`;
      if (tear && s(tear.madeAt) >= 4 && !tears.has(of)) { tears.add(of); w.tells(0x6dc1d54b, nameless ? undefined : w.players[0]); }
      if (tear && round?.fell && !round.next2) { round.next2 = true; w.tells(0x6dc1d54b, w.players[1]); }
    }
    const torn = named(w, `${P}of_darkness_mode`)[0];
    w.monitor(`${P}pm_darkness_mode`, torn ? 1 : 0);
    if (torn && round && round.torn !== torn) { round.torn = torn; stats.torn.push(torn); round.next = undefined; }
    if (round) {
      field(w, P, round, torn, laid, { gap, climb, late: late === n, fall: fall === n, off: off === n });
      if (round.has && s(round.has.at) >= steal && w.alive((x) => x === "sq_aura_knight").length) { w.tells(0x5ad851ca, nameless ? undefined : round.has.who); stats.stolen += 1; round.stolen = true; round.has = undefined; }
      if (round.stolen && w.alive((x) => x === "sq_aura_knight").length && s(round.at) >= 50) w.kill("sq_aura_knight");
    }
    laid = lie(w, laid);
    // his other world: one more of them is in there with every new teleport
    const way = w.up("oryx.pocket_dimension.o_player_teleport_action"), sh = w.actors.get(w.row(2, SHADE).key);
    if (way && way.incarnation !== inside.of) { inside = { of: way.incarnation, n: Math.min(all, (inside.n ?? 0) + 1), at: w.now }; stats.taken += 1; w.monitor("oryx.pocket_dimension.pm_pocket_dimension", inside.n); w.monitor("oryx.pocket_dimension.pm_outside_pocket", all - inside.n); }
    if (!way && inside.n) { inside = { of: inside.of, n: 0 }; w.monitor("oryx.pocket_dimension.pm_pocket_dimension", 0); w.monitor("oryx.pocket_dimension.pm_outside_pocket", all); }
    if (sh?.placed && !sh.dead && !sh.waits) {
      if (sh.atoms) { sh.len = stuck ? 1e9 : 6; if (sh.cookie !== stats.cookie) { stats.cookie = sh.cookie; stats.orders += 1; } }
      shadeAt ??= w.now; if (s(shadeAt) >= shade) { w.kill("oryx.pocket_dimension.sq_oryx_incarnation"); shadeAt = undefined; stats.visits.push(stats.orders); stats.orders = 0; }
    }
    if (w.hopOns.get(w.row(24, "ho_wipe", 0x18e38b07).key)?.state?.players && !stats.wipe?.includes(n)) { stats.wipe = [...(stats.wipe ?? []), n]; w.dead = true; stats.why = [...(stats.why ?? []), "the Darkness"]; }
  };
};
