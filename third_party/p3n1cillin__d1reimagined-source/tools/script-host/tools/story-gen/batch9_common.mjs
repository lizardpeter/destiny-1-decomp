// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// What the ninth batch of story missions shares: the builder, the plain objective class and the sections description of an encounter
// (from the seventh batch) and the class of a prefab that keeps its squads in rows <name>._squad[i] (and a <name>._dropship_squad).
import { OV, className } from "../strike-gen/carry.mjs";
import { HDR, comment } from "../strike-gen/lib.mjs";
import { buildBatch7, plainObjective, sections } from "./batch7_common.mjs";

export { buildBatch7 as buildBatch9, plainObjective, sections };

// The class of a prefab with `count` squads in an array (and a dropship squad when `ship`): [class name, text]. Our name for the class.
// place_all() places every squad; dead() is true once none of them has a body left.
export function prefabClass(world, count, ship) {
  const name = `${world}_prefab${count}${ship ? "_ship" : ""}`;
  const slots = [...Array.from({ length: count }, (_, i) => ({ ref: `_squad[${i}]` })), ...(ship ? [{ ref: "_dropship_squad", transport: true }] : [])];
  const text = `${HDR.trim()}
#
# es\${world}\${name}.esu
#
${comment(`A prefab as the bundle keeps it (rows <name>._squad[0..${count - 1}]${ship ? " and <name>._dropship_squad" : ""}). The script places the squads and waits for them; the prefab's objective, monitor, trigger volume${ship ? ", the dropship's pilot and its entry and exit paths" : ""} are not written. Our name for the class.`)}

static_array<squad, ${count}> _squad
${ship ? "squad _dropship_squad\n" : ""}${slots.map((_, k) => `${className(world)} cw_${k}`).join("\n")}
bool last_fight = false

# The wait on each squad is the world's shared one (${className(world)}.esu, ours: a squad the client reported alive is fallen once its count has held at 0
# for ${OV.hold} s, and one it never reported alive is carried on ${OV.neverReported} s after its placement (once the game has reported a squad), with a script line; this class has no row for the prefab's instance
# name, so the line names the squad as <class>.<member>). The dropship squad is a transport: it is placed and never waited on.
# The world's last fight: the script calls set_final() on the instances it closes on, and their squads are never carried on (carry.mjs).
def set_final():
    last_fight = true

def place_all():
${slots.map((m, k) => `    cw_${k}.mark()\n    ${m.ref}.place()`).join("\n")}

@startup()
script carry_clock():
    while true:
        sleep(1)
${slots.filter((m) => !m.transport).map((m) => `        cw_${slots.indexOf(m)}.observe(${m.ref}, "${name}.${m.ref}", last_fight, "in the last fight of this world, before its end")`).join("\n")}

def dead():
    ok = true
${slots.map((m, k) => (m.transport ? `    cw_${k}.skip("${name}.${m.ref}")` : `    if not cw_${k}.gone(${m.ref}, "${name}.${m.ref}", last_fight, "in the last fight of this world, before its end"):\n        ok = false`)).join("\n")}
    return ok
`;
  return [name, text];
}

// A class of named squad rows <instance>.<member> (a prefab whose squads have names of their own): [class name, text].
// methods: the text of the class's methods.
export function squadSetClass(world, suffix, members, note, methods) {
  const name = `${world}_${suffix}`;
  const text = `${HDR.trim()}
#
# es\${world}\${name}.esu
#
${comment(`${note} Our name for the class.`)}

${members.map((m) => `squad ${m}`).join("\n")}

${methods}
`;
  return [name, text];
}
