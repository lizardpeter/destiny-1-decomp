// SPDX-License-Identifier: GPL-2.0-or-later
// Load lists: which tags the game brings into memory for an area. Anything placed there that comes from somewhere else
// has to be on the list of the area it is placed in, with everything it leans on.
import { BLOCK_MARK, EMPTY, entryOf, list, packageOf, tagOf } from "./pkg.mjs";
import { manifest } from "./static.mjs";

const ELEMENTS = 0x80800188, PLAIN = 0x8080000a, BITS = 0x8080000b, next = end => (end + 4 + 15) & ~15;

// The bytes of a load list naming `packages` (Map: package id -> entries), with the head of `old`. Written the way the
// game's own are: a package's entries as numbers, or as one bit each where that is shorter.
export function manifestBytes(old, packages) {
    const ids = [...packages.keys()].filter(id => packages.get(id).length).sort((a, b) => a - b), parts = [];
    let end = 0x40 + 0x28 * ids.length;
    const elements = Buffer.alloc(0x28 * ids.length);
    ids.forEach((id, i) => {
        const e = [...new Set(packages.get(id))].sort((a, b) => a - b), words = (e.at(-1) >>> 5) + 1, bits = 4 * words < 2 * e.length, at = next(end);
        const body = Buffer.alloc(16 + (bits ? 4 * words : 2 * e.length));
        body.writeUInt32LE(bits ? words : e.length, 0);
        body.writeUInt32LE(bits ? BITS : PLAIN, 8);
        if (bits) for (const n of e) body.writeUInt32LE((body.readUInt32LE(16 + 4 * (n >>> 5)) | (1 << (n & 31))) >>> 0, 16 + 4 * (n >>> 5));
        else e.forEach((n, k) => body.writeUInt16LE(n, 16 + 2 * k));
        parts.push([at, body]);
        end = at + body.length;
        const field = 0x28 * i + (bits ? 8 : 0x18), abs = 0x40 + field;
        elements.writeUInt16LE(id, 0x28 * i);
        elements.writeUInt32LE(bits ? words : e.length, field);
        elements.writeBigInt64LE(BigInt(at - abs - 8), field + 8);
    });
    const out = Buffer.alloc(ids.length ? end : 0x28);
    old.copy(out, 0, 0, 0x28);
    out.writeBigUInt64LE(BigInt(out.length), 0);
    out.writeBigUInt64LE(BigInt(ids.length), 0x18);
    out.writeBigInt64LE(ids.length ? 0x10n : 0n, 0x20);
    if (!ids.length) return out;
    out.writeUInt32LE(BLOCK_MARK, 0x2c);
    out.writeUInt32LE(ids.length, 0x30);
    out.writeUInt32LE(ELEMENTS, 0x38);
    elements.copy(out, 0x40);
    for (const [at, b] of parts) { out.writeUInt32LE(BLOCK_MARK, at - 4); b.copy(out, at); }
    return out;
}

// Every tag of the game named in a tag's bytes.
export function refs(set, tag) {
    const d = set.tag(tag), out = new Set();
    if (d) for (let i = 0; i + 4 <= d.length; i += 4) {
        const v = d.readUInt32LE(i);
        if (v >= 0x80810000 && v < 0x82000000 && v !== tag && set.info(v)?.size) out.add(v);
    }
    return out;
}

// What `tags` lean on, directly and through others, as far as it is on one of the lists of the place they come from.
// Going by the bytes alone finds too much (any number can look like a tag); the lists say what really belongs.
export function closure(set, tags, home) {
    const out = new Set(), open = [...tags];
    while (open.length) {
        const t = open.pop();
        if (out.has(t)) continue;
        out.add(t);
        for (const r of refs(set, t)) if (home.has(r) && !out.has(r)) open.push(r);
    }
    return out;
}

// Adds tags to the load list of a root (an area's blueprint, a level's bubble). Says how many were new.
export function load(ch, root, tags) {
    const at = ch.set.info(root)?.cls, m = manifest(ch, at);
    if (!m || at === EMPTY) throw new Error("That area has no load list.");
    let n = 0;
    for (const t of tags) {
        const id = packageOf(t), e = entryOf(t);
        if (!m.packages.has(id)) m.packages.set(id, []);
        const l = m.packages.get(id);
        (l.known ??= new Set(l));
        if (!l.known.has(e)) { l.known.add(e); l.push(e); n++; }
    }
    if (n) ch.put(at, manifestBytes(ch.tag(at), m.packages));
    return n;
}
export const listed = m => { const out = new Set(); if (m) for (const [p, l] of m.packages) for (const e of l) out.add(tagOf(p, e)); return out; };
