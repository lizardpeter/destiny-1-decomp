// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// What a made-up party of six does in Crota's End from the bridge on, as plain functions of the made-up client's world (raid_client.mjs).
// Each maker returns a function to call once a tick; what happens after a wipe is begun again (fresh). How long things take is made up.
import { fresh } from "./venus_raid_1_parties.mjs";

// kps enemies a second fall, whichever `pick` allows.
const shoot = (w, kps, pick) => {
  w.acc = (w.acc ?? 0) + kps / 10;
  while (w.acc >= 1) { w.acc -= 1; const all = w.alive(pick ?? (() => true)); if (all.length) w.kill(all[Math.floor(w.random() * all.length)]); }
};

// The bridge: three hold the plate and its totems, somebody kills the Swordbearer (he takes `red` seconds) and goes over with his sword,
// `walk` seconds later, and kills the Gatekeeper there in `gate` seconds; from three over on the far plate is held for who is left.
// hands: a party of fewer than six holds only the places it has somebody for.
// leave=1: a totem is left alone once; lost=N: the N-th one over dies there before the Gatekeeper does
export const bridge = ({ kps = 0.9, red = 8, walk = 9, gate = 10, leave = 0, lost = 0, hands = 6, stats = {} } = {}) => fresh((w0) => {
  let at, near = hands, far = 0, sword, crossing, swordEnds, gateAt, over = 0, left = false, out, ogre; const dead = [];
  const blue = (n) => /^sq_blue_knight|^sq_red_knight|^sq_boss/.test(n);
  return (w) => {
    if (w.phase !== "raid1_lens_bridge_phase" || w.dead) return;
    at ??= w.now + (w0.wiped ? 100 : 30); const t = w.now - at; if (t < 0) return;
    if ([...w.hopOns.values()].some((h) => /ho_wipe$/.test(h.row.name) && h.state.players)) { w.say("PARTY", "a totem killed everybody"); w.dead = true; return; }
    const farSide = far >= (hands >= 6 ? 3 : hands >= 4 ? 2 : 1), holdNear = near > 0 && !farSide, dev = (n) => w.up(n)?.dev ?? 0;
    const alone = leave && !w0.wiped && !left && over === 1 && holdNear;
    w.monitor("specops_lens_sigil.pm_sigil", holdNear ? 1 : 0); w.monitor("pm_start_hill", holdNear ? 1 : 0);
    w.monitor("specops_bridge_sentinel_1.pm_sentinel", holdNear && near >= 2 && !alone ? 1 : 0); w.monitor("specops_bridge_sentinel_2.pm_sentinel", holdNear && near >= 3 ? 1 : 0);
    w.monitor("specops_lens_sigil_far.pm_sigil", farSide ? 1 : 0);
    w.monitor("specops_bridge_sentinel_3.pm_sentinel", farSide && far >= 2 ? 1 : 0); w.monitor("specops_bridge_sentinel_4.pm_sentinel", farSide && far >= 3 ? 1 : 0);
    w.monitor("pm_near_side", near); w.monitor("pm_bridge_crossed", far);
    const knight = [...w.squads.values()].find((s) => s.row.name === "sq_red_knight");
    if (knight?.alive.length && !sword) { knight.seen ??= w.now; if (w.now - knight.seen > red * 10) { knight.seen = undefined; w.kill(knight); sword = w.now; w.say("PARTY", "somebody has the sword"); } }
    if (sword && !crossing && near > 0 && dev("specops_lens_bridge.o_bridge6") >= 1 && w.now - sword > walk * 10) { crossing = w.now; near -= 1; far += 1; over += 1; gateAt = undefined; if (over === 1) { w.trigger("pt_wave_check_1"); w.trigger("pt_wave_check_2"); } w.say("PARTY", `number ${over} is over`); }
    if (sword && w.now - sword > 350) { sword = undefined; crossing = undefined; }
    if (crossing) {
      const g = w.alive((n) => /^sq_blue_knight/.test(n))[0];
      if (g) { gateAt ??= w.now; if (lost === over && !dead.includes(over) && w.now - gateAt > 30) { dead.push(over); far -= 1; sword = crossing = undefined; w.say("PARTY", "and dies there"); } else if (w.now - gateAt > gate * 10) { w.kill(g); sword = crossing = undefined; } }
    }
    shoot(w, kps, (n) => !blue(n));
    if (near === 0) { const o = w.alive((n) => /^sq_boss/.test(n)); if (o.length) { ogre ??= w.now; if (w.now - ogre > 200) { w.kill(o[0]); ogre = undefined; } } }
    if ((w.up("raid1_lens_bridge_phase.no_exit_door")?.dev ?? 0) >= 1) { out ??= w.now; if (w.now === out + 80) w.trigger("raid1_lens_bridge_phase.pt_raid1_lens_bridge_complete"); }
   
  };
});

