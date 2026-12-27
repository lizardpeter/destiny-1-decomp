// SPDX-License-Identifier: GPL-2.0-or-later
// Taking a squad's definition apart and putting one together: who is in it, and the spots they come in at. A squad put
// together from its own parts is the same to the byte (checked over every squad of the game).
import { BLOCK_MARK, EMPTY, NO_NAME, list } from "./pkg.mjs";

export const MEMBERS = 0x808014d6, POINTS = 0x8080132b, VOLUMES = 0x80801465;
const SETS = [8, 0x18, 0x28], next = end => (end + 4 + 15) & ~15;

// { head (its first 0x50 bytes), members: [{ name, sets: [{ count, bytes }] }], points, volumes }. A set's bytes run from
// its list head to the end of what it points at, and point nowhere else.
export function squadParts(d) {
    const members = list(d, 0x20), points = list(d, 0x30), volumes = list(d, 0x40), out = { head: Buffer.from(d.subarray(0, 0x50)), members: [], points: points && loose(d, points, 0x30), volumes: volumes && loose(d, volumes, 0x90) };
    const heads = [points?.head, volumes?.head].filter(Boolean), found = [];
    for (let i = 0; i < (members?.count ?? 0); i++) {
        const at = members.at + 0x38 * i, m = { name: d.readUInt32LE(at), sets: [] };
        for (const f of SETS) { const l = list(d, at + f), s = l ? { count: l.count, head: l.head } : { count: 0 }; if (l) { heads.push(l.head); found.push(s); } m.sets.push(s); }
        out.members.push(m);
    }
    heads.sort((a, b) => a - b);
    for (const s of found) { const to = heads.find(h => h > s.head); s.bytes = Buffer.from(d.subarray(s.head, to === undefined ? d.length : to - 4)); delete s.head; }
    return out;
}
const loose = (d, l, size) => ({ count: l.count, bytes: Buffer.from(d.subarray(l.at, l.at + size * l.count)) });

export function squadBytes({ head, members, points, volumes }) {
    const parts = [], from = {};
    let end = 0x50;
    const put = bytes => { const at = next(end); parts.push([at - 4, mark], [at, bytes]); end = at + bytes.length; return at; };
    const listOf = (cls, count, bytes) => { const h = Buffer.alloc(16); h.writeUInt32LE(count, 0); h.writeUInt32LE(cls, 8); return Buffer.concat([h, bytes]); };
    const table = Buffer.alloc(0x38 * members.length);
    members.forEach((m, i) => { table.writeUInt32LE(m.name, 0x38 * i); });
    if (members.length) from.members = put(listOf(MEMBERS, members.length, table));
    const tableAt = from.members + 16, links = [];
    members.forEach((m, i) => m.sets.forEach((s, k) => { if (s.count) links.push([0x38 * i + SETS[k], s.count, put(s.bytes)]); }));
    if (points?.count) from.points = put(listOf(POINTS, points.count, points.bytes));
    if (volumes?.count) from.volumes = put(listOf(VOLUMES, volumes.count, volumes.bytes));
    const out = Buffer.alloc(end);
    head.copy(out);
    for (const [at, b] of parts) b.copy(out, at);
    const link = (at, count, to) => { out.writeBigUInt64LE(BigInt(count), at); out.writeBigInt64LE(count ? BigInt(to - at - 8) : 0n, at + 8); };
    out.writeBigUInt64LE(BigInt(end), 0);
    link(0x20, members.length, from.members); link(0x30, points?.count ?? 0, from.points); link(0x40, volumes?.count ?? 0, from.volumes);
    for (const [at, count, to] of links) link(tableAt + at, count, to);
    return out;
}
const mark = Buffer.alloc(4); mark.writeUInt32LE(BLOCK_MARK, 0);

// Spots bodies come in at: [x, y, z, yaw in degrees, which member (any where left out)].
export function pointBytes(spots) {
    const out = Buffer.alloc(0x30 * spots.length);
    spots.forEach(([x, y, z, yaw = 0, member], i) => {
        const at = 0x30 * i, half = (yaw * Math.PI) / 360;
        [x, y, z].forEach((v, k) => out.writeFloatLE(v, at + 4 * k));
        out.writeUInt32LE(EMPTY, at + 0xc);
        out.writeFloatLE(Math.sin(half), at + 0x18);
        out.writeFloatLE(Math.cos(half), at + 0x1c);
        out.writeUInt32LE(NO_NAME, at + 0x20);
        out.writeUInt32LE(NO_NAME, at + 0x24);
        out.writeUInt32LE(member ?? EMPTY, at + 0x28);
    });
    return { count: spots.length, bytes: out };
}