// The hall: in, one Shrieker after the other (`turret` seconds each), through.
export const hall = ({ kps = 1.2, turret = 6 } = {}) => { let at, one, two; return (w) => {
  if (w.phase !== "raid1_lens_hall_phase") return;
  at ??= w.now; const t = w.now - at, P = "raid1_lens_hall_phase.";
  if (t === 20) w.trigger("pt_enc_start");
  shoot(w, kps, (n) => !/turret/.test(n));
  if (t === 20 + turret * 10 + 20) w.kill("sq_turret[0]");
  if (w.up("no_wall_device_1")?.dev === 0) { one ??= w.now; if (w.now === one + turret * 10) w.kill("sq_turret[1]"); }
  if (w.up("no_wall_device_2")?.dev === 0) { two ??= w.now; if (w.now === two + 30) w.trigger("pt_door"); if (w.now === two + 45) w.trigger("pt_enc_end"); if (w.now === two + 60) w.trigger(P + "pt_raid1_lens_hall_complete"); }
}; };

// Ir Yut: out of the pit, the four that guard her from `first` seconds on, `each` seconds apart, then she (need seconds). slow=1: they never die, and she sings to the end, once.
export const council = ({ kps = 1, first = 90, each = 8, need = 20, slow = 0, stats = {} } = {}) => fresh((w0) => {
  let at, open, wipeAt; const G = ["sq_turret_left", "sq_turret_right", "sq_left_wizard", "sq_right_wizard"];
  return (w) => {
    if (w.phase !== "raid1_lens_council_phase" || w.dead) return;
    at ??= w.now + (w0.wiped ? 100 : 20); const t = w.now - at; if (t < 0) return;
    if (t === 0) w.trigger("pt_start_encounter");
    if (t === 30) w.engage("sq_kneeling_knight_1");
    if (t === 220) { w.trigger("pt_left_hall"); w.trigger("pt_right_hall"); }
    const boss = w.actors.get(w.row(2, "sq_boss__cell_1", 0x51d22aa9).key);
    if (boss?.atoms?.[0]?.argument === 0x0e4f575f && !wipeAt) wipeAt = w.now + 100;
    if (wipeAt && w.now >= wipeAt && boss?.placed && !boss.dead) { w.say("PARTY", "the song is over"); stats.songs = (stats.songs ?? 0) + 1; w.dead = true; return; }
    if (!(slow && !stats.songs)) G.forEach((n, i) => { if (t === (first + each * i) * 10) w.kill(n); });
    const ho = [...w.hopOns.values()].find((h) => h.row.name === "ho_invulnerable" && h.row.bundle === 0x51d22aa9);
    if (t > 200 && !ho?.active && boss?.placed && !boss.dead) { open = (open ?? 0) + 1; if (open === need * 10) { w.say("PARTY", "Ir Yut is dead"); w.kill([...w.squads.values()].find((s) => s.row.name === "sq_boss")); } }
    shoot(w, kps, (n) => !/^sq_boss$|turret|wizard/.test(n));
   
  };
});

// Crota: to the crystal, a Swordbearer dead `red` seconds after he came, `cuts` swords until Crota is; somebody falls every `fall` seconds and is
// up again 8 s later. The Oversoul is shot down in `shot` seconds (99: never).
export const crota = ({ kps = 1, red = 8, cuts = 4, fall = 45, shot = 6, stats = {} } = {}) => fresh((w0) => {
  let at, n = 6, taken = 0, red0, back, hitAt, last;
  return (w) => {
    if (w.phase !== "raid1_lens_finale_phase" || w.dead) return;
    at ??= w.now + (w0.wiped ? 100 : 20); const t = w.now - at; if (t < 0) return;
    w.monitor("pm_wipe_monitor", n); w.monitor("pm_start_encounter_glyph", t > 30 && t < 200 ? 6 : 0, t > 30 && t < 200);
    if ([...w.hopOns.values()].some((h) => h.row.name === "ho_meteor_impact" && h.state.players)) { w.say("PARTY", "the Oversoul came down"); stats.oversouls = (stats.oversouls ?? 0) + 1; w.dead = true; return; }
    const boss = w.actors.get(w.row(2, "sq_ultra_knight__boss").key), alive = boss?.placed && !boss.dead;
    if (alive && fall && t > 300 && t % (fall * 10) === 0 && n === 6) { n -= 1; back = w.now + 80; w.say("PARTY", "somebody falls"); }
    if (back && w.now === back) { n += 1; back = undefined; }
    const o = w.up("dark_lens.o_lens_attack"); if (o) { hitAt ??= w.now + shot * 10; if (w.now >= hitAt) { w.destroy("dark_lens.o_lens_attack"); stats.shot = (stats.shot ?? 0) + 1; } } else hitAt = undefined;
    const k = [...w.squads.values()].find((s) => s.row.name === "sq_knights_red_center");
    if (k?.alive.length) { red0 ??= w.now; if (w.now - red0 > red * 10) { w.kill(k); red0 = undefined; taken += 1; last = w.now; w.say("PARTY", `sword ${taken}`); } }
    if (alive && taken >= cuts && w.now === last + 150) { w.say("PARTY", "Crota is dead"); w.kill([...w.squads.values()].find((s) => s.row.name === "sq_ultra_knight")); }
    shoot(w, kps, (x) => !/red_center|ultra_knight/.test(x));
  };
});
